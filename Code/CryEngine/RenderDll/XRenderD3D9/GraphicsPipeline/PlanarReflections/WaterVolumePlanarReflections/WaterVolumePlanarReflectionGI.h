// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include "WaterVolumePlanarReflectionPass.h"

namespace WaterVolumePlanarReflections
{
bool IsReflectionLocalSVOGIEnabled(const CRenderView* pRenderView);
int GetReflectionSVOGIMode(bool bSVOGIActive);
bool RequiresRealReflectionSVOGI(int reflectionSVOGIMode);
int GetReflectionSVOGIResolutionBias(int reflectionSVOGIMode);
int GetReflectionSVOGIUpdateRate();
bool ShouldUseSceneProbes(int reflectionSVOGIMode, bool bUseSceneProbesWithSVOGI);
}

