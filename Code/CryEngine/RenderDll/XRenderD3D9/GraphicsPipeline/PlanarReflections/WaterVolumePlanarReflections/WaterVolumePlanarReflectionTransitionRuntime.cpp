// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionTransitionRuntime.h"

#include "WaterVolumePlanarReflectionSelection.h"
#include "WaterVolumePlanarReflectionTransition.h"

namespace WaterVolumePlanarReflections
{
// Code Modification - Water Volume Planar Reflections Transition: Keep pending-owner
// reset logic with the transition runtime so selection and fade state do not have to
// duplicate default plane/candidate values.
void ResetPendingState(STransitionState& state)
{
	state.pendingCandidateIndex = -1;
	state.pendingStartTime = 0.0f;
	state.hasPendingPlane = false;
	state.pendingPlane.n = Vec3(0.0f, 0.0f, 1.0f);
	state.pendingPlane.d = 0.0f;
}

void ResetVisibilityCandidateState(STransitionState& state)
{
	state.visibilityCandidatePlane.n = Vec3(0.0f, 0.0f, 1.0f);
	state.visibilityCandidatePlane.d = 0.0f;
	state.visibilityCandidateIndex = -1;
	state.visibilityCandidateStartTime = 0.0f;
	state.hasVisibilityCandidate = false;
}
// End of Code Modification - Water Volume Planar Reflections Transition

// Code Modification - Water Volume Planar Reflection Surface Visibility: Clear planar
// ownership when the surface disappears so the shader selects SSR/fallback.
void ResetVisibilityState(STransitionState& state)
{
	state.currentPlane.n = Vec3(0.0f, 0.0f, 1.0f);
	state.currentPlane.d = 0.0f;
	state.currentCandidateIndex = -1;
	state.transitionPhase = eTransitionPhase_Stable;
	state.planarBlend = 0.0f;
	state.phaseStartTime = 0.0f;
	state.lastStableTime = 0.0f;
	state.hasCurrentPlane = false;
	state.visibilityLossStartTime = 0.0f;
	state.hasVisibilityLoss = false;
	ResetPendingState(state);
	ResetVisibilityCandidateState(state);
}
// End of Code Modification - Water Volume Planar Reflection Surface Visibility

bool ConfirmVisibleCandidate(STransitionState& state, const Plane& candidatePlane, const int32 candidateIndex, const float currTime)
{
	if (!state.hasVisibilityCandidate || !IsSameSelectionOwner(state.visibilityCandidatePlane, state.visibilityCandidateIndex, candidatePlane, candidateIndex))
	{
		state.visibilityCandidatePlane = candidatePlane;
		state.visibilityCandidateIndex = candidateIndex;
		state.visibilityCandidateStartTime = currTime;
		state.hasVisibilityCandidate = true;
		return GetPendingConfirmTime() <= 0.0f;
	}

	state.visibilityCandidateIndex = candidateIndex;
	state.visibilityCandidatePlane = candidatePlane;
	return (currTime - state.visibilityCandidateStartTime) >= GetPendingConfirmTime();
}

bool IsCurrentWinner(const STransitionState& state, const Plane& candidatePlane, const int32 candidateIndex)
{
	return state.hasCurrentPlane && IsSameSelectionOwner(state.currentPlane, state.currentCandidateIndex, candidatePlane, candidateIndex);
}

// Code Modification - Water Volume Planar Reflections Transition: Keep the sampled
// owner handoff state machine outside Water.cpp so the render submission path only
// decides what to render, while this helper owns the temporal rules that prevent one
// water volume from briefly displaying another volume's planar target.
STransitionUpdateResult UpdateTransitionState(
	STransitionState& state,
	const Plane& dominantPlane,
	const SDominantWaterVolumeSelectionDebugInfo& selectionDebugInfo,
	const int32 selectionMode,
	const float currTime)
{
	state.visibilityLossStartTime = 0.0f;
	state.hasVisibilityLoss = false;
	STransitionUpdateResult result;
	result.activePlane = dominantPlane;
	result.activeCandidateIndex = selectionDebugInfo.candidateIndex;
	result.pendingCandidateIndex = state.hasPendingPlane ? state.pendingCandidateIndex : -1;
	result.transitionPhase = eTransitionPhase_Stable;
	result.visibilityStatus = eVisibilityStatus_Active;
	result.planarBlend = 1.0f;
	result.shouldContinue = true;

	if (selectionMode <= 0)
	{
		state.currentPlane = dominantPlane;
		state.pendingPlane = dominantPlane;
		state.visibilityCandidatePlane = dominantPlane;
		state.currentCandidateIndex = selectionDebugInfo.candidateIndex;
		state.pendingCandidateIndex = -1;
		state.visibilityCandidateIndex = -1;
		state.transitionPhase = eTransitionPhase_Stable;
		state.planarBlend = 1.0f;
		state.phaseStartTime = currTime;
		state.pendingStartTime = 0.0f;
		state.visibilityCandidateStartTime = 0.0f;
		state.lastStableTime = currTime;
		state.hasCurrentPlane = true;
		state.hasPendingPlane = false;
		state.hasVisibilityCandidate = false;

		result.activePlane = state.currentPlane;
		result.activeCandidateIndex = state.currentCandidateIndex;
		result.pendingCandidateIndex = -1;
		return result;
	}

	const bool bWinnerIsCurrent = IsCurrentWinner(state, dominantPlane, selectionDebugInfo.candidateIndex);
	const bool bWinnerStrongEnough = (selectionDebugInfo.score <= 0.0f) || (selectionDebugInfo.score >= GetWinnerMargin());

	if (!state.hasCurrentPlane && !ConfirmVisibleCandidate(state, dominantPlane, selectionDebugInfo.candidateIndex, currTime))
	{
		result.visibilityStatus = eVisibilityStatus_PendingConfirmation;
		result.shouldContinue = false;
		return result;
	}

	// Code Modification - Water Volume Planar Reflection Surface Visibility: A single
	// unoccluded sample can appear while turning near cover. Require the same temporal
	// confirmation used for first activation before reversing fallback fade-out.
	if (bWinnerIsCurrent && state.transitionPhase == eTransitionPhase_FadingOut && !state.hasPendingPlane)
	{
		if (ConfirmVisibleCandidate(state, dominantPlane, selectionDebugInfo.candidateIndex, currTime))
		{
			const float fadeInTime = max(GetFadeInTime(), 1e-3f);
			const float currentBlend = clamp_tpl(state.planarBlend, 0.0f, 1.0f);
			state.transitionPhase = eTransitionPhase_FadingIn;
			state.phaseStartTime = currTime - currentBlend * fadeInTime;
			ResetVisibilityCandidateState(state);
		}
	}
	// End of Code Modification - Water Volume Planar Reflection Surface Visibility

	if (!state.hasCurrentPlane)
	{
		state.currentPlane = dominantPlane;
		state.currentCandidateIndex = selectionDebugInfo.candidateIndex;
		state.hasCurrentPlane = true;
		// Code Modification - Water Volume Planar Reflection Surface Visibility: New visibility fades in instead of snapping from SSR to planar.
		state.transitionPhase = eTransitionPhase_FadingIn;
		state.planarBlend = 0.0f;
		// End of Code Modification - Water Volume Planar Reflection Surface Visibility
		state.phaseStartTime = currTime;
		state.lastStableTime = currTime;
		ResetPendingState(state);
		ResetVisibilityCandidateState(state);
	}
	else
	{
		if (bWinnerIsCurrent)
		{
			// Code Modification - Water Volume Planar Reflections Transition: Keep the
			// active owner plane live during fade phases too. Sandbox transforms and
			// FlowGraph movement can change Z while a fade is already running, and the
			// recursive camera must follow that new plane instead of finishing with stale
			// height data.
			state.currentPlane = dominantPlane;
			state.currentCandidateIndex = selectionDebugInfo.candidateIndex;
			// End of Code Modification - Water Volume Planar Reflections Transition
		}

		switch (state.transitionPhase)
		{
		case eTransitionPhase_Stable:
			if (bWinnerIsCurrent)
			{
				state.planarBlend = 1.0f;
				state.lastStableTime = currTime;
				ResetPendingState(state);
			}
			else
			{
				const bool bCanSwitch = (currTime - state.lastStableTime) >= GetMinimumHoldTime();
				if (!state.hasPendingPlane || !IsSameSelectionOwner(state.pendingPlane, state.pendingCandidateIndex, dominantPlane, selectionDebugInfo.candidateIndex))
				{
					state.pendingPlane = dominantPlane;
					state.pendingCandidateIndex = selectionDebugInfo.candidateIndex;
					state.pendingStartTime = currTime;
					state.hasPendingPlane = true;
				}
				else
				{
					state.pendingCandidateIndex = selectionDebugInfo.candidateIndex;
				}

				if (bCanSwitch &&
				    state.hasPendingPlane &&
				    bWinnerStrongEnough &&
				    (currTime - state.pendingStartTime) >= GetPendingConfirmTime())
				{
					state.transitionPhase = eTransitionPhase_FadingOut;
					state.phaseStartTime = currTime;
					state.planarBlend = 1.0f;
				}
			}
			break;

		case eTransitionPhase_FadingOut:
		{
			const float t = clamp_tpl((currTime - state.phaseStartTime) / max(GetFadeOutTime(), 1e-3f), 0.0f, 1.0f);
			state.planarBlend = 1.0f - t;
			if (t >= 1.0f)
			{
				if (!state.hasPendingPlane)
				{
					ResetVisibilityState(state);
					result.shouldContinue = false;
					return result;
				}

				state.currentPlane = state.pendingPlane;
				state.currentCandidateIndex = state.pendingCandidateIndex;
				state.hasCurrentPlane = true;
				ResetPendingState(state);
				state.transitionPhase = eTransitionPhase_FadingIn;
				state.phaseStartTime = currTime;
				state.planarBlend = 0.0f;
			}
			break;
		}

		case eTransitionPhase_FadingIn:
		{
			const float t = clamp_tpl((currTime - state.phaseStartTime) / max(GetFadeInTime(), 1e-3f), 0.0f, 1.0f);
			state.planarBlend = t;
			if (t >= 1.0f)
			{
				state.transitionPhase = eTransitionPhase_Stable;
				state.lastStableTime = currTime;
				state.planarBlend = 1.0f;
			}
			break;
		}
		}
	}

	result.activePlane = state.currentPlane;
	result.activeCandidateIndex = state.currentCandidateIndex;
	result.pendingCandidateIndex = state.hasPendingPlane ? state.pendingCandidateIndex : -1;
	result.transitionPhase = state.transitionPhase;
	result.planarBlend = state.planarBlend;
	return result;
}
// End of Code Modification - Water Volume Planar Reflections Transition

// Code Modification - Water Volume Planar Reflection Visibility: Missing screen
// samples are debounced before fading the current owner to fallback. This rejects
// transient depth/physics misses without retaining a planar target for occluded water.
STransitionUpdateResult UpdateTransitionStateWithoutVisibleCandidate(
	STransitionState& state,
	const int32 selectionMode,
	const float currTime)
{
	STransitionUpdateResult result = {};
	result.activePlane = state.currentPlane;
	result.activeCandidateIndex = state.currentCandidateIndex;
	result.pendingCandidateIndex = -1;
	result.transitionPhase = state.transitionPhase;
	result.visibilityStatus = eVisibilityStatus_NoProjectedSurface;
	result.planarBlend = state.planarBlend;
	result.shouldContinue = false;

	if (selectionMode <= 0 || !state.hasCurrentPlane)
		return result;

	if (!state.hasVisibilityLoss)
	{
		state.visibilityLossStartTime = currTime;
		state.hasVisibilityLoss = true;
	}

	if ((currTime - state.visibilityLossStartTime) < GetPendingConfirmTime())
	{
		result.visibilityStatus = eVisibilityStatus_PendingConfirmation;
		result.shouldContinue = true;
		return result;
	}

	if (state.transitionPhase != eTransitionPhase_FadingOut || state.hasPendingPlane)
	{
		const float fadeOutTime = max(GetFadeOutTime(), 1e-3f);
		const float currentBlend = clamp_tpl(state.planarBlend, 0.0f, 1.0f);
		state.transitionPhase = eTransitionPhase_FadingOut;
		state.phaseStartTime = currTime - (1.0f - currentBlend) * fadeOutTime;
		ResetPendingState(state);
	}

	const float t = clamp_tpl((currTime - state.phaseStartTime) / max(GetFadeOutTime(), 1e-3f), 0.0f, 1.0f);
	state.planarBlend = 1.0f - t;
	result.transitionPhase = state.transitionPhase;
	result.visibilityStatus = eVisibilityStatus_FadingToFallback;
	result.planarBlend = state.planarBlend;
	result.shouldContinue = t < 1.0f;

	if (!result.shouldContinue)
		ResetVisibilityState(state);

	return result;
}
// End of Code Modification - Water Volume Planar Reflection Visibility
}

