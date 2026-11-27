// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.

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

