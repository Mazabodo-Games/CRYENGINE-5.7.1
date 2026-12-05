// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "TiledShading.h"

#include "D3DPostProcess.h"
#include "D3D_SVO.h"
#include "DeviceManager/DeviceObjectHelpers.h" // Code Modification - Instant Screen Space Reflections

#include "GraphicsPipeline/TiledLightVolumes.h"
#include "GraphicsPipeline/VolumetricClouds.h" // Code Modification - Live Sky Global Probe
#include "GraphicsPipeline/ScreenSpaceObscurance.h"
#include "GraphicsPipeline/OmniCamera.h"
#include "GraphicsPipeline/ClipVolumes.h"
#include "GraphicsPipeline/ScreenSpaceReflections.h" // Code Modification - RT Reflections Replace SSR

CTiledShadingStage::CTiledShadingStage(CGraphicsPipeline& graphicsPipeline)
	: CGraphicsPipelineStage(graphicsPipeline)
	, m_passCullingShading(&graphicsPipeline, CComputeRenderPass::eFlags_ReflectConstantBuffersFromShader)
	, m_passCopyDepth(&graphicsPipeline)
{
}

CTiledShadingStage::~CTiledShadingStage()
{
}

void CTiledShadingStage::Init()
{
	m_pPerViewConstantBuffer = gcpRendD3D->m_DevBufMan.CreateConstantBuffer(sizeof(HLSL_PerViewGlobalConstantBuffer));
	if (m_pPerViewConstantBuffer) m_pPerViewConstantBuffer->SetDebugName("TiledShadingStage Per-View CB");
}

void CTiledShadingStage::Execute()
{
	FUNCTION_PROFILER_RENDERER();
	PROFILE_LABEL_SCOPE("TILED_SHADING");

	auto* clipVolumes = m_graphicsPipeline.GetStage<CClipVolumesStage>();
	auto* tiledLights = m_graphicsPipeline.GetStage<CTiledLightVolumesStage>();
	auto* ssObscurance = m_graphicsPipeline.GetStage<CScreenSpaceObscuranceStage>();

#if (CRY_RENDERER_DIRECT3D >= 110) && (CRY_RENDERER_DIRECT3D < 120)
	// on dx11, some input resources might still be bound as render targets.
	// dx11 will then just ignore the bind call
	ClearDeviceOutputState();
#endif

	int screenWidth = GetViewport().width;
	int screenHeight = GetViewport().height;
	int gridWidth = screenWidth;
	int gridHeight = screenHeight;

	if (m_graphicsPipeline.GetVrProjectionManager()->IsMultiResEnabledStatic())
		m_graphicsPipeline.GetVrProjectionManager()->GetProjectionSize(screenWidth, screenHeight, gridWidth, gridHeight);

	bool bSeparateCullingPass = tiledLights->IsSeparateVolumeListGen();

	if (CRenderer::CV_r_DeferredShadingTiled == eDeferredMode_Disabled || CRenderer::CV_r_GraphicsPipelineMobile)
		return;

	uint64 rtFlags = 0;
	if (CRenderer::CV_r_DeferredShadingTiled > 1)   // Tiled deferred
		rtFlags |= g_HWSR_MaskBit[HWSR_SAMPLE0];
	if (CRenderer::CV_r_DeferredShadingTiledDebug == 2)  // Light coverage visualization
		rtFlags |= g_HWSR_MaskBit[HWSR_SAMPLE2];
	if (bSeparateCullingPass)
		rtFlags |= g_HWSR_MaskBit[HWSR_SAMPLE1];
	if (CScreenSpaceReflectionsStage::IsRequested()) // Code Modification - RT Reflections Replace SSR: same answer as the SSR stage
		rtFlags |= g_HWSR_MaskBit[HWSR_SAMPLE3];
	if (CRenderer::CV_r_DeferredShadingSSS)
		rtFlags |= g_HWSR_MaskBit[HWSR_SAMPLE4];

#if defined(FEATURE_SVO_GI)
	if (CSvoRenderer::GetInstance()->IsActive())
	{
		bool bSpecularTargetIsReady = false;
		int nModeGI = CSvoRenderer::GetInstance()->GetIntegratioMode(bSpecularTargetIsReady);
		// Code Modification - Independent Indirect Lighting: Specialize only when specular differs from legacy composition.
		if (CSvoRenderer::GetInstance()->GetIndependentSpecularResolve())
			rtFlags |= g_HWSR_MaskBit[HWSR_SAMPLE5];

		if (nModeGI == 0 && CSvoRenderer::GetInstance()->GetUseLightProbes())
		{
			// AO modulates diffuse and specular
			rtFlags |= g_HWSR_MaskBit[HWSR_CUBEMAP0];
		}
		else
		{
			// GI replaces diffuse
			rtFlags |= g_HWSR_MaskBit[HWSR_DECAL_TEXGEN_2D];

			// GI replaces specular
			if (bSpecularTargetIsReady)
				rtFlags |= g_HWSR_MaskBit[HWSR_CUBEMAP0];
		}
	}
#endif

	rtFlags |= m_graphicsPipeline.GetVrProjectionManager()->GetRTFlags();

	CTexture* texClipVolumeIndex = m_graphicsPipelineResources.m_pTexClipVolumes;
	CTexture* pTexCaustics = tiledLights->IsCausticsVisible() ? m_graphicsPipelineResources.m_pTexSceneTargetR11G11B10F[1] : CRendererResources::s_ptexBlack;
	CTexture* pTexAOColorBleed = ssObscurance->IsColorBleeding() ? m_graphicsPipelineResources.m_pTexAOColorBleed : CRendererResources::s_ptexBlack;
	CTexture* pTexBentNormals = ssObscurance->IsObscuring() ? m_graphicsPipelineResources.m_pTexSceneNormalsBent : CRendererResources::s_ptexMedian;

	CTexture* pTexGiDiff = CRendererResources::s_ptexBlack;
	CTexture* pTexGiSpec = CRendererResources::s_ptexBlack;

#if defined(FEATURE_SVO_GI)
	if (CSvoRenderer::GetInstance()->IsActive())
	{
		if (CSvoRenderer::GetInstance()->GetDiffuseFinRT(RenderView()))
			pTexGiDiff = (CTexture*)CSvoRenderer::GetInstance()->GetDiffuseFinRT(RenderView());
		if (CSvoRenderer::GetInstance()->GetSpecularFinRT())
			pTexGiSpec = (CTexture*)CSvoRenderer::GetInstance()->GetSpecularFinRT();
	}
#endif

	// Code Modification - RT Reflections Replace SSR: While the SSR-off permutation compiles, the fallback below may keep the
	// SSR one; the stage did not run, so that permutation then reads a transparent texture instead of a stale reflection.
	bool bSceneSsrRequested = false;
	// End of Code Modification - RT Reflections Replace SSR
	// Code Modification - Instant Screen Space Reflections: SSR selects its own permutation of this shader, which also
	// lights the scene. The other state is compiled in the background ahead of time, and while the wanted one is still
	// compiling the pass keeps the one that runs, so the toggle never stalls or drops the lighting. With SSR off the
	// reflection passes do not run at all.
	{
		static CCryNameTSCRC techVariant("TiledDeferredShading");
		const auto isReady = [](uint64 flags)
		{
			SDeviceObjectHelpers::THwShaderInfo shaders;
			bool bPending = false;
			const int prevAsyncCompiling = CRenderer::CV_r_shadersasynccompiling;
			if (prevAsyncCompiling <= 0)
				CRenderer::CV_r_shadersasynccompiling = 2;
			const EShaderStage stages = SDeviceObjectHelpers::GetShaderInstanceInfo(shaders, CShaderMan::s_shDeferredShading, techVariant, flags, 0, MDV_NONE, nullptr, true, &bPending);
			CRenderer::CV_r_shadersasynccompiling = prevAsyncCompiling;
			return (stages & EShaderStage_Compute) != 0;
		};
		const uint64 ssrBit = g_HWSR_MaskBit[HWSR_SAMPLE3];
		bSceneSsrRequested = (rtFlags & ssrBit) != 0; // Code Modification - RT Reflections Replace SSR
		static uint64 s_readyPair = ~uint64(0);
		if ((rtFlags | ssrBit) != s_readyPair)
		{
			const bool bWanted = isReady(rtFlags);
			const bool bOther = isReady(rtFlags ^ ssrBit);
			if (bWanted && bOther)
				s_readyPair = rtFlags | ssrBit;
			else if (!bWanted && bOther)
				rtFlags ^= ssrBit;
		}
	}
	// End of Code Modification - Instant Screen Space Reflections

#if defined(FEATURE_SVO_GI)
	// Code Modification - RT Reflections Compose In Shading: When the reflection compose was skipped for this pass, bind the
	// trace resolution result and select the permutation that upsamples it (HWSR_SAMPLE6). While that permutation compiles,
	// or when this pass cannot take it, the skipped compose runs now, before the full resolution target is bound.
	bool bComposeInShading = false;
	Vec4 composeTraceSize(0.0f, 0.0f, 0.0f, 0.0f);
	Vec4 composeParams(0.0f, 0.0f, 0.0f, 0.0f);
	if (CSvoRenderer::GetInstance()->IsActive())
	{
		CSvoRenderer* pSvo = CSvoRenderer::GetInstance();
		if (CTexture* pComposeSource = pSvo->GetSpecularComposeSource(composeTraceSize, composeParams))
		{
			const uint64 composeBit = g_HWSR_MaskBit[HWSR_SAMPLE6];
			const auto isComposeReady = [](uint64 flags)
			{
				static CCryNameTSCRC techTiledShading("TiledDeferredShading");
				SDeviceObjectHelpers::THwShaderInfo shaders;
				bool bPending = false;
				const int prevAsyncCompiling = CRenderer::CV_r_shadersasynccompiling;
				if (prevAsyncCompiling <= 0)
					CRenderer::CV_r_shadersasynccompiling = 2;
				const EShaderStage stages = SDeviceObjectHelpers::GetShaderInstanceInfo(shaders, CShaderMan::s_shDeferredShading, techTiledShading, flags, 0, MDV_NONE, nullptr, true, &bPending);
				CRenderer::CV_r_shadersasynccompiling = prevAsyncCompiling;
				return (stages & EShaderStage_Compute) != 0;
			};
			// The shader lookup runs again only when the flags change, as for the SSR pair above.
			static uint64 s_composeReadyFlags = ~uint64(0);
			const uint64 requiredBits = g_HWSR_MaskBit[HWSR_SAMPLE0] | g_HWSR_MaskBit[HWSR_SAMPLE5];
			bool bComposeReady = false;
			if ((rtFlags & requiredBits) == requiredBits && !m_graphicsPipeline.GetVrProjectionManager()->IsMultiResEnabledStatic()
			    && CTexture::IsTextureExist(pComposeSource))
			{
				bComposeReady = (rtFlags | composeBit) == s_composeReadyFlags || isComposeReady(rtFlags | composeBit);
				if (bComposeReady)
					s_composeReadyFlags = rtFlags | composeBit;
			}
			if (bComposeReady)
			{
				rtFlags |= composeBit;
				pTexGiSpec = pComposeSource;
				pSvo->MarkSpecularComposedInShading();
				bComposeInShading = true;
			}
			else
			{
				pSvo->ComposePendingBvhSpecular();
				pTexGiSpec = pSvo->GetSpecularFinRT() ? pSvo->GetSpecularFinRT() : CRendererResources::s_ptexBlack;
			}
		}
		// Code Modification - RT Reflections Compose In Shading Fallback: A compose skipped by the SVO stage is not handed
		// out when this pass would not resolve it with specular resolve 3 (another resolve this frame); the full resolution
		// target is then read as before, so the compose must run now or this pass reads last frame's content. No-op when
		// nothing is pending, so the value below is the one computed above.
		else
		{
			pSvo->ComposePendingBvhSpecular();
			pTexGiSpec = pSvo->GetSpecularFinRT() ? pSvo->GetSpecularFinRT() : CRendererResources::s_ptexBlack;
		}
		// End of Code Modification - RT Reflections Compose In Shading Fallback
	}
	// End of Code Modification - RT Reflections Compose In Shading
#endif

	CTexture* pTexSceneSsr = bSceneSsrRequested ? m_graphicsPipelineResources.m_pTexHDRTargetMaskedScaled[0][0] : CRendererResources::s_ptexBlackAlpha; // Code Modification - RT Reflections Replace SSR
	// Code Modification - Live Sky Global Probe: The filtered live sky replaces the global probe's specular when both exist.
	CTexture* pTexLiveSkyProbe = CRendererResources::s_ptexBlackCM;
	int liveSkyProbeIndex = -1;
	if (CTexture* pLive = m_graphicsPipeline.GetStage<CVolumetricCloudsStage>() ? m_graphicsPipeline.GetStage<CVolumetricCloudsStage>()->GetSvoLiveSkyProbeTexture() : nullptr)
	{
		liveSkyProbeIndex = tiledLights->GetGlobalProbeAtlasIndex();
		if (liveSkyProbeIndex >= 0)
			pTexLiveSkyProbe = pLive;
	}
	// End of Code Modification - Live Sky Global Probe
	if (m_passCullingShading.IsDirty(rtFlags, pTexCaustics->GetID(), pTexGiDiff->GetID(), pTexGiSpec->GetID(), pTexAOColorBleed->GetID(), pTexBentNormals->GetID(), pTexSceneSsr->GetID(), pTexLiveSkyProbe->GetID()))
	{
		static CCryNameTSCRC techTiledShading("TiledDeferredShading");
		m_passCullingShading.SetTechnique(CShaderMan::s_shDeferredShading, techTiledShading, rtFlags);

		m_passCullingShading.SetOutputUAV(0, tiledLights->GetTiledTranspLightMaskBuffer());
		m_passCullingShading.SetOutputUAV(1, m_graphicsPipelineResources.m_pTexHDRTarget);
		m_passCullingShading.SetOutputUAV(2, m_graphicsPipelineResources.m_pTexSceneTargetR11G11B10F[0]);

		m_passCullingShading.SetSampler(15, EDefaultSamplerStates::TrilinearClamp);
#if defined(FEATURE_SVO_GI)
		// Code Modification - RT Reflections Compose In Shading: The upsample reads texels the way the compose pass did, with a
		// point clamp sampler; only that permutation declares slot 13.
		if (bComposeInShading)
			m_passCullingShading.SetSampler(13, EDefaultSamplerStates::PointClamp);
		// End of Code Modification - RT Reflections Compose In Shading
#endif

		m_passCullingShading.SetTexture(0, m_graphicsPipelineResources.m_pTexLinearDepth);
		m_passCullingShading.SetTexture(1, m_graphicsPipelineResources.m_pTexSceneNormalsMap);
		m_passCullingShading.SetTexture(2, m_graphicsPipelineResources.m_pTexSceneSpecular);
		m_passCullingShading.SetTexture(3, m_graphicsPipelineResources.m_pTexSceneDiffuse);
		m_passCullingShading.SetTexture(4, m_graphicsPipelineResources.m_pTexShadowMask);
		m_passCullingShading.SetTexture(5, pTexBentNormals);
		m_passCullingShading.SetTexture(6, pTexSceneSsr); // Code Modification - RT Reflections Replace SSR
		m_passCullingShading.SetTexture(7, CRendererResources::s_ptexEnvironmentBRDF);
		m_passCullingShading.SetTexture(8, texClipVolumeIndex);
		m_passCullingShading.SetTexture(9, pTexAOColorBleed);
		m_passCullingShading.SetTexture(10, pTexGiDiff);
		m_passCullingShading.SetTexture(11, pTexGiSpec);
		m_passCullingShading.SetTexture(12, pTexCaustics);
// Code Modification - Overlay POM: Preserve directional height occlusion independently of material reflectance.
		m_passCullingShading.SetTexture(13, m_graphicsPipelineResources.m_pTexSceneSelfShadow ? m_graphicsPipelineResources.m_pTexSceneSelfShadow : CRendererResources::s_ptexBlack);
// End of Code Modification - Overlay POM
		
		m_passCullingShading.SetBuffer(16, bSeparateCullingPass ? tiledLights->GetTiledOpaqueLightMaskBuffer() : tiledLights->GetLightCullInfoBuffer());
		m_passCullingShading.SetBuffer(17, tiledLights->GetLightShadeInfoBuffer());
		m_passCullingShading.SetBuffer(18, clipVolumes->GetClipVolumeInfoBuffer());
		m_passCullingShading.SetTexture(19, tiledLights->GetSpecularProbeAtlas());
		m_passCullingShading.SetTexture(20, tiledLights->GetDiffuseProbeAtlas());
		m_passCullingShading.SetTexture(21, tiledLights->GetProjectedLightAtlas());

		m_passCullingShading.SetTexture(48, CRendererResources::s_ptexLTC1);
		m_passCullingShading.SetTexture(49, CRendererResources::s_ptexLTC2);
		m_passCullingShading.SetTexture(50, pTexLiveSkyProbe); // Code Modification - Live Sky Global Probe

		m_pTexGiDiff = pTexGiDiff;
		m_pTexGiSpec = pTexGiSpec;
	}

	SRenderViewport viewport(0, 0, screenWidth, screenHeight);
	SRenderViewInfo viewInfo[2];
	size_t viewInfoCount = m_graphicsPipeline.GenerateViewInfo(viewInfo);
	m_graphicsPipeline.GeneratePerViewConstantBuffer(viewInfo, viewInfoCount, m_pPerViewConstantBuffer, &viewport);
	m_passCullingShading.SetInlineConstantBuffer(eConstantBufferShaderSlot_PerView, m_pPerViewConstantBuffer);

	m_passCullingShading.BeginConstantUpdate();
	{
		const auto& projMatrix = viewInfo[0].projMatrix;
		static CCryNameR projParamsName("ProjParams");
		Vec4 projParams(projMatrix.m00, projMatrix.m11, projMatrix.m20, projMatrix.m21);
		m_passCullingShading.SetConstant(projParamsName, projParams);

		static CCryNameR screenSizeName("ScreenSize");
		float fScreenWidth = (float)screenWidth;
		float fScreenHeight = (float)screenHeight;
		Vec4 screenSize(fScreenWidth, fScreenHeight, 1.0f / fScreenWidth, 1.0f / fScreenHeight);
		m_passCullingShading.SetConstant(screenSizeName, screenSize);

		static CCryNameR worldViewPosName("WorldViewPos");
		Vec4 worldViewPosParam(viewInfo[0].cameraOrigin, 0);
		m_passCullingShading.SetConstant(worldViewPosName, worldViewPosParam);

		SD3DPostEffectsUtils::UpdateFrustumCorners(m_graphicsPipeline);
		static CCryNameR frustumTLName("FrustumTL");
		Vec4 frustumTL(SD3DPostEffectsUtils::m_vLT.x, SD3DPostEffectsUtils::m_vLT.y, SD3DPostEffectsUtils::m_vLT.z, 0);
		m_passCullingShading.SetConstant(frustumTLName, frustumTL);
		static CCryNameR frustumTRName("FrustumTR");
		Vec4 frustumTR(SD3DPostEffectsUtils::m_vRT.x, SD3DPostEffectsUtils::m_vRT.y, SD3DPostEffectsUtils::m_vRT.z, 0);
		m_passCullingShading.SetConstant(frustumTRName, frustumTR);
		static CCryNameR frustumBLName("FrustumBL");
		Vec4 frustumBL(SD3DPostEffectsUtils::m_vLB.x, SD3DPostEffectsUtils::m_vLB.y, SD3DPostEffectsUtils::m_vLB.z, 0);
		m_passCullingShading.SetConstant(frustumBLName, frustumBL);

		static CCryNameR sunDirName("SunDir");
		static CCryNameR sunColorName("SunColor");

		m_passCullingShading.SetConstant(sunDirName, Vec4(m_pRenderView->GetSunLightDirection(), TiledShading_SunDistance));
		m_passCullingShading.SetConstant(sunColorName, m_pRenderView->GetSunLightColor());

		static CCryNameR ssdoParamsName("SSDOParams");
		// Code Modification - Independent Screen AO: the renderer strengths in every GI mode; no GI mode scales or replaces them.
		const Vec4 ssdoParams(CRenderer::CV_r_ssdoAmountDirect, CRenderer::CV_r_ssdoAmountAmbient, CRenderer::CV_r_ssdoAmountReflection,
		                      clamp_tpl(CRendererCVars::CV_r_ssdoDirectLightAO, 0.0f, 1.0f)); // Code Modification - Screen AO Direct Light: w
		// End of Code Modification - Independent Screen AO
		// Code Modification - Probe GI Ambient Occlusion: Skip the AO strengths when the stage does not run.
		const Vec4 ssdoNullParams(0, 0, 0, 0);
		m_passCullingShading.SetConstant(ssdoParamsName, ssObscurance->IsObscuring() ? ssdoParams : ssdoNullParams);
		// End of Code Modification - Probe GI Ambient Occlusion
		// Code Modification - Live Sky Global Probe: x = atlas slot read from the live sky instead (-1 = none).
		static CCryNameR liveSkyProbeName("LiveSkyProbeParams");
		m_passCullingShading.SetConstant(liveSkyProbeName, Vec4(float(liveSkyProbeIndex), 0.0f, 0.0f, 0.0f));
		// End of Code Modification - Live Sky Global Probe
#if defined(FEATURE_SVO_GI)
		// Code Modification - RT Reflections Compose In Shading: The values the skipped compose pass would have used.
		if (bComposeInShading)
		{
			static CCryNameR composeTraceSizeName("GiSpecularFoldTraceSize");
			static CCryNameR composeParamsName("GiSpecularFoldParams");
			m_passCullingShading.SetConstant(composeTraceSizeName, composeTraceSize);
			m_passCullingShading.SetConstant(composeParamsName, composeParams);
		}
		// End of Code Modification - RT Reflections Compose In Shading
#endif
	}

	if (m_graphicsPipeline.GetVrProjectionManager()->IsMultiResEnabledStatic())
	{
		auto constantBuffer = m_graphicsPipeline.GetVrProjectionManager()->GetProjectionConstantBuffer(screenWidth, screenHeight);
		m_passCullingShading.SetInlineConstantBuffer(eConstantBufferShaderSlot_VrProjection, constantBuffer);
	}

	m_passCullingShading.SetDispatchSize(
		tiledLights->GetDispatchSizeX(),
		tiledLights->GetDispatchSizeY(),
		1);

	{
		PROFILE_LABEL_SCOPE("SHADING");
		// Prepare buffers and textures which have been used in the z-pass and post-processes for use in the compute queue
		// Reduce resource state switching by requesting the most inclusive resource state
		m_passCullingShading.PrepareResourcesForUse(GetDeviceObjectFactory().GetCoreCommandList());

		{
			const bool bAsynchronousCompute = CRenderer::CV_r_D3D12AsynchronousCompute & BIT((eStage_TiledShading - eStage_FIRST_ASYNC_COMPUTE)) ? true : false;
			SScopedComputeCommandList computeCommandList(bAsynchronousCompute);

			m_passCullingShading.Execute(computeCommandList, EShaderStage_All);

#if CRY_PLATFORM_DURANGO && (CRY_RENDERER_DIRECT3D >= 110) && (CRY_RENDERER_DIRECT3D < 120)
			// This is needed because of a bug in Durango D3D driver
			ID3DXboxPerformanceContext* const pPerformanceContext = GetDeviceObjectFactory().GetCoreCommandList().GetGraphicsInterface()->GetDX11CommandList()->GetD3D11PerformanceContext();
			pPerformanceContext->InsertWaitUntilIdle(0);
			pPerformanceContext->FlushGpuCacheRange(D3D11_FLUSH_TEXTURE_L2_WRITEBACK, 0, D3D11_FLUSH_GPU_CACHE_RANGE_ALL);
#endif
		}
	}

	tiledLights->NotifyCausticsInvisible();  // Reset flag
}
