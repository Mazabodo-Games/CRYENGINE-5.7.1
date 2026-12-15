// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include "WaterVolumePlanarReflectionPass.h"

namespace WaterVolumePlanarReflections
{
bool IsVolumetricFogEnabled(const CRenderView* pRenderView, bool bRendererVolumetricFogEnabled);
bool IsVolumetricCloudsEnabled(const CRenderView* pRenderView);
bool NeedsVolumetricDepth(const CRenderView* pRenderView);
bool UsesWaterPlaneClip();
bool UsesClippedDepthForFogInjection();
bool UsesClippedDepthForCloudComposition();
bool ShouldUseVoxelFog(const CRenderView* pRenderView, bool bFog);
bool ShouldBindForwardVolumetricFogResources(const CRenderView* pRenderView, bool bOnInit, bool bFog, bool bHasVolumetricFogStage);
bool ShouldAllowTransparentVoxelFog(const CRenderView* pRenderView, bool bFog, bool bHasVolumetricFogStage);
bool ShouldSkipVolumetricFogExecution(const CRenderView* pRenderView);
}

