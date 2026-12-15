// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include "WaterVolumePlanarReflectionTypes.h"

#include <CryMath/Cry_Math.h>
#include <CryRenderer/IRenderer.h>

class CCamera;
class CRenderView;

namespace WaterVolumePlanarReflections
{
enum ESelectionMode
{
	eSelectionMode_NearestAlways = 0,
	eSelectionMode_FocusedSamples = 1,
	eSelectionMode_DenseSamples = 2,
	// Code Modification - Water Volume Planar Reflection Dense Selection: Intentionally
	// inefficient legacy path kept only for debug comparison. Remove it after mode 2 is
	// confirmed on all target systems and the old per-candidate raycasts are no longer needed.
	eSelectionMode_DenseSamplesLegacyDebug = 3
	// End of Code Modification - Water Volume Planar Reflection Dense Selection
};

struct SDominantWaterVolumeSelectionDebugInfo
{
	float coveragePercent;
	float centerProximity;
	float frontness;
	float distance;
	float score;
	float reflectionBlurScale;
	int32 candidateIndex;
	int32 selectionMode;
	int32 screenSampleCount;
	bool  hasSecondaryPlane;
	Vec4  screenSamples[WaterVolumePlanarReflections::MaxDebugScreenSamples];
};

int32 GetSelectionMode();
bool IsSameSelectionOwner(const Plane& a, int32 aCandidateIndex, const Plane& b, int32 bCandidateIndex);
bool SelectDominantPlane(CRenderView* pRenderView, const CCamera& camera, const SRenderViewport& viewport, const Plane* pPreviousPlane, int32 previousCandidateIndex, Plane& outPlane, SDominantWaterVolumeSelectionDebugInfo* pOutDebugInfo);
bool TryFallbackToPreviousPlane(int32 selectionMode, const SFrameData* pPreviousFrameData, const Plane& previousPlane, Plane& outPlane, SDominantWaterVolumeSelectionDebugInfo& outDebugInfo);
}

