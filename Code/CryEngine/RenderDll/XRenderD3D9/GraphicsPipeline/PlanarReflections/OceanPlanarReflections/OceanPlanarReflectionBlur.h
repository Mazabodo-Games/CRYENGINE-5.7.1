// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include <CryRenderer/IShader.h>

class CGraphicsPipeline;
class CTexture;

namespace OceanPlanarReflections
{
float ClampBlurScale(float blurScale);
bool TryGetBlurScale(const SShaderItem& shaderItem, float& outBlurScale);
float GetBlurScale(IShader* pShader, IRenderShaderResources* pShaderResources);
// Code Modification - Ocean Trace Reflection Blur: Shared so the planar and the traced reflections never drift apart.
float ComputeBlurPixelScale(float anisoScale, float materialBlurScale);
// End of Code Modification - Ocean Trace Reflection Blur
void ApplyReflectionBlur(CGraphicsPipeline& graphicsPipeline, CTexture* pReflectionTex, CTexture* pReflectionDepthTex, const float anisoScale, const float reflectionBlurScale);
}

