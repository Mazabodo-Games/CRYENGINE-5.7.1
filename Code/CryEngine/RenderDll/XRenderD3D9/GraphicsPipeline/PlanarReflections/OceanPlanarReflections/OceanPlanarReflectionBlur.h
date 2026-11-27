#pragma once

#include <CryRenderer/IShader.h>

class CGraphicsPipeline;
class CTexture;

namespace OceanPlanarReflections
{
float ClampBlurScale(float blurScale);
bool TryGetBlurScale(const SShaderItem& shaderItem, float& outBlurScale);
float GetBlurScale(IShader* pShader, IRenderShaderResources* pShaderResources);
void ApplyReflectionBlur(CGraphicsPipeline& graphicsPipeline, CTexture* pReflectionTex, CTexture* pReflectionDepthTex, const float anisoScale, const float reflectionBlurScale);
}

