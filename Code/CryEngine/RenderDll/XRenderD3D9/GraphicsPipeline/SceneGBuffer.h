// Copyright 2015-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "Common/GraphicsPipelineStage.h"
#include "Common/GraphicsPipelineStateSet.h"
#include "Common/SceneRenderPass.h"
#include "Common/FullscreenPass.h"

struct SGraphicsPipelineStateDescription;

class CSceneGBufferStage : public CGraphicsPipelineStage
{
public:
	enum EExecutionMode
	{
		eZPassMode_Off                = 0,
		eZPassMode_GBufferOnly        = 1,
		eZPassMode_PartialZPrePass    = 2,
		eZPassMode_DiscardingZPrePass = 3,
		eZPassMode_FullZPrePass       = 4
	};

	static const EGraphicsPipelineStage StageID = eStage_SceneGBuffer;

	enum EPerPassTexture
	{
		ePerPassTexture_PerlinNoiseMap = 25,
		ePerPassTexture_WindGrid,
		ePerPassTexture_TerrainElevMap,
		ePerPassTexture_TerrainNormMap,
		ePerPassTexture_TerrainBaseMap,
		ePerPassTexture_NormalsFitting,

		ePerPassTexture_SceneLinearDepth = 32,
	};

	enum EPass : uint8
	{
		// limit: MAX_PIPELINE_SCENE_STAGE_PASSES
		ePass_FullGBufferFill  = 0,
		ePass_DepthBufferFill  = 1,
		ePass_AttrGBufferFill  = 2,
		ePass_MicroGBufferFill = 3,
		// Code Modification - Hair Buffer Visualization: Draws blended hair into the r_DebugGBuffer view.
		ePass_HairBufferView   = 4,
		// End of Code Modification - Hair Buffer Visualization

		ePass_Count
	};

	static_assert(ePass_Count <= MAX_PIPELINE_SCENE_STAGE_PASSES,
		"The pipeline-state array is unable to carry as much pass-permutation as defined here!");

	CSceneGBufferStage(CGraphicsPipeline& graphicsPipeline);

	void Init() final;
	void Update() final;
	bool UpdatePerPassResourceSet() final;
	bool UpdateRenderPasses() final;

	bool IsStageActive(EShaderRenderingFlags flags) const final
	{
		// TODO: GBuffer shouldn't be responsible for ZPrePass
	//	if (flags & EShaderRenderingFlags::SHDF_FORWARD_MINIMAL)
	//		return false;

		return true;
	}

	void Execute();
	void ExecuteMinimumZpass();
	// Code Modification - Ocean Planar Reflection Depth Bridge: Mode 2 records a regular-projection depth field without replacing the clipped final reflection depth.
	void ExecuteMinimumZpass(CTexture* pDepthTarget);
	// End of Code Modification - Ocean Planar Reflection Depth Bridge
	// Code Modification - Planar Reflection Mini GBuffer: Recursive planar pipelines need reflected depth and material attributes before SSDO, HMAO, volumetric fog, and forward lighting execute.
	bool ExecutePlanarReflectionGBuffer();
	// End of Code Modification - Planar Reflection Mini GBuffer
	void ExecuteMicroGBuffer();
	void ExecuteGBufferVisualization();

	bool CreatePipelineStates(DevicePipelineStatesArray* pStateArray, const SGraphicsPipelineStateDescription& stateDesc, CGraphicsPipelineStateLocalCache* pStateCache);
	bool CreatePipelineState(const SGraphicsPipelineStateDescription& desc, EPass passID, CDeviceGraphicsPSOPtr& outPSO);

	bool IsGBufferVisualizationEnabled() const { return CRendererCVars::CV_r_DeferredShadingDebugGBuffer > 0; }

private:
	bool UpdatePerPassResources(bool bOnInit);

	void ExecuteDepthPrepass();
	void ExecuteSceneOpaque();
	void ExecuteSceneOverlays();
	// Code Modification - Hair Buffer Visualization
	void ExecuteHairBufferVisualization();
	// End of Code Modification - Hair Buffer Visualization

public:
	// Code Modification - Planar Reflection Clip Plane Depth: Supplies the water-surface plane
	// so the GBuffer and Z prepass can reject fragments the oblique projection only partly
	// removes. An all-zero plane, or bEnable false, restores unclipped behaviour.
	void SetPlanarReflectionClipPlane(const Vec4& plane, bool bEnable);

private:
	CDeviceResourceSetPtr    m_pPerPassResourceSet;
	CDeviceResourceSetDesc   m_perPassResources;
	CConstantBufferPtr       m_pPerPassConstantBuffer;
	Vec4                     m_planarReflectionClipPlane = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
	bool                     m_bPlanarReflectionClipPlane = false;
	// End of Code Modification - Planar Reflection Clip Plane Depth
	CDeviceResourceLayoutPtr m_pResourceLayout;

	CSceneRenderPass         m_depthPrepass;
	CSceneRenderPass         m_opaquePass;
	CSceneRenderPass         m_opaqueVelocityPass;
	CSceneRenderPass         m_overlayPass;
	CSceneRenderPass         m_microGBufferPass;
	// Code Modification - Hair Buffer Visualization: Submitted only while r_DebugGBuffer is active.
	CSceneRenderPass         m_hairBufferViewPass;
	// End of Code Modification - Hair Buffer Visualization

	CFullscreenPass          m_passBufferVisualization;
};
