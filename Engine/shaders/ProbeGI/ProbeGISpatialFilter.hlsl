// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "ProbeGIShared.hlsli"

RWStructuredBuffer<float4> PGFilteredIrradiance : register(u0);

// Optional and disabled by default. Read the completed unfiltered current
// snapshot at t4..t6 and write a distinct irradiance resource. Never alias them.
[numthreads(64, 1, 1)]
void FilterProbesCS(uint3 groupId : SV_GroupID, uint threadId : SV_GroupIndex)
{
    uint update = groupId.x;
    if (update >= PGUpdateCount) return;
    uint slot = PGUpdateIndices[update];
    if (slot >= PGCapacity) return;
    PGProbe probe = PGProbes[slot];
    uint texelCount = PGIrradianceResolution * PGIrradianceResolution;
    [loop]
    for (uint texel = threadId; texel < texelCount; texel += 64)
    {
        uint address = slot * texelCount + texel;
        float4 original = PGIrradiance[address];
        if (!PGSlotValid(slot) || PGMetadata[slot].w != PGFrameIndex)
        { PGFilteredIrradiance[address] = original; continue; }
        float2 uv = (float2(texel % PGIrradianceResolution, texel / PGIrradianceResolution) + 0.5f)
            / PGIrradianceResolution;
        float3 direction = PGDirectionFromUV(uv);
        float3 sum = max(original.rgb, 0);
        float weightSum = 1;
        [unroll]
        for (uint neighbor = 0; neighbor < 6; ++neighbor)
        {
            int3 offset = 0;
            offset[neighbor >> 1] = (neighbor & 1u) != 0 ? 1 : -1;
            uint otherSlot = PGFindSlot(probe.clipmap, probe.worldCell + offset);
            if (!PGSlotValid(otherSlot)) continue;
            PGProbe other = PGProbes[otherSlot];
            if (other.epoch != probe.epoch) continue;
            float3 delta = other.position - probe.position;
            float distance = length(delta);
            float forward = PGVisibility(distance, PGReadMoments(slot, delta));
            float backward = PGVisibility(distance, PGReadMoments(otherSlot, -delta));
            // Both endpoints must see the connecting segment; a single-sided
            // test could move radiance across a thin wall between the probes.
            if (forward < 0.95f || backward < 0.95f) continue;
            float a = PGReadMoments(slot, direction).x;
            float b = PGReadMoments(otherSlot, direction).x;
            float depthAgreement = saturate(1 - abs(a - b) / max(probe.cellSize, 1.0e-4f));
            float weight = saturate(PGSpatialFilterStrength) * depthAgreement / 6.0f;
            sum += PGReadIrradiance(otherSlot, direction) * weight;
            weightSum += weight;
        }
        PGFilteredIrradiance[address] = float4(sum / weightSum, original.a);
    }
}
