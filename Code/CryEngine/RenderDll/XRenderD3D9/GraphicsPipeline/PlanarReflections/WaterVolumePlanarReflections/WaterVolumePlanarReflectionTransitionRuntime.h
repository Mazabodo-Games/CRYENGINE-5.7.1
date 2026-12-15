// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include "WaterVolumePlanarReflectionTypes.h"

namespace WaterVolumePlanarReflections
{
struct SDominantWaterVolumeSelectionDebugInfo;

struct STransitionUpdateResult
{
	Plane activePlane;
	int32 activeCandidateIndex;
	int32 pendingCandidateIndex;
	int32 transitionPhase;
	int32 visibilityStatus;
	float planarBlend;
	bool shouldContinue;
};

STransitionUpdateResult UpdateTransitionState(
	STransitionState& state,
	const Plane& dominantPlane,
	const SDominantWaterVolumeSelectionDebugInfo& selectionDebugInfo,
	int32 selectionMode,
	float currTime);

STransitionUpdateResult UpdateTransitionStateWithoutVisibleCandidate(
	STransitionState& state,
	int32 selectionMode,
	float currTime);
}

