// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Surfel GI: Read-only access to the per-cell surfel lists built by SurfelGIGrid.hlsl.
#ifndef SURFEL_GI_GRID_LOOKUP_HLSLI
#define SURFEL_GI_GRID_LOOKUP_HLSLI

#include "SurfelGIShared.hlsli"

StructuredBuffer<uint> SGCellCount : register(t2);
StructuredBuffer<uint> SGCellOffset : register(t3);
StructuredBuffer<uint> SGCellRefs : register(t4);

// Bounds the per-receiver loop so a pathological cell cannot stall the GPU. The per-cascade minimum radius keeps
// lists far below it; a cell above it is read with a uniform stride over the whole list instead of keeping only
// its head, because a truncated head left whole regions of a cell without any of their surfels (black blocks
// bounded by the cell edges) and hid the over-coverage from the spawn and density rules.
#define SG_MAX_CELL_SURFELS 512u

// count: entries to visit; total: entries in the cell. SGCellRef maps a visit index onto the list.
bool SGCellRange(float3 position, out uint first, out uint count, out uint total)
{
    first = 0;
    count = 0;
    total = 0;
    int3 cell;
    uint cascade = SGFindCascade(position, cell);
    if (cascade >= SG_MAX_CASCADES)
        return false;
    uint index = SGCellIndex(cascade, cell);
    first = SGCellOffset[index];
    total = first < SGRefCapacity ? min(SGCellCount[index], SGRefCapacity - first) : 0u;
    count = min(total, SG_MAX_CELL_SURFELS);
    return count != 0;
}

uint SGCellRef(uint first, uint count, uint total, uint i)
{
    return SGCellRefs[first + (total > count ? (i * total) / count : i)];
}

// Factor that turns a sum over the visited entries into an estimate of the sum over the whole cell.
float SGCellSumScale(uint count, uint total)
{
    return count > 0u ? float(total) / float(count) : 1.0f;
}

// Weight of a surfel at a receiver including the depth-moment visibility test. The including file defines
// SG_READ_MOMENTS(index) for the moments buffer it binds (as a shader resource or as an unordered access view).
#ifdef SG_READ_MOMENTS
// Depth-moment visibility of a receiver from a surfel, independent of the kernel width. The 4x4 map is read
// bilinearly (clamped at the border) so visibility varies smoothly across the receivers of one surfel.
float2 SGReadMomentsBilinear(uint slot, float2 uv)
{
    float2 coordinate = uv * SG_MOMENT_RESOLUTION - 0.5f;
    int2 base = int2(floor(coordinate));
    float2 f = coordinate - float2(base);
    float2 result = 0;
    [unroll] for (int y = 0; y < 2; ++y)
    [unroll] for (int x = 0; x < 2; ++x)
    {
        int2 texel = clamp(base + int2(x, y), 0, int(SG_MOMENT_RESOLUTION) - 1);
        float weight = (x ? f.x : 1.0f - f.x) * (y ? f.y : 1.0f - f.y);
        result += SG_READ_MOMENTS(slot * SG_MOMENT_TEXELS + uint(texel.y) * SG_MOMENT_RESOLUTION + uint(texel.x)) * weight;
    }
    return result;
}

float SGSurfelVisibility(uint slot, SGSurfel surfel, float3 position)
{
    float3 surfelNormal = SGUnpackNormal(surfel.normal);
    float3 direction;
    float distance = SGVisibilityQuery(position - surfel.position, surfelNormal, surfel.radius, direction);
    float2 moments = SGReadMomentsBilinear(slot, SGHemiOctEncode(SGToSurfelFrame(direction, surfelNormal)));
    return SGChebyshevVisibility(moments, distance);
}

float SGVisibleSurfelWeight(uint slot, SGSurfel surfel, float3 position, float3 normal, float radiusScale)
{
    float weight = SGSurfelWeight(surfel, position, normal, radiusScale);
    return weight > 0.0f ? weight * SGSurfelVisibility(slot, surfel, position) : 0.0f;
}
#endif

#endif
// End of Code Modification - Surfel GI
