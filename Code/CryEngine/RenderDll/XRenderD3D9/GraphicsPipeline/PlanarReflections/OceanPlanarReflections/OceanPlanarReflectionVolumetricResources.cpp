// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "OceanPlanarReflectionVolumetricResources.h"

namespace OceanPlanarReflections
{
int GetVolumetricResourceVariantKey(const bool bOceanPlanarReflection)
{
	return bOceanPlanarReflection ? 2 : 0;
}
}

