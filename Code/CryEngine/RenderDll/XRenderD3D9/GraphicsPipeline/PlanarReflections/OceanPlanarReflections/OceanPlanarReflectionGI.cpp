// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "OceanPlanarReflectionGI.h"

#include "../../../../Common/RendererCVars.h"

namespace OceanPlanarReflections
{
bool IsReflectionLocalSVOGIEnabled(const CRenderView* pRenderView)
{
	return IsRenderView(pRenderView) && !CRenderer::IsOceanPlanarSkyOnly() && // // Code Modification - Water Reflections: Planar geometry 0 is sky, fog and clouds only.
	       RequiresRealReflectionSVOGI(clamp_tpl(CRenderer::CV_r_oceanplanarreflection_svogi, 0, 5));
}

int GetReflectionSVOGIMode(const bool bSVOGIActive)
{
	return bSVOGIActive && !CRenderer::IsOceanPlanarSkyOnly() ? clamp_tpl(CRenderer::CV_r_oceanplanarreflection_svogi, 0, 5) : 0; // // Code Modification - Water Reflections: Planar geometry 0 is sky, fog and clouds only.
}

bool RequiresRealReflectionSVOGI(int reflectionSVOGIMode)
{
	return reflectionSVOGIMode >= 1 && reflectionSVOGIMode <= 5;
}

int GetReflectionSVOGIResolutionBias(int reflectionSVOGIMode)
{
	if (reflectionSVOGIMode == 2)
		return 1;
	if (reflectionSVOGIMode == 3)
		return 2;
	if (reflectionSVOGIMode == 4)
		return 3;
	if (reflectionSVOGIMode == 5)
		return 4;

	return 0;
}

int GetReflectionSVOGIUpdateRate()
{
	return max(1, CRenderer::CV_r_oceanplanarreflection_svogi_update_rate);
}

bool ShouldUseSceneProbes(const int reflectionSVOGIMode, const bool bUseSceneProbesWithSVOGI)
{
	return CRenderer::CV_r_oceanplanarreflection_scene_probes > 0 &&
	       (reflectionSVOGIMode <= 0 || bUseSceneProbesWithSVOGI);
}
}

