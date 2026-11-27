// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.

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

