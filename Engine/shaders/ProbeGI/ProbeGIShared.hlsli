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
};

// Code Modification - Screen Probe Gather: The layout persists with screen tracing disabled.
bool PGUsesScreenProbeLayout()
{
    return (PGSurfaceFlags & 2u) != 0u;
}

uint PGSurfaceTileSize()
{
    return PGUsesScreenProbeLayout() ? 6u : 8u;
}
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
