// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Split Radiance Cascades: Probe GI method 3 ("mode 4" in the user's numbering).
//
// Diffuse GI from Split Radiance Cascades (arXiv 2607.20384) on the shared software triangle BVH.
// Written for this engine from the paper's description; no code from the study repositories is included.
//
// Overview, one frame:
//   1 Insert     every visible pixel (at SRCInsertStride) inserts its four tangent-plane neighbor probes for each
//                cascade into a world-space hash. A probe key is (cell, normal class, cascade, distance LOD), so the
//                layout depends only on the scene and the camera position, never on the frame.
//   1b Retain    probes of the previous frame that no pixel inserted this time (just left the view, or fell between
//                insertion samples) are carried over for SRCRetainFrames frames with their history untouched, so a pan
//                back and forth or a flickering screen edge does not restart their bins from zero.
//   2 Allocate   every occupied slot receives a compact probe index and finds the same key in the previous table.
//                Probes inserted this frame are allocated first, so retained probes never take capacity from visible ones.
//   3 Trace      one ray per pixel. The ray starts on the visible surface and is split along its length: cascade n
//                owns the interval [t_n, t_n+1). Intervals before the hit deposit (J = 0, beta = 1), the interval
//                that contains the hit deposits (hit radiance, beta = 0); misses deposit sky in the last cascade.
//   4 Resolve    per direction bin: new samples blend with the previous value of the same key (exact-key history,
//                no reprojection), capped by SRCHistorySamples.
//   5 Merge      top-down: I_n = J_n + beta_n * avg(I_n+1 over the four child directions of the four parent probes).
//                Cascade 0 is then integrated into one irradiance value per probe and stored in the bounce cache.
//   6 Gather     every pixel integrates the cosine lobe of its own normal over the merged cascade 0 bins of the 3 x 3
//                neighbor probes, weighted by a quadratic B-spline. Output: E / pi in rgb (times the G-buffer AO), coverage in alpha, the same
//                convention as the other Probe GI methods, so the shared composition pass is reused unchanged.
//
// Multiple bounces: ray hits read irradiance from a persistent world-space bounce cache keyed like cascade 0 probes.
// Every visible probe refreshes its entry each frame, and entries survive when their surface leaves the view, so the
// bounce light on a wall does not depend on whether the wall it faces is on screen. The cache is cleared when the
// lighting changes discontinuously.
//
// Stability: probes live in world space and every pixel reads the same smooth probe set, so there is no per-pixel
// noise to filter. Ray directions use a stratified low-discrepancy pattern with a per-frame rotation, and each bin is
// an exact-key running mean, so a still camera under still lighting converges to a static image.

#ifndef SRC_PASS
#define SRC_PASS 0
#endif

// Code Modification - Split Radiance Cascades Experimental: shader feature bits chosen by e_ti_SRC_Performance, compiled in only when set.
// The host compiles a separate permutation for each bit combination, so 0 (the default) contains none of the
// experimental code and never pays for it, not even in register allocation.
#ifndef SRC_EXPERIMENTAL
#define SRC_EXPERIMENTAL 0
#endif
#define SRC_EXP_CONVERGED_SKIP 1 // Trace: skip a share of the rays whose cascade 0 bin is already converged.
#define SRC_EXP_HALF_GATHER    2 // Gather: probes read for every other pixel per axis, joint-bilateral upsample in between.
// Bit 4 is unused: a world-space direct light cache read at data-dependent indices in the trace hung the GPU on DX12.
#define SRC_EXP_FAST_INSERT    8 // Insert: same result with far fewer global atomics (read before compare-exchange, group sums).
#define SRC_EXP_CACHE_FILTER  16 // Trace: a bit per bounce cache key skips the probe chain of keys that were never stored.
// End of Code Modification - Split Radiance Cascades Experimental

#define SRC_PI          (3.14159265358979323846f)
#define SRC_INVALID     (0xffffffffu)
#define SRC_MAX_CASCADES 5
#define SRC_RADIANCE_SCALE (4096.0f)
#define SRC_AXIS_OFFSET (0.37f) // Keeps round world heights (floors at z = 32) away from axis cell boundaries.

#define SRC_FLAG_SKY_MISS        1u
#define SRC_FLAG_HISTORY         2u
#define SRC_FLAG_EMISSION_MAPS   4u
#define SRC_FLAG_LIVE_SKY        8u
#define SRC_FLAG_COVERAGE        16u
#define SRC_FLAG_LIGHTING_RESET  32u
#define SRC_FLAG_BOUNCE          64u
#define SRC_FLAG_STRICT_COVERAGE 128u

#define SRC_COUNTER_OVERFLOW 8
#define SRC_COUNTER_INSERT_FAIL 9
#define SRC_COUNTER_RAYS 10
#define SRC_COUNTER_DEPOSITS 11
#define SRC_COUNTER_CACHE_LOOKUPS 12
#define SRC_COUNTER_CACHE_HITS 13

cbuffer SRCConstants : register(b0)
{
	uint   SRCWidth; uint SRCHeight; uint SRCFrame; uint SRCCascadeCount;
	float  SRCSpacing; float SRCLodDistance; float SRCLodBlend; uint SRCMaxLod;
	uint   SRCHashMask; uint SRCInsertStride; uint SRCRayStride; uint SRCFlags;
	float  SRCIntervalScale; float SRCMaxDistance; float SRCRayBias; float SRCHistorySamples;
	float  SRCBounceGain; float SRCRadianceClamp; float SRCEmissionScale; uint SRCLightCount;
	float3 SRCCamera; float SRCHistoryResetWeight;
	float3 SRCSkyUpper; float SRCLiveSkyScale;
	float3 SRCSkyLower; float SRCFireflyRatio;
	float3 SRCCoverageCenter; float SRCCoverageRadius;
	uint   SRCTlasCount; uint SRCInstanceCount; uint SRCMaterialTextureSize; uint SRCDebugMode;
	uint4  SRCProbeCapacity[2];
	uint4  SRCProbeBase[2];
	uint4  SRCBinBase[2];
	uint4  SRCDirections[2];
	float  SRCPlaneFalloff; uint SRCBounceCacheMask; uint SRCCascadeIndex; float SRCLodWarm;
	uint   SRCRetainFrames;
	// Code Modification - Split Radiance Cascades Experimental: runtime parameters of the experimental bits.
	float  SRCExpSkipRatio; float SRCExpConvergedSamples; uint SRCPad3;
	uint   SRCPad7; uint SRCPad4; uint SRCPad5; uint SRCPad6;
	// End of Code Modification - Split Radiance Cascades Experimental
};

#define SRC_AT(arr, i) (arr[(i) >> 2][(i) & 3])

struct SRCSlot
{
	uint a, b, probe, sumW;
	uint sumWH, kx, ky, kz;
	uint age; // Frames since a pixel last inserted the key; 0 for probes inserted this frame.
};

struct SRCLight
{
	float3 position; uint type;
	float3 direction; float range;
	float3 color; float intensity;
	float cosInner; float cosOuter; uint castsShadow; float attenuationBulbSize;
};

// ------------------------------------------------------------------------------------------------------------------
// Shared helpers
// ------------------------------------------------------------------------------------------------------------------

float3 SRCSafeNormal(float3 v)
{
	const float lengthSquared = dot(v, v);
	return lengthSquared > 1.0e-12f ? v * rsqrt(lengthSquared) : float3(0, 0, 1);
}

float SRCLuminance(float3 c)
{
	return dot(c, float3(0.2126f, 0.7152f, 0.0722f));
}

uint SRCHashMix(uint x)
{
	x ^= x >> 16u; x *= 0x7feb352du;
	x ^= x >> 15u; x *= 0x846ca68bu;
	return x ^ (x >> 16u);
}

uint SRCHash1(uint3 k) { return SRCHashMix(k.x ^ SRCHashMix(k.y ^ SRCHashMix(k.z + 0x9e3779b9u))) | 1u; }
uint SRCHash2(uint3 k) { return SRCHashMix(k.z ^ SRCHashMix((k.x + 0x85ebca6bu) ^ SRCHashMix(k.y + 0xc2b2ae35u))) | 1u; }

// Dominant axis class: 0 +X, 1 -X, 2 +Y, 3 -Y, 4 +Z, 5 -Z. Probes of different classes never share radiance, so a floor
// and the wall above it, or both sides of a thin wall, keep separate estimates.
uint SRCNormalClass(float3 n)
{
	const float3 a = abs(n);
	const uint axis = (a.x >= a.y && a.x >= a.z) ? 0u : (a.y >= a.z ? 1u : 2u);
	return axis * 2u + (n[axis] < 0.0f ? 1u : 0u);
}

// Width of the class crossfade, in difference of the two largest absolute normal components.
#define SRC_CLASS_BLEND 0.2f

// Primary class (the same as SRCNormalClass) and the class of the second largest axis with its share, 0 to 0.5.
// Normals near a class boundary (cylinders, rounded props, 45 degree slopes) read and feed both probe sets, so the
// irradiance stays continuous where the class flips instead of showing a seam. At the boundary both shares are 0.5,
// which makes the result independent of which side wins the tie.
void SRCNormalClasses(float3 n, out uint primary, out uint secondary, out float secondaryWeight)
{
	const float3 a = abs(n);
	uint axis0, axis1;
	if (a.x >= a.y && a.x >= a.z) { axis0 = 0u; axis1 = a.y >= a.z ? 1u : 2u; }
	else if (a.y >= a.z)          { axis0 = 1u; axis1 = a.x >= a.z ? 0u : 2u; }
	else                          { axis0 = 2u; axis1 = a.x >= a.y ? 0u : 1u; }
	primary = axis0 * 2u + (n[axis0] < 0.0f ? 1u : 0u);
	secondary = axis1 * 2u + (n[axis1] < 0.0f ? 1u : 0u);
	secondaryWeight = 0.5f * saturate(1.0f - (a[axis0] - a[axis1]) / SRC_CLASS_BLEND);
}

// (tangent 1, tangent 2, axis) coordinates for a class.
float3 SRCToLocal(float3 p, uint cls)
{
	const uint axis = cls >> 1u;
	return axis == 0u ? p.yzx : (axis == 1u ? p.zxy : p.xyz);
}

float3 SRCFromLocal(float3 l, uint cls)
{
	const uint axis = cls >> 1u;
	return axis == 0u ? l.zxy : (axis == 1u ? l.yzx : l.xyz);
}

float SRCClassSign(uint cls) { return (cls & 1u) != 0u ? -1.0f : 1.0f; }

// Hemisphere frame of a class: +z is the class axis.
float3 SRCWorldToHemisphere(float3 direction, uint cls)
{
	const float3 l = SRCToLocal(direction, cls);
	const float s = SRCClassSign(cls);
	return float3(l.x, l.y * s, l.z * s);
}

float3 SRCHemisphereToWorld(float3 h, uint cls)
{
	const float s = SRCClassSign(cls);
	return SRCFromLocal(float3(h.x, h.y * s, h.z * s), cls);
}

// Equal-area square to hemisphere (concentric disk, then Lambert lift). Every bin of a D x D grid covers 2 pi / D^2 sr,
// and the 2 x 2 children of a bin at resolution 2D cover exactly the same solid angle, which the merge relies on.
float3 SRCSquareToHemisphere(float2 u)
{
	const float2 p = 2.0f * u - 1.0f;
	if (p.x == 0.0f && p.y == 0.0f)
		return float3(0, 0, 1);
	float r, phi;
	if (abs(p.x) > abs(p.y)) { r = p.x; phi = (SRC_PI / 4.0f) * (p.y / p.x); }
	else                     { r = p.y; phi = SRC_PI / 2.0f - (SRC_PI / 4.0f) * (p.x / p.y); }
	const float r2 = r * r;
	float s, c;
	sincos(phi, s, c);
	return float3(float2(c, s) * (r * sqrt(max(2.0f - r2, 0.0f))), 1.0f - r2);
}

float2 SRCHemisphereToSquare(float3 h)
{
	const float r = sqrt(saturate(1.0f - h.z));
	float phi = atan2(h.y, h.x);
	if (phi < -SRC_PI / 4.0f) phi += 2.0f * SRC_PI;
	float2 p;
	if (phi < SRC_PI / 4.0f)             { p.x = r;  p.y = phi * p.x / (SRC_PI / 4.0f); }
	else if (phi < 3.0f * SRC_PI / 4.0f) { p.y = r;  p.x = -(phi - SRC_PI / 2.0f) * p.y / (SRC_PI / 4.0f); }
	else if (phi < 5.0f * SRC_PI / 4.0f) { p.x = -r; p.y = (phi - SRC_PI) * p.x / (SRC_PI / 4.0f); }
	else                                 { p.y = -r; p.x = -(phi - 3.0f * SRC_PI / 2.0f) * p.y / (SRC_PI / 4.0f); }
	return saturate(p * 0.5f + 0.5f);
}

uint SRCDirectionBin(float3 h, uint resolution)
{
	const uint2 cell = min(uint2(SRCHemisphereToSquare(h) * resolution), resolution - 1u);
	return cell.y * resolution + cell.x;
}

float3 SRCBinDirection(uint bin, uint resolution)
{
	const float2 u = (float2(bin % resolution, bin / resolution) + 0.5f) / resolution;
	return SRCSquareToHemisphere(u);
}

float SRCCascadeSpacing(uint cascade, uint lod)
{
	return SRCSpacing * exp2(float(cascade + lod));
}

// Distance LOD: one octave of spacing per doubling of distance beyond SRCLodDistance, so a probe covers a similar number
// of pixels at every distance. blend is the share of the next LOD in the outer SRCLodBlend fraction of each band.
void SRCSelectLod(float3 position, out uint lod, out float blend, out bool warmNext)
{
	const float distance = length(position - SRCCamera);
	const float level = max(log2(max(distance / max(SRCLodDistance, 0.01f), 1.0e-4f)) + 1.0f, 0.0f);
	lod = min(uint(level), SRCMaxLod);
	const float f = level - floor(level);
	const bool hasNext = lod < SRCMaxLod && uint(level) < SRCMaxLod;
	blend = hasNext ? smoothstep(1.0f - SRCLodBlend, 1.0f, f) : 0.0f;
	warmNext = hasNext && f >= 1.0f - SRCLodWarm;
}

uint3 SRCPackKey(int3 cell, uint cls, uint cascade, uint lod)
{
	return uint3(asuint(cell.x), asuint(cell.y),
		(uint(cell.z) & 0x7ffffu) | (cls << 19u) | (cascade << 22u) | (lod << 25u));
}

void SRCUnpackKey(uint3 key, out int3 cell, out uint cls, out uint cascade, out uint lod)
{
	cell = int3(asint(key.x), asint(key.y), int(key.z << 13u) >> 13);
	cls = (key.z >> 19u) & 7u;
	cascade = (key.z >> 22u) & 7u;
	lod = (key.z >> 25u) & 7u;
}

// Thickness of the probe sheets along the normal axis: the cascade 0 spacing of the LOD, for every cascade. Upper
// cascades widen only in the tangent plane. With the axis cell growing per cascade, parallel surfaces up to 2 m apart
// (the white block's face and the green wall behind it) shared their upper probes, and the far surface's view diluted
// the colour bleeding the near one should receive.
float SRCAxisSpacing(uint lod)
{
	return SRCSpacing * exp2(float(lod));
}

int SRCAxisCell(float axisCoordinate, float spacing)
{
	return int(floor(axisCoordinate / spacing + SRC_AXIS_OFFSET));
}

// Bilinear neighbors in the tangent plane: probe (i, j) sits at ((i + 0.5) s, (j + 0.5) s).
void SRCTangentNeighbors(float2 tangent, float spacing, out int2 base, out float2 fraction)
{
	const float2 u = tangent / spacing - 0.5f;
	const float2 f = floor(u);
	base = int2(f);
	fraction = u - f;
}

// Quadratic B-spline neighbors: the nearest probe and its ring, weights (1/2 (1/2 - f)^2, 3/4 - f^2, 1/2 (1/2 + f)^2).
// Bilinear weights have a slope break at every probe, which shows as faint stripes at the probe spacing on flat lit
// walls (Mach bands). The B-spline is C1 across probes, so cascade 0 reconstruction has no visible grid.
void SRCSplineNeighbors(float2 tangent, float spacing, out int2 center, out float2 w0[3])
{
	const float2 u = tangent / spacing - 0.5f;
	const float2 c = floor(u + 0.5f);
	const float2 f = u - c;
	center = int2(c);
	w0[0] = 0.5f * (0.5f - f) * (0.5f - f);
	w0[1] = 0.75f - f * f;
	w0[2] = 0.5f * (0.5f + f) * (0.5f + f);
}

uint SRCProbeBin(uint globalProbe, uint cascade)
{
	const uint d = SRC_AT(SRCDirections, cascade);
	return SRC_AT(SRCBinBase, cascade) + (globalProbe - SRC_AT(SRCProbeBase, cascade)) * d * d;
}

// Resolved bins: J (half3), beta (half), history weight (float).
uint3 SRCEncodeResolved(float3 radiance, float beta, float weight)
{
	radiance = min(max(radiance, 0.0f), 60000.0f);
	return uint3(f32tof16(radiance.x) | (f32tof16(radiance.y) << 16u),
		f32tof16(radiance.z) | (f32tof16(saturate(beta)) << 16u), asuint(weight));
}

void SRCDecodeResolved(uint3 value, out float3 radiance, out float beta, out float weight)
{
	radiance = float3(f16tof32(value.x & 0xffffu), f16tof32(value.x >> 16u), f16tof32(value.y & 0xffffu));
	beta = f16tof32(value.y >> 16u);
	weight = asfloat(value.z);
}

#define SRC_LOOKUP_STEPS 64u
#define SRC_MERGE_CONFIDENCE 4.0f // Samples after which a bin's own merged value is used without the parent fallback.

// Bounce cache entry: (hash 1, hash 2, half rg, half b | frame << 16). Hashes are never 0 (SRCHash1/2 set bit 0), so a
// zero word marks an empty slot. Slots are only ever replaced, never emptied, which keeps linear probe chains intact.
#define SRC_CACHE_STEPS 16u
#define SRC_CACHE_MIN_COVERAGE 0.25f
// Code Modification - Split Radiance Cascades Experimental: one bit per key hash (2^22 bits = 512 KB). A clear bit proves
// the key was never stored since the last cache clear, so the lookup skips its whole probe chain. Set bits are only hints.
#define SRC_CACHE_FILTER_MASK 0x3fffffu
// End of Code Modification - Split Radiance Cascades Experimental

uint2 SRCEncodeCacheIrradiance(float3 irradiance, uint frame)
{
	irradiance = min(max(irradiance, 0.0f), 60000.0f);
	return uint2(f32tof16(irradiance.r) | (f32tof16(irradiance.g) << 16u), f32tof16(irradiance.b) | ((frame & 0xffffu) << 16u));
}

float3 SRCDecodeCacheIrradiance(uint2 value)
{
	return float3(f16tof32(value.x & 0xffffu), f16tof32(value.x >> 16u), f16tof32(value.y & 0xffffu));
}

// ------------------------------------------------------------------------------------------------------------------
// Resources. Each pass declares only what it binds, so DX12 never sees an unused declared slot.
// ------------------------------------------------------------------------------------------------------------------

#if SRC_PASS == 1 || SRC_PASS == 2 || SRC_PASS == 3 || SRC_PASS == 5 || SRC_PASS == 6 || SRC_PASS == 7 || SRC_PASS == 8
RWStructuredBuffer<SRCSlot> SRCSlots : register(u1);
#endif
#if SRC_PASS == 2 || SRC_PASS == 3 || SRC_PASS == 4 || SRC_PASS == 5
RWStructuredBuffer<uint> SRCCounters : register(u2);
#endif
#if SRC_PASS == 2 || SRC_PASS == 4 || SRC_PASS == 5 || SRC_PASS == 6 || SRC_PASS == 8 || (SRC_PASS == 3 && (SRC_EXPERIMENTAL & SRC_EXP_CONVERGED_SKIP))
RWStructuredBuffer<uint4> SRCProbeInfo : register(u3);
#endif
#if SRC_PASS == 3 || SRC_PASS == 4 || SRC_PASS == 5 || SRC_PASS == 6 || SRC_PASS == 8
RWStructuredBuffer<uint4> SRCAccum : register(u4);
#endif
#if SRC_PASS == 4 || SRC_PASS == 5 || SRC_PASS == 6 || SRC_PASS == 8
RWStructuredBuffer<uint3> SRCResolved : register(u5);
#endif
#if SRC_PASS == 5
RWStructuredBuffer<uint4> SRCBounceCache : register(u6);
#endif
#if SRC_PASS == 6
RWTexture2D<float4> SRCOutput : register(u0);
#endif
// Code Modification - Split Radiance Cascades Experimental: half-resolution gather target (bit 2).
#if SRC_PASS == 8
RWTexture2D<float4> SRCGatherLowOut : register(u7);
#endif
#if SRC_PASS == 6 && (SRC_EXPERIMENTAL & SRC_EXP_HALF_GATHER)
Texture2D<float4> SRCGatherLow : register(t3);
#endif
// Code Modification - Split Radiance Cascades Experimental: bounce cache key filter, set by the merge store, read by the trace.
#if SRC_PASS == 5 && (SRC_EXPERIMENTAL & SRC_EXP_CACHE_FILTER)
RWStructuredBuffer<uint> SRCCacheFilter : register(u7);
#endif
#if SRC_PASS == 3 && (SRC_EXPERIMENTAL & SRC_EXP_CACHE_FILTER)
StructuredBuffer<uint> SRCCacheFilterRead : register(t3);
#endif
// End of Code Modification - Split Radiance Cascades Experimental
// End of Code Modification - Split Radiance Cascades Experimental

#if SRC_PASS == 2 || SRC_PASS == 7
StructuredBuffer<SRCSlot> SRCPrevSlots : register(t0);
#endif
#if SRC_PASS == 4 || (SRC_PASS == 3 && (SRC_EXPERIMENTAL & SRC_EXP_CONVERGED_SKIP))
StructuredBuffer<uint3> SRCPrevResolved : register(t1);
#endif
#if SRC_PASS == 3
StructuredBuffer<uint4> SRCBounceCacheRead : register(t2); // The same buffer as SRCBounceCache, bound read-only here.
StructuredBuffer<SRCLight> SRCLights : register(t7);
TextureCube<float4> SRCLiveSky : register(t13);
#endif
#if SRC_PASS == 1 || SRC_PASS == 3 || SRC_PASS == 6 || SRC_PASS == 8
Texture2D<float4> SRCPosition : register(t10);
Texture2D<float4> SRCNormal : register(t11);
#endif

#if SRC_PASS == 3
SamplerState SRCMaterialSampler : register(s0);
#define SVO_BVH_MATERIAL_ATLAS
#define SVO_BVH_ATLAS_SAMPLER SRCMaterialSampler
#define SVO_BVH_REQUIRE_ALPHA_RESIDENCY
// Code Modification - RT Player Body: GI rays follow the shadow caster rule of r_RT_Reflections_PlayerBody (see CommonSVOBvh.cfi).
#define SVO_BVH_GI_RAYS
// End of Code Modification - RT Player Body
#include "CommonSVOBvh.cfi"

// Same per-material map table as reflection and Probe GI hits (slot 57).
struct SRCHitMaterialMaps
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
StructuredBuffer<SRCHitMaterialMaps> SRCHitMaterialMapTable : register(t57);
#endif

// ------------------------------------------------------------------------------------------------------------------
// Hash lookups
// ------------------------------------------------------------------------------------------------------------------

#if SRC_PASS == 1 || SRC_PASS == 7
// Two independent 32-bit hashes form a 64-bit identity. The slot belongs to whichever key claims word b, so two keys
// that share hash a still end up in different slots without a lock. claimed is true for the call that created the slot.
uint SRCFindOrInsert(uint3 key, out bool claimed)
{
	claimed = false;
	const uint h1 = SRCHash1(key), h2 = SRCHash2(key);
	uint slot = h1 & SRCHashMask;
	[loop]
	for (uint step = 0; step < SRC_LOOKUP_STEPS; ++step)
	{
		// Code Modification - Split Radiance Cascades Experimental: read before compare-exchange (bit 8).
		// Almost every call finds a slot that another pixel of the same probe already claimed. A plain read settles those
		// without an atomic on a hot address; a slot whose second hash is not written yet still takes the original path.
#if (SRC_EXPERIMENTAL & SRC_EXP_FAST_INSERT)
		const uint seenA = SRCSlots[slot].a;
		if (seenA == h1 && SRCSlots[slot].b == h2)
			return slot;
		if (seenA != 0u && seenA != h1)
		{
			slot = (slot + 1u) & SRCHashMask;
			continue;
		}
#endif
		// End of Code Modification - Split Radiance Cascades Experimental
		uint previousA;
		InterlockedCompareExchange(SRCSlots[slot].a, 0u, h1, previousA);
		if (previousA == 0u || previousA == h1)
		{
			uint previousB;
			InterlockedCompareExchange(SRCSlots[slot].b, 0u, h2, previousB);
			if (previousB == 0u)
			{
				SRCSlots[slot].kx = key.x; SRCSlots[slot].ky = key.y; SRCSlots[slot].kz = key.z;
				claimed = true;
				return slot;
			}
			if (previousB == h2)
				return slot;
		}
		slot = (slot + 1u) & SRCHashMask;
	}
	return SRC_INVALID;
}
#endif

#if SRC_PASS == 3 || SRC_PASS == 5 || SRC_PASS == 6 || SRC_PASS == 8
uint SRCFindProbe(uint3 key)
{
	const uint h1 = SRCHash1(key), h2 = SRCHash2(key);
	uint slot = h1 & SRCHashMask;
	[loop]
	for (uint step = 0; step < SRC_LOOKUP_STEPS; ++step)
	{
		const uint a = SRCSlots[slot].a;
		if (a == 0u)
			return SRC_INVALID;
		if (a == h1 && SRCSlots[slot].b == h2)
			return SRCSlots[slot].probe;
		slot = (slot + 1u) & SRCHashMask;
	}
	return SRC_INVALID;
}
#endif

#if SRC_PASS == 2
uint SRCFindPreviousProbe(uint3 key)
{
	if ((SRCFlags & SRC_FLAG_HISTORY) == 0u)
		return SRC_INVALID;
	const uint h1 = SRCHash1(key), h2 = SRCHash2(key);
	uint slot = h1 & SRCHashMask;
	[loop]
	for (uint step = 0; step < SRC_LOOKUP_STEPS; ++step)
	{
		const uint a = SRCPrevSlots[slot].a;
		if (a == 0u)
			return SRC_INVALID;
		if (a == h1 && SRCPrevSlots[slot].b == h2)
			return SRCPrevSlots[slot].probe;
		slot = (slot + 1u) & SRCHashMask;
	}
	return SRC_INVALID;
}
#endif

// ------------------------------------------------------------------------------------------------------------------
// Pass 1: insert probes
// ------------------------------------------------------------------------------------------------------------------

#if SRC_PASS == 1
// Code Modification - Split Radiance Cascades Experimental: group sums of the probe height weights (bit 8).
// The pixels of one 8 x 8 group mostly feed the same few probes, so their weights are summed in group memory and each
// probe receives one pair of global atomic adds per group instead of one per pixel. Integer sums, so the result is the same.
#if (SRC_EXPERIMENTAL & SRC_EXP_FAST_INSERT)
#define SRC_GROUP_SLOTS 256u
#define SRC_GROUP_STEPS 8u
groupshared uint srcGroupSlot[SRC_GROUP_SLOTS];
groupshared uint srcGroupWeight[SRC_GROUP_SLOTS];
groupshared uint srcGroupHeight[SRC_GROUP_SLOTS];
#endif
// End of Code Modification - Split Radiance Cascades Experimental

void SRCAddProbeWeight(uint slot, uint weight, uint weightedHeight)
{
	// Code Modification - Split Radiance Cascades Experimental: group sums of the probe height weights (bit 8).
#if (SRC_EXPERIMENTAL & SRC_EXP_FAST_INSERT)
	uint index = SRCHashMix(slot) & (SRC_GROUP_SLOTS - 1u);
	[loop]
	for (uint step = 0; step < SRC_GROUP_STEPS; ++step)
	{
		uint previous;
		InterlockedCompareExchange(srcGroupSlot[index], SRC_INVALID, slot, previous);
		if (previous == SRC_INVALID || previous == slot)
		{
			InterlockedAdd(srcGroupWeight[index], weight);
			InterlockedAdd(srcGroupHeight[index], weightedHeight);
			return;
		}
		index = (index + 1u) & (SRC_GROUP_SLOTS - 1u);
	}
	// Group table full: add directly, as without the bit.
#endif
	// End of Code Modification - Split Radiance Cascades Experimental
	InterlockedAdd(SRCSlots[slot].sumW, weight);
	InterlockedAdd(SRCSlots[slot].sumWH, weightedHeight);
}

void SRCInsertNeighbors(float3 local, uint cls, uint cascade, uint lod)
{
	const float spacing = SRCCascadeSpacing(cascade, lod);
	int2 base; float2 fraction;
	SRCTangentNeighbors(local.xy, spacing, base, fraction);
	const float axisSpacing = SRCAxisSpacing(lod);
	const int axisCell = SRCAxisCell(local.z, axisSpacing);
	const float axisFraction = saturate(local.z / axisSpacing + SRC_AXIS_OFFSET - float(axisCell));
	const uint heightCode = uint(axisFraction * 255.0f + 0.5f);
	[branch]
	if (cascade == 0u)
	{
		// The gather reads cascade 0 through the 3 x 3 B-spline footprint, so all nine probes must exist.
		int2 center; float2 w0[3];
		SRCSplineNeighbors(local.xy, spacing, center, w0);
		[unroll]
		for (uint k = 0; k < 9u; ++k)
		{
			const int2 offset = int2(k % 3u, k / 3u) - 1;
			const uint weight = uint(w0[k % 3u].x * w0[k / 3u].y * 64.0f + 0.5f);
			bool claimed;
			const uint slot = SRCFindOrInsert(SRCPackKey(int3(center + offset, axisCell), cls, 0u, lod), claimed);
			if (slot != SRC_INVALID && weight > 0u)
				SRCAddProbeWeight(slot, weight, weight * heightCode);
		}
		return;
	}
	[unroll]
	for (uint corner = 0; corner < 4u; ++corner)
	{
		const int2 offset = int2(corner & 1u, corner >> 1u);
		const float2 w2 = lerp(1.0f - fraction, fraction, float2(offset));
		const uint weight = uint(w2.x * w2.y * 64.0f + 0.5f);
		bool claimed;
		const uint slot = SRCFindOrInsert(SRCPackKey(int3(base + offset, axisCell), cls, cascade, lod), claimed);
		if (slot == SRC_INVALID)
			continue;
		if (weight > 0u)
			SRCAddProbeWeight(slot, weight, weight * heightCode);
	}
}

void SRCInsertPixel(uint2 thread)
{
	const uint2 pixel = thread * SRCInsertStride + (SRCInsertStride > 1u ? uint2(SRCInsertStride / 2u, SRCInsertStride / 2u) : 0u);
	if (pixel.x >= SRCWidth || pixel.y >= SRCHeight)
		return;
	const float4 position = SRCPosition.Load(int3(pixel, 0));
	const float3 normalRaw = SRCNormal.Load(int3(pixel, 0)).xyz;
	if (position.w <= 0.0f || !all(isfinite(position.xyz)) || dot(normalRaw, normalRaw) < 1.0e-8f)
		return;
	const float3 normal = SRCSafeNormal(normalRaw);
	uint cls, secondaryClass; float secondaryWeight;
	SRCNormalClasses(normal, cls, secondaryClass, secondaryWeight);
	const float3 local = SRCToLocal(position.xyz, cls);
	const float3 secondaryLocal = SRCToLocal(position.xyz, secondaryClass);
	uint lod; float blend; bool warmNext;
	SRCSelectLod(position.xyz, lod, blend, warmNext);
	[loop]
	for (uint cascade = 0; cascade < SRCCascadeCount; ++cascade)
	{
		SRCInsertNeighbors(local, cls, cascade, lod);
		// The next LOD is inserted ahead of the blend band so its history is warm when it becomes visible.
		if (warmNext)
			SRCInsertNeighbors(local, cls, cascade, lod + 1u);
		[branch]
		if (secondaryWeight > 0.0f)
		{
			SRCInsertNeighbors(secondaryLocal, secondaryClass, cascade, lod);
			if (warmNext)
				SRCInsertNeighbors(secondaryLocal, secondaryClass, cascade, lod + 1u);
		}
	}
}

[numthreads(8, 8, 1)]
void SRCInsertCS(uint3 thread : SV_DispatchThreadID, uint threadIndex : SV_GroupIndex)
{
	// Code Modification - Split Radiance Cascades Experimental: group sums of the probe height weights (bit 8).
#if (SRC_EXPERIMENTAL & SRC_EXP_FAST_INSERT)
	for (uint i = threadIndex; i < SRC_GROUP_SLOTS; i += 64u)
	{
		srcGroupSlot[i] = SRC_INVALID;
		srcGroupWeight[i] = 0u;
		srcGroupHeight[i] = 0u;
	}
	GroupMemoryBarrierWithGroupSync();
#endif
	// End of Code Modification - Split Radiance Cascades Experimental
	SRCInsertPixel(thread.xy);
	// Code Modification - Split Radiance Cascades Experimental: group sums of the probe height weights (bit 8).
#if (SRC_EXPERIMENTAL & SRC_EXP_FAST_INSERT)
	GroupMemoryBarrierWithGroupSync();
	for (uint j = threadIndex; j < SRC_GROUP_SLOTS; j += 64u)
	{
		const uint slot = srcGroupSlot[j];
		if (slot == SRC_INVALID)
			continue;
		InterlockedAdd(SRCSlots[slot].sumW, srcGroupWeight[j]);
		InterlockedAdd(SRCSlots[slot].sumWH, srcGroupHeight[j]);
	}
#endif
	// End of Code Modification - Split Radiance Cascades Experimental
}

#endif

// ------------------------------------------------------------------------------------------------------------------
// Pass 7 (runs between 1 and 2): retain probes that left the view
// ------------------------------------------------------------------------------------------------------------------

#if SRC_PASS == 7
[numthreads(64, 1, 1)]
void SRCRetainCS(uint3 thread : SV_DispatchThreadID)
{
	const uint slot = thread.x;
	if (slot > SRCHashMask || (SRCFlags & SRC_FLAG_HISTORY) == 0u)
		return;
	const SRCSlot previous = SRCPrevSlots[slot];
	// Only probes that had storage last frame carry history worth keeping.
	if (previous.a == 0u || previous.b == 0u || previous.probe == SRC_INVALID || previous.age >= SRCRetainFrames)
		return;
	bool claimed;
	const uint current = SRCFindOrInsert(uint3(previous.kx, previous.ky, previous.kz), claimed);
	// A key that pixels inserted again this frame is already current; keys are unique per table, so a claimed slot
	// belongs to this thread alone and its fields can be written without atomics.
	if (current == SRC_INVALID || !claimed)
		return;
	SRCSlots[current].sumW = previous.sumW;   // The height accumulators keep the probe on the same surface plane.
	SRCSlots[current].sumWH = previous.sumWH;
	SRCSlots[current].age = previous.age + 1u;
}
#endif

// ------------------------------------------------------------------------------------------------------------------
// Pass 2: allocate compact probe storage and connect each key to its previous frame
// ------------------------------------------------------------------------------------------------------------------

#if SRC_PASS == 2
[numthreads(64, 1, 1)]
void SRCAllocateCS(uint3 thread : SV_DispatchThreadID)
{
	const uint slot = thread.x;
	if (slot > SRCHashMask)
		return;
	const SRCSlot entry = SRCSlots[slot];
	if (entry.a == 0u || entry.b == 0u)
		return;
	// Phase 0 (SRCCascadeIndex 0) allocates the probes inserted this frame, phase 1 the retained ones.
	if ((entry.age != 0u) != (SRCCascadeIndex != 0u))
		return;
	int3 cell; uint cls, cascade, lod;
	const uint3 key = uint3(entry.kx, entry.ky, entry.kz);
	SRCUnpackKey(key, cell, cls, cascade, lod);
	if (cascade >= SRCCascadeCount)
	{
		SRCSlots[slot].probe = SRC_INVALID;
		return;
	}
	uint index;
	InterlockedAdd(SRCCounters[cascade], 1u, index);
	if (index >= SRC_AT(SRCProbeCapacity, cascade))
	{
		SRCSlots[slot].probe = SRC_INVALID;
		InterlockedAdd(SRCCounters[SRC_COUNTER_OVERFLOW], 1u);
		return;
	}
	const uint probe = SRC_AT(SRCProbeBase, cascade) + index;
	SRCSlots[slot].probe = probe;
	const float axisFraction = entry.sumW > 0u ? float(entry.sumWH) / (float(entry.sumW) * 255.0f) : 0.5f;
	const float axisCoordinate = (float(cell.z) + axisFraction - SRC_AXIS_OFFSET) * SRCAxisSpacing(lod);
	SRCProbeInfo[probe] = uint4(slot, SRCFindPreviousProbe(key), asuint(axisCoordinate), 0u);
}
#endif

// ------------------------------------------------------------------------------------------------------------------
// Pass 3: split tracing
// ------------------------------------------------------------------------------------------------------------------

#if SRC_PASS == 3
bool SRCSegmentCovered(float3 origin, float3 direction, float distance)
{
	if ((SRCFlags & SRC_FLAG_COVERAGE) == 0u || SRCCoverageRadius <= 0.0f)
		return false;
	const float3 end = origin + direction * distance;
	const float radiusSquared = SRCCoverageRadius * SRCCoverageRadius;
	return dot(origin - SRCCoverageCenter, origin - SRCCoverageCenter) <= radiusSquared
		&& dot(end - SRCCoverageCenter, end - SRCCoverageCenter) <= radiusSquared;
}

// Distance at which a ray from inside the coverage sphere leaves it.
float SRCCoverageExit(float3 origin, float3 direction)
{
	const float3 o = origin - SRCCoverageCenter;
	const float b = dot(o, direction);
	const float c = dot(o, o) - SRCCoverageRadius * SRCCoverageRadius;
	const float disc = b * b - c;
	return disc > 0.0f ? max(-b + sqrt(disc), 0.0f) : 0.0f;
}

// Single exit point: fxc reports X4000 (potentially uninitialized) when early returns sit inside a [branch].
float3 SRCSkyRadiance(float3 direction)
{
	float3 radiance = max(lerp(SRCSkyLower, SRCSkyUpper, saturate(direction.z * 0.5f + 0.5f)), 0.0f);
	[branch]
	if ((SRCFlags & SRC_FLAG_LIVE_SKY) != 0u)
	{
		float weight = smoothstep(0.0f, 0.06f, direction.z);
		// The directional light already supplies the sun disc.
		if (SRCLightCount > 0u && SRCLights[0].type == 0u)
			weight *= 1.0f - smoothstep(0.9995f, 0.9998f, dot(direction, -SRCSafeNormal(SRCLights[0].direction)));
		radiance = 0.0f;
		[branch]
		if (weight > 0.0f)
			radiance = max(SRCLiveSky.SampleLevel(SRCMaterialSampler, direction, 0.0f).rgb, 0.0f) * (weight * SRCLiveSkyScale);
	}
	return radiance;
}

float SRCShadowVisibility(float3 origin, float3 direction, float distance)
{
	if ((SRCFlags & SRC_FLAG_COVERAGE) != 0u && !SRCSegmentCovered(origin, direction, distance))
		return 0;
	const SSvoBvhHit shadow = SvoBvhTraceInternal(origin, direction, distance, uint2(SRCTlasCount, SRCInstanceCount), true);
	return (shadow.bHit || shadow.bIncomplete) ? 0.0f : 1.0f;
}

// Direct irradiance at a hit. The light model, attenuation and shadow test are adapted from PGEvaluateDirect
// (ProbeGITrace.hlsl) so all Probe GI methods light hits alike. Cost control: a directional light always gets its own
// shadow ray, while shadowed local lights share one shadow ray chosen by weighted reservoir sampling on their
// unshadowed luminance and reweighted by sum / chosen weight. The estimate stays unbiased and its noise is averaged by
// the per-bin history, so the trace costs at most two shadow rays per hit regardless of the light count.
float3 SRCEvaluateDirect(float3 position, float3 geometricNormal, float3 shadingNormal, inout uint random)
{
	float3 irradiance = 0;
	float reservoirSum = 0, chosenWeight = 0, chosenDistance = 0;
	float3 chosenContribution = 0, chosenDirection = 0;
	[loop]
	for (uint lightIndex = 0; lightIndex < SRCLightCount; ++lightIndex)
	{
		const SRCLight light = SRCLights[lightIndex];
		if (light.intensity <= 0.0f) continue;
		float3 towardLight = -SRCSafeNormal(light.direction);
		float distance = SRCMaxDistance;
		float attenuation = 1.0f;
		if (light.type != 0u)
		{
			const float3 delta = light.position - position;
			distance = length(delta);
			if (distance <= 1.0e-5f || light.range <= 0.0f || distance >= light.range) continue;
			towardLight = delta / distance;
			const float ratio = distance / light.range;
			const float window = saturate(1.0f - ratio * ratio * ratio * ratio);
			attenuation = window * window / max(distance * distance, 1.0e-4f);
			if (light.attenuationBulbSize > 0.0f)
			{
				const float bulb = light.attenuationBulbSize;
				const float edgeFade = saturate((1.0f - ratio) * 5.0f);
				const float normalized = edgeFade * (1.0f + bulb) / max(distance, bulb);
				attenuation = normalized * normalized;
			}
			else if (light.attenuationBulbSize < 0.0f)
				attenuation = saturate(1.0f - ratio);
			if (light.type == 2u)
			{
				const float coneCosine = dot(-towardLight, SRCSafeNormal(light.direction));
				const float cone = saturate((coneCosine - light.cosOuter) / max(light.cosInner - light.cosOuter, 1.0e-5f));
				attenuation *= cone * cone;
			}
		}
		const float cosine = saturate(dot(shadingNormal, towardLight));
		if (cosine <= 0.0f || attenuation <= 0.0f) continue;
		const float3 contribution = max(light.color, 0.0f) * (light.intensity * attenuation * cosine);
		if ((light.castsShadow & 1u) == 0u)
		{
			irradiance += contribution;
			continue;
		}
		if (light.type == 0u)
		{
			const float side = dot(geometricNormal, towardLight) >= 0.0f ? 1.0f : -1.0f;
			const float3 origin = position + geometricNormal * (side * SRCRayBias);
			irradiance += contribution * SRCShadowVisibility(origin, towardLight, max(distance - 2.0f * SRCRayBias, SRCRayBias));
			continue;
		}
		const float weight = SRCLuminance(contribution);
		if (weight <= 0.0f) continue;
		reservoirSum += weight;
		random = SRCHashMix(random + lightIndex);
		if ((random & 0xffffu) * (1.0f / 65536.0f) * reservoirSum < weight)
		{
			chosenWeight = weight;
			chosenContribution = contribution;
			chosenDirection = towardLight;
			chosenDistance = distance;
		}
	}
	[branch]
	if (chosenWeight > 0.0f)
	{
		const float side = dot(geometricNormal, chosenDirection) >= 0.0f ? 1.0f : -1.0f;
		const float3 origin = position + geometricNormal * (side * SRCRayBias);
		const float visibility = SRCShadowVisibility(origin, chosenDirection, max(chosenDistance - 2.0f * SRCRayBias, SRCRayBias));
		irradiance += chosenContribution * (visibility * reservoirSum / chosenWeight);
	}
	return irradiance;
}

bool SRCFindCachedIrradiance(uint3 key, out float3 irradiance)
{
	irradiance = 0;
	const uint h1 = SRCHash1(key), h2 = SRCHash2(key);
	// Code Modification - Split Radiance Cascades Experimental: most misses are keys that were never stored (hits on
	// surfaces that had no cascade 0 probe yet); the full table would otherwise make each of them read 16 entries.
#if (SRC_EXPERIMENTAL & SRC_EXP_CACHE_FILTER)
	const uint filterBit = h2 & SRC_CACHE_FILTER_MASK;
	if ((SRCCacheFilterRead[filterBit >> 5u] & (1u << (filterBit & 31u))) == 0u)
		return false;
#endif
	// End of Code Modification - Split Radiance Cascades Experimental
	uint slot = h1 & SRCBounceCacheMask;
	[loop]
	for (uint step = 0; step < SRC_CACHE_STEPS; ++step)
	{
		const uint4 entry = SRCBounceCacheRead[slot];
		if (entry.x == 0u)
			return false;
		if (entry.x == h1 && entry.y == h2)
		{
			irradiance = SRCDecodeCacheIrradiance(entry.zw);
			return true;
		}
		slot = (slot + 1u) & SRCBounceCacheMask;
	}
	return false;
}

// Cascade 0 irradiance (E / pi) at a hit from the bounce cache, interpolated like the gather reads probes. The hit LOD
// follows the current camera distance; when that LOD has no entries yet (the surface was last seen from another
// distance), the neighboring LODs are used instead of dropping the bounce.
float3 SRCCachedIrradiance(float3 position, float3 normal)
{
	if ((SRCFlags & SRC_FLAG_BOUNCE) == 0u)
		return 0;
	InterlockedAdd(SRCCounters[SRC_COUNTER_CACHE_LOOKUPS], 1u);
	const uint cls = SRCNormalClass(normal);
	const float3 local = SRCToLocal(position, cls);
	uint lod; float blend; bool warmNext;
	SRCSelectLod(position, lod, blend, warmNext);
	[loop]
	for (uint attempt = 0; attempt < 3u; ++attempt)
	{
		const int candidate = int(lod) + (attempt == 1u ? 1 : (attempt == 2u ? -1 : 0)); // current, coarser, finer
		if (candidate < 0 || candidate > int(SRCMaxLod))
			continue;
		const float spacing = SRCCascadeSpacing(0u, uint(candidate));
		int2 base; float2 fraction;
		SRCTangentNeighbors(local.xy, spacing, base, fraction);
		const int axisCell = SRCAxisCell(local.z, spacing);
		float3 sum = 0;
		float weightSum = 0;
		[unroll]
		for (uint corner = 0; corner < 4u; ++corner)
		{
			const int2 offset = int2(corner & 1u, corner >> 1u);
			const float2 w2 = lerp(1.0f - fraction, fraction, float2(offset));
			const float w = w2.x * w2.y;
			float3 irradiance;
			if (w > 0.0f && SRCFindCachedIrradiance(SRCPackKey(int3(base + offset, axisCell), cls, 0u, uint(candidate)), irradiance))
			{
				sum += irradiance * w;
				weightSum += w;
			}
		}
		// A partial footprint is renormalized; below a quarter of it the estimate is too lopsided and the next LOD is tried.
		if (weightSum >= 0.25f)
		{
			InterlockedAdd(SRCCounters[SRC_COUNTER_CACHE_HITS], 1u);
			return sum / weightSum;
		}
	}
	return 0;
}

// Radiance leaving a hit toward the ray origin. Material handling follows PGTraceOne (ProbeGITrace.hlsl).
bool SRCShadeHit(SSvoBvhHit hit, float3 origin, float3 direction, inout uint random, out float3 radiance)
{
	radiance = 0;
	const SSvoBvhInstance instance = svoBvhInstances[hit.instanceIndex];
	uint subset;
	const float2 meshUV = SvoBvhGetHitUV(hit.triangleSlot, hit.barycentrics, subset);
	const SSvoBvhMaterial material = svoBvhMaterials[instance.materialOffset + subset];
	const bool textured = material.emissiveAndSlice.w >= 0.0f;
	const bool cutout = (instance.flags & SVO_BVH_INSTANCE_ALPHATEST) != 0u && material.diffuseAndAlphaRef.w > 0.0f;
	if (textured && SRCMaterialTextureSize == 0u) return false;
	if (cutout && !textured) return false;
	float3 geometricNormal = SvoBvhGetHitGeometricNormal(hit);
	const bool backface = dot(geometricNormal, direction) > 0.0f;
	float3 shadingNormal = SvoBvhGetHitShadingNormal(hit, geometricNormal);
	if (backface) { geometricNormal = -geometricNormal; shadingNormal = -shadingNormal; }
	// A ray that ends on the back of an opaque surface is inside closed geometry: it carries no light.
	if (backface && !cutout)
		return true;
	const float3 position = origin + direction * hit.t;
	float3 albedo = max(material.diffuseAndAlphaRef.rgb, 0.0f);
	const float footprint = 0.05f;
	[branch]
	if (textured)
	{
		const float2 uv = meshUV * material.diffuseUvScaleOffset.xy + material.diffuseUvScaleOffset.zw;
		const float lod = SvoBvhGetHitTextureLod(hit, direction, hit.t, footprint, SRCMaterialTextureSize);
		albedo *= SvoBvhSampleMaterialAtlas(uv, material.emissiveAndSlice.w, lod).rgb;
	}
	albedo = min(albedo, 0.98f);
	const float3 direct = SRCEvaluateDirect(position, geometricNormal, shadingNormal, random) / SRC_PI;
	const float3 bounce = SRCCachedIrradiance(position + geometricNormal * SRCRayBias, shadingNormal) * clamp(SRCBounceGain, 0.0f, 0.98f);
	const bool terrainDetail = material.diffuseAndAlphaRef.w == -2.0f;
	float3 emitted = terrainDetail ? 0.0f : max(material.emissiveAndSlice.rgb, 0.0f) * max(SRCEmissionScale, 0.0f);
	[branch]
	if ((SRCFlags & SRC_FLAG_EMISSION_MAPS) != 0u && any(emitted > 0.0f))
	{
		const SRCHitMaterialMaps maps = SRCHitMaterialMapTable[instance.materialOffset + subset];
		if (maps.slices.w >= 0 && SRCMaterialTextureSize != 0u)
		{
			const float2 emissionUV = meshUV * material.diffuseUvScaleOffset.xy + material.diffuseUvScaleOffset.zw;
			const float emissionLod = SvoBvhGetHitTextureLod(hit, direction, hit.t, footprint, SRCMaterialTextureSize);
			const float4 emissionSample = SvoBvhSampleMaterialAtlas(emissionUV, float(maps.slices.w), emissionLod);
			const float gamma = maps.detailAndEmission.w;
			const float range = gamma == 1.0f ? 1.0f : pow(max(SRCLuminance(emissionSample.rgb), 1.0e-6f), gamma - 1.0f);
			emitted *= max(emissionSample.rgb * emissionSample.a * range, 0.0f);
		}
		else if (maps.slices.w == -2)
			emitted = 0.0f;
	}
	radiance = emitted + albedo * (direct + bounce);
	return true;
}

float2 SRCR2(uint index)
{
	// Plastic-number sequence: low discrepancy in 2D for any prefix length.
	return frac(float2(index * 0.7548776662f, index * 0.5698402910f) + 0.5f);
}

uint SRCMorton(uint2 p)
{
	uint x = p.x & 0xffffu, y = p.y & 0xffffu;
	x = (x | (x << 8u)) & 0x00ff00ffu; x = (x | (x << 4u)) & 0x0f0f0f0fu;
	x = (x | (x << 2u)) & 0x33333333u; x = (x | (x << 1u)) & 0x55555555u;
	y = (y | (y << 8u)) & 0x00ff00ffu; y = (y | (y << 4u)) & 0x0f0f0f0fu;
	y = (y | (y << 2u)) & 0x33333333u; y = (y | (y << 1u)) & 0x55555555u;
	return x | (y << 1u);
}

void SRCDeposit(uint cascade, float3 local, uint cls, uint lod, float3 hemisphere, uint random, float3 radiance, uint passFlag)
{
	const float spacing = SRCCascadeSpacing(cascade, lod);
	int2 base; float2 fraction;
	SRCTangentNeighbors(local.xy, spacing, base, fraction);
	// Stochastic bilinear splat: each probe sees its neighborhood with the same weights the gather reads it with.
	const float2 r = float2(random & 0xffffu, random >> 16u) * (1.0f / 65536.0f);
	const int2 offset = int2(r.x < fraction.x ? 1 : 0, r.y < fraction.y ? 1 : 0);
	const uint probe = SRCFindProbe(SRCPackKey(int3(base + offset, SRCAxisCell(local.z, SRCAxisSpacing(lod))), cls, cascade, lod));
	if (probe == SRC_INVALID)
		return;
	const uint d = SRC_AT(SRCDirections, cascade);
	const uint bin = SRCProbeBin(probe, cascade) + SRCDirectionBin(hemisphere, d);
	const uint3 fixedRadiance = uint3(min(max(radiance, 0.0f), SRCRadianceClamp) * SRC_RADIANCE_SCALE + 0.5f);
	if (any(fixedRadiance != 0u))
	{
		InterlockedAdd(SRCAccum[bin].x, fixedRadiance.x);
		InterlockedAdd(SRCAccum[bin].y, fixedRadiance.y);
		InterlockedAdd(SRCAccum[bin].z, fixedRadiance.z);
	}
	InterlockedAdd(SRCAccum[bin].w, 1u | (passFlag << 16u));
}

// Code Modification - Split Radiance Cascades Experimental: converged-bin ray skipping (bit 0).
#if (SRC_EXPERIMENTAL & SRC_EXP_CONVERGED_SKIP)
// History weight that the cascade 0 bin this ray would feed had at the end of the previous frame. Probes live in world
// space, so while the camera walks most visible bins keep their history; only bins that just entered the view are new.
// The nearest probe of the tangent cell stands for the stochastic splat target, which is close enough for a decision.
float SRCPreviousBinWeight(float3 local, uint cls, uint lod, float3 hemisphere)
{
	const float spacing = SRCCascadeSpacing(0u, lod);
	int2 base; float2 fraction;
	SRCTangentNeighbors(local.xy, spacing, base, fraction);
	const int2 nearest = base + int2(fraction.x >= 0.5f ? 1 : 0, fraction.y >= 0.5f ? 1 : 0);
	const uint probe = SRCFindProbe(SRCPackKey(int3(nearest, SRCAxisCell(local.z, SRCAxisSpacing(lod))), cls, 0u, lod));
	if (probe == SRC_INVALID)
		return 0.0f;
	const uint previousProbe = SRCProbeInfo[probe].y;
	if (previousProbe == SRC_INVALID)
		return 0.0f;
	const uint d = SRC_AT(SRCDirections, 0u);
	return asfloat(SRCPrevResolved[SRCProbeBin(previousProbe, 0u) + SRCDirectionBin(hemisphere, d)].z);
}
#endif
// End of Code Modification - Split Radiance Cascades Experimental

[numthreads(8, 8, 1)]
void SRCTraceCS(uint3 thread : SV_DispatchThreadID)
{
	const uint2 pixel = thread.xy * SRCRayStride + (SRCRayStride > 1u ? uint2(SRCFrame % SRCRayStride, (SRCFrame / SRCRayStride) % SRCRayStride) : 0u);
	if (pixel.x >= SRCWidth || pixel.y >= SRCHeight)
		return;
	const float4 position = SRCPosition.Load(int3(pixel, 0));
	const float3 normalRaw = SRCNormal.Load(int3(pixel, 0)).xyz;
	if (position.w <= 0.0f || !all(isfinite(position.xyz)) || dot(normalRaw, normalRaw) < 1.0e-8f)
		return;
	const float3 normal = SRCSafeNormal(normalRaw);
	const uint pixelHash = SRCHashMix(pixel.x | (pixel.y << 16u));
	// Inside the class crossfade a ray feeds the secondary class with the same share the gather reads it with.
	uint cls, secondaryClass; float secondaryWeight;
	SRCNormalClasses(normal, cls, secondaryClass, secondaryWeight);
	if (secondaryWeight > 0.0f && (SRCHashMix(pixelHash ^ (SRCFrame * 0x85ebca6bu)) & 0xffffu) * (1.0f / 65536.0f) < secondaryWeight)
		cls = secondaryClass;
	const float3 local = SRCToLocal(position.xyz, cls);
	uint lod; float blend; bool warmNext;
	SRCSelectLod(position.xyz, lod, blend, warmNext);
	// Rays alternate between the current LOD and the warm next LOD inside the warm band.
	if (warmNext && ((pixelHash ^ SRCFrame) & 1u) != 0u)
		lod += 1u;

	// Stratified directions: neighbors in Morton order take consecutive R2 points, and the whole pattern is rotated each
	// frame (Cranley-Patterson), so a probe's bins are covered evenly within a frame and densely over a few frames.
	const float2 rotation = frac(float2(SRCFrame * 0.6180339887f, SRCFrame * 0.4142135624f));
	const float2 u = frac(SRCR2(SRCMorton(pixel / max(SRCRayStride, 1u))) + rotation);
	const float3 hemisphere = SRCSquareToHemisphere(u);
	const float3 direction = SRCHemisphereToWorld(hemisphere, cls);
	if (dot(direction, normal) <= 0.02f)
		return;
	// Code Modification - Split Radiance Cascades Experimental: converged-bin ray skipping (bit 0).
	// A converged bin is an exponential mean over SRCHistorySamples samples; fewer new samples per frame keep its noise
	// level and only lengthen its response time, so the ray budget goes to bins that are still converging (new probes
	// at the screen edges and behind occluders while the camera moves). Never applied right after a lighting reset.
#if (SRC_EXPERIMENTAL & SRC_EXP_CONVERGED_SKIP)
	[branch]
	if ((SRCFlags & (SRC_FLAG_HISTORY | SRC_FLAG_LIGHTING_RESET)) == SRC_FLAG_HISTORY && SRCExpSkipRatio > 0.0f)
	{
		const float skipRandom = (SRCHashMix(pixelHash ^ (SRCFrame * 0x27d4eb2fu)) & 0xffffu) * (1.0f / 65536.0f);
		if (skipRandom < SRCExpSkipRatio && SRCPreviousBinWeight(local, cls, lod, hemisphere) >= SRCExpConvergedSamples)
			return;
	}
#endif
	// End of Code Modification - Split Radiance Cascades Experimental

	const float cameraDistance = length(position.xyz - SRCCamera);
	const float bias = SRCRayBias * (1.0f + cameraDistance * 0.02f);
	const float3 origin = position.xyz + normal * bias + direction * bias;
	float traceLength = SRCMaxDistance;
	const bool strict = (SRCFlags & SRC_FLAG_STRICT_COVERAGE) != 0u;
	if ((SRCFlags & SRC_FLAG_COVERAGE) != 0u && SRCCoverageRadius > 0.0f)
	{
		if (!SRCSegmentCovered(origin, direction, 0.0f))
			return;
		traceLength = min(traceLength, SRCCoverageExit(origin, direction));
	}
	const SSvoBvhHit hit = SvoBvhTrace(origin, direction, traceLength, uint2(SRCTlasCount, SRCInstanceCount));
	if (hit.bIncomplete)
		return;
	InterlockedAdd(SRCCounters[SRC_COUNTER_RAYS], 1u);

	float3 radiance = 0;
	float hitDistance = 1.0e30f;
	uint random = SRCHashMix(pixelHash + SRCFrame * 0x9e3779b9u);
	if (hit.bHit)
	{
		if (!SRCShadeHit(hit, origin, direction, random, radiance))
			return;
		hitDistance = hit.t;
	}
	else
	{
		const bool reachedLimit = traceLength < SRCMaxDistance;
		if (strict && reachedLimit)
			return; // Unknown beyond the confirmed scene: deposit nothing.
		radiance = (SRCFlags & SRC_FLAG_SKY_MISS) != 0u ? SRCSkyRadiance(direction) : 0.0f;
	}

	float intervalStart = 0.0f;
	const float lodSpacing = SRCSpacing * exp2(float(lod));
	[loop]
	for (uint cascade = 0; cascade < SRCCascadeCount; ++cascade)
	{
		const bool last = cascade + 1u == SRCCascadeCount;
		const float intervalEnd = last ? 1.0e30f : 1.6f * SRCIntervalScale * lodSpacing * exp2(2.0f * cascade);
		if (hitDistance < intervalStart)
			break;
		random = SRCHashMix(random + cascade);
		if (hitDistance < intervalEnd)
		{
			SRCDeposit(cascade, local, cls, lod, hemisphere, random, radiance, 0u);
			break;
		}
		SRCDeposit(cascade, local, cls, lod, hemisphere, random, 0.0f, 1u);
		intervalStart = intervalEnd;
	}
	InterlockedAdd(SRCCounters[SRC_COUNTER_DEPOSITS], 1u);
}
#endif

// ------------------------------------------------------------------------------------------------------------------
// Pass 4: exact-key temporal resolve
// ------------------------------------------------------------------------------------------------------------------

#if SRC_PASS == 4
groupshared uint srcResolvePrevious;

[numthreads(64, 1, 1)]
void SRCResolveCS(uint3 group : SV_GroupID, uint threadIndex : SV_GroupIndex)
{
	const uint cascade = SRCCascadeIndex;
	const uint index = group.x + group.y * 1024u;
	// No early return before the barrier: the compiler cannot prove a UAV-dependent exit is group-uniform.
	const bool active = index < min(SRCCounters[cascade], SRC_AT(SRCProbeCapacity, cascade));
	const uint probe = SRC_AT(SRCProbeBase, cascade) + index;
	if (threadIndex == 0u)
		srcResolvePrevious = active ? SRCProbeInfo[probe].y : SRC_INVALID;
	GroupMemoryBarrierWithGroupSync();
	if (!active)
		return;
	const uint previousProbe = srcResolvePrevious;
	const uint d = SRC_AT(SRCDirections, cascade);
	const uint bins = d * d;
	const uint first = SRCProbeBin(probe, cascade);
	const uint previousFirst = previousProbe != SRC_INVALID ? SRCProbeBin(previousProbe, cascade) : 0u;
	const bool top = cascade + 1u == SRCCascadeCount;
	for (uint b = threadIndex; b < bins; b += 64u)
	{
		const uint4 accumulated = SRCAccum[first + b];
		const uint count = accumulated.w & 0xffffu;
		const uint passCount = accumulated.w >> 16u;
		float3 previousRadiance = 0; float previousBeta = 1; float previousWeight = 0;
		if (previousProbe != SRC_INVALID)
		{
			SRCDecodeResolved(SRCPrevResolved[previousFirst + b], previousRadiance, previousBeta, previousWeight);
			if ((SRCFlags & SRC_FLAG_LIGHTING_RESET) != 0u)
				previousWeight = min(previousWeight, SRCHistoryResetWeight);
		}
		float3 radiance = previousRadiance; float beta = previousBeta; float weight = previousWeight;
		if (count > 0u)
		{
			float3 fresh = float3(accumulated.xyz) / (SRC_RADIANCE_SCALE * float(count));
			const float freshBeta = float(passCount) / float(count);
			// A single bright sample cannot jump a well established bin; its energy is limited relative to the history.
			if (previousWeight >= 4.0f && SRCFireflyRatio > 0.0f)
			{
				const float cap = max(SRCLuminance(previousRadiance) * SRCFireflyRatio, 0.02f);
				const float l = SRCLuminance(fresh);
				if (l > cap) fresh *= cap / l;
			}
			const float total = previousWeight + float(count);
			const float alpha = float(count) / total;
			radiance = lerp(previousRadiance, fresh, alpha);
			beta = lerp(previousBeta, freshBeta, alpha);
			weight = min(total, SRCHistorySamples);
		}
		SRCResolved[first + b] = SRCEncodeResolved(radiance, beta, weight);
		// The accumulator becomes the merged radiance store; the top cascade has nothing above it.
		if (top)
			SRCAccum[first + b] = uint4(asuint(radiance), weight > 0.0f ? 1u : 0u);
	}
}
#endif

// ------------------------------------------------------------------------------------------------------------------
// Pass 5: merge cascade n + 1 into n
// ------------------------------------------------------------------------------------------------------------------

#if SRC_PASS == 5
groupshared uint srcParentProbe[4];
groupshared float srcParentWeight[4];
groupshared float4 srcIrradianceSum[64];
groupshared float4 srcPriorSum[64]; // Sample-weighted J (rgb) and beta (a) over the probe's sampled bins.
groupshared float srcPriorWeight[64];

// Stores one cascade 0 probe in the bounce cache. A key occurs once per frame, so only distinct keys can race, and
// they only race for empty or evicted slots, which compare-exchange on word x settles. Without an empty slot or the
// key itself in the window, the entry that was refreshed longest ago (its surface left the view first) is replaced.
void SRCStoreCachedIrradiance(uint3 key, float3 irradiance)
{
	const uint h1 = SRCHash1(key), h2 = SRCHash2(key);
	const uint2 payload = SRCEncodeCacheIrradiance(irradiance, SRCFrame);
	const uint frame = SRCFrame & 0xffffu;
	// Code Modification - Split Radiance Cascades Experimental: mark the key before storing; a store that later finds no
	// slot leaves a harmless false positive.
#if (SRC_EXPERIMENTAL & SRC_EXP_CACHE_FILTER)
	const uint filterBit = h2 & SRC_CACHE_FILTER_MASK;
	InterlockedOr(SRCCacheFilter[filterBit >> 5u], 1u << (filterBit & 31u));
#endif
	// End of Code Modification - Split Radiance Cascades Experimental
	uint slot = h1 & SRCBounceCacheMask;
	uint oldestSlot = SRC_INVALID, oldestWord = 0u, oldestAge = 0u;
	[loop]
	for (uint step = 0; step < SRC_CACHE_STEPS; ++step)
	{
		const uint4 entry = SRCBounceCache[slot];
		if (entry.x == h1 && entry.y == h2)
		{
			SRCBounceCache[slot].zw = payload;
			return;
		}
		if (entry.x == 0u)
		{
			uint previous;
			InterlockedCompareExchange(SRCBounceCache[slot].x, 0u, h1, previous);
			if (previous == 0u)
			{
				SRCBounceCache[slot].yzw = uint3(h2, payload);
				return;
			}
		}
		else
		{
			const uint age = (frame - (entry.w >> 16u)) & 0xffffu;
			if (age > oldestAge)
			{
				oldestAge = age;
				oldestSlot = slot;
				oldestWord = entry.x;
			}
		}
		slot = (slot + 1u) & SRCBounceCacheMask;
	}
	// Entries refreshed this frame or the previous one belong to visible probes and are never evicted.
	if (oldestSlot == SRC_INVALID || oldestAge < 2u)
		return;
	uint previous;
	InterlockedCompareExchange(SRCBounceCache[oldestSlot].x, oldestWord, h1, previous);
	if (previous == oldestWord)
		SRCBounceCache[oldestSlot].yzw = uint3(h2, payload);
}

[numthreads(64, 1, 1)]
void SRCMergeCS(uint3 group : SV_GroupID, uint threadIndex : SV_GroupIndex)
{
	const uint cascade = SRCCascadeIndex;
	const uint index = group.x + group.y * 1024u;
	// Inactive groups still reach every barrier; they only skip the work.
	const bool active = index < min(SRCCounters[cascade], SRC_AT(SRCProbeCapacity, cascade));
	const uint probe = SRC_AT(SRCProbeBase, cascade) + (active ? index : 0u);
	const uint4 info = active ? SRCProbeInfo[probe] : uint4(0u, SRC_INVALID, 0u, 0u);
	int3 cell; uint cls, keyCascade, lod;
	SRCUnpackKey(uint3(SRCSlots[info.x].kx, SRCSlots[info.x].ky, SRCSlots[info.x].kz), cell, cls, keyCascade, lod);
	if (threadIndex < 4u && !active)
	{
		srcParentProbe[threadIndex] = SRC_INVALID;
		srcParentWeight[threadIndex] = 0.0f;
	}
	else if (threadIndex < 4u)
	{
		// Parent probes: the child's tangent cell center, interpolated bilinearly in the parent grid (weights 3/4, 1/4).
		const float spacing = SRCCascadeSpacing(cascade, lod);
		const float parentSpacing = spacing * 2.0f;
		int2 base; float2 fraction;
		SRCTangentNeighbors((float2(cell.xy) + 0.5f) * spacing, parentSpacing, base, fraction);
		const int axisCell = SRCAxisCell(asfloat(info.z), SRCAxisSpacing(lod));
		const int2 offset = int2(threadIndex & 1u, threadIndex >> 1u);
		const float2 w2 = lerp(1.0f - fraction, fraction, float2(offset));
		srcParentProbe[threadIndex] = SRCFindProbe(SRCPackKey(int3(base + offset, axisCell), cls, cascade + 1u, lod));
		srcParentWeight[threadIndex] = w2.x * w2.y;
	}
	GroupMemoryBarrierWithGroupSync();

	const uint d = SRC_AT(SRCDirections, cascade);
	const uint parentD = SRC_AT(SRCDirections, cascade + 1u);
	const uint first = SRCProbeBin(probe, cascade);

	// Near-field prior of this probe: the average J and beta of its sampled bins. A bin without enough samples of its
	// own (a probe that just entered the view) is estimated as J_mean + beta_mean * parent instead of the bare parent.
	// The bare parent assumes the whole near interval is open, which ignores nearby walls and corners and made every
	// view brighter for a while after the camera came back to it; the prior keeps the probe's typical occlusion.
	float4 priorSum = 0;
	float priorWeight = 0;
	for (uint pb = threadIndex; active && pb < d * d; pb += 64u)
	{
		float3 j; float bt, w;
		SRCDecodeResolved(SRCResolved[first + pb], j, bt, w);
		w = min(w, SRC_MERGE_CONFIDENCE * 4.0f);
		priorSum += float4(j, bt) * w;
		priorWeight += w;
	}
	srcPriorSum[threadIndex] = priorSum;
	srcPriorWeight[threadIndex] = priorWeight;
	GroupMemoryBarrierWithGroupSync();
	[unroll]
	for (uint priorStride = 32u; priorStride > 0u; priorStride >>= 1u)
	{
		if (threadIndex < priorStride)
		{
			srcPriorSum[threadIndex] += srcPriorSum[threadIndex + priorStride];
			srcPriorWeight[threadIndex] += srcPriorWeight[threadIndex + priorStride];
		}
		GroupMemoryBarrierWithGroupSync();
	}
	const bool hasPrior = srcPriorWeight[0] >= SRC_MERGE_CONFIDENCE;
	// The gather fades probes by how much they were actually traced (probes on the far side of a surface edge exist
	// for the B-spline footprint but receive few rays of their own).
	if (threadIndex == 0u && active)
		SRCProbeInfo[probe].w = asuint(srcPriorWeight[0]);
	const float4 prior = hasPrior ? srcPriorSum[0] / srcPriorWeight[0] : float4(0, 0, 0, 1);

	float4 irradiance = 0;
	for (uint b = threadIndex; active && b < d * d; b += 64u)
	{
		const uint2 coordinate = uint2(b % d, b / d);
		float3 parentRadiance = 0;
		float parentWeight = 0;
		[unroll]
		for (uint p = 0; p < 4u; ++p)
		{
			const uint parent = srcParentProbe[p];
			if (parent == SRC_INVALID || srcParentWeight[p] <= 0.0f)
				continue;
			const uint parentFirst = SRCProbeBin(parent, cascade + 1u);
			float3 sum = 0;
			float valid = 0;
			[unroll]
			for (uint c = 0; c < 4u; ++c)
			{
				const uint2 child = coordinate * 2u + uint2(c & 1u, c >> 1u);
				const uint4 merged = SRCAccum[parentFirst + child.y * parentD + child.x];
				if (merged.w != 0u)
				{
					sum += asfloat(merged.xyz);
					valid += 1.0f;
				}
			}
			// Code Modification - SRC Parent Sample Weight: Future idea, not implemented.
			// TODO: Weight each parent probe by how many rays it has received, not only by its position. Today a parent that
			// just entered the view with a handful of deposits gets the same bilinear share (3/4 or 1/4 per axis) as a
			// converged neighbour, so its noise flows straight into every child bin and shows as trembling.
			//  - Weight per parent: srcParentWeight[p] * saturate(parentSamples / SRC_MERGE_CONFIDENCE), where parentSamples is
			//    the parent's sample weight (the w that SRCMergeCS stores in SRCProbeInfo[probe].w when the parent cascade was
			//    merged), read once per parent in the threadIndex < 4 setup and kept in groupshared next to srcParentWeight.
			//  - Keep the existing rules: skip invalid parents and parents with no valid sub-bin, and divide by the summed
			//    weight (parentWeight) so the result stays normalized; when every parent is weak, fall back to the plain
			//    positional weights so a newly seen area still receives far light.
			//  - Cost: one extra load per parent per probe and one multiply per bin; expected near zero, to be measured.
			//  - Gate it with a new CVar (e_ti_SRC_ParentSampleWeight, 0 = current path, 1 = sample-weighted) passed as a
			//    constant, so 0 runs exactly the code below.
			//  - Test: ABBA (0, 1, 1, 0) at 4K with a fixed camera: per-pixel flicker P95 over 120 frames, a pose-return test
			//    (turn away and back, compare to the converged image), and SRC pass GPU ms. Keep it only if flicker drops
			//    without darkening or delaying newly revealed areas.
			// End of Code Modification - SRC Parent Sample Weight
			if (valid > 0.0f)
			{
				parentRadiance += sum / valid * srcParentWeight[p];
				parentWeight += srcParentWeight[p];
			}
		}
		float3 radiance, ownRadiance; float beta, weight;
		SRCDecodeResolved(SRCResolved[first + b], ownRadiance, beta, weight);
		const bool parentValid = parentWeight > 1.0e-3f;
		if (parentValid)
			parentRadiance /= parentWeight;
		// Estimate from the probe prior; without parent data the far part is unknown and only J_mean remains.
		const float3 priorRadiance = prior.rgb + prior.a * parentRadiance;
		const bool priorValid = hasPrior || parentValid;
		bool valid = true;
		if (weight > 0.0f)
		{
			radiance = ownRadiance + beta * parentRadiance;
			// A bin with only a few samples leans on the prior, which averages many more rays. This trades a little
			// bias in the first frames against per-bin noise that would show as speckles along the screen edge while
			// the camera pans.
			if (priorValid)
				radiance = lerp(priorRadiance, radiance, saturate(weight / SRC_MERGE_CONFIDENCE));
		}
		else if (priorValid)
			radiance = priorRadiance;
		else
		{
			radiance = 0;
			valid = false;
		}
		SRCAccum[first + b] = uint4(asuint(radiance), valid ? 1u : 0u);
		if (cascade == 0u && valid)
		{
			const float cosine = SRCBinDirection(b, d).z;
			irradiance += float4(radiance * cosine, cosine);
		}
	}
	if (cascade != 0u)
		return;
	// Cascade 0: cosine-weighted mean around the class axis (E / pi), stored in the bounce cache for later ray hits.
	srcIrradianceSum[threadIndex] = irradiance;
	GroupMemoryBarrierWithGroupSync();
	[unroll]
	for (uint stride = 32u; stride > 0u; stride >>= 1u)
	{
		if (threadIndex < stride)
			srcIrradianceSum[threadIndex] += srcIrradianceSum[threadIndex + stride];
		GroupMemoryBarrierWithGroupSync();
	}
	if (threadIndex == 0u && active)
	{
		const float4 total = srcIrradianceSum[0];
		float fullCosine = 0;
		for (uint b = 0; b < d * d; ++b)
			fullCosine += SRCBinDirection(b, d).z;
		const float coverage = total.w / max(fullCosine, 1.0e-4f);
		if (SRCBounceCacheMask != 0u && coverage >= SRC_CACHE_MIN_COVERAGE)
			SRCStoreCachedIrradiance(uint3(SRCSlots[info.x].kx, SRCSlots[info.x].ky, SRCSlots[info.x].kz), total.rgb / total.w);
	}
}
#endif

// ------------------------------------------------------------------------------------------------------------------
// Pass 6: per-pixel gather
// ------------------------------------------------------------------------------------------------------------------

#if SRC_PASS == 6 || SRC_PASS == 8
groupshared float3 srcBinDirections[256];

float3 SRCDebugColor(uint value)
{
	const float3 palette[6] = { float3(1, 0.2f, 0.2f), float3(0.2f, 1, 0.2f), float3(0.2f, 0.4f, 1), float3(1, 1, 0.2f), float3(1, 0.2f, 1), float3(0.2f, 1, 1) };
	return palette[value % 6u];
}

float3 SRCGatherLod(float3 position, float3 normal, uint cls, uint lod, out float coverage, out float historyWeight)
{
	coverage = 0;
	historyWeight = 0;
	const float spacing = SRCCascadeSpacing(0u, lod);
	const float3 local = SRCToLocal(position, cls);
	int2 center; float2 w0[3];
	SRCSplineNeighbors(local.xy, spacing, center, w0);
	const int axisCell = SRCAxisCell(local.z, spacing);
	const uint d = SRC_AT(SRCDirections, 0u);
	const uint bins = min(d * d, 256u);
	float3 sum = 0;
	float weightSum = 0, footprint = 0;
	[loop]
	for (uint k = 0; k < 9u; ++k)
	{
		const int2 offset = int2(k % 3u, k / 3u) - 1;
		float w = w0[k % 3u].x * w0[k / 3u].y;
		if (w <= 1.0e-4f)
			continue;
		const uint probe = SRCFindProbe(SRCPackKey(int3(center + offset, axisCell), cls, 0u, lod));
		if (probe == SRC_INVALID)
			continue;
		const uint4 info = SRCProbeInfo[probe];
		footprint += w;
		// Probes that inherit a different surface height inside the same axis cell (steps, ledges) fade out, and so
		// do probes that received few rays of their own.
		const float planeDistance = abs(asfloat(info.z) - local.z) / spacing;
		w *= 1.0f / (1.0f + SRCPlaneFalloff * planeDistance * planeDistance);
		w *= saturate(asfloat(info.w) / (SRC_MERGE_CONFIDENCE * 4.0f));
		const uint first = SRCProbeBin(probe, 0u);
		float3 lobe = 0;
		float lobeWeight = 0;
		for (uint b = 0; b < bins; ++b)
		{
			const uint4 merged = SRCAccum[first + b];
			if (merged.w == 0u)
				continue;
			const float cosine = saturate(dot(normal, srcBinDirections[b]));
			lobe += asfloat(merged.xyz) * cosine;
			lobeWeight += cosine;
		}
		if (lobeWeight <= 1.0e-4f)
			continue;
		float3 radianceUnused; float betaUnused; float weightOfFirst;
		SRCDecodeResolved(SRCResolved[first], radianceUnused, betaUnused, weightOfFirst);
		sum += lobe / lobeWeight * w;
		weightSum += w;
		historyWeight += weightOfFirst * w;
	}
	// Coverage counts the footprint that has probes at all, so a well traced surface reads as fully covered.
	coverage = saturate(footprint) * saturate(weightSum / max(footprint, 1.0e-4f) * 2.0f);
	if (weightSum <= 1.0e-4f)
		return 0;
	historyWeight /= weightSum;
	return sum / weightSum;
}

// Irradiance of one class with the distance LOD crossfade.
float3 SRCGatherClass(float3 position, float3 normal, uint cls, uint lod, float blend, out float coverage, out float history)
{
	// The bin table is in the class hemisphere frame, so the receiver normal is brought into that frame instead.
	const float3 localNormal = SRCWorldToHemisphere(normal, cls);
	float3 irradiance = SRCGatherLod(position, localNormal, cls, lod, coverage, history);
	[branch]
	if (blend > 0.0f)
	{
		float nextCoverage, nextHistory;
		const float3 next = SRCGatherLod(position, localNormal, cls, lod + 1u, nextCoverage, nextHistory);
		// Blend only toward a LOD that has data; otherwise keep the current one.
		const float t = blend * saturate(nextCoverage * 2.0f);
		irradiance = lerp(irradiance, next, t);
		coverage = lerp(coverage, nextCoverage, t);
		history = lerp(history, nextHistory, t);
	}
	return irradiance;
}

// Shared by the gather passes: the group loads the cascade 0 direction table; the class swizzle is applied per pixel.
void SRCLoadBinDirections(uint threadIndex)
{
	const uint d = SRC_AT(SRCDirections, 0u);
	const uint bins = min(d * d, 256u);
	for (uint b = threadIndex; b < bins; b += 64u)
		srcBinDirections[b] = SRCBinDirection(b, d);
	GroupMemoryBarrierWithGroupSync();
}

struct SRCGatherResult
{
	float3 irradiance; // E / pi before the G-buffer AO
	float coverage;
	float history;
	float ao;
	uint lod;
	float blend;
	uint cls, secondaryClass;
	float secondaryWeight;
};

// Irradiance of one G-buffer pixel from the probe field; false for pixels without a surface.
bool SRCGatherPixel(uint2 pixel, out SRCGatherResult r)
{
	r = (SRCGatherResult)0;
	const float4 position = SRCPosition.Load(int3(pixel, 0));
	const float4 normalAO = SRCNormal.Load(int3(pixel, 0));
	if (position.w <= 0.0f || !all(isfinite(position.xyz)) || dot(normalAO.xyz, normalAO.xyz) < 1.0e-8f)
		return false;
	const float3 normal = SRCSafeNormal(normalAO.xyz);
	r.ao = normalAO.w;
	SRCNormalClasses(normal, r.cls, r.secondaryClass, r.secondaryWeight);
	bool warmNext;
	SRCSelectLod(position.xyz, r.lod, r.blend, warmNext);
	r.irradiance = SRCGatherClass(position.xyz, normal, r.cls, r.lod, r.blend, r.coverage, r.history);
	[branch]
	if (r.secondaryWeight > 0.0f)
	{
		float secondaryCoverage, secondaryHistory;
		const float3 secondary = SRCGatherClass(position.xyz, normal, r.secondaryClass, r.lod, r.blend, secondaryCoverage, secondaryHistory);
		// A secondary class without probes yet (just inserted) does not pull the result toward black.
		const float t = r.secondaryWeight * saturate(secondaryCoverage * 2.0f);
		r.irradiance = lerp(r.irradiance, secondary, t);
		r.coverage = lerp(r.coverage, secondaryCoverage, t);
		r.history = lerp(r.history, secondaryHistory, t);
	}
	return true;
}

#if SRC_PASS == 6
// Code Modification - Split Radiance Cascades Experimental: joint-bilateral upsample of the half-resolution gather (bit 2).
#if (SRC_EXPERIMENTAL & SRC_EXP_HALF_GATHER)
// The probe field is a C1 B-spline over probes spaced several pixels apart, so between two gathered pixels of the same
// surface it is close to linear and bilinear interpolation reproduces it. Neighbors are trusted only on the receiver's
// own plane with a similar normal; where fewer than half of them qualify (silhouettes, creases, thin props), the
// pixel is gathered at full resolution, so edges are never blurred across surfaces. Even pixels are the gathered ones.
float4 SRCUpsampleGather(uint2 pixel)
{
	const float4 position = SRCPosition.Load(int3(pixel, 0));
	const float4 normalAO = SRCNormal.Load(int3(pixel, 0));
	if (position.w <= 0.0f || !all(isfinite(position.xyz)) || dot(normalAO.xyz, normalAO.xyz) < 1.0e-8f)
		return 0;
	const float3 normal = SRCSafeNormal(normalAO.xyz);
	const uint2 base = pixel >> 1u;
	const float2 fraction = float2(pixel & 1u) * 0.5f;
	// Accepted distance from the receiver plane: 1 cm plus 1 % of the camera distance (the G-buffer depth precision).
	const float tolerance = 0.01f + 0.01f * length(position.xyz - SRCCamera);
	float4 sum = 0;
	float weightSum = 0, bilinearSum = 0;
	[unroll]
	for (uint k = 0; k < 4u; ++k)
	{
		const uint2 offset = uint2(k & 1u, k >> 1u);
		const float2 axisWeight = lerp(1.0f - fraction, fraction, float2(offset));
		const float bilinear = axisWeight.x * axisWeight.y;
		const uint2 source = (base + offset) * 2u;
		if (bilinear <= 0.0f || source.x >= SRCWidth || source.y >= SRCHeight)
			continue;
		bilinearSum += bilinear;
		const float4 sourcePosition = SRCPosition.Load(int3(source, 0));
		const float3 sourceNormal = SRCNormal.Load(int3(source, 0)).xyz;
		if (sourcePosition.w <= 0.0f || !all(isfinite(sourcePosition.xyz)) || dot(sourceNormal, sourceNormal) < 1.0e-8f)
			continue;
		const float normalWeight = pow(saturate(dot(normal, SRCSafeNormal(sourceNormal))), 8.0f);
		const float planeWeight = saturate(1.0f - abs(dot(normal, sourcePosition.xyz - position.xyz)) / tolerance);
		const float w = bilinear * normalWeight * planeWeight;
		sum += SRCGatherLow.Load(int3(base + offset, 0)) * w;
		weightSum += w;
	}
	if (weightSum < 0.5f * bilinearSum)
	{
		SRCGatherResult r;
		if (!SRCGatherPixel(pixel, r))
			return 0;
		return float4(r.irradiance * saturate(r.ao), r.coverage);
	}
	const float4 value = sum / weightSum;
	return float4(value.rgb * saturate(normalAO.w), value.a);
}
#endif
// End of Code Modification - Split Radiance Cascades Experimental

[numthreads(8, 8, 1)]
void SRCGatherCS(uint3 thread : SV_DispatchThreadID, uint threadIndex : SV_GroupIndex)
{
	SRCLoadBinDirections(threadIndex);
	const uint2 pixel = thread.xy;
	if (pixel.x >= SRCWidth || pixel.y >= SRCHeight)
		return;
#if (SRC_EXPERIMENTAL & SRC_EXP_HALF_GATHER)
	[branch]
	if (SRCDebugMode == 0u)
	{
		SRCOutput[pixel] = SRCUpsampleGather(pixel);
		return;
	}
#endif
	SRCGatherResult r;
	if (!SRCGatherPixel(pixel, r))
	{
		SRCOutput[pixel] = 0;
		return;
	}
	[branch]
	if (SRCDebugMode != 0u)
	{
		float3 irradiance = r.irradiance;
		if (SRCDebugMode == 2u) irradiance = r.coverage.xxx;
		// Mode 1 keeps the irradiance itself, without AO and with full coverage, to inspect the probe field alone.
		else if (SRCDebugMode == 3u) irradiance = SRCDebugColor(r.lod) * lerp(0.4f, 1.0f, r.blend);
		else if (SRCDebugMode == 4u) irradiance = lerp(float3(1, 0, 0), float3(0, 1, 0), saturate(r.history / max(SRCHistorySamples, 1.0f)));
		else if (SRCDebugMode == 5u) irradiance = lerp(SRCDebugColor(r.cls), SRCDebugColor(r.secondaryClass), r.secondaryWeight);
		SRCOutput[pixel] = float4(irradiance, 1.0f);
		return;
	}
	SRCOutput[pixel] = float4(r.irradiance * saturate(r.ao), r.coverage);
}
#endif

// Code Modification - Split Radiance Cascades Experimental: half-resolution gather (bit 2), every other pixel per axis.
#if SRC_PASS == 8
[numthreads(8, 8, 1)]
void SRCGatherLowCS(uint3 thread : SV_DispatchThreadID, uint threadIndex : SV_GroupIndex)
{
	SRCLoadBinDirections(threadIndex);
	const uint2 pixel = thread.xy * 2u;
	if (pixel.x >= SRCWidth || pixel.y >= SRCHeight)
		return;
	SRCGatherResult r;
	SRCGatherLowOut[thread.xy] = SRCGatherPixel(pixel, r) ? float4(r.irradiance, r.coverage) : 0.0f;
}
#endif
// End of Code Modification - Split Radiance Cascades Experimental
#endif
// End of Code Modification - Split Radiance Cascades
