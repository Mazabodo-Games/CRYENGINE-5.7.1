// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "OceanPlanarReflectionLighting.h"

#include "../../../../Common/RendererCVars.h"

namespace OceanPlanarReflections
{
bool UsesRecursiveLightingResources(const CRenderView* pRenderView)
{
	return IsRenderView(pRenderView) &&
	       pRenderView->IsViewFlag(SRenderViewInfo::eFlags_RecursiveReflectionLighting);
}

bool HasRecursiveShadowFrustums(CRenderView* pRenderView)
{
	return UsesRecursiveLightingResources(pRenderView) &&
	       CRenderer::CV_r_oceanplanarreflection_shadows > 0 &&
	       !pRenderView->GetFrustumsToRender().empty();
}

bool ShouldUseShadowMaskResources(const CRenderView* pRenderView)
{
	return UsesRecursiveLightingResources(pRenderView) &&
	       CRenderer::CV_r_oceanplanarreflection_shadows > 0;
}
}

