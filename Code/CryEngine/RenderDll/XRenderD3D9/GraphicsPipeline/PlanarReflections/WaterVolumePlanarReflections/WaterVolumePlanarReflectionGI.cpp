// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionGI.h"

#include "../../../../Common/RendererCVars.h"

namespace WaterVolumePlanarReflections
{
bool IsReflectionLocalSVOGIEnabled(const CRenderView* pRenderView)
{
#if defined(FEATURE_SVO_GI)
	// Water-volume planar reflections own dedicated recursive resources. Keeping the
	// opt-in test here prevents ocean rt_env_2d reflections from entering the
	// WaterVolume-only screen-space GI path just because both systems are visible.
	return IsRenderView(pRenderView) && !CRenderer::IsWaterVolumePlanarSkyOnly() && // // Code Modification - Water Reflections: Planar geometry 0 is sky, fog and clouds only.
	       RequiresRealReflectionSVOGI(clamp_tpl(CRenderer::CV_r_watervolumeplanarreflection_svogi, 0, 5));
#else
	return false;
#endif
}

int GetReflectionSVOGIMode(bool bSVOGIActive)
{
	// Keep the CVar range clamp with the water-volume GI policy so callers only
	// write the selected mode into their shader constant layout.
	return bSVOGIActive && !CRenderer::IsWaterVolumePlanarSkyOnly() ? clamp_tpl(CRenderer::CV_r_watervolumeplanarreflection_svogi, 0, 5) : 0; // // Code Modification - Water Reflections: Planar geometry 0 is sky, fog and clouds only.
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
	return max(1, CRenderer::CV_r_watervolumeplanarreflection_svogi_update_rate);
}

bool ShouldUseSceneProbes(int reflectionSVOGIMode, bool bUseSceneProbesWithSVOGI)
{
	// Scene probe entities can complement the mirrored view, but full SVOGI modes
	// already own the indirect term and should not double-feed probe lighting.
	return CRenderer::CV_r_watervolumeplanarreflection_scene_probes > 0 &&
	       (reflectionSVOGIMode <= 0 || bUseSceneProbesWithSVOGI);
}
}

