// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "Water.h"
// Code Modification - Water Volume Reflection Debug: Publish the actual water color binding to the overlay.
#include "DebugRenderTargets.h"

#include "D3DPostProcess.h"
#include "Common/ReverseDepth.h"
#include "GraphicsPipeline/WaterRipples.h"
#include "GraphicsPipeline/VolumetricFog.h"
#include "GraphicsPipeline/TiledLightVolumes.h"
#include "GraphicsPipeline/TiledShading.h"
#include "GraphicsPipeline/Fog.h"
#include "GraphicsPipeline/ScreenSpaceReflections.h" // Code Modification - RT Reflections Replace SSR
#include "D3D_SVO.h" // Code Modification - Water Reflections: ray traced water reflection
#include "GraphicsPipeline/PlanarReflections/OceanPlanarReflections/OceanPlanarReflectionBlur.h" // Code Modification - Ocean Trace Reflection Blur

//////////////////////////////////////////////////////////////////////////

namespace water
{
// water stage unique parameters
struct SPerPassWater
{
	Matrix44 viewProjPrev;
	Matrix44 reprojectToPrev;
	Matrix44 causticViewProjMatr;
	Vec4     waterRippleLookup;
	Vec4     ssrParams;
	// Code Modification - Water Volume Planar Reflections: Match the water shader's per-view capture payload.
	Matrix44 waterVolumePlanarViewProjection;
	Vec4     waterVolumePlanarPlane;
	Vec4     waterVolumePlanarParams;
	// End of Code Modification - Water Volume Planar Reflections
	// Code Modification - Water Reflections: Must match the end of cbPerPassWater in WaterCommon.cfi.
	Vec4     waterVolumeSsrParams;
	Vec4     waterVolumeDepthTraceParams;
	Vec4     oceanDepthTraceParams;
	Vec4     waterRayTraceParams;
	Vec4     waterVolumeRayTracePlane;
	// End of Code Modification - Water Reflections
	// Code Modification - Ocean Environment Probe: Largest and nearest probe: rgb color, a weight (0 = no probe).
	Vec4     oceanEnvProbeParams;
	Vec4     oceanLocalEnvProbeParams;
	// End of Code Modification - Ocean Environment Probe
	Vec4     oceanSsrSkyParams; // Code Modification - Ocean SSR Sky: x = 1 when the SSR shows the sky.
};

// fog parameters
struct SPerPassFog
{
	Vec4  vfParams;      // PB_VolumetricFogParams
	Vec4  vfRampParams;  // PB_VolumetricFogRampParams
	Vec4  vfSunDir;      // PB_VolumetricFogSunDir
	Vec3  vfColGradBase; // PB_FogColGradColBase
	float padding0;
	Vec3  vfColGradDelta; // PB_FogColGradColDelta
	float padding1;
	Vec4  vfColGradParams; // PB_FogColGradParams
	Vec4  vfColGradRadial; // PB_FogColGradRadial
};

// Volumetric fog shadows
struct SPerPassVolFogShadow
{
	Vec4 volFogShadowDarkening;
	Vec4 volFogShadowDarkeningSunAmb;
};

// voxel-based volumetric fog parameters
struct SPerPassVoxelVolFog
{
	Vec4 vfSamplingParams;           // PB_VolumetricFogSamplingParams
	Vec4 vfDistributionParams;       // PB_VolumetricFogDistributionParams
	Vec4 vfScatteringParams;         // PB_VolumetricFogScatteringParams
	Vec4 vfScatteringBlendParams;    // PB_VolumetricFogScatteringBlendParams
	Vec4 vfScatteringColor;          // PB_VolumetricFogScatteringColor
	Vec4 vfScatteringSecondaryColor; // PB_VolumetricFogScatteringSecondaryColor
	Vec4 vfHeightDensityParams;      // PB_VolumetricFogHeightDensityParams
	Vec4 vfHeightDensityRampParams;  // PB_VolumetricFogHeightDensityRampParams
	Vec4 vfDistanceParams;           // PB_VolumetricFogDistanceParams
	Vec4 vfGlobalEnvProbeParams0;    // PB_VolumetricFogGlobalEnvProbe0
	Vec4 vfGlobalEnvProbeParams1;    // PB_VolumetricFogGlobalEnvProbe1
};

struct SPerPassConstantBuffer
{
	SPerPassWater                             cbPerPassWater;
	SPerPassFog                               cbPerPassFog;
	SPerPassVolFogShadow                      cbVolFogShadow;
	SPerPassVoxelVolFog                       cbVoxVolFog;
	CShadowUtils::SShadowCascadesSamplingInfo cbShadowSampling;
};

struct SPrimitiveConstants
{
	Matrix44 transformMatrix;
};

void GetSnapVector(Vec3& vVector, const float fSnapRange)
{
	Vec3 vSnapped = vVector / fSnapRange;
	vSnapped.Set(floor_tpl(vSnapped.x), floor_tpl(vSnapped.y), floor_tpl(vSnapped.z));
	vSnapped *= fSnapRange;
	vVector = vSnapped;
}
}

//////////////////////////////////////////////////////////////////////////

bool CWaterStage::UpdateCausticsGrid(N3DEngineCommon::SCausticInfo& causticInfo, bool& bVertexUpdated, CRenderer* pRenderer)
{
	// 16 bit index limit, can only do max 256x256 grid.
	// could use hardware tessellation to reduce memory and increase tessellation amount for higher precision.
	const uint32 nCausticMeshWidth = clamp_tpl(CRenderer::CV_r_watervolumecausticsdensity, 16, 255);
	const uint32 nCausticMeshHeight = clamp_tpl(CRenderer::CV_r_watervolumecausticsdensity, 16, 255);

	bVertexUpdated = false;

	// Update the grid mesh if required.
	if ((!causticInfo.m_pCausticQuadMesh || causticInfo.m_nCausticMeshWidth != nCausticMeshWidth || causticInfo.m_nCausticMeshHeight != nCausticMeshHeight))
	{
		// Make sure we aren't recreating the mesh.
		causticInfo.m_pCausticQuadMesh = NULL;

		const uint32 nCausticVertexCount = (nCausticMeshWidth + 1) * (nCausticMeshHeight + 1);
		const uint32 nCausticIndexCount = (nCausticMeshWidth * nCausticMeshHeight) * 6;

		// Store the new resolution and vertex/index counts.
		causticInfo.m_nCausticMeshWidth = nCausticMeshWidth;
		causticInfo.m_nCausticMeshHeight = nCausticMeshHeight;
		causticInfo.m_nVertexCount = nCausticVertexCount;
		causticInfo.m_nIndexCount = nCausticIndexCount;

		// Reciprocal for scaling.
		float fRecipW = 1.0f / (float)nCausticMeshWidth;
		float fRecipH = 1.0f / (float)nCausticMeshHeight;

		// Buffers.
		SVF_P3F_C4B_T2F* pCausticQuads = new SVF_P3F_C4B_T2F[nCausticVertexCount];
		vtx_idx* pCausticIndices = new vtx_idx[nCausticIndexCount];

		// Fill vertex buffer.
		for (uint32 y = 0; y <= nCausticMeshHeight; ++y)
		{
			for (uint32 x = 0; x <= nCausticMeshWidth; ++x)
			{
				pCausticQuads[y * (nCausticMeshWidth + 1) + x].xyz = Vec3(((float)x) * fRecipW, ((float)y) * fRecipH, 0.0f);
			}
		}

		// Fill index buffer.
		for (uint32 y = 0; y < nCausticMeshHeight; ++y)
		{
			for (uint32 x = 0; x < nCausticMeshWidth; ++x)
			{
				PREFAST_SUPPRESS_WARNING(6386)
				pCausticIndices[(y * (nCausticMeshWidth) + x) * 6] = y * (nCausticMeshWidth + 1) + x;
				pCausticIndices[(y * (nCausticMeshWidth) + x) * 6 + 1] = y * (nCausticMeshWidth + 1) + x + 1;
				pCausticIndices[(y * (nCausticMeshWidth) + x) * 6 + 2] = (y + 1) * (nCausticMeshWidth + 1) + x + 1;
				pCausticIndices[(y * (nCausticMeshWidth) + x) * 6 + 3] = (y + 1) * (nCausticMeshWidth + 1) + x + 1;
				pCausticIndices[(y * (nCausticMeshWidth) + x) * 6 + 4] = (y + 1) * (nCausticMeshWidth + 1) + x;
				pCausticIndices[(y * (nCausticMeshWidth) + x) * 6 + 5] = y * (nCausticMeshWidth + 1) + x;
			}
		}

		// Create the mesh.
		causticInfo.m_pCausticQuadMesh = pRenderer->CreateRenderMeshInitialized(pCausticQuads, nCausticVertexCount, EDefaultInputLayouts::P3F_C4B_T2F, pCausticIndices, nCausticIndexCount, prtTriangleList, "WaterCausticMesh", "WaterCausticMesh");

		// Delete the temporary buffers.
		delete[] pCausticQuads;
		delete[] pCausticIndices;

		bVertexUpdated = true;
	}

	// If we created the mesh, return true.
	if (causticInfo.m_pCausticQuadMesh)
		return true;

	return false;
}

CWaterStage::CWaterStage(CGraphicsPipeline& graphicsPipeline)
	: CGraphicsPipelineStage(graphicsPipeline)
	, m_rainRippleTexIndex(0)
	, m_passWaterNormalGen(&graphicsPipeline)
	, m_passWaterNormalMipmapGen(&graphicsPipeline)
	, m_passWaterCausticsDilation(&graphicsPipeline)
	, m_passBlurWaterCausticsGen0(&graphicsPipeline)
	, m_passBlurWaterCausticsGen1(&graphicsPipeline)
	, m_passDeferredWaterVolumeCaustics(&graphicsPipeline)
	, m_passDeferredOceanCaustics(&graphicsPipeline)
	, m_passOceanDepthTrace(&graphicsPipeline) // Code Modification - Water Reflections
	, m_passOceanRayTraceResolve(&graphicsPipeline) // Code Modification - Water Reflections
	, m_passOceanDepthTraceBlur(&graphicsPipeline) // Code Modification - Ocean Trace Reflection Blur
	, m_passOceanRayTraceBlur(&graphicsPipeline) // Code Modification - Ocean Trace Reflection Blur
	, m_passWaterVolumeRayTraceBlur(&graphicsPipeline) // Code Modification - Water Volume Trace Reflection Blur
	, m_passWaterVolumeRayTraceResolve(&graphicsPipeline) // Code Modification - Water Reflections
	, m_passCopySceneTargetReflection(&graphicsPipeline)
	, m_passCopySSReflection(&graphicsPipeline)
	, m_passWaterReflectionClear(&graphicsPipeline)
	, m_passWaterReflectionMipmapGen(&graphicsPipeline)
	, m_passCopySceneTarget(&graphicsPipeline)
	, m_defaultPerInstanceResources()
	, m_perPassResources()
	, m_frameIdWaterSim(0)
	, m_bWaterNormalGen(false)
	, m_bOceanMaskGen(false)
{
	std::fill(std::begin(m_oceanAnimationParams), std::end(m_oceanAnimationParams), Vec4(0.0f));
}

void CWaterStage::Init()
{
	m_pDefaultPerInstanceResourceSet = GetDeviceObjectFactory().CreateResourceSet(CDeviceResourceSet::EFlags_ForceSetAllState);
	for (uint32 i = 0; i < ePass_Count; ++i)
	{
		m_pPerPassResourceSets[i] = GetDeviceObjectFactory().CreateResourceSet(CDeviceResourceSet::EFlags_ForceSetAllState);
		m_pPerPassCB[i] = gcpRendD3D->m_DevBufMan.CreateConstantBuffer(sizeof(water::SPerPassConstantBuffer));
		if (m_pPerPassCB[i]) m_pPerPassCB[i]->SetDebugName("WaterStage Per-Pass CB");
	}

	CRY_ASSERT(m_pFoamTex == nullptr);
	m_pFoamTex = CTexture::ForNamePtr("%ENGINE%/EngineAssets/Shading/WaterFoam.tif", FT_DONT_STREAM, eTF_Unknown);

	const string fileNamePath = "%ENGINE%/EngineAssets/Textures/Rain/Ripple/ripple";
	const string fileNameExt = "_ddn.tif";
	uint32 index = 1;
	for (auto& pTex : m_pRainRippleTex)
	{
		CRY_ASSERT(pTex == nullptr);
		string fileName = fileNamePath + string().Format("%d", index) + fileNameExt;
		pTex = CTexture::ForNamePtr(fileName.c_str(), FT_DONT_STREAM, eTF_Unknown);
		++index;
	}

	CRY_ASSERT(m_pJitterTex == nullptr);
	m_pJitterTex = CTexture::ForNamePtr("%ENGINE%/EngineAssets/Textures/FogVolShadowJitter.tif", FT_DONT_STREAM, eTF_Unknown);

	CRY_ASSERT(m_pWaterGlossTex == nullptr);
	m_pWaterGlossTex = CTexture::ForNamePtr("%ENGINE%/EngineAssets/Textures/water_gloss.tif", FT_DONT_STREAM, eTF_Unknown);

	CRY_ASSERT(m_pOceanWavesTex == nullptr);
	m_pOceanWavesTex = CTexture::ForNamePtr("%ENGINE%/EngineAssets/Textures/oceanwaves_ddn.tif", FT_DONT_STREAM, eTF_Unknown);

	CRY_ASSERT(m_pOceanCausticsTex == nullptr);
	m_pOceanCausticsTex = CTexture::ForNamePtr("%ENGINE%/EngineAssets/Textures/caustics_sampler.dds", FT_DONT_STREAM, eTF_Unknown);

	std::string waterVolCausticName = "$WaterVolumeCaustics" + m_graphicsPipeline.GetUniqueIdentifierName();
	std::string waterVolCausticTmpName = "$WaterVolumeCausticsTemp" + m_graphicsPipeline.GetUniqueIdentifierName();
	m_pVolumeCausticsRT = CTexture::GetOrCreateTextureObject(waterVolCausticName.c_str(), 0, 0, 1, eTT_2D, /*FT_DONT_RELEASE |*/ FT_DONT_STREAM | FT_USAGE_RENDERTARGET, eTF_Unknown, TO_WATERVOLUMECAUSTICSMAP);
	m_pVolumeCausticsTempRT = CTexture::GetOrCreateTextureObject(waterVolCausticTmpName.c_str(), 0, 0, 1, eTT_2D, /*FT_DONT_RELEASE |*/ FT_DONT_STREAM | FT_USAGE_RENDERTARGET, eTF_Unknown, TO_WATERVOLUMECAUSTICSMAPTEMP);

	CConstantBufferPtr pCB = gcpRendD3D->m_DevBufMan.CreateConstantBuffer(sizeof(water::SPrimitiveConstants));
	if (pCB) pCB->SetDebugName("WaterStage Deferred-OceanStencil Per-Primitive CB");

	m_deferredOceanStencilPrimitive[0].SetInlineConstantBuffer(eConstantBufferShaderSlot_PerPrimitive, pCB, EShaderStage_Vertex);
	m_deferredOceanStencilPrimitive[1].SetInlineConstantBuffer(eConstantBufferShaderSlot_PerPrimitive, pCB, EShaderStage_Vertex);

	m_aniso8xClampSampler      = CDeviceObjectFactory::GetOrCreateSamplerStateHandle(SSamplerState(FILTER_ANISO2X, eSamplerAddressMode_Clamp, eSamplerAddressMode_Clamp, eSamplerAddressMode_Clamp, 0x0));
	m_aniso16xWrapSampler       = CDeviceObjectFactory::GetOrCreateSamplerStateHandle(SSamplerState(FILTER_ANISO16X, eSamplerAddressMode_Wrap, eSamplerAddressMode_Wrap, eSamplerAddressMode_Wrap, 0x0));
	m_linearCompareClampSampler = CDeviceObjectFactory::GetOrCreateSamplerStateHandle(SSamplerState(FILTER_LINEAR, eSamplerAddressMode_Clamp, eSamplerAddressMode_Clamp, eSamplerAddressMode_Clamp, 0x0, true));
	m_linearMirrorSampler       = CDeviceObjectFactory::GetOrCreateSamplerStateHandle(SSamplerState(FILTER_LINEAR, eSamplerAddressMode_Mirror, eSamplerAddressMode_Clamp, eSamplerAddressMode_Clamp, 0x0));

	PrepareDefaultPerInstanceResources();
	for (uint32 i = 0; i < ePass_Count; ++i)
		UpdatePerPassResources(true, EPass(i));

	// Create resource layout
	m_pResourceLayout = CreateScenePassLayout(m_perPassResources[ePass_WaterSurface]);

	// Freeze resource-set layout (assert will fire when violating the constraint)
	for (uint32 i = 0; i < ePass_Count; ++i)
		m_perPassResources[i].AcceptChangedBindPoints();

	// TODO: move a texture to local member variable.
	//CRY_ASSERT(CTexture::IsTextureExist(CRendererResources::s_ptexWaterCaustics[0])); // this can fail because CRendererResources::s_ptexWaterCaustics[0] is null when launching the engine with r_watervolumecaustics=0.
	CRY_ASSERT(CTexture::IsTextureExist(m_graphicsPipelineResources.m_pTexWaterVolumeRefl[0]));

	m_passOceanMaskGen.SetLabel("OCEAN_MASK_GEN");
	m_passOceanMaskGen.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_passOceanMaskGen.SetPassResources(m_pResourceLayout, m_pPerPassResourceSets[ePass_OceanMaskGen]);

	m_passWaterFogVolumeBeforeWater.SetLabel("WATER_FOG_VOLUME_BEFORE_WATER");
	m_passWaterFogVolumeBeforeWater.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_passWaterFogVolumeBeforeWater.SetPassResources(m_pResourceLayout, m_pPerPassResourceSets[ePass_FogVolume]);

	m_passWaterFogVolumeAfterWater.SetLabel("WATER_FOG_VOLUME_AFTER_WATER");
	m_passWaterFogVolumeAfterWater.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_passWaterFogVolumeAfterWater.SetPassResources(m_pResourceLayout, m_pPerPassResourceSets[ePass_FogVolume]);

	m_passWaterReflectionGen.SetLabel("WATER_VOLUME_REFLECTION_GEN");
	m_passWaterReflectionGen.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_passWaterReflectionGen.SetPassResources(m_pResourceLayout, m_pPerPassResourceSets[ePass_ReflectionGen]);

	m_passWaterSurface.SetLabel("WATER_SURFACE");
	m_passWaterSurface.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_passWaterSurface.SetPassResources(m_pResourceLayout, m_pPerPassResourceSets[ePass_WaterSurface]);

	m_passWaterCausticsSrcGen.SetLabel("WATER_VOLUME_CAUSTICS_SRC_GEN");
	m_passWaterCausticsSrcGen.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_passWaterCausticsSrcGen.SetPassResources(m_pResourceLayout, m_pPerPassResourceSets[ePass_CausticsGen]);

	// Code Modification - Water Wireframe Debug: Shares the water-surface per-pass resources; the
	// real targets are assigned in Update() and exchanged for the debug view targets when drawing.
	m_passWaterDebugWireframe.SetLabel("WATER_DEBUG_WIREFRAME");
	m_passWaterDebugWireframe.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_passWaterDebugWireframe.SetPassResources(m_pResourceLayout, m_pPerPassResourceSets[ePass_WaterSurface]);
	// End of Code Modification - Water Wireframe Debug

	for (uint i = 0; i < MAX_GPU_NUM; i++)
		m_prevViewProj[i] = IDENTITY;
}

void CWaterStage::OnCVarsChanged(const CCVarUpdateRecorder& cvarUpdater)
{
	bool causticsHasChanged = false;

	int32 caustics = CRendererCVars::CV_r_watercaustics;
	int32 causticsDeferred = CRendererCVars::CV_r_watercausticsdeferred;
	int32 volumeCaustics = CRendererCVars::CV_r_watervolumecaustics;

	if (auto pVar = cvarUpdater.GetCVar("r_WaterCaustics"))
	{
		caustics = pVar->intValue;
		causticsHasChanged = true;
	}

	if (auto pVar = cvarUpdater.GetCVar("r_WaterCausticsDeferred"))
	{
		causticsDeferred = pVar->intValue;
		causticsHasChanged = true;
	}

	if (auto pVar = cvarUpdater.GetCVar("r_WaterVolumeCaustics"))
	{
		volumeCaustics = pVar->intValue;
		causticsHasChanged = true;
	}

	if (causticsHasChanged)
	{
		const bool hasCaustics = caustics && causticsDeferred && volumeCaustics;
		const int renderWidth = m_graphicsPipeline.GetRenderResolution().x;
		const int renderHeight = m_graphicsPipeline.GetRenderResolution().y;
		PrepareVolumeCausticsRenderTargets(hasCaustics, renderWidth, renderHeight);
	}
}

void CWaterStage::Update()
{
	CRenderView* pRenderView = RenderView();
	const SRenderViewport& viewport = pRenderView->GetViewport();

	// Code Modification - Water Fog Froxels: Select the water media of the volumetric fog froxels for this frame before
	// the per pass constants below read the ocean flag and before the water render elements compile. Values 0 and 1 of
	// r_WaterVolumeFogShadows / r_OceanFogShadows leave on the first test.
	if (auto* pVolFogStage = m_graphicsPipeline.GetStage<CVolumetricFogStage>())
		pVolFogStage->PrepareWaterFogFroxels();
	// End of Code Modification - Water Fog Froxels

	auto* pCTexture = m_graphicsPipelineResources.m_pTexHDRTarget;
	auto* pZTexture = RenderView()->GetDepthTarget();

	auto& waterRenderItems = pRenderView->GetRenderItems(EFSLIST_WATER);
	auto& waterVolumeRenderItems = pRenderView->GetRenderItems(EFSLIST_WATER_VOLUMES);
	const bool isEmpty = waterRenderItems.empty() && waterVolumeRenderItems.empty();

	// Create Domain Shader Texture
	// NOTE: textures which are static uniform (with path in the code) are assigned before
	// the render-element is called, so if the render element allocated the required textures
	// then they will not make it into the first draw of the shader, and are 0 instead
	if (!isEmpty && !CTexture::IsTextureExist(CRendererResources::s_ptexWaterOcean))
	{
		CRendererResources::s_ptexWaterOcean->Create2DTexture(nGridSize, nGridSize, 1, FT_DONT_RELEASE | FT_NOMIPS, nullptr, eTF_R32G32B32A32F);
	}

	// Activate normal generation
	m_bWaterNormalGen = (gRenDev->EF_GetRenderQuality() >= eRQ_Medium && !isEmpty) ? true : false;
	m_bOceanMaskGen   = (gRenDev->EF_GetRenderQuality() >= eRQ_High) ? true : false;

	// Dynamic dependencies besides dimensions, re-call de-/allocation code
	Resize(pZTexture->GetWidth(), pZTexture->GetHeight());

	// Code Modification - Water Reflections: Allocate the depth trace target and switch the water-volume reflection format
	// before the per-pass resources bind them, so this frame already sees the right textures.
	UpdateWaterReflectionTargets(pZTexture->GetWidth(), pZTexture->GetHeight());
	// End of Code Modification - Water Reflections

	for (uint32 i = 0; i < ePass_Count; ++i)
		UpdatePerPassResources(false, EPass(i));

	if (m_bOceanMaskGen)
	{
		m_passOceanMaskGen.SetViewport(viewport);
		m_passOceanMaskGen.SetRenderTargets(pZTexture, m_pOceanMaskTex);
	}

	m_passWaterFogVolumeBeforeWater.SetViewport(viewport);
	m_passWaterFogVolumeBeforeWater.SetRenderTargets(pZTexture, pCTexture);

	m_passWaterSurface.SetViewport(viewport);
	m_passWaterSurface.SetRenderTargets(pZTexture, pCTexture);

	m_passWaterFogVolumeAfterWater.SetViewport(viewport);
	m_passWaterFogVolumeAfterWater.SetRenderTargets(pZTexture, pCTexture);

	// Code Modification - Water Wireframe Debug: Match the formats of the debug view, which draws
	// into the view color target with a scene-format depth target (see CSceneCustomStage::Update).
	m_passWaterDebugWireframe.SetViewport(viewport);
	m_passWaterDebugWireframe.SetRenderTargets(pZTexture, pRenderView->GetColorTarget());
	// End of Code Modification - Water Wireframe Debug

	// TODO: looks something wrong between rect and viewport?
	{
		const int32 frameID = pRenderView->GetFrameId();
		const int32 currWaterVolID = GetCurrentFrameID(frameID);

		// TODO: Is m_CurDownscaleFactor needed for new graphics pipeline?
		const auto& downscaleFactor = gRenDev->GetRenderQuality().downscaleFactor;
		const int32 nWidth  = int32(m_graphicsPipelineResources.m_pTexWaterVolumeRefl[currWaterVolID]->GetWidth () * (downscaleFactor.x));
		const int32 nHeight = int32(m_graphicsPipelineResources.m_pTexWaterVolumeRefl[currWaterVolID]->GetHeight() * (downscaleFactor.y));

		// TODO: looks something wrong between rect and viewport?
		D3DViewPort viewport = { 0.0f, float(m_graphicsPipelineResources.m_pTexWaterVolumeRefl[currWaterVolID]->GetHeight() - nHeight), float(nWidth), float(nHeight), 0.0f, 1.0f };

		m_passWaterReflectionGen.SetViewport(viewport);
		m_passWaterReflectionGen.SetRenderTargets(m_graphicsPipelineResources.m_pTexSceneDepthScaled[0], m_graphicsPipelineResources.m_pTexWaterVolumeRefl[currWaterVolID]);
	}

	if (CTexture::IsTextureExist(m_pVolumeCausticsRT)
		&& CTexture::IsTextureExist(m_pVolumeCausticsTempRT)
		&& CRenderer::CV_r_watercaustics
		&& CRenderer::CV_r_watercausticsdeferred
		&& CRenderer::CV_r_watervolumecaustics)
	{
		const int width  = m_pVolumeCausticsRT->GetWidth();
		const int height = m_pVolumeCausticsRT->GetHeight();

		const SRenderViewport viewportCaustics(0, 0, width, height);

		m_passWaterCausticsSrcGen.SetViewport(viewportCaustics);
		m_passWaterCausticsSrcGen.SetRenderTargets(m_graphicsPipelineResources.m_pTexSceneDepthScaled[0], m_pVolumeCausticsRT);

		CClearSurfacePass::Execute(m_pVolumeCausticsRT, Clr_Transparent);
	}

	if (m_bOceanMaskGen)
		CClearSurfacePass::Execute(m_pOceanMaskTex, Clr_Transparent);
}

bool CWaterStage::UpdateRenderPasses()
{
	bool result = true;

	m_bOceanMaskGen = (gRenDev->EF_GetRenderQuality() >= eRQ_High) ? true : false;
	
	if (m_bOceanMaskGen)
	{
		result &= m_passOceanMaskGen.UpdateDeviceRenderPass();
	}

	result &= m_passWaterFogVolumeBeforeWater.UpdateDeviceRenderPass();
	result &= m_passWaterSurface.UpdateDeviceRenderPass();
	result &= m_passWaterFogVolumeAfterWater.UpdateDeviceRenderPass();
	// Code Modification - Water Wireframe Debug: Keep the debug wireframe render pass current.
	result &= m_passWaterDebugWireframe.UpdateDeviceRenderPass();
	// End of Code Modification - Water Wireframe Debug

	// TODO: looks something wrong between rect and viewport?
	{
		result &= m_passWaterReflectionGen.UpdateDeviceRenderPass();
	}

	if (CTexture::IsTextureExist(m_pVolumeCausticsRT)
		&& CTexture::IsTextureExist(m_pVolumeCausticsTempRT)
		&& CRenderer::CV_r_watercaustics
		&& CRenderer::CV_r_watercausticsdeferred
		&& CRenderer::CV_r_watervolumecaustics)
	{
		result &= m_passWaterCausticsSrcGen.UpdateDeviceRenderPass();
	}

	return result;
}

bool CWaterStage::UpdatePerPassResourceSet()
{
	bool result = true;

	for (uint32 passId = 0; passId < ePass_Count; ++passId)
	{
		auto& resources = m_perPassResources[passId];
		auto& pResourceSet = m_pPerPassResourceSets[passId];

		CRY_ASSERT(!resources.HasChangedBindPoints()); // Cannot change resource layout after init. It is baked into the shaders
		result &= pResourceSet->Update(resources);
	}

	return result;
}

void CWaterStage::Prepare()
{
	if (m_defaultPerInstanceResources.HasChanged())
	{
		PrepareDefaultPerInstanceResources();

		// prepare resources early to avoid assert during initial upload. TODO: should not be necessary
		auto pGraphicsInterface = GetDeviceObjectFactory().GetCoreCommandList().GetGraphicsInterface();
		pGraphicsInterface->PrepareResourcesForUse(EResourceLayoutSlot_PerDrawExtraRS, m_pDefaultPerInstanceResourceSet.get());
	}
}

void CWaterStage::Resize(int renderWidth, int renderHeight)
{
	const uint32 flags = FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_RENDERTARGET;

	std::string oceanMaskName = "$OceanMask" + m_graphicsPipeline.GetUniqueIdentifierName();
	m_pOceanMaskTex = CTexture::GetOrCreateTextureObjectPtr(oceanMaskName.c_str(), renderWidth, renderHeight, 1, eTT_2D, flags, eTF_R8);
	if (m_pOceanMaskTex)
	{
		const bool shouldApplyMaskGen = m_bOceanMaskGen;

		// Create/release the displacement texture on demand
		if (!shouldApplyMaskGen && CTexture::IsTextureExist(m_pOceanMaskTex))
			m_pOceanMaskTex->ReleaseDeviceTexture(false);
		else if (shouldApplyMaskGen && (m_pOceanMaskTex->Invalidate(renderWidth, renderHeight, eTF_R8) || !CTexture::IsTextureExist(m_pOceanMaskTex)))
			m_pOceanMaskTex->CreateRenderTarget(eTF_R8G8B8A8, Clr_Transparent);
	}

	const bool createCaustics = (CRenderer::CV_r_watervolumecaustics && CRenderer::CV_r_watercaustics && CRenderer::CV_r_watercausticsdeferred);
	PrepareVolumeCausticsRenderTargets(createCaustics, renderWidth, renderHeight);
}

void CWaterStage::ExecuteWaterVolumeCaustics()
{
	FUNCTION_PROFILER_RENDERER();

	CRenderView* pRenderView = RenderView();
	CRY_ASSERT(pRenderView);

	if (pRenderView->IsRecursive())
		return;

	// must be called before all render passes in water stage.
	Prepare();

	CD3D9Renderer* const RESTRICT_POINTER rd = gcpRendD3D;

	const bool bWaterRipple = (m_graphicsPipeline.GetRenderFlags() & SHDF_ALLOWPOSTPROCESS) != 0;
	auto* pWaterRipplesStage = m_graphicsPipeline.GetStage<CWaterRipplesStage>();
	auto threadID = gRenDev->GetRenderThreadID();

	const auto& waterRenderItems = pRenderView->GetRenderItems(EFSLIST_WATER);
	const auto& waterVolumeRenderItems = pRenderView->GetRenderItems(EFSLIST_WATER_VOLUMES);
	const bool bEmpty = waterRenderItems.empty() && waterVolumeRenderItems.empty();

	// process water ripples
	if (pWaterRipplesStage)
	{
		if (!bEmpty && bWaterRipple)
		{
			pWaterRipplesStage->Execute();
		}
	}

	// generate normal texture for water volumes and ocean.
	if (m_bWaterNormalGen && pRenderView->GetCurrentEye() == CCamera::eEye_Left)
	{
		ExecuteWaterNormalGen();
	}

	// Needed by ePass_FogVolume and ExecuteDeferredOceanCaustics()
	{
		N3DEngineCommon::SOceanInfo& OceanInfo = gcpRendD3D->m_p3DEngineCommon[threadID].m_OceanInfo;
		const bool bOceanVolumeVisible = (OceanInfo.m_nOceanRenderFlags & OCR_OCEANVOLUME_VISIBLE) != 0;

		if (m_bOceanMaskGen && bOceanVolumeVisible)
			ExecuteOceanMaskGen();
	}

	// Check if there are any water volumes that have caustics enabled
	bool isEmpty = bEmpty;
	if (!bEmpty)
	{
		auto& RESTRICT_REFERENCE RI = pRenderView->GetRenderItems(EFSLIST_WATER);

		int32 curRI = 0;
		int32 endRI = RI.size();

		isEmpty = true;

		while (curRI < endRI)
		{
			CRenderElement* pRE = RI[curRI++].pElem;
			if (pRE->m_Type == eDATA_WaterVolume
			    && ((CREWaterVolume*)pRE)->m_pParams
			    && ((CREWaterVolume*)pRE)->m_pParams->m_caustics == true)
			{
				isEmpty = false;
				break;
			}
		}
	}

	if (!isEmpty
	    && IsCausticsActive()
	    && CTexture::IsTextureExist(m_pVolumeCausticsRT)
	    && CTexture::IsTextureExist(m_pVolumeCausticsTempRT)
	    && CRenderer::CV_r_watercaustics
	    && CRenderer::CV_r_watercausticsdeferred
	    && CRenderer::CV_r_watervolumecaustics)
	{
		PROFILE_LABEL_SCOPE("WATERVOLUME_CAUSTICS");

		// TODO: move this to local member if it isn't used in other stages.
		// Caustics info.
		N3DEngineCommon::SCausticInfo& causticInfo = rd->m_p3DEngineCommon[threadID].m_CausticInfo;

		// NOTE: caustics gen texture is generated only once if stereo rendering is activated.
		if (pRenderView->GetCurrentEye() == CCamera::eEye_Left)
		{
			ExecuteWaterVolumeCausticsGen(causticInfo);
		}

		if (causticInfo.m_pCausticQuadMesh)
		{
			// NOTE: this function is called instead in CDeferredShading::Render() when tiled deferred shading is disabled.
			const bool bTiledDeferredShading = CRenderer::CV_r_DeferredShadingTiled >= CTiledShadingStage::eDeferredMode_Enabled;
			if (bTiledDeferredShading)
			{
				ExecuteDeferredWaterVolumeCaustics();
			}
		}
	}
}

void CWaterStage::ExecuteDeferredWaterVolumeCaustics()
{
	PROFILE_LABEL_SCOPE("DEFERRED_WATERVOLUME_CAUSTICS");

	auto threadID = gRenDev->GetRenderThreadID();
	CD3D9Renderer* const RESTRICT_POINTER rd = gcpRendD3D;
	N3DEngineCommon::SCausticInfo& causticInfo = rd->m_p3DEngineCommon[threadID].m_CausticInfo;

	auto* pTargetTex = m_graphicsPipelineResources.m_pTexSceneTargetR11G11B10F[1];
	auto& pass = m_passDeferredWaterVolumeCaustics;

	if (pass.IsDirty())
	{
		static CCryNameTSCRC techName = "WaterVolumeCaustics";
		pass.SetTechnique(CShaderMan::s_ShaderDeferredCaustics, techName, 0);

		pass.SetRenderTarget(0, pTargetTex);
		pass.SetState(GS_NODEPTHTEST);

		pass.SetTexture(0, m_graphicsPipelineResources.m_pTexLinearDepth);
		pass.SetTexture(1, m_graphicsPipelineResources.m_pTexSceneNormalsMap);
		pass.SetTexture(2, m_pVolumeCausticsRT);

		pass.SetSampler(0, EDefaultSamplerStates::TrilinearClamp);
		pass.SetSampler(1, EDefaultSamplerStates::PointClamp);

		pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
		pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
		pass.SetRequirePerViewConstantBuffer(true);
	}

	pass.BeginConstantUpdate();

	static CCryNameR paramLightView("mLightView");
	pass.SetConstantArray(paramLightView, (Vec4*)causticInfo.m_mCausticMatr.GetData(), 4);

	pass.Execute();

	auto* pStage = m_graphicsPipeline.GetStage<CTiledLightVolumesStage>();
	pStage->NotifyCausticsVisible();
}

void CWaterStage::ExecuteDeferredOceanCaustics()
{
	FUNCTION_PROFILER_RENDERER();

	auto threadID = gRenDev->GetRenderThreadID();
	CD3D9Renderer* const RESTRICT_POINTER rd = gcpRendD3D;
	I3DEngine* RESTRICT_POINTER pEng = gEnv->p3DEngine;

	const Vec4 causticParams = gEnv->p3DEngine->GetOceanAnimationCausticsParams();
	const float fCausticsHeight = causticParams.y;
	const float fCausticsDepth = causticParams.z;
	const float fCausticsIntensity = causticParams.w;

	N3DEngineCommon::SOceanInfo& OceanInfo = rd->m_p3DEngineCommon[threadID].m_OceanInfo;
	const bool bOceanVolumeVisible = (OceanInfo.m_nOceanRenderFlags & OCR_OCEANVOLUME_VISIBLE) != 0;
	if (!bOceanVolumeVisible || iszero(fCausticsIntensity))
	{
		return;
	}

	PROFILE_LABEL_SCOPE("OCEAN_CAUSTICS");

	// Caustics are done with projection from sun - hence they update too fast with regular
	// sun direction. Use a smooth sun direction update instead to workaround this
	SRenderViewShaderConstants& PF = RenderView()->GetShaderConstants();
	if (PF.nCausticsFrameID != RenderView()->GetFrameId())
	{
		PF.nCausticsFrameID = RenderView()->GetFrameId();

		Vec3 pRealtimeSunDirNormalized = pEng->GetRealtimeSunDirNormalized();

		const float fSnapDot = 0.98f;
		float fDot = fabs(PF.vCausticsCurrSunDir.Dot(pRealtimeSunDirNormalized));
		if (fDot < fSnapDot)
			PF.vCausticsCurrSunDir = pRealtimeSunDirNormalized;

		const float factor = 0.005f;
		PF.vCausticsCurrSunDir += (pRealtimeSunDirNormalized - PF.vCausticsCurrSunDir) * factor * gEnv->pTimer->GetFrameTime();
		PF.vCausticsCurrSunDir.Normalize();
	}

	const float fWatLevel = OceanInfo.m_fWaterLevel;
	const float fCausticsLevel = fWatLevel + fCausticsHeight;
	const Vec4 pCausticsParams = Vec4(CRenderer::CV_r_watercausticsdistance,
	                                  OceanInfo.m_vCausticsParams.z * fCausticsIntensity,
	                                  OceanInfo.m_vCausticsParams.w,
	                                  fCausticsLevel);

	SRenderViewInfo viewInfo[2];
	const size_t viewInfoCount = m_graphicsPipeline.GenerateViewInfo(viewInfo);
	CRY_ASSERT(viewInfoCount > 0);

	static const uint8 stencilReadWriteMask = 0xFF & ~BIT_STENCIL_RESERVED;
	uint8 stencilRef = 0xFF;

	auto* pTargetTex = m_graphicsPipelineResources.m_pTexHDRTarget;
	auto* pDepthTarget = RenderView()->GetDepthTarget();

	// Stencil pre-pass
	if (CRenderer::CV_r_watercausticsdeferred == 2)
	{
		Matrix34 mLocal[2];
		const float fDist = sqrtf((pCausticsParams.x * 5.0f) * 13.333f); // Hard cut off when caustic would be attenuated to 0.2 (1/5.0f)
		for (uint32 i = 0; i < viewInfoCount; ++i)
		{
			Vec3 vCamPos = viewInfo[i].cameraOrigin;

			float heightAboveWater = max(0.0f, vCamPos.z - fCausticsLevel);
			const float dist = sqrtf(max((fDist * fDist) - (heightAboveWater * heightAboveWater), 0.0f));

			mLocal[i].SetIdentity();
			mLocal[i].SetScale(Vec3(dist * 2.0f, dist * 2.0f, fCausticsHeight + fCausticsDepth));
			mLocal[i].SetTranslation(Vec3(vCamPos.x - dist, vCamPos.y - dist, fWatLevel - fCausticsDepth));
		}

		static CCryNameTSCRC techName("DeferredOceanCausticsStencil");

		const bool bReverseDepth = (viewInfo[0].flags & SRenderViewInfo::eFlags_ReverseDepth) != 0;
		const uint64 gsDepthFunc = bReverseDepth ? GS_DEPTHFUNC_GEQUAL : GS_DEPTHFUNC_LEQUAL;

		m_graphicsPipeline.m_nStencilMaskRef += 1;
		if (m_graphicsPipeline.m_nStencilMaskRef > STENC_MAX_REF)
		{
			CClearSurfacePass::Execute(pDepthTarget, FRT_CLEAR_STENCIL, Clr_Unused.r, Val_Stencil);
			m_graphicsPipeline.m_nStencilMaskRef = Val_Stencil + 1;
		}

		stencilRef = m_graphicsPipeline.m_nStencilMaskRef;
		CRY_ASSERT(m_graphicsPipeline.m_nStencilMaskRef > 0 && m_graphicsPipeline.m_nStencilMaskRef <= STENC_MAX_REF);

		auto& pass = m_passDeferredOceanCausticsStencil;
		pass.SetDepthTarget(pDepthTarget);
		pass.BeginAddingPrimitives();

		D3DViewPort viewport;
		viewport.TopLeftX = 0.0f;
		viewport.TopLeftY = 0.0f;
		viewport.Width = static_cast<float>(pTargetTex->GetWidth());
		viewport.Height = static_cast<float>(pTargetTex->GetHeight());
		viewport.MinDepth = 0.0f;
		viewport.MaxDepth = 1.0f;
		pass.SetViewport(viewport);

		auto& backFacePrim = m_deferredOceanStencilPrimitive[0];
		if (backFacePrim.IsDirty())
		{
			backFacePrim.SetTechnique(CShaderMan::s_ShaderDeferredCaustics, techName, 0);

			backFacePrim.SetPrimitiveType(CRenderPrimitive::ePrim_UnitBox);

			backFacePrim.SetCullMode(eCULL_Front);
			backFacePrim.SetRenderState(GS_STENCIL | GS_NOCOLMASK_RGBA | gsDepthFunc);

			backFacePrim.SetInlineConstantBuffer(eConstantBufferShaderSlot_PerView, m_graphicsPipeline.GetMainViewConstantBuffer(), EShaderStage_Vertex);
		}

		static const int32 stencilStateBackFace = STENC_FUNC(FSS_STENCFUNC_GEQUAL) |
		                                          STENCOP_FAIL(FSS_STENCOP_KEEP) |
		                                          STENCOP_ZFAIL(FSS_STENCOP_REPLACE) |
		                                          STENCOP_PASS(FSS_STENCOP_KEEP);
		backFacePrim.SetStencilState(stencilStateBackFace, stencilRef, stencilReadWriteMask, stencilReadWriteMask);
		backFacePrim.Compile(pass);

		// Update constant buffer
		{
			auto& constantManager = backFacePrim.GetConstantManager();

			auto constants = constantManager.BeginTypedConstantUpdate<water::SPrimitiveConstants>(eConstantBufferShaderSlot_PerPrimitive, EShaderStage_Vertex);
			constants->transformMatrix = mLocal[0];

			if (viewInfoCount > 1)
			{
				constants.BeginStereoOverride();
				constants->transformMatrix = mLocal[1];
			}

			constantManager.EndTypedConstantUpdate(constants);
		}

		pass.AddPrimitive(&backFacePrim);

		auto& frontFacePrim = m_deferredOceanStencilPrimitive[1];
		if (frontFacePrim.IsDirty())
		{
			frontFacePrim.SetTechnique(CShaderMan::s_ShaderDeferredCaustics, techName, 0);

			frontFacePrim.SetPrimitiveType(CRenderPrimitive::ePrim_UnitBox);

			frontFacePrim.SetCullMode(eCULL_Back);
			frontFacePrim.SetRenderState(GS_STENCIL | GS_NOCOLMASK_RGBA | gsDepthFunc);

			frontFacePrim.SetInlineConstantBuffer(eConstantBufferShaderSlot_PerView, m_graphicsPipeline.GetMainViewConstantBuffer(), EShaderStage_Vertex);
		}

		static const int32 stencilStateFrontFace = STENC_FUNC(FSS_STENCFUNC_GEQUAL) |
		                                           STENCOP_FAIL(FSS_STENCOP_KEEP) |
		                                           STENCOP_ZFAIL(FSS_STENCOP_ZERO) |
		                                           STENCOP_PASS(FSS_STENCOP_KEEP);
		frontFacePrim.SetStencilState(stencilStateFrontFace, stencilRef, stencilReadWriteMask, stencilReadWriteMask);
		frontFacePrim.Compile(pass);
		pass.AddPrimitive(&frontFacePrim);

		pass.Execute();
	}

	// Deferred ocean caustic pass
	{
		auto* pOceanMask = CTexture::IsTextureExist(m_pOceanMaskTex) ? m_pOceanMaskTex.get() : CRendererResources::s_ptexBlack;

		auto& pass = m_passDeferredOceanCaustics;

		if (pass.IsDirty(CRenderer::CV_r_watercausticsdeferred, pOceanMask->GetID()))
		{
			static CCryNameTSCRC techName = "General";
			pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
			pass.SetTechnique(CShaderMan::s_ShaderDeferredCaustics, techName, 0);

			pass.SetRenderTarget(0, pTargetTex);
			pass.SetDepthTarget(pDepthTarget);

			uint64 nRState = GS_NODEPTHTEST
			                | ((CRenderer::CV_r_watercausticsdeferred == 2) ? GS_STENCIL : 0)
			                | (GS_BLSRC_ONE | GS_BLDST_ONEMINUSSRCALPHA);
			pass.SetState(nRState);

			pass.SetTexture(0, m_graphicsPipelineResources.m_pTexLinearDepth);
			pass.SetTexture(1, m_graphicsPipelineResources.m_pTexSceneNormalsMap);
			pass.SetTexture(2, m_pOceanWavesTex);
			pass.SetTexture(3, m_pOceanCausticsTex);
			pass.SetTexture(4, pOceanMask);

			pass.SetSampler(0, EDefaultSamplerStates::TrilinearClamp);
			pass.SetSampler(1, EDefaultSamplerStates::TrilinearWrap);
			pass.SetSampler(2, EDefaultSamplerStates::PointClamp);

			pass.SetRequirePerViewConstantBuffer(true);
		}

		static const int32 stencilStateTest = STENC_FUNC(FSS_STENCFUNC_EQUAL) |
		                                      STENCOP_FAIL(FSS_STENCOP_KEEP) |
		                                      STENCOP_ZFAIL(FSS_STENCOP_KEEP) |
		                                      STENCOP_PASS(FSS_STENCOP_KEEP);
		pass.SetStencilState(stencilStateTest, stencilRef, stencilReadWriteMask, stencilReadWriteMask);

		pass.BeginConstantUpdate();

		static CCryNameR nameCausticParams("vCausticParams");
		pass.SetConstant(nameCausticParams, pCausticsParams);

		float fTime = 0.125f * m_graphicsPipeline.GetAnimationTime().GetSeconds();
		Vec4 vAnimParams(0.06f * fTime, 0.05f * fTime, 0.1f * fTime, -0.11f * fTime);

		static CCryNameR nameAnimParams("vAnimParams");
		pass.SetConstant(nameAnimParams, vAnimParams);

		Vec3 up = Vec3(0, 0, 1);
		Vec3 dirZ = -PF.vCausticsCurrSunDir.GetNormalized();
		Vec3 dirX = up.Cross(dirZ).GetNormalized();
		Vec3 dirY = dirZ.Cross(dirX).GetNormalized();

		Matrix44 lightView;
		lightView.SetIdentity();
		lightView.SetRow(0, dirX);
		lightView.SetRow(1, dirY);
		lightView.SetRow(2, dirZ);

		static CCryNameR nameLightView("mLightView");
		pass.SetConstantArray(nameLightView, (Vec4*)lightView.GetData(), 4);

		pass.Execute();
	}
}

void CWaterStage::ExecuteWaterFogVolumeBeforeTransparent()
{
	FUNCTION_PROFILER_RENDERER();

	const CRenderView* pRenderView = RenderView();
	CRY_ASSERT(pRenderView);

	if (pRenderView->IsRecursive())
		return;

	// render water fog volumes before water.
	ExecuteSceneRenderPass(m_passWaterFogVolumeBeforeWater, ePass_FogVolume, FB_GENERAL | FB_BELOW_WATER, 0, EFSLIST_WATER_VOLUMES);
}

void CWaterStage::Execute()
{
	FUNCTION_PROFILER_RENDERER();

	CRenderView* pRenderView = RenderView();

	PROFILE_LABEL_SCOPE("WATER");

	// TODO: these should be kept in new graphics pipeline when main viewport is rendered.
	CRY_ASSERT(m_graphicsPipeline.GetRenderFlags() & (SHDF_ALLOW_WATER | SHDF_ALLOWPOSTPROCESS));

	const auto& waterRenderItems = pRenderView->GetRenderItems(EFSLIST_WATER);
	const auto& waterVolumeRenderItems = pRenderView->GetRenderItems(EFSLIST_WATER_VOLUMES);
	const bool bEmpty = waterRenderItems.empty() && waterVolumeRenderItems.empty();

	// Pre-process refraction
	if (!bEmpty && CTexture::IsTextureExist(m_graphicsPipelineResources.m_pTexSceneTarget))
	{
		if (CRenderer::CV_r_debugrefraction == 0)
		{
			m_passCopySceneTarget.Execute(m_graphicsPipelineResources.m_pTexHDRTarget, m_graphicsPipelineResources.m_pTexSceneTarget);
		}
		else
		{
			CClearSurfacePass::Execute(m_graphicsPipelineResources.m_pTexSceneTarget, Clr_Debug);
		}
	}

	// generate water volume reflection.
	// Code Modification - Water Reflections: The reflection pass only produces SSR, so it is skipped when the water-volume SSR is off.
	if (IsReflectionActive() && CRenderer::GetWaterVolumeReflectionSSR() > 0)
		ExecuteReflection();

	// The ocean depth trace reads the pre-water opaque depth and the previous frame, so it runs before the surface.
	if (m_bOceanDepthTrace && IsSurfaceActive())
	{
		ExecuteOceanDepthTrace();
		ExecuteOceanTraceReflectionBlur(m_passOceanDepthTraceBlur, m_pOceanDepthTraceRT, m_pOceanTraceBlurRT[0], true, m_oceanTraceBlurScale, Vec2(0.0f, -1.0f)); // Code Modification - Ocean Trace Reflection Blur
	}

	// The ray traced reflection of each family is resolved into the target the surface pass reads.
	for (int family = 0; family < 2; ++family)
	{
		if (m_bWaterRayTrace[family] && IsSurfaceActive())
		{
			ExecuteWaterRayTraceResolve(family);
			// Code Modification - Water Reflections RT Idle: No trace and no held result (no water on screen): nothing changed.
			if (m_bWaterRayTraceIdle[family])
				continue;
			// End of Code Modification - Water Reflections RT Idle
			// Code Modification - Ocean Trace Reflection Blur: Separate target; the resolve output is next frame's history.
			if (family == 0)
				ExecuteOceanTraceReflectionBlur(m_passOceanRayTraceBlur, m_pWaterRayTraceRT[0][m_waterRayTraceWrite[0]], m_pOceanTraceBlurRT[1], false, m_oceanTraceBlurScale, Vec2(0.0f, -1.0f));
			else // Code Modification - Water Volume Trace Reflection Blur
				ExecuteOceanTraceReflectionBlur(m_passWaterVolumeRayTraceBlur, m_pWaterRayTraceRT[1][m_waterRayTraceWrite[1]], m_pOceanTraceBlurRT[2], false, m_waterVolumeTraceBlurScale, m_waterVolumeTraceBlurDir);
			// End of Code Modification - Ocean Trace Reflection Blur
			// Code Modification - Water Reflection Smoothness Blur: Mips of the texture the surface reads (the same choice as the
			// binding), so the surface can blur it by smoothness. Off, or targets without mips, generate nothing.
			if (family == 1 && CRenderer::CV_r_watervolumereflections_smoothness_blur > 0)
			{
				const bool bBlurred = m_waterVolumeTraceBlurScale > 0.0f && CTexture::IsTextureExist(m_pOceanTraceBlurRT[2]);
				const int mipIndex = bBlurred ? 2 : m_waterRayTraceWrite[1];
				CTexture* pMipTarget = bBlurred ? m_pOceanTraceBlurRT[2].get() : m_pWaterRayTraceRT[1][m_waterRayTraceWrite[1]].get();
				if (CTexture::IsTextureExist(pMipTarget) && pMipTarget->GetNumMips() > 1)
				{
					if (!m_pWaterVolumeRayTraceMipmapGen[mipIndex])
						m_pWaterVolumeRayTraceMipmapGen[mipIndex].reset(new CMipmapGenPass(&m_graphicsPipeline));
					m_pWaterVolumeRayTraceMipmapGen[mipIndex]->Execute(pMipTarget);
				}
			}
			// End of Code Modification - Water Reflection Smoothness Blur
		}
	}
	// End of Code Modification - Water Reflections

	// render water volume and ocean surfaces.
	if (IsSurfaceActive())
		ExecuteSceneRenderPass(m_passWaterSurface, ePass_WaterSurface, FB_GENERAL, 0, EFSLIST_WATER);

	// render water fog volumes after water.
	if (IsFogVolumeActive())
		ExecuteSceneRenderPass(m_passWaterFogVolumeAfterWater, ePass_FogVolume, FB_GENERAL, FB_BELOW_WATER, EFSLIST_WATER_VOLUMES);
}

// Code Modification - Water Wireframe Debug: The wireframe debug view (CSceneCustomStage::ExecuteDebugger)
// replaces the normal pipeline, so water render elements are drawn here into its targets.
void CWaterStage::ExecuteDebugWireframe(CTexture* pColorTarget, CTexture* pDepthTarget)
{
	if (!pColorTarget || !pDepthTarget || !IsDebugWireframeActive() || !IsSurfaceActive())
		return;

	PROFILE_LABEL_SCOPE("WATER_DEBUG_WIREFRAME");

	m_passWaterDebugWireframe.SetViewport(RenderView()->GetViewport());
	m_passWaterDebugWireframe.ExchangeRenderTarget(0, pColorTarget);
	m_passWaterDebugWireframe.ExchangeDepthTarget(pDepthTarget);

	ExecuteSceneRenderPass(m_passWaterDebugWireframe, DebugWireframePassID, FB_GENERAL, 0, EFSLIST_WATER);
}

bool CWaterStage::IsDebugWireframeActive()
{
	return gcpRendD3D->GetWireframeMode() != R_SOLID_MODE
		&& (CRendererCVars::CV_r_OceanWireframe != 0 || CRendererCVars::CV_r_WaterVolumeWireframe != 0);
}

bool CWaterStage::CreateDebugWireframePipelineState(DevicePipelineStatesArray& stateArray, const SGraphicsPipelineStateDescription& stateDesc, CGraphicsPipelineStateLocalCache* pStateCache)
{
	stateArray[DebugWireframePassID] = nullptr;

	// Nothing is built while wireframe mode is off, so the normal water path keeps its original cost.
	if (!IsDebugWireframeActive())
		return true;

	// DEBUG0 + DEBUG3 together select the water shaders' flat wireframe output, which skips the
	// reflection/refraction sampling and does not collide with the single debug view modes.
	SGraphicsPipelineStateDescription wireframeDesc = stateDesc;
	wireframeDesc.objectRuntimeMask |= g_HWSR_MaskBit[HWSR_DEBUG0] | g_HWSR_MaskBit[HWSR_DEBUG3];
	wireframeDesc.technique = TTYPE_GENERAL;

	// The runtime mask makes this a distinct cache key, so it never aliases the normal water PSOs.
	DevicePipelineStatesArray wireframeStates;
	if (!pStateCache->Find(wireframeDesc, wireframeStates))
	{
		if (wireframeDesc.shaderItem.m_pShader->GetShaderType() != eST_Water)
			return true; // Non-water shaders are not rendered by the water stage.

		CDeviceGraphicsPSODesc psoDesc(m_pResourceLayout, wireframeDesc);
		if (!CSceneRenderPass::FillCommonScenePassStates(wireframeDesc, psoDesc, m_graphicsPipeline.GetVrProjectionManager()))
			return true; // Technique doesn't exist, so there is nothing to draw.

		// Built here instead of through CreatePipelineState() because the water-surface case there
		// overwrites the render state and binds the HDR surface render pass. The lines are depth
		// tested against the debug depth without writing, so meshes in front still hide them.
		psoDesc.m_pRenderPass = m_passWaterDebugWireframe.GetRenderPass();
		psoDesc.m_RenderState = GS_DEPTHFUNC_LEQUAL | GS_WIREFRAME;
		psoDesc.m_CullMode = eCULL_None;

		// Keep the same permutation flags as the water-surface PSO so only the debug bits differ.
		if (CRenderer::CV_r_DeferredShadingTiled > CTiledShadingStage::eDeferredMode_Off)
			psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_TILED_SHADING];
		psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_SAMPLE4];
		psoDesc.m_RenderState = ReverseDepthHelper::ConvertDepthFunc(psoDesc.m_RenderState);

		wireframeStates[DebugWireframePassID] = GetDeviceObjectFactory().CreateGraphicsPSO(psoDesc);
		if (!wireframeStates[DebugWireframePassID])
			return false;

		pStateCache->Put(wireframeDesc, wireframeStates);
	}

	stateArray[DebugWireframePassID] = wireframeStates[DebugWireframePassID];
	return true;
}
// End of Code Modification - Water Wireframe Debug

bool CWaterStage::CreatePipelineStates(uint32 passMask, DevicePipelineStatesArray& stateArray, const SGraphicsPipelineStateDescription& stateDesc, CGraphicsPipelineStateLocalCache* pStateCache)
{
	if (pStateCache->Find(stateDesc, stateArray))
		return true;

	bool bFullyCompiled = (passMask != 0) ? true : false;

	SGraphicsPipelineStateDescription _stateDesc = stateDesc;

	if (passMask & ePassMask_WaterSurface)
	{
		_stateDesc.technique = TTYPE_GENERAL;
		bFullyCompiled &= CreatePipelineState(stateArray[ePass_WaterSurface], _stateDesc, ePass_WaterSurface, nullptr);
	}

	if (passMask & ePassMask_ReflectionGen)
	{
		_stateDesc.technique = TTYPE_WATERREFLPASS;
		bFullyCompiled &= CreatePipelineState(stateArray[ePass_ReflectionGen], _stateDesc, ePass_ReflectionGen, nullptr);
	}

	if (passMask & ePassMask_FogVolume)
	{
		_stateDesc.technique = TTYPE_GENERAL;
		bFullyCompiled &= CreatePipelineState(stateArray[ePass_FogVolume], _stateDesc, ePass_FogVolume, nullptr);
	}

	if (passMask & ePassMask_CausticsGen)
	{
		if (CRenderer::CV_r_watervolumecaustics && CRenderer::CV_r_watercaustics && CRenderer::CV_r_watercausticsdeferred)
		{
			_stateDesc.technique = TTYPE_WATERCAUSTICPASS;
			bFullyCompiled &= CreatePipelineState(stateArray[ePass_CausticsGen], _stateDesc, ePass_CausticsGen, nullptr);
		}
	}

	if (bFullyCompiled)
	{
		pStateCache->Put(stateDesc, stateArray);
	}

	return bFullyCompiled;
}

bool CWaterStage::CreatePipelineState(
  CDeviceGraphicsPSOPtr& outPSO,
  const SGraphicsPipelineStateDescription& desc,
  EPass passID,
  std::function<void(CDeviceGraphicsPSODesc& psoDesc)> modifier)
{
	outPSO = nullptr;

	if (!(ePass_ReflectionGen <= passID && passID <= ePass_Count))
		return true; // psssID doesn't exit in water stage.

	if (!m_bOceanMaskGen && (passID == ePass_OceanMaskGen))
		return true; // OceanMaskGen is not needed (low/medium spec)

	auto shaderType = desc.shaderItem.m_pShader->GetShaderType();
	if (shaderType != eST_Water)
		return true; // non water type shader can't be rendered in water stage.

	CDeviceGraphicsPSODesc psoDesc(m_pResourceLayout, desc);
	if (!CSceneRenderPass::FillCommonScenePassStates(desc, psoDesc, m_graphicsPipeline.GetVrProjectionManager()))
		return true; // technique doesn't exist so null PSO is returned.

	if (modifier)
	{
		modifier(psoDesc);
	}

	bool bWaterRipples = false;

	switch (passID)
	{
	case CWaterStage::ePass_ReflectionGen:
		{
			psoDesc.m_pRenderPass = m_passWaterReflectionGen.GetRenderPass();
			psoDesc.m_RenderState = (psoDesc.m_RenderState & ~(GS_NODEPTHTEST | GS_DEPTHWRITE | GS_DEPTHFUNC_MASK));
			psoDesc.m_RenderState = GS_DEPTHFUNC_LEQUAL;

			if (CRenderer::CV_r_DeferredShadingTiled > CTiledShadingStage::eDeferredMode_Off)
				psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_TILED_SHADING];

			bWaterRipples = true;
		}
		break;
	case CWaterStage::ePass_FogVolume:
		{
			psoDesc.m_pRenderPass = m_passWaterFogVolumeBeforeWater.GetRenderPass();
		}
		break;
	case CWaterStage::ePass_WaterSurface:
		{
			psoDesc.m_pRenderPass = m_passWaterSurface.GetRenderPass();
			// Code Modification - Ocean Plunging Breaker Depth: The folded lip must hide the face behind it, which the
			// ocean without depth writes cannot do. Only the breaker permutation keeps the requested depth write.
			const bool bBreakerDepthWrite = (psoDesc.m_RenderState & GS_DEPTHWRITE) != 0 &&
				(psoDesc.m_ShaderFlags_RT & g_HWSR_MaskBit[HWSR_SAMPLE6]) != 0;
			// End of Code Modification - Ocean Plunging Breaker Depth
			psoDesc.m_RenderState = (psoDesc.m_RenderState & ~(GS_NODEPTHTEST | GS_DEPTHWRITE | GS_DEPTHFUNC_MASK));
			psoDesc.m_RenderState = GS_DEPTHFUNC_LEQUAL;
			// Code Modification - Ocean Plunging Breaker Depth
			if (bBreakerDepthWrite)
				psoDesc.m_RenderState |= GS_DEPTHWRITE;
			// End of Code Modification - Ocean Plunging Breaker Depth

			if (CRenderer::CV_r_DeferredShadingTiled > CTiledShadingStage::eDeferredMode_Off)
				psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_TILED_SHADING];

			bWaterRipples = true;
		}
		break;
	case CWaterStage::ePass_CausticsGen:
		{
			psoDesc.m_pRenderPass = m_passWaterCausticsSrcGen.GetRenderPass();
			psoDesc.m_RenderState = (psoDesc.m_RenderState & ~(GS_NODEPTHTEST | GS_DEPTHWRITE | GS_DEPTHFUNC_MASK));
			psoDesc.m_RenderState = GS_DEPTHFUNC_LEQUAL;

			bWaterRipples = true;
		}
		break;
	case CWaterStage::ePass_OceanMaskGen:
		{
			psoDesc.m_pRenderPass = m_passOceanMaskGen.GetRenderPass();

			// use optimized shader to generate mask.
			psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_SAMPLE3];

			bWaterRipples = true;
		}
		break;
	default:
		CRY_ASSERT(false);
		return true;
	}

	// always adds the shader runtime mask for water ripples to avoid shader permutations.
	// TODO: move shader runtime masks to shader constants to avoid shader permutations after removing old graphics pipeline.
	psoDesc.m_ShaderFlags_RT |= bWaterRipples ? g_HWSR_MaskBit[HWSR_SAMPLE4] : 0;
	psoDesc.m_RenderState = ReverseDepthHelper::ConvertDepthFunc(psoDesc.m_RenderState);

	outPSO = GetDeviceObjectFactory().CreateGraphicsPSO(psoDesc);
	return outPSO != nullptr;
}

CDeviceResourceLayoutPtr CWaterStage::CreateScenePassLayout(const CDeviceResourceSetDesc& perPassResources)
{
	SDeviceResourceLayoutDesc layoutDesc;

	layoutDesc.SetConstantBuffer(EResourceLayoutSlot_PerDrawCB, eConstantBufferShaderSlot_PerDraw, EShaderStage_Vertex | EShaderStage_Domain | EShaderStage_Pixel);

	layoutDesc.SetResourceSet(EResourceLayoutSlot_PerMaterialRS, CSceneRenderPass::GetDefaultMaterialBindPoints());
	layoutDesc.SetResourceSet(EResourceLayoutSlot_PerDrawExtraRS, m_defaultPerInstanceResources); // <- this is different from standard graphics pipeline stages
	layoutDesc.SetResourceSet(EResourceLayoutSlot_PerPassRS, perPassResources);

	CDeviceResourceLayoutPtr pResourceLayout = GetDeviceObjectFactory().CreateResourceLayout(layoutDesc);
	assert(pResourceLayout != nullptr);
	return pResourceLayout;
}

bool CWaterStage::PrepareDefaultPerInstanceResources()
{
	CD3D9Renderer* RESTRICT_POINTER pRenderer = gcpRendD3D;
	auto& res = m_defaultPerInstanceResources;

	// default textures for water volume
	{
		res.SetTexture(ePerInstanceTexture_Foam, m_pFoamTex, EDefaultResourceViews::Default, EShaderStage_Pixel);
		res.SetTexture(ePerInstanceTexture_Displacement, CRendererResources::s_ptexBlack, EDefaultResourceViews::Default, EShaderStage_Vertex | EShaderStage_Domain);
		// Code Modification - Ocean Shore Waves: Water volumes and the default ocean never read the shoreline
		// field; a black texture keeps the shared resource layout complete for them.
		res.SetTexture(ePerInstanceTexture_ShoreField, CRendererResources::s_ptexBlack, EDefaultResourceViews::Default, EShaderStage_Vertex | EShaderStage_Domain | EShaderStage_Pixel);
		// End of Code Modification - Ocean Shore Waves
		// Code Modification - Ocean Local Simulation: Same reason as the shoreline field: keeps the shared layout complete.
		// Code Modification - Ocean Local Simulation GPU: The pixel shader reads the simulation too.
		res.SetTexture(ePerInstanceTexture_LocalSim, CRendererResources::s_ptexBlack, EDefaultResourceViews::Default, EShaderStage_Vertex | EShaderStage_Domain | EShaderStage_Pixel);
		// End of Code Modification - Ocean Local Simulation GPU
		// End of Code Modification - Ocean Local Simulation

		if (!pRenderer->m_bPauseTimer)
		{
			// flip rain ripple texture
			const float elapsedTime = m_graphicsPipeline.GetAnimationTime().GetSeconds();
			CRY_ASSERT(elapsedTime >= 0.0f);
			const float AnimTexFlipTime = 0.05f;
			m_rainRippleTexIndex = (uint32)(elapsedTime / AnimTexFlipTime) % m_pRainRippleTex.size();
		}

		CRY_ASSERT(m_rainRippleTexIndex < m_pRainRippleTex.size());
		res.SetTexture(ePerInstanceTexture_RainRipple, m_pRainRippleTex[m_rainRippleTexIndex], EDefaultResourceViews::Default, EShaderStage_Pixel);
		// NOTE ePerInstanceTexture_OceanReflection maps to ePerInstanceTexture_RainRipple (both are EShaderStage_Pixel)
	}

	return m_pDefaultPerInstanceResourceSet->Update(m_defaultPerInstanceResources);
}

bool CWaterStage::UpdatePerPassResources(bool bOnInit, EPass passId)
{
	const CRenderView* pRenderView = RenderView();

	auto* pTiledLights = m_graphicsPipeline.GetStage<CTiledLightVolumesStage>();
	auto* pVolFogStage = m_graphicsPipeline.GetStage<CVolumetricFogStage>();
	auto* pRippleStage = m_graphicsPipeline.GetStage<CWaterRipplesStage>();

	auto& resources    = m_perPassResources    [passId];
	auto& pResourceSet = m_pPerPassResourceSets[passId];

	const int32 frameID = (pRenderView) ? pRenderView->GetFrameId() : gRenDev->GetRenderFrameID();

	// Samplers
	{
		// default material samplers
		auto materialSamplers = m_graphicsPipeline.GetDefaultMaterialSamplers();
		for (int32 i = 0; i < materialSamplers.size(); ++i)
		{
			resources.SetSampler(EEfResSamplers(i), materialSamplers[i], EShaderStage_AllWithoutCompute);
		}

		// Hard-coded point samplers
		// NOTE: overwrite default material sampler to avoid the limitation of DXOrbis.
		resources.SetSampler(ePerPassSampler_Aniso16xWrap, m_aniso16xWrapSampler, EShaderStage_AllWithoutCompute);
		resources.SetSampler(ePerPassSampler_Aniso16xClamp, m_aniso8xClampSampler, EShaderStage_AllWithoutCompute);

		resources.SetSampler(ePerPassSampler_PointWrap, EDefaultSamplerStates::PointWrap, EShaderStage_AllWithoutCompute);
		resources.SetSampler(ePerPassSampler_PointClamp, EDefaultSamplerStates::PointClamp, EShaderStage_AllWithoutCompute);

		resources.SetSampler(ePerPassSampler_LinearClampComp, m_linearCompareClampSampler, EShaderStage_AllWithoutCompute);
		resources.SetSampler(ePerPassSampler_LinearMirror, m_linearMirrorSampler, EShaderStage_AllWithoutCompute);
	}

	CTexture* pVolFogShadowTex = CRendererResources::s_ptexBlack;
#if defined(VOLUMETRIC_FOG_SHADOWS)
	if (gcpRendD3D->m_bVolFogShadowsEnabled)
	{
		auto* pFogStage = m_graphicsPipeline.GetStage<CFogStage>();
		pVolFogShadowTex = pFogStage->m_pTexVolFogShadowBuf[0];
	}
#endif

	auto* pWaterNormalTex = m_bWaterNormalGen ? CRendererResources::s_ptexWaterVolumeDDN : CRendererResources::s_ptexFlatBump;

	// NOTE: update this resource set at every frame, otherwise have double resource sets.
	const int32 currWaterVolID = GetCurrentFrameID(frameID);
	CTexture* pCurrWaterVolRefl = m_graphicsPipelineResources.m_pTexWaterVolumeRefl[currWaterVolID];

	// NOTE: only water surface needs water reflection texture.

	// Textures
	{
		// volumetric fog shadow
		resources.SetTexture(ePerPassTexture_VolFogShadow, pVolFogShadowTex, EDefaultResourceViews::Default, EShaderStage_Pixel);

		// voxel-based volumetric fog
		resources.SetTexture(ePerPassTexture_VolumetricFog, pVolFogStage->GetVolumetricFogTex(), EDefaultResourceViews::Default, EShaderStage_Pixel);
		resources.SetTexture(ePerPassTexture_VolFogGlobalEnvProbe0, pVolFogStage->GetGlobalEnvProbeTex0(), EDefaultResourceViews::Default, EShaderStage_Pixel);
		resources.SetTexture(ePerPassTexture_VolFogGlobalEnvProbe1, pVolFogStage->GetGlobalEnvProbeTex1(), EDefaultResourceViews::Default, EShaderStage_Pixel);

		resources.SetTexture(ePerPassTexture_PerlinNoiseMap, CRendererResources::s_ptexPerlinNoiseMap, EDefaultResourceViews::Default, EShaderStage_Pixel | EShaderStage_Vertex | EShaderStage_Domain);
		resources.SetTexture(ePerPassTexture_Jitter, m_pJitterTex, EDefaultResourceViews::Default, EShaderStage_Pixel);

		resources.SetTexture(ePerPassTexture_WaterRipple, pRippleStage->GetWaterRippleTex(), EDefaultResourceViews::Default, EShaderStage_Vertex | EShaderStage_Pixel | EShaderStage_Domain);
		resources.SetTexture(ePerPassTexture_WaterNormal, pWaterNormalTex, EDefaultResourceViews::Default, EShaderStage_Vertex | EShaderStage_Pixel | EShaderStage_Domain);

		if (passId == ePass_FogVolume)
		{
			auto* pOceanMask = CTexture::IsTextureExist(m_pOceanMaskTex) ? m_pOceanMaskTex.get() : CRendererResources::s_ptexBlack;
			resources.SetTexture(ePerPassTexture_WaterGloss, pOceanMask, EDefaultResourceViews::Default, EShaderStage_Pixel);
		}
		else
		{
			resources.SetTexture(ePerPassTexture_WaterGloss, m_pWaterGlossTex, EDefaultResourceViews::Default, EShaderStage_Pixel);
		}

		if (passId == ePass_ReflectionGen)
		{
			resources.SetTexture(ePerPassTexture_Reflection, m_graphicsPipelineResources.m_pTexHDRTargetPrev[bOnInit ? 0 : pRenderView->GetCurrentEye()], EDefaultResourceViews::Default, EShaderStage_Pixel);
			resources.SetTexture(ePerPassTexture_Refraction, m_graphicsPipelineResources.m_pTexHDRTargetScaled[0][0], EDefaultResourceViews::Default, EShaderStage_Pixel);

			resources.SetTexture(ePerPassTexture_SceneLinearDepth, m_graphicsPipelineResources.m_pTexLinearDepthScaled[0], EDefaultResourceViews::Default, EShaderStage_Pixel);
		}
		else
		{
			resources.SetTexture(ePerPassTexture_Reflection, pCurrWaterVolRefl, EDefaultResourceViews::Default, EShaderStage_Pixel);
			resources.SetTexture(ePerPassTexture_Refraction, m_graphicsPipelineResources.m_pTexSceneTarget, EDefaultResourceViews::Default, EShaderStage_Pixel);

			resources.SetTexture(ePerPassTexture_SceneLinearDepth, m_graphicsPipelineResources.m_pTexLinearDepth, EDefaultResourceViews::Default, EShaderStage_Pixel);
		}

		// Code Modification - Water Volume Planar Reflections: Bind a fallback at initialization and when no visible volume was captured.
		CTexture* waterVolumePlanarTarget = bOnInit ? nullptr : pRenderView->m_waterVolumePlanarTarget.get();
		resources.SetTexture(ePerPassTexture_WaterVolumePlanar,
			waterVolumePlanarTarget ? waterVolumePlanarTarget : CRendererResources::s_ptexBlack,
			EDefaultResourceViews::Default, EShaderStage_Pixel);
		// End of Code Modification - Water Volume Planar Reflections

		// Code Modification - Water Volume Reflection Debug: Resolve SSR ping-pong while the current water view is available.
		if (!bOnInit && passId == ePass_WaterSurface)
		{
			if (auto* debugStage = m_graphicsPipeline.GetStage<CDebugRenderTargetsStage>())
			{
				const auto* reflection = CTexture::IsTextureExist(waterVolumePlanarTarget) ? waterVolumePlanarTarget : pCurrWaterVolRefl;
				debugStage->SetWaterVolumeReflection(reflection ? reflection->GetNameCRC() : CCryNameTSCRC(""));
			}
		}
		// End of Code Modification - Water Volume Reflection Debug

		// Code Modification - Ocean SSR Fallback: Use pre-water scene buffers instead of an SSR result whose ray direction belongs to opaque geometry below the ocean.
		resources.SetTexture(ePerPassTexture_OceanSsrLinearDepth, m_graphicsPipelineResources.m_pTexLinearDepthScaled[0], EDefaultResourceViews::Default, EShaderStage_Pixel);
		resources.SetTexture(ePerPassTexture_OceanSsrSceneNormals, m_graphicsPipelineResources.m_pTexSceneNormalsMap, EDefaultResourceViews::Default, EShaderStage_Pixel);
		resources.SetTexture(ePerPassTexture_OceanSsrSceneSpecular, m_graphicsPipelineResources.m_pTexSceneSpecular, EDefaultResourceViews::Default, EShaderStage_Pixel);
		resources.SetTexture(ePerPassTexture_OceanSsrSceneColor, m_graphicsPipelineResources.m_pTexSceneTarget, EDefaultResourceViews::Default, EShaderStage_Pixel);
		// End of Code Modification - Ocean SSR Fallback

		// Code Modification - Ocean Environment Probe: The ocean materials have no environment map, so the Cubemap + SSR mode
		// read the black default cube: no sky on open water and only the on-screen rocks from the SSR. The level's own
		// environment probe is what lights everything else around the camera.
		if (!bOnInit)
			SelectOceanEnvironmentProbe();
		resources.SetTexture(ePerPassTexture_OceanEnvironmentProbe,
			(!bOnInit && m_pOceanEnvProbe[0]) ? m_pOceanEnvProbe[0].get() : CRendererResources::s_ptexBlackCM,
			EDefaultResourceViews::Default, EShaderStage_Pixel);
		resources.SetTexture(ePerPassTexture_OceanLocalEnvironmentProbe,
			(!bOnInit && m_pOceanEnvProbe[1]) ? m_pOceanEnvProbe[1].get() : CRendererResources::s_ptexBlackCM,
			EDefaultResourceViews::Default, EShaderStage_Pixel);
		// End of Code Modification - Ocean Environment Probe

		// Code Modification - Water Reflections: Black while the depth trace is off, so the layout stays fixed and the shader reads no coverage.
		const bool bOceanDepthTraceBound = !bOnInit && m_bOceanDepthTrace && CTexture::IsTextureExist(m_pOceanDepthTraceRT);
		// Code Modification - Ocean Trace Reflection Blur: The blurred copy replaces the trace only while the slider is above zero.
		const bool bOceanDepthTraceBlurred = bOceanDepthTraceBound && m_oceanTraceBlurScale > 0.0f && CTexture::IsTextureExist(m_pOceanTraceBlurRT[0]);
		resources.SetTexture(ePerPassTexture_OceanDepthTrace, bOceanDepthTraceBound ? (bOceanDepthTraceBlurred ? m_pOceanTraceBlurRT[0].get() : m_pOceanDepthTraceRT.get()) : CRendererResources::s_ptexBlack, EDefaultResourceViews::Default, EShaderStage_Pixel);
		// End of Code Modification - Ocean Trace Reflection Blur
		// The ray traced reflection resolved this frame, black (no coverage) while the Ray Trace mode is off.
		for (int family = 0; family < 2; ++family)
		{
			CTexture* pRayTrace = m_pWaterRayTraceRT[family][m_waterRayTraceWrite[family]];
			const bool bRayTraceBound = !bOnInit && m_bWaterRayTrace[family] && CTexture::IsTextureExist(pRayTrace);
			// Code Modification - Ocean Trace Reflection Blur: The blurred copy of each family while its slider is above zero (Water Volume Trace Reflection Blur: family 1).
			const int blurIndex = family == 0 ? 1 : 2;
			const float blurScale = family == 0 ? m_oceanTraceBlurScale : m_waterVolumeTraceBlurScale;
			if (bRayTraceBound && blurScale > 0.0f && CTexture::IsTextureExist(m_pOceanTraceBlurRT[blurIndex]))
				pRayTrace = m_pOceanTraceBlurRT[blurIndex];
			// End of Code Modification - Ocean Trace Reflection Blur
			resources.SetTexture(family == 0 ? ePerPassTexture_OceanRayTrace : ePerPassTexture_WaterVolumeRayTrace,
				bRayTraceBound ? pRayTrace : CRendererResources::s_ptexBlack, EDefaultResourceViews::Default, EShaderStage_Pixel);
		}
		// End of Code Modification - Water Reflections

		// forward shadow textures.
		CShadowUtils::SShadowCascades cascades;
		if (bOnInit)
		{
			std::fill(std::begin(cascades.pShadowMap), std::end(cascades.pShadowMap), CRendererResources::s_ptexFarPlane);
		}
		// Code Modification - Water Fog Shadows: The fog pass takes the cached sun cascades too while a water fog
		// shadow switch is on, so the shafts reach past the dynamic cascade range. Off keeps the original binding.
		else if (passId == ePass_FogVolume && (CRenderer::CV_r_WaterVolumeFogShadows > 0 || CRenderer::CV_r_OceanFogShadows > 0))
		{
			CShadowUtils::GetShadowCascadesWithCached(cascades, RenderView());
		}
		// End of Code Modification - Water Fog Shadows
		else
		{
			CShadowUtils::GetShadowCascades(cascades, RenderView());
		}

		resources.SetTexture(ePerPassTexture_ShadowMap0, cascades.pShadowMap[0], EDefaultResourceViews::Default, EShaderStage_Pixel);
		resources.SetTexture(ePerPassTexture_ShadowMap1, cascades.pShadowMap[1], EDefaultResourceViews::Default, EShaderStage_Pixel);
		resources.SetTexture(ePerPassTexture_ShadowMap2, cascades.pShadowMap[2], EDefaultResourceViews::Default, EShaderStage_Pixel);
		resources.SetTexture(ePerPassTexture_ShadowMap3, cascades.pShadowMap[3], EDefaultResourceViews::Default, EShaderStage_Pixel);
	}

	// Tiled shading resources
	{
		// Commented out resources are currently unused. They'll be enabled when WaterVolume rendering is through the standard Forward+ shader-framework
		if (bOnInit)
		{
			resources.SetBuffer(17, CDeviceBufferManager::GetNullBufferTyped(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			resources.SetBuffer(18, CDeviceBufferManager::GetNullBufferStructured(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
		//	resources.SetBuffer(19, CDeviceBufferManager::GetNullBufferStructured(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			resources.SetTexture(20, CRendererResources::s_ptexBlackCM, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
		//	resources.SetTexture(21, CRendererResources::s_ptexBlackCM, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
		//	resources.SetTexture(22, CRendererResources::s_ptexBlack, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);

		//	if (bTransparentPass || (CRenderer::CV_r_DeferredShadingTiled < 3))
			{
				resources.SetBuffer(17, CDeviceBufferManager::GetNullBufferTyped(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			}
		}
		else
		{
			resources.SetBuffer(17, pTiledLights->GetTiledOpaqueLightMaskBuffer(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			resources.SetBuffer(18, pTiledLights->GetLightShadeInfoBuffer(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
		//	resources.SetBuffer(19, pClipVolumes->GetClipVolumeInfoBuffer(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			resources.SetTexture(20, pTiledLights->GetSpecularProbeAtlas(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
		//	resources.SetTexture(21, pTiledLights->GetDiffuseProbeAtlas(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
		//	resources.SetTexture(22, pTiledLights->GetProjectedLightAtlas(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);

		//	if (bTransparentPass || (CRenderer::CV_r_DeferredShadingTiled < 3))
			{
				resources.SetBuffer(17, pTiledLights->GetTiledTranspLightMaskBuffer(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			}
		}

		resources.SetTexture(40, CRendererResources::s_ptexEnvironmentBRDF, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
	}

	// Constant buffers
	{
		// update constant buffer if needed.
		if (!bOnInit)
		{
			UpdatePerPassResources(passId);
		}

		resources.SetConstantBuffer(eConstantBufferShaderSlot_PerPass, m_pPerPassCB[passId], EShaderStage_AllWithoutCompute);

		CConstantBufferPtr pPerViewCB;
		if (bOnInit)  // Handle case when no view is available in the initialization of the stage
			pPerViewCB = CDeviceBufferManager::GetNullConstantBuffer();
		else
			pPerViewCB = m_graphicsPipeline.GetMainViewConstantBuffer();

		resources.SetConstantBuffer(eConstantBufferShaderSlot_PerView, pPerViewCB, EShaderStage_AllWithoutCompute);
	}

	if (bOnInit)
		return true;

	CRY_ASSERT(!resources.HasChangedBindPoints()); // Cannot change resource layout after init. It is baked into the shaders
	return pResourceSet->Update(resources);
}

// Code Modification - Ocean Environment Probe: Among the enabled environment probes whose box holds the camera, the
// largest one (the level's global probe) is the base and the smallest one (the nearest local probe) is laid over it,
// each faded by its own falloff towards its box faces, like the deferred probes blend over each other.
void CWaterStage::SelectOceanEnvironmentProbe()
{
	for (int i = 0; i < 2; ++i)
	{
		m_pOceanEnvProbe[i] = nullptr;
		m_oceanEnvProbeParams[i] = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
	}

	CRenderView* pRenderView = RenderView();
	if (!pRenderView || !CRendererCVars::CV_r_DeferredShadingEnvProbes)
		return;

	const Vec3 cameraPos = GetCurrentViewInfo().cameraOrigin;
	float largestSize = 0.0f;
	float smallestSize = FLT_MAX;
	for (const SRenderLight& renderLight : pRenderView->GetLightsArray(eDLT_DeferredCubemap))
	{
		if (renderLight.m_Flags & DLF_FAKE)
			continue;
		CTexture* pSpecular = (CTexture*)renderLight.GetSpecularCubemap();
		const float volumeSize = renderLight.m_ProbeExtents.len();
		if (!CTexture::IsTextureExist(pSpecular))
			continue;

		const Vec3 rel = cameraPos - renderLight.GetPosition();
		const Vec3 extents = renderLight.m_ProbeExtents;
		Vec3 pos(renderLight.m_ObjMatrix.GetColumn0().GetNormalized().dot(rel) / max(extents.x, 0.001f),
		         renderLight.m_ObjMatrix.GetColumn1().GetNormalized().dot(rel) / max(extents.y, 0.001f),
		         renderLight.m_ObjMatrix.GetColumn2().GetNormalized().dot(rel) / max(extents.z, 0.001f));
		if (fabs(pos.x) >= 1.0f || fabs(pos.y) >= 1.0f || fabs(pos.z) >= 1.0f)
			continue;

		const Vec3 pos2 = pos.CompMul(pos);
		const Vec3 t(sqrt(1.0f - 0.5f * pos2.y - 0.5f * pos2.z + 0.333f * pos2.y * pos2.z),
		             sqrt(1.0f - 0.5f * pos2.z - 0.5f * pos2.x + 0.333f * pos2.z * pos2.x),
		             sqrt(1.0f - 0.5f * pos2.x - 0.5f * pos2.y + 0.333f * pos2.x * pos2.y));
		pos = pos.CompMul(t);
		float falloff = clamp_tpl(1.0f - pos.Dot(pos), 0.0f, 1.0f);
		falloff = min(1.0f, falloff / max(renderLight.GetFalloffMax(), 0.2f));

		const Vec4 params(renderLight.m_Color.r, renderLight.m_Color.g, renderLight.m_Color.b, falloff * falloff * (3.0f - 2.0f * falloff));
		if (volumeSize > largestSize)
		{
			largestSize = volumeSize;
			m_pOceanEnvProbe[0] = pSpecular;
			m_oceanEnvProbeParams[0] = params;
		}
		if (volumeSize < smallestSize)
		{
			smallestSize = volumeSize;
			m_pOceanEnvProbe[1] = pSpecular;
			m_oceanEnvProbeParams[1] = params;
		}
	}
	// One probe around the camera is the base alone; it is not laid over itself.
	if (m_pOceanEnvProbe[1] == m_pOceanEnvProbe[0])
	{
		m_pOceanEnvProbe[1] = nullptr;
		m_oceanEnvProbeParams[1] = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
	}
}
// End of Code Modification - Ocean Environment Probe

void CWaterStage::UpdatePerPassResources(EPass passId)
{
	auto threadID = gRenDev->GetRenderThreadID();
	CD3D9Renderer* RESTRICT_POINTER pRenderer = gcpRendD3D;
	SRenderViewShaderConstants& PF = RenderView()->GetShaderConstants();

	// update per pass constant buffer.
	{
		auto* pWaterRipplesStage = m_graphicsPipeline.GetStage<CWaterRipplesStage>();
		auto* pVolFogStage = m_graphicsPipeline.GetStage<CVolumetricFogStage>();
#if defined(VOLUMETRIC_FOG_SHADOWS)
		const bool bRenderFogShadow = pRenderer->m_bVolFogShadowsEnabled;
#endif
		N3DEngineCommon::SCausticInfo& causticInfo = pRenderer->m_p3DEngineCommon[threadID].m_CausticInfo;

		CRY_ASSERT(pWaterRipplesStage);
		CRY_ASSERT(pVolFogStage);

		Matrix44 mViewProj = GetCurrentViewInfo().cameraProjMatrix;

		const int frameID = SPostEffectsUtils::m_iFrameCounter;
		Matrix44 mViewport(0.5f, 0, 0, 0,
			0, -0.5f, 0, 0,
			0, 0, 1.0f, 0,
			0.5f, 0.5f, 0, 1.0f);
		uint32 numGPUs = pRenderer->GetActiveGPUCount();
		Matrix44 mViewProjPrev = m_prevViewProj[max((frameID - (int)numGPUs) % MAX_GPU_NUM, 0)] * mViewport;

		CryStackAllocWithSize(water::SPerPassConstantBuffer, cb, CDeviceBufferManager::AlignBufferSizeForStreaming);

		// water related parameters
		auto& cbWater = cb->cbPerPassWater;
		cbWater.viewProjPrev = mViewProjPrev;
		cbWater.reprojectToPrev = GetCurrentViewInfo().GetReprojection();
		cbWater.causticViewProjMatr = causticInfo.m_mCausticMatr;
		cbWater.waterRippleLookup = pWaterRipplesStage->GetWaterRippleLookupParam();
		// Code Modification - Ocean Environment Probe
		cbWater.oceanEnvProbeParams = m_oceanEnvProbeParams[0];
		cbWater.oceanLocalEnvProbeParams = m_oceanEnvProbeParams[1];
		// Code Modification - Ocean SSR Sky: x = ocean sky, y = water-volume sky (Water Volume SSR Sky), z = water volumes in Cubemap + SSR mode.
		cbWater.oceanSsrSkyParams = Vec4(CRenderer::CV_r_oceanreflections_ssr_sky > 0 ? 1.0f : 0.0f,
			CRenderer::CV_r_watervolumereflections_ssr_sky > 0 ? 1.0f : 0.0f,
			CRenderer::GetWaterVolumeReflectionMode() == CRenderer::eWaterReflectionMode_CubemapSSR ? 1.0f : 0.0f,
			// Code Modification - Water Fog Froxels: w = 1 while the ocean medium is in the volumetric fog froxels this
			// frame, so the ocean surface skips its own absorption (the froxels already applied it). 0 otherwise.
			(pVolFogStage && pVolFogStage->IsOceanFroxelSelected()) ? 1.0f : 0.0f);
			// End of Code Modification - Water Fog Froxels
		// End of Code Modification - Ocean SSR Sky
		// End of Code Modification - Ocean Environment Probe
		// Code Modification - Ocean SSR Fallback: Publish live CVar state through the per-pass buffer because the compiled ocean per-draw buffer is not rebuilt when a console variable changes.
		// Code Modification - Water Reflections: y is the resolved ocean SSR (0 off, 1 simple, 2 depth trace) and z/w its own
		// distance and samples, so the ocean SSR no longer follows r_SSReflections or the GI settings.
		cbWater.ssrParams = Vec4(
			(CRenderer::GetOceanPlanarReflectionLevel() > 0) ? 1.0f : 0.0f,
			float(CRenderer::GetOceanReflectionSSR()),
			CRenderer::CV_r_oceanreflections_ssr_distance,
			float(CRenderer::CV_r_oceanreflections_ssr_samples));
		// End of Code Modification - Water Reflections
		// End of Code Modification - Ocean SSR Fallback

		// Code Modification - Water Volume Planar Reflections: Enable sampling only for a capture submitted for this view.
		cbWater.waterVolumePlanarViewProjection = RenderView()->m_waterVolumePlanarViewProjection;
		cbWater.waterVolumePlanarPlane = RenderView()->m_waterVolumePlanarPlane;
		cbWater.waterVolumePlanarParams = Vec4(RenderView()->m_waterVolumePlanarTarget ? 1.0f : 0.0f,
			clamp_tpl(CRenderer::CV_r_watervolumeplanarreflection_ripple_distortion, 0.0f, 4.0f), RenderView()->m_waterVolumePlanarBlend, 0);
		// End of Code Modification - Water Volume Planar Reflections

		// Code Modification - Water Reflections: Water-volume SSR (mode, layer flag, distance, samples) and depth trace settings.
		const bool bDepthTraceHistory = HasDepthTraceHistory();
		cbWater.waterVolumeSsrParams = Vec4(
			float(CRenderer::GetWaterVolumeReflectionSSR()),
			IsWaterVolumeSSRLayer() ? 1.0f : 0.0f,
			CRenderer::CV_r_watervolumereflections_ssr_distance,
			float(CRenderer::CV_r_watervolumereflections_ssr_samples));
		cbWater.waterVolumeDepthTraceParams = Vec4(
			float(clamp_tpl(CRenderer::CV_r_watervolumereflections_ssr_depthtrace_steps, 4, 128)),
			max(CRenderer::CV_r_watervolumereflections_ssr_depthtrace_thickness, 0.01f),
			max(CRenderer::CV_r_watervolumereflections_ssr_depthtrace_max_distance, 1.0f),
			bDepthTraceHistory ? 1.0f : 0.0f);
		cbWater.oceanDepthTraceParams = Vec4(
			float(clamp_tpl(CRenderer::CV_r_oceanreflections_ssr_depthtrace_steps, 4, 128)),
			max(CRenderer::CV_r_oceanreflections_ssr_depthtrace_thickness, 0.01f),
			max(CRenderer::CV_r_oceanreflections_ssr_depthtrace_max_distance, 1.0f),
			m_bOceanDepthTrace ? 1.0f : 0.0f);
		// Ray Trace mode per family; the water volume plane goes from dot(n, p) = w to dot(plane, (p, 1)) = 0.
		const Vec4 rayTracePlane = RenderView()->m_waterVolumeRayTracePlane;
		cbWater.waterRayTraceParams = Vec4(m_bWaterRayTrace[0] ? 1.0f : 0.0f, m_bWaterRayTrace[1] ? 1.0f : 0.0f,
			CRenderer::CV_r_watervolumereflections_smoothness_blur > 0 ? 1.0f : 0.0f, 0.0f); // Code Modification - Water Reflection Smoothness Blur: z switches the shader blur.
		cbWater.waterVolumeRayTracePlane = Vec4(rayTracePlane.x, rayTracePlane.y, rayTracePlane.z, -rayTracePlane.w);
		// End of Code Modification - Water Reflections

		// fog
		auto& cbFog = cb->cbPerPassFog;
		cbFog.vfParams = PF.pVolumetricFogParams;          // PB_VolumetricFogParams
		cbFog.vfRampParams = PF.pVolumetricFogRampParams;  // PB_VolumetricFogRampParams
		cbFog.vfSunDir = PF.pVolumetricFogSunDir;          // PB_VolumetricFogSunDir
		cbFog.vfColGradBase = Vec3(PF.pFogColGradColBase); // PB_FogColGradColBase
		cbFog.padding0 = 0.0f;
		cbFog.vfColGradDelta = Vec3(PF.pFogColGradColDelta); // PB_FogColGradColDelta
		cbFog.padding1 = 0.0f;
		cbFog.vfColGradParams = PF.pFogColGradParams; // PB_FogColGradParams
		cbFog.vfColGradRadial = PF.pFogColGradRadial; // PB_FogColGradRadial

		// volumetric fog shadow
		auto& cbVolFogShadow = cb->cbVolFogShadow;
#if defined(VOLUMETRIC_FOG_SHADOWS)
		if (bRenderFogShadow)
		{
			Vec3 volFogShadowDarkeningP;
			gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLFOG_SHADOW_DARKENING, volFogShadowDarkeningP);
			cbVolFogShadow.volFogShadowDarkening = Vec4(volFogShadowDarkeningP, 0.0f);

			const float aSun = (1.0f - clamp_tpl(volFogShadowDarkeningP.y, 0.0f, 1.0f)) * 1.0f;
			const float bSun = 1.0f - aSun;
			const float aAmb = (1.0f - clamp_tpl(volFogShadowDarkeningP.z, 0.0f, 1.0f)) * 0.4f;
			const float bAmb = 1.0f - aAmb;
			cbVolFogShadow.volFogShadowDarkeningSunAmb = Vec4(aSun, bSun, aAmb, bAmb);
		}
		else
		{
			cbVolFogShadow.volFogShadowDarkening = Vec4(0.0f);
			cbVolFogShadow.volFogShadowDarkeningSunAmb = Vec4(0.0f);
		}
#else
		cbVolFogShadow.volFogShadowDarkening = Vec4(0.0f);
		cbVolFogShadow.volFogShadowDarkeningSunAmb = Vec4(0.0f);
#endif

		// voxel-based volumetric fog
		auto& cbVolFog = cb->cbVoxVolFog;
		cbVolFog.vfSamplingParams = PF.pVolumetricFogSamplingParams;                      // PB_VolumetricFogSamplingParams
		cbVolFog.vfDistributionParams = PF.pVolumetricFogDistributionParams;              // PB_VolumetricFogDistributionParams
		cbVolFog.vfScatteringParams = PF.pVolumetricFogScatteringParams;                  // PB_VolumetricFogScatteringParams
		cbVolFog.vfScatteringBlendParams = PF.pVolumetricFogScatteringBlendParams;        // PB_VolumetricFogScatteringBlendParams
		cbVolFog.vfScatteringColor = PF.pVolumetricFogScatteringColor;                    // PB_VolumetricFogScatteringColor
		cbVolFog.vfScatteringSecondaryColor = PF.pVolumetricFogScatteringSecondaryColor;  // PB_VolumetricFogScatteringSecondaryColor
		cbVolFog.vfHeightDensityParams = PF.pVolumetricFogHeightDensityParams;            // PB_VolumetricFogHeightDensityParams
		cbVolFog.vfHeightDensityRampParams = PF.pVolumetricFogHeightDensityRampParams;    // PB_VolumetricFogHeightDensityRampParams
		cbVolFog.vfDistanceParams = PF.pVolumetricFogDistanceParams;                      // PB_VolumetricFogDistanceParams
		cbVolFog.vfGlobalEnvProbeParams0 = pVolFogStage->GetGlobalEnvProbeShaderParam0(); // PB_VolumetricFogGlobalEnvProbe0
		cbVolFog.vfGlobalEnvProbeParams1 = pVolFogStage->GetGlobalEnvProbeShaderParam1(); // PB_VolumetricFogGlobalEnvProbe1

		// forward shadow sampling parameters.
		CShadowUtils::SShadowCascadesSamplingInfo shadowSamplingInfo;
		// Code Modification - Water Fog Shadows: Same cascade placement as the fog pass textures (UpdatePerPassResources).
		if (passId == ePass_FogVolume && (CRenderer::CV_r_WaterVolumeFogShadows > 0 || CRenderer::CV_r_OceanFogShadows > 0))
		{
			CShadowUtils::GetShadowCascadesSamplingInfoWithCached(shadowSamplingInfo, RenderView());
		}
		else
		{
			CShadowUtils::GetShadowCascadesSamplingInfo(shadowSamplingInfo, RenderView());
		}
		// End of Code Modification - Water Fog Shadows
		cb->cbShadowSampling = shadowSamplingInfo;

		CRY_ASSERT(m_pPerPassCB[passId]);
		m_pPerPassCB[passId]->UpdateBuffer(cb, cbSize);

		// Update array used for MGPU support
		m_prevViewProj[frameID % MAX_GPU_NUM] = mViewProj;
	}
}

void CWaterStage::PrepareVolumeCausticsRenderTargets(bool hasCaustics, int renderWidth, int renderHeight)
{
	if (hasCaustics)
	{
		const int width_r2 = (renderWidth + 1) / 2;
		const int height_r2 = (renderHeight + 1) / 2;

		if (!CTexture::IsTextureExist(m_pVolumeCausticsRT) ||
			m_pVolumeCausticsRT->Invalidate(width_r2, height_r2, eTF_R8G8B8A8))
		{
			m_pVolumeCausticsRT->SetWidth(width_r2);
			m_pVolumeCausticsRT->SetHeight(height_r2);
			m_pVolumeCausticsRT->CreateRenderTarget(eTF_R8G8B8A8, Clr_Unknown);
		}

		if (!CTexture::IsTextureExist(m_pVolumeCausticsTempRT) ||
			m_pVolumeCausticsTempRT->Invalidate(width_r2, height_r2, eTF_R8G8B8A8))
		{
			m_pVolumeCausticsTempRT->SetWidth(width_r2);
			m_pVolumeCausticsTempRT->SetHeight(height_r2);
			m_pVolumeCausticsTempRT->CreateRenderTarget(eTF_R8G8B8A8, Clr_Unknown);
		}
	}
	else
	{
		if (CTexture::IsTextureExist(m_pVolumeCausticsRT))
		{
			m_pVolumeCausticsRT->ReleaseDeviceTexture(false);
		}
		if (CTexture::IsTextureExist(m_pVolumeCausticsTempRT))
		{
			m_pVolumeCausticsTempRT->ReleaseDeviceTexture(false);
		}
	}
}

void CWaterStage::ExecuteWaterNormalGen()
{
	PROFILE_LABEL_SCOPE("WATER_NORMAL_GEN");

	CRY_ASSERT(RenderView()->GetCurrentEye() == CCamera::eEye_Left);

	const int32 nGridSize = 64;

	const int32 frameID = SPostEffectsUtils::m_iFrameCounter % 2;

	// Create texture if required
	CTexture* pTexture = CRendererResources::s_ptexWaterVolumeTemp[frameID];
	if (!CTexture::IsTextureExist(pTexture))
	{
		pTexture->Create2DTexture(nGridSize, nGridSize, 1, FT_DONT_RELEASE | FT_NOMIPS, nullptr, eTF_R32G32B32A32F);
		if (pTexture->GetFlags() & FT_FAILED)
		{
			return;
		}
	}

	// spawn water simulation job for next frame.
	{
		uint64 nCurFrameID = RenderView()->GetFrameId();
		if (m_frameIdWaterSim != nCurFrameID)
		{
			Vec4 pCurrParams0, pCurrParams1;
			gEnv->p3DEngine->GetOceanAnimationParams(pCurrParams0, pCurrParams1);

			// TODO: this water sim is shared with CREWaterOcean and CWaterStage. the sim result also could be shared.
			// Update sim settings
			auto& pParams0 = m_oceanAnimationParams[0];
			auto& pParams1 = m_oceanAnimationParams[1];
			if (WaterSimMgr()->NeedInit() || pCurrParams0.x != pParams0.x || pCurrParams0.y != pParams0.y ||
			    pCurrParams0.z != pParams0.z || pCurrParams0.w != pParams0.w || pCurrParams1.x != pParams1.x ||
			    pCurrParams1.y != pParams1.y || pCurrParams1.z != pParams1.z || pCurrParams1.w != pParams1.w)
			{
				pParams0 = pCurrParams0;
				pParams1 = pCurrParams1;
				WaterSimMgr()->Create(1.0, pParams0.x, 1.0f, 1.0f);
			}

			// Copy data..
			if (CTexture::IsTextureExist(pTexture))
			{
				//const float fUpdateTime = 2.f*0.125f*gEnv->pTimer->GetCurrTime();
				const float fUpdateTime = 0.125f * gEnv->pTimer->GetCurrTime();// / clamp_tpl<float>(pParams1.x, 0.55f, 1.0f);

				void* pRawPtr = nullptr;
				WaterSimMgr()->Update((int)nCurFrameID, fUpdateTime, true, pRawPtr);

				Vec4* pDispGrid = WaterSimMgr()->GetDisplaceGrid();

				const uint32 width = nGridSize;
				const uint32 height = nGridSize;

				CRY_PROFILE_SECTION_WAITING(PROFILE_RENDERER, "CWaterStage: update subresource");

				CDeviceTexture* pDevTex = pTexture->GetDevTexture();
				pDevTex->UploadFromStagingResource(0, [=](void* pData, uint32 rowPitch, uint32 slicePitch)
				{
					cryMemcpy(pData, pDispGrid, 4 * width * height * sizeof(f32));
					return true;
				});
			}
			m_frameIdWaterSim = nCurFrameID;
		}
	}

	// generate water normal from the simulation result.
	{
		auto& pass = m_passWaterNormalGen;

		if (pass.IsDirty())
		{
			static CCryNameTSCRC techName("WaterVolumesNormalGen");
			pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
			pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
			pass.SetTechnique(CShaderMan::s_shPostEffectsGame, techName, 0);
			pass.SetRenderTarget(0, CRendererResources::s_ptexWaterVolumeDDN);
			pass.SetState(GS_NODEPTHTEST);
			pass.SetTextureSamplerPair(0, pTexture, EDefaultSamplerStates::BilinearWrap);
		}

		pass.BeginConstantUpdate();

		static CCryNameR pParamName("waterVolumesParams");
		Vec4 vParams = Vec4(64.0f, 64.0f, 64.0f, 64.0f);
		pass.SetConstant(pParamName, vParams);

		pass.Execute();
	}

	// generate mipmap.
	m_passWaterNormalMipmapGen.Execute(CRendererResources::s_ptexWaterVolumeDDN);
}

void CWaterStage::ExecuteOceanMaskGen()
{
	PROFILE_LABEL_SCOPE("OCEAN_MASK_GEN");

	// render ocean surface to generate the mask to identify the pixels where ocean is behind the others and invisible.
	ExecuteSceneRenderPass(m_passOceanMaskGen, ePass_OceanMaskGen, FB_GENERAL, 0, EFSLIST_WATER);
}

void CWaterStage::ExecuteWaterVolumeCausticsGen(N3DEngineCommon::SCausticInfo& causticInfo)
{
	CRenderView* pRenderView = RenderView();

	CRY_ASSERT(pRenderView);
	CRY_ASSERT(pRenderView->GetCurrentEye() == CCamera::eEye_Left);

	PROFILE_LABEL_SCOPE("WATER_VOLUME_CAUSTICS_GEN");

	const auto& viewInfo = GetCurrentViewInfo();
	// update view-projection matrix to render water volumes to caustics gen texture.
	{
		// NOTE: caustics gen texture is generated only once if stereo rendering is activated.
		Vec3 vDir = -viewInfo.cameraVZ;
		Vec3 vPos = viewInfo.cameraOrigin;

		const float fMaxDistance = CRenderer::CV_r_watervolumecausticsmaxdistance;
		const float fOffsetDist = fMaxDistance * 0.25f;

		// Offset in viewing direction to maximize view distance.
		vPos += Vec3(vDir.x * fOffsetDist, vDir.y * fOffsetDist, 0.0f);

		// Snap to avoid some aliasing.
		const float fSnapRange = CRenderer::CV_r_watervolumecausticssnapfactor;
		if (fSnapRange > 0.05f) // don't bother snapping if the value is low.
		{
			water::GetSnapVector(vPos, fSnapRange);
		}

		Vec3 vEye = vPos + Vec3(0.0f, 0.0f, 10.0f);

		// Create the matrices.
		Matrix44A mOrthoMatr;
		Matrix44A mViewMatr;
		mOrthoMatr.SetIdentity();
		mViewMatr.SetIdentity();
		mathMatrixOrtho(&mOrthoMatr, fMaxDistance, fMaxDistance, 0.25f, 100.0f);
		mathMatrixLookAt(&mViewMatr, vEye, vPos, Vec3(0.0f, 1.0f, 0.0f));

		// Store for projection onto the scene.
		causticInfo.m_mCausticMatr = mViewMatr * mOrthoMatr;
		causticInfo.m_mCausticMatr.Transpose();
	}

	// render water volumes to caustics gen texture.
	{
		auto& pass = m_passWaterCausticsSrcGen;

		// Prepare ========================================================================
		auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();

		pass.PrepareRenderPassForUse(commandList);

		// Execute ========================================================================
		auto& renderItemDrawer = pRenderView->GetDrawer();
		renderItemDrawer.InitDrawSubmission();

		pass.BeginExecution(m_graphicsPipeline);
		pass.SetupDrawContext(StageID, ePass_CausticsGen, TTYPE_WATERCAUSTICPASS, FB_WATER_CAUSTIC);
		pass.DrawRenderItems(pRenderView, EFSLIST_WATER);
		pass.EndExecution();

		renderItemDrawer.JobifyDrawSubmission();
		renderItemDrawer.WaitForDrawSubmission();
	}

	// Dilate caustics gen texture.
	{
		PROFILE_LABEL_SCOPE("DILATION");

		auto& pass = m_passWaterCausticsDilation;

		if (pass.IsDirty())
		{
			static CCryNameTSCRC techName("WaterCausticsInfoDilate");
			pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_None);
			pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
			pass.SetTechnique(CShaderMan::s_ShaderDeferredCaustics, techName, 0);
			pass.SetRenderTarget(0, m_pVolumeCausticsTempRT);
			pass.SetState(GS_NODEPTHTEST);
			pass.SetTextureSamplerPair(0, m_pVolumeCausticsRT, EDefaultSamplerStates::PointClamp);
		}

		pass.Execute();
	}

	// Super blur for alpha to mask edges of volumes.
	m_passBlurWaterCausticsGen0.Execute(m_pVolumeCausticsTempRT, m_pVolumeCausticsRT, 1.0f, 10.0f, true);

	////////////////////////////////////////////////
	// Procedural caustic generation
	// Generate the caustics map using the grid mesh.
	// for future:
	// - merge this somehow with shadow gen for correct projection/intersection with geometry (and lighting) - can use shadow map for position reconstruction of world around volume and project caustic geometry to it.
	// - try hardware tessellation to increase quality and reduce memory (perhaps do projection per volume instead of as a single pass, that way it's basically screen-space)
	bool bVertexUpdated = false;
	if (UpdateCausticsGrid(causticInfo, bVertexUpdated, gRenDev)) // returns true if the mesh is valid
	{
		{
			PROFILE_LABEL_SCOPE("CAUSTICS_GEN");

			auto& pass = m_passRenderCausticsGrid;
			auto& prim = m_causticsGridPrimitive;

			if (bVertexUpdated || prim.IsDirty())
			{
				D3DViewPort viewport;

				viewport.TopLeftX = 0.0f;
				viewport.TopLeftY = 0.0f;
				viewport.Width  = static_cast<float>(m_pVolumeCausticsRT->GetWidth());
				viewport.Height = static_cast<float>(m_pVolumeCausticsRT->GetHeight());
				viewport.MinDepth = 0.0f;
				viewport.MaxDepth = 1.0f;

				pass.SetRenderTarget(0, m_pVolumeCausticsRT);
				pass.SetViewport(viewport);
				pass.BeginAddingPrimitives();

				CRenderMesh* pCausticQuadMesh = static_cast<CRenderMesh*>(causticInfo.m_pCausticQuadMesh.get());
				pCausticQuadMesh->RT_CheckUpdate(pCausticQuadMesh->_GetVertexContainer(), pCausticQuadMesh->_GetVertexFormat(), 0);
				buffer_handle_t hVertexStream = pCausticQuadMesh->_GetVBStream(VSF_GENERAL);
				buffer_handle_t hIndexStream = pCausticQuadMesh->_GetIBStream();

				if (hVertexStream != ~0u && hIndexStream != ~0u)
				{
					prim.SetFlags(CRenderPrimitive::eFlags_None);
					prim.SetCullMode(eCULL_None);
					prim.SetRenderState(GS_NODEPTHTEST | GS_NOCOLMASK_RGA);

					prim.SetCustomVertexStream(hVertexStream, pCausticQuadMesh->_GetVertexFormat(), pCausticQuadMesh->GetStreamStride(VSF_GENERAL));
					prim.SetCustomIndexStream(hIndexStream, (sizeof(vtx_idx) == 2 ? RenderIndexType::Index16 : RenderIndexType::Index32));
					prim.SetDrawInfo(eptTriangleList, 0, 0, causticInfo.m_nIndexCount);

					static CCryNameTSCRC techName("WaterCausticsGen");
					prim.SetTechnique(CShaderMan::s_ShaderDeferredCaustics, techName, 0);

					prim.SetTexture(0, m_pVolumeCausticsTempRT, EDefaultResourceViews::Default, EShaderStage_Vertex);
					prim.SetSampler(0, EDefaultSamplerStates::TrilinearWrap, EShaderStage_Vertex);

					prim.SetInlineConstantBuffer(eConstantBufferShaderSlot_PerView, m_graphicsPipeline.GetMainViewConstantBuffer(), EShaderStage_Vertex);
					prim.Compile(pass);

					pass.AddPrimitive(&prim);
				}
			}

			pass.Execute();
		}

		// NOTE: this is needed to avoid a broken consistency of the cached state in SSharedState,
		//       because d3d11 runtime removes SRV (m_pVolumeCausticsRT) from pixel shader slot 0 but it still remains in the cached state.
		GetDeviceObjectFactory().GetCoreCommandList().Reset();

		// Smooth out any inconsistencies in the caustic map (pixels, etc).
		m_passBlurWaterCausticsGen1.Execute(m_pVolumeCausticsRT, m_pVolumeCausticsTempRT, 1.0f, 1.0f);
	}
}

void CWaterStage::ExecuteReflection()
{
	CRenderView* pRenderView = RenderView();

	PROFILE_LABEL_SCOPE("WATER_VOLUME_REFLECTION_GEN");

	const int32 frameID = pRenderView->GetFrameId();
	const int32 currWaterVolID = GetCurrentFrameID(frameID);
	CTexture* pCurrWaterVolRefl = m_graphicsPipelineResources.m_pTexWaterVolumeRefl[currWaterVolID];

	// Code Modification - Water Reflection Skip Scene Copy: The half-res scene copy is bound to the reflection pass only as
	// refractionHalfResTex, which the SSR ray march reads only under BACKFACE_HIT_DETECTION (disabled in Reflection.cfi),
	// and its only other reader (sun shafts) runs after the HDR post half-res downsample rewrites it. Skipping the 4K
	// read and half-res write keeps the image identical; 0 keeps the original copy.
	if (CRendererCVars::CV_r_WaterReflectionSkipSceneCopy == 0)
		m_passCopySceneTargetReflection.Execute(m_graphicsPipelineResources.m_pTexSceneTarget, m_graphicsPipelineResources.m_pTexHDRTargetScaled[0][0]);
	// End of Code Modification - Water Reflection Skip Scene Copy
	// Code Modification - Water Reflections: As a layer the texture must hold only the water SSR and its coverage; the copied
	// opaque-scene SSR would read as full coverage wherever the rippled lookup leaves the volume.
	// Code Modification - RT Reflections Replace SSR: Without the scene SSR this frame (off, or replaced by ray traced
	// reflections) its target holds an old frame; start from transparent so misses fall back to the cubemap.
	if (IsWaterVolumeSSRLayer() || !CScreenSpaceReflectionsStage::IsRequested())
	// End of Code Modification - RT Reflections Replace SSR
		CClearSurfacePass::Execute(pCurrWaterVolRefl, Clr_Transparent);
	else
		m_passCopySSReflection.Execute(m_graphicsPipelineResources.m_pTexHDRTargetMaskedScaled[0][1], pCurrWaterVolRefl);
	// End of Code Modification - Water Reflections

	// draw render items to generate water reflection texture.
	{
		auto& pass = m_passWaterReflectionGen;

		// Prepare ========================================================================
		auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();

		pass.PrepareRenderPassForUse(commandList);

		// Execute ========================================================================
		auto& renderItemDrawer = pRenderView->GetDrawer();
		renderItemDrawer.InitDrawSubmission();

		pass.BeginExecution(m_graphicsPipeline);
		pass.SetupDrawContext(StageID, ePass_ReflectionGen, TTYPE_WATERREFLPASS, FB_WATER_REFL);
		pass.DrawRenderItems(pRenderView, EFSLIST_WATER);
		pass.EndExecution();

		renderItemDrawer.JobifyDrawSubmission();
		renderItemDrawer.WaitForDrawSubmission();
	}

	m_passWaterReflectionMipmapGen.Execute(pCurrWaterVolRefl);
}

void CWaterStage::ExecuteSceneRenderPass(CSceneRenderPass& pass, uint32 stagePassID, uint32 includeFilter, uint32 excludeFilter, ERenderListID renderList)
{
	CRenderView* pRenderView = RenderView();

	// Prepare ========================================================================
	auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();

	pass.PrepareRenderPassForUse(commandList);

	// Execute ========================================================================
	auto& renderItemDrawer = pRenderView->GetDrawer();
	renderItemDrawer.InitDrawSubmission();

	pass.BeginExecution(m_graphicsPipeline);
	pass.SetupDrawContext(StageID, stagePassID, TTYPE_GENERAL, includeFilter, excludeFilter);
	pass.DrawRenderItems(pRenderView, renderList);
	pass.EndExecution();

	renderItemDrawer.JobifyDrawSubmission();
	renderItemDrawer.WaitForDrawSubmission();
}

int32 CWaterStage::GetCurrentFrameID(const int32 frameID) const
{
	return (frameID % 2);
}

int32 CWaterStage::GetPreviousFrameID(const int32 frameID) const
{
	return (frameID + 1) % 2;
}

// Code Modification - Water Reflections: Ocean depth trace SSR pass and its targets.
bool CWaterStage::IsWaterVolumeSSRLayer() const
{
	// In Cubemap + SSR mode the reflection pass keeps filling misses with the cubemap (the original path);
	// over planar or ray trace it outputs only the SSR with coverage, which needs an alpha channel.
	// Code Modification - Water Volume Mode Zero Reflection Normal: Mode 0 uses the layer too, so the per-pixel cubemap
	// with the flattened material and wave normal sits under the SSR, like the ocean (the pass only has a flat normal).
	return CRenderer::GetWaterVolumeReflectionSSR() > 0;
	// End of Code Modification - Water Volume Mode Zero Reflection Normal
}

bool CWaterStage::HasDepthTraceHistory() const
{
	// Same validity rule as the indirect lighting screen trace: the copy must come from the previous frame of
	// this view and match the current size, otherwise the reprojected radiance is unrelated to the scene.
	const CRenderView* pView = RenderView();
	if (!pView || pView->IsRecursive())
		return false;
	const int eye = pView->GetCurrentEye();
	CTexture* pHistory = m_graphicsPipelineResources.m_pTexHDRTargetPrev[eye];
	CTexture* pCurrent = m_graphicsPipelineResources.m_pTexHDRTarget;
	return m_graphicsPipelineResources.m_hdrTargetPrevFrame[eye] >= 0
		&& m_graphicsPipelineResources.m_hdrTargetPrevFrame[eye] + 1 == pView->GetFrameId()
		&& CTexture::IsTextureExist(pHistory) && CTexture::IsTextureExist(pCurrent)
		&& pHistory->GetWidth() == pCurrent->GetWidth() && pHistory->GetHeight() == pCurrent->GetHeight();
}

void CWaterStage::UpdateWaterReflectionTargets(int renderWidth, int renderHeight)
{
	const int threadID = gRenDev->GetRenderThreadID();
	const N3DEngineCommon::SOceanInfo& oceanInfo = gcpRendD3D->m_p3DEngineCommon[threadID].m_OceanInfo;
	const CRenderView* pView = RenderView();
	m_bOceanDepthTrace = CRenderer::GetOceanReflectionSSR() == 2
		&& (oceanInfo.m_nOceanRenderFlags & OCR_OCEANVOLUME_VISIBLE) != 0
		&& pView && !pView->IsRecursive();

	// The target exists only while the depth trace is selected, so the other modes allocate nothing.
	const ETEX_Format traceFormat = eTF_R16G16B16A16F;
	if (m_bOceanDepthTrace)
	{
		const int divider = CRenderer::CV_r_oceanreflections_ssr_depthtrace_resolution > 0 ? 1 : 2;
		const int width = max(1, (renderWidth + divider - 1) / divider);
		const int height = max(1, (renderHeight + divider - 1) / divider);
		if (!m_pOceanDepthTraceRT)
		{
			const std::string name = "$OceanDepthTraceReflection" + m_graphicsPipeline.GetUniqueIdentifierName();
			m_pOceanDepthTraceRT = CTexture::GetOrCreateTextureObjectPtr(name.c_str(), width, height, 1, eTT_2D, FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_RENDERTARGET, traceFormat);
		}
		if (m_pOceanDepthTraceRT && (m_pOceanDepthTraceRT->Invalidate(width, height, traceFormat) || !CTexture::IsTextureExist(m_pOceanDepthTraceRT)))
			m_pOceanDepthTraceRT->CreateRenderTarget(traceFormat, Clr_Transparent);
	}
	else if (m_pOceanDepthTraceRT && CTexture::IsTextureExist(m_pOceanDepthTraceRT))
	{
		m_pOceanDepthTraceRT->ReleaseDeviceTexture(false);
	}

	// Ray Trace mode: two history targets per family at the trace resolution, only while the mode is selected.
	for (int family = 0; family < 2; ++family)
	{
		const bool bOcean = family == 0;
		m_bWaterRayTrace[family] = pView && !pView->IsRecursive() && (bOcean
			? CRenderer::GetOceanReflectionMode() == CRenderer::eWaterReflectionMode_RayTrace && (oceanInfo.m_nOceanRenderFlags & OCR_OCEANVOLUME_VISIBLE) != 0
			: CRenderer::GetWaterVolumeReflectionMode() == CRenderer::eWaterReflectionMode_RayTrace);
		if (m_bWaterRayTrace[family])
		{
			const float scale = clamp_tpl(bOcean ? CRenderer::CV_r_oceanreflections_rt_resolution_scale : CRenderer::CV_r_watervolumereflections_rt_resolution_scale, 0.25f, 1.0f);
			const int width = max(int(renderWidth * scale), 1);
			const int height = max(int(renderHeight * scale), 1);
			for (int index = 0; index < 2; ++index)
			{
				_smart_ptr<CTexture>& pTarget = m_pWaterRayTraceRT[family][index];
				// Code Modification - Water Reflection Smoothness Blur: The water-volume trace keeps a mip chain the surface blurs
				// with by smoothness. The flag is fixed at creation, so a toggle of the switch recreates the target.
				const bool bWantMips = !bOcean && CRenderer::CV_r_watervolumereflections_smoothness_blur > 0;
				if (pTarget && CTexture::IsTextureExist(pTarget) && (pTarget->GetNumMips() > 1) != bWantMips)
					pTarget = nullptr;
				if (!pTarget)
				{
					const std::string name = std::string(bOcean ? "$OceanRayTraceReflection" : "$WaterVolumeRayTraceReflection")
						+ (index ? "1" : "0") + (bWantMips ? "Mips" : "") + m_graphicsPipeline.GetUniqueIdentifierName();
					pTarget = CTexture::GetOrCreateTextureObjectPtr(name.c_str(), width, height, 1, eTT_2D,
						(bWantMips ? FT_FORCE_MIPS : FT_NOMIPS) | FT_DONT_STREAM | FT_USAGE_RENDERTARGET, traceFormat);
				}
				// End of Code Modification - Water Reflection Smoothness Blur
				if (pTarget && (pTarget->Invalidate(width, height, traceFormat) || !CTexture::IsTextureExist(pTarget)))
				{
					pTarget->CreateRenderTarget(traceFormat, Clr_Transparent);
					m_waterRayTraceHistoryFrame[family] = -1;
					m_waterRayTraceClearedTargets[family] = 0; // Code Modification - Water Reflections RT Idle: a new target is cleared by the resolve
				}
			}
			m_waterRayTraceWrite[family] = pView->GetFrameId() & 1;
		}
		else
		{
			for (_smart_ptr<CTexture>& pTarget : m_pWaterRayTraceRT[family])
			{
				if (pTarget && CTexture::IsTextureExist(pTarget))
					pTarget->ReleaseDeviceTexture(false);
			}
			m_waterRayTraceHistoryFrame[family] = -1;
		}
	}

	// Code Modification - Ocean Trace Reflection Blur: Same scale as the planar blur, from the same ocean material slider
	// and camera height (D3DFXPipeline fAnisoScale). Slider 0 allocates nothing and binds the original targets.
	m_oceanTraceBlurScale = 0.0f;
	if (m_bOceanDepthTrace || m_bWaterRayTrace[0])
	{
		float materialBlurScale = 0.0f;
		for (const SRendItem& renderItem : RenderView()->GetRenderItems(EFSLIST_WATER))
		{
			if (!renderItem.pElem || renderItem.pElem->mfGetType() != eDATA_WaterOcean)
				continue;
			SShaderItem shaderItem;
			SRendItem::ExtractShaderItem(renderItem.SortVal, renderItem.nBatchFlags, shaderItem);
			if (OceanPlanarReflections::TryGetBlurScale(shaderItem, materialBlurScale))
				break;
		}
		const float cameraHeight = fabs(fabs(oceanInfo.m_fWaterLevel) - GetCurrentViewInfo().cameraOrigin.z);
		m_oceanTraceBlurScale = OceanPlanarReflections::ComputeBlurPixelScale(cameraHeight, materialBlurScale);
	}
	// Code Modification - Water Volume Trace Reflection Blur: Same slider and pixel scale as the water-volume planar blur, with
	// the camera distance measured to the selected (possibly tilted) plane and the gather direction projected from its normal.
	m_waterVolumeTraceBlurScale = 0.0f;
	m_waterVolumeTraceBlurDir = Vec2(0.0f, -1.0f);
	if (m_bWaterRayTrace[1] && RenderView()->m_bWaterVolumeRayTracePlane)
	{
		const Vec4 plane = RenderView()->m_waterVolumeRayTracePlane; // dot(n, p) = w
		const Vec3 normal(plane.x, plane.y, plane.z);
		const CCamera& camera = RenderView()->GetCamera(CCamera::eEye_Left);
		const float distance = fabsf(normal.Dot(camera.GetPosition()) - plane.w);
		m_waterVolumeTraceBlurScale = OceanPlanarReflections::ComputeBlurPixelScale(distance, RenderView()->m_waterVolumeRayTraceBlurScale);
		const Matrix34& cameraMatrix = camera.GetMatrix();
		const Vec2 direction(normal.Dot(cameraMatrix.GetColumn0()), -normal.Dot(cameraMatrix.GetColumn2()));
		if (direction.GetLength2() > 1e-6f)
			m_waterVolumeTraceBlurDir = direction.GetNormalized();
	}
	// End of Code Modification - Water Volume Trace Reflection Blur
	CTexture* const pBlurSources[3] = {
		m_bOceanDepthTrace ? m_pOceanDepthTraceRT.get() : nullptr,
		m_bWaterRayTrace[0] ? m_pWaterRayTraceRT[0][0].get() : nullptr,
		m_bWaterRayTrace[1] ? m_pWaterRayTraceRT[1][0].get() : nullptr }; // Code Modification - Water Volume Trace Reflection Blur
	for (int index = 0; index < 3; ++index)
	{
		_smart_ptr<CTexture>& pTarget = m_pOceanTraceBlurRT[index];
		CTexture* pSource = pBlurSources[index];
		const float blurScale = index == 2 ? m_waterVolumeTraceBlurScale : m_oceanTraceBlurScale; // Code Modification - Water Volume Trace Reflection Blur
		if (blurScale > 0.0f && pSource && CTexture::IsTextureExist(pSource))
		{
			const int width = pSource->GetWidth();
			const int height = pSource->GetHeight();
			// Code Modification - Water Reflection Smoothness Blur: Mips only for the water-volume blur; a toggle recreates it.
			const bool bWantMips = index == 2 && CRenderer::CV_r_watervolumereflections_smoothness_blur > 0;
			if (pTarget && CTexture::IsTextureExist(pTarget) && (pTarget->GetNumMips() > 1) != bWantMips)
				pTarget = nullptr;
			// End of Code Modification - Water Reflection Smoothness Blur
			if (!pTarget)
			{
				static const char* const blurNames[3] = { "$OceanDepthTraceReflectionBlur", "$OceanRayTraceReflectionBlur", "$WaterVolumeRayTraceReflectionBlur" };
				const std::string name = std::string(blurNames[index]) + m_graphicsPipeline.GetUniqueIdentifierName();
				// Code Modification - Water Reflection Smoothness Blur: The water-volume blur output keeps a mip chain too.
				pTarget = CTexture::GetOrCreateTextureObjectPtr((name + (bWantMips ? "Mips" : "")).c_str(), width, height, 1, eTT_2D,
					(bWantMips ? FT_FORCE_MIPS : FT_NOMIPS) | FT_DONT_STREAM | FT_USAGE_RENDERTARGET, traceFormat);
				// End of Code Modification - Water Reflection Smoothness Blur
			}
			if (pTarget && (pTarget->Invalidate(width, height, traceFormat) || !CTexture::IsTextureExist(pTarget)))
				pTarget->CreateRenderTarget(traceFormat, Clr_Transparent);
		}
		else if (pTarget && CTexture::IsTextureExist(pTarget))
		{
			pTarget->ReleaseDeviceTexture(false);
		}
	}
	// End of Code Modification - Ocean Trace Reflection Blur

	// The water-volume reflection texture has no alpha by default; the SSR layer needs coverage in alpha.
	// The original format comes back as soon as the layer is no longer used.
	const ETEX_Format reflectionFormat = IsWaterVolumeSSRLayer() ? CRendererResources::GetHDRFormat(true, false) : CRendererResources::GetHDRFormat(false, true);
	for (CTexture* pReflection : m_graphicsPipelineResources.m_pTexWaterVolumeRefl)
	{
		if (CTexture::IsTextureExist(pReflection) && pReflection->GetSrcFormat() != reflectionFormat && pReflection->Invalidate(0, 0, reflectionFormat))
			pReflection->CreateRenderTarget(reflectionFormat, Clr_Unknown);
	}
}

// Resolve of the ray traced water reflection. The trace comes from the indirect lighting renderer, which ran
// earlier this frame; the resolve writes the target bound to the surface pass for this frame.
void CWaterStage::ExecuteWaterRayTraceResolve(int family)
{
	PROFILE_LABEL_SCOPE("WATER_RAY_TRACE_RESOLVE");

	CRenderView* pRenderView = RenderView();
	const int frame = pRenderView->GetFrameId();
	const int write = m_waterRayTraceWrite[family];
	CTexture* pOutput = m_pWaterRayTraceRT[family][write];
	CTexture* pHistory = m_pWaterRayTraceRT[family][write ^ 1];
	if (!CTexture::IsTextureExist(pOutput))
		return;

	CTexture* pTrace = nullptr;
#if defined(FEATURE_SVO_GI)
	if (CSvoRenderer* pSvo = CSvoRenderer::GetInstance())
		pTrace = pSvo->GetWaterReflectionTrace(family, pRenderView);
#endif
	if (pTrace)
		m_waterRayTraceTraceFrame[family] = frame;

	const bool bHistory = m_waterRayTraceHistoryFrame[family] >= 0 && m_waterRayTraceHistoryFrame[family] + 1 == frame
		&& CTexture::IsTextureExist(pHistory) && pHistory->GetWidth() == pOutput->GetWidth() && pHistory->GetHeight() == pOutput->GetHeight();
	// Without a trace (shader compile, scene warm-up) the last result is kept for a short while; after that the water
	// falls back to the cubemap and SSR. It never falls back to the Planar mode, which would allocate its capture.
	const bool bHold = !pTrace && bHistory && frame - m_waterRayTraceTraceFrame[family] <= 60;
	// Code Modification - Water Reflections RT Idle: With the Ray Trace mode on and no water surface on screen, every frame
	// cleared a full trace-resolution target (and rebuilt its mips) only to read as empty. Both alternating targets are cleared
	// once; after that the frame skips the work until a trace or a held result writes them again.
	m_bWaterRayTraceIdle[family] = false;
	if (!pTrace && !bHold)
	{
		m_waterRayTraceHistoryFrame[family] = -1;
		if (m_waterRayTraceClearedTargets[family] >= 2)
		{
			m_bWaterRayTraceIdle[family] = true;
			return;
		}
		++m_waterRayTraceClearedTargets[family];
		CClearSurfacePass::Execute(pOutput, Clr_Transparent);
		return;
	}
	m_waterRayTraceClearedTargets[family] = 0;
	// End of Code Modification - Water Reflections RT Idle

	const bool bOcean = family == 0;
	// Mode 3 (NRD) belongs to the opaque reflections; the water uses the temporal and spatial filter instead.
	const int denoiser = min(clamp_tpl(bOcean ? CRenderer::CV_r_oceanreflections_rt_denoiser : CRenderer::CV_r_watervolumereflections_rt_denoiser, 0, 3), 2);
	Vec4 plane(0.0f, 0.0f, 1.0f, 0.0f);
	if (bOcean)
	{
		const int threadID = gRenDev->GetRenderThreadID();
		plane.w = gcpRendD3D->m_p3DEngineCommon[threadID].m_OceanInfo.m_fWaterLevel;
	}
	else
	{
		plane = pRenderView->m_waterVolumeRayTracePlane;
	}

	auto& pass = bOcean ? m_passOceanRayTraceResolve : m_passWaterVolumeRayTraceResolve;
	static CCryNameTSCRC techName("WaterRayTraceResolve");
	pass.SetTechnique(CShaderMan::s_ShaderDeferredCaustics, techName, 0);
	pass.SetRenderTarget(0, pOutput);
	pass.SetState(GS_NODEPTHTEST);
	pass.SetTexture(0, pTrace ? pTrace : CRendererResources::s_ptexBlack);
	pass.SetTexture(1, bHistory ? pHistory : CRendererResources::s_ptexBlack);
	pass.SetSampler(0, EDefaultSamplerStates::TrilinearClamp);
	pass.SetSampler(1, EDefaultSamplerStates::PointClamp);
	pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
	pass.SetRequirePerViewConstantBuffer(true);

	pass.BeginConstantUpdate();
	static CCryNameR paramResolve("waterRayTraceResolveParams");
	static CCryNameR paramResolve2("waterRayTraceResolveParams2");
	static CCryNameR paramPlane("waterRayTraceResolvePlane");
	static CCryNameR paramReproject("waterRayTraceResolveReproject");
	const bool bUseHistory = bHistory && (denoiser > 0 || bHold);
	pass.SetConstant(paramResolve, Vec4(float(denoiser), pTrace ? 1.0f : 0.0f, bUseHistory ? 1.0f : 0.0f, denoiser >= 2 ? 0.9f : 0.85f));
	const float fullResScale = float(m_graphicsPipelineResources.m_pTexLinearDepth->GetWidth()) / float(max(1, pOutput->GetWidth()));
	pass.SetConstant(paramResolve2, Vec4(fullResScale, 0.0f, 0.0f, 0.0f));
	pass.SetConstant(paramPlane, plane);
	const Matrix44 reprojectToPrev = GetCurrentViewInfo().GetReprojection();
	pass.SetConstantArray(paramReproject, (const Vec4*)reprojectToPrev.GetData(), 4);

	pass.Execute();
	m_waterRayTraceHistoryFrame[family] = frame;
}

void CWaterStage::ExecuteOceanDepthTrace()
{
	PROFILE_LABEL_SCOPE("OCEAN_DEPTH_TRACE_REFLECTION");

	CRenderView* pRenderView = RenderView();
	const int eye = pRenderView->GetCurrentEye();
	const int threadID = gRenDev->GetRenderThreadID();
	const N3DEngineCommon::SOceanInfo& oceanInfo = gcpRendD3D->m_p3DEngineCommon[threadID].m_OceanInfo;

	auto& pass = m_passOceanDepthTrace;
	static CCryNameTSCRC techName("OceanDepthTraceReflection");
	pass.SetTechnique(CShaderMan::s_ShaderDeferredCaustics, techName, 0);
	pass.SetRenderTarget(0, m_pOceanDepthTraceRT);
	pass.SetState(GS_NODEPTHTEST);
	pass.SetTexture(0, m_graphicsPipelineResources.m_pTexLinearDepthScaled[0]);
	pass.SetTexture(1, m_graphicsPipelineResources.m_pTexSceneNormalsMap);
	pass.SetTexture(2, m_graphicsPipelineResources.m_pTexHDRTargetPrev[eye]);
	pass.SetTexture(3, m_graphicsPipelineResources.m_pTexLinearDepth);
	pass.SetSampler(0, EDefaultSamplerStates::TrilinearClamp);
	pass.SetSampler(1, EDefaultSamplerStates::PointClamp);
	pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
	pass.SetRequirePerViewConstantBuffer(true);

	pass.BeginConstantUpdate();

	static CCryNameR paramTrace("oceanDepthTraceParams");
	static CCryNameR paramTrace2("oceanDepthTraceParams2");
	static CCryNameR paramReproject("oceanDepthTraceReproject");
	const float fullResScale = float(m_graphicsPipelineResources.m_pTexLinearDepth->GetWidth()) / float(max(1, m_pOceanDepthTraceRT->GetWidth()));
	pass.SetConstant(paramTrace, Vec4(oceanInfo.m_fWaterLevel,
		float(clamp_tpl(CRenderer::CV_r_oceanreflections_ssr_depthtrace_steps, 4, 128)),
		max(CRenderer::CV_r_oceanreflections_ssr_depthtrace_thickness, 0.01f),
		max(CRenderer::CV_r_oceanreflections_ssr_depthtrace_max_distance, 1.0f)));
	pass.SetConstant(paramTrace2, Vec4(fullResScale, HasDepthTraceHistory() ? 1.0f : 0.0f, 0.07f, 0.0f));
	const Matrix44 reprojectToPrev = GetCurrentViewInfo().GetReprojection();
	pass.SetConstantArray(paramReproject, (const Vec4*)reprojectToPrev.GetData(), 4);

	pass.Execute();
}

// Code Modification - Ocean Trace Reflection Blur: Planar-matched one-sided blur of a traced ocean reflection layer.
void CWaterStage::ExecuteOceanTraceReflectionBlur(CFullscreenPass& pass, CTexture* pSource, CTexture* pTarget, bool bPremultiplied, float blurScale, const Vec2& direction)
{
	if (blurScale <= 0.0f || !CTexture::IsTextureExist(pSource) || !CTexture::IsTextureExist(pTarget))
		return;

	PROFILE_LABEL_SCOPE("OCEAN_TRACE_REFLECTION_BLUR");
	static CCryNameTSCRC techName("OceanTraceReflectionBlur");
	pass.SetTechnique(CShaderMan::s_ShaderDeferredCaustics, techName, 0);
	pass.SetRenderTarget(0, pTarget);
	pass.SetState(GS_NODEPTHTEST);
	pass.SetTexture(0, pSource);
	pass.SetSampler(0, EDefaultSamplerStates::TrilinearClamp);
	pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
	pass.BeginConstantUpdate();
	// The planar capture is mirrored vertically against the screen (an upright camera below the water), so its +v
	// gather is -v here. The same field of view and the fixed 423-pixel reference keep the planar screen footprint.
	static CCryNameR paramBlur("oceanTraceBlurParams");
	// Code Modification - Water Volume Trace Reflection Blur: Direction and scale come from the caller (ocean: (0, -1)).
	pass.SetConstant(paramBlur, Vec4(direction.x * blurScale / 423.0f, direction.y * blurScale / 423.0f, bPremultiplied ? 1.0f : 0.0f, 0.0f));
	// End of Code Modification - Water Volume Trace Reflection Blur
	pass.Execute();
}
// End of Code Modification - Ocean Trace Reflection Blur
// End of Code Modification - Water Reflections
