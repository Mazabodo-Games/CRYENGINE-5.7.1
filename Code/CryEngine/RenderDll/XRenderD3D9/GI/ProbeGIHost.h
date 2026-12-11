// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)
#include "../ProbeGI/DX11/ProbeGIDX11.h"
#include "../SplitRadianceCascades/SRCRenderer.h" // Code Modification - Split Radiance Cascades Hook
#include "../ProbeGI/ProbeGILighting.h"
#include <map>
#include <wrl/client.h>

struct SProbeGIHostState
{
    struct Instance
    {
        ProbeGI::Bounds bounds;
        uint64 signature = 0;
        _smart_ptr<I3DEngine::SSvoBvhMeshData> meshPayload;
    };
    // Code Modification - Probe GI Debug: Allocate asynchronous capture state only for the irradiance overlay.
    struct IrradianceDebug
    {
        Microsoft::WRL::ComPtr<ID3D11Buffer> staging;
        std::vector<ProbeGI::ProbeDesc> probes;
        std::vector<uint32> visibleMask; // Code Modification - Probe Demand Debug: Keep marks paired with the readback snapshot.
        std::vector<Vec3> vertices;
        std::vector<ColorB> colors;
        int clipmap = -1;
        int nextFrame = 0;
        bool pending = false;
        bool cubes = false; // Code Modification - Probe GI Debug Shape: Detect a change to the overlay mesh.
        bool visibleOnly = false; // Code Modification - Probe Demand Debug
        bool detailed = false; // Code Modification - Probe GI Sphere Debug: View 4 draws subdivided spheres at 15 % of the spacing.
        CCamera cullCamera; // Code Modification - Probe GI Sphere Debug: View 4 builds spheres only inside this view.
        uint64 layoutRevision = 0; // Code Modification - Probe Demand Debug: Drop marks when a slot changes cells.
    };
    std::unique_ptr<IrradianceDebug> irradianceDebug;
    // End of Code Modification - Probe GI Debug

    // Code Modification - Surface Radiosity Debug: Read anchor positions without stalling the main view.
    struct SurfaceDebug
    {
        struct Sample { Vec4 positionConfidence; Vec4 radiance; };
        Microsoft::WRL::ComPtr<ID3D11Buffer> staging;
        std::vector<Sample> samples;
        int nextFrame = 0;
        bool pending = false;
    };
    std::unique_ptr<SurfaceDebug> surfaceDebug;
    // End of Code Modification - Surface Radiosity Debug

    using FieldBuffers = std::vector<std::unique_ptr<CGpuBuffer>>;
    FieldBuffers fieldBuffers;
    // Code Modification - SRC Reflection Field: engine buffer behind the split cascades bounce cache, bound by the RT
    // reflection passes. Declared before splitCascades so the renderer's views are released first.
    std::unique_ptr<CGpuBuffer> srcBounceCache;
    // End of Code Modification - SRC Reflection Field
    std::unique_ptr<ProbeGI::DX11::Renderer> renderer;
    std::unique_ptr<SplitRadianceCascades::Renderer> splitCascades; // Code Modification - Split Radiance Cascades Hook: Created only while method 3 is selected.
    _smart_ptr<CTexture> position, normal, albedo, copied, output;
    _smart_ptr<CTexture> copiedHalf; // Code Modification - Probe GI Half Gather Output: RGBA16F gather target, only while r_GIGatherHalfOutput is on.
    // Code Modification - Probe GI Temporal Resolve: History belongs to the producing view and lighting configuration.
    struct TemporalHistory
    {
        explicit TemporalHistory(CGraphicsPipeline* pipeline) : pass(pipeline), composePass(pipeline) {}
        _smart_ptr<CTexture> radiance[2], geometry[2];
        CSvoFullscreenPass pass;
        CSvoFullscreenPass composePass; // Code Modification - Probe GI Compose In Temporal: own PSO, so toggling never rebuilds the original pass
        Matrix44A previousViewProjection = Matrix44A(IDENTITY);
        uint64 revision = 0;
        uint32 epochs[2] = {};
        int index = 0, frame = -1;
        bool surface = false, screen = false, screenTraces = false;
    };
    std::unique_ptr<TemporalHistory> temporal;
    // End of Code Modification - Probe GI Temporal Resolve
    std::map<uint64, Instance> instances;
    const CRenderView* outputView = nullptr;
    int outputFrame = -1;
    int debugLighting = 0; // Code Modification - Probe GI Debug Lighting: Invalidate cached lighting after switching sources.
    ProbeGI::LightingTracker lightTracker;
    // Code Modification - Probe Local Lighting History: Classify local changes independently of sun and sky.
    // Code Modification - Probe Local Lighting Groups: Keep surviving lights in their original group.
    ProbeGI::LightingTracker localLightTrackers[2];
    uint32 localLightEpochs[2] = { 1, 1 };
    std::map<uint64, uint32> localLightGroups;
    // End of Code Modification - Probe Local Lighting Groups
    // End of Code Modification - Probe Local Lighting History
    uint64 materialSignature = 0, revision = 1, refreshRevision = 1;
    uint64 configSignature = 0;
    uint32 instanceGeneration = 0, geometryGeneration = 0;
    bool dispatched = false;
    bool liveSkyBound = false; // Code Modification - Probe GI Live Sky: Reset history when the source changes.
    bool emissionMaps = false; // Code Modification - Probe GI Emission Maps: Reset history when masking changes.
    bool surfacePlacement = false; // Code Modification - Probe Surface Placement
    bool probeRelocation = false; // Code Modification - Probe GI Relocation
    std::string lastError;
};
#endif
