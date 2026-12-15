// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include <CryRenderer/IShader.h>

class CRenderView;
class CGraphicsPipeline;
class CTexture;
struct SRendItem;
struct IRenderNode;

namespace WaterVolumePlanarReflections
{
float ClampBlurScale(float blurScale);
void ApplyReflectionBlur(CGraphicsPipeline& graphicsPipeline, CRenderView* pRenderView, CTexture* pReflectionTex, CTexture* pReflectionDepthTex, const Vec4* pReflectionPlane, const float reflectionBlurScale);

// Code Modification - Water Volume Planar Reflection Blur: The blur must be resolved into the
// planar reflection render target before material sampling. Reading the material slider here keeps
// r_ShowRenderTarget honest: 0 preserves the original target, positive values opt into the extra pass.
bool TryGetBlurScale(const SShaderItem& shaderItem, float& outBlurScale);
float GetBlurScale(const SRendItem& renderItem);
float GetBlurScale(const IRenderNode* pRenderNode);
// End of Code Modification - Water Volume Planar Reflection Blur
}

