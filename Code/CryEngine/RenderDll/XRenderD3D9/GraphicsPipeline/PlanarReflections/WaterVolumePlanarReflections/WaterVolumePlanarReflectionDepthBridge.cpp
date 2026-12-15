// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionDepthBridge.h"

#include "../../Fog.h"
#include "../../SceneGBuffer.h"
#include "../../VolumetricClouds.h"
#include "../../VolumetricFog.h"
#include "../../Water.h"
#include "WaterVolumePlanarReflectionFog.h"
#include "WaterVolumePlanarReflectionPass.h"

namespace WaterVolumePlanarReflections
{
SDepthBridgeClipPlane GetDepthBridgeClipPlane(const CWaterStage* pWaterStage, const CRenderView* pRenderView)
{
	SDepthBridgeClipPlane result;
	if (!pWaterStage || !IsRenderView(pRenderView))
		return result;

	const CWaterStage::SWaterVolumePlanarReflectionFrameData* pPlanarFrameData =
		pWaterStage->GetValidWaterVolumePlanarReflectionFrameData(pRenderView->GetFrameId());
	if (!pPlanarFrameData)
		return result;

	// Code Modification - Planar Reflection Clip Plane Depth: Mini-GBuffer and SVO
	// must consume the exact offset plane used by camera and CPU clipping this frame.
	result.plane = pPlanarFrameData->clipPlane;
	// End of Code Modification - Planar Reflection Clip Plane Depth
	// The SVO mini-GBuffer must use the same water-plane rejection as the final
	// reflected scene, otherwise below-water pixels can feed GI and shadow masks.
	result.enabled = UsesWaterPlaneClip() &&
		Vec3(result.plane.x, result.plane.y, result.plane.z).GetLengthSquared() > 0.000001f;
	return result;
}

// Code Modification - Planar Reflection GBuffer Soft Depth: Bind WaterVolume clipping and
// the regular-projection terrain comparison surface as one mini-GBuffer operation.
bool ExecuteDepthBridgePlanarGBuffer(CSceneGBufferStage* pSceneGBufferStage, const CWaterStage* pWaterStage, const CRenderView* pRenderView, CTexture* pTerrainSoftDepthOverride)
{
	if (!pSceneGBufferStage)
		return false;

	const SDepthBridgeClipPlane clipPlane = GetDepthBridgeClipPlane(pWaterStage, pRenderView);
	pSceneGBufferStage->SetPlanarReflectionClipPlane(clipPlane.plane, clipPlane.enabled);
	const bool bResult = pSceneGBufferStage->ExecutePlanarReflectionGBuffer(pTerrainSoftDepthOverride);
	pSceneGBufferStage->SetPlanarReflectionClipPlane(Vec4(0, 0, 0, 0), false);
	return bResult;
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
		pVolumetricFogStage->SetWaterVolumePlanarDepthOverride(UsesClippedDepthForFogInjection() ? nullptr : pUnclippedDepth);
}

void SetDepthBridgeFullscreenFogOverride(CFogStage* pFogStage, CTexture* pUnclippedDepth)
{
	if (pFogStage)
		pFogStage->SetWaterVolumePlanarDepthOverride(UsesClippedDepthForFogInjection() ? nullptr : pUnclippedDepth);
}

void SetDepthBridgeCloudOverride(CVolumetricCloudsStage* pVolumetricCloudsStage, CTexture* pUnclippedDepth)
{
	if (pVolumetricCloudsStage)
	{
		// Code Modification - Water Volume Planar Reflection Clouds: Use the final
		// clipped view depth in mode 1 so invisible geometry cannot cut cloud silhouettes.
		pVolumetricCloudsStage->SetWaterVolumePlanarDepthOverride(
			UsesClippedDepthForCloudComposition() ? nullptr : pUnclippedDepth);
		// End of Code Modification - Water Volume Planar Reflection Clouds
	}
}

void ClearDepthBridgeOverrides(CVolumetricFogStage* pVolumetricFogStage, CFogStage* pFogStage, CVolumetricCloudsStage* pVolumetricCloudsStage)
{
	if (pVolumetricFogStage)
		pVolumetricFogStage->SetWaterVolumePlanarDepthOverride(nullptr);
	if (pFogStage)
		pFogStage->SetWaterVolumePlanarDepthOverride(nullptr);
	if (pVolumetricCloudsStage)
		pVolumetricCloudsStage->SetWaterVolumePlanarDepthOverride(nullptr);
}
}

