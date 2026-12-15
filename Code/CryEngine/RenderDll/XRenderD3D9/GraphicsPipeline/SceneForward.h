// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "Common/GraphicsPipelineStage.h"
#include "Common/GraphicsPipelineStateSet.h"
#include "Common/SceneRenderPass.h"
#include "Common/FullscreenPass.h"
#include "Common/UtilityPasses.h"
#include "SceneGBuffer.h"

class CSceneForwardStage : public CGraphicsPipelineStage
{
public:
	static const EGraphicsPipelineStage StageID = eStage_SceneForward;

	struct SCloudShadingParams
	{
		Vec4 CloudShadingColorSun;
		Vec4 CloudShadingColorSky;
	};

	// Code Modification - Planar Reflection Forward Policy: Explicit per-view flags distinguish ocean and water-volume captures from unrelated secondary views and route their lighting CVars into shaders.
	struct SPlanarReflectionParams
	{
		Vec4 Params;
		Vec4 Params2;
		Vec4 Params3;
		Vec4 Params4;
		Vec4 ClipPlane;
	};
	// End of Code Modification - Planar Reflection Forward Policy

	enum EPerPassTexture
	{
		ePerPassTexture_PerlinNoiseMap   = CSceneGBufferStage::ePerPassTexture_PerlinNoiseMap,
		ePerPassTexture_TerrainElevMap   = CSceneGBufferStage::ePerPassTexture_TerrainElevMap,
		ePerPassTexture_WindGrid         = CSceneGBufferStage::ePerPassTexture_WindGrid,
		ePerPassTexture_TerrainNormMap   = CSceneGBufferStage::ePerPassTexture_TerrainNormMap,
		ePerPassTexture_TerrainBaseMap   = CSceneGBufferStage::ePerPassTexture_TerrainBaseMap,
		ePerPassTexture_NormalsFitting   = CSceneGBufferStage::ePerPassTexture_NormalsFitting,

		ePerPassTexture_SceneLinearDepth = CSceneGBufferStage::ePerPassTexture_SceneLinearDepth,
	};

public:
	enum EPass : uint8
	{
		// limit: MAX_PIPELINE_SCENE_STAGE_PASSES
		ePass_Forward          = 0,
		ePass_ForwardPrepassed = 1,
		ePass_ForwardRecursive = 2,
		// Code Modification - Ocean Planar Reflection Exclusive Fog: Stable PSO families let clip mode 1 use forward voxel fog while modes 0 and 2 reserve opaque receivers for fullscreen voxel fog.
		ePass_ForwardRecursivePlanarVolumetric = 3,
		ePass_ForwardRecursivePlanarVolumetricForward = 4,
		// End of Code Modification - Ocean Planar Reflection Exclusive Fog
		ePass_ForwardMobile    = 5,

		ePass_Count
	};

	static_assert(ePass_Count <= MAX_PIPELINE_SCENE_STAGE_PASSES,
		"The pipeline-state array is unable to carry as much pass-permutation as defined here!");

public:
	CSceneForwardStage(CGraphicsPipeline& graphicsPipeline);

	void Init() final;
	void Update() final;
	bool UpdatePerPassResourceSet() final;
	bool UpdateRenderPasses() final;

	bool         CreatePipelineStates(DevicePipelineStatesArray* pStateArray, const SGraphicsPipelineStateDescription& stateDesc, CGraphicsPipelineStateLocalCache* pStateCache);
	bool         CreatePipelineState(const SGraphicsPipelineStateDescription& desc,
	                                 CDeviceGraphicsPSOPtr& outPSO,
	                                 EPass passId = ePass_Forward,
	                                 const std::function<void(CDeviceGraphicsPSODesc& psoDesc, const SGraphicsPipelineStateDescription& desc)>&customState = nullptr);

	void         ExecuteOpaque();
	void         ExecuteTransparentBelowWater();
	void         ExecuteTransparentAboveWater();
	void         ExecuteTransparentDepthFixup();
	void         ExecuteTransparentLoRes(int subRes);
	void         ExecuteAfterPostProcessHDR();
	void         ExecuteAfterPostProcessLDR();
	void         ExecuteMobile();
	void         ExecuteMinimum(CTexture* pColorTex, CTexture* pDepthTex);
	// Code Modification - Ocean Planar Reflection Exclusive Fog: Opaque receivers must finish before fullscreen fog, while transparent geometry consumes the local voxel volume afterwards at its own depth.
	void         ExecuteMinimumOpaque(CTexture* pColorTex, CTexture* pDepthTex, bool bPlanarVolumetricFog, bool bPlanarForwardVolumetricFog);
	void         ExecuteMinimumTransparent(CTexture* pColorTex, CTexture* pDepthTex, bool bPlanarVolumetricFog, bool bPlanarForwardVolumetricFog);
	CConstantBufferPtr GetPerPassConstantBuffer() const { return m_pPerPassCB; }
	// End of Code Modification - Ocean Planar Reflection Exclusive Fog
	// Code Modification - Planar Reflection Shadows: Set by the minimum pipeline around the opaque recursive pass when
	// a planar capture rendered its own sun cascades this frame, so that pass samples them per pixel at t59.
	void         SetPlanarSunShadowCascades(bool bEnabled) { m_bPlanarSunShadowCascades = bEnabled; }
	// Copies the capture's sun cascades into the slices of the array bound at t59. Called by the minimum pipeline only
	// after it rendered them; returns false (shadows stay off for this capture) when they cannot be copied.
	bool         CopyPlanarSunShadowCascades(CRenderView* pRenderView);
	// End of Code Modification - Planar Reflection Shadows

	bool IsTransparentLoResEnabled()      const { return CRendererCVars::CV_r_ParticlesHalfRes > 0; }
	bool IsTransparentDepthFixupEnabled() const { return CRendererCVars::CV_r_TranspDepthFixup > 0; }

	void FillCloudShadingParams(SCloudShadingParams& cloudParams, bool enable = true) const;

private:
	bool UpdatePerPassResources(bool bOnInit, bool bShadowMask = true, bool bFog = true);
	void ExecuteTransparent(bool bBelowWater);

private:
	enum EResourcesSubset
	{
		eResSubset_General = BIT(0),
		eResSubset_TiledShadingOpaque = BIT(1),
		eResSubset_TiledShadingTransparent = BIT(2),
		eResSubset_Particles = BIT(3),
		eResSubset_EyeOverlay = BIT(4),
		eResSubset_ForwardShadows = BIT(5),

		eResSubset_All = eResSubset_General | eResSubset_TiledShadingOpaque | eResSubset_TiledShadingTransparent |
		eResSubset_Particles | eResSubset_EyeOverlay | eResSubset_ForwardShadows,
		eResSubset_None = ~eResSubset_All
	};

	struct ResourceSetToBuild
	{
		std::reference_wrapper<CDeviceResourceSetDesc> resourceDesc;
		CDeviceResourceSet*  pResourceSet;
		uint32_t flags;
	};

	std::vector<ResourceSetToBuild> GetResourceSetsToBuild();

	CDeviceResourceLayoutPtr m_pOpaqueResourceLayout;
	CDeviceResourceLayoutPtr m_pOpaqueResourceLayoutMobile;
	CDeviceResourceLayoutPtr m_pTransparentResourceLayout;
	CDeviceResourceLayoutPtr m_pTransparentResourceLayoutMobile;
	CDeviceResourceLayoutPtr m_pEyeOverlayResourceLayout;

	CDeviceResourceSetDesc   m_opaquePassResources;
	CDeviceResourceSetPtr    m_pOpaquePassResourceSet;
	CDeviceResourceSetDesc   m_opaquePassResourcesMobile;
	CDeviceResourceSetPtr    m_pOpaquePassResourceSetMobile;
	CDeviceResourceSetDesc   m_transparentPassResources;
	CDeviceResourceSetPtr    m_pTransparentPassResourceSet;
	CDeviceResourceSetDesc   m_transparentPassResourcesMobile;
	CDeviceResourceSetPtr    m_pTransparentPassResourceSetMobile;
	CDeviceResourceSetDesc   m_eyeOverlayPassResources;
	CDeviceResourceSetPtr    m_pEyeOverlayPassResourceSet;
	CConstantBufferPtr       m_pPerPassCB;

	CSceneRenderPass         m_forwardOpaquePass;
	CSceneRenderPass         m_forwardOpaquePassMobile;
	CSceneRenderPass         m_forwardOverlayPass;
	CSceneRenderPass         m_forwardOverlayPassMobile;
	CSceneRenderPass         m_forwardTransparentBWPass;
	CSceneRenderPass         m_forwardTransparentAWPass;
	CSceneRenderPass         m_forwardTransparentLoResPass;
	CSceneRenderPass         m_forwardTransparentPassMobile;
	CSceneRenderPass         m_forwardHDRPass;
	CSceneRenderPass         m_forwardLDRPass;
	CSceneRenderPass         m_forwardEyeOverlayPass;

	CSceneRenderPass         m_forwardOpaqueRecursivePass;
	CSceneRenderPass         m_forwardOverlayRecursivePass;
	CSceneRenderPass         m_forwardTransparentRecursivePass;

	CStretchRectPass         m_copySceneTargetBWPass;
	CStretchRectPass         m_copySceneTargetAWPass;

	CFullscreenPass           m_depthFixupPass;
	CFullscreenPass           m_depthCopyPass;
	CNearestDepthUpsamplePass m_depthUpscalePass;

	// Code Modification - Planar Reflection Shadows: See SetPlanarSunShadowCascades().
	bool                      m_bPlanarSunShadowCascades = false;
	// One slice per sun cascade, owned by this stage so each planar pipeline (ocean, water volume) keeps its own copy.
	// Created on the first capture with shadows and recreated only when the cascade size or format changes.
	_smart_ptr<CTexture>      m_pPlanarSunShadowCascades;
	// Bound at t59 whenever the capture's array is not. It has the same texture type (depth 2D array) so the
	// descriptor dimension never changes, and it is created once and never recreated.
	_smart_ptr<CTexture>      m_pPlanarSunShadowPlaceholder;
	CTexture*                 GetPlanarSunShadowPlaceholder();
	// End of Code Modification - Planar Reflection Shadows
};
