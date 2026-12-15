// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "OceanPlanarReflectionGBuffer.h"
#include "OceanPlanarReflectionLighting.h"

namespace OceanPlanarReflections
{
bool ShouldDrawRecursiveLightingOpaqueDepth(const CRenderView* pRenderView)
{
	return UsesRecursiveLightingResources(pRenderView);
}
}

