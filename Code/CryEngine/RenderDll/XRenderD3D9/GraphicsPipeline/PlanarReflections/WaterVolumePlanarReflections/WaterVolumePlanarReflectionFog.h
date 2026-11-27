// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.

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

