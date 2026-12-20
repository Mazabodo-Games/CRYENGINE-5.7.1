// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator Shared BVH: One bounding-volume hierarchy for every LOD0 projection query.
// Material baking and normal transfer previously carried private copies of the same tree. Sharing it keeps
// their closest-point semantics identical, and the ray query prepares impostor and billboard-cloud baking.
#pragma once

#include <algorithm>
#include <limits>
#include <vector>

namespace LODGeneratorBvh
{
struct SNode
{
	Vec3 boundsMin;
	Vec3 boundsMax;
	int  left = -1;
	int  right = -1;
	int  first = 0;
	int  count = 0;
};

struct SClosestHit
{
	float distanceSquared = std::numeric_limits<float>::max();
	int   triangle = -1;
	Vec3  barycentric = Vec3(ZERO);
};

struct SRayHit
{
	float distance = std::numeric_limits<float>::max();
	int   triangle = -1;
	Vec3  barycentric = Vec3(ZERO);
	bool  frontFacing = true;
};

// Decides whether a node whose box is exactly as far as the current best candidate is still visited.
// Both variants return the same triangle for exact arithmetic; they are kept separate so each existing
// backend keeps its bit-identical traversal order after the deduplication.
enum class EPruning
{
	SkipEqualDistance,
	VisitEqualDistance
};

inline Vec3 MinComponents(const Vec3& a, const Vec3& b)
{
	return Vec3(min(a.x, b.x), min(a.y, b.y), min(a.z, b.z));
}

inline Vec3 MaxComponents(const Vec3& a, const Vec3& b)
{
	return Vec3(max(a.x, b.x), max(a.y, b.y), max(a.z, b.z));
}

inline float DistanceSquaredToBounds(const Vec3& point, const Vec3& boundsMin, const Vec3& boundsMax)
{
	float distanceSquared = 0.0f;
	for (int axis = 0; axis < 3; ++axis)
	{
		const float value = point[axis];
		if (value < boundsMin[axis])
		{
			const float delta = boundsMin[axis] - value;
			distanceSquared += delta * delta;
		}
		else if (value > boundsMax[axis])
		{
			const float delta = value - boundsMax[axis];
			distanceSquared += delta * delta;
		}
	}
	return distanceSquared;
}

// Real-Time Collision Detection closest-point test. Returns the closest point and writes its barycentric weights.
inline Vec3 ClosestPointOnTriangle(const Vec3& point, const Vec3& a, const Vec3& b, const Vec3& c, Vec3& barycentric)
{
	const Vec3 ab = b - a;
	const Vec3 ac = c - a;
	const Vec3 ap = point - a;
	const float d1 = ab.Dot(ap);
	const float d2 = ac.Dot(ap);
	if (d1 <= 0.0f && d2 <= 0.0f)
	{
		barycentric = Vec3(1.0f, 0.0f, 0.0f);
		return a;
	}

	const Vec3 bp = point - b;
	const float d3 = ab.Dot(bp);
	const float d4 = ac.Dot(bp);
	if (d3 >= 0.0f && d4 <= d3)
	{
		barycentric = Vec3(0.0f, 1.0f, 0.0f);
		return b;
	}

	const float vc = d1 * d4 - d3 * d2;
	if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f)
	{
		const float v = d1 / (d1 - d3);
		barycentric = Vec3(1.0f - v, v, 0.0f);
		return a + ab * v;
	}

	const Vec3 cp = point - c;
	const float d5 = ab.Dot(cp);
	const float d6 = ac.Dot(cp);
	if (d6 >= 0.0f && d5 <= d6)
	{
		barycentric = Vec3(0.0f, 0.0f, 1.0f);
		return c;
	}

	const float vb = d5 * d2 - d1 * d6;
	if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f)
	{
		const float w = d2 / (d2 - d6);
		barycentric = Vec3(1.0f - w, 0.0f, w);
		return a + ac * w;
	}

	const float va = d3 * d6 - d5 * d4;
	if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f)
	{
		const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
		barycentric = Vec3(0.0f, 1.0f - w, w);
		return b + (c - b) * w;
	}

	const float inverse = 1.0f / (va + vb + vc);
	const float v = vb * inverse;
	const float w = vc * inverse;
	barycentric = Vec3(1.0f - v - w, v, w);
	return a + ab * v + ac * w;
}

// Slab test; returns the entry distance or a negative value when the ray misses the box inside [0, maximumDistance].
inline float IntersectRayBounds(const Vec3& origin, const Vec3& inverseDirection, const Vec3& boundsMin, const Vec3& boundsMax, float maximumDistance)
{
	float entry = 0.0f;
	float exit = maximumDistance;
	for (int axis = 0; axis < 3; ++axis)
	{
		float nearDistance = (boundsMin[axis] - origin[axis]) * inverseDirection[axis];
		float farDistance = (boundsMax[axis] - origin[axis]) * inverseDirection[axis];
		if (nearDistance > farDistance)
		{
			std::swap(nearDistance, farDistance);
		}
		// NaN from a 0 * inf product means the ray is parallel and inside the slab; ignore that axis.
		if (nearDistance == nearDistance)
		{
			entry = max(entry, nearDistance);
		}
		if (farDistance == farDistance)
		{
			exit = min(exit, farDistance);
		}
		if (entry > exit)
		{
			return -1.0f;
		}
	}
	return entry;
}

//! TTriangle must expose position[3], faceNormal, boundsMin, boundsMax and centroid.
template<typename TTriangle>
class TTriangleBvh
{
public:
	TTriangleBvh(const std::vector<TTriangle>& triangles, EPruning pruning)
		: m_triangles(triangles)
		, m_pruning(pruning)
	{
		m_order.resize(triangles.size());
		for (int triangle = 0; triangle < static_cast<int>(triangles.size()); ++triangle)
		{
			m_order[triangle] = triangle;
		}
		if (!m_order.empty())
		{
			BuildNode(0, static_cast<int>(m_order.size()));
		}
	}

	//! Closest surface point. With a preferred normal, back-facing triangles are rejected first and the
	//! query falls back to every triangle so open or inconsistently wound meshes still resolve.
	SClosestHit FindClosest(const Vec3& point, const Vec3* pPreferredNormal = nullptr) const
	{
		SClosestHit result;
		if (!m_nodes.empty())
		{
			FindClosestInNode(0, point, pPreferredNormal, result);
			if (result.triangle < 0 && pPreferredNormal)
			{
				FindClosestInNode(0, point, nullptr, result);
			}
		}
		return result;
	}

	//! Closest intersection along a ray (Moller-Trumbore), front-to-back traversal. Thread-safe: read-only.
	SRayHit Raycast(const Vec3& origin, const Vec3& direction, float maximumDistance, bool cullBackFaces = false) const
	{
		SRayHit result;
		result.distance = maximumDistance;
		if (m_nodes.empty() || direction.GetLengthSquared() <= 0.0f)
		{
			result.distance = std::numeric_limits<float>::max();
			return result;
		}

		const Vec3 inverseDirection(1.0f / direction.x, 1.0f / direction.y, 1.0f / direction.z);
		int stack[64];
		int stackSize = 0;
		stack[stackSize++] = 0;
		while (stackSize > 0)
		{
			const SNode& node = m_nodes[stack[--stackSize]];
			if (IntersectRayBounds(origin, inverseDirection, node.boundsMin, node.boundsMax, result.distance) < 0.0f)
			{
				continue;
			}
			if (node.count > 0)
			{
				for (int index = node.first; index < node.first + node.count; ++index)
				{
					IntersectTriangle(m_order[index], origin, direction, cullBackFaces, result);
				}
				continue;
			}
			// Visit the nearer child first; it is pushed last.
			const float leftEntry = IntersectRayBounds(origin, inverseDirection, m_nodes[node.left].boundsMin, m_nodes[node.left].boundsMax, result.distance);
			const float rightEntry = IntersectRayBounds(origin, inverseDirection, m_nodes[node.right].boundsMin, m_nodes[node.right].boundsMax, result.distance);
			const bool leftFirst = leftEntry >= 0.0f && (rightEntry < 0.0f || leftEntry <= rightEntry);
			const int firstChild = leftFirst ? node.left : node.right;
			const int secondChild = leftFirst ? node.right : node.left;
			const float secondEntry = leftFirst ? rightEntry : leftEntry;
			if (secondEntry >= 0.0f && stackSize < 64)
			{
				stack[stackSize++] = secondChild;
			}
			if ((leftFirst ? leftEntry : rightEntry) >= 0.0f && stackSize < 64)
			{
				stack[stackSize++] = firstChild;
			}
		}
		if (result.triangle < 0)
		{
			result.distance = std::numeric_limits<float>::max();
		}
		return result;
	}

private:
	int BuildNode(int first, int count)
	{
		SNode node;
		node.first = first;
		node.count = count;
		node.boundsMin = Vec3(std::numeric_limits<float>::max());
		node.boundsMax = Vec3(-std::numeric_limits<float>::max());
		Vec3 centroidMin = node.boundsMin;
		Vec3 centroidMax = node.boundsMax;
		for (int index = first; index < first + count; ++index)
		{
			const TTriangle& triangle = m_triangles[m_order[index]];
			node.boundsMin = MinComponents(node.boundsMin, triangle.boundsMin);
			node.boundsMax = MaxComponents(node.boundsMax, triangle.boundsMax);
			centroidMin = MinComponents(centroidMin, triangle.centroid);
			centroidMax = MaxComponents(centroidMax, triangle.centroid);
		}

		const int nodeIndex = static_cast<int>(m_nodes.size());
		m_nodes.push_back(node);
		if (count <= 8)
		{
			return nodeIndex;
		}

		const Vec3 extent = centroidMax - centroidMin;
		const int axis = extent.x >= extent.y && extent.x >= extent.z ? 0 : extent.y >= extent.z ? 1 : 2;
		const int middle = first + count / 2;
		std::nth_element(
			m_order.begin() + first,
			m_order.begin() + middle,
			m_order.begin() + first + count,
			[this, axis](int left, int right)
			{
				return m_triangles[left].centroid[axis] < m_triangles[right].centroid[axis];
			});

		// Recursive insertion can reallocate m_nodes. Store child indices first so an
		// assignment target is never evaluated against storage invalidated by recursion.
		const int leftChild = BuildNode(first, middle - first);
		const int rightChild = BuildNode(middle, first + count - middle);
		m_nodes[nodeIndex].left = leftChild;
		m_nodes[nodeIndex].right = rightChild;
		m_nodes[nodeIndex].count = 0;
		return nodeIndex;
	}

	bool IsPruned(float boxDistanceSquared, float bestDistanceSquared) const
	{
		return m_pruning == EPruning::SkipEqualDistance
			? boxDistanceSquared >= bestDistanceSquared
			: boxDistanceSquared > bestDistanceSquared;
	}

	void FindClosestInNode(int nodeIndex, const Vec3& point, const Vec3* pPreferredNormal, SClosestHit& result) const
	{
		if (nodeIndex < 0 || nodeIndex >= static_cast<int>(m_nodes.size()))
		{
			return;
		}
		const SNode& node = m_nodes[nodeIndex];
		if (IsPruned(DistanceSquaredToBounds(point, node.boundsMin, node.boundsMax), result.distanceSquared))
		{
			return;
		}

		if (node.count > 0)
		{
			const int first = clamp_tpl(node.first, 0, static_cast<int>(m_order.size()));
			const int end = clamp_tpl(node.first + node.count, first, static_cast<int>(m_order.size()));
			for (int index = first; index < end; ++index)
			{
				const int triangleIndex = m_order[index];
				if (triangleIndex < 0 || triangleIndex >= static_cast<int>(m_triangles.size()))
				{
					continue;
				}
				const TTriangle& triangle = m_triangles[triangleIndex];
				if (pPreferredNormal && triangle.faceNormal.Dot(*pPreferredNormal) <= 0.0f)
				{
					continue;
				}
				Vec3 barycentric;
				const Vec3 closest = ClosestPointOnTriangle(point, triangle.position[0], triangle.position[1], triangle.position[2], barycentric);
				const float distanceSquared = (closest - point).GetLengthSquared();
				if (distanceSquared < result.distanceSquared)
				{
					result.distanceSquared = distanceSquared;
					result.triangle = triangleIndex;
					result.barycentric = barycentric;
				}
			}
			return;
		}

		if (node.left < 0 || node.left >= static_cast<int>(m_nodes.size())
			|| node.right < 0 || node.right >= static_cast<int>(m_nodes.size()))
		{
			return;
		}
		const SNode& left = m_nodes[node.left];
		const SNode& right = m_nodes[node.right];
		const float leftDistance = DistanceSquaredToBounds(point, left.boundsMin, left.boundsMax);
		const float rightDistance = DistanceSquaredToBounds(point, right.boundsMin, right.boundsMax);
		if (leftDistance < rightDistance)
		{
			FindClosestInNode(node.left, point, pPreferredNormal, result);
			FindClosestInNode(node.right, point, pPreferredNormal, result);
		}
		else
		{
			FindClosestInNode(node.right, point, pPreferredNormal, result);
			FindClosestInNode(node.left, point, pPreferredNormal, result);
		}
	}

	void IntersectTriangle(int triangleIndex, const Vec3& origin, const Vec3& direction, bool cullBackFaces, SRayHit& result) const
	{
		const TTriangle& triangle = m_triangles[triangleIndex];
		const Vec3 edge1 = triangle.position[1] - triangle.position[0];
		const Vec3 edge2 = triangle.position[2] - triangle.position[0];
		const Vec3 p = direction.Cross(edge2);
		const float determinant = edge1.Dot(p);
		if (cullBackFaces ? determinant <= 1e-12f : fabs_tpl(determinant) <= 1e-12f)
		{
			return;
		}
		const float inverseDeterminant = 1.0f / determinant;
		const Vec3 s = origin - triangle.position[0];
		const float u = s.Dot(p) * inverseDeterminant;
		if (u < 0.0f || u > 1.0f)
		{
			return;
		}
		const Vec3 q = s.Cross(edge1);
		const float v = direction.Dot(q) * inverseDeterminant;
		if (v < 0.0f || u + v > 1.0f)
		{
			return;
		}
		const float distance = edge2.Dot(q) * inverseDeterminant;
		if (distance < 0.0f || distance >= result.distance)
		{
			return;
		}
		result.distance = distance;
		result.triangle = triangleIndex;
		result.barycentric = Vec3(1.0f - u - v, u, v);
		result.frontFacing = determinant > 0.0f;
	}

private:
	const std::vector<TTriangle>& m_triangles;
	EPruning                      m_pruning;
	std::vector<int>              m_order;
	std::vector<SNode>            m_nodes;
};
} // namespace LODGeneratorBvh
// End of Code Modification - LOD Generator Shared BVH
