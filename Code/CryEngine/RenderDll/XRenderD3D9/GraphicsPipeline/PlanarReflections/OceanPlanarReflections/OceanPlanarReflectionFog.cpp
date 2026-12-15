// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "OceanPlanarReflectionFog.h"
#include "OceanPlanarReflectionPass.h"
#include "../../../../Common/RendererCVars.h"

namespace OceanPlanarReflections
{
// Code Modification - Complete Planar Reflection Fog: Volumetric fog is rebuilt from the reflected camera and uses reflection-local writable resources.
bool ShouldRenderVolumetricFog(const CRenderView* pRenderView, const bool rendererFeatureEnabled)
{
	return rendererFeatureEnabled && IsPlanarRenderView(pRenderView);
}

bool NeedsIndependentFogResources(const CRenderView* pRenderView)
{
	return IsPlanarRenderView(pRenderView);
}
// End of Code Modification - Complete Planar Reflection Fog

// Code Modification - Ocean Planar Reflection Clip Modes: Mode 1 shares the final clipped depth; mode 2 keeps the color clip but gives volumetric injection a regular-projection depth field.
bool UsesWaterPlaneClip()
{
	return CRendererCVars::CV_r_oceanplanarreflection_clip_plane == 1 ||
	       CRendererCVars::CV_r_oceanplanarreflection_clip_plane == 2;
}

bool UsesClippedDepthForFogInjection()
{
	return CRendererCVars::CV_r_oceanplanarreflection_clip_plane == 1;
}
// End of Code Modification - Ocean Planar Reflection Clip Modes
}
