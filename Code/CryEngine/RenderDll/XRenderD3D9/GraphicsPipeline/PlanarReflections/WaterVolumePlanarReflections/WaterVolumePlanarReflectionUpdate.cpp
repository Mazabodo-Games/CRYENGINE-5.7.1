// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionUpdate.h"

#include "WaterVolumePlanarReflectionBlur.h"
#include "WaterVolumePlanarReflectionTypes.h"

#include "../../../../Common/RendererCVars.h"

namespace WaterVolumePlanarReflections
{
int32 GetUpdateRate()
{
	return clamp_tpl(CRenderer::CV_r_watervolumeplanarreflection_update_rate, 0, 120);
}

float GetUpdateMaxCameraDistance()
{
	return clamp_tpl(CRenderer::CV_r_watervolumeplanarreflection_update_max_camera_distance, 0.0f, 10.0f);
}

float GetUpdateMaxCameraAngle()
{
	return clamp_tpl(CRenderer::CV_r_watervolumeplanarreflection_update_max_camera_angle, 0.0f, 45.0f);
}

bool ShouldForceUpdateForTransition(const int32 selectionMode, const int32 transitionPhase)
{
	// Code Modification - Water Volume Planar Reflection Selection: Mode 0 is the
	// explicit forced-nearest diagnostic/compatibility path, so it must render the
	// recursive target every frame even when the main view is looking away from water.
	// Otherwise the update-rate reuse path makes the RT stop changing and FPS jumps up,
	// which hides the exact off-screen planar behavior this mode exists to test.
	return selectionMode == 0 || (selectionMode > 0 && transitionPhase != eTransitionPhase_Stable);
	// End of Code Modification - Water Volume Planar Reflection Selection
}

bool HasBlurScaleChanged(float currentBlurScale, float previousBlurScale)
{
	return fabs_tpl(ClampBlurScale(currentBlurScale) - ClampBlurScale(previousBlurScale)) > 0.001f;
}

bool HasCameraMovedTooFar(const Vec3& cameraPosition, const Vec3& previousCameraPosition)
{
	const float maxCameraDistance = GetUpdateMaxCameraDistance();
	return maxCameraDistance > 0.0f && (cameraPosition - previousCameraPosition).GetLengthSquared() > sqr(maxCameraDistance);
}

bool HasCameraRotatedTooFar(const Vec3& cameraDirection, const Vec3& previousCameraDirection)
{
	const float maxCameraAngle = GetUpdateMaxCameraAngle();
	if (maxCameraAngle <= 0.0f)
		return false;

	const Vec3 lastCameraDirection = previousCameraDirection.GetNormalizedSafe(cameraDirection);
	const Vec3 currentCameraDirection = cameraDirection.GetNormalizedSafe(lastCameraDirection);
	const float minDirectionDot = cosf(DEG2RAD(maxCameraAngle));
	return lastCameraDirection.Dot(currentCameraDirection) < minDirectionDot;
}
}

