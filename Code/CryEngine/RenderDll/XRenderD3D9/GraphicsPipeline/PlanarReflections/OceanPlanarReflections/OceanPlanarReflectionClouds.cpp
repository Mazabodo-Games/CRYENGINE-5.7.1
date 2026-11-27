// Copyright 2001-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "OceanPlanarReflectionClouds.h"
#include "OceanPlanarReflectionPass.h"

namespace OceanPlanarReflections
{
// Code Modification - Complete Planar Reflection Clouds: Planar views render global volumetric clouds but must never reuse writable temporal history owned by the main camera.
bool ShouldRenderVolumetricClouds(const CRenderView* pRenderView, const bool rendererFeatureEnabled)
{
	return rendererFeatureEnabled && IsPlanarRenderView(pRenderView);
}

bool NeedsIndependentCloudResources(const CRenderView* pRenderView)
{
	return IsPlanarRenderView(pRenderView);
}
// End of Code Modification - Complete Planar Reflection Clouds
}
