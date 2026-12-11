// Copyright 2014-2021 Crytek GmbH / Crytek Group. All rights reserved.

// -------------------------------------------------------------------------
//  File name:   3dengine.cpp
//  Version:     v1.00
//  Created:     28/5/2001 by Vladimir Kajalin
//  Compilers:   Visual Studio.NET
//  Description: Implementation of I3DEngine interface methods
// -------------------------------------------------------------------------
//  History:
//
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"

#if defined(FEATURE_SVO_GI)

	#include "VoxelSegment.h"
	#include "SceneTree.h"
	#include "SceneTreeManager.h"
	#include <Cry3DEngine/ITimeOfDay.h> // Code Modification - Independent Indirect Lighting

extern CSvoEnv* gSvoEnv;

// Code Modification - RT Scene Ownership: Created on first use and deleted on level unload (Release), so it never outlives
// the renderer the way a function-local static would.
static CSvoBvhScene* s_pRTScene = nullptr;

CryCriticalSection& CSvoManager::GetRTSceneLock()
{
	static CryCriticalSection s_rtSceneLock;
	return s_rtSceneLock;
}

CSvoBvhScene& CSvoManager::GetRTScene()
{
	AUTO_LOCK(GetRTSceneLock());
	if (!s_pRTScene)
		s_pRTScene = new CSvoBvhScene();
	return *s_pRTScene;
}

void CSvoManager::ReleaseRTScene()
{
	AUTO_LOCK(GetRTSceneLock());
	SAFE_DELETE(s_pRTScene); // the destructor resets the scene and waits for its build jobs
}
// End of Code Modification - RT Scene Ownership

void CSvoManager::CheckAllocateGlobalCloud()
{
	CRY_PROFILE_FUNCTION(PROFILE_LOADING_ONLY);
	if (!gSvoEnv && Cry3DEngineBase::GetCVars()->e_svoEnabled)
	{
		float mapSize = (float)Cry3DEngineBase::Get3DEngine()->GetTerrainSize();
		AABB areaBox(Vec3(0, 0, 0), Vec3(mapSize, mapSize, mapSize));
		gSvoEnv = new CSvoEnv(areaBox);
	}
}

char* CSvoManager::GetStatusString(int lineId)
{
	static char szText[256] = "";

	int slotId = 0;

	if (lineId == (slotId++) && (CVoxelSegment::m_addPolygonToSceneCounter || GetCVars()->e_svoEnabled))
	{
		int allSlotsNum = SVO_ATLAS_DIM_BRICKS_XY * SVO_ATLAS_DIM_BRICKS_XY * SVO_ATLAS_DIM_BRICKS_Z;
		cry_sprintf(szText, "SVO: %2d of %dMB x %d, %3d/%3d of %4d = %.1f Async: %2d, Post: %2d, Loaded: %4d, %s%s",
		            CVoxelSegment::m_poolUsageBytes / 1024 / 1024,
		            int(CVoxelSegment::m_voxTexPoolDimXY * CVoxelSegment::m_voxTexPoolDimXY * CVoxelSegment::m_voxTexPoolDimZ / 1024 / 1024) * (gSvoEnv->m_voxTexFormat == eTF_BC3 ? 1 : 4),
		            CVoxelSegment::m_svoDataPoolsCounter,
		            CVoxelSegment::m_addPolygonToSceneCounter, CVoxelSegment::m_poolUsageItems, allSlotsNum,
		            (float)CVoxelSegment::m_poolUsageItems / allSlotsNum,
		            CVoxelSegment::m_streamingTasksInProgress, CVoxelSegment::m_postponedCounter, CVoxelSegment::m_arrLoadedSegments.Count(),
		            CSvoNode::IsStreamingActive() ? "OFV" : "RTV", 
								CVoxelSegment::m_bUpdateBrickRenderDataPostponed ? ", [Pool Overflow]" : "");
		return szText;
	}

	static ICVar* pDisplayInfo = GetConsole()->GetCVar("r_DisplayInfo");
	if (pDisplayInfo->GetIVal() < 2)
	{
		return nullptr;
	}

	if (lineId == (slotId++))
	{
		static int s_texUpdatesInProgressLast = 0;
		s_texUpdatesInProgressLast = max(s_texUpdatesInProgressLast, CVoxelSegment::m_updatesInProgressTex);

		static int s_briUpdatesInProgressLast = 0;
		s_briUpdatesInProgressLast = max(s_briUpdatesInProgressLast, CVoxelSegment::m_updatesInProgressBri);

		cry_sprintf(szText, "Brick updates: %2d / %3d, bs: %d  GPU nodes: %2d / %2d",
		            s_briUpdatesInProgressLast, s_texUpdatesInProgressLast, SVO_VOX_BRICK_MAX_SIZE,
		            gSvoEnv->m_dynNodeCounter, gSvoEnv->m_dynNodeCounter_DYNL);

		float curTime = Cry3DEngineBase::Get3DEngine()->GetCurTimeSec();
		static float s_lastTime = Cry3DEngineBase::Get3DEngine()->GetCurTimeSec();
		if (curTime > s_lastTime + 0.1f)
		{
			if (s_texUpdatesInProgressLast)
				s_texUpdatesInProgressLast -= 4;

			if (s_briUpdatesInProgressLast)
				s_briUpdatesInProgressLast--;

			s_lastTime = curTime;
		}

		return szText;
	}

	if (lineId == (slotId++))
	{
		cry_sprintf(szText, "cpu bricks pool: el = %d of %d, %d MB",
		            gSvoEnv->m_brickSubSetAllocator.GetCount(),
		            gSvoEnv->m_brickSubSetAllocator.GetCapacity(),
		            gSvoEnv->m_brickSubSetAllocator.GetCapacityBytes() / 1024 / 1024);
		return szText;
	}

	if (lineId == (slotId++))
	{
		cry_sprintf(szText, "cpu node pool: el = %d of %d, %d KB",
		            gSvoEnv->m_nodeAllocator.GetCount(),
		            gSvoEnv->m_nodeAllocator.GetCapacity(),
		            gSvoEnv->m_nodeAllocator.GetCapacityBytes() / 1024);
		return szText;
	}

	if (lineId == (slotId++))
	{
		cry_sprintf(szText, "bouncing lights: dynamic: %d, static: %d", gSvoEnv->m_lightsTI_D.Count(), gSvoEnv->m_lightsTI_S.Count());
		return szText;
	}

	if (gSvoEnv->m_pSvoRoot && lineId == (slotId++))
	{
		int trisCount = 0, vertCount = 0, trisBytes = 0, vertBytes = 0, maxVertPerArea = 0, matsCount = 0;
		gSvoEnv->m_pSvoRoot->GetTrisInAreaStats(trisCount, vertCount, trisBytes, vertBytes, maxVertPerArea, matsCount);

		int voxSegAllocatedBytes = 0;
		gSvoEnv->m_pSvoRoot->GetVoxSegMemUsage(voxSegAllocatedBytes);

		cry_sprintf(szText, "VoxSeg: %d MB, Tris/Verts %d / %d K, %d / %d MB, avmax %d K, Mats %d",
		            voxSegAllocatedBytes / 1024 / 1024,
		            trisCount / 1000, vertCount / 1000, trisBytes / 1024 / 1024, vertBytes / 1024 / 1024, maxVertPerArea / 1000, matsCount);
		return szText;
	}

	if (lineId == (slotId++) && gSvoEnv->m_arrRTPoolInds.Count())
	{
		cry_sprintf(szText, "RT pools: tex %.2f, verts %.2f, inds %.2f",
		            (float)gSvoEnv->m_arrRTPoolTexs.Count() / max((float)gSvoEnv->m_arrRTPoolTexs.capacity(), 1.f),
		            (float)gSvoEnv->m_arrRTPoolTris.Count() / max((float)gSvoEnv->m_arrRTPoolTris.capacity(), 1.f),
		            (float)gSvoEnv->m_arrRTPoolInds.Count() / max((float)gSvoEnv->m_arrRTPoolInds.capacity(), 1.f));
		return szText;
	}

	return nullptr;
}

void CSvoManager::Update(const SRenderingPassInfo& passInfo, CCamera& newCam)
{
	if (/*Get3DEngine()->GetRenderFramesSinceLevelStart()>30 && */ passInfo.IsGeneralPass())
	{
		CSvoManager::UpdateSubSystems(passInfo.GetCamera(), newCam);
	}
}

void CSvoManager::UpdateSubSystems(const CCamera& _newCam, CCamera& newCam)
{

}

// Code Modification - SVOGI Screen Trace Exclusion: While the screen space depth trace of the voxel cones is above 0,
// the screen space reflections are switched off, and they get their previous value back when the trace returns to 0.
// The console variable itself is changed, so the console and the editor show what is really in effect.
static int s_valueBeforeScreenTrace = 0;
static bool s_screenTraceSuppressesSsr = false;

// Code Modification - Independent Indirect Lighting: Read the requested value before migrating a suppressed level.
int CSvoManager::GetRequestedScreenSpaceReflections()
{
	if (s_screenTraceSuppressesSsr)
		return s_valueBeforeScreenTrace;
	const ICVar* pSsr = gEnv->pConsole ? gEnv->pConsole->GetCVar("r_SSReflections") : nullptr;
	return pSsr ? pSsr->GetIVal() : 0;
}

void CSvoManager::SetRequestedScreenSpaceReflections(int value)
{
	if (s_screenTraceSuppressesSsr)
		s_valueBeforeScreenTrace = value;
	else if (ICVar* pSsr = gEnv->pConsole ? gEnv->pConsole->GetCVar("r_SSReflections") : nullptr)
		pSsr->Set(value);
}
// End of Code Modification - Independent Indirect Lighting

static void UpdateScreenTraceExclusion()
{
	static ICVar* s_pSSReflections = gEnv->pConsole ? gEnv->pConsole->GetCVar("r_SSReflections") : nullptr;

	if (!s_pSSReflections)
		return;

	const CVars* pCVars = Cry3DEngineBase::GetCVars();
	// Code Modification - Independent Indirect Lighting: Keep SSR during history warmup on independently configured levels.
	bool bDepthTraceRunning = false;
	if (pCVars->e_svoTI_SSDepthTraceDisablesSSReflections > 0 && pCVars->e_svoTI_SSDepthTrace > 0.0f
		&& pCVars->e_svoTI_Active > 0 && pCVars->e_svoTI_Apply > 0)
	{
		if (pCVars->e_svoTI_ReflectionMethod < 0 || pCVars->e_svoTI_LegacyReflectionComposition)
		{
			bDepthTraceRunning = pCVars->e_svoTI_IntegrationMode >= 2;
		}
		else if (pCVars->e_svoRender && gEnv->pRenderer)
		{
			if (const auto* pRenderer = gEnv->pRenderer->GetISvoRenderer())
			{
				const auto status = pRenderer->GetReflectionStatus();
				bDepthTraceRunning = status.method == pCVars->e_svoTI_ReflectionMethod
					&& status.diffuseMode == pCVars->e_svoTI_IntegrationMode
					&& status.depthTrace == ISvoRenderer::EDepthTraceState::Active;
			}
		}
	}
	// End of Code Modification - Independent Indirect Lighting

	if (bDepthTraceRunning)
	{
		if (!s_screenTraceSuppressesSsr)
		{
			// Remember what the reflections were set to at the moment the trace came on; that is what gets restored.
			s_valueBeforeScreenTrace = s_pSSReflections->GetIVal();
			s_screenTraceSuppressesSsr = true;
		}
		// Checked every frame: setting the reflections back on by hand does not stick while the trace runs.
		if (s_pSSReflections->GetIVal() != 0)
			s_pSSReflections->Set(0);
	}
	else if (s_screenTraceSuppressesSsr)
	{
		// Code Modification - Single Screen Space Reflection: Give back the old value only while SSR is still off; a value
		// set in the meantime is the newer choice.
		if (s_pSSReflections->GetIVal() == 0)
			s_pSSReflections->Set(s_valueBeforeScreenTrace);
		// End of Code Modification - Single Screen Space Reflection
		s_screenTraceSuppressesSsr = false;
	}
}
// End of Code Modification - SVOGI Screen Trace Exclusion

void CSvoManager::OnFrameStart(const SRenderingPassInfo& passInfo)
{
	// Code Modification - SVOGI Screen Trace Exclusion: Runs once per frame on the main thread, whether or not voxel
	// GI is active, so the reflections also come back when GI is switched off.
	UpdateScreenTraceExclusion();
	// End of Code Modification - SVOGI Screen Trace Exclusion

	// Code Modification - GI Selector: The renderer flags derived from the GI choice are normally refreshed only on level load and
	// Time of Day edits. Refresh them when a session selector changes, so switching GI from the console takes effect at once.
	static uint32 s_appliedSelection = GetSessionGISelection();
	const uint32 selection = GetSessionGISelection();
	if (selection != s_appliedSelection)
	{
		s_appliedSelection = selection;
		Get3DEngine()->UpdateTISettings();
	}
	// End of Code Modification - GI Selector

	CVoxelSegment::m_currPassMainFrameID = passInfo.GetMainFrameID();
	//	if(GetCVars()->e_rsMode != RS_RENDERFARM)
	CVoxelSegment::SetVoxCamera(passInfo.GetCamera());

	CVoxelSegment::m_pCurrPassInfo = (SRenderingPassInfo*)&passInfo;
}

void CSvoManager::OnFrameComplete()
{
	//	if(gSSRSystem)
	//	gSSRSystem->OnFrameComplete();
	CVoxelSegment::m_pCurrPassInfo = 0;
}

void CSvoManager::Release()
{
	SAFE_DELETE(gSvoEnv);
	ReleaseRTScene(); // Code Modification - RT Scene Ownership: level unload drops the triangle scene, as deleting the environment did
}

// Code Modification - BVH Offscreen Cloth: Carry the main view to BVH character gathering.
// Code Modification - BVH Deferred Finish: Called by the main thread after it submitted the frame's render jobs.
void CSvoManager::FinishBvhUpdate()
{
	// Code Modification - RT Scene Ownership: The scene has its own lock and exists without a voxel environment.
	AUTO_LOCK(GetRTSceneLock());
	if (s_pRTScene)
		s_pRTScene->FinishUpdate();
	// End of Code Modification - RT Scene Ownership
}
// End of Code Modification - BVH Deferred Finish

void CSvoManager::Render(bool bSyncUpdate, const SRenderingPassInfo* pPassInfo)
{
	CRY_PROFILE_FUNCTION(PROFILE_LOADING_ONLY);
	MEMSTAT_CONTEXT(EMemStatContextType::Other, "CSvoManager::Render");

	// Code Modification - GI Off Mode: GI off with Default reflections acts like the level's Total Illumination Active checkbox being
	// cleared (e_svoTI_Apply 0), and goes further than that toggle: the subsystem does no voxelization, streaming, light collection or
	// scene building at all. A level started this way never allocates anything. After a GI mode ran, the triangle scene and the probe
	// snapshot are dropped (the renderer then releases its producers and the GPU scene); an already built voxel tree is kept frozen, so
	// switching back to SVOGI resumes at once instead of voxelizing the level again.
	// Code Modification - GI Selector Renumber: The cleared Active checkbox itself now selects this Off (with r_GI -1), as r_GI 0 does.
	// End of Code Modification - GI Selector Renumber
	// Code Modification - RTAO: The ray traced ambient occlusion still needs the triangle scene of the probe-only path below.
	if (IsDiffuseGIOff() && !GetCVars()->e_svoTI_Apply && !bSyncUpdate && !CVoxelSegment::m_bExportMode && !CSvoEnv::IsRayTracedAORequested() && !CSvoEnv::IsRayTracedSunShadowRequested() /* Code Modification - RT Sun Shadows */)
	// End of Code Modification - RTAO
	{
		if (gSvoEnv)
		{
			AUTO_LOCK(gSvoEnv->m_csLockTree);
			gSvoEnv->m_probeGILights = nullptr;
		}
		// Code Modification - RT Scene Ownership: The scene is no longer part of the environment.
		{
			AUTO_LOCK(GetRTSceneLock());
			if (s_pRTScene && s_pRTScene->GetGeometry())
				s_pRTScene->Reset();
		}
		// End of Code Modification - RT Scene Ownership
		return;
	}
	// End of Code Modification - GI Off Mode

	if (GetCVars()->e_svoTI_Apply && (!m_bLevelLoadingInProgress || gEnv->IsEditor()) && !GetCVars()->e_svoTI_Active)
	{
		GetCVars()->e_svoTI_Active = 1;
		GetCVars()->e_svoLoadTree = 1;
		GetCVars()->e_svoRender = 1;

		if (GetCVars()->e_svoTI_Troposphere_Active)
		{
			GetCVars()->e_Clouds = 0;
			if (ICVar* pV = gEnv->pConsole->GetCVar("r_UseAlphaBlend"))
				pV->Set(0);
		}
	}

    // Code Modification - Probe GI: Only an explicitly selected voxel reflection method needs the voxel tree.
    // Code Modification - GI Off Mode: Ray traced reflections with GI off use the same triangle-only path, without the probe host.
    // Code Modification - GI Off Voxel Fallback: With GI Off, ray traced reflections with r_RT_Reflections_VoxelFallback above 0
    // keep the voxel tree too, so the voxel reflection fills in where the trace fades out with distance.
    const auto reflectionMethod = ITimeOfDay::ResolveReflectionMethod(GetCVars()->e_svoTI_ReflectionMethod, GetCVars()->e_svoTI_IntegrationMode);
    const bool giOffVoxelFallback = IsDiffuseGIOff() && !CSvoEnv::IsProbeGIRequested()
        && reflectionMethod == ITimeOfDay::EReflectionMethod::RayTracing && GetCVars()->e_svoTI_BVH_VoxelFallback > 0.0f;
    const bool probeOnly = !bSyncUpdate && !CVoxelSegment::m_bExportMode && (CSvoEnv::IsProbeGIRequested() || IsDiffuseGIOff())
    // End of Code Modification - GI Off Mode
        && reflectionMethod != ITimeOfDay::EReflectionMethod::Voxel && !giOffVoxelFallback;
    // End of Code Modification - GI Off Voxel Fallback
    if (probeOnly && GetCVars()->e_svoRender)
    {
        GetCVars()->e_svoEnabled = 1;
        CheckAllocateGlobalCloud();
        if (gSvoEnv)
        {
            gSvoEnv->m_probeOnlyMode = true;
            gSvoEnv->m_svoFreezeTime = -1;
            // Code Modification - GI Mode Switch Async Voxelization: Probe-only frames never ran the first-frame synchronous update,
            // so the flag survived until the first SVOGI frame after a mode switch and froze the main thread there.
            if (GetCVars()->e_svoTI_AsyncModeSwitchVoxelization && !m_bLevelLoadingInProgress)
                gSvoEnv->m_bFirst_SvoFreezeTime = false;
            // End of Code Modification - GI Mode Switch Async Voxelization
            gSvoEnv->Render(pPassInfo);
        }
        return;
    }
    if (gSvoEnv && gSvoEnv->m_probeOnlyMode)
        gSvoEnv->m_probeOnlyMode = false;
    // End of Code Modification - Probe GI

	// Code Modification - Independent Indirect Lighting: Recreate the tree only when the brick layout or its source changes.
	const bool specularOnlyRadiance = CVoxelSegment::IsSpecularOnlyRadianceRequested();
	const bool layoutChanged = gSvoEnv && GetCVars()->e_svoTI_Active && !CVoxelSegment::m_bExportMode
		&& (gSvoEnv->m_specularOnlyRadiance != specularOnlyRadiance
			|| gSvoEnv->m_voxelSubSetsNum != CVoxelSegment::GetRequestedSubSetsNum(specularOnlyRadiance));
	if (GetCVars()->e_svoLoadTree || layoutChanged)
	{
		CRY_PROFILE_SECTION(PROFILE_LOADING_ONLY, "SVO Load Tree");
		const int apply = GetCVars()->e_svoTI_Apply;
		const int active = GetCVars()->e_svoTI_Active;
		// Code Modification - GI Mode Switch Async Voxelization: A rebuild that replaces an existing environment during play is a GI
		// mode switch. The first tree of a level is also built after the loading flag clears, but with no environment yet; it keeps
		// the original synchronous fill.
		const bool runtimeRebuild = gSvoEnv && !m_bLevelLoadingInProgress && !bSyncUpdate;
		// End of Code Modification - GI Mode Switch Async Voxelization
		// Code Modification - GI Mode Switch Render Thread Sync: The pending tree load after a probe GI session deleted the voxel
		// environment without waiting for the render thread, which may still read it (GetSvoStaticTextures locks a member of the
		// object being deleted) or see the CVars its destructor clears. Every rebuild during play waits, as a layout change did.
		if ((layoutChanged || runtimeRebuild) && gEnv->pRenderer)
			gEnv->pRenderer->FlushRTCommands(true, true, true);
		// End of Code Modification - GI Mode Switch Render Thread Sync
		// Code Modification - Independent Indirect Lighting: A specular-only layout change must not discard Basic diffuse opacity.
		CSvoEnv::SBasicDiffuseFallback diffuseFallback;
		if (layoutChanged && !GetCVars()->e_svoLoadTree && !bSyncUpdate && gEnv->pRenderer
		    && GetCVars()->e_svoTI_IntegrationMode == 0
		    && gSvoEnv->m_specularOnlyRadiance != specularOnlyRadiance
		    && (gSvoEnv->m_specularOnlyRadiance || gSvoEnv->m_voxelSubSetsNum == 1))
		{
			if (gSvoEnv->m_streamingStartTime < 0 && gSvoEnv->m_svoFreezeTime < 0)
			{
				diffuseFallback.pTree = gEnv->pRenderer->EF_GetTextureByID(gSvoEnv->m_texNodePoolId);
				diffuseFallback.pOpacity = gEnv->pRenderer->EF_GetTextureByID(gSvoEnv->m_texOpasPoolId);
				diffuseFallback.originAndSize = gSvoEnv->m_vSvoOriginAndSize;
			}
			else
			{
				diffuseFallback = std::move(gSvoEnv->m_basicDiffuseFallback);
			}
		}
		// End of Code Modification - Independent Indirect Lighting
		SAFE_DELETE(gSvoEnv);
		// Code Modification - RT Scene Ownership: With r_RT_KeepSceneOnGISwitch 0 the rebuild drops the triangle scene too, the
		// original behavior, kept for comparison.
		if (!GetCVars()->r_RT_KeepSceneOnGISwitch)
			ReleaseRTScene(); // a fresh object, as before: Reset keeps the terrain tiles and gather caches
		// End of Code Modification - RT Scene Ownership

		GetCVars()->e_svoTI_Active = active;
		GetCVars()->e_svoTI_Apply = apply;
		GetCVars()->e_svoEnabled = 1;

		float mapSize = (float)Cry3DEngineBase::Get3DEngine()->GetTerrainSize();
		AABB areaBox(Vec3(0, 0, 0), Vec3(mapSize, mapSize, mapSize));
		gSvoEnv = new CSvoEnv(areaBox);
		gSvoEnv->ReconstructTree(0 /*m_pGamePlayArea && (m_pGamePlayArea->GetPoints().Count()>0)*/);
		gSvoEnv->m_basicDiffuseFallback = std::move(diffuseFallback); // Code Modification - Independent Indirect Lighting
		if (layoutChanged && !bSyncUpdate)
			gSvoEnv->m_bFirst_SvoFreezeTime = false;
		// Code Modification - GI Mode Switch Async Voxelization: Stream the rebuilt tree in the background, with the start-up
		// streaming budget: the first completed stream lowers it to 4 requests per frame and nothing raised it again, so a
		// rebuild later in the session took far longer than the first one.
		if (runtimeRebuild && GetCVars()->e_svoTI_AsyncModeSwitchVoxelization)
		{
			gSvoEnv->m_bFirst_SvoFreezeTime = false;
			for (const char* szName : { "e_svoMaxStreamRequests", "e_svoMaxBrickUpdates" })
			{
				ICVar* const pVar = gEnv->pConsole->GetCVar(szName);
				if (pVar && pVar->GetIVal() == 4 && pVar->GetDefaultValue())
					pVar->Set(pVar->GetDefaultValue());
			}
		}
		// End of Code Modification - GI Mode Switch Async Voxelization

		GetCVars()->e_svoLoadTree = 0;
	}
	// End of Code Modification - Independent Indirect Lighting

	if (GetCVars()->e_svoEnabled && GetCVars()->e_svoRender)
	{
		CRY_PROFILE_SECTION(PROFILE_LOADING_ONLY, "SVO Render");

		CheckAllocateGlobalCloud();

		if (gSvoEnv && !CVoxelSegment::m_bExportMode)
		{
			if (bSyncUpdate)
				gSvoEnv->m_svoFreezeTime = gEnv->pTimer->GetAsyncCurTime();

			if (gSvoEnv->m_bFirst_SvoFreezeTime)
				gSvoEnv->m_svoFreezeTime = gEnv->pTimer->GetAsyncCurTime();
			gSvoEnv->m_bFirst_SvoFreezeTime = false;

			if (gSvoEnv->m_svoFreezeTime > 0)
			{
				// perform synchronous SVO update, usually happens in first frames after level loading
				while (gSvoEnv->m_svoFreezeTime > 0)
				{
					gSvoEnv->Render();
					gEnv->pSystem->GetStreamEngine()->Update();

					if ((gEnv->pTimer->GetAsyncCurTime() - gSvoEnv->m_svoFreezeTime) > GetCVars()->e_svoTI_MaxSyncUpdateTime)
					{
						// prevent possible freeze in case of SVO pool overflow
						break;
					}

					CrySleep(5);
				}

				gSvoEnv->m_svoFreezeTime = -1;
			}
			else
			{
				// Code Modification - BVH Offscreen Cloth: Schedule at most once per frame, outside the loading update loop.
				gSvoEnv->Render(pPassInfo);
			}
		}
	}
}

void CSvoManager::OnDisplayInfo(float& textPosX, float& textPosY, float& textStepY, float textScale)
{
	// Code Modification - Display Info Lighting Status: Probe GI, Surfel GI, Split Radiance Cascades and the ray traced reflections of
	// GI Off run the subsystem in its triangle-only mode (e_svoEnabled 1, no voxel atlas), so the voxel pool and brick lines described
	// memory that was not in use. They are shown only while voxels are built.
	if (GetCVars()->e_svoEnabled && gSvoEnv && !gSvoEnv->m_probeOnlyMode)
	// End of Code Modification - Display Info Lighting Status
	{
		int lineId = 0;
		while (char* szStatus = CSvoManager::GetStatusString(lineId))
		{
			Get3DEngine()->DrawTextRightAligned(textPosX, textPosY += textStepY, textScale, ColorF(0.5f, 1.0f, 1.0f), szStatus);
			lineId++;
		}
	}
}

bool CSvoManager::GetSvoStaticTextures(I3DEngine::SSvoStaticTexInfo& svoInfo, PodArray<I3DEngine::SLightTI>* pLightsTI_S, PodArray<I3DEngine::SLightTI>* pLightsTI_D)
{
	if (gSvoEnv)
		return gSvoEnv->GetSvoStaticTextures(svoInfo, pLightsTI_S, pLightsTI_D);
	// Code Modification - Independent Indirect Lighting: A level unload ends the temporary opacity handoff.
	svoInfo.pBasicDiffuseTree = nullptr;
	svoInfo.pBasicDiffuseOpacity = nullptr;
	// End of Code Modification - Independent Indirect Lighting
	return false;
}

void CSvoManager::GetSvoBricksForUpdate(PodArray<I3DEngine::SSvoNodeInfo>& arrNodeInfo, float nodeSize, PodArray<SVF_P3F_C4B_T2F>* pVertsOut)
{
	if (gSvoEnv)
		gSvoEnv->GetSvoBricksForUpdate(arrNodeInfo, nodeSize, pVertsOut);
}

int CSvoManager::ExportSvo(ICryArchive* pArchive)
{
	if (GetCVars()->e_StreamCgf)
	{
		assert(!"e_StreamCgf must be 0 for successful SVO export");
		PrintMessage("SVO export error: e_StreamCgf must be 0 for successful SVO export");
		return 0;
	}

	CVoxelSegment::m_bExportMode = true;
	CVoxelSegment::m_exportVisitedAreasCounter = 0;
	CVoxelSegment::m_exportVisitedNodesCounter = 0;
	CVoxelSegment::m_bExportAbortRequested = false;

	if (!gSvoEnv)
	{
		CSvoManager::Render(false);
	}

	int result = 0;

	if (gSvoEnv)
	{
		result = gSvoEnv->ExportSvo(pArchive);
	}

	CVoxelSegment::m_bExportMode = false;

	return result;
}

void CSvoManager::RegisterMovement(const AABB& objBox)
{
	if (gSvoEnv && gSvoEnv->m_pSvoRoot)
		gSvoEnv->m_pSvoRoot->RegisterMovement(objBox);
}

#endif
