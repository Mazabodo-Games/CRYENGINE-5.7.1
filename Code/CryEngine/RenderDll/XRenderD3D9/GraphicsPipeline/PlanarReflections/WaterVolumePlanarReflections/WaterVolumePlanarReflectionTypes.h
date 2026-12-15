// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include <CryMath/Cry_Math.h>

namespace WaterVolumePlanarReflections
{
enum ETransitionPhase
{
	eTransitionPhase_Stable = 0,
	eTransitionPhase_FadingOut,
	eTransitionPhase_FadingIn,
};

// Code Modification - Water Volume Planar Reflection Surface Visibility: Debug states
// explain why the dedicated planar RT is active or why the material is using fallback.
enum EVisibilityStatus
{
	eVisibilityStatus_Unknown = 0,
	eVisibilityStatus_Active,
	eVisibilityStatus_NoSurfaceBatch,
	eVisibilityStatus_NoProjectedSurface,
	eVisibilityStatus_SamplesOccluded,
	eVisibilityStatus_FadingToFallback,
	eVisibilityStatus_PendingConfirmation,
};
// End of Code Modification - Water Volume Planar Reflection Surface Visibility

static constexpr int32 MaxDebugScreenSamples = 25;
static constexpr int32 FrameDataCount = 8;

struct SFrameData
{
	static constexpr int MaxDebugScreenSamples = WaterVolumePlanarReflections::MaxDebugScreenSamples;

	Matrix44A texgen;
	Vec4      plane;
	// Code Modification - Planar Reflection Clip Plane Depth: Keep the physical
	// reflection surface separate from the offset plane consumed by clipping passes.
	Vec4      clipPlane;
	// End of Code Modification - Planar Reflection Clip Plane Depth
	Vec4      params;
	Vec4      transitionParams;
	Vec4      debugMetrics;
	Vec4      debugScreenSamples[MaxDebugScreenSamples];
	float     reflectionBlurScale;
	Vec3      cameraPosition;
	Vec3      cameraDirection;
	int32     frameId;
	int32     textureId;
	int32     debugSelectionMode;
	int32     debugCandidateIndex;
	int32     debugCurrentCandidateIndex;
	int32     debugPendingCandidateIndex;
	int32     debugTransitionPhase;
	int32     debugScreenSampleCount;
	int32     debugVisibilityMode;
	int32     debugVisibilityStatus;
	int32     debugSurfaceBatchPresent;
	bool      hasSecondaryReflectionPlane;
	bool      needsMipmap;
};

struct STransitionState
{
	Plane currentPlane;
	Plane pendingPlane;
	Plane visibilityCandidatePlane;
	int32 currentCandidateIndex;
	int32 pendingCandidateIndex;
	int32 visibilityCandidateIndex;
	int32 transitionPhase;
	float planarBlend;
	float phaseStartTime;
	float pendingStartTime;
	float visibilityCandidateStartTime;
	float visibilityLossStartTime;
	float lastStableTime;
	bool  hasCurrentPlane;
	bool  hasPendingPlane;
	bool  hasVisibilityCandidate;
	bool  hasVisibilityLoss;
};
}

