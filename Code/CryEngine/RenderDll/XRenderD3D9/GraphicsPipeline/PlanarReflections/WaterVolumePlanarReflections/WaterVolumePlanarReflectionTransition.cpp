// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionTransition.h"

#include "../../../../Common/RendererCVars.h"

namespace WaterVolumePlanarReflections
{
float GetFadeOutTime()
{
	return max(0.0f, CRenderer::CV_r_watervolumeplanarreflection_fade_out_time);
}

float GetFadeInTime()
{
	return max(0.0f, CRenderer::CV_r_watervolumeplanarreflection_fade_in_time);
}

float GetPendingConfirmTime()
{
	return max(0.0f, CRenderer::CV_r_watervolumeplanarreflection_pending_confirm_time);
}

float GetMinimumHoldTime()
{
	return max(0.0f, CRenderer::CV_r_watervolumeplanarreflection_minimum_hold_time);
}

float GetWinnerMargin()
{
	return max(0.0f, CRenderer::CV_r_watervolumeplanarreflection_winner_margin);
}
}

