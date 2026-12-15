// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include <CryMath/Cry_Math.h>

namespace WaterVolumePlanarReflections
{
int32 GetUpdateRate();
float GetUpdateMaxCameraDistance();
float GetUpdateMaxCameraAngle();
bool ShouldForceUpdateForTransition(int32 selectionMode, int32 transitionPhase);
bool HasBlurScaleChanged(float currentBlurScale, float previousBlurScale);
bool HasCameraMovedTooFar(const Vec3& cameraPosition, const Vec3& previousCameraPosition);
bool HasCameraRotatedTooFar(const Vec3& cameraDirection, const Vec3& previousCameraDirection);
}

