// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "RendererCVars.h"
#include "Renderer.h"
#include <CrySystem/CryVersion.h>
#include <Cry3DEngine/I3DEngine.h>
#include <Cry3DEngine/ITimeOfDay.h>
#include "GraphicsPipeline/DebugRenderTargets.h"
#include "GraphicsPipeline/HairStrandsScene.h" // Code Modification - Strand Hair CVars: Spawn/clear console commands.
#include <cctype>

#if CRY_PLATFORM_CONSOLE
	#define RENDERER_DEFAULT_MESHPOOLSIZE            (64U << 10)
	#define RENDERER_DEFAULT_MESHINSTANCEPOOLSIZE    (16U << 10)
	#define RENDERER_DEFAULT_MESHPOOLFREEAFTERUPDATE 1
#endif
#if !defined(RENDERER_DEFAULT_MESHPOOLSIZE)
	#define RENDERER_DEFAULT_MESHPOOLSIZE (0U)
#endif
#if !defined(RENDERER_DEFAULT_MESHINSTANCEPOOLSIZE)
	#define RENDERER_DEFAULT_MESHINSTANCEPOOLSIZE (0U)
#endif
#if !defined(RENDERER_DEFAULT_MESHPOOLFREEAFTERUPDATE)
	#define RENDERER_DEFAULT_MESHPOOLFREEAFTERUPDATE 0
#endif

//////////////////////////////////////////////////////////////////////////
int CRendererCVars::CV_r_GraphicsPipeline;
int CRendererCVars::CV_r_GraphicsPipelinePassScheduler;
int CRendererCVars::CV_r_PostProcess_CB;
int CRendererCVars::CV_r_PostProcess;
AllocateConstIntCVar(CRendererCVars, CV_r_NightVision);
float CRendererCVars::CV_r_NightVisionFinalMul;
float CRendererCVars::CV_r_NightVisionBrightLevel;
float CRendererCVars::CV_r_NightVisionSonarRadius;
float CRendererCVars::CV_r_NightVisionSonarLifetime;
float CRendererCVars::CV_r_NightVisionSonarMultiplier;
float CRendererCVars::CV_r_NightVisionCamMovNoiseAmount;
float CRendererCVars::CV_r_NightVisionCamMovNoiseBlendSpeed;
float CRendererCVars::CV_r_dofMinZ;
float CRendererCVars::CV_r_dofMinZScale;
float CRendererCVars::CV_r_dofMinZBlendMult;
float CRendererCVars::CV_r_dofDilation;
int CRendererCVars::CV_r_vsync;
int CRendererCVars::CV_r_SkipPresent; // Code Modification - Unpresented Frames
#if defined(SUPPORT_DEVICE_INFO_USER_DISPLAY_OVERRIDES)
float CRendererCVars::CV_r_overrideRefreshRate = 0;
int CRendererCVars::CV_r_overrideScanlineOrder = 0;
#endif
AllocateConstIntCVar(CRendererCVars, CV_r_SyncToFrameFence);
AllocateConstIntCVar(CRendererCVars, CV_r_GraphicsPipelineMobile);
AllocateConstIntCVar(CRendererCVars, CV_e_DebugTexelDensity);
AllocateConstIntCVar(CRendererCVars, CV_e_DebugDraw);
AllocateConstIntCVar(CRendererCVars, CV_e_TerrainBlendingDebug);
AllocateConstIntCVar(CRendererCVars, CV_e_Clouds);
AllocateConstIntCVar(CRendererCVars, CV_r_statsMinDrawcalls);
AllocateConstIntCVar(CRendererCVars, CV_r_stats);
AllocateConstIntCVar(CRendererCVars, CV_r_profiler);

int CRendererCVars::CV_r_HDRDithering;

float CRendererCVars::CV_r_profilerTargetFPS;
float CRendererCVars::CV_r_profilerSmoothingWeight;
AllocateConstIntCVar(CRendererCVars, CV_r_log);
AllocateConstIntCVar(CRendererCVars, CV_r_logTexStreaming);
AllocateConstIntCVar(CRendererCVars, CV_r_logShaders);
int CRendererCVars::CV_r_logVBuffers;
AllocateConstIntCVar(CRendererCVars, CV_r_logVidMem);
AllocateConstIntCVar(CRendererCVars, CV_r_useESRAM);
int CRendererCVars::CV_r_DeferredShadingSortLights;

int CRendererCVars::CV_r_PipelineResourceDiscardAfterFrame;
int CRendererCVars::CV_r_BreakOnError;
int CRendererCVars::CV_r_durango_async_dips;
int CRendererCVars::CV_r_durango_async_dips_sync;
int CRendererCVars::CV_r_D3D12SubmissionThread;
#if (CRY_RENDERER_DIRECT3D >= 120)
	// Code Modification - DX12 Shadow Draw Recording: This control only applies to the DX12 renderer.
int CRendererCVars::CV_r_D3D12ShadowDrawJobs;
#endif
int CRendererCVars::CV_r_D3D12WaitableSwapChain;
int CRendererCVars::CV_r_D3D12BatchResourceBarriers;
int CRendererCVars::CV_r_D3D12EarlyResourceBarriers;
int CRendererCVars::CV_r_D3D12AsynchronousCompute;
int CRendererCVars::CV_r_D3D12HardwareComputeQueue;
int CRendererCVars::CV_r_D3D12HardwareCopyQueue;
int CRendererCVars::CV_r_VkSubmissionThread;
int CRendererCVars::CV_r_VkBatchResourceBarriers;
int CRendererCVars::CV_r_VkHardwareComputeQueue;
int CRendererCVars::CV_r_VkHardwareCopyQueue;
int CRendererCVars::CV_r_ReprojectOnlyStaticObjects;
int CRendererCVars::CV_r_FlushToGPU;

int CRendererCVars::CV_r_EnableDebugLayer;
int CRendererCVars::CV_r_NoDraw;
int CRendererCVars::CV_r_UpdateInstances;

AllocateConstIntCVar(CRendererCVars, CV_r_multithreaded);
AllocateConstIntCVar(CRendererCVars, CV_r_multithreadedDrawing);
AllocateConstIntCVar(CRendererCVars, CV_r_multithreadedDrawingMinJobSize);
int CRendererCVars::CV_r_multigpu;
AllocateConstIntCVar(CRendererCVars, CV_r_validateDraw);
AllocateConstIntCVar(CRendererCVars, CV_r_texturecompiling);
AllocateConstIntCVar(CRendererCVars, CV_r_texturecompilingIndicator);
AllocateConstIntCVar(CRendererCVars, CV_r_texturesstreaming);
AllocateConstIntCVar(CRendererCVars, CV_r_TexturesStreamingDebug);
AllocateConstIntCVar(CRendererCVars, CV_r_texturesstreamingnoupload);
AllocateConstIntCVar(CRendererCVars, CV_r_texturesstreamingonlyvideo);
AllocateConstIntCVar(CRendererCVars, CV_r_texturesstreamingUpdateType);
AllocateConstIntCVar(CRendererCVars, CV_r_texturesstreamingPrecacheRounds);
AllocateConstIntCVar(CRendererCVars, CV_r_texturesstreamingSuppress);
AllocateConstIntCVar(CRendererCVars, CV_r_texturesstreamingPostponeMips);
AllocateConstIntCVar(CRendererCVars, CV_r_texturesstreamingPostponeThresholdKB);
AllocateConstIntCVar(CRendererCVars, CV_r_texturesstreamingPostponeThresholdMip);
AllocateConstIntCVar(CRendererCVars, CV_r_texturesstreamingMinReadSizeKB);
AllocateConstIntCVar(CRendererCVars, CV_r_TexturesStreamingLowestPrefetchBias);
AllocateConstIntCVar(CRendererCVars, CV_r_TexturesStreamingMaxUpdateRate);
int CRendererCVars::CV_r_texturesstreamingSkipMips;
int CRendererCVars::CV_r_texturesstreamingMinUsableMips;
int CRendererCVars::CV_r_texturesstreamingJobUpdate;
#if defined(TEXSTRM_DEFERRED_UPLOAD)
int CRendererCVars::CV_r_texturesstreamingDeferred;
#endif
#if defined(SUPPORTS_INPLACE_TEXTURE_STREAMING)
int CRendererCVars::CV_r_texturesstreamingInPlace;
#endif
float CRendererCVars::CV_r_rain_maxviewdist;
float CRendererCVars::CV_r_rain_maxviewdist_deferred;
float CRendererCVars::CV_r_measureoverdrawscale;
AllocateConstIntCVar(CRendererCVars, CV_r_texturesstreamingmipfading);
#if CRY_PLATFORM_DURANGO
int CRendererCVars::CV_r_TexturesStagingRingEnabled;
int CRendererCVars::CV_r_TexturesStagingRingSize;
#endif
int CRendererCVars::CV_r_TexturesStreamPoolSize;
int CRendererCVars::CV_r_texturesstreampooldefragmentation;
int CRendererCVars::CV_r_texturesstreampooldefragmentationmaxmoves;
int CRendererCVars::CV_r_texturesstreampooldefragmentationmaxamount;
int CRendererCVars::CV_r_rendertargetpoolsize;
float CRendererCVars::CV_r_TexturesStreamingMaxRequestedMB;
int CRendererCVars::CV_r_TexturesStreamingMaxRequestedJobs;
float CRendererCVars::CV_r_TexturesStreamingMipBias;
int CRendererCVars::CV_r_TexturesStreamingMipClampDVD;
int CRendererCVars::CV_r_TexturesStreamingDisableNoStreamDuringLoad;
float CRendererCVars::CV_r_TextureLodDistanceRatio;

int CRendererCVars::CV_r_buffer_banksize;
int CRendererCVars::CV_r_constantbuffer_banksize;
int CRendererCVars::CV_r_constantbuffer_watermark;
int CRendererCVars::CV_r_buffer_sli_workaround;
int CRendererCVars::CV_r_transient_pool_size;
AllocateConstIntCVar(CRendererCVars, CV_r_buffer_enable_lockless_updates);
AllocateConstIntCVar(CRendererCVars, CV_r_enable_full_gpu_sync);
int CRendererCVars::CV_r_buffer_pool_max_allocs;
int CRendererCVars::CV_r_buffer_pool_defrag_static;
int CRendererCVars::CV_r_buffer_pool_defrag_dynamic;
int CRendererCVars::CV_r_buffer_pool_defrag_max_moves;

int CRendererCVars::CV_r_dyntexmaxsize;

AllocateConstIntCVar(CRendererCVars, CV_r_texpostponeloading);
AllocateConstIntCVar(CRendererCVars, CV_r_texpreallocateatlases);
int CRendererCVars::CV_r_texminanisotropy;
int CRendererCVars::CV_r_texmaxanisotropy;
AllocateConstIntCVar(CRendererCVars, CV_r_texlog);
AllocateConstIntCVar(CRendererCVars, CV_r_texnoload);

AllocateConstIntCVar(CRendererCVars, CV_r_debugrendermode);
AllocateConstIntCVar(CRendererCVars, CV_r_debugrefraction);

int CRendererCVars::CV_r_DeferredShadingTiled;
int CRendererCVars::CV_r_DeferredShadingTiledDebug;
int CRendererCVars::CV_r_DeferredShadingTiledHairQuality;
int CRendererCVars::CV_r_DeferredShadingSSS;
// Code Modification - Frame Cost Reduction: On/off switches for identical-image GPU savings; 0 keeps the original path.
int CRendererCVars::CV_r_HDRHistoryFromToneMap = 0;
int CRendererCVars::CV_r_D3D12SmallCopiesOnGraphicsQueue = 0;
int CRendererCVars::CV_r_ProfilerShowCopyPasses = 0;
int CRendererCVars::CV_r_HeightMapAOSkipWithoutSSDO = 0;
int CRendererCVars::CV_r_GIGatherSkipCoveredField = 0;
int CRendererCVars::CV_r_GIGatherProfileBound = 0;
int CRendererCVars::CV_r_GIScreenProbeTileScale = 0;
int CRendererCVars::CV_r_RTReflectionsGlossySkipRoughBlur = 0;
int CRendererCVars::CV_r_GISunVisibilityFromShadowMap = 0;
int CRendererCVars::CV_r_GIGatherSkipFullResCopy = 0;
int CRendererCVars::CV_r_GIGatherHalfOutput = 0; // Code Modification - Probe GI Half Gather Output
int CRendererCVars::CV_r_GIProbeWideBvh = 0; // Code Modification - Probe GI Wide BVH
int CRendererCVars::CV_r_GIFieldTraceRayGroups = 0; // Code Modification - Field Trace Ray Groups
int CRendererCVars::CV_r_GIComposeInTemporal = 0; // Code Modification - Probe GI Compose In Temporal
int CRendererCVars::CV_r_ssdoGTHalfRes = 0;
int CRendererCVars::CV_r_MotionBlurStaticTileSkip = 0;
int CRendererCVars::CV_r_DofCompositeBlend = 0;
int CRendererCVars::CV_r_WaterReflectionSkipSceneCopy = 0;
// End of Code Modification - Frame Cost Reduction
int CRendererCVars::CV_r_DeferredShadingFilterGBuffer;

AllocateConstIntCVar(CRendererCVars, CV_r_deferredshadingLightVolumes);
AllocateConstIntCVar(CRendererCVars, CV_r_deferredDecals);
AllocateConstIntCVar(CRendererCVars, CV_r_deferredDecalsDebug);

AllocateConstIntCVar(CRendererCVars, CV_r_DeferredShadingDebugGBuffer);
AllocateConstIntCVar(CRendererCVars, CV_r_DeferredShadingEnvProbes);
AllocateConstIntCVar(CRendererCVars, CV_r_DeferredShadingAmbientLights);
AllocateConstIntCVar(CRendererCVars, CV_r_DeferredShadingLights);
AllocateConstIntCVar(CRendererCVars, CV_r_CBufferUseNativeDepth);

float CRendererCVars::CV_r_DeferredShadingLightLodRatio;
float CRendererCVars::CV_r_DeferredShadingLightStencilRatio;

int CRendererCVars::CV_r_HDRSwapChain;
AllocateConstIntCVar(CRendererCVars, CV_r_HDRDebug);
int CRendererCVars::CV_r_HDRBloom;
int CRendererCVars::CV_r_HDRBloomQuality;
int CRendererCVars::CV_r_HDRVignetting;
int CRendererCVars::CV_r_HDRTexFormat;
AllocateConstIntCVar(CRendererCVars, CV_r_HDRRangeAdapt);

float CRendererCVars::CV_r_HDRRangeAdaptMax;
float CRendererCVars::CV_r_HDRRangeAdaptMaxRange;
float CRendererCVars::CV_r_HDRRangeAdaptLBufferMaxRange;
float CRendererCVars::CV_r_HDRRangeAdaptLBufferMax;

float CRendererCVars::CV_r_HDREyeAdaptationSpeed;
int CRendererCVars::CV_r_HDREyeAdaptationMode;

float CRendererCVars::CV_r_HDRRangeAdaptationSpeed;
float CRendererCVars::CV_r_HDRGrainAmount;
AllocateConstIntCVar(CRendererCVars, CV_r_GrainEnableExposureThreshold);

float CRendererCVars::CV_r_Sharpening;
float CRendererCVars::CV_r_ChromaticAberration;

AllocateConstIntCVar(CRendererCVars, CV_r_geominstancing);
AllocateConstIntCVar(CRendererCVars, CV_r_geominstancingdebug);
AllocateConstIntCVar(CRendererCVars, CV_r_materialsbatching);
#if CRY_PLATFORM_WINDOWS || CRY_PLATFORM_APPLE || CRY_PLATFORM_LINUX || CRY_PLATFORM_ANDROID || CRY_RENDERER_GNM
int CRendererCVars::CV_r_SilhouettePOM;
#endif
#ifdef WATER_TESSELLATION_RENDERER
int CRendererCVars::CV_r_WaterTessellationHW;
#endif
int CRendererCVars::CV_r_tessellationdebug;
float CRendererCVars::CV_r_tessellationtrianglesize;
float CRendererCVars::CV_r_displacementfactor;

int CRendererCVars::CV_r_geominstancingthreshold;

AllocateConstIntCVar(CRendererCVars, CV_r_DebugLightVolumes);

float CRendererCVars::CV_r_ShadowsBias;
float CRendererCVars::CV_r_ShadowsAdaptionRangeClamp;
float CRendererCVars::CV_r_ShadowsAdaptionSize;
float CRendererCVars::CV_r_ShadowsAdaptionMin;
float CRendererCVars::CV_r_ShadowsParticleKernelSize;
float CRendererCVars::CV_r_ShadowsParticleJitterAmount;
float CRendererCVars::CV_r_ShadowsParticleAnimJitterAmount;
float CRendererCVars::CV_r_ShadowsParticleNormalEffect;

AllocateConstIntCVar(CRendererCVars, CV_r_shadowtexformat);
AllocateConstIntCVar(CRendererCVars, CV_r_ShadowsMask);
AllocateConstIntCVar(CRendererCVars, CV_r_ShadowsMaskResolution);
AllocateConstIntCVar(CRendererCVars, CV_r_ShadowMaskStencilPrepass);
int CRendererCVars::CV_r_ShadowsPCFiltering;
float CRendererCVars::CV_r_shadow_jittering;
int CRendererCVars::CV_r_ShadowPoolMaxTimeslicedUpdatesPerFrame;
int CRendererCVars::CV_r_ShadowCastingLightsMaxCount;
int CRendererCVars::CV_r_ShadowsLocalLightsLinearizeDepth;
int CRendererCVars::CV_e_ShadowsPoolSize;
AllocateConstIntCVar(CRendererCVars, CV_r_ShadowsGridAligned);
AllocateConstIntCVar(CRendererCVars, CV_r_ShadowMapsUpdate);
AllocateConstIntCVar(CRendererCVars, CV_r_ShadowGenDepthClip);
AllocateConstIntCVar(CRendererCVars, CV_r_ShadowPoolMaxFrames);
int CRendererCVars::CV_r_ShadowsCache;
int CRendererCVars::CV_r_ShadowsCacheFormat;
int CRendererCVars::CV_r_ShadowsScreenSpace;
float CRendererCVars::CV_r_ShadowsScreenSpaceLength;
// Code Modification - Sun Shadow Mode: Storage of the sun shadow mode CVars.
int CRendererCVars::CV_r_ShadowsSunMode;
int CRendererCVars::CV_r_ShadowsSunModeActiveState;
// End of Code Modification - Sun Shadow Mode
// Code Modification - RT Sun Shadows: Storage of the r_ShadowsSunMode 2 settings.
int CRendererCVars::CV_r_RTShadows_Quality;
int CRendererCVars::CV_r_RTShadows_FarFilter;
float CRendererCVars::CV_r_RTShadows_MaxDistance;
// End of Code Modification - RT Sun Shadows
int CRendererCVars::CV_r_ShadowsNearestMapResolution;
int CRendererCVars::CV_r_HeightMapAO;
float CRendererCVars::CV_r_HeightMapAOAmount;
float CRendererCVars::CV_r_HeightMapAORange;
float CRendererCVars::CV_r_HeightMapAOResolution;
float CRendererCVars::CV_r_RenderMeshHashGridUnitSize;

AllocateConstIntCVar(CRendererCVars, CV_r_debuglights);

AllocateConstIntCVar(CRendererCVars, CV_r_shaderslazyunload);
AllocateConstIntCVar(CRendererCVars, CV_r_shadersdebug);
AllocateConstIntCVar(CRendererCVars, CV_r_shadersCompileStrict);
AllocateConstIntCVar(CRendererCVars, CV_r_shadersCompileCompatible);
ICVar*      CRendererCVars::CV_r_ShaderTarget;
uint        CRendererCVars::ShaderTargetFlag;
ICVar*      CRendererCVars::CV_r_VkShaderCompiler = nullptr;

AllocateConstIntCVar(CRendererCVars, CV_r_shadersignoreincludeschanging);
int CRendererCVars::CV_r_shadersAllowCompilation;
AllocateConstIntCVar(CRendererCVars, CV_r_shadersediting);
// Code Modification - Global Shader Cache Builder: Runtime controls keep normal rendering unchanged unless the editor tool or verifier explicitly opts in.
int CRendererCVars::CV_r_ShaderCacheBuilderCapture;
int CRendererCVars::CV_r_ShaderCacheBuilderRenderPass;
int CRendererCVars::CV_r_ShadersUseEngineCacheWhenEditing;
int CRendererCVars::CV_r_ShaderCacheGenUseReadOnly;
// End of Code Modification - Global Shader Cache Builder
// Code Modification - Shader Async Compile Guard: Storage for the guard CVars and the requested compile mode.
int CRendererCVars::CV_r_ShadersAsyncCompilingGuard;
int CRendererCVars::CV_r_SandboxKeepShaderAsyncCompiling;
int CRendererCVars::s_nShadersAsyncCompilingRequested = 3;

// Only console and config writes reach this callback; the temporary writes of the renderer passes go straight to the int.
static void OnChange_CV_r_ShadersAsyncCompiling(ICVar* pCVar)
{
	if (pCVar)
		CRendererCVars::s_nShadersAsyncCompilingRequested = pCVar->GetIVal();
}
// End of Code Modification - Shader Async Compile Guard
AllocateConstIntCVar(CRendererCVars, CV_r_shaderscompileautoactivate);
int CRendererCVars::CV_r_shadersremotecompiler;
int CRendererCVars::CV_r_shadersasynccompiling;
int CRendererCVars::CV_r_shadersasyncactivation;
int CRendererCVars::CV_r_shadersasyncmaxthreads;
int CRendererCVars::CV_r_shaderscachedeterministic;
int CRendererCVars::CV_r_ShadersCachePrecacheAll;
AllocateConstIntCVar(CRendererCVars, CV_r_shadersprecachealllights);
AllocateConstIntCVar(CRendererCVars, CV_r_ReflectTextureSlots);
int CRendererCVars::CV_r_shaderssubmitrequestline;
int CRendererCVars::CV_r_shaderslogcachemisses;
int CRendererCVars::CV_r_shadersImport;
int CRendererCVars::CV_r_shadersExport;
int CRendererCVars::CV_r_shadersCacheClearOnVersionChange;

AllocateConstIntCVar(CRendererCVars, CV_r_meshprecache);
int CRendererCVars::CV_r_meshpoolsize;
int CRendererCVars::CV_r_meshinstancepoolsize;
int CRendererCVars::CV_r_MeshPoolForceFreeAfterUpdate;

AllocateConstIntCVar(CRendererCVars, CV_r_ZPassDepthSorting);
float CRendererCVars::CV_r_ZPrepassMaxDist;
int CRendererCVars::CV_r_UseZPass;

AllocateConstIntCVar(CRendererCVars, CV_r_TransparentPasses);
int CRendererCVars::CV_r_TranspDepthFixup;
AllocateConstIntCVar(CRendererCVars, CV_r_SkipAlphaTested);
AllocateConstIntCVar(CRendererCVars, CV_r_usehwskinning);
AllocateConstIntCVar(CRendererCVars, CV_r_usemateriallayers);
int CRendererCVars::CV_r_ParticlesSoftIsec;
int CRendererCVars::CV_r_ParticlesRefraction;
int CRendererCVars::CV_r_ParticlesHalfRes;
AllocateConstIntCVar(CRendererCVars, CV_r_ParticlesHalfResAmount);
AllocateConstIntCVar(CRendererCVars, CV_r_ParticlesHalfResBlendMode);
AllocateConstIntCVar(CRendererCVars, CV_r_ParticlesInstanceVertices);
float CRendererCVars::CV_r_ParticlesAmountGI;

int CRendererCVars::CV_r_AntialiasingMode_CB;
int CRendererCVars::CV_r_AntialiasingMode;
int CRendererCVars::CV_r_AntialiasingModeSCull;
float CRendererCVars::CV_r_AntialiasingSMAAThreshold;
int CRendererCVars::CV_r_AntialiasingTAAPattern;
float CRendererCVars::CV_r_AntialiasingTAASharpening;
float CRendererCVars::CV_r_AntialiasingTAAFalloffHiFreq;
float CRendererCVars::CV_r_AntialiasingTAAFalloffLowFreq;
float CRendererCVars::CV_r_AntialiasingTSAAMipBias;
float CRendererCVars::CV_r_AntialiasingTSAASubpixelDetection;
float CRendererCVars::CV_r_AntialiasingTSAASmoothness;
// Code Modification - DLSS Streamline: Storage for the DLSS controls declared in RendererCVars.h.
int CRendererCVars::CV_r_DLSS_Streamline;
int CRendererCVars::CV_r_DLSS_AllowOTA;
// Code Modification - DLSS Default Mode
int CRendererCVars::CV_r_DLSS_Enable;
int CRendererCVars::CV_r_DLSS_QualityPreset;
// End of Code Modification - DLSS Default Mode
int CRendererCVars::CV_r_DLSS_Preset;
// Code Modification - DLSS Model Generation
int CRendererCVars::CV_r_DLSS_Model;
int CRendererCVars::CV_r_DLSS_ScalePercent; // Code Modification - DLSS Render Scale
// End of Code Modification - DLSS Model Generation
float CRendererCVars::CV_r_DLSS_MipBiasOffset;
// Code Modification - DLSS Detail Recovery: Storage for the DLSS texture detail, vegetation velocity and sharpening controls.
int CRendererCVars::CV_r_DLSS_MipBiasCoverage;
int CRendererCVars::CV_r_DLSS_VegetationVelocity;
int CRendererCVars::CV_r_DLSS_VegetationVelocityActive = 0;
float CRendererCVars::CV_r_DLSS_VegetationVelocityDistance; // Code Modification - DLSS Velocity Distance
float CRendererCVars::CV_r_DLSS_Sharpness;
// End of Code Modification - DLSS Detail Recovery
int CRendererCVars::CV_r_DLSS_JitterSign;
int CRendererCVars::CV_r_DLSS_Reset;
float CRendererCVars::CV_r_DLSS_ResetDistance;
int CRendererCVars::CV_r_DLSS_Log;
// Code Modification - DLSS Menu Contract
int CRendererCVars::CV_r_DLSS_Status = 0;
int CRendererCVars::CV_r_DLSS_RenderWidth = 0;
int CRendererCVars::CV_r_DLSS_RenderHeight = 0;
int CRendererCVars::CV_r_DLSS_FrameGenMax = 0;
// End of Code Modification - DLSS Menu Contract
// Code Modification - DLSS Reflex and Frame Generation
int CRendererCVars::CV_r_DLSS_Reflex;
int CRendererCVars::CV_r_DLSS_ReflexFPSLimit;
int CRendererCVars::CV_r_DLSS_FG;
float CRendererCVars::CV_r_DLSS_FG_TargetFPS;
// End of Code Modification - DLSS Reflex and Frame Generation
// Code Modification - DLSS Presented Frame Rate
float CRendererCVars::CV_r_DLSS_PresentedFPS = 0.0f;
int CRendererCVars::CV_r_DLSS_FG_Preload = 0; // Code Modification - DLSS Frame Generation Preload
float CRendererCVars::CV_r_DLSS_RenderedFPS = 0.0f;
// End of Code Modification - DLSS Presented Frame Rate
int CRendererCVars::CV_r_DLSS_Editor; // Code Modification - DLSS Editor Viewports
// Code Modification - DLSS HDR Evaluate
int CRendererCVars::CV_r_DLSS_HDR;
int CRendererCVars::CV_r_DLSS_RR;
int CRendererCVars::CV_r_DLSS_TagLifecycle; // Code Modification - DLSS Performance
int CRendererCVars::CV_r_DLSS_OutputCopy;   // Code Modification - DLSS Performance
// End of Code Modification - DLSS HDR Evaluate
int CRendererCVars::s_DLSSDisplayWidth = 0;
int CRendererCVars::s_DLSSDisplayHeight = 0;
int CRendererCVars::s_DLSSRenderWidth = 0;
int CRendererCVars::s_DLSSRenderHeight = 0;
// End of Code Modification - DLSS Streamline
AllocateConstIntCVar(CRendererCVars, CV_r_AntialiasingModeDebug);
AllocateConstIntCVar(CRendererCVars, CV_r_AntialiasingModeEditor);

int CRendererCVars::CV_r_MotionVectors;
int CRendererCVars::CV_r_MotionBlur;
int CRendererCVars::CV_r_MotionBlurQuality;
int CRendererCVars::CV_r_MotionBlurGBufferVelocity;
float CRendererCVars::CV_r_MotionBlurThreshold;
int CRendererCVars::CV_r_MaxFrameLatency;
float CRendererCVars::CV_r_MotionBlurShutterSpeed;
float CRendererCVars::CV_r_MotionBlurCameraMotionScale;
float CRendererCVars::CV_r_MotionBlurMaxViewDist;

float CRendererCVars::CV_r_cloakLightScale;
float CRendererCVars::CV_r_cloakTransitionLightScale;
int CRendererCVars::CV_r_cloakFadeByDist;
float CRendererCVars::CV_r_cloakFadeLightScale;
float CRendererCVars::CV_r_cloakFadeStartDistSq;
float CRendererCVars::CV_r_cloakFadeEndDistSq;
float CRendererCVars::CV_r_cloakFadeMinValue;
int CRendererCVars::CV_r_cloakRefractionFadeByDist;
float CRendererCVars::CV_r_cloakRefractionFadeStartDistSq;
float CRendererCVars::CV_r_cloakRefractionFadeEndDistSq;
float CRendererCVars::CV_r_cloakRefractionFadeMinValue;
float CRendererCVars::CV_r_cloakMinLightValue;
float CRendererCVars::CV_r_cloakHeatScale;
int CRendererCVars::CV_r_cloakRenderInThermalVision;
float CRendererCVars::CV_r_cloakMinAmbientOutdoors;
float CRendererCVars::CV_r_cloakMinAmbientIndoors;
float CRendererCVars::CV_r_cloakSparksAlpha;
float CRendererCVars::CV_r_cloakInterferenceSparksAlpha;
float CRendererCVars::CV_r_cloakHighlightStrength;
float CRendererCVars::CV_r_armourPulseSpeedMultiplier;
float CRendererCVars::CV_r_maxSuitPulseSpeedMultiplier;

AllocateConstIntCVar(CRendererCVars, CV_r_customvisions);
// Code Modification - Anime Outline Controls
AllocateConstIntCVar(CRendererCVars, CV_r_AnimeOutline);
float CRendererCVars::CV_r_AnimeOutlineThickness;
float CRendererCVars::CV_r_AnimeOutlineOpacity;
float CRendererCVars::CV_r_AnimeOutlineModelColor;
float CRendererCVars::CV_r_AnimeOutlineModelColorBrightness;
float CRendererCVars::CV_r_AnimeOutlineModelColorSaturation;
AllocateConstIntCVar(CRendererCVars, CV_r_AnimeOutlineInternalOcclusion);
float CRendererCVars::CV_r_AnimeOutlineOcclusionThreshold;
// Code Modification - Anime Outline Edge Controls
float CRendererCVars::CV_r_AnimeOutlineInternalThickness;
float CRendererCVars::CV_r_AnimeOutlineNormalEdgeThreshold;
float CRendererCVars::CV_r_AnimeOutlineViewAngleCompensation;
// Code Modification - Anime Internal Outline Distance Fade
float CRendererCVars::CV_r_AnimeOutlineInternalFadeStart;
float CRendererCVars::CV_r_AnimeOutlineInternalFadeEnd;
float CRendererCVars::CV_r_AnimeOutlineInternalMinOpacity;
// End of Code Modification - Anime Internal Outline Distance Fade
// End of Code Modification - Anime Outline Edge Controls
// Code Modification - Anime Edge Highlight
AllocateConstIntCVar(CRendererCVars, CV_r_AnimeEdgeHighlight);
float CRendererCVars::CV_r_AnimeEdgeHighlightWidth;
float CRendererCVars::CV_r_AnimeEdgeHighlightOpacity;
float CRendererCVars::CV_r_AnimeEdgeHighlightSoftness;
float CRendererCVars::CV_r_AnimeEdgeHighlightColorR;
float CRendererCVars::CV_r_AnimeEdgeHighlightColorG;
float CRendererCVars::CV_r_AnimeEdgeHighlightColorB;
// End of Code Modification - Anime Edge Highlight
// Code Modification - Anime Sharp Received Shadows: Keep this switch separate from the
// outline controls because it changes only how Anime receives geometric Sun and
// Light Entity shadows; registering the storage here does not enable an extra render pass.
AllocateConstIntCVar(CRendererCVars, CV_r_AnimeSharpReceivedShadows);
// Code Modification - Anime Shadow Stability
float CRendererCVars::CV_r_AnimeShadowStability;
// End of Code Modification - Anime Shadow Stability
// End of Code Modification - Anime Sharp Received Shadows
// Code Modification - Anime Smooth Seams
float CRendererCVars::CV_r_AnimeOutlineSmoothSeams;
// End of Code Modification - Anime Smooth Seams
// End of Code Modification - Anime Outline Controls
AllocateConstIntCVar(CRendererCVars, CV_r_DebugLayerEffect);
AllocateConstIntCVar(CRendererCVars, CV_r_VrProjectionType);
AllocateConstIntCVar(CRendererCVars, CV_r_VrProjectionPreset);
AllocateConstIntCVar(CRendererCVars, CV_r_stereoMirrorProjection);

int CRendererCVars::CV_r_snow;
// Code Modification - Ocean Wetness
int CRendererCVars::CV_r_OceanWetness;
// End of Code Modification - Ocean Wetness
// Code Modification - Strand Hair CVars
int   CRendererCVars::CV_r_HairStrands;
int   CRendererCVars::CV_r_HairStrands_KBuffer;
int   CRendererCVars::CV_r_HairStrands_PPLLBudget;
float CRendererCVars::CV_r_HairStrands_MinPixelWidth;
int   CRendererCVars::CV_r_HairStrands_CoverageCurve;
int   CRendererCVars::CV_r_HairStrands_TipFade;
int   CRendererCVars::CV_r_HairStrands_Debug;
int   CRendererCVars::CV_r_HairStrands_TestMotion;
int   CRendererCVars::CV_r_HairStrands_Shadows;
int   CRendererCVars::CV_r_HairStrands_AO;
int   CRendererCVars::CV_r_HairStrands_Shading;
int   CRendererCVars::CV_r_HairStrands_Simulation;
int   CRendererCVars::CV_r_HairStrands_Tier;
int   CRendererCVars::CV_r_HairStrands_LOD;
int   CRendererCVars::CV_r_HairStrands_TiledRaster; // Code Modification - Strand Hair Tiled Raster
int   CRendererCVars::CV_r_HairStrands_OpaqueCull; // Code Modification - Strand Hair Opaque Cull
int   CRendererCVars::CV_r_HairStrands_Raster; // Code Modification - Strand Hair Hardware Raster
int   CRendererCVars::CV_r_HairStrands_SimulationBatch; // Code Modification - Strand Hair Simulation Single Dispatch
// Code Modification - Strand Hair Scene Lighting
int   CRendererCVars::CV_r_HairStrands_Probes;
int   CRendererCVars::CV_r_HairStrands_LocalLights;
int   CRendererCVars::CV_r_HairStrands_Fog;
// End of Code Modification - Strand Hair Scene Lighting
// End of Code Modification - Strand Hair CVars
AllocateConstIntCVar(CRendererCVars, CV_r_snow_halfres);
AllocateConstIntCVar(CRendererCVars, CV_r_snow_displacement);
AllocateConstIntCVar(CRendererCVars, CV_r_snowFlakeClusters);

int CRendererCVars::CV_r_rain;
int CRendererCVars::CV_r_rain_ignore_nearest;
float CRendererCVars::CV_r_rainamount;
float CRendererCVars::CV_r_rainDistMultiplier;
float CRendererCVars::CV_r_rainOccluderSizeTreshold;

int CRendererCVars::CV_r_SSReflections;
int CRendererCVars::CV_r_SSReflHalfRes;
int CRendererCVars::CV_r_SSReflSamples;
float CRendererCVars::CV_r_SSReflDistance;
int CRendererCVars::CV_r_ssdo;
int CRendererCVars::CV_r_ssdoHalfRes;
int CRendererCVars::CV_r_ssdoColorBleeding;
float CRendererCVars::CV_r_ssdoRadius;
float CRendererCVars::CV_r_ssdoRadiusMin;
float CRendererCVars::CV_r_ssdoRadiusMax;
float CRendererCVars::CV_r_ssdoAmountDirect;
float CRendererCVars::CV_r_ssdoAmountAmbient;
float CRendererCVars::CV_r_ssdoAmountReflection;
// Code Modification - GTDO: Keep the upstream controls alongside the native SSDO controls.
int CRendererCVars::CV_r_ssdoMethod;
int CRendererCVars::CV_r_ssdoDebug;
int CRendererCVars::CV_r_ssdoGTQuality;
int CRendererCVars::CV_r_ssdoGTRays;
int CRendererCVars::CV_r_ssdoGTPattern;
int CRendererCVars::CV_r_ssdoGTOverlap;
int CRendererCVars::CV_r_ssdoGTTemporal;
int CRendererCVars::CV_r_ssdoGTTemporalFrames;
int CRendererCVars::CV_r_ssdoCTAOStableHistory; // Code Modification - CTAO Stable History
int CRendererCVars::CV_r_ssdoGTMotionHistory; // Code Modification - Screen AO Motion History
float CRendererCVars::CV_r_ssdoDirectLightAO; // Code Modification - Screen AO Direct Light
float CRendererCVars::CV_r_ssdoGTDetail;
float CRendererCVars::CV_r_ssdoGTRadius;
float CRendererCVars::CV_r_ssdoGTMaxScreenRadius;
float CRendererCVars::CV_r_ssdoGTMinScreenRadius; // Code Modification - Screen AO Min Screen Radius
float CRendererCVars::CV_r_ssdoGTBackfaceBoost;
float CRendererCVars::CV_r_ssdoRefThickness;
int CRendererCVars::CV_r_ssdoRefFrames;
// End of Code Modification - GTDO
// Code Modification - RTAO: Controls of the ray traced ambient occlusion (r_ssdoMethod 4).
int CRendererCVars::CV_r_RTAO_Quality;
float CRendererCVars::CV_r_RTAO_Radius;
float CRendererCVars::CV_r_RTAO_FarRadius; // Code Modification - RTAO Far Field
int CRendererCVars::CV_r_RTAO_ScreenTraces;
int CRendererCVars::CV_r_RTAO_Denoiser;
int CRendererCVars::CV_r_RTAO_AdaptiveRays; // Code Modification - RTAO Adaptive Rays
int CRendererCVars::CV_r_RTAO_ScreenDetail; // Code Modification - RTAO Screen Detail
int CRendererCVars::CV_r_RTAO_NormalDetail; // Code Modification - RTAO Normal Detail
int CRendererCVars::CV_r_RTAO_FarFallback; // Code Modification - RTAO Far Fallback
float CRendererCVars::CV_r_RTAO_MaxDistance; // Code Modification - RTAO Max Distance
float CRendererCVars::CV_r_RTAO_MaxDistanceFade; // Code Modification - RTAO Max Distance
// Code Modification - RTAO Panel Controls
float CRendererCVars::CV_r_RTAO_Power;
float CRendererCVars::CV_r_RTAO_Bias;
int CRendererCVars::CV_r_RTAO_RaysPerPixel;
int CRendererCVars::CV_r_RTAO_TemporalFrames;
int CRendererCVars::CV_r_RTAO_MotionResponse; // Code Modification - RTAO Motion Response
float CRendererCVars::CV_r_RTAO_NormalDetailStrength;
float CRendererCVars::CV_r_RTAO_CombinedStrength;
// End of Code Modification - RTAO Panel Controls
int CRendererCVars::CV_r_RTAO_Backend;
int CRendererCVars::CV_r_RTAO_ReleaseOnDisable;
int CRendererCVars::CV_r_RTAO_ActiveState = -1; // Code Modification - Display Info Lighting Status
int CRendererCVars::CV_r_RTAO_Debug;
// End of Code Modification - RTAO

int CRendererCVars::CV_r_dof;
int CRendererCVars::CV_r_DofMode;
int CRendererCVars::CV_r_DofBokehQuality;

//AllocateConstIntCVar(CRendererCVars, CV_r_measureoverdraw);
AllocateConstIntCVar(CRendererCVars, CV_r_printmemoryleaks);
AllocateConstIntCVar(CRendererCVars, CV_r_releaseallresourcesonexit);

int CRendererCVars::CV_r_rc_autoinvoke;

int CRendererCVars::CV_r_Refraction;
int CRendererCVars::CV_r_sunshafts;

AllocateConstIntCVar(CRendererCVars, CV_r_SonarVision);
AllocateConstIntCVar(CRendererCVars, CV_r_ThermalVision);
float CRendererCVars::CV_r_ThermalVisionViewDistance;
AllocateConstIntCVar(CRendererCVars, CV_r_ThermalVisionViewCloakFrequencyPrimary);
AllocateConstIntCVar(CRendererCVars, CV_r_ThermalVisionViewCloakFrequencySecondary);
float CRendererCVars::CV_r_ThermalVisionViewCloakFlickerMinIntensity;
float CRendererCVars::CV_r_ThermalVisionViewCloakFlickerMaxIntensity;

AllocateConstIntCVar(CRendererCVars, CV_r_MergeShadowDrawcalls);

AllocateConstIntCVar(CRendererCVars, CV_r_PostProcessParamsBlending);
int CRendererCVars::CV_r_PostProcessReset;
int CRendererCVars::CV_r_PostProcessFilters;
AllocateConstIntCVar(CRendererCVars, CV_r_PostProcessGameFx);
float CRendererCVars::CV_r_PostprocessParamsBlendingTimeScale;
AllocateConstIntCVar(CRendererCVars, CV_r_PostProcessHUD3D);
AllocateConstIntCVar(CRendererCVars, CV_r_PostProcessHUD3DDebugView);
int CRendererCVars::CV_r_PostProcessHUD3DCache;
// Code Modification - Render Thread Query Cache: Default 0 keeps the original per-frame queries.
int CRendererCVars::CV_r_DisplayChangeCachedBufferCount = 0;
int CRendererCVars::CV_r_SvoCachedCVarLookup = 0;
// End of Code Modification - Render Thread Query Cache
float CRendererCVars::CV_r_PostProcessHUD3DShadowAmount;
float CRendererCVars::CV_r_PostProcessHUD3DGlowAmount;
AllocateConstIntCVar(CRendererCVars, CV_r_PostProcessHUD3DStencilClear);
AllocateConstIntCVar(CRendererCVars, CV_r_PostProcessNanoGlassDebugView);

int CRendererCVars::CV_r_colorRangeCompression;

int CRendererCVars::CV_r_colorgrading;
int CRendererCVars::CV_r_colorgrading_selectivecolor;
AllocateConstIntCVar(CRendererCVars, CV_r_colorgrading_levels);
AllocateConstIntCVar(CRendererCVars, CV_r_colorgrading_filters);
int CRendererCVars::CV_r_colorgrading_charts;
int CRendererCVars::CV_r_ColorgradingChartsCache;

AllocateConstIntCVar(CRendererCVars, CV_r_showdyntextures);
int CRendererCVars::CV_r_ShowDynTexturesMaxCount;

ICVar* CRendererCVars::CV_r_ShowDynTexturesFilter;
AllocateConstIntCVar(CRendererCVars, CV_r_shownormals);
AllocateConstIntCVar(CRendererCVars, CV_r_showlines);
float CRendererCVars::CV_r_normalslength;
AllocateConstIntCVar(CRendererCVars, CV_r_showtangents);
AllocateConstIntCVar(CRendererCVars, CV_r_showtimegraph);
AllocateConstIntCVar(CRendererCVars, CV_r_DebugFontRendering);
AllocateConstIntCVar(CRendererCVars, CV_profileStreaming);

ICVar* CRendererCVars::CV_r_ShaderCompilerServer;
ICVar* CRendererCVars::CV_r_ShaderCompilerFolderName;
ICVar* CRendererCVars::CV_r_ShaderCompilerFolderSuffix;
ICVar* CRendererCVars::CV_r_ShaderEmailTags;
ICVar* CRendererCVars::CV_r_ShaderEmailCCs;
int CRendererCVars::CV_r_ShaderCompilerPort;
int CRendererCVars::CV_r_ShaderCompilerDontCache;
int CRendererCVars::CV_r_flares = FLARES_DEFAULT_VAL;
int CRendererCVars::CV_r_flareHqShafts;
float CRendererCVars::CV_r_FlaresChromaShift;
int CRendererCVars::CV_r_FlaresIrisShaftMaxPolyNum;
int CRendererCVars::CV_r_FlaresEnableColorGrading;
float CRendererCVars::CV_r_FlaresTessellationRatio;

int CRendererCVars::CV_r_envcmresolution;
int CRendererCVars::CV_r_envtexresolution;
float CRendererCVars::CV_r_waterupdateFactor;
float CRendererCVars::CV_r_waterupdateDistance;
float CRendererCVars::CV_r_envtexupdateinterval;
int CRendererCVars::CV_r_waterreflections;
AllocateConstIntCVar(CRendererCVars, CV_r_waterreflections_mgpu);
AllocateConstIntCVar(CRendererCVars, CV_r_waterreflections_quality);
AllocateConstIntCVar(CRendererCVars, CV_r_waterreflections_use_min_offset);
// Code Modification - Complete Planar Reflection CVars: Storage for the dedicated reflection controls registered below.
// Code Modification - Water Reflections: Storage for the mode, SSR overlay and ray trace controls.
int CRendererCVars::CV_r_oceanreflections;
int CRendererCVars::CV_r_watervolumereflections;
int CRendererCVars::CV_r_watervolumereflections_planar_extended;
int CRendererCVars::CV_r_oceanreflections_ssr;
int CRendererCVars::CV_r_watervolumereflections_ssr;
// Code Modification - Water SSR Over Planar
int CRendererCVars::CV_r_oceanreflections_ssr_over_planar;
int CRendererCVars::CV_r_watervolumereflections_ssr_over_planar;
// End of Code Modification - Water SSR Over Planar
float CRendererCVars::CV_r_oceanreflections_ssr_distance;
int CRendererCVars::CV_r_oceanreflections_ssr_samples;
int CRendererCVars::CV_r_oceanreflections_ssr_sky; // Code Modification - Ocean SSR Sky
int CRendererCVars::CV_r_watervolumereflections_ssr_sky; // Code Modification - Water Volume SSR Sky
int CRendererCVars::CV_r_watervolumereflections_smoothness_blur; // Code Modification - Water Reflection Smoothness Blur
int CRendererCVars::CV_r_oceanreflections_ssr_depthtrace_steps;
int CRendererCVars::CV_r_oceanreflections_ssr_depthtrace_resolution;
float CRendererCVars::CV_r_oceanreflections_ssr_depthtrace_thickness;
float CRendererCVars::CV_r_oceanreflections_ssr_depthtrace_max_distance;
float CRendererCVars::CV_r_oceanreflections_rt_resolution_scale;
int CRendererCVars::CV_r_oceanreflections_rt_geometry;
int CRendererCVars::CV_r_oceanreflections_rt_shadows;
int CRendererCVars::CV_r_oceanreflections_rt_gi;
int CRendererCVars::CV_r_oceanreflections_rt_denoiser;
float CRendererCVars::CV_r_watervolumereflections_ssr_distance;
int CRendererCVars::CV_r_watervolumereflections_ssr_samples;
int CRendererCVars::CV_r_watervolumereflections_ssr_depthtrace_steps;
int CRendererCVars::CV_r_watervolumereflections_ssr_depthtrace_resolution;
float CRendererCVars::CV_r_watervolumereflections_ssr_depthtrace_thickness;
float CRendererCVars::CV_r_watervolumereflections_ssr_depthtrace_max_distance;
float CRendererCVars::CV_r_watervolumereflections_rt_resolution_scale;
int CRendererCVars::CV_r_watervolumereflections_rt_geometry;
int CRendererCVars::CV_r_watervolumereflections_rt_shadows;
int CRendererCVars::CV_r_watervolumereflections_rt_gi;
int CRendererCVars::CV_r_watervolumereflections_rt_denoiser;
// Code Modification - Water Reflections RT Shared
int CRendererCVars::CV_r_oceanreflections_rt_shared;
int CRendererCVars::CV_r_watervolumereflections_rt_shared;
// Code Modification - Water Reflections RT Hit Material
int CRendererCVars::CV_r_oceanreflections_rt_hit_material;
int CRendererCVars::CV_r_watervolumereflections_rt_hit_material;
// End of Code Modification - Water Reflections RT Hit Material
// End of Code Modification - Water Reflections RT Shared
// End of Code Modification - Water Reflections
float CRendererCVars::CV_r_watervolumeplanarreflection_resolution_scale;
int CRendererCVars::CV_r_watervolumeplanarreflection_quality;
int CRendererCVars::CV_r_watervolumeplanarreflection_update_rate;
int CRendererCVars::CV_r_watervolumeplanarreflection_update_rate_mode; // Code Modification - Planar Reflection Scheduling: Store the reuse mode.
float CRendererCVars::CV_r_watervolumeplanarreflection_update_max_camera_distance;
float CRendererCVars::CV_r_watervolumeplanarreflection_update_max_camera_angle;
float CRendererCVars::CV_r_watervolumeplanarreflection_objects_max_distance;
float CRendererCVars::CV_r_watervolumeplanarreflection_ripple_distortion;
int CRendererCVars::CV_r_watervolumeplanarreflection_clip_plane;
float CRendererCVars::CV_r_watervolumeplanarreflection_clip_plane_depth;
float CRendererCVars::CV_r_watervolumeplanarreflection_camera_offset;
int CRendererCVars::CV_r_watervolumeplanarreflection_svogi;
int CRendererCVars::CV_r_watervolumeplanarreflection_svogi_update_rate;
int CRendererCVars::CV_r_watervolumeplanarreflection_scene_probes;
int CRendererCVars::CV_r_watervolumeplanarreflection_light_entities;
int CRendererCVars::CV_r_watervolumeplanarreflection_ssdo;
int CRendererCVars::CV_r_watervolumeplanarreflection_heightmapao;
int CRendererCVars::CV_r_watervolumeplanarreflection_caustics;
int CRendererCVars::CV_r_watervolumeplanarreflection_particles;
int CRendererCVars::CV_r_watervolumeplanarreflection_volumetric_clouds;
int CRendererCVars::CV_r_watervolumeplanarreflection_volumetric_fog;
int CRendererCVars::CV_r_watervolumeplanarreflection_selection_mode;
int CRendererCVars::CV_r_watervolumeplanarreflection_debug;
float CRendererCVars::CV_r_watervolumeplanarreflection_fade_out_time;
float CRendererCVars::CV_r_watervolumeplanarreflection_fade_in_time;
float CRendererCVars::CV_r_watervolumeplanarreflection_pending_confirm_time;
float CRendererCVars::CV_r_watervolumeplanarreflection_minimum_hold_time;
float CRendererCVars::CV_r_watervolumeplanarreflection_winner_margin;
float CRendererCVars::CV_r_oceanplanarreflection_resolution_scale;
float CRendererCVars::CV_r_oceanplanarreflection_camera_offset;
int CRendererCVars::CV_r_oceanplanarreflection_quality;
int CRendererCVars::CV_r_oceanplanarreflection_update_rate;
int CRendererCVars::CV_r_oceanplanarreflection_update_rate_mode; // Code Modification - Planar Reflection Scheduling: Store the reuse mode.
float CRendererCVars::CV_r_oceanplanarreflection_update_max_camera_distance;
float CRendererCVars::CV_r_oceanplanarreflection_update_max_camera_angle;
float CRendererCVars::CV_r_oceanplanarreflection_objects_max_distance;
float CRendererCVars::CV_r_oceanplanarreflection_ripple_distortion;
int CRendererCVars::CV_r_oceanplanarreflection_debug;
int CRendererCVars::CV_r_oceanplanarreflection_svogi;
int CRendererCVars::CV_r_oceanplanarreflection_svogi_update_rate;
int CRendererCVars::CV_r_oceanplanarreflection_scene_probes;
int CRendererCVars::CV_r_oceanplanarreflection_light_entities;
int CRendererCVars::CV_r_oceanplanarreflection_ssdo;
int CRendererCVars::CV_r_oceanplanarreflection_heightmapao;
int CRendererCVars::CV_r_oceanplanarreflection_caustics;
int CRendererCVars::CV_r_oceanplanarreflection_particles;
int CRendererCVars::CV_r_oceanplanarreflection_volumetric_clouds;
int CRendererCVars::CV_r_oceanplanarreflection_volumetric_fog;
int CRendererCVars::CV_r_oceanplanarreflection_shadows;
int CRendererCVars::CV_r_oceanplanarreflection_clip_plane;
float CRendererCVars::CV_r_oceanplanarreflection_clip_plane_depth;
float CRendererCVars::CV_r_oceanplanarreflection_vegetation_view_dist_ratio;
int CRendererCVars::CV_r_planarreflection_svogi_temporal_filtering;
int CRendererCVars::CV_r_planarreflection_terrain_soft_depth;
int CRendererCVars::CV_r_planarreflection_terrain_self_shadows;
int CRendererCVars::CV_r_planarreflection_particles_multiview;
// Code Modification - Water Reflections: The water-volume shadow switch is now bound to the console directly.
int CRendererCVars::CV_r_watervolumeplanarreflection_shadows;
// End of Code Modification - Water Reflections
// Code Modification - Planar Reflection Independent Distance: Storage for the per-family distance controls.
float CRendererCVars::CV_r_oceanplanarreflection_view_dist_ratio;
float CRendererCVars::CV_r_oceanplanarreflection_max_view_distance;
int CRendererCVars::CV_r_oceanplanarreflection_objects_respect_view_dist;
float CRendererCVars::CV_r_watervolumeplanarreflection_view_dist_ratio;
float CRendererCVars::CV_r_watervolumeplanarreflection_max_view_distance;
int CRendererCVars::CV_r_watervolumeplanarreflection_objects_respect_view_dist;
float CRendererCVars::CV_r_watervolumeplanarreflection_vegetation_view_dist_ratio;
// End of Code Modification - Planar Reflection Independent Distance
// End of Code Modification - Complete Planar Reflection CVars
float CRendererCVars::CV_r_waterreflections_min_visible_pixels_update;
float CRendererCVars::CV_r_waterreflections_minvis_updatefactormul;
float CRendererCVars::CV_r_waterreflections_minvis_updatedistancemul;
int CRendererCVars::CV_r_watercaustics;
float CRendererCVars::CV_r_watercausticsdistance;
int CRendererCVars::CV_r_watercausticsdeferred;
int CRendererCVars::CV_r_watervolumecaustics;
// Code Modification - Water Wireframe Debug: Per-type toggles for the water wireframe overlay.
int CRendererCVars::CV_r_OceanWireframe;
int CRendererCVars::CV_r_WaterVolumeWireframe;
// End of Code Modification - Water Wireframe Debug
int CRendererCVars::CV_r_watervolumecausticsdensity;
float CRendererCVars::CV_r_watervolumecausticssnapfactor;
float CRendererCVars::CV_r_watervolumecausticsmaxdistance;
int CRendererCVars::CV_r_water_godrays;
float CRendererCVars::CV_r_water_godrays_distortion;
int CRendererCVars::CV_r_WaterUpdateThread;
int CRendererCVars::CV_r_texNoAnisoAlphaTest;
int CRendererCVars::CV_r_reflections;
int CRendererCVars::CV_r_reflections_quality;
float CRendererCVars::CV_r_waterreflections_offset;
AllocateConstIntCVar(CRendererCVars, CV_r_reloadshaders);
AllocateConstIntCVar(CRendererCVars, CV_r_detailtextures);
float CRendererCVars::CV_r_detaildistance;
AllocateConstIntCVar(CRendererCVars, CV_r_texbindmode);

int CRendererCVars::CV_r_nodrawnear;
float CRendererCVars::CV_r_DrawNearZRange;
float CRendererCVars::CV_r_DrawNearFarPlane;
// Code Modification - Overlay POM: Preserve directional height occlusion independently of material reflectance.
int CRendererCVars::CV_r_POMSelfShadows;
// End of Code Modification - Overlay POM
float CRendererCVars::CV_r_drawnearfov;
// Code Modification - Local Light Material Self Shadows: Static storage for the bounded local-light POM/OBM path.
int CRendererCVars::CV_r_SelfShadowsLocalLights;
// End of Code Modification - Local Light Material Self Shadows
int CRendererCVars::CV_r_DrawNearShadows;
// Code Modification - DrawNear Local Light Shadows: Static storage for the opt-in local-light nearest shadow path and its bounded map count.
int CRendererCVars::CV_r_DrawNearShadowsLocalLights;
int CRendererCVars::CV_r_DrawNearShadowsLocalLightsMax;
float CRendererCVars::CV_r_DrawNearShadowsLocalLightsResolutionScale;
// End of Code Modification - DrawNear Local Light Shadows
// Code Modification - DrawNear Shadow Bias: Storage for nearest-shadow bias and filtering CVars.
float CRendererCVars::CV_r_DrawNearShadowsConstBias;
float CRendererCVars::CV_r_DrawNearShadowsDepthTestBiasScale;
float CRendererCVars::CV_r_DrawNearShadowsSlopeBiasScale;
float CRendererCVars::CV_r_DrawNearShadowsKernelScale;
float CRendererCVars::CV_r_DrawNearShadowsBoundsScale;
// End of Code Modification - DrawNear Shadow Bias
ICVar* CRendererCVars::CV_r_excludeshader;
ICVar* CRendererCVars::CV_r_excludemesh;

float CRendererCVars::CV_r_gamma;
float CRendererCVars::CV_r_contrast;
float CRendererCVars::CV_r_brightness;

AllocateConstIntCVar(CRendererCVars, CV_r_nohwgamma);
AllocateConstIntCVar(CRendererCVars, CV_r_wireframe);
int CRendererCVars::CV_r_GetScreenShot;

AllocateConstIntCVar(CRendererCVars, CV_r_character_nodeform);

AllocateConstIntCVar(CRendererCVars, CV_r_VegetationSpritesGenDebug);
AllocateConstIntCVar(CRendererCVars, CV_r_VegetationSpritesMaxLightingUpdates);
AllocateConstIntCVar(CRendererCVars, CV_r_ZPassOnly);
AllocateConstIntCVar(CRendererCVars, CV_r_VegetationSpritesNoGen);
int CRendererCVars::CV_r_VegetationSpritesTexRes;
AllocateConstIntCVar(CRendererCVars, CV_r_VegetationSpritesGenAlways);

int CRendererCVars::CV_r_ShowVideoMemoryStats;

ICVar* CRendererCVars::CV_r_ShowTexture = NULL;
ICVar* CRendererCVars::CV_r_TexturesStreamingDebugfilter = NULL;
int CRendererCVars::CV_r_TexturesStreamingDebugMinSize;
int CRendererCVars::CV_r_TexturesStreamingDebugMinMip;
AllocateConstIntCVar(CRendererCVars, CV_r_TexturesStreamingDebugDumpIntoLog);

AllocateConstIntCVar(CRendererCVars, CV_r_ShowLightBounds);

int CRendererCVars::CV_r_ParticlesTessellation;
int CRendererCVars::CV_r_ParticlesTessellationTriSize;

float CRendererCVars::CV_r_ZFightingDepthScale;
float CRendererCVars::CV_r_ZFightingExtrude;

float CRendererCVars::CV_r_TexelsPerMeter;
float CRendererCVars::CV_r_OverdrawComplexity;
float CRendererCVars::CV_r_OverdrawComplexityBluePoint;
float CRendererCVars::CV_r_OverdrawComplexitySmoothness;
float CRendererCVars::CV_r_OverdrawComplexityCompression;

int CRendererCVars::CV_r_enableAltTab;
int CRendererCVars::CV_r_StereoFlipEyes;
int CRendererCVars::CV_r_StereoEnableMgpu;
float CRendererCVars::CV_r_stereoScaleCoefficient;
float CRendererCVars::CV_r_StereoStrength;
float CRendererCVars::CV_r_StereoEyeDist;
float CRendererCVars::CV_r_StereoScreenDist;
float CRendererCVars::CV_r_StereoNearGeoScale;
float CRendererCVars::CV_r_StereoHudScreenDist;
float CRendererCVars::CV_r_StereoGammaAdjustment;
int CRendererCVars::CV_r_ConsoleBackbufferWidth;
int CRendererCVars::CV_r_ConsoleBackbufferHeight;

int CRendererCVars::CV_r_CustomResMaxSize;
// Code Modification - Internal Render Scale: The legacy range remains the default.
int CRendererCVars::CV_r_CustomResExtendedRange;
int CRendererCVars::CV_r_CustomResWidth;
int CRendererCVars::CV_r_CustomResHeight;
int CRendererCVars::CV_r_CustomResPreview;
int CRendererCVars::CV_r_Supersampling;
int CRendererCVars::CV_r_SupersamplingFilter;

float CRendererCVars::CV_r_FogDepthTest;
#if defined(VOLUMETRIC_FOG_SHADOWS)
int CRendererCVars::CV_r_FogShadows;
int CRendererCVars::CV_r_FogShadowsMode;
#endif
int CRendererCVars::CV_r_FogShadowsWater;
// Code Modification - Water Fog Shadows: Storage for the water volume and ocean fog shadow switches.
int CRendererCVars::CV_r_WaterVolumeFogShadows;
int CRendererCVars::CV_r_OceanFogShadows;
// End of Code Modification - Water Fog Shadows
// Code Modification - Water Fog Lights: Storage for the water volume and ocean fog light switches.
int CRendererCVars::CV_r_WaterVolumeFogLights;
int CRendererCVars::CV_r_OceanFogLights;
// End of Code Modification - Water Fog Lights

int CRendererCVars::CV_r_RainDropsEffect;

AllocateConstIntCVar(CRendererCVars, CV_r_RefractionPartialResolveMode);
AllocateConstIntCVar(CRendererCVars, CV_r_RefractionPartialResolveMinimalResolveArea);
AllocateConstIntCVar(CRendererCVars, CV_r_RefractionPartialResolveMaxResolveCount);
AllocateConstIntCVar(CRendererCVars, CV_r_RefractionPartialResolvesDebug);

AllocateConstIntCVar(CRendererCVars, CV_r_HideSunInCubemaps);
AllocateConstIntCVar(CRendererCVars, CV_r_CubemapGenerationTimeout);

AllocateConstIntCVar(CRendererCVars, CV_r_ParticlesDebug);

float CRendererCVars::CV_r_FlashMatTexResQuality;

int CRendererCVars::CV_r_DynTexSourceSharedRTWidth;
int CRendererCVars::CV_r_DynTexSourceSharedRTHeight;
int CRendererCVars::CV_r_DynTexSourceUseSharedRT;

#if defined(ENABLE_RENDER_AUX_GEOM)
int CRendererCVars::CV_r_enableauxgeom;
#endif

int CRendererCVars::CV_r_ParticleVerticePoolSize;
int CRendererCVars::CV_r_ParticleMaxVerticePoolSize;
int CRendererCVars::CV_r_GeomCacheInstanceThreshold;
int CRendererCVars::CV_r_VisAreaClipLightsPerPixel;

int CRendererCVars::CV_r_VolumetricFogTexScale;
int CRendererCVars::CV_r_VolumetricFogTexDepth;
// Code Modification - Volumetric Fog Grid Pixel Cap: Off by default so the original screen-proportional grid is kept.
int CRendererCVars::CV_r_VolumetricFogGridPixelCap = 0;
// End of Code Modification - Volumetric Fog Grid Pixel Cap
float CRendererCVars::CV_r_VolumetricFogReprojectionBlendFactor;
int CRendererCVars::CV_r_VolumetricFogSample;
int CRendererCVars::CV_r_VolumetricFogShadow;
int CRendererCVars::CV_r_VolumetricFogDownscaledSunShadow;
int CRendererCVars::CV_r_VolumetricFogDownscaledSunShadowRatio;
int CRendererCVars::CV_r_VolumetricFogReprojectionMode;
float CRendererCVars::CV_r_VolumetricFogMinimumLightBulbSize;
int CRendererCVars::CV_r_VolumetricFogSunLightCorrection;

int CRendererCVars::CV_r_GpuParticles;
int CRendererCVars::CV_r_GpuParticlesGpuBoundingBox;
int CRendererCVars::CV_r_GpuPhysicsFluidDynamicsDebug;

int CRendererCVars::CV_r_VolumetricClouds;
int CRendererCVars::CV_r_VolumetricCloudsRaymarchStepNum;
int CRendererCVars::CV_r_VolumetricCloudsPipeline;
int CRendererCVars::CV_r_VolumetricCloudsStereoReprojection;
int CRendererCVars::CV_r_VolumetricCloudsTemporalReprojection;
int CRendererCVars::CV_r_VolumetricCloudsShadowResolution;
// Code Modification - Volumetric Clouds Performance CVars: Off by default so the original cloud path runs.
int CRendererCVars::CV_r_VolumetricCloudsSkipEmptyErode = 0;
int CRendererCVars::CV_r_VolumetricCloudsMergeReprojection = 0;
int CRendererCVars::CV_r_VolumetricCloudsInterleavedTrace = 0;
// End of Code Modification - Volumetric Clouds Performance CVars

Vec2 CRendererCVars::s_overscanBorders(0, 0);

int CRendererCVars::CV_d3d11_CBUpdateStats;
ICVar* CRendererCVars::CV_d3d11_forcedFeatureLevel;

#if defined(DX11_ALLOW_D3D_DEBUG_RUNTIME)
ICVar* CRendererCVars::CV_d3d11_debugMuteSeverity;
ICVar* CRendererCVars::CV_d3d11_debugMuteMsgID;
ICVar* CRendererCVars::CV_d3d11_debugBreakOnMsgID;
int CRendererCVars::CV_d3d11_debugBreakOnce;
#endif

#if defined(CRY_PLATFORM_WINDOWS)
int CRendererCVars::CV_d3d11_preventDriverThreading;
#endif

//////////////////////////////////////////////////////////////////////////
// On CVar change callbacks
//////////////////////////////////////////////////////////////////////////
const char* resourceName[] = {
	"UNKNOWN",
	"Surfaces",
	"Volumes",
	"Textures",
	"Volume Textures",
	"Cube Textures",
	"Vertex Buffers",
	"Index Buffers"
};

// Code Modification - Water Reflections: Console report of the mode, the resolved SSR overlay and the
// quality values written by sys_spec_Water, so a menu or a tester can verify what the renderer uses.
static const char* GetWaterReflectionModeName(const int mode)
{
	switch (mode)
	{
	case CRendererCVars::eWaterReflectionMode_Planar:   return "Planar";
	case CRendererCVars::eWaterReflectionMode_RayTrace: return "Ray Trace";
	default:                                            return "Cubemap + SSR";
	}
}

static const char* GetWaterReflectionSSRName(const int ssr)
{
	switch (ssr)
	{
	case 1:  return "Simple SSR";
	case 2:  return "Depth Trace SSR";
	default: return "Off";
	}
}

bool CRendererCVars::IsOceanPlanarSkyOnly()       { return clamp_tpl(CV_r_oceanplanarreflection_quality, 0, 2) == 0; }
bool CRendererCVars::IsWaterVolumePlanarSkyOnly() { return clamp_tpl(CV_r_watervolumeplanarreflection_quality, 0, 2) == 0; }

static void PrintOceanReflectionsInfo(IConsoleCmdArgs* /*pArgs*/)
{
	const int mode = CRendererCVars::GetOceanReflectionMode();
	const int ssr = CRendererCVars::GetOceanReflectionSSR();
	CryLogAlways("Ocean reflections: mode %d (%s), SSR %d -> %d (%s)", mode, GetWaterReflectionModeName(mode),
	             CRendererCVars::CV_r_oceanreflections_ssr, ssr, GetWaterReflectionSSRName(ssr));
	CryLogAlways("  SSR: Distance=%.3f Samples=%d DepthTrace Steps=%d Resolution=%d Thickness=%.3f MaxDistance=%.1f",
	             CRendererCVars::CV_r_oceanreflections_ssr_distance, CRendererCVars::CV_r_oceanreflections_ssr_samples,
	             CRendererCVars::CV_r_oceanreflections_ssr_depthtrace_steps, CRendererCVars::CV_r_oceanreflections_ssr_depthtrace_resolution,
	             CRendererCVars::CV_r_oceanreflections_ssr_depthtrace_thickness, CRendererCVars::CV_r_oceanreflections_ssr_depthtrace_max_distance);
	CryLogAlways("  Planar: ResolutionScale=%.3f UpdateRate=%d Geometry=%d Shadows=%d GI=%d GIUpdateRate=%d",
	             CRendererCVars::CV_r_oceanplanarreflection_resolution_scale, CRendererCVars::CV_r_oceanplanarreflection_update_rate,
	             CRendererCVars::CV_r_oceanplanarreflection_quality, CRendererCVars::CV_r_oceanplanarreflection_shadows,
	             CRendererCVars::CV_r_oceanplanarreflection_svogi, CRendererCVars::CV_r_oceanplanarreflection_svogi_update_rate);
	CryLogAlways("  Planar: SSDO=%d HeightMapAO=%d Caustics=%d Particles=%d VolumetricFog=%d VolumetricClouds=%d",
	             CRendererCVars::CV_r_oceanplanarreflection_ssdo, CRendererCVars::CV_r_oceanplanarreflection_heightmapao,
	             CRendererCVars::CV_r_oceanplanarreflection_caustics, CRendererCVars::CV_r_oceanplanarreflection_particles,
	             CRendererCVars::CV_r_oceanplanarreflection_volumetric_fog, CRendererCVars::CV_r_oceanplanarreflection_volumetric_clouds);
	// Code Modification - Water Reflections RT Shared: Shared added to the report.
	CryLogAlways("  Ray Trace: ResolutionScale=%.3f Geometry=%d Shadows=%d GI=%d Denoiser=%d Shared=%d HitMaterial=%d",
	             CRendererCVars::CV_r_oceanreflections_rt_resolution_scale, CRendererCVars::CV_r_oceanreflections_rt_geometry,
	             CRendererCVars::CV_r_oceanreflections_rt_shadows, CRendererCVars::CV_r_oceanreflections_rt_gi,
	             CRendererCVars::CV_r_oceanreflections_rt_denoiser, CRendererCVars::CV_r_oceanreflections_rt_shared,
	             CRendererCVars::CV_r_oceanreflections_rt_hit_material); // Code Modification - Water Reflections RT Hit Material
	// End of Code Modification - Water Reflections RT Shared
	CryLogAlways("  Distance (never changed by graphics levels): ObjectsMaxDistance=%.1f VegetationViewDistRatio=%.2f ViewDistRatio=%.3f MaxViewDistance=%.1f ObjectsRespectViewDist=%d",
	             CRendererCVars::CV_r_oceanplanarreflection_objects_max_distance,
	             CRendererCVars::CV_r_oceanplanarreflection_vegetation_view_dist_ratio,
	             CRendererCVars::CV_r_oceanplanarreflection_view_dist_ratio,
	             CRendererCVars::CV_r_oceanplanarreflection_max_view_distance,
	             CRendererCVars::CV_r_oceanplanarreflection_objects_respect_view_dist);
}

static void PrintWaterVolumeReflectionsInfo(IConsoleCmdArgs* /*pArgs*/)
{
	const int mode = CRendererCVars::GetWaterVolumeReflectionMode();
	const int ssr = CRendererCVars::GetWaterVolumeReflectionSSR();
	CryLogAlways("Water-volume reflections: mode %d (%s), Planar_Extended=%d, SSR %d -> %d (%s, only materials with real-time reflection)",
	             mode, GetWaterReflectionModeName(mode), CRendererCVars::CV_r_watervolumereflections_planar_extended,
	             CRendererCVars::CV_r_watervolumereflections_ssr, ssr, GetWaterReflectionSSRName(ssr));
	CryLogAlways("  SSR: Distance=%.3f Samples=%d DepthTrace Steps=%d Resolution=%d Thickness=%.3f MaxDistance=%.1f",
	             CRendererCVars::CV_r_watervolumereflections_ssr_distance, CRendererCVars::CV_r_watervolumereflections_ssr_samples,
	             CRendererCVars::CV_r_watervolumereflections_ssr_depthtrace_steps, CRendererCVars::CV_r_watervolumereflections_ssr_depthtrace_resolution,
	             CRendererCVars::CV_r_watervolumereflections_ssr_depthtrace_thickness, CRendererCVars::CV_r_watervolumereflections_ssr_depthtrace_max_distance);
	CryLogAlways("  Planar: ResolutionScale=%.3f UpdateRate=%d Geometry=%d Shadows=%d GI=%d GIUpdateRate=%d",
	             CRendererCVars::CV_r_watervolumeplanarreflection_resolution_scale, CRendererCVars::CV_r_watervolumeplanarreflection_update_rate,
	             CRendererCVars::CV_r_watervolumeplanarreflection_quality, CRendererCVars::CV_r_watervolumeplanarreflection_shadows,
	             CRendererCVars::CV_r_watervolumeplanarreflection_svogi, CRendererCVars::CV_r_watervolumeplanarreflection_svogi_update_rate);
	CryLogAlways("  Planar: SSDO=%d HeightMapAO=%d Caustics=%d Particles=%d VolumetricFog=%d VolumetricClouds=%d",
	             CRendererCVars::CV_r_watervolumeplanarreflection_ssdo, CRendererCVars::CV_r_watervolumeplanarreflection_heightmapao,
	             CRendererCVars::CV_r_watervolumeplanarreflection_caustics, CRendererCVars::CV_r_watervolumeplanarreflection_particles,
	             CRendererCVars::CV_r_watervolumeplanarreflection_volumetric_fog, CRendererCVars::CV_r_watervolumeplanarreflection_volumetric_clouds);
	// Code Modification - Water Reflections RT Shared: Shared added to the report.
	CryLogAlways("  Ray Trace: ResolutionScale=%.3f Geometry=%d Shadows=%d GI=%d Denoiser=%d Shared=%d HitMaterial=%d",
	             CRendererCVars::CV_r_watervolumereflections_rt_resolution_scale, CRendererCVars::CV_r_watervolumereflections_rt_geometry,
	             CRendererCVars::CV_r_watervolumereflections_rt_shadows, CRendererCVars::CV_r_watervolumereflections_rt_gi,
	             CRendererCVars::CV_r_watervolumereflections_rt_denoiser, CRendererCVars::CV_r_watervolumereflections_rt_shared,
	             CRendererCVars::CV_r_watervolumereflections_rt_hit_material); // Code Modification - Water Reflections RT Hit Material
	// End of Code Modification - Water Reflections RT Shared
	CryLogAlways("  Distance (never changed by graphics levels): ObjectsMaxDistance=%.1f VegetationViewDistRatio=%.2f ViewDistRatio=%.3f MaxViewDistance=%.1f ObjectsRespectViewDist=%d",
	             CRendererCVars::CV_r_watervolumeplanarreflection_objects_max_distance,
	             CRendererCVars::CV_r_watervolumeplanarreflection_vegetation_view_dist_ratio,
	             CRendererCVars::CV_r_watervolumeplanarreflection_view_dist_ratio,
	             CRendererCVars::CV_r_watervolumeplanarreflection_max_view_distance,
	             CRendererCVars::CV_r_watervolumeplanarreflection_objects_respect_view_dist);
}
// End of Code Modification - Water Reflections

#if (CRY_RENDERER_DIRECT3D >= 120)
static void OnChange_CV_D3D12HardwareComputeQueue(ICVar* /*pCVar*/)
{
	gcpRendD3D->FlushRTCommands(true, true, true);

	reinterpret_cast<CCryDX12Device*>(gcpRendD3D->GetDevice())->FlushAndWaitForGPU();
	reinterpret_cast<CCryDX12DeviceContext*>(gcpRendD3D->GetDeviceContext())->RecreateCommandListPool(CMDQUEUE_COMPUTE);
}

static void OnChange_CV_D3D12HardwareCopyQueue(ICVar* /*pCVar*/)
{
	gcpRendD3D->FlushRTCommands(true, true, true);

	reinterpret_cast<CCryDX12Device*>(gcpRendD3D->GetDevice())->FlushAndWaitForGPU();
	reinterpret_cast<CCryDX12DeviceContext*>(gcpRendD3D->GetDeviceContext())->RecreateCommandListPool(CMDQUEUE_COPY);
}
#endif

#if defined(DX11_ALLOW_D3D_DEBUG_RUNTIME)
static void OnChange_CV_d3d11_debugMuteMsgID(ICVar* /*pCVar*/)
{
	gcpRendD3D->m_bUpdateD3DDebug = true;
}
#endif

static void OnChange_CV_r_ShadowsLocalLightsLinearizeDepth(ICVar* pCVar)
{
	if (!pCVar)
		return;

	gEnv->p3DEngine->ReleasePermanentObjectsRenderResources();
}

static void OnChange_CV_r_HDRTexFormat(ICVar* pCVar)
{
	if (!pCVar)
		return;

	gEnv->p3DEngine->ReleasePermanentObjectsRenderResources();
}

static void OnChange_CV_r_ShaderTarget(ICVar* pCVar)
{
	if (!pCVar)
		return;

	std::string r_driverStr = gEnv->pConsole->GetCVar("r_driver")->GetString();
	std::string shaderTargetStr(pCVar->GetString());
	auto toUpperLamda = [](unsigned char c) -> unsigned char { return std::toupper(c); };
	std::transform(shaderTargetStr.begin(), shaderTargetStr.end(), shaderTargetStr.begin(), toUpperLamda);
	std::transform(r_driverStr.begin(), r_driverStr.end(), r_driverStr.begin(), toUpperLamda);

#if CRY_PLATFORM_ANDROID || CRY_PLATFORM_LINUX || CRY_PLATFORM_APPLE
	if (strcmp(pCVar->GetString(), STR_VULKAN_SHADER_TARGET))
	{
		pCVar->Set(STR_VULKAN_SHADER_TARGET);
		return;
	}
#elif CRY_PLATFORM_DURANGO
	if (strcmp(pCVar->GetString(), STR_DURANGO_SHADER_TARGET))
	{
		pCVar->Set(STR_DURANGO_SHADER_TARGET);
		return;
	}
#elif CRY_PLATFORM_ORBIS
	if (strcmp(pCVar->GetString(), STR_ORBIS_SHADER_TARGET))
	{
		pCVar->Set(STR_ORBIS_SHADER_TARGET);
		return;
	}
#elif CRY_PLATFORM_WINDOWS
	// Keep the shader target value
#else
	if (strcmp(pCVar->GetString(), STR_VULKAN_SHADER_TARGET))
	{
		pCVar->Set(STR_VULKAN_SHADER_TARGET);
		return;
	}
#endif

	if (shaderTargetStr == "")
	{
		// These are the shader-target defaults. DX12 (either or not Durango) can choose more
		if (r_driverStr == STR_GNM_RENDERER)
			CRenderer::ShaderTargetFlag = SF_ORBIS;
#if CRY_PLATFORM_DURANGO
		else if (r_driverStr == STR_DX11_RENDERER)
			CRenderer::ShaderTargetFlag = SF_DURANGO;
		else if (r_driverStr == STR_DX12_RENDERER)
			CRenderer::ShaderTargetFlag = SF_DURANGO;
#else
		else if (r_driverStr == STR_DX11_RENDERER)
			CRenderer::ShaderTargetFlag = SF_D3D11;
		else if (r_driverStr == STR_DX12_RENDERER)
			CRenderer::ShaderTargetFlag = SF_D3D11;
#endif
		else if (r_driverStr == STR_VK_RENDERER)
			CRenderer::ShaderTargetFlag = SF_VULKAN;
	}
	else if (shaderTargetStr == STR_ORBIS_SHADER_TARGET)
	{
		CRenderer::ShaderTargetFlag = SF_ORBIS;

#if CRY_PLATFORM_ORBIS
		if (r_driverStr != STR_GNM_RENDERER)
#elif CRY_PLATFORM_WINDOWS // needed for shader-cache gen
		if (r_driverStr != STR_DX11_RENDERER)
#endif
		{
			CryFatalError("r_driver MUST support shader target flag.");
		}
	}
	else if (shaderTargetStr == STR_DURANGO_SHADER_TARGET)
	{
		CRenderer::ShaderTargetFlag = SF_DURANGO;
		if (r_driverStr != STR_DX11_RENDERER && r_driverStr != STR_DX12_RENDERER)
			CryFatalError("r_driver MUST support shader target flag.");
	}
	else if (shaderTargetStr == STR_D3D11_SHADER_TARGET)
	{
		CRenderer::ShaderTargetFlag = SF_D3D11;
		if (r_driverStr != STR_DX11_RENDERER && r_driverStr != STR_DX12_RENDERER)
			CryFatalError("r_driver MUST support shader target flag.");
	}
	else if (shaderTargetStr == STR_D3D12_SHADER_TARGET)
	{
		CRenderer::ShaderTargetFlag = SF_D3D12;
		if (r_driverStr != STR_DX12_RENDERER)
			CryFatalError("r_driver MUST support shader target flag.");
	}
	else if (shaderTargetStr == STR_VULKAN_SHADER_TARGET)
	{
		CRenderer::ShaderTargetFlag = SF_VULKAN;
		if (r_driverStr != STR_VK_RENDERER)
			CryFatalError("r_driver MUST support shader target flag.");
	}
	else
	{
		CryFatalError("Using %s as a shader target string is not allowed. Available valid options are %s/%s/%s/%s/%s/%s/%s", 
		              shaderTargetStr.c_str(),
		              STR_ORBIS_SHADER_TARGET, 
		              STR_DURANGO_SHADER_TARGET,
		              STR_D3D11_SHADER_TARGET,
		              STR_D3D12_SHADER_TARGET,
		              STR_VULKAN_SHADER_TARGET);
	}
}

static void OnChange_CV_r_Monitor(ICVar* pCVar)
{
	if (!pCVar)
		return;

	if (gRenDev->m_pRT && !gRenDev->m_pRT->IsRenderThread())
		gRenDev->m_pRT->FlushAndWait();

	gRenDev->SetGammaDelta(gRenDev->m_fDeltaGamma);
}

static void OnChange_CV_r_PostProcess(ICVar* pCVar)
{
	if (!pCVar)
		return;

	if (gRenDev->m_pRT && !gRenDev->m_pRT->IsRenderThread())
		gRenDev->m_pRT->FlushAndWait();

	gRenDev->CV_r_PostProcess = pCVar->GetIVal();
}

// Track all AA conditions/dependencies in one place. Set corresponding cvars.
static void OnChange_CV_r_AntialiasingMode(ICVar* pCVar)
{
	if (!pCVar)
		return;

	if (gRenDev->m_pRT && !gRenDev->m_pRT->IsRenderThread())
		gRenDev->m_pRT->FlushAndWait();

	gRenDev->CV_r_AntialiasingMode = pCVar->GetIVal();

	int32 nVal = gRenDev->CV_r_AntialiasingMode;
	nVal = min(eAT_AAMODES_COUNT - 1, nVal);
	pCVar->Set(nVal);
	gRenDev->CV_r_AntialiasingMode = nVal;
}

static void OnChange_CV_r_ShadersAllowCompiliation(ICVar* pCVar)
{
	// disable async activation. Can be a problem though if some shader cache files were opened async/streamed
	// before this.
	CRenderer::CV_r_shadersasyncactivation = 0;
	CryWarning(VALIDATOR_MODULE_RENDERER, VALIDATOR_ERROR, "Changing r_ShadersAllowCompilation at runtime can cause problems. Please set it in your system.cfg or user.cfg instead.");
}

static void OnChange_CV_r_MaxFrameLatency(ICVar* pCVar)
{
	int clampedLatency = clamp_tpl(pCVar->GetIVal(), 1, MAX_FRAME_LATENCY);
	pCVar->Set(clampedLatency);
}

static void OnChange_CV_r_FlaresTessellationRatio(ICVar* pCVar)
{
	gEnv->pOpticsManager->Invalidate();
}

static void GetLogVBuffersStatic(ICVar* pCVar)
{
	gRenDev->GetLogVBuffers();
}

static void OnChangeShadowJitteringCVar(ICVar* pCVar)
{
	gRenDev->SetShadowJittering(pCVar->GetFVal());
}

void CRendererCVars::OnChange_CachedShadows(ICVar* pCVar)
{
	if (pCVar)
	{
		const char* pName = pCVar->GetName();
		if (pName && !strcmp(pName, "r_ShadowsCacheResolutions"))
		{
			StaticArray<int, MAX_GSM_LODS_NUM> nResolutions = gRenDev->GetCachedShadowsResolution();

			// parse shadow resolutions from cvar
			{
				int nCurPos = 0;
				int nCurRes = 0;

				string strResolutions = pCVar->GetString();
				string strCurRes = strResolutions.Tokenize(" ,;-\t", nCurPos);
				if (!strCurRes.empty())
				{
					nResolutions.fill(0);

					while (!strCurRes.empty())
					{
						int nRes = atoi(strCurRes.c_str());
						nResolutions[nCurRes] = clamp_tpl(nRes, 0, 16384);

						strCurRes = strResolutions.Tokenize(" ,;-\t", nCurPos);
						++nCurRes;
					}

					gRenDev->SetCachedShadowsResolution(nResolutions);
				}
			}
		}
	}

	if (gEnv->p3DEngine)  // 3DEngine not initialized during ShaderCacheGen
	{
		gEnv->p3DEngine->SetShadowsGSMCache(true);
		gEnv->p3DEngine->SetRecomputeCachedShadows(ShadowMapFrustum::ShadowCacheData::eFullUpdate);
		gEnv->p3DEngine->InvalidateShadowCacheData();
	}

	if (auto* pUpdateMasks = gRenDev->GetShadowCacheUdapteMasks())
	{
		pUpdateMasks->nUpdateMaskRT = 0;
		pUpdateMasks->nUpdateMaskMT = 0;
	}
}

void CRendererCVars::OnChange_GeomInstancingThreshold(ICVar* pVar)
{
	// get user value
	CRenderer::m_iGeomInstancingThreshold = CRendererCVars::CV_r_geominstancingthreshold;

	// auto
	if (CRenderer::m_iGeomInstancingThreshold < 0)
	{
		int nGPU = gRenDev->GetFeatures() & RFT_HW_MASK;

		if (nGPU == RFT_HW_ATI)
			CRenderer::m_iGeomInstancingThreshold = 2;        // seems to help in performance on all cards
		else if (nGPU == RFT_HW_NVIDIA)
			CRenderer::m_iGeomInstancingThreshold = 8;          //
		else
			CRenderer::m_iGeomInstancingThreshold = 7;          // might be a good start - can be tweaked further
	}

	iLog->Log(" Used GeomInstancingThreshold is %d", CRenderer::m_iGeomInstancingThreshold);
}
void CRendererCVars::Cmd_ShowRenderTarget(IConsoleCmdArgs* pArgs)
{
	if (gcpRendD3D)
	{
		CRY_ASSERT(pArgs);

		SDebugRenderTargetInfo info;
		info.wasTriggered = true;
		const int argCount = pArgs->GetArgCount();

		for (int i = 0; i < argCount; ++i)
		{
			info.args.push_back(pArgs->GetArg(i));
		}

		gcpRendD3D->SetDebugRenderTargetInfo(info);
	}
}

static void cmd_OverscanBorders(IConsoleCmdArgs* pParams)
{
	int argCount = pParams->GetArgCount();

	if (argCount > 1)
	{
		CRenderer::s_overscanBorders.x = clamp_tpl((float)atof(pParams->GetArg(1)), 0.0f, 25.0f) * 0.01f;

		if (argCount > 2)
		{
			CRenderer::s_overscanBorders.y = clamp_tpl((float)atof(pParams->GetArg(2)), 0.0f, 25.0f) * 0.01f;
		}
		else
		{
			CRenderer::s_overscanBorders.y = CRenderer::s_overscanBorders.x;
		}
	}
	else
	{
		gEnv->pLog->LogWithType(ILog::eInputResponse, "Overscan Borders: Left/Right %G %% , Top/Bottom %G %%",
		                        CRenderer::s_overscanBorders.x * 100.0f, CRenderer::s_overscanBorders.y * 100.0f);
	}
}

static void OnChange_r_OverscanBorderScale(ICVar* pCVar)
{
	const float maxOverscanBorderScale = 0.5f;
	CRenderer::s_overscanBorders.x = clamp_tpl(CRenderer::s_overscanBorders.x, 0.0f, maxOverscanBorderScale);
	CRenderer::s_overscanBorders.y = clamp_tpl(CRenderer::s_overscanBorders.y, 0.0f, maxOverscanBorderScale);
}

/// Used by console auto completion.
struct STextureNameAutoComplete : public IConsoleArgumentAutoComplete
{
	virtual int GetCount() const
	{
		SResourceContainer* pRC = CBaseResource::GetResourcesForClass(CTexture::mfGetClassName());
		if (!pRC)
			return 0;
		return pRC->m_RMap.size();
	}
	virtual const char* GetValue(int nIndex) const
	{
		SResourceContainer* pRC = CBaseResource::GetResourcesForClass(CTexture::mfGetClassName());
		if (!pRC || pRC->m_RMap.empty())
			return "";
		nIndex %= pRC->m_RMap.size();
		ResourcesMap::const_iterator it = pRC->m_RMap.begin();
		std::advance(it, nIndex);
		CTexture* pTex = (CTexture*)it->second;
		if (pTex)
			return pTex->GetSourceName();
		return "";
	}
} g_TextureNameAutoComplete;

//////////////////////////////////////////////////////////////////////

#if CRY_PLATFORM_DESKTOP

static void ShadersPrecacheList(IConsoleCmdArgs* Cmd)
{
	gRenDev->m_cEF.mfPrecacheShaders(false);
}
static void ShadersStatsList(IConsoleCmdArgs* Cmd)
{
	gRenDev->m_cEF.mfPrecacheShaders(true);
}

#endif

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////
void CRendererCVars::InitCVars()
{
	REGISTER_CVAR3("r_GraphicsPipeline", CV_r_GraphicsPipeline, 3, VF_NULL,
	               "Toggles new optimized graphics pipeline\n"
	               "  0: Use legacy graphics pipeline\n"
	               "  1: Use new graphics pipeline with objects compiled on the fly\n"
	               "  2: Use new graphics pipeline with permanent render objects");

	DefineConstIntCVar3("r_GraphicsPipelineMobile", CV_r_GraphicsPipelineMobile, GRAPHICS_PIPELINE_MOBILE_DEFAULT_VAL, VF_CHEAT,
	                    "Run limited pipeline specifically optimized for mobile devices.\n"
	                    "  1: Using compressed micro GBuffer\n"
	                    "  2: Using standard GBuffer");

	REGISTER_CVAR3("r_GraphicsPipelinePassScheduler", CV_r_GraphicsPipelinePassScheduler, 0, VF_NULL,
	               "Toggles render pass scheduler that submits passes in a deferred way, allowing improved multithreading and barrier scheduling.");

	CV_r_ShaderTarget = REGISTER_STRING_CB("r_ShaderTarget", "", VF_DUMPTODISK,
	                                       "Shader cache generation only CVar."
	                                       "Sets the shader generation target ( Orbis/Durango/D3D11/D3D12/Vulkan ).\n"
	                                       "Specify in system.cfg like this: r_ShaderTarget = \"D3D11\"", OnChange_CV_r_ShaderTarget);
		OnChange_CV_r_ShaderTarget(CV_r_ShaderTarget);

#if CRY_RENDERER_VULKAN
	CV_r_VkShaderCompiler = REGISTER_STRING("r_VkShaderCompiler", "DXC", VF_DUMPTODISK,
	                                        "Vulkan renderer only CVar."
	                                        "Sets the HLSL to SPIRV compiler to use for local/remote shader comilation ( HLSLCC/DXC/GLSLANG ).\n"
	                                        "Specify in system.cfg like this: r_VkShaderCompiler = \"DXC\"");
#endif

	REGISTER_CVAR3("r_DeferredShadingTiled", CV_r_DeferredShadingTiled, 3, VF_DUMPTODISK,
	               "Toggles tile based shading.\n"
	               "0 - Off"
	               "1 - Tiled forward shading for transparent objects\n"
	               "2 - Tiled deferred and forward shading\n"
	               "3 - Tiled deferred and forward shading using volume rasterization for light list generation\n"
	               "4 - Tiled forward shading for opaque and transparent objects (using volume rasterization)\n");

	REGISTER_CVAR3("r_DeferredShadingTiledDebug", CV_r_DeferredShadingTiledDebug, 0, VF_DUMPTODISK,
	               "1 - Display debug info\n"
	               "2 - Light coverage visualization\n");

	REGISTER_CVAR3("r_DeferredShadingTiledHairQuality", CV_r_DeferredShadingTiledHairQuality, 2, VF_DUMPTODISK,
	               "Tiled shading hair quality\n"
	               "0 - Regular forward shading\n"
	               "1 - Tiled shading on selected assets and more accurate probe blending\n"
	               "2 - Full tiled shading with high quality shadow filter\n");

	REGISTER_CVAR3("r_DeferredShadingSSS", CV_r_DeferredShadingSSS, DEF_SHAD_SSS_DEFAULT_VAL, VF_DUMPTODISK,
	               "Toggles deferred subsurface scattering (requires full deferred shading)");

	// Code Modification - Frame Cost Reduction: Each switch removes GPU work whose result is never visible; the image is the
	// same with 0 and 1. 0 keeps the original path and runs none of the new code.
	REGISTER_CVAR3("r_HDRHistoryFromToneMap", CV_r_HDRHistoryFromToneMap, 0, VF_NULL,
	               "The tone map pass also writes last frame's HDR copy,\n"
	               "removing a separate full screen copy pass.\n"
	               "Same image. Only frames without falling snow,\n"
	               "DOF or motion blur.\n"
	               "0 = off (original), 1 = on");
	REGISTER_CVAR3("r_D3D12SmallCopiesOnGraphicsQueue", CV_r_D3D12SmallCopiesOnGraphicsQueue, 0, VF_NULL,
	               "DX12: copies to or from the CPU of 256 KB or less\n"
	               "(water sim, depth readback) stay on the graphics queue\n"
	               "instead of waiting behind streaming on the copy queue.\n"
	               "Same image. 0 = off (original), 1 = on");
	REGISTER_CVAR3("r_HeightMapAOSkipWithoutSSDO", CV_r_HeightMapAOSkipWithoutSSDO, 0, VF_NULL,
	               "Height map AO skips its screen mask and blur while\n"
	               "r_ssdo is 0; only SSDO reads them.\n"
	               "Same image. 0 = off (original), 1 = on");
	REGISTER_CVAR3("r_ProfilerShowCopyPasses", CV_r_ProfilerShowCopyPasses, 0, VF_NULL,
	               "Pass timing log and profiler also list copy, depth\n"
	               "linearize/downsample and blur passes, hidden by default.\n"
	               "Measurement only. 0 = off (original), 1 = on");
	REGISTER_CVAR3("r_GIGatherSkipCoveredField", CV_r_GIGatherSkipCoveredField, 0, VF_NULL,
	               "Screen Probe Gather: pixels fully lit by the screen\n"
	               "probes skip the world probe field lookup, which has\n"
	               "zero weight there. Same image.\n"
	               "0 = off (original), 1 = on");
	REGISTER_CVAR3("r_GIGatherProfileBound", CV_r_GIGatherProfileBound, 0, VF_NULL,
	               "Probe GI gather: a small tile pass stores the\n"
	               "brightest nearby probe, so pixels that cannot be\n"
	               "thin profile outliers skip the 16 tile search.\n"
	               "Same image. 0 = off (original), 1 = on");
	REGISTER_CVAR3("r_RTReflectionsGlossySkipRoughBlur", CV_r_RTReflectionsGlossySkipRoughBlur, 0, VF_NULL,
	               "RT reflections with glossy blur skip the two rough\n"
	               "blur passes, which only copy every pixel there.\n"
	               "Same image. 0 = off (original), 1 = on");
	REGISTER_CVAR3("r_GIScreenProbeTileScale", CV_r_GIScreenProbeTileScale, 0, VF_NULL,
	               "Screen Probe Gather at full resolution above 1440p\n"
	               "uses 24 pixel probe tiles, so 4K traces as many\n"
	               "probes as 1080p. Similar look, thin detail softer.\n"
	               "0 = off (original), 1 = on");
	REGISTER_CVAR3("r_GISunVisibilityFromShadowMap", CV_r_GISunVisibilityFromShadowMap, 0, VF_NULL,
	               "Screen Probe Gather ray hits read sun\n"
	               "visibility from the sun shadow maps instead\n"
	               "of tracing a BVH shadow ray. Similar look.\n"
	               "0 = off (original), 1 = on");
	REGISTER_CVAR3("r_GIGatherSkipFullResCopy", CV_r_GIGatherSkipFullResCopy, 0, VF_NULL,
	               "Screen Probe Gather at full resolution skips\n"
	               "the RGBA32F copy of the gather result.\n"
	               "Same image.\n"
	               "0 = off (original), 1 = on");
	// Code Modification - Probe GI Half Gather Output: The gather result is requantized to RGBA16F by the temporal history and
	// the GI output, so storing it in RGBA16F halves its full-resolution write and read without reaching the image.
	REGISTER_CVAR3("r_GIGatherHalfOutput", CV_r_GIGatherHalfOutput, 0, VF_NULL,
	               "With r_GIGatherSkipFullResCopy 1 the probe\n"
	               "gather writes RGBA16F instead of RGBA32F.\n"
	               "Same image.\n"
	               "0 = off (original), 1 = on");
	// End of Code Modification - Probe GI Half Gather Output
	// Code Modification - Probe GI Wide BVH: Probe GI rays walk the four-wide node copy, about half the dependent node reads.
	REGISTER_CVAR3("r_GIProbeWideBvh", CV_r_GIProbeWideBvh, 0, VF_NULL,
	               "Probe GI rays, shadow rays included, walk the\n"
	               "four-wide BVH copy, uploaded also without\n"
	               "RT reflections. Same image, more BVH memory.\n"
	               "0 = off (original), 1 = on");
	// End of Code Modification - Probe GI Wide BVH
	// Code Modification - Probe GI Compose In Temporal: With a full-resolution gather the compose pass only re-reads what the
	// temporal pass already holds, so the temporal pass also writes the GI output and the compose pass is skipped.
	REGISTER_CVAR3("r_GIComposeInTemporal", CV_r_GIComposeInTemporal, 0, VF_NULL,
	               "Probe GI with a full-resolution gather writes\n"
	               "the GI output in the temporal pass and skips\n"
	               "the separate compose pass. Same image.\n"
	               "0 = off (original), 1 = on");
	// End of Code Modification - Probe GI Compose In Temporal
	// Code Modification - Field Trace Ray Groups: The field trace runs each probe ray in its own thread so no thread
	// traces three rays in a row with the last pass a quarter occupied.
	REGISTER_CVAR3("r_GIFieldTraceRayGroups", CV_r_GIFieldTraceRayGroups, 0, VF_NULL,
	               "Probe GI field trace runs one ray per thread\n"
	               "in several groups per probe, instead of a\n"
	               "few rays in a row per thread. Same image.\n"
	               "0 = off (original), 1 = on");
	// End of Code Modification - Field Trace Ray Groups
	REGISTER_CVAR3("r_ssdoGTHalfRes", CV_r_ssdoGTHalfRes, 0, VF_NULL,
	               "GT-SSDO samples at half resolution and\n"
	               "upsamples by depth in the temporal pass.\n"
	               "Similar look.\n"
	               "0 = off (original), 1 = on");
	REGISTER_CVAR3("r_MotionBlurStaticTileSkip", CV_r_MotionBlurStaticTileSkip, 0, VF_NULL,
	               "Motion blur skips tiles without motion.\n"
	               "Same image.\n"
	               "0 = off (original), 1 = on");
	REGISTER_CVAR3("r_DofCompositeBlend", CV_r_DofCompositeBlend, 0, VF_NULL,
	               "Depth of field composites with blending\n"
	               "instead of copying the full scene first.\n"
	               "Same image.\n"
	               "0 = off (original), 1 = on");
	REGISTER_CVAR3("r_WaterReflectionSkipSceneCopy", CV_r_WaterReflectionSkipSceneCopy, 0, VF_NULL,
	               "Water reflection skips an unread copy of\n"
	               "the scene to half resolution. Same image.\n"
	               "0 = off (original), 1 = on");
	// End of Code Modification - Frame Cost Reduction

	REGISTER_CVAR3("r_DeferredShadingFilterGBuffer", CV_r_DeferredShadingFilterGBuffer, 0, VF_DUMPTODISK,
	               "Enables filtering of GBuffer to reduce specular aliasing.\n");

	DefineConstIntCVar3("r_DeferredShadingLightVolumes", CV_r_deferredshadingLightVolumes, 1, VF_DUMPTODISK,
	                    "Toggles Light volumes for deferred shading.\n"
	                    "Usage: r_DeferredShadingLightVolumes [0/1]\n"
	                    "Default is 1 (enabled)");

	REGISTER_CVAR3("r_DeferredShadingLightLodRatio", CV_r_DeferredShadingLightLodRatio, 1.0f, VF_DUMPTODISK,
	               "Sets deferred shading light intensity threshold.\n"
	               "Usage: r_DeferredShadingLightLodRatio [value]\n"
	               "Default is 0.1");

	DefineConstIntCVar3("r_DeferredDecals", CV_r_deferredDecals, 1, VF_DUMPTODISK,
	                    "Toggles deferred decals.\n"
	                    "Usage: r_DeferredDecals [0/1]\n"
	                    "Default is 1 (enabled), 0 Disabled. ");

	DefineConstIntCVar3("r_deferredDecalsDebug", CV_r_deferredDecalsDebug, 0, VF_DUMPTODISK,
	                    "Display decals debug info.\n"
	                    "Usage: r_deferredDecalsDebug [0/1]");

	DefineConstIntCVar3("r_DeferredShadingEnvProbes", CV_r_DeferredShadingEnvProbes, 1, VF_DUMPTODISK,
	                    "Toggles deferred environment probes rendering.\n"
	                    "Usage: r_DeferredShadingEnvProbes [0/1]\n"
	                    "Default is 1 (enabled)");

	DefineConstIntCVar3("r_DebugGBuffer", CV_r_DeferredShadingDebugGBuffer, 0, VF_NULL,
	                    "Debug view for gbuffer attributes\n"
	                    "  0 - Disabled\n"
	                    "  1 - Normals\n"
	                    "  2 - Smoothness\n"
	                    "  3 - Reflectance\n"
	                    "  4 - Albedo\n"
	                    "  5 - Lighting model\n"
	                    "  6 - Translucency\n"
	                    "  7 - Sun self-shadowing\n"
	                    "  8 - Subsurface scattering\n"
	                    "  9 - Specular validation overlay\n"
	                    );

	DefineConstIntCVar3("r_DeferredShadingLights", CV_r_DeferredShadingLights, 1, VF_DUMPTODISK,
	                    "Enables/Disables lights processing.\n"
	                    "Usage: r_DeferredShadingLights [0/1]\n"
	                    "Default is 1 (enabled)");

	DefineConstIntCVar3("r_DeferredShadingAmbientLights", CV_r_DeferredShadingAmbientLights, 1, VF_DUMPTODISK,
	                    "Enables/Disables ambient lights.\n"
	                    "Usage: r_DeferredShadingAmbientLights [0/1]\n"
	                    "Default is 1 (enabled)");

	REGISTER_CVAR3("r_DeferredShadingLightStencilRatio", CV_r_DeferredShadingLightStencilRatio, 0.21f, VF_DUMPTODISK,
	               "Sets screen ratio for deferred lights to use stencil (eg: 0.2 - 20% of screen).\n"
	               "Usage: r_DeferredShadingLightStencilRatio [value]\n"
	               "Default is 0.2");

	REGISTER_CVAR3("r_DeferredShadingSortLights", CV_r_DeferredShadingSortLights, 0, VF_CHEAT,
	               "Sorts light by influence\n"
	               "Usage: r_DeferredShadingSortLights [0/1]\n"
	               "Default is 0 (off)");

	//	TODO: Activate once sRGB encoding is gone from the shader
#if 0
	#if !defined(__dxgi1_5_h__) || true /* TODO */
		#if !CRY_PLATFORM_DURANGO
	REGISTER_CVAR3("r_HDRSwapChain", CV_r_HDRSwapChain, 0, VF_DUMPTODISK,
	               "Toggles HDR display.\n"
	               "Usage:r_HDRSwapChain [0/1/2]\n"
	               "  0 - RGBA8 BT.709 (sRGB)\n"
	               "  1 - RGBA16 (Linear)\n"
	               "  2 - RGBA16F (Linear)\n"
	               "Default is 0 (8-bit sRGB), film curve tone mapping.\n");
		#endif
	#else
	REGISTER_CVAR3("r_HDRSwapChain", CV_r_HDRSwapChain, 0, VF_DUMPTODISK,
	               "Toggles HDR display.\n"
	               "Usage:r_HDRSwapChain [0/1/2/3/4/5/6/7/8/9]\n"
	               "  0 - RGBA8 BT.709 (sRGB)\n"
	               "  1 - RGBA16 (Linear)\n"
	               "  2 - RGBA16F (Linear)\n"
	               // Require meta-data and possible transcoding of input-data to the other color-space
	               "  3 - RGBA10 BT.709 (sRGB)\n"
	               "  4 - RGBA16 BT.709 (sRGB)\n"
	               "  5 - RGBA16F BT.709 (sRGB)\n"
	               "  6 - RGBA8 BT.2020\n"
	               "  7 - RGBA10 BT.2020\n"
	               "  8 - RGBA16 BT.2020\n"
	               "  9 - RGBA16F BT.2020\n"
	               "Default is 0 (8-bit sRGB), film curve tone mapping.\n");
	#endif
#endif

	REGISTER_CVAR3_CB("r_HDRTexFormat", CV_r_HDRTexFormat, 1, VF_DUMPTODISK,
	               "Sets HDR render target precision. Default is 1.\n"
	               "Usage: r_HDRTexFormat [Value]\n"
	               "  0: (lower precision)\n"
	               "  1: (standard precision)\n"
	               "  2: (extended precision)\n",
	               OnChange_CV_r_HDRTexFormat);

	DefineConstIntCVar3("r_HDRDebug", CV_r_HDRDebug, 0, VF_NULL,
	                    "Toggles HDR debugging info (to debug HDR/eye adaptation)\n"
	                    "Usage: r_HDRDebug\n"
	                    "0 off (default)\n"
	                    "1 display avgerage luminance, estimated luminance, and exposure values\n"
	                    "2 show gamma-corrected scene target without tone-mapping processing\n"
	                    "3 identify illegal colors (grey=normal, red=NotANumber, green=negative)\n");

	REGISTER_CVAR3("r_HDRBloom", CV_r_HDRBloom, 1, VF_NULL,
	               "Enables bloom/glare.\n"
	               "Usage: r_HDRBloom [0/1]\n");

	REGISTER_CVAR3("r_HDRBloomQuality", CV_r_HDRBloomQuality, 2, VF_NULL,
	               "Set bloom quality (0: low, 1: medium, 2: high)\n");

	REGISTER_CVAR3("r_HDRVignetting", CV_r_HDRVignetting, 1, VF_DUMPTODISK,
	               "HDR viggneting\n"
	               "Usage: r_HDRVignetting [Value]\n"
	               "Default is 1 (enabled)");

	DefineConstIntCVar3("r_HDRRangeAdapt", CV_r_HDRRangeAdapt, HDR_RANGE_ADAPT_DEFAULT_VAL, VF_DUMPTODISK,
	                    "Enable/Disable HDR range adaptation (improve precision - minimize banding) \n"
	                    "Usage: r_HDRRangeAdapt [Value]\n"
	                    "Default is 1");

	REGISTER_CVAR3("r_HDRRangeAdaptMax", CV_r_HDRRangeAdaptMax, 1.0f, VF_DUMPTODISK,
	               "Set HDR range adaptation max adaptation (improve precision - minimize banding) \n"
	               "Usage: r_HDRRangeAdaptMax [Value]\n"
	               "Default is 1.0f");

	REGISTER_CVAR3("r_HDRRangeAdaptMaxRange", CV_r_HDRRangeAdaptMaxRange, 4.0f, VF_DUMPTODISK,
	               "Set HDR range adaptation max adaptation (improve precision - minimize banding) \n"
	               "Usage: r_HDRRangeAdaptMaxRange [Value]\n"
	               "Default is 4.0f");

	REGISTER_CVAR3("r_HDRRangeAdaptLBufferMax", CV_r_HDRRangeAdaptLBufferMax, 0.125f, VF_DUMPTODISK,
	               "Set range adaptation max adaptation for light buffers (improve precision - minimize banding) \n"
	               "Usage: r_HDRRangeAdaptLBufferMax [Value]\n"
	               "Default is 0.25f");

	REGISTER_CVAR3("r_HDRRangeAdaptLBufferMaxRange", CV_r_HDRRangeAdaptLBufferMaxRange, 2.0f, VF_DUMPTODISK,
	               "Set range adaptation max range adaptation for light buffers (improve precision - minimize banding) \n"
	               "Usage: r_HDRRangeAdaptLBufferMaxRange [Value]\n"
	               "Default is 2.0f");

	// Eye Adaptation
	REGISTER_CVAR3("r_HDREyeAdaptationSpeed", CV_r_HDREyeAdaptationSpeed, 1.0f, VF_NULL,
	               "HDR rendering eye adaptation speed\n"
	               "Usage: r_EyeAdaptationSpeed [Value]");

	REGISTER_CVAR3("r_HDREyeAdaptationMode", CV_r_HDREyeAdaptationMode, 2, VF_DUMPTODISK,
	               "Set the eye adaptation (auto exposure) mode.\n"
	               "  1: Standard auto exposure (using EV values)\n"
	               "  2: Legacy auto exposure for backwards compatibility (CE 3.6 to 3.8.1)");

	REGISTER_CVAR3("r_HDRRangeAdaptationSpeed", CV_r_HDRRangeAdaptationSpeed, 4.0f, VF_NULL,
	               "HDR range adaption speed\n"
	               "Usage: r_HDRRangeAdaptationSpeed [Value]");

	REGISTER_CVAR3("r_HDRGrainAmount", CV_r_HDRGrainAmount, 1.0f, VF_NULL,
	               "HDR camera grain amount\n"
	               "Usage: r_HDRGrainAmount [Value]\n"
	               "Modulates the grain configured in FlowGraph or TimeOfDay.");

	DefineConstIntCVar3("r_GrainEnableExposureThreshold", CV_r_GrainEnableExposureThreshold, 0, VF_DUMPTODISK,
	                    "Enable/Disable Legacy Exposure-based grain threshold\n"
	                    "Usage: r_GrainEnableExposureThreshold [Value]\n"
	                    "Default is 0");

	REGISTER_CVAR3("r_ChromaticAberration", CV_r_ChromaticAberration, 0.0f, VF_NULL,
	               "Chromatic aberration amount\n"
	               "Usage: r_ChromaticAberration [Value]");

	REGISTER_CVAR3("r_Sharpening", CV_r_Sharpening, 0.0f, VF_NULL,
	               "Image sharpening amount\n"
	               "Usage: r_Sharpening [Value]");

	REGISTER_CVAR3_CB("r_GeomInstancingThreshold", CV_r_geominstancingthreshold, -1, VF_NULL,
	                  "If the instance count gets bigger than the specified value the instancing feature is used.\n"
	                  "Usage: r_GeomInstancingThreshold [Num]\n"
	                  "Default is -1 (automatic depending on hardware, used value can be found in the log)",
	                  OnChange_GeomInstancingThreshold);

#if CRY_PLATFORM_WINDOWS || CRY_PLATFORM_APPLE || CRY_PLATFORM_LINUX || CRY_PLATFORM_ANDROID || CRY_RENDERER_GNM
	REGISTER_CVAR3("r_SilhouettePOM", CV_r_SilhouettePOM, 0, VF_NULL,
	               "Enables use of silhouette parallax occlusion mapping.\n"
	               "Usage: r_SilhouettePOM [0/1]");
#endif
#ifdef WATER_TESSELLATION_RENDERER
	REGISTER_CVAR3("r_WaterTessellationHW", CV_r_WaterTessellationHW, 0, VF_NULL,
	               "Enables hw water tessellation.\n"
	               "Usage: r_WaterTessellationHW [0/1]");
#endif

	REGISTER_CVAR3("r_TessellationDebug", CV_r_tessellationdebug, 0, VF_NULL,
	               "1 - Factor visualizing.\n"
	               "Default is 0");
	REGISTER_CVAR3("r_TessellationTriangleSize", CV_r_tessellationtrianglesize, 8.0f, VF_NULL,
	               "Desired triangle size for screen-space tessellation.\n"
	               "Default is 10.");
	REGISTER_CVAR3("r_UseDisplacementFactor", CV_r_displacementfactor, 0.2f, VF_NULL,
	               "Global displacement amount.\n"
	               "Default is 0.4f.");

	DefineConstIntCVar3("r_GeomInstancing", CV_r_geominstancing, GEOM_INSTANCING_DEFAULT_VAL, VF_NULL,
	                    "Toggles HW geometry instancing.\n"
	                    "Usage: r_GeomInstancing [0/1]\n"
	                    "Default is 1 (on). Set to 0 to disable geom. instancing.");

	DefineConstIntCVar3("r_GeomInstancingDebug", CV_r_geominstancingdebug, 0, VF_NULL,
	                    "Toggles HW geometry instancing debug display.\n"
	                    "Usage: r_GeomInstancingDebug [0/1/2]\n"
	                    "Default is 0 (off). Set to 1 to add GPU markers around instanced objects. 2 will visually highlight them as well.");

	DefineConstIntCVar3("r_MaterialsBatching", CV_r_materialsbatching, 1, VF_NULL,
	                    "Toggles materials batching.\n"
	                    "Usage: r_MaterialsBatching [0/1]\n"
	                    "Default is 1 (on). Set to 0 to disable.");

	DefineConstIntCVar3("r_ZPassDepthSorting", CV_r_ZPassDepthSorting, ZPASS_DEPTH_SORT_DEFAULT_VAL, VF_NULL,
	                    "Toggles Z pass depth sorting.\n"
	                    "Usage: r_ZPassDepthSorting [0/1/2]\n"
	                    "0: No depth sorting\n"
	                    "1: Sort by depth layers (default)\n"
	                    "2: Sort by distance\n");

	REGISTER_CVAR3("r_ZPrepassMaxDist", CV_r_ZPrepassMaxDist, 16.0f, VF_NULL,
	               "Set ZPrepass max dist.\n"
	               "Usage: r_ZPrepassMaxDist (16.0f default) [distance in meters]\n");

	REGISTER_CVAR3("r_UseZPass", CV_r_UseZPass, 2, VF_DUMPTODISK | VF_RENDERER_CVAR,
	               "Toggles g-buffer pass.\n"
	               "Usage: r_UseZPass [0/1/2/3]\n"
	               "0: Disable Z-pass (not recommended, this disables any g-buffer rendering)\n"
	               "1: Enable Z-pass (g-buffer only)\n"
	               "2: Enable Z-pass (g-buffer and additional Z-prepass)\n"
	               "3: Enable Z-pass (g-buffer and additional Z-prepass with alpha-tested/dissolved objects)\n"
	               "4: Enable Z-pass (g-buffer and additional Z-prepass containing all objects and producing an early depth-buffer)");

	DefineConstIntCVar3("r_TransparentPasses", CV_r_TransparentPasses, 1, VF_NULL,
	                    "Toggles rendering of transparent/alpha blended objects.\n");

	REGISTER_CVAR3("r_TranspDepthFixup", CV_r_TranspDepthFixup, 1, VF_NULL,
	               "Write approximate depth for certain transparent objects before post effects\n"
	               "Usage: r_TranspDepthFixup [0/1]\n"
	               "Default is 1 (enabled)\n");

	DefineConstIntCVar3("r_SkipAlphaTested", CV_r_SkipAlphaTested, 0, VF_CHEAT,
	                    "Disables rendering of alpha-tested objects.\n");

	DefineConstIntCVar3("r_UseHWSkinning", CV_r_usehwskinning, 1, VF_NULL,
	                    "Toggles HW skinning.\n"
	                    "Usage: r_UseHWSkinning [0/1]\n"
	                    "Default is 1 (on). Set to 0 to disable HW-skinning.");

	DefineConstIntCVar3("r_UseMaterialLayers", CV_r_usemateriallayers, 2, VF_NULL,
	                    "Enables material layers rendering.\n"
	                    "Usage: r_UseMaterialLayers [0/1/2]\n"
	                    "Default is 2 (optimized). Set to 1 for enabling but with optimization disabled (for debug).");

	REGISTER_CVAR3("r_ParticlesSoftIsec", CV_r_ParticlesSoftIsec, 1, VF_NULL,
	               "Enables particles soft intersections.\n"
	               "Usage: r_ParticlesSoftIsec [0/1]");

	REGISTER_CVAR3("r_ParticlesRefraction", CV_r_ParticlesRefraction, 1, VF_NULL,
	               "Enables refractive particles.\n"
	               "Usage: r_ParticlesRefraction [0/1]");

	REGISTER_CVAR3("r_ParticlesHalfRes", CV_r_ParticlesHalfRes, 0, VF_NULL,
	               "Enables (1) or forces (2) rendering of particles in a half-resolution buffer.\n"
	               "Usage: r_ParticlesHalfRes [0/1/2]");

	DefineConstIntCVar3("r_ParticlesHalfResBlendMode", CV_r_ParticlesHalfResBlendMode, 0, VF_NULL,
	                    "Specifies which particles can be rendered in half resolution.\n"
	                    "Usage: r_ParticlesHalfResBlendMode [0=alpha / 1=additive]");

	DefineConstIntCVar3("r_ParticlesHalfResAmount", CV_r_ParticlesHalfResAmount, 0, VF_NULL,
	                    "Sets particle half-res buffer to half (0) or quarter (1) screen size.\n"
	                    "Usage: r_ParticlesHalfResForce [0/1]");

#if CRY_PLATFORM_ORBIS
	#define r_ParticlesInstanceVerticesDefault 0
#else
	#define r_ParticlesInstanceVerticesDefault 1
#endif
	DefineConstIntCVar3("r_ParticlesInstanceVertices", CV_r_ParticlesInstanceVertices, r_ParticlesInstanceVerticesDefault, VF_NULL,
	                    "Enable instanced-vertex rendering.\n"
	                    "Usage: r_ParticlesInstanceVertices [0/1]");

	REGISTER_CVAR3("r_ParticlesAmountGI", CV_r_ParticlesAmountGI, 0.15f, VF_NULL,
	               "Global illumination amount for particles without material.\n"
	               "Usage: r_ParticlesAmountGI [n]");

	REGISTER_CVAR2("r_ParticleVerticePoolSize", &CV_r_ParticleVerticePoolSize, 131072, VF_REQUIRE_APP_RESTART, "Initial size Particles' buffers");
	REGISTER_CVAR2("r_ParticleMaxVerticePoolSize", &CV_r_ParticleMaxVerticePoolSize, 131072 * 8, VF_REQUIRE_APP_RESTART, "Max size of Particles' buffers");

	DefineConstIntCVar3("r_ParticlesDebug", CV_r_ParticlesDebug, 0, VF_NULL,
	                    "Particles debugging\n"
	                    "Usage: \n"
	                    "0 disabled\n"
	                    "1 particles screen coverage (red = bad, blue = good)\n"
	                    "2 particles overdraw (white = really bad, red = bad, blue = good)");

	static string aaModesDesc = "Enables post process based anti-aliasing modes.\nUsage: r_AntialiasingMode [n]\n";

	for (int i = 0; i < eAT_AAMODES_COUNT; ++i)
	{
		string mode;
		mode.Format("%d: %s\n", i, s_pszAAModes[i]);
		aaModesDesc.append(mode);
	}

	REGISTER_CVAR3_CB("r_AntialiasingMode", CV_r_AntialiasingMode_CB, eAT_DEFAULT_AA, VF_DUMPTODISK,
	                  aaModesDesc.c_str(), OnChange_CV_r_AntialiasingMode);
	CV_r_AntialiasingMode = CV_r_AntialiasingMode_CB;

	REGISTER_CVAR3("r_AntialiasingTAAPattern", CV_r_AntialiasingTAAPattern, 1, VF_NULL,
	               "Selects TAA sampling pattern.\n"
	               "  0: no subsamples\n"
	               " ------------------\n"
	               "  1: optimal pattern for selected aa mode\n"
	               "  2: 2x\n"
	               "  3: 3x\n"
	               "  4: 4x aligned grid\n"
	               "  5: 4x rotated grid\n"
	               "  6: 8x\n"
	               "  7: 8x sparse grid\n"
	               " ------------------\n"
	               "  8: 8x Halton\n"
	               "  9: 16x Halton\n"
	               " 10: 1024x Halton\n"
	               " ------------------\n"
	               " 11: 4x N-queens (solution to 5)\n"
	               " 12: 5x N-queens\n"
	               " 13: 7x N-queens\n"
	               " 14: 8x N-queens (solution to 6)\n"
	               " ------------------\n"
	               " -1: Random");

	REGISTER_CVAR3("r_AntialiasingModeSCull", CV_r_AntialiasingModeSCull, 1, VF_NULL,
	               "Enables post processed based aa modes stencil culling optimization\n");
	
	REGISTER_CVAR3("r_AntialiasingSMAAThreshold", CV_r_AntialiasingSMAAThreshold, 0.1f, VF_NULL,
	               "Specifies threshold (in normalized brightness) when SMAA considers edge-detection. Default 0.1\n"
	               "Bigger values requires larger brightness differences to trigger edge-detection, which is faster but antialiases less.\n"
	               "Smaller value allows smaller brightness differences to trigger edge-detection, which is slower but antialiases more.");
	
	DefineConstIntCVar3("r_AntialiasingModeDebug", CV_r_AntialiasingModeDebug, 0, VF_NULL,
	                    "Enables AA debugging views\n"
	                    "Usage: r_AntialiasingModeDebug [zoom-factor]");

	REGISTER_CVAR3("r_AntialiasingTAASharpening", CV_r_AntialiasingTAASharpening, 0.2f, VF_NULL,
	               "Enables TAA sharpening.\n");

	REGISTER_CVAR3("r_AntialiasingTAAFalloffHiFreq", CV_r_AntialiasingTAAFalloffHiFreq, 6.0f, VF_NULL,
	               "Set TAA falloff for high frequencies (high contrast regions). Default 6.0\n"
	               "Bigger value increases temporal stability but also overall image blurriness\n"
	               "Smaller value decreases temporal stability but gives overall sharper image");

	REGISTER_CVAR3("r_AntialiasingTAAFalloffLowFreq", CV_r_AntialiasingTAAFalloffLowFreq, 2.0f, VF_NULL,
	               "Set TAA falloff for low frequencies (low contrast regions). Default 2.0\n"
	               "Bigger value increases temporal stability but also overall image blurriness\n"
	               "Smaller value decreases temporal stability but gives overall sharper image");

	REGISTER_CVAR3("r_AntialiasingTSAAMipBias", CV_r_AntialiasingTSAAMipBias, -0.25f, VF_NULL,
	               "Sets mimap lod bias for TSAA (negative values for sharpening).\n");

	REGISTER_CVAR3("r_AntialiasingTSAASubpixelDetection", CV_r_AntialiasingTSAASubpixelDetection, 0.02f, VF_NULL,
	               "Adjusts metric for detecting subpixel changes (higher: less flickering but more ghosting)\n");

	REGISTER_CVAR3("r_AntialiasingTSAASmoothness", CV_r_AntialiasingTSAASmoothness, 40.0f, VF_NULL,
	               "Adjusts smoothness of image under motion.\n");

	// Code Modification - DLSS Streamline: The SDK has to be loaded before the device is created, so it is loaded by
	// default (only on NVIDIA adapters) and DLSS itself stays off until r_DLSS_Enable is set; with 0 no DLSS pass,
	// texture or feature exists and the native AA/scale path runs unchanged.
	// Code Modification - DLSS Streamline Auto Load: Default -1. Streamline loaded at boot cost frames even with DLSS off,
	// so it is now only loaded when the launch asks for DLSS or Frame Generation.
	REGISTER_CVAR3("r_DLSS_Streamline", CV_r_DLSS_Streamline, -1, VF_REQUIRE_APP_RESTART,
	               "Loads NVIDIA Streamline (sl.interposer.dll next to the renderer)\n"
	               "at device creation, on NVIDIA adapters only.\n"
	               // Code Modification - DLSS Menu: the game now always loads it in auto mode so DLSS can be turned on at run time
	               "  -1: auto (default); the game always loads it (DLSS\n"
	               "      can be turned on later from the menu or console),\n"
	               "      the editor only if r_DLSS_Enable > 0 or r_DLSS_FG\n"
	               "      is 2/3/4/-1 at boot\n"
	               // End of Code Modification - DLSS Menu
	               "  0: off (native renderer only, nothing is loaded)\n"
	               "  1: always on, the interposer must pass the NVIDIA signature check\n"
	               "  2: always on, skip the signature check\n"
	               "     (development builds of Streamline only)");
	// End of Code Modification - DLSS Streamline Auto Load
	REGISTER_CVAR3("r_DLSS_AllowOTA", CV_r_DLSS_AllowOTA, 1, VF_REQUIRE_APP_RESTART,
	               "Lets Streamline use NGX over-the-air model updates.\n"
	               "0 = only the shipped DLLs\n"
	               "1 = updates downloaded by the driver");
	// Code Modification - DLSS Default Mode: One switch turns DLSS on in the selected quality preset (Quality by default).
	// Preset 0 is the custom mode driven by r_DLSS_ScalePercent; presets 1..5 always ignore the percentage.
	REGISTER_CVAR3("r_DLSS_Enable", CV_r_DLSS_Enable, 0, VF_NULL,
	               "DLSS Super Resolution.\n"
	               "Replaces the temporal AA and the upscaler while active.\n"
	               "  0: off (default; native AA and r_CustomResWidth/Height scaling)\n"
	               "  1: on, using r_DLSS_QualityPreset");
	REGISTER_CVAR3("r_DLSS_QualityPreset", CV_r_DLSS_QualityPreset, 2, VF_NULL,
	               "DLSS quality preset (input resolution) used while r_DLSS_Enable is 1.\n"
	               "  0: custom, the input size comes from r_DLSS_ScalePercent\n"
	               "  1: DLAA (native resolution)\n"
	               "  2: Quality (default)\n"
	               "  3: Balanced\n"
	               "  4: Performance\n"
	               "  5: Ultra Performance");
	// End of Code Modification - DLSS Default Mode
	// Code Modification - DLSS Model Generation: One switch for the model family, so a menu can offer
	// DLSS 3 / DLSS 4.5 without knowing preset letters. Frame Generation, MFG and Reflex are independent
	// of this choice. r_DLSS_Preset, when >= 0, overrides it for testing.
	REGISTER_CVAR3("r_DLSS_Model", CV_r_DLSS_Model, 4, VF_NULL,
	               "DLSS Super Resolution model family.\n"
	               "  0: runtime default for each mode\n"
	               "  3: DLSS 3 (CNN, preset E; deprecated by NVIDIA,\n"
	               "     newer runtimes may fall back to the default)\n"
	               "  4: DLSS 4.x (default;\n" // Code Modification - DLSS Performance Preset Cost
	               "     preset K for DLAA/Quality/Balanced/Performance,\n"
	               "     L for Ultra Performance;\n"
	               "     K replaces M on Performance because M cost more than\n"
	               "     the lower input resolution saves at 4K)\n"
	               "  Cost of the DLSS evaluate at 4K output (RTX 5070, low clocks):\n"
	               "  E ~1.0 ms, K ~2.1 ms, L ~3.4 ms, M ~2.8-4.1 ms.\n"
	               "  In light scenes only model 3 (E) is faster than native rendering.");
	// End of Code Modification - DLSS Model Generation
	// Code Modification - DLSS Render Scale
	REGISTER_CVAR3("r_DLSS_ScalePercent", CV_r_DLSS_ScalePercent, 0, VF_NULL,
	               "DLSS input resolution as a percentage of the current\n"
	               "output/window size (e.g. 50 = half of each axis).\n"
	               "Used only while r_DLSS_QualityPreset is 0 (custom);\n"
	               "any preset 1..5 ignores it.\n"
	               "Clamped to the range DLSS accepts, 100 = DLAA.\n"
	               "0 with the custom preset falls back to Quality.");
	// End of Code Modification - DLSS Render Scale
	// Code Modification - DLSS Preset Per Mode: The default -1 picks NVIDIA's recommended preset for each mode (SL 2.14
	// header: K for DLAA/Quality/Balanced, M for Performance, L for Ultra Performance). Values >= 0 force one preset.
	REGISTER_CVAR3("r_DLSS_Preset", CV_r_DLSS_Preset, -1, VF_NULL,
	               "DLSS model preset requested from the runtime\n"
	               "(the driver may override it).\n"
	               "Overrides r_DLSS_Model when >= 0.\n"
	               "  -1: recommended preset per mode for r_DLSS_Model (default;\n"
	               "      model 4: K for DLAA/Quality/Balanced,\n"
	               "      K for Performance, L for Ultra Performance; model 3: E)\n"
	               "  0: runtime default for every mode\n"
	               "  5: E (CNN, DLSS 3, deprecated)\n"
	               "  6: F (CNN, DLSS 3, deprecated)\n"
	               "  10: J (transformer)\n"
	               "  11: K (transformer, DLSS 4)\n"
	               "  12: L (2nd generation transformer, DLSS 4.5,\n"
	               "      Ultra Performance default)\n"
	               "  13: M (2nd generation transformer, DLSS 4.5, Performance default)");
	// End of Code Modification - DLSS Preset Per Mode
	REGISTER_CVAR3("r_DLSS_MipBiasOffset", CV_r_DLSS_MipBiasOffset, -1.0f, VF_NULL,
	               "Offset added to log2(render width / display width)\n"
	               "for the texture mip bias while DLSS is active.");
	// Code Modification - DLSS Detail Recovery: The original bias only reached the anisotropic material samplers. Height maps
	// (POM), smoothness, detail maps, blend masks and decals use the trilinear samplers or an explicit LOD, so they kept
	// the render-resolution mip and lost detail under DLSS. 0 restores the anisotropic-only bias.
	// Code Modification - DLSS Performance: Default 0. The wider coverage sharpens the trilinear samplers too, which raises
	// texture bandwidth in every DLSS frame; it stays available as 1.
	REGISTER_CVAR3("r_DLSS_MipBiasCoverage", CV_r_DLSS_MipBiasCoverage, 0, VF_NULL,
	               "Which material textures get the DLSS mip bias.\n"
	               "0 = anisotropic samplers only (original, default)\n"
	               "1 = also trilinear/border material samplers\n"
	               "    (height, smoothness, detail, decals)\n"
	               "    and the explicit POM/relief LOD.");
	// End of Code Modification - DLSS Performance
	// Bending/wind vegetation was drawn without object velocity, so DLSS reprojected moving leaves and grass with the camera
	// motion only and smeared them. 1 writes velocity from the previous frame's bending (DLSS frames only).
	// Code Modification - DLSS Performance: Default 2. Mode 1 skinned all merged grass a second time on the CPU (+2.6 ms in
	// dense grass); far grass moves by a fraction of a pixel, so only the near range gets velocity by default.
	REGISTER_CVAR3("r_DLSS_VegetationVelocity", CV_r_DLSS_VegetationVelocity, 2, VF_NULL,
	               "Writes object motion vectors for bending/wind vegetation\n"
	               "and merged grass while DLSS is active.\n"
	               "0 = original (vegetation has camera motion only)\n"
	               "1 = previous-frame bending is evaluated for velocity\n"
	               "2 = like 1, but merged grass only within (default)\n"
	               "    r_DLSS_VegetationVelocityDistance of the camera\n"
	               "Cost (DLSS only): vegetation joins the velocity pass\n"
	               "(vertex shader evaluated twice) and merged grass\n"
	               "skins its spines twice on the CPU.");
	// End of Code Modification - DLSS Performance
	REGISTER_CVAR3("r_DLSS_VegetationVelocityActive", CV_r_DLSS_VegetationVelocityActive, 0, VF_READONLY,
	               "Effective vegetation velocity mode written by the renderer\n"
	               "(read-only): r_DLSS_VegetationVelocity with DLSS requested\n"
	               "and r_MotionVectors on.");
	// Code Modification - DLSS Velocity Distance: The second CPU skinning of merged grass is the expensive part of the
	// vegetation velocity; far blades move by less than a pixel, so mode 2 limits it to nodes within this distance.
	REGISTER_CVAR3("r_DLSS_VegetationVelocityDistance", CV_r_DLSS_VegetationVelocityDistance, 20.0f, VF_NULL,
	               "Distance in meters from the camera to a merged grass node's bounds\n"
	               "within which r_DLSS_VegetationVelocity 2\n"
	               "writes grass motion vectors (default 20).");
	// End of Code Modification - DLSS Velocity Distance
	// Native TAA sharpens its output (r_AntialiasingTAASharpening) in the final composite; DLSS frames skipped that step.
	REGISTER_CVAR3("r_DLSS_Sharpness", CV_r_DLSS_Sharpness, 0.0f, VF_NULL,
	               "Sharpening applied in the final composite after DLSS\n"
	               "(same filter as the TAA sharpening).\n"
	               "0 = off (original)\n"
	               "0.2 matches the TAA default.");
	// End of Code Modification - DLSS Detail Recovery
	// Code Modification - DLSS Jitter Sign: The default was 2 (Y flipped). The projection jitter moves the image by the
	// opposite of the NDC offset on X (clip w is -z), so DLSS receives the real pixel shift only with X flipped and Y kept.
	// Measured on rt-viewanddebug, Performance, camera stopped: edge temporal std 3.41 (2) -> 1.36 (1).
	REGISTER_CVAR3("r_DLSS_JitterSign", CV_r_DLSS_JitterSign, 1, VF_DEV_ONLY,
	               "Sign convention of the jitter passed to DLSS.\n"
	               "Bit 0 flips X, bit 1 flips Y (default 1).");
	// End of Code Modification - DLSS Jitter Sign
	REGISTER_CVAR3("r_DLSS_Reset", CV_r_DLSS_Reset, 0, VF_NULL,
	               "Resets the DLSS history.\n"
	               "1 = once (returns to 0)\n"
	               "2 = every frame (debug)");
	REGISTER_CVAR3("r_DLSS_ResetDistance", CV_r_DLSS_ResetDistance, 10.0f, VF_NULL,
	               "Camera movement in meters between two frames that is treated\n"
	               "as a cut and resets the DLSS history (0 disables).");
	// Code Modification - DLSS Present Fallback: Level 3 adds the per-evaluate jitter trace.
	REGISTER_CVAR3("r_DLSS_Log", CV_r_DLSS_Log, 1, VF_NULL,
	               "DLSS logging.\n"
	               "0 = errors and init summary\n"
	               "1 = resets and swap chain events\n"
	               "2 = verbose Streamline log\n"
	               "3 = also one line per evaluate (jitter trace)");
	// Code Modification - DLSS Menu Contract: Written by the renderer only. A future settings menu reads these to hide
	// DLSS rows that cannot work on this GPU/driver/API (instead of showing dead controls) and to display the real
	// input resolution of the selected mode.
	REGISTER_CVAR3("r_DLSS_Status", CV_r_DLSS_Status, 0, VF_READONLY,
	               "DLSS availability (read-only).\n"
	               "0 = not requested\n"
	               "1 = not compiled\n"
	               "2 = interposer missing\n"
	               "3 = signature invalid\n"
	               "4 = slInit failed\n"
	               "5 = device failed\n"
	               "6 = unsupported GPU/driver/OS\n"
	               "7 = ready (r_DLSS selectable)");
	REGISTER_CVAR3("r_DLSS_RenderWidth", CV_r_DLSS_RenderWidth, 0, VF_READONLY,
	               "Input width DLSS renders at for the current mode\n"
	               "(read-only, 0 while DLSS is off).");
	REGISTER_CVAR3("r_DLSS_RenderHeight", CV_r_DLSS_RenderHeight, 0, VF_READONLY,
	               "Input height DLSS renders at for the current mode\n"
	               "(read-only, 0 while DLSS is off).");
	REGISTER_CVAR3("r_DLSS_FrameGenMax", CV_r_DLSS_FrameGenMax, 0, VF_READONLY,
	               "Highest Frame Generation multiplier available (read-only).\n"
	               "0 = no FG (D3D11, unsupported GPU, or sl.dlss_g not loaded\n"
	               "    because r_DLSS_FG was 0 at boot).");
	// End of Code Modification - DLSS Menu Contract
	// Code Modification - DLSS Reflex and Frame Generation: Both default to 0 so the frame loop stays the original one.
	// Frame Generation needs its Streamline plugin loaded before the swap chain exists, and a loaded plugin makes the
	// game render off-screen even while FG is off (NVIDIA guide, section 18). So the plugin is only loaded when r_DLSS_FG
	// is not 0 at boot; after that it can be switched between all values (0 included) at run time.
	REGISTER_CVAR3("r_DLSS_Reflex", CV_r_DLSS_Reflex, 0, VF_NULL,
	               "NVIDIA Reflex Low Latency (Streamline).\n"
	               "Forced to at least 1 while Frame Generation runs.\n"
	               "  0: off (default, no Reflex markers or sleep)\n"
	               "  1: on\n"
	               "  2: on + boost");
	REGISTER_CVAR3("r_DLSS_ReflexFPSLimit", CV_r_DLSS_ReflexFPSLimit, 0, VF_NULL,
	               "Frame rate cap applied by the Reflex sleep\n"
	               "(rendered frames per second).\n"
	               "0 = no cap\n"
	               "Recommended pacing for dynamic Frame Generation.\n"
	               "Active while Reflex markers run\n"
	               "(r_DLSS_Reflex > 0 or Frame Generation on).");
	REGISTER_CVAR3("r_DLSS_FG", CV_r_DLSS_FG, 0, VF_NULL,
	               "DLSS Frame Generation (D3D12 only, needs r_DLSS_Enable 1).\n"
	               "Set it before launch (command line or cfg) to load the plugin;\n"
	               "then it can be changed at run time.\n"
	               "While it runs, Reflex is forced on (DLSS-G requires it)\n"
	               "and r_DLSS_PresentedFPS reports the presented frame rate.\n"
	               "  0: off (default)\n"
	               "  1: 1x, the same as off\n" // Code Modification - DLSS Frame Generation Values
	               "     (no frame is generated and DLSS-G is not loaded)\n"
	               "  2: 2x (DLSS 3 Frame Generation)\n"
	               "  3: 3x (DLSS 4 Multi Frame Generation)\n"
	               "  4: 4x (DLSS 4 Multi Frame Generation;\n"
	               "     higher values up to r_DLSS_FrameGenMax)\n"
	               "  -1: dynamic (DLSS 4.5 Dynamic Multi Frame Generation,\n"
	               "      targets r_DLSS_FG_TargetFPS)");
	REGISTER_CVAR3("r_DLSS_FG_TargetFPS", CV_r_DLSS_FG_TargetFPS, 0.0f, VF_NULL,
	               "Output frame rate targeted by dynamic Frame Generation\n"
	               "(r_DLSS_FG -1).\n"
	               "0 = display refresh rate");
	// End of Code Modification - DLSS Reflex and Frame Generation
	// Code Modification - DLSS Presented Frame Rate: The engine frame counters only see rendered frames.
	// Code Modification - DLSS Frame Generation Preload: DLSS-G can only be loaded at boot; with this on, FG can be turned
	// on later from the console or a menu without a restart.
	REGISTER_CVAR3("r_DLSS_FG_Preload", CV_r_DLSS_FG_Preload, 0, VF_REQUIRE_APP_RESTART,
	               "Loads DLSS-G (Frame Generation) whenever Streamline loads\n"
	               "in the D3D12 game, so r_DLSS_FG can be switched on at run time.\n"
	               "  0: only when r_DLSS_FG is 2/3/4/-1 at boot (default);\n"
	               "     r_DLSS_FrameGenMax 0 then means a restart is needed\n"
	               "  1: always with Streamline;\n"
	               "     FG stays off until r_DLSS_FG asks for it,\n"
	               "     but DLSS-G reserves about 440 MiB of VRAM");
	// End of Code Modification - DLSS Frame Generation Preload
	REGISTER_CVAR3("r_DLSS_PresentedFPS", CV_r_DLSS_PresentedFPS, 0.0f, VF_READONLY,
	               "Frames per second actually presented while Frame Generation runs\n"
	               "(read-only, 1 s average, 0 when FG is off).\n"
	               "Shown by r_displayInfo next to the rendered FPS.");
	REGISTER_CVAR3("r_DLSS_RenderedFPS", CV_r_DLSS_RenderedFPS, 0.0f, VF_READONLY,
	               "Rendered frames per second over the same window\n"
	               "as r_DLSS_PresentedFPS (read-only, 0 when FG is off).");
	// End of Code Modification - DLSS Presented Frame Rate
	// Code Modification - DLSS Editor Viewports: Only read while r_DLSS_Enable is 1; 0 keeps every editor viewport on the
	// original path (no DLSS state, no depth upscale, native sizing).
	REGISTER_CVAR3("r_DLSS_Editor", CV_r_DLSS_Editor, 1, VF_NULL,
	               "DLSS Super Resolution/DLAA in the Sandbox perspective viewports\n"
	               "(also in game mode, Ctrl+G) while r_DLSS_Enable is 1.\n"
	               "Each viewport has its own history and render size.\n"
	               "Previews (material, particle, mannequin) and 2D views stay native.\n"
	               "Frame Generation is never used in the editor.\n"
	               "0 = editor viewports use the native path\n"
	               "1 = DLSS (default)");
	// End of Code Modification - DLSS Editor Viewports
	// Code Modification - DLSS HDR Evaluate: Opt-in. 0 keeps DLSS at the end of the pipeline on the tone-mapped image.
	// With 1 the scene is upscaled in HDR right before tone mapping, which Ray Reconstruction needs (it denoises lighting).
	REGISTER_CVAR3("r_DLSS_HDR", CV_r_DLSS_HDR, 0, VF_NULL,
	               "Where DLSS Super Resolution runs in the game pipeline\n"
	               "(editor viewports always use 0).\n"
	               "  0: after tone mapping and the LDR post effects,\n"
	               "     on the display-referred image (default)\n"
	               "  1: on the HDR scene before tone mapping;\n"
	               "     tone mapping and color grading then run at the output size.\n"
	               "     Depth of field, motion blur, bloom and sun shafts still run\n"
	               "     at the render size before DLSS, and the LDR post effects\n"
	               "     (film grain, lens flares, 3D HUD) are not applied\n"
	               "     to the output in this mode.");
	REGISTER_CVAR3("r_DLSS_RR", CV_r_DLSS_RR, 0, VF_NULL,
	               "DLSS Ray Reconstruction (sl.dlss_d) replaces Super Resolution\n"
	               "while r_DLSS_HDR is 1 (game only).\n"
	               "Uses the ray tracing guides given by SetRayReconstructionGuides,\n"
	               "or the G-buffer (albedo, specular, normal + roughness,\n"
	               "no hit distance) when none were set for the frame.\n"
	               "  0: off (default)\n"
	               "  1: on");
	// End of Code Modification - DLSS HDR Evaluate
	// Code Modification - DLSS Performance: eOnlyValidNow lets Streamline copy every tagged resource into its own storage
	// (the SL header warns about the unnecessary copies). The engine records the evaluate right after the tags on the same
	// command list and keeps the textures alive until then, so eValidUntilEvaluate is valid and needs no copy.
	// Default 1: woodland 4K, DLSS Quality K: evaluate 2.19 -> 2.04 ms, 98.2 -> 103.2 FPS.
	REGISTER_CVAR3("r_DLSS_TagLifecycle", CV_r_DLSS_TagLifecycle, 1, VF_NULL,
	               "Lifecycle given to Streamline for the DLSS inputs\n"
	               "and output (color, depth, motion vectors, output).\n"
	               "  0: only valid now (original; SL may copy them)\n"
	               "  1: valid until the evaluate (no copies, default)\n"
	               "Frame Generation frames always use 0.");
	// The DLSS output reached the back buffer through a full-screen shader pass (R10G10B10A2 -> back buffer format). With
	// the output in the back buffer's format a plain resource copy does the same at 4K for less GPU time.
	REGISTER_CVAR3("r_DLSS_OutputCopy", CV_r_DLSS_OutputCopy, 0, VF_NULL,
	               "How the DLSS output reaches the back buffer.\n"
	               "  0: full-screen resolve pass (original)\n"
	               "  1: resource copy; the output takes the back buffer\n"
	               "     format (used without stretch or sharpening)");
	// End of Code Modification - DLSS Performance
	// End of Code Modification - DLSS Streamline

	DefineConstIntCVar3("r_AntialiasingModeEditor", CV_r_AntialiasingModeEditor, 1, VF_NULL,
	                    "Sets antialiasing modes to editing mode (disables jitter on modes using camera jitter which can cause flickering of helper objects)\n"
	                    "Usage: r_AntialiasingModeEditor [0/1]");

	REGISTER_CVAR3("r_MotionVectors", CV_r_MotionVectors, 1, VF_NULL,
	               "Enables generation of motion vectors for dynamic objects\n");

	REGISTER_CVAR3("r_MotionBlur", CV_r_MotionBlur, 2, VF_DUMPTODISK,
	               "Enables per object and camera motion blur.\n"
	               "Usage: r_MotionBlur [0/1/2/3]\n"
	               "Default is 1 (camera motion blur on).\n"
	               "1: camera motion blur\n"
	               "2: camera and object motion blur\n"
	               "3: debug mode\n");

	REGISTER_CVAR3("r_MotionBlurQuality", CV_r_MotionBlurQuality, 1, VF_NULL,
	               "Set motion blur sample count.\n"
	               "Usage: r_MotionBlurQuality [0/1]\n"
	               "0 - low quality, 1 - medium quality, 2 - high quality\n");

	REGISTER_CVAR3("r_MotionBlurGBufferVelocity", CV_r_MotionBlurGBufferVelocity, 1, VF_NULL,
	               "Pack velocity output in g-buffer.\n"
	               "Usage: r_MotionBlurGBufferVelocity [0/1]\n"
	               "Default is 1 (enabled). 0 - disabled\n");

	REGISTER_CVAR3("r_MotionBlurThreshold", CV_r_MotionBlurThreshold, 0.0001f, VF_NULL,
	               "Object motion blur velocity threshold.\n"
	               "Usage: r_MotionBlurThreshold (val)\n"
	               "Default is 0.0001.  0 - disabled\n");

	REGISTER_CVAR3("r_MotionBlurShutterSpeed", CV_r_MotionBlurShutterSpeed, 250.0f, 0,
	               "Sets camera exposure time for motion blur as 1/x seconds.\n"
	               "Default: 250 (1/250 of a second)");

	REGISTER_CVAR3("r_MotionBlurCameraMotionScale", CV_r_MotionBlurCameraMotionScale, 0.2f, 0,
	               "Reduces motion blur for camera movements to account for a fixed focus point of the viewer.\n"
	               "Default: 0.2");

	REGISTER_CVAR3("r_MotionBlurMaxViewDist", CV_r_MotionBlurMaxViewDist, 16.0f, 0,
	               "Sets motion blur max view distance for objects.\n"
	               "Usage: r_MotionBlurMaxViewDist [0...1]\n"
	               "Default is 16 meters");

	DefineConstIntCVar3("r_CustomVisions", CV_r_customvisions, CUSTOMVISIONS_DEFAULT_VAL, VF_NULL,
	                    "Enables custom visions, like heatvision, binocular view, etc.\n"
	                    "Usage: r_CustomVisions [0/1/2/3]\n"
	                    "Default is 0 (disabled). 1 enables. 2 - cheaper version, no post processing. 3 - cheaper post version");

	// Code Modification - Anime Outline Controls: Keep the default enabled while preserving a
	// zero-GPU-work path for profiling and lower-end configurations. Mode zero retains only the
	// inexpensive CPU CVar gates required for runtime re-enabling; it performs no anime item
	// collection, target allocation, clear, draw, scene-color copy, or fullscreen resolve.
	DefineConstIntCVar3("r_AnimeOutline", CV_r_AnimeOutline, 1, VF_NULL,
	                    "Enables the independent anime silhouette pass.\n"
	                    "0: no item collection, mask draw, clear, or fullscreen resolve.\n"
	                    "1: render objects whose shaders declare AnimeOutline (default).\n"
	                    "2: display the generated object mask in red for diagnostics.");
	// Code Modification - Anime Outline Distance Readability: Preserve the approved seven-pixel 4K
	// authored width. The resolve converts this reference width to the active render resolution and
	// independently reduces distant coverage, so restoring the close-range weight cannot turn small
	// characters into the former solid black mass.
	REGISTER_CVAR3("r_AnimeOutlineThickness", CV_r_AnimeOutlineThickness, 7.0f, VF_NULL,
	               "Anime outline width at the 2160p reference resolution. Values from 1 to 8 are supported; default is 7.");
	// End of Code Modification - Anime Outline Distance Readability
	REGISTER_CVAR3("r_AnimeOutlineOpacity", CV_r_AnimeOutlineOpacity, 0.8f, VF_NULL,
	               "Global anime outline opacity. 0 is transparent and 1 preserves full opacity.");
	REGISTER_CVAR3("r_AnimeOutlineModelColor", CV_r_AnimeOutlineModelColor, 0.6f, VF_NULL,
	               "Adapts each exterior and internal outline pixel to the visible model color.\n"
	               "0 keeps the original black outline without copying the scene.\n"
	               "0.5 uses the sampled model color; values above 0.5 multiply its brightness while preserving hue; default is 0.6.");
	REGISTER_CVAR3("r_AnimeOutlineModelColorBrightness", CV_r_AnimeOutlineModelColorBrightness, 0.37f, VF_NULL,
	               "Adjusts brightness after the outline has inherited the model color.\n"
	               "0 darkens to black, 0.5 preserves the inherited color, and 1 brightens it by 50 percent; default is 0.37.");
	REGISTER_CVAR3("r_AnimeOutlineModelColorSaturation", CV_r_AnimeOutlineModelColorSaturation, 2.0f, VF_NULL,
	               "Controls saturation of the inherited outline color.\n"
	               "0 is grayscale, 1 preserves the source saturation, and the default value of 2 doubles it.");
	DefineConstIntCVar3("r_AnimeOutlineInternalOcclusion", CV_r_AnimeOutlineInternalOcclusion, 1, VF_NULL,
	                    "Enables automatic internal contours where one visible surface occludes another.\n"
	                    "0: exterior silhouette only.\n"
	                    "1: add one-sided contours for hair, capes, and clothing layers regardless of material IDs (default).");
	REGISTER_CVAR3("r_AnimeOutlineOcclusionThreshold", CV_r_AnimeOutlineOcclusionThreshold, 0.5f, VF_NULL,
	               "Normalized internal depth-edge threshold from 0 to 1.\n"
	               "0 uses the minimum useful threshold; 0.1 approximates the former 0.001 raw value; default is 0.5.");
	// Code Modification - Anime Outline Edge Controls: These parameters affect only the existing
	// fullscreen resolve and therefore add no render-list, mask, or fullscreen cost when r_AnimeOutline is 0.
	REGISTER_CVAR3("r_AnimeOutlineInternalThickness", CV_r_AnimeOutlineInternalThickness, 2.0f, VF_NULL,
	               "Internal depth/normal outline width in pixels authored at 2160p.\n"
	               "It is scaled with resolution independently from the exterior silhouette; default is 2.");
	REGISTER_CVAR3("r_AnimeOutlineNormalEdgeThreshold", CV_r_AnimeOutlineNormalEdgeThreshold, 0.25f, VF_NULL,
	               "Normal discontinuity required for an internal anime outline.\n"
	               "0 detects very subtle curvature changes, while 1 keeps only the strongest creases; default is 0.25.");
	REGISTER_CVAR3("r_AnimeOutlineViewAngleCompensation", CV_r_AnimeOutlineViewAngleCompensation, 0.75f, VF_NULL,
	               "Raises the depth-edge threshold on grazing surfaces to reject false perspective lines.\n"
	               "0 disables compensation and 1 applies the full correction; default is 0.75.");
	// Code Modification - Anime Internal Outline Distance Fade: The approved 8-to-28-unit behavior
	// remains the default while exposing its range and residual opacity for scene-specific art direction.
	REGISTER_CVAR3("r_AnimeOutlineInternalFadeStart", CV_r_AnimeOutlineInternalFadeStart, 8.0f, VF_NULL,
	               "World-space distance where internal anime outlines begin fading; default is 8.");
	REGISTER_CVAR3("r_AnimeOutlineInternalFadeEnd", CV_r_AnimeOutlineInternalFadeEnd, 28.0f, VF_NULL,
	               "World-space distance where internal anime outlines reach minimum opacity; default is 28.");
	REGISTER_CVAR3("r_AnimeOutlineInternalMinOpacity", CV_r_AnimeOutlineInternalMinOpacity, 0.0f, VF_NULL,
	               "Internal outline opacity retained beyond the fade end distance.\n"
	               "0 removes distant internal details and 1 disables opacity fading; default is 0.");
	// End of Code Modification - Anime Internal Outline Distance Fade
	// End of Code Modification - Anime Outline Edge Controls
	// Code Modification - Anime Edge Highlight: This inverted silhouette is resolved inside the
	// existing Anime mask. Disabling it skips all additional neighborhood samples, while
	// r_AnimeOutline=0 also removes the parent mask and fullscreen pass entirely.
	DefineConstIntCVar3("r_AnimeEdgeHighlight", CV_r_AnimeEdgeHighlight, 1, VF_NULL,
	                    "Enables the material-controlled bright edge inside Anime silhouettes.\n"
	                    "0 skips all highlight neighborhood samples. 1 enables the effect (default).");
	REGISTER_CVAR3("r_AnimeEdgeHighlightWidth", CV_r_AnimeEdgeHighlightWidth, 25.0f, VF_NULL,
	               "Maximum edge-highlight width in pixels at the 2160p reference resolution.\n"
	               "The material Edge Highlight Width slider multiplies this value; default is 25.");
	REGISTER_CVAR3("r_AnimeEdgeHighlightOpacity", CV_r_AnimeEdgeHighlightOpacity, 1.0f, VF_NULL,
	               "Global edge-highlight opacity multiplied by each material's opacity; default is 1.");
	REGISTER_CVAR3("r_AnimeEdgeHighlightSoftness", CV_r_AnimeEdgeHighlightSoftness, 0.0f, VF_NULL,
	               "Controls the inward edge profile with one finishing control.\n"
	               "0 produces a sharp solid band and 1 produces the strongest inward gradient; default is 0.");
	REGISTER_CVAR3("r_AnimeEdgeHighlightColorR", CV_r_AnimeEdgeHighlightColorR, 1.0f, VF_NULL,
	               "Red component of the global edge-highlight color; default is 1.");
	REGISTER_CVAR3("r_AnimeEdgeHighlightColorG", CV_r_AnimeEdgeHighlightColorG, 1.0f, VF_NULL,
	               "Green component of the global edge-highlight color; default is 1.");
	REGISTER_CVAR3("r_AnimeEdgeHighlightColorB", CV_r_AnimeEdgeHighlightColorB, 1.0f, VF_NULL,
	               "Blue component of the global edge-highlight color; default is 1.");
	// End of Code Modification - Anime Edge Highlight
	// Code Modification - Anime Sharp Received Shadows: This affects only Anime
	// forward shading and does not enable the outline render list or fullscreen resolve.
	DefineConstIntCVar3("r_AnimeSharpReceivedShadows", CV_r_AnimeSharpReceivedShadows, 1, VF_NULL,
	                    "Enables clean cel-style reception of Sun and local-light shadow maps on Anime materials.\n"
	                    "0: use conventional filtered shadow attenuation on Anime.\n"
	                    "1: use the material Cast Shadow Blur/Sharpness and Face Shadow Tint controls (default).\n"
	                    "This is independent from r_AnimeOutline and has no shader cost for conventional PBR materials.");
	// Code Modification - Anime Spatial Shadow Stability: The global shadow mask changes when Time of Day
	// rotates the Sun or animates its PCF jitter radius. Cel thresholding magnifies those subpixel
	// changes, so Anime reconstructs current-frame spatial coverage before applying the cel edge.
	REGISTER_CVAR3("r_AnimeShadowStability", CV_r_AnimeShadowStability, 1.0f, VF_DUMPTODISK,
	               "Reduces Anime cast-shadow crawling while the Sun/Time of Day moves.\n"
	               "0: exact original Anime shadow resolve.\n"
	               "0..1: continuous current-frame spatial reconstruction; 1 uses the maximum 7x7 binomial resolve.\n"
	               "The maximum setting costs 49 current-frame mask taps per Anime Sun visibility evaluation.\n"
	               "No previous-frame texture is allocated or sampled.\n"
	               "This affects only Anime shading and never changes the shared Sun cascades or conventional PBR materials. Default is 1.");
	// End of Code Modification - Anime Spatial Shadow Stability
	// End of Code Modification - Anime Sharp Received Shadows
	REGISTER_CVAR3("r_AnimeOutlineSmoothSeams", CV_r_AnimeOutlineSmoothSeams, 0.8f, VF_NULL,
	               "Amount of narrow unwelded-seam suppression from 0 to 1.\n"
	               "0 preserves every detected exterior and internal outline.\n"
	               "1 applies complete normal-guided smoothing; default is 0.8.");
	// End of Code Modification - Anime Outline Controls


	DefineConstIntCVar3("r_DebugLayerEffect", CV_r_DebugLayerEffect, 0, VF_NULL,
	                    "Enables debug mode (independent from game code) for layer effects\n"
	                    "Usage: r_DebugLayerEffect [0/1/2/3/etc]\n"
	                    "Default is 0 (disabled). 1: 1st layer mode, etc");

	DefineConstIntCVar3("r_VrProjectionType", CV_r_VrProjectionType, 0, VF_REQUIRE_APP_RESTART,
	                    "Selects which modified projection to use for rendering\n"
	                    "Usage: r_VrProjectionType [0/1/2]\n"
	                    "0: none/planar (default)\n"
	                    "1: Nvidia Multi-Res Shading\n"
	                    "2: NVidia Lens-Matched Shading");

	DefineConstIntCVar3("r_VrProjectionPreset", CV_r_VrProjectionPreset, 0, VF_NULL,
	                    "Selects the quality preset for the modified projection\n"
	                    "Usage: r_VrProjectionPreset [0..8]\n"
	                    "0: full-resolution preset, can be used for quality testing\n"
	                    "1,2: desktop high and low quality presets\n"
	                    "3..5: Oculus Rift high..low quality presets\n"
	                    "6..8: HTC Vive high..low quality presets");

	DefineConstIntCVar3("r_stereoMirrorProjection", CV_r_stereoMirrorProjection, 1, VF_NULL,
	                    "Enables mirroring of MRS or LMS projection for the right eye\n"
	                    "Usage: r_LensMatchedRendering [0/1]\n"
	                    "Default is 1 (enabled).");

	REGISTER_CVAR3("r_Snow", CV_r_snow, 2, VF_NULL,
	               "Enables snow rendering\n"
	               "Usage: r_Snow [0/1/2]\n"
	               "0 - disabled\n"
	               "1 - enabled\n"
	               "2 - enabled with snow occlusion");

	DefineConstIntCVar3("r_SnowHalfRes", CV_r_snow_halfres, 0, VF_NULL,
	                    "When enabled, snow renders at half resolution to conserve fill rate.\n"
	                    "Usage: r_SnowHalfRes [0/1]\n"
	                    "0 - disabled\n"
	                    "1 - enabled\n");

	DefineConstIntCVar3("r_SnowDisplacement", CV_r_snow_displacement, 0, VF_NULL,
	                    "Enables displacement for snow accumulation\n"
	                    "Usage: r_SnowDisplacement [0/1]\n"
	                    "0 - disabled\n"
	                    "1 - enabled");

	DefineConstIntCVar3("r_SnowFlakeClusters", CV_r_snowFlakeClusters, 100, VF_NULL,
	                    "Number of snow flake clusters.\n"
	                    "Usage: r_SnowFlakeClusters [n]");

	// Code Modification - Ocean Wetness: Off by default, so the original frame does no new work.
	REGISTER_CVAR3("r_OceanWetness", CV_r_OceanWetness, 0, VF_NULL,
	               "Surfaces and characters touched by the ocean stay wet\n"
	               "and dry slowly from the top.\n"
	               "Usage: r_OceanWetness [0/1]\n"
	               "0 - off (original)\n"
	               "1 - on");
	// End of Code Modification - Ocean Wetness

	// Code Modification - Strand Hair CVars: Off by default, so the original frame allocates and draws nothing new.
	REGISTER_CVAR3("r_HairStrands", CV_r_HairStrands, 0, VF_NULL,
	               "Draws hair spawned with r_HairStrands_Spawn as\n"
	               "individual strands with smooth, order-independent\n"
	               "transparency (no MSAA/TAA needed).\n"
	               "Usage: r_HairStrands [0/1]\n"
	               "0 - off (original)\n"
	               "1 - on");
	REGISTER_CVAR3("r_HairStrands_KBuffer", CV_r_HairStrands_KBuffer, 16, VF_NULL,
	               "Nearest hair layers per pixel sorted exactly;\n"
	               "farther layers are merged into one average.\n"
	               "Each r_HairStrands_Tier caps it (4, 6, 8, 8).\n" // Code Modification - Strand Hair Resolve Speed
	               "Usage: r_HairStrands_KBuffer [1..16]");
	REGISTER_CVAR3("r_HairStrands_PPLLBudget", CV_r_HairStrands_PPLLBudget, 8, VF_NULL,
	               "Hair fragments kept per screen pixel on average\n"
	               "(memory: 16 bytes each, a quarter of the screen).\n"
	               "Usage: r_HairStrands_PPLLBudget [1..32]");
	REGISTER_CVAR3("r_HairStrands_MinPixelWidth", CV_r_HairStrands_MinPixelWidth, 1.0f, VF_NULL,
	               "Thinner strands are drawn this wide (pixels)\n"
	               "with their opacity lowered to keep the coverage.\n"
	               "Usage: r_HairStrands_MinPixelWidth [0.5..4]");
	REGISTER_CVAR3("r_HairStrands_CoverageCurve", CV_r_HairStrands_CoverageCurve, 0, VF_NULL,
	               "Falloff of the strand edge.\n"
	               "Usage: r_HairStrands_CoverageCurve [0/1]\n"
	               "0 - linear by distance to the centre line\n"
	               "1 - square root (softer, fuller strands)");
	REGISTER_CVAR3("r_HairStrands_TipFade", CV_r_HairStrands_TipFade, 1, VF_NULL,
	               "Fades every strand to transparent at its tip.\n"
	               "Usage: r_HairStrands_TipFade [0/1]");
	REGISTER_CVAR3("r_HairStrands_Debug", CV_r_HairStrands_Debug, 0, VF_NULL,
	               "Usage: r_HairStrands_Debug [0..4]\n"
	               "0 - off\n"
	               "1 - strands as debug lines\n"
	               "2 - hair layers per pixel (blue 1, red 16+)\n"
	               "3 - sun light reaching the hair (white lit, black shadowed)\n"
	               "4 - sky light reaching the hair (ambient occlusion)");
	REGISTER_CVAR3("r_HairStrands_TestMotion", CV_r_HairStrands_TestMotion, 0, VF_NULL,
	               "Moves the spawned hair for tests.\n"
	               "Usage: r_HairStrands_TestMotion [0..4]\n"
	               "0 - off\n"
	               "1 - walk, cruise and sudden stop\n"
	               "2 - head turn left/right\n"
	               "3 - jump\n"
	               "4 - wind gusts (sway)");
	REGISTER_CVAR3("r_HairStrands_Shadows", CV_r_HairStrands_Shadows, 1, VF_NULL,
	               "Sun shadows for strand hair: the sun cascades\n"
	               "shadow the hair, and a deep opacity map of the\n"
	               "hair shadows the hair itself and the scene.\n"
	               "Usage: r_HairStrands_Shadows [0/1]\n"
	               "0 - hair fully lit, no shadow passes");
	REGISTER_CVAR3("r_HairStrands_AO", CV_r_HairStrands_AO, 1, VF_NULL,
	               "Darkens the sky light inside thick hair by the\n"
	               "hair density seen from above.\n"
	               "Usage: r_HairStrands_AO [0/1]");
	REGISTER_CVAR3("r_HairStrands_Shading", CV_r_HairStrands_Shading, 1, VF_NULL,
	               "Strand hair shading model.\n"
	               "Usage: r_HairStrands_Shading [0/1]\n"
	               "0 - Kajiya-Kay, as the hair card shader\n"
	               "1 - fiber scattering: reflection, light through\n"
	               "    the hair (backlit tips) and second highlight");
	REGISTER_CVAR3("r_HairStrands_Simulation", CV_r_HairStrands_Simulation, 1, VF_NULL,
	               "Simulates the guide strands on the GPU (gravity, wind,\n"
	               "inertia, collision with the body) and moves every other\n"
	               "strand with its guide.\n"
	               "Usage: r_HairStrands_Simulation [0/1/2]\n"
	               "0 - rigid hair, no simulation buffers or passes\n"
	               "1 - stiff hair, only the tips swing\n"
	               // Code Modification - Strand Hair Flowing Physics: Opt-in mode, it costs more (sub-steps, three guides per point).
	               "2 - flowing hair: soft along its length, sub-steps,\n"
	               "    each strand blends its three nearest guides");
	               // End of Code Modification - Strand Hair Flowing Physics
	// Code Modification - Strand Hair Performance Defaults: High and the screen-size LOD by default, so the hair costs a
	// small share of the frame; Ultra and LOD 0 keep every strand at any distance.
	REGISTER_CVAR3("r_HairStrands_Tier", CV_r_HairStrands_Tier, 2, VF_NULL,
	               "Strand hair quality tier: the share of the strands drawn;\n"
	               "the strands drawn are wider, so the hair keeps its look.\n"
	               "Usage: r_HairStrands_Tier [0..3]\n"
	               "0 - low, 25% of the strands, no ambient occlusion map\n"
	               "1 - medium, 50%\n"
	               "2 - high, 75% (default)\n"
	               "3 - ultra, every strand");
	REGISTER_CVAR3("r_HairStrands_LOD", CV_r_HairStrands_LOD, 1, VF_NULL,
	               "Draws fewer, wider strands as the hair gets smaller on\n"
	               "screen, down to 5% of the strands.\n"
	               "Usage: r_HairStrands_LOD [0/1]\n"
	               "0 - the tier's strands at any distance\n"
	               "1 - fewer strands with the screen size (default)");
	// End of Code Modification - Strand Hair Performance Defaults
	// Code Modification - Strand Hair Tiled Raster
	// Code Modification - Strand Hair Opaque Cull
	REGISTER_CVAR3("r_HairStrands_OpaqueCull", CV_r_HairStrands_OpaqueCull, 0, VF_NULL,
	               "Skips the hair fragments hidden behind hair that was\n"
	               "already opaque at that place last frame (compute raster).\n"
	               "Slower for now: the per-fragment test costs more than\n"
	               "the fragments it skips.\n"
	               "Usage: r_HairStrands_OpaqueCull [0/1]\n"
	               "0 - every fragment is stored and resolved (default)\n"
	               "1 - hidden fragments are skipped");
	// End of Code Modification - Strand Hair Opaque Cull
	REGISTER_CVAR3("r_HairStrands_TiledRaster", CV_r_HairStrands_TiledRaster, 0, VF_NULL,
	               "Draws the strands tile by tile in group memory instead of\n"
	               "per-pixel fragment lists in video memory (slower on dense\n"
	               "hair for now).\n"
	               "Usage: r_HairStrands_TiledRaster [0/1]\n"
	               "0 - fragment lists and resolve (default)\n"
	               "1 - tiles");
	// End of Code Modification - Strand Hair Tiled Raster
	// Code Modification - Strand Hair Hardware Raster
	REGISTER_CVAR3("r_HairStrands_Raster", CV_r_HairStrands_Raster, 0, VF_NULL,
	               "How the strands are drawn into the fragment lists\n"
	               "(same look, the faster one is the default).\n"
	               "Usage: r_HairStrands_Raster [0/1]\n"
	               "0 - compute, one thread walks each segment (default)\n"
	               "1 - graphics card rasterizer");
	// End of Code Modification - Strand Hair Hardware Raster
	// Code Modification - Strand Hair Simulation Single Dispatch
	REGISTER_CVAR3("r_HairStrands_SimulationBatch", CV_r_HairStrands_SimulationBatch, 1, VF_NULL,
	               "Simulates the guides of up to 3 grooms in one dispatch\n"
	               "(flowing physics, same motion).\n"
	               "Usage: r_HairStrands_SimulationBatch [0/1]\n"
	               "0 - one dispatch per groom\n"
	               "1 - one dispatch per 3 grooms (default)");
	// End of Code Modification - Strand Hair Simulation Single Dispatch
	// Code Modification - Strand Hair Scene Lighting
	REGISTER_CVAR3("r_HairStrands_Probes", CV_r_HairStrands_Probes, 1, VF_NULL,
	               "Lights the hair with the environment probes of the tiled\n"
	               "shading, like the rest of the scene, times the hair's own\n"
	               "ambient occlusion.\n"
	               "Usage: r_HairStrands_Probes [0/1]\n"
	               "0 - ambient from the sky color only");
	REGISTER_CVAR3("r_HairStrands_LocalLights", CV_r_HairStrands_LocalLights, 1, VF_NULL,
	               "Lights the hair with the point and spot lights of the\n"
	               "tiled shading (no local light shadows on the hair).\n"
	               "Usage: r_HairStrands_LocalLights [0/1]\n"
	               "0 - sun and ambient only");
	REGISTER_CVAR3("r_HairStrands_Fog", CV_r_HairStrands_Fog, 1, VF_NULL,
	               "Applies the global and the volumetric fog to the hair at\n"
	               "its depth.\n"
	               "Usage: r_HairStrands_Fog [0/1]\n"
	               "0 - the hair is drawn without fog");
	// End of Code Modification - Strand Hair Scene Lighting
	HairStrands::RegisterCommands();
	// End of Code Modification - Strand Hair CVars

	REGISTER_CVAR3("r_Rain", CV_r_rain, 2, VF_NULL,
	               "Enables rain rendering\n"
	               "Usage: r_Rain [0/1/2]\n"
	               "0 - disabled"
	               "1 - enabled"
	               "2 - enabled with rain occlusion");

	REGISTER_CVAR3("r_RainAmount", CV_r_rainamount, 1.0f, VF_NULL,
	               "Sets rain amount\n"
	               "Usage: r_RainAmount");

	REGISTER_CVAR3("r_RainMaxViewDist", CV_r_rain_maxviewdist, 32.0f, VF_NULL,
	               "Sets rain max view distance\n"
	               "Usage: r_RainMaxViewDist");

	REGISTER_CVAR3("r_RainMaxViewDist_Deferred", CV_r_rain_maxviewdist_deferred, 40.f, VF_NULL,
	               "Sets maximum view distance (in meters) for deferred rain reflection layer\n"
	               "Usage: r_RainMaxViewDist_Deferred [n]");

	REGISTER_CVAR3("r_RainDistMultiplier", CV_r_rainDistMultiplier, 2.f, VF_NULL,
	               "Rain layer distance from camera multiplier");

	REGISTER_CVAR3("r_RainOccluderSizeTreshold", CV_r_rainOccluderSizeTreshold, 25.f, VF_NULL,
	               "Only objects bigger than this size will occlude rain");

	REGISTER_CVAR3("r_RainIgnoreNearest", CV_r_rain_ignore_nearest, 1, VF_NULL,
	               "Disables rain wet/reflection layer for nearest objects\n"
	               "Usage: r_RainIgnoreNearest [0/1]\n");

	REGISTER_CVAR3("r_RainDropsEffect", CV_r_RainDropsEffect, 1, VF_CHEAT,
	               "Enable RainDrops effect.\n"
	               "Usage: r_RainDropEffect [0/1/2]\n"
	               "0: force off\n"
	               "1: on (default)\n"
	               "2: on (forced)");

	REGISTER_CVAR3("r_SSReflections", CV_r_SSReflections, 0, VF_NULL,
	               "Glossy screen space reflections [0/1]\n");
	REGISTER_CVAR3("r_SSReflHalfRes", CV_r_SSReflHalfRes, 1, VF_NULL,
	               "Toggles rendering reflections in half resolution\n");
	REGISTER_CVAR3("r_SSReflDistance", CV_r_SSReflDistance, 0.25, VF_NULL,
	               "Maximum distance of SS raytrace in relation to far-plane.\n"
	               "Usage: r_SSReflDistance [0...1]\n"
	               "Default is 0.25, which is about 500m (further away content is fetched from cube-maps)");
	REGISTER_CVAR3("r_SSReflSamples", CV_r_SSReflSamples, 28, VF_NULL,
	               "Maximum number of samples taken within allowed distance, in addition to 4 always taken samples.\n"
	               "Usage: r_SSReflSamples [0...inf]\n"
	               "Default is 4+28, which is about 1 sample every 15m (with default distance of 500m)");

	REGISTER_CVAR3("r_ssdo", CV_r_ssdo, 1, VF_NULL, "Screen Space Directional Occlusion [0/1]\n");
	REGISTER_CVAR3("r_ssdoHalfRes", CV_r_ssdoHalfRes, 2, VF_NULL,
	               "Apply SSDO bandwidth optimizations\n"
	               "0 - Full resolution (not recommended)\n"
	               "1 - Use lower resolution depth\n"
	               "2 - Low res depth except for small camera FOVs to avoid artifacts\n"
	               "3 - Half resolution output");
	// Code Modification - Screen AO Direct Light: off by default; it cuts up to 70% of the occlusion on bright surfaces, so
	// the lit image showed only a fraction of what the AO view (and the ray traced AO) computes. 1 is the original behaviour.
	REGISTER_CVAR3("r_ssdoColorBleeding", CV_r_ssdoColorBleeding, 0, VF_NULL,
	               "Enables AO color bleeding to avoid overly dark occlusion on bright surfaces (requires tiled deferred shading)\n"
	               "Usage: r_ssdoColorBleeding [0/1]\n");
	REGISTER_CVAR3("r_ssdoRadius", CV_r_ssdoRadius, 1.2f, VF_NULL, "SSDO radius");
	REGISTER_CVAR3("r_ssdoRadiusMin", CV_r_ssdoRadiusMin, 0.04f, VF_NULL, "Min clamped SSDO radius");
	REGISTER_CVAR3("r_ssdoRadiusMax", CV_r_ssdoRadiusMax, 0.20f, VF_NULL, "Max clamped SSDO radius");
	REGISTER_CVAR3("r_ssdoAmountDirect", CV_r_ssdoAmountDirect, 2.0f, VF_NULL, "Strength of occlusion applied to light sources");
	REGISTER_CVAR3("r_ssdoAmountAmbient", CV_r_ssdoAmountAmbient, 1.0f, VF_NULL, "Strength of occlusion applied to probe irradiance");
	REGISTER_CVAR3("r_ssdoAmountReflection", CV_r_ssdoAmountReflection, 1.5f, VF_NULL, "Strength of occlusion applied to probe specular");
	// Code Modification - GTDO: Select the sampling method independently of the existing SSDO switch.
	// Code Modification - Independent Screen AO: SSDO (0) by default in every GI mode; GT-SSDO stays an option the user picks.
	REGISTER_CVAR3("r_ssdoMethod", CV_r_ssdoMethod, 0, VF_NULL,
	               "Selects how the directional occlusion is computed (requires r_ssdo)\n"
	               "0 - SSDO (default)\n"
	               // Code Modification - Single Screen Space AO: one occluder based method; 2 loads it for levels saved with the removed one.
	               "1 - GT-SSDO: circular occluders traced with a ray mask\n"
	               "2 - Same as 1 (the analytic occluder method was removed;\n"
	               "    kept so saved values still load)\n"
	               // End of Code Modification - Single Screen Space AO
	               "3 - Reference: brute force ray marching accumulated over frames\n"
	               "    (measurements only, needs AA disabled)\n"
	               // Code Modification - RTAO: The ray traced method shares the output of the screen space methods.
	               "4 - RTAO: rays traced against the triangle BVH near the camera,\n"
	               "    GT-SSDO beyond it (see r_RTAO_*)");
	               // End of Code Modification - RTAO
	REGISTER_CVAR3("r_ssdoDebug", CV_r_ssdoDebug, 0, VF_NULL,
	               "Replaces the final image with the directional occlusion buffer\n"
	               "1 - Visibility as applied to the ambient lighting\n"
	               "2 - Occlusion direction\n"
	               "3/4/5 - World position: high, middle and low byte\n"
	               "        of a 24 bit fixed point value (4096 m range)\n"
	               "6 - World space normal as stored in the GBuffer\n"
	               "9 - Constant 0.5 (calibration)");
	REGISTER_CVAR3("r_ssdoGTQuality", CV_r_ssdoGTQuality, 2, VF_NULL,
	               "Samples per pixel for r_ssdoMethod 1 (GT-SSDO)\n"
	               "0 - 8 samples\n"
	               "1 - 12 samples\n"
	               "2 - 16 samples\n"
	               "3 - 24 samples\n"
	               "4 - 32 samples");
	REGISTER_CVAR3("r_ssdoGTRays", CV_r_ssdoGTRays, 32, VF_NULL,
	               "Unused: drove the removed analytic occluder method\n"
	               "(kept so saved configs still load)"); // Code Modification - Single Screen Space AO
	REGISTER_CVAR3("r_ssdoGTPattern", CV_r_ssdoGTPattern, 0, VF_NULL,
	               "Interleaved sampling pattern for r_ssdoMethod 1 (GT-SSDO)\n"
	               "0 - Automatic (4x4 with r_ssdoGTTemporal, otherwise 16x16)\n"
	               "1 - 4x4 pattern with one filter pass\n"
	               "2 - 16x16 pattern with two filter passes");
	// Code Modification - Single Screen Space AO: the analytic occluder method that read this was removed.
	REGISTER_CVAR3("r_ssdoGTOverlap", CV_r_ssdoGTOverlap, 2, VF_NULL,
	               "Unused: drove the removed analytic occluder method\n"
	               "(kept so saved configs still load)");
	REGISTER_CVAR3("r_ssdoGTTemporal", CV_r_ssdoGTTemporal, 1, VF_NULL,
	               "Accumulates r_ssdoMethod 1 (GT-SSDO) over frames,\n"
	               "reprojected with the depth buffer (works without temporal AA)\n"
	               "Usage: r_ssdoGTTemporal [0/1]");
	REGISTER_CVAR3("r_ssdoGTTemporalFrames", CV_r_ssdoGTTemporalFrames, 16, VF_NULL,
	               "Length of the temporal accumulation in frames [1..64].\n"
	               "Longer is smoother, but reacts slower to moving objects");
	// Code Modification - CTAO Stable History: the ray count of GT-SSDO varies strongly from frame to frame, so a still view of
	// the same history length shimmered. 0 keeps the original history length.
	REGISTER_CVAR3("r_ssdoCTAOStableHistory", CV_r_ssdoCTAOStableHistory, 1, VF_NULL,
	               "Accumulates r_ssdoMethod 1 (GT-SSDO) over twice\n"
	               "r_ssdoGTTemporalFrames while the view holds still,\n"
	               "back to r_ssdoGTTemporalFrames as it moves\n"
	               "(removes the shimmer of a still view)\n"
	               "Usage: r_ssdoCTAOStableHistory [0/1]");
	// End of Code Modification - CTAO Stable History
	// Code Modification - Screen AO Motion History: the camera-only reprojection left the history of whatever was at a place
	// before on moving objects, and the contact shadow of an object trailed behind it. 0 returns to that behaviour.
	// Code Modification - Screen AO Direct Light: the final image darkens like the AO view; 0 is the original look.
	REGISTER_CVAR3("r_ssdoDirectLightAO", CV_r_ssdoDirectLightAO, 1.0f, VF_NULL,
	               "How much the screen space AO also darkens direct lights and the sun,\n"
	               "with the r_ssdoAmountAmbient curve [0..1]\n"
	               "0 - Original: direct lights only lose the light that comes\n"
	               "    from the direction of the occluders\n"
	               "1 - Direct light is darkened like the indirect light,\n"
	               "    so the final image matches the AO view (default)");
	// End of Code Modification - Screen AO Direct Light
	REGISTER_CVAR3("r_ssdoGTMotionHistory", CV_r_ssdoGTMotionHistory, 1, VF_NULL,
	               "History of r_ssdoMethod 1 (GT-SSDO) under motion\n"
	               "0 - Camera-only reprojection and depth test (previous behaviour)\n"
	               "1 - Also follows moving objects through the velocity buffer\n"
	               "    and clips the history to the neighbourhood of the current frame,\n"
	               "    which removes the trails of moving objects\n"
	               "    and their contact shadows");
	// End of Code Modification - Screen AO Motion History
	REGISTER_CVAR3("r_ssdoGTDetail", CV_r_ssdoGTDetail, 2.0f, VF_NULL,
	               "Occlusion of the detail in normal maps for r_ssdoMethod 1 (GT-SSDO)\n"
	               "A surface whose shading normal is tilted against the geometry\n"
	               "sees less of the hemisphere, the geometry itself covers the rest.\n"
	               "1 = the analytic amount\n"
	               "2 = about as strong as what the native SSDO shows\n"
	               "0 = turns it off");
	// Code Modification - Independent Screen AO: 3 m keeps distant contacts visible; the original default was 1.5.
	REGISTER_CVAR3("r_ssdoGTRadius", CV_r_ssdoGTRadius, 3.0f, VF_NULL, "World space radius in meters for r_ssdoMethod 1 to 3");
	REGISTER_CVAR3("r_ssdoGTMaxScreenRadius", CV_r_ssdoGTMaxScreenRadius, 0.2f, VF_NULL,
	               "Max radius on screen as a fraction of the screen height\n"
	               "for r_ssdoMethod 1 to 3");
	// Code Modification - Screen AO Min Screen Radius: 0 keeps the original behaviour.
	REGISTER_CVAR3("r_ssdoGTMinScreenRadius", CV_r_ssdoGTMinScreenRadius, 0.0f, VF_NULL,
	               "Min radius on screen as a fraction of the screen height\n"
	               "for r_ssdoMethod 1, keeps distant geometry shaded\n"
	               "0 = none");
	// End of Code Modification - Screen AO Min Screen Radius
	REGISTER_CVAR3("r_ssdoGTBackfaceBoost", CV_r_ssdoGTBackfaceBoost, 0.5f, VF_NULL,
	               "Enlarges back facing occluders to reduce light leaking\n"
	               "through thin geometry [0..1]");
	REGISTER_CVAR3("r_ssdoRefThickness", CV_r_ssdoRefThickness, 1.0f, VF_NULL,
	               "Assumed thickness in meters of the surfaces in the depth buffer\n"
	               "for r_ssdoMethod 3");
	REGISTER_CVAR3("r_ssdoRefFrames", CV_r_ssdoRefFrames, 256, VF_NULL, "Number of frames r_ssdoMethod 3 accumulates (16 rays per frame)");
	// End of Code Modification - GTDO

	// Code Modification - RTAO: All runtime switches; the defaults leave r_ssdoMethod 0 to 3 untouched.
	REGISTER_CVAR3("r_RTAO_Quality", CV_r_RTAO_Quality, 1, VF_NULL,
	               "Ray density of r_ssdoMethod 4\n"
	               "0 - Half resolution checkerboard (one ray per 8 pixels)\n"
	               "1 - Half resolution (one ray per 4 pixels, default)\n"
	               "2 - Full resolution");
	// Code Modification - RTAO Panel Defaults: radius, power, bias, fade and history length are the values the user picked
	// in the Performance Debug menu (2026-12-12).
	REGISTER_CVAR3("r_RTAO_Radius", CV_r_RTAO_Radius, 2.5f, VF_NULL,
	               "Length of the ambient occlusion rays of r_ssdoMethod 4\n"
	               "in meters (up to 250).\n"
	               "An occluder darkens by (1 - t / radius)^2 of its distance t,\n"
	               "so long rays give broad soft darkening.\n"
	               "Rays only find what the BVH holds (e_svoTI_BVH_MaxDistCam)");
	// End of Code Modification - RTAO Panel Defaults
	// Code Modification - RTAO Far Field: A second, long ray per traced cell (one cell in four per frame) beyond the near
	// radius, so long-range darkening does not cost the sharp contact occlusion of a short near ray.
	REGISTER_CVAR3("r_RTAO_FarRadius", CV_r_RTAO_FarRadius, 0.0f, VF_NULL,
	               "Far-field occlusion of r_ssdoMethod 4\n"
	               "Length in meters (up to 250) of a second ray\n"
	               "that starts where the r_RTAO_Radius ray ends.\n"
	               "Its visibility multiplies the near one.\n"
	               "0 - Off (default): no far rays, no far targets");
	// End of Code Modification - RTAO Far Field
	REGISTER_CVAR3("r_RTAO_ScreenTraces", CV_r_RTAO_ScreenTraces, 1, VF_NULL,
	               "1 = marches a few depth buffer steps before each BVH ray\n"
	               "    of r_ssdoMethod 4 and skips the BVH ray\n"
	               "    when they find an occluder\n"
	               "    (covers characters missing from the BVH and fine contact)\n"
	               "0 = traces the BVH only");
	REGISTER_CVAR3("r_RTAO_Denoiser", CV_r_RTAO_Denoiser, 1, VF_NULL,
	               "Denoiser of r_ssdoMethod 4\n"
	               "0 - None (temporal accumulation only)\n"
	               "1 - Temporal reprojection with an edge aware spatial filter (default)");
	// Code Modification - RTAO Adaptive Rays: Off by default so the measured path stays the default until compared.
	REGISTER_CVAR3("r_RTAO_AdaptiveRays", CV_r_RTAO_AdaptiveRays, 0, VF_NULL,
	               "Ray budget of r_ssdoMethod 4\n"
	               "0 - One ray per traced pixel every frame\n"
	               "1 - Converged pixels of fully open or fully occluded tiles\n"
	               "    trace every fourth frame; a change restores every ray");
	// End of Code Modification - RTAO Adaptive Rays
	// Code Modification - RTAO Screen Detail: Off by default: it costs one GT-SSDO pass per frame on top of the rays.
	REGISTER_CVAR3("r_RTAO_ScreenDetail", CV_r_RTAO_ScreenDetail, 0, VF_NULL,
	               "Small contact detail of r_ssdoMethod 4\n"
	               "A screen space method under the rays, the darker of both is kept\n"
	               "0 - Rays only once their history exists (GT-SSDO is skipped)\n"
	               "1 - GT-SSDO underneath (costs one GT-SSDO pass)\n"
	               "2 - SSDO underneath (costs one SSDO pass)\n"
	               "3 - Same as 1 (GT-SSDO was named CTAO before)");  // Code Modification - Single Screen Space AO
	// End of Code Modification - RTAO Screen Detail
	// Code Modification - RTAO Normal Detail: Off by default so the look of r_ssdoMethod 4 stays as it was.
	REGISTER_CVAR3("r_RTAO_NormalDetail", CV_r_RTAO_NormalDetail, 0, VF_NULL,
	               "Normal map relief for r_ssdoMethod 4 (the rays see the triangles only)\n"
	               "0 - Off\n"
	               "1 - The normal map term of GT-SSDO, strength r_ssdoGTDetail\n"
	               "    (a few depth reads per pixel)");
	// End of Code Modification - RTAO Normal Detail
	// Code Modification - RTAO Far Fallback: Off by default: it costs one GT-SSDO pass per frame, also where nothing is far.
	REGISTER_CVAR3("r_RTAO_FarFallback", CV_r_RTAO_FarFallback, 0, VF_NULL,
	               "Occlusion beyond the BVH reach for r_ssdoMethod 4\n"
	               "0 - Only the depth buffer steps there\n"
	               "    (GT-SSDO is skipped once the rays have a history)\n"
	               "1 - GT-SSDO keeps running and takes over beyond the reach\n"
	               "    (costs one GT-SSDO pass)");
	// End of Code Modification - RTAO Far Fallback
	// Code Modification - RTAO Max Distance
	REGISTER_CVAR3("r_RTAO_MaxDistance", CV_r_RTAO_MaxDistance, 0.0f, VF_NULL,
	               "Distance from the camera (m) up to which r_ssdoMethod 4 casts rays\n"
	               "0 - The whole BVH reach\n"
	               "    (r_RT_Reflections_MaxCameraDistance + MaxRayDistance - radius)\n"
	               "Larger values are limited to that reach");
	REGISTER_CVAR3("r_RTAO_MaxDistanceFade", CV_r_RTAO_MaxDistanceFade, 0.3f, VF_NULL,
	               "Part of the r_ssdoMethod 4 distance over which the rays fade out\n"
	               "at its end (0.01 - 1)");
	// End of Code Modification - RTAO Max Distance
	// Code Modification - RTAO Panel Controls: the defaults are the values the passes used before they had controls.
	REGISTER_CVAR3("r_RTAO_Power", CV_r_RTAO_Power, 0.7f, VF_NULL,
	               "Contrast of the r_ssdoMethod 4 occlusion\n"
	               "The visibility is raised to this power\n"
	               "1 = leaves it as traced");
	REGISTER_CVAR3("r_RTAO_Bias", CV_r_RTAO_Bias, 0.1f, VF_NULL,
	               "Distance (m) a r_ssdoMethod 4 ray skips before it can hit\n"
	               "Larger values ignore more self occlusion");
	REGISTER_CVAR3("r_RTAO_RaysPerPixel", CV_r_RTAO_RaysPerPixel, 1, VF_NULL,
	               "BVH rays per traced pixel for r_ssdoMethod 4 (1, 2 or 4)\n"
	               "Less noise, each ray adds its trace cost");
	REGISTER_CVAR3("r_RTAO_TemporalFrames", CV_r_RTAO_TemporalFrames, 1, VF_NULL,
	               "Frames the r_ssdoMethod 4 history accumulates (1 - 64)\n"
	               "Fewer react faster and show more noise");
	// Code Modification - RTAO Motion Response: with the camera moving the full history lagged behind and new surfaces
	// built up from single rays; 0 keeps that original path.
	REGISTER_CVAR3("r_RTAO_MotionResponse", CV_r_RTAO_MotionResponse, 1, VF_NULL,
	               "Makes the r_ssdoMethod 4 history follow camera motion\n"
	               "0 - Original history\n"
	               "1 - Default\n"
	               "The history shortens with the screen motion of each pixel,\n"
	               "rejects history from another surface with a depth test\n"
	               "that is tighter on surfaces facing the camera,\n"
	               "and a pixel without enough history averages the rays\n"
	               "of its neighbours on the same surface instead of using one ray.\n"
	               "A still camera keeps the full r_RTAO_TemporalFrames history");
	// End of Code Modification - RTAO Motion Response
	REGISTER_CVAR3("r_RTAO_NormalDetailStrength", CV_r_RTAO_NormalDetailStrength, 2.0f, VF_NULL,
	               "Strength of the normal map term of r_RTAO_NormalDetail\n"
	               "(2 is the r_ssdoGTDetail default it used before)");
	REGISTER_CVAR3("r_RTAO_CombinedStrength", CV_r_RTAO_CombinedStrength, 1.0f, VF_NULL,
	               "How much the screen space partner of r_RTAO_ScreenDetail\n"
	               "darkens on top of the rays (0 - 1)\n"
	               "1 = keeps the darker of both");
	// End of Code Modification - RTAO Panel Controls
	REGISTER_CVAR3("r_RTAO_Backend", CV_r_RTAO_Backend, -1, VF_NULL,
	               "Ray tracing backend of r_ssdoMethod 4\n"
	               "-1 - Follow r_RT_Reflections_Backend (default)\n"
	               "0 - Software BVH walk (not available yet: screen traces with GT-SSDO)\n"
	               "1 - DXR inline ray queries (DX12)");
	// Code Modification - Display Info Lighting Status: What r_ssdoMethod 4 really ran last frame, for r_DisplayInfo and menus.
	REGISTER_CVAR3("r_RTAO_ActiveState", CV_r_RTAO_ActiveState, -1, VF_READONLY,
	               "State of r_ssdoMethod 4 in the last frame (read-only)\n"
	               "-1 - Not requested or not on DX12\n"
	               "1 - DXR passes still compiling, GT-SSDO shown\n"
	               "2 - DXR passes not available, GT-SSDO shown\n"
	               "3 - Triangle BVH not ready, depth buffer steps with GT-SSDO\n"
	               "4 - DXR ray queries against the triangle BVH, GT-SSDO beyond them");
	// End of Code Modification - Display Info Lighting Status
	REGISTER_CVAR3("r_RTAO_ReleaseOnDisable", CV_r_RTAO_ReleaseOnDisable, 0, VF_NULL,
	               "1 = frees the targets of r_ssdoMethod 4\n"
	               "    as soon as another method is selected\n"
	               "0 = keeps them so switching back is instant");
	REGISTER_CVAR3("r_RTAO_Debug", CV_r_RTAO_Debug, 0, VF_NULL,
	               "Writes a diagnostic of r_ssdoMethod 4 into the occlusion buffer\n"
	               "(view it with r_ssdoDebug 1)\n"
	               "1 - Raw ray results\n"
	               "2 - Denoised ray traced visibility without the GT-SSDO fade\n"
	               "3 - Pixels that cast a BVH ray (dark)\n"
	               "4 - BVH state: dark while it is not ready\n"
	               "5 - Tile classification: open bright, occluded black,\n"
	               "    filtered (mixed) grey\n"
	               "6 - The screen space partner alone (r_RTAO_ScreenDetail),\n"
	               "    before it is combined"); // Code Modification - RTAO Debug Screen Space
	// End of Code Modification - RTAO

	REGISTER_CVAR3("r_DepthOfField", CV_r_dof, DOF_DEFAULT_VAL, VF_NULL,
	               "Enables depth of field.\n"
	               "Usage: r_DepthOfField [0/1/2]\n"
	               "Default is 0 (disabled). 1 enables, 2 hdr time of day dof enabled");

	REGISTER_CVAR3("r_DepthOfFieldMode", CV_r_DofMode, 1, VF_NULL,
	               "Selects DOF implementation (0: sprite-based, 1: gather-based).\n");

	REGISTER_CVAR3("r_dofMinZ", CV_r_dofMinZ, 0.0f, VF_NULL,
	               "Set dof min z distance, anything behind this distance will get out focus. (good default value 0.4) \n");

	REGISTER_CVAR3("r_dofMinZScale", CV_r_dofMinZScale, 0.0f, VF_NULL,
	               "Set dof min z out of focus strenght (good default value - 1.0f)\n");

	REGISTER_CVAR3("r_dofMinZBlendMult", CV_r_dofMinZBlendMult, 1.0f, VF_NULL,
	               "Set dof min z blend multiplier (bigger value means faster blendind transition)\n");

	REGISTER_CVAR3("r_DepthOfFieldDilation", CV_r_dofDilation, 1.0f, VF_NULL,
	               "Sets dilation width to reduce ghosting artifacts on near objects (can introduce other artifacts)\n");

	REGISTER_CVAR3("r_DepthOfFieldBokehQuality", CV_r_DofBokehQuality, 0, VF_NULL,
	               "Sets depth of field bokeh quality (samples multiplier).\n"
	               "Usage: r_DepthOfFieldBokeh [0/1/etc]\n"
	               "Default is 0: ingame quality, 1: high quality mode");

	DefineConstIntCVar3("r_DebugLightVolumes", CV_r_DebugLightVolumes, 0, VF_NULL,
	                    "0=Disable\n"
	                    "1=Enable\n"
	                    "Usage: r_DebugLightVolumes[0/1]");

	REGISTER_CVAR3("r_ShadowsBias", CV_r_ShadowsBias, 0.00008f, VF_DUMPTODISK, //-0.00002
	               "Select shadow map blurriness if r_ShadowsBias is activated.\n"
	               "Usage: r_ShadowsBias [0.1 - 16]");

	REGISTER_CVAR3("r_ShadowsAdaptionRangeClamp", CV_r_ShadowsAdaptionRangeClamp, 0.02f, VF_DUMPTODISK, //-0.00002
	               "maximum range between caster and reciever to take into account.\n"
	               "Usage: r_ShadowsAdaptionRangeClamp [0.0 - 1.0], default 0.01");

	REGISTER_CVAR3("r_ShadowsAdaptionSize", CV_r_ShadowsAdaptionSize, 0.3f, VF_DUMPTODISK, //-0.00002
	               "Select shadow map blurriness if r_ShadowsBias is activated.\n"
	               "Usage: r_ShadowsAdaptoinSize [0 for none - 10 for rapidly changing]");

	REGISTER_CVAR3("r_ShadowsAdaptionMin", CV_r_ShadowsAdaptionMin, 0.35f, VF_DUMPTODISK, //-0.00002
	               "starting kernel size, to avoid blocky shadows.\n"
	               "Usage: r_ShadowsAdaptionMin [0.0 for blocky - 1.0 for blury], 0.35 is default");

	REGISTER_CVAR3("r_ShadowsParticleKernelSize", CV_r_ShadowsParticleKernelSize, 1.f, VF_DUMPTODISK,
	               "Blur kernel size for particles shadows.\n"
	               "Usage: r_ShadowsParticleKernelSize [0.0 hard edge - x for blur], 1. is default");

	REGISTER_CVAR3("r_ShadowsParticleJitterAmount", CV_r_ShadowsParticleJitterAmount, 0.5f, VF_DUMPTODISK,
	               "Amount of jittering for particles shadows.\n"
	               "Usage: r_ShadowsParticleJitterAmount [x], 0.5 is default");

	REGISTER_CVAR3("r_ShadowsParticleAnimJitterAmount", CV_r_ShadowsParticleAnimJitterAmount, 1.f, VF_DUMPTODISK,
	               "Amount of animated jittering for particles shadows.\n"
	               "Usage: r_ShadowsParticleJitterAmount [x], 1. is default");

	REGISTER_CVAR3("r_ShadowsParticleNormalEffect", CV_r_ShadowsParticleNormalEffect, 1.f, VF_DUMPTODISK,
	               "Shadow taps on particles affected by normal and intensity (breaks lines and uniformity of shadows).\n"
	               "Usage: r_ShadowsParticleNormalEffect [x], 1. is default");

	REGISTER_CVAR3_CB("r_ShadowsCache", CV_r_ShadowsCache, 0, VF_NULL,
	                  "Replace all sun cascades above cvar value with cached (static) shadow map:\n"
	                  "0=no cached shadows,\n"
	                  "1=replace first cascade and up\n"
	                  "2=replace second cascade and up,...",
	                  OnChange_CachedShadows);

	REGISTER_CVAR3("r_ShadowsCacheFormat", CV_r_ShadowsCacheFormat, 1, VF_NULL,
	               "0=use D32 texture format for shadow cache\n"
	               "1=use D16 texture format for shadow cache\n");

	REGISTER_STRING_CB("r_ShadowsCacheResolutions", "", VF_RENDERER_CVAR,
	                   "Shadow cache resolution per cascade.\n",
	                   OnChange_CachedShadows);

	REGISTER_CVAR3("r_ShadowsNearestMapResolution", CV_r_ShadowsNearestMapResolution, 4096, VF_REQUIRE_APP_RESTART,
	               "Nearest shadow map resolution. Default: 4096");

	REGISTER_CVAR3("r_ShadowsScreenSpace", CV_r_ShadowsScreenSpace, 0, VF_NULL,
	               "Include screen space tracing into shadow computations\n"
	               "Helps reducing artifacts caused by limited shadow map resolution and biasing");

	REGISTER_CVAR3("r_ShadowsScreenSpaceLength", CV_r_ShadowsScreenSpaceLength, 0.03f, VF_NULL,
	               "Controls the tracing length of Screen Space Shadows");

	// Code Modification - Sun Shadow Mode: 0 by default so the original cascade filter stays unchanged.
	REGISTER_CVAR3("r_ShadowsSunMode", CV_r_ShadowsSunMode, 0, VF_NULL,
	               "Sun shadow mode\n"
	               "0 - Original filter (default)\n"
	               "1 - Soft shadows: sharp at contact,\n"
	               "    wider with distance to the occluder\n"
	               "2 - Ray traced near the camera (DX12),\n"
	               "    soft or original filter beyond\n"
	               "    (DX11 and while loading: runs as 1)\n"
	               "Softness follows the Time of Day\n"
	               "Shadow jittering value");
	REGISTER_CVAR3("r_ShadowsSunModeActiveState", CV_r_ShadowsSunModeActiveState, -1, VF_READONLY,
	               "Sun shadow mode used last frame (read-only)\n"
	               "0 - Original, 1 - Soft, 2 - Ray traced\n"
	               "3 - Ray tracing preparing, soft shown\n"
	               "4 - Ray tracing unavailable, soft shown");
	// End of Code Modification - Sun Shadow Mode
	// Code Modification - RT Sun Shadows: Only read in r_ShadowsSunMode 2.
	REGISTER_CVAR3("r_RTShadows_Quality", CV_r_RTShadows_Quality, 0, VF_NULL,
	               "Ray traced sun shadow resolution\n"
	               "(r_ShadowsSunMode 2)\n"
	               "0 - Half resolution, edges refined (default)\n"
	               "1 - Full resolution");
	REGISTER_CVAR3("r_RTShadows_FarFilter", CV_r_RTShadows_FarFilter, 1, VF_NULL,
	               "Sun shadow filter beyond the ray traced range\n"
	               "(r_ShadowsSunMode 2)\n"
	               "0 - Original filter\n"
	               "1 - Soft shadows (default)");
	REGISTER_CVAR3("r_RTShadows_MaxDistance", CV_r_RTShadows_MaxDistance, 0.0f, VF_NULL,
	               "Ray traced sun shadow range in metres\n"
	               "(r_ShadowsSunMode 2)\n"
	               "0 - Same as the ray traced reflections (default)\n"
	               "Longer ranges add instances to the\n"
	               "ray tracing scene (CPU and memory)");
	// End of Code Modification - RT Sun Shadows

	DefineConstIntCVar3("r_ShadowTexFormat", CV_r_shadowtexformat, 0, VF_NULL,
	                    "0=use D32 texture format for depth map\n"
	                    "1=use D16 texture format for depth map\n"
	                    "2=use D24S8 texture format for depth map\n"
	                    "Usage: r_ShadowTexFormat [0-2]");

	DefineConstIntCVar3("r_ShadowsMask", CV_r_ShadowsMask, 1, VF_CHEAT,
	                    "Controls screen space calculation of shadow contribution"
	                    "0=off\n"
	                    "1=all shadow casting lights\n"
	                    "2=sun only\n"
	                    "3=point lights only\n"
	                    "Usage: r_ShadowsMask [0/1/2/3]");

	DefineConstIntCVar3("r_ShadowsMaskResolution", CV_r_ShadowsMaskResolution, 0, VF_INVISIBLE,
	                    "0=per pixel shadow mask\n"
	                    "1=horizontal half resolution shadow mask\n"
	                    "2=horizontal and vertical half resolution shadow mask\n"
	                    "Usage: r_ShadowsMaskResolution [0/1/2]");

	DefineConstIntCVar3("r_CBufferUseNativeDepth", CV_r_CBufferUseNativeDepth, CBUFFER_NATIVE_DEPTH_DEAFULT_VAL, VF_NULL,
	                    "1= enable, 0 = disable\n"
	                    "Usage: r_CBufferUseNativeDepth [0/1]");

	DefineConstIntCVar3("r_ShadowMaskStencilPrepass", CV_r_ShadowMaskStencilPrepass, 0, VF_NULL,
	                    "1=Run explicit stencil prepass for shadow mask generation (as opposed to merged stencil/sampling passes)");

	REGISTER_CVAR3("r_ShadowsPCFiltering", CV_r_ShadowsPCFiltering, 1, VF_NULL,
	               "1=use PCF for shadows\n"
	               "Usage: r_ShadowsPCFiltering [0/1]");
	REGISTER_CVAR3_CB("r_ShadowJittering", CV_r_shadow_jittering, 3.4f, VF_NULL,
	                  "Shadow map jittering radius.\n"
	                  "In PC the only use of this cvar is to instantly see the effects of diferent jittering values,\n"
	                  "because any value set here will be overwritten by ToD animation (only in PC) as soon as ToD changes.\n"
	                  "Usage: r_ShadowJittering [0=off]", OnChangeShadowJitteringCVar);
	DefineConstIntCVar3("r_DebugLights", CV_r_debuglights, 0, VF_CHEAT,
	                    "Display dynamic lights for debugging.\n"
	                    "Usage: r_DebugLights [0/1/2/3]\n"
	                    "Default is 0 (off). Set to 1 to display centers of light sources,\n"
	                    "or set to 2 to display light centers and attenuation spheres, 3 to get light properties to the screen");
	DefineConstIntCVar3("r_ShadowsGridAligned", CV_r_ShadowsGridAligned, 1, VF_DUMPTODISK,
	                    "Selects algorithm to use for shadow mask generation:\n"
	                    "0 - Disable shadows snapping\n"
	                    "1 - Enable shadows snapping");
	DefineConstIntCVar3("r_ShadowGenDepthClip", CV_r_ShadowGenDepthClip, 1, VF_NULL,
	                    "0=disable shadow gen depth clipping, 1=enable shadow gen depth clipping");
	DefineConstIntCVar3("r_ShadowMapsUpdate", CV_r_ShadowMapsUpdate, 1, VF_NULL,
	                    "0=disable shadow map updates, 1=enable shadow map updates");
	DefineConstIntCVar3("r_ShadowPoolMaxFrames", CV_r_ShadowPoolMaxFrames, 30, VF_NULL,
	                    "Maximum number of frames a shadow can exist in the pool");
	REGISTER_CVAR3("r_ShadowPoolMaxTimeslicedUpdatesPerFrame", CV_r_ShadowPoolMaxTimeslicedUpdatesPerFrame, 1, VF_NULL,
	               "Max number of time sliced shadow pool updates allowed per frame");
	REGISTER_CVAR3("r_ShadowCastingLightsMaxCount", CV_r_ShadowCastingLightsMaxCount, 12, VF_REQUIRE_APP_RESTART,
	               "Maximum number of simultaneously visible shadow casting lights");

	REGISTER_CVAR3_CB("r_ShadowsLocalLightsLinearizeDepth", CV_r_ShadowsLocalLightsLinearizeDepth, 1, VF_CHEAT,
	                  "Usage: e_ShadowsLocalLightsLinearizeDepth [0-1]\n"
	                  "Changes how depth by local lights will be output for shadow mapping\n"
	                  "0=output non-linear depth\n"
	                  "1=output linear depth (default)\n",
	                  OnChange_CV_r_ShadowsLocalLightsLinearizeDepth);

	REGISTER_CVAR3("e_ShadowsPoolSize", CV_e_ShadowsPoolSize, 2048, VF_NULL,
		"Set size of shadow pool (e_ShadowsPoolSize*e_ShadowsPoolSize)");

#if !CRY_RENDERER_VULKAN
	REGISTER_CVAR3_CB("r_HeightMapAO", CV_r_HeightMapAO, 1, VF_NULL,
	                  "Large Scale Ambient Occlusion based on height map approximation of the scene\n"
	                  "0=off\n"
	                  "1=quarter resolution\n"
	                  "2=half resolution\n"
	                  "3=full resolution", OnChange_CachedShadows);
	REGISTER_CVAR3("r_HeightMapAOAmount", CV_r_HeightMapAOAmount, 1.0f, VF_NULL,
	               "Height Map Ambient Occlusion Amount");
	REGISTER_CVAR3_CB("r_HeightMapAOResolution", CV_r_HeightMapAOResolution, 2048, VF_NULL,
	                  "Texture resolution of the height map used for HeightMapAO", OnChange_CachedShadows);
	REGISTER_CVAR3_CB("r_HeightMapAORange", CV_r_HeightMapAORange, 1000.f, VF_NULL,
	                  "Range of height map AO around viewer in meters", OnChange_CachedShadows);
#endif

	REGISTER_CVAR3("r_RenderMeshHashGridUnitSize", CV_r_RenderMeshHashGridUnitSize, .5f, VF_NULL, "Controls density of render mesh triangle indexing structures");

	DefineConstIntCVar3("r_ShowDynTextures", CV_r_showdyntextures, 0, VF_NULL,
	                    "Display a dyn. textures, filtered by r_ShowDynTexturesFilter\n"
	                    "Usage: r_ShowDynTextures 0/1/2\n"
	                    "Default is 0. Set to 1 to show all dynamic textures or 2 to display only the ones used in this frame\n"
	                    "Textures are sorted by memory usage");

	REGISTER_CVAR3("r_ShowDynTexturesMaxCount", CV_r_ShowDynTexturesMaxCount, 36, VF_NULL,
	               "Allows to adjust number of textures shown on the screen\n"
	               "Usage: r_ShowDynTexturesMaxCount [1...36]\n"
	               "Default is 36");

	CV_r_ShowDynTexturesFilter = REGISTER_STRING("r_ShowDynTexturesFilter", "*", VF_NULL,
	                                             "Usage: r_ShowDynTexturesFilter *end\n"
	                                             "Usage: r_ShowDynTexturesFilter *mid*\n"
	                                             "Usage: r_ShowDynTexturesFilter start*\n"
	                                             "Default is *. Set to 'pattern' to show only specific textures (activate r_ShowDynTextures)");

	CV_r_ShaderCompilerServer = REGISTER_STRING("r_ShaderCompilerServer", "localhost", VF_NULL,
	                                            "Usage: r_ShaderCompilerServer <ip;ip;ip;...> \n"
	                                            "Default is localhost ");

	CV_r_ShaderCompilerFolderName = REGISTER_STRING("r_ShaderCompilerFolderName", "", VF_NULL,
	                                                "Usage: r_ShaderCompilerFolderName foldername \n"
	                                                "Default is empty. This overwrites the default path of using the game directory name when storing shader caches.");

	CV_r_ShaderCompilerFolderSuffix = REGISTER_STRING("r_ShaderCompilerFolderSuffix", "", VF_NULL,
	                                                  "Usage: r_ShaderCompilerFolderSuffix suffix \n"
	                                                  "Default is empty. Set to some other value to append this suffix to the sys_game_folder when compiling shaders");

	{
		const SFileVersion& ver = gEnv->pSystem->GetFileVersion();

		char versionString[128];
		memset(versionString, 0, sizeof(versionString));
		sprintf(versionString, "Build Version: %d.%d.%d.%d", ver[3], ver[2], ver[1], ver[0]);

		CV_r_ShaderEmailTags = REGISTER_STRING("r_ShaderEmailTags", versionString, VF_NULL,
		                                       "Adds optional tags to shader error emails e.g. own name or build run\n"
		                                       "Usage: r_ShaderEmailTags \"some set of tags or text\" \n"
		                                       "Default is build version ");
	}

	{
		CV_r_ShaderEmailCCs = REGISTER_STRING("r_ShaderEmailCCs", "", VF_NULL,
		                                      "Adds optional CC addresses to shader error emails\n"
		                                      "Default is empty ");
	}

	REGISTER_CVAR3("r_ShaderCompilerPort", CV_r_ShaderCompilerPort, 61453, VF_NULL,
	               "set user defined port of the shader compile server.\n"
	               "Usage: r_ShaderCompilerPort 61453 #\n"
	               "Default is 61453");

	REGISTER_CVAR3("r_ShaderCompilerDontCache", CV_r_ShaderCompilerDontCache, 0, VF_NULL,
	               "Disables caching on server side.\n"
	               "Usage: r_ShaderCompilerDontCache 0 #\n"
	               "Default is 0");

	REGISTER_CVAR3("r_RC_AutoInvoke", CV_r_rc_autoinvoke, (gEnv->pSystem->IsDevMode() ? 1 : 0), VF_NULL,
	               "Enable calling the resource compiler (rc.exe) to compile assets at run-time if the date check\n"
	               "shows that the destination is older or does not exist.\n"
	               "Usage: r_RC_AutoInvoke 0 (default is 1)");

	DefineConstIntCVar3("r_NightVision", CV_r_NightVision, 2, VF_NULL,
	                    "Toggles nightvision enabling.\n"
	                    "Usage: r_NightVision [0/1]\n"
	                    "Default is 2 (HDR). "
	                    "Set to 1 (older version - kept for backward compatibility)"
	                    "Set to 3 to enable debug mode (force enabling)."
	                    "Set to 0 to completely disable nightvision. ");

	REGISTER_CVAR3("r_NightVisionFinalMul", CV_r_NightVisionFinalMul, 6.0f, VF_NULL,
	               "Set nightvision final color multiplier for fine tunning.\n");
	REGISTER_CVAR3("r_NightVisionBrightLevel", CV_r_NightVisionBrightLevel, 3.0f, VF_NULL,
	               "Set nightvision bloom brightlevel.\n");
	REGISTER_CVAR3("r_NightVisionSonarLifetime", CV_r_NightVisionSonarLifetime, 2.0f, VF_NULL,
	               "Set nightvision sonar hints lifetime.\n");
	REGISTER_CVAR3("r_NightVisionSonarMultiplier", CV_r_NightVisionSonarMultiplier, 0.2f, VF_NULL,
	               "Set nightvision sonar hints color multiplier.\n");
	REGISTER_CVAR3("r_NightVisionSonarRadius", CV_r_NightVisionSonarRadius, 32.0f, VF_NULL,
	               "Set nightvision sonar hints radius.\n");
	REGISTER_CVAR3("r_NightVisionCamMovNoiseAmount", CV_r_NightVisionCamMovNoiseAmount, 0.4f, VF_NULL,
	               "Set nightvision noise amount based on camera movement.\n");
	REGISTER_CVAR3("r_NightVisionCamMovNoiseBlendSpeed", CV_r_NightVisionCamMovNoiseBlendSpeed, 2.0f, VF_NULL,
	               "Set nightvision noise amount blend speed.\n");

	DefineConstIntCVar3("r_SonarVision", CV_r_SonarVision, 1, VF_NULL,
	                    "Toggles sonar vision enabling.\n"
	                    "Usage: r_SonarVision [0/1]\n"
	                    "Default is 1 (on). Set to 2 to enable debug mode (force enabling). Set to 0 to completely disable sonar vision modes.");

	DefineConstIntCVar3("r_ThermalVision", CV_r_ThermalVision, 1, VF_NULL,
	                    "Toggles termal vision enabling.\n"
	                    "Usage: r_ThermalVision [0/1]\n"
	                    "Default is 1 (on). Set to 2 to enable debug mode (force enabling). Set to 0 to completely disable termal vision modes.");

	REGISTER_CVAR3_DEV_ONLY("r_ThermalVisionViewDistance", CV_r_ThermalVisionViewDistance, 150.0f, VF_NULL,
	                        "Toggles thermal vision distance attenuation.\n"
	                        "Default is 150 (meters)");

	DefineConstIntCVar3("r_ThermalVisionViewCloakFrequencyPrimary", CV_r_ThermalVisionViewCloakFrequencyPrimary, 1, VF_NULL,
	                    "Sets thermal vision cloaked-object flicker primary frequency.\n"
	                    "Usage: r_ThermalVisionViewCloakFrequencyPrimary [1+]\n"
	                    "When looking at a refracting (cloaked) object sets the inverse frequency of the primary sine wave for the objects heat. Higher = slower");

	DefineConstIntCVar3("r_ThermalVisionViewCloakFrequencySecondary", CV_r_ThermalVisionViewCloakFrequencySecondary, 1, VF_NULL,
	                    "Sets thermal vision cloaked-object flicker secondary frequency.\n"
	                    "Usage: r_ThermalVisionViewCloakFrequencySecondary [1+]\n"
	                    "When looking at a refracting (cloaked) object sets the inverse frequency of the secondary sine wave for the objects heat. Higher = slower");

	REGISTER_CVAR3("r_ThermalVisionViewCloakFlickerMinIntensity", CV_r_ThermalVisionViewCloakFlickerMinIntensity, 1.0f, VF_NULL,
	               "Sets thermal vision cloaked-object flicker random min intensity.\n"
	               "Usage: r_ThermalVisionViewCloakFlickerMinIntensity [0.0+]\n"
	               "When looking at a refracting (cloaked) object sets the min scaling factor at which the object displays hot in thermal vision");

	REGISTER_CVAR3("r_ThermalVisionViewCloakFlickerMaxIntensity", CV_r_ThermalVisionViewCloakFlickerMaxIntensity, 1.0f, VF_NULL,
	               "Sets thermal vision cloaked-object flicker random max intensity.\n"
	               "Usage: r_ThermalVisionViewCloakFlickerMaxIntensity [0.0+]\n"
	               "When looking at a refracting (cloaked) object sets the min scaling factor at which the object displays hot in thermal vision");

	REGISTER_CVAR3("r_Refraction", CV_r_Refraction, 1, VF_NULL,
	               "Enables refraction.\n"
	               "Usage: r_Refraction [0/1]\n"
	               "Default is 1 (on). Set to 0 to disable.");

	DefineConstIntCVar3("r_RefractionPartialResolveMode", CV_r_RefractionPartialResolveMode, 2, VF_NULL,
	                    "Specifies mode of operation of partial screen resolves before refraction\n"
	                    "Usage: r_RefractionPartialResolveMode [0/1/2]\n"
	                    "0: Static approach: Single resolve pass before transparent forward pass.\n"
	                    "1: Simple iterative approach: Resolve pass before every refractive render items that requires resolve.\n"
	                    "2: Topological sorting of overlaping resolve regions (default)");
	DefineConstIntCVar3("r_RefractionPartialResolveMinimalResolveArea", CV_r_RefractionPartialResolveMinimalResolveArea, 0, VF_NULL,
	                    "Minimal resolve area, in pixels, required to inject a partial resolve (default: 0).");
	DefineConstIntCVar3("r_RefractionPartialResolveMaxResolveCount", CV_r_RefractionPartialResolveMaxResolveCount, 0, VF_NULL,
	                    "Provides an upper limit on partial screen resolves per render-items list.\n"
	                    "(Unlimited if a non-positive integer is provided)");
	DefineConstIntCVar3("r_RefractionPartialResolvesDebug", CV_r_RefractionPartialResolvesDebug, 0, VF_NULL,
	                    "Toggle refraction partial resolves debug display\n"
	                    "Usage: r_RefractionPartialResolvesDebug\n"
	                    "0: disable \n"
	                    "1: Statistics \n"
	                    "2: Bounding boxes \n");

	REGISTER_CVAR3("r_sunshafts", CV_r_sunshafts, SUNSHAFTS_DEFAULT_VAL, VF_NULL,
	               "Enables sun shafts.\n"
	               "Usage: r_sunshafts [0/1]\n"
	               "Default is 1 (on). Set to 0 to disable.");

	REGISTER_CVAR3_CB("r_PostProcessEffects", CV_r_PostProcess_CB, 1, VF_CHEAT,
	                  "Enables post processing special effects.\n"
	                  "Usage: r_PostProcessEffects [0/1/2]\n"
	                  "Default is 1 (enabled). 2 enables and displays active effects",
	                  OnChange_CV_r_PostProcess);
	CV_r_PostProcess = CV_r_PostProcess_CB;

	DefineConstIntCVar3("r_PostProcessParamsBlending", CV_r_PostProcessParamsBlending, 1, VF_NULL,
	                    "Enables post processing effects parameters smooth blending\n"
	                    "Usage: r_PostProcessEffectsParamsBlending [0/1]\n"
	                    "Default is 1 (enabled).");

	REGISTER_CVAR3("r_PostprocessParamsBlendingTimeScale", CV_r_PostprocessParamsBlendingTimeScale, 12.0f, VF_NULL,
	               "Sets post processing effects parameters smooth blending time scale\n"
	               "Usage: r_PostprocessParamsBlendingTimeScale [scale]\n"
	               "Default is 12.0f.");

	REGISTER_CVAR3("r_PostProcessFilters", CV_r_PostProcessFilters, 1, VF_NULL,
	               "Enables post processing special effects filters.\n"
	               "Usage: r_PostProcessEffectsFilters [0/1]\n"
	               "Default is 1 (enabled). 0 disabled");

	DefineConstIntCVar3("r_PostProcessGameFx", CV_r_PostProcessGameFx, 1, VF_CHEAT,
	                    "Enables post processing special effects game fx.\n"
	                    "Usage: r_PostProcessEffectsGameFx [0/1]\n"
	                    "Default is 1 (enabled). 0 disabled");

	REGISTER_CVAR3("r_PostProcessReset", CV_r_PostProcessReset, 0, VF_CHEAT,
	               "Enables post processing special effects reset.\n"
	               "Usage: r_PostProcessEffectsReset [0/1]\n"
	               "Default is 0 (disabled). 1 enabled");

	DefineConstIntCVar3("r_MergeShadowDrawcalls", CV_r_MergeShadowDrawcalls, 1, VF_NULL,
	                    "Enabled Merging of RenderChunks for ShadowRendering\n"
	                    "Default is 1 (enabled). 0 disabled");

	DefineConstIntCVar3("r_PostProcessHUD3D", CV_r_PostProcessHUD3D, 1, VF_NULL,
	                    "Toggles 3d hud post processing.\n"
	                    "Usage: r_PostProcessHUD3D [0/1]\n"
	                    "Default is 1 (post process hud enabled). 0 Disabled");

	DefineConstIntCVar3("r_PostProcessHUD3DDebugView", CV_r_PostProcessHUD3DDebugView, 0, VF_NULL,
	                    "Debug views for 3d hud post processing.\n"
	                    "Usage: CV_r_PostProcessHUD3DDebugView [0/1/2/3]\n"
	                    "Default is 0 (disabled). 1 Solid fill. 2 Wire frame. 3 Unwrap mesh onto flash texture");

	REGISTER_CVAR3("r_PostProcessHUD3DCache", CV_r_PostProcessHUD3DCache, 2, VF_CVARGRP_IGNOREINREALVAL, // Needs to be ignored from cvar group state otherwise some adv graphic options will show as custom when using multi GPU due to mgpu.cfg being reloaded after changing syspec and graphic options have changed
	               "Enables 3d hud caching overframes.\n"
	               "Usage: r_PostProcessHUD3DCache [0/1/2/3]\n"
	               "Default is 0 (disabled). 1 Cache every 1 frame. 2 Every 2 frames. Etc");

	// Code Modification - Render Thread Query Cache: Both switches return the same values as the original queries, only cheaper.
	REGISTER_CVAR3("r_DisplayChangeCachedBufferCount", CV_r_DisplayChangeCachedBufferCount, 0, VF_NULL,
	               "Per-frame display check reads the swap chain\n"
	               "buffer count stored at its last creation or\n"
	               "resize instead of asking DXGI every frame.\n"
	               "On DX12 that call can wait for the Present\n"
	               "of the submission thread. Same values.\n"
	               "0 = off (original), 1 = on"
	               );
	REGISTER_CVAR3("r_SvoCachedCVarLookup", CV_r_SvoCachedCVarLookup, 0, VF_NULL,
	               "The per-frame GI/ray tracing settings copy\n"
	               "on the render thread keeps the console\n"
	               "variable pointers found the first time\n"
	               "instead of ~170 lookups by name per frame.\n"
	               "Values are still read every frame.\n"
	               "0 = off (original), 1 = on"
	               );
	// End of Code Modification - Render Thread Query Cache

	REGISTER_CVAR3("r_PostProcessHUD3DShadowAmount", CV_r_PostProcessHUD3DShadowAmount, 1.7f, VF_NULL,
	               "Controls 3D HUD 'Shadow' Amount.\n"
	               "Usage: r_PostProcessHUD3DShadowAmount [> 0.0]\n"
	               "Default is 1.7f, higher = darker");

	REGISTER_CVAR3("r_PostProcessHUD3DGlowAmount", CV_r_PostProcessHUD3DGlowAmount, 1.0f, VF_NULL,
	               "Controls 3D HUD 'Glow' Amount.\n"
	               "Usage: r_PostProcessHUD3DGlowAmount [> 0.0]\n"
	               "Default is 1.0f, higher = more glow");

	DefineConstIntCVar3("r_PostProcessHUD3DStencilClear", CV_r_PostProcessHUD3DStencilClear, 1, VF_NULL,
	                    "Enables stencil clears for flash masks when rendering HUD in 3D post process.\n"
	                    "Usage: r_PostProcessHUD3DNoStencilClear [0/1]\n"
	                    "Default is 1 (enabled), 0 disabled");

	DefineConstIntCVar3("r_PostProcessNanoGlassDebugView", CV_r_PostProcessNanoGlassDebugView, 0, VF_NULL,
	                    "Debug views for Nano Glass post processing.\n"
	                    "Usage: CV_r_PostProcessNanoGlassDebugView [0/1]\n"
	                    "Default is 0 (disabled). 1 Wire frame.");

	REGISTER_CVAR3("r_ColorRangeCompression", CV_r_colorRangeCompression, 0, VF_NULL,
	               "Enables color range compression to account for the limited RGB range of TVs.\n"
	               "  0: Disabled (full extended range)\n"
	               "  1: Range 16-235\n");

	REGISTER_CVAR3("r_ColorGrading", CV_r_colorgrading, COLOR_GRADING_DEFAULT_VAL, VF_NULL,
	               "Enables color grading.\n"
	               "Usage: r_ColorGrading [0/1]");

	REGISTER_CVAR3("r_ColorGradingSelectiveColor", CV_r_colorgrading_selectivecolor, 1, VF_NULL,
	               "Enables color grading.\n"
	               "Usage: r_ColorGradingSelectiveColor [0/1]");

	DefineConstIntCVar3("r_ColorGradingLevels", CV_r_colorgrading_levels, 1, VF_NULL,
	                    "Enables color grading.\n"
	                    "Usage: r_ColorGradingLevels [0/1]");

	DefineConstIntCVar3("r_ColorGradingFilters", CV_r_colorgrading_filters, 1, VF_NULL,
	                    "Enables color grading.\n"
	                    "Usage: r_ColorGradingFilters [0/1]");

	REGISTER_CVAR3("r_ColorGradingCharts", CV_r_colorgrading_charts, 1, VF_NULL,
	               "Enables color grading via color charts.\n"
	               "Usage: r_ColorGradingCharts [0/1]");

	REGISTER_CVAR3("r_ColorGradingChartsCache", CV_r_ColorgradingChartsCache, 4, VF_CVARGRP_IGNOREINREALVAL, // Needs to be ignored from cvar group state otherwise some adv graphic options will show as custom when using multi GPU due to mgpu.cfg being reloaded after changing syspec and graphic options have changed
	               "Enables color grading charts update caching.\n"
	               "Usage: r_ColorGradingCharts [0/1/2/etc]\n"
	               "Default is 4 (update every 4 frames), 0 - always update, 1- update every other frame");

	REGISTER_CVAR3("r_DynTexMaxSize", CV_r_dyntexmaxsize, 48, VF_NULL, ""); // 48 Mb
	DefineConstIntCVar3("r_TexPreallocateAtlases", CV_r_texpreallocateatlases, TEXPREALLOCATLAS_DEFAULT_VAL, VF_NULL, "");

	DefineConstIntCVar3("r_TexPostponeLoading", CV_r_texpostponeloading, 1, VF_NULL, "");

	const int defaultbuffer_bank_size = 4;
	const int default_transient_bank_size = 4;
	const int default_cb_bank_size = 4;
	const int defaultt_cb_watermark = 64;
	const int defaultbuffer_pool_max_allocs = 0xfff0;
	const int defaultbuffer_pool_defrag = 0;

	REGISTER_CVAR3("r_buffer_banksize", CV_r_buffer_banksize, defaultbuffer_bank_size, VF_CHEAT, "the bank size in MB for buffer pooling");
	REGISTER_CVAR3("r_constantbuffer_banksize", CV_r_constantbuffer_banksize, default_cb_bank_size, VF_CHEAT, "the bank size in MB for constant buffers pooling");
	REGISTER_CVAR3("r_constantbuffer_watermarm", CV_r_constantbuffer_watermark, defaultt_cb_watermark, VF_CHEAT, "the threshold aftyer which constants buffers will reclaim memory");
	REGISTER_CVAR3("r_buffer_sli_workaround", CV_r_buffer_sli_workaround, 0, VF_NULL, "enable SLI workaround for buffer pooling");
	REGISTER_CVAR3("r_transient_pool_size", CV_r_transient_pool_size, default_transient_bank_size, VF_CHEAT, "the bank size in MB for the transient pool");
	DefineConstIntCVar3("r_buffer_enable_lockless_updates", CV_r_buffer_enable_lockless_updates, 1, VF_CHEAT, "enable/disable lockless buffer updates on platforms that support them");
	DefineConstIntCVar3("r_enable_full_gpu_sync", CV_r_enable_full_gpu_sync, 0, VF_CHEAT, "enable full gpu synchronization for debugging purposes on the every buffer I/O operation (debugging only)");
	REGISTER_CVAR3("r_buffer_pool_max_allocs", CV_r_buffer_pool_max_allocs, defaultbuffer_pool_max_allocs, VF_CHEAT, "the maximum number of allocations per buffer pool if defragmentation is enabled");
	REGISTER_CVAR3("r_buffer_pool_defrag_static", CV_r_buffer_pool_defrag_static, defaultbuffer_pool_defrag, VF_CHEAT, "enable/disable runtime defragmentation of static buffers");
	REGISTER_CVAR3("r_buffer_pool_defrag_dynamic", CV_r_buffer_pool_defrag_dynamic, defaultbuffer_pool_defrag, VF_CHEAT, "enable/disable runtime defragmentation of dynamic buffers");
	REGISTER_CVAR3("r_buffer_pool_defrag_max_moves", CV_r_buffer_pool_defrag_max_moves, 64, VF_CHEAT, "maximum number of moves the defragmentation system is allowed to perform per frame");

	REGISTER_CVAR3("r_TexMinAnisotropy", CV_r_texminanisotropy, 0, VF_REQUIRE_LEVEL_RELOAD,
	               "Specifies the minimum level allowed for anisotropic texture filtering.\n"
	               "0(default) means abiding by the filtering setting in each material, except possibly being capped by r_TexMaxAnisotropy.");
	REGISTER_CVAR3("r_TexMaxAnisotropy", CV_r_texmaxanisotropy, TEXMAXANISOTROPY_DEFAULT_VAL, VF_REQUIRE_LEVEL_RELOAD,
	               "Specifies the maximum level allowed for anisotropic texture filtering.");
	REGISTER_CVAR3("r_TexNoAnisoAlphaTest", CV_r_texNoAnisoAlphaTest, TEXNOANISOALPHATEST_DEFAULT_VAL, VF_DUMPTODISK,
	               "Disables anisotropic filtering on alpha-tested geometry like vegetation.\n");
	DefineConstIntCVar3("r_TexLog", CV_r_texlog, 0, VF_NULL,
	                    "Configures texture information logging.\n"
	                    "Usage:	r_TexLog #\n"
	                    "where # represents:\n"
	                    "	0: Texture logging off\n"
	                    "	1: Texture information logged to screen\n"
	                    "	2: All loaded textures logged to 'UsedTextures.txt'\n"
	                    "	3: Missing textures logged to 'MissingTextures.txt");
	DefineConstIntCVar3("r_TexNoLoad", CV_r_texnoload, 0, VF_NULL,
	                    "Disables loading of textures.\n"
	                    "Usage:	r_TexNoLoad [0/1]\n"
	                    "When 1 texture loading is disabled.");

	REGISTER_CVAR3("r_RenderTargetPoolSize", CV_r_rendertargetpoolsize, 0, VF_NULL,
	               "Size of pool for render targets in MB.\n"
	               "Default is 50(MB).");

#if CRY_PLATFORM_DURANGO
	REGISTER_CVAR3("r_TexturesStagingRingEnabled", CV_r_TexturesStagingRingEnabled, 0, VF_REQUIRE_APP_RESTART,
		"Enable the durango texture staging ringbuffer, disabled by default\n");
	int nDefaultTexStagingRingSize = 128;
	REGISTER_CVAR3("r_TexturesStagingRingSize", CV_r_TexturesStagingRingSize, nDefaultTexStagingRingSize, VF_REQUIRE_APP_RESTART,
		"Size of the durango texture staging ring buffer in MB.\n");
#endif

	int nDefaultDefragState = 0;
	int nDefaultTexPoolSize = 1024;

	REGISTER_CVAR3("r_TexturesStreamPoolSize", CV_r_TexturesStreamPoolSize, nDefaultTexPoolSize, VF_NULL,
	               "Size of texture streaming pool in MB.\n");

	REGISTER_CVAR3("r_texturesstreampooldefragmentation", CV_r_texturesstreampooldefragmentation, nDefaultDefragState, VF_NULL,
	               "Enabled CPU (1), GPU(2) and disable (0) textures stream pool defragmentation.\n");
	REGISTER_CVAR3("r_texturesstreampooldefragmentationmaxmoves", CV_r_texturesstreampooldefragmentationmaxmoves, 8, VF_NULL,
	               "Specify the maximum number of blocks to move per defragmentation update");
	REGISTER_CVAR3("r_texturesstreampooldefragmentationmaxamount", CV_r_texturesstreampooldefragmentationmaxamount, 512 * 1024, VF_NULL,
	               "Specify the limit (in bytes) that defrag update will stop");

	REGISTER_CVAR3("r_TexturesStreamingMaxRequestedMB", CV_r_TexturesStreamingMaxRequestedMB, 2.f, VF_NULL,
	               "Maximum amount of texture data requested from streaming system per frame in MB.\n"
	               "Usage: r_TexturesStreamingMaxRequestedMB [size]\n"
	               "Default is 2.0(MB)");

	DefineConstIntCVar3("r_TexturesStreamingPostponeMips", CV_r_texturesstreamingPostponeMips, 0, VF_NULL,
	                    "Postpone loading of high res mipmaps to improve resolution ballance of texture streaming.\n"
	                    "Usage: r_TexturesStreamingPostponeMips [0/1]\n"
	                    "Default is 1 (on).");

	DefineConstIntCVar3("r_TexturesStreamingPostponeThresholdKB", CV_r_texturesstreamingPostponeThresholdKB, 1024, VF_NULL,
	                    "Threshold used to postpone high resolution mipmap loads in KB.\n"
	                    "Usage: r_TexturesStreamingPostponeThresholdKB [size]\n"
	                    "Default is 1024(KB)");
	DefineConstIntCVar3("r_texturesstreamingPostponeThresholdMip", CV_r_texturesstreamingPostponeThresholdMip, 1, VF_NULL,
	                    "Threshold used to postpone high resolution mipmaps.\n"
	                    "Usage: r_texturesstreamingPostponeThresholdMip [count]\n"
	                    "Default is 1");
	DefineConstIntCVar3("r_TexturesStreamingMinReadSizeKB", CV_r_texturesstreamingMinReadSizeKB, 64, VF_NULL,
	                    "Minimal streaming request size in KB.\n"
	                    "Usage: r_TexturesStreamingMinReadSizeKB [size]\n"
	                    "Default is 64KiBi");
	REGISTER_CVAR3("r_texturesstreamingSkipMips", CV_r_texturesstreamingSkipMips, 0, VF_NULL,
	               "Number of top mips to ignore when streaming.\n");
	REGISTER_CVAR3("r_texturesstreamingMinUsableMips", CV_r_texturesstreamingMinUsableMips, 7, VF_NULL,
	               "Minimum number of mips a texture should be able to use after applying r_texturesstreamingSkipMips.\n");
	REGISTER_CVAR3("r_texturesstreamingJobUpdate", CV_r_texturesstreamingJobUpdate, 1, VF_NULL,
	               "Enable texture streaming update job");
#if defined(TEXSTRM_DEFERRED_UPLOAD)
	REGISTER_CVAR3("r_texturesstreamingDeferred", CV_r_texturesstreamingDeferred, 1, VF_NULL,
	               "When enabled textures will be uploaded through a deferred context.\n");
#endif
#if defined(SUPPORTS_INPLACE_TEXTURE_STREAMING)
	REGISTER_CVAR3("r_texturesstreamingInPlace", CV_r_texturesstreamingInPlace, 1, VF_NULL,
	               "When enabled textures will stream directly into video memory.\n");
#endif
	REGISTER_CVAR3("r_TexturesStreamingMaxRequestedJobs", CV_r_TexturesStreamingMaxRequestedJobs, 32, VF_NULL,
	               "Maximum number of tasks submitted to streaming system.\n"
	               "Usage: r_TexturesStreamingMaxRequestedJobs [jobs number]\n"
	               "Default is 32 jobs");
#ifdef TEXSTRM_SUPPORT_REACTIVE
	DefineConstIntCVar3("r_TexturesStreamingUpdateType", CV_r_texturesstreamingUpdateType, TEXSTREAMING_UPDATETYPE_DEFAULT_VAL, VF_NULL,
	                    "Texture streaming update type.\n"
	                    "Default is 0\n"
	                    "0 - Use reactive texture streamer\n"
	                    "1 - Use planning texture streamer");
#else
	DefineConstIntCVar3("r_TexturesStreamingUpdateType", CV_r_texturesstreamingUpdateType, TEXSTREAMING_UPDATETYPE_DEFAULT_VAL, VF_NULL,
	                    "Texture streaming update type.\n"
	                    "Default is 0\n"
	                    "0 - Unavailable (maps to 1)\n"
	                    "1 - Use planning texture streamer");
#endif
	DefineConstIntCVar3("r_TexturesStreamingPrecacheRounds", CV_r_texturesstreamingPrecacheRounds, 1, VF_NULL,
	                    "Number of precache rounds to include in active streamed texture lists.\n"
	                    "Default is 1");
	DefineConstIntCVar3("r_TexturesStreamingSuppress", CV_r_texturesstreamingSuppress, 0, VF_NULL,
	                    "Force unloading of all textures and suppress new stream tasks.\n"
	                    "Default is 0");
	REGISTER_CVAR3("r_TexturesStreamingMipBias", CV_r_TexturesStreamingMipBias, 0, VF_NULL,
	               "Controls how texture LOD depends from distance to the objects.\n"
	               "Increasing this value will reduce amount of memory required for textures.\n"
	               "Usage: r_TexturesStreamingMipBias [-4..0..4]\n"
	               "Default is 0.");
	REGISTER_CVAR3("r_TexturesStreamingMipClampDVD", CV_r_TexturesStreamingMipClampDVD, 1, VF_NULL,
	               "Clamp the texture mip level to certain value when streaming from DVD. 1 will never allow highest mips to be loaded for example.\n"
	               "Usage: r_TexturesStreamingMipClampDVD [0..4]\n"
	               "Default is 1.");
	REGISTER_CVAR3("r_TexturesStreamingDisableNoStreamDuringLoad", CV_r_TexturesStreamingDisableNoStreamDuringLoad, 0, VF_NULL,
	               "Load time optimisation. When enabled, textures flagged as non-streaming will still be streamed during level load, but will have a "
	               "high priority stream request added in RT_Precache. Once streamed in, the texture will remain resident\n");
	DefineConstIntCVar3("r_TexturesStreamingMipFading", CV_r_texturesstreamingmipfading, 8, VF_NULL,
	                    "Controls how the new texture MIP appears after being streamed in.\n"
	                    "This variable influences only a visual quality of appearing texture details.\n"
	                    "Usage: r_TexturesStreamingMipFading [0/1...N]\n"
	                    "Default is 8 (fade-in in 8 frames time). N is the number of frames needed to fade-in all mips");
	DefineConstIntCVar3("r_TexturesStreamingNoUpload", CV_r_texturesstreamingnoupload, 0, VF_NULL,
	                    "Disable uploading data into texture from system memory. Useful for debug purposes.\n"
	                    "Usage: r_TexturesStreamingNoUpload [0/1]\n"
	                    "Default is 0 (off).");
	DefineConstIntCVar3("r_TexturesStreamingOnlyVideo", CV_r_texturesstreamingonlyvideo, 0, VF_NULL,
	                    "Don't store system memory copy of texture. Applicable only for PC.\n"
	                    "Usage: r_TexturesStreamingOnlyVideo [0/1]\n"
	                    "Default is 0 (off).");
	DefineConstIntCVar3("r_TexturesStreaming", CV_r_texturesstreaming, TEXSTREAMING_DEFAULT_VAL, VF_REQUIRE_APP_RESTART,
	                    "Enables direct streaming of textures from disk during game.\n"
	                    "Usage: r_TexturesStreaming [0/1/2]\n"
	                    "Default is 0 (off). All textures save in native format with mips in a\n"
	                    "cache file. Textures are then loaded into texture memory from the cache.\n"
	                    "1 - stream only mesh/material textures on-demand\n"
	                    "2 - stream also cube textures on-demand");
	DefineConstIntCVar3("r_TexturesStreamingLowestPrefetchBias", CV_r_TexturesStreamingLowestPrefetchBias, 0, VF_NULL,
	                    "Clamping texture prefetch to at most fetch this many more mips than requested if there's free pool memory.\n"
	                    "Usage: r_TexturesStreamingLowestPrefetchBias [-0...-inf]\n"
	                    "Default is 0 (don't prefetch).");
	DefineConstIntCVar3("r_TexturesStreamingMaxUpdateRate", CV_r_TexturesStreamingMaxUpdateRate, 1, VF_NULL,
	                    "Clamping texture stream in to at most fetch this many mips at the same time.\n"
	                    "Usage: r_TexturesStreamingMaxUpdateRate [1...inf]\n"
	                    "Default is 1 (stream in at most 1 mip per frame per texture).");

	DefineConstIntCVar3("r_TexturesStreamingDebug", CV_r_TexturesStreamingDebug, 0, VF_CHEAT,
	                    "Enables textures streaming debug mode. (Log uploads and remove unnecessary mip levels)\n"
	                    "Usage: r_TexturesStreamingDebug [0/1/2]\n"
	                    "Default is 0 (off).\n"
	                    "1 - texture streaming log.\n"
	                    "2 - Show textures hit-parade based on streaming priorities\n"
	                    "3 - Show textures hit-parade based on the memory consumed");
	CV_r_TexturesStreamingDebugfilter = REGISTER_STRING("r_TexturesStreamingDebugFilter", "", VF_CHEAT, "Filters displayed textures by name in texture streaming debug mode\n");
	REGISTER_CVAR3("r_TexturesStreamingDebugMinSize", CV_r_TexturesStreamingDebugMinSize, 100, VF_NULL,
	               "Filters displayed textures by size in texture streaming debug mode");
	REGISTER_CVAR3("r_TexturesStreamingDebugMinMip", CV_r_TexturesStreamingDebugMinMip, 100, VF_NULL,
	               "Filters displayed textures by loaded mip in texture streaming debug mode");
	DefineConstIntCVar3("r_TexturesStreamingDebugDumpIntoLog", CV_r_TexturesStreamingDebugDumpIntoLog, 0, VF_NULL,
	                    "Dump content of current texture streaming debug screen into log");
	REGISTER_CVAR3("r_TextureLodDistanceRatio", CV_r_TextureLodDistanceRatio, -1, VF_NULL,
	               "Controls dynamic LOD system for textures used in materials.\n"
	               "Usage: r_TextureLodDistanceRatio [-1, 0 and bigger]\n"
	               "Default is -1 (completely off). Value 0 will set full LOD to all textures used in frame.\n"
	               "Values bigger than 0 will activate texture LOD selection depending on distance to the objects.");

	DefineConstIntCVar3("r_TextureCompiling", CV_r_texturecompiling, 1, VF_NULL,
	                    "Enables Run-time compilation and subsequent injection of changed textures from disk during editing.\n"
	                    "Usage: r_TextureCompiling [0/1]\n"
	                    "Default is 1 (on). Changes are tracked and passed through to the rendering.\n"
	                    "Compilation can also be muted by the r_RC_AutoInvoke config.");
	DefineConstIntCVar3("r_TextureCompilingIndicator", CV_r_texturecompilingIndicator, 0, VF_NULL,
	                    "Replaces the textures which are currently compiled by a violet indicator-texture.\n"
	                    "Usage: r_TextureCompilingIndicator [-1/0/1]\n"
	                    "Default is 0 (off). Textures are silently replaced by their updated versions without any indication.\n"
	                    "Negative values will also stop show indicators for compilation errors.\n"
	                    "Positive values will show indicators whenever a texture is subject to imminent changes.\n");

#ifndef STRIP_RENDER_THREAD
	DefineConstIntCVar3("r_MultiThreaded", CV_r_multithreaded, MULTITHREADED_DEFAULT_VAL, VF_REQUIRE_APP_RESTART,
	                    "Enables dedicated render thread.\n"
	                    "  0: disabled\n"
	                    "  1: enabled\n"
	                    "  2: automatic detection");
#endif
	DefineConstIntCVar3("r_MultiThreadedDrawing", CV_r_multithreadedDrawing, -1, VF_NULL,
	                    "Enables submission of render items in dedicated jobs.\n"
	                    "  0: disabled\n"
	                    "  N: use specified number of concurrent draw recording jobs\n"
	                    " -1: automatically choose optimal number of recording jobs");
	DefineConstIntCVar3("r_MultiThreadedDrawingMinJobSize", CV_r_multithreadedDrawingMinJobSize, 100, VF_NULL,
	                    "Specifies threshold for creation of recording jobs.\n"
	                    "  0: no threshold\n"
	                    "  N: minimum number of render items per job\n");
	REGISTER_CVAR3("r_MultiGPU", CV_r_multigpu, 1, VF_NULL,
	               "Toggles MGPU support. Should usually be set before startup.\n"
	               "  0: force off\n"
	               "  1: automatic detection (reliable with SLI, does not respect driver app profiles with Crossfire)\n");
	DefineConstIntCVar3("r_ValidateDraw", CV_r_validateDraw, 0, VF_NULL,
	                    "0=disabled, 1=validate each DIP (meshes consistency, shaders, declarations, etc)");

	DefineConstIntCVar3("r_ShowLightBounds", CV_r_ShowLightBounds, 0, VF_CHEAT,
	                    "Display light bounds - for debug purpose\n"
	                    "Usage: r_ShowLightBounds [0=off/1=on]");
	DefineConstIntCVar3("r_ShowNormals", CV_r_shownormals, 0, VF_CHEAT,
	                    "Toggles visibility of normal vectors.\n"
	                    "Usage: r_ShowNormals [0/1]"
	                    "Default is 0 (off).");
	DefineConstIntCVar3("r_ShowLines", CV_r_showlines, 0, VF_CHEAT,
	                    "Toggles visibility of wireframe overlay.\n"
	                    "Usage: r_ShowLines [0/1]\n"
	                    "Default is 0 (off).");
	REGISTER_CVAR3("r_NormalsLength", CV_r_normalslength, 0.2f, VF_CHEAT,
	               "Sets the length of displayed vectors.\n"
	               "r_NormalsLength 0.2\n"
	               "Default is 0.2 (meters). Used with r_ShowTangents and r_ShowNormals.");
	DefineConstIntCVar3("r_ShowTangents", CV_r_showtangents, 0, VF_CHEAT,
	                    "Toggles visibility of three tangent space vectors.\n"
	                    "Usage: r_ShowTangents [0/1]\n"
	                    "Default is 0 (off).");
	DefineConstIntCVar3("r_ShowTimeGraph", CV_r_showtimegraph, 0, VF_NULL,
	                    "Configures graphic display of frame-times.\n"
	                    "Usage: r_ShowTimeGraph [0/1/2]\n"
	                    "	1: Graph displayed as points."
	                    "	2: Graph displayed as lines."
	                    "Default is 0 (off).");

	// show texture debug routine + auto completion
	CV_r_ShowTexture = REGISTER_STRING("r_ShowTexture", "", VF_CHEAT, "Displays loaded texture - for debug purpose\n");
	gEnv->pConsole->RegisterAutoComplete("r_ShowTexture", &g_TextureNameAutoComplete);

	REGISTER_CVAR3("r_TexelsPerMeter", CV_r_TexelsPerMeter, 0, 0,
	               "Enables visualization of the color coded \"texels per meter\" ratio for objects in view.\n"
	               "The checkerboard pattern displayed represents the mapping of the assigned diffuse\n"
	               "texture onto the object's uv space. One block in the pattern represents 8x8 texels.\n"
	               "Usage: r_TexelsPerMeter [n] (where n is the desired number of texels per meter; 0 = off)");

#ifndef EXCLUDE_DOCUMENTATION_PURPOSE
	DefineConstIntCVar3("r_DebugFontRendering", CV_r_DebugFontRendering, 0, VF_CHEAT,
	                    "0=off, 1=display various features of the font rendering to verify function and to document usage");
#endif // EXCLUDE_DOCUMENTATION_PURPOSE
	DefineConstIntCVar3("profileStreaming", CV_profileStreaming, 0, VF_NULL,
	                    "Profiles streaming of different assets.\n"
	                    "Usage: profileStreaming [0/1/2]\n"
	                    "	1: Graph displayed as points."
	                    "	2: Graph displayed as lines."
	                    "Default is 0 (off).");
	REGISTER_CVAR3_CB("r_LogVBuffers", CV_r_logVBuffers, 0, VF_CHEAT | VF_CONST_CVAR,
	                  "Logs vertex buffers in memory to 'LogVBuffers.txt'.\n"
	                  "Usage: r_LogVBuffers [0/1]\n"
	                  "Default is 0 (off).",
	                  GetLogVBuffersStatic);
	DefineConstIntCVar3("r_LogTexStreaming", CV_r_logTexStreaming, 0, VF_CHEAT,
	                    "Logs streaming info to Direct3DLogStreaming.txt\n"
	                    "0: off\n"
	                    "1: normal\n"
	                    "2: extended");
	DefineConstIntCVar3("r_LogShaders", CV_r_logShaders, 0, VF_CHEAT,
	                    "Logs shaders info to Direct3DLogShaders.txt\n"
	                    "0: off\n"
	                    "1: normal\n"
	                    "2: extended");

	DefineConstIntCVar3("r_SyncToFrameFence", CV_r_SyncToFrameFence, 1, VF_CHEAT,
	                    "Stall the render thread until GPU finished processing previous frame");

	REGISTER_CVAR3_CB("r_MaxFrameLatency", CV_r_MaxFrameLatency, 1, VF_NULL,
	                  "Maximum number of frames that can be in-flight on the GPU",
	                  OnChange_CV_r_MaxFrameLatency);

	DefineConstIntCVar3("r_ShadersDebug", CV_r_shadersdebug, 0, VF_DUMPTODISK,
	                    "Enable special logging when shaders become compiled\n"
	                    "Usage: r_ShadersDebug [0/1/2/3/4]\n"
	                    " 1 = assembly into directory Main/{Game}/shaders/cache/d3d9\n"
	                    " 2 = compiler input into directory Main/{Game}/testcg\n"
	                    " 3 = compiler input with debug information (useful for PIX etc./{Game}/testcg_1pass\n"
	                    " 4 = compiler input with debug information, but optimized shaders\n"
	                    "Default is 0 (off)");

	DefineConstIntCVar3("r_ShadersIgnoreIncludesChanging", CV_r_shadersignoreincludeschanging, 0, VF_NULL, "");
	DefineConstIntCVar3("r_ShadersLazyUnload", CV_r_shaderslazyunload, 0, VF_NULL, "");
	DefineConstIntCVar3("r_ShadersCompileStrict", CV_r_shadersCompileStrict, 0, VF_NULL, "");
	DefineConstIntCVar3("r_ShadersCompileCompatible", CV_r_shadersCompileCompatible, 1, VF_NULL, "");

	REGISTER_CVAR3_CB("r_ShadersAllowCompilation", CV_r_shadersAllowCompilation, SHADERS_ALLOW_COMPILATION_DEFAULT_VAL, VF_NULL, "", OnChange_CV_r_ShadersAllowCompiliation);

	REGISTER_CVAR3("r_ShadersRemoteCompiler", CV_r_shadersremotecompiler, 0, VF_DUMPTODISK, "Enables remote shader compilation on dedicated machine");
	// Code Modification - Shader Async Compile Guard: Register with a change callback so the guard knows the requested value.
	REGISTER_CVAR3_CB("r_ShadersAsyncCompiling", CV_r_shadersasynccompiling, 3, VF_NULL,
	               "Enable asynchronous shader compiling\n"
	               "Usage: r_ShadersAsyncCompiling [0/1/2/3]\n"
	               " 0 = off, (stalling) shaders compiling\n"
	               " 1 = on, shaders are compiled in parallel, missing shaders are rendered in yellow\n"
	               " 2 = on, shaders are compiled in parallel, missing shaders are not rendered\n"
	               " 3 = on, shaders are compiled in parallel in precache mode",
	               OnChange_CV_r_ShadersAsyncCompiling);
	s_nShadersAsyncCompilingRequested = CV_r_shadersasynccompiling;
	REGISTER_CVAR3("r_ShadersAsyncCompilingGuard", CV_r_ShadersAsyncCompilingGuard, 1, VF_NULL,
	               "Keep r_ShadersAsyncCompiling at the value set by the console\n"
	               "or a config file\n"
	               "0: Original behavior; the main thread saves and restores it\n"
	               "   around every scene, which can leave it at 0\n"
	               "1: The main thread only touches it for views that request\n"
	               "   synchronous shaders, and each render frame starts with\n"
	               "   the requested value again\n"
	               "   (character/material shaders keep compiling in the background)");
	REGISTER_CVAR3("r_SandboxKeepShaderAsyncCompiling", CV_r_SandboxKeepShaderAsyncCompiling, 1, VF_NULL,
	               "Keep asynchronous shader compiling in Sandbox passes\n"
	               "that normally force synchronous compiles\n"
	               "0: Respect the original synchronous request\n"
	               "1: Vegetation sprite generation keeps compiling in the background\n"
	               "   in Sandbox (cubemap generation stays synchronous)");
	// End of Code Modification - Shader Async Compile Guard
	REGISTER_CVAR3("r_ShadersAsyncActivation", CV_r_shadersasyncactivation, 0, VF_NULL,
	               "Enable asynchronous shader activation\n"
	               "Usage: r_ShadersAsyncActivation [0/1]\n"
	               " 0 = off, (stalling) synchronous shaders activation\n"
	               " 1 = on, shaders are activated/streamed asynchronously\n");

	DefineConstIntCVar3("r_ShadersEditing", CV_r_shadersediting, 0, VF_NULL, "Force all cvars to settings, which allow shader editing");

	// Code Modification - Global Shader Cache Builder: Capture uses the renderer's canonical serialization, while the two cache policies preserve CRC/version validation.
	REGISTER_CVAR3("r_ShaderCacheBuilderCapture", CV_r_ShaderCacheBuilderCapture, 0, VF_NULL,
	               "Capture every requested shader permutation\n"
	               "into the active user shaderlist.txt\n"
	               "0: Disabled (no additional runtime work)\n"
	               "1: Capture exact requested combinations\n"
	               "   for the Sandbox Global Shader Cache Builder");
	REGISTER_CVAR3("r_ShaderCacheBuilderRenderPass", CV_r_ShaderCacheBuilderRenderPass, 0, VF_NULL,
	               "Select a real main-viewport render path\n"
	               "for the Sandbox Full Project Shader Cook\n"
	               "0: Normal full scene\n"
	               "1: Forward-minimal scene\n"
	               "2: Secondary viewport\n"
	               "3: Planar reflection\n"
	               "4: Water-volume planar reflection");
	REGISTER_CVAR3("r_ShadersUseEngineCacheWhenEditing", CV_r_ShadersUseEngineCacheWhenEditing, 0, VF_NULL,
	               "Allow a CRC/version-valid read-only Engine/Shaders/Cache cache\n"
	               "to remain a fallback while r_ShadersEditing is enabled\n"
	               "0: Editing uses only the writable user cache\n"
	               "1: Writable user cache first, then read-only engine cache");
	REGISTER_CVAR3("r_ShaderCacheGenUseReadOnly", CV_r_ShaderCacheGenUseReadOnly, 0, VF_NULL,
	               "Select the cache source used by ShaderCacheGen\n"
	               "0: Writable user cache for normal cache generation\n"
	               "1: Read-only engine cache for release verification\n"
	               "   with compilation disabled");
	// End of Code Modification - Global Shader Cache Builder

	DefineConstIntCVar3("r_ShadersCompileAutoActivate", CV_r_shaderscompileautoactivate, 0, VF_NULL, "Automatically reenable shader compilation if outdated shader is detected");

	REGISTER_CVAR3_DEV_ONLY("r_CloakLightScale", CV_r_cloakLightScale, 0.25f, VF_NULL, "Cloak light scale - default = 0.25");
	REGISTER_CVAR3_DEV_ONLY("r_CloakTransitionLightScale", CV_r_cloakTransitionLightScale, 1.0f, VF_NULL, "Cloak transition light scale - default = 1.0");
	REGISTER_CVAR3_DEV_ONLY("r_CloakFadeByDist", CV_r_cloakFadeByDist, 0, VF_NULL, "Cloak fade by distance - default = false");
	REGISTER_CVAR3_DEV_ONLY("r_CloakFadeLightScale", CV_r_cloakFadeLightScale, 0.25f, VF_NULL, "Cloak fade light scale - default = 0.25");
	REGISTER_CVAR3_DEV_ONLY("r_CloakFadeMinDistSq", CV_r_cloakFadeStartDistSq, 1.0f, VF_NULL, "Cloak fade start distance squared - default = 1.0");
	REGISTER_CVAR3_DEV_ONLY("r_CloakFadeMaxDistSq", CV_r_cloakFadeEndDistSq, 25.0f, VF_NULL, "Cloak fade end distance squared - default = 25.0");
	REGISTER_CVAR3_DEV_ONLY("r_CloakFadeMinValue", CV_r_cloakFadeMinValue, 0.2f, VF_NULL, "Cloak fade minimum value (between 0 and 1) - default = 0.2");
	REGISTER_CVAR3_DEV_ONLY("r_CloakRefractionFadeByDist", CV_r_cloakRefractionFadeByDist, 0, VF_NULL, "Cloak refraction fade by distance - default = false");
	REGISTER_CVAR3_DEV_ONLY("r_CloakRefractionFadeMinDistSq", CV_r_cloakRefractionFadeStartDistSq, 1.0f, VF_NULL, "Cloak refraction fade start distance squared - default = 1.0");
	REGISTER_CVAR3_DEV_ONLY("r_CloakRefractionFadeMaxDistSq", CV_r_cloakRefractionFadeEndDistSq, 25.0f, VF_NULL, "Cloak refraction fade end distance squared - default = 25.0");
	REGISTER_CVAR3_DEV_ONLY("r_CloakRefractionFadeMinValue", CV_r_cloakRefractionFadeMinValue, 0.2f, VF_NULL, "Cloak refraction fade minimum value (between 0 and 1) - default = 0.2");
	REGISTER_CVAR3_DEV_ONLY("r_CloakMinLightValue", CV_r_cloakMinLightValue, 0.0f, VF_NULL, "Cloak min light value - default = 0.0");
	REGISTER_CVAR3_DEV_ONLY("r_CloakHeatScale", CV_r_cloakHeatScale, 1.0f, VF_NULL, "Cloak heat scale for thermal vision - default = 1.0");
	REGISTER_CVAR3_DEV_ONLY("r_CloakRenderInThermalVision", CV_r_cloakRenderInThermalVision, 0, VF_NULL, "Render cloak in thermal vision - default = 0");
	REGISTER_CVAR3_DEV_ONLY("r_CloakMinAmbientOutdoors", CV_r_cloakMinAmbientOutdoors, 0.3f, VF_NULL, "Cloak minimum ambient outdoors");
	REGISTER_CVAR3_DEV_ONLY("r_CloakMinAmbientIndoors", CV_r_cloakMinAmbientIndoors, 0.3f, VF_NULL, "Cloak minimum ambient indoors");
	REGISTER_CVAR3_DEV_ONLY("r_CloakSparksAlpha", CV_r_cloakSparksAlpha, 1.0f, VF_NULL, "Cloak sparks alpha");
	REGISTER_CVAR3_DEV_ONLY("r_CloakInterferenceSparksAlpha", CV_r_cloakInterferenceSparksAlpha, 1000.0f, VF_NULL, "Cloak interference sparks alpha");
	REGISTER_CVAR3_DEV_ONLY("r_cloakHighlightStrength", CV_r_cloakHighlightStrength, 100.0f, VF_NULL, "Cloak hightlight strength");
	REGISTER_CVAR3("r_ArmourPulseSpeedMultiplier", CV_r_armourPulseSpeedMultiplier, 1.0f, VF_NULL, "Armour pulse speed multiplier - default = 1.0");
	REGISTER_CVAR3("r_MaxSuitPulseSpeedMultiplier", CV_r_maxSuitPulseSpeedMultiplier, 1.0f, VF_NULL, "Max suit pulse speed multiplier - default = 1.0");

	DefineConstIntCVar3("r_ReflectTextureSlots", CV_r_ReflectTextureSlots, 1, VF_NULL, "Reflect texture slot information from shader");

	REGISTER_CVAR3("r_ShadersAsyncMaxThreads", CV_r_shadersasyncmaxthreads, 1, VF_DUMPTODISK, "");
	REGISTER_CVAR3("r_ShadersCacheDeterministic", CV_r_shaderscachedeterministic, 1, VF_NULL, "Ensures that 2 shaderCaches built from the same source are binary equal");
	REGISTER_CVAR3("r_ShadersCachePrecacheAll", CV_r_ShadersCachePrecacheAll, 1, VF_NULL, "Precaches all possible combinations for every shader instance");
	DefineConstIntCVar3("r_ShadersPrecacheAllLights", CV_r_shadersprecachealllights, 1, VF_NULL, "");
	REGISTER_CVAR3("r_ShadersSubmitRequestline", CV_r_shaderssubmitrequestline, 1, VF_NULL, "");

	bool bShaderLogCacheMisses = true;
#if defined(_RELEASE)
	bShaderLogCacheMisses = false;
#endif
	REGISTER_CVAR3("r_ShadersLogCacheMisses", CV_r_shaderslogcachemisses, bShaderLogCacheMisses ? 2 : 0, VF_NULL,
	               "Log all shader caches misses on HD (both level and global shader cache misses).\n"
	               "0 = No logging to disk or TTY\n"
	               "1 = Logging to disk only\n"
	               "2 = Logging to disk and TTY (default)");

	REGISTER_CVAR3("r_ShadersImport", CV_r_shadersImport, 0, VF_NULL,
	               "0 off, 1 import and allow fallback to getBinShader, 2 import, no fallback if import fails (optimal).");

	REGISTER_CVAR3("r_ShadersExport", CV_r_shadersExport, 1, VF_NULL,
	               "0 off, 1 allow shader export during shader cache generation - Currently unavailable.");

	REGISTER_CVAR3("r_shadersCacheClearOnVersionChange", CV_r_shadersCacheClearOnVersionChange, 0, VF_NULL,
	               "0 off, 1 locally cached compiled shader folder is deleted if a new game version is detected.");

	DefineConstIntCVar3("r_DebugRenderMode", CV_r_debugrendermode, 0, VF_CHEAT, "");
	DefineConstIntCVar3("r_DebugRefraction", CV_r_debugrefraction, 0, VF_CHEAT,
	                    "Debug refraction usage. Displays red instead of refraction\n"
	                    "Usage: r_DebugRefraction\n"
	                    "Default is 0 (off)");

	DefineConstIntCVar3("r_MeshPrecache", CV_r_meshprecache, 1, VF_NULL, "");
	REGISTER_CVAR3("r_MeshPoolSize", CV_r_meshpoolsize, RENDERER_DEFAULT_MESHPOOLSIZE, VF_NULL,
	               "The size of the pool for render data in kilobytes. "
	               "Disabled by default on PC (mesh data allocated on heap)."
	               "Enabled by default on consoles. Requires app restart to change.");
	REGISTER_CVAR3("r_MeshInstancePoolSize", CV_r_meshinstancepoolsize, RENDERER_DEFAULT_MESHINSTANCEPOOLSIZE, VF_NULL,
	               "The size of the pool for volatile render data in kilobytes. "
	               "Disabled by default on PC (mesh data allocated on heap)."
	               "Enabled by default on consoles. Requires app restart to change.");
	REGISTER_CVAR3("r_MeshPoolForceFreeAfterUpdate", CV_r_MeshPoolForceFreeAfterUpdate, RENDERER_DEFAULT_MESHPOOLFREEAFTERUPDATE, VF_NULL,
	               "Force mesh pool (malloc) allocations to free after the GPU buffer update."
	               "Fixes allocations not being freed when RENDERMESH_BUFFER_ENABLE_DIRECT_ACCESS is off on consoles."
	               "Disabled by default on PC."
	               "Enabled by default on consoles. Requires app restart to change.");

	CV_r_excludeshader = REGISTER_STRING("r_ExcludeShader", "0", VF_CHEAT,
	                                     "Exclude the named shader from the render list.\n"
	                                     "Usage: r_ExcludeShader ShaderName\n"
	                                     "Sometimes this is useful when debugging.");

	CV_r_excludemesh = REGISTER_STRING("r_ExcludeMesh", "", VF_CHEAT,
	                                   "Exclude or ShowOnly the named mesh from the render list.\n"
	                                   "Usage: r_ExcludeShader Name\n"
	                                   "Usage: r_ExcludeShader !Name\n"
	                                   "Sometimes this is useful when debugging.");

	/*  REGISTER_CVAR3("r_EnvCMWrite", CV_r_envcmwrite, 0, VF_NULL,
	   "Writes cube-map textures to disk.\n"
	   "Usage: r_EnvCMWrite [0/1]\n"
	   "Default is 0 (off). The textures are written to 'Cube_posx.jpg'\n"
	   "'Cube_negx.jpg',...,'Cube_negz.jpg'. At least one of the real-time\n"
	   "cube-map shaders should be present in the current scene.");
	 */
	REGISTER_CVAR3("r_EnvCMResolution", CV_r_envcmresolution, 1, VF_DUMPTODISK,
	               "Sets resolution for target environment cubemap, in pixels.\n"
	               "Usage: r_EnvCMResolution #\n"
	               "where # represents:\n"
	               "	0: 64\n"
	               "	1: 128\n"
	               "	2: 256\n"
	               "Default is 2 (256 by 256 pixels).");

	REGISTER_CVAR3("r_EnvTexResolution", CV_r_envtexresolution, ENVTEXRES_DEFAULT_VAL, VF_DUMPTODISK,
	               "Sets resolution for 2d target environment texture, in pixels.\n"
	               "Usage: r_EnvTexResolution #\n"
	               "where # represents:\n"
	               "	0: 64\n"
	               "	1: 128\n"
	               "	2: 256\n"
	               "	3: 512\n"
	               "Default is 3 (512 by 512 pixels).");

	REGISTER_CVAR3("r_WaterUpdateDistance", CV_r_waterupdateDistance, 2.0f, VF_NULL, "");

	REGISTER_CVAR3("r_WaterUpdateFactor", CV_r_waterupdateFactor, 0.01f, VF_DUMPTODISK | VF_CVARGRP_IGNOREINREALVAL, // Needs to be ignored from cvar group state otherwise some adv graphic options will show as custom when using multi GPU due to mgpu.cfg being reloaded after changing syspec and graphic options have changed,
	               "Distance factor for water reflected texture updating.\n"
	               "Usage: r_WaterUpdateFactor 0.01\n"
	               "Default is 0.01. 0 means update every frame");

	REGISTER_CVAR3("r_EnvTexUpdateInterval", CV_r_envtexupdateinterval, 0.001f, VF_DUMPTODISK,
	               "Sets the interval between environmental 2d texture updates.\n"
	               "Usage: r_EnvTexUpdateInterval 0.001\n"
	               "Default is 0.001.");

	REGISTER_CVAR3("r_WaterReflections", CV_r_waterreflections, 1, VF_DUMPTODISK,
	               "Toggles water reflections.\n"
	               "Usage: r_WaterReflections [0/1]\n"
	               "Default is 1 (water reflects).");

	// deprecated - we update every frame now on mgpu mode - todo: remove all related code
	DefineConstIntCVar3("r_WaterReflectionsMGPU", CV_r_waterreflections_mgpu, 0, VF_DUMPTODISK,
	                    "Toggles water reflections.multi-gpu support\n"
	                    "Usage: r_WaterReflectionsMGPU [0/1/2]\n"
	                    "Default is 0 (single render update), 1 (multiple render updates)");

	DefineConstIntCVar3("r_WaterReflectionsQuality", CV_r_waterreflections_quality, WATERREFLQUAL_DEFAULT_VAL, VF_DUMPTODISK,
	                    "Activates water reflections quality setting.\n"
	                    "Usage: r_WaterReflectionsQuality [0/1/2/3]\n"
	                    "Default is 0 (terrain only), 1 (terrain + particles), 2 (terrain + particles + brushes), 3 (everything)");

	// Code Modification - Complete Planar Reflection CVars: Register every ocean and water-volume policy used by the 5.5 implementation.
	// Code Modification - Water Reflections: Mode selector replaces the former planar on/off switch.
	// Graphics levels never write it, so the menu stays the only place that picks Planar or Ray Trace.
	REGISTER_CVAR3("r_WaterVolumeReflections", CV_r_watervolumereflections, 0, VF_DUMPTODISK,
	               "Selects the water-volume reflection mode.\n"
	               "Usage: r_WaterVolumeReflections [0/1/2]\n"
	               "0 = cubemap + SSR (default)\n"
	               "1 = planar\n"
	               "2 = ray trace");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_Extended", CV_r_watervolumereflections_planar_extended, 0, VF_DUMPTODISK,
	               "Extended water-volume planar capture policy.\n"
	               "Usage: r_WaterVolumeReflections_Planar_Extended [0/1]\n"
	               "0 = conservative (default)\n"
	               "1 = extended");
	// End of Code Modification - Water Reflections
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_ResolutionScale", CV_r_watervolumeplanarreflection_resolution_scale, 0.5f, VF_DUMPTODISK, "Water-volume planar reflection viewport resolution scale.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_Geometry", CV_r_watervolumeplanarreflection_quality, 2, VF_DUMPTODISK,
	               "Water-volume planar reflection quality\n"
	               "0 = sky\n"
	               "1 = terrain\n"
	               "2 = complete scene");
	// Code Modification - Planar Reflection Scheduling: Keep the captured projection and ignore camera motion in stable mode.
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_UpdateRateMode", CV_r_watervolumeplanarreflection_update_rate_mode, 0, VF_DUMPTODISK,
	               "Selects the capture scheduling policy\n"
	               "0 = camera-aware\n"
	               "1 = cadence-only stable reuse");
	// End of Code Modification - Planar Reflection Scheduling
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_UpdateRate", CV_r_watervolumeplanarreflection_update_rate, 1, VF_DUMPTODISK, "Water-volume planar reflection update rate.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_UpdateMaxCameraDistance", CV_r_watervolumeplanarreflection_update_max_camera_distance, 0.1f, VF_DUMPTODISK, "Camera movement threshold forcing a water-volume planar update.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_UpdateMaxCameraAngle", CV_r_watervolumeplanarreflection_update_max_camera_angle, 2.0f, VF_DUMPTODISK, "Camera rotation threshold forcing a water-volume planar update.");
	REGISTER_CVAR3("r_WaterVolumeReflections_ObjectsMaxDistance", CV_r_watervolumeplanarreflection_objects_max_distance, 150.0f, VF_DUMPTODISK,
	               "Maximum object distance in water-volume planar reflections.\n"
	               "Zero disables the limit.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_RippleDistortion", CV_r_watervolumeplanarreflection_ripple_distortion, 1.0f, VF_DUMPTODISK, "Water-volume planar reflection ripple distortion scale.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_ClipPlane", CV_r_watervolumeplanarreflection_clip_plane, 1, VF_DUMPTODISK, "Water-volume planar reflection oblique clip-plane mode.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_ClipPlaneDepth", CV_r_watervolumeplanarreflection_clip_plane_depth, 0.035f, VF_DUMPTODISK, "Water-volume planar reflection clip-plane depth bias.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_CameraOffset", CV_r_watervolumeplanarreflection_camera_offset, 0.0f, VF_DUMPTODISK, "Water-volume planar reflection camera offset scale.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_GI", CV_r_watervolumeplanarreflection_svogi, 1, VF_DUMPTODISK, "SVOGI mode for water-volume planar reflections.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_GIUpdateRate", CV_r_watervolumeplanarreflection_svogi_update_rate, 1, VF_DUMPTODISK, "SVOGI update rate for water-volume planar reflections.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_SceneProbes", CV_r_watervolumeplanarreflection_scene_probes, 1, VF_DUMPTODISK, "Enables scene probes in water-volume planar reflections.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_LightEntities", CV_r_watervolumeplanarreflection_light_entities, 1, VF_DUMPTODISK, "Enables light entities in water-volume planar reflections.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_SSDO", CV_r_watervolumeplanarreflection_ssdo, 1, VF_DUMPTODISK, "Enables SSDO in water-volume planar reflections.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_HeightMapAO", CV_r_watervolumeplanarreflection_heightmapao, 1, VF_DUMPTODISK, "Enables height-map AO in water-volume planar reflections.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_Caustics", CV_r_watervolumeplanarreflection_caustics, 1, VF_DUMPTODISK, "Enables caustics in water-volume planar reflections.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_Particles", CV_r_watervolumeplanarreflection_particles, 0, VF_DUMPTODISK, "Enables particles in water-volume planar reflections.");
	// Code Modification - Water Volume Planar Clouds: Match the 5.5.2 default for active captures.
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_VolumetricClouds", CV_r_watervolumeplanarreflection_volumetric_clouds, 1, VF_DUMPTODISK, "Enables volumetric clouds in water-volume planar reflections.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_VolumetricFog", CV_r_watervolumeplanarreflection_volumetric_fog, 1, VF_DUMPTODISK, "Enables volumetric fog in water-volume planar reflections.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_SelectionMode", CV_r_watervolumeplanarreflection_selection_mode, 2, VF_DUMPTODISK, "Water-volume planar surface selection mode.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_Debug", CV_r_watervolumeplanarreflection_debug, 0, VF_DUMPTODISK, "Enables water-volume planar reflection diagnostics.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_FadeOutTime", CV_r_watervolumeplanarreflection_fade_out_time, 0.15f, VF_DUMPTODISK, "Water-volume planar winner fade-out time.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_FadeInTime", CV_r_watervolumeplanarreflection_fade_in_time, 0.15f, VF_DUMPTODISK, "Water-volume planar winner fade-in time.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_PendingConfirmTime", CV_r_watervolumeplanarreflection_pending_confirm_time, 0.035f, VF_DUMPTODISK, "Water-volume planar candidate confirmation time.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_MinimumHoldTime", CV_r_watervolumeplanarreflection_minimum_hold_time, 0.05f, VF_DUMPTODISK, "Water-volume planar winner minimum hold time.");
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_WinnerMargin", CV_r_watervolumeplanarreflection_winner_margin, 1.5f, VF_DUMPTODISK, "Water-volume planar winner switching margin.");
	// Code Modification - Ocean Planar Reflection Console Controls: Preserve the complete 5.5 usage contract in console help so every runtime control documents its range and dependencies.
	// Code Modification - Water Reflections: Mode selector replaces the former planar on/off switch.
	// The ocean now starts in cubemap + SSR; Planar and Ray Trace are chosen explicitly.
	REGISTER_CVAR3("r_OceanReflections", CV_r_oceanreflections, 0, VF_DUMPTODISK,
	               "Selects the ocean reflection mode.\n"
	               "Usage: r_OceanReflections [0/1/2]\n"
	               "0 = cubemap + SSR (default)\n"
	               "1 = planar\n"
	               "2 = ray trace");
	// End of Code Modification - Water Reflections
	REGISTER_CVAR3("r_OceanReflections_Planar_ResolutionScale", CV_r_oceanplanarreflection_resolution_scale, 0.5f, VF_DUMPTODISK,
	               "Scales the target from the current viewport.\n"
	               "Usage: r_OceanReflections_Planar_ResolutionScale [0..1]\n"
	               "Legacy [2..4] accepted\n"
	               "0.5 = half resolution\n"
	               "1 or 4 = full resolution\n"
	               "Default is 0.5.");
	REGISTER_CVAR3("r_OceanReflections_Planar_CameraOffset", CV_r_oceanplanarreflection_camera_offset, 0.0f, VF_DUMPTODISK,
	               "Scales the legacy horizontal reflected-camera offset.\n"
	               "Usage: r_OceanReflections_Planar_CameraOffset [0..2]\n"
	               "0 = exact mirrored camera\n"
	               "1 = legacy offset\n"
	               "Default is 0.");
	REGISTER_CVAR3("r_OceanReflections_Planar_Geometry", CV_r_oceanplanarreflection_quality, 2, VF_DUMPTODISK,
	               "Selects submitted ocean reflection geometry.\n"
	               "Usage: r_OceanReflections_Planar_Geometry [0..2]\n"
	               "0 = sky\n"
	               "1 = detailed terrain\n"
	               "2 = terrain plus objects/entities/decals\n"
	               "Default is 2.");
	// Code Modification - Planar Reflection Scheduling: Keep the captured projection and ignore camera motion in stable mode.
	REGISTER_CVAR3("r_OceanReflections_Planar_UpdateRateMode", CV_r_oceanplanarreflection_update_rate_mode, 0, VF_DUMPTODISK,
	               "Selects the capture scheduling policy.\n"
	               "0 = camera-aware\n"
	               "1 = cadence-only stable reuse");
	// End of Code Modification - Planar Reflection Scheduling
	REGISTER_CVAR3("r_OceanReflections_Planar_UpdateRate", CV_r_oceanplanarreflection_update_rate, 1, VF_DUMPTODISK,
	               "Limits ocean capture updates.\n"
	               "Usage: r_OceanReflections_Planar_UpdateRate [1..120]\n"
	               "1 = every frame\n"
	               "2..9 = every N frames\n"
	               "10..120 = updates per second\n"
	               "Default is 1.");
	REGISTER_CVAR3("r_OceanReflections_Planar_UpdateMaxCameraDistance", CV_r_oceanplanarreflection_update_max_camera_distance, 0.1f, VF_DUMPTODISK,
	               "Forces refresh after camera movement.\n"
	               "Usage: r_OceanReflections_Planar_UpdateMaxCameraDistance [0..10]\n"
	               "0 disables the override.\n"
	               "Default is 0.1 meters.");
	REGISTER_CVAR3("r_OceanReflections_Planar_UpdateMaxCameraAngle", CV_r_oceanplanarreflection_update_max_camera_angle, 2.0f, VF_DUMPTODISK,
	               "Forces refresh after camera rotation.\n"
	               "Usage: r_OceanReflections_Planar_UpdateMaxCameraAngle [0..45]\n"
	               "0 disables the override.\n"
	               "Default is 2 degrees.");
	REGISTER_CVAR3("r_OceanReflections_ObjectsMaxDistance", CV_r_oceanplanarreflection_objects_max_distance, 150.0f, VF_DUMPTODISK,
	               "Sets absolute brush/entity/decal distance.\n"
	               "Usage: r_OceanReflections_ObjectsMaxDistance [0..]\n"
	               "0 disables the limit.\n"
	               "Default is 150 meters.");
	REGISTER_CVAR3("r_OceanReflections_Planar_RippleDistortion", CV_r_oceanplanarreflection_ripple_distortion, 1.0f, VF_DUMPTODISK,
	               "Scales ripple distortion of planar UVs.\n"
	               "Usage: r_OceanReflections_Planar_RippleDistortion [0..4]\n"
	               "0 = stable UVs\n"
	               "1 = normal distortion\n"
	               "Default is 1.");
	REGISTER_CVAR3("r_OceanReflections_Planar_Debug", CV_r_oceanplanarreflection_debug, 0, VF_DUMPTODISK,
	               "Enables ocean planar diagnostics.\nUsage: r_OceanReflections_Planar_Debug [0/1]\nDefault is 0.");
	REGISTER_CVAR3("r_OceanReflections_Planar_GI", CV_r_oceanplanarreflection_svogi, 1, VF_DUMPTODISK,
	               "Selects reflection-local SVOGI mode.\n"
	               "Usage: r_OceanReflections_Planar_GI [0..5]\n"
	               "0 = off\n"
	               "1 = full\n"
	               "2..5 = progressively lower internal tracing resolution\n"
	               "Default is 1.");
	REGISTER_CVAR3("r_OceanReflections_Planar_GIUpdateRate", CV_r_oceanplanarreflection_svogi_update_rate, 1, VF_DUMPTODISK,
	               "Limits reflection-local SVOGI refreshes.\nUsage: r_OceanReflections_Planar_GIUpdateRate [1..]\nDefault is 1.");
	REGISTER_CVAR3("r_OceanReflections_Planar_SceneProbes", CV_r_oceanplanarreflection_scene_probes, 1, VF_DUMPTODISK,
	               "Enables scene probe entities.\nUsage: r_OceanReflections_Planar_SceneProbes [0/1]\nDefault is 1.");
	REGISTER_CVAR3("r_OceanReflections_Planar_LightEntities", CV_r_oceanplanarreflection_light_entities, 1, VF_DUMPTODISK,
	               "Enables point, projector, and area lights.\nUsage: r_OceanReflections_Planar_LightEntities [0/1]\nDefault is 1.");
	REGISTER_CVAR3("r_OceanReflections_Planar_SSDO", CV_r_oceanplanarreflection_ssdo, 1, VF_DUMPTODISK,
	               "Enables reflection-local SSDO.\n"
	               "Requires r_ssdo > 0.\n"
	               "Usage: r_OceanReflections_Planar_SSDO [0/1]\n"
	               "Default is 1.");
	REGISTER_CVAR3("r_OceanReflections_Planar_HeightMapAO", CV_r_oceanplanarreflection_heightmapao, 1, VF_DUMPTODISK,
	               "Enables reflection-local Height Map AO.\n"
	               "Requires r_HeightMapAO, r_ssdo, and ocean SSDO.\n"
	               "Usage: r_OceanReflections_Planar_HeightMapAO [0/1]\n"
	               "Default is 1.");
	REGISTER_CVAR3("r_OceanReflections_Planar_Caustics", CV_r_oceanplanarreflection_caustics, 1, VF_DUMPTODISK,
	               "Enables caustics in the reflected scene.\n"
	               "Requires normal water caustics.\n"
	               "Usage: r_OceanReflections_Planar_Caustics [0/1]\n"
	               "Default is 1.");
	REGISTER_CVAR3("r_OceanReflections_Planar_Particles", CV_r_oceanplanarreflection_particles, 1, VF_DUMPTODISK,
	               "Enables particle submission.\nUsage: r_OceanReflections_Planar_Particles [0/1]\nDefault is 1.");
	REGISTER_CVAR3("r_OceanReflections_Planar_VolumetricClouds", CV_r_oceanplanarreflection_volumetric_clouds, 1, VF_DUMPTODISK,
	               "Enables procedural volumetric clouds.\n"
	               "Requires normal volumetric clouds.\n"
	               "Usage: r_OceanReflections_Planar_VolumetricClouds [0/1]\n"
	               "Default is 1.");
	REGISTER_CVAR3("r_OceanReflections_Planar_VolumetricFog", CV_r_oceanplanarreflection_volumetric_fog, 1, VF_DUMPTODISK,
	               "Enables voxel volumetric fog.\n"
	               "Requires normal volumetric fog.\n"
	               "Usage: r_OceanReflections_Planar_VolumetricFog [0/1]\n"
	               "Default is 1.");
	REGISTER_CVAR3("r_OceanReflections_Planar_Shadows", CV_r_oceanplanarreflection_shadows, 1, VF_DUMPTODISK,
	               "Enables reflected sun shadows in ocean planar reflections.\n"
	               "Usage: r_OceanReflections_Planar_Shadows [0/1]\n"
	               "Default is 1.");
	REGISTER_CVAR3("r_OceanReflections_Planar_ClipPlane", CV_r_oceanplanarreflection_clip_plane, 1, VF_DUMPTODISK,
	               "Selects water-plane clipping.\n"
	               "Usage: r_OceanReflections_Planar_ClipPlane [0/1/2]\n"
	               "0 = off\n"
	               "1 = clipped depth\n"
	               "2 = separate unclipped volumetric depth\n"
	               "Default is 1.");
	REGISTER_CVAR3("r_OceanReflections_Planar_ClipPlaneDepth", CV_r_oceanplanarreflection_clip_plane_depth, 0.035f, VF_DUMPTODISK,
	               "Moves only the reflection clip plane below the ocean surface.\nUsage: r_OceanReflections_Planar_ClipPlaneDepth [0..10] meters\nDefault is 0.035.");
	REGISTER_CVAR3("r_OceanReflections_VegetationViewDistRatio", CV_r_oceanplanarreflection_vegetation_view_dist_ratio, 1.0f, VF_DUMPTODISK,
	               "Scales reflected vegetation distance.\n"
	               "Usage: r_OceanReflections_VegetationViewDistRatio [0..4]\n"
	               "0 = engine recursive default\n"
	               "1 = main-view distance\n"
	               "Default is 1.");
	// End of Code Modification - Ocean Planar Reflection Console Controls
	REGISTER_CVAR3("r_WaterReflections_Planar_GITemporalFiltering", CV_r_planarreflection_svogi_temporal_filtering, 1, VF_DUMPTODISK, "Enables temporal filtering for planar-reflection SVOGI.");
	REGISTER_CVAR3("r_WaterReflections_Planar_TerrainSoftDepth", CV_r_planarreflection_terrain_soft_depth, 1, VF_DUMPTODISK, "Enables terrain soft-depth behavior in planar reflections.");
	// Code Modification - Planar Reflection Terrain Self Shadows: Keep terrain height rays enabled by default.
	REGISTER_CVAR3("r_WaterReflections_Planar_TerrainSelfShadows", CV_r_planarreflection_terrain_self_shadows, 1, VF_DUMPTODISK,
	               "Enables height-field self shadows on terrain\n"
	               "in water-volume and ocean planar captures.");
	// End of Code Modification - Planar Reflection Terrain Self Shadows
	// Code Modification - Planar Reflection Particle Multi-View: Preserve shared particle data only for the opt-in multi-view path.
	REGISTER_CVAR3("r_WaterReflections_Planar_ParticlesMultiView", CV_r_planarreflection_particles_multiview, 0, VF_DUMPTODISK,
	               "Preserve and remap shared dynamic particle data\n"
	               "across planar reflection views.");
	// End of Code Modification - Planar Reflection Particle Multi-View
	// Code Modification - Planar Reflection Shadow Switches: One switch per water type; the shared switch was removed.
	// End of Code Modification - Planar Reflection Shadow Switches
	// End of Code Modification - Complete Planar Reflection CVars

	// Code Modification - Water Reflections: SSR overlay, depth trace and ray trace controls per family.
	// Only the mode and the SSR selector stay out of the graphics levels; every quality control
	// below is written by sys_spec_Water and can still be changed by hand afterwards.
	// Code Modification - Ocean SSR Default: Simple SSR is on from the start (was -1, automatic).
	REGISTER_CVAR3("r_OceanReflections_SSR", CV_r_oceanreflections_ssr, 1, VF_DUMPTODISK,
	               "Screen-space reflection drawn over the ocean reflection.\n"
	               "Independent of r_SSReflections and of GI.\n"
	               "Usage: r_OceanReflections_SSR [-1/0/1/2]\n"
	               "-1 = automatic: simple SSR in mode 0, off otherwise\n"
	               "0 = off\n"
	               "1 = simple SSR (default)\n"
	               "2 = depth trace SSR");
	// End of Code Modification - Ocean SSR Default
	// Code Modification - Ocean SSR Default: Simple SSR is on from the start (was -1, automatic).
	REGISTER_CVAR3("r_WaterVolumeReflections_SSR", CV_r_watervolumereflections_ssr, 1, VF_DUMPTODISK,
	               "Screen-space reflection drawn over the water-volume reflection.\n"
	               "Only materials with real-time reflection enabled use it.\n"
	               "Usage: r_WaterVolumeReflections_SSR [-1/0/1/2]\n"
	               "-1 = automatic: simple SSR in mode 0, off otherwise\n"
	               "0 = off\n"
	               "1 = simple SSR (default)\n"
	               "2 = depth trace SSR");
	// End of Code Modification - Ocean SSR Default
	// Code Modification - Water SSR Over Planar: The SSR over the Planar mode is a separate switch, off by default.
	REGISTER_CVAR3("r_OceanReflections_SSR_OnTopOfPlanar", CV_r_oceanreflections_ssr_over_planar, 0, VF_DUMPTODISK,
	               "Ocean SSR over the planar reflection.\n"
	               "Usage: r_OceanReflections_SSR_OnTopOfPlanar [0/1]\n"
	               "0 = planar alone (default)\n"
	               "1 = SSR over the planar");
	REGISTER_CVAR3("r_WaterVolumeReflections_SSR_OnTopOfPlanar", CV_r_watervolumereflections_ssr_over_planar, 0, VF_DUMPTODISK,
	               "Water-volume SSR over the planar reflection.\n"
	               "Usage: r_WaterVolumeReflections_SSR_OnTopOfPlanar [0/1]\n"
	               "0 = planar alone (default)\n"
	               "1 = SSR over the planar");
	// End of Code Modification - Water SSR Over Planar
	REGISTER_CVAR3("r_OceanReflections_SSR_Distance", CV_r_oceanreflections_ssr_distance, 0.25f, VF_DUMPTODISK,
	               "Ocean SSR trace length relative to the far plane.\n"
	               "Usage: r_OceanReflections_SSR_Distance [0..1]\n"
	               "Default is 0.25.");
	REGISTER_CVAR3("r_OceanReflections_SSR_Samples", CV_r_oceanreflections_ssr_samples, 28, VF_DUMPTODISK,
	               "Ocean simple SSR samples, in addition to 4 fixed ones.\n"
	               "Usage: r_OceanReflections_SSR_Samples [0..]\n"
	               "Default is 28.");
	// Code Modification - Ocean SSR Sky: Switch for the far sky step of the ocean SSR.
	REGISTER_CVAR3("r_OceanReflections_SSR_Sky", CV_r_oceanreflections_ssr_sky, 1, VF_DUMPTODISK,
	               "Ocean SSR shows the sky on screen where it hits no geometry.\n"
	               "Only in the cubemap + SSR mode.\n"
	               "Usage: r_OceanReflections_SSR_Sky [0/1]\n"
	               "0 = off (cubemap where the SSR misses)\n"
	               "1 = on (default)");
	// End of Code Modification - Ocean SSR Sky
	// Code Modification - Water Volume SSR Sky: Same switch for the water volumes.
	REGISTER_CVAR3("r_WaterVolumeReflections_SSR_Sky", CV_r_watervolumereflections_ssr_sky, 1, VF_DUMPTODISK,
	               "Water-volume SSR shows the sky on screen where it hits no geometry.\n"
	               "Only in the cubemap + SSR mode; strength from the material SSR sky slider.\n"
	               "Usage: r_WaterVolumeReflections_SSR_Sky [0/1]\n"
	               "0 = off (cubemap where the SSR misses)\n"
	               "1 = on (default)");
	// End of Code Modification - Water Volume SSR Sky
	// Code Modification - Water Reflection Smoothness Blur: The material smoothness map blurs every water-volume reflection mode.
	REGISTER_CVAR3("r_WaterVolumeReflections_SmoothnessBlur", CV_r_watervolumereflections_smoothness_blur, 1, VF_DUMPTODISK,
	               "Water-volume SSR, planar and ray-traced reflections blur with the material\n"
	               "smoothness (map, tiling, scale, bias, exponent) like the cubemap does.\n"
	               "Planar and ray trace keep a mip chain of their reflection for it.\n"
	               "Usage: r_WaterVolumeReflections_SmoothnessBlur [0/1]\n"
	               "0 = off (original sampling, no extra mips)\n"
	               "1 = on (default)");
	// End of Code Modification - Water Reflection Smoothness Blur
	REGISTER_CVAR3("r_WaterVolumeReflections_SSR_Distance", CV_r_watervolumereflections_ssr_distance, 0.25f, VF_DUMPTODISK,
	               "Water-volume SSR trace length relative to the far plane.\n"
	               "Usage: r_WaterVolumeReflections_SSR_Distance [0..1]\n"
	               "Default is 0.25.");
	REGISTER_CVAR3("r_WaterVolumeReflections_SSR_Samples", CV_r_watervolumereflections_ssr_samples, 28, VF_DUMPTODISK,
	               "Water-volume simple SSR samples.\n"
	               "Usage: r_WaterVolumeReflections_SSR_Samples [0..]\n"
	               "Default is 28.");
	REGISTER_CVAR3("r_OceanReflections_SSR_DepthTrace_Steps", CV_r_oceanreflections_ssr_depthtrace_steps, 32, VF_DUMPTODISK,
	               "Ocean depth trace SSR steps.\n"
	               "Usage: r_OceanReflections_SSR_DepthTrace_Steps [4..128]\n"
	               "Default is 32.");
	REGISTER_CVAR3("r_OceanReflections_SSR_DepthTrace_Resolution", CV_r_oceanreflections_ssr_depthtrace_resolution, 1, VF_DUMPTODISK,
	               "Ocean depth trace SSR resolution.\n"
	               "Usage: r_OceanReflections_SSR_DepthTrace_Resolution [0/1]\n"
	               "0 = half\n"
	               "1 = full (default)");
	REGISTER_CVAR3("r_OceanReflections_SSR_DepthTrace_Thickness", CV_r_oceanreflections_ssr_depthtrace_thickness, 0.5f, VF_DUMPTODISK,
	               "Ocean depth trace hit thickness in meters.\n"
	               "Usage: r_OceanReflections_SSR_DepthTrace_Thickness [0.01..]\n"
	               "Default is 0.5.");
	REGISTER_CVAR3("r_OceanReflections_SSR_DepthTrace_MaxDistance", CV_r_oceanreflections_ssr_depthtrace_max_distance, 150.0f, VF_DUMPTODISK,
	               "Ocean depth trace length in meters.\n"
	               "Usage: r_OceanReflections_SSR_DepthTrace_MaxDistance [1..]\n"
	               "Default is 150.");
	REGISTER_CVAR3("r_WaterVolumeReflections_SSR_DepthTrace_Steps", CV_r_watervolumereflections_ssr_depthtrace_steps, 32, VF_DUMPTODISK,
	               "Water-volume depth trace SSR steps.\n"
	               "Usage: r_WaterVolumeReflections_SSR_DepthTrace_Steps [4..128]\n"
	               "Default is 32.");
	REGISTER_CVAR3("r_WaterVolumeReflections_SSR_DepthTrace_Resolution", CV_r_watervolumereflections_ssr_depthtrace_resolution, 1, VF_DUMPTODISK,
	               "Water-volume depth trace SSR resolution.\n"
	               "Usage: r_WaterVolumeReflections_SSR_DepthTrace_Resolution [0/1]\n"
	               "0 = half\n"
	               "1 = full (default)");
	REGISTER_CVAR3("r_WaterVolumeReflections_SSR_DepthTrace_Thickness", CV_r_watervolumereflections_ssr_depthtrace_thickness, 0.5f, VF_DUMPTODISK,
	               "Water-volume depth trace hit thickness in meters.\n"
	               "Usage: r_WaterVolumeReflections_SSR_DepthTrace_Thickness [0.01..]\n"
	               "Default is 0.5.");
	REGISTER_CVAR3("r_WaterVolumeReflections_SSR_DepthTrace_MaxDistance", CV_r_watervolumereflections_ssr_depthtrace_max_distance, 150.0f, VF_DUMPTODISK,
	               "Water-volume depth trace length in meters.\n"
	               "Usage: r_WaterVolumeReflections_SSR_DepthTrace_MaxDistance [1..]\n"
	               "Default is 150.");
	REGISTER_CVAR3("r_OceanReflections_RT_ResolutionScale", CV_r_oceanreflections_rt_resolution_scale, 0.5f, VF_DUMPTODISK,
	               "Ocean ray trace reflection resolution scale.\n"
	               "Usage: r_OceanReflections_RT_ResolutionScale [0.25..1]\n"
	               "Default is 0.5.");
	REGISTER_CVAR3("r_OceanReflections_RT_Geometry", CV_r_oceanreflections_rt_geometry, 2, VF_DUMPTODISK,
	               "Geometry traced by ocean ray trace reflections.\n"
	               "Usage: r_OceanReflections_RT_Geometry [0/1/2]\n"
	               "0 = sky only, no rays\n"
	               "1 = terrain + static objects\n"
	               "2 = everything (default)");
	REGISTER_CVAR3("r_OceanReflections_RT_Shadows", CV_r_oceanreflections_rt_shadows, 1, VF_DUMPTODISK,
	               "Sun shadow ray at ocean ray trace hits.\n"
	               "Usage: r_OceanReflections_RT_Shadows [0/1]\n"
	               "Default is 1.");
	REGISTER_CVAR3("r_OceanReflections_RT_GI", CV_r_oceanreflections_rt_gi, 1, VF_DUMPTODISK,
	               "Indirect light at ocean ray trace hits.\n"
	               "Usage: r_OceanReflections_RT_GI [0/1/2]\n"
	               "0 = environment probe\n"
	               "1 = cache (default)\n"
	               "2 = active r_GI method");
	REGISTER_CVAR3("r_OceanReflections_RT_Denoiser", CV_r_oceanreflections_rt_denoiser, 2, VF_DUMPTODISK,
	               "Ocean ray trace reflection denoiser.\n"
	               "Usage: r_OceanReflections_RT_Denoiser [0..3]\n"
	               "0 = off\n"
	               "1 = temporal\n"
	               "2 = temporal + spatial (default)\n"
	               "3 = temporal + wide spatial");
	REGISTER_CVAR3("r_WaterVolumeReflections_RT_ResolutionScale", CV_r_watervolumereflections_rt_resolution_scale, 0.5f, VF_DUMPTODISK,
	               "Water-volume ray trace reflection resolution scale.\n"
	               "Usage: r_WaterVolumeReflections_RT_ResolutionScale [0.25..1]\n"
	               "Default is 0.5.");
	REGISTER_CVAR3("r_WaterVolumeReflections_RT_Geometry", CV_r_watervolumereflections_rt_geometry, 2, VF_DUMPTODISK,
	               "Geometry traced by water-volume ray trace reflections.\n"
	               "Usage: r_WaterVolumeReflections_RT_Geometry [0/1/2]\n"
	               "0 = sky only, no rays\n"
	               "1 = terrain + static objects\n"
	               "2 = everything (default)");
	REGISTER_CVAR3("r_WaterVolumeReflections_RT_Shadows", CV_r_watervolumereflections_rt_shadows, 1, VF_DUMPTODISK,
	               "Sun shadow ray at water-volume ray trace hits.\n"
	               "Usage: r_WaterVolumeReflections_RT_Shadows [0/1]\n"
	               "Default is 1.");
	REGISTER_CVAR3("r_WaterVolumeReflections_RT_GI", CV_r_watervolumereflections_rt_gi, 1, VF_DUMPTODISK,
	               "Indirect light at water-volume ray trace hits.\n"
	               "Usage: r_WaterVolumeReflections_RT_GI [0/1/2]\n"
	               "0 = environment probe\n"
	               "1 = cache (default)\n"
	               "2 = active r_GI method");
	REGISTER_CVAR3("r_WaterVolumeReflections_RT_Denoiser", CV_r_watervolumereflections_rt_denoiser, 2, VF_DUMPTODISK,
	               "Water-volume ray trace reflection denoiser.\n"
	               "Usage: r_WaterVolumeReflections_RT_Denoiser [0..3]\n"
	               "0 = off\n"
	               "1 = temporal\n"
	               "2 = temporal + spatial (default)\n"
	               "3 = temporal + wide spatial");
	// Code Modification - Water Reflections RT Shared: One ray dispatch for the objects and the water.
	REGISTER_CVAR3("r_OceanReflections_RT_Shared", CV_r_oceanreflections_rt_shared, 0, VF_DUMPTODISK,
	               "Ocean ray trace rays in the object RT reflection dispatch.\n"
	               "Usage: r_OceanReflections_RT_Shared [0/1]\n"
	               "0 = own ray pass (default)\n"
	               "1 = shared with the object RT reflections\n"
	               "Falls back to 0 while the object RT reflections\n"
	               "are off or use the fused software trace,\n"
	               "and with RT_Geometry 0.\n"
	               "Shared rays use the object trace resolution\n"
	               "and, on DX12, its sun shadow setting.");
	REGISTER_CVAR3("r_WaterVolumeReflections_RT_Shared", CV_r_watervolumereflections_rt_shared, 0, VF_DUMPTODISK,
	               "Water-volume ray trace rays in the object RT reflection dispatch.\n"
	               "Usage: r_WaterVolumeReflections_RT_Shared [0/1]\n"
	               "0 = own ray pass (default)\n"
	               "1 = shared with the object RT reflections\n"
	               "Falls back to 0 while the object RT reflections\n"
	               "are off or use the fused software trace,\n"
	               "and with RT_Geometry 0.\n"
	               "Shared rays use the object trace resolution\n"
	               "and, on DX12, its sun shadow setting.");
	// End of Code Modification - Water Reflections RT Shared
	// Code Modification - Water Reflections RT Hit Material: Water-only hit shading controls.
	REGISTER_CVAR3("r_OceanReflections_RT_HitMaterial", CV_r_oceanreflections_rt_hit_material, 1, VF_DUMPTODISK,
	               "Material response at ocean ray trace hits.\n"
	               "Usage: r_OceanReflections_RT_HitMaterial [0/1]\n"
	               "0 = same hit shading as the object reflections\n"
	               "1 = full material (default): normal, gloss and\n"
	               "specular maps at full screen texel size,\n"
	               "probe and sky specular, and one mirror bounce\n"
	               "on glossy hits even with HitSpecular 0.\n"
	               "Maps need r_RT_Reflections_HitMaterialMaps 1.\n"
	               "Object reflections are not changed.");
	REGISTER_CVAR3("r_WaterVolumeReflections_RT_HitMaterial", CV_r_watervolumereflections_rt_hit_material, 1, VF_DUMPTODISK,
	               "Material response at water-volume ray trace hits.\n"
	               "Usage: r_WaterVolumeReflections_RT_HitMaterial [0/1]\n"
	               "0 = same hit shading as the object reflections\n"
	               "1 = full material (default): normal, gloss and\n"
	               "specular maps at full screen texel size,\n"
	               "probe and sky specular, and one mirror bounce\n"
	               "on glossy hits even with HitSpecular 0.\n"
	               "Maps need r_RT_Reflections_HitMaterialMaps 1.\n"
	               "Object reflections are not changed.");
	// End of Code Modification - Water Reflections RT Hit Material
	REGISTER_CVAR3("r_WaterVolumeReflections_Planar_Shadows", CV_r_watervolumeplanarreflection_shadows, 1, VF_DUMPTODISK,
	               "Enables reflected sun shadows in water-volume planar reflections.\n"
	               "Usage: r_WaterVolumeReflections_Planar_Shadows [0/1]\n"
	               "Default is 1.");
	REGISTER_COMMAND("r_OceanReflectionsInfo", &PrintOceanReflectionsInfo, VF_NULL,
	                 "Prints the ocean reflection mode, the SSR overlay\n"
	                 "and the current quality and distance values.");
	REGISTER_COMMAND("r_WaterVolumeReflectionsInfo", &PrintWaterVolumeReflectionsInfo, VF_NULL,
	                 "Prints the water-volume reflection mode, the SSR overlay\n"
	                 "and the current quality and distance values.");
	// End of Code Modification - Water Reflections

	// Code Modification - Planar Reflection Independent Distance: Each family owns its distance
	// controls. Zero keeps the current behavior, so these defaults change nothing.
	REGISTER_CVAR3("r_OceanReflections_ViewDistRatio", CV_r_oceanplanarreflection_view_dist_ratio, 0.0f, VF_DUMPTODISK,
	               "Replaces e_RecursionViewDistRatio for the ocean capture only\n"
	               "(object distance and LOD).\n"
	               "Usage: r_OceanReflections_ViewDistRatio [0..1]\n"
	               "0 = use e_RecursionViewDistRatio (default).");
	REGISTER_CVAR3("r_OceanReflections_MaxViewDistance", CV_r_oceanplanarreflection_max_view_distance, 0.0f, VF_DUMPTODISK,
	               "Far plane of the reflected ocean camera in meters.\nUsage: r_OceanReflections_MaxViewDistance [0..]\n"
	               "0 = world max view distance (default).");
	REGISTER_CVAR3("r_OceanReflections_ObjectsRespectViewDist", CV_r_oceanplanarreflection_objects_respect_view_dist, 0, VF_DUMPTODISK,
	               "1 = r_OceanReflections_ObjectsMaxDistance only culls\n"
	               "and no longer extends objects past their own view distance.\n"
	               "Usage: r_OceanReflections_ObjectsRespectViewDist [0/1]\n"
	               "Default is 0.");
	REGISTER_CVAR3("r_WaterVolumeReflections_ViewDistRatio", CV_r_watervolumeplanarreflection_view_dist_ratio, 0.0f, VF_DUMPTODISK,
	               "Replaces e_RecursionViewDistRatio for the water-volume capture only\n"
	               "(object distance and LOD).\n"
	               "Usage: r_WaterVolumeReflections_ViewDistRatio [0..1]\n"
	               "0 = use e_RecursionViewDistRatio (default).");
	REGISTER_CVAR3("r_WaterVolumeReflections_MaxViewDistance", CV_r_watervolumeplanarreflection_max_view_distance, 0.0f, VF_DUMPTODISK,
	               "Far plane of the reflected water-volume camera in meters.\nUsage: r_WaterVolumeReflections_MaxViewDistance [0..]\n"
	               "0 = world max view distance (default).");
	REGISTER_CVAR3("r_WaterVolumeReflections_ObjectsRespectViewDist", CV_r_watervolumeplanarreflection_objects_respect_view_dist, 0, VF_DUMPTODISK,
	               "1 = r_WaterVolumeReflections_ObjectsMaxDistance only culls\n"
	               "and no longer extends objects past their own view distance.\n"
	               "Usage: r_WaterVolumeReflections_ObjectsRespectViewDist [0/1]\n"
	               "Default is 0.");
	REGISTER_CVAR3("r_WaterVolumeReflections_VegetationViewDistRatio", CV_r_watervolumeplanarreflection_vegetation_view_dist_ratio, 0.0f, VF_DUMPTODISK,
	               "Scales reflected vegetation distance for water volumes.\n"
	               "Usage: r_WaterVolumeReflections_VegetationViewDistRatio [0..4]\n"
	               "0 = engine recursive default (current behavior, default)\n"
	               "1 = main-view distance.");
	// End of Code Modification - Planar Reflection Independent Distance


	DefineConstIntCVar3("r_WaterReflectionsUseMinOffset", CV_r_waterreflections_use_min_offset, 1, VF_DUMPTODISK,
	                    "Activates water reflections use min distance offset.");

	REGISTER_CVAR3("r_WaterReflectionsMinVisiblePixelsUpdate", CV_r_waterreflections_min_visible_pixels_update, 0.05f, VF_DUMPTODISK,
	               "Activates water reflections if visible pixels above a certain threshold.");

	REGISTER_CVAR3("r_WaterReflectionsMinVisUpdateFactorMul", CV_r_waterreflections_minvis_updatefactormul, 20.0f, VF_DUMPTODISK,
	               "Activates update factor multiplier when water mostly occluded.");
	REGISTER_CVAR3("r_WaterReflectionsMinVisUpdateDistanceMul", CV_r_waterreflections_minvis_updatedistancemul, 10.0f, VF_DUMPTODISK,
	               "Activates update distance multiplier when water mostly occluded.");

	REGISTER_CVAR3("r_WaterCaustics", CV_r_watercaustics, 1, VF_RENDERER_CVAR,
	               "Toggles under water caustics.\n"
	               "Usage: r_WaterCaustics [0/1]\n"
	               "Default is 1 (enabled).");

	REGISTER_CVAR3("r_WaterCausticsDistance", CV_r_watercausticsdistance, 100.0f, VF_NULL,
	               "Toggles under water caustics max distance.\n"
	               "Usage: r_WaterCausticsDistance\n"
	               "Default is 100.0 meters");

	REGISTER_CVAR3("r_WaterCausticsDeferred", CV_r_watercausticsdeferred, 2, VF_NULL,
	               "Toggles under water caustics deferred pass.\n"
	               "Usage: r_WaterCausticsDeferred [0/1/2]\n"
	               "Default is 0 (disabled). 1 - enables. 2 - enables with stencil pre-pass");

	REGISTER_CVAR3("r_WaterVolumeCaustics", CV_r_watervolumecaustics, WATERVOLCAUSTICS_DEFAULT_VAL, VF_RENDERER_CVAR,
	               "Toggles advanced water caustics for watervolumes.\n"
	               "Usage: r_WaterVolumeCaustics [0/1]\n"
	               "Default is 0 (disabled). 1 - enables.");

	REGISTER_CVAR3("r_WaterVolumeCausticsDensity", CV_r_watervolumecausticsdensity, 128, VF_NULL,
	               "Density/resolution of watervolume caustic grid.\n"
	               "Usage: r_WaterVolumeCausticsDensity [16/256]\n"
	               "Default is 256");

	REGISTER_CVAR3("r_WaterVolumeCausticsSnapFactor", CV_r_watervolumecausticssnapfactor, 1.0f, VF_NULL,
	               "Distance in which to snap the vertex grid/projection (to avoid aliasing).\n"
	               "Usage: r_WaterVolumeCausticsSnapFactor [n]\n"
	               "Default is 1.0");

	REGISTER_CVAR3("r_WaterVolumeCausticsMaxDist", CV_r_watervolumecausticsmaxdistance, 35.0f, VF_NULL,
	               "Maximum distance in which caustics are visible.\n"
	               "Usage: r_WaterVolumeCausticsMaxDist [n]\n"
	               "Default is 35");

	REGISTER_CVAR3("r_WaterGodRays", CV_r_water_godrays, 1, VF_NULL,
	               "Enables under water god rays.\n"
	               "Usage: r_WaterGodRays [0/1]\n"
	               "Default is 1 (enabled).");

	REGISTER_CVAR3("r_WaterGodRaysDistortion", CV_r_water_godrays_distortion, 1, VF_NULL,
	               "Set the amount of distortion when underwater.\n"
	               "Usage: r_WaterGodRaysDistortion [n]\n"
	               "Default is 1.");

	REGISTER_CVAR3("r_WaterUpdateThread", CV_r_WaterUpdateThread, 5, VF_NULL,
	               "Enables water updating on separate thread (when MT supported).\n"
	               "Usage: r_WaterUpdateThread [0/1/2/3/4/n]\n"
	               "Default is 5 (enabled and on 5 hw thread).");

	REGISTER_CVAR3("r_Reflections", CV_r_reflections, 1, VF_DUMPTODISK,
	               "Toggles reflections.\n"
	               "Usage: r_Reflections [0/1]\n"
	               "Default is 1 (reflects).");

	REGISTER_CVAR3("r_ReflectionsOffset", CV_r_waterreflections_offset, 0.0f, VF_NULL, "");

	REGISTER_CVAR3("r_ReflectionsQuality", CV_r_reflections_quality, 3, VF_DUMPTODISK,
	               "Toggles reflections quality.\n"
	               "Usage: r_ReflectionsQuality [0/1/2/3]\n"
	               "Default is 0 (terrain only), 1 (terrain + particles), 2 (terrain + particles + brushes), 3 (everything)");

	DefineConstIntCVar3("r_DetailTextures", CV_r_detailtextures, 1, VF_DUMPTODISK,
	                    "Toggles detail texture overlays.\n"
	                    "Usage: r_DetailTextures [0/1]\n"
	                    "Default is 1 (detail textures on).");

	DefineConstIntCVar3("r_ReloadShaders", CV_r_reloadshaders, 0, VF_CHEAT,
	                    "Reloads shaders.\n"
	                    "Usage: r_ReloadShaders [0/1]\n"
	                    "Default is 0. Set to 1 to reload shaders.");

	REGISTER_CVAR3("r_DetailDistance", CV_r_detaildistance, 6.0f, VF_DUMPTODISK,
	               "Distance used for per-pixel detail layers blending.\n"
	               "Usage: r_DetailDistance (1-20)\n"
	               "Default is 6.");

	DefineConstIntCVar3("r_TexBindMode", CV_r_texbindmode, 0, VF_CHEAT,
	                    "Enable texture overrides.\n"
	                    "Usage: r_TexBindMode [0/1/2/4/5/6/7/8/9/10/11]\n"
	                    "\t1 - Force gray non-font maps\n"
	                    "\t5 - Force flat normal maps\n"
	                    "\t6 - Force white diffuse maps\n"
	                    "\t7 - Force diffuse maps to use mipmapdebug texture\n"
	                    "\t8 - Colour code diffuse maps to show minimum uploaded mip [0:green,1:cyan,2:blue,3:purple,4:magenta,5:yellow,6:orange,7:red,higher:white]\n"
	                    "\t9 - Colour code diffuse maps to show textures streaming in in green and out in red\n"
	                    "\t10 - Colour code diffuse maps that have requested a lower mip than the lowest available [-3: red, -2: yellow, -1: green]\n"
	                    "\t11 - Force white diffuse map and flat normal map\n"
	                    "\t12 - Visualise textures that have more or less mips in memory than needed\n"
	                    "Default is 0 (disabled).");
// Code Modification - Overlay POM: Preserve directional height occlusion independently of material reflectance.
	REGISTER_CVAR3("r_POMSelfShadows", CV_r_POMSelfShadows, 0, VF_REQUIRE_APP_RESTART,
	               "Enable dedicated POM shadows for terrain detail, roads and decals.\n"
	               "Requires renderer restart.");
// End of Code Modification - Overlay POM

	// Code Modification - Local Light Material Self Shadows: Use the existing self-shadow RT RGB layout so one CVar also defines the bounded light count.
	// Maintenance map for r_SelfShadowsLocalLights:
	// - StandardGraphicsPipeline.cpp / Include_HLSL_CPP_Shared.h: Select and publish the two strongest visible local lights.
	// - CommonZPass.cfi / Terrain.cfx / DeferredShading.cfx: Ray-march object, terrain, and decal height maps toward each selected light.
	// - SceneGBuffer.cpp / TiledShading.cfi / ForwardShading.cfi: Store R=Sun, G/B=local lights and apply only the matching channel to each light.
	REGISTER_CVAR3("r_SelfShadowsLocalLights", CV_r_SelfShadowsLocalLights, 0, VF_NULL,
	               "Enable direction-correct POM/OBM material self-shadows\n"
	               "from local Light Entities.\n"
	               "0 preserves the existing sun-only path.\n"
	               "1 selects one local light\n"
	               "2 selects two local lights\n"
	               "Values are clamped to 0-2.\n"
	               "Point and projector lights are eligible\n"
	               "Area lights keep their existing lighting\n"
	               "without this material self-shadow.\n"
	               "Usage: r_SelfShadowsLocalLights [0/1/2]\n"
	               "Default is 0.");
	// End of Code Modification - Local Light Material Self Shadows
	REGISTER_CVAR3("r_DrawNearShadows", CV_r_DrawNearShadows, 0, VF_NULL,
	               "Enable shadows for near objects.\n"
	               "Usage: r_DrawNearShadows [0/1]\n");
	// Code Modification - DrawNear Local Light Shadows: Runtime controls for the isolated first-person local-light shadow pipeline.
	// Maintenance map for r_DrawNearShadowsLocalLights:
	// - RenderView.cpp: Collect first-person casters, select local lights and build targeted frustums.
	// - D3DShadows.cpp: Keep eligible local-light frustums alive even when no world caster was gathered.
	// - ShadowMap.cpp: Allocate one depth target per selected light and render it through the local-light PSOs.
	// - ShadowMask.cpp / ShadowMaskGen.cfx: Sample each map into its owning light's mask slice.
	// - TiledLightVolumes.cpp: Let every face of a selected light consume the composed first-person result.
	// - Shadow_Renderer.h / ShadowUtils.cpp: Describe the standalone map layout and sampling transform.
	// - RenderView.h: Declare the LocalNearest frustum group, caster-bound storage and selected-light bookkeeping.
	// - RendererCVars.h / RendererCVars.cpp: Declare and register these opt-in controls; 0 keeps the original path.
	// - Engine/Config/CVarGroups/sys_spec_Shadows.cfg: Off on Low and Medium spec, enabled from High.
	REGISTER_CVAR3("r_DrawNearShadowsLocalLights", CV_r_DrawNearShadowsLocalLights, 0, VF_NULL,
	               "Enable targeted local Light Entity shadows for DrawNear objects.\n"
	               "Requires r_DrawNearShadows=1.\n"
	               "Uses r_ShadowsNearestMapResolution as the base resolution.\n"
	               "Usage: r_DrawNearShadowsLocalLights [0/1/2]\n"
	               "0 preserves the original sun-only path\n"
	               "and performs no local-light work.\n"
	               "1 selects the strongest eligible local lights\n"
	               "intersecting the first-person caster bounds.\n"
	               "2 uses one hard local-depth comparison\n"
	               "without PCF/contact hardening for diagnosis.\n"
	               "Default is 0.");
	REGISTER_CVAR3("r_DrawNearShadowsLocalLightsMax", CV_r_DrawNearShadowsLocalLightsMax, 2, VF_NULL,
	               "Maximum simultaneous local Light Entity shadows on DrawNear objects.\n"
	               "Clamped to 1-4.\n"
	               "Each selected light owns an independent nearest-local depth map.\n"
	               "Usage: r_DrawNearShadowsLocalLightsMax [1-4]\n"
	               "Default is 2.");
	REGISTER_CVAR3("r_DrawNearShadowsLocalLightsResolutionScale", CV_r_DrawNearShadowsLocalLightsResolutionScale, 1.0f, VF_NULL,
	               "Resolution multiplier applied only to local Light Entity\n"
	               "DrawNear shadow maps.\n"
	               "The base resolution remains r_ShadowsNearestMapResolution.\n"
	               "Clamped to 0.25-2.0 and 8192 pixels.\n"
	               "Usage: r_DrawNearShadowsLocalLightsResolutionScale [0.25-2.0]\n"
	               "Default is 1.0.");
	// End of Code Modification - DrawNear Local Light Shadows
	// Code Modification - DrawNear Shadow Bias: Match the tuned 5.5.2 controls while allowing runtime adjustment.
	REGISTER_CVAR3("r_DrawNearShadowsConstBias", CV_r_DrawNearShadowsConstBias, 0.0001f, VF_NULL,
	               "Constant depth bias applied when creating the DrawNear shadow frustum.\n"
	               "Default is 0.0001.");
	REGISTER_CVAR3("r_DrawNearShadowsDepthTestBiasScale", CV_r_DrawNearShadowsDepthTestBiasScale, 3.0f, VF_NULL,
	               "Multiplier applied to DrawNear shadow sampling depth bias.\n"
	               "Default is 3.0.");
	REGISTER_CVAR3("r_DrawNearShadowsSlopeBiasScale", CV_r_DrawNearShadowsSlopeBiasScale, 7.0f, VF_NULL,
	               "Multiplier applied to DrawNear shadow generation slope bias.\n"
	               "Default is 7.0.");
	REGISTER_CVAR3("r_DrawNearShadowsKernelScale", CV_r_DrawNearShadowsKernelScale, 0.1f, VF_NULL,
	               "Scale applied to the DrawNear PCF filtering kernel.\n"
	               "Default is 0.1.");
	REGISTER_CVAR3("r_DrawNearShadowsBoundsScale", CV_r_DrawNearShadowsBoundsScale, 0.2f, VF_NULL,
	               "Proportional margin added to each side\n"
	               "of the DrawNear shadow caster bounds.\n"
	               "Increase this value if long weapons are clipped at extreme sun angles.\n"
	               "Default is 0.2.");
	// End of Code Modification - DrawNear Shadow Bias
	REGISTER_CVAR3("r_NoDrawNear", CV_r_nodrawnear, 0, VF_RENDERER_CVAR,
	               "Disable drawing of near objects.\n"
	               "Usage: r_NoDrawNear [0/1]\n"
	               "Default is 0 (near objects are drawn).");
	REGISTER_CVAR3("r_DrawNearZRange", CV_r_DrawNearZRange, 0.12f, VF_NULL,
	               "Default is 0.1.");
	REGISTER_CVAR3("r_DrawNearFarPlane", CV_r_DrawNearFarPlane, 40.0f, VF_NULL,
	               "Default is 40.");
	REGISTER_CVAR3("r_DrawNearFoV", CV_r_drawnearfov, 60.0f, VF_NULL,
	               "Sets the FoV for drawing of near objects.\n"
	               "Usage: r_DrawNearFoV [n]\n"
	               "Default is 60.");

	REGISTER_CVAR3("r_Flares", CV_r_flares, FLARES_DEFAULT_VAL, VF_DUMPTODISK,
	               "Toggles lens flare effect.\n"
	               "Usage: r_Flares [0/1]\n"
	               "Default is 1 (on).");

	REGISTER_CVAR3("r_FlareHqShafts", CV_r_flareHqShafts, FLARES_HQSHAFTS_DEFAULT_VAL, VF_DUMPTODISK,
	               "Toggles high quality mode for point light shafts.\n"
	               "Usage: r_FlareHqShafts [0/1]\n"
	               "Default is 1 (on).");

	REGISTER_CVAR3("r_FlaresChromaShift", CV_r_FlaresChromaShift, 6.0f, VF_NULL,
	               "Set flares chroma shift amount.\n"
	               "Usage: r_FlaresChromaShift [n]\n"
	               "Default is 6\n"
	               "0 Disables");

	REGISTER_CVAR3("r_FlaresIrisShaftMaxPolyNum", CV_r_FlaresIrisShaftMaxPolyNum, 200, VF_NULL,
	               "Set the maximum number of polygon of IrisShaft.\n"
	               "Usage : r_FlaresIrisShaftMaxPolyNum [n]\n"
	               "Default is 200\n"
	               "0 Infinite");

	REGISTER_CVAR3("r_FlaresEnableColorGrading", CV_r_FlaresEnableColorGrading, 1, VF_NULL,
	               "Toggles color grading on lens flares.\n"
	               "Usage : r_FlaresEnableColorGrading [n]\n"
	               "Default is 1 (on).");

	REGISTER_CVAR3_CB("r_FlaresTessellationRatio", CV_r_FlaresTessellationRatio, 1, VF_NULL,
	                  "Set the tessellation rate of flares. 1 is the original mesh.\n"
	                  "Usage : r_FlaresTessellationRatio 0.5\n"
	                  "Default is 1.0\n"
	                  "Range is from 0 to 1", OnChange_CV_r_FlaresTessellationRatio);

	REGISTER_CVAR3_CB("r_Gamma", CV_r_gamma, 1.0f, VF_DUMPTODISK,
	                  "Adjusts the graphics card gamma correction (fast, needs hardware support, affects also HUD and desktop)\n"
	                  "Usage: r_Gamma 1.0\n"
	                  "1 off (default)",
	                  OnChange_CV_r_Monitor);
	REGISTER_CVAR3_CB("r_Brightness", CV_r_brightness, 0.5f, VF_DUMPTODISK,
	                  "Sets the display brightness.\n"
	                  "Usage: r_Brightness 0.5\n"
	                  "Default is 0.5.",
	                  OnChange_CV_r_Monitor);
	REGISTER_CVAR3_CB("r_Contrast", CV_r_contrast, 0.5f, VF_DUMPTODISK,
	                  "Sets the display contrast.\n"
	                  "Usage: r_Contrast 0.5\n"
	                  "Default is 0.5.",
	                  OnChange_CV_r_Monitor);

	DefineConstIntCVar3("r_NoHWGamma", CV_r_nohwgamma, 2, VF_DUMPTODISK,
	                    "Sets renderer to ignore hardware gamma correction.\n"
	                    "Usage: r_NoHWGamma [0/1/2]\n"
	                    "0 - allow hardware gamma correction\n"
	                    "1 - disable hardware gamma correction\n"
	                    "2 - disable hardware gamma correction in Editor\n");

	DefineConstIntCVar3("r_wireframe", CV_r_wireframe, R_SOLID_MODE, VF_CHEAT, "Toggles wireframe rendering mode");
	// Code Modification - Water Wireframe Debug: Ocean and water volumes are drawn by the water stage,
	// which the wireframe debug view skips, so they have their own pass and can be hidden per type.
	REGISTER_CVAR3("r_OceanWireframe", CV_r_OceanWireframe, 1, VF_CHEAT,
	               "Controls whether the generated ocean mesh is included\n"
	               "in wireframe rendering (r_wireframe).\n"
	               "Usage: r_OceanWireframe [0/1]\n"
	               "0 - hide ocean wireframe while keeping\n"
	               "other wireframe debug geometry visible\n"
	               "1 - show ocean wireframe\n");
	REGISTER_CVAR3("r_WaterVolumeWireframe", CV_r_WaterVolumeWireframe, 1, VF_CHEAT,
	               "Controls whether water volume and river surface meshes are included\n"
	               "in wireframe rendering (r_wireframe).\n"
	               "Usage: r_WaterVolumeWireframe [0/1]\n"
	               "0 - hide water volume wireframe while keeping\n"
	               "other wireframe debug geometry visible\n"
	               "1 - show water volume wireframe\n");
	// End of Code Modification - Water Wireframe Debug

	REGISTER_CVAR3("r_GetScreenShot", CV_r_GetScreenShot, 0, VF_NULL,
	               "To capture one screenshot (variable is set to 0 after capturing)\n"
	               "0=do not take a screenshot (default), 1=save a screenshot (together with .HDR if enabled), 2=save a screenshot");

	DefineConstIntCVar3("r_Character_NoDeform", CV_r_character_nodeform, 0, VF_NULL, "");

	DefineConstIntCVar3("r_Log", CV_r_log, 0, VF_CHEAT,
	                    "Logs rendering information to Direct3DLog.txt.\n"
	                    "Use negative values to log a single frame.\n"
	                    "Usage: r_Log +/-[0/1/2/3/4]\n"
	                    "	1: Logs a list of all shaders without profile info.\n"
	                    "	2: Log contains a list of all shaders with profile info.\n"
	                    "	3: Logs all API function calls.\n"
	                    "	4: Highly detailed pipeline log, including all passes,\n"
	                    "			states, lights and pixel/vertex shaders.\n"
	                    "Default is 0 (off). Use this function carefully, because\n"
	                    "log files grow very quickly.");

	DefineConstIntCVar3("r_LogVidMem", CV_r_logVidMem, 0, VF_CHEAT,
	                    "Logs vid mem information to VidMemLog.txt.");

	DefineConstIntCVar3("r_Stats", CV_r_stats, 0, VF_CHEAT,
	                    "Toggles render statistics.\n"
	                    "0=disabled,\n"
	                    "1=global render stats,\n"
	                    "2=print shaders for selected object,\n"
	                    "3=CPU times of render passes and video memory usage,\n"
	                    "4=CPU times of render passes,\n"
	                    "5=Occlusion query calls (calls to mfDraw/mfReadResult_Now/mfReadResult_Try),\n"
	                    "6=display per-instance drawcall count,\n"
	                    "8=Info about instanced DIPs,\n"
	                    "13=print info about cleared RT's,\n"
	                    "Usage: r_Stats [0/1/n]");

	DefineConstIntCVar3("r_statsMinDrawCalls", CV_r_statsMinDrawcalls, 0, VF_CHEAT,
	                    "Minimum drawcall amount to display for use with r_Stats 6");

	DefineConstIntCVar3("r_profiler", CV_r_profiler, 0, VF_NULL,
	                    "Display render pipeline profiler.\n"
	                    "  0: Disabled\n"
	                    "  1: Basic overview\n"
	                    "  2: Detailed pass stats\n");

	REGISTER_CVAR3("r_HDRDithering", CV_r_HDRDithering, 1, VF_NULL,
	               "Toggles hdr dithering.\n"
	               "  0: disabled\n"
	               "  1: enabled\n");

	REGISTER_CVAR3("r_profilerTargetFPS", CV_r_profilerTargetFPS, 30.0f, VF_NULL,
	               "Target framerate for application.");

	REGISTER_CVAR3("r_profilerSmoothingWeight", CV_r_profilerSmoothingWeight, 0.1f, VF_NULL,
	               "Set how much the current time measurement weights into the previous one.\n"
	               "  Single Exponential Smoothing -> (1-a)*oldVal + a*newVal\n"
	               "  Range: [0.0, 1.0]");

	// Code Modification - Unpresented Frames: the graphics driver holds windows that are not in the foreground at a fixed
	// frame rate when they present, which makes unattended measurements meaningless.
	REGISTER_CVAR3("r_SkipPresent", CV_r_SkipPresent, 0, VF_NULL,
	               "Render frames without presenting them to the window,\n"
	               "for measurements on a hidden desktop.\n"
	               "The window shows nothing while it is 1.\n"
	               "Usage: r_SkipPresent [0/1]");
	// End of Code Modification - Unpresented Frames
	REGISTER_CVAR3("r_VSync", CV_r_vsync, 1, VF_RESTRICTEDMODE | VF_DUMPTODISK,
	               "Toggles vertical sync.\n"
	               "0: Disabled\n"
	               "1: Enabled\n");

#if defined(SUPPORT_DEVICE_INFO_USER_DISPLAY_OVERRIDES)
	REGISTER_CVAR3("r_overrideRefreshRate", CV_r_overrideRefreshRate, 0, VF_RESTRICTEDMODE | VF_DUMPTODISK,
	               "Enforces specified refresh rate when running in fullscreen (0=off).");
	REGISTER_CVAR3("r_overrideScanlineOrder", CV_r_overrideScanlineOrder, 0, VF_RESTRICTEDMODE | VF_DUMPTODISK,
	               "Enforces specified scanline order when running in fullscreen.\n"
	               "0=off,\n"
	               "1=progressive,\n"
	               "2=interlaced (upper field first),\n"
	               "3=interlaced (lower field first)\n"
	               "Usage: r_overrideScanlineOrder [0/1/2/3]");
#endif
	DefineConstIntCVar3("r_UseESRAM", CV_r_useESRAM, 1, 0,
	                    "Toggles using ESRAM for GPU resources (Durango only)\n"
	                    "Usage: r_UseESRAM [0/1]");
	//DefineConstIntCVar3("r_MeasureOverdraw", CV_r_measureoverdraw, 0, VF_CHEAT,
	//                    "Activate a special rendering mode that visualize the rendering cost of each pixel by color.\n"
	//                    "0=off,\n"
	//                    "1=pixel shader instructions,\n"
	//                    "2=pass count,\n"
	//                    "3=vertex shader instructions,\n"
	//                    "4=overdraw estimation with 360 Hi-Z,\n"
	//                    "Usage: r_MeasureOverdraw [0/1/2/3/4]");
	REGISTER_CVAR3("r_MeasureOverdrawScale", CV_r_measureoverdrawscale, 1.5f, VF_CHEAT, "");

	DefineConstIntCVar3("r_PrintMemoryLeaks", CV_r_printmemoryleaks, 0, VF_NULL, "");
	DefineConstIntCVar3("r_ReleaseAllResourcesOnExit", CV_r_releaseallresourcesonexit, 1, VF_NULL, "");

	DefineConstIntCVar3("r_VegetationSpritesDebug", CV_r_VegetationSpritesGenDebug, 0, VF_DEPRECATED, "[DEPRECATED]");
	DefineConstIntCVar3("r_VegetationSpritesMaxLightingUpdates", CV_r_VegetationSpritesMaxLightingUpdates, 8, VF_DEPRECATED, "[DEPRECATED]");
	DefineConstIntCVar3("r_ZPassOnly", CV_r_ZPassOnly, 0, VF_CHEAT, "");
	DefineConstIntCVar3("r_VegetationSpritesNoGen", CV_r_VegetationSpritesNoGen, 0, VF_DEPRECATED, "[DEPRECATED]");
	DefineConstIntCVar3("r_VegetationSpritesGenAlways", CV_r_VegetationSpritesGenAlways, 0, VF_DEPRECATED, "[DEPRECATED]");
	REGISTER_CVAR3("r_VegetationSpritesTexRes", CV_r_VegetationSpritesTexRes, 128, VF_DEPRECATED, "[DEPRECATED]");

	REGISTER_CVAR3("r_ShowVideoMemoryStats", CV_r_ShowVideoMemoryStats, 0, VF_NULL, "");
	REGISTER_COMMAND("r_ShowRenderTarget", &Cmd_ShowRenderTarget, VF_CHEAT, CDebugRenderTargetsStage::showRenderTargetHelp);

	REGISTER_CVAR3("r_PipelineResourceDiscardAfterFrame", CV_r_PipelineResourceDiscardAfterFrame, 0, VF_NULL,
	               "0=Off,\n"
                   "1=Allow for CharacterToolPipeline only,\n"
	               "2=Allow for all graphics pipelines");
	REGISTER_CVAR3("r_BreakOnError", CV_r_BreakOnError, 0, VF_NULL, "calls debugbreak on illegal behaviour");
	REGISTER_CVAR3("r_durango_async_dips", CV_r_durango_async_dips, 0, VF_NULL, "enables async dip submission on durango");
	REGISTER_CVAR3("r_durango_async_dips_sync", CV_r_durango_async_dips_sync, 9999, VF_CHEAT, "enables async dip submission sync on durango");
	REGISTER_CVAR3("r_D3D12SubmissionThread", CV_r_D3D12SubmissionThread, 15, VF_NULL,
	               "Run DX12 command queue submission tasks from dedicated thread(s).\n"
	               "0=Off,\n"
	               "+1=Direct (default off),\n"
	               "+2=Bundle (default off),\n"
	               "+4=Compute (default off),\n"
	               "+8=Copy (default on)\n"
	               "Usage: r_D3D12SubmissionThread [0-15]");
#if (CRY_RENDERER_DIRECT3D >= 120)
	// Code Modification - DX12 Shadow Draw Recording: Preserve parallel recording by default.
	REGISTER_CVAR3("r_D3D12ShadowDrawJobs", CV_r_D3D12ShadowDrawJobs, 1, VF_NULL,
	               "Control DX12 shadow draw recording.\n"
	               "1 = use the global draw job settings.\n"
	               "0 = record shadow draws on the core list.");
#endif
	REGISTER_CVAR3("r_D3D12WaitableSwapChain", CV_r_D3D12WaitableSwapChain, 0, VF_REQUIRE_APP_RESTART | VF_CHEAT,
	               "Enables highest performance in windowed mode (does not allow switching to fullscreen).");
	REGISTER_CVAR3("r_D3D12BatchResourceBarriers", CV_r_D3D12BatchResourceBarriers, 2, VF_NULL,
	               "Enables batching of resource barriers.\n"
	               "0=Off,\n"
	               "1=On,\n"
	               "2=On + actively rewrite redundant barriers\n"
	               "Usage: r_D3D12BatchResourceBarriers [0-2]");
	REGISTER_CVAR3("r_D3D12EarlyResourceBarriers", CV_r_D3D12EarlyResourceBarriers, 0, VF_NULL,
	               "Enables explicitly scheduled split barriers.");
	REGISTER_CVAR3("r_D3D12AsynchronousCompute", CV_r_D3D12AsynchronousCompute, 0, VF_NULL,
	               "Enables asynchronous compute for different sub-systems.\n"
	               "Setting this to a non-zero value also enables concurrent UAV access.\n"
	               "0=Off,\n"
	               "+1=GPU-Skinning (default off),\n"
	               "+2=GPU-Particles (default off),\n"
	               "+4=Tiled-Shading (default off),\n"
	               "+8=Volumetric-Clouds (default off)\n"
	               "Usage: r_D3D12SubmissionThread [0-15]");
	REGISTER_CVAR3("r_D3D12HardwareComputeQueue", CV_r_D3D12HardwareComputeQueue, 1, VF_NULL,
	               "Selects the hardware queue on which compute tasks run.\n"
	               "0=Direct Queue,\n"
	               "1=Compute Queue\n"
	               "Usage: r_D3D12HardwareComputeQueue [0-1]");
	REGISTER_CVAR3("r_D3D12HardwareCopyQueue", CV_r_D3D12HardwareCopyQueue, 2, VF_NULL,
	               "Selects the hardware queue on which copy tasks run.\n"
	               "0=Direct Queue,\n"
	               "1=Compute Queue,\n"
	               "2=Copy Queue\n"
	               "Usage: r_D3D12HardwareCopyQueue [0-2]");

#if (CRY_RENDERER_DIRECT3D >= 120)
	if (ICVar* pVar = gEnv->pConsole->GetCVar("r_D3D12HardwareComputeQueue"))
	{
		pVar->AddOnChange(OnChange_CV_D3D12HardwareComputeQueue);
	}
	if (ICVar* pVar = gEnv->pConsole->GetCVar("r_D3D12HardwareCopyQueue"))
	{
		pVar->AddOnChange(OnChange_CV_D3D12HardwareCopyQueue);
	}
#endif

	REGISTER_CVAR3("r_ReprojectOnlyStaticObjects", CV_r_ReprojectOnlyStaticObjects, 1, VF_NULL, "Forces a split in the zpass, to prevent moving object from beeing reprojected");
	REGISTER_CVAR3("r_FlushToGPU", CV_r_FlushToGPU, 1, VF_NULL,
	               "Configure gpu-work flushing behaviour"
	               "0: Flush at end-frame only"
	               "1: Flush at positions where the character of the work changes drastically (Flash vs. Scene vs. Post vs. Uploads etc.)");

	REGISTER_CVAR3("r_EnableDebugLayer", CV_r_EnableDebugLayer, 0, VF_NULL,
	               "Enable Graphics API specific debug layer"
	               "0: Debug layers disabled"
	               "1: Debug layers enabled"
	               "2: (DX12 specific) Enable GBV (GPU-Based Validation) in addition to debug layers");
	REGISTER_CVAR3("r_NoDraw", CV_r_NoDraw, 0, VF_NULL, "Disable submitting of certain draw operations: 1-(Do not process render objects at all), 2-(Do not submit individual render objects), 3-(No DrawIndexed) 4-Disable entire GraphicsPipeline execution.");
	REGISTER_CVAR3("r_UpdateInstances", CV_r_UpdateInstances, 0, VF_NULL, "Enabling runtime instancing CB updatings each frame");

	REGISTER_CVAR3("r_ParticlesTessellation", CV_r_ParticlesTessellation, 1, VF_NULL, "Enables particle tessellation for higher quality lighting. (DX11 only)");
	REGISTER_CVAR3("r_ParticlesTessellationTriSize", CV_r_ParticlesTessellationTriSize, 16, VF_NULL, "Sets particles tessellation triangle screen space size in pixels (DX11 only)");

	REGISTER_CVAR3("r_ZFightingDepthScale", CV_r_ZFightingDepthScale, 0.995f, VF_CHEAT, "Controls anti z-fighting measures in shaders (scaling homogeneous z).");
	REGISTER_CVAR3("r_ZFightingExtrude", CV_r_ZFightingExtrude, 0.001f, VF_CHEAT, "Controls anti z-fighting measures in shaders (extrusion along normal in world units).");

	REGISTER_CVAR3("r_OverdrawComplexity", CV_r_OverdrawComplexity, 0, VF_RENDERER_CVAR,
	               "Enables visualization of depth- and quad-overdraw complexity.\n"
	               "Making the mode negative results in all evaluations taking ZPrePass into account."
	               "Usage: r_OverdrawComplexity [0/1/2/3/4]\n"
	               "0: no overdraw shown (default)\n"
	               "1: overdraw without any culling\n"
	               "2: overdraw with depth culling (z-test)\n"
	               "3: rejection rate with depth culling (z-test)\n"
	               "4: overdraw without any culling, including quad-overdraw (dead lanes)\n"
	               "5: overdraw with depth culling (z-test), including quad-overdraw (dead lanes)\n"
	               "6: rejection rate with depth culling (z-test), including quad-overdraw (dead lanes)\n");

	REGISTER_CVAR3("r_OverdrawComplexityBluePoint", CV_r_OverdrawComplexityBluePoint, 4.0f, 0,
	               "Specifies which integer count is anchored at dark blue (2,25,147). Default is 4.\n"
	               "Usage: r_OverdrawComplexityBluePoint [n]\n");
	REGISTER_CVAR3("r_OverdrawComplexitySmoothness", CV_r_OverdrawComplexitySmoothness, 1.25f, 0,
	               "Smoothness of the logarithmic mapping of the counts (the value is the log-base).\n"
	               "Smaller values produce a steeper mapping than larger values.\n"
	               "Usage: r_OverdrawComplexitySmoothness [n]\n");
	REGISTER_CVAR3("r_OverdrawComplexityCompression", CV_r_OverdrawComplexityCompression, 1.0f, 0,
	               "Amount of compression applied after logarithmic mapping (linear divisor).\n"
	               "Usage: r_OverdrawComplexityCompression [n]\n");
	
	REGISTER_CVAR3("r_enableAltTab", CV_r_enableAltTab, 1, VF_NULL,
	               "Toggles alt tabbing in and out of fullscreen when the game is not in devmode.\n"
	               "Usage: r_enableAltTab [toggle]\n"
	               "Notes: Should only be added to system.cfg and requires a restart");

	REGISTER_CVAR3("r_StereoEnableMgpu", CV_r_StereoEnableMgpu, 1, VF_DUMPTODISK,
	               "Sets support for multi GPU stereo rendering.\n"
	               "Usage: r_StereoEnableMgpu [0=disabled/else=enabled]\n"
	               "0: Disable multi-GPU for dual rendering\n"
	               " 1: Enable multi-GPU for dual rendering\n"
	               "-1: Enable multi-GPU for dual rendering, but run on only one GPU (simulation)\n");

#undef VRDEVICE_STEREO_OUTPUT_INFO

	REGISTER_CVAR3("r_StereoFlipEyes", CV_r_StereoFlipEyes, 0, VF_DUMPTODISK,
	               "Flip eyes in stereo mode.\n"
	               "Usage: r_StereoFlipEyes [0=off/1=on]\n"
	               "0: don't flip\n"
	               "1: flip\n");

	REGISTER_CVAR3("r_stereoScaleCoefficient", CV_r_stereoScaleCoefficient, 1.0f, VF_NULL,
	               "Multiplier which influences the perceived scale of the world in VR (1.f = no effect, 0.25 = you are about 1/4th the size).");

	REGISTER_CVAR3("r_StereoStrength", CV_r_StereoStrength, 1.0f, VF_DUMPTODISK,
	               "Multiplier which influences the strength of the stereo effect.");

	REGISTER_CVAR3("r_StereoEyeDist", CV_r_StereoEyeDist, 0.02f, VF_DUMPTODISK,
	               "[For 3D TV] Maximum separation between stereo images in percentage of the screen.");

	REGISTER_CVAR3("r_StereoScreenDist", CV_r_StereoScreenDist, 0.25f, VF_DUMPTODISK,
	               "Distance to plane where stereo parallax converges to zero.");

	REGISTER_CVAR3("r_StereoNearGeoScale", CV_r_StereoNearGeoScale, 0.65f, VF_DUMPTODISK,
	               "Scale for near geometry (weapon) that gets pushed into the screen");

	REGISTER_CVAR3("r_StereoHudScreenDist", CV_r_StereoHudScreenDist, 0.5f, VF_DUMPTODISK,
	               "Distance to plane where hud stereo parallax converges to zero.\n"
	               "If not zero, HUD needs to be rendered two times.");

	REGISTER_CVAR3("r_StereoGammaAdjustment", CV_r_StereoGammaAdjustment, 0.12f, VF_DUMPTODISK,
	               "Additional adjustment to the graphics card gamma correction when Stereo is enabled.\n"
	               "Usage: r_StereoGammaAdjustment [offset]"
	               "0: off");

	// Code Modification - Internal Render Scale: Allow 2x at 4K while retaining the device texture limit.
	REGISTER_CVAR3("r_CustomResMaxSize", CV_r_CustomResMaxSize, 8192, VF_REQUIRE_APP_RESTART, "Maximum resolution of custom resolution rendering");
	REGISTER_CVAR3("r_CustomResExtendedRange", CV_r_CustomResExtendedRange, 0, VF_RENDERER_CVAR, "Allow custom rendering sizes of 20 to 200 percent of the display size.");
	// End of Code Modification - Internal Render Scale
	REGISTER_CVAR3("r_CustomResWidth", CV_r_CustomResWidth, 0, VF_DUMPTODISK | VF_RENDERER_CVAR, "Width of custom resolution rendering");
	REGISTER_CVAR3("r_CustomResHeight", CV_r_CustomResHeight, 0, VF_DUMPTODISK | VF_RENDERER_CVAR, "Height of custom resolution rendering");
	REGISTER_CVAR3("r_CustomResPreview", CV_r_CustomResPreview, 1, VF_NULL, "Enable/disable preview of custom resolution rendering in viewport"
	                                                                        "(0 - no preview, 1 - scaled to match viewport, 2 - custom resolution clipped to viewport");
	REGISTER_CVAR3("r_Supersampling", CV_r_Supersampling, 1, VF_NULL, "Use supersampled antialiasing"
	                                                                  "(1 - 1x1 no SSAA, 2 - 2x2, 3 - 3x3 ...)");
	REGISTER_CVAR3("r_SupersamplingFilter", CV_r_SupersamplingFilter, 0, VF_NULL, "Filter method to use when resolving supersampled output"
	                                                                              "\n0 - Box filter"
	                                                                              "\n1 - Tent filter"
	                                                                              "\n2 - Gaussian filter"
	                                                                              "\n3 - Lanczos filter");

#if CRY_PLATFORM_DESKTOP
	REGISTER_COMMAND("r_PrecacheShaderList", &ShadersPrecacheList, VF_NULL, "");
	REGISTER_COMMAND("r_StatsShaderList", &ShadersStatsList, VF_NULL, "");
#endif

	REGISTER_CVAR3("r_FogDepthTest", CV_r_FogDepthTest, -0.0005f, VF_NULL,
	               "Enables per-pixel culling for deferred volumetric fog pass.\n"
	               "Fog computations for all pixels closer than a given depth value will be skipped.\n"
	               "Usage: r_FogDepthTest z with...\n"
	               "  z = 0, culling disabled\n"
	               "  z > 0, fixed linear world space culling depth\n"
	               "  z < 0, optimal culling depth will be computed automatically based on camera direction and fog settings");

#if defined(VOLUMETRIC_FOG_SHADOWS)
	REGISTER_CVAR3("r_FogShadows", CV_r_FogShadows, 0, VF_NULL,
	               "Enables deferred volumetric fog shadows\n"
	               "Usage: r_FogShadows [0/1/2]\n"
	               "  0: off\n"
	               "  1: standard resolution\n"
	               "  2: reduced resolution\n");
	REGISTER_CVAR3("r_FogShadowsMode", CV_r_FogShadowsMode, 0, VF_NULL,
	               "Ray-casting mode for shadowed fog\n"
	               "Usage: r_FogShadowsMode [0/1]\n"
	               "  0: brute force shadowmap sampling\n"
	               "  1: optimized shadowmap sampling\n");
#endif
	REGISTER_CVAR3("r_FogShadowsWater", CV_r_FogShadowsWater, 1, VF_NULL, "Enables volumetric fog shadows for watervolumes");
	// Code Modification - Water Fog Shadows: The march samples the sun cascades along the view ray inside the water,
	// so it works with e_VolumetricFog 0 and 1.
	// Code Modification - Water Fog Froxels: Value 2 puts the water medium into the volumetric fog froxels (sun shadows
	// and light entities from the volumetric fog), and falls back to 1 when the volumetric fog does not run.
	// End of Code Modification - Water Fog Froxels
	REGISTER_CVAR3("r_WaterVolumeFogShadows", CV_r_WaterVolumeFogShadows, 1, VF_NULL,
	               "Sun shadows (light shafts) inside the water volume fog.\n"
	               "Strength is the water volume entity Fog Shadowing.\n"
	               "Usage: r_WaterVolumeFogShadows [0/1/2]\n"
	               "0 = original path (r_FogShadowsWater)\n"
	               "1 = shadow march in the water fog, normal and volumetric fog\n"
	               "2 = in the volumetric fog (e_VolumetricFog 1),\n"
	               "    else as 1");
	REGISTER_CVAR3("r_OceanFogShadows", CV_r_OceanFogShadows, 1, VF_NULL,
	               "Sun shadows (light shafts) inside the underwater ocean fog.\n"
	               "Strength is the ocean material Underwater Fog Shadowing.\n"
	               "Usage: r_OceanFogShadows [0/1/2]\n"
	               "0 = original path (r_FogShadowsWater)\n"
	               "1 = shadow march in the water fog, normal and volumetric fog\n"
	               "2 = in the volumetric fog (e_VolumetricFog 1),\n"
	               "    else as 1");
	// End of Code Modification - Water Fog Shadows
	// Code Modification - Water Fog Lights: Light entities (point, projector, area) from the tiled light list
	// scatter into the water fog. Strength is fixed; the fog color still tints the light.
	REGISTER_CVAR3("r_WaterVolumeFogLights", CV_r_WaterVolumeFogLights, 1, VF_NULL,
	               "Light entities light the water volume fog.\n"
	               "Usage: r_WaterVolumeFogLights [0/1]\n"
	               "0 = off (original path)\n"
	               "1 = point, projector and area lights scatter into the fog");
	REGISTER_CVAR3("r_OceanFogLights", CV_r_OceanFogLights, 1, VF_NULL,
	               "Light entities light the underwater ocean fog.\n"
	               "Usage: r_OceanFogLights [0/1]\n"
	               "0 = off (original path)\n"
	               "1 = point, projector and area lights scatter into the fog");
	// End of Code Modification - Water Fog Lights

	DefineConstIntCVar3("r_HideSunInCubemaps", CV_r_HideSunInCubemaps, 1, VF_NULL,
	                    "Stops the sun being drawn during cubemap generation.\n");

	DefineConstIntCVar3("r_CubemapGenerationTimeout", CV_r_CubemapGenerationTimeout, 100, VF_NULL,
	                    "Maximum number of frames cubemap generation waits for streaming operations to complete.\n");

	REGISTER_CVAR3("r_FlashMatTexResQuality", CV_r_FlashMatTexResQuality, 1.0f, VF_NULL,
	               "Texture resolution quality of flash materials.\n"
	               "Only used if flash asset is tagged CE_HQR!");

	REGISTER_CVAR3("r_DynTexSourceSharedRTWidth", CV_r_DynTexSourceSharedRTWidth, 0, VF_NULL,
	               "Width override for shared RT for dynamic texture sources. Takes effect when bigger than 0.");

	REGISTER_CVAR3("r_DynTexSourceSharedRTHeight", CV_r_DynTexSourceSharedRTHeight, 0, VF_NULL,
	               "Height override of shared RT for dynamic texture sources. Takes effect when bigger than 0.");

	REGISTER_CVAR3("r_DynTexSourceUseSharedRT", CV_r_DynTexSourceUseSharedRT, 0, VF_REQUIRE_LEVEL_RELOAD,
	               "Defines if dynamic flash textures are rendered into shared RT\n"
	               "Usage: r_DynTexSourceUseSharedRT [0/1].\n"
	               "0: Use Unique RT for each dynamic flash texture (with alpha support)\n"
	               "1: Use Shared RT for all dynamic flash textures (no alpha support!)\n"
	               "Disabled by default. Requires level reload to change.");

	// more details: http://en.wikipedia.org/wiki/Overscan
	// Microsoft's Xbox game developer guidelines recommend using 85 percent of the screen width and height,[7] or a title safe area of 7.5% per side.
	REGISTER_COMMAND("r_OverscanBorders", &cmd_OverscanBorders, VF_NULL,
	                 "Changes the size of the overscan borders for the left/right and top/bottom\n"
	                 "of the screen for adjusting the title safe area. This is for logo placements\n"
	                 "and text printout to account for the TV overscan and is mostly needed for consoles.\n"
	                 "If only one value is specified, the overscan borders for left/right and top/bottom\n"
	                 "are set simultaneously, but you may also specify different percentages for left/right\n"
	                 "and top/bottom.\n"
	                 "Usage: r_OverscanBorders [0..25]\n"
	                 "       r_OverscanBorders [0..25] [0..25]\n"
	                 "Default is 0=off, >0 defines the size of the overscan borders for left/right\n"
	                 "or top/bottom as percentages of the whole screen size (e.g. 7.5).");

#if CRY_PLATFORM_WINDOWS || CRY_PLATFORM_APPLE || CRY_PLATFORM_LINUX || CRY_PLATFORM_ANDROID
	float overscanBorderScale = 0.0f;
#else
	float overscanBorderScale = 0.03f; // Default consoles to sensible overscan border
#endif
	REGISTER_CVAR3_CB("r_OverscanBorderScaleX", s_overscanBorders.x, overscanBorderScale, VF_NULL,
	                  "Sets the overscan border width scale\n"
	                  "Usage: r_OverscanBorderScaleX [0.0->0.25]",
	                  OnChange_r_OverscanBorderScale);

	REGISTER_CVAR3_CB("r_OverscanBorderScaleY", s_overscanBorders.y, overscanBorderScale, VF_NULL,
	                  "Sets the overscan border height scale\n"
	                  "Usage: r_OverscanBorderScaleY [0.0->0.25]",
	                  OnChange_r_OverscanBorderScale);

#if defined(ENABLE_RENDER_AUX_GEOM)
	const int defValAuxGeomEnable = 1;
	REGISTER_CVAR2("r_enableAuxGeom", &CV_r_enableauxgeom, defValAuxGeomEnable, VF_REQUIRE_APP_RESTART, "Enables aux geometry rendering.");
#endif

	REGISTER_CVAR3("r_GeomCacheInstanceThreshold", CV_r_GeomCacheInstanceThreshold, 10, VF_NULL, "Threshold after which instancing is used to draw geometry cache pieces");

	REGISTER_CVAR3("r_VisAreaClipLightsPerPixel", CV_r_VisAreaClipLightsPerPixel, 1, VF_NULL, "Per pixel light/cubemap culling for vis areas: 0=off, 1=on");

	REGISTER_CVAR3("r_VolumetricFogTexScale", CV_r_VolumetricFogTexScale, 10, VF_NULL,
	               "Width and height scale factor (divided by screen resolution) for volume texture.\n"
	               "Acceptable value is more than equal 2.\n"
	               );
	REGISTER_CVAR3("r_VolumetricFogTexDepth", CV_r_VolumetricFogTexDepth, 32, VF_NULL,
	               "Depth resolution of volume texture.\n"
	               "Huge value runs out of performance and video memory.\n"
	               );
	// Code Modification - Volumetric Fog Grid Pixel Cap: Fog is low frequency, so above 1080p a screen-proportional grid mostly adds cost.
	REGISTER_CVAR3("r_VolumetricFogGridPixelCap", CV_r_VolumetricFogGridPixelCap, 0, VF_NULL,
	               "Sizes the volumetric fog grid as if the render\n"
	               "resolution were at most 1920x1080 (aspect kept).\n"
	               "Froxels get larger above 1080p; depth slices unchanged.\n"
	               "No change at 1080p or below.\n"
	               "0 = off (original), 1 = on");
	// End of Code Modification - Volumetric Fog Grid Pixel Cap
	REGISTER_CVAR3("r_VolumetricFogReprojectionBlendFactor", CV_r_VolumetricFogReprojectionBlendFactor, 0.9f, VF_NULL,
	               "Adjust the blend factor of temporal reprojection.\n"
	               "Acceptable value is between 0 and 1.\n"
	               "0 means temporal reprojecton is off.\n"
	               );
	REGISTER_CVAR3("r_VolumetricFogSample", CV_r_VolumetricFogSample, 0, VF_NULL,
	               "Adjust number of sample points.\n"
	               "0: 1 sample point in a voxel\n"
	               "1: 2 sample points in a voxel\n"
	               "2: 4 sample points in a voxel\n"
	               );
	REGISTER_CVAR3("r_VolumetricFogShadow", CV_r_VolumetricFogShadow, 1, VF_NULL,
	               "Adjust shadow sample count per sample point.\n"
	               "0: 1 shadow sample per sample point\n"
	               "1: 2 shadow samples per sample point \n"
	               "2: 3 shadow samples per sample point\n"
	               "3: 4 shadow samples per sample point\n"
	               );
	REGISTER_CVAR3("r_VolumetricFogDownscaledSunShadow", CV_r_VolumetricFogDownscaledSunShadow, 1, VF_NULL,
	               "Enable replacing sun shadow maps with downscaled shadow maps or static shadow map if possible.\n"
	               "0: disabled\n"
	               "1: replace first and second cascades with downscaled shadow maps. the others are replaced with static shadow map if possible.\n"
	               "2: replace first, second, and third cascades with downscaled shadow maps. the others are replaced with static shadow map if possible.\n"
	               );
	REGISTER_CVAR3("r_VolumetricFogDownscaledSunShadowRatio", CV_r_VolumetricFogDownscaledSunShadowRatio, 1, VF_NULL,
	               "Set downscale ratio for sun shadow maps\n"
	               "0: 1/4 downscaled sun shadow maps\n"
	               "1: 1/8 downscaled sun shadow maps\n"
	               "2: 1/16 downscaled sun shadow maps\n"
	               );
	REGISTER_CVAR3("r_VolumetricFogReprojectionMode", CV_r_VolumetricFogReprojectionMode, 1, VF_NULL,
	               "Set the mode of ghost reduction for temporal reprojection.\n"
	               "0: conservative\n"
	               "1: advanced"
	               );
	REGISTER_CVAR3("r_VolumetricFogMinimumLightBulbSize", CV_r_VolumetricFogMinimumLightBulbSize, 0.4f, VF_NULL,
	               "Adjust the minimum size threshold for light attenuation bulb size. Small bulb size causes the light flicker."
	               );
	REGISTER_CVAR3("r_VolumetricFogSunLightCorrection", CV_r_VolumetricFogSunLightCorrection, 1, VF_NULL,
	               "Enables the correction of sun light luminance. Volumetric fog gets brighter but it's consistent with other lighting.\n"
	               "0: Disabled.\n"
	               "1: Enabled.\n"
	               );

	REGISTER_CVAR3("r_VolumetricClouds", CV_r_VolumetricClouds, 0, VF_NULL,
	               "Enables procedural volumetric clouds (experimental feature, data compatibility may break in a future release.).\n"
	               "0 - Disabled.\n"
	               "1 - Enabled (1/2x Res).\n"
	               "2 - Enabled (1/4x Res)."
	               );
	REGISTER_CVAR3("r_VolumetricCloudsRaymarchStepNum", CV_r_VolumetricCloudsRaymarchStepNum, 64, VF_NULL,
	               "Set the step number of ray-marching for procedural volumetric clouds.\n"
	               "Acceptable number is from 16 to 256, and it should be multiple of 16."
	               );
	REGISTER_CVAR3("r_VolumetricCloudsPipeline", CV_r_VolumetricCloudsPipeline, 0, VF_NULL,
	               "Set the pipeline mode of procedural volumetric clouds.\n"
	               "0 - Monolithic shader pipeline, using less memory.\n"
	               "1 - Multiple shaders pipeline, using more memory, faster when using Cloud Blocker."
	               );
	REGISTER_CVAR3("r_VolumetricCloudsStereoReprojection", CV_r_VolumetricCloudsStereoReprojection, 1, VF_NULL,
	               "Enables stereoscopic reprojection for procedural volumetric clouds to accelerate the rendering.\n"
	               "0 - Disabled.\n"
	               "1 - Enabled.\n"
	               );
	REGISTER_CVAR3("r_VolumetricCloudsTemporalReprojection", CV_r_VolumetricCloudsTemporalReprojection, 1, VF_NULL,
	               "Set temporal reprojection mode for procedural volumetric clouds.\n"
	               "0 - faster but prone to flickering artifacts.\n"
	               "1 - a bit slower but less flickering artifacts.\n"
	               );
	REGISTER_CVAR3("r_VolumetricCloudsShadowResolution", CV_r_VolumetricCloudsShadowResolution, 64, VF_NULL,
	               "Set the resolution of volumetric clouds shadow map for casting shadow on the terrain and low shading-LOD clouds."
	               );
	// Code Modification - Volumetric Clouds Performance CVars: Each switch selects its own shader flag or pass, so 0 runs the original work.
	REGISTER_CVAR3("r_VolumetricCloudsSkipEmptyErode", CV_r_VolumetricCloudsSkipEmptyErode, 0, VF_NULL,
	               "Skips the cloud edge noise fetch where the base\n"
	               "density is already zero and the edge noise\n"
	               "cannot add any. Same image.\n"
	               "0 = off (original), 1 = on"
	               );
	REGISTER_CVAR3("r_VolumetricCloudsMergeReprojection", CV_r_VolumetricCloudsMergeReprojection, 0, VF_NULL,
	               "Reprojects the max-depth and min-depth cloud\n"
	               "histories in one pass with two targets instead\n"
	               "of two passes. Same arithmetic per target.\n"
	               "0 = off (original), 1 = on"
	               );
	REGISTER_CVAR3("r_VolumetricCloudsInterleavedTrace", CV_r_VolumetricCloudsInterleavedTrace, 0, VF_NULL,
	               "Ray-marches one pixel of every 2x2 block per\n"
	               "frame, rotating each frame, and fills the other\n"
	               "three from the reprojected history. Converges\n"
	               "over 4 frames; fast motion can look softer.\n"
	               "Full trace on the first frame, camera cuts and\n"
	               "resets. Mono, single GPU, r_VolumetricCloudsPipeline 0.\n"
	               "0 = off (original), 1 = on"
	               );
	// End of Code Modification - Volumetric Clouds Performance CVars

	REGISTER_CVAR3("r_GpuParticles", CV_r_GpuParticles, 1, VF_NULL,
	               "Enables processing of GPU particles (Default: 1).\n"
	               "0 - Disabled.\n"
	               "1 - Enabled.\n"
	               );

	REGISTER_CVAR3("r_GpuParticlesGpuBoundingBox", CV_r_GpuParticlesGpuBoundingBox, 0, VF_NULL,
	               "Compute bounding boxes on GPU (Default: 0).\n"
	               "0 - Bounding box estimated on CPU.\n"
	               "1 - Bounding box taken from GPU particles.\n"
	               );

	REGISTER_CVAR3("r_GpuPhysicsFluidDynamicsDebug", CV_r_GpuPhysicsFluidDynamicsDebug, 1, VF_NULL,
	               "Draw GPU Fluid Particles for debugging purposes. This drastically decreases simulation performance. (Default: 1).\n"
	               "0 - Don't draw any debug information.\n"
	               "1 - Draw acceleration structure bounds and fluid particle positions.\n"
	               );

	REGISTER_CVAR2("d3d11_CBUpdateStats", &CV_d3d11_CBUpdateStats, 0, 0, "Logs constant buffer updates statistics.");
	CV_d3d11_forcedFeatureLevel = REGISTER_STRING("d3d11_forcedFeatureLevel", NULL, VF_DEV_ONLY | VF_REQUIRE_APP_RESTART,
	                                              "Forces the Direct3D device to target a specific feature level - supported values are:\n"
	                                              " 10_0\n"
	                                              " 10_1\n"
	                                              " 11_0\n"
	                                              " 11_1");

#if defined(DX11_ALLOW_D3D_DEBUG_RUNTIME)
	CV_d3d11_debugMuteSeverity = REGISTER_INT("d3d11_debugMuteSeverity", 2, VF_NULL,
	                                          "Mute whole group of messages of certain severity when D3D debug runtime enabled:\n"
	                                          " 0 - no severity based mute\n"
	                                          " 1 - mute INFO only\n"
	                                          " 2 - mute INFO and WARNING (default)\n"
	                                          " 3 - mute INFO, WARNING and ERROR\n"
	                                          " 4 - mute all (INFO, WARNING, ERROR, CORRUPTION)");
	CV_d3d11_debugMuteMsgID = REGISTER_STRING("d3d11_debugMuteMsgID", "388", VF_NULL,
	                                          "List of D3D debug runtime messages to mute (see DirectX Control Panel for full message ID list)\n"
	                                          "Use space separated list of IDs, eg. '388 10 544'");
	CV_d3d11_debugBreakOnMsgID = REGISTER_STRING("d3d11_debugBreakOnMsgID", "0", VF_NULL,
	                                             "List of D3D debug runtime messages to break on.\nUsage:\n"
	                                             " 0                    - no break (default)\n"
	                                             " msgID1 msgID2 msgID3 - break whenever a message with one of given IDs occurs\n"
	                                             " -1                   - break on any error or corruption message");
	REGISTER_CVAR2("d3d11_debugBreakOnce", &CV_d3d11_debugBreakOnce, 1, VF_NULL,
	               "If enabled, D3D debug runtime break on message/error will be enabled only for 1 frame since last change.\n");

	CV_d3d11_debugMuteSeverity->AddOnChange(OnChange_CV_d3d11_debugMuteMsgID);
	CV_d3d11_debugMuteMsgID->AddOnChange(OnChange_CV_d3d11_debugMuteMsgID);
	CV_d3d11_debugBreakOnMsgID->AddOnChange(OnChange_CV_d3d11_debugMuteMsgID);
#endif

#if defined(CRY_PLATFORM_WINDOWS)
	REGISTER_CVAR2("d3d11_preventDriverThreading", &CV_d3d11_preventDriverThreading, 0, VF_REQUIRE_APP_RESTART,
	               "Prevent internal threading optimizations for D3D Device.\n");
#endif

	CV_r_ResizableWindow = REGISTER_INT("r_resizableWindow", 1, VF_NULL,
	                                    "Turn on resizable window borders. Changes are only applied after changing the window style once.");

	CV_capture_frames = 0;
	CV_capture_folder = 0;
	CV_capture_file_format = 0;

#ifndef CONSOLE_CONST_CVAR_MODE
	CV_r_reloadshaders = 0;
#endif

	// compute skinning cvars
	DefineConstIntCVar(r_ComputeSkinning, 1, VF_NULL, "Activate skinning via compute shaders (0=disabled, 1=enabled, 2=forced)");
	DefineConstIntCVar(r_ComputeSkinningMorphs, 1, VF_NULL, "Apply morphs before skinning (0=disabled, 1=enabled, 2=forced)");
	DefineConstIntCVar(r_ComputeSkinningTangents, 1, VF_NULL, "Calculate new tangents after skinning is computed (0=disabled, 1=enabled, 2=forced)");
	DefineConstIntCVar(r_ComputeSkinningDebugDraw, 0, VF_NULL, "Enable debug draw mode for geometry deformation");

	//////////////////////////////////////////////////////////////////////////
	InitExternalCVars();

	// Compensate for no OnChange-handler called when CVar-Overrride is done
	static ICVar* pShadowsCacheResolutions = gEnv && gEnv->pConsole ? gEnv->pConsole->GetCVar("r_ShadowsCacheResolutions") : 0;
	OnChange_CachedShadows(pShadowsCacheResolutions);
}

void CRendererCVars::InitExternalCVars()
{
	m_CVWidth = iConsole->GetCVar("r_Width");
	m_CVHeight = iConsole->GetCVar("r_Height");
	m_CVWindowType = iConsole->GetCVar("r_WindowType");
	m_CVDisplayInfo = iConsole->GetCVar("r_DisplayInfo");
	m_CVColorBits = iConsole->GetCVar("r_ColorBits");
	m_CVFullscreenToDesktop = iConsole->GetCVar("r_window_fullscreen_to_desktop_mode");

#if CRY_PLATFORM_WINDOWS
	m_CVFullscreenNativeRes = iConsole->GetCVar("r_FullscreenNativeRes");
#endif
}

void CRendererCVars::CacheCaptureCVars()
{
	// cache console vars
	if (!CV_capture_frames || !CV_capture_folder || !CV_capture_file_format || !CV_capture_frame_once ||
	    !CV_capture_file_name || !CV_capture_file_prefix)
	{
		ISystem* pSystem(GetISystem());
		if (!pSystem)
			return;

		IConsole* pConsole(gEnv->pConsole);
		if (!pConsole)
			return;

		CV_capture_frames = !CV_capture_frames ? pConsole->GetCVar("capture_frames") : CV_capture_frames;
		CV_capture_folder = !CV_capture_folder ? pConsole->GetCVar("capture_folder") : CV_capture_folder;
		CV_capture_file_format = !CV_capture_file_format ? pConsole->GetCVar("capture_file_format") : CV_capture_file_format;
		CV_capture_frame_once = !CV_capture_frame_once ? pConsole->GetCVar("capture_frame_once") : CV_capture_frame_once;
		CV_capture_file_name = !CV_capture_file_name ? pConsole->GetCVar("capture_file_name") : CV_capture_file_name;
		CV_capture_file_prefix = !CV_capture_file_prefix ? pConsole->GetCVar("capture_file_prefix") : CV_capture_file_prefix;
	}
}

CCVarUpdateRecorder::SUpdateRecord::SUpdateRecord(ICVar* pCVar)
{
	type = pCVar->GetType();
	name = pCVar->GetName();

	switch (type)
	{
		case ECVarType::Int:    intValue = pCVar->GetIVal();                 break;
		case ECVarType::Int64:  int64Value = pCVar->GetI64Val();             break;
		case ECVarType::Float:  floatValue = pCVar->GetFVal();               break;
		case ECVarType::String: cry_strcpy(stringValue, pCVar->GetString()); break;
		default: assert(false);
	};
}

CCVarUpdateRecorder::CCVarUpdateRecorder(IConsole* pConsole)
{
	m_pConsole = pConsole;
	m_pConsole->AddConsoleVarSink(this);
}

CCVarUpdateRecorder::~CCVarUpdateRecorder()
{
	m_pConsole->RemoveConsoleVarSink(this);
}

void CCVarUpdateRecorder::OnAfterVarChange(ICVar* pVar)
{
	m_updatedCVars[gRenDev->GetMainThreadID()].emplace_back(pVar);
}

void CCVarUpdateRecorder::OnVarUnregister(ICVar* pVar)
{
	SUpdateRecord tempRecord(pVar);
	for (CVarList& cvarList : m_updatedCVars)
	{
		const auto it = std::remove(std::begin(cvarList), std::end(cvarList), tempRecord);
		cvarList.erase(it, std::end(cvarList));
	}
}

void CCVarUpdateRecorder::Reset()
{
	m_updatedCVars[gRenDev->GetRenderThreadID()].clear();
}

const CCVarUpdateRecorder::CVarList& CCVarUpdateRecorder::GetCVars() const
{
	return m_updatedCVars[gRenDev->GetRenderThreadID()];
}

const CCVarUpdateRecorder::SUpdateRecord* CCVarUpdateRecorder::GetCVar(const char* cvarName) const
{
	for (auto& cvar : m_updatedCVars[gRenDev->GetRenderThreadID()])
	{
		if (cry_stricmp(cvar.name, cvarName) == 0)
			return &cvar;
	}

	return nullptr;
}
