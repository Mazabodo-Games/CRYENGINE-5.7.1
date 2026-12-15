// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionClouds.h"
#include "WaterVolumePlanarReflectionFog.h"
#include "WaterVolumePlanarReflectionPass.h"

#include "../../../../Common/RendererCVars.h"

namespace WaterVolumePlanarReflections
{
bool ShouldRenderClouds(const CRenderView* pRenderView)
{
	// Recursive water-volume cloud rendering is optional because it adds a full
	// cloud pass to the reflection. Main views and non-water recursive views keep
	// their existing cloud behavior.
	return !IsRenderView(pRenderView) ||
	       CRenderer::CV_r_watervolumeplanarreflection_volumetric_clouds > 0;
}

bool ShouldUpdateCloudFrameHistory(const CRenderView* pRenderView)
{
	// The water reflection is an extra recursive view of the same frame. It must
	// not advance the main cloud history counters or stereo eye history.
	return !IsRenderView(pRenderView);
}

bool ShouldUseCloudFogResources(const CRenderView* pRenderView, bool bRendererFeatureEnabled)
{
	return bRendererFeatureEnabled &&
	       (!IsRenderView(pRenderView) || IsVolumetricFogEnabled(pRenderView, true));
}

bool ShouldUseCloudBlockers(const CRenderView* pRenderView)
{
	// Cloud blockers are authored in the main camera space. Disabling them in the
	// mirrored water view avoids using stale screen-space positions.
	return !IsRenderView(pRenderView);
}

bool ShouldUseCloudStereoReprojection(const CRenderView* pRenderView, bool bStereoEnabled)
{
	return !IsRenderView(pRenderView) &&
	       bStereoEnabled &&
	       CRenderer::CV_r_VolumetricCloudsStereoReprojection != 0;
}

bool NeedsCloudPlanarDepthResources(const CRenderView* pRenderView)
{
	return IsRenderView(pRenderView);
}
}

