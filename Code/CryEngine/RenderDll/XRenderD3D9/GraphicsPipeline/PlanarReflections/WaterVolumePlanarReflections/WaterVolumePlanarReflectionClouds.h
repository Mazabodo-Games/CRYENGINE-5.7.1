#pragma once

#include "../../../../Common/RenderView.h"

namespace WaterVolumePlanarReflections
{
bool ShouldRenderClouds(const CRenderView* pRenderView);
bool ShouldUpdateCloudFrameHistory(const CRenderView* pRenderView);
bool ShouldUseCloudFogResources(const CRenderView* pRenderView, bool bRendererFeatureEnabled);
bool ShouldUseCloudBlockers(const CRenderView* pRenderView);
bool ShouldUseCloudStereoReprojection(const CRenderView* pRenderView, bool bStereoEnabled);
bool NeedsCloudPlanarDepthResources(const CRenderView* pRenderView);
}

