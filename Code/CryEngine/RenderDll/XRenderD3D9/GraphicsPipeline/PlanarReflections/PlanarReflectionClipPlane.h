// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include <CryMath/Cry_Camera.h>

namespace PlanarReflections
{
// Code Modification - Planar Reflection Clip Plane Depth: Keep the visible water
// surface independent from the plane used to reject reflected geometry. The safety
// margin prevents a user-controlled depth from moving the oblique plane through the
// reflected camera, where its preserved half-space would become undefined.
struct SClipPlaneDepthResult
{
	Plane clipPlane;
	float appliedDepth;
};

inline SClipPlaneDepthResult BuildBelowSurfaceClipPlane(
	const Plane& reflectionPlane,
	const CCamera& reflectedCamera,
	const float requestedDepth)
{
	SClipPlaneDepthResult result;
	result.clipPlane = reflectionPlane;
	result.appliedDepth = 0.0f;

	const float normalLengthSq = reflectionPlane.n.GetLengthSquared();
	if (normalLengthSq < 1e-6f)
		return result;

	const float normalLength = sqrt_tpl(normalLengthSq);
	result.clipPlane.n = reflectionPlane.n / normalLength;
	result.clipPlane.d = reflectionPlane.d / normalLength;

	const float clampedRequestedDepth = clamp_tpl(requestedDepth, 0.0f, 10.0f);
	const float reflectedCameraSide =
		reflectedCamera.GetPosition().Dot(result.clipPlane.n) - result.clipPlane.d;
	const float maximumSafeDepth = max(0.0f, -reflectedCameraSide - 0.005f);
	result.appliedDepth = min(clampedRequestedDepth, maximumSafeDepth);
	result.clipPlane.d -= result.appliedDepth;
	return result;
}
// End of Code Modification - Planar Reflection Clip Plane Depth
}

