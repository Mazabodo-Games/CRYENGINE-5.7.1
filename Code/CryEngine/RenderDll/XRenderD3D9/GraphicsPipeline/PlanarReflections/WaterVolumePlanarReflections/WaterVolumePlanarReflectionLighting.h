#pragma once

#include "WaterVolumePlanarReflectionPass.h"

namespace WaterVolumePlanarReflections
{
bool UsesRecursiveLightingResources(const CRenderView* pRenderView);
bool HasRecursiveShadowFrustums(CRenderView* pRenderView);
bool ShouldUseShadowMaskResources(const CRenderView* pRenderView);
}

