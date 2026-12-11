// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Surfel GI: Reconstruct diffuse lighting at the gather resolution from the surfels around
// each receiver, mark the surfels in use, and spawn one surfel in each tile whose coverage is too low.
// Surfels live in world space, so the reconstruction does not depend on where a surface lands on screen.
RWStructuredBuffer<float2> SGMomentsOutput : register(u6);
#define SG_READ_MOMENTS(index) SGMomentsOutput[index]
#include "SurfelGIGridLookup.hlsli"

Texture2D<float4> SGWorldPosition : register(t6);
Texture2D<float4> SGWorldNormal : register(t7);

RWStructuredBuffer<SGSurfel> SGSurfelsOutput : register(u0);
RWStructuredBuffer<SGSurfelLight> SGLightOutput : register(u1);
RWTexture2D<float4> SGDiffuseOutput : register(u2);
RWStructuredBuffer<uint> SGFreeList : register(u3);
RWStructuredBuffer<uint> SGCounters : register(u4);
RWStructuredBuffer<uint> SGLastSeen : register(u5);
StructuredBuffer<float4> SGSpawnCandidates : register(t8); // Ray spawn pass only: written by the trace pass.

#define SG_TILE 16u

groupshared uint SGBestSpawnKey;
// After a teleport whole tiles are empty; spawning one surfel per 8x8 quadrant there fills the view in a
// quarter of the frames, while covered tiles keep the single, conservative spawn.
groupshared uint SGQuadrantSpawnKey[4];

float3 SGDebugColor(uint value)
{
    uint hash = SGHash(value * 0x9e3779b9u + 1u);
    return float3(hash & 255u, (hash >> 8) & 255u, (hash >> 16) & 255u) * (0.8f / 255.0f) + 0.2f;
}

float3 SGHeat(float value)
{
    // Black (none) -> red (below target) -> green (target) -> blue (over-covered).
    const float3 red = float3(1.0f, 0.1f, 0.0f), green = float3(0.1f, 1.0f, 0.1f), blue = float3(0.1f, 0.3f, 1.0f);
    if (value < 0.5f)
        return red * (value * 2.0f);
    if (value < 1.0f)
        return lerp(red, green, (value - 0.5f) * 2.0f);
    return lerp(green, blue, saturate((value - 1.0f) / 3.0f));
}

float3 SGGeometricNormal(int2 pixel, float3 position, float3 shadingNormal)
{
    int2 size = int2(SGWidth, SGHeight);
    float4 right = SGWorldPosition.Load(int3(min(pixel + int2(1, 0), size - 1), 0));
    float4 left = SGWorldPosition.Load(int3(max(pixel - int2(1, 0), 0), 0));
    float4 down = SGWorldPosition.Load(int3(min(pixel + int2(0, 1), size - 1), 0));
    float4 up = SGWorldPosition.Load(int3(max(pixel - int2(0, 1), 0), 0));
    // Use the one-sided difference closest to the centre on each axis, which stays on the same surface at edges.
    float3 dx = abs(dot(right.xyz - position, shadingNormal)) < abs(dot(position - left.xyz, shadingNormal)) ? right.xyz - position : position - left.xyz;
    float3 dy = abs(dot(down.xyz - position, shadingNormal)) < abs(dot(position - up.xyz, shadingNormal)) ? down.xyz - position : position - up.xyz;
    float3 geometric = cross(dx, dy);
    if (right.w <= 0 || left.w <= 0 || down.w <= 0 || up.w <= 0 || dot(geometric, geometric) < 1.0e-12f)
        return shadingNormal;
    geometric = normalize(geometric);
    geometric *= dot(geometric, shadingNormal) < 0.0f ? -1.0f : 1.0f;
    return dot(geometric, shadingNormal) > 0.5f ? geometric : shadingNormal;
}

uint quadrantOf(uint2 pixel)
{
    uint2 local = (pixel % SG_TILE) / (SG_TILE / 2u);
    return local.y * 2u + local.x;
}

[numthreads(SG_TILE, SG_TILE, 1)]
void ApplySurfelsCS(uint3 pixel : SV_DispatchThreadID, uint3 group : SV_GroupID, uint localIndex : SV_GroupIndex)
{
    if (localIndex == 0)
        SGBestSpawnKey = 0xffffffffu;
    if (localIndex < 4)
        SGQuadrantSpawnKey[localIndex] = 0xffffffffu;
    GroupMemoryBarrierWithGroupSync();

    bool inside = pixel.x < SGWidth && pixel.y < SGHeight;
    float4 position = inside ? SGWorldPosition.Load(int3(pixel.xy, 0)) : 0;
    float4 normalAO = inside ? SGWorldNormal.Load(int3(pixel.xy, 0)) : 0;
    bool valid = inside && position.w > 0 && all(isfinite(position.xyz)) && dot(normalAO.xyz, normalAO.xyz) > 1.0e-8f;
    float3 normal = SGSafeNormal(normalAO.xyz);

    // Sparse rotating subset of pixels marks the surfels it reads: every surfel spans many pixels, so this keeps
    // the visibility record exact at a fraction of the write traffic.
    bool marks = ((pixel.x & 3u) + (pixel.y & 3u) * 4u) == (SGFrame & 15u);
    float3 sum = 0;
    float lightWeight = 0;
    // The same gather without the visibility test. Visibility only reweights the surfels around a receiver; when
    // it rejects all of them (ledges, frames and other near-tangent geometry block the moment map) the receiver
    // falls back to the plain kernel instead of becoming a hole with no indirect light.
    float3 openSum = 0;
    float openWeight = 0;
    float coverage = 0;
    float strongest = 0;
    uint strongestSlot = 0xffffffffu;
    uint first = 0, count = 0;
    uint total = 0;
    if (valid && SGCellRange(position.xyz, first, count, total))
    {
        [loop]
        for (uint i = 0; i < count; ++i)
        {
            uint slot = SGCellRef(first, count, total, i);
            if (slot >= SGCapacity)
                continue;
            SGSurfel surfel = SGSurfelsOutput[slot];
            // Wide kernel for the light, nominal kernel for coverage, one visibility test for both.
            float wide = SGSurfelWeight(surfel, position.xyz, normal, SG_GATHER_SCALE);
            if (wide <= 0)
                continue;
            float visibility = SGSurfelVisibility(slot, surfel, position.xyz);
            float weight = wide * visibility;
            // Coverage keeps a floor of a quarter of the geometric weight so occluded receivers stop spawning
            // surfels that the same moment test would reject again.
            float nominal = SGSurfelWeight(surfel, position.xyz, normal, 1.0f) * max(visibility, 0.25f);
            // A surfel that never received a valid sample covers only half: a region of such surfels keeps
            // spawning instead of staying a permanent hole.
            coverage += nominal * (SGSampleCount(SGLightOutput[slot]) > 0.0f ? 1.0f : 0.5f);
            if (marks && nominal > 0)
                SGLastSeen[slot] = SGFrame;
            if (nominal > strongest)
            {
                strongest = nominal;
                strongestSlot = slot;
            }
            SGSurfelLight light = SGLightOutput[slot];
            if (!all(isfinite(light.mean)))
                continue;
            // A surfel without any traced or seeded sample is geometry only until its first update.
            float trust = SGLightTrust(light);
            sum += light.mean.rgb * (weight * trust);
            lightWeight += weight * trust;
            openSum += light.mean.rgb * (wide * trust);
            openWeight += wide * trust;
        }
    }
    // A strided read of an overflowing cell sees only part of the surfels: coverage must count all of them, or the
    // spawn rule keeps adding surfels to a cell that is already too dense.
    coverage *= SGCellSumScale(count, total);
    float3 visibleIrradiance = lightWeight > 1.0e-4f ? sum / lightWeight : 0;
    float3 openIrradiance = openWeight > 1.0e-4f ? openSum / openWeight : 0;
    float visibleShare = openWeight > 1.0e-4f ? saturate(lightWeight / (0.25f * openWeight)) : 0.0f;
    float3 irradiance = lerp(openIrradiance, visibleIrradiance, visibleShare);
    float confidence = saturate(openWeight * 2.0f);

    if (inside)
    {
        float4 result = float4(irradiance * saturate(normalAO.w) * SGPreExposure, valid ? confidence : 0.0f);
        [branch]
        if (SGDebug != 0 && valid)
        {
            if (SGDebug == 1)
                result = float4(strongestSlot != 0xffffffffu ? SGDebugColor(strongestSlot) * (0.35f + 0.65f * strongest) : 0, 1);
            else if (SGDebug == 2)
                result = float4(SGHeat(coverage / max(SGCoverageTarget, 1.0e-3f)), 1);
            else if (SGDebug == 3)
            {
                SGSurfelLight light = (SGSurfelLight)0;
                if (strongestSlot != 0xffffffffu)
                    light = SGLightOutput[strongestSlot];
                float relative = sqrt(SGLightVariance(light)) / max(SGLuminance(light.mean.rgb), 1.0e-3f);
                result = float4(saturate(relative), SGLightTrust(light), saturate(SGLightInconsistency(light)), 1);
            }
            else if (SGDebug == 4)
            {
                // Cascade colour, turning white as the receiver's cell list approaches the per-cell loop bound.
                int3 cell;
                uint cascade = SGFindCascade(position.xyz, cell);
                float fill = cascade < SG_MAX_CASCADES ? float(SGCellCount[SGCellIndex(cascade, cell)]) / float(SG_MAX_CELL_SURFELS) : 0.0f;
                result = float4(lerp(SGDebugColor(cascade + 17u) * 0.5f, 1.0f, saturate(fill)), 1);
            }
        }
        // Never publish a non-finite value: the cleanup filter and the upsample would spread it into black blocks.
        SGDiffuseOutput[pixel.xy] = all(isfinite(result)) ? max(result, 0.0f) : float4(0, 0, 0, 0);
    }

    // Spawn: the least covered valid pixel of the tile. Ties (an empty region) are broken by the distance to a
    // per-frame R2 point, so successive spawns spread over the tile deterministically instead of randomly.
    if (valid && coverage < SGCoverageTarget)
    {
        float2 target = SGR2(SGFrame + group.x * 7u + group.y * 13u) * SG_TILE;
        float2 local = float2(pixel.xy % SG_TILE) + 0.5f;
        uint tie = min(uint(length(local - target) * (255.0f / (SG_TILE * 1.4143f))), 255u);
        uint quantized = min(uint(coverage / max(SGCoverageTarget, 1.0e-3f) * 65535.0f), 65535u);
        InterlockedMin(SGBestSpawnKey, (quantized << 16) | (tie << 8) | localIndex);
        if (coverage <= 0.0f)
        {
            float2 quadrantTarget = SGR2(SGFrame * 4u + quadrantOf(pixel.xy) + group.x * 7u + group.y * 13u) * (SG_TILE / 2u);
            float2 quadrantLocal = float2(pixel.xy % (SG_TILE / 2u)) + 0.5f;
            uint quadrantTie = min(uint(length(quadrantLocal - quadrantTarget) * (255.0f / (SG_TILE * 0.7072f))), 255u);
            InterlockedMin(SGQuadrantSpawnKey[quadrantOf(pixel.xy)], (quadrantTie << 8) | localIndex);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    uint best = SGBestSpawnKey;
    if (best == 0xffffffffu)
        return;
    bool tileEmpty = (best >> 16) == 0u;
    uint quadrantBest = SGQuadrantSpawnKey[quadrantOf(pixel.xy)];
    bool spawn = tileEmpty ? (quadrantBest != 0xffffffffu && (quadrantBest & 255u) == localIndex) : (best & 255u) == localIndex;
    if (!spawn || !valid)
        return;

    int3 cell;
    uint cascade = SGFindCascade(position.xyz, cell);
    if (cascade >= SG_MAX_CASCADES)
        return;
    uint top;
    InterlockedAdd(SGCounters[SG_COUNTER_FREE], 0xffffffffu, top);
    if (top == 0u || top > SGCapacity)
    {
        InterlockedAdd(SGCounters[SG_COUNTER_FREE], 1u);
        return;
    }
    uint slot = SGFreeList[top - 1u];
    if (slot >= SGCapacity)
        return;
    SGSurfel surfel;
    surfel.position = position.xyz;
    surfel.radius = SGCascadeRadius(SGTargetRadius(position.xyz), cascade);
    // The ray hemisphere follows the geometric surface, as in the reference (face normal): the G-buffer normal is
    // normal-mapped and tilted rays went into the wall. It is rebuilt from the neighbouring positions when they lie
    // on the same plane, otherwise the shading normal is kept.
    surfel.normal = SGPackNormal(SGGeometricNormal(int2(pixel.xy), position.xyz, normal));
    surfel.updates = 0;
    surfel.flags = SG_SURFEL_ALIVE | (f32tof16(surfel.radius) << 16); // Upper half: spawn radius (half float).
    surfel.birth = SGFrame;
    SGSurfelsOutput[slot] = surfel;
    // Seed with the lighting already reconstructed here: the new surfel then joins the normalized blend
    // without changing the image, instead of fading in from black.
    SGSurfelLight light = (SGSurfelLight)0;
    if (lightWeight > 0.05f)
    {
        // Seeded as in the reference: a few samples' worth of confidence and full inconsistency, so the
        // estimator converges quickly towards the surfel's own value.
        light.mean = float4(irradiance, 0.0f);
        light.shortMean = float4(irradiance, 0.0f);
        float seedLuminance = SGLuminance(irradiance);
        SGPackLightState(light, 4.0f, 1.0f, seedLuminance * seedLuminance, 1.0f);
    }
    SGLightOutput[slot] = light;
    // Untraced moments read as open space, so the new surfel is not occluded before its first update.
    [unroll] for (uint texel = 0; texel < SG_MOMENT_TEXELS; ++texel)
        SGMomentsOutput[slot * SG_MOMENT_TEXELS + texel] = SGOpenMoments();
    SGLastSeen[slot] = SGFrame;
    InterlockedAdd(SGCounters[SG_COUNTER_SPAWNED], 1u);
}
// Code Modification - Surfel GI Ray Spawn: place a surfel at an unsupported hit offered by the trace pass. The
// candidate is checked again against this frame's cell lists, and only front-face hits inside the grid qualify. It
// starts unlit (trust 0), so it changes nothing until its own updates have lit it; marked as seen, the young-surfel
// rule refines it every frame until it has a few samples.
[numthreads(64, 1, 1)]
void SpawnFromRaysCS(uint3 thread : SV_DispatchThreadID)
{
    uint entry = thread.x;
    if (entry >= min(SGCounters[SG_COUNTER_UPDATES], SGUpdateCapacity))
        return;
    float4 candidate = SGSpawnCandidates[entry * 2u];
    if (candidate.w < 0.5f || !all(isfinite(candidate.xyz)))
        return;
    float3 position = candidate.xyz;
    float3 normal = SGUnpackNormal(asuint(SGSpawnCandidates[entry * 2u + 1u].x));
    int3 cell;
    uint cascade = SGFindCascade(position, cell);
    if (cascade >= SG_MAX_CASCADES)
        return;
    uint first, count, total;
    if (SGCellRange(position, first, count, total))
    {
        float coverage = 0.0f;
        [loop]
        for (uint i = 0; i < count; ++i)
        {
            uint other = SGCellRef(first, count, total, i);
            if (other >= SGCapacity)
                continue;
            coverage += SGSurfelWeight(SGSurfelsOutput[other], position, normal, 1.0f);
        }
        if (coverage * SGCellSumScale(count, total) > 0.05f)
            return;
    }
    uint top;
    InterlockedAdd(SGCounters[SG_COUNTER_FREE], 0xffffffffu, top);
    if (top == 0u || top > SGCapacity)
    {
        InterlockedAdd(SGCounters[SG_COUNTER_FREE], 1u);
        return;
    }
    uint slot = SGFreeList[top - 1u];
    if (slot >= SGCapacity)
        return;
    SGSurfel surfel;
    surfel.position = position;
    surfel.radius = SGCascadeRadius(SGTargetRadius(position), cascade);
    surfel.normal = SGPackNormal(normal);
    surfel.updates = 0;
    surfel.flags = SG_SURFEL_ALIVE | (f32tof16(surfel.radius) << 16);
    surfel.birth = SGFrame;
    SGSurfelsOutput[slot] = surfel;
    SGLightOutput[slot] = (SGSurfelLight)0;
    [unroll] for (uint texel = 0; texel < SG_MOMENT_TEXELS; ++texel)
        SGMomentsOutput[slot * SG_MOMENT_TEXELS + texel] = SGOpenMoments();
    SGLastSeen[slot] = SGFrame;
    InterlockedAdd(SGCounters[SG_COUNTER_SPAWNED], 1u);
}
// End of Code Modification - Surfel GI Ray Spawn
// End of Code Modification - Surfel GI
