// Code Modification - SVOGI Triangle Reflections Scene: see SvoBvhScene.h.
//
// CSvoEnv::Render updates the shared triangle scene on the main thread when reflections or Probe GI request it:
//   1. GatherInstances collects meshes, transforms and materials within the reflection camera-plus-ray distance.
//      Probe GI can extend that range to cover its clipmaps. Enabled vegetation uses the shared geometry budget.
//   2. GatherTerrain: square terrain tiles around the camera are triangulated from the heightmap; each triangle carries
//      the surface type under it, so the terrain layer textures can be looked up like any material texture.
//   3. FindOrRequestBlas schedules and caches mesh hierarchies. Meshes pending a build are absent from the triangle
//      set. The reflection compositor resolves coverage and fallbacks.
//   4. UpdatePackedGeometry: the hierarchies in use are laid one after another in shared buffers. New meshes are
//      appended, so the renderer only uploads what is new; past the triangle budget the whole set is repacked.
//   5. UpdateInstances refreshes the instance hierarchy and publishes the instance and material data when needed.
// CSvoRenderer::UpdateBvhGpuScene uploads the published snapshots for traversal and hit shading.
// The DXR reflection backend also builds native acceleration structures from the packed triangle data.
// Neither reflection traversal backend uses the diffuse integration mode to select its geometry.

#include "StdAfx.h"

#if defined(FEATURE_SVO_GI)

#include "SvoBvhScene.h"
// Code Modification - SVOGI Triangle Reflections Terrain: Surface types and their layer materials.
#include "../terrain.h"
#include "../terrain_sector.h"
// End of Code Modification - SVOGI Triangle Reflections Terrain
#include "SvoBvhPacking.h"
#include "../StatObj.h"
#include "../Vegetation.h"
#include "../StatObjFoliage.h"
#include "../MergedMeshRenderNode.h"
#include "../MergedMeshGeometry.h"
#include "../VisAreas.h"
#include <CryAnimation/IAttachment.h>
#include <CryRenderer/IRenderMesh.h>
#include <CryRenderer/IShader.h>
// Code Modification - BVH Cloth Diagnostics: Use an opt-in log without changing the reflection shader.
#include <CrySystem/ICmdLine.h>
#include <CryThreading/IJobManager.h>
// Code Modification - BVH Geometry Packing: Mesh lookup does not depend on sort order.
#include <unordered_set>

namespace
{
// Meshes that come into range are appended to the published geometry in batches at most this many frames apart. An
// append only uploads the new meshes, but every append publishes new snapshots, so a moving camera should not cause
// one per mesh.
const uint32 kAppendIntervalFrames = 4;
// Entering a new area admits many meshes at once; then waiting only delays all of them.
const uint32 kAppendBurst = 32;
// A hierarchy nobody referenced for this long leaves the cache; its mesh may be gone.
const uint32 kCacheKeepFrames = 1800;
// A mesh whose vertex data was not loaded is asked again after this many frames.
const uint32 kRetryFrames = 60;
// Meshes above this size are left to the voxel reflection: gathering them would stall the main thread.
const int kMaxMeshTriangles = 1500000;
// Code Modification - BVH Auto Merge: Small foliage meshes exhaust refit submissions before the triangle budget.
const size_t kNearbyMergedPoses = 24;
// Code Modification - BVH TLAS Refit: Rebuild periodically so sustained movement cannot degrade the tree indefinitely.
const uint32 kTlasRebuildIntervalFrames = 32;

void SetRows(float dst[3][4], const Matrix34& m)
{
	dst[0][0] = m.m00; dst[0][1] = m.m01; dst[0][2] = m.m02; dst[0][3] = m.m03;
	dst[1][0] = m.m10; dst[1][1] = m.m11; dst[1][2] = m.m12; dst[1][3] = m.m13;
	dst[2][0] = m.m20; dst[2][1] = m.m21; dst[2][2] = m.m22; dst[2][3] = m.m23;
}

uint64 HashBytes(uint64 hash, const void* pData, size_t size)
{
	const uint8* p = static_cast<const uint8*>(pData);
	for (size_t i = 0; i < size; ++i)
	{
		hash ^= p[i];
		hash *= 1099511628211ull;
	}
	return hash;
}

template<class T>
void AssignBuffer(I3DEngine::SSvoBvhBuffer& dst, const std::vector<T>& src)
{
	dst.stride = sizeof(T);
	dst.data.resize(src.size() * sizeof(T));
	if (!src.empty())
		memcpy(dst.data.data(), src.data(), dst.data.size());
}

// Code Modification - SVOGI Hair Reflections: Resolve the raster shader's active material parameters.
bool HasShaderGenerationBit(IShader& shader, const char* pName)
{
	const SShaderGen* pGeneration = shader.GetGenerationParams();
	const uint64 mask = shader.GetGenerationMask();
	if (pGeneration)
	{
		for (uint32 i = 0; i < pGeneration->m_BitMask.Num(); ++i)
		{
			const SShaderGenBit* pBit = pGeneration->m_BitMask[i];
			if (pBit && (mask & pBit->m_Mask) && !stricmp(pBit->m_ParamName.c_str(), pName))
				return true;
		}
	}
	return false;
}

float ReadShaderFloat(IRenderShaderResources& resources, const char* pName, float fallback)
{
	for (const SShaderParam& param : resources.GetParameters())
	{
		if ((param.m_Type == eType_FLOAT || param.m_Type == eType_HALF) && !stricmp(param.m_Name, pName))
			return param.m_Value.m_Float;
	}
	return fallback;
}
// End of Code Modification - SVOGI Hair Reflections

// Code Modification - BVH Skinned Hit Tangents: Encode a tangent angle around the stored vertex normal.
// Match the shader's reference axis after octahedral quantization to avoid a seam near the axis threshold.
uint16 PackHitTangent(uint32 normal, const Vec3& tangent, bool mirrored)
{
	const float x = float(int16(normal & 0xffffu)) / 32767.0f;
	const float y = float(int16(normal >> 16)) / 32767.0f;
	const float z = 1.0f - fabsf(x) - fabsf(y);
	const float fold = max(-z, 0.0f);
	const Vec3 n = Vec3(x + (x >= 0.0f ? -fold : fold), y + (y >= 0.0f ? -fold : fold), z).GetNormalizedSafe(Vec3(0, 0, 1));
	const Vec3 axis = fabsf(n.z) < 0.9f ? Vec3(0, 0, 1) : Vec3(0, 1, 0);
	const Vec3 u = axis.Cross(n).GetNormalized();
	const Vec3 v = n.Cross(u);
	const float turns = atan2f(tangent.Dot(v), tangent.Dot(u)) * (1.0f / (2.0f * gf_PI));
	// Code Modification - BVH Cloth Hit Tangents: Carry the posed handedness alongside the nine-bit angle.
	return uint16((uint32(int(floorf(turns * 512.0f + 0.5f))) & 511u) | (mirrored ? 512u : 0u));
}
// End of Code Modification - BVH Skinned Hit Tangents
}

// The renderer recognises what it already holds on the GPU by these numbers alone. They are shared by every scene
// object ever created, so a scene that is built again (level load, leaving and entering the mode) never hands out a
// number the renderer has seen: a repeated number made it keep the buffers of the previous scene.
static uint32 s_layoutGenerationCounter = 0;
static uint32 s_geometryGenerationCounter = 0;
static uint32 s_instanceGenerationCounter = 0;

CSvoBvhScene::CSvoBvhScene()
	: m_numJobsRunning(0)
{
}

CSvoBvhScene::~CSvoBvhScene()
{
	Reset();
}

void CSvoBvhScene::Reset()
{
	// The jobs hold a pointer to this object for the finished queue; let them land before anything is torn down.
	while (m_numJobsRunning.load() > 0)
		CrySleep(1);

	{
		AUTO_LOCK(m_finishedLock);
		m_finishedBuilds.clear();
	}

	m_blasCache.clear();
	m_skinned.clear();
	m_vegetation.clear();
	m_physicalFoliage.clear();
	// Code Modification - BVH Auto Merge Physics: Drop poses when the level is unloaded.
	m_mergedVegetation.clear();
	m_retryFrame.clear();
	m_buildsInFlight.clear();
	m_gathered.clear();
	m_packed.clear();
	m_packedIndex.clear();
	m_pGeometry = nullptr;
	m_pInstances = nullptr;
	m_instanceHash = 0;
	// Code Modification - BVH TLAS Refit: Leaf order belongs to this scene.
	m_tlasInstanceIds.clear();
	m_tlasOrder.clear();
	m_tlasNodes.clear();
	m_tlasPrimitiveBounds.clear();
	m_tlasNodeBounds.clear();
	m_lastTlasBuild = 0;
	// End of Code Modification - BVH TLAS Refit
}

void CSvoBvhScene::Update(const Vec3& vCameraPos, const SRenderingPassInfo* pPassInfo, bool probeGIRequested)
{
	FUNCTION_PROFILER_3DENGINE;

	++m_frameId;

	DrainFinishedBuilds();

	// Everything a ray can reach: a pixel up to MaxDistCam away may send a ray MaxDistRay further.
	float radius = max(GetCVars()->e_svoTI_BVH_MaxDistCam, 0.0f) + max(GetCVars()->e_svoTI_BVH_MaxDistRay, 0.0f);
	if (probeGIRequested)
	{
		const float cells = float(clamp_tpl(GetCVars()->e_ti_ProbeGI_GridResolution, 4, 64));
		const int levels = clamp_tpl(GetCVars()->e_ti_ProbeGI_Clipmaps, 1, 6);
		const float spacing = max(GetCVars()->e_ti_ProbeGI_CellSize, 0.001f) * powf(2.0f, float(levels - 1));
		const float reach = max(GetCVars()->e_ti_ProbeGI_RayDistance, 0.001f);
		// Include the outer grid, primary segments, and shadow segments at their hits.
		radius = max(radius, 1.73205081f * (cells * 0.5f + 1.0f) * spacing + 2.0f * reach);
	}
	m_buildBudget = max(GetCVars()->e_svoTI_BVH_BuildsPerFrame, 1);
	m_vegetationTrianglesRemaining = uint32(max(GetCVars()->e_svoTI_BVH_VegetationDeformTriangles, 0));

	m_probeCoverage = probeGIRequested ? Vec4(vCameraPos, radius) : Vec4(0, 0, 0, 0);
	GatherInstances(vCameraPos, radius, pPassInfo);
	// Code Modification - SVOGI Triangle Reflections Terrain
	GatherTerrain(vCameraPos, radius);
	// End of Code Modification - SVOGI Triangle Reflections Terrain
	UpdatePackedGeometry();
	UpdateInstances();

	// Code Modification - BVH Vegetation: Keep recently culled poses reusable as the camera moves.
	for (auto it = m_vegetation.begin(); it != m_vegetation.end(); )
	{
		if (m_frameId - it->second.posed->lastUsedFrame > kRetryFrames)
			it = m_vegetation.erase(it);
		else
			++it;
	}
	// End of Code Modification - BVH Vegetation

	for (auto it = m_physicalFoliage.begin(); it != m_physicalFoliage.end(); )
	{
		if (m_frameId - it->second.pBlas->lastUsedFrame > kRetryFrames)
			it = m_physicalFoliage.erase(it);
		else
			++it;
	}

	// Code Modification - BVH Auto Merge Physics: Retire sector poses after culling or streaming out.
	for (auto it = m_mergedVegetation.begin(); it != m_mergedVegetation.end(); )
	{
		if (m_frameId - it->second.pBlas->lastUsedFrame > kRetryFrames)
			it = m_mergedVegetation.erase(it);
		else
			++it;
	}
	// End of Code Modification - BVH Auto Merge Physics

	// Code Modification - SVOGI Deformable Reflections: Drop CPU skinning inputs when an attachment is no longer in use.
	for (auto it = m_skinned.begin(); it != m_skinned.end(); )
	{
		if (it->second.pBlas->lastUsedFrame != m_frameId)
			it = m_skinned.erase(it);
		else
			++it;
	}
	// End of Code Modification - SVOGI Deformable Reflections

	// Forget hierarchies that have not been used for a long time.
	if ((m_frameId & 255u) == 0u)
	{
		for (auto it = m_blasCache.begin(); it != m_blasCache.end(); )
		{
			const TBlasPtr& pBlas = it->second;
			if (!pBlas || (m_frameId - pBlas->lastUsedFrame > kCacheKeepFrames && m_packedIndex.find(pBlas.get()) == m_packedIndex.end()))
				it = m_blasCache.erase(it);
			else
				++it;
		}
	}
}

void CSvoBvhScene::DrainFinishedBuilds()
{
	std::vector<TBuildJobPtr> finished;
	{
		AUTO_LOCK(m_finishedLock);
		finished.swap(m_finishedBuilds);
	}

	for (const TBuildJobPtr& pJob : finished)
	{
		m_blasCache[pJob->key] = pJob->pResult;
		m_buildsInFlight.erase(pJob->key);
	}
}

// Code Modification - SVOGI Triangle Reflections Terrain: The terrain is not a render node with a mesh the scene can
// reuse, so square tiles are triangulated from the heightmap. They are kept while they stay in use, and built a few per
// frame so walking into a new area never costs more than that.
void CSvoBvhScene::GatherTerrain(const Vec3& vCameraPos, float radius)
{
	ITerrain* pTerrain = Get3DEngine()->GetITerrain();
	if (!GetCVars()->e_svoTI_BVH_Terrain || !pTerrain || !(radius > 0.0f))
		return;

	const float terrainSize = float(Get3DEngine()->GetTerrainSize());
	const float step = clamp_tpl(GetCVars()->e_svoTI_BVH_TerrainStep, 0.25f, 8.0f);
	// 32 cells a side at the chosen step, so a tile is always about two thousand triangles.
	const float tileSize = step * 32.0f;
	if (step != m_terrainStep)
	{
		m_terrainTiles.clear();
		m_terrainStep = step;
	}

	const int firstX = max(int(floorf((vCameraPos.x - radius) / tileSize)), 0);
	const int firstY = max(int(floorf((vCameraPos.y - radius) / tileSize)), 0);
	const int lastX = min(int(floorf((vCameraPos.x + radius) / tileSize)), int(terrainSize / tileSize) - 1);
	const int lastY = min(int(floorf((vCameraPos.y + radius) / tileSize)), int(terrainSize / tileSize) - 1);
	int buildBudget = 2;

	for (int tileY = firstY; tileY <= lastY; ++tileY)
	{
		for (int tileX = firstX; tileX <= lastX; ++tileX)
		{
			const std::pair<int, int> key(tileX, tileY);
			auto it = m_terrainTiles.find(key);
			if (it == m_terrainTiles.end())
			{
				if (buildBudget <= 0)
					continue;
				--buildBudget;
				it = m_terrainTiles.insert(std::make_pair(key, BuildTerrainTile(tileX, tileY, tileSize, step))).first;
			}
			if (!it->second)
				continue;

			it->second->lastUsedFrame = m_frameId;
			SGatheredInstance instance;
			instance.pBlas = it->second;
			instance.objectToWorld = Matrix34::CreateTranslationMat(Vec3(float(tileX) * tileSize, float(tileY) * tileSize, 0.0f));
			// No material: AddMaterialTable gives terrain tiles the record that reads the terrain colour texture.
			instance.pMaterial = nullptr;
			instance.instanceId = 0x40000000u | (uint32(tileX & 0x7FFF) << 15) | uint32(tileY & 0x7FFF);
			m_gathered.push_back(instance);
		}
	}

	// Forget tiles nobody used for a while, unless the published geometry still holds them.
	if ((m_frameId & 255u) == 128u)
	{
		for (auto it = m_terrainTiles.begin(); it != m_terrainTiles.end(); )
		{
			const TBlasPtr& pBlas = it->second;
			if (!pBlas || (m_frameId - pBlas->lastUsedFrame > kCacheKeepFrames && m_packedIndex.find(pBlas.get()) == m_packedIndex.end()))
				it = m_terrainTiles.erase(it);
			else
				++it;
		}
	}
}

CSvoBvhScene::TBlasPtr CSvoBvhScene::BuildTerrainTile(int tileX, int tileY, float tileSize, float step)
{
	CTerrain* pTerrain = GetTerrain();
	if (!pTerrain)
		return nullptr;

	const int cells = int(tileSize / step + 0.5f);
	const int side = cells + 1;
	const float originX = float(tileX) * tileSize;
	const float originY = float(tileY) * tileSize;

	// Heights and smooth normals on the grid, shared by the triangles that meet at a grid point.
	std::vector<Vec3> gridPositions(size_t(side) * side);
	std::vector<uint32> gridNormals(size_t(side) * side);
	for (int y = 0; y < side; ++y)
	{
		for (int x = 0; x < side; ++x)
		{
			const float worldX = originX + float(x) * step;
			const float worldY = originY + float(y) * step;
			gridPositions[size_t(y) * side + x] = Vec3(float(x) * step, float(y) * step, Get3DEngine()->GetTerrainElevation(worldX, worldY));

			// Central differences of the heights, so the terrain is lit smoothly rather than facet by facet.
			const float dx = Get3DEngine()->GetTerrainElevation(worldX + step, worldY) - Get3DEngine()->GetTerrainElevation(worldX - step, worldY);
			const float dy = Get3DEngine()->GetTerrainElevation(worldX, worldY + step) - Get3DEngine()->GetTerrainElevation(worldX, worldY - step);
			const Vec3 normal = Vec3(-dx, -dy, 2.0f * step).GetNormalized();
			gridNormals[size_t(y) * side + x] = SvoBvh::PackUnitVectorOct(normal.x, normal.y, normal.z);
		}
	}

	// Every triangle gets its own three corners: two triangles meeting at a grid point can lie on different surface
	// types, whose textures tile at different scales, so they cannot share texture coordinates.
	SSurfaceType* pSurfaceTypes = pTerrain->GetSurfaceTypes();
	const int numSurfaceTypes = pTerrain->GetSurfaceTypeCount();

	SBuildJob job;
	job.numSubsets = uint32(max(numSurfaceTypes, 1)) + 1; // the last subset is "no layer material"
	const uint16 noLayerSubset = uint16(job.numSubsets - 1);
	job.positions.reserve(size_t(cells) * cells * 6);
	job.uvs.reserve(size_t(cells) * cells * 6);
	job.packedNormals.reserve(size_t(cells) * cells * 6);
	job.indices.reserve(size_t(cells) * cells * 6);
	job.subsetIds.reserve(size_t(cells) * cells * 2);

	auto addTriangle = [&](int a, int b, int c)
	{
		const int corners[3] = { a, b, c };
		const Vec3 centre = (gridPositions[a] + gridPositions[b] + gridPositions[c]) * (1.0f / 3.0f);

		// The surface type under the centre decides the layer; holes in the terrain are left out.
		const uint8 surfaceId = pTerrain->GetSurfaceTypeID(originX + centre.x, originY + centre.y);
		if (surfaceId == SRangeInfo::e_hole)
			return;
		SSurfaceType* pSurface = (surfaceId < numSurfaceTypes && pSurfaceTypes) ? &pSurfaceTypes[surfaceId] : nullptr;
		const bool bHasLayer = pSurface && pSurface->HasMaterial();
		// Top-down projection, the one the terrain renderer uses for the default layer: u along x, v against y.
		const float scale = bHasLayer ? pSurface->fScale : 0.0f;

		for (int corner = 0; corner < 3; ++corner)
		{
			const Vec3& p = gridPositions[corners[corner]];
			job.indices.push_back(uint32(job.positions.size()));
			job.positions.push_back(p);
			job.packedNormals.push_back(gridNormals[corners[corner]]);
			job.uvs.push_back(Vec2((originX + p.x) * scale, -(originY + p.y) * scale));
		}
		job.subsetIds.push_back(bHasLayer ? uint16(surfaceId) : noLayerSubset);
	};

	for (int y = 0; y < cells; ++y)
	{
		for (int x = 0; x < cells; ++x)
		{
			const int i0 = y * side + x, i1 = i0 + 1, i2 = i0 + side, i3 = i2 + 1;
			addTriangle(i0, i1, i3);
			addTriangle(i0, i3, i2);
		}
	}

	return BuildBlas(job);
}
// End of Code Modification - SVOGI Triangle Reflections Terrain

void CSvoBvhScene::GatherInstances(const Vec3& vCameraPos, float radius, const SRenderingPassInfo* pPassInfo)
{
	m_gathered.clear();

	if (!(radius > 0.0f))
		return;

	const AABB box(vCameraPos - Vec3(radius), vCameraPos + Vec3(radius));
	const float radiusSq = radius * radius;
	const size_t maxInstances = size_t(max(GetCVars()->e_svoTI_BVH_MaxInstances, 1));

	const EERType types[] = { eERType_Character, eERType_Brush, eERType_MovableBrush, eERType_Vegetation, eERType_MergedMesh };
	PodArray<IRenderNode*> nodes;
	// Code Modification - BVH Auto Merge: Rank poses across sectors before assigning the per-frame budget.
	std::vector<SMergedPoseCandidate> mergedCandidates;

	for (EERType type : types)
	{
		// Code Modification - SVOGI Deformable Reflections: Avoid gathering characters when animated reflections are disabled.
		if (type == eERType_Character && !GetCVars()->e_svoTI_BVH_DynamicGeometry)
			continue;
		// End of Code Modification - SVOGI Deformable Reflections
		if ((type == eERType_Vegetation || type == eERType_MergedMesh) && !GetCVars()->e_svoTI_BVH_Vegetation)
			continue;

		nodes.Clear();
		Get3DEngine()->GetObjectsByTypeGlobal(nodes, type, &box);
		if (Get3DEngine()->GetVisAreaManager())
			Get3DEngine()->GetVisAreaManager()->GetObjectsByType(nodes, type, &box);

		for (int i = 0; i < nodes.Count(); ++i)
		{
			if (m_gathered.size() >= maxInstances)
				break;
			// Code Modification - SVOGI Deformable Reflections: Character nodes have their own weighted mesh sources.
			if (type == eERType_Character)
			{
				IRenderNode* pNode = nodes[i];
				if (!pNode->IsHidden() && !(pNode->GetRndFlags() & (ERF_HIDDEN | ERF_PENDING_DELETE | ERF_COLLISION_PROXY | ERF_RAYCAST_PROXY)) &&
				    pNode->GetBBox().GetDistanceSqr(vCameraPos) <= radiusSq)
					GatherCharacter(pNode, maxInstances, pPassInfo);
			}
			else if (type == eERType_MergedMesh)
				GatherMergedVegetation(*static_cast<CMergedMeshRenderNode*>(nodes[i]), vCameraPos, radiusSq, maxInstances, mergedCandidates);
			else
				AddRenderNode(nodes[i], vCameraPos, radiusSq);
			// End of Code Modification - SVOGI Deformable Reflections
		}
	}

	// Code Modification - BVH Auto Merge: Stagger refits without removing the poses between updates.
	std::sort(mergedCandidates.begin(), mergedCandidates.end(),
		[](const SMergedPoseCandidate& left, const SMergedPoseCandidate& right)
		{
			return left.distanceSquared < right.distanceSquared ||
			       (left.distanceSquared == right.distanceSquared && left.instance < right.instance);
		});
	const size_t nearbyCount = min(kNearbyMergedPoses, mergedCandidates.size());
	const size_t distantCount = mergedCandidates.size() - nearbyCount;
	// Code Modification - BVH Auto Merge Cadence: Schedule near poses in staggered groups and rotate the far quota.
	const size_t nearInterval = size_t(clamp_tpl(GetCVars()->e_svoTI_BVH_AutoMergeNearInterval, 1, 60));
	const size_t farUpdates = min(size_t(max(GetCVars()->e_svoTI_BVH_AutoMergeFarUpdates, 0)), distantCount);
	const size_t distantStart = farUpdates ? (size_t(m_frameId) * farUpdates) % distantCount : 0;
	// Code Modification - BVH Auto Merge Cadence: Replace missed updates with a bounded number of extra probes.
	const bool retryDistant = farUpdates != 0 && GetCVars()->e_svoTI_BVH_AutoMergeFarRetry != 0;
	const size_t distantProbes = retryDistant ? min(farUpdates * 2, distantCount) : farUpdates;
	const size_t probeStart = retryDistant ? (size_t(m_frameId) * distantProbes) % distantCount : distantStart;
	size_t distantRefitsRemaining = farUpdates;
	// End of Code Modification - BVH Auto Merge Cadence
	// End of Code Modification - BVH Auto Merge Cadence
	// Code Modification - BVH Auto Merge Pose Updates: Reuse the palette across the scheduled plants.
	std::vector<DualQuat> mergedPosePalette;
	// End of Code Modification - BVH Auto Merge Pose Updates
	// Code Modification - BVH Auto Merge Diagnostics: Count completed refits independently of cached poses.
	static const bool logMergedCadence = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectionmergedcadencelog") != nullptr;
	const uint32 startingBudget = m_vegetationTrianglesRemaining;
	uint32 distantFitted = 0;
	uint32 distantScheduled = 0;
	uint32 nearRefitted = 0;
	uint32 distantRefitted = 0;
	uint32 distantUnchanged = 0;
	uint32 distantNoSimulation = 0;
	// End of Code Modification - BVH Auto Merge Diagnostics
	for (size_t rank = 0; rank < mergedCandidates.size() && m_vegetationTrianglesRemaining; ++rank)
	{
		const auto& candidate = mergedCandidates[rank];
		auto& instance = m_gathered[candidate.instance];
		// Code Modification - BVH Auto Merge Cadence: Keep the last pose visible when it is not scheduled.
		const bool updatePose = rank < nearbyCount
			? (rank + m_frameId) % nearInterval == 0
			: distantRefitsRemaining && (rank - nearbyCount + distantCount - probeStart) % distantCount < distantProbes;
		// End of Code Modification - BVH Auto Merge Cadence
		// Code Modification - BVH Auto Merge Diagnostics: Distinguish the scheduled work from what fits and what changes.
		const bool distant = rank >= nearbyCount;
		if (logMergedCadence && distant && instance.pBlas->numTriangles <= m_vegetationTrianglesRemaining)
		{
			++distantFitted;
			distantScheduled += updatePose ? 1u : 0u;
		}
		EMergedPoseUpdate poseUpdate = EMergedPoseUpdate::NotUpdated;
		const TBlasPtr posed = RefitMergedVegetation(*candidate.pNode, candidate.group, candidate.sample, instance.objectToWorld,
		                                            *candidate.pObject, *instance.pMaterial, instance.pBlas, updatePose, mergedPosePalette,
		                                            (logMergedCadence || (retryDistant && distant && updatePose)) ? &poseUpdate : nullptr);
		// Code Modification - BVH Auto Merge Cadence: Only completed refits consume the retry quota.
		if (retryDistant && distant && poseUpdate == EMergedPoseUpdate::Refitted)
			--distantRefitsRemaining;
		// End of Code Modification - BVH Auto Merge Cadence
		if (distant)
		{
			distantRefitted += poseUpdate == EMergedPoseUpdate::Refitted;
			distantUnchanged += poseUpdate == EMergedPoseUpdate::Unchanged;
			distantNoSimulation += poseUpdate == EMergedPoseUpdate::NoSimulation;
		}
		else
			nearRefitted += poseUpdate == EMergedPoseUpdate::Refitted;
		// End of Code Modification - BVH Auto Merge Diagnostics
		if (posed != instance.pBlas)
		{
			instance.pFallbackBlas = instance.pBlas;
			instance.pBlas = posed;
			posed->lastUsedFrame = m_frameId;
		}
	}
	// Code Modification - BVH Auto Merge Diagnostics: Log frame numbers for alignment with the benchmark stages.
	if (logMergedCadence && !mergedCandidates.empty())
		PrintMessage("SVO BVH merged cadence: frame=%u budget=%u remaining=%u nearQuotaInterval=%u farQuota=%u eligibleFar=%u fittingFar=%u scheduledFar=%u refitNear=%u refitFar=%u unchangedFar=%u noSimulationFar=%u",
		             m_frameId, startingBudget, m_vegetationTrianglesRemaining, uint32(nearInterval), uint32(farUpdates), uint32(distantCount),
		             distantFitted, distantScheduled, nearRefitted, distantRefitted, distantUnchanged, distantNoSimulation);
	// End of Code Modification - BVH Auto Merge Diagnostics
	// End of Code Modification - BVH Auto Merge
}

// Code Modification - BVH Auto-Merged Vegetation: Instance the source meshes independently of temporary raster batches.
void CSvoBvhScene::GatherMergedVegetation(const CMergedMeshRenderNode& node, const Vec3& cameraPosition, float radiusSquared,
                                          size_t maxInstances, std::vector<SMergedPoseCandidate>& candidates)
{
	if (!GetCVars()->e_MergedMeshes || node.IsHidden() ||
	    (node.GetRndFlags() & (ERF_HIDDEN | ERF_PENDING_DELETE | ERF_COLLISION_PROXY | ERF_RAYCAST_PROXY)))
		return;

	const uint32 sector = uint32(reinterpret_cast<UINT_PTR>(&node) >> 4);
	const int lod = max(GetCVars()->e_svoTI_BVH_ObjectsLod, 0);
	for (uint32 groupIndex = 0; groupIndex < node.NumGroups() && m_gathered.size() < maxInstances; ++groupIndex)
	{
		const SMMRMGroupHeader* group = node.Group(groupIndex);
		if (!group || !group->instances || !group->numSamples || group->specMismatch ||
		    group->instGroupId >= uint32(GetObjManager()->m_lstStaticTypes.Count()))
			continue;
		StatInstGroup& vegetation = node.GetStatObjGroup(group->instGroupId);
		CStatObj* object = vegetation.GetStatObj();
		if (!object)
			continue;
		IMaterial* material = vegetation.pMaterial ? vegetation.pMaterial.get() : object->GetMaterial();
		object = static_cast<CStatObj*>(object->GetLodObject(lod, true));
		if (!object || !material || (object->GetFlags() & STATIC_OBJECT_HIDDEN))
			continue;
		IRenderMesh* mesh = object->GetRenderMesh();
		if (!mesh)
			continue;
		const TBlasPtr hierarchy = FindOrRequestBlas(mesh);
		if (!hierarchy)
			continue;

		for (uint32 sample = 0; sample < group->numSamples && m_gathered.size() < maxInstances; ++sample)
		{
			Matrix34 transform;
			if (!node.GetSampleTransform(groupIndex, sample, transform))
				continue;
			const float distanceSquared = AABB::CreateTransformedAABB(transform, hierarchy->localBox).GetDistanceSqr(cameraPosition);
			if (distanceSquared > radiusSquared)
				continue;
			const uint32 instanceId = sector * 0x9e3779b1u ^ groupIndex * 0x85ebca6bu ^ sample * 0xc2b2ae35u;
			if (m_vegetationTrianglesRemaining && GetCVars()->e_MergedMeshesUseSpines && group->spines && !group->deform_vertices)
				candidates.push_back({ &node, object, m_gathered.size(), groupIndex, sample, distanceSquared });
			hierarchy->lastUsedFrame = m_frameId;
			m_gathered.push_back({ hierarchy, transform, material, instanceId });
		}
	}
}
// End of Code Modification - BVH Auto-Merged Vegetation

// Code Modification - BVH Auto Merge Physics: Refit from the completed raster spine pose within the existing vegetation budget.
CSvoBvhScene::TBlasPtr CSvoBvhScene::RefitMergedVegetation(const CMergedMeshRenderNode& node, uint32 group, uint32 sample,
                                                        const Matrix34& transform, CStatObj& object, IMaterial& material,
	                                                    const TBlasPtr& source, bool updatePose, std::vector<DualQuat>& palette, EMergedPoseUpdate* pPoseUpdate)
{
	if (source->numTriangles > m_vegetationTrianglesRemaining)
		return source;

	const auto key = std::make_tuple(&node, group, sample);
	const auto pMesh = object.GetRenderMesh();
	auto found = m_mergedVegetation.find(key);
	const bool cachedPose = found != m_mergedVegetation.end() && found->second.pSource == pMesh && found->second.poseSignature;
	if (!updatePose || !node.GetSampleSpinePose(group, sample, transform, palette))
	{
		// Code Modification - BVH Auto Merge Diagnostics: Keep unscheduled instances distinct from missing poses.
		if (pPoseUpdate && updatePose)
			*pPoseUpdate = EMergedPoseUpdate::NoSimulation;
		if (!cachedPose)
			return source;
		m_vegetationTrianglesRemaining -= found->second.pBlas->numTriangles;
		return found->second.pBlas;
	}
	if (found == m_mergedVegetation.end() || found->second.pSource != pMesh)
	{
		if (!m_buildBudget)
			return source;
		--m_buildBudget;
		SSkinnedBlas mesh;
		if (!CreateSkinnedBlas(pMesh, material, mesh, object.m_pBoneMapping))
			return source;
		found = m_mergedVegetation.insert_or_assign(key, std::move(mesh)).first;
	}

	SSkinnedBlas& mesh = found->second;
	const uint64 signature = HashBytes(1469598103934665603ull, palette.data(), palette.size() * sizeof(DualQuat));
	// Code Modification - BVH Auto Merge Diagnostics: A matching signature is a valid, unchanged simulation sample.
	const bool changed = signature != mesh.poseSignature;
	if (changed)
	{
		if (!UpdateSkinnedBlas(mesh, palette, Vec3(ZERO), false, 0.0f))
			return source;
		if (!mesh.poseSignature && GetCVars()->e_svoTI_BVH_Debug)
			PrintMessage("SVO BVH Auto Merge physics: %u joints, %u triangles", uint32(palette.size()), mesh.pBlas->numTriangles);
		mesh.poseSignature = signature;
	}
	if (pPoseUpdate)
		*pPoseUpdate = changed ? EMergedPoseUpdate::Refitted : EMergedPoseUpdate::Unchanged;
	// End of Code Modification - BVH Auto Merge Diagnostics
	m_vegetationTrianglesRemaining -= mesh.pBlas->numTriangles;
	return mesh.pBlas;
}
// End of Code Modification - BVH Auto Merge Physics

// Code Modification - SVOGI Deformable Reflections: Evaluate the pose even when the character is outside the raster view.
void CSvoBvhScene::GatherCharacter(IRenderNode* pNode, size_t maxInstances, const SRenderingPassInfo* pPassInfo)
{
	Matrix34A nodeTM;
	ICharacterInstance* pCharacter = pNode->GetEntityCharacter(&nodeTM);
	if (!pCharacter || fabs_tpl(nodeTM.Determinant()) < 1e-12f)
		return;

	IAttachmentManager* pAttachments = pCharacter->GetIAttachmentManager();
	if (!pAttachments)
		return;

	pCharacter->FinishAnimationComputations();
	const ISkeletonPose* pPose = pCharacter->GetISkeletonPose();
	const IDefaultSkeleton& skeleton = pCharacter->GetIDefaultSkeleton();
	if (!pPose || !skeleton.GetJointCount())
		return;

	std::vector<DualQuat> skeletonPalette(skeleton.GetJointCount());
	for (uint32 joint = 0; joint < skeleton.GetJointCount(); ++joint)
		skeletonPalette[joint] = pPose->GetAbsJointByID(joint) * skeleton.GetDefaultAbsJointByID(joint).GetInverted();

	DynArray<uint16> jointRemap;
	std::vector<DualQuat> skinPalette;
	// Code Modification - BVH Reflection Poses: Request work only for characters contributing geometry to the BVH.
	const size_t firstCharacterInstance = m_gathered.size();
	// Code Modification - BVH Offscreen Cloth: In-view characters already schedule their native raster job.
	const bool requestCloth = pPassInfo && (pCharacter->GetFlags() & CS_FLAG_UPDATE) &&
	                          !pPassInfo->GetCamera().IsAABBVisible_F(pNode->GetBBox());
	// End of Code Modification - BVH Offscreen Cloth
	for (int i = 0; i < pAttachments->GetAttachmentCount() && m_gathered.size() < maxInstances; ++i)
	{
		IAttachment* pAttachment = pAttachments->GetInterfaceByIndex(i);
		if (!pAttachment || pAttachment->IsAttachmentHidden())
			continue;
		// Code Modification - BVH Cloth Fallback: Keep the attachment visible when the simulation has no current mesh.
		const bool isCloth = pAttachment->GetType() == CA_VCLOTH;
		if (isCloth)
		{
			// Code Modification - BVH Offscreen Cloth: Consume the last complete pose before reusing a simulation slot.
			const bool gatheredCloth = GatherSimulatedAttachment(*pCharacter, *pAttachment, Matrix34(nodeTM));
			if (requestCloth)
			{
				if (IAttachmentSkin* pCloth = pAttachment->GetIAttachmentSkin())
					pCloth->RequestReflectionCloth(Matrix34(nodeTM), *pPassInfo);
			}
			if (gatheredCloth)
				continue;
			// End of Code Modification - BVH Offscreen Cloth
		}
		if (!isCloth && pAttachment->GetType() != CA_SKIN)
			continue;
		// End of Code Modification - BVH Cloth Fallback

		IAttachmentSkin* pSkin = pAttachment->GetIAttachmentSkin();
		IAttachmentObject* pObject = pAttachment->GetIAttachmentObject();
		ISkin* pSkinModel = pSkin ? pSkin->GetISkin() : nullptr;
		if (!pObject || !pSkinModel || !pSkinModel->GetNumLODs())
			continue;

		const uint32 preferredLod = min(uint32(max(GetCVars()->e_svoTI_BVH_ObjectsLod, 0)), pSkinModel->GetNumLODs() - 1);
		uint32 lod = preferredLod;
		Vec3 meshOffset(ZERO);
		bool linearSkinning = false;
		IRenderMesh* pSource = pSkin->GetBindSkinningSource(lod, jointRemap, meshOffset, linearSkinning);
		if (!pSource && lod != 0)
		{
			lod = 0;
			pSource = pSkin->GetBindSkinningSource(lod, jointRemap, meshOffset, linearSkinning);
		}
		// The character slot material covers the base skeleton. Attachments choose their own material in RenderAttachment.
		IMaterial* pMaterial = pObject->GetReplacementMaterial(lod);
		if (!pMaterial)
			pMaterial = pSkinModel->GetIMaterial(lod);
		if (!pSource || !pMaterial)
			continue;

		auto it = m_skinned.find(pAttachment);
		// Code Modification - BVH Cloth Fallback: Reuse the geometry allocation when both paths share the topology.
		if (it == m_skinned.end() || it->second.pSource != pSource || it->second.skinVertices.empty())
		{
			if (!m_buildBudget)
				continue;
			--m_buildBudget;
			SSkinnedBlas mesh;
			if (!CreateSkinnedBlas(pSource, *pMaterial, mesh))
				continue;
			if (GetCVars()->e_svoTI_BVH_Debug)
				PrintMessage("SVO skinned reflections: %s / %s, LOD %u, %u triangles", pCharacter->GetFilePath(),
				             pAttachment->GetName(), lod, mesh.pBlas->numTriangles);
			if (it != m_skinned.end())
				m_skinned.erase(it);
			it = m_skinned.emplace(pAttachment, std::move(mesh)).first;
		}

		SSkinnedBlas& mesh = it->second;
		if (mesh.pBlas->lastUsedFrame != m_frameId)
		{
			skinPalette.resize(jointRemap.size());
			bool validRemap = true;
			for (size_t joint = 0; joint < jointRemap.size(); ++joint)
			{
				if (jointRemap[joint] >= skeletonPalette.size())
				{
					validRemap = false;
					break;
				}
				skinPalette[joint] = skeletonPalette[jointRemap[joint]];
			}
			if (!validRemap)
				continue;
			// A paused pose can keep its entire mesh payload and TLAS bounds.
			uint64 signature = HashBytes(1469598103934665603ull, &meshOffset, sizeof(meshOffset));
			signature = HashBytes(signature, &linearSkinning, sizeof(linearSkinning));
			signature = HashBytes(signature, skinPalette.data(), skinPalette.size() * sizeof(DualQuat));
			// Code Modification - SVOGI Hair Reflections: The raster wind uses UI frame time even with a still skeleton.
			const bool hasWind = UpdateHairWind(mesh, *pMaterial);
			const float windTime = hasWind ? gEnv->pTimer->GetFrameStartTime(ITimer::ETIMER_UI).GetSeconds() : 0.0f;
			if (hasWind && mesh.poseSignature == 0 && GetCVars()->e_svoTI_BVH_Debug)
				PrintMessage("SVO hair reflections: wind deformation enabled for %s / %s", pCharacter->GetFilePath(), pAttachment->GetName());
			if (!mesh.hairWindBySubset.empty())
			{
				signature = HashBytes(signature, &windTime, sizeof(windTime));
				signature = HashBytes(signature, mesh.hairWindBySubset.data(), mesh.hairWindBySubset.size() * sizeof(SSkinnedBlas::SWind));
			}
			// End of Code Modification - SVOGI Hair Reflections
			// Code Modification - BVH Cloth Fallback: A completed simulation carries a different type of pose revision.
			if (mesh.simulatedCloth || signature != mesh.poseSignature)
			{
				if (!UpdateSkinnedBlas(mesh, skinPalette, meshOffset, linearSkinning, windTime))
					continue;
				mesh.poseSignature = signature;
				mesh.simulatedCloth = false;
			}
			// End of Code Modification - BVH Cloth Fallback
			mesh.pBlas->lastUsedFrame = m_frameId;
			m_gathered.push_back({ mesh.pBlas, Matrix34(nodeTM), pMaterial, uint32(reinterpret_cast<UINT_PTR>(pAttachment) >> 4) });
			// Code Modification - BVH Cloth Diagnostics: Distinguish the skeleton fallback from simulation in captures.
			if (isCloth && (m_frameId & 15u) == 0)
			{
				static const bool logCloth = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectionclothlog") != nullptr;
				if (logCloth)
			{
				// Code Modification - BVH Cloth Diagnostics: Compare world bounds from the simulated and skinned poses.
				const AABB worldBounds = AABB::CreateTransformedAABB(Matrix34(nodeTM), mesh.pBlas->localBox);
					PrintMessage("SVO cloth pose: frame=%u source=skeleton %s / %s", m_frameId,
					             pCharacter->GetFilePath(), pAttachment->GetName());
				PrintMessage("SVO cloth bounds: frame=%u source=skeleton center=(%.3f,%.3f,%.3f) size=(%.3f,%.3f,%.3f)", m_frameId,
				             worldBounds.GetCenter().x, worldBounds.GetCenter().y, worldBounds.GetCenter().z,
				             worldBounds.GetSize().x, worldBounds.GetSize().y, worldBounds.GetSize().z);
				// End of Code Modification - BVH Cloth Diagnostics
			}
			}
			// End of Code Modification - BVH Cloth Diagnostics
		}
	}

	// Code Modification - BVH Reflection Poses: Keep the existing animation policy and renew the request for the next scheduler tick.
	const int flags = pCharacter->GetFlags();
	if (m_gathered.size() != firstCharacterInstance && (flags & CS_FLAG_UPDATE))
		pCharacter->SetFlags(flags | CS_FLAG_REFLECTION_POSE_REQUEST);
}
// End of Code Modification - SVOGI Deformable Reflections

// Code Modification - SVOGI Deformable Reflections: Refit cloth from the completed CPU deformation used by rasterization.
// Code Modification - BVH Cloth Fallback: Report a usable simulated instance to the caller.
bool CSvoBvhScene::GatherSimulatedAttachment(ICharacterInstance& character, IAttachment& attachment, const Matrix34& nodeTM)
{
	IAttachmentSkin* pSkin = attachment.GetIAttachmentSkin();
	IAttachmentObject* pObject = attachment.GetIAttachmentObject();
	if (!pSkin || !pObject || !pSkin->GetISkin())
		return false;
	IRenderMesh* pTopology = nullptr;
	uint32 lod = 0;
	int frameId = 0;
	IRenderMesh* pMesh = pSkin->GetCompletedSimulationMesh(pTopology, lod, frameId);
	if (!pMesh || !pTopology || pMesh->GetVerticesCount() != pTopology->GetVerticesCount() ||
	    pMesh->GetIndicesCount() != pTopology->GetIndicesCount())
		return false;

	IMaterial* pMaterial = pObject->GetReplacementMaterial(lod);
	if (!pMaterial)
		pMaterial = pSkin->GetISkin()->GetIMaterial(lod);
	if (!pMaterial)
		return false;

	auto it = m_skinned.find(&attachment);
	if (it == m_skinned.end() || it->second.pSource != pTopology)
	{
		if (m_buildBudget == 0)
			return false;
		--m_buildBudget;
		SSkinnedBlas cloth;
		// Code Modification - BVH Cloth Fallback: Build both pose inputs from one topology when skin weights exist.
		if (!CreateSkinnedBlas(pTopology, *pMaterial, cloth))
		{
			SBuildJob job;
			if (!GatherMesh(pTopology, job) || !(cloth.pBlas = BuildBlas(job, &cloth.cornerVertexIds)))
				return false;
			cloth.pSource = pTopology;
		}
		// End of Code Modification - BVH Cloth Fallback
		if (it != m_skinned.end())
			m_skinned.erase(it);
		it = m_skinned.emplace(&attachment, std::move(cloth)).first;
	}

	SSkinnedBlas& cloth = it->second;
	if (cloth.pBlas->lastUsedFrame == m_frameId)
		return true;

	const uint64 revision = uint64(frameId) + 1;
	if (!cloth.simulatedCloth || cloth.poseSignature != revision)
	{
		{
			IRenderMesh::ThreadAccessLock lock(pMesh);
			int posStride = 0;
			const uint8* pPositions = pMesh->GetPosPtrNoCache(posStride, FSL_READ);
			if (!pPositions)
				return false;

			int tangentStride = 0;
			const uint8* pTangents = pMesh->GetTangentPtr(tangentStride, FSL_READ);
			cloth.posedPositions.resize(pMesh->GetVerticesCount());
			cloth.posedNormals.resize(pTangents ? cloth.posedPositions.size() : 0);
			// Code Modification - BVH Cloth Hit Tangents: Preserve the simulated tangent basis for normal maps.
			cloth.posedTangentAngles.resize(cloth.posedNormals.size());
			for (size_t i = 0; i < cloth.posedPositions.size(); ++i)
			{
				cloth.posedPositions[i] = *reinterpret_cast<const Vec3*>(pPositions + i * posStride);
				if (pTangents)
				{
					Vec4 t, b;
					reinterpret_cast<const SPipTangents*>(pTangents + i * tangentStride)->GetTB(t, b);
					const Vec3 tangent(t.x, t.y, t.z);
					const Vec3 n = tangent.Cross(Vec3(b.x, b.y, b.z)) * t.w;
					cloth.posedNormals[i] = SvoBvh::PackUnitVectorOct(n.x, n.y, n.z);
					cloth.posedTangentAngles[i] = PackHitTangent(cloth.posedNormals[i], tangent, t.w < 0.0f);
				}
			}
			// End of Code Modification - BVH Cloth Hit Tangents
			if (pTangents)
				pMesh->UnlockStream(VSF_TANGENTS);
			pMesh->UnlockStream(VSF_GENERAL);
		}

		// Code Modification - BVH Cloth Fallback: Discard wind from the previous skinned pose.
		cloth.hairWindBySubset.clear();
		if (!RefitPosedBlas(cloth))
			return false;
		cloth.poseSignature = revision;
		// Code Modification - BVH Cloth Diagnostics: Report usable simulated poses even when the BLAS already existed.
		if (!cloth.simulatedCloth && GetCVars()->e_svoTI_BVH_Debug)
			PrintMessage("SVO simulated cloth reflections: %s / %s, LOD %u, %u triangles", character.GetFilePath(),
			             attachment.GetName(), lod, cloth.pBlas->numTriangles);
		cloth.simulatedCloth = true;
		// End of Code Modification - BVH Cloth Fallback
	}

	cloth.pBlas->lastUsedFrame = m_frameId;
	m_gathered.push_back({ cloth.pBlas, nodeTM, pMaterial, uint32(reinterpret_cast<UINT_PTR>(&attachment) >> 4) });
	// Code Modification - BVH Cloth Diagnostics: A changing completed revision and vertex hash verify a fresh simulated mesh.
	if ((m_frameId & 15u) == 0)
	{
		static const bool logCloth = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectionclothlog") != nullptr;
		if (logCloth)
		{
			const uint64 hash = HashBytes(1469598103934665603ull, cloth.posedPositions.data(), cloth.posedPositions.size() * sizeof(Vec3));
			PrintMessage("SVO cloth pose: frame=%u source=simulation revision=%d vertices=%llx %s / %s", m_frameId,
			             frameId, static_cast<unsigned long long>(hash), character.GetFilePath(), attachment.GetName());
			// Code Modification - BVH Cloth Diagnostics: Report the bounds published to the reflection traversal.
			const AABB worldBounds = AABB::CreateTransformedAABB(nodeTM, cloth.pBlas->localBox);
			PrintMessage("SVO cloth bounds: frame=%u source=simulation center=(%.3f,%.3f,%.3f) size=(%.3f,%.3f,%.3f)", m_frameId,
			             worldBounds.GetCenter().x, worldBounds.GetCenter().y, worldBounds.GetCenter().z,
			             worldBounds.GetSize().x, worldBounds.GetSize().y, worldBounds.GetSize().z);
			// End of Code Modification - BVH Cloth Diagnostics
		}
	}
	// End of Code Modification - BVH Cloth Diagnostics
	return true;
}
// End of Code Modification - BVH Cloth Fallback
// End of Code Modification - SVOGI Deformable Reflections

void CSvoBvhScene::AddRenderNode(IRenderNode* pNode, const Vec3& vCameraPos, float radiusSq)
{
	// Proxies exist for physics and ray casts only; they are not what the camera sees.
	if (pNode->GetRndFlags() & (ERF_COLLISION_PROXY | ERF_RAYCAST_PROXY | ERF_PENDING_DELETE | ERF_HIDDEN))
		return;
	if (pNode->IsHidden())
		return;

	const AABB nodeBox = pNode->GetBBox();
	if (nodeBox.GetDistanceSqr(vCameraPos) > radiusSq)
		return;

	Matrix34A nodeTM;
	CStatObj* pStatObj = static_cast<CStatObj*>(pNode->GetEntityStatObj(0, &nodeTM));
	if (!pStatObj)
		return;

	IMaterial* pMaterial = pNode->GetMaterial();
	if (!pMaterial)
		pMaterial = pStatObj->GetMaterial();
	if (!pMaterial)
		return;

	// Code Modification - BVH Foliage Physics: The physics palette indexes the mesh that owns the rope skin weights.
	const CVegetation* pVegetation = pNode->GetRenderNodeType() == eERType_Vegetation ? static_cast<const CVegetation*>(pNode) : nullptr;
	auto* pFoliage = m_vegetationTrianglesRemaining ? static_cast<CStatObjFoliage*>(pNode->GetFoliage(-1)) : nullptr;
	if (pVegetation && pFoliage && pFoliage->GetIRenderNode() != pNode)
		pFoliage = nullptr;
	if (pFoliage && pFoliage->m_pStatObj && pFoliage->m_pStatObj->GetRenderMesh())
		pStatObj = pFoliage->m_pStatObj;
	else
		pStatObj = static_cast<CStatObj*>(pStatObj->GetLodObject(max(GetCVars()->e_svoTI_BVH_ObjectsLod, 0), true));
	// End of Code Modification - BVH Foliage Physics
	if (!pStatObj || (pStatObj->m_nFlags & STATIC_OBJECT_HIDDEN))
		return;

	// The node pointer identifies the instance across frames (debug colouring, future history rejection).
	const uint32 instanceId = uint32(reinterpret_cast<UINT_PTR>(pNode) >> 4);
	const Matrix34 objectToWorld(nodeTM);

	if (IRenderMesh* pRenderMesh = pStatObj->GetRenderMesh())
	{
		AddMeshInstance(pRenderMesh, objectToWorld, pMaterial, instanceId, pVegetation, pFoliage);
		return;
	}

	// Compound object without a merged mesh: every visible mesh part is an instance of its own.
	const int numSubObjects = pStatObj->GetSubObjectCount();
	for (int i = 0; i < numSubObjects; ++i)
	{
		IStatObj::SSubObject* pSubObject = pStatObj->GetSubObject(i);
		if (!pSubObject || pSubObject->nType != STATIC_SUB_OBJECT_MESH || pSubObject->bHidden || !pSubObject->pStatObj)
			continue;
		if (IRenderMesh* pRenderMesh = pSubObject->pStatObj->GetRenderMesh())
			AddMeshInstance(pRenderMesh, objectToWorld * pSubObject->tm, pMaterial, instanceId + uint32(i) + 1u, pVegetation,
			                m_vegetationTrianglesRemaining ? static_cast<CStatObjFoliage*>(pSubObject->pFoliage) : nullptr);
	}
}

void CSvoBvhScene::AddMeshInstance(IRenderMesh* pRenderMesh, const Matrix34& objectToWorld, IMaterial* pMaterial, uint32 instanceId, const CVegetation* pVegetation, CStatObjFoliage* pFoliage)
{
	// A matrix that cannot be inverted has no world to object transform to trace with.
	if (fabs_tpl(objectToWorld.Determinant()) < 1e-12f)
		return;

	TBlasPtr pBlas;
	if (pFoliage && pFoliage->m_pStatObj && pFoliage->m_pStatObj->GetRenderMesh() == pRenderMesh)
		pBlas = RefitPhysicalFoliage(*pFoliage, pRenderMesh, objectToWorld, *pMaterial);
	const bool physicallyPosed = pBlas != nullptr;
	if (!pBlas)
		pBlas = FindOrRequestBlas(pRenderMesh);
	if (!pBlas)
		return;

	pBlas->lastUsedFrame = m_frameId;
	// Code Modification - BVH Vegetation: Keep a shared static instance when no wind pose is needed.
	if (!physicallyPosed && pVegetation && m_vegetationTrianglesRemaining >= pBlas->numTriangles && GetCVars()->e_VegetationBending)
		pBlas = RefitVegetation(*pVegetation, instanceId, objectToWorld, *pMaterial, pBlas);
	// End of Code Modification - BVH Vegetation

	SGatheredInstance instance;
	instance.pBlas = pBlas;
	instance.objectToWorld = objectToWorld;
	instance.pMaterial = pMaterial;
	instance.instanceId = instanceId;
	m_gathered.push_back(instance);
}

// Code Modification - BVH Foliage Physics: Reuse skinned BLAS refits and preserve static geometry as the budget fallback.
CSvoBvhScene::TBlasPtr CSvoBvhScene::RefitPhysicalFoliage(CStatObjFoliage& foliage, IRenderMesh* pMesh, const Matrix34& objectToWorld, IMaterial& material)
{
	if (!m_vegetationTrianglesRemaining || pMesh->GetIndicesCount() / 3 > int(m_vegetationTrianglesRemaining))
		return nullptr;

	std::vector<DualQuat> palette;
	if (!foliage.GetReflectionSkinningPose(objectToWorld, palette))
		return nullptr;

	auto it = m_physicalFoliage.find(&foliage);
	if (it == m_physicalFoliage.end() || it->second.pSource != pMesh)
	{
		if (!m_buildBudget)
			return nullptr;
		--m_buildBudget;
		SSkinnedBlas mesh;
		if (!CreateSkinnedBlas(pMesh, material, mesh))
			return nullptr;
		it = m_physicalFoliage.insert_or_assign(&foliage, std::move(mesh)).first;
	}

	SSkinnedBlas& mesh = it->second;
	const uint64 signature = HashBytes(1469598103934665603ull, palette.data(), palette.size() * sizeof(DualQuat));
	if (signature != mesh.poseSignature)
	{
		if (!UpdateSkinnedBlas(mesh, palette, Vec3(ZERO), false, 0.0f))
			return nullptr;
		if (!mesh.poseSignature && GetCVars()->e_svoTI_BVH_Debug)
			PrintMessage("SVO BVH foliage physics: %u joints, %u triangles", uint32(palette.size()), mesh.pBlas->numTriangles);
		mesh.poseSignature = signature;
	}
	m_vegetationTrianglesRemaining -= mesh.pBlas->numTriangles;
	return mesh.pBlas;
}
// End of Code Modification - BVH Foliage Physics

// Code Modification - BVH Vegetation: Use the same bilinear wind grid and main bend as ModificatorVT.cfi.
CSvoBvhScene::TBlasPtr CSvoBvhScene::RefitVegetation(const CVegetation& vegetation, uint32 instanceId, const Matrix34& objectToWorld, IMaterial& material, const TBlasPtr& source)
{
	FUNCTION_PROFILER_3DENGINE;
	const StatInstGroup& group = vegetation.GetStatObjGroup();
	if (!GetCVars()->e_Wind || group.fBending == 0.0f)
		return source;

	const SWindGrid& grid = Get3DEngine()->GetSubmittedWindGrid();
	if (!grid.m_pData || grid.m_nWidth <= 0 || grid.m_nHeight <= 0)
		return source;

	const Vec3 position = objectToWorld.GetTranslation();
	// The GPU normalizes the world offset by the texture dimensions before bilinear sampling.
	const float x = clamp_tpl(position.x - grid.m_vCentr.x + 0.5f * grid.m_nWidth * grid.m_fCellSize - 0.5f, 0.0f, float(grid.m_nWidth - 1));
	const float y = clamp_tpl(position.y - grid.m_vCentr.y + 0.5f * grid.m_nHeight * grid.m_fCellSize - 0.5f, 0.0f, float(grid.m_nHeight - 1));
	const int x0 = int(x), y0 = int(y);
	const int x1 = min(x0 + 1, grid.m_nWidth - 1), y1 = min(y0 + 1, grid.m_nHeight - 1);
	const auto readWind = [&grid](int column, int row)
	{
		const CryHalf2& sample = grid.m_pData[row * grid.m_nWidth + column];
		return Vec2(CryConvertHalfToFloat(sample.x), CryConvertHalfToFloat(sample.y));
	};
	const Vec2 a = LERP(readWind(x0, y0), readWind(x1, y0), x - x0);
	const Vec2 b = LERP(readWind(x0, y1), readWind(x1, y1), x - x0);
	const Vec2 wind = LERP(a, b, y - y0);
	if (wind.GetLengthSquared() <= 1e-10f)
		return source;

	const float radius = group.GetStatObj() ? group.GetStatObj()->GetRadiusVert() : 1.0f;
	const float frequency = 0.4f / (radius + 1.0f) + 0.2f;
	const float time = gEnv->pTimer->GetCurrTime(ITimer::ETIMER_UI);
	const Vec2 amplitude(wind.x * 0.008f + wind.y * 0.002f, wind.y * 0.008f - wind.x * 0.002f);
	const Vec2 gust(sinf((time * frequency + position.x * 0.125f) * gf_PI) * amplitude.x,
	                sinf((time * frequency * 1.125f + position.y * 0.125f) * gf_PI) * amplitude.y);
	const float scale = 0.1f * group.fBending;
	const Vec2 worldBend = (wind + gust * 50.0f) * scale;
	const float instanceScale = objectToWorld.GetRow(0).GetLength();
	if (instanceScale <= 1e-6f)
		return source;
	const Vec3 bend(
		(worldBend.x * objectToWorld.m00 + worldBend.y * objectToWorld.m10) / instanceScale,
		(worldBend.x * objectToWorld.m01 + worldBend.y * objectToWorld.m11) / instanceScale,
		wind.GetLength() * 2.0f * scale);

	const auto key = std::make_pair(&vegetation, instanceId);
	auto it = m_vegetation.find(key);
	const bool newPose = it == m_vegetation.end() || it->second.source != source;
	if (newPose || !it->second.bend.IsEquivalent(bend, 1e-5f))
	{
		const I3DEngine::SSvoBvhMeshData& bind = *source->pData;
		std::vector<SSvoBvhVertexGpu> triangles(bind.triangles.Count());
		std::vector<SvoBvh::SWideNodeGpu> nodes(bind.nodes.Count());
		memcpy(triangles.data(), bind.triangles.data.data(), bind.triangles.data.size());
		memcpy(nodes.data(), bind.nodes.data.data(), bind.nodes.data.size());

		std::vector<bool> grass(source->numSubsets, false);
		for (uint32 subset = 0; subset < source->numSubsets; ++subset)
		{
			if (auto* pShader = material.GetShaderItem(int(subset)).m_pShader)
				grass[subset] = HasShaderGenerationBit(*pShader, "%GRASS");
		}
		std::vector<SvoBvh::SBox> primitiveBounds(source->numTriangles), nodeBounds;
		for (uint32 slot = 0; slot < source->numTriangles; ++slot)
		{
			auto& bounds = primitiveBounds[slot];
			bounds.Reset();
			const size_t first = size_t(slot) * 3;
			const bool isGrass = grass[triangles[first].w];
			for (size_t corner = first; corner < first + 3; ++corner)
			{
				auto& vertex = triangles[corner];
				const Vec3 original(vertex.x, vertex.y, vertex.z);
				const float factor = sqr(original.z * bend.z);
				Vec3 bent = original + Vec3(bend.x, bend.y, 0.0f) * factor;
				if (!isGrass)
					bent = bent.GetNormalizedSafe() * original.GetLength();
				if (!bent.IsValid())
					return source;
				vertex.x = bent.x;
				vertex.y = bent.y;
				vertex.z = bent.z;
				const float mins[] = { bent.x - 1e-4f, bent.y - 1e-4f, bent.z - 1e-4f };
				const float maxs[] = { bent.x + 1e-4f, bent.y + 1e-4f, bent.z + 1e-4f };
				bounds.Add(mins, maxs);
			}
		}

		SvoBvh::SBox bounds;
		if (!SvoBvh::RefitWide(nodes, primitiveBounds, nodeBounds, bounds))
			return source;

		_smart_ptr<I3DEngine::SSvoBvhMeshData> data = new I3DEngine::SSvoBvhMeshData;
		AssignBuffer(data->nodes, nodes);
		AssignBuffer(data->triangles, triangles);
		// Main raster bending changes positions while preserving the authored shading basis.
		data->attributes = bind.attributes;
		data->bDeformable = true;

		if (newPose)
		{
			SVegetationBlas pose;
			pose.source = source;
			pose.posed = std::make_shared<SBlas>(*source);
			it = m_vegetation.insert_or_assign(key, std::move(pose)).first;
			if (GetCVars()->e_svoTI_BVH_Debug)
				PrintMessage("SVO BVH vegetation bend: instance %u, %u triangles, wind=(%.3f, %.3f)", instanceId, source->numTriangles, wind.x, wind.y);
		}
		it->second.bend = bend;
		it->second.posed->pData = data;
		it->second.posed->localBox = AABB(Vec3(bounds.vMin[0], bounds.vMin[1], bounds.vMin[2]), Vec3(bounds.vMax[0], bounds.vMax[1], bounds.vMax[2]));
	}

	auto& pose = it->second.posed;
	pose->lastUsedFrame = m_frameId;
	m_vegetationTrianglesRemaining -= source->numTriangles;
	return pose;
}
// End of Code Modification - BVH Vegetation

CSvoBvhScene::TBlasPtr CSvoBvhScene::FindOrRequestBlas(IRenderMesh* pRenderMesh)
{
	SMeshKey key;
	key.pMesh = pRenderMesh;
	key.numVertices = pRenderMesh->GetVerticesCount();
	key.numIndices = pRenderMesh->GetIndicesCount();

	auto itCache = m_blasCache.find(key);
	if (itCache != m_blasCache.end())
		return itCache->second;

	// Being built on a worker, or over this frame's budget: the mesh keeps its voxel reflection until its turn.
	if (m_buildsInFlight.find(key) != m_buildsInFlight.end())
		return nullptr;

	auto itRetry = m_retryFrame.find(key);
	if (itRetry != m_retryFrame.end() && m_frameId < itRetry->second)
		return nullptr;

	if (m_buildBudget <= 0 || int(m_buildsInFlight.size()) >= max(GetCVars()->e_svoTI_BVH_BuildsPerFrame, 1) * 4)
		return nullptr;

	if (key.numVertices <= 0 || key.numIndices < 3 || key.numIndices / 3 > kMaxMeshTriangles)
	{
		m_blasCache[key] = nullptr;
		return nullptr;
	}

	--m_buildBudget;

	TBuildJobPtr pJob = std::make_shared<SBuildJob>();
	pJob->key = key;
	if (!GatherMesh(pRenderMesh, *pJob))
	{
		// Streams not in memory yet (streaming): ask again later instead of remembering the mesh as broken.
		m_retryFrame[key] = m_frameId + kRetryFrames;
		return nullptr;
	}
	m_retryFrame.erase(key);

	if (pJob->indices.empty())
	{
		m_blasCache[key] = nullptr;
		return nullptr;
	}

	m_buildsInFlight[key] = pJob;
	++m_numJobsRunning;

	// The build is pure CPU work over the copied arrays, so it leaves the main thread.
	gEnv->pJobManager->AddLambdaJob("SvoBvhBuildBlas", [this, pJob]()
	{
		pJob->pResult = BuildBlas(*pJob);
		// The source arrays are large and no longer needed.
		std::vector<Vec3>().swap(pJob->positions);
		std::vector<Vec2>().swap(pJob->uvs);
		std::vector<uint32>().swap(pJob->packedNormals);
		std::vector<uint32>().swap(pJob->indices);
		std::vector<uint16>().swap(pJob->subsetIds);
		{
			AUTO_LOCK(m_finishedLock);
			m_finishedBuilds.push_back(pJob);
		}
		--m_numJobsRunning;
	}, JobManager::eLowPriority, &m_buildJobState);

	return nullptr;
}

bool CSvoBvhScene::GatherMesh(IRenderMesh* pRenderMesh, SBuildJob& job, SSkinnedBlas* pSkin)
{
	pRenderMesh->LockForThreadAccess();

	bool bResult = false;

	const int numVertices = pRenderMesh->GetVerticesCount();
	const int numIndices = pRenderMesh->GetIndicesCount();

	int posStride = 0, uvStride = 0, tangentStride = 0;
	// GetPosPtr and GetUVPtr hand out full float data even for meshes stored with half precision streams.
	const uint8* pPositions = pRenderMesh->GetPosPtr(posStride, FSL_READ);
	const vtx_idx* pIndices = pRenderMesh->GetIndexPtr(FSL_READ);
	const uint8* pUVs = pRenderMesh->GetUVPtr(uvStride, FSL_READ);
	// Code Modification - BVH Hit Tangents: GetTangentPtr can return the quaternion stream.
	const uint8* pTangents = pRenderMesh->GetTangentPtr(tangentStride, FSL_READ);
	const bool quaternionTangents = pTangents && tangentStride == sizeof(SPipQTangents);
	const bool vectorTangents = pTangents && tangentStride == sizeof(SPipTangents);
	// End of Code Modification - BVH Hit Tangents

	if (pPositions && pIndices && numVertices > 0 && numIndices >= 3)
	{
		job.positions.resize(numVertices);
		for (int i = 0; i < numVertices; ++i)
			job.positions[i] = *reinterpret_cast<const Vec3*>(pPositions + size_t(posStride) * i);

		if (pUVs)
		{
			job.uvs.resize(numVertices);
			for (int i = 0; i < numVertices; ++i)
				job.uvs[i] = *reinterpret_cast<const Vec2*>(pUVs + size_t(uvStride) * i);
		}

		if (vectorTangents || quaternionTangents)
		{
			job.packedNormals.resize(numVertices);
			if (pSkin)
			{
				pSkin->bindNormals.resize(numVertices);
				pSkin->bindTangents.resize(numVertices);
			}
			for (int i = 0; i < numVertices; ++i)
			{
				// Code Modification - BVH Skinned Hit Tangents: Match the tangent basis of rasterized characters.
				Vec3 t, b, n;
				const uint8* pBasis = pTangents + size_t(i) * tangentStride;
				if (quaternionTangents)
					reinterpret_cast<const SPipQTangents*>(pBasis)->GetTBN(t, b, n);
				else
					reinterpret_cast<const SPipTangents*>(pBasis)->GetTBN(t, b, n);
				job.packedNormals[i] = SvoBvh::PackUnitVectorOct(n.x, n.y, n.z);
				if (pSkin)
				{
					pSkin->bindNormals[i] = n;
					pSkin->bindTangents[i] = Vec4(t, n.Cross(t).Dot(b) < 0.0f ? -1.0f : 1.0f);
				}
				// End of Code Modification - BVH Skinned Hit Tangents
			}
		}

		uint32 numSubsets = 1;
		TRenderChunkArray& chunks = pRenderMesh->GetChunks();
		for (const CRenderChunk& chunk : chunks)
		{
			if ((chunk.m_nMatFlags & MTL_FLAG_NODRAW) || !chunk.pRE)
				continue;

			const uint16 subsetId = uint16(max<int>(chunk.m_nMatID, 0));
			numSubsets = max(numSubsets, uint32(subsetId) + 1u);

			const uint32 lastIndex = chunk.nFirstIndexId + chunk.nNumIndices;
			for (uint32 i = chunk.nFirstIndexId; i + 2 < lastIndex && i + 2 < uint32(numIndices); i += 3)
			{
				const uint32 i0 = pIndices[i + 0];
				const uint32 i1 = pIndices[i + 1];
				const uint32 i2 = pIndices[i + 2];
				if (i0 >= uint32(numVertices) || i1 >= uint32(numVertices) || i2 >= uint32(numVertices))
					continue;

				// Zero area triangles reflect nothing and only make the hierarchy worse.
				const Vec3& v0 = job.positions[i0];
				if (((job.positions[i1] - v0).Cross(job.positions[i2] - v0)).GetLengthSquared() < 1e-14f)
					continue;

				job.indices.push_back(i0);
				job.indices.push_back(i1);
				job.indices.push_back(i2);
				job.subsetIds.push_back(subsetId);
			}
		}

		job.numSubsets = numSubsets;
		bResult = true;
	}

	pRenderMesh->UnlockStream(VSF_GENERAL);
	// Code Modification - BVH Hit Tangents: Release the stream selected by GetTangentPtr.
	if (pTangents)
		pRenderMesh->UnlockStream(quaternionTangents ? VSF_QTANGENTS : VSF_TANGENTS);
	// End of Code Modification - BVH Hit Tangents
	pRenderMesh->UnlockIndexStream();
	pRenderMesh->UnLockForThreadAccess();

	return bResult;
}

CSvoBvhScene::TBlasPtr CSvoBvhScene::BuildBlas(const SBuildJob& job, std::vector<uint32>* pCornerVertexIds)
{
	const uint32 numTriangles = uint32(job.subsetIds.size());
	if (numTriangles == 0)
		return nullptr;

	std::vector<SvoBvh::SBuildPrimitive> primitives(numTriangles);
	AABB localBox(AABB::RESET);

	for (uint32 t = 0; t < numTriangles; ++t)
	{
		const Vec3& v0 = job.positions[job.indices[t * 3 + 0]];
		const Vec3& v1 = job.positions[job.indices[t * 3 + 1]];
		const Vec3& v2 = job.positions[job.indices[t * 3 + 2]];

		AABB box(v0, v0);
		box.Add(v1);
		box.Add(v2);
		localBox.Add(box);

		// A flat triangle would give a box without thickness, which the slab test cannot enter reliably.
		SvoBvh::SBuildPrimitive& prim = primitives[t];
		for (int a = 0; a < 3; ++a)
		{
			prim.vMin[a] = box.min[a] - 1e-4f;
			prim.vMax[a] = box.max[a] + 1e-4f;
			prim.vCenter[a] = (v0[a] + v1[a] + v2[a]) * (1.0f / 3.0f);
		}
	}

	// The builder's own tree first, then the layout the shaders walk (child boxes in the parent, leaves in the references).
	std::vector<SvoBvh::SNodeGpu> tree;
	std::vector<SvoBvh::SWideNodeGpu> nodes;
	std::vector<uint32> order;
	if (!SvoBvh::Build(primitives, 4, SvoBvh::kMaxBlasDepth, tree, order) || !SvoBvh::ConvertToWide(tree, nodes))
		return nullptr;

	std::vector<SSvoBvhVertexGpu> triangles(size_t(numTriangles) * 3);
	std::vector<SSvoBvhAttributeGpu> attributes(size_t(numTriangles) * 3);
	if (pCornerVertexIds)
		pCornerVertexIds->resize(triangles.size());

	const uint32 defaultNormal = SvoBvh::PackUnitVectorOct(0.0f, 0.0f, 1.0f);

	for (uint32 slot = 0; slot < numTriangles; ++slot)
	{
		const uint32 t = order[slot];
		const uint32 corner[3] = { job.indices[t * 3 + 0], job.indices[t * 3 + 1], job.indices[t * 3 + 2] };

		// The integer base (floor of the first corner's coordinate) keeps the half precision offsets small however
		// far the texture tiles over the mesh.
		const Vec2 uv0 = job.uvs.empty() ? Vec2(0.0f, 0.0f) : job.uvs[corner[0]];
		const int baseU = int(floorf(uv0.x));
		const int baseV = int(floorf(uv0.y));

		// Without a tangent stream the face normal stands in for the vertex normals.
		uint32 faceNormal = defaultNormal;
		if (job.packedNormals.empty())
		{
			const Vec3 n = (job.positions[corner[1]] - job.positions[corner[0]]).Cross(job.positions[corner[2]] - job.positions[corner[0]]);
			faceNormal = SvoBvh::PackUnitVectorOct(n.x, n.y, n.z);
		}

		for (int c = 0; c < 3; ++c)
		{
			if (pCornerVertexIds)
				(*pCornerVertexIds)[size_t(slot) * 3 + c] = corner[c];

			const Vec3& p = job.positions[corner[c]];
			SSvoBvhVertexGpu& vertex = triangles[size_t(slot) * 3 + c];
			vertex.x = p.x;
			vertex.y = p.y;
			vertex.z = p.z;
			vertex.w = 0;

			const Vec2 uv = job.uvs.empty() ? Vec2(0.0f, 0.0f) : job.uvs[corner[c]];
			SSvoBvhAttributeGpu& attribute = attributes[size_t(slot) * 3 + c];
			attribute.uv = SvoBvh::PackUV(uv.x - float(baseU), uv.y - float(baseV));
			attribute.normal = job.packedNormals.empty() ? faceNormal : job.packedNormals[corner[c]];
		}

		triangles[size_t(slot) * 3 + 0].w = job.subsetIds[t];
		triangles[size_t(slot) * 3 + 1].w = SvoBvh::PackUVBase(baseU, baseV);
	}

	TBlasPtr pBlas = std::make_shared<SBlas>();
	pBlas->pData = new I3DEngine::SSvoBvhMeshData;
	AssignBuffer(pBlas->pData->nodes, nodes);
	AssignBuffer(pBlas->pData->triangles, triangles);
	AssignBuffer(pBlas->pData->attributes, attributes);
	pBlas->numTriangles = numTriangles;
	pBlas->numSubsets = job.numSubsets;
	pBlas->localBox = localBox;
	return pBlas;
}

// Code Modification - SVOGI Deformable Reflections: Keep immutable renderer snapshots while updating a skin in place in the layout.
bool CSvoBvhScene::CreateSkinnedBlas(IRenderMesh* pMesh, IMaterial& material, SSkinnedBlas& result, const SMeshBoneMapping_uint8* pVegetationWeights)
{
	SBuildJob job;
	SSkinnedBlas skin;
	if (!GatherMesh(pMesh, job, &skin) || job.indices.empty())
		return false;

	pMesh->LockForThreadAccess();
	int stride = 0;
	const uint8* pWeights = pMesh->GetHWSkinPtr(stride, FSL_READ);
	if (pWeights && stride >= int(sizeof(SVF_W4B_I4S)) && size_t(pMesh->GetVerticesCount()) == job.positions.size())
	{
		skin.skinVertices.resize(job.positions.size());
		for (size_t vertex = 0; vertex < skin.skinVertices.size(); ++vertex)
		{
			SVF_W4B_I4S source;
			memcpy(&source, pWeights + vertex * stride, sizeof(source));
			memcpy(skin.skinVertices[vertex].joints, source.indices, sizeof(source.indices));
			memcpy(skin.skinVertices[vertex].weights, source.weights.bcolor, sizeof(source.weights.bcolor));
		}
	}
	if (pWeights)
		pMesh->UnlockStream(VSF_HWSKIN_INFO);

	// Code Modification - BVH Auto Merge Physics: Auto Merge uses stat-object weights when the render mesh lacks a skin stream.
	if (pVegetationWeights && skin.skinVertices.empty())
	{
		skin.skinVertices.resize(job.positions.size());
		for (size_t vertex = 0; vertex < skin.skinVertices.size(); ++vertex)
		{
			auto& target = skin.skinVertices[vertex];
			const auto& source = pVegetationWeights[vertex];
			for (size_t influence = 0; influence < 4; ++influence)
			{
				target.joints[influence] = source.boneIds[influence];
				target.weights[influence] = source.weights[influence];
			}
		}
	}
	// End of Code Modification - BVH Auto Merge Physics

	// Code Modification - SVOGI Hair Reflections: The vertex alpha masks the displacement along the hair card.
	for (uint32 subset = 0; subset < job.numSubsets && !skin.bindNormals.empty(); ++subset)
	{
		IShader* pShader = material.GetShaderItem(subset).m_pShader;
		if (!pShader || !(pShader->GetFlags2() & EF2_HAIR))
			continue;

		int colorStride = 0;
		const uint8* pColors = pMesh->GetColorPtr(colorStride, FSL_READ);
		skin.hairVertexAlpha.assign(job.positions.size(), 255);
		if (pColors)
		{
			for (size_t vertex = 0; vertex < job.positions.size(); ++vertex)
				skin.hairVertexAlpha[vertex] = pColors[vertex * colorStride + 3];
			pMesh->UnlockStream(VSF_GENERAL);
		}
		break;
	}
	// End of Code Modification - SVOGI Hair Reflections
	pMesh->UnLockForThreadAccess();

	if (skin.skinVertices.empty())
		return false;

	skin.pBlas = BuildBlas(job, &skin.cornerVertexIds);
	if (!skin.pBlas)
		return false;

	skin.bindPositions.swap(job.positions);
	skin.pSource = pMesh;
	result = std::move(skin);
	return true;
}

// Code Modification - SVOGI Hair Reflections: Read the wind parameters per material subset.
bool CSvoBvhScene::UpdateHairWind(SSkinnedBlas& mesh, IMaterial& material)
{
	if (mesh.hairVertexAlpha.empty())
		return false;

	mesh.hairWindBySubset.resize(mesh.pBlas->numSubsets);
	bool hasWind = false;
	for (uint32 subset = 0; subset < mesh.pBlas->numSubsets; ++subset)
	{
		auto& wind = mesh.hairWindBySubset[subset];
		wind = SSkinnedBlas::SWind();
		const SShaderItem& item = material.GetShaderItem(subset);
		if (!item.m_pShader || !item.m_pShaderResources || !(item.m_pShader->GetFlags2() & EF2_HAIR) ||
		    !HasShaderGenerationBit(*item.m_pShader, "%WIND_BENDING"))
			continue;

		auto& resources = *item.m_pShaderResources;
		wind.frequency = ReadShaderFloat(resources, "AnimFrequency", 0.0f);
		wind.wave0 = ReadShaderFloat(resources, "AnimAmplitudeWav0", 0.0f);
		wind.wave2 = ReadShaderFloat(resources, "AnimAmplitudeWav2", 0.0f);
		wind.phase = ReadShaderFloat(resources, "AnimPhase", 1.0f);
		hasWind |= wind.frequency != 0.0f && (wind.wave0 != 0.0f || wind.wave2 != 0.0f);
	}
	return hasWind;
}
// End of Code Modification - SVOGI Hair Reflections

bool CSvoBvhScene::UpdateSkinnedBlas(SSkinnedBlas& mesh, const std::vector<DualQuat>& skinPalette,
                                    const Vec3& meshOffset, bool linearSkinning, float windTime)
{
	const bool haveNormals = !mesh.bindNormals.empty();
	const bool haveTangents = !mesh.bindTangents.empty();
	mesh.posedPositions.resize(mesh.bindPositions.size());
	if (haveNormals)
		mesh.posedNormals.resize(mesh.bindPositions.size());
	if (haveTangents)
		mesh.posedTangentAngles.resize(mesh.bindPositions.size());
	// Code Modification - SVOGI Hair Reflections: Preserve the skinned tangent-space normal used by the wind shader.
	if (!mesh.hairWindBySubset.empty())
		mesh.posedWindNormals.resize(mesh.bindPositions.size());

	for (size_t vertex = 0; vertex < mesh.bindPositions.size(); ++vertex)
	{
		const Vec3 bindPosition = mesh.bindPositions[vertex] + meshOffset;
		const Vec3 bindNormal = haveNormals ? mesh.bindNormals[vertex] : Vec3(ZERO);
		const Vec3 bindTangent = haveTangents ? Vec3(mesh.bindTangents[vertex].x, mesh.bindTangents[vertex].y, mesh.bindTangents[vertex].z) : Vec3(ZERO);
		const SSkinVertex& skin = mesh.skinVertices[vertex];
		Vec3 position(ZERO), normal(ZERO), tangent(ZERO);
		DualQuat blend;
		const Quat* pHemisphere = nullptr;
		float weightSum = 0.0f;

		for (int influence = 0; influence < 4; ++influence)
		{
			const float weight = float(skin.weights[influence]);
			if (weight == 0.0f)
				continue;
			const uint16 joint = skin.joints[influence];
			if (joint >= skinPalette.size())
				return false;
			const DualQuat& transform = skinPalette[joint];
			weightSum += weight;

			if (linearSkinning)
			{
				position += (transform * bindPosition) * weight;
				normal += (transform.nq * bindNormal) * weight;
				if (haveTangents)
					tangent += (transform.nq * bindTangent) * weight;
			}
			else if (!pHemisphere)
			{
				pHemisphere = &transform.nq;
				blend = transform * weight;
			}
			else
			{
				// Opposite signs represent the same rotation but cancel when blended.
				blend = blend + transform * ((*pHemisphere | transform.nq) < 0.0f ? -weight : weight);
			}
		}

		if (weightSum == 0.0f)
		{
			position = bindPosition;
			normal = bindNormal;
			tangent = bindTangent;
		}
		else if (linearSkinning)
		{
			position /= weightSum;
		}
		else
		{
			const float length = blend.nq.GetLength();
			if (length < 1e-8f)
				return false;
			blend = blend * (1.0f / length);
			position = blend * bindPosition;
			normal = blend.nq * bindNormal;
			if (haveTangents)
				tangent = blend.nq * bindTangent;
		}

		if (!position.IsValid())
			return false;
		mesh.posedPositions[vertex] = position;
		if (haveNormals)
			mesh.posedNormals[vertex] = SvoBvh::PackUnitVectorOct(normal.x, normal.y, normal.z);
		if (haveTangents)
			// Code Modification - BVH Cloth Hit Tangents: Use the same encoding as the simulation path.
			mesh.posedTangentAngles[vertex] = PackHitTangent(mesh.posedNormals[vertex], tangent, mesh.bindTangents[vertex].w < 0.0f);
		if (!mesh.posedWindNormals.empty())
			mesh.posedWindNormals[vertex] = normal.GetNormalizedSafe(Vec3(ZERO));
	}

	return RefitPosedBlas(mesh, windTime);
}

bool CSvoBvhScene::RefitPosedBlas(SSkinnedBlas& mesh, float windTime)
{
	const bool haveNormals = !mesh.posedNormals.empty();
	SBlas& blas = *mesh.pBlas;
	const I3DEngine::SSvoBvhMeshData& previous = *blas.pData;
	// Code Modification - BVH Pose Snapshot: Copy immutable UV and subset fields directly into the next snapshot.
	// Write the changed fields by byte offset so the packed storage need not contain live C++ objects.
	_smart_ptr<I3DEngine::SSvoBvhMeshData> pData = new I3DEngine::SSvoBvhMeshData;
	pData->triangles = previous.triangles;
	pData->attributes = previous.attributes;
	uint8* const pTriangles = pData->triangles.data.data();
	uint8* const pAttributes = pData->attributes.data.data();
	// End of Code Modification - BVH Pose Snapshot
	std::vector<SvoBvh::SWideNodeGpu> nodes(previous.nodes.Count());
	memcpy(nodes.data(), previous.nodes.data.data(), previous.nodes.data.size());

	mesh.primitiveBounds.resize(blas.numTriangles);
	for (uint32 slot = 0; slot < blas.numTriangles; ++slot)
	{
		const size_t first = size_t(slot) * 3;
		// Code Modification - BVH Pose Snapshot: The previous tangent word is always overwritten.
		uint32 tangentWord = 0;
		// Code Modification - BVH Skinned Hit Tangents: The third corner's spare word holds three angles and the UV handedness.
		if (!mesh.posedTangentAngles.empty())
		{
			const uint32 a = mesh.cornerVertexIds[first];
			const uint32 b = mesh.cornerVertexIds[first + 1];
			const uint32 c = mesh.cornerVertexIds[first + 2];
			// Code Modification - BVH Cloth Hit Tangents: Match the posed handedness without changing the GPU record.
			const uint32 tangentA = mesh.posedTangentAngles[a];
			const uint32 tangentB = mesh.posedTangentAngles[b];
			const uint32 tangentC = mesh.posedTangentAngles[c];
			const uint32 mirrored = tangentA & 512u;
			tangentWord = mirrored == (tangentB & 512u) && mirrored == (tangentC & 512u)
			                       ? (0x10000000u | (mirrored << 18) | (tangentA & 511u)
			                          | ((tangentB & 511u) << 9) | ((tangentC & 511u) << 18))
			                       : 0u;
			// End of Code Modification - BVH Cloth Hit Tangents
		}
		// End of Code Modification - BVH Skinned Hit Tangents
		memcpy(pTriangles + (first + 2) * sizeof(SSvoBvhVertexGpu) + offsetof(SSvoBvhVertexGpu, w),
		       &tangentWord, sizeof(tangentWord));

		const SSkinnedBlas::SWind* pWind = nullptr;
		if (!mesh.hairWindBySubset.empty())
		{
			uint32 subset;
			memcpy(&subset, pTriangles + first * sizeof(SSvoBvhVertexGpu) + offsetof(SSvoBvhVertexGpu, w), sizeof(subset));
			pWind = &mesh.hairWindBySubset[subset];
		}
		// End of Code Modification - BVH Pose Snapshot
		SvoBvh::SBox& bounds = mesh.primitiveBounds[slot];
		bounds.Reset();
		uint32 faceNormal = 0;
		if (!haveNormals)
		{
			const Vec3& p0 = mesh.posedPositions[mesh.cornerVertexIds[first]];
			const Vec3& p1 = mesh.posedPositions[mesh.cornerVertexIds[first + 1]];
			const Vec3& p2 = mesh.posedPositions[mesh.cornerVertexIds[first + 2]];
			const Vec3 n = (p1 - p0).Cross(p2 - p0);
			faceNormal = SvoBvh::PackUnitVectorOct(n.x, n.y, n.z);
		}
		for (size_t corner = first; corner < first + 3; ++corner)
		{
			const uint32 vertex = mesh.cornerVertexIds[corner];
			Vec3 p = mesh.posedPositions[vertex];
			// Code Modification - SVOGI Hair Reflections: Match pos_wind_General after skinning in ModificatorVT.cfi.
			if (pWind)
			{
				const auto& wind = *pWind;
				if (wind.frequency != 0.0f && (wind.wave0 != 0.0f || wind.wave2 != 0.0f))
				{
					const float time = windTime + (p.x + p.y + p.z) * wind.phase;
					const float phases[] = { 0.8799f, 1.075f, 1.295f, 1.599f };
					const float amplitudes[] = { wind.wave0 * 0.573f, wind.wave0, (wind.wave0 + wind.wave2) * 0.5f, wind.wave2 };
					float displacement = 0.0f;
					for (int wave = 0; wave < 4; ++wave)
					{
						const float phase = time * phases[wave];
						const float x = ((phase - floorf(phase)) * 2.0f - 1.0f) * wind.frequency + 0.5f;
						displacement += fabsf((x - floorf(x)) * 2.0f - 1.0f) * amplitudes[wave];
					}
					p += mesh.posedWindNormals[vertex] * (displacement * (0.01f / 255.0f) * mesh.hairVertexAlpha[vertex]);
				}
			}
			// End of Code Modification - SVOGI Hair Reflections
			if (!p.IsValid())
				return false;
			// Code Modification - BVH Pose Snapshot: Preserve the packed UV and untouched corner metadata.
			const float position[] = { p.x, p.y, p.z };
			memcpy(pTriangles + corner * sizeof(SSvoBvhVertexGpu) + offsetof(SSvoBvhVertexGpu, x),
			       position, sizeof(position));
			const uint32 normal = haveNormals ? mesh.posedNormals[vertex] : faceNormal;
			memcpy(pAttributes + corner * sizeof(SSvoBvhAttributeGpu) + offsetof(SSvoBvhAttributeGpu, normal),
			       &normal, sizeof(normal));
			// End of Code Modification - BVH Pose Snapshot
			const float mins[] = { p.x - 1e-4f, p.y - 1e-4f, p.z - 1e-4f };
			const float maxs[] = { p.x + 1e-4f, p.y + 1e-4f, p.z + 1e-4f };
			bounds.Add(mins, maxs);
		}
	}

	SvoBvh::SBox bounds;
	if (!SvoBvh::RefitWide(nodes, mesh.primitiveBounds, mesh.nodeBounds, bounds))
		return false;

	AssignBuffer(pData->nodes, nodes);
	pData->bDeformable = true;
	blas.localBox = AABB(Vec3(bounds.vMin[0], bounds.vMin[1], bounds.vMin[2]),
	                    Vec3(bounds.vMax[0], bounds.vMax[1], bounds.vMax[2]));
	blas.pData = pData;
	return true;
}
// End of Code Modification - SVOGI Deformable Reflections

void CSvoBvhScene::UpdatePackedGeometry()
{
	// The distinct hierarchies this frame wants, in gather order.
	std::vector<TBlasPtr> wanted;
	uint32 numNew = 0;
	{
		// Code Modification - BVH Geometry Packing: Deduplicate without sorting or retaining temporary references.
		std::unordered_set<const SBlas*> seen;
		seen.reserve(m_gathered.size());
		for (const SGatheredInstance& instance : m_gathered)
		{
			// Code Modification - BVH Auto Merge: Give the shared hierarchy a slot before per-plant variants.
			for (const TBlasPtr* pBlas : { &instance.pFallbackBlas, &instance.pBlas })
			{
				const TBlasPtr& blas = *pBlas;
				if (!blas || !seen.insert(blas.get()).second)
					continue;
				wanted.push_back(blas);
				if (m_packedIndex.find(blas.get()) == m_packedIndex.end())
					++numNew;
			}
		}
		// End of Code Modification - BVH Geometry Packing
	}

	// The packed set is sticky: a mesh that left the radius keeps its place, so walking back costs nothing and a mesh on
	// the boundary cannot cause an upload every frame. Past the triangle budget the set shrinks to what is in range.
	const uint32 triangleBudget = uint32(max(GetCVars()->e_svoTI_BVH_MaxTriangles, 0));
	const uint32 packedTriangles = m_pGeometry ? m_pGeometry->numTriangles : 0;
	const bool bCompact = triangleBudget > 0 && packedTriangles > triangleBudget && !wanted.empty() && wanted.size() - numNew < m_packed.size();

	// Code Modification - SVOGI Deformable Reflections: Publish active skin, cloth and vegetation poses at their existing offsets.
	std::vector<std::pair<uint32, const SBlas*>> changedPoses;
	for (const auto& blas : wanted)
	{
		if (!blas->pData->bDeformable)
			continue;
		const auto it = m_packedIndex.find(blas.get());
		if (it != m_packedIndex.end() && m_pGeometry->meshes[it->second].pData != blas->pData)
			changedPoses.emplace_back(it->second, blas.get());
	}
	// End of Code Modification - SVOGI Deformable Reflections
	bool bPublish = bCompact || !changedPoses.empty() || (!m_pGeometry && !wanted.empty());
	if (!bPublish && numNew > 0)
		bPublish = numNew >= kAppendBurst || (m_frameId - m_lastAppendFrame) >= kAppendIntervalFrames;

	if (!bPublish)
		return;

	_smart_ptr<I3DEngine::SSvoBvhGeometry> pGeometry = new I3DEngine::SSvoBvhGeometry;

	// Code Modification - BVH Geometry Packing: Only snapshots cross to the render thread. Keep the main-thread
	// owners in place during pose-only updates, and append owners in the same order as their published ranges.
	if (bCompact || !m_pGeometry)
	{
		// New layout: every mesh gets a new place, and the renderer uploads the whole set again (spread over frames).
		m_packed.clear();
		m_layoutGeneration = ++s_layoutGenerationCounter;
		pGeometry->layoutGeneration = m_layoutGeneration;
		m_packedIndex.clear();
	}
	else
	{
		// Same layout, longer: the meshes already published keep their offsets, which is what lets the renderer upload
		// only the new ones and lets instances published earlier stay valid.
		pGeometry->meshes = m_pGeometry->meshes;
		// Code Modification - SVOGI Deformable Reflections: Snapshot references keep older poses alive until render completes.
		for (const auto& pose : changedPoses)
			pGeometry->meshes[pose.first].pData = pose.second->pData;
		// End of Code Modification - SVOGI Deformable Reflections
		pGeometry->numNodes = m_pGeometry->numNodes;
		pGeometry->numTriangles = m_pGeometry->numTriangles;
		pGeometry->layoutGeneration = m_layoutGeneration;
	}

	for (const TBlasPtr& pBlas : wanted)
	{
		if (m_packedIndex.find(pBlas.get()) != m_packedIndex.end())
			continue;

		// Budget reached: the rest keeps its voxel reflection until a compaction makes room.
		if (triangleBudget > 0 && !pGeometry->meshes.empty() && pGeometry->numTriangles + pBlas->numTriangles > triangleBudget + triangleBudget / 4)
			continue;

		I3DEngine::SSvoBvhMeshRange range;
		range.pData = pBlas->pData;
		range.nodeOffset = pGeometry->numNodes;
		range.triOffset = pGeometry->numTriangles;
		range.numNodes = pBlas->pData->nodes.Count();
		range.numTriangles = pBlas->numTriangles;

		m_packedIndex[pBlas.get()] = uint32(pGeometry->meshes.size());
		pGeometry->meshes.push_back(range);
		pGeometry->numNodes += range.numNodes;
		pGeometry->numTriangles += range.numTriangles;

		m_packed.push_back(pBlas);
	}
	// End of Code Modification - BVH Geometry Packing

	m_geometryGeneration = ++s_geometryGenerationCounter;
	pGeometry->generation = m_geometryGeneration;

	m_lastAppendFrame = m_frameId;
	m_pGeometry = pGeometry;
	// The instances are published again against the new generation.
	m_instanceHash = 0;

	// Code Modification - SVOGI Deformable Reflections: Leave per-frame refits out of layout diagnostics.
	if (GetCVars()->e_svoTI_BVH_Debug && (numNew > 0 || bCompact))
		PrintMessage("SVO triangle reflections: %d meshes, %u triangles, %u nodes, layout %u", int(m_packed.size()), pGeometry->numTriangles, pGeometry->numNodes, pGeometry->layoutGeneration);
	// End of Code Modification - SVOGI Deformable Reflections
}

uint32 CSvoBvhScene::AddMaterialTable(IMaterial* pMaterial, uint32 numSubsets, std::vector<SSvoBvhMaterialGpu>& materials, std::vector<int>& textureIds, std::vector<Vec3>& fallbackTints, std::vector<I3DEngine::SSvoBvhHitMaterialMaps>& hitMaps, bool& bOutAlphaTest)
{
	const uint32 offset = uint32(materials.size());
	bOutAlphaTest = false;

	// Code Modification - SVOGI Triangle Reflections Terrain: Terrain tiles have no material. Slice code -2 tells the
	// shader to take the colour from the terrain colour texture at the hit position.
	// One record per surface type, in surface type order, so the subset a terrain triangle carries is its surface type.
	if (!pMaterial)
	{
		CTerrain* pTerrain = GetTerrain();
		SSurfaceType* pSurfaceTypes = pTerrain ? pTerrain->GetSurfaceTypes() : nullptr;
		const uint32 numSurfaceTypes = pTerrain ? uint32(pTerrain->GetSurfaceTypeCount()) : 0;

		for (uint32 subset = 0; subset < numSubsets; ++subset)
		{
			// The layer material of the surface type, top-down projection, as an ordinary one-subset material: its
			// diffuse texture then goes through the same atlas as any mesh texture.
			IMaterial* pLayer = (subset < numSurfaceTypes && pSurfaceTypes) ? pSurfaceTypes[subset].GetMaterialOfProjection('Z') : nullptr;
			if (!pLayer && subset < numSurfaceTypes && pSurfaceTypes && pSurfaceTypes[subset].pLayerMat)
				pLayer = pSurfaceTypes[subset].pLayerMat;
			if (pLayer)
			{
				bool bLayerAlphaTest = false;
				AddMaterialTable(pLayer, 1, materials, textureIds, fallbackTints, hitMaps, bLayerAlphaTest);
				// Terrain.cfx shows the layer texture as it is when the layer material sets "Use Original Diffuse Map"
				// (%USE_ORIGINAL_DIFFUSE_MAP, mask 0x200000 in Terrain.ext). Without it the texture only adds detail to the
				// level base colour; a negative alpha reference marks that blend. Never alpha tested.
				const uint64 kUseOriginalDiffuseMap = 0x200000;
				IShader* pLayerShader = pLayer->GetShaderItem(0).m_pShader;
				const bool bOriginalDiffuse = pLayerShader && (pLayerShader->GetGenerationMask() & kUseOriginalDiffuseMap) != 0;
				materials.back().diffuseAndAlphaRef[3] = bOriginalDiffuse ? 0.0f : -2.0f;
				// Code Modification - SVOGI Terrain Reflection Color: The macro-blended layer uses these channels for its terrain parameters.
				auto& layer = materials.back();
				auto* pResources = pLayer->GetShaderItem(0).m_pShaderResources;
				if (const auto* pDiffuse = pResources ? pResources->GetTexture(EFTT_DIFFUSE) : nullptr)
				{
					layer.diffuseUvScaleOffset[0] = pDiffuse->GetTiling(0);
					layer.diffuseUvScaleOffset[1] = pDiffuse->GetTiling(1);
					layer.diffuseUvScaleOffset[2] = pDiffuse->GetOffset(0);
					layer.diffuseUvScaleOffset[3] = pDiffuse->GetOffset(1);
				}
				if (!bOriginalDiffuse)
				{
					layer.emissiveAndSlice[0] = pResources ? ReadShaderFloat(*pResources, "DetailTextureStrength", 1.0f) : 1.0f;
					layer.emissiveAndSlice[1] = pResources ? ReadShaderFloat(*pResources, "DetailTextureStrengthFade", 1.0f) : 1.0f;
					layer.emissiveAndSlice[2] = pResources ? ReadShaderFloat(*pResources, "DetailTextureHighPassRange", 15.0f) : 15.0f;
				}
				// End of Code Modification - SVOGI Terrain Reflection Color
				continue;
			}

			// No layer (and the "no layer material" subset): the terrain colour pool, read in the shader by position.
			SSvoBvhMaterialGpu record;
			record.diffuseAndAlphaRef[0] = record.diffuseAndAlphaRef[1] = record.diffuseAndAlphaRef[2] = 1.0f;
			record.diffuseAndAlphaRef[3] = 0.0f;
			record.emissiveAndSlice[0] = record.emissiveAndSlice[1] = record.emissiveAndSlice[2] = 0.0f;
			record.emissiveAndSlice[3] = -2.0f;
			// Code Modification - BVH Terrain Hit Lighting: Match the base layer in TerrainGBufferPS.
			record.specularAndSmoothness[0] = record.specularAndSmoothness[1] = record.specularAndSmoothness[2] = 0.001f;
			record.specularAndSmoothness[3] = 0.1f;
			materials.push_back(record);
			textureIds.push_back(0);
			// Code Modification - BVH Hit Materials: A terrain fallback has no separate material maps.
			if (GetCVars()->e_svoTI_BVH_HitMaterialMaps)
				hitMaps.emplace_back();
			fallbackTints.push_back(Vec3(1.0f, 1.0f, 1.0f));
		}
		return offset;
	}
	// End of Code Modification - SVOGI Triangle Reflections Terrain

	for (uint32 subset = 0; subset < numSubsets; ++subset)
	{
		SSvoBvhMaterialGpu record;
		record.diffuseAndAlphaRef[0] = record.diffuseAndAlphaRef[1] = record.diffuseAndAlphaRef[2] = 0.5f;
		record.diffuseAndAlphaRef[3] = 0.0f;
		record.emissiveAndSlice[0] = record.emissiveAndSlice[1] = record.emissiveAndSlice[2] = 0.0f;
		// The renderer writes the slice once the diffuse texture sits in its material atlas.
		record.emissiveAndSlice[3] = -1.0f;
		// A plain dielectric without gloss: what a subset without shader resources keeps.
		record.specularAndSmoothness[0] = record.specularAndSmoothness[1] = record.specularAndSmoothness[2] = 0.04f;
		record.specularAndSmoothness[3] = 0.0f;
		int textureId = 0;
		Vec3 fallbackTint(1.0f, 1.0f, 1.0f);

		const SShaderItem& shaderItem = pMaterial->GetShaderItem(int(subset));
		IShader* pShader = shaderItem.m_pShader;
		IRenderShaderResources* pResources = shaderItem.m_pShaderResources;

		// Code Modification - SVOGI Hair Reflections: Hair depth uses the diffuse alpha with material-specific clipping.
		const bool isHair = pShader && (pShader->GetFlags2() & EF2_HAIR) != 0;
		const bool isThinHair = isHair && HasShaderGenerationBit(*pShader, "%THIN_HAIR");
		float hairAlphaRef = 0.0f;
		float hairAlphaMultiplier = 1.0f;
		if (isHair && pResources)
		{
			const float threshold = isThinHair
			                        ? ReadShaderFloat(*pResources, "ThinHairThreshold", 0.05f) : pResources->GetAlphaRef();
			hairAlphaMultiplier = ReadShaderFloat(*pResources, "AlphaBlendMultiplier", 1.0f);
			hairAlphaRef = hairAlphaMultiplier <= 0.0f ? 2.0f : max(threshold, 0.0f) / hairAlphaMultiplier;
		}
		// End of Code Modification - SVOGI Hair Reflections

		// Subsets the rasteriser does not draw as solid surfaces must not stop a ray either: an alpha reference above
		// one makes the hit test reject them (see SvoBvhAlphaTestPasses).
		const bool bHidden = !pShader || !pResources
		                     || (pShader->GetFlags() & (EF_NODRAW | EF_DECAL))
		                     || (!isHair && pResources->IsTransparent() && !pResources->IsAlphaTested());
		if (bHidden)
		{
			record.diffuseAndAlphaRef[3] = 2.0f;
			bOutAlphaTest = true;
		}
		else
		{
			const ColorF& diffuse = pResources->GetColorValue(EFTT_DIFFUSE);
			record.diffuseAndAlphaRef[0] = diffuse.r;
			record.diffuseAndAlphaRef[1] = diffuse.g;
			record.diffuseAndAlphaRef[2] = diffuse.b;

			// Specular colour and smoothness let a reflected surface show a reflection of its own. Without them a
			// mirror or a metal, whose diffuse colour is nearly black, is a black shape inside every reflection.
			const ColorF& specular = pResources->GetColorValue(EFTT_SPECULAR);
			record.specularAndSmoothness[0] = specular.r;
			record.specularAndSmoothness[1] = specular.g;
			record.specularAndSmoothness[2] = specular.b;
			record.specularAndSmoothness[3] = clamp_tpl(pResources->GetStrengthValue(EFTT_SMOOTHNESS), 0.0f, 1.0f);

			// Code Modification - SVOGI Hair Reflections: Divide by the multiplier so both traversal backends can use the same alpha test.
			if (isHair)
			{
				// A negative smoothness carries the hair model without changing the DXR material buffer layout.
				const uint32 gloss = uint32(clamp_tpl(record.specularAndSmoothness[3], 0.5f, 0.9f) * 255.0f + 0.5f);
				const uint32 alpha = uint32(clamp_tpl(hairAlphaMultiplier, 0.0f, 4095.0f / 256.0f) * 256.0f + 0.5f);
				// Code Modification - BVH Hair Coverage: The cutoff has been resolved above; both variants blend.
				const uint32 hairParams = gloss | (alpha << 8);
				record.specularAndSmoothness[3] = -float(hairParams + 1u);
				record.diffuseAndAlphaRef[3] = hairAlphaRef;
				bOutAlphaTest |= hairAlphaRef > 0.0f;
			}
			else if (pResources->IsAlphaTested())
			{
				record.diffuseAndAlphaRef[3] = clamp_tpl(pResources->GetAlphaRef(), 0.01f, 1.0f);
				bOutAlphaTest = true;
			}
			// End of Code Modification - SVOGI Hair Reflections

			if (pResources->IsEmissive())
			{
				const ColorF& emittance = pResources->GetColorValue(EFTT_EMITTANCE);
				const float strength = pResources->GetStrengthValue(EFTT_EMITTANCE);
				record.emissiveAndSlice[0] = emittance.r * strength;
				record.emissiveAndSlice[1] = emittance.g * strength;
				record.emissiveAndSlice[2] = emittance.b * strength;
			}

			if (SEfResTexture* pResTexture = pResources->GetTexture(EFTT_DIFFUSE))
			{
				// Code Modification - BVH Hair Texture Coordinates: HairVS emits the diffuse slot's UVs for every hair texture.
				if (isHair)
				{
					record.diffuseUvScaleOffset[0] = pResTexture->GetTiling(0);
					record.diffuseUvScaleOffset[1] = pResTexture->GetTiling(1);
					record.diffuseUvScaleOffset[2] = pResTexture->GetOffset(0);
					record.diffuseUvScaleOffset[3] = pResTexture->GetOffset(1);
				}
				// End of Code Modification - BVH Hair Texture Coordinates
				if (ITexture* pTexture = pResTexture->m_Sampler.m_pITex)
				{
					textureId = pTexture->GetTextureID();

					// A texture the renderer cannot place in its material atlas (wrong format, not square, atlas full)
					// still tints the hit with its average colour instead of leaving the bare material colour.
					uint16 width = 0, height = 0;
					if (const ColorB* pTexels = pTexture->GetLowResSystemCopy(width, height, nullptr, 16))
					{
						Vec3 sum(0.0f, 0.0f, 0.0f);
						const int numTexels = int(width) * int(height);
						for (int i = 0; i < numTexels; ++i)
							sum += Vec3(pTexels[i].r, pTexels[i].g, pTexels[i].b);
						if (numTexels > 0)
						{
							sum *= 1.0f / (255.0f * float(numTexels));
							// Code Modification - SVOGI Reflection Diffuse: The renderer's CPU copy and the hit atlas both supply linear albedo.
							fallbackTint = GetCVars()->e_svoTI_KeepLowResDiffuse
							               ? sum
							               : Vec3(powf(sum.x, 2.2f), powf(sum.y, 2.2f), powf(sum.z, 2.2f));
							// End of Code Modification - SVOGI Reflection Diffuse
						}
					}
				}
			}
		}

		materials.push_back(record);
		textureIds.push_back(textureId);
		// Code Modification - BVH Hit Materials: Mirror the texture channels used by the Illum raster shader.
		if (GetCVars()->e_svoTI_BVH_HitMaterialMaps)
		{
			const auto textureIdForSlot = [&](EEfResTextures slot)
			{
				const SEfResTexture* resource = !bHidden ? pResources->GetTexture(slot) : nullptr;
				const ITexture* texture = resource && !resource->m_Name.empty() ? resource->m_Sampler.m_pITex : nullptr;
				return texture ? texture->GetTextureID() : 0;
			};
			// Code Modification - BVH Hit Material Detail: Carry the raster detail layer and its per-material scales.
			auto& maps = hitMaps.emplace_back();
			maps.maps = Vec4i(textureIdForSlot(EFTT_NORMALS), textureIdForSlot(EFTT_SPECULAR),
				textureIdForSlot(EFTT_SMOOTHNESS), textureIdForSlot(EFTT_EMITTANCE));
			if (maps.maps.w > 0)
				maps.detailAndEmission.w = ReadShaderFloat(*pResources, "EmittanceMapGamma", 1.0f);
			if (!bHidden && HasShaderGenerationBit(*pShader, "%DETAIL_MAPPING"))
			{
				maps.detailMap = textureIdForSlot(EFTT_DETAIL_OVERLAY);
				if (maps.detailMap > 0)
				{
					const auto* pDetail = pResources->GetTexture(EFTT_DETAIL_OVERLAY);
					maps.detailTiling = Vec2(pDetail->GetTiling(0), pDetail->GetTiling(1));
					maps.detailAndEmission.x = ReadShaderFloat(*pResources, "DetailBumpScale", 0.5f);
					maps.detailAndEmission.y = ReadShaderFloat(*pResources, "DetailDiffuseScale", 0.5f);
					maps.detailAndEmission.z = ReadShaderFloat(*pResources, "DetailGlossScale", 0.5f);
					maps.modulateDetailByAlpha = HasShaderGenerationBit(*pShader, "%ALPHAMASK_DETAILMAP");
				}
			}
			// End of Code Modification - BVH Hit Material Detail
		}
		// End of Code Modification - BVH Hit Materials
		fallbackTints.push_back(fallbackTint);
	}

	return offset;
}

void CSvoBvhScene::UpdateInstances()
{
	if (!m_pGeometry)
	{
		m_pInstances = nullptr;
		return;
	}

	std::vector<SSvoBvhInstanceGpu> instances;
	std::vector<SvoBvh::SBuildPrimitive> boxes;
	std::vector<SSvoBvhMaterialGpu> materials;
	std::vector<int> textureIds;
	// Code Modification - BVH Hit Materials: Map indices follow the material record order.
	std::vector<I3DEngine::SSvoBvhHitMaterialMaps> hitMaps;
	std::vector<Vec3> fallbackTints;
	std::map<std::pair<IMaterial*, uint32>, std::pair<uint32, bool>> materialTables;

	instances.reserve(m_gathered.size());
	boxes.reserve(m_gathered.size());

	for (const SGatheredInstance& gathered : m_gathered)
	{
		const SBlas* blas = gathered.pBlas.get();
		// A mesh waiting for the next repack has no place in the buffers yet; the voxel reflection covers it.
		auto itPacked = m_packedIndex.find(blas);
		// Code Modification - BVH Auto Merge: Keep the plant visible while the new pose is waiting for a slot.
		if (itPacked == m_packedIndex.end() && gathered.pFallbackBlas)
		{
			blas = gathered.pFallbackBlas.get();
			itPacked = m_packedIndex.find(blas);
		}
		// End of Code Modification - BVH Auto Merge
		if (itPacked == m_packedIndex.end())
			continue;

		const I3DEngine::SSvoBvhMeshRange& range = m_pGeometry->meshes[itPacked->second];

		const std::pair<IMaterial*, uint32> tableKey(gathered.pMaterial, blas->numSubsets);
		auto itTable = materialTables.find(tableKey);
		if (itTable == materialTables.end())
		{
			bool bAlphaTest = false;
			const uint32 offset = AddMaterialTable(gathered.pMaterial, blas->numSubsets, materials, textureIds, fallbackTints, hitMaps, bAlphaTest);
			itTable = materialTables.insert(std::make_pair(tableKey, std::make_pair(offset, bAlphaTest))).first;
		}

		SSvoBvhInstanceGpu instance;
		memset(&instance, 0, sizeof(instance));
		SetRows(instance.objectToWorld, gathered.objectToWorld);
		SetRows(instance.worldToObject, gathered.objectToWorld.GetInverted());
		instance.nodeOffset = range.nodeOffset;
		instance.triOffset = range.triOffset;
		instance.instanceId = gathered.instanceId;
		instance.flags = itTable->second.second ? uint32(eSvoBvhInstance_AlphaTest) : 0u;
		instance.materialOffset = itTable->second.first;
		instance.meshIndex = itPacked->second;
		// Code Modification - BVH Traversal Bounds: Limit GPU references to this mesh's packed range.
		instance.numNodes = range.numNodes;
		instance.numTriangles = range.numTriangles;
		// End of Code Modification - BVH Traversal Bounds
		instances.push_back(instance);

		const AABB worldBox = AABB::CreateTransformedAABB(gathered.objectToWorld, blas->localBox);
		SvoBvh::SBuildPrimitive prim;
		for (int a = 0; a < 3; ++a)
		{
			prim.vMin[a] = worldBox.min[a] - 0.01f;
			prim.vMax[a] = worldBox.max[a] + 0.01f;
			prim.vCenter[a] = 0.5f * (worldBox.min[a] + worldBox.max[a]);
		}
		boxes.push_back(prim);
	}

	// Nothing moved and no material changed: the snapshot the renderer already has stays valid.
	uint64 hash = 1469598103934665603ull;
	hash = HashBytes(hash, &m_geometryGeneration, sizeof(m_geometryGeneration));
	const uint32 probePending = m_probeCoverage.w > 0 ? uint32(m_buildsInFlight.size()) : 0;
	hash = HashBytes(hash, &m_probeCoverage, sizeof(m_probeCoverage));
	hash = HashBytes(hash, &probePending, sizeof(probePending));
	// Code Modification - SVOGI Triangle Reflections Terrain: The base colour mapping moves when the terrain texture
	// is regenerated or streamed, and that has to reach the renderer even when no instance changed.
	m_terrainBaseTexGen = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
	if (CTerrain* pTerrain = GetTerrain())
	{
		CTerrainNode* pRoot = pTerrain->GetParentNode();
		if (pRoot && pRoot->m_nNodeTexSet.nSlot0 != 0xffff)
		{
			float offsetX = 0.0f, offsetY = 0.0f, scale = 0.0f;
			pRoot->CalculateTexGen(pRoot, offsetX, offsetY, scale);
			m_terrainBaseTexGen = Vec4(offsetX, offsetY, scale, max(Get3DEngine()->GetTerrainTextureMultiplier(), 0.0f));
		}
	}
	hash = HashBytes(hash, &m_terrainBaseTexGen, sizeof(m_terrainBaseTexGen));
	// End of Code Modification - SVOGI Triangle Reflections Terrain
	if (!instances.empty())
	{
		hash = HashBytes(hash, instances.data(), instances.size() * sizeof(SSvoBvhInstanceGpu));
		// Code Modification - BVH TLAS Refit: A pose can change bounds without touching the instance attributes.
		hash = HashBytes(hash, boxes.data(), boxes.size() * sizeof(SvoBvh::SBuildPrimitive));
	}
	if (!materials.empty())
		hash = HashBytes(hash, materials.data(), materials.size() * sizeof(SSvoBvhMaterialGpu));
	if (!textureIds.empty())
		hash = HashBytes(hash, textureIds.data(), textureIds.size() * sizeof(int));
	// Code Modification - BVH Hit Materials: Publish a fresh snapshot when the set of maps changes.
	if (!hitMaps.empty())
		hash = HashBytes(hash, hitMaps.data(), hitMaps.size() * sizeof(hitMaps[0]));
	if (hash == m_instanceHash && m_pInstances)
		return;
	m_instanceHash = hash;

	_smart_ptr<I3DEngine::SSvoBvhInstances> pInstances = new I3DEngine::SSvoBvhInstances;
	pInstances->geometryGeneration = m_pGeometry->generation;
	pInstances->probeCoverage = m_probeCoverage;
	pInstances->probePendingBuilds = probePending;
	m_instanceGeneration = ++s_instanceGenerationCounter;
	pInstances->generation = m_instanceGeneration;

	if (!instances.empty())
	{
		// Code Modification - BVH TLAS Refit: Reuse the leaf topology on pose-only updates.
		const bool sameInstances = m_tlasInstanceIds.size() == instances.size() &&
			std::equal(instances.begin(), instances.end(), m_tlasInstanceIds.begin(),
				[](const SSvoBvhInstanceGpu& instance, uint32 id) { return instance.instanceId == id; });
		bool treeReady = false;
		if (sameInstances && m_frameId - m_lastTlasBuild < kTlasRebuildIntervalFrames)
		{
			m_tlasPrimitiveBounds.resize(boxes.size());
			for (size_t slot = 0; slot < m_tlasOrder.size(); ++slot)
			{
				const auto& box = boxes[m_tlasOrder[slot]];
				auto& bounds = m_tlasPrimitiveBounds[slot];
				bounds.Reset();
				bounds.Add(box.vMin, box.vMax);
			}
			SvoBvh::SBox root;
			treeReady = SvoBvh::RefitWide(m_tlasNodes, m_tlasPrimitiveBounds, m_tlasNodeBounds, root);
		}
		if (!treeReady)
		{
			std::vector<SvoBvh::SNodeGpu> tree;
			m_tlasOrder.clear();
			m_tlasInstanceIds.clear();
			treeReady = SvoBvh::Build(boxes, 2, SvoBvh::kMaxTlasDepth, tree, m_tlasOrder) && SvoBvh::ConvertToWide(tree, m_tlasNodes);
			if (treeReady)
			{
				m_tlasInstanceIds.reserve(instances.size());
				for (const auto& instance : instances)
					m_tlasInstanceIds.push_back(instance.instanceId);
				m_lastTlasBuild = m_frameId;
			}
		}
		if (treeReady)
		{
			std::vector<SSvoBvhInstanceGpu> ordered(instances.size());
			for (size_t slot = 0; slot < m_tlasOrder.size(); ++slot)
				ordered[slot] = instances[m_tlasOrder[slot]];

			AssignBuffer(pInstances->tlasNodes, m_tlasNodes);
			AssignBuffer(pInstances->instances, ordered);
		}
		// End of Code Modification - BVH TLAS Refit
	}

	AssignBuffer(pInstances->materials, materials);
	pInstances->materialTextureIds.swap(textureIds);
	pInstances->hitMaterialMaps.swap(hitMaps);
	pInstances->materialFallbackTints.swap(fallbackTints);
	pInstances->terrainBaseTexGen = m_terrainBaseTexGen;

	m_pInstances = pInstances;
}

#endif
// End of Code Modification - SVOGI Triangle Reflections Scene
