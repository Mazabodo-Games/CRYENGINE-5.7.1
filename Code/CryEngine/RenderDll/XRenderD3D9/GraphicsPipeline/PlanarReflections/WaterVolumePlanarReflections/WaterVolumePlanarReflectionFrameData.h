// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include "WaterVolumePlanarReflectionTypes.h"

namespace WaterVolumePlanarReflections
{
struct SDominantWaterVolumeSelectionDebugInfo;

void ResetFrameData(SFrameData& frameData);
void InitializeFrameForPrepare(SFrameData& frameData, int32 frameID, int32 selectionMode);
bool TryGetPlaneFromFrameData(const SFrameData* pFrameData, Plane& outPlane);
void SetPreparedFrameData(
	SFrameData& frameData,
	const Matrix44A& texgen,
	const Plane& reflectionPlane,
	const Plane& clipPlane,
	int32 targetWidth,
	int32 targetHeight,
	float reflectionBlurScale,
	float planarBlend,
	int32 transitionPhase,
	const Vec3& cameraPosition,
	const Vec3& cameraDirection);
void RefreshReusedFrameDataProjection(SFrameData& reusedFrameData, const SFrameData& preparedFrameData);
void ApplyPendingDebug(
	SFrameData& frameData,
	const SDominantWaterVolumeSelectionDebugInfo& selectionDebugInfo,
	int32 selectionMode,
	int32 activeCandidateIndex,
	int32 pendingCandidateIndex,
	int32 transitionPhase,
	int32 surfaceBatchPresent);
void ApplyActiveDebug(
	SFrameData& frameData,
	const SDominantWaterVolumeSelectionDebugInfo& selectionDebugInfo,
	int32 selectionMode,
	int32 activeCandidateIndex,
	int32 pendingCandidateIndex,
	int32 transitionPhase,
	int32 surfaceBatchPresent);
void ApplySelectionDebug(
	SFrameData& frameData,
	const SDominantWaterVolumeSelectionDebugInfo& selectionDebugInfo,
	int32 selectionMode,
	int32 activeCandidateIndex,
	int32 pendingCandidateIndex,
	int32 transitionPhase,
	int32 visibilityStatus,
	int32 surfaceBatchPresent);
}

