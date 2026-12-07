// Code Modification - LOD Generator Normal Transfer: Apply barycentrically interpolated LOD0 normals to generated LOD vertices.
#include "StdAfx.h"
#include "NormalTransferBackend.h"

#include <Cry3DEngine/IIndexedMesh.h>
#include <Cry3DEngine/IStatObj.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <unordered_map>
#include <vector>

namespace
{
struct SPositionKey
{
	uint32 component[3];

	bool operator==(const SPositionKey& other) const
	{
		return component[0] == other.component[0]
			&& component[1] == other.component[1]
			&& component[2] == other.component[2];
	}
};

struct SPositionKeyHasher
{
	size_t operator()(const SPositionKey& key) const
	{
		size_t hash = static_cast<size_t>(key.component[0]);
		hash ^= static_cast<size_t>(key.component[1]) + 0x9e3779b9u + (hash << 6) + (hash >> 2);
		hash ^= static_cast<size_t>(key.component[2]) + 0x9e3779b9u + (hash << 6) + (hash >> 2);
		return hash;
	}
};

using TReferenceNormalsByPosition = std::unordered_multimap<SPositionKey, Vec3, SPositionKeyHasher>;

struct SProjectionTriangle
{
	Vec3 position[3];
	Vec3 normal[3];
	Vec3 faceNormal;
	Vec3 boundsMin;
	Vec3 boundsMax;
	Vec3 centroid;
};

struct SBvhNode
{
	Vec3 boundsMin;
	Vec3 boundsMax;
	int left = -1;
	int right = -1;
	int first = 0;
	int count = 0;
};

struct SClosestSurface
{
	float distanceSquared = std::numeric_limits<float>::max();
	int triangle = -1;
	Vec3 barycentric = Vec3(ZERO);
};

uint32 CanonicalFloatBits(float value)
{
	// Positive and negative zero represent the same asset-space position but have
	// different bit patterns, so canonicalize zero before building the exact lookup.
	if (value == 0.0f)
	{
		value = 0.0f;
	}

	uint32 bits = 0;
	static_assert(sizeof(bits) == sizeof(value), "Position-key components must match float size.");
	memcpy(&bits, &value, sizeof(bits));
	return bits;
}

SPositionKey MakePositionKey(const Vec3& position)
{
	SPositionKey key;
	key.component[0] = CanonicalFloatBits(position.x);
	key.component[1] = CanonicalFloatBits(position.y);
	key.component[2] = CanonicalFloatBits(position.z);
	return key;
}

Vec3 ReadReferenceNormal(const CMesh& mesh, vtx_idx vertex)
{
	// Code Modification - LOD Generator Explicit Normal Transfer: The checkbox represents
	// authored vertex-normal transfer, matching the Edit Normals operation in the Max
	// reference script. Tangent-derived normals are only a compatibility fallback for
	// legacy meshes that do not retain a separate normal stream.
	if (mesh.m_pNorms)
	{
		return mesh.m_pNorms[vertex].GetN();
	}
	if (mesh.m_pTangents && mesh.GetTangentCount() == mesh.GetVertexCount())
	{
		return mesh.m_pTangents[vertex].GetN();
	}
	// End of Code Modification - LOD Generator Explicit Normal Transfer
	return Vec3(0.0f, 0.0f, 1.0f);
}

Vec3 MinComponents(const Vec3& a, const Vec3& b)
{
	return Vec3(min(a.x, b.x), min(a.y, b.y), min(a.z, b.z));
}

Vec3 MaxComponents(const Vec3& a, const Vec3& b)
{
	return Vec3(max(a.x, b.x), max(a.y, b.y), max(a.z, b.z));
}

float DistanceSquaredToBounds(const Vec3& point, const Vec3& boundsMin, const Vec3& boundsMax)
{
	float distanceSquared = 0.0f;
	for (int axis = 0; axis < 3; ++axis)
	{
		if (point[axis] < boundsMin[axis])
		{
			const float distance = boundsMin[axis] - point[axis];
			distanceSquared += distance * distance;
		}
		else if (point[axis] > boundsMax[axis])
		{
			const float distance = point[axis] - boundsMax[axis];
			distanceSquared += distance * distance;
		}
	}
	return distanceSquared;
}

Vec3 ClosestPointOnTriangle(const Vec3& point, const SProjectionTriangle& triangle, Vec3& barycentric)
{
	const Vec3& a = triangle.position[0];
	const Vec3& b = triangle.position[1];
	const Vec3& c = triangle.position[2];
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

class CProjectionBvh
{
public:
	explicit CProjectionBvh(const std::vector<SProjectionTriangle>& triangles)
		: m_triangles(triangles)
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

	SClosestSurface FindClosest(const Vec3& point) const
	{
		SClosestSurface result;
		FindClosestInNode(0, point, result);
		return result;
	}

private:
	int BuildNode(int first, int count)
	{
		SBvhNode node;
		node.first = first;
		node.count = count;
		node.boundsMin = Vec3(std::numeric_limits<float>::max());
		node.boundsMax = Vec3(-std::numeric_limits<float>::max());
		Vec3 centroidMin = node.boundsMin;
		Vec3 centroidMax = node.boundsMax;
		for (int index = first; index < first + count; ++index)
		{
			const SProjectionTriangle& triangle = m_triangles[m_order[index]];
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

		const int left = BuildNode(first, middle - first);
		const int right = BuildNode(middle, first + count - middle);
		m_nodes[nodeIndex].left = left;
		m_nodes[nodeIndex].right = right;
		m_nodes[nodeIndex].count = 0;
		return nodeIndex;
	}

	void FindClosestInNode(
		int nodeIndex,
		const Vec3& point,
		SClosestSurface& result) const
	{
		if (nodeIndex < 0 || nodeIndex >= static_cast<int>(m_nodes.size()))
		{
			return;
		}
		const SBvhNode& node = m_nodes[nodeIndex];
		if (DistanceSquaredToBounds(point, node.boundsMin, node.boundsMax) > result.distanceSquared)
		{
			return;
		}

		if (node.count > 0)
		{
			for (int index = node.first; index < node.first + node.count; ++index)
			{
				const int triangleIndex = m_order[index];
				const SProjectionTriangle& triangle = m_triangles[triangleIndex];
				Vec3 barycentric;
				const Vec3 closestPoint = ClosestPointOnTriangle(point, triangle, barycentric);
				const float distanceSquared = (closestPoint - point).GetLengthSquared();
				if (distanceSquared < result.distanceSquared)
				{
					result.distanceSquared = distanceSquared;
					result.triangle = triangleIndex;
					result.barycentric = barycentric;
				}
			}
			return;
		}

		const float leftDistance = DistanceSquaredToBounds(
			point, m_nodes[node.left].boundsMin, m_nodes[node.left].boundsMax);
		const float rightDistance = DistanceSquaredToBounds(
			point, m_nodes[node.right].boundsMin, m_nodes[node.right].boundsMax);
		if (leftDistance < rightDistance)
		{
			FindClosestInNode(node.left, point, result);
			FindClosestInNode(node.right, point, result);
		}
		else
		{
			FindClosestInNode(node.right, point, result);
			FindClosestInNode(node.left, point, result);
		}
	}

private:
	const std::vector<SProjectionTriangle>& m_triangles;
	std::vector<int> m_order;
	std::vector<SBvhNode> m_nodes;
};

void AppendReferenceMesh(
	const CMesh& mesh,
	const Matrix34& transform,
	std::vector<SProjectionTriangle>& triangles,
	TReferenceNormalsByPosition& exactNormals)
{
	if (!mesh.m_pPositions || !mesh.m_pIndices || mesh.GetIndexCount() < 3)
	{
		return;
	}

	const Matrix33 normalTransform = Matrix33(transform).GetInverted().GetTransposed();
	// Code Modification - LOD Generator Exact Decimation Normal Transfer: Meshoptimizer's
	// current index-only simplification retains LOD0 vertex positions. Preserve that
	// correspondence so surviving vertices receive the exact authored LOD0 normal instead
	// of an arbitrary adjacent-face result. Multiple normals at the same position remain
	// available for hard-edge selection using the target's geometric normal.
	for (int vertex = 0; vertex < mesh.GetVertexCount(); ++vertex)
	{
		const Vec3 position = transform.TransformPoint(mesh.m_pPositions[vertex]);
		const Vec3 normal = normalTransform.TransformVector(
			ReadReferenceNormal(mesh, static_cast<vtx_idx>(vertex)))
			.GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
		exactNormals.emplace(MakePositionKey(position), normal);
	}
	// End of Code Modification - LOD Generator Exact Decimation Normal Transfer

	for (int index = 0; index + 2 < mesh.GetIndexCount(); index += 3)
	{
		const vtx_idx indices[3] =
		{
			mesh.m_pIndices[index + 0],
			mesh.m_pIndices[index + 1],
			mesh.m_pIndices[index + 2]
		};
		if (indices[0] >= mesh.GetVertexCount()
			|| indices[1] >= mesh.GetVertexCount()
			|| indices[2] >= mesh.GetVertexCount())
		{
			continue;
		}

		SProjectionTriangle triangle;
		for (int corner = 0; corner < 3; ++corner)
		{
			triangle.position[corner] = transform.TransformPoint(mesh.m_pPositions[indices[corner]]);
			triangle.normal[corner] = normalTransform.TransformVector(
				ReadReferenceNormal(mesh, indices[corner]))
				.GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
		}
		triangle.faceNormal = (triangle.position[1] - triangle.position[0])
			.Cross(triangle.position[2] - triangle.position[0])
			.GetNormalizedSafe(triangle.normal[0]);
		triangle.boundsMin = MinComponents(
			triangle.position[0], MinComponents(triangle.position[1], triangle.position[2]));
		triangle.boundsMax = MaxComponents(
			triangle.position[0], MaxComponents(triangle.position[1], triangle.position[2]));
		triangle.centroid = (triangle.position[0] + triangle.position[1] + triangle.position[2]) / 3.0f;
		triangles.push_back(triangle);
	}
}

bool BuildReferenceGeometry(
	IStatObj* pReference,
	std::vector<SProjectionTriangle>& triangles,
	TReferenceNormalsByPosition& exactNormals)
{
	IIndexedMesh* pRootIndexedMesh = pReference->GetIndexedMesh(true);
	CMesh* pRootMesh = pRootIndexedMesh ? pRootIndexedMesh->GetMesh() : nullptr;
	if (pRootMesh)
	{
		AppendReferenceMesh(*pRootMesh, Matrix34(IDENTITY), triangles, exactNormals);
	}

	for (int subObjectIndex = 0; subObjectIndex < pReference->GetSubObjectCount(); ++subObjectIndex)
	{
		IStatObj::SSubObject* pSubObject = pReference->GetSubObject(subObjectIndex);
		if (!pSubObject || pSubObject->bHidden
			|| pSubObject->nType != STATIC_SUB_OBJECT_MESH || !pSubObject->pStatObj)
		{
			continue;
		}
		IIndexedMesh* pIndexedMesh = pSubObject->pStatObj->GetIndexedMesh(true);
		CMesh* pMesh = pIndexedMesh ? pIndexedMesh->GetMesh() : nullptr;
		if (pMesh)
		{
			AppendReferenceMesh(*pMesh, pSubObject->tm, triangles, exactNormals);
		}
	}
	return !triangles.empty() && !exactNormals.empty();
}

void RebuildTangents(CMesh& mesh)
{
	const int vertexCount = mesh.GetVertexCount();
	if (!mesh.m_pPositions || !mesh.m_pNorms || !mesh.m_pTexCoord
		|| !mesh.m_pIndices || vertexCount <= 0)
	{
		mesh.ReallocStream(CMesh::TANGENTS, 0);
		mesh.ReallocStream(CMesh::QTANGENTS, 0);
		return;
	}

	std::vector<Vec3> tangents(vertexCount, Vec3(ZERO));
	std::vector<Vec3> bitangents(vertexCount, Vec3(ZERO));
	for (int index = 0; index + 2 < mesh.GetIndexCount(); index += 3)
	{
		const vtx_idx i0 = mesh.m_pIndices[index + 0];
		const vtx_idx i1 = mesh.m_pIndices[index + 1];
		const vtx_idx i2 = mesh.m_pIndices[index + 2];
		const Vec3 edge1 = mesh.m_pPositions[i1] - mesh.m_pPositions[i0];
		const Vec3 edge2 = mesh.m_pPositions[i2] - mesh.m_pPositions[i0];
		const Vec2 delta1 = mesh.m_pTexCoord[i1].GetUV() - mesh.m_pTexCoord[i0].GetUV();
		const Vec2 delta2 = mesh.m_pTexCoord[i2].GetUV() - mesh.m_pTexCoord[i0].GetUV();
		const float determinant = delta1.x * delta2.y - delta1.y * delta2.x;
		if (fabs_tpl(determinant) < 1e-12f)
		{
			continue;
		}
		const float inverse = 1.0f / determinant;
		const Vec3 tangent = (edge1 * delta2.y - edge2 * delta1.y) * inverse;
		const Vec3 bitangent = (edge2 * delta1.x - edge1 * delta2.x) * inverse;
		tangents[i0] += tangent;
		tangents[i1] += tangent;
		tangents[i2] += tangent;
		bitangents[i0] += bitangent;
		bitangents[i1] += bitangent;
		bitangents[i2] += bitangent;
	}

	mesh.ReallocStream(CMesh::TANGENTS, vertexCount);
	mesh.ReallocStream(CMesh::QTANGENTS, 0);
	for (int vertex = 0; vertex < vertexCount; ++vertex)
	{
		const Vec3 normal = mesh.m_pNorms[vertex].GetN()
			.GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
		Vec3 tangent = tangents[vertex] - normal * normal.Dot(tangents[vertex]);
		tangent.NormalizeSafe(Vec3(1.0f, 0.0f, 0.0f));
		const float handedness =
			tangent.Cross(bitangents[vertex]).Dot(normal) < 0.0f ? -1.0f : 1.0f;
		const Vec3 bitangent = normal.Cross(tangent)
			.GetNormalizedSafe(Vec3(0.0f, 1.0f, 0.0f)) * handedness;
		mesh.m_pTangents[vertex] = SMeshTangents(tangent, bitangent, normal);
	}
}
}

bool CNormalTransferBackend::Transfer(
	IStatObj* pReferenceLod0,
	IStatObj* pTargetLod,
	SNormalTransferResult& result) const
{
	result = SNormalTransferResult();
	IIndexedMesh* pTargetIndexedMesh = pTargetLod ? pTargetLod->GetIndexedMesh(false) : nullptr;
	CMesh* pTargetMesh = pTargetIndexedMesh ? pTargetIndexedMesh->GetMesh() : nullptr;
	if (!pReferenceLod0 || !pTargetMesh || !pTargetMesh->m_pPositions
		|| !pTargetMesh->m_pNorms || pTargetMesh->GetVertexCount() <= 0)
	{
		result.errorMessage = "Normal transfer requires LOD0 and a directly indexed generated LOD.";
		return false;
	}

	std::vector<SProjectionTriangle> sourceTriangles;
	TReferenceNormalsByPosition exactNormals;
	if (!BuildReferenceGeometry(pReferenceLod0, sourceTriangles, exactNormals))
	{
		result.errorMessage = "LOD0 does not expose reference triangles for normal transfer.";
		return false;
	}

	CProjectionBvh projectionBvh(sourceTriangles);
	CMesh outputMesh;
	outputMesh.CopyFrom(*pTargetMesh);
	for (int vertex = 0; vertex < outputMesh.GetVertexCount(); ++vertex)
	{
		const Vec3 currentNormal = outputMesh.m_pNorms[vertex].GetN()
			.GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
		Vec3 transferredNormal(ZERO);

		// Code Modification - LOD Generator Exact Decimation Normal Transfer: Prefer an
		// exact LOD0 vertex correspondence for the current decimator. At a hard edge,
		// choose among coincident authored normals using the target geometry only to
		// identify the correct side; the stored result remains the unmodified LOD0 normal.
		const auto exactRange = exactNormals.equal_range(
			MakePositionKey(outputMesh.m_pPositions[vertex]));
		float bestAlignment = -std::numeric_limits<float>::max();
		bool exactMatch = false;
		for (auto candidate = exactRange.first; candidate != exactRange.second; ++candidate)
		{
			const float alignment = candidate->second.Dot(currentNormal);
			if (!exactMatch || alignment > bestAlignment)
			{
				exactMatch = true;
				bestAlignment = alignment;
				transferredNormal = candidate->second;
			}
		}
		// End of Code Modification - LOD Generator Exact Decimation Normal Transfer

		if (exactMatch)
		{
			outputMesh.m_pNorms[vertex] = SMeshNormal(transferredNormal);
			++result.transferredVertices;
			continue;
		}

		// Code Modification - LOD Generator Max-Compatible Projection: The Max
		// reference script performs an unconditional double-sided closest-face
		// query. Do not bias the selected LOD0 face using the already simplified
		// target normal, because that can project from a different surface patch.
		const SClosestSurface closest =
			projectionBvh.FindClosest(outputMesh.m_pPositions[vertex]);
		// End of Code Modification - LOD Generator Max-Compatible Projection
		if (closest.triangle < 0)
		{
			continue;
		}

		const SProjectionTriangle& source = sourceTriangles[closest.triangle];
		transferredNormal =
			source.normal[0] * closest.barycentric.x
			+ source.normal[1] * closest.barycentric.y
			+ source.normal[2] * closest.barycentric.z;
		transferredNormal.NormalizeSafe(currentNormal);
		outputMesh.m_pNorms[vertex] = SMeshNormal(transferredNormal);
		++result.transferredVertices;
	}

	if (result.transferredVertices <= 0)
	{
		result.errorMessage = "No target vertices could be projected onto LOD0.";
		return false;
	}

	// Tangents belong to the target topology and UVs, so only normals are transferred.
	RebuildTangents(outputMesh);
	pTargetIndexedMesh->SetMesh(outputMesh);
	pTargetIndexedMesh->CalcBBox();
	pTargetIndexedMesh->Optimize();
	pTargetLod->Invalidate(false);
	return true;
}
// End of Code Modification - LOD Generator Normal Transfer
