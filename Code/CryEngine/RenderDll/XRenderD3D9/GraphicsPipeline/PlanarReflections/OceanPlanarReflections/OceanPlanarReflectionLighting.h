#pragma once

#include "OceanPlanarReflectionPass.h"

namespace OceanPlanarReflections
{
bool UsesRecursiveLightingResources(const CRenderView* pRenderView);
bool HasRecursiveShadowFrustums(CRenderView* pRenderView);
bool ShouldUseShadowMaskResources(const CRenderView* pRenderView);
}

