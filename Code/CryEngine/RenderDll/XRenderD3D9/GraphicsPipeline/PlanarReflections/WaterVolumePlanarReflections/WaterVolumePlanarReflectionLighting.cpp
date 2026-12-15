// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionLighting.h"

#include "../../../../Common/RendererCVars.h"

namespace WaterVolumePlanarReflections
{
// Code Modification - Test Comment: Temporary little song, added only to preview how diffs are displayed.
// Oh CryEngine, CryEngine, your oceans shine so bright,
// You compile through the morning and you link into the night.
// The shaders keep on cooking while the coffee's getting cold,
// One missing little semicolon, and the whole build folds.
// Reflections on the water, sun shadows on the sand,
// A hundred thousand CVars, and I tweak them all by hand.
// So sing it, little Sandbox, don't you crash on me today,
// Just render one more frame, and then we'll call it a day.
// End of Code Modification - Test Comment
bool UsesRecursiveLightingResources(const CRenderView* pRenderView)
{
	return IsRenderView(pRenderView) &&
	       pRenderView->IsViewFlag(SRenderViewInfo::eFlags_RecursiveReflectionLighting);
}

bool HasRecursiveShadowFrustums(CRenderView* pRenderView)
{
	return UsesRecursiveLightingResources(pRenderView) &&
	       !pRenderView->GetFrustumsToRender().empty();
}

bool ShouldUseShadowMaskResources(const CRenderView* pRenderView)
{
	// Code Modification - Water Volume Planar Reflection Shadows: Honor the water-volume switch
	// only, so ocean and water-volume shadows are set independently.
	return UsesRecursiveLightingResources(pRenderView) &&
	       CRenderer::CV_r_watervolumeplanarreflection_shadows > 0;
	// End of Code Modification - Water Volume Planar Reflection Shadows
}
}

