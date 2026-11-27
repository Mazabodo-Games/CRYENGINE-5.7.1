// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.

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

