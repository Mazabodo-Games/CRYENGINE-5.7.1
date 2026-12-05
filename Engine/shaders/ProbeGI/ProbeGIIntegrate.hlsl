#include "ProbeGIShared.hlsli"
#include "ProbeGISurfacePlacement.hlsli" // Code Modification - Probe Surface Placement

RWStructuredBuffer<float4> PGIrradianceOutput : register(u0);
RWStructuredBuffer<float2> PGMomentsOutput : register(u1);
RWStructuredBuffer<uint4> PGMetadataOutput : register(u2);
RWStructuredBuffer<uint4> PGCompletionOutput : register(u3);

// The host validates that the ray count is a square in [16, 256].
groupshared float4 PGSharedRays[256];
groupshared float3 PGSharedLocalRays[256]; // Code Modification - Probe Local Lighting History
groupshared float3 PGSharedSecondaryRays[256]; // Code Modification - Probe Local Lighting Groups
groupshared float3 PGSharedDirections[256];
groupshared uint PGUnknownCount;
groupshared uint PGBackfaceCount;
groupshared uint PGClosestFront;
groupshared uint PGNearSurfaceCount;
groupshared uint PGSurfaceOffset; // Code Modification - Probe Surface Placement

float PGLuminance(float3 value)
{
    return dot(value, float3(0.2126f, 0.7152f, 0.0722f));
}

// Code Modification - Probe Local Lighting Groups: Apply the same validity and temporal policy to each local atlas.
void PGWriteLocalHistory(uint address, uint epoch, float3 estimate, bool publish, bool reuseHistory)
{
    if (reuseHistory)
    {
        const float4 previous = PGIrradiance[address];
        if (previous.w == float(epoch))
        {
            const float before = PGLuminance(previous.rgb);
            const float after = PGLuminance(estimate);
            const float relativeChange = abs(before - after) / max(max(before, after), 1.0e-4f);
            float history = clamp(PGHistoryWeight, 0, 0.98f);
            if (relativeChange > 0.25f) history *= 0.2f;
            if (after < before * 0.5f) history = min(history, 0.1f);
            estimate = lerp(estimate, max(previous.rgb, 0), history);
        }
    }
    PGIrradianceOutput[address] = float4(estimate, publish ? float(epoch) : 0);
}
// End of Code Modification - Probe Local Lighting Groups

[numthreads(64, 1, 1)]
void IntegrateProbesCS(uint3 groupId : SV_GroupID, uint threadId : SV_GroupIndex)
{
    uint update = groupId.x;
    if (update >= PGUpdateCount) return;
    uint slot = PGUpdateIndices[update];
    if (slot >= PGCapacity) return;
    PGProbe probe = PGProbes[slot];
    if (threadId == 0)
    {
        PGUnknownCount = 0;
        PGBackfaceCount = 0;
        PGClosestFront = asuint(max(PGTraceDistance, 0));
        PGNearSurfaceCount = 0;
    }
    GroupMemoryBarrierWithGroupSync();
    [loop]
    for (uint r = threadId; r < PGRaysPerProbe; r += 64)
    {
        PGRayResult ray = PGRays[update * PGRaysPerProbe + r];
        // Code Modification - Probe Local Lighting History: Bound the combined energy without changing its attribution.
        // Code Modification - Probe Local Lighting Groups: Clamp total energy before distributing it across histories.
        float3 secondary = 0;
        if (PGSecondaryLocalEpoch != 0)
            secondary = PGRays[(PGUpdateCount + update) * PGRaysPerProbe + r].directLocalRadiance;
        const float3 total = max(ray.radianceWithoutDirectLocal + ray.directLocalRadiance + secondary, 0);
        // End of Code Modification - Probe Local Lighting Groups
        const float3 radiance = min(total, PGRadianceClamp);
        if (PGLocalEpoch != 0)
        {
            const float3 local = min(radiance, max(ray.directLocalRadiance, 0) * (radiance / max(total, 1.0e-8f)));
            // Code Modification - Probe Local Lighting Groups: Carry separate local estimates into the quadrature.
            float3 secondaryLocal = 0;
            if (PGSecondaryLocalEpoch != 0)
            {
                secondaryLocal = min(max(radiance - local, 0), max(secondary, 0) * (radiance / max(total, 1.0e-8f)));
                PGSharedSecondaryRays[r] = secondaryLocal;
            }
            PGSharedRays[r] = float4(radiance - local - secondaryLocal, ray.distance);
            // End of Code Modification - Probe Local Lighting Groups
            PGSharedLocalRays[r] = local;
        }
        else
            PGSharedRays[r] = float4(radiance, ray.distance);
        // End of Code Modification - Probe Local Lighting History
        // Exactly the direction used by Trace, computed only once per ray.
        PGSharedDirections[r] = PGRayDirection(r, slot, probe.generation);
        if ((ray.flags & PG_RAY_VALID) == 0 || !all(isfinite(radiance)) || !isfinite(ray.distance))
            InterlockedAdd(PGUnknownCount, 1);
        if ((ray.flags & PG_RAY_BACKFACE) != 0) InterlockedAdd(PGBackfaceCount, 1);
        else if ((ray.flags & PG_RAY_VALID) != 0) InterlockedMin(PGClosestFront, asuint(max(ray.distance, 0)));
        if ((ray.flags & PG_RAY_NEAR_SURFACE) != 0) InterlockedAdd(PGNearSurfaceCount, 1);
    }
    GroupMemoryBarrierWithGroupSync();

    bool known = PGUnknownCount == 0 && (probe.flags & PG_ALLOCATED) != 0;
    bool nearSurface = PGNearSurfaceCount != 0;
    bool placementValid = !nearSurface && (float)PGBackfaceCount < PGBackfaceThreshold * PGRaysPerProbe
        && asfloat(PGClosestFront) > PGMinFrontfaceDistance * probe.cellSize;
    bool publish = known && placementValid;
    bool oldValid = PGSlotValid(slot);
    // Code Modification - Probe Surface Placement: Re-trace a moved sample before publishing its irradiance.
    [branch]
    if (PGSurfacePlacement != 0)
    {
        // Code Modification - Probe Surface Placement: Publish a usable first trace without introducing a coverage gap.
        if (threadId == 0)
            PGSurfaceOffset = known && !placementValid && !oldValid && (probe.flags & PG_RELOCATED) == 0
                ? PGFindSurfaceOffset(probe) : 0u;
        // End of Code Modification - Probe Surface Placement
        GroupMemoryBarrierWithGroupSync();
        if (PGSurfaceOffset != 0)
        {
            if (threadId == 0)
                PGCompletionOutput[update] = uint4(slot, probe.generation, probe.epoch, PGSurfaceOffset);
            return;
        }
    }
    // End of Code Modification - Probe Surface Placement
    const bool changedOcclusion = (probe.flags & PG_GEOMETRY_DIRTY) != 0;
    // A moved occluder can invalidate old visibility even while a new trace is incomplete.
    // A transient unknown result cannot replace a known current-generation
    // sample. The host copied the previous snapshot before this dispatch.
    // Hard light/geometry invalidation changes the token, so oldValid is false
    // in those cases. Definite near-surface evidence also invalidates even if
    // another ray was unknown; preserving old history there would leak light.
    if (!known && oldValid && !nearSurface && !changedOcclusion)
    {
        if (threadId == 0)
            PGCompletionOutput[update] = uint4(slot, probe.generation, probe.epoch, 0u);
        return;
    }
    uint irradianceTexels = PGIrradianceResolution * PGIrradianceResolution;
    [loop]
    for (uint texel = threadId; texel < irradianceTexels; texel += 64)
    {
        float3 estimate = 0;
        float3 localEstimate = 0; // Code Modification - Probe Local Lighting History
        float3 secondaryEstimate = 0; // Code Modification - Probe Local Lighting Groups
        float weight = 0;
        if (publish)
        {
            float2 uv = (float2(texel % PGIrradianceResolution, texel / PGIrradianceResolution) + 0.5f)
                / PGIrradianceResolution;
            float3 normal = PGDirectionFromUV(uv);
            [loop]
            for (uint rayIndex = 0; rayIndex < PGRaysPerProbe; ++rayIndex)
            {
                float cosine = saturate(dot(normal, PGSharedDirections[rayIndex]));
                estimate += PGSharedRays[rayIndex].rgb * cosine;
                if (PGLocalEpoch != 0) localEstimate += PGSharedLocalRays[rayIndex] * cosine; // Code Modification - Probe Local Lighting History
                if (PGSecondaryLocalEpoch != 0) secondaryEstimate += PGSharedSecondaryRays[rayIndex] * cosine; // Code Modification - Probe Local Lighting Groups
                weight += cosine;
            }
            // Normalized cosine quadrature stores E/pi; do not multiply by pi
            // again when applying a Lambertian surface's diffuse reflectance.
            estimate /= max(weight, 1.0e-8f);
            if (oldValid && !changedOcclusion)
            {
                float3 previous = PGIrradiance[slot * irradianceTexels + texel].rgb;
                float oldLuma = PGLuminance(previous);
                float newLuma = PGLuminance(estimate);
                float relativeChange = abs(oldLuma - newLuma) / max(max(oldLuma, newLuma), 1.0e-4f);
                float history = clamp(PGHistoryWeight, 0, 0.98f);
                if (relativeChange > 0.25f) history *= 0.2f;
                if (newLuma < oldLuma * 0.5f) history = min(history, 0.1f);
                estimate = lerp(estimate, max(previous, 0), history);
            }
        }
        PGIrradianceOutput[slot * irradianceTexels + texel] = float4(estimate, publish ? 1 : 0);
        // Code Modification - Probe Local Lighting Groups: A group can reset without invalidating the other atlases.
        const bool reuseHistory = publish && oldValid && !changedOcclusion;
        if (PGLocalEpoch != 0)
            PGWriteLocalHistory((slot + PGCapacity) * irradianceTexels + texel, PGLocalEpoch,
                localEstimate / max(weight, 1.0e-8f), publish, reuseHistory);
        if (PGSecondaryLocalEpoch != 0)
            PGWriteLocalHistory((slot + 2 * PGCapacity) * irradianceTexels + texel, PGSecondaryLocalEpoch,
                secondaryEstimate / max(weight, 1.0e-8f), publish, reuseHistory);
        // End of Code Modification - Probe Local Lighting Groups
        // End of Code Modification - Probe Local Lighting History
    }

    uint occlusionTexels = PGOcclusionResolution * PGOcclusionResolution;
    [loop]
    for (uint texel = threadId; texel < occlusionTexels; texel += 64)
    {
        float2 moments = 0;
        if (publish)
        {
            [branch]
            if (occlusionTexels == PGRaysPerProbe && PGFilterMatchedVisibility != 1u) // Code Modification - Probe Visibility Outliers
            {
                // Stratification stays inside this bin. Arbitrary rotation
                // would make this direct-index path invalid.
                float distance = PGSharedRays[texel].w;
                // Code Modification - Probe Visibility Outliers: Clamp isolated long rays only when neighboring depths agree.
                [branch]
                if (PGFilterMatchedVisibility == 2u)
                {
                    const int2 center = int2(texel % PGOcclusionResolution, texel / PGOcclusionResolution);
                    const float left = PGSharedRays[PGTexelAddress(0u, center + int2(-1, 0), PGOcclusionResolution)].w;
                    const float right = PGSharedRays[PGTexelAddress(0u, center + int2(1, 0), PGOcclusionResolution)].w;
                    const float up = PGSharedRays[PGTexelAddress(0u, center + int2(0, -1), PGOcclusionResolution)].w;
                    const float down = PGSharedRays[PGTexelAddress(0u, center + int2(0, 1), PGOcclusionResolution)].w;
                    const float nearDepth = min(min(left, right), min(up, down));
                    const float thirdDepth = max(min(max(left, right), max(up, down)), max(min(left, right), min(up, down)));
                    const float tolerance = max(0.1f * probe.cellSize, 0.05f * thirdDepth);
                    const float agreement = 1.0f - smoothstep(tolerance, 2.0f * tolerance, thirdDepth - nearDepth);
                    distance = lerp(distance, min(distance, thirdDepth + 2.0f * tolerance), 0.5f * agreement);
                }
                // End of Code Modification - Probe Visibility Outliers
                moments = float2(distance, distance * distance);
            }
            else
            {
                float2 uv = (float2(texel % PGOcclusionResolution, texel / PGOcclusionResolution) + 0.5f)
                    / PGOcclusionResolution;
                float3 direction = PGDirectionFromUV(uv);
                float totalWeight = 0;
                // Code Modification - Probe Angular Visibility: Matched bins let a local octahedral footprint approximate the cone.
                const bool localKernel = occlusionTexels == PGRaysPerProbe && PGOcclusionResolution >= 8u
                    && PGOcclusionResolution <= 16u && PGOcclusionExponent >= 32.0f;
                const float exponent = max(PGOcclusionExponent, 1);
                [branch]
                if (localKernel)
                {
                    const int2 center = int2(texel % PGOcclusionResolution, texel / PGOcclusionResolution);
                    [loop]
                    for (uint sampleIndex = 0; sampleIndex < 25u; ++sampleIndex)
                    {
                        // Reflect neighboring bins across the octahedral seams.
                        const uint ray = PGTexelAddress(0u, center + int2(sampleIndex % 5u, sampleIndex / 5u) - 2,
                            PGOcclusionResolution);
                        const float weight = pow(saturate(dot(direction, PGSharedDirections[ray])), exponent);
                        const float distance = PGSharedRays[ray].w;
                        moments += float2(distance, distance * distance) * weight;
                        totalWeight += weight;
                    }
                }
                else
                // End of Code Modification - Probe Angular Visibility
                {
                    [loop]
                    for (uint r = 0; r < PGRaysPerProbe; ++r)
                    {
                        float cosine = saturate(dot(direction, PGSharedDirections[r]));
                        float weight = pow(cosine, exponent);
                        float distance = PGSharedRays[r].w;
                        moments += float2(distance, distance * distance) * weight;
                        totalWeight += weight;
                    }
                }
                moments /= max(totalWeight, 1.0e-12f);
            }
        }
        // Geometry moments are replaced immediately. Temporal blending of old
        // depths would retain an opening after an occluder has moved into it.
        PGMomentsOutput[slot * occlusionTexels + texel] = moments;
    }
    if (threadId == 0)
    {
        // Code Modification - Probe Publication Fade: Preserve the first valid frame through ordinary refreshes.
        const uint validSince = oldValid ? PGMetadata[slot].z : ((PGFrameIndex << 1u) | 1u);
        PGMetadataOutput[slot] = uint4(probe.generation, probe.epoch, publish ? validSince : 0u, PGFrameIndex);
        // End of Code Modification - Probe Publication Fade
        uint status = nearSurface ? 2u : (!known ? 0u : (placementValid ? 1u : 2u));
        PGCompletionOutput[update] = uint4(slot, probe.generation, probe.epoch, status);
    }
}
