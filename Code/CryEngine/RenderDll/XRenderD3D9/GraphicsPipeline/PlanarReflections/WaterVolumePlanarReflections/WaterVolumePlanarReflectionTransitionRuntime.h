// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.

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

