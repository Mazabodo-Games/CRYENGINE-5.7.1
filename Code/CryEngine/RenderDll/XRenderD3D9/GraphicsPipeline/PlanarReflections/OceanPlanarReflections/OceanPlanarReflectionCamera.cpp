// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "OceanPlanarReflectionCamera.h"

#include "../../../../Common/RendererCVars.h"

namespace OceanPlanarReflections
{
float GetCameraOffsetScale()
{
	return clamp_tpl(CRenderer::CV_r_oceanplanarreflection_camera_offset, 0.0f, 2.0f);
}
}

