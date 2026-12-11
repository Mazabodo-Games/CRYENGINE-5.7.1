// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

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

// Code Modification - Probe GI Sphere Debug: The 12-vertex icosahedron reads as a faceted dot. Two subdivisions of it projected
// onto the sphere (320 triangles) keep a round outline even when a probe fills a large part of the screen.
// Returns the unit vertices of every triangle in order.
const std::vector<Vec3>& DebugSphereTriangles()
{
    static const std::vector<Vec3> triangles = []()
    {
        constexpr float a = 0.5257311121f;
        constexpr float b = 0.8506508084f;
        const Vec3 corners[] = {
            Vec3(-a,b,0), Vec3(a,b,0), Vec3(-a,-b,0), Vec3(a,-b,0),
            Vec3(0,-a,b), Vec3(0,a,b), Vec3(0,-a,-b), Vec3(0,a,-b),
            Vec3(b,0,-a), Vec3(b,0,a), Vec3(-b,0,-a), Vec3(-b,0,a)
        };
        const uint8 faces[] = {
            0,11,5, 0,5,1, 0,1,7, 0,7,10, 0,10,11,
            1,5,9, 5,11,4, 11,10,2, 10,7,6, 7,1,8,
            3,9,4, 3,4,2, 3,2,6, 3,6,8, 3,8,9,
            4,9,5, 2,4,11, 6,2,10, 8,6,7, 9,8,1
        };
        std::vector<Vec3> result;
        for (size_t face = 0; face < CRY_ARRAY_COUNT(faces); ++face)
            result.push_back(corners[faces[face]]);
        for (int level = 0; level < 2; ++level)
        {
            std::vector<Vec3> finer;
            finer.reserve(result.size() * 4);
            for (size_t vertex = 0; vertex < result.size(); vertex += 3)
            {
                const Vec3 p0 = result[vertex], p1 = result[vertex + 1], p2 = result[vertex + 2];
                const Vec3 m01 = (p0 + p1).GetNormalized(), m12 = (p1 + p2).GetNormalized(), m20 = (p2 + p0).GetNormalized();
                const Vec3 split[] = { p0, m01, m20, m01, p1, m12, m20, m12, p2, m01, m12, m20 };
                finer.insert(finer.end(), split, split + CRY_ARRAY_COUNT(split));
            }
            result.swap(finer);
        }
        return result;
    }();
    return triangles;
}

uint32 DebugAtlasTexel(const Vec3& direction, uint32 resolution)
{
    const auto uv = ProbeGI::EqualAreaUVFromDirection({direction.x, direction.y, direction.z});
    return min(uint32(uv.x * resolution), resolution - 1) + resolution * min(uint32(uv.y * resolution), resolution - 1);
}

// Continuous green -> yellow -> red ramp for 0..1.
Vec3 DebugRampGreenRed(float t)
{
    t = clamp_tpl(t, 0.0f, 1.0f);
    return t < 0.5f ? Vec3(0.2f + 1.6f * t, 0.86f, 0.25f * (1.0f - 2.0f * t)) : Vec3(1.0f, 0.86f * (2.0f - 2.0f * t), 0.0f);
}

// Continuous blue -> cyan -> green -> yellow -> red ramp for 0..1, used where the value has no good or bad end.
Vec3 DebugRampSpectrum(float t)
{
    t = clamp_tpl(t, 0.0f, 1.0f);
    const Vec3 keys[] = { Vec3(0.15f, 0.25f, 1.0f), Vec3(0.0f, 0.85f, 1.0f), Vec3(0.2f, 0.9f, 0.3f), Vec3(1.0f, 0.86f, 0.0f), Vec3(1.0f, 0.15f, 0.1f) };
    const float x = t * 4.0f;
    const int i = min(int(x), 3);
    return keys[i] + (keys[i + 1] - keys[i]) * (x - float(i));
}

// e_ti_ProbeGI_DebugProbes 1 with the Volumetric method: one sphere (15 % of the probe spacing) per probe at its actual,
// relocated position. The list is published to the 3D engine, which draws the spheres as real geometry in the next
// frame's main view (see RenderProbeGIDebugSpheres): they are depth tested, receive the deferred lighting, the GI and the
// reflections, and cast no shadow. e_ti_ProbeGI_DebugProbeView picks the colouring:
//   0 white matte material (albedo 0.75, specular 0.12, glossiness 0.15); e_ti_ProbeGI_DebugProbeMirror 1 makes it a mirror.
//   1 relocation offset as a share of the 0.44-cell maximum, green (centered) to red (maximum), with a line from the
//     cell center; stuck or inactive probes are dark gray.
//   2 distance from the camera, blue (near) to red (24 probe spacings or more).
//   3 share of the probe's rays that hit back faces, green (none) to red (all); gray when not traced yet. Above about
//     a quarter the probe counts as inside geometry.
//   5 state: green active, yellow refreshed with low priority (classified inactive), red stuck in geometry (no light),
//     orange-green while waiting for a re-trace; gray not traced yet.
//   6 age since the last completed trace, green (this frame) to red (300 frames or more); gray never traced.
// Views 1-6 are emitted unlit over a black albedo, so the colours read the same in any light. View 4 (stored irradiance)
// reads the atlas back and is drawn by DrawProbeIrradiance. With nearestCascade only the finest cascade is listed.
void DrawProbeSpheres(const ProbeGI::DX11::Renderer& renderer, int view, int clipmap, bool nearestCascade, const CCamera& camera,
    I3DEngine::SProbeGIDebugSpheres& published, int frameId, IRenderAuxGeom& auxGeom)
{
    const auto& snapshot = renderer.GetProbeSnapshot();
    const Vec3 cameraPosition = camera.GetPosition();
    std::vector<Vec4> spheres;
    std::vector<ColorB> colors;
    spheres.reserve(1024);
    colors.reserve(1024);

    CRenderAuxGeomRenderFlagsRestore restore(&auxGeom);
    SAuxGeomRenderFlags flags(e_Def3DPublicRenderflags);
    flags.SetDepthTestFlag(e_DepthTestOn);
    flags.SetDepthWriteFlag(e_DepthWriteOn);
    auxGeom.SetRenderFlags(flags);
    if (clipmap < 0 && nearestCascade)
        clipmap = 0;
    for (uint32 index = 0; index < uint32(snapshot.probes.size()); ++index)
    {
        const auto& probe = snapshot.probes[index];
        if (!(probe.flags & ProbeGI::Allocated) || (clipmap >= 0 && int(probe.clipmap) != clipmap))
            continue;
        const Vec3 center(probe.position[0], probe.position[1], probe.position[2]);
        const float radius = probe.cellSize * 0.15f;
        // The 3D engine culls against its own camera; culling here keeps the published list short.
        if (!camera.IsSphereVisible_F(Sphere(center, radius)))
            continue;

        const bool valid = (probe.flags & ProbeGI::Valid) != 0;
        const bool stuck = (probe.flags & ProbeGI::InvalidLocation) != 0;
        const bool lowPriority = (probe.flags & ProbeGI::Inactive) != 0;
        uint64 lastCompletion = 0;
        uint8 backfaceRatio = 255;
        renderer.GetProbeDebugInfo(index, lastCompletion, backfaceRatio);

        Vec3 color(0.55f, 0.56f, 0.59f);
        switch (view)
        {
        case 2:
            color = DebugRampSpectrum((center - cameraPosition).GetLength() / (24.0f * probe.cellSize));
            break;
        case 1:
        {
            const Vec3 cellCenter(float(probe.worldCell[0]) * probe.cellSize, float(probe.worldCell[1]) * probe.cellSize,
                float(probe.worldCell[2]) * probe.cellSize);
            const Vec3 offset = (center - cellCenter) / probe.cellSize;
            if (stuck || lowPriority)
                color = Vec3(0.16f, 0.16f, 0.16f);
            else
                color = DebugRampGreenRed(max(max(fabs_tpl(offset.x), fabs_tpl(offset.y)), fabs_tpl(offset.z)) / 0.44f);
            if (offset.GetLengthSquared() > 1.0e-6f)
                auxGeom.DrawLine(cellCenter, ColorB(255, 255, 255), center, ColorB(255, 221, 40), 2.0f);
            break;
        }
        case 3:
            if (backfaceRatio != 255)
                color = DebugRampGreenRed(float(backfaceRatio) / 254.0f);
            break;
        case 5:
            if (stuck)
                color = DebugRampGreenRed(1.0f);
            else if (valid && lowPriority)
                color = DebugRampGreenRed(0.5f);
            else if (valid)
                color = DebugRampGreenRed((probe.flags & ProbeGI::Dirty) ? 0.2f : 0.0f);
            break;
        case 6:
            if (lastCompletion != 0)
                color = DebugRampGreenRed(float(snapshot.frame - min(lastCompletion, snapshot.frame)) / 300.0f);
            break;
        default:
            color = Vec3(0.85f, 0.85f, 0.85f);
            break;
        }

        spheres.emplace_back(center.x, center.y, center.z, radius);
        colors.emplace_back(uint8(255.0f * clamp_tpl(color.x, 0.0f, 1.0f)), uint8(255.0f * clamp_tpl(color.y, 0.0f, 1.0f)),
            uint8(255.0f * clamp_tpl(color.z, 0.0f, 1.0f)), uint8(view == 0 ? 0 : 1));
    }
    CryAutoLock<CryCriticalSectionNonRecursive> lock(published.lock);
    published.spheres.swap(spheres);
    published.colors.swap(colors);
    published.frameId = frameId;
}
// End of Code Modification - Probe GI Sphere Debug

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
    // Code Modification - Probe GI Sphere Debug: View 4 of the Volumetric sphere debug. Every vertex shows the stored irradiance
    // in its normal direction, at the probe's actual (relocated) position. Probes stuck in geometry have no irradiance and are
    // drawn dark red; probes classified inactive keep their irradiance at a third of the brightness.
    if (debug.detailed)
    {
        const std::vector<Vec3>& sphere = DebugSphereTriangles();
        std::vector<uint32> sphereTexels(sphere.size());
        for (size_t vertex = 0; vertex < sphere.size(); ++vertex)
            sphereTexels[vertex] = DebugAtlasTexel(sphere[vertex], resolution);
        for (size_t index = 0; index < debug.probes.size(); ++index)
        {
            const auto& probe = debug.probes[index];
            const bool stuck = (probe.flags & ProbeGI::InvalidLocation) != 0;
            if (!(probe.flags & (ProbeGI::Valid | ProbeGI::InvalidLocation)) || (debug.clipmap >= 0 && int(probe.clipmap) != debug.clipmap))
                continue;
            const Vec3 center(probe.position[0], probe.position[1], probe.position[2]);
            const float radius = probe.cellSize * 0.15f;
            // Building 320 triangles for every probe of every cascade cost about 200 ms per rebuild; only the visible ones are built.
            if (!debug.cullCamera.IsSphereVisible_F(Sphere(center, radius * 2.0f)))
                continue;
            const float dim = (probe.flags & ProbeGI::Inactive) ? 0.33f : 1.0f;
            const Vec4* tile = irradiance + index * resolution * resolution;
            for (size_t vertex = 0; vertex < sphere.size(); ++vertex)
            {
                debug.vertices.push_back(center + sphere[vertex] * radius);
                if (stuck)
                {
                    debug.colors.emplace_back(uint8(110), uint8(16), uint8(16));
                    continue;
                }
                auto value = tile[sphereTexels[vertex]];
                if (localEpoch)
                {
                    const Vec4& local = tile[debug.probes.size() * resolution * resolution + sphereTexels[vertex]];
                    if (local.w == float(localEpoch))
                        value += local;
                }
                if (secondaryEpoch)
                {
                    const Vec4& local = tile[2 * debug.probes.size() * resolution * resolution + sphereTexels[vertex]];
                    if (local.w == float(secondaryEpoch))
                        value += local;
                }
                debug.colors.emplace_back(DisplayProbeChannel(value.x * dim), DisplayProbeChannel(value.y * dim), DisplayProbeChannel(value.z * dim));
            }
        }
        return;
    }
    // End of Code Modification - Probe GI Sphere Debug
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
        // Code Modification - Probe GI Sphere Debug: The sphere view is solid: depth tested and written, so near spheres hide far ones.
        flags.SetDepthTestFlag(e_DepthTestOn);
        flags.SetDepthWriteFlag(debug.detailed ? e_DepthWriteOn : e_DepthWriteOff);
        // End of Code Modification - Probe GI Sphere Debug
        auxGeom.SetRenderFlags(flags);
        auxGeom.DrawTriangles(debug.vertices.data(), uint32(debug.vertices.size()), debug.colors.data());
    }
}
// End of Code Modification - Probe GI Debug
}
