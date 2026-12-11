// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "ProbeGIShared.hlsli"

Texture2D<float4> PGWorldPosition : register(t10);
Texture2D<float4> PGWorldNormalAO : register(t11);
RWStructuredBuffer<uint> PGVisibleProbeMask : register(u0);

// Code Modification - Probe Surface Priority: Mark the interpolation neighborhood before it has valid irradiance.
// Code Modification - Probe Bounce Coverage: Both demand sources must use the same toroidal addressing and edge rules.
void PGMarkNeighborhood(float3 position, float3 normal, bool visible)
{
    const float3 towardViewer = PGCameraPosition - position;
    // Code Modification - Probe Distant Sampling: Request the same neighbors as the displayed gather.
    const float cameraDistance = length(towardViewer);
    const float viewBias = visible ? PGViewBiasAtDistance(cameraDistance) : 0.0f;
    // End of Code Modification - Probe Distant Sampling
    const float transitionCells = PGClipmapBlendAtPosition(position, visible); // Code Modification - Probe Distance Transition
    [loop]
    for (uint level = 0; level < PGClipmapCount; ++level)
    {
        const PGClipmap clip = PGClipmaps[level];
        const float viewScale = saturate(cameraDistance / clip.cellSize) * viewBias; // Code Modification - Probe Distant Sampling
        const float3 bias = (PGSafeNormal(normal) * PGNormalBias + PGSafeNormal(towardViewer) * viewScale) * clip.cellSize;
        const float3 coordinate = (position.xyz + bias) / clip.cellSize;
        const int3 corner = (int3)floor(coordinate);
        const int3 lastCell = clip.minCell + (int)clip.resolution - 1;
        if (any(corner < clip.minCell) || any(corner + 1 > lastCell)) continue;

        [unroll]
        for (uint i = 0; i < 8; ++i)
        {
            const int3 offset = int3(i & 1u, (i >> 1u) & 1u, (i >> 2u) & 1u);
            // Code Modification - Probe Demand Retention: Request a world cell even when its irradiance is unavailable.
            // The toroidal logical address matches the current dense allocation without consulting the atlas.
            const int n = (int)clip.resolution;
            const int3 remainder = (corner + offset) % n;
            const uint3 wrapped = (uint3)((remainder + n) % n);
            const uint logicalCell = clip.indirectionOffset + (wrapped.z * n + wrapped.y) * n + wrapped.x;
            InterlockedOr(PGVisibleProbeMask[logicalCell / 32u], 1u << (logicalCell % 32u));
            // End of Code Modification - Probe Demand Retention
        }

        // Code Modification - Probe Cascade Transition: Mark both cascades throughout the gather crossfade.
        const float blendCells = min(transitionCells, float(clip.resolution - 1u) * 0.5f); // Code Modification - Probe Distance Transition
        if (PGClipmapEdge(clip, coordinate - clip.minCell, visible) >= blendCells) break; // Code Modification - Probe Scroll Transition
    }
}
// End of Code Modification - Probe Bounce Coverage

// Code Modification - Probe Bounce Coverage: Reuse a completed near-field ray to request interpolation support beyond the viewport.
void PGMarkBounceHit(uint update)
{
    if (update >= PGUpdateCount) return;
    const uint slot = PGUpdateIndices[update];
    if (slot >= PGCapacity) return;
    const PGProbe source = PGProbes[slot];
    if (source.clipmap != 0u || (source.flags & PG_ALLOCATED) == 0u) return;
    const uint rayIndex = PGMixRayBits(PGFrameIndex ^ slot) % PGRaysPerProbe;
    const PGRayResult hit = PGRays[update * PGRaysPerProbe + rayIndex];
    if ((hit.flags & (PG_RAY_VALID | PG_RAY_HIT | PG_RAY_BACKFACE | PG_RAY_NEAR_SURFACE)) != (PG_RAY_VALID | PG_RAY_HIT)) return;
    const float3 direction = PGRayDirection(rayIndex, slot, source.generation);
    // The stored ray has no hit normal. Bias demand back toward the incoming half-space.
    PGMarkNeighborhood(source.position + direction * hit.distance, -direction, false);
}
// End of Code Modification - Probe Bounce Coverage

[numthreads(8, 8, 1)]
void MarkVisibleProbesCS(uint3 thread : SV_DispatchThreadID)
{
    // Code Modification - Probe Bounce Coverage: Share the existing readback and keep ordinary visibility independent.
    [branch]
    if ((PGSurfaceFlags & 8u) != 0u)
        PGMarkBounceHit(thread.y * ((PGOutputWidth + 63u) / 64u * 8u) + thread.x);
    // End of Code Modification - Probe Bounce Coverage
    const uint2 pixel = thread.xy * 8u + ((PGFrameIndex * uint2(3, 5)) & 7u);
    if (pixel.x >= PGOutputWidth || pixel.y >= PGOutputHeight) return;
    const float4 position = PGWorldPosition.Load(int3(pixel, 0));
    const float3 normal = PGWorldNormalAO.Load(int3(pixel, 0)).xyz;
    if (position.w <= 0 || !all(isfinite(position.xyz)) || !all(isfinite(normal)) || dot(normal, normal) < 1.0e-8f) return;
    PGMarkNeighborhood(position.xyz, normal, true);
}
// End of Code Modification - Probe Surface Priority
