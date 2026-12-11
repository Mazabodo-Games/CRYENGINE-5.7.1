// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "../ProbeGI.h"
#include <memory>
#include <cstdio>  // Code Modification - GI Shader Disk Cache
#include <cstring> // Code Modification - GI Shader Disk Cache
#include <mutex>   // Code Modification - GI Shader Disk Cache
#include <unordered_map> // Code Modification - GI Shader Disk Cache
#include <algorithm>  // Code Modification - GI Shader Prewarm Parallel
#include <atomic>     // Code Modification - GI Shader Prewarm Parallel
#include <functional> // Code Modification - GI Shader Prewarm Parallel
#include <string>     // Code Modification - GI Shader Prewarm Parallel
#include <thread>     // Code Modification - GI Shader Prewarm Parallel
#include <vector>     // Code Modification - GI Shader Prewarm Parallel
#include <chrono>     // Code Modification - GI Shader Prewarm Parallel
#include <condition_variable> // Code Modification - GI Shader Prewarm Parallel
#include <deque>      // Code Modification - GI Shader Prewarm Parallel

#if !defined(_WIN32)
#error The native backend requires Windows and Direct3D 11.
#endif
// Code Modification - Probe GI DX12: The renderer provides its own resource types for D3D12.
#if !defined(CRY_RENDERER_DIRECT3D) || CRY_RENDERER_DIRECT3D != 120
#include <d3d11.h>
#endif
// End of Code Modification - Probe GI DX12

namespace ProbeGI { namespace DX11 {

constexpr uint32_t MaxProbeLights = 256; // Code Modification - Probe Light Budget: Shared by selection and buffer allocation.

struct alignas(16) Light
{
    float position[3] = {}; uint32_t type = 0;
    float direction[3] = {0, 0, -1}; float range = 32;
    float color[3] = {1, 1, 1}; float intensity = 1;
    float cosInner = 0.9f, cosOuter = 0.7f;
    uint32_t castsShadow = 1;
    float attenuationBulbSize = 0.0f; // Code Modification - Probe Light Attenuation: Negative selects linear falloff.
};
static_assert(sizeof(Light) == 64, "Light GPU layout changed");

struct SceneBindings
{
    ID3D11ShaderResourceView* tlas = nullptr;
    ID3D11ShaderResourceView* instances = nullptr;
    ID3D11ShaderResourceView* blas = nullptr;
    ID3D11ShaderResourceView* triangles = nullptr;
    ID3D11ShaderResourceView* attributes = nullptr;
    ID3D11ShaderResourceView* materials = nullptr;
    ID3D11ShaderResourceView* materialAtlas = nullptr;
    ID3D11ShaderResourceView* hitMaterialMaps = nullptr; // Code Modification - Probe GI Emission Maps: Optional table of per-material map slices; null keeps uniform emission.
    uint32_t tlasCount = 0, instanceCount = 0, materialTextureSize = 1;
    Vec3 coverageCenter;
    float coverageRadius = 0;
    // This assertion includes residency, pending builds, triangle/instance budgets,
    // alpha textures, excluded geometry, and the entire tested ray segment.
    bool coverageComplete = false;
    bool allowTraceUpdates = true; // Code Modification - Probe GI BVH Continuity: Preserve gather during scene rebuilds.
    bool skyMissAllowed = false;
    // Code Modification - Probe GI Live Sky: An optional HDR source for verified open-sky misses.
    ID3D11ShaderResourceView* skyEnvironment = nullptr;
    float skyEnvironmentScale = 0.0f;
    // End of Code Modification - Probe GI Live Sky
    // Code Modification - Probe GI Wide BVH: Set only when every tree of the snapshot has its four-wide copy.
    bool wideNodes = false;
    float wideNodeRanges[4] = {}; // first wide BLAS node, first wide TLAS node, wide TLAS node count, unused
    // End of Code Modification - Probe GI Wide BVH
};

struct Lighting
{
    const Light* lights = nullptr;
    uint32_t lightCount = 0;
    Vec3 skyUpper, skyLower;
    // Increment for a discontinuity that makes previous radiance invalid, such
    // as a light toggling off or removal of an emitting source.
    uint64_t revision = 0;
    // Increment for continuous motion or gradual changes. Valid samples stay
    // available while the budgeted update converges toward the new lighting.
    uint64_t refreshRevision = 0;
    uint32_t localEpochs[2] = { 1, 1 }; // Code Modification - Probe Local Lighting Groups: One validity token per atlas.
};

struct ViewInputs
{
    // RGBA float: absolute world position in meters, w=1 for a surface.
    ID3D11ShaderResourceView* worldPosition = nullptr;
    // Signed unit world normal in xyz; indirect AO in w, normally 1.
    ID3D11ShaderResourceView* worldNormalAO = nullptr;
    // Linear diffuse reflectance after metalness; not the sRGB base color.
    ID3D11ShaderResourceView* diffuseAlbedo = nullptr;
    uint32_t width = 0, height = 0;
    Vec3 cameraPosition;
    Vec3 updateViewDirection; // Code Modification - Probe Update Priority: Zero preserves the distance-only schedule.
    uint32_t updateBudgetLimit = 0; // Code Modification - Probe GI Performance: Probes updated this frame at most; 0 uses the configured budget.
    float preExposure = 1.0f;
    bool applyAlbedo = false;
    bool surfacePlacement = false; // Code Modification - Probe Surface Placement
    bool probeRelocation = false; // Code Modification - Probe GI Relocation: Move probes out of geometry using their own rays.
    bool probeClassification = false; // Code Modification - Probe GI Classification: Refresh stuck and empty probes only on age turns.
    bool smoothProbeWeights = false; // Code Modification - Probe GI Smooth Weights: About ten overlapping probes instead of trilinear.
    bool probeFireflyClamp = false; // Code Modification - Probe GI Firefly Clamp: Limit single-update spikes within a lighting epoch.
    bool debugVisibleProbes = false; // Code Modification - Probe Demand Debug: Collect marks without changing scheduling.
    bool debugSurfaceAnchors = false; // Code Modification - Surface Radiosity Debug: Capture the actual anchors used by the surface pass.
    bool screenProbeGather = false; // Code Modification - Screen Probe Gather: Use the screen probe layout independently of screen tracing.
    bool surfaceScreenTraces = false; // Code Modification - Screen-Space Probe Gather
    bool adaptiveScreenProbes = false; // Code Modification - Adaptive Screen Probes
    uint32_t screenProbeTilePixels = 6; // Code Modification - Screen Probe Full Resolution Gather: 12 when the gather runs at full resolution.
    bool bounceCoverage = false; // Code Modification - Probe Bounce Coverage: Warm sparse field samples at indirect hits.
    uint32_t surfaceRays = 8; // Code Modification - Surface Ray Budget: Independent from the spherical field samples.
    // Code Modification - Probe GI Surface Stability: Zero values select the original anchors and accumulation.
    uint32_t surfaceAnchorMode = 0;
    float surfaceAnchorSpacing = 0.25f;
    uint32_t surfaceHistoryFrames = 0;
    float surfaceFireflyRatio = 0.0f;
    // End of Code Modification - Probe GI Surface Stability
    // Code Modification - Screen Probe Filtering: 0 keeps the shared world-cell history, 1 fresh probes with spatial filter, 2 adds temporal reprojection.
    uint32_t screenProbeFiltering = 0;
    float screenProbeTemporalFrames = 8.0f;
    // End of Code Modification - Screen Probe Filtering
    float surfaceRayGuiding = 0.0f; // Code Modification - Surface Ray Guiding: Fraction of rays steered by last update's bright directions.
    bool surfaceGuideStratification = false; // Code Modification - Surface Guide Stratification: Low-discrepancy placement inside each guided bin.
    float surfaceSpatialFilter = 0.0f; // Code Modification - Surface Spatial Filter: Weight of accumulated same-plane neighbors.
    bool surfaceGrazingCoverage = false; // Code Modification - Surface Grazing Coverage: Keep projected-grid lighting on surfaces seen at grazing angles.
    bool screenProbeJitter = false; // Code Modification - Screen Probe Jitter: Move screen probes inside their tile from frame to frame.
    bool screenProbeHistorySupport = false; // Code Modification - Screen Probe History Support: Count history frames by surface agreement only.
    bool screenProbeLightSampling = false; // Code Modification - Screen Probe Light Sampling: One local shadow ray per hit (RIS).
    bool screenProbeOwnsSky = false; // Code Modification - Screen Probe Sky: Screen probe rays that leave the scene see the sky.
    bool screenProbeLongHistory = false; // Code Modification - Screen Probe Long History: Up to 96 frames, history clamped to this frame's 3x3 neighbourhood.
    uint32_t screenProbeDebugView = 0; // Code Modification - Screen Probe Debug Views: 0 off, 1 to 9 (see PG_SCREEN_DEBUG_* in the shaders).
    bool screenProbeNearField = false; // Code Modification - Screen Probe Near Field: Short BVH rays, world probe field beyond them.
    bool screenProbeCheckerboard = false; // Code Modification - Screen Probe Checkerboard: Trace half of the probes per frame.
    bool passTiming = false; // Code Modification - Probe GI Pass Timing: Timestamp each pass and log the averages (-gipasslog).
    bool screenProbeDirectional = false; // Code Modification - Screen Probe Directional Lighting: Evaluate each probe with the receiver normal.
    bool screenProbeAtrous = false; // Code Modification - Screen Probe A-Trous Filter: Two edge-aware wavelet passes over the accumulated probes.
    bool surfaceWideUpsample = false; // Code Modification - Surface Wide Upsample: Search a wider tile ring for receivers the nearest tiles cannot support.
    bool gatherSkipCoveredField = false; // Code Modification - Frame Cost Reduction: Skip the field lookup where the screen probes carry the full weight.
    bool gatherProfileBound = false; // Code Modification - Gather Profile Bound: Skip the thin profile search where a per-tile brightness bound proves it changes nothing.
    bool fieldTraceRayGroups = false; // Code Modification - Field Trace Ray Groups: Trace each field probe ray in its own thread.
    // Code Modification - Probe GI Direct Gather Output: The host's RGBA32F gather target (UAV capable). When set, the gather writes into
    // it and the renderer releases its own output, so the host skips the full-resolution copy (r_GIGatherSkipFullResCopy). Null keeps the copy.
    ID3D11Texture2D* gatherOutputTexture = nullptr;
    // End of Code Modification - Probe GI Direct Gather Output
    float worldToClip[16] = {};
};

struct Tuning
{
    float clipmapBlendCells = 1.0f; // Code Modification - Probe Cascade Transition
    bool distanceBlend = false; // Code Modification - Probe Distance Transition
    uint32_t filterMatchedVisibility = 0; // Code Modification - Probe Visibility Outliers: Keep both matched-grid filters selectable.
    float rayBias = 0.005f;
    float normalBias = 0.2f, viewBias = 0.2f;
    float recurrentSaturation = 1.0f; // Code Modification - Probe Bounce Chroma
    float surfaceGather = 0.0f; // Code Modification - Probe Surface Gather
    uint32_t publicationFadeFrames = 0; // Code Modification - Probe Publication Fade
    float farViewBias = 0.0f; // Code Modification - Probe Distant Sampling
    float visibilityFloor = 0.05f, minVariance = 1.0e-5f;
    float feedbackGain = 0.95f, radianceClamp = 64.0f;
    float occlusionExponent = 32.0f, backfaceThreshold = 0.1f;
    float minFrontfaceDistance = 0.01f;
    float spatialFilterStrength = 0.0f;
    float emissionScale = 1.0f;
    uint32_t feedbackCoverage = 0; // Code Modification - Probe GI Surface Stability: 1 renormalizes partial field support at ray hits.
};

struct FrameStats
{
    uint32_t scheduled = 0, completed = 0, unknown = 0, invalid = 0;
    uint32_t visibleScheduled = 0; // Code Modification - Probe Surface Priority
    uint32_t visiblePrioritized = 0; // Code Modification - Probe Surface Priority
    uint32_t visibilityDispatches = 0; // Code Modification - Probe Surface Priority: Cumulative for the current renderer.
    uint64_t primaryRays = 0;
    Statistics field;
};

// A renderer can own shared field buffers while the standalone backend owns its scratch buffers.
using FieldBufferAllocator = ID3D11Buffer* (*)(void*, uint32_t, uint32_t, bool, const void*);
struct FieldResources
{
    ID3D11Buffer* probes;
    ID3D11Buffer* clipmaps;
    ID3D11Buffer* indirection;
    ID3D11Buffer* irradiance;
    ID3D11Buffer* moments;
    ID3D11Buffer* metadata;
};

// Call only on the immediate render context, between passes. Shader bindings
// are restored on return so native dispatches preserve the host's state cache.
// Code Modification - Probe GI Packaged Shaders: Keep the compute backend independent of the engine filesystem.
using ShaderSourceReader = bool (*)(const std::wstring& path, std::vector<char>& source);

// Code Modification - Raw HLSL Effect Flags: the shared CryFX includes (CommonSVOBvh.cfi) may select code with effect
// runtime flags such as "#if %_RT_DEBUG2", which only the effect parser understands. The raw D3DCompile builds of the
// Probe GI, Split Radiance Cascades and Surfel GI passes failed on them (X1500 unexpected token '%'), leaving their trace
// shaders missing. These passes set no effect flags, so every %_RT_ token reads as 0 (the flag's off state), padded with
// spaces to keep line numbers in compile messages.
inline void ClearEffectRuntimeFlags(char* text, size_t size)
{
    for (size_t i = 0; i + 4 < size; ++i)
    {
        if (text[i] != '%' || text[i + 1] != '_' || text[i + 2] != 'R' || text[i + 3] != 'T' || text[i + 4] != '_')
            continue;
        text[i] = '0';
        size_t j = i + 1;
        while (j < size && (text[j] == '_' || (text[j] >= 'A' && text[j] <= 'Z') || (text[j] >= 'a' && text[j] <= 'z') || (text[j] >= '0' && text[j] <= '9')))
            text[j++] = ' ';
        i = j - 1;
    }
}
// End of Code Modification - Raw HLSL Effect Flags

// Code Modification - GI Shader Disk Cache: The first switch to a GI method compiled its compute shaders with full optimization
// on the render thread, freezing the frame for 4 to 38 seconds in every session. Bytecode is kept per expanded source: on disk
// (r_GI_ShaderDiskCache) so a later session loads it, and in a process-wide store (r_GI_ShaderPrewarm, r_GI_AsyncModeSwitch)
// that background compile threads fill for the render thread. With both off the settings stay empty and every backend takes
// its original compile-only path. The key covers the expanded source, the entry, the permutation and the compile options.
struct ShaderBytecodeCacheSettings
{
    std::mutex mutex;
    std::wstring diskDirectory;  // Empty: no disk cache.
    std::wstring shippedDirectory; // Code Modification - GI Shader Shipped Cache: read-only cache distributed with the engine; empty: none.
    bool sharedStore = false;    // Background compiles hand their bytecode to the render thread through this store.
    std::unordered_map<uint64_t, std::vector<char>> shared;
};
inline ShaderBytecodeCacheSettings& ShaderBytecodeCache()
{
    static ShaderBytecodeCacheSettings cache;
    return cache;
}

// Called by the host on the render thread; compile threads only read the settings under the same lock.
inline void ConfigureShaderBytecodeCache(const std::wstring& diskDirectory, bool sharedStore,
    const std::wstring& shippedDirectory = std::wstring()) // Code Modification - GI Shader Shipped Cache
{
    ShaderBytecodeCacheSettings& cache = ShaderBytecodeCache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    cache.diskDirectory = diskDirectory;
    cache.shippedDirectory = shippedDirectory; // Code Modification - GI Shader Shipped Cache
    cache.sharedStore = sharedStore;
    if (!sharedStore)
        cache.shared.clear();
}

inline bool ShaderBytecodeCacheActive()
{
    ShaderBytecodeCacheSettings& cache = ShaderBytecodeCache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    return cache.sharedStore || !cache.diskDirectory.empty() || !cache.shippedDirectory.empty(); // Code Modification - GI Shader Shipped Cache
}

// Code Modification - GI Shader Disk Cache Compiler Key: A different d3dcompiler build can produce different bytecode for the same
// source, so the loaded compiler's file version and size are part of every key. Path and date are left out, so a cache built on
// one PC is valid on any PC with the same compiler (the shipped cache in Engine/Shaders/Cache/GICompute relies on this).
inline const std::wstring& ShaderCompilerIdentity()
{
    static const std::wstring identity = []()
    {
        std::wstring text = L"d3dcompiler";
        HMODULE module = GetModuleHandleW(L"d3dcompiler_47.dll");
        wchar_t path[MAX_PATH] = {};
        WIN32_FILE_ATTRIBUTE_DATA data = {};
        if (module && GetModuleFileNameW(module, path, MAX_PATH) && GetFileAttributesExW(path, GetFileExInfoStandard, &data))
            text += L"|" + std::to_wstring(data.nFileSizeLow);
        // The fixed file info of the version resource, read from the loaded image so no extra library is linked.
        if (HRSRC resource = module ? FindResourceW(module, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(16)) : nullptr)
        {
            const BYTE* begin = static_cast<const BYTE*>(LockResource(LoadResource(module, resource)));
            const DWORD size = SizeofResource(module, resource);
            for (DWORD offset = 0; begin && offset + 16 <= size; offset += 4)
            {
                DWORD words[4];
                std::memcpy(words, begin + offset, sizeof(words));
                if (words[0] == 0xFEEF04BD) // VS_FIXEDFILEINFO signature, followed by the struct version and the file version.
                {
                    text += L"|" + std::to_wstring(words[2]) + L"." + std::to_wstring(words[3]);
                    break;
                }
            }
        }
        return text;
    }();
    return identity;
}
// End of Code Modification - GI Shader Disk Cache Compiler Key
inline uint64_t ShaderBytecodeKey(const void* source, size_t size, const std::string& key, const char* options)
{
    uint64_t hash = 14695981039346656037ull;
    const auto mix = [&hash](const void* data, size_t count)
    {
        for (size_t i = 0; i < count; ++i)
            hash = (hash ^ static_cast<const unsigned char*>(data)[i]) * 1099511628211ull;
    };
    mix(source, size);
    mix(key.data(), key.size());
    mix(options, std::strlen(options));
    mix(ShaderCompilerIdentity().data(), ShaderCompilerIdentity().size() * sizeof(wchar_t)); // Code Modification - GI Shader Disk Cache Compiler Key
    return hash;
}

inline std::wstring ShaderDiskCachePath(const std::wstring& directory, uint64_t key)
{
    wchar_t name[40];
    swprintf_s(name, L"/%016llx.cso", static_cast<unsigned long long>(key));
    return directory + name;
}

// Looks in the process-wide store, then on disk. A disk hit is copied into the store for the other threads.
inline bool FindCachedShaderBytecode(uint64_t key, std::vector<char>& bytecode)
{
    ShaderBytecodeCacheSettings& cache = ShaderBytecodeCache();
    std::wstring directory;
    std::wstring shipped; // Code Modification - GI Shader Shipped Cache
    {
        std::lock_guard<std::mutex> lock(cache.mutex);
        if (cache.sharedStore)
        {
            const auto found = cache.shared.find(key);
            if (found != cache.shared.end())
            {
                bytecode = found->second;
                return true;
            }
        }
        directory = cache.diskDirectory;
        shipped = cache.shippedDirectory; // Code Modification - GI Shader Shipped Cache
    }
    FILE* file = nullptr;
    // Code Modification - GI Shader Shipped Cache: The user cache first, then the read-only cache distributed with the engine.
    if (directory.empty() || _wfopen_s(&file, ShaderDiskCachePath(directory, key).c_str(), L"rb") != 0 || !file)
    {
        file = nullptr;
        if (shipped.empty() || _wfopen_s(&file, ShaderDiskCachePath(shipped, key).c_str(), L"rb") != 0 || !file)
            return false;
    }
    // End of Code Modification - GI Shader Shipped Cache
    fseek(file, 0, SEEK_END);
    const long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    bytecode.resize(size > 0 ? size_t(size) : 0);
    const bool read = size > 0 && fread(bytecode.data(), 1, bytecode.size(), file) == bytecode.size();
    fclose(file);
    if (read)
    {
        std::lock_guard<std::mutex> lock(cache.mutex);
        if (cache.sharedStore)
            cache.shared[key] = bytecode;
    }
    return read;
}

// The disk copy is written to a temporary name and renamed, so a crash mid-write never leaves a truncated entry.
inline void StoreCachedShaderBytecode(uint64_t key, const void* bytecode, size_t size)
{
    ShaderBytecodeCacheSettings& cache = ShaderBytecodeCache();
    std::wstring directory;
    {
        std::lock_guard<std::mutex> lock(cache.mutex);
        if (cache.sharedStore)
            cache.shared[key].assign(static_cast<const char*>(bytecode), static_cast<const char*>(bytecode) + size);
        directory = cache.diskDirectory;
    }
    if (directory.empty())
        return;
    const std::wstring path = ShaderDiskCachePath(directory, key);
    const std::wstring temporary = path + L".tmp" + std::to_wstring(GetCurrentThreadId());
    FILE* file = nullptr;
    if (_wfopen_s(&file, temporary.c_str(), L"wb") != 0 || !file)
        return;
    const bool written = fwrite(bytecode, 1, size, file) == size;
    fclose(file);
    if (!written || !MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
        _wremove(temporary.c_str());
}
// End of Code Modification - GI Shader Disk Cache
// Code Modification - GI Shader Compile Log: Set by the host with -probegistabilitylog; reports every compute shader request
// with its source (thread cache, shared cache, compiled) and duration, so a slow mode switch can be attributed to a shader.
inline void (*&ShaderCompileLog())(const char*)
{
    static void (*log)(const char*) = nullptr;
    return log;
}
// End of Code Modification - GI Shader Compile Log

// Code Modification - GI Shader Prewarm Parallel: One thread compiling a backend's shaders in sequence needed longer than the
// original blocking switch (D3DCompile is single threaded). All prewarm jobs share one pool of cores - 2 below-normal-priority
// threads, so the game and the PC keep two cores and the jobs never oversubscribe the CPU. Shaders run in the order they were
// queued, which lets the host queue the current GI mode first.
struct ShaderCompilePool
{
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::function<void()>> tasks;
    std::vector<std::thread> threads;
    bool stopping = false;
};
inline ShaderCompilePool& CompilePool()
{
    static ShaderCompilePool pool;
    return pool;
}
// False once the pool is stopping: the task is not queued and the caller completes it itself.
inline bool EnqueueShaderCompile(std::function<void()> task)
{
    ShaderCompilePool& pool = CompilePool();
    std::lock_guard<std::mutex> lock(pool.mutex);
    if (pool.stopping)
        return false;
    if (pool.threads.empty())
    {
        const unsigned cores = (std::max)(1u, std::thread::hardware_concurrency());
        const unsigned count = cores > 3 ? cores - 2 : 1;
        for (unsigned i = 0; i < count; ++i)
        {
            pool.threads.emplace_back([&pool]()
            {
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                for (;;)
                {
                    std::function<void()> next;
                    {
                        std::unique_lock<std::mutex> wait(pool.mutex);
                        pool.wake.wait(wait, [&pool]() { return pool.stopping || !pool.tasks.empty(); });
                        if (pool.tasks.empty())
                            return;
                        next = std::move(pool.tasks.front());
                        pool.tasks.pop_front();
                    }
                    next();
                }
            });
        }
    }
    pool.tasks.push_back(std::move(task));
    pool.wake.notify_one();
    return true;
}
// Called at renderer shutdown after the jobs were cancelled: the queued tasks see the cancel flag and return at once.
inline void StopShaderCompilePool()
{
    ShaderCompilePool& pool = CompilePool();
    {
        std::lock_guard<std::mutex> lock(pool.mutex);
        pool.stopping = true;
    }
    pool.wake.notify_all();
    for (std::thread& thread : pool.threads)
        if (thread.joinable())
            thread.join();
    pool.threads.clear();
    // The renderer also releases its resources between levels; the next request starts a new pool.
    std::lock_guard<std::mutex> lock(pool.mutex);
    pool.stopping = false;
}

// Queues every entry on the pool and waits for them; the calling job thread only waits.
inline bool CompileInParallel(size_t count, const std::function<bool(size_t, std::string&)>& compile, const volatile bool* cancel,
    std::string& error)
{
    struct Batch
    {
        std::mutex mutex;
        std::condition_variable done;
        size_t remaining = 0;
        bool failed = false;
        std::string error;
    };
    auto batch = std::make_shared<Batch>();
    batch->remaining = count;
    for (size_t index = 0; index < count; ++index)
    {
        const bool queued = EnqueueShaderCompile([batch, index, &compile, cancel]()
        {
            std::string message;
            bool compiled = true;
            bool skip;
            {
                std::lock_guard<std::mutex> lock(batch->mutex);
                skip = batch->failed || (cancel && *cancel);
            }
            if (!skip)
                compiled = compile(index, message);
            std::lock_guard<std::mutex> lock(batch->mutex);
            if (!compiled && !batch->failed)
            {
                batch->failed = true;
                batch->error = message;
            }
            if (--batch->remaining == 0)
                batch->done.notify_all();
        });
        if (!queued)
        {
            std::lock_guard<std::mutex> lock(batch->mutex);
            batch->failed = true;
            batch->error = "The shader compile pool is shutting down.";
            --batch->remaining;
        }
    }
    // Every queued task holds a reference to compile, so this always waits for all of them; after a cancel they return at once.
    std::unique_lock<std::mutex> lock(batch->mutex);
    batch->done.wait(lock, [&batch]() { return batch->remaining == 0; });
    if (batch->failed)
        error = batch->error;
    return batch->remaining == 0 && !batch->failed && !(cancel && *cancel);
}
// End of Code Modification - GI Shader Prewarm Parallel

// Code Modification - GI Shader Prewarm: Compiles every compute shader of this backend into the bytecode cache without a device.
// Safe on a worker thread; cancel is polled between shaders.
// Code Modification - GI Shader Prewarm Sets: The surface tracing shaders take longer than the whole Volumetric set, so each
// method waits only for the shaders it creates.
enum EPrewarmShaderSet : unsigned { PrewarmFieldShaders = 1, PrewarmSurfaceShaders = 2, PrewarmScreenTraceShaders = 4,
    PrewarmWideBvhTraceShaders = 8 }; // Code Modification - Probe GI Wide BVH: also the wide variant of the selected trace shaders
// End of Code Modification - GI Shader Prewarm Sets
bool PrewarmShaders(const wchar_t* shaderDirectory, const wchar_t* bvhIncludeDirectory, bool secondaryLocalHistory,
                    ShaderSourceReader sourceReader, const volatile bool* cancel, std::string& error,
                    unsigned shaderSets); // Code Modification - GI Shader Prewarm Sets
// End of Code Modification - GI Shader Prewarm

class Renderer
{
public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context,
                    const Config& config, const wchar_t* shaderDirectory,
                    const wchar_t* bvhIncludeDirectory, std::string& error,
                    FieldBufferAllocator fieldAllocator = nullptr, void* allocatorContext = nullptr,
                    ShaderSourceReader sourceReader = nullptr); // Code Modification - Probe GI Packaged Shaders
    void Shutdown();
    bool Render(const SceneBindings& scene, const Lighting& lighting,
                const ViewInputs& view, uint64_t frame, std::string& error);
    void InvalidateLighting();
    void ResetPlacement(); // Code Modification - Probe Surface Placement
    void MarkLightingDirty();
    void InvalidateGeometry(const Bounds& changed, float influenceDistance);
    void InvalidateAllGeometry();
    void RefreshGeometry(const Bounds& changed, float influenceDistance);
    ID3D11ShaderResourceView* GetOutputSRV() const;
    ID3D11Texture2D* GetOutputTexture() const;
    bool WroteGatherOutputTexture() const; // Code Modification - Probe GI Direct Gather Output: The last Render wrote ViewInputs::gatherOutputTexture.
    ID3D11Buffer* GetSurfaceDebugSamples() const; // Code Modification - Surface Radiosity Debug
    const FrameStats& GetFrameStats() const;
    const Config& GetConfig() const;
    const Snapshot& GetProbeSnapshot() const;
    bool GetProbeDebugInfo(uint32_t index, uint64_t& lastCompletion, uint8_t& backfaceRatio) const; // Code Modification - Probe GI Sphere Debug
    const std::vector<uint32_t>* GetVisibleProbeMask() const; // Code Modification - Probe Demand Debug
    Tuning& GetTuning();
    FieldResources GetFieldResources() const;
private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

}}
