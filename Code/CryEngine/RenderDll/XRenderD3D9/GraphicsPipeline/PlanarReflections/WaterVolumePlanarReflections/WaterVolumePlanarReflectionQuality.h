// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include <Cry3DEngine/I3DEngine.h>

#include "../../../../Common/RenderView.h"

namespace WaterVolumePlanarReflections
{
int GetReflectionQuality();
int BuildRenderPassFlags(bool bHighQualityRender);
int BuildRecursiveShaderFlags();
SRenderViewInfo::EFlags BuildRecursiveViewFlags(int reflectionQuality);
bool ShouldRenderParticles(const CRenderView* pRenderView);
int GetScreenSpaceObscuranceMode(const CRenderView* pRenderView);
bool IsScreenSpaceObscuranceEnabled(const CRenderView* pRenderView);
bool IsHeightMapAOEnabled(const CRenderView* pRenderView);
}

