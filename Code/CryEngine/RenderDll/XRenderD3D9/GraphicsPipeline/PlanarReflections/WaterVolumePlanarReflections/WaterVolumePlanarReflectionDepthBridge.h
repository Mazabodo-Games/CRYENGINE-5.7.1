// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include <functional>

#include "../../Common/GraphicsPipeline.h"

class CFogStage;
class CSceneGBufferStage;
class CVolumetricCloudsStage;
class CVolumetricFogStage;
class CWaterStage;

namespace WaterVolumePlanarReflections
{
struct SDepthBridgeClipPlane
{
	Vec4 plane = Vec4(0, 0, 0, 0);
	bool enabled = false;
};

SDepthBridgeClipPlane GetDepthBridgeClipPlane(const CWaterStage* pWaterStage, const CRenderView* pRenderView);
// Code Modification - Planar Reflection GBuffer Soft Depth: The WaterVolume depth bridge
// supplies the reflected terrain comparison surface while enforcing its water clip plane.
bool ExecuteDepthBridgePlanarGBuffer(CSceneGBufferStage* pSceneGBufferStage, const CWaterStage* pWaterStage, const CRenderView* pRenderView, CTexture* pTerrainSoftDepthOverride = nullptr);
// End of Code Modification - Planar Reflection GBuffer Soft Depth
CTexture* PrepareDepthBridgeUnclippedDepth(CRenderView* pRenderView, CSceneGBufferStage* pSceneGBufferStage, CTexture* pDepthTex, _smart_ptr<CTexture>& pUnclippedDepth, const std::function<void()>& refreshViewConstants);
void SetDepthBridgeVolumetricInjectionOverride(CVolumetricFogStage* pVolumetricFogStage, CTexture* pUnclippedDepth);
void SetDepthBridgeFullscreenFogOverride(CFogStage* pFogStage, CTexture* pUnclippedDepth);
void SetDepthBridgeCloudOverride(CVolumetricCloudsStage* pVolumetricCloudsStage, CTexture* pUnclippedDepth);
void ClearDepthBridgeOverrides(CVolumetricFogStage* pVolumetricFogStage, CFogStage* pFogStage, CVolumetricCloudsStage* pVolumetricCloudsStage);
}

