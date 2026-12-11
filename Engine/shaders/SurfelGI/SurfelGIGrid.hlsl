// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Surfel GI: Surfel lifetime and update selection.
// Every entry point here is dispatched by SurfelGIDX11.inl; slot numbers must match its bindings.
StructuredBuffer<float2> SGMoments : register(t8);
#define SG_READ_MOMENTS(index) SGMoments[index]
#include "SurfelGIGridLookup.hlsli"

Texture2D<float4> SGWorldPosition : register(t6);

RWStructuredBuffer<SGSurfel> SGSurfelsOutput : register(u0);
RWStructuredBuffer<uint> SGFreeList : register(u1);
RWStructuredBuffer<uint> SGCounters : register(u2);
RWStructuredBuffer<uint> SGUpdateList : register(u3);
RWStructuredBuffer<uint> SGLastSeen : register(u4);
RWStructuredBuffer<SGSurfelLight> SGLightOutput : register(u5);
RWStructuredBuffer<float2> SGMomentsOutput : register(u6);

[numthreads(64, 1, 1)]
void InitializeSurfelsCS(uint3 thread : SV_DispatchThreadID)
{
    uint slot = thread.x;
    if (slot == 0)
    {
        [unroll] for (uint i = 0; i < SG_COUNTER_COUNT; ++i)
            SGCounters[i] = 0;
        SGCounters[SG_COUNTER_FREE] = SGCapacity;
    }
    if (slot >= SGCapacity)
        return;
    SGSurfelsOutput[slot] = (SGSurfel)0;
    SGLightOutput[slot] = (SGSurfelLight)0;
    SGLastSeen[slot] = 0;
    // Pops take the top of the stack, so low slots are handed out first.
    SGFreeList[slot] = SGCapacity - 1u - slot;
    [unroll] for (uint texel = 0; texel < SG_MOMENT_TEXELS; ++texel)
        SGMomentsOutput[slot * SG_MOMENT_TEXELS + texel] = 0;
}

[numthreads(1, 1, 1)]
void BeginFrameCS()
{
    // Atomic exchanges: with plain stores FXC dropped the resets of the slots it had just read, so the
    // per-frame counters kept accumulating.
    uint previous;
    InterlockedExchange(SGCounters[SG_COUNTER_ALIVE], 0u, previous);
    InterlockedExchange(SGCounters[SG_COUNTER_PREVIOUS_ALIVE], previous, previous);
    InterlockedExchange(SGCounters[SG_COUNTER_UPDATES], 0u, previous);
    InterlockedExchange(SGCounters[SG_COUNTER_REFS], 0u, previous);
    InterlockedExchange(SGCounters[SG_COUNTER_SPAWNED], 0u, previous);
    InterlockedExchange(SGCounters[SG_COUNTER_RECYCLED], 0u, previous);
    InterlockedExchange(SGCounters[SG_COUNTER_DROPPED_REFS], 0u, previous);
}

// Coverage of a surfel's own position by the other surfels, from last frame's lists.
float SGNeighbourCoverage(uint slot, SGSurfel surfel)
{
    uint first, count, total;
    if (!SGCellRange(surfel.position, first, count, total))
        return 0.0f;
    float3 normal = SGUnpackNormal(surfel.normal);
    float coverage = 0.0f;
    [loop]
    for (uint i = 0; i < count; ++i)
    {
        uint other = SGCellRef(first, count, total, i);
        if (other == slot || other >= SGCapacity)
            continue;
        SGSurfel neighbour = SGSurfelsOutput[other];
        if ((neighbour.flags & SG_SURFEL_ALIVE) == 0)
            continue;
        coverage += SGVisibleSurfelWeight(other, neighbour, surfel.position, normal, 1.0f);
    }
    return coverage * SGCellSumScale(count, total);
}

// True when the current view shows a surface well behind the surfel at its own pixel: the geometry the surfel
// was placed on has moved or disappeared (a door, a moving object). The nearest of a 3x3 pixel neighbourhood is
// used, so a surfel on a silhouette still finds its own surface and is never removed by mistake.
bool SGSurfelIsFloating(SGSurfel surfel)
{
    float4 clip = mul(float4(surfel.position, 1.0f), SGWorldToClip);
    if (clip.w <= 0.05f)
        return false;
    float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f;
    if (any(uv <= 0.01f) || any(uv >= 0.99f))
        return false;
    int2 size = int2(SGWidth, SGHeight);
    int2 center = int2(uv * size);
    float surfelDistance = length(surfel.position - SGCamera);
    float nearest = 1.0e30f;
    [unroll] for (int y = -1; y <= 1; ++y)
    [unroll] for (int x = -1; x <= 1; ++x)
    {
        float4 receiver = SGWorldPosition.Load(int3(clamp(center + int2(x, y), 0, size - 1), 0));
        nearest = min(nearest, receiver.w > 0.0f ? length(receiver.xyz - SGCamera) : 1.0e30f);
    }
    return nearest > surfelDistance + max(0.15f, 3.0f * surfel.radius) + 0.02f * surfelDistance;
}

void SGRecycle(uint slot, SGSurfel surfel)
{
    surfel.flags = 0;
    surfel.radius = 0;
    SGSurfelsOutput[slot] = surfel;
    SGLightOutput[slot] = (SGSurfelLight)0;
    uint top;
    InterlockedAdd(SGCounters[SG_COUNTER_FREE], 1u, top);
    if (top < SGCapacity)
        SGFreeList[top] = slot;
    InterlockedAdd(SGCounters[SG_COUNTER_RECYCLED], 1u);
}

[numthreads(64, 1, 1)]
void UpdateSurfelsCS(uint3 thread : SV_DispatchThreadID)
{
    uint slot = thread.x;
    if (slot >= SGCapacity)
        return;
    SGSurfel surfel = SGSurfelsOutput[slot];
    if ((surfel.flags & SG_SURFEL_ALIVE) == 0)
        return;

    uint unseen = SGFrame - SGLastSeen[slot];
    int3 cell;
    uint cascade = SGFindCascade(surfel.position, cell);
    // Never recycle a surfel that was visible in the last frames: removing it would change the image.
    // The apply pass marks from a 4x4 pixel pattern that rotates over 16 frames, so a partly hidden surfel can
    // go a few frames without a mark while still on screen.
    bool recentlySeen = unseen <= 16u;
    if (!recentlySeen)
    {
        uint previousAlive = SGCounters[SG_COUNTER_PREVIOUS_ALIVE];
        float occupancy = float(previousAlive) / float(max(SGCapacity, 1u));
        bool crowded = occupancy > SGRecycleOccupancy && unseen > SGUnseenFrames
            && SGHashFloat(slot ^ SGHash(SGFrame)) < 0.05f + 0.45f * saturate(float(unseen) / float(max(SGMaxLife, 1u)));
        // A surfel in view that no surface supports any more is stale lighting; staggered so a single frame of
        // disagreement (for example a thin object passing in front) never removes it.
        bool floating = ((slot + SGFrame) & 3u) == 0u && SGSurfelIsFloating(surfel);
        if (cascade >= SG_MAX_CASCADES || unseen > SGMaxLife || crowded || floating)
        {
            SGRecycle(slot, surfel);
            return;
        }
    }
    else
    {
        // Follow the distance-based size slowly; a sudden size change would pop the reconstruction.
        // A surfel may shrink as the camera approaches, but never grows past its spawn radius: growing as the
        // camera moved away over-covered the neighbourhood, the density rule then recycled converged surfels and
        // walking back replaced them with fresh ones, so the same view came back with different lighting.
        float spawnRadius = f16tof32(surfel.flags >> 16);
        uint radiusCascade = min(cascade, SGCascadeCount - 1u);
        float target = SGTargetRadius(surfel.position);
        if (spawnRadius > 0.0f)
            target = min(target, spawnRadius);
        // The per-cascade floor wins over the spawn radius: surfels placed before the floor existed (or while the
        // camera was close) grow to it and the density rule then thins the over-covered region.
        target = SGCascadeRadius(target, radiusCascade);
        surfel.radius = lerp(surfel.radius, target, 0.1f);
        // The cell lists can only represent radii up to the cascade bound; a surfel above it after a cascade
        // change is clamped at once instead of lerping (it would be cut at cell borders in the meantime).
        surfel.radius = min(surfel.radius, SGMaxRadius(min(cascade, SGCascadeCount - 1u)));
        SGSurfelsOutput[slot] = surfel;

        // Thin out regions that became over-covered (for example after the camera moved away and radii grew).
        // A staggered subset is tested each frame; a converged neighbourhood hides the removal.
        SGSurfelLight light = SGLightOutput[slot];
        // A surfel whose updates never produced a valid sample (inside geometry, all back faces) is not lighting
        // anything; recycle it so the spawn rule can place a working one.
        if (SGSampleCount(light) <= 0.0f && surfel.updates >= 64u)
        {
            SGRecycle(slot, surfel);
            return;
        }
        if (((slot + SGFrame) & 7u) == 0u && SGSampleCount(light) >= 4.0f
            && SGNeighbourCoverage(slot, surfel) > SGMaxCoverage && SGHashFloat(slot * 3u + SGFrame) < 0.25f)
        {
            SGRecycle(slot, surfel);
            return;
        }
    }

    InterlockedAdd(SGCounters[SG_COUNTER_ALIVE], 1u);
    if (unseen > SGUnseenFrames)
        return;

    // Half of the update list is a rotating window over the slots, the other half serves young surfels.
    uint roundRobinCapacity = max(SGUpdateCapacity / 2u, 1u);
    uint previousAlive = max(SGCounters[SG_COUNTER_PREVIOUS_ALIVE], 1u);
    uint period = max((previousAlive + roundRobinCapacity - 1u) / roundRobinCapacity, 1u);
    bool scheduled = (slot % period) == (SGFrame % period);
    bool young = SGSampleCount(SGLightOutput[slot]) < 4.0f;
    // Every surfel in view is refined every frame, as in the reference surfel GI; the rotating window only keeps
    // the rest of the cache from going stale. Visible surfels are few (hundreds to a few thousand), so this is
    // where the ray budget does the most good.
    bool inView = unseen <= 1u;
    // Code Modification - Surfel GI Ray Cost: visible surfels are refreshed every SGInViewInterval frames, staggered
    // by slot so each frame traces the same share; young surfels keep their every-frame warm-up above.
    inView = inView && ((slot + SGFrame) % max(SGInViewInterval, 1u)) == 0u;
    // End of Code Modification - Surfel GI Ray Cost
    if (scheduled || inView || (young && recentlySeen))
    {
        uint index;
        InterlockedAdd(SGCounters[SG_COUNTER_UPDATES], 1u, index);
        if (index < SGUpdateCapacity)
            SGUpdateList[index] = slot;
    }
}
// End of Code Modification - Surfel GI
