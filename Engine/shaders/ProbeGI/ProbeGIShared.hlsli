// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#ifndef PROBE_GI_SHARED_HLSLI
#define PROBE_GI_SHARED_HLSLI

// All radiance is scene-linear. The irradiance cache stores E / pi.
// A descriptor's generation and epoch must match its cache metadata before use.
// A/B switch only: fixed cell centers can miss a small aperture forever.
// Keep Trace and Integrate compiled with the same value.
#ifndef PROBE_GI_JITTER_RAYS
#define PROBE_GI_JITTER_RAYS 1
#endif

#include "ProbeGIFieldData.cfi"

// Code Modification - Surface Radiosity Coverage: Share the nominal anchor spacing with the screen resolve.
static const float PGSurfaceAnchorSpacing = 0.12f;
// End of Code Modification - Surface Radiosity Coverage

struct PGLight
{
    float3 position; uint type;
    float3 direction; float range;
    float3 color; float intensity;
    float cosInner; float cosOuter; uint castsShadow; float attenuationBulbSize; // Code Modification - Probe Light Attenuation
};

// Code Modification - Probe Light Attribution: Keep local light energy separate without expanding the ray buffer.
struct PGRayResult
{
    float3 radianceWithoutDirectLocal; float distance;
    uint flags; float3 directLocalRadiance;
};
// End of Code Modification - Probe Light Attribution

cbuffer PGConstants : register(b0)
{
    uint PGCapacity; uint PGClipmapCount; uint PGUpdateCount; uint PGFrameIndex;
    uint PGRaysPerProbe; uint PGIrradianceResolution; uint PGOcclusionResolution; uint PGLightCount;
    float PGTraceDistance; float PGRayBias; float PGHistoryWeight; float PGFeedbackGain;
    float PGNormalBias; float PGNearViewBias; float PGVisibilityFloor; float PGMinVariance;
    float PGRadianceClamp; float PGOcclusionExponent; float PGBackfaceThreshold; float PGMinFrontfaceDistance;
    float3 PGCameraPosition; uint PGSkyMissAllowed;
    float3 PGSkyUpper; uint PGOutputWidth;
    float3 PGSkyLower; uint PGOutputHeight;
    float3 PGCoverageCenter; float PGCoverageRadius;
    uint PGTlasCount; uint PGInstanceCount; uint PGCoverageComplete; uint PGMaterialTextureSize;
    float PGPreExposure; uint PGApplyAlbedo; float PGSpatialFilterStrength; float PGEmissionScale;
    float4x4 PGWorldToClip;
    // Code Modification - Probe GI Live Sky: Match the host constant buffer layout.
    uint PGSurfacePlacement; float PGLiveSkyScale; uint PGLocalEpoch; uint PGSecondaryLocalEpochValue; // Code Modification - Probe Local Lighting Groups
    float PGClipmapBlendCells; uint PGDistanceBlend; // Code Modification - Probe Distance Transition
    uint PGFilterMatchedVisibility; // Code Modification - Probe Angular Visibility
    float PGFarViewBias; // Code Modification - Probe Distant Sampling
    uint PGPublicationFadeFrames; // Code Modification - Probe Publication Fade
    float PGRecurrentSaturation; // Code Modification - Probe Bounce Chroma
    float PGSurfaceGather; // Code Modification - Probe Surface Gather
    uint PGSurfaceFlags; // Code Modification - Adaptive Screen Probes: Bits select debug, screen layout, and secondary placement.
    // Code Modification - Probe GI Surface Stability: Zero values select the original anchors, accumulation and feedback.
    uint PGSurfaceAnchorMode; float PGSurfaceGridSpacing; uint PGSurfaceHistoryFrames; float PGSurfaceFireflyRatio;
    uint PGFeedbackCoverage;
    // End of Code Modification - Probe GI Surface Stability
    // Code Modification - Screen Probe Filtering: Per-probe traces, spatial and temporal filtering for Screen Probe Gather.
    uint PGScreenProbeFiltering; float PGScreenProbeTemporalFrames; uint PGScreenProbeHistoryValid;
    float4x4 PGPreviousWorldToClip;
    // End of Code Modification - Screen Probe Filtering
    // Code Modification - Surface Ray Guiding: Guided sampling mix and plane-aware neighbor weight; zero keeps the original path.
    float PGSurfaceRayGuiding; float PGSurfaceSpatialFilter; float2 PGGuidingPadding;
    // End of Code Modification - Surface Ray Guiding
};

// Code Modification - Screen Probe Filtering: 0 keeps the shared world-cell history, 1 adds fresh per-probe traces
// with spatial filtering, 2 also accumulates the probes in screen space with reprojection.
bool PGUsesFreshScreenProbes()
{
    return (PGSurfaceFlags & 2u) != 0u && PGScreenProbeFiltering != 0u;
}
// End of Code Modification - Screen Probe Filtering

// Code Modification - Probe GI Surface Stability: The coverage fade must use the spacing of the active anchor layout.
float PGActiveSurfaceAnchorSpacing()
{
    return PGSurfaceAnchorMode != 0u ? PGSurfaceGridSpacing : PGSurfaceAnchorSpacing;
}
// End of Code Modification - Probe GI Surface Stability

// Code Modification - Screen Probe Gather: The layout persists with screen tracing disabled.
bool PGUsesScreenProbeLayout()
{
    return (PGSurfaceFlags & 2u) != 0u;
}

uint PGSurfaceTileSize()
{
    // Code Modification - Screen Probe Full Resolution Gather: Bit 26; 12 pixel tiles at full resolution keep the probe density.
    if (PGUsesScreenProbeLayout())
        return (PGSurfaceFlags & 67108864u) != 0u ? ((PGSurfaceFlags & 268435456u) != 0u ? 24u : 12u) : 6u; // Code Modification - Frame Cost Reduction: Bit 28 selects 24 pixel tiles.
    return 8u;
    // End of Code Modification - Screen Probe Full Resolution Gather
}

// Code Modification - Screen Probe Checkerboard: Bit 25; half of the probes trace each frame, alternating by tile parity.
bool PGScreenProbeCheckerboard()
{
    return (PGSurfaceFlags & 33554432u) != 0u;
}

bool PGScreenProbeSkipsTrace(uint2 tile)
{
    return PGScreenProbeCheckerboard() && ((tile.x + tile.y + PGFrameIndex) & 1u) != 0u;
}
// End of Code Modification - Screen Probe Checkerboard

// Code Modification - Screen Probe Jitter: Screen probes move inside their tile on a fixed 4x4 sequence, so temporal
// accumulation covers the whole tile instead of one pixel; reprojection uses the stored probe position, not the tile.
uint2 PGScreenProbeOffset(uint tilePixels)
{
    if ((PGSurfaceFlags & 16384u) == 0u || !PGUsesScreenProbeLayout())
        return uint2(tilePixels / 2u, tilePixels / 2u);
    static const uint2 sequence[16] = {uint2(0, 0), uint2(2, 2), uint2(2, 0), uint2(0, 2), uint2(1, 1), uint2(3, 3), uint2(3, 1), uint2(1, 3),
                                       uint2(1, 0), uint2(3, 2), uint2(3, 0), uint2(1, 2), uint2(0, 1), uint2(2, 3), uint2(2, 1), uint2(0, 3)};
    // Code Modification - Screen Probe Checkerboard: A tile traces every other frame, so the sequence advances at half rate
    // to give each tile all sixteen positions instead of only the ones that fall on its own frame parity.
    const uint2 cell = sequence[(PGScreenProbeCheckerboard() ? PGFrameIndex >> 1u : PGFrameIndex) & 15u];
    // End of Code Modification - Screen Probe Checkerboard
    // Spread the 4x4 pattern over the interior of the tile, leaving a one pixel border for the plane tests.
    return 1u + (cell * (tilePixels - 2u) + 2u) / 4u;
}

int2 PGScreenProbePixel(int2 tile, int tilePixels, int2 size)
{
    return min(tile * tilePixels + int2(PGScreenProbeOffset(uint(tilePixels))), size - 1);
}
// End of Code Modification - Screen Probe Jitter

// Code Modification - Screen Probe Debug Views: Bits 20 to 23 select a Screen Probe Gather debug view (0 off, the original path).
// 1 placement, 2 raw probe radiance, 3 after the spatial filter, 4 after the temporal pass, 5 ray hit type, 6 hit distance,
// 7 history length, 8 spatial noise, 9 BVH traversal cost.
#define PG_SCREEN_DEBUG_PLACEMENT 1u
#define PG_SCREEN_DEBUG_RAW 2u
#define PG_SCREEN_DEBUG_SPATIAL 3u
#define PG_SCREEN_DEBUG_TEMPORAL 4u
#define PG_SCREEN_DEBUG_HIT_TYPE 5u
#define PG_SCREEN_DEBUG_HIT_DISTANCE 6u
#define PG_SCREEN_DEBUG_HISTORY 7u
#define PG_SCREEN_DEBUG_NOISE 8u
#define PG_SCREEN_DEBUG_COST 9u
// Shared heat ramp limit for the traversal cost view: mean BVH node visits per ray.
#define PG_DEBUG_COST_MAXIMUM 160.0f

uint PGScreenProbeDebugView()
{
    return (PGSurfaceFlags >> 20u) & 15u;
}

// The trace pass writes per-probe ray statistics only for the views that display them.
bool PGScreenProbeDebugRayStats()
{
    const uint view = PGScreenProbeDebugView();
    return view == PG_SCREEN_DEBUG_HIT_TYPE || view == PG_SCREEN_DEBUG_HIT_DISTANCE || view == PG_SCREEN_DEBUG_COST;
}

// Blue (0) -> cyan -> green -> yellow -> red (1), the same ramp for every heat map view.
float3 PGDebugHeatRamp(float t)
{
    t = saturate(t);
    return saturate(float3(1.5f - abs(4.0f * t - 4.0f), 1.5f - abs(4.0f * t - 2.0f), 1.5f - abs(4.0f * t)));
}
// End of Code Modification - Screen Probe Debug Views

// Code Modification - Screen Probe Near Field: Bit 24; screen probe rays trace only this far in the BVH and read the world probe
// field beyond it. Two finest-cascade cells keep the hand-off point outside the receiving probe's own cell.
bool PGScreenProbeNearField()
{
    return (PGSurfaceFlags & 16777216u) != 0u;
}
// End of Code Modification - Screen Probe Near Field
// End of Code Modification - Screen Probe Gather

// Code Modification - Adaptive Screen Probes: The secondary atlas region stores the local pixel with its confidence.
bool PGUsesAdaptiveScreenProbes()
{
    return (PGSurfaceFlags & 4u) != 0u;
}

float PGEncodeSecondaryProbe(uint2 offset, uint tileSize, float confidence)
{
    return confidence > 0.0f ? 1u + offset.y * tileSize + offset.x + 0.5f * confidence : 0.0f;
}
// End of Code Modification - Adaptive Screen Probes

// Code Modification - Probe Local Lighting Groups: Keep the original variants free of secondary atlas work.
#if PROBE_GI_SECONDARY_LOCAL_HISTORY
#define PGSecondaryLocalEpoch PGSecondaryLocalEpochValue
#else
#define PGSecondaryLocalEpoch 0u
#endif
// End of Code Modification - Probe Local Lighting Groups

// Code Modification - Probe GI Smooth Weights: Bit 3 of the placement word selects the smooth weights in the compute gather.
#define PGSmoothProbeWeights ((PGSurfacePlacement & 8u) != 0)
// End of Code Modification - Probe GI Smooth Weights
StructuredBuffer<PGProbe> PGProbes : register(t0);
StructuredBuffer<PGClipmap> PGClipmaps : register(t1);
StructuredBuffer<uint> PGIndirection : register(t2);
StructuredBuffer<uint> PGUpdateIndices : register(t3);
StructuredBuffer<float4> PGIrradiance : register(t4);
StructuredBuffer<float2> PGMoments : register(t5);
StructuredBuffer<uint4> PGMetadata : register(t6);
StructuredBuffer<PGLight> PGLights : register(t7);
StructuredBuffer<PGRayResult> PGRays : register(t8);

// Code Modification - Probe Distant Sampling: Apply the distant offset only in the native compute gather.
float PGViewBiasAtDistance(float cameraDistance)
{
    if (PGFarViewBias <= 0.0f || PGClipmapCount == 0)
        return PGNearViewBias;

    const PGClipmap finest = PGClipmaps[0];
    const float span = (finest.resolution - 1u) * finest.cellSize;
    return lerp(PGNearViewBias, PGFarViewBias, smoothstep(2.0f * span, 4.0f * span, cameraDistance));
}

// The shared sampler reads PGViewBias inside PGSampleField with towardViewer in scope.
#define PGViewBias PGViewBiasAtDistance(length(towardViewer))
#include "ProbeGIFieldSampling.cfi"
#undef PGViewBias
// End of Code Modification - Probe Distant Sampling

uint PGRayResolution()
{
    return (uint)(sqrt((float)PGRaysPerProbe) + 0.5f);
}

uint PGMixRayBits(uint value)
{
    value ^= value >> 16u;
    value *= 0x7feb352du;
    value ^= value >> 15u;
    value *= 0x846ca68bu;
    return value ^ (value >> 16u);
}

float2 PGRaySampleUV(uint rayIndex, uint slot, uint generation)
{
    uint n = PGRayResolution();
    float2 offset = 0.5f;
#if PROBE_GI_JITTER_RAYS
    uint seed = PGMixRayBits(slot ^ PGMixRayBits(generation + 0x9e3779b9u)
        ^ PGMixRayBits(PGFrameIndex + 0x85ebca6bu));
    uint x = PGMixRayBits(seed ^ (rayIndex * 0x9e3779b9u));
    uint y = PGMixRayBits(x ^ 0x68bc21ebu);
    // 16-bit open intervals stay strictly inside each cell even after float
    // addition/division. A rounded value of 1 would corrupt moment indexing.
    offset = (float2(x & 65535u, y & 65535u) + 0.5f) * (1.0f / 65536.0f);
#endif
    return (float2(rayIndex % n, rayIndex / n) + offset) / n;
}

float3 PGRayDirection(uint rayIndex, uint slot, uint generation)
{
    return PGDirectionFromUV(PGRaySampleUV(rayIndex, slot, generation));
}

float3 PGSkyRadiance(float3 direction)
{
    return max(lerp(PGSkyLower, PGSkyUpper, saturate(direction.z * 0.5f + 0.5f)), 0);
}

bool PGSegmentCovered(float3 origin, float3 direction, float distance)
{
    // A full segment needs a host-confirmed geometry snapshot. A radius alone
    // does not prove that streamed or budget-excluded geometry was included.
    float3 end = origin + direction * distance;
    float radiusSquared = PGCoverageRadius * PGCoverageRadius;
    return PGCoverageComplete != 0 && PGCoverageRadius > 0
        && dot(origin - PGCoverageCenter, origin - PGCoverageCenter) <= radiusSquared
        && dot(end - PGCoverageCenter, end - PGCoverageCenter) <= radiusSquared;
}

#endif
