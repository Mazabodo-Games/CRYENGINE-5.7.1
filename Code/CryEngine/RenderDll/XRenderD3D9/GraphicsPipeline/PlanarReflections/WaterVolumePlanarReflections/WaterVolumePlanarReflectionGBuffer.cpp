// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionGBuffer.h"
#include "WaterVolumePlanarReflectionLighting.h"

namespace WaterVolumePlanarReflections
{
bool ShouldDrawRecursiveLightingOpaqueDepth(const CRenderView* pRenderView)
{
	// Recursive planar lighting samples the depth buffer for masks and tiled
	// shading resources, so deferred-compatible opaque geometry must be present
	// even though the reflection is rendered through a secondary view.
	return UsesRecursiveLightingResources(pRenderView);
}
}

