// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionLighting.h"

#include "../../../../Common/RendererCVars.h"

namespace WaterVolumePlanarReflections
{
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
	return UsesRecursiveLightingResources(pRenderView) &&
	       CRenderer::CV_r_planarreflection_shadows > 0;
}
}

