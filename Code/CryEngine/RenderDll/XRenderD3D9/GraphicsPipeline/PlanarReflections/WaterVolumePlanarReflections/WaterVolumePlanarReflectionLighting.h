// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include "WaterVolumePlanarReflectionPass.h"

namespace WaterVolumePlanarReflections
{
bool UsesRecursiveLightingResources(const CRenderView* pRenderView);
bool HasRecursiveShadowFrustums(CRenderView* pRenderView);
bool ShouldUseShadowMaskResources(const CRenderView* pRenderView);
}

