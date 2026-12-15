// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "Common/GraphicsPipelineStage.h"
#include "Common/GraphicsPipelineStateSet.h"
#include "Common/UtilityPasses.h"
#include "Common/FullscreenPass.h"
#include "Common/PrimitiveRenderPass.h"
#include "Common/SceneRenderPass.h"
#include "SceneGBuffer.h"

class CWaterStage : public CGraphicsPipelineStage
{
public:
	static const EGraphicsPipelineStage StageID = eStage_Water;

	enum EPass : uint8
	{
		ePass_ReflectionGen = 0,
		ePass_FogVolume,
		ePass_WaterSurface,
		ePass_CausticsGen,
		ePass_OceanMaskGen,

		ePass_Count
	};

	static_assert(ePass_Count <= MAX_PIPELINE_SCENE_STAGE_PASSES,
		"The pipeline-state array is unable to carry as much pass-permutation as defined here!");

	// Code Modification - Water Wireframe Debug: The wireframe debug view replaces the whole
	// pipeline, so the water stage never runs there. This pass-context id marks the dedicated
	// wireframe draw; render elements store its PSO in the otherwise unused last array slot.
	// It is not part of EPass, so no per-pass resources are allocated for it.
	static const uint32 DebugWireframePassID = ePass_Count;
	static_assert(DebugWireframePassID < MAX_PIPELINE_SCENE_STAGE_PASSES,
		"The pipeline-state array has no free slot for the water wireframe debug PSO!");
	// End of Code Modification - Water Wireframe Debug

	enum EPassMask
	{
		ePassMask_ReflectionGen = BIT(ePass_ReflectionGen),
		ePassMask_FogVolume     = BIT(ePass_FogVolume),
		ePassMask_WaterSurface  = BIT(ePass_WaterSurface),
		ePassMask_CausticsGen   = BIT(ePass_CausticsGen),
		ePassMask_OceanMaskGen  = BIT(ePass_OceanMaskGen),
	};

	// default for water volume and ocean
	enum EPerInstanceTexture
	{
		ePerInstanceTexture_Foam              = 14,
		ePerInstanceTexture_Displacement      = 15,
		ePerInstanceTexture_RainRipple        = 16,
		// Code Modification - Ocean Shore Waves: Shoreline field of the Simulated ocean mode. t17-t20 and
		// t21-t42 belong to the per-pass set, so the first unused register above them is taken.
		ePerInstanceTexture_ShoreField        = 45,
		// End of Code Modification - Ocean Shore Waves
		// Code Modification - Ocean Local Simulation: Shallow-water simulation of the active box; t46 is unused by the
		// water shaders (other stages use it in their own layouts).
		ePerInstanceTexture_LocalSim          = 46,
		// End of Code Modification - Ocean Local Simulation

		ePerInstanceTexture_Count
	};

	enum EPerPassTexture
	{
		ePerPassTexture_VolFogShadow          = 21,
		ePerPassTexture_VolumetricFog         = 22,
		ePerPassTexture_VolFogGlobalEnvProbe0 = 23,
		ePerPassTexture_VolFogGlobalEnvProbe1 = 24,

		ePerPassTexture_PerlinNoiseMap        = 25,
		ePerPassTexture_Jitter                = 26,

		ePerPassTexture_WaterRipple           = 27,
		ePerPassTexture_WaterNormal           = 28,
		ePerPassTexture_WaterGloss            = 29,
		ePerPassTexture_Refraction            = 30,
		ePerPassTexture_Reflection            = 31,

		ePerPassTexture_SceneLinearDepth      = 32,

		ePerPassTexture_ShadowMap0            = 33,
		ePerPassTexture_ShadowMap1            = 34,
		ePerPassTexture_ShadowMap2            = 35,
		ePerPassTexture_ShadowMap3            = 36,
		// Code Modification - Ocean SSR Fallback: Bind current opaque-scene inputs so the ocean can ray trace from its own surface when planar rendering is disabled.
		ePerPassTexture_OceanSsrLinearDepth   = 38,
		ePerPassTexture_OceanSsrSceneNormals  = 39,
		ePerPassTexture_OceanSsrSceneSpecular = 41,
		ePerPassTexture_OceanSsrSceneColor    = 42,
		// End of Code Modification - Ocean SSR Fallback

		// Code Modification - Water Volume Planar Reflections: Keep the dedicated capture separate from legacy SSR.
		ePerPassTexture_WaterVolumePlanar = 50, // Keep t43 available for the forward fog cubemap.
		// End of Code Modification - Water Volume Planar Reflections
		// Code Modification - Water Reflections: Ocean depth trace SSR result, written by its own pass before the surface.
		ePerPassTexture_OceanDepthTrace = 51,
		// Ray traced reflection of the ocean and of the traced water volume plane, resolved by this stage.
		ePerPassTexture_OceanRayTrace       = 52,
		ePerPassTexture_WaterVolumeRayTrace = 53,
		// End of Code Modification - Water Reflections
		// Code Modification - Ocean Environment Probe: Cubemaps of the Cubemap + SSR mode, the largest probe around the
		// camera and the nearest (smallest) one over it.
		ePerPassTexture_OceanEnvironmentProbe      = 54,
		ePerPassTexture_OceanLocalEnvironmentProbe = 55,
		// End of Code Modification - Ocean Environment Probe
		ePerPassTexture_Count
	};
	static_assert(int32(ePerPassTexture_PerlinNoiseMap) == int32(CSceneGBufferStage::ePerPassTexture_PerlinNoiseMap), "Per instance texture count must be same in water stage to ensure using same resource layout.");
	static_assert(int32(ePerPassTexture_SceneLinearDepth) == int32(CSceneGBufferStage::ePerPassTexture_SceneLinearDepth), "Per instance texture count must be same in water stage to ensure using same resource layout.");

	enum EPerPassSampler
	{
		ePerPassSampler_Aniso16xWrap    = 0,
		ePerPassSampler_Aniso16xClamp   = 1,

		ePerPassSampler_PointWrap       = 8,
		ePerPassSampler_PointClamp      = 9,

		ePerPassSampler_LinearClampComp = 10,
		ePerPassSampler_LinearMirror    = 11,

		ePerPassSampler_Count,
	};
	// NOTE: DXOrbis only supports 12 sampler state slots at this time, don't use s12 or higher if DXOrbis support is desired!
	static_assert(ePerPassSampler_Count <= 12, "Too many sampler states for DXOrbis");

	static const uint32 RainRippleTexCount = 24;

public:
	static bool UpdateCausticsGrid(N3DEngineCommon::SCausticInfo& causticInfo, bool& bVertexUpdated, CRenderer* pRenderer);

public:
	CWaterStage(CGraphicsPipeline& graphicsPipeline);

	bool IsStageActive(EShaderRenderingFlags flags) const final
	{
		if (flags & EShaderRenderingFlags::SHDF_FORWARD_MINIMAL)
			return false;

		return !RenderView()->IsRecursive();
	}

	void                          Init() final;
	void                          OnCVarsChanged(const CCVarUpdateRecorder& cvarUpdater) final;
	void                          Update() final;
	bool                          UpdateRenderPasses() final;
	bool                          UpdatePerPassResourceSet() final;
	void                          Prepare();
	void                          Resize(int renderWidth, int renderHeight) final;

	void                          ExecuteWaterVolumeCaustics();
	void                          ExecuteDeferredWaterVolumeCaustics();
	void                          ExecuteDeferredOceanCaustics();
	void                          ExecuteWaterFogVolumeBeforeTransparent();
	void                          Execute();
	// Code Modification - Water Wireframe Debug: Draws ocean and water volume meshes into the wireframe debug view targets.
	void                          ExecuteDebugWireframe(CTexture* pColorTarget, CTexture* pDepthTarget);
	// End of Code Modification - Water Wireframe Debug

	const CDeviceResourceSetDesc& GetDefaultPerInstanceResources()   const { return m_defaultPerInstanceResources; }
	const CDeviceResourceSetPtr&  GetDefaultPerInstanceResourceSet() const { return m_pDefaultPerInstanceResourceSet; }

	bool                          CreatePipelineStates(uint32 passMask, DevicePipelineStatesArray& pStateArray, const SGraphicsPipelineStateDescription& stateDesc, CGraphicsPipelineStateLocalCache* pStateCache);
	bool                          CreatePipelineState(CDeviceGraphicsPSOPtr& outPSO, const SGraphicsPipelineStateDescription& desc, EPass passID, std::function<void(CDeviceGraphicsPSODesc& psoDesc)> modifier);
	// Code Modification - Water Wireframe Debug: Builds the wireframe PSO into stateArray[DebugWireframePassID]
	// only while wireframe mode is active, so the normal water path does no extra work. Returns false
	// only when the PSO is still compiling and the caller should retry.
	bool                          CreateDebugWireframePipelineState(DevicePipelineStatesArray& stateArray, const SGraphicsPipelineStateDescription& stateDesc, CGraphicsPipelineStateLocalCache* pStateCache);
	static bool                   IsDebugWireframeActive();
	// End of Code Modification - Water Wireframe Debug

	bool                          IsDeferredVolumeCausticsEnabled() const { return CRenderer::CV_r_watercaustics && CRenderer::CV_r_watercausticsdeferred && CRenderer::CV_r_watervolumecaustics; }
	bool                          IsDeferredOceanCausticsEnabled() const  { return CRenderer::CV_r_watercaustics && CRenderer::CV_r_watercausticsdeferred; }
	bool                          IsFogVolumeActive() const               { return RenderView()->HasRenderItems(EFSLIST_WATER_VOLUMES, FB_GENERAL); }
	bool                          IsSurfaceActive() const                 { return RenderView()->HasRenderItems(EFSLIST_WATER, FB_GENERAL); }
	bool                          IsReflectionActive() const              { return RenderView()->HasRenderItems(EFSLIST_WATER, FB_WATER_REFL); }
	bool                          IsCausticsActive() const                { return RenderView()->HasRenderItems(EFSLIST_WATER, FB_WATER_CAUSTIC); }
	bool                          IsNormalGenActive() const               { return m_bWaterNormalGen; }

private:
	CDeviceResourceLayoutPtr CreateScenePassLayout(const CDeviceResourceSetDesc& perPassResources);
	bool                     PrepareDefaultPerInstanceResources();
	bool                     UpdatePerPassResources(bool bOnInit, EPass passId);
	void                     UpdatePerPassResources(EPass passId);
	void                     PrepareVolumeCausticsRenderTargets(bool hasCaustics, int renderWidth, int renderHeight);

	void                     ExecuteWaterNormalGen();
	void                     ExecuteOceanMaskGen();
	void                     ExecuteWaterVolumeCausticsGen(N3DEngineCommon::SCausticInfo& causticInfo);
	void                     ExecuteReflection();
	// Code Modification - Water Reflections: Ocean depth trace SSR pass and the targets it and the water-volume SSR layer need.
	void                     UpdateWaterReflectionTargets(int renderWidth, int renderHeight);
	void                     ExecuteOceanDepthTrace();
	// Code Modification - Water Reflections: Resolve of the ray traced reflection of one family (0 ocean, 1 water volume) into its history.
	void                     ExecuteWaterRayTraceResolve(int family);
	// End of Code Modification - Water Reflections
	bool                     HasDepthTraceHistory() const;
	bool                     IsWaterVolumeSSRLayer() const;
	// End of Code Modification - Water Reflections

	void                     ExecuteSceneRenderPass(CSceneRenderPass& pass, uint32 stagePassID, uint32 includeFilter, uint32 excludeFilter, ERenderListID renderList);

	int32                    GetCurrentFrameID(const int32 frameID) const;
	int32                    GetPreviousFrameID(const int32 frameID) const;

private:
	_smart_ptr<CTexture> m_pFoamTex;
	_smart_ptr<CTexture> m_pJitterTex;
	_smart_ptr<CTexture> m_pWaterGlossTex;
	_smart_ptr<CTexture> m_pOceanWavesTex;
	_smart_ptr<CTexture> m_pOceanCausticsTex;
	_smart_ptr<CTexture> m_pOceanMaskTex = nullptr;

	_smart_ptr<CTexture> m_pVolumeCausticsRT;
	_smart_ptr<CTexture> m_pVolumeCausticsTempRT;

	std::array<_smart_ptr<CTexture>, RainRippleTexCount> m_pRainRippleTex;
	uint32                   m_rainRippleTexIndex;

	CFullscreenPass          m_passWaterNormalGen;
	CMipmapGenPass           m_passWaterNormalMipmapGen;
	CSceneRenderPass         m_passOceanMaskGen;
	CSceneRenderPass         m_passWaterCausticsSrcGen;
	CFullscreenPass          m_passWaterCausticsDilation;
	CGaussianBlurPass        m_passBlurWaterCausticsGen0;
	CPrimitiveRenderPass     m_passRenderCausticsGrid;
	CGaussianBlurPass        m_passBlurWaterCausticsGen1;
	CFullscreenPass          m_passDeferredWaterVolumeCaustics;
	CPrimitiveRenderPass     m_passDeferredOceanCausticsStencil;
	CFullscreenPass          m_passDeferredOceanCaustics;
	// Code Modification - Water Reflections: Ocean depth trace SSR; the target exists only while that mode is selected.
	CFullscreenPass          m_passOceanDepthTrace;
	_smart_ptr<CTexture>     m_pOceanDepthTraceRT;
	bool                     m_bOceanDepthTrace = false;
	// Code Modification - Water Reflections: Two history targets per family; the one written this frame is the one the surface reads.
	CFullscreenPass          m_passOceanRayTraceResolve;
	CFullscreenPass          m_passWaterVolumeRayTraceResolve;
	_smart_ptr<CTexture>     m_pWaterRayTraceRT[2][2];
	bool                     m_bWaterRayTrace[2] = { false, false };
	int                      m_waterRayTraceWrite[2] = { 0, 0 };
	// Code Modification - Ocean Environment Probe: Specular cubemaps of the largest [0] and the nearest [1] environment
	// probes around the camera, with color (rgb) and weight (a), picked each frame; black with weight 0 when missing.
	_smart_ptr<CTexture>     m_pOceanEnvProbe[2];
	Vec4                     m_oceanEnvProbeParams[2] = { Vec4(0.0f, 0.0f, 0.0f, 0.0f), Vec4(0.0f, 0.0f, 0.0f, 0.0f) };
	void                     SelectOceanEnvironmentProbe();
	// End of Code Modification - Ocean Environment Probe
	// Code Modification - Ocean Trace Reflection Blur: Planar-style blur of the depth trace [0] and the ocean ray trace
	// [1]; the targets exist only while the material blur is above zero and the matching mode is on.
	CFullscreenPass          m_passOceanDepthTraceBlur;
	CFullscreenPass          m_passOceanRayTraceBlur;
	_smart_ptr<CTexture>     m_pOceanTraceBlurRT[3]; // Code Modification - Water Volume Trace Reflection Blur: [2] = water-volume ray trace.
	float                    m_oceanTraceBlurScale = 0.0f;
	// Code Modification - Water Volume Trace Reflection Blur: Scale and screen direction of the water-volume ray trace blur.
	CFullscreenPass          m_passWaterVolumeRayTraceBlur;
	float                    m_waterVolumeTraceBlurScale = 0.0f;
	Vec2                     m_waterVolumeTraceBlurDir = Vec2(0.0f, -1.0f);
	void                     ExecuteOceanTraceReflectionBlur(CFullscreenPass& pass, CTexture* pSource, CTexture* pTarget, bool bPremultiplied, float blurScale, const Vec2& direction);
	// End of Code Modification - Water Volume Trace Reflection Blur
	// Code Modification - Water Reflection Smoothness Blur: Mip chain of the water-volume ray trace the surface reads, one pass per
	// target (history 0, history 1, blur): a pass rebuilds itself when its destination changes, which the ping-pong does each frame.
	std::unique_ptr<CMipmapGenPass> m_pWaterVolumeRayTraceMipmapGen[3];
	// End of Code Modification - Water Reflection Smoothness Blur
	// End of Code Modification - Ocean Trace Reflection Blur
	int                      m_waterRayTraceHistoryFrame[2] = { -1, -1 };
	int                      m_waterRayTraceTraceFrame[2] = { -1, -1 };
	// Code Modification - Water Reflections RT Idle: How many of the two history targets already hold the empty result, and
	// whether this frame's resolve had nothing to write; then the clear, the blur and the mips are skipped.
	int                      m_waterRayTraceClearedTargets[2] = { 0, 0 };
	bool                     m_bWaterRayTraceIdle[2] = { false, false };
	// End of Code Modification - Water Reflections RT Idle
	// End of Code Modification - Water Reflections
	// End of Code Modification - Water Reflections
	CSceneRenderPass         m_passWaterFogVolumeBeforeWater;
	CStretchRectPass         m_passCopySceneTargetReflection;
	CStretchRectPass         m_passCopySSReflection;
	CClearRegionPass         m_passWaterReflectionClear;
	CSceneRenderPass         m_passWaterReflectionGen;
	CMipmapGenPass           m_passWaterReflectionMipmapGen;
	CStretchRectPass         m_passCopySceneTarget;
	CSceneRenderPass         m_passWaterSurface;
	CSceneRenderPass         m_passWaterFogVolumeAfterWater;
	// Code Modification - Water Wireframe Debug: Bound to the debug view color/depth formats, not the HDR target.
	CSceneRenderPass         m_passWaterDebugWireframe;
	// End of Code Modification - Water Wireframe Debug

	CDeviceResourceLayoutPtr m_pResourceLayout;
	CDeviceResourceSetDesc   m_defaultPerInstanceResources;
	CDeviceResourceSetPtr    m_pDefaultPerInstanceResourceSet;
	CDeviceResourceSetDesc   m_perPassResources[ePass_Count];
	CDeviceResourceSetPtr    m_pPerPassResourceSets[ePass_Count];
	CConstantBufferPtr       m_pPerPassCB[ePass_Count];

	CRenderPrimitive         m_causticsGridPrimitive;
	CRenderPrimitive         m_deferredOceanStencilPrimitive[2];

	Matrix44                 m_prevViewProj[MAX_GPU_NUM];

	uint64                   m_frameIdWaterSim;
	Vec4                     m_oceanAnimationParams[2];

	int32                    m_lastDepthCopyFrameID = 0;
	int32                    m_aniso8xClampSampler;
	int32                    m_aniso16xWrapSampler;
	int32                    m_linearCompareClampSampler;
	int32                    m_linearMirrorSampler;

	bool                     m_bWaterNormalGen;
	bool                     m_bOceanMaskGen;

	static constexpr int32   nGridSize = 64;
};
