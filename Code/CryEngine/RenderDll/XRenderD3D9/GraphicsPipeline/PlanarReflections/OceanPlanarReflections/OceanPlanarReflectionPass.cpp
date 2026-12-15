// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "OceanPlanarReflectionPass.h"

#include "../../../../Common/RenderView.h"
#include "../../../../Common/RendererCVars.h"

namespace OceanPlanarReflections
{
// Code Modification - Ocean Planar Reflections: Centralize view identification so future ocean-only rendering policies cannot leak into generic recursive targets.
bool IsRenderView(const CRenderView* pRenderView)
{
	return pRenderView &&
	       pRenderView->IsRecursive() &&
	       pRenderView->IsViewFlag(SRenderViewInfo::eFlags_OceanPlanarReflection);
}

bool IsPlanarRenderView(const CRenderView* pRenderView)
{
	return pRenderView &&
	       pRenderView->IsRecursive() &&
	       (pRenderView->GetShaderRenderingFlags() & SHDF_PLANAR_REFLECTION) != 0;
}

uint32 BuildShaderFlags(const bool disableCaustics)
{
	uint32 shaderFlags = SHDF_ALLOWHDR | SHDF_NO_DRAWNEAR | SHDF_FORWARD_MINIMAL |
	                     SHDF_ALLOW_SKY | SHDF_SECONDARY_VIEWPORT | SHDF_PLANAR_REFLECTION;
	if (disableCaustics)
		shaderFlags |= SHDF_NO_DRAWCAUSTICS;

	return shaderFlags;
}

SRenderViewInfo::EFlags BuildViewFlags()
{
	SRenderViewInfo::EFlags flags = SRenderViewInfo::EFlags(
		SRenderViewInfo::eFlags_DrawToTexure |
		SRenderViewInfo::eFlags_OceanPlanarReflection);

	// Code Modification - Water Reflections: Planar geometry 0 is sky, fog and clouds only; it never needs the reflection-local lighting resources.
	if (CRendererCVars::IsOceanPlanarSkyOnly())
		return flags;
	// End of Code Modification - Water Reflections

	// Code Modification - Complete Planar Reflection Lighting: Tag only ocean views that require reflection-local lights, probes, shadows, SSDO, or SVOGI.
	if (CRendererCVars::CV_r_oceanplanarreflection_shadows > 0 ||
	    CRendererCVars::CV_r_oceanplanarreflection_svogi > 0 ||
	    CRendererCVars::CV_r_oceanplanarreflection_scene_probes > 0 ||
	    CRendererCVars::CV_r_oceanplanarreflection_light_entities > 0 ||
	    (CRendererCVars::CV_r_oceanplanarreflection_ssdo > 0 && CRendererCVars::CV_r_ssdo > 0))
	{
		flags = SRenderViewInfo::EFlags(flags | SRenderViewInfo::eFlags_RecursiveReflectionLighting);
	}
	// End of Code Modification - Complete Planar Reflection Lighting

	return flags;
}
// End of Code Modification - Ocean Planar Reflections
}
