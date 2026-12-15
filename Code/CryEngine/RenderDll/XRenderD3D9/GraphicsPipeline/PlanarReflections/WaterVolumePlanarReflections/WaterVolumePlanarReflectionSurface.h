// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include <CryMath/Cry_Math.h>
#include <CryRenderer/IRenderer.h>
#include <CryRenderer/RenderElements/CREWaterVolume.h>

class CCamera;

namespace WaterVolumePlanarReflections
{
struct SSurfaceScreenMetrics
{
	float coverage;
	float centerProximity;
	float viewPresence;
};

bool CalculateSurfaceBounds(const CREWaterVolume::SParams& params, const Matrix34& objectMatrix, AABB& outBounds);
float CalculatePlanarScreenCoverage(const CCamera& camera, const AABB& bounds, const SRenderViewport& viewport);
bool ProjectSurfacePoint(const CCamera& camera, const SRenderViewport& viewport, const Vec3& position, Vec2& outScreenPos);
void AddSurfaceCoverageSample(const CCamera& camera, const SRenderViewport& viewport, const Vec3& position, Vec2& minScreenPos, Vec2& maxScreenPos, int32& visibleSampleCount);
SSurfaceScreenMetrics CalculateSurfaceScreenMetrics(const CCamera& camera, const CREWaterVolume::SParams& params, const Matrix34& objectMatrix, const SRenderViewport& viewport);
float CalculateSurfaceScreenCoverage(const CCamera& camera, const CREWaterVolume::SParams& params, const Matrix34& objectMatrix, const SRenderViewport& viewport);
}

