// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - GI File Layout: Surfel GI host and the GI shader prewarm/background compile entry points, moved unchanged
// out of D3D_SVO.cpp, which used to #include it. Today these are CSvoRenderer member functions compiled in their own file.
// Planned next step: an own class, CSurfelGIRenderer, that owns SSurfelGIHostState and its targets and exposes Init/Render/Release.
// It would receive the common passes and constants (camera, depth, normals, the SetupCommon* data) as parameters, and CSvoRenderer
// would only select the active GI and call Render(). The prewarm functions serve every GI backend and would move with the shared
// helpers instead. CSvoRenderer members this file still uses, which that class must receive:
//   state:   m_surfelGiHost, m_pRenderView, m_texInfo, m_bvhGpu, m_bTracingWaterVolume, m_pShader
//   passes:  m_pPasses (m_passBvhTrace, m_passBvhTraceRays, m_passBvhShadeHardware)
//   helpers: SetupGBufferTextures, SetupCommonSamplers, GetZBuffer, CheckCreateUpdateRT, WantsProbeGILiveSky
//   statics: s_pBatchCVar, s_ptexBlack, s_ptexBlackCM
// The shared GI helpers (CVar reads, shader prewarm jobs) come from GIHostShared.h.
#include "StdAfx.h"

#if defined(FEATURE_SVO_GI)

	#include <Cry3DEngine/I3DEngine.h>
	#include <Cry3DEngine/ITimeOfDay.h>
	#include <CrySystem/ICmdLine.h>
	#include "../D3DPostProcess.h"
	#include "../D3D_SVO.h"
	#include "Common/RenderView.h"
	#include "../GraphicsPipeline/TiledLightVolumes.h"
	#include "../GraphicsPipeline/ShadowMap.h"
	#include "../GraphicsPipeline/VolumetricClouds.h"
	#include "../GraphicsPipeline/VolumetricFog.h"
	#include "../GraphicsPipeline/DLSS/StreamlineDLSS.h"
	#include "../GraphicsPipeline/PostAA.h"
	#include "../RayTracing/SvoRendererInternal.h"
	#include "GIHostShared.h"
// End of Code Modification - GI File Layout

// Code Modification - Surfel GI: Bridge between the deferred view and the native surfel cache (diffuse GI integration mode 5).
#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)

#include "../SurfelGI/SurfelGIDX11.inl"
#include "../GIPassTimer.h" // Code Modification - GI Pass Timing

namespace SurfelGIHost
{
inline bool FindSourceDirectories(std::wstring& shaderDirectory, std::wstring& bvhDirectory)
{
    wchar_t executable[32768];
    const DWORD count = GetModuleFileNameW(nullptr, executable, DWORD(sizeof(executable) / sizeof(wchar_t)));
    if (!count || count == sizeof(executable) / sizeof(wchar_t))
        return false;
    std::wstring root(executable, count);
    for (int level = 0; level < 8; ++level)
    {
        const size_t slash = root.find_last_of(L"/\\");
        if (slash == std::wstring::npos)
            break;
        root.resize(slash);
        const std::wstring candidate = root + L"\\Engine\\shaders\\SurfelGI";
        const std::wstring include = root + L"\\Engine\\shaders\\HWScripts\\CryFX";
        if (GetFileAttributesW((candidate + L"\\SurfelGITrace.hlsl").c_str()) != INVALID_FILE_ATTRIBUTES &&
            GetFileAttributesW((include + L"\\CommonSVOBvh.cfi").c_str()) != INVALID_FILE_ATTRIBUTES)
        {
            shaderDirectory = candidate;
            bvhDirectory = include;
            return true;
        }
    }
    return false;
}

// Packaged builds read the same sources from the shader archive.
inline bool ReadPackagedSource(const std::wstring& path, std::vector<char>& source)
{
    CryPathString virtualPath;
    for (wchar_t character : path)
        virtualPath += static_cast<char>(character); // Shader file names are ASCII.
    auto* pak = gEnv->pCryPak;
    FILE* file = pak->FOpen(virtualPath.c_str(), "rb", ICryPak::FOPEN_HINT_QUIET);
    if (!file)
        return false;
    const auto size = pak->FGetSize(file);
    if (size > 0 && size <= 16 * 1024 * 1024)
        source.resize(size);
    const bool loaded = !source.empty() && pak->FReadRaw(source.data(), 1, source.size(), file) == source.size();
    pak->FClose(file);
    return loaded;
}

// Code Modification - GI Shader Prewarm: The background work for the Surfel GI backend, set up on the render thread.
inline ProbeGIHost::ShaderPrewarmWork ShaderPrewarmWork()
{
    std::wstring shaderDirectory, bvhDirectory;
    ProbeGI::DX11::ShaderSourceReader reader = nullptr;
    if (!FindSourceDirectories(shaderDirectory, bvhDirectory))
    {
        shaderDirectory = L"Shaders/SurfelGI";
        bvhDirectory = L"Shaders/HWScripts/CryFX";
        reader = &ReadPackagedSource;
    }
    return [shaderDirectory, bvhDirectory, reader](const volatile bool* cancel, std::string& error)
    {
        return SurfelGI::DX11::PrewarmShaders(shaderDirectory.c_str(), bvhDirectory.c_str(), reader, cancel, error);
    };
}
// End of Code Modification - GI Shader Prewarm
}

bool CSvoRenderer::UpdateSurfelGI()
{
    using namespace ProbeGIHost;
    const ProbeGIHost::SGIAsyncCryFXCompileScope asyncCryFXCompile; // Code Modification - GI Shader Prewarm
    if (m_bTracingWaterVolume || !m_pRenderView || m_pRenderView->IsRecursive())
        return false;
    if (!m_texInfo.pProbeGILights || !m_texInfo.pProbeGILights->surfelGI)
    {
        // Code Modification - Surfel Reflection Field: drop the reflection binding before its buffer is released. Both the
        // software trace pass and the hardware shade pass bind the summary.
        if (m_surfelGiHost && m_pPasses)
        {
            m_pPasses->m_passBvhTrace.ClearProbeGIReflectionBindings();
            m_pPasses->m_passBvhTraceRays.ClearProbeGIReflectionBindings(); // Code Modification - BVH Split Trace: same bindings as the fused trace pass
            m_pPasses->m_passBvhShadeHardware.ClearProbeGIReflectionBindings();
        }
        // End of Code Modification - Surfel Reflection Field
        m_surfelGiHost.reset();
        return false;
    }
    PROFILE_LABEL_SCOPE("TI_SURFEL_GI");
    UpdateShaderBytecodeCache(); // Code Modification - GI Shader Disk Cache: before any backend compiles this frame.
    CGraphicsPipeline* pipeline = m_pRenderView->GetGraphicsPipeline().get();
    if (!m_surfelGiHost || m_surfelGiHost->pipeline != pipeline)
    {
        // Code Modification - Surfel Reflection Field: drop the reflection binding before its buffer is released. Both the
        // software trace pass and the hardware shade pass bind the summary.
        if (m_surfelGiHost && m_pPasses)
        {
            m_pPasses->m_passBvhTrace.ClearProbeGIReflectionBindings();
            m_pPasses->m_passBvhTraceRays.ClearProbeGIReflectionBindings(); // Code Modification - BVH Split Trace: same bindings as the fused trace pass
            m_pPasses->m_passBvhShadeHardware.ClearProbeGIReflectionBindings();
        }
        // End of Code Modification - Surfel Reflection Field
        m_surfelGiHost.reset(new SSurfelGIHostState(pipeline));
    }
    SSurfelGIHostState& host = *m_surfelGiHost;
    host.outputFrame = -1;
    auto fail = [&](const std::string& message)
    {
        if (message != host.lastError)
        {
            CryLogAlways("Surfel GI: %s", message.c_str());
            host.lastError = message;
        }
        return false;
    };
    if (!e_svoEnabled || !e_svoRender || !e_svoTI_Active || !e_svoTI_Apply || !m_pPasses || !m_pShader)
        return fail("The host scene subsystem is disabled or not initialized.");
    if (m_texInfo.bSvoFreeze)
        return fail("The shared scene is frozen; Surfel GI dispatch is paused.");
    // A pending scene rebuild keeps gathering the cached surfels; only tracing waits.
    const char* geometryWait = nullptr;
    if (!m_bvhGpu.bReady || !m_bvhGpu.pInstances || !m_texInfo.pBvhGeometry)
        geometryWait = "Waiting for the shared triangle scene.";
    else if (m_bvhGpu.pInstances != m_texInfo.pBvhInstances ||
        m_bvhGpu.pInstances->geometryGeneration != m_texInfo.pBvhGeometry->generation ||
        m_bvhGpu.uploadedGeometryGeneration != m_texInfo.pBvhGeometry->generation)
        geometryWait = "Waiting for matching CPU and GPU scene generations.";
    else if (m_bvhGpu.pInstances->probePendingBuilds)
        geometryWait = "Waiting for pending triangle builds.";
    if (geometryWait && !host.dispatched)
        return fail(geometryWait);

    SurfelGI::DX11::Layout layout;
    layout.capacity = uint32(clamp_tpl(Integer("e_ti_SurfelGI_MaxSurfels", 131072), 4096, 1 << 20));
    // Code Modification - Surfel GI Performance: Level 2 and above halve both the rays of an update and the frame's ray budget, so
    // the same surfels are refreshed with half the rays and the cache layout (updates per frame) does not change.
    // Code Modification - Surfel GI Performance Level 4: Level 4 divides both by 4 (2 rays per update by default), keeping the
    // updates per frame of levels 2 and 3 so the cache layout stays the same.
    const int performance = clamp_tpl(Integer("e_ti_SurfelGI_Performance", 0), 0, 4);
    const int rayDivisor = performance >= 4 ? 4 : performance >= 2 ? 2 : 1;
    // End of Code Modification - Surfel GI Performance Level 4
    const int raysPerSurfel = max(clamp_tpl(Integer("e_ti_SurfelGI_RaysPerSurfel", 8), 1, 64) / rayDivisor, 1);
    const int rayBudget = max(clamp_tpl(Integer("e_ti_SurfelGI_RayBudget", 65536), 1024, 1 << 20) / rayDivisor, 512);
    // End of Code Modification - Surfel GI Performance
    layout.updateCapacity = uint32(clamp_tpl(rayBudget / raysPerSurfel, 64, 65536));
    layout.cascadeCount = uint32(clamp_tpl(Integer("e_ti_SurfelGI_GridCascades", 6), 1, int(SurfelGI::DX11::MaxCascades)));
    layout.cellSize = clamp_tpl(ReadFloatCVar("e_ti_SurfelGI_GridCellSize", 0.5f), 0.1f, 8.0f);
    const bool layoutChanged = !host.renderer || memcmp(&layout, &host.layout, sizeof(layout)) != 0;
    // Code Modification - GI Shader Prewarm: A first switch to Surfel GI waits here, without GI, while its shaders compile in the
    // background (r_GI_AsyncModeSwitch); a layout change of a running cache is never held back.
    if (!host.renderer && !ShaderPrewarmAllowsCreation(ShaderPrewarm_Surfel, &SurfelGIHost::ShaderPrewarmWork))
        return fail("Compiling the Surfel GI shaders in the background.");
    // End of Code Modification - GI Shader Prewarm
    if (layoutChanged)
    {
        std::wstring shaderDirectory, bvhDirectory;
        ProbeGI::DX11::ShaderSourceReader sourceReader = nullptr;
        if (!SurfelGIHost::FindSourceDirectories(shaderDirectory, bvhDirectory))
        {
            shaderDirectory = L"Shaders/SurfelGI";
            bvhDirectory = L"Shaders/HWScripts/CryFX";
            sourceReader = &SurfelGIHost::ReadPackagedSource;
        }
        std::unique_ptr<SurfelGI::DX11::Renderer> candidate(new SurfelGI::DX11::Renderer);
        std::string error;
        if (!candidate->Initialize(gcpRendD3D->GetDevice(), gcpRendD3D->GetDeviceContext(), layout,
            shaderDirectory.c_str(), bvhDirectory.c_str(), sourceReader, error))
            return fail(error);
        // Code Modification - Surfel Reflection Field: the summary lives in an engine buffer the reflection pass can bind
        // (6 bins of 8 bytes per cell). The previous binding refers to the buffer released below.
        std::unique_ptr<CGpuBuffer> cellLight(new CGpuBuffer);
        cellLight->Create(layout.cascadeCount * SurfelGI::DX11::GridResolution * SurfelGI::DX11::GridResolution * SurfelGI::DX11::GridResolution * 6, 8,
            DXGI_FORMAT_UNKNOWN, CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE | CDeviceObjectFactory::BIND_UNORDERED_ACCESS, nullptr);
        if (!cellLight->IsAvailable())
            return fail("Could not allocate the reflection cell light buffer.");
        if (!candidate->UseCellLightBuffer(static_cast<ID3D11Buffer*>(cellLight->GetDevBuffer()->GetBaseBuffer()), error))
            return fail(error);
        if (m_pPasses)
        {
            m_pPasses->m_passBvhTrace.ClearProbeGIReflectionBindings();
            m_pPasses->m_passBvhTraceRays.ClearProbeGIReflectionBindings(); // Code Modification - BVH Split Trace: same bindings as the fused trace pass
            m_pPasses->m_passBvhShadeHardware.ClearProbeGIReflectionBindings();
        }
        host.cellLight.swap(cellLight);
        // End of Code Modification - Surfel Reflection Field
        host.renderer.swap(candidate);
        host.layout = layout;
        host.dispatched = false;
    }
    // Any new value of the reset control discards the cache once; the render thread never writes console values.
    const int resetRequest = Integer("e_ti_SurfelGI_Reset", 0);
    if (resetRequest != host.resetRequest)
    {
        host.resetRequest = resetRequest;
        host.renderer->Reset();
    }

    const int width = CRendererResources::s_renderWidth, height = CRendererResources::s_renderHeight;
    if (width <= 0 || height <= 0)
        return false;
    // Code Modification - Surfel GI Auto Downsample: the gather and Apply cost scale with the gather pixel count, and a
    // 360-line gather is visually indistinguishable from 540 lines at native 1080p (P95 2/255), so 0 picks the smallest
    // divisor that keeps the gather at or below 360 lines. Explicit values 1..4 keep the fixed divisor as before.
    const int requestedDownsample = Integer("e_ti_SurfelGI_Downsample", 0);
    int downsample = clamp_tpl(requestedDownsample, 1, 4);
    if (requestedDownsample <= 0)
    {
        downsample = 2;
        while (downsample < 4 && (height + downsample - 1) / downsample > 360)
            ++downsample;
    }
    // End of Code Modification - Surfel GI Auto Downsample
    // Code Modification - Surfel GI Performance: Level 3 gathers one divisor coarser (the upsample is unchanged).
    if (Integer("e_ti_SurfelGI_Performance", 0) >= 3)
        downsample = min(downsample + 1, 4);
    // End of Code Modification - Surfel GI Performance
    // Code Modification - Surfel GI Performance Level 4: At 4K the automatic divisor already reaches 4, so level 3 cannot go
    // coarser there. Level 4 allows divisors up to 6: one step coarser than the other levels and at most 360 gather lines
    // (2160 / 6), which the depth-aware upsample turns back into full resolution.
    if (performance >= 4)
    {
        int coarse = downsample + 1;
        while (coarse < 6 && (height + coarse - 1) / coarse > 360)
            ++coarse;
        downsample = min(coarse, 6);
    }
    // End of Code Modification - Surfel GI Performance Level 4
    const int gatherWidth = (width + downsample - 1) / downsample;
    const int gatherHeight = (height + downsample - 1) / downsample;
    CheckCreateUpdateRT(host.position, gatherWidth, gatherHeight, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP, "SurfelGI_Position");
    CheckCreateUpdateRT(host.normal, gatherWidth, gatherHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SurfelGI_Normal");
    CheckCreateUpdateRT(host.albedo, gatherWidth, gatherHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SurfelGI_Albedo");
    CheckCreateUpdateRT(host.gather, gatherWidth, gatherHeight, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP, "SurfelGI_Gather");
    CheckCreateUpdateRT(host.output, width, height, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SurfelGI_Diffuse");
    if (!View(host.position) || !View(host.normal) || !View(host.albedo) || !View(host.gather) || !View(host.output))
        return fail("Could not allocate screen targets.");
    const CGraphicsPipelineResources& pipelineResources = RenderView()->GetGraphicsPipeline()->GetPipelineResources();
    CTexture* sourceDepth = GetZBuffer(pipelineResources, true);
    if (!sourceDepth || sourceDepth->GetWidth() <= 0 || sourceDepth->GetHeight() <= 0)
        return fail("The source depth texture is not ready.");
    static CCryNameR depthTargetRes("SVO_DepthTargetRes");
    const Vec4 depthDimensions(float(sourceDepth->GetWidth()), float(sourceDepth->GetHeight()), 0, 0);

    // The Probe GI preparation technique supplies the same position, normal and albedo inputs.
    auto& prepare = host.prepare;
    prepare.SetTechnique(m_pShader, "ProbeGIPrepare", 0);
    prepare.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
    prepare.SetState(GS_NODEPTHTEST);
    prepare.SetRenderTarget(0, host.position);
    prepare.SetRenderTarget(1, host.normal);
    prepare.SetRenderTarget(2, host.albedo);
    prepare.SetRequireWorldPos(true);
    prepare.SetRequirePerViewConstantBuffer(true);
    SetupGBufferTextures(prepare);
    SetupCommonSamplers(prepare);
    prepare.BeginConstantUpdate();
    prepare.SetConstant(depthTargetRes, depthDimensions);
    // Contact occlusion stays with the native AO preset, as for Probe GI.
    // Code Modification - Independent Screen AO: the GI adds no screen-space contact occlusion of its own; the screen-space AO
    // (r_ssdo*) is the only one. 0 skips the contact taps.
    const bool useContactGather = false;
    // End of Code Modification - Independent Screen AO
    prepare.SetConstant(CCryNameR("ProbeGIContactParams"), Vec4(
        useContactGather ? clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_ContactOcclusion", 0.65f), 0.0f, 1.0f) : 0.0f,
        clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_ContactRadiusPixels", 32.0f), 2.0f, 64.0f),
        clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_ContactMaxDistance", 0.65f), 0.02f, 2.0f),
        Integer("e_ti_ProbeGI_TranslucentGather", 0) != 0 ? 1.0f : 0.0f)); // Code Modification - Probe GI Translucent Gather: w fades contact on transmittance pixels.
    if (!prepare.Execute())
        return fail("Input preparation shader is not ready.");

    ProbeGI::DX11::SceneBindings scene;
    const CCamera& viewCamera = m_pRenderView->GetCamera(CCamera::eEye_Left);
    const Vec3 camera = viewCamera.GetPosition();
    scene.allowTraceUpdates = geometryWait == nullptr;
    const int emissionMapsMode = Integer("e_ti_ProbeGI_EmissionMaps", 1);
    if (scene.allowTraceUpdates)
    {
        auto resource = [&](SSvoBvhGpuScene::EBuffer buffer)
        {
            auto* deviceBuffer = m_bvhGpu.buffers[buffer].GetDevBuffer();
            return deviceBuffer ? deviceBuffer->LookupSRV(EDefaultResourceViews::Default) : nullptr;
        };
        scene.tlas = resource(SSvoBvhGpuScene::eBuffer_TlasNodes);
        scene.instances = resource(SSvoBvhGpuScene::eBuffer_Instances);
        scene.blas = resource(SSvoBvhGpuScene::eBuffer_BlasNodes);
        scene.triangles = resource(SSvoBvhGpuScene::eBuffer_Triangles);
        scene.attributes = resource(SSvoBvhGpuScene::eBuffer_Attributes);
        scene.materials = resource(SSvoBvhGpuScene::eBuffer_Materials);
        scene.materialAtlas = View(m_bvhGpu.atlases[0].pTexArray);
        // Same rule as the Probe GI surface methods: mask emitters with their emittance maps unless disabled.
        if (emissionMapsMode >= 1 && m_bvhGpu.buffers[SSvoBvhGpuScene::eBuffer_HitMaterialMaps].IsAvailable()
            && m_bvhGpu.uploadedHitMaps.size() * sizeof(I3DEngine::SSvoBvhMaterial) == m_bvhGpu.uploadedMaterials.size())
            scene.hitMaterialMaps = resource(SSvoBvhGpuScene::eBuffer_HitMaterialMaps);
        scene.tlasCount = m_bvhGpu.numTlasNodes;
        scene.instanceCount = m_bvhGpu.pInstances->instances.Count();
        scene.materialTextureSize = uint32(max(m_bvhGpu.atlasSize, 1));
        const Vec4 coverage = m_bvhGpu.pInstances->probeCoverage;
        scene.coverageCenter = {coverage.x, coverage.y, coverage.z};
        scene.coverageRadius = max(coverage.w, 0.0f);
        scene.coverageComplete = true;
    }
    scene.skyMissAllowed = Integer("e_ti_ProbeGI_ValidatedScene", 0) != 0 && Integer("e_ti_ProbeGI_AllowSkyMiss", 0) != 0;

    // Lights: the sun plus the strongest local lights of the Probe GI snapshot, with the Probe GI scale so the
    // two methods are directly comparable.
    const int debugLighting = clamp_tpl(Integer("e_ti_ProbeGI_DebugLighting", 0), 0, 4);
    const float directScale = debugLighting == 3 ? 0.0f : ReadFloatCVar("e_ti_ProbeGI_LightScale", 1.3f);
    const float pi = 3.14159265358979323846f;
    const float traceDistance = ReadFloatCVar("e_ti_ProbeGI_RayDistance", 32.0f);
    std::vector<ProbeGI::DX11::Light> lights;
    lights.reserve(ProbeGI::DX11::MaxProbeLights);
    ProbeGI::DX11::Light sun;
    const Vec3 sunDirection = -gEnv->p3DEngine->GetSunDirNormalized();
    const Vec3 sunColor = gEnv->p3DEngine->GetSunColor();
    sun.direction[0] = sunDirection.x; sun.direction[1] = sunDirection.y; sun.direction[2] = sunDirection.z;
    sun.color[0] = sunColor.x; sun.color[1] = sunColor.y; sun.color[2] = sunColor.z;
    sun.intensity = pi * directScale;
    sun.range = traceDistance;
    lights.push_back(sun);
    const bool physicalFalloff = Integer("e_ti_ProbeGI_PhysicalLightFalloff", 0) != 0;
    if (debugLighting != 1 && debugLighting != 3)
    {
        std::vector<const I3DEngine::SProbeGILight*> selected;
        for (const auto& light : m_texInfo.pProbeGILights->lights)
            if (light.positionRadius.w > 0.0f && max(light.colorShadow.x, max(light.colorShadow.y, light.colorShadow.z)) > 0.0f)
                selected.push_back(&light);
        constexpr size_t maxLocalLights = ProbeGI::DX11::MaxProbeLights - 1;
        if (selected.size() > maxLocalLights)
        {
            const auto influence = [&camera](const I3DEngine::SProbeGILight& light)
            {
                const float power = max(light.colorShadow.x, max(light.colorShadow.y, light.colorShadow.z));
                const Vec3 delta = Vec3(light.positionRadius.x, light.positionRadius.y, light.positionRadius.z) - camera;
                return power / (1.0f + delta.GetLengthSquared() / sqr(max(light.positionRadius.w, 0.001f)));
            };
            std::partial_sort(selected.begin(), selected.begin() + maxLocalLights, selected.end(),
                [&influence](const I3DEngine::SProbeGILight* a, const I3DEngine::SProbeGILight* b)
                {
                    const float scoreA = influence(*a), scoreB = influence(*b);
                    return scoreA != scoreB ? scoreA > scoreB : a->id < b->id;
                });
            selected.resize(maxLocalLights);
        }
        for (const auto* value : selected)
        {
            ProbeGI::DX11::Light light;
            light.position[0] = value->positionRadius.x; light.position[1] = value->positionRadius.y; light.position[2] = value->positionRadius.z;
            light.color[0] = value->colorShadow.x; light.color[1] = value->colorShadow.y; light.color[2] = value->colorShadow.z;
            light.direction[0] = value->directionFov.x; light.direction[1] = value->directionFov.y; light.direction[2] = value->directionFov.z;
            light.type = value->directionFov.w > 0 ? 2u : 1u;
            light.range = value->positionRadius.w;
            light.intensity = pi * directScale;
            light.cosOuter = cosf(value->directionFov.w * pi / 360.0f);
            light.cosInner = cosf(max(value->directionFov.w * pi / 360.0f - 0.125f, 0.0f));
            light.castsShadow = value->colorShadow.w != 0 ? 1u : 0u;
            light.attenuationBulbSize = physicalFalloff && value->attenuationBulbSize > 0.0f ? value->attenuationBulbSize : -1.0f;
            lights.push_back(light);
        }
        // A stable order keeps the shader's light loop, and therefore its rounding, identical between frames.
        std::sort(lights.begin() + 1, lights.end(), [](const ProbeGI::DX11::Light& a, const ProbeGI::DX11::Light& b)
        { return memcmp(&a, &b, sizeof(a)) < 0; });
    }
    ProbeGI::DX11::Lighting lighting;
    lighting.lights = lights.data();
    lighting.lightCount = uint32(lights.size());
    const float skyScale = debugLighting == 0 ? ReadFloatCVar("e_ti_ProbeGI_SkyScale", 0.0f) : 0.0f;
    if (WantsProbeGILiveSky())
    {
        const auto* clouds = m_pRenderView->GetGraphicsPipeline()->GetStage<CVolumetricCloudsStage>();
        scene.skyEnvironment = View(clouds ? clouds->GetProbeGISkyEnvironmentTexture() : nullptr);
        scene.skyEnvironmentScale = skyScale;
    }
#if CRY_RENDERER_DIRECT3D == 120
    // Every SRV the trace shader declares needs a descriptor on this backend.
    if (!scene.skyEnvironment)
    {
        scene.skyEnvironment = View(CRendererResources::s_ptexBlackCM);
        scene.skyEnvironmentScale = 0.0f;
    }
#endif
    lighting.skyUpper = Vector(m_texInfo.vSkyColorTop * skyScale);
    lighting.skyLower = Vector(m_texInfo.vSkyColorBottom * skyScale);

    SurfelGI::DX11::Settings settings;
    settings.raysPerSurfel = uint32(raysPerSurfel);
    settings.historyFrames = uint32(clamp_tpl(Integer("e_ti_SurfelGI_HistoryFrames", 256), 2, 1024));
    settings.maxLife = uint32(clamp_tpl(Integer("e_ti_SurfelGI_MaxLife", 1200), 2, 100000));
    settings.unseenFrames = uint32(clamp_tpl(Integer("e_ti_SurfelGI_UnseenFrames", 120), 2, 100000));
    settings.coverageTarget = clamp_tpl(ReadFloatCVar("e_ti_SurfelGI_CoverageTarget", 1.5f), 0.05f, 4.0f);
    settings.maxCoverage = clamp_tpl(ReadFloatCVar("e_ti_SurfelGI_MaxCoverage", 4.0f), 0.1f, 16.0f);
    // Code Modification - Surfel GI Surfel Size: same default as the console variable (24 gather pixels).
    settings.pixelRadius = clamp_tpl(ReadFloatCVar("e_ti_SurfelGI_SurfelPixelRadius", 24.0f), 2.0f, 64.0f);
    // End of Code Modification - Surfel GI Surfel Size
    settings.minRadius = clamp_tpl(ReadFloatCVar("e_ti_SurfelGI_MinRadius", 0.04f), 0.005f, 1.0f);
    settings.recycleOccupancy = clamp_tpl(ReadFloatCVar("e_ti_SurfelGI_RecycleOccupancy", 0.8f), 0.0f, 1.0f);
    settings.raySpawnRate = clamp_tpl(ReadFloatCVar("e_ti_SurfelGI_RaySpawn", 0.125f), 0.0f, 1.0f);
    settings.exactHitLookup = Integer("e_ti_SurfelGI_ExactHitLookup", 0) != 0;
    settings.inViewInterval = uint32(clamp_tpl(Integer("e_ti_SurfelGI_InViewInterval", 2), 1, 16));
    // Code Modification - Surfel GI Performance: From level 1 a visible surfel is refreshed half as often; a converged cache looks
    // the same, a change of lighting settles more slowly.
    if (performance >= 1)
        settings.inViewInterval = min(settings.inViewInterval * 2u, 16u);
    // End of Code Modification - Surfel GI Performance
    // Code Modification - Surfel GI Performance Level 4: Two a-trous passes (steps 1 and 4) instead of three; the coarser gather
    // already averages more surface per pixel.
    // Maintenance (lifetime, grid, trace) on every other frame; with the doubled in-view interval above, visible surfels are
    // still refreshed every 8 frames.
    if (performance >= 4)
    {
        settings.filterPasses = 2;
        settings.maintenanceInterval = 2;
    }
    // End of Code Modification - Surfel GI Performance Level 4
    settings.multiBounce = Integer("e_ti_SurfelGI_MultiBounce", 1) != 0 && (debugLighting == 0 || debugLighting == 4);
    settings.feedbackGain = 0.95f;
    settings.traceDistance = traceDistance;
    settings.emissionScale = debugLighting == 0 || debugLighting == 3
        ? clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_EmissionScale", 0.1f), 0.0f, 10.0f) : 0.0f;
    settings.radianceClamp = clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_MaxRayRadiance", 64.0f), 0.5f, 64.0f);
    settings.emissionMaps = scene.hitMaterialMaps != nullptr;
    settings.debug = uint32(clamp_tpl(Integer("e_ti_SurfelGI_Debug", 0), 0, 4));
    settings.pathGuiding = Integer("e_ti_SurfelGI_PathGuiding", 1) != 0;
    settings.sharedAverageEstimator = Integer("e_ti_SurfelGI_Variant", 0) == 1;

    SurfelGI::DX11::ViewInputs view;
    view.worldPosition = View(host.position);
    view.worldNormalAO = View(host.normal);
    view.width = uint32(gatherWidth);
    view.height = uint32(gatherHeight);
    view.cameraPosition = Vector(camera);
    view.pixelAngle = 2.0f * tanf(0.5f * viewCamera.GetFov()) / float(gatherHeight);
    Matrix44A worldToClip = m_pRenderView->GetViewInfo(CCamera::eEye_Left).cameraProjMatrix;
    worldToClip.Transpose();
    memcpy(view.worldToClip, worldToClip.GetData(), sizeof(view.worldToClip));

    // Native work starts after the preparation targets are unbound; resetting the host cache makes the next
    // engine pass rebind everything it needs.
    auto& command = GetDeviceObjectFactory().GetCoreCommandList();
    command.GetGraphicsInterface()->ClearState(false);
    command.Reset();
    std::string error;
    // Code Modification - Surfel GI DX12 Compute Batch: the emulated DX12 context submits the graphics and the compute
    // command lists on every Dispatch and runs the dispatch on the compute queue, so the ~17 dependent passes cost ~34
    // submissions and a cross-queue wait each. The batch records them in order on the graphics list instead.
    // e_ti_SurfelGI_DX12Batch 0 returns to the per-dispatch submission path for A/B comparisons.
#if CRY_RENDERER_DIRECT3D >= 120
    static ICVar* s_pBatchCVar = REGISTER_INT("e_ti_SurfelGI_DX12Batch", 1, VF_NULL,
        "Surfel GI on DX12:\n"
        "1 = records the Surfel passes in one batch on the graphics queue\n"
        "0 = submits after every pass (original emulation path)");
    CCryDX12DeviceContext* const pBatchContext = static_cast<CCryDX12DeviceContext*>(gcpRendD3D->GetDeviceContext());
    const bool useComputeBatch = s_pBatchCVar && s_pBatchCVar->GetIVal() != 0;
    if (useComputeBatch)
        pBatchContext->BeginComputeBatch();
#endif
    // Code Modification - GI Pass Timing: With -gipasslog, timestamp queries on the backend's context measure its whole frame, on
    // the same scale as the Probe GI per-pass timing (the engine profiler sections do not bracket this context under D3D12).
    static const bool passTimingLog = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "gipasslog") != nullptr;
    static GIPassTiming::PassTimer passTimer;
    const bool passTiming = passTimingLog && passTimer.Begin(gcpRendD3D->GetDevice(), gcpRendD3D->GetDeviceContext(), "Surfel GI");
    // End of Code Modification - GI Pass Timing
    // Code Modification - Surfel GI Performance Level 4: Per pass group timing under -gipasslog; the stamps go on the same context.
    if (passTiming)
        settings.passMarker = [](const char* name) { passTimer.Mark(gcpRendD3D->GetDeviceContext(), name); };
    // End of Code Modification - Surfel GI Performance Level 4
    const bool rendered = host.renderer->Render(scene, lighting, view, settings, error);
    // Code Modification - GI Pass Timing
    if (passTiming)
    {
        passTimer.Mark(gcpRendD3D->GetDeviceContext(), "SURFEL_OUTPUT"); // Code Modification - Surfel GI Performance Level 4: the passes before it now have their own marks; total= still sums the whole frame.
        passTimer.End(gcpRendD3D->GetDeviceContext());
    }
    // End of Code Modification - GI Pass Timing
    if (rendered)
        gcpRendD3D->GetDeviceContext()->CopyResource(host.gather->GetDevTexture()->GetBaseTexture(), host.renderer->GetOutputTexture());
#if CRY_RENDERER_DIRECT3D >= 120
    if (useComputeBatch)
        pBatchContext->EndComputeBatch();
#endif
    // End of Code Modification - Surfel GI DX12 Compute Batch
    command.Reset();
    if (!rendered)
        return fail(error);

    // Optional safety net, off by default because the gather is already deterministic: the Probe GI temporal
    // resolve accumulates only irradiance that reprojects onto the same receiver (position and normal match).
    CTexture* resolvedGather = host.gather;
    if (Integer("e_ti_ProbeGI_TemporalResolve", 0) != 0 && m_pRenderView->GetCurrentEye() == CCamera::eEye_Left)
    {
        if (!host.temporal)
            host.temporal.reset(new SSurfelGIHostState::TemporalHistory(pipeline));
        auto& history = *host.temporal;
        const int read = history.index, write = 1 - read;
        const int frame = m_pRenderView->GetFrameId();
        const bool reuse = history.frame == frame - 1 && history.radiance[read] && history.geometry[read]
            && history.radiance[read]->GetWidth() == gatherWidth && history.radiance[read]->GetHeight() == gatherHeight;
        history.frame = -1;
        CheckCreateUpdateRT(history.radiance[write], gatherWidth, gatherHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP,
            write ? "SurfelGI_TemporalLight1" : "SurfelGI_TemporalLight0");
        CheckCreateUpdateRT(history.geometry[write], gatherWidth, gatherHeight, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP,
            write ? "SurfelGI_TemporalGuide1" : "SurfelGI_TemporalGuide0");
        if (View(history.radiance[write]) && View(history.geometry[write]))
        {
            auto& pass = history.pass;
            pass.SetTechnique(m_pShader, "ProbeGITemporal", 0);
            pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
            pass.SetState(GS_NODEPTHTEST);
            pass.SetRenderTarget(0, history.radiance[write]);
            pass.SetRenderTarget(1, history.geometry[write]);
            pass.SetRequireWorldPos(true);
            pass.SetRequirePerViewConstantBuffer(true);
            pass.SetTexture(10, host.position);
            pass.SetTexture(11, host.gather);
            pass.SetTexture(12, host.normal);
            pass.SetTexture(6, reuse ? history.radiance[read].get() : CRendererResources::s_ptexBlack);
            pass.SetTexture(9, reuse ? history.geometry[read].get() : CRendererResources::s_ptexBlack);
            const Vec4 projection[] = { history.previousViewProjection.GetColumn4(0),
                history.previousViewProjection.GetColumn4(1), history.previousViewProjection.GetColumn4(3) };
            pass.BeginConstantUpdate();
            pass.SetConstantArray(CCryNameR("ProbeGIPreviousProjection"), projection, 3);
            pass.SetConstant(CCryNameR("ProbeGIHistoryParams"), Vec4(float(gatherWidth), float(gatherHeight), reuse ? 0.85f : 0.0f, 0));
            if (pass.Execute())
            {
                resolvedGather = history.radiance[write];
                history.index = write;
                history.frame = frame;
                history.previousViewProjection = m_pRenderView->GetViewInfo(CCamera::eEye_Left).cameraProjMatrix;
            }
        }
    }
    else if (Integer("e_ti_ProbeGI_TemporalResolve", 0) == 0)
        host.temporal.reset();

    // Depth-aware upsample into the target the deferred diffuse composition already reads.
    auto& compose = host.compose;
    compose.SetTechnique(m_pShader, "ProbeGICompose", 0);
    compose.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
    compose.SetState(GS_NODEPTHTEST);
    compose.SetRenderTarget(0, host.output);
    compose.SetRequireWorldPos(true);
    compose.SetRequirePerViewConstantBuffer(true);
    compose.SetTexture(10, host.position);
    compose.SetTexture(11, resolvedGather);
    compose.SetTexture(12, host.normal);
    SetupGBufferTextures(compose);
    SetupCommonSamplers(compose);
    compose.BeginConstantUpdate();
    compose.SetConstant(depthTargetRes, depthDimensions);
    // Code Modification - Probe GI Translucent Gather: Off keeps the original upsample for every pixel.
    compose.SetConstant(CCryNameR("ProbeGIComposeParams"), Vec4(Integer("e_ti_ProbeGI_TranslucentGather", 0) != 0 ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f));
    if (!compose.Execute())
        return fail("Diffuse composition shader is not ready.");

    host.outputFrame = gRenDev->GetRenderFrameID();
    host.outputView = m_pRenderView;
    if (!host.dispatched)
    {
        CryLogAlways("Surfel GI: DX%d dispatched (%d x %d gather, %u surfels, %u updates x %u rays, %u cascades of %.2f m).",
            CRY_RENDERER_DIRECT3D / 10, gatherWidth, gatherHeight, layout.capacity, layout.updateCapacity,
            settings.raysPerSurfel, layout.cascadeCount, layout.cellSize);
        host.dispatched = true;
    }
    const int statisticsInterval = Integer("e_ti_SurfelGI_Stats", 0);
    if (statisticsInterval > 0 && m_pRenderView->GetFrameId() - host.lastStatisticsFrame >= statisticsInterval)
    {
        const auto& stats = host.renderer->GetStatistics();
        CryLogAlways("Surfel GI stats: frame=%d alive=%u free=%u spawned=%u recycled=%u updates=%u refs=%u dropped=%u performance=%d rays=%u inView=%u gather=%dx%d",
            m_pRenderView->GetFrameId(), stats.alive, stats.free, stats.spawned, stats.recycled, stats.updates, stats.refs, stats.droppedRefs,
            performance, settings.raysPerSurfel, settings.inViewInterval, gatherWidth, gatherHeight); // Code Modification - Surfel GI Performance: The work of the level, checkable in the log.
        host.lastStatisticsFrame = m_pRenderView->GetFrameId();
    }
    if (!geometryWait)
        host.lastError.clear();
    return true;
}
// Code Modification - GI Shader Prewarm: Called every frame before the GI hosts. r_GI_ShaderPrewarm 1 compiles every GI backend in
// the background from the first frame of the level, 2 only the backends the current GI selection uses; 0 starts nothing here.
void CSvoRenderer::UpdateShaderPrewarm()
{
    using namespace ProbeGIHost;
    UpdateShaderBytecodeCache();
    ReportShaderPrewarm();
    int prewarm = Integer("r_GI_ShaderPrewarm", 0);
    // Code Modification - GI Shader Prewarm Sets: A background switch starts every shader set of the new selection at once; started
    // one after another by each gate, the field and surface sets took the sum of their compile times instead of the longest.
    if (prewarm <= 0 && Integer("r_GI_AsyncModeSwitch", 0) != 0)
        prewarm = 2;
    // End of Code Modification - GI Shader Prewarm Sets
    if (prewarm <= 0)
        return;
    const auto* lights = m_texInfo.pProbeGILights.get();
    const bool all = prewarm == 1;
    // The work (directory lookup, console reads) is only set up for a job that has not started yet.
    const auto start = [](EShaderPrewarmBackend backend, ShaderPrewarmWork (*makeWork)())
    {
        if (ShaderPrewarmJobs()[backend].state.load() == SShaderPrewarmJob::NotStarted)
            StartShaderPrewarm(backend, makeWork());
    };
    // Code Modification - GI Shader Prewarm Sets: The jobs share one queue of compile threads, so the start order is the order the
    // shaders compile in: the sets of the current selection first, then the remaining modes in the order users most often pick them.
    const bool screenTraces = lights && lights->screenProbeGather && Integer("e_ti_ProbeGI_ScreenTraces", 0) != 0;
    if (lights)
    {
        if (lights->surfelGI)
            start(ShaderPrewarm_Surfel, &SurfelGIHost::ShaderPrewarmWork);
        else
        {
            if (lights->splitRadianceCascades)
                start(ShaderPrewarm_SplitCascades, &SplitCascadesShaderPrewarmWork);
            start(ShaderPrewarm_Probe, &ProbeFieldShaderPrewarmWork);
            if (!lights->splitRadianceCascades && lights->surfaceRadiosity)
                start(screenTraces ? ShaderPrewarm_ProbeScreenTraces : ShaderPrewarm_ProbeSurface,
                    screenTraces ? &ProbeScreenTraceShaderPrewarmWork : &ProbeSurfaceShaderPrewarmWork);
        }
    }
    // Code Modification - GI Shader Shipped Cache: 3 also compiles the variants the defaults never select (the second local
    // lighting group and every Split Radiance Cascades performance level), to fill a cache that ships with the engine.
    if (prewarm == 3)
    {
        auto& job = NamedShaderPrewarmJobs()["GI shader permutations"];
        if (!job)
        {
            std::wstring shaderDirectory, bvhDirectory;
            ProbeGI::DX11::ShaderSourceReader reader = nullptr;
            if (!FindSourceDirectories(shaderDirectory, bvhDirectory))
            {
                shaderDirectory = L"Shaders/ProbeGI";
                bvhDirectory = L"Shaders/HWScripts/CryFX";
                reader = &ReadPackagedProbeSource;
            }
            job.reset(new SShaderPrewarmJob);
            StartShaderPrewarmJob(*job, [shaderDirectory, bvhDirectory, reader](const volatile bool* cancel, std::string& error)
            {
                const unsigned allSets = ProbeGI::DX11::PrewarmFieldShaders | ProbeGI::DX11::PrewarmSurfaceShaders |
                    ProbeGI::DX11::PrewarmScreenTraceShaders;
                for (bool secondaryLocalHistory : {false, true})
                    if (!ProbeGI::DX11::PrewarmShaders(shaderDirectory.c_str(), bvhDirectory.c_str(), secondaryLocalHistory, reader,
                            cancel, error, allSets))
                        return false;
                for (int performanceLevel : {0, 1, 2})
                    if (!SplitRadianceCascades::PrewarmShaders(performanceLevel, cancel, error))
                        return false;
                return true;
            });
        }
    }
    // End of Code Modification - GI Shader Shipped Cache
    if (all || prewarm == 3) // Code Modification - GI Shader Shipped Cache: 3 includes every mode of 1.
    {
        start(ShaderPrewarm_Probe, &ProbeFieldShaderPrewarmWork);                      // Volumetric Probes
        start(ShaderPrewarm_SplitCascades, &SplitCascadesShaderPrewarmWork);          // Split Radiance Cascades
        start(ShaderPrewarm_Surfel, &SurfelGIHost::ShaderPrewarmWork);                // Surfel GI
        start(ShaderPrewarm_ProbeSurface, &ProbeSurfaceShaderPrewarmWork);            // Surface Radiosity
        start(ShaderPrewarm_ProbeScreenTraces, &ProbeScreenTraceShaderPrewarmWork);   // Screen Probe Gather with screen traces
    }
    // End of Code Modification - GI Shader Prewarm Sets
}

// Called from Release, before the renderer module can unload: a compile in flight stops after its current shader.
void CSvoRenderer::StopShaderPrewarm()
{
    // Every job is cancelled before any is joined, so queued shaders of all jobs are skipped instead of compiled one job at a time.
    for (int i = 0; i < ProbeGIHost::ShaderPrewarm_Count; ++i)
        ProbeGIHost::ShaderPrewarmJobs()[i].cancel = true;
    for (auto& named : ProbeGIHost::NamedShaderPrewarmJobs())
        named.second->cancel = true;
    for (int i = 0; i < ProbeGIHost::ShaderPrewarm_Count; ++i)
    {
        ProbeGIHost::SShaderPrewarmJob& job = ProbeGIHost::ShaderPrewarmJobs()[i];
        if (job.worker.joinable())
            job.worker.join();
    }
    for (auto& named : ProbeGIHost::NamedShaderPrewarmJobs())
    {
        if (named.second->worker.joinable())
            named.second->worker.join();
    }
    ProbeGI::DX11::StopShaderCompilePool(); // Code Modification - GI Shader Prewarm Parallel
    // Release also runs between levels: a job stopped here did not finish its shaders, so it may start again later. A finished
    // job keeps its state, because its bytecode stays in the shared store.
    const auto rearm = [](ProbeGIHost::SShaderPrewarmJob& job)
    {
        if (job.state.load() == ProbeGIHost::SShaderPrewarmJob::Failed && job.cancel)
        {
            job.state = ProbeGIHost::SShaderPrewarmJob::NotStarted;
            job.reported = false;
        }
        job.cancel = false;
    };
    for (int i = 0; i < ProbeGIHost::ShaderPrewarm_Count; ++i)
        rearm(ProbeGIHost::ShaderPrewarmJobs()[i]);
    for (auto& named : ProbeGIHost::NamedShaderPrewarmJobs())
        rearm(*named.second);
}

// Public entry for other renderer features (for example reflection or denoiser permutations): the work runs once on a
// below-normal-priority worker, receives a cancel flag polled at shutdown, and must not touch the device or the render state.
// Call both functions from the render thread. A name that is already queued keeps its first work.
void CSvoRenderer::QueueBackgroundShaderWork(const char* name, std::function<bool(const volatile bool*, std::string&)> work)
{
    auto& job = ProbeGIHost::NamedShaderPrewarmJobs()[name];
    if (!job)
        job.reset(new ProbeGIHost::SShaderPrewarmJob);
    ProbeGIHost::StartShaderPrewarmJob(*job, std::move(work));
}

CSvoRenderer::EBackgroundShaderWorkState CSvoRenderer::GetBackgroundShaderWorkState(const char* name)
{
    const auto& jobs = ProbeGIHost::NamedShaderPrewarmJobs();
    const auto found = jobs.find(name);
    return found == jobs.end() ? eBackgroundShaderWork_NotQueued : EBackgroundShaderWorkState(found->second->state.load());
}
// End of Code Modification - GI Shader Prewarm
#endif
// End of Code Modification - Surfel GI

#endif // FEATURE_SVO_GI
