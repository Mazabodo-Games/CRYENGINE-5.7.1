// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Surfel GI: Renderer-side state of the surfel cache (diffuse GI integration mode 5).
#pragma once

#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)
#include "../SurfelGI/SurfelGIDX11.h"

struct SSurfelGIHostState
{
    explicit SSurfelGIHostState(CGraphicsPipeline* pipeline) : pipeline(pipeline), prepare(pipeline), compose(pipeline) {}
    CGraphicsPipeline* pipeline; // The fullscreen passes belong to this pipeline; another one recreates the state.
    std::unique_ptr<SurfelGI::DX11::Renderer> renderer;
    // Code Modification - Surfel Reflection Field: per-cell irradiance summary, owned here so the ray-traced
    // reflection pass can bind it; the renderer writes it through views of the same buffer.
    std::unique_ptr<CGpuBuffer> cellLight;
    // End of Code Modification - Surfel Reflection Field
    SurfelGI::DX11::Layout layout;
    CSvoFullscreenPass prepare, compose;
    _smart_ptr<CTexture> position, normal, albedo, gather, output;
    // Optional temporal resolve (e_ti_ProbeGI_TemporalResolve), allocated only while requested.
    struct TemporalHistory
    {
        explicit TemporalHistory(CGraphicsPipeline* pipeline) : pass(pipeline) {}
        _smart_ptr<CTexture> radiance[2], geometry[2];
        CSvoFullscreenPass pass;
        Matrix44A previousViewProjection = Matrix44A(IDENTITY);
        int index = 0, frame = -1;
    };
    std::unique_ptr<TemporalHistory> temporal;
    const CRenderView* outputView = nullptr;
    int outputFrame = -1;
    uint64 materialSignature = 0;
    int lastStatisticsFrame = 0;
    int resetRequest = 0;
    bool dispatched = false;
    std::string lastError;
};
#endif
// End of Code Modification - Surfel GI
