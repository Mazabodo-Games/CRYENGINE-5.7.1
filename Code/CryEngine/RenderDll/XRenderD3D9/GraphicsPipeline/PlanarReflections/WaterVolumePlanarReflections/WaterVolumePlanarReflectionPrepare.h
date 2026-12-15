// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include "WaterVolumePlanarReflectionTypes.h"

#include "../../../../Common/RenderView.h"
#include <CryRenderer/IRenderer.h>

class CCamera;
class CTexture;

namespace WaterVolumePlanarReflections
{
// Code Modification - Water Volume Planar Reflections Prepare: Keep the main
// prepare flow readable by grouping the frame-local values that are passed between
// selection, transition, frame-data, and render submission steps.
struct SPrepareContext
{
	CRenderView* pRenderView;
	CTexture* pReflectionTexture;
	SRenderViewport viewport;
	int32 frameID;
	int32 textureID;
	int32 selectionMode;
	int32 targetWidth;
	int32 targetHeight;
	float currTime;
};
// End of Code Modification - Water Volume Planar Reflections Prepare
}

