// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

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
