// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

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

