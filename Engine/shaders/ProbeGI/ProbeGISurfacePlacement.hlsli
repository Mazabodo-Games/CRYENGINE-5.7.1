// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Probe Surface Placement: Reposition a grid slot toward a visible surface within its original cell.
Texture2D<float4> PGPlacementPosition : register(t10);
Texture2D<float4> PGPlacementNormal : register(t11);

uint PGFindSurfaceOffset(PGProbe probe)
{
    const float4 projected = mul(float4(probe.position, 1.0f), PGWorldToClip);
    if (projected.w <= 1.0e-4f)
        return 0u;

    const float2 uv = projected.xy / projected.w * float2(0.5f, -0.5f) + 0.5f;
    if (any(uv < 0.0f) || any(uv >= 1.0f))
        return 0u;

    const int2 dimensions = int2(PGOutputWidth, PGOutputHeight);
    const int2 center = int2(uv * float2(dimensions));
    // Code Modification - Probe Placement Footprint: Match the lookup spacing to the projected cell size.
    const float2 ndc = projected.xy / projected.w;
    const float2 screenFootprint =
        abs(PGWorldToClip[0].xy - ndc * PGWorldToClip[0].w) +
        abs(PGWorldToClip[1].xy - ndc * PGWorldToClip[1].w) +
        abs(PGWorldToClip[2].xy - ndc * PGWorldToClip[2].w);
    const float2 pixelFootprint = screenFootprint * (0.125f * probe.cellSize / projected.w) * float2(dimensions);
    const int2 pixelStride = int2(round(clamp(pixelFootprint, 4.0f, 48.0f)));
    // End of Code Modification - Probe Placement Footprint
    float bestDistance = 3.0f;
    float3 best = 0.0f;
    [unroll]
    for (int y = -1; y <= 1; ++y)
    {
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            const int2 pixel = clamp(center + int2(x, y) * pixelStride, int2(0, 0), dimensions - 1);
            const float4 surface = PGPlacementPosition.Load(int3(pixel, 0));
            if (surface.w <= 0.0f)
                continue;

            const float3 normal = PGSafeNormal(PGPlacementNormal.Load(int3(pixel, 0)).xyz);
            if (dot(probe.position - surface.xyz, normal) < -0.07f * probe.cellSize)
                continue;

            const float3 candidate = surface.xyz + normal * (0.12f * probe.cellSize);
            const float3 offset = (candidate - probe.position) / probe.cellSize;
            const float distance = dot(offset, offset);
            if (all(abs(offset) <= 0.40f) && distance > 0.0036f && distance < bestDistance)
            {
                best = offset;
                bestDistance = distance;
            }
        }
    }

    if (bestDistance == 3.0f)
        return 0u;

    const uint3 packed = (uint3)round((best + 0.5f) * 255.0f);
    return ((packed.x | (packed.y << 8u) | (packed.z << 16u)) << 2u) | 3u;
}
// End of Code Modification - Probe Surface Placement
