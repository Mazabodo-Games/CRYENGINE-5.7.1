// Copyright 2014-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#if defined(FEATURE_SVO_GI)

	#include "GraphicsPipeline/Common/ComputeRenderPass.h"
	#include "GraphicsPipeline/Common/FullscreenPass.h"

class CSvoComputePass : public CComputeRenderPass
{
public:

	CSvoComputePass(CGraphicsPipeline* pGraphicsPipeline)
		: CComputeRenderPass::CComputeRenderPass(pGraphicsPipeline, CSvoComputePass::eFlags_ReflectConstantBuffersFromShader)
	{
	}

	int nPrevTargetSize = 0;
};

class CSvoFullscreenPass : public CFullscreenPass
{
public:
	CSvoFullscreenPass(CGraphicsPipeline* pGraphicsPipeline) : CFullscreenPass(pGraphicsPipeline) {}
	int nPrevTargetSize = 0;
};

struct SSvoTargetsSet
{
	SSvoTargetsSet(CGraphicsPipeline* pGraphicsPipeline)
		: passConeTrace(pGraphicsPipeline)
		, passDemosaic(pGraphicsPipeline)
		, passUpscale(pGraphicsPipeline) {}

	// tracing targets
	_smart_ptr<CTexture> pRT_RGB_0, pRT_ALD_0, pRT_RGB_1, pRT_ALD_1;

	// de-mosaic targets
	_smart_ptr<CTexture> pRT_RGB_DEM_MIN_0, pRT_ALD_DEM_MIN_0, pRT_RGB_DEM_MAX_0, pRT_ALD_DEM_MAX_0;
	_smart_ptr<CTexture> pRT_RGB_DEM_MIN_1, pRT_ALD_DEM_MIN_1, pRT_RGB_DEM_MAX_1, pRT_ALD_DEM_MAX_1;

	// output
	_smart_ptr<CTexture> pRT_FIN_OUT_0, pRT_FIN_OUT_1;

	CSvoFullscreenPass   passConeTrace;
	CSvoFullscreenPass   passDemosaic;
	CSvoFullscreenPass   passUpscale;
};

struct SSvoPrimitivePasses
{
	SSvoTargetsSet m_tsDiff, m_tsSpec;

	// passes
	CSvoComputePass      m_passClearBricks;
	CSvoComputePass      m_passInjectDynamicLights;
	CSvoComputePass      m_passInjectStaticLights;
	CSvoComputePass      m_passInjectAirOpacity;
	CSvoComputePass      m_passPropagateLighting_1to2;
	CSvoComputePass      m_passPropagateLighting_2to3;
	CSvoFullscreenPass   m_passTroposphere;

	SGraphicsPipelineKey currentKey;

	SSvoPrimitivePasses(CGraphicsPipeline* pGraphicsPipeline);
};

class CSvoRenderer : public ISvoRenderer
{
public:
	struct SForwardParams
	{
		Vec4 IntegrationMode;
	};

	// ISvoRenderer
	void                 Release() final;
	void                 InitCVarValues() final;

	static CSvoRenderer* GetInstance(bool bCheckAlloce = false);
	static bool          IsActive();
	void                 UpdateCompute(CRenderView* pRenderView);
	void                 UpdateRender(CRenderView* pRenderView);
	int                  GetIntegratioMode() const;
	int                  GetIntegratioMode(bool& bSpecTracingInUse) const;
	bool                 GetUseLightProbes() const { return e_svoTI_SkyColorMultiplier >= 0; }
	void                 DebugDrawStats(const RPProfilerStats* pBasicStats, float& ypos, const float ystep, float xposms);
	size_t               GetAllocatedMemory();

	static bool          SetShaderParameters(float*& pSrc, uint32 paramType, UFloat4* sData);
	static CTexture*     GetRsmColorMap(CGraphicsPipeline& graphicsPipeline, const ShadowMapFrustum& rFr, bool bCheckUpdate = false);
	static CTexture*     GetRsmNormlMap(CGraphicsPipeline& graphicsPipeline, const ShadowMapFrustum& rFr, bool bCheckUpdate = false);
	ShadowMapFrustum*    GetRsmSunFrustum(const CRenderView* pRenderView) const;
	CTexture*            GetTroposphereMinRT();
	CTexture*            GetTroposphereMaxRT();
	CTexture*            GetTroposphereShadRT();
	CTexture*            GetTracedSunShadowsRT();
	CTexture*            GetDiffuseFinRT();
	CTexture*            GetSpecularFinRT();
	float                GetSsaoAmount()           { return IsActive() ? e_svoTI_SSAOAmount : 1.f; }
	float                GetVegetationMaxOpacity() { return e_svoTI_VegetationMaxOpacity; }
	CTexture*            GetRsmPoolCol()           { return IsActive() ? s_pRsmPoolCol.get() : NULL; }
	CTexture*            GetRsmPoolNor()           { return IsActive() ? s_pRsmPoolNor.get() : NULL; }
	static void          GetRsmTextures(_smart_ptr<CTexture>& pRsmColorMap, _smart_ptr<CTexture>& pRsmNormlMap, _smart_ptr<CTexture>& pRsmPoolCol, _smart_ptr<CTexture>& pRsmPoolNor);
	ColorF               GetSkyColor()             { return m_texInfo.vSkyColorTop; }

	void                 FillForwardParams(SForwardParams& svogiParams, bool enable = true) const;

	void                 BeginFrame(CGraphicsPipeline* pGraphicsPipeline)
	{
		CTexture* pLinearDepth;   // full resolution linear depth / far
		CTexture* pNormals;       // GBuffer A
		CTexture* pDiffuse;       // GBuffer B
		CTexture* pScreenAO;      // holds the GT-SSDO result of this frame unless bScreenAOValid is false; receives the result
		Matrix44  viewProj;       // transposed like CV_ViewProjMatr
		Matrix44  prevViewProj;   // transposed like CV_PrevViewProjMatr
		Matrix34  screenToWorld;  // like CV_ScreenToWorldBasis
		Vec3      cameraPos;
		float     farClip;
		bool      bScreenAOValid; // false when the stage skipped GT-SSDO because CanSkipScreenAO() allowed it
		int       frameId;        // frame of the render view: consecutive frames differ by one (the render thread frame ID does not)
		float     radius;         // ray length: r_RTAO_Radius, or the radius of the GI AO profile of this view
	};
	// True when the rays alone can produce this frame: the passes, the BVH and the history of the last frame are there.
	// GT-SSDO then only costs time (it seeds new history and fills the band beyond the BVH), so the stage skips it.
	bool                 CanSkipScreenAO(int frameId) const;
	// True when the occlusion of this frame was written into frame.pScreenAO. False keeps the GT-SSDO result there, which is
	// the case until the passes are ready, on DX11 and while no backend can trace.
	bool                 RenderRayTracedAO(const SRayTracedAOFrame& frame);
	// Frees the targets and the history; the pipelines stay, so enabling it again is still instant.
	void                 ReleaseRayTracedAO();
	// The main view selects r_ssdoMethod 4, so the triangle scene has to exist even without ray traced reflections or GI.
	static bool          IsRayTracedAORequested();
	// Code Modification - RT Sun Shadows: Ray traced sun visibility for the shadow mask (r_ShadowsSunMode 2), host in
	// RayTracing/RayTracedShadows.inl. Everything the passes read for one view.
	struct SRayTracedShadowFrame
	{
		CTexture* pLinearDepth = nullptr;   // full resolution linear depth / far
		CTexture* pNormals = nullptr;       // GBuffer A
		Matrix34  screenToWorld;            // like CV_ScreenToWorldBasis, column 3 the camera
		Vec3      cameraPos;
		float     farClip = 0.0f;
		Vec3      sunDirection;             // toward the sun
		float     tanHalfSunAngle = 0.0f;   // same angle as the soft filter
		float     pixelsPerRadian = 1.0f;
		int       frameId = 0;
	};
	// Full resolution mask for t7 of the cascade primitives, or null when this view shows mode 1 (DX11, passes loading, no scene).
	CTexture*            RenderRayTracedSunShadows(const SRayTracedShadowFrame& frame);
	// 2 traced this frame, 3 preparing, 4 unavailable (r_ShadowsSunModeActiveState).
	int                  GetRayTracedSunShadowState() const { return m_rtShadowState; }
	void                 ReleaseRayTracedSunShadows();
	// Frees the targets once when r_ShadowsSunMode leaves 2.
	void                 UpdateRayTracedSunShadowRelease();
	static bool          IsRayTracedSunShadowRequested();
	int                  m_rtShadowState = 4;
	// End of Code Modification - RT Sun Shadows
	// Code Modification - Water Reflections: Ray Trace mode of the ocean and water volume reflections. The rays start on the flat water plane, use
	// the triangle scene and the hit lighting of the ray traced reflections, and keep their own passes and targets, so
	// the history and denoiser of the opaque reflections are never touched. The water stage reads the result.
	enum EWaterReflectionFamily
	{
		eWaterReflection_Ocean       = 0,
		eWaterReflection_WaterVolume = 1,
		eWaterReflection_Count
	};
	CTexture*            GetWaterReflectionTrace(int family, const CRenderView* pRenderView) const;
	// End of Code Modification - Water Reflections
	// End of Code Modification - RTAO


	// Code Modification - SVOGI Passes Per Pipeline: Another window drawing (the Material Editor preview redraws on every
	// edit, asset thumbnails) used to destroy the passes, targets and history of the level viewport, which made its
	// reflection vanish and rebuild. Each pipeline keeps its own set; a pipeline that no longer exists drops its set.
	void                 BeginFrame(const std::shared_ptr<CGraphicsPipeline>& pGraphicsPipeline)
	{
		if (m_pPasses && m_pPasses->currentKey == pGraphicsPipeline->GetKey() && m_pPassesPipeline.lock() == pGraphicsPipeline)
			return;
		for (size_t i = 0; i < m_inactivePasses.size(); )
		{
			m_pPasses = stl::make_unique<SSvoPrimitivePasses>(pGraphicsPipeline);
		}
	}

protected:

	CSvoRenderer();
	virtual ~CSvoRenderer() {}

	// ISvoRenderer
	void                   SetEditingHelper(const Sphere& sp) final;
	bool                   IsShaderItemUsedForVoxelization(SShaderItem& rShaderItem, IRenderNode* pRN) final;

	static CTexture*       GetGBuffer(const CGraphicsPipelineResources& pipelineResources, int nId);
	static CTexture*       GetZBuffer(const CGraphicsPipelineResources& pipelineResources, bool bLinear = true);
	void                   UpscalePass(SSvoTargetsSet* pTS);
	void                   DemosaicPass(SSvoTargetsSet* pTS);
	void                   ConeTracePass(SSvoTargetsSet* pTS);

	template<class T> void SetupCommonSamplers(T& rp);
	template<class T> void SetupCommonConstants(SSvoTargetsSet* pTS, T& rp, CTexture* pRT);
	template<class T> void SetupRsmSunTextures(T& rp);
	template<class T> void SetupRsmSunConstants(T& rp);

	void                   TropospherePass();
	void                   TraceSunShadowsPass();

	void                   SetupGBufferTextures(CSvoFullscreenPass& rp);

	void                   CheckCreateUpdateRT(_smart_ptr<CTexture>& pTex, int nWidth, int nHeight, ETEX_Format eTF, ETEX_Type eTT, int nTexFlags, const char* szName);

	void                   UpdateGpuVoxParams(I3DEngine::SSvoNodeInfo& nodeInfo);
	void                   ExecuteComputeShader(const char* szTechFinalName, CSvoComputePass& rp, int* nNodesForUpdateStartIndex, int nObjPassId, PodArray<I3DEngine::SSvoNodeInfo>& arrNodesForUpdate);
	uint64                 GetRunTimeFlags(bool bDiffuseMode = true, bool bPixelShader = true);
	template<class T> void SetupSvoTexturesForRead(I3DEngine::SSvoStaticTexInfo& texInfo, T& rp, int nStage, int nStageOpa = 0, int nStageNorm = 0);
	void                   SetupNodesForUpdate(int& nNodesForUpdateStartIndex, PodArray<I3DEngine::SSvoNodeInfo>& arrNodesForUpdate, CSvoComputePass& rp);
	void                   CheckAllocateRT(bool bSpecPass);
	template<class T> void SetupLightSources(PodArray<I3DEngine::SLightTI>& lightsTI, T& rp);
	template<class T> void BindTiledLights(PodArray<I3DEngine::SLightTI>& lightsTI, T& rp);
	void                   DrawPonts(PodArray<SVF_P3F_C4B_T2F>& arrVerts);
	void                   VoxelizeRE();
	bool                   VoxelizeMeshes(CShader* ef, SShaderPass* sfm);

	CRenderView*           RenderView() const { return m_pRenderView; }

	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	_smart_ptr<CTexture> m_pRT_NID_0;
	_smart_ptr<CTexture> m_pRT_AIR_MIN;
	_smart_ptr<CTexture> m_pRT_AIR_MAX;
	_smart_ptr<CTexture> m_pRT_SHAD_MIN_MAX;
	_smart_ptr<CTexture> m_pRT_SHAD_FIN_0, m_pRT_SHAD_FIN_1;
	#endif

	Matrix44A                   m_matReproj;
	Matrix44A                   m_matViewProjPrev;
	CShader*                    m_pShader;
	_smart_ptr<CTexture>        m_pNoiseTex;
	_smart_ptr<CTexture>        m_pCloudShadowTex;
	static _smart_ptr<CTexture> s_pRsmColorMap;
	static _smart_ptr<CTexture> s_pRsmNormlMap;
	static _smart_ptr<CTexture> s_pRsmPoolCol;
	static _smart_ptr<CTexture> s_pRsmPoolNor;

	// Currently used render view
	CRenderView* m_pRenderView;

	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	struct SVoxPool
	{
		SVoxPool() { nTexId = 0; pUAV = 0; pSRV = 0; }
		void Init(ITexture* pTex);
		int                nTexId;
		D3DUAV*            pUAV;
		D3DShaderResource* pSRV;
		CTexture*          pTex;
	};

	SVoxPool             vp_OPAC;
	SVoxPool             vp_RGB0;
	SVoxPool             vp_RGB1;
	SVoxPool             vp_DYNL;
	SVoxPool             vp_RGB2;
	SVoxPool             vp_RGB3;
	SVoxPool             vp_RGB4;
	SVoxPool             vp_NORM;
	SVoxPool             vp_ALDI;
	#endif

	PodArray<I3DEngine::SSvoNodeInfo> m_arrNodesForUpdateIncr;
	PodArray<I3DEngine::SSvoNodeInfo> m_arrNodesForUpdateNear;
	PodArray<I3DEngine::SLightTI>     m_arrLightsStatic;
	PodArray<I3DEngine::SLightTI>     m_arrLightsDynamic;
	PodArray<SVF_P3F_C4B_T2F>         m_arrVerts;
	Matrix44A                         m_mGpuVoxViewProj[3];
	Vec4                              m_wsOffset, m_tcOffset;
	static const int                  SVO_MAX_NODE_GROUPS = 4;
	float                             m_arrNodesForUpdate[SVO_MAX_NODE_GROUPS][4][4];
	int                               m_nCurPropagationPassID;
	I3DEngine::SSvoStaticTexInfo      m_texInfo;
	static CSvoRenderer*              s_pInstance;
	PodArray<I3DEngine::SSvoNodeInfo> m_arrNodeInfo;

	std::unique_ptr<SSvoPrimitivePasses> m_pPasses;

	// cvar values
	#define INIT_ALL_SVO_CVARS                                      \
	  INIT_SVO_CVAR(int, e_svoDVR);                                 \
	  INIT_SVO_CVAR(int, e_svoEnabled);                             \
	  INIT_SVO_CVAR(int, e_svoRender);                              \
	  INIT_SVO_CVAR(int, e_svoTI_ResScaleBase);                     \
	  INIT_SVO_CVAR(int, e_svoTI_ResScaleAir);                      \
	  INIT_SVO_CVAR(int, e_svoTI_ResScaleSpecular);                 \
	  INIT_SVO_CVAR(int, e_svoTI_Active);                           \
	  INIT_SVO_CVAR(int, e_svoTI_IntegrationMode);                  \
	  INIT_SVO_CVAR(float, e_svoTI_InjectionMultiplier);            \
	  INIT_SVO_CVAR(float, e_svoTI_SkyColorMultiplier);             \
	  INIT_SVO_CVAR(float, e_svoTI_DiffuseAmplifier);               \
	  INIT_SVO_CVAR(float, e_svoTI_TranslucentBrightness);          \
	  INIT_SVO_CVAR(int, e_svoTI_NumberOfBounces);                  \
	  INIT_SVO_CVAR(float, e_svoTI_Saturation);                     \
	  INIT_SVO_CVAR(float, e_svoTI_PropagationBooster);             \
	  INIT_SVO_CVAR(float, e_svoTI_DiffuseBias);                    \
	  INIT_SVO_CVAR(float, e_svoTI_DiffuseConeWidth);               \
	  INIT_SVO_CVAR(float, e_svoTI_ConeMaxLength);                  \
	  INIT_SVO_CVAR(float, e_svoTI_SpecularAmplifier);              \
	  INIT_SVO_CVAR(float, e_svoMinNodeSize);                       \
	  INIT_SVO_CVAR(float, e_svoMaxNodeSize);                       \
	  INIT_SVO_CVAR(int, e_svoTI_LowSpecMode);                      \
	  INIT_SVO_CVAR(int, e_svoTI_HalfresKernelPrimary);             \
	  INIT_SVO_CVAR(int, e_svoTI_HalfresKernelSecondary);           \
	  INIT_SVO_CVAR(int, e_svoVoxelPoolResolution);                 \
	  INIT_SVO_CVAR(int, e_svoTI_Apply);                            \
	  INIT_SVO_CVAR(float, e_svoTI_Diffuse_Spr);                    \
	  INIT_SVO_CVAR(int, e_svoTI_Diffuse_Cache);                    \
	  INIT_SVO_CVAR(int, e_svoTI_SpecularFromDiffuse);              \
	  INIT_SVO_CVAR(int, e_svoTI_DynLights);                        \
	  INIT_SVO_CVAR(int, e_svoTI_ShadowsFromSun);                   \
	  INIT_SVO_CVAR(int, e_svoTI_ShadowsFromHeightmap);             \
	  INIT_SVO_CVAR(int, e_svoTI_Troposphere_Active);               \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_Brightness);         \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_Ground_Height);      \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_Layer0_Height);      \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_Layer1_Height);      \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_Snow_Height);        \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_Layer0_Rand);        \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_Layer1_Rand);        \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_Layer0_Dens);        \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_Layer1_Dens);        \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_CloudGen_Height);    \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_CloudGen_Freq);      \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_CloudGen_FreqStep);  \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_CloudGen_Scale);     \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_CloudGenTurb_Freq);  \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_CloudGenTurb_Scale); \
	  INIT_SVO_CVAR(float, e_svoTI_Troposphere_Density);            \
	  INIT_SVO_CVAR(int,   e_svoTI_RT_Active);                      \
	  INIT_SVO_CVAR(float, e_svoTI_RT_MaxDistRay);                  \
	  INIT_SVO_CVAR(float, e_svoTI_RT_MaxDistCam);                  \
	  INIT_SVO_CVAR(float, e_svoTI_RT_MinGloss);                    \
	  INIT_SVO_CVAR(float, e_svoTI_RT_MinRefl);                     \
	  INIT_SVO_CVAR(float, e_svoTI_ShadowsSoftness);                \
	  INIT_SVO_CVAR(float, e_svoTI_Specular_Sev);                   \
	  INIT_SVO_CVAR(float, e_svoTI_SSAOAmount);                     \
	  INIT_SVO_CVAR(float, e_svoTI_PortalsDeform);                  \
	  INIT_SVO_CVAR(float, e_svoTI_PortalsInject);                  \
	  INIT_SVO_CVAR(int, e_svoTI_SunRSMInject);                     \
	  INIT_SVO_CVAR(int, e_svoDispatchX);                           \
	  INIT_SVO_CVAR(int, e_svoDispatchY);                           \
	  INIT_SVO_CVAR(int, e_svoDebug);                               \
	  INIT_SVO_CVAR(int, e_svoVoxGenRes);                           \
	  INIT_SVO_CVAR(float, e_svoDVR_DistRatio);                     \
	  INIT_SVO_CVAR(int, e_svoTI_GsmCascadeLod);                    \
	  INIT_SVO_CVAR(float, e_svoTI_SSDepthTrace);                   \
	  INIT_SVO_CVAR(float, e_svoTI_EmissiveMultiplier);             \
	  INIT_SVO_CVAR(float, e_svoTI_PointLightsMultiplier);          \
	  INIT_SVO_CVAR(float, e_svoTI_TemporalFilteringBase);          \
	  INIT_SVO_CVAR(float, e_svoTI_HighGlossOcclusion);             \
	  INIT_SVO_CVAR(float, e_svoTI_VegetationMaxOpacity);           \
	  INIT_SVO_CVAR(float, e_svoTI_MinReflectance);                 \
	  INIT_SVO_CVAR(int, e_svoTI_DualTracing);                      \
	  INIT_SVO_CVAR(int, e_svoTI_AnalyticalOccluders);              \
	  INIT_SVO_CVAR(int, e_svoTI_RsmUseColors);                     \
	  INIT_SVO_CVAR(float, e_svoTI_AnalyticalOccludersRange);       \
	  INIT_SVO_CVAR(float, e_svoTI_AnalyticalOccludersSoftness);    \
	  INIT_SVO_CVAR(int, e_svoTI_AnalyticalGI);                     \
	  INIT_SVO_CVAR(int, e_svoTI_TraceVoxels);                      \
	  INIT_SVO_CVAR(int, e_svoTI_AsyncCompute);                     \
	  INIT_SVO_CVAR(float, e_svoTI_SkyLightBottomMultiplier);       \
	  INIT_SVO_CVAR(float, e_svoTI_VoxelOpacityMultiplier);         \
	  INIT_SVO_CVAR(float, e_svoTI_PointLightsBias);                \
	  // INIT_ALL_SVO_CVARS

	#define INIT_SVO_CVAR(_type, _var) _type _var = 0;
	INIT_ALL_SVO_CVARS;
	#undef INIT_SVO_CVAR
};

#endif // FEATURE_SVO_GI
