// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator: Generate non-destructive static-mesh previews while preserving vertex streams and material subset boundaries.
#include "StdAfx.h"
#include "MeshoptimizerBackend.h"
#include "LODGeneratorTasks.h" // Code Modification - LOD Generator Background Tasks: main-thread dispatch.

#include <Cry3DEngine/I3DEngine.h>
#include <Cry3DEngine/IIndexedMesh.h>
#include <Cry3DEngine/IStatObj.h>

#include <meshoptimizer.h>

#include <algorithm>
#include <limits>
#include <vector>

namespace
{
struct SVertexAttributes
{
	float normal[3];
	float uv[2];
};

struct SMeshPart
{
	CMesh* pMesh = nullptr;
	Matrix34 transform = Matrix34(IDENTITY);
};

// Code Modification - LOD Generator Simplified Normals: A decimated mesh must
// have its own geometric normals when LOD0 normal transfer is disabled. Merely
// copying the retained source-vertex normals made the transfer checkbox produce
// the same result in both states and hid the shading introduced by simplification.
void RebuildNormals(CMesh& mesh)
{
	const int vertexCount = mesh.GetVertexCount();
	if (!mesh.m_pPositions || !mesh.m_pIndices || vertexCount <= 0)
	{
		mesh.ReallocStream(CMesh::NORMALS, 0);
		return;
	}

	std::vector<Vec3> accumulatedNormals(vertexCount, Vec3(ZERO));
	for (int index = 0; index + 2 < mesh.GetIndexCount(); index += 3)
	{
		const vtx_idx i0 = mesh.m_pIndices[index + 0];
		const vtx_idx i1 = mesh.m_pIndices[index + 1];
		const vtx_idx i2 = mesh.m_pIndices[index + 2];
		if (i0 >= vertexCount || i1 >= vertexCount || i2 >= vertexCount)
		{
			continue;
		}

		// The unnormalized cross product is area weighted, preventing tiny
		// triangles from dominating the normal of a shared target vertex.
		const Vec3 faceNormal =
			(mesh.m_pPositions[i1] - mesh.m_pPositions[i0])
				.Cross(mesh.m_pPositions[i2] - mesh.m_pPositions[i0]);
		if (faceNormal.GetLengthSquared() <= 1e-20f)
		{
			continue;
		}
		accumulatedNormals[i0] += faceNormal;
		accumulatedNormals[i1] += faceNormal;
		accumulatedNormals[i2] += faceNormal;
	}

	mesh.ReallocStream(CMesh::NORMALS, vertexCount);
	for (int vertex = 0; vertex < vertexCount; ++vertex)
	{
		const Vec3 normal = accumulatedNormals[vertex]
			.GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
		mesh.m_pNorms[vertex] = SMeshNormal(normal);
	}
}
// End of Code Modification - LOD Generator Simplified Normals

void RebuildTangents(CMesh& mesh)
{
	const int vertexCount = mesh.GetVertexCount();
	if (!mesh.m_pPositions || !mesh.m_pNorms || !mesh.m_pTexCoord || !mesh.m_pIndices || vertexCount <= 0)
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
		const Vec3 normal = mesh.m_pNorms[vertex].GetN().GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
		Vec3 tangent = tangents[vertex] - normal * normal.Dot(tangents[vertex]);
		tangent.NormalizeSafe(Vec3(1.0f, 0.0f, 0.0f));
		// Code Modification - LOD Generator Tangent Basis: Illum reconstructs the vertex
		// normal from T x B, so force the stored basis to agree exactly with the normal stream.
		const float handedness = tangent.Cross(bitangents[vertex]).Dot(normal) < 0.0f ? -1.0f : 1.0f;
		const Vec3 bitangent = normal.Cross(tangent).GetNormalizedSafe(Vec3(0.0f, 1.0f, 0.0f)) * handedness;
		mesh.m_pTangents[vertex] = SMeshTangents(tangent, bitangent, normal);
		// End of Code Modification - LOD Generator Tangent Basis
	}
}

void UpdateSubsetBounds(SMeshSubset& subset, const CMesh& mesh)
{
	AABB bounds;
	bounds.Reset();
	for (int index = 0; index < subset.nNumIndices; ++index)
	{
		bounds.Add(mesh.m_pPositions[mesh.m_pIndices[subset.nFirstIndexId + index]]);
	}
	if (bounds.IsReset())
	{
		subset.vCenter = Vec3(ZERO);
		subset.fRadius = 0.0f;
		return;
	}

	subset.vCenter = bounds.GetCenter();
	subset.fRadius = 0.0f;
	for (int index = 0; index < subset.nNumIndices; ++index)
	{
		const Vec3& position = mesh.m_pPositions[mesh.m_pIndices[subset.nFirstIndexId + index]];
		subset.fRadius = max(subset.fRadius, position.GetDistance(subset.vCenter));
	}
}

bool CollectMeshParts(IStatObj* pSource, std::vector<SMeshPart>& parts)
{
	IIndexedMesh* pRootIndexedMesh = pSource->GetIndexedMesh(true);
	CMesh* pRootMesh = pRootIndexedMesh ? pRootIndexedMesh->GetMesh() : nullptr;
	if (pRootMesh && pRootMesh->m_pPositions && pRootMesh->m_pIndices)
	{
		parts.push_back({ pRootMesh, Matrix34(IDENTITY) });
	}

	for (int subObjectIndex = 0; subObjectIndex < pSource->GetSubObjectCount(); ++subObjectIndex)
	{
		IStatObj::SSubObject* pSubObject = pSource->GetSubObject(subObjectIndex);
		if (!pSubObject || pSubObject->bHidden || pSubObject->nType != STATIC_SUB_OBJECT_MESH || !pSubObject->pStatObj)
		{
			continue;
		}

		// Compound CGFs commonly retain only their render mesh after loading. Requesting
		// the indexed representation mirrors the native editor export workflow.
		IIndexedMesh* pIndexedMesh = pSubObject->pStatObj->GetIndexedMesh(true);
		CMesh* pMesh = pIndexedMesh ? pIndexedMesh->GetMesh() : nullptr;
		if (pMesh && pMesh->m_pPositions && pMesh->m_pIndices)
		{
			parts.push_back({ pMesh, pSubObject->tm });
		}
	}
	return !parts.empty();
}

bool FlattenMeshParts(const std::vector<SMeshPart>& parts, CMesh& outputMesh, string& errorMessage)
{
	// Code Modification - LOD Generator Mesh Validation: Validate aggregate sizes before narrowing them to CGF stream/index types.
	uint64 totalVertices = 0;
	uint64 totalIndices = 0;
	bool hasTexCoords = false;
	bool hasColor0 = false;
	bool hasColor1 = false;
	for (const SMeshPart& part : parts)
	{
		const int partVertexCount = part.pMesh->GetVertexCount();
		const int partIndexCount = part.pMesh->GetIndexCount();
		if (partVertexCount < 0 || partIndexCount < 0)
		{
			errorMessage = "The source CGF contains invalid mesh stream sizes.";
			return false;
		}

		totalVertices += static_cast<uint64>(partVertexCount);
		totalIndices += static_cast<uint64>(partIndexCount);
		hasTexCoords |= part.pMesh->m_pTexCoord && part.pMesh->GetTexCoordCount() == part.pMesh->GetVertexCount();
		hasColor0 |= part.pMesh->m_pColor0 != nullptr;
		hasColor1 |= part.pMesh->m_pColor1 != nullptr;
	}
	if (totalVertices <= 0 || totalIndices < 3)
	{
		errorMessage = "The compound CGF does not contain simplifiable render triangles.";
		return false;
	}
	if ((totalVertices - 1) > static_cast<uint64>(std::numeric_limits<vtx_idx>::max()))
	{
		errorMessage = "The flattened compound CGF exceeds the vertex-index range supported by this engine build.";
		return false;
	}
	if (totalVertices > static_cast<uint64>(std::numeric_limits<int>::max())
		|| totalIndices > static_cast<uint64>(std::numeric_limits<int>::max()))
	{
		errorMessage = "The flattened compound CGF exceeds the mesh stream size supported by the editor.";
		return false;
	}

	const int flattenedVertexCount = static_cast<int>(totalVertices);
	const int flattenedIndexCount = static_cast<int>(totalIndices);
	outputMesh.ReallocStream(CMesh::POSITIONS, flattenedVertexCount);
	outputMesh.ReallocStream(CMesh::NORMALS, flattenedVertexCount);
	outputMesh.ReallocStream(CMesh::INDICES, flattenedIndexCount);
	if (hasTexCoords)
	{
		outputMesh.SetTexCoordsCount(flattenedVertexCount);
	}
	if (hasColor0)
	{
		outputMesh.ReallocStream(CMesh::COLORS_0, flattenedVertexCount);
	}
	if (hasColor1)
	{
		outputMesh.ReallocStream(CMesh::COLORS_1, flattenedVertexCount);
	}
	// End of Code Modification - LOD Generator Mesh Validation
	outputMesh.m_bbox.Reset();

	int vertexOffset = 0;
	int indexOffset = 0;
	for (const SMeshPart& part : parts)
	{
		const CMesh& sourceMesh = *part.pMesh;
		const int vertexCount = sourceMesh.GetVertexCount();
		const int indexCount = sourceMesh.GetIndexCount();
		const Matrix33 normalTransform = Matrix33(part.transform).GetInverted().GetTransposed();

		for (int vertex = 0; vertex < vertexCount; ++vertex)
		{
			const int outputVertex = vertexOffset + vertex;
			const Vec3 position = part.transform.TransformPoint(sourceMesh.m_pPositions[vertex]);
			const Vec3 sourceNormal = sourceMesh.m_pNorms
				? sourceMesh.m_pNorms[vertex].GetN()
				: Vec3(0.0f, 0.0f, 1.0f);
			const Vec3 normal = normalTransform.TransformVector(sourceNormal).GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
			outputMesh.m_pPositions[outputVertex] = position;
			outputMesh.m_pNorms[outputVertex] = SMeshNormal(normal);
			outputMesh.m_bbox.Add(position);
			if (hasTexCoords)
			{
				outputMesh.m_pTexCoord[outputVertex] = sourceMesh.m_pTexCoord && vertex < sourceMesh.GetTexCoordCount()
					? sourceMesh.m_pTexCoord[vertex]
					: SMeshTexCoord(Vec2(ZERO));
			}
			if (hasColor0)
			{
				outputMesh.m_pColor0[outputVertex] = sourceMesh.m_pColor0
					? sourceMesh.m_pColor0[vertex]
					: SMeshColor(255, 255, 255, 255);
			}
			if (hasColor1)
			{
				outputMesh.m_pColor1[outputVertex] = sourceMesh.m_pColor1
					? sourceMesh.m_pColor1[vertex]
					: SMeshColor(255, 255, 255, 255);
			}
		}

		for (int index = 0; index < indexCount; ++index)
		{
			// Code Modification - LOD Generator Mesh Validation: Reject malformed source indices before offsetting and narrowing.
			const uint64 sourceIndex = static_cast<uint64>(sourceMesh.m_pIndices[index]);
			const uint64 flattenedIndex = static_cast<uint64>(vertexOffset) + sourceIndex;
			if (sourceIndex >= static_cast<uint64>(vertexCount)
				|| flattenedIndex > static_cast<uint64>(std::numeric_limits<vtx_idx>::max()))
			{
				errorMessage = "The source CGF contains an invalid or unsupported vertex index.";
				return false;
			}
			outputMesh.m_pIndices[indexOffset + index] = static_cast<vtx_idx>(flattenedIndex);
			// End of Code Modification - LOD Generator Mesh Validation
		}
		if (Matrix33(part.transform).Determinant() < 0.0f)
		{
			for (int index = 0; index + 2 < indexCount; index += 3)
			{
				std::swap(outputMesh.m_pIndices[indexOffset + index + 1], outputMesh.m_pIndices[indexOffset + index + 2]);
			}
		}

		if (sourceMesh.m_subsets.empty())
		{
			SMeshSubset subset;
			subset.nFirstIndexId = indexOffset;
			subset.nNumIndices = indexCount;
			subset.nFirstVertId = vertexOffset;
			subset.nNumVerts = vertexCount;
			subset.nPhysicalizeType = PHYS_GEOM_TYPE_NONE;
			outputMesh.m_subsets.push_back(subset);
		}
		else
		{
			for (const SMeshSubset& sourceSubset : sourceMesh.m_subsets)
			{
				SMeshSubset subset = sourceSubset;
				subset.nFirstIndexId += indexOffset;
				subset.nFirstVertId += vertexOffset;
				subset.nPhysicalizeType = PHYS_GEOM_TYPE_NONE;
				outputMesh.m_subsets.push_back(subset);
			}
		}
		vertexOffset += vertexCount;
		indexOffset += indexCount;
	}

	for (SMeshSubset& subset : outputMesh.m_subsets)
	{
		UpdateSubsetBounds(subset, outputMesh);
	}
	RebuildTangents(outputMesh);
	return true;
}

void BuildVertexAttributes(const CMesh& mesh, std::vector<SVertexAttributes>& attributes)
{
	const int vertexCount = mesh.GetVertexCount();
	attributes.resize(vertexCount);

	for (int vertex = 0; vertex < vertexCount; ++vertex)
	{
		const Vec3 normal = mesh.m_pNorms ? mesh.m_pNorms[vertex].GetN() : Vec3(0.0f, 0.0f, 1.0f);
		const Vec2 uv = mesh.m_pTexCoord && vertex < mesh.GetTexCoordCount()
			? mesh.m_pTexCoord[vertex].GetUV()
			: Vec2(ZERO);

		attributes[vertex].normal[0] = normal.x;
		attributes[vertex].normal[1] = normal.y;
		attributes[vertex].normal[2] = normal.z;
		attributes[vertex].uv[0] = uv.x;
		attributes[vertex].uv[1] = uv.y;
	}
}

void UpdateSubsetVertexRange(SMeshSubset& subset, const vtx_idx* pIndices)
{
	if (subset.nNumIndices <= 0)
	{
		subset.nFirstVertId = 0;
		subset.nNumVerts = 0;
		return;
	}

	int firstVertex = std::numeric_limits<int>::max();
	int lastVertex = 0;
	for (int index = 0; index < subset.nNumIndices; ++index)
	{
		const int vertex = pIndices[subset.nFirstIndexId + index];
		firstVertex = min(firstVertex, vertex);
		lastVertex = max(lastVertex, vertex);
	}

	subset.nFirstVertId = firstVertex;
	subset.nNumVerts = lastVertex - firstVertex + 1;
}

void CompactVertexStreams(CMesh& mesh, std::vector<vtx_idx>& indices, int sourceVertexCount)
{
	std::vector<unsigned int> oldToNew(sourceVertexCount, std::numeric_limits<unsigned int>::max());
	std::vector<unsigned int> newToOld;
	newToOld.reserve(sourceVertexCount);

	// First-use ordering both removes unreferenced vertices and improves post-transform vertex locality.
	for (vtx_idx& index : indices)
	{
		const unsigned int oldIndex = index;
		if (oldToNew[oldIndex] == std::numeric_limits<unsigned int>::max())
		{
			oldToNew[oldIndex] = static_cast<unsigned int>(newToOld.size());
			newToOld.push_back(oldIndex);
		}
		index = static_cast<vtx_idx>(oldToNew[oldIndex]);
	}

	const int compactVertexCount = static_cast<int>(newToOld.size());
	for (int stream = 0; stream < CMesh::LAST_STREAM; ++stream)
	{
		if (stream == CMesh::INDICES || stream == CMesh::FACES || stream == CMesh::TOPOLOGY_IDS
			|| mesh.m_streamSize[stream] != sourceVertexCount)
		{
			continue;
		}

		void* pSourceStream = nullptr;
		int elementSize = 0;
		mesh.GetStreamInfo(stream, pSourceStream, elementSize);
		if (!pSourceStream || elementSize <= 0)
		{
			continue;
		}

		std::vector<unsigned char> compactStream(static_cast<size_t>(compactVertexCount) * elementSize);
		for (int newIndex = 0; newIndex < compactVertexCount; ++newIndex)
		{
			memcpy(
				compactStream.data() + static_cast<size_t>(newIndex) * elementSize,
				static_cast<const unsigned char*>(pSourceStream) + static_cast<size_t>(newToOld[newIndex]) * elementSize,
				elementSize);
		}

		mesh.ReallocStream(stream, compactVertexCount);
		void* pDestinationStream = nullptr;
		mesh.GetStreamInfo(stream, pDestinationStream, elementSize);
		memcpy(pDestinationStream, compactStream.data(), compactStream.size());
		if (stream == CMesh::TEXCOORDS)
		{
			mesh.m_nCoorCount = compactVertexCount;
		}
	}
}
}

bool CMeshoptimizerBackend::Generate(IStatObj* pSource, const SMeshoptimizerSettings& settings, SMeshoptimizerResult& result) const
{
	result = SMeshoptimizerResult();
	if (!pSource)
	{
		result.errorMessage = "No source static object was provided.";
		return false;
	}

	// Code Modification - LOD Generator Background Tasks: Engine meshes are gathered and copied on the main
	// thread; simplification below runs on the calling worker using only the flattened copy.
	CMesh flattenedMesh;
	string flattenError;
	bool hasParts = false;
	bool flattened = false;
	LODGeneratorTasks::RunOnMainThread([&]()
	{
		std::vector<SMeshPart> meshParts;
		hasParts = CollectMeshParts(pSource, meshParts);
		flattened = hasParts && FlattenMeshParts(meshParts, flattenedMesh, flattenError);
	});
	if (!hasParts)
	{
		result.errorMessage = "The source CGF does not contain accessible indexed render meshes.";
		return false;
	}

	if (!flattened)
	{
		result.errorMessage = flattenError;
		return false;
	}
	// End of Code Modification - LOD Generator Background Tasks
	CMesh* pSourceMesh = &flattenedMesh;
	const int vertexCount = pSourceMesh->GetVertexCount();
	const int indexCount = pSourceMesh->GetIndexCount();
	if (vertexCount <= 0 || indexCount < 3)
	{
		result.errorMessage = "The source mesh has no simplifiable triangles.";
		return false;
	}

	std::vector<SVertexAttributes> attributes;
	BuildVertexAttributes(*pSourceMesh, attributes);
	const float attributeWeights[5] =
	{
		settings.normalWeight,
		settings.normalWeight,
		settings.normalWeight,
		settings.uvWeight,
		settings.uvWeight
	};

	unsigned int options = 0;
	if (settings.protectBorders)
	{
		options |= meshopt_SimplifyLockBorder;
	}
	if (settings.permissive)
	{
		options |= meshopt_SimplifyPermissive;
	}
	if (settings.regularize)
	{
		options |= meshopt_SimplifyRegularize;
	}
	if (settings.pruneComponents)
	{
		options |= meshopt_SimplifyPrune;
	}

	std::vector<vtx_idx> simplifiedIndices;
	simplifiedIndices.reserve(indexCount);
	DynArray<SMeshSubset> outputSubsets = pSourceMesh->m_subsets;
	float maximumResultError = 0.0f;

	if (outputSubsets.empty())
	{
		SMeshSubset subset;
		subset.nFirstIndexId = 0;
		subset.nNumIndices = indexCount;
		subset.nFirstVertId = 0;
		subset.nNumVerts = vertexCount;
		outputSubsets.push_back(subset);
	}

	for (SMeshSubset& subset : outputSubsets)
	{
		if (subset.nNumIndices < 3)
		{
			subset.nFirstIndexId = static_cast<int>(simplifiedIndices.size());
			subset.nNumIndices = 0;
			continue;
		}

		std::vector<unsigned int> sourceIndices(subset.nNumIndices);
		for (int index = 0; index < subset.nNumIndices; ++index)
		{
			sourceIndices[index] = pSourceMesh->m_pIndices[subset.nFirstIndexId + index];
		}

		const size_t triangleCount = sourceIndices.size() / 3;
		const size_t targetTriangles = std::max<size_t>(1, static_cast<size_t>(floorf(triangleCount * settings.targetRatio + 0.5f)));
		const size_t targetIndexCount = std::min(sourceIndices.size(), targetTriangles * 3);
		std::vector<unsigned int> outputIndices(sourceIndices.size());
		float subsetResultError = 0.0f;

		const size_t outputIndexCount = meshopt_simplifyWithAttributes(
			outputIndices.data(),
			sourceIndices.data(),
			sourceIndices.size(),
			reinterpret_cast<const float*>(pSourceMesh->m_pPositions),
			vertexCount,
			sizeof(Vec3),
			reinterpret_cast<const float*>(attributes.data()),
			sizeof(SVertexAttributes),
			attributeWeights,
			5,
			nullptr,
			targetIndexCount,
			settings.maximumError,
			options,
			&subsetResultError);

		const int outputFirstIndex = static_cast<int>(simplifiedIndices.size());
		for (size_t index = 0; index < outputIndexCount; ++index)
		{
			if (outputIndices[index] > std::numeric_limits<vtx_idx>::max())
			{
				result.errorMessage = "The simplified mesh exceeds the CGF vertex-index range.";
				return false;
			}
			simplifiedIndices.push_back(static_cast<vtx_idx>(outputIndices[index]));
		}

		subset.nFirstIndexId = outputFirstIndex;
		subset.nNumIndices = static_cast<int>(outputIndexCount);
		subset.nPhysicalizeType = PHYS_GEOM_TYPE_NONE;
		maximumResultError = max(maximumResultError, subsetResultError);
	}

	if (simplifiedIndices.size() < 3)
	{
		result.errorMessage = "Simplification removed all renderable triangles.";
		return false;
	}

	CMesh outputMesh;
	outputMesh.CopyFrom(*pSourceMesh);
	CompactVertexStreams(outputMesh, simplifiedIndices, vertexCount);
	outputMesh.SetFaceCount(0);
	outputMesh.ReallocStream(CMesh::TOPOLOGY_IDS, 0);
	outputMesh.SetIndexCount(static_cast<int>(simplifiedIndices.size()));
	memcpy(outputMesh.m_pIndices, simplifiedIndices.data(), simplifiedIndices.size() * sizeof(vtx_idx));
	outputMesh.m_subsets = outputSubsets;
	for (SMeshSubset& subset : outputMesh.m_subsets)
	{
		UpdateSubsetVertexRange(subset, outputMesh.m_pIndices);
		UpdateSubsetBounds(subset, outputMesh);
	}
	// Code Modification - LOD Generator Tangent Integrity: The unchecked transfer
	// mode intentionally represents the simplified surface itself. Rebuild its
	// normals before its tangent basis; the optional LOD0 transfer stage can then
	// replace these normals after this backend returns.
	RebuildNormals(outputMesh);
	RebuildTangents(outputMesh);
	// End of Code Modification - LOD Generator Tangent Integrity

	// Code Modification - LOD Generator Background Tasks: Create the engine object on the main thread.
	if (LODGeneratorTasks::IsCancelRequested())
	{
		result.errorMessage = "Cancelled.";
		return false;
	}
	bool created = false;
	LODGeneratorTasks::RunOnMainThread([&]()
	{
	IStatObj* pGeneratedObject = gEnv->p3DEngine->CreateStatObj();
	IIndexedMesh* pGeneratedIndexedMesh = pGeneratedObject ? pGeneratedObject->GetIndexedMesh(true) : nullptr;
	if (!pGeneratedIndexedMesh)
	{
		result.errorMessage = "The engine could not allocate a generated indexed mesh.";
		return;
	}

	pGeneratedIndexedMesh->SetMesh(outputMesh);
	pGeneratedIndexedMesh->CalcBBox();
	pGeneratedIndexedMesh->Optimize();
	pGeneratedObject->SetMaterial(pSource->GetMaterial());
	pGeneratedObject->Invalidate(false);

	result.pStatObj = pGeneratedObject;
	created = true;
	});
	if (!created)
	{
		return false;
	}
	// End of Code Modification - LOD Generator Background Tasks
	result.resultError = maximumResultError;
	result.sourceTriangles = indexCount / 3;
	result.outputTriangles = static_cast<int>(simplifiedIndices.size() / 3);
	return true;
}
// End of Code Modification - LOD Generator
