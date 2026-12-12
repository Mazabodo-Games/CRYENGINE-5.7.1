// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - RTAO: Ray traced ambient occlusion against the triangle BVH, written into the directional
// occlusion buffer of the SSDO stage (r_ssdoMethod 4).
//
// Pipeline: one cosine distributed ray per traced pixel, temporal reprojection, tile classification, then an edge
// aware spatial filter that skips the tiles the classification found uniform, so converged open or fully occluded
// areas cost no filtering. The tiles are the 8x8 thread groups of the temporal pass, the visibility is stored as a
// float per traced pixel, and the occluded direction is accumulated with it, because the SSDO output also carries the
// direction the occlusion comes from (used for the direct lights).
//
// Passes (one entry point each, all sharing one root signature, see CSvoBvhHardwareAOPass):
//   TraceCS     - one ray per traced pixel: depth buffer steps first, then a DXR inline ray query
//   TemporalCS  - reprojects the history with the camera, classifies 8x8 tiles as open, occluded or mixed
//   FilterCS    - edge aware a-trous filter, run twice, skipping uniform tiles
//   CompositeCS - joint bilateral upsample to full resolution, fade to GT-SSDO beyond the BVH, multi-bounce, encoding
//
// Compiled ahead of time with the Windows SDK compiler, like SvoBvhHardwareTrace.hlsl:
//   dxc -T cs_6_5 -E TraceCS     -O3 -Fo SvoBvhHardwareAOTrace.cso     SvoBvhHardwareAO.hlsl
//   dxc -T cs_6_5 -E TemporalCS  -O3 -Fo SvoBvhHardwareAOTemporal.cso  SvoBvhHardwareAO.hlsl
//   dxc -T cs_6_5 -E FilterCS    -O3 -Fo SvoBvhHardwareAOFilter.cso    SvoBvhHardwareAO.hlsl
//   dxc -T cs_6_5 -E CompositeCS -O3 -Fo SvoBvhHardwareAOComposite.cso SvoBvhHardwareAO.hlsl

// Same records as SvoBvhHardwareTrace.hlsl and CommonSVOBvh.cfi.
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

cbuffer SRtaoConstants : register(b0)
{
	row_major float4x4 g_viewProj;     // world to clip of this frame, uploaded like CV_ViewProjMatr
	row_major float4x4 g_prevViewProj; // world to clip of the previous frame, uploaded like CV_PrevViewProjMatr
	float4   g_screenToWorld0;    // rows of the 3x4 basis: world = basis * float4(pixel * depth, depth, 1), depth = linear depth / far
	float4   g_screenToWorld1;
	float4   g_screenToWorld2;
	float4   g_cameraPos;         // xyz camera position, w far clip distance
	uint4    g_sizes;             // xy full resolution, zw traced resolution
	uint4    g_params0;           // x frame index, y quality, z screen traces, w debug mode (bits 0-7), bit 8 r_RTAO_MaxDistance set
	float4   g_params1;           // x ray length, y ray start offset, z BVH coverage distance, w fade width
	float4   g_params2;           // x history valid, y relative depth tolerance, z BVH ready, w multi-bounce
	float4   g_params3;           // xy sample offset of this frame inside a traced cell, zw sample offset of the previous frame
	uint4    g_params4;           // xy traced resolution of the previous frame, z far-field ray length (float bits, 0 = off, see FarRadius), w instance mask of the rays
	float4   g_params5;           // x spatial filter on, y max history frames, z seed weight in frames, w GT-SSDO valid in g_screenAO
	float4   g_params6;           // Code Modification - RTAO Panel Controls: x power, y combined strength, z rays per pixel, w unused
};

// Values that change between dispatches of one frame.
cbuffer SRtaoDispatch : register(b1)
{
	uint4    g_dispatch;          // x a-trous step of FilterCS, y adaptive ray budget of TraceCS (see SkipConvergedCell), z screen detail of CompositeCS, w normal detail strength (float bits)
};

RaytracingAccelerationStructure   g_scene          : register(t0);
StructuredBuffer<SSvoBvhInstance> g_instances      : register(t1);
StructuredBuffer<float4>          g_triangles      : register(t2);
StructuredBuffer<uint2>           g_attributes     : register(t3);
StructuredBuffer<SSvoBvhMaterial> g_materials      : register(t4);
Texture2D<float>                  g_linearDepth    : register(t5);   // full resolution, linear depth / far
Texture2D<float4>                 g_normals        : register(t6);   // GBuffer A, world space normal in xyz
Texture2D<float4>                 g_diffuse        : register(t7);   // GBuffer B, sqrt(albedo) in xyz
Texture2D<float4>                 g_screenAO       : register(t8);   // GT-SSDO result: direction * 0.5 + 0.5, obscurance (see g_params5.w)
Texture2DArray<float4>            g_materialAtlas0 : register(t9);
Texture2DArray<float4>            g_materialAtlas1 : register(t10);
Texture2DArray<float4>            g_materialAtlas2 : register(t11);
Texture2D<float4>                 g_inputA         : register(t12);  // pass specific, see the entry points
Texture2D<float4>                 g_inputB         : register(t13);
Texture2D<float>                  g_inputC         : register(t14);
Texture2D<float>                  g_inputD         : register(t15);
Texture2D<float2>                 g_blueNoise      : register(t16);  // 64x64 blue noise, two independent channels
// Code Modification - RTAO Far Field: inputs of the long-range term (r_RTAO_FarRadius), unbound when it is off.
Texture2D<float2>                 g_farA           : register(t17);  // TemporalCS: far raw of this frame; CompositeCS: far history of this frame
Texture2D<float2>                 g_farB           : register(t18);  // TemporalCS: far history of the previous frame
// End of Code Modification - RTAO Far Field
SamplerState                      g_linearWrap     : register(s0);

RWTexture2D<float4>               g_outputA        : register(u0);
RWTexture2D<float>                g_outputB        : register(u1);
RWTexture2D<unorm float4>         g_outputColor    : register(u2);

static const uint kNumScreenSteps = 5;
static const uint kTileSize = 8;           // tiles of the classification = thread groups of TemporalCS and FilterCS
static const float kTileMixed = 0.0;
static const float kTileOpen = 1.0;
static const float kTileOccluded = 2.0;

// Raw trace codes in the y channel of the raw target (RGBA8).
static const float kRawUntraced = 1.0;
static const float kRawBvhRay = 0.25;
static const float kRawScreenHit = 0.5;

// ---------------------------------------------------------------------------------------------------------------------
// Helpers

uint2 FullSize()   { return g_sizes.xy; }
uint2 TraceSize()  { return g_sizes.zw; }
uint  TraceScale() { return g_params0.y >= 2 ? 1u : 2u; }
bool  ScreenAOValid() { return g_params5.w > 0.5; }

float3 WorldPosition(float2 pixel, float normalizedDepth)
{
	const float4 v = float4(pixel * normalizedDepth, normalizedDepth, 1.0);
	return float3(dot(g_screenToWorld0, v), dot(g_screenToWorld1, v), dot(g_screenToWorld2, v));
}

float3 DecodeNormal(float4 gbufferA)
{
	return normalize(gbufferA.xyz * 2.0 - 1.0);
}

// Octahedral mapping of a unit vector to [-1, 1]^2, so a direction fits two channels of the history.
float2 OctEncode(float3 v)
{
	v /= abs(v.x) + abs(v.y) + abs(v.z) + 1e-6;
	float2 e = v.xy;
	if (v.z < 0.0)
		e = (1.0 - abs(v.yx)) * select(v.xy >= 0.0, 1.0, -1.0);
	return e;
}

float3 OctDecode(float2 e)
{
	float3 v = float3(e, 1.0 - abs(e.x) - abs(e.y));
	const float t = saturate(-v.z);
	v.xy += select(v.xy >= 0.0, -t, t);
	return normalize(v);
}

// Full resolution pixel a traced cell samples in this frame. The offset rotates through the cell over four frames, so
// the temporal accumulation sees every pixel of the cell.
uint2 TracedPixel(uint2 cell, float2 offset)
{
	const uint scale = TraceScale();
	return min(cell * scale + uint2(offset), FullSize() - 1);
}

// Checkerboard of quality 0: only half of the cells cast a ray per frame, the other half alternates.
bool IsCellTraced(uint2 cell)
{
	return g_params0.y != 0 || ((cell.x + cell.y + g_params0.x) & 1u) == 0;
}

// Code Modification - RTAO Adaptive Rays: A cell whose history is converged inside a uniform tile (fully open or fully
// occluded) casts its ray only every fourth frame. Its tile and history are looked up where the surface was in the previous
// frame, so the camera can move. A new occluder makes the tile mixed again on the next frame, which restores every ray.
//   TraceCS inputs: t14 (g_inputC) traced depth of the previous frame, t15 (g_inputD) tile classification of the previous frame
bool SkipConvergedCell(uint2 cell, uint2 pixel, float depth)
{
	if (g_dispatch.y == 0 || g_params2.x < 0.5)
		return false;
	// One frame in four per tile, the same frame for all its cells: a thread group is one tile, so the skipped frames skip
	// whole waves. Per cell patterns left every wave with rays to trace and only added the cost of this test (measured).
	// The tiles take turns, so the converged areas do not all trace in the same frame.
	const uint2 tile = cell / kTileSize;
	if (((g_params0.x + tile.x * 3u + tile.y * 5u) & 3u) == 0u)
		return false;

	const float3 position = WorldPosition(float2(pixel) + 0.5, depth);
	const float4 prevClip = mul(g_prevViewProj, float4(position, 1.0));
	if (prevClip.w <= 0.0)
		return false;
	const float2 prevUV = prevClip.xy / prevClip.w * float2(0.5, -0.5) + 0.5;
	const uint2 prevSize = g_params4.xy;
	const float prevScale = float(FullSize().x) / float(max(prevSize.x, 1u));
	const int2 c = int2(floor((prevUV * float2(FullSize()) - g_params3.zw) / prevScale));
	if (any(c < 0) || any(c >= int2(prevSize)))
		return false;
	if (abs(g_inputC.Load(int3(c, 0)) * g_cameraPos.w - prevClip.w) > g_params2.y * prevClip.w)
		return false;  // disoccluded: no history to keep
	return g_inputD.Load(int3(uint2(c) / kTileSize, 0)) != kTileMixed;
}
// End of Code Modification - RTAO Adaptive Rays

// Spatio-temporal blue noise: the 64x64 tile gives blue noise in space, and its values move along the R2 sequence
// from frame to frame, which keeps every pixel's sequence well distributed in time.
float2 FrameNoise(uint2 pixel, uint frame)
{
	const float2 tile = g_blueNoise.Load(int3(pixel & 63u, 0));
	return frac(tile + float2(0.7548776662, 0.5698402910) * float(frame % 1024u));
}

float3 CosineDirection(float3 n, float2 u)
{
	const float phi = 6.28318530718 * u.x;
	const float r = sqrt(u.y);
	const float3 up = abs(n.z) < 0.999 ? float3(0, 0, 1) : float3(1, 0, 0);
	const float3 t = normalize(cross(up, n));
	const float3 b = cross(n, t);
	return normalize(t * (cos(phi) * r) + b * (sin(phi) * r) + n * sqrt(saturate(1.0 - u.y)));
}

float2 UnpackUV(uint nPacked)
{
	return f16tof32(uint2(nPacked & 0xFFFFu, nPacked >> 16));
}

// Same decision as AlphaTestPasses of SvoBvhHardwareTrace.hlsl, so AO and reflections cut the same holes.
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

// Visibility of a hit at distance t: a near occluder blocks more of the ambient light than one at the end of the ray,
// which keeps the result from looking like a hard cut at the ray length.
float HitVisibility(float t)
{
	const float x = saturate(t / g_params1.x);
	return x * x;
}

// Code Modification - RTAO Far Field: A second, long ray per traced cell, one cell in four per frame, from the end of the
// near ray to the far radius. The two segments do not overlap, so the visibilities multiply without counting an
// occluder twice. The falloff is the same quadratic one over the far segment: occluders just past the near radius
// darken most, distant ones softly, so a long radius gives broad darkening rather than black interiors.
// g_params4.z holds the far radius; negative when the far history is new (just allocated) and must not be read.
float FarRadius() { return abs(asfloat(g_params4.z)); }
bool  FarFieldOn() { return g_params4.z != 0u; }
bool  FarHistoryValid() { return asfloat(g_params4.z) > 0.0; }

bool IsFarCell(uint2 cell)
{
	return ((cell.x & 1u) + (cell.y & 1u) * 2u) == (g_params0.x & 3u);
}

float FarHitVisibility(float t)
{
	const float x = saturate((t - g_params1.x) / max(FarRadius() - g_params1.x, 1e-3));
	return x * x;
}
// End of Code Modification - RTAO Far Field

// Visibility as the GT-SSDO stored it: obscurance a = 1 - sqrt(visibility).
float ScreenAOVisibility(float4 encoded)
{
	const float v = 1.0 - encoded.a;
	return v * v;
}

// Occluded direction of the GT-SSDO result, unit length (or zero without occlusion).
float3 ScreenAODirection(float4 encoded)
{
	const float3 d = encoded.rgb * 2.0 - 1.0;
	const float len = length(d);
	return len > 1e-3 ? d / len : float3(0, 0, 0);
}

// The occluded direction weighted by how much it occludes: averaging these vectors gives the mean direction the
// occlusion comes from, which is what the SSDO output stores.
float3 OcclusionVector(float visibility, float2 octDirection)
{
	return OctDecode(octDirection) * (1.0 - visibility);
}

float4 HistoryValue(float visibility, float frames, float3 occlusion)
{
	// Code Modification - RTAO History Guard: a non-finite value would spread through the filter and the history and
	// show as a growing black area; it restarts as open.
	if (!(visibility >= 0.0 && visibility <= 1.0))
		visibility = 1.0;
	if (any(!isfinite(occlusion)))
		occlusion = 0.0;
	// End of Code Modification - RTAO History Guard
	return float4(visibility, frames, dot(occlusion, occlusion) > 1e-8 ? OctEncode(normalize(occlusion)) : float2(0.0, 0.0));
}

// ---------------------------------------------------------------------------------------------------------------------
// TraceCS
//   u2 (g_outputColor, RGBA8): x visibility, y code (1 = no ray in this frame, 0.25 = BVH ray, 0.5 = depth buffer hit),
//                              zw octahedral ray direction * 0.5 + 0.5 (the occluded direction when the ray hit)
//   u1 (g_outputB): linear depth of the traced pixel (needed by the reprojection and the upsample)

bool ScreenTrace(float3 origin, float3 dir, float2 noise, out float hitT)
{
	hitT = 0.0;
	const float far = g_cameraPos.w;
	[unroll]
	for (uint i = 0; i < kNumScreenSteps; ++i)
	{
		// Steps grow quadratically: contact is resolved finely, the far end of the ray coarsely.
		const float s = (float(i) + noise.x) / float(kNumScreenSteps);
		const float t = g_params1.x * s * s + g_params1.y;
		const float3 p = origin + dir * t;
		const float4 clip = mul(g_viewProj, float4(p, 1.0));
		if (clip.w <= 0.0)
			return false;
		const float2 uv = clip.xy / clip.w * float2(0.5, -0.5) + 0.5;
		if (any(uv <= 0.0) || any(uv >= 1.0))
			return false;
		const uint2 pixel = min(uint2(uv * float2(FullSize())), FullSize() - 1);
		const float sceneDepth = g_linearDepth.Load(int3(pixel, 0)) * far;
		const float behind = clip.w - sceneDepth;
		// Hidden behind a surface, but no deeper than a plausible thickness: anything deeper is a gap in the depth
		// buffer the BVH has to resolve.
		const float thickness = max(0.25, 0.1 * t);
		if (behind > 0.001 * clip.w + 0.02 && behind < thickness)
		{
			hitT = t;
			return true;
		}
	}
	return false;
}

[numthreads(8, 8, 1)]
void TraceCS(uint3 vThread : SV_DispatchThreadID)
{
	const uint2 cell = vThread.xy;
	if (any(cell >= TraceSize()))
		return;

	const uint2 pixel = TracedPixel(cell, g_params3.xy);
	const float depth = g_linearDepth.Load(int3(pixel, 0));
	g_outputB[cell] = depth;

	// Code Modification - RTAO Far Field: cells without a far ray in this frame say so, or stale samples would repeat.
	if (FarFieldOn())
		g_outputA[cell] = float4(1.0, 0.0, 0.0, 0.0);
	// End of Code Modification - RTAO Far Field
	if (!IsCellTraced(cell))
	{
		g_outputColor[cell] = float4(1.0, kRawUntraced, 0.5, 0.5);
		return;
	}
	if (depth >= 1.0)
	{
		g_outputColor[cell] = float4(1.0, 0.0, 0.5, 0.5);
		return;
	}
	// Code Modification - RTAO Adaptive Rays: untraced like a checkerboard cell, so the history is kept as it is.
	if (SkipConvergedCell(cell, pixel, depth))
	{
		g_outputColor[cell] = float4(1.0, kRawUntraced, 0.5, 0.5);
		return;
	}
	// End of Code Modification - RTAO Adaptive Rays

	const float3 normal = DecodeNormal(g_normals.Load(int3(pixel, 0)));
	const float3 position = WorldPosition(float2(pixel) + 0.5, depth);
	const float distance = length(position - g_cameraPos.xyz);
	const float2 noise = FrameNoise(cell, g_params0.x);
	const float3 dir = CosineDirection(normal, noise);

	// Pushed off the surface along its normal, by more for far pixels whose depth is less precise.
	const float3 origin = position + normal * (0.01 + 0.002 * distance);

	float visibility = 1.0;
	float code = 0.0;

	float hitT;
	if (g_params0.z != 0 && ScreenTrace(origin, dir, noise, hitT))
	{
		visibility = HitVisibility(hitT);
		code = kRawScreenHit;
	}
	else if (g_params2.z > 0.5 && distance < g_params1.z + g_params1.w)
	{
		code = kRawBvhRay;

		RayDesc ray;
		ray.Origin = origin;
		ray.Direction = dir;
		ray.TMin = g_params1.y;
		ray.TMax = g_params1.x;

		RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> query;
		query.TraceRayInline(g_scene, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, g_params4.w, ray);
		while (query.Proceed())
		{
			if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
			{
				if (AlphaTestPasses(query.CandidateInstanceID(), query.CandidatePrimitiveIndex(), query.CandidateTriangleBarycentrics()))
					query.CommitNonOpaqueTriangleHit();
			}
		}
		if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
			visibility = HitVisibility(query.CommittedRayT());

		// Code Modification - RTAO Rays Per Pixel: r_RTAO_RaysPerPixel adds BVH rays along other cosine directions and
		// averages them with the first; the first keeps the stored direction. One ray (the default) skips the loop.
		const uint rayCount = uint(g_params6.z);
		for (uint k = 1; k < rayCount; ++k)
		{
			RayDesc extraRay = ray;
			extraRay.Direction = CosineDirection(normal, frac(noise + float2(0.7548776662, 0.5698402910) * float(k) + 0.5 * float(k & 1u)));
			RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> extraQuery;
			extraQuery.TraceRayInline(g_scene, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, g_params4.w, extraRay);
			while (extraQuery.Proceed())
			{
				if (extraQuery.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
				{
					if (AlphaTestPasses(extraQuery.CandidateInstanceID(), extraQuery.CandidatePrimitiveIndex(), extraQuery.CandidateTriangleBarycentrics()))
						extraQuery.CommitNonOpaqueTriangleHit();
				}
			}
			visibility += extraQuery.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? HitVisibility(extraQuery.CommittedRayT()) : 1.0;
		}
		if (rayCount > 1)
			visibility /= float(rayCount);
		// End of Code Modification - RTAO Rays Per Pixel
	}

	g_outputColor[cell] = float4(visibility, code, OctEncode(dir) * 0.5 + 0.5);

	// Code Modification - RTAO Far Field: x visibility, y 1 when this cell cast a far ray in this frame.
	if (FarFieldOn())
	{
		float farVisibility = 1.0;
		const bool bFarCell = IsFarCell(cell) && g_params2.z > 0.5 && distance < g_params1.z + g_params1.w;
		if (bFarCell)
		{
			// The second noise dimension pair, so the long ray does not follow the near one.
			const float3 farDir = CosineDirection(normal, frac(noise.yx + 0.5));
			RayDesc farRay;
			farRay.Origin = origin;
			farRay.Direction = farDir;
			farRay.TMin = g_params1.x;
			farRay.TMax = FarRadius();
			RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> farQuery;
			farQuery.TraceRayInline(g_scene, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, g_params4.w, farRay);
			while (farQuery.Proceed())
			{
				if (farQuery.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
				{
					if (AlphaTestPasses(farQuery.CandidateInstanceID(), farQuery.CandidatePrimitiveIndex(), farQuery.CandidateTriangleBarycentrics()))
						farQuery.CommitNonOpaqueTriangleHit();
				}
			}
			if (farQuery.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
				farVisibility = FarHitVisibility(farQuery.CommittedRayT());
		}
		g_outputA[cell] = float4(farVisibility, bFarCell ? 1.0 : 0.0, 0.0, 0.0);
	}
	// End of Code Modification - RTAO Far Field
}

// ---------------------------------------------------------------------------------------------------------------------
// TemporalCS
//   t12 (g_inputA): raw trace result of this frame          t14 (g_inputC): traced depth of this frame
//   t13 (g_inputB): history of the previous frame            t15 (g_inputD): traced depth of the previous frame
//   u0  (g_outputA): new history: x visibility, y accumulated frames, zw octahedral occluded direction
//   u1  (g_outputB): tile classification, one value per 8x8 cells (kTileMixed / kTileOpen / kTileOccluded)

bool RawSample(int2 cell, out float visibility, out float3 occlusion)
{
	const float4 raw = g_inputA.Load(int3(cell, 0));
	visibility = raw.x;
	occlusion = OcclusionVector(raw.x, raw.zw * 2.0 - 1.0);
	return raw.y < 0.75;  // kRawUntraced is stored as 1
}

bool CurrentSample(uint2 cell, out float visibility, out float3 occlusion)
{
	if (RawSample(int2(cell), visibility, occlusion))
		return true;

	// A checkerboard cell without a ray in this frame: its four neighbours all have one.
	float sum = 0.0, count = 0.0;
	float3 occlusionSum = 0.0;
	const int2 offsets[4] = { int2(-1, 0), int2(1, 0), int2(0, -1), int2(0, 1) };
	[unroll]
	for (int i = 0; i < 4; ++i)
	{
		const int2 n = int2(cell) + offsets[i];
		if (any(n < 0) || any(n >= int2(TraceSize())))
			continue;
		float nv;
		float3 no;
		if (RawSample(n, nv, no))
		{
			sum += nv;
			occlusionSum += no;
			count += 1.0;
		}
	}
	visibility = count > 0.0 ? sum / count : 1.0;
	occlusion = count > 0.0 ? occlusionSum / count : 0.0;
	return count > 0.0;
}

// Code Modification - RTAO Motion Response: g_params6.w. With the camera moving, the history of a surface is resampled every
// frame and newly visible surfaces had only one ray to start from, so they showed as noise next to the converged areas
// ("dust") and built up over the whole history length. These helpers shorten the history with the motion and give young
// pixels the average of the rays around them on the same surface.
bool MotionResponseOn() { return g_params6.w > 0.5; }

// Relative depth tolerance of the history test: tight on surfaces facing the camera, wider at grazing angles where the depth
// changes fast between the rotating samples of a cell. The original fixed 5% (g_params2.y) accepted a wall behind a nearby
// object as history of that object.
float HistoryDepthTolerance(float3 normal, float3 position)
{
	const float cosView = abs(dot(normal, normalize(g_cameraPos.xyz - position)));
	const float tanView = sqrt(saturate(1.0 - cosView * cosView)) / max(cosView, 0.05);
	return min(0.01 + 0.004 * tanView * float(TraceScale()), g_params2.y);
}

// Mean of the rays of this frame within 4 cells on the plane of the pixel (25 taps, every second cell), weighted like
// FilterCS. A pixel with little history starts from this instead of one ray.
bool WideCurrentSample(uint2 cell, float3 normal, float3 position, float viewDepth, out float visibility, out float3 occlusion)
{
	float sum = 0.0, weightSum = 0.0;
	float3 occlusionSum = 0.0;
	[loop]
	for (int y = -2; y <= 2; ++y)
	{
		[loop]
		for (int x = -2; x <= 2; ++x)
		{
			const int2 c = int2(cell) + int2(x, y) * 2;
			if (any(c < 0) || any(c >= int2(TraceSize())))
				continue;
			float v;
			float3 o;
			if (!RawSample(c, v, o))
				continue;
			const float d = g_inputC.Load(int3(c, 0));
			if (d >= 1.0)
				continue;
			const uint2 p = TracedPixel(uint2(c), g_params3.xy);
			const float3 n = DecodeNormal(g_normals.Load(int3(p, 0)));
			const float3 pos = WorldPosition(float2(p) + 0.5, d);
			const float planeDistance = abs(dot(pos - position, normal));
			const float w = exp(-planeDistance / (0.01 * viewDepth + 0.02)) * pow(saturate(dot(n, normal)), 8.0) * exp(-0.1 * float(x * x + y * y));
			sum += v * w;
			occlusionSum += o * w;
			weightSum += w;
		}
	}
	visibility = weightSum > 1e-4 ? sum / weightSum : 1.0;
	occlusion = weightSum > 1e-4 ? occlusionSum / weightSum : 0.0;
	return weightSum > 1e-4;
}
// End of Code Modification - RTAO Motion Response

groupshared uint gs_tileOpen;
groupshared uint gs_tileOccluded;

[numthreads(8, 8, 1)]
void TemporalCS(uint3 vThread : SV_DispatchThreadID, uint3 vGroup : SV_GroupID, uint vGroupIndex : SV_GroupIndex)
{
	if (vGroupIndex == 0)
	{
		gs_tileOpen = 1u;
		gs_tileOccluded = 1u;
	}
	GroupMemoryBarrierWithGroupSync();

	const uint2 cell = vThread.xy;
	const bool bInside = all(cell < TraceSize());
	float4 result = float4(1.0, 1.0, 0.0, 0.0);

	if (bInside)
	{
		const float depth = g_inputC.Load(int3(cell, 0));
		const uint2 pixel = TracedPixel(cell, g_params3.xy);
		float current;
		float3 currentOcclusion;
		const bool bCurrent = CurrentSample(cell, current, currentOcclusion);

		if (depth < 1.0)
		{
			const float3 position = WorldPosition(float2(pixel) + 0.5, depth);

			float history = -1.0;
			float frames = 0.0;
			float3 historyOcclusion = 0.0;
			// Code Modification - RTAO Motion Response: the surface normal, the depth tolerance and the history cap.
			const bool bMotionResponse = MotionResponseOn();
			const float3 normal = bMotionResponse ? DecodeNormal(g_normals.Load(int3(pixel, 0))) : float3(0, 0, 1);
			const float depthTolerance = bMotionResponse ? HistoryDepthTolerance(normal, position) : g_params2.y;
			float frameCap = g_params5.y;
			// End of Code Modification - RTAO Motion Response

			if (g_params2.x > 0.5)
			{
				// Occlusion belongs to the surface, so only the camera is reprojected; disocclusions are found by depth.
				const float4 prevClip = mul(g_prevViewProj, float4(position, 1.0));
				if (prevClip.w > 0.0)
				{
					const float2 prevUV = prevClip.xy / prevClip.w * float2(0.5, -0.5) + 0.5;
					// The previous frame may have traced at another density: its cells are located with its own size
					// and offset, which also resamples the history after a quality switch.
					const uint2 prevSize = g_params4.xy;
					const float prevScale = float(FullSize().x) / float(max(prevSize.x, 1u));
					const float2 prevCellPos = (prevUV * float2(FullSize()) - g_params3.zw - 0.5) / prevScale;
					const int2 base = int2(floor(prevCellPos));
					const float2 f = prevCellPos - float2(base);

					float sum = 0.0, sumFrames = 0.0, sumWeight = 0.0, sumAllWeight = 0.0; // Code Modification - RTAO Motion Response: sumAllWeight
					float3 sumOcclusion = 0.0;
					[unroll]
					for (int y = 0; y < 2; ++y)
					{
						[unroll]
						for (int x = 0; x < 2; ++x)
						{
							const int2 c = base + int2(x, y);
							// Code Modification - RTAO Motion Response: every footprint weight counts, so a footprint that is partly
							// off screen or on another surface gives proportionally less history.
							const float w = (x ? f.x : 1.0 - f.x) * (y ? f.y : 1.0 - f.y) + 1e-3;
							sumAllWeight += w;
							if (any(c < 0) || any(c >= int2(prevSize)))
								continue;
							const float prevDepth = g_inputD.Load(int3(c, 0)) * g_cameraPos.w;
							if (abs(prevDepth - prevClip.w) > depthTolerance * prevClip.w)
								continue;
							// End of Code Modification - RTAO Motion Response
							const float4 h = g_inputB.Load(int3(c, 0));
							sum += h.x * w;
							sumFrames += h.y * w;
							sumOcclusion += OcclusionVector(h.x, h.zw) * w;
							sumWeight += w;
						}
					}
					if (sumWeight > 0.0)
					{
						history = sum / sumWeight;
						frames = sumFrames / sumWeight;
						historyOcclusion = sumOcclusion / sumWeight;
						// Code Modification - RTAO Motion Response: each resampling blurs the history and the camera reveals
						// what it held only partly, so the history keeps fewer frames the faster the pixel moves on screen
						// (32 at rest, about 16 at 6 pixels per frame, 8 from about 20) and in proportion to its valid footprint.
						if (bMotionResponse)
						{
							const float motionPixels = length(prevUV * float2(FullSize()) - (float2(pixel) + 0.5));
							frameCap = max(g_params5.y / (1.0 + motionPixels / 6.0), min(8.0, g_params5.y));
							frames = min(frames * saturate(sumWeight / max(sumAllWeight, 1e-4)), frameCap);
						}
						// End of Code Modification - RTAO Motion Response
					}
				}
			}

			if (history < 0.0)
			{
				if (ScreenAOValid())
				{
					// No history: start from the screen space result, worth a few frames, so a fresh surface does not
					// show the noise of a single ray and converges towards the traced result instead.
					const float4 screenAO = g_screenAO.Load(int3(pixel, 0));
					history = ScreenAOVisibility(screenAO);
					historyOcclusion = ScreenAODirection(screenAO) * (1.0 - history);
					frames = g_params5.z;
				}
				else
				{
					// Without the screen space result the first ray is all there is; the spatial filter is strongest
					// on such young history.
					history = current;
					historyOcclusion = currentOcclusion;
					frames = 0.0;
				}
			}

			// Code Modification - RTAO Motion Response: a pixel with fewer than 8 frames (new, disoccluded, reset or just
			// entered the screen) takes the mean of the rays around it as its sample, worth 4 frames when there is nothing
			// to blend with, instead of one ray: it shows converged-looking AO at once rather than noise building up.
			float wideFrames = 0.0;
			if (bMotionResponse && frames < 8.0)
			{
				float wide;
				float3 wideOcclusion;
				if (WideCurrentSample(cell, normal, position, depth * g_cameraPos.w, wide, wideOcclusion))
				{
					current = wide;
					currentOcclusion = wideOcclusion;
					if (frames <= 0.0)
					{
						history = wide;
						historyOcclusion = wideOcclusion;
						wideFrames = min(3.0, g_params5.y - 1.0);
					}
				}
			}
			frames += wideFrames;
			// End of Code Modification - RTAO Motion Response

			float visibility = history;
			float3 occlusion = historyOcclusion;
			if (bCurrent)
			{
				frames = min(frames + 1.0, frameCap); // Code Modification - RTAO Motion Response: frameCap is g_params5.y without it
				const float blend = 1.0 / max(frames, 1.0);
				visibility = lerp(history, current, blend);
				occlusion = lerp(historyOcclusion, currentOcclusion, blend);
			}
			result = HistoryValue(visibility, frames, occlusion);
		}

		// Code Modification - RTAO Far Field: its own history, reprojected like the near one but nearest cell only and
		// longer (64 frames), because each cell gets a new far ray only every fourth frame and the term is smooth.
		if (FarFieldOn())
		{
			float farVisibility = 1.0, farFrames = 0.0;
			if (depth < 1.0)
			{
				bool bFarHistory = false;
				if (g_params2.x > 0.5 && FarHistoryValid())
				{
					const float3 position = WorldPosition(float2(pixel) + 0.5, depth);
					const float4 prevClip = mul(g_prevViewProj, float4(position, 1.0));
					if (prevClip.w > 0.0)
					{
						const float2 prevUV = prevClip.xy / prevClip.w * float2(0.5, -0.5) + 0.5;
						const uint2 prevSize = g_params4.xy;
						const float prevScale = float(FullSize().x) / float(max(prevSize.x, 1u));
						const int2 c = int2(floor((prevUV * float2(FullSize()) - g_params3.zw) / prevScale));
						if (all(c >= 0) && all(c < int2(prevSize))
						    && abs(g_inputD.Load(int3(c, 0)) * g_cameraPos.w - prevClip.w) <= g_params2.y * prevClip.w)
						{
							const float2 h = g_farB.Load(int3(c, 0));
							farVisibility = h.x;
							farFrames = h.y * 64.0;
							bFarHistory = true;
						}
					}
				}
				const float2 farRaw = g_farA.Load(int3(cell, 0));
				if (farRaw.y > 0.5)
				{
					farFrames = min(farFrames + 1.0, 64.0);
					farVisibility = bFarHistory ? lerp(farVisibility, farRaw.x, 1.0 / farFrames) : farRaw.x;
				}
			}
			g_outputColor[cell] = float4(farVisibility, farFrames / 64.0, 0.0, 0.0);
		}
		// End of Code Modification - RTAO Far Field

		// A tile is uniform only once its history is long enough for single rays to have averaged out.
		const bool bConverged = depth >= 1.0 || result.y >= 4.0;
		if (!(bConverged && result.x > 0.98))
			InterlockedAnd(gs_tileOpen, 0u);
		if (!(bConverged && result.x < 0.02))
			InterlockedAnd(gs_tileOccluded, 0u);

		g_outputA[cell] = result;
	}

	GroupMemoryBarrierWithGroupSync();
	if (vGroupIndex == 0)
		g_outputB[vGroup.xy] = gs_tileOpen ? kTileOpen : (gs_tileOccluded ? kTileOccluded : kTileMixed);
}

// ---------------------------------------------------------------------------------------------------------------------
// FilterCS: 3x3 a-trous step of g_dispatch.x cells, weighted by plane distance and normal similarity.
//   t12 (g_inputA): input (x visibility, y frames, zw direction)   t14 (g_inputC): traced depth of this frame
//   t15 (g_inputD): tile classification of TemporalCS
//   u0  (g_outputA): output

[numthreads(8, 8, 1)]
void FilterCS(uint3 vThread : SV_DispatchThreadID, uint3 vGroup : SV_GroupID)
{
	const uint2 cell = vThread.xy;
	if (any(cell >= TraceSize()))
		return;

	const float4 center = g_inputA.Load(int3(cell, 0));
	const float depth = g_inputC.Load(int3(cell, 0));
	// The groups match the tiles, so a uniform tile leaves its whole group without filtering work.
	const float tile = g_inputD.Load(int3(vGroup.xy, 0));
	if (depth >= 1.0 || g_params5.x < 0.5 || tile != kTileMixed)
	{
		g_outputA[cell] = center;
		return;
	}

	const uint2 pixel = TracedPixel(cell, g_params3.xy);
	const float3 normal = DecodeNormal(g_normals.Load(int3(pixel, 0)));
	const float3 position = WorldPosition(float2(pixel) + 0.5, depth);
	const float viewDepth = depth * g_cameraPos.w;

	// Converged history needs less blur: the kernel shrinks as frames accumulate.
	const float strength = saturate(4.0 / max(center.y, 1.0)) * 0.75 + 0.25;
	const int step = int(g_dispatch.x);

	float sum = center.x;
	float3 occlusionSum = OcclusionVector(center.x, center.zw);
	float weightSum = 1.0;
	[unroll]
	for (int y = -1; y <= 1; ++y)
	{
		[unroll]
		for (int x = -1; x <= 1; ++x)
		{
			if (x == 0 && y == 0)
				continue;
			const int2 c = int2(cell) + int2(x, y) * step;
			if (any(c < 0) || any(c >= int2(TraceSize())))
				continue;
			const float d = g_inputC.Load(int3(c, 0));
			if (d >= 1.0)
				continue;
			const uint2 p = TracedPixel(uint2(c), g_params3.xy);
			const float3 n = DecodeNormal(g_normals.Load(int3(p, 0)));
			const float3 pos = WorldPosition(float2(p) + 0.5, d);
			const float planeDistance = abs(dot(pos - position, normal));
			const float wDepth = exp(-planeDistance / (0.01 * viewDepth + 0.02));
			const float wNormal = pow(saturate(dot(n, normal)), 8.0);
			const float wKernel = (x == 0 || y == 0) ? 0.5 : 0.25;
			const float w = wDepth * wNormal * wKernel * strength;
			const float4 s = g_inputA.Load(int3(c, 0));
			sum += s.x * w;
			occlusionSum += OcclusionVector(s.x, s.zw) * w;
			weightSum += w;
		}
	}

	g_outputA[cell] = HistoryValue(sum / weightSum, center.y, occlusionSum / weightSum);
}

// ---------------------------------------------------------------------------------------------------------------------
// CompositeCS (full resolution)
//   t12 (g_inputA): denoised visibility and direction (traced resolution)   t14 (g_inputC): traced depth of this frame
//   t13 (g_inputB): raw trace result (debug views)                           t15 (g_inputD): tile classification (debug)
//   u2  (g_outputColor): directional occlusion in the encoding of the SSDO stage

// Multi-bounce approximation of Jimenez et al. 2016, "Practical Realtime Strategies for Accurate Indirect Occlusion":
// bright surfaces receive light bounced inside the occluded region, so they darken less.
float MultiBounce(float visibility, float albedo)
{
	const float a = 2.0404 * albedo - 0.3324;
	const float b = -4.7951 * albedo + 0.6417;
	const float c = 2.7552 * albedo + 0.6903;
	return max(visibility, ((visibility * a + b) * visibility + c) * visibility);
}

// Code Modification - RTAO Normal Detail: one ray per pixel against the triangles sees the geometry only, so surfaces
// whose relief lives in the normal map (rocks, bark) come out flat. GT-SSDO adds the self occlusion of a shading normal
// tilted against the geometry (r_ssdoGTDetail); the same term is applied here, built the same way: the plane of the
// geometry comes from the depth buffer, the candidate that agrees best with the shading normal is the surface.
float PlaneCosine(float3 alongX, float3 alongY, float3 center, float3 shadingNormal)
{
	float3 planeNormal = cross(alongY, alongX);
	const float lengthSquared = dot(planeNormal, planeNormal);
	if (lengthSquared <= 0.0)
		return -1.0;
	planeNormal *= (dot(planeNormal, center) > 0.0 ? -1.0 : 1.0) * rsqrt(lengthSquared);
	return dot(planeNormal, shadingNormal);
}

float NormalDetailVisibility(int2 pixel, float depth, float strength)
{
	const int2 size = int2(FullSize()) - 1;
	const float dL1 = g_linearDepth.Load(int3(clamp(pixel + int2(-1, 0), 0, size), 0));
	const float dL2 = g_linearDepth.Load(int3(clamp(pixel + int2(-2, 0), 0, size), 0));
	const float dR1 = g_linearDepth.Load(int3(clamp(pixel + int2(1, 0), 0, size), 0));
	const float dR2 = g_linearDepth.Load(int3(clamp(pixel + int2(2, 0), 0, size), 0));
	const float dU1 = g_linearDepth.Load(int3(clamp(pixel + int2(0, -1), 0, size), 0));
	const float dU2 = g_linearDepth.Load(int3(clamp(pixel + int2(0, -2), 0, size), 0));
	const float dD1 = g_linearDepth.Load(int3(clamp(pixel + int2(0, 1), 0, size), 0));
	const float dD2 = g_linearDepth.Load(int3(clamp(pixel + int2(0, 2), 0, size), 0));

	// A side counts if its two pixels continue to the center in a straight line, which rules out the far side of an edge.
	const float tolerance = 0.001 * depth;
	const bool validL = abs(2.0 * dL1 - dL2 - depth) < tolerance;
	const bool validR = abs(2.0 * dR1 - dR2 - depth) < tolerance;
	const bool validU = abs(2.0 * dU1 - dU2 - depth) < tolerance;
	const bool validD = abs(2.0 * dD1 - dD2 - depth) < tolerance;

	const float2 p = float2(pixel) + 0.5;
	const float3 center = WorldPosition(p, depth) - g_cameraPos.xyz;
	const float3 alongL = center - (WorldPosition(p + float2(-1, 0), dL1) - g_cameraPos.xyz);
	const float3 alongR = (WorldPosition(p + float2(1, 0), dR1) - g_cameraPos.xyz) - center;
	const float3 alongU = center - (WorldPosition(p + float2(0, -1), dU1) - g_cameraPos.xyz);
	const float3 alongD = (WorldPosition(p + float2(0, 1), dD1) - g_cameraPos.xyz) - center;
	const float3 shadingNormal = DecodeNormal(g_normals.Load(int3(pixel, 0)));

	float bestCosine = -1.0;
	if (validL && validU) bestCosine = max(bestCosine, PlaneCosine(alongL, alongU, center, shadingNormal));
	if (validR && validU) bestCosine = max(bestCosine, PlaneCosine(alongR, alongU, center, shadingNormal));
	if (validL && validD) bestCosine = max(bestCosine, PlaneCosine(alongL, alongD, center, shadingNormal));
	if (validR && validD) bestCosine = max(bestCosine, PlaneCosine(alongR, alongD, center, shadingNormal));
	if (bestCosine <= 0.0)
		return 1.0;

	// Normal maps rarely tilt a surface by more than about 60 degrees; beyond, the geometry normal is wrong (silhouettes).
	const float cosAngle = saturate(bestCosine);
	const float reliability = saturate((cosAngle - 0.3) / 0.2);
	return saturate(1.0 - strength * (1.0 - cosAngle) * 0.5 * reliability);
}
// End of Code Modification - RTAO Normal Detail

[numthreads(8, 8, 1)]
void CompositeCS(uint3 vThread : SV_DispatchThreadID)
{
	const uint2 pixel = vThread.xy;
	if (any(pixel >= FullSize()))
		return;

	const float4 screenAO = ScreenAOValid() ? g_screenAO.Load(int3(pixel, 0)) : float4(0.5, 0.5, 0.5, 0.0);
	const float depth = g_linearDepth.Load(int3(pixel, 0));
	if (depth >= 1.0)
	{
		g_outputColor[pixel] = screenAO;
		return;
	}

	const float viewDepth = depth * g_cameraPos.w;
	const float3 position = WorldPosition(float2(pixel) + 0.5, depth);
	const float distance = length(position - g_cameraPos.xyz);

	// Joint bilateral upsample: the four nearest traced cells, weighted by their bilinear weight and depth similarity.
	const float scale = float(TraceScale());
	const float2 cellPos = (float2(pixel) - g_params3.xy) / scale;
	const int2 base = int2(floor(cellPos));
	const float2 f = cellPos - float2(base);
	float sum = 0.0, weightSum = 0.0;
	float3 occlusionSum = 0.0;
	float rawSum = 0.0, castSum = 0.0;
	[unroll]
	for (int y = 0; y < 2; ++y)
	{
		[unroll]
		for (int x = 0; x < 2; ++x)
		{
			const int2 c = clamp(base + int2(x, y), int2(0, 0), int2(TraceSize()) - 1);
			const float d = g_inputC.Load(int3(c, 0)) * g_cameraPos.w;
			const float wBilinear = (x ? f.x : 1.0 - f.x) * (y ? f.y : 1.0 - f.y) + 1e-2;
			const float wDepth = 1.0 / (1e-3 + abs(d - viewDepth) / max(viewDepth, 1e-3) * 50.0);
			const float w = wBilinear * wDepth;
			const float4 h = g_inputA.Load(int3(c, 0));
			sum += h.x * w;
			occlusionSum += OcclusionVector(h.x, h.zw) * w;
			const float4 raw = g_inputB.Load(int3(c, 0));
			rawSum += raw.x * w;
			castSum += (abs(raw.y - kRawBvhRay) < 0.1 ? 1.0 : 0.0) * w;
			weightSum += w;
		}
	}
	float visibility = sum / weightSum;
	float3 occlusion = occlusionSum / weightSum;

	if (ScreenAOValid())
	{
		const float screenVisibility = ScreenAOVisibility(screenAO);
		const float3 screenOcclusion = ScreenAODirection(screenAO) * (1.0 - screenVisibility);
		if (g_params2.z > 0.5)
		{
			// The BVH covers the surroundings of the camera; beyond, the screen space result takes over.
			const float coverage = saturate((g_params1.z + g_params1.w - distance) / max(g_params1.w, 1e-3));
			visibility = lerp(screenVisibility, visibility, coverage);
			occlusion = lerp(screenOcclusion, occlusion, coverage);
		}
		else if (screenVisibility < visibility)
		{
			// The BVH is still being built: the depth buffer steps alone miss off screen occluders, the screen space
			// result misses nothing it can see, so the darker of both is the better guess.
			visibility = screenVisibility;
			occlusion = screenOcclusion;
		}
	}
	// Code Modification - RTAO Max Distance: a distance set by the user (r_RTAO_MaxDistance) ends the rays there even
	// without a screen space result to fade to; the automatic one keeps the original behaviour.
	else if ((g_params0.w & 0x100u) != 0 && g_params2.z > 0.5)
	{
		const float coverage = saturate((g_params1.z + g_params1.w - distance) / max(g_params1.w, 1e-3));
		visibility = lerp(1.0, visibility, coverage);
		occlusion *= coverage;
	}
	// End of Code Modification - RTAO Max Distance

	// Code Modification - RTAO Far Field: the far segment starts where the near ray ends, so the visibilities multiply.
	// Its cells are few and smooth: a plain bilinear read of the nearest traced cell's history is enough. Beyond the BVH
	// coverage the far term fades out with the near one.
	if (FarFieldOn() && g_params2.z > 0.5)
	{
		const int2 c = clamp(int2(round(cellPos)), int2(0, 0), int2(TraceSize()) - 1);
		const float2 far = g_farA.Load(int3(c, 0));
		const float coverage = saturate((g_params1.z + g_params1.w - distance) / max(g_params1.w, 1e-3));
		const float farVisibility = lerp(1.0, far.x, coverage);
		// The direction stays the near one; the far occlusion has no preferred side, so it only lowers the coherence.
		visibility *= farVisibility;
	}
	// End of Code Modification - RTAO Far Field

	// How aligned the occluded directions are: the length of their mean against the occlusion they add up to.
	float coherence = saturate(length(occlusion) / max(1.0 - visibility, 1e-3));

	// Code Modification - RTAO Power: contrast of the ray traced occlusion; 1 (the default) leaves it untouched.
	if (g_params6.x != 1.0)
		visibility = pow(saturate(visibility), g_params6.x);
	// End of Code Modification - RTAO Power

	// Code Modification - RTAO Normal Detail: g_dispatch.w is r_RTAO_NormalDetailStrength as float bits, 0 when GT-SSDO already adds it.
	if (g_dispatch.w != 0)
		visibility *= NormalDetailVisibility(int2(pixel), depth, asfloat(g_dispatch.w));
	// End of Code Modification - RTAO Normal Detail

	if (g_params2.w > 0.5)
	{
		const float3 albedo = g_diffuse.Load(int3(pixel, 0)).xyz;
		visibility = MultiBounce(visibility, dot(albedo * albedo, float3(0.2126, 0.7152, 0.0722)));
	}

	// Code Modification - RTAO Screen Detail: with r_RTAO_ScreenDetail the screen space method runs under the rays and draws
	// the small contacts (crevices, grass blades) that one ray per pixel averages away. It is combined after r_RTAO_Power and
	// the multi-bounce lift, which used to brighten its detail: turning the rays on never removes what the screen space method
	// alone shows. The darker of both is kept, never their product, so a contact that both find is not darkened twice.
	if (ScreenAOValid() && g_dispatch.z != 0)
	{
		const float screenVisibility = ScreenAOVisibility(screenAO);
		if (screenVisibility < visibility)
		{
			// r_RTAO_CombinedStrength below 1 lets the screen space result act only partly on top.
			const float weight = saturate(g_params6.y);
			visibility = lerp(visibility, screenVisibility, weight);
			occlusion = lerp(occlusion, ScreenAODirection(screenAO) * (1.0 - screenVisibility), weight);
			coherence = saturate(length(occlusion) / max(1.0 - visibility, 1e-3));
		}
	}
	// End of Code Modification - RTAO Screen Detail

	const uint debugMode = g_params0.w & 0xFFu; // Code Modification - RTAO Max Distance: bit 8 is the distance flag
	if (debugMode == 1)
		visibility = rawSum / weightSum;
	else if (debugMode == 2)
		visibility = sum / weightSum;
	else if (debugMode == 3)
		visibility = 1.0 - saturate(castSum / weightSum) * 0.8;
	else if (debugMode == 4)
		visibility = g_params2.z > 0.5 ? 1.0 : 0.2;
	else if (debugMode == 5)
	{
		// Tile classification: open bright, occluded dark, mixed (filtered) mid grey.
		const float tile = g_inputD.Load(int3(uint2(clamp(base, int2(0, 0), int2(TraceSize()) - 1)) / kTileSize, 0));
		visibility = tile == kTileOpen ? 1.0 : (tile == kTileOccluded ? 0.05 : 0.4);
	}
	// Code Modification - RTAO Debug Screen Space: the screen space partner alone, before it is combined with the rays.
	else if (debugMode == 6)
		visibility = ScreenAOValid() ? ScreenAOVisibility(screenAO) : 1.0;
	// End of Code Modification - RTAO Debug Screen Space

	// Code Modification - RTAO History Guard: never hand a non-finite value to the lighting.
	if (!(visibility >= 0.0))
		visibility = 1.0;
	if (any(!isfinite(occlusion)))
		occlusion = 0.0;
	// End of Code Modification - RTAO History Guard
	// The encoding of CTAO_EncodeOutput: the occluded direction with a length of up to the obscurance.
	const float obscurance = 1.0 - sqrt(saturate(visibility));
	const float len = length(occlusion);
	const float3 direction = len > 1e-4 ? occlusion / len * (obscurance * coherence) : float3(0, 0, 0);

	g_outputColor[pixel] = float4(direction * 0.5 + 0.5, obscurance);
}
// End of Code Modification - RTAO
