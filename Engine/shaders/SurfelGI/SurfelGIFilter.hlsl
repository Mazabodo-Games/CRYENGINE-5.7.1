// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Surfel GI: Edge-aware a-trous cleanup of the gather before the depth-aware upsample, as in
// the reference surfel GI denoiser: B3-spline 5x5 taps spread by the pass step (1, 2, 4 over three passes), normal
// weight pow 32 and a plane-distance weight of 5% of the view distance, no luminance term. It has no temporal
// state, so a still camera keeps a still image; it removes the residual unevenness between overlapping surfels.
#include "SurfelGIShared.hlsli"

Texture2D<float4> SGWorldPosition : register(t6);
Texture2D<float4> SGWorldNormal : register(t7);
Texture2D<float4> SGGather : register(t9);
RWTexture2D<float4> SGFilteredOutput : register(u0);

[numthreads(8, 8, 1)]
void FilterSurfelsCS(uint3 pixel : SV_DispatchThreadID)
{
    if (pixel.x >= SGWidth || pixel.y >= SGHeight)
        return;
    float4 center = SGGather.Load(int3(pixel.xy, 0));
    float4 position = SGWorldPosition.Load(int3(pixel.xy, 0));
    if (SGFilterStrength <= 0.0f || position.w <= 0.0f || center.a <= 0.0f || !all(isfinite(center)))
    {
        SGFilteredOutput[pixel.xy] = all(isfinite(center)) ? center : float4(0, 0, 0, 0);
        return;
    }
    static const float kernel[5] = { 1.0f / 16.0f, 1.0f / 4.0f, 3.0f / 8.0f, 1.0f / 4.0f, 1.0f / 16.0f };
    float3 normal = SGSafeNormal(SGWorldNormal.Load(int3(pixel.xy, 0)).xyz);
    float depthTolerance = max(0.05f * length(position.xyz - SGCamera), 0.01f);
    int step = int(max(SGFilterStep, 1u));
    int2 size = int2(SGWidth, SGHeight);
    float3 sum = 0;
    float weightSum = 0;
    float alphaSum = 0;
    float alphaWeight = 0;
    [unroll] for (int y = -2; y <= 2; ++y)
    [unroll] for (int x = -2; x <= 2; ++x)
    {
        int2 tap = int2(pixel.xy) + int2(x, y) * step;
        if (any(tap < 0) || any(tap >= size))
            continue;
        float4 tapPosition = SGWorldPosition.Load(int3(tap, 0));
        float4 tapLight = SGGather.Load(int3(tap, 0));
        if (tapPosition.w <= 0.0f || tapLight.a <= 0.0f || !all(isfinite(tapLight)))
            continue;
        float3 tapNormal = SGSafeNormal(SGWorldNormal.Load(int3(tap, 0)).xyz);
        float facing = saturate(dot(normal, tapNormal));
        facing *= facing; facing *= facing; facing *= facing; facing *= facing; facing *= facing; // pow 32
        float plane = exp(-abs(dot(tapPosition.xyz - position.xyz, normal)) / depthTolerance);
        float spatial = kernel[x + 2] * kernel[y + 2];
        float weight = spatial * ((x == 0 && y == 0) ? 1.0f : facing * plane * SGFilterStrength);
        sum += tapLight.rgb * (weight * tapLight.a);
        weightSum += weight * tapLight.a;
        alphaSum += tapLight.a * weight;
        alphaWeight += weight;
    }
    float4 filtered = float4(sum / max(weightSum, 1.0e-6f), alphaSum / max(alphaWeight, 1.0e-6f));
    SGFilteredOutput[pixel.xy] = all(isfinite(filtered)) ? filtered : float4(0, 0, 0, 0);
}
// End of Code Modification - Surfel GI