// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include <algorithm>
#include "Renderer.h"
#include <CrySystem/ConsoleRegistration.h>

#if CRY_PLATFORM_DURANGO || CRY_PLATFORM_ORBIS
	#define SUPPORTS_INPLACE_TEXTURE_STREAMING
#endif

struct ICVar;
struct IConsole;
struct IConsoleCmdArgs;

class CRendererCVars
{
public:
	void InitCVars();

	static int GetMaxCustomResSize(int maxTextureSize = 0)
	{
		return std::min(CV_r_CustomResMaxSize, maxTextureSize ? maxTextureSize : INT_MAX);
	}

	// Code Modification - Internal Render Scale: Keep the legacy range unless extended scaling is explicitly selected.
	static int ClampCustomResAxis(int requested, int displaySize, int maxTextureSize)
	{
		const int limit = GetMaxCustomResSize(maxTextureSize);
		if (displaySize <= 0)
			return std::min(requested, limit);

		const int minSize = CV_r_CustomResExtendedRange ? (displaySize + 4) / 5 : (displaySize + 1) / 2;
		const int maxSize = CV_r_CustomResExtendedRange ? displaySize * 2 : displaySize;
		return std::min(std::max(requested, minSize), std::min(maxSize, limit));
	}
	// End of Code Modification - Internal Render Scale

	static int GetCustomResWidth(bool custom = false, int maxTextureSize = 0, int textureWidth = 0)
	{
		// Code Modification - DLSS Streamline: While DLSS owns scaling, the main scalable output renders at the size
		// returned by the runtime. Matching the display width keeps auxiliary contexts on their own sizing.
		if (custom && s_DLSSRenderWidth > 0 && textureWidth == s_DLSSDisplayWidth) return s_DLSSRenderWidth;
		// End of Code Modification - DLSS Streamline

		if (!CV_r_CustomResWidth || !custom) return textureWidth;

		// Code Modification - Internal Render Scale: Use the same limits for both axes.
		return ClampCustomResAxis(CV_r_CustomResWidth, textureWidth, maxTextureSize);
		// End of Code Modification - Internal Render Scale
	}

	static int GetCustomResHeight(bool custom = false, int maxTextureSize = 0, int textureHeight = 0)
	{
		// Code Modification - DLSS Streamline: See GetCustomResWidth.
		if (custom && s_DLSSRenderHeight > 0 && textureHeight == s_DLSSDisplayHeight) return s_DLSSRenderHeight;
		// End of Code Modification - DLSS Streamline

		if (!CV_r_CustomResHeight || !custom) return textureHeight;

		// Code Modification - Internal Render Scale: Use the same limits for both axes.
		return ClampCustomResAxis(CV_r_CustomResHeight, textureHeight, maxTextureSize);
		// End of Code Modification - Internal Render Scale
	}

	static bool IsRainEnabled() { return CV_r_rain > 0; }
	static bool IsSnowEnabled() { return CV_r_snow > 0; }

protected:

	// Helper methods.
	static size_t GetTexturesStreamPoolSize();
	static void Cmd_ShowRenderTarget(IConsoleCmdArgs* pArgs);
	static void OnChange_CachedShadows(ICVar* pCVar);
	static void OnChange_GeomInstancingThreshold(ICVar* pVar);
	void        InitExternalCVars();
	void        CacheCaptureCVars();

public:
	//////////////////////////////////////////////////////////////////////
	// console variables
	//////////////////////////////////////////////////////////////////////

	//------------------int cvars-------------------------------
	static ICVar* CV_r_ShowDynTexturesFilter;
	static ICVar* CV_r_ShaderCompilerServer;
	static ICVar* CV_r_ShaderCompilerFolderName;
	static ICVar* CV_r_ShaderCompilerFolderSuffix;
	static ICVar* CV_r_ShaderEmailTags;
	static ICVar* CV_r_ShaderEmailCCs;
	static ICVar* CV_r_excludeshader;
	static ICVar* CV_r_excludemesh;
	static ICVar* CV_r_ShowTexture;
	static ICVar* CV_r_TexturesStreamingDebugfilter;

	//declare cvars differing on platforms
	static int   CV_r_vsync;
	static int   CV_r_SkipPresent; // Code Modification - Unpresented Frames: used by background measurements
#if defined(SUPPORT_DEVICE_INFO_USER_DISPLAY_OVERRIDES)
	static float CV_r_overrideRefreshRate;
	static int   CV_r_overrideScanlineOrder;
#endif

#if CRY_PLATFORM_ANDROID
	#define GRAPHICS_PIPELINE_MOBILE_DEFAULT_VAL 1
#else
	#define GRAPHICS_PIPELINE_MOBILE_DEFAULT_VAL 0
#endif

	DeclareStaticConstIntCVar(CV_r_SyncToFrameFence, 1);
	DeclareStaticConstIntCVar(CV_r_GraphicsPipelineMobile, GRAPHICS_PIPELINE_MOBILE_DEFAULT_VAL);

	static int   CV_r_GraphicsPipeline;
	static int   CV_r_GraphicsPipelinePassScheduler;

	static int   CV_r_DeferredShadingTiled;
	static int   CV_r_DeferredShadingTiledDebug;
	static int   CV_r_DeferredShadingTiledHairQuality;
	static int   CV_r_DeferredShadingSSS;
	static int   CV_r_DeferredShadingFilterGBuffer;
	// Code Modification - Frame Cost Reduction: On/off switches for identical-image GPU savings; 0 keeps the original path.
	static int   CV_r_HDRHistoryFromToneMap;
	static int   CV_r_D3D12SmallCopiesOnGraphicsQueue;
	static int   CV_r_ProfilerShowCopyPasses;
	static int   CV_r_HeightMapAOSkipWithoutSSDO;
	static int   CV_r_GIGatherSkipCoveredField;
	static int   CV_r_GIGatherProfileBound;
	static int   CV_r_GIScreenProbeTileScale;
	static int   CV_r_RTReflectionsGlossySkipRoughBlur;
	static int   CV_r_GISunVisibilityFromShadowMap;
	static int   CV_r_GIGatherSkipFullResCopy;
	static int   CV_r_GIGatherHalfOutput; // Code Modification - Probe GI Half Gather Output: RGBA16F gather target
	static int   CV_r_GIProbeWideBvh; // Code Modification - Probe GI Wide BVH: four-wide node walk for every Probe GI ray
	static int   CV_r_GIFieldTraceRayGroups; // Code Modification - Field Trace Ray Groups: one field ray per thread
	static int   CV_r_GIComposeInTemporal; // Code Modification - Probe GI Compose In Temporal: one host pass instead of two
	static int   CV_r_ssdoGTHalfRes;
	static int   CV_r_MotionBlurStaticTileSkip;
	static int   CV_r_DofCompositeBlend;
	static int   CV_r_WaterReflectionSkipSceneCopy;
	// End of Code Modification - Frame Cost Reduction

	static int CV_r_MotionVectors;
	static int   CV_r_MotionBlur;
	static int   CV_r_MotionBlurQuality;
	static int   CV_r_MotionBlurGBufferVelocity;
	static float CV_r_MotionBlurThreshold;
	static int   CV_r_MaxFrameLatency;
	static int   CV_r_DeferredShadingSortLights;
#if CRY_PLATFORM_WINDOWS || CRY_PLATFORM_LINUX || CRY_PLATFORM_ANDROID || CRY_PLATFORM_APPLE || CRY_RENDERER_GNM
	//HACK: make sure we can only use it for dx11
	static int CV_r_SilhouettePOM;
#else
	enum { CV_r_SilhouettePOM = 0 };
#endif
#ifdef WATER_TESSELLATION_RENDERER
	static int CV_r_WaterTessellationHW;
#else
	enum { CV_r_WaterTessellationHW = 0 };
#endif

	static int   CV_r_tessellationdebug;
	static float CV_r_tessellationtrianglesize;
	static float CV_r_displacementfactor;
	static int   CV_r_geominstancingthreshold;
	static int   CV_r_ShadowsPCFiltering;
	static int   CV_r_rc_autoinvoke;
	static int   CV_r_Refraction;
	static int   CV_r_PostProcessReset;
	static int   CV_r_colorRangeCompression;
	static int   CV_r_colorgrading_selectivecolor;
	static int   CV_r_colorgrading_charts;
	static int   CV_r_ColorgradingChartsCache;
	static int   CV_r_ShaderCompilerPort;
	static int   CV_r_ShowDynTexturesMaxCount;
	static int   CV_r_ShaderCompilerDontCache;
	static int   CV_r_dyntexmaxsize;
	static int   CV_r_texminanisotropy;
	static int   CV_r_texmaxanisotropy;
	static int   CV_r_rendertargetpoolsize;
	static int   CV_r_watercausticsdeferred;
	static int   CV_r_WaterUpdateThread;
	static int   CV_r_watercaustics;
	static int   CV_r_watervolumecaustics;
	// Code Modification - Water Wireframe Debug: Per-type toggles for the water wireframe overlay.
	static int   CV_r_OceanWireframe;
	static int   CV_r_WaterVolumeWireframe;
	// End of Code Modification - Water Wireframe Debug
	static int   CV_r_watervolumecausticsdensity;
	static ICVar*       CV_r_ShaderTarget;
	static uint         ShaderTargetFlag;
	static ICVar*       CV_r_VkShaderCompiler;

	//  static int CV_r_envcmwrite;
	static int CV_r_shadersremotecompiler;
	static int CV_r_shadersasynccompiling;
	static int CV_r_shadersasyncactivation;
	static int CV_r_shadersasyncmaxthreads;
	static int CV_r_shaderscachedeterministic;
	static int CV_r_ShadersCachePrecacheAll;
	static int CV_r_shaderssubmitrequestline;
	static int CV_r_shaderslogcachemisses;
	static int CV_r_shadersImport;
	static int CV_r_shadersExport;
	static int CV_r_shadersCacheClearOnVersionChange;
	static int CV_r_meshpoolsize;
	static int CV_r_meshinstancepoolsize;
	static int CV_r_MeshPoolForceFreeAfterUpdate;
	static int CV_r_multigpu;

// Code Modification - Overlay POM: Preserve directional height occlusion independently of material reflectance.
	static int CV_r_POMSelfShadows;
// End of Code Modification - Overlay POM
	static int CV_r_nodrawnear;
	// Code Modification - Local Light Material Self Shadows: Controls direction-correct POM/OBM self-shadowing from local Light Entities.
	static int CV_r_SelfShadowsLocalLights;
	// End of Code Modification - Local Light Material Self Shadows
	static int CV_r_DrawNearShadows;
	// Code Modification - DrawNear Local Light Shadows: Opt-in controls keep the original sun-only path unchanged at zero.
	static int CV_r_DrawNearShadowsLocalLights;
	static int CV_r_DrawNearShadowsLocalLightsMax;
	static float CV_r_DrawNearShadowsLocalLightsResolutionScale;
	// End of Code Modification - DrawNear Local Light Shadows
	static int CV_r_UseZPass;
	static int CV_r_VegetationSpritesTexRes;
	static int CV_r_ShowVideoMemoryStats;
	static int CV_r_TexturesStreamingDebugMinSize;
	static int CV_r_TexturesStreamingDebugMinMip;
	static int CV_r_enableAltTab;
	static int CV_r_StereoFlipEyes;
	static int CV_r_StereoEnableMgpu;
	static int CV_r_DynTexSourceSharedRTWidth;
	static int CV_r_DynTexSourceSharedRTHeight;
	static int CV_r_DynTexSourceUseSharedRT;
	static int CV_r_GetScreenShot;

	static int CV_r_cloakFadeByDist;
	static int CV_r_cloakRefractionFadeByDist;

	static int CV_r_BreakOnError;

	static int CV_r_PipelineResourceDiscardAfterFrame;

#if CRY_PLATFORM_DURANGO
	static int CV_r_TexturesStagingRingEnabled;
	static int CV_r_TexturesStagingRingSize;
#endif
	static int CV_r_TexturesStreamPoolSize; //plz do not access directly, always by GetTexturesStreamPoolSize()
	static int CV_r_texturesstreampooldefragmentation;
	static int CV_r_texturesstreampooldefragmentationmaxmoves;
	static int CV_r_texturesstreampooldefragmentationmaxamount;

	static int CV_r_ReprojectOnlyStaticObjects;
	static int CV_r_durango_async_dips;
	static int CV_r_durango_async_dips_sync;
	static int CV_r_D3D12SubmissionThread;
#if (CRY_RENDERER_DIRECT3D >= 120)
	// Code Modification - DX12 Shadow Draw Recording: Allow shadow draws to use the core command list.
	static int CV_r_D3D12ShadowDrawJobs;
#endif
	static int CV_r_D3D12WaitableSwapChain;
	static int CV_r_D3D12BatchResourceBarriers;
	static int CV_r_D3D12EarlyResourceBarriers;
	static int CV_r_D3D12AsynchronousCompute;
	static int CV_r_D3D12HardwareComputeQueue;
	static int CV_r_D3D12HardwareCopyQueue;
	static int CV_r_VkSubmissionThread;
	static int CV_r_VkBatchResourceBarriers;
	static int CV_r_VkHardwareComputeQueue;
	static int CV_r_VkHardwareCopyQueue;
	static int CV_r_FlushToGPU;
	static int CV_r_EnableDebugLayer;
	static int CV_r_NoDraw;
	static int CV_r_UpdateInstances;

	// compute skinning related cvars
	DeclareConstIntCVar(r_ComputeSkinning, 1);
	DeclareConstIntCVar(r_ComputeSkinningMorphs, 1);
	DeclareConstIntCVar(r_ComputeSkinningTangents, 1);
	DeclareConstIntCVar(r_ComputeSkinningDebugDraw, 0);

	//declare in release mode constant cvars
	DeclareStaticConstIntCVar(CV_r_stats, 0);
	DeclareStaticConstIntCVar(CV_r_statsMinDrawcalls, 0);
	DeclareStaticConstIntCVar(CV_r_profiler, 0);

	static int CV_r_HDRDithering;

	static float CV_r_profilerTargetFPS;
	static float CV_r_profilerSmoothingWeight;
	DeclareStaticConstIntCVar(CV_r_ShadowPoolMaxFrames, 30);
	DeclareStaticConstIntCVar(CV_r_log, 0);
	DeclareStaticConstIntCVar(CV_r_logTexStreaming, 0);
	DeclareStaticConstIntCVar(CV_r_logShaders, 0);
	static int CV_r_logVBuffers;
	DeclareStaticConstIntCVar(CV_r_logVidMem, 0);
	DeclareStaticConstIntCVar(CV_r_useESRAM, 1);
	DeclareStaticConstIntCVar(CV_r_multithreaded, MULTITHREADED_DEFAULT_VAL);
	DeclareStaticConstIntCVar(CV_r_multithreadedDrawing, -1);
	DeclareStaticConstIntCVar(CV_r_multithreadedDrawingMinJobSize, 100);
	DeclareStaticConstIntCVar(CV_r_deferredshadingLightVolumes, 1);
	DeclareStaticConstIntCVar(CV_r_deferredDecals, 1);
	DeclareStaticConstIntCVar(CV_r_deferredDecalsDebug, 0);
	DeclareStaticConstIntCVar(CV_r_DeferredShadingDebugGBuffer, 0);
	DeclareStaticConstIntCVar(CV_r_DeferredShadingEnvProbes, 1);
	DeclareStaticConstIntCVar(CV_r_DeferredShadingAmbientLights, 1);
	DeclareStaticConstIntCVar(CV_r_DeferredShadingLights, 1);
	static int CV_r_HDRSwapChain;
	DeclareStaticConstIntCVar(CV_r_HDRDebug, 0);
	static int CV_r_HDRBloom;
	static int CV_r_HDRBloomQuality;
	static int CV_r_HDRVignetting;
	static int CV_r_HDRTexFormat;
	DeclareStaticConstIntCVar(CV_r_HDRRangeAdapt, HDR_RANGE_ADAPT_DEFAULT_VAL);
	DeclareStaticConstIntCVar(CV_r_GrainEnableExposureThreshold, 0);
	static int CV_r_HDREyeAdaptationMode;
	DeclareStaticConstIntCVar(CV_r_geominstancing, GEOM_INSTANCING_DEFAULT_VAL);
	DeclareStaticConstIntCVar(CV_r_geominstancingdebug, 0);
	DeclareStaticConstIntCVar(CV_r_materialsbatching, 1);
	DeclareStaticConstIntCVar(CV_r_DebugLightVolumes, 0);
	DeclareStaticConstIntCVar(CV_r_shadowtexformat, 0);
	DeclareStaticConstIntCVar(CV_r_ShadowsMask, 1);
	DeclareStaticConstIntCVar(CV_r_ShadowsMaskResolution, 0);
	DeclareStaticConstIntCVar(CV_r_CBufferUseNativeDepth, CBUFFER_NATIVE_DEPTH_DEAFULT_VAL);
	DeclareStaticConstIntCVar(CV_r_ShadowMaskStencilPrepass, 0);
	DeclareStaticConstIntCVar(CV_r_ShadowsGridAligned, 1);
	DeclareStaticConstIntCVar(CV_r_ShadowMapsUpdate, 1);
	DeclareStaticConstIntCVar(CV_r_ShadowGenDepthClip, 1);
	static int   CV_r_ShadowsCache;
	static int   CV_r_ShadowsCacheFormat;
	static int   CV_r_ShadowsNearestMapResolution;
	// Code Modification - DrawNear Shadow Bias: Expose nearest-shadow bias and filtering values for runtime visual tuning.
	static float CV_r_DrawNearShadowsConstBias;
	static float CV_r_DrawNearShadowsDepthTestBiasScale;
	static float CV_r_DrawNearShadowsSlopeBiasScale;
	static float CV_r_DrawNearShadowsKernelScale;
	static float CV_r_DrawNearShadowsBoundsScale;
	// End of Code Modification - DrawNear Shadow Bias
	static int   CV_r_ShadowsScreenSpace;
	static float CV_r_ShadowsScreenSpaceLength;
	// Code Modification - Sun Shadow Mode: One switch selects the sun shadow mask technique; 0 keeps the original permutations.
	static int CV_r_ShadowsSunMode;
	static int CV_r_ShadowsSunModeActiveState; // read-only: what really ran last frame
	// End of Code Modification - Sun Shadow Mode
	// Code Modification - RT Sun Shadows: Settings of r_ShadowsSunMode 2.
	static int   CV_r_RTShadows_Quality;
	static int   CV_r_RTShadows_FarFilter;
	static float CV_r_RTShadows_MaxDistance;
	// End of Code Modification - RT Sun Shadows
	DeclareStaticConstIntCVar(CV_r_debuglights, 0);
	static int CV_r_sunshafts;
	DeclareStaticConstIntCVar(CV_r_SonarVision, 1);
	DeclareStaticConstIntCVar(CV_r_ThermalVision, 1);
	DeclareStaticConstIntCVar(CV_r_ThermalVisionViewCloakFrequencyPrimary, 1);
	DeclareStaticConstIntCVar(CV_r_ThermalVisionViewCloakFrequencySecondary, 1);
	DeclareStaticConstIntCVar(CV_r_NightVision, 2);
	DeclareStaticConstIntCVar(CV_r_MergeShadowDrawcalls, 1);
	static int CV_r_PostProcess_CB;
	static int CV_r_PostProcess;
	static int CV_r_PostProcessFilters;
	DeclareStaticConstIntCVar(CV_r_PostProcessGameFx, 1);
	DeclareStaticConstIntCVar(CV_r_PostProcessParamsBlending, 1);
	DeclareStaticConstIntCVar(CV_r_PostProcessHUD3D, 1);
	DeclareStaticConstIntCVar(CV_r_PostProcessHUD3DDebugView, 0);
	DeclareStaticConstIntCVar(CV_r_PostProcessHUD3DStencilClear, 1);
	static int CV_r_PostProcessHUD3DCache;
	// Code Modification - Render Thread Query Cache: Optional removal of per-frame queries whose answers do not change.
	static int CV_r_DisplayChangeCachedBufferCount;
	static int CV_r_SvoCachedCVarLookup;
	// End of Code Modification - Render Thread Query Cache
	DeclareStaticConstIntCVar(CV_r_PostProcessNanoGlassDebugView, 0);
	static int CV_r_colorgrading;
	DeclareStaticConstIntCVar(CV_r_colorgrading_levels, 1);
	DeclareStaticConstIntCVar(CV_r_colorgrading_filters, 1);
	DeclareStaticConstIntCVar(CV_r_showdyntextures, 0);
	DeclareStaticConstIntCVar(CV_r_shownormals, 0);
	DeclareStaticConstIntCVar(CV_r_showlines, 0);
	DeclareStaticConstIntCVar(CV_r_showtangents, 0);
	DeclareStaticConstIntCVar(CV_r_showtimegraph, 0);
	DeclareStaticConstIntCVar(CV_r_DebugFontRendering, 0);
	DeclareStaticConstIntCVar(CV_profileStreaming, 0);
	DeclareStaticConstIntCVar(CV_r_profileshaders, 0);
	DeclareStaticConstIntCVar(CV_r_ProfileShadersSmooth, 4);
	DeclareStaticConstIntCVar(CV_r_ProfileShadersGroupByName, 1);
	DeclareStaticConstIntCVar(CV_r_texpostponeloading, 1);
	DeclareStaticConstIntCVar(CV_r_texpreallocateatlases, TEXPREALLOCATLAS_DEFAULT_VAL);
	DeclareStaticConstIntCVar(CV_r_texlog, 0);
	DeclareStaticConstIntCVar(CV_r_texnoload, 0);
	DeclareStaticConstIntCVar(CV_r_texturecompiling, 1);
	DeclareStaticConstIntCVar(CV_r_texturecompilingIndicator, 0);
	DeclareStaticConstIntCVar(CV_r_texturesstreaming, TEXSTREAMING_DEFAULT_VAL);
	DeclareStaticConstIntCVar(CV_r_TexturesStreamingDebug, 0);
	DeclareStaticConstIntCVar(CV_r_texturesstreamingnoupload, 0);
	DeclareStaticConstIntCVar(CV_r_texturesstreamingonlyvideo, 0);
	DeclareStaticConstIntCVar(CV_r_texturesstreamingmipfading, 8);
	DeclareStaticConstIntCVar(CV_r_texturesstreamingUpdateType, TEXSTREAMING_UPDATETYPE_DEFAULT_VAL);
	DeclareStaticConstIntCVar(CV_r_texturesstreamingPrecacheRounds, 1);
	DeclareStaticConstIntCVar(CV_r_texturesstreamingSuppress, 0);
	DeclareStaticConstIntCVar(CV_r_TexturesStreamingLowestPrefetchBias, 0);
	DeclareStaticConstIntCVar(CV_r_TexturesStreamingMaxUpdateRate, 1);
	static int CV_r_texturesstreamingSkipMips;
	static int CV_r_texturesstreamingMinUsableMips;
	static int CV_r_texturesstreamingJobUpdate;
#if defined(TEXSTRM_DEFERRED_UPLOAD)
	static int CV_r_texturesstreamingDeferred;
#endif
	DeclareStaticConstIntCVar(CV_r_texturesstreamingPostponeMips, 0);
	DeclareStaticConstIntCVar(CV_r_texturesstreamingPostponeThresholdKB, 1024);
	DeclareStaticConstIntCVar(CV_r_texturesstreamingPostponeThresholdMip, 1);
	DeclareStaticConstIntCVar(CV_r_texturesstreamingMinReadSizeKB, 64);
#if defined(SUPPORTS_INPLACE_TEXTURE_STREAMING)
	static int CV_r_texturesstreamingInPlace;
#endif
	static int CV_r_envcmresolution;
	static int CV_r_envtexresolution;
	DeclareStaticConstIntCVar(CV_r_waterreflections_mgpu, 0);
	DeclareStaticConstIntCVar(CV_r_waterreflections_use_min_offset, 1);
	static int CV_r_waterreflections;
	DeclareStaticConstIntCVar(CV_r_waterreflections_quality, WATERREFLQUAL_DEFAULT_VAL);
	// Code Modification - Complete Planar Reflection CVars: Dedicated ocean and water-volume controls preserve the complete 5.5 feature policy in the 5.7 renderer.
	// Code Modification - Water Reflections: One mode selector per water family replaces the planar
	// on/off switch, so Planar and Ray Trace are chosen explicitly and graphics levels never select them.
	// 0 = cubemap + SSR, 1 = planar, 2 = ray trace.
	static int CV_r_oceanreflections;
	static int CV_r_watervolumereflections;
	// Water-volume planar capture keeps its former "extended" policy as a separate switch.
	static int CV_r_watervolumereflections_planar_extended;
	// Screen-space reflection drawn over the base reflection of the mode.
	// -1 = automatic, 0 = off, 1 = simple SSR, 2 = depth trace SSR.
	static int CV_r_oceanreflections_ssr;
	static int CV_r_watervolumereflections_ssr;
	// Code Modification - Water SSR Over Planar: 1 = the SSR also runs over the Planar mode.
	static int CV_r_oceanreflections_ssr_over_planar;
	static int CV_r_watervolumereflections_ssr_over_planar;
	// End of Code Modification - Water SSR Over Planar
	static float CV_r_oceanreflections_ssr_distance;
	static int CV_r_oceanreflections_ssr_samples;
	static int CV_r_oceanreflections_ssr_sky; // Code Modification - Ocean SSR Sky
	static int CV_r_watervolumereflections_ssr_sky; // Code Modification - Water Volume SSR Sky
	static int CV_r_watervolumereflections_smoothness_blur; // Code Modification - Water Reflection Smoothness Blur
	static float CV_r_watervolumereflections_ssr_distance;
	static int CV_r_watervolumereflections_ssr_samples;
	static int CV_r_oceanreflections_ssr_depthtrace_steps;
	static int CV_r_oceanreflections_ssr_depthtrace_resolution;
	static float CV_r_oceanreflections_ssr_depthtrace_thickness;
	static float CV_r_oceanreflections_ssr_depthtrace_max_distance;
	static int CV_r_watervolumereflections_ssr_depthtrace_steps;
	static int CV_r_watervolumereflections_ssr_depthtrace_resolution;
	static float CV_r_watervolumereflections_ssr_depthtrace_thickness;
	static float CV_r_watervolumereflections_ssr_depthtrace_max_distance;
	// Ray trace mode quality.
	static float CV_r_oceanreflections_rt_resolution_scale;
	static int CV_r_oceanreflections_rt_geometry;
	static int CV_r_oceanreflections_rt_shadows;
	static int CV_r_oceanreflections_rt_gi;
	static int CV_r_oceanreflections_rt_denoiser;
	static float CV_r_watervolumereflections_rt_resolution_scale;
	static int CV_r_watervolumereflections_rt_geometry;
	static int CV_r_watervolumereflections_rt_shadows;
	static int CV_r_watervolumereflections_rt_gi;
	static int CV_r_watervolumereflections_rt_denoiser;
	// Code Modification - Water Reflections RT Shared: 1 = the water rays ride in the ray dispatch of the object RT reflections.
	static int CV_r_oceanreflections_rt_shared;
	static int CV_r_watervolumereflections_rt_shared;
	// Code Modification - Water Reflections RT Hit Material: 1 = sharp maps, mirror bounce and environment specular at the water hits.
	static int CV_r_oceanreflections_rt_hit_material;
	static int CV_r_watervolumereflections_rt_hit_material;
	// End of Code Modification - Water Reflections RT Hit Material
	// End of Code Modification - Water Reflections RT Shared

	enum EWaterReflectionMode
	{
		eWaterReflectionMode_CubemapSSR = 0,
		eWaterReflectionMode_Planar     = 1,
		eWaterReflectionMode_RayTrace   = 2,
	};

	static int GetOceanReflectionMode()       { return clamp_tpl(CV_r_oceanreflections, 0, 2); }
	static int GetWaterVolumeReflectionMode() { return clamp_tpl(CV_r_watervolumereflections, 0, 2); }

	// Former r_OceanReflections value: 1 only while the Planar mode is selected.
	static int GetOceanPlanarReflectionLevel()
	{
		return GetOceanReflectionMode() == eWaterReflectionMode_Planar ? 1 : 0;
	}

	// Former r_WaterVolumeReflections value: 0 off, 1 conservative, 2 extended.
	static int GetWaterVolumePlanarReflectionLevel()
	{
		if (GetWaterVolumeReflectionMode() != eWaterReflectionMode_Planar)
			return 0;
		return CV_r_watervolumereflections_planar_extended > 0 ? 2 : 1;
	}

	// Effective SSR overlay after resolving the automatic value: simple SSR in the cubemap mode,
	// nothing over Planar or Ray Trace unless requested explicitly.
	// Code Modification - Water SSR Over Planar: The SSR type is set on its own. Over the Planar mode it runs only when
	// *_SSR_OnTopOfPlanar is 1 (sky-only planar plus SSR objects); the Ray Trace mode keeps its own reflection.
	static int ResolveWaterReflectionSSR(const int requested, const int mode, const int overPlanar)
	{
		if (requested < 0 || mode == eWaterReflectionMode_RayTrace)
			return mode == eWaterReflectionMode_CubemapSSR ? 1 : 0;
		if (mode == eWaterReflectionMode_Planar && overPlanar <= 0)
			return 0;
		return min(requested, 2);
	}
	static int GetOceanReflectionSSR()       { return ResolveWaterReflectionSSR(CV_r_oceanreflections_ssr, GetOceanReflectionMode(), CV_r_oceanreflections_ssr_over_planar); }
	static int GetWaterVolumeReflectionSSR() { return ResolveWaterReflectionSSR(CV_r_watervolumereflections_ssr, GetWaterVolumeReflectionMode(), CV_r_watervolumereflections_ssr_over_planar); }
	// End of Code Modification - Water SSR Over Planar

	// Planar geometry 0 is sky, fog and clouds only: with no scene geometry there is nothing for scene
	// lighting, shadows, GI, AO, caustics or particles to work on, so the capture skips them.
	static bool IsOceanPlanarSkyOnly();
	static bool IsWaterVolumePlanarSkyOnly();

	// The Ray Trace mode of either family is a consumer of the triangle scene of the indirect lighting renderer.
	static bool IsWaterReflectionRayTraceRequested()
	{
		return GetOceanReflectionMode() == eWaterReflectionMode_RayTrace || GetWaterVolumeReflectionMode() == eWaterReflectionMode_RayTrace;
	}
	// End of Code Modification - Water Reflections
	static float CV_r_watervolumeplanarreflection_resolution_scale;
	static int CV_r_watervolumeplanarreflection_quality;
	static int CV_r_watervolumeplanarreflection_update_rate;
	static int CV_r_watervolumeplanarreflection_update_rate_mode; // Code Modification - Planar Reflection Scheduling: Choose cadence-only reuse.
	static float CV_r_watervolumeplanarreflection_update_max_camera_distance;
	static float CV_r_watervolumeplanarreflection_update_max_camera_angle;
	static float CV_r_watervolumeplanarreflection_objects_max_distance;
	static float CV_r_watervolumeplanarreflection_ripple_distortion;
	static int CV_r_watervolumeplanarreflection_clip_plane;
	static float CV_r_watervolumeplanarreflection_clip_plane_depth;
	static float CV_r_watervolumeplanarreflection_camera_offset;
	static int CV_r_watervolumeplanarreflection_svogi;
	static int CV_r_watervolumeplanarreflection_svogi_update_rate;
	static int CV_r_watervolumeplanarreflection_scene_probes;
	static int CV_r_watervolumeplanarreflection_light_entities;
	static int CV_r_watervolumeplanarreflection_ssdo;
	static int CV_r_watervolumeplanarreflection_heightmapao;
	static int CV_r_watervolumeplanarreflection_caustics;
	static int CV_r_watervolumeplanarreflection_particles;
	static int CV_r_watervolumeplanarreflection_volumetric_clouds;
	static int CV_r_watervolumeplanarreflection_volumetric_fog;
	static int CV_r_watervolumeplanarreflection_selection_mode;
	static int CV_r_watervolumeplanarreflection_debug;
	static float CV_r_watervolumeplanarreflection_fade_out_time;
	static float CV_r_watervolumeplanarreflection_fade_in_time;
	static float CV_r_watervolumeplanarreflection_pending_confirm_time;
	static float CV_r_watervolumeplanarreflection_minimum_hold_time;
	static float CV_r_watervolumeplanarreflection_winner_margin;
	static float CV_r_oceanplanarreflection_resolution_scale;
	static float CV_r_oceanplanarreflection_camera_offset;
	static int CV_r_oceanplanarreflection_quality;
	static int CV_r_oceanplanarreflection_update_rate;
	static int CV_r_oceanplanarreflection_update_rate_mode; // Code Modification - Planar Reflection Scheduling: Choose cadence-only reuse.
	static float CV_r_oceanplanarreflection_update_max_camera_distance;
	static float CV_r_oceanplanarreflection_update_max_camera_angle;
	static float CV_r_oceanplanarreflection_objects_max_distance;
	static float CV_r_oceanplanarreflection_ripple_distortion;
	static int CV_r_oceanplanarreflection_debug;
	static int CV_r_oceanplanarreflection_svogi;
	static int CV_r_oceanplanarreflection_svogi_update_rate;
	static int CV_r_oceanplanarreflection_scene_probes;
	static int CV_r_oceanplanarreflection_light_entities;
	static int CV_r_oceanplanarreflection_ssdo;
	static int CV_r_oceanplanarreflection_heightmapao;
	static int CV_r_oceanplanarreflection_caustics;
	static int CV_r_oceanplanarreflection_particles;
	static int CV_r_oceanplanarreflection_volumetric_clouds;
	static int CV_r_oceanplanarreflection_volumetric_fog;
	static int CV_r_oceanplanarreflection_shadows;
	static int CV_r_oceanplanarreflection_clip_plane;
	static float CV_r_oceanplanarreflection_clip_plane_depth;
	static float CV_r_oceanplanarreflection_vegetation_view_dist_ratio;
	static int CV_r_planarreflection_svogi_temporal_filtering;
	static int CV_r_planarreflection_terrain_soft_depth;
	static int CV_r_planarreflection_terrain_self_shadows;
	static int CV_r_planarreflection_particles_multiview;
	// End of Code Modification - Complete Planar Reflection CVars
	// Code Modification - Water Reflections: The water-volume shadow switch is bound to the console
	// directly; the quality presets that used to write it were removed.
	static int CV_r_watervolumeplanarreflection_shadows;
	// End of Code Modification - Water Reflections
	// Code Modification - Planar Reflection Independent Distance: Per-family distance controls.
	// They are read only by distance code and are never written by the graphics levels.
	static float CV_r_oceanplanarreflection_view_dist_ratio;
	static float CV_r_oceanplanarreflection_max_view_distance;
	static int CV_r_oceanplanarreflection_objects_respect_view_dist;
	static float CV_r_watervolumeplanarreflection_view_dist_ratio;
	static float CV_r_watervolumeplanarreflection_max_view_distance;
	static int CV_r_watervolumeplanarreflection_objects_respect_view_dist;
	static float CV_r_watervolumeplanarreflection_vegetation_view_dist_ratio;
	// End of Code Modification - Planar Reflection Independent Distance
	static int CV_r_water_godrays;
	static int CV_r_reflections;
	static int CV_r_reflections_quality;
	static int CV_r_dof;
	static int CV_r_texNoAnisoAlphaTest;
	DeclareStaticConstIntCVar(CV_r_reloadshaders, 0);
	DeclareStaticConstIntCVar(CV_r_detailtextures, 1);
	DeclareStaticConstIntCVar(CV_r_texbindmode, 0);
	DeclareStaticConstIntCVar(CV_r_shadersdebug, 0);
	DeclareStaticConstIntCVar(CV_r_shadersignoreincludeschanging, 0);
	DeclareStaticConstIntCVar(CV_r_shaderslazyunload, 0);
	DeclareStaticConstIntCVar(CV_r_shadersCompileStrict, 0);
	DeclareStaticConstIntCVar(CV_r_shadersCompileCompatible, 1);
	static int CV_r_shadersAllowCompilation;
	DeclareStaticConstIntCVar(CV_r_shaderscompileautoactivate, 0);
	DeclareStaticConstIntCVar(CV_r_shadersediting, 0);
	// Code Modification - Global Shader Cache Builder: These opt-in policies capture cache hits and allow validated engine caches without disabling source editing globally.
	static int CV_r_ShaderCacheBuilderCapture;
	static int CV_r_ShaderCacheBuilderRenderPass;
	static int CV_r_ShadersUseEngineCacheWhenEditing;
	static int CV_r_ShaderCacheGenUseReadOnly;
	// End of Code Modification - Global Shader Cache Builder
	// Code Modification - Shader Async Compile Guard: Older passes lower r_ShadersAsyncCompiling to 0 and restore it without
	// synchronization between the main and render threads, so a restore can write back a 0 read mid-scope and leave every later
	// character/material compile synchronous (first-view stalls in Sandbox and Ctrl+G). The guard keeps the value set by the
	// console or a config file; 0 restores the original behavior.
	static int CV_r_ShadersAsyncCompilingGuard;
	static int CV_r_SandboxKeepShaderAsyncCompiling;
	static int s_nShadersAsyncCompilingRequested; // Last value set through the console or a config file.
	// End of Code Modification - Shader Async Compile Guard
	DeclareStaticConstIntCVar(CV_r_shadersprecachealllights, 1);
	DeclareStaticConstIntCVar(CV_r_ReflectTextureSlots, 1);
	DeclareStaticConstIntCVar(CV_r_debugrendermode, 0);
	DeclareStaticConstIntCVar(CV_r_debugrefraction, 0);
	DeclareStaticConstIntCVar(CV_r_meshprecache, 1);
	DeclareStaticConstIntCVar(CV_r_validateDraw, 0);
	static int CV_r_flares;
	static int CV_r_flareHqShafts;
	DeclareStaticConstIntCVar(CV_r_ZPassDepthSorting, ZPASS_DEPTH_SORT_DEFAULT_VAL);
	DeclareStaticConstIntCVar(CV_r_TransparentPasses, 1);
	DeclareStaticConstIntCVar(CV_r_SkipAlphaTested, 0);
	static int CV_r_TranspDepthFixup;
	DeclareStaticConstIntCVar(CV_r_usehwskinning, 1);
	DeclareStaticConstIntCVar(CV_r_usemateriallayers, 2);
	static int CV_r_ParticlesSoftIsec;
	static int CV_r_ParticlesRefraction;
	static int   CV_r_ParticlesTessellation;
	static int   CV_r_ParticlesTessellationTriSize;
	static float CV_r_ParticlesAmountGI;
	static int   CV_r_ParticlesHalfRes;
	DeclareStaticConstIntCVar(CV_r_ParticlesHalfResAmount, 0);
	DeclareStaticConstIntCVar(CV_r_ParticlesHalfResBlendMode, 0);
#if CRY_PLATFORM_ORBIS
	DeclareStaticConstIntCVar(CV_r_ParticlesInstanceVertices, 0);
#else
	DeclareStaticConstIntCVar(CV_r_ParticlesInstanceVertices, 1);
#endif
	DeclareStaticConstIntCVar(CV_r_AntialiasingModeEditor, 1);
	DeclareStaticConstIntCVar(CV_r_AntialiasingModeDebug, 0);
	static int CV_r_rain;
	static int CV_r_rain_ignore_nearest;
	static int CV_r_snow;
	// Code Modification - Ocean Wetness
	static int CV_r_OceanWetness;
	// End of Code Modification - Ocean Wetness
	// Code Modification - Strand Hair CVars: Per-strand hair rendering; r_HairStrands 0 keeps the original frame.
	static int   CV_r_HairStrands;
	static int   CV_r_HairStrands_KBuffer;
	static int   CV_r_HairStrands_PPLLBudget;
	static float CV_r_HairStrands_MinPixelWidth;
	static int   CV_r_HairStrands_CoverageCurve;
	static int   CV_r_HairStrands_TipFade;
	static int   CV_r_HairStrands_Debug;
	static int   CV_r_HairStrands_TestMotion;
	static int   CV_r_HairStrands_Shadows;
	static int   CV_r_HairStrands_AO;
	static int   CV_r_HairStrands_Shading;
	static int   CV_r_HairStrands_Simulation;
	static int   CV_r_HairStrands_Tier;
	static int   CV_r_HairStrands_LOD;
	static int   CV_r_HairStrands_TiledRaster; // Code Modification - Strand Hair Tiled Raster
	static int   CV_r_HairStrands_Raster; // Code Modification - Strand Hair Hardware Raster
	static int   CV_r_HairStrands_SimulationBatch; // Code Modification - Strand Hair Simulation Single Dispatch
	static int   CV_r_HairStrands_OpaqueCull; // Code Modification - Strand Hair Opaque Cull
	// Code Modification - Strand Hair Scene Lighting: Environment probes, local lights and fog on the hair.
	static int   CV_r_HairStrands_Probes;
	static int   CV_r_HairStrands_LocalLights;
	static int   CV_r_HairStrands_Fog;
	// End of Code Modification - Strand Hair Scene Lighting
	// End of Code Modification - Strand Hair CVars
	DeclareStaticConstIntCVar(CV_r_snow_halfres, 0);
	DeclareStaticConstIntCVar(CV_r_snow_displacement, 0);
	DeclareStaticConstIntCVar(CV_r_snowFlakeClusters, 100);
	DeclareStaticConstIntCVar(CV_r_customvisions, CUSTOMVISIONS_DEFAULT_VAL);
	// Code Modification - Anime Outline Controls: Disabling the feature also disables render-list
	// collection, mask rendering, and the fullscreen resolve so only the CVar branch remains.
	DeclareStaticConstIntCVar(CV_r_AnimeOutline, 1);
	static float CV_r_AnimeOutlineThickness;
	static float CV_r_AnimeOutlineOpacity;
	static float CV_r_AnimeOutlineModelColor;
	static float CV_r_AnimeOutlineModelColorBrightness;
	static float CV_r_AnimeOutlineModelColorSaturation;
	DeclareStaticConstIntCVar(CV_r_AnimeOutlineInternalOcclusion, 1);
	static float CV_r_AnimeOutlineOcclusionThreshold;
	// Code Modification - Anime Outline Edge Controls: Keep exterior dilation and internal feature
	// detection independently tunable because character silhouettes need a heavier line than facial,
	// clothing, and hard-surface details.
	static float CV_r_AnimeOutlineInternalThickness;
	static float CV_r_AnimeOutlineNormalEdgeThreshold;
	static float CV_r_AnimeOutlineViewAngleCompensation;
	// Code Modification - Anime Internal Outline Distance Fade: Artists can preserve, soften, or
	// completely remove secondary internal details as a character becomes small on screen.
	static float CV_r_AnimeOutlineInternalFadeStart;
	static float CV_r_AnimeOutlineInternalFadeEnd;
	static float CV_r_AnimeOutlineInternalMinOpacity;
	// End of Code Modification - Anime Internal Outline Distance Fade
	// End of Code Modification - Anime Outline Edge Controls
	// Code Modification - Anime Edge Highlight: Global finishing controls complement the two
	// material multipliers without adding more per-material sliders or another render target.
	DeclareStaticConstIntCVar(CV_r_AnimeEdgeHighlight, 1);
	static float CV_r_AnimeEdgeHighlightWidth;
	static float CV_r_AnimeEdgeHighlightOpacity;
	static float CV_r_AnimeEdgeHighlightSoftness;
	static float CV_r_AnimeEdgeHighlightColorR;
	static float CV_r_AnimeEdgeHighlightColorG;
	static float CV_r_AnimeEdgeHighlightColorB;
	// End of Code Modification - Anime Edge Highlight
	// Code Modification - Anime Sharp Received Shadows: This material-only switch is
	// independent from the fullscreen outline pass so Anime can retain cel shadows
	// while realistic/PBR scenes keep their original compiled shading path.
	DeclareStaticConstIntCVar(CV_r_AnimeSharpReceivedShadows, 1);
	// Code Modification - Anime Spatial Shadow Stability: A continuous 0..1 control reconstructs
	// current-frame Anime coverage without allocating temporal history. Zero preserves the
	// original shader path, and conventional PBR materials never consume this stabilization.
	static float CV_r_AnimeShadowStability;
	// End of Code Modification - Anime Spatial Shadow Stability
	// End of Code Modification - Anime Sharp Received Shadows
	// Code Modification - Anime Smooth Seams: A continuous amount preserves the established result
	// at zero while allowing artists to blend seam suppression instead of accepting a binary switch.
	static float CV_r_AnimeOutlineSmoothSeams;
	// End of Code Modification - Anime Smooth Seams
	// End of Code Modification - Anime Outline Controls
	DeclareStaticConstIntCVar(CV_r_DebugLayerEffect, 0);
	DeclareStaticConstIntCVar(CV_r_VrProjectionType, 0);
	DeclareStaticConstIntCVar(CV_r_VrProjectionPreset, 0);
	DeclareStaticConstIntCVar(CV_r_stereoMirrorProjection, 1);
	static int CV_r_DofMode;
	static int CV_r_DofBokehQuality;
	DeclareStaticConstIntCVar(CV_r_nohwgamma, 2);
	DeclareStaticConstIntCVar(CV_r_wireframe, 0);
	DeclareStaticConstIntCVar(CV_r_printmemoryleaks, 0);
	DeclareStaticConstIntCVar(CV_r_releaseallresourcesonexit, 1);
	DeclareStaticConstIntCVar(CV_r_character_nodeform, 0);
	DeclareStaticConstIntCVar(CV_r_VegetationSpritesGenDebug, 0);
	DeclareStaticConstIntCVar(CV_r_VegetationSpritesMaxLightingUpdates, 8);
	DeclareStaticConstIntCVar(CV_r_ZPassOnly, 0);
	DeclareStaticConstIntCVar(CV_r_VegetationSpritesNoGen, 0);
	DeclareStaticConstIntCVar(CV_r_VegetationSpritesGenAlways, 0);
	//DeclareStaticConstIntCVar(CV_r_measureoverdraw, 0);
	enum { CV_r_measureoverdraw = 0 };
	DeclareStaticConstIntCVar(CV_r_ShowLightBounds, 0);
	DeclareStaticConstIntCVar(CV_r_TexturesStreamingDebugDumpIntoLog, 0);
	DeclareStaticConstIntCVar(CV_e_DebugTexelDensity, 0);
	DeclareStaticConstIntCVar(CV_e_DebugDraw, 0);
	DeclareStaticConstIntCVar(CV_e_TerrainBlendingDebug, 0);
	DeclareStaticConstIntCVar(CV_e_Clouds, 0);
	static int CV_r_RainDropsEffect;
	DeclareStaticConstIntCVar(CV_r_RefractionPartialResolveMode, 2);
	DeclareStaticConstIntCVar(CV_r_RefractionPartialResolveMinimalResolveArea, 0);
	DeclareStaticConstIntCVar(CV_r_RefractionPartialResolveMaxResolveCount, 0);
	DeclareStaticConstIntCVar(CV_r_RefractionPartialResolvesDebug, 0);
	DeclareStaticConstIntCVar(CV_r_HideSunInCubemaps, 1);
	DeclareStaticConstIntCVar(CV_r_ParticlesDebug, 0);
	DeclareStaticConstIntCVar(CV_r_CubemapGenerationTimeout, 100);

	//--------------float cvars----------------------

	static float CV_r_ZPrepassMaxDist;
	static float CV_r_FlaresChromaShift;
	static int   CV_r_FlaresIrisShaftMaxPolyNum;
	static int   CV_r_FlaresEnableColorGrading;
	static float CV_r_FlaresTessellationRatio;

	static float CV_r_drawnearfov;
	static float CV_r_measureoverdrawscale;
	static float CV_r_DeferredShadingLightLodRatio;
	static float CV_r_DeferredShadingLightStencilRatio;
	static float CV_r_rainDistMultiplier;
	static float CV_r_rainOccluderSizeTreshold;

	static float CV_r_HDRRangeAdaptMaxRange;
	static float CV_r_HDRRangeAdaptMax;
	static float CV_r_HDRRangeAdaptLBufferMaxRange;
	static float CV_r_HDRRangeAdaptLBufferMax;
	static float CV_r_HDRRangeAdaptationSpeed;

	static float CV_r_HDREyeAdaptationSpeed;

	static float CV_r_HDRGrainAmount;

	static float CV_r_Sharpening;
	static float CV_r_ChromaticAberration;

	static float CV_r_NightVisionFinalMul;
	static float CV_r_NightVisionBrightLevel;
	static float CV_r_NightVisionSonarRadius;
	static float CV_r_NightVisionSonarLifetime;
	static float CV_r_NightVisionSonarMultiplier;
	static float CV_r_NightVisionCamMovNoiseAmount;
	static float CV_r_NightVisionCamMovNoiseBlendSpeed;

	static float CV_r_dofMinZ;
	static float CV_r_dofMinZScale;
	static float CV_r_dofMinZBlendMult;
	static float CV_r_dofDilation;
	static float CV_r_ShadowsBias;
	static float CV_r_ShadowsAdaptionRangeClamp;
	static float CV_r_ShadowsAdaptionSize;
	static float CV_r_ShadowsAdaptionMin;
	static float CV_r_ShadowsParticleKernelSize;
	static float CV_r_ShadowsParticleJitterAmount;
	static float CV_r_ShadowsParticleAnimJitterAmount;
	static float CV_r_ShadowsParticleNormalEffect;
	static float CV_r_shadow_jittering; // dont use this directly for rendering. use m_shadowJittering or GetShadowJittering() instead;

    static int   CV_r_ShadowsLocalLightsLinearizeDepth;
	static int   CV_r_ShadowPoolMaxTimeslicedUpdatesPerFrame;
	static int   CV_e_ShadowsPoolSize;
	static int   CV_r_ShadowCastingLightsMaxCount;
	static int   CV_r_HeightMapAO;
	static float CV_r_HeightMapAOAmount;
	static float CV_r_HeightMapAOResolution;
	static float CV_r_HeightMapAORange;
	static float CV_r_RenderMeshHashGridUnitSize;
	static float CV_r_ThermalVisionViewDistance;
	static float CV_r_ThermalVisionViewCloakFlickerMinIntensity;
	static float CV_r_ThermalVisionViewCloakFlickerMaxIntensity;
	static float CV_r_PostprocessParamsBlendingTimeScale;
	static float CV_r_PostProcessHUD3DShadowAmount;
	static float CV_r_PostProcessHUD3DGlowAmount;
	static float CV_r_normalslength;
	static float CV_r_TexelsPerMeter;
	static float CV_r_OverdrawComplexity;
	static float CV_r_OverdrawComplexityBluePoint;
	static float CV_r_OverdrawComplexitySmoothness;
	static float CV_r_OverdrawComplexityCompression;
	static float CV_r_TexturesStreamingMaxRequestedMB;
	static int   CV_r_TexturesStreamingMaxRequestedJobs;
	static float CV_r_TexturesStreamingMipBias;
	static int   CV_r_TexturesStreamingMipClampDVD;
	static int   CV_r_TexturesStreamingDisableNoStreamDuringLoad;
	static float CV_r_envtexupdateinterval;
	static float CV_r_TextureLodDistanceRatio;
	static float CV_r_water_godrays_distortion;
	static float CV_r_waterupdateFactor;
	static float CV_r_waterupdateDistance;
	static float CV_r_waterreflections_min_visible_pixels_update;
	static float CV_r_waterreflections_minvis_updatefactormul;
	static float CV_r_waterreflections_minvis_updatedistancemul;
	static float CV_r_waterreflections_offset;
	static float CV_r_watercausticsdistance;
	static float CV_r_watervolumecausticssnapfactor;
	static float CV_r_watervolumecausticsmaxdistance;
	static float CV_r_detaildistance;
	static float CV_r_DrawNearZRange;
	static float CV_r_DrawNearFarPlane;
	static float CV_r_rainamount;
	static float CV_r_MotionBlurShutterSpeed;
	static float CV_r_MotionBlurCameraMotionScale;
	static float CV_r_MotionBlurMaxViewDist;
	static float CV_r_cloakLightScale;
	static float CV_r_cloakTransitionLightScale;
	static float CV_r_cloakFadeLightScale;
	static float CV_r_cloakFadeStartDistSq;
	static float CV_r_cloakFadeEndDistSq;
	static float CV_r_cloakFadeMinValue;
	static float CV_r_cloakRefractionFadeStartDistSq;
	static float CV_r_cloakRefractionFadeEndDistSq;
	static float CV_r_cloakRefractionFadeMinValue;
	static float CV_r_cloakMinLightValue;
	static float CV_r_cloakHeatScale;
	static int   CV_r_cloakRenderInThermalVision;
	static float CV_r_cloakMinAmbientOutdoors;
	static float CV_r_cloakMinAmbientIndoors;
	static float CV_r_cloakSparksAlpha;
	static float CV_r_cloakInterferenceSparksAlpha;
	static float CV_r_cloakHighlightStrength;
	static float CV_r_armourPulseSpeedMultiplier;
	static float CV_r_maxSuitPulseSpeedMultiplier;
	static float CV_r_gamma;
	static float CV_r_contrast;
	static float CV_r_brightness;

	static float CV_r_ZFightingDepthScale;
	static float CV_r_ZFightingExtrude;
	static float CV_r_FlashMatTexResQuality;
	static float CV_r_stereoScaleCoefficient;
	static float CV_r_StereoStrength;
	static float CV_r_StereoEyeDist;
	static float CV_r_StereoScreenDist;
	static float CV_r_StereoNearGeoScale;
	static float CV_r_StereoHudScreenDist;
	static float CV_r_StereoGammaAdjustment;
	static int   CV_r_ConsoleBackbufferWidth;
	static int   CV_r_ConsoleBackbufferHeight;

	static int   CV_r_AntialiasingMode_CB;
	static int   CV_r_AntialiasingMode;
	static int   CV_r_AntialiasingModeSCull;
	static float CV_r_AntialiasingSMAAThreshold;
	static int   CV_r_AntialiasingTAAPattern;
	static float CV_r_AntialiasingTAAFalloffHiFreq;
	static float CV_r_AntialiasingTAAFalloffLowFreq;
	static float CV_r_AntialiasingTAASharpening;
	static float CV_r_AntialiasingTSAAMipBias;
	static float CV_r_AntialiasingTSAASubpixelDetection;
	static float CV_r_AntialiasingTSAASmoothness;

	// Code Modification - DLSS Streamline: Controls for DLSS Super Resolution/DLAA. r_DLSS_Enable 0 keeps the native AA and
	// upscaler path unchanged; r_DLSS_Streamline 0 (default) does not even load the SDK.
	static int   CV_r_DLSS_Streamline;
	static int   CV_r_DLSS_AllowOTA;
	// Code Modification - DLSS Default Mode
	static int   CV_r_DLSS_Enable;
	static int   CV_r_DLSS_QualityPreset;
	// End of Code Modification - DLSS Default Mode
	static int   CV_r_DLSS_Preset;
	// Code Modification - DLSS Model Generation: Player-facing model choice (DLSS 3 CNN / DLSS 4.5).
	static int   CV_r_DLSS_Model;
	static int   CV_r_DLSS_ScalePercent; // Code Modification - DLSS Render Scale
	// End of Code Modification - DLSS Model Generation
	static float CV_r_DLSS_MipBiasOffset;
	// Code Modification - DLSS Detail Recovery: Texture detail, vegetation motion vector and sharpening controls for DLSS frames.
	static int   CV_r_DLSS_MipBiasCoverage;
	static int   CV_r_DLSS_VegetationVelocity;
	static int   CV_r_DLSS_VegetationVelocityActive;
	static float CV_r_DLSS_VegetationVelocityDistance; // Code Modification - DLSS Velocity Distance: near range of mode 2
	static float CV_r_DLSS_Sharpness;
	// End of Code Modification - DLSS Detail Recovery
	static int   CV_r_DLSS_JitterSign;
	static int   CV_r_DLSS_Reset;
	static float CV_r_DLSS_ResetDistance;
	static int   CV_r_DLSS_Log;
	// Code Modification - DLSS Menu Contract: Read-only state a settings menu can query to show only valid options.
	static int   CV_r_DLSS_Status;
	static int   CV_r_DLSS_RenderWidth;
	static int   CV_r_DLSS_RenderHeight;
	static int   CV_r_DLSS_FrameGenMax;
	// End of Code Modification - DLSS Menu Contract
	// Code Modification - DLSS Reflex and Frame Generation: Latency and frame generation controls (Streamline Reflex/PCL
	// and DLSS-G). 0 keeps the original frame loop: no markers, no sleep, no SL swap chain.
	static int   CV_r_DLSS_Reflex;
	static int   CV_r_DLSS_ReflexFPSLimit;
	static int   CV_r_DLSS_FG;
	static float CV_r_DLSS_FG_TargetFPS;
	// End of Code Modification - DLSS Reflex and Frame Generation
	// Code Modification - DLSS Presented Frame Rate: written by the presenting thread while Frame Generation runs
	static float CV_r_DLSS_PresentedFPS;
	static int   CV_r_DLSS_FG_Preload; // Code Modification - DLSS Frame Generation Preload
	static float CV_r_DLSS_RenderedFPS;
	// End of Code Modification - DLSS Presented Frame Rate
	static int   CV_r_DLSS_Editor; // Code Modification - DLSS Editor Viewports: DLSS in Sandbox perspective viewports
	// Code Modification - DLSS HDR Evaluate: Evaluate before tone mapping (HDR input) and Ray Reconstruction. Both 0 by
	// default, which keeps the LDR evaluate at the end of the pipeline.
	static int   CV_r_DLSS_HDR;
	static int   CV_r_DLSS_RR;
	static int   CV_r_DLSS_TagLifecycle; // Code Modification - DLSS Performance: tag lifecycle of the evaluate inputs/output
	static int   CV_r_DLSS_OutputCopy;   // Code Modification - DLSS Performance: resource copy of the output to the back buffer
	// End of Code Modification - DLSS HDR Evaluate
	// Render size published by CStreamlineDLSS for the current display size (0 when DLSS does not own scaling).
	static int   s_DLSSDisplayWidth;
	static int   s_DLSSDisplayHeight;
	static int   s_DLSSRenderWidth;
	static int   s_DLSSRenderHeight;
	// End of Code Modification - DLSS Streamline

	static float CV_r_FogDepthTest;
#if defined(VOLUMETRIC_FOG_SHADOWS)
	static int   CV_r_FogShadows;
	static int   CV_r_FogShadowsMode;
#endif
	static int   CV_r_FogShadowsWater;
	// Code Modification - Water Fog Shadows: Separate switches for the water volume and ocean fog shadow march,
	// because the stock r_FogShadowsWater path only darkens the surface entry point and never forms light shafts.
	static int   CV_r_WaterVolumeFogShadows;
	static int   CV_r_OceanFogShadows;
	// End of Code Modification - Water Fog Shadows
	// Code Modification - Water Fog Lights: Light entities in-scatter into the water fog only while these are on.
	static int   CV_r_WaterVolumeFogLights;
	static int   CV_r_OceanFogLights;
	// End of Code Modification - Water Fog Lights

	static float CV_r_rain_maxviewdist;
	static float CV_r_rain_maxviewdist_deferred;

	static int   CV_r_SSReflections;
	static int   CV_r_SSReflHalfRes;
	static float CV_r_SSReflDistance;
	static int   CV_r_SSReflSamples;
	static int   CV_r_ssdo;
	static int   CV_r_ssdoHalfRes;
	static int   CV_r_ssdoColorBleeding;
	static float CV_r_ssdoRadius;
	static float CV_r_ssdoRadiusMin;
	static float CV_r_ssdoRadiusMax;
	static float CV_r_ssdoAmountDirect;
	static float CV_r_ssdoAmountAmbient;
	static float CV_r_ssdoAmountReflection;
	// Code Modification - GTDO: Expose the method and its tuning to the SSDO stage.
	static int   CV_r_ssdoMethod;
	static int   CV_r_ssdoDebug;
	static int   CV_r_ssdoGTQuality;
	static int   CV_r_ssdoGTRays;
	static int   CV_r_ssdoGTPattern;
	static int   CV_r_ssdoGTOverlap;
	static int   CV_r_ssdoGTTemporal;
	static int   CV_r_ssdoGTTemporalFrames;
	static int   CV_r_ssdoCTAOStableHistory; // Code Modification - CTAO Stable History
	static int   CV_r_ssdoGTMotionHistory; // Code Modification - Screen AO Motion History
	static float CV_r_ssdoDirectLightAO; // Code Modification - Screen AO Direct Light
	static float CV_r_ssdoGTDetail;
	static float CV_r_ssdoGTRadius;
	static float CV_r_ssdoGTMaxScreenRadius;
	static float CV_r_ssdoGTMinScreenRadius; // Code Modification - Screen AO Min Screen Radius
	static float CV_r_ssdoGTBackfaceBoost;
	static float CV_r_ssdoRefThickness;
	static int   CV_r_ssdoRefFrames;
	// End of Code Modification - GTDO
	// Code Modification - RTAO: Controls of the ray traced ambient occlusion (r_ssdoMethod 4).
	static int   CV_r_RTAO_Quality;
	static float CV_r_RTAO_Radius;
	static float CV_r_RTAO_FarRadius; // Code Modification - RTAO Far Field
	static int   CV_r_RTAO_ScreenTraces;
	static int   CV_r_RTAO_Denoiser;
	static int   CV_r_RTAO_AdaptiveRays; // Code Modification - RTAO Adaptive Rays
	static int   CV_r_RTAO_ScreenDetail; // Code Modification - RTAO Screen Detail
	static int   CV_r_RTAO_NormalDetail; // Code Modification - RTAO Normal Detail
	static int   CV_r_RTAO_FarFallback; // Code Modification - RTAO Far Fallback
	static float CV_r_RTAO_MaxDistance; // Code Modification - RTAO Max Distance
	static float CV_r_RTAO_MaxDistanceFade; // Code Modification - RTAO Max Distance
	// Code Modification - RTAO Panel Controls
	static float CV_r_RTAO_Power;
	static float CV_r_RTAO_Bias;
	static int   CV_r_RTAO_RaysPerPixel;
	static int   CV_r_RTAO_TemporalFrames;
	static int   CV_r_RTAO_MotionResponse; // Code Modification - RTAO Motion Response
	static float CV_r_RTAO_NormalDetailStrength;
	static float CV_r_RTAO_CombinedStrength;
	// End of Code Modification - RTAO Panel Controls
	static int   CV_r_RTAO_Backend;
	static int   CV_r_RTAO_ReleaseOnDisable;
	static int   CV_r_RTAO_ActiveState; // Code Modification - Display Info Lighting Status: read-only, published by the render thread
	static int   CV_r_RTAO_Debug;
	// End of Code Modification - RTAO

	static int   CV_r_CustomResMaxSize;
	// Code Modification - Internal Render Scale: Expose the optional extended range to native plugins.
	static int   CV_r_CustomResExtendedRange;
	static int   CV_r_CustomResWidth;
	static int   CV_r_CustomResHeight;
	static int   CV_r_CustomResPreview;
	static int   CV_r_Supersampling;
	static int   CV_r_SupersamplingFilter;

#if defined(ENABLE_RENDER_AUX_GEOM)
	static int CV_r_enableauxgeom;
#endif

	static int CV_r_buffer_banksize;
	static int CV_r_constantbuffer_banksize;
	static int CV_r_constantbuffer_watermark;
	static int CV_r_transient_pool_size;
	static int CV_r_buffer_sli_workaround;
	DeclareStaticConstIntCVar(CV_r_buffer_enable_lockless_updates, 1);
	DeclareStaticConstIntCVar(CV_r_enable_full_gpu_sync, 0);
	static int    CV_r_buffer_pool_max_allocs;
	static int    CV_r_buffer_pool_defrag_static;
	static int    CV_r_buffer_pool_defrag_dynamic;
	static int    CV_r_buffer_pool_defrag_max_moves;

	static int    CV_r_ParticleVerticePoolSize;
	static int    CV_r_ParticleMaxVerticePoolSize;

	static int    CV_r_GeomCacheInstanceThreshold;

	static int    CV_r_VisAreaClipLightsPerPixel;

	static int    CV_r_VolumetricFogTexScale;
	static int    CV_r_VolumetricFogTexDepth;
	// Code Modification - Volumetric Fog Grid Pixel Cap: Keep the froxel XY grid at the 1080p size on larger render resolutions.
	static int    CV_r_VolumetricFogGridPixelCap;
	// End of Code Modification - Volumetric Fog Grid Pixel Cap
	static float  CV_r_VolumetricFogReprojectionBlendFactor;
	static int    CV_r_VolumetricFogSample;
	static int    CV_r_VolumetricFogShadow;
	static int    CV_r_VolumetricFogDownscaledSunShadow;
	static int    CV_r_VolumetricFogDownscaledSunShadowRatio;
	static int    CV_r_VolumetricFogReprojectionMode;
	static float  CV_r_VolumetricFogMinimumLightBulbSize;
	static int    CV_r_VolumetricFogSunLightCorrection;

	static int    CV_d3d11_CBUpdateStats;
	static ICVar* CV_d3d11_forcedFeatureLevel;

#if defined(DX11_ALLOW_D3D_DEBUG_RUNTIME)
	static ICVar* CV_d3d11_debugMuteSeverity;
	static ICVar* CV_d3d11_debugMuteMsgID;
	static ICVar* CV_d3d11_debugBreakOnMsgID;
	static int    CV_d3d11_debugBreakOnce;
#endif

#if defined(CRY_PLATFORM_WINDOWS)
	static int CV_d3d11_preventDriverThreading;
	ICVar*     m_CVFullscreenNativeRes;
#endif

	static int CV_r_VolumetricClouds;
	static int CV_r_VolumetricCloudsRaymarchStepNum;
	static int CV_r_VolumetricCloudsPipeline;
	static int CV_r_VolumetricCloudsStereoReprojection;
	static int CV_r_VolumetricCloudsTemporalReprojection;
	static int CV_r_VolumetricCloudsShadowResolution;
	// Code Modification - Volumetric Clouds Performance CVars: Optional cheaper cloud trace and reprojection paths; 0 keeps the original.
	static int CV_r_VolumetricCloudsSkipEmptyErode;
	static int CV_r_VolumetricCloudsMergeReprojection;
	static int CV_r_VolumetricCloudsInterleavedTrace;
	// End of Code Modification - Volumetric Clouds Performance CVars
	static int CV_r_GpuParticles;
	static int CV_r_GpuParticlesGpuBoundingBox;
	static int CV_r_GpuPhysicsFluidDynamicsDebug;

	ICVar*     CV_capture_frames;
	ICVar*     CV_capture_folder;
	ICVar*     CV_capture_file_format;
	ICVar*     CV_capture_frame_once;
	ICVar*     CV_capture_file_name;
	ICVar*     CV_capture_file_prefix;
	//--------------end cvars------------------------

	//////////////////////////////////////////////////////////////////////////
	ICVar* m_CVWidth;
	ICVar* m_CVHeight;
	ICVar* m_CVWindowType;
	ICVar* m_CVFullscreenToDesktop;
	ICVar* CV_r_ResizableWindow;
	ICVar* m_CVColorBits;
	ICVar* m_CVDisplayInfo;
	//////////////////////////////////////////////////////////////////////////

	static Vec2 s_overscanBorders;
};

class CCVarUpdateRecorder : public IConsoleVarSink
{
public:

	struct SUpdateRecord
	{
		union
		{
			int   intValue;
			int64 int64Value;
			float floatValue;
			char  stringValue[64];
		};

		const char* name;
		ECVarType   type;

		SUpdateRecord(ICVar* pCVar);
		bool operator==(const SUpdateRecord& rhs)
		{
			return type == rhs.type && cry_stricmp(name, rhs.name) == 0;
		}
	};

	typedef std::vector<SUpdateRecord> CVarList;

public:
	CCVarUpdateRecorder(IConsole* pConsole);
	~CCVarUpdateRecorder();

	// IConsoleVarSink
	virtual bool         OnBeforeVarChange(ICVar* pVar, const char* sNewValue) { return true; }
	virtual void         OnAfterVarChange(ICVar* pVar);
	virtual void         OnVarUnregister(ICVar* pVar);

	void                 Reset();
	const CVarList&      GetCVars() const;
	const SUpdateRecord* GetCVar(const char* cvarName) const;

public:
	CVarList  m_updatedCVars[RT_COMMAND_BUF_COUNT];
	IConsole* m_pConsole;

};
