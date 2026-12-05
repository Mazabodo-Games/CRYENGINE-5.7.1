// Included by the DX11 host with the renderer and auxiliary geometry declarations.

namespace ProbeGIHost
{
// Code Modification - Probe GI Debug: Read the published irradiance atlas only while the visualization is selected.
bool PrepareDebugReadback(ID3D11Device& device, ID3D11Buffer& source, Microsoft::WRL::ComPtr<ID3D11Buffer>& staging)
{
    if (staging)
        return true;

    D3D11_BUFFER_DESC desc;
    source.GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    desc.StructureByteStride = 0;
    return SUCCEEDED(device.CreateBuffer(&desc, nullptr, staging.GetAddressOf()));
}

uint8 DisplayProbeChannel(float linear)
{
    const float value = std::isfinite(linear) ? max(linear, 0.0f) : 0.0f;
    return uint8(255.0f * sqrtf(value / (1.0f + value)));
}

// Code Modification - Surface Radiosity Debug: Shade the same positions used by the radiosity cache.
void DrawSurfaceAnchors(SProbeGIHostState::SurfaceDebug& debug, ID3D11Buffer& source,
    ID3D11Device& device, ID3D11DeviceContext& context, int frame, bool cubes,
    const CCamera& camera, IRenderAuxGeom& auxGeom)
{
    using Sample = SProbeGIHostState::SurfaceDebug::Sample;
    static_assert(sizeof(Sample) == 8 * sizeof(float), "Match the surface debug shader buffer");
    if (debug.pending)
    {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const HRESULT result = context.Map(debug.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
        if (SUCCEEDED(result))
        {
            D3D11_BUFFER_DESC desc;
            debug.staging->GetDesc(&desc);
            debug.samples.clear();
            const auto* samples = static_cast<const Sample*>(mapped.pData);
            for (size_t i = 0; i < desc.ByteWidth / sizeof(Sample); ++i)
            {
                if (samples[i].positionConfidence.w > 0.0f)
                    debug.samples.push_back(samples[i]);
            }
            context.Unmap(debug.staging.Get(), 0);
        }
        if (result != DXGI_ERROR_WAS_STILL_DRAWING)
            debug.pending = false;
    }
    if (!debug.pending && frame >= debug.nextFrame && PrepareDebugReadback(device, source, debug.staging))
    {
        context.CopyResource(debug.staging.Get(), &source);
        debug.pending = true;
        debug.nextFrame = frame + 6;
    }

    CRenderAuxGeomRenderFlagsRestore restore(&auxGeom);
    SAuxGeomRenderFlags flags(e_Def3DPublicRenderflags);
    flags.SetDepthWriteFlag(e_DepthWriteOff);
    auxGeom.SetRenderFlags(flags);
    for (const Sample& sample : debug.samples)
    {
        const Vec3 center(sample.positionConfidence.x, sample.positionConfidence.y, sample.positionConfidence.z);
        // Code Modification - Surface Radiosity Debug: Keep first-person geometry from obscuring the overlay.
        const float radius = min(0.022f, (center - camera.GetPosition()).GetLength() * 0.004f);
        if (radius <= 0.0f)
            continue;
        if (!camera.IsSphereVisible_F(Sphere(center, radius)))
            continue;
        const ColorB color(DisplayProbeChannel(sample.radiance.x), DisplayProbeChannel(sample.radiance.y), DisplayProbeChannel(sample.radiance.z));
        if (cubes)
        {
            const Vec3 halfExtent(radius * 0.577350269f);
            auxGeom.DrawAABB(AABB(center - halfExtent, center + halfExtent), true, color, eBBD_Faceted);
        }
        else
            auxGeom.DrawSphere(center, radius, color, true);
    }
}
// End of Code Modification - Surface Radiosity Debug

// Code Modification - Probe GI Debug Shape: Evaluate irradiance with the same directions as each mesh's normals.
void UpdateDebugMesh(SProbeGIHostState::IrradianceDebug& debug, const Vec4* irradiance, uint32 resolution, uint32 localEpoch, uint32 secondaryEpoch)
{
    constexpr float a = 0.5257311121f;
    constexpr float b = 0.8506508084f;
    static const Vec3 directions[] = {
        Vec3(-a,b,0), Vec3(a,b,0), Vec3(-a,-b,0), Vec3(a,-b,0),
        Vec3(0,-a,b), Vec3(0,a,b), Vec3(0,-a,-b), Vec3(0,a,-b),
        Vec3(b,0,-a), Vec3(b,0,a), Vec3(-b,0,-a), Vec3(-b,0,a)
    };
    static const uint8 faces[] = {
        0,11,5, 0,5,1, 0,1,7, 0,7,10, 0,10,11,
        1,5,9, 5,11,4, 11,10,2, 10,7,6, 7,1,8,
        3,9,4, 3,4,2, 3,2,6, 3,6,8, 3,8,9,
        4,9,5, 2,4,11, 6,2,10, 8,6,7, 9,8,1
    };
    constexpr float corner = 0.577350269f;
    static const Vec3 cubeCorners[] = {
        Vec3(-corner,-corner,-corner), Vec3(corner,-corner,-corner),
        Vec3(corner,corner,-corner), Vec3(-corner,corner,-corner),
        Vec3(-corner,-corner,corner), Vec3(corner,-corner,corner),
        Vec3(corner,corner,corner), Vec3(-corner,corner,corner)
    };
    static const Vec3 cubeNormals[] = {
        Vec3(0,0,-1), Vec3(0,0,1), Vec3(0,-1,0), Vec3(1,0,0), Vec3(0,1,0), Vec3(-1,0,0)
    };
    static const uint8 cubeFaces[] = {
        0,2,1, 0,3,2, 4,5,6, 4,6,7, 0,1,5, 0,5,4,
        1,2,6, 1,6,5, 2,3,7, 2,7,6, 3,0,4, 3,4,7
    };
    const Vec3* const normals = debug.cubes ? cubeNormals : directions;
    const Vec3* const positions = debug.cubes ? cubeCorners : directions;
    const uint8* const triangles = debug.cubes ? cubeFaces : faces;
    const size_t normalCount = debug.cubes ? CRY_ARRAY_COUNT(cubeNormals) : CRY_ARRAY_COUNT(directions);
    const size_t vertexCount = debug.cubes ? CRY_ARRAY_COUNT(cubeFaces) : CRY_ARRAY_COUNT(faces);
    uint32 texels[CRY_ARRAY_COUNT(directions)];
    for (size_t index = 0; index < normalCount; ++index)
    {
        const Vec3& direction = normals[index];
        const auto uv = ProbeGI::EqualAreaUVFromDirection({direction.x, direction.y, direction.z});
        texels[index] = min(uint32(uv.x * resolution), resolution - 1)
            + resolution * min(uint32(uv.y * resolution), resolution - 1);
    }

    debug.vertices.clear();
    debug.colors.clear();
    for (size_t index = 0; index < debug.probes.size(); ++index)
    {
        const auto& probe = debug.probes[index];
        if (!(probe.flags & ProbeGI::Valid) || (debug.clipmap >= 0 && int(probe.clipmap) != debug.clipmap))
            continue;
        // Code Modification - Probe Demand Debug: Draw only probes in the marked interpolation neighborhoods.
        if (debug.visibleOnly && (index / 32 >= debug.visibleMask.size() ||
            (debug.visibleMask[index / 32] & (1u << (index % 32))) == 0))
            continue;
        // End of Code Modification - Probe Demand Debug

        const Vec3 center(probe.position[0], probe.position[1], probe.position[2]);
        const float radius = min(probe.cellSize * 0.09f, 0.22f);
        const Vec4* tile = irradiance + index * resolution * resolution;
        for (size_t indexInMesh = 0; indexInMesh < vertexCount; ++indexInMesh)
        {
            const size_t vertex = triangles[indexInMesh];
            const uint32 texel = texels[debug.cubes ? indexInMesh / 6 : vertex];
            auto value = tile[texel];
            // Code Modification - Probe Local Lighting History: Show the same current local contribution as the gather.
            if (localEpoch)
            {
                const Vec4& local = tile[debug.probes.size() * resolution * resolution + texel];
                if (local.w == float(localEpoch))
                    value += local;
            }
            // Code Modification - Probe Local Lighting Groups: Display secondary energy only for its own valid epoch.
            if (secondaryEpoch)
            {
                const Vec4& local = tile[2 * debug.probes.size() * resolution * resolution + texel];
                if (local.w == float(secondaryEpoch))
                    value += local;
            }
            // End of Code Modification - Probe Local Lighting Groups
            // End of Code Modification - Probe Local Lighting History
            debug.vertices.push_back(center + positions[vertex] * radius);
            debug.colors.emplace_back(DisplayProbeChannel(value.x), DisplayProbeChannel(value.y), DisplayProbeChannel(value.z));
        }
    }
}
// End of Code Modification - Probe GI Debug Shape

void DrawProbeIrradiance(SProbeGIHostState::IrradianceDebug& debug, const ProbeGI::DX11::Renderer& renderer,
    ID3D11Device& device, ID3D11DeviceContext& context, int frame, int clipmap, uint32 localEpoch, uint32 secondaryEpoch,
    bool cubes, bool visibleOnly, IRenderAuxGeom& auxGeom) // Code Modification - Probe Demand Debug
{
    // Code Modification - Probe Demand Debug: Keep the filtered overlay synchronized with recentering.
    const auto& snapshot = renderer.GetProbeSnapshot();
    if (debug.clipmap != clipmap || debug.visibleOnly != visibleOnly ||
        (visibleOnly && debug.layoutRevision != snapshot.layoutRevision))
    {
        debug = {};
        debug.clipmap = clipmap;
        debug.visibleOnly = visibleOnly;
        debug.layoutRevision = snapshot.layoutRevision;
    }
    // End of Code Modification - Probe Demand Debug
    // Code Modification - Probe GI Debug Shape: Reuse any pending readback and discard the old visual geometry.
    if (debug.cubes != cubes)
    {
        debug.cubes = cubes;
        debug.vertices.clear();
        debug.colors.clear();
        debug.nextFrame = 0;
    }
    // End of Code Modification - Probe GI Debug Shape

    if (debug.pending)
    {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const HRESULT result = context.Map(debug.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
        if (SUCCEEDED(result))
        {
            UpdateDebugMesh(debug, static_cast<const Vec4*>(mapped.pData), renderer.GetConfig().irradianceResolution, localEpoch, secondaryEpoch);
            context.Unmap(debug.staging.Get(), 0);
            debug.pending = false;
        }
        else if (result != DXGI_ERROR_WAS_STILL_DRAWING)
            debug.pending = false;
    }

    auto* irradiance = renderer.GetFieldResources().irradiance;
    // Code Modification - Probe Demand Debug: Capture marks alongside the probe layout and discard overlays with stale marks.
    const auto* visibleMask = visibleOnly ? renderer.GetVisibleProbeMask() : nullptr;
    if (visibleOnly && !visibleMask)
    {
        debug.vertices.clear();
        debug.colors.clear();
        debug.nextFrame = frame;
        return;
    }
    // End of Code Modification - Probe Demand Debug
    if (!debug.pending && frame >= debug.nextFrame && irradiance && PrepareDebugReadback(device, *irradiance, debug.staging))
    {
        debug.probes = snapshot.probes; // Code Modification - Probe Demand Debug
        if (visibleMask) debug.visibleMask = *visibleMask; // Code Modification - Probe Demand Debug
        context.CopyResource(debug.staging.Get(), irradiance);
        debug.pending = true;
        debug.nextFrame = frame + 12;
    }

    if (!debug.vertices.empty())
    {
        CRenderAuxGeomRenderFlagsRestore restore(&auxGeom);
        SAuxGeomRenderFlags flags(e_Def3DPublicRenderflags);
        flags.SetDepthWriteFlag(e_DepthWriteOff);
        auxGeom.SetRenderFlags(flags);
        auxGeom.DrawTriangles(debug.vertices.data(), uint32(debug.vertices.size()), debug.colors.data());
    }
}
// End of Code Modification - Probe GI Debug
}
