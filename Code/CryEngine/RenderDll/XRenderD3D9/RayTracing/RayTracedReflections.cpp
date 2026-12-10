// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// RT reflection passes of CSvoRenderer: shading, trace, receiver key, shader prewarm, hold, compose and the hardware
// (DXR) pass sequence. Member functions declared in D3D_SVO.h, moved here unchanged from D3D_SVO.cpp.

// Code Modification - Ray Tracing File Layout: The RT reflection passes lived in D3D_SVO.cpp; they have their own translation unit now.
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
	#include "SvoRendererInternal.h"
// End of Code Modification - Ray Tracing File Layout

// Code Modification - SVOGI Triangle Reflections Passes: Traces the reflection of smooth pixels against the triangles
// of the scene and lays it over the voxel specular. Runs after the voxel passes, so the voxel result is there for
// every pixel the triangles do not answer.
// One body serves every technique that needs the receiver, the scene buffers and the voxel lighting inputs: the software
// trace, and on the hardware backend the ray generation and the shading of the hits the GPU found.
// Code Modification - BVH DXR Fallback: Report whether the selected producer ran.
// Code Modification - RT Reflection Probe Permutation Fallback: With Probe GI the trace and shade techniques use a
// permutation with the Probe field lookup and triangle-only hit lighting. When that permutation cannot execute, the
// reflection disappeared entirely. Retry the same frame without the field lookup, then also without triangle-only
// lighting, so the reflection stays visible, and log the first combination that runs. The retries only happen after a
// failure, so a working Probe permutation costs nothing extra.
bool CSvoRenderer::BvhReflectionShadePass(CSvoFullscreenPass& rp, const char* szTechnique, CTexture* pTarget, CTexture* pSecondTarget, CTexture* pHardwareHit, CTexture* pHardwareIds, bool bRayGen)
{
	if (BvhReflectionShadePassFlags(rp, szTechnique, pTarget, pSecondTarget, pHardwareHit, pHardwareIds, bRayGen, eBvhProbeDrop_None))
		return true;
	const bool probeGISelected = m_texInfo.pProbeGILights && !m_bTracingWaterVolume;
	if (bRayGen || !probeGISelected || !r_RT_Reflections_ProbeFallback)
		return false;
	// Code Modification - RT Reflections Hold: Without the field lookup the reflection loses most of its light (a dark mirror
	// for the whole cold compile). With the prewarm on and the last reflection still valid, fail the pass instead, so the frame
	// keeps that reflection until the Probe permutation is compiled.
	if (s_rtReflectionsShaderPrewarm && !RenderView()->IsRecursive() && !BvhReflectionHoldBlocker(RenderView()))
		return false;
	// End of Code Modification - RT Reflections Hold

	static const CCryNameTSCRC trace("BvhReflectionTracePass");
	static const CCryNameTSCRC traceMeta("BvhReflectionTraceMetaPass");
	static const CCryNameTSCRC shade("BvhReflectionShadeHardwarePass");
	const CCryNameTSCRC technique(szTechnique);
	const uint32 techniqueBit = technique == trace ? 0u : technique == traceMeta ? 1u : technique == shade ? 2u : 3u;
	for (int drop = eBvhProbeDrop_Field; drop <= eBvhProbeDrop_FieldAndTriangleOnly; ++drop)
	{
		if (!BvhReflectionShadePassFlags(rp, szTechnique, pTarget, pSecondTarget, pHardwareHit, pHardwareIds, bRayGen, drop))
			continue;
		m_bvhProbeDropComposed = true; // Code Modification - RT Reflections Hold
		const uint32 logBit = 1u << (techniqueBit * 2u + uint32(drop - 1));
		if (!(m_bvhProbeFallbackLogged & logBit))
		{
			m_bvhProbeFallbackLogged |= logBit;
			CryLogAlways("SVO triangle reflections: Probe GI permutation of %s did not execute; using it %s",
				szTechnique, drop == eBvhProbeDrop_Field ? "without the Probe field lookup" : "without the Probe field lookup and triangle-only lighting");
		}
		return true;
	}
	return false;
}

bool CSvoRenderer::BvhReflectionShadePassFlags(CSvoFullscreenPass& rp, const char* szTechnique, CTexture* pTarget, CTexture* pSecondTarget, CTexture* pHardwareHit, CTexture* pHardwareIds, bool bRayGen, int probeFlagDrop)
// End of Code Modification - RT Reflection Probe Permutation Fallback
{
	SSvoBvhGpuScene& gpu = m_bvhGpu;

	// Code Modification - SVOGI Reflection Fog: Ray generation skips fog, but the shading passes may write metadata.
	const bool bReflectionFog = !bRayGen && IsReflectionFogActive();
	// Code Modification - BVH Hit Materials: Compile the extra sampling out of ray generation and the legacy path.
	// Code Modification - RT Reflections Blend Layer Without Maps: With the maps off, the same permutation shades the blend layer
	// colour; the table then holds -1 for every other map, so the hit keeps the material constants for them.
	const bool bHitMaps = !bRayGen && (e_svoTI_BVH_HitMaterialMaps || ((r_RT_Reflections_BlendLayer || r_RT_Reflections_VertexColors) && gpu.uploadedHitMapsHaveBlend)) && gpu.pInstances
	// End of Code Modification - RT Reflections Blend Layer Without Maps
		&& gpu.uploadedHitMaps.size() == gpu.pInstances->materials.Count() && !gpu.uploadedHitMaps.empty()
		&& gpu.buffers[SSvoBvhGpuScene::eBuffer_HitMaterialMaps].GetDevBuffer();
	const uint64 hitFlags = bHitMaps ? g_HWSR_MaskBit[HWSR_DECAL_TEXGEN_2D] : 0;
	// Code Modification - SVOGI Screen Depth Trace History: Ray generation and non-matching views have no screen colour source.
	CTexture* pScreenHistory = (bRayGen || m_bTracingWaterReflection) ? nullptr : GetScreenDepthTraceHistory(); // Code Modification - Water Reflections: the water rays do not start on a screen surface
	const uint64 screenTraceMask = pScreenHistory ? 0 : g_HWSR_MaskBit[HWSR_BLEND_WITH_TERRAIN_COLOR];
	// Code Modification - BVH Screen Depth Trace Motion: Test rejecting stale HDR for moving raster hits.
	static const bool testDepthTraceMotion = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectiondepthtracemotion") != nullptr;
	CTexture* pVelocity = testDepthTraceMotion && pScreenHistory ? GetUtils().GetVelocityObjectRT(RenderView()) : nullptr;
	const bool useVelocity = CTexture::IsTextureExist(pVelocity);
	const uint64 motionFlag = useVelocity ? g_HWSR_MaskBit[HWSR_SAMPLE6] : 0;
	// Code Modification - Independent Indirect Lighting: Keep the triangle material path independent of the AO-only diffuse permutation.
    // Code Modification - Probe GI: Compile the field sampling out of legacy reflection techniques.
    bool probeGIReflection = false;
    float probeReflectionGain = 0.0f;
    // Code Modification - Surfel Reflection Field: set when the hit reads the Surfel cell irradiance summary.
    bool surfelReflection = false;
#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)
    SurfelGI::DX11::Renderer::ReflectionGrid surfelGrid;
#endif
    // End of Code Modification - Surfel Reflection Field
    // Code Modification - SRC Reflection Field: set when the hit reads the split cascades bounce cache.
    bool srcReflection = false;
    Vec4 srcPlacement(0.0f, 0.0f, 0.0f, 0.0f), srcLod(0.0f, 0.0f, 0.0f, 0.0f);
    // End of Code Modification - SRC Reflection Field
    const bool probeGISelected = m_texInfo.pProbeGILights && !m_bTracingWaterVolume;
#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)
    // Code Modification - RT Reflection Probe Permutation Fallback: A dropped field lookup leaves the field unbound and hit indirect at zero.
    if (!bRayGen && probeGISelected && probeFlagDrop == eBvhProbeDrop_None)
    // End of Code Modification - RT Reflection Probe Permutation Fallback
    {
        const auto* gain = gEnv->pConsole->GetCVar("e_ti_ProbeGI_ReflectionIndirect");
        probeReflectionGain = gain ? max(gain->GetFVal(), 0.0f) : 1.0f;
        // A gain change uses the same permutation once the field is ready.
        // Code Modification - SRC Reflection Field: split cascades never fill the probe field, so with a reflection gain
        // the hit reads the SRC bounce cache below instead of that stale field. Gain 0 keeps the original binding.
        if (!m_texInfo.pProbeGILights->splitRadianceCascades || probeReflectionGain <= 0.0f)
        // End of Code Modification - SRC Reflection Field
        probeGIReflection = BindProbeGIReflectionField(rp);
    }
    // Code Modification - Surfel Reflection Field: Surfel GI has no probe field, so the triangle-only hit had no indirect
    // light (black where the sun does not reach). The hit reads the Surfel per-cell irradiance summary instead, through a
    // runtime branch of the same permutation; the summary reuses the field slot t45, which that permutation leaves free.
    // The summary is world space and keeps its own grid placement, so it needs no render view or frame match (the
    // reflection pass does not run under the view the Surfel update recorded); the host clears this binding before
    // it releases the buffer.
    surfelReflection = !probeGIReflection && !bRayGen && probeGISelected && probeFlagDrop < eBvhProbeDrop_FieldAndTriangleOnly
        && m_texInfo.pProbeGILights->surfelGI && m_surfelGiHost && m_surfelGiHost->renderer && m_surfelGiHost->cellLight
        && m_surfelGiHost->renderer->GetReflectionGrid(surfelGrid);
    if (surfelReflection)
    {
        const auto* gain = gEnv->pConsole->GetCVar("e_ti_ProbeGI_ReflectionIndirect");
        probeReflectionGain = gain ? max(gain->GetFVal(), 0.0f) : 1.0f;
        rp.SetBuffer(45, m_surfelGiHost->cellLight.get());
    }
    if (!probeGIReflection && !surfelReflection)
    // End of Code Modification - Surfel Reflection Field
        rp.ClearProbeGIReflectionBindings();
    else
        rp.hasProbeGIReflectionBindings = true;
    // Code Modification - SRC Reflection Field: split cascades (r_GI 5) have no probe field, so the triangle-only hit had no
    // indirect light. It reads the cascade 0 bounce cache instead (the irradiance SRC ray hits use for multiple bounces),
    // through a runtime branch of the same permutation, at slot t46. Bound after the clear above, which resets the pass.
    srcReflection = !probeGIReflection && !surfelReflection && !bRayGen && probeGISelected
        && probeFlagDrop < eBvhProbeDrop_FieldAndTriangleOnly && m_texInfo.pProbeGILights->splitRadianceCascades;
    if (srcReflection)
    {
        const auto* gain = gEnv->pConsole->GetCVar("e_ti_ProbeGI_ReflectionIndirect");
        probeReflectionGain = gain ? max(gain->GetFVal(), 0.0f) : 1.0f;
        srcReflection = probeReflectionGain > 0.0f && BindSRCReflectionCache(rp, srcPlacement, srcLod);
        if (srcReflection)
            rp.hasProbeGIReflectionBindings = true;
    }
    // End of Code Modification - SRC Reflection Field
#endif
    const uint64 fieldFlag = probeGIReflection ? g_HWSR_MaskBit[HWSR_ALPHABLEND] : 0;
    // Code Modification - RT Reflection Probe Permutation Fallback: The last retry uses the legacy hit lighting permutation.
    // Code Modification - RT Reflections GI Off: With diffuse GI off no voxel tree, voxel lighting or probe field exists; only
    // dummy textures are bound. The triangle-only permutation lights the hit from the BVH alone (direct light and triangle
    // shadow rays) and compiles out the voxel cone shadows, the sky bias and the hit indirect gather, so the hit GI term is zero.
    const bool triangleOnlyWithoutGI = m_texInfo.bDiffuseGIOff && !m_texInfo.pTexTree && !m_bTracingWaterVolume;
    // Code Modification - RT Reflections Voxel Readiness: A streaming tree is partly empty, so its cones would light hits black or
    // patchy; until it is ready the hit uses the triangle-only permutation, already compiled for the other GI modes.
    const bool voxelTreeWarming = IsBvhReflectionVoxelWarming();
    // Code Modification - RT Reflections SVOGI Basic Ambient: SVOGI Basic (integration mode 0) gives the hit no indirect light (its
    // tree holds opacity only), so the full hit path left the shadowed sides of reflected rocks almost black while the raster lit
    // them with the environment probes times the voxel occlusion. The hit takes the GI-off path instead: triangle lighting plus the
    // same environment probe ambient, which matches the raster far better and skips the voxel cones.
    const bool triangleOnlyBasic = e_svoTI_IntegrationMode == 0 && !probeGISelected && m_texInfo.pTexTree && !m_bTracingWaterVolume;
    // End of Code Modification - RT Reflections SVOGI Basic Ambient
    const uint64 triangleOnlyFlag = (probeGISelected || triangleOnlyWithoutGI || voxelTreeWarming || triangleOnlyBasic) /* Code Modification - RT Reflections SVOGI Basic Ambient */ && !bRayGen && probeFlagDrop < eBvhProbeDrop_FieldAndTriangleOnly ? g_HWSR_MaskBit[HWSR_DEBUG3] : 0;
    // End of Code Modification - RT Reflections Voxel Readiness
    // Code Modification - Surfel Reflection Field: the triangle-only permutation declares the summary at t45, so it needs a
    // buffer there even when no Surfel summary is bound (GI off, Probe GI before its field is ready); otherwise the pass
    // does not execute and falls back to the legacy permutation. Flag 16 stays clear, so this stand-in is never read.
#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)
    if (triangleOnlyFlag && !probeGIReflection && !surfelReflection)
        rp.SetBuffer(45, &gpu.buffers[SSvoBvhGpuScene::eBuffer_Attributes]);
#endif
    // End of Code Modification - Surfel Reflection Field
    // Code Modification - SRC Reflection Field: the same permutation declares the cache at t46 (16 byte entries); the
    // triangle buffer has that stride and stands in while flag 32 is clear, so it is never read.
#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)
    if (triangleOnlyFlag && !probeGIReflection && !srcReflection)
        rp.SetBuffer(46, &gpu.buffers[SSvoBvhGpuScene::eBuffer_Triangles]);
#endif
    // End of Code Modification - SRC Reflection Field
    // End of Code Modification - RT Reflections GI Off
    // End of Code Modification - RT Reflection Probe Permutation Fallback
    // Code Modification - BVH Wide Nodes: Shading passes walk the wide copy once every tree of the snapshot has one.
    const bool wideNodesReady = !bRayGen && gpu.wideNodes && gpu.wideValid && gpu.wideTlasCount > 0;
    const uint64 wideFlag = wideNodesReady ? g_HWSR_MaskBit[HWSR_DEBUG2] : 0;
    // Code Modification - BVH Hit Indirect Cache: Passes that light hits read and fill the cache; the search-only pass does not.
    const bool irradianceCacheReady = !bRayGen && &rp != &m_pPasses->m_passBvhTraceRays && UpdateBvhIrradianceCache();
    const uint64 irradianceCacheFlag = irradianceCacheReady ? g_HWSR_MaskBit[HWSR_DEBUG1] : 0;
    // The cache is a pixel shader UAV in the primitive's resource set (register u4). The render pass output UAVs cannot
    // hold it: they have three slots, bound from u0. A pass that held the cache drops its primitive once, before the
    // technique is set, so a released cache is never referenced; the rest of this function binds everything again.
    if (!irradianceCacheReady && rp.hasIrradianceCacheBinding)
    {
        rp.ResetPrimitive();
        rp.hasIrradianceCacheBinding = false;
    }
    // Code Modification - RT Reflections Shader Prewarm: Record the flags, so the prewarm can request the other denoiser modes' technique with them.
    // Code Modification - RT Reflections Hit Maps Readiness: The hit material maps finish uploading some seconds into the level
    // and add DECAL_TEXGEN_2D to the permutation. When that permutation was not compiled yet (any edit of Total_Illumination.cfx
    // empties the cache, and one software trace permutation took about three minutes cold), the pass could not run: the
    // reflection fell back to the probes, which hold no terrain, for the whole compile. The maps only refine the hit material,
    // so the pass keeps the permutation without them, which already runs, until the one with them is compiled. With the
    // prewarm off the flag is used at once, as before.
    uint64 readyHitFlags = hitFlags;
    {
        const uint64 otherFlags = (pScreenHistory ? g_HWSR_MaskBit[HWSR_BLEND_WITH_TERRAIN_COLOR] : 0) | (GetRunTimeFlags(false, true, true) & ~screenTraceMask) | GetReflectionFogFlags(bReflectionFog) | motionFlag | fieldFlag | triangleOnlyFlag | wideFlag | irradianceCacheFlag;
        if (hitFlags && s_rtReflectionsShaderPrewarm && !m_bTracingWaterVolume && !RenderView()->IsRecursive()
            && !IsBvhReflectionPermutationReady(szTechnique, otherFlags | hitFlags) && IsBvhReflectionPermutationReady(szTechnique, otherFlags))
            readyHitFlags = 0;
    }
    // End of Code Modification - RT Reflections Hit Maps Readiness
    // Code Modification - Instant Screen Depth Trace: Switching the depth trace on keeps the permutation without it, which
    // already runs, until the one with it is compiled in the background, so the reflection never drops out.
    uint64 readyScreenBit = pScreenHistory ? g_HWSR_MaskBit[HWSR_BLEND_WITH_TERRAIN_COLOR] : 0;
    if (readyScreenBit && s_rtReflectionsShaderPrewarm && !m_bTracingWaterVolume && !RenderView()->IsRecursive())
    {
        const uint64 otherFlags = GetRunTimeFlags(false, true, true) | GetReflectionFogFlags(bReflectionFog) | readyHitFlags | motionFlag | fieldFlag | triangleOnlyFlag | wideFlag | irradianceCacheFlag;
        if (!IsBvhReflectionPermutationReady(szTechnique, otherFlags | readyScreenBit) && IsBvhReflectionPermutationReady(szTechnique, otherFlags))
            readyScreenBit = 0;
    }
    // End of Code Modification - Instant Screen Depth Trace
    const uint64 shadeFlags = readyScreenBit | (GetRunTimeFlags(false, true, true) & ~screenTraceMask) | GetReflectionFogFlags(bReflectionFog) | readyHitFlags | motionFlag | fieldFlag | triangleOnlyFlag | wideFlag | irradianceCacheFlag; // Code Modification - RT Reflections Hit Maps Readiness: readyHitFlags
    NoteBvhReflectionTechnique(szTechnique, shadeFlags);
    rp.SetTechnique(m_pShader, szTechnique, shadeFlags);
    // End of Code Modification - RT Reflections Shader Prewarm
    if (irradianceCacheReady)
    {
        rp.SetBuffer(4, &m_bvhIrradianceCache, EDefaultResourceViews::UnorderedAccess, EShaderStage_Pixel);
        rp.hasIrradianceCacheBinding = true;
    }
    // End of Code Modification - BVH Hit Indirect Cache
    // End of Code Modification - BVH Wide Nodes
    // End of Code Modification - Probe GI
	if (useVelocity)
		rp.SetTexture(8, pVelocity);
	// End of Code Modification - BVH Screen Depth Trace Motion
	// End of Code Modification - SVOGI Screen Depth Trace History
	if (bHitMaps && readyHitFlags) // Code Modification - RT Reflections Hit Maps Readiness: bound only with the permutation that reads it
		rp.SetBuffer(58, &gpu.buffers[SSvoBvhGpuScene::eBuffer_HitMaterialMaps]);
	// End of Code Modification - BVH Hit Materials
	// End of Code Modification - SVOGI Reflection Fog
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);
	rp.SetRenderTarget(0, pTarget);
	// Code Modification - BVH Reflection Denoiser: Drop the previous metadata attachment when switching off.
	rp.SetRenderTarget(1, pSecondTarget);
	// Code Modification - RT Reflections Receiver Key: Only the object ray generation of the main view writes the key; the
	// water volume and recursive views run the same pass on their own surfaces and must not replace it. Without the key the
	// two extra targets are unbound and the shader skips the extra reads (SVO_BvhMirrorSampling.y = 0).
	bool bWriteReceiverKey = false;
	if (&rp == &m_pPasses->m_passBvhRayGen)
	{
		bWriteReceiverKey = bRayGen && e_svoTI_BVH_ReceiverKey != 0 && !m_bTracingWaterReflection && !m_bTracingWaterVolume
			&& !RenderView()->IsRecursive();
		if (bWriteReceiverKey)
		{
			// A pass that does not execute below leaves no valid key for this frame.
			m_pPasses->bvhReceiverKeyFrame = -1;
			CheckCreateUpdateRT(m_pPasses->pRT_BVH_RECEIVER_DEPTH, pTarget->GetWidth(), pTarget->GetHeight(), eTF_R32F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_RECEIVER_DEPTH");
			CheckCreateUpdateRT(m_pPasses->pRT_BVH_RECEIVER_GBUFFER, pTarget->GetWidth(), pTarget->GetHeight(), eTF_R8G8B8A8, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_RECEIVER_GBUFFER");
			bWriteReceiverKey = CTexture::IsTextureExist(m_pPasses->pRT_BVH_RECEIVER_DEPTH) && CTexture::IsTextureExist(m_pPasses->pRT_BVH_RECEIVER_GBUFFER);
		}
		rp.SetRenderTarget(2, bWriteReceiverKey ? m_pPasses->pRT_BVH_RECEIVER_DEPTH.get() : nullptr);
		rp.SetRenderTarget(3, bWriteReceiverKey ? m_pPasses->pRT_BVH_RECEIVER_GBUFFER.get() : nullptr);
	}
	// End of Code Modification - RT Reflections Receiver Key
	rp.SetRequireWorldPos(true);
	rp.SetRequirePerViewConstantBuffer(true);

	// The hit is lit with the voxel lighting functions, which read the same textures as the cone trace pass.
	SetupRsmSunTextures(rp);
	SetupSvoTexturesForRead(m_texInfo, rp, (e_svoTI_Active ? e_svoTI_NumberOfBounces : 0), 0, 0);
	// Code Modification - Probe GI Reflections: The resource set type-checks the unused voxel slot even in triangle-only mode.
	if ((m_texInfo.pProbeGILights || m_texInfo.bDiffuseGIOff) && !m_texInfo.pTexTree && !m_bTracingWaterVolume) // Code Modification - GI Off Mode: Triangle-only without a probe snapshot.
		rp.SetTexture(0, CRendererResources::s_ptexWhite3D);
	// End of Code Modification - Probe GI Reflections
	// Code Modification - SVOGI Dynamic Sky Environment: Triangle rays that find nothing read the live sky as well.
	BindSkyEnvironment(rp, false);
	// End of Code Modification - SVOGI Dynamic Sky Environment
	// Code Modification - SVOGI Reflection Fog
	BindReflectionFogTextures(rp, bReflectionFog);
	// End of Code Modification - SVOGI Reflection Fog
	// Code Modification - SVOGI Volumetric Cloud Shadows
	BindVolumetricCloudShadow(rp, false, true); // Code Modification - RT Reflection Cloud Shadows: the triangle reflection policy
	// End of Code Modification - SVOGI Volumetric Cloud Shadows
	SetupGBufferTextures(rp);

	// Code Modification - SVOGI Screen Depth Trace History
	if (pScreenHistory)
		rp.SetTexture(12, pScreenHistory);
	// End of Code Modification - SVOGI Screen Depth Trace History

	// Code Modification - BVH Raster Diffuse: Read filtered irradiance separately from screen reflection history.
	const bool reuseRasterDiffuse = !bRayGen && CanReuseRasterDiffuse();
	if (!bRayGen)
		rp.SetTexture(41, reuseRasterDiffuse ? m_pPasses->m_tsDiff.pRT_FIN_OUT_0.get() : CRendererResources::s_ptexBlack);
	// End of Code Modification - BVH Raster Diffuse

	const bool setupCloudShadows = gcpRendD3D->m_bShadowsEnabled && gcpRendD3D->m_bCloudShadowsEnabled;
	rp.SetTexture(15, (setupCloudShadows && gcpRendD3D->GetCloudShadowTextureId() > 0) ? CTexture::GetByID(gcpRendD3D->GetCloudShadowTextureId()) : CRendererResources::s_ptexWhite);

	// Slots as declared in CommonSVOBvh.cfi.
	rp.SetBuffer(50, &gpu.buffers[SSvoBvhGpuScene::eBuffer_TlasNodes]);
	rp.SetBuffer(51, &gpu.buffers[SSvoBvhGpuScene::eBuffer_Instances]);
	rp.SetBuffer(52, &gpu.buffers[SSvoBvhGpuScene::eBuffer_BlasNodes]);
	rp.SetBuffer(53, &gpu.buffers[SSvoBvhGpuScene::eBuffer_Triangles]);
	rp.SetBuffer(54, &gpu.buffers[SSvoBvhGpuScene::eBuffer_Attributes]);
	rp.SetBuffer(55, &gpu.buffers[SSvoBvhGpuScene::eBuffer_Materials]);
	rp.SetTexture(56, gpu.atlases[0].pTexArray);
	// Code Modification - SVOGI Triangle Reflections Terrain: The terrain colour pool; its first item covers the whole level.
	{
		int terrainColor = 0, terrainNormal = 0, terrainHeight = 0;
		if (ITerrain* pTerrain = gEnv->p3DEngine->GetITerrain())
			pTerrain->GetAtlasTexId(terrainColor, terrainNormal, terrainHeight);
		CTexture* pTerrainColor = terrainColor > 0 ? CTexture::GetByID(terrainColor) : nullptr;
		// Through its sRGB view, as the terrain renderer binds it (CSceneGBufferStage), so the shader reads linear colour.
		if (pTerrainColor && CTexture::IsTextureExist(pTerrainColor))
			rp.SetTexture(63, pTerrainColor, EDefaultResourceViews::sRGB);
		else
			rp.SetTexture(63, CRendererResources::s_ptexGray);
	}
	// End of Code Modification - SVOGI Triangle Reflections Terrain
	// Code Modification - SVOGI Distant Terrain: Triangle draw distance does not limit the root heightfield.
	Vec4 distantColor, distantHeight;
	const ICVar* pTerrainEnabled = gEnv->pConsole->GetCVar("r_RT_Reflections_Terrain") /* Code Modification - Ray Tracing CVar Single Name */;
	// Always on with terrain reflections: a fix, not an option, so r_RT_Reflections_Terrain is its only switch.
	BindDistantTerrain(rp, pTerrainEnabled && pTerrainEnabled->GetIVal(), distantColor, distantHeight);
	// Code Modification - RT Reflections Distant Terrain: The reflection shaders declare the height atlas at t49, so the slot
	// needs a texture even when the heightfield is off (Direct3D 12 refuses the pipeline otherwise). Height w = 0 keeps the
	// stand-in unread.
	if (distantHeight.w <= 0.0f)
		rp.SetTexture(49, CRendererResources::s_ptexBlack);
	// End of Code Modification - RT Reflections Distant Terrain
	// End of Code Modification - SVOGI Distant Terrain
	if (pHardwareHit && pHardwareIds)
	{
		rp.SetTexture(61, pHardwareHit);
		rp.SetTexture(62, pHardwareIds);
	}
	// Code Modification - RT Reflections Hit Reuse Rays: The object ray generation marks holes in its origin target (w below 0)
	// and the object hit lighting reads that target, so pixels without a ray or with a hole skip the second setup. Both
	// passes see the same switch in the same frame, and the hit passes always run right after that ray generation on the
	// same m_pPasses. The water passes keep their own targets and stay on the original path. The hit techniques declare
	// t60, so it is always bound for them (black while the switch is off; the shader then never reads it).
	const bool bObjectHitShading = !bRayGen && !m_bTracingWaterReflection && pHardwareHit != nullptr && &rp == &m_pPasses->m_passBvhShadeHardware;
	const bool bHitReuseRays = e_svoTI_BVH_HitReuseRays != 0 && !m_bTracingWaterReflection && (bRayGen || bObjectHitShading)
		&& CTexture::IsTextureExist(m_pPasses->pRT_BVH_RAY_ORIGIN);
	if (bObjectHitShading)
		rp.SetTexture(60, bHitReuseRays ? m_pPasses->pRT_BVH_RAY_ORIGIN.get() : CRendererResources::s_ptexBlack);
	// End of Code Modification - RT Reflections Hit Reuse Rays

	SetupCommonSamplers(rp);

	// Code Modification - RT Hit Environment: Query probe volumes at the world-space hit instead of the receiver's screen tile.
	// Code Modification - Water Reflections RT Hit Material: The water hits keep the probe and sky specular of their material even when the object reflections turned
	// the environment fallback off. Only the water passes see this; the object passes keep their setting.
	const bool bWaterHitMaterial = m_bTracingWaterReflection && m_bWaterReflectionHitMaterial;
	const bool useEnvironment = !bRayGen && (r_RT_Reflections_HitEnvironmentFallback != 0 || bWaterHitMaterial);
	// End of Code Modification - Water Reflections RT Hit Material
	CTexture* pHitSky = useEnvironment ? GetDynamicSkyEnvironment(false, true) : nullptr;
	uint32 probeListSize = 0;
	bool useDiffuseProbes = false; // Code Modification - BVH Hit Diffuse Probes
	bool giOffHitAmbient = false; // Code Modification - RT Reflections GI Off
	bool srcAmbient = false; // Code Modification - SRC Reflection Environment Fallback: probe ambient where the SRC cache misses
	bool hitProbeFallback = false; // Code Modification - RT Reflections Hit Probe Fallback
	if (!bRayGen)
	{
		rp.SetTexture(42, pHitSky ? pHitSky : CRendererResources::s_ptexBlackCM);
		auto* pTiledLights = RenderView()->GetGraphicsPipeline()->GetStage<CTiledLightVolumesStage>();
		if (pTiledLights && pTiledLights->GetSpecularProbeAtlas() && pTiledLights->GetLightShadeInfoBuffer()->GetDevBuffer())
		{
			rp.SetBuffer(16, pTiledLights->GetLightShadeInfoBuffer());
			rp.SetTexture(28, pTiledLights->GetSpecularProbeAtlas());
			// Code Modification - BVH Hit Diffuse Probes: Both atlases share the tiled probe index and exposure.
			CTexture* pDiffuseProbeAtlas = pTiledLights->GetDiffuseProbeAtlas();
			useDiffuseProbes = r_RT_Reflections_HitDiffuseProbes && CTexture::IsTextureExist(pDiffuseProbeAtlas)
				&& e_svoTI_BVH_HitIndirect > 0.0f && e_svoTI_BVH_HitIndirectCones != 3;
			// Code Modification - RT Reflections GI Off: With GI off the main view takes its ambient from the environment probes.
			// The triangle-only hit has no other ambient term, so its shadowed sides went black; it reads the same probes.
			giOffHitAmbient = (triangleOnlyWithoutGI || voxelTreeWarming || triangleOnlyBasic) && triangleOnlyFlag /* Code Modification - RT Reflections SVOGI Basic Ambient */ && CTexture::IsTextureExist(pDiffuseProbeAtlas); // Code Modification - RT Reflections Voxel Readiness: same ambient while the tree streams
			useDiffuseProbes = useDiffuseProbes || giOffHitAmbient;
			// End of Code Modification - RT Reflections GI Off
			// Code Modification - SRC Reflection Environment Fallback: the SRC bounce cache holds only surfaces split cascades saw
			// on screen; the hit reads these probes where its lookup misses. Bound only while the SRC field is (gain above 0).
			srcAmbient = srcReflection && CTexture::IsTextureExist(pDiffuseProbeAtlas);
			useDiffuseProbes = useDiffuseProbes || srcAmbient;
			// End of Code Modification - SRC Reflection Environment Fallback
			// Code Modification - RT Reflections Hit Probe Fallback: In r_GI 3-5 the triangle-only hit takes its indirect light only
			// from a GI field. When none is bound (the Probe field not ready or dropped by the permutation retry, or the Surfel or SRC
			// field off), the hit had sun and sky only and its shadowed sides were black. It then reads the diffuse
			// environment probes, the same ambient the GI-off path uses (bit 8); no new resource or permutation is involved.
			hitProbeFallback = r_RT_Reflections_HitProbeFallback && probeGISelected && triangleOnlyFlag
				&& !probeGIReflection && !surfelReflection && !srcReflection && CTexture::IsTextureExist(pDiffuseProbeAtlas);
			useDiffuseProbes = useDiffuseProbes || hitProbeFallback;
			// End of Code Modification - RT Reflections Hit Probe Fallback
			if (useDiffuseProbes)
				rp.SetTexture(29, pDiffuseProbeAtlas);
			probeListSize = (useEnvironment || useDiffuseProbes) ? pTiledLights->GetValidLightCount() : 0;
			// End of Code Modification - BVH Hit Diffuse Probes
		}
	}
	// End of Code Modification - RT Hit Environment

	rp.BeginConstantUpdate();
	// Code Modification - Independent Indirect Lighting: Triangle shading has no voxel upscaler input.
	SetupCommonConstants(nullptr, rp, pTarget);
	SetupRsmSunConstants(rp);
	// The lights the voxel lighting was injected with; the hit is lit by the same ones.
	SetupLightSources(m_arrLightsStatic, rp);
	// Code Modification - RT Hit Environment: Convert tiled probe colors back to scene radiance.
	if (!bRayGen)
	{
		const float inverseProbeExposure = (useEnvironment || useDiffuseProbes) ? 1.0f / max(gcpRendD3D->m_fAdaptedSceneScaleLBuffer, 1e-4f) : 0.0f;
		// Code Modification - RT Outdoor Probes: Stencil zero is the outdoor area when this view has no clip volumes.
		const int environmentFlags = (pHitSky ? 1 : 0) | (RenderView()->GetClipVolumes().empty() ? 2 : 0)
			| (useDiffuseProbes ? 4 : 0) // Code Modification - BVH Hit Diffuse Probes
			| ((giOffHitAmbient || hitProbeFallback) ? 8 : 0) // Code Modification - RT Reflections GI Off / Hit Probe Fallback: environment probe ambient at triangle-only hits
			| (surfelReflection ? 16 : 0) // Code Modification - Surfel Reflection Field: Surfel cell irradiance at triangle-only hits
			| (srcReflection ? 32 : 0) // Code Modification - SRC Reflection Field: split cascades bounce cache at triangle-only hits
			| (srcAmbient ? 64 : 0) // Code Modification - SRC Reflection Environment Fallback: probe ambient at SRC cache misses
			| (r_RT_Reflections_ScreenDepthOverHits ? 128 : 0) // Code Modification - RT Reflections Screen Depth Over Hits: screen trace in front of triangle hits
			| (e_svoTI_BVH_ScreenFirst ? 256 : 0); // Code Modification - RT Reflections Screen First: march the screen before shading the triangle hit
		const Vec4 hitEnvironment(useEnvironment ? 1.0f : 0.0f, float(probeListSize), inverseProbeExposure, float(environmentFlags));
		// End of Code Modification - RT Outdoor Probes
		rp.SetConstantArray(CCryNameR("SVO_BvhHitEnvironment"), &hitEnvironment, 1);
		// Code Modification - RT Reflections Hit Probe Fallback: Log when the fallback turns on or off, at most once per second, so
		// a GI field that stays unbound after the shader warm-up shows in the log with the fields that were missing.
		if (r_RT_Reflections_HitProbeFallback && probeGISelected)
		{
			static int s_lastHitProbeFallback = -1;
			static float s_lastHitProbeFallbackLog = -1.0f;
			const float now = gEnv->pTimer->GetAsyncCurTime();
			if (int(hitProbeFallback) != s_lastHitProbeFallback && now - s_lastHitProbeFallbackLog >= 1.0f)
			{
				s_lastHitProbeFallback = int(hitProbeFallback);
				s_lastHitProbeFallbackLog = now;
				CryLogAlways("SVO triangle reflections: hit probe fallback %s (%s: probe field=%d surfel=%d src=%d drop=%d)",
					hitProbeFallback ? "on" : "off", szTechnique, int(probeGIReflection), int(surfelReflection), int(srcReflection), probeFlagDrop);
			}
		}
		// End of Code Modification - RT Reflections Hit Probe Fallback
		// Code Modification - BVH Mirror Path Falloff: Zero values keep the original environment fill of mirror bounces.
		const Vec4 mirrorPath(r_RT_Reflections_BounceTermination ? 1.0f : 0.0f, clamp_tpl(r_RT_Reflections_BounceBlur, 0.0f, 0.25f),
			clamp_tpl(r_RT_Reflections_BounceBlurMax, 0.0f, 1.0f), max(r_RT_Reflections_BounceDistanceFalloff, 0.0f));
		const Vec4 mirrorPathEnergy(clamp_tpl(r_RT_Reflections_BounceEnergy, 0.0f, 1.0f), 0.0f, 0.0f, 0.0f);
		rp.SetConstantArray(CCryNameR("SVO_BvhMirrorPath"), &mirrorPath, 1);
		rp.SetConstantArray(CCryNameR("SVO_BvhMirrorPathEnergy"), &mirrorPathEnergy, 1);
		// End of Code Modification - BVH Mirror Path Falloff
	}
	// End of Code Modification - RT Hit Environment

	const CCamera& camera = RenderView()->GetCamera(CCamera::eEye_Left);
	// Code Modification - Water Reflections RT Hit Material: The texture level of a hit follows the angle one trace pixel covers. The water trace is smaller than the
	// screen (r_*Reflections_RT_ResolutionScale or the object trace size), so its normal, gloss and albedo maps came one or
	// two levels blurrier than the water surface shows them, which flattened the reflected objects. The water passes take
	// the angle of a screen pixel instead; the resolve filters the extra detail over time.
	// Code Modification - RT Reflections Hit Texture Full Res: The object hit shading passes (not the ray generation) can take the screen pixel too. Water
	// passes with HitMaterial 1 already do; either switch selects the same screen angle, so they do not conflict.
	const bool bHitTextureFullRes = !bRayGen && r_RT_Reflections_HitTextureFullRes != 0;
	const int pixelAngleHeight = (bWaterHitMaterial || bHitTextureFullRes) ? RenderView()->GetRenderResolution().y : pTarget->GetHeight();
	// End of Code Modification - RT Reflections Hit Texture Full Res
	const float pixelAngle = 2.0f * tanf(camera.GetFov() * 0.5f) / float(max(pixelAngleHeight, 1));
	// End of Code Modification - Water Reflections RT Hit Material

	static CCryNameR paramName0("SVO_BvhParams0");
	static CCryNameR paramName1("SVO_BvhParams1");
	static CCryNameR paramName2("SVO_BvhParams2");
	static CCryNameR paramName3("SVO_BvhParams3");
	// Code Modification - BVH Hit Indirect Cost: The unused trace parameter carries the quality setting to both backends.
	// Code Modification - BVH Secondary Hit Indirect: A global reduction takes priority over the secondary-only setting.
	const float reducedIndirectGather = e_svoTI_BVH_HitIndirectCones == 3 ? 1.0f : (e_svoTI_BVH_HitSecondaryIndirectCones == 3 ? 2.0f : 0.0f);
	// End of Code Modification - BVH Secondary Hit Indirect
	const Vec4 params0(max(e_svoTI_BVH_MaxDistRay, 0.0f), max(e_svoTI_BVH_MaxDistCam, 0.0f),
	                   clamp_tpl(GetBvhMinSmoothness(), 0.0f, 1.0f), reducedIndirectGather); // Code Modification - RT Reflections Lightweight Roughness Cut
	// End of Code Modification - BVH Hit Indirect Cost
	// w = divider of the trace resolution (1 / e_svoTI_BVH_ResScale); the compose pass upsamples when it is above 1.
	// Code Modification - Independent Indirect Lighting: The basic GI mode can trace triangles without a voxel radiance pool.
    // Code Modification - Probe GI: A pending field never falls back to voxel lighting in reflected hits.
    // Code Modification - SRC Reflection Field: the SRC cache takes the same reflection gain as the probe and Surfel fields.
    const float hitIndirect = probeGISelected ? (probeGIReflection || surfelReflection || srcReflection ? probeReflectionGain : 0.0f) // Code Modification - Surfel Reflection Field
        : (e_svoTI_IntegrationMode > 0 ? max(e_svoTI_BVH_HitIndirect, 0.0f) : 0.0f);
#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)
    // Code Modification - Surfel Reflection Field: grid placement of the summary (cascades centred on that camera). The
    // shader derives the cascade count from the summary size.
    if (surfelReflection)
        rp.SetConstant(CCryNameR("SurfelReflectionGrid"), Vec4(surfelGrid.camera[0], surfelGrid.camera[1], surfelGrid.camera[2], surfelGrid.cellSize));
    // End of Code Modification - Surfel Reflection Field
    // Code Modification - SRC Reflection Field: placement the cache keys were built with this frame.
    if (srcReflection)
    {
        rp.SetConstant(CCryNameR("SRCReflectionPlacement"), srcPlacement);
        rp.SetConstant(CCryNameR("SRCReflectionLod"), srcLod);
    }
    // End of Code Modification - SRC Reflection Field
    if (probeGIReflection)
    {
        auto& renderer = *m_probeGiHost->renderer;
        const auto& config = renderer.GetConfig();
        const auto& tuning = renderer.GetTuning();
        const uint32 capacity = config.gridResolution * config.gridResolution * config.gridResolution * config.clipmapCount;
        rp.SetConstant(CCryNameR("ProbeGIReflectionLayout"), Vec4(float(capacity), float(config.clipmapCount),
            float(config.irradianceResolution), float(config.occlusionResolution)));
        rp.SetConstant(CCryNameR("ProbeGIReflectionBias"), Vec4(tuning.normalBias, tuning.viewBias,
            tuning.visibilityFloor, tuning.minVariance));
        // Code Modification - Probe Local Lighting History: Match the epoch selected by the diffuse gather.
        // Code Modification - Probe Local Lighting Groups: Reflections use both current validity tokens.
        rp.SetConstant(CCryNameR("ProbeGIReflectionLighting"), Vec4(
            config.localHistoryGroups > 0 ? float(m_probeGiHost->localLightEpochs[0]) : 0.0f,
            config.localHistoryGroups > 1 ? float(m_probeGiHost->localLightEpochs[1]) : 0.0f,
            tuning.clipmapBlendCells, tuning.distanceBlend ? 1.0f : 0.0f)); // Code Modification - Probe Distance Transition
        // End of Code Modification - Probe Local Lighting Groups
    }
#endif
    // End of Code Modification - Probe GI
	const Vec4 params1(float(e_svoTI_BVH_Debug), e_svoTI_BVH_SunShadowRay ? 1.0f : 0.0f, hitIndirect, 1.0f / clamp_tpl(e_svoTI_BVH_ResScale, 0.25f, 1.0f));
	const Vec4 params2(float(pTarget->GetWidth()), float(pTarget->GetHeight()), 1.0f / float(pTarget->GetWidth()), 1.0f / float(pTarget->GetHeight()));
	// Code Modification - Ray Tracing Voxel Handoff: Keep the voxel base behind the trace's existing coverage fade.
	// A nearby miss covers the coarse voxel silhouette with sky or a valid screen trace.
	const bool legacyComposition = e_svoTI_ReflectionMethod < 0 || e_svoTI_LegacyReflectionComposition;
	const float voxelMissBlend = legacyComposition && !probeGISelected && !m_bTracingWaterReflection ? clamp_tpl(e_svoTI_BVH_VoxelFallback, 0.0f, 1.0f) : 0.0f; // Code Modification - Water Reflections: a water miss shows the sky
	const Vec4 params3(pixelAngle, float(gpu.atlasSize), float(clamp_tpl(e_svoTI_BVH_Samples, 1, 4)), voxelMissBlend);
	// End of Code Modification - Ray Tracing Voxel Handoff
	rp.SetConstantArray(paramName0, &params0, 1);
	rp.SetConstantArray(paramName1, &params1, 1);
	rp.SetConstantArray(paramName2, &params2, 1);
	rp.SetConstantArray(paramName3, &params3, 1);
	// Code Modification - Water Reflections: The water family settings replace the parts of the opaque reflection settings they own: no debug view,
	// the sun shadow ray of r_*Reflections_RT_Shadows, and the hit GI of r_*Reflections_RT_GI (0 none, 1 reduced gather,
	// 2 the full gather of the active GI). The plane constants exist only in the water techniques.
	if (m_bTracingWaterReflection)
	{
		const int waterGI = int(m_waterReflectionSettings.z);
		const Vec4 waterParams0(params0.x, params0.y, params0.z, waterGI == 1 ? 1.0f : params0.w);
		const Vec4 waterParams1(0.0f, m_waterReflectionSettings.w, waterGI > 0 ? hitIndirect : 0.0f, params1.w);
		rp.SetConstantArray(paramName0, &waterParams0, 1);
		rp.SetConstantArray(paramName1, &waterParams1, 1);
		rp.SetConstantArray(CCryNameR("SVO_WaterReflectionPlane"), &m_waterReflectionPlane, 1);
		rp.SetConstantArray(CCryNameR("SVO_WaterReflectionSettings"), &m_waterReflectionSettings, 1);
	}
	// End of Code Modification - Water Reflections
	// Code Modification - Water Reflections RT Shared: x = 1 while the water rays ride in the object ray buffers: the object ray generation writes them and the
	// object shading skips their pixels (only the passes that read or write the ray buffers); the water shading pass of
	// a shared family keeps only its own pixels (w = family). Always written, so a pass never keeps an older value.
	{
		Vec4 waterShared(0.0f, 0.0f, 0.0f, -1.0f);
		if (m_waterReflectionShared.bActive && !m_bTracingWaterVolume)
		{
			if (m_bTracingWaterReflection ? m_waterReflectionSharedFamily >= 0 : (bRayGen || pHardwareHit != nullptr))
				waterShared = Vec4(1.0f, m_waterReflectionShared.mask.y, m_waterReflectionShared.mask.z,
					m_bTracingWaterReflection ? float(m_waterReflectionSharedFamily) : -1.0f);
		}
		static CCryNameR waterSharedName("SVO_WaterShared");
		static CCryNameR waterSharedPlane0Name("SVO_WaterSharedPlane0");
		static CCryNameR waterSharedPlane1Name("SVO_WaterSharedPlane1");
		rp.SetConstantArray(waterSharedName, &waterShared, 1);
		rp.SetConstantArray(waterSharedPlane0Name, &m_waterReflectionShared.planes[eWaterReflection_Ocean], 1);
		rp.SetConstantArray(waterSharedPlane1Name, &m_waterReflectionShared.planes[eWaterReflection_WaterVolume], 1);
	}
	// End of Code Modification - Water Reflections RT Shared
	// Code Modification - BVH Traversal Bounds: The instance allocation includes room for streaming.
	static CCryNameR sceneCountsName("SVO_BvhSceneCounts");
	const Vec4 sceneCounts(float(gpu.numTlasNodes), gpu.pInstances ? float(gpu.pInstances->instances.Count()) : 0.0f,
	                       bHitReuseRays ? 1.0f : 0.0f, // Code Modification - RT Reflections Hit Reuse Rays: z was always 0 and no shader read it
	                       reuseRasterDiffuse ? 1.0f : 0.0f); // Code Modification - BVH Raster Diffuse
	rp.SetConstantArray(sceneCountsName, &sceneCounts, 1);
	// End of Code Modification - BVH Traversal Bounds
	// Code Modification - BVH Wide Nodes: Where the wide trees start; only the wide permutation declares this constant.
	if (wideNodesReady)
	{
		static CCryNameR wideNodesName("SVO_BvhWideNodes");
		const Vec4 wideNodes(float(gpu.wideBlasBase), float(gpu.wideTlasStart), float(gpu.wideTlasCount), 0.0f);
		rp.SetConstantArray(wideNodesName, &wideNodes, 1);
	}
	// End of Code Modification - BVH Wide Nodes
	// Code Modification - BVH Hit Indirect Cache: Only the cache permutation declares this constant.
	if (irradianceCacheReady)
	{
		static CCryNameR irradianceCacheName("SVO_BvhIrradianceCache");
		// Code Modification - BVH Hit Lighting Cache: w = 1 shows cache use, + 2 when the cells hold all the diffuse light of the hit.
		const Vec4 irradianceCache(max(e_svoTI_BVH_HitIndirectCacheCellSize, 0.01f), float(RenderView()->GetFrameId() & 0xFFFFFF),
		                           float(clamp_tpl(e_svoTI_BVH_HitIndirectCacheMaxAge, 0, 1024)),
		                           (e_svoTI_BVH_HitIndirectCacheDebug ? 1.0f : 0.0f) + (e_svoTI_BVH_HitLightingCache ? 2.0f : 0.0f));
		// End of Code Modification - BVH Hit Lighting Cache
		rp.SetConstantArray(irradianceCacheName, &irradianceCache, 1);
	}
	// End of Code Modification - BVH Hit Indirect Cache
	static CCryNameR paramName4("SVO_BvhParams4");
	// The same multiplier the lighting of the scene applies to the sun's highlight (time of day, "Sun specular multiplier").
	const float sunSpecularMultiplier = gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_SUN_SPECULAR_MULTIPLIER);
	// Code Modification - BVH Reflection Temporal History: Keep rays stable when there is no compatible history to filter them.
	// Code Modification - BVH Split Trace: The split software passes keep the software history and ray sequence.
	const bool bHardware = (bRayGen || pHardwareHit != nullptr) && !m_bBvhSoftwareSplitTrace;
	// End of Code Modification - BVH Split Trace
	// Code Modification - RT Reflections NRD Denoiser: NRD keeps its own history, so mode 3 varies the glossy rays every
	// frame; it needs the noisy, uncorrelated samples to converge.
	const bool bVaryRays = e_svoTI_BVH_Debug == 0 && (bRayGen || pSecondTarget)
		&& ((GetBvhReflectionDenoiser() == 2 && CanReuseBvhReflectionHistory(bHardware, pTarget->GetWidth(), pTarget->GetHeight()))
		    || UsesNrdReflectionDenoiser()
		    || UsesRayReconstructionReflections()); // Code Modification - RT Reflections Ray Reconstruction: RR accumulates its own history like NRD
	// End of Code Modification - RT Reflections NRD Denoiser
	const float samplePhase = bVaryRays
		? float((RenderView()->GetFrameId() & 63) + 1) : 0.0f;
	// Code Modification - BVH Reflection Temporal History: Only the temporal pass needs hit identity.
	// Code Modification - Water Reflections RT Hit Material: One mirror bounce for glossy water hits (smoothness 0.7 and up, see SvoBvhShadeHitLayer), so a wet or
	// polished surface seen in the water reflects what is around it. r_RT_Reflections_HitSpecular 0 turned it off for the
	// object reflections for their frame cost; a larger value still applies. Rough hits never trace it.
	const float hitSpecular = bWaterHitMaterial ? max(e_svoTI_BVH_HitSpecular, 1.0f) : max(e_svoTI_BVH_HitSpecular, 0.0f);
	// End of Code Modification - Water Reflections RT Hit Material
	const Vec4 params4(hitSpecular, max(sunSpecularMultiplier, 0.0f), samplePhase,
		GetBvhReflectionDenoiser() > 0 && pSecondTarget ? 1.0f : 0.0f); // Code Modification - RT Reflections NRD Denoiser: effective mode
	rp.SetConstantArray(paramName4, &params4, 1);
	// Code Modification - BVH Mirror Ray Density: Use the same parity for ray generation and shading.
	const bool bMirrorCheckerboard = e_svoTI_BVH_MirrorCheckerboard && GetBvhReflectionDenoiser() > 0 // Code Modification - RT Reflections NRD Denoiser: effective mode
		&& !e_svoTI_BVH_Debug && MirrorCheckerboardAllowed(); // Code Modification - RT Reflection Checkerboard Any Scale
	// Code Modification - BVH Roughness Ray Density: Zero extra coverage preserves the original sampling grid.
	// Code Modification - BVH Progressive Glossy Sampling: Start the sequence once the temporal pass can consume it.
	const float glossySampling = bVaryRays ? 2.0f : (GetBvhReflectionDenoiser() == 1 ? 1.0f : 0.0f); // Code Modification - RT Reflections NRD Denoiser: effective mode
	const Vec4 mirrorSampling(bMirrorCheckerboard ? float((RenderView()->GetFrameId() & 1) + 1) : 0.0f,
	                          bWriteReceiverKey ? 1.0f : 0.0f, // Code Modification - RT Reflections Receiver Key: y was always 0 here and only the reconstruction reads its own y
	                          1.0f - clamp_tpl(e_svoTI_BVH_RoughnessTraceReduction, 0.0f, 1.0f),
	                          glossySampling);
	// End of Code Modification - BVH Progressive Glossy Sampling
	// End of Code Modification - BVH Roughness Ray Density
	rp.SetConstantArray(CCryNameR("SVO_BvhMirrorSampling"), &mirrorSampling, 1);
	// End of Code Modification - BVH Mirror Ray Density
	// Code Modification - SVOGI Triangle Reflections Terrain: Mapping of the terrain base colour, from the snapshot.
	static CCryNameR paramNameTerrain("SVO_BvhTerrainParams");
	const Vec4 terrainParams = gpu.pInstances ? gpu.pInstances->terrainBaseTexGen : Vec4(0.0f, 0.0f, 0.0f, 0.0f);
	rp.SetConstantArray(paramNameTerrain, &terrainParams, 1);
	rp.SetConstantArray(CCryNameR("SVO_DistantTerrainColor"), &distantColor, 1);
	rp.SetConstantArray(CCryNameR("SVO_DistantTerrainHeight"), &distantHeight, 1);
	{
		// Code Modification - RT Reflection Distant Terrain Ceiling: x = highest terrain point, y = 1 when it is known.
		const Vec4 terrainCeiling(m_texInfo.terrainReflectionMaxHeight, m_texInfo.bTerrainReflectionMaxHeightValid && e_svoTI_BVH_DistantTerrainCeiling ? 1.0f : 0.0f, 0.0f, 0.0f);
		rp.SetConstantArray(CCryNameR("SVO_DistantTerrainCeiling"), &terrainCeiling, 1);
		// End of Code Modification - RT Reflection Distant Terrain Ceiling
	}
	// End of Code Modification - SVOGI Triangle Reflections Terrain
	// Code Modification - SVOGI Reflection Fog
	SetupReflectionFogConstants(rp, bReflectionFog);
	// End of Code Modification - SVOGI Reflection Fog
	// Code Modification - SVOGI Volumetric Cloud Shadows
	SetupVolumetricCloudShadowConstants(rp);
	// End of Code Modification - SVOGI Volumetric Cloud Shadows

	// Code Modification - Independent Indirect Lighting: Track the shade pass, excluding the hardware ray generator.
	const bool bExecuted = rp.Execute();
	if (!bRayGen)
		m_pPasses->bBvhDepthTraceDispatched = bExecuted && pScreenHistory && e_svoTI_BVH_Debug == 0;
	// Code Modification - RT Reflections Receiver Key: The key holds this view's depth and G-buffer for this frame.
	if (bWriteReceiverKey && bExecuted)
	{
		m_pPasses->pBvhReceiverKeyView = RenderView();
		m_pPasses->bvhReceiverKeyFrame = RenderView()->GetFrameId();
	}
	// End of Code Modification - RT Reflections Receiver Key
	if (!bExecuted && RenderView()->GetFrameId() % 120 == 0
		&& gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectionbackendlog"))
		CryLogAlways("SVO BVH pass did not execute: %s mode=%d color=%u normal=%u atlas=%d",
			szTechnique, e_svoTI_IntegrationMode, vp_RGB1.nTexId, vp_NORM.nTexId, gpu.atlases[0].pTexArray != nullptr);
	return bExecuted;
	// End of Code Modification - Independent Indirect Lighting
}

// Code Modification - BVH Reflection Stability: A failed trace can leave the target holding an older frame.
bool CSvoRenderer::BvhReflectionTracePass(CTexture* pMetadata)
{
	// Code Modification - BVH GPU Profiling: Compare the fused software trace and lighting with the DXR passes.
	PROFILE_LABEL_SCOPE("TI_BVH_SW_TRACE_SHADE");
	// Code Modification - BVH Split Trace: The fused pass stays the default and covers whatever the split cannot run.
	// The split shades one ray per pixel and has no node-visit count, so several samples and the debug views stay fused.
	if (e_svoTI_BVH_SplitTrace && e_svoTI_BVH_Debug == 0 && e_svoTI_BVH_Samples <= 1 && BvhReflectionSplitTracePasses(pMetadata))
		return true;
	// End of Code Modification - BVH Split Trace
	const char* technique = pMetadata ? "BvhReflectionTraceMetaPass" : "BvhReflectionTracePass";
	return BvhReflectionShadePass(m_pPasses->m_passBvhTrace, technique, m_pPasses->pRT_BVH_TRACE, pMetadata, nullptr, nullptr);
}
// End of Code Modification - BVH Reflection Stability

// Code Modification - BVH Hit Indirect Cache: Keep the buffer only while the option is on, and start empty for each scene
// layout and GI mode, so no cell carries light from a different level or lighting setup. Must match the shader's
// SVO_BVH_IRRADIANCE_CACHE_SIZE: four 32-bit words per cell (key, red and green, blue and sample count, frame).
// Code Modification - BVH Hit Indirect Cache Lifetime: Every pass that binds the cache keeps its compiled resource set,
// and that set holds the device UAV view of the buffer, not the CGpuBuffer. Release() and Create() keep the same CGpuBuffer
// object, so a pass that binds it again sees an unchanged binding and keeps drawing with the freed view (Direct3D 12 reads
// the descriptor of a destroyed resource). Passes that did not run this frame (the fused trace while the split passes run,
// or the other way round) are never revisited before the release. Dropping every holder first makes the next use build a
// new resource set from the live buffer.
void CSvoRenderer::DetachBvhIrradianceCache()
{
	if (!m_pPasses)
		return;
	for (CSvoFullscreenPass* pPass : { &m_pPasses->m_passBvhTrace, &m_pPasses->m_passBvhShadeHardware })
	{
		if (pPass->hasIrradianceCacheBinding)
		{
			pPass->ResetPrimitive();
			pPass->hasIrradianceCacheBinding = false;
		}
	}
}
// End of Code Modification - BVH Hit Indirect Cache Lifetime

bool CSvoRenderer::UpdateBvhIrradianceCache()
{
	static const uint32 cacheCells = 1u << 18;
	if (!e_svoTI_BVH_HitIndirectCache && !e_svoTI_BVH_HitLightingCache) // Code Modification - BVH Hit Lighting Cache
	{
		if (m_bvhIrradianceCacheReady)
		{
			DetachBvhIrradianceCache(); // Code Modification - BVH Hit Indirect Cache Lifetime
			m_bvhIrradianceCache.Release();
			m_bvhIrradianceCacheReady = false;
		}
		return false;
	}
	const int frame = RenderView()->GetFrameId();
	if (m_bvhIrradianceCacheReady && m_bvhIrradianceCacheFrame == frame)
		return true;
	// Code Modification - BVH Hit Lighting Cache: Cells of the two caches hold different quantities, so switching starts empty.
	// Code Modification - RT Reflections GI Switch History: r_GI 2 and the probe modes share an IntegrationMode, and cells filled from a
	// streaming tree are dark, so the probe field and tree readiness are part of the key too.
	const int cacheMode = (e_svoTI_IntegrationMode * 2 + (e_svoTI_BVH_HitLightingCache ? 1 : 0)) * 4
		+ (m_texInfo.pProbeGILights ? 2 : 0) + (m_texInfo.bSvoReady ? 1 : 0);
	// End of Code Modification - RT Reflections GI Switch History
	if (!m_bvhIrradianceCacheReady || m_bvhIrradianceCacheLayout != m_bvhGpu.layoutGeneration || m_bvhIrradianceCacheMode != cacheMode)
	// End of Code Modification - BVH Hit Lighting Cache
	{
		static const std::vector<uint32> zeros(cacheCells * 4, 0u);
		DetachBvhIrradianceCache(); // Code Modification - BVH Hit Indirect Cache Lifetime
		m_bvhIrradianceCache.Release();
		m_bvhIrradianceCache.Create(cacheCells * 4, sizeof(uint32), DXGI_FORMAT_UNKNOWN,
		                            CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS,
		                            zeros.data());
		m_bvhIrradianceCacheReady = m_bvhIrradianceCache.GetDevBuffer() != nullptr;
		m_bvhIrradianceCacheLayout = m_bvhGpu.layoutGeneration;
		m_bvhIrradianceCacheMode = cacheMode; // Code Modification - BVH Hit Lighting Cache
	}
	m_bvhIrradianceCacheFrame = frame;
	return m_bvhIrradianceCacheReady;
}
// End of Code Modification - BVH Hit Indirect Cache

// Code Modification - BVH Split Trace: The fused software pass carries the traversal stacks and the hit lighting in
// one shader, and the registers of the lighting code lower the occupancy of the search. These passes follow the
// hardware backend instead: the ray generation pass writes the rays, a search-only pass finds the hits, and the
// hardware backend's lighting pass shades them. The search pass reads the rays through the two hardware hit slots
// (t61 origin, t62 direction) and writes a negative sun visibility, so the lighting pass traces the sun shadow ray
// itself as the fused pass does. Returns false without side effects on the trace target when a pass cannot run yet.
bool CSvoRenderer::BvhReflectionSplitTracePasses(CTexture* pMetadata)
{
	CTexture* pTrace = m_pPasses->pRT_BVH_TRACE;
	const int width = pTrace->GetWidth();
	const int height = pTrace->GetHeight();
	// Full float precision: the lighting pass must rebuild the hit point of the search to the last bit.
	CheckCreateUpdateRT(m_pPasses->pRT_BVH_RAY_ORIGIN, width, height, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_RAY_ORIGIN");
	CheckCreateUpdateRT(m_pPasses->pRT_BVH_RAY_DIRECTION, width, height, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_RAY_DIRECTION");
	CheckCreateUpdateRT(m_pPasses->pRT_BVH_SW_HIT, width, height, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_SW_HIT");
	CheckCreateUpdateRT(m_pPasses->pRT_BVH_SW_IDS, width, height, eTF_R32G32F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_SW_IDS");
	CTexture* pOrigin = m_pPasses->pRT_BVH_RAY_ORIGIN;
	CTexture* pDirection = m_pPasses->pRT_BVH_RAY_DIRECTION;
	CTexture* pHit = m_pPasses->pRT_BVH_SW_HIT;
	CTexture* pIds = m_pPasses->pRT_BVH_SW_IDS;
	if (!CTexture::IsTextureExist(pOrigin) || !CTexture::IsTextureExist(pDirection) || !CTexture::IsTextureExist(pHit) || !CTexture::IsTextureExist(pIds))
		return false;

	m_bBvhSoftwareSplitTrace = true;
	bool bExecuted;
	{
		PROFILE_LABEL_SCOPE("TI_BVH_SW_RAYGEN");
		bExecuted = BvhReflectionShadePass(m_pPasses->m_passBvhRayGen, "BvhReflectionRayGenPass", pOrigin, pDirection, nullptr, nullptr, true);
	}
	if (bExecuted)
	{
		PROFILE_LABEL_SCOPE("TI_BVH_SW_SEARCH");
		bExecuted = BvhReflectionShadePass(m_pPasses->m_passBvhTraceRays, "BvhReflectionTraceRaysPass", pHit, pIds, pOrigin, pDirection);
	}
	// Code Modification - Water Reflections RT Shared: the water hits are in this search.
	if (bExecuted)
		RecordWaterReflectionSharedHits(pHit, pIds);
	// End of Code Modification - Water Reflections RT Shared
	if (bExecuted)
	{
		PROFILE_LABEL_SCOPE("TI_BVH_SW_HIT_LIGHTING");
		const char* technique = pMetadata ? "BvhReflectionShadeHardwareMetaPass" : "BvhReflectionShadeHardwarePass";
		bExecuted = BvhReflectionShadePass(m_pPasses->m_passBvhShadeHardware, technique, pTrace, pMetadata, pHit, pIds);
	}
	m_bBvhSoftwareSplitTrace = false;
	return bExecuted;
}
// End of Code Modification - BVH Split Trace

// Code Modification - RT Reflections Receiver Key: The key is valid only for the view and frame whose object ray generation
// wrote it, and only at its own size: a tap reads key texel (x, y) in place of the full resolution texel under the trace
// pixel centre (x + 0.5, y + 0.5) / size, which is the texel the ray generation copied for that pixel. The water volume
// trace runs the same passes on another surface and never reads it.
bool CSvoRenderer::BvhReceiverKeyUsable(const CTexture* pTrace) const
{
	const SSvoPrimitivePasses& passes = *m_pPasses;
	return e_svoTI_BVH_ReceiverKey != 0 && pTrace && !m_bTracingWaterVolume && !m_bTracingWaterReflection
		&& passes.pBvhReceiverKeyView == m_pRenderView && passes.bvhReceiverKeyFrame >= 0 && m_pRenderView
		&& passes.bvhReceiverKeyFrame == m_pRenderView->GetFrameId()
		&& CTexture::IsTextureExist(passes.pRT_BVH_RECEIVER_DEPTH) && CTexture::IsTextureExist(passes.pRT_BVH_RECEIVER_GBUFFER)
		&& passes.pRT_BVH_RECEIVER_DEPTH->GetWidth() == pTrace->GetWidth() && passes.pRT_BVH_RECEIVER_DEPTH->GetHeight() == pTrace->GetHeight();
}
// End of Code Modification - RT Reflections Receiver Key

// Code Modification - RT Reflections Shader Prewarm
void CSvoRenderer::NoteBvhReflectionTechnique(const char* szTechnique, uint64 rtFlags)
{
	if (!s_rtReflectionsShaderPrewarm || m_bTracingWaterVolume || RenderView()->IsRecursive())
		return;
	// Code Modification - Water Reflections RT Prewarm: The water passes are kept in their own list, so the prewarm can request
	// their other GI and hit map variants without mixing them into the opaque reflection's list.
	std::vector<SBvhPrewarmEntry>& usedTechniques = m_bTracingWaterReflection ? m_bvhWaterTechniques : m_bvhUsedTechniques;
	// End of Code Modification - Water Reflections RT Prewarm
	const CCryNameTSCRC technique(szTechnique);
	for (SBvhPrewarmEntry& entry : usedTechniques)
	{
		if (entry.technique == technique)
		{
			entry.rtFlags = rtFlags;
			return;
		}
	}
	usedTechniques.push_back({ technique, rtFlags }); // Code Modification - Water Reflections RT Prewarm
}

// Code Modification - RT Reflections Hit Maps Readiness: The same query the prewarm uses. It is a cache lookup once the
// permutation is compiled; until then it submits it to the background compiler, which is raised to 2 for the query because
// a synchronous compile here would stall the frame the readiness test exists to protect.
bool CSvoRenderer::IsBvhReflectionPermutationReady(const char* szTechnique, uint64 rtFlags)
{
	if (!m_pShader)
		return false;
	SDeviceObjectHelpers::THwShaderInfo shaders;
	bool bPending = false;
	const int prevAsyncCompiling = CRenderer::CV_r_shadersasynccompiling;
	if (prevAsyncCompiling <= 0)
		CRenderer::CV_r_shadersasynccompiling = 2;
	const EShaderStage stages = SDeviceObjectHelpers::GetShaderInstanceInfo(shaders, m_pShader, CCryNameTSCRC(szTechnique), rtFlags, 0, MDV_NONE, nullptr, false, &bPending);
	CRenderer::CV_r_shadersasynccompiling = prevAsyncCompiling;
	return (stages & EShaderStage_Pixel) != 0;
}
// End of Code Modification - RT Reflections Hit Maps Readiness

// Requests the shader instances a denoiser switch would need, without device objects: the PSOs are still created by the
// passes on the render thread when they first run, from the compiled shaders. Each request is a cache lookup once it is done.
// The list covers the technique pairs that depend on the mode (metadata or not, reconstructed compose or not) with the flags
// the running passes use, and the filter chain of modes 1 to 3. A flag change (fog, hit maps, GI selection) adds new entries.
void CSvoRenderer::UpdateBvhReflectionShaderPrewarm()
{
	if (!s_rtReflectionsShaderPrewarm || m_bTracingWaterVolume || RenderView()->IsRecursive() || !m_pShader || !m_bvhGpu.bReady)
	{
		if (!s_rtReflectionsShaderPrewarm && !m_bvhPrewarmDone.empty())
		{
			m_bvhPrewarmDone.clear();
			m_bvhPrewarmInFlight.clear(); // Code Modification - RT Reflections Shader Prewarm Queue
			m_bvhUsedTechniques.clear();
			m_bvhWaterTechniques.clear(); // Code Modification - Water Reflections RT Prewarm
			m_bvhPrewarmComplete = false;
		}
		return;
	}
	// The prewarm requests are always background compiles: a synchronous request would stall this frame, which is what the
	// prewarm avoids. The global setting is not a reliable guide here: passes that need synchronous compiles lower it for a
	// moment, and the DX11 launcher was seen keeping it at 0 although the configuration asks for 3. The compiler threads exist
	// whatever its value, so the requests below raise it to 2 (compile in the background, draw nothing while missing) and restore it.
	const int prevAsyncCompiling = CRenderer::CV_r_shadersasynccompiling;
	if (prevAsyncCompiling <= 0)
	{
		static bool s_bLogged = false;
		if (!s_bLogged)
		{
			s_bLogged = true;
			CryLogAlways("RT Reflections: shader prewarm found r_ShadersAsyncCompiling %d, its requests compile in the background anyway", prevAsyncCompiling);
		}
	}

	const auto counterpart = [](const CCryNameTSCRC& technique, CCryNameTSCRC& result)
	{
		static const CCryNameTSCRC pairs[][2] = {
			{ CCryNameTSCRC("BvhReflectionTracePass"), CCryNameTSCRC("BvhReflectionTraceMetaPass") },
			{ CCryNameTSCRC("BvhReflectionShadeHardwarePass"), CCryNameTSCRC("BvhReflectionShadeHardwareMetaPass") },
			{ CCryNameTSCRC("BvhReflectionComposePass"), CCryNameTSCRC("BvhReflectionComposeReconstructedPass") } };
		for (const auto& pair : pairs)
		{
			if (technique == pair[0] || technique == pair[1])
			{
				result = technique == pair[0] ? pair[1] : pair[0];
				return true;
			}
		}
		return false;
	};

	const uint64 baseFlags = GetRunTimeFlags(false, true, true);
	// Code Modification - RT Reflections Hit Maps Readiness: room for the hit material maps variants listed below.
	SBvhPrewarmEntry requests[128];
	// End of Code Modification - RT Reflections Hit Maps Readiness
	int requestCount = 0;
	// Each permutation is also requested with the environment cube bit flipped: switching r_GI between an integrating
	// system and the others toggles it, which made the first reflection frame after an r_GI switch compile synchronously.
	const uint64 environmentBit = g_HWSR_MaskBit[HWSR_SAMPLE1];
	const auto add = [&](const CCryNameTSCRC& technique, uint64 rtFlags)
	{
		for (const uint64 flags : { rtFlags, rtFlags ^ environmentBit })
		{
			const bool bListed = std::any_of(requests, requests + requestCount, [&](const SBvhPrewarmEntry& listed)
				{ return listed.technique == technique && listed.rtFlags == flags; });
			if (!bListed && requestCount < int(CRY_ARRAY_COUNT(requests)) && (flags == rtFlags || (rtFlags & ~environmentBit) != 0))
				requests[requestCount++] = { technique, flags };
		}
	};
	// Code Modification - RT Reflections Shader Prewarm Queue: The trace and shade permutations of the other diffuse GI systems
	// (r_GI) queue first, the Probe GI field lookup leading: they are the largest shaders (the DXR Probe GI shading took about
	// 150 s cold in the editor), and the compiler threads take requests in order. Every request is submitted within a few
	// frames, so the order only decides which compile finishes first.
	// The voxel GI hit uses neither bit; the triangle-only hit of GI off, Surfel GI, split cascades and Probe GI before its
	// field uses DEBUG3; the Probe GI field lookup uses DEBUG3 | ALPHABLEND.
	const uint64 triangleOnlyBit = g_HWSR_MaskBit[HWSR_DEBUG3];
	const uint64 probeFieldBit = g_HWSR_MaskBit[HWSR_ALPHABLEND];
	const uint64 hitMapsBit = g_HWSR_MaskBit[HWSR_DECAL_TEXGEN_2D]; // Code Modification - RT Reflections Hit Maps Readiness
	static const CCryNameTSCRC giVariantTechniques[] = { CCryNameTSCRC("BvhReflectionTracePass"), CCryNameTSCRC("BvhReflectionTraceMetaPass"),
		CCryNameTSCRC("BvhReflectionShadeHardwarePass"), CCryNameTSCRC("BvhReflectionShadeHardwareMetaPass") };
	// Code Modification - Instant Denoiser Switch: The other denoiser variant of the running passes compiles first.
	for (const SBvhPrewarmEntry& used : m_bvhUsedTechniques)
	{
		CCryNameTSCRC other;
		if (counterpart(used.technique, other))
			add(other, used.rtFlags);
	}
	// End of Code Modification - Instant Denoiser Switch
	const size_t usedCount = m_bvhUsedTechniques.size();
	for (const uint64 giBits : { triangleOnlyBit | probeFieldBit, triangleOnlyBit, uint64(0) })
	{
		for (size_t u = 0; u < usedCount; ++u)
		{
			const SBvhPrewarmEntry used = m_bvhUsedTechniques[u];
			if (std::find(std::begin(giVariantTechniques), std::end(giVariantTechniques), used.technique) == std::end(giVariantTechniques))
				continue;
			CCryNameTSCRC other;
			counterpart(used.technique, other);
			const uint64 flags = (used.rtFlags & ~(triangleOnlyBit | probeFieldBit)) | giBits;
			add(used.technique, flags);
			add(other, flags);
			// Code Modification - RT Reflections Hit Maps Readiness: The hit material maps finish uploading some seconds into the
			// level and add DECAL_TEXGEN_2D to these techniques. Requesting that variant too lets it compile in the background
			// from the level start, so the reflection gains the maps sooner; until then it keeps the variant without them.
			if (!(flags & hitMapsBit))
			{
				add(used.technique, flags | hitMapsBit);
				add(other, flags | hitMapsBit);
			}
			// End of Code Modification - RT Reflections Hit Maps Readiness
		}
	}
	// End of Code Modification - RT Reflections Shader Prewarm Queue
	// Code Modification - Instant Screen Depth Trace: The other depth trace state of the passes that light a hit.
	static const CCryNameTSCRC litTechniques[] = { CCryNameTSCRC("BvhReflectionTracePass"), CCryNameTSCRC("BvhReflectionShadeHardwarePass") };
	for (const SBvhPrewarmEntry& used : m_bvhUsedTechniques)
	{
		CCryNameTSCRC other;
		const bool lit = std::find(std::begin(litTechniques), std::end(litTechniques), used.technique) != std::end(litTechniques)
			|| (counterpart(used.technique, other) && std::find(std::begin(litTechniques), std::end(litTechniques), other) != std::end(litTechniques));
		if (lit)
			add(used.technique, used.rtFlags ^ g_HWSR_MaskBit[HWSR_BLEND_WITH_TERRAIN_COLOR]);
	}
	// End of Code Modification - Instant Screen Depth Trace
	// Code Modification - Water Reflections RT Prewarm: The water passes (their own ray generation and hit shading) were never
	// requested, so switching the water to Ray Trace compiled them only then, and the water showed only its probes for the whole
	// cold compile while the objects already had ray traced reflections. Their permutations follow the opaque passes: the same
	// runtime flags without the screen history bit (the water rays do not start on a screen surface). They queue after the
	// opaque requests, compile in the background only, and cost nothing per frame.
	{
		static const CCryNameTSCRC waterRayGen("WaterReflectionRayGenPass");
		static const CCryNameTSCRC waterShade("WaterReflectionShadePass");
		static const CCryNameTSCRC rayGen("BvhReflectionRayGenPass");
		static const CCryNameTSCRC shadingTechniques[] = { CCryNameTSCRC("BvhReflectionTracePass"), CCryNameTSCRC("BvhReflectionTraceMetaPass"),
			CCryNameTSCRC("BvhReflectionShadeHardwarePass"), CCryNameTSCRC("BvhReflectionShadeHardwareMetaPass"), CCryNameTSCRC("BvhReflectionShadeLightMetaPass") };
		const uint64 screenHistoryBit = g_HWSR_MaskBit[HWSR_BLEND_WITH_TERRAIN_COLOR];
		const auto addWaterShade = [&](uint64 flags)
		{
			for (const uint64 giBits : { uint64(0), triangleOnlyBit, triangleOnlyBit | probeFieldBit })
			{
				const uint64 variant = (flags & ~(triangleOnlyBit | probeFieldBit | screenHistoryBit)) | giBits;
				add(waterShade, variant);
				add(waterShade, variant | hitMapsBit);
			}
		};
		for (const SBvhPrewarmEntry& used : m_bvhWaterTechniques)
		{
			if (used.technique == waterShade)
				addWaterShade(used.rtFlags);
			else
				add(used.technique, used.rtFlags);
		}
		for (size_t u = 0; u < usedCount; ++u)
		{
			const SBvhPrewarmEntry used = m_bvhUsedTechniques[u];
			if (used.technique == rayGen)
				add(waterRayGen, used.rtFlags);
			else if (std::find(std::begin(shadingTechniques), std::end(shadingTechniques), used.technique) != std::end(shadingTechniques))
				addWaterShade(used.rtFlags);
		}
	}
	// End of Code Modification - Water Reflections RT Prewarm
	add(CCryNameTSCRC("BvhReflectionReconstructPass"), baseFlags);
	add(CCryNameTSCRC("BvhReflectionReconstructPass"), baseFlags | g_HWSR_MaskBit[HWSR_SAMPLE6]);
	add(CCryNameTSCRC("BvhReflectionReconstructLightPass"), baseFlags); // Code Modification - RT Reflections Lightweight Path
	add(CCryNameTSCRC("BvhReflectionTemporalPass"), baseFlags);
	add(CCryNameTSCRC("BvhReflectionRoughBlurPass"), 0);
	if (CReflectionDenoiserNRD::IsCompiledIn())
	{
		add(CCryNameTSCRC("BvhReflectionNrdPrepPass"), baseFlags);
		add(CCryNameTSCRC("BvhReflectionNrdResolvePass"), 0);
		add(CCryNameTSCRC("BvhReflectionNrdConfidencePass"), 0); // Code Modification - RT Reflection NRD Moving Hit History
	}
	// Code Modification - RT Reflections Shader Prewarm Queue: One request compiles at a time. A request still compiling stays
	// in flight and is polled instead of being requested again. Several large DXR permutations compiling together starved the
	// one the reflection itself needed (no reflection for minutes), so nothing new is submitted while the last frame's own
	// permutation is still compiling: the prewarm only uses the compiler while the reflection does not.
	const auto request = [&](const SBvhPrewarmEntry& entry)
	{
		SDeviceObjectHelpers::THwShaderInfo shaders;
		bool bPending = false;
		if (prevAsyncCompiling <= 0)
			CRenderer::CV_r_shadersasynccompiling = 2;
		const EShaderStage stages = SDeviceObjectHelpers::GetShaderInstanceInfo(shaders, m_pShader, entry.technique, entry.rtFlags, 0, MDV_NONE, nullptr, false, &bPending);
		CRenderer::CV_r_shadersasynccompiling = prevAsyncCompiling;
		// A technique that does not compile is also done: the pass reports it when it runs, as without the prewarm.
		return (stages & EShaderStage_Pixel) || !bPending;
	};
	const auto same = [](const SBvhPrewarmEntry& a, const SBvhPrewarmEntry& b) { return a.technique == b.technique && a.rtFlags == b.rtFlags; };
	int submitted = 0;
	int notSubmitted = 0;
	for (int i = 0; i < requestCount; ++i)
	{
		const SBvhPrewarmEntry& entry = requests[i];
		if (std::any_of(m_bvhPrewarmDone.begin(), m_bvhPrewarmDone.end(), [&](const SBvhPrewarmEntry& done) { return same(done, entry); })
		    || std::any_of(m_bvhPrewarmInFlight.begin(), m_bvhPrewarmInFlight.end(), [&](const SBvhPrewarmEntry& flight) { return same(flight, entry); }))
			continue;
		if (submitted >= 1 || !m_bvhPrewarmInFlight.empty() || m_bvhReflectionShaderWaiting)
		{
			++notSubmitted;
			continue;
		}
		++submitted;
		if (m_bvhPrewarmDone.empty() && m_bvhPrewarmInFlight.empty() && !m_bvhPrewarmComplete && m_bvhPrewarmStart.GetValue() == 0)
			m_bvhPrewarmStart = gEnv->pTimer->GetAsyncTime();
		m_bvhPrewarmComplete = false;
		if (request(entry))
			m_bvhPrewarmDone.push_back(entry);
		else
			m_bvhPrewarmInFlight.push_back(entry);
	}
	for (int polls = 0; polls < 4 && !m_bvhPrewarmInFlight.empty(); ++polls)
	{
		m_bvhPrewarmPollCursor %= m_bvhPrewarmInFlight.size();
		const SBvhPrewarmEntry entry = m_bvhPrewarmInFlight[m_bvhPrewarmPollCursor];
		if (request(entry))
		{
			m_bvhPrewarmDone.push_back(entry);
			m_bvhPrewarmInFlight.erase(m_bvhPrewarmInFlight.begin() + m_bvhPrewarmPollCursor);
		}
		else
			++m_bvhPrewarmPollCursor;
	}
	const int pending = notSubmitted + int(m_bvhPrewarmInFlight.size());
	// End of Code Modification - RT Reflections Shader Prewarm Queue
	if (pending == 0 && submitted == 0 && !m_bvhPrewarmComplete && !m_bvhPrewarmDone.empty())
	{
		m_bvhPrewarmComplete = true;
		CryLogAlways("RT Reflections: shader prewarm ready, %d permutations, %.0f ms", int(m_bvhPrewarmDone.size()),
		             (gEnv->pTimer->GetAsyncTime() - m_bvhPrewarmStart).GetMilliSeconds());
	}
}
// End of Code Modification - RT Reflections Shader Prewarm

// Code Modification - RT Reflections Hold: Keep the last composed triangle reflection while a new permutation compiles.
void CSvoRenderer::NoteBvhReflectionComposed(CRenderView* pRenderView)
{
	const CCamera& camera = pRenderView->GetCamera(CCamera::eEye_Left);
	m_bvhHoldCameraPos = camera.GetPosition();
	m_bvhHoldCameraDir = camera.GetViewdir();
	m_bvhHoldComposedTime = gEnv->pTimer->GetAsyncTime();
	m_bvhHoldTarget = m_pPasses->pRT_BVH_FIN_OUT.get();
	m_bvhHoldFrame = pRenderView->GetFrameId();
	if (m_bvhHolding)
	{
		m_bvhHolding = false;
		CryLogAlways("RT Reflections: hold ended, the reflection traces again");
	}
}

const char* CSvoRenderer::BvhReflectionHoldBlocker(CRenderView* pRenderView) const
{
	// The composed target is screen space: it stays right while the camera keeps its pose (the editor viewport, a player
	// standing still) and drifts once it moves, so small limits end the hold early rather than show a misplaced reflection.
	// The time limit covers the longest cold compile seen (about 150 s for the DXR Probe GI shading permutation).
	static const float maxMove = 0.1f;          // meters
	static const float minViewDot = 0.99985f;   // about 1 degree
	static const float maxHoldSeconds = 180.0f;
	const CCamera& camera = pRenderView->GetCamera(CCamera::eEye_Left);
	if (m_bvhHoldFrame < 0 || pRenderView->GetFrameId() - m_bvhHoldFrame > 2)
		return "no recent reflection";
	if (!m_pPasses->pRT_BVH_FIN_OUT || m_pPasses->pRT_BVH_FIN_OUT.get() != m_bvhHoldTarget)
		return "the reflection target changed";
	if (camera.GetPosition().GetDistance(m_bvhHoldCameraPos) > maxMove || camera.GetViewdir().Dot(m_bvhHoldCameraDir) < minViewDot)
		return "the camera moved";
	if ((gEnv->pTimer->GetAsyncTime() - m_bvhHoldComposedTime).GetSeconds() > maxHoldSeconds)
		return "the time limit passed";
	return nullptr;
}

bool CSvoRenderer::HoldBvhReflection(CRenderView* pRenderView)
{
	const int frame = pRenderView->GetFrameId();
	const char* reason = BvhReflectionHoldBlocker(pRenderView);
	if (!reason)
	{
		if (!m_bvhHolding)
		{
			m_bvhHolding = true;
			CryLogAlways("RT Reflections: holding the last reflection while its shaders compile");
		}
		m_bvhHoldFrame = frame;
		return true;
	}
	if (m_bvhHolding)
	{
		m_bvhHolding = false;
		CryLogAlways("RT Reflections: hold ended (%s), using the fallback reflection until the trace runs", reason);
	}
	m_bvhHoldFrame = -1;
	return false;
}
// End of Code Modification - RT Reflections Hold

void CSvoRenderer::BvhReflectionComposePass(CTexture* pReconstruction, CTexture* pVoxelBase)
{
	// Code Modification - BVH GPU Profiling: Attribute full-resolution composition independently of reconstruction.
	PROFILE_LABEL_SCOPE("TI_BVH_COMPOSE");
	CSvoFullscreenPass& rp = m_pPasses->m_passBvhCompose;
	// Code Modification - BVH Reflection Denoiser: Avoid running the legacy blur on reconstructed radiance.
	CTexture* pTrace = pReconstruction ? pReconstruction : m_pPasses->pRT_BVH_TRACE.get();
	// Code Modification - Independent Indirect Lighting: The standalone result carries reflection coverage in alpha.
	const uint64 standaloneFlag = pVoxelBase ? 0 : g_HWSR_MaskBit[HWSR_DECAL_TEXGEN_2D];
	// Code Modification - RT Reflections Shader Prewarm: Mode 0 composes the raw trace with the other technique, same flags.
	NoteBvhReflectionTechnique(pReconstruction ? "BvhReflectionComposeReconstructedPass" : "BvhReflectionComposePass", GetRunTimeFlags(false, true, true) | standaloneFlag);
	// End of Code Modification - RT Reflections Shader Prewarm
	rp.SetTechnique(m_pShader, pReconstruction ? "BvhReflectionComposeReconstructedPass" : "BvhReflectionComposePass",
	                GetRunTimeFlags(false, true, true) | standaloneFlag);
	// End of Code Modification - Independent Indirect Lighting
	// End of Code Modification - BVH Reflection Denoiser
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);
	rp.SetRenderTarget(0, m_pPasses->pRT_BVH_FIN_OUT);
	rp.SetRequireWorldPos(true);
	rp.SetRequirePerViewConstantBuffer(true);

	SetupGBufferTextures(rp);
	rp.SetTexture(59, pTrace);
	// Code Modification - Independent Indirect Lighting: Resource sets validate every bound slot, even if the selected shader omits it.
	rp.SetTexture(60, pVoxelBase ? pVoxelBase : CRendererResources::s_ptexBlack);
	SetupCommonSamplers(rp);

	rp.BeginConstantUpdate();
	SetupCommonConstants(nullptr, rp, m_pPasses->pRT_BVH_FIN_OUT); // Code Modification - Independent Indirect Lighting

	static CCryNameR paramName1("SVO_BvhParams1");
	static CCryNameR paramName2("SVO_BvhParams2");
	// Code Modification - RT Reflections Ray Reconstruction: y = 1 skips the residual filter of the reconstructed path.
	const Vec4 params1(float(e_svoTI_BVH_Debug), UsesRayReconstructionReflections() ? 1.0f : 0.0f,
	                   e_svoTI_BVH_SkipEmptyCompose ? 1.0f : 0.0f /* Code Modification - BVH Empty Pixel Skips */, 1.0f / clamp_tpl(e_svoTI_BVH_ResScale, 0.25f, 1.0f));
	// End of Code Modification - RT Reflections Ray Reconstruction
	const Vec4 params2(float(pTrace->GetWidth()), float(pTrace->GetHeight()), 1.0f / float(pTrace->GetWidth()), 1.0f / float(pTrace->GetHeight()));
	rp.SetConstantArray(paramName1, &params1, 1);
	rp.SetConstantArray(paramName2, &params2, 1);
	// Code Modification - RT Reflections Receiver Key: w = 1 reads the four tap depths and G-buffer values from the key
	// (t61, t62). The key is at the trace resolution of the ray generation, so a resolved target of another size skips it.
	{
		const bool bReceiverKey = BvhReceiverKeyUsable(pTrace);
		rp.SetTexture(61, bReceiverKey ? m_pPasses->pRT_BVH_RECEIVER_DEPTH.get() : CRendererResources::s_ptexBlack);
		rp.SetTexture(62, bReceiverKey ? m_pPasses->pRT_BVH_RECEIVER_GBUFFER.get() : CRendererResources::s_ptexBlack);
		static CCryNameR paramName3("SVO_BvhParams3");
		const Vec4 receiverKey(0.0f, 0.0f, 0.0f, bReceiverKey ? 1.0f : 0.0f);
		rp.SetConstantArray(paramName3, &receiverKey, 1);
	}
	// End of Code Modification - RT Reflections Receiver Key

	m_pPasses->bBvhSpecularReady = rp.Execute();
	m_pPasses->bBvhUsesProbeBase = !pVoxelBase; // Code Modification - Independent Indirect Lighting
	// Code Modification - Independent Indirect Lighting: Differentiate an inactive compositor from a failed trace.
	if (!m_pPasses->bBvhSpecularReady && RenderView()->GetFrameId() % 120 == 0
		&& gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectionbackendlog"))
		CryLogAlways("SVO BVH composition did not execute: voxelBase=%d reconstructed=%d", pVoxelBase != nullptr, pReconstruction != nullptr);
}
// End of Code Modification - SVOGI Triangle Reflections Passes

// Code Modification - RT Reflections Compose In Shading: The full resolution compose target is read by tiled shading
// (specular resolve 3) and by the forward shading of the main view (ForwardShading.cfi through TiledShading.cfi ApplyGI,
// texture slot 47). Only the first is moved into tiled shading, so the compose is skipped only when no forward reader
// is on screen. The other readers are covered by the conditions below: the reflected views of water and ocean get their
// own pipeline but take this target as well, so any water item keeps the compose; debug views and the voxel base use
// other permutations of the compose; at full trace resolution the compose runs its residual filter, which the shading
// side does not have. Particles do not shade through ApplyGI, so they do not count as readers.
bool CSvoRenderer::CanComposeBvhSpecularInShading(CTexture* pResolved, CTexture* pVoxelBase)
{
	if (!e_svoTI_BVH_ComposeInShading || !pResolved || pVoxelBase || e_svoTI_BVH_Debug != 0)
		return false;
	if (m_bTracingWaterVolume || !m_texInfo.bDiffuseGIOff)
		return false;
	CRenderView* pView = RenderView();
	if (!pView || pView->IsRecursive())
		return false;
	if (1.0f / clamp_tpl(e_svoTI_BVH_ResScale, 0.25f, 1.0f) <= 1.0f)
		return false;
	for (const ERenderListID list : { EFSLIST_FORWARD_OPAQUE, EFSLIST_FORWARD_OPAQUE_NEAREST, EFSLIST_WATER, EFSLIST_WATER_VOLUMES,
	                                  EFSLIST_AFTER_HDRPOSTPROCESS, EFSLIST_AFTER_POSTPROCESS })
	{
		if (pView->GetRenderItems(list).size() != 0)
			return false;
	}
	for (const ERenderListID list : { EFSLIST_TRANSP_BW, EFSLIST_TRANSP_AW, EFSLIST_TRANSP_NEAREST })
	{
		auto& items = pView->GetRenderItems(list);
		for (size_t i = 0, count = items.size(); i < count; ++i)
		{
			CRenderElement* pElem = items[i].pElem;
			if (!pElem || pElem->mfGetType() != eDATA_Particle)
				return false;
		}
	}
	return true;
}

CTexture* CSvoRenderer::GetSpecularComposeSource(Vec4& traceSize, Vec4& params)
{
	SSvoPrimitivePasses& passes = *m_pPasses;
	// The upsample replaces exactly the target GetSpecularFinRT hands out, resolved with specular resolve 3.
	if (!passes.bBvhComposePending || !passes.pBvhComposeSource || !passes.bBvhSpecularReady || passes.bScreenDepthSpecularReady
	    || GetSpecularFinRT() != passes.pRT_BVH_FIN_OUT.get() || GetIndependentSpecularResolve() != 3)
		return nullptr;
	traceSize = passes.bvhComposeTraceSize;
	params = passes.bvhComposeParams;
	return passes.pBvhComposeSource;
}

void CSvoRenderer::MarkSpecularComposedInShading()
{
	m_pPasses->bBvhComposePending = false;
	m_pPasses->bBvhComposedInShading = true;
}

void CSvoRenderer::ComposePendingBvhSpecular()
{
	SSvoPrimitivePasses& passes = *m_pPasses;
	if (!passes.bBvhComposePending)
		return;
	passes.bBvhComposePending = false;
	// The compose reads the view it was skipped for; a reflected view rendered in between may have replaced the current one.
	CRenderView* pPreviousView = m_pRenderView;
	if (passes.pBvhComposeView)
		m_pRenderView = passes.pBvhComposeView;
	BvhReflectionComposePass(passes.pBvhComposeSource, nullptr);
	if (passes.bBvhSpecularReady && s_rtReflectionsShaderPrewarm && passes.pBvhComposeView)
		NoteBvhReflectionComposed(passes.pBvhComposeView);
	m_pRenderView = pPreviousView;
}
// End of Code Modification - RT Reflections Compose In Shading

// Code Modification - SVOGI Triangle Reflections Hardware Backend (Code Modification - Ray Tracing File Layout: continued from D3D_SVO.cpp)
// Code Modification - DXR Warmup: Keep the active fallback until driver and shader preparation finish.
CSvoRenderer::EBvhHardwareResult CSvoRenderer::BvhReflectionHardwarePasses(CTexture* pMetadata) // Code Modification - Ray Tracing Warmup
{
#if (CRY_RENDERER_DIRECT3D >= 120)
	if (e_svoTI_BVH_Backend != 1 || !InitBvhHardware())
		return EBvhHardwareResult::Unavailable;
	if (m_bvhHardwareScene.IsPrebuildPending()) // Code Modification - DXR Warmup
		return EBvhHardwareResult::Pending;

	// Code Modification - BVH DXR Fallback Diagnostics: Attribute a fallback to the stage that failed.
	const auto reportFallback = [](const char* stage, bool& logged)
	{
		static const bool logBackend = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectionbackendlog") != nullptr;
		if (logBackend && !logged)
		{
			logged = true;
			CryLogAlways("SVO triangle reflections: DXR fallback at %s", stage);
		}
		return EBvhHardwareResult::Unavailable;
	};
	// End of Code Modification - BVH DXR Fallback Diagnostics

	CTexture* pTrace = m_pPasses->pRT_BVH_TRACE;
	const int width = pTrace->GetWidth();
	const int height = pTrace->GetHeight();

	// Full float precision: the hardware pass and the shading pass must agree on the ray to the last bit.
	CheckCreateUpdateRT(m_pPasses->pRT_BVH_RAY_ORIGIN, width, height, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_RAY_ORIGIN");
	CheckCreateUpdateRT(m_pPasses->pRT_BVH_RAY_DIRECTION, width, height, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_RAY_DIRECTION");

	// Written by the compute pass, so they need unordered access, which CheckCreateUpdateRT does not ask for.
	_smart_ptr<CTexture>* hitTargets[2] = { &m_pPasses->pRT_BVH_HIT, &m_pPasses->pRT_BVH_IDS };
	const ETEX_Format hitFormats[2] = { eTF_R32G32B32A32F, eTF_R32G32F };
	const char* hitNames[2] = { "SVO_BVH_HIT", "SVO_BVH_IDS" };
	for (int i = 0; i < 2; ++i)
	{
		_smart_ptr<CTexture>& pTarget = *hitTargets[i];
		if (!CTexture::IsTextureExist(pTarget) || pTarget->GetWidth() != width || pTarget->GetHeight() != height)
			pTarget = CTexture::GetOrCreateRenderTargetPtr(hitNames[i], width, height, Clr_Unknown, eTT_2D, FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_UNORDERED_ACCESS, hitFormats[i]);
	}

	if (!CTexture::IsTextureExist(m_pPasses->pRT_BVH_RAY_ORIGIN) || !CTexture::IsTextureExist(m_pPasses->pRT_BVH_RAY_DIRECTION)
	    || !CTexture::IsTextureExist(m_pPasses->pRT_BVH_HIT) || !CTexture::IsTextureExist(m_pPasses->pRT_BVH_IDS))
	{
		static bool logged = false;
		return reportFallback("ray target setup", logged);
	}

	// The sun is light 0 of the lights the voxel lighting uses when its radius says "directional" (the test the shaders
	// use too). Without a sun the shadow ray simply reports "lit".
	Vec3 vSunDirection(0.0f, 0.0f, 1.0f);
	if (m_arrLightsStatic.Count() && m_arrLightsStatic[0].vPosR.w > 2000.0f)
	{
		const Vec3 vCameraPos = RenderView()->GetCamera(CCamera::eEye_Left).GetPosition();
		vSunDirection = (Vec3(m_arrLightsStatic[0].vPosR.x, m_arrLightsStatic[0].vPosR.y, m_arrLightsStatic[0].vPosR.z) - vCameraPos).GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
	}

	// Code Modification - BVH DXR Fallback: A failed raygen must not dispatch against stale ray textures.
	// Code Modification - BVH GPU Profiling: Ray generation has a separate cost at full reflection resolution.
	{
		PROFILE_LABEL_SCOPE("TI_BVH_DXR_RAYGEN");
		const char* technique = "BvhReflectionRayGenPass";
		if (!BvhReflectionShadePass(m_pPasses->m_passBvhRayGen, technique, m_pPasses->pRT_BVH_RAY_ORIGIN, m_pPasses->pRT_BVH_RAY_DIRECTION, nullptr, nullptr, true))
		{
			if (m_pPasses->m_passBvhRayGen.HasPendingShaders()) // Code Modification - Ray Tracing Warmup
				return EBvhHardwareResult::Pending;
			static bool logged = false;
			return reportFallback(technique, logged);
		}
	}
	// End of Code Modification - BVH GPU Profiling
	// End of Code Modification - BVH DXR Fallback

	if (!BvhHardwareTrace(m_pPasses->pRT_BVH_RAY_ORIGIN, m_pPasses->pRT_BVH_RAY_DIRECTION, m_pPasses->pRT_BVH_HIT, m_pPasses->pRT_BVH_IDS, vSunDirection))
	{
		static bool logged = false;
		return reportFallback("native trace", logged);
	}
	RecordWaterReflectionSharedHits(m_pPasses->pRT_BVH_HIT, m_pPasses->pRT_BVH_IDS); // Code Modification - Water Reflections RT Shared: the water hits are in this search

	// Code Modification - BVH DXR Fallback: Publish hardware output only after its shading pass succeeds.
	// Code Modification - RT Reflections Lightweight Path: The compact hit lighting covers the case where it matches the full
	// one: diffuse GI off (no voxel or field lighting at the hit) and no mirror ray from the hit (HitSpecular 0). Any other
	// setting keeps the full shader.
	const bool bLightweightHit = e_svoTI_BVH_Lightweight && pMetadata && m_texInfo.bDiffuseGIOff && !m_texInfo.pTexTree
		&& e_svoTI_BVH_HitSpecular <= 0.0f && !m_bTracingWaterVolume;
	const char* technique = bLightweightHit ? "BvhReflectionShadeLightMetaPass"
		: (pMetadata ? "BvhReflectionShadeHardwareMetaPass" : "BvhReflectionShadeHardwarePass");
	// End of Code Modification - RT Reflections Lightweight Path
	// Code Modification - BVH GPU Profiling: Compare material and light evaluation with the traversal cost.
	{
		PROFILE_LABEL_SCOPE("TI_BVH_DXR_HIT_LIGHTING");
		if (!BvhReflectionShadePass(m_pPasses->m_passBvhShadeHardware, technique, pTrace, pMetadata, m_pPasses->pRT_BVH_HIT, m_pPasses->pRT_BVH_IDS))
		{
			if (m_pPasses->m_passBvhShadeHardware.HasPendingShaders()) // Code Modification - Ray Tracing Warmup
				return EBvhHardwareResult::Pending;
			static bool logged = false;
			return reportFallback(technique, logged);
		}
	}
	// End of Code Modification - BVH GPU Profiling

	static bool s_loggedHardwareTrace = false;
	if (!s_loggedHardwareTrace)
	{
		s_loggedHardwareTrace = true;
		CryLogAlways("SVO triangle reflections: DXR ray query pass active");
	}
	return EBvhHardwareResult::Rendered;
	// End of Code Modification - BVH DXR Fallback
#else
	// Code Modification - RT Reflection Backend Fallback Warning: Hardware ray queries need Direct3D 12. Report the
	// silent software substitution once, so a test does not attribute a software result to the hardware backend.
	static bool s_warnedSoftwareSubstitute = false;
	if (e_svoTI_BVH_Backend == 1 && !s_warnedSoftwareSubstitute)
	{
		s_warnedSoftwareSubstitute = true;
		CryWarning(VALIDATOR_MODULE_RENDERER, VALIDATOR_WARNING,
			"SVO triangle reflections: r_RT_Reflections_Backend 1 requires Direct3D 12 ray queries; using the software backend");
	}
	// End of Code Modification - RT Reflection Backend Fallback Warning
	return EBvhHardwareResult::Unavailable;
#endif
}
// End of Code Modification - SVOGI Triangle Reflections Hardware Backend

// Code Modification - RT Reflections Voxel Readiness: SVOGI (r_GI 1/2) is selected but the voxel tree is still streaming, as after
// a switch from a probe GI mode. The reflection then keeps its gain and lights hits like GI off (triangle-only permutation with
// the environment probe ambient) instead of returning black. Passes that cone trace the voxel specular keep the original gate:
// with a non zero gain they would trace the partial tree.
bool CSvoRenderer::IsBvhReflectionVoxelWarming() const
{
	return r_RT_Reflections_VoxelReadyIndependent && !m_bTracingWaterVolume && !m_texInfo.pProbeGILights && !m_texInfo.bDiffuseGIOff
		&& !m_texInfo.bSvoReady && e_svoTI_NumberOfBounces && IsBvhReflectionRequested() && !IsVoxelSpecularRequired();
}
// End of Code Modification - RT Reflections Voxel Readiness

// Code Modification - RT Reflections Lightweight Roughness Cut: The receiver limit shared by every reflection pass and the
// history check, so all of them agree on which surfaces trace.
float CSvoRenderer::GetBvhMinSmoothness() const
{
	return e_svoTI_BVH_Lightweight ? max(e_svoTI_BVH_MinSmoothness, e_svoTI_BVH_LightweightMinSmoothness) : e_svoTI_BVH_MinSmoothness;
}
// End of Code Modification - RT Reflections Lightweight Roughness Cut

// Code Modification - Ray Tracing File Layout: Closes the FEATURE_SVO_GI guard opened at the top of this file.
#endif
// End of Code Modification - Ray Tracing File Layout
