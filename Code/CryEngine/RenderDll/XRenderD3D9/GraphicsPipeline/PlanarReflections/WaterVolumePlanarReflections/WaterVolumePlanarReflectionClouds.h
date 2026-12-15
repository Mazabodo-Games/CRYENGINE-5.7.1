// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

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

