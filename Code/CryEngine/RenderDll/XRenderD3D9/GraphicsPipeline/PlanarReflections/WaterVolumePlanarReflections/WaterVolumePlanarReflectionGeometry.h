// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include <CryMath/Cry_Math.h>

class CCamera;
class CTexture;

namespace WaterVolumePlanarReflections
{
struct SMirroredCameraResult
{
	Plane reflectionPlane;
	Vec3  sourcePosition;
	Vec3  sourceDirection;
};

Matrix34 BuildMirrorLookAt(const Vec3& dir, const Vec3& up);
Matrix44A BuildTexgenMatrix(const CCamera& reflectionCamera, const CTexture* pReflectionTarget);
Matrix44A BuildRenderViewMatrix(const CCamera& camera);
Matrix44A BuildRenderProjectionMatrix(const CCamera& camera);
bool BuildObliqueClipCoefficients(const CCamera& camera, const Plane& worldClipPlane, Plane& outClipCoefficients);
bool ApplyClipPlane(CCamera& reflectionCamera, const Plane& waterPlane);
SMirroredCameraResult BuildMirroredCamera(CCamera& reflectionCamera, const Plane& dominantPlane, int32 targetWidth, int32 targetHeight, float maxViewDistance, float cameraOffsetScale);
}

