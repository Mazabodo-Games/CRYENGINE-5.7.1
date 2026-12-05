// Copyright 2014-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#if defined(FEATURE_SVO_GI)

	#include "GraphicsPipeline/Common/ComputeRenderPass.h"
	#include "GraphicsPipeline/Common/FullscreenPass.h"
	// Code Modification - SVOGI Triangle Reflections Hardware Backend: Only the Direct3D 12 renderer has ray tracing hardware to use.
	#if (CRY_RENDERER_DIRECT3D >= 120)
		#include "DX12/SvoBvhHardwareScene_D3D12.h"
	#endif
	// End of Code Modification - SVOGI Triangle Reflections Hardware Backend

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
	// Code Modification - Probe GI Reflections: Drop borrowed bindings before retiring their backing buffers.
	bool hasProbeGIReflectionBindings = false;
	void ClearProbeGIReflectionBindings()
	{
		if (hasProbeGIReflectionBindings)
			ResetPrimitive();
		hasProbeGIReflectionBindings = false;
	}
	// End of Code Modification - Probe GI Reflections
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

// Code Modification - SVOGI Triangle Reflections GPU Scene: What integration mode 3 keeps on the GPU. The geometry
// buffers follow the snapshots published by the 3D engine; the atlases hold the diffuse textures of the materials a
// reflection ray can hit, so a hit shows the real texture of the mesh and not a voxel average.
// The mip chain of a material atlas slice is built with the stock mip generation pass.
#include "GraphicsPipeline/Common/UtilityPasses.h"
#include "ProbeGIHost.h" // Code Modification - Probe GI
#include <atomic> // Code Modification - Independent Indirect Lighting

struct SSvoBvhMaterialAtlas
{
	struct SItem
	{
		_smart_ptr<CTexture> pTexture;
		int                  accessFrame = -1;
		// Top mip level the source texture had loaded when the slice was last filled (100 = never filled). A streamed
		// texture delivers coarse levels first, so the slice is filled again when a finer level has arrived.
		int8                 lowestTransferredMip = 100;
	};

	_smart_ptr<CTexture> pTexArray;
	std::vector<SItem>   items;
};

struct SSvoBvhGpuScene
{
	enum EBuffer
	{
		eBuffer_TlasNodes,
		eBuffer_Instances,
		eBuffer_BlasNodes,
		eBuffer_Triangles,
		eBuffer_Attributes,
		eBuffer_Materials,
		// Code Modification - BVH Hit Materials: Preserve the material layout used by DXR alpha tests.
		eBuffer_HitMaterialMaps,
		eBuffer_Count
	};

	// One uncompressed array. Every diffuse texture is drawn into its slice, so the size, aspect and format of the
	// source do not matter. Copying compressed blocks instead only worked for square textures of a few formats.
	enum { eAtlasCount = 1 };

	CGpuBuffer           buffers[eBuffer_Count];
	uint32               capacity[eBuffer_Count] = {};
	// CPU writable buffers the newly arrived mesh data passes through on its way into the persistent ones
	// (nodes, triangles, attributes).
	CGpuBuffer           staging[3];
	uint32               stagingCapacity[3] = {};

	// Which layout of the geometry the mesh buffers hold, and how many of its meshes have been copied in so far.
	uint32               layoutGeneration = 0;
	uint32               numUploadedMeshes = 0;
	// Code Modification - SVOGI Deformable Reflections: Track the payload at each stable mesh offset.
	std::vector<_smart_ptr<I3DEngine::SSvoBvhMeshData>> uploadedMeshData;
	uint32               uploadedGeometryGeneration = 0;
	// End of Code Modification - SVOGI Deformable Reflections
	// The instance snapshot on the GPU. It is only replaced by one whose meshes are all uploaded, so a ray never
	// follows an instance into geometry that is still on its way.
	_smart_ptr<I3DEngine::SSvoBvhInstances> pInstances;
	uint32               numTlasNodes = 0;
	bool                 bReady = false;
#if (CRY_RENDERER_DIRECT3D >= 120)
	float                uploadRetentionDeadline = 0.0f; // Code Modification - DX12 BVH Mode Transitions: Bound the upload buffers' idle lifetime.
#endif

	SSvoBvhMaterialAtlas atlases[eAtlasCount];
	// Where a texture is resized and gets its mip chain before it is copied into its slice.
	_smart_ptr<CTexture> pAtlasScratch;
	int                  atlasSize = 0;
	std::vector<uint8>   materials;          // material records with the atlas slices filled in
	std::vector<uint8>   uploadedMaterials;  // what the GPU buffer currently holds
	// Code Modification - BVH Hit Materials: Upload the slice table only when it changes.
	std::vector<I3DEngine::SSvoBvhHitMaterialMaps> uploadedHitMaps;
};
// End of Code Modification - SVOGI Triangle Reflections GPU Scene
struct SSvoPrimitivePasses
{
	SSvoTargetsSet m_tsDiff, m_tsSpec;

	// passes
#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)
	CSvoFullscreenPass m_passProbeGIPrepare, m_passProbeGICompose;
#endif
	CSvoComputePass      m_passClearBricks;
	CSvoComputePass      m_passInjectDynamicLights;
	CSvoComputePass      m_passInjectStaticLights;
	CSvoComputePass      m_passInjectAirOpacity;
	CSvoComputePass      m_passPropagateLighting_1to2;
	CSvoComputePass      m_passPropagateLighting_2to3;
	CSvoFullscreenPass   m_passTroposphere;
	// Code Modification - SVOGI Triangle Reflections Passes: Like the voxel targets, these belong to one pipeline.
	CSvoFullscreenPass   m_passBvhTrace;
	CSvoFullscreenPass   m_passBvhCompose;
	// Code Modification - Independent Indirect Lighting: Resolve depth trace over probes without voxel or triangle tracing.
	CSvoFullscreenPass   m_passScreenDepthSpecular;
	_smart_ptr<CTexture> pRT_SCREEN_DEPTH_SPECULAR;
	bool                 bScreenDepthSpecularReady = false;
	bool                 bVoxelDepthTraceDispatched = false;
	bool                 bBvhDepthTraceDispatched = false;
	// End of Code Modification - Independent Indirect Lighting
	// Code Modification - BVH Reflection Denoiser: Reconstruct at trace resolution before composing.
	CSvoFullscreenPass   m_passBvhReconstruct;
	CSvoFullscreenPass   m_passBvhTemporal;
	// Code Modification - BVH Rough Reflection Blur: Separate axes keep the work proportional to kernel width.
	CSvoFullscreenPass   m_passBvhRoughBlur[2];
	_smart_ptr<CTexture> pRT_BVH_ROUGH_BLUR[2];
	// End of Code Modification - BVH Rough Reflection Blur
	CSvoFullscreenPass   m_passBvhRayGen;          // hardware backend only
	CSvoFullscreenPass   m_passBvhShadeHardware;   // hardware backend only
	CSvoComputePass      m_passBvhAppendNodes;     // copy newly arrived mesh data into the persistent buffers
	CSvoComputePass      m_passBvhAppendTriangles;
	CSvoComputePass      m_passBvhAppendAttributes;
	CSvoFullscreenPass   m_passBvhAtlasBlit;       // draws one diffuse texture into the scratch target
	CMipmapGenPass       m_passBvhAtlasMips;       // builds the mip chain of the scratch target
	_smart_ptr<CTexture> pRT_BVH_TRACE;            // radiance of the hit (rgb) and its weight over the voxel specular (a)
	// Code Modification - BVH Reflection Denoiser: Separate ray validity from the legacy signed coverage.
	_smart_ptr<CTexture> pRT_BVH_TRACE_META;
	_smart_ptr<CTexture> pRT_BVH_RECON;
	// Code Modification - BVH Reflection Temporal History: Keep the reflected signal and receiver guides per pipeline.
	_smart_ptr<CTexture> pRT_BVH_HISTORY[2];
	_smart_ptr<CTexture> pRT_BVH_HISTORY_GUIDE[2];
	Vec3 bvhHistoryCameraPosition = Vec3(ZERO);
	Vec3 bvhHistoryCameraDirection = Vec3(ZERO);
	Matrix44A bvhHistoryProjection;
	Vec4 bvhHistoryTraceSettings;
	Vec4 bvhHistoryShadingSettings;
	// Code Modification - BVH Lighting History: Track rendered lighting with the resolved history frame.
	Vec3 bvhHistorySunColor = Vec3(ZERO);
	Vec3 bvhHistorySunDirection = Vec3(ZERO);
	Vec3 bvhHistorySkyColor = Vec3(ZERO);
	float bvhHistorySunSpecular = 0.0f;
	// End of Code Modification - BVH Lighting History
	float bvhHistoryRoughnessTraceReduction = 1.0f; // Code Modification - BVH Roughness Ray Density: Reject results from a different sample grid.
	uint32 bvhHistoryLayout = 0;
	int bvhHistoryDiffuseMode = -1; // Code Modification - Independent Indirect Lighting
	int bvhHistoryFrame = -1;
	int bvhHistoryIndex = 0;
	bool bBvhHistoryHardware = false;
	// End of Code Modification - BVH Reflection Temporal History
	// End of Code Modification - BVH Reflection Denoiser
	_smart_ptr<CTexture> pRT_BVH_FIN_OUT;          // voxel specular with the triangle reflections laid over it
	_smart_ptr<CTexture> pRT_BVH_RAY_ORIGIN;       // hardware backend: ray origin (xyz) and pixel weight (w)
	_smart_ptr<CTexture> pRT_BVH_RAY_DIRECTION;    // hardware backend: ray direction (xyz) and longest distance (w)
	_smart_ptr<CTexture> pRT_BVH_HIT;              // hardware backend: distance, barycentrics, sun visibility
	_smart_ptr<CTexture> pRT_BVH_IDS;              // hardware backend: instance index and triangle slot
	bool                 bBvhSpecularReady = false;
	// Code Modification - Independent Indirect Lighting: Track what the current frame produced.
	bool                 bBvhUsesProbeBase = false;
	bool                 bVoxelSpecularReady = false;
	bool                 bVoxelDiffuseReady = false; // Code Modification - BVH Raster Diffuse: Reuse only diffuse generated for the current view.
	// End of Code Modification - Independent Indirect Lighting
	// End of Code Modification - SVOGI Triangle Reflections Passes

	SGraphicsPipelineKey currentKey;

	// Code Modification - Water Volume Planar SVOGI: History belongs to the camera that traced it.
	Matrix44A reprojection = IDENTITY;
	Matrix44A previousView = IDENTITY;
	Matrix44A previousProjection = IDENTITY;
	Matrix44A previousViewProjection = IDENTITY;
	int reprojectionFrame = -1;
	// Code Modification - SVOGI Voxel History: Keep the history key local to the view's render targets.
	int historyTreeTextureId = 0;
	int historyDiffuseMode = -1;
	bool historyTreeReady = false;
	// End of Code Modification - SVOGI Voxel History
	// End of Code Modification - Water Volume Planar SVOGI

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
	SReflectionStatus    GetReflectionStatus() const final { return m_reflectionStatus.load(std::memory_order_relaxed); } // Code Modification - Independent Indirect Lighting

	static CSvoRenderer* GetInstance(bool bCheckAlloce = false);
	static bool          IsActive();
	void                 UpdateCompute(CRenderView* pRenderView);
	void                 UpdateRender(CRenderView* pRenderView);
	// Code Modification - Water Volume Planar SVOGI: Expose only the current reflected view's completed GI.
	void                 UpdateWaterVolumePlanar(CRenderView* pRenderView);
	CTexture*            GetWaterVolumePlanarDiffuse(const CRenderView* pRenderView) const;
	CTexture*            GetWaterVolumePlanarSpecular(const CRenderView* pRenderView) const;
	// End of Code Modification - Water Volume Planar SVOGI
	int                  GetIntegratioMode() const;
	int                  GetIntegratioMode(bool& bSpecTracingInUse) const;
	int                  GetIndependentSpecularResolve() const; // Code Modification - Independent Indirect Lighting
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
	CTexture*            GetDiffuseFinRT(const CRenderView* pForView = nullptr);
	CTexture*            GetSpecularFinRT();
	// Code Modification - Probe GI Ambient Occlusion: Only the native field's main view uses its AO profile.
	// Code Modification - Probe GI Live Sky: Request the sky before diffuse tracing.
	bool                 WantsProbeGILiveSky();
	bool                 UsesProbeGIView(const CRenderView* pView);
	float                GetSsaoAmount()           { return IsActive() ? e_svoTI_SSAOAmount : 1.f; }
	float                GetVegetationMaxOpacity() { return e_svoTI_VegetationMaxOpacity; }
	CTexture*            GetRsmPoolCol()           { return IsActive() ? s_pRsmPoolCol.get() : NULL; }
	CTexture*            GetRsmPoolNor()           { return IsActive() ? s_pRsmPoolNor.get() : NULL; }
	static void          GetRsmTextures(_smart_ptr<CTexture>& pRsmColorMap, _smart_ptr<CTexture>& pRsmNormlMap, _smart_ptr<CTexture>& pRsmPoolCol, _smart_ptr<CTexture>& pRsmPoolNor);
	ColorF               GetSkyColor()             { return m_texInfo.vSkyColorTop; }
	// Code Modification - SVOGI Dynamic Sky Environment: The level probe stays the fallback below the horizon.
	CTexture*            GetGlobalSpecularCubemap() const { return static_cast<CTexture*>(m_texInfo.pGlobalSpecCM.get()); }
	// End of Code Modification - SVOGI Dynamic Sky Environment

	void                 FillForwardParams(SForwardParams& svogiParams, bool enable = true) const;

	void                 BeginFrame(CGraphicsPipeline* pGraphicsPipeline)
	{
		if (!m_pPasses || m_pPasses->currentKey != pGraphicsPipeline->GetKey())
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
	CTexture* GetScreenDepthTraceHistory() const; // Code Modification - SVOGI Screen Depth Trace History: Bind only a matching previous view.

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
	uint64                 GetRunTimeFlags(bool bDiffuseMode = true, bool bPixelShader = true, bool bTriangleReflection = false);
	template<class T> void SetupSvoTexturesForRead(I3DEngine::SSvoStaticTexInfo& texInfo, T& rp, int nStage, int nStageOpa = 0, int nStageNorm = 0, bool useBasicDiffuseTree = false); // Code Modification - Independent Indirect Lighting
	void                   SetupNodesForUpdate(int& nNodesForUpdateStartIndex, PodArray<I3DEngine::SSvoNodeInfo>& arrNodesForUpdate, CSvoComputePass& rp);
	void                   CheckAllocateRT(bool bSpecPass);
	template<class T> void SetupLightSources(PodArray<I3DEngine::SLightTI>& lightsTI, T& rp);
	template<class T> void BindTiledLights(PodArray<I3DEngine::SLightTI>& lightsTI, T& rp, bool useReflectiveShadowMaps = true); // Code Modification - Independent Indirect Lighting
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

	// Code Modification - SVOGI Triangle Reflections Renderer
	bool IsFullGIMode() const { return e_svoTI_IntegrationMode >= 2; }
	// Code Modification - Independent Indirect Lighting: Select reflection producers independently of the diffuse mode.
	bool IsBvhReflectionRequested() const;
	bool IsVoxelSpecularRequired() const; // Code Modification - Independent Indirect Lighting
	bool UsesSpecularOnlyVoxelRadiance() const; // Code Modification - Independent Indirect Lighting
	bool IsSpecularFromDiffuseRequired() const; // Code Modification - Independent Indirect Lighting
	void ScreenDepthSpecularPass(); // Code Modification - Independent Indirect Lighting
	void PublishReflectionStatus(bool bComposedHardware); // Code Modification - Independent Indirect Lighting
	void ReleaseUnusedSpecularTargets(bool bVoxelSpecular, bool bTriangleSpecular); // Code Modification - Independent Indirect Lighting
	bool IsVoxelReflectionRequested() const;
	// Code Modification - SVOGI Dynamic Sky Environment: The cube specular misses read, or null when the feature is off,
	// the mode is below 2, the pass traces diffuse, or this is the planar water view (which renders its own sky).
	// Code Modification - RT Hit Environment: Request the fallback sky without changing first-ray misses.
	CTexture* GetDynamicSkyEnvironment(bool bDiffuse, bool bHitEnvironment = false);
	void      BindSkyEnvironment(CSvoFullscreenPass& rp, bool bDiffuse);
	// End of Code Modification - SVOGI Dynamic Sky Environment
	// Code Modification - SVOGI Reflection Fog: Fog of the level along the reflected path of the specular passes of
	// integration modes 2 and 3. Inactive passes keep their original permutation and bind nothing.
	bool   IsReflectionFogActive() const;
	uint64 GetReflectionFogFlags(bool bActive) const;
	void   BindReflectionFogTextures(CSvoFullscreenPass& rp, bool bActive);
	void   SetupReflectionFogConstants(CSvoFullscreenPass& rp, bool bActive);
	// Code Modification - SVOGI Distant Terrain: Bind the root terrain atlases only in reflection passes.
	void   BindDistantTerrain(CSvoFullscreenPass& rp, bool enabled, Vec4& color, Vec4& height);
	bool   m_bReflectionFogVolume = false;   // the fog volume of the volumetric fog stage was bound for this pass
	// End of Code Modification - SVOGI Reflection Fog
	// Code Modification - SVOGI Volumetric Cloud Shadows: The shadow volume of the volumetric clouds for the cone trace
	// and the triangle reflection passes of integration modes 2 and 3.
	void   BindVolumetricCloudShadow(CSvoFullscreenPass& rp, bool bVoxelSpecular = false);
	void   SetupVolumetricCloudShadowConstants(CSvoFullscreenPass& rp);
	bool   m_bVolCloudShadowBound = false;   // the cloud shadow volume was bound for this pass
	// End of Code Modification - SVOGI Volumetric Cloud Shadows
	void UpdateBvhGpuScene();
	void ReleaseBvhGpuScene(bool retainUploadBuffers); // Code Modification - DX12 BVH Mode Transitions: Separate upload allocations from the scene.
	bool UploadBvhBuffer(SSvoBvhGpuScene::EBuffer id, const void* pData, uint32 count, uint32 stride); // Code Modification - BVH Buffer Allocation Failure: Publish only successful uploads.
	bool AppendBvhElements(CSvoComputePass& rp, const char* szTechnique, int stagingId, SSvoBvhGpuScene::EBuffer dstId, const void* pData, uint32 count, uint32 stride, uint32 dstOffset);
	bool CheckBvhMaterialAtlases();
	int  GetBvhMaterialSliceCode(int textureId);
	void UploadBvhMaterialAtlases();
	// Code Modification - BVH DXR Fallback: Report whether the selected producer ran.
	bool BvhReflectionShadePass(CSvoFullscreenPass& rp, const char* szTechnique, CTexture* pTarget, CTexture* pSecondTarget, CTexture* pHardwareHit, CTexture* pHardwareIds, bool bRayGen = false);
	// Code Modification - BVH Reflection Stability: Propagate trace submission failure to composition.
	bool BvhReflectionTracePass(CTexture* pMetadata);
	// Code Modification - BVH Reflection Denoiser: Use the legacy output whenever reconstruction is unavailable.
	// Code Modification - BVH Progressive Glossy Sampling: Reconstruction must replay the active backend's ray sequence.
	bool BvhReflectionReconstructPass(CTexture* pMetadata, bool bHardware);
	// Code Modification - Independent Indirect Lighting: An optional voxel base selects the legacy composition.
	void BvhReflectionComposePass(CTexture* pReconstruction, CTexture* pVoxelBase);
	// Code Modification - BVH Rough Reflection Blur: Run at the trace resolution before composing the reflection.
	CTexture* BvhReflectionRoughBlurPass(CTexture* pInput);
	CTexture* BvhReflectionTemporalPass(bool bHardware);
	bool CanReuseRasterDiffuse() const; // Code Modification - BVH Raster Diffuse
	bool CanReuseBvhReflectionHistory(bool bHardware, int width, int height) const;
	void GetBvhReflectionHistorySettings(Vec4& traceSettings, Vec4& shadingSettings) const;
	// End of Code Modification - BVH Reflection Denoiser
	// Code Modification - Ray Tracing Warmup: A pending DXR pass should not trigger a software compile.
	enum class EBvhHardwareResult { Unavailable, Pending, Rendered };
	EBvhHardwareResult BvhReflectionHardwarePasses(CTexture* pMetadata);
	// End of Code Modification - Ray Tracing Warmup

	SSvoBvhGpuScene m_bvhGpu;
	// Code Modification - Probe GI: The field and native D3D11 bridge belong to the renderer instance.
#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)
	bool UpdateProbeGI();
	bool BindProbeGIReflectionField(CSvoFullscreenPass& pass) const;
	std::unique_ptr<SProbeGIHostState> m_probeGiHost;
#endif
	// End of Code Modification - Probe GI
	// End of Code Modification - SVOGI Triangle Reflections Renderer
	// Code Modification - SVOGI Triangle Reflections Hardware Backend
	#if (CRY_RENDERER_DIRECT3D >= 120)
	bool InitBvhHardware();
	bool BvhHardwareTrace(CTexture* pRayOrigin, CTexture* pRayDirection, CTexture* pHit, CTexture* pIds, const Vec3& vSunDirection);

	CSvoBvhHardwareScene     m_bvhHardwareScene;
	CSvoBvhHardwareTracePass m_bvhHardwareTrace;
	// What the acceleration structures were built from, so they follow the software buffers step by step.
	uint32                                  m_bvhHardwareLayoutGeneration = 0;
	// Code Modification - SVOGI Deformable Reflections: Match DXR BLAS data to the uploaded triangle revisions.
	uint32                                  m_bvhHardwareGeometryGeneration = 0;
	std::vector<_smart_ptr<I3DEngine::SSvoBvhMeshData>> m_bvhHardwareMeshData;
	// End of Code Modification - SVOGI Deformable Reflections
	_smart_ptr<I3DEngine::SSvoBvhInstances> m_pBvhHardwareInstances;
	bool                                    m_bBvhHardwareInitTried = false;
	#endif
	// End of Code Modification - SVOGI Triangle Reflections Hardware Backend
	static CSvoRenderer*              s_pInstance;
	std::atomic<SReflectionStatus> m_reflectionStatus{ SReflectionStatus{} }; // Code Modification - Independent Indirect Lighting
	PodArray<I3DEngine::SSvoNodeInfo> m_arrNodeInfo;

	std::unique_ptr<SSvoPrimitivePasses> m_pPasses;

	// Code Modification - Water Volume Planar SVOGI: The recursive pipeline must not overwrite main-view passes or history.
	std::unique_ptr<SSvoPrimitivePasses> m_pWaterVolumePasses;
	const CRenderView* m_pWaterVolumeOutputView = nullptr;
	int m_waterVolumeOutputFrame = -1;
	bool m_bWaterVolumeSpecularReady = false;
	bool m_bWaterVolumeDiffuseReady = false;
	bool m_bTracingWaterVolume = false;
	_smart_ptr<CTexture> m_pWaterVolumeSunDepth;
	_smart_ptr<CTexture> m_pWaterVolumeSunColor;
	_smart_ptr<CTexture> m_pWaterVolumeSunNormals;
	Matrix44A m_waterVolumeSunProjection = IDENTITY;
	float m_waterVolumeSunRecpFar = 0.0f;
	// End of Code Modification - Water Volume Planar SVOGI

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
	  INIT_SVO_CVAR(int, e_svoTI_ReflectionMethod);                  \
	  INIT_SVO_CVAR(int, e_svoTI_LegacyReflectionComposition);       \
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
	  /* Code Modification - SVOGI Triangle Reflections CVars: Values the renderer reads every frame. */ \
	  INIT_SVO_CVAR(int,   e_svoTI_BVH_Backend);                    \
	  INIT_SVO_CVAR(float, e_svoTI_BVH_MaxDistRay);                 \
	  INIT_SVO_CVAR(float, e_svoTI_BVH_MaxDistCam);                 \
	  INIT_SVO_CVAR(float, e_svoTI_BVH_MinSmoothness);              \
	  INIT_SVO_CVAR(float, e_svoTI_BVH_ResScale);                   \
	  INIT_SVO_CVAR(int, e_svoTI_BVH_ReflectionDenoiser);           \
	  INIT_SVO_CVAR(int, e_svoTI_BVH_HitMaterialMaps);              \
	  INIT_SVO_CVAR(int,   e_svoTI_BVH_Samples);                    \
	  INIT_SVO_CVAR(int,   e_svoTI_BVH_UploadKBPerFrame);           \
	  INIT_SVO_CVAR(int,   e_svoTI_BVH_SunShadowRay);               \
	  INIT_SVO_CVAR(float, e_svoTI_BVH_HitIndirect);                \
	  INIT_SVO_CVAR(int,   e_svoTI_BVH_HitIndirectCones);           \
	  INIT_SVO_CVAR(int,   e_svoTI_BVH_HitSecondaryIndirectCones); /* Code Modification - BVH Secondary Hit Indirect */ \
	  INIT_SVO_CVAR(int,   e_svoTI_BVH_MirrorCheckerboard); /* Code Modification - BVH Mirror Ray Density */ \
	  INIT_SVO_CVAR(float, e_svoTI_BVH_RoughnessTraceReduction); /* Code Modification - BVH Roughness Ray Density */ \
	  INIT_SVO_CVAR(int,   e_svoTI_BVH_DXRBatchRefits); /* Code Modification - BVH DXR Refit Batching */ \
	  INIT_SVO_CVAR(int,   e_svoTI_BVH_MaterialTexRes);             \
	  INIT_SVO_CVAR(int,   e_svoTI_BVH_MaterialSlices);             \
	  INIT_SVO_CVAR(int,   e_svoTI_BVH_Debug);                      \
	  INIT_SVO_CVAR(float, e_svoTI_BVH_VoxelFallback);              \
	  INIT_SVO_CVAR(float, e_svoTI_BVH_HitSpecular);                \
	  INIT_SVO_CVAR(int,   r_RT_Reflections_HitEnvironmentFallback); /* Code Modification - RT Hit Environment */ \
	  INIT_SVO_CVAR(int,   r_RT_Reflections_ReuseRasterDiffuse); /* Code Modification - BVH Raster Diffuse */ \
	  INIT_SVO_CVAR(int,   r_RT_Reflections_HitDiffuseProbes); /* Code Modification - BVH Hit Diffuse Probes */ \
	  /* End of Code Modification - SVOGI Triangle Reflections CVars */ \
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
	  /* Code Modification - SVOGI Dynamic Sky Environment */        \
	  INIT_SVO_CVAR(int,   e_svoTI_ReflectSkyClouds);               \
	  /* End of Code Modification - SVOGI Dynamic Sky Environment */ \
	  /* Code Modification - SVOGI Reflection Fog */                 \
	  INIT_SVO_CVAR(int,   e_svoTI_ReflectFog);                     \
	  /* End of Code Modification - SVOGI Reflection Fog */          \
	  /* Code Modification - SVOGI Volumetric Cloud Shadows */       \
	  INIT_SVO_CVAR(int,   e_svoTI_VolumetricCloudShadows);         \
	  INIT_SVO_CVAR(int,   e_svoTI_VoxelReflectionCloudShadows);   \
	  /* End of Code Modification - SVOGI Volumetric Cloud Shadows */ \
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
