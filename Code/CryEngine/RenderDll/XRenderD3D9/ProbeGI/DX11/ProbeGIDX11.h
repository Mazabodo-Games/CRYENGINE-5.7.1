#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "../ProbeGI.h"
#include <memory>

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
    float preExposure = 1.0f;
    bool applyAlbedo = false;
    bool surfacePlacement = false; // Code Modification - Probe Surface Placement
    bool debugVisibleProbes = false; // Code Modification - Probe Demand Debug: Collect marks without changing scheduling.
    bool debugSurfaceAnchors = false; // Code Modification - Surface Radiosity Debug: Capture the actual anchors used by the surface pass.
    bool screenProbeGather = false; // Code Modification - Screen Probe Gather: Use the screen probe layout independently of screen tracing.
    bool surfaceScreenTraces = false; // Code Modification - Screen-Space Probe Gather
    bool adaptiveScreenProbes = false; // Code Modification - Adaptive Screen Probes
    bool bounceCoverage = false; // Code Modification - Probe Bounce Coverage: Warm sparse field samples at indirect hits.
    uint32_t surfaceRays = 8; // Code Modification - Surface Ray Budget: Independent from the spherical field samples.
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
    ID3D11Buffer* GetSurfaceDebugSamples() const; // Code Modification - Surface Radiosity Debug
    const FrameStats& GetFrameStats() const;
    const Config& GetConfig() const;
    const Snapshot& GetProbeSnapshot() const;
    const std::vector<uint32_t>* GetVisibleProbeMask() const; // Code Modification - Probe Demand Debug
    Tuning& GetTuning();
    FieldResources GetFieldResources() const;
private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

}}
