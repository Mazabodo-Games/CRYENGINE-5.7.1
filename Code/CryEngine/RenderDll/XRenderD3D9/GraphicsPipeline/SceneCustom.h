// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "Common/GraphicsPipelineStage.h"
#include "Common/GraphicsPipelineStateSet.h"
#include "Common/SceneRenderPass.h"
#include "Common/FullscreenPass.h"
// Code Modification - Anime Outline Model Color: The resolve copies the scene before sampling it.
#include "Common/UtilityPasses.h"
// End of Code Modification - Anime Outline Model Color
#include "SceneGBuffer.h"

struct SGraphicsPipelineStateDescription;

class CSceneCustomStage : public CGraphicsPipelineStage
{
	enum EPerPassTexture
	{
		ePerPassTexture_PerlinNoiseMap   = CSceneGBufferStage::ePerPassTexture_PerlinNoiseMap,
		ePerPassTexture_TerrainElevMap   = CSceneGBufferStage::ePerPassTexture_TerrainElevMap,
		ePerPassTexture_WindGrid         = CSceneGBufferStage::ePerPassTexture_WindGrid,
		ePerPassTexture_TerrainNormMap   = CSceneGBufferStage::ePerPassTexture_TerrainNormMap,
		ePerPassTexture_TerrainBaseMap   = CSceneGBufferStage::ePerPassTexture_TerrainBaseMap,
		ePerPassTexture_NormalsFitting   = CSceneGBufferStage::ePerPassTexture_NormalsFitting,

		ePerPassTexture_SceneLinearDepth = CSceneGBufferStage::ePerPassTexture_SceneLinearDepth,

		ePerPassTexture_PaletteTexelsPerMeter = 33,
	};

public:
	static const EGraphicsPipelineStage StageID = eStage_SceneCustom;

	enum EPass : uint8
	{
		ePass_DebugViewSolid = 0,
		ePass_DebugViewWireframe,
		ePass_DebugViewOverdraw,
		ePass_SelectionIDs, // draw highlighted objects from editor
		ePass_Silhouette,
		// Code Modification - Anime Outline Pipeline: Reserve an isolated pass index so mask PSOs
		// cannot alias editor selection or custom-vision states.
		ePass_AnimeOutlineMask,
		// End of Code Modification - Anime Outline Pipeline

		ePass_Count
	};

	static_assert(ePass_Count <= MAX_PIPELINE_SCENE_STAGE_PASSES,
		"The pipeline-state array is unable to carry as much pass-permutation as defined here!");

public:
	CSceneCustomStage(CGraphicsPipeline& graphicsPipeline);

	bool IsStageActive(EShaderRenderingFlags flags) const final
	{
		if (flags & EShaderRenderingFlags::SHDF_FORWARD_MINIMAL &&
		  !(flags & EShaderRenderingFlags::SHDF_ALLOW_RENDER_DEBUG))
		{
			return false;
		}

		return true;
	}

	void Init() final;
	void Resize(int renderWidth, int renderHeight) final;
	void Update() final;
	bool UpdatePerPassResourceSet() final;
	bool UpdateRenderPasses() final;

	void OnCVarsChanged(const CCVarUpdateRecorder& cvarUpdater) final;

	void ExecuteSilhouettePass();
	void ExecuteHelpers();
	bool ExecuteDebugger();
	void ExecuteSelectionHighlight();
	// Code Modification - Anime Outline Pipeline: Resolve entry point used immediately before PostAA
	// (or its disabled fallback) so the outline receives the selected anti-aliasing.
	void ExecuteAnimeOutline(CTexture* pOutputTarget);
	// End of Code Modification - Anime Outline Pipeline

	bool CreatePipelineStates(DevicePipelineStatesArray* pStateArray, const SGraphicsPipelineStateDescription& stateDesc, CGraphicsPipelineStateLocalCache* pStateCache);
	bool CreatePipelineState(const SGraphicsPipelineStateDescription& desc, EPass passID, CDeviceGraphicsPSOPtr& outPSO);

	bool IsSelectionHighlightEnabled() const { return gEnv->IsEditor() && !gEnv->IsEditorGameMode(); }
	bool IsDebugOverlayEnabled()       const { return CRenderer::CV_e_DebugDraw > 0; }

private:
	bool UpdatePerPassResources(bool bOnInit);

private:
	CDeviceResourceSetDesc   m_perPassResources;
	CDeviceResourceSetPtr    m_pPerPassResourceSet;
	CDeviceResourceLayoutPtr m_pResourceLayout;
	CConstantBufferPtr       m_pPerPassConstantBuffer;

	CSceneRenderPass         m_debugViewPass;
	CSceneRenderPass         m_selectionIDPass;
	CSceneRenderPass         m_silhouetteMaskPass;
	CFullscreenPass          m_highlightPass;
	CFullscreenPass          m_resolvePass;
	// Code Modification - Anime Outline Pipeline: These resources are isolated from editor
	// selection and custom vision so their formats, lifetime, and enable state cannot interfere.
	CSceneRenderPass         m_animeOutlineMaskPass;
	CFullscreenPass          m_animeOutlineResolvePass;
	CStretchRectPass         m_animeOutlineModelColorCopyPass;
	_smart_ptr<CTexture>     m_pAnimeOutlineMask;
	// Code Modification - Anime Outline DLSS HDR: Frame already composited, so a second call site in the same frame
	// (output-size DLSS HDR target first, render-size post chain after) neither redraws the mask nor the line.
	int                      m_animeOutlineCompositedFrameId = -1;
	// End of Code Modification - Anime Outline DLSS HDR
	// End of Code Modification - Anime Outline Pipeline

	CGpuBuffer               m_overdrawCount;
	CGpuBuffer               m_overdrawDepth;
	CGpuBuffer               m_overdrawStats;
	CGpuBuffer               m_overdrawHisto;

	int                      m_samplerPoint;
	int                      m_samplerLinear;
};
