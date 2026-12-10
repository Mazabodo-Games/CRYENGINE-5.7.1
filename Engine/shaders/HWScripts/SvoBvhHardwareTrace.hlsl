// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - SVOGI Triangle Reflections Hardware Trace: Resolve primary reflection rays with inline DXR queries.
// BvhReflectionRayGenPS supplies the rays and BvhReflectionShadeHardwarePS shades the resulting hits.
// The DXR BLASes are built from the same packed triangle buffer used by software traversal, so a DXR primitive
// index selects the corresponding triangle slot within the mesh. Secondary reflection traversal lives in CryFX.
// The compute pass returns hit data for shading downstream and therefore does not select the diffuse GI mode.
//
//
// Compiled ahead of time with the Windows SDK compiler, because the shader system of the engine only produces
// Shader Model 5:
//   dxc -T cs_6_5 -E TraceCS -O3 -Fo SvoBvhHardwareTrace.cso SvoBvhHardwareTrace.hlsl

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
	// rgb = specular colour, a = smoothness: the reflection a reflected surface shows itself.
	float4 specularAndSmoothness;
	float4 diffuseUvScaleOffset; // Code Modification - BVH Hair Texture Coordinates: Shared with the software material record.
};

RaytracingAccelerationStructure   g_scene         : register(t0);
StructuredBuffer<SSvoBvhInstance> g_instances     : register(t1);
StructuredBuffer<float4>          g_triangles     : register(t2);
StructuredBuffer<uint2>           g_attributes    : register(t3);
StructuredBuffer<SSvoBvhMaterial> g_materials     : register(t4);
Texture2D<float4>                 g_rayOrigin     : register(t5);   // xyz = origin, w = weight (0 = no ray)
Texture2D<float4>                 g_rayDirection  : register(t6);   // xyz = direction, w = longest distance
Texture2DArray<float4>            g_materialAtlas0 : register(t7);   // one array per compression format, see CommonSVOBvh.cfi
Texture2DArray<float4>            g_materialAtlas1 : register(t8);
Texture2DArray<float4>            g_materialAtlas2 : register(t9);
SamplerState                      g_linearWrap    : register(s0);

RWTexture2D<float4>               g_outHit        : register(u0);   // x = distance (negative = miss), yz = barycentrics, w = sun visibility
RWTexture2D<float2>               g_outIds        : register(u1);   // x = instance index, y = triangle slot (whole numbers below 2^24, exact in a float)

cbuffer SParams : register(b0)
{
	float4 g_sunDirection;   // xyz = unit vector toward the sun, w = 1 when the sun shadow ray is wanted
	uint2  g_targetSize;
	uint2  g_padding;        // x = 1: hits facing away from the sun skip the shadow ray (RT Reflection Sun Backface Skip)
	                         // y = 1: back-lit alpha-tested hits start the shadow ray on the sun side and write w = 2 + visibility
	                         //        (RT Reflections Vegetation Translucency)
};

float2 UnpackUV(uint nPacked)
{
	return f16tof32(uint2(nPacked & 0xFFFFu, nPacked >> 16));
}

// Same decision as SvoBvhAlphaTestPasses of the software path, so both backends cut the same holes.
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
	// Code Modification - BVH Hair Texture Coordinates: Match the material UV used by the software alpha test.
	vUV = vUV * material.diffuseUvScaleOffset.xy + material.diffuseUvScaleOffset.zw;
	float3 vTC = float3(vUV, float(nCode & 1023u));
	// Finer mips of a slice may not have streamed in yet (see SvoBvhSampleMaterialAtlas).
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

[numthreads(8, 8, 1)]
void TraceCS(uint3 vThread : SV_DispatchThreadID)
{
	if (any(vThread.xy >= g_targetSize))
		return;

	float4 vOrigin = g_rayOrigin[vThread.xy];
	// Code Modification - RT Reflections Skip No-Ray Pixels: A pixel without a ray (w = 0, or a negative hole weight) is never
	// read back: the hit shading, the lightweight shading and the water shading only load the hit of pixels whose ray
	// generation wrote w above 0, so neither the direction nor the hit and ids writes are needed. Traced pixels are unchanged.
	if (!(vOrigin.w > 0.0f))
		return;
	// End of Code Modification - RT Reflections Skip No-Ray Pixels
	float4 vDirection = g_rayDirection[vThread.xy];

	float4 vHit = float4(-1.0f, 0.0f, 0.0f, 1.0f);
	float2 vIds = 0;

	if (vOrigin.w > 0.0f)
	{
		RayDesc ray;
		ray.Origin = vOrigin.xyz;
		ray.Direction = vDirection.xyz;
		ray.TMin = 0.0f;
		ray.TMax = vDirection.w;

		// Instances whose subsets are all opaque are flagged FORCE_OPAQUE when the top level structure is built, so the
		// loop below only runs for candidates that really need the alpha test.
		// Code Modification - RT Reflections Query Flags: The scene holds triangles only, so the procedural candidate handling
		// is compiled out of both queries.
		RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
		// End of Code Modification - RT Reflections Query Flags
		// Code Modification - RT Player Body: Reflection rays leave out the meshes tagged shadow only (eSvoBvhHardwareMask_ShadowOnly
		// 0x20), which cast shadows but are hidden from recursive passes. Without such tags the mask reaches every instance, as 0xFF did.
		query.TraceRayInline(g_scene, RAY_FLAG_NONE, 0xFFu & ~0x20u, ray);
		// End of Code Modification - RT Player Body
		while (query.Proceed())
		{
			if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
			{
				if (AlphaTestPasses(query.CandidateInstanceID(), query.CandidatePrimitiveIndex(), query.CandidateTriangleBarycentrics()))
					query.CommitNonOpaqueTriangleHit();
			}
		}

		if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
		{
			const float t = query.CommittedRayT();
			const uint nInstance = query.CommittedInstanceID();
			vHit.x = t;
			vHit.yz = query.CommittedTriangleBarycentrics();
			vIds = float2(nInstance, g_instances[nInstance].triOffset + query.CommittedPrimitiveIndex());

			// Code Modification - RT Reflection Sun Backface Skip: A shadow ray toward the back of the hit surface crosses that
			// surface right away, so a back-facing hit is shadowed without tracing. Alpha-tested materials keep the ray,
			// because the ray may leave through a cut-out hole.
			bool bSunBackface = false;
			[branch]
			if (g_sunDirection.w > 0.0f && g_padding.x != 0u)
			{
				SSvoBvhInstance instance = g_instances[nInstance];
				const uint nSlot = instance.triOffset + query.CommittedPrimitiveIndex();
				const uint nSubset = asuint(g_triangles[nSlot * 3 + 0].w);
				const float fAlphaRef = g_materials[instance.materialOffset + nSubset].diffuseAndAlphaRef.a;
				[branch]
				if (fAlphaRef <= 0.0f || fAlphaRef > 1.0f)
				{
					const float3x3 mObjectToWorld = float3x3(instance.objectToWorld0.xyz, instance.objectToWorld1.xyz, instance.objectToWorld2.xyz);
					const float3 v0 = g_triangles[nSlot * 3 + 0].xyz;
					float3 vNormal = cross(mul(mObjectToWorld, g_triangles[nSlot * 3 + 1].xyz - v0), mul(mObjectToWorld, g_triangles[nSlot * 3 + 2].xyz - v0));
					vNormal = dot(vNormal, ray.Direction) > 0.0f ? -vNormal : vNormal;
					bSunBackface = dot(vNormal, g_sunDirection.xyz) <= 0.0f;
				}
			}
			if (bSunBackface)
				vHit.w = 0.0f;
			else
			// End of Code Modification - RT Reflection Sun Backface Skip
			if (g_sunDirection.w > 0.0f)
			{
				// Shadow ray from just in front of the hit, on the side the reflection ray arrived from.
				RayDesc shadowRay;
				shadowRay.Origin = ray.Origin + ray.Direction * t - ray.Direction * (0.01f + 0.002f * t);
				// Code Modification - RT Reflections Vegetation Translucency: From the ray side a back-lit leaf always shadows itself.
				// Starting just past it on the sun side, the visibility is whether sun light reaches the back of the leaf, which the
				// hit shading uses for the light passing through leaves and grass. It is written as 2 + visibility: the front of such
				// a card keeps its original self-shadow (0), which the hit shading decodes (SvoBvhDecodeSunVisibility).
				bool bSunSideShadow = false;
				[branch]
				if (g_padding.y != 0u)
				{
					SSvoBvhInstance shadowInstance = g_instances[nInstance];
					const uint nShadowSlot = shadowInstance.triOffset + query.CommittedPrimitiveIndex();
					const float3x3 mShadowObjectToWorld = float3x3(shadowInstance.objectToWorld0.xyz, shadowInstance.objectToWorld1.xyz, shadowInstance.objectToWorld2.xyz);
					const float3 vShadow0 = g_triangles[nShadowSlot * 3 + 0].xyz;
					float3 vShadowNormal = cross(mul(mShadowObjectToWorld, g_triangles[nShadowSlot * 3 + 1].xyz - vShadow0),
						mul(mShadowObjectToWorld, g_triangles[nShadowSlot * 3 + 2].xyz - vShadow0));
					vShadowNormal = dot(vShadowNormal, ray.Direction) > 0.0f ? -vShadowNormal : vShadowNormal;
					// Only alpha-tested cards (leaves, grass); the back side of a closed opaque mesh is inside it.
					const float fShadowAlphaRef = g_materials[shadowInstance.materialOffset + asuint(g_triangles[nShadowSlot * 3 + 0].w)].diffuseAndAlphaRef.a;
					if (fShadowAlphaRef > 0.0f && fShadowAlphaRef <= 1.0f && dot(vShadowNormal, g_sunDirection.xyz) <= 0.0f)
					{
						shadowRay.Origin = ray.Origin + ray.Direction * t + normalize(-vShadowNormal) * (0.01f + 0.002f * t);
						bSunSideShadow = true;
					}
				}
				// End of Code Modification - RT Reflections Vegetation Translucency
				shadowRay.Direction = g_sunDirection.xyz;
				shadowRay.TMin = 0.0f;
				shadowRay.TMax = vDirection.w;

				RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> shadowQuery; // Code Modification - RT Reflections Query Flags
				// Code Modification - RT Player Body: The sun shadow ray at a reflection hit follows the shadow caster rule, as the RT sun
				// shadows do: it leaves out the meshes tagged reflection only (eSvoBvhHardwareMask_ReflectionOnly 0x40).
				shadowQuery.TraceRayInline(g_scene, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, 0xFFu & ~0x40u, shadowRay);
				// End of Code Modification - RT Player Body
				while (shadowQuery.Proceed())
				{
					if (shadowQuery.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
					{
						if (AlphaTestPasses(shadowQuery.CandidateInstanceID(), shadowQuery.CandidatePrimitiveIndex(), shadowQuery.CandidateTriangleBarycentrics()))
							shadowQuery.CommitNonOpaqueTriangleHit();
					}
				}
				vHit.w = shadowQuery.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 0.0f : 1.0f;
				vHit.w += bSunSideShadow ? 2.0f : 0.0f; // Code Modification - RT Reflections Vegetation Translucency
			}
		}
	}

	g_outHit[vThread.xy] = vHit;
	g_outIds[vThread.xy] = vIds;
}
// End of Code Modification - SVOGI Triangle Reflections Hardware Trace
