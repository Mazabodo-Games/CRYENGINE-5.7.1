// Included once by the renderer translation unit after its declarations.
#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)

#include <cfloat>
#include <CryRenderer/IRenderAuxGeom.h>
#include "ProbeGIDebug.inl" // Code Modification - Probe GI Debug

namespace ProbeGIHost
{
inline int Integer(const char* name, int fallback)
{
    ICVar* variable = gEnv->pConsole->GetCVar(name);
    return variable ? variable->GetIVal() : fallback;
}
inline float ReadFloatCVar(const char* name, float fallback)
{
    ICVar* variable = gEnv->pConsole->GetCVar(name);
    return variable ? variable->GetFVal() : fallback;
}
inline uint64 Hash(const void* data, size_t size, uint64 hash = 1469598103934665603ull)
{
    const unsigned char* bytes = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i) { hash ^= bytes[i]; hash *= 1099511628211ull; }
    return hash;
}
inline ProbeGI::Vec3 Vector(const Vec3& value) { return {value.x, value.y, value.z}; }
inline ID3D11ShaderResourceView* View(CTexture* texture)
{
    return texture && texture->GetDevTexture()
        ? texture->GetDevTexture()->LookupSRV(EDefaultResourceViews::Default) : nullptr;
}
// Code Modification - Probe GI Debug: Draw the current field without a new GPU readback or another render pass.
void DrawProbes(const ProbeGI::Snapshot& snapshot, int mode, int clipmap, bool cubes, const CCamera& camera, IRenderAuxGeom& auxGeom)
{
    static const ColorB cascadeColors[] = {
        ColorB(65, 219, 116), ColorB(54, 204, 255), ColorB(181, 121, 255),
        ColorB(252, 213, 71), ColorB(246, 152, 63), ColorB(234, 105, 194)
    };
    static_assert(CRY_ARRAY_COUNT(cascadeColors) == ProbeGI::MaxClipmaps, "Each probe cascade needs a debug color");

    CRenderAuxGeomRenderFlagsRestore restore(&auxGeom);
    SAuxGeomRenderFlags flags(e_Def3DPublicRenderflags);
    flags.SetDepthWriteFlag(e_DepthWriteOff);
    auxGeom.SetRenderFlags(flags);
    for (const auto& probe : snapshot.probes)
    {
        if (!(probe.flags & ProbeGI::Allocated) || (clipmap >= 0 && int(probe.clipmap) != clipmap))
            continue;
        const bool valid = (probe.flags & ProbeGI::Valid) != 0;
        if (mode == 2 && !valid)
            continue;

        const Vec3 center(probe.position[0], probe.position[1], probe.position[2]);
        const float radius = min(probe.cellSize * 0.025f, 0.06f);
        if (!camera.IsSphereVisible_F(Sphere(center, radius)))
            continue;

        ColorB color(142, 144, 151);
        if (mode == 2)
            color = cascadeColors[probe.clipmap];
        else if (valid && (probe.flags & ProbeGI::Relocated))
            color = ColorB(66, 203, 255);
        else if (valid)
            color = ColorB(65, 219, 116);
        else if (probe.flags & ProbeGI::InvalidLocation)
            color = ColorB(240, 58, 58);

        // Code Modification - Probe GI Debug Shape: Preserve the same culling radius for either shape.
        if (cubes)
        {
            const Vec3 halfExtent(radius * 0.577350269f);
            auxGeom.DrawAABB(AABB(center - halfExtent, center + halfExtent), true, color, eBBD_Faceted);
        }
        else
            auxGeom.DrawSphere(center, radius, color, true);
        // End of Code Modification - Probe GI Debug Shape
    }
}
// End of Code Modification - Probe GI Debug

inline bool FindSourceDirectories(std::wstring& shaderDirectory, std::wstring& bvhDirectory)
{
    wchar_t executable[32768];
    const DWORD count = GetModuleFileNameW(nullptr, executable, DWORD(sizeof(executable) / sizeof(wchar_t)));
    if (!count || count == sizeof(executable) / sizeof(wchar_t)) return false;
    std::wstring root(executable, count);
    for (int level = 0; level < 8; ++level)
    {
        const size_t slash = root.find_last_of(L"/\\");
        if (slash == std::wstring::npos) break;
        root.resize(slash);
        const std::wstring candidate = root + L"\\Engine\\shaders\\ProbeGI";
        const std::wstring include = root + L"\\Engine\\shaders\\HWScripts\\CryFX";
        if (GetFileAttributesW((candidate + L"\\ProbeGITrace.hlsl").c_str()) != INVALID_FILE_ATTRIBUTES &&
            GetFileAttributesW((include + L"\\CommonSVOBvh.cfi").c_str()) != INVALID_FILE_ATTRIBUTES)
        {
            shaderDirectory = candidate; bvhDirectory = include; return true;
        }
    }
    return false;
}


// The immutable instance ABI is read here without relying on private builder types.
struct PackedInstance
{
    float worldToObject[3][4], objectToWorld[3][4];
    uint32 nodeOffset, triOffset, instanceId, flags;
    uint32 materialOffset, meshIndex, numNodes, numTriangles;
};
struct PackedNode
{
    float leftMin[3]; uint32 left;
    float leftMax[3]; uint32 right;
    float rightMin[3]; uint32 pad0;
    float rightMax[3]; uint32 pad1;
};
static_assert(sizeof(PackedInstance) == 128, "Instance layout changed");
static_assert(sizeof(PackedNode) == 64, "Node layout changed");

inline void UpdateGeometry(SProbeGIHostState& state, const SSvoBvhGpuScene& gpu,
                           const I3DEngine::SSvoBvhGeometry& geometry, float influenceDistance)
{
    const auto& scene = *gpu.pInstances;
    if (state.instanceGeneration == scene.generation && state.geometryGeneration == scene.geometryGeneration) return;
    if (scene.instances.stride != sizeof(PackedInstance))
    {
        state.renderer->InvalidateAllGeometry(); state.instances.clear(); return;
    }
    const bool hasPreviousGeometry = state.instanceGeneration != 0;
    std::map<uint64, SProbeGIHostState::Instance> current;
    for (uint32 i = 0; i < scene.instances.Count(); ++i)
    {
        PackedInstance item;
        memcpy(&item, scene.instances.data.data() + size_t(i) * sizeof(item), sizeof(item));
        if (item.meshIndex >= geometry.meshes.size()) continue;
        const auto& mesh = geometry.meshes[item.meshIndex];
        if (!mesh.pData || mesh.pData->nodes.data.size() < sizeof(PackedNode)) continue;
        PackedNode node; memcpy(&node, mesh.pData->nodes.data.data(), sizeof(node));
        float lo[3], hi[3];
        for (int axis = 0; axis < 3; ++axis)
        {
            lo[axis] = min(node.leftMin[axis], node.rightMin[axis]);
            hi[axis] = max(node.leftMax[axis], node.rightMax[axis]);
        }
        SProbeGIHostState::Instance record;
        record.meshPayload = mesh.pData;
        record.bounds.minimum = {FLT_MAX, FLT_MAX, FLT_MAX};
        record.bounds.maximum = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
        for (int corner = 0; corner < 8; ++corner)
        {
            float p[3] = { (corner & 1) ? hi[0] : lo[0], (corner & 2) ? hi[1] : lo[1], (corner & 4) ? hi[2] : lo[2] };
            float world[3];
            for (int axis = 0; axis < 3; ++axis)
                world[axis] = item.objectToWorld[axis][0] * p[0] + item.objectToWorld[axis][1] * p[1] +
                              item.objectToWorld[axis][2] * p[2] + item.objectToWorld[axis][3];
            record.bounds.minimum.x = min(record.bounds.minimum.x, world[0]);
            record.bounds.minimum.y = min(record.bounds.minimum.y, world[1]);
            record.bounds.minimum.z = min(record.bounds.minimum.z, world[2]);
            record.bounds.maximum.x = max(record.bounds.maximum.x, world[0]);
            record.bounds.maximum.y = max(record.bounds.maximum.y, world[1]);
            record.bounds.maximum.z = max(record.bounds.maximum.z, world[2]);
        }
        const uintptr_t payload = reinterpret_cast<uintptr_t>(mesh.pData.get());
        record.signature = Hash(&payload, sizeof(payload), Hash(&item, sizeof(item)));
        const uint64 key = (uint64(item.meshIndex) << 32) | item.instanceId;
        if (!current.emplace(key, record).second)
        {
            // Ambiguous identities must not retain history from another surface.
            state.renderer->InvalidateAllGeometry(); current.clear(); break;
        }
        auto previous = state.instances.find(key);
        if (hasPreviousGeometry && (previous == state.instances.end() || previous->second.signature != record.signature))
        {
            if (previous != state.instances.end())
                state.renderer->RefreshGeometry(previous->second.bounds, influenceDistance);
            state.renderer->RefreshGeometry(record.bounds, influenceDistance);
        }
    }
    for (const auto& previous : state.instances)
        if (current.find(previous.first) == current.end())
            state.renderer->RefreshGeometry(previous.second.bounds, influenceDistance);
    state.instances.swap(current);
    state.instanceGeneration = scene.generation;
    state.geometryGeneration = scene.geometryGeneration;
}
}

// Code Modification - Probe GI: Bridge the native field passes to the main deferred view.
bool CSvoRenderer::UpdateProbeGI()
{
    using namespace ProbeGIHost;
    if (m_bTracingWaterVolume || !m_pRenderView || m_pRenderView->IsRecursive()) return false;
    if (!m_texInfo.pProbeGILights)
    {
        if (m_probeGiHost && m_pPasses)
            m_pPasses->m_passBvhTrace.ClearProbeGIReflectionBindings();
        m_probeGiHost.reset();
        return false;
    }
    PROFILE_LABEL_SCOPE("TI_PROBE_GI"); // Code Modification - Probe GI Profiling: Measure only the active producer.
    if (!m_probeGiHost) m_probeGiHost.reset(new SProbeGIHostState);
    SProbeGIHostState& host = *m_probeGiHost;
    host.outputFrame = -1;
    static const bool logStability = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "probegistabilitylog") != nullptr; // Code Modification - Probe GI Stability Diagnostics
    // Code Modification - Probe GI Status Logging: Streaming and asynchronous shader creation can retry every frame.
    auto fail = [&](const std::string& message, bool transient = false)
    {
        if (message != host.lastError)
        {
            if (!transient || logStability)
                CryLogAlways("Probe GI: %s", message.c_str());
            host.lastError = message;
        }
        return false;
    };
    // End of Code Modification - Probe GI Status Logging
    if (!e_svoEnabled || !e_svoRender || !e_svoTI_Active || !e_svoTI_Apply || !m_pPasses || !m_pShader)
        return fail("The host scene subsystem is disabled or not initialized.");
    if (m_texInfo.bSvoFreeze) return fail("The shared scene is frozen; Probe GI dispatch is paused.");
    // Code Modification - Probe GI BVH Continuity: A pending scene rebuild must not remove the diffuse term.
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
        return fail(geometryWait, true);
    // End of Code Modification - Probe GI BVH Continuity
    if (!m_texInfo.pProbeGILights)
        return fail("Waiting for the dedicated Probe GI light snapshot.");

    ProbeGI::Config config;
    config.localHistoryGroups = clamp_tpl(Integer("e_ti_ProbeGI_SplitLocalHistory", 0), 0, 2); // Code Modification - Probe Local Lighting Groups
    config.visiblePriority = static_cast<ProbeGI::VisiblePriority>(clamp_tpl(Integer("e_ti_ProbeGI_PrioritizeVisibleSurfaces", 0), 0, 2)); // Code Modification - Probe Surface Priority
    config.gridResolution = uint32(max(Integer("e_ti_ProbeGI_GridResolution", 14), 0));
    config.sparseSlots = uint32(clamp_tpl(Integer("e_ti_ProbeGI_SparseSlots", 0), 0, 16384)); // Code Modification - Probe Sparse Allocation
    // Code Modification - Probe Sparse Residency: Only the sparse allocator uses a residency window.
    config.sparseKeepFrames = config.sparseSlots ? uint32(clamp_tpl(Integer("e_ti_ProbeGI_SparseKeepFrames", 0), 0, 64)) : 0u;
    config.clipmapCount = uint32(max(Integer("e_ti_ProbeGI_Clipmaps", 4), 0));
    config.clipmapScrollMargin = uint32(clamp_tpl(Integer("e_ti_ProbeGI_ClipmapScrollMargin", 2), 0, 2)); // Code Modification - Probe Clipmap Anchoring
    config.firstCellSize = ReadFloatCVar("e_ti_ProbeGI_CellSize", 0.65f);
    // Code Modification - Probe Cascade Spacing: Reuse the field's configurable distribution between levels.
    config.distributionBase = clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_ClipmapSpacingRatio", 2.0f), 1.25f, 2.0f);
    config.maxRayDistance = ReadFloatCVar("e_ti_ProbeGI_RayDistance", 32.0f);
    config.updateBudget = uint32(max(Integer("e_ti_ProbeGI_UpdateBudget", 100), 0));
    config.rayResolution = uint32(clamp_tpl(Integer("e_ti_ProbeGI_RayResolution", 16), 4, 16));
    // Code Modification - Probe Visibility Resolution: Reuse the direct-index integration when the grids match.
    const int visibilityResolution = Integer("e_ti_ProbeGI_VisibilityResolution", 0);
    config.occlusionResolution = visibilityResolution > 0
        ? uint32(clamp_tpl(visibilityResolution, 4, 16)) : config.rayResolution;
    // End of Code Modification - Probe Visibility Resolution
    config.irradianceResolution = uint32(clamp_tpl(Integer("e_ti_ProbeGI_IrradianceResolution", 6), 4, 16));
    // Finite misses may sample sky only in an explicitly verified fixture.
    const bool allowSkyMiss = Integer("e_ti_ProbeGI_ValidatedScene", 0) != 0
        && Integer("e_ti_ProbeGI_AllowSkyMiss", 0) != 0;
    const uint32 signatureValues[] = {config.gridResolution, config.clipmapCount, config.updateBudget, config.rayResolution, config.irradianceResolution};
    uint64 configSignature = Hash(signatureValues, sizeof(signatureValues));
    configSignature = Hash(&config.sparseSlots, sizeof(config.sparseSlots), configSignature); // Code Modification - Probe Sparse Allocation
    configSignature = Hash(&config.sparseKeepFrames, sizeof(config.sparseKeepFrames), configSignature); // Code Modification - Probe Sparse Residency
    configSignature = Hash(&config.clipmapScrollMargin, sizeof(config.clipmapScrollMargin), configSignature); // Code Modification - Probe Clipmap Anchoring
    configSignature = Hash(&config.occlusionResolution, sizeof(config.occlusionResolution), configSignature); // Code Modification - Probe Visibility Resolution
    configSignature = Hash(&config.visiblePriority, sizeof(config.visiblePriority), configSignature); // Code Modification - Probe Surface Priority
    configSignature = Hash(&config.firstCellSize, sizeof(float), configSignature);
    // Code Modification - Probe Cascade Spacing: Existing slots and lighting refer to positions from the old spacing.
    configSignature = Hash(&config.distributionBase, sizeof(config.distributionBase), configSignature);
    configSignature = Hash(&config.maxRayDistance, sizeof(float), configSignature);
    // Changing the meaning of a miss cannot retain the previous sky solution.
    configSignature = Hash(&allowSkyMiss, sizeof(allowSkyMiss), configSignature);
    configSignature = Hash(&config.localHistoryGroups, sizeof(config.localHistoryGroups), configSignature); // Code Modification - Probe Local Lighting Groups
    if (!host.renderer || host.configSignature != configSignature)
    {
        // Code Modification - Probe GI BVH Continuity: A new layout needs a complete scene to populate its cache.
        if (geometryWait)
            return fail(geometryWait, true);
        std::wstring shaderDirectory, bvhDirectory;
        // Code Modification - Probe GI Packaged Shaders: The normal shader archive already contains these files.
        ProbeGI::DX11::ShaderSourceReader sourceReader = nullptr;
        if (!FindSourceDirectories(shaderDirectory, bvhDirectory))
        {
            shaderDirectory = L"Shaders/ProbeGI";
            bvhDirectory = L"Shaders/HWScripts/CryFX";
            sourceReader = [](const std::wstring& path, std::vector<char>& source)
            {
                CryPathString virtualPath;
                for (wchar_t character : path)
                    virtualPath += static_cast<char>(character); // Shader entry points and include names are ASCII.
                auto* pak = gEnv->pCryPak;
                FILE* file = pak->FOpen(virtualPath.c_str(), "rb", ICryPak::FOPEN_HINT_QUIET);
                if (!file) return false;
                const auto size = pak->FGetSize(file);
                if (size > 0 && size <= 16 * 1024 * 1024)
                    source.resize(size);
                const bool loaded = !source.empty() && pak->FReadRaw(source.data(), 1, source.size(), file) == source.size();
                pak->FClose(file);
                return loaded;
            };
        }
        // End of Code Modification - Probe GI Packaged Shaders
        std::unique_ptr<ProbeGI::DX11::Renderer> candidate(new ProbeGI::DX11::Renderer);
        SProbeGIHostState::FieldBuffers candidateBuffers;
        const auto allocate = [](void* context, uint32 count, uint32 stride, bool writable, const void* data) -> ID3D11Buffer*
        {
            auto& buffers = *static_cast<SProbeGIHostState::FieldBuffers*>(context);
            std::unique_ptr<CGpuBuffer> buffer(new CGpuBuffer);
            uint32 flags = CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE;
            if (writable)
                flags |= CDeviceObjectFactory::BIND_UNORDERED_ACCESS;
            buffer->Create(count, stride, DXGI_FORMAT_UNKNOWN, flags, data);
            if (!buffer->IsAvailable())
                return nullptr;
            ID3D11Buffer* native = static_cast<ID3D11Buffer*>(buffer->GetDevBuffer()->GetBaseBuffer());
            buffers.push_back(std::move(buffer));
            return native;
        };
        std::string error;
        if (!candidate->Initialize(gcpRendD3D->GetDevice(), gcpRendD3D->GetDeviceContext(), config,
                                   shaderDirectory.c_str(), bvhDirectory.c_str(), error, allocate, &candidateBuffers, sourceReader)) return fail(error);
        m_pPasses->m_passBvhTrace.ClearProbeGIReflectionBindings();
        m_pPasses->bvhHistoryFrame = -1;
        if (sourceReader)
            CryLogAlways("Probe GI: compute shader sources loaded through CryPak.");
        host.renderer.swap(candidate);
        // Code Modification - Probe GI Temporal Resolve: A new field can reuse the old frame number and lighting revision.
        host.temporal.reset();
        // End of Code Modification - Probe GI Temporal Resolve
        host.fieldBuffers.swap(candidateBuffers);
        host.irradianceDebug.reset(); // Code Modification - Probe GI Debug: Discard copies of the previous atlas layout.
        host.configSignature = configSignature;
        host.dispatched = false; // Code Modification - Probe GI Debug: Log readiness for the new allocation.
        host.instances.clear(); host.instanceGeneration = 0; host.geometryGeneration = 0;
        host.lightTracker.Reset();
        // Code Modification - Probe Local Lighting Groups: Layout recreation discards prior membership.
        for (auto& tracker : host.localLightTrackers) tracker.Reset();
        host.localLightGroups.clear();
        // End of Code Modification - Probe Local Lighting Groups
    }
    const int width = CRendererResources::s_renderWidth, height = CRendererResources::s_renderHeight;
    if (width <= 0 || height <= 0) return false;
    const int downsample = clamp_tpl(Integer("e_ti_ProbeGI_Downsample", 2), 1, 2);
    const int gatherWidth = (width + downsample - 1) / downsample;
    const int gatherHeight = (height + downsample - 1) / downsample;
    CheckCreateUpdateRT(host.position, gatherWidth, gatherHeight, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP, "ProbeGI_Position");
    CheckCreateUpdateRT(host.normal, gatherWidth, gatherHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "ProbeGI_Normal");
    CheckCreateUpdateRT(host.albedo, gatherWidth, gatherHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "ProbeGI_Albedo");
    CheckCreateUpdateRT(host.copied, gatherWidth, gatherHeight, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP, "ProbeGI_Copy");
    CheckCreateUpdateRT(host.output, width, height, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "ProbeGI_Diffuse");
    if (!View(host.position) || !View(host.normal) || !View(host.albedo) || !View(host.copied) || !View(host.output))
        return fail("Could not allocate screen targets.");
    const CGraphicsPipelineResources& pipelineResources = RenderView()->GetGraphicsPipeline()->GetPipelineResources();
    CTexture* sourceDepth = GetZBuffer(pipelineResources, true);
    if (!sourceDepth || sourceDepth->GetWidth() <= 0 || sourceDepth->GetHeight() <= 0)
        return fail("The source depth texture is not ready.");
    // SampleLinearDepth in CommonSVO.cfi uses this constant to address the source
    // depth texture. The half-resolution output dimensions are not interchangeable.
    static CCryNameR depthTargetRes("SVO_DepthTargetRes");
    const Vec4 depthDimensions(float(sourceDepth->GetWidth()), float(sourceDepth->GetHeight()), 0, 0);

    auto& prepare = m_pPasses->m_passProbeGIPrepare;
    prepare.SetTechnique(m_pShader, "ProbeGIPrepare", 0);
    prepare.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
    prepare.SetState(GS_NODEPTHTEST);
    prepare.SetRenderTarget(0, host.position); prepare.SetRenderTarget(1, host.normal); prepare.SetRenderTarget(2, host.albedo);
    prepare.SetRequireWorldPos(true); prepare.SetRequirePerViewConstantBuffer(true);
    SetupGBufferTextures(prepare); SetupCommonSamplers(prepare);
    prepare.BeginConstantUpdate();
    prepare.SetConstant(depthTargetRes, depthDimensions);
    // Code Modification - Probe GI Ambient Occlusion: The native preset owns contact occlusion and its off switch.
    const bool useContactGather = Integer("e_ti_ProbeGI_NativeAO", 1) < 0;
    prepare.SetConstant(CCryNameR("ProbeGIContactParams"), Vec4(
        useContactGather ? clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_ContactOcclusion", 0.65f), 0.0f, 1.0f) : 0.0f,
        clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_ContactRadiusPixels", 32.0f), 2.0f, 64.0f),
        clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_ContactMaxDistance", 0.65f), 0.02f, 2.0f), 0.0f));
    if (!prepare.Execute()) return fail("Input preparation shader is not ready.", true);

    ProbeGI::DX11::SceneBindings scene;
    const Vec3 camera = m_pRenderView->GetCamera(CCamera::eEye_Left).GetPosition();
    // Code Modification - Probe GI BVH Continuity: Gather uses the field and current G-buffer without geometry bindings.
    scene.allowTraceUpdates = geometryWait == nullptr;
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
        scene.tlasCount = m_bvhGpu.numTlasNodes;
        scene.instanceCount = m_bvhGpu.pInstances->instances.Count();
        scene.materialTextureSize = uint32(max(m_bvhGpu.atlasSize, 1));
        const Vec4 coverage = m_bvhGpu.pInstances->probeCoverage;
        scene.coverageCenter = {coverage.x, coverage.y, coverage.z};
        scene.coverageRadius = max(coverage.w, 0.0f);
        scene.coverageComplete = true;
    }
    // End of Code Modification - Probe GI BVH Continuity
    scene.skyMissAllowed = allowSkyMiss;

    std::vector<ProbeGI::DX11::Light> lights;
    std::vector<ProbeGI::TrackedLight> trackedLights;
    auto addLight = [&](uint64 id, const ProbeGI::DX11::Light& light)
    {
        lights.push_back(light);
        ProbeGI::TrackedLight tracked;
        tracked.id = id; tracked.type = light.type; tracked.castsShadow = light.castsShadow;
        tracked.position = {light.position[0], light.position[1], light.position[2]};
        tracked.direction = {light.direction[0], light.direction[1], light.direction[2]};
        tracked.radiance = {light.color[0] * light.intensity, light.color[1] * light.intensity,
                            light.color[2] * light.intensity};
        tracked.range = light.range; tracked.cosInner = light.cosInner; tracked.cosOuter = light.cosOuter;
        tracked.attenuationBulbSize = light.attenuationBulbSize; // Code Modification - Probe Light Attenuation
        trackedLights.push_back(tracked);
    };
    // Code Modification - Probe GI Debug Lighting: Keep source isolation independent from display and voxel settings.
    const int debugLighting = clamp_tpl(Integer("e_ti_ProbeGI_DebugLighting", 0), 0, 4);
    const float directScale = debugLighting == 3 ? 0.0f : ReadFloatCVar("e_ti_ProbeGI_LightScale", 1.3f);
    auto& tuning = host.renderer->GetTuning();
    // Code Modification - Probe Cascade Transition: Keep reflected hits and cache feedback on the same crossfade.
    const float clipmapBlendCells = clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_ClipmapBlendCells", 1.0f), 1.0f, 4.0f);
    // Code Modification - Probe Distance Transition: Only refresh the field when the feedback width changes.
    // Code Modification - Probe Sparse Scroll: Use continuous cascade bounds for on-demand allocation by default.
    const int distanceBlendMode = Integer("e_ti_ProbeGI_DistanceBlend", -1);
    const bool distanceBlend = distanceBlendMode < 0 ? config.sparseSlots != 0 : distanceBlendMode != 0;
    // End of Code Modification - Probe Sparse Scroll
    const float previousFeedbackBlend = tuning.distanceBlend ? 1.0f : tuning.clipmapBlendCells;
    const float feedbackBlend = distanceBlend ? 1.0f : clipmapBlendCells;
    if (feedbackBlend != previousFeedbackBlend)
    {
        ++host.refreshRevision;
    }
    tuning.clipmapBlendCells = clipmapBlendCells;
    tuning.distanceBlend = distanceBlend;
    // End of Code Modification - Probe Distance Transition
    // End of Code Modification - Probe Cascade Transition
    // Code Modification - Probe Visibility History: The visibility floor changes which probes contribute to hit feedback.
    const float visibilityFloor = clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_VisibilityFloor", 0.0f), 0.0f, 0.1f);
    if (tuning.visibilityFloor != visibilityFloor)
    {
        tuning.visibilityFloor = visibilityFloor;
        ++host.revision;
    }
    // End of Code Modification - Probe Visibility History
    // Code Modification - Probe Angular Visibility: Rebuild matched moments and their dependent bounce history together.
    // Code Modification - Probe Visibility Outliers: Mismatched grids still require cone integration.
    const int requestedVisibility = Integer("e_ti_ProbeGI_FilterMatchedVisibility", 0);
    const uint32 filterMatchedVisibility = config.rayResolution != config.occlusionResolution ? 0u
        : requestedVisibility == 2 ? 2u : requestedVisibility != 0 ? 1u : 0u;
    // End of Code Modification - Probe Visibility Outliers
    if (tuning.filterMatchedVisibility != filterMatchedVisibility)
    {
        tuning.filterMatchedVisibility = filterMatchedVisibility;
        ++host.revision;
    }
    // End of Code Modification - Probe Angular Visibility
    // Code Modification - Probe GI Sampling Bias: Changing the normal offset also changes the feedback sampled at BVH hits.
    const float normalBias = clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_NormalBias", 0.2f), 0.0f, 0.5f);
    if (tuning.normalBias != normalBias)
    {
        tuning.normalBias = normalBias;
        ++host.revision;
    }
    tuning.viewBias = clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_ViewBias", 0.2f), 0.0f, 0.8f);
    // Code Modification - Probe Distant Sampling: A display-only offset does not invalidate traced probe history.
    tuning.farViewBias = clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_FarViewBias", 0.0f), 0.0f, 0.8f);
    // End of Code Modification - Probe GI Sampling Bias
    // Code Modification - Surface Radiosity: The level can select surface transport while the console retains an A/B control.
    tuning.surfaceGather = m_texInfo.pProbeGILights->surfaceRadiosity
        ? 1.0f : clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_SurfaceGather", 0.0f), 0.0f, 1.0f);
    // End of Code Modification - Surface Radiosity
    tuning.publicationFadeFrames = uint32(clamp_tpl(Integer("e_ti_ProbeGI_PublicationFadeFrames", 0), 0, 16)); // Code Modification - Probe Publication Fade
    tuning.emissionScale = debugLighting == 0 || debugLighting == 3 ? 0.1f : 0.0f;
    tuning.feedbackGain = debugLighting == 0 || debugLighting == 4 ? 0.95f : 0.0f;
    // Code Modification - Probe Bounce Chroma: A new coefficient must not accumulate over history calibrated for another value.
    const float recurrentSaturation = clamp_tpl(ReadFloatCVar("e_ti_ProbeGI_RecurrentSaturation", 1.0f), 0.0f, 1.0f);
    if (tuning.recurrentSaturation != recurrentSaturation)
    {
        tuning.recurrentSaturation = recurrentSaturation;
        ++host.revision;
    }
    // End of Code Modification - Probe Bounce Chroma
    // End of Code Modification - Probe GI Debug Lighting
    const float pi = 3.14159265358979323846f;
    ProbeGI::DX11::Light sun;
    const Vec3 sunDirection = -gEnv->p3DEngine->GetSunDirNormalized();
    const Vec3 sunColor = gEnv->p3DEngine->GetSunColor();
    sun.direction[0] = sunDirection.x; sun.direction[1] = sunDirection.y; sun.direction[2] = sunDirection.z;
    sun.color[0] = sunColor.x; sun.color[1] = sunColor.y; sun.color[2] = sunColor.z;
    sun.intensity = pi * directScale; sun.range = config.maxRayDistance;
    addLight(1, sun);
    const bool physicalFalloff = Integer("e_ti_ProbeGI_PhysicalLightFalloff", 0) != 0; // Code Modification - Probe Light Attenuation
    // Code Modification - Probe Light Budget: One extra entity must never disable the entire probe field.
    const auto& sceneLights = m_texInfo.pProbeGILights->lights;
    std::vector<const I3DEngine::SProbeGILight*> selected;
    if (debugLighting != 1 && debugLighting != 3)
    {
        selected.reserve(sceneLights.size());
        for (const auto& light : sceneLights)
        {
            if (light.positionRadius.w > 0.0f && max(light.colorShadow.x, max(light.colorShadow.y, light.colorShadow.z)) > 0.0f)
                selected.push_back(&light);
        }
        constexpr size_t maxLocalLights = ProbeGI::DX11::MaxProbeLights - 1;
        if (selected.size() > maxLocalLights)
        {
            const auto influence = [&camera](const I3DEngine::SProbeGILight& light)
            {
                const float power = max(light.colorShadow.x, max(light.colorShadow.y, light.colorShadow.z));
                const Vec3 delta = Vec3(light.positionRadius.x, light.positionRadius.y, light.positionRadius.z) - camera;
                const float relativeDistance = delta.GetLengthSquared() / sqr(max(light.positionRadius.w, 0.001f));
                return power / (1.0f + relativeDistance);
            };
            std::partial_sort(selected.begin(), selected.begin() + maxLocalLights, selected.end(),
                [&influence](const I3DEngine::SProbeGILight* a, const I3DEngine::SProbeGILight* b)
                {
                    const float scoreA = influence(*a), scoreB = influence(*b);
                    return scoreA != scoreB ? scoreA > scoreB : a->id < b->id;
                });
            selected.resize(maxLocalLights);
        }
    }
    for (const auto* selectedLight : selected)
    {
        const auto& value = *selectedLight;
        // End of Code Modification - Probe Light Budget
        ProbeGI::DX11::Light light;
        light.position[0] = value.positionRadius.x; light.position[1] = value.positionRadius.y; light.position[2] = value.positionRadius.z;
        light.color[0] = value.colorShadow.x; light.color[1] = value.colorShadow.y; light.color[2] = value.colorShadow.z;
        light.direction[0] = value.directionFov.x; light.direction[1] = value.directionFov.y; light.direction[2] = value.directionFov.z;
        light.type = value.directionFov.w > 0 ? 2u : 1u; light.range = value.positionRadius.w;
        light.intensity = pi * directScale;
        light.cosOuter = cosf(value.directionFov.w * pi / 360.0f);
        light.cosInner = cosf(max(value.directionFov.w * pi / 360.0f - 0.125f, 0.0f));
        light.castsShadow = value.colorShadow.w != 0 ? 1u : 0u;
        // Code Modification - Probe Light Attenuation: Preserve the existing falloff for unsupported source types.
        light.attenuationBulbSize = physicalFalloff && value.attenuationBulbSize > 0.0f
            ? value.attenuationBulbSize : -1.0f;
        // End of Code Modification - Probe Light Attenuation
        addLight(value.id, light);
    }
    ProbeGI::DX11::Lighting lighting;
    lighting.lights = lights.data(); lighting.lightCount = uint32(lights.size());
    const float skyScale = debugLighting == 0 ? ReadFloatCVar("e_ti_ProbeGI_SkyScale", 0.0f) : 0.0f;
    // Code Modification - Probe GI Live Sky: Invalidate the field when the available sky source changes.
    if (WantsProbeGILiveSky() && !m_pRenderView->IsRecursive())
    {
        const auto* clouds = m_pRenderView->GetGraphicsPipeline()->GetStage<CVolumetricCloudsStage>();
        scene.skyEnvironment = View(clouds ? clouds->GetProbeGISkyEnvironmentTexture() : nullptr);
        scene.skyEnvironmentScale = skyScale;
    }
    const bool liveSkyBound = scene.skyEnvironment != nullptr;
#if CRY_RENDERER_DIRECT3D == 120
    // Code Modification - Probe GI DX12: Supply the required cube descriptor while retaining analytic sky lighting.
    if (!liveSkyBound)
    {
        scene.skyEnvironment = View(CRendererResources::s_ptexBlackCM);
        scene.skyEnvironmentScale = 0.0f;
    }
    // End of Code Modification - Probe GI DX12
#endif
    if (host.liveSkyBound != liveSkyBound)
    {
        host.liveSkyBound = liveSkyBound;
        ++host.revision;
        CryLogAlways("Probe GI: live sky cubemap %s.", liveSkyBound ? "bound" : "released");
    }
    // End of Code Modification - Probe GI Live Sky
    lighting.skyUpper = Vector(m_texInfo.vSkyColorTop * skyScale);
    lighting.skyLower = Vector(m_texInfo.vSkyColorBottom * skyScale);
    // Code Modification - Probe Local Lighting History: Retire only local radiance when a local source is removed.
    // Code Modification - Probe Local Lighting Groups: Assign new lights to the smaller group without moving surviving lights.
    if (config.localHistoryGroups)
    {
        std::vector<ProbeGI::TrackedLight> groups[2];
        if (config.localHistoryGroups == 1)
            groups[0].assign(trackedLights.begin() + 1, trackedLights.end());
        else
        {
            const uint32 unassigned = 2;
            std::vector<uint32> membership(trackedLights.size(), unassigned);
            uint32 sizes[2] = {};
            std::map<uint64, uint32> nextGroups;
            for (size_t i = 1; i < trackedLights.size(); ++i)
            {
                const auto existing = host.localLightGroups.find(trackedLights[i].id);
                if (existing != host.localLightGroups.end())
                {
                    membership[i] = existing->second;
                    ++sizes[existing->second];
                }
            }
            for (size_t i = 1; i < trackedLights.size(); ++i)
            {
                uint32 group = membership[i];
                if (group == unassigned)
                {
                    group = sizes[0] <= sizes[1] ? 0 : 1;
                    ++sizes[group];
                }
                nextGroups.emplace(trackedLights[i].id, group);
                groups[group].push_back(trackedLights[i]);
                lights[i].castsShadow |= group << 1; // Bit zero remains the shadow flag.
            }
            host.localLightGroups.swap(nextGroups);
        }
        trackedLights.resize(1);
        for (uint32 group = 0; group < config.localHistoryGroups; ++group)
        {
            const auto change = host.localLightTrackers[group].Observe(std::move(groups[group]), {}, {});
            uint32& epoch = host.localLightEpochs[group];
            if (change == ProbeGI::LightingChange::Reset)
            {
                if (++epoch >= (1u << 24))
                {
                    epoch = 1;
                    ++host.revision;
                }
                CryLogAlways("Probe GI: local lighting history invalidated (group=%u, epoch=%u).", group, epoch);
            }
            if (change != ProbeGI::LightingChange::None)
                ++host.refreshRevision;
            lighting.localEpochs[group] = epoch;
        }
    }
    std::sort(lights.begin() + 1, lights.end(), [](const ProbeGI::DX11::Light& a, const ProbeGI::DX11::Light& b)
    { return memcmp(&a, &b, sizeof(a)) < 0; });
    // End of Code Modification - Probe Local Lighting Groups
    // End of Code Modification - Probe Local Lighting History
    const ProbeGI::LightingChange lightChange = host.lightTracker.Observe(std::move(trackedLights), lighting.skyUpper, lighting.skyLower);
    // Code Modification - Probe GI Debug Lighting: New sources must not inherit the previous field history.
    if (host.debugLighting != debugLighting)
    {
        host.debugLighting = debugLighting;
        ++host.revision;
        CryLogAlways("Probe GI lighting isolation=%d sun=(%.4f, %.4f, %.4f) localLights=%u emissive=%.3f feedback=%.3f sky=%.3f",
            debugLighting, sunColor.x, sunColor.y, sunColor.z, uint32(lights.size() - 1), tuning.emissionScale, tuning.feedbackGain, skyScale);
        // Code Modification - Probe Emission Diagnostics: Compare emission-only captures with the actual material records supplied to traversal.
        if (debugLighting == 3 && scene.allowTraceUpdates)
        {
            using Material = I3DEngine::SSvoBvhMaterial;
            const auto& bytes = m_bvhGpu.uploadedMaterials;
            const size_t count = bytes.size() / sizeof(Material);
            size_t emitters = 0, brightestIndex = 0;
            float peak = 0.0f;
            for (size_t i = 0; i < count; ++i)
            {
                Material material;
                memcpy(&material, bytes.data() + i * sizeof(Material), sizeof(Material));
                if (material.diffuseAndAlphaRef[3] == -2.0f || material.diffuseAndAlphaRef[3] > 1.0f)
                    continue;
                const float* rgb = material.emissiveAndSlice;
                const float value = max(rgb[0], max(rgb[1], rgb[2])) * tuning.emissionScale;
                if (value <= 0.0f) continue;
                ++emitters;
                if (value > peak) { peak = value; brightestIndex = i; }
            }
            CryLogAlways("Probe GI emissive BVH materials=%u/%u peak=%.5f record=%u",
                uint32(emitters), uint32(count), peak, uint32(brightestIndex));
        }
        // End of Code Modification - Probe Emission Diagnostics
    }
    // End of Code Modification - Probe GI Debug Lighting
    else if (lightChange == ProbeGI::LightingChange::Reset) ++host.revision;
    else if (lightChange == ProbeGI::LightingChange::Refresh) ++host.refreshRevision;
    lighting.revision = host.revision;
    lighting.refreshRevision = host.refreshRevision;
    // Code Modification - Probe GI BVH Continuity: Reconcile revisions once the uploaded scene is coherent.
    if (scene.allowTraceUpdates)
    {
        const uint64 materialSignature = Hash(m_bvhGpu.uploadedMaterials.data(), m_bvhGpu.uploadedMaterials.size());
        if (materialSignature != host.materialSignature)
        {
            // Code Modification - Probe GI Stability Diagnostics: Distinguish atlas invalidation from clipmap scrolling.
            if (logStability)
                CryLogAlways("Probe GI material revision: frame=%d bytes=%zu", m_pRenderView->GetFrameId(), m_bvhGpu.uploadedMaterials.size());
            host.materialSignature = materialSignature;
            // Code Modification - Probe GI Material Refresh: Streaming can change the material table every frame.
            // Keep coherent irradiance until the normal trace budget publishes replacements.
            host.renderer->MarkLightingDirty();
        }
        float shadowReach = config.maxRayDistance;
        for (const auto& light : lights)
            if ((light.castsShadow & 1u) != 0 && light.type != 0) shadowReach = max(shadowReach, light.range); // Code Modification - Probe Local Lighting Groups: Exclude membership from the shadow flag.
        UpdateGeometry(host, m_bvhGpu, *m_texInfo.pBvhGeometry, config.maxRayDistance + shadowReach);
    }
    // End of Code Modification - Probe GI BVH Continuity

    ProbeGI::DX11::ViewInputs view;
    view.worldPosition = View(host.position); view.worldNormalAO = View(host.normal); view.diffuseAlbedo = View(host.albedo);
    view.width = gatherWidth; view.height = gatherHeight; view.cameraPosition = Vector(camera);
    view.applyAlbedo = false; view.preExposure = 1.0f;
    // Code Modification - Probe Demand Debug: Request marks only for the dedicated visualization.
    const int debugProbes = Integer("e_ti_ProbeGI_DebugProbes", 0);
    view.debugVisibleProbes = debugProbes == 5;
    view.debugSurfaceAnchors = debugProbes == 6; // Code Modification - Surface Radiosity Debug
    // Code Modification - Screen-Space Probe Gather: Retain the geometry-only path for the other diffuse methods.
    view.screenProbeGather = m_texInfo.pProbeGILights->screenProbeGather;
    if (tuning.surfaceGather > 0.0f)
        view.surfaceRays = clamp_tpl(Integer("e_ti_ProbeGI_SurfaceRays", 8), 8, 64); // Code Modification - Surface Ray Budget
    view.bounceCoverage = config.sparseSlots && tuning.surfaceGather > 0.0f
        && Integer("e_ti_ProbeGI_BounceCoverage", 0) != 0; // Code Modification - Probe Bounce Coverage
    view.surfaceScreenTraces = view.screenProbeGather
        && Integer("e_ti_ProbeGI_ScreenTraces", 0) != 0;
    view.adaptiveScreenProbes = view.screenProbeGather
        && Integer("e_ti_ProbeGI_AdaptiveScreenProbes", 0) != 0; // Code Modification - Adaptive Screen Probes
    // End of Code Modification - Screen-Space Probe Gather
    // End of Code Modification - Probe Demand Debug
    // Code Modification - Probe Update Priority: Favor newly allocated probes toward the primary camera.
    if (Integer("e_ti_ProbeGI_PrioritizeView", 0) != 0)
        view.updateViewDirection = Vector(m_pRenderView->GetCamera(CCamera::eEye_Left).GetViewdir());
    // End of Code Modification - Probe Update Priority
    // Code Modification - Probe Surface Placement: Project world-space probe positions into the current G-buffer.
    view.surfacePlacement = Integer("e_ti_ProbeGI_SurfacePlacement", 0) != 0;
    if (host.surfacePlacement != view.surfacePlacement)
    {
        // Code Modification - Probe GI BVH Continuity: Placement changes invalidate the cached probe positions.
        if (geometryWait)
            return fail(geometryWait, true);
        host.surfacePlacement = view.surfacePlacement;
        host.renderer->ResetPlacement();
        host.irradianceDebug.reset();
        host.dispatched = false;
    }
    if (view.surfacePlacement || tuning.surfaceGather > 0.0f) // Code Modification - Surface Radiosity Coverage
    {
        Matrix44A worldToClip = m_pRenderView->GetViewInfo(CCamera::eEye_Left).cameraProjMatrix;
        worldToClip.Transpose();
        memcpy(view.worldToClip, worldToClip.GetData(), sizeof(view.worldToClip));
    }
    // End of Code Modification - Probe Surface Placement

    // Native work must begin after the preparation MRTs are unbound. Resetting
    // the host cache also makes the next pass rebind every state it needs.
    auto& command = GetDeviceObjectFactory().GetCoreCommandList();
    command.GetGraphicsInterface()->ClearState(false); command.Reset();
    std::string error;
    // Code Modification - Probe GI Stability Diagnostics: Relate visible changes to actual clipmap movement in a capture.
    std::array<ProbeGI::ClipmapDesc, ProbeGI::MaxClipmaps> oldClipmaps;
    if (logStability)
    {
        const auto& clipmaps = host.renderer->GetProbeSnapshot().clipmaps;
        std::copy(clipmaps.begin(), clipmaps.end(), oldClipmaps.begin());
    }
    const bool rendered = host.renderer->Render(scene, lighting, view, uint64(m_pRenderView->GetFrameId()), error);
    if (rendered && logStability)
    {
        // Code Modification - Probe Surface Priority: Log the share of updates consumed by marked probes.
        if (config.visiblePriority != ProbeGI::VisiblePriority::Disabled && m_pRenderView->GetFrameId() % 30 == 0)
        {
            const auto& stats = host.renderer->GetFrameStats();
            CryLogAlways("Probe GI visible updates: frame=%d marked=%u prioritized=%u scheduled=%u maskDispatches=%u", m_pRenderView->GetFrameId(),
                stats.visibleScheduled, stats.visiblePrioritized, stats.scheduled, stats.visibilityDispatches);
        }
        // End of Code Modification - Probe Surface Priority
        const auto& snapshot = host.renderer->GetProbeSnapshot();
        // Code Modification - Probe GI Stability Diagnostics: Log usable cache coverage as the field scrolls.
        if (config.sparseSlots)
        {
            std::array<uint32, ProbeGI::MaxClipmaps> valid{};
            for (const auto& probe : snapshot.probes)
                if (probe.flags & ProbeGI::Valid)
                    ++valid[probe.clipmap];
            CryLogAlways("Probe GI coverage: frame=%d epoch=%u valid=%u,%u,%u,%u,%u,%u",
                m_pRenderView->GetFrameId(), snapshot.lightingEpoch, valid[0], valid[1],
                valid[2], valid[3], valid[4], valid[5]);
        }
        // End of Code Modification - Probe GI Stability Diagnostics
        // Code Modification - Probe Sparse Allocation: Report real occupancy independently of logical coverage.
        if (config.sparseSlots && m_pRenderView->GetFrameId() % 30 == 0)
        {
            const auto allocated = std::count_if(snapshot.probes.begin(), snapshot.probes.end(),
                [](const ProbeGI::ProbeDesc& probe) { return (probe.flags & ProbeGI::Allocated) != 0; });
            // Code Modification - Probe Sparse Residency: Count recycling separately from filling empty slots.
            CryLogAlways("Probe GI sparse slots: frame=%d resident=%u physical=%u logical=%u allocated=%llu recycled=%llu",
                m_pRenderView->GetFrameId(), uint32(allocated), uint32(snapshot.probes.size()),
                uint32(snapshot.indirection.size()), static_cast<unsigned long long>(snapshot.sparseAllocations),
                static_cast<unsigned long long>(snapshot.sparseRecycles));
            // End of Code Modification - Probe Sparse Residency
        }
        // End of Code Modification - Probe Sparse Allocation
        // Code Modification - Probe Demand Diagnostics: Count demand separately from cache validity.
        // Sample across marker phases rather than reporting the same pixel offset each time.
        if (view.debugVisibleProbes && m_pRenderView->GetFrameId() % 17 == 0)
        {
            if (const auto* marks = host.renderer->GetVisibleProbeMask())
            {
                std::array<uint32, ProbeGI::MaxClipmaps> requested{}, valid{};
                for (size_t slot = 0; slot < snapshot.probes.size(); ++slot)
                {
                    if (((*marks)[slot / 32u] & (1u << (slot % 32u))) == 0)
                        continue;
                    const auto& probe = snapshot.probes[slot];
                    ++requested[probe.clipmap];
                    if (probe.flags & ProbeGI::Valid)
                        ++valid[probe.clipmap];
                }
                const uint32 grid = config.gridResolution;
                for (size_t level = 0; level < snapshot.clipmaps.size(); ++level)
                {
                    CryLogAlways("Probe GI demand: frame=%d layout=%llu cascade=%u marked=%u valid=%u capacity=%u",
                        m_pRenderView->GetFrameId(), static_cast<unsigned long long>(snapshot.layoutRevision),
                        uint32(level), requested[level], valid[level], grid * grid * grid);
                }
            }
        }
        // End of Code Modification - Probe Demand Diagnostics
        for (size_t i = 0; i < snapshot.clipmaps.size(); ++i)
        {
            const auto& clipmap = snapshot.clipmaps[i];
            if (memcmp(oldClipmaps[i].minCell, clipmap.minCell, sizeof(clipmap.minCell)) != 0)
                CryLogAlways("Probe GI clipmap move: frame=%d level=%u cell=(%d,%d,%d) camera=(%.2f,%.2f,%.2f)",
                    m_pRenderView->GetFrameId(), uint32(i), clipmap.minCell[0], clipmap.minCell[1], clipmap.minCell[2],
                    camera.x, camera.y, camera.z);
        }
    }
    // End of Code Modification - Probe GI Stability Diagnostics
    if (rendered)
        gcpRendD3D->GetDeviceContext()->CopyResource(host.copied->GetDevTexture()->GetBaseTexture(), host.renderer->GetOutputTexture());
    command.Reset();
    if (!rendered) return fail(error);

    // Code Modification - Probe GI Temporal Resolve: Match receivers before filtering light; leave coverage and contact current.
    CTexture* resolvedGather = host.copied;
    const bool temporalEnabled = Integer("e_ti_ProbeGI_TemporalResolve", 0) != 0;
    if (temporalEnabled && m_pRenderView->GetCurrentEye() == CCamera::eEye_Left)
    {
        if (!host.temporal)
            host.temporal.reset(new SProbeGIHostState::TemporalHistory(m_pRenderView->GetGraphicsPipeline().get()));
        auto& history = *host.temporal;
        const int read = history.index, write = 1 - read;
        const int frame = m_pRenderView->GetFrameId();
        const bool reuse = history.frame == frame - 1 && history.radiance[read] && history.geometry[read]
            && history.radiance[read]->GetWidth() == gatherWidth && history.radiance[read]->GetHeight() == gatherHeight
            && history.revision == lighting.revision && history.epochs[0] == lighting.localEpochs[0]
            && history.epochs[1] == lighting.localEpochs[1] && history.surface == (tuning.surfaceGather > 0)
            && history.screen == view.screenProbeGather && history.screenTraces == view.surfaceScreenTraces;
        history.frame = -1;
        CheckCreateUpdateRT(history.radiance[write], gatherWidth, gatherHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP,
            write ? "ProbeGI_TemporalLight1" : "ProbeGI_TemporalLight0");
        CheckCreateUpdateRT(history.geometry[write], gatherWidth, gatherHeight, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP,
            write ? "ProbeGI_TemporalGuide1" : "ProbeGI_TemporalGuide0");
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
            pass.SetTexture(11, host.copied);
            pass.SetTexture(12, host.normal);
            pass.SetTexture(6, reuse ? history.radiance[read].get() : CRendererResources::s_ptexBlack);
            pass.SetTexture(9, reuse ? history.geometry[read].get() : CRendererResources::s_ptexBlack);
            const Vec4 projection[] = {history.previousViewProjection.GetColumn4(0),
                history.previousViewProjection.GetColumn4(1), history.previousViewProjection.GetColumn4(3)};
            pass.BeginConstantUpdate();
            pass.SetConstantArray(CCryNameR("ProbeGIPreviousProjection"), projection, 3);
            pass.SetConstant(CCryNameR("ProbeGIHistoryParams"), Vec4(float(gatherWidth), float(gatherHeight), reuse ? 0.85f : 0.0f, 0));
            if (pass.Execute())
            {
                resolvedGather = history.radiance[write];
                history.index = write;
                history.frame = frame;
                history.previousViewProjection = m_pRenderView->GetViewInfo(CCamera::eEye_Left).cameraProjMatrix;
                history.revision = lighting.revision;
                history.epochs[0] = lighting.localEpochs[0];
                history.epochs[1] = lighting.localEpochs[1];
                history.surface = tuning.surfaceGather > 0;
                history.screen = view.screenProbeGather;
                history.screenTraces = view.surfaceScreenTraces;
                if (!reuse && logStability)
                    CryLogAlways("Probe GI temporal resolve initialized at frame %d.", frame);
            }
        }
    }
    else if (!temporalEnabled)
        host.temporal.reset();
    // End of Code Modification - Probe GI Temporal Resolve
    auto& compose = m_pPasses->m_passProbeGICompose;
    compose.SetTechnique(m_pShader, "ProbeGICompose", 0);
    compose.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
    compose.SetState(GS_NODEPTHTEST); compose.SetRenderTarget(0, host.output);
    compose.SetRequireWorldPos(true); compose.SetRequirePerViewConstantBuffer(true);
    compose.SetTexture(10, host.position); compose.SetTexture(11, resolvedGather); compose.SetTexture(12, host.normal); // Code Modification - Probe GI Temporal Resolve
    SetupGBufferTextures(compose); SetupCommonSamplers(compose);
    compose.BeginConstantUpdate();
    compose.SetConstant(depthTargetRes, depthDimensions);
    if (!compose.Execute()) return fail("Diffuse composition shader is not ready.", true);
    // Code Modification - Probe GI Debug: The visualization is disabled during ordinary rendering.
    if (m_pRenderView->GetCurrentEye() == CCamera::eEye_Left)
    {
        const bool debugCubes = debugProbes != 0 && Integer("e_ti_ProbeGI_DebugProbeShape", 0) == 1; // Code Modification - Probe GI Debug Shape
        // Code Modification - Surface Radiosity Debug: The overlay follows the selected method's actual samples.
        auto* surfaceSamples = view.debugSurfaceAnchors ? host.renderer->GetSurfaceDebugSamples() : nullptr;
        if (surfaceSamples)
        {
            if (!host.surfaceDebug)
                host.surfaceDebug.reset(new SProbeGIHostState::SurfaceDebug);
            DrawSurfaceAnchors(*host.surfaceDebug, *surfaceSamples, *gcpRendD3D->GetDevice(),
                *gcpRendD3D->GetDeviceContext(), gRenDev->GetRenderFrameID(), debugCubes,
                m_pRenderView->GetCamera(CCamera::eEye_Left), *gRenDev->GetIRenderAuxGeom());
        }
        else
            host.surfaceDebug.reset();
        // End of Code Modification - Surface Radiosity Debug
        if (debugProbes == 1 || debugProbes == 3 || debugProbes == 5) // Code Modification - Probe Demand Debug
        {
            if (!host.irradianceDebug)
                host.irradianceDebug.reset(new SProbeGIHostState::IrradianceDebug);
            DrawProbeIrradiance(*host.irradianceDebug, *host.renderer, *gcpRendD3D->GetDevice(),
                *gcpRendD3D->GetDeviceContext(), gRenDev->GetRenderFrameID(), Integer("e_ti_ProbeGI_DebugClipmap", -1),
                config.localHistoryGroups > 0 ? lighting.localEpochs[0] : 0,
                config.localHistoryGroups > 1 ? lighting.localEpochs[1] : 0, // Code Modification - Probe Local Lighting Groups
                debugCubes, debugProbes == 5, *gRenDev->GetIRenderAuxGeom()); // Code Modification - Probe Demand Debug
        }
        else
        {
            host.irradianceDebug.reset();
            if (debugProbes == 2 || debugProbes == 4)
                DrawProbes(host.renderer->GetProbeSnapshot(), debugProbes, Integer("e_ti_ProbeGI_DebugClipmap", -1), debugCubes,
                    m_pRenderView->GetCamera(CCamera::eEye_Left), *gRenDev->GetIRenderAuxGeom());
        }
    }
    // End of Code Modification - Probe GI Debug
    host.outputFrame = gRenDev->GetRenderFrameID(); host.outputView = m_pRenderView;
    if (!host.dispatched)
    {
        // Code Modification - Probe Visibility Resolution: Verify the actual resource dimensions after reconfiguration.
        // Code Modification - Surface Radiosity: Report the level method in the existing startup diagnostic.
        // Code Modification - Probe GI DX12: Report the renderer that submitted the gather.
        CryLogAlways("Probe GI: DX%d %s dispatched (%d x %d gather, %d probes per frame).", CRY_RENDERER_DIRECT3D / 10,
            view.screenProbeGather ? (view.surfaceScreenTraces ? "screen probe gather (screen traces on)"
                : "screen probe gather (screen traces off)") : m_texInfo.pProbeGILights->surfaceRadiosity
                ? "surface radiosity" : "field", // Code Modification - Screen Probe Gather
            gatherWidth, gatherHeight, int(config.updateBudget));
        CryLogAlways("Probe GI: ray grid=%u, visibility grid=%u.", config.rayResolution, config.occlusionResolution);
        // End of Code Modification - Probe Visibility Resolution
        host.dispatched = true;
    }
    // Code Modification - Probe GI BVH Continuity: Record the fallback when validating movement across scene updates.
    if (!geometryWait)
        host.lastError.clear();
    else if (host.lastError != geometryWait)
    {
        if (logStability)
            CryLogAlways("Probe GI: gathering cached irradiance at frame=%d. %s", m_pRenderView->GetFrameId(), geometryWait);
        host.lastError = geometryWait;
    }
    // End of Code Modification - Probe GI BVH Continuity
    return true;
}
// Code Modification - Probe GI: Bind the current cache generation without a GPU copy.
bool CSvoRenderer::BindProbeGIReflectionField(CSvoFullscreenPass& pass) const
{
    if (m_bTracingWaterVolume || !m_probeGiHost || !m_probeGiHost->renderer ||
        m_probeGiHost->outputView != m_pRenderView || m_probeGiHost->outputFrame != gRenDev->GetRenderFrameID())
        return false;

    const auto resources = m_probeGiHost->renderer->GetFieldResources();
    const ID3D11Buffer* native[] = {resources.probes, resources.clipmaps, resources.indirection,
        resources.irradiance, resources.moments, resources.metadata};
    const uint32 slots[] = {40, 43, 44, 45, 46, 47};
    CGpuBuffer* bindings[CRY_ARRAY_COUNT(slots)] = {};
    for (size_t i = 0; i < CRY_ARRAY_COUNT(slots); ++i)
    {
        for (const auto& buffer : m_probeGiHost->fieldBuffers)
        {
            if (buffer->GetDevBuffer()->GetBaseBuffer() == native[i])
            {
                bindings[i] = buffer.get();
                break;
            }
        }
        if (!bindings[i])
            return false;
    }
    for (size_t i = 0; i < CRY_ARRAY_COUNT(slots); ++i)
        pass.SetBuffer(slots[i], bindings[i]);
    return true;
}
// End of Code Modification - Probe GI
#endif
