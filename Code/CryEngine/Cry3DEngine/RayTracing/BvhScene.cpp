// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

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

#include "BvhScene.h"
// Code Modification - SVOGI Triangle Reflections Terrain: Surface types and their layer materials.
#include "../terrain.h"
#include "../terrain_sector.h"
// End of Code Modification - SVOGI Triangle Reflections Terrain
#include "BvhPacking.h"
#include "../StatObj.h"
#include "../Brush.h" // Code Modification - BVH Compound Meshes
#include "../Vegetation.h"
#include "../StatObjFoliage.h"
#include "../MergedMeshRenderNode.h"
#include "../MergedMeshGeometry.h"
#include "../VisAreas.h"
#include <CryAnimation/IAttachment.h>
#include <CryRenderer/IRenderMesh.h>
#include <CryRenderer/IShader.h>
// Code Modification - Broken Vegetation Origin
#include <CryEntitySystem/IEntity.h>
#include <CryEntitySystem/IEntityComponent.h>
// Code Modification - RT Player Body: client entity for r_RT_Reflections_PlayerBody 2
#include <CryEntitySystem/IEntitySystem.h>
#include <CryGame/IGameFramework.h>
// End of Code Modification - RT Player Body
// End of Code Modification - Broken Vegetation Origin
// Code Modification - BVH Cloth Diagnostics: Use an opt-in log without changing the reflection shader.
#include <CrySystem/ICmdLine.h>
#include <CryThreading/IJobManager.h>
// Code Modification - BVH Geometry Packing: Mesh lookup does not depend on sort order.
#include <unordered_set>
#include <set> // Code Modification - Probe Emission Diagnostics: Track materials that were already reported.

namespace
{
// Meshes that come into range are appended to the published geometry in batches at most this many frames apart. An
// append only uploads the new meshes, but every append publishes new snapshots, so a moving camera should not cause
// one per mesh.
const uint32 kAppendIntervalFrames = 4;
// Entering a new area admits many meshes at once; then waiting only delays all of them.
const uint32 kAppendBurst = 32;
const uint32 kNewPosesPerFrame = 4; // Code Modification - BVH Pose Hold
const uint32 kVegetationSwayFrames = 3; // Code Modification - BVH Vegetation Sway Refresh: the cadence of the former default gather interval
const uint32 kImmediateBuildTrianglesPerFrame = 6000; // Code Modification - BVH Immediate Small Builds
const uint32 kMakeRoomIntervalFrames = 30; // Code Modification - BVH Budget Priority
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

// Code Modification - BVH CPU Cost: The snapshot hash only answers "did anything change", so it can consume a word per
// step. Each step is reversible, so a single changed word still always changes the result.
uint64 HashBytesWide(uint64 hash, const void* pData, size_t size)
{
	const uint8* p = static_cast<const uint8*>(pData);
	for (; size >= sizeof(uint64); size -= sizeof(uint64), p += sizeof(uint64))
	{
		uint64 word;
		memcpy(&word, p, sizeof(word));
		hash = (hash ^ word) * 1099511628211ull;
		hash ^= hash >> 29;
	}
	return HashBytes(hash, p, size);
}
// End of Code Modification - BVH CPU Cost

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

// Code Modification - RT Reflections Vegetation Translucency: Colour parameters, read as the raster shader receives them.
Vec3 ReadShaderColor(IRenderShaderResources& resources, const char* pName, const Vec3& fallback)
{
	for (const SShaderParam& param : resources.GetParameters())
	{
		if (param.m_Type == eType_FCOLOR && !stricmp(param.m_Name, pName))
			return Vec3(param.m_Value.m_Color[0], param.m_Value.m_Color[1], param.m_Value.m_Color[2]);
	}
	return fallback;
}
// End of Code Modification - RT Reflections Vegetation Translucency

// Code Modification - RT Reflections Average Material Maps: Mean of a texture's 16x16 CPU copy, the copy the diffuse tint uses.
// The renderer decodes sRGB textures to linear in that copy; single-channel gloss maps come out in r, g and b alike.
bool AverageMaterialTexture(const SEfResTexture* pResTexture, Vec3& average)
{
	ITexture* pTexture = pResTexture && !pResTexture->m_Name.empty() ? pResTexture->m_Sampler.m_pITex : nullptr;
	// A texture that failed to load keeps its file name, and the renderer caches only successful copies: asking would
	// reload the missing file synchronously on every update of a character record.
	if (pTexture && (pTexture->GetFlags() & FT_FAILED))
		return false;
	uint16 width = 0, height = 0;
	const ColorB* pTexels = pTexture ? pTexture->GetLowResSystemCopy(width, height, nullptr, 16) : nullptr;
	const int numTexels = int(width) * int(height);
	if (!pTexels || numTexels <= 0)
		return false;
	Vec3 sum(0.0f, 0.0f, 0.0f);
	for (int i = 0; i < numTexels; ++i)
		sum += Vec3(pTexels[i].r, pTexels[i].g, pTexels[i].b);
	average = sum * (1.0f / (255.0f * float(numTexels)));
	return true;
}

// Mean of the emittance mask the Illum shader applies per texel (GetEmittanceMask): rgb raised by the map gamma, times
// alpha, which carries the legacy glow channel when the diffuse texture doubles as the emittance map.
bool AverageEmittanceMask(const SEfResTexture* pResTexture, float gamma, Vec3& average)
{
	ITexture* pTexture = pResTexture && !pResTexture->m_Name.empty() ? pResTexture->m_Sampler.m_pITex : nullptr;
	if (pTexture && (pTexture->GetFlags() & FT_FAILED))
		return false;
	uint16 width = 0, height = 0;
	const ColorB* pTexels = pTexture ? pTexture->GetLowResSystemCopy(width, height, nullptr, 16) : nullptr;
	const int numTexels = int(width) * int(height);
	if (!pTexels || numTexels <= 0)
		return false;
	Vec3 sum(0.0f, 0.0f, 0.0f);
	for (int i = 0; i < numTexels; ++i)
	{
		const Vec3 color(pTexels[i].r / 255.0f, pTexels[i].g / 255.0f, pTexels[i].b / 255.0f);
		const float luminance = max(color.x * 0.2126f + color.y * 0.7152f + color.z * 0.0722f, 1e-6f);
		const float range = gamma == 1.0f ? 1.0f : powf(luminance, gamma - 1.0f);
		sum += color * (range * pTexels[i].a / 255.0f);
	}
	average = sum * (1.0f / float(numTexels));
	return true;
}
// End of Code Modification - RT Reflections Average Material Maps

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
	FinishUpdate(); // Code Modification - BVH Deferred Finish: The pose jobs write into meshes torn down below.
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
	// Code Modification - BVH Gather Cache: A reset scene starts with a full gather.
	m_staticHold.clear();
	m_staticMaterials.clear();
	m_staticSegmentValid = false;
	m_staticGatherKey = -1;
	// End of Code Modification - BVH Gather Cache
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

	FinishUpdate(); // Code Modification - BVH Deferred Finish: A finish the frame did not reach runs before the next gather.

	++m_frameId;

	DrainFinishedBuilds();

	// Everything a ray can reach: a pixel up to MaxDistCam away may send a ray MaxDistRay further.
	float radius = max(GetCVars()->e_svoTI_BVH_MaxDistCam, 0.0f) + max(GetCVars()->e_svoTI_BVH_MaxDistRay, 0.0f);
	// Code Modification - RT Sun Shadows Far Range: r_ShadowsSunMode 2 with a longer shadow range keeps the instances out to that
	// range plus one ray length. Reflections and AO still limit their receivers to MaxDistCam, so only the instance count grows.
	{
		static ICVar* s_pSunMode = gEnv->pConsole ? gEnv->pConsole->GetCVar("r_ShadowsSunMode") : nullptr;
		static ICVar* s_pShadowRange = gEnv->pConsole ? gEnv->pConsole->GetCVar("r_RTShadows_MaxDistance") : nullptr;
		const float shadowRange = s_pSunMode && s_pSunMode->GetIVal() == 2 && s_pShadowRange ? s_pShadowRange->GetFVal() : 0.0f;
		if (shadowRange > 0.0f)
			radius = max(radius, shadowRange + max(GetCVars()->e_svoTI_BVH_MaxDistRay, 0.0f));
	}
	// End of Code Modification - RT Sun Shadows Far Range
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
	m_newPosesRemaining = kNewPosesPerFrame; // Code Modification - BVH Pose Hold
	// Code Modification - BVH Immediate Small Builds
	m_immediateTrianglesRemaining = kImmediateBuildTrianglesPerFrame;
	m_bPublishNow = false;
	// End of Code Modification - BVH Immediate Small Builds

	m_probeCoverage = probeGIRequested ? Vec4(vCameraPos, radius) : Vec4(0, 0, 0, 0);
	// Code Modification - BVH CPU Profiling: Attribute the main thread cost of the scene update to its stages.
	{
		CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::GatherInstances");
		GatherInstances(vCameraPos, radius, pPassInfo);
	}
	const size_t instancesEnd = m_gathered.size(); // Code Modification - BVH Gather Cache
	// Code Modification - SVOGI Triangle Reflections Terrain
	{
		CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::GatherTerrain");
		GatherTerrain(vCameraPos, radius);
	}
	// End of Code Modification - SVOGI Triangle Reflections Terrain
	// Code Modification - BVH Deferred Finish: The skinning jobs started by the gather keep running while the frame submits its
	// render jobs; the rest of the update runs once they are needed (FinishUpdate). 0 keeps the update in one piece.
	m_pendingInstancesEnd = instancesEnd;
	m_finishPending = true;
	if (!GetCVars()->e_svoTI_BVH_DeferredFinish)
		FinishUpdate();
}

void CSvoBvhScene::FinishUpdate()
{
	if (!m_finishPending)
		return;
	m_finishPending = false;
	FUNCTION_PROFILER_3DENGINE;
	{
		CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::FinishPoseJobs");
		const size_t beforePoses = m_gathered.size();
		FinishPoseJobs();
		FinishGatherCache(m_pendingInstancesEnd - (beforePoses - m_gathered.size()));
	}
	// End of Code Modification - BVH Deferred Finish
	{
		CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::UpdatePackedGeometry");
		UpdatePackedGeometry();
	}
	{
		CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::UpdateInstances");
		UpdateInstances();
	}
	// End of Code Modification - BVH CPU Profiling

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

	const float step = clamp_tpl(GetCVars()->e_svoTI_BVH_TerrainStep, 0.25f, 8.0f);
	// Code Modification - BVH Terrain Step Switch: A new step used to clear every tile and rebuild two per frame, so the
	// reflection lost its ground for a while each time a quality preset changed r_RT_Reflections_TerrainStep. The tiles of
	// the new step are built aside, with the same two builds per frame, and replace the old set in one frame once they
	// cover the whole reach; until then the old tiles stay traced.
	int buildBudget = 2;
	if (m_terrainTiles.empty())
	{
		m_terrainStep = step;
		m_pendingTerrainTiles.clear();
		m_pendingTerrainStep = 0.0f;
	}
	else if (step != m_terrainStep)
	{
		if (step != m_pendingTerrainStep)
		{
			m_pendingTerrainTiles.clear();
			m_pendingTerrainStep = step;
		}
		if (CollectTerrainTiles(m_pendingTerrainTiles, step, vCameraPos, radius, buildBudget, false))
		{
			m_terrainTiles.swap(m_pendingTerrainTiles);
			m_terrainStep = step;
			m_pendingTerrainTiles.clear();
			m_pendingTerrainStep = 0.0f;
			m_terrainSetSwapped = true;
		}
	}
	else if (!m_pendingTerrainTiles.empty())
	{
		// Switched back before the new step was complete.
		m_pendingTerrainTiles.clear();
		m_pendingTerrainStep = 0.0f;
	}
	CollectTerrainTiles(m_terrainTiles, m_terrainStep, vCameraPos, radius, buildBudget, true);
	// End of Code Modification - BVH Terrain Step Switch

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

// Code Modification - BVH Terrain Step Switch: Builds the missing tiles in reach (up to buildBudget) and, with bGather,
// adds the built ones to this frame's instances. Returns true when every tile in reach has been built.
bool CSvoBvhScene::CollectTerrainTiles(TTerrainTiles& tiles, float step, const Vec3& vCameraPos, float radius, int& buildBudget, bool bGather)
{
	const float terrainSize = float(Get3DEngine()->GetTerrainSize());
	// 32 cells a side at the chosen step, so a tile is always about two thousand triangles.
	const float tileSize = step * 32.0f;
	const int firstX = max(int(floorf((vCameraPos.x - radius) / tileSize)), 0);
	const int firstY = max(int(floorf((vCameraPos.y - radius) / tileSize)), 0);
	const int lastX = min(int(floorf((vCameraPos.x + radius) / tileSize)), int(terrainSize / tileSize) - 1);
	const int lastY = min(int(floorf((vCameraPos.y + radius) / tileSize)), int(terrainSize / tileSize) - 1);
	bool bComplete = true;

	for (int tileY = firstY; tileY <= lastY; ++tileY)
	{
		for (int tileX = firstX; tileX <= lastX; ++tileX)
		{
			const std::pair<int, int> key(tileX, tileY);
			auto it = tiles.find(key);
			if (it == tiles.end())
			{
				if (buildBudget <= 0)
				{
					bComplete = false;
					continue;
				}
				--buildBudget;
				it = tiles.insert(std::make_pair(key, BuildTerrainTile(tileX, tileY, tileSize, step))).first;
			}
			if (!it->second)
				continue;

			it->second->lastUsedFrame = m_frameId;
			if (!bGather)
				continue;
			SGatheredInstance instance;
			instance.pBlas = it->second;
			instance.objectToWorld = Matrix34::CreateTranslationMat(Vec3(float(tileX) * tileSize, float(tileY) * tileSize, 0.0f));
			// No material: AddMaterialTable gives terrain tiles the record that reads the terrain colour texture.
			instance.pMaterial = nullptr;
			instance.instanceId = 0x40000000u | (uint32(tileX & 0x7FFF) << 15) | uint32(tileY & 0x7FFF);
			instance.category = eSvoBvhInstance_Terrain; // Code Modification - RTAO Instance Masks
			m_gathered.push_back(instance);
		}
	}
	return bComplete;
}
// End of Code Modification - BVH Terrain Step Switch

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
	// Code Modification - BVH Gather Cache: Move the static block of the last frame out before the list is rebuilt.
	m_staticHold.clear();
	if (m_staticSegmentValid && m_characterCount + m_staticCount <= m_gathered.size())
	{
		const auto first = m_gathered.begin() + m_characterCount;
		m_staticHold.assign(std::make_move_iterator(first), std::make_move_iterator(first + m_staticCount));
	}
	m_staticSegmentValid = false;
	m_gatherCacheThisFrame = false;
	// End of Code Modification - BVH Gather Cache
	m_gathered.clear();

	if (!(radius > 0.0f))
		return;

	// Code Modification - RT Player Body: Read once per gather, so every node and attachment of one scene uses the same rule.
	m_playerBodyMode = clamp_tpl(GetCVars()->r_RT_Reflections_PlayerBody, 0, 2);
	UpdateLocalPlayer();
	// End of Code Modification - RT Player Body

	const AABB box(vCameraPos - Vec3(radius), vCameraPos + Vec3(radius));
	const float radiusSq = radius * radius;
	// Code Modification - RT Reflections Vegetation Radius: Trees and grass far from the camera can be left out of the reflected
	// scene while near ones stay; alpha tested foliage is the most expensive geometry for the rays. 0 keeps the full radius.
	const float vegetationRadius = GetCVars()->e_svoTI_BVH_VegetationRadius;
	const float vegetationRadiusSq = vegetationRadius > 0.0f ? min(vegetationRadius * vegetationRadius, radiusSq) : radiusSq;
	// End of Code Modification - RT Reflections Vegetation Radius
	const size_t maxInstances = size_t(max(GetCVars()->e_svoTI_BVH_MaxInstances, 1));

	// Code Modification - BVH Moving Entities: With the gather cache, entity meshes (which can move) are gathered every frame
	// like the characters, so they lead the list; with an interval of 1 the original order stays.
	const bool movingEveryFrame = GetCVars()->e_svoTI_BVH_GatherInterval > 1;
	const EERType typesOriginal[] = { eERType_Character, eERType_Brush, eERType_MovableBrush, eERType_Vegetation, eERType_MergedMesh };
	const EERType typesMovingFirst[] = { eERType_Character, eERType_MovableBrush, eERType_Brush, eERType_Vegetation, eERType_MergedMesh };
	const EERType (&types)[5] = movingEveryFrame ? typesMovingFirst : typesOriginal;
	const auto gatheredEveryFrame = [movingEveryFrame](EERType type)
	{
		return type == eERType_Character || (movingEveryFrame && type == eERType_MovableBrush);
	};
	// End of Code Modification - BVH Moving Entities
	PodArray<IRenderNode*> nodes;
	size_t capSkippedNodes = 0; // Code Modification - RTAO BVH Cap Log: candidates left out once the cap is reached
	// Code Modification - BVH Auto Merge: Rank poses across sectors before assigning the per-frame budget.
	std::vector<SMergedPoseCandidate> mergedCandidates;

	// Code Modification - BVH Gather Cache: Between full gathers only the characters are gathered again; the static part of the
	// last full gather is appended after them. The settings that change what is gathered force a full gather.
	const int gatherInterval = clamp_tpl(GetCVars()->e_svoTI_BVH_GatherInterval, 1, 16);
	const int gatherKey = (GetCVars()->e_svoTI_BVH_DynamicGeometry ? 1 : 0) | (GetCVars()->e_svoTI_BVH_Vegetation ? 2 : 0)
		| (GetCVars()->e_svoTI_BVH_SolidFirst ? 4 : 0) | (GetCVars()->e_svoTI_BVH_AlwaysRendered ? 8 : 0) | (int(maxInstances) << 4);
	// Code Modification - RT Player Body: The cached static block carries the ray classes of its nodes, so a change of the rule
	// forces a full gather.
	const int playerBodyGatherKey = gatherKey ^ (m_playerBodyMode << 29);
	// End of Code Modification - RT Player Body
	// Code Modification - RT Player Body: compare the key that includes the ray class rule
	const bool reuseStatic = gatherInterval > 1 && !m_staticHold.empty() && m_staticGatherKey == playerBodyGatherKey && radius == m_staticGatherRadius
		&& m_frameId - m_staticGatherFrame < uint32(gatherInterval) && vCameraPos.GetSquaredDistance(m_staticGatherCamera) < 25.0f;
	// End of Code Modification - BVH Gather Cache

	// Code Modification - RTAO BVH Nearest First: the candidates of every type are listed first, in the order the loop below
	// always took them. While the cap is not reached that order is kept as it was; once a gather reached the cap, the next
	// ones sort the non-character candidates by distance, so the near ones fill the cap and the far ones are left out.
	// Characters stay first and unsorted: the reflection caches are keyed on their attachments.
	m_gatherCandidates.clear();
	// Code Modification - BVH CPU Profiling: Query, sort and per-node stages of the gather.
	{
	CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::GatherInstances Query");
	// End of Code Modification - BVH CPU Profiling
	for (EERType type : types)
	{
		// Code Modification - SVOGI Deformable Reflections: Avoid gathering characters when animated reflections are disabled.
		if (type == eERType_Character && !GetCVars()->e_svoTI_BVH_DynamicGeometry)
			continue;
		// End of Code Modification - SVOGI Deformable Reflections
		if ((type == eERType_Vegetation || type == eERType_MergedMesh) && !GetCVars()->e_svoTI_BVH_Vegetation)
			continue;
		if (reuseStatic && !gatheredEveryFrame(type))
			continue; // Code Modification - BVH Gather Cache, BVH Moving Entities

		nodes.Clear();
		Get3DEngine()->GetObjectsByTypeGlobal(nodes, type, &box);
		if (Get3DEngine()->GetVisAreaManager())
			Get3DEngine()->GetVisAreaManager()->GetObjectsByType(nodes, type, &box);
		// Code Modification - BVH Always Rendered Objects: Nodes flagged to be rendered always (cinematic characters and
		// objects) are kept in their own list and not in the object tree, so the box query never returns them.
		if (GetCVars()->e_svoTI_BVH_AlwaysRendered)
		{
			const PodArray<IRenderNode*>& always = Get3DEngine()->m_lstAlwaysVisible;
			for (int i = 0; i < always.Count(); ++i)
			{
				IRenderNode* pAlways = always[i];
				if (pAlways->GetRenderNodeType() == type && !(pAlways->GetRndFlags() & ERF_HUD) && Overlap::AABB_AABB(box, pAlways->GetBBox()))
					nodes.Add(pAlways);
			}
		}
		// End of Code Modification - BVH Always Rendered Objects
		for (int i = 0; i < nodes.Count(); ++i)
			m_gatherCandidates.emplace_back(nodes[i], type);
	}

	} // Code Modification - BVH CPU Profiling: end of the query stage
	// Code Modification - RT Player Body Bindings: Link every binding to its character before any node is classified, so the
	// order of the candidates does not matter. Characters are queried every frame, also between full gathers.
	CollectBindingParents();
	// End of Code Modification - RT Player Body Bindings
	// Code Modification - BVH Near Trees First: A gather that will hit the cap is sorted in the same frame; in engine query order
	// every brush came before every tree, so the first gather after a larger reach dropped the trees.
	if (m_bNearestFirst || m_gatherCandidates.size() > size_t(maxInstances))
	// End of Code Modification - BVH Near Trees First
	{
		CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::GatherInstances Sort"); // Code Modification - BVH CPU Profiling
		// Code Modification - BVH Moving Entities: what is gathered every frame stays in front of the cached block
		const auto firstOther = std::stable_partition(m_gatherCandidates.begin(), m_gatherCandidates.end(),
			[&gatheredEveryFrame](const std::pair<IRenderNode*, EERType>& candidate) { return gatheredEveryFrame(candidate.second); });
		// End of Code Modification - BVH Moving Entities
		// Code Modification - BVH Solid Geometry First: sorted by distance alone, the grass around the camera fills the
		// cap and large rocks and buildings further away disappear from the reflection. Ranking brushes before trees and
		// trees before grass lets only the plants be cut short.
		const bool solidFirst = GetCVars()->e_svoTI_BVH_SolidFirst != 0;
		// Code Modification - BVH Near Trees First: With a long ray distance the reach holds thousands of far rocks, which all
		// ranked before the trees and filled the cap, so trees 10-40 m away vanished from the reflection while rocks 250 m away
		// stayed. Trees inside the default reach (camera distance plus up to 32 m of ray) rank with the solid geometry and are
		// ordered by distance with it; only trees beyond it, and grass anywhere, still yield to rocks and buildings.
		const float nearBand = max(GetCVars()->e_svoTI_BVH_MaxDistCam, 0.0f) + min(max(GetCVars()->e_svoTI_BVH_MaxDistRay, 0.0f), 32.0f);
		const float nearBandSq = nearBand * nearBand;
		const auto rank = [solidFirst, nearBandSq](EERType type, float distanceSquared)
		{
			if (!solidFirst)
				return 0;
			if (type == eERType_MergedMesh)
				return 2;
			return type == eERType_Vegetation && distanceSquared > nearBandSq ? 1 : 0;
		};
		// End of Code Modification - BVH Near Trees First
		// Code Modification - BVH CPU Cost: The comparison below asks two boxes per step, and vegetation decodes its box on
		// every request. One read per candidate, with the original position as the last key, gives the same order.
		if (GetCVars()->e_svoTI_BVH_FastSort)
		{
			struct SKey
			{
				int    rank;
				float  distanceSquared;
				uint32 index;
			};
			std::vector<std::pair<IRenderNode*, EERType>> unsorted(firstOther, m_gatherCandidates.end());
			std::vector<SKey> keys(unsorted.size());
			for (uint32 i = 0; i < uint32(unsorted.size()); ++i)
			{
				// Code Modification - BVH Near Trees First: the rank depends on the distance as well
				const float distanceSquared = unsorted[i].first->GetBBox().GetDistanceSqr(vCameraPos);
				keys[i] = { rank(unsorted[i].second, distanceSquared), distanceSquared, i };
			}
			std::sort(keys.begin(), keys.end(), [](const SKey& left, const SKey& right)
			{
				if (left.rank != right.rank)
					return left.rank < right.rank;
				if (left.distanceSquared != right.distanceSquared)
					return left.distanceSquared < right.distanceSquared;
				return left.index < right.index;
			});
			auto out = firstOther;
			for (const SKey& key : keys)
				*out++ = unsorted[key.index];
		}
		else
		{
			std::stable_sort(firstOther, m_gatherCandidates.end(),
				[&vCameraPos, rank](const std::pair<IRenderNode*, EERType>& left, const std::pair<IRenderNode*, EERType>& right)
				{
					// Code Modification - BVH Near Trees First: the rank depends on the distance as well
					const float leftDistance = left.first->GetBBox().GetDistanceSqr(vCameraPos);
					const float rightDistance = right.first->GetBBox().GetDistanceSqr(vCameraPos);
					const int leftRank = rank(left.second, leftDistance);
					const int rightRank = rank(right.second, rightDistance);
					if (leftRank != rightRank)
						return leftRank < rightRank;
					return leftDistance < rightDistance;
				});
		}
		// End of Code Modification - BVH CPU Cost
		// End of Code Modification - BVH Solid Geometry First
	}

	// Code Modification - BVH CPU Profiling: Per-node stage.
	{
	CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::GatherInstances Nodes");
	// End of Code Modification - BVH CPU Profiling
	for (size_t i = 0; i < m_gatherCandidates.size(); ++i)
	{
		if (m_gathered.size() >= maxInstances)
		{
			capSkippedNodes += m_gatherCandidates.size() - i; // Code Modification - RTAO BVH Cap Log
			break;
		}
		IRenderNode* pNode = m_gatherCandidates[i].first;
		const EERType type = m_gatherCandidates[i].second;
		// Code Modification - SVOGI Deformable Reflections: Character nodes have their own weighted mesh sources.
		if (type == eERType_Character)
		{
			// Code Modification - RT Player Body: A character that no ray may hit (drawn in the nearest pass, or neither reflected
			// nor casting shadows) is not posed at all. Mode 0 returns both classes, so the gate is the original one.
			const uint32 nodeRayClasses = NodeRayClasses(pNode);
			if (nodeRayClasses && !pNode->IsHidden() && !(pNode->GetRndFlags() & (ERF_HIDDEN | ERF_PENDING_DELETE | ERF_COLLISION_PROXY | ERF_RAYCAST_PROXY)) &&
			    pNode->GetBBox().GetDistanceSqr(vCameraPos) <= radiusSq)
			// End of Code Modification - RT Player Body
			{
				// Code Modification - BVH Gather Cache: Mark what this character added; the static block starts after it.
				const size_t before = m_gathered.size();
				GatherCharacter(pNode, maxInstances, pPassInfo, nodeRayClasses); // Code Modification - RT Player Body: node ray classes
				for (size_t added = before; added < m_gathered.size(); ++added)
					m_gathered[added].fromCharacter = true;
				// End of Code Modification - BVH Gather Cache
			}
		}
		else if (type == eERType_MergedMesh)
		{
			CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::Gather MergedMesh"); // Code Modification - BVH CPU Profiling
			GatherMergedVegetation(*static_cast<CMergedMeshRenderNode*>(pNode), vCameraPos, vegetationRadiusSq, maxInstances, mergedCandidates); // Code Modification - RT Reflections Vegetation Radius
		}
		else if (type == eERType_Vegetation)
		{
			CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::Gather Vegetation"); // Code Modification - BVH CPU Profiling
			AddRenderNode(pNode, vCameraPos, vegetationRadiusSq); // Code Modification - RT Reflections Vegetation Radius
		}
		else
		{
			CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::Gather Brush"); // Code Modification - BVH CPU Profiling
			// Code Modification - BVH Moving Entities: Marked like the characters so they are not taken into the cached block.
			const size_t before = m_gathered.size();
			AddRenderNode(pNode, vCameraPos, radiusSq);
			if (gatheredEveryFrame(type))
			{
				for (size_t added = before; added < m_gathered.size(); ++added)
					m_gathered[added].fromCharacter = true;
			}
			// End of Code Modification - BVH Moving Entities
		}
		// End of Code Modification - SVOGI Deformable Reflections
	}
	} // Code Modification - BVH CPU Profiling: end of the per-node stage
	// Code Modification - BVH Gather Cache: The cap state belongs to the full gathers.
	if (reuseStatic)
	{
		// The BLAS were marked used at the full gather; the retry window (60 frames) is longer than the gather interval.
		// The pose jobs are finished by Update after the terrain gather, so the skinning overlaps that work.
		const size_t characters = m_gathered.size();
		const size_t count = min(m_staticHold.size(), maxInstances > characters ? maxInstances - characters : size_t(0));
		m_gathered.insert(m_gathered.end(), std::make_move_iterator(m_staticHold.begin()), std::make_move_iterator(m_staticHold.begin() + count));
		m_staticHold.clear();
		RefreshVegetationSway(characters, count); // Code Modification - BVH Vegetation Sway Refresh
		m_gatherCacheThisFrame = true;
		m_gatherCacheFull = false;
		return;
	}
	// End of Code Modification - BVH Gather Cache
	m_bNearestFirst = capSkippedNodes != 0;
	// End of Code Modification - RTAO BVH Nearest First
	CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::GatherInstances Merged"); // Code Modification - BVH CPU Profiling

	// Code Modification - RTAO BVH Cap Log: the instances are taken in the order of the engine, not by distance, so past the
	// cap near objects can be missing from the BVH. Logged once per change of state, so a difference in the AO, the GI or the
	// reflections can be traced to it. The count is a lower bound: render nodes are counted before their distance test.
	static bool s_bCapOverflowLogged = false;
	if ((capSkippedNodes != 0) != s_bCapOverflowLogged)
	{
		s_bCapOverflowLogged = capSkippedNodes != 0;
		if (s_bCapOverflowLogged)
			PrintMessage("BVH instance cap reached: %d instances, %d more render nodes in reach left out (r_RT_Reflections_BVH_MaxInstances %d); the next gathers take the nearest first",
			             int(m_gathered.size()), int(capSkippedNodes), int(maxInstances));
		else
			PrintMessage("BVH instance cap no longer reached: %d instances (r_RT_Reflections_BVH_MaxInstances %d)", int(m_gathered.size()), int(maxInstances));
	}
	// End of Code Modification - RTAO BVH Cap Log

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
	// Code Modification - BVH Gather Cache: Keep the static part of this full gather for the next frames.
	m_staticGatherCamera = vCameraPos;
	m_staticGatherRadius = radius;
	m_staticGatherFrame = m_frameId;
	m_lastSwayFrame = m_frameId; // Code Modification - BVH Vegetation Sway Refresh: the full gather posed every plant
	m_staticGatherKey = gatherInterval > 1 ? playerBodyGatherKey : -1; // Code Modification - RT Player Body: key with the ray class rule
	m_staticHold.clear();
	m_gatherCacheThisFrame = gatherInterval > 1;
	m_gatherCacheFull = true;
	// End of Code Modification - BVH Gather Cache
}

// Code Modification - BVH Gather Cache: Record where the character and static blocks lie once the pose jobs are done (a failed
// pose removes its entry). staticEnd is the end of the instances before the terrain tiles.
void CSvoBvhScene::FinishGatherCache(size_t staticEnd)
{
	size_t characters = 0;
	while (characters < staticEnd && m_gathered[characters].fromCharacter)
		++characters;
	m_characterCount = characters;
	m_staticCount = staticEnd - characters;
	m_staticSegmentValid = m_gatherCacheThisFrame;
	if (m_gatherCacheFull || !m_staticSegmentValid)
	{
		m_staticMaterials.clear();
		if (m_staticSegmentValid)
		{
			m_staticMaterials.reserve(m_staticCount);
			for (size_t i = characters; i < staticEnd; ++i)
				m_staticMaterials.push_back(m_gathered[i].pMaterial);
		}
	}
}
// End of Code Modification - BVH Gather Cache

// Code Modification - BVH Parallel Skinning: Ranges are large enough that scheduling a job costs little next to its work.
namespace
{
const size_t kPoseVerticesPerJob = 1024;
const uint32 kPoseTrianglesPerJob = 1024;
}

// Code Modification - BVH Chained Pose Jobs: The triangle and hierarchy phases waited for every pose of the frame in
// FinishPoseJobs, on the main thread, after the render jobs. Chained, a mesh starts its next phase on a worker as soon as
// its own previous phase is done, so most of the work is finished before the main thread asks for it. The jobs, their
// ranges and the failure handling are the same as in the unchained path.
void CSvoBvhScene::FinishPosePhase(SPoseJob* pPose, JobManager::SJobState* pJobState, int phase)
{
	if (--pPose->pendingJobs != 0 || pPose->failed)
		return;
	if (phase == 0)
	{
		const uint32 count = pPose->pMesh->pBlas->numTriangles;
		const int jobs = int((count + kPoseTrianglesPerJob - 1) / kPoseTrianglesPerJob);
		if (jobs == 0)
		{
			pPose->pendingJobs = 1;
			FinishPosePhase(pPose, pJobState, 1);
			return;
		}
		// Counted before the first job runs, so an early finisher cannot see zero.
		pPose->pendingJobs = jobs;
		for (uint32 begin = 0; begin < count; begin += kPoseTrianglesPerJob)
		{
			const uint32 end = std::min(begin + kPoseTrianglesPerJob, count);
			gEnv->pJobManager->AddLambdaJob("SvoBvhPoseTriangles", [pPose, pJobState, begin, end]()
			{
				if (!WritePosedTriangles(*pPose->pMesh, pPose->snapshot, pPose->windTime, begin, end))
					pPose->failed = true;
				FinishPosePhase(pPose, pJobState, 1);
			}, JobManager::eHighPriority, pJobState);
		}
	}
	else if (phase == 1)
	{
		gEnv->pJobManager->AddLambdaJob("SvoBvhPoseHierarchy", [pPose]()
		{
			if (!EndPoseSnapshot(*pPose->pMesh, pPose->snapshot))
				pPose->failed = true;
		}, JobManager::eHighPriority, pJobState);
	}
}
// End of Code Modification - BVH Chained Pose Jobs

void CSvoBvhScene::LaunchPoseJobs(SSkinnedBlas& mesh, const std::vector<DualQuat>& skinPalette, const Vec3& meshOffset,
                                 bool linearSkinning, float windTime)
{
	m_poseJobs.emplace_back();
	SPoseJob* const pPose = &m_poseJobs.back();
	pPose->pMesh = &mesh;
	pPose->palette = skinPalette;
	pPose->meshOffset = meshOffset;
	pPose->linearSkinning = linearSkinning;
	pPose->windTime = windTime;

	// The output arrays are sized before any job runs, so the ranges only write their own elements.
	PreparePose(mesh);
	// Code Modification - BVH Chained Pose Jobs: The same gather decides for all its poses, so FinishPoseJobs knows which
	// path ran; 0 keeps the phases in FinishPoseJobs.
	if (m_poseJobs.size() == 1)
		m_chainedPoseJobs = GetCVars()->e_svoTI_BVH_ChainedPoseJobs != 0;
	const bool chained = m_chainedPoseJobs;
	JobManager::SJobState* const pJobState = &m_poseJobState;
	const size_t count = mesh.bindPositions.size();
	pPose->pendingJobs = 1 + int((count + kPoseVerticesPerJob - 1) / kPoseVerticesPerJob);
	gEnv->pJobManager->AddLambdaJob("SvoBvhPoseCopy", [pPose, pJobState, chained]()
	{
		BeginPoseSnapshot(*pPose->pMesh, pPose->snapshot);
		if (chained)
			FinishPosePhase(pPose, pJobState, 0);
	}, JobManager::eHighPriority, &m_poseJobState);

	for (size_t begin = 0; begin < count; begin += kPoseVerticesPerJob)
	{
		const size_t end = std::min(begin + kPoseVerticesPerJob, count);
		gEnv->pJobManager->AddLambdaJob("SvoBvhPoseVertices", [pPose, pJobState, chained, begin, end]()
		{
			if (!PoseVertices(*pPose->pMesh, pPose->palette, pPose->meshOffset, pPose->linearSkinning, begin, end))
				pPose->failed = true;
			if (chained)
				FinishPosePhase(pPose, pJobState, 0);
		}, JobManager::eHighPriority, &m_poseJobState);
	}
	// End of Code Modification - BVH Chained Pose Jobs
}

// The poses are published with this gather. A failed one is retried next time, and its instance is removed only here
// because the merged mesh candidates refer to instances by index.
void CSvoBvhScene::FinishPoseJobs()
{
	if (m_poseJobs.empty())
		return;

	gEnv->pJobManager->WaitForJob(m_poseJobState);
	// Code Modification - BVH Chained Pose Jobs: Every phase already ran inside the jobs.
	if (!m_chainedPoseJobs)
	{
	// End of Code Modification - BVH Chained Pose Jobs
	for (SPoseJob& pose : m_poseJobs)
	{
		if (pose.failed)
			continue;
		SPoseJob* const pPose = &pose;
		const uint32 count = pose.pMesh->pBlas->numTriangles;
		for (uint32 begin = 0; begin < count; begin += kPoseTrianglesPerJob)
		{
			const uint32 end = std::min(begin + kPoseTrianglesPerJob, count);
			gEnv->pJobManager->AddLambdaJob("SvoBvhPoseTriangles", [pPose, begin, end]()
			{
				if (!WritePosedTriangles(*pPose->pMesh, pPose->snapshot, pPose->windTime, begin, end))
					pPose->failed = true;
			}, JobManager::eHighPriority, &m_poseJobState);
		}
	}
	gEnv->pJobManager->WaitForJob(m_poseJobState);

	for (SPoseJob& pose : m_poseJobs)
	{
		if (pose.failed)
			continue;
		SPoseJob* const pPose = &pose;
		gEnv->pJobManager->AddLambdaJob("SvoBvhPoseHierarchy", [pPose]()
		{
			if (!EndPoseSnapshot(*pPose->pMesh, pPose->snapshot))
				pPose->failed = true;
		}, JobManager::eHighPriority, &m_poseJobState);
	}
	gEnv->pJobManager->WaitForJob(m_poseJobState);
	} // Code Modification - BVH Chained Pose Jobs

	for (const SPoseJob& pose : m_poseJobs)
	{
		if (!pose.failed)
			continue;
		pose.pMesh->poseSignature = 0;
		const SBlas* const pFailed = pose.pMesh->pBlas.get();
		m_gathered.erase(std::remove_if(m_gathered.begin(), m_gathered.end(),
			[pFailed](const SGatheredInstance& instance) { return instance.pBlas.get() == pFailed; }), m_gathered.end());
	}
	m_poseJobs.clear();
}
// End of Code Modification - BVH Parallel Skinning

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
			m_gathered.push_back({ hierarchy, transform, material, instanceId, nullptr, uint32(eSvoBvhInstance_Vegetation) | uint32(eSvoBvhInstance_MergedVegetation) }); // Code Modification - RTAO Instance Masks / RT Sun Shadows Merged Vegetation: auto-merged bit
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

// Code Modification - RT Player Body: One scene serves reflections, sun shadows and AO. The raster passes pick their meshes
// with different engine flags: the recursive (reflection) passes skip ERF_HIDDEN_FROM_RECURSION and skins hidden in
// recursion, the shadow passes take ERF_CASTSHADOWMAPS casters and skins not hidden in shadow, and meshes drawn in the nearest
// pass (ERF_FOB_NEAREST, first person arms and weapon) are skipped by recursion and drawn only into the separate nearest shadow
// map, which the ray traced sun shadow does not replace. Taking the main camera rule instead put the first person meshes in
// every ray and left out the body that casts the raster shadow (head included). The classes returned here keep the raster
// choice per ray type: bit 1 = reflection rays, bit 2 = shadow rays (sun shadows, AO, GI). Engine flags only, no game names.
uint32 CSvoBvhScene::NodeRayClasses(const IRenderNode* pNode) const
{
	return NodeRayClasses(pNode, 0); // Code Modification - RT Player Body Bindings: depth of the binding chain
}

// Code Modification - RT Player Body Bindings: depth guards the walk up the binding chain (a weapon carried by a weapon).
uint32 CSvoBvhScene::NodeRayClasses(const IRenderNode* pNode, int depth) const
// End of Code Modification - RT Player Body Bindings
{
	if (m_playerBodyMode == 0)
		return 3u;
	const auto flags = pNode->GetRndFlags();
	if (flags & ERF_FOB_NEAREST)
		return 0u;
	// Code Modification - RT Player Body Scope: Every non nearest mesh stays in the shadow, AO and GI rays as before. Requiring
	// ERF_CASTSHADOWMAPS here also removed grass and props that cast no raster shadow from RT AO and GI in every level; the
	// player's hidden third person parts are already removed by their per-attachment shadow hide flag.
	uint32 classes = 2u;
	// End of Code Modification - RT Player Body Scope
	if (!(flags & ERF_HIDDEN_FROM_RECURSION) && !(m_playerBodyMode == 2 && IsLocalPlayerNode(pNode)))
		classes |= 1u;
	// Code Modification - RT Player Body Bindings: A binding left hidden in recursion but drawn into the shadows hangs on a
	// body that is drawn there too (the first person shadow body holds the third person weapon this way). When that body is
	// reflected, the binding is part of it and is reflected as well, so the body is not shown with an empty hand. A binding
	// of a nearest body is nearest itself (returned above), and one of a body that is not reflected keeps the shadow class.
	if (classes == 2u && (flags & ERF_CASTSHADOWMAPS) && !(m_playerBodyMode == 2 && IsLocalPlayerNode(pNode)) &&
	    ParentBodyReflected(pNode, depth))
		classes |= 1u;
	// End of Code Modification - RT Player Body Bindings
	return classes;
}

// Code Modification - RT Player Body Bindings: The parent body counts as reflected when its node may be hit by reflection
// rays and at least one of its skins is (the same per skin test the character gather uses). A parent that is a binding
// itself (an accessory on a carried weapon) counts by its own node rule.
bool CSvoBvhScene::ParentBodyReflected(const IRenderNode* pNode, int depth) const
{
	if (depth > 4 || m_bindingParents.empty())
		return false;
	const auto it = m_bindingParents.find(pNode);
	if (it == m_bindingParents.end())
		return false;
	IRenderNode* pParent = it->second;
	const uint32 parentClasses = NodeRayClasses(pParent, depth + 1);
	if (!(parentClasses & 1u))
		return false;
	if (m_bindingParents.count(pParent))
		return true;
	ICharacterInstance* pCharacter = pParent->GetEntityCharacter();
	IAttachmentManager* pAttachments = pCharacter ? pCharacter->GetIAttachmentManager() : nullptr;
	if (!pAttachments)
		return false;
	for (int i = 0; i < pAttachments->GetAttachmentCount(); ++i)
	{
		const IAttachment* pAttachment = pAttachments->GetInterfaceByIndex(i);
		if (!pAttachment || !pAttachment->GetIAttachmentObject())
			continue;
		const uint32 type = pAttachment->GetType();
		if ((type == CA_SKIN || type == CA_VCLOTH) && (AttachmentRayClasses(*pAttachment, parentClasses) & 1u))
			return true;
	}
	return false;
}

// Lists the bone attachment bindings of the character candidates of this gather. Bindings are registered in the object tree
// like any node and carry no link to the character they hang on, so the link is taken from the attachment managers.
void CSvoBvhScene::CollectBindingParents()
{
	m_bindingParents.clear();
	if (m_playerBodyMode == 0)
		return;
	for (const auto& candidate : m_gatherCandidates)
	{
		if (candidate.second != eERType_Character)
			continue;
		IRenderNode* pParent = candidate.first;
		ICharacterInstance* pCharacter = pParent->GetEntityCharacter();
		IAttachmentManager* pAttachments = pCharacter ? pCharacter->GetIAttachmentManager() : nullptr;
		if (!pAttachments)
			continue;
		for (int i = 0; i < pAttachments->GetAttachmentCount(); ++i)
		{
			const IAttachment* pAttachment = pAttachments->GetInterfaceByIndex(i);
			const IAttachmentObject* pObject = pAttachment ? pAttachment->GetIAttachmentObject() : nullptr;
			if (const IRenderNode* pBinding = pObject ? pObject->GetIRenderNode() : nullptr)
			{
				if (pBinding != pParent)
					m_bindingParents[pBinding] = pParent;
			}
		}
	}
}
// End of Code Modification - RT Player Body Bindings

// Skins and cloth have no render node of their own: the character draw filters them by their hide flag of the current pass.
uint32 CSvoBvhScene::AttachmentRayClasses(const IAttachment& attachment, uint32 nodeRayClasses) const
{
	if (m_playerBodyMode == 0)
		return attachment.IsAttachmentHidden() ? 0u : 3u;
	uint32 classes = nodeRayClasses;
	if (attachment.IsAttachmentHiddenInRecursion())
		classes &= ~1u;
	if (attachment.IsAttachmentHiddenInShadow())
		classes &= ~2u;
	return classes;
}

// Mode 2: the local player is the entity of the local client (IGameFramework), found without game code. Its own slots are
// found through the owner entity (and child entities through the parent chain); the bone attachment bindings of its characters
// (a weapon on the hand) are render nodes without an owner entity, so they are listed from the attachment managers.
bool CSvoBvhScene::IsLocalPlayerNode(const IRenderNode* pNode) const
{
	if (!m_localPlayerId)
		return false;
	if (m_localPlayerAttachmentNodes.count(pNode))
		return true;
	for (const IEntity* pEntity = pNode->GetOwnerEntity(); pEntity; pEntity = pEntity->GetParent())
	{
		if (pEntity->GetId() == m_localPlayerId)
			return true;
	}
	return false;
}

void CSvoBvhScene::UpdateLocalPlayer()
{
	m_localPlayerId = 0;
	m_localPlayerAttachmentNodes.clear();
	if (m_playerBodyMode != 2 || !gEnv->pGameFramework || !gEnv->pEntitySystem)
		return;
	EntityId playerId = gEnv->pGameFramework->GetClientEntityId();
	if (!playerId)
		playerId = gEnv->pGameFramework->GetClientActorId();
	IEntity* pPlayer = playerId ? gEnv->pEntitySystem->GetEntity(playerId) : nullptr;
	if (!pPlayer)
		return;
	m_localPlayerId = playerId;
	for (int slot = 0, count = pPlayer->GetSlotCount(); slot < count; ++slot)
	{
		if (ICharacterInstance* pCharacter = pPlayer->GetCharacter(slot))
			CollectAttachmentNodes(*pCharacter, 0);
	}
}

void CSvoBvhScene::CollectAttachmentNodes(ICharacterInstance& character, int depth)
{
	IAttachmentManager* pAttachments = character.GetIAttachmentManager();
	if (!pAttachments || depth > 4) // a weapon character can carry its own attachments; the depth only guards against cycles
		return;
	for (int i = 0; i < pAttachments->GetAttachmentCount(); ++i)
	{
		const IAttachment* pAttachment = pAttachments->GetInterfaceByIndex(i);
		const IAttachmentObject* pObject = pAttachment ? pAttachment->GetIAttachmentObject() : nullptr;
		if (!pObject)
			continue;
		if (const IRenderNode* pNode = pObject->GetIRenderNode())
			m_localPlayerAttachmentNodes.insert(pNode);
		if (ICharacterInstance* pNested = pObject->GetICharacterInstance())
			CollectAttachmentNodes(*pNested, depth + 1);
	}
}
// End of Code Modification - RT Player Body

// Code Modification - SVOGI Deformable Reflections: Evaluate the pose even when the character is outside the raster view.
void CSvoBvhScene::GatherCharacter(IRenderNode* pNode, size_t maxInstances, const SRenderingPassInfo* pPassInfo, uint32 nodeRayClasses) // Code Modification - RT Player Body: node ray classes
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
		// Code Modification - RT Player Body: Skins are drawn inside the character draw and filtered by their own hide flags per
		// pass (main, shadow, recursion), so the attachment flags decide here, not the node flags. Mode 0 keeps the main pass test.
		if (!pAttachment)
			continue;
		const uint32 attachmentRayClasses = AttachmentRayClasses(*pAttachment, nodeRayClasses);
		if (!attachmentRayClasses)
			continue;
		const uint32 rayCategory = attachmentRayClasses == 2u ? uint32(eSvoBvhInstance_ShadowOnly)
		                         : attachmentRayClasses == 1u ? uint32(eSvoBvhInstance_ReflectionOnly) : 0u;
		// End of Code Modification - RT Player Body
		// Code Modification - BVH Cloth Fallback: Keep the attachment visible when the simulation has no current mesh.
		const bool isCloth = pAttachment->GetType() == CA_VCLOTH;
		if (isCloth)
		{
			// Code Modification - BVH Offscreen Cloth: Consume the last complete pose before reusing a simulation slot.
			const bool gatheredCloth = GatherSimulatedAttachment(*pCharacter, *pAttachment, Matrix34(nodeTM), rayCategory); // Code Modification - RT Player Body: ray category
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

		// Code Modification - BVH Character Lod: Skins are posed on the CPU every frame; a coarser LOD cuts that work.
		const int characterLod = max(GetCVars()->e_svoTI_BVH_ObjectsLod, GetCVars()->e_svoTI_BVH_CharacterLod);
		const uint32 preferredLod = min(uint32(max(characterLod, 0)), pSkinModel->GetNumLODs() - 1);
		// End of Code Modification - BVH Character Lod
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
				// Code Modification - BVH Parallel Skinning: Each attachment poses its own mesh, so it can run as a job while the
				// gather continues. The debug log below reads the posed bounds and therefore keeps the direct call.
				if (GetCVars()->e_svoTI_BVH_ParallelSkinning && !GetCVars()->e_svoTI_BVH_Debug)
				{
					LaunchPoseJobs(mesh, skinPalette, meshOffset, linearSkinning, windTime);
				}
				else if (!UpdateSkinnedBlas(mesh, skinPalette, meshOffset, linearSkinning, windTime))
					continue;
				// End of Code Modification - BVH Parallel Skinning
				// Code Modification - BVH Skinned Bounds Log: Debug only; compares the posed mesh with its render node, so a skin
				// traced at the wrong place (or collapsed) can be told apart from one the rays never reach.
				if (mesh.poseSignature == 0 && GetCVars()->e_svoTI_BVH_Debug)
				{
					const AABB posed = AABB::CreateTransformedAABB(Matrix34(nodeTM), mesh.pBlas->localBox);
					const AABB node = pNode->GetBBox();
					PrintMessage("SVO skinned bounds: %s / %s posed (%.2f,%.2f,%.2f)-(%.2f,%.2f,%.2f) node (%.2f,%.2f,%.2f)-(%.2f,%.2f,%.2f)",
					             pCharacter->GetFilePath(), pAttachment->GetName(), posed.min.x, posed.min.y, posed.min.z,
					             posed.max.x, posed.max.y, posed.max.z, node.min.x, node.min.y, node.min.z, node.max.x, node.max.y, node.max.z);
				}
				// End of Code Modification - BVH Skinned Bounds Log
				mesh.poseSignature = signature;
				mesh.simulatedCloth = false;
			}
			// End of Code Modification - BVH Cloth Fallback
			mesh.pBlas->lastUsedFrame = m_frameId;
			m_gathered.push_back({ mesh.pBlas, Matrix34(nodeTM), pMaterial, uint32(reinterpret_cast<UINT_PTR>(pAttachment) >> 4), nullptr, uint32(eSvoBvhInstance_Dynamic) | rayCategory }); // Code Modification - RTAO Instance Masks / RT Player Body: ray category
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
	// Code Modification - RT Player Body Pose: A character animated by its game object (the player and its first person shadow
	// body) has CS_FLAG_UPDATE cleared and is processed by the game, not by the per frame scheduler. Its full skeleton update
	// then depended on a raster draw in the last frames only, so a body seen only by the rays (no raster sun shadow with ray
	// traced sun shadows, hidden in the main view) kept a stale or bind pose. The request is read when the game starts the
	// processing; the scheduler still starts no job for it. Mode 0 keeps the original gate.
	if (m_gathered.size() != firstCharacterInstance && ((flags & CS_FLAG_UPDATE) || m_playerBodyMode != 0))
	// End of Code Modification - RT Player Body Pose
		pCharacter->SetFlags(flags | CS_FLAG_REFLECTION_POSE_REQUEST);
}
// End of Code Modification - SVOGI Deformable Reflections

// Code Modification - SVOGI Deformable Reflections: Refit cloth from the completed CPU deformation used by rasterization.
// Code Modification - BVH Cloth Fallback: Report a usable simulated instance to the caller.
bool CSvoBvhScene::GatherSimulatedAttachment(ICharacterInstance& character, IAttachment& attachment, const Matrix34& nodeTM, uint32 rayCategory) // Code Modification - RT Player Body: ray category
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
	m_gathered.push_back({ cloth.pBlas, nodeTM, pMaterial, uint32(reinterpret_cast<UINT_PTR>(&attachment) >> 4), nullptr, uint32(eSvoBvhInstance_Dynamic) | rayCategory }); // Code Modification - RTAO Instance Masks / RT Player Body: ray category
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
	{
		return;
	}
	if (pNode->IsHidden())
	{
		return;
	}
	// Code Modification - RT Player Body: Same node rule as the characters: a mesh drawn in the nearest pass (first person
	// weapon) or one that is neither reflected nor a shadow caster is left out; one that only one kind of ray may hit is tagged.
	// Bone attachment bindings (a weapon on a hand) are render nodes of their own whose flags the attachment manager derives
	// from the attachment hide flags, so this test also covers them. Mode 0 returns both classes and no tag.
	const uint32 nodeRayClasses = NodeRayClasses(pNode);
	if (!nodeRayClasses)
		return;
	const uint32 rayCategory = nodeRayClasses == 2u ? uint32(eSvoBvhInstance_ShadowOnly)
	                         : nodeRayClasses == 1u ? uint32(eSvoBvhInstance_ReflectionOnly) : 0u;
	// End of Code Modification - RT Player Body

	// Code Modification - Broken Vegetation Origin: With vegetation left out of the reflections, what breaks off a plant must
	// stay out too: the pieces and the stump are ordinary entities and appeared in the reflection when the tree was shot.
	if (!GetCVars()->e_svoTI_BVH_Vegetation)
	{
		if (pNode->GetRndFlags() & ERF_FROM_VEGETATION)
			return;
		if (IEntity* pOwner = pNode->GetOwnerEntity())
		{
			if (auto* pSubstitution = static_cast<IEntitySubstitutionComponent*>(pOwner->GetProxy(ENTITY_PROXY_SUBSTITUTION)))
			{
				const IRenderNode* pReplaced = pSubstitution->GetSubstitute();
				if (pReplaced && pReplaced->GetRenderNodeType() == eERType_Vegetation)
					return;
			}
		}
	}
	// End of Code Modification - Broken Vegetation Origin

	const AABB nodeBox = pNode->GetBBox();
	if (nodeBox.GetDistanceSqr(vCameraPos) > radiusSq)
		return;

	Matrix34A nodeTM;
	CStatObj* pStatObj = static_cast<CStatObj*>(pNode->GetEntityStatObj(0, &nodeTM));
	if (!pStatObj)
	{
		return;
	}

	IMaterial* pMaterial = pNode->GetMaterial();
	if (!pMaterial)
		pMaterial = pStatObj->GetMaterial();
	if (!pMaterial)
		return;

	// Code Modification - BVH Foliage Physics: The physics palette indexes the mesh that owns the rope skin weights.
	const CVegetation* pVegetation = pNode->GetRenderNodeType() == eERType_Vegetation ? static_cast<const CVegetation*>(pNode) : nullptr;
	const bool followFoliage = GetCVars()->e_svoTI_BVH_FoliagePhysics != 0 && GetCVars()->e_svoTI_BVH_VegetationDeformTriangles > 0; // Code Modification - BVH Foliage Physics Option
	auto* pFoliage = followFoliage ? static_cast<CStatObjFoliage*>(pNode->GetFoliage(-1)) : nullptr;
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

	// Code Modification - BVH Vegetation Report: One log line per vegetation mesh and outcome, to tell which plants the
	// reflections leave out and at which step.
	const size_t gatheredBefore = m_gathered.size();
	const auto report = [&]()
	{
		if (!pVegetation)
			return;
		static std::set<std::pair<string, bool>> reported;
		if (reported.size() >= 256 || !reported.insert({ string(pStatObj->GetFilePath()), m_gathered.size() > gatheredBefore }).second)
			return;
		IRenderMesh* pRoot = pStatObj->GetRenderMesh();
		PrintMessage("BVH vegetation %s: %s root triangles %d, sub-objects %d, foliage %d, instances added %d",
		             pStatObj->GetFilePath(), m_gathered.size() > gatheredBefore ? "in" : "NOT IN",
		             pRoot ? pRoot->GetIndicesCount() / 3 : -1, pStatObj->GetSubObjectCount(), pFoliage ? 1 : 0,
		             int(m_gathered.size() - gatheredBefore));
	};
	// End of Code Modification - BVH Vegetation Report

	// Code Modification - BVH Compound Meshes: Same rule as the raster draw. A compound object that is not merged draws its
	// sub-objects even when it also has a root mesh (a breakable tree: the root held only a small part of it).
	bool drawsSubObjects = false;
	if ((pStatObj->m_nFlags & STATIC_OBJECT_COMPOUND) && !pStatObj->m_bMerged)
		for (int i = 0, count = pStatObj->GetSubObjectCount(); i < count && !drawsSubObjects; ++i)
		{
			const IStatObj::SSubObject* pSubObject = pStatObj->GetSubObject(i);
			drawsSubObjects = pSubObject && pSubObject->nType == STATIC_SUB_OBJECT_MESH && pSubObject->pStatObj;
		}
	if (IRenderMesh* pRenderMesh = drawsSubObjects ? nullptr : pStatObj->GetRenderMesh())
	// End of Code Modification - BVH Compound Meshes
	{
		AddMeshInstance(pRenderMesh, objectToWorld, pMaterial, instanceId, pVegetation, pFoliage, rayCategory); // Code Modification - RT Player Body: ray category
		report(); // Code Modification - BVH Vegetation Report
		return;
	}

	// Compound object without a merged mesh: every visible mesh part is an instance of its own.
	const int numSubObjects = pStatObj->GetSubObjectCount();
	// Code Modification - BVH Compound Meshes: A brush with a mask of its own (parts broken off) replaces the object default.
	hidemask hideMask = pStatObj->m_nInitialSubObjHideMask;
	if (pNode->GetRenderNodeType() == eERType_Brush || pNode->GetRenderNodeType() == eERType_MovableBrush)
	{
		const hidemask nodeMask = static_cast<const CBrush*>(pNode)->m_nSubObjHideMask;
		if (!!nodeMask)
			hideMask = nodeMask;
	}
	// End of Code Modification - BVH Compound Meshes
	for (int i = 0; i < numSubObjects; ++i)
	{
		IStatObj::SSubObject* pSubObject = pStatObj->GetSubObject(i);
		if (!pSubObject || pSubObject->nType != STATIC_SUB_OBJECT_MESH || pSubObject->bHidden || !pSubObject->pStatObj)
			continue;
		// Code Modification - BVH Compound Meshes: Leave out the hidden parts, as the raster draw does.
		if (!!(hideMask & (hidemask1 << i)))
			continue;
		// End of Code Modification - BVH Compound Meshes
		if (IRenderMesh* pRenderMesh = pSubObject->pStatObj->GetRenderMesh())
			AddMeshInstance(pRenderMesh, objectToWorld * pSubObject->tm, pMaterial, instanceId + uint32(i) + 1u, pVegetation,
			                followFoliage ? static_cast<CStatObjFoliage*>(pSubObject->pFoliage) : nullptr, rayCategory); // Code Modification - RT Player Body: ray category
	}
	report(); // Code Modification - BVH Vegetation Report
}

void CSvoBvhScene::AddMeshInstance(IRenderMesh* pRenderMesh, const Matrix34& objectToWorld, IMaterial* pMaterial, uint32 instanceId, const CVegetation* pVegetation, CStatObjFoliage* pFoliage, uint32 rayCategory) // Code Modification - RT Player Body: ray category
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
	TBlasPtr pSharedBlas;
	TBlasPtr pSwaySource; // Code Modification - BVH Vegetation Sway Refresh
	if (!physicallyPosed && pVegetation && GetCVars()->e_svoTI_BVH_VegetationDeformTriangles > 0 && GetCVars()->e_VegetationBending)
	{
		// Code Modification - BVH Vegetation Sway Refresh: Same pose as before, shared with the refresh between full gathers.
		pSwaySource = pBlas;
		const TBlasPtr pPosed = PoseVegetation(*pVegetation, instanceId, objectToWorld, *pMaterial, pBlas);
		// End of Code Modification - BVH Vegetation Sway Refresh
		if (pPosed != pBlas)
		{
			// A full geometry budget can leave the per-plant copy out; the plant is then traced with the shared mesh.
			pSharedBlas = pBlas;
			pBlas = pPosed;
		}
	}
	// End of Code Modification - BVH Vegetation

	SGatheredInstance instance;
	instance.pBlas = pBlas;
	instance.pFallbackBlas = pSharedBlas;
	instance.objectToWorld = objectToWorld;
	instance.pMaterial = pMaterial;
	instance.instanceId = instanceId;
	instance.category = pVegetation ? uint32(eSvoBvhInstance_Vegetation) : 0u; // Code Modification - RTAO Instance Masks
	instance.category |= rayCategory; // Code Modification - RT Player Body: shadow only / reflection only tag
	// Code Modification - BVH Vegetation Sway Refresh
	if (pSwaySource)
	{
		instance.pSwayVegetation = pVegetation;
		instance.pSwaySource = pSwaySource;
	}
	// End of Code Modification - BVH Vegetation Sway Refresh
	m_gathered.push_back(instance);
}

// Code Modification - BVH Vegetation Sway Refresh: The wind pose of one plant within this frame's quota.
CSvoBvhScene::TBlasPtr CSvoBvhScene::PoseVegetation(const CVegetation& vegetation, uint32 instanceId, const Matrix34& objectToWorld, IMaterial& material, const TBlasPtr& source)
{
	TBlasPtr pPosed = source;
	if (m_vegetationTrianglesRemaining >= source->numTriangles)
		pPosed = RefitVegetation(vegetation, instanceId, objectToWorld, material, source);
	else
	{
		// Code Modification - BVH Pose Hold: A plant that misses this frame's quota keeps its last pose; switching to the
		// rest mesh and back made it shake in the reflection.
		const auto held = m_vegetation.find(std::make_pair(&vegetation, instanceId));
		if (held != m_vegetation.end() && held->second.source == source)
		{
			pPosed = held->second.posed;
			pPosed->lastUsedFrame = m_frameId;
		}
		// End of Code Modification - BVH Pose Hold
	}
	return pPosed;
}

// Between full gathers the plants of the reused static block would keep the pose of the last full gather; the octree
// query and the records of the full gather are the costly part, so only the wind poses are refreshed here, at a fixed
// cadence. The instance records are rebuilt when a plant switches between its rest mesh and its own pose.
void CSvoBvhScene::RefreshVegetationSway(size_t first, size_t count)
{
	if (GetCVars()->e_svoTI_BVH_VegetationDeformTriangles <= 0 || !GetCVars()->e_VegetationBending)
		return;
	if (m_frameId - m_lastSwayFrame < kVegetationSwayFrames)
		return;
	CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::RefreshVegetationSway"); // Code Modification - BVH CPU Profiling
	m_lastSwayFrame = m_frameId;
	for (size_t i = first; i < first + count && i < m_gathered.size(); ++i)
	{
		SGatheredInstance& instance = m_gathered[i];
		if (!instance.pSwayVegetation || !instance.pSwaySource || !instance.pMaterial)
			continue;
		const TBlasPtr pPosed = PoseVegetation(*instance.pSwayVegetation, instance.instanceId, instance.objectToWorld, *instance.pMaterial, instance.pSwaySource);
		const TBlasPtr pFallback = pPosed != instance.pSwaySource ? instance.pSwaySource : TBlasPtr();
		if (pPosed != instance.pBlas || pFallback != instance.pFallbackBlas)
		{
			instance.pBlas = pPosed;
			instance.pFallbackBlas = pFallback;
			m_instanceCacheValid = false;
		}
		instance.pSwaySource->lastUsedFrame = m_frameId;
	}
}
// End of Code Modification - BVH Vegetation Sway Refresh

// Code Modification - BVH Foliage Physics: Reuse skinned BLAS refits and preserve static geometry as the budget fallback.
CSvoBvhScene::TBlasPtr CSvoBvhScene::RefitPhysicalFoliage(CStatObjFoliage& foliage, IRenderMesh* pMesh, const Matrix34& objectToWorld, IMaterial& material)
{
	auto it = m_physicalFoliage.find(&foliage);
	// Code Modification - BVH Pose Hold: Without quota or a readable pose, keep the last one rather than the rest mesh.
	const TBlasPtr pHeld = (it != m_physicalFoliage.end() && it->second.pSource == pMesh && it->second.poseSignature) ? it->second.pBlas : nullptr;
	if (pMesh->GetIndicesCount() / 3 > int(m_vegetationTrianglesRemaining))
		return pHeld;

	std::vector<DualQuat> palette;
	if (!foliage.GetReflectionSkinningPose(objectToWorld, palette))
		return pHeld;
	// End of Code Modification - BVH Pose Hold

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
			return pHeld;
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
	// Code Modification - BVH Pose Hold: Every new copy is a mesh to build and upload; a few per frame avoids hitches.
	if (newPose)
	{
		if (!m_newPosesRemaining)
			return source;
		--m_newPosesRemaining;
	}
	// End of Code Modification - BVH Pose Hold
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
		// Code Modification - BVH Sway Positions Only: Refer to the bind attributes instead of copying them every sway
		// update; the renderer then skips re-sending bytes the GPU already holds for this mesh. 0 copies them as before.
		if (GetCVars()->e_svoTI_BVH_SwayPositionsOnly)
			data->pAttributeSource = bind.pAttributeSource ? bind.pAttributeSource : source->pData;
		else
		// End of Code Modification - BVH Sway Positions Only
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

	// Code Modification - BVH Immediate Small Builds: A tree that breaks is replaced by new meshes at once; waiting for a
	// worker and the next append left a hole for some frames, seen as a blink. Small meshes are built here and published
	// in the same frame.
	const bool bBuildNow = key.numIndices >= 3 && uint32(key.numIndices / 3) <= m_immediateTrianglesRemaining;
	if (!bBuildNow && (m_buildBudget <= 0 || int(m_buildsInFlight.size()) >= max(GetCVars()->e_svoTI_BVH_BuildsPerFrame, 1) * 4))
		return nullptr;
	// End of Code Modification - BVH Immediate Small Builds

	if (key.numVertices <= 0 || key.numIndices < 3 || key.numIndices / 3 > kMaxMeshTriangles)
	{
		m_blasCache[key] = nullptr;
		return nullptr;
	}

	if (!bBuildNow) // Code Modification - BVH Immediate Small Builds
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

	// Code Modification - BVH Immediate Small Builds
	if (bBuildNow)
	{
		m_immediateTrianglesRemaining -= uint32(key.numIndices / 3);
		m_bPublishNow = true;
		const TBlasPtr pBuilt = BuildBlas(*pJob);
		m_blasCache[key] = pBuilt;
		return pBuilt;
	}
	// End of Code Modification - BVH Immediate Small Builds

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
		std::vector<uint8>().swap(pJob->vertexAlpha); // Code Modification - RT Reflections Blend Layer: Release the per-vertex alpha with the other source arrays.
		std::vector<uint8>().swap(pJob->vertexGrey); // Code Modification - RT Reflections Vertex Colors: Released with the alpha.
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

	// Code Modification - RT Reflections Blend Layer: Copy the vertex alpha for the blend layer factor of static meshes.
	// Skinned and deformable meshes rewrite the third corner's spare word with their tangent frame every pose, so they are
	// skipped and their hits decode alpha 1. Follows the single unlock pattern of the hair vertex alpha read.
	if (bResult && !pSkin)
	{
		int colorStride = 0;
		const uint8* pColors = pRenderMesh->GetColorPtr(colorStride, FSL_READ);
		if (pColors)
		{
			job.vertexAlpha.resize(numVertices);
			for (int i = 0; i < numVertices; ++i)
				job.vertexAlpha[i] = pColors[size_t(colorStride) * i + 3];
			// Code Modification - RT Reflections Vertex Colors: The triangle word holds 24 bits, one byte per corner, so it carries
			// either the alpha (blend layer) or the grey level of the RGB. Alpha wins when it varies; all-white channels are dropped.
			// The grey level is the mean of R, G and B, exact for the grey occlusion painted on rocks; tinted colours lose their hue.
			bool alphaVaries = false;
			bool greyVaries = false;
			job.vertexGrey.resize(numVertices);
			for (int i = 0; i < numVertices; ++i)
			{
				const uint8* pColor = pColors + size_t(colorStride) * i;
				job.vertexGrey[i] = uint8((uint32(pColor[0]) + uint32(pColor[1]) + uint32(pColor[2]) + 1u) / 3u);
				alphaVaries |= job.vertexAlpha[i] != 255;
				greyVaries |= job.vertexGrey[i] != 255;
			}
			if (!alphaVaries)
				std::vector<uint8>().swap(job.vertexAlpha);
			if (!greyVaries || alphaVaries)
				std::vector<uint8>().swap(job.vertexGrey);
			// End of Code Modification - RT Reflections Vertex Colors
			pRenderMesh->UnlockStream(VSF_GENERAL);
		}
	}
	// End of Code Modification - RT Reflections Blend Layer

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
		// Code Modification - RT Reflections Blend Layer: The third corner's spare word carries the three corner alphas for the
		// blend layer factor. Tag 0x20000000 keeps bit 0x10000000 (posed tangent frame) clear, so tangent readers ignore it;
		// skinned meshes overwrite the word with their frame and decode alpha 1 (see SvoBvhGetHitVertexAlpha).
		if (!job.vertexAlpha.empty())
		{
			triangles[size_t(slot) * 3 + 2].w = 0x20000000u | uint32(job.vertexAlpha[corner[0]])
				| (uint32(job.vertexAlpha[corner[1]]) << 8) | (uint32(job.vertexAlpha[corner[2]]) << 16);
		}
		// Code Modification - RT Reflections Vertex Colors: Otherwise the same word carries the corner grey levels under tag
		// 0x40000000, which keeps bits 0x30000000 clear, so the alpha and tangent readers ignore it (see SvoBvhGetHitVertexGrey).
		else if (!job.vertexGrey.empty())
		{
			triangles[size_t(slot) * 3 + 2].w = 0x40000000u | uint32(job.vertexGrey[corner[0]])
				| (uint32(job.vertexGrey[corner[1]]) << 8) | (uint32(job.vertexGrey[corner[2]]) << 16);
		}
		// End of Code Modification - RT Reflections Vertex Colors
		// End of Code Modification - RT Reflections Blend Layer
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

// Code Modification - BVH Parallel Skinning: Posing is split into stages over independent ranges, so the large mesh of a
// character can use several workers. UpdateSkinnedBlas runs the same stages in order on one thread.
void CSvoBvhScene::PreparePose(SSkinnedBlas& mesh)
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
}

bool CSvoBvhScene::PoseVertices(SSkinnedBlas& mesh, const std::vector<DualQuat>& skinPalette, const Vec3& meshOffset,
                               bool linearSkinning, size_t begin, size_t end)
{
	const bool haveNormals = !mesh.bindNormals.empty();
	const bool haveTangents = !mesh.bindTangents.empty();
	for (size_t vertex = begin; vertex < end; ++vertex)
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
	return true;
}

bool CSvoBvhScene::UpdateSkinnedBlas(SSkinnedBlas& mesh, const std::vector<DualQuat>& skinPalette,
                                    const Vec3& meshOffset, bool linearSkinning, float windTime)
{
	PreparePose(mesh);
	return PoseVertices(mesh, skinPalette, meshOffset, linearSkinning, 0, mesh.bindPositions.size()) && RefitPosedBlas(mesh, windTime);
}

void CSvoBvhScene::BeginPoseSnapshot(SSkinnedBlas& mesh, SPoseSnapshot& snapshot)
{
	const SBlas& blas = *mesh.pBlas;
	const I3DEngine::SSvoBvhMeshData& previous = *blas.pData;
	// Code Modification - BVH Pose Snapshot: Copy immutable UV and subset fields directly into the next snapshot.
	// Write the changed fields by byte offset so the packed storage need not contain live C++ objects.
	snapshot.pData = new I3DEngine::SSvoBvhMeshData;
	snapshot.pData->triangles = previous.triangles;
	snapshot.pData->attributes = previous.attributes;
	snapshot.pTriangles = snapshot.pData->triangles.data.data();
	snapshot.pAttributes = snapshot.pData->attributes.data.data();
	// End of Code Modification - BVH Pose Snapshot
	snapshot.nodes.resize(previous.nodes.Count());
	memcpy(snapshot.nodes.data(), previous.nodes.data.data(), previous.nodes.data.size());
	mesh.primitiveBounds.resize(blas.numTriangles);
}

bool CSvoBvhScene::WritePosedTriangles(SSkinnedBlas& mesh, SPoseSnapshot& snapshot, float windTime, uint32 beginSlot, uint32 endSlot)
{
	const bool haveNormals = !mesh.posedNormals.empty();
	uint8* const pTriangles = snapshot.pTriangles;
	uint8* const pAttributes = snapshot.pAttributes;
	for (uint32 slot = beginSlot; slot < endSlot; ++slot)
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
	return true;
}

bool CSvoBvhScene::EndPoseSnapshot(SSkinnedBlas& mesh, SPoseSnapshot& snapshot)
{
	SBlas& blas = *mesh.pBlas;
	SvoBvh::SBox bounds;
	if (!SvoBvh::RefitWide(snapshot.nodes, mesh.primitiveBounds, mesh.nodeBounds, bounds))
		return false;

	AssignBuffer(snapshot.pData->nodes, snapshot.nodes);
	snapshot.pData->bDeformable = true;
	blas.localBox = AABB(Vec3(bounds.vMin[0], bounds.vMin[1], bounds.vMin[2]),
	                    Vec3(bounds.vMax[0], bounds.vMax[1], bounds.vMax[2]));
	blas.pData = snapshot.pData;
	return true;
}

bool CSvoBvhScene::RefitPosedBlas(SSkinnedBlas& mesh, float windTime)
{
	SPoseSnapshot snapshot;
	BeginPoseSnapshot(mesh, snapshot);
	return WritePosedTriangles(mesh, snapshot, windTime, 0, mesh.pBlas->numTriangles) && EndPoseSnapshot(mesh, snapshot);
}
// End of Code Modification - BVH Parallel Skinning
// End of Code Modification - SVOGI Deformable Reflections

void CSvoBvhScene::UpdatePackedGeometry()
{
	// The distinct hierarchies this frame wants, in gather order.
	std::vector<TBlasPtr> wanted;
	uint32 numNew = 0;
	// Code Modification - BVH Terrain Budget: the terrain in reach, kept outside the budget; it leads the wanted list.
	uint32 terrainTriangles = 0;
	size_t numTerrainWanted = 0;
	// End of Code Modification - BVH Terrain Budget
	// Code Modification - BVH Budget Priority: The leading part of the wanted list that must be packed.
	uint32 requiredTriangles = 0;
	uint32 missingRequiredTriangles = 0;
	size_t numRequiredWanted = 0;
	// End of Code Modification - BVH Budget Priority
	{
		// Code Modification - BVH Geometry Packing: Deduplicate without sorting or retaining temporary references.
		std::unordered_set<const SBlas*> seen;
		seen.reserve(m_gathered.size());
		// Code Modification - BVH Terrain Budget: Terrain tiles are gathered after the objects, so they came last here, were
		// the first left out once the triangle budget was reached, and a compaction rebuilt the set without them: the
		// reflection showed the objects and no ground, differently from one run to the next. They go first now, and the
		// budget below counts only the other meshes, so the terrain in reach is always packed.
		// Code Modification - BVH Budget Priority: After the terrain come the meshes without which an instance is missing
		// (the shared mesh of a plant, or the only mesh of anything else), and the per-plant copies come last.
		enum { eTerrainPass, eRequiredPass, eVariantPass, ePassCount };
		for (int pass = eTerrainPass; pass < ePassCount; ++pass)
		for (const SGatheredInstance& instance : m_gathered)
		{
			if ((instance.category == eSvoBvhInstance_Terrain) != (pass == eTerrainPass))
				continue;
			const TBlasPtr& blas = pass == eVariantPass ? (instance.pFallbackBlas ? instance.pBlas : instance.pFallbackBlas)
			                                            : (instance.pFallbackBlas ? instance.pFallbackBlas : instance.pBlas);
			if (!blas || !seen.insert(blas.get()).second)
				continue;
			wanted.push_back(blas);
			const bool bNew = m_packedIndex.find(blas.get()) == m_packedIndex.end();
			if (bNew)
				++numNew;
			if (pass == eTerrainPass)
			{
				terrainTriangles += blas->numTriangles;
				++numTerrainWanted;
			}
			if (pass != eVariantPass)
			{
				requiredTriangles += blas->numTriangles;
				if (bNew)
					missingRequiredTriangles += blas->numTriangles;
				++numRequiredWanted;
			}
		}
		// End of Code Modification - BVH Budget Priority
		// End of Code Modification - BVH Terrain Budget
		// End of Code Modification - BVH Geometry Packing
	}

	// The packed set is sticky: a mesh that left the radius keeps its place, so walking back costs nothing and a mesh on
	// the boundary cannot cause an upload every frame. Past the triangle budget the set shrinks to what is in range.
	// Code Modification - BVH Terrain Budget: The terrain in reach is added on top of the budget, which stays the limit of the other meshes.
	const uint32 objectBudget = uint32(max(GetCVars()->e_svoTI_BVH_MaxTriangles, 0));
	const uint32 triangleBudget = objectBudget > 0 ? objectBudget + terrainTriangles : 0;
	// End of Code Modification - BVH Terrain Budget
	const uint32 packedTriangles = m_pGeometry ? m_pGeometry->numTriangles : 0;
	// Code Modification - BVH Budget Priority: The set is sticky, so a mesh arriving after the budget filled up never got a
	// place and its instance was missing from every reflection. Rebuild when the required meshes fit but not beside what is
	// already packed. The interval keeps a level that is still loading from restarting the upload every few frames.
	const uint32 packLimit = triangleBudget > 0 ? triangleBudget + objectBudget / 4 : 0;
	const bool bMakeRoom = packLimit > 0 && missingRequiredTriangles > 0 && requiredTriangles <= packLimit &&
	                       packedTriangles + missingRequiredTriangles > packLimit && m_frameId - m_lastLayoutFrame >= kMakeRoomIntervalFrames;
	const bool bCompact = bMakeRoom || (triangleBudget > 0 && packedTriangles > triangleBudget && !wanted.empty() && wanted.size() - numNew < m_packed.size());
	// End of Code Modification - BVH Budget Priority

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
	// Code Modification - BVH Terrain Step Switch: A snapshot without the new tiles would show no ground until the next append.
	bPublish = bPublish || (m_terrainSetSwapped && numNew > 0);
	m_terrainSetSwapped = false;
	// End of Code Modification - BVH Terrain Step Switch
	bPublish = bPublish || (m_bPublishNow && numNew > 0); // Code Modification - BVH Immediate Small Builds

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
		m_lastLayoutFrame = m_frameId; // Code Modification - BVH Budget Priority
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
		// Code Modification - BVH Terrain Budget: The terrain is always packed; the slack is a quarter of the object budget.
		const bool bTerrainTile = size_t(&pBlas - wanted.data()) < numTerrainWanted;
		if (!bTerrainTile && triangleBudget > 0 && !pGeometry->meshes.empty() && pGeometry->numTriangles + pBlas->numTriangles > packLimit)
		{
			// Code Modification - BVH Budget Priority: Only reached for a required mesh when those alone exceed the budget.
			static bool s_bLeftOutLogged = false;
			if (!s_bLeftOutLogged && size_t(&pBlas - wanted.data()) < numRequiredWanted && requiredTriangles > packLimit)
			{
				s_bLeftOutLogged = true;
				PrintMessage("BVH geometry budget full: meshes are missing from the reflections, %u triangles needed, %u allowed (raise r_RT_Reflections_BVH_MaxTriangles)",
				             requiredTriangles, packLimit);
			}
			// End of Code Modification - BVH Budget Priority
			continue;
		}
		// End of Code Modification - BVH Terrain Budget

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
			// Code Modification - RT Reflections Blend Layer Without Maps: The table must stay one record per material whenever the renderer reads it.
			if (GetCVars()->e_svoTI_BVH_HitMaterialMaps || GetCVars()->r_RT_Reflections_BlendLayer || GetCVars()->r_RT_Reflections_VertexColors) // Code Modification - RT Reflections Vertex Colors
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
		                     // Code Modification - RT Reflections Eye Overlay: the eye overlay shell only writes occlusion in the
		                     // raster (no colour, no depth); as an opaque hit its near-black constant covered the eyeballs, so
		                     // reflected characters showed empty eye sockets.
		                     || (pShader->GetFlags2() & EF2_EYE_OVERLAY)
		                     // End of Code Modification - RT Reflections Eye Overlay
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

			// Code Modification - RT Reflections Average Material Maps: Without per-hit maps, scale the constants by the maps'
			// averages, as the raster pass scales them per texel. Read on the CPU only; the hit shaders are unchanged.
			float glossAverage = 1.0f;
			if (!GetCVars()->e_svoTI_BVH_HitMaterialMaps && GetCVars()->r_RT_Reflections_AverageMaterialMaps)
			{
				Vec3 average;
				if (AverageMaterialTexture(pResources->GetTexture(EFTT_SMOOTHNESS), average))
					glossAverage = clamp_tpl(average.x, 0.0f, 1.0f);
				if (AverageMaterialTexture(pResources->GetTexture(EFTT_SPECULAR), average))
				{
					record.specularAndSmoothness[0] *= average.x;
					record.specularAndSmoothness[1] *= average.y;
					record.specularAndSmoothness[2] *= average.z;
				}
				if (!isHair)
					record.specularAndSmoothness[3] *= glossAverage;
			}
			// End of Code Modification - RT Reflections Average Material Maps

			// Code Modification - SVOGI Hair Reflections: Divide by the multiplier so both traversal backends can use the same alpha test.
			if (isHair)
			{
				// A negative smoothness carries the hair model without changing the DXR material buffer layout.
				// Code Modification - RT Reflections Average Material Maps: The hit path scales the decoded hair gloss by its map.
				const uint32 gloss = uint32(clamp_tpl(record.specularAndSmoothness[3], 0.5f, 0.9f) * glossAverage * 255.0f + 0.5f);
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
				// Code Modification - Probe Emission Diagnostics: Name each emissive record once so a GI capture can be traced to its asset.
				static const bool logEmission = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "probegistabilitylog") != nullptr;
				if (logEmission)
				{
					static CryCriticalSectionNonRecursive logLock;
					static std::set<std::pair<const IMaterial*, uint32>> logged;
					CryAutoLock<CryCriticalSectionNonRecursive> lock(logLock);
					if (logged.emplace(pMaterial, subset).second)
					{
						const SEfResTexture* pEmittanceMap = pResources->GetTexture(EFTT_EMITTANCE);
						CryLogAlways("Probe GI emissive material: record=%u name=%s subset=%u emittance=(%.3f, %.3f, %.3f) strength=%.3f map=%s",
							uint32(materials.size()), pMaterial->GetName(), subset, emittance.r, emittance.g, emittance.b, strength,
							pEmittanceMap && !pEmittanceMap->m_Name.empty() ? pEmittanceMap->m_Name.c_str() : "none");
					}
				}
				// End of Code Modification - Probe Emission Diagnostics

				// Code Modification - RT Reflections Average Material Maps: Without per-hit maps the emittance was unmasked, so a
				// legacy glow material (GlowAmount, masked by the diffuse alpha) lit the whole mesh white. Scale it by the mean
				// mask; a map without a CPU copy turns the emission off, as an unresolved map does in the hit shader.
				const SEfResTexture* pEmittanceMap = pResources->GetTexture(EFTT_EMITTANCE);
				if (!GetCVars()->e_svoTI_BVH_HitMaterialMaps && GetCVars()->r_RT_Reflections_AverageMaterialMaps
					&& pEmittanceMap && !pEmittanceMap->m_Name.empty())
				{
					Vec3 mask(0.0f, 0.0f, 0.0f);
					AverageEmittanceMask(pEmittanceMap, ReadShaderFloat(*pResources, "EmittanceMapGamma", 1.0f), mask);
					record.emissiveAndSlice[0] *= mask.x;
					record.emissiveAndSlice[1] *= mask.y;
					record.emissiveAndSlice[2] *= mask.z;
				}
				// End of Code Modification - RT Reflections Average Material Maps
			}

			if (SEfResTexture* pResTexture = pResources->GetTexture(EFTT_DIFFUSE))
			{
				// Code Modification - BVH Hair Texture Coordinates: HairVS emits the diffuse slot's UVs for every hair texture.
				// Code Modification - RT Reflections Diffuse Tiling: The raster Illum pass samples every map (and the blend layer)
				// with the diffuse slot's TexMod tiling and offset, so apply it to every material, not only hair. Rotation and
				// oscillation of the TexMod remain unsupported in the hit shaders.
				{
					record.diffuseUvScaleOffset[0] = pResTexture->GetTiling(0);
					record.diffuseUvScaleOffset[1] = pResTexture->GetTiling(1);
					record.diffuseUvScaleOffset[2] = pResTexture->GetOffset(0);
					record.diffuseUvScaleOffset[3] = pResTexture->GetOffset(1);
				}
				// End of Code Modification - RT Reflections Diffuse Tiling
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
		// Code Modification - RT Reflections Blend Layer Without Maps: Without the per-hit maps, moss and dirt layers over rock still
		// change the colour the raster pass shows, so the table is gathered for the blend layer too. The renderer keeps only the
		// layer-2 diffuse and the mask from it in that mode. Code Modification - RT Reflections Vertex Colors: the same for the
		// vertex colour flag.
		if (GetCVars()->e_svoTI_BVH_HitMaterialMaps || GetCVars()->r_RT_Reflections_BlendLayer || GetCVars()->r_RT_Reflections_VertexColors)
		// End of Code Modification - RT Reflections Blend Layer Without Maps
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
			// Code Modification - RT Reflections Blend Layer: Illum BLENDLAYER lerps a second diffuse/normal/gloss layer by
			// pow(vertex alpha x mask x (1 + BlendFactor), BlendFalloff). Carry its slots and constants so reflected hits match.
			// Slots: Custom = Diffuse2, Custom Secondary = Bump2, Decal Overlay = gloss from Bump2's alpha, Opacity = blend mask.
			if (!bHidden && HasShaderGenerationBit(*pShader, "%BLENDLAYER"))
			{
				maps.blendMaps = Vec4i(textureIdForSlot(EFTT_CUSTOM), textureIdForSlot(EFTT_CUSTOM_SECONDARY),
					textureIdForSlot(EFTT_DECAL_OVERLAY), textureIdForSlot(EFTT_OPACITY));
				// Without a mask texture the raster blend factor has no defined source here; keep the base layer only.
				if (maps.blendMaps.w > 0)
				{
					maps.blendParams = Vec4(ReadShaderFloat(*pResources, "BlendFactor", 8.0f), ReadShaderFloat(*pResources, "BlendFalloff", 32.0f),
						ReadShaderFloat(*pResources, "BlendLayer2Specular", 0.04f), 0.0f);
					maps.blendTiling = Vec4(ReadShaderFloat(*pResources, "BlendLayer2Tiling", 1.0f), ReadShaderFloat(*pResources, "BlendMaskTiling", 1.0f), 0.0f, 0.0f);
				}
				else
					maps.blendMaps = Vec4i(0, 0, 0, 0);
			}
			// End of Code Modification - RT Reflections Blend Layer
			// Code Modification - RT Reflections Vertex Colors: Illum multiplies the albedo by the vertex colour (CommonZPass.cfi,
			// %VERTCOLORS). The Vegetation shader uses that stream for bending and baked occlusion instead, so it is left out.
			// blendTiling.z is a spare field; set after the blend layer block, which rewrites blendTiling.
			if (!bHidden && HasShaderGenerationBit(*pShader, "%VERTCOLORS") && !HasShaderGenerationBit(*pShader, "%TEMP_VEGETATION")
				&& stricmp(pShader->GetName(), "Illum") == 0)
				maps.blendTiling.z = 1.0f;
			// End of Code Modification - RT Reflections Vertex Colors
			// Code Modification - RT Reflections Vegetation Translucency: The Vegetation shader lights leaves and grass from behind
			// with saturate(Transmittance Multiplier) x Transmittance Color (Vegetation.cfx); the reflected hit gets the same tint.
			// Only alpha-tested cards: the ray query takes the sun-side shadow for those alone, so both backends agree. The leaves
			// opacity texture that also scales the raster translucency per texel is not sampled here.
			if (!bHidden && pResources->IsAlphaTested()
				&& (HasShaderGenerationBit(*pShader, "%LEAVES") || HasShaderGenerationBit(*pShader, "%GRASS")))
			{
				const Vec3 color = ReadShaderColor(*pResources, "TransmittanceColor", Vec3(1.0f, 1.0f, 0.6f));
				const float multiplier = clamp_tpl(ReadShaderFloat(*pResources, "BackDiffuseMultiplier", 1.0f), 0.0f, 1.0f);
				maps.transmittance = Vec4(max(color.x, 0.0f) * multiplier, max(color.y, 0.0f) * multiplier, max(color.z, 0.0f) * multiplier, 0.0f);
			}
			// End of Code Modification - RT Reflections Vegetation Translucency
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

	// Code Modification - BVH Instance Cache: The loop body, unchanged, as a function of one gathered instance.
	const auto addInstance = [&](const SGatheredInstance& gathered)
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
			return;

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
		instance.flags |= gathered.category; // Code Modification - RTAO Instance Masks: Lets AO rays skip the coarse terrain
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
	};

	// With the gather cache the static block is turned into GPU records first, so its records, boxes and material tables
	// form a prefix that later frames copy while the block is reused and the packing layout is the same (pose updates and
	// appends keep every packed mesh at its offset; a mesh packed meanwhile joins at the next full gather). The characters
	// and the terrain tiles follow. Without the gather cache the list is processed in its own order, as before.
	const bool staticFirst = m_staticSegmentValid && m_characterCount + m_staticCount <= m_gathered.size();
	// Code Modification - RT Reflections Average Material Maps: Cached static records hold the material constants of the
	// settings they were built with; a change rebuilds them now instead of at the next full gather.
	const int materialMapMode = (GetCVars()->e_svoTI_BVH_HitMaterialMaps ? 1 : 0) | (GetCVars()->r_RT_Reflections_AverageMaterialMaps ? 2 : 0)
		| (GetCVars()->r_RT_Reflections_BlendLayer ? 4 : 0) // Code Modification - RT Reflections Blend Layer Without Maps: the cached table depends on it
		| (GetCVars()->r_RT_Reflections_VertexColors ? 8 : 0); // Code Modification - RT Reflections Vertex Colors: likewise
	if (materialMapMode != m_materialMapMode)
	{
		m_materialMapMode = materialMapMode;
		m_instanceCacheValid = false;
	}
	// End of Code Modification - RT Reflections Average Material Maps
	if (staticFirst)
	{
		const bool reuseRecords = !m_gatherCacheFull && m_instanceCacheValid && m_instanceCacheGeometry == m_layoutGeneration
			&& m_instanceCacheCount == m_staticCount;
		if (reuseRecords)
		{
			instances = m_cachedInstances;
			boxes = m_cachedBoxes;
			materials = m_cachedMaterials;
			textureIds = m_cachedTextureIds;
			hitMaps = m_cachedHitMaps;
			fallbackTints = m_cachedFallbackTints;
			materialTables = m_cachedMaterialTables;
		}
		else
		{
			CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::UpdateInstances Static Records"); // Code Modification - BVH CPU Profiling
			for (size_t i = m_characterCount; i < m_characterCount + m_staticCount; ++i)
				addInstance(m_gathered[i]);
			m_cachedInstances = instances;
			m_cachedBoxes = boxes;
			m_cachedMaterials = materials;
			m_cachedTextureIds = textureIds;
			m_cachedHitMaps = hitMaps;
			m_cachedFallbackTints = fallbackTints;
			m_cachedMaterialTables = materialTables;
			m_instanceCacheGeometry = m_layoutGeneration;
			m_instanceCacheCount = m_staticCount;
			m_instanceCacheValid = true;
		}
		for (size_t i = 0; i < m_characterCount; ++i)
			addInstance(m_gathered[i]);
		for (size_t i = m_characterCount + m_staticCount; i < m_gathered.size(); ++i)
			addInstance(m_gathered[i]);
	}
	else
	{
		m_instanceCacheValid = false;
		for (const SGatheredInstance& gathered : m_gathered)
			addInstance(gathered);
	}
	// End of Code Modification - BVH Instance Cache

	// Nothing moved and no material changed: the snapshot the renderer already has stays valid.
	CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::UpdateInstances Publish"); // Code Modification - BVH CPU Profiling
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
	// Code Modification - BVH CPU Cost: These arrays are the large part of the hash.
	const auto hashData = GetCVars()->e_svoTI_BVH_FastHash ? &HashBytesWide : &HashBytes;
	// End of Code Modification - BVH CPU Cost
	if (!instances.empty())
	{
		hash = hashData(hash, instances.data(), instances.size() * sizeof(SSvoBvhInstanceGpu));
		// Code Modification - BVH TLAS Refit: A pose can change bounds without touching the instance attributes.
		hash = hashData(hash, boxes.data(), boxes.size() * sizeof(SvoBvh::SBuildPrimitive));
	}
	if (!materials.empty())
		hash = hashData(hash, materials.data(), materials.size() * sizeof(SSvoBvhMaterialGpu));
	if (!textureIds.empty())
		hash = hashData(hash, textureIds.data(), textureIds.size() * sizeof(int));
	// Code Modification - BVH Hit Materials: Publish a fresh snapshot when the set of maps changes.
	if (!hitMaps.empty())
		hash = hashData(hash, hitMaps.data(), hitMaps.size() * sizeof(hitMaps[0]));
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
		// Code Modification - BVH Hardware TLAS Refit Interval: With the hardware backend the rays walk the DXR structure, which
		// the renderer builds itself; this tree only serves the software fallback, so it is rebuilt eight times less often
		// (refit in between keeps it correct). The rebuild took about 2 ms of the main thread.
		const uint32 rebuildInterval = GetCVars()->e_svoTI_BVH_Backend == 1 ? kTlasRebuildIntervalFrames * 8 : kTlasRebuildIntervalFrames;
		if (sameInstances && m_frameId - m_lastTlasBuild < rebuildInterval)
		// End of Code Modification - BVH Hardware TLAS Refit Interval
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
			CRY_PROFILE_SECTION(PROFILE_3DENGINE, "CSvoBvhScene::UpdateInstances Tlas Build"); // Code Modification - BVH CPU Profiling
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
