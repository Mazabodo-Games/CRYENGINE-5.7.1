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
};

#endif
