#define PROBE_GI_FADE_NEW_PROBES 1 // Code Modification - Probe Publication Fade: Keep feedback and reflection sampling independent.
#include "ProbeGIShared.hlsli"

Texture2D<float4> PGWorldPosition : register(t10);
Texture2D<float4> PGWorldNormalAO : register(t11);
Texture2D<float4> PGDiffuseAlbedo : register(t12);
// Code Modification - Probe Surface Gather: The sparse trace and resolve use the same input pixels.
Texture2D<float4> PGSurfaceSamples : register(t9);
// End of Code Modification - Probe Surface Gather
RWTexture2D<float4> PGDiffuseOutput : register(u0);

// Code Modification - Surface Radiosity Filter: Smooth sparse surface measurements before the full gather.
RWTexture2D<float4> PGFilteredSurfaceOutput : register(u1);

[numthreads(8, 8, 1)]
void FilterSurfaceSamplesCS(uint3 thread : SV_DispatchThreadID)
{
    const int2 size = int2(PGOutputWidth, PGOutputHeight);
    const int tilePixels = int(PGSurfaceTileSize()); // Code Modification - Screen Probe Gather
    const int2 tileSize = (size + tilePixels - 1) / tilePixels;
    const int2 center = int2(thread.xy);
    // Code Modification - Adaptive Screen Probes: Secondary probes are isolated from the uniform tile filter.
    if (center.x >= tileSize.x || center.y >= tileSize.y * (PGUsesAdaptiveScreenProbes() ? 2 : 1)) return;
    if (center.y >= tileSize.y)
    {
        PGFilteredSurfaceOutput[center] = PGSurfaceSamples.Load(int3(center, 0));
        return;
    }
    // End of Code Modification - Adaptive Screen Probes
    const float4 centralSample = PGSurfaceSamples.Load(int3(center, 0));
    // Code Modification - Surface Radiosity Reconstruction: A visible receiver can borrow coplanar support while its anchor warms up.
    const int2 centerPixel = min(center * tilePixels + tilePixels / 2, size - 1);
    const float4 receiver = PGWorldPosition.Load(int3(centerPixel, 0));
    const float3 rawNormal = PGWorldNormalAO.Load(int3(centerPixel, 0)).xyz;
    if (receiver.w <= 0.0f || !all(isfinite(receiver.xyz)) || dot(rawNormal, rawNormal) < 1.0e-8f ||
        (centralSample.a <= 0.0f && PGUsesScreenProbeLayout()))
    {
        PGFilteredSurfaceOutput[center] = 0;
        return;
    }

    const float3 position = receiver.xyz;
    const float3 normal = PGSafeNormal(rawNormal);
    // End of Code Modification - Surface Radiosity Reconstruction
    const float planeTolerance = max(0.015f, length(PGCameraPosition - position) * 0.002f);
    float totalWeight = centralSample.a;
    float3 radiance = centralSample.rgb * totalWeight;
    [loop] for (int y = -2; y <= 2; ++y)
    [loop] for (int x = -2; x <= 2; ++x)
    {
        const int2 offset = int2(x, y);
        const int2 tile = center + offset;
        if (all(offset == 0) || any(tile < 0) || any(tile >= tileSize)) continue;
        const float4 neighbor = PGSurfaceSamples.Load(int3(tile, 0));
        if (neighbor.a <= 0.0f) continue;
        const int2 tap = min(tile * tilePixels + tilePixels / 2, size - 1);
        const float3 neighborNormal = PGSafeNormal(PGWorldNormalAO.Load(int3(tap, 0)).xyz);
        const float3 delta = PGWorldPosition.Load(int3(tap, 0)).xyz - position;
        const float samePlane = saturate(1.0f - abs(dot(delta, normal)) / planeTolerance);
        const float aligned = smoothstep(0.94f, 0.995f, dot(normal, neighborNormal));
        const float proximity = saturate(1.0f - dot(delta, delta) / (0.35f * 0.35f));
        const float weight = neighbor.a * samePlane * aligned * proximity / (1.0f + 0.5f * dot(offset, offset));
        totalWeight += weight;
        radiance += weight * neighbor.rgb;
    }
    // Code Modification - Surface Radiosity Reconstruction: Fade sparse support into the field until enough neighboring measurements agree.
    const float confidence = max(centralSample.a, saturate(totalWeight * 0.25f) * (PGUsesScreenProbeLayout() ? 0.0f : 1.0f));
    PGFilteredSurfaceOutput[center] = float4(radiance / max(totalWeight, 1.0e-6f), confidence);
    // End of Code Modification - Surface Radiosity Reconstruction
}
// End of Code Modification - Surface Radiosity Filter

// Code Modification - Surface Radiosity Coverage: Subpixel surface detail falls back smoothly to the world-space cache.
float PGSurfaceScreenCoverage(float3 position, float3 normal, uint2 size)
{
    const float4 clip = mul(float4(position, 1.0f), PGWorldToClip);
    if (clip.w <= 1.0e-5f) return 1.0f;
    const float2 ndc = clip.xy / clip.w;
    const float3 dw = float3(PGWorldToClip[0].w, PGWorldToClip[1].w, PGWorldToClip[2].w);
    float3 dx = float3(PGWorldToClip[0].x, PGWorldToClip[1].x, PGWorldToClip[2].x) - ndc.x * dw;
    float3 dy = float3(PGWorldToClip[0].y, PGWorldToClip[1].y, PGWorldToClip[2].y) - ndc.y * dw;
    dx = (dx - normal * dot(dx, normal)) * (0.5f * size.x / clip.w);
    dy = (dy - normal * dot(dy, normal)) * (0.5f * size.y / clip.w);

    // The smaller singular value is the most compressed local surface direction.
    const float a = dot(dx, dx), b = dot(dx, dy), c = dot(dy, dy);
    const float largest = 0.5f * (a + c + sqrt((a - c) * (a - c) + 4.0f * b * b));
    const float smallest = max(a * c - b * b, 0.0f) / max(largest, 1.0e-6f);
    const float pixelsPerAnchor = sqrt(smallest) * PGSurfaceAnchorSpacing;
    const float tilePixels = float(PGSurfaceTileSize()); // Code Modification - Screen Probe Gather
    return smoothstep(tilePixels * 0.5f, tilePixels, pixelsPerAnchor);
}
// End of Code Modification - Surface Radiosity Coverage

[numthreads(8, 8, 1)]
void GatherProbesCS(uint3 pixel : SV_DispatchThreadID)
{
    if (pixel.x >= PGOutputWidth || pixel.y >= PGOutputHeight) return;
    float4 position = PGWorldPosition.Load(int3(pixel.xy, 0));
    float4 normalAO = PGWorldNormalAO.Load(int3(pixel.xy, 0));
    if (position.w <= 0 || !all(isfinite(position.xyz)) || dot(normalAO.xyz, normalAO.xyz) < 1.0e-8f)
    {
        PGDiffuseOutput[pixel.xy] = 0;
        return;
    }
    const float3 n = PGSafeNormal(normalAO.xyz);
    PGFieldSample fieldSample = PGSampleField(position.xyz, n,
        PGCameraPosition - position.xyz, true, true); // Code Modification - Probe Distance Transition
    // Code Modification - Probe Local Lighting Groups: Compose once after filtering each history independently.
    float3 diffuse = (fieldSample.irradiance + fieldSample.localIrradiance + fieldSample.secondaryLocalIrradiance) * saturate(normalAO.w);
    // Code Modification - Probe Surface Gather: Reject samples across depth and normal discontinuities.
    [branch]
    if (PGSurfaceGather > 0.0f)
    {
        const int2 size = int2(PGOutputWidth, PGOutputHeight);
        const int tilePixels = int(PGSurfaceTileSize()); // Code Modification - Screen Probe Gather
        const int2 tileSize = (size + tilePixels - 1) / tilePixels;
        const float2 coordinate = (float2(pixel.xy) - tilePixels * 0.5f) / tilePixels;
        const int2 baseTile = (int2)floor(coordinate);
        const float2 fractions = frac(coordinate);
        const float tolerance = max(0.025f, length(PGCameraPosition - position.xyz) * 0.003f);
        float3 sum = 0;
        float coverage = 0;
        [unroll] for (int y = 0; y < 2; ++y)
        [unroll] for (int x = 0; x < 2; ++x)
        {
            const int2 tile = clamp(baseTile + int2(x, y), 0, tileSize - 1);
            const int2 tap = min(tile * tilePixels + tilePixels / 2, size - 1);
            const float4 anchor = PGWorldPosition.Load(int3(tap, 0));
            const float3 tapNormal = PGSafeNormal(PGWorldNormalAO.Load(int3(tap, 0)).xyz);
            const float3 offset = anchor.xyz - position.xyz;
            const float samePlane = saturate(1.0f - abs(dot(offset, n)) / tolerance);
            const float parallel = smoothstep(0.92f, 0.995f, dot(n, tapNormal));
            const float2 axis = float2(x ? fractions.x : 1.0f - fractions.x, y ? fractions.y : 1.0f - fractions.y);
            float4 traced = PGSurfaceSamples.Load(int3(tile, 0));
            float support = anchor.w > 0.0f ? samePlane * parallel * traced.a : 0.0f;
            // Code Modification - Adaptive Screen Probes: Select the best receiver match without double counting a tile.
            [branch]
            if (PGUsesAdaptiveScreenProbes())
            {
                const float4 secondary = PGSurfaceSamples.Load(int3(tile + int2(0, tileSize.y), 0));
                if (secondary.a > 0.0f)
                {
                    const uint code = (uint)secondary.a - 1u;
                    const int2 subpixel = int2(code % uint(tilePixels), code / uint(tilePixels));
                    const int2 secondaryTap = min(tile * tilePixels + subpixel, size - 1);
                    const float3 secondaryPosition = PGWorldPosition.Load(int3(secondaryTap, 0)).xyz;
                    const float3 secondaryNormal = PGSafeNormal(PGWorldNormalAO.Load(int3(secondaryTap, 0)).xyz);
                    const float secondaryPlane = saturate(1.0f - abs(dot(secondaryPosition - position.xyz, n)) / tolerance);
                    const float secondaryParallel = smoothstep(0.92f, 0.995f, dot(n, secondaryNormal));
                    const float secondarySupport = secondaryPlane * secondaryParallel * (2.0f * frac(secondary.a));
                    if (secondarySupport > support)
                    {
                        traced = secondary;
                        support = secondarySupport;
                    }
                }
            }
            // End of Code Modification - Adaptive Screen Probes
            const float weight = axis.x * axis.y * support;
            if (weight > 0.0f)
                sum += traced.rgb * weight;
            coverage += weight;
        }
        if (coverage > 1.0e-4f)
        {
            // Code Modification - Surface Radiosity Coverage: Retain available surface lighting while the field warms up.
            const float detail = PGSurfaceScreenCoverage(position.xyz, n, uint2(size));
            const float blend = saturate(coverage) * PGSurfaceGather * lerp(1.0f, detail, fieldSample.confidence);
            // End of Code Modification - Surface Radiosity Coverage
            // Code Modification - Surface Radiosity Composition: Preserve each source's covered energy before normalizing for the resolve.
            const float fieldWeight = fieldSample.confidence * (1.0f - blend);
            const float combinedWeight = fieldWeight + blend;
            const float3 surfaceDiffuse = sum / coverage * saturate(normalAO.w);
            diffuse = (diffuse * fieldWeight + surfaceDiffuse * blend) / max(combinedWeight, 1.0e-6f);
            fieldSample.confidence = combinedWeight;
            // End of Code Modification - Surface Radiosity Composition
        }
    }
    // End of Code Modification - Probe Surface Gather
    if (PGApplyAlbedo != 0) diffuse *= saturate(PGDiffuseAlbedo.Load(int3(pixel.xy, 0)).rgb);
    PGDiffuseOutput[pixel.xy] = float4(diffuse * max(PGPreExposure, 0), fieldSample.confidence);
}
