// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionBlur.h"

#include "../../../../Common/RenderPipeline.h"

#include <Cry3DEngine/IMaterial.h>
#include <Cry3DEngine/IRenderNode.h>

namespace WaterVolumePlanarReflections
{
float ClampBlurScale(float blurScale)
{
	return clamp_tpl(blurScale, 0.0f, 8.0f);
}

void ApplyReflectionBlur(CGraphicsPipeline& graphicsPipeline, CRenderView* pRenderView, CTexture* pReflectionTex, CTexture* pReflectionDepthTex, const Vec4* pReflectionPlane, const float reflectionBlurScale)
{
	if (!pReflectionTex || !pReflectionTex->GetDevTexture())
		return;

	const float materialBlurScale = ClampBlurScale(reflectionBlurScale);
	if (materialBlurScale <= 0.0f)
		return;

	float anisoScale = 1.0f;
	if (pReflectionPlane && pRenderView)
		anisoScale = fabsf(fabsf(pReflectionPlane->w) - pRenderView->GetCamera(CCamera::eEye_Left).GetPosition().z);

	// Code Modification - Water Volume Planar Reflection Safe Blur: Slider 0 returns above
	// before any direction math, temporary allocation, texture read, or GPU pass. Unlike the
	// horizontal ocean, a WaterVolume plane may be inclined or vertical. Project its camera-facing
	// normal onto the reflected camera screen and blur away from that normal, so "downward" means
	// the safe side of the authored plane instead of an incorrect fixed screen-Y direction.
	Vec2 blurDirection(0.0f, 1.0f);
	if (pReflectionPlane && pRenderView)
	{
		Vec3 planeNormal(pReflectionPlane->x, pReflectionPlane->y, pReflectionPlane->z);
		planeNormal.NormalizeSafe(Vec3(0.0f, 0.0f, 1.0f));
		const CCamera& reflectionCamera = pRenderView->GetCamera(CCamera::eEye_Left);
		if (planeNormal.Dot(reflectionCamera.GetPosition()) - pReflectionPlane->w < 0.0f)
			planeNormal = -planeNormal;

		const Vec3 cameraRight = reflectionCamera.GetMatrix().GetColumn0();
		const Vec3 cameraUp = reflectionCamera.GetUp();
		// The capture is a mirrored view, so its screen-space vertical runs opposite to the main
		// view. Trailing along the projected normal itself smears each reflected silhouette away
		// from the water line, which is the direction a real surface spreads a reflection.
		// Negating it here pulled the tail back toward the shore instead.
		const Vec2 projectedNormal(planeNormal.Dot(cameraRight), -planeNormal.Dot(cameraUp));
		blurDirection = projectedNormal.GetNormalizedSafe(Vec2(0.0f, 1.0f));
	}

	// The sharp center layer keeps silhouettes readable at high radii. Recursive depth rejects
	// geometry/sky crossings when available; if its temporary owner has released it already,
	// the directional color taps remain active and mip generation consumes the filtered result.
	// Code Modification - Water Volume Resolution-Invariant Blur: The utility pass owns the
	// approved 610x423 footprint captured with reflection scale 0.5. Keep this caller independent
	// of both the main and planar-reflection resolutions so either setting changes only RT quality,
	// not the requested artistic radius. Slider zero returned above before this calculation.
	const float blurScale = materialBlurScale * 8.0f * max(1.0f - min(anisoScale / 100.0f, 1.0f), 0.2f);
	// End of Code Modification - Water Volume Resolution-Invariant Blur
	// Code Modification - Water Volume Planar Reflection Opacity: WaterVolume composites the
	// blurred RT through refraction and Fresnel afterward. Ask the shared filter to keep the
	// original center contribution undiluted and use displaced samples only as a visible tail.
	graphicsPipeline.ExecutePlanarReflectionBlur(pReflectionTex, pReflectionDepthTex, blurScale, blurDirection, true);
	// End of Code Modification - Water Volume Planar Reflection Opacity
	// End of Code Modification - Water Volume Planar Reflection Safe Blur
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

float GetBlurScale(const SRendItem& renderItem)
{
	const float defaultBlurScale = 0.0f;
	float blurScale = defaultBlurScale;

	// Code Modification - Water Volume Planar Reflection Blur: Compiled render items may not
	// expose a reliable material through the render-object union. SortVal is the draw-time shader
	// item, so it keeps the RT blur slider tied to the surface that submitted this water pass.
	SShaderItem shaderItem;
	SRendItem::ExtractShaderItem(renderItem.SortVal, renderItem.nBatchFlags, shaderItem);
	if (TryGetBlurScale(shaderItem, blurScale))
		return blurScale;

	if (renderItem.pRenderObject && renderItem.pRenderObject->m_pCurrMaterial)
	{
		const SShaderItem& materialShaderItem = renderItem.pRenderObject->m_pCurrMaterial->GetShaderItem(0);
		if (TryGetBlurScale(materialShaderItem, blurScale))
			return blurScale;
	}

	return defaultBlurScale;
}

float GetBlurScale(const IRenderNode* pRenderNode)
{
	const float defaultBlurScale = 0.0f;
	float blurScale = defaultBlurScale;

	if (!pRenderNode)
		return defaultBlurScale;

	// Code Modification - Water Volume Planar Reflection Blur: Mode 0 selects from live
	// WaterVolume render nodes instead of EFSLIST_WATER render items, so it must read the same
	// material slider directly from the chosen render node.
	IMaterial* pMaterial = pRenderNode->GetMaterial(nullptr);
	if (pMaterial)
	{
		const SShaderItem& materialShaderItem = pMaterial->GetShaderItem(0);
		if (TryGetBlurScale(materialShaderItem, blurScale))
			return blurScale;
	}

	return defaultBlurScale;
}
}

