// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include "OceanPlanarReflectionFog.h"

#include "../../../../Common/RenderView.h"
#include <functional>

class CFogStage;
class CSceneGBufferStage;
class CTexture;
class CVolumetricCloudsStage;
class CVolumetricFogStage;

namespace OceanPlanarReflections
{
struct SDepthBridgeClipPlane
{
	Vec4 plane = Vec4(0, 0, 0, 0);
	bool enabled = false;
};

SDepthBridgeClipPlane GetDepthBridgeClipPlane(const CRenderView* pRenderView);
// Code Modification - Planar Reflection GBuffer Soft Depth: The Ocean depth bridge supplies
// the reflected terrain comparison surface while enforcing its water clip plane.
bool ExecuteDepthBridgePlanarGBuffer(CSceneGBufferStage* pSceneGBufferStage, const CRenderView* pRenderView, CTexture* pTerrainSoftDepthOverride = nullptr);
// End of Code Modification - Planar Reflection GBuffer Soft Depth
CTexture* PrepareDepthBridgeUnclippedDepth(CRenderView* pRenderView, CSceneGBufferStage* pSceneGBufferStage, CTexture* pDepthTex, _smart_ptr<CTexture>& pUnclippedDepth, const std::function<void()>& refreshViewConstants);
void SetDepthBridgeVolumetricInjectionOverride(CVolumetricFogStage* pVolumetricFogStage, CTexture* pUnclippedDepth);
void SetDepthBridgeFullscreenFogOverride(CFogStage* pFogStage, CTexture* pUnclippedDepth);
void SetDepthBridgeCloudOverride(CVolumetricCloudsStage* pVolumetricCloudsStage, CTexture* pUnclippedDepth);
void ClearDepthBridgeOverrides(CVolumetricFogStage* pVolumetricFogStage, CFogStage* pFogStage, CVolumetricCloudsStage* pVolumetricCloudsStage);
}

