// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "SceneCustom.h"
#include "D3DPostProcess.h"
#include "CompiledRenderObject.h"
#include "Common/ReverseDepth.h"
#include "Common/Include_HLSL_CPP_Shared.h"
#include "Common/TypedConstantBuffer.h"
// Code Modification - Water Wireframe Debug: The debug view hands the wireframe draw to the water stage.
#include "Water.h"
// End of Code Modification - Water Wireframe Debug

CSceneCustomStage::CSceneCustomStage(CGraphicsPipeline& graphicsPipeline)
	: CGraphicsPipelineStage(graphicsPipeline)
	, m_perPassResources()
	, m_highlightPass(&graphicsPipeline)
	, m_resolvePass(&graphicsPipeline)
	// Code Modification - Anime Outline Pipeline: The resolve belongs to this pipeline instance.
	, m_animeOutlineResolvePass(&graphicsPipeline)
	, m_animeOutlineModelColorCopyPass(&graphicsPipeline)
	// End of Code Modification - Anime Outline Pipeline
{}

void CSceneCustomStage::Init()
{
	// Create per-pass resources
	m_pPerPassResourceSet = GetDeviceObjectFactory().CreateResourceSet(CDeviceResourceSet::EFlags_ForceSetAllState);
	m_pPerPassConstantBuffer = gcpRendD3D->m_DevBufMan.CreateConstantBuffer(sizeof(HLSL_PerPassConstantBuffer_Custom));

	CTypedConstantBuffer<HLSL_PerPassConstantBuffer_Custom, 256> cb(m_pPerPassConstantBuffer);
	cb.UploadZeros();
	CRY_VERIFY(UpdatePerPassResources(true));

	// Create resource layout
	m_pResourceLayout = m_graphicsPipeline.CreateScenePassLayout(m_perPassResources);

	// Freeze resource-set layout (assert will fire when violating the constraint)
	m_perPassResources.AcceptChangedBindPoints();

	_smart_ptr<CTexture> pDummyDepthTexture;
	pDummyDepthTexture = CTexture::GetOrCreateTextureObject("SCENE_CUSTOM_Z_DUMMY", 0, 0, 1,
	                                                        eTT_2D, 0, CRendererResources::GetDepthFormat());

	_smart_ptr<CTexture> pDummyColorTexture;
	pDummyColorTexture = CTexture::GetOrCreateTextureObject("SCENE_CUSTOM_COLOR_DUMMY", 0, 0, 1,
	                                                        eTT_2D, 0, eTF_R8G8B8A8);

	_smart_ptr<CTexture> pDummyHDRTexture;
	pDummyHDRTexture = CTexture::GetOrCreateTextureObject("SCENE_CUSTOM_HDR_DUMMY", 0, 0, 1,
	                                                      eTT_2D, 0, eTF_R11G11B10F);

	_smart_ptr<CTexture> pDummySelectionIDTexture;
	pDummySelectionIDTexture = CTexture::GetOrCreateTextureObject("SCENE_CUSTOM_SELECTION_ID_DUMMY", 0, 0, 1,
	                                                              eTT_2D, 0, eTF_R32F);

	m_debugViewPass.SetLabel("CUSTOM_DEBUGVIEW");
	m_debugViewPass.SetFlags(CSceneRenderPass::ePassFlags_VrProjectionPass);
	m_debugViewPass.SetPassResources(m_pResourceLayout, m_pPerPassResourceSet);
	m_debugViewPass.SetRenderTargets(pDummyDepthTexture, pDummyHDRTexture);

	m_silhouetteMaskPass.SetLabel("CUSTOM_SILHOUETTE");
	m_silhouetteMaskPass.SetFlags(CSceneRenderPass::ePassFlags_ReverseDepth);
	m_silhouetteMaskPass.SetPassResources(m_pResourceLayout, m_pPerPassResourceSet);
	m_silhouetteMaskPass.SetRenderTargets(pDummyDepthTexture, pDummyColorTexture);

	m_selectionIDPass.SetLabel("CUSTOM_HIGHLIGHTED_PASS");
	m_selectionIDPass.SetFlags(CSceneRenderPass::ePassFlags_None);
	m_selectionIDPass.SetPassResources(m_pResourceLayout, m_pPerPassResourceSet);
	m_selectionIDPass.SetRenderTargets(pDummyDepthTexture, pDummySelectionIDTexture);

	// Code Modification - Anime Outline Pipeline: The mask mirrors the selection-ID pass setup but
	// writes RGBA8 coverage/depth/material data, so it owns an independent render pass object.
	m_animeOutlineMaskPass.SetLabel("ANIME_OUTLINE_MASK");
	m_animeOutlineMaskPass.SetFlags(CSceneRenderPass::ePassFlags_None);
	m_animeOutlineMaskPass.SetPassResources(m_pResourceLayout, m_pPerPassResourceSet);
	m_animeOutlineMaskPass.SetRenderTargets(pDummyDepthTexture, pDummyColorTexture);
	// End of Code Modification - Anime Outline Pipeline
}

bool CSceneCustomStage::CreatePipelineState(const SGraphicsPipelineStateDescription& desc, EPass passID, CDeviceGraphicsPSOPtr& outPSO)
{
	outPSO = NULL;

	const auto shaderType = desc.shaderItem.m_pShader->GetShaderType();
	const bool bIsCommonMesh = (shaderType != eST_Particle);
	CDeviceGraphicsPSODesc psoDesc(m_pResourceLayout, desc);
	if (bIsCommonMesh && !CSceneRenderPass::FillCommonScenePassStates(desc, psoDesc, m_graphicsPipeline.GetVrProjectionManager()))
		return true;
	
	CSceneRenderPass* pSceneRenderPass = nullptr;

	if (passID == ePass_DebugViewSolid)
	{
		psoDesc.m_RenderState = GS_DEPTHFUNC_LEQUAL | GS_DEPTHWRITE;
		pSceneRenderPass = &m_debugViewPass;
	}
	else if (passID == ePass_DebugViewWireframe)
	{
		psoDesc.m_RenderState = GS_DEPTHFUNC_LEQUAL | GS_DEPTHWRITE | GS_WIREFRAME;
		psoDesc.m_CullMode = eCULL_None;
		pSceneRenderPass = &m_debugViewPass;
	}
	else if (passID == ePass_DebugViewOverdraw)
	{
		psoDesc.m_RenderState = GS_NODEPTHTEST;
		pSceneRenderPass = &m_debugViewPass;
	}
	else if (passID == ePass_SelectionIDs)
	{
		psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_SAMPLE1];
		psoDesc.m_RenderState = GS_DEPTHFUNC_LEQUAL | GS_DEPTHWRITE;
		pSceneRenderPass = &m_selectionIDPass;
	}
	else if (passID == ePass_Silhouette)
	{
		// support only the mode of CRenderer::CV_r_customvisions=3.
		psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_SAMPLE2];

		psoDesc.m_RenderState = (desc.objectFlags & FOB_HUD_REQUIRE_DEPTHTEST) ? GS_DEPTHFUNC_LEQUAL : GS_NODEPTHTEST;
		psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_SAMPLE5]; //Ignore depth threshold in SilhoueteVisionOptimised

		pSceneRenderPass = &m_silhouetteMaskPass;
	}
	else if (passID == ePass_AnimeOutlineMask)
	{
		// Code Modification - Anime Outline Mask: SAMPLE1 retains the proven selection geometry
		// permutation while SAMPLE2 forms a DebugPass-supported pair that uniquely selects binary
		// coverage. SAMPLE3 cannot be used because RunTime.ext does not precache it for DebugPassPS.
		psoDesc.m_ShaderFlags_RT |= g_HWSR_MaskBit[HWSR_SAMPLE1] | g_HWSR_MaskBit[HWSR_SAMPLE2];
		psoDesc.m_RenderState = GS_DEPTHFUNC_LEQUAL | GS_DEPTHWRITE;
		// Negative scales and mixed authoring conventions must not erase an otherwise valid
		// silhouette, because the mask only needs the projected coverage of the object.
		psoDesc.m_CullMode = eCULL_None;
		pSceneRenderPass = &m_animeOutlineMaskPass;
		// End of Code Modification - Anime Outline Mask
	}

	if (shaderType == eST_Particle)
	{
		psoDesc.m_CullMode = eCULL_None;
		psoDesc.m_bAllowTesselation = true;
	}

	{
		psoDesc.m_RenderState = ReverseDepthHelper::ConvertDepthFunc(psoDesc.m_RenderState);
	}

	if (!pSceneRenderPass)
	{
		return false;
	}

	psoDesc.m_pRenderPass = pSceneRenderPass->GetRenderPass();

	if (!psoDesc.m_pRenderPass)
		return false;

	outPSO = GetDeviceObjectFactory().CreateGraphicsPSO(psoDesc);
	return outPSO != nullptr;
}

bool CSceneCustomStage::CreatePipelineStates(DevicePipelineStatesArray* pStateArray, const SGraphicsPipelineStateDescription& stateDesc, CGraphicsPipelineStateLocalCache* pStateCache)
{
	DevicePipelineStatesArray& stageStates = pStateArray[StageID];

	if (pStateCache->Find(stateDesc, stageStates))
		return true;

	bool bFullyCompiled = true;

	SGraphicsPipelineStateDescription _stateDesc = stateDesc;

	_stateDesc.technique = TTYPE_DEBUG;
	bFullyCompiled &= CreatePipelineState(_stateDesc, ePass_DebugViewSolid, stageStates[ePass_DebugViewSolid]);
	bFullyCompiled &= CreatePipelineState(_stateDesc, ePass_DebugViewWireframe, stageStates[ePass_DebugViewWireframe]);
	bFullyCompiled &= CreatePipelineState(_stateDesc, ePass_DebugViewOverdraw , stageStates[ePass_DebugViewOverdraw ]);
	if (gcpRendD3D->IsEditorMode())
		bFullyCompiled &= CreatePipelineState(_stateDesc, ePass_SelectionIDs, stageStates[ePass_SelectionIDs]);

	// Code Modification - Anime Outline PSO Fast Path: Build the mask permutation only for shaders
	// that explicitly opt into the effect. Runtime CVar changes remain supported for anime materials,
	// while conventional PBR shaders avoid the extra PSO compilation and cache allocation entirely.
	if (_stateDesc.shaderItem.m_pShader &&
		(_stateDesc.shaderItem.m_pShader->GetFlags2() & EF2_ANIME_OUTLINE) != 0)
	{
		bFullyCompiled &= CreatePipelineState(_stateDesc, ePass_AnimeOutlineMask, stageStates[ePass_AnimeOutlineMask]);
	}
	// End of Code Modification - Anime Outline PSO Fast Path

	_stateDesc.technique = TTYPE_CUSTOMRENDERPASS;
	bFullyCompiled &= CreatePipelineState(_stateDesc, ePass_Silhouette, stageStates[ePass_Silhouette]);

	if (bFullyCompiled)
	{
		pStateCache->Put(stateDesc, stageStates);
	}

	return bFullyCompiled;
}

bool CSceneCustomStage::UpdatePerPassResources(bool bOnInit)
{
	assert(m_pPerPassConstantBuffer);

	// Samplers
	{
		auto materialSamplers = m_graphicsPipeline.GetDefaultMaterialSamplers();
		for (int i = 0; i < materialSamplers.size(); ++i)
		{
			m_perPassResources.SetSampler(EEfResSamplers(i), materialSamplers[i], EShaderStage_AllWithoutCompute);
		}
		// Hardcoded point samplers
		m_perPassResources.SetSampler(8, EDefaultSamplerStates::PointWrap, EShaderStage_AllWithoutCompute);
		m_perPassResources.SetSampler(9, EDefaultSamplerStates::PointClamp, EShaderStage_AllWithoutCompute);

		// Required by particles
		m_perPassResources.SetSampler(10, EDefaultSamplerStates::BilinearWrap, EShaderStage_AllWithoutCompute);
		m_perPassResources.SetSampler(11, EDefaultSamplerStates::LinearCompare, EShaderStage_AllWithoutCompute);
		m_perPassResources.SetSampler(2, EDefaultSamplerStates::TrilinearWrap, EShaderStage_AllWithoutCompute);
	}

	// Textures
	{
		int nTerrainTex0 = 0, nTerrainTex1 = 0, nTerrainTex2 = 0;
		if (gEnv->p3DEngine && gEnv->p3DEngine->GetITerrain())
			gEnv->p3DEngine->GetITerrain()->GetAtlasTexId(nTerrainTex0, nTerrainTex1, nTerrainTex2);

		m_perPassResources.SetTexture(ePerPassTexture_PerlinNoiseMap, CRendererResources::s_ptexPerlinNoiseMap, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);
		m_perPassResources.SetTexture(ePerPassTexture_WindGrid, CRendererResources::s_ptexWindGrid, EDefaultResourceViews::Default, EShaderStage_Vertex);
		m_perPassResources.SetTexture(ePerPassTexture_TerrainElevMap, CTexture::GetByID(nTerrainTex2), EDefaultResourceViews::Default, EShaderStage_Vertex);
		m_perPassResources.SetTexture(ePerPassTexture_TerrainNormMap, CTexture::GetByID(nTerrainTex1), EDefaultResourceViews::Default, EShaderStage_Pixel);
		m_perPassResources.SetTexture(ePerPassTexture_TerrainBaseMap, CTexture::GetByID(nTerrainTex0), EDefaultResourceViews::sRGB, EShaderStage_Pixel);
		m_perPassResources.SetTexture(ePerPassTexture_NormalsFitting, CRendererResources::s_ptexNormalsFitting, EDefaultResourceViews::Default, EShaderStage_Pixel);
		m_perPassResources.SetTexture(ePerPassTexture_SceneLinearDepth, m_graphicsPipelineResources.m_pTexLinearDepth, EDefaultResourceViews::Default, EShaderStage_Pixel);
		m_perPassResources.SetTexture(ePerPassTexture_PaletteTexelsPerMeter, CRendererResources::s_ptexPaletteTexelsPerMeter, EDefaultResourceViews::Default, EShaderStage_Pixel);
	}

	// UA Buffers
	if (bOnInit || (CRenderer::CV_r_OverdrawComplexity == 0) || !m_overdrawCount.IsAvailable())
	{
		m_perPassResources.SetBuffer(2, CDeviceBufferManager::GetNullBufferTyped(), EDefaultResourceViews::UnorderedAccess, EShaderStage_Pixel);
		m_perPassResources.SetBuffer(3, CDeviceBufferManager::GetNullBufferTyped(), EDefaultResourceViews::UnorderedAccess, EShaderStage_Pixel);
		m_perPassResources.SetBuffer(4, CDeviceBufferManager::GetNullBufferTyped(), EDefaultResourceViews::UnorderedAccess, EShaderStage_Pixel);
		m_perPassResources.SetBuffer(5, CDeviceBufferManager::GetNullBufferTyped(), EDefaultResourceViews::UnorderedAccess, EShaderStage_Pixel);
	}
	else
	{
		// A buffer the same dimension as the Depth-Target
		m_perPassResources.SetBuffer(2, &m_overdrawCount, EDefaultResourceViews::UnorderedAccess, EShaderStage_Pixel);
		m_perPassResources.SetBuffer(3, &m_overdrawDepth, EDefaultResourceViews::UnorderedAccess, EShaderStage_Pixel);
		m_perPassResources.SetBuffer(4, &m_overdrawStats, EDefaultResourceViews::UnorderedAccess, EShaderStage_Pixel);
		m_perPassResources.SetBuffer(5, &m_overdrawHisto, EDefaultResourceViews::UnorderedAccess, EShaderStage_Pixel);
	}

	// particle resources
	m_graphicsPipeline.SetParticleBuffers(bOnInit, m_perPassResources, EDefaultResourceViews::Default, EShaderStage_AllWithoutCompute);

	// Constant buffers
	{
		CConstantBufferPtr pPerViewCB;
		if (bOnInit)  // Handle case when no view is available in the initialization of the stage
			pPerViewCB = CDeviceBufferManager::GetNullConstantBuffer();
		else
			pPerViewCB = m_graphicsPipeline.GetMainViewConstantBuffer();

		m_perPassResources.SetConstantBuffer(eConstantBufferShaderSlot_PerView, pPerViewCB, EShaderStage_AllWithoutCompute);
		m_perPassResources.SetConstantBuffer(eConstantBufferShaderSlot_PerPass, m_pPerPassConstantBuffer.get(), EShaderStage_AllWithoutCompute);
	}

	if (bOnInit)
		return true;

	return UpdatePerPassResourceSet();
}

struct CHighlightPredicate
{
	bool operator()(SRendItem& item)
	{
		return (item.pCompiledObject->m_pRO->m_editorSelectionID & 0x2) == 0;
	}
};

struct CSelectionPredicate
{
	bool operator()(SRendItem& item)
	{
		return (item.pCompiledObject->m_pRO->m_editorSelectionID & 0x1) == 0;
	}
};

void CSceneCustomStage::Update()
{
	const CRenderView* pRenderView = RenderView();
	const SRenderViewport& viewport = pRenderView->GetViewport();

	CTexture* pColorTexture = pRenderView->GetColorTarget();
	CTexture* pDepthTexture = pRenderView->GetDepthTarget();

	UpdatePerPassResources(false);

	// Code Modification - Anime Outline Target: Mode zero releases the GPU allocation and bypasses
	// pass configuration. Enabling the CVar later recreates the target at the current render size.
	if (!CRenderer::CV_r_AnimeOutline)
	{
		m_pAnimeOutlineMask = nullptr;
	}
	else if (pDepthTexture && (!m_pAnimeOutlineMask ||
		m_pAnimeOutlineMask->GetWidth() != pDepthTexture->GetWidth() ||
		m_pAnimeOutlineMask->GetHeight() != pDepthTexture->GetHeight()))
	{
		m_pAnimeOutlineMask = nullptr;
		m_pAnimeOutlineMask.Assign_NoAddRef(CTexture::GetOrCreateRenderTarget(
			m_graphicsPipeline.MakeUniqueTexIdentifierName("$AnimeOutlineMask").c_str(),
			pDepthTexture->GetWidth(), pDepthTexture->GetHeight(),
			Clr_Transparent, eTT_2D,
			FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_RENDERTARGET | FT_STATE_CLAMP,
			eTF_R8G8B8A8));
	}
	// End of Code Modification - Anime Outline Target

	// Debug View Pass
	m_debugViewPass.SetViewport(viewport);
	m_debugViewPass.SetRenderTargets(
		// Depth
		pDepthTexture,
		// Color 0
		pColorTexture
	);

	// Silhouette Pass
	m_silhouetteMaskPass.SetViewport(viewport);
	m_silhouetteMaskPass.SetRenderTargets(
		// Depth
		pDepthTexture,
		// Color 0
		m_graphicsPipelineResources.m_pTexSceneNormalsMap
	);

	if (gEnv->IsEditor())
	{
		// Highlighted ID Pass
		m_selectionIDPass.SetViewport(viewport);
		m_selectionIDPass.SetRenderTargets(
			// Depth
			pDepthTexture,
			// Color 0
			m_graphicsPipelineResources.m_pTexSceneSelectionIDs
		);
	}
}

bool CSceneCustomStage::UpdatePerPassResourceSet()
{
	CRY_ASSERT(!m_perPassResources.HasChangedBindPoints()); // Cannot change resource layout after init. It is baked into the shaders
	return m_pPerPassResourceSet->Update(m_perPassResources);
}

bool CSceneCustomStage::UpdateRenderPasses()
{
	bool result = true;
	result &= m_debugViewPass.UpdateDeviceRenderPass();
	result &= m_silhouetteMaskPass.UpdateDeviceRenderPass();
	// Code Modification - Anime Outline Pipeline: The mask pass keeps a valid device render pass even
	// while disabled so the PSO cache can be built for marked shaders at any time.
	result &= m_animeOutlineMaskPass.UpdateDeviceRenderPass();
	// End of Code Modification - Anime Outline Pipeline

	if (gEnv->IsEditor())
	{
		result &= m_selectionIDPass.UpdateDeviceRenderPass();
	}

	return result;
}

void CSceneCustomStage::Resize(int renderWidth, int renderHeight)
{
	const uint32 numPixels = renderWidth * renderHeight;

	if (m_overdrawCount.IsAvailable() && ((CRenderer::CV_r_OverdrawComplexity == 0) || (m_overdrawCount.GetElementCount() != numPixels)))
		m_overdrawCount.Release();
	if (m_overdrawDepth.IsAvailable() && ((CRenderer::CV_r_OverdrawComplexity == 0) || (m_overdrawDepth.GetElementCount() != numPixels)))
		m_overdrawDepth.Release();

	if (!m_overdrawCount.IsAvailable() && (CRenderer::CV_r_OverdrawComplexity != 0))
		m_overdrawCount.Create(numPixels, 4, DXGI_FORMAT_R32_UINT, CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS, nullptr);
	if (!m_overdrawDepth.IsAvailable() && (CRenderer::CV_r_OverdrawComplexity != 0))
		m_overdrawDepth.Create(numPixels, 4, DXGI_FORMAT_R32_UINT, CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS, nullptr);
}

void CSceneCustomStage::OnCVarsChanged(const CCVarUpdateRecorder& cvarUpdater)
{
	if (cvarUpdater.GetCVar("r_OverdrawComplexity"))
	{
		if (!m_overdrawStats.IsAvailable())
			m_overdrawStats.Create(  4, 4, DXGI_FORMAT_R32_UINT, CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS, nullptr);
		if (!m_overdrawHisto.IsAvailable())
			m_overdrawHisto.Create(256, 4, DXGI_FORMAT_R32_UINT, CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS, nullptr);

		const CRenderView* pRenderView = RenderView();
		const int32 renderWidth  = pRenderView->GetRenderResolution()[0];
		const int32 renderHeight = pRenderView->GetRenderResolution()[1];

		Resize(renderWidth, renderHeight);
	}
}

bool CSceneCustomStage::ExecuteDebugger()
{
	bool bViewTexelDensity = CRenderer::CV_r_TexelsPerMeter > 0;
	bool bViewWireframe = gcpRendD3D->GetWireframeMode() != R_SOLID_MODE;
	bool bViewOverdraw = CRenderer::CV_r_OverdrawComplexity != 0;
	bool bViewODZPrePass = CRenderer::CV_r_OverdrawComplexity < 0;

	// Early out if special debug drawing modes are not necessary
	if (!(bViewTexelDensity || bViewWireframe || bViewOverdraw))
		return false;

	CRenderView* pRenderView = RenderView();
	const SRenderViewport& rViewport = pRenderView->GetViewport();

	{
		CTypedConstantBuffer<HLSL_PerPassConstantBuffer_Custom, 256> cb(m_pPerPassConstantBuffer);
		if (bViewTexelDensity)
			cb->CP_Custom_ViewMode = Vec4(1,          CRenderer::CV_r_TexelsPerMeter     , float(rViewport.width), float(rViewport.height));
		else if (bViewOverdraw && !bViewODZPrePass)
			cb->CP_Custom_ViewMode = Vec4(2, std::abs(CRenderer::CV_r_OverdrawComplexity), float(rViewport.width), float(rViewport.height));
		else if (bViewOverdraw && bViewODZPrePass)
			cb->CP_Custom_ViewMode = Vec4(2,                   2 /* enable depth-write */, float(rViewport.width), float(rViewport.height));
		cb.CopyToDevice();
	}

	CTexture* pTargetRT = pRenderView->GetColorTarget();
	CTexture* pTargetDS = CRendererResources::CreateDepthTarget(pTargetRT->GetWidth(), pTargetRT->GetHeight(), ColorF(Clr_FarPlane_Rev.r, 1, 0, 0), eTF_Unknown);

	CClearSurfacePass::Execute(pTargetDS, CLEAR_ZBUFFER | CLEAR_STENCIL, 0.0f, 1);
	CClearSurfacePass::Execute(pTargetRT, ColorF(0.2f, 0.2f, 0.2f, 1.0f));

	m_debugViewPass.ExchangeRenderTarget(0, pTargetRT);
	m_debugViewPass.ExchangeDepthTarget(pTargetDS);

	m_debugViewPass.SetFlags(CSceneRenderPass::ePassFlags_VrProjectionPass);

	// Prepare ========================================================================
	auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();
	m_debugViewPass.PrepareRenderPassForUse(commandList);

	if (bViewOverdraw)
	{
		const int32 renderWidth  = pRenderView->GetRenderResolution()[0];
		const int32 renderHeight = pRenderView->GetRenderResolution()[1];
		const uint32 numPixels = renderWidth * renderHeight;

		if (m_overdrawCount.IsAvailable() && ((CRenderer::CV_r_OverdrawComplexity == 0) || (m_overdrawCount.GetElementCount() != numPixels)))
			m_overdrawCount.Release();
		if (m_overdrawDepth.IsAvailable() && ((CRenderer::CV_r_OverdrawComplexity == 0) || (m_overdrawDepth.GetElementCount() != numPixels)))
			m_overdrawDepth.Release();

		if (!m_overdrawCount.IsAvailable() && (CRenderer::CV_r_OverdrawComplexity != 0))
			m_overdrawCount.Create(numPixels, 4, DXGI_FORMAT_R32_UINT, CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS, nullptr);
		if (!m_overdrawDepth.IsAvailable() && (CRenderer::CV_r_OverdrawComplexity != 0))
			m_overdrawDepth.Create(numPixels, 4, DXGI_FORMAT_R32_UINT, CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS, nullptr);

		if (!m_overdrawStats.IsAvailable())
			m_overdrawStats.Create(  4, 4, DXGI_FORMAT_R32_UINT, CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS, nullptr);
		if (!m_overdrawHisto.IsAvailable())
			m_overdrawHisto.Create(256, 4, DXGI_FORMAT_R32_UINT, CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS, nullptr);

		{
			// Full clear
			const ColorI nulls = { 0, 0, 0, 0 };

			commandList.GetComputeInterface()->ClearUAV(m_overdrawCount.GetDevBuffer()->LookupUAV(EDefaultResourceViews::UnorderedAccess), nulls, 0, nullptr);
			commandList.GetComputeInterface()->ClearUAV(m_overdrawDepth.GetDevBuffer()->LookupUAV(EDefaultResourceViews::UnorderedAccess), nulls, 0, nullptr);
			commandList.GetComputeInterface()->ClearUAV(m_overdrawStats.GetDevBuffer()->LookupUAV(EDefaultResourceViews::UnorderedAccess), nulls, 0, nullptr);
			commandList.GetComputeInterface()->ClearUAV(m_overdrawHisto.GetDevBuffer()->LookupUAV(EDefaultResourceViews::UnorderedAccess), nulls, 0, nullptr);
		}

		if (bViewODZPrePass)
		{
			// Execute ========================================================================
			auto& renderItemDrawer = pRenderView->GetDrawer();
			renderItemDrawer.InitDrawSubmission();

			m_debugViewPass.BeginExecution(m_graphicsPipeline);
			m_debugViewPass.SetupDrawContext(StageID, ePass_DebugViewOverdraw, TTYPE_DEBUG, FB_ZPREPASS);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_ZPREPASS_NEAREST);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_ZPREPASS);
			m_debugViewPass.EndExecution();

			renderItemDrawer.JobifyDrawSubmission();
			renderItemDrawer.WaitForDrawSubmission();

			{
				// Clear without dumping zprepass values
				const ColorI nulls = { 0, 0, 0, 0 };

				commandList.GetComputeInterface()->ClearUAV(m_overdrawCount.GetDevBuffer()->LookupUAV(EDefaultResourceViews::UnorderedAccess), nulls, 0, nullptr);
				commandList.GetComputeInterface()->ClearUAV(m_overdrawStats.GetDevBuffer()->LookupUAV(EDefaultResourceViews::UnorderedAccess), nulls, 0, nullptr);
				commandList.GetComputeInterface()->ClearUAV(m_overdrawHisto.GetDevBuffer()->LookupUAV(EDefaultResourceViews::UnorderedAccess), nulls, 0, nullptr);
			}
		}
	}

	// NOTE: no more external state changes in here, everything should have been setup
	{
		// Execute ========================================================================
		auto& renderItemDrawer = pRenderView->GetDrawer();
		renderItemDrawer.InitDrawSubmission();
		
		CMotionBlurPredicate mbPredicate;
		CZPrePassPredicate zpPredicate;

		EPass passID;
		if (bViewWireframe)
			passID = ePass_DebugViewWireframe;
		else if (bViewOverdraw)
			passID = ePass_DebugViewOverdraw;
		else
			passID = ePass_DebugViewSolid;
		
		{
			int nearestNum            = pRenderView->GetRenderItems(EFSLIST_NEAREST_OBJECTS).size();
 			int nearestVelocity       = pRenderView->FindRenderListSplit(mbPredicate, EFSLIST_NEAREST_OBJECTS, 0, nearestNum);
			int nearestNoZPre         = pRenderView->FindRenderListSplit(zpPredicate, EFSLIST_NEAREST_OBJECTS, 0, nearestVelocity);
			int nearestVelocityNoZPre = pRenderView->FindRenderListSplit(zpPredicate, EFSLIST_NEAREST_OBJECTS, nearestVelocity, nearestNum);

			int generalNum            = pRenderView->GetRenderItems(EFSLIST_GENERAL).size();
			int generalVelocity       = pRenderView->FindRenderListSplit(mbPredicate, EFSLIST_GENERAL, 0, generalNum);
			int generalNoZPre         = pRenderView->FindRenderListSplit(zpPredicate, EFSLIST_GENERAL, 0, generalVelocity);
			int generalVelocityNoZPre = pRenderView->FindRenderListSplit(zpPredicate, EFSLIST_GENERAL, generalVelocity, generalNum);

			m_debugViewPass.BeginExecution(m_graphicsPipeline);
			m_debugViewPass.SetupDrawContext(StageID, passID, TTYPE_DEBUG, FB_Z, FB_ZPREPASS);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_NEAREST_OBJECTS, 0, nearestNoZPre);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_GENERAL, 0, generalNoZPre);
			m_debugViewPass.EndExecution();

			m_debugViewPass.BeginExecution(m_graphicsPipeline);
			m_debugViewPass.SetupDrawContext(StageID, passID, TTYPE_DEBUG, FB_Z | FB_ZPREPASS);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_NEAREST_OBJECTS, nearestNoZPre, nearestVelocity);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_GENERAL, generalNoZPre, generalVelocity);
			m_debugViewPass.EndExecution();

			m_debugViewPass.BeginExecution(m_graphicsPipeline);
			m_debugViewPass.SetupDrawContext(StageID, passID, TTYPE_DEBUG, FB_Z, FB_ZPREPASS);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_NEAREST_OBJECTS, nearestVelocity, nearestVelocityNoZPre);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_GENERAL, generalVelocity, generalVelocityNoZPre);
			m_debugViewPass.EndExecution();

			m_debugViewPass.BeginExecution(m_graphicsPipeline);
			m_debugViewPass.SetupDrawContext(StageID, passID, TTYPE_DEBUG, FB_Z | FB_ZPREPASS);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_NEAREST_OBJECTS, nearestVelocityNoZPre, nearestNum);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_GENERAL, generalVelocityNoZPre, generalNum);
			m_debugViewPass.EndExecution();
		}
		
		{
			int nearestFNum    = pRenderView->GetRenderItems(EFSLIST_FORWARD_OPAQUE_NEAREST).size();
			int nearestFNoZPre = pRenderView->FindRenderListSplit(zpPredicate, EFSLIST_FORWARD_OPAQUE_NEAREST, 0, nearestFNum);

			int generalFNum    = pRenderView->GetRenderItems(EFSLIST_FORWARD_OPAQUE).size();
			int generalFNoZPre = pRenderView->FindRenderListSplit(zpPredicate, EFSLIST_FORWARD_OPAQUE, 0, generalFNum);

			m_debugViewPass.BeginExecution(m_graphicsPipeline);
			m_debugViewPass.SetupDrawContext(StageID, passID, TTYPE_DEBUG, FB_GENERAL | FB_TILED_FORWARD, FB_ZPREPASS);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_FORWARD_OPAQUE_NEAREST, 0, nearestFNoZPre);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_FORWARD_OPAQUE, 0, generalFNoZPre);
			m_debugViewPass.EndExecution();

			m_debugViewPass.BeginExecution(m_graphicsPipeline);
			m_debugViewPass.SetupDrawContext(StageID, passID, TTYPE_DEBUG, FB_GENERAL | FB_TILED_FORWARD | FB_ZPREPASS);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_FORWARD_OPAQUE_NEAREST, nearestFNoZPre, nearestFNum);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_FORWARD_OPAQUE, generalFNoZPre, generalFNum);
			m_debugViewPass.EndExecution();
		}

		{
			m_debugViewPass.BeginExecution(m_graphicsPipeline);
			m_debugViewPass.SetupDrawContext(StageID, passID, TTYPE_DEBUG, FB_GENERAL);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_TRANSP_BW);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_TRANSP_AW);
			m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_TRANSP_NEAREST);
			m_debugViewPass.EndExecution();
		}

		renderItemDrawer.JobifyDrawSubmission();
		renderItemDrawer.WaitForDrawSubmission();
	}

	// Code Modification - Water Wireframe Debug: Ocean and water volume meshes are generated and
	// drawn by the water stage with their own PSOs, so the stage draws them into this debug view.
	if (bViewWireframe)
	{
		if (CWaterStage* pWaterStage = m_graphicsPipeline.GetStage<CWaterStage>())
			pWaterStage->ExecuteDebugWireframe(pTargetRT, pTargetDS);
	}
	// End of Code Modification - Water Wireframe Debug

	if (bViewOverdraw)
	{
		static CCryNameTSCRC techOverdraw("OverdrawComplexity");

		m_resolvePass.SetCustomViewport(rViewport);

		if (m_resolvePass.IsDirty(pTargetRT->GetID()))
		{
			m_resolvePass.SetTechnique(CShaderMan::s_shPostEffects, techOverdraw, 0);
			m_resolvePass.SetRenderTarget(0, pTargetRT);
			m_resolvePass.SetState(GS_NODEPTHTEST);

			// A buffer the same dimension as the Depth-Target
			m_resolvePass.SetBuffer(2, &m_overdrawCount, EDefaultResourceViews::UnorderedAccess, EShaderStage_Pixel);
			m_resolvePass.SetBuffer(3, &m_overdrawDepth, EDefaultResourceViews::UnorderedAccess, EShaderStage_Pixel);
			m_resolvePass.SetBuffer(4, &m_overdrawStats, EDefaultResourceViews::UnorderedAccess, EShaderStage_Pixel);
			m_resolvePass.SetBuffer(5, &m_overdrawHisto, EDefaultResourceViews::UnorderedAccess, EShaderStage_Pixel);
		}

		static CCryNameR overdrawViewMode("overdrawViewMode");
		static CCryNameR overdrawViewParm("overdrawViewParm");

		m_resolvePass.BeginConstantUpdate();
		m_resolvePass.SetConstant(overdrawViewMode, Vec4(2, std::abs(CRenderer::CV_r_OverdrawComplexity), float(rViewport.width), float(rViewport.height)), eHWSC_Pixel);
		m_resolvePass.SetConstant(overdrawViewParm, Vec4(CRenderer::CV_r_OverdrawComplexityBluePoint, CRenderer::CV_r_OverdrawComplexitySmoothness, CRenderer::CV_r_OverdrawComplexityCompression, 0), eHWSC_Pixel);

		m_resolvePass.Execute();
	}

	SAFE_RELEASE(pTargetDS);

	return true;
}

void CSceneCustomStage::ExecuteSelectionHighlight()
{
	FUNCTION_PROFILER_RENDERER();

	CD3D9Renderer* pRenderer = gcpRendD3D;
	CRenderView* pRenderView = RenderView();

	// first check if we actually have anything worth drawing
	uint32 numItems = pRenderView->GetRenderItems(EFSLIST_HIGHLIGHT).size();
	if (numItems == 0)
		return;

	// update our depth texture here
	CTexture* pTargetRT = m_graphicsPipelineResources.m_pTexSceneSelectionIDs;
	CTexture* pTargetDS = CRendererResources::CreateDepthTarget(pTargetRT->GetWidth(), pTargetRT->GetHeight(), ColorF(Clr_FarPlane_Rev.r, 1, 0, 0), eTF_Unknown);

	CClearSurfacePass::Execute(pTargetDS, CLEAR_ZBUFFER | CLEAR_STENCIL, Clr_FarPlane_Rev.r, 1);
	CClearSurfacePass::Execute(pTargetRT, ColorF(0.0f, 0.0f, 0.0f, 0.0f));

	m_selectionIDPass.ExchangeRenderTarget(0, pTargetRT);
	m_selectionIDPass.ExchangeDepthTarget(pTargetDS);

	// NOTE: no more external state changes in here, everything should have been setup
	{
		// Prepare ========================================================================
		auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();
		m_selectionIDPass.PrepareRenderPassForUse(commandList);

		// Execute ========================================================================
		auto& renderItemDrawer = pRenderView->GetDrawer();
		renderItemDrawer.InitDrawSubmission();

		CHighlightPredicate highlightPredicate;
		CSelectionPredicate selectionPredicate;

		uint32 startHighlight = pRenderView->FindRenderListSplit(highlightPredicate, EFSLIST_HIGHLIGHT, 0, numItems);
		uint32 startSelected  = pRenderView->FindRenderListSplit(selectionPredicate, EFSLIST_HIGHLIGHT, 0, startHighlight);

		// First pass, draw selected object IDs
		m_selectionIDPass.BeginExecution(m_graphicsPipeline);
		m_selectionIDPass.SetupDrawContext(StageID, ePass_SelectionIDs, TTYPE_DEBUG, FB_GENERAL);
		m_selectionIDPass.DrawRenderItems(pRenderView, EFSLIST_HIGHLIGHT, startSelected, numItems);
		m_selectionIDPass.EndExecution();

		renderItemDrawer.JobifyDrawSubmission();
		renderItemDrawer.WaitForDrawSubmission();
	}

	// Now, we use the selection ID texture to alpha composite highlights and outlines on our scene
	static CCryNameTSCRC techSilhouette("SelectionSilhouetteHighlight");

	CTexture* pTargetTex = pRenderView->GetColorTarget();
	if (m_highlightPass.IsDirty(pTargetTex->GetID()))
	{
		m_highlightPass.SetTechnique(CShaderMan::s_shPostEffects, techSilhouette, 0);
		m_highlightPass.SetRenderTarget(0, pTargetTex);
		m_highlightPass.SetState(GS_NODEPTHTEST | GS_BLDST_ONEMINUSSRCALPHA | GS_BLSRC_SRCALPHA);
		m_highlightPass.SetTextureSamplerPair(0, pTargetRT, EDefaultResourceViews::Default);
		m_highlightPass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
	}

	static CCryNameR highlightColorName("highlightColor");
	static CCryNameR selectionColorName("selectionColor");
	static CCryNameR ghostAlphaName("ghostAlpha");
	static CCryNameR outlineName("outlineWidth");

	m_highlightPass.BeginConstantUpdate();
	m_highlightPass.SetConstant(highlightColorName, pRenderer->GetHighlightColor().toVec4(), eHWSC_Pixel);
	m_highlightPass.SetConstant(selectionColorName, pRenderer->GetSelectionColor().toVec4(), eHWSC_Pixel);
	m_highlightPass.SetConstant(ghostAlphaName, Vec4(pRenderer->GetHighlightParams().y), eHWSC_Pixel);
	m_highlightPass.SetConstant(outlineName, Vec4(pRenderer->GetHighlightParams().x), eHWSC_Vertex);

	m_highlightPass.Execute();

	SAFE_RELEASE(pTargetDS);
}

// Code Modification - Anime Outline Pipeline: Render one shared mask for all marked materials,
// then resolve exterior silhouettes and selective depth/normal contours in LDR. Geometry features
// remain readable while material IDs alone cannot create arbitrary lines.
void CSceneCustomStage::ExecuteAnimeOutline(CTexture* pOutputTarget)
{
	FUNCTION_PROFILER_RENDERER();

	// Code Modification - Anime Outline GBuffer Debug Isolation: Technical GBuffer views must stay
	// authoritative; the outline copies the composed scene, which would replace those diagnostics.
	if (CRenderer::CV_r_DeferredShadingDebugGBuffer != 0)
		return;
	// End of Code Modification - Anime Outline GBuffer Debug Isolation

	if (!CRenderer::CV_r_AnimeOutline || !m_pAnimeOutlineMask || !pOutputTarget)
		return;

	CRenderView* pRenderView = RenderView();
	const uint32 numItems = pRenderView->GetRenderItems(EFSLIST_ANIME_OUTLINE).size();
	if (numItems == 0)
		return;
	// Code Modification - Anime Outline DLSS HDR: Composite once per frame.
	if (m_animeOutlineCompositedFrameId == pRenderView->GetFrameId())
		return;
	m_animeOutlineCompositedFrameId = pRenderView->GetFrameId();
	// End of Code Modification - Anime Outline DLSS HDR

	PROFILE_LABEL_SCOPE("ANIME_OUTLINE");

	// A private depth target mirrors the reliable editor-selection path without comparing against
	// scene depth produced by a different projection or post-AA state.
	CTexture* pMaskDepth = CRendererResources::CreateDepthTarget(
		m_pAnimeOutlineMask->GetWidth(), m_pAnimeOutlineMask->GetHeight(),
		ColorF(Clr_FarPlane_Rev.r, 1.0f, 0.0f, 0.0f), eTF_Unknown);

	// Code Modification - Anime Outline Depth Lifetime: CreateDepthTarget can return a pooled surface
	// that still contains samples from an earlier frame. Clear both attachments before drawing so
	// camera motion and stationary frames cannot reject current geometry.
	CClearSurfacePass::Execute(pMaskDepth, CLEAR_ZBUFFER | CLEAR_STENCIL, Clr_FarPlane_Rev.r, 1);
	CClearSurfacePass::Execute(m_pAnimeOutlineMask, Clr_Transparent);
	// End of Code Modification - Anime Outline Depth Lifetime

	m_animeOutlineMaskPass.ExchangeRenderTarget(0, m_pAnimeOutlineMask);
	m_animeOutlineMaskPass.ExchangeDepthTarget(pMaskDepth);
	m_animeOutlineMaskPass.SetViewport(pRenderView->GetViewport());

	{
		auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();
		m_animeOutlineMaskPass.PrepareRenderPassForUse(commandList);

		auto& renderItemDrawer = pRenderView->GetDrawer();
		renderItemDrawer.InitDrawSubmission();

		m_animeOutlineMaskPass.BeginExecution(m_graphicsPipeline);
		m_animeOutlineMaskPass.SetupDrawContext(StageID, ePass_AnimeOutlineMask, TTYPE_DEBUG, FB_GENERAL);
		m_animeOutlineMaskPass.DrawRenderItems(pRenderView, EFSLIST_ANIME_OUTLINE, 0, numItems);
		m_animeOutlineMaskPass.EndExecution();

		renderItemDrawer.JobifyDrawSubmission();
		renderItemDrawer.WaitForDrawSubmission();
	}

	static CCryNameTSCRC techniqueName("AnimeOutlineResolve");
	CTexture* pSceneNormals = m_graphicsPipelineResources.m_pTexSceneNormalsMap;
	// Code Modification - Anime Outline Model Color: The resolve cannot sample its active render
	// target directly. Copy the completed scene only when color adaptation is requested, preserving
	// the established black-outline cost and behavior when the control is zero. The display-space
	// source target is only a temporary of PostAA, which has not started when this pass runs.
	const float modelColorAmount = clamp_tpl(CRenderer::CV_r_AnimeOutlineModelColor, 0.0f, 1.0f);
	CTexture* pModelColorSource = CRendererResources::s_ptexBlack;
	CTexture* pModelColorCopy = m_graphicsPipelineResources.m_pTexDisplayTargetSrc;
	if (modelColorAmount > 0.0001f && pModelColorCopy && pOutputTarget != pModelColorCopy &&
	    CTexture::IsTextureExist(pModelColorCopy))
	{
		m_animeOutlineModelColorCopyPass.Execute(pOutputTarget, pModelColorCopy);
		pModelColorSource = pModelColorCopy;
	}
	// End of Code Modification - Anime Outline Model Color

	if (m_animeOutlineResolvePass.IsDirty(pOutputTarget->GetID(), m_pAnimeOutlineMask->GetID(),
	                                      pSceneNormals->GetID(), pModelColorSource->GetID()))
	{
		m_animeOutlineResolvePass.SetTechnique(CShaderMan::s_shPostEffects, techniqueName, 0);
		m_animeOutlineResolvePass.SetRenderTarget(0, pOutputTarget);
		m_animeOutlineResolvePass.SetState(GS_NODEPTHTEST | GS_BLDST_ONEMINUSSRCALPHA | GS_BLSRC_SRCALPHA);
		// Internal contours reconstruct relative world positions from the packed mask depth.
		m_animeOutlineResolvePass.SetRequirePerViewConstantBuffer(true);
		m_animeOutlineResolvePass.SetTextureSamplerPair(0, m_pAnimeOutlineMask, EDefaultSamplerStates::PointClamp);
		// Code Modification - Anime Smooth Seams: Read the existing full-precision GBuffer normal
		// without changing any channel of the proven outline mask.
		m_animeOutlineResolvePass.SetTextureSamplerPair(1, pSceneNormals, EDefaultSamplerStates::PointClamp);
		// End of Code Modification - Anime Smooth Seams
		// Code Modification - Anime Outline Reconstruction: Bilinear sampling is used only for the
		// copied model color; packed depth keeps the point sampler so it is never interpolated.
		m_animeOutlineResolvePass.SetTextureSamplerPair(2, pModelColorSource, EDefaultSamplerStates::LinearClamp);
		// End of Code Modification - Anime Outline Reconstruction
		m_animeOutlineResolvePass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
	}

	static CCryNameR outlineParamsName("animeOutlineParams");
	static CCryNameR outlineInternalParamsName("animeOutlineInternalParams");
	static CCryNameR outlineSmoothParamsName("animeOutlineSmoothParams");
	static CCryNameR outlineColorParamsName("animeOutlineColorParams");
	static CCryNameR outlineEdgeParamsName("animeOutlineEdgeParams");
	static CCryNameR outlineDistanceParamsName("animeOutlineDistanceParams");
	static CCryNameR edgeHighlightParamsName("animeEdgeHighlightParams");
	static CCryNameR edgeHighlightColorName("animeEdgeHighlightColor");

	const float maskWidth = float(m_pAnimeOutlineMask->GetWidth());
	const float maskHeight = float(m_pAnimeOutlineMask->GetHeight());
	// Code Modification - Anime Outline Resolution Scale: The authored width is defined at 2160p.
	// Scaling by render height preserves the same apparent character-space width at 1080p and 4K.
	const float thickness = max(CRenderer::CV_r_AnimeOutlineThickness, 0.0f) * (maskHeight / 2160.0f);
	// End of Code Modification - Anime Outline Resolution Scale
	const float opacity = clamp_tpl(CRenderer::CV_r_AnimeOutlineOpacity, 0.0f, 1.0f);
	const float internalOcclusionEnabled = CRenderer::CV_r_AnimeOutlineInternalOcclusion ? 1.0f : 0.0f;
	// Code Modification - Anime Outline Artistic Scale: Projected depth requires very small raw
	// thresholds, so expose a normalized range that is practical to tune in the console and presets.
	const float normalizedOcclusionThreshold = clamp_tpl(CRenderer::CV_r_AnimeOutlineOcclusionThreshold, 0.0f, 1.0f);
	const float occlusionThreshold = 0.0001f + normalizedOcclusionThreshold * 0.0099f;
	const float smoothSeamsAmount = clamp_tpl(CRenderer::CV_r_AnimeOutlineSmoothSeams, 0.0f, 1.0f);
	const float modelColorBrightness = clamp_tpl(CRenderer::CV_r_AnimeOutlineModelColorBrightness, 0.0f, 1.0f);
	const float modelColorSaturation = clamp_tpl(CRenderer::CV_r_AnimeOutlineModelColorSaturation, 0.0f, 2.0f);
	// Code Modification - Anime Outline Edge Controls: Internal thickness follows the same 2160p
	// reference scale as the exterior line, while thresholds remain dimensionless and resolution-safe.
	const float internalThickness = max(CRenderer::CV_r_AnimeOutlineInternalThickness, 0.0f) * (maskHeight / 2160.0f);
	const float normalEdgeThreshold = clamp_tpl(CRenderer::CV_r_AnimeOutlineNormalEdgeThreshold, 0.0f, 1.0f);
	const float viewAngleCompensation = clamp_tpl(CRenderer::CV_r_AnimeOutlineViewAngleCompensation, 0.0f, 1.0f);
	// Code Modification - Anime Internal Outline Distance Fade: Sanitize the artist range before it
	// reaches smoothstep so equal or reversed distances cannot produce undefined shader behavior.
	const float internalFadeStart = max(CRenderer::CV_r_AnimeOutlineInternalFadeStart, 0.0f);
	const float internalFadeEnd = max(CRenderer::CV_r_AnimeOutlineInternalFadeEnd, internalFadeStart + 0.001f);
	const float internalMinOpacity = clamp_tpl(CRenderer::CV_r_AnimeOutlineInternalMinOpacity, 0.0f, 1.0f);
	// End of Code Modification - Anime Internal Outline Distance Fade
	// End of Code Modification - Anime Outline Edge Controls
	// End of Code Modification - Anime Outline Artistic Scale
	// Code Modification - Anime Edge Highlight: Width uses the same 2160p authoring reference as
	// the dark outline. The master switch reaches the shader explicitly so mode zero bypasses the
	// neighborhood rings rather than merely making their result transparent.
	const float edgeHighlightEnabled = CRenderer::CV_r_AnimeEdgeHighlight ? 1.0f : 0.0f;
	const float edgeHighlightWidth = max(CRenderer::CV_r_AnimeEdgeHighlightWidth, 0.0f) * (maskHeight / 2160.0f);
	const float edgeHighlightOpacity = clamp_tpl(CRenderer::CV_r_AnimeEdgeHighlightOpacity, 0.0f, 1.0f);
	const float edgeHighlightSoftness = clamp_tpl(CRenderer::CV_r_AnimeEdgeHighlightSoftness, 0.0f, 1.0f);
	// End of Code Modification - Anime Edge Highlight

	m_animeOutlineResolvePass.BeginConstantUpdate();
	m_animeOutlineResolvePass.SetConstant(outlineParamsName,
		Vec4(thickness / maskWidth, thickness / maskHeight, float(CRenderer::CV_r_AnimeOutline), opacity), eHWSC_Pixel);
	m_animeOutlineResolvePass.SetConstant(outlineInternalParamsName,
		Vec4(internalOcclusionEnabled, occlusionThreshold, 1.0f / maskWidth, 1.0f / maskHeight), eHWSC_Pixel);
	m_animeOutlineResolvePass.SetConstant(outlineSmoothParamsName,
		Vec4(smoothSeamsAmount, 0.9985f, occlusionThreshold * 2.0f, modelColorAmount), eHWSC_Pixel);
	m_animeOutlineResolvePass.SetConstant(outlineColorParamsName,
		Vec4(modelColorBrightness, modelColorSaturation, 0.0f, 0.0f), eHWSC_Pixel);
	m_animeOutlineResolvePass.SetConstant(outlineEdgeParamsName,
		Vec4(normalEdgeThreshold, viewAngleCompensation, internalThickness / maskWidth, internalThickness / maskHeight), eHWSC_Pixel);
	m_animeOutlineResolvePass.SetConstant(outlineDistanceParamsName,
		Vec4(internalFadeStart, internalFadeEnd, internalMinOpacity, 0.0f), eHWSC_Pixel);
	m_animeOutlineResolvePass.SetConstant(edgeHighlightParamsName,
		Vec4(edgeHighlightWidth / maskWidth, edgeHighlightWidth / maskHeight, edgeHighlightOpacity, edgeHighlightEnabled), eHWSC_Pixel);
	m_animeOutlineResolvePass.SetConstant(edgeHighlightColorName,
		Vec4(clamp_tpl(CRenderer::CV_r_AnimeEdgeHighlightColorR, 0.0f, 1.0f),
		     clamp_tpl(CRenderer::CV_r_AnimeEdgeHighlightColorG, 0.0f, 1.0f),
		     clamp_tpl(CRenderer::CV_r_AnimeEdgeHighlightColorB, 0.0f, 1.0f),
		     edgeHighlightSoftness), eHWSC_Pixel);
	m_animeOutlineResolvePass.Execute();

	SAFE_RELEASE(pMaskDepth);
}
// End of Code Modification - Anime Outline Pipeline

void CSceneCustomStage::ExecuteSilhouettePass()
{
	FUNCTION_PROFILER_RENDERER();

	CRenderView* pRenderView = RenderView();

	if (!pRenderView->HasRenderItems(EFSLIST_CUSTOM, FB_CUSTOM_RENDER))
		return;

	auto prevPipelineFlags = m_graphicsPipeline.GetPipelineFlags();

	{
		CClearSurfacePass::Execute(m_graphicsPipelineResources.m_pTexSceneNormalsMap, Clr_Transparent);

		// Prepare ========================================================================
		auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();
		m_silhouetteMaskPass.PrepareRenderPassForUse(commandList);

		// Execute ========================================================================
		auto& renderItemDrawer = pRenderView->GetDrawer();
		renderItemDrawer.InitDrawSubmission();

		m_silhouetteMaskPass.BeginExecution(m_graphicsPipeline);
		m_silhouetteMaskPass.SetupDrawContext(StageID, ePass_Silhouette, TTYPE_CUSTOMRENDERPASS, FB_CUSTOM_RENDER);
		m_silhouetteMaskPass.DrawRenderItems(pRenderView, EFSLIST_CUSTOM);
		m_silhouetteMaskPass.EndExecution();

		renderItemDrawer.JobifyDrawSubmission();
		renderItemDrawer.WaitForDrawSubmission();
	}

	m_graphicsPipeline.SetPipelineFlags(prevPipelineFlags);
}

void CSceneCustomStage::ExecuteHelpers()
{
	FUNCTION_PROFILER_RENDERER();

	CRenderView* pRenderView = RenderView();

	// first check if we actually have anything worth drawing
	if (!pRenderView->HasRenderItems(EFSLIST_DEBUG_HELPER, FB_GENERAL))
		return;

	{
		CTypedConstantBuffer<HLSL_PerPassConstantBuffer_Custom, 256> cb(m_pPerPassConstantBuffer);
		cb->CP_Custom_ViewMode = Vec4(0.f, 0.f, 0.f, 0.f);
		cb.CopyToDevice();
	}

	// Prepare ========================================================================
	auto& RESTRICT_REFERENCE commandList = GetDeviceObjectFactory().GetCoreCommandList();
	m_debugViewPass.PrepareRenderPassForUse(commandList);

	// Execute ========================================================================
	auto& renderItemDrawer = pRenderView->GetDrawer();
	renderItemDrawer.InitDrawSubmission();

	m_debugViewPass.BeginExecution(m_graphicsPipeline);
	m_debugViewPass.SetupDrawContext(StageID, ePass_DebugViewSolid, TTYPE_DEBUG, FB_GENERAL);
	m_debugViewPass.DrawRenderItems(pRenderView, EFSLIST_DEBUG_HELPER);
	m_debugViewPass.EndExecution();

	renderItemDrawer.JobifyDrawSubmission();
	renderItemDrawer.WaitForDrawSubmission();
}
