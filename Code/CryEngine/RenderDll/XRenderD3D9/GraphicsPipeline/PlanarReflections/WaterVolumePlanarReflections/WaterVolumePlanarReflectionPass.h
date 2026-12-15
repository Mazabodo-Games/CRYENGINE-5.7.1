// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include "../../../../Common/RenderView.h"
#include <Cry3DEngine/I3DEngine.h>
#include <CryRenderer/IRenderer.h>

class CCamera;
class CD3D9Renderer;
class CTexture;

namespace WaterVolumePlanarReflections
{
bool IsRenderView(const CRenderView* pRenderView);
bool IsReflectionLightingRenderView(const CRenderView* pRenderView);

bool IsShaderPass(const SRenderingPassInfo& passInfo);

// Code Modification - Planar Reflection Culling Contract: pReflectionClipPlane and
// cullingPlane describe conservative CPU render-item selection, not the camera-offset
// oblique raster plane. Pixel-accurate rejection remains a GPU responsibility so objects
// crossing an irregular WaterVolume boundary cannot disappear as camera height changes.
void SubmitRecursiveRenderView(
	CD3D9Renderer& renderer,
	I3DEngine& engine,
	CTexture* pTarget,
	const CCamera& camera,
	int renderPassFlags,
	int recursiveShaderFlags,
	SRenderViewInfo::EFlags recursiveViewFlags,
	const Plane* pReflectionClipPlane,
	const char* debugLabel);
void SubmitPreparedReflection(
	CD3D9Renderer& renderer,
	I3DEngine& engine,
	CTexture* pTarget,
	const CCamera& camera,
	const Plane& cullingPlane,
	bool bHighQualityRender,
	const char* debugLabel);
// End of Code Modification - Planar Reflection Culling Contract
}

