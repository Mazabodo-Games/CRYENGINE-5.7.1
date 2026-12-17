// Copyright 2014-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#if defined(FEATURE_SVO_GI)

	#include "GraphicsPipeline/Common/ComputeRenderPass.h"
	#include "GraphicsPipeline/Common/FullscreenPass.h"
	#include "Denoisers/ReflectionDenoiserNRD.h" // Code Modification - RT Reflections NRD Denoiser
	// Code Modification - SVOGI Triangle Reflections Hardware Backend: Only the Direct3D 12 renderer has ray tracing hardware to use.
	#if (CRY_RENDERER_DIRECT3D >= 120)
		#include "RayTracing/DX12/HardwareRayTracing.h"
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
	bool hasIrradianceCacheBinding = false; // Code Modification - BVH Hit Indirect Cache: output UAV 4 holds the cache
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
#include "GI/ProbeGIHost.h" // Code Modification - Probe GI
#include "GI/SurfelGIHost.h" // Code Modification - Surfel GI
#include <atomic> // Code Modification - Independent Indirect Lighting
#include <functional> // Code Modification - GI Shader Prewarm
#include <unordered_map> // Code Modification - BVH Material Slice Map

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
	// Code Modification - BVH Material Slice Map: Slice holding each texture, kept equal to items[].pTexture so a lookup
	// does not scan every slice per material per frame. A texture is in at most one slice, and items keep it referenced,
	// so the pointer key cannot be reused by another texture while it is mapped.
	std::unordered_map<CTexture*, int> sliceOfTexture;
	// End of Code Modification - BVH Material Slice Map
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
	// Code Modification - BVH GPU Local Scene Buffers: Four more staging slots feed the video memory copies of the
	// instance tree, instances, materials and hit material maps.
	CGpuBuffer           staging[7];
	uint32               stagingCapacity[7] = {};
	bool                 localSceneBuffers = false; // whether those four buffers were created in video memory
	// End of Code Modification - BVH GPU Local Scene Buffers
	// Code Modification - BVH Pose Upload Ring: Pose ranges are copied every frame. Mapping the same staging buffer while the
	// GPU still read it made the driver substitute a new allocation, which sometimes stalled the render thread for 15-20 ms.
	// Each of the three range kinds (nodes, triangles, attributes) rotates over its own buffers instead.
	static const int     kPoseStagingRing = 4;
	CGpuBuffer           poseStaging[3][kPoseStagingRing];
	uint32               poseStagingCapacity[3][kPoseStagingRing] = {};
	int                  poseStagingSlot = 0;
	// End of Code Modification - BVH Pose Upload Ring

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
	// Code Modification - BVH Wide Nodes: The four-wide copy lives in the same buffers, after the binary nodes.
	// The BLAS buffer is twice as large and holds each mesh's wide tree at wideBlasBase + its binary node offset;
	// the TLAS buffer holds the wide tree after the binary one. wideValid drops when a tree cannot be converted.
	bool                 wideNodes = false;
	bool                 wideValid = false;
	uint32               wideBlasBase = 0;
	uint32               wideTlasStart = 0;
	uint32               wideTlasCount = 0;
	// End of Code Modification - BVH Wide Nodes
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
	bool uploadedHitMapsHaveBlend = false; // Code Modification - RT Reflections Blend Layer Without Maps: a resolved blend layer is in the table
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
	// Code Modification - RT Reflection Glossy Blur: Set 0 blurs the ray traced reflection, set 1 the screen depth trace.
	// Per set: three downsampled levels and the combined output (passes 0-2 build the levels, pass 3 combines them).
	CSvoFullscreenPass   m_passGlossyBlur[2][4];
	_smart_ptr<CTexture> pRT_GLOSSY_BLUR[2][4];
	CTexture*            pScreenDepthSpecularOut = nullptr; // what the lighting reads: the blurred depth trace
	// End of Code Modification - RT Reflection Glossy Blur
	CSvoFullscreenPass   m_passBvhRayGen;          // hardware backend only
	CSvoFullscreenPass   m_passBvhShadeHardware;   // hardware backend only
	CSvoFullscreenPass   m_passBvhTraceRays;       // Code Modification - BVH Split Trace: software search of the generated rays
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
	// Code Modification - RT Reflections NRD Denoiser: NRD inputs and output at the trace resolution. Created only while
	// denoiser mode 3 runs and released as soon as another mode is selected.
	CSvoFullscreenPass   m_passBvhNrdPrepare;
	CSvoFullscreenPass   m_passBvhNrdResolve;
	CSvoFullscreenPass   m_passBvhNrdConfidence; // Code Modification - RT Reflection NRD Moving Hit History
	_smart_ptr<CTexture> pRT_BVH_NRD_NORMAL_ROUGHNESS; // NRD normal and linear roughness packing
	_smart_ptr<CTexture> pRT_BVH_NRD_VIEWZ;            // view-space Z, beyond the denoising range where NRD must not look
	_smart_ptr<CTexture> pRT_BVH_NRD_MOTION;           // screen-space motion in UV units
	_smart_ptr<CTexture> pRT_BVH_NRD_RADIANCE;         // noisy radiance and world-space hit distance
	_smart_ptr<CTexture> pRT_BVH_NRD_OUTPUT;           // denoised radiance and hit distance (UAV)
	_smart_ptr<CTexture> pRT_BVH_NRD_RESOLVED;         // denoised radiance with the reconstructed coverage, as compose reads it
	_smart_ptr<CTexture> pRT_BVH_NRD_CONFIDENCE;       // Code Modification - RT Reflection NRD Moving Hit History: 0 where the history must be dropped
	_smart_ptr<CTexture> pRT_BVH_NRD_MOVING[2];        // Code Modification - RT Reflection NRD Character Ghosting: animated mesh masks of this and the previous frame
	int                  nrdMovingIndex = 0;           // Code Modification - RT Reflection NRD Character Ghosting: which mask this frame writes
	// End of Code Modification - RT Reflections NRD Denoiser
	// Code Modification - RT Reflections Ray Reconstruction: Hit distance guide of DLSS Ray Reconstruction at the render
	// resolution. Created only while RR denoises the reflections and released when it stops.
	CSvoFullscreenPass   m_passBvhRRHitDistance;
	_smart_ptr<CTexture> pRT_BVH_RR_HIT_DISTANCE;      // world-space distance from the receiver to the reflected hit
	// End of Code Modification - RT Reflections Ray Reconstruction
	// End of Code Modification - BVH Reflection Temporal History
	// End of Code Modification - BVH Reflection Denoiser
	_smart_ptr<CTexture> pRT_BVH_FIN_OUT;          // voxel specular with the triangle reflections laid over it
	_smart_ptr<CTexture> pRT_BVH_RAY_ORIGIN;       // hardware backend: ray origin (xyz) and pixel weight (w)
	_smart_ptr<CTexture> pRT_BVH_RAY_DIRECTION;    // hardware backend: ray direction (xyz) and longest distance (w)
	_smart_ptr<CTexture> pRT_BVH_HIT;              // hardware backend: distance, barycentrics, sun visibility
	_smart_ptr<CTexture> pRT_BVH_IDS;              // hardware backend: instance index and triangle slot
	// Code Modification - RT Reflections Receiver Key: Copies of the full resolution depth and G-buffer under each trace pixel
	// centre, written by the object ray generation of the main view and read by the reconstruction and compose taps.
	_smart_ptr<CTexture> pRT_BVH_RECEIVER_DEPTH;    // linear depth (the value SampleLinearDepth returns), full float
	_smart_ptr<CTexture> pRT_BVH_RECEIVER_GBUFFER;  // rgb = G-buffer 0 normal bytes, a = G-buffer 2 smoothness byte
	CRenderView*         pBvhReceiverKeyView = nullptr; // view and frame the key was written for; any other reader ignores it
	int                  bvhReceiverKeyFrame = -1;
	// End of Code Modification - RT Reflections Receiver Key
	// Code Modification - BVH Split Trace: Render targets, unlike the unordered-access hit targets of the hardware backend.
	_smart_ptr<CTexture> pRT_BVH_SW_HIT;           // software split: distance, barycentrics, sun visibility (-1 unknown, -2 incomplete search)
	_smart_ptr<CTexture> pRT_BVH_SW_IDS;           // software split: instance index and triangle slot
	// End of Code Modification - BVH Split Trace
	bool                 bBvhSpecularReady = false;
	// Code Modification - Independent Indirect Lighting: Track what the current frame produced.
	bool                 bBvhUsesProbeBase = false;
	bool                 bVoxelSpecularReady = false;
	bool                 bVoxelDiffuseReady = false; // Code Modification - BVH Raster Diffuse: Reuse only diffuse generated for the current view.
	// Code Modification - RT Reflections Compose In Shading: The compose pass of this frame was skipped; tiled shading either
	// upsamples pBvhComposeSource itself or runs the compose late (ComposePendingBvhSpecular). The constants are the ones
	// the compose pass would have set, so the upsample selects the same texels with the same weights.
	CTexture*            pBvhComposeSource = nullptr;
	CRenderView*         pBvhComposeView = nullptr;   // main view the skipped compose belongs to
	bool                 bBvhComposePending = false;
	bool                 bBvhComposedInShading = false;
	Vec4                 bvhComposeTraceSize = Vec4(0.0f, 0.0f, 0.0f, 0.0f); // trace width, height, 1/width, 1/height
	Vec4                 bvhComposeParams = Vec4(0.0f, 0.0f, 0.0f, 0.0f);    // depth target width, height, empty skip flag, unused
	// End of Code Modification - RT Reflections Compose In Shading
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
	static bool          ReplacesScreenSpaceReflections(); // Code Modification - RT Reflections Replace SSR
	void                 UpdateCompute(CRenderView* pRenderView);
	// Code Modification - Render Thread Query Cache: Same copy as InitCVarValues, with the console lookups done once.
	void                 InitCVarValuesCachedLookup();
	// End of Code Modification - Render Thread Query Cache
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
	static bool      RsmConsumed(); // Code Modification - RT Reflection Unused RSM
	float            GetBvhMinSmoothness() const; // Code Modification - RT Reflections Lightweight Roughness Cut
	// Code Modification - RT Reflection Checkerboard Any Scale: Values 1 and 2 keep their native-resolution gate; 3 drops it.
	bool             MirrorCheckerboardAllowed() const { return e_svoTI_BVH_ResScale >= 1.0f || e_svoTI_BVH_MirrorCheckerboard == 3; }
	// End of Code Modification - RT Reflection Checkerboard Any Scale
	static CTexture*     GetRsmNormlMap(CGraphicsPipeline& graphicsPipeline, const ShadowMapFrustum& rFr, bool bCheckUpdate = false);
	ShadowMapFrustum*    GetRsmSunFrustum(const CRenderView* pRenderView) const;
	CTexture*            GetTroposphereMinRT();
	CTexture*            GetTroposphereMaxRT();
	CTexture*            GetTroposphereShadRT();
	CTexture*            GetTracedSunShadowsRT();
	CTexture*            GetDiffuseFinRT(const CRenderView* pForView = nullptr);
	CTexture*            GetSpecularFinRT();
	// Code Modification - RT Reflections Compose In Shading: Tiled shading asks for the trace resolution source, or makes
	// the skipped compose run before it reads the full resolution target.
	CTexture*            GetSpecularComposeSource(Vec4& traceSize, Vec4& params);
	void                 MarkSpecularComposedInShading();
	void                 ComposePendingBvhSpecular();
	// End of Code Modification - RT Reflections Compose In Shading
	// Code Modification - Probe GI Ambient Occlusion: Only the native field's main view uses its AO profile.
	// Code Modification - Probe GI Live Sky: Request the sky before diffuse tracing.
	bool                 WantsProbeGILiveSky();
	bool                 UsesProbeGIView(const CRenderView* pView);
	// Code Modification - GI Off Mode: The GI's SSAO scale belongs to its diffuse output; with GI off the screen-space AO keeps its own strength.
	float                GetSsaoAmount()           { return IsActive() && !m_texInfo.bDiffuseGIOff ? e_svoTI_SSAOAmount : 1.f; }
	// End of Code Modification - GI Off Mode
	float                GetVegetationMaxOpacity() { return e_svoTI_VegetationMaxOpacity; }
	CTexture*            GetRsmPoolCol()           { return IsActive() ? s_pRsmPoolCol.get() : NULL; }
	CTexture*            GetRsmPoolNor()           { return IsActive() ? s_pRsmPoolNor.get() : NULL; }
	static void          GetRsmTextures(_smart_ptr<CTexture>& pRsmColorMap, _smart_ptr<CTexture>& pRsmNormlMap, _smart_ptr<CTexture>& pRsmPoolCol, _smart_ptr<CTexture>& pRsmPoolNor);
	ColorF               GetSkyColor()             { return m_texInfo.vSkyColorTop; }
	// Code Modification - SVOGI Dynamic Sky Environment: The level probe stays the fallback below the horizon.
	CTexture*            GetGlobalSpecularCubemap() const { return static_cast<CTexture*>(m_texInfo.pGlobalSpecCM.get()); }
	// End of Code Modification - SVOGI Dynamic Sky Environment

	void                 FillForwardParams(SForwardParams& svogiParams, bool enable = true) const;

	// Code Modification - RTAO: Ray traced ambient occlusion of the SSDO stage (r_ssdoMethod 4), traced against the triangle BVH.
	struct SRayTracedAOFrame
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
			if (m_inactivePasses[i].pipeline.expired())
				m_inactivePasses.erase(m_inactivePasses.begin() + i);
			else
				++i;
		}
		if (m_pPasses && !m_pPassesPipeline.expired())
		{
			// Keep at most four other sets; the least recently drawn pipeline gives its set up first.
			if (m_inactivePasses.size() >= 4)
				m_inactivePasses.erase(m_inactivePasses.begin());
			m_inactivePasses.push_back({ m_pPassesPipeline, std::move(m_pPasses) });
		}
		m_pPasses.reset();
		for (size_t i = 0; i < m_inactivePasses.size(); ++i)
		{
			if (m_inactivePasses[i].pipeline.lock() == pGraphicsPipeline && m_inactivePasses[i].pPasses->currentKey == pGraphicsPipeline->GetKey())
			{
				m_pPasses = std::move(m_inactivePasses[i].pPasses);
				m_inactivePasses.erase(m_inactivePasses.begin() + i);
				break;
			}
		}
		if (!m_pPasses)
			m_pPasses = stl::make_unique<SSvoPrimitivePasses>(pGraphicsPipeline.get());
		m_pPassesPipeline = pGraphicsPipeline;
	}
	// End of Code Modification - SVOGI Passes Per Pipeline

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
	// Code Modification - RT Reflections Voxel Readiness: SVOGI is selected but its voxel tree is still streaming.
	bool IsBvhReflectionVoxelWarming() const;
	// End of Code Modification - RT Reflections Voxel Readiness
	bool UsesSpecularOnlyVoxelRadiance() const; // Code Modification - Independent Indirect Lighting
	bool IsSpecularFromDiffuseRequired() const; // Code Modification - Independent Indirect Lighting
	void ScreenDepthSpecularPass(); // Code Modification - Independent Indirect Lighting
	// Code Modification - RT Reflections Denoiser Status: Also receives the denoiser that composed this frame (0 when none ran).
	void PublishReflectionStatus(bool bComposedHardware, int appliedDenoiser); // Code Modification - Independent Indirect Lighting
	// End of Code Modification - RT Reflections Denoiser Status
	void ReleaseUnusedSpecularTargets(bool bVoxelSpecular, bool bTriangleSpecular); // Code Modification - Independent Indirect Lighting
	// Code Modification - GI Off Mode: Returns the voxel diffuse targets while no diffuse pass runs.
	void ReleaseDiffuseTargets();
	// End of Code Modification - GI Off Mode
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
	void   BindVolumetricCloudShadow(CSvoFullscreenPass& rp, bool bVoxelSpecular = false, bool bTriangleReflection = false); // Code Modification - RT Reflection Cloud Shadows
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
	// Code Modification - RT Reflection Probe Permutation Fallback: The pass body, with the Probe GI shader flags it may drop.
	enum EBvhProbeFlagDrop { eBvhProbeDrop_None = 0, eBvhProbeDrop_Field = 1, eBvhProbeDrop_FieldAndTriangleOnly = 2 };
	bool BvhReflectionShadePassFlags(CSvoFullscreenPass& rp, const char* szTechnique, CTexture* pTarget, CTexture* pSecondTarget, CTexture* pHardwareHit, CTexture* pHardwareIds, bool bRayGen, int probeFlagDrop);
	uint32 m_bvhProbeFallbackLogged = 0;
	// End of Code Modification - RT Reflection Probe Permutation Fallback
	// Code Modification - BVH Reflection Stability: Propagate trace submission failure to composition.
	bool BvhReflectionTracePass(CTexture* pMetadata);
	// Code Modification - BVH Split Trace: Ray generation, software search and hit lighting as three passes.
	bool BvhReflectionSplitTracePasses(CTexture* pMetadata);
	bool m_bBvhSoftwareSplitTrace = false; // the passes below are software, whatever textures they read
	// End of Code Modification - BVH Split Trace
	// Code Modification - BVH Hit Indirect Cache: World-space hash grid of the indirect light at reflected hits.
	// Allocated only while r_RT_Reflections_HitIndirectCache is on and rebuilt empty for a new scene layout or GI mode.
	bool UpdateBvhIrradianceCache();
	// Code Modification - BVH Hit Indirect Cache Lifetime: Drops the primitives that hold the cache UAV before the buffer is
	// released or recreated (see the definition).
	void DetachBvhIrradianceCache();
	// End of Code Modification - BVH Hit Indirect Cache Lifetime
	CGpuBuffer m_bvhIrradianceCache;
	bool       m_bvhIrradianceCacheReady = false;
	uint32     m_bvhIrradianceCacheLayout = 0;
	int        m_bvhIrradianceCacheMode = -1; // Code Modification - BVH Hit Lighting Cache: GI mode * 2 + 1 while the cells hold all the diffuse light.
	int        m_bvhIrradianceCacheFrame = -1;
	// End of Code Modification - BVH Hit Indirect Cache
	// Code Modification - BVH Reflection Denoiser: Use the legacy output whenever reconstruction is unavailable.
	// Code Modification - BVH Progressive Glossy Sampling: Reconstruction must replay the active backend's ray sequence.
	bool BvhReflectionReconstructPass(CTexture* pMetadata, bool bHardware);
	bool BvhReceiverKeyUsable(const CTexture* pTrace) const; // Code Modification - RT Reflections Receiver Key
	// Code Modification - Independent Indirect Lighting: An optional voxel base selects the legacy composition.
	void BvhReflectionComposePass(CTexture* pReconstruction, CTexture* pVoxelBase);
	// Code Modification - RT Reflections Compose In Shading: True when the compose of this frame can be left to tiled shading.
	bool CanComposeBvhSpecularInShading(CTexture* pResolved, CTexture* pVoxelBase);
	// End of Code Modification - RT Reflections Compose In Shading
	// Code Modification - BVH Rough Reflection Blur: Run at the trace resolution before composing the reflection.
	CTexture* BvhReflectionRoughBlurPass(CTexture* pInput);
	CTexture* GlossyBlurPass(int set, CTexture* pInput, bool bPremultiply, float startSmoothness); // Code Modification - RT Reflection Glossy Blur
	CTexture* BvhReflectionTemporalPass(bool bHardware);
	bool CanReuseRasterDiffuse() const; // Code Modification - BVH Raster Diffuse
	bool CanReuseBvhReflectionHistory(bool bHardware, int width, int height) const;
	void GetBvhReflectionHistorySettings(Vec4& traceSettings, Vec4& shadingSettings) const;
	// End of Code Modification - BVH Reflection Denoiser
	// Code Modification - Ray Tracing Warmup: A pending DXR pass should not trigger a software compile.
	enum class EBvhHardwareResult { Unavailable, Pending, Rendered };
	EBvhHardwareResult BvhReflectionHardwarePasses(CTexture* pMetadata);
	// Code Modification - RT Reflections NRD Denoiser: Mode 3 runs NRD ReLAX on the reconstructed trace. The
	// effective mode can differ from the CVar (mode 2 when NRD is unavailable or the view is not the main one).
	int  GetBvhReflectionDenoiser() const { return m_bvhEffectiveDenoiser; }
	void UpdateBvhReflectionDenoiserMode();
	bool UsesNrdReflectionDenoiser() const;
	CTexture* BvhReflectionNrdPass(bool bHardware);
	void ReleaseBvhNrdTargets();
	std::unique_ptr<CReflectionDenoiserNRD> m_pNrdReflectionDenoiser;
	int  m_bvhEffectiveDenoiser = 2;
	// Code Modification - Instant Denoiser Switch: The mode the main view runs, and whether a newer request is waiting for its shaders.
	int  m_bvhMainViewDenoiser = -1;
	bool m_bBvhDenoiserHeld = false;
	// End of Code Modification - Instant Denoiser Switch
	bool m_bNrdResetHistory = true;
	int m_bvhGIStateKey = -1; // Code Modification - RT Reflections GI Switch History: GI mode and tree readiness of the last traced frame
	bool m_bNrdCreationFailed = false;
	Matrix44A m_nrdPreviousViewProjection = IDENTITY; // transposed, unjittered
	Vec3 m_nrdHistoryCameraPosition = Vec3(ZERO);
	Vec3 m_nrdHistoryCameraDirection = Vec3(ZERO);
	int  m_nrdHistoryFrame = -1;
	// End of Code Modification - RT Reflections NRD Denoiser
	// Code Modification - RT Reflections Denoiser Status: The log line follows the requested, resolved and applied modes.
	void LogBvhReflectionDenoiserStatus(int appliedDenoiser);
	int  m_bvhLoggedDenoiser[3] = { -1, -1, -1 }; // requested, resolved, applied
	int  m_bvhCandidateAppliedDenoiser = -1;
	int  m_bvhCandidateAppliedFrames = 0;
	// End of Code Modification - RT Reflections Denoiser Status
	// Code Modification - RT Reflections Shader Prewarm: r_RT_Reflections_ShaderPrewarm 1 requests the reflection permutations of
	// every denoiser mode through the engine's asynchronous shader compiler once the BVH is ready, a few per frame, so the first
	// switch finds them compiled. Shading passes record their flags here, because the other modes reuse them with another technique.
	void UpdateBvhReflectionShaderPrewarm();
	void NoteBvhReflectionTechnique(const char* szTechnique, uint64 rtFlags);
	// Code Modification - RT Reflections Hit Maps Readiness: True once the pixel shader of this permutation is compiled; a
	// permutation that is not yet compiled is submitted to the background compiler by the same query.
	bool IsBvhReflectionPermutationReady(const char* szTechnique, uint64 rtFlags);
	bool IsBvhDenoiserSwitchReady(bool bToFiltered); // Code Modification - Instant Denoiser Switch
	// End of Code Modification - RT Reflections Hit Maps Readiness
	struct SBvhPrewarmEntry { CCryNameTSCRC technique; uint64 rtFlags; };
	std::vector<SBvhPrewarmEntry> m_bvhUsedTechniques;
	std::vector<SBvhPrewarmEntry> m_bvhWaterTechniques; // Code Modification - Water Reflections RT Prewarm: the water passes' own permutations
	bool m_bWaterReflectionShaderWaiting = false; // Code Modification - Water Reflections RT Prewarm: a visible water trace waited for its shader
	std::vector<SBvhPrewarmEntry> m_bvhPrewarmDone;
	std::vector<SBvhPrewarmEntry> m_bvhPrewarmInFlight; // submitted, compiling in the background; polled, never resubmitted
	size_t m_bvhPrewarmPollCursor = 0;
	bool   m_bvhReflectionShaderWaiting = false; // the last frame's own reflection permutation was still compiling
	CTimeValue m_bvhPrewarmStart;
	bool m_bvhPrewarmComplete = false;
	// End of Code Modification - RT Reflections Shader Prewarm
	// Code Modification - RT Reflections Hold: With the prewarm on, a frame whose trace could not run (its new permutation is
	// still compiling after a switch) keeps the last composed triangle reflection instead of the non-RT fallback, while the
	// camera stays where that reflection was composed and for a bounded time, so a switch shows no gap.
	bool HoldBvhReflection(CRenderView* pRenderView);
	const char* BvhReflectionHoldBlocker(CRenderView* pRenderView) const; // nullptr when the last composition can be kept
	void NoteBvhReflectionComposed(CRenderView* pRenderView);
	Vec3       m_bvhHoldCameraPos = Vec3(ZERO);
	Vec3       m_bvhHoldCameraDir = Vec3(ZERO);
	CTimeValue m_bvhHoldComposedTime;
	CTexture*  m_bvhHoldTarget = nullptr; // identity of the target the reflection was composed into; a new target holds nothing
	int        m_bvhHoldFrame = -1;       // last frame that composed or held; a gap breaks the chain
	bool       m_bvhHolding = false;
	bool       m_bvhProbeDropComposed = false; // this frame shaded without the Probe field: not a reflection worth keeping
	// End of Code Modification - RT Reflections Hold
	// Code Modification - RT Reflections Ray Reconstruction: While DLSS Ray Reconstruction runs (r_DLSS_RR 1, D3D12) it
	// denoises the reflections of the main view: they skip the temporal, NRD and blur passes (only the hole-filling
	// reconstruction stays) and the pass publishes the RR guides with the hit distance of the trace.
	bool UsesRayReconstructionReflections() const { return m_bBvhRayReconstruction; }
	void BvhReflectionRayReconstructionGuides(bool bTraceValid);
	void ReleaseBvhRayReconstructionTargets();
	bool m_bBvhRayReconstruction = false;         // the view being rendered hands its reflections to RR
	bool m_bBvhRayReconstructionMainView = false; // state of the main view, to log changes and free the guide once
	// End of Code Modification - RT Reflections Ray Reconstruction
	// End of Code Modification - Ray Tracing Warmup

	SSvoBvhGpuScene m_bvhGpu;
	// Code Modification - GI File Layout: The Probe GI members below are defined in GI/ProbeGI.cpp and the Surfel GI and shader
	// prewarm members in GI/SurfelGI.cpp. Planned: own CProbeGIRenderer / CSurfelGIRenderer classes owning the host states, with
	// Init/Render/Release; CSvoRenderer would only select the active GI and call Render() (see the header of each file).
	// End of Code Modification - GI File Layout
	// Code Modification - Probe GI: The field and native D3D11 bridge belong to the renderer instance.
#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)
	bool UpdateProbeGI();
	bool BindProbeGIReflectionField(CSvoFullscreenPass& pass) const;
	// Code Modification - SRC Reflection Field: bounce cache of split radiance cascades for RT reflection hits.
	bool BindSRCReflectionCache(CSvoFullscreenPass& pass, Vec4& placement, Vec4& lod) const;
	void ReleaseSRCReflectionCache();
	// End of Code Modification - SRC Reflection Field
	std::unique_ptr<SProbeGIHostState> m_probeGiHost;
	// Code Modification - Surfel GI: The surfel cache replaces the probe field while Probe GI method 4 is selected.
	bool UpdateSurfelGI();
	std::unique_ptr<SSurfelGIHostState> m_surfelGiHost;
	// End of Code Modification - Surfel GI
	// Code Modification - GI Shader Prewarm: Background compile of the GI compute shaders (r_GI_ShaderPrewarm, r_GI_AsyncModeSwitch).
	void UpdateShaderPrewarm();
	static void StopShaderPrewarm();
public:
	// Background compile for other renderer features: work runs once per name on a below-normal-priority worker, without the
	// device; poll the state from the render thread and create device objects there once it is Ready. Defined in GI/SurfelGI.cpp.
	enum EBackgroundShaderWorkState { eBackgroundShaderWork_NotQueued = -1, eBackgroundShaderWork_Queued = 0, eBackgroundShaderWork_Compiling = 1,
		eBackgroundShaderWork_Ready = 2, eBackgroundShaderWork_Failed = 3 };
	static void QueueBackgroundShaderWork(const char* name, std::function<bool(const volatile bool*, std::string&)> work);
	static EBackgroundShaderWorkState GetBackgroundShaderWorkState(const char* name);
	// Code Modification - RT Reflection Glossy Blur Denoiser Scope: Denoiser 3 (NRD) keeps its own rough sampling and history, so the
	// polished trace and the roughness blur apply only to the other denoisers.
	bool UsesGlossyBlur() const
	{
		return e_svoTI_BVH_GlossyBlur && !UsesRayReconstructionReflections() && GetBvhReflectionDenoiser() != 3;
	}
	// End of Code Modification - RT Reflection Glossy Blur Denoiser Scope
protected:
	// End of Code Modification - GI Shader Prewarm
#endif
	// End of Code Modification - Probe GI
	// End of Code Modification - SVOGI Triangle Reflections Renderer
	// Code Modification - SVOGI Triangle Reflections Hardware Backend
	#if (CRY_RENDERER_DIRECT3D >= 120)
	bool InitBvhHardware();
	bool BvhHardwareTrace(CTexture* pRayOrigin, CTexture* pRayDirection, CTexture* pHit, CTexture* pIds, const Vec3& vSunDirection);
	// Code Modification - RTAO: The acceleration structures are shared by every ray query of a frame. Whoever traces first
	// brings them up to date; the reflections run before the AO, so the AO only updates them when no reflection did.
	bool UpdateBvhHardwareScene(ID3D12GraphicsCommandList* pCommandList, uint64 submissionFence, uint64 completedFence);
	int  m_bvhHardwareSceneFrame = -1;
	bool InitBvhHardwareScene();
	bool m_bBvhHardwareSceneInitTried = false;
	bool m_bBvhHardwareWarmupStarted = false;
	bool RayTracedAOPasses(const SRayTracedAOFrame& frame, bool bHardwareBvh);
	bool PrepareRayTracedAOTargets(int width, int height);
	void UpdateRayTracedAOPrewarm(bool bRequested);
	CSvoBvhHardwareAOPass m_rtaoPass;
	bool                  m_bRtaoPassReady = false;
	bool                  m_bRtaoPassFailed = false;
	_smart_ptr<CTexture>  m_pRtaoRaw;              // traced resolution: visibility, BVH ray cast, screen hit, traced
	_smart_ptr<CTexture>  m_pRtaoTraceDepth[2];    // traced resolution: depth of the traced pixel, this and the previous frame
	_smart_ptr<CTexture>  m_pRtaoHistory[2];       // traced resolution: accumulated visibility and frames
	_smart_ptr<CTexture>  m_pRtaoFiltered;         // traced resolution: first spatial filter step (the second writes the consumed history)
	_smart_ptr<CTexture>  m_pRtaoTiles;            // one value per 8x8 traced cells: open, occluded or mixed
	// Code Modification - RTAO Far Field: allocated only while r_RTAO_FarRadius is above the near radius.
	_smart_ptr<CTexture>  m_pRtaoFarRaw;           // traced resolution: far visibility, 1 where a far ray was cast this frame
	_smart_ptr<CTexture>  m_pRtaoFarHistory[2];    // traced resolution: far visibility and accumulated frames / 64
	bool                  m_bRtaoFarHistoryValid = false;
	bool                  PrepareRayTracedAOFarTargets(int width, int height, bool bEnabled);
	// End of Code Modification - RTAO Far Field
	_smart_ptr<CTexture>  m_pRtaoBlueNoise;        // 64x64, two channels
	std::vector<uint8>    m_rtaoBlueNoiseData;     // generated by the prewarm job, uploaded on first use
	bool                  m_bRtaoLastHardware = false;
	_smart_ptr<CTexture>  m_pRtaoOutput;           // full resolution, copied into the SSDO output
	int                   m_rtaoIndex = 0;
	int                   m_rtaoLastFrame = -100;
	int                   m_rtaoOwnerArea = 0;     // pixel count of the view the targets belong to (the largest one)
	int                   m_rtaoOwnerFrame = -100; // last frame that view rendered
	uint32                m_rtaoFrame = 0;
	uint32                m_rtaoPrevTraceSize[2] = { 0, 0 };
	Vec2                  m_rtaoPrevOffset = Vec2(0.0f, 0.0f);
	int                   m_rtaoLoggedState = -1;
	// End of Code Modification - RTAO
	// Code Modification - RT Sun Shadows: Passes, targets and the view the last traced mask belongs to.
	void                  UpdateRayTracedSunShadowPrewarm(bool bRequested);
	bool                  PrepareRayTracedSunShadowTargets(int width, int height, int traceWidth, int traceHeight);
	CSvoBvhHardwareAOPass m_rtShadowPass;
	bool                  m_bRtShadowPassReady = false;
	bool                  m_bRtShadowPassFailed = false;
	_smart_ptr<CTexture>  m_pRtShadowRaw;        // traced resolution: visibility, closest hit
	_smart_ptr<CTexture>  m_pRtShadowTiles;      // 8x8 traced cells: class, max hit
	_smart_ptr<CTexture>  m_pRtShadowRadius;     // traced resolution: penumbra radius
	_smart_ptr<CTexture>  m_pRtShadowTemp;       // horizontal filter step
	_smart_ptr<CTexture>  m_pRtShadowFiltered;
	_smart_ptr<CTexture>  m_pRtShadowRefined;    // full resolution hard visibility of refined pixels (half resolution trace only)
	_smart_ptr<CTexture>  m_pRtShadowOutput;     // full resolution: visibility, weight, complete distance, partial coverage
	int                   m_rtShadowLastFrame = -100;
	uint32                m_rtShadowLastViewKey = 0;
	int                   m_rtShadowOwnerArea = 0;
	int                   m_rtShadowOwnerFrame = -100;
	int                   m_rtShadowLoggedState = -1;
	int                   m_rtShadowLastMode = 0;
	// Code Modification - RT Sun Shadows Merged Vegetation: The last built instances hold auto-merged vegetation.
	bool                  m_bBvhHardwareHasMergedVegetation = false;
	// End of Code Modification - RT Sun Shadows Merged Vegetation
	// End of Code Modification - RT Sun Shadows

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
	// Code Modification - SVOGI Passes Per Pipeline: The pipeline m_pPasses belongs to, and the sets of the other pipelines.
	struct SInactivePasses
	{
		std::weak_ptr<CGraphicsPipeline>     pipeline;
		std::unique_ptr<SSvoPrimitivePasses> pPasses;
	};
	std::weak_ptr<CGraphicsPipeline> m_pPassesPipeline;
	std::vector<SInactivePasses>     m_inactivePasses;
	// End of Code Modification - SVOGI Passes Per Pipeline

	// Code Modification - Water Volume Planar SVOGI: The recursive pipeline must not overwrite main-view passes or history.
	std::unique_ptr<SSvoPrimitivePasses> m_pWaterVolumePasses;
	const CRenderView* m_pWaterVolumeOutputView = nullptr;
	int m_waterVolumeOutputFrame = -1;
	bool m_bWaterVolumeSpecularReady = false;
	bool m_bWaterVolumeDiffuseReady = false;
	bool m_bTracingWaterVolume = false;
	// Code Modification - Water Reflections: Passes and targets of each water family; swapped into m_pPasses while it traces.
	struct SWaterReflectionTrace
	{
		std::unique_ptr<SSvoPrimitivePasses> pPasses;
		_smart_ptr<CTexture> pOrigin, pDirection, pHit, pIds, pResult;
		const CRenderView*   pOutputView = nullptr;
		int                  outputFrame = -1;
	};
	void UpdateWaterReflectionRayTrace(CRenderView* pRenderView);
	bool TraceWaterReflection(CRenderView* pRenderView, int family, const Vec4& plane);
	SWaterReflectionTrace m_waterReflectionTrace[eWaterReflection_Count];
	bool m_bTracingWaterReflection = false;
	Vec4 m_waterReflectionPlane = Vec4(0.0f, 0.0f, 1.0f, 0.0f); // normal facing the camera, dot(n, p) = w
	Vec4 m_waterReflectionSettings = Vec4(0.0f, 0.0f, 0.0f, 0.0f); // geometry, searched, GI level, sun shadow ray
	bool m_bWaterReflectionHitMaterial = false; // Code Modification - Water Reflections RT Hit Material: r_*Reflections_RT_HitMaterial of the family being shaded
	// End of Code Modification - Water Reflections
	// Code Modification - Water Reflections RT Shared: With r_*Reflections_RT_Shared 1 the ray generation of the object RT reflections writes the water
	// ray at the pixels where a shared water plane is in front of the opaque surface, so one search serves both. The
	// water then only shades the hits it owns. Filled at the start of the frame's reflections; the hits are recorded by
	// whichever ray-buffer search ran (hardware or split software). Without them the water traces on its own.
	struct SWaterReflectionShared
	{
		bool               bActive = false;
		Vec4               mask = Vec4(0.0f, 0.0f, 0.0f, 0.0f); // y = ocean shared, z = water volume shared
		Vec4               planes[eWaterReflection_Count] = { Vec4(0.0f, 0.0f, 1.0f, 0.0f), Vec4(0.0f, 0.0f, 1.0f, 0.0f) };
		CTexture*          pHit = nullptr;
		CTexture*          pIds = nullptr;
		const CRenderView* pHitView = nullptr;
		int                hitFrame = -1;
	};
	void PrepareWaterReflectionShared(CRenderView* pRenderView);
	void RecordWaterReflectionSharedHits(CTexture* pHit, CTexture* pIds);
	bool ShadeWaterReflectionShared(CRenderView* pRenderView, int family, const Vec4& plane);
	SWaterReflectionShared m_waterReflectionShared;
	int m_waterReflectionSharedFamily = -1; // family whose shared hits the water shading pass is lighting, -1 otherwise
	// End of Code Modification - Water Reflections RT Shared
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
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_Backend, r_RT_Reflections_Backend);                    \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_MaxDistRay, r_RT_Reflections_MaxRayDistance);                 \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_MaxDistCam, r_RT_Reflections_MaxCameraDistance);                 \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_MinSmoothness, r_RT_Reflections_MinSmoothness);              \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_ResScale, r_RT_Reflections_ResolutionScale);                   \
	  INIT_SVO_CVAR_PUBLIC(int, e_svoTI_BVH_ReflectionDenoiser, r_RT_Reflections_Denoiser);           \
	  INIT_SVO_CVAR_PUBLIC(int, e_svoTI_BVH_HitMaterialMaps, r_RT_Reflections_HitMaterialMaps);              \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_Samples, r_RT_Reflections_Samples);                    \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_UploadKBPerFrame, r_RT_Reflections_BVH_UploadKBPerFrame);           \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_SunShadowRay, r_RT_Reflections_SunShadowRay);               \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_HitIndirect, r_RT_Reflections_HitIndirect);                \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_HitIndirectCones, r_RT_Reflections_HitIndirectCones);           \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_HitSecondaryIndirectCones, r_RT_Reflections_HitSecondaryIndirectCones); /* Code Modification - BVH Secondary Hit Indirect */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_MirrorCheckerboard, r_RT_Reflections_MirrorCheckerboard); /* Code Modification - BVH Mirror Ray Density */ \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_RoughnessTraceReduction, r_RT_Reflections_RoughnessTraceReduction); /* Code Modification - BVH Roughness Ray Density */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_DXRBatchRefits, r_RT_Reflections_BVH_DXRBatchRefits); /* Code Modification - BVH DXR Refit Batching */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_GpuLocalBuffers, r_RT_Reflections_BVH_GpuLocalBuffers); /* Code Modification - BVH GPU Local Scene Buffers */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_BatchPoseUploads, r_RT_Reflections_BVH_BatchPoseUploads); /* Code Modification - BVH CPU Cost */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_SwayPositionsOnly, r_RT_Reflections_BVH_SwayPositionsOnly); /* Code Modification - BVH Sway Positions Only */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_DXRLocalInstanceDescs, r_RT_Reflections_BVH_DXRLocalInstanceDescs); /* Code Modification - BVH CPU Cost */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_DXRTlasUpdate, r_RT_Reflections_BVH_DXRTlasUpdate); /* Code Modification - DXR TLAS Update */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_SunShadowBackfaceSkip, r_RT_Reflections_SunShadowBackfaceSkip); /* Code Modification - RT Reflection Sun Backface Skip */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_DistantTerrainCeiling, r_RT_Reflections_DistantTerrainCeiling); /* Code Modification - RT Reflection Distant Terrain Ceiling */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_FastTraceStructures, r_RT_Reflections_FastTraceStructures); /* Code Modification - RT Reflection Fast Trace Structures */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_NrdMovingHitReset, r_RT_Reflections_Denoiser_NRD_CharacterShortHistory); /* Code Modification - RT Reflection NRD Moving Hit History */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_NrdHistoryFrames, r_RT_Reflections_Denoiser_NRD_HistoryFrames); /* Code Modification - RT Reflection NRD Tuning */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_NrdSpatialPasses, r_RT_Reflections_Denoiser_NRD_SpatialPasses); /* Code Modification - RT Reflection NRD Tuning */ \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_NrdBlurRadius, r_RT_Reflections_Denoiser_NRD_BlurRadius); /* Code Modification - RT Reflection NRD Tuning */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_NrdAntiFirefly, r_RT_Reflections_Denoiser_NRD_AntiFirefly); /* Code Modification - RT Reflection NRD Tuning */ \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_NrdMovingHitHistory, r_RT_Reflections_Denoiser_NRD_CharacterHistory); /* Code Modification - RT Reflection NRD Character Ghosting */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_NrdMovingHitTrail, r_RT_Reflections_Denoiser_NRD_CharacterTrail); /* Code Modification - RT Reflection NRD Character Ghosting */ \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_NrdCharacterStillHistory, r_RT_Reflections_Denoiser_NRD_CharacterStillHistory); /* Code Modification - RT Reflection NRD Character Still History */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_NrdFastHistoryFrames, r_RT_Reflections_Denoiser_NRD_FastHistoryFrames); /* Code Modification - RT Reflection NRD Character Ghosting */ \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_NrdAntilagReset, r_RT_Reflections_Denoiser_NRD_AntilagReset); /* Code Modification - RT Reflection NRD Character Ghosting */ \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_NrdAntilagSigma, r_RT_Reflections_Denoiser_NRD_AntilagThreshold); /* Code Modification - RT Reflection NRD Character Ghosting */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_SkipEmptyBlur, r_RT_Reflections_SkipEmptyBlur); /* Code Modification - BVH Empty Pixel Skips */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_SkipEmptyCompose, r_RT_Reflections_SkipEmptyCompose); /* Code Modification - BVH Empty Pixel Skips */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_SkipEmptyTemporal, r_RT_Reflections_SkipEmptyTemporal); /* Code Modification - BVH Empty Pixel Skips */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_MirrorHistory, r_RT_Reflections_Denoiser_2_MirrorHistory); /* Code Modification - RT Reflections Mirror History */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_MotionDenoise, r_RT_Reflections_Denoiser_2_MotionDenoise); /* Code Modification - RT Reflections Motion Denoise */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_GlossyBlur, r_RT_Reflections_GlossyBlur); /* Code Modification - RT Reflection Glossy Blur */ \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_GlossyBlurSmoothness, r_RT_Reflections_GlossyBlur_Smoothness); /* Code Modification - RT Reflection Glossy Blur */ \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_ProgressiveStillFrames, r_RT_Reflections_Denoiser_2_StillFrames); /* Code Modification - Progressive Denoiser Settings */ \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_ProgressiveMovingFrames, r_RT_Reflections_Denoiser_2_MovingFrames); /* Code Modification - Progressive Denoiser Settings */ \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_ProgressiveMirrorBlend, r_RT_Reflections_Denoiser_2_MirrorBlend); /* Code Modification - Progressive Denoiser Settings */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_ScreenFirst, r_RT_Reflections_ScreenFirst); /* Code Modification - RT Reflections Screen First */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_HitReuseRays, r_RT_Reflections_HitReuseRays); /* Code Modification - RT Reflections Hit Reuse Rays */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_SkyCubeSkipUnchanged, r_RT_Reflections_SkyCubeSkipUnchanged); /* Code Modification - RT Reflections Sky Cube Skip Unchanged */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_SkyCubeSliced, r_RT_Reflections_SkyCubeSliced); /* Code Modification - RT Reflections Sky Cube Sliced */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_FogAdaptiveSteps, r_RT_Reflections_FogAdaptiveSteps); /* Code Modification - RT Reflections Fog Adaptive Steps */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_ComposeInShading, r_RT_Reflections_ComposeInShading); /* Code Modification - RT Reflections Compose In Shading */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_ReceiverKey, r_RT_Reflections_ReceiverKey); /* Code Modification - RT Reflections Receiver Key */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_Lightweight, r_RT_Reflections_Lightweight); /* Code Modification - RT Reflections Lightweight Path */ \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_LightweightMinSmoothness, r_RT_Reflections_LightweightMinSmoothness); /* Code Modification - RT Reflections Lightweight Roughness Cut */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_WideNodes, r_RT_Reflections_BVH_WideNodes); /* Code Modification - BVH Wide Nodes */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_SplitTrace, r_RT_Reflections_SplitTrace); /* Code Modification - BVH Split Trace */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_HitIndirectCache, r_RT_Reflections_HitIndirectCache); /* Code Modification - BVH Hit Indirect Cache */ \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_HitIndirectCacheCellSize, r_RT_Reflections_HitIndirectCacheCellSize); /* Code Modification - BVH Hit Indirect Cache */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_HitIndirectCacheMaxAge, r_RT_Reflections_HitIndirectCacheMaxAge); /* Code Modification - BVH Hit Indirect Cache */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_HitIndirectCacheDebug, r_RT_Reflections_HitIndirectCacheDebug); /* Code Modification - BVH Hit Indirect Cache */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_HitLightingCache, r_RT_Reflections_HitLightingCache); /* Code Modification - BVH Hit Lighting Cache */ \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_MaterialTexRes, r_RT_Reflections_MaterialTexRes);             \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_MaterialSlices, r_RT_Reflections_MaterialSlices);             \
	  INIT_SVO_CVAR_PUBLIC(int,   e_svoTI_BVH_Debug, r_RT_Reflections_Debug);                      \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_VoxelFallback, r_RT_Reflections_VoxelFallback);              \
	  INIT_SVO_CVAR_PUBLIC(float, e_svoTI_BVH_HitSpecular, r_RT_Reflections_HitSpecular);                \
	  INIT_SVO_CVAR(int,   r_RT_Reflections_HitEnvironmentFallback); /* Code Modification - RT Hit Environment */ \
	  INIT_SVO_CVAR(int,   r_RT_Reflections_VoxelReadyIndependent); /* Code Modification - RT Reflections Voxel Readiness */ \
	  INIT_SVO_CVAR(int,   r_RT_Reflections_ScreenDepthOverHits); /* Code Modification - RT Reflections Screen Depth Over Hits */ \
	  INIT_SVO_CVAR(int,   r_RT_Reflections_VegetationTranslucency); /* Code Modification - RT Reflections Vegetation Translucency */ \
	  INIT_SVO_CVAR(int,   r_RT_Reflections_BlendLayer); /* Code Modification - RT Reflections Blend Layer: 0 resolves no blend slices */ \
	  INIT_SVO_CVAR(int,   r_RT_Reflections_VertexColors); /* Code Modification - RT Reflections Vertex Colors: 0 uploads no vertex colour flag */ \
	  INIT_SVO_CVAR(int,   r_RT_Reflections_HitTextureFullRes); /* Code Modification - RT Reflections Hit Texture Full Res */ \
	  INIT_SVO_CVAR(int,   r_RT_Reflections_ProbeFallback); /* Code Modification - RT Reflection Probe Permutation Fallback */ 	  INIT_SVO_CVAR(int,   r_RT_Reflections_HitProbeFallback); /* Code Modification - RT Reflections Hit Probe Fallback */ \
	  INIT_SVO_CVAR(float, r_RT_Reflections_BounceEnergy); /* Code Modification - BVH Mirror Path Falloff */ \
	  INIT_SVO_CVAR(int,   r_RT_Reflections_BounceTermination); /* Code Modification - BVH Mirror Path Falloff */ \
	  INIT_SVO_CVAR(float, r_RT_Reflections_BounceBlur); /* Code Modification - BVH Mirror Path Falloff */ \
	  INIT_SVO_CVAR(float, r_RT_Reflections_BounceBlurMax); /* Code Modification - BVH Mirror Path Falloff */ \
	  INIT_SVO_CVAR(float, r_RT_Reflections_BounceDistanceFalloff); /* Code Modification - BVH Mirror Path Falloff */ \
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
	#define INIT_SVO_CVAR_PUBLIC(_type, _var, _public) _type _var = 0; // Code Modification - Ray Tracing CVar Single Name
	INIT_ALL_SVO_CVARS;
	#undef INIT_SVO_CVAR
	#undef INIT_SVO_CVAR_PUBLIC // Code Modification - Ray Tracing CVar Single Name
};

#endif // FEATURE_SVO_GI
