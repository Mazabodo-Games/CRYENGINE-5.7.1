// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionFrameData.h"

#include "WaterVolumePlanarReflectionBlur.h"
#include "WaterVolumePlanarReflectionSelection.h"
#include "WaterVolumePlanarReflectionUpdate.h"
#include "../../Water.h"

namespace WaterVolumePlanarReflections
{
// Code Modification - Water Volume Planar Reflections Stability: Keep every reset path
// using the same defaults so invalid frame slots, last-frame cache, and reused state cannot
// drift apart as new debug or shader parameters are added.
void ResetFrameData(SFrameData& frameData)
{
	frameData.texgen.SetIdentity();
	frameData.plane = Vec4(ZERO);
	frameData.clipPlane = Vec4(ZERO);
	frameData.params = Vec4(ZERO);
	frameData.transitionParams = Vec4(1.0f, 0.0f, 0.0f, 0.0f);
	frameData.debugMetrics = Vec4(ZERO);
	frameData.reflectionBlurScale = 0.0f;
	for (int32 sampleIndex = 0; sampleIndex < SFrameData::MaxDebugScreenSamples; ++sampleIndex)
		frameData.debugScreenSamples[sampleIndex] = Vec4(ZERO);
	frameData.cameraPosition = Vec3(ZERO);
	frameData.cameraDirection = Vec3(0.0f, 1.0f, 0.0f);
	frameData.frameId = -1;
	frameData.textureId = -1;
	frameData.debugSelectionMode = 0;
	frameData.debugCandidateIndex = -1;
	frameData.debugCurrentCandidateIndex = -1;
	frameData.debugPendingCandidateIndex = -1;
	frameData.debugTransitionPhase = eTransitionPhase_Stable;
	frameData.debugScreenSampleCount = 0;
	frameData.debugVisibilityMode = 0;
	frameData.debugVisibilityStatus = eVisibilityStatus_Unknown;
	frameData.debugSurfaceBatchPresent = 0;
	frameData.hasSecondaryReflectionPlane = true;
	frameData.needsMipmap = false;
}
// End of Code Modification - Water Volume Planar Reflections Stability

void InitializeFrameForPrepare(SFrameData& frameData, const int32 frameID, const int32 selectionMode)
{
	frameData.frameId = frameID;
	frameData.debugVisibilityMode = selectionMode;
	frameData.debugVisibilityStatus = eVisibilityStatus_Unknown;
	frameData.debugSurfaceBatchPresent = 0;
}

bool TryGetPlaneFromFrameData(const SFrameData* pFrameData, Plane& outPlane)
{
	if (!pFrameData || pFrameData->params.x <= 0.5f)
		return false;

	outPlane.n = Vec3(pFrameData->plane.x, pFrameData->plane.y, pFrameData->plane.z);
	outPlane.d = pFrameData->plane.w;
	return outPlane.n.GetLengthSquared() > 1e-6f;
}

// Code Modification - Water Volume Planar Reflections Stability: Keep shader-facing
// planar projection fields together so freshly rendered and reused frames update the
// same state when the recursive camera or water plane changes.
void SetPreparedFrameData(
	SFrameData& frameData,
	const Matrix44A& texgen,
	const Plane& reflectionPlane,
	const Plane& clipPlane,
	const int32 targetWidth,
	const int32 targetHeight,
	const float reflectionBlurScale,
	const float planarBlend,
	const int32 transitionPhase,
	const Vec3& cameraPosition,
	const Vec3& cameraDirection)
{
	frameData.texgen = texgen;
	frameData.plane = Vec4(reflectionPlane.n, reflectionPlane.d);
	frameData.clipPlane = Vec4(clipPlane.n, clipPlane.d);
	frameData.params = Vec4(1.0f, float(targetWidth), float(targetHeight), 0.0f);
	frameData.reflectionBlurScale = reflectionBlurScale;
	// Code Modification - Water Volume Planar Reflections Clip Plane: Keep the
	// sidecar composition-mask channels disabled because the water-plane cut now
	// happens in geometry/depth and should not remove reflected fog/cloud pixels.
	frameData.transitionParams = Vec4(planarBlend, float(transitionPhase), 0.0f, 0.0f);
	// End of Code Modification - Water Volume Planar Reflections Clip Plane
	frameData.cameraPosition = cameraPosition;
	frameData.cameraDirection = cameraDirection.GetNormalizedSafe(Vec3(0.0f, 1.0f, 0.0f));
}

void RefreshReusedFrameDataProjection(SFrameData& reusedFrameData, const SFrameData& preparedFrameData)
{
	reusedFrameData.texgen = preparedFrameData.texgen;
	reusedFrameData.plane = preparedFrameData.plane;
	reusedFrameData.clipPlane = preparedFrameData.clipPlane;
	reusedFrameData.params = preparedFrameData.params;
	reusedFrameData.reflectionBlurScale = preparedFrameData.reflectionBlurScale;
	reusedFrameData.transitionParams = preparedFrameData.transitionParams;
	reusedFrameData.cameraPosition = preparedFrameData.cameraPosition;
	reusedFrameData.cameraDirection = preparedFrameData.cameraDirection;
}
// End of Code Modification - Water Volume Planar Reflections Stability

void ApplyPendingDebug(
	SFrameData& frameData,
	const SDominantWaterVolumeSelectionDebugInfo& selectionDebugInfo,
	const int32 selectionMode,
	const int32 activeCandidateIndex,
	const int32 pendingCandidateIndex,
	const int32 transitionPhase,
	const int32 surfaceBatchPresent)
{
	ApplySelectionDebug(
		frameData,
		selectionDebugInfo,
		selectionMode,
		activeCandidateIndex,
		pendingCandidateIndex,
		transitionPhase,
		eVisibilityStatus_PendingConfirmation,
		surfaceBatchPresent);
}

void ApplyActiveDebug(
	SFrameData& frameData,
	const SDominantWaterVolumeSelectionDebugInfo& selectionDebugInfo,
	const int32 selectionMode,
	const int32 activeCandidateIndex,
	const int32 pendingCandidateIndex,
	const int32 transitionPhase,
	const int32 surfaceBatchPresent)
{
	ApplySelectionDebug(
		frameData,
		selectionDebugInfo,
		selectionMode,
		activeCandidateIndex,
		pendingCandidateIndex,
		transitionPhase,
		eVisibilityStatus_Active,
		surfaceBatchPresent);
}

// Code Modification - Water Volume Planar Reflections Debug: Selection and transition
// debug fields are written from several early-out/reuse paths. Centralizing the copy keeps
// skipped frames, pending confirmation, and freshly rendered frames reporting the same data.
void ApplySelectionDebug(
	SFrameData& frameData,
	const SDominantWaterVolumeSelectionDebugInfo& selectionDebugInfo,
	const int32 selectionMode,
	const int32 activeCandidateIndex,
	const int32 pendingCandidateIndex,
	const int32 transitionPhase,
	const int32 visibilityStatus,
	const int32 surfaceBatchPresent)
{
	frameData.debugMetrics = Vec4(selectionDebugInfo.coveragePercent, selectionDebugInfo.centerProximity, selectionDebugInfo.frontness, selectionDebugInfo.score);
	frameData.debugSelectionMode = selectionDebugInfo.selectionMode;
	frameData.debugCandidateIndex = selectionDebugInfo.candidateIndex;
	frameData.debugCurrentCandidateIndex = activeCandidateIndex;
	frameData.debugPendingCandidateIndex = pendingCandidateIndex;
	frameData.debugTransitionPhase = transitionPhase;
	frameData.debugScreenSampleCount = selectionDebugInfo.screenSampleCount;
	frameData.debugVisibilityMode = selectionMode;
	frameData.debugVisibilityStatus = visibilityStatus;
	frameData.debugSurfaceBatchPresent = surfaceBatchPresent;
	frameData.hasSecondaryReflectionPlane = selectionDebugInfo.hasSecondaryPlane;
	frameData.reflectionBlurScale = selectionDebugInfo.reflectionBlurScale;

	for (int32 sampleIndex = 0; sampleIndex < selectionDebugInfo.screenSampleCount; ++sampleIndex)
		frameData.debugScreenSamples[sampleIndex] = selectionDebugInfo.screenSamples[sampleIndex];
}
// End of Code Modification - Water Volume Planar Reflections Debug
}

// Code Modification - Water Volume Planar Reflections Stability: Store CPU-side planar
// projection state in a small frame ring so render-thread water composition reads the state
// that belongs to its RenderView instead of whatever the main thread prepared most recently.
CWaterStage::SWaterVolumePlanarReflectionFrameData& CWaterStage::GetWaterVolumePlanarReflectionFrameData(const int32 frameID)
{
	return m_waterVolumePlanarReflectionFrameData[frameID % WaterVolumePlanarReflectionFrameDataCount];
}

const CWaterStage::SWaterVolumePlanarReflectionFrameData* CWaterStage::GetValidWaterVolumePlanarReflectionFrameData(const int32 frameID) const
{
	const SWaterVolumePlanarReflectionFrameData& frameData =
		m_waterVolumePlanarReflectionFrameData[frameID % WaterVolumePlanarReflectionFrameDataCount];
	if (frameData.frameId != frameID || frameData.textureId < 0 || frameData.textureId >= 2 || frameData.params.x <= 0.5f)
		return nullptr;

	return &frameData;
}

void CWaterStage::InvalidateWaterVolumePlanarReflectionFrameData(const int32 frameID)
{
	WaterVolumePlanarReflections::ResetFrameData(GetWaterVolumePlanarReflectionFrameData(frameID));
}

bool CWaterStage::IsLastWaterVolumePlanarReflectionFrameDataValid(int32 targetWidth, int32 targetHeight) const
{
	if (m_lastWaterVolumePlanarReflectionFrameData.frameId < 0 ||
	    m_lastWaterVolumePlanarReflectionFrameData.textureId < 0 ||
	    m_lastWaterVolumePlanarReflectionFrameData.textureId >= 2 ||
	    m_lastWaterVolumePlanarReflectionFrameData.params.x <= 0.5f)
	{
		return false;
	}

	CTexture* pLastTexture = CRendererResources::s_ptexWaterVolumeRefl[m_lastWaterVolumePlanarReflectionFrameData.textureId];
	if (!pLastTexture || !CTexture::IsTextureExist(pLastTexture))
		return false;

	return pLastTexture->GetWidth() == targetWidth && pLastTexture->GetHeight() == targetHeight;
}

bool CWaterStage::ShouldUpdateWaterVolumePlanarReflection(const int32 frameID, float currTime, int32 targetWidth, int32 targetHeight, const Vec3& cameraPosition, const Vec3& cameraDirection, float reflectionBlurScale) const
{
	if (!IsLastWaterVolumePlanarReflectionFrameDataValid(targetWidth, targetHeight))
		return true;

	// Code Modification - Water Volume Planar Reflection Blur: The blur is baked into the
	// reflection RT before mip generation, so changing the material slider must refresh the
	// planar pass instead of reusing a texture filtered with the previous amount.
	if (WaterVolumePlanarReflections::HasBlurScaleChanged(reflectionBlurScale, m_lastWaterVolumePlanarReflectionFrameData.reflectionBlurScale))
		return true;
	// End of Code Modification - Water Volume Planar Reflection Blur

	int32 updateRate = WaterVolumePlanarReflections::GetUpdateRate();
	if (updateRate <= 1)
		return true;

	// Code Modification - Water Volume Planar Reflections Update Rate: The normal
	// update-rate skip is safe only while the view remains close to the last rendered
	// planar camera. Fast movement keeps the half-rate optimization during stable
	// motion, but refreshes before stale reflections visibly duplicate.
	if (WaterVolumePlanarReflections::HasCameraMovedTooFar(cameraPosition, m_lastWaterVolumePlanarReflectionFrameData.cameraPosition))
		return true;

	if (WaterVolumePlanarReflections::HasCameraRotatedTooFar(cameraDirection, m_lastWaterVolumePlanarReflectionFrameData.cameraDirection))
		return true;
	// End of Code Modification - Water Volume Planar Reflections Update Rate

	if (updateRate < 10)
	{
		const int32 elapsedFrames = frameID - m_lastWaterVolumePlanarReflectionUpdateFrameId;
		return elapsedFrames < 0 || elapsedFrames >= updateRate;
	}

	const float minUpdateInterval = 1.0f / static_cast<float>(updateRate);
	const float elapsedTime = currTime - m_lastWaterVolumePlanarReflectionUpdateTime;
	return elapsedTime < 0.0f || elapsedTime >= minUpdateInterval;
}

void CWaterStage::ReuseLastWaterVolumePlanarReflectionFrameData(const int32 frameID)
{
	SWaterVolumePlanarReflectionFrameData& frameData = GetWaterVolumePlanarReflectionFrameData(frameID);
	frameData = m_lastWaterVolumePlanarReflectionFrameData;
	frameData.frameId = frameID;
	frameData.needsMipmap = false;
}

void CWaterStage::StoreLastWaterVolumePlanarReflectionFrameData(const SWaterVolumePlanarReflectionFrameData& frameData, const int32 frameID, float currTime)
{
	m_lastWaterVolumePlanarReflectionFrameData = frameData;
	m_lastWaterVolumePlanarReflectionFrameData.frameId = frameID;
	m_lastWaterVolumePlanarReflectionFrameData.needsMipmap = false;
	m_lastWaterVolumePlanarReflectionUpdateFrameId = frameID;
	m_lastWaterVolumePlanarReflectionUpdateTime = currTime;
}
// End of Code Modification - Water Volume Planar Reflections Stability

