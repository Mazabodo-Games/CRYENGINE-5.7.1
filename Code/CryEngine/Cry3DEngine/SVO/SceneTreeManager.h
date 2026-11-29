// Copyright 2014-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#if defined(FEATURE_SVO_GI)

class CSvoBvhScene; // Code Modification - RT Scene Ownership

class CSvoManager : public Cry3DEngineBase
{
public:
	// Code Modification - RT Scene Ownership: The triangle scene feeds reflections, probe GI hits, RTAO and water. It lived inside
	// the voxel environment, so every voxel tree rebuild (a GI mode switch) destroyed it and the renderer uploaded the whole scene
	// and rebuilt every BLAS again. It now lives here and is dropped only on level unload or when no consumer requests it.
	// The lock guards Update, FinishUpdate, Reset and the snapshot handed to the renderer; taken after CSvoEnv::m_csLockTree.
	static CSvoBvhScene&       GetRTScene();
	static CryCriticalSection& GetRTSceneLock();
	static void                ReleaseRTScene();
	// End of Code Modification - RT Scene Ownership
	static void  Update(const SRenderingPassInfo& passInfo, CCamera& newCam);
	static void  UpdateSubSystems(const CCamera& _newCam, CCamera& newCam);
	static void  OnFrameStart(const SRenderingPassInfo& passInfo);
	static int   GetRequestedScreenSpaceReflections(); // Code Modification - Independent Indirect Lighting: Preserve the SSR value hidden by live suppression.
	static void  SetRequestedScreenSpaceReflections(int value); // Code Modification - Independent Indirect Lighting
	static void  OnFrameComplete();
	// Code Modification - BVH Offscreen Cloth: Export does not submit animation jobs.
	static void  Render(bool bSyncUpdate, const SRenderingPassInfo* pPassInfo = nullptr);
	static void  FinishBvhUpdate(); // Code Modification - BVH Deferred Finish: second half of the reflection scene update
	static char* GetStatusString(int nLine);
	static void  OnDisplayInfo(float& textPosX, float& textPosY, float& textStepY, float textScale);
	static bool  GetSvoStaticTextures(I3DEngine::SSvoStaticTexInfo& svoInfo, PodArray<I3DEngine::SLightTI>* pLightsTI_S, PodArray<I3DEngine::SLightTI>* pLightsTI_D);
	static void  GetSvoBricksForUpdate(PodArray<I3DEngine::SSvoNodeInfo>& arrNodeInfo, float nodeSize, PodArray<SVF_P3F_C4B_T2F>* pVertsOut);
	static int   ExportSvo(ICryArchive* pArchive);
	static void  RegisterMovement(const AABB& objBox);
	static void  CheckAllocateGlobalCloud();
	static void  Release();
	// Code Modification - GI Selector: Session selection of the diffuse GI, the Probe GI method and the reflections, layered over the
	// level's saved choices. Declared here so the Time of Day panel can follow the effective choice without the scene tree headers.
	static int                        ResolveDiffuseMode(const ITimeOfDay::SLevelIndirectLighting* pLevelLighting);
	static ITimeOfDay::EProbeGIMethod ResolveProbeMethod(const ITimeOfDay::SLevelIndirectLighting* pLevelLighting);
	static int                        ResolveReflectionMethod(const ITimeOfDay::SLevelIndirectLighting* pLevelLighting);
	static bool                       HasSessionDiffuseMode();
	static uint32                     GetSessionGISelection();
	// End of Code Modification - GI Selector
	// Code Modification - GI Off Mode: GI Off turns the diffuse GI off; the reflections keep their own selection.
	static bool                          IsDiffuseGIOff();
	static ITimeOfDay::EReflectionMethod ResolveOffModeReflections(const ITimeOfDay::SLevelIndirectLighting* pLevelLighting);
	// End of Code Modification - GI Off Mode
	// Code Modification - GI Reflections Off: Reflections Off removes every GI contribution to specular, with any diffuse GI.
	static bool          AreGIReflectionsOff();
	// End of Code Modification - GI Reflections Off
	// Code Modification - GI Selector Renumber: The console numbers start with Off (r_GI 0, r_GI_Reflections 0) and differ from the
	// saved enums, which keep their values. These functions are the only place that maps one to the other. The level's own Off states
	// are its Total Illumination Active checkbox and its Reflections Off value; the console value -1 defers to them.
	static int                           ConsoleToDiffuseMode(int consoleValue);
	static int                           ConsoleToReflectionMethod(int consoleValue);
	static bool                          IsLevelGIActive();
	static int                           ResolveDiffuseModeForActive(const ITimeOfDay::SLevelIndirectLighting* pLevelLighting, bool levelActive);
	static bool                          AreGIReflectionsOff(const ITimeOfDay::SLevelIndirectLighting* pLevelLighting);
	// End of Code Modification - GI Selector Renumber
};

#endif
