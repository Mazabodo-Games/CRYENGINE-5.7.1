// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator UV Atlas: Unwrap generated LOD geometry and rebuild every vertex stream across atlas seams.
#include "StdAfx.h"
#include "XAtlasBackend.h"
#include "LODGeneratorTasks.h" // Code Modification - LOD Generator Background Tasks: main-thread dispatch.

#include <Cry3DEngine/I3DEngine.h>
#include <Cry3DEngine/IIndexedMesh.h>
#include <Cry3DEngine/IStatObj.h>

#include <xatlas.h>

#include <algorithm>
#include <limits>
#include <vector>

namespace
{
int FindSubsetMaterial(const CMesh& mesh, int indexOffset)
{
	for (const SMeshSubset& subset : mesh.m_subsets)
	{
		if (indexOffset >= subset.nFirstIndexId && indexOffset < subset.nFirstIndexId + subset.nNumIndices)
		{
			return subset.nMatID;
		}
	}
	return 0;
}

void RebuildVertexStreams(
	CMesh& mesh,
	const CMesh& sourceMesh,
	const std::vector<uint32>& sourceVertexXrefs)
{
	const int sourceVertexCount = sourceMesh.GetVertexCount();
	const int atlasVertexCount = static_cast<int>(sourceVertexXrefs.size());

	for (int stream = 0; stream < CMesh::LAST_STREAM; ++stream)
	{
		if (stream == CMesh::INDICES || stream == CMesh::FACES || stream == CMesh::TOPOLOGY_IDS
			|| sourceMesh.m_streamSize[stream] != sourceVertexCount)
		{
			continue;
		}

		void* pSourceStream = nullptr;
		int elementSize = 0;
		sourceMesh.GetStreamInfo(stream, pSourceStream, elementSize);
		if (!pSourceStream || elementSize <= 0)
		{
			continue;
		}

		std::vector<unsigned char> rebuiltStream(static_cast<size_t>(atlasVertexCount) * elementSize);
		for (int vertex = 0; vertex < atlasVertexCount; ++vertex)
		{
			const uint32 sourceVertex = sourceVertexXrefs[vertex];
			memcpy(
				rebuiltStream.data() + static_cast<size_t>(vertex) * elementSize,
				static_cast<const unsigned char*>(pSourceStream) + static_cast<size_t>(sourceVertex) * elementSize,
				elementSize);
		}

		mesh.ReallocStream(stream, atlasVertexCount);
		void* pDestinationStream = nullptr;
		mesh.GetStreamInfo(stream, pDestinationStream, elementSize);
		memcpy(pDestinationStream, rebuiltStream.data(), rebuiltStream.size());
	}
}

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
		const Vec2 uv0 = mesh.m_pTexCoord[i0].GetUV();
		const Vec2 uv1 = mesh.m_pTexCoord[i1].GetUV();
		const Vec2 uv2 = mesh.m_pTexCoord[i2].GetUV();
		const Vec2 delta1 = uv1 - uv0;
		const Vec2 delta2 = uv2 - uv0;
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
}

bool CXAtlasBackend::Generate(IStatObj* pSource, const SXAtlasSettings& settings, SXAtlasResult& result) const
{
	result = SXAtlasResult();
	// Code Modification - LOD Generator Background Tasks: Resolve the generated LOD's mesh on the main
	// thread. That mesh belongs only to this tool, so unwrapping can read it from the worker afterwards.
	CMesh* pSourceMesh = nullptr;
	LODGeneratorTasks::RunOnMainThread([&]()
	{
		IIndexedMesh* pIndexedMesh = pSource ? pSource->GetIndexedMesh(false) : nullptr;
		pSourceMesh = pIndexedMesh ? pIndexedMesh->GetMesh() : nullptr;
	});
	// End of Code Modification - LOD Generator Background Tasks
	if (!pSourceMesh || !pSourceMesh->m_pPositions || !pSourceMesh->m_pIndices)
	{
		result.errorMessage = "The selected LOD does not expose a directly indexed mesh for UV generation.";
		return false;
	}

	// Code Modification - LOD Generator Per-Material UV Packing: Decide the final
	// material groups before unwrapping, then run a separate xatlas pack for each
	// group. Every texture set therefore receives a dense, independent zero-to-one
	// UV layout instead of a sparse crop from one interleaved global atlas.
	const int faceCount = pSourceMesh->GetIndexCount() / 3;
	std::vector<int> faceSourceMaterials(faceCount, 0);
	std::vector<int> usedSourceMaterials;
	for (int face = 0; face < faceCount; ++face)
	{
		const int sourceMaterial = FindSubsetMaterial(*pSourceMesh, face * 3);
		faceSourceMaterials[face] = sourceMaterial;
		if (std::find(usedSourceMaterials.begin(), usedSourceMaterials.end(), sourceMaterial)
			== usedSourceMaterials.end())
		{
			usedSourceMaterials.push_back(sourceMaterial);
		}
	}
	std::sort(usedSourceMaterials.begin(), usedSourceMaterials.end());
	const int outputMaterialCount = clamp_tpl(
		settings.materialCount,
		1,
		max(1, static_cast<int>(usedSourceMaterials.size())));
	std::vector<std::vector<vtx_idx>> sourceGroupIndices(outputMaterialCount);
	for (int face = 0; face < faceCount; ++face)
	{
		const std::vector<int>::const_iterator sourceMaterialIt = std::lower_bound(
			usedSourceMaterials.begin(),
			usedSourceMaterials.end(),
			faceSourceMaterials[face]);
		const int sourceMaterialOrdinal = static_cast<int>(
			std::distance(usedSourceMaterials.cbegin(), sourceMaterialIt));
		const int materialGroup = min(
			outputMaterialCount - 1,
			sourceMaterialOrdinal * outputMaterialCount
				/ max(1, static_cast<int>(usedSourceMaterials.size())));
		std::vector<vtx_idx>& groupIndices = sourceGroupIndices[materialGroup];
		groupIndices.push_back(pSourceMesh->m_pIndices[face * 3 + 0]);
		groupIndices.push_back(pSourceMesh->m_pIndices[face * 3 + 1]);
		groupIndices.push_back(pSourceMesh->m_pIndices[face * 3 + 2]);
	}

	std::vector<uint32> sourceVertexXrefs;
	std::vector<Vec2> outputUvs;
	std::vector<vtx_idx> outputIndices;
	std::vector<SMeshSubset> outputSubsets;
	float utilizationSum = 0.0f;
	int packedMaterialCount = 0;
	for (int materialGroup = 0; materialGroup < outputMaterialCount; ++materialGroup)
	{
		const std::vector<vtx_idx>& groupSourceIndices = sourceGroupIndices[materialGroup];
		if (groupSourceIndices.empty())
		{
			continue;
		}

		xatlas::Atlas* pAtlas = xatlas::Create();
		// Code Modification - LOD Generator Cancel: Brute-force packing at high resolutions can run for
		// tens of seconds; xatlas polls this callback and aborts chart computation or packing when it returns false.
		xatlas::SetProgressCallback(pAtlas, [](xatlas::ProgressCategory, int, void*)
		{
			return !LODGeneratorTasks::IsCancelRequested();
		});
		// End of Code Modification - LOD Generator Cancel
		xatlas::MeshDecl declaration;
		declaration.vertexPositionData = pSourceMesh->m_pPositions;
		declaration.vertexPositionStride = sizeof(Vec3);
		declaration.vertexCount = pSourceMesh->GetVertexCount();
		declaration.indexData = groupSourceIndices.data();
		declaration.indexCount = static_cast<uint32>(groupSourceIndices.size());
		declaration.indexFormat = sizeof(vtx_idx) == sizeof(uint16)
			? xatlas::IndexFormat::UInt16
			: xatlas::IndexFormat::UInt32;
		const xatlas::AddMeshError addError = xatlas::AddMesh(pAtlas, declaration);
		if (addError != xatlas::AddMeshError::Success)
		{
			xatlas::Destroy(pAtlas);
			result.errorMessage = string().Format(
				"xatlas rejected material group %d.",
				materialGroup + 1);
			return false;
		}

		xatlas::ChartOptions chartOptions;
		chartOptions.maxIterations = 4;
		chartOptions.fixWinding = true;
		xatlas::ComputeCharts(pAtlas, chartOptions);
		// Code Modification - LOD Generator Cancel: Stop before packing when chart computation was aborted.
		if (LODGeneratorTasks::IsCancelRequested())
		{
			xatlas::Destroy(pAtlas);
			result.errorMessage = "Cancelled.";
			return false;
		}
		// End of Code Modification - LOD Generator Cancel

		struct SPackingCandidate
		{
			std::vector<uint32> sourceVertexXrefs;
			std::vector<Vec2> uvs;
			std::vector<uint32> indices;
			int width = 0;
			int height = 0;
			float utilization = -1.0f;
		};

		SPackingCandidate bestPacking;
		const bool orientationCandidates[] = { true, false };
		for (const bool rotateChartsToAxis : orientationCandidates)
		{
			xatlas::PackOptions packOptions;
			packOptions.resolution = max(64, settings.resolution);
			packOptions.padding = max(1, settings.padding);
			packOptions.bilinear = true;
			// Code Modification - LOD Generator Dense UV Packing: Texture compression
			// happens after baking, so forcing every chart onto BC block boundaries wastes
			// atlas area without improving the generated source texture. Brute-force
			// placement is reserved for tractable chart counts to keep complex production
			// meshes responsive while still giving ordinary assets the highest-quality pack.
			packOptions.blockAlign = false;
			packOptions.bruteForce = pAtlas->chartCount <= 256;
			packOptions.rotateChartsToAxis = rotateChartsToAxis;
			packOptions.rotateCharts = true;
			// End of Code Modification - LOD Generator Dense UV Packing
			xatlas::PackCharts(pAtlas, packOptions);
			// Code Modification - LOD Generator Cancel: An aborted pack leaves no usable atlas; skip the other orientation.
			if (LODGeneratorTasks::IsCancelRequested())
			{
				break;
			}
			// End of Code Modification - LOD Generator Cancel

			if (pAtlas->meshCount != 1 || pAtlas->atlasCount != 1
				|| pAtlas->meshes[0].vertexCount == 0 || pAtlas->width == 0 || pAtlas->height == 0)
			{
				continue;
			}

			const float candidateUtilization = pAtlas->utilization ? pAtlas->utilization[0] : 0.0f;
			if (candidateUtilization <= bestPacking.utilization)
			{
				continue;
			}

			const xatlas::Mesh& candidateMesh = pAtlas->meshes[0];
			bestPacking.sourceVertexXrefs.resize(candidateMesh.vertexCount);
			bestPacking.uvs.resize(candidateMesh.vertexCount);
			bestPacking.indices.assign(
				candidateMesh.indexArray,
				candidateMesh.indexArray + candidateMesh.indexCount);
			bestPacking.width = static_cast<int>(pAtlas->width);
			bestPacking.height = static_cast<int>(pAtlas->height);
			bestPacking.utilization = candidateUtilization;
			for (uint32 vertex = 0; vertex < candidateMesh.vertexCount; ++vertex)
			{
				bestPacking.sourceVertexXrefs[vertex] = candidateMesh.vertexArray[vertex].xref;
				bestPacking.uvs[vertex] = Vec2(
					candidateMesh.vertexArray[vertex].uv[0] / static_cast<float>(pAtlas->width),
					candidateMesh.vertexArray[vertex].uv[1] / static_cast<float>(pAtlas->height));
			}
		}

		// Code Modification - LOD Generator Cancel: Report a requested stop distinctly from a packing failure.
		if (LODGeneratorTasks::IsCancelRequested())
		{
			xatlas::Destroy(pAtlas);
			result.errorMessage = "Cancelled.";
			return false;
		}
		// End of Code Modification - LOD Generator Cancel
		if (bestPacking.sourceVertexXrefs.empty() || bestPacking.indices.empty())
		{
			xatlas::Destroy(pAtlas);
			result.errorMessage = string().Format(
				"xatlas could not pack material group %d.",
				materialGroup + 1);
			return false;
		}

		const size_t firstVertex = sourceVertexXrefs.size();
		if (firstVertex + bestPacking.sourceVertexXrefs.size() > std::numeric_limits<vtx_idx>::max())
		{
			xatlas::Destroy(pAtlas);
			result.errorMessage = "The independently unwrapped material groups exceed the CGF vertex-index range.";
			return false;
		}

		sourceVertexXrefs.insert(
			sourceVertexXrefs.end(),
			bestPacking.sourceVertexXrefs.begin(),
			bestPacking.sourceVertexXrefs.end());
		outputUvs.insert(outputUvs.end(), bestPacking.uvs.begin(), bestPacking.uvs.end());

		const int firstIndex = static_cast<int>(outputIndices.size());
		for (const uint32 packedIndex : bestPacking.indices)
		{
			outputIndices.push_back(static_cast<vtx_idx>(firstVertex + packedIndex));
		}

		SMeshSubset subset;
		subset.nFirstIndexId = firstIndex;
		subset.nNumIndices = static_cast<int>(bestPacking.indices.size());
		subset.nFirstVertId = static_cast<int>(firstVertex);
		subset.nNumVerts = static_cast<int>(bestPacking.sourceVertexXrefs.size());
		subset.nMatID = materialGroup;
		subset.nPhysicalizeType = PHYS_GEOM_TYPE_NONE;
		outputSubsets.push_back(subset);

		result.atlasWidth = max(result.atlasWidth, bestPacking.width);
		result.atlasHeight = max(result.atlasHeight, bestPacking.height);
		result.chartCount += static_cast<int>(pAtlas->chartCount);
		utilizationSum += bestPacking.utilization;
		++packedMaterialCount;
		xatlas::Destroy(pAtlas);
	}

	if (sourceVertexXrefs.empty() || outputIndices.empty())
	{
		result.errorMessage = "No material group produced a usable UV atlas.";
		return false;
	}

	CMesh outputMesh;
	outputMesh.CopyFrom(*pSourceMesh);
	RebuildVertexStreams(outputMesh, *pSourceMesh, sourceVertexXrefs);
	outputMesh.SetFaceCount(0);
	outputMesh.ReallocStream(CMesh::TOPOLOGY_IDS, 0);
	outputMesh.SetTexCoordsCount(static_cast<int>(outputUvs.size()));
	for (int vertex = 0; vertex < static_cast<int>(outputUvs.size()); ++vertex)
	{
		outputMesh.m_pTexCoord[vertex] = SMeshTexCoord(outputUvs[vertex].x, outputUvs[vertex].y);
	}
	outputMesh.SetIndexCount(static_cast<int>(outputIndices.size()));
	memcpy(outputMesh.m_pIndices, outputIndices.data(), outputIndices.size() * sizeof(vtx_idx));
	outputMesh.m_subsets.clear();
	for (const SMeshSubset& subset : outputSubsets)
	{
		outputMesh.m_subsets.push_back(subset);
	}
	RebuildTangents(outputMesh);
	result.utilization = packedMaterialCount > 0 ? utilizationSum / packedMaterialCount : 0.0f;
	// End of Code Modification - LOD Generator Per-Material UV Packing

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
	IIndexedMesh* pGeneratedMesh = pGeneratedObject ? pGeneratedObject->GetIndexedMesh(true) : nullptr;
	if (!pGeneratedMesh)
	{
		result.errorMessage = "The engine could not allocate the atlas mesh.";
		return;
	}

	pGeneratedMesh->SetMesh(outputMesh);
	pGeneratedMesh->Optimize();
	pGeneratedObject->SetMaterial(pSource->GetMaterial());
	pGeneratedObject->Invalidate(false);

	result.pStatObj = pGeneratedObject;
	created = true;
	});
	return created;
	// End of Code Modification - LOD Generator Background Tasks
}
// End of Code Modification - LOD Generator UV Atlas
