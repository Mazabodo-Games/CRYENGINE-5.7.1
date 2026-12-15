// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include <CryRenderer/IRenderer.h>
#include "../../../../Common/RenderView.h"

namespace OceanPlanarReflections
{
bool IsRenderView(const CRenderView* pRenderView);
bool IsPlanarRenderView(const CRenderView* pRenderView);
uint32 BuildShaderFlags(bool disableCaustics);
SRenderViewInfo::EFlags BuildViewFlags();
}
