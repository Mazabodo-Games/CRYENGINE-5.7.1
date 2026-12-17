// Copyright 2015-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "StandardGraphicsPipeline.h"

#include "ShadowMap.h"
#include "SceneGBuffer.h"
#include "SceneDepth.h"
#include "SceneForward.h"
#include "Sky.h"
#include "SceneCustom.h"
#include "AutoExposure.h"
#include "Bloom.h"
#include "HeightMapAO.h"
#include "ScreenSpaceObscurance.h"
#include "ScreenSpaceReflections.h"
#include "ScreenSpaceSSS.h"
#include "VolumetricFog.h"
#include "Fog.h"
#include "VolumetricClouds.h"
#include "Water.h"
#include "MotionBlur.h"
#include "DepthOfField.h"
#include "SunShafts.h"
#include "ToneMapping.h"
#include "PostAA.h"
#include "ComputeSkinning.h"
#include "GpuParticles.h"
#include "ClipVolumes.h"
#include "DeferredDecals.h"
#include "ShadowMask.h"
#include "TiledShading.h"
#include "ColorGrading.h"
#include "WaterRipples.h"
#include "LensOptics.h"
#include "PostEffects.h"
#include "Rain.h"
#include "Snow.h"
// Code Modification - Ocean Wetness
#include "OceanWetness.h"
// End of Code Modification - Ocean Wetness
#include "MobileComposition.h"
#include "OmniCamera.h"
#include "TiledLightVolumes.h"
#include "DebugRenderTargets.h"
#include "HairStrands.h" // Code Modification - Strand Hair Stage

#include "Common/TypedConstantBuffer.h"
#include "Common/Textures/TextureHelpers.h"
#include "Common/Include_HLSL_CPP_Shared.h"
#include "../Common/RenderView.h"

#include "Common/RenderDisplayContext.h"

#include "../D3DPostProcess.h"
#include "Common/ReverseDepth.h"
#include "D3D_SVO.h"
#include "DLSS/StreamlineDLSS.h" // Code Modification - DLSS HDR Evaluate

CStandardGraphicsPipeline::CStandardGraphicsPipeline(const IRenderer::SGraphicsPipelineDescription& desc, const std::string& uniqueIdentifier, const SGraphicsPipelineKey key)
	: CGraphicsPipeline(desc, uniqueIdentifier, key)
{
}

void CStandardGraphicsPipeline::Init()
{
	MEMSTAT_CONTEXT(EMemStatContextType::Other, "CStandardGraphicsPipeline::Init");

	// Register all other stages that don't need the global PSO cache
	RegisterStage<CSceneCustomStage>();
	RegisterStage<CHeightMapAOStage>();
	RegisterStage<CScreenSpaceObscuranceStage>();
	RegisterStage<CScreenSpaceReflectionsStage>();
	RegisterStage<CScreenSpaceSSSStage>();
	RegisterStage<CVolumetricCloudsStage>();
	RegisterStage<CWaterRipplesStage>();
	RegisterStage<CMotionBlurStage>();
	RegisterStage<CDepthOfFieldStage>();
	RegisterStage<CAutoExposureStage>();
	RegisterStage<CBloomStage>();
	RegisterStage<CToneMappingStage>();
	RegisterStage<CSunShaftsStage>();
	RegisterStage<CPostAAStage>();
	RegisterStage<CComputeSkinningStage>();
	RegisterStage<CComputeParticlesStage>();
	RegisterStage<CDeferredDecalsStage>();
	RegisterStage<CShadowMaskStage>();
	RegisterStage<CTiledShadingStage>();
	RegisterStage<CWaterStage>(); // Has a custom PSO cache like Forward
	RegisterStage<CLensOpticsStage>();
	RegisterStage<CColorGradingStage>();
	RegisterStage<CPostEffectStage>();
	RegisterStage<CRainStage>();
	RegisterStage<CSnowStage>();
	// Code Modification - Ocean Wetness
	RegisterStage<COceanWetnessStage>();
	// End of Code Modification - Ocean Wetness
	RegisterStage<CSceneDepthStage>();
	RegisterStage<COmniCameraStage>();
	RegisterStage<CVolumetricFogStage>();
	RegisterStage<CHairStrandsStage>(); // Code Modification - Strand Hair Stage

	// Register and initialize all common stages
	CGraphicsPipeline::Init();

	// Out-of-pipeline passes for display
	m_HDRToFramePass.reset(new CStretchRectPass(this));
	m_PostToFramePass.reset(new CStretchRectPass(this));
	m_FrameToFramePass.reset(new CStretchRectPass(this));

	m_HQSubResPass[0].reset(new CStableDownsamplePass(this));
	m_HQSubResPass[1].reset(new CStableDownsamplePass(this));
	m_LQSubResPass[0].reset(new CStretchRectPass(this));
	m_LQSubResPass[1].reset(new CStretchRectPass(this));

	m_ResolvePass.reset(new CStretchRectPass(this));
	m_DownscalePass.reset(new CDownsamplePass(this));
	m_UpscalePass.reset(new CSharpeningUpsamplePass(this));
	m_AnisoVBlurPass.reset(new CAnisotropicVerticalBlurPass(this));

	m_bInitialized = true;
}

//////////////////////////////////////////////////////////////////////////
void CStandardGraphicsPipeline::Resize(int renderWidth, int renderHeight)
{
	CGraphicsPipeline::Resize(renderWidth, renderHeight);
}

//////////////////////////////////////////////////////////////////////////
void CStandardGraphicsPipeline::ShutDown()
{
	m_bInitialized = false;

	CGraphicsPipeline::ShutDown();
	CGraphicsPipeline::SetCurrentRenderView(nullptr);

	m_HDRToFramePass.reset();
	m_PostToFramePass.reset();
	m_FrameToFramePass.reset();

	m_HQSubResPass[0].reset();
	m_HQSubResPass[1].reset();
	m_LQSubResPass[0].reset();
	m_LQSubResPass[1].reset();

	m_ResolvePass.reset();
	m_DownscalePass.reset();
	m_UpscalePass.reset();
}

//////////////////////////////////////////////////////////////////////////
void CStandardGraphicsPipeline::Update(EShaderRenderingFlags renderingFlags)
{
	FUNCTION_PROFILER_RENDERER();

	m_numInvalidDrawcalls = 0;
	GenerateMainViewConstantBuffer();

	if (!m_changedCVars.GetCVars().empty())
	{
		CGraphicsPipeline::OnCVarsChanged(m_changedCVars);
		m_changedCVars.Reset();
	}

#if DURANGO_USE_ESRAM
	if (!CRendererResources::s_ptexNormalsFitting->IsESRAMResident())
		CRendererResources::s_ptexNormalsFitting->AcquireESRAMResidency(CDeviceResource::eResCoherence_Transfer);
	if (!CRendererResources::s_ptexPerlinNoiseMap->IsESRAMResident())
		CRendererResources::s_ptexPerlinNoiseMap->AcquireESRAMResidency(CDeviceResource::eResCoherence_Transfer);
	GetCurrentRenderView()->GetDepthTarget()->AcquireESRAMResidency(CDeviceResource::eResCoherence_Uninitialize);
#endif

	m_renderingFlags = renderingFlags;
	CGraphicsPipeline::Update(renderingFlags);
}

//////////////////////////////////////////////////////////////////////////
void CStandardGraphicsPipeline::ExecuteHDRPostProcessing()
{
	FUNCTION_PROFILER_RENDERER();
	PROFILE_LABEL_SCOPE("POST_EFFECTS_HDR");

	const auto& viewInfo = GetCurrentViewInfo(CCamera::eEye_Left);
	PostProcessUtils().m_pView = viewInfo.viewMatrix;
	PostProcessUtils().m_pProj = viewInfo.projMatrix;

	PostProcessUtils().m_pViewProj = PostProcessUtils().m_pView * PostProcessUtils().m_pProj;
	PostProcessUtils().m_pViewProj = ReverseDepthHelper::Convert(PostProcessUtils().m_pViewProj);
	PostProcessUtils().m_pViewProj.Transpose();

	if (GetStage<CRainStage>()->IsStageActive(m_renderingFlags))
		GetStage<CRainStage>()->Execute();

	// Code Modification - HDR History From Tone Map: Without depth of field, motion blur and snow nothing writes the HDR
	// target between here and tone mapping, and nothing reads the history in between (motion blur does), so tone mapping
	// can write the history as a second target instead of the full screen copy below. Not with the DLSS HDR path or the
	// tone mapping debug view, which skip that tone mapping pass.
	CTexture* pToneMapHistory = nullptr;
	if (CRendererCVars::CV_r_HDRHistoryFromToneMap
	    && !GetStage<CDepthOfFieldStage>()->IsStageActive(m_renderingFlags)
	    && !GetStage<CMotionBlurStage>()->IsStageActive(m_renderingFlags)
	    && !GetStage<CSnowStage>()->WillDrawSnow()
	    && !CStreamlineDLSS::Get().IsHDREvaluateRequested()
	    && !GetStage<CToneMappingStage>()->IsDebugDrawEnabled())
	{
		CTexture* pHistory = m_pipelineResources.m_pTexHDRTargetPrev[GetCurrentRenderView()->GetCurrentEye()];
		CTexture* pCurrent = m_pipelineResources.m_pTexHDRTarget;
		if (CTexture::IsTextureExist(pCurrent) && CTexture::IsTextureExist(pHistory)
		    && pCurrent->GetWidth() == pHistory->GetWidth() && pCurrent->GetHeight() == pHistory->GetHeight())
			pToneMapHistory = pHistory;
	}
	// End of Code Modification - HDR History From Tone Map

	// Note: MB uses m_pTexHDRTargetPrev to avoid doing another copy, so this should be right before the MB pass
	{
		// Code Modification - SVOGI Screen Depth Trace History: Track the view whose HDR was copied.
		const CRenderView* pView = GetCurrentRenderView();
		const int eye = pView->GetCurrentEye();
		CTexture* pHistory = m_pipelineResources.m_pTexHDRTargetPrev[eye];
		CTexture* pCurrent = m_pipelineResources.m_pTexHDRTarget;
		if (!pToneMapHistory) // Code Modification - HDR History From Tone Map: written by tone mapping instead
			m_FrameToFramePass->Execute(pCurrent, pHistory);
		m_pipelineResources.m_hdrTargetPrevFrame[eye] = CTexture::IsTextureExist(pCurrent) && CTexture::IsTextureExist(pHistory)
			&& pCurrent->GetWidth() == pHistory->GetWidth() && pCurrent->GetHeight() == pHistory->GetHeight()
			&& CShaderMan::s_shPostEffects ? pView->GetFrameId() : -1;
		// End of Code Modification - SVOGI Screen Depth Trace History
	}

	if (GetStage<CDepthOfFieldStage>()->IsStageActive(m_renderingFlags))
		GetStage<CDepthOfFieldStage>()->Execute();

	if (GetStage<CMotionBlurStage>()->IsStageActive(m_renderingFlags))
		GetStage<CMotionBlurStage>()->Execute();

	if (GetStage<CSnowStage>()->IsStageActive(m_renderingFlags))
		GetStage<CSnowStage>()->Execute();

	// Half resolution downsampling
	if (GetStage<CAutoExposureStage>()->IsStageActive(m_renderingFlags) ||
	    GetStage<CBloomStage>()->IsStageActive(m_renderingFlags) ||
	    GetStage<CSunShaftsStage>()->IsStageActive(m_renderingFlags))
	{
		PROFILE_LABEL_SCOPE("HALFRES_DOWNSAMPLE_HDRTARGET");

		if (CRendererCVars::CV_r_HDRBloomQuality > 1)
			m_HQSubResPass[0]->Execute(m_pipelineResources.m_pTexHDRTarget, m_pipelineResources.m_pTexHDRTargetScaled[0][0], true);
		else
			m_LQSubResPass[0]->Execute(m_pipelineResources.m_pTexHDRTarget, m_pipelineResources.m_pTexHDRTargetScaled[0][0]);
	}

	// Quarter resolution downsampling
	if (GetStage<CAutoExposureStage>()->IsStageActive(m_renderingFlags) ||
	    GetStage<CBloomStage>()->IsStageActive(m_renderingFlags))
	{
		PROFILE_LABEL_SCOPE("QUARTER_RES_DOWNSAMPLE_HDRTARGET");

		if (CRendererCVars::CV_r_HDRBloomQuality > 0)
			m_HQSubResPass[1]->Execute(m_pipelineResources.m_pTexHDRTargetScaled[0][0], m_pipelineResources.m_pTexHDRTargetScaled[1][0], CRendererCVars::CV_r_HDRBloomQuality >= 1);
		else
			m_LQSubResPass[1]->Execute(m_pipelineResources.m_pTexHDRTargetScaled[0][0], m_pipelineResources.m_pTexHDRTargetScaled[1][0]);
	}

	// reads CRendererResources::s_ptexHDRTargetScaled[1][0]
	if (GetStage<CAutoExposureStage>()->IsStageActive(m_renderingFlags))
		GetStage<CAutoExposureStage>()->Execute();

	// reads CRendererResources::s_ptexHDRTargetScaled[1][0] and then kills it
	if (GetStage<CBloomStage>()->IsStageActive(m_renderingFlags))
		GetStage<CBloomStage>()->Execute();

	// writes m_graphicsPipelineResources.m_pTexSceneTargetR11G11B10F[0]
	if (GetStage<CLensOpticsStage>()->IsStageActive(m_renderingFlags))
		GetStage<CLensOpticsStage>()->Execute();

	// reads CRendererResources::s_ptexHDRTargetScaled[0][0]
	if (GetStage<CSunShaftsStage>()->IsStageActive(m_renderingFlags))
		GetStage<CSunShaftsStage>()->Execute();

	if (GetStage<CColorGradingStage>()->IsStageActive(m_renderingFlags))
		GetStage<CColorGradingStage>()->Execute();

	// Code Modification - DLSS HDR Evaluate: With r_DLSS_HDR 1, DLSS upscales the HDR scene here and tone mapping runs at
	// the output size; on success the render-size tone mapping is skipped (the LDR chain that follows still runs on the
	// render-size targets, but CD3D9Renderer::ResolveDLSS presents the output-size result). Any failure keeps the
	// original tone mapping, so the frame falls back to the LDR evaluate or the native upscale.
	if (ExecuteDLSSHDR())
		return;
	// End of Code Modification - DLSS HDR Evaluate

	// 0 is used for disable debugging and 1 is used to just show the average and estimated luminance, and exposure values.
	if (GetStage<CToneMappingStage>()->IsDebugDrawEnabled())
		GetStage<CToneMappingStage>()->ExecuteDebug();
	else if (pToneMapHistory) // Code Modification - HDR History From Tone Map
		GetStage<CToneMappingStage>()->ExecuteWithHistory(pToneMapHistory);
	else
		GetStage<CToneMappingStage>()->Execute();
}

// Code Modification - DLSS HDR Evaluate: DLSS on the HDR scene (before tone mapping), then tone mapping and color grading
// at the output size into the DLSS output target. Depth of field, motion blur, bloom, sun shafts and the luminance were
// computed above at the render size: the blurs are therefore upscaled by DLSS, and the low-frequency textures are
// sampled by UV in the output-size tone mapping.
bool CStandardGraphicsPipeline::ExecuteDLSSHDR()
{
	CStreamlineDLSS& dlss = CStreamlineDLSS::Get();
	if (!dlss.IsHDREvaluateRequested() || GetStage<CToneMappingStage>()->IsDebugDrawEnabled())
		return false;

	CRenderView* pRenderView = GetCurrentRenderView();
	CRenderDisplayContext* pDC = gcpRendD3D->GetActiveDisplayContext();
	CTexture* pBackBuffer = pDC ? pDC->GetCurrentBackBuffer() : nullptr;
	if (!pRenderView || pRenderView->IsRecursive() || !pBackBuffer || !pRenderView->GetDepthTarget())
		return false;

	CPostAAStage* pPostAA = GetStage<CPostAAStage>();
	if (!pPostAA || !pPostAA->PrepareDLSSMotionVectors())
		return false; // not the DLSS main view (reflection, preview, size mismatch)

	CTexture* pHDROutput = dlss.GetHDROutputTarget(pBackBuffer->GetWidth(), pBackBuffer->GetHeight());
	CTexture* pOutput = dlss.GetOutputTarget(pBackBuffer->GetWidth(), pBackBuffer->GetHeight());
	if (!pHDROutput || !pOutput)
		return false;

	// Ray Reconstruction: the G-buffer guides are the fallback when the ray tracing passes set none for this frame.
	CStreamlineDLSS::SRRGuides gbufferGuides;
	const CStreamlineDLSS::SRRGuides* pFallbackGuides = nullptr;
	if (dlss.IsRayReconstructionActive())
	{
		// Skip the fallback pass when the ray tracing passes already published guides for this frame (the evaluate
		// would ignore the G-buffer set anyway); its targets stay allocated for frames without ray tracing guides.
		if (!dlss.HasRayReconstructionGuidesThisFrame() &&
		    pPostAA->PrepareDLSSRRGuides(gbufferGuides.pDiffuseAlbedo, gbufferGuides.pSpecularAlbedo, gbufferGuides.pNormalRoughness))
			pFallbackGuides = &gbufferGuides;
	}
	else
		pPostAA->ReleaseDLSSRRGuides();

	bool bEvaluated = false;
	{
		PROFILE_LABEL_SCOPE("RESOLVE_DLSS_HDR");
		const SRenderViewInfo& viewInfo = pRenderView->GetViewInfo(CCamera::eEye_Left);
		bEvaluated = dlss.Evaluate(m_pipelineResources.m_pTexHDRTarget, pRenderView->GetDepthTarget(), pPostAA->GetDLSSMotionVectors(), pHDROutput,
		                           viewInfo, pRenderView->m_vProjMatrixSubPixoffset, pRenderView->GetFrameId(), true, pFallbackGuides);
	}
	if (!bEvaluated)
		return false;

	GetStage<CToneMappingStage>()->ExecuteOutputResolution(pHDROutput, pOutput);
	// Code Modification - Anime Outline DLSS HDR: This output-size target is what gets presented; the render-size
	// LDR chain that still runs afterwards is discarded, so the outline is composited here. Its resolve samples
	// the render-size mask by UV, and the call in the post chain is then skipped for this frame.
	GetStage<CSceneCustomStage>()->ExecuteAnimeOutline(pOutput);
	// End of Code Modification - Anime Outline DLSS HDR
	dlss.TagHUDLessColor(pOutput);
	dlss.MarkHDRFrameResolved(pRenderView->GetFrameId());
	return true;
}
// End of Code Modification - DLSS HDR Evaluate

void CStandardGraphicsPipeline::Execute()
{
	FUNCTION_PROFILER_RENDERER();

	CD3D9Renderer* pRenderer = gcpRendD3D;
	CRenderView* pRenderView = GetCurrentRenderView();
	auto& renderItemDrawer = pRenderView->GetDrawer();
	CTexture* pZTexture = pRenderView->GetDepthTarget();

	m_renderPassScheduler.SetEnabled(true);

	PROFILE_LABEL_PUSH("GRAPHICS_PIPELINE");

	// Generate cloud volume textures for shadow mapping. Only needs view, and needs to run before ShadowMaskgen.
	GetStage<CVolumetricCloudsStage>()->ExecuteShadowGen();

	if (pRenderView->GetCurrentEye() != CCamera::eEye_Right)
	{
		// Compute algorithms
		GetStage<CComputeSkinningStage>()->Execute();

		// Revert resource states to graphics pipeline
		GetStage<CComputeParticlesStage>()->PreDraw();
		GetStage<CComputeSkinningStage>()->PreDraw();

		if (GetStage<CRainStage>()->IsRainOcclusionEnabled())
			GetStage<CRainStage>()->ExecuteRainOcclusion();
	}

	const bool debugEnabled = GetStage<CSceneCustomStage>()->IsStageActive(m_renderingFlags) &&
		!GetStage<CSceneCustomStage>()->IsDebugOverlayEnabled() &&
		GetStage<CSceneCustomStage>()->ExecuteDebugger();

	if (!debugEnabled)
	{
		// GBuffer
		GetStage<CSceneGBufferStage>()->Execute();

		// Issue split barriers for GBuffer
		CTexture* pTextures[] = {
			m_pipelineResources.m_pTexSceneNormalsMap,
			m_pipelineResources.m_pTexSceneDiffuse,
			m_pipelineResources.m_pTexSceneSpecular,
			pZTexture
		};

		CDeviceGraphicsCommandInterface* pCmdList = GetDeviceObjectFactory().GetCoreCommandList().GetGraphicsInterface();
		pCmdList->BeginResourceTransitions(CRY_ARRAY_COUNT(pTextures), pTextures, eResTransition_TextureRead);
		// Shadow maps
		if (GetStage<CShadowMapStage>()->IsStageActive(m_renderingFlags))
			GetStage<CShadowMapStage>()->Execute();

		// Wait for Shadow Map draw jobs to finish (also required for HeightMap AO and SVOGI)
		renderItemDrawer.WaitForDrawSubmission();

		if (GetStage<CDeferredDecalsStage>()->IsStageActive(m_renderingFlags))
			GetStage<CDeferredDecalsStage>()->Execute();

		// Code Modification - GBuffer Debug View: The visualization moved below the GBuffer modifiers, which copy the
		// albedo into the same SceneDiffuseTmp target and overwrote every r_DebugGBuffer mode with plain albedo.
		// End of Code Modification - GBuffer Debug View

		// GBuffer modifiers
		if (GetStage<CRainStage>()->IsDeferredRainEnabled())
			GetStage<CRainStage>()->ExecuteDeferredRainGBuffer();

		if (GetStage<CSnowStage>()->IsDeferredSnowEnabled())
			GetStage<CSnowStage>()->ExecuteDeferredSnowGBuffer();

		// Code Modification - Ocean Wetness: After the decals and before anything reads the GBuffer for lighting or
		// reflections, so all of them see the wet albedo and smoothness.
		if (GetStage<COceanWetnessStage>()->IsStageActive(m_renderingFlags))
			GetStage<COceanWetnessStage>()->Execute();
		// End of Code Modification - Ocean Wetness

		// Code Modification - GBuffer Debug View: Run after rain, snow and ocean wetness so the view shows the final
		// GBuffer and no modifier copy overwrites its output.
		if (GetStage<CSceneGBufferStage>()->IsGBufferVisualizationEnabled())
			GetStage<CSceneGBufferStage>()->ExecuteGBufferVisualization();
		// End of Code Modification - GBuffer Debug View

		// Generate cloud volume textures for shadow mapping.
		if (GetStage<CVolumetricCloudsStage>()->IsStageActive(m_renderingFlags))
			GetStage<CVolumetricCloudsStage>()->ExecuteShadowGen();

		// SVOGI
		{
#if defined(FEATURE_SVO_GI)
			if (CSvoRenderer::GetInstance())
			{
				PROFILE_LABEL_SCOPE("SVOGI");

				CSvoRenderer::GetInstance()->UpdateCompute(pRenderView);
				// Code Modification - SVOGI Dynamic Sky Environment: After SVOGI has found the level probe (the fallback
				// below the horizon) and before the specular trace reads the cube.
				// Code Modification - Probe GI Live Sky: Prepare the cube before the diffuse pass when requested.
				GetStage<CVolumetricCloudsStage>()->ExecuteSvoSkyEnvironment(GetStage<CSkyStage>(),
					CSvoRenderer::GetInstance()->GetGlobalSpecularCubemap(), CSvoRenderer::GetInstance()->WantsProbeGILiveSky());
				GetStage<CVolumetricCloudsStage>()->ExecuteSvoLiveSkyProbe(); // Code Modification - Live Sky Global Probe
				// End of Code Modification - Probe GI Live Sky
				// End of Code Modification - SVOGI Dynamic Sky Environment
				CSvoRenderer::GetInstance()->UpdateRender(pRenderView);
			}
#endif
		}

		// Screen Space Reflections
		if (GetStage<CScreenSpaceReflectionsStage>()->IsStageActive(m_renderingFlags))
			GetStage<CScreenSpaceReflectionsStage>()->Execute();

		// Height Map AO
		if (GetStage<CHeightMapAOStage>()->IsStageActive(m_renderingFlags))
			GetStage<CHeightMapAOStage>()->Execute();

		// Screen Space Obscurance
		if (GetStage<CScreenSpaceObscuranceStage>()->IsStageActive(m_renderingFlags))
			GetStage<CScreenSpaceObscuranceStage>()->Execute();

		if (GetStage<CTiledShadingStage>()->IsStageActive(m_renderingFlags))
			GetStage<CTiledLightVolumesStage>()->Execute();

		// Water volume caustics (before m_pTiledShadingStage->Execute())
		GetStage<CWaterStage>()->ExecuteWaterVolumeCaustics();

		SetPipelineFlags(GetPipelineFlags() | EPipelineFlags::NO_SHADER_FOG);

#if DURANGO_USE_ESRAM
		m_pipelineResources.m_pTexLinearDepthScaled[0]->ForfeitESRAMResidency(CDeviceResource::eResCoherence_Transfer);
		m_pipelineResources.m_pTexHDRTarget->AcquireESRAMResidency(CDeviceResource::eResCoherence_Uninitialize);
		UpdatePerPassResourceSet();
		UpdateRenderPasses();
#endif

		// Deferred shading
		{
			PROFILE_LABEL_SCOPE("DEFERRED_LIGHTING");

			GetStage<CClipVolumesStage>()->GenerateClipVolumeInfo();
			GetStage<CClipVolumesStage>()->Prepare();
			GetStage<CClipVolumesStage>()->Execute();

			if (GetStage<CTiledShadingStage>()->IsStageActive(m_renderingFlags))
			{
				GetStage<CShadowMaskStage>()->Prepare();
				GetStage<CShadowMaskStage>()->Execute();
				// Code Modification - Strand Hair Shadows: The hair opacity maps add the hair shadow to the sun shadow mask before
				// tiled shading reads it, so the hair shadows the scene.
				if (GetStage<CHairStrandsStage>()->IsStageActive(m_renderingFlags))
					GetStage<CHairStrandsStage>()->ExecuteShadows();
				// End of Code Modification - Strand Hair Shadows

				GetStage<CTiledShadingStage>()->Execute();

				if (GetStage<CScreenSpaceSSSStage>()->IsStageActive(m_renderingFlags))
					GetStage<CScreenSpaceSSSStage>()->Execute(m_pipelineResources.m_pTexSceneTargetR11G11B10F[0]);
			}
		}

		{
			PROFILE_LABEL_SCOPE("FORWARD Z");

			GetStage<CSceneForwardStage>()->ExecuteOpaque();

			// Opaque forward passes
			if (GetStage<CSkyStage>()->IsStageActive(m_renderingFlags))
				GetStage<CSkyStage>()->Execute(m_pipelineResources.m_pTexHDRTarget, pZTexture);
		}

		// Deferred ocean caustics
		if (GetStage<CWaterStage>()->IsDeferredOceanCausticsEnabled())
			GetStage<CWaterStage>()->ExecuteDeferredOceanCaustics();

		{
			// Fog
			if (GetStage<CVolumetricFogStage>()->IsStageActive(m_renderingFlags))
				GetStage<CVolumetricFogStage>()->Execute();

			if (GetStage<CFogStage>()->IsStageActive(m_renderingFlags))
				GetStage<CFogStage>()->Execute();

			SetPipelineFlags(GetPipelineFlags() & ~EPipelineFlags::NO_SHADER_FOG);

			// Clouds
			if (GetStage<CVolumetricCloudsStage>()->IsStageActive(m_renderingFlags))
				GetStage<CVolumetricCloudsStage>()->Execute();

			// Code Modification - Strand Hair Stage: Strand hair after fog and clouds: the clouds are composited with depth
			// downscaled before this point, so hair drawn earlier was cut in blocks along its outline against the sky. Close
			// to the camera, where strands are visible, the fog it misses is negligible. Transparents are drawn over it.
			if (GetStage<CHairStrandsStage>()->IsStageActive(m_renderingFlags))
				GetStage<CHairStrandsStage>()->Execute();
			// End of Code Modification - Strand Hair Stage

			// Water fog volumes
			GetStage<CWaterStage>()->ExecuteWaterFogVolumeBeforeTransparent();
		}

		{
			PROFILE_LABEL_SCOPE("FORWARD T");

			// Transparent (below water)
			GetStage<CSceneForwardStage>()->ExecuteTransparentBelowWater();
			// Ocean and water volumes
			GetStage<CWaterStage>()->Execute();
			// Transparent (above water)
			GetStage<CSceneForwardStage>()->ExecuteTransparentAboveWater();

			if (GetStage<CSceneForwardStage>()->IsTransparentDepthFixupEnabled())
				GetStage<CSceneForwardStage>()->ExecuteTransparentDepthFixup();

			// Half-res particles
			if (GetStage<CSceneForwardStage>()->IsTransparentLoResEnabled())
				GetStage<CSceneForwardStage>()->ExecuteTransparentLoRes(1 + crymath::clamp<int>(CRendererCVars::CV_r_ParticlesHalfResAmount, 0, 1));
		}
	}

	// Insert fence which is used on consoles to prevent overwriting video memory
	pRenderer->InsertParticleVideoDataFence(pRenderer->GetRenderFrameID());

	if (pRenderView->GetCurrentEye() == CCamera::eEye_Right ||
	    !pRenderer->GetS3DRend().IsStereoEnabled() ||
	    !pRenderer->GetS3DRend().RequiresSequentialSubmission())
	{
		GetStage<CComputeParticlesStage>()->PostDraw();
	}

	if (debugEnabled)
		return;

	if (GetStage<CSnowStage>()->IsDeferredSnowDisplacementEnabled())
		GetStage<CSnowStage>()->ExecuteDeferredSnowDisplacement();

	if (!(m_renderingFlags & SHDF_CUBEMAPGEN))
	{
		// HDR and LDR post-processing
		{
			// CRendererResources::s_ptexHDRTarget -> CRendererResources::s_ptexDisplayTarget (Tonemapping)
			ExecuteHDRPostProcessing();

			// CRendererResources::s_ptexDisplayTarget
			GetStage<CSceneForwardStage>()->ExecuteAfterPostProcessHDR();

#if DURANGO_USE_ESRAM
			m_pipelineResources.m_pTexHDRTarget->ForfeitESRAMResidency(CDeviceResource::eResCoherence_Abandon);
			m_pipelineResources.m_pTexLinearDepth->ForfeitESRAMResidency(CDeviceResource::eResCoherence_Abandon);
			UpdatePerPassResourceSet();
			UpdateRenderPasses();
#endif

			// CRendererResources::s_ptexDisplayTarget -> CRenderOutput->m_pColorTarget (PostAA)
			// Post effects disabled, copy diffuse to color target
			if (GetStage<CPostEffectStage>()->IsStageActive(m_renderingFlags))
				GetStage<CPostEffectStage>()->Execute();
			else
			{
				// Code Modification - Anime Outline PostAA Fallback: Without the post-effect stage the display
				// target is copied straight to the output, so composite the outline into it first.
				if (CRenderer::CV_r_AnimeOutline)
					GetStage<CSceneCustomStage>()->ExecuteAnimeOutline(m_pipelineResources.m_pTexDisplayTargetDst);
				// End of Code Modification - Anime Outline PostAA Fallback
				m_PostToFramePass->Execute(m_pipelineResources.m_pTexDisplayTargetDst, pRenderView->GetRenderOutput()->GetColorTarget());
			}

			// CRenderOutput->m_pColorTarget
			GetStage<CSceneForwardStage>()->ExecuteAfterPostProcessLDR();

			// Code Modification - GTDO: Show the occlusion debug output after scene composition.
			if (GetStage<CScreenSpaceObscuranceStage>()->IsDebugViewActive())
				GetStage<CScreenSpaceObscuranceStage>()->ExecuteDebugView(pRenderView->GetRenderOutput()->GetColorTarget());
			// End of Code Modification - GTDO
		}

		if (GetStage<CSceneCustomStage>()->IsSelectionHighlightEnabled())
		{
			GetStage<CSceneCustomStage>()->ExecuteHelpers();
			GetStage<CSceneCustomStage>()->ExecuteSelectionHighlight();
		}

		// Display tone mapping debugging information on the screen
		if (GetStage<CToneMappingStage>()->IsDebugInfoEnabled())
			GetStage<CToneMappingStage>()->DisplayDebugInfo();
	}
	else
	{
		// Raw HDR copy
		m_HDRToFramePass->Execute(m_pipelineResources.m_pTexHDRTarget, pRenderView->GetRenderOutput()->GetColorTarget());

#if DURANGO_USE_ESRAM
		m_pipelineResources.m_pTexHDRTarget->ForfeitESRAMResidency(CDeviceResource::eResCoherence_Abandon);
		m_pipelineResources.m_pTexLinearDepth->ForfeitESRAMResidency(CDeviceResource::eResCoherence_Abandon);
		UpdatePerPassResourceSet();
		UpdateRenderPasses();
#endif
	}

	if (GetStage<COmniCameraStage>()->IsStageActive(m_renderingFlags))
		GetStage<COmniCameraStage>()->Execute();

	if (GetStage<CVolumetricFogStage>()->IsStageActive(m_renderingFlags))
		GetStage<CVolumetricFogStage>()->ResetFrame();

	PROFILE_LABEL_POP("GRAPHICS_PIPELINE");

	m_renderPassScheduler.SetEnabled(false);
	m_renderPassScheduler.Execute(this);

#if DURANGO_USE_ESRAM
	m_pipelineResources.m_pTexSceneNormalsMap->ForfeitESRAMResidency(CDeviceResource::eResCoherence_Abandon);
	pZTexture->ForfeitESRAMResidency(CDeviceResource::eResCoherence_Abandon);
#endif
	if (CRendererCVars::CV_r_PipelineResourceDiscardAfterFrame > 1)
	{
		m_pipelineResources.Discard();
	}
}
