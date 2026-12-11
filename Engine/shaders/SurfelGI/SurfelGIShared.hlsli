// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Surfel GI: Shared layout of the persistent surfel cache (diffuse GI integration mode 5).
// Structure follows the published surfel GI organization (persistent surfels in camera-centred grid cells, ray
// traced irradiance per surfel, per-pixel gather). The code is a new implementation for the engine's triangle
// scene and native compute backend; no source was copied.
//
// Radiance convention matches Probe GI: a surfel stores the cosine-weighted mean incident radiance, which is
// irradiance / pi. The gather output is therefore interchangeable with GatherProbesCS for ProbeGICompose.
#ifndef SURFEL_GI_SHARED_HLSLI
#define SURFEL_GI_SHARED_HLSLI

#define SG_PI 3.14159265358979f

// Grid: SGCascadeCount camera-centred cascades of SG_GRID_RES^3 cells; cascade c has cell size SGCellSize0 * 2^c.
#define SG_GRID_RES 32u
#define SG_CELLS_PER_CASCADE (SG_GRID_RES * SG_GRID_RES * SG_GRID_RES)
#define SG_MAX_CASCADES 8u
#define SG_SCAN_GROUP 1024u

// Counter slots in SGCounters.
#define SG_COUNTER_FREE 0u
#define SG_COUNTER_ALIVE 1u
#define SG_COUNTER_UPDATES 2u
#define SG_COUNTER_REFS 3u
#define SG_COUNTER_PREVIOUS_ALIVE 4u
#define SG_COUNTER_SPAWNED 5u
#define SG_COUNTER_RECYCLED 6u
#define SG_COUNTER_DROPPED_REFS 7u
#define SG_COUNTER_COUNT 8u

#define SG_SURFEL_ALIVE 1u // Bit 0 of SGSurfel::flags; bits 16-31 hold the spawn radius as a half float.

// Flags in SGFlags.
#define SG_FLAG_EMISSION_MAPS 1u
#define SG_FLAG_MULTI_BOUNCE 2u
#define SG_FLAG_RESET 4u
#define SG_FLAG_PATH_GUIDING 8u // Per-surfel learned directional guiding; 0 keeps cosine sampling only.
#define SG_FLAG_SHARED_AVERAGE 16u // Estimator variant: neighbour sharing, long warm-up rays, running average.
#define SG_FLAG_EXACT_HIT_LOOKUP 32u // Ray hits scan the surfels of their cell instead of the per-cell summary (slower).

// Path guiding: an 8x8 hemispherical octahedral map of learned luminance per surfel.
#define SG_GUIDE_RESOLUTION 8u
#define SG_GUIDE_BINS (SG_GUIDE_RESOLUTION * SG_GUIDE_RESOLUTION)

struct SGSurfel
{
    float3 position; float radius;
    uint normal;   // Octahedral, 16 bits per axis.
    uint updates;  // Completed trace batches; drives the per-surfel low-discrepancy sequence.
    uint flags;
    uint birth;    // Frame of creation; decorrelates sequences of surfels that reuse a slot.
};

struct SGSurfelLight
{
    float4 mean;      // rgb = long-term mean radiance; a = update count (integer part) + variance-based damping (fraction).
    float4 shortMean; // rgb = short-term mean radiance; a = luminance variance and inconsistency as two halves (bits).
};

// Accessors for the packed estimator state (multi-scale mean estimator as in the reference surfel GI). The packing
// keeps the buffer layout; both packed values are always finite (count <= 255, inconsistency <= 4).
float SGSampleCount(SGSurfelLight light) { return floor(max(light.mean.a, 0.0f)); }
float SGLightDamping(SGSurfelLight light)
{
    float damping = frac(max(light.mean.a, 0.0f));
    return damping > 0.0f ? damping : 1.0f;
}
float SGLightVariance(SGSurfelLight light) { return f16tof32(asuint(light.shortMean.a) & 0xffffu); }
float SGLightInconsistency(SGSurfelLight light) { return f16tof32(asuint(light.shortMean.a) >> 16); }
// Confidence of a surfel in the reconstruction grows with its first 10 updates, so young or freshly seeded surfels
// do not carry full weight next to converged neighbours.
float SGLightTrust(SGSurfelLight light) { return saturate(SGSampleCount(light) / 10.0f); } // 10-update ramp before a surfel fully contributes

void SGPackLightState(inout SGSurfelLight light, float count, float damping, float variance, float inconsistency)
{
    light.mean.a = min(floor(count), 255.0f) + clamp(damping, 1.0f / 32.0f, 0.999f);
    light.shortMean.a = asfloat(f32tof16(clamp(variance, 0.0f, 60000.0f)) | (f32tof16(clamp(inconsistency, 0.0f, 4.0f)) << 16));
}

struct SGLight
{
    float3 position; uint type;
    float3 direction; float range;
    float3 color; float intensity;
    float cosInner; float cosOuter; uint castsShadow; float attenuationBulbSize;
};

cbuffer SGConstants : register(b0)
{
    uint SGCapacity; uint SGFrame; uint SGWidth; uint SGHeight;
    float3 SGCamera; float SGCellSize0;
    uint SGCascadeCount; uint SGRefCapacity; uint SGUpdateCapacity; uint SGRaysPerSurfel;
    uint SGLightCount; uint SGFlags; uint SGDebug; uint SGHistoryFrames;
    float SGTraceDistance; float SGRayBias; float SGEmissionScale; float SGRadianceClamp;
    float3 SGSkyUpper; uint SGSkyMissAllowed;
    float3 SGSkyLower; float SGLiveSkyScale;
    float3 SGCoverageCenter; float SGCoverageRadius;
    uint SGTlasCount; uint SGInstanceCount; uint SGCoverageComplete; uint SGMaterialTextureSize;
    float SGCoverageTarget; float SGMaxCoverage; float SGPixelAngle; float SGPixelRadius;
    uint SGMaxLife; uint SGUnseenFrames; float SGFeedbackGain; float SGPreExposure;
    float SGMinRadius; float SGRecycleOccupancy; float SGRaySpawnRate; uint SGInViewInterval;
    int4 SGCascadeOrigin[SG_MAX_CASCADES]; // Minimum cell of each cascade in that cascade's cell units.
    float4x4 SGWorldToClip; // Camera that produced the gather inputs; same convention as Probe GI.
    float SGFilterStrength; float SGVisibilityBias; uint SGAdaptiveRays; uint SGFilterStep; // a-trous pass step; 0 = 1
};

// Per-surfel depth moments: a 4x4 hemispherical octahedral map in the surfel frame, holding the mean and mean
// square of the traced hit distance (clamped to twice the radius). Receivers test the direction from the surfel
// with a Chebyshev bound, so a wall between a surfel and a receiver inside its radius stops the light.
// Distances are stored in units of the surfel radius, so the slowly changing radius never invalidates them.
#define SG_MOMENT_RESOLUTION 4u
#define SG_MOMENT_TEXELS (SG_MOMENT_RESOLUTION * SG_MOMENT_RESOLUTION)
#define SG_MAX_RAYS 64u
// The last ray record of each update entry carries the neighbourhood estimate for irradiance sharing.
#define SG_SHARED_RECORD (SG_MAX_RAYS - 1u)
#define SG_MAX_TRACED_RAYS (SG_MAX_RAYS - 1u)

float SGLuminance(float3 value) { return dot(value, float3(0.2126f, 0.7152f, 0.0722f)); }

float3 SGSafeNormal(float3 value)
{
    float lengthSquared = dot(value, value);
    return lengthSquared > 1.0e-12f ? value * rsqrt(lengthSquared) : float3(0, 0, 1);
}

uint SGPackNormal(float3 n)
{
    n /= max(abs(n.x) + abs(n.y) + abs(n.z), 1.0e-6f);
    float2 oct = n.z >= 0.0f ? n.xy : (1.0f - abs(n.yx)) * (n.xy >= 0.0f ? 1.0f : -1.0f);
    uint2 bits = (uint2)round(saturate(oct * 0.5f + 0.5f) * 65535.0f);
    return bits.x | (bits.y << 16);
}

float3 SGUnpackNormal(uint packed)
{
    float2 oct = float2(packed & 65535u, packed >> 16) * (2.0f / 65535.0f) - 1.0f;
    float3 n = float3(oct, 1.0f - abs(oct.x) - abs(oct.y));
    float t = saturate(-n.z);
    n.xy += n.xy >= 0.0f ? -t : t;
    return normalize(n);
}

uint SGHash(uint value)
{
    value ^= value >> 16u;
    value *= 0x7feb352du;
    value ^= value >> 15u;
    value *= 0x846ca68bu;
    return value ^ (value >> 16u);
}

float SGHashFloat(uint value) { return (SGHash(value) & 0xffffffu) * (1.0f / 16777216.0f); }

// R2 low-discrepancy sequence. Stable for a given index, so the same surfel replays the same directions.
float2 SGR2(uint index)
{
    return frac(0.5f + float(index) * float2(0.7548776662f, 0.5698402910f));
}

// Distance-based target size: a surfel covers about SGPixelRadius gather pixels at its distance.
float SGTargetRadius(float3 position)
{
    float distance = length(position - SGCamera);
    return max(distance * SGPixelAngle * SGPixelRadius, SGMinRadius);
}

float SGCascadeCellSize(uint cascade) { return SGCellSize0 * float(1u << cascade); }

// Finest cascade containing the point, or SG_MAX_CASCADES when it lies outside the grid.
uint SGFindCascade(float3 position, out int3 cell)
{
    cell = 0;
    [loop]
    for (uint cascade = 0; cascade < SGCascadeCount; ++cascade)
    {
        int3 local = int3(floor(position / SGCascadeCellSize(cascade))) - SGCascadeOrigin[cascade].xyz;
        if (all(local >= 0) && all(local < int(SG_GRID_RES)))
        {
            cell = local;
            return cascade;
        }
    }
    return SG_MAX_CASCADES;
}

uint SGCellIndex(uint cascade, int3 cell)
{
    return cascade * SG_CELLS_PER_CASCADE + (uint(cell.z) * SG_GRID_RES + uint(cell.y)) * SG_GRID_RES + uint(cell.x);
}

// Largest radius the cell lists can represent for a surfel owned by the given cascade: a sphere then
// overlaps at most three cells per axis in the next finer cascade, which is the insertion bound.
float SGMaxRadius(uint cascade)
{
    return 0.5f * SGCascadeCellSize(cascade);
}

// Smallest radius in a cascade. The distance rule alone gave centimetre surfels next to the camera, a few hundred
// per cell, which overflowed the cell lists; a quarter cell keeps a wall cell near a few dozen entries while still
// resolving diffuse detail well below the cell size.
float SGCascadeRadius(float radius, uint cascade)
{
    return clamp(radius, 0.25f * SGCascadeCellSize(cascade), SGMaxRadius(cascade));
}

// Smooth radial kernel 1 - 3t^2 + 2t^3: zero value and slope at the rim, so surfel edges never show.
float SGKernel(float t)
{
    t = saturate(t);
    return 1.0f - t * t * (3.0f - 2.0f * t);
}

void SGBasis(float3 normal, out float3 tangent, out float3 bitangent)
{
    tangent = abs(normal.z) < 0.999f ? normalize(cross(float3(0, 0, 1), normal)) : float3(1, 0, 0);
    bitangent = cross(normal, tangent);
}

// Hemispherical octahedral mapping of a direction in the surfel frame (z along the normal).
float2 SGHemiOctEncode(float3 local)
{
    local.z = max(local.z, 0.0f);
    local /= max(abs(local.x) + abs(local.y) + local.z, 1.0e-6f);
    return float2(local.x + local.y, local.x - local.y) * 0.5f + 0.5f;
}

float3 SGHemiOctDecode(float2 uv)
{
    float2 oct = uv * 2.0f - 1.0f;
    float2 xy = float2(oct.x + oct.y, oct.x - oct.y) * 0.5f;
    return normalize(float3(xy, 1.0f - abs(xy.x) - abs(xy.y)));
}

float3 SGToSurfelFrame(float3 direction, float3 normal)
{
    float3 tangent, bitangent;
    SGBasis(normal, tangent, bitangent);
    return float3(dot(direction, tangent), dot(direction, bitangent), dot(direction, normal));
}

float3 SGMomentTexelDirection(uint texel)
{
    return SGHemiOctDecode((float2(texel % SG_MOMENT_RESOLUTION, texel / SG_MOMENT_RESOLUTION) + 0.5f) / SG_MOMENT_RESOLUTION);
}

// Depth moments are clamped to 1.5 radii (in radius units, so the slowly changing radius never invalidates them).
// Untraced texels read as open space up to that distance; every receiver of the reconstruction kernel lies
// inside it, so an open texel always passes.
static const float SGMomentRange = 1.5f;
float2 SGOpenMoments()
{
    return float2(SGMomentRange, SGMomentRange * SGMomentRange);
}

// Chebyshev upper bound, cubed as in the reference surfel GI: soft, so neighbouring surfels fade instead of
// switching against each other; a real wall is still rejected.
float SGChebyshevVisibility(float2 moments, float distance)
{
    distance = min(distance, SGMomentRange * 0.95f);
    if (distance <= moments.x)
        return 1.0f;
    float variance = max(moments.y - moments.x * moments.x, 0.0025f);
    float delta = distance - moments.x;
    float probability = variance / (variance + delta * delta);
    // Only a clear occluder rejects a surfel; a graded weight made each surfel's moment map (built from few rays)
    // a static per-surfel pattern in the reconstruction.
    return smoothstep(0.05f, 0.15f, probability);
}

// The receiver lies near the surfel plane; tilting the query direction off the horizon reads texels that the
// cosine-distributed rays actually reach, at the cost of a slightly longer expected hit distance.
// Returns the query distance in surfel radii.
float SGVisibilityQuery(float3 offset, float3 surfelNormal, float radius, out float3 direction)
{
    float distance = length(offset);
    direction = normalize(offset + surfelNormal * (0.3f * distance + 1.0e-5f));
    return (distance * 1.044f + SGVisibilityBias) / max(radius, 1.0e-3f); // 1 / cos(atan(0.3))
}

// Lighting is reconstructed with a slightly wider kernel than the coverage test, so each receiver averages a few
// more neighbours (deterministic, world space); coverage and spawning keep the nominal radius.
// Code Modification - Surfel GI Gather Width: 1.6 instead of 1.25. Each receiver then averages about 1.6 times as many
// surfels, which lowers the surfel-sized mottling on flat walls left by each surfel's own sampling error; the normal,
// plane and depth-moment terms still stop the wider kernel at corners and behind walls. The loop visits the same cell
// list, so the cost does not change.
#define SG_GATHER_SCALE 1.6f
// End of Code Modification - Surfel GI Gather Width

// Contribution of one surfel to a receiver, as in the reference surfel GI: (1 - d^2/r^2)^2 radial falloff, squared
// normal agreement and a plane-distance term of 0.7 r. The falloff reaches zero with zero slope at the rim.
float SGSurfelWeight(SGSurfel surfel, float3 position, float3 normal, float radiusScale)
{
    float3 offset = position - surfel.position;
    float distanceSquared = dot(offset, offset);
    float radius = surfel.radius * radiusScale;
    float radiusSquared = radius * radius;
    if (distanceSquared >= radiusSquared)
        return 0.0f;
    float3 surfelNormal = SGUnpackNormal(surfel.normal);
    float alignment = saturate(dot(normal, surfelNormal));
    float plane = saturate(1.0f - abs(dot(offset, surfelNormal)) / (0.7f * radius + 0.01f));
    float radial = 1.0f - distanceSquared / radiusSquared;
    return radial * radial * alignment * alignment * plane;
}
#endif
// End of Code Modification - Surfel GI
