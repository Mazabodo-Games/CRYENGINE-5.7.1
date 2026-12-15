// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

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

	// Code Modification - Water Reflections: Presets were removed; the console writes these values directly
	// for the ocean and the material mirrors alike, as before presets existed.
	const int particles = CRendererCVars::CV_r_oceanplanarreflection_particles;
	const int shadows = CRendererCVars::CV_r_oceanplanarreflection_shadows;

	if (particles <= 0 || quality == 0) // // Code Modification - Water Reflections: Planar geometry 0 is sky, fog and clouds only.
		renderPassFlags &= ~SRenderingPassInfo::PARTICLES;

	if (shadows > 0 && quality > 0) /* Planar Reflection Shadow Switches: ocean switch only. */ // // Code Modification - Water Reflections: Planar geometry 0 is sky, fog and clouds only.
		renderPassFlags |= SRenderingPassInfo::SHADOWS;
	// End of Code Modification - Water Reflections

	return renderPassFlags;
}
// End of Code Modification - Complete Planar Reflection Quality
}
