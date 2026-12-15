// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "OceanPlanarReflectionDepthBridge.h"

#include "../../Fog.h"
#include "../../SceneGBuffer.h"
#include "../../VolumetricClouds.h"
#include "../../VolumetricFog.h"
#include "../PlanarReflectionClipPlane.h"
#include "OceanPlanarReflectionPass.h"
#include "OceanPlanarReflectionSettings.h"

namespace OceanPlanarReflections
{
SDepthBridgeClipPlane GetDepthBridgeClipPlane(const CRenderView* pRenderView)
{
	SDepthBridgeClipPlane result;
	if (!IsRenderView(pRenderView) || !UsesWaterPlaneClip())
		return result;

	I3DEngine* p3DEngine = gEnv ? gEnv->p3DEngine : nullptr;
	if (!p3DEngine)
		return result;

	const CCamera& camera = pRenderView->GetCamera(CCamera::eEye_Left);

	// Code Modification - Ocean Planar Reflections Clip Plane: The mini-GBuffer and
	// SVO shaders consume the world-space ocean rejection plane, not the reflected
	// camera's oblique/frustum coefficients. The reflected camera may temporarily
	// disable its oblique projection while SVO builds stable screen-space inputs.
	Plane oceanPlane;
	oceanPlane.n = Vec3(0.0f, 0.0f, 1.0f);
	oceanPlane.d = p3DEngine->GetWaterLevel();
	if ((camera.GetPosition() | oceanPlane.n) - oceanPlane.d > 0.0f)
	{
		oceanPlane.n = -oceanPlane.n;
		oceanPlane.d = -oceanPlane.d;
	}

	// Code Modification - Planar Reflection Clip Plane Depth: Rebuild the same
	// camera-safe offset used by the recursive scene so GBuffer and SVO clip at the
	// identical signed distance without moving the physical ocean surface.
	const PlanarReflections::SClipPlaneDepthResult clipPlaneDepth =
		PlanarReflections::BuildBelowSurfaceClipPlane(
			oceanPlane,
			camera,
			GetClipPlaneDepth());
	result.plane = Vec4(clipPlaneDepth.clipPlane.n, clipPlaneDepth.clipPlane.d);
	// End of Code Modification - Planar Reflection Clip Plane Depth
	result.enabled = true;
	// End of Code Modification - Ocean Planar Reflections Clip Plane
	return result;
}

// Code Modification - Planar Reflection GBuffer Soft Depth: Bind Ocean clipping and the
// regular-projection terrain comparison surface as one mini-GBuffer operation.
bool ExecuteDepthBridgePlanarGBuffer(CSceneGBufferStage* pSceneGBufferStage, const CRenderView* pRenderView, CTexture* pTerrainSoftDepthOverride)
{
	if (!pSceneGBufferStage || !IsRenderView(pRenderView))
		return false;

	// Code Modification - Ocean Planar Reflection 5.7 Depth Bridge: The 5.7 mini-GBuffer shares the final reflected render view and its oblique camera clip; its camera-local resources replace the private 5.5 soft-depth argument.
	(void)pTerrainSoftDepthOverride;
	return pSceneGBufferStage->ExecutePlanarReflectionGBuffer();
	// End of Code Modification - Ocean Planar Reflection 5.7 Depth Bridge
}
// End of Code Modification - Planar Reflection GBuffer Soft Depth

CTexture* PrepareDepthBridgeUnclippedDepth(CRenderView* pRenderView, CSceneGBufferStage* pSceneGBufferStage, CTexture* pDepthTex, _smart_ptr<CTexture>& pUnclippedDepth, const std::function<void()>& refreshViewConstants)
{
	// Code Modification - Planar Reflection Profiling: Isolate the optional second
	// full-scene depth pass from the clipped depth used by the final reflection.
	PROFILE_LABEL_SCOPE("PLANAR_UNCLIPPED_DEPTH");
	// End of Code Modification - Planar Reflection Profiling

	if (!IsRenderView(pRenderView) || !UsesWaterPlaneClip() || !pSceneGBufferStage)
		return nullptr;

	const int width = max(1, pDepthTex ? pDepthTex->GetWidth() : CRendererResources::s_renderWidth);
	const int height = max(1, pDepthTex ? pDepthTex->GetHeight() : CRendererResources::s_renderHeight);
	if (!pUnclippedDepth || pUnclippedDepth->GetWidth() != width || pUnclippedDepth->GetHeight() != height)
	{
		pUnclippedDepth = nullptr;
		pUnclippedDepth = CRendererResources::CreateDepthTarget(width, height, ColorF(Clr_FarPlane_Rev.r, 1, 0, 0), eTF_Unknown);
	}

	if (!CTexture::IsTextureExist(pUnclippedDepth))
		return nullptr;

	const CCamera clippedCamera = pRenderView->GetCamera(CCamera::eEye_Left);
	const CCamera clippedPreviousCamera = pRenderView->GetPreviousCamera(CCamera::eEye_Left);
	CCamera unclippedCamera = clippedCamera;
	CCamera unclippedPreviousCamera = clippedPreviousCamera;
	unclippedCamera.SetObliqueClipPlaneEnabled(false);
	unclippedPreviousCamera.SetObliqueClipPlaneEnabled(false);

	pRenderView->SetCameras(&unclippedCamera, 1);
	pRenderView->SetPreviousFrameCameras(&unclippedPreviousCamera, 1);
	pRenderView->CalculateViewInfo();
	refreshViewConstants();

	pSceneGBufferStage->ExecuteMinimumZpass(pUnclippedDepth);

	pRenderView->SetCameras(&clippedCamera, 1);
	pRenderView->SetPreviousFrameCameras(&clippedPreviousCamera, 1);
	pRenderView->CalculateViewInfo();
	refreshViewConstants();
	return pUnclippedDepth;
}

void SetDepthBridgeVolumetricInjectionOverride(CVolumetricFogStage* pVolumetricFogStage, CTexture* pUnclippedDepth)
{
	if (pVolumetricFogStage)
		pVolumetricFogStage->SetOceanPlanarDepthOverride(UsesClippedDepthForFogInjection() ? nullptr : pUnclippedDepth);
}

void SetDepthBridgeFullscreenFogOverride(CFogStage* pFogStage, CTexture* pUnclippedDepth)
{
	if (pFogStage)
		pFogStage->SetOceanPlanarDepthOverride(UsesClippedDepthForFogInjection() ? nullptr : pUnclippedDepth);
}

void SetDepthBridgeCloudOverride(CVolumetricCloudsStage* pVolumetricCloudsStage, CTexture* pUnclippedDepth)
{
	// Code Modification - Ocean Planar Reflection Clouds: The validated 5.7 cloud path owns its depth policy; fog mode switching must not mutate its resources.
	(void)pVolumetricCloudsStage;
	(void)pUnclippedDepth;
	// End of Code Modification - Ocean Planar Reflection Clouds
}

void ClearDepthBridgeOverrides(CVolumetricFogStage* pVolumetricFogStage, CFogStage* pFogStage, CVolumetricCloudsStage* pVolumetricCloudsStage)
{
	if (pVolumetricFogStage)
		pVolumetricFogStage->SetOceanPlanarDepthOverride(nullptr);
	if (pFogStage)
		pFogStage->SetOceanPlanarDepthOverride(nullptr);
	// Code Modification - Ocean Planar Reflection Clouds: Do not clear or replace cloud-owned state from the ocean fog bridge.
	(void)pVolumetricCloudsStage;
	// End of Code Modification - Ocean Planar Reflection Clouds
}
}
