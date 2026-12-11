// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "ProbeGIShared.hlsli"

RWStructuredBuffer<float4> PGSynchronizedIrradiance : register(u0);
RWStructuredBuffer<float2> PGSynchronizedMoments : register(u1);
RWStructuredBuffer<uint4> PGSynchronizedMetadata : register(u2);

// Code Modification - Probe GI Cache Synchronization: Maintain both cache copies without copying unchanged slots.
[numthreads(64, 1, 1)]
void SyncProbeCacheCS(uint3 groupId : SV_GroupID, uint threadId : SV_GroupIndex)
{
    const uint slot = PGUpdateIndices[groupId.x];
    if (slot >= PGCapacity) return;

    const uint irradianceCount = PGIrradianceResolution * PGIrradianceResolution;
    const uint momentCount = PGOcclusionResolution * PGOcclusionResolution;
    for (uint texel = threadId; texel < irradianceCount; texel += 64)
    {
        const uint address = slot * irradianceCount + texel;
        PGSynchronizedIrradiance[address] = PGIrradiance[address];
        // Code Modification - Probe Local Lighting History: Keep both atlas halves in phase across ping-pong swaps.
        if (PGLocalEpoch != 0)
        {
            const uint localAddress = address + PGCapacity * irradianceCount;
            PGSynchronizedIrradiance[localAddress] = PGIrradiance[localAddress];
        }
        // End of Code Modification - Probe Local Lighting History
        // Code Modification - Probe Local Lighting Groups: Mirror the secondary atlas before swapping buffers.
        if (PGSecondaryLocalEpoch != 0)
        {
            const uint secondaryAddress = address + 2 * PGCapacity * irradianceCount;
            PGSynchronizedIrradiance[secondaryAddress] = PGIrradiance[secondaryAddress];
        }
        // End of Code Modification - Probe Local Lighting Groups
    }
    for (uint texel = threadId; texel < momentCount; texel += 64)
    {
        const uint address = slot * momentCount + texel;
        PGSynchronizedMoments[address] = PGMoments[address];
    }
    if (threadId == 0)
        PGSynchronizedMetadata[slot] = PGMetadata[slot];
}
// End of Code Modification - Probe GI Cache Synchronization
