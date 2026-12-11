// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Surfel GI Cell Irradiance: Per-cell directional summary of the surfel lighting, read by every
// ray hit for the multi-bounce term. Scanning a cell's surfel list (with the depth-moment test) once per ray cost
// most of the trace pass; summarising each cell once per frame makes the hit lookup a single read.
//
// Each cell stores six axis bins (+x, -x, +y, -y, +z, -z). A surfel adds its irradiance to the bins of its normal,
// weighted by the squared normal components (they sum to one), and a hit reads the same weights for its own normal.
// Opposite faces of a wall or a floor slab land in opposite bins, so the summary does not leak light through thin
// geometry inside one cell, which the depth-moment test prevented before. Slot numbers must match SurfelGIDX11.inl.
#include "SurfelGIGridLookup.hlsli"

StructuredBuffer<SGSurfel> SGSurfels : register(t0);
StructuredBuffer<SGSurfelLight> SGSurfelLights : register(t1);
RWStructuredBuffer<uint2> SGCellLightOutput : register(u0); // 6 bins per cell: half rgb and half summed weight.

// Bounds the per-cell work; a strided subset of an overfull cell still gives a representative average.
#define SG_CELL_LIGHT_MAX_VISITS 64u

uint2 SGPackCellBin(float3 color, float weight)
{
    color = min(max(color, 0.0f), 65000.0f);
    weight = min(max(weight, 0.0f), 65000.0f);
    return uint2(f32tof16(color.r) | (f32tof16(color.g) << 16), f32tof16(color.b) | (f32tof16(weight) << 16));
}

[numthreads(64, 1, 1)]
void BuildCellLightCS(uint3 thread : SV_DispatchThreadID)
{
    uint cell = thread.x;
    if (cell >= SGCascadeCount * SG_CELLS_PER_CASCADE)
        return;
    float3 sums[6];
    float weights[6];
    [unroll] for (uint bin = 0; bin < 6u; ++bin)
    {
        sums[bin] = 0;
        weights[bin] = 0;
    }
    uint first = SGCellOffset[cell];
    uint total = first < SGRefCapacity ? min(SGCellCount[cell], SGRefCapacity - first) : 0u;
    uint count = min(total, SG_CELL_LIGHT_MAX_VISITS);
    [loop]
    for (uint i = 0; i < count; ++i)
    {
        uint slot = SGCellRef(first, count, total, i);
        if (slot >= SGCapacity)
            continue;
        SGSurfel surfel = SGSurfels[slot];
        if ((surfel.flags & SG_SURFEL_ALIVE) == 0)
            continue;
        SGSurfelLight light = SGSurfelLights[slot];
        float trust = SGLightTrust(light);
        if (trust <= 0.0f || !all(isfinite(light.mean.rgb)))
            continue;
        float3 normal = SGUnpackNormal(surfel.normal);
        float3 share = normal * normal;
        float3 contribution = light.mean.rgb * trust;
        [unroll] for (uint axis = 0; axis < 3u; ++axis)
        {
            uint bin = axis * 2u + (normal[axis] < 0.0f ? 1u : 0u);
            sums[bin] += contribution * share[axis];
            weights[bin] += trust * share[axis];
        }
    }
    [unroll] for (uint outputBin = 0; outputBin < 6u; ++outputBin)
    {
        float3 mean = weights[outputBin] > 1.0e-4f ? sums[outputBin] / weights[outputBin] : 0.0f;
        SGCellLightOutput[cell * 6u + outputBin] = SGPackCellBin(mean, weights[outputBin]);
    }
}
// End of Code Modification - Surfel GI Cell Irradiance
