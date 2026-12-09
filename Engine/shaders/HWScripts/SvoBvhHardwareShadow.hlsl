// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - RT Sun Shadows: Ray traced sun visibility near the camera for the shadow mask (r_ShadowsSunMode 2).
// Same root layout and scene records as SvoBvhHardwareAO.hlsl (CSvoBvhHardwareAOPass); host: RayTracing/RayTracedShadows.inl.
// Each entry point is compiled with its own RT_SHADOW_PASS_* define so every pass declares exactly the views it binds.

// Scene records, views and alpha test: same layout as SvoBvhHardwareAO.hlsl.
struct SSvoBvhInstance
{
	float4 worldToObject0;
	float4 worldToObject1;
	float4 worldToObject2;
	float4 objectToWorld0;
	float4 objectToWorld1;
	float4 objectToWorld2;
	uint   nodeOffset;
	uint   triOffset;
	uint   instanceId;
	uint   flags;
	uint   materialOffset;
	uint   meshIndex;
	uint   pad1;
	uint   pad2;
};

struct SSvoBvhMaterial
{
	float4 diffuseAndAlphaRef;
	float4 emissiveAndSlice;
	float4 specularAndSmoothness;
	float4 diffuseUvScaleOffset;
};

RaytracingAccelerationStructure   g_scene          : register(t0);
StructuredBuffer<SSvoBvhInstance> g_instances      : register(t1);
StructuredBuffer<float4>          g_triangles      : register(t2);
StructuredBuffer<uint2>           g_attributes     : register(t3);
StructuredBuffer<SSvoBvhMaterial> g_materials      : register(t4);
Texture2DArray<float4>            g_materialAtlas0 : register(t9);
Texture2DArray<float4>            g_materialAtlas1 : register(t10);
Texture2DArray<float4>            g_materialAtlas2 : register(t11);
SamplerState                      g_linearWrap     : register(s0);

float2 UnpackUV(uint nPacked)
{
	return f16tof32(uint2(nPacked & 0xFFFFu, nPacked >> 16));
}

// Same decision as AlphaTestPasses of SvoBvhHardwareAO.hlsl and SvoBvhHardwareTrace.hlsl, so every ray consumer cuts the same holes.
bool AlphaTestPasses(uint nInstance, uint nPrimitive, float2 vBarycentrics)
{
	SSvoBvhInstance instance = g_instances[nInstance];
	uint nSlot = instance.triOffset + nPrimitive;
	uint nSubset = asuint(g_triangles[nSlot * 3 + 0].w);
	SSvoBvhMaterial material = g_materials[instance.materialOffset + nSubset];

	if (material.diffuseAndAlphaRef.a > 1.0f)
		return false;
	if (material.diffuseAndAlphaRef.a <= 0.0f || material.emissiveAndSlice.a < 0.0f)
		return true;

	uint nBasePacked = asuint(g_triangles[nSlot * 3 + 1].w);
	float2 vBase = float2(int2(nBasePacked << 16, nBasePacked) >> 16);
	float w0 = 1.0f - vBarycentrics.x - vBarycentrics.y;
	float2 vUV = vBase
	             + UnpackUV(g_attributes[nSlot * 3 + 0].x) * w0
	             + UnpackUV(g_attributes[nSlot * 3 + 1].x) * vBarycentrics.x
	             + UnpackUV(g_attributes[nSlot * 3 + 2].x) * vBarycentrics.y;

	uint nCode = (uint)material.emissiveAndSlice.a;
	uint nArray = (nCode >> 10) & 3u;
	vUV = vUV * material.diffuseUvScaleOffset.xy + material.diffuseUvScaleOffset.zw;
	float3 vTC = float3(vUV, float(nCode & 1023u));
	float fLod = float(nCode >> 12);
	float fAlpha;
	if (nArray == 0)
		fAlpha = g_materialAtlas0.SampleLevel(g_linearWrap, vTC, fLod).a;
	else if (nArray == 1)
		fAlpha = g_materialAtlas1.SampleLevel(g_linearWrap, vTC, fLod).a;
	else
		fAlpha = g_materialAtlas2.SampleLevel(g_linearWrap, vTC, fLod).a;
	return fAlpha >= material.diffuseAndAlphaRef.a;
}

cbuffer SRtShadowConstants : register(b0)
{
	float4 g_screenToWorld0;
	float4 g_screenToWorld1;
	float4 g_screenToWorld2;
	float4 g_cameraPos;     // w far clip
	uint4  g_sizes;         // xy full, zw traced
	uint4  g_params0;       // x full resolution trace, y instance mask without terrain, zw tile count
	float4 g_params1;       // x minimum ray offset (m), y ray length, z terrain ray start, w tan of the sun half angle
	float4 g_sunDirection;  // xyz toward the sun
	float4 g_params2;       // x pixels per radian, y traced range, z fade width, w radius of the complete scene
	float4 g_params3;       // x 1 when vegetation or characters are left out of the scene, y maximum ray offset (m), z terrain grid step (m)
};
cbuffer SRtShadowDispatch : register(b1) { uint4 g_dispatch; };  // TraceCS: x 0 coarse, 1 refine. FilterCS: x 0 horizontal, 1 vertical.

Texture2D<float>  g_linearDepth : register(t5);   // full resolution, linear depth / far (R32F)
Texture2D<float4> g_normals     : register(t6);   // GBuffer A, world space normal in xyz

static const uint  kTerrainMask = 0x02u;          // eSvoBvhHardwareMask_Terrain
static const float kTileEmpty = 0.0;              // nothing traced in the tile: sky, out of range or facing away only
static const float kTileLit = 1.0;
static const float kTileShadowed = 2.0;
static const float kTileMixed = 3.0;              // lit and shadowed rays in the tile
static const float kHitFacingAway = -1.0;
static const float kHitNotTraced = -2.0;
static const uint  kTileSize = 8;
static const float kMaxFilterRadius = 16.0;       // traced pixels
static const float kExitScale = 256.0;            // metres stored in the 8 bit output

uint2  FullSize()   { return g_sizes.xy; }
uint2  TraceSize()  { return g_sizes.zw; }
uint   TraceScale() { return g_params0.x != 0 ? 1u : 2u; }
// Fixed position in the 2x2 cell: no rotation over frames, so the result does not change while nothing moves.
uint2  TracedPixel(uint2 cell) { return min(cell * TraceScale(), FullSize() - 1); }
float  CellDepth(uint2 cell)   { return g_linearDepth.Load(int3(TracedPixel(cell), 0)); }
float3 WorldPosition(float2 pixel, float depth)
{
	const float4 v = float4(pixel * depth, depth, 1.0);
	return float3(dot(g_screenToWorld0, v), dot(g_screenToWorld1, v), dot(g_screenToWorld2, v));
}
float3 DecodeNormal(float4 g) { return normalize(g.xyz * 2.0 - 1.0); }

#if defined(RT_SHADOW_PASS_TRACE)
RWTexture2D<float2> g_raw      : register(u0);  // traced resolution
RWTexture2D<float>  g_refined  : register(u1);  // full resolution, bound only when the trace is half resolution
RWTexture2D<float2> g_tiles    : register(u2);
Texture2D<float2>   g_tilesIn  : register(t13); // refine pass: the tiles of the coarse pass

// Shorter difference on each axis that has a neighbour: never across the screen border (zero vector) and rarely across a
// depth edge. A degenerate cross product falls back to the shading normal.
float3 GeometricNormal(uint2 pixel, float3 position, float3 shadingNormal)
{
	const uint2 last = FullSize() - 1;
	float3 dx = 0.0, dy = 0.0;
	if (pixel.x < last.x)
		dx = WorldPosition(float2(pixel.x + 1, pixel.y) + 0.5, g_linearDepth.Load(int3(pixel.x + 1, pixel.y, 0))) - position;
	if (pixel.x > 0)
	{
		const float3 left = position - WorldPosition(float2(pixel.x - 1, pixel.y) + 0.5, g_linearDepth.Load(int3(pixel.x - 1, pixel.y, 0)));
		if (pixel.x == last.x || dot(left, left) < dot(dx, dx))
			dx = left;
	}
	if (pixel.y < last.y)
		dy = WorldPosition(float2(pixel.x, pixel.y + 1) + 0.5, g_linearDepth.Load(int3(pixel.x, pixel.y + 1, 0))) - position;
	if (pixel.y > 0)
	{
		const float3 up = position - WorldPosition(float2(pixel.x, pixel.y - 1) + 0.5, g_linearDepth.Load(int3(pixel.x, pixel.y - 1, 0)));
		if (pixel.y == last.y || dot(up, up) < dot(dy, dy))
			dy = up;
	}
	const float3 c = cross(dy, dx);
	const float lengthSquared = dot(c, c);
	if (lengthSquared < 1e-14)
		return shadingNormal;
	const float3 n = c * rsqrt(lengthSquared);
	return dot(n, g_cameraPos.xyz - position) < 0.0 ? -n : n;
}

// Offset = minimum + projected pixel size, wider at grazing sun angles, capped so contact shadows stay attached.
float3 ShadowRayOrigin(float3 position, float3 geometricNormal, float distance)
{
	const float pixelMetres = distance / g_params2.x;
	const float cosSun = saturate(dot(geometricNormal, g_sunDirection.xyz));
	const float grazing = min(sqrt(1.0 - cosSun * cosSun) / max(cosSun, 0.05), 4.0);
	return position + geometricNormal * min(g_params1.x + pixelMetres * (1.0 + grazing), g_params3.y);
}

// Runs to the closest accepted hit: the penumbra width needs the nearest occluder, not any occluder.
bool TraceClosestOccluder(RayDesc ray, uint mask, out float hitT)
{
	RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
	query.TraceRayInline(g_scene, RAY_FLAG_NONE, mask, ray);
	while (query.Proceed())
	{
		if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE
		    && AlphaTestPasses(query.CandidateInstanceID(), query.CandidatePrimitiveIndex(), query.CandidateTriangleBarycentrics()))
			query.CommitNonOpaqueTriangleHit();
	}
	hitT = 0.0;
	if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
		return false;
	hitT = query.CommittedRayT();
	return true;
}

// x visibility, y as in section 10.1.
float2 TraceShadowPixel(uint2 pixel)
{
	const float depth = g_linearDepth.Load(int3(pixel, 0));
	if (depth >= 1.0)
		return float2(1.0, kHitNotTraced);
	const float3 position = WorldPosition(float2(pixel) + 0.5, depth);
	const float distance = length(position - g_cameraPos.xyz);
	if (distance > g_params2.y)
		return float2(1.0, kHitNotTraced);
	const float3 normal = GeometricNormal(pixel, position, DecodeNormal(g_normals.Load(int3(pixel, 0))));
	if (dot(normal, g_sunDirection.xyz) <= 0.0)
		return float2(0.0, kHitFacingAway);                     // unlit by the sun anyway: no ray

	RayDesc ray;
	ray.Origin = ShadowRayOrigin(position, normal, distance);
	ray.Direction = g_sunDirection.xyz;                         // sun centre: deterministic
	ray.TMin = 0.0;
	ray.TMax = g_params1.y;
	float hitT;
	bool bHit = TraceClosestOccluder(ray, g_params0.y, hitT);
	// The coarse terrain grid deviates from the real terrain by up to about half its step, so the terrain ray starts where the
	// sun ray has risen that height above the receiver's plane: short at high sun on flat ground, up to params1.z (8 m) at
	// grazing angles. It is searched only up to the object hit, so it wins whenever it is the nearer occluder.
	const float sinRise = saturate(dot(normal, g_sunDirection.xyz));
	const float tanRise = sinRise / max(sqrt(1.0 - sinRise * sinRise), 1e-3);
	RayDesc terrainRay = ray;
	terrainRay.TMin = clamp(0.5 * g_params3.z / max(tanRise, 0.05), 0.5, g_params1.z);
	terrainRay.TMax = bHit ? hitT : ray.TMax;
	float terrainT;
	[branch] if (terrainRay.TMax > terrainRay.TMin && TraceClosestOccluder(terrainRay, kTerrainMask, terrainT))
	{
		bHit = true;
		hitT = terrainT;
	}
	return bHit ? float2(0.0, max(hitT, 1e-3)) : float2(1.0, 0.0);
}

// An edge can sit on a tile border, so a tile is refined when it is mixed or its 3x3 neighbourhood holds lit and shadowed tiles.
bool TileNeedsRefine(int2 tile)
{
	bool bLit = false, bShadowed = false;
	[unroll] for (int ty = -1; ty <= 1; ++ty)
	[unroll] for (int tx = -1; tx <= 1; ++tx)
	{
		const float c = g_tilesIn.Load(int3(clamp(tile + int2(tx, ty), 0, int2(g_params0.zw) - 1), 0)).x;
		bLit = bLit || c == kTileLit || c == kTileMixed;
		bShadowed = bShadowed || c == kTileShadowed || c == kTileMixed;
	}
	return bLit && bShadowed;
}

groupshared uint gs_anyLit;
groupshared uint gs_anyShadowed;
groupshared uint gs_maxHit;

[numthreads(8, 8, 1)]
void TraceCS(uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint gi : SV_GroupIndex)
{
	// Refine pass, dispatched over full-resolution pixels. g_dispatch is uniform, so whole groups leave before any barrier.
	[branch] if (g_dispatch.x == 1u)
	{
		const uint2 pixel = id.xy;
		if (any(pixel >= FullSize()) || all(pixel == TracedPixel(pixel >> 1)))
			return;                                                 // outside, or written by the coarse pass
		const int2 tile = int2((pixel >> 1) / kTileSize);
		g_refined[pixel] = TileNeedsRefine(tile) ? TraceShadowPixel(pixel).x : -1.0;
		return;
	}

	if (gi == 0) { gs_anyLit = 0; gs_anyShadowed = 0; gs_maxHit = 0; }
	GroupMemoryBarrierWithGroupSync();

	const uint2 cell = id.xy;
	if (all(cell < TraceSize()))
	{
		const uint2 pixel = TracedPixel(cell);
		const float2 raw = TraceShadowPixel(pixel);
		g_raw[cell] = raw;
		if (TraceScale() == 2u)
			g_refined[pixel] = raw.y >= 0.0 ? raw.x : -1.0;        // the coarse sample is exact at its own pixel
		if (raw.y > 0.0)
		{
			InterlockedOr(gs_anyShadowed, 1u);
			InterlockedMax(gs_maxHit, asuint(raw.y));               // positive floats keep their order as uints
		}
		else if (raw.y == 0.0)
			InterlockedOr(gs_anyLit, 1u);
	}

	GroupMemoryBarrierWithGroupSync();
	if (gi == 0)
	{
		const float tileClass = gs_anyLit != 0 ? (gs_anyShadowed != 0 ? kTileMixed : kTileLit) : (gs_anyShadowed != 0 ? kTileShadowed : kTileEmpty);
		g_tiles[gid.xy] = float2(tileClass, asfloat(gs_maxHit));
	}
}
#endif // RT_SHADOW_PASS_TRACE

#if defined(RT_SHADOW_PASS_BLOCKER)
Texture2D<float2>  g_rawIn   : register(t12);
Texture2D<float2>  g_tilesIn : register(t13);
RWTexture2D<float> g_radius  : register(u1);   // penumbra radius in traced pixels

static const float2 kPoisson[12] =
{
	float2(-0.326, -0.406), float2(-0.840, -0.074), float2(-0.696,  0.457), float2(-0.203,  0.621),
	float2( 0.962, -0.195), float2( 0.473, -0.480), float2( 0.519,  0.767), float2( 0.185, -0.893),
	float2( 0.507,  0.064), float2( 0.896,  0.412), float2(-0.322, -0.933), float2(-0.792, -0.598)
};

// Only pixels whose 3x3 tile neighbourhood holds lit and shadowed rays get a radius. Radius = mean distance of the occluded
// samples * tan(half angle), converted to traced pixels at this view depth.
[numthreads(8, 8, 1)]
void BlockerCS(uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID)
{
	const uint2 cell = id.xy;
	if (any(cell >= TraceSize()))
		return;

	bool bHasLit = false, bHasShadowed = false;
	float maxHit = 0.0;
	[unroll] for (int ty = -1; ty <= 1; ++ty)
	[unroll] for (int tx = -1; tx <= 1; ++tx)
	{
		const float2 t = g_tilesIn.Load(int3(clamp(int2(gid.xy) + int2(tx, ty), 0, int2(g_params0.zw) - 1), 0));
		bHasLit = bHasLit || t.x == kTileLit || t.x == kTileMixed;
		bHasShadowed = bHasShadowed || t.x == kTileShadowed || t.x == kTileMixed;
		maxHit = max(maxHit, t.y);
	}
	const float depth = CellDepth(cell);
	if (!(bHasLit && bHasShadowed) || depth >= 1.0)
	{
		g_radius[cell] = 0.0;
		return;
	}

	const float viewDepth = max(depth * g_cameraPos.w, 1e-3);
	const float pixelsPerMetre = g_params2.x / (viewDepth * float(TraceScale()));
	const float searchRadius = min(maxHit * g_params1.w * pixelsPerMetre, kMaxFilterRadius);
	if (searchRadius < 0.5)
	{
		g_radius[cell] = 0.0;
		return;
	}

	// Fixed per-cell rotation, constant over frames.
	const float angle = frac(sin(dot(float2(cell), float2(12.9898, 78.233))) * 43758.5453) * 6.28318530718;
	const float2x2 rotation = float2x2(cos(angle), -sin(angle), sin(angle), cos(angle));
	// Only occluded samples of the same surface count: a hit distance seen from another receiver (a wall behind, a character in
	// front) would widen the penumbra.
	const float3 normal = DecodeNormal(g_normals.Load(int3(TracedPixel(cell), 0)));
	const float depthTolerance = 0.02 * viewDepth + 0.05;
	float hitSum = 0.0, hitCount = 0.0;
	const float2 centre = g_rawIn.Load(int3(cell, 0));
	if (centre.y > 0.0) { hitSum += centre.y; hitCount += 1.0; }
	[unroll] for (int i = 0; i < 12; ++i)
	{
		const int2 c = clamp(int2(cell) + int2(round(mul(rotation, kPoisson[i]) * searchRadius)), 0, int2(TraceSize()) - 1);
		const float2 s = g_rawIn.Load(int3(c, 0));
		const bool bSameSurface = abs(CellDepth(uint2(c)) * g_cameraPos.w - viewDepth) < depthTolerance
		                          && dot(DecodeNormal(g_normals.Load(int3(TracedPixel(uint2(c)), 0))), normal) > 0.8;
		if (s.y > 0.0 && bSameSurface) { hitSum += s.y; hitCount += 1.0; }
	}
	const float meanHit = hitCount > 0.0 ? hitSum / hitCount : 0.0;
	g_radius[cell] = clamp(meanHit * g_params1.w * pixelsPerMetre, 0.0, searchRadius);
}
#endif // RT_SHADOW_PASS_BLOCKER

#if defined(RT_SHADOW_PASS_FILTER)
Texture2D<float>   g_visibilityIn  : register(t12);  // horizontal: Raw (first channel), vertical: Temp
Texture2D<float>   g_radiusIn      : register(t15);
RWTexture2D<float> g_visibilityOut : register(u0);

// Gaussian over the per-cell radius, at most 8 taps per side with a stride; depth and normal weights stop it at edges.
// Radius 0 copies: contact shadows stay sharp and uniform areas cost one load.
[numthreads(8, 8, 1)]
void FilterCS(uint3 id : SV_DispatchThreadID)
{
	const uint2 cell = id.xy;
	if (any(cell >= TraceSize()))
		return;
	const float centre = g_visibilityIn.Load(int3(cell, 0));
	const float radius = g_radiusIn.Load(int3(cell, 0));
	const float depth = CellDepth(cell);
	if (radius < 0.5 || depth >= 1.0)
	{
		g_visibilityOut[cell] = centre;
		return;
	}
	const float viewDepth = depth * g_cameraPos.w;
	const float3 normal = DecodeNormal(g_normals.Load(int3(TracedPixel(cell), 0)));
	const int2 direction = g_dispatch.x == 0 ? int2(1, 0) : int2(0, 1);
	const float stride = max(radius / 8.0, 1.0);
	const float sigma = max(radius * 0.5, 0.5);
	float sum = 0.0, weightSum = 0.0;
	[unroll] for (int k = -8; k <= 8; ++k)
	{
		const float offset = float(k) * stride;
		if (abs(offset) > radius + 0.5)
			continue;
		const int2 c = clamp(int2(cell) + direction * int(round(offset)), 0, int2(TraceSize()) - 1);
		const float d = CellDepth(uint2(c)) * g_cameraPos.w;
		const float3 n = DecodeNormal(g_normals.Load(int3(TracedPixel(uint2(c)), 0)));
		const float w = exp(-0.5 * offset * offset / (sigma * sigma))
		              * exp(-abs(d - viewDepth) / (0.02 * viewDepth + 0.05))
		              * pow(saturate(dot(n, normal)), 8.0);
		sum += g_visibilityIn.Load(int3(c, 0)) * w;
		weightSum += w;
	}
	g_visibilityOut[cell] = sum / max(weightSum, 1e-4);
}
#endif // RT_SHADOW_PASS_FILTER

#if defined(RT_SHADOW_PASS_COMPOSITE)
Texture2D<float>          g_filtered  : register(t12);
Texture2D<float>          g_refinedIn : register(t14);  // half resolution only; g_dispatch.y = 1 when bound
Texture2D<float>          g_radiusIn  : register(t15);
RWTexture2D<unorm float4> g_output    : register(u2);

// x visibility, y weight over the cascades, z exit distance of the sun ray from the complete scene / kExitScale,
// w 1 when vegetation or characters are out of the scene (the shadow map is then kept wherever it sees an occluder).
[numthreads(8, 8, 1)]
void CompositeCS(uint3 id : SV_DispatchThreadID)
{
	const uint2 pixel = id.xy;
	if (any(pixel >= FullSize()))
		return;
	const float depth = g_linearDepth.Load(int3(pixel, 0));
	if (depth >= 1.0)
	{
		g_output[pixel] = float4(1.0, 0.0, 0.0, 0.0);           // sky: weight 0, the cascades decide
		return;
	}
	const float viewDepth = depth * g_cameraPos.w;
	const float3 normal = DecodeNormal(g_normals.Load(int3(pixel, 0)));
	// Cell c was traced at full-resolution pixel c * scale (TracedPixel), so that pixel maps to cell position c exactly.
	const float2 cellPos = float2(pixel) / float(TraceScale());
	const int2 base = int2(floor(cellPos));
	const float2 f = frac(cellPos);
	float sum = 0.0, weightSum = 0.0;
	[unroll] for (int i = 0; i < 4; ++i)
	{
		const int2 c = clamp(base + int2(i & 1, i >> 1), 0, int2(TraceSize()) - 1);
		const float bilinear = ((i & 1) ? f.x : 1.0 - f.x) * ((i >> 1) ? f.y : 1.0 - f.y);
		// A sample of another surface (depth or normal mismatch) gets no weight at all.
		const bool bSameSurface = abs(CellDepth(uint2(c)) * g_cameraPos.w - viewDepth) < 0.02 * viewDepth + 0.05
		                          && dot(DecodeNormal(g_normals.Load(int3(TracedPixel(uint2(c)), 0))), normal) > 0.8;
		const float w = bSameSurface ? bilinear : 0.0;  // a sample with zero bilinear weight never contributes
		sum += g_filtered.Load(int3(c, 0)) * w;
		weightSum += w;
	}
	// No compatible sample (thin geometry, hair, silhouettes in motion): weight 0, the cascade filter decides this pixel,
	// unless the refined pass traced it below.
	const bool bHasSample = weightSum > 0.0;
	float visibility = bHasSample ? sum / weightSum : 1.0;
	float traceWeight = bHasSample ? 1.0 : 0.0;

	// Refined pixels are hard visibility. They replace the upsampled value only where the penumbra is narrower than one traced
	// pixel (contact shadows, thin occluders close to the receiver); wider penumbrae keep the filtered value, blended over one pixel.
	[branch] if (g_dispatch.y == 1u)
	{
		const float refined = g_refinedIn.Load(int3(pixel, 0));
		if (refined >= 0.0)
		{
			const uint2 cell = min(pixel / TraceScale(), TraceSize() - 1);
			// Full hardness at radius 0, none from one traced pixel on, as described above.
			const float hardness = bHasSample ? 1.0 - saturate(g_radiusIn.Load(int3(cell, 0))) : 1.0;
			visibility = lerp(visibility, refined, hardness);
			traceWeight = 1.0;
		}
	}

	const float3 relative = WorldPosition(float2(pixel) + 0.5, depth) - g_cameraPos.xyz;
	const float distance = length(relative);
	const float weight = traceWeight * saturate((g_params2.y - distance) / max(g_params2.z, 1e-3));
	// Exit of the sun ray from the sphere where the scene is complete: an occluder the map sees beyond it is out of the rays' reach.
	const float b = dot(relative, g_sunDirection.xyz);
	const float c2 = dot(relative, relative) - g_params2.w * g_params2.w;
	const float exitDistance = c2 < 0.0 ? -b + sqrt(max(b * b - c2, 0.0)) : 0.0;
	g_output[pixel] = float4(visibility, weight, saturate(exitDistance / kExitScale), g_params3.x);
}
#endif // RT_SHADOW_PASS_COMPOSITE
// End of Code Modification - RT Sun Shadows
