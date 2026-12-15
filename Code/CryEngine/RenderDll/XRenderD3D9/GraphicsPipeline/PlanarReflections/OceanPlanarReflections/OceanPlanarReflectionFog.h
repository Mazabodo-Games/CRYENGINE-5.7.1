// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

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
