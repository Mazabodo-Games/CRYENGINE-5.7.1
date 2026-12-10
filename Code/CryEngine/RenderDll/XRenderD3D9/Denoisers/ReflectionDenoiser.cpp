// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Denoisers of the RT reflections: reconstruction, temporal history, rough blur, glossy blur, the denoiser mode
// selection, Ray Reconstruction guides and the NRD pass. Member functions of CSvoRenderer declared in D3D_SVO.h,
// moved here unchanged from D3D_SVO.cpp.

// Code Modification - Ray Tracing File Layout: The reflection denoiser passes lived in D3D_SVO.cpp; they have their own translation unit now.
#include "StdAfx.h"

#if defined(FEATURE_SVO_GI)

	#include <Cry3DEngine/I3DEngine.h>
	#include <Cry3DEngine/ITimeOfDay.h>
	#include <CrySystem/ICmdLine.h>
	#include "../D3DPostProcess.h"
	#include "../D3D_SVO.h"
	#include "Common/RenderView.h"
	#include "../GraphicsPipeline/TiledLightVolumes.h"
	#include "../GraphicsPipeline/ShadowMap.h"
	#include "../GraphicsPipeline/VolumetricClouds.h"
	#include "../GraphicsPipeline/VolumetricFog.h"
	#include "../GraphicsPipeline/DLSS/StreamlineDLSS.h"
	#include "../GraphicsPipeline/PostAA.h"
	#include "../RayTracing/SvoRendererInternal.h"
// End of Code Modification - Ray Tracing File Layout

// Code Modification - SVOGI Triangle Reflections Passes (Code Modification - Ray Tracing File Layout: continued from D3D_SVO.cpp)
// Code Modification - BVH Reflection Denoiser: Filter the raw reflection before applying voxel fallback.
bool CSvoRenderer::BvhReflectionReconstructPass(CTexture* pMetadata, bool bHardware)
{
	PROFILE_LABEL_SCOPE("TI_BVH_RECONSTRUCTION");
	CSvoFullscreenPass& rp = m_pPasses->m_passBvhReconstruct;
	CTexture* pTrace = m_pPasses->pRT_BVH_TRACE;
	// Code Modification - BVH Glossy Reconstruction: Only single-ray texels have a reproducible direction.
	// Code Modification - RT Reflections Lightweight Path: The short kernel has its own technique and no directional variant.
	const bool bLightweight = e_svoTI_BVH_Lightweight && !UsesRayReconstructionReflections();
	const uint64 directionalFlag = !bLightweight && GetBvhReflectionDenoiser() == 2 && e_svoTI_BVH_Samples <= 1 // Code Modification - RT Reflections NRD Denoiser: effective mode
		? g_HWSR_MaskBit[HWSR_SAMPLE6] : 0;
	rp.SetTechnique(m_pShader, bLightweight ? "BvhReflectionReconstructLightPass" : "BvhReflectionReconstructPass", GetRunTimeFlags(false, true, true) | directionalFlag);
	// End of Code Modification - RT Reflections Lightweight Path
	// End of Code Modification - BVH Glossy Reconstruction
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);
	rp.SetRenderTarget(0, m_pPasses->pRT_BVH_RECON);
	rp.SetRequireWorldPos(true);
	rp.SetRequirePerViewConstantBuffer(true);
	SetupGBufferTextures(rp);
	rp.SetTexture(59, pTrace);
	// Keep the metadata binding within the shared DX11/DX12 SRV range.
	rp.SetTexture(57, pMetadata);
	SetupCommonSamplers(rp);

	rp.BeginConstantUpdate();
	SetupCommonConstants(nullptr, rp, m_pPasses->pRT_BVH_RECON); // Code Modification - Independent Indirect Lighting
	const float width = float(pTrace->GetWidth());
	const float height = float(pTrace->GetHeight());
	// Code Modification - RT Reflections Ray Reconstruction: y = 1 keeps every traced sample and only fills the holes.
	const Vec4 params1(0.0f, UsesRayReconstructionReflections() ? 1.0f : 0.0f, 0.0f, 1.0f / clamp_tpl(e_svoTI_BVH_ResScale, 0.25f, 1.0f));
	// End of Code Modification - RT Reflections Ray Reconstruction
	const Vec4 params2(width, height, 1.0f / width, 1.0f / height);
	rp.SetConstantArray(CCryNameR("SVO_BvhParams1"), &params1, 1);
	rp.SetConstantArray(CCryNameR("SVO_BvhParams2"), &params2, 1);
	// Code Modification - RT Reflections Receiver Key: w = 1 reads the tap depth and G-buffer from the key (t61, t62).
	{
		const bool bReceiverKey = BvhReceiverKeyUsable(pTrace);
		rp.SetTexture(61, bReceiverKey ? m_pPasses->pRT_BVH_RECEIVER_DEPTH.get() : CRendererResources::s_ptexBlack);
		rp.SetTexture(62, bReceiverKey ? m_pPasses->pRT_BVH_RECEIVER_GBUFFER.get() : CRendererResources::s_ptexBlack);
		const Vec4 receiverKey(0.0f, 0.0f, 0.0f, bReceiverKey ? 1.0f : 0.0f);
		rp.SetConstantArray(CCryNameR("SVO_BvhParams3"), &receiverKey, 1);
	}
	// End of Code Modification - RT Reflections Receiver Key
	const bool bMirrorCheckerboard = e_svoTI_BVH_MirrorCheckerboard && GetBvhReflectionDenoiser() > 0 // Code Modification - RT Reflections NRD Denoiser: effective mode
		&& !e_svoTI_BVH_Debug && MirrorCheckerboardAllowed(); // Code Modification - RT Reflection Checkerboard Any Scale
	// Code Modification - BVH Progressive Glossy Sampling: Reuse the exact ray phase, including the fixed warmup sample.
	const bool bProgressive = directionalFlag && CanReuseBvhReflectionHistory(bHardware, pTrace->GetWidth(), pTrace->GetHeight());
	if (directionalFlag)
	{
		const float samplePhase = bProgressive ? float((RenderView()->GetFrameId() & 63) + 1) : 0.0f;
		const Vec4 samplingPhase(0.0f, 0.0f, samplePhase, 0.0f);
		rp.SetConstantArray(CCryNameR("SVO_BvhParams4"), &samplingPhase, 1);
	}
	// End of Code Modification - BVH Progressive Glossy Sampling
	const Vec4 mirrorSampling(bMirrorCheckerboard ? float((RenderView()->GetFrameId() & 1) + 1) : 0.0f,
	                          e_svoTI_BVH_MirrorCheckerboard >= 2 ? 1.0f : 0.0f, // Code Modification - RT Reflection Checkerboard Any Scale: 3 reconstructs like 2
	                          1.0f - clamp_tpl(e_svoTI_BVH_RoughnessTraceReduction, 0.0f, 1.0f),
	                          bProgressive ? 2.0f : (directionalFlag ? 1.0f : 0.0f)); // Code Modification - BVH Progressive Glossy Sampling
	rp.SetConstantArray(CCryNameR("SVO_BvhMirrorSampling"), &mirrorSampling, 1);
	// End of Code Modification - BVH Mirror Ray Density
	return rp.Execute();
}
// End of Code Modification - BVH Reflection Denoiser

// Code Modification - BVH Reflection Temporal History: Share the eligibility test between tracing and accumulation.
void CSvoRenderer::GetBvhReflectionHistorySettings(Vec4& traceSettings, Vec4& shadingSettings) const
{
	// Code Modification - BVH Hit Indirect Cost: Discard history after changing the diffuse gather directions.
	const int shadingFlags = (e_svoTI_BVH_SunShadowRay ? 1 : 0)
		| (e_svoTI_BVH_HitMaterialMaps ? 2 : 0) | (e_svoTI_SSDepthTrace ? 4 : 0)
		| (e_svoTI_BVH_HitIndirectCones == 3 ? 8 : 0)
		// Code Modification - BVH Secondary Hit Indirect: Invalidate history only when the effective secondary gather changes.
		| (e_svoTI_BVH_HitIndirectCones != 3 && e_svoTI_BVH_HitSecondaryIndirectCones == 3 ? 16 : 0)
		// Code Modification - BVH Mirror Ray Density: Reject history after toggling the coverage pattern.
		// Code Modification - RT Reflection Checkerboard Any Scale: same gate as the ray generator.
		| (e_svoTI_BVH_MirrorCheckerboard && MirrorCheckerboardAllowed() ? 32 : 0)
		| (e_svoTI_BVH_MirrorCheckerboard >= 2 && MirrorCheckerboardAllowed() ? 64 : 0)
		// End of Code Modification - RT Reflection Checkerboard Any Scale
		// Code Modification - Ray Tracing Voxel Handoff: The composition policy changes the color of traced misses.
		| (e_svoTI_ReflectionMethod < 0 || e_svoTI_LegacyReflectionComposition ? 128 : 0)
		// Code Modification - RT Hit Environment: History from the other fallback mode has different radiance.
		| (r_RT_Reflections_HitEnvironmentFallback ? 256 : 0)
		| (m_texInfo.pProbeGILights ? 512 : 0) // Code Modification - Probe GI Reflections: Reject voxel history when the field takes over.
		| (clamp_tpl(GetBvhReflectionDenoiser(), 0, 3) << 10) // Code Modification - BVH Glossy Convergence: Reject history from a different reconstruction. (RT Reflections NRD Denoiser: effective mode)
		| (CanReuseRasterDiffuse() ? 4096 : 0) // Code Modification - BVH Raster Diffuse: Reject history after the irradiance source changes.
		| (r_RT_Reflections_HitDiffuseProbes ? 8192 : 0); // Code Modification - BVH Hit Diffuse Probes
		// End of Code Modification - BVH Mirror Ray Density
	// End of Code Modification - BVH Secondary Hit Indirect
	// End of Code Modification - BVH Hit Indirect Cost
	traceSettings = Vec4(GetBvhMinSmoothness(), /* Code Modification - RT Reflections Lightweight Roughness Cut */ e_svoTI_BVH_MaxDistCam, e_svoTI_BVH_MaxDistRay, float(e_svoTI_BVH_Samples));
	// Code Modification - Probe GI Reflections: Reject history when the reflected field contribution changes.
	float indirect = e_svoTI_BVH_HitIndirect;
	if (m_texInfo.pProbeGILights)
	{
		const auto* gain = gEnv->pConsole->GetCVar("e_ti_ProbeGI_ReflectionIndirect");
		indirect = m_pPasses->m_passBvhTrace.hasProbeGIReflectionBindings ? (gain ? max(gain->GetFVal(), 0.0f) : 1.0f) : 0.0f;
	}
	shadingSettings = Vec4(indirect, e_svoTI_BVH_HitSpecular, e_svoTI_BVH_VoxelFallback, float(shadingFlags));
	// End of Code Modification - Probe GI Reflections
}

// Code Modification - BVH Raster Diffuse: Legacy quality and secondary views retain the world-space gather.
bool CSvoRenderer::CanReuseRasterDiffuse() const
{
	return r_RT_Reflections_ReuseRasterDiffuse && !m_bTracingWaterVolume && !RenderView()->IsRecursive()
		&& m_pPasses->bVoxelDiffuseReady && GetIntegratioMode() == 1 && e_svoTI_BVH_HitIndirectCones != 3;
}
// End of Code Modification - BVH Raster Diffuse

bool CSvoRenderer::CanReuseBvhReflectionHistory(bool bHardware, int width, int height) const
{
	const SSvoPrimitivePasses& passes = *m_pPasses;
	const CRenderView& view = *RenderView();
	if (view.GetCurrentEye() != CCamera::eEye_Left || passes.bvhHistoryFrame < 0
	    || passes.bvhHistoryFrame + 1 != view.GetFrameId())
		return false;
	const SRenderViewInfo& viewInfo = view.GetViewInfo(CCamera::eEye_Left);
	const CCamera& camera = view.GetCamera(CCamera::eEye_Left);
	const int readIndex = passes.bvhHistoryIndex;
	Vec4 traceSettings, shadingSettings;
	GetBvhReflectionHistorySettings(traceSettings, shadingSettings);
	return passes.pRT_BVH_HISTORY[readIndex] && passes.pRT_BVH_HISTORY[readIndex]->GetDevTexture()
		&& passes.pRT_BVH_HISTORY_GUIDE[readIndex] && passes.pRT_BVH_HISTORY_GUIDE[readIndex]->GetDevTexture()
		// Code Modification - BVH History Resolution Change: The temporal pass reads the history and its guide by UV
		// (BvhReflectionTemporalPS), so a history of another size still lines up. Requiring the same size restarted the
		// estimate from one noisy frame whenever a quality preset changed r_RT_Reflections_ResolutionScale; the per-pixel
		// guide test still rejects texels that do not match.
		&& width > 0 && height > 0
		// End of Code Modification - BVH History Resolution Change
		&& passes.bBvhHistoryHardware == bHardware
		&& passes.bvhHistoryLayout == m_bvhGpu.layoutGeneration
		&& passes.bvhHistoryDiffuseMode == e_svoTI_IntegrationMode // Code Modification - Independent Indirect Lighting
		&& memcmp(&passes.bvhHistoryTraceSettings, &traceSettings, sizeof(Vec4)) == 0
		&& memcmp(&passes.bvhHistoryShadingSettings, &shadingSettings, sizeof(Vec4)) == 0
		// Code Modification - BVH Roughness Ray Density: Do not blend frames across a change in sampling coverage.
		&& passes.bvhHistoryRoughnessTraceReduction == clamp_tpl(e_svoTI_BVH_RoughnessTraceReduction, 0.0f, 1.0f)
		&& (passes.bvhHistoryCameraPosition - camera.GetPosition()).GetLengthSquared() < sqr(5.0f)
		&& passes.bvhHistoryCameraDirection.Dot(camera.GetViewdir()) > 0.94f
		&& memcmp(&passes.bvhHistoryProjection, &viewInfo.unjitteredProjMatrix, sizeof(Matrix44A)) == 0;
}
// End of Code Modification - BVH Reflection Temporal History

// Code Modification - BVH Reflection Temporal History: Reproject the receiver and validate the reflected hit per pixel.
CTexture* CSvoRenderer::BvhReflectionTemporalPass(bool bHardware)
{
	PROFILE_LABEL_SCOPE("TI_BVH_TEMPORAL");
	SSvoPrimitivePasses& passes = *m_pPasses;
	const CRenderView& view = *RenderView();
	if (view.GetCurrentEye() != CCamera::eEye_Left)
		return nullptr;

	const SRenderViewInfo& viewInfo = view.GetViewInfo(CCamera::eEye_Left);
	const CCamera& camera = view.GetCamera(CCamera::eEye_Left);
	const int frame = view.GetFrameId();
	const int readIndex = passes.bvhHistoryIndex;
	const int writeIndex = 1 - readIndex;
	const int width = passes.pRT_BVH_RECON->GetWidth();
	const int height = passes.pRT_BVH_RECON->GetHeight();
	const bool bUseHistory = CanReuseBvhReflectionHistory(bHardware, width, height);
	// Code Modification - BVH Lighting History: Geometry guides stay valid when time of day changes, but the old radiance does not.
	const auto& lighting = view.GetShaderConstants();
	float lightingDelta = 0.0f;
	if (bUseHistory)
	{
		const auto relativeColorChange = [](const Vec3& current, const Vec3& previous)
		{
			return (current - previous).GetLength() / max(max(current.GetLength(), previous.GetLength()), 0.05f);
		};
		const float sunColorDelta = relativeColorChange(lighting.pSunColor, passes.bvhHistorySunColor);
		const float skyColorDelta = relativeColorChange(lighting.pSkyColor, passes.bvhHistorySkyColor);
		const float directionDelta = (lighting.pSunDirection - passes.bvhHistorySunDirection).GetLength();
		const float specularDelta = fabs_tpl(lighting.sunSpecularMultiplier - passes.bvhHistorySunSpecular)
			/ max(max(lighting.sunSpecularMultiplier, passes.bvhHistorySunSpecular), 0.1f);
		lightingDelta = max(max(sunColorDelta, max(skyColorDelta, specularDelta)) / 0.28f, directionDelta / 0.075f);
	}
	// End of Code Modification - BVH Lighting History
	passes.bvhHistoryFrame = -1;

	CheckCreateUpdateRT(passes.pRT_BVH_HISTORY[writeIndex], width, height, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP,
		writeIndex ? "SVO_BVH_HISTORY_1" : "SVO_BVH_HISTORY_0");
	CheckCreateUpdateRT(passes.pRT_BVH_HISTORY_GUIDE[writeIndex], width, height, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP,
		writeIndex ? "SVO_BVH_HISTORY_GUIDE_1" : "SVO_BVH_HISTORY_GUIDE_0");
	CTexture* pTarget = passes.pRT_BVH_HISTORY[writeIndex];
	CTexture* pGuideTarget = passes.pRT_BVH_HISTORY_GUIDE[writeIndex];
	if (!pTarget || !pTarget->GetDevTexture() || !pGuideTarget || !pGuideTarget->GetDevTexture())
		return nullptr;

	CSvoFullscreenPass& rp = passes.m_passBvhTemporal;
	rp.SetTechnique(m_pShader, "BvhReflectionTemporalPass", GetRunTimeFlags(false, true, true)); // Code Modification - Independent Indirect Lighting
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);
	rp.SetRenderTarget(0, pTarget);
	rp.SetRenderTarget(1, pGuideTarget);
	rp.SetRequireWorldPos(true);
	rp.SetRequirePerViewConstantBuffer(true);
	SetupGBufferTextures(rp);
	SetupCommonSamplers(rp);
	rp.SetTexture(59, passes.pRT_BVH_RECON);
	rp.SetTexture(57, passes.pRT_BVH_TRACE_META);
	rp.SetTexture(58, bUseHistory ? passes.pRT_BVH_HISTORY[readIndex].get() : CRendererResources::s_ptexBlack);
	rp.SetTexture(61, bUseHistory ? passes.pRT_BVH_HISTORY_GUIDE[readIndex].get() : CRendererResources::s_ptexBlack);

	rp.BeginConstantUpdate();
	// Code Modification - Probe GI Reflections: The denoiser uses its own resolution and can run without a voxel diffuse target.
	SetupCommonConstants(nullptr, rp, pTarget);
	const Vec4 settings(bUseHistory ? 1.0f : 0.0f, float(clamp_tpl(GetBvhReflectionDenoiser(), 0, 2)) /* Code Modification - RT Reflections NRD Denoiser: effective mode */, lightingDelta,
	                    e_svoTI_BVH_SkipEmptyTemporal ? 1.0f : 0.0f); // Code Modification - BVH Lighting History, BVH Empty Pixel Skips
	const Vec4 resolution(float(width), float(height), 1.0f / float(width), 1.0f / float(height));
	rp.SetConstantArray(CCryNameR("SVO_BvhParams1"), &settings, 1);
	rp.SetConstantArray(CCryNameR("SVO_BvhParams2"), &resolution, 1);
	// Code Modification - RT Reflections Mirror History: x = history strength on perfect mirrors (0 keeps the original fixed ray).
	// Code Modification - Progressive Denoiser Settings: The settings belong to denoiser 2 only; denoiser 1 keeps the fixed values.
	// y = still frames, z = moving frames, w = polished history weight.
	const bool bProgressive = GetBvhReflectionDenoiser() == 2;
	const Vec4 mirrorHistory(bProgressive && e_svoTI_BVH_MirrorHistory > 0 ? 0.75f : 0.0f,
	                         bProgressive ? clamp_tpl(e_svoTI_BVH_ProgressiveStillFrames, 2.0f, 64.0f) : 32.0f,
	                         bProgressive ? clamp_tpl(e_svoTI_BVH_ProgressiveMovingFrames, 2.0f, 32.0f) : 3.0f,
	                         bProgressive ? clamp_tpl(e_svoTI_BVH_ProgressiveMirrorBlend, 0.0f, 0.95f) : 0.875f);
	// End of Code Modification - Progressive Denoiser Settings
	rp.SetConstantArray(CCryNameR("SVO_BvhParams3"), &mirrorHistory, 1);
	// End of Code Modification - RT Reflections Mirror History
	if (!rp.Execute())
		return nullptr;

	passes.bvhHistoryFrame = frame;
	passes.bvhHistoryIndex = writeIndex;
	passes.bvhHistoryCameraPosition = camera.GetPosition();
	passes.bvhHistoryCameraDirection = camera.GetViewdir();
	passes.bvhHistoryProjection = viewInfo.unjitteredProjMatrix;
	passes.bvhHistoryLayout = m_bvhGpu.layoutGeneration;
	passes.bvhHistoryDiffuseMode = e_svoTI_IntegrationMode; // Code Modification - Independent Indirect Lighting
	GetBvhReflectionHistorySettings(passes.bvhHistoryTraceSettings, passes.bvhHistoryShadingSettings);
	// Code Modification - BVH Lighting History: Commit the lighting snapshot only when the temporal output was produced.
	passes.bvhHistorySunColor = lighting.pSunColor;
	passes.bvhHistorySunDirection = lighting.pSunDirection;
	passes.bvhHistorySkyColor = lighting.pSkyColor;
	passes.bvhHistorySunSpecular = lighting.sunSpecularMultiplier;
	// End of Code Modification - BVH Lighting History
	// Code Modification - BVH Roughness Ray Density: Store the effective value used to produce this history.
	passes.bvhHistoryRoughnessTraceReduction = clamp_tpl(e_svoTI_BVH_RoughnessTraceReduction, 0.0f, 1.0f);
	passes.bBvhHistoryHardware = bHardware;
	return pTarget;
}
// End of Code Modification - BVH Reflection Temporal History

// Code Modification - BVH Rough Reflection Blur: Smooth reconstructed radiance without modifying the temporal history.
CTexture* CSvoRenderer::BvhReflectionRoughBlurPass(CTexture* pInput)
{
	SSvoPrimitivePasses& passes = *m_pPasses;
	const int width = pInput->GetWidth();
	const int height = pInput->GetHeight();
	const float scale = clamp_tpl(e_svoTI_BVH_ResScale, 0.25f, 1.0f);
	CTexture* pSource = pInput;
	PROFILE_LABEL_SCOPE("TI_BVH_ROUGH_BLUR");
	for (int axis = 0; axis < 2; ++axis)
	{
		CheckCreateUpdateRT(passes.pRT_BVH_ROUGH_BLUR[axis], width, height, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP,
		                    axis == 0 ? "SVO_BVH_ROUGH_BLUR_X" : "SVO_BVH_ROUGH_BLUR_Y");
		CTexture* pTarget = passes.pRT_BVH_ROUGH_BLUR[axis].get();
		if (!pTarget || !pTarget->GetDevTexture())
			return pInput;

		CSvoFullscreenPass& rp = passes.m_passBvhRoughBlur[axis];
		rp.SetTechnique(m_pShader, "BvhReflectionRoughBlurPass", 0);
		rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
		rp.SetState(GS_NODEPTHTEST);
		rp.SetRenderTarget(0, pTarget);
		rp.SetRequireWorldPos(true);
		rp.SetRequirePerViewConstantBuffer(true);
		SetupGBufferTextures(rp);
		rp.SetTexture(59, pSource);
		SetupCommonSamplers(rp);

		rp.BeginConstantUpdate();
		SetupCommonConstants(nullptr, rp, pTarget); // Code Modification - Independent Indirect Lighting
		const Vec4 blur(float(axis == 0), float(axis == 1), e_svoTI_BVH_SkipEmptyBlur ? 1.0f : 0.0f, scale); // Code Modification - BVH Empty Pixel Skips
		const Vec4 dimensions(float(width), float(height), 1.0f / float(width), 1.0f / float(height));
		rp.SetConstantArray(CCryNameR("SVO_BvhParams1"), &blur, 1);
		rp.SetConstantArray(CCryNameR("SVO_BvhParams2"), &dimensions, 1);
		// Code Modification - RT Reflections Lightweight Path: x = 1 selects the short blur kernel.
		// Code Modification - RT Reflection Rough Blur Cut: y = smoothness below which an empty receiver skips the filter. The
		// blur weights reject taps 1/24 apart in smoothness, so 0.05 below the trace cut no tap can bring coverage. 0 (the
		// lightweight path or the empty-pixel skip off) keeps every pixel in the filter.
		const float roughCut = e_svoTI_BVH_Lightweight && e_svoTI_BVH_SkipEmptyBlur ? max(GetBvhMinSmoothness() - 0.05f, 0.0f) : 0.0f;
		// Code Modification - RT Reflections Motion Denoise: z = 1 also filters smooth receivers while the camera moves.
		const Vec4 lightweight(e_svoTI_BVH_Lightweight ? 1.0f : 0.0f, roughCut, e_svoTI_BVH_MotionDenoise && GetBvhReflectionDenoiser() == 2 ? 1.0f : 0.0f, 0.0f); // Code Modification - Progressive Denoiser Settings: denoiser 2 only
		// End of Code Modification - RT Reflection Rough Blur Cut
		rp.SetConstantArray(CCryNameR("SVO_BvhParams3"), &lightweight, 1);
		// End of Code Modification - RT Reflections Lightweight Path
		if (!rp.Execute())
			return pInput;
		pSource = pTarget;
	}
	return pSource;
}
// End of Code Modification - BVH Rough Reflection Blur

// Code Modification - RT Reflection Glossy Blur: Builds three blurred levels of a reflection (each half the size of the one
// before, filtered on the way down) and picks the level per pixel by the receiver's smoothness, the way the screen space
// reflections compose. bPremultiply: the input holds coverage in alpha with unpremultiplied colour (the ray traced result);
// the levels are premultiplied so empty texels add no colour, and the output is unpremultiplied again. Below startSmoothness
// the blur grows; at or above it the input is used as it is. Returns the input when a target cannot be made.
// Cost: three passes on 1/4, 1/16 and 1/64 of the pixels and one pass on the input size.
CTexture* CSvoRenderer::GlossyBlurPass(int set, CTexture* pInput, bool bPremultiply, float startSmoothness)
{
	SSvoPrimitivePasses& passes = *m_pPasses;
	static const char* const s_names[2][4] =
	{
		{ "SVO_GLOSSY_BLUR_RT_1", "SVO_GLOSSY_BLUR_RT_2", "SVO_GLOSSY_BLUR_RT_3", "SVO_GLOSSY_BLUR_RT_OUT" },
		{ "SVO_GLOSSY_BLUR_SCREEN_1", "SVO_GLOSSY_BLUR_SCREEN_2", "SVO_GLOSSY_BLUR_SCREEN_3", "SVO_GLOSSY_BLUR_SCREEN_OUT" }
	};
	PROFILE_LABEL_SCOPE("TI_GLOSSY_BLUR"); // the label must be a literal; the caller's scope tells the two sets apart
	const int width = pInput->GetWidth();
	const int height = pInput->GetHeight();
	for (int i = 0; i < 4; ++i)
	{
		const int w = i < 3 ? max(width >> (i + 1), 1) : width;
		const int h = i < 3 ? max(height >> (i + 1), 1) : height;
		CheckCreateUpdateRT(passes.pRT_GLOSSY_BLUR[set][i], w, h, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, s_names[set][i]);
		if (!CTexture::IsTextureExist(passes.pRT_GLOSSY_BLUR[set][i].get()))
			return pInput;
	}

	for (int i = 0; i < 4; ++i)
	{
		CTexture* pSource = i == 0 || i == 3 ? pInput : passes.pRT_GLOSSY_BLUR[set][i - 1].get();
		CTexture* pTarget = passes.pRT_GLOSSY_BLUR[set][i].get();
		CSvoFullscreenPass& rp = passes.m_passGlossyBlur[set][i];
		rp.SetTechnique(m_pShader, i < 3 ? "GlossyBlurDownPass" : "GlossyBlurCombinePass", 0);
		rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
		rp.SetState(GS_NODEPTHTEST);
		rp.SetRenderTarget(0, pTarget);
		rp.SetRequireWorldPos(true);
		rp.SetRequirePerViewConstantBuffer(true);
		SetupGBufferTextures(rp);
		SetupCommonSamplers(rp);
		rp.SetTexture(59, pSource);
		// Only the combine reads the levels; a level pass must not see its own target as an input.
		CTexture* pBlack = CRendererResources::s_ptexBlack;
		rp.SetTexture(60, i == 3 ? passes.pRT_GLOSSY_BLUR[set][0].get() : pBlack);
		rp.SetTexture(61, i == 3 ? passes.pRT_GLOSSY_BLUR[set][1].get() : pBlack);
		rp.SetTexture(62, i == 3 ? passes.pRT_GLOSSY_BLUR[set][2].get() : pBlack);

		rp.BeginConstantUpdate();
		SetupCommonConstants(nullptr, rp, pTarget);
		// x = 1 when the source is unpremultiplied (only the first level and the combine read the input), y = smoothness
		// where the blur starts, zw = texel size of the source.
		const bool bReadsInput = i == 0 || i == 3;
		const Vec4 params(bPremultiply && bReadsInput ? 1.0f : 0.0f, clamp_tpl(startSmoothness, 0.05f, 1.0f),
		                  1.0f / float(pSource->GetWidth()), 1.0f / float(pSource->GetHeight()));
		rp.SetConstantArray(CCryNameR("SVO_GlossyBlurParams"), &params, 1);
		if (!rp.Execute())
			return pInput;
	}
	return passes.pRT_GLOSSY_BLUR[set][3].get();
}
// End of Code Modification - RT Reflection Glossy Blur

// Code Modification - Instant Denoiser Switch: Asks for the other variant of the passes that run now, with their flags.
// The query also submits a missing permutation to the background compiler.
bool CSvoRenderer::IsBvhDenoiserSwitchReady(bool bToFiltered)
{
	struct SPair { const char* szFrom; const char* szTo; };
	const SPair pairs[] = {
		{ bToFiltered ? "BvhReflectionShadeHardwarePass" : "BvhReflectionShadeHardwareMetaPass", bToFiltered ? "BvhReflectionShadeHardwareMetaPass" : "BvhReflectionShadeHardwarePass" },
		{ bToFiltered ? "BvhReflectionTracePass" : "BvhReflectionTraceMetaPass", bToFiltered ? "BvhReflectionTraceMetaPass" : "BvhReflectionTracePass" },
		{ bToFiltered ? "BvhReflectionComposePass" : "BvhReflectionComposeReconstructedPass", bToFiltered ? "BvhReflectionComposeReconstructedPass" : "BvhReflectionComposePass" } };
	bool bReady = true;
	bool bHardwareShading = false;
	for (const SPair& pair : pairs)
	{
		const CCryNameTSCRC from(pair.szFrom);
		for (const SBvhPrewarmEntry& used : m_bvhUsedTechniques)
		{
			if (!(used.technique == from))
				continue;
			// The software trace entry is left over from the warmup once the hit lighting pass runs.
			const bool bSoftwareTrace = &pair == &pairs[1];
			if (&pair == &pairs[0])
				bHardwareShading = true;
			if (!(bSoftwareTrace && bHardwareShading))
				bReady &= IsBvhReflectionPermutationReady(pair.szTo, used.rtFlags);
			break;
		}
	}
	if (bToFiltered)
	{
		bReady &= IsBvhReflectionPermutationReady(e_svoTI_BVH_Lightweight ? "BvhReflectionReconstructLightPass" : "BvhReflectionReconstructPass", GetRunTimeFlags(false, true, true)); // Code Modification - RT Reflections Lightweight Path
		bReady &= IsBvhReflectionPermutationReady("BvhReflectionTemporalPass", GetRunTimeFlags(false, true, true));
		bReady &= IsBvhReflectionPermutationReady("BvhReflectionRoughBlurPass", 0);
	}
	return bReady;
}
// End of Code Modification - Instant Denoiser Switch

// Code Modification - RT Reflections NRD Denoiser: Resolve the requested denoiser to the mode this view can run.
void CSvoRenderer::UpdateBvhReflectionDenoiserMode()
{
	int mode = clamp_tpl(e_svoTI_BVH_ReflectionDenoiser, 0, 3);
	// Code Modification - RT Reflections Ray Reconstruction: While DLSS Ray Reconstruction runs, it denoises the
	// reflections of the main view. Mode 1 keeps only the reconstruction pass, which fills the skipped texels and writes
	// the metadata the hit distance guide is built from; the reconstruction keeps the traced samples noisy in this case.
	// The temporal pass, NRD and the rough blur do not run, and NRD and the blur targets are released once.
	{
		const bool bRRMainView = !m_bTracingWaterVolume && !RenderView()->IsRecursive();
		const bool bRayReconstruction = bRRMainView && e_svoTI_BVH_Debug == 0 && CStreamlineDLSS::Get().IsRayReconstructionActive();
		m_bBvhRayReconstruction = bRayReconstruction; // per view: water volume and recursive views keep their denoiser
		if (bRRMainView)
		{
			if (bRayReconstruction != m_bBvhRayReconstructionMainView)
				CryLogAlways("RT Reflections: DLSS Ray Reconstruction %s the reflection denoiser", bRayReconstruction ? "replaces" : "no longer replaces");
			m_bBvhRayReconstructionMainView = bRayReconstruction;
			if (!bRayReconstruction)
				ReleaseBvhRayReconstructionTargets();
		}
		if (bRayReconstruction)
			mode = 1;
	}
	// End of Code Modification - RT Reflections Ray Reconstruction

	if (mode != 3)
		m_bNrdCreationFailed = false; // selecting another mode allows a new attempt later
	// The libraries are probed only once mode 3 is selected, so other modes never load them.
	if (mode == 3 && (m_bNrdCreationFailed || !CReflectionDenoiserNRD::IsCompiledIn() || !CReflectionDenoiserNRD::AreModulesAvailable()))
	{
		static bool s_bLogged = false;
		if (!s_bLogged)
		{
			s_bLogged = true;
			CryLogAlways("RT Reflections: denoiser mode 3 (NRD) unavailable in this renderer, using mode 2");
		}
		mode = 2;
	}

	// NRD history belongs to the main view. Water volume and recursive views keep the progressive temporal filter, and
	// leaving mode 3 in the main view frees the NRD instance and its targets right away.
	const bool bMainView = !m_bTracingWaterVolume && !RenderView()->IsRecursive();

	// Code Modification - Instant Denoiser Switch: The raw trace and the filtered modes use different permutations. Keep the
	// running mode until the ones of the requested mode are compiled in the background, so a switch never drops the reflection.
	if (bMainView)
	{
		m_bBvhDenoiserHeld = m_bvhMainViewDenoiser == 0 && mode > 0
			&& s_rtReflectionsShaderPrewarm && IsBvhReflectionRequested() && !IsBvhDenoiserSwitchReady(true);
		if (m_bBvhDenoiserHeld)
			mode = m_bvhMainViewDenoiser;
		m_bvhMainViewDenoiser = mode;
	}
	// End of Code Modification - Instant Denoiser Switch

	if (mode == 3 && !bMainView)
		mode = 2;
	// Code Modification - RT Reflections Denoiser Status: Also free NRD while ray-traced reflections are off, so a level that
	// switches to voxel or probe reflections in mode 3 does not keep its history allocated.
	else if (bMainView && (mode != 3 || !IsBvhReflectionRequested()))
	// End of Code Modification - RT Reflections Denoiser Status
		ReleaseBvhNrdTargets();

	m_bvhEffectiveDenoiser = mode;
}

// Code Modification - RT Reflections Ray Reconstruction
void CSvoRenderer::ReleaseBvhRayReconstructionTargets()
{
	SSvoPrimitivePasses& passes = *m_pPasses;
	if (!passes.pRT_BVH_RR_HIT_DISTANCE)
		return;
	passes.m_passBvhRRHitDistance.ResetPrimitive();
	passes.m_passBvhRRHitDistance.SetRenderTarget(0, nullptr);
	passes.pRT_BVH_RR_HIT_DISTANCE.reset();
}

// Builds the hit distance guide at the render resolution from the trace metadata and publishes it with the G-buffer
// guides of the post AA stage. Runs after the compose pass, which is before the HDR DLSS evaluate of the frame
// (SVOGI renders ahead of the deferred shading). Cost while RR runs: one R16F target at the render resolution and one
// fullscreen pass of four point taps; the G-buffer guide pass also runs a second time in the DLSS stage (it prepares the
// fallback guides unconditionally), which repeats the same output. Nothing of this runs without RR.
// Called on every frame of the main view while RR runs, so DLSS never alternates between these guides and its fallback
// (warm-up, async shader compile, a trace that did not run): without a valid trace this frame (bTraceValid false) the
// albedo and normal + roughness guides are still sent, with no hit distance.
void CSvoRenderer::BvhReflectionRayReconstructionGuides(bool bTraceValid)
{
	SSvoPrimitivePasses& passes = *m_pPasses;
	if (!UsesRayReconstructionReflections())
		return;
	if (s_rtReflectionsRRGuides == 0)
	{
		ReleaseBvhRayReconstructionTargets();
		return;
	}

	CRenderView* pView = RenderView();
	CTexture* pMetadata = passes.pRT_BVH_TRACE_META;
	CTexture* pTrace = passes.pRT_BVH_TRACE;
	std::shared_ptr<CGraphicsPipeline> pPipeline = pView->GetGraphicsPipeline();
	CPostAAStage* pPostAA = pPipeline ? pPipeline->GetStage<CPostAAStage>() : nullptr;
	if (!pPostAA)
		return;
	// The guides must match the render size DLSS evaluates; another size means this is not the DLSS view.
	const Vec2i renderSize(pView->GetRenderResolution());
	if (renderSize.x != int(pPipeline->GetRenderResolution().x) || renderSize.y != int(pPipeline->GetRenderResolution().y))
		return;

	CTexture* pHitDistance = nullptr;
	if (bTraceValid && pMetadata && pMetadata->GetDevTexture() && pTrace)
		CheckCreateUpdateRT(passes.pRT_BVH_RR_HIT_DISTANCE, renderSize.x, renderSize.y, eTF_R16F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_RR_HIT_DISTANCE");
	if (bTraceValid && pMetadata && pMetadata->GetDevTexture() && pTrace
	    && passes.pRT_BVH_RR_HIT_DISTANCE && passes.pRT_BVH_RR_HIT_DISTANCE->GetDevTexture())
	{
		PROFILE_LABEL_SCOPE("TI_BVH_RR_HIT_DISTANCE");
		CSvoFullscreenPass& rp = passes.m_passBvhRRHitDistance;
		rp.SetTechnique(m_pShader, "BvhReflectionRRHitDistancePass", 0);
		rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
		rp.SetState(GS_NODEPTHTEST);
		rp.SetRenderTarget(0, passes.pRT_BVH_RR_HIT_DISTANCE);
		rp.SetRequireWorldPos(true);
		rp.SetRequirePerViewConstantBuffer(true);
		SetupGBufferTextures(rp);
		SetupCommonSamplers(rp);
		rp.SetTexture(57, pMetadata);

		rp.BeginConstantUpdate();
		SetupCommonConstants(nullptr, rp, passes.pRT_BVH_RR_HIT_DISTANCE);
		const float width = float(pMetadata->GetWidth());
		const float height = float(pMetadata->GetHeight());
		const Vec4 traceSize(width, height, 1.0f / width, 1.0f / height);
		const Vec4 rrParams(max(e_svoTI_BVH_MaxDistRay, 1.0f), 0.0f, 0.0f, 0.0f);
		rp.SetConstantArray(CCryNameR("SVO_BvhParams2"), &traceSize, 1);
		rp.SetConstantArray(CCryNameR("SVO_BvhRRParams"), &rrParams, 1);
		if (rp.Execute())
			pHitDistance = passes.pRT_BVH_RR_HIT_DISTANCE;
	}

	CStreamlineDLSS::SRRGuides guides;
	if (!pPostAA->PrepareDLSSRRGuides(guides.pDiffuseAlbedo, guides.pSpecularAlbedo, guides.pNormalRoughness))
		return;
	guides.pSpecHitDistance = pHitDistance; // null leaves the hit distance untagged for this frame
	CStreamlineDLSS::Get().SetRayReconstructionGuides(guides);
}
// End of Code Modification - RT Reflections Ray Reconstruction

bool CSvoRenderer::UsesNrdReflectionDenoiser() const
{
	return GetBvhReflectionDenoiser() == 3 && e_svoTI_BVH_Debug == 0 && !m_bTracingWaterVolume && !RenderView()->IsRecursive();
}

void CSvoRenderer::ReleaseBvhNrdTargets()
{
	if (m_pNrdReflectionDenoiser)
		m_pNrdReflectionDenoiser.reset(); // waits for the GPU, then frees NRD's pipelines and history
	m_bNrdResetHistory = true;
	m_nrdHistoryFrame = -1;

	SSvoPrimitivePasses& passes = *m_pPasses;
	if (!passes.pRT_BVH_NRD_OUTPUT && !passes.pRT_BVH_NRD_RADIANCE && !passes.pRT_BVH_NRD_RESOLVED)
		return;
	for (CSvoFullscreenPass* pPass : { &passes.m_passBvhNrdPrepare, &passes.m_passBvhNrdResolve, &passes.m_passBvhNrdConfidence }) // Code Modification - RT Reflection NRD Moving Hit History
	{
		pPass->ResetPrimitive();
		for (int i = 0; i < 4; ++i)
			pPass->SetRenderTarget(i, nullptr);
	}
	passes.pRT_BVH_NRD_CONFIDENCE.reset(); // Code Modification - RT Reflection NRD Moving Hit History
	passes.pRT_BVH_NRD_MOVING[0].reset(); // Code Modification - RT Reflection NRD Character Ghosting
	passes.pRT_BVH_NRD_MOVING[1].reset(); // Code Modification - RT Reflection NRD Character Ghosting
	passes.pRT_BVH_NRD_NORMAL_ROUGHNESS.reset();
	passes.pRT_BVH_NRD_VIEWZ.reset();
	passes.pRT_BVH_NRD_MOTION.reset();
	passes.pRT_BVH_NRD_RADIANCE.reset();
	passes.pRT_BVH_NRD_OUTPUT.reset();
	passes.pRT_BVH_NRD_RESOLVED.reset();
}

// Code Modification - RT Reflections Denoiser Status: One log line when the requested or resolved mode changes, and when the
// mode that composes the frame settles on a new value (16 frames, so the frames of a shader compile or a history reset are not
// reported). Main view only; the line names the reason when the running mode differs from the CVar.
void CSvoRenderer::LogBvhReflectionDenoiserStatus(int appliedDenoiser)
{
	if (!IsBvhReflectionRequested())
		return;
	static const char* const s_names[] = { "raw trace", "stable", "progressive", "NRD ReLAX" };
	const int requested = clamp_tpl(e_svoTI_BVH_ReflectionDenoiser, 0, 3);
	const int resolved = clamp_tpl(GetBvhReflectionDenoiser(), 0, 3);
	const int applied = clamp_tpl(appliedDenoiser, 0, 3);
	if (applied != m_bvhCandidateAppliedDenoiser)
	{
		m_bvhCandidateAppliedDenoiser = applied;
		m_bvhCandidateAppliedFrames = 0;
	}
	m_bvhCandidateAppliedFrames = min(m_bvhCandidateAppliedFrames + 1, 1000);
	const bool bModeChanged = requested != m_bvhLoggedDenoiser[0] || resolved != m_bvhLoggedDenoiser[1];
	const bool bAppliedSettled = m_bvhCandidateAppliedFrames == 16 && applied != m_bvhLoggedDenoiser[2];
	if (!bModeChanged && !bAppliedSettled)
		return;
	m_bvhLoggedDenoiser[0] = requested;
	m_bvhLoggedDenoiser[1] = resolved;
	if (bAppliedSettled)
		m_bvhLoggedDenoiser[2] = applied;
	const char* reason = "";
	if (resolved != requested)
		reason = m_bBvhDenoiserHeld ? " (the requested mode's shaders are compiling)" // Code Modification - Instant Denoiser Switch
			: m_bBvhRayReconstruction ? " (DLSS Ray Reconstruction denoises the reflections)" : " (NRD unavailable)";
	if (bAppliedSettled)
	{
		CryLogAlways("RT Reflections: denoiser requested %d (%s), running %d (%s)%s, composing %d (%s)", requested, s_names[requested],
		             resolved, s_names[resolved], reason, applied, applied == 0 && resolved > 0 ? "no filtered output yet" : s_names[applied]);
	}
	else
	{
		CryLogAlways("RT Reflections: denoiser requested %d (%s), running %d (%s)%s", requested, s_names[requested], resolved, s_names[resolved], reason);
	}
}
// End of Code Modification - RT Reflections Denoiser Status


// Prepare the NRD inputs from the trace, run ReLAX and restore the coverage the compose pass expects.
// Cost when selected: two fullscreen passes at the trace resolution plus the NRD dispatches, and about 25 MB of NRD
// history at 960x540 on top of six trace-resolution targets. Other modes run none of it.
CTexture* CSvoRenderer::BvhReflectionNrdPass(bool bHardware)
{
	PROFILE_LABEL_SCOPE("TI_BVH_NRD");
	// NRD keeps one history for both backends: a backend switch is a camera-cut-like reset, handled by the frame check.
	(void)bHardware;
	SSvoPrimitivePasses& passes = *m_pPasses;
	CTexture* pTrace = passes.pRT_BVH_TRACE;
	CTexture* pReconstruction = passes.pRT_BVH_RECON;
	CTexture* pMetadata = passes.pRT_BVH_TRACE_META;
	if (!pTrace || !pReconstruction || !pMetadata)
		return nullptr;

	const int width = pReconstruction->GetWidth();
	const int height = pReconstruction->GetHeight();
	CheckCreateUpdateRT(passes.pRT_BVH_NRD_NORMAL_ROUGHNESS, width, height, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_NRD_NORMAL_ROUGHNESS");
	CheckCreateUpdateRT(passes.pRT_BVH_NRD_VIEWZ, width, height, eTF_R32F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_NRD_VIEWZ");
	CheckCreateUpdateRT(passes.pRT_BVH_NRD_MOTION, width, height, eTF_R16G16F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_NRD_MOTION");
	CheckCreateUpdateRT(passes.pRT_BVH_NRD_RADIANCE, width, height, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_NRD_RADIANCE");
	CheckCreateUpdateRT(passes.pRT_BVH_NRD_RESOLVED, width, height, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_NRD_RESOLVED");
	CheckCreateUpdateRT(passes.pRT_BVH_NRD_CONFIDENCE, width, height, eTF_R8, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_NRD_CONFIDENCE"); // Code Modification - RT Reflection NRD Moving Hit History
	// NRD writes its output through a UAV, which the shared render target helper does not request.
	if (!CTexture::IsTextureExist(passes.pRT_BVH_NRD_OUTPUT) || passes.pRT_BVH_NRD_OUTPUT->GetWidth() != width
	    || passes.pRT_BVH_NRD_OUTPUT->GetHeight() != height || !(passes.pRT_BVH_NRD_OUTPUT->GetFlags() & FT_USAGE_UNORDERED_ACCESS))
	{
		CTexture* pTexture = passes.pRT_BVH_NRD_OUTPUT.get();
		const bool bNeedsDecRef = !CTexture::IsTextureExist(pTexture);
		if (SD3DPostEffectsUtils::GetOrCreateRenderTarget("SVO_BVH_NRD_OUTPUT", pTexture, width, height, Clr_Unknown, false, false,
		                                                   eTF_R16G16B16A16F, -1, FT_USAGE_UNORDERED_ACCESS))
		{
			passes.pRT_BVH_NRD_OUTPUT = pTexture;
			pTexture->DisableMgpuSync();
			if (bNeedsDecRef)
				pTexture->Release();
		}
	}
	for (CTexture* pTarget : { passes.pRT_BVH_NRD_NORMAL_ROUGHNESS.get(), passes.pRT_BVH_NRD_VIEWZ.get(), passes.pRT_BVH_NRD_MOTION.get(),
	                           passes.pRT_BVH_NRD_RADIANCE.get(), passes.pRT_BVH_NRD_RESOLVED.get(), passes.pRT_BVH_NRD_OUTPUT.get(),
	                           passes.pRT_BVH_NRD_CONFIDENCE.get() }) // Code Modification - RT Reflection NRD Moving Hit History
	{
		if (!pTarget || !pTarget->GetDevTexture())
			return nullptr;
	}

	const CRenderView& view = *RenderView();
	const SRenderViewInfo& viewInfo = view.GetViewInfo(CCamera::eEye_Left);
	const CCamera& camera = view.GetCamera(CCamera::eEye_Left);
	const Matrix44A& viewMatrix = viewInfo.viewMatrix;
	// Row-vector matrix: view-space Z is the dot product with its third column. Written in the shader with the same
	// matrix NRD receives, so the sign convention cannot disagree.
	const Vec4 viewZRow(viewMatrix.m02, viewMatrix.m12, viewMatrix.m22, viewMatrix.m32);
	const Vec3 ahead = camera.GetPosition() + camera.GetViewdir();
	const float aheadZ = ahead.x * viewZRow.x + ahead.y * viewZRow.y + ahead.z * viewZRow.z + viewZRow.w;
	const float denoisingRange = max(viewInfo.farClipPlane, 1.0f);
	const bool bMovingHitReset = e_svoTI_BVH_NrdMovingHitReset != 0; // Code Modification - RT Reflection NRD Moving Hit History
	const Vec4 nrdParams(denoisingRange, max(e_svoTI_BVH_MaxDistRay, 1.0f), aheadZ < 0.0f ? -1.0f : 1.0f, 0.0f);

	// History reset: first frame, a skipped frame, a camera cut or a large jump. NRD handles ordinary motion itself.
	const int frame = view.GetFrameId();
	const bool bCameraCut = m_nrdHistoryFrame < 0 || m_nrdHistoryFrame + 1 != frame
		|| (m_nrdHistoryCameraPosition - camera.GetPosition()).GetLengthSquared() > sqr(5.0f)
		|| m_nrdHistoryCameraDirection.Dot(camera.GetViewdir()) < 0.5f;
	if (bCameraCut)
		m_nrdPreviousViewProjection = (viewMatrix * viewInfo.unjitteredProjMatrix).GetTransposed();

	{
		PROFILE_LABEL_SCOPE("TI_BVH_NRD_PREPARE");
		CSvoFullscreenPass& rp = passes.m_passBvhNrdPrepare;
		rp.SetTechnique(m_pShader, "BvhReflectionNrdPrepPass", GetRunTimeFlags(false, true, true));
		rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
		rp.SetState(GS_NODEPTHTEST);
		rp.SetRenderTarget(0, passes.pRT_BVH_NRD_NORMAL_ROUGHNESS);
		rp.SetRenderTarget(1, passes.pRT_BVH_NRD_VIEWZ);
		rp.SetRenderTarget(2, passes.pRT_BVH_NRD_MOTION);
		rp.SetRenderTarget(3, passes.pRT_BVH_NRD_RADIANCE);
		rp.SetRequireWorldPos(true);
		rp.SetRequirePerViewConstantBuffer(true);
		SetupGBufferTextures(rp);
		SetupCommonSamplers(rp);
		rp.SetTexture(8, GetUtils().GetVelocityObjectRT(RenderView()));
		rp.SetTexture(57, pMetadata);
		rp.SetTexture(58, pReconstruction);
		rp.SetTexture(59, pTrace);

		rp.BeginConstantUpdate();
		SetupCommonConstants(nullptr, rp, pReconstruction);
		const Vec4 dimensions(float(width), float(height), 1.0f / float(width), 1.0f / float(height));
		rp.SetConstantArray(CCryNameR("SVO_BvhParams2"), &dimensions, 1);
		rp.SetConstantArray(CCryNameR("SVO_BvhNrdViewZRow"), &viewZRow, 1);
		rp.SetConstantArray(CCryNameR("SVO_BvhNrdParams"), &nrdParams, 1);
		rp.SetConstantArray(CCryNameR("SVO_BvhNrdPrevViewProj"), alias_cast<Vec4*>(&m_nrdPreviousViewProjection), 4);
		if (!rp.Execute())
			return nullptr;
	}

	// Code Modification - RT Reflection NRD Moving Hit History: Only runs when the CVar is on (one 8-bit fullscreen pass at the trace resolution).
	if (bMovingHitReset)
	{
		PROFILE_LABEL_SCOPE("TI_BVH_NRD_CONFIDENCE");
		CSvoFullscreenPass& rp = passes.m_passBvhNrdConfidence;
		rp.SetTechnique(m_pShader, "BvhReflectionNrdConfidencePass", 0);
		rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
		rp.SetState(GS_NODEPTHTEST);
		rp.SetRenderTarget(0, passes.pRT_BVH_NRD_CONFIDENCE);
		// Code Modification - RT Reflection NRD Character Ghosting: With the trail option the pass also writes this frame's animated
		// mesh mask and reads the previous one; without it no mask exists and the second target stays unbound.
		const bool bTrail = e_svoTI_BVH_NrdMovingHitTrail != 0;
		CTexture* pPrevMoving = CRendererResources::s_ptexBlack;
		if (bTrail)
		{
			for (int i = 0; i < 2; ++i)
				CheckCreateUpdateRT(passes.pRT_BVH_NRD_MOVING[i], width, height, eTF_R8, eTT_2D, FT_STATE_CLAMP, i ? "SVO_BVH_NRD_MOVING_1" : "SVO_BVH_NRD_MOVING_0");
			if (!passes.pRT_BVH_NRD_MOVING[0] || !passes.pRT_BVH_NRD_MOVING[1])
				return nullptr;
			passes.nrdMovingIndex ^= 1;
			// A reset leaves an old mask that matches nothing on screen; black means no animated mesh there.
			pPrevMoving = bCameraCut ? CRendererResources::s_ptexBlack : passes.pRT_BVH_NRD_MOVING[passes.nrdMovingIndex ^ 1].get();
			rp.SetRenderTarget(1, passes.pRT_BVH_NRD_MOVING[passes.nrdMovingIndex]);
		}
		else
		{
			rp.SetRenderTarget(1, nullptr);
			passes.pRT_BVH_NRD_MOVING[0].reset();
			passes.pRT_BVH_NRD_MOVING[1].reset();
		}
		// End of Code Modification - RT Reflection NRD Character Ghosting
		rp.SetRequireWorldPos(true);
		rp.SetRequirePerViewConstantBuffer(true);
		SetupCommonSamplers(rp);
		rp.SetTexture(57, pMetadata);
		rp.SetTexture(32, pPrevMoving); // Code Modification - RT Reflection NRD Character Ghosting

		rp.BeginConstantUpdate();
		SetupCommonConstants(nullptr, rp, passes.pRT_BVH_NRD_CONFIDENCE);
		// Code Modification - RT Reflection NRD Character Ghosting: x = history kept on animated meshes, y = 1 when the trail mask runs.
		const Vec4 confidenceParams(clamp_tpl(e_svoTI_BVH_NrdMovingHitHistory, 0.0f, 1.0f), bTrail ? 1.0f : 0.0f,
		                            clamp_tpl(e_svoTI_BVH_NrdCharacterStillHistory, 0.0f, 1.0f), 0.0f); // Code Modification - RT Reflection NRD Character Still History: z
		rp.SetConstantArray(CCryNameR("SVO_BvhNrdConfidenceParams"), &confidenceParams, 1);
		// End of Code Modification - RT Reflection NRD Character Ghosting
		if (!rp.Execute())
			return nullptr;
	}
	// End of Code Modification - RT Reflection NRD Moving Hit History

	if (!m_pNrdReflectionDenoiser)
		m_pNrdReflectionDenoiser.reset(new CReflectionDenoiserNRD());

	CReflectionDenoiserNRD::SInputs inputs;
	inputs.pMotion = passes.pRT_BVH_NRD_MOTION;
	inputs.pNormalRoughness = passes.pRT_BVH_NRD_NORMAL_ROUGHNESS;
	inputs.pViewZ = passes.pRT_BVH_NRD_VIEWZ;
	inputs.pRadianceHitDist = passes.pRT_BVH_NRD_RADIANCE;
	inputs.pOutput = passes.pRT_BVH_NRD_OUTPUT;
	inputs.pConfidence = bMovingHitReset ? passes.pRT_BVH_NRD_CONFIDENCE.get() : nullptr; // Code Modification - RT Reflection NRD Moving Hit History
	inputs.worldToView = viewMatrix;
	inputs.viewToClip = viewInfo.unjitteredProjMatrix;
	// The projection jitter is a clip-space offset; NRD wants it in input pixels, with y pointing down.
	const Vec2 jitterClip(viewInfo.projMatrix.m20 - viewInfo.unjitteredProjMatrix.m20, viewInfo.projMatrix.m21 - viewInfo.unjitteredProjMatrix.m21);
	inputs.cameraJitter = Vec2(clamp_tpl(jitterClip.x * 0.5f * float(width), -0.5f, 0.5f), clamp_tpl(-jitterClip.y * 0.5f * float(height), -0.5f, 0.5f));
	inputs.denoisingRange = denoisingRange;
	inputs.bResetHistory = bCameraCut || m_bNrdResetHistory;
	// Skipped receivers exist whenever roughness thins the rays or the mirror checkerboard is on.
	inputs.bProbabilisticHoles = e_svoTI_BVH_RoughnessTraceReduction > 0.0f
		|| (e_svoTI_BVH_MirrorCheckerboard && MirrorCheckerboardAllowed()); // Code Modification - RT Reflection Checkerboard Any Scale
	// Code Modification - RT Reflection NRD Tuning
	inputs.historyFrames = e_svoTI_BVH_NrdHistoryFrames;
	inputs.spatialPasses = e_svoTI_BVH_NrdSpatialPasses;
	inputs.prepassBlurRadius = e_svoTI_BVH_NrdBlurRadius;
	inputs.bAntiFirefly = e_svoTI_BVH_NrdAntiFirefly != 0;
	// End of Code Modification - RT Reflection NRD Tuning
	// Code Modification - RT Reflection NRD Character Ghosting
	inputs.fastHistoryFrames = e_svoTI_BVH_NrdFastHistoryFrames;
	inputs.antilagReset = e_svoTI_BVH_NrdAntilagReset;
	inputs.antilagSigma = e_svoTI_BVH_NrdAntilagSigma;
	// End of Code Modification - RT Reflection NRD Character Ghosting

	bool bDenoised = false;
	{
		PROFILE_LABEL_SCOPE("TI_BVH_NRD_RELAX");
		bDenoised = m_pNrdReflectionDenoiser->Denoise(inputs);
	}
	if (!bDenoised)
	{
		// A failed creation stays failed until another mode is selected; a failed frame just uses the mode 2 chain.
		if (!m_pNrdReflectionDenoiser->IsCreated())
			m_bNrdCreationFailed = true;
		m_bNrdResetHistory = true;
		m_nrdHistoryFrame = -1;
		return nullptr;
	}
	m_bNrdResetHistory = false;
	m_nrdHistoryFrame = frame;
	m_nrdHistoryCameraPosition = camera.GetPosition();
	m_nrdHistoryCameraDirection = camera.GetViewdir();

	{
		PROFILE_LABEL_SCOPE("TI_BVH_NRD_RESOLVE");
		CSvoFullscreenPass& rp = passes.m_passBvhNrdResolve;
		rp.SetTechnique(m_pShader, "BvhReflectionNrdResolvePass", 0);
		rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
		rp.SetState(GS_NODEPTHTEST);
		rp.SetRenderTarget(0, passes.pRT_BVH_NRD_RESOLVED);
		rp.SetRequireWorldPos(true);
		rp.SetRequirePerViewConstantBuffer(true);
		SetupCommonSamplers(rp);
		rp.SetTexture(58, pReconstruction);
		rp.SetTexture(60, passes.pRT_BVH_NRD_OUTPUT);

		rp.BeginConstantUpdate();
		SetupCommonConstants(nullptr, rp, passes.pRT_BVH_NRD_RESOLVED);
		if (!rp.Execute())
			return nullptr;
	}
	return passes.pRT_BVH_NRD_RESOLVED;
}
// End of Code Modification - RT Reflections NRD Denoiser
// End of Code Modification - SVOGI Triangle Reflections Passes

// Code Modification - Ray Tracing File Layout: Closes the FEATURE_SVO_GI guard opened at the top of this file.
#endif
// End of Code Modification - Ray Tracing File Layout
