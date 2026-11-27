// Copyright 2001-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "OceanPlanarReflectionQuality.h"

#include <Cry3DEngine/I3DEngine.h>
#include "../../../../Common/RendererCVars.h"

namespace OceanPlanarReflections
{
// Code Modification - Complete Planar Reflection Quality: Match the 5.5 ocean policy while excluding recursive water surfaces that would reflect themselves.
uint32 BuildRenderPassFlags(const int reflectionQuality)
{
	const int quality = clamp_tpl(reflectionQuality, 0, 2);
	uint32 renderPassFlags = SRenderingPassInfo::CLOUDS;

	if (quality >= 1)
		renderPassFlags |= SRenderingPassInfo::TERRAIN | SRenderingPassInfo::TERRAIN_DETAIL_MATERIALS;

	if (quality >= 2)
	{
		renderPassFlags = SRenderingPassInfo::DEFAULT_RECURSIVE_FLAGS &
			~(SRenderingPassInfo::WATEROCEAN | SRenderingPassInfo::WATER_VOLUMES | SRenderingPassInfo::WATER_WAVES);
	}

	if (CRendererCVars::CV_r_oceanplanarreflection_particles <= 0)
		renderPassFlags &= ~SRenderingPassInfo::PARTICLES;

	if (CRendererCVars::CV_r_oceanplanarreflection_shadows > 0 && CRendererCVars::CV_r_planarreflection_shadows > 0)
		renderPassFlags |= SRenderingPassInfo::SHADOWS;

	return renderPassFlags;
}
// End of Code Modification - Complete Planar Reflection Quality
}
