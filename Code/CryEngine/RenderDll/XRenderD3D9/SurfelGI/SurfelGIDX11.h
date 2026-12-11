// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Surfel GI: Native compute backend of the persistent surfel cache (diffuse GI integration mode 5).
// The file is included once by SurfelGIHost.inl inside the renderer translation unit, so it needs no build
// system entry. It reuses the Probe GI scene, light and shader-source contracts without changing them.
#pragma once

#include "../ProbeGI/DX11/ProbeGIDX11.h"
#include <memory>
#include <string>

namespace SurfelGI { namespace DX11 {

constexpr uint32_t MaxCascades = 8;
constexpr uint32_t GridResolution = 32; // Must match SG_GRID_RES in SurfelGIShared.hlsli.

// Layout of the persistent GPU resources. Changing any value recreates the cache.
struct Layout
{
    uint32_t capacity = 131072;
    uint32_t updateCapacity = 4096;
    uint32_t cascadeCount = 6;
    float cellSize = 0.5f;
};

// Per-frame controls; none of them invalidates the cache.
struct Settings
{
    uint32_t raysPerSurfel = 8;
    uint32_t historyFrames = 64;
    uint32_t maxLife = 1200;
    uint32_t unseenFrames = 120;
    float coverageTarget = 0.5f;
    float maxCoverage = 2.5f;
    float pixelRadius = 12.0f;
    float minRadius = 0.04f;
    float recycleOccupancy = 0.8f;
    uint32_t inViewInterval = 2; // Frames between refreshes of a visible surfel (1 every frame).
    bool exactHitLookup = false; // Ray hits scan their cell's surfels instead of reading the per-cell summary (slower).
    float raySpawnRate = 0.125f; // Share of updates that may place a surfel at an unsupported ray hit; 0 off.
    float feedbackGain = 0.95f;
    float traceDistance = 32.0f;
    float rayBias = 0.005f;
    float emissionScale = 0.1f;
    float radianceClamp = 64.0f;
    bool multiBounce = true;
    bool emissionMaps = false;
    bool adaptiveRays = true;    // More rays for young or noisy surfels, fewer for converged ones.
    bool pathGuiding = true;     // Per-surfel learned directional sampling.
    bool sharedAverageEstimator = false; // Estimator variant: neighbour sharing, long warm-up, running average.
    float filterStrength = 1.0f; // Edge-aware cleanup of the gather; 0 skips the pass.
    float visibilityBias = 0.02f; // Meters added to the depth-moment test to avoid self-occlusion.
    uint32_t debug = 0;
    // Code Modification - Surfel GI Performance Level 4: The default of 3 a-trous passes (steps 1, 2, 4) is the original filter;
    // 2 runs steps 1 and 4 only. The optional marker lets the host time each group of passes (-gipasslog); null records nothing.
    uint32_t filterPasses = 3;
    // Surfel lifetime, cell lists, tracing and integration run on one frame in maintenanceInterval (1 = every frame, the
    // original path); the frames between only reconstruct and filter from the cached surfels. The trace is latency bound,
    // so fewer rays or updates barely change its cost; skipping it on alternate frames does.
    uint32_t maintenanceInterval = 1;
    void (*passMarker)(const char* name) = nullptr;
    // End of Code Modification - Surfel GI Performance Level 4
};

struct ViewInputs
{
    ID3D11ShaderResourceView* worldPosition = nullptr; // xyz world position, w > 0 for a surface.
    ID3D11ShaderResourceView* worldNormalAO = nullptr; // xyz world normal, w indirect occlusion.
    uint32_t width = 0, height = 0;
    ProbeGI::Vec3 cameraPosition;
    float pixelAngle = 0.002f; // Angle covered by one gather pixel, in radians.
    float preExposure = 1.0f;
    float worldToClip[16] = {}; // Camera of the inputs, row-vector convention as in Probe GI; finds surfels left floating.
};

// GPU counters read back a few frames late; zero until the first readback completes.
struct Statistics
{
    uint32_t free = 0, alive = 0, updates = 0, refs = 0, spawned = 0, recycled = 0, droppedRefs = 0;
    uint64_t frame = 0;
};

class Renderer
{
public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context, const Layout& layout,
                    const wchar_t* shaderDirectory, const wchar_t* bvhIncludeDirectory,
                    ProbeGI::DX11::ShaderSourceReader sourceReader, std::string& error);
    // Call only on the immediate render context, between passes; native bindings are cleared on return.
    bool Render(const ProbeGI::DX11::SceneBindings& scene, const ProbeGI::DX11::Lighting& lighting,
                const ViewInputs& view, const Settings& settings, std::string& error);
    void Reset(); // Discards every surfel on the next frame.
    ID3D11Texture2D* GetOutputTexture() const;
    const Statistics& GetStatistics() const;
    // Code Modification - Surfel Reflection Field: ray-traced reflection hits read the per-cell irradiance summary.
    // The host owns that buffer through the engine's buffer wrapper so the reflection pass can bind it; the renderer
    // only creates its views. Call once after Initialize, before the first Render.
    bool UseCellLightBuffer(ID3D11Buffer* buffer, std::string& error);
    // Grid placement of the last Render: the cascades are centred on this camera position.
    struct ReflectionGrid
    {
        float camera[3] = {};
        float cellSize = 0.0f;
        uint32_t cascadeCount = 0;
    };
    bool GetReflectionGrid(ReflectionGrid& grid) const; // False until a frame has built the summary.
    // End of Code Modification - Surfel Reflection Field
private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

}}
// End of Code Modification - Surfel GI
