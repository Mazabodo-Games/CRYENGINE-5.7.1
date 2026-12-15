// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionGeometry.h"

namespace WaterVolumePlanarReflections
{
// Code Modification - Water Volume Planar Reflections: Local look-at helper used by the
// mirrored recursive camera setup in water-volume planar reflections.
Matrix34 BuildMirrorLookAt(const Vec3& dir, const Vec3& up)
{
	Matrix34 M;
	Vec3 xAxis;
	Vec3 yAxis;
	Vec3 zAxis;
	Vec3 upVector = up;

	yAxis = -dir.GetNormalizedSafe(Vec3(0.0f, 1.0f, 0.0f));
	xAxis = upVector.Cross(yAxis);
	if (xAxis.GetLengthSquared() <= 1e-6f)
	{
		// Pick a stable fallback up vector when the reflected camera is looking almost
		// straight along its up axis, otherwise the mirrored basis can collapse to NaNs.
		upVector = (fabs_tpl(yAxis.z) < 0.95f) ? Vec3(0.0f, 0.0f, 1.0f) : Vec3(0.0f, 1.0f, 0.0f);
		xAxis = upVector.Cross(yAxis);
	}
	xAxis.NormalizeSafe(Vec3(1.0f, 0.0f, 0.0f));
	zAxis = xAxis.Cross(yAxis).GetNormalized();

	M(0, 0) = xAxis.x;
	M(0, 1) = yAxis.x;
	M(0, 2) = zAxis.x;
	M(0, 3) = 0.0f;

	M(1, 0) = xAxis.y;
	M(1, 1) = yAxis.y;
	M(1, 2) = zAxis.y;
	M(1, 3) = 0.0f;

	M(2, 0) = xAxis.z;
	M(2, 1) = yAxis.z;
	M(2, 2) = zAxis.z;
	M(2, 3) = 0.0f;

	return M;
}
// End of Code Modification - Water Volume Planar Reflections

// Code Modification - Water Volume Planar Reflections: Build world-to-reflection UV projection
// matrix from the recursive mirrored camera and reflection target dimensions.
Matrix44A BuildTexgenMatrix(const CCamera& reflectionCamera, const CTexture* pReflectionTarget)
{
	CRY_ASSERT(pReflectionTarget);

	CCamera tempCamera = reflectionCamera;
	tempCamera.CalculateRenderMatrices();
	const Matrix44A viewMatrix = tempCamera.GetRenderViewMatrix();
	const Matrix44A projectionMatrix = tempCamera.GetRenderProjectionMatrix();

	const float targetWidth = max(1.0f, static_cast<float>(pReflectionTarget->GetWidth()));
	const float targetHeight = max(1.0f, static_cast<float>(pReflectionTarget->GetHeight()));
	const Matrix44A scaleBiasMatrix(
		0.5f, 0.0f, 0.0f, 0.0f,
		0.0f, -0.5f, 0.0f, 0.0f,
		0.0f, 0.0f, 0.5f, 0.0f,
		0.5f + 0.5f / targetWidth, 0.5f + 1.0f / targetHeight, 0.5f, 1.0f);

	return viewMatrix * (projectionMatrix * scaleBiasMatrix);
}
// End of Code Modification - Water Volume Planar Reflections

// Code Modification - Water Volume Planar Reflections Clip Plane: Build the same
// view/projection pair that CRenderView::CalculateViewInfo uses for draw-to-texture
// recursive passes. Using CCamera::CalculateRenderMatrices() here produces a
// non-reversed symmetric projection, which makes the oblique clip drift with the
// reflected camera height instead of staying locked to the water plane.
Matrix44A BuildRenderViewMatrix(const CCamera& camera)
{
	Matrix34_tpl<f64> cameraMatrix = camera.GetMatrix();
	cameraMatrix.OrthonormalizeFast();

	Matrix44_tpl<f64> cameraMatrixTransposed = cameraMatrix.GetTransposed();
	Vec4_tpl<f64> row1 = cameraMatrixTransposed.GetRow4(1);
	cameraMatrixTransposed.SetRow4(1, cameraMatrixTransposed.GetRow4(2));
	cameraMatrixTransposed.SetRow4(2, Vec4_tpl<f64>(-row1.x, -row1.y, -row1.z, -row1.w));

	Matrix44_tpl<f64> viewMatrix;
	mathMatrixLookAtInverse(&viewMatrix, &cameraMatrixTransposed);
	return Matrix44A((Matrix44_tpl<f32>)viewMatrix);
}

Matrix44A BuildRenderProjectionMatrix(const CCamera& camera)
{
	float left;
	float right;
	float bottom;
	float top;
	camera.GetAsymmetricFrustumParams(left, right, bottom, top);

	Matrix44A projectionMatrix;
	mathMatrixPerspectiveOffCenterReverseDepth(&projectionMatrix, left, right, bottom, top, camera.GetNearPlane(), camera.GetFarPlane());
	return projectionMatrix;
}
// End of Code Modification - Water Volume Planar Reflections Clip Plane

bool BuildObliqueClipCoefficients(const CCamera& camera, const Plane& worldClipPlane, Plane& outClipCoefficients)
{
	// Code Modification - Water Volume Planar Reflections Clip Plane: This helper
	// creates the oblique camera/projection form of the real water surface plane.
	// It is not another water surface; it is only the projection-space representation
	// required to clip the mirrored recursive camera.
	const Matrix44A viewMatrix = BuildRenderViewMatrix(camera);
	const Matrix44A projectionMatrix = BuildRenderProjectionMatrix(camera);

	Plane viewClipPlane = TransformPlane2(viewMatrix.GetInverted(), worldClipPlane);
	if (viewClipPlane.d > 0.0f)
		viewClipPlane = -viewClipPlane;

	float left;
	float right;
	float bottom;
	float top;
	camera.GetAsymmetricFrustumParams(left, right, bottom, top);

	const float nearPlane = camera.GetNearPlane();
	const float farPlane = camera.GetFarPlane();
	const float farScale = farPlane / max(nearPlane, 0.001f);
	const Vec3 farCorners[4] =
	{
		Vec3(right * farScale, top * farScale, -farPlane),
		Vec3(left * farScale, top * farScale, -farPlane),
		Vec3(left * farScale, bottom * farScale, -farPlane),
		Vec3(right * farScale, bottom * farScale, -farPlane)
	};

	float maxPlaneDistance = 0.0f;
	for (int i = 0; i < CRY_ARRAY_COUNT(farCorners); ++i)
		maxPlaneDistance = max(maxPlaneDistance, viewClipPlane | farCorners[i]);

	if (maxPlaneDistance <= 0.001f)
		return false;

	// Code Modification - Water Volume Planar Reflections Clip Plane: Reverse-depth
	// oblique clipping must keep camera-depth ordering. The previous raw clip-plane
	// coefficients made the depth buffer depend mostly on distance from the water
	// plane, so reflected geometry looked alpha-blended and self-overlapped.
	const float clipScale = farPlane / maxPlaneDistance;
	Plane reverseDepthObliquePlane;
	reverseDepthObliquePlane.n = Vec3(0.0f, 0.0f, -1.0f) - viewClipPlane.n * clipScale;
	reverseDepthObliquePlane.d = -viewClipPlane.d * clipScale;

	outClipCoefficients = TransformPlane2(projectionMatrix.GetInverted(), reverseDepthObliquePlane);
	return true;
}
// End of Code Modification - Water Volume Planar Reflections Clip Plane

// Code Modification - Water Volume Planar Reflections Clip Plane: Applies a world-space
// water plane as an oblique clip plane for the mirrored recursive camera. This clips by
// the water level itself instead of by camera distance, which prevents below-surface
// geometry from leaking into the planar reflection.
bool ApplyClipPlane(CCamera& reflectionCamera, const Plane& waterPlane)
{
	const float normalLengthSq = waterPlane.n.GetLengthSquared();
	if (normalLengthSq < 1e-6f)
	{
		reflectionCamera.SetObliqueClipPlaneEnabled(false);
		return false;
	}

	const float normalLength = sqrt_tpl(normalLengthSq);
	Plane normalizedPlane;
	normalizedPlane.n = waterPlane.n / normalLength;
	normalizedPlane.d = waterPlane.d / normalLength;

	// Code Modification - Water Volume Planar Reflections Clip Plane: Reflection cameras are
	// mirrored to the opposite side of the water plane. Keep the half-space opposite to that
	// mirrored camera so the clip is anchored to the water height instead of behaving like a
	// camera-height cull. A wrong orientation cuts the visible reflected scene instead of only
	// slicing geometry below the water plane.
	const float cameraSide = reflectionCamera.GetPosition().Dot(normalizedPlane.n) - normalizedPlane.d;
	if (cameraSide > 0.0f)
	{
		normalizedPlane.n = -normalizedPlane.n;
		normalizedPlane.d = -normalizedPlane.d;
	}
	// End of Code Modification - Water Volume Planar Reflections Clip Plane

	Plane equationPlane;
	equationPlane.n = normalizedPlane.n;
	equationPlane.d = -normalizedPlane.d;

	Plane clipCoefficients;
	if (!BuildObliqueClipCoefficients(reflectionCamera, equationPlane, clipCoefficients))
	{
		reflectionCamera.SetObliqueClipPlaneEnabled(false);
		return false;
	}

	reflectionCamera.SetObliqueClipPlane(clipCoefficients);
	reflectionCamera.SetObliqueClipPlaneEnabled(true);
	return true;
}
// End of Code Modification - Water Volume Planar Reflections Clip Plane

// Code Modification - Water Volume Planar Reflections Camera: Keep the mirrored-camera
// construction together with the planar projection helpers. The water stage still controls
// when the recursive view is rendered, while this module owns how the view is mirrored.
SMirroredCameraResult BuildMirroredCamera(CCamera& reflectionCamera, const Plane& dominantPlane, const int32 targetWidth, const int32 targetHeight, const float maxViewDistance, const float cameraOffsetScale)
{
	reflectionCamera.CalculateRenderMatrices();
	const Matrix44A recursiveViewMatrix = reflectionCamera.GetRenderViewMatrix();
	const Vec3 previousPosition = reflectionCamera.GetPosition();

	// Code Modification - Water Volume Planar Reflections Clip Plane: This is the
	// real water-volume plane in world space. The oblique clip plane used later by
	// ApplyClipPlane is derived from this plane and should not be treated as a
	// separate visible water surface.
	Plane reflectionPlane = dominantPlane;
	if ((previousPosition | reflectionPlane.n) - reflectionPlane.d < 0.0f)
	{
		reflectionPlane.d = -reflectionPlane.d;
		reflectionPlane.n = -reflectionPlane.n;
	}
	// End of Code Modification - Water Volume Planar Reflections Clip Plane

	const Vec3 previousDirection = Vec3(recursiveViewMatrix(0, 2), recursiveViewMatrix(1, 2), recursiveViewMatrix(2, 2));
	const Vec3 previousUp = Vec3(recursiveViewMatrix(0, 1), recursiveViewMatrix(1, 1), recursiveViewMatrix(2, 1));
	const Vec3 mirroredDirection = -reflectionPlane.MirrorVector(previousDirection);
	const Vec3 mirroredUp = -reflectionPlane.MirrorVector(previousUp);
	const float planeDot = previousPosition.Dot(reflectionPlane.n) - reflectionPlane.d;
	const Vec3 mirroredPosition = previousPosition - reflectionPlane.n * 2.0f * planeDot;

	// The mirrored up vector already contains the main camera roll. Re-applying Euler
	// roll here would make the projected RT drift when the user tilts the camera.
	Matrix34 mirrorMatrix = BuildMirrorLookAt(mirroredDirection, mirroredUp);
	// Keep the legacy v3_1 offset as the default, but expose a scale for diagnosing small planar RT shifts.
	mirrorMatrix.SetTranslation(mirroredPosition + Vec3(mirroredDirection.x, mirroredDirection.y, 0.0f) * cameraOffsetScale);
	reflectionCamera.SetMatrix(mirrorMatrix);

	// SetFrustum already derives projection ratio from width/height. Multiplying width
	// by the previous camera ratio would make the recursive projection too wide.
	const float minDistance = clamp_tpl(reflectionCamera.GetNearPlane(), 0.02f, 1.0f);
	reflectionCamera.SetFrustum(
		targetWidth,
		targetHeight,
		reflectionCamera.GetFov(),
		minDistance,
		maxViewDistance);

	SMirroredCameraResult result;
	result.reflectionPlane = reflectionPlane;
	result.sourcePosition = previousPosition;
	result.sourceDirection = previousDirection.GetNormalizedSafe(Vec3(0.0f, 1.0f, 0.0f));
	return result;
}
// End of Code Modification - Water Volume Planar Reflections Camera
}

