// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Surfel GI: Trace the scheduled surfels against the shared triangle scene and integrate
// the result with a multi-scale mean estimator. Hit shading follows the Probe GI conventions (ProbeGITrace.hlsl)
// so methods 3 and 4 compare under identical light, material and sky rules.
StructuredBuffer<float2> SGMoments : register(t8);
#define SG_READ_MOMENTS(index) SGMoments[index]
#include "SurfelGIGridLookup.hlsli"

SamplerState SGMaterialSampler : register(s0);
#define SVO_BVH_MATERIAL_ATLAS
#define SVO_BVH_ATLAS_SAMPLER SGMaterialSampler
#define SVO_BVH_REQUIRE_ALPHA_RESIDENCY
// Code Modification - RT Player Body: GI rays follow the shadow caster rule of r_RT_Reflections_PlayerBody (see CommonSVOBvh.cfi).
#define SVO_BVH_GI_RAYS
// End of Code Modification - RT Player Body
#include "CommonSVOBvh.cfi"

StructuredBuffer<SGSurfel> SGSurfels : register(t0);
StructuredBuffer<SGSurfelLight> SGSurfelLights : register(t1);
StructuredBuffer<SGLight> SGLights : register(t5);
StructuredBuffer<uint> SGUpdateList : register(t9);
StructuredBuffer<float4> SGRayRadiance : register(t10); // Per ray: weighted radiance and state (integrate pass).
StructuredBuffer<uint> SGCounters : register(t11);
TextureCube<float4> SGLiveSky : register(t13);
StructuredBuffer<float> SGGuide : register(t14); // Learned luminance per guiding bin (last update).

struct SGHitMaterialMaps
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
StructuredBuffer<SGHitMaterialMaps> SGHitMaterialMapTable : register(t57);

StructuredBuffer<float4> SGRayHits : register(t12); // Per ray: world direction and hit distance (negative = unknown).

RWStructuredBuffer<float4> SGRayRadianceOutput : register(u0); // Per ray: weighted radiance and state (trace pass).
RWStructuredBuffer<SGSurfelLight> SGLightOutput : register(u1);
RWStructuredBuffer<SGSurfel> SGSurfelsOutput : register(u2);
RWStructuredBuffer<float2> SGMomentsOutput : register(u3);
RWStructuredBuffer<float4> SGRayHitsOutput : register(u1);
RWStructuredBuffer<float> SGGuideOutput : register(u4);
// Per update entry, two records: hit position (w = 1 when valid) and packed geometric normal. Trace pass only.
RWStructuredBuffer<float4> SGSpawnCandidateRecord : register(u5); // Integrate pass: ray spawn candidate per update.
// Code Modification - Surfel GI Cell Irradiance
StructuredBuffer<uint2> SGCellLight : register(t15); // 6 bins per cell, see SurfelGICellLight.hlsl.
// End of Code Modification - Surfel GI Cell Irradiance

bool SGSegmentCovered(float3 origin, float3 direction, float distance)
{
    // An incomplete scene snapshot cannot prove a miss, exactly as for Probe GI.
    float3 end = origin + direction * distance;
    float radiusSquared = SGCoverageRadius * SGCoverageRadius;
    return SGCoverageComplete != 0 && SGCoverageRadius > 0
        && dot(origin - SGCoverageCenter, origin - SGCoverageCenter) <= radiusSquared
        && dot(end - SGCoverageCenter, end - SGCoverageCenter) <= radiusSquared;
}

float3 SGEvaluateSkyMiss(float3 direction)
{
    if (SGLiveSkyScale <= 0.0f)
        return max(lerp(SGSkyLower, SGSkyUpper, saturate(direction.z * 0.5f + 0.5f)), 0);
    float weight = smoothstep(0.0f, 0.06f, direction.z);
    if (weight <= 0.0f)
        return 0;
    // The directional light already supplies the sun disc.
    if (SGLightCount > 0 && SGLights[0].type == 0)
        weight *= 1.0f - smoothstep(0.9995f, 0.9998f, dot(direction, -SGSafeNormal(SGLights[0].direction)));
    return max(SGLiveSky.SampleLevel(SGMaterialSampler, direction, 4.0f).rgb, 0.0f) * (weight * SGLiveSkyScale);
}

float SGShadowVisibility(float3 origin, float3 direction, float distance)
{
    if (!SGSegmentCovered(origin, direction, distance))
        return 0;
    SSvoBvhHit shadow = SvoBvhTraceInternal(origin, direction, distance, uint2(SGTlasCount, SGInstanceCount), true);
    return shadow.bHit || shadow.bIncomplete ? 0 : 1;
}

// Direct irradiance at a hit from the sun and local lights, with the renderer's attenuation models.
float3 SGEvaluateDirect(float3 position, float3 geometricNormal, float3 shadingNormal)
{
    float3 irradiance = 0;
    [loop]
    for (uint lightIndex = 0; lightIndex < SGLightCount; ++lightIndex)
    {
        SGLight light = SGLights[lightIndex];
        if (light.intensity <= 0)
            continue;
        float3 towardLight = -SGSafeNormal(light.direction);
        float distance = SGTraceDistance;
        float attenuation = 1;
        if (light.type != 0)
        {
            float3 delta = light.position - position;
            distance = length(delta);
            if (distance <= 1.0e-5f || light.range <= 0 || distance >= light.range)
                continue;
            towardLight = delta / distance;
            float ratio = distance / light.range;
            float window = saturate(1 - ratio * ratio * ratio * ratio);
            attenuation = window * window / max(distance * distance, 1.0e-4f);
            if (light.attenuationBulbSize > 0.0f)
            {
                float bulb = light.attenuationBulbSize;
                float edgeFade = saturate((1.0f - ratio) * 5.0f);
                float normalized = edgeFade * (1.0f + bulb) / max(distance, bulb);
                attenuation = normalized * normalized;
            }
            else if (light.attenuationBulbSize < 0.0f)
                attenuation = saturate(1.0f - ratio);
            if (light.type == 2)
            {
                float coneCosine = dot(-towardLight, SGSafeNormal(light.direction));
                float cone = saturate((coneCosine - light.cosOuter) / max(light.cosInner - light.cosOuter, 1.0e-5f));
                attenuation *= cone * cone;
            }
        }
        float cosine = saturate(dot(shadingNormal, towardLight));
        if (cosine <= 0 || attenuation <= 0)
            continue;
        float visibility = 1;
        if ((light.castsShadow & 1u) != 0)
        {
            float side = dot(geometricNormal, towardLight) >= 0 ? 1 : -1;
            float3 origin = position + geometricNormal * (side * SGRayBias);
            visibility = SGShadowVisibility(origin, towardLight, max(distance - 2 * SGRayBias, SGRayBias));
        }
        irradiance += max(light.color, 0) * (light.intensity * attenuation * cosine * visibility);
    }
    return irradiance;
}

// Previous-frame surfel radiance at a ray hit: this feedback carries every further bounce.
float3 SGSampleSurfels(float3 position, float3 normal, out float coverage)
{
    coverage = 0;
    uint first, count, total;
    if (!SGCellRange(position, first, count, total))
        return 0;
    float3 sum = 0, openSum = 0;
    float visibleWeight = 0;
    [loop]
    for (uint i = 0; i < count; ++i)
    {
        uint slot = SGCellRef(first, count, total, i);
        if (slot >= SGCapacity)
            continue;
        SGSurfel surfel = SGSurfels[slot];
        float wide = SGSurfelWeight(surfel, position, normal, SG_GATHER_SCALE);
        if (wide <= 0)
            continue;
        SGSurfelLight light = SGSurfelLights[slot];
        if (!all(isfinite(light.mean.rgb)))
            continue;
        float trust = wide * SGLightTrust(light);
        float weight = trust * SGSurfelVisibility(slot, surfel, position);
        sum += light.mean.rgb * weight;
        visibleWeight += weight;
        openSum += light.mean.rgb * trust;
        coverage += trust;
    }
    // Same rule as the screen gather: visibility reweights, it never turns a supported hit into a missing bounce.
    float3 open = coverage > 1.0e-4f ? openSum / coverage : 0;
    float3 visible = visibleWeight > 1.0e-4f ? sum / visibleWeight : 0;
    return lerp(open, visible, coverage > 1.0e-4f ? saturate(visibleWeight / (0.25f * coverage)) : 0.0f);
}

// Code Modification - Surfel GI Cell Irradiance: one-read multi-bounce lookup from the per-cell summary built by
// SurfelGICellLight.hlsl. The per-surfel lookup above scanned the hit's cell with the depth-moment test for every
// ray and cost most of the trace pass (about 5 of 6.4 ms in the kitchen on DX11).
float3 SGSampleCellLight(float3 position, float3 normal, out float coverage)
{
    coverage = 0;
    int3 cell;
    uint cascade = SGFindCascade(position, cell);
    if (cascade >= SG_MAX_CASCADES)
        return 0;
    uint base = SGCellIndex(cascade, cell) * 6u;
    float3 share = normal * normal;
    float3 sum = 0;
    [unroll] for (uint axis = 0; axis < 3u; ++axis)
    {
        uint2 packed = SGCellLight[base + axis * 2u + (normal[axis] < 0.0f ? 1u : 0u)];
        float3 color = float3(f16tof32(packed.x), f16tof32(packed.x >> 16), f16tof32(packed.y));
        float weight = f16tof32(packed.y >> 16) * share[axis];
        sum += color * weight;
        coverage += weight;
    }
    return coverage > 1.0e-4f && all(isfinite(sum)) ? sum / coverage : 0;
}
// End of Code Modification - Surfel GI Cell Irradiance

// Start of a surfel's rays, shared by the trace pass and by the spawn candidates rebuilt in the integrate pass.
float3 SGRayOrigin(SGSurfel surfel)
{
    return surfel.position + SGUnpackNormal(surfel.normal) * max(SGRayBias, 0.01f);
}

// Returns false when the ray result is unknown (incomplete traversal or scene coverage).
bool SGTraceRadiance(float3 origin, float3 direction, float footprint, float3 fallbackIrradiance, out float3 radiance, out float hitDistance,
    out bool uncovered, out float3 hitPosition, out float3 hitNormal)
{
    radiance = 0;
    hitDistance = 1.0e30f;
    uncovered = false;
    hitPosition = 0;
    hitNormal = 0;
    float traceLength = SGTraceDistance;
    SSvoBvhHit hit = SvoBvhTrace(origin, direction, traceLength, uint2(SGTlasCount, SGInstanceCount));
    if (hit.bIncomplete)
        return false;
    // The scene snapshot must cover the traversed part only: a ray that hits within the covered region is valid
    // even if its full length would leave it (testing the whole length first dropped exactly the rays towards
    // windows and openings, biasing interiors). A miss still needs the full segment to count as sky.
    if (!SGSegmentCovered(origin, direction, hit.bHit ? hit.t : traceLength))
        return false;
    if (!hit.bHit)
    {
        radiance = SGSkyMissAllowed != 0 ? min(SGEvaluateSkyMiss(direction), SGRadianceClamp) : 0;
        return true;
    }

    hitDistance = hit.t;
    SSvoBvhInstance instance = svoBvhInstances[hit.instanceIndex];
    uint subset;
    float2 uv = SvoBvhGetHitUV(hit.triangleSlot, hit.barycentrics, subset);
    const float2 meshUV = uv;
    SSvoBvhMaterial material = svoBvhMaterials[instance.materialOffset + subset];
    bool textured = material.emissiveAndSlice.w >= 0;
    bool cutout = (instance.flags & SVO_BVH_INSTANCE_ALPHATEST) != 0 && material.diffuseAndAlphaRef.w > 0;
    if ((textured && SGMaterialTextureSize == 0) || (cutout && !textured))
        return false;

    float3 geometricNormal = SvoBvhGetHitGeometricNormal(hit);
    bool backface = dot(geometricNormal, direction) > 0;
    // A back face means the ray left through the inside of a closed mesh; it carries no light from that side.
    // A back face means the ray started inside or under geometry. As in the reference surfel GI it is not counted
    // as a black sample (that turned surfels at intersecting geometry black with full trust); it is unknown for the
    // radiance and recorded at half distance for the depth moments.
    if (backface && !cutout)
    {
        hitDistance = hit.t * 0.5f;
        return false;
    }
    float3 shadingNormal = SvoBvhGetHitShadingNormal(hit, geometricNormal);
    if (backface)
    {
        geometricNormal = -geometricNormal;
        shadingNormal = -shadingNormal;
    }
    float3 position = origin + direction * hit.t;
    float3 albedo = max(material.diffuseAndAlphaRef.rgb, 0);
    if (textured)
    {
        uv = uv * material.diffuseUvScaleOffset.xy + material.diffuseUvScaleOffset.zw;
        float lod = SvoBvhGetHitTextureLod(hit, direction, hit.t, footprint, SGMaterialTextureSize);
        albedo *= SvoBvhSampleMaterialAtlas(uv, material.emissiveAndSlice.w, lod).rgb;
    }
    // A bounded reflectance keeps the infinite-bounce feedback contractive.
    albedo = min(albedo, 0.98f);

    float3 incident = SGEvaluateDirect(position, geometricNormal, shadingNormal) / SG_PI;
    [branch]
    if ((SGFlags & SG_FLAG_MULTI_BOUNCE) != 0)
    {
        float coverage;
        // Code Modification - Surfel GI Cell Irradiance: the per-cell summary unless the exact lookup is selected.
        float3 bounce = (SGFlags & SG_FLAG_EXACT_HIT_LOOKUP) != 0u
            ? SGSampleSurfels(position + geometricNormal * SGRayBias, shadingNormal, coverage)
            : SGSampleCellLight(position + geometricNormal * SGRayBias, shadingNormal, coverage);
        // End of Code Modification - Surfel GI Cell Irradiance
        // Surfels exist only where the camera has looked. Where a hit has no surfel support (behind the camera,
        // outside the view), the tracing surfel's own irradiance stands in for the unknown incoming light, so
        // further bounces from unseen surfaces are not simply lost.
        // No surfel support at the hit contributes no further bounce, as in the reference. Substituting the tracing
        // surfel's own value gave every surfel its own gain (depending on its share of off-screen hits), which
        // showed as static low-frequency clouds.
        if (coverage > 1.0e-3f)
            incident += bounce * SGFeedbackGain;
        // Code Modification - Surfel GI Ray Spawn: report the unsupported front-face hit as a spawn candidate.
        else
        {
            uncovered = true;
            hitPosition = position;
            hitNormal = geometricNormal;
        }
        // End of Code Modification - Surfel GI Ray Spawn
    }

    // Macro-blended terrain stores detail parameters in the emission channels.
    const bool terrainDetail = material.diffuseAndAlphaRef.w == -2.0f;
    float3 emitted = terrainDetail ? 0.0f : max(material.emissiveAndSlice.rgb, 0) * max(SGEmissionScale, 0);
    [branch]
    if ((SGFlags & SG_FLAG_EMISSION_MAPS) != 0u && any(emitted > 0.0f))
    {
        const SGHitMaterialMaps maps = SGHitMaterialMapTable[instance.materialOffset + subset];
        if (maps.slices.w >= 0 && SGMaterialTextureSize != 0)
        {
            const float2 emissionUV = meshUV * material.diffuseUvScaleOffset.xy + material.diffuseUvScaleOffset.zw;
            const float emissionLod = SvoBvhGetHitTextureLod(hit, direction, hit.t, footprint, SGMaterialTextureSize);
            const float4 emissionSample = SvoBvhSampleMaterialAtlas(emissionUV, float(maps.slices.w), emissionLod);
            const float gamma = maps.detailAndEmission.w;
            const float range = gamma == 1.0f ? 1.0f : pow(max(SGLuminance(emissionSample.rgb), 1.0e-6f), gamma - 1.0f);
            emitted *= max(emissionSample.rgb * emissionSample.a * range, 0.0f);
        }
        else if (maps.slices.w == -2)
            emitted = 0.0f;
    }
    radiance = emitted + albedo * incident;
    float peak = max(radiance.r, max(radiance.g, radiance.b));
    if (peak > SGRadianceClamp)
        radiance *= SGRadianceClamp / peak;
    return true;
}

float3 SGCosineDirection(float2 u, float3 normal)
{
    float3 tangent, bitangent;
    SGBasis(normal, tangent, bitangent);
    float radius = sqrt(u.x);
    float angle = 2.0f * SG_PI * u.y;
    float3 local = float3(radius * cos(angle), radius * sin(angle), sqrt(saturate(1.0f - u.x)));
    return normalize(tangent * local.x + bitangent * local.y + normal * local.z);
}

uint SGScheduledCount()
{
    return min(SGCounters[SG_COUNTER_UPDATES], SGUpdateCapacity);
}

// Rays for this update: more while a surfel is young or noisy, fewer once it has converged. Trace and integrate
// evaluate this with the same, still unchanged, lighting record.
uint SGRaysForSurfel(SGSurfelLight light)
{
    uint rays = clamp(SGRaysPerSurfel, 1u, SG_MAX_TRACED_RAYS);
    if (SGAdaptiveRays == 0u)
        return rays;
    if ((SGFlags & SG_FLAG_SHARED_AVERAGE) != 0u)
    {
        // Shared-average variant: the full ray count for the first 20 updates, then in proportion to the relative noise.
        if (SGSampleCount(light) < 20.0f)
            return SG_MAX_TRACED_RAYS;
        float relative = sqrt(SGLightVariance(light)) / max(SGLuminance(light.mean.rgb), 1.0e-3f);
        return clamp(uint(lerp(float(rays), float(SG_MAX_TRACED_RAYS), saturate(1.2f * relative))), rays, SG_MAX_TRACED_RAYS);
    }
    // Multi-scale estimator: 32 rays while warming up, then extra rays while the estimator reports a real change.
    if (SGSampleCount(light) < 4.0f)
        return min(32u, SG_MAX_TRACED_RAYS);
    // Code Modification - Surfel GI Ray Cost: the inconsistency of a converged surfel under stationary noise sits
    // around 0.2-0.3 (the short mean's own spread), so a fixed +12 above 0.3 boosted about half of all updates and
    // was most of the trace cost. Lighting that actually changed drives it well above 1; the boost now ramps from
    // 0.6 to 1.6 and at most doubles the base count.
    float boost = saturate(SGLightInconsistency(light) - 0.6f);
    return min(rays + uint(float(rays) * boost + 0.5f), SG_MAX_TRACED_RAYS);
    // End of Code Modification - Surfel GI Ray Cost
}

// Guiding bin of a direction in the surfel frame.
uint SGGuideBin(float3 local)
{
    uint2 cell = min(uint2(SGHemiOctEncode(local) * SG_GUIDE_RESOLUTION), SG_GUIDE_RESOLUTION - 1u);
    return cell.y * SG_GUIDE_RESOLUTION + cell.x;
}

// Solid-angle density of the guided distribution: bin probability times 64 bins per unit uv, divided by the
// hemi-oct Jacobian dw/duv = 2 / |v|^3 (v = the unnormalized octahedral direction).
float SGGuidePdf(float binWeight, float mass, float3 local)
{
    float3 v = local / max(abs(local.x) + abs(local.y) + max(local.z, 0.0f), 1.0e-6f);
    float lengthCubed = pow(length(v), 3.0f);
    return (binWeight / mass) * float(SG_GUIDE_BINS) * lengthCubed * 0.5f;
}

// Irradiance sharing: the weighted mean of the neighbours within two radii that face a similar
// way. Blending each surfel slowly towards it removes the per-surfel bias a few window rays leave behind.
float4 SGNeighbourEstimate(uint slot, SGSurfel surfel, float3 normal)
{
    uint first, count, total;
    if (!SGCellRange(surfel.position, first, count, total))
        return 0;
    float3 sum = 0;
    float weightSum = 0;
    float reach = 2.0f * surfel.radius;
    [loop]
    for (uint i = 0; i < count; ++i)
    {
        uint other = SGCellRef(first, count, total, i);
        if (other == slot || other >= SGCapacity)
            continue;
        SGSurfel neighbour = SGSurfels[other];
        float3 offset = neighbour.position - surfel.position;
        float distance = length(offset);
        if (distance >= reach || distance <= 1.0e-5f)
            continue;
        float3 neighbourNormal = SGUnpackNormal(neighbour.normal);
        float3 toward = offset / distance;
        if (dot(toward, normal) < -0.2f || dot(-toward, neighbourNormal) < -0.2f)
            continue;
        SGSurfelLight light = SGSurfelLights[other];
        if (!all(isfinite(light.mean.rgb)))
            continue;
        float falloff = 1.0f - distance / reach;
        float weight = smoothstep(0.0f, 1.0f, saturate(dot(normal, neighbourNormal)) * falloff) * SGLightTrust(light);
        sum += light.mean.rgb * weight;
        weightSum += weight;
    }
    return weightSum > 0.0f ? float4(sum / weightSum, weightSum) : float4(0, 0, 0, 0);
}

// Code Modification - Surfel GI Ray Parallel Trace: one thread per ray instead of one per surfel update. With a
// thread looping over all of its surfel's rays, a frame had only a thousand or two threads, each a long serial chain
// of traversals; the pass was latency bound, so it cost the same however few updates were scheduled. Threads are
// ordered ray-major (all entries of ray 0, then ray 1, ...), so a wave shares a ray index and stays coherent, and
// the per-update sums move to the integrate pass.
[numthreads(64, 1, 1)]
void TraceSurfelsCS(uint3 thread : SV_DispatchThreadID)
{
    uint entry = thread.x % SGUpdateCapacity;
    uint ray = thread.x / SGUpdateCapacity;
    if (entry >= SGScheduledCount() || ray >= SG_MAX_TRACED_RAYS)
        return;
    uint slot = SGUpdateList[entry];
    SGSurfel surfel = SGSurfels[slot];
    SGSurfelLight ownLight = SGSurfelLights[slot];
    uint rays = SGRaysForSurfel(ownLight);
    float3 normal = SGUnpackNormal(surfel.normal);
    if (ray == 0u)
        SGRayHitsOutput[entry * SG_MAX_RAYS + SG_SHARED_RECORD] =
            (SGFlags & SG_FLAG_SHARED_AVERAGE) != 0u ? SGNeighbourEstimate(slot, surfel, normal) : float4(0, 0, 0, 0);
    if (ray >= rays)
        return;
    float3 ownIrradiance = SGSampleCount(ownLight) > 0.0f ? ownLight.mean.rgb : float3(0, 0, 0);
    float3 tangent, bitangent;
    SGBasis(normal, tangent, bitangent);
    float3 origin = SGRayOrigin(surfel);
    // A per-surfel Cranley-Patterson rotation decorrelates neighbours; the sequence index is the surfel's own
    // running ray count, so every surfel walks one contiguous low-discrepancy set instead of white noise.
    uint seed = SGHash(slot * 0x9e3779b9u ^ surfel.birth);
    float2 rotation = float2(SGHashFloat(seed), SGHashFloat(seed ^ 0x68bc21ebu));
    float footprint = sqrt(2.0f * SG_PI / float(rays));

    // Path guiding: with probability pGuide, rays follow the learned luminance of the surfel's 8x8 map,
    // so the few directions towards a window are sampled on purpose rather than by chance. The probability ramps
    // up with the surfel's age; every ray is weighted by the one-sample mixture pdf, so the estimate stays unbiased.
    float guideMass = 0.0f;
    float guideProbability = 0.0f;
    if ((SGFlags & SG_FLAG_PATH_GUIDING) != 0u)
    {
        [loop] for (uint bin = 0; bin < SG_GUIDE_BINS; ++bin)
            guideMass += SGGuide[slot * SG_GUIDE_BINS + bin];
        if (guideMass > 1.0e-6f && all(isfinite(guideMass)))
            guideProbability = 0.9f * saturate(SGSampleCount(ownLight) / 16.0f);
    }

    uint index = surfel.updates + ray;
    float2 u = frac(SGR2(index) + rotation);
    float choice = SGHashFloat(seed ^ (index * 0x85ebca6bu));
    float3 local;
    if (choice < guideProbability)
    {
        // Pick a bin by its learned weight, then a uniform point inside it.
        float target = u.x * guideMass;
        float accumulated = 0.0f;
        uint chosen = SG_GUIDE_BINS - 1u;
        float within = 0.5f;
        [loop] for (uint bin = 0; bin < SG_GUIDE_BINS; ++bin)
        {
            float weight = SGGuide[slot * SG_GUIDE_BINS + bin];
            if (target < accumulated + weight)
            {
                chosen = bin;
                within = saturate((target - accumulated) / max(weight, 1.0e-9f));
                break;
            }
            accumulated += weight;
        }
        float2 uv = (float2(chosen % SG_GUIDE_RESOLUTION, chosen / SG_GUIDE_RESOLUTION) + float2(within, u.y)) / SG_GUIDE_RESOLUTION;
        local = SGHemiOctDecode(uv);
    }
    else
        local = SGToSurfelFrame(SGCosineDirection(u, normal), normal);
    local.z = max(local.z, 1.0e-4f);
    local = normalize(local);
    float3 direction = normalize(tangent * local.x + bitangent * local.y + normal * local.z);
    float cosinePdf = local.z / SG_PI;
    float sampleWeight = 1.0f;
    if (guideProbability > 0.0f)
    {
        float guidePdf = SGGuidePdf(SGGuide[slot * SG_GUIDE_BINS + SGGuideBin(local)], guideMass, local);
        sampleWeight = cosinePdf / max((1.0f - guideProbability) * cosinePdf + guideProbability * guidePdf, 1.0e-8f);
    }
    float3 radiance;
    float hitDistance;
    bool uncovered;
    float3 hitPosition, hitNormal;
    bool known = SGTraceRadiance(origin, direction, footprint, ownIrradiance, radiance, hitDistance, uncovered, hitPosition, hitNormal);
    // A single non-finite ray (degenerate hit attributes, a bad texel) would poison the surfel and, through the
    // multi-bounce lookup, every surfel that sees it; such a ray is treated as unknown.
    known = known && all(isfinite(radiance)) && isfinite(hitDistance);
    float3 weighted = radiance * sampleWeight;
    known = known && all(isfinite(weighted));
    // A known hit without surfel support is a ray-spawn candidate (state 2); its position is the ray origin plus the
    // recorded distance, and its geometric normal goes into the first record.
    bool candidate = known && uncovered && all(isfinite(hitNormal)) && dot(hitNormal, hitNormal) > 1.0e-6f;
    float momentDistance = known ? hitDistance : (hitDistance < 1.0e29f ? hitDistance : -1.0f);
    // First record: packed direction, luminance for the guiding map (unknown rays: negative), packed hit normal,
    // moment distance. Second record: weighted radiance and the ray state (0 unknown, 1 known, 2 spawn candidate).
    SGRayHitsOutput[entry * SG_MAX_RAYS + ray] = float4(asfloat(SGPackNormal(direction)), known ? SGLuminance(radiance) : -1.0f,
        asfloat(SGPackNormal(candidate ? normalize(hitNormal) : float3(0, 0, 1))), momentDistance);
    SGRayRadianceOutput[entry * SG_MAX_RAYS + ray] = float4(known ? weighted : float3(0, 0, 0), candidate ? 2.0f : (known ? 1.0f : 0.0f));
}
// End of Code Modification - Surfel GI Ray Parallel Trace

// Blend this update's hit distances into the surfel's depth moments. As in the reference surfel GI every ray
// splats into all texels with a sharp cosine lobe (pow 32), so each texel receives a smooth, well-sampled estimate,
// and a slow blend keeps the visibility from changing between updates.
void SGIntegrateMoments(uint entry, uint slot, SGSurfel surfel, uint rays)
{
    float3 normal = SGUnpackNormal(surfel.normal);
    float inverseRadius = 1.0f / max(surfel.radius, 1.0e-3f);
    float2 sums[SG_MOMENT_TEXELS];
    float weights[SG_MOMENT_TEXELS];
    [unroll] for (uint i = 0; i < SG_MOMENT_TEXELS; ++i)
    {
        sums[i] = 0;
        weights[i] = 0;
    }
    [loop]
    for (uint ray = 0; ray < min(rays, SG_MAX_TRACED_RAYS); ++ray)
    {
        float4 hit = SGRayHits[entry * SG_MAX_RAYS + ray];
        if (hit.w < 0.0f)
            continue;
        float distance = min(hit.w * inverseRadius, SGMomentRange);
        float3 local = SGToSurfelFrame(SGUnpackNormal(asuint(hit.x)), normal);
        [unroll] for (uint j = 0; j < SG_MOMENT_TEXELS; ++j)
        {
            float lobe = saturate(dot(SGMomentTexelDirection(j), local)) + 0.01f;
            lobe *= lobe; lobe *= lobe; lobe *= lobe; lobe *= lobe; lobe *= lobe; // pow 32
            sums[j] += float2(distance, distance * distance) * lobe;
            weights[j] += lobe;
        }
    }
    [unroll] for (uint k = 0; k < SG_MOMENT_TEXELS; ++k)
    {
        if (weights[k] <= 1.0e-4f)
            continue;
        uint index = slot * SG_MOMENT_TEXELS + k;
        float2 previous = SGMomentsOutput[index];
        float2 current = sums[k] / weights[k];
        SGMomentsOutput[index] = previous.x <= 0.0f ? current : lerp(previous, current, 0.05f * saturate(weights[k]));
    }
}
// Learn the guiding map: each known ray moves its bin towards luminance times cosine (EMA 0.02),
// so bright directions such as a window gain probability while the map stays stable.
void SGLearnGuide(uint entry, uint slot, SGSurfel surfel, uint rays, bool fresh)
{
    uint base = slot * SG_GUIDE_BINS;
    if (fresh)
    {
        [loop] for (uint bin = 0; bin < SG_GUIDE_BINS; ++bin)
            SGGuideOutput[base + bin] = 0.0f;
    }
    float3 normal = SGUnpackNormal(surfel.normal);
    [loop]
    for (uint ray = 0; ray < min(rays, SG_MAX_TRACED_RAYS); ++ray)
    {
        float4 hit = SGRayHits[entry * SG_MAX_RAYS + ray];
        if (hit.y < 0.0f || !isfinite(hit.y))
            continue;
        float3 local = SGToSurfelFrame(SGUnpackNormal(asuint(hit.x)), normal);
        uint bin = SGGuideBin(local);
        float value = hit.y * saturate(local.z);
        SGGuideOutput[base + bin] = lerp(SGGuideOutput[base + bin], value, 0.02f) + 1.0e-7f;
    }
}

[numthreads(64, 1, 1)]
void IntegrateSurfelsCS(uint3 thread : SV_DispatchThreadID)
{
    uint entry = thread.x;
    if (entry >= SGScheduledCount())
        return;
    uint slot = SGUpdateList[entry];
    SGSurfel surfel = SGSurfelsOutput[slot];
    SGSurfelLight light = SGLightOutput[slot];
    uint rays = SGRaysForSurfel(light);
    SGIntegrateMoments(entry, slot, surfel, rays);
    if ((SGFlags & SG_FLAG_PATH_GUIDING) != 0u)
        SGLearnGuide(entry, slot, surfel, rays, SGSampleCount(light) < 0.5f);
    surfel.updates += rays;
    SGSurfelsOutput[slot] = surfel;
    // Code Modification - Surfel GI Ray Parallel Trace: sum this update's rays (written one thread per ray) and offer
    // the first spawn candidate of an offering update to the ray spawn pass. Surfels were only placed where the camera
    // looked, so a bounce off an unseen surface was missing and a view's lighting depended on where the camera had
    // been; a fraction of the updates therefore offer an unsupported hit for a new surfel.
    float3 raySum = 0;
    uint valid = 0;
    bool offerSpawn = SGRaySpawnRate > 0.0f && SGHashFloat(SGHash(slot * 0x27d4eb2du ^ SGFrame)) < SGRaySpawnRate;
    float4 spawnRecord = float4(0, 0, 0, 0);
    float spawnNormal = asfloat(SGPackNormal(float3(0, 0, 1)));
    [loop]
    for (uint ray = 0; ray < min(rays, SG_MAX_TRACED_RAYS); ++ray)
    {
        float4 radianceRecord = SGRayRadiance[entry * SG_MAX_RAYS + ray];
        if (radianceRecord.a < 0.5f)
            continue;
        raySum += radianceRecord.rgb;
        ++valid;
        if (offerSpawn && spawnRecord.w == 0.0f && radianceRecord.a > 1.5f)
        {
            float4 hit = SGRayHits[entry * SG_MAX_RAYS + ray];
            spawnRecord = float4(SGRayOrigin(surfel) + SGUnpackNormal(asuint(hit.x)) * hit.w, 1.0f);
            spawnNormal = hit.z;
        }
    }
    SGSpawnCandidateRecord[entry * 2u] = all(isfinite(spawnRecord)) ? spawnRecord : float4(0, 0, 0, 0);
    SGSpawnCandidateRecord[entry * 2u + 1u] = float4(spawnNormal, 0, 0, 0);
    float4 traced = float4(valid > 0u ? raySum / float(valid) : float3(0, 0, 0), float(valid) / float(max(rays, 1u)));
    // End of Code Modification - Surfel GI Ray Parallel Trace
    if (traced.a <= 0.0f)
        return;

    // Multi-scale mean estimator following the reference surfel GI: a plain average while warming up, then a long
    // mean that catches up with the short mean only on sustained inconsistency, damped for noisy surfels. A single
    // bright outlier (a few rays through a window) therefore never restarts a surfel, which is what left static,
    // surfel-sized clouds; the sample count is never reset.
    float3 sample = traced.rgb;
    if (!all(isfinite(sample)))
        return;
    if (!all(isfinite(light.mean)) || !all(isfinite(light.shortMean)))
        light = (SGSurfelLight)0;
    float count = SGSampleCount(light);
    float variance = SGLightVariance(light);
    float inconsistency = SGLightInconsistency(light);
    float damping = SGLightDamping(light);
    float sampleLuminance = SGLuminance(sample);
    if (count < 0.5f)
    {
        light.mean.rgb = sample;
        light.shortMean.rgb = sample;
        SGPackLightState(light, 1.0f, 1.0f, sampleLuminance * sampleLuminance, 1.0f);
        SGLightOutput[slot] = light;
        return;
    }
    float sigma = sqrt(max(variance, 1.0e-8f));
    float shortLuminance = SGLuminance(light.shortMean.rgb);
    // Firefly clamp against the short mean once a few updates exist.
    if (count >= 4.0f)
    {
        float ceiling = shortLuminance + 8.0f * sigma + 0.02f + 0.1f * shortLuminance;
        if (sampleLuminance > ceiling)
            sample *= ceiling / sampleLuminance;
    }
    float clippedLuminance = SGLuminance(sample);
    float historyFloor = 1.0f / max(float(SGHistoryFrames), 2.0f);
    bool sharedAverage = (SGFlags & SG_FLAG_SHARED_AVERAGE) != 0u;
    // Default: a plain average for the first 32 updates, then the multi-scale mean estimator (short blend 0.1,
    // catch-up only on sustained inconsistency, damped for noisy surfels). Shared-average variant: a running average over
    // the whole history with a slow short mean and the same catch-up on top.
    // Code Modification - Surfel GI Warm-up Average: the plain average now runs for 128 updates instead of 32. Frozen at
    // 32 updates (256 rays) each surfel kept its own sampling error for hundreds of updates (the long mean only moves by
    // the history floor), which showed as soft surfel-sized mottling on flat walls a few seconds after arrival. Lighting
    // changes are still followed from update 32 by the catch-up term below.
    float blend = sharedAverage ? max(1.0f / (count + 1.0f), historyFloor) : (count < 128.0f ? 1.0f / (count + 1.0f) : 0.0f);
    // End of Code Modification - Surfel GI Warm-up Average
    float shortBlend = sharedAverage ? max(blend, 0.04f) : max(blend, 0.1f);
    float3 shortDifference = sample - light.shortMean.rgb;
    light.shortMean.rgb += shortDifference * shortBlend;
    float shortDeviation = SGLuminance(shortDifference);
    variance = max(lerp(variance, shortDeviation * shortDeviation, max(blend, shortBlend * 0.5f)), 1.0e-6f);
    sigma = sqrt(variance);
    float meanLuminance = SGLuminance(light.mean.rgb);
    shortLuminance = SGLuminance(light.shortMean.rgb);
    float relativeDifference = abs(meanLuminance - shortLuminance) / max(sigma, 1.0e-5f);
    inconsistency = lerp(inconsistency, relativeDifference, 0.08f);
    float targetDamping = clamp(0.5f * shortLuminance / max(sigma, 1.0e-5f), 1.0f / 32.0f, 1.0f);
    damping = lerp(damping, targetDamping, 0.1f);
    // The history floor applies after the noise damping: damping the floor too (down to 1/32 of it) gave noisy
    // surfels a time constant of thousands of updates, so the multi-bounce lighting kept creeping brighter for tens
    // of seconds and a view revisited after a walk came back visibly brighter.
    float catchUp = clamp(smoothstep(0.0f, 1.0f, relativeDifference * max(0.02f, inconsistency - 0.2f)) * damping, historyFloor, 1.0f);
    light.mean.rgb = lerp(light.mean.rgb, sample, max(blend, count >= 32.0f ? catchUp : 0.0f));
    // Shared-average variant: irradiance sharing (estimate prepared by the trace pass from last frame's neighbours).
    float4 neighbourhood = SGRayHits[entry * SG_MAX_RAYS + SG_SHARED_RECORD];
    if (sharedAverage && neighbourhood.a > 0.1f && all(isfinite(neighbourhood)))
    {
        light.mean.rgb = lerp(light.mean.rgb, neighbourhood.rgb, 0.04f);
        light.shortMean.rgb = lerp(light.shortMean.rgb, neighbourhood.rgb, 0.04f);
    }
    SGPackLightState(light, count + 1.0f, damping, variance, inconsistency);
    SGLightOutput[slot] = light;
}
// End of Code Modification - Surfel GI