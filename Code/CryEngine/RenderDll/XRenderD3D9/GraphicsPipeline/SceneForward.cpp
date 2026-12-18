// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "SceneForward.h"

#include "D3D_SVO.h"
#include "Common/ReverseDepth.h"
#include "Common/RendElements/Stars.h"

#include "GraphicsPipeline/Fog.h"
#include "GraphicsPipeline/VolumetricFog.h"
// Code Modification - Hair Cloud Shadows: Use the cloud volume produced by this forward view's pipeline.
#include "GraphicsPipeline/VolumetricClouds.h"
#include "GraphicsPipeline/TiledLightVolumes.h"
#include "GraphicsPipeline/ClipVolumes.h"
#include "GraphicsPipeline/TiledShading.h"
#include "GraphicsPipeline/ShadowMap.h"
// Code Modification - Forward Material Screen Space Reflections
#include "GraphicsPipeline/ScreenSpaceReflections.h"
// End of Code Modification - Forward Material Screen Space Reflections
#include "GraphicsPipeline/PlanarReflections/OceanPlanarReflections/OceanPlanarReflectionPass.h"
#include "GraphicsPipeline/PlanarReflections/OceanPlanarReflections/OceanPlanarReflectionFog.h"

struct SPerPassConstantBuffer
{
	CFogStage::SForwardParams                 cbFog;
	CVolumetricFogStage::SForwardParams       cbVoxelFog;
	CShadowUtils::SShadowCascadesSamplingInfo cbShadowSampling;
	CSceneForwardStage::SCloudShadingParams   cbClouds;
#if defined(FEATURE_SVO_GI)
	CSvoRenderer::SForwardParams              cbSVOGI;
#endif
	// Code Modification - Planar Reflection Forward Policy: Keep the C++ layout synchronized with CBPerPassForward in ForwardShading.cfi.
	CSceneForwardStage::SPlanarReflectionParams cbPlanarReflection;
	// End of Code Modification - Planar Reflection Forward Policy
};

CSceneForwardStage::CSceneForwardStage(CGraphicsPipeline& graphicsPipeline)
	: CGraphicsPipelineStage(graphicsPipeline)
	, m_opaquePassResources()
	, m_transparentPassResources()
	, m_eyeOverlayPassResources()
	, m_copySceneTargetBWPass(&graphicsPipeline)
	, m_copySceneTargetAWPass(&graphicsPipeline)
	, m_depthFixupPass(&graphicsPipeline)
	, m_depthCopyPass(&graphicsPipeline)
	, m_depthUpscalePass(&graphicsPipeline)
{}

void CSceneForwardStage::Init()
{
	// Create per-pass resources
#if RENDERER_ENABLE_FULL_PIPELINE
	m_pOpaquePassResourceSet      = GetDeviceObjectFactory().CreateResourceSet(CDeviceResourceSet::EFlags_ForceSetAllState);
	m_pTransparentPassResourceSet = GetDeviceObjectFactory().CreateResourceSet(CDeviceResourceSet::EFlags_ForceSetAllState);
	m_pEyeOverlayPassResourceSet  = GetDeviceObjectFactory().CreateResourceSet(CDeviceResourceSet::EFlags_ForceSetAllState);
#endif

#if RENDERER_ENABLE_MOBILE_PIPELINE
	m_pOpaquePassResourceSetMobile      = GetDeviceObjectFactory().CreateResourceSet(CDeviceResourceSet::EFlags_ForceSetAllState);
	m_pTransparentPassResourceSetMobile = GetDeviceObjectFactory().CreateResourceSet(CDeviceResourceSet::EFlags_ForceSetAllState);
#endif

	m_pPerPassCB = gcpRendD3D->m_DevBufMan.CreateConstantBuffer(sizeof(SPerPassConstantBuffer));
	CRY_VERIFY(UpdatePerPassResources(true));

#if RENDERER_ENABLE_FULL_PIPELINE
	// Create resource layout
	m_pOpaqueResourceLayout      = m_graphicsPipeline.CreateScenePassLayout(m_opaquePassResources);
	m_pTransparentResourceLayout = m_graphicsPipeline.CreateScenePassLayout(m_transparentPassResources);
	m_pEyeOverlayResourceLayout  = m_graphicsPipeline.CreateScenePassLayout(m_eyeOverlayPassResources);

	// Freeze resource-set layout (assert  will fire when violating the constraint)
	m_opaquePassResources     .AcceptChangedBindPoints();
	m_transparentPassResources.AcceptChangedBindPoints();
	m_eyeOverlayPassResources .AcceptChangedBindPoints();
#endif

#if RENDERER_ENABLE_MOBILE_PIPELINE
	// Opaque mobile forward scene pass
	m_pOpaqueResourceLayoutMobile      = m_graphicsPipeline.CreateScenePassLayout(m_opaquePassResourcesMobile);
	m_pTransparentResourceLayoutMobile = m_graphicsPipeline.CreateScenePassLayout(m_transparentPassResourcesMobile);

	// Freeze resource-set layout (assert  will fire when violating the constraint)
	m_opaquePassResourcesMobile.     AcceptChangedBindPoints();
	m_transparentPassResourcesMobile.AcceptChangedBindPoints();
#endif

	_smart_ptr<CTexture> pDummyDepthTexture;
	pDummyDepthTexture = CTexture::GetOrCreateTextureObject("SCENE_FORWARD_Z_DUMMY", 0, 0, 1,
	                                                        eTT_2D, 0, CRendererResources::GetDepthFormat());

	_smart_ptr<CTexture> pDummyColorTexture;
	pDummyColorTexture = CTexture::GetOrCreateTextureObject("SCENE_FORWARD_COLOR_DUMMY", 0, 0, 1,
	                                                        eTT_2D, 0, eTF_R8G8B8A8);

	_smart_ptr<CTexture> pDummyHDRTexture;
	pDummyHDRTexture = CTexture::GetOrCreateTextureObject("SCENE_FORWARD_HDR_DUMMY", 0, 0, 1,
	                                                      eTT_2D, 0, eTF_R11G11B10F);

	_smart_ptr<CTexture> pDummyDisplayTargetDestTexture;
	pDummyDisplayTargetDestTexture = CTexture::GetOrCreateTextureObject("SCENE_FORWARD_DISPLAY_DEST_DUMMY", 0, 0, 1,
	                                                                    eTT_2D, 0, CRendererResources::GetLDRFormat(true));

	m_forwardOpaquePass.SetLabel("OPAQUE");
	m_forwardOpaquePass.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth | CSceneRenderPass::ePassFlags_VrProjectionPass | CSceneRenderPass::ePassFlags_RenderNearest);
	m_forwardOpaquePass.SetPassResources(m_pOpaqueResourceLayout, m_pOpaquePassResourceSet);
	m_forwardOpaquePass.SetRenderTargets(pDummyDepthTexture, pDummyHDRTexture);

	m_forwardEyeOverlayPass.SetLabel("OVERLAYS");
	m_forwardEyeOverlayPass.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_forwardEyeOverlayPass.SetPassResources(m_pEyeOverlayResourceLayout, m_pEyeOverlayPassResourceSet);
	m_forwardEyeOverlayPass.SetRenderTargets(pDummyDepthTexture, pDummyColorTexture);

	m_forwardOverlayPass.SetLabel("OVERLAYS");
	m_forwardOverlayPass.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_forwardOverlayPass.SetPassResources(m_pOpaqueResourceLayout, m_pOpaquePassResourceSet);
	m_forwardOverlayPass.SetRenderTargets(pDummyDepthTexture, pDummyHDRTexture);

	m_forwardTransparentBWPass.SetLabel("TRANSPARENT_BW");
	m_forwardTransparentBWPass.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_forwardTransparentBWPass.SetPassResources(m_pTransparentResourceLayout, m_pTransparentPassResourceSet);
	m_forwardTransparentBWPass.SetRenderTargets(pDummyDepthTexture, pDummyHDRTexture);

	m_forwardTransparentAWPass.SetLabel("TRANSPARENT_AW");
	m_forwardTransparentAWPass.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth | CSceneRenderPass::ePassFlags_RenderNearest);
	m_forwardTransparentAWPass.SetPassResources(m_pTransparentResourceLayout, m_pTransparentPassResourceSet);
	m_forwardTransparentAWPass.SetRenderTargets(pDummyDepthTexture, pDummyHDRTexture);

	m_forwardTransparentLoResPass.SetLabel("TRANSPARENT_SUBRES");
	m_forwardTransparentLoResPass.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_forwardTransparentLoResPass.SetPassResources(m_pTransparentResourceLayout, m_pTransparentPassResourceSet);

	m_forwardHDRPass.SetLabel("FORWARD_AFTER_POSTFX_HDR");
	m_forwardHDRPass.SetFlags(CSceneRenderPass::ePassFlags_None);
	m_forwardHDRPass.SetPassResources(m_pTransparentResourceLayout, m_pTransparentPassResourceSet);
	m_forwardHDRPass.SetRenderTargets(pDummyDepthTexture, pDummyDisplayTargetDestTexture);

	m_forwardLDRPass.SetLabel("FORWARD_AFTER_POSTFX_LDR");
	m_forwardLDRPass.SetFlags(CSceneRenderPass::ePassFlags_None);
	m_forwardLDRPass.SetPassResources(m_pTransparentResourceLayout, m_pTransparentPassResourceSet);
	m_forwardLDRPass.SetRenderTargets(pDummyDepthTexture, pDummyDepthTexture);

#if RENDERER_ENABLE_MOBILE_PIPELINE
	m_forwardOpaquePassMobile.SetLabel("OPAQUE");
	m_forwardOpaquePassMobile.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth | CSceneRenderPass::ePassFlags_VrProjectionPass | CSceneRenderPass::ePassFlags_RenderNearest);
	m_forwardOpaquePassMobile.SetPassResources(m_pOpaqueResourceLayoutMobile, m_pOpaquePassResourceSetMobile);
	m_forwardOpaquePassMobile.SetRenderTargets(pDummyDepthTexture, pDummyHDRTexture);

	m_forwardOverlayPassMobile.SetLabel("OVERLAYS");
	m_forwardOverlayPassMobile.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth | CSceneRenderPass::ePassFlags_VrProjectionPass | CSceneRenderPass::ePassFlags_RenderNearest);
	m_forwardOverlayPassMobile.SetPassResources(m_pOpaqueResourceLayoutMobile, m_pOpaquePassResourceSetMobile);
	m_forwardOverlayPassMobile.SetRenderTargets(pDummyDepthTexture, pDummyHDRTexture);

	m_forwardTransparentPassMobile.SetLabel("TRANSPARENT");
	m_forwardTransparentPassMobile.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth | CSceneRenderPass::ePassFlags_RenderNearest);
	m_forwardTransparentPassMobile.SetPassResources(m_pTransparentResourceLayoutMobile, m_pTransparentPassResourceSetMobile);
	m_forwardTransparentPassMobile.SetRenderTargets(pDummyDepthTexture, pDummyHDRTexture);
#endif

#if RENDERER_ENABLE_FULL_PIPELINE
	m_forwardOpaqueRecursivePass.SetLabel("OPAQUE_RECURSIVE");
	m_forwardOpaqueRecursivePass.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_forwardOpaqueRecursivePass.SetPassResources(m_pOpaqueResourceLayout, m_pOpaquePassResourceSet);
	m_forwardOpaqueRecursivePass.SetRenderTargets(pDummyDepthTexture, pDummyHDRTexture);

	m_forwardOverlayRecursivePass.SetLabel("OVERLAY_RECURSIVE");
	m_forwardOverlayRecursivePass.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_forwardOverlayRecursivePass.SetPassResources(m_pOpaqueResourceLayout, m_pOpaquePassResourceSet);
	m_forwardOverlayRecursivePass.SetRenderTargets(pDummyDepthTexture, pDummyHDRTexture);

	m_forwardTransparentRecursivePass.SetLabel("TRANSPARENT_RECURSIVE");
	m_forwardTransparentRecursivePass.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_forwardTransparentRecursivePass.SetPassResources(m_pTransparentResourceLayout, m_pTransparentPassResourceSet);
	m_forwardTransparentRecursivePass.SetRenderTargets(pDummyDepthTexture, pDummyHDRTexture);
#endif
}

void CSceneForwardStage::Update()
{
	const CRenderView* pRenderView = RenderView();
	const SRenderViewport& viewport = pRenderView->GetViewport();

	EShaderRenderingFlags flags = (EShaderRenderingFlags)m_graphicsPipeline.GetRenderFlags();
	const bool isForwardMinimal = (flags & SHDF_FORWARD_MINIMAL) != 0;

	if (!isForwardMinimal)
	{
#if RENDERER_ENABLE_FULL_PIPELINE
		const CRenderOutput* pRenderOutput = pRenderView->GetRenderOutput();

		CTexture* pCTextureOut = pRenderOutput->GetColorTarget();
		CTexture* pZTextureOut = pRenderOutput->GetDepthTarget();
		CTexture* pDepthTexture = pRenderView->GetDepthTarget();

		// Opaque forward scene pass
		m_forwardOpaquePass.SetViewport(viewport);
		m_forwardOpaquePass.SetRenderTargets(
			// Depth
			pDepthTexture,
			// Color 0
			m_graphicsPipelineResources.m_pTexHDRTarget
			);

		// Overlay forward scene pass (2 channels)
		m_forwardEyeOverlayPass.SetViewport(viewport);
		m_forwardEyeOverlayPass.SetRenderTargets(
			// Depth
			pDepthTexture,
			// Color 0
			m_graphicsPipelineResources.m_pTexClipVolumes
			);

		m_forwardOverlayPass.SetViewport(viewport);
		m_forwardOverlayPass.SetRenderTargets(
			// Depth
			pDepthTexture,
			// Color 0
			m_graphicsPipelineResources.m_pTexHDRTarget
			);

		// Transparent forward scene passes
		m_forwardTransparentBWPass.SetViewport(viewport);
		m_forwardTransparentBWPass.SetRenderTargets(
			// Depth
			pDepthTexture,
			// Color 0
			m_graphicsPipelineResources.m_pTexHDRTarget
			);

		m_forwardTransparentAWPass.SetViewport(viewport);
		m_forwardTransparentAWPass.SetRenderTargets(
			// Depth
			pDepthTexture,
			// Color 0
			m_graphicsPipelineResources.m_pTexHDRTarget
			);

		m_forwardTransparentLoResPass.SetViewport(viewport);
		m_forwardTransparentLoResPass.SetRenderTargets(
			// Depth
			m_graphicsPipelineResources.m_pTexSceneDepthScaled[0],//[1]//[2]
			// Color 0
			m_graphicsPipelineResources.m_pTexHDRTargetScaled[0][0]//[1][0]//[2][0]
			);

		m_forwardHDRPass.SetViewport(viewport);
		m_forwardHDRPass.SetRenderTargets(
			// Depth
			pDepthTexture,
			// Color 0
			// TODO: CPostEffectContext::GetDstBackBufferTexture() pre-EnableAltBackBuffer()
			m_graphicsPipelineResources.m_pTexDisplayTargetDst
			);

		m_forwardLDRPass.SetViewport(viewport);
		m_forwardLDRPass.SetRenderTargets(
			// Depth
			pZTextureOut,
			// Color 0
			// TODO: CPostEffectContext::GetDstBackBufferTexture() post-EnableAltBackBuffer()
			pCTextureOut
			);
#endif

#if RENDERER_ENABLE_MOBILE_PIPELINE
		m_forwardOpaquePassMobile.SetViewport(viewport);
		m_forwardOpaquePassMobile.SetRenderTargets(
			// Depth
			pRenderView->GetDepthTarget(),
			// Color 0
			m_graphicsPipelineResources.m_pTexHDRTarget
			);

		m_forwardOverlayPassMobile.SetViewport(viewport);
		m_forwardOverlayPassMobile.SetRenderTargets(
			// Depth
			pRenderView->GetDepthTarget(),
			// Color 0
			m_graphicsPipelineResources.m_pTexHDRTarget
			);

		m_forwardTransparentPassMobile.SetViewport(viewport);
		m_forwardTransparentPassMobile.SetRenderTargets(
			// Depth
			pRenderView->GetDepthTarget(),
			// Color 0
			m_graphicsPipelineResources.m_pTexHDRTarget
			);
#endif
	}

#if RENDERER_ENABLE_FULL_PIPELINE
	// Recursive passes need to be updated in the non-recursive update as well because of PSO creation
	{
		CTexture* pDepthTexture = pRenderView->GetDepthTarget();
		CTexture* pColorTexture = pRenderView->GetColorTarget();

		// Opaque forward recursive scene pass
		m_forwardOpaqueRecursivePass.SetViewport(viewport);
		m_forwardOpaqueRecursivePass.SetRenderTargets(
			// Depth
			pDepthTexture,
			// Color 0
			pColorTexture
			);

		// Overlay forward recursive scene pass
		m_forwardOverlayRecursivePass.SetViewport(viewport);
		m_forwardOverlayRecursivePass.SetRenderTargets(
			// Depth
			pDepthTexture,
			// Color 0
			pColorTexture
			);

		m_forwardTransparentRecursivePass.SetViewport(viewport);
		m_forwardTransparentRecursivePass.SetRenderTargets(
			// Depth
			pDepthTexture,
			// Color 0
			pColorTexture
			);
	}
#endif

	// Information flow:
	//  CRendererResources::s_ptexHDRTarget ->                                PostFX HDR
	//  CRendererResources::s_ptexDisplayTarget ->       After PostFX HDR and PostFX LDR
	//  gcpRendD3D->GetCurrentTargetOutput()             After PostFX LDR

	if (!CRendererCVars::CV_r_HDRTexFormat && CTexture::IsTextureExist(m_graphicsPipelineResources.m_pTexLinearDepthFixup))
		CClearSurfacePass::Execute(m_graphicsPipelineResources.m_pTexLinearDepthFixup, Clr_Empty);
}

std::vector<CSceneForwardStage::ResourceSetToBuild> CSceneForwardStage::GetResourceSetsToBuild()
{
	return
	{
#if RENDERER_ENABLE_FULL_PIPELINE
		ResourceSetToBuild { m_opaquePassResources,            m_pOpaquePassResourceSet.get(),            eResSubset_General | eResSubset_TiledShadingOpaque | eResSubset_Particles },
		ResourceSetToBuild { m_transparentPassResources,       m_pTransparentPassResourceSet.get(),       eResSubset_General | eResSubset_TiledShadingTransparent | eResSubset_Particles | eResSubset_ForwardShadows },
		ResourceSetToBuild { m_eyeOverlayPassResources,	       m_pEyeOverlayPassResourceSet.get(),        eResSubset_General | eResSubset_EyeOverlay | eResSubset_Particles | eResSubset_ForwardShadows },
#endif

#if RENDERER_ENABLE_MOBILE_PIPELINE
		ResourceSetToBuild { m_opaquePassResourcesMobile,      m_pOpaquePassResourceSetMobile.get(),      eResSubset_General | eResSubset_Particles },
		ResourceSetToBuild { m_transparentPassResourcesMobile, m_pTransparentPassResourceSetMobile.get(), eResSubset_General | eResSubset_Particles },
#endif
	};
}

bool CSceneForwardStage::UpdatePerPassResourceSet()
{
	bool result = true;
	auto resourceSetsToBuild = GetResourceSetsToBuild();
	for (int i = 0; i < resourceSetsToBuild.size(); ++i)
		result &= resourceSetsToBuild[i].pResourceSet->Update(resourceSetsToBuild[i].resourceDesc);

	return result;
}

bool CSceneForwardStage::UpdateRenderPasses()
{
	EShaderRenderingFlags flags = (EShaderRenderingFlags)m_graphicsPipeline.GetRenderFlags();
	const bool isForwardMinimal = (flags & SHDF_FORWARD_MINIMAL) != 0;

	bool result = true;

	if (!isForwardMinimal)
	{
#if RENDERER_ENABLE_FULL_PIPELINE
		result &= m_forwardOpaquePass.UpdateDeviceRenderPass();
		result &= m_forwardEyeOverlayPass.UpdateDeviceRenderPass();
		result &= m_forwardOverlayPass.UpdateDeviceRenderPass();
		result &= m_forwardTransparentBWPass.UpdateDeviceRenderPass();
		result &= m_forwardTransparentAWPass.UpdateDeviceRenderPass();
		result &= m_forwardTransparentLoResPass.UpdateDeviceRenderPass();
		result &= m_forwardHDRPass.UpdateDeviceRenderPass();
		result &= m_forwardLDRPass.UpdateDeviceRenderPass();
#endif

#if RENDERER_ENABLE_MOBILE_PIPELINE
		result &= m_forwardOpaquePassMobile.UpdateDeviceRenderPass();
		result &= m_forwardOverlayPassMobile.UpdateDeviceRenderPass();
		result &= m_forwardTransparentPassMobile.UpdateDeviceRenderPass();
#endif
	}

#if RENDERER_ENABLE_FULL_PIPELINE
	// Recursive passes need to be updated in the non-recursive update as well because of PSO creation
	{
		result &= m_forwardOpaqueRecursivePass.UpdateDeviceRenderPass();
		result &= m_forwardOverlayRecursivePass.UpdateDeviceRenderPass();
		result &= m_forwardTransparentRecursivePass.UpdateDeviceRenderPass();
	}
#endif

	return result;
}

bool CSceneForwardStage::CreatePipelineState(const SGraphicsPipelineStateDescription& desc,
                                             CDeviceGraphicsPSOPtr& outPSO,
                                             EPass passId,
                                             const std::function<void(CDeviceGraphicsPSODesc& psoDesc, const SGraphicsPipelineStateDescription& desc)>& customState)
{
	CD3D9Renderer* pRenderer = gcpRendD3D;

	outPSO = nullptr;

	// Code Modification - Ocean Planar Reflection Exclusive Fog: These variants are compiled independently from transient CVar state and selected only while executing the tagged ocean view.
	const bool bPlanarVolumetricPass =
		passId == ePass_ForwardRecursivePlanarVolumetric ||
		passId == ePass_ForwardRecursivePlanarVolumetricForward;
	const bool bPlanarForwardVolumetricPass =
		passId == ePass_ForwardRecursivePlanarVolumetricForward;
	const bool bRecursive = passId == ePass_ForwardRecursive || bPlanarVolumetricPass;
	// End of Code Modification - Ocean Planar Reflection Exclusive Fog
	const bool bMobile    = (passId == ePass_ForwardMobile);

	const uint64 objectFlags = desc.objectFlags;
	CSceneRenderPass* pSceneRenderPass = 
		 bRecursive ? &m_forwardTransparentRecursivePass : 
		(bMobile    ? &m_forwardTransparentPassMobile    : 
			          &m_forwardTransparentBWPass);

	CDeviceGraphicsPSODesc psoDesc(nullptr, desc);

	if (bRecursive)
		psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_SECONDARY_VIEW];

	if (customState)
	{
		customState(psoDesc, desc);

		if (bRecursive)
		{
			// NOTE: Only CREParticle and CREFogVolume use custom-state.
			//       CREParticle is rendered for recursive pass without shadow and depth buffer access.
			//       CREFogVolume isn't rendered for recursive pass.
			psoDesc.m_ShaderFlags_RT &= ~(g_HWSR_MaskBit[HWSR_PARTICLE_SHADOW] | g_HWSR_MaskBit[HWSR_SOFT_PARTICLE]);

			// Code Modification - Ocean Planar Reflection Exclusive Fog: Late/custom recursive draws always need the reflection-local volume after the opaque fullscreen composition point.
			if (bPlanarVolumetricPass)
			{
				psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_FOG] | g_HWSR_MaskBit[HWSR_VOLUMETRIC_FOG];
			}
			else
			{
				psoDesc.m_ShaderFlags_RT &= ~g_HWSR_MaskBit[HWSR_VOLUMETRIC_FOG];
			}
			// End of Code Modification - Ocean Planar Reflection Exclusive Fog
		}
	}
	else
	{
		CShader* const pShader = static_cast<CShader*>(desc.shaderItem.m_pShader);
		const int32 shaderFlags = pShader->GetFlags();
		const int32 shaderFlags2 = pShader->GetFlags2();
		const bool bOverlay = (objectFlags & (FOB_TERRAIN_LAYER | FOB_DECAL)) || (shaderFlags & EF_DECAL);
		const bool bHair = (shaderFlags2 & EF2_HAIR) != 0;
		const bool bEyeOverlay = (shaderFlags2 & EF2_EYE_OVERLAY) != 0;
		const bool bAfterHDRPostProcess = (shaderFlags2 & EF2_AFTERHDRPOSTPROCESS) != 0;
		const bool bAfterLDRPostProcess = (shaderFlags2 & EF2_AFTERPOSTPROCESS) != 0;
		const bool bEmissive = (desc.shaderItem.m_pShaderResources && desc.shaderItem.m_pShaderResources->IsEmissive());
		// Code Modification - Complete Planar Reflection Opaque Classification: Deferred-compatible materials remain in EFSLIST_GENERAL, so planar recursive PSOs must promote them into the lit opaque pass instead of treating them as transparent fallback geometry.
		const bool bPlanarRecursive = bRecursive &&
			(m_graphicsPipeline.GetPipelineDescription().shaderFlags & SHDF_PLANAR_REFLECTION) != 0;
		const bool bSupportsDeferred = (shaderFlags & EF_SUPPORTSDEFERREDSHADING_FULL) != 0;
		const bool bTerrainShader = pShader->GetShaderType() == eST_Terrain;
		const bool bForceOpaqueTerrainRecursive = bPlanarRecursive && bTerrainShader && !(objectFlags & FOB_TERRAIN_LAYER);
		const bool bAlphaBlended = !bForceOpaqueTerrainRecursive &&
			desc.shaderItem.m_pShaderResources && desc.shaderItem.m_pShaderResources->IsTransparent();
		// Code Modification - Planar Reflection Refractive Materials: Refractive shaders (glass) read the scene target and the
		// forward sun cascades, which only the transparent resource set carries. Promoted into the opaque pass, their
		// pipeline states do not match the opaque set and DX12 rejects them, so they keep the transparent recursive pass.
		const bool bRefractive = (shaderFlags & (EF_REFRACTIVE | EF_FORCEREFRACTIONUPDATE)) != 0;
		// End of Code Modification - Planar Reflection Refractive Materials
		const bool bForceOpaquePlanarRecursive = bPlanarRecursive && !bAlphaBlended && !bOverlay &&
			!bHair && !bEyeOverlay && !bAfterHDRPostProcess && !bAfterLDRPostProcess && !bEmissive &&
			!bRefractive; // Code Modification - Planar Reflection Refractive Materials
		const bool bOpaquePass = !bAlphaBlended &&
			(bSupportsDeferred || (desc.shaderItem.m_nPreprocessFlags & FB_TILED_FORWARD) ||
			 bForceOpaqueTerrainRecursive || bForceOpaquePlanarRecursive);
		// End of Code Modification - Complete Planar Reflection Opaque Classification
		const bool bZ = !!(desc.shaderItem.m_nPreprocessFlags & FB_Z);

#if !RENDERER_ENABLE_FULL_PIPELINE
		// HACK: only opaque forward is supported on mobile currently
		if (!(bOpaquePass && passId == ePass_ForwardMobile))
			return true;
#endif

		if (!CSceneRenderPass::FillCommonScenePassStates(desc, psoDesc, m_graphicsPipeline.GetVrProjectionManager()))
			return true;

		if (bRecursive)
		{
			// Code Modification - Ocean Planar Reflection Exclusive Fog: Mode 1 applies voxel fog in every forward receiver. Modes 0 and 2 omit fog only from opaque/terrain/decal receivers covered by the fullscreen pass; transparent geometry still samples the local volume once at its own depth.
			psoDesc.m_ShaderFlags_RT &= ~g_HWSR_MaskBit[HWSR_VOLUMETRIC_FOG];
			const bool bFullscreenVolumetricFogReceiver =
				bPlanarVolumetricPass && !bPlanarForwardVolumetricPass &&
				(bOpaquePass || bOverlay || bEyeOverlay);
			if (bFullscreenVolumetricFogReceiver)
			{
				psoDesc.m_ShaderFlags_RT &= ~g_HWSR_MaskBit[HWSR_FOG];
			}
			else if (!(objectFlags & FOB_NO_FOG) || bPlanarVolumetricPass)
			{
				psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_FOG];
				if (bPlanarVolumetricPass)
					psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_VOLUMETRIC_FOG];
			}
			// End of Code Modification - Ocean Planar Reflection Exclusive Fog

			if (bOpaquePass)
			{
				// Code Modification - Complete Planar Reflection Lighting: Recursive opaque materials need the tiled-forward permutation and terrain needs an explicit opaque depth-writing state.
				if (bPlanarRecursive && CRenderer::CV_r_DeferredShadingTiled > CTiledShadingStage::eDeferredMode_Off)
					psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_TILED_SHADING];

				if (bForceOpaqueTerrainRecursive)
				{
					psoDesc.m_RenderState &= ~(GS_BLEND_MASK | GS_ALPHATEST);
					psoDesc.m_RenderState |= GS_DEPTHWRITE | GS_DEPTHFUNC_LEQUAL;
					psoDesc.m_ShaderFlags_RT &= ~(g_HWSR_MaskBit[HWSR_ALPHABLEND] | g_HWSR_MaskBit[HWSR_ALPHATEST]);
				}
				// End of Code Modification - Complete Planar Reflection Lighting
				pSceneRenderPass = &m_forwardOpaqueRecursivePass;
			}

			if (bOverlay)
				pSceneRenderPass = &m_forwardOverlayRecursivePass;
		}
		else if (bOpaquePass)
		{
			// Disable alpha testing/depth writes if object renders using a z-prepass and requested technique is not z prepass
			if (passId == ePass_ForwardPrepassed)
			{
				if (CRenderer::CV_r_DeferredShadingTiled > CTiledShadingStage::eDeferredMode_Off)
					psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_TILED_SHADING];

				psoDesc.m_RenderState &= ~(GS_STENCIL | GS_DEPTHWRITE | GS_DEPTHFUNC_MASK | GS_ALPHATEST);
				psoDesc.m_RenderState |= GS_DEPTHFUNC_EQUAL;
				psoDesc.m_ShaderFlags_RT &= ~(g_HWSR_MaskBit[HWSR_ALPHATEST] | g_HWSR_MaskBit[HWSR_DISSOLVE]);

				pSceneRenderPass = &m_forwardOpaquePass;
			}
			else if (passId == ePass_Forward)
			{
				if (CRenderer::CV_r_DeferredShadingTiled > CTiledShadingStage::eDeferredMode_Off)
					psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_TILED_SHADING];

				pSceneRenderPass = &m_forwardOpaquePass;
			}
			else if (passId == ePass_ForwardMobile)
			{
				pSceneRenderPass = &m_forwardOpaquePassMobile;
			}
		}
		else
		{
			if (!bOverlay && !(objectFlags & FOB_NO_FOG))
			{
				psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_FOG];

				// volumetric fog supports only general pass currently.
				EShaderRenderingFlags shaderRenderingFlags = (EShaderRenderingFlags)m_graphicsPipeline.GetPipelineDescription().shaderFlags;
				
				if (pRenderer->m_bVolumetricFogEnabled && 
					m_graphicsPipeline.GetStage<CVolumetricFogStage>() &&
					m_graphicsPipeline.GetStage<CVolumetricFogStage>()->IsStageActive(shaderRenderingFlags))
				{
					psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_VOLUMETRIC_FOG];
				}
			}

			if (CRenderer::CV_r_DeferredShadingTiled > CTiledShadingStage::eDeferredMode_Off)
				psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_TILED_SHADING];
		}

		if (bRecursive && (m_graphicsPipeline.GetPipelineDescription().shaderFlags & SHDF_FORWARD_MINIMAL) && 
			(bHair || bAfterHDRPostProcess || bAfterLDRPostProcess || bEyeOverlay))
		{
			// recursive-minimum pass doesn't support EF2_HAIR and EF2_AFTERHDRPOSTPROCESS/EF2_AFTERPOSTPROCESS.
			return true;
		}
		else if (bHair)
		{
			psoDesc.m_ShaderFlags_RT &= ~(g_HWSR_MaskBit[HWSR_TILED_SHADING] | g_HWSR_MaskBit[HWSR_QUALITY1]);
			if (CRenderer::CV_r_DeferredShadingTiled > CTiledShadingStage::eDeferredMode_Off &&
				CRenderer::CV_r_DeferredShadingTiledHairQuality > 0)
			{
				psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_TILED_SHADING];

				if (CRenderer::CV_r_DeferredShadingTiledHairQuality > 1)
					psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_QUALITY1];
			}

			psoDesc.m_RenderState = (psoDesc.m_RenderState & ~(GS_BLEND_MASK | GS_DEPTHWRITE | GS_DEPTHFUNC_MASK | GS_STENCIL));
			if ((shaderFlags2 & EF2_DEPTH_FIXUP) && CRendererCVars::CV_r_HDRTexFormat)  // Thin hair feature enabled
			{
				psoDesc.m_RenderState |= GS_DEPTHFUNC_LEQUAL;
				psoDesc.m_RenderState |= GS_BLEND(BS_SRC1_ALPHA, BS_INV_SRC1_ALPHA, BS_OP_ADD, BS_ONE, BS_ONE, BS_OP_MIN);
			}
			// Code Modification - Hair Blended GBuffer: Only solid strands write depth, so an equal test would drop every blended
			// strand when the HDR target has no alpha channel. Blend with the same opacity and skip the missing channel.
			else if (shaderFlags2 & EF2_DEPTH_FIXUP)
			{
				psoDesc.m_RenderState |= GS_DEPTHFUNC_LEQUAL | GS_NOCOLMASK_A;
				psoDesc.m_RenderState |= GS_BLEND(BS_SRC1_ALPHA, BS_INV_SRC1_ALPHA, BS_OP_ADD, BS_ONE, BS_ONE, BS_OP_MIN);
			}
			// End of Code Modification - Hair Blended GBuffer
			else
			{
				psoDesc.m_RenderState |= GS_DEPTHFUNC_EQUAL;
			}

			if ((shaderFlags2 & EF2_DEPTH_FIXUP) && !CRendererCVars::CV_r_HDRTexFormat)
				psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_SAMPLE1];

			pSceneRenderPass = &m_forwardTransparentBWPass;
		}
		else if (bAlphaBlended || bOverlay || (bEmissive && bZ))
		{
			if (!bAlphaBlended && bEmissive)
			{
				// Handle emissive materials
				psoDesc.m_RenderState = (psoDesc.m_RenderState & ~(GS_BLEND_MASK | GS_DEPTHWRITE | GS_DEPTHFUNC_MASK | GS_STENCIL));
				psoDesc.m_RenderState |= GS_DEPTHFUNC_LEQUAL;
				if (!bRecursive)
					psoDesc.m_RenderState |= GS_BLSRC_ONE | GS_BLDST_ONE | GS_NOCOLMASK_A;
			}
			else
			{
				psoDesc.m_RenderState = (psoDesc.m_RenderState & ~(GS_BLEND_MASK | GS_DEPTHWRITE | GS_DEPTHFUNC_MASK | GS_STENCIL));

				if ((shaderFlags2 & EF2_DEPTH_FIXUP) && CRendererCVars::CV_r_HDRTexFormat)
				{
					psoDesc.m_RenderState |= GS_DEPTHFUNC_LEQUAL;
					if (shaderFlags2 & EF2_DEPTH_FIXUP_REPLACE)
					{
						psoDesc.m_RenderState |= GS_BLSRC_SRC1ALPHA_A_ONE | GS_BLDST_ONEMINUSSRC1ALPHA_A_ZERO; // == "Replace alpha"
					}
					else
					{
						psoDesc.m_RenderState |= GS_BLEND(BS_SRC1_ALPHA, BS_INV_SRC1_ALPHA, BS_OP_ADD, BS_ONE, BS_ONE, BS_OP_MIN);
					}
				}
				else
				{
					psoDesc.m_RenderState |= GS_DEPTHFUNC_LEQUAL | GS_BLSRC_SRCALPHA | GS_BLDST_ONEMINUSSRCALPHA | GS_NOCOLMASK_A;
				}

				if ((shaderFlags2 & EF2_DEPTH_FIXUP) && !CRendererCVars::CV_r_HDRTexFormat)
					psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_SAMPLE1];

				psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_ALPHABLEND];
			}

			if (bOverlay)
			{
				if (passId == ePass_Forward)
				{
					pSceneRenderPass = bRecursive ? &m_forwardOverlayRecursivePass : &m_forwardOverlayPass;
				}
				else if (passId == ePass_ForwardMobile)
				{
					pSceneRenderPass = &m_forwardOverlayPassMobile;
				}
			}
		}
		else if (bEyeOverlay)
		{
			pSceneRenderPass = &m_forwardEyeOverlayPass;
		}
		else if (bAfterHDRPostProcess)
		{
			psoDesc.m_CullMode = eCULL_None;
			pSceneRenderPass = &m_forwardHDRPass;
		}
		else if (bAfterLDRPostProcess)
		{
			psoDesc.m_CullMode = eCULL_None;
			pSceneRenderPass = &m_forwardLDRPass;
		}
	}

	{
		psoDesc.m_RenderState |= ReverseDepthHelper::ConvertDepthFunc(psoDesc.m_RenderState);
		psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_REVERSE_DEPTH];
	}

	psoDesc.m_pResourceLayout = pSceneRenderPass->GetResourceLayout();
	psoDesc.m_pRenderPass     = pSceneRenderPass->GetRenderPass();

	if (!psoDesc.m_pResourceLayout || !psoDesc.m_pRenderPass)
		return false;

	outPSO = GetDeviceObjectFactory().CreateGraphicsPSO(psoDesc);
	return outPSO != nullptr;
}

bool CSceneForwardStage::CreatePipelineStates(DevicePipelineStatesArray* pStateArray, const SGraphicsPipelineStateDescription& stateDesc, CGraphicsPipelineStateLocalCache* pStateCache)
{
	DevicePipelineStatesArray& stageStates = pStateArray[StageID];

	if (pStateCache->Find(stateDesc, stageStates))
		return true;

	bool bFullyCompiled = true;

	SGraphicsPipelineStateDescription _stateDesc = stateDesc;

	_stateDesc.technique = TTYPE_GENERAL;
#if RENDERER_ENABLE_FULL_PIPELINE
	bFullyCompiled &= CreatePipelineState(_stateDesc, stageStates[ePass_Forward], ePass_Forward);
	bFullyCompiled &= CreatePipelineState(_stateDesc, stageStates[ePass_ForwardPrepassed], ePass_ForwardPrepassed);
	bFullyCompiled &= CreatePipelineState(_stateDesc, stageStates[ePass_ForwardRecursive], ePass_ForwardRecursive);
	// Code Modification - Ocean Planar Reflection Exclusive Fog: Compile both policies up front so live clip-mode changes cannot reuse a stale recursive permutation.
	bFullyCompiled &= CreatePipelineState(_stateDesc, stageStates[ePass_ForwardRecursivePlanarVolumetric], ePass_ForwardRecursivePlanarVolumetric);
	bFullyCompiled &= CreatePipelineState(_stateDesc, stageStates[ePass_ForwardRecursivePlanarVolumetricForward], ePass_ForwardRecursivePlanarVolumetricForward);
	// End of Code Modification - Ocean Planar Reflection Exclusive Fog
#endif

#if RENDERER_ENABLE_MOBILE_PIPELINE
	bFullyCompiled &= CreatePipelineState(_stateDesc, stageStates[ePass_ForwardMobile], ePass_ForwardMobile);
#endif

	if (bFullyCompiled)
	{
		pStateCache->Put(stateDesc, stageStates);
	}

	return bFullyCompiled;
}

// Code Modification - Planar Reflection Shadows: The placeholder only has to give t59 a valid depth 2D array
// descriptor. It is never sampled (Params2.x stays 0 while it is bound), so one texel per slice is enough.
CTexture* CSceneForwardStage::GetPlanarSunShadowPlaceholder()
{
	if (!m_pPlanarSunShadowPlaceholder)
	{
		const std::string name = m_graphicsPipeline.MakeUniqueTexIdentifierName("$PlanarSunShadowPlaceholder");
		const uint32 flags = FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_DEPTHSTENCIL;
		m_pPlanarSunShadowPlaceholder.Assign_NoAddRef(CTexture::GetOrCreateTextureArray(name.c_str(), 1, 1, CShadowUtils::MaxCascadesNum, 1, eTT_2DArray, flags, eTF_D32F));
	}

	return m_pPlanarSunShadowPlaceholder.get();
}
// End of Code Modification - Planar Reflection Shadows

// Code Modification - Planar Reflection Shadows: The forward passes of a planar capture can take only one extra
// shader resource slot, so the capture's sun cascades are copied into the slices of one depth array. Every dynamic
// sun cascade is created at the same resolution (e_ShadowsMaxTexRes) and format, which lets each copy move a whole
// subresource, the only form depth resources allow on DX11 and DX12. If a cascade is missing or differs in size or
// format, nothing is copied and the capture renders without sun shadows instead of sampling a mismatched slice.
// Only the minimum pipeline calls this, right after it rendered the cascades, and only while the ocean or
// water-volume shadow switch is on, so with both switches at 0 neither the array nor the copies exist.
bool CSceneForwardStage::CopyPlanarSunShadowCascades(CRenderView* pRenderView)
{
	if (!pRenderView || !(m_graphicsPipeline.GetRenderFlags() & SHDF_PLANAR_REFLECTION))
		return false;

	CShadowUtils::SShadowCascades cascades;
	const auto& sunFrustums = pRenderView->GetShadowFrustumsByType(CRenderView::eShadowFrustumRenderType_SunDynamic);
	const int cascadeCount = std::min(static_cast<int>(sunFrustums.size()), static_cast<int>(CShadowUtils::MaxCascadesNum));
	if (cascadeCount <= 0 || !CShadowUtils::GetShadowCascades(cascades, pRenderView))
		return false;

	CTexture* pFirstCascade = cascades.pShadowMap[0];
	for (int i = 0; i < cascadeCount; ++i)
	{
		CTexture* pCascade = cascades.pShadowMap[i];
		if (pCascade == CRendererResources::s_ptexFarPlane || !CTexture::IsTextureExist(pCascade) ||
		    pCascade->GetWidth() != pFirstCascade->GetWidth() || pCascade->GetHeight() != pFirstCascade->GetHeight() ||
		    pCascade->GetDstFormat() != pFirstCascade->GetDstFormat())
			return false;
	}

	const int width = pFirstCascade->GetWidth();
	const int height = pFirstCascade->GetHeight();
	const ETEX_Format format = pFirstCascade->GetSrcFormat();
	if (!m_pPlanarSunShadowCascades)
	{
		const std::string name = m_graphicsPipeline.MakeUniqueTexIdentifierName("$PlanarSunShadowCascades");
		const uint32 flags = FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_DEPTHSTENCIL;
		m_pPlanarSunShadowCascades.Assign_NoAddRef(CTexture::GetOrCreateTextureArray(name.c_str(), width, height, CShadowUtils::MaxCascadesNum, 1, eTT_2DArray, flags, format));
	}
	else
	{
		// Releases the device texture only when the size or format changed; the array size stays at MaxCascadesNum.
		m_pPlanarSunShadowCascades->Invalidate(width, height, format);
		if (!CTexture::IsTextureExist(m_pPlanarSunShadowCascades))
			m_pPlanarSunShadowCascades->CreateDepthStencil(format, Clr_Unknown);
	}

	CTexture* pArray = m_pPlanarSunShadowCascades.get();
	if (!CTexture::IsTextureExist(pArray) || (pArray->GetFlags() & FT_FAILED) ||
	    pArray->GetWidth() != width || pArray->GetHeight() != height || pArray->GetDstFormat() != pFirstCascade->GetDstFormat())
		return false;

	const UINT arrayMips = std::max(1, static_cast<int>(pArray->GetNumMips()));
	for (int i = 0; i < cascadeCount; ++i)
	{
		const SResourceRegionMapping region =
		{
			{ 0, 0, 0, 0 },                                  // source: the cascade's only subresource
			{ 0, 0, 0, static_cast<UINT>(i) * arrayMips },   // destination: mip 0 of slice i
			{ static_cast<UINT>(width), static_cast<UINT>(height), 1, 1 },
			0
		};
		GetDeviceObjectFactory().GetCoreCommandList().GetCopyInterface()->Copy(cascades.pShadowMap[i]->GetDevTexture(), pArray->GetDevTexture(), region);
	}

	return true;
}
// End of Code Modification - Planar Reflection Shadows

bool CSceneForwardStage::UpdatePerPassResources(bool bOnInit, bool bShadowMask, bool bFog)
{
	CRenderView* pRenderView = RenderView();

	auto* pClipVolumes    = m_graphicsPipeline.GetStage<CClipVolumesStage>();
	auto* pTiledLights    = m_graphicsPipeline.GetStage<CTiledLightVolumesStage>();
	auto* pFogStage       = m_graphicsPipeline.GetStage<CFogStage>();
	auto* pVolFogStage    = m_graphicsPipeline.GetStage<CVolumetricFogStage>();
	auto* pShadowMapStage = m_graphicsPipeline.GetStage<CShadowMapStage>();

	CTexture* pShadowMask = bShadowMask ? m_graphicsPipelineResources.m_pTexShadowMask : CRendererResources::s_ptexBlack;

	auto resourceSetsToBuild = GetResourceSetsToBuild();

	// Code Modification - Hair Cloud Shadows: Bind a 3D resource even when cloud shadows are unavailable.
	CTexture* pHairCloudShadow = nullptr;
	if (!bOnInit && pRenderView && gcpRendD3D->m_bShadowsEnabled && gcpRendD3D->m_bVolumetricCloudsEnabled)
	{
		auto* pClouds = m_graphicsPipeline.GetStage<CVolumetricCloudsStage>();
		const auto flags = EShaderRenderingFlags(m_graphicsPipeline.GetPipelineDescription().shaderFlags);
		if (pClouds && pClouds->IsStageActive(flags) && pClouds->m_pTexVolCloudShadow && CTexture::IsTextureExist(pClouds->m_pTexVolCloudShadow))
			pHairCloudShadow = pClouds->m_pTexVolCloudShadow.get();
	}
	// End of Code Modification - Hair Cloud Shadows

	// Code Modification - Planar Reflection Shadows: t59 is part of every forward resource set of every pipeline, so
	// it always needs a texture whose device resource exists when the set is updated; a binding without one leaves the
	// set invalid and its descriptors unfilled. The placeholder is a depth 2D array like the capture's cascade array,
	// created once and never recreated, so the descriptor dimension stays the same in every update. The capture's
	// array is bound only into this stage's opaque set, only for the recursive view whose minimum pipeline rendered and
	// copied its cascades this frame (CopyPlanarSunShadowCascades succeeded). Each call to this function rebinds the
	// slot, so the set never keeps the array beyond the pass that uses it. Params2.x below follows the same result, so
	// the shader compares only against the copied cascades.
	const bool bPlanarPipeline = (m_graphicsPipeline.GetRenderFlags() & SHDF_PLANAR_REFLECTION) != 0;
	CTexture* pPlanarSunShadowPlaceholder = GetPlanarSunShadowPlaceholder();
	const bool bPlanarSunShadowCascades = bPlanarPipeline && !bOnInit && m_bPlanarSunShadowCascades &&
		pRenderView && pRenderView->IsRecursive() && CTexture::IsTextureExist(m_pPlanarSunShadowCascades);
	// End of Code Modification - Planar Reflection Shadows

	// Code Modification - Forward Material Screen Space Reflections: Tiled deferred shading applies SSR only to
	// deferred pixels, and forward opaque materials overwrite their own pixels afterwards. Expose the same
	// half-resolution SSR result to the main forward view so materials that opt in (Anime, Stylized) receive it.
	// Recursive views and frames without the SSR stage bind a transparent texture and clear the flag, so no
	// material samples it.
	bool bForwardScreenSpaceReflections = false;
	if (!bOnInit && pRenderView && !pRenderView->IsRecursive() && CScreenSpaceReflectionsStage::IsRequested())
	{
		auto* pSsrStage = m_graphicsPipeline.GetStage<CScreenSpaceReflectionsStage>();
		const auto ssrFlags = EShaderRenderingFlags(m_graphicsPipeline.GetPipelineDescription().shaderFlags);
		bForwardScreenSpaceReflections = pSsrStage && pSsrStage->IsStageActive(ssrFlags)
			&& CTexture::IsTextureExist(m_graphicsPipelineResources.m_pTexHDRTargetMaskedScaled[0][0]);
	}
	CTexture* pForwardSsr = bForwardScreenSpaceReflections ? m_graphicsPipelineResources.m_pTexHDRTargetMaskedScaled[0][0] : CRendererResources::s_ptexBlackAlpha;
	// End of Code Modification - Forward Material Screen Space Reflections

#if defined(FEATURE_SVO_GI)
	// Code Modification - Water Volume Planar SVOGI: Screen-space GI belongs to the main
	// camera. Keep the reflected view on probes until it has its own GI targets.
	auto* pSVOGIStage = bOnInit ? nullptr : CSvoRenderer::GetInstance();
	const bool bWaterVolumePlanarView = pRenderView &&
		pRenderView->IsViewFlag(SRenderViewInfo::eFlags_WaterVolumePlanarReflection);
	const bool bSVOGIActive = pSVOGIStage && pSVOGIStage->IsActive();
	CTexture* pGiDiffuse = nullptr;
	CTexture* pGiSpecular = nullptr;
	if (bSVOGIActive)
	{
		if (bWaterVolumePlanarView)
		{
			pGiDiffuse = pSVOGIStage->GetWaterVolumePlanarDiffuse(pRenderView);
			pGiSpecular = pSVOGIStage->GetWaterVolumePlanarSpecular(pRenderView);
		}
		else
		{
			pGiDiffuse = pSVOGIStage->GetDiffuseFinRT(pRenderView);
			pGiSpecular = pSVOGIStage->GetSpecularFinRT();
		}
	}
	const bool bUseForwardSVOGI = bSVOGIActive && (!bWaterVolumePlanarView || pGiDiffuse);
	// End of Code Modification - Water Volume Planar SVOGI
#endif

	if (!bOnInit)
	{
		PREFAST_SUPPRESS_WARNING(6263)
		CryStackAllocWithSizeCleared(SPerPassConstantBuffer, cb, CDeviceBufferManager::AlignBufferSizeForStreaming);

		if (pRenderView)
			CShadowUtils::GetShadowCascadesSamplingInfo(cb->cbShadowSampling, pRenderView);

		FillCloudShadingParams(cb->cbClouds, true);
		// Code Modification - Hair Cloud Shadows: The spare component indicates a valid volume without changing the cbuffer layout.
		cb->cbClouds.CloudShadingColorSun.w = pHairCloudShadow ? 1.0f : 0.0f;

		// Code Modification - Planar Reflection Forward Policy: Feed independent ocean/water-volume feature switches to every reflected forward material.
		cb->cbPlanarReflection.Params = Vec4(0.0f);
		cb->cbPlanarReflection.Params2 = Vec4(0.0f);
		cb->cbPlanarReflection.Params3 = Vec4(0.0f);
		cb->cbPlanarReflection.Params4 = Vec4(0.0f);
		cb->cbPlanarReflection.ClipPlane = Vec4(0.0f);
		// Code Modification - Anime Sharp Received Shadows: Params3.y/z are otherwise idle components
		// of the forward constant buffer. They carry the Anime sharp-shadow switch and its spatial
		// stability amount without growing the shared layout; only Anime.cfx reads them.
		const bool bAnimeSharpReceivedShadows = CRenderer::CV_r_AnimeSharpReceivedShadows != 0;
		cb->cbPlanarReflection.Params3.y = bAnimeSharpReceivedShadows ? 1.0f : 0.0f;
		cb->cbPlanarReflection.Params3.z = bAnimeSharpReceivedShadows ? clamp_tpl(CRenderer::CV_r_AnimeShadowStability, 0.0f, 1.0f) : 0.0f;
		// Code Modification - Forward Material Screen Space Reflections: Params3.w marks a valid SSR texture at t58.
		cb->cbPlanarReflection.Params3.w = bForwardScreenSpaceReflections ? 1.0f : 0.0f;
		// End of Code Modification - Forward Material Screen Space Reflections
		// End of Code Modification - Anime Sharp Received Shadows
		if (pRenderView)
		{
			const bool bOceanPlanar = pRenderView->IsViewFlag(SRenderViewInfo::eFlags_OceanPlanarReflection);
			const bool bWaterVolumePlanar = pRenderView->IsViewFlag(SRenderViewInfo::eFlags_WaterVolumePlanarReflection);
			if (bOceanPlanar || bWaterVolumePlanar)
			{
				cb->cbPlanarReflection.Params.y =
					(bOceanPlanar ? CRendererCVars::CV_r_oceanplanarreflection_ssdo : CRendererCVars::CV_r_watervolumeplanarreflection_ssdo) > 0 ? 1.0f : 0.0f;
				cb->cbPlanarReflection.Params.z = 1.0f;
				// Code Modification - Planar Reflection SSDO: The recursive forward path
				// consumes its reflection-local bent-normal texture directly because Sun
				// lighting is evaluated before tiled probes. Preserve the authored main-view
				// direct and ambient strengths instead of using a hard-coded AO multiplier.
				cb->cbPlanarReflection.Params.w = CRendererCVars::CV_r_ssdoAmountAmbient;
				cb->cbPlanarReflection.Params3.x = CRendererCVars::CV_r_ssdoAmountDirect;
				cb->cbPlanarReflection.Params4.x = CRendererCVars::CV_r_ssdoAmountReflection;
				// End of Code Modification - Planar Reflection SSDO
				cb->cbPlanarReflection.Params2.z =
					(bOceanPlanar ? CRendererCVars::CV_r_oceanplanarreflection_scene_probes : CRendererCVars::CV_r_watervolumeplanarreflection_scene_probes) > 0 ? 1.0f : 0.0f;
				// Code Modification - Planar Reflection Shadows: Params2.x tells reflected materials that t59 holds this
				// capture's sun cascades, which cbShadowSampling above describes from the same render view. Every other
				// pass keeps it at 0 and binds the placeholder.
				cb->cbPlanarReflection.Params2.x = bPlanarSunShadowCascades ? 1.0f : 0.0f;
				// End of Code Modification - Planar Reflection Shadows
				cb->cbPlanarReflection.Params4.y =
					(bOceanPlanar ? CRendererCVars::CV_r_oceanplanarreflection_light_entities : CRendererCVars::CV_r_watervolumeplanarreflection_light_entities) > 0 ? 1.0f : 0.0f;
				// Code Modification - Planar Reflection Scene Probes: Reflected objects walk the linear light list built for
				// this exact RenderView instead of the main view's screen-space tile mask, which has a different resolution.
				cb->cbPlanarReflection.Params4.z = float(pTiledLights->GetValidLightCount());
				// End of Code Modification - Planar Reflection Scene Probes
				// Code Modification - Ocean Planar Reflection Terrain Fog: Preserve the 5.5 runtime signal identifying clip mode 1 as the forward voxel-fog owner for terrain base and detail receivers.
				cb->cbPlanarReflection.Params2.w =
					((bOceanPlanar && OceanPlanarReflections::UsesClippedDepthForFogInjection()) ||
					 (bWaterVolumePlanar && CRendererCVars::CV_r_watervolumeplanarreflection_clip_plane == 1)) ? 1.0f : 0.0f;
				// End of Code Modification - Ocean Planar Reflection Terrain Fog
			}
		}
		// End of Code Modification - Planar Reflection Forward Policy

		if (pFogStage)    pFogStage   ->FillForwardParams(cb->cbFog, bFog);
		if (pVolFogStage) pVolFogStage->FillForwardParams(cb->cbVoxelFog, bFog);

#if defined(FEATURE_SVO_GI)
		// Code Modification - Water Volume Planar SVOGI: Preserve ambient and probe lighting in the reflected view.
		cb->cbSVOGI.IntegrationMode = Vec4(0.0f, -1.0f, 0.0f, 0.0f);
		if (bUseForwardSVOGI)
		{
			pSVOGIStage->FillForwardParams(cb->cbSVOGI, true);
			if (bWaterVolumePlanarView && !pGiSpecular)
				cb->cbSVOGI.IntegrationMode.y = min(cb->cbSVOGI.IntegrationMode.y, 1.0f);
			cb->cbPlanarReflection.Params.x = bWaterVolumePlanarView ? 1.0f : 0.0f;
		}
		// End of Code Modification - Water Volume Planar SVOGI
#endif

		m_pPerPassCB->UpdateBuffer(cb, cbSize);
	}

	for (uint32 i = 0; i < resourceSetsToBuild.size(); i++)
	{

		CDeviceResourceSetDesc& resources      = resourceSetsToBuild[i].resourceDesc;
		CDeviceResourceSet*     pResourceSet   = resourceSetsToBuild[i].pResourceSet;
		const uint32_t&         resourceSubset = resourceSetsToBuild[i].flags;

		const bool includeTransparentPassResources = !!(resourceSubset & eResSubset_TiledShadingTransparent);
		const bool includeEyeOverlayPassResources  =  !(resourceSubset & eResSubset_EyeOverlay);
		const bool includeForwardShadowResources   = !!(resourceSubset & eResSubset_ForwardShadows);

		// Samplers
		{
			auto materialSamplers = m_graphicsPipeline.GetDefaultMaterialSamplers();
			for (int i = 0; i < materialSamplers.size(); ++i)
			{
				resources.SetSampler(EEfResSamplers(i), materialSamplers[i], EShaderStage_AllWithoutCompute);
			}

			resources.SetSampler(8, EDefaultSamplerStates::PointWrap, EShaderStage_AllWithoutCompute);
			resources.SetSampler(9, EDefaultSamplerStates::PointClamp, EShaderStage_AllWithoutCompute);

			// Custom for pass
			resources.SetSampler(10, EDefaultSamplerStates::BilinearWrap, EShaderStage_AllWithoutCompute);
			resources.SetSampler(11, EDefaultSamplerStates::LinearCompare, EShaderStage_AllWithoutCompute);
			resources.SetSampler(15, EDefaultSamplerStates::TrilinearClamp, EShaderStage_AllWithoutCompute);
		}

		// Textures
		{
			int nTerrainTex0 = 0, nTerrainTex1 = 0, nTerrainTex2 = 0;
			if (gEnv->p3DEngine && gEnv->p3DEngine->GetITerrain())
				gEnv->p3DEngine->GetITerrain()->GetAtlasTexId(nTerrainTex0, nTerrainTex1, nTerrainTex2);

			resources.SetTexture(ePerPassTexture_PerlinNoiseMap, CRendererResources::s_ptexPerlinNoiseMap, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			resources.SetTexture(ePerPassTexture_WindGrid, CRendererResources::s_ptexWindGrid, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			resources.SetTexture(ePerPassTexture_TerrainElevMap, CTexture::GetByID(nTerrainTex2), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			resources.SetTexture(ePerPassTexture_TerrainNormMap, CTexture::GetByID(nTerrainTex1), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			resources.SetTexture(ePerPassTexture_TerrainBaseMap, CTexture::GetByID(nTerrainTex0), EDefaultResourceViews::sRGB, EShaderStage_AllWithoutCompute);
			resources.SetTexture(ePerPassTexture_NormalsFitting, CRendererResources::s_ptexNormalsFitting, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			resources.SetTexture(ePerPassTexture_SceneLinearDepth, m_graphicsPipelineResources.m_pTexLinearDepth, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);

			resources.SetTexture(38, pShadowMask, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			resources.SetTexture(39, CRendererResources::s_ptexNoise3D, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			resources.SetTexture(40, CRendererResources::s_ptexEnvironmentBRDF, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			// Code Modification - Preview Environment Probe: A secondary viewport that submits its own environment probe
			// (DLF_DEFERRED_CUBEMAPS with a loaded specular cubemap) is lit by that cubemap instead of the engine default.
			// Asset previews use this to get studio lighting that does not depend on the open level or its environment
			// preset. Views that submit no probe, which is every existing caller, keep binding the default probe unchanged.
			CTexture* pGlobalProbe = (pRenderView && pRenderView->IsRecursive()) ? CRendererResources::s_ptexBlackCM : CRendererResources::s_ptexDefaultProbeCM;
			if (!bOnInit && pRenderView && !pRenderView->IsRecursive() && (pRenderView->GetShaderRenderingFlags() & SHDF_SECONDARY_VIEWPORT))
			{
				for (const SRenderLight& probe : pRenderView->GetLightsArray(eDLT_DeferredCubemap))
				{
					CTexture* pProbeTexture = static_cast<CTexture*>(probe.GetSpecularCubemap());
					if (!(probe.m_Flags & DLF_DISABLED) && CTexture::IsTextureExist(pProbeTexture))
					{
						pGlobalProbe = pProbeTexture;
						break;
					}
				}
			}
			resources.SetTexture(45, pGlobalProbe, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			// End of Code Modification - Preview Environment Probe

			if (includeTransparentPassResources) // Transparent pass only: allow writing motion vectors
			{
				resources.SetTexture(2, m_graphicsPipelineResources.m_pTexVelocityObjects[0], EDefaultResourceViews::UnorderedAccess, EShaderStage_Pixel);
				if (!CRendererCVars::CV_r_HDRTexFormat && CTexture::IsTextureExist(m_graphicsPipelineResources.m_pTexLinearDepthFixup))
					resources.SetTexture(3, m_graphicsPipelineResources.m_pTexLinearDepthFixup, m_graphicsPipelineResources.m_pTexLinearDepthFixupUAV, EShaderStage_Pixel);
			}
		}

		// Particle resources
		if (resourceSubset & EResourcesSubset::eResSubset_Particles)
		{
			m_graphicsPipeline.SetParticleBuffers(bOnInit, resources, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			if (bOnInit)
			{
				resources.SetBuffer(
					EReservedTextureSlot_LightvolumeInfos,
					CDeviceBufferManager::GetNullBufferStructured(),
					EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetBuffer(
					EReservedTextureSlot_LightVolumeRanges,
					CDeviceBufferManager::GetNullBufferStructured(),
					EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			}
			else
			{
				CTiledLightVolumesStage* pLightVolumeStage = m_graphicsPipeline.GetStage<CTiledLightVolumesStage>();
				if (pLightVolumeStage)
				{
					const CLightVolumeBuffer& lightVolumes = pLightVolumeStage->GetLightVolumeBuffer();
					resources.SetBuffer(
						EReservedTextureSlot_LightvolumeInfos,
						const_cast<CGpuBuffer*>(&lightVolumes.GetLightInfosBuffer()),
						EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
					resources.SetBuffer(
						EReservedTextureSlot_LightVolumeRanges,
						const_cast<CGpuBuffer*>(&lightVolumes.GetLightRangesBuffer()),
						EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				}
			}
		}

		// Tiled shading resources
		{
			if (bOnInit)
			{
				resources.SetBuffer(17, CDeviceBufferManager::GetNullBufferTyped(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetBuffer(18, CDeviceBufferManager::GetNullBufferStructured(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetBuffer(19, CDeviceBufferManager::GetNullBufferStructured(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetTexture(20, CRendererResources::s_ptexBlackCM, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetTexture(21, CRendererResources::s_ptexBlackCM, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetTexture(22, CRendererResources::s_ptexBlack, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);

				if (includeTransparentPassResources || !pTiledLights->IsSeparateVolumeListGen() || (CRendererCVars::CV_r_GraphicsPipelineMobile > 0))
				{
					resources.SetBuffer(17, CDeviceBufferManager::GetNullBufferTyped(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				}
			}
			else
			{
				resources.SetBuffer(17, pTiledLights->GetTiledOpaqueLightMaskBuffer(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetBuffer(18, pTiledLights->GetLightShadeInfoBuffer(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetBuffer(19, pClipVolumes->GetClipVolumeInfoBuffer(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetTexture(20, pTiledLights->GetSpecularProbeAtlas(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetTexture(21, pTiledLights->GetDiffuseProbeAtlas(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetTexture(22, pTiledLights->GetProjectedLightAtlas(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);

				if (includeTransparentPassResources || !pTiledLights->IsSeparateVolumeListGen() || (CRendererCVars::CV_r_GraphicsPipelineMobile > 0))
				{
					resources.SetBuffer(17, pTiledLights->GetTiledTranspLightMaskBuffer(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				}
			}

#if defined(FEATURE_SVO_GI)
			// Code Modification - Eye Lighting: Bind diffuse and specular SVOGI separately
			// so the eye shader can sample diffuse GI when no specular target is available.
			resources.SetTexture(46, bUseForwardSVOGI && pGiDiffuse ? pGiDiffuse : CRendererResources::s_ptexBlack, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			resources.SetTexture(47, bUseForwardSVOGI && pGiSpecular ? pGiSpecular : CRendererResources::s_ptexBlack, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			// End of Code Modification - Eye Lighting
#endif

			resources.SetTexture(23, pShadowMapStage->m_pTexRT_ShadowPool, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			resources.SetTexture(24, m_graphicsPipelineResources.m_pTexSceneNormalsBent, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);

			resources.SetTexture(48, CRendererResources::s_ptexLTC1, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			resources.SetTexture(49, CRendererResources::s_ptexLTC2, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			// Code Modification - Forward Material Screen Space Reflections: Same slot in every forward resource set.
			resources.SetTexture(58, pForwardSsr, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			// End of Code Modification - Forward Material Screen Space Reflections

			// Code Modification - Planar Reflection Shadows: Same slot in every forward resource set, so the layouts
			// baked at init stay identical. Only the opaque set (opaque and overlay recursive passes) can receive the
			// capture's cascade array; the transparent and eye-overlay sets always keep the placeholder.
			// Every pipeline needs the slot, not only the planar captures: each forward stage compiles the recursive
			// (secondary view) PSOs of every object, and material mirrors and render-to-texture views draw with them, so a
			// layout without t59 makes DX12 reject those PSOs and retry them every frame. A single slot is used because
			// binding four extra slots crashed the driver in the capture's forward passes, while one works.
			{
				const bool bOpaqueSet = !!(resourceSubset & eResSubset_TiledShadingOpaque);
				CTexture* pPlanarShadowMaps = (bOpaqueSet && bPlanarSunShadowCascades) ? m_pPlanarSunShadowCascades.get() : pPlanarSunShadowPlaceholder;
				resources.SetTexture(59, pPlanarShadowMaps, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			}
			// End of Code Modification - Planar Reflection Shadows

			// Overwrite resources for transparent pass (need to be careful that the layout is still the same)
			if (includeForwardShadowResources)
			{
				resources.SetTexture(24, CRendererResources::s_ptexShadowJitterMap, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);

				CShadowUtils::SShadowCascades cascades;
				if (bOnInit)
				{
					std::fill(std::begin(cascades.pShadowMap), std::end(cascades.pShadowMap), CRendererResources::s_ptexFarPlane);
				}
				else
				{
					CShadowUtils::GetShadowCascades(cascades, RenderView());
				}

				resources.SetTexture(25, m_graphicsPipelineResources.m_pTexSceneTarget, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetTexture(26, cascades.pShadowMap[0], EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetTexture(27, cascades.pShadowMap[1], EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetTexture(28, cascades.pShadowMap[2], EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetTexture(29, cascades.pShadowMap[3], EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetTexture(30, CRendererResources::s_ptexWhite, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				resources.SetTexture(31, CRendererResources::s_ptexShadowJitterMap, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				// Code Modification - Hair Cloud Shadows: Keep the slot stable across forward pipeline state creation and drawing.
				resources.SetTexture(57, pHairCloudShadow ? pHairCloudShadow : CRendererResources::s_ptexWhite3D, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			}

			{
				// volumetric fog is needed for both transparent and forward opaque passes
				if (bOnInit || !pVolFogStage || !bFog)
				{
					resources.SetTexture(42, CRendererResources::s_ptexBlack, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
					resources.SetTexture(43, CRendererResources::s_ptexBlackCM, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
					resources.SetTexture(44, CRendererResources::s_ptexBlackCM, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				}
				else
				{
					resources.SetTexture(42, pVolFogStage->GetVolumetricFogTex(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
					resources.SetTexture(43, pVolFogStage->GetGlobalEnvProbeTex0(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
					resources.SetTexture(44, pVolFogStage->GetGlobalEnvProbeTex1(), EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
				}
			}

			// Eye AO overlay pass resource-set must not contain eye AO overlay texture (bound as render-target).
			if (bOnInit || !includeEyeOverlayPassResources)
			{
				resources.SetTexture(41, CRendererResources::s_ptexBlack, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
			}
			else
			{
				resources.SetTexture(41, m_graphicsPipelineResources.m_pTexClipVolumes, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);  //  Eye AO overlay
			}
		}

		// Constant buffers
		{
			CConstantBufferPtr pPerPassCB;
			CConstantBufferPtr pPerViewCB;

			// Handle case when no view is available in the initialization of the stage
			if (bOnInit)
			{
				pPerPassCB = CDeviceBufferManager::GetNullConstantBuffer();
				pPerViewCB = CDeviceBufferManager::GetNullConstantBuffer();
			}
			else
			{
				pPerPassCB = m_pPerPassCB;
				pPerViewCB = m_graphicsPipeline.GetMainViewConstantBuffer();
			}

			resources.SetConstantBuffer(eConstantBufferShaderSlot_PerPass, pPerPassCB, EShaderStage_AllWithoutCompute);
			resources.SetConstantBuffer(eConstantBufferShaderSlot_PerView, pPerViewCB, EShaderStage_AllWithoutCompute);
		}

		if (bOnInit)
			continue;

		CRY_ASSERT(!resources.HasChangedBindPoints()); // Cannot change resource layout after init. It is baked into the shaders
		pResourceSet->Update(resources);
	}

	bool allResourceSetsValid = true;
	for (int i = 0; i < resourceSetsToBuild.size(); ++i)
		allResourceSetsValid &= resourceSetsToBuild[i].pResourceSet->IsValid();

	return bOnInit || allResourceSetsValid;
}

void CSceneForwardStage::ExecuteOpaque()
{
	FUNCTION_PROFILER_RENDERER();
	PROFILE_LABEL_SCOPE("OPAQUE");

	CRenderView* pRenderView = RenderView();
	auto& renderItemDrawer = pRenderView->GetDrawer();

	UpdatePerPassResources(false);

	auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();

	m_forwardEyeOverlayPass.PrepareRenderPassForUse(commandList);

	{
		renderItemDrawer.InitDrawSubmission();

		m_forwardEyeOverlayPass.BeginExecution(m_graphicsPipeline);
		m_forwardEyeOverlayPass.SetupDrawContext(StageID, ePass_ForwardPrepassed, TTYPE_GENERAL, FB_GENERAL);
		m_forwardEyeOverlayPass.DrawRenderItems(pRenderView, EFSLIST_EYE_OVERLAY);
		m_forwardEyeOverlayPass.EndExecution();

		renderItemDrawer.JobifyDrawSubmission();
		renderItemDrawer.WaitForDrawSubmission();
	}

	m_forwardOpaquePass.PrepareRenderPassForUse(commandList);
	m_forwardOverlayPass.PrepareRenderPassForUse(commandList);

	const uint32 bForwardFilter = CRenderer::CV_r_DeferredShadingTiled != CTiledShadingStage::eDeferredMode_Disabled ? FB_Z : 0;

	CZPrePassPredicate zpPredicate;
	int nearestFNum    = pRenderView->GetRenderItems(EFSLIST_FORWARD_OPAQUE_NEAREST).size();
	int nearestFNoZPre = pRenderView->FindRenderListSplit(zpPredicate, EFSLIST_FORWARD_OPAQUE_NEAREST, 0, nearestFNum);

	int generalFNum    = pRenderView->GetRenderItems(EFSLIST_FORWARD_OPAQUE).size();
	int generalFNoZPre = pRenderView->FindRenderListSplit(zpPredicate, EFSLIST_FORWARD_OPAQUE, 0, generalFNum);

	int nearestGNum    = pRenderView->GetRenderItems(EFSLIST_NEAREST_OBJECTS).size();
	int nearestGNoZPre = pRenderView->FindRenderListSplit(zpPredicate, EFSLIST_NEAREST_OBJECTS, 0, nearestGNum);

	int generalGNum    = pRenderView->GetRenderItems(EFSLIST_GENERAL).size();
	int generalGNoZPre = pRenderView->FindRenderListSplit(zpPredicate, EFSLIST_GENERAL, 0, generalGNum);

	{
		renderItemDrawer.InitDrawSubmission();

		m_forwardOpaquePass.BeginExecution(m_graphicsPipeline);
		m_forwardOpaquePass.SetupDrawContext(StageID, ePass_Forward, TTYPE_GENERAL, FB_GENERAL | FB_TILED_FORWARD, FB_ZPREPASS);
		m_forwardOpaquePass.DrawRenderItems(pRenderView, EFSLIST_FORWARD_OPAQUE_NEAREST, 0, nearestFNoZPre);
		if (CRenderer::CV_r_DeferredShadingTiled == CTiledShadingStage::eDeferredMode_Disabled)
			m_forwardOpaquePass.DrawRenderItems(pRenderView, EFSLIST_NEAREST_OBJECTS, 0, nearestGNoZPre);
		m_forwardOpaquePass.DrawRenderItems(pRenderView, EFSLIST_FORWARD_OPAQUE, 0, generalFNoZPre);
		if (CRenderer::CV_r_DeferredShadingTiled == CTiledShadingStage::eDeferredMode_Disabled)
			m_forwardOpaquePass.DrawRenderItems(pRenderView, EFSLIST_GENERAL, 0, generalGNoZPre);
		m_forwardOpaquePass.EndExecution();

		m_forwardOpaquePass.BeginExecution(m_graphicsPipeline);
		m_forwardOpaquePass.SetupDrawContext(StageID, ePass_ForwardPrepassed, TTYPE_GENERAL, FB_GENERAL | FB_TILED_FORWARD | FB_ZPREPASS);
		m_forwardOpaquePass.DrawRenderItems(pRenderView, EFSLIST_FORWARD_OPAQUE_NEAREST, nearestFNoZPre, nearestFNum);
		if (CRenderer::CV_r_DeferredShadingTiled == CTiledShadingStage::eDeferredMode_Disabled)
			m_forwardOpaquePass.DrawRenderItems(pRenderView, EFSLIST_NEAREST_OBJECTS, nearestGNoZPre, nearestGNum);
		m_forwardOpaquePass.DrawRenderItems(pRenderView, EFSLIST_FORWARD_OPAQUE, generalFNoZPre, generalFNum);
		if (CRenderer::CV_r_DeferredShadingTiled == CTiledShadingStage::eDeferredMode_Disabled)
			m_forwardOpaquePass.DrawRenderItems(pRenderView, EFSLIST_GENERAL, generalGNoZPre, generalGNum);
		m_forwardOpaquePass.EndExecution();

		m_forwardOverlayPass.BeginExecution(m_graphicsPipeline);
		m_forwardOverlayPass.SetupDrawContext(StageID, ePass_ForwardPrepassed, TTYPE_GENERAL, FB_GENERAL | FB_TILED_FORWARD, bForwardFilter);
		m_forwardOverlayPass.DrawRenderItems(pRenderView, EFSLIST_TERRAINLAYER);
		m_forwardOverlayPass.DrawRenderItems(pRenderView, EFSLIST_DECAL);
		m_forwardOverlayPass.EndExecution();

		if (CRenderer::CV_e_Clouds && gEnv->p3DEngine->IsSkyVisible())
		{
			m_forwardOverlayPass.BeginExecution(m_graphicsPipeline);
			m_forwardOverlayPass.SetupDrawContext(StageID, ePass_Forward, TTYPE_GENERAL, FB_GENERAL);
			m_forwardOverlayPass.DrawRenderItems(pRenderView, EFSLIST_SKY);
			m_forwardOverlayPass.EndExecution();
		}

		renderItemDrawer.JobifyDrawSubmission();
		renderItemDrawer.WaitForDrawSubmission();
	}
}

void CSceneForwardStage::ExecuteTransparent(bool bBelowWater)
{
	CRenderView* pRenderView = RenderView();

	CSceneRenderPass& scenePass = bBelowWater ? m_forwardTransparentBWPass : m_forwardTransparentAWPass;

	UpdatePerPassResources(false);

	auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();

	scenePass.PrepareRenderPassForUse(commandList);

	auto& renderItemDrawer = pRenderView->GetDrawer();
	renderItemDrawer.InitDrawSubmission();

	scenePass.BeginExecution(m_graphicsPipeline);
	scenePass.SetupDrawContext(StageID, ePass_Forward, TTYPE_GENERAL, FB_GENERAL);
	scenePass.DrawRenderItems(pRenderView, bBelowWater ? EFSLIST_TRANSP_BW : EFSLIST_TRANSP_AW);
	if (!bBelowWater)
	{
		scenePass.DrawRenderItems(pRenderView, EFSLIST_TRANSP_NEAREST);
	}
	scenePass.EndExecution();

	renderItemDrawer.JobifyDrawSubmission();
	renderItemDrawer.WaitForDrawSubmission();
}

void CSceneForwardStage::ExecuteTransparentBelowWater()
{
	FUNCTION_PROFILER_RENDERER();

	ExecuteTransparent(true);
}

void CSceneForwardStage::ExecuteTransparentAboveWater()
{
	FUNCTION_PROFILER_RENDERER();

	ExecuteTransparent(false);
}

void CSceneForwardStage::ExecuteTransparentDepthFixup()
{
	FUNCTION_PROFILER_RENDERER();
	PROFILE_LABEL_SCOPE("MERGE_DEPTH");

	CTexture* pSrcRT  = m_graphicsPipelineResources.m_pTexHDRTarget;
	CTexture* pDestRT = m_graphicsPipelineResources.m_pTexLinearDepth;

	if (!CRendererCVars::CV_r_HDRTexFormat)
		pSrcRT = m_graphicsPipelineResources.m_pTexLinearDepthFixup;

	CFullscreenPass& screenPass = m_depthFixupPass;
	if (!screenPass.IsDirty())
	{
		screenPass.Execute();
		return;
	}

	static CCryNameTSCRC techName("TranspDepthFixupMerge");

	uint64 rtMask = !CRendererCVars::CV_r_HDRTexFormat ? g_HWSR_MaskBit[HWSR_SAMPLE1] : 0;

	screenPass.SetPrimitiveFlags(CRenderPrimitive::eFlags_None);
	screenPass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
	screenPass.SetRenderTarget(0, pDestRT);
	screenPass.SetTechnique(CShaderMan::s_shPostEffects, techName, rtMask);
	screenPass.SetState(GS_NODEPTHTEST | GS_BLSRC_ONE | GS_BLDST_ONE | GS_BLEND_OP_MIN);
	screenPass.SetRequirePerViewConstantBuffer(true);
	screenPass.SetTexture(0, pSrcRT);
	screenPass.BeginConstantUpdate();
	screenPass.Execute();
}

void CSceneForwardStage::ExecuteTransparentLoRes(int subRes)
{
	FUNCTION_PROFILER_RENDERER();

	CRenderView* pRenderView = RenderView();
	if (pRenderView->GetRenderItems(EFSLIST_HALFRES_PARTICLES).empty())
		return;

	PROFILE_LABEL_SCOPE("FORWARD_TRANSPARENT_SUBRES");

	CTexture* pSourceDS = m_graphicsPipelineResources.m_pTexLinearDepthScaled[subRes];
	CTexture* pTargetDS = m_graphicsPipelineResources.m_pTexSceneDepthScaled[subRes];
	CTexture* pTargetRT = m_graphicsPipelineResources.m_pTexHDRTargetScaled[subRes][0];

	CClearSurfacePass::Execute(pTargetRT, Clr_Empty);

	{
		PROFILE_LABEL_SCOPE("COPY_DEPTH_HALF");

		static CCryNameTSCRC techCopy("CopyToDeviceDepth");

		m_depthCopyPass.SetPrimitiveFlags(CRenderPrimitive::eFlags_None);
		m_depthCopyPass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
		m_depthCopyPass.SetTechnique(CShaderMan::s_shPostEffects, techCopy, 0);
		m_depthCopyPass.SetRequirePerViewConstantBuffer(true);
		m_depthCopyPass.SetDepthTarget(pTargetDS);
		m_depthCopyPass.SetState(GS_DEPTHWRITE | GS_DEPTHFUNC_NOTEQUAL);
		m_depthCopyPass.SetTexture(0, pSourceDS);

		m_depthCopyPass.BeginConstantUpdate();
		m_depthCopyPass.Execute();
	}

	CSceneRenderPass& scenePass = m_forwardTransparentLoResPass;//[subRes];
	scenePass.ExchangeRenderTarget(0, pTargetRT);
	scenePass.ExchangeDepthTarget(pTargetDS);

	UpdatePerPassResources(false);

	auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();

	scenePass.PrepareRenderPassForUse(commandList);

	auto& renderItemDrawer = pRenderView->GetDrawer();
	renderItemDrawer.InitDrawSubmission();

	scenePass.BeginExecution(m_graphicsPipeline);
	scenePass.SetupDrawContext(StageID, ePass_Forward, TTYPE_GENERAL, FB_GENERAL);
	scenePass.DrawRenderItems(pRenderView, EFSLIST_HALFRES_PARTICLES);
	scenePass.EndExecution();

	renderItemDrawer.JobifyDrawSubmission();
	renderItemDrawer.WaitForDrawSubmission();

	m_depthUpscalePass.Execute(
		m_graphicsPipelineResources.m_pTexLinearDepth, // TODO: Scaled[subRes - 1]
		pTargetRT,
		pSourceDS,
		m_graphicsPipelineResources.m_pTexHDRTarget, // TODO: Scaled[subRes - 1]
		CRendererCVars::CV_r_ParticlesHalfResBlendMode == 0
		);
}

void CSceneForwardStage::ExecuteAfterPostProcessHDR()
{
	FUNCTION_PROFILER_RENDERER();

	CRenderView* pRenderView = RenderView();
	if (pRenderView->GetRenderItems(EFSLIST_AFTER_HDRPOSTPROCESS).empty())
		return;

	PROFILE_LABEL_SCOPE("POST_EFFECTS_HDR_AP");

	CSceneRenderPass& scenePass = m_forwardHDRPass;
	// TODO: CPostEffectContext::GetDstBackBufferTexture() pre-EnableAltBackBuffer()
	scenePass.ExchangeRenderTarget(0, m_graphicsPipelineResources.m_pTexDisplayTargetDst);

	UpdatePerPassResources(false);

	auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();

	scenePass.PrepareRenderPassForUse(commandList);

	auto& renderItemDrawer = pRenderView->GetDrawer();
	renderItemDrawer.InitDrawSubmission();

	scenePass.BeginExecution(m_graphicsPipeline);
	scenePass.SetupDrawContext(StageID, ePass_Forward, TTYPE_GENERAL, FB_GENERAL);
	scenePass.DrawRenderItems(pRenderView, EFSLIST_AFTER_HDRPOSTPROCESS);
	scenePass.EndExecution();

	renderItemDrawer.JobifyDrawSubmission();
	renderItemDrawer.WaitForDrawSubmission();
}

void CSceneForwardStage::ExecuteAfterPostProcessLDR()
{
	FUNCTION_PROFILER_RENDERER();

	CRenderView* pRenderView = RenderView();
	if (pRenderView->GetRenderItems(EFSLIST_AFTER_POSTPROCESS).empty())
		return;

	PROFILE_LABEL_SCOPE("POST_EFFECTS_LDR_AP");

	CSceneRenderPass& scenePass = m_forwardLDRPass;
	// TODO: CPostEffectContext::GetDstBackBufferTexture() post-EnableAltBackBuffer()
	scenePass.ExchangeRenderTarget(0, RenderView()->GetRenderOutput()->GetColorTarget());

	UpdatePerPassResources(false);

	auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();

	scenePass.PrepareRenderPassForUse(commandList);

	auto& renderItemDrawer = pRenderView->GetDrawer();
	renderItemDrawer.InitDrawSubmission();

	scenePass.BeginExecution(m_graphicsPipeline);
	scenePass.SetupDrawContext(StageID, ePass_Forward, TTYPE_GENERAL, FB_GENERAL);
	scenePass.DrawRenderItems(pRenderView, EFSLIST_AFTER_POSTPROCESS);
	scenePass.EndExecution();

	renderItemDrawer.JobifyDrawSubmission();
	renderItemDrawer.WaitForDrawSubmission();
}

void CSceneForwardStage::ExecuteMobile()
{
	PROFILE_LABEL_SCOPE("FORWARD_MOBILE");

	CRenderView* pRenderView = RenderView();
	auto& renderItemDrawer = pRenderView->GetDrawer();

	UpdatePerPassResources(false);

	auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();

	m_forwardOpaquePassMobile.PrepareRenderPassForUse(commandList);
	m_forwardOverlayPassMobile.PrepareRenderPassForUse(commandList);
	m_forwardTransparentPassMobile.PrepareRenderPassForUse(commandList);

	{
		renderItemDrawer.InitDrawSubmission();

		m_forwardOpaquePassMobile.BeginExecution(m_graphicsPipeline);
		m_forwardOpaquePassMobile.SetupDrawContext(StageID, ePass_ForwardMobile, TTYPE_GENERAL, FB_TILED_FORWARD);
		m_forwardOpaquePassMobile.DrawRenderItems(pRenderView, EFSLIST_FORWARD_OPAQUE_NEAREST);
		if (CRenderer::CV_r_DeferredShadingTiled == CTiledShadingStage::eDeferredMode_Disabled)
			m_forwardOpaquePassMobile.DrawRenderItems(pRenderView, EFSLIST_NEAREST_OBJECTS);
		m_forwardOpaquePassMobile.DrawRenderItems(pRenderView, EFSLIST_FORWARD_OPAQUE);
		if (CRenderer::CV_r_DeferredShadingTiled == CTiledShadingStage::eDeferredMode_Disabled)
			m_forwardOpaquePassMobile.DrawRenderItems(pRenderView, EFSLIST_GENERAL);
		m_forwardOpaquePassMobile.EndExecution();

		m_forwardOverlayPassMobile.BeginExecution(m_graphicsPipeline);
		m_forwardOverlayPassMobile.SetupDrawContext(StageID, ePass_ForwardMobile, TTYPE_GENERAL, FB_GENERAL);
		m_forwardOverlayPassMobile.DrawRenderItems(pRenderView, EFSLIST_TERRAINLAYER);
		m_forwardOverlayPassMobile.DrawRenderItems(pRenderView, EFSLIST_DECAL);
		m_forwardOverlayPassMobile.DrawRenderItems(pRenderView, EFSLIST_SKY);
		m_forwardOverlayPassMobile.EndExecution();

		m_forwardTransparentPassMobile.BeginExecution(m_graphicsPipeline);
		m_forwardTransparentPassMobile.SetupDrawContext(StageID, ePass_ForwardMobile, TTYPE_GENERAL, FB_GENERAL);
		m_forwardTransparentPassMobile.DrawRenderItems(pRenderView, EFSLIST_TRANSP_AW);
		m_forwardTransparentPassMobile.DrawRenderItems(pRenderView, EFSLIST_TRANSP_NEAREST);
		m_forwardTransparentPassMobile.EndExecution();

		renderItemDrawer.JobifyDrawSubmission();
		renderItemDrawer.WaitForDrawSubmission();
	}
}

// Code Modification - Ocean Planar Reflection Exclusive Fog: Draw depth-owning receivers before the mode-dependent fullscreen fog point.
void CSceneForwardStage::ExecuteMinimumOpaque(CTexture* pColorTex, CTexture* pDepthTex, const bool bPlanarVolumetricFog, const bool bPlanarForwardVolumetricFog)
{
	PROFILE_LABEL_SCOPE("FORWARD_MINIMUM_OPAQUE");

	CRenderView* pRenderView = RenderView();
	auto& renderItemDrawer = pRenderView->GetDrawer();
	// Code Modification - Complete Planar Reflection Scene: Deferred-compatible terrain and opaque objects remain in EFSLIST_GENERAL in 5.7 and must be drawn explicitly by recursive planar views.
	const bool bPlanarReflection = OceanPlanarReflections::IsPlanarRenderView(pRenderView);
	// Code Modification - Complete Planar Reflection Batch Filter: In the 5.7 drawer an include mask requires every selected bit; zero accepts every compiled item already classified into the requested render list.
	const uint32 recursiveBatchFilter = bPlanarReflection ? 0 : FB_GENERAL;
	// End of Code Modification - Complete Planar Reflection Batch Filter
	const EPass recursivePass = bPlanarForwardVolumetricFog
		? ePass_ForwardRecursivePlanarVolumetricForward
		: (bPlanarVolumetricFog ? ePass_ForwardRecursivePlanarVolumetric : ePass_ForwardRecursive);
	// Code Modification - Planar Reflection Runtime Verification: Record the first captures so traversal/list failures can be distinguished from PSO or target failures without relying on the final water composite.
	if (bPlanarReflection)
	{
		static int s_planarReflectionDebugCaptures = 0;
		if (s_planarReflectionDebugCaptures < 8)
		{
			++s_planarReflectionDebugCaptures;
			CryLogAlways(
				"[PlanarReflection57] frame=%d general=%zu terrainLayer=%zu forwardOpaque=%zu transparentAW=%zu sky=%zu flags=0x%08x oblique=%d camera=(%.2f,%.2f,%.2f)",
				pRenderView->GetFrameId(),
				pRenderView->GetRenderItems(EFSLIST_GENERAL).size(),
				pRenderView->GetRenderItems(EFSLIST_TERRAINLAYER).size(),
				pRenderView->GetRenderItems(EFSLIST_FORWARD_OPAQUE).size(),
				pRenderView->GetRenderItems(EFSLIST_TRANSP_AW).size(),
				pRenderView->GetRenderItems(EFSLIST_SKY).size(),
				pRenderView->GetShaderRenderingFlags(),
				pRenderView->GetCamera(CCamera::eEye_Left).IsObliqueClipPlaneEnabled() ? 1 : 0,
				pRenderView->GetCamera(CCamera::eEye_Left).GetPosition().x,
				pRenderView->GetCamera(CCamera::eEye_Left).GetPosition().y,
				pRenderView->GetCamera(CCamera::eEye_Left).GetPosition().z);
		}
	}
	// End of Code Modification - Planar Reflection Runtime Verification
	// End of Code Modification - Complete Planar Reflection Scene

	CRY_ASSERT(gcpRendD3D->m_nGraphicsPipeline == 3);

	D3DViewPort viewport = RenderViewportToD3D11Viewport(RenderView()->GetViewport());
	if (pRenderView->IsRecursive())
	{
		viewport = { 0.f, 0.f, float(pColorTex->GetWidth()), float(pColorTex->GetHeight()), 0.0f, 1.0f };
	}

	m_forwardOpaqueRecursivePass.ExchangeRenderTarget(0, pColorTex);
	m_forwardOpaqueRecursivePass.ExchangeDepthTarget(pDepthTex);

	m_forwardOverlayRecursivePass.ExchangeRenderTarget(0, pColorTex);
	m_forwardOverlayRecursivePass.ExchangeDepthTarget(pDepthTex);

	const bool bShadowMask = false;
	// Code Modification - Ocean Planar Reflection Exclusive Fog: The PSO family, not zeroed normal-fog constants, owns exclusivity. Mode 1 therefore receives valid local voxel constants while mode 2 opaque PSOs compile without any forward fog branch.
	const bool bFog = RenderView()->IsGlobalFogEnabled();
	// End of Code Modification - Ocean Planar Reflection Exclusive Fog
	UpdatePerPassResources(false, bShadowMask, bFog);

	auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();

	m_forwardOpaqueRecursivePass.PrepareRenderPassForUse(commandList);
	m_forwardOverlayRecursivePass.PrepareRenderPassForUse(commandList);
	// Code Modification - Complete Planar Reflection Viewport: Recursive environment targets use their own dimensions and must not inherit the main viewport.
	m_forwardOpaqueRecursivePass.SetViewport(viewport);
	m_forwardOverlayRecursivePass.SetViewport(viewport);
	// End of Code Modification - Complete Planar Reflection Viewport

	{
		renderItemDrawer.InitDrawSubmission();

		m_forwardOpaqueRecursivePass.BeginExecution(m_graphicsPipeline);
		m_forwardOpaqueRecursivePass.SetupDrawContext(StageID, recursivePass, TTYPE_GENERAL, recursiveBatchFilter);
		m_forwardOpaqueRecursivePass.DrawRenderItems(pRenderView, EFSLIST_FORWARD_OPAQUE_NEAREST);
		m_forwardOpaqueRecursivePass.DrawRenderItems(pRenderView, EFSLIST_FORWARD_OPAQUE);
		// Code Modification - Complete Planar Reflection Scene: Render the list that owns terrain base, brushes, vegetation, roads, merged meshes, geometry caches, and deferred-capable entity materials.
		if (bPlanarReflection)
			m_forwardOpaqueRecursivePass.DrawRenderItems(pRenderView, EFSLIST_GENERAL);
		// End of Code Modification - Complete Planar Reflection Scene
		m_forwardOpaqueRecursivePass.EndExecution();

		m_forwardOverlayRecursivePass.BeginExecution(m_graphicsPipeline);
		m_forwardOverlayRecursivePass.SetupDrawContext(StageID, recursivePass, TTYPE_GENERAL, recursiveBatchFilter);
		m_forwardOverlayRecursivePass.DrawRenderItems(pRenderView, EFSLIST_TERRAINLAYER);
		m_forwardOverlayRecursivePass.DrawRenderItems(pRenderView, EFSLIST_DECAL);
		// Code Modification - Ocean Planar Reflection Exclusive Fog: CSkyStage owns the
		// reflected sky immediately after this pass. Submitting EFSLIST_SKY here as a
		// forward material would evaluate voxel fog once in this PSO and again during the
		// dedicated fullscreen/sky composition, while terrain and objects receive it once.
		// End of Code Modification - Ocean Planar Reflection Exclusive Fog
		m_forwardOverlayRecursivePass.EndExecution();

		renderItemDrawer.JobifyDrawSubmission();
		renderItemDrawer.WaitForDrawSubmission();
	}
}
// End of Code Modification - Ocean Planar Reflection Exclusive Fog

// Code Modification - Ocean Planar Reflection Exclusive Fog: Transparent receivers render after fullscreen fog and sample the reflection-local voxel volume at their actual surface depth.
void CSceneForwardStage::ExecuteMinimumTransparent(CTexture* pColorTex, CTexture* pDepthTex, const bool bPlanarVolumetricFog, const bool bPlanarForwardVolumetricFog)
{
	PROFILE_LABEL_SCOPE("FORWARD_MINIMUM_TRANSPARENT");

	CRenderView* pRenderView = RenderView();
	auto& renderItemDrawer = pRenderView->GetDrawer();
	const bool bPlanarReflection = OceanPlanarReflections::IsPlanarRenderView(pRenderView);
	const uint32 recursiveBatchFilter = bPlanarReflection ? 0 : FB_GENERAL;
	const EPass recursivePass = bPlanarForwardVolumetricFog
		? ePass_ForwardRecursivePlanarVolumetricForward
		: (bPlanarVolumetricFog ? ePass_ForwardRecursivePlanarVolumetric : ePass_ForwardRecursive);

	D3DViewPort viewport = RenderViewportToD3D11Viewport(pRenderView->GetViewport());
	if (pRenderView->IsRecursive())
		viewport = { 0.f, 0.f, float(pColorTex->GetWidth()), float(pColorTex->GetHeight()), 0.0f, 1.0f };

	m_forwardTransparentRecursivePass.ExchangeRenderTarget(0, pColorTex);
	m_forwardTransparentRecursivePass.ExchangeDepthTarget(pDepthTex);

	UpdatePerPassResources(false, false, pRenderView->IsGlobalFogEnabled());

	auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();
	m_forwardTransparentRecursivePass.PrepareRenderPassForUse(commandList);
	m_forwardTransparentRecursivePass.SetViewport(viewport);

	renderItemDrawer.InitDrawSubmission();
	m_forwardTransparentRecursivePass.BeginExecution(m_graphicsPipeline);
	m_forwardTransparentRecursivePass.SetupDrawContext(StageID, recursivePass, TTYPE_GENERAL, recursiveBatchFilter);
	m_forwardTransparentRecursivePass.DrawRenderItems(pRenderView, EFSLIST_TRANSP_BW);
	m_forwardTransparentRecursivePass.DrawRenderItems(pRenderView, EFSLIST_TRANSP_AW);
	// Code Modification - Ocean Planar Reflection Particles: The traversal CVar already
	// controls particle submission, but the minimum recursive pipeline must explicitly
	// consume the half-resolution particle list or the submitted items never reach the RT.
	const bool bOceanPlanarReflection = OceanPlanarReflections::IsRenderView(pRenderView);
	// Code Modification - Water Reflections: Ocean and water-volume captures read their own particle
	// switch; other planar views (material mirrors) keep reading the water-volume switch as before.
	const bool bPlanarParticles = bPlanarReflection &&
		(bOceanPlanarReflection
			? CRendererCVars::CV_r_oceanplanarreflection_particles > 0
			: CRendererCVars::CV_r_watervolumeplanarreflection_particles > 0);
	// End of Code Modification - Water Reflections
	if (bPlanarParticles)
		m_forwardTransparentRecursivePass.DrawRenderItems(pRenderView, EFSLIST_HALFRES_PARTICLES);
	// End of Code Modification - Ocean Planar Reflection Particles
	m_forwardTransparentRecursivePass.DrawRenderItems(pRenderView, EFSLIST_TRANSP_NEAREST);
	m_forwardTransparentRecursivePass.EndExecution();
	renderItemDrawer.JobifyDrawSubmission();
	renderItemDrawer.WaitForDrawSubmission();
}
// End of Code Modification - Ocean Planar Reflection Exclusive Fog

void CSceneForwardStage::ExecuteMinimum(CTexture* pColorTex, CTexture* pDepthTex)
{
	const CRenderView* pRenderView = RenderView();
	const bool bOceanVolumetricFog = pRenderView &&
		pRenderView->IsViewFlag(SRenderViewInfo::eFlags_OceanPlanarReflection) &&
		CRendererCVars::CV_r_oceanplanarreflection_volumetric_fog > 0 &&
		gRenDev->m_bVolumetricFogEnabled;
	const bool bForwardVolumetricFog = bOceanVolumetricFog && OceanPlanarReflections::UsesClippedDepthForFogInjection();
	ExecuteMinimumOpaque(pColorTex, pDepthTex, bOceanVolumetricFog, bForwardVolumetricFog);
	ExecuteMinimumTransparent(pColorTex, pDepthTex, bOceanVolumetricFog, bForwardVolumetricFog);
}

void CSceneForwardStage::FillCloudShadingParams(SCloudShadingParams& cloudParams, bool enable) const
{
	SRenderViewShaderConstants& paramsPF = RenderView()->GetShaderConstants();

	if (enable)
	{
		cloudParams.CloudShadingColorSun = Vec4(paramsPF.pCloudShadingColorSun, 0.0f);
		cloudParams.CloudShadingColorSky = Vec4(paramsPF.pCloudShadingColorSky, 0.0f);
	}
	else
	{
		// turning off by parameters.
		cloudParams.CloudShadingColorSun = Vec4(0.0f);
		cloudParams.CloudShadingColorSky = Vec4(0.0f);
	}
}
