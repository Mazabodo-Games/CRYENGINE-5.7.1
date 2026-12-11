// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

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
// Code Modification - Screen Probe Directional Lighting: The direction follows the radiance through filter, history and gather.
Texture2D<float4> PGSurfaceDirection : register(t15);
RWTexture2D<float4> PGFilteredDirectionOutput : register(u4);

// Relative brightness of a probe for a receiver normal. The probe rays cover the hemisphere around the probe normal, so only the
// tangential part of the luminance direction is observable; with radiance a + b.w and cosine-distributed rays, b = 4 V_t and the
// cosine-weighted mean radiance around m is a + 2/3 b.m. The ratio is bounded because receivers far from the probe hemisphere extrapolate.
float PGProbeDirectionalScale(float4 direction, float3 probeNormal, float3 receiverNormal)
{
    if (direction.w <= 1.0e-5f)
        return 1.0f;
    const float3 tangential = direction.xyz - probeNormal * dot(direction.xyz, probeNormal);
    // The 8-ray direction is noisy; a narrow range keeps it from turning noise into sparkles (measured in the kitchen).
    return clamp(1.0f + (8.0f / 3.0f) * dot(tangential, receiverNormal) / direction.w, 0.6f, 1.6f);
}
// End of Code Modification - Screen Probe Directional Lighting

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
    const int2 centerPixel = PGScreenProbePixel(center, tilePixels, size); // Code Modification - Screen Probe Jitter
    const float4 receiver = PGWorldPosition.Load(int3(centerPixel, 0));
    const float3 rawNormal = PGWorldNormalAO.Load(int3(centerPixel, 0)).xyz;
    if (receiver.w <= 0.0f || !all(isfinite(receiver.xyz)) || dot(rawNormal, rawNormal) < 1.0e-8f ||
        (centralSample.a <= 0.0f && PGUsesScreenProbeLayout() && !PGUsesFreshScreenProbes())) // Code Modification - Screen Probe Filtering: Fresh probes may be filled by neighbors.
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
    const bool directional = (PGSurfaceFlags & 128u) != 0u; // Code Modification - Screen Probe Directional Lighting
    float4 direction = directional ? PGSurfaceDirection.Load(int3(center, 0)) * totalWeight : 0.0f; // Code Modification - Screen Probe Directional Lighting
    [loop] for (int y = -2; y <= 2; ++y)
    [loop] for (int x = -2; x <= 2; ++x)
    {
        const int2 offset = int2(x, y);
        const int2 tile = center + offset;
        if (all(offset == 0) || any(tile < 0) || any(tile >= tileSize)) continue;
        const float4 neighbor = PGSurfaceSamples.Load(int3(tile, 0));
        if (neighbor.a <= 0.0f) continue;
        const int2 tap = PGScreenProbePixel(tile, tilePixels, size); // Code Modification - Screen Probe Jitter
        const float3 neighborNormal = PGSafeNormal(PGWorldNormalAO.Load(int3(tap, 0)).xyz);
        const float3 delta = PGWorldPosition.Load(int3(tap, 0)).xyz - position;
        const float samePlane = saturate(1.0f - abs(dot(delta, normal)) / planeTolerance);
        const float aligned = smoothstep(0.94f, 0.995f, dot(normal, neighborNormal));
        const float proximity = saturate(1.0f - dot(delta, delta) / (0.35f * 0.35f));
        const float weight = neighbor.a * samePlane * aligned * proximity / (1.0f + 0.5f * dot(offset, offset));
        totalWeight += weight;
        radiance += weight * neighbor.rgb;
        if (directional) direction += weight * PGSurfaceDirection.Load(int3(tile, 0)); // Code Modification - Screen Probe Directional Lighting
    }
    // Code Modification - Surface Radiosity Reconstruction: Fade sparse support into the field until enough neighboring measurements agree.
    const float confidence = max(centralSample.a, saturate(totalWeight * 0.25f) * (PGUsesScreenProbeLayout() && !PGUsesFreshScreenProbes() ? 0.0f : 1.0f)); // Code Modification - Screen Probe Filtering
    PGFilteredSurfaceOutput[center] = float4(radiance / max(totalWeight, 1.0e-6f), confidence);
    if (directional) PGFilteredDirectionOutput[center] = direction / max(totalWeight, 1.0e-6f); // Code Modification - Screen Probe Directional Lighting
    // End of Code Modification - Surface Radiosity Reconstruction
}
// End of Code Modification - Surface Radiosity Filter

// Code Modification - Screen Probe Filtering: Accumulate filtered screen probes over time at the probe stage.
// Each probe is reprojected with the previous camera; history from a different surface is rejected by plane and
// normal tests, so disocclusions restart from the current estimate instead of ghosting.
Texture2D<float4> PGScreenProbeHistory : register(t13);
Texture2D<float4> PGScreenProbeHistoryGeometry : register(t14);
RWTexture2D<float4> PGScreenProbeHistoryOutput : register(u2);
RWTexture2D<float4> PGScreenProbeGeometryOutput : register(u3);
// Code Modification - Screen Probe Directional Lighting: Direction history uses the radiance reprojection weights.
Texture2D<float4> PGScreenProbeDirectionHistory : register(t16);
RWTexture2D<float4> PGScreenProbeDirectionOutput : register(u5);
// End of Code Modification - Screen Probe Directional Lighting

float PGPackScreenProbeNormal(float3 n)
{
    // Octahedral encoding offset by one keeps a valid normal distinct from the cleared value zero.
    n /= max(abs(n.x) + abs(n.y) + abs(n.z), 1.0e-6f);
    float2 e = n.z >= 0.0f ? n.xy : (1.0f - abs(n.yx)) * float2(n.x >= 0.0f ? 1.0f : -1.0f, n.y >= 0.0f ? 1.0f : -1.0f);
    const uint2 q = (uint2)round(saturate(e * 0.5f + 0.5f) * 65534.0f) + 1u;
    return asfloat((q.x << 16u) | q.y);
}

float3 PGUnpackScreenProbeNormal(float packed)
{
    const uint bits = asuint(packed);
    const float2 e = (float2(bits >> 16u, bits & 0xffffu) - 1.0f) / 65534.0f * 2.0f - 1.0f;
    float3 n = float3(e, 1.0f - abs(e.x) - abs(e.y));
    if (n.z < 0.0f)
        n.xy = (1.0f - abs(n.yx)) * float2(n.x >= 0.0f ? 1.0f : -1.0f, n.y >= 0.0f ? 1.0f : -1.0f);
    return PGSafeNormal(n);
}

[numthreads(8, 8, 1)]
void ScreenProbeTemporalCS(uint3 thread : SV_DispatchThreadID)
{
    const int2 size = int2(PGOutputWidth, PGOutputHeight);
    const int tilePixels = int(PGSurfaceTileSize());
    const int2 tileSize = (size + tilePixels - 1) / tilePixels;
    const int2 tile = int2(thread.xy);
    if (tile.x >= tileSize.x || tile.y >= tileSize.y * (PGUsesAdaptiveScreenProbes() ? 2 : 1)) return;
    const float4 current = PGSurfaceSamples.Load(int3(tile, 0));
    // Code Modification - Screen Probe Directional Lighting
    const bool directional = (PGSurfaceFlags & 128u) != 0u;
    const float4 currentDirection = directional ? PGSurfaceDirection.Load(int3(tile, 0)) : 0.0f;
    float4 directionSum = 0;
    if (directional) PGScreenProbeDirectionOutput[tile] = currentDirection;
    // End of Code Modification - Screen Probe Directional Lighting
    // Secondary probes move inside their tile every frame and are passed through unfiltered.
    if (tile.y >= tileSize.y)
    {
        PGScreenProbeHistoryOutput[tile] = current;
        PGScreenProbeGeometryOutput[tile] = 0;
        return;
    }
    const int2 centerPixel = PGScreenProbePixel(tile, tilePixels, size); // Code Modification - Screen Probe Jitter
    const float4 receiver = PGWorldPosition.Load(int3(centerPixel, 0));
    const float3 rawNormal = PGWorldNormalAO.Load(int3(centerPixel, 0)).xyz;
    if (receiver.w <= 0.0f || !all(isfinite(receiver.xyz)) || dot(rawNormal, rawNormal) < 1.0e-8f)
    {
        PGScreenProbeHistoryOutput[tile] = 0;
        PGScreenProbeGeometryOutput[tile] = 0;
        return;
    }
    const float3 position = receiver.xyz;
    const float3 normal = PGSafeNormal(rawNormal);
    const float4 previousClip = mul(float4(position, 1.0f), PGPreviousWorldToClip);
    float3 historySum = 0;
    float historyFrames = 0;
    float historyWeight = 0;
    // Code Modification - Screen Probe History Support: Bilinear weight of the in-bounds taps and of the taps on the same
    // surface. The distance falloff still shapes the blend between taps but no longer shortens the accumulated frame count.
    const bool surfaceSupport = (PGSurfaceFlags & 32768u) != 0u;
    float bilinearTotal = 0;
    float bilinearMatched = 0;
    // End of Code Modification - Screen Probe History Support
    if (PGScreenProbeHistoryValid != 0u && previousClip.w > 1.0e-5f)
    {
        const float2 previousUV = previousClip.xy / previousClip.w * float2(0.5f, -0.5f) + 0.5f;
        const float2 coordinate = previousUV * float2(size) / tilePixels - 0.5f;
        const float2 baseTile = floor(coordinate);
        const float2 fraction = coordinate - baseTile;
        const float tolerance = max(0.03f, length(PGCameraPosition - position) * 0.01f);
        [unroll]
        for (uint i = 0; i < 4u; ++i)
        {
            const int2 offset = int2(i & 1u, i >> 1u);
            const int2 previousTile = int2(baseTile) + offset;
            if (any(previousTile < 0) || any(previousTile >= tileSize)) continue;
            // Code Modification - Screen Probe History Support: Taps over sky or cleared history count as missing support.
            const float bilinear = (offset.x != 0 ? fraction.x : 1.0f - fraction.x) * (offset.y != 0 ? fraction.y : 1.0f - fraction.y);
            bilinearTotal += bilinear;
            // End of Code Modification - Screen Probe History Support
            const float4 geometry = PGScreenProbeHistoryGeometry.Load(int3(previousTile, 0));
            if (asuint(geometry.w) == 0u) continue;
            const float3 previousNormal = PGUnpackScreenProbeNormal(geometry.w);
            const float plane = saturate(1.0f - abs(dot(geometry.xyz - position, normal)) / tolerance);
            const float distance = saturate(1.0f - length(geometry.xyz - position) / (4.0f * tolerance));
            const float aligned = smoothstep(0.85f, 0.97f, dot(previousNormal, normal));
            const float weight = bilinear * plane * distance * aligned; // Code Modification - Screen Probe History Support
            if (weight <= 0.0f) continue;
            bilinearMatched += bilinear * plane * aligned; // Code Modification - Screen Probe History Support
            const float4 history = PGScreenProbeHistory.Load(int3(previousTile, 0));
            historySum += history.rgb * weight;
            if (directional) directionSum += PGScreenProbeDirectionHistory.Load(int3(previousTile, 0)) * weight; // Code Modification - Screen Probe Directional Lighting
            historyFrames += history.a * weight;
            historyWeight += weight;
        }
    }
    // Code Modification - Screen Probe Long History
    const bool longHistory = (PGSurfaceFlags & 131072u) != 0u;
    const float maximumFrames = clamp(PGScreenProbeTemporalFrames, 1.0f, longHistory ? 96.0f : 64.0f);
    // End of Code Modification - Screen Probe Long History
    float4 result = float4(current.rgb, current.a > 0.0f ? 1.0f : 0.0f);
    if (historyWeight > 0.05f)
    {
        float3 history = historySum / historyWeight;
        // Code Modification - Screen Probe Long History: With 96 frames a stale history would take seconds to fade, so it is clamped
        // to the box of this frame's 3x3 probes (mean +- 2 standard deviations, never narrower than 25% of the mean): noise stays
        // inside the box and keeps the long average, while a real lighting change falls outside it and is taken at once.
        [branch]
        if (longHistory)
        {
            float3 sum = 0.0f, sumSquares = 0.0f;
            float count = 0.0f;
            // Code Modification - Screen Probe History Clamp Plane: Only probes on this probe's surface may bound its history. Next to a
            // stair edge, baluster or baseboard most of the 3x3 tiles lie on another, usually darker face; their box pulled the edge
            // probe's history down tile by tile, which the gather then spread as stair-stepped dark blocks. With fewer than three
            // coplanar probes the count guard below skips the clamp, the same as Long History off.
            const float clampTolerance = max(0.03f, length(PGCameraPosition - position) * 0.01f);
            // End of Code Modification - Screen Probe History Clamp Plane
            [unroll] for (int ny = -1; ny <= 1; ++ny)
            [unroll] for (int nx = -1; nx <= 1; ++nx)
            {
                const int2 other = tile + int2(nx, ny);
                if (any(other < 0) || any(other >= tileSize)) continue;
                const float4 sample = PGSurfaceSamples.Load(int3(other, 0));
                if (sample.a <= 0.0f) continue;
                // Code Modification - Screen Probe History Clamp Plane
                const int2 otherPixel = PGScreenProbePixel(other, tilePixels, size);
                const float4 otherAnchor = PGWorldPosition.Load(int3(otherPixel, 0));
                if (otherAnchor.w <= 0.0f || abs(dot(otherAnchor.xyz - position, normal)) > clampTolerance ||
                    dot(PGSafeNormal(PGWorldNormalAO.Load(int3(otherPixel, 0)).xyz), normal) < 0.9f) continue;
                // End of Code Modification - Screen Probe History Clamp Plane
                sum += sample.rgb;
                sumSquares += sample.rgb * sample.rgb;
                count += 1.0f;
            }
            if (count >= 3.0f)
            {
                const float3 mean = sum / count;
                const float3 deviation = sqrt(max(sumSquares / count - mean * mean, 0.0f));
                const float3 extent = max(2.0f * deviation, 0.25f * mean);
                history = clamp(history, mean - extent, mean + extent);
            }
        }
        // End of Code Modification - Screen Probe Long History
        // Partial support counts as fewer accumulated frames so the probe recovers faster after disocclusion.
        // Code Modification - Screen Probe History Support: Support is the share of the in-bounds bilinear footprint that lies on
        // the same surface; with the original full weight, the distance falloff alone capped a still camera near 1 / (1 - weight).
        const float support = surfaceSupport ? saturate(bilinearMatched / max(bilinearTotal, 1.0e-4f)) : saturate(historyWeight);
        const float frames = min(historyFrames / historyWeight * support, maximumFrames);
        // End of Code Modification - Screen Probe History Support
        if (current.a > 0.0f)
        {
            const float nextFrames = min(frames + 1.0f, maximumFrames);
            result = float4(lerp(history, current.rgb, saturate(current.a) / nextFrames), nextFrames);
            if (directional) PGScreenProbeDirectionOutput[tile] = lerp(directionSum / historyWeight, currentDirection, saturate(current.a) / nextFrames); // Code Modification - Screen Probe Directional Lighting
        }
        else
        {
            result = float4(history, max(frames, 1.0f));
            if (directional) PGScreenProbeDirectionOutput[tile] = directionSum / historyWeight; // Code Modification - Screen Probe Directional Lighting
        }
    }
    PGScreenProbeHistoryOutput[tile] = result;
    PGScreenProbeGeometryOutput[tile] = float4(position, result.a > 0.0f ? PGPackScreenProbeNormal(normal) : 0.0f);
}
// End of Code Modification - Screen Probe Filtering

// Code Modification - Screen Probe A-Trous Filter: Edge-aware wavelet filter over the accumulated screen probes. Two passes with
// a 3x3 kernel at steps of 1 and 2 tiles cover a 7x7 tile footprint for the cost of 18 taps. Neighbours count only on the same
// plane and with the same normal, and their luminance is compared against the local spread of the probes (the standard deviation
// of the 3x3 neighbourhood), so noise is averaged while real lighting edges, which stand out from that spread, are kept.
void PGScreenProbeAtrous(int2 tile, int stepTiles)
{
    const int2 size = int2(PGOutputWidth, PGOutputHeight);
    const int tilePixels = int(PGSurfaceTileSize());
    const int2 tileSize = (size + tilePixels - 1) / tilePixels;
    if (tile.x >= tileSize.x || tile.y >= tileSize.y * (PGUsesAdaptiveScreenProbes() ? 2 : 1)) return;
    const float4 center = PGSurfaceSamples.Load(int3(tile, 0));
    // Secondary probes move every frame and have no neighbourhood of their own.
    if (tile.y >= tileSize.y || center.a <= 0.0f)
    {
        PGFilteredSurfaceOutput[tile] = center;
        return;
    }
    const int2 centerPixel = PGScreenProbePixel(tile, tilePixels, size);
    const float4 receiver = PGWorldPosition.Load(int3(centerPixel, 0));
    const float3 rawNormal = PGWorldNormalAO.Load(int3(centerPixel, 0)).xyz;
    if (receiver.w <= 0.0f || !all(isfinite(receiver.xyz)) || dot(rawNormal, rawNormal) < 1.0e-8f)
    {
        PGFilteredSurfaceOutput[tile] = center;
        return;
    }
    const float3 position = receiver.xyz;
    const float3 normal = PGSafeNormal(rawNormal);
    const float planeTolerance = max(0.03f, length(PGCameraPosition - position) * 0.01f) * float(stepTiles);
    const float3 lumaWeights = float3(0.2126f, 0.7152f, 0.0722f);

    // Local spread of the luminance: mean and variance of the valid 3x3 neighbours at this step.
    float sum = 0.0f, sumSquares = 0.0f, count = 0.0f;
    [unroll] for (int y = -1; y <= 1; ++y)
    [unroll] for (int x = -1; x <= 1; ++x)
    {
        const int2 other = tile + int2(x, y) * stepTiles;
        if (any(other < 0) || any(other >= tileSize)) continue;
        const float4 neighbor = PGSurfaceSamples.Load(int3(other, 0));
        if (neighbor.a <= 0.0f) continue;
        const float luma = dot(max(neighbor.rgb, 0.0f), lumaWeights);
        sum += luma; sumSquares += luma * luma; count += 1.0f;
    }
    const float mean = sum / max(count, 1.0f);
    const float deviation = sqrt(max(sumSquares / max(count, 1.0f) - mean * mean, 0.0f));
    const float centerLuma = dot(max(center.rgb, 0.0f), lumaWeights);
    const float lumaScale = 1.0f / (4.0f * deviation + 0.05f * mean + 1.0e-4f);

    float3 radiance = 0.0f;
    float totalWeight = 0.0f;
    [unroll] for (int ky = -1; ky <= 1; ++ky)
    [unroll] for (int kx = -1; kx <= 1; ++kx)
    {
        const int2 offset = int2(kx, ky);
        const int2 other = tile + offset * stepTiles;
        if (any(other < 0) || any(other >= tileSize)) continue;
        const float4 neighbor = PGSurfaceSamples.Load(int3(other, 0));
        if (neighbor.a <= 0.0f) continue;
        const int2 tap = PGScreenProbePixel(other, tilePixels, size);
        const float4 neighborPosition = PGWorldPosition.Load(int3(tap, 0));
        if (neighborPosition.w <= 0.0f) continue;
        const float3 neighborNormal = PGSafeNormal(PGWorldNormalAO.Load(int3(tap, 0)).xyz);
        const float plane = saturate(1.0f - abs(dot(neighborPosition.xyz - position, normal)) / planeTolerance);
        const float aligned = pow(saturate(dot(normal, neighborNormal)), 32.0f);
        const float luma = exp(-abs(dot(max(neighbor.rgb, 0.0f), lumaWeights) - centerLuma) * lumaScale);
        // B3-spline taps (3/8 centre, 1/4 sides) as in the usual a-trous kernel.
        const float kernel = (offset.x == 0 ? 0.375f : 0.25f) * (offset.y == 0 ? 0.375f : 0.25f);
        const float weight = all(offset == 0) ? kernel : kernel * plane * aligned * luma;
        radiance += neighbor.rgb * weight;
        totalWeight += weight;
    }
    PGFilteredSurfaceOutput[tile] = float4(radiance / max(totalWeight, 1.0e-6f), center.a);
}

[numthreads(8, 8, 1)]
void ScreenProbeAtrousFirstCS(uint3 thread : SV_DispatchThreadID) { PGScreenProbeAtrous(int2(thread.xy), 1); }

[numthreads(8, 8, 1)]
void ScreenProbeAtrousSecondCS(uint3 thread : SV_DispatchThreadID) { PGScreenProbeAtrous(int2(thread.xy), 2); }
// End of Code Modification - Screen Probe A-Trous Filter

// Code Modification - Surface Radiosity Coverage: Subpixel surface detail falls back smoothly to the world-space cache.
float PGSurfaceScreenCoverage(float3 position, float3 normal, uint2 size)
{
    // Code Modification - Surface Grazing Coverage: The projected grid is read bilinearly and spatially filtered, so it stays a
    // better estimate than the volumetric field even when one cell spans less than a gather tile on screen.
    if ((PGSurfaceFlags & 32u) != 0u)
        return 1.0f;
    // End of Code Modification - Surface Grazing Coverage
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
    const float pixelsPerAnchor = sqrt(smallest) * PGActiveSurfaceAnchorSpacing(); // Code Modification - Probe GI Surface Stability
    const float tilePixels = float(PGSurfaceTileSize()); // Code Modification - Screen Probe Gather
    return smoothstep(tilePixels * 0.5f, tilePixels, pixelsPerAnchor);
}
// End of Code Modification - Surface Radiosity Coverage

// Code Modification - Screen Probe Debug Views: One colour per pixel from the probe of its own tile (no interpolation, so
// each probe shows as a block). The host binds the stage being inspected to t9 and the ray statistics to t15.
float3 PGScreenProbeDebugColor(uint view, int2 pixel, float3 position, float3 n)
{
    const int2 size = int2(PGOutputWidth, PGOutputHeight);
    const int tilePixels = int(PGSurfaceTileSize());
    const int2 tileSize = (size + tilePixels - 1) / tilePixels;
    const int2 tile = min(pixel / tilePixels, tileSize - 1);
    const float4 probe = PGSurfaceSamples.Load(int3(tile, 0));
    float3 color = 0;
    [branch]
    if (view == PG_SCREEN_DEBUG_PLACEMENT)
    {
        // Grey surface, dark tile borders, green probe pixel; red where the tile has no probe this frame, magenta for the
        // adaptive second probe of a tile.
        const int2 tap = PGScreenProbePixel(tile, tilePixels, size);
        const int2 local = pixel - tile * tilePixels;
        color = 0.35f + 0.15f * abs(n);
        if (any(local == 0)) color *= 0.35f;
        if (PGWorldPosition.Load(int3(tap, 0)).w <= 0.0f || probe.a <= 0.0f) color = lerp(color, float3(1, 0, 0), 0.5f);
        if (all(abs(pixel - tap) <= 1)) color = float3(0, 1, 0);
        [branch]
        if (PGUsesAdaptiveScreenProbes())
        {
            const float4 secondary = PGSurfaceSamples.Load(int3(tile + int2(0, tileSize.y), 0));
            if (secondary.a > 0.0f)
            {
                const uint code = (uint)secondary.a - 1u;
                const int2 secondaryTap = min(tile * tilePixels + int2(code % uint(tilePixels), code / uint(tilePixels)), size - 1);
                if (all(abs(pixel - secondaryTap) <= 1)) color = float3(1, 0, 1);
            }
        }
    }
    else if (view == PG_SCREEN_DEBUG_RAW || view == PG_SCREEN_DEBUG_SPATIAL || view == PG_SCREEN_DEBUG_TEMPORAL)
        color = probe.a > 0.0f ? probe.rgb : float3(1, 0, 1);
    else if (view == PG_SCREEN_DEBUG_HISTORY)
        color = probe.a > 0.0f ? PGDebugHeatRamp(probe.a / max(PGScreenProbeTemporalFrames, 1.0f)).bgr : float3(1, 0, 0); // red = new
    else if (view == PG_SCREEN_DEBUG_NOISE)
    {
        // Spatial coefficient of variation of the raw probe luminance over the 3x3 probe neighbourhood: where single probes
        // disagree with their neighbours, the temporal pass has to hide the difference and flicker comes from.
        float sum = 0.0f, sumSquares = 0.0f, count = 0.0f;
        [unroll] for (int k = 0; k < 9; ++k)
        {
            const int2 neighbor = clamp(tile + int2(k % 3 - 1, k / 3 - 1), 0, tileSize - 1);
            const float4 tapSample = PGSurfaceSamples.Load(int3(neighbor, 0));
            if (tapSample.a <= 0.0f) continue;
            const float luma = dot(tapSample.rgb, float3(0.2126f, 0.7152f, 0.0722f));
            sum += luma; sumSquares += luma * luma; count += 1.0f;
        }
        const float mean = sum / max(count, 1.0f);
        const float deviation = sqrt(max(sumSquares / max(count, 1.0f) - mean * mean, 0.0f));
        color = PGDebugHeatRamp(deviation / max(mean, 1.0e-3f));
    }
    else
    {
        const float4 stats = PGSurfaceDirection.Load(int3(tile, 0));
        if (view == PG_SCREEN_DEBUG_HIT_TYPE)
            color = stats.rgb + stats.a; // Red screen-space hit, green BVH hit, blue miss, white world field beyond the near field.
        else if (view == PG_SCREEN_DEBUG_HIT_DISTANCE)
            color = stats.r < 0.0f ? float3(0, 0, 0) : PGDebugHeatRamp(stats.r / max(PGTraceDistance, 1.0e-3f));
        else
            color = PGDebugHeatRamp(stats.g / PG_DEBUG_COST_MAXIMUM); // PG_SCREEN_DEBUG_COST
    }
    return color;
}
// End of Code Modification - Screen Probe Debug Views

// Code Modification - Screen Probe Secondary Fill: Reads the primary (candidate 0) or the adaptive secondary probe (candidate 1)
// of a tile for the wide searches below. Behind balusters and railings the primary probe usually lands on the thin foreground
// part, while the stair surfaces behind it only carry a secondary probe; ignoring it left those surfaces on the dark field.
bool PGScreenProbeCandidate(int2 tile, uint candidate, int2 tileSize, int tilePixels, int2 size,
    out float3 anchorPosition, out float3 anchorNormal, out float4 radiance)
{
    anchorPosition = 0;
    anchorNormal = float3(0, 0, 1);
    radiance = PGSurfaceSamples.Load(int3(tile + int2(0, candidate != 0u ? tileSize.y : 0), 0));
    if (radiance.a <= 0.0f) return false;
    int2 tap;
    if (candidate == 0u)
        tap = PGScreenProbePixel(tile, tilePixels, size);
    else
    {
        const uint code = (uint)radiance.a - 1u;
        tap = min(tile * tilePixels + int2(code % uint(tilePixels), code / uint(tilePixels)), size - 1);
        radiance.a = 2.0f * frac(radiance.a);
    }
    const float4 anchor = PGWorldPosition.Load(int3(tap, 0));
    if (anchor.w <= 0.0f) return false;
    anchorPosition = anchor.xyz;
    anchorNormal = PGSafeNormal(PGWorldNormalAO.Load(int3(tap, 0)).xyz);
    return true;
}
// End of Code Modification - Screen Probe Secondary Fill

// Code Modification - Gather Profile Bound: Bit 29. The thin profile search below only changes a pixel when its luminance is
// under 60% of the weighted average of the probes in its 4x4 tile footprint. That average uses non-negative weights, so its
// luminance never exceeds the brightest probe of the footprint. This pass stores that maximum per base tile (offset by one,
// since the probe jitter can give base tile -1); the gather skips the search wherever the pixel already reaches 61% of it,
// where the search would leave the value unchanged. Tiles and candidates the search rejects only make the bound larger,
// which keeps it conservative.
Texture2D<float> PGProfileBound : register(t17);
RWTexture2D<float> PGProfileBoundOutput : register(u6);

[numthreads(8, 8, 1)]
void ScreenProbeProfileBoundCS(uint3 thread : SV_DispatchThreadID)
{
    const int tilePixels = int(PGSurfaceTileSize());
    const int2 tileSize = (int2(PGOutputWidth, PGOutputHeight) + tilePixels - 1) / tilePixels;
    if (any(int2(thread.xy) > tileSize)) return;
    const int2 baseTile = int2(thread.xy) - 1;
    const float3 lumaWeights = float3(0.2126f, 0.7152f, 0.0722f);
    float brightest = 0.0f;
    [unroll] for (int profileTile = 0; profileTile < 16; ++profileTile)
    {
        const int2 tile = baseTile + int2(profileTile & 3, profileTile >> 2) - 1;
        if (any(tile < 0) || any(tile >= tileSize)) continue;
        brightest = max(brightest, dot(PGSurfaceSamples.Load(int3(tile, 0)).rgb, lumaWeights));
        if (PGUsesAdaptiveScreenProbes())
            brightest = max(brightest, dot(PGSurfaceSamples.Load(int3(tile + int2(0, tileSize.y), 0)).rgb, lumaWeights));
    }
    PGProfileBoundOutput[thread.xy] = brightest;
}
// End of Code Modification - Gather Profile Bound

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
    // Code Modification - Screen Probe Debug Views
    [branch]
    if (PGScreenProbeDebugView() != 0u && PGSurfaceGather > 0.0f)
    {
        PGDiffuseOutput[pixel.xy] = float4(PGScreenProbeDebugColor(PGScreenProbeDebugView(), int2(pixel.xy), position.xyz, n), 1.0f);
        return;
    }
    // End of Code Modification - Screen Probe Debug Views
    // Code Modification - Frame Cost Reduction: With bit 27 and the grazing coverage rule (bit 32), the field lookup waits until
    // the surface result is known. Where the screen probes reach full blend the field weight is exactly zero, so the lookup of
    // up to eight probes per clipmap is skipped and the output is unchanged.
    const bool deferField = (PGSurfaceFlags & 134217728u) != 0u && (PGSurfaceFlags & 32u) != 0u && PGSurfaceGather > 0.0f;
    PGFieldSample fieldSample = (PGFieldSample)0;
    float3 diffuse = 0;
    bool fieldSampled = false;
    [branch]
    if (!deferField)
    {
    // End of Code Modification - Frame Cost Reduction
    fieldSample = PGSampleField(position.xyz, n,
        PGCameraPosition - position.xyz, true, true); // Code Modification - Probe Distance Transition
    // Code Modification - Probe Local Lighting Groups: Compose once after filtering each history independently.
    diffuse = (fieldSample.irradiance + fieldSample.localIrradiance + fieldSample.secondaryLocalIrradiance) * saturate(normalAO.w);
    // Code Modification - Frame Cost Reduction
    fieldSampled = true;
    }
    // End of Code Modification - Frame Cost Reduction
    // Code Modification - Probe Surface Gather: Reject samples across depth and normal discontinuities.
    [branch]
    if (PGSurfaceGather > 0.0f)
    {
        const int2 size = int2(PGOutputWidth, PGOutputHeight);
        const int tilePixels = int(PGSurfaceTileSize()); // Code Modification - Screen Probe Gather
        const int2 tileSize = (size + tilePixels - 1) / tilePixels;
        const float2 coordinate = (float2(pixel.xy) - float2(PGScreenProbeOffset(uint(tilePixels)))) / tilePixels; // Code Modification - Screen Probe Jitter: Bilinear weights follow the probe positions.
        const int2 baseTile = (int2)floor(coordinate);
        const float2 fractions = frac(coordinate);
        const float tolerance = max(0.025f, length(PGCameraPosition - position.xyz) * 0.003f);
        float3 sum = 0;
        float coverage = 0;
        // Code Modification - Screen Probe Crease Outlier: The tap values are kept so a dark outlier can be damped after the loop.
        float3 tapRadiance[4];
        float tapWeight[4];
        // End of Code Modification - Screen Probe Crease Outlier
        [unroll] for (int y = 0; y < 2; ++y)
        [unroll] for (int x = 0; x < 2; ++x)
        {
            const int2 tile = clamp(baseTile + int2(x, y), 0, tileSize - 1);
            const int2 tap = PGScreenProbePixel(tile, tilePixels, size); // Code Modification - Screen Probe Jitter
            const float4 anchor = PGWorldPosition.Load(int3(tap, 0));
            const float3 tapNormal = PGSafeNormal(PGWorldNormalAO.Load(int3(tap, 0)).xyz);
            const float3 offset = anchor.xyz - position.xyz;
            const float samePlane = saturate(1.0f - abs(dot(offset, n)) / tolerance);
            const float parallel = smoothstep(0.92f, 0.995f, dot(n, tapNormal));
            const float2 axis = float2(x ? fractions.x : 1.0f - fractions.x, y ? fractions.y : 1.0f - fractions.y);
            float4 traced = PGSurfaceSamples.Load(int3(tile, 0));
            // Code Modification - Screen Probe Support Weight: After the temporal pass and A-trous the alpha is an accumulated
            // frame count (up to 96 with Long History), not a 0..1 confidence. Used raw, a tap barely on the receiver's plane
            // outweighed a correct, freshly disoccluded tap and took over edge pixels; the wide ring already saturates it.
            const float tapConfidence = saturate(traced.a);
            float support = anchor.w > 0.0f ? samePlane * parallel * tapConfidence : 0.0f;
            // End of Code Modification - Screen Probe Support Weight
            // Code Modification - Screen Probe Directional Lighting: A probe can light a receiver with another orientation once its
            // direction is evaluated with the receiver normal; acceptance follows depth and a looser normal similarity.
            [branch]
            if ((PGSurfaceFlags & 128u) != 0u && anchor.w > 0.0f && traced.a > 0.0f && !PGUsesAdaptiveScreenProbes())
            {
                const float curvedTolerance = max(tolerance, 0.2f * length(offset));
                const float nearSurface = saturate(1.0f - abs(dot(offset, n)) / curvedTolerance);
                const float similar = smoothstep(0.5f, 0.9f, dot(n, tapNormal));
                support = max(support, nearSurface * similar * tapConfidence); // Code Modification - Screen Probe Support Weight
                traced.rgb *= PGProbeDirectionalScale(PGSurfaceDirection.Load(int3(tile, 0)), tapNormal, n);
            }
            // End of Code Modification - Screen Probe Directional Lighting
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
            // Code Modification - Screen Probe Crease Outlier
            tapRadiance[y * 2 + x] = traced.rgb;
            tapWeight[y * 2 + x] = max(weight, 0.0f);
            // End of Code Modification - Screen Probe Crease Outlier
        }
        // Code Modification - Screen Probe Crease Outlier: A probe whose anchor lands right in a concave crease (floor against the
        // baseboard, stair stringer against the treads) sees half its hemisphere blocked by the adjacent face a few centimetres
        // away and comes out much darker than its neighbours on the same plane. The bilinear weights then stretched that value
        // over a whole tile along the crease, which drew dashed dark lines that follow the probe grid. Among the accepted taps,
        // one far darker than the brightest is damped in proportion; uniform regions and real indirect shadow gradients, where
        // the taps stay within a factor of two, keep their weights.
        [branch]
        if ((PGSurfaceFlags & 64u) != 0u && coverage > 1.0e-4f)
        {
            float brightest = 0.0f;
            [unroll] for (int i = 0; i < 4; ++i)
                if (tapWeight[i] > 0.0f) brightest = max(brightest, dot(tapRadiance[i], float3(0.2126f, 0.7152f, 0.0722f)));
            if (brightest > 1.0e-6f)
            {
                sum = 0;
                coverage = 0;
                [unroll] for (int j = 0; j < 4; ++j)
                {
                    const float ratio = dot(tapRadiance[j], float3(0.2126f, 0.7152f, 0.0722f)) / brightest;
                    const float damped = tapWeight[j] * smoothstep(0.15f, 0.5f, ratio);
                    sum += tapRadiance[j] * damped;
                    coverage += damped;
                }
            }
        }
        // End of Code Modification - Screen Probe Crease Outlier
        // Code Modification - Screen Probe Thin Profile Outlier: Probes anchored on a moulding, rail or baseboard top only a few
        // centimetres deep sit in the crease against the wall and come out much darker than every surrounding probe facing the
        // same way; all four bilinear taps can be such probes, so the damping above has no brighter tap to compare with and the
        // profile showed as dotted dark lines, at any gather resolution and more so from a distance. The result is compared
        // with the probes of the 4x4 footprint that face within ~70 degrees at about the same depth (both probes of a tile with
        // adaptive probes) and, when far darker, pulled toward their average. Regions whose neighbours are dark as well, such as
        // window recesses and the space under the stairs, keep their value.
        // Code Modification - Gather Profile Bound: Skip the search where the tile bound proves the ratio stays at or above 0.6
        // (replace exactly 0); the 61% margin absorbs rounding in the average and in the ratio.
        bool profileSearch = true;
        [branch]
        if ((PGSurfaceFlags & 536870912u) != 0u && coverage > 1.0e-4f)
        {
            const float bound = PGProfileBound.Load(int3(clamp(baseTile + 1, 0, tileSize), 0));
            profileSearch = !(dot(sum / coverage, float3(0.2126f, 0.7152f, 0.0722f)) >= 0.61f * max(bound, 1.0e-6f));
        }
        // End of Code Modification - Gather Profile Bound
        [branch]
        if ((PGSurfaceFlags & 64u) != 0u && coverage > 1.0e-4f && profileSearch) // Code Modification - Gather Profile Bound
        {
            float3 profileSum = 0;
            float profileWeight = 0;
            [loop] for (int profileTile = 0; profileTile < 16; ++profileTile)
            {
                const int2 profileOffset = int2(profileTile & 3, profileTile >> 2) - 1;
                const int2 tile = baseTile + profileOffset;
                if (any(tile < 0) || any(tile >= tileSize)) continue;
                [loop] for (uint candidate = 0u; candidate < (PGUsesAdaptiveScreenProbes() ? 2u : 1u); ++candidate)
                {
                    float3 anchorPosition, tapNormal;
                    float4 traced;
                    if (!PGScreenProbeCandidate(tile, candidate, tileSize, tilePixels, size, anchorPosition, tapNormal, traced)) continue;
                    const float3 offset = anchorPosition - position.xyz;
                    const float looseTolerance = max(3.0f * tolerance, 0.4f * length(offset));
                    const float nearPlane = saturate(1.0f - abs(dot(offset, n)) / looseTolerance);
                    const float facing = smoothstep(0.35f, 0.9f, dot(n, tapNormal));
                    const float2 distanceInTiles = abs(float2(profileOffset) - fractions);
                    const float tent = saturate(1.0f - 0.5f * distanceInTiles.x) * saturate(1.0f - 0.5f * distanceInTiles.y);
                    const float weight = nearPlane * facing * saturate(traced.a) * tent;
                    profileSum += traced.rgb * weight;
                    profileWeight += weight;
                }
            }
            if (profileWeight > 1.0e-4f)
            {
                const float3 lumaWeights = float3(0.2126f, 0.7152f, 0.0722f);
                const float3 profileAverage = profileSum / profileWeight;
                const float3 current = sum / coverage;
                const float ratio = dot(current, lumaWeights) / max(dot(profileAverage, lumaWeights), 1.0e-6f);
                // Below 60% of the surrounding level the value is treated as a crease outlier, fully replaced below 30%.
                const float replace = 1.0f - smoothstep(0.3f, 0.6f, ratio);
                sum = lerp(current, profileAverage, replace) * coverage;
            }
        }
        // End of Code Modification - Screen Probe Thin Profile Outlier
        // Code Modification - Surface Wide Upsample: Receivers smaller than a tile, or curved ones, are often rejected by all four
        // nearest taps. Search the surrounding ring with a curvature-tolerant plane test and normal weight before falling back.
        [branch]
        if ((PGSurfaceFlags & 64u) != 0u && coverage < 0.5f)
        {
            // Code Modification - Screen Probe Edge Fill: Next to a depth or normal edge the nearest four tiles can lie on the other
            // face, which left a band up to one tile wide on the coarse field that stepped along the tile grid. The ring weight did
            // not reach zero at the footprint border and skipped the inner taps, so it also jumped when the base tile changed. All 16
            // tiles are now weighted with a tent of radius two tiles (zero on the border, sum 4 when fully supported) and handed over
            // from the bilinear result as that loses support; at coverage 0.5 the bilinear result is kept unchanged.
            float3 wideSum = 0;
            float wideCoverage = 0;
            [loop] for (int ring = 0; ring < 16; ++ring)
            {
                const int2 ringOffset = int2(ring & 3, ring >> 2) - 1;
                const int2 tile = baseTile + ringOffset;
                if (any(tile < 0) || any(tile >= tileSize)) continue;
                // Code Modification - Screen Probe Secondary Fill: Both probes of the tile are candidates.
                [loop] for (uint candidate = 0u; candidate < (PGUsesAdaptiveScreenProbes() ? 2u : 1u); ++candidate)
                {
                float3 anchorPosition, tapNormal;
                float4 traced;
                if (!PGScreenProbeCandidate(tile, candidate, tileSize, tilePixels, size, anchorPosition, tapNormal, traced)) continue;
                const float3 offset = anchorPosition - position.xyz;
                // End of Code Modification - Screen Probe Secondary Fill
                const float curvedTolerance = max(tolerance, 0.2f * length(offset));
                const float samePlane = saturate(1.0f - abs(dot(offset, n)) / curvedTolerance);
                const float similar = smoothstep(0.8f, 0.98f, dot(n, tapNormal));
                const float2 distanceInTiles = abs(float2(ringOffset) - fractions);
                const float tent = saturate(1.0f - 0.5f * distanceInTiles.x) * saturate(1.0f - 0.5f * distanceInTiles.y);
                const float weight = samePlane * similar * saturate(traced.a) * tent;
                wideSum += traced.rgb * weight;
                wideCoverage += weight;
                } // Code Modification - Screen Probe Secondary Fill: end of the candidate loop
            }
            // Code Modification - Screen Probe Curved Fill: Balusters, rails and moulding profiles turn their normal within a few
            // pixels, so no tile of the 4x4 footprint matches them above and they fell back to the coarse field, which is dark in
            // these corners and drew dotted lines. Only when that search found nothing, nearby probes facing within ~70 degrees
            // light the pixel, weighted by facing, with a looser plane test; a probe facing away still never contributes.
            [branch]
            if (wideCoverage < 0.05f)
            {
                float3 curvedSum = 0;
                float curvedCoverage = 0;
                [loop] for (int curvedRing = 0; curvedRing < 16; ++curvedRing)
                {
                    const int2 ringOffset = int2(curvedRing & 3, curvedRing >> 2) - 1;
                    const int2 tile = baseTile + ringOffset;
                    if (any(tile < 0) || any(tile >= tileSize)) continue;
                    // Code Modification - Screen Probe Secondary Fill
                    [loop] for (uint candidate = 0u; candidate < (PGUsesAdaptiveScreenProbes() ? 2u : 1u); ++candidate)
                    {
                    float3 anchorPosition, tapNormal;
                    float4 traced;
                    if (!PGScreenProbeCandidate(tile, candidate, tileSize, tilePixels, size, anchorPosition, tapNormal, traced)) continue;
                    const float3 offset = anchorPosition - position.xyz;
                    // End of Code Modification - Screen Probe Secondary Fill
                    const float looseTolerance = max(3.0f * tolerance, 0.4f * length(offset));
                    const float nearPlane = saturate(1.0f - abs(dot(offset, n)) / looseTolerance);
                    const float facing = smoothstep(0.35f, 0.9f, dot(n, tapNormal));
                    const float2 distanceInTiles = abs(float2(ringOffset) - fractions);
                    const float tent = saturate(1.0f - 0.5f * distanceInTiles.x) * saturate(1.0f - 0.5f * distanceInTiles.y);
                    const float weight = nearPlane * facing * saturate(traced.a) * tent;
                    curvedSum += traced.rgb * weight;
                    curvedCoverage += weight;
                    } // Code Modification - Screen Probe Secondary Fill: end of the candidate loop
                }
                if (curvedCoverage > 1.0e-4f)
                {
                    wideSum = curvedSum;
                    wideCoverage = curvedCoverage;
                }
            }
            // End of Code Modification - Screen Probe Curved Fill
            // Code Modification - Screen Probe Far Fill: Seen through balusters, a riser or tread can be covered by foreground
            // probes across the whole 4x4 footprint, so even the searches above found nothing and it kept the dark coarse field
            // as a black band that a full resolution gather does not show. Those pixels look up to four tiles away for probes
            // facing the same way at about the same depth, weighted by distance, before falling back to the field.
            [branch]
            if (wideCoverage < 0.05f)
            {
                float3 farSum = 0;
                float farCoverage = 0;
                [loop] for (int farTile = 0; farTile < 64; ++farTile)
                {
                    const int2 farOffset = int2(farTile & 7, farTile >> 3) - 3;
                    const int2 tile = baseTile + farOffset;
                    if (any(tile < 0) || any(tile >= tileSize)) continue;
                    [loop] for (uint candidate = 0u; candidate < (PGUsesAdaptiveScreenProbes() ? 2u : 1u); ++candidate)
                    {
                        float3 anchorPosition, tapNormal;
                        float4 traced;
                        if (!PGScreenProbeCandidate(tile, candidate, tileSize, tilePixels, size, anchorPosition, tapNormal, traced)) continue;
                        const float3 offset = anchorPosition - position.xyz;
                        const float farTolerance = max(4.0f * tolerance, 0.5f * length(offset));
                        const float nearPlane = saturate(1.0f - abs(dot(offset, n)) / farTolerance);
                        const float facing = smoothstep(0.35f, 0.9f, dot(n, tapNormal));
                        const float2 distanceInTiles = float2(farOffset) - fractions;
                        const float weight = nearPlane * facing * saturate(traced.a) / (1.0f + dot(distanceInTiles, distanceInTiles));
                        farSum += traced.rgb * weight;
                        farCoverage += weight;
                    }
                }
                if (farCoverage > 1.0e-4f)
                {
                    // A single matching probe two tiles away weighs about 0.2; that already counts as full support.
                    wideCoverage = saturate(farCoverage * 5.0f);
                    wideSum = farSum / farCoverage * wideCoverage;
                }
            }
            // End of Code Modification - Screen Probe Far Fill
            const float handOver = saturate(coverage * 2.0f);
            const float3 nearValue = coverage > 1.0e-6f ? sum / coverage : 0.0f;
            const float3 wideValue = wideCoverage > 1.0e-6f ? wideSum / wideCoverage : nearValue;
            // Code Modification - Screen Probe Curved Fill: One matching tile of the 16 gives a tent weight near 0.5-1; scaled by a
            // quarter it stayed below the field's share and the dark field still drew the edge, so partial support counts fully.
            const float mergedCoverage = lerp(saturate(wideCoverage), coverage, handOver);
            // End of Code Modification - Screen Probe Curved Fill
            sum = lerp(wideValue, nearValue, handOver) * mergedCoverage;
            coverage = mergedCoverage;
            // End of Code Modification - Screen Probe Edge Fill
        }
        // End of Code Modification - Surface Wide Upsample
        // Code Modification - Frame Cost Reduction: Full blend gives the field zero weight: (field * 0 + surface * 1) / 1.
        [branch]
        if (deferField && coverage > 1.0e-4f && smoothstep(0.0f, 0.25f, coverage) * PGSurfaceGather >= 1.0f)
        {
            diffuse = sum / coverage * saturate(normalAO.w);
            fieldSample.confidence = 1.0f;
            fieldSampled = true;
            coverage = 0.0f; // The composition below is already done.
        }
        [branch]
        if (!fieldSampled)
        {
            fieldSample = PGSampleField(position.xyz, n, PGCameraPosition - position.xyz, true, true);
            diffuse = (fieldSample.irradiance + fieldSample.localIrradiance + fieldSample.secondaryLocalIrradiance) * saturate(normalAO.w);
            fieldSampled = true;
        }
        // End of Code Modification - Frame Cost Reduction
        if (coverage > 1.0e-4f)
        {
            // Code Modification - Surface Radiosity Coverage: Retain available surface lighting while the field warms up.
            const float detail = PGSurfaceScreenCoverage(position.xyz, n, uint2(size));
            float blend = saturate(coverage) * PGSurfaceGather * lerp(1.0f, detail, fieldSample.confidence);
            // Code Modification - Surface Grazing Coverage: Next to a plane edge some tile taps belong to the other face and are
            // rejected; the accepted taps are already normalized, so partial support must not mix the coarser field back in.
            if ((PGSurfaceFlags & 32u) != 0u)
                blend = smoothstep(0.0f, 0.25f, coverage) * PGSurfaceGather;
            // End of Code Modification - Surface Grazing Coverage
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
