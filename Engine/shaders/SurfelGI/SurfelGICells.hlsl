// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Surfel GI: Camera-centred cell lists (count, prefix sum, fill), rebuilt every frame so
// receivers read a compact list without atomics. Slot numbers must match SurfelGIDX11.inl.
#include "SurfelGIShared.hlsli"

StructuredBuffer<SGSurfel> SGSurfels : register(t0);
StructuredBuffer<uint> SGCellCount : register(t2);
StructuredBuffer<uint> SGCellOffset : register(t3);
StructuredBuffer<uint> SGBlockOffsets : register(t5);

RWStructuredBuffer<uint> SGCellCountOutput : register(u0);
RWStructuredBuffer<uint> SGCellOffsetOutput : register(u1);
RWStructuredBuffer<uint> SGBlockSums : register(u2);
RWStructuredBuffer<uint> SGCellFill : register(u3);
RWStructuredBuffer<uint> SGCellRefsOutput : register(u4);
RWStructuredBuffer<uint> SGGridCounters : register(u5);

// Visits the cells a surfel overlaps in its own cascade and both neighbours. A receiver uses the finest cascade
// containing it, which can differ from the surfel's cascade only near a cascade boundary.
#define SG_FOR_EACH_SURFEL_CELL(surfel, BODY) \
{ \
    int3 ownCell; \
    uint ownCascade = SGFindCascade(surfel.position, ownCell); \
    if (ownCascade < SG_MAX_CASCADES) \
    { \
        uint firstCascade = ownCascade > 0u ? ownCascade - 1u : 0u; \
        uint lastCascade = min(ownCascade + 1u, SGCascadeCount - 1u); \
        [loop] for (uint cascade = firstCascade; cascade <= lastCascade; ++cascade) \
        { \
            float size = SGCascadeCellSize(cascade); \
            int3 low = int3(floor((surfel.position - surfel.radius * SG_GATHER_SCALE) / size)) - SGCascadeOrigin[cascade].xyz; \
            int3 high = int3(floor((surfel.position + surfel.radius * SG_GATHER_SCALE) / size)) - SGCascadeOrigin[cascade].xyz; \
            low = max(low, 0); \
            high = min(min(high, int(SG_GRID_RES) - 1), low + 3); \
            if (any(low > high)) continue; \
            [loop] for (int z = low.z; z <= high.z; ++z) \
            [loop] for (int y = low.y; y <= high.y; ++y) \
            [loop] for (int x = low.x; x <= high.x; ++x) \
            { \
                uint cellIndex = SGCellIndex(cascade, int3(x, y, z)); \
                BODY \
            } \
        } \
    } \
}

[numthreads(64, 1, 1)]
void CountCellsCS(uint3 thread : SV_DispatchThreadID)
{
    uint slot = thread.x;
    if (slot >= SGCapacity)
        return;
    SGSurfel surfel = SGSurfels[slot];
    if ((surfel.flags & SG_SURFEL_ALIVE) == 0 || surfel.radius <= 0.0f)
        return;
    SG_FOR_EACH_SURFEL_CELL(surfel, { InterlockedAdd(SGCellCountOutput[cellIndex], 1u); })
}

groupshared uint SGScanShared[SG_SCAN_GROUP];

// Inclusive Hillis-Steele scan of one group; returns the exclusive prefix of this thread.
uint SGGroupExclusiveScan(uint value, uint index)
{
    SGScanShared[index] = value;
    GroupMemoryBarrierWithGroupSync();
    [unroll]
    for (uint offset = 1; offset < SG_SCAN_GROUP; offset <<= 1)
    {
        uint addend = index >= offset ? SGScanShared[index - offset] : 0u;
        GroupMemoryBarrierWithGroupSync();
        SGScanShared[index] += addend;
        GroupMemoryBarrierWithGroupSync();
    }
    return SGScanShared[index] - value;
}

[numthreads(SG_SCAN_GROUP, 1, 1)]
void ScanBlocksCS(uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    uint cell = group.x * SG_SCAN_GROUP + index;
    uint cellCount = SGCascadeCount * SG_CELLS_PER_CASCADE;
    uint value = cell < cellCount ? SGCellCount[cell] : 0u;
    uint prefix = SGGroupExclusiveScan(value, index);
    if (cell < cellCount)
        SGCellOffsetOutput[cell] = prefix;
    if (index == SG_SCAN_GROUP - 1u)
        SGBlockSums[group.x] = prefix + value;
}

[numthreads(SG_SCAN_GROUP, 1, 1)]
void ScanBlockSumsCS(uint index : SV_GroupIndex)
{
    uint cellCount = SGCascadeCount * SG_CELLS_PER_CASCADE;
    uint blocks = (cellCount + SG_SCAN_GROUP - 1u) / SG_SCAN_GROUP;
    uint value = index < blocks ? SGBlockSums[index] : 0u;
    uint prefix = SGGroupExclusiveScan(value, index);
    if (index < blocks)
        SGBlockSums[index] = prefix;
}

[numthreads(64, 1, 1)]
void AddBlockOffsetsCS(uint3 thread : SV_DispatchThreadID)
{
    uint cell = thread.x;
    if (cell < SGCascadeCount * SG_CELLS_PER_CASCADE)
        SGCellOffsetOutput[cell] += SGBlockOffsets[cell / SG_SCAN_GROUP];
}

[numthreads(64, 1, 1)]
void FillCellsCS(uint3 thread : SV_DispatchThreadID)
{
    uint slot = thread.x;
    if (slot >= SGCapacity)
        return;
    SGSurfel surfel = SGSurfels[slot];
    if ((surfel.flags & SG_SURFEL_ALIVE) == 0 || surfel.radius <= 0.0f)
        return;
    SG_FOR_EACH_SURFEL_CELL(surfel,
    {
        uint local;
        InterlockedAdd(SGCellFill[cellIndex], 1u, local);
        uint target = SGCellOffset[cellIndex] + local;
        if (target < SGRefCapacity)
        {
            SGCellRefsOutput[target] = slot;
            InterlockedAdd(SGGridCounters[SG_COUNTER_REFS], 1u);
        }
        else
            InterlockedAdd(SGGridCounters[SG_COUNTER_DROPPED_REFS], 1u);
    })
}
// End of Code Modification - Surfel GI
