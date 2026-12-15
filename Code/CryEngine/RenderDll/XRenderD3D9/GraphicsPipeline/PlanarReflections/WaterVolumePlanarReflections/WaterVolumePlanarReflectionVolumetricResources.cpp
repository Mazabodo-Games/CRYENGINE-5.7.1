// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionVolumetricResources.h"

namespace WaterVolumePlanarReflections
{
int GetVolumetricResourceVariantKey(bool bWaterVolumePlanarReflection)
{
	// Many volumetric fog passes cache resources by input texture IDs. A stable
	// variant key keeps recursive water-volume resources from sharing cached pass
	// state with the main view when both use similarly shaped textures.
	return bWaterVolumePlanarReflection ? 1 : 0;
}
}

