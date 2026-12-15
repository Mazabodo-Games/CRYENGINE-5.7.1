// Copyright 2019-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "MinimumGraphicsPipeline.h"
#include "D3D_SVO.h"

#include "ShadowMap.h"
#include "SceneGBuffer.h"
#include "SceneDepth.h"
#include "SceneForward.h"
#include "SceneCustom.h"
#include "ComputeSkinning.h"
#include "GpuParticles.h"
#include "ClipVolumes.h"
#include "Sky.h"
#include "TiledShading.h"
#include "TiledLightVolumes.h"
#include "HeightMapAO.h"
#include "ScreenSpaceObscurance.h"
#include "VolumetricFog.h"
#include "VolumetricClouds.h"
#include "Fog.h"

#include "Common/TypedConstantBuffer.h"
#include "Common/Textures/TextureHelpers.h"
#include "Common/Include_HLSL_CPP_Shared.h"
#include "../Common/RenderView.h"

#include "Common/RenderDisplayContext.h"

#include "../D3DPostProcess.h"
#include "Common/ReverseDepth.h"
#include "D3D_SVO.h"
#include "PlanarReflections/OceanPlanarReflections/OceanPlanarReflectionFog.h"
#include "PlanarReflections/OceanPlanarReflections/OceanPlanarReflectionSettings.h"
#include "PlanarReflections/OceanPlanarReflections/OceanPlanarReflectionBlur.h"
#include "PlanarReflections/WaterVolumePlanarReflections/WaterVolumePlanarReflectionBlur.h"

CMinimumGraphicsPipeline::CMinimumGraphicsPipeline(const IRenderer::SGraphicsPipelineDescription& desc, const std::string& uniqueIdentifier, const SGraphicsPipelineKey key)
	: CGraphicsPipeline(desc, uniqueIdentifier, key)
{
}

void CMinimumGraphicsPipeline::Init()
{
	MEMSTAT_CONTEXT(EMemStatContextType::Other, "CMinimumGraphicsPipeline::Init");

	// Register all other stages that don't need the global PSO cache
	RegisterStage<CSceneCustomStage>();
	RegisterStage<CComputeSkinningStage>();
	RegisterStage<CComputeParticlesStage>();
	// Code Modification - Complete Planar Reflection Effects: The dedicated minimum pipeline needs the same depth, AO, fog, and cloud producers consumed by reflected forward shading.
	RegisterStage<CSceneDepthStage>();
	RegisterStage<CHeightMapAOStage>();
	RegisterStage<CScreenSpaceObscuranceStage>();
	RegisterStage<CVolumetricCloudsStage>();
	RegisterStage<CVolumetricFogStage>();
	// Code Modification - Pipeline-Local Volumetric Fog Output: Recursive planar rendering must not replace the standard pipeline's world-space fog volume.
	GetStage<CVolumetricFogStage>()->SetUsePipelineLocalOutput(true);
	// End of Code Modification - Pipeline-Local Volumetric Fog Output
	// End of Code Modification - Complete Planar Reflection Effects

	// Register all common stages
	CGraphicsPipeline::Init();

	// Out-of-pipeline passes for display
	m_HDRToFramePass.reset(new CStretchRectPass(this));
	m_PostToFramePass.reset(new CStretchRectPass(this));
	m_FrameToFramePass.reset(new CStretchRectPass(this));
	m_OceanPlanarDebugCopyPass.reset(new CStretchRectPass(this));

	m_LZSubResPass[0].reset(new CDepthDownsamplePass(this));
	m_LZSubResPass[1].reset(new CDepthDownsamplePass(this));
	m_LZSubResPass[2].reset(new CDepthDownsamplePass(this));
	m_HQSubResPass[0].reset(new CStableDownsamplePass(this));
	m_HQSubResPass[1].reset(new CStableDownsamplePass(this));
	m_LQSubResPass[0].reset(new CStretchRectPass(this));
	m_LQSubResPass[1].reset(new CStretchRectPass(this));

	m_ResolvePass.reset(new CStretchRectPass(this));
	m_DownscalePass.reset(new CDownsamplePass(this));
	m_UpscalePass.reset(new CSharpeningUpsamplePass(this));
	// Code Modification - Planar Reflection Safe Blur: The recursive reflection capture runs on
	// this pipeline, and the planar reflection blur is executed through it as soon as a material
	// asks for a non-zero blur. Without this utility pass the call dereferences an empty pointer
	// on the render thread the moment the slider leaves zero.
	m_AnisoVBlurPass.reset(new CAnisotropicVerticalBlurPass(this));
	// End of Code Modification - Planar Reflection Safe Blur

	m_bInitialized = true;
}

//////////////////////////////////////////////////////////////////////////
void CMinimumGraphicsPipeline::Resize(int renderWidth, int renderHeight)
{
	CGraphicsPipeline::Resize(renderWidth, renderHeight);
}

//////////////////////////////////////////////////////////////////////////
void CMinimumGraphicsPipeline::ShutDown()
{
	m_bInitialized = false;

	CGraphicsPipeline::ShutDown();
	CGraphicsPipeline::SetCurrentRenderView(nullptr);

	m_HDRToFramePass.reset();
	m_PostToFramePass.reset();
	m_FrameToFramePass.reset();
	m_OceanPlanarDebugCopyPass.reset();

	m_LZSubResPass[0].reset();
	m_LZSubResPass[1].reset();
	m_LZSubResPass[2].reset();
	m_HQSubResPass[0].reset();
	m_HQSubResPass[1].reset();
	m_LQSubResPass[0].reset();
	m_LQSubResPass[1].reset();

	m_ResolvePass.reset();
	m_DownscalePass.reset();
	m_UpscalePass.reset();
}

//////////////////////////////////////////////////////////////////////////
void CMinimumGraphicsPipeline::Update(EShaderRenderingFlags renderingFlags)
{
	FUNCTION_PROFILER_RENDERER();

	m_numInvalidDrawcalls = 0;
	GenerateMainViewConstantBuffer();

	m_renderingFlags = renderingFlags;
	CGraphicsPipeline::Update(renderingFlags);

	if (!m_changedCVars.GetCVars().empty())
	{
		CGraphicsPipeline::OnCVarsChanged(m_changedCVars);

		m_changedCVars.Reset();
	}
}

//////////////////////////////////////////////////////////////////////////
void CMinimumGraphicsPipeline::Execute()
{
	FUNCTION_PROFILER_RENDERER();

	CD3D9Renderer* pRenderer = gcpRendD3D;
	CRenderView* pRenderView = GetCurrentRenderView();
	const CRenderOutput* pOutput = pRenderView->GetRenderOutput();

	// Render into these targets
	CTexture* pColorTex = pRenderView->GetColorTarget();
	CTexture* pDepthTex = pRenderView->GetDepthTarget();

	const bool bRecursive = pRenderView->IsRecursive();
	// Code Modification - Complete Planar Reflection Effects: Resolve feature policy from the active recursive family so each 5.5 CVar controls the corresponding 5.7 producer.
	const bool bPlanarReflection = (m_renderingFlags & SHDF_PLANAR_REFLECTION) != 0;
	// Code Modification - Shader Cache Builder: A Perspective cook view gets its reflection family from its dedicated pipeline flags.
	const bool bCookPlanarReflection = bPlanarReflection && !bRecursive && CRendererCVars::CV_r_ShaderCacheBuilderCapture;
	const bool bCookWaterVolume = bCookPlanarReflection && (m_renderingFlags & SHDF_WATER_VOLUME_PLANAR_REFLECTION);
	const bool bOceanPlanarReflection = pRenderView->IsViewFlag(SRenderViewInfo::eFlags_OceanPlanarReflection)
	                                    || (bCookPlanarReflection && !bCookWaterVolume);
	const bool bWaterVolumePlanarReflection = pRenderView->IsViewFlag(SRenderViewInfo::eFlags_WaterVolumePlanarReflection)
	                                          || bCookWaterVolume;
	// End of Code Modification - Shader Cache Builder
	const bool bPlanarSSDO = bPlanarReflection && CRendererCVars::CV_r_ssdo > 0 &&
		((bOceanPlanarReflection && CRendererCVars::CV_r_oceanplanarreflection_ssdo > 0 && !CRendererCVars::IsOceanPlanarSkyOnly()) || // // Code Modification - Water Reflections: Planar geometry 0 is sky, fog and clouds only.
		 (bWaterVolumePlanarReflection && CRendererCVars::CV_r_watervolumeplanarreflection_ssdo > 0 && !CRendererCVars::IsWaterVolumePlanarSkyOnly()));
	const bool bPlanarHeightMapAO = bPlanarSSDO && CRendererCVars::CV_r_HeightMapAO > 0 &&
		((bOceanPlanarReflection && CRendererCVars::CV_r_oceanplanarreflection_heightmapao > 0) ||
		 (bWaterVolumePlanarReflection && CRendererCVars::CV_r_watervolumeplanarreflection_heightmapao > 0));
	const bool bPlanarVolumetricFog = bPlanarReflection &&
		gRenDev->m_bVolumetricFogEnabled && pRenderView->IsGlobalFogEnabled() &&
		((bOceanPlanarReflection && CRendererCVars::CV_r_oceanplanarreflection_volumetric_fog > 0) ||
		 (bWaterVolumePlanarReflection && CRendererCVars::CV_r_watervolumeplanarreflection_volumetric_fog > 0));
	const bool bPlanarVolumetricClouds = bPlanarReflection &&
		((bOceanPlanarReflection && CRendererCVars::CV_r_oceanplanarreflection_volumetric_clouds > 0) ||
		 (bWaterVolumePlanarReflection && CRendererCVars::CV_r_watervolumeplanarreflection_volumetric_clouds > 0));
	// Code Modification - Ocean Planar Reflection Exclusive Fog: Clip mode 1 cannot reconstruct its oblique depth in the regular fullscreen fog pass, so reflected receivers sample the voxel volume in forward shading instead.
	// Code Modification - Water Volume Planar Volumetrics: Use the same depth policy in either dedicated minimum pipeline.
	const int clipMode = bWaterVolumePlanarReflection ? CRendererCVars::CV_r_watervolumeplanarreflection_clip_plane
		: (bOceanPlanarReflection ? CRendererCVars::CV_r_oceanplanarreflection_clip_plane : 0);
	const bool bPlanarForwardVolumetricFog = bPlanarVolumetricFog && clipMode == 1;
	// End of Code Modification - Water Volume Planar Volumetrics
	// End of Code Modification - Ocean Planar Reflection Exclusive Fog
	// End of Code Modification - Complete Planar Reflection Effects
	CTexture* pOceanFogDepthOverride = nullptr;

	// Code Modification - Planar Reflection Shadows: The shadow map stage is only active when the 3D engine built sun
	// cascades for this capture, which needs the ocean or water-volume shadow switch.
	// The switches are checked again here so turning one off at runtime stops the extra work on this frame.
	const bool bPlanarSunShadowSwitches =
		((bOceanPlanarReflection && CRendererCVars::CV_r_oceanplanarreflection_shadows > 0 && !CRendererCVars::IsOceanPlanarSkyOnly()) ||
		 (bWaterVolumePlanarReflection && CRendererCVars::CV_r_watervolumeplanarreflection_shadows > 0 && !CRendererCVars::IsWaterVolumePlanarSkyOnly()));
	const bool bPlanarSunShadows = bPlanarReflection && bRecursive && bPlanarSunShadowSwitches &&
		GetStage<CShadowMapStage>()->IsStageActive(m_renderingFlags);
	// End of Code Modification - Planar Reflection Shadows

	// Code Modification - Water Volume Planar Pass Order: The depth, light-mask and fog
	// producers execute inline and must see completed GBuffer draws from this capture.
	// Code Modification - Planar Reflection Shadows: The opaque passes must be recorded while the forward resource set
	// and per-pass constants still describe this capture's cascades; a deferred recording would see the placeholder
	// bound again by the transparent update and silently drop the reflected shadows.
	m_renderPassScheduler.SetEnabled(!bWaterVolumePlanarReflection && !bPlanarSunShadows);
	// End of Code Modification - Planar Reflection Shadows
	// End of Code Modification - Water Volume Planar Pass Order

	PROFILE_LABEL_PUSH("GRAPHICS_PIPELINE_MINIMUM_FORWARD_SHADING");

	if (pRenderView->GetCurrentEye() != CCamera::eEye_Right)
	{
		GetStage<CComputeParticlesStage>()->PreDraw();
		GetStage<CComputeSkinningStage>()->Execute();
	}

	// recursive pass doesn't use deferred fog, instead uses forward shader fog.
	SetPipelineFlags(GetPipelineFlags() & ~EPipelineFlags::NO_SHADER_FOG);

	if (!(m_renderingFlags & SHDF_CUBEMAPGEN))
	{
		if (!bRecursive && pOutput)
		{
			gRenDev->GetIRenderAuxGeom()->Submit();
		}
	}

	// Code Modification - Planar Reflection Shadows: Render the reflected camera's sun cascades before the volumetric
	// fog and the forward pass read them. Their depth targets are named apart from the main view's (ShadowMap.cpp), and
	// the forward pass samples them per pixel at the reflected world position, so no screen-space mask is composed.
	// The forward passes read the cascades from one array (a single resource slot), so they are copied into its slices
	// once all cascade draws were submitted. If the copy is not possible the capture renders without sun shadows.
	bool bPlanarSunShadowCascades = false;
	if (bPlanarSunShadows)
	{
		PROFILE_LABEL_SCOPE("PLANAR_SHADOWMAPS");
		GetStage<CShadowMapStage>()->Execute();
		pRenderView->GetDrawer().WaitForDrawSubmission();
		bPlanarSunShadowCascades = GetStage<CSceneForwardStage>()->CopyPlanarSunShadowCascades(pRenderView);
	}
	// End of Code Modification - Planar Reflection Shadows

	// Code Modification - Complete Planar Reflection Effects: Reflected screen-space and volumetric passes require the reflected camera's material GBuffer and depth pyramid, not the primary camera's resources.
	if (bPlanarReflection)
	{
#if defined(FEATURE_SVO_GI)
		// Code Modification - Water Volume Planar SVOGI: The SVO shaders reconstruct depth
		// using a regular projection. Restore the oblique camera before the final color pass.
		if (bWaterVolumePlanarReflection && CRenderer::CV_r_watervolumeplanarreflection_svogi > 0 && !CRenderer::IsWaterVolumePlanarSkyOnly() && CSvoRenderer::IsActive()) // // Code Modification - Water Reflections: Planar geometry 0 is sky, fog and clouds only.
		{
			const CCamera clipped = pRenderView->GetCamera(CCamera::eEye_Left);
			const CCamera clippedPrevious = pRenderView->GetPreviousCamera(CCamera::eEye_Left);
			CCamera regular = clipped;
			CCamera regularPrevious = clippedPrevious;
			regular.SetObliqueClipPlaneEnabled(false);
			regularPrevious.SetObliqueClipPlaneEnabled(false);
			pRenderView->SetCameras(&regular, 1);
			pRenderView->SetPreviousFrameCameras(&regularPrevious, 1);
			pRenderView->CalculateViewInfo();
			GenerateMainViewConstantBuffer();
			if (GetStage<CSceneGBufferStage>()->ExecutePlanarReflectionGBuffer())
			{
				GetStage<CSceneDepthStage>()->Execute();
				CSvoRenderer::GetInstance()->UpdateWaterVolumePlanar(pRenderView);
			}
			pRenderView->SetCameras(&clipped, 1);
			pRenderView->SetPreviousFrameCameras(&clippedPrevious, 1);
			pRenderView->CalculateViewInfo();
			GenerateMainViewConstantBuffer();
		}
		// End of Code Modification - Water Volume Planar SVOGI
#endif
		// Code Modification - Planar Reflection Screen Space Occlusion Clipping: Screen-space
		// occlusion reconstructs world position from the depth it samples, so it must run under
		// the same projection that produced that depth. The oblique projection only skews the
		// near plane, which leaves a remainder of any geometry crossing the water surface in
		// depth and normals; the occlusion kernel and its bilateral filter then treat that
		// remainder as a real occluder, and ambient occlusion stays visible where the geometry
		// was already removed, darkening the neighbours that are still visible.
		//
		// Disable the oblique projection for the mini-GBuffer and the occlusion passes, exactly
		// as the SVOGI block above already does. The water plane is still enforced, per fragment
		// in world space during the GBuffer fill, so only surviving fragments ever reach the
		// occlusion source. The oblique camera is restored immediately afterwards for the final
		// forward colour pass, which still needs it.
		// The mini-GBuffer and the screen-space passes that read it must run under the same
		// projection that produced their depth. The oblique projection breaks that
		// reconstruction, so it is disabled here while the world-space water plane keeps doing
		// the actual rejection per fragment, and restored right afterwards for the forward pass.
		const CCamera occlusionClipped = pRenderView->GetCamera(CCamera::eEye_Left);
		const CCamera occlusionClippedPrevious = pRenderView->GetPreviousCamera(CCamera::eEye_Left);
		// Skip rebuilding the view constants when both projections are already regular.
		const bool bPlanarOcclusionNeedsRegularProjection =
			occlusionClipped.IsObliqueClipPlaneEnabled() || occlusionClippedPrevious.IsObliqueClipPlaneEnabled();
		if (bPlanarOcclusionNeedsRegularProjection)
		{
			CCamera regular = occlusionClipped;
			CCamera regularPrevious = occlusionClippedPrevious;
			regular.SetObliqueClipPlaneEnabled(false);
			regularPrevious.SetObliqueClipPlaneEnabled(false);
			pRenderView->SetCameras(&regular, 1);
			pRenderView->SetPreviousFrameCameras(&regularPrevious, 1);
			pRenderView->CalculateViewInfo();
			GenerateMainViewConstantBuffer();
		}

		if (GetStage<CSceneGBufferStage>()->ExecutePlanarReflectionGBuffer())
		{
			GetStage<CSceneDepthStage>()->Execute();


			// Code Modification - Water Volume Planar Lighting: This pipeline has no tiled
			// lighting dispatch to fill the forward masks in single-pass mode.
			if (bWaterVolumePlanarReflection && CRenderer::CV_r_DeferredShadingTiled > CTiledShadingStage::eDeferredMode_Off)
			{
				GetStage<CTiledLightVolumesStage>()->Execute(true);
			}
			// End of Code Modification - Water Volume Planar Lighting

			if (bPlanarHeightMapAO && GetStage<CHeightMapAOStage>()->IsStageActive(m_renderingFlags))
				GetStage<CHeightMapAOStage>()->Execute();

			if (bPlanarSSDO && GetStage<CScreenSpaceObscuranceStage>()->IsStageActive(m_renderingFlags))
				GetStage<CScreenSpaceObscuranceStage>()->Execute();
		}

		if (bPlanarOcclusionNeedsRegularProjection)
		{
			pRenderView->SetCameras(&occlusionClipped, 1);
			pRenderView->SetPreviousFrameCameras(&occlusionClippedPrevious, 1);
			pRenderView->CalculateViewInfo();
			GenerateMainViewConstantBuffer();
		}
		// End of Code Modification - Planar Reflection Screen Space Occlusion Clipping
	}
	else
	{
		GetStage<CSceneGBufferStage>()->ExecuteMinimumZpass();
	}
	// End of Code Modification - Complete Planar Reflection Effects

	// Code Modification - Ocean Planar Reflection Depth Bridge: Clip mode 2 renders one additional regular-projection Z pass for volumetric injection while final color keeps the oblique water-plane clip.
	if ((bOceanPlanarReflection || bWaterVolumePlanarReflection) && bPlanarVolumetricFog && clipMode == 2)
	{
		const int width = max(1, pDepthTex ? pDepthTex->GetWidth() : CRendererResources::s_renderWidth);
		const int height = max(1, pDepthTex ? pDepthTex->GetHeight() : CRendererResources::s_renderHeight);
		if (!m_pOceanPlanarUnclippedDepth || m_pOceanPlanarUnclippedDepth->GetWidth() != width || m_pOceanPlanarUnclippedDepth->GetHeight() != height)
		{
			m_pOceanPlanarUnclippedDepth = nullptr;
			m_pOceanPlanarUnclippedDepth = CRendererResources::CreateDepthTarget(width, height, ColorF(Clr_FarPlane_Rev.r, 1, 0, 0), eTF_Unknown);
		}

		if (CTexture::IsTextureExist(m_pOceanPlanarUnclippedDepth))
		{
			const CCamera clippedCamera = pRenderView->GetCamera(CCamera::eEye_Left);
			const CCamera clippedPreviousCamera = pRenderView->GetPreviousCamera(CCamera::eEye_Left);
			CCamera unclippedCamera = clippedCamera;
			CCamera unclippedPreviousCamera = clippedPreviousCamera;
			unclippedCamera.SetObliqueClipPlaneEnabled(false);
			unclippedPreviousCamera.SetObliqueClipPlaneEnabled(false);

			pRenderView->SetCameras(&unclippedCamera, 1);
			pRenderView->SetPreviousFrameCameras(&unclippedPreviousCamera, 1);
			pRenderView->CalculateViewInfo();
			GenerateMainViewConstantBuffer();
			GetStage<CSceneGBufferStage>()->ExecuteMinimumZpass(m_pOceanPlanarUnclippedDepth);

			pRenderView->SetCameras(&clippedCamera, 1);
			pRenderView->SetPreviousFrameCameras(&clippedPreviousCamera, 1);
			pRenderView->CalculateViewInfo();
			GenerateMainViewConstantBuffer();
			pOceanFogDepthOverride = m_pOceanPlanarUnclippedDepth;
		}
	}
	// End of Code Modification - Ocean Planar Reflection Depth Bridge

	// Code Modification - Complete Planar Reflection Volumetrics: Build fog volumes before forward shading so reflected opaque and transparent materials bind the current recursive camera resources.
	if (bPlanarVolumetricFog && GetStage<CVolumetricFogStage>()->IsStageActive(m_renderingFlags))
	{
		// The froxel volume is built under whatever projection the reflected camera
		// currently carries. In clip mode 1 that is the oblique projection, and the forward
		// receivers that sample the volume are generated from the same view constants, so
		// both sides stay in step. Forcing a regular projection here desynchronizes them.

		// Code Modification - Ocean Planar Reflection Volumetric Fog: The minimum pipeline normally skips clip volumes, but local fog injection needs a current reflected-camera stencil volume before building its independent voxel resources.
		GetStage<CClipVolumesStage>()->Update();
		GetStage<CClipVolumesStage>()->GenerateClipVolumeInfo();
		GetStage<CClipVolumesStage>()->Prepare();
		GetStage<CClipVolumesStage>()->Execute();
		// End of Code Modification - Ocean Planar Reflection Volumetric Fog
		GetStage<CVolumetricFogStage>()->SetOceanPlanarDepthOverride(pOceanFogDepthOverride);
		GetStage<CVolumetricFogStage>()->Execute();
		GetStage<CVolumetricFogStage>()->SetOceanPlanarDepthOverride(nullptr);
	}
	// End of Code Modification - Complete Planar Reflection Volumetrics

	// Code Modification - Planar Reflection Lighting: The minimum recursive pipeline must build a light list for the reflected camera before forward materials sample tiled lighting.
	if (bPlanarReflection && !bWaterVolumePlanarReflection)
	{
		GetStage<CTiledLightVolumesStage>()->GenerateLightList();
	}
	// End of Code Modification - Planar Reflection Lighting

	// Code Modification - Ocean Planar Reflection Exclusive Fog: Fullscreen voxel fog owns
	// opaque, terrain, detail-layer, decal, and sky receivers in modes 0 and 2. Disable
	// legacy analytical shader fog before any of those receivers draw, then restore it
	// immediately before the fullscreen composition. Mode 1 instead selects the forward
	// volumetric PSO family, whose mutually exclusive shader branch never evaluates normal fog.
	if (bPlanarVolumetricFog && !bPlanarForwardVolumetricFog)
		SetPipelineFlags(GetPipelineFlags() | EPipelineFlags::NO_SHADER_FOG);

	// Code Modification - Planar Reflection Shadows: Only the opaque and overlay recursive passes sample the cascades
	// rendered above. Clearing the request right after them makes every later update of this stage (sky, transparent,
	// the next capture) bind the placeholder again and keep Params2.x at 0.
	GetStage<CSceneForwardStage>()->SetPlanarSunShadowCascades(bPlanarSunShadowCascades);
	// End of Code Modification - Planar Reflection Shadows
	GetStage<CSceneForwardStage>()->ExecuteMinimumOpaque(
		pColorTex,
		pDepthTex,
		bPlanarVolumetricFog,
		bPlanarForwardVolumetricFog);
	// Code Modification - Planar Reflection Shadows: See above.
	GetStage<CSceneForwardStage>()->SetPlanarSunShadowCascades(false);
	// End of Code Modification - Planar Reflection Shadows

	if (GetStage<CSkyStage>()->IsStageActive(m_renderingFlags))
		GetStage<CSkyStage>()->Execute(pColorTex, pDepthTex);
	if (bPlanarVolumetricFog && !bPlanarForwardVolumetricFog)
		SetPipelineFlags(GetPipelineFlags() & ~EPipelineFlags::NO_SHADER_FOG);

	// Code Modification - Complete Planar Reflection Volumetrics: Fullscreen fog covers reflected sky and opaque receivers, then clouds composite into the external ocean or water-volume color target.
	if (bPlanarVolumetricFog && !bPlanarForwardVolumetricFog && GetStage<CFogStage>()->IsStageActive(m_renderingFlags))
	{
		GetStage<CFogStage>()->SetOceanPlanarDepthOverride(pOceanFogDepthOverride);
		GetStage<CFogStage>()->Execute(pColorTex);
		GetStage<CFogStage>()->SetOceanPlanarDepthOverride(nullptr);
	}

	GetStage<CSceneForwardStage>()->ExecuteMinimumTransparent(
		pColorTex,
		pDepthTex,
		bPlanarVolumetricFog,
		bPlanarForwardVolumetricFog);
	// End of Code Modification - Ocean Planar Reflection Exclusive Fog

	if (bPlanarVolumetricClouds && GetStage<CVolumetricCloudsStage>()->IsStageActive(m_renderingFlags))
	{
		GetStage<CVolumetricCloudsStage>()->ExecuteShadowGen();
		GetStage<CVolumetricCloudsStage>()->Execute(pColorTex);
	}
	// End of Code Modification - Complete Planar Reflection Volumetrics


	// Insert fence which is used on consoles to prevent overwriting video memory
	pRenderer->InsertParticleVideoDataFence(pRenderer->GetRenderFrameID());

	if (pRenderView->GetCurrentEye() == CCamera::eEye_Right ||
	    !pRenderer->GetS3DRend().IsStereoEnabled() ||
	    !pRenderer->GetS3DRend().RequiresSequentialSubmission())
	{
		// Recursive pass doesn't need calling PostDraw().
		// Because general and recursive passes are executed in the same frame between BeginFrame() and EndFrame().
		if (!(pRenderView->IsRecursive()))
		{
			GetStage<CComputeParticlesStage>()->PostDraw();
		}
	}

	if (!(m_renderingFlags & SHDF_CUBEMAPGEN))
	{
		GetStage<CSceneCustomStage>()->ExecuteHelpers();
	}

	PROFILE_LABEL_POP("GRAPHICS_PIPELINE_MINIMUM_FORWARD_SHADING");

	m_renderPassScheduler.SetEnabled(false);
	m_renderPassScheduler.Execute(this);

	// Code Modification - Planar Reflection Safe Blur: Finish scene work, then filter mip zero before generating mips or publishing debug color.
	if (bOceanPlanarReflection)
		OceanPlanarReflections::ApplyReflectionBlur(*this, pColorTex, pDepthTex, pRenderView->m_oceanPlanarBlurDistance,
			pRenderView->m_planarReflectionBlurScale);
	else if (bWaterVolumePlanarReflection && CTexture::IsTextureExist(pColorTex))
	{
		WaterVolumePlanarReflections::ApplyReflectionBlur(*this, pRenderView, pColorTex, pDepthTex,
			&pRenderView->m_planarReflectionBlurPlane, pRenderView->m_planarReflectionBlurScale);
		// Code Modification - Water Reflection Smoothness Blur: Mips of the filtered capture, so the water surface can blur it by
		// smoothness. The capture has mips only while r_WaterVolumeReflections_SmoothnessBlur is on.
		if (pColorTex->GetNumMips() > 1)
		{
			if (!m_WaterVolumePlanarMipmapGenPass)
				m_WaterVolumePlanarMipmapGenPass.reset(new CMipmapGenPass(this));
			m_WaterVolumePlanarMipmapGenPass->Execute(pColorTex);
		}
		// End of Code Modification - Water Reflection Smoothness Blur
	}
	// End of Code Modification - Planar Reflection Safe Blur

	// Code Modification - Ocean Planar Reflection Debug Target: Publish the completed
	// capture from the owning minimum pipeline with a persistent copy pass. Reused ocean
	// captures keep this texture unchanged, avoiding per-frame transient GPU objects.
	// Code Modification - Ocean Planar Reflection Debug: The ocean material binds its environment target directly.
	if (bOceanPlanarReflection && OceanPlanarReflections::IsDebugEnabled() &&
		CTexture::IsTextureExist(pColorTex) && m_OceanPlanarDebugCopyPass)
	// End of Code Modification - Ocean Planar Reflection Debug
	{
		SPostEffectsUtils::GetOrCreateRenderTarget(
			"$OceanPlanarRefl",
			CRendererResources::s_ptexOceanPlanarRefl,
			pColorTex->GetWidth(),
			pColorTex->GetHeight(),
			Clr_Unknown,
			true,
			false,
			pColorTex->GetDstFormat(),
			-1,
			FT_DONT_RELEASE | FT_NOMIPS);

		if (CTexture::IsTextureExist(CRendererResources::s_ptexOceanPlanarRefl))
			m_OceanPlanarDebugCopyPass->Execute(pColorTex, CRendererResources::s_ptexOceanPlanarRefl);
	}
	// End of Code Modification - Ocean Planar Reflection Debug Target

	if (CRendererCVars::CV_r_PipelineResourceDiscardAfterFrame > 1)
	{
		m_pipelineResources.Discard();
	}
}
