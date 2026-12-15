// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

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

