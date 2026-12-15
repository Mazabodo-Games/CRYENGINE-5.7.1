// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

class CRenderView;

namespace OceanPlanarReflections
{
bool ShouldRenderVolumetricClouds(const CRenderView* pRenderView, bool rendererFeatureEnabled);
bool NeedsIndependentCloudResources(const CRenderView* pRenderView);
}
