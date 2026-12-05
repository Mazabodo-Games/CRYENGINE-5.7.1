#include "ProbeGIShared.hlsli"

#ifndef PROBE_GI_USE_MATERIAL_ATLAS
#define PROBE_GI_USE_MATERIAL_ATLAS 1
#endif

SamplerState PGMaterialSampler : register(s0);
#if PROBE_GI_USE_MATERIAL_ATLAS
#define SVO_BVH_MATERIAL_ATLAS
#define SVO_BVH_ATLAS_SAMPLER PGMaterialSampler
#endif
#define SVO_BVH_REQUIRE_ALPHA_RESIDENCY
#include "CommonSVOBvh.cfi"

RWStructuredBuffer<PGRayResult> PGTraceOutput : register(u0);

// Code Modification - Probe GI Live Sky: Use only the upper hemisphere and let the directional light supply the sun disc.
TextureCube<float4> PGLiveSky : register(t13);

float3 PGEvaluateSkyMiss(float3 direction)
{
    if (PGLiveSkyScale <= 0.0f)
        return PGSkyRadiance(direction);

    float weight = smoothstep(0.0f, 0.06f, direction.z);
    if (weight <= 0.0f)
        return 0;
    if (PGLightCount > 0 && PGLights[0].type == 0)
    {
        float sunAlignment = dot(direction, -PGSafeNormal(PGLights[0].direction));
        weight *= 1.0f - smoothstep(0.9995f, 0.9998f, sunAlignment);
    }
    return max(PGLiveSky.SampleLevel(PGMaterialSampler, direction, 0.0f).rgb, 0.0f) * (weight * PGLiveSkyScale);
}
// End of Code Modification - Probe GI Live Sky

float PGShadowVisibility(float3 origin, float3 direction, float distance)
{
    if (!PGSegmentCovered(origin, direction, distance)) return 0;
    SSvoBvhHit shadow = SvoBvhTraceInternal(origin, direction, distance,
        uint2(PGTlasCount, PGInstanceCount), true);
    // A confirmed blocker is sufficient. An incomplete miss is never visibility.
    if (shadow.bHit || shadow.bIncomplete) return 0;
    return 1;
}

// Code Modification - Probe Light Attribution: Reuse each hit and shadow ray for both source groups.
float3 PGEvaluateDirect(float3 position, float3 geometricNormal, float3 shadingNormal, out float3 localIrradiance, out float3 secondaryIrradiance)
{
    float3 directionalIrradiance = 0;
    localIrradiance = 0;
    secondaryIrradiance = 0; // Code Modification - Probe Local Lighting Groups
    [loop]
    for (uint lightIndex = 0; lightIndex < PGLightCount; ++lightIndex)
    {
        PGLight light = PGLights[lightIndex];
        if (light.intensity <= 0) continue;
        float3 towardLight = -PGSafeNormal(light.direction);
        float distance = PGTraceDistance;
        float attenuation = 1;
        if (light.type != 0)
        {
            float3 delta = light.position - position;
            distance = length(delta);
            if (distance <= 1.0e-5f || light.range <= 0 || distance >= light.range) continue;
            towardLight = delta / distance;
            float ratio = distance / light.range;
            float window = saturate(1 - ratio * ratio * ratio * ratio);
            attenuation = window * window / max(distance * distance, 1.0e-4f);
            // Code Modification - Probe Light Attenuation: Match the renderer's bulb normalization and final 20% fade.
            if (light.attenuationBulbSize > 0.0f)
            {
                float bulb = light.attenuationBulbSize;
                float edgeFade = saturate((1.0f - ratio) * 5.0f);
                float normalized = edgeFade * (1.0f + bulb) / max(distance, bulb);
                attenuation = normalized * normalized;
            }
            else if (light.attenuationBulbSize < 0.0f)
                attenuation = saturate(1.0f - ratio);
            // End of Code Modification - Probe Light Attenuation
            if (light.type == 2)
            {
                float coneCosine = dot(-towardLight, PGSafeNormal(light.direction));
                float cone = saturate((coneCosine - light.cosOuter) /
                    max(light.cosInner - light.cosOuter, 1.0e-5f));
                attenuation *= cone * cone;
            }
        }
        float cosine = saturate(dot(shadingNormal, towardLight));
        if (cosine <= 0 || attenuation <= 0) continue;
        float visibility = 1;
        if ((light.castsShadow & 1u) != 0)
        {
            float side = dot(geometricNormal, towardLight) >= 0 ? 1 : -1;
            float3 origin = position + geometricNormal * (side * PGRayBias);
            visibility = PGShadowVisibility(origin, towardLight, max(distance - 2 * PGRayBias, PGRayBias));
        }
        float3 contribution = max(light.color, 0) * (light.intensity * attenuation * cosine * visibility);
        if (light.type == 0) directionalIrradiance += contribution;
        // Code Modification - Probe Local Lighting Groups: The spare shadow flag bit carries stable group membership.
        else if (PGSecondaryLocalEpoch != 0 && (light.castsShadow & 2u) != 0) secondaryIrradiance += contribution;
        else localIrradiance += contribution;
        // End of Code Modification - Probe Local Lighting Groups
    }
    return directionalIrradiance;
}
// End of Code Modification - Probe Light Attribution

// Code Modification - Surface Radiosity History: Read only the previous generation during diffuse transport.
bool PGReadHitSurfaceHistory(SSvoBvhHit hit, float3 normal, out float3 radiance);

// Code Modification - Screen-Space Probe Gather: Propose short hits from visible depth and use the shared geometry shading for confirmed hits.
Texture2D<float4> PGSurfacePosition : register(t10);
Texture2D<float4> PGSurfaceNormal : register(t11);

bool PGTraceVisibleSurface(float3 origin, float3 direction, float traceLength, out SSvoBvhHit hit)
{
    hit = (SSvoBvhHit)0;
    const float bias = max(PGRayBias, 0.005f);
    const float start = 4.0f * bias;
    const float end = min(traceLength, 2.0f);
    if (start >= end)
        return false;

    const uint2 size = uint2(PGOutputWidth, PGOutputHeight);
    const float4 startClip = mul(float4(origin, 1.0f), PGWorldToClip);
    const float4 deltaClip = mul(float4(direction, 0.0f), PGWorldToClip);
    float lastVisibleDistance = -1.0f;
    [loop]
    for (uint i = 0; i < 16u; ++i)
    {
        const float step = float(i) / 15.0f;
        const float distance = lerp(start, end, step * step);
        const float4 rayClip = startClip + deltaClip * distance;
        if (rayClip.w <= 1.0e-5f)
            return false;
        const float2 uv = rayClip.xy / rayClip.w * float2(0.5f, -0.5f) + 0.5f;
        if (any(uv <= 0.0f) || any(uv >= 1.0f))
            return false;
        const int3 texel = int3(int2(uv * size), 0);
        const float4 receiver = PGSurfacePosition.Load(texel);
        if (receiver.w <= 0.0f || !all(isfinite(receiver.xyz)))
        {
            lastVisibleDistance = -1.0f;
            continue;
        }

        const float receiverDepth = mul(float4(receiver.xyz, 1.0f), PGWorldToClip).w;
        if (rayClip.w <= receiverDepth)
        {
            lastVisibleDistance = distance;
            continue;
        }
        if (lastVisibleDistance < 0.0f)
            return false;

        const float3 normal = PGSafeNormal(PGSurfaceNormal.Load(texel).xyz);
        const float facing = dot(normal, direction);
        if (facing > -0.15f)
            return false;
        const float planeDistance = dot(receiver.xyz - origin, normal) / facing;
        const float tolerance = max(0.025f, 2.0f * bias);
        if (planeDistance < max(start, lastVisibleDistance - tolerance) || planeDistance > distance + tolerance)
            return false;

        // Confirm locally to preserve triangle material, cutout, and geometric normal semantics at a screen hit.
        const float refineStart = max(start, planeDistance - tolerance);
        const float refineEnd = min(traceLength, planeDistance + tolerance);
        hit = SvoBvhTrace(origin + direction * refineStart, direction, refineEnd - refineStart,
            uint2(PGTlasCount, PGInstanceCount));
        if (!hit.bHit || hit.bIncomplete || dot(SvoBvhGetHitGeometricNormal(hit), normal) < 0.85f)
            return false;
        hit.t += refineStart;
        return true;
    }
    return false;
}
// End of Code Modification - Screen-Space Probe Gather
// End of Code Modification - Surface Radiosity History

// Code Modification - Screen-Space Probe Gather: The fixed entry points specialize the optional screen trace.
PGRayResult PGTraceOne(PGProbe probe, float3 direction, bool useSurfaceHistory, bool screenTraces, out float3 secondaryRadiance)
{
    secondaryRadiance = 0; // Code Modification - Probe Local Lighting Groups: Misses carry no secondary local energy.
    PGRayResult result = (PGRayResult)0;
    result.distance = PGTraceDistance;
    // The traversal accepts only t > 0. Move backwards so a probe exactly on
    // a triangle cannot lose that surface and incorrectly publish open sky.
    float originBias = max(PGRayBias, 1.0e-5f);
    float3 origin = probe.position - direction * originBias;
    float traceLength = PGTraceDistance + originBias;
    // Code Modification - Screen-Space Probe Gather: A confirmed visible hit only needs coverage up to its intersection.
    SSvoBvhHit hit = (SSvoBvhHit)0;
    bool foundScreenHit = false;
    [branch]
    if (screenTraces)
        foundScreenHit = PGTraceVisibleSurface(origin, direction, traceLength, hit);
    if (!PGSegmentCovered(origin, direction, foundScreenHit ? hit.t : traceLength)) return result;
    if (!foundScreenHit)
        hit = SvoBvhTrace(origin, direction, traceLength, uint2(PGTlasCount, PGInstanceCount));
    // End of Code Modification - Screen-Space Probe Gather
    if (hit.bIncomplete) return result;
    if (!hit.bHit)
    {
        // A completed in-range miss contributes zero when sky lighting is disabled.
        result.radianceWithoutDirectLocal = PGSkyMissAllowed != 0 ? min(PGEvaluateSkyMiss(direction), PGRadianceClamp) : 0;
        result.flags = PG_RAY_VALID;
        return result;
    }

    SSvoBvhInstance instance = svoBvhInstances[hit.instanceIndex];
    uint subset;
    float2 uv = SvoBvhGetHitUV(hit.triangleSlot, hit.barycentrics, subset);
    SSvoBvhMaterial material = svoBvhMaterials[instance.materialOffset + subset];
    bool textured = material.emissiveAndSlice.w >= 0;
    bool cutout = (instance.flags & SVO_BVH_INSTANCE_ALPHATEST) != 0 && material.diffuseAndAlphaRef.w > 0;
    // A missing texture cannot be treated as an opaque or correctly colored hit.
    if (textured && PGMaterialTextureSize == 0) return result;
#if !PROBE_GI_USE_MATERIAL_ATLAS
    if (textured || cutout) return result;
#else
    if (cutout && !textured) return result;
#endif
    float distance = max(hit.t - originBias, 0);
    if (distance <= max(PGMinFrontfaceDistance * probe.cellSize, originBias * 0.001f))
    {
        // Placement evidence is independent of winding and does not need
        // lighting/material shading. This flag also overrides unknown rays.
        result.distance = distance;
        result.flags = PG_RAY_VALID | PG_RAY_HIT | PG_RAY_NEAR_SURFACE;
        return result;
    }
    float3 geometricNormal = SvoBvhGetHitGeometricNormal(hit);
    bool backface = dot(geometricNormal, direction) > 0;
    float3 shadingNormal = SvoBvhGetHitShadingNormal(hit, geometricNormal);
    if (backface) { geometricNormal = -geometricNormal; shadingNormal = -shadingNormal; }
    float3 position = probe.position + direction * distance;
    float3 albedo = max(material.diffuseAndAlphaRef.rgb, 0);
#if PROBE_GI_USE_MATERIAL_ATLAS
    if (textured)
    {
        uv = uv * material.diffuseUvScaleOffset.xy + material.diffuseUvScaleOffset.zw;
        float footprint = sqrt(4.0f * PG_PI / PGRaysPerProbe);
        float lod = SvoBvhGetHitTextureLod(hit, direction, distance, footprint, PGMaterialTextureSize);
        albedo *= SvoBvhSampleMaterialAtlas(uv, material.emissiveAndSlice.w, lod).rgb;
    }
#endif
    // A bounded diffuse reflectance makes progressive feedback contractive.
    albedo = min(albedo, 0.98f);
    // Code Modification - Probe Light Attribution: Track direct local energy before integrating the next bounce.
    float3 directLocal;
    // Code Modification - Probe Local Lighting Groups: Evaluate both groups from the same intersection.
    float3 directSecondary;
    float3 direct = PGEvaluateDirect(position, geometricNormal, shadingNormal, directLocal, directSecondary) / PG_PI;
    secondaryRadiance = albedo * (directSecondary / PG_PI);
    // End of Code Modification - Probe Local Lighting Groups
    result.directLocalRadiance = albedo * (directLocal / PG_PI);
    // End of Code Modification - Probe Light Attribution
    // Code Modification - Surface Radiosity History: Use the volumetric lookup only when a surface entry is unavailable.
    PGFieldSample previous = (PGFieldSample)0;
    float3 surfaceRadiance;
    if (useSurfaceHistory && !backface && PGReadHitSurfaceHistory(hit, geometricNormal, surfaceRadiance))
    {
        previous.irradiance = surfaceRadiance;
        previous.confidence = 1.0f;
    }
    else
        previous = PGSampleField(position + geometricNormal * PGRayBias,
            shadingNormal, float3(0, 0, 0), false, false);
    // End of Code Modification - Surface Radiosity History
    // Code Modification - Probe GI Feedback: Integrate only the fraction supported by valid, visible cache samples.
    const float feedback = saturate(previous.confidence) * clamp(PGFeedbackGain, 0, 0.98f);
    float3 incident = direct + previous.irradiance * feedback;
    result.directLocalRadiance += albedo * previous.localIrradiance * feedback; // Code Modification - Probe Local Lighting History
    secondaryRadiance += albedo * previous.secondaryLocalIrradiance * feedback; // Code Modification - Probe Local Lighting Groups
    // Code Modification - Probe GI Terrain Lighting: Macro-blended terrain stores detail parameters in the emission channels.
    const bool terrainDetail = material.diffuseAndAlphaRef.w == -2.0f;
    const float3 emitted = terrainDetail ? 0.0f : max(material.emissiveAndSlice.rgb, 0) * max(PGEmissionScale, 0);
    // End of Code Modification - Probe GI Terrain Lighting
    result.radianceWithoutDirectLocal = emitted + albedo * incident; // Code Modification - Probe Light Attribution
    // Code Modification - Probe Bounce Chroma: Preserve each sample's luminance after material response while limiting recurrent saturation.
    [branch]
    if (PGRecurrentSaturation < 1.0f && feedback > 0.0f)
    {
        const float3 bounced = albedo * previous.irradiance;
        const float luma = dot(bounced, float3(0.2126f, 0.7152f, 0.0722f));
        result.radianceWithoutDirectLocal = emitted + albedo * direct + lerp(luma.xxx, bounced, PGRecurrentSaturation) * feedback;
    }
    // End of Code Modification - Probe Bounce Chroma
    result.distance = distance;
    // Cutout sheets use two-sided placement classification because the published
    // material ABI has no independent two-sided bit. Opaque winding is required.
    result.flags = PG_RAY_VALID | PG_RAY_HIT | ((backface && !cutout) ? PG_RAY_BACKFACE : 0);
    return result;
}

// Code Modification - Probe Surface Gather: Trace a cosine-weighted hemisphere from the visible surface itself.
RWTexture2D<float4> PGSurfaceSamplesOutput : register(u1);

// Code Modification - Surface Radiosity History: Identify occupied samples by geometry rather than screen tile.
struct PGSurfaceHistory
{
    uint4 key;
    float3 radiance;
    uint publication; // Code Modification - Surface Radiosity Convergence: Pack the frame with the number of complete estimates.
};
StructuredBuffer<PGSurfaceHistory> PGPreviousSurfaces : register(t9);
RWStructuredBuffer<PGSurfaceHistory> PGNextSurfaces : register(u2);
RWStructuredBuffer<uint> PGSurfaceClaims : register(u3);

// Code Modification - Surface Radiosity Debug: A claimed slot has just one writer per dispatch.
struct PGSurfaceDebugSample
{
    float4 positionConfidence;
    float4 radiance;
};
RWStructuredBuffer<PGSurfaceDebugSample> PGSurfaceDebugSamples : register(u4);
// End of Code Modification - Surface Radiosity Debug

void PGDecodeSurfaceAnchor(SSvoBvhHit hit, float3 normal, out float3 position, out uint4 key)
{
    const SSvoBvhInstance instance = svoBvhInstances[hit.instanceIndex];
    float3 v0, v1, v2;
    SvoBvhLoadTriangle(hit.triangleSlot, v0, v1, v2);
    const float3x3 transform = float3x3(instance.objectToWorld0.xyz, instance.objectToWorld1.xyz, instance.objectToWorld2.xyz);
    const float3 a = mul(transform, v1 - v0);
    const float3 b = mul(transform, v2 - v0);
    const float longestEdge = max(max(length(a), length(b)), length(a - b));
    const uint subdivisions = (uint)clamp(ceil(longestEdge / PGSurfaceAnchorSpacing), 1.0f, 512.0f); // Code Modification - Surface Radiosity Coverage
    uint2 cell = min((uint2)(saturate(hit.barycentrics) * subdivisions), subdivisions - 1u);
    cell.y = min(cell.y, subdivisions - 1u - cell.x);
    const float2 barycentrics = (float2(cell) + (cell.x + cell.y >= subdivisions - 1u ? 1.0f / 3.0f : 0.5f)) / subdivisions;
    const float3 translation = float3(instance.objectToWorld0.w, instance.objectToWorld1.w, instance.objectToWorld2.w);
    position = mul(transform, v0) + translation + a * barycentrics.x + b * barycentrics.y;
    // World position and orientation prevent history reuse after an instance or triangle slot is replaced.
    const uint3 location = asuint(position);
    const uint3 facing = asuint(normal);
    const uint transformStamp = PGMixRayBits(location.x ^ facing.z)
        ^ PGMixRayBits(location.y ^ facing.x) ^ PGMixRayBits(location.z ^ facing.y);
    // Code Modification - Surface History Identity: Repacking other meshes can move this triangle within the shared BVH buffer.
    const uint meshTriangle = hit.triangleSlot - instance.triOffset;
    key = uint4(instance.instanceId, meshTriangle, cell.x | (cell.y << 10u) | ((subdivisions - 1u) << 20u), transformStamp);
    // End of Code Modification - Surface History Identity
}

bool PGGetSurfaceAnchor(float3 receiver, float3 receiverNormal, out float3 position, out float3 normal, out uint4 key)
{
    position = receiver;
    normal = receiverNormal;
    key = 0;
    const float bias = max(PGRayBias, 0.005f);
    const SSvoBvhHit hit = SvoBvhTrace(receiver + receiverNormal * (4.0f * bias), -receiverNormal, 8.0f * bias,
        uint2(PGTlasCount, PGInstanceCount));
    if (!hit.bHit || hit.bIncomplete || abs(hit.t - 4.0f * bias) > 2.0f * bias) return false;
    normal = SvoBvhGetHitGeometricNormal(hit);
    if (dot(normal, receiverNormal) < 0.85f) return false;
    PGDecodeSurfaceAnchor(hit, normal, position, key);
    return true;
}

uint PGSurfaceHistoryIndex(uint4 key)
{
    uint slots, stride;
    PGPreviousSurfaces.GetDimensions(slots, stride);
    return (PGMixRayBits(key.x) ^ PGMixRayBits(key.y) ^ PGMixRayBits(key.z) ^ key.w) % slots;
}

// Code Modification - Surface Radiosity Convergence: Publish a common, progressively trusted estimate for each anchor.
static const uint PGSurfaceFrameMask = 0x1fffffffu;
static const uint PGSurfaceConvergenceUpdates = 4u;

// Code Modification - Surface History Residency: Keep recently updated geometry samples resident when keys collide.
uint PGSurfaceHistoryAge(PGSurfaceHistory history)
{
    return (history.publication & 7u) != 0u
        ? (PGFrameIndex - (history.publication >> 3u)) & PGSurfaceFrameMask : PGSurfaceFrameMask;
}
// End of Code Modification - Surface History Residency

uint PGSurfaceUpdateCount(PGSurfaceHistory history, uint4 key)
{
    return PGSurfaceHistoryAge(history) <= 240u && all(history.key == key)
        ? history.publication & 7u : 0u; // Code Modification - Surface History Residency
}
// End of Code Modification - Surface Radiosity Convergence

bool PGReadHitSurfaceHistory(SSvoBvhHit hit, float3 normal, out float3 radiance)
{
    float3 position;
    uint4 key;
    PGDecodeSurfaceAnchor(hit, normal, position, key);
    const uint index = PGSurfaceHistoryIndex(key); // Code Modification - Surface History Residency
    PGSurfaceHistory history = PGPreviousSurfaces[index];
    // Code Modification - Surface History Residency: Match the same neighbor slot used by the publisher.
    [branch]
    if (PGSurfaceUpdateCount(history, key) == 0u)
        history = PGPreviousSurfaces[index ^ 1u];
    // End of Code Modification - Surface History Residency
    radiance = history.radiance;
    return PGSurfaceUpdateCount(history, key) != 0u; // Code Modification - Surface Radiosity Convergence
}
// End of Code Modification - Surface Radiosity History

// Code Modification - Adaptive Screen Probes: Reserve a second probe for a surface rejected by the center probe.
bool PGFindSecondaryProbe(uint2 tileOrigin, uint tilePixels, uint2 size, inout uint2 pixel)
{
    const float4 center = PGSurfacePosition.Load(int3(pixel, 0));
    const float3 centerNormal = PGSafeNormal(PGSurfaceNormal.Load(int3(pixel, 0)).xyz);
    const float separation = max(0.03f, length(center.xyz - PGCameraPosition) * 0.004f);
    float best = 0.0f;
    [unroll]
    for (uint i = 0; i < 4; ++i)
    {
        const uint2 offset = uint2((i & 1u) != 0 ? tilePixels - 2u : 1u,
            (i & 2u) != 0 ? tilePixels - 2u : 1u);
        const uint2 candidatePixel = min(tileOrigin + offset, size - 1u);
        const float4 candidate = PGSurfacePosition.Load(int3(candidatePixel, 0));
        const float3 candidateNormal = PGSurfaceNormal.Load(int3(candidatePixel, 0)).xyz;
        if (candidate.w <= 0.0f || !all(isfinite(candidate.xyz)) || dot(candidateNormal, candidateNormal) < 1.0e-6f)
            continue;
        const float depthChange = abs(dot(candidate.xyz - center.xyz, centerNormal)) / separation;
        const float normalChange = (1.0f - dot(PGSafeNormal(candidateNormal), centerNormal)) / 0.12f;
        const float score = center.w > 0.0f ? max(depthChange, normalChange) - 1.0f : 1.0f;
        if (score > best)
        {
            pixel = candidatePixel;
            best = score;
        }
    }
    return best > 0.0f;
}
// End of Code Modification - Adaptive Screen Probes

void PGTraceProbeSurfaces(uint3 thread, bool screenTraces) // Code Modification - Screen-Space Probe Gather
{
    const uint2 size = uint2(PGOutputWidth, PGOutputHeight);
    // Code Modification - Surface Radiosity Coverage: Keep trace anchors and reconstruction aligned.
    const uint tilePixels = PGSurfaceTileSize(); // Code Modification - Screen Probe Gather
    // Code Modification - Adaptive Screen Probes: Share the tracing and history with the uniform tile pass.
    const uint2 tileCount = (size + tilePixels - 1u) / tilePixels;
    const bool secondaryProbe = thread.y >= tileCount.y;
    if (thread.x >= tileCount.x || thread.y >= tileCount.y * (PGUsesAdaptiveScreenProbes() ? 2u : 1u)) return;
    const uint2 tile = uint2(thread.x, secondaryProbe ? thread.y - tileCount.y : thread.y);
    const uint2 tileOrigin = tile * tilePixels;
    uint2 pixel = min(tileOrigin + tilePixels / 2u, size - 1u);
    if (secondaryProbe && !PGFindSecondaryProbe(tileOrigin, tilePixels, size, pixel))
    {
        PGSurfaceSamplesOutput[thread.xy] = 0;
        return;
    }
    // End of Code Modification - Adaptive Screen Probes
    // End of Code Modification - Surface Radiosity Coverage
    const float4 anchor = PGSurfacePosition.Load(int3(pixel, 0));
    const float3 rawNormal = PGSurfaceNormal.Load(int3(pixel, 0)).xyz;
    if (anchor.w <= 0.0f || !all(isfinite(anchor.xyz)) || dot(rawNormal, rawNormal) < 1.0e-6f)
    {
        PGSurfaceSamplesOutput[thread.xy] = 0;
        return;
    }

    // Code Modification - Surface Radiosity History: Unmatched surfaces use the volumetric resolve.
    float3 position, n;
    uint4 key;
    if (!PGGetSurfaceAnchor(anchor.xyz, PGSafeNormal(rawNormal), position, n, key))
    {
        PGSurfaceSamplesOutput[thread.xy] = 0;
        return;
    }
    // Code Modification - Screen Probe Gather: Trace from the depth-buffer hit while reusing the geometry key to retain lighting across frames.
    if (PGUsesScreenProbeLayout())
        position = anchor.xyz;
    // End of Code Modification - Screen Probe Gather
    // Code Modification - Surface History Residency: Give each key two slots without expanding the history buffer.
    const uint preferredIndex = PGSurfaceHistoryIndex(key);
    uint index = preferredIndex;
    PGSurfaceHistory history = PGPreviousSurfaces[index];
    [branch]
    if (PGSurfaceUpdateCount(history, key) == 0u)
    {
        const PGSurfaceHistory alternate = PGPreviousSurfaces[index ^ 1u];
        if (PGSurfaceUpdateCount(alternate, key) != 0u || PGSurfaceHistoryAge(alternate) > PGSurfaceHistoryAge(history))
        {
            index ^= 1u;
            history = alternate;
        }
    }
    // End of Code Modification - Surface History Residency
    const uint updateCount = PGSurfaceUpdateCount(history, key); // Code Modification - Surface Radiosity Convergence
    const bool hasHistory = updateCount != 0u;
    const float publishedConfidence = float(updateCount) / float(PGSurfaceConvergenceUpdates);
    const float outputConfidence = secondaryProbe ? PGEncodeSecondaryProbe(pixel - tileOrigin, tilePixels, publishedConfidence)
        : publishedConfidence; // Code Modification - Adaptive Screen Probes
    // Code Modification - Surface History Residency: Avoid displacing either anchor if both were updated last frame.
    if (!hasHistory && PGSurfaceHistoryAge(history) <= 1u)
    {
        PGSurfaceSamplesOutput[thread.xy] = 0;
        return;
    }
    // End of Code Modification - Surface History Residency
    uint claimed;
    InterlockedCompareExchange(PGSurfaceClaims[index], 0u, 1u, claimed);
    // Code Modification - Surface Radiosity Convergence: Readers never retrace a slot already assigned for this update.
    if (claimed != 0u)
    {
        PGSurfaceSamplesOutput[thread.xy] = hasHistory ? float4(history.radiance, outputConfidence) : 0;
        return;
    }
    // End of Code Modification - Surface Radiosity Convergence
    const float rotation = 6.2831853f * ((PGMixRayBits(preferredIndex ^ PGFrameIndex) & 65535u) / 65536.0f); // Code Modification - Surface History Residency
    // End of Code Modification - Surface Radiosity History
    const float3 u = PGSafeNormal(cross(abs(n.z) < 0.9f ? float3(0, 0, 1) : float3(1, 0, 0), n));
    const float3 v = cross(n, u);
    PGProbe probe = (PGProbe)0;
    probe.position = position + n * (2.0f * max(PGRayBias, 1.0e-5f)); // Code Modification - Surface Radiosity History
    float3 irradiance = 0;
    uint valid = 0;
    // Code Modification - Surface Ray Budget: Each cosine-weighted stratum covers the same projected solid angle.
    const uint surfaceRayCount = 8u + ((PGSurfaceFlags >> 8u) & 63u);
    const float rayWeight = rcp(float(surfaceRayCount));
    // End of Code Modification - Surface Ray Budget
    [loop]
    for (uint i = 0; i < surfaceRayCount; ++i)
    {
        const float radiusSquared = (i + 0.5f) * rayWeight;
        float s, c;
        sincos(i * 2.39996323f + rotation, s, c); // Code Modification - Surface Radiosity History
        const float3 direction = sqrt(radiusSquared) * (c * u + s * v) + sqrt(1.0f - radiusSquared) * n;
        float3 secondary;
        const PGRayResult rayResult = PGTraceOne(probe, direction, true, screenTraces, secondary); // Code Modification - Screen-Space Probe Gather
        if ((rayResult.flags & PG_RAY_VALID) == 0) continue;
        ++valid;
        if ((rayResult.flags & (PG_RAY_BACKFACE | PG_RAY_NEAR_SURFACE)) == 0)
            irradiance += min(rayResult.radianceWithoutDirectLocal + rayResult.directLocalRadiance + secondary, PGRadianceClamp);
    }
    // Code Modification - Surface Radiosity History: Publish complete measurements and keep incomplete traces out of history.
    if (valid == surfaceRayCount) // Code Modification - Surface Ray Budget: Incomplete traversal cannot seed the persistent estimate.
    {
        PGSurfaceHistory updated;
        updated.key = key;
        // Code Modification - Surface Radiosity Convergence: Average early samples before switching to the steady-state history weight.
        const uint nextCount = min(updateCount + 1u, PGSurfaceConvergenceUpdates);
        const float blend = updateCount < PGSurfaceConvergenceUpdates ? rcp(float(nextCount)) : 0.125f;
        const float3 estimate = irradiance * rayWeight; // Code Modification - Surface Ray Budget: Keep the mean energy independent of ray count.
        updated.radiance = hasHistory ? lerp(history.radiance, estimate, blend) : estimate;
        updated.publication = ((PGFrameIndex & PGSurfaceFrameMask) << 3u) | nextCount;
        // End of Code Modification - Surface Radiosity Convergence
        PGNextSurfaces[index] = updated;
    }
    // Code Modification - Surface Radiosity Convergence: Use the field until a complete estimate can be shared by all readers.
    const float3 radiance = hasHistory ? history.radiance : float3(0, 0, 0);
    // End of Code Modification - Surface Radiosity Convergence
    // Code Modification - Surface Radiosity Debug: Display the shading anchor, including the history that actually contributed.
    [branch]
    if ((PGSurfaceFlags & 1u) != 0u && publishedConfidence > 0.0f) // Code Modification - Screen Probe Gather
    {
        PGSurfaceDebugSample debugSample;
        debugSample.positionConfidence = float4(position, publishedConfidence);
        debugSample.radiance = float4(radiance, 0);
        PGSurfaceDebugSamples[index] = debugSample;
    }
    // End of Code Modification - Surface Radiosity Debug
    PGSurfaceSamplesOutput[thread.xy] = float4(radiance, outputConfidence); // Code Modification - Adaptive Screen Probes
    // End of Code Modification - Surface Radiosity History
}
// Code Modification - Screen-Space Probe Gather: Keep screen traversal out of the geometry-only shader.
[numthreads(8, 8, 1)]
void TraceProbeSurfacesCS(uint3 thread : SV_DispatchThreadID)
{
    PGTraceProbeSurfaces(thread, false);
}

[numthreads(8, 8, 1)]
void TraceScreenProbeSurfacesCS(uint3 thread : SV_DispatchThreadID)
{
    PGTraceProbeSurfaces(thread, true);
}
// End of Code Modification - Screen-Space Probe Gather
// End of Code Modification - Probe Surface Gather

[numthreads(64, 1, 1)]
void TraceProbesCS(uint3 groupId : SV_GroupID, uint threadId : SV_GroupIndex)
{
    uint update = groupId.x;
    if (update >= PGUpdateCount) return;
    uint slot = PGUpdateIndices[update];
    if (slot >= PGCapacity) return;
    PGProbe probe = PGProbes[slot];
    [loop]
    for (uint rayIndex = threadId; rayIndex < PGRaysPerProbe; rayIndex += 64)
    {
        PGRayResult result = (PGRayResult)0;
        // Code Modification - Probe Local Lighting Groups: Append a second batch only for two-group tracing.
        float3 secondaryRadiance = 0;
        if ((probe.flags & PG_ALLOCATED) != 0) result = PGTraceOne(probe, PGRayDirection(rayIndex, slot, probe.generation), false, false, secondaryRadiance); // Code Modification - Screen-Space Probe Gather
        const uint address = update * PGRaysPerProbe + rayIndex;
        PGTraceOutput[address] = result;
        if (PGSecondaryLocalEpoch != 0)
        {
            PGRayResult secondary = (PGRayResult)0;
            secondary.directLocalRadiance = secondaryRadiance;
            PGTraceOutput[address + PGUpdateCount * PGRaysPerProbe] = secondary;
        }
        // End of Code Modification - Probe Local Lighting Groups
    }
}
