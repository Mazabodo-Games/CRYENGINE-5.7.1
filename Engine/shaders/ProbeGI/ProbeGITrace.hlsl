// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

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
// Code Modification - RT Player Body: GI rays follow the shadow caster rule of r_RT_Reflections_PlayerBody (see CommonSVOBvh.cfi).
#define SVO_BVH_GI_RAYS
// End of Code Modification - RT Player Body
#include "CommonSVOBvh.cfi"

RWStructuredBuffer<PGRayResult> PGTraceOutput : register(u0);

// Code Modification - Probe GI Emission Maps: The renderer's per-material map table, shared with reflection hits.
struct PGHitMaterialMaps
{
    int4 slices; // normal, specular, smoothness, emittance; -2 marks an unresolved emittance map
    int detailSlice;
    uint modulateDetailByAlpha;
    float2 detailTiling;
    float4 detailAndEmission; // w is the emittance map gamma
    float4 transmittance; // Code Modification - RT Reflections Vegetation Translucency: part of the SSvoBvhHitMaterialMaps stride
    // Code Modification - RT Reflections Blend Layer: Unused here; keeps the 112 byte stride of SSvoBvhHitMaterialMaps.
    int4 blendSlices;
    float4 blendParams;
    float4 blendTiling;
    // End of Code Modification - RT Reflections Blend Layer
};
StructuredBuffer<PGHitMaterialMaps> PGHitMaterialMapTable : register(t57);
// End of Code Modification - Probe GI Emission Maps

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
    // Code Modification - Probe GI Wide BVH: The wide variant (r_GIProbeWideBvh) walks the four-wide copy for shadow rays too.
#ifdef SVO_BVH_WIDE_NODES
    SSvoBvhHit shadow = SvoBvhTraceInternalWide(origin, direction, distance,
        uint2(PGTlasCount, PGInstanceCount), true);
#else
    SSvoBvhHit shadow = SvoBvhTraceInternal(origin, direction, distance,
        uint2(PGTlasCount, PGInstanceCount), true);
#endif
    // End of Code Modification - Probe GI Wide BVH
    // A confirmed blocker is sufficient. An incomplete miss is never visibility.
    if (shadow.bHit || shadow.bIncomplete) return 0;
    return 1;
}

// Code Modification - Screen Probe Light Sampling: One shadow ray for the local lights at a screen probe hit, chosen by resampled
// importance sampling. Every local light is a candidate weighted by its unshadowed irradiance (cheap: no ray); one is drawn with
// that probability by a streaming reservoir and only it is shadow tested, its contribution divided by its selection probability.
// The estimate stays unbiased per light (and so per lighting group), and a hit costs one local shadow ray however many lights
// reach it. Directional lights keep their own shadow ray: there is usually one, and it dominates.
static bool PGUseLightSampling = false; // Set per ray by PGTraceOne.
static uint PGLightSamplingSeed = 0u;

// Unshadowed irradiance of a local light at a point, with the same falloff as the full evaluation below.
float3 PGLocalLightUnshadowed(PGLight light, float3 position, float3 shadingNormal, out float3 towardLight, out float distance)
{
    towardLight = 0;
    distance = 0;
    if (light.intensity <= 0) return 0;
    const float3 delta = light.position - position;
    distance = length(delta);
    if (distance <= 1.0e-5f || light.range <= 0 || distance >= light.range) return 0;
    towardLight = delta / distance;
    const float ratio = distance / light.range;
    const float window = saturate(1 - ratio * ratio * ratio * ratio);
    float attenuation = window * window / max(distance * distance, 1.0e-4f);
    if (light.attenuationBulbSize > 0.0f)
    {
        const float bulb = light.attenuationBulbSize;
        const float edgeFade = saturate((1.0f - ratio) * 5.0f);
        const float normalized = edgeFade * (1.0f + bulb) / max(distance, bulb);
        attenuation = normalized * normalized;
    }
    else if (light.attenuationBulbSize < 0.0f)
        attenuation = saturate(1.0f - ratio);
    if (light.type == 2)
    {
        const float coneCosine = dot(-towardLight, PGSafeNormal(light.direction));
        const float cone = saturate((coneCosine - light.cosOuter) / max(light.cosInner - light.cosOuter, 1.0e-5f));
        attenuation *= cone * cone;
    }
    const float cosine = saturate(dot(shadingNormal, towardLight));
    return max(light.color, 0) * (light.intensity * attenuation * cosine);
}

float3 PGEvaluateDirectSampled(float3 position, float3 geometricNormal, float3 shadingNormal, out float3 localIrradiance, out float3 secondaryIrradiance)
{
    float3 directionalIrradiance = 0;
    localIrradiance = 0;
    secondaryIrradiance = 0;
    uint seed = PGLightSamplingSeed;
    float weightSum = 0.0f;
    float chosenWeight = 0.0f;
    uint chosen = 0xffffffffu;
    [loop]
    for (uint lightIndex = 0; lightIndex < PGLightCount; ++lightIndex)
    {
        const PGLight light = PGLights[lightIndex];
        if (light.type == 0)
        {
            if (light.intensity <= 0) continue;
            const float3 towardSun = -PGSafeNormal(light.direction);
            const float cosine = saturate(dot(shadingNormal, towardSun));
            if (cosine <= 0) continue;
            float visibility = 1;
            if ((light.castsShadow & 1u) != 0)
            {
                const float side = dot(geometricNormal, towardSun) >= 0 ? 1 : -1;
                visibility = PGShadowVisibility(position + geometricNormal * (side * PGRayBias), towardSun, max(PGTraceDistance - 2 * PGRayBias, PGRayBias));
            }
            directionalIrradiance += max(light.color, 0) * (light.intensity * cosine * visibility);
            continue;
        }
        float3 towardLight;
        float distance;
        const float weight = dot(PGLocalLightUnshadowed(light, position, shadingNormal, towardLight, distance), float3(0.2126f, 0.7152f, 0.0722f));
        if (!(weight > 0.0f)) continue;
        weightSum += weight;
        seed = PGMixRayBits(seed + 0x9e3779b9u);
        if (float(seed >> 8) * (1.0f / 16777216.0f) * weightSum < weight)
        {
            chosen = lightIndex;
            chosenWeight = weight;
        }
    }
    if (chosen != 0xffffffffu)
    {
        const PGLight light = PGLights[chosen];
        float3 towardLight;
        float distance;
        const float3 unshadowed = PGLocalLightUnshadowed(light, position, shadingNormal, towardLight, distance);
        float visibility = 1;
        if ((light.castsShadow & 1u) != 0)
        {
            const float side = dot(geometricNormal, towardLight) >= 0 ? 1 : -1;
            visibility = PGShadowVisibility(position + geometricNormal * (side * PGRayBias), towardLight, max(distance - 2 * PGRayBias, PGRayBias));
        }
        // Selection probability chosenWeight / weightSum.
        const float3 contribution = unshadowed * (visibility * weightSum / chosenWeight);
        if (PGSecondaryLocalEpoch != 0 && (light.castsShadow & 2u) != 0) secondaryIrradiance += contribution;
        else localIrradiance += contribution;
    }
    return directionalIrradiance;
}
// End of Code Modification - Screen Probe Light Sampling

// Code Modification - Probe Light Attribution: Reuse each hit and shadow ray for both source groups.
float3 PGEvaluateDirect(float3 position, float3 geometricNormal, float3 shadingNormal, out float3 localIrradiance, out float3 secondaryIrradiance)
{
    // Code Modification - Screen Probe Light Sampling
    localIrradiance = 0;
    secondaryIrradiance = 0;
    [branch]
    if (PGUseLightSampling)
        return PGEvaluateDirectSampled(position, geometricNormal, shadingNormal, localIrradiance, secondaryIrradiance);
    // End of Code Modification - Screen Probe Light Sampling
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
// Code Modification - Screen Probe Debug Views: What the last PGTraceOne call found, read only by the ray statistics views.
// Kind: 0 invalid, 1 screen-space hit, 2 BVH hit, 3 miss (sky or dark), 4 world probe field beyond the near field.
static uint PGDebugRayKind;
static float PGDebugRayVisits;
// End of Code Modification - Screen Probe Debug Views

PGRayResult PGTraceOne(PGProbe probe, float3 direction, bool useSurfaceHistory, bool screenTraces, out float3 secondaryRadiance)
{
    // Code Modification - Screen Probe Debug Views
    PGDebugRayKind = 0u;
    PGDebugRayVisits = 0.0f;
    // End of Code Modification - Screen Probe Debug Views
    secondaryRadiance = 0; // Code Modification - Probe Local Lighting Groups: Misses carry no secondary local energy.
    // Code Modification - Screen Probe Light Sampling: Bit 19, screen probe surface traces only; a seed per ray and frame.
    PGUseLightSampling = useSurfaceHistory && (PGSurfaceFlags & 524288u) != 0u;
    PGLightSamplingSeed = PGMixRayBits(asuint(direction.x) ^ PGMixRayBits(asuint(direction.y) ^ PGMixRayBits(asuint(probe.position.x)
        ^ PGMixRayBits(asuint(probe.position.z) + PGFrameIndex * 0x85ebca6bu))));
    // End of Code Modification - Screen Probe Light Sampling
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
    // Code Modification - Screen Probe Near Field: Screen probe rays stop after a short BVH segment; where nothing is hit
    // there, the world probe field at the segment end already holds the light arriving from beyond it, so the long and
    // noisy remainder of the ray is not traced. Where the field has no support the ray continues as before.
    bool nearFieldDone = false, nearFieldIncomplete = false;
    [branch]
    if (!foundScreenHit && useSurfaceHistory && PGScreenProbeNearField())
    {
        const float nearLength = min(traceLength, originBias + 2.0f * PGClipmaps[0].cellSize);
        [branch]
        if (nearLength < traceLength && PGSegmentCovered(origin, direction, nearLength))
        {
            const SSvoBvhHit nearHit = SvoBvhTrace(origin, direction, nearLength, uint2(PGTlasCount, PGInstanceCount));
            PGDebugRayVisits = float(nearHit.nodeVisits);
            nearFieldIncomplete = nearHit.bIncomplete;
            if (!nearHit.bHit && !nearHit.bIncomplete)
            {
                const PGFieldSample beyond = PGSampleField(origin + direction * nearLength, direction, float3(0, 0, 0), false, false);
                if (beyond.confidence >= 0.5f)
                {
                    // The field holds irradiance in the same units as surface radiosity, so an unoccluded virtual
                    // surface facing the ray returns it directly; each lighting group keeps its own channel.
                    result.radianceWithoutDirectLocal = min(beyond.irradiance, PGRadianceClamp);
                    result.directLocalRadiance = min(beyond.localIrradiance, PGRadianceClamp);
                    secondaryRadiance = min(beyond.secondaryLocalIrradiance, PGRadianceClamp);
                    result.distance = nearLength - originBias;
                    result.flags = PG_RAY_VALID;
                    PGDebugRayKind = 4u;
                    nearFieldDone = true;
                }
            }
            else if (nearHit.bHit)
                hit = nearHit;
            foundScreenHit = nearHit.bHit; // A near hit is final; only an unsupported miss falls through to the full trace.
        }
    }
    if (nearFieldDone || nearFieldIncomplete) return result;
    // End of Code Modification - Screen Probe Near Field
    if (!PGSegmentCovered(origin, direction, foundScreenHit ? hit.t : traceLength)) return result;
    if (!foundScreenHit)
    {
        hit = SvoBvhTrace(origin, direction, traceLength, uint2(PGTlasCount, PGInstanceCount));
        PGDebugRayVisits += float(hit.nodeVisits); // Code Modification - Screen Probe Debug Views
    }
    // End of Code Modification - Screen-Space Probe Gather
    if (hit.bIncomplete) return result;
    PGDebugRayKind = foundScreenHit && PGDebugRayVisits == 0.0f ? 1u : (hit.bHit ? 2u : 3u); // Code Modification - Screen Probe Debug Views
    if (!hit.bHit)
    {
        // A completed in-range miss contributes zero when sky lighting is disabled.
        // Code Modification - Screen Probe Sky: Screen probe surface traces (bit 18) see the sky on a completed miss; the diffuse
        // composition already replaces the environment ambient wherever the GI has coverage, so the sky is not counted twice.
        const bool skyMiss = PGSkyMissAllowed != 0 || (useSurfaceHistory && (PGSurfaceFlags & 262144u) != 0u);
        result.radianceWithoutDirectLocal = skyMiss ? min(PGEvaluateSkyMiss(direction), PGRadianceClamp) : 0;
        // End of Code Modification - Screen Probe Sky
        result.flags = PG_RAY_VALID;
        return result;
    }

    SSvoBvhInstance instance = svoBvhInstances[hit.instanceIndex];
    uint subset;
    float2 uv = SvoBvhGetHitUV(hit.triangleSlot, hit.barycentrics, subset);
    const float2 meshUV = uv; // Code Modification - Probe GI Emission Maps: The diffuse branch rewrites uv.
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
    // Code Modification - Probe GI Surface Stability: Optionally keep bounce energy independent of how many probes are resident.
    const float feedbackSupport = PGFeedbackCoverage != 0u ? smoothstep(0.0f, 0.1f, previous.confidence) : saturate(previous.confidence);
    const float feedback = feedbackSupport * clamp(PGFeedbackGain, 0, 0.98f);
    // End of Code Modification - Probe GI Surface Stability
    float3 incident = direct + previous.irradiance * feedback;
    result.directLocalRadiance += albedo * previous.localIrradiance * feedback; // Code Modification - Probe Local Lighting History
    secondaryRadiance += albedo * previous.secondaryLocalIrradiance * feedback; // Code Modification - Probe Local Lighting Groups
    // Code Modification - Probe GI Terrain Lighting: Macro-blended terrain stores detail parameters in the emission channels.
    const bool terrainDetail = material.diffuseAndAlphaRef.w == -2.0f;
    float3 emitted = terrainDetail ? 0.0f : max(material.emissiveAndSlice.rgb, 0) * max(PGEmissionScale, 0);
    // Code Modification - Probe GI Emission Maps: Match reflection hits, where the legacy glow channel is the map's alpha.
#if PROBE_GI_USE_MATERIAL_ATLAS
    [branch]
    if ((PGSurfaceFlags & 16u) != 0u && any(emitted > 0.0f))
    {
        const PGHitMaterialMaps maps = PGHitMaterialMapTable[instance.materialOffset + subset];
        if (maps.slices.w >= 0 && PGMaterialTextureSize != 0)
        {
            const float2 emissionUV = meshUV * material.diffuseUvScaleOffset.xy + material.diffuseUvScaleOffset.zw;
            const float emissionLod = SvoBvhGetHitTextureLod(hit, direction, distance, sqrt(4.0f * PG_PI / PGRaysPerProbe), PGMaterialTextureSize);
            const float4 emissionSample = SvoBvhSampleMaterialAtlas(emissionUV, float(maps.slices.w), emissionLod);
            const float gamma = maps.detailAndEmission.w;
            const float range = gamma == 1.0f ? 1.0f : pow(max(dot(emissionSample.rgb, float3(0.2126f, 0.7152f, 0.0722f)), 1.0e-6f), gamma - 1.0f);
            emitted *= max(emissionSample.rgb * emissionSample.a * range, 0.0f);
        }
        else if (maps.slices.w == -2)
            emitted = 0.0f;
    }
#endif
    // End of Code Modification - Probe GI Emission Maps
    // End of Code Modification - Probe GI Terrain Lighting
    // Code Modification - Surface Probe Unsupported Hits: A screen or surface probe ray that hits an unlit surface where neither
    // the surface history nor the field has support carries no measurement; returning it as a valid zero made probes next to
    // baseboards, steps and frames confident black. It is excluded from the mean like a blocked ray instead, so the rays that
    // did measure light decide the probe. World probes keep the original behaviour.
    [branch]
    if (useSurfaceHistory && feedbackSupport < 0.1f && all(direct <= 0.0f) && all(directLocal <= 0.0f) && all(emitted <= 0.0f))
    {
        result.distance = distance;
        result.flags = PG_RAY_VALID | PG_RAY_HIT | PG_RAY_NEAR_SURFACE;
        return result;
    }
    // End of Code Modification - Surface Probe Unsupported Hits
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
    uint4 guide; // Code Modification - Surface Ray Guiding: Eight half-precision luminances of equal cosine-weighted hemisphere bins.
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
// Code Modification - Screen Probe Directional Lighting: xyz is the mean of luminance times ray direction, w the mean luminance.
RWTexture2D<float4> PGSurfaceDirectionOutput : register(u5);
// End of Code Modification - Screen Probe Directional Lighting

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

// Code Modification - Probe GI Surface Stability: Both anchor layouts start from the triangle under the receiver.
bool PGFindSurfaceHit(float3 receiver, float3 receiverNormal, out SSvoBvhHit hit, out float3 normal)
{
    normal = receiverNormal;
    const float bias = max(PGRayBias, 0.005f);
    hit = SvoBvhTrace(receiver + receiverNormal * (4.0f * bias), -receiverNormal, 8.0f * bias,
        uint2(PGTlasCount, PGInstanceCount));
    if (!hit.bHit || hit.bIncomplete || abs(hit.t - 4.0f * bias) > 2.0f * bias) return false;
    normal = SvoBvhGetHitGeometricNormal(hit);
    // Code Modification - Surface Anchor Normal Match: The receiver normal comes from the G-buffer and includes normal maps
    // and smooth shading, while the hit normal is geometric. On bevels, baseboards and step nosings they differ by more than
    // 0.85 although the 1 cm depth window above already proves the hit is the receiver's own surface, so those probes were
    // dropped (magenta in the raw view, black in Ray Hit Type) and the edge was lit only by the field. Only reject clearly
    // different facings.
    return dot(normal, receiverNormal) >= 0.5f;
    // End of Code Modification - Surface Anchor Normal Match
}
// End of Code Modification - Probe GI Surface Stability

bool PGGetSurfaceAnchor(float3 receiver, float3 receiverNormal, out float3 position, out float3 normal, out uint4 key)
{
    position = receiver;
    key = 0;
    SSvoBvhHit hit;
    if (!PGFindSurfaceHit(receiver, receiverNormal, hit, normal)) return false; // Code Modification - Probe GI Surface Stability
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
// Code Modification - Probe GI Surface Stability: Five count bits allow longer averaging; confidence still ramps over four updates.
static const uint PGSurfaceFrameMask = 0x07ffffffu;
static const uint PGSurfaceCountBits = 5u;
static const uint PGSurfaceCountMask = 31u;
static const uint PGSurfaceConvergenceUpdates = 4u;
// End of Code Modification - Probe GI Surface Stability

// Code Modification - Surface History Residency: Keep recently updated geometry samples resident when keys collide.
uint PGSurfaceHistoryAge(PGSurfaceHistory history)
{
    return (history.publication & PGSurfaceCountMask) != 0u // Code Modification - Probe GI Surface Stability
        ? (PGFrameIndex - (history.publication >> PGSurfaceCountBits)) & PGSurfaceFrameMask : PGSurfaceFrameMask;
}
// End of Code Modification - Surface History Residency

uint PGSurfaceUpdateCount(PGSurfaceHistory history, uint4 key)
{
    return PGSurfaceHistoryAge(history) <= 240u && all(history.key == key)
        ? history.publication & PGSurfaceCountMask : 0u; // Code Modification - Surface History Residency, Probe GI Surface Stability
}
// End of Code Modification - Surface Radiosity Convergence

// Code Modification - Probe GI Surface Stability: Projected anchors place a regular grid on each surface plane of an instance.
// Triangle sub-cells are independent per triangle and are read only at the tile center, so a rotating camera
// switches tiles between unrelated noisy cells. A grid shared by all coplanar triangles can be read bilinearly,
// which keeps the reconstructed value continuous while the tile center slides across the surface.
struct PGProjectedAnchor
{
    uint4 key; // The plane layer; z receives the cell.
    float2 coordinate; // Continuous position on the plane in cell units.
};

void PGDecodeProjectedAnchor(SSvoBvhHit hit, float3 worldNormal, out PGProjectedAnchor anchor)
{
    const SSvoBvhInstance instance = svoBvhInstances[hit.instanceIndex];
    float3 v0, v1, v2;
    SvoBvhLoadTriangle(hit.triangleSlot, v0, v1, v2);
    const float3x3 transform = float3x3(instance.objectToWorld0.xyz, instance.objectToWorld1.xyz, instance.objectToWorld2.xyz);
    const float2 barycentrics = saturate(hit.barycentrics);
    const float3 objectPosition = v0 + (v1 - v0) * barycentrics.x + (v2 - v0) * barycentrics.y;
    float3 objectNormal = cross(v1 - v0, v2 - v0);
    // The receiver side selects the layer so both faces of a thin sheet keep separate lighting.
    if (dot(mul(transform, objectNormal), worldNormal) < 0.0f)
        objectNormal = -objectNormal;
    objectNormal = PGSafeNormal(objectNormal);
    const float3 magnitude = abs(objectNormal);
    const uint axis = magnitude.x >= magnitude.y && magnitude.x >= magnitude.z ? 0u : (magnitude.y >= magnitude.z ? 1u : 2u);
    const uint uAxis = axis == 0u ? 1u : 0u;
    const uint vAxis = axis == 2u ? 1u : 2u;
    // Measure cells in meters along the instance axes so scaled instances keep the requested spacing.
    const float3 axisScale = float3(length(float3(transform[0][0], transform[1][0], transform[2][0])),
        length(float3(transform[0][1], transform[1][1], transform[2][1])),
        length(float3(transform[0][2], transform[1][2], transform[2][2])));
    const float spacing = max(PGSurfaceGridSpacing, 0.01f);
    anchor.coordinate = float2(objectPosition[uAxis] * axisScale[uAxis], objectPosition[vAxis] * axisScale[vAxis]) / spacing;
    // Coplanar triangles share the plane distance from the instance origin. The offset keeps common authored
    // heights away from a layer boundary; a boundary only splits a plane statically, it cannot alternate per frame.
    const float3 worldPlaneNormal = PGSafeNormal(mul(transform, objectNormal));
    const float planeDistance = dot(worldPlaneNormal, mul(transform, v0));
    const int layer = (int)floor(planeDistance / max(spacing, 0.1f) + 0.381966f);
    const uint direction = axis * 2u + (objectNormal[axis] < 0.0f ? 1u : 0u);
    // A moved instance must not reuse lighting recorded at its previous location.
    const uint placement = PGMixRayBits(asuint(instance.objectToWorld0.w)
        ^ PGMixRayBits(asuint(instance.objectToWorld1.w) ^ PGMixRayBits(asuint(instance.objectToWorld2.w))));
    anchor.key = uint4(instance.instanceId, direction | (uint(layer) << 3u), 0u, placement);
}

uint4 PGProjectedCellKey(PGProjectedAnchor anchor, int2 cell)
{
    return uint4(anchor.key.x, anchor.key.y, (uint(cell.x) & 0xffffu) | (uint(cell.y) << 16u), anchor.key.w);
}

bool PGFindSurfaceHistory(uint4 key, out PGSurfaceHistory history, out uint updateCount)
{
    const uint index = PGSurfaceHistoryIndex(key);
    history = PGPreviousSurfaces[index];
    updateCount = PGSurfaceUpdateCount(history, key);
    [branch]
    if (updateCount == 0u)
    {
        history = PGPreviousSurfaces[index ^ 1u];
        updateCount = PGSurfaceUpdateCount(history, key);
    }
    return updateCount != 0u;
}

// Returns the confidence-weighted support of the four nearest cells. Young cells contribute less, which keeps a
// single eight-ray estimate from appearing as a blotch while its neighbors are already converged.
float PGReadProjectedHistory(PGProjectedAnchor anchor, out float3 radiance)
{
    const float2 coordinate = anchor.coordinate - 0.5f;
    const float2 baseCell = floor(coordinate);
    const float2 fraction = coordinate - baseCell;
    float3 sum = 0;
    float support = 0;
    [unroll]
    for (uint i = 0; i < 4u; ++i)
    {
        const int2 offset = int2(i & 1u, i >> 1u);
        const float weight = (offset.x != 0 ? fraction.x : 1.0f - fraction.x) * (offset.y != 0 ? fraction.y : 1.0f - fraction.y);
        PGSurfaceHistory history;
        uint updateCount;
        if (weight <= 0.0f || !PGFindSurfaceHistory(PGProjectedCellKey(anchor, int2(baseCell) + offset), history, updateCount))
            continue;
        const float cellWeight = weight * saturate(float(updateCount) / float(PGSurfaceConvergenceUpdates));
        sum += history.radiance * cellWeight;
        support += cellWeight;
    }
    radiance = support > 0.0f ? sum / support : 0.0f;
    return saturate(support);
}
// End of Code Modification - Probe GI Surface Stability

bool PGReadHitSurfaceHistory(SSvoBvhHit hit, float3 normal, out float3 radiance)
{
    // Code Modification - Probe GI Surface Stability: Bounce hits read the same continuous grid as visible receivers.
    [branch]
    if (PGSurfaceAnchorMode != 0u)
    {
        PGProjectedAnchor projected;
        PGDecodeProjectedAnchor(hit, normal, projected);
        return PGReadProjectedHistory(projected, radiance) >= 0.25f; // Weak support uses the field rather than one young cell.
    }
    // End of Code Modification - Probe GI Surface Stability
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
    // Code Modification - Screen Probe Checkerboard: A skipped primary probe publishes no estimate; the surface filter fills it
    // from traced neighbours on the same plane and the temporal pass keeps its history. Secondary probes always trace.
    [branch]
    if (!secondaryProbe && PGScreenProbeSkipsTrace(tile))
    {
        PGSurfaceSamplesOutput[thread.xy] = 0;
        if ((PGSurfaceFlags & 128u) != 0u || PGScreenProbeDebugRayStats())
            PGSurfaceDirectionOutput[thread.xy] = 0;
        return;
    }
    // End of Code Modification - Screen Probe Checkerboard
    uint2 pixel = min(tileOrigin + PGScreenProbeOffset(tilePixels), size - 1u); // Code Modification - Screen Probe Jitter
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
    // Code Modification - Probe GI Surface Stability: The projected grid traces from the visible point and publishes a bilinear read.
    const bool projectedAnchors = PGSurfaceAnchorMode != 0u;
    float4 projectedOutput = 0;
    PGProjectedAnchor projected = (PGProjectedAnchor)0; // Code Modification - Surface Spatial Filter: Neighbor cells are read at publication.
    if (projectedAnchors)
    {
        SSvoBvhHit surfaceHit;
        if (!PGFindSurfaceHit(anchor.xyz, PGSafeNormal(rawNormal), surfaceHit, n))
        {
            PGSurfaceSamplesOutput[thread.xy] = 0;
            return;
        }
        PGDecodeProjectedAnchor(surfaceHit, n, projected);
        key = PGProjectedCellKey(projected, int2(floor(projected.coordinate)));
        // Over frames the claiming tile varies inside the cell, so the cell accumulates an area average.
        position = anchor.xyz;
        float3 projectedRadiance;
        const float projectedSupport = PGReadProjectedHistory(projected, projectedRadiance);
        if (projectedSupport > 0.0f)
            projectedOutput = float4(projectedRadiance, secondaryProbe
                ? PGEncodeSecondaryProbe(pixel - tileOrigin, tilePixels, projectedSupport) : projectedSupport);
    }
    else if (!PGGetSurfaceAnchor(anchor.xyz, PGSafeNormal(rawNormal), position, n, key))
    // End of Code Modification - Probe GI Surface Stability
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
    const float publishedConfidence = saturate(float(updateCount) / float(PGSurfaceConvergenceUpdates)); // Code Modification - Probe GI Surface Stability: Longer averaging keeps the same confidence ramp.
    const float outputConfidence = secondaryProbe ? PGEncodeSecondaryProbe(pixel - tileOrigin, tilePixels, publishedConfidence)
        : publishedConfidence; // Code Modification - Adaptive Screen Probes
    // Code Modification - Surface History Residency: Avoid displacing either anchor if both were updated last frame.
    // Code Modification - Screen Probe Filtering: Every screen probe traces its own estimate; the world cell only receives a publication.
    const bool freshProbe = PGUsesFreshScreenProbes();
    bool mayPublish = true;
    // End of Code Modification - Screen Probe Filtering
    if (!hasHistory && PGSurfaceHistoryAge(history) <= 1u)
    {
        // Code Modification - Screen Probe Filtering
        mayPublish = false;
        if (!freshProbe)
        {
        // End of Code Modification - Screen Probe Filtering
        PGSurfaceSamplesOutput[thread.xy] = projectedOutput; // Code Modification - Probe GI Surface Stability: Zero for triangle cells.
        return;
        } // Code Modification - Screen Probe Filtering
    }
    // End of Code Modification - Surface History Residency
    uint claimed = 1u;
    // Code Modification - Screen Probe Filtering: An unpublishable fresh probe must not claim a slot owned by another key.
    if (mayPublish)
    // End of Code Modification - Screen Probe Filtering
    InterlockedCompareExchange(PGSurfaceClaims[index], 0u, 1u, claimed);
    // Code Modification - Surface Radiosity Convergence: Readers never retrace a slot already assigned for this update.
    if (claimed != 0u && !freshProbe) // Code Modification - Screen Probe Filtering
    {
        // Code Modification - Probe GI Surface Stability: Projected readers publish the same interpolated value as the claiming tile.
        PGSurfaceSamplesOutput[thread.xy] = projectedAnchors ? projectedOutput : hasHistory ? float4(history.radiance, outputConfidence) : 0;
        // End of Code Modification - Probe GI Surface Stability
        return;
    }
    // End of Code Modification - Surface Radiosity Convergence
    // Code Modification - Screen Probe Filtering: Fresh probes sharing one history cell need independent directions,
    // otherwise every probe in the cell traces the same rays and the cell appears as a block after filtering.
    const uint rotationSeed = preferredIndex ^ PGFrameIndex ^ (freshProbe ? PGMixRayBits(thread.x | (thread.y << 16u)) : 0u);
    const float rotation = 6.2831853f * ((PGMixRayBits(rotationSeed) & 65535u) / 65536.0f); // Code Modification - Surface History Residency
    // End of Code Modification - Screen Probe Filtering
    // End of Code Modification - Surface Radiosity History
    const float3 u = PGSafeNormal(cross(abs(n.z) < 0.9f ? float3(0, 0, 1) : float3(1, 0, 0), n));
    const float3 v = cross(n, u);
    PGProbe probe = (PGProbe)0;
    probe.position = position + n * (2.0f * max(PGRayBias, 1.0e-5f)); // Code Modification - Surface Radiosity History
    float3 irradiance = 0;
    float4 luminanceDirection = 0; // Code Modification - Screen Probe Directional Lighting
    uint valid = 0;
    uint frontRays = 0; // Code Modification - Surface Probe Blocked Rays: Valid rays that carried light (front-face hits and misses).
    // Code Modification - Screen Probe Debug Views
    const bool debugRayStats = PGScreenProbeDebugRayStats();
    float4 debugKinds = 0;
    float debugHitDistance = 0.0f, debugHits = 0.0f, debugVisits = 0.0f;
    // End of Code Modification - Screen Probe Debug Views
    // Code Modification - Probe GI Surface Stability: Limit rays relative to the accumulated anchor before small bright sources dominate an 8-ray estimate.
    const float fireflyLimit = PGSurfaceFireflyRatio > 0.0f && updateCount >= 2u
        ? max(dot(history.radiance, float3(0.2126f, 0.7152f, 0.0722f)) * PGSurfaceFireflyRatio, 0.02f) : 0.0f;
    // End of Code Modification - Probe GI Surface Stability
    // Code Modification - Surface Ray Budget: Each cosine-weighted stratum covers the same projected solid angle.
    const uint surfaceRayCount = 8u + ((PGSurfaceFlags >> 8u) & 63u);
    const float rayWeight = rcp(float(surfaceRayCount));
    // End of Code Modification - Surface Ray Budget
    // Code Modification - Surface Ray Guiding: Sample eight equal cosine bins in proportion to a mix of the cosine
    // lobe and last update's luminance per bin. Each ray is weighted by cosine pdf / mixture pdf, which keeps the
    // estimate unbiased while a small sunlit patch receives more of the eight rays.
    const bool guided = PGSurfaceRayGuiding > 0.0f;
    float binProbability[8];
    float binLuminance[8];
    float binSum[8];
    uint binRays[8];
    uint binDrawn[8]; // Code Modification - Surface Guide Stratification: Rays already placed in each bin this update.
    float guideTotal = 0.0f;
    [unroll]
    for (uint b = 0; b < 8u; ++b)
    {
        const uint packedPair = history.guide[b >> 1u];
        binLuminance[b] = hasHistory ? max(f16tof32((b & 1u) != 0u ? packedPair >> 16u : packedPair), 0.0f) : 0.0f;
        guideTotal += binLuminance[b];
        binSum[b] = 0.0f;
        binRays[b] = 0u;
        binDrawn[b] = 0u; // Code Modification - Surface Guide Stratification
    }
    const float guideMix = guided && guideTotal > 1.0e-6f ? saturate(PGSurfaceRayGuiding) : 0.0f;
    [unroll]
    for (uint b2 = 0; b2 < 8u; ++b2)
        binProbability[b2] = (1.0f - guideMix) * 0.125f + (guideMix > 0.0f ? guideMix * binLuminance[b2] / guideTotal : 0.0f);
    const uint guideSeed = PGMixRayBits(rotationSeed ^ 0x51ed27u);
    // End of Code Modification - Surface Ray Guiding
    [loop]
    for (uint i = 0; i < surfaceRayCount; ++i)
    {
        float radiusSquared = (i + 0.5f) * rayWeight;
        float s, c;
        sincos(i * 2.39996323f + rotation, s, c); // Code Modification - Surface Radiosity History
        // Code Modification - Surface Ray Guiding: Stratified bin choice, then a uniform position inside the bin's disk sector.
        uint rayBin = 0u;
        float sampleWeight = 1.0f;
        [branch]
        if (guided)
        {
            const uint h = PGMixRayBits(guideSeed + i * 0x9e3779b9u);
            const float choice = (float(i) + (h & 1023u) / 1024.0f) * rayWeight;
            float cumulative = 0.0f;
            rayBin = 7u;
            [unroll]
            for (uint b3 = 0; b3 < 8u; ++b3)
            {
                cumulative += binProbability[b3];
                if (choice < cumulative && rayBin == 7u && b3 < 7u)
                    rayBin = b3;
            }
            // Bins: two equal-area rings in the cosine-projected disk times four azimuth quadrants.
            float2 binPoint = float2((h >> 10u) & 1023u, (h >> 20u) & 1023u) / 1024.0f; // Code Modification - Surface Guide Stratification
            // Code Modification - Surface Guide Stratification: Rays that share a bin follow the R2 sequence from one random start per
            // probe and bin, so they spread over the bin's area instead of clustering; the uniform marginal keeps the pdf unchanged.
            [branch]
            if ((PGSurfaceFlags & 65536u) != 0u)
            {
                const uint start = PGMixRayBits(guideSeed ^ (rayBin * 0x632be5abu));
                binPoint = frac(float2(start & 1023u, (start >> 10u) & 1023u) / 1024.0f
                    + float(binDrawn[rayBin]) * float2(0.7548776662f, 0.5698402910f));
                ++binDrawn[rayBin];
            }
            // End of Code Modification - Surface Guide Stratification
            radiusSquared = (float(rayBin >> 2u) + binPoint.x) * 0.5f; // Code Modification - Surface Guide Stratification
            sincos(((rayBin & 3u) + binPoint.y) * 1.5707963f, s, c); // Code Modification - Surface Guide Stratification
            sampleWeight = 0.125f / max(binProbability[rayBin], 1.0e-4f);
        }
        // End of Code Modification - Surface Ray Guiding
        const float3 direction = sqrt(radiusSquared) * (c * u + s * v) + sqrt(1.0f - radiusSquared) * n;
        float3 secondary;
        const PGRayResult rayResult = PGTraceOne(probe, direction, true, screenTraces, secondary); // Code Modification - Screen-Space Probe Gather
        // Code Modification - Screen Probe Debug Views: Per-probe ray statistics, only while a view displays them.
        [branch]
        if (debugRayStats)
        {
            const uint kind = PGDebugRayKind;
            debugKinds += float4(kind == 1u, kind == 2u, kind == 3u, kind == 4u);
            if (kind == 1u || kind == 2u)
            {
                debugHitDistance += rayResult.distance;
                debugHits += 1.0f;
            }
            debugVisits += PGDebugRayVisits;
        }
        // End of Code Modification - Screen Probe Debug Views
        if ((rayResult.flags & PG_RAY_VALID) == 0) continue;
        ++valid;
        if ((rayResult.flags & (PG_RAY_BACKFACE | PG_RAY_NEAR_SURFACE)) == 0)
        {
            ++frontRays; // Code Modification - Surface Probe Blocked Rays
            float3 rayRadiance = min(rayResult.radianceWithoutDirectLocal + rayResult.directLocalRadiance + secondary, PGRadianceClamp);
            // Code Modification - Probe GI Surface Stability: Scale by luminance so the clamp preserves the ray's color.
            [branch]
            if (fireflyLimit > 0.0f)
            {
                const float rayLuminance = dot(rayRadiance, float3(0.2126f, 0.7152f, 0.0722f));
                if (rayLuminance > fireflyLimit)
                    rayRadiance *= fireflyLimit / rayLuminance;
            }
            // End of Code Modification - Probe GI Surface Stability
            irradiance += rayRadiance * sampleWeight; // Code Modification - Surface Ray Guiding
            // Code Modification - Screen Probe Directional Lighting: Same importance weight as the radiance estimate.
            luminanceDirection += float4(direction, 1.0f) * (dot(rayRadiance, float3(0.2126f, 0.7152f, 0.0722f)) * sampleWeight);
            // End of Code Modification - Screen Probe Directional Lighting
            // Code Modification - Surface Ray Guiding: The guide records unweighted luminance per bin.
            if (guided)
            {
                binSum[rayBin] += dot(rayRadiance, float3(0.2126f, 0.7152f, 0.0722f));
                ++binRays[rayBin];
            }
            // End of Code Modification - Surface Ray Guiding
        }
        // Code Modification - Surface Ray Guiding: A ray without lighting still observes a dark bin.
        else if (guided)
            ++binRays[rayBin];
        // End of Code Modification - Surface Ray Guiding
    }
    // Code Modification - Surface Probe Blocked Rays: A backface or near-surface hit says the probe sits against or inside
    // geometry; it is not a measurement of darkness. Those rays used to stay in the mean with zero energy, so a probe on a
    // thin moulding, step nosing or door frame was published as confident black. The mean now covers only the rays that
    // carried light (identical when none was blocked), and a probe whose rays are mostly blocked is left unknown so the
    // spatial fill and the field cover it. Real occluders return front-face hits and keep their contact darkening.
    const bool measuredEnough = valid == surfaceRayCount && frontRays * 4u >= surfaceRayCount * 3u;
    const float measuredScale = rcp(float(max(frontRays, 1u)));
    // End of Code Modification - Surface Probe Blocked Rays
    // Code Modification - Surface Radiosity History: Publish complete measurements and keep incomplete traces out of history.
    if (measuredEnough && claimed == 0u) // Code Modification - Surface Ray Budget, Screen Probe Filtering: Only the claiming probe publishes.
    {
        PGSurfaceHistory updated;
        updated.key = key;
        // Code Modification - Surface Radiosity Convergence: Average early samples before switching to the steady-state history weight.
        // Code Modification - Probe GI Surface Stability: Optionally average more updates and keep a matching steady-state weight.
        const uint convergenceUpdates = PGSurfaceHistoryFrames != 0u ? min(PGSurfaceHistoryFrames, PGSurfaceCountMask) : PGSurfaceConvergenceUpdates;
        const uint nextCount = min(updateCount + 1u, convergenceUpdates);
        const float blend = updateCount < convergenceUpdates ? rcp(float(nextCount))
            : (PGSurfaceHistoryFrames != 0u ? rcp(float(convergenceUpdates)) : 0.125f);
        // End of Code Modification - Probe GI Surface Stability
        float3 estimate = irradiance * measuredScale; // Code Modification - Surface Ray Budget, Surface Probe Blocked Rays: Mean over the rays that carried light.
        // Code Modification - Surface Spatial Filter: Mix the new estimate with the accumulated neighbors on the same plane
        // before the temporal blend, so independent per-cell noise does not form blotches.
        [branch]
        if (projectedAnchors && PGSurfaceSpatialFilter > 0.0f)
        {
            const int2 cell = int2(floor(projected.coordinate));
            float3 neighborSum = estimate;
            float neighborWeight = 1.0f;
            [unroll]
            for (uint k = 0; k < 9u; ++k)
            {
                const int2 offset = int2(int(k % 3u) - 1, int(k / 3u) - 1);
                if (all(offset == 0)) continue;
                PGSurfaceHistory neighbor;
                uint neighborCount;
                if (!PGFindSurfaceHistory(PGProjectedCellKey(projected, cell + offset), neighbor, neighborCount)) continue;
                const float weight = PGSurfaceSpatialFilter * saturate(float(neighborCount) / float(PGSurfaceConvergenceUpdates))
                    * (abs(offset.x) + abs(offset.y) == 1 ? 1.0f : 0.5f);
                neighborSum += neighbor.radiance * weight;
                neighborWeight += weight;
            }
            estimate = neighborSum / neighborWeight;
        }
        // End of Code Modification - Surface Spatial Filter
        updated.radiance = hasHistory ? lerp(history.radiance, estimate, blend) : estimate;
        // Code Modification - Surface Ray Guiding: Blend observed bins; unobserved bins keep their value or start at the mean.
        const float estimateLuminance = dot(irradiance * measuredScale, float3(0.2126f, 0.7152f, 0.0722f));
        updated.guide = 0u;
        [unroll]
        for (uint g = 0; g < 8u; ++g)
        {
            const float previous = hasHistory && guideTotal > 0.0f ? binLuminance[g] : estimateLuminance;
            const float observed = binRays[g] != 0u ? binSum[g] / float(binRays[g]) : previous;
            const uint packedHalf = f32tof16(max(lerp(previous, observed, hasHistory ? 0.25f : 1.0f), 0.0f));
            updated.guide[g >> 1u] |= (g & 1u) != 0u ? packedHalf << 16u : packedHalf;
        }
        // End of Code Modification - Surface Ray Guiding
        updated.publication = ((PGFrameIndex & PGSurfaceFrameMask) << PGSurfaceCountBits) | nextCount; // Code Modification - Probe GI Surface Stability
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
    // Code Modification - Screen Probe Filtering: A fresh probe publishes this frame's complete estimate; filtering happens in screen space.
    if (freshProbe)
    {
        const float freshConfidence = measuredEnough ? 1.0f : 0.0f; // Code Modification - Surface Probe Blocked Rays
        // Code Modification - Screen Probe Directional Lighting: Publish the direction beside the probe radiance.
        [branch]
        if ((PGSurfaceFlags & 128u) != 0u)
            PGSurfaceDirectionOutput[thread.xy] = luminanceDirection * measuredScale; // Code Modification - Surface Probe Blocked Rays
        // Code Modification - Screen Probe Debug Views: The host disables directional lighting in these views, so the direction
        // image is free to carry the statistics: hit type shares, or mean hit distance and mean node visits per ray.
        else if (debugRayStats)
            PGSurfaceDirectionOutput[thread.xy] = PGScreenProbeDebugView() == PG_SCREEN_DEBUG_HIT_TYPE ? debugKinds * rayWeight
                : float4(debugHits > 0.0f ? debugHitDistance / debugHits : -1.0f, debugVisits * rayWeight, 0.0f, 1.0f);
        // End of Code Modification - Screen Probe Debug Views
        // End of Code Modification - Screen Probe Directional Lighting
        PGSurfaceSamplesOutput[thread.xy] = float4(irradiance * measuredScale, secondaryProbe // Code Modification - Surface Probe Blocked Rays
            
            ? PGEncodeSecondaryProbe(pixel - tileOrigin, tilePixels, freshConfidence) : freshConfidence);
        return;
    }
    // End of Code Modification - Screen Probe Filtering
    PGSurfaceSamplesOutput[thread.xy] = projectedAnchors ? projectedOutput : float4(radiance, outputConfidence); // Code Modification - Adaptive Screen Probes, Probe GI Surface Stability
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

// Code Modification - Field Trace Ray Groups: One thread per probe ray, groupId.y selects the block of 64 rays. Same rays,
// directions and output addresses as one iteration of the TraceProbesCS loop, so the trace output is unchanged; the threads
// no longer trace up to three rays in a row with the last iteration a quarter occupied. No groupshared memory, no barriers.
[numthreads(64, 1, 1)]
void TraceProbesRayGroupsCS(uint3 groupId : SV_GroupID, uint threadId : SV_GroupIndex)
{
    uint update = groupId.x;
    uint rayIndex = groupId.y * 64u + threadId;
    if (update >= PGUpdateCount || rayIndex >= PGRaysPerProbe) return;
    uint slot = PGUpdateIndices[update];
    if (slot >= PGCapacity) return;
    PGProbe probe = PGProbes[slot];
    PGRayResult result = (PGRayResult)0;
    float3 secondaryRadiance = 0;
    if ((probe.flags & PG_ALLOCATED) != 0) result = PGTraceOne(probe, PGRayDirection(rayIndex, slot, probe.generation), false, false, secondaryRadiance);
    const uint address = update * PGRaysPerProbe + rayIndex;
    PGTraceOutput[address] = result;
    if (PGSecondaryLocalEpoch != 0)
    {
        PGRayResult secondary = (PGRayResult)0;
        secondary.directLocalRadiance = secondaryRadiance;
        PGTraceOutput[address + PGUpdateCount * PGRaysPerProbe] = secondary;
    }
}
// End of Code Modification - Field Trace Ray Groups
