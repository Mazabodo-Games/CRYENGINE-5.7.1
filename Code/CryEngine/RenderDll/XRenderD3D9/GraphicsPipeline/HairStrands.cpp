// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Strand Hair Stage: Whole file is new, see HairStrands.h for the purpose.
#include "StdAfx.h"
#include "HairStrands.h"

#include "XRenderD3D9/DriverD3D.h"
#include "Common/ReverseDepth.h"
#include "Common/ShadowUtils.h"
// Code Modification - Strand Hair Scene Lighting: Probes, local lights and fog of the scene.
#include "TiledLightVolumes.h"
#include "TiledShading.h"
#include "VolumetricFog.h"
#include "Fog.h"
// End of Code Modification - Strand Hair Scene Lighting

namespace
{
// Must match [numthreads] in HairStrandsRaster.cfx.
const uint32 kHairStrandsThreadGroupSize = 64;
// Dispatches are split in rows of this many groups (D3D allows 65535 per dimension).
const uint32 kHairStrandsMaxGroupsPerRow = 16384;
// The list holds r_HairStrands_PPLLBudget fragments per pixel for a quarter of the screen: hair rarely covers more, and
// a full-screen budget would cost hundreds of MB. When it runs out, the farthest-drawn fragments are dropped.
const uint32 kHairStrandsListScreenFraction = 4;
const uint32 kHairStrandsMaxListCapacity = 1u << 24; // 256 MB at 16 bytes each

// Opacity maps: 512 texels over the hair bounds is about 1 mm per texel on a head, close to the strand spacing. Two
// maps (sun, above) of front depth + 4 density layers take 10 MB.
const uint32 kHairStrandsOpacityResolution = 512;
const uint32 kHairStrandsOpacityMaps = 2;
const uint32 kHairStrandsOpacityLayers = 4;
const float  kHairStrandsOpacityMargin = 0.02f; // m around the hair bounds
const float  kHairStrandsSimulatedMargin = 0.1f; // m more around simulated hair, which swings out of its rest bounds

// Simulation. The grid spans the hair bounds plus this margin (m) in 32 cells per axis (HairStrandsSimulate.cfx).
const uint32 kHairStrandsGridCells = 32 * 32 * 32;
const float  kHairStrandsGridMargin = 0.4f;
const float  kHairStrandsMinTimeStep = 1.0f / 240.0f;
const float  kHairStrandsMaxTimeStep = 1.0f / 30.0f; // Longer frames slow the hair down instead of exploding it
const float  kHairStrandsVelocityKeptPerSecond = 0.15f; // Air damping
const float  kHairStrandsGlobalShapeRoot = 0.5f;
const float  kHairStrandsGlobalShapeTip = 0.02f;
const float  kHairStrandsLocalShape = 0.35f;
const float  kHairStrandsGridFriction = 0.15f;
const float  kHairStrandsWindDrag = 3.0f;
const float  kHairStrandsCollisionMargin = 0.004f;
// Code Modification - Strand Hair Flowing Physics: r_HairStrands_Simulation 2. The original constants keep the hair
// stiff along its whole length and remove most of every constraint correction from the velocity, so only the tips
// swing. Here the hairstyle pull holds only the first part of the strand, the bending stiffness fades to the tip,
// the length constraint hands its correction to the velocity of the point before (follow-the-leader damping), and
// fixed sub-steps keep it stable at any frame rate.
const float  kHairStrandsFlowSubStep = 1.0f / 120.0f;
const float  kHairStrandsFlowMaxSubSteps = 4.0f;
const float  kHairStrandsFlowGlobalShape = 0.12f;      // Pull towards the hairstyle at the root, per 1/60 s
const float  kHairStrandsFlowShapedShare = 0.15f;      // Share of the strand from the root that the pull reaches
const float  kHairStrandsFlowLocalShape = 0.1f;        // Bending stiffness at the root; a quarter of it at the tip
const float  kHairStrandsFlowVelocityKept = 0.7f;      // Per second
const float  kHairStrandsFlowVelocityCorrection = 0.9f;
const float  kHairStrandsFlowGridFriction = 0.25f;
// End of Code Modification - Strand Hair Flowing Physics

// Quality tiers and LOD: share of the strands drawn per r_HairStrands_Tier, and with r_HairStrands_LOD the hair draws
// every strand of its tier while its bounds are at least this tall on screen (px), fewer below, down to the minimum.
const float  kHairStrandsTierFractions[4] = { 0.25f, 0.5f, 0.75f, 1.0f };
const float  kHairStrandsLODFullPixels = 400.0f;
const float  kHairStrandsLODMinFraction = 0.05f;
// Code Modification - Strand Hair Density LOD: Below ultra the LOD keeps a number of strands per pixel of the hair's height
// on screen instead of a share of the groom: past a few dozen strands per pixel the strands only stack on the same pixels
// (the resolve keeps the nearest layers and averages the rest), while the raster pays for every one. The strands drawn
// are widened to keep the coverage, as with the tiers. Ultra keeps the screen-height rule above.
const float  kHairStrandsLODStrandsPerPixel[3] = { 8.0f, 14.0f, 24.0f };
// Pixels are counted at this screen height at most: on a taller screen the same strands look the same (each covers more
// pixels), so the strand count, the raster and the resolve do not grow with the resolution.
const float  kHairStrandsLODReferenceHeight = 1440.0f;
// Code Modification - Strand Hair Far Simulation: Hair shorter than this on screen (px at 1440p) is simulated every other
// frame over both frames' time; the strands still follow their guides and the head every frame. Near hair is simulated
// every frame.
const float  kHairStrandsFarSimulationPixels = 160.0f;
// End of Code Modification - Strand Hair Far Simulation
// End of Code Modification - Strand Hair Density LOD
// Code Modification - Strand Hair Performance: Share of the drawn strands the opacity maps are built from. The maps
// sum the hair density over texels about as wide as the strand spacing, so an even sample of the strands, depositing
// the density of the strands left out, gives the same shadow at a fraction of the cost of the two map passes.
const float  kHairStrandsOpacityStrandFraction = 0.35f;
// End of Code Modification - Strand Hair Performance
// Code Modification - Strand Hair Resolve Speed: Most exactly sorted layers per tier (r_HairStrands_KBuffer is capped by
// it). Past ~8 layers the hair in front is nearly opaque and the tail average looks the same (mean difference about
// 1% at tier 3), while every kept layer costs scratch memory and sorting in the resolve.
// Code Modification - Strand Hair Tiled Raster: Must match HAIR_TILE and HAIR_TILE_MAX_K of HairStrandsRaster.cfx.
const uint32 kHairStrandsTileSize = 16;
const uint32 kHairStrandsTileMaxK = 8;
const uint32 kHairStrandsTiledRecordStep = 256 * 1024;
const uint32 kHairStrandsTilesPerRecord = 6; // Bin entries per record: most segments touch 1 to 4 tiles
// End of Code Modification - Strand Hair Tiled Raster
// Code Modification - Strand Hair Opaque Cull: A pixel counts as opaque below this transmittance, and fragments are
// dropped only this far (m) behind last frame's opaque depth, for the hair's movement the history does not capture.
const float  kHairStrandsCullTransmittance = 0.02f;
const float  kHairStrandsCullMargin = 0.002f;
// End of Code Modification - Strand Hair Opaque Cull
const int    kHairStrandsTierKBuffer[4] = { 4, 6, 6, 8 }; // Code Modification - Strand Hair Performance Defaults: high keeps 6 layers, ultra 8
// End of Code Modification - Strand Hair Resolve Speed

// Hair.cfx defaults: these keep the strand look identical to the card shader with an untouched hair material.
const float kHairStrandsSmoothness = 0.6f;
const float kHairStrandsReflectance = 0.045f; // Hair.cfx caps the reflectance at this
const float kHairStrandsSecondaryWidth = 1.5f;
const float kHairStrandsSecondaryShift = 0.1f;
const Vec3  kHairStrandsSecondaryColor = Vec3(0.7f, 0.7f, 0.7f);
const float kHairStrandsDiffuseWrap = 0.5f;

void SetDispatchRows(CComputeRenderPass& pass, uint32 threadCount)
{
	const uint32 groups = max(1u, (threadCount + kHairStrandsThreadGroupSize - 1) / kHairStrandsThreadGroupSize);
	pass.SetDispatchSize(min(groups, kHairStrandsMaxGroupsPerRow), (groups + kHairStrandsMaxGroupsPerRow - 1) / kHairStrandsMaxGroupsPerRow, 1);
}

}

CHairStrandsStage::CHairStrandsStage(CGraphicsPipeline& graphicsPipeline)
	: CGraphicsPipelineStage(graphicsPipeline)
	, m_passResolve(&graphicsPipeline)
	, m_passDepth(&graphicsPipeline)
	, m_passSceneShadow(&graphicsPipeline)
	, m_passComposite(&graphicsPipeline) // Code Modification - Strand Hair Tiled Raster
{
}

CHairStrandsStage::~CHairStrandsStage()
{
	Destroy();
}

void CHairStrandsStage::Init()
{
	// Everything is created on the first frame that draws hair, so a disabled stage allocates nothing.
}

void CHairStrandsStage::Destroy()
{
	m_pPassClear.reset();
	m_pPassOpacityClear.reset();
	m_instancePasses.clear();
	// Code Modification - Strand Hair Simulation Single Dispatch
	m_simulationBatches.clear();
	m_batchDummyPositions.Release();
	m_batchDummyPrevious.Release();
	// End of Code Modification - Strand Hair Simulation Single Dispatch
	m_clearConstants.Clear();
	m_opacityClearConstants.Clear();
	m_gpuAssets.clear();
	m_instances.clear();
	m_listHeads.Release();
	m_listCounter.Release();
	m_listNodes.Release();
	m_opacityFront.Release();
	m_opacityLayers.Release();
	m_opacityUnused.Release();
	m_listWidth = m_listHeight = m_listCapacity = 0;
	m_preparedFrame = m_opacityFrame = -1;
	m_bInstancesReady = false;
	m_simulations.clear();
	// Code Modification - Strand Hair Stage Resources: The skinning, the resolved depth and the motion history.
	m_skins.clear();
	m_skinJointSets.clear(); // Code Modification - Strand Hair Skinned Bounds
	SAFE_RELEASE(m_pHairDepth);
	// End of Code Modification - Strand Hair Stage Resources
	// Code Modification - Strand Hair Strand Motion
	m_motionHistory.clear();
	SAFE_RELEASE(m_pHairMotion);
	// Code Modification - Strand Hair Opaque Cull
	m_cullFrame = -100;
	// End of Code Modification - Strand Hair Opaque Cull
	m_bMotion = false;
	// End of Code Modification - Strand Hair Strand Motion
	// Code Modification - Strand Hair Tiled Raster
	m_pPassTiledClear.reset();
	m_pPassTiledOffset.reset();
	m_pPassTiledScatter.reset();
	m_pPassTiles.reset();
	m_tiledRecords.Release();
	m_tiledCounters.Release();
	m_tileData.Release();
	m_tileBins.Release();
	m_tiledRecordCapacity = m_tiledBufferRecords = m_tileCount = m_tiledSegments = 0;
	SAFE_RELEASE(m_pHairColor);
	SAFE_RELEASE(m_pHairFogDepth);
	// End of Code Modification - Strand Hair Tiled Raster
	// System shaders ignore Release(); the renderer frees them on shutdown (see GetShaders).
	m_pRasterShader = nullptr;
	m_pResolveShader = nullptr;
	m_pSimulateShader = nullptr;
}

// Code Modification - Strand Hair Shader Release: Whole function is new.
void CHairStrandsStage::GetShaders(std::vector<CShader*>& shaders) const
{
	for (CShader* pShader : { m_pRasterShader, m_pResolveShader, m_pSimulateShader })
	{
		if (pShader && std::find(shaders.begin(), shaders.end(), pShader) == shaders.end())
			shaders.push_back(pShader);
	}
}
// End of Code Modification - Strand Hair Shader Release

void CHairStrandsStage::OnCVarsChanged(const CCVarUpdateRecorder& cvarUpdater)
{
	// Code Modification - Strand Hair Toggle Memory: Switching the hair off no longer frees the stage. Freeing everything
	// and creating it all again on the next frame with hair (lists, assets, skins, records) briefly held both sets in
	// video memory; with 4 characters near the end of 12 GB the next hair dispatch hung the device (DXGI device hung).
	// While off, the stage runs no work and only keeps its buffers; they are freed on shutdown (D3DRenderThread) and
	// per instance when the hair is gone.
	if (CRendererCVars::CV_r_HairStrands <= 0)
		return;
	// End of Code Modification - Strand Hair Toggle Memory
	if (CRendererCVars::CV_r_HairStrands_Simulation <= 0)
		m_simulations.clear();
	else if (CRendererCVars::CV_r_HairStrands_Shadows <= 0 && CRendererCVars::CV_r_HairStrands_AO <= 0)
	{
		m_opacityFront.Release();
		m_opacityLayers.Release();
	}
}

bool CHairStrandsStage::PrepareListBuffers(uint32 width, uint32 height)
{
	const uint32 budget = uint32(crymath::clamp(CRendererCVars::CV_r_HairStrands_PPLLBudget, 1, 32));
	const uint32 capacity = min(kHairStrandsMaxListCapacity, max(1u, budget * width * height / kHairStrandsListScreenFraction));
	if (m_listWidth == width && m_listHeight == height && m_listCapacity == capacity && m_listNodes.IsAvailable())
		return true;

	m_listHeads.Release();
	m_listCounter.Release();
	m_listNodes.Release();
	const uint32 typedFlags = CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS;
	m_listHeads.Create(width * height, sizeof(uint32), DXGI_FORMAT_R32_UINT, typedFlags, nullptr);
	m_listCounter.Create(1, sizeof(uint32), DXGI_FORMAT_R32_UINT, typedFlags, nullptr);
	m_listNodes.Create(capacity, 4 * sizeof(uint32), DXGI_FORMAT_UNKNOWN, CDeviceObjectFactory::USAGE_STRUCTURED | typedFlags, nullptr);
	if (!m_listHeads.IsAvailable() || !m_listCounter.IsAvailable() || !m_listNodes.IsAvailable())
	{
		m_listWidth = m_listHeight = m_listCapacity = 0;
		return false;
	}
	m_listWidth = width;
	m_listHeight = height;
	m_listCapacity = capacity;
	// Code Modification - Strand Hair List Reset: The per-frame clear covers only the hair rectangle, so heads outside it
	// would keep whatever the new memory held (after hair is switched off and on, old lists that the resolve walked up to
	// its fragment cap on every pixel, long enough for the driver to reset the device).
	m_bClearAllHeads = true;
	// End of Code Modification - Strand Hair List Reset
	return true;
}

bool CHairStrandsStage::PrepareOpacityBuffers()
{
	if (m_opacityFront.IsAvailable() && m_opacityLayers.IsAvailable())
		return true;
	const uint32 texels = kHairStrandsOpacityResolution * kHairStrandsOpacityResolution * kHairStrandsOpacityMaps;
	const uint32 typedFlags = CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS;
	m_opacityFront.Create(texels, sizeof(uint32), DXGI_FORMAT_R32_UINT, typedFlags, nullptr);
	m_opacityLayers.Create(texels * kHairStrandsOpacityLayers, sizeof(uint32), DXGI_FORMAT_R32_UINT, typedFlags, nullptr);
	return m_opacityFront.IsAvailable() && m_opacityLayers.IsAvailable();
}

CHairStrandsStage::SGpuAsset* CHairStrandsStage::GetGpuAsset(const std::shared_ptr<const HairStrands::SAsset>& pAsset)
{
	auto it = m_gpuAssets.find(pAsset.get());
	if (it != m_gpuAssets.end())
		return it->second.get();

	std::unique_ptr<SGpuAsset> pGpu(new SGpuAsset());
	pGpu->pAsset = pAsset;
	const uint32 flags = CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE;
	pGpu->points.Create(pAsset->points.size(), sizeof(HairStrands::SGpuPoint), DXGI_FORMAT_UNKNOWN, flags, pAsset->points.data());
	pGpu->shades.Create(pAsset->shades.size(), sizeof(HairStrands::SGpuPointShade), DXGI_FORMAT_UNKNOWN, flags, pAsset->shades.data());
	pGpu->segments.Create(pAsset->segments.size(), sizeof(uint32), DXGI_FORMAT_UNKNOWN, flags, pAsset->segments.data());
	pGpu->segmentCount = uint32(pAsset->segments.size());
	if (!pGpu->points.IsAvailable() || !pGpu->shades.IsAvailable() || !pGpu->segments.IsAvailable())
		return nullptr;
	SGpuAsset* pResult = pGpu.get();
	m_gpuAssets[pAsset.get()] = std::move(pGpu);
	return pResult;
}

bool CHairStrandsStage::RunCompute(CComputeRenderPass& pass)
{
	CDeviceCommandListRef commandList = GetDeviceObjectFactory().GetCoreCommandList();
	pass.PrepareResourcesForUse(commandList);
	if (!pass.IsReadyToDispatch())
		return false;
	// Code Modification - DX12 Device Removal Diagnostics: Names the dispatch in a hang report (only with -dx12dred).
	commandList.GetGraphicsInterface()->SetProfilerMarker(pass.GetLabel());
	// End of Code Modification - DX12 Device Removal Diagnostics
	pass.Execute(commandList);
	return true;
}

bool CHairStrandsStage::PrepareFrame()
{
	// The shadow passes and the main passes of a frame share the instances and their constants.
	const int frameId = gRenDev->GetRenderFrameID();
	if (m_preparedFrame == frameId)
		return m_bInstancesReady;
	m_preparedFrame = frameId;
	m_bInstancesReady = false;

	if (!HairStrands::GetRenderSnapshot(m_instances))
		return false;

	if (!m_pRasterShader)
	{
		m_pRasterShader = gcpRendD3D.m_cEF.mfForName("HairStrandsRaster", EF_SYSTEM, 0, 0);
		m_pResolveShader = gcpRendD3D.m_cEF.mfForName("HairStrands", EF_SYSTEM, 0, 0);
		m_pSimulateShader = gcpRendD3D.m_cEF.mfForName("HairStrandsSimulate", EF_SYSTEM, 0, 0);
		m_pPassClear.reset(new CComputeRenderPass(&m_graphicsPipeline));
		m_pPassClear->SetLabel("HAIR_STRANDS_CLEAR");
		m_pPassOpacityClear.reset(new CComputeRenderPass(&m_graphicsPipeline));
		m_pPassOpacityClear->SetLabel("HAIR_STRANDS_OPACITY_CLEAR");
	}
	// Code Modification - Strand Hair Tiled Raster
	if (!m_pPassTiles)
	{
		m_pPassTiledClear.reset(new CComputeRenderPass(&m_graphicsPipeline));
		m_pPassTiledClear->SetLabel("HAIR_STRANDS_TILED_CLEAR");
		m_pPassTiledOffset.reset(new CComputeRenderPass(&m_graphicsPipeline));
		m_pPassTiledOffset->SetLabel("HAIR_STRANDS_TILED_OFFSET");
		m_pPassTiledScatter.reset(new CComputeRenderPass(&m_graphicsPipeline));
		m_pPassTiledScatter->SetLabel("HAIR_STRANDS_TILED_SCATTER");
		m_pPassTiles.reset(new CComputeRenderPass(&m_graphicsPipeline));
		m_pPassTiles->SetLabel("HAIR_STRANDS_TILES");
	}
	// End of Code Modification - Strand Hair Tiled Raster
	if (!m_pRasterShader || !m_pResolveShader)
		return false;

	CTexture* pHDRTarget = m_graphicsPipelineResources.m_pTexHDRTarget;
	const uint32 width = pHDRTarget->GetWidth();
	const uint32 height = pHDRTarget->GetHeight();
	if (!PrepareListBuffers(width, height))
		return false;

	// Code Modification - Strand Hair Skinned Bounds: Joint sets of bindings no instance holds any more.
	for (auto it = m_skinJointSets.begin(); it != m_skinJointSets.end();)
	{
		if (it->second.pBindings.use_count() <= 1)
			it = m_skinJointSets.erase(it);
		else
			++it;
	}
	// End of Code Modification - Strand Hair Skinned Bounds
	// Assets no instance used for a while are released.
	for (auto it = m_gpuAssets.begin(); it != m_gpuAssets.end();)
	{
		if (frameId - it->second->lastUsedFrame > 100 && it->second->pAsset.use_count() == 1)
			it = m_gpuAssets.erase(it);
		else
			++it;
	}

	static const char* const s_opacityLabels[eOpacityPass_Count] = { "HAIR_STRANDS_SUN_DEPTH", "HAIR_STRANDS_SUN_DENSITY", "HAIR_STRANDS_SKY_DEPTH", "HAIR_STRANDS_SKY_DENSITY" };
	while (m_instancePasses.size() < m_instances.size())
	{
		std::unique_ptr<SInstancePass> pInstancePass(new SInstancePass());
		pInstancePass->pPass.reset(new CComputeRenderPass(&m_graphicsPipeline));
		pInstancePass->pPass->SetLabel("HAIR_STRANDS_RASTER");
		// Code Modification - Strand Hair Tiled Raster
		pInstancePass->pBinPass.reset(new CComputeRenderPass(&m_graphicsPipeline));
		pInstancePass->pBinPass->SetLabel("HAIR_STRANDS_BIN");
		// End of Code Modification - Strand Hair Tiled Raster
		for (int i = 0; i < eOpacityPass_Count; ++i)
		{
			pInstancePass->pOpacityPasses[i].reset(new CComputeRenderPass(&m_graphicsPipeline));
			pInstancePass->pOpacityPasses[i]->SetLabel(s_opacityLabels[i]);
		}
		m_instancePasses.push_back(std::move(pInstancePass));
	}

	bool bAny = false;
	for (size_t i = 0; i < m_instancePasses.size(); ++i)
	{
		SGpuAsset* pGpu = i < m_instances.size() ? GetGpuAsset(m_instances[i].pAsset) : nullptr;
		if (pGpu && pGpu->segmentCount == 0)
			pGpu = nullptr;
		if (pGpu)
		{
			pGpu->lastUsedFrame = frameId;
			bAny = true;
		}
		m_instancePasses[i]->pGpu = pGpu;
		m_instancePasses[i]->pDrawPoints = pGpu ? &pGpu->points : nullptr;
		m_instancePasses[i]->bWorldSpace = false;
		m_instancePasses[i]->pHistoryPoints = nullptr; // Code Modification - Strand Hair Motion History
		// Code Modification - Strand Hair Opaque Cull
		m_instancePasses[i]->pCullHistoryPoints = nullptr;
		m_instancePasses[i]->cullHistorySegments = 0;
		// End of Code Modification - Strand Hair Opaque Cull
	}
	if (!bAny)
		return false;

	SkinInstances(); // Code Modification - Strand Hair Skin Binding
	UpdateDrawCounts(width, height); // Code Modification - Strand Hair Simulation Draw Counts: the simulation follows only the strands drawn
	Simulate();
	UpdateInstanceConstants(width, height);
	m_bInstancesReady = true;
	return true;
}

// Code Modification - Strand Hair Screen Rect: The screen rectangle that holds all the hair, from the bounds of every instance
// (plus the swing of simulated hair). The full-screen resolve and depth passes are clipped to it: hair at a distance covers a
// small part of the screen, and the passes cost per pixel. False when the hair spans the near plane: the whole screen then.
bool CHairStrandsStage::GetHairScreenRect(uint32 width, uint32 height, D3DRectangle& rect) const
{
	const CCamera& camera = RenderView()->GetCamera(CCamera::eEye_Left);
	const Matrix34& cameraMatrix = camera.GetMatrix();
	const Vec3 position = camera.GetPosition();
	const Vec3 right = cameraMatrix.GetColumn0().GetNormalized();
	const Vec3 forward = cameraMatrix.GetColumn1().GetNormalized();
	const Vec3 up = cameraMatrix.GetColumn2().GetNormalized();
	const float tanHalfY = tanf(0.5f * camera.GetFov());
	const float tanHalfX = tanHalfY * float(width) / float(height);
	const float kMargin = 0.15f; // m on top of the simulated swing: hair that flows past its rest bounds
	Vec2 lo(1e9f, 1e9f), hi(-1e9f, -1e9f);
	bool bAny = false;
	for (size_t i = 0; i < m_instances.size() && i < m_instancePasses.size(); ++i)
	{
		if (!m_instancePasses[i]->pGpu)
			continue;
		AABB bounds = GetInstanceBounds(m_instances[i]); // Code Modification - Strand Hair Skinned Bounds
		bounds.Expand(Vec3(kHairStrandsSimulatedMargin + kMargin));
		for (int c = 0; c < 8; ++c)
		{
			const Vec3 corner((c & 1) ? bounds.max.x : bounds.min.x, (c & 2) ? bounds.max.y : bounds.min.y, (c & 4) ? bounds.max.z : bounds.min.z);
			const Vec3 d = corner - position;
			const float z = d.Dot(forward);
			if (z <= camera.GetNearPlane())
				return false;
			const Vec2 ndc(d.Dot(right) / (z * tanHalfX), d.Dot(up) / (z * tanHalfY));
			lo.x = min(lo.x, ndc.x); lo.y = min(lo.y, ndc.y);
			hi.x = max(hi.x, ndc.x); hi.y = max(hi.y, ndc.y);
		}
		bAny = true;
	}
	if (!bAny)
		return false;
	// NDC to pixels (y down), one pixel of slack, clamped to the target.
	rect.left = LONG(crymath::clamp((lo.x * 0.5f + 0.5f) * float(width) - 1.0f, 0.0f, float(width)));
	rect.right = LONG(crymath::clamp((hi.x * 0.5f + 0.5f) * float(width) + 2.0f, 0.0f, float(width)));
	rect.top = LONG(crymath::clamp((0.5f - hi.y * 0.5f) * float(height) - 1.0f, 0.0f, float(height)));
	rect.bottom = LONG(crymath::clamp((0.5f - lo.y * 0.5f) * float(height) + 2.0f, 0.0f, float(height)));
	return true;
}
// End of Code Modification - Strand Hair Screen Rect

// Code Modification - Strand Hair Simulation Draw Counts: The strands drawn this frame, worked out before the simulation so
// it moves only the points that are drawn.
void CHairStrandsStage::UpdateDrawCounts(uint32 width, uint32 height)
{
	const CCamera& camera = RenderView()->GetCamera(CCamera::eEye_Left);
	const Vec3 forward = camera.GetMatrix().GetColumn1().GetNormalized();
	const float tanHalfY = tanf(0.5f * camera.GetFov());
	for (size_t i = 0; i < m_instances.size() && i < m_instancePasses.size(); ++i)
	{
		SInstancePass& instancePass = *m_instancePasses[i];
		if (!instancePass.pGpu)
			continue;
		const HairStrands::SInstanceSnapshot& instance = m_instances[i];
		instancePass.screenPixels = 1e9f; // Code Modification - Strand Hair Far Simulation: near unless the LOD measures it

		// Strands drawn: the tier's share, then fewer with the LOD as the hair gets small on screen. Each strand drawn
		// stands for 1 / fraction strands, so it is that much wider and the hair keeps its coverage and shadow.
		const HairStrands::SAsset& asset = *instance.pAsset;
		float fraction = kHairStrandsTierFractions[crymath::clamp(CRendererCVars::CV_r_HairStrands_Tier, 0, 3)];
		if (CRendererCVars::CV_r_HairStrands_LOD > 0)
		{
			const AABB worldBounds = GetInstanceBounds(instance); // Code Modification - Strand Hair Skinned Bounds
			const float distance = max((worldBounds.GetCenter() - camera.GetPosition()).Dot(forward), camera.GetNearPlane());
			const float screenPixels = worldBounds.GetRadius() * 2.0f * float(height) / (2.0f * tanHalfY * distance);
			instancePass.screenPixels = screenPixels * min(1.0f, kHairStrandsLODReferenceHeight / float(height)); // Code Modification - Strand Hair Far Simulation
			// Code Modification - Strand Hair Density LOD
			const int tier = crymath::clamp(CRendererCVars::CV_r_HairStrands_Tier, 0, 3);
			if (tier < 3)
			{
				const float referencePixels = screenPixels * min(1.0f, kHairStrandsLODReferenceHeight / float(height));
				const float densityFraction = kHairStrandsLODStrandsPerPixel[tier] * referencePixels / float(max<size_t>(asset.segmentEnds.size(), 1));
				fraction = crymath::clamp(densityFraction, kHairStrandsLODMinFraction * fraction, fraction);
			}
			else
			// End of Code Modification - Strand Hair Density LOD
			fraction *= crymath::clamp(screenPixels / kHairStrandsLODFullPixels, kHairStrandsLODMinFraction, 1.0f);
		}
		const uint32 strandCount = uint32(asset.segmentEnds.size());
		const uint32 strandsDrawn = crymath::clamp(uint32(ceilf(fraction * float(strandCount))), 1u, strandCount);
		instancePass.drawSegmentCount = asset.segmentEnds[strandsDrawn - 1];
		instancePass.widthScale = float(strandCount) / float(strandsDrawn);
		// Code Modification - Strand Hair Performance
		const uint32 opacityStrands = max(1u, uint32(ceilf(kHairStrandsOpacityStrandFraction * float(strandsDrawn))));
		instancePass.opacitySegmentCount = asset.segmentEnds[opacityStrands - 1];
		instancePass.opacityDensityScale = float(strandsDrawn) / float(opacityStrands);
		// End of Code Modification - Strand Hair Performance
	}
}
// End of Code Modification - Strand Hair Simulation Draw Counts

void CHairStrandsStage::UpdateInstanceConstants(uint32 width, uint32 height)
{
	const CCamera& camera = RenderView()->GetCamera(CCamera::eEye_Left);
	const Matrix34& cameraMatrix = camera.GetMatrix();
	const Vec3 right = cameraMatrix.GetColumn0().GetNormalized();
	const Vec3 forward = cameraMatrix.GetColumn1().GetNormalized();
	const Vec3 up = cameraMatrix.GetColumn2().GetNormalized();
	const float tanHalfY = tanf(0.5f * camera.GetFov());
	const float tanHalfX = tanHalfY * float(width) / float(height);
	const SRenderViewShaderConstants& viewConstants = RenderView()->GetShaderConstants();
	const Vec3 sunDirection = viewConstants.pSunDirection.GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));

	// Code Modification - Strand Hair Screen Rect: The lists are cleared, filled and resolved only inside it.
	m_bHairRect = GetHairScreenRect(width, height, m_hairRect);
	if (!m_bHairRect)
	{
		m_hairRect.left = 0;
		m_hairRect.top = 0;
		m_hairRect.right = LONG(width);
		m_hairRect.bottom = LONG(height);
	}
	const Vec4 screenRect(float(m_hairRect.left), float(m_hairRect.top), float(m_hairRect.right), float(m_hairRect.bottom));
	// End of Code Modification - Strand Hair Screen Rect
	// Code Modification - Strand Hair Tiled Raster: The records hold every segment drawn this frame (the capacity only
	// grows, in steps, so the buffers are not remade every frame); the bins hold a few tiles per record.
	m_tiledSegments = 0;
	for (const std::unique_ptr<SInstancePass>& pInstancePass : m_instancePasses)
	{
		if (pInstancePass->pGpu)
			m_tiledSegments += pInstancePass->drawSegmentCount;
	}
	if (m_tiledSegments > m_tiledRecordCapacity)
		m_tiledRecordCapacity = (m_tiledSegments + kHairStrandsTiledRecordStep - 1) / kHairStrandsTiledRecordStep * kHairStrandsTiledRecordStep;
	const uint32 tilesPerRow = (width + kHairStrandsTileSize - 1) / kHairStrandsTileSize;
	const uint32 firstTileX = uint32(m_hairRect.left) / kHairStrandsTileSize;
	const uint32 firstTileY = uint32(m_hairRect.top) / kHairStrandsTileSize;
	const uint32 tilesAcross = (uint32(max(m_hairRect.right, m_hairRect.left)) + kHairStrandsTileSize - 1) / kHairStrandsTileSize - firstTileX;
	const uint32 tilesDown = (uint32(max(m_hairRect.bottom, m_hairRect.top)) + kHairStrandsTileSize - 1) / kHairStrandsTileSize - firstTileY;
	const int tiledK = min(min(crymath::clamp(CRendererCVars::CV_r_HairStrands_KBuffer, 1, 16), kHairStrandsTierKBuffer[crymath::clamp(CRendererCVars::CV_r_HairStrands_Tier, 0, 3)]), int(kHairStrandsTileMaxK));
	const Vec4 tiledParams(float(tilesPerRow), float(m_tiledRecordCapacity), float(m_tiledRecordCapacity * kHairStrandsTilesPerRecord), float(tiledK));
	const Vec4 tiledRectParams = Vec4(float(firstTileX), float(firstTileY), float(tilesAcross), float(tilesDown));
	// End of Code Modification - Strand Hair Tiled Raster
	const bool bShadows = CRendererCVars::CV_r_HairStrands_Shadows > 0;
	// The low tier draws no ambient occlusion map.
	const bool bAmbientOcclusion = CRendererCVars::CV_r_HairStrands_AO > 0 && CRendererCVars::CV_r_HairStrands_Tier > 0;
	// Code Modification - Strand Hair Local Lighting: Only when the tiled shading built this frame's light lists.
	const bool bTiledLights = HasTiledLights();
	const bool bProbes = bTiledLights && CRendererCVars::CV_r_HairStrands_Probes > 0;
	const bool bLocalLights = bTiledLights && CRendererCVars::CV_r_HairStrands_LocalLights > 0;
	// End of Code Modification - Strand Hair Local Lighting

	// Code Modification - Strand Hair Strand Motion: The motion goes with the hair depth into the object velocity target,
	// so it is only stored while that target exists at the render size, and, like the motion of meshes (RenderView.cpp,
	// the motion blur pass of moving objects), only with r_MotionVectors: otherwise the hair moves with the camera only.
	CTexture* pVelocityTarget = m_graphicsPipelineResources.m_pTexVelocityObjects[0];
	m_bMotion = CRenderer::CV_r_MotionVectors != 0 && CTexture::IsTextureExist(pVelocityTarget) &&
	            pVelocityTarget->GetWidth() == int(width) && pVelocityTarget->GetHeight() == int(height);
	const int frameId = gRenDev->GetRenderFrameID();
	const Matrix44A previousViewProj = RenderView()->GetViewInfo(CCamera::eEye_Left).prevCameraProjMatrix.GetTransposed();
	// End of Code Modification - Strand Hair Strand Motion

	// Opacity map frames, shared by all instances: [0] looks along the sunlight, [1] looks down. Both fit the hair of
	// every instance, so one map shadows the hair of one character onto another.
	Vec4 opacityAxisX[2], opacityAxisY[2], opacityAxisZ[2];
	float texelsPerMeter = 0.0f;
	{
		AABB bounds(AABB::RESET);
		for (size_t i = 0; i < m_instances.size(); ++i)
		{
			if (!m_instancePasses[i]->pGpu)
				continue;
			AABB instanceBounds = GetInstanceBounds(m_instances[i]); // Code Modification - Strand Hair Skinned Bounds
			if (m_instancePasses[i]->bWorldSpace)
				instanceBounds.Expand(Vec3(kHairStrandsSimulatedMargin));
			bounds.Add(instanceBounds);
		}
		bounds.Expand(Vec3(kHairStrandsOpacityMargin));

		const Vec3 viewDirections[2] = { -sunDirection, Vec3(0.0f, 0.0f, -1.0f) };
		for (int map = 0; map < 2; ++map)
		{
			const Vec3 axisZ = viewDirections[map];
			const Vec3 axisX = axisZ.GetOrthogonal().GetNormalized();
			const Vec3 axisY = axisZ.Cross(axisX).GetNormalized();
			Vec3 lo(FLT_MAX), hi(-FLT_MAX);
			for (int corner = 0; corner < 8; ++corner)
			{
				const Vec3 p((corner & 1) ? bounds.max.x : bounds.min.x, (corner & 2) ? bounds.max.y : bounds.min.y, (corner & 4) ? bounds.max.z : bounds.min.z);
				const Vec3 projected(axisX.Dot(p), axisY.Dot(p), axisZ.Dot(p));
				lo.CheckMin(projected);
				hi.CheckMax(projected);
			}
			// Square texels with one empty texel on each side, so bilinear lookups at the border read empty hair.
			const float extent = max(max(hi.x - lo.x, hi.y - lo.y), 0.01f);
			const float scale = float(kHairStrandsOpacityResolution - 2) / extent;
			if (map == 0)
				texelsPerMeter = scale;
			opacityAxisX[map] = Vec4(axisX * scale, 1.0f - lo.x * scale);
			opacityAxisY[map] = Vec4(axisY * scale, 1.0f - lo.y * scale);
			opacityAxisZ[map] = Vec4(axisZ, -lo.z);
		}
	}

	// Sun cascades as the forward shadows sample them.
	Vec4 cascadeTexGen[16];
	Vec4 cascadeDepthBias(ZERO), cascadeInvFar(ZERO);
	uint32 cascadeMask = 0;
	memset(cascadeTexGen, 0, sizeof(cascadeTexGen));
	for (CTexture*& pCascade : m_pCascades)
		pCascade = CRendererResources::s_ptexFarPlane;
	if (bShadows)
	{
		CShadowUtils::SShadowCascadesSamplingInfo samplingInfo;
		CShadowUtils::SShadowCascades cascades;
		CShadowUtils::GetShadowCascadesSamplingInfo(samplingInfo, RenderView());
		CShadowUtils::GetShadowCascades(cascades, RenderView());
		cascadeMask = alias_cast<uint32>(samplingInfo.kernelRadius.z) & 0xF;
		for (int c = 0; c < 4; ++c)
		{
			memcpy(&cascadeTexGen[c * 4], samplingInfo.shadowTexGen[c].GetData(), sizeof(Vec4) * 4);
			if (cascades.pShadowMap[c])
				m_pCascades[c] = cascades.pShadowMap[c];
		}
		cascadeDepthBias = samplingInfo.depthTestBias;
		cascadeInvFar = samplingInfo.oneDivFarDist;
	}

	// Code Modification - Strand Hair Soft Sun Shadows: With the soft sun shadows (r_ShadowsSunMode 1, and 2, whose traced
	// mask holds no hair and which uses the same soft cascades outside its range) the hair receives and casts the same
	// contact-hardening shadow as the scene: same sun angle (Time of Day shadow jittering), same per-cascade penumbra scale
	// and search radius as CShadowMaskStage. Mode 0 leaves every value at 0, and the shaders take the original filters.
	Vec4 cascadePenumbra(ZERO), cascadeSearch(ZERO), softShadow(ZERO);
	if (bShadows && CRendererCVars::CV_r_ShadowsSunMode >= 1)
	{
		static const float kMaxRadiusTexels[] = { 4.0f, 8.0f, 16.0f, 24.0f }; // Low, Medium, High, VeryHigh, as the scene
		const int quality = clamp_tpl(int(gcpRendD3D->m_cEF.m_ShaderProfiles[eST_Shadow].GetShaderQuality()), 0, 3);
		const float sunAngleDegrees = 0.53f * max(gcpRendD3D->GetShadowJittering(), 0.0f) / 2.5f;
		const float tanHalfAngle = tan_tpl(DEG2RAD(clamp_tpl(sunAngleDegrees, 0.0f, 5.0f)) * 0.5f);
		float nearestTexelMetres = 0.0f;
		const auto& frustums = RenderView()->GetShadowFrustumsByType(CRenderView::eShadowFrustumRenderType_SunDynamic);
		for (int c = 0; c < min(int(frustums.size()), 4); ++c)
		{
			const ShadowMapFrustum* pFrustum = frustums[c] ? frustums[c]->pFrustum.get() : nullptr;
			if (!pFrustum || !pFrustum->pDepthTex)
				continue;
			const float tanHalfFov = tan_tpl(DEG2RAD(pFrustum->fFOV) * 0.5f);
			const float apexDistance = max(pFrustum->vLightSrcRelPos.GetLength(), 1.0f);
			const float footprint = max(2.0f * tanHalfFov * apexDistance, 0.001f);
			float cropScale = 1.0f;
			if (pFrustum->m_eFrustumType == ShadowMapFrustum::e_GsmDynamicDistance && pFrustum->shadowCascade.GetDim().x > 0.0f)
				cropScale = float(pFrustum->pDepthTex->GetWidth()) / pFrustum->shadowCascade.GetDim().x;
			const float texel = 1.0f / float(max(pFrustum->pDepthTex->GetWidth(), 1));
			cascadePenumbra[c] = max((pFrustum->fFarDist - pFrustum->fNearDist) * tanHalfAngle / (footprint * cropScale), 1e-6f);
			cascadeSearch[c] = kMaxRadiusTexels[quality] * texel;
			if (nearestTexelMetres == 0.0f)
				nearestTexelMetres = texel * footprint * cropScale;
		}
		// The hair shadow on the scene comes from the opacity map (about 1 mm per texel): its penumbra grows with the
		// hair-receiver gap like the cascades, and is never sharper than the scene's own smallest penumbra (0.75 texel of
		// the nearest cascade), so the hair shadow on the face matches the body's shadows.
		const float penumbraTexelsPerMetre = tanHalfAngle * texelsPerMeter;
		const float minTexels = max(0.75f, 0.75f * nearestTexelMetres * texelsPerMeter);
		const float searchTexels = clamp_tpl(0.5f * penumbraTexelsPerMetre, minTexels, max(minTexels, kMaxRadiusTexels[quality]));
		softShadow = Vec4(1.0f, penumbraTexelsPerMetre, minTexels, searchTexels);
	}
	// End of Code Modification - Strand Hair Soft Sun Shadows

	// Code Modification - Strand Hair Opaque Cull: Last frame's cull depth is used only when the resolve wrote it in the
	// previous frame at this size; a hair instance also needs last frame's points to place its fragments there.
	const bool bCullWanted = UseOpaqueCull();
	const bool bCullValid = bCullWanted && m_cullFrame == frameId - 1 && m_cullWidth == width && m_cullHeight == height && HasCullDepth(width, height);
	const Vec4 cullRect(float(m_cullRect.left), float(m_cullRect.top), float(m_cullRect.right), float(m_cullRect.bottom));
	// End of Code Modification - Strand Hair Opaque Cull

	for (size_t i = 0; i < m_instances.size(); ++i)
	{
		SInstancePass& instancePass = *m_instancePasses[i];
		if (!instancePass.pGpu)
			continue;
		const HairStrands::SInstanceSnapshot& instance = m_instances[i];

		const float opacityDensityScale = instancePass.opacityDensityScale; // Code Modification - Strand Hair Simulation Draw Counts: set by UpdateDrawCounts

		SRasterConstants& constants = *instancePass.constants.operator->();
		// Simulated points are already in world space.
		const Matrix34 objectToWorld = instancePass.bWorldSpace ? Matrix34(IDENTITY) : Matrix34(instance.worldTM);
		for (int row = 0; row < 3; ++row)
			constants.worldRow[row] = objectToWorld.GetRow4(row);
		constants.cameraPos = Vec4(camera.GetPosition(), camera.GetFarPlane());
		constants.cameraRight = Vec4(right, 1.0f / tanHalfX);
		constants.cameraUp = Vec4(up, 1.0f / tanHalfY);
		constants.cameraForward = Vec4(forward, camera.GetNearPlane());
		constants.screen = Vec4(float(width), float(height), float(m_listCapacity), float(instancePass.drawSegmentCount));
		constants.coverage = Vec4(crymath::clamp(CRendererCVars::CV_r_HairStrands_MinPixelWidth, 0.25f, 8.0f),
		                          CRendererCVars::CV_r_HairStrands_CoverageCurve ? 1.0f : 0.0f,
		                          CRendererCVars::CV_r_HairStrands_TipFade ? 1.0f : 0.0f,
		                          float(kHairStrandsMaxGroupsPerRow * kHairStrandsThreadGroupSize));
		constants.scalpCentre = Vec4(instance.worldTM * instance.pAsset->scalpCentre, 0.0f);
		constants.sunDirection = Vec4(sunDirection, 0.0f);
		constants.sunColor = Vec4(viewConstants.pSunColor, 0.0f);
		constants.skyColor = Vec4(viewConstants.pSkyColor, 0.0f);
		constants.hairParams = Vec4(kHairStrandsSmoothness, kHairStrandsReflectance, kHairStrandsSecondaryWidth, kHairStrandsSecondaryShift);
		constants.secondaryColor = Vec4(kHairStrandsSecondaryColor, kHairStrandsDiffuseWrap);
		for (int map = 0; map < 2; ++map)
		{
			constants.opacityAxisX[map] = opacityAxisX[map];
			constants.opacityAxisY[map] = opacityAxisY[map];
			constants.opacityAxisZ[map] = opacityAxisZ[map];
		}
		constants.opacityParams = Vec4(float(kHairStrandsOpacityResolution), texelsPerMeter, bShadows ? 1.0f : 0.0f, bAmbientOcclusion ? 1.0f : 0.0f);
		constants.shadingParams = Vec4(CRendererCVars::CV_r_HairStrands_Shading > 0 ? 1.0f : 0.0f, float(CRendererCVars::CV_r_HairStrands_Debug), float(cascadeMask), instancePass.widthScale);
		memcpy(constants.cascadeTexGen, cascadeTexGen, sizeof(cascadeTexGen));
		constants.cascadeDepthBias = cascadeDepthBias;
		constants.cascadeInvFar = cascadeInvFar;
		// Code Modification - Strand Hair Soft Sun Shadows
		constants.cascadePenumbra = cascadePenumbra;
		constants.cascadeSearch = cascadeSearch;
		constants.softShadow = softShadow;
		// End of Code Modification - Strand Hair Soft Sun Shadows
		// Code Modification - Strand Hair Shading Quality: Ultra filters the sun on the hair with every soft tap, the
		// other tiers with half of them.
		constants.shadeQuality = Vec4(CRendererCVars::CV_r_HairStrands_Tier >= 3 ? 1.0f : 2.0f, 0.0f, 0.0f, 0.0f);
		constants.screenRect = screenRect; // Code Modification - Strand Hair Screen Rect
		// Code Modification - Strand Hair Tiled Raster
		constants.tiled = tiledParams;
		constants.tiledRect = tiledRectParams;
		// End of Code Modification - Strand Hair Tiled Raster
		// Code Modification - Strand Hair Local Lighting
		constants.lightingParams = Vec4(bProbes ? 1.0f : 0.0f, bLocalLights ? 1.0f : 0.0f, float((width + 7) / 8), opacityDensityScale);
		// End of Code Modification - Strand Hair Local Lighting
		// Code Modification - Strand Hair Strand Motion: Simulated or skinned hair compares its world points with last
		// frame's; other hair its asset points under last frame's pose. Without a history (new, teleported, another point
		// count) the previous points are the current ones, so the hair has no motion of its own that frame.
		{
			std::unique_ptr<SMotionHistory>& pHistory = m_motionHistory[instance.id];
			if (!pHistory)
				pHistory.reset(new SMotionHistory());
			SMotionHistory& history = *pHistory;
			const uint32 pointCount = uint32(instance.pAsset->points.size());
			const bool bContinuous = (m_bMotion || bCullWanted) && !instance.bTeleported && history.lastFrame >= frameId - 2; // Code Modification - Strand Hair Opaque Cull: the cull needs the history too
			Matrix34 previousWorld = objectToWorld;
			instancePass.pPreviousPoints = instancePass.pDrawPoints;
			if (instancePass.bWorldSpace)
			{
				// Code Modification - Strand Hair Motion History: The buffer the skinning or the simulation wrote last frame.
				if (bContinuous && instancePass.pHistoryPoints)
					instancePass.pPreviousPoints = instancePass.pHistoryPoints;
				// End of Code Modification - Strand Hair Motion History
			}
			else if (bContinuous && history.bWorldValid)
				previousWorld = history.world;
			for (int row = 0; row < 3; ++row)
			{
				constants.previousWorldRow[row] = previousWorld.GetRow4(row);
			}
			for (int row = 0; row < 4; ++row)
				constants.previousViewProj[row] = previousViewProj.GetRow4(row);
			constants.motionParams = Vec4(m_bMotion ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
			// Code Modification - Strand Hair Opaque Cull: Only with exactly last frame's points (or pose).
			// World points: last frame's buffer, for the segments it covers; asset points: last frame's pose.
			const bool bHistory = !instance.bTeleported && history.lastFrame == frameId - 1 &&
			                      (instancePass.bWorldSpace ? instancePass.pCullHistoryPoints != nullptr : history.bWorldValid);
			const uint32 historySegments = instancePass.bWorldSpace ? min(instancePass.cullHistorySegments, instancePass.drawSegmentCount) : instancePass.drawSegmentCount;
			constants.cullParams = Vec4(bCullValid && bHistory ? 1.0f : 0.0f, float(m_cullStamp), kHairStrandsCullMargin, float(historySegments));
			constants.cullRect = cullRect;
			// End of Code Modification - Strand Hair Opaque Cull
			history.world = Matrix34(instance.worldTM);
			history.bWorldValid = true;
			if (!instancePass.bWorldSpace)
				history.bPointsValid = false;
			history.lastFrame = frameId;
		}
		// End of Code Modification - Strand Hair Strand Motion
		if (instancePass.constants.IsDeviceBufferAllocated())
			instancePass.constants.CopyToDevice();
		else
			instancePass.constants.CreateDeviceBuffer();
	}
}

void CHairStrandsStage::BuildOpacityMaps()
{
	const int frameId = gRenDev->GetRenderFrameID();
	if (m_opacityFrame == frameId)
		return;

	const bool bShadows = CRendererCVars::CV_r_HairStrands_Shadows > 0;
	// The low tier draws no ambient occlusion map.
	const bool bAmbientOcclusion = CRendererCVars::CV_r_HairStrands_AO > 0 && CRendererCVars::CV_r_HairStrands_Tier > 0;
	if ((!bShadows && !bAmbientOcclusion) || !PrepareOpacityBuffers())
		return;
	m_opacityFrame = frameId;

	PROFILE_LABEL_SCOPE("HAIR_STRANDS_OPACITY");

	// 1. Empty both maps.
	{
		const uint32 texels = kHairStrandsOpacityResolution * kHairStrandsOpacityResolution * kHairStrandsOpacityMaps;
		*m_opacityClearConstants.operator->() = Vec4(float(texels), float(kHairStrandsMaxGroupsPerRow * kHairStrandsThreadGroupSize), float(kHairStrandsOpacityLayers), 0.0f);
		if (m_opacityClearConstants.IsDeviceBufferAllocated())
			m_opacityClearConstants.CopyToDevice();
		else
			m_opacityClearConstants.CreateDeviceBuffer();
		CComputeRenderPass& pass = *m_pPassOpacityClear;
		pass.SetTechnique(m_pRasterShader, CCryNameTSCRC("HairStrandsOpacityClear"), 0);
		pass.SetOutputUAV(3, &m_opacityFront);
		pass.SetOutputUAV(4, &m_opacityLayers);
		pass.SetInlineConstantBuffer(8, m_opacityClearConstants.GetDeviceConstantBuffer().get());
		SetDispatchRows(pass, texels);
		if (!RunCompute(pass))
		{
			m_opacityFrame = -1;
			return;
		}
	}

	// 2. Nearest hair depth of every texel, then the hair density behind it. Every instance writes into the same maps.
	static const char* const s_techniques[eOpacityPass_Count] = { "HairStrandsSunDepth", "HairStrandsSunDensity", "HairStrandsSkyDepth", "HairStrandsSkyDensity" };
	for (int passIndex = 0; passIndex < eOpacityPass_Count; ++passIndex)
	{
		const bool bSunPass = passIndex <= eOpacityPass_SunDensity;
		if ((bSunPass && !bShadows) || (!bSunPass && !bAmbientOcclusion))
			continue;
		for (const std::unique_ptr<SInstancePass>& pInstancePass : m_instancePasses)
		{
			if (!pInstancePass->pGpu)
				continue;
			CComputeRenderPass& pass = *pInstancePass->pOpacityPasses[passIndex];
			pass.SetTechnique(m_pRasterShader, CCryNameTSCRC(s_techniques[passIndex]), 0);
			pass.SetBuffer(0, pInstancePass->pDrawPoints);
			pass.SetBuffer(1, &pInstancePass->pGpu->shades);
			pass.SetBuffer(2, &pInstancePass->pGpu->segments);
			pass.SetOutputUAV(3, &m_opacityFront);
			pass.SetOutputUAV(4, &m_opacityLayers);
			pass.SetInlineConstantBuffer(8, pInstancePass->constants.GetDeviceConstantBuffer().get());
			SetDispatchRows(pass, pInstancePass->opacitySegmentCount); // Code Modification - Strand Hair Performance
			RunCompute(pass);
		}
	}
}

void CHairStrandsStage::ApplySceneShadow()
{
	if (CRendererCVars::CV_r_HairStrands_Shadows <= 0 || m_opacityFrame != gRenDev->GetRenderFrameID())
		return;
	CTexture* pShadowMask = m_graphicsPipelineResources.m_pTexShadowMask;
	if (!CTexture::IsTextureExist(pShadowMask))
		return;

	// The hair darkens the sun slice (0) of the shadow mask, kept at the darker of both as the shadow mask passes do.
	const SResourceView sunSliceDesc = SResourceView::RenderTargetView(DeviceFormats::ConvertFromTexFormat(pShadowMask->GetDstFormat()), 0, 1);
	const ResourceViewHandle sunSliceView = pShadowMask->GetDevTexture()->GetOrCreateResourceViewHandle(sunSliceDesc);

	for (const std::unique_ptr<SInstancePass>& pInstancePass : m_instancePasses)
	{
		if (pInstancePass->pGpu)
		{
			auto& pass = m_passSceneShadow;
			pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
			pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
			pass.SetTechnique(m_pResolveShader, CCryNameTSCRC("HairStrandsSceneShadow"), 0);
			pass.SetState(GS_NODEPTHTEST | GS_BLSRC_ONE | GS_BLDST_ONE | GS_BLEND_OP_MAX);
			pass.SetRenderTarget(0, pShadowMask, sunSliceView);
			pass.SetTexture(3, m_graphicsPipelineResources.m_pTexLinearDepth);
			pass.SetBuffer(4, &m_opacityFront);
			pass.SetBuffer(5, &m_opacityLayers);

			const SRasterConstants& c = *pInstancePass->constants.operator->();
			static CCryNameR cameraPosName("g_HairCameraPos");
			static CCryNameR cameraRightName("g_HairCameraRight");
			static CCryNameR cameraUpName("g_HairCameraUp");
			static CCryNameR cameraForwardName("g_HairCameraForward");
			static CCryNameR opacityAxisName("g_HairOpacityAxis");
			static CCryNameR opacityParamsName("g_HairOpacityParams");
			static CCryNameR softShadowName("g_HairSoftShadow"); // Code Modification - Strand Hair Soft Sun Shadows
			const Vec4 opacityAxis[3] = { c.opacityAxisX[0], c.opacityAxisY[0], c.opacityAxisZ[0] };
			pass.BeginConstantUpdate();
			pass.SetConstant(cameraPosName, c.cameraPos);
			pass.SetConstant(cameraRightName, c.cameraRight);
			pass.SetConstant(cameraUpName, c.cameraUp);
			pass.SetConstant(cameraForwardName, c.cameraForward);
			pass.SetConstantArray(opacityAxisName, opacityAxis, 3);
			pass.SetConstant(opacityParamsName, c.opacityParams);
			pass.SetConstant(softShadowName, c.softShadow); // Code Modification - Strand Hair Soft Sun Shadows
			pass.Execute();
			break; // The maps hold every instance: one pass shadows the scene with all of them.
		}
	}
}

bool CHairStrandsStage::PrepareSimulation(SSimulation& simulation, SGpuAsset& gpu)
{
	const HairStrands::SAsset& asset = *gpu.pAsset;
	if (asset.guides.empty() || asset.guidePointCount == 0)
		return false;

	const uint32 readFlags = CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE;
	if (!gpu.guides.IsAvailable())
	{
		gpu.guides.Create(asset.guides.size(), sizeof(HairStrands::SGpuGuide), DXGI_FORMAT_UNKNOWN, readFlags, asset.guides.data());
		gpu.pointGuides.Create(asset.pointGuides.size(), sizeof(HairStrands::SGpuPointGuide), DXGI_FORMAT_UNKNOWN, readFlags, asset.pointGuides.data());
	}
	// Code Modification - Strand Hair Flowing Physics: Per point, the three guides of its strand and the position along
	// them as a share of the length; built only when the flowing physics is first used.
	if (CRendererCVars::CV_r_HairStrands_Simulation >= 2 && !gpu.pointBlends.IsAvailable() && asset.guideBlends.size() == asset.strands.size())
	{
		std::vector<uint32> blends(asset.points.size() * 4);
		for (size_t s = 0; s < asset.strands.size(); ++s)
		{
			const HairStrands::SStrand& strand = asset.strands[s];
			const HairStrands::SGuideBlend& blend = asset.guideBlends[s];
			for (uint32 i = 0; i < strand.pointCount; ++i)
			{
				const uint32 index = strand.firstPoint + i;
				const HairStrands::SGpuPointGuide& pointGuide = asset.pointGuides[index];
				const float lastGuidePoint = float(max(asset.guides[pointGuide.guide].pointCount, 2u) - 1);
				const float along = min(pointGuide.coordinate / lastGuidePoint, 1.0f);
				uint32* pBlend = &blends[index * 4];
				pBlend[0] = blend.guides[0];
				pBlend[1] = blend.guides[1];
				pBlend[2] = blend.guides[2];
				memcpy(&pBlend[3], &along, sizeof(float));
			}
		}
		gpu.pointBlends.Create(asset.points.size(), 4 * sizeof(uint32), DXGI_FORMAT_UNKNOWN, readFlags, blends.data());
	}
	if (CRendererCVars::CV_r_HairStrands_Simulation >= 2 && !gpu.pointBlends.IsAvailable())
		return false;
	// End of Code Modification - Strand Hair Flowing Physics

	if (simulation.pAsset != &asset || !simulation.deformed[0].IsAvailable() || !simulation.deformed[1].IsAvailable()) // Code Modification - Strand Hair Motion History
	{
		const uint32 writeFlags = CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS;
		simulation.positions.Create(asset.guidePointCount, sizeof(Vec4), DXGI_FORMAT_UNKNOWN, writeFlags, nullptr);
		simulation.previous.Create(asset.guidePointCount, sizeof(Vec4), DXGI_FORMAT_UNKNOWN, writeFlags, nullptr);
		simulation.grid.Create(kHairStrandsGridCells * 4, sizeof(int32), DXGI_FORMAT_R32_SINT, CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS, nullptr);
		// Code Modification - Strand Hair Motion History
		for (int b = 0; b < 2; ++b)
		{
			simulation.deformed[b].Create(asset.points.size(), sizeof(HairStrands::SGpuPoint), DXGI_FORMAT_UNKNOWN, writeFlags, nullptr);
			simulation.deformedFrame[b] = -10;
		}
		// End of Code Modification - Strand Hair Motion History
		simulation.pAsset = &asset;
		simulation.bInitialized = false;
		if (!simulation.passSimulate)
		{
			simulation.passGridClear.reset(new CComputeRenderPass(&m_graphicsPipeline));
			simulation.passGridClear->SetLabel("HAIR_STRANDS_GRID_CLEAR");
			simulation.passGridSplat.reset(new CComputeRenderPass(&m_graphicsPipeline));
			simulation.passGridSplat->SetLabel("HAIR_STRANDS_GRID_SPLAT");
			simulation.passSimulate.reset(new CComputeRenderPass(&m_graphicsPipeline));
			simulation.passSimulate->SetLabel("HAIR_STRANDS_SIMULATE");
			simulation.passFollow.reset(new CComputeRenderPass(&m_graphicsPipeline));
			simulation.passFollow->SetLabel("HAIR_STRANDS_FOLLOW");
		}
	}
	return gpu.guides.IsAvailable() && gpu.pointGuides.IsAvailable() && simulation.positions.IsAvailable() && simulation.previous.IsAvailable()
	       && simulation.grid.IsAvailable() && simulation.deformed[0].IsAvailable() && simulation.deformed[1].IsAvailable(); // Code Modification - Strand Hair Motion History
}

void CHairStrandsStage::Simulate()
{
	if (CRendererCVars::CV_r_HairStrands_Simulation <= 0 || !m_pSimulateShader)
	{
		m_simulations.clear();
		return;
	}

	PROFILE_LABEL_SCOPE("HAIR_STRANDS_SIMULATION");
	const int frameId = gRenDev->GetRenderFrameID();
	// Code Modification - Strand Hair Flowing Physics: Every groom on one character (hair, fur) shares one velocity
	// grid, so they push each other and move as one mass. The grid spans all of them; it is cleared once and filled
	// by all of them before any of them is simulated.
	struct SSharedGrid
	{
		AABB        bounds = AABB(AABB::RESET);
		CGpuBuffer* pGrid = nullptr;
	};
	struct SPendingSimulation
	{
		SSimulation*   pSimulation;
		SInstancePass* pInstancePass;
		bool           bGridFilled;
		uint32         followedSegments; // Code Modification - Strand Hair Motion History
		CGpuBuffer*    pDeformedHistory; // Code Modification - Strand Hair Motion History
		// Code Modification - Strand Hair Opaque Cull
		CGpuBuffer*    pCullHistory;
		uint32         cullHistorySegments;
		// End of Code Modification - Strand Hair Opaque Cull
		// Code Modification - Strand Hair Simulation Single Dispatch: The inputs of the guide simulation.
		CGpuBuffer*    pRestPoints;
		CGpuBuffer*    pGrid;
		// End of Code Modification - Strand Hair Simulation Single Dispatch
	};
	const bool bSharedGrids = CRendererCVars::CV_r_HairStrands_Simulation >= 2;
	std::map<EntityId, SSharedGrid> sharedGrids;
	std::vector<SPendingSimulation> pending;
	if (bSharedGrids)
	{
		for (size_t i = 0; i < m_instances.size(); ++i)
		{
			const HairStrands::SInstanceSnapshot& instance = m_instances[i];
			if (instance.entityId == 0 || !instance.pAsset)
				continue;
			const Vec3 size = instance.pAsset->bounds.GetSize();
			const float extent = max(max(size.x, size.y), size.z) + kHairStrandsGridMargin;
			sharedGrids[instance.entityId].bounds.Add(AABB(GetInstanceBounds(instance).GetCenter(), 0.5f * extent)); // Code Modification - Strand Hair Skinned Bounds
		}
	}
	// End of Code Modification - Strand Hair Flowing Physics
	for (size_t i = 0; i < m_instances.size() && i < m_instancePasses.size(); ++i)
	{
		SInstancePass& instancePass = *m_instancePasses[i];
		if (!instancePass.pGpu)
			continue;
		const HairStrands::SInstanceSnapshot& instance = m_instances[i];
		std::unique_ptr<SSimulation>& pSimulation = m_simulations[instance.id];
		if (!pSimulation)
			pSimulation.reset(new SSimulation());
		SSimulation& simulation = *pSimulation;
		simulation.lastFrame = frameId;
		if (!PrepareSimulation(simulation, *instancePass.pGpu))
			continue;

		const HairStrands::SAsset& asset = *instance.pAsset;
		const bool bReset = !simulation.bInitialized || instance.bTeleported;
		// Code Modification - Strand Hair Skin Binding: Skinned points are the rest shape, already in world space.
		const bool bRestInWorld = instancePass.bWorldSpace;
		CGpuBuffer* pRestPoints = instancePass.pDrawPoints;
		// End of Code Modification - Strand Hair Skin Binding
		// Code Modification - Strand Hair Far Simulation: Far hair is simulated on every other frame (by character, so the
		// grooms sharing a grid skip together), over the time of the skipped frame too.
		const uint32 parityId = instance.entityId != 0 ? uint32(instance.entityId) : instance.id;
		const bool bSkipSimulation = !bReset && instancePass.screenPixels < kHairStrandsFarSimulationPixels && ((uint32(frameId) + parityId) & 1u) != 0;
		const float timeStep = crymath::clamp(instance.frameTime + simulation.skippedTime, kHairStrandsMinTimeStep, kHairStrandsMaxTimeStep);
		simulation.skippedTime = bSkipSimulation ? min(simulation.skippedTime + instance.frameTime, kHairStrandsMaxTimeStep) : 0.0f;
		// End of Code Modification - Strand Hair Far Simulation
		const Vec3 centre = GetInstanceBounds(instance).GetCenter(); // Code Modification - Strand Hair Skinned Bounds
		const Vec3 size = asset.bounds.GetSize();
		const float gridExtent = max(max(size.x, size.y), size.z) + kHairStrandsGridMargin;
		const float dispatchWidth = float(kHairStrandsMaxGroupsPerRow * kHairStrandsThreadGroupSize);

		SSimulationConstants& constants = *simulation.constants.operator->();
		const Matrix34 restToWorld = bRestInWorld ? Matrix34(IDENTITY) : instance.worldTM; // Code Modification - Strand Hair Skin Binding
		for (int row = 0; row < 3; ++row)
			constants.worldRow[row] = restToWorld.GetRow4(row);
		constants.params = Vec4(timeStep, powf(kHairStrandsVelocityKeptPerSecond, timeStep), bReset ? 1.0f : 0.0f, float(asset.guides.size()));
		// Code Modification - Strand Hair Physics Tuning: The instance's scales (r_HairStrands_Physics); the shape
		// stiffness stays a blend weight per iteration, so it is kept at most 1.
		const Vec3& physics = instance.physicsScale;
		constants.stiffness = Vec4(min(kHairStrandsGlobalShapeRoot * physics.x, 1.0f), min(kHairStrandsGlobalShapeTip * physics.x, 1.0f),
		                           min(kHairStrandsLocalShape * physics.x, 1.0f), min(kHairStrandsGridFriction * physics.z, 1.0f));
		constants.wind = Vec4(instance.wind, kHairStrandsWindDrag * physics.y);
		// End of Code Modification - Strand Hair Physics Tuning
		constants.gravity = Vec4(0.0f, 0.0f, -9.81f, kHairStrandsCollisionMargin);
		constants.grid = Vec4(centre - Vec3(0.5f * gridExtent), gridExtent / 32.0f);
		// Code Modification - Strand Hair Flowing Physics: A character's grooms use the grid of its first groom.
		CGpuBuffer* pGrid = &simulation.grid;
		bool bClearGrid = true;
		if (bSharedGrids && instance.entityId != 0)
		{
			SSharedGrid& shared = sharedGrids[instance.entityId];
			const Vec3 sharedSize = shared.bounds.GetSize();
			const float sharedExtent = max(max(sharedSize.x, sharedSize.y), sharedSize.z);
			constants.grid = Vec4(shared.bounds.GetCenter() - Vec3(0.5f * sharedExtent), sharedExtent / 32.0f);
			bClearGrid = shared.pGrid == nullptr;
			if (bClearGrid)
				shared.pGrid = &simulation.grid;
			pGrid = shared.pGrid;
		}
		// End of Code Modification - Strand Hair Flowing Physics
		constants.counts = Vec4(float(asset.points.size()), float(asset.guidePointCount), float(instance.capsuleCount), dispatchWidth);
		// Code Modification - Strand Hair Simulation Draw Counts: Segments drawn, for the flowing follow of drawn points only.
		const bool bFollowDrawn = instancePass.drawSegmentCount < uint32(asset.segments.size());
		constants.drawn = Vec4(float(instancePass.drawSegmentCount), 0.0f, 0.0f, 0.0f);
		// End of Code Modification - Strand Hair Simulation Draw Counts
		// Code Modification - Strand Hair Flowing Physics
		const bool bFlowing = CRendererCVars::CV_r_HairStrands_Simulation >= 2;
		if (bFlowing)
		{
			constants.stiffness = Vec4(min(kHairStrandsFlowGlobalShape * physics.x, 1.0f), 0.0f,
			                           min(kHairStrandsFlowLocalShape * physics.x, 1.0f), min(kHairStrandsFlowGridFriction * physics.z, 1.0f));
			constants.flowing = Vec4(min(ceilf(timeStep / kHairStrandsFlowSubStep - 0.01f), kHairStrandsFlowMaxSubSteps), kHairStrandsFlowVelocityKept,
			                         kHairStrandsFlowShapedShare, kHairStrandsFlowVelocityCorrection);
			constants.flowing.x = max(constants.flowing.x, 1.0f);
		}
		else
			constants.flowing = Vec4(ZERO);
		// End of Code Modification - Strand Hair Flowing Physics
		for (int c = 0; c < HairStrands::kMaxCapsules; ++c)
		{
			const bool bUsed = c < instance.capsuleCount;
			constants.capsuleA[c] = bUsed ? Vec4(instance.capsules[c].a, instance.capsules[c].radius) : Vec4(ZERO);
			constants.capsuleB[c] = bUsed ? Vec4(instance.capsules[c].b, 0.0f) : Vec4(ZERO);
		}
		if (simulation.constants.IsDeviceBufferAllocated())
			simulation.constants.CopyToDevice();
		else
			simulation.constants.CreateDeviceBuffer();
		CConstantBuffer* pConstants = simulation.constants.GetDeviceConstantBuffer().get();

		CComputeRenderPass& gridClear = *simulation.passGridClear;
		gridClear.SetTechnique(m_pSimulateShader, CCryNameTSCRC("HairStrandsGridClear"), 0);
		gridClear.SetOutputUAV(2, pGrid); // Code Modification - Strand Hair Flowing Physics
		gridClear.SetInlineConstantBuffer(8, pConstants);
		SetDispatchRows(gridClear, kHairStrandsGridCells * 4);

		CComputeRenderPass& gridSplat = *simulation.passGridSplat;
		gridSplat.SetTechnique(m_pSimulateShader, CCryNameTSCRC("HairStrandsGridSplat"), 0);
		gridSplat.SetOutputUAV(0, &simulation.positions);
		gridSplat.SetOutputUAV(1, &simulation.previous);
		gridSplat.SetOutputUAV(2, pGrid); // Code Modification - Strand Hair Flowing Physics
		gridSplat.SetInlineConstantBuffer(8, pConstants);
		SetDispatchRows(gridSplat, asset.guidePointCount);

		CComputeRenderPass& simulate = *simulation.passSimulate;
		simulate.SetTechnique(m_pSimulateShader, CCryNameTSCRC(bFlowing ? "HairStrandsSimulateFlowing" : "HairStrandsSimulate"), 0); // Code Modification - Strand Hair Flowing Physics
		simulate.SetBuffer(0, pRestPoints); // Code Modification - Strand Hair Skin Binding
		simulate.SetBuffer(1, &instancePass.pGpu->guides);
		simulate.SetBuffer(3, pGrid); // Code Modification - Strand Hair Flowing Physics
		simulate.SetOutputUAV(0, &simulation.positions);
		simulate.SetOutputUAV(1, &simulation.previous);
		simulate.SetInlineConstantBuffer(8, pConstants);
		SetDispatchRows(simulate, uint32(asset.guides.size()));

		CComputeRenderPass& follow = *simulation.passFollow;
		// Code Modification - Strand Hair Simulation Draw Counts: The flowing follow is stateless (rest shape plus the guides),
		// so with fewer strands drawn (quality tier, screen-size LOD) it moves only their points, from the drawn segments; a
		// strand drawn again is followed in the same frame. Every point is followed when all strands are drawn.
		const bool bFollowSegments = bFlowing && bFollowDrawn;
		follow.SetTechnique(m_pSimulateShader, CCryNameTSCRC(bFollowSegments ? "HairStrandsFollowBlendDrawn" : (bFlowing ? "HairStrandsFollowBlend" : "HairStrandsFollow")), 0); // Code Modification - Strand Hair Flowing Physics
		if (bFollowSegments)
			follow.SetBuffer(7, &instancePass.pGpu->segments);
		// End of Code Modification - Strand Hair Simulation Draw Counts
		follow.SetBuffer(0, pRestPoints); // Code Modification - Strand Hair Skin Binding
		follow.SetBuffer(1, &instancePass.pGpu->guides);
		follow.SetBuffer(2, &instancePass.pGpu->pointGuides);
		if (bFlowing)
			follow.SetBuffer(6, &instancePass.pGpu->pointBlends); // Code Modification - Strand Hair Flowing Physics
		follow.SetOutputUAV(0, &simulation.positions);
		// Code Modification - Strand Hair Motion History: Write the other buffer than last frame; last frame's is this
		// frame's history if it holds every point drawn now.
		simulation.deformedCurrent ^= 1;
		const int deformedPrevious = simulation.deformedCurrent ^ 1;
		const uint32 followedSegments = bFollowSegments ? instancePass.drawSegmentCount : ~0u;
		CGpuBuffer* pDeformedHistory = simulation.deformedFrame[deformedPrevious] == frameId - 1 && simulation.deformedSegments[deformedPrevious] >= followedSegments
		                               ? &simulation.deformed[deformedPrevious] : nullptr;
		// Code Modification - Strand Hair Opaque Cull: Last frame's points of the segments drawn then.
		CGpuBuffer* pCullHistory = simulation.deformedFrame[deformedPrevious] == frameId - 1 ? &simulation.deformed[deformedPrevious] : nullptr;
		const uint32 cullHistorySegments = pCullHistory ? simulation.deformedSegments[deformedPrevious] : 0u;
		// End of Code Modification - Strand Hair Opaque Cull
		follow.SetOutputUAV(3, &simulation.deformed[simulation.deformedCurrent]);
		// End of Code Modification - Strand Hair Motion History
		follow.SetInlineConstantBuffer(8, pConstants);
		SetDispatchRows(follow, bFollowSegments ? instancePass.drawSegmentCount : uint32(asset.points.size())); // Code Modification - Strand Hair Simulation Draw Counts

		// Code Modification - Strand Hair Flowing Physics: With shared grids, every groom fills the grid first.
		// Code Modification - Strand Hair Far Simulation: A skipped frame only moves the strands with the guides and head.
		if (bSkipSimulation)
		{
			if (RunCompute(follow))
			{
				simulation.deformedFrame[simulation.deformedCurrent] = frameId;
				simulation.deformedSegments[simulation.deformedCurrent] = followedSegments;
				instancePass.pHistoryPoints = pDeformedHistory;
				// Code Modification - Strand Hair Opaque Cull
				instancePass.pCullHistoryPoints = pCullHistory;
				instancePass.cullHistorySegments = cullHistorySegments;
				// End of Code Modification - Strand Hair Opaque Cull
				instancePass.pDrawPoints = &simulation.deformed[simulation.deformedCurrent];
				instancePass.bWorldSpace = true;
			}
			continue;
		}
		// End of Code Modification - Strand Hair Far Simulation
		if (bSharedGrids)
		{
			const bool bGridFilled = (!bClearGrid || RunCompute(gridClear)) && RunCompute(gridSplat);
			pending.push_back(SPendingSimulation { &simulation, &instancePass, bGridFilled, followedSegments, pDeformedHistory, pCullHistory, cullHistorySegments, pRestPoints, pGrid }); // Code Modification - Strand Hair Motion History, Strand Hair Opaque Cull, Strand Hair Simulation Single Dispatch
			continue;
		}
		// End of Code Modification - Strand Hair Flowing Physics
		if (RunCompute(gridClear) && RunCompute(gridSplat) && RunCompute(simulate) && RunCompute(follow))
		{
			simulation.bInitialized = true;
			// Code Modification - Strand Hair Motion History
			simulation.deformedFrame[simulation.deformedCurrent] = frameId;
			simulation.deformedSegments[simulation.deformedCurrent] = followedSegments;
			instancePass.pHistoryPoints = pDeformedHistory;
			// Code Modification - Strand Hair Opaque Cull
			instancePass.pCullHistoryPoints = pCullHistory;
			instancePass.cullHistorySegments = cullHistorySegments;
			// End of Code Modification - Strand Hair Opaque Cull
			// End of Code Modification - Strand Hair Motion History
			instancePass.pDrawPoints = &simulation.deformed[simulation.deformedCurrent]; // Code Modification - Strand Hair Motion History
			instancePass.bWorldSpace = true;
		}
	}
	// Code Modification - Strand Hair Flowing Physics
	// Code Modification - Strand Hair Simulation Batching: Every character's guides are simulated before any follow runs,
	// so the simulations (on separate buffers) are queued back to back instead of each waiting for the previous follow.
	std::vector<uint8> simulated(pending.size(), 0);
	// Code Modification - Strand Hair Simulation Single Dispatch
	// One ready groom gains nothing from the batch, so it keeps the original dispatch.
	const size_t readyCount = std::count_if(pending.begin(), pending.end(), [](const SPendingSimulation& item) { return item.bGridFilled; });
	if (CRendererCVars::CV_r_HairStrands_SimulationBatch > 0 && readyCount > 1)
		SimulateBatched(pending.size(), [&](size_t p) { return pending[p].bGridFilled; },
		                [&](size_t p) { const SPendingSimulation& item = pending[p]; return SBatchItem { item.pSimulation, item.pRestPoints, &item.pInstancePass->pGpu->guides, item.pGrid }; },
		                simulated);
	else
	// End of Code Modification - Strand Hair Simulation Single Dispatch
	for (size_t p = 0; p < pending.size(); ++p)
		simulated[p] = pending[p].bGridFilled && RunCompute(*pending[p].pSimulation->passSimulate);
	for (size_t p = 0; p < pending.size(); ++p)
	{
		const SPendingSimulation& item = pending[p];
		if (simulated[p] && RunCompute(*item.pSimulation->passFollow))
		{
	// End of Code Modification - Strand Hair Simulation Batching
			item.pSimulation->bInitialized = true;
			// Code Modification - Strand Hair Motion History
			item.pSimulation->deformedFrame[item.pSimulation->deformedCurrent] = frameId;
			item.pSimulation->deformedSegments[item.pSimulation->deformedCurrent] = item.followedSegments;
			item.pInstancePass->pHistoryPoints = item.pDeformedHistory;
			// Code Modification - Strand Hair Opaque Cull
			item.pInstancePass->pCullHistoryPoints = item.pCullHistory;
			item.pInstancePass->cullHistorySegments = item.cullHistorySegments;
			// End of Code Modification - Strand Hair Opaque Cull
			// End of Code Modification - Strand Hair Motion History
			item.pInstancePass->pDrawPoints = &item.pSimulation->deformed[item.pSimulation->deformedCurrent]; // Code Modification - Strand Hair Motion History
			item.pInstancePass->bWorldSpace = true;
		}
	}
	// End of Code Modification - Strand Hair Flowing Physics

	// Instances that were removed take their state with them.
	for (auto it = m_simulations.begin(); it != m_simulations.end();)
	{
		if (it->second->lastFrame != frameId)
			it = m_simulations.erase(it);
		else
			++it;
	}
}

// Code Modification - Strand Hair Simulation Single Dispatch: Whole function is new. Simulates the guides of the grooms
// that are ready in groups of kSimulationBatchSlots, one dispatch per group; simulated[i] is set for each groom run.
void CHairStrandsStage::SimulateBatched(size_t count, const std::function<bool(size_t)>& isReady, const std::function<SBatchItem(size_t)>& getItem, std::vector<uint8>& simulated)
{
	if (!m_batchDummyPositions.IsAvailable() || !m_batchDummyPrevious.IsAvailable())
	{
		const uint32 writeFlags = CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS;
		m_batchDummyPositions.Create(1, sizeof(Vec4), DXGI_FORMAT_UNKNOWN, writeFlags, nullptr);
		m_batchDummyPrevious.Create(1, sizeof(Vec4), DXGI_FORMAT_UNKNOWN, writeFlags, nullptr);
		if (!m_batchDummyPositions.IsAvailable() || !m_batchDummyPrevious.IsAvailable())
			return;
	}
	std::vector<size_t> ready;
	for (size_t i = 0; i < count; ++i)
		if (isReady(i))
			ready.push_back(i);
	const float dispatchWidth = float(kHairStrandsMaxGroupsPerRow * kHairStrandsThreadGroupSize);
	for (size_t first = 0, batchIndex = 0; first < ready.size(); first += kSimulationBatchSlots, ++batchIndex)
	{
		if (m_simulationBatches.size() <= batchIndex)
		{
			m_simulationBatches.emplace_back(new SSimulationBatch());
			m_simulationBatches.back()->pPass.reset(new CComputeRenderPass(&m_graphicsPipeline));
		}
		SSimulationBatch& batch = *m_simulationBatches[batchIndex];
		SSimulationBatchConstants& constants = *batch.constants.operator->();
		CComputeRenderPass& pass = *batch.pPass;
		pass.SetTechnique(m_pSimulateShader, CCryNameTSCRC("HairStrandsSimulateBatch"), 0);
		const size_t slots = min<size_t>(kSimulationBatchSlots, ready.size() - first);
		const SBatchItem firstItem = getItem(ready[first]);
		uint32 threads = 0;
		for (size_t slot = 0; slot < kSimulationBatchSlots; ++slot)
		{
			const bool bUsed = slot < slots;
			const SBatchItem item = bUsed ? getItem(ready[first + slot]) : firstItem;
			const SSimulationConstants& source = *item.pSimulation->constants.operator->();
			// The first rows of SSimulationConstants, in the order the shader reads them.
			memcpy(&constants.data[slot * kSimulationBatchRows], &source, kSimulationBatchRows * sizeof(Vec4));
			constants.first[int(slot)] = float(threads);
			if (bUsed)
				threads += uint32(source.params.w);
			// Unused slots read the first groom's inputs and write the dummy buffers; no thread reaches them.
			pass.SetBuffer(4 + slot, item.pRestPoints);
			pass.SetBuffer(4 + kSimulationBatchSlots + slot, item.pGuides);
			pass.SetBuffer(4 + 2 * kSimulationBatchSlots + slot, item.pGrid);
			pass.SetOutputUAV(slot, bUsed ? &item.pSimulation->positions : &m_batchDummyPositions);
			pass.SetOutputUAV(kSimulationBatchSlots + slot, bUsed ? &item.pSimulation->previous : &m_batchDummyPrevious);
		}
		constants.counts = Vec4(float(threads), dispatchWidth, 0.0f, 0.0f);
		if (batch.constants.IsDeviceBufferAllocated())
			batch.constants.CopyToDevice();
		else
			batch.constants.CreateDeviceBuffer();
		pass.SetInlineConstantBuffer(9, batch.constants.GetDeviceConstantBuffer().get());
		SetDispatchRows(pass, threads);
		if (threads > 0 && RunCompute(pass))
			for (size_t slot = 0; slot < slots; ++slot)
				simulated[ready[first + slot]] = 1;
	}
}
// End of Code Modification - Strand Hair Simulation Single Dispatch

void CHairStrandsStage::ExecuteShadows()
{
	FUNCTION_PROFILER_RENDERER();

	if (CRendererCVars::CV_r_HairStrands_Shadows <= 0 && CRendererCVars::CV_r_HairStrands_AO <= 0)
		return;
	if (!PrepareFrame())
		return;

	PROFILE_LABEL_SCOPE("HAIR_STRANDS_SHADOWS");
	BuildOpacityMaps();
	ApplySceneShadow();
}

void CHairStrandsStage::Execute()
{
	FUNCTION_PROFILER_RENDERER();

	if (!PrepareFrame())
		return;

	PROFILE_LABEL_SCOPE("HAIR_STRANDS");

	// Without tiled shading the shadow pass did not run: the maps still shadow the hair, not the scene.
	BuildOpacityMaps();
	const bool bOpacityMaps = m_opacityFrame == gRenDev->GetRenderFrameID() && m_opacityFront.IsAvailable();
	if (!bOpacityMaps && !m_opacityUnused.IsAvailable())
	{
		const uint32 empty = 0xFFFFFFFF;
		m_opacityUnused.Create(1, sizeof(uint32), DXGI_FORMAT_R32_UINT, CDeviceObjectFactory::BIND_SHADER_RESOURCE, &empty);
	}

	CTexture* pHDRTarget = m_graphicsPipelineResources.m_pTexHDRTarget;
	CTexture* pLinearDepth = m_graphicsPipelineResources.m_pTexLinearDepth;
	const uint32 width = pHDRTarget->GetWidth();
	const uint32 height = pHDRTarget->GetHeight();
	const CCamera& camera = RenderView()->GetCamera(CCamera::eEye_Left);
	const bool bTiled = UseTiledRaster(); // Code Modification - Strand Hair Tiled Raster

	// 1. Empty lists.
	if (!bTiled) // Code Modification - Strand Hair Tiled Raster: the tiled raster uses no lists
	{
		PROFILE_LABEL_SCOPE("HAIR_STRANDS_CLEAR");
		// Code Modification - Strand Hair Screen Rect: Only the heads inside the hair rectangle: the raster writes and the
		// resolve reads no others. z = left | rectangle width << 16, w = top | screen width << 16, as uint bits.
		uint32 rectWidth = uint32(max(m_hairRect.right - m_hairRect.left, LONG(0)));
		uint32 pixelCount = rectWidth * uint32(max(m_hairRect.bottom - m_hairRect.top, LONG(0)));
		uint32 packedX = uint32(m_hairRect.left) | (rectWidth << 16);
		uint32 packedY = uint32(m_hairRect.top) | (width << 16);
		// Code Modification - Strand Hair List Reset: The whole screen on the first frame of a new heads buffer.
		if (m_bClearAllHeads && m_listWidth == width)
		{
			rectWidth = width;
			pixelCount = width * m_listHeight;
			packedX = rectWidth << 16;
			packedY = width << 16;
			m_bClearAllHeads = false;
		}
		// End of Code Modification - Strand Hair List Reset
		Vec4 clearConstants(float(pixelCount), float(kHairStrandsMaxGroupsPerRow * kHairStrandsThreadGroupSize), 0.0f, 0.0f);
		memcpy(&clearConstants.z, &packedX, sizeof(uint32));
		memcpy(&clearConstants.w, &packedY, sizeof(uint32));
		*m_clearConstants.operator->() = clearConstants;
		// End of Code Modification - Strand Hair Screen Rect
		if (m_clearConstants.IsDeviceBufferAllocated())
			m_clearConstants.CopyToDevice();
		else
			m_clearConstants.CreateDeviceBuffer();
		m_pPassClear->SetTechnique(m_pRasterShader, CCryNameTSCRC("HairStrandsClear"), 0);
		m_pPassClear->SetOutputUAV(0, &m_listHeads);
		m_pPassClear->SetOutputUAV(1, &m_listCounter);
		m_pPassClear->SetInlineConstantBuffer(8, m_clearConstants.GetDeviceConstantBuffer().get());
		SetDispatchRows(*m_pPassClear, max(pixelCount, 1u)); // Code Modification - Strand Hair Screen Rect: one thread resets the counter
		if (!RunCompute(*m_pPassClear))
			return;
	}

	// Code Modification - Strand Hair Local Lighting: The tiled shading's light lists, probe atlases and spot textures.
	CTiledLightVolumesStage* pTiledLights = m_graphicsPipeline.GetStage<CTiledLightVolumesStage>();
	const bool bTiledLights = HasTiledLights();
	// End of Code Modification - Strand Hair Local Lighting

	// 2. Rasterize the strands of every instance into the lists.
	bool bAnyDrawn = false;
	// Code Modification - Strand Hair Tiled Raster
	if (bTiled)
	{
		if (!PrepareResolveTargets(width, height, true))
			return;
		bAnyDrawn = RasterTiled(width, height, pLinearDepth, bOpacityMaps, bTiledLights);
	}
	else
	{
	// End of Code Modification - Strand Hair Tiled Raster
	// Code Modification - Strand Hair Hardware Raster
	if (UseHardwareRaster())
		bAnyDrawn = RasterHardware(width, height, pLinearDepth, bOpacityMaps, bTiledLights);
	else
	{
	// End of Code Modification - Strand Hair Hardware Raster
	PROFILE_LABEL_PUSH("HAIR_STRANDS_RASTER");
	// Code Modification - Strand Hair Opaque Cull: Last frame's resolved depth holds the cull depth.
	const bool bCullTexture = UseOpaqueCull() && HasCullDepth(width, height);
	// End of Code Modification - Strand Hair Opaque Cull
	for (const std::unique_ptr<SInstancePass>& pInstancePass : m_instancePasses)
	{
		if (!pInstancePass->pGpu)
			continue;
		CComputeRenderPass& pass = *pInstancePass->pPass;
		pass.SetTechnique(m_pRasterShader, CCryNameTSCRC("HairStrandsRaster"), 0);
		pass.SetBuffer(0, pInstancePass->pDrawPoints);
		pass.SetBuffer(1, &pInstancePass->pGpu->shades);
		pass.SetBuffer(2, &pInstancePass->pGpu->segments);
		pass.SetTexture(3, pLinearDepth);
		// Without maps this frame the shader skips them by the flags in the constants, but a buffer must be bound: one
		// that is not also an output of the pass, or the pass is not ready to dispatch.
		pass.SetBuffer(4, bOpacityMaps ? &m_opacityFront : &m_opacityUnused);
		pass.SetBuffer(5, bOpacityMaps ? &m_opacityLayers : &m_opacityUnused);
		for (int c = 0; c < 4; ++c)
			pass.SetTexture(6 + c, m_pCascades[c]);
		pass.SetSampler(0, EDefaultSamplerStates::LinearCompare);
		// Code Modification - Strand Hair Local Lighting
		if (bTiledLights)
		{
			pass.SetBuffer(10, pTiledLights->GetTiledTranspLightMaskBuffer());
			pass.SetBuffer(11, pTiledLights->GetLightShadeInfoBuffer());
			pass.SetTexture(12, pTiledLights->GetSpecularProbeAtlas());
			pass.SetTexture(13, pTiledLights->GetDiffuseProbeAtlas());
			pass.SetTexture(14, pTiledLights->GetProjectedLightAtlas());
			pass.SetSampler(1, EDefaultSamplerStates::TrilinearClamp);
		}
		// End of Code Modification - Strand Hair Local Lighting
		pass.SetBuffer(15, pInstancePass->pPreviousPoints ? pInstancePass->pPreviousPoints : pInstancePass->pDrawPoints); // Code Modification - Strand Hair Strand Motion
		// Code Modification - Strand Hair Opaque Cull: Any texture and points when unused.
		pass.SetTexture(19, bCullTexture ? m_pHairDepth : pLinearDepth);
		pass.SetBuffer(20, pInstancePass->bWorldSpace && pInstancePass->pCullHistoryPoints ? pInstancePass->pCullHistoryPoints : pInstancePass->pDrawPoints);
		// End of Code Modification - Strand Hair Opaque Cull
		pass.SetOutputUAV(0, &m_listHeads);
		pass.SetOutputUAV(1, &m_listCounter);
		pass.SetOutputUAV(2, &m_listNodes);
		pass.SetInlineConstantBuffer(8, pInstancePass->constants.GetDeviceConstantBuffer().get());
		SetDispatchRows(pass, pInstancePass->drawSegmentCount);
		bAnyDrawn |= RunCompute(pass);
	}
	PROFILE_LABEL_POP("HAIR_STRANDS_RASTER");
	} // Code Modification - Strand Hair Hardware Raster
	} // Code Modification - Strand Hair Tiled Raster
	if (m_bMotion)
		StoreMotionHistory(); // Code Modification - Strand Hair Strand Motion
	if (!bAnyDrawn)
		return;

	// Code Modification - Strand Hair Tiled Raster: The resolve targets are made by PrepareResolveTargets, which the tiled
	// raster calls before it writes them.
	if (!bTiled && !PrepareResolveTargets(width, height, false))
		return;
	const bool bVelocity = m_bMotion;
	// End of Code Modification - Strand Hair Tiled Raster
	const bool bMotionTarget = bVelocity && CTexture::IsTextureExist(m_pHairMotion);
	static CCryNameR motionParamsName("g_HairMotionParams");
	const Vec4 motionParams(m_bMotion ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
	// End of Code Modification - Strand Hair Strand Motion

	// Code Modification - Strand Hair Fog: The fog of the scene at the hair, as the fog stage computes it.
	CVolumetricFogStage* pVolumetricFog = m_graphicsPipeline.GetStage<CVolumetricFogStage>();
	CFogStage* pFog = m_graphicsPipeline.GetStage<CFogStage>();
	const bool bFog = CRendererCVars::CV_r_HairStrands_Fog > 0 && pFog && RenderView()->IsGlobalFogEnabled() && CRenderer::CV_r_UseZPass != 0;
	const bool bVolumetricFog = bFog && pVolumetricFog && gRenDev->m_bVolumetricFogEnabled != 0;
	// End of Code Modification - Strand Hair Fog

	// Code Modification - Strand Hair Screen Rect: The resolve and depth passes only run over the hair's screen rectangle.
	const D3DRectangle hairRect = m_hairRect;
	const bool bHairRect = m_bHairRect;
	if (bHairRect && (hairRect.right <= hairRect.left || hairRect.bottom <= hairRect.top))
		return; // The hair is off screen
	// End of Code Modification - Strand Hair Screen Rect

	// Code Modification - Strand Hair Opaque Cull: The resolve stores this frame's cull depth with a new stamp.
	const bool bCullOut = !bTiled && UseOpaqueCull() && HasCullDepth(width, height);
	const uint32 cullStamp = (m_cullStamp + 1) & 0xFF;
	// End of Code Modification - Strand Hair Opaque Cull

	// 3. Sort, merge and blend over the scene.
	auto& pass = m_passResolve;
	{
		pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
		pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
		pass.SetTechnique(m_pResolveShader, CCryNameTSCRC("HairStrandsResolve"), bVolumetricFog ? g_HWSR_MaskBit[HWSR_VOLUMETRIC_FOG] : 0); // Code Modification - Strand Hair Fog
		// Premultiplied: color = hair + scene * transmittance through the hair.
		pass.SetState(GS_NODEPTHTEST | GS_BLSRC_ONE | GS_BLDST_SRCALPHA);
		pass.SetRenderTarget(0, pHDRTarget);
		pass.SetRenderTarget(1, m_pHairDepth); // Code Modification - Strand Hair Performance
		pass.SetRenderTarget(2, bMotionTarget ? m_pHairMotion : nullptr); // Code Modification - Strand Hair Strand Motion
		pass.SetBuffer(0, &m_listHeads);
		pass.SetBuffer(1, &m_listNodes);
		// Code Modification - Strand Hair Fog
		// Bound in every case (black when the volumetric fog is off), as the fog stage binds them.
		if (pVolumetricFog)
			pVolumetricFog->BindVolumetricFogResources(pass, 2, 0);
		pass.SetRequirePerViewConstantBuffer(true);
		// End of Code Modification - Strand Hair Fog
		pass.SetScissor(bHairRect, hairRect); // Code Modification - Strand Hair Screen Rect
	}
	static CCryNameR resolveParamsName("g_HairResolveParams");
	// Code Modification - Strand Hair Resolve Speed
	const int kBuffer = min(crymath::clamp(CRendererCVars::CV_r_HairStrands_KBuffer, 1, 16), kHairStrandsTierKBuffer[crymath::clamp(CRendererCVars::CV_r_HairStrands_Tier, 0, 3)]);
	// End of Code Modification - Strand Hair Resolve Speed
	const Vec4 resolveParams(float(width), float(kBuffer), // Code Modification - Strand Hair Resolve Speed
	                         CRendererCVars::CV_r_HairStrands_Debug == 2 ? 1.0f : 0.0f, 1.0f / max(camera.GetFarPlane(), 0.01f));
	pass.BeginConstantUpdate();
	pass.SetConstant(resolveParamsName, resolveParams);
	pass.SetConstant(motionParamsName, motionParams); // Code Modification - Strand Hair Strand Motion
	// Code Modification - Strand Hair Opaque Cull
	static CCryNameR cullParamsName("g_HairCullParams");
	pass.SetConstant(cullParamsName, Vec4(bCullOut ? 1.0f : 0.0f, float(cullStamp), kHairStrandsCullTransmittance, 0.0f));
	// End of Code Modification - Strand Hair Opaque Cull
	// Code Modification - Strand Hair Fog
	static CCryNameR fogParamsName("g_HairFogParams");
	pass.SetConstant(fogParamsName, Vec4(bFog ? 1.0f : 0.0f, bVolumetricFog ? 1.0f : 0.0f, 0.0f, 0.0f));
	// End of Code Modification - Strand Hair Fog
	// Code Modification - Strand Hair Tiled Raster: The tile pass resolved the hair; the composite blends it over the scene.
	if (bTiled)
	{
		PROFILE_LABEL_SCOPE("HAIR_STRANDS_COMPOSITE");
		auto& composite = m_passComposite;
		composite.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
		composite.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
		composite.SetTechnique(m_pResolveShader, CCryNameTSCRC("HairStrandsComposite"), bVolumetricFog ? g_HWSR_MaskBit[HWSR_VOLUMETRIC_FOG] : 0);
		composite.SetState(GS_NODEPTHTEST | GS_BLSRC_ONE | GS_BLDST_SRCALPHA);
		composite.SetRenderTarget(0, pHDRTarget);
		composite.SetBuffer(0, &m_listHeads);
		if (pVolumetricFog)
			pVolumetricFog->BindVolumetricFogResources(composite, 2, 0);
		composite.SetTexture(5, m_pHairColor);
		composite.SetTexture(6, m_pHairFogDepth);
		composite.SetRequirePerViewConstantBuffer(true);
		composite.SetScissor(bHairRect, hairRect);
		composite.BeginConstantUpdate();
		composite.SetConstant(resolveParamsName, resolveParams);
		composite.SetConstant(fogParamsName, Vec4(bFog ? 1.0f : 0.0f, bVolumetricFog ? 1.0f : 0.0f, 0.0f, 0.0f));
		composite.Execute();
	}
	else
	// End of Code Modification - Strand Hair Tiled Raster
	{
		PROFILE_LABEL_SCOPE("HAIR_STRANDS_RESOLVE");
		pass.Execute();
		// Code Modification - Strand Hair Opaque Cull: What next frame's raster checks before it trusts the texture.
		if (bCullOut)
		{
			m_cullStamp = cullStamp;
			m_cullFrame = gRenDev->GetRenderFrameID();
			m_cullWidth = width;
			m_cullHeight = height;
			m_cullRect = hairRect;
		}
		// End of Code Modification - Strand Hair Opaque Cull
	}

	// 4. Hair depth where it is more than half opaque, so fog, depth of field and motion blur see the hair (run after the
	// blend, which does not read the linear depth).
	auto& passDepth = m_passDepth;
	// Code Modification - Strand Hair Velocity: The motion vectors go into the object velocity target with the depth.
	CTexture* pVelocity = m_graphicsPipelineResources.m_pTexVelocityObjects[0];
	// End of Code Modification - Strand Hair Velocity
	{
		passDepth.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
		passDepth.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
		passDepth.SetTechnique(m_pResolveShader, CCryNameTSCRC(bMotionTarget ? "HairStrandsDepthVelocity" : "HairStrandsDepth"), 0); // Code Modification - Strand Hair Velocity
		// The device depth is written too: passes that test or upsample against it (clouds, fog volumes) would otherwise
		// draw the sky over the hair in blocks. The hair already passed the depth test, so any nearer test passes.
		const bool bReverseDepth = (RenderView()->GetViewInfo(CCamera::eEye_Left).flags & SRenderViewInfo::eFlags_ReverseDepth) != 0;
		const uint64 depthState = GS_DEPTHWRITE | GS_DEPTHFUNC_LEQUAL;
		passDepth.SetState(bReverseDepth ? ReverseDepthHelper::ConvertDepthFunc(depthState) : depthState);
		passDepth.SetRenderTarget(0, pLinearDepth);
		// Code Modification - Strand Hair Velocity
		// Code Modification - Strand Hair Strand Motion
		passDepth.SetRenderTarget(1, bMotionTarget ? pVelocity : nullptr);
		if (bMotionTarget)
			passDepth.SetTexture(3, m_pHairMotion);
		// End of Code Modification - Strand Hair Strand Motion
		passDepth.SetRequirePerViewConstantBuffer(true);
		// End of Code Modification - Strand Hair Velocity
		passDepth.SetDepthTarget(RenderView()->GetDepthTarget());
		passDepth.SetBuffer(0, &m_listHeads);
		passDepth.SetBuffer(1, &m_listNodes);
		passDepth.SetTexture(2, m_pHairDepth); // Code Modification - Strand Hair Performance
		passDepth.SetScissor(bHairRect, hairRect); // Code Modification - Strand Hair Screen Rect
	}
	passDepth.BeginConstantUpdate();
	passDepth.SetConstant(resolveParamsName, resolveParams);
	passDepth.SetConstant(motionParamsName, motionParams); // Code Modification - Strand Hair Strand Motion
	// Normalized linear depth -> device depth, the inverse of CV_ProjRatio in GraphicsPipeline.cpp.
	{
		const SRenderViewInfo& viewInfo = RenderView()->GetViewInfo(CCamera::eEye_Left);
		const bool bReverse = (viewInfo.flags & SRenderViewInfo::eFlags_ReverseDepth) != 0;
		const float zn = viewInfo.nearClipPlane, zf = viewInfo.farClipPlane;
		static CCryNameR projRatioName("g_HairProjRatio");
		passDepth.SetConstant(projRatioName, Vec4(bReverse ? zn / (zn - zf) : zf / (zf - zn), bReverse ? zn / (zf - zn) : zn / (zn - zf), 0.0f, 0.0f));
	}
	{
		PROFILE_LABEL_SCOPE("HAIR_STRANDS_DEPTH");
		passDepth.Execute();
	}
}

// Code Modification - Strand Hair Skinned Bounds: Whole function is new. World bounds of an instance's hair. Skin-bound hair
// is posed by the skinning palette under the character's transform, so its rest bounds alone stay where the head was in
// the default pose: when the animation moved the head, the opacity maps, the screen rectangle, the LOD and the simulation
// grid were fitted to the wrong place, and the hair outside the opacity maps lost its self-shadow and ambient occlusion
// (flat, with a hard edge where the map ended). The rest bounds are posed by every joint the bindings use instead.
AABB CHairStrandsStage::GetInstanceBounds(const HairStrands::SInstanceSnapshot& instance) const
{
	const AABB& rest = instance.pAsset->bounds;
	if (!instance.pSkinBindings || instance.skinPalette.empty())
		return AABB::CreateTransformedAABB(Matrix34(instance.worldTM), rest);

	SSkinJointSet& jointSet = m_skinJointSets[instance.pSkinBindings.get()];
	if (jointSet.pBindings != instance.pSkinBindings)
	{
		jointSet.pBindings = instance.pSkinBindings;
		std::vector<uint8> used;
		for (const HairStrands::SGpuSkinBinding& binding : *instance.pSkinBindings)
		{
			const uint32 joints[4] = { binding.joints01 & 0xFFFF, binding.joints01 >> 16, binding.joints23 & 0xFFFF, binding.joints23 >> 16 };
			for (int j = 0; j < 4; ++j)
			{
				if (((binding.weights >> (8 * j)) & 0xFF) == 0)
					continue;
				if (joints[j] >= used.size())
					used.resize(joints[j] + 1, 0);
				used[joints[j]] = 1;
			}
		}
		jointSet.joints.clear();
		for (size_t j = 0; j < used.size(); ++j)
		{
			if (used[j])
				jointSet.joints.push_back(uint16(j));
		}
	}

	AABB posed(AABB::RESET);
	for (uint16 joint : jointSet.joints)
	{
		if (joint >= instance.skinPalette.size())
			continue;
		const DualQuat& pose = instance.skinPalette[joint];
		for (int c = 0; c < 8; ++c)
			posed.Add(pose * Vec3((c & 1) ? rest.max.x : rest.min.x, (c & 2) ? rest.max.y : rest.min.y, (c & 4) ? rest.max.z : rest.min.z));
	}
	if (posed.IsReset())
		posed = rest;
	return AABB::CreateTransformedAABB(Matrix34(instance.worldTM), posed);
}
// End of Code Modification - Strand Hair Skinned Bounds

// Code Modification - Strand Hair Tiled Raster: Whole function is new. The layer count view walks the lists, so it keeps
// the list raster.
bool CHairStrandsStage::UseTiledRaster() const
{
	return CRendererCVars::CV_r_HairStrands_TiledRaster > 0 && CRendererCVars::CV_r_HairStrands_Debug != 2;
}
// End of Code Modification - Strand Hair Tiled Raster

// Code Modification - Strand Hair Hardware Raster: Whole function is new.
bool CHairStrandsStage::UseHardwareRaster() const
{
	return CRendererCVars::CV_r_HairStrands_Raster > 0;
}
// End of Code Modification - Strand Hair Hardware Raster

// Code Modification - Strand Hair Opaque Cull: Whole function is new. The compute raster drops the fragments behind the
// hair that was opaque last frame; the tiled and hardware rasters keep every fragment.
bool CHairStrandsStage::UseOpaqueCull() const
{
	return CRendererCVars::CV_r_HairStrands_OpaqueCull > 0 && !UseTiledRaster() && !UseHardwareRaster();
}
// End of Code Modification - Strand Hair Opaque Cull

// Code Modification - Strand Hair Hardware Raster: Whole function is new. The compute raster gives one thread a whole
// segment, so a group waits for its longest, widest segment and most threads idle; here a compute pass projects and
// shades every segment once into a record, then one draw per instance lets the rasterizer find the pixels of a quad
// around each segment, and the pixel shader repeats the compute raster's test and fragment write. The lists, the resolve
// and the look are unchanged.
bool CHairStrandsStage::RasterHardware(uint32 width, uint32 height, CTexture* pLinearDepth, bool bOpacityMaps, bool bTiledLights)
{
	CTiledLightVolumesStage* pTiledLights = m_graphicsPipeline.GetStage<CTiledLightVolumesStage>();
	const uint32 recordFlags = CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS;
	const uint32 recordSize = 4; // uint4 per record, see HairStrandsRaster.cfx

	// 1. Project and shade every segment into its record.
	PROFILE_LABEL_PUSH("HAIR_STRANDS_HW_PREPARE");
	std::vector<SInstancePass*> prepared;
	for (const std::unique_ptr<SInstancePass>& pInstancePass : m_instancePasses)
	{
		SInstancePass& instancePass = *pInstancePass;
		if (!instancePass.pGpu || instancePass.drawSegmentCount == 0)
			continue;
		if (instancePass.hwRecordCapacity < instancePass.drawSegmentCount || !instancePass.hwRecords.IsAvailable())
		{
			// Grown in steps, so a changing LOD does not reallocate every frame.
			const uint32 capacity = (instancePass.drawSegmentCount + 8191u) & ~8191u;
			instancePass.hwRecords.Release();
			instancePass.hwRecords.Create(capacity * recordSize, 4 * sizeof(uint32), DXGI_FORMAT_UNKNOWN, recordFlags, nullptr);
			instancePass.hwRecordCapacity = instancePass.hwRecords.IsAvailable() ? capacity : 0;
			if (!instancePass.hwRecords.IsAvailable())
				continue;
		}
		if (!instancePass.pHwPreparePass)
		{
			instancePass.pHwPreparePass.reset(new CComputeRenderPass(&m_graphicsPipeline));
			instancePass.pHwPreparePass->SetLabel("HAIR_STRANDS_HW_PREPARE");
		}
		CComputeRenderPass& pass = *instancePass.pHwPreparePass;
		pass.SetTechnique(m_pRasterShader, CCryNameTSCRC("HairStrandsHwPrepare"), 0);
		pass.SetBuffer(0, instancePass.pDrawPoints);
		pass.SetBuffer(1, &instancePass.pGpu->shades);
		pass.SetBuffer(2, &instancePass.pGpu->segments);
		pass.SetBuffer(4, bOpacityMaps ? &m_opacityFront : &m_opacityUnused);
		pass.SetBuffer(5, bOpacityMaps ? &m_opacityLayers : &m_opacityUnused);
		for (int c = 0; c < 4; ++c)
			pass.SetTexture(6 + c, m_pCascades[c]);
		pass.SetSampler(0, EDefaultSamplerStates::LinearCompare);
		if (bTiledLights)
		{
			pass.SetBuffer(10, pTiledLights->GetTiledTranspLightMaskBuffer());
			pass.SetBuffer(11, pTiledLights->GetLightShadeInfoBuffer());
			pass.SetTexture(12, pTiledLights->GetSpecularProbeAtlas());
			pass.SetTexture(13, pTiledLights->GetDiffuseProbeAtlas());
			pass.SetTexture(14, pTiledLights->GetProjectedLightAtlas());
			pass.SetSampler(1, EDefaultSamplerStates::TrilinearClamp);
		}
		pass.SetBuffer(15, instancePass.pPreviousPoints ? instancePass.pPreviousPoints : instancePass.pDrawPoints);
		pass.SetOutputUAV(5, &instancePass.hwRecords);
		pass.SetInlineConstantBuffer(8, instancePass.constants.GetDeviceConstantBuffer().get());
		SetDispatchRows(pass, instancePass.drawSegmentCount);
		if (RunCompute(pass))
			prepared.push_back(&instancePass);
	}
	PROFILE_LABEL_POP("HAIR_STRANDS_HW_PREPARE");
	if (prepared.empty())
		return false;

	// 2. Draw six vertices per record into the fragment lists, only inside the hair rectangle (where they are cleared).
	PROFILE_LABEL_SCOPE("HAIR_STRANDS_HW_RASTER");
	D3DViewPort viewport;
	viewport.TopLeftX = viewport.TopLeftY = 0.0f;
	viewport.Width = float(width);
	viewport.Height = float(height);
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;
	m_passHwRaster.SetLabel("HAIR_STRANDS_HW_RASTER");
	m_passHwRaster.SetViewport(viewport);
	m_passHwRaster.SetScissor(true, m_hairRect);
	m_passHwRaster.SetOutputUAV(0, &m_listHeads);
	m_passHwRaster.SetOutputUAV(1, &m_listCounter);
	m_passHwRaster.SetOutputUAV(2, &m_listNodes);
	m_passHwRaster.BeginAddingPrimitives();
	bool bAnyDrawn = false;
	for (SInstancePass* pInstancePass : prepared)
	{
		SInstancePass& instancePass = *pInstancePass;
		CRenderPrimitive& primitive = instancePass.hwPrimitive;
		primitive.SetFlags(CRenderPrimitive::eFlags_None);
		primitive.SetTechnique(m_pRasterShader, CCryNameTSCRC("HairStrandsHw"), 0);
		primitive.SetRenderState(GS_NODEPTHTEST);
		primitive.SetCullMode(eCULL_None);
		primitive.SetCustomVertexStream(~0u, EDefaultInputLayouts::Empty, 0);
		primitive.SetDrawInfo(eptTriangleList, 0, 0, instancePass.drawSegmentCount * 6);
		primitive.SetBuffer(16, &instancePass.hwRecords, EDefaultResourceViews::Default, EShaderStage_Vertex | EShaderStage_Pixel);
		primitive.SetTexture(3, pLinearDepth, EDefaultResourceViews::Default, EShaderStage_Pixel);
		primitive.SetInlineConstantBuffer(EConstantBufferShaderSlot(8), instancePass.constants.GetDeviceConstantBuffer().get(), EShaderStage_Vertex | EShaderStage_Pixel);
		if (primitive.Compile(m_passHwRaster) != CRenderPrimitive::eDirty_None)
			continue;
		bAnyDrawn |= m_passHwRaster.AddPrimitive(&primitive);
	}
	if (bAnyDrawn)
		m_passHwRaster.Execute();
	return bAnyDrawn;
}
// End of Code Modification - Strand Hair Hardware Raster

// Code Modification - Strand Hair Tiled Raster: Whole function is new. The resolve targets (hair depth, motion) moved here
// from Execute, so the tiled raster can write them before the composite; they are also unordered-access textures for it,
// and it adds the hair color and fog depth. Only allocated while hair is drawn (the stage releases them with
// r_HairStrands 0).
bool CHairStrandsStage::PrepareResolveTargets(uint32 width, uint32 height, bool bTiled)
{
	const uint32 flags = FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_UNORDERED_ACCESS;
	auto prepare = [&](CTexture*& pTexture, const char* szName, ETEX_Format format) -> bool
	{
		if (!pTexture || pTexture->GetWidth() != int(width) || pTexture->GetHeight() != int(height) || !CTexture::IsTextureExist(pTexture) ||
		    pTexture->GetDstFormat() != format) // Code Modification - Strand Hair Opaque Cull: the depth target changes format with the cull
		{
			SAFE_RELEASE(pTexture);
			string name;
			name.Format("%s_%ux%u%s", szName, width, height, m_graphicsPipeline.GetUniqueIdentifierName().c_str());
			pTexture = CTexture::GetOrCreateRenderTarget(name.c_str(), width, height, Clr_Transparent, eTT_2D, flags, format);
		}
		return CTexture::IsTextureExist(pTexture);
	};
	// The resolved hair depth, written by the resolve and read by the depth pass.
	// Code Modification - Strand Hair Opaque Cull: With the cull, y holds the cull depth for next frame's raster.
	if (!prepare(m_pHairDepth, "$HairStrandsDepth", !bTiled && UseOpaqueCull() ? eTF_R32G32F : eTF_R32F))
		return false;
	// End of Code Modification - Strand Hair Opaque Cull
	// The screen motion of the opaque hair layer, read by the depth and velocity pass; only while motion vectors are
	// written, except for the tiled raster, which always writes it.
	if ((m_bMotion || bTiled) && !prepare(m_pHairMotion, "$HairStrandsMotion", eTF_R16G16F) && bTiled)
		return false;
	if (!bTiled)
		return true;
	return prepare(m_pHairColor, "$HairStrandsColor", eTF_R16G16B16A16F) && prepare(m_pHairFogDepth, "$HairStrandsFogDepth", eTF_R16F);
}
// End of Code Modification - Strand Hair Tiled Raster

// Code Modification - Strand Hair Opaque Cull: Whole function is new. Whether the resolved depth target holds a cull
// depth at this size (a second channel, written by the resolve).
bool CHairStrandsStage::HasCullDepth(uint32 width, uint32 height) const
{
	return CTexture::IsTextureExist(m_pHairDepth) && m_pHairDepth->GetWidth() == int(width) && m_pHairDepth->GetHeight() == int(height) &&
	       m_pHairDepth->GetDstFormat() == eTF_R32G32F;
}
// End of Code Modification - Strand Hair Opaque Cull

// Code Modification - Strand Hair Tiled Raster: Whole function is new. Bins every instance's segments into screen tiles,
// then draws and resolves each tile in group memory (HairStrandsRaster.cfx); the shared passes use the first drawn
// instance's constants, whose tiled and camera values every instance shares.
bool CHairStrandsStage::RasterTiled(uint32 width, uint32 height, CTexture* pLinearDepth, bool bOpacityMaps, bool bTiledLights)
{
	PROFILE_LABEL_SCOPE("HAIR_STRANDS_TILED");
	SInstancePass* pFirst = nullptr;
	for (const std::unique_ptr<SInstancePass>& pInstancePass : m_instancePasses)
	{
		if (pInstancePass->pGpu && pInstancePass->drawSegmentCount > 0)
		{
			pFirst = pInstancePass.get();
			break;
		}
	}
	const uint32 tilesAcross = uint32(pFirst ? pFirst->constants->tiledRect.z : 0.0f);
	const uint32 tilesDown = uint32(pFirst ? pFirst->constants->tiledRect.w : 0.0f);
	const uint32 rectTiles = tilesAcross * tilesDown;
	if (!pFirst || rectTiles == 0 || m_tiledSegments == 0)
		return false;

	// Buffers: the records follow the capacity in the constants, the tile data covers the screen.
	const uint32 typedFlags = CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS;
	if (m_tiledBufferRecords != m_tiledRecordCapacity || !m_tiledRecords.IsAvailable())
	{
		m_tiledRecords.Release();
		m_tileBins.Release();
		m_tiledRecords.Create(m_tiledRecordCapacity * 3, 4 * sizeof(uint32), DXGI_FORMAT_UNKNOWN, CDeviceObjectFactory::USAGE_STRUCTURED | typedFlags, nullptr);
		m_tileBins.Create(m_tiledRecordCapacity * kHairStrandsTilesPerRecord, sizeof(uint32), DXGI_FORMAT_R32_UINT, typedFlags, nullptr);
		m_tiledBufferRecords = m_tiledRecordCapacity;
	}
	const uint32 tileCount = ((width + kHairStrandsTileSize - 1) / kHairStrandsTileSize) * ((height + kHairStrandsTileSize - 1) / kHairStrandsTileSize);
	if (m_tileCount != tileCount || !m_tileData.IsAvailable())
	{
		m_tileData.Release();
		m_tileData.Create(tileCount * 3, sizeof(uint32), DXGI_FORMAT_R32_UINT, typedFlags, nullptr);
		m_tileCount = tileCount;
	}
	if (!m_tiledCounters.IsAvailable())
		m_tiledCounters.Create(2, sizeof(uint32), DXGI_FORMAT_R32_UINT, typedFlags, nullptr);
	if (!m_tiledRecords.IsAvailable() || !m_tileBins.IsAvailable() || !m_tileData.IsAvailable() || !m_tiledCounters.IsAvailable())
		return false;
	CConstantBuffer* pSharedConstants = pFirst->constants.GetDeviceConstantBuffer().get();

	// 1. Empty the tiles of the hair rectangle.
	m_pPassTiledClear->SetTechnique(m_pRasterShader, CCryNameTSCRC("HairStrandsTiledClear"), 0);
	m_pPassTiledClear->SetOutputUAV(6, &m_tiledCounters);
	m_pPassTiledClear->SetOutputUAV(7, &m_tileData);
	m_pPassTiledClear->SetInlineConstantBuffer(8, pSharedConstants);
	SetDispatchRows(*m_pPassTiledClear, rectTiles);
	if (!RunCompute(*m_pPassTiledClear))
		return false;

	// 2. Project, shade and count every instance's segments in their tiles.
	CTiledLightVolumesStage* pTiledLights = m_graphicsPipeline.GetStage<CTiledLightVolumesStage>();
	bool bAnyBinned = false;
	for (const std::unique_ptr<SInstancePass>& pInstancePass : m_instancePasses)
	{
		if (!pInstancePass->pGpu || pInstancePass->drawSegmentCount == 0)
			continue;
		CComputeRenderPass& pass = *pInstancePass->pBinPass;
		pass.SetTechnique(m_pRasterShader, CCryNameTSCRC("HairStrandsBin"), 0);
		pass.SetBuffer(0, pInstancePass->pDrawPoints);
		pass.SetBuffer(1, &pInstancePass->pGpu->shades);
		pass.SetBuffer(2, &pInstancePass->pGpu->segments);
		pass.SetBuffer(4, bOpacityMaps ? &m_opacityFront : &m_opacityUnused);
		pass.SetBuffer(5, bOpacityMaps ? &m_opacityLayers : &m_opacityUnused);
		for (int c = 0; c < 4; ++c)
			pass.SetTexture(6 + c, m_pCascades[c]);
		pass.SetSampler(0, EDefaultSamplerStates::LinearCompare);
		if (bTiledLights)
		{
			pass.SetBuffer(10, pTiledLights->GetTiledTranspLightMaskBuffer());
			pass.SetBuffer(11, pTiledLights->GetLightShadeInfoBuffer());
			pass.SetTexture(12, pTiledLights->GetSpecularProbeAtlas());
			pass.SetTexture(13, pTiledLights->GetDiffuseProbeAtlas());
			pass.SetTexture(14, pTiledLights->GetProjectedLightAtlas());
			pass.SetSampler(1, EDefaultSamplerStates::TrilinearClamp);
		}
		pass.SetBuffer(15, pInstancePass->pPreviousPoints ? pInstancePass->pPreviousPoints : pInstancePass->pDrawPoints);
		pass.SetOutputUAV(5, &m_tiledRecords);
		pass.SetOutputUAV(6, &m_tiledCounters);
		pass.SetOutputUAV(7, &m_tileData);
		pass.SetInlineConstantBuffer(8, pInstancePass->constants.GetDeviceConstantBuffer().get());
		SetDispatchRows(pass, pInstancePass->drawSegmentCount);
		bAnyBinned |= RunCompute(pass);
	}
	if (!bAnyBinned)
		return false;

	// 3. Give every tile its bin range, then write the records into the bins.
	m_pPassTiledOffset->SetTechnique(m_pRasterShader, CCryNameTSCRC("HairStrandsTiledOffset"), 0);
	m_pPassTiledOffset->SetOutputUAV(6, &m_tiledCounters);
	m_pPassTiledOffset->SetOutputUAV(7, &m_tileData);
	m_pPassTiledOffset->SetInlineConstantBuffer(8, pSharedConstants);
	SetDispatchRows(*m_pPassTiledOffset, rectTiles);
	if (!RunCompute(*m_pPassTiledOffset))
		return false;
	m_pPassTiledScatter->SetTechnique(m_pRasterShader, CCryNameTSCRC("HairStrandsTiledScatter"), 0);
	m_pPassTiledScatter->SetBuffer(16, &m_tiledRecords);
	m_pPassTiledScatter->SetOutputUAV(5, &m_tileBins);
	m_pPassTiledScatter->SetOutputUAV(6, &m_tiledCounters);
	m_pPassTiledScatter->SetOutputUAV(7, &m_tileData);
	m_pPassTiledScatter->SetInlineConstantBuffer(8, pSharedConstants);
	SetDispatchRows(*m_pPassTiledScatter, min(m_tiledSegments, m_tiledRecordCapacity));
	if (!RunCompute(*m_pPassTiledScatter))
		return false;

	// 4. One group per tile: raster in group memory, blend, write the hair targets and mark the pixels with hair.
	m_pPassTiles->SetTechnique(m_pRasterShader, CCryNameTSCRC("HairStrandsTiled"), 0);
	m_pPassTiles->SetTexture(3, pLinearDepth);
	m_pPassTiles->SetBuffer(16, &m_tiledRecords);
	m_pPassTiles->SetBuffer(17, &m_tileBins);
	m_pPassTiles->SetBuffer(18, &m_tileData);
	m_pPassTiles->SetOutputUAV(0, &m_listHeads);
	m_pPassTiles->SetOutputUAV(1, m_pHairColor);
	m_pPassTiles->SetOutputUAV(2, m_pHairDepth);
	m_pPassTiles->SetOutputUAV(3, m_pHairMotion);
	m_pPassTiles->SetOutputUAV(4, m_pHairFogDepth);
	m_pPassTiles->SetInlineConstantBuffer(8, pSharedConstants);
	m_pPassTiles->SetDispatchSize(rectTiles, 1, 1);
	return RunCompute(*m_pPassTiles);
}
// End of Code Modification - Strand Hair Tiled Raster

// Code Modification - Strand Hair Local Lighting: Whole function is new.
bool CHairStrandsStage::HasTiledLights()
{
	if (CRendererCVars::CV_r_DeferredShadingTiled < CTiledShadingStage::eDeferredMode_1Pass)
		return false;
	CTiledLightVolumesStage* pTiledLights = m_graphicsPipeline.GetStage<CTiledLightVolumesStage>();
	return pTiledLights && pTiledLights->GetTiledTranspLightMaskBuffer()->IsAvailable() && pTiledLights->GetLightShadeInfoBuffer()->IsAvailable()
	       && CTexture::IsTextureExist(pTiledLights->GetSpecularProbeAtlas()) && CTexture::IsTextureExist(pTiledLights->GetDiffuseProbeAtlas())
	       && CTexture::IsTextureExist(pTiledLights->GetProjectedLightAtlas());
}
// End of Code Modification - Strand Hair Local Lighting

// Code Modification - Strand Hair Skin Binding: Whole function is new.
void CHairStrandsStage::SkinInstances()
{
	const int frameId = gRenDev->GetRenderFrameID();
	const uint32 readFlags = CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE;
	for (size_t i = 0; i < m_instances.size() && i < m_instancePasses.size() && m_pSimulateShader; ++i)
	{
		SInstancePass& instancePass = *m_instancePasses[i];
		const HairStrands::SInstanceSnapshot& instance = m_instances[i];
		if (!instancePass.pGpu || !instance.pSkinBindings || instance.skinPalette.empty() || instance.pSkinBindings->size() != instance.pAsset->points.size())
			continue;

		std::unique_ptr<SSkin>& pSkin = m_skins[instance.id];
		if (!pSkin)
		{
			pSkin.reset(new SSkin());
			pSkin->pass.reset(new CComputeRenderPass(&m_graphicsPipeline));
			pSkin->pass->SetLabel("HAIR_STRANDS_SKIN");
		}
		SSkin& skin = *pSkin;
		skin.lastFrame = frameId;
		const uint32 pointCount = uint32(instance.pAsset->points.size());
		if (skin.pBindingsSource != instance.pSkinBindings || !skin.bindings.IsAvailable() || !skin.skinned[0].IsAvailable() || !skin.skinned[1].IsAvailable()) // Code Modification - Strand Hair Motion History
		{
			skin.bindings.Create(pointCount, sizeof(HairStrands::SGpuSkinBinding), DXGI_FORMAT_UNKNOWN, readFlags, instance.pSkinBindings->data());
			// Code Modification - Strand Hair Motion History
			for (int b = 0; b < 2; ++b)
			{
				skin.skinned[b].Create(pointCount, sizeof(HairStrands::SGpuPoint), DXGI_FORMAT_UNKNOWN, readFlags | CDeviceObjectFactory::BIND_UNORDERED_ACCESS, nullptr);
				skin.skinnedFrame[b] = -10;
			}
			// End of Code Modification - Strand Hair Motion History
			skin.pBindingsSource = instance.pSkinBindings;
		}
		const uint32 jointCount = uint32(instance.skinPalette.size());
		if (skin.paletteCapacity < jointCount || !skin.palette.IsAvailable())
		{
			skin.palette.Create(jointCount * 2, sizeof(Vec4), DXGI_FORMAT_UNKNOWN, readFlags | CDeviceObjectFactory::USAGE_CPU_WRITE, nullptr);
			skin.paletteCapacity = jointCount;
		}
		if (!skin.bindings.IsAvailable() || !skin.skinned[0].IsAvailable() || !skin.skinned[1].IsAvailable() || !skin.palette.IsAvailable()) // Code Modification - Strand Hair Motion History
			continue;
		static_assert(sizeof(DualQuat) == 2 * sizeof(Vec4), "The skin palette is read as 2 float4 per joint");
		skin.palette.UpdateBufferContent(instance.skinPalette.data(), jointCount * sizeof(DualQuat));

		SSkinConstants& constants = *skin.constants.operator->();
		for (int row = 0; row < 3; ++row)
			constants.worldRow[row] = instance.worldTM.GetRow4(row);
		constants.counts = Vec4(float(pointCount), float(jointCount), 0.0f, float(kHairStrandsMaxGroupsPerRow * kHairStrandsThreadGroupSize));
		if (skin.constants.IsDeviceBufferAllocated())
			skin.constants.CopyToDevice();
		else
			skin.constants.CreateDeviceBuffer();

		CComputeRenderPass& pass = *skin.pass;
		pass.SetTechnique(m_pSimulateShader, CCryNameTSCRC("HairStrandsSkin"), 0);
		pass.SetBuffer(0, &instancePass.pGpu->points);
		pass.SetBuffer(4, &skin.bindings);
		pass.SetBuffer(5, &skin.palette);
		// Code Modification - Strand Hair Motion History: Write the other buffer than last frame.
		skin.skinnedCurrent ^= 1;
		const int skinnedPrevious = skin.skinnedCurrent ^ 1;
		pass.SetOutputUAV(4, &skin.skinned[skin.skinnedCurrent]);
		// End of Code Modification - Strand Hair Motion History
		pass.SetInlineConstantBuffer(8, skin.constants.GetDeviceConstantBuffer().get());
		SetDispatchRows(pass, pointCount);
		const bool bSkinned = RunCompute(pass);
		if (bSkinned)
		{
			// Code Modification - Strand Hair Motion History
			instancePass.pDrawPoints = &skin.skinned[skin.skinnedCurrent];
			skin.skinnedFrame[skin.skinnedCurrent] = frameId;
			instancePass.pHistoryPoints = skin.skinnedFrame[skinnedPrevious] == frameId - 1 ? &skin.skinned[skinnedPrevious] : nullptr;
			// Code Modification - Strand Hair Opaque Cull: The skinning writes every point.
			instancePass.pCullHistoryPoints = instancePass.pHistoryPoints;
			instancePass.cullHistorySegments = instancePass.pHistoryPoints ? ~0u : 0u;
			// End of Code Modification - Strand Hair Opaque Cull
			// End of Code Modification - Strand Hair Motion History
			instancePass.bWorldSpace = true;
		}
		if (int(bSkinned) != skin.loggedState)
		{
			CryLogAlways("Strand hair: instance %u %s skinned (%u points, %u joints)", instance.id, bSkinned ? "is" : "is not", pointCount, jointCount);
			skin.loggedState = int(bSkinned);
		}
	}

	for (auto it = m_skins.begin(); it != m_skins.end();)
	{
		if (it->second->lastFrame != frameId)
			it = m_skins.erase(it);
		else
			++it;
	}
}
// End of Code Modification - Strand Hair Skin Binding

// Code Modification - Strand Hair Strand Motion: Whole function is new. Drops the motion histories of instances gone
// for a while.
void CHairStrandsStage::StoreMotionHistory()
{
	const int frameId = gRenDev->GetRenderFrameID();
	// Code Modification - Strand Hair Motion History: The world points are no longer copied: the skinning and the
	// simulation write two buffers in turn and keep last frame's (a copy of every point cost about 1 ms per groom).
	// End of Code Modification - Strand Hair Motion History
	for (auto it = m_motionHistory.begin(); it != m_motionHistory.end();)
	{
		if (frameId - it->second->lastFrame > 100)
			it = m_motionHistory.erase(it);
		else
			++it;
	}
}
// End of Code Modification - Strand Hair Strand Motion
// End of Code Modification - Strand Hair Stage
