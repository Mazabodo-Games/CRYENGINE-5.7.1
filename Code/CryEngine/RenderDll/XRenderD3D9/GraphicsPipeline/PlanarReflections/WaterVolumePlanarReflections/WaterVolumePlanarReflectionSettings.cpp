// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionSettings.h"

#include "../../../../Common/RendererCVars.h"

namespace WaterVolumePlanarReflections
{
bool IsEnabled()
{
	// Code Modification - Water Reflections: Planar runs only while the reflection mode selects it.
	return CRenderer::GetWaterVolumePlanarReflectionLevel() > 0;
	// End of Code Modification - Water Reflections
}

bool IsDebugEnabled()
{
	return IsEnabled() && CRenderer::CV_r_watervolumeplanarreflection_debug > 0;
}

float GetRippleDistortionScale()
{
	return clamp_tpl(CRenderer::CV_r_watervolumeplanarreflection_ripple_distortion, 0.0f, 4.0f);
}

float GetCameraOffsetScale()
{
	return clamp_tpl(CRenderer::CV_r_watervolumeplanarreflection_camera_offset, 0.0f, 2.0f);
}

// Code Modification - Planar Reflection Clip Plane Depth: Keep the public setting
// in meters and clamp invalid configuration before it reaches projection math.
float GetClipPlaneDepth()
{
	return clamp_tpl(CRenderer::CV_r_watervolumeplanarreflection_clip_plane_depth, 0.0f, 10.0f);
}
// End of Code Modification - Planar Reflection Clip Plane Depth
}

