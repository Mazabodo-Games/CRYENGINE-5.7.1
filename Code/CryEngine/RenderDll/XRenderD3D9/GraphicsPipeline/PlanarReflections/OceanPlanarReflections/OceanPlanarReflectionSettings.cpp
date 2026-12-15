// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "OceanPlanarReflectionSettings.h"

#include "../../../../Common/RendererCVars.h"

namespace OceanPlanarReflections
{
bool IsEnabled()
{
	// Code Modification - Water Reflections: Planar runs only while the reflection mode selects it.
	return CRenderer::GetOceanPlanarReflectionLevel() > 0;
	// End of Code Modification - Water Reflections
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

