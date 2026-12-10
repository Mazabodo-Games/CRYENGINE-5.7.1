// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - SVOGI Triangle Reflections BVH Builder: Build the packed hierarchy for shader-based triangle traversal.
// The caller selects the ray-tracing consumers. This builder works independently of the diffuse GI mode.
// The same engine-independent code builds the per-mesh trees (BLAS, object space) and the instance tree
// (TLAS, world space). Its depth limits must match the traversal stacks in CommonSVOBvh.cfi.

#pragma once

#include <vector>
#include <algorithm>
#include <cstdint>
#include <cfloat>
#include <cstring>

namespace SvoBvh
{
// Deepest tree the shader can walk: its stack holds (depth + 1) entries, see SVO_BVH_BLAS_STACK in CommonSVOBvh.cfi.
enum : uint32_t
{
	kMaxBlasDepth = 30,
	kMaxTlasDepth = 22,
	kBinCount     = 12,
};

// 32 bytes. The form the builder works in; ConvertToWide() below produces what the GPU reads.
// Interior: data1 == 0, children at data0 and data0 + 1.
// Leaf:     data1 == primitive count, first primitive slot at data0.
struct SNodeGpu
{
	float    vMin[3];
	uint32_t data0;
	float    vMax[3];
	uint32_t data1;
};
static_assert(sizeof(SNodeGpu) == 32, "SNodeGpu is copied around as a 32 byte record");

struct SBuildPrimitive
{
	float vMin[3];
	float vMax[3];
	float vCenter[3];
};

struct SBox
{
	float vMin[3];
	float vMax[3];

	SBox() { Reset(); }

	void Reset()
	{
		vMin[0] = vMin[1] = vMin[2] = FLT_MAX;
		vMax[0] = vMax[1] = vMax[2] = -FLT_MAX;
	}

	bool IsValid() const { return vMin[0] <= vMax[0]; }

	void Add(const float* pMin, const float* pMax)
	{
		for (int a = 0; a < 3; ++a)
		{
			if (pMin[a] < vMin[a]) vMin[a] = pMin[a];
			if (pMax[a] > vMax[a]) vMax[a] = pMax[a];
		}
	}

	void Add(const SBox& other)
	{
		if (other.IsValid())
			Add(other.vMin, other.vMax);
	}

	// Half of the surface area is enough: the surface area heuristic only compares costs.
	double HalfArea() const
	{
		if (!IsValid())
			return 0.0;
		const double x = double(vMax[0]) - double(vMin[0]);
		const double y = double(vMax[1]) - double(vMin[1]);
		const double z = double(vMax[2]) - double(vMin[2]);
		return x * y + y * z + z * x;
	}
};

// Builds a binary tree over primitives with a binned surface area heuristic.
//   outOrder[slot] is the primitive stored in leaf slot 'slot' (leaves reference slot ranges, so the caller writes its
//   triangles or instances in that order).
//   pOutNodeDepth (optional) receives the depth of every node, used to refit skinned meshes level by level.
//   bMedianOnly forces balanced splits; the public Build() falls back to it when the tree would be too deep to walk.
// Returns the depth of the deepest node (root = 0).
inline uint32_t BuildInternal(const std::vector<SBuildPrimitive>& primitives, uint32_t maxLeafSize, bool bMedianOnly,
                              std::vector<SNodeGpu>& outNodes, std::vector<uint32_t>& outOrder, std::vector<uint32_t>* pOutNodeDepth)
{
	const uint32_t numPrimitives = uint32_t(primitives.size());

	outOrder.resize(numPrimitives);
	for (uint32_t i = 0; i < numPrimitives; ++i)
		outOrder[i] = i;

	outNodes.clear();
	outNodes.reserve(size_t(numPrimitives) * 2);
	outNodes.push_back(SNodeGpu());
	memset(&outNodes[0], 0, sizeof(SNodeGpu));

	if (pOutNodeDepth)
	{
		pOutNodeDepth->clear();
		pOutNodeDepth->push_back(0);
	}

	if (numPrimitives == 0)
		return 0;

	struct STask
	{
		uint32_t node, begin, end, depth;
	};
	std::vector<STask> stack;
	stack.reserve(64);
	stack.push_back({ 0, 0, numPrimitives, 0 });

	std::vector<uint8_t> binOfSlot;
	uint32_t maxDepth = 0;

	while (!stack.empty())
	{
		const STask task = stack.back();
		stack.pop_back();

		const uint32_t count = task.end - task.begin;
		if (task.depth > maxDepth)
			maxDepth = task.depth;

		SBox bounds, centroidBounds;
		for (uint32_t slot = task.begin; slot < task.end; ++slot)
		{
			const SBuildPrimitive& prim = primitives[outOrder[slot]];
			bounds.Add(prim.vMin, prim.vMax);
			centroidBounds.Add(prim.vCenter, prim.vCenter);
		}

		{
			SNodeGpu& node = outNodes[task.node];
			for (int a = 0; a < 3; ++a)
			{
				node.vMin[a] = bounds.vMin[a];
				node.vMax[a] = bounds.vMax[a];
			}
		}

		uint32_t mid = task.begin;
		bool bSplit = false;

		if (count > maxLeafSize)
		{
			bSplit = true;

			if (!bMedianOnly)
			{
				// Leaf cost in the same units as the split costs below (traversal cost left out on both sides).
				double bestCost = DBL_MAX;
				int bestAxis = -1;
				uint32_t bestSplit = 0;

				for (int axis = 0; axis < 3; ++axis)
				{
					const double axisMin = centroidBounds.vMin[axis];
					const double axisExtent = double(centroidBounds.vMax[axis]) - axisMin;
					if (!(axisExtent > 1e-12))
						continue;

					uint32_t binCounts[kBinCount] = {};
					SBox binBoxes[kBinCount];
					const double scale = double(kBinCount) / axisExtent;

					for (uint32_t slot = task.begin; slot < task.end; ++slot)
					{
						const SBuildPrimitive& prim = primitives[outOrder[slot]];
						int bin = int((double(prim.vCenter[axis]) - axisMin) * scale);
						bin = bin < 0 ? 0 : (bin > int(kBinCount) - 1 ? int(kBinCount) - 1 : bin);
						binCounts[bin]++;
						binBoxes[bin].Add(prim.vMin, prim.vMax);
					}

					// Sweep from the right for the suffix areas, then from the left for the cost of each split plane.
					double rightArea[kBinCount] = {};
					uint32_t rightCount[kBinCount] = {};
					SBox accumulated;
					uint32_t accumulatedCount = 0;
					for (int bin = int(kBinCount) - 1; bin > 0; --bin)
					{
						accumulated.Add(binBoxes[bin]);
						accumulatedCount += binCounts[bin];
						rightArea[bin] = accumulated.HalfArea();
						rightCount[bin] = accumulatedCount;
					}

					accumulated.Reset();
					accumulatedCount = 0;
					for (uint32_t split = 1; split < kBinCount; ++split)
					{
						accumulated.Add(binBoxes[split - 1]);
						accumulatedCount += binCounts[split - 1];
						if (accumulatedCount == 0 || rightCount[split] == 0)
							continue;
						const double cost = accumulated.HalfArea() * double(accumulatedCount) + rightArea[split] * double(rightCount[split]);
						if (cost < bestCost)
						{
							bestCost = cost;
							bestAxis = axis;
							bestSplit = split;
						}
					}
				}

				if (bestAxis >= 0)
				{
					const double axisMin = centroidBounds.vMin[bestAxis];
					const double scale = double(kBinCount) / (double(centroidBounds.vMax[bestAxis]) - axisMin);

					binOfSlot.resize(count);
					for (uint32_t slot = task.begin; slot < task.end; ++slot)
					{
						const SBuildPrimitive& prim = primitives[outOrder[slot]];
						int bin = int((double(prim.vCenter[bestAxis]) - axisMin) * scale);
						bin = bin < 0 ? 0 : (bin > int(kBinCount) - 1 ? int(kBinCount) - 1 : bin);
						binOfSlot[slot - task.begin] = uint8_t(bin);
					}

					// Partition the slots by bin < bestSplit.
					int64_t left = task.begin;
					int64_t right = int64_t(task.end) - 1;
					while (left <= right)
					{
						if (binOfSlot[size_t(left - task.begin)] < bestSplit)
						{
							++left;
						}
						else
						{
							const uint32_t tmpOrder = outOrder[size_t(left)];
							outOrder[size_t(left)] = outOrder[size_t(right)];
							outOrder[size_t(right)] = tmpOrder;
							const uint8_t tmpBin = binOfSlot[size_t(left - task.begin)];
							binOfSlot[size_t(left - task.begin)] = binOfSlot[size_t(right - task.begin)];
							binOfSlot[size_t(right - task.begin)] = tmpBin;
							--right;
						}
					}
					mid = uint32_t(left);
				}
			}

			// Degenerate (all centroids together), no useful split, or balanced mode: halve, so leaves stay small and the
			// depth stays logarithmic.
			if (mid <= task.begin || mid >= task.end)
			{
				if (bMedianOnly)
				{
					// Balanced mode still wants spatial coherence: sort the range along the widest centroid axis first.
					int axis = 0;
					double widest = -1.0;
					for (int a = 0; a < 3; ++a)
					{
						const double extent = double(centroidBounds.vMax[a]) - double(centroidBounds.vMin[a]);
						if (extent > widest)
						{
							widest = extent;
							axis = a;
						}
					}
					const SBuildPrimitive* pPrimitives = primitives.data();
					std::nth_element(outOrder.begin() + task.begin, outOrder.begin() + (task.begin + count / 2), outOrder.begin() + task.end,
					                 [pPrimitives, axis](uint32_t a, uint32_t b) { return pPrimitives[a].vCenter[axis] < pPrimitives[b].vCenter[axis]; });
				}
				mid = task.begin + count / 2;
			}
		}

		if (!bSplit)
		{
			outNodes[task.node].data0 = task.begin;
			outNodes[task.node].data1 = count > 0 ? count : 1;
			continue;
		}

		const uint32_t childIndex = uint32_t(outNodes.size());
		outNodes.push_back(SNodeGpu());
		outNodes.push_back(SNodeGpu());
		memset(&outNodes[childIndex], 0, sizeof(SNodeGpu) * 2);
		if (pOutNodeDepth)
		{
			pOutNodeDepth->push_back(task.depth + 1);
			pOutNodeDepth->push_back(task.depth + 1);
		}
		outNodes[task.node].data0 = childIndex;
		outNodes[task.node].data1 = 0;
		stack.push_back({ childIndex + 1, mid, task.end, task.depth + 1 });
		stack.push_back({ childIndex, task.begin, mid, task.depth + 1 });
	}

	return maxDepth;
}

// Public entry: surface area heuristic first; if that tree is deeper than the shader stack allows (long thin geometry
// can do that), build again balanced. A balanced tree over N primitives is at most ceil(log2(N)) deep, which always fits.
// Returns false only when even the balanced tree does not fit (more primitives than the format supports).
inline bool Build(const std::vector<SBuildPrimitive>& primitives, uint32_t maxLeafSize, uint32_t maxDepth,
                  std::vector<SNodeGpu>& outNodes, std::vector<uint32_t>& outOrder, std::vector<uint32_t>* pOutNodeDepth = nullptr)
{
	uint32_t depth = BuildInternal(primitives, maxLeafSize, false, outNodes, outOrder, pOutNodeDepth);
	if (depth > maxDepth)
		depth = BuildInternal(primitives, maxLeafSize, true, outNodes, outOrder, pOutNodeDepth);
	return depth <= maxDepth;
}
// 64 bytes, byte for byte the SSvoBvhNode of CommonSVOBvh.cfi: the layout the shaders walk.
// An interior node carries the boxes of both of its children, so one read is enough to decide which of them the ray
// enters; with the plain node above the shader had to read the node and then both children. A child reference with the
// top bit set is a leaf and holds the primitive range itself, so leaves need no node and no read at all.
struct SWideNodeGpu
{
	float    vLeftMin[3];
	uint32_t left;
	float    vLeftMax[3];
	uint32_t right;
	float    vRightMin[3];
	uint32_t pad0;
	float    vRightMax[3];
	uint32_t pad1;
};
static_assert(sizeof(SWideNodeGpu) == 64, "SWideNodeGpu must match SSvoBvhNode in CommonSVOBvh.cfi");

enum : uint32_t
{
	kLeafFlag       = 0x80000000u,   // set in a child reference that is a leaf
	kLeafCountShift = 28,            // three bits: primitive count minus one
	kLeafFirstMask  = 0x0FFFFFFFu,   // first primitive slot of the leaf
	kMaxLeafSize    = 8,
};

inline uint32_t MakeLeafReference(uint32_t first, uint32_t count)
{
	return kLeafFlag | ((count - 1u) << kLeafCountShift) | first;
}

// Turns the tree Build() produced into the layout the shaders walk. The root of the result is always an interior
// node at index 0, which lets the traversal start without a special case.
// Returns false when a leaf does not fit the reference encoding.
inline bool ConvertToWide(const std::vector<SNodeGpu>& nodes, std::vector<SWideNodeGpu>& outNodes)
{
	outNodes.clear();
	if (nodes.empty())
		return true;

	auto makeReference = [](const SNodeGpu& node, uint32_t& outReference) -> bool
	{
		if (node.data1 == 0 || node.data1 > kMaxLeafSize || node.data0 > kLeafFirstMask)
			return false;
		outReference = MakeLeafReference(node.data0, node.data1);
		return true;
	};

	if (nodes[0].data1 != 0)
	{
		// The whole tree is one leaf. It becomes the left child of a root whose right child is a box no ray reaches:
		// a single point far outside any scene, which the slab test rejects by distance.
		SWideNodeGpu root;
		memset(&root, 0, sizeof(root));
		if (!makeReference(nodes[0], root.left))
			return false;
		root.right = root.left;
		for (int a = 0; a < 3; ++a)
		{
			root.vLeftMin[a] = nodes[0].vMin[a];
			root.vLeftMax[a] = nodes[0].vMax[a];
			root.vRightMin[a] = 1e30f;
			root.vRightMax[a] = 1e30f;
		}
		outNodes.push_back(root);
		return true;
	}

	struct STask
	{
		uint32_t source, target;
	};
	std::vector<STask> stack;
	stack.push_back({ 0, 0 });
	outNodes.push_back(SWideNodeGpu());
	memset(&outNodes[0], 0, sizeof(SWideNodeGpu));

	while (!stack.empty())
	{
		const STask task = stack.back();
		stack.pop_back();

		const SNodeGpu& node = nodes[task.source];
		uint32_t references[2];

		for (uint32_t side = 0; side < 2; ++side)
		{
			const uint32_t childIndex = node.data0 + side;
			if (childIndex >= nodes.size())
				return false;
			const SNodeGpu& child = nodes[childIndex];

			if (child.data1 != 0)
			{
				if (!makeReference(child, references[side]))
					return false;
			}
			else
			{
				references[side] = uint32_t(outNodes.size());
				outNodes.push_back(SWideNodeGpu());
				memset(&outNodes.back(), 0, sizeof(SWideNodeGpu));
				stack.push_back({ childIndex, references[side] });
			}

			SWideNodeGpu& target = outNodes[task.target];
			for (int a = 0; a < 3; ++a)
			{
				(side == 0 ? target.vLeftMin : target.vRightMin)[a] = child.vMin[a];
				(side == 0 ? target.vLeftMax : target.vRightMax)[a] = child.vMax[a];
			}
		}

		outNodes[task.target].left = references[0];
		outNodes[task.target].right = references[1];
	}

	return true;
}

// Code Modification - SVOGI Deformable Reflections: Keep leaf ranges and mesh offsets stable as vertices move.
// ConvertToWide allocates every child after its parent, allowing a bottom-up refit without rebuilding the topology.
inline bool RefitWide(std::vector<SWideNodeGpu>& nodes, const std::vector<SBox>& primitiveBounds,
                      std::vector<SBox>& nodeBounds, SBox& rootBounds)
{
	if (nodes.empty() || primitiveBounds.empty())
		return false;

	nodeBounds.resize(nodes.size());
	for (size_t index = nodes.size(); index-- > 0;)
	{
		SWideNodeGpu& node = nodes[index];
		SBox merged;
		const uint32_t references[] = { node.left, node.right };
		float* mins[] = { node.vLeftMin, node.vRightMin };
		float* maxs[] = { node.vLeftMax, node.vRightMax };

		for (int side = 0; side < 2; ++side)
		{
			const uint32_t reference = references[side];
			// A single-leaf root has a duplicate reference with a sentinel box on the right.
			if (side == 1 && index == 0 && node.left == node.right && (reference & kLeafFlag))
				continue;

			SBox bounds;
			if (reference & kLeafFlag)
			{
				const size_t first = reference & kLeafFirstMask;
				const size_t count = ((reference >> kLeafCountShift) & (kMaxLeafSize - 1)) + 1;
				if (first + count > primitiveBounds.size())
					return false;
				for (size_t slot = first; slot < first + count; ++slot)
					bounds.Add(primitiveBounds[slot]);
			}
			else
			{
				if (reference <= index || reference >= nodes.size())
					return false;
				bounds = nodeBounds[reference];
			}

			if (!bounds.IsValid())
				return false;
			memcpy(mins[side], bounds.vMin, sizeof(bounds.vMin));
			memcpy(maxs[side], bounds.vMax, sizeof(bounds.vMax));
			merged.Add(bounds);
		}
		nodeBounds[index] = merged;
	}
	rootBounds = nodeBounds.front();
	return true;
}
// End of Code Modification - SVOGI Deformable Reflections
}
// End of Code Modification - SVOGI Triangle Reflections BVH Builder
