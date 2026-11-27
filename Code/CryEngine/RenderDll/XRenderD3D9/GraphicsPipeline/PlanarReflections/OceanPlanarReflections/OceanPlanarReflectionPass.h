// Copyright 2001-2021 Crytek GmbH / Crytek Group. All rights reserved.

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
