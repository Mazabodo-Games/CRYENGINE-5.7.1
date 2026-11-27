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

