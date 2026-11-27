// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "OceanPlanarReflectionSettings.h"

#include "../../../../Common/RendererCVars.h"

namespace OceanPlanarReflections
{
bool IsEnabled()
{
	return CRenderer::CV_r_oceanplanarreflection > 0;
}

bool IsDebugEnabled()
{
	return CRenderer::CV_r_oceanplanarreflection_debug > 0;
}

float GetRippleDistortionScale()
{
	return clamp_tpl(CRenderer::CV_r_oceanplanarreflection_ripple_distortion, 0.0f, 4.0f);
}

// Code Modification - Planar Reflection Clip Plane Depth: Keep the public setting
// in meters and clamp invalid configuration before it reaches projection math.
float GetClipPlaneDepth()
{
	return clamp_tpl(CRenderer::CV_r_oceanplanarreflection_clip_plane_depth, 0.0f, 10.0f);
}
// End of Code Modification - Planar Reflection Clip Plane Depth

int GetUpdateRate()
{
	return clamp_tpl(CRenderer::CV_r_oceanplanarreflection_update_rate, 1, 120);
}

float GetUpdateMaxCameraDistance()
{
	return clamp_tpl(CRenderer::CV_r_oceanplanarreflection_update_max_camera_distance, 0.0f, 10.0f);
}

float GetUpdateMaxCameraAngleRadians()
{
	return DEG2RAD(clamp_tpl(CRenderer::CV_r_oceanplanarreflection_update_max_camera_angle, 0.0f, 45.0f));
}
}

