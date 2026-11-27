// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.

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

