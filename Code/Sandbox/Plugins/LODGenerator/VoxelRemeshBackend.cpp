// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator Voxel Remesh: Reconstruct a watertight or shell surface before the existing decimation and bake stages.
#include "StdAfx.h"
#include "VoxelRemeshBackend.h"
#include "LODGeneratorTasks.h" // Code Modification - LOD Generator Background Tasks: main-thread dispatch.

#include <Cry3DEngine/I3DEngine.h>
#include <Cry3DEngine/IIndexedMesh.h>
#include <Cry3DEngine/IStatObj.h>

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <queue>
#include <vector>

namespace
{
struct SSourceTriangle
{
	Vec3 p[3];
	AABB bounds;
	int materialId = 0;
};

struct SGrid
{
	int x = 0;
	int y = 0;
	int z = 0;
	Vec3 origin = Vec3(ZERO);
	float voxelSize = 1.0f;
	std::vector<uint8> values;

	size_t Index(int px, int py, int pz) const
	{
		return (static_cast<size_t>(pz) * y + py) * x + px;
	}

	bool IsInside(int px, int py, int pz) const
	{
		return px >= 0 && py >= 0 && pz >= 0 && px < x && py < y && pz < z;
	}

	Vec3 Position(int px, int py, int pz) const
	{
		return origin + Vec3(
			static_cast<float>(px) * voxelSize,
			static_cast<float>(py) * voxelSize,
			static_cast<float>(pz) * voxelSize);
	}
};

struct SOutputTriangle
{
	vtx_idx indices[3];
	int materialId = 0;
};

struct SBvhNode
{
	AABB bounds;
	int left = -1;
	int right = -1;
	int first = 0;
	int count = 0;
};

float DistanceSquaredToTriangle(const Vec3& point, const SSourceTriangle& triangle)
{
	const Vec3 ab = triangle.p[1] - triangle.p[0];
	const Vec3 ac = triangle.p[2] - triangle.p[0];
	const Vec3 ap = point - triangle.p[0];
	const float d1 = ab.Dot(ap);
	const float d2 = ac.Dot(ap);
	if (d1 <= 0.0f && d2 <= 0.0f)
	{
		return point.GetSquaredDistance(triangle.p[0]);
	}

	const Vec3 bp = point - triangle.p[1];
	const float d3 = ab.Dot(bp);
	const float d4 = ac.Dot(bp);
	if (d3 >= 0.0f && d4 <= d3)
	{
		return point.GetSquaredDistance(triangle.p[1]);
	}

	const float vc = d1 * d4 - d3 * d2;
	if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f)
	{
		const float v = d1 / (d1 - d3);
		return point.GetSquaredDistance(triangle.p[0] + ab * v);
	}

	const Vec3 cp = point - triangle.p[2];
	const float d5 = ab.Dot(cp);
	const float d6 = ac.Dot(cp);
	if (d6 >= 0.0f && d5 <= d6)
	{
		return point.GetSquaredDistance(triangle.p[2]);
	}

	const float vb = d5 * d2 - d1 * d6;
	if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f)
	{
		const float w = d2 / (d2 - d6);
		return point.GetSquaredDistance(triangle.p[0] + ac * w);
	}

	const float va = d3 * d6 - d5 * d4;
	if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f)
	{
		const Vec3 edge = triangle.p[2] - triangle.p[1];
		const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
		return point.GetSquaredDistance(triangle.p[1] + edge * w);
	}

	const Vec3 normal = ab.Cross(ac);
	const float normalLengthSquared = normal.GetLengthSquared();
	if (normalLengthSquared <= 1e-20f)
	{
		return min(
			point.GetSquaredDistance(triangle.p[0]),
			min(point.GetSquaredDistance(triangle.p[1]), point.GetSquaredDistance(triangle.p[2])));
	}
	const float distance = normal.Dot(ap);
	return distance * distance / normalLengthSquared;
}

class CSourceMaterialBvh
{
public:
	explicit CSourceMaterialBvh(const std::vector<SSourceTriangle>& triangles)
		: m_triangles(triangles)
	{
		m_order.resize(triangles.size());
		for (int index = 0; index < static_cast<int>(triangles.size()); ++index)
		{
			m_order[index] = index;
		}
		m_nodes.reserve(triangles.size() * 2);
		if (!triangles.empty())
		{
			BuildNode(0, static_cast<int>(triangles.size()));
		}
	}

	int FindMaterial(const Vec3& point) const
	{
		float nearestDistance = std::numeric_limits<float>::max();
		int nearestMaterial = 0;
		if (!m_nodes.empty())
		{
			FindNearest(0, point, nearestDistance, nearestMaterial);
		}
		return nearestMaterial;
	}

private:
	int BuildNode(int first, int count)
	{
		SBvhNode node;
		node.bounds.Reset();
		AABB centroidBounds;
		centroidBounds.Reset();
		for (int offset = 0; offset < count; ++offset)
		{
			const SSourceTriangle& triangle = m_triangles[m_order[first + offset]];
			node.bounds.Add(triangle.bounds);
			centroidBounds.Add(triangle.bounds.GetCenter());
		}

		const int nodeIndex = static_cast<int>(m_nodes.size());
		m_nodes.push_back(node);
		if (count <= 8)
		{
			m_nodes[nodeIndex].first = first;
			m_nodes[nodeIndex].count = count;
			return nodeIndex;
		}

		const Vec3 centroidExtent = centroidBounds.GetSize();
		const int axis =
			centroidExtent.x >= centroidExtent.y && centroidExtent.x >= centroidExtent.z
				? 0
				: (centroidExtent.y >= centroidExtent.z ? 1 : 2);
		const int middle = first + count / 2;
		std::nth_element(
			m_order.begin() + first,
			m_order.begin() + middle,
			m_order.begin() + first + count,
			[this, axis](int lhs, int rhs)
			{
				return m_triangles[lhs].bounds.GetCenter()[axis]
					< m_triangles[rhs].bounds.GetCenter()[axis];
			});
		const int left = BuildNode(first, middle - first);
		const int right = BuildNode(middle, first + count - middle);
		m_nodes[nodeIndex].left = left;
		m_nodes[nodeIndex].right = right;
		return nodeIndex;
	}

	void FindNearest(
		int nodeIndex,
		const Vec3& point,
		float& nearestDistance,
		int& nearestMaterial) const
	{
		const SBvhNode& node = m_nodes[nodeIndex];
		if (node.bounds.GetDistanceSqr(point) > nearestDistance)
		{
			return;
		}
		if (node.count > 0)
		{
			for (int offset = 0; offset < node.count; ++offset)
			{
				const SSourceTriangle& triangle = m_triangles[m_order[node.first + offset]];
				const float distance = DistanceSquaredToTriangle(point, triangle);
				if (distance < nearestDistance)
				{
					nearestDistance = distance;
					nearestMaterial = triangle.materialId;
				}
			}
			return;
		}

		const float leftDistance = m_nodes[node.left].bounds.GetDistanceSqr(point);
		const float rightDistance = m_nodes[node.right].bounds.GetDistanceSqr(point);
		if (leftDistance <= rightDistance)
		{
			FindNearest(node.left, point, nearestDistance, nearestMaterial);
			FindNearest(node.right, point, nearestDistance, nearestMaterial);
		}
		else
		{
			FindNearest(node.right, point, nearestDistance, nearestMaterial);
			FindNearest(node.left, point, nearestDistance, nearestMaterial);
		}
	}

private:
	const std::vector<SSourceTriangle>& m_triangles;
	std::vector<int> m_order;
	std::vector<SBvhNode> m_nodes;
};

int GetTriangleMaterial(const CMesh& mesh, int firstIndex)
{
	for (const SMeshSubset& subset : mesh.m_subsets)
	{
		if (firstIndex >= subset.nFirstIndexId
			&& firstIndex < subset.nFirstIndexId + subset.nNumIndices)
		{
			return subset.nMatID;
		}
	}
	return 0;
}

bool AppendMeshTriangles(
	const CMesh& mesh,
	const Matrix34& transform,
	std::vector<SSourceTriangle>& triangles,
	AABB& sourceBounds)
{
	if (!mesh.m_pPositions || !mesh.m_pIndices || mesh.GetIndexCount() < 3)
	{
		return false;
	}

	const bool reverseWinding = Matrix33(transform).Determinant() < 0.0f;
	for (int index = 0; index + 2 < mesh.GetIndexCount(); index += 3)
	{
		const vtx_idx sourceIndices[3] =
		{
			mesh.m_pIndices[index],
			mesh.m_pIndices[index + (reverseWinding ? 2 : 1)],
			mesh.m_pIndices[index + (reverseWinding ? 1 : 2)]
		};
		if (sourceIndices[0] >= mesh.GetVertexCount()
			|| sourceIndices[1] >= mesh.GetVertexCount()
			|| sourceIndices[2] >= mesh.GetVertexCount())
		{
			continue;
		}

		SSourceTriangle triangle;
		triangle.materialId = GetTriangleMaterial(mesh, index);
		triangle.bounds.Reset();
		for (int corner = 0; corner < 3; ++corner)
		{
			triangle.p[corner] = transform.TransformPoint(mesh.m_pPositions[sourceIndices[corner]]);
			triangle.bounds.Add(triangle.p[corner]);
			sourceBounds.Add(triangle.p[corner]);
		}
		if ((triangle.p[1] - triangle.p[0]).Cross(triangle.p[2] - triangle.p[0]).GetLengthSquared() > 1e-20f)
		{
			triangles.push_back(triangle);
		}
	}
	return true;
}

bool CollectSourceTriangles(IStatObj* pSource, std::vector<SSourceTriangle>& triangles, AABB& sourceBounds)
{
	sourceBounds.Reset();
	IIndexedMesh* pRootIndexedMesh = pSource->GetIndexedMesh(true);
	CMesh* pRootMesh = pRootIndexedMesh ? pRootIndexedMesh->GetMesh() : nullptr;
	if (pRootMesh)
	{
		AppendMeshTriangles(*pRootMesh, Matrix34(IDENTITY), triangles, sourceBounds);
	}

	for (int subObjectIndex = 0; subObjectIndex < pSource->GetSubObjectCount(); ++subObjectIndex)
	{
		IStatObj::SSubObject* pSubObject = pSource->GetSubObject(subObjectIndex);
		if (!pSubObject || pSubObject->bHidden || pSubObject->nType != STATIC_SUB_OBJECT_MESH || !pSubObject->pStatObj)
		{
			continue;
		}
		IIndexedMesh* pIndexedMesh = pSubObject->pStatObj->GetIndexedMesh(true);
		CMesh* pMesh = pIndexedMesh ? pIndexedMesh->GetMesh() : nullptr;
		if (pMesh)
		{
			AppendMeshTriangles(*pMesh, pSubObject->tm, triangles, sourceBounds);
		}
	}
	return !triangles.empty() && !sourceBounds.IsReset();
}

bool BuildGrid(const AABB& bounds, int resolution, SGrid& grid, string& errorMessage)
{
	const Vec3 extent = bounds.GetSize();
	const float longestAxis = max(extent.x, max(extent.y, extent.z));
	if (longestAxis <= 1e-6f)
	{
		errorMessage = "The source bounds are too small for voxelization.";
		return false;
	}

	const int clampedResolution = clamp_tpl(resolution, 16, 256);
	grid.voxelSize = longestAxis / static_cast<float>(clampedResolution);
	const int padding = 4;
	grid.origin = bounds.min - Vec3(static_cast<float>(padding) * grid.voxelSize);
	grid.x = static_cast<int>(ceilf(extent.x / grid.voxelSize)) + padding * 2 + 1;
	grid.y = static_cast<int>(ceilf(extent.y / grid.voxelSize)) + padding * 2 + 1;
	grid.z = static_cast<int>(ceilf(extent.z / grid.voxelSize)) + padding * 2 + 1;
	const uint64 sampleCount =
		static_cast<uint64>(grid.x) * static_cast<uint64>(grid.y) * static_cast<uint64>(grid.z);
	if (sampleCount == 0 || sampleCount > 64ull * 1024ull * 1024ull)
	{
		errorMessage = "The requested voxel grid exceeds the editor safety limit. Lower Voxel Resolution.";
		return false;
	}
	grid.values.assign(static_cast<size_t>(sampleCount), 0);
	return true;
}

void RasterizeSurface(const std::vector<SSourceTriangle>& triangles, SGrid& grid)
{
	const float halfDiagonal = grid.voxelSize * 0.9f;
	const float maximumDistanceSquared = halfDiagonal * halfDiagonal;
	for (const SSourceTriangle& triangle : triangles)
	{
		const Vec3 minimum = (triangle.bounds.min - grid.origin) / grid.voxelSize - Vec3(1.0f);
		const Vec3 maximum = (triangle.bounds.max - grid.origin) / grid.voxelSize + Vec3(1.0f);
		const int minX = clamp_tpl(static_cast<int>(floorf(minimum.x)), 0, grid.x - 1);
		const int minY = clamp_tpl(static_cast<int>(floorf(minimum.y)), 0, grid.y - 1);
		const int minZ = clamp_tpl(static_cast<int>(floorf(minimum.z)), 0, grid.z - 1);
		const int maxX = clamp_tpl(static_cast<int>(ceilf(maximum.x)), 0, grid.x - 1);
		const int maxY = clamp_tpl(static_cast<int>(ceilf(maximum.y)), 0, grid.y - 1);
		const int maxZ = clamp_tpl(static_cast<int>(ceilf(maximum.z)), 0, grid.z - 1);
		for (int z = minZ; z <= maxZ; ++z)
		{
			for (int y = minY; y <= maxY; ++y)
			{
				for (int x = minX; x <= maxX; ++x)
				{
					if (DistanceSquaredToTriangle(grid.Position(x, y, z), triangle) <= maximumDistanceSquared)
					{
						grid.values[grid.Index(x, y, z)] = 1;
					}
				}
			}
		}
	}
}

void FloodFillSolid(SGrid& grid)
{
	std::vector<uint8> outside(grid.values.size(), 0);
	std::queue<std::array<int, 3>> pending;
	auto enqueue = [&grid, &outside, &pending](int x, int y, int z)
	{
		const size_t index = grid.Index(x, y, z);
		if (!grid.values[index] && !outside[index])
		{
			outside[index] = 1;
			pending.push({ x, y, z });
		}
	};

	for (int z = 0; z < grid.z; ++z)
	{
		for (int y = 0; y < grid.y; ++y)
		{
			enqueue(0, y, z);
			enqueue(grid.x - 1, y, z);
		}
	}
	for (int z = 0; z < grid.z; ++z)
	{
		for (int x = 0; x < grid.x; ++x)
		{
			enqueue(x, 0, z);
			enqueue(x, grid.y - 1, z);
		}
	}
	for (int y = 0; y < grid.y; ++y)
	{
		for (int x = 0; x < grid.x; ++x)
		{
			enqueue(x, y, 0);
			enqueue(x, y, grid.z - 1);
		}
	}

	static const int offsets[6][3] =
	{
		{ -1, 0, 0 }, { 1, 0, 0 }, { 0, -1, 0 },
		{ 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }
	};
	while (!pending.empty())
	{
		const std::array<int, 3> current = pending.front();
		pending.pop();
		for (const auto& offset : offsets)
		{
			const int x = current[0] + offset[0];
			const int y = current[1] + offset[1];
			const int z = current[2] + offset[2];
			if (grid.IsInside(x, y, z))
			{
				enqueue(x, y, z);
			}
		}
	}

	for (size_t index = 0; index < grid.values.size(); ++index)
	{
		grid.values[index] = outside[index] ? 0 : 1;
	}
}

void Dilate(SGrid& grid, int passes)
{
	for (int pass = 0; pass < passes; ++pass)
	{
		std::vector<uint8> expanded = grid.values;
		for (int z = 1; z < grid.z - 1; ++z)
		{
			for (int y = 1; y < grid.y - 1; ++y)
			{
				for (int x = 1; x < grid.x - 1; ++x)
				{
					if (grid.values[grid.Index(x, y, z)])
					{
						continue;
					}
					expanded[grid.Index(x, y, z)] =
						grid.values[grid.Index(x - 1, y, z)]
						|| grid.values[grid.Index(x + 1, y, z)]
						|| grid.values[grid.Index(x, y - 1, z)]
						|| grid.values[grid.Index(x, y + 1, z)]
						|| grid.values[grid.Index(x, y, z - 1)]
						|| grid.values[grid.Index(x, y, z + 1)];
				}
			}
		}
		grid.values.swap(expanded);
	}
}

void Erode(SGrid& grid, int passes)
{
	for (int pass = 0; pass < passes; ++pass)
	{
		std::vector<uint8> contracted = grid.values;
		for (int z = 1; z < grid.z - 1; ++z)
		{
			for (int y = 1; y < grid.y - 1; ++y)
			{
				for (int x = 1; x < grid.x - 1; ++x)
				{
					if (!grid.values[grid.Index(x, y, z)])
					{
						continue;
					}
					contracted[grid.Index(x, y, z)] =
						grid.values[grid.Index(x - 1, y, z)]
						&& grid.values[grid.Index(x + 1, y, z)]
						&& grid.values[grid.Index(x, y - 1, z)]
						&& grid.values[grid.Index(x, y + 1, z)]
						&& grid.values[grid.Index(x, y, z - 1)]
						&& grid.values[grid.Index(x, y, z + 1)];
				}
			}
		}
		grid.values.swap(contracted);
	}
}

void SmoothGrid(SGrid& grid, int passes)
{
	for (int pass = 0; pass < passes; ++pass)
	{
		std::vector<uint8> smoothed = grid.values;
		for (int z = 1; z < grid.z - 1; ++z)
		{
			for (int y = 1; y < grid.y - 1; ++y)
			{
				for (int x = 1; x < grid.x - 1; ++x)
				{
					int occupied = 0;
					for (int dz = -1; dz <= 1; ++dz)
					{
						for (int dy = -1; dy <= 1; ++dy)
						{
							for (int dx = -1; dx <= 1; ++dx)
							{
								occupied += grid.values[grid.Index(x + dx, y + dy, z + dz)] ? 1 : 0;
							}
						}
					}
					if (occupied >= 16)
					{
						smoothed[grid.Index(x, y, z)] = 1;
					}
					else if (occupied <= 11)
					{
						smoothed[grid.Index(x, y, z)] = 0;
					}
				}
			}
		}
		grid.values.swap(smoothed);
	}
}

bool HasOpenBoundary(const std::vector<SSourceTriangle>& triangles)
{
	struct SEdge
	{
		Vec3 a;
		Vec3 b;
	};
	// The source may contain split vertices at UV or material seams. Position
	// quantization counts geometric edges instead of relying on source indices.
	std::map<string, int> edgeCounts;
	auto keyForPoint = [](const Vec3& point)
	{
		return string().Format(
			"%d,%d,%d",
			static_cast<int>(floorf(point.x * 10000.0f + 0.5f)),
			static_cast<int>(floorf(point.y * 10000.0f + 0.5f)),
			static_cast<int>(floorf(point.z * 10000.0f + 0.5f)));
	};
	for (const SSourceTriangle& triangle : triangles)
	{
		for (int edge = 0; edge < 3; ++edge)
		{
			string a = keyForPoint(triangle.p[edge]);
			string b = keyForPoint(triangle.p[(edge + 1) % 3]);
			if (b < a)
			{
				std::swap(a, b);
			}
			++edgeCounts[a + "|" + b];
		}
	}
	for (const auto& entry : edgeCounts)
	{
		if (entry.second == 1)
		{
			return true;
		}
	}
	return false;
}

bool BuildSurfaceNet(
	const SGrid& grid,
	const std::vector<SSourceTriangle>& sourceTriangles,
	std::vector<Vec3>& positions,
	std::vector<SOutputTriangle>& triangles,
	string& errorMessage)
{
	const CSourceMaterialBvh materialBvh(sourceTriangles);
	const int cellsX = grid.x - 1;
	const int cellsY = grid.y - 1;
	const int cellsZ = grid.z - 1;
	std::vector<int> cellVertices(
		static_cast<size_t>(cellsX) * cellsY * cellsZ,
		-1);
	auto cellIndex = [cellsX, cellsY](int x, int y, int z)
	{
		return (static_cast<size_t>(z) * cellsY + y) * cellsX + x;
	};
	static const int corners[8][3] =
	{
		{ 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 0, 1, 0 },
		{ 0, 0, 1 }, { 1, 0, 1 }, { 1, 1, 1 }, { 0, 1, 1 }
	};
	static const int edges[12][2] =
	{
		{ 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 },
		{ 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 },
		{ 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 }
	};

	for (int z = 0; z < cellsZ; ++z)
	{
		for (int y = 0; y < cellsY; ++y)
		{
			for (int x = 0; x < cellsX; ++x)
			{
				bool signs[8];
				int occupied = 0;
				for (int corner = 0; corner < 8; ++corner)
				{
					signs[corner] = grid.values[grid.Index(
						x + corners[corner][0],
						y + corners[corner][1],
						z + corners[corner][2])] != 0;
					occupied += signs[corner] ? 1 : 0;
				}
				if (occupied == 0 || occupied == 8)
				{
					continue;
				}

				Vec3 position(ZERO);
				int crossings = 0;
				for (const auto& edge : edges)
				{
					if (signs[edge[0]] == signs[edge[1]])
					{
						continue;
					}
					const Vec3 a = grid.Position(
						x + corners[edge[0]][0],
						y + corners[edge[0]][1],
						z + corners[edge[0]][2]);
					const Vec3 b = grid.Position(
						x + corners[edge[1]][0],
						y + corners[edge[1]][1],
						z + corners[edge[1]][2]);
					position += (a + b) * 0.5f;
					++crossings;
				}
				if (crossings <= 0)
				{
					continue;
				}
				if (positions.size() >= static_cast<size_t>(std::numeric_limits<vtx_idx>::max()))
				{
					errorMessage = "Voxel Remesh exceeds the CGF vertex-index range. Lower Voxel Resolution.";
					return false;
				}
				cellVertices[cellIndex(x, y, z)] = static_cast<int>(positions.size());
				positions.push_back(position / static_cast<float>(crossings));
			}
		}
	}

	auto emitQuad = [&positions, &triangles, &materialBvh](
		int i0, int i1, int i2, int i3, const Vec3& desiredNormal)
	{
		if (i0 < 0 || i1 < 0 || i2 < 0 || i3 < 0)
		{
			return;
		}
		int indices[4] = { i0, i1, i2, i3 };
		const Vec3 actualNormal =
			(positions[indices[1]] - positions[indices[0]])
				.Cross(positions[indices[2]] - positions[indices[0]]);
		if (actualNormal.Dot(desiredNormal) < 0.0f)
		{
			std::swap(indices[1], indices[3]);
		}
		const Vec3 center =
			(positions[indices[0]] + positions[indices[1]]
				+ positions[indices[2]] + positions[indices[3]]) * 0.25f;
		const int materialId = materialBvh.FindMaterial(center);
		SOutputTriangle first;
		first.indices[0] = static_cast<vtx_idx>(indices[0]);
		first.indices[1] = static_cast<vtx_idx>(indices[1]);
		first.indices[2] = static_cast<vtx_idx>(indices[2]);
		first.materialId = materialId;
		triangles.push_back(first);
		SOutputTriangle second;
		second.indices[0] = static_cast<vtx_idx>(indices[0]);
		second.indices[1] = static_cast<vtx_idx>(indices[2]);
		second.indices[2] = static_cast<vtx_idx>(indices[3]);
		second.materialId = materialId;
		triangles.push_back(second);
	};

	for (int z = 1; z < grid.z - 1; ++z)
	{
		for (int y = 1; y < grid.y - 1; ++y)
		{
			for (int x = 0; x < grid.x - 1; ++x)
			{
				const bool a = grid.values[grid.Index(x, y, z)] != 0;
				const bool b = grid.values[grid.Index(x + 1, y, z)] != 0;
				if (a != b)
				{
					emitQuad(
						cellVertices[cellIndex(x, y - 1, z - 1)],
						cellVertices[cellIndex(x, y, z - 1)],
						cellVertices[cellIndex(x, y, z)],
						cellVertices[cellIndex(x, y - 1, z)],
						a ? Vec3(1, 0, 0) : Vec3(-1, 0, 0));
				}
			}
		}
	}
	for (int z = 1; z < grid.z - 1; ++z)
	{
		for (int y = 0; y < grid.y - 1; ++y)
		{
			for (int x = 1; x < grid.x - 1; ++x)
			{
				const bool a = grid.values[grid.Index(x, y, z)] != 0;
				const bool b = grid.values[grid.Index(x, y + 1, z)] != 0;
				if (a != b)
				{
					emitQuad(
						cellVertices[cellIndex(x - 1, y, z - 1)],
						cellVertices[cellIndex(x - 1, y, z)],
						cellVertices[cellIndex(x, y, z)],
						cellVertices[cellIndex(x, y, z - 1)],
						a ? Vec3(0, 1, 0) : Vec3(0, -1, 0));
				}
			}
		}
	}
	for (int z = 0; z < grid.z - 1; ++z)
	{
		for (int y = 1; y < grid.y - 1; ++y)
		{
			for (int x = 1; x < grid.x - 1; ++x)
			{
				const bool a = grid.values[grid.Index(x, y, z)] != 0;
				const bool b = grid.values[grid.Index(x, y, z + 1)] != 0;
				if (a != b)
				{
					emitQuad(
						cellVertices[cellIndex(x - 1, y - 1, z)],
						cellVertices[cellIndex(x, y - 1, z)],
						cellVertices[cellIndex(x, y, z)],
						cellVertices[cellIndex(x - 1, y, z)],
						a ? Vec3(0, 0, 1) : Vec3(0, 0, -1));
				}
			}
		}
	}
	if (positions.empty() || triangles.empty())
	{
		errorMessage = "Voxelization did not produce a reconstructable surface.";
		return false;
	}
	return true;
}

void RebuildNormals(CMesh& mesh)
{
	const int vertexCount = mesh.GetVertexCount();
	std::vector<Vec3> normals(vertexCount, Vec3(ZERO));
	for (int index = 0; index + 2 < mesh.GetIndexCount(); index += 3)
	{
		const vtx_idx i0 = mesh.m_pIndices[index];
		const vtx_idx i1 = mesh.m_pIndices[index + 1];
		const vtx_idx i2 = mesh.m_pIndices[index + 2];
		const Vec3 normal =
			(mesh.m_pPositions[i1] - mesh.m_pPositions[i0])
				.Cross(mesh.m_pPositions[i2] - mesh.m_pPositions[i0]);
		normals[i0] += normal;
		normals[i1] += normal;
		normals[i2] += normal;
	}
	mesh.ReallocStream(CMesh::NORMALS, vertexCount);
	for (int vertex = 0; vertex < vertexCount; ++vertex)
	{
		mesh.m_pNorms[vertex] = SMeshNormal(
			normals[vertex].GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f)));
	}
}

void UpdateSubset(SMeshSubset& subset, const CMesh& mesh)
{
	if (subset.nNumIndices <= 0)
	{
		subset.nFirstVertId = 0;
		subset.nNumVerts = 0;
		subset.vCenter = Vec3(ZERO);
		subset.fRadius = 0.0f;
		return;
	}

	int firstVertex = std::numeric_limits<int>::max();
	int lastVertex = 0;
	AABB bounds;
	bounds.Reset();
	for (int index = 0; index < subset.nNumIndices; ++index)
	{
		const int vertex = mesh.m_pIndices[subset.nFirstIndexId + index];
		firstVertex = min(firstVertex, vertex);
		lastVertex = max(lastVertex, vertex);
		bounds.Add(mesh.m_pPositions[vertex]);
	}
	subset.nFirstVertId = firstVertex;
	subset.nNumVerts = lastVertex - firstVertex + 1;
	subset.vCenter = bounds.GetCenter();
	subset.fRadius = 0.0f;
	for (int index = 0; index < subset.nNumIndices; ++index)
	{
		const Vec3& position = mesh.m_pPositions[mesh.m_pIndices[subset.nFirstIndexId + index]];
		subset.fRadius = max(subset.fRadius, position.GetDistance(subset.vCenter));
	}
}

bool CreateStatObject(
	IStatObj* pSource,
	const std::vector<Vec3>& positions,
	const std::vector<SOutputTriangle>& triangles,
	_smart_ptr<IStatObj>& output,
	string& errorMessage)
{
	std::vector<int> materials;
	for (const SOutputTriangle& triangle : triangles)
	{
		if (std::find(materials.begin(), materials.end(), triangle.materialId) == materials.end())
		{
			materials.push_back(triangle.materialId);
		}
	}
	std::sort(materials.begin(), materials.end());

	CMesh mesh;
	mesh.ReallocStream(CMesh::POSITIONS, static_cast<int>(positions.size()));
	mesh.ReallocStream(CMesh::INDICES, static_cast<int>(triangles.size() * 3));
	mesh.SetTexCoordsCount(static_cast<int>(positions.size()));
	mesh.m_bbox.Reset();
	for (int vertex = 0; vertex < static_cast<int>(positions.size()); ++vertex)
	{
		mesh.m_pPositions[vertex] = positions[vertex];
		mesh.m_pTexCoord[vertex] = SMeshTexCoord(Vec2(ZERO));
		mesh.m_bbox.Add(positions[vertex]);
	}

	int outputIndex = 0;
	for (const int materialId : materials)
	{
		SMeshSubset subset;
		subset.nFirstIndexId = outputIndex;
		subset.nMatID = materialId;
		subset.nPhysicalizeType = PHYS_GEOM_TYPE_NONE;
		for (const SOutputTriangle& triangle : triangles)
		{
			if (triangle.materialId != materialId)
			{
				continue;
			}
			mesh.m_pIndices[outputIndex++] = triangle.indices[0];
			mesh.m_pIndices[outputIndex++] = triangle.indices[1];
			mesh.m_pIndices[outputIndex++] = triangle.indices[2];
		}
		subset.nNumIndices = outputIndex - subset.nFirstIndexId;
		mesh.m_subsets.push_back(subset);
	}
	RebuildNormals(mesh);
	for (SMeshSubset& subset : mesh.m_subsets)
	{
		UpdateSubset(subset, mesh);
	}

	// Code Modification - LOD Generator Background Tasks: Create the engine object on the main thread.
	bool created = false;
	LODGeneratorTasks::RunOnMainThread([&]()
	{
	IStatObj* pGeneratedObject = gEnv->p3DEngine->CreateStatObj();
	IIndexedMesh* pGeneratedIndexedMesh = pGeneratedObject ? pGeneratedObject->GetIndexedMesh(true) : nullptr;
	if (!pGeneratedIndexedMesh)
	{
		errorMessage = "The engine could not allocate the voxel-remeshed indexed mesh.";
		return;
	}
	pGeneratedIndexedMesh->SetMesh(mesh);
	pGeneratedIndexedMesh->CalcBBox();
	pGeneratedIndexedMesh->Optimize();
	pGeneratedObject->SetMaterial(pSource->GetMaterial());
	pGeneratedObject->Invalidate(false);
	output = pGeneratedObject;
	created = true;
	});
	return created;
	// End of Code Modification - LOD Generator Background Tasks
}
}

bool CVoxelRemeshBackend::Generate(
	IStatObj* pSource,
	const SVoxelRemeshSettings& settings,
	SVoxelRemeshResult& result) const
{
	result = SVoxelRemeshResult();
	if (!pSource)
	{
		result.errorMessage = "No source static object was provided.";
		return false;
	}

	std::vector<SSourceTriangle> sourceTriangles;
	AABB sourceBounds;
	// Code Modification - LOD Generator Background Tasks: Read the engine meshes on the main thread.
	bool collected = false;
	LODGeneratorTasks::RunOnMainThread([&]()
	{
		collected = CollectSourceTriangles(pSource, sourceTriangles, sourceBounds);
	});
	if (!collected)
	// End of Code Modification - LOD Generator Background Tasks
	{
		result.errorMessage = "The source CGF does not contain voxelizable indexed triangles.";
		return false;
	}
	result.sourceTriangles = static_cast<int>(sourceTriangles.size());

	SGrid grid;
	if (!BuildGrid(sourceBounds, settings.resolution, grid, result.errorMessage))
	{
		return false;
	}
	result.voxelSize = grid.voxelSize;
	RasterizeSurface(sourceTriangles, grid);

	const bool useShell =
		settings.surfaceMode == EVoxelSurfaceMode::Shell
		|| (settings.surfaceMode == EVoxelSurfaceMode::Auto && HasOpenBoundary(sourceTriangles));
	bool openShell = false; // Code Modification - LOD Generator Voxel Shell Fill: set when the fill leaked inside.
	if (useShell)
	{
		Dilate(grid, max(0, settings.shellThicknessVoxels - 1));
		// Code Modification - LOD Generator Voxel Shell Fill: Game meshes are rarely watertight (hidden faces are
		// deleted), so Auto picks the shell path for most props. A one-voxel shell is then cut open by smoothing and
		// shows its inner wall. Filling what the outside cannot reach keeps the shell for truly open shapes (the
		// fill leaks in and changes nothing) while turning nearly closed props into solids with one outer surface.
		const size_t shellVoxels = std::count(grid.values.begin(), grid.values.end(), 1);
		FloodFillSolid(grid);
		openShell = std::count(grid.values.begin(), grid.values.end(), 1) < shellVoxels + shellVoxels / 10;
		// End of Code Modification - LOD Generator Voxel Shell Fill
	}
	else
	{
		FloodFillSolid(grid);
	}

	// Closing merges nearby components without permanently inflating the final
	// silhouette, which is the main reason to choose voxel remesh over decimation.
	const int mergePasses = clamp_tpl(settings.mergeDistanceVoxels, 0, 8);
	if (mergePasses > 0)
	{
		Dilate(grid, mergePasses);
		Erode(grid, mergePasses);
	}
	// Code Modification - LOD Generator Voxel Shell Fill: Smoothing removes any voxel with fewer than 12 of 27
	// neighbours, which deletes a one-voxel wall outright; a shell the fill could not close keeps its walls.
	if (!openShell || settings.shellThicknessVoxels > 1)
	{
		SmoothGrid(grid, clamp_tpl(settings.smoothingPasses, 0, 4));
	}
	// End of Code Modification - LOD Generator Voxel Shell Fill

	// Code Modification - LOD Generator Cancel: The surface net is the remaining expensive stage.
	if (LODGeneratorTasks::IsCancelRequested())
	{
		result.errorMessage = "Cancelled.";
		return false;
	}
	// End of Code Modification - LOD Generator Cancel
	std::vector<Vec3> positions;
	std::vector<SOutputTriangle> outputTriangles;
	if (!BuildSurfaceNet(grid, sourceTriangles, positions, outputTriangles, result.errorMessage))
	{
		return false;
	}
	if (!CreateStatObject(pSource, positions, outputTriangles, result.pStatObj, result.errorMessage))
	{
		return false;
	}
	result.outputTriangles = static_cast<int>(outputTriangles.size());
	return true;
}
// End of Code Modification - LOD Generator Voxel Remesh
