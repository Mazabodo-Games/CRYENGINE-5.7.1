// Copyright 2001-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

class CRenderView;

namespace OceanPlanarReflections
{
bool ShouldRenderVolumetricClouds(const CRenderView* pRenderView, bool rendererFeatureEnabled);
bool NeedsIndependentCloudResources(const CRenderView* pRenderView);
}
