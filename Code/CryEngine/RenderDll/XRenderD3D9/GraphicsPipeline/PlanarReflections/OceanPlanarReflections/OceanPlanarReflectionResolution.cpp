// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "OceanPlanarReflectionResolution.h"

#include "../../../../Common/RendererCVars.h"

namespace OceanPlanarReflections
{
float GetResolutionScale()
{
	const float resolutionScale = CRenderer::CV_r_oceanplanarreflection_resolution_scale;

	// Code Modification - Ocean Planar Reflection Resolution: Keep the newer direct
	// 0..1 viewport scale, but also accept legacy values above 1 where 4 meant full
	// viewport resolution. This lets old configs keep working while scale 1 remains
	// the explicit full-resolution setting used by the separated ocean path.
	if (resolutionScale > 1.0f)
		return clamp_tpl(resolutionScale * 0.25f, 0.0f, 1.0f);

	return clamp_tpl(resolutionScale, 0.0f, 1.0f);
	// End of Code Modification - Ocean Planar Reflection Resolution
}
}

