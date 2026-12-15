// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include "WaterVolumePlanarReflectionTypes.h"

class CRenderView;

namespace WaterVolumePlanarReflections
{
const char* GetTransitionPhaseName(int32 phase);
const char* GetVisibilityModeName(int32 selectionMode);
const char* GetVisibilityStatusName(int32 status);
void DrawDebugOverlay(CRenderView* pRenderView, const SFrameData& debugFrameData, const SFrameData* pPlanarFrameData);
}

