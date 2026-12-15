// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionDebug.h"

#include "Common/RenderView.h"
#include <CryRenderer/IRenderAuxGeom.h>

namespace WaterVolumePlanarReflections
{
const char* GetTransitionPhaseName(int32 phase)
{
	switch (phase)
	{
	case eTransitionPhase_FadingOut:
		return "fade-out";
	case eTransitionPhase_FadingIn:
		return "fade-in";
	default:
		return "stable";
	}
}

const char* GetVisibilityModeName(int32 selectionMode)
{
	switch (selectionMode)
	{
	case 3:
		return "dense-legacy-debug";
	case 2:
		return "dense-optimized";
	case 1:
		return "focused-samples";
	default:
		return "nearest";
	}
}

const char* GetVisibilityStatusName(int32 status)
{
	switch (status)
	{
	case eVisibilityStatus_Active:
		return "PLANAR ACTIVE";
	case eVisibilityStatus_NoSurfaceBatch:
		return "SSR FALLBACK: NO SURFACE IN VIEW";
	case eVisibilityStatus_NoProjectedSurface:
		return "SSR FALLBACK: SURFACE NOT PROJECTED";
	case eVisibilityStatus_SamplesOccluded:
		return "SSR FALLBACK: SAMPLES MISSED OR OCCLUDED";
	case eVisibilityStatus_FadingToFallback:
		return "FADING PLANAR TO SSR";
	case eVisibilityStatus_PendingConfirmation:
		return "WAITING: SURFACE CONFIRMING";
	default:
		return "WAITING FOR VISIBILITY DATA";
	}
}

// Code Modification - Water Volume Planar Reflections Debug: Keep all HUD drawing for
// water-volume planar selection in the debug module so Water.cpp only decides when debug
// information should be shown, not how every label and screen sample is rendered.
void DrawDebugOverlay(CRenderView* pRenderView, const SFrameData& debugFrameData, const SFrameData* pPlanarFrameData)
{
	if (!pRenderView)
		return;

	const int32 debugFrameID = pRenderView->GetFrameId();
	const bool bHasVisibilityDebugData = debugFrameData.frameId == debugFrameID;

	if (bHasVisibilityDebugData)
	{
		const ColorF headerColor(0.2f, 1.0f, 1.0f, 1.0f);
		const ColorF statusColor = debugFrameData.debugVisibilityStatus == eVisibilityStatus_Active
			? ColorF(0.4f, 1.0f, 0.4f, 1.0f)
			: ColorF(1.0f, 0.75f, 0.25f, 1.0f);
		const float startX = 30.0f;
		float visibilityY = 70.0f;
		IRenderAuxText::Draw2dLabel(startX, visibilityY, 1.35f, headerColor, false, "Water Volume Planar Reflection");
		visibilityY += 16.0f;
		IRenderAuxText::Draw2dLabel(startX, visibilityY, 1.2f, statusColor, false, "visibility=%s  status=%s",
			GetVisibilityModeName(debugFrameData.debugVisibilityMode),
			GetVisibilityStatusName(debugFrameData.debugVisibilityStatus));
		visibilityY += 14.0f;
		IRenderAuxText::Draw2dLabel(startX, visibilityY, 1.2f, statusColor, false, "surfaceBatch=%s  output=%s",
			debugFrameData.debugSurfaceBatchPresent ? "yes" : "no",
			pPlanarFrameData ? "planar RT" : "SSR/fallback");
	}

	if (!pPlanarFrameData)
		return;

	const char* selectionModeLabel = "smart";
	if (pPlanarFrameData->debugSelectionMode == 0)
		selectionModeLabel = "nearest";
	else if (pPlanarFrameData->debugSelectionMode == 1)
		selectionModeLabel = "focused-samples";
	else if (pPlanarFrameData->debugSelectionMode == 2)
		selectionModeLabel = "dense-optimized";
	else if (pPlanarFrameData->debugSelectionMode == 3)
		selectionModeLabel = "dense-legacy-debug";

	const ColorF headerColor(0.2f, 1.0f, 1.0f, 1.0f);
	const ColorF valueColor(1.0f, 1.0f, 1.0f, 1.0f);
	const float startX = 30.0f;
	float y = bHasVisibilityDebugData ? 116.0f : 70.0f;
	if (!bHasVisibilityDebugData)
	{
		IRenderAuxText::Draw2dLabel(startX, y, 1.35f, headerColor, false, "Water Volume Planar Reflection");
		y += 16.0f;
	}
	IRenderAuxText::Draw2dLabel(startX, y, 1.2f, valueColor, false, "mode=%s  winner=%d  current=%d  pending=%d  rt=%d", selectionModeLabel, pPlanarFrameData->debugCandidateIndex, pPlanarFrameData->debugCurrentCandidateIndex, pPlanarFrameData->debugPendingCandidateIndex, pPlanarFrameData->textureId);
	y += 14.0f;
	IRenderAuxText::Draw2dLabel(startX, y, 1.2f, valueColor, false, "coverage=%.2f%%  center=%.3f  front=%.3f  score=%.3f", pPlanarFrameData->debugMetrics.x, pPlanarFrameData->debugMetrics.y, pPlanarFrameData->debugMetrics.z, pPlanarFrameData->debugMetrics.w);
	y += 14.0f;
	IRenderAuxText::Draw2dLabel(startX, y, 1.2f, valueColor, false, "phase=%s  blend=%.3f", GetTransitionPhaseName(pPlanarFrameData->debugTransitionPhase), pPlanarFrameData->transitionParams.x);
	y += 14.0f;
	IRenderAuxText::Draw2dLabel(startX, y, 1.2f, valueColor, false, "plane=(%.3f, %.3f, %.3f, %.3f)", pPlanarFrameData->plane.x, pPlanarFrameData->plane.y, pPlanarFrameData->plane.z, pPlanarFrameData->plane.w);

	if (pPlanarFrameData->debugSelectionMode < 1 || pPlanarFrameData->debugScreenSampleCount <= 0)
		return;

	IRenderAuxGeom* pAuxGeom = gEnv->pRenderer ? gEnv->pRenderer->GetIRenderAuxGeom() : nullptr;
	if (!pAuxGeom)
		return;

	const SAuxGeomRenderFlags previousFlags = pAuxGeom->GetRenderFlags();
	SAuxGeomRenderFlags debugFlags(e_Def2DPublicRenderflags);
	debugFlags.SetDepthTestFlag(e_DepthTestOff);
	debugFlags.SetDepthWriteFlag(e_DepthWriteOff);
	pAuxGeom->SetRenderFlags(debugFlags);

	const SRenderViewport debugViewport = pRenderView->GetViewport();
	const float screenLeft = float(debugViewport.x);
	const float screenTop = float(debugViewport.y);
	const float screenWidth = float(max(1, debugViewport.width));
	const float screenHeight = float(max(1, debugViewport.height));
	for (int32 sampleIndex = 0; sampleIndex < pPlanarFrameData->debugScreenSampleCount; ++sampleIndex)
	{
		const Vec4& sampleData = pPlanarFrameData->debugScreenSamples[sampleIndex];
		const int32 hitCandidateIndex = int32(sampleData.w);
		const float x = screenLeft + sampleData.x * screenWidth;
		const float yPos = screenTop + sampleData.y * screenHeight;
		const float halfSize = 6.0f + sampleData.z;

		ColorB sampleColor(255, 96, 96, 255);
		if (hitCandidateIndex == -2)
		{
			sampleColor = ColorB(210, 96, 255, 255);
		}
		else if (hitCandidateIndex >= 0)
		{
			if (hitCandidateIndex == pPlanarFrameData->debugCurrentCandidateIndex)
				sampleColor = ColorB(64, 255, 96, 255);
			else if (hitCandidateIndex == pPlanarFrameData->debugPendingCandidateIndex)
				sampleColor = ColorB(255, 220, 96, 255);
			else
				sampleColor = ColorB(96, 196, 255, 255);
		}

		pAuxGeom->DrawLine(Vec3(x - halfSize, yPos, 1.0f), sampleColor, Vec3(x + halfSize, yPos, 1.0f), sampleColor, 2.0f);
		pAuxGeom->DrawLine(Vec3(x, yPos - halfSize, 1.0f), sampleColor, Vec3(x, yPos + halfSize, 1.0f), sampleColor, 2.0f);
	}

	pAuxGeom->SetRenderFlags(previousFlags);
}
// End of Code Modification - Water Volume Planar Reflections Debug
}

