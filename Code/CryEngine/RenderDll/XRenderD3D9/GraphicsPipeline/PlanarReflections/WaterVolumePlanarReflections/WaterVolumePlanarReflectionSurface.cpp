// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionSurface.h"

namespace WaterVolumePlanarReflections
{
// Code Modification - Water Volume Planar Reflection Selection: WaterVolume render
// items can keep surface vertices in local space and move them through the render
// object matrix. Selection modes that raycast or measure screen coverage must use
// the transformed surface, otherwise a moved volume can be rejected and fall back to SSR.
bool CalculateSurfaceBounds(const CREWaterVolume::SParams& params, const Matrix34& objectMatrix, AABB& outBounds)
{
	if (!params.m_pVertices || params.m_numVertices == 0)
		return false;

	outBounds.Reset();
	for (size_t i = 0; i < params.m_numVertices; ++i)
		outBounds.Add(objectMatrix * params.m_pVertices[i].xyz);

	if (outBounds.IsReset())
		return false;

	const float surfaceBoundsPadding = 0.05f;
	outBounds.Expand(Vec3(surfaceBoundsPadding));
	return true;
}
// End of Code Modification - Water Volume Planar Reflection Selection

// Code Modification - Water Volume Planar Reflection Visibility: Estimate how much
// screen area the selected water-volume bounds occupy. The calculation is intentionally
// conservative near the camera; if the bounds cross the near plane, CalcScreenBounds
// returns the full viewport and the reflection remains enabled.
float CalculatePlanarScreenCoverage(const CCamera& camera, const AABB& bounds, const SRenderViewport& viewport)
{
	const int32 viewportWidth = max(1, viewport.width);
	const int32 viewportHeight = max(1, viewport.height);

	if (!camera.IsAABBVisible_E(bounds))
		return 0.0f;

	int32 screenBounds[4] = { 0, 0, viewportWidth, viewportHeight };
	camera.CalcScreenBounds(screenBounds, &bounds, viewportWidth, viewportHeight);

	const int32 minX = clamp_tpl(screenBounds[0], 0, viewportWidth);
	const int32 minY = clamp_tpl(screenBounds[1], 0, viewportHeight);
	const int32 maxX = clamp_tpl(screenBounds[2], 0, viewportWidth);
	const int32 maxY = clamp_tpl(screenBounds[3], 0, viewportHeight);
	const int32 screenWidth = max(0, maxX - minX);
	const int32 screenHeight = max(0, maxY - minY);

	return static_cast<float>(screenWidth * screenHeight) / static_cast<float>(viewportWidth * viewportHeight);
}
// End of Code Modification - Water Volume Planar Reflection Visibility

bool ProjectSurfacePoint(const CCamera& camera, const SRenderViewport& viewport, const Vec3& position, Vec2& outScreenPos)
{
	const int32 viewportWidth = max(1, viewport.width);
	const int32 viewportHeight = max(1, viewport.height);

	// Use the camera's render matrices so dominant-plane selection follows the same
	// frustum convention as the planar reflection render, including asymmetric views.
	CCamera tempCamera = camera;
	tempCamera.CalculateRenderMatrices();
	const Matrix44A viewProjectionMatrix = tempCamera.GetRenderViewMatrix() * tempCamera.GetRenderProjectionMatrix();

	Vec4 projected = Vec4(position, 1.0f) * viewProjectionMatrix;
	if (projected.w <= 0.001f)
		return false;

	projected.x /= projected.w;
	projected.y /= projected.w;

	if (projected.x < -1.0f || projected.x > 1.0f || projected.y < -1.0f || projected.y > 1.0f)
		return false;

	outScreenPos.x = (1.0f + projected.x) * static_cast<float>(viewportWidth) * 0.5f;
	outScreenPos.y = (1.0f - projected.y) * static_cast<float>(viewportHeight) * 0.5f;
	return true;
}

void AddSurfaceCoverageSample(const CCamera& camera, const SRenderViewport& viewport, const Vec3& position, Vec2& minScreenPos, Vec2& maxScreenPos, int32& visibleSampleCount)
{
	Vec2 screenPos;
	if (!ProjectSurfacePoint(camera, viewport, position, screenPos))
		return;

	minScreenPos.x = min(minScreenPos.x, screenPos.x);
	minScreenPos.y = min(minScreenPos.y, screenPos.y);
	maxScreenPos.x = max(maxScreenPos.x, screenPos.x);
	maxScreenPos.y = max(maxScreenPos.y, screenPos.y);
	++visibleSampleCount;
}

// Code Modification - Water Volume Planar Reflection Visibility: Derive both visible
// screen coverage and screen-center proximity from the projected water surface. The
// dominant planar RT should follow the surface the player is mostly looking at, not just
// whichever water body happens to be large somewhere near the viewport edge.
SSurfaceScreenMetrics CalculateSurfaceScreenMetrics(const CCamera& camera, const CREWaterVolume::SParams& params, const Matrix34& objectMatrix, const SRenderViewport& viewport)
{
	SSurfaceScreenMetrics metrics = { 0.0f, 0.0f, 0.0f };

	if (!params.m_pVertices || params.m_numVertices == 0)
		return metrics;

	const int32 viewportWidth = max(1, viewport.width);
	const int32 viewportHeight = max(1, viewport.height);
	AABB surfaceBounds;
	surfaceBounds.Reset();
	Vec2 minScreenPos(static_cast<float>(viewportWidth), static_cast<float>(viewportHeight));
	Vec2 maxScreenPos(0.0f, 0.0f);
	int32 visibleSampleCount = 0;
	int32 totalSampleCount = 0;

	for (size_t i = 0; i < params.m_numVertices; ++i)
	{
		const Vec3 vertexPosition = objectMatrix * params.m_pVertices[i].xyz;
		surfaceBounds.Add(vertexPosition);
		++totalSampleCount;
		AddSurfaceCoverageSample(camera, viewport, vertexPosition, minScreenPos, maxScreenPos, visibleSampleCount);
	}

	if (params.m_pIndices && params.m_numIndices >= 3)
	{
		for (size_t i = 0; i + 2 < params.m_numIndices; i += 3)
		{
			const uint16 index0 = params.m_pIndices[i + 0];
			const uint16 index1 = params.m_pIndices[i + 1];
			const uint16 index2 = params.m_pIndices[i + 2];
			if (index0 >= params.m_numVertices || index1 >= params.m_numVertices || index2 >= params.m_numVertices)
				continue;

			const Vec3 triangleCenter = (objectMatrix * params.m_pVertices[index0].xyz + objectMatrix * params.m_pVertices[index1].xyz + objectMatrix * params.m_pVertices[index2].xyz) * (1.0f / 3.0f);
			++totalSampleCount;
			AddSurfaceCoverageSample(camera, viewport, triangleCenter, minScreenPos, maxScreenPos, visibleSampleCount);
		}
	}

	if (surfaceBounds.IsReset())
		return metrics;

	const float surfaceBoundsPadding = 0.05f;
	surfaceBounds.Expand(Vec3(surfaceBoundsPadding));
	const float boundsCoverage = CalculatePlanarScreenCoverage(camera, surfaceBounds, viewport);

	if (visibleSampleCount <= 0)
	{
		// At steep view angles a large water surface can cover the viewport while every
		// mesh vertex and triangle-center sample projects outside it. Keep the planar
		// reflection candidate alive by using the surface bounds as a conservative fallback.
		metrics.coverage = boundsCoverage;
		metrics.centerProximity = boundsCoverage > 0.0f ? 1.0f : 0.0f;
		metrics.viewPresence = boundsCoverage > 0.0f ? 1.0f : 0.0f;
		return metrics;
	}

	const float screenWidth = max(0.0f, maxScreenPos.x - minScreenPos.x);
	const float screenHeight = max(0.0f, maxScreenPos.y - minScreenPos.y);
	metrics.coverage = max(boundsCoverage, (screenWidth * screenHeight) / static_cast<float>(viewportWidth * viewportHeight));

	const float rectCenterX = (minScreenPos.x + maxScreenPos.x) * 0.5f;
	const float rectCenterY = (minScreenPos.y + maxScreenPos.y) * 0.5f;
	const float centeredX = ((rectCenterX / static_cast<float>(viewportWidth)) - 0.5f) * 2.0f;
	const float centeredY = ((rectCenterY / static_cast<float>(viewportHeight)) - 0.5f) * 2.0f;
	const float centerDistance = min(1.0f, sqrt_tpl(centeredX * centeredX + centeredY * centeredY));
	metrics.centerProximity = 1.0f - centerDistance;
	metrics.viewPresence = (totalSampleCount > 0) ? (static_cast<float>(visibleSampleCount) / static_cast<float>(totalSampleCount)) : 0.0f;
	return metrics;
}
// End of Code Modification - Water Volume Planar Reflection Visibility

float CalculateSurfaceScreenCoverage(const CCamera& camera, const CREWaterVolume::SParams& params, const Matrix34& objectMatrix, const SRenderViewport& viewport)
{
	return CalculateSurfaceScreenMetrics(camera, params, objectMatrix, viewport).coverage;
}
}

