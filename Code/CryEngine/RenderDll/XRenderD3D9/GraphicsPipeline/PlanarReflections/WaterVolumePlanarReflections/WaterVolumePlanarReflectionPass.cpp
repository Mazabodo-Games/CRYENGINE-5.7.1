// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionPass.h"

#include "WaterVolumePlanarReflectionFog.h"
#include "WaterVolumePlanarReflectionQuality.h"

#include "DriverD3D.h"
#include "Common/RenderOutput.h"

namespace WaterVolumePlanarReflections
{
// Code Modification - Water Volume Planar Reflection Ownership: Selection and camera
// construction happen in Water.cpp, while this helper owns recursive-view submission,
// the dedicated render output, and render-thread lifetime. The physical water plane is
// propagated through scene culling and shader clip paths so depth, GBuffer, lighting,
// fog, HMAO, shadows, probes, and clouds describe the same reflected half-space.
// Disabling r_WaterVolumeReflections prevents this recursive view from being submitted.
// End of Code Modification - Water Volume Planar Reflection Ownership

bool IsRenderView(const CRenderView* pRenderView)
{
	return pRenderView &&
	       pRenderView->IsRecursive() &&
	       pRenderView->IsViewFlag(SRenderViewInfo::eFlags_WaterVolumePlanarReflection);
}

bool IsReflectionLightingRenderView(const CRenderView* pRenderView)
{
	// Some renderer systems need the broader recursive-lighting reflection class:
	// water-volume planar views plus the extended recursive reflection path that
	// shares planar GI and shadow resources.
	return pRenderView &&
	       pRenderView->IsRecursive() &&
	       (pRenderView->IsViewFlag(SRenderViewInfo::eFlags_WaterVolumePlanarReflection) ||
	        pRenderView->IsViewFlag(SRenderViewInfo::eFlags_RecursiveReflectionExtended));
}

bool IsShaderPass(const SRenderingPassInfo& passInfo)
{
	return passInfo.IsRecursivePass() &&
	       passInfo.GetIRenderView() &&
	       (passInfo.GetIRenderView()->GetShaderRenderingFlags() & SHDF_WATER_VOLUME_PLANAR_REFLECTION) != 0;
}

// Code Modification - Water Volume Planar Reflections Stability: Keep recursive
// render-view submission in the pass helper so Water.cpp only prepares the selected
// plane/camera state, while this path owns the render-output lifetime and render-thread
// accessor cleanup required by the dedicated planar target.
void SubmitRecursiveRenderView(
	CD3D9Renderer& renderer,
	I3DEngine& engine,
	CTexture* pTarget,
	const CCamera& camera,
	const int renderPassFlags,
	const int recursiveShaderFlags,
	const SRenderViewInfo::EFlags recursiveViewFlags,
	const Plane* pReflectionClipPlane,
	const char* debugLabel)
{
	auto recursivePassInfo = SRenderingPassInfo::CreateRecursivePassRenderingInfo(camera, renderPassFlags);
	// Code Modification - Planar Reflection Culling: Store the physical water plane on
	// the recursive pass so scene traversal can reject bounds wholly outside the reflected
	// half-space. Bounds intersecting the plane are intentionally retained; later depth,
	// GBuffer, and color shaders apply the exact clip and keep every auxiliary buffer in
	// agreement with the visible reflection.
	if (pReflectionClipPlane)
		recursivePassInfo.SetPlanarReflectionClipPlane(*pReflectionClipPlane);
	// End of Code Modification - Planar Reflection Culling
	CRenderView* pRecursiveRenderView = recursivePassInfo.GetRenderView();
	_smart_ptr<CRenderView> pRecursiveRenderViewKeepAlive = pRecursiveRenderView;

	pRecursiveRenderView->SetRenderObjectAccessorThreadId(recursivePassInfo.ThreadID());
	pRecursiveRenderView->SetNoneWorkerThreadAccess(gEnv->mMainThreadId);

	pRecursiveRenderView->SetViewFlags(recursiveViewFlags);
	pRecursiveRenderView->SetSkinningDataPools(renderer.GetSkinningDataPools());
	pRecursiveRenderView->SetCameras(&camera, 1);
	pRecursiveRenderView->SetPreviousFrameCameras(&camera, 1);

	CRenderOutputPtr pRenderOutput = std::make_shared<CRenderOutput>(
		pTarget,
		FRT_CLEAR_COLOR | FRT_CLEAR_DEPTH,
		Clr_Transparent,
		Clr_FarPlane_Rev.r);

	pRecursiveRenderView->AssignRenderOutput(pRenderOutput);

	renderer.ExecuteRenderThreadCommand(
		[pRenderOutput, pRecursiveRenderViewKeepAlive]
		{
			pRenderOutput->BeginRendering(pRecursiveRenderViewKeepAlive);
		},
		ERenderCommandFlags::None
	);

	{
		// Code Modification - Planar Reflection Profiling: Isolate recursive world
		// traversal and render-item generation from the surrounding output commands.
		CRY_PROFILE_REGION(PROFILE_RENDERER, "PLANAR_RENDER_WORLD_CPU");
		engine.RenderWorld(recursiveShaderFlags, recursivePassInfo, debugLabel);
		// End of Code Modification - Planar Reflection Profiling
	}

	renderer.ExecuteRenderThreadCommand(
		[pRenderOutput, pRecursiveRenderViewKeepAlive]
		{
			pRenderOutput->EndRendering(pRecursiveRenderViewKeepAlive);
		},
		ERenderCommandFlags::None
	);

	renderer.ExecuteRenderThreadCommand(
		[pRecursiveRenderViewKeepAlive]
		{
			pRecursiveRenderViewKeepAlive->ClearRenderObjectAccessorThreadId();
			pRecursiveRenderViewKeepAlive->SetNoneWorkerThreadAccess(gEnv->mMainThreadId);
		},
		ERenderCommandFlags::None
	);
}
// End of Code Modification - Water Volume Planar Reflections Stability

void SubmitPreparedReflection(
	CD3D9Renderer& renderer,
	I3DEngine& engine,
	CTexture* pTarget,
	const CCamera& camera,
	const Plane& cullingPlane,
	const bool bHighQualityRender,
	const char* debugLabel)
{
	const int reflectionQuality = GetReflectionQuality();
	const int renderPassFlags = BuildRenderPassFlags(bHighQualityRender);
	const int recursiveShaderFlags = BuildRecursiveShaderFlags();
	const SRenderViewInfo::EFlags recursiveViewFlags = BuildRecursiveViewFlags(reflectionQuality);

	SubmitRecursiveRenderView(
		renderer,
		engine,
		pTarget,
		camera,
		renderPassFlags,
		recursiveShaderFlags,
		recursiveViewFlags,
		UsesWaterPlaneClip() ? &cullingPlane : nullptr,
		debugLabel);
}
}

