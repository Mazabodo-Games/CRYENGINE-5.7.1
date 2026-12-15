// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "OceanPlanarReflectionBlur.h"

#include "../../../../Common/RenderPipeline.h"
#include "../../StandardGraphicsPipeline.h"

namespace OceanPlanarReflections
{
float ClampBlurScale(const float blurScale)
{
	return clamp_tpl(blurScale, 0.0f, 8.0f);
}

bool TryGetBlurScale(const SShaderItem& shaderItem, float& outBlurScale)
{
	const float defaultBlurScale = 0.0f;
	if (!shaderItem.m_pShaderResources)
		return false;

	DynArrayRef<SShaderParam>& shaderParams = shaderItem.m_pShaderResources->GetParameters();
	for (int32 paramIndex = 0; paramIndex < shaderParams.size(); ++paramIndex)
	{
		const SShaderParam& shaderParam = shaderParams[paramIndex];
		if (stricmp(shaderParam.m_Name, "PlanarReflectionBlur"))
			continue;

		switch (shaderParam.m_Type)
		{
		case eType_FLOAT:
			outBlurScale = ClampBlurScale(shaderParam.m_Value.m_Float);
			return true;
		case eType_SHORT:
			outBlurScale = ClampBlurScale(float(shaderParam.m_Value.m_Short));
			return true;
		case eType_INT:
			outBlurScale = ClampBlurScale(float(shaderParam.m_Value.m_Int));
			return true;
		default:
			outBlurScale = defaultBlurScale;
			return true;
		}
	}

	return false;
}

float GetBlurScale(IShader* pShader, IRenderShaderResources* pShaderResources)
{
	const float defaultBlurScale = 0.0f;
	float blurScale = defaultBlurScale;

	SShaderItem shaderItem(pShader, pShaderResources);
	if (TryGetBlurScale(shaderItem, blurScale))
		return blurScale;

	return defaultBlurScale;
}

// Code Modification - Ocean Trace Reflection Blur: Planar footprint formula, shared with the traced reflection blur.
float ComputeBlurPixelScale(const float anisoScale, const float materialBlurScale)
{
	return ClampBlurScale(materialBlurScale) * 8.0f * max(1.0f - min(anisoScale / 100.0f, 1.0f), 0.2f);
}
// End of Code Modification - Ocean Trace Reflection Blur

void ApplyReflectionBlur(CGraphicsPipeline& graphicsPipeline, CTexture* pReflectionTex, CTexture* pReflectionDepthTex, const float anisoScale, const float reflectionBlurScale)
{
	if (!pReflectionTex || !pReflectionTex->GetDevTexture())
		return;

	const float materialBlurScale = ClampBlurScale(reflectionBlurScale);
	if (materialBlurScale <= 0.0f)
		return;

	// Code Modification - Ocean Planar Reflection Safe Blur: Slider 0 returns above before
	// allocating a temporary target or submitting GPU work. Enabled values retain the sharp
	// reflection as the dominant layer and extend only softened copies downward. Recursive depth
	// adds geometry/sky rejection when available; if that temporary target was already released,
	// the one-sided copies still run instead of incorrectly collapsing to the sharp base texture.
	// Code Modification - Ocean Resolution-Invariant Blur: Match WaterVolume by leaving all
	// main-resolution and reflection-resolution normalization to the shared fixed-reference
	// utility pass. Resolution CVars now change texture quality and cost, not artistic radius.
	const float blurScale = materialBlurScale * 8.0f * max(1.0f - min(anisoScale / 100.0f, 1.0f), 0.2f);
	// End of Code Modification - Ocean Resolution-Invariant Blur
	// Code Modification - Ocean Planar Reflection Opacity: Match the WaterVolume composition
	// now requested for both planar-water systems. The sharp reflection remains undiluted while
	// accepted one-sided samples form the tail, avoiding radius-dependent apparent opacity loss.
	graphicsPipeline.ExecutePlanarReflectionBlur(pReflectionTex, pReflectionDepthTex, blurScale, Vec2(0.0f, 1.0f), true);
	// End of Code Modification - Ocean Planar Reflection Opacity
	// End of Code Modification - Ocean Planar Reflection Safe Blur
}
}
