// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - BVH Wide Nodes: Collapse the binary reflection hierarchy into four-wide nodes with quantized child boxes.
// The 3D engine publishes binary nodes (64 bytes, both child boxes inline; see SvoBvhBuilder.h and CommonSVOBvh.cfi).
// The renderer converts each published tree into this layout as it uploads it, so the trees the engine refits and the
// binary copy other consumers read stay unchanged. A ray then reads one node per four children instead of one per two,
// which halves the dependent memory reads of a walk while the hits stay the same: the quantized boxes are rounded
// outward, so a ray enters every child box it entered before.
//
// Node (64 bytes, the same stride as the binary node, so it shares its structured buffer):
//   float3 origin          lower corner of the union of the children, exactly representable
//   uint   packed          bits 0..23 = per-axis exponent + 127 (8 bits each), bits 24..31 = child count (1..4)
//   uint   child[4]        references, encoded as in the binary tree: top bit = leaf with its primitive range,
//                          otherwise the index of another wide node of the same tree
//   uint   lowX, lowY, lowZ, highX, highY, highZ
//                          8-bit quantized child bounds, child i in bits 8i..8i+7:
//                          bound = origin + q * 2^exponent, rounded outward
//   uint   unused[2]

#pragma once

#include <vector>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace SvoBvhWide
{
struct SBinaryNode
{
	float    leftMin[3];
	uint32_t left;
	float    leftMax[3];
	uint32_t right;
	float    rightMin[3];
	uint32_t pad0;
	float    rightMax[3];
	uint32_t pad1;
};
static_assert(sizeof(SBinaryNode) == 64, "SBinaryNode must match SSvoBvhNode in CommonSVOBvh.cfi");

struct SWideNode
{
	float    origin[3];
	uint32_t packed;
	uint32_t child[4];
	uint32_t low[3];
	uint32_t highX;
	uint32_t highYZ[2];
	uint32_t unused[2];
};
static_assert(sizeof(SWideNode) == 64, "SWideNode must keep the stride of the binary node buffer");

enum : uint32_t
{
	kLeafFlag     = 0x80000000u,
	kMaxChildren  = 4,
	kExponentBias = 127,
};

// Smallest gap kept between a true bound and its decoded value. The shader decodes with one multiply-add in single
// precision, which can round either way by at most one unit in the last place; the margin covers several of them.
inline double QuantizationMargin(double value)
{
	return std::fabs(value) * (1.0 / 2097152.0) + 1e-36;
}

inline double DecodeBound(float origin, uint32_t q, int exponent)
{
	return double(origin) + double(q) * std::ldexp(1.0, exponent);
}

// Smallest exponent whose 255 steps from the origin reach past the upper bound of the whole node.
inline int ChooseExponent(float origin, double upper)
{
	const double extent = upper - double(origin);
	int exponent = -126;
	if (extent > 0.0)
	{
		exponent = int(std::ceil(std::log2(extent / 255.0)));
		if (exponent < -126)
			exponent = -126;
	}
	while (exponent < 127 && DecodeBound(origin, 255, exponent) < upper + QuantizationMargin(upper))
		++exponent;
	return exponent;
}

inline uint32_t QuantizeLow(float origin, int exponent, double value)
{
	if (value <= double(origin))
		return 0;
	double q = std::floor((value - double(origin)) / std::ldexp(1.0, exponent));
	uint32_t result = q < 0.0 ? 0u : (q > 255.0 ? 255u : uint32_t(q));
	// Zero decodes to the origin exactly, which is never above a child's lower bound.
	while (result > 0 && DecodeBound(origin, result, exponent) > value - QuantizationMargin(value))
		--result;
	return result;
}

inline uint32_t QuantizeHigh(float origin, int exponent, double value)
{
	double q = std::ceil((value - double(origin)) / std::ldexp(1.0, exponent));
	uint32_t result = q < 0.0 ? 0u : (q > 255.0 ? 255u : uint32_t(q));
	while (result < 255 && DecodeBound(origin, result, exponent) < value + QuantizationMargin(value))
		++result;
	return result;
}

struct SSlot
{
	uint32_t reference;
	float    vMin[3];
	float    vMax[3];
};

inline double HalfArea(const SSlot& slot)
{
	const double x = double(slot.vMax[0]) - double(slot.vMin[0]);
	const double y = double(slot.vMax[1]) - double(slot.vMin[1]);
	const double z = double(slot.vMax[2]) - double(slot.vMin[2]);
	return x * y + y * z + z * x;
}

inline void ReadChildren(const SBinaryNode& node, SSlot& outLeft, SSlot& outRight)
{
	outLeft.reference = node.left;
	outRight.reference = node.right;
	memcpy(outLeft.vMin, node.leftMin, sizeof(outLeft.vMin));
	memcpy(outLeft.vMax, node.leftMax, sizeof(outLeft.vMax));
	memcpy(outRight.vMin, node.rightMin, sizeof(outRight.vMin));
	memcpy(outRight.vMax, node.rightMax, sizeof(outRight.vMax));
}

// Converts one binary tree. Interior references in the result index outNodes; leaf references are copied unchanged.
// The result never has more nodes than the input, so a tree can use the same place in a buffer sized for the binary
// layout. Returns false on a malformed input (a reference out of range or a cycle), leaving outNodes empty.
inline bool Convert(const SBinaryNode* pNodes, uint32_t numNodes, std::vector<SWideNode>& outNodes)
{
	outNodes.clear();
	if (!pNodes || numNodes == 0)
		return true;

	struct STask
	{
		uint32_t source, target;
	};
	std::vector<STask> stack;
	stack.push_back({ 0, 0 });
	outNodes.resize(1);
	memset(outNodes.data(), 0, sizeof(SWideNode));
	uint32_t visitedSources = 0;

	while (!stack.empty())
	{
		const STask task = stack.back();
		stack.pop_back();
		// Every binary interior node is absorbed at most once; more steps than nodes means a cycle.
		if (++visitedSources > numNodes)
		{
			outNodes.clear();
			return false;
		}

		SSlot slots[kMaxChildren];
		uint32_t numSlots = 2;
		const SBinaryNode& source = pNodes[task.source];
		ReadChildren(source, slots[0], slots[1]);
		// A tree that is a single leaf: the root repeats the leaf on the right with a box no ray reaches.
		if (task.source == 0 && source.left == source.right && (source.left & kLeafFlag))
			numSlots = 1;

		// Open the largest interior child until four children are reached: the largest boxes are the ones most rays
		// enter, so pulling their children up saves the most node reads.
		while (numSlots < kMaxChildren)
		{
			int best = -1;
			double bestArea = -1.0;
			for (uint32_t i = 0; i < numSlots; ++i)
			{
				if (slots[i].reference & kLeafFlag)
					continue;
				const double area = HalfArea(slots[i]);
				if (area > bestArea)
				{
					bestArea = area;
					best = int(i);
				}
			}
			if (best < 0)
				break;
			const uint32_t opened = slots[best].reference;
			if (opened >= numNodes || ++visitedSources > numNodes)
			{
				outNodes.clear();
				return false;
			}
			ReadChildren(pNodes[opened], slots[best], slots[numSlots]);
			++numSlots;
		}

		for (uint32_t i = 0; i < numSlots; ++i)
		{
			if (slots[i].reference & kLeafFlag)
				continue;
			if (slots[i].reference >= numNodes)
			{
				outNodes.clear();
				return false;
			}
			const uint32_t target = uint32_t(outNodes.size());
			outNodes.emplace_back();
			memset(&outNodes.back(), 0, sizeof(SWideNode));
			stack.push_back({ slots[i].reference, target });
			slots[i].reference = target;
		}

		SWideNode& node = outNodes[task.target];
		double upper[3];
		for (int a = 0; a < 3; ++a)
		{
			float lower = slots[0].vMin[a];
			upper[a] = slots[0].vMax[a];
			for (uint32_t i = 1; i < numSlots; ++i)
			{
				lower = slots[i].vMin[a] < lower ? slots[i].vMin[a] : lower;
				upper[a] = double(slots[i].vMax[a]) > upper[a] ? double(slots[i].vMax[a]) : upper[a];
			}
			node.origin[a] = lower;
		}

		int exponents[3];
		for (int a = 0; a < 3; ++a)
			exponents[a] = ChooseExponent(node.origin[a], upper[a]);
		node.packed = uint32_t(exponents[0] + kExponentBias) | (uint32_t(exponents[1] + kExponentBias) << 8)
			| (uint32_t(exponents[2] + kExponentBias) << 16) | (numSlots << 24);

		uint32_t* const pHigh[3] = { &node.highX, &node.highYZ[0], &node.highYZ[1] };
		for (uint32_t i = 0; i < kMaxChildren; ++i)
		{
			// Unused children keep an empty reference; the count in 'packed' stops the shader before them.
			node.child[i] = i < numSlots ? slots[i].reference : 0u;
			if (i >= numSlots)
				continue;
			for (int a = 0; a < 3; ++a)
			{
				node.low[a] |= QuantizeLow(node.origin[a], exponents[a], slots[i].vMin[a]) << (8 * i);
				*pHigh[a] |= QuantizeHigh(node.origin[a], exponents[a], slots[i].vMax[a]) << (8 * i);
			}
		}
	}
	return true;
}
}
// End of Code Modification - BVH Wide Nodes
