// Copyright 2001-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

class CRenderView;

namespace OceanPlanarReflections
{
bool ShouldRenderVolumetricFog(const CRenderView* pRenderView, bool rendererFeatureEnabled);
bool NeedsIndependentFogResources(const CRenderView* pRenderView);
// Code Modification - Ocean Planar Reflection Clip Modes: Keep the 5.5 distinction between clipped volumetric depth and the separate regular-projection depth bridge.
bool UsesWaterPlaneClip();
bool UsesClippedDepthForFogInjection();
// End of Code Modification - Ocean Planar Reflection Clip Modes
}
