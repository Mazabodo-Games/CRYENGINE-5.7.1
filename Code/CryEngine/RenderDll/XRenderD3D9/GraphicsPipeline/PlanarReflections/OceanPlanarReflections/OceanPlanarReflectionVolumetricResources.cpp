// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "OceanPlanarReflectionVolumetricResources.h"

namespace OceanPlanarReflections
{
int GetVolumetricResourceVariantKey(const bool bOceanPlanarReflection)
{
	return bOceanPlanarReflection ? 2 : 0;
}
}

