// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionFog.h"

#include "../../../../Common/RendererCVars.h"

namespace WaterVolumePlanarReflections
{
namespace
{
bool IsVolumetricFogCVarEnabled()
{
	return CRenderer::CV_r_watervolumeplanarreflection_volumetric_fog > 0;
}
}

bool IsVolumetricFogEnabled(const CRenderView* pRenderView, const bool bRendererVolumetricFogEnabled)
{
	// Water-volume planar reflections use dedicated recursive voxel-fog resources.
	// Keeping the gate here prevents main-view or ocean reflection fog textures from
	// being inherited when the feature is disabled for this reflection path.
	return IsRenderView(pRenderView) &&
	       IsVolumetricFogCVarEnabled() &&
	       bRendererVolumetricFogEnabled;
}

bool IsVolumetricCloudsEnabled(const CRenderView* pRenderView)
{
	// Code Modification - Planar Reflection Performance: A reflection-local cloud
	// request has no consumer while the renderer-wide volumetric-cloud path is disabled.
	// Gate the recursive work by both states without changing either CVar.
	return IsRenderView(pRenderView) &&
	       CRenderer::CV_r_watervolumeplanarreflection_volumetric_clouds > 0 &&
	       CRenderer::CV_r_VolumetricClouds > 0;
	// End of Code Modification - Planar Reflection Performance
}

bool NeedsVolumetricDepth(const CRenderView* pRenderView)
{
	return IsRenderView(pRenderView) &&
	       (IsVolumetricFogCVarEnabled() || IsVolumetricCloudsEnabled(pRenderView));
}

bool UsesWaterPlaneClip()
{
	return CRenderer::CV_r_watervolumeplanarreflection_clip_plane == 1 ||
	       CRenderer::CV_r_watervolumeplanarreflection_clip_plane == 2;
}

bool UsesClippedDepthForFogInjection()
{
	return CRenderer::CV_r_watervolumeplanarreflection_clip_plane == 1;
}

bool UsesClippedDepthForCloudComposition()
{
	// Code Modification - Water Volume Planar Reflection Clouds: Clip mode 1 must
	// hide discarded geometry from cloud occlusion as well as from reflected color.
	return CRenderer::CV_r_watervolumeplanarreflection_clip_plane == 1;
	// End of Code Modification - Water Volume Planar Reflection Clouds
}

bool ShouldUseVoxelFog(const CRenderView* pRenderView, const bool bFog)
{
	return bFog && (!IsRenderView(pRenderView) || IsVolumetricFogCVarEnabled());
}

bool ShouldBindForwardVolumetricFogResources(const CRenderView* pRenderView, const bool bOnInit, const bool bFog, const bool bHasVolumetricFogStage)
{
	return !bOnInit &&
	       bFog &&
	       bHasVolumetricFogStage &&
	       IsRenderView(pRenderView) &&
	       IsVolumetricFogCVarEnabled();
}

bool ShouldAllowTransparentVoxelFog(const CRenderView* pRenderView, const bool bFog, const bool bHasVolumetricFogStage)
{
	return bFog &&
	       bHasVolumetricFogStage &&
	       (!IsRenderView(pRenderView) || IsVolumetricFogCVarEnabled());
}

bool ShouldSkipVolumetricFogExecution(const CRenderView* pRenderView)
{
	// Preserve the legacy recursive early-out unless the water-volume reflection path
	// explicitly owns voxel-fog resources for the current recursive view.
	return pRenderView &&
	       pRenderView->IsRecursive() &&
	       pRenderView->IsViewFlag(SRenderViewInfo::eFlags_PreserveMainVolumetricFog) &&
	       IsRenderView(pRenderView) &&
	       !IsVolumetricFogCVarEnabled();
}
}

