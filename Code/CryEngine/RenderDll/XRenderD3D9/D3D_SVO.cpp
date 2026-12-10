// Copyright 2014-2021 Crytek GmbH / Crytek Group. All rights reserved.

/*=============================================================================

   Revision history:
* Created by Vladimir Kajalin

   =============================================================================*/

#include "StdAfx.h"

#if defined(FEATURE_SVO_GI)

	#include <Cry3DEngine/I3DEngine.h>
	#include "D3DPostProcess.h"
	#include "D3D_SVO.h"
	#include "Common/RenderView.h"
	#include "GraphicsPipeline/TiledLightVolumes.h"
	#include "GraphicsPipeline/ShadowMap.h"

_smart_ptr<CTexture> CSvoRenderer::s_pRsmColorMap;
_smart_ptr<CTexture> CSvoRenderer::s_pRsmNormlMap;
_smart_ptr<CTexture> CSvoRenderer::s_pRsmPoolCol;
_smart_ptr<CTexture> CSvoRenderer::s_pRsmPoolNor;

CSvoRenderer* CSvoRenderer::s_pInstance = 0;

SSvoPrimitivePasses::SSvoPrimitivePasses(CGraphicsPipeline* pGraphicsPipeline)
	: m_tsDiff(pGraphicsPipeline)
	, m_tsSpec(pGraphicsPipeline)
#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)
	, m_passProbeGIPrepare(pGraphicsPipeline)
	, m_passProbeGICompose(pGraphicsPipeline)
#endif
	, m_passClearBricks(pGraphicsPipeline)
	, m_passInjectDynamicLights(pGraphicsPipeline)
	, m_passInjectStaticLights(pGraphicsPipeline)
	, m_passInjectAirOpacity(pGraphicsPipeline)
	, m_passPropagateLighting_1to2(pGraphicsPipeline)
	, m_passPropagateLighting_2to3(pGraphicsPipeline)
	, m_passTroposphere(pGraphicsPipeline)
	// Code Modification - SVOGI Triangle Reflections Passes
	, m_passBvhTrace(pGraphicsPipeline)
	, m_passBvhCompose(pGraphicsPipeline)
	, m_passScreenDepthSpecular(pGraphicsPipeline) // Code Modification - Independent Indirect Lighting
	// Code Modification - BVH Reflection Denoiser: Run reconstruction independently of composition.
	, m_passBvhReconstruct(pGraphicsPipeline)
	, m_passBvhTemporal(pGraphicsPipeline)
	// Code Modification - BVH Rough Reflection Blur: Both passes use the owning view's graphics pipeline.
	, m_passBvhRoughBlur{ { pGraphicsPipeline }, { pGraphicsPipeline } }
	, m_passGlossyBlur{ { pGraphicsPipeline, pGraphicsPipeline, pGraphicsPipeline, pGraphicsPipeline },
	                    { pGraphicsPipeline, pGraphicsPipeline, pGraphicsPipeline, pGraphicsPipeline } } // Code Modification - RT Reflection Glossy Blur
	, m_passBvhRayGen(pGraphicsPipeline)
	, m_passBvhShadeHardware(pGraphicsPipeline)
	, m_passBvhTraceRays(pGraphicsPipeline) // Code Modification - BVH Split Trace
	, m_passBvhAppendNodes(pGraphicsPipeline)
	, m_passBvhAppendTriangles(pGraphicsPipeline)
	, m_passBvhAppendAttributes(pGraphicsPipeline)
	, m_passBvhAtlasBlit(pGraphicsPipeline)
	, m_passBvhAtlasMips(pGraphicsPipeline)
	// End of Code Modification - SVOGI Triangle Reflections Passes
	// Code Modification - RT Reflections NRD Denoiser
	, m_passBvhNrdPrepare(pGraphicsPipeline)
	, m_passBvhNrdResolve(pGraphicsPipeline)
	, m_passBvhNrdConfidence(pGraphicsPipeline) // Code Modification - RT Reflection NRD Moving Hit History
	// End of Code Modification - RT Reflections NRD Denoiser
	, m_passBvhRRHitDistance(pGraphicsPipeline) // Code Modification - RT Reflections Ray Reconstruction
	, currentKey(pGraphicsPipeline->GetKey())
{
}

CSvoRenderer::CSvoRenderer()
{
	//	InitCVarValues();

	ZeroStruct(m_texInfo.arrAnalyticalOccluders);

	m_pNoiseTex = CTexture::ForNamePtr("%ENGINE%/EngineAssets/Textures/noise.dds", FT_DONT_STREAM, eTF_Unknown);

	m_pShader = CShaderMan::s_ShaderSVOGI;

	ZeroStruct(m_mGpuVoxViewProj);
	ZeroStruct(m_wsOffset);
	ZeroStruct(m_tcOffset);
	ZeroStruct(m_arrNodesForUpdate);
	ZeroStruct(m_nCurPropagationPassID);

	// Code Modification - RT Reflections Ray Reconstruction: The instance can be recreated; the CVar is registered once.
	if (gEnv->pConsole && !gEnv->pConsole->GetCVar("r_RT_Reflections_RRGuides"))
	{
		REGISTER_CVAR2("r_RT_Reflections_RRGuides", &s_rtReflectionsRRGuides, 1, VF_NULL,
		               "With DLSS Ray Reconstruction (r_DLSS_RR 1),\n"
		               "the ray traced reflections publish their guides.\n"
		               "1 = hit distance of the reflection trace with the G-buffer albedo\n"
		               "    and normal + roughness (default)\n"
		               "0 = Ray Reconstruction uses its G-buffer fallback\n"
		               "    without hit distance (for comparison).\n"
		               "In both cases the reflections skip their own denoiser\n"
		               "while Ray Reconstruction runs.");
	}
	// End of Code Modification - RT Reflections Ray Reconstruction
	// Code Modification - RT Reflections Shader Prewarm: Registered once, like the guides switch above.
	if (gEnv->pConsole && !gEnv->pConsole->GetCVar("r_RT_Reflections_ShaderPrewarm"))
	{
		REGISTER_CVAR2("r_RT_Reflections_ShaderPrewarm", &s_rtReflectionsShaderPrewarm, 1, VF_NULL,
		               "1 = once the triangle scene is ready, the shaders of every\n"
		               "    r_RT_Reflections_Denoiser mode are requested from the\n"
		               "    asynchronous shader compiler, two per frame,\n"
		               "    so a later switch does not wait for a compile (default).\n"
		               "    A permutation still missing at a switch\n"
		               "    (denoiser, r_GI, r_GI_Reflections) compiles in the background\n"
		               "    while that frame uses the fallback reflection,\n"
		               "    never synchronously.\n"
		               "0 = reflection shaders compile when a setting first needs them\n"
		               "    (original behaviour).");
	}
	// End of Code Modification - RT Reflections Shader Prewarm
}

CSvoRenderer* CSvoRenderer::GetInstance(bool bCheckAlloce)
{
	if (!s_pInstance && bCheckAlloce)
		s_pInstance = new CSvoRenderer();

	return s_pInstance;
}

void CSvoRenderer::Release()
{
	SAFE_DELETE(s_pInstance);

	s_pRsmColorMap.reset();
	s_pRsmNormlMap.reset();
	s_pRsmPoolCol.reset();
	s_pRsmPoolNor.reset();
}

void CSvoRenderer::SetEditingHelper(const Sphere& sp)
{
	m_texInfo.helperInfo = sp;
}

void CSvoRenderer::UpdateCompute(CRenderView* pRenderView)
{
	FUNCTION_PROFILER_RENDERER();

	InitCVarValues();

	if (!e_svoEnabled)
		return;

	if (!e_svoRender)
		return;

	static int nTI_Compute_FrameId = -1;
	if (nTI_Compute_FrameId == gRenDev->GetRenderFrameID())
		return;
	nTI_Compute_FrameId = gRenDev->GetRenderFrameID();

	// Code Modification - BVH CPU Profiling: Render thread spikes inside UpdateCompute are told apart by these sections.
	{
		CRY_PROFILE_SECTION(PROFILE_RENDERER, "CSvoRenderer::GetSvoStaticTextures");
		if (!gEnv->p3DEngine->GetSvoStaticTextures(m_texInfo, &m_arrLightsStatic, &m_arrLightsDynamic))
			return;
	}

	// Code Modification - SVOGI Triangle Reflections GPU Scene
	{
		CRY_PROFILE_SECTION(PROFILE_RENDERER, "CSvoRenderer::UpdateBvhGpuScene");
		UpdateBvhGpuScene();
	}
	// End of Code Modification - SVOGI Triangle Reflections GPU Scene
	// End of Code Modification - BVH CPU Profiling

	m_pRenderView = pRenderView;

	m_arrNodesForUpdateIncr.Clear();
	m_arrNodesForUpdateNear.Clear();

	#ifdef FEATURE_SVO_GI_ALLOW_HQ

	if (GetIntegratioMode())
	{
		gEnv->p3DEngine->GetSvoBricksForUpdate(m_arrNodeInfo, (float)0, &m_arrVerts);

		for (int n = 0; n < m_arrNodeInfo.Count(); n++)
		{
			m_arrNodesForUpdateIncr.Add(m_arrNodeInfo[n]);
		}

		m_arrNodeInfo.Clear();

		if (e_svoTI_DynLights)
		{
			gEnv->p3DEngine->GetSvoBricksForUpdate(m_arrNodeInfo, e_svoMinNodeSize, 0);

			for (int n = 0; n < m_arrNodeInfo.Count(); n++)
			{
				m_arrNodesForUpdateNear.Add(m_arrNodeInfo[n]);
			}
		}
	}

	{
		// get UAV access
		vp_RGB0.Init(m_texInfo.pTexRgb0);
		vp_RGB1.Init(m_texInfo.pTexRgb1);
		vp_DYNL.Init(m_texInfo.pTexDynl);
		vp_RGB2.Init(m_texInfo.pTexRgb2);
		vp_RGB3.Init(m_texInfo.pTexRgb3);
		vp_RGB4.Init(m_texInfo.pTexRgb4);
		vp_NORM.Init(m_texInfo.pTexNorm);
		vp_ALDI.Init(m_texInfo.pTexAldi);
		vp_OPAC.Init(m_texInfo.pTexOpac);
	}

	if ((!(e_svoTI_Active && e_svoTI_Apply) && !e_svoDVR) || !m_texInfo.bSvoReady || !GetIntegratioMode())
		return;

	// force sync shaders compiling
	int nPrevAsync = CRenderer::CV_r_shadersasynccompiling;
	CRenderer::CV_r_shadersasynccompiling = 0;

	// clear pass
	{
		PROFILE_LABEL_SCOPE("TI_INJECT_CLEAR");

		for (int nNodesForUpdateStartIndex = 0; nNodesForUpdateStartIndex < m_arrNodesForUpdateIncr.Count();)
			ExecuteComputeShader("ComputeClearBricks", m_pPasses->m_passClearBricks, &nNodesForUpdateStartIndex, 0, m_arrNodesForUpdateIncr);
	}

	// voxelize dynamic meshes
	{
		//		PROFILE_LABEL_SCOPE( "TI_VOXELIZE" );

		//gcpRendD3D->SVO_VoxelizeMeshes(0, 0);
	}

	if (e_svoTI_Troposphere_Active && (e_svoTI_Troposphere_CloudGen_Freq || e_svoTI_Troposphere_Layer0_Dens || e_svoTI_Troposphere_Layer1_Dens))
	{
		PROFILE_LABEL_SCOPE("TI_INJECT_AIR");

		for (int nNodesForUpdateStartIndex = 0; nNodesForUpdateStartIndex < m_arrNodesForUpdateIncr.Count();)
			ExecuteComputeShader("ComputeInjectAtmosphere", m_pPasses->m_passInjectAirOpacity, &nNodesForUpdateStartIndex, 0, m_arrNodesForUpdateIncr);
	}

	{
		PROFILE_LABEL_SCOPE("TI_INJECT_LIGHT");

		for (int nNodesForUpdateStartIndex = 0; nNodesForUpdateStartIndex < m_arrNodesForUpdateIncr.Count();)
			ExecuteComputeShader("ComputeDirectStaticLighting", m_pPasses->m_passInjectStaticLights, &nNodesForUpdateStartIndex, 0, m_arrNodesForUpdateIncr);
	}

	if (e_svoTI_PropagationBooster || e_svoTI_InjectionMultiplier)
	{
		if (e_svoTI_NumberOfBounces > 1)
		{
			PROFILE_LABEL_SCOPE("TI_INJECT_REFL0");

			m_nCurPropagationPassID = 0;
			for (int nNodesForUpdateStartIndex = 0; nNodesForUpdateStartIndex < m_arrNodesForUpdateIncr.Count();)
				ExecuteComputeShader("ComputePropagateLighting", m_pPasses->m_passPropagateLighting_1to2, &nNodesForUpdateStartIndex, 0, m_arrNodesForUpdateIncr);
		}

		if (e_svoTI_NumberOfBounces > 2)
		{
			PROFILE_LABEL_SCOPE("TI_INJECT_REFL1");

			m_nCurPropagationPassID++;
			for (int nNodesForUpdateStartIndex = 0; nNodesForUpdateStartIndex < m_arrNodesForUpdateIncr.Count();)
				ExecuteComputeShader("ComputePropagateLighting", m_pPasses->m_passPropagateLighting_2to3, &nNodesForUpdateStartIndex, 0, m_arrNodesForUpdateIncr);
		}
	}

	static int nLightsDynamicCountPrevFrame = 0;

	if ((e_svoTI_DynLights && (m_arrLightsDynamic.Count() || nLightsDynamicCountPrevFrame)) || e_svoTI_SunRSMInject)
	{
		PROFILE_LABEL_SCOPE("TI_INJECT_DYNL");

		// TODO: cull not affected nodes

		for (int nNodesForUpdateStartIndex = 0; nNodesForUpdateStartIndex < m_arrNodesForUpdateNear.Count();)
			ExecuteComputeShader("ComputeDirectDynamicLighting", m_pPasses->m_passInjectDynamicLights, &nNodesForUpdateStartIndex, 0, m_arrNodesForUpdateNear);
	}

	nLightsDynamicCountPrevFrame = m_arrLightsDynamic.Count();

	CRenderer::CV_r_shadersasynccompiling = nPrevAsync;

	#endif

	m_pRenderView = nullptr;
}

bool CSvoRenderer::VoxelizeMeshes(CShader* ef, SShaderPass* sfm)
{
	return true;
}

void CSvoRenderer::VoxelizeRE()
{

}

void CSvoRenderer::UpdateGpuVoxParams(I3DEngine::SSvoNodeInfo& nodeInfo)
{
	float fBoxSize = nodeInfo.wsBox.GetSize().x;
	Vec3 vOrigin = Vec3(0, 0, 0);
	m_wsOffset = Vec4(nodeInfo.wsBox.GetCenter(), nodeInfo.wsBox.GetSize().x);
	m_tcOffset = Vec4(nodeInfo.tcBox.min, (float)gRenDev->GetMainFrameID());

	Matrix44A m_mOrthoProjection;
	mathMatrixOrtho(&m_mOrthoProjection, fBoxSize, fBoxSize, 0.0f, fBoxSize);

	// Direction Vectors moved to shader constants
	// as we always use global X,-Y,Z vectors

	// Matrices
	Matrix44A VoxelizationView[3];
	Vec3 EdgeCenter = vOrigin - (Vec3(1.0f, 0.0f, 0.0f) * (fBoxSize / 2));
	mathMatrixLookAt(&(VoxelizationView[0]), EdgeCenter, vOrigin, Vec3(0.0f, 0.0f, 1.0f));

	EdgeCenter = vOrigin - (Vec3(0.0f, -1.0f, 0.0f) * (fBoxSize / 2));
	mathMatrixLookAt(&(VoxelizationView[1]), EdgeCenter, vOrigin, Vec3(0.0f, 0.0f, 1.0f));

	EdgeCenter = vOrigin - (Vec3(0.0f, 0.0f, 1.0f) * (fBoxSize / 2));
	mathMatrixLookAt(&(VoxelizationView[2]), EdgeCenter, vOrigin, Vec3(0.0f, -1.0f, 0.0f));

	m_mGpuVoxViewProj[0] = VoxelizationView[0] * m_mOrthoProjection;
	m_mGpuVoxViewProj[1] = VoxelizationView[1] * m_mOrthoProjection;
	m_mGpuVoxViewProj[2] = VoxelizationView[2] * m_mOrthoProjection;
}

void CSvoRenderer::ExecuteComputeShader(const char* szTechFinalName, CSvoComputePass& rp, int* pnNodesForUpdateStartIndex, int nObjPassId, PodArray<I3DEngine::SSvoNodeInfo>& arrNodesForUpdate)
{
	#ifdef FEATURE_SVO_GI_ALLOW_HQ

	FUNCTION_PROFILER_RENDERER();

	rp.SetTechnique(m_pShader, szTechFinalName, GetRunTimeFlags(true, false));

	// setup in/out textures

	if (&rp == &m_pPasses->m_passInjectAirOpacity)
	{
		// update OPAC
		rp.SetOutputUAV(2, vp_RGB0.pTex);
		if (vp_OPAC.pUAV)
			rp.SetOutputUAV(7, vp_OPAC.pTex);

		rp.SetTexture(15, m_pNoiseTex);
		SetupSvoTexturesForRead(m_texInfo, rp, 0, 1);
		SetupCommonSamplers(rp);

		rp.BeginConstantUpdate();

		SetupCommonConstants(NULL, rp, NULL);
		SetupLightSources(m_arrLightsStatic, rp);
		SetupNodesForUpdate(*pnNodesForUpdateStartIndex, arrNodesForUpdate, rp);
	}
	else if (&rp == &m_pPasses->m_passInjectStaticLights)
	{
		// update RGB1
		rp.SetOutputUAV(2, vp_RGB0.pTex);
		rp.SetOutputUAV(7, vp_RGB1.pTex);

		if (vp_DYNL.pUAV)
			rp.SetOutputUAV(6, vp_DYNL.pTex);

		SetupSvoTexturesForRead(m_texInfo, rp, 0);
		SetupRsmSunTextures(rp);
		SetupCommonSamplers(rp);

		rp.BeginConstantUpdate();

		SetupCommonConstants(NULL, rp, NULL);
		SetupRsmSunConstants(rp);
		SetupLightSources(m_arrLightsStatic, rp);
		SetupNodesForUpdate(*pnNodesForUpdateStartIndex, arrNodesForUpdate, rp);
	}
	else if (&rp == &m_pPasses->m_passInjectDynamicLights)
	{
		BindTiledLights(m_arrLightsDynamic, (CComputeRenderPass&)rp);

		// update RGB
		rp.SetOutputUAV(2, vp_RGB0.pTex);

		if (e_svoTI_NumberOfBounces == 1)
			rp.SetOutputUAV(7, vp_RGB1.pTex);
		if (e_svoTI_NumberOfBounces == 2)
			rp.SetOutputUAV(7, vp_RGB2.pTex);
		if (e_svoTI_NumberOfBounces == 3)
			rp.SetOutputUAV(7, vp_RGB3.pTex);

		rp.SetOutputUAV(5, vp_DYNL.pTex);
		rp.SetTexture(15, m_pNoiseTex);

		SetupSvoTexturesForRead(m_texInfo, rp, 0);
		SetupRsmSunTextures(rp);
		SetupCommonSamplers(rp);

		rp.BeginConstantUpdate();

		SetupRsmSunConstants(rp);
		SetupCommonConstants(NULL, rp, NULL);
		SetupLightSources(m_arrLightsDynamic, rp);
		SetupNodesForUpdate(*pnNodesForUpdateStartIndex, arrNodesForUpdate, rp);
	}
	else if (&rp == &m_pPasses->m_passPropagateLighting_1to2)
	{
		// update RGB2
		if (vp_RGB0.pUAV)
			rp.SetOutputUAV(0, vp_RGB0.pTex);
		SetupSvoTexturesForRead(m_texInfo, rp, 1); // input
		if (vp_RGB2.pUAV)
			rp.SetOutputUAV(5, vp_RGB2.pTex);
		if (vp_ALDI.pUAV)
			rp.SetOutputUAV(6, vp_ALDI.pTex);
		if (vp_DYNL.pUAV)
			rp.SetOutputUAV(7, vp_DYNL.pTex);

		SetupCommonSamplers(rp);

		rp.BeginConstantUpdate();

		SetupCommonConstants(NULL, rp, NULL);
		SetupLightSources(m_arrLightsStatic, rp);
		SetupNodesForUpdate(*pnNodesForUpdateStartIndex, arrNodesForUpdate, rp);
	}
	else if (&rp == &m_pPasses->m_passPropagateLighting_2to3)
	{
		// update RGB3
		if (vp_RGB0.pUAV)
			rp.SetOutputUAV(0, vp_RGB0.pTex);
		if (vp_RGB1.pUAV)
			rp.SetOutputUAV(1, vp_RGB1.pTex);
		SetupSvoTexturesForRead(m_texInfo, rp, 2); // input
		if (vp_RGB3.pUAV)
			rp.SetOutputUAV(5, vp_RGB3.pTex);
		if (vp_DYNL.pUAV)
			rp.SetOutputUAV(7, vp_DYNL.pTex);

		SetupCommonSamplers(rp);

		rp.BeginConstantUpdate();

		SetupCommonConstants(NULL, rp, NULL);
		SetupLightSources(m_arrLightsStatic, rp);
		SetupNodesForUpdate(*pnNodesForUpdateStartIndex, arrNodesForUpdate, rp);
	}
	else if (&rp == &m_pPasses->m_passClearBricks)
	{
		if (vp_RGB4.pUAV)
			rp.SetOutputUAV(3, vp_RGB4.pTex);
		if (vp_OPAC.pUAV)
			rp.SetOutputUAV(4, vp_OPAC.pTex);
		if (vp_RGB3.pUAV)
			rp.SetOutputUAV(6, vp_RGB3.pTex);
		if (vp_RGB1.pUAV)
			rp.SetOutputUAV(7, vp_RGB1.pTex);
		if (vp_RGB2.pUAV)
			rp.SetOutputUAV(5, vp_RGB2.pTex);
		if (vp_ALDI.pUAV)
			rp.SetOutputUAV(0, vp_ALDI.pTex);

		SetupCommonSamplers(rp);

		rp.BeginConstantUpdate();

		SetupCommonConstants(NULL, rp, NULL);
		SetupNodesForUpdate(*pnNodesForUpdateStartIndex, arrNodesForUpdate, rp);
	}

	{
		rp.SetDispatchSize(e_svoDispatchX, e_svoDispatchY, 1);

		rp.PrepareResourcesForUse(GetDeviceObjectFactory().GetCoreCommandList());

		SScopedComputeCommandList computeCommandList(e_svoTI_AsyncCompute != 0);
		rp.Execute(computeCommandList, EShaderStage_All);
	}

	#endif
}

CTexture* CSvoRenderer::GetGBuffer(const CGraphicsPipelineResources& pipelineResources, int nId) // simplify branch compatibility
{
	CTexture* pRes;

	if (nId == 0)
		pRes = pipelineResources.m_pTexSceneNormalsMap;
	else if (nId == 1)
		pRes = pipelineResources.m_pTexSceneDiffuse;
	else if (nId == 2)
		pRes = pipelineResources.m_pTexSceneSpecular;
	else
		pRes = 0;

	return pRes;
}

CTexture* CSvoRenderer::GetZBuffer(const CGraphicsPipelineResources& pipelineResources, bool bLinear)
{
	return pipelineResources.m_pTexLinearDepth;
}

void CSvoRenderer::TropospherePass()
{
	#ifdef FEATURE_SVO_GI_ALLOW_HQ

	CSvoFullscreenPass& rp = m_pPasses->m_passTroposphere;

	if (m_texInfo.bSvoFreeze || !m_texInfo.pTexTree)
		return;

	const char* szTechFinalName = "RenderAtmosphere";

	rp.SetTechnique(m_pShader, szTechFinalName, GetRunTimeFlags(0));
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);

	rp.SetRenderTarget(0, m_pRT_AIR_MIN);
	rp.SetRenderTarget(1, m_pRT_SHAD_MIN_MAX);
	rp.SetRenderTarget(2, m_pRT_AIR_MAX);
	rp.SetRequireWorldPos(true);
	rp.SetRequirePerViewConstantBuffer(true);

	SetupCommonSamplers(rp);
	SetupSvoTexturesForRead(m_texInfo, rp, e_svoTI_NumberOfBounces, 0, 0);
	SetupGBufferTextures(rp);

	rp.BeginConstantUpdate();

	SetupCommonConstants(NULL, rp, rp.GetRenderTarget(0));
	SetupLightSources(m_arrLightsStatic, rp);

	rp.Execute();

	#endif
}

void CSvoRenderer::TraceSunShadowsPass()
{
	#ifdef FEATURE_SVO_GI_ALLOW_HQ

	CSvoFullscreenPass& rp = m_pPasses->m_passTroposphere;

	if (m_texInfo.bSvoFreeze || !m_texInfo.pTexTree)
		return;

	const char* szTechFinalName = "TraceSunShadows";

	rp.SetTechnique(m_pShader, szTechFinalName, GetRunTimeFlags(0));
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);

	rp.SetRenderTarget(0, m_pRT_SHAD_MIN_MAX);

	rp.SetRequireWorldPos(true);
	rp.SetRequirePerViewConstantBuffer(true);

	SetupRsmSunTextures(rp);
	SetupCommonSamplers(rp);
	SetupSvoTexturesForRead(m_texInfo, rp, e_svoTI_NumberOfBounces, 0, 0);
	SetupGBufferTextures(rp);

	int nTex0, nTex1, nTex2;
	ITerrain* pTerrain = gEnv->p3DEngine->GetITerrain();
	if (pTerrain)
		pTerrain->GetAtlasTexId(nTex0, nTex1, nTex2);
	CTexture* pHM = CTexture::GetByID(nTex2);
	rp.SetTexture(8, pHM);

	rp.BeginConstantUpdate();

	SetupCommonConstants(NULL, rp, rp.GetRenderTarget(0));
	SetupLightSources(m_arrLightsStatic, rp);

	rp.Execute();

	#endif
}

void CSvoRenderer::SetupGBufferTextures(CSvoFullscreenPass& rp)
{
	const CGraphicsPipelineResources& pipelineResources = RenderView()->GetGraphicsPipeline()->GetPipelineResources();

	rp.SetTexture(4, GetZBuffer(pipelineResources, true));
	rp.SetTexture(14, GetGBuffer(pipelineResources, 0));
	rp.SetTexture(5, GetGBuffer(pipelineResources, 1));
	rp.SetTexture(7, GetGBuffer(pipelineResources, 2));
}

void CSvoRenderer::ConeTracePass(SSvoTargetsSet* pTS)
{
	CSvoFullscreenPass& rp = pTS->passConeTrace;

	CheckAllocateRT(pTS == &m_pPasses->m_tsSpec);

	if (!e_svoTI_Active || !e_svoTI_Apply || !e_svoRender || !m_pShader || m_texInfo.bSvoFreeze || !m_texInfo.pTexTree)
		return;

	const char* szTechFinalName = "ConeTracePass";
	const bool bBindDynamicLights = !GetIntegratioMode() && e_svoTI_InjectionMultiplier && m_arrLightsDynamic.Count();
	const CGraphicsPipelineResources& pipelineResources = RenderView()->GetGraphicsPipeline()->GetPipelineResources();

	rp.SetTechnique(m_pShader, szTechFinalName, GetRunTimeFlags(pTS == &m_pPasses->m_tsDiff));
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);

	rp.SetRenderTarget(0, pTS->pRT_ALD_0);
	rp.SetRenderTarget(1, pTS->pRT_RGB_0);
	rp.SetRequireWorldPos(true);
	rp.SetRequirePerViewConstantBuffer(true);

	SetupRsmSunTextures(rp);

	SetupSvoTexturesForRead(m_texInfo, rp, (e_svoTI_Active ? e_svoTI_NumberOfBounces : 0), 0, 0);

	rp.SetTexture(10, pTS->pRT_ALD_1);
	rp.SetTexture(11, pTS->pRT_RGB_1);

	SetupGBufferTextures(rp);

	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	if (m_texInfo.pTexIndA)
	{
		rp.SetTexture(18, (CTexture*)m_texInfo.pTexTexA.get());
		rp.SetTexture(9, (CTexture*)m_texInfo.pTexTriA.get());
		rp.SetTexture(13, (CTexture*)m_texInfo.pTexIndA.get());
	}
	#endif

	if (bBindDynamicLights)
	{
		BindTiledLights(m_arrLightsDynamic, (CFullscreenPass&)rp);
	}

	if (GetIntegratioMode() && e_svoTI_SSDepthTrace)
	{
		auto pTexHDRTargetPrev = pipelineResources.m_pTexHDRTargetPrev[RenderView()->GetCurrentEye()];
		if (pTexHDRTargetPrev->GetUpdateFrameID() > 1)
			rp.SetTexture(12, pTexHDRTargetPrev);
		else
			rp.SetTexture(12, CRendererResources::s_ptexBlack);
	}

	{
		const bool setupCloudShadows = gcpRendD3D->m_bShadowsEnabled && gcpRendD3D->m_bCloudShadowsEnabled;
		if (setupCloudShadows)
		{
			// cloud shadow map
			m_pCloudShadowTex = gcpRendD3D->GetCloudShadowTextureId() > 0 ? CTexture::GetByID(gcpRendD3D->GetCloudShadowTextureId()) : CRendererResources::s_ptexWhite;
			assert(m_pCloudShadowTex);

			rp.SetTexture(15, m_pCloudShadowTex);
		}
		else
		{
			rp.SetTexture(15, CRendererResources::s_ptexWhite);
		}
	}

	rp.SetTexture(8, GetUtils().GetVelocityObjectRT(RenderView()));

	SetupCommonSamplers(rp);

	rp.BeginConstantUpdate();
	SetupCommonConstants(pTS, rp, pTS->pRT_ALD_0);
	SetupRsmSunConstants(rp);
	rp.SetConstantArray(CCryNameR("SVO_DistantTerrainColor"), &distantColor, 1);
	rp.SetConstantArray(CCryNameR("SVO_DistantTerrainHeight"), &distantHeight, 1);
	{
		// Code Modification - RT Reflection Distant Terrain Ceiling: x = highest terrain point, y = 1 when it is known.
		const Vec4 terrainCeiling(m_texInfo.terrainReflectionMaxHeight, m_texInfo.bTerrainReflectionMaxHeightValid && e_svoTI_BVH_DistantTerrainCeiling ? 1.0f : 0.0f, 0.0f, 0.0f);
		rp.SetConstantArray(CCryNameR("SVO_DistantTerrainCeiling"), &terrainCeiling, 1);
		// End of Code Modification - RT Reflection Distant Terrain Ceiling
	}
	// End of Code Modification - SVOGI Distant Terrain
	// Code Modification - SVOGI Reflection Fog
	SetupReflectionFogConstants(rp, bReflectionFog);
	// End of Code Modification - SVOGI Reflection Fog
	// Code Modification - SVOGI Volumetric Cloud Shadows
	SetupVolumetricCloudShadowConstants(rp);
	// End of Code Modification - SVOGI Volumetric Cloud Shadows

	if (bBindDynamicLights)
	{
		SetupLightSources(m_arrLightsDynamic, rp);
	}

	rp.Execute();
}

template<class T>
void CSvoRenderer::SetupCommonConstants(SSvoTargetsSet* pTS, T& rp, CTexture* pRT)
{
	CD3D9Renderer* const __restrict rd = gcpRendD3D;

	CRenderView* pRenderView = RenderView();

	const int32 renderWidth = pRenderView->GetRenderResolution()[0];
	const int32 renderHeight = pRenderView->GetRenderResolution()[1];

	const SRenderViewInfo& viewInfo = pRenderView->GetViewInfo(CCamera::eEye_Left);

	{
		static CCryNameR paramName("SVO_ReprojectionMatrix");

		// Code Modification - RT Reflections Reprojection: The matrix was updated only by the voxel diffuse cone trace, which GI Off,
		// Probe GI and Surfel GI skip; the reflection history then stayed fixed on screen (trails, a doubled reflection while
		// walking). Any pass of the main view now updates it once per frame; water and recursive views keep their own cameras out.
		const bool bMainView = !pRenderView->IsRecursive() && !m_bTracingWaterVolume && !m_bTracingWaterReflection;
		if ((pTS == &m_pPasses->m_tsDiff || bMainView) && m_pPasses->reprojectionFrame != pRenderView->GetFrameId())
		// End of Code Modification - RT Reflections Reprojection
		{
			nReprojFrameId = pRenderView->GetFrameId();

			const CCamera& cam = pRenderView->GetCamera(CCamera::eEye_Left);

			Matrix44A matView = cam.GetViewMatrix();

			Vec3 zAxis = matView.GetRow(1);
			matView.SetRow(1, -matView.GetRow(2));
			matView.SetRow(2, zAxis);
			float z = matView.m13;
			matView.m13 = -matView.m23;
			matView.m23 = z;

			Matrix44A matProj;
			mathMatrixPerspectiveFov(&matProj, cam.GetFov(), cam.GetProjRatio(), cam.GetNearPlane(), cam.GetFarPlane());
			static Matrix44A matPrevView = matView;
			static Matrix44A matPrevProj = matProj;
			rd->GetReprojectionMatrix(m_matReproj, matView, matProj, matPrevView, matPrevProj, cam.GetFarPlane());
			matPrevView = matView;
			matPrevProj = matProj;
		}
		rp.SetConstantArray(paramName, (Vec4*)m_matReproj.GetData(), 3);
	}

	{
		static CCryNameR paramName("SVO_FrameIdByte");
		Vec4 vData((float)(pRenderView->GetFrameId() & 255), (float)pRenderView->GetFrameId(), 3, 4);
		if (rd->GetActiveGPUCount() > 1)
			vData.x = 0;
		rp.SetConstantArray(paramName, (Vec4*)&vData, 1);
	}

	{
		static CCryNameR paramName("SVO_CamPos");
		Vec4 vData(gEnv->pSystem->GetViewCamera().GetPosition(), 0);
		rp.SetConstantArray(paramName, (Vec4*)&vData, 1);
	}

	{
		static CCryNameR paramName("SVO_ViewProj");
		static CCryNameR paramNamePrev("SVO_ViewProjPrev");

		Matrix44A mViewProj;
		mViewProj = viewInfo.cameraProjMatrix;
		mViewProj.Transpose();

		rp.SetConstantArray(paramName, alias_cast<Vec4*>(&mViewProj), 4);
		rp.SetConstantArray(paramNamePrev, alias_cast<Vec4*>(&m_matViewProjPrev), 4);
	}

	if (pRT)
	{
		std::shared_ptr<CGraphicsPipeline> pActivePipeline = pRenderView->GetGraphicsPipeline();

		int nTargetSize = pRT->GetWidth() + pRT->GetHeight() + int(e_svoTI_SkyColorMultiplier > 0) + e_svoTI_Diffuse_Cache + e_svoTI_ShadowsFromSun;
		bool bNoReprojection = (rp.nPrevTargetSize != nTargetSize) || (pActivePipeline->GetRenderFlags() & SHDF_CUBEMAPGEN) || (rd->GetActiveGPUCount() > 1);
		rp.nPrevTargetSize = nTargetSize;

		static CCryNameR paramName("SVO_TargetResScale");
		float fSizeRatioW = float(renderWidth) / pRT->GetWidth();
		float fSizeRatioH = float(renderHeight) / pRT->GetHeight();
		Vec4 vData(fSizeRatioW, fSizeRatioH, e_svoTI_TemporalFilteringBase, (float)bNoReprojection);
		rp.SetConstantArray(paramName, (Vec4*)&vData, 1);
	}

	{
		static CCryNameR paramName("SVO_helperInfo");
		rp.SetConstantArray(paramName, (Vec4*)&m_texInfo.helperInfo, 1);
	}

	{
		static CCryNameR paramName0("SVO_FrustumVerticesCam0");
		static CCryNameR paramName1("SVO_FrustumVerticesCam1");
		static CCryNameR paramName2("SVO_FrustumVerticesCam2");
		static CCryNameR paramName3("SVO_FrustumVerticesCam3");
		Vec3 pvViewFrust[8];
		pRenderView->GetCamera(CCamera::eEye_Left).CalcAsymmetricFrustumVertices(pvViewFrust);
		Vec3 vOrigin = pRenderView->GetCamera(CCamera::eEye_Left).GetPosition();
		Vec4 vData0(pvViewFrust[4] - vOrigin, 0);
		Vec4 vData1(pvViewFrust[5] - vOrigin, 0);
		Vec4 vData2(pvViewFrust[6] - vOrigin, 0);
		Vec4 vData3(pvViewFrust[7] - vOrigin, 0);
		rp.SetConstantArray(paramName0, (Vec4*)&vData0, 1);
		rp.SetConstantArray(paramName1, (Vec4*)&vData1, 1);
		rp.SetConstantArray(paramName2, (Vec4*)&vData2, 1);
		rp.SetConstantArray(paramName3, (Vec4*)&vData3, 1);
	}

	if ((e_svoTI_AnalyticalGI || e_svoTI_AnalyticalOccluders) && m_texInfo.arrAnalyticalOccluders[0][0].radius)
	{
		static CCryNameR paramName("SVO_AnalyticalOccluders");
		rp.SetConstantArray(paramName, (Vec4*)&m_texInfo.arrAnalyticalOccluders[0][0], sizeof(m_texInfo.arrAnalyticalOccluders[0]) / sizeof(Vec4));
	}

	if (e_svoTI_AnalyticalOccluders && m_texInfo.arrAnalyticalOccluders[1][0].radius)
	{
		static CCryNameR paramName("SVO_PostOccluders");
		rp.SetConstantArray(paramName, (Vec4*)&m_texInfo.arrAnalyticalOccluders[1][0], sizeof(m_texInfo.arrAnalyticalOccluders[1]) / sizeof(Vec4));
	}

	if (m_texInfo.arrPortalsPos[0].z)
	{
		static CCryNameR paramName_PortalsPos("SVO_PortalsPos");
		rp.SetConstantArray(paramName_PortalsPos, (Vec4*)&m_texInfo.arrPortalsPos[0], SVO_MAX_PORTALS);
		static CCryNameR paramName_PortalsDir("SVO_PortalsDir");
		rp.SetConstantArray(paramName_PortalsDir, (Vec4*)&m_texInfo.arrPortalsDir[0], SVO_MAX_PORTALS);
	}

	{
		static CCryNameR paramName("SVO_CloudShadowAnimParams");
		SRenderViewShaderConstants& PF = pRenderView->GetShaderConstants();
		Vec4 vData;
		vData[0] = PF.pCloudShadowAnimParams.x;
		vData[1] = PF.pCloudShadowAnimParams.y;
		vData[2] = PF.pCloudShadowAnimParams.z;
		vData[3] = PF.pCloudShadowAnimParams.w;
		rp.SetConstantArray(paramName, (Vec4*)&vData, 1);
	}

	{
		static CCryNameR paramName("SVO_CloudShadowParams");
		SRenderViewShaderConstants& PF = pRenderView->GetShaderConstants();
		Vec4 vData;
		vData[0] = PF.pCloudShadowParams.x;
		vData[1] = PF.pCloudShadowParams.y;
		vData[2] = PF.pCloudShadowParams.z;
		vData[3] = PF.pCloudShadowParams.w;
		rp.SetConstantArray(paramName, (Vec4*)&vData, 1);
	}

	if (pTS)
	{
		static CCryNameR paramName("SVO_SrcPixSize");
		Vec4 vData(0, 0, 0, 0);
		vData.x = 1.f / float(pTS->pRT_ALD_DEM_MIN_0->GetWidth());
		vData.y = 1.f / float(pTS->pRT_ALD_DEM_MIN_0->GetHeight());
		rp.SetConstantArray(paramName, (Vec4*)&vData, 1);
	}

	{
		auto screenResolution = Vec2i(CRendererResources::s_renderWidth, CRendererResources::s_renderHeight);
		static CCryNameR paramName("SVO_DepthTargetRes");
		Vec4 vData((float)screenResolution.x, (float)screenResolution.y, 0, 0);
		rp.SetConstantArray(paramName, (Vec4*)&vData, 1);
	}
}

template<class T>
void CSvoRenderer::SetupCommonSamplers(T& rp)
{
	rp.SetSampler(0, EDefaultSamplerStates::PointClamp);
	rp.SetSampler(1, EDefaultSamplerStates::LinearClamp);
	rp.SetSampler(2, EDefaultSamplerStates::LinearWrap);
}

void CSvoRenderer::DrawPonts(PodArray<SVF_P3F_C4B_T2F>& arrVerts)
{
	std::shared_ptr<CGraphicsPipeline> pActivePipeline = m_pRenderView->GetGraphicsPipeline();
	SPostEffectsUtils::UpdateFrustumCorners(*pActivePipeline);

	CVertexBuffer strip(arrVerts.GetElements(), EDefaultInputLayouts::P3F_C4B_T2F);

	// OLD PIPELINE
	ASSERT_LEGACY_PIPELINE
	//gRenDev->DrawPrimitivesInternal(&strip, arrVerts.Count() / max(1, e_svoRender), eptPointList);
}

void CSvoRenderer::UpdateRender(CRenderView* pRenderView)
{
	FUNCTION_PROFILER_RENDERER();

	m_pRenderView = pRenderView;
	int nPrevAsync = CRenderer::CV_r_shadersasynccompiling;
	if (gEnv->IsEditor())
		CRenderer::CV_r_shadersasynccompiling = 0;

	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	if (!m_bTracingWaterVolume && e_svoEnabled && e_svoTI_Active && e_svoTI_Apply && m_texInfo.bSvoReady && e_svoTI_Troposphere_Active && m_pRT_AIR_MIN)
	{
		PROFILE_LABEL_SCOPE("TI_GEN_AIR");

		if (e_svoTI_DiffuseAmplifier || e_svoTI_SpecularAmplifier || !e_svoTI_DiffuseBias)
			TropospherePass();
	}

	if (e_svoEnabled && e_svoTI_Active && e_svoTI_Apply && m_texInfo.bSvoReady && e_svoTI_ShadowsFromSun && m_pRT_SHAD_MIN_MAX)
	{
		PROFILE_LABEL_SCOPE("TI_GEN_SHAD");

		TraceSunShadowsPass();
	}
	#endif

	if (needLegacyDiffuse)
	{
		PROFILE_LABEL_SCOPE("TI_GEN_DIFF");

		ConeTracePass(&m_pPasses->m_tsDiff);
	}
	// Code Modification - SVOGI Triangle Reflections Mode: Mode 3 runs the voxel specular exactly like mode 2; the
	// triangle reflections are laid over it afterwards.
	if (bVoxelSpecular && e_svoTI_SpecularAmplifier)
	{
		PROFILE_LABEL_SCOPE("TI_GEN_SPEC");

		ConeTracePass(&m_pPasses->m_tsSpec);
	}

	if (needLegacyDiffuse)
	{
		PROFILE_LABEL_SCOPE("TI_DEMOSAIC_DIFF");

		DemosaicPass(&m_pPasses->m_tsDiff);
	}
	// Code Modification - SVOGI Triangle Reflections Mode: Mode 3 runs the voxel specular exactly like mode 2; the
	// triangle reflections are laid over it afterwards.
	if (bVoxelSpecular && e_svoTI_SpecularAmplifier)
	{
		PROFILE_LABEL_SCOPE("TI_DEMOSAIC_SPEC");

		DemosaicPass(&m_pPasses->m_tsSpec);
	}

	if (needLegacyDiffuse)
	{
		PROFILE_LABEL_SCOPE("TI_UPSCALE_DIFF");

		UpscalePass(&m_pPasses->m_tsDiff);
	}
	// Code Modification - SVOGI Triangle Reflections Mode: Mode 3 runs the voxel specular exactly like mode 2; the
	// triangle reflections are laid over it afterwards.
	if (bVoxelSpecular && e_svoTI_SpecularAmplifier && !IsSpecularFromDiffuseRequired())
	{
		PROFILE_LABEL_SCOPE("TI_UPSCALE_SPEC");

		UpscalePass(&m_pPasses->m_tsSpec);
	}

	// Code Modification - BVH Shader Compilation: Keep the voxel passes synchronous in Sandbox, then restore
	// the selected compile mode so a missing triangle permutation can use the voxel result while compiling.
	if (gEnv->IsEditor())
		CRenderer::CV_r_shadersasynccompiling = nPrevAsync;
	// End of Code Modification - BVH Shader Compilation

	// Code Modification - RT Reflections Shader Prewarm: A reflection permutation first needed by a setting switch (denoiser,
	// r_GI, r_GI_Reflections) compiled synchronously when the global compile mode read 0 at that moment, which froze the
	// frame for up to 90 s on the large trace and reconstruction shaders. With the prewarm on, the triangle reflection
	// passes always compile in the background: a pass whose shader is not ready reports that it did not run and the
	// frame uses the fallback reflection, as it already does while the trace shader of a new level compiles.
	const int bvhPrevAsyncCompiling = CRenderer::CV_r_shadersasynccompiling;
	const bool bBvhForceAsyncCompiling = s_rtReflectionsShaderPrewarm && bvhPrevAsyncCompiling <= 0;
	if (bBvhForceAsyncCompiling)
		CRenderer::CV_r_shadersasynccompiling = 2;
	// End of Code Modification - RT Reflections Shader Prewarm

	// Code Modification - SVOGI Triangle Reflections Passes: Mode 3 only, main view only. The reflected view of a water
	// volume keeps the voxel specular, as in mode 2. If the triangle set is not ready the flag stays false and
	// GetSpecularFinRT hands out the voxel result, so there is never a frame without a specular target.
	m_pPasses->bBvhSpecularReady = false;
	// Code Modification - RT Reflections Compose In Shading: A skip decided last frame never carries over.
	m_pPasses->pBvhComposeSource = nullptr;
	m_pPasses->pBvhComposeView = nullptr;
	m_pPasses->bBvhComposePending = false;
	m_pPasses->bBvhComposedInShading = false;
	// End of Code Modification - RT Reflections Compose In Shading
	m_bvhProbeDropComposed = false; // Code Modification - RT Reflections Hold
	// Code Modification - BVH Backend Diagnostics: Classify the result that actually reaches composition.
	bool bComposedHardware = false;
	bool bRRTraceValid = false; // Code Modification - RT Reflections Ray Reconstruction
	int appliedDenoiser = 0;
	// End of Code Modification - BVH Backend Diagnostics
	// Code Modification - BVH Rough Reflection Blur: Drop the optional targets after switching it off.
	const bool useDenoiser = IsBvhReflectionRequested() && GetBvhReflectionDenoiser() > 0 && e_svoTI_BVH_Debug == 0; // Code Modification - RT Reflections NRD Denoiser: effective mode
	if ((!useDenoiser || UsesRayReconstructionReflections()) && m_pPasses->pRT_BVH_ROUGH_BLUR[0] && !m_bTracingWaterVolume) // Code Modification - RT Reflections Ray Reconstruction: RR never runs the blur
	{
		for (int axis = 0; axis < 2; ++axis)
		{
			m_pPasses->m_passBvhRoughBlur[axis].ResetPrimitive();
			m_pPasses->m_passBvhRoughBlur[axis].SetRenderTarget(0, nullptr);
			m_pPasses->pRT_BVH_ROUGH_BLUR[axis].reset();
		}
	}
	// End of Code Modification - BVH Rough Reflection Blur
	// Code Modification - RT Reflection Glossy Blur: Drop the ray traced levels after switching it off.
	if ((!useDenoiser || !UsesGlossyBlur()) && m_pPasses->pRT_GLOSSY_BLUR[0][0] && !m_bTracingWaterVolume) // Code Modification - RT Reflection Glossy Blur Denoiser Scope
	{
		for (int i = 0; i < 4; ++i)
		{
			m_pPasses->m_passGlossyBlur[0][i].ResetPrimitive();
			m_pPasses->m_passGlossyBlur[0][i].SetRenderTarget(0, nullptr);
			m_pPasses->pRT_GLOSSY_BLUR[0][i].reset();
		}
	}
	// End of Code Modification - RT Reflection Glossy Blur
	// Code Modification - Independent Indirect Lighting: A null base resolves against the probe lighting in the consumer.
	const bool bLegacyComposition = e_svoTI_ReflectionMethod < 0 || e_svoTI_LegacyReflectionComposition;
	CTexture* pVoxelBase = bVoxelSpecular && (bLegacyComposition || m_pPasses->bVoxelSpecularReady)
		? m_pPasses->m_tsSpec.pRT_FIN_OUT_0.get() : nullptr;
	// Code Modification - Probe GI Reflections: The triangle scene is complete without a voxel tree in this mode.
	// Code Modification - GI Off Mode: With GI off the triangle-only scene has no probe snapshot either, and is still complete.
	const bool bReflectionSceneReady = m_texInfo.pTexTree || ((m_texInfo.pProbeGILights || m_texInfo.bDiffuseGIOff) && !m_bTracingWaterVolume);
	// End of Code Modification - GI Off Mode
	PrepareWaterReflectionShared(pRenderView); // Code Modification - Water Reflections RT Shared: before the object ray generation
	// Code Modification - RT Reflections Voxel Readiness: With a zero hit gain (SvoParams3.w) the trace composes black and was recorded
	// as a valid composition, so the hold could not keep the last good reflection. Such a frame is not traced; this mirrors the gain.
	const bool bReflectionGainValid = m_bTracingWaterVolume || m_texInfo.pProbeGILights || m_texInfo.bDiffuseGIOff
		|| (m_texInfo.bSvoReady && e_svoTI_NumberOfBounces) || IsBvhReflectionVoxelWarming();
	// End of Code Modification - RT Reflections Voxel Readiness
	if (bTraceReflections && m_bvhGpu.bReady && e_svoTI_SpecularAmplifier && bReflectionGainValid // Code Modification - RT Reflections Voxel Readiness
	    && e_svoTI_Active && e_svoTI_Apply && e_svoRender && m_pShader && !m_texInfo.bSvoFreeze && bReflectionSceneReady
	    && (!bLegacyComposition || !bVoxelSpecular || pVoxelBase))
	// End of Code Modification - Probe GI Reflections
	{
		PROFILE_LABEL_SCOPE("TI_BVH_REFLECTIONS");

		// Code Modification - RT Reflections GI Switch History: The NRD history only reset on camera cuts and failures, so after a GI
		// mode switch it kept frames lit by the previous mode (or black ones) and the reflection crept back over many frames.
		if (!m_bTracingWaterVolume && !pRenderView->IsRecursive())
		{
			const int giStateKey = e_svoTI_IntegrationMode * 8 + (m_texInfo.pProbeGILights ? 4 : 0) + (m_texInfo.bDiffuseGIOff ? 2 : 0)
				+ (m_texInfo.bSvoReady ? 1 : 0);
			if (m_bvhGIStateKey >= 0 && m_bvhGIStateKey != giStateKey)
				m_bNrdResetHistory = true;
			m_bvhGIStateKey = giStateKey;
		}
		// End of Code Modification - RT Reflections GI Switch History

		// Code Modification - SVOGI View Resolution: The Sandbox render view can resize independently of the main window.
		const Vec2i screenResolution(pRenderView->GetRenderResolution());
		// End of Code Modification - SVOGI View Resolution
		// e_svoTI_BVH_ResScale is the fraction of the screen the trace covers: 1 = every pixel, 0.5 = half each way.
		const float scale = clamp_tpl(e_svoTI_BVH_ResScale, 0.25f, 1.0f);
		CheckCreateUpdateRT(m_pPasses->pRT_BVH_TRACE, max(int(screenResolution.x * scale), 1), max(int(screenResolution.y * scale), 1), eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_TRACE");
		CheckCreateUpdateRT(m_pPasses->pRT_BVH_FIN_OUT, screenResolution.x, screenResolution.y, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_FIN_SPEC_OUT");

		if (m_pPasses->pRT_BVH_TRACE && m_pPasses->pRT_BVH_FIN_OUT)
		{
			// Code Modification - BVH Reflection Denoiser: Keep raw tracing free of denoiser passes and targets.
			CTexture* pMetadata = nullptr;
			// Code Modification - Instant Denoiser Switch: Until the raw passes are compiled, the raw mode traces with the
			// running filtered passes and composes their colour without reconstruction.
			const bool bRawThroughFiltered = !useDenoiser && s_rtReflectionsShaderPrewarm && e_svoTI_BVH_Debug == 0
				&& !m_bTracingWaterVolume && !pRenderView->IsRecursive() && !IsBvhDenoiserSwitchReady(false);
			if (useDenoiser || bRawThroughFiltered)
			// End of Code Modification - Instant Denoiser Switch
			{
				const int width = m_pPasses->pRT_BVH_TRACE->GetWidth();
				const int height = m_pPasses->pRT_BVH_TRACE->GetHeight();
				CheckCreateUpdateRT(m_pPasses->pRT_BVH_TRACE_META, width, height, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_TRACE_META");
				CheckCreateUpdateRT(m_pPasses->pRT_BVH_RECON, width, height, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_RECON");
				if (m_pPasses->pRT_BVH_RECON && m_pPasses->pRT_BVH_RECON->GetDevTexture()
				    && m_pPasses->pRT_BVH_TRACE_META && m_pPasses->pRT_BVH_TRACE_META->GetDevTexture())
					pMetadata = m_pPasses->pRT_BVH_TRACE_META;
			}
			// Code Modification - Ray Tracing Warmup: Keep composing the available fallback while DXR shaders compile.
			// Request software BVH only when the selected hardware pass cannot run.
			const auto hardware = BvhReflectionHardwarePasses(pMetadata);
			const bool bHardware = hardware == EBvhHardwareResult::Rendered;
			const bool bTraced = bHardware || (hardware == EBvhHardwareResult::Unavailable && BvhReflectionTracePass(pMetadata));
			const auto hardwareRetry = !bTraced && pMetadata && hardware == EBvhHardwareResult::Unavailable
				? BvhReflectionHardwarePasses(nullptr) : hardware;
			const bool bHardwareRetry = !bHardware && hardwareRetry == EBvhHardwareResult::Rendered;
			if (bTraced || bHardwareRetry || (pMetadata && hardwareRetry == EBvhHardwareResult::Unavailable && BvhReflectionTracePass(nullptr)))
			// End of Code Modification - Ray Tracing Warmup
			{
				// Code Modification - BVH Progressive Glossy Sampling: Match the phase after hardware or software selection.
				const bool bReconstructed = bTraced && pMetadata && useDenoiser && BvhReflectionReconstructPass(pMetadata, bHardware); // Code Modification - Instant Denoiser Switch: useDenoiser
				CTexture* pReconstruction = bReconstructed ? m_pPasses->pRT_BVH_RECON.get() : nullptr;
				// Code Modification - RT Reflections NRD Denoiser: NRD replaces the temporal pass and the rough blur. If it
				// cannot run this frame, the mode 2 chain below filters the same reconstruction instead.
				CTexture* pNrdResult = pReconstruction && UsesNrdReflectionDenoiser() ? BvhReflectionNrdPass(bHardware) : nullptr;
				// Code Modification - RT Reflections Ray Reconstruction: RR denoises the reconstruction; no temporal pass.
				if (pReconstruction && !pNrdResult && !UsesRayReconstructionReflections())
				// End of Code Modification - RT Reflections Ray Reconstruction
				// End of Code Modification - RT Reflections NRD Denoiser
				{
					if (CTexture* pHistory = BvhReflectionTemporalPass(bHardware))
						pReconstruction = pHistory;
				}
				// Code Modification - BVH Rough Reflection Blur: Keep the resolved denoiser mode independent of the final spatial filter.
				// Code Modification - RT Reflections Ray Reconstruction: No rough blur on the noisy reconstruction under RR.
				// Code Modification - Frame Cost Reduction: With glossy blur the receivers trace at a smoothness of at least 0.86, so
				// the rough blur weight smoothstep(0.14, 0.40, roughness) is zero and, without the motion denoise, both blur passes
				// return each RGBA16F texel unchanged. Skipping them gives the same image.
				const bool skipIdentityRoughBlur = CRendererCVars::CV_r_RTReflectionsGlossySkipRoughBlur != 0 && UsesGlossyBlur()
					&& !e_svoTI_BVH_MotionDenoise && clamp_tpl(e_svoTI_BVH_GlossyBlurSmoothness, 0.5f, 1.0f) >= 0.86f;
				// End of Code Modification - Frame Cost Reduction
				CTexture* pResolved = pNrdResult ? pNrdResult : (pReconstruction
					? ((UsesRayReconstructionReflections() || skipIdentityRoughBlur) ? pReconstruction : BvhReflectionRoughBlurPass(pReconstruction)) : nullptr); // Code Modification - RT Reflections NRD Denoiser: NRD output is final
				// Code Modification - RT Reflection Glossy Blur: The trace used the polished lobe; the roughness comes back as blur.
				if (pResolved && UsesGlossyBlur()) // Code Modification - RT Reflection Glossy Blur Denoiser Scope
					pResolved = GlossyBlurPass(0, pResolved, true, e_svoTI_BVH_GlossyBlurSmoothness);
				// End of Code Modification - RT Reflection Glossy Blur
				// End of Code Modification - RT Reflections Ray Reconstruction
				// Code Modification - RT Reflections Compose In Shading: When tiled shading is the only reader, it upsamples the
				// trace resolution result itself. The chain ran, so the reflection counts as ready; if tiled shading cannot take
				// the upsample this frame it runs this compose late, with the same inputs.
				if (CanComposeBvhSpecularInShading(pResolved, pVoxelBase))
				{
					NoteBvhReflectionTechnique("BvhReflectionComposeReconstructedPass", GetRunTimeFlags(false, true, true) | g_HWSR_MaskBit[HWSR_DECAL_TEXGEN_2D]);
					const Vec4 traceSize(float(pResolved->GetWidth()), float(pResolved->GetHeight()), 1.0f / float(pResolved->GetWidth()), 1.0f / float(pResolved->GetHeight()));
					m_pPasses->pBvhComposeSource = pResolved;
					m_pPasses->pBvhComposeView = pRenderView;
					m_pPasses->bvhComposeTraceSize = traceSize;
					m_pPasses->bvhComposeParams = Vec4(float(screenResolution.x), float(screenResolution.y), e_svoTI_BVH_SkipEmptyCompose ? 1.0f : 0.0f, 0.0f);
					m_pPasses->bBvhComposePending = true;
					m_pPasses->bBvhSpecularReady = true;
					m_pPasses->bBvhUsesProbeBase = true;
				}
				else
				// End of Code Modification - RT Reflections Compose In Shading
				BvhReflectionComposePass(pResolved, pVoxelBase);
				// Code Modification - RT Reflections Ray Reconstruction: The hit distance is valid when this frame's trace composed.
				bRRTraceValid = pReconstruction && m_pPasses->bBvhSpecularReady;
				// End of Code Modification - RT Reflections Ray Reconstruction
				// End of Code Modification - BVH Rough Reflection Blur
				// Code Modification - BVH Backend Diagnostics: Report spatial or temporal only when its output composes.
				bComposedHardware = bHardware || bHardwareRetry;
				if (pReconstruction && m_pPasses->bBvhSpecularReady)
					appliedDenoiser = pNrdResult ? 3 : (pReconstruction == m_pPasses->pRT_BVH_RECON ? 1 : GetBvhReflectionDenoiser()); // Code Modification - RT Reflections NRD Denoiser: effective mode
				// End of Code Modification - BVH Backend Diagnostics
				if (pReconstruction && !m_pPasses->bBvhSpecularReady)
					BvhReflectionComposePass(nullptr, pVoxelBase);
			}
			// End of Code Modification - BVH Reflection Denoiser
		}
	}
	// End of Code Modification - SVOGI Triangle Reflections Passes
	// Code Modification - Water Reflections: Inside the forced background compile, so a new water permutation never stalls the frame.
	if (!m_bTracingWaterVolume && !pRenderView->IsRecursive())
		UpdateWaterReflectionRayTrace(pRenderView);
	// End of Code Modification - Water Reflections
	// Code Modification - RT Reflections Hold: A frame that composed records where; a frame whose trace could not run keeps
	// the previous composition when HoldBvhReflection allows it. The prewarm off path does neither.
	if (s_rtReflectionsShaderPrewarm && !m_bTracingWaterVolume && !pRenderView->IsRecursive())
	{
		// Code Modification - RT Reflections Shader Prewarm Queue: A reflection that should trace but did not (or ran without
		// its Probe permutation) is waiting for its own shader; the prewarm holds its next submission.
		m_bvhReflectionShaderWaiting = (bTraceReflections && m_bvhGpu.bReady && (!m_pPasses->bBvhSpecularReady || m_bvhProbeDropComposed)
			&& bReflectionGainValid) // Code Modification - RT Reflections Voxel Readiness: a trace skipped for its zero gain waits for no shader
			|| m_bWaterReflectionShaderWaiting; // Code Modification - Water Reflections RT Prewarm: the visible water's own shader waits too
		// End of Code Modification - RT Reflections Shader Prewarm Queue
		if (m_pPasses->bBvhSpecularReady && m_bvhProbeDropComposed)
			m_bvhHoldFrame = -1; // a degraded composition replaces the kept one and is not kept itself
		// Code Modification - RT Reflections Compose In Shading: A skipped compose leaves no full resolution target to hold;
		// ComposePendingBvhSpecular records it again if the compose runs late.
		else if (m_pPasses->bBvhSpecularReady && m_pPasses->bBvhComposePending)
		{
			NoteBvhReflectionComposed(pRenderView);
			m_bvhHoldFrame = -1;
		}
		// End of Code Modification - RT Reflections Compose In Shading
		else if (m_pPasses->bBvhSpecularReady)
			NoteBvhReflectionComposed(pRenderView);
		else if (bTraceReflections && HoldBvhReflection(pRenderView))
			m_pPasses->bBvhSpecularReady = true;
	}
	// End of Code Modification - RT Reflections Hold
	// Code Modification - RT Reflections Ray Reconstruction: Every frame of the RR view, also when the trace did not run.
	if (bTraceReflections)
		BvhReflectionRayReconstructionGuides(bRRTraceValid);
	// End of Code Modification - RT Reflections Ray Reconstruction
	// Code Modification - RT Reflections Shader Prewarm: Restore the compile mode after the triangle reflection passes.
	if (bBvhForceAsyncCompiling)
		CRenderer::CV_r_shadersasynccompiling = bvhPrevAsyncCompiling;
	// End of Code Modification - RT Reflections Shader Prewarm
	ScreenDepthSpecularPass(); // Code Modification - Independent Indirect Lighting
	PublishReflectionStatus(bComposedHardware, appliedDenoiser); // Code Modification - Independent Indirect Lighting (RT Reflections Denoiser Status: applied mode)

	// Code Modification - BVH Backend Diagnostics: Log only on request so regular profiling excludes the I/O.
	static const bool bLogBvhBackend = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectionbackendlog") != nullptr;
	if (bLogBvhBackend && !m_bTracingWaterVolume && !pRenderView->IsRecursive() && IsBvhReflectionRequested())
	{
		const char* backend = m_pPasses->bBvhSpecularReady ? (bComposedHardware ? "DXR" : "software") : (pVoxelBase ? "voxel" : "probes");
		if (m_bvhHolding) // Code Modification - RT Reflections Hold: the previous composition is shown again
			backend = "held";
		const auto viewSize = pRenderView->GetRenderResolution();
		const auto* pTraceTarget = m_pPasses->pRT_BVH_TRACE.get();
		CryLogAlways("SVO BVH frame: render=%d view=%d backend=%s denoiser=%d viewSize=%ux%u traceSize=%dx%d",
			gRenDev->GetRenderFrameID(), pRenderView->GetFrameId(), backend, appliedDenoiser,
			viewSize.x, viewSize.y, pTraceTarget ? pTraceTarget->GetWidth() : 0, pTraceTarget ? pTraceTarget->GetHeight() : 0);
		// Code Modification - BVH Backend Diagnostics: Record scene readiness separately from pass composition.
		if ((pRenderView->GetFrameId() % 120) == 0)
			CryLogAlways("SVO BVH readiness: gpu=%d uploads=%u/%zu scene=%d specular=%g output=%d active=%d depthTrace=%g history=%d tree=%d freeze=%d shader=%d",
				m_bvhGpu.bReady, m_bvhGpu.numUploadedMeshes, m_texInfo.pBvhGeometry ? m_texInfo.pBvhGeometry->meshes.size() : size_t(0),
				m_texInfo.pBvhInstances != nullptr, e_svoTI_SpecularAmplifier, !!m_pPasses->m_tsSpec.pRT_FIN_OUT_0, e_svoTI_Active,
				e_svoTI_SSDepthTrace, GetScreenDepthTraceHistory() != nullptr, !!m_texInfo.pTexTree, m_texInfo.bSvoFreeze, m_pShader != nullptr);
		// End of Code Modification - BVH Backend Diagnostics
	}
	// End of Code Modification - BVH Backend Diagnostics

	const SRenderViewInfo& viewInfo = pRenderView->GetViewInfo(CCamera::eEye_Left);
	// Code Modification - BVH Reflection Temporal History: A skipped, disabled, or failed frame cannot seed history.
	if (!m_bTracingWaterVolume && m_pPasses->bvhHistoryFrame != pRenderView->GetFrameId())
		m_pPasses->bvhHistoryFrame = -1;

	{
		m_pPasses->previousViewProjection = viewInfo.cameraProjMatrix;
		m_pPasses->previousViewProjection.Transpose();
	}
	// Code Modification - RT Reflections NRD Denoiser: NRD motion vectors must not contain the projection jitter.
	if (!m_bTracingWaterVolume && !pRenderView->IsRecursive())
	{
		m_nrdPreviousViewProjection = viewInfo.viewMatrix * viewInfo.unjitteredProjMatrix;
		m_nrdPreviousViewProjection.Transpose();
	}
	// End of Code Modification - RT Reflections NRD Denoiser

	m_pRenderView = nullptr;
}

void CSvoRenderer::DemosaicPass(SSvoTargetsSet* pTS)
{
	// Code Modification - BVH Raster Diffuse: An incomplete diffuse chain must not reuse a previous frame.
	const bool isDiffuse = pTS == &m_pPasses->m_tsDiff;
	const bool diffuseSourceReady = m_pPasses->bVoxelDiffuseReady;
	if (isDiffuse)
		m_pPasses->bVoxelDiffuseReady = false;
	// End of Code Modification - BVH Raster Diffuse
	CSvoFullscreenPass& rp = pTS->passDemosaic;

	const char* szTechFinalName = "DemosaicPass";

	if (!e_svoTI_Active || !e_svoTI_Apply || !e_svoRender || !m_pShader || !pTS->pRT_ALD_0 || m_texInfo.bSvoFreeze || !m_texInfo.pTexTree)
		return;

	rp.SetTechnique(m_pShader, szTechFinalName, GetRunTimeFlags(pTS == &m_pPasses->m_tsDiff));
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);

	rp.SetRenderTarget(0, pTS->pRT_RGB_DEM_MIN_0);
	rp.SetRenderTarget(1, pTS->pRT_ALD_DEM_MIN_0);
	rp.SetRenderTarget(2, pTS->pRT_RGB_DEM_MAX_0);
	rp.SetRenderTarget(3, pTS->pRT_ALD_DEM_MAX_0);
	rp.SetRequireWorldPos(true);
	rp.SetRequirePerViewConstantBuffer(true);

	SetupCommonSamplers(rp);

	SetupSvoTexturesForRead(m_texInfo, rp, (e_svoTI_Active ? e_svoTI_NumberOfBounces : 0), 0, 0);

	SetupGBufferTextures(rp);

	rp.SetTexture(10, pTS->pRT_ALD_0);
	rp.SetTexture(11, pTS->pRT_RGB_0);

	rp.SetTexture(6, pTS->pRT_RGB_DEM_MIN_1);
	rp.SetTexture(9, pTS->pRT_ALD_DEM_MIN_1);
	rp.SetTexture(12, pTS->pRT_RGB_DEM_MAX_1);
	rp.SetTexture(13, pTS->pRT_ALD_DEM_MAX_1);

	rp.SetTexture(8, GetUtils().GetVelocityObjectRT(RenderView()));

	rp.BeginConstantUpdate();

	SetupCommonConstants(pTS, rp, pTS->pRT_ALD_0);

	const bool bExecuted = rp.Execute();
	if (isDiffuse)
		m_pPasses->bVoxelDiffuseReady = diffuseSourceReady && bExecuted; // Code Modification - BVH Raster Diffuse
}

template<class T>
void CSvoRenderer::SetupLightSources(PodArray<I3DEngine::SLightTI>& lightsTI, T& rp)
{
	const int nLightGroupsNum = 2;

	static CCryNameR paramNamesLightPos[nLightGroupsNum] =
	{
		CCryNameR("SVO_LightPos0"),
		CCryNameR("SVO_LightPos1"),
	};
	static CCryNameR paramNamesLightDir[nLightGroupsNum] =
	{
		CCryNameR("SVO_LightDir0"),
		CCryNameR("SVO_LightDir1"),
	};
	static CCryNameR paramNamesLightCol[nLightGroupsNum] =
	{
		CCryNameR("SVO_LightCol0"),
		CCryNameR("SVO_LightCol1"),
	};

	for (int g = 0; g < nLightGroupsNum; g++)
	{
		Vec4 LightPos[4];
		Vec4 LightDir[4];
		Vec4 LightCol[4];

		for (int x = 0; x < 4; x++)
		{
			int nId = g * 4 + x;

			LightPos[x] = (nId < lightsTI.Count()) ? lightsTI[nId].vPosR : Vec4(0, 0, 0, 0);
			LightDir[x] = (nId < lightsTI.Count()) ? lightsTI[nId].vDirF : Vec4(0, 0, 0, 0);
			LightCol[x] = (nId < lightsTI.Count()) ? lightsTI[nId].vCol : Vec4(0, 0, 0, 0);
		}

		rp.SetConstantArray(paramNamesLightPos[g], alias_cast<Vec4*>(&LightPos[0][0]), 4);
		rp.SetConstantArray(paramNamesLightDir[g], alias_cast<Vec4*>(&LightDir[0][0]), 4);
		rp.SetConstantArray(paramNamesLightCol[g], alias_cast<Vec4*>(&LightCol[0][0]), 4);
	}
}

void CSvoRenderer::SetupNodesForUpdate(int& nNodesForUpdateStartIndex, PodArray<I3DEngine::SSvoNodeInfo>& arrNodesForUpdate, CSvoComputePass& rp)
{
	static CCryNameR paramNames[SVO_MAX_NODE_GROUPS] =
	{
		CCryNameR("SVO_NodesForUpdate0"),
		CCryNameR("SVO_NodesForUpdate1"),
		CCryNameR("SVO_NodesForUpdate2"),
		CCryNameR("SVO_NodesForUpdate3"),
	};

	for (int g = 0; g < SVO_MAX_NODE_GROUPS; g++)
	{
		Vec4 matVal[4];

		for (int x = 0; x < 4; x++)
		{
			for (int y = 0; y < 4; y++)
			{
				int nId = nNodesForUpdateStartIndex + g * 16 + x * 4 + y;
				matVal[x][y] = 0.1f + ((nId < arrNodesForUpdate.Count()) ? arrNodesForUpdate[nId].nAtlasOffset : -2);

				if (nId < arrNodesForUpdate.Count())
				{
					float fNodeSize = arrNodesForUpdate[nId].wsBox.GetSize().x;

					if (e_svoDebug == 8)
						gRenDev->GetIRenderAuxGeom()->DrawAABB(arrNodesForUpdate[nId].wsBox, 0, ColorF(fNodeSize == 4.f, fNodeSize == 8.f, fNodeSize == 16.f), eBBD_Faceted);
				}
			}
		}

		rp.SetConstantArray(paramNames[g], &matVal[0], 4);
	}

	nNodesForUpdateStartIndex += 4 * 4 * SVO_MAX_NODE_GROUPS;
}

template<class T>
void CSvoRenderer::SetupSvoTexturesForRead(I3DEngine::SSvoStaticTexInfo& texInfo, T& rp, int nStage, int nStageOpa, int nStageNorm)
{
	rp.SetTexture(0, (static_cast<CTexture*>(texInfo.pTexTree.get())));

	rp.SetTexture(1, CRendererResources::s_ptexWhite3D);

	#ifdef FEATURE_SVO_GI_ALLOW_HQ

	if (nStage == 0)
		rp.SetTexture(1, vp_RGB0.nTexId == 0 ? CRendererResources::s_ptexWhite3D : CTexture::GetByID(vp_RGB0.nTexId));
	else if (nStage == 1)
		rp.SetTexture(1, vp_RGB1.nTexId == 0 ? CRendererResources::s_ptexWhite3D : CTexture::GetByID(vp_RGB1.nTexId));
	else if (nStage == 2)
		rp.SetTexture(1, vp_RGB2.nTexId == 0 ? CRendererResources::s_ptexWhite3D : CTexture::GetByID(vp_RGB2.nTexId));
	else if (nStage == 3)
		rp.SetTexture(1, vp_RGB3.nTexId == 0 ? CRendererResources::s_ptexWhite3D : CTexture::GetByID(vp_RGB3.nTexId));
	else if (nStage == 4)
		rp.SetTexture(1, vp_RGB4.nTexId == 0 ? CRendererResources::s_ptexWhite3D : CTexture::GetByID(vp_RGB4.nTexId));

	if (nStageNorm == 0)
		rp.SetTexture(2, vp_NORM.nTexId == 0 ? CRendererResources::s_ptexWhite3D : CTexture::GetByID(vp_NORM.nTexId));

	#endif


	if (nStageOpa == 0)
	{
		CTexture* pTexOpac = static_cast<CTexture*>(texInfo.pTexOpac.get());
		rp.SetTexture(3, !pTexOpac ? CRendererResources::s_ptexWhite3D : pTexOpac);
	}
	#ifdef FEATURE_SVO_GI_ALLOW_HQ

	else if (nStageOpa == 1)
		rp.SetTexture(3, vp_RGB4.nTexId == 0 ? CRendererResources::s_ptexWhite3D : CTexture::GetByID(vp_RGB4.nTexId));

	// set tris pool, each voxel contain start triangle id and tris num
	if (texInfo.pTexTris)
	{
		rp.SetTexture(17, static_cast<CTexture*>(texInfo.pTexTris.get()));
	}

	if (texInfo.pGlobalSpecCM)
		rp.SetTexture(6, static_cast<CTexture*>(texInfo.pGlobalSpecCM.get()));

	CTexture* pTexRgb0 = static_cast<CTexture*>(texInfo.pTexRgb0.get());
	if (CTexture::IsTextureExist(pTexRgb0))
		rp.SetTexture(25, pTexRgb0);

	#endif
}

void CSvoRenderer::CheckAllocateRT(bool bSpecPass)
{
	auto screenResolution = Vec2i(CRendererResources::s_renderWidth, CRendererResources::s_renderHeight);
	int nWidth = screenResolution.x;
	int nHeight = screenResolution.y;

	int nResScaleBase = max(e_svoTI_ResScaleBase + e_svoTI_LowSpecMode, 1);
	int resScaleSpec = max(e_svoTI_ResScaleSpecular + e_svoTI_LowSpecMode, 1);

	int nInW = (nWidth / nResScaleBase);
	int nInH = (nHeight / nResScaleBase);
#ifdef FEATURE_SVO_GI_ALLOW_HQ
	int nDownscaleAir = max(e_svoTI_ResScaleAir + e_svoTI_LowSpecMode, 1);
	int nAirW = (nWidth / nDownscaleAir);
	int nAirH = (nHeight / nDownscaleAir);
#endif

	int specW = (nWidth / resScaleSpec);
	int specH = (nHeight / resScaleSpec);

	SSvoTargetsSet& tsDiff = m_pPasses->m_tsDiff;
	SSvoTargetsSet& tsSpec = m_pPasses->m_tsSpec;

	if (!bSpecPass)
	{
		CheckCreateUpdateRT(tsDiff.pRT_ALD_0, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_DIFF_ALD");
		CheckCreateUpdateRT(tsDiff.pRT_ALD_1, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_DIFF_ALD");
		CheckCreateUpdateRT(tsDiff.pRT_RGB_0, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_DIFF_RGB");
		CheckCreateUpdateRT(tsDiff.pRT_RGB_1, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_DIFF_RGB");
	}
	else
	{
		CheckCreateUpdateRT(tsSpec.pRT_ALD_0, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_SPEC_ALD");
		CheckCreateUpdateRT(tsSpec.pRT_ALD_1, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_SPEC_ALD");
		CheckCreateUpdateRT(tsSpec.pRT_RGB_0, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_SPEC_RGB");
		CheckCreateUpdateRT(tsSpec.pRT_RGB_1, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_SPEC_RGB");
	}

	if (!bSpecPass)
	{
	#ifdef FEATURE_SVO_GI_ALLOW_HQ
		if (e_svoTI_Troposphere_Active)
		{
			CheckCreateUpdateRT(m_pRT_NID_0, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_NID");
			CheckCreateUpdateRT(m_pRT_AIR_MIN, nAirW, nAirH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_AIR_MIN");
			CheckCreateUpdateRT(m_pRT_AIR_MAX, nAirW, nAirH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_AIR_MAX");
		}
		if (e_svoTI_ShadowsFromSun || e_svoTI_SpecularFromDiffuse)
		{
			CheckCreateUpdateRT(m_pRT_SHAD_MIN_MAX, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_SHAD_MIN_MAX");
			CheckCreateUpdateRT(m_pRT_SHAD_FIN_0, nWidth, nHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_SHAD_FIN");
			CheckCreateUpdateRT(m_pRT_SHAD_FIN_1, nWidth, nHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_SHAD_FIN");
		}
	#endif

		CheckCreateUpdateRT(tsDiff.pRT_RGB_DEM_MIN_0, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_DIFF_FIN_RGB_MIN");
		CheckCreateUpdateRT(tsDiff.pRT_ALD_DEM_MIN_0, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_DIFF_FIN_ALD_MIN");
		CheckCreateUpdateRT(tsDiff.pRT_RGB_DEM_MAX_0, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_DIFF_FIN_RGB_MAX");
		CheckCreateUpdateRT(tsDiff.pRT_ALD_DEM_MAX_0, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_DIFF_FIN_ALD_MAX");
		CheckCreateUpdateRT(tsDiff.pRT_RGB_DEM_MIN_1, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_DIFF_FIN_RGB_MIN");
		CheckCreateUpdateRT(tsDiff.pRT_ALD_DEM_MIN_1, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_DIFF_FIN_ALD_MIN");
		CheckCreateUpdateRT(tsDiff.pRT_RGB_DEM_MAX_1, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_DIFF_FIN_RGB_MAX");
		CheckCreateUpdateRT(tsDiff.pRT_ALD_DEM_MAX_1, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_DIFF_FIN_ALD_MAX");

		CheckCreateUpdateRT(tsDiff.pRT_FIN_OUT_0, nWidth, nHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_FIN_DIFF_OUT");
		CheckCreateUpdateRT(tsDiff.pRT_FIN_OUT_1, nWidth, nHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_FIN_DIFF_OUT");
	}
	else
	{
		CheckCreateUpdateRT(tsSpec.pRT_RGB_DEM_MIN_0, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_SPEC_FIN_RGB_MIN");
		CheckCreateUpdateRT(tsSpec.pRT_ALD_DEM_MIN_0, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_SPEC_FIN_ALD_MIN");
		CheckCreateUpdateRT(tsSpec.pRT_RGB_DEM_MAX_0, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_SPEC_FIN_RGB_MAX");
		CheckCreateUpdateRT(tsSpec.pRT_ALD_DEM_MAX_0, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_SPEC_FIN_ALD_MAX");
		CheckCreateUpdateRT(tsSpec.pRT_RGB_DEM_MIN_1, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_SPEC_FIN_RGB_MIN");
		CheckCreateUpdateRT(tsSpec.pRT_ALD_DEM_MIN_1, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_SPEC_FIN_ALD_MIN");
		CheckCreateUpdateRT(tsSpec.pRT_RGB_DEM_MAX_1, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_SPEC_FIN_RGB_MAX");
		CheckCreateUpdateRT(tsSpec.pRT_ALD_DEM_MAX_1, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_SPEC_FIN_ALD_MAX");

		CheckCreateUpdateRT(tsSpec.pRT_FIN_OUT_0, nWidth, nHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_FIN_SPEC_OUT");
		CheckCreateUpdateRT(tsSpec.pRT_FIN_OUT_1, nWidth, nHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_FIN_SPEC_OUT");
	}

	if (!bSpecPass)
	{
		// swap ping-pong RT
		std::swap(tsDiff.pRT_ALD_0, tsDiff.pRT_ALD_1);
		std::swap(tsDiff.pRT_RGB_0, tsDiff.pRT_RGB_1);
		std::swap(tsDiff.pRT_RGB_DEM_MIN_0, tsDiff.pRT_RGB_DEM_MIN_1);
		std::swap(tsDiff.pRT_ALD_DEM_MIN_0, tsDiff.pRT_ALD_DEM_MIN_1);
		std::swap(tsDiff.pRT_RGB_DEM_MAX_0, tsDiff.pRT_RGB_DEM_MAX_1);
		std::swap(tsDiff.pRT_ALD_DEM_MAX_0, tsDiff.pRT_ALD_DEM_MAX_1);
		std::swap(tsDiff.pRT_FIN_OUT_0, tsDiff.pRT_FIN_OUT_1);
	}
	else
	{
		std::swap(tsSpec.pRT_ALD_0, tsSpec.pRT_ALD_1);
		std::swap(tsSpec.pRT_RGB_0, tsSpec.pRT_RGB_1);
		std::swap(tsSpec.pRT_RGB_DEM_MIN_0, tsSpec.pRT_RGB_DEM_MIN_1);
		std::swap(tsSpec.pRT_ALD_DEM_MIN_0, tsSpec.pRT_ALD_DEM_MIN_1);
		std::swap(tsSpec.pRT_RGB_DEM_MAX_0, tsSpec.pRT_RGB_DEM_MAX_1);
		std::swap(tsSpec.pRT_ALD_DEM_MAX_0, tsSpec.pRT_ALD_DEM_MAX_1);
		std::swap(tsSpec.pRT_FIN_OUT_0, tsSpec.pRT_FIN_OUT_1);
	}

	if (!bSpecPass)
	{
	#ifdef FEATURE_SVO_GI_ALLOW_HQ
		std::swap(m_pRT_SHAD_FIN_0, m_pRT_SHAD_FIN_1);
	#endif
	}
}

size_t CSvoRenderer::GetAllocatedMemory()
{
	size_t sizeSum = 0;

	SSvoTargetsSet& tsDiff = m_pPasses->m_tsDiff;
	SSvoTargetsSet& tsSpec = m_pPasses->m_tsSpec;

	if (tsDiff.pRT_ALD_0.get()) sizeSum += tsDiff.pRT_ALD_0->GetActualSize();
	if (tsDiff.pRT_ALD_1.get()) sizeSum += tsDiff.pRT_ALD_1->GetActualSize();
	if (tsDiff.pRT_RGB_0.get()) sizeSum += tsDiff.pRT_RGB_0->GetActualSize();
	if (tsDiff.pRT_RGB_1.get()) sizeSum += tsDiff.pRT_RGB_1->GetActualSize();

	if (tsSpec.pRT_ALD_0.get()) sizeSum += tsSpec.pRT_ALD_0->GetActualSize();
	if (tsSpec.pRT_ALD_1.get()) sizeSum += tsSpec.pRT_ALD_1->GetActualSize();
	if (tsSpec.pRT_RGB_0.get()) sizeSum += tsSpec.pRT_RGB_0->GetActualSize();
	if (tsSpec.pRT_RGB_1.get()) sizeSum += tsSpec.pRT_RGB_1->GetActualSize();

#ifdef FEATURE_SVO_GI_ALLOW_HQ
	if (m_pRT_NID_0  .get()) sizeSum += m_pRT_NID_0  ->GetActualSize();
	if (m_pRT_AIR_MIN.get()) sizeSum += m_pRT_AIR_MIN->GetActualSize();
	if (m_pRT_AIR_MAX.get()) sizeSum += m_pRT_AIR_MAX->GetActualSize();

	if (m_pRT_SHAD_MIN_MAX.get()) sizeSum += m_pRT_SHAD_MIN_MAX->GetActualSize();
	if (m_pRT_SHAD_FIN_0  .get()) sizeSum += m_pRT_SHAD_FIN_0  ->GetActualSize();
	if (m_pRT_SHAD_FIN_1  .get()) sizeSum += m_pRT_SHAD_FIN_1  ->GetActualSize();
#endif

	if (tsDiff.pRT_RGB_DEM_MIN_0.get()) sizeSum += tsDiff.pRT_RGB_DEM_MIN_0->GetActualSize();
	if (tsDiff.pRT_ALD_DEM_MIN_0.get()) sizeSum += tsDiff.pRT_ALD_DEM_MIN_0->GetActualSize();
	if (tsDiff.pRT_RGB_DEM_MAX_0.get()) sizeSum += tsDiff.pRT_RGB_DEM_MAX_0->GetActualSize();
	if (tsDiff.pRT_ALD_DEM_MAX_0.get()) sizeSum += tsDiff.pRT_ALD_DEM_MAX_0->GetActualSize();
	if (tsDiff.pRT_RGB_DEM_MIN_1.get()) sizeSum += tsDiff.pRT_RGB_DEM_MIN_1->GetActualSize();
	if (tsDiff.pRT_ALD_DEM_MIN_1.get()) sizeSum += tsDiff.pRT_ALD_DEM_MIN_1->GetActualSize();
	if (tsDiff.pRT_RGB_DEM_MAX_1.get()) sizeSum += tsDiff.pRT_RGB_DEM_MAX_1->GetActualSize();
	if (tsDiff.pRT_ALD_DEM_MAX_1.get()) sizeSum += tsDiff.pRT_ALD_DEM_MAX_1->GetActualSize();

	if (tsDiff.pRT_FIN_OUT_0.get()) sizeSum += tsDiff.pRT_FIN_OUT_0->GetActualSize();
	if (tsDiff.pRT_FIN_OUT_1.get()) sizeSum += tsDiff.pRT_FIN_OUT_1->GetActualSize();

	if (tsSpec.pRT_RGB_DEM_MIN_0.get()) sizeSum += tsSpec.pRT_RGB_DEM_MIN_0->GetActualSize();
	if (tsSpec.pRT_ALD_DEM_MIN_0.get()) sizeSum += tsSpec.pRT_ALD_DEM_MIN_0->GetActualSize();
	if (tsSpec.pRT_RGB_DEM_MAX_0.get()) sizeSum += tsSpec.pRT_RGB_DEM_MAX_0->GetActualSize();
	if (tsSpec.pRT_ALD_DEM_MAX_0.get()) sizeSum += tsSpec.pRT_ALD_DEM_MAX_0->GetActualSize();
	if (tsSpec.pRT_RGB_DEM_MIN_1.get()) sizeSum += tsSpec.pRT_RGB_DEM_MIN_1->GetActualSize();
	if (tsSpec.pRT_ALD_DEM_MIN_1.get()) sizeSum += tsSpec.pRT_ALD_DEM_MIN_1->GetActualSize();
	if (tsSpec.pRT_RGB_DEM_MAX_1.get()) sizeSum += tsSpec.pRT_RGB_DEM_MAX_1->GetActualSize();
	if (tsSpec.pRT_ALD_DEM_MAX_1.get()) sizeSum += tsSpec.pRT_ALD_DEM_MAX_1->GetActualSize();

	if (tsSpec.pRT_FIN_OUT_0.get()) sizeSum += tsSpec.pRT_FIN_OUT_0->GetActualSize();
	if (tsSpec.pRT_FIN_OUT_1.get()) sizeSum += tsSpec.pRT_FIN_OUT_1->GetActualSize();

	return sizeSum;
}

bool CSvoRenderer::IsShaderItemUsedForVoxelization(SShaderItem& rShaderItem, IRenderNode* pRN)
{
	CShader* pS = (CShader*)rShaderItem.m_pShader;

	// skip some objects marked by level designer
	//	if(pRN && pRN->IsRenderNode() && pRN->GetIntegrationType())
	//	return false;

	// skip transparent meshes except decals
	//	CShaderResources* pR = (CShaderResources*)rShaderItem.m_pShaderResources;
	//	if((pR->Opacity() != 1.f) && !(pS->GetFlags()&EF_DECAL))
	//	return false;

	// skip windows
	if (pS && pS->GetShaderType() == eST_Glass)
		return false;

	// skip water
	if (pS && pS->GetShaderType() == eST_Water)
		return false;

	// skip outdoor vegetations
	//	(fog not working) if(pS->GetShaderType() == eST_Vegetation && pRN->IsRenderNode() && !pRN->GetEntityVisArea())
	//	return false;

	return true;
}

inline Vec3 SVO_StringToVector(const char* str)
{
	Vec3 vTemp(0, 0, 0);
	float x, y, z;
	if (sscanf(str, "%f,%f,%f", &x, &y, &z) == 3)
	{
		vTemp(x, y, z);
	}
	else
	{
		vTemp(0, 0, 0);
	}
	return vTemp;
}

void CSvoRenderer::FillForwardParams(SForwardParams& svogiParams, bool enable) const
{
	if (enable)
	{
		svogiParams.IntegrationMode.x = 1.f - e_svoTI_HighGlossOcclusion;

		float fModeFin = 0;
		int nModeGI = GetIntegratioMode();

		if (nModeGI == 0 && GetUseLightProbes())
		{
			// AO modulates diffuse and specular
			fModeFin = 0;
		}
		else if (nModeGI <= 1)
		{
			// GI replaces diffuse and modulates specular
			fModeFin = 1.f;
		}
		// Code Modification - SVOGI Triangle Reflections Mode: For the lighting shaders mode 3 is mode 2: diffuse and
		// specular both come from the GI targets. Without this, mode 3 would fall through and switch the GI off.
		else if (nModeGI >= 2)
		{
			// GI replaces diffuse and specular
			fModeFin = 2.f;
		}

		svogiParams.IntegrationMode.y = fModeFin;
		svogiParams.IntegrationMode.z = e_svoDVR ? (float)e_svoDVR : ((m_texInfo.bSvoReady && e_svoTI_NumberOfBounces) ? e_svoTI_SpecularAmplifier : 0);
		// Code Modification - RT Reflections Voxel Readiness: Same as the tiled pass (SvoParams4), for hair and forward surfaces.
		if (!e_svoDVR && IsBvhReflectionVoxelWarming())
			svogiParams.IntegrationMode.z = e_svoTI_SpecularAmplifier;
		// End of Code Modification - RT Reflections Voxel Readiness
		// Code Modification - Probe GI Specular Occlusion: Forward passes (hair, transparents, eye) keep the original probe specular
		// for now: mode 3 there leaves z at 0, so ApplyGI skips the occlusion and the GI base below. Only the tiled deferred pass
		// (SvoParams4) sets them.
		if (fModeFin == 3.0f)
			svogiParams.IntegrationMode.z = 0.0f;
		// End of Code Modification - Probe GI Specular Occlusion
		svogiParams.IntegrationMode.w = e_svoTI_SkyColorMultiplier;
	}
	else
	{
		// turning off by parameters.
		svogiParams.IntegrationMode = Vec4(0.0f, -1.0f, 0.0f, 0.0f);
	}
}

bool CSvoRenderer::SetShaderParameters(float*& pSrc, uint32 paramType, UFloat4* sData)
{
	bool bRes = true;

	CSvoRenderer* pSR = CSvoRenderer::GetInstance();

	if (!pSR)
	{
		if (paramType == ECGP_PB_SvoParams4)
		{
			// SvoParams4 is used by forward tiled shaders even if GI is disabled, it contains info about GI mode and also is GI active or not
			sData[0].f[0] = 0;
			sData[0].f[1] = -1.f;
			sData[0].f[2] = 0;
			sData[0].f[3] = 0;
			return true;
		}

		return false;
	}

	switch (paramType)
	{
	case ECGP_PB_SvoViewProj0:
	case ECGP_PB_SvoViewProj1:
	case ECGP_PB_SvoViewProj2:
		{
			pSrc = pSR->m_mGpuVoxViewProj[((paramType) - ECGP_PB_SvoViewProj0)].GetData();
			break;
		}

	case ECGP_PB_SvoNodesForUpdate0:
	case ECGP_PB_SvoNodesForUpdate1:
	case ECGP_PB_SvoNodesForUpdate2:
	case ECGP_PB_SvoNodesForUpdate3:
	case ECGP_PB_SvoNodesForUpdate4:
	case ECGP_PB_SvoNodesForUpdate5:
	case ECGP_PB_SvoNodesForUpdate6:
	case ECGP_PB_SvoNodesForUpdate7:
		{
			pSrc = &(pSR->m_arrNodesForUpdate[((paramType) - ECGP_PB_SvoNodesForUpdate0)][0][0]);
			break;
		}

	case ECGP_PB_SvoNodeBoxWS:
		{
			sData[0].f[0] = pSR->m_wsOffset.x;
			sData[0].f[1] = pSR->m_wsOffset.y;
			sData[0].f[2] = pSR->m_wsOffset.z;
			sData[0].f[3] = pSR->m_wsOffset.w;
			break;
		}

	case ECGP_PB_SvoNodeBoxTS:
		{
			sData[0].f[0] = pSR->m_tcOffset.x;
			sData[0].f[1] = pSR->m_tcOffset.y;
			sData[0].f[2] = pSR->m_tcOffset.z;
			sData[0].f[3] = pSR->m_tcOffset.w;
			break;
		}

	case ECGP_PB_SvoTreeSettings0:
		{
			sData[0].f[0] = (float)gEnv->p3DEngine->GetTerrainSize();
			sData[0].f[1] = pSR->e_svoMinNodeSize;
			sData[0].f[2] = (float)pSR->m_texInfo.nBrickSize;
			sData[0].f[3] = (float)pSR->e_svoVoxelPoolResolution;
			break;
		}

	case ECGP_PB_SvoTreeSettings1:
		{
			sData[0].f[0] = pSR->e_svoMaxNodeSize;
			// Code Modification - RT Reflection Glossy Blur: y = smoothness every ray traced receiver traces at least (0 = off). A
			// batch parameter, so the ray generation, hit shading and every denoiser pass read the same value.
			// Code Modification - RT Reflection Glossy Blur Denoiser Scope: 0 under denoiser 3 so NRD keeps the real roughness.
			sData[0].f[1] = pSR->UsesGlossyBlur() ? clamp_tpl(pSR->e_svoTI_BVH_GlossyBlurSmoothness, 0.5f, 1.0f) : 0.0f;
			// End of Code Modification - RT Reflection Glossy Blur
			sData[0].f[2] = pSR->e_svoTI_Troposphere_CloudGen_FreqStep;
			sData[0].f[3] = pSR->e_svoTI_Troposphere_Density;
			break;
		}

	case ECGP_PB_SvoTreeSettings2:
		{
			sData[0].f[0] = pSR->e_svoTI_Troposphere_Ground_Height;
			sData[0].f[1] = pSR->e_svoTI_Troposphere_Layer0_Height;
			sData[0].f[2] = pSR->e_svoTI_Troposphere_Layer1_Height;
			sData[0].f[3] = pSR->e_svoTI_Troposphere_CloudGen_Height;
			break;
		}

	case ECGP_PB_SvoTreeSettings3:
		{
			sData[0].f[0] = pSR->e_svoTI_Troposphere_CloudGen_Freq;
			sData[0].f[1] = pSR->e_svoTI_Troposphere_CloudGen_Scale;
			sData[0].f[2] = pSR->e_svoTI_Troposphere_CloudGenTurb_Freq;
			sData[0].f[3] = pSR->e_svoTI_Troposphere_CloudGenTurb_Scale;
			break;
		}

	case ECGP_PB_SvoTreeSettings4:
		{
			sData[0].f[0] = pSR->e_svoTI_Troposphere_Layer0_Rand;
			sData[0].f[1] = pSR->e_svoTI_Troposphere_Layer1_Rand;
			sData[0].f[2] = pSR->e_svoTI_Troposphere_Layer0_Dens;
			sData[0].f[3] = pSR->e_svoTI_Troposphere_Layer1_Dens;
			break;
		}

	case ECGP_PB_SvoTreeSettings5:
		{
			sData[0].f[0] = pSR->e_svoTI_PortalsInject;
			sData[0].f[1] = pSR->e_svoTI_PortalsDeform;
			sData[0].f[2] = pSR->m_texInfo.vSkyColorTop.x;
			sData[0].f[3] = pSR->m_texInfo.vSkyColorTop.y;
			break;
		}

	case ECGP_PB_SvoParams0:
		{
			sData[0].f[0] = 1.f / max(pSR->e_svoTI_ShadowsSoftness, 0.01f);
			sData[0].f[1] = pSR->e_svoTI_Diffuse_Spr;
			sData[0].f[2] = pSR->e_svoTI_DiffuseBias;

			float fDepth = 0;
			float nWS = pSR->m_texInfo.vSvoOriginAndSize.w;
			while (nWS > pSR->e_svoMinNodeSize)
			{
				nWS /= 2;
				fDepth++;
			}
			sData[0].f[3] = 0.1f + fDepth;

			break;
		}

	case ECGP_PB_SvoParams1:
		{
			// diffuse
			sData[0].f[0] = 1.f / (pSR->e_svoTI_DiffuseConeWidth + 0.00001f);
			sData[0].f[1] = pSR->e_svoTI_ConeMaxLength;
			sData[0].f[2] = 1.f / max(pSR->e_svoTI_SSDepthTrace, 0.01f);
			sData[0].f[3] = (pSR->m_texInfo.bSvoReady && pSR->e_svoTI_NumberOfBounces) ? pSR->e_svoTI_DiffuseAmplifier : 0;
			break;
		}

	case ECGP_PB_SvoParams2:
		{
			// inject
			sData[0].f[0] = pSR->e_svoTI_InjectionMultiplier;
			sData[0].f[1] = 1.f / max(pSR->e_svoTI_PropagationBooster, 0.001f);
			sData[0].f[2] = pSR->e_svoTI_Saturation;
			sData[0].f[3] = pSR->e_svoTI_TranslucentBrightness;
			break;
		}

	case ECGP_PB_SvoParams3:
		{
			// specular params
			sData[0].f[0] = pSR->e_svoTI_Specular_Sev;
			sData[0].f[1] = pSR->m_texInfo.vSkyColorTop.z;
			sData[0].f[2] = pSR->e_svoTI_Troposphere_Brightness * pSR->e_svoTI_Troposphere_Active;
			sData[0].f[3] = (pSR->m_texInfo.bSvoReady && pSR->e_svoTI_NumberOfBounces) ? pSR->e_svoTI_SpecularAmplifier : 0;
			break;
		}

	case ECGP_PB_SvoParams4:
		{
			// LOD & sky color
			sData[0].f[0] = 1.f - pSR->e_svoTI_HighGlossOcclusion;

			float fModeFin = 0;
			int nModeGI = CSvoRenderer::GetInstance()->GetIntegratioMode();

			if (nModeGI == 0 && CSvoRenderer::GetInstance()->GetUseLightProbes())
			{
				// AO modulates diffuse and specular
				fModeFin = 0;
			}
			else if (nModeGI <= 1)
			{
				// GI replaces diffuse and modulates specular
				fModeFin = 1.f;
			}
			// Code Modification - SVOGI Triangle Reflections Mode: For the lighting shaders mode 3 is mode 2: diffuse and
			// specular both come from the GI targets. Without this, mode 3 would fall through and switch the GI off.
			else if (nModeGI >= 2)
			{
				// GI replaces diffuse and specular
				fModeFin = 2.f;
			}

			sData[0].f[1] = pSR->IsActive() ? fModeFin : -1.f;
			sData[0].f[2] = pSR->e_svoDVR ? (float)pSR->e_svoDVR : ((pSR->m_texInfo.bSvoReady && pSR->e_svoTI_NumberOfBounces) ? pSR->e_svoTI_SpecularAmplifier : 0);
			// Code Modification - RT Reflections Voxel Readiness: In r_GI 2 the probe specular under the traced reflection is scaled
			// by this value, so while the tree streamed everything the trace did not cover (rough surfaces, held frames) was black.
			if (!pSR->e_svoDVR && pSR->IsBvhReflectionVoxelWarming())
				sData[0].f[2] = pSR->e_svoTI_SpecularAmplifier;
			// End of Code Modification - RT Reflections Voxel Readiness
			// Code Modification - Probe GI Specular Occlusion: Mode 3 never read z (the SVOGI specular amplifier of mode 1), so for the
			// tiled deferred pass it tells ApplyGI that a GI (r_GI 3-5) lights the pixel. Bit 1 occludes the environment probe specular
			// by the GI diffuse; bit 2, read only with ray traced reflections resolved, puts the GI under the traced reflection and
			// skips the cubemap sampling. Mode 3 with GI off (r_GI 0 with reflections) has no GI diffuse and keeps z at 0, the original.
			if (fModeFin == 3.0f)
				sData[0].f[2] = pSR->m_texInfo.pProbeGILights ? 3.0f : 0.0f;
			// End of Code Modification - Probe GI Specular Occlusion
			sData[0].f[3] = pSR->e_svoTI_SkyColorMultiplier;
			break;
		}

	case ECGP_PB_SvoParams5:
		{
			// sky color
			sData[0].f[0] = pSR->e_svoTI_EmissiveMultiplier;
			sData[0].f[1] = (float)pSR->m_nCurPropagationPassID;
			sData[0].f[2] = pSR->e_svoTI_NumberOfBounces - 1.f;
			sData[0].f[3] = pSR->m_texInfo.fGlobalSpecCM_Mult;
			break;
		}

	case ECGP_PB_SvoParams6:
		{
			sData[0].f[0] = pSR->e_svoTI_PointLightsMultiplier;
			sData[0].f[1] = pSR->m_texInfo.vSvoOriginAndSize.x;
			sData[0].f[2] = pSR->e_svoTI_MinReflectance;
			sData[0].f[3] = pSR->m_texInfo.vSvoOriginAndSize.y;
			break;
		}

	case ECGP_PB_SvoParams7:
		{
			sData[0].f[0] = pSR->e_svoTI_AnalyticalOccludersRange;
			sData[0].f[1] = pSR->e_svoTI_AnalyticalOccludersSoftness;
			sData[0].f[2] = pSR->m_texInfo.vSvoOriginAndSize.z;
			sData[0].f[3] = pSR->m_texInfo.vSvoOriginAndSize.w;
			break;
		}

	case ECGP_PB_SvoParams8:
		{
			sData[0].f[0] = pSR->e_svoTI_VoxelOpacityMultiplier;
			sData[0].f[1] = pSR->e_svoTI_SkyLightBottomMultiplier;
			sData[0].f[2] = pSR->e_svoTI_PointLightsBias;
			sData[0].f[3] = 0;
			break;
		}

	case ECGP_PB_SvoParams9:
		{
			sData[0].f[0] = pSR->e_svoTI_RT_MaxDistRay;
			sData[0].f[1] = pSR->e_svoTI_RT_MaxDistCam;
			sData[0].f[2] = pSR->e_svoTI_RT_MinGloss;
			sData[0].f[3] = pSR->e_svoTI_RT_MinRefl;
			break;
		}

	default:
		bRes = false;
	}

	return bRes;
}

void CSvoRenderer::DebugDrawStats(const RPProfilerStats* pBasicStats, float& ypos, const float ystep, float xposms)
{
	ColorF color = Col_Yellow;
	const EDrawTextFlags txtFlags = (EDrawTextFlags)(eDrawText_2D | eDrawText_800x600 | eDrawText_FixedSize | eDrawText_Monospace);

	#define SVO_Draw2dLabel(labelName)                                                                                                             \
	  IRenderAuxText::Draw2dLabel(60, ypos += ystep, 2, &color.r, false, (const char*)(((const char*)( # labelName)) + 10));                       \
	  if (pBasicStats[labelName].gpuTimeMax > 0.01)                                                                                                \
	    IRenderAuxText::Draw2dLabelEx(xposms, ypos, 2, color, txtFlags, "%5.2f Aver=%5.2f Max=%5.2f",                                              \
	                                  pBasicStats[labelName].gpuTime, pBasicStats[labelName].gpuTimeSmoothed, pBasicStats[labelName].gpuTimeMax);  \
	  else                                                                                                                                         \
	    IRenderAuxText::Draw2dLabelEx(xposms, ypos, 2, color, txtFlags, "%5.2f", pBasicStats[labelName].gpuTime);                                  \

	SVO_Draw2dLabel(eRPPSTATS_TI_INJECT_CLEAR);
	SVO_Draw2dLabel(eRPPSTATS_TI_VOXELIZE);
	SVO_Draw2dLabel(eRPPSTATS_TI_INJECT_AIR);
	SVO_Draw2dLabel(eRPPSTATS_TI_INJECT_LIGHT);
	SVO_Draw2dLabel(eRPPSTATS_TI_INJECT_REFL0);
	SVO_Draw2dLabel(eRPPSTATS_TI_INJECT_REFL1);
	SVO_Draw2dLabel(eRPPSTATS_TI_INJECT_DYNL);
	SVO_Draw2dLabel(eRPPSTATS_TI_NID_DIFF);
	SVO_Draw2dLabel(eRPPSTATS_TI_GEN_DIFF);
	SVO_Draw2dLabel(eRPPSTATS_TI_GEN_SPEC);
	SVO_Draw2dLabel(eRPPSTATS_TI_GEN_AIR);
	SVO_Draw2dLabel(eRPPSTATS_TI_DEMOSAIC_DIFF);
	SVO_Draw2dLabel(eRPPSTATS_TI_DEMOSAIC_SPEC);
	SVO_Draw2dLabel(eRPPSTATS_TI_UPSCALE_DIFF);
	SVO_Draw2dLabel(eRPPSTATS_TI_UPSCALE_SPEC);
}

uint64 CSvoRenderer::GetRunTimeFlags(bool bDiffuseMode, bool bPixelShader)
{
	uint64 rtFlags = 0;

	if (e_svoTI_LowSpecMode > 0) // simplify shaders
		rtFlags |= g_HWSR_MaskBit[HWSR_SAMPLE0];

	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	if (m_texInfo.pGlobalSpecCM && GetIntegratioMode()) // use global env CM
		rtFlags |= g_HWSR_MaskBit[HWSR_SAMPLE1];
	#endif

	if (e_svoTI_Troposphere_Active) // compute air lighting as well
		rtFlags |= g_HWSR_MaskBit[HWSR_SAMPLE2];

	if (e_svoTI_Diffuse_Cache) // use pre-baked lighting
		rtFlags |= g_HWSR_MaskBit[HWSR_SAMPLE3];

	if (bDiffuseMode) // diffuse or specular rendering
		rtFlags |= g_HWSR_MaskBit[HWSR_SAMPLE4];

	if (GetIntegratioMode()) // ignore colors and normals for AO only mode
		rtFlags |= g_HWSR_MaskBit[HWSR_SAMPLE5];

	if ((bPixelShader && e_svoTI_HalfresKernelPrimary) || (!bPixelShader && e_svoTI_HalfresKernelSecondary)) // smaller kernel - less de-mosaic work and faster compute update
		rtFlags |= g_HWSR_MaskBit[HWSR_HW_PCF_COMPARE];

	if (bPixelShader && !GetIntegratioMode() && e_svoTI_InjectionMultiplier) // read sun light and shadow map during final cone tracing
		rtFlags |= g_HWSR_MaskBit[HWSR_LIGHT_TEX_PROJ];

	if (bPixelShader && !GetIntegratioMode() && e_svoTI_InjectionMultiplier && m_arrLightsDynamic.Count()) // use point lights and shadow maps during final cone tracing
		rtFlags |= g_HWSR_MaskBit[HWSR_POINT_LIGHT];

	// Code Modification - Instant Screen Depth Trace: Of the triangle reflection passes only the ones that light a hit read
	// the screen colour, and they add the bit themselves. Keying the others on it made a toggle recompile the whole chain,
	// and the reflection disappeared until that finished.
	if (bPixelShader && e_svoTI_SSDepthTrace && !bTriangleReflection) // SS depth trace
	// End of Code Modification - Instant Screen Depth Trace
		rtFlags |= g_HWSR_MaskBit[HWSR_BLEND_WITH_TERRAIN_COLOR];

	if (bPixelShader && e_svoTI_DualTracing && (gRenDev->GetActiveGPUCount() >= e_svoTI_DualTracing))
		rtFlags |= g_HWSR_MaskBit[HWSR_MOTION_BLUR];

	if (e_svoTI_AnalyticalGI)
		rtFlags |= g_HWSR_MaskBit[HWSR_LIGHTVOLUME1];

	if (e_svoTI_TraceVoxels)
		rtFlags |= g_HWSR_MaskBit[HWSR_TILED_SHADING];

	if (m_texInfo.arrPortalsPos[0].z)
		rtFlags |= g_HWSR_MaskBit[HWSR_LIGHTVOLUME0];

	if (bPixelShader && (e_svoTI_AnalyticalGI || e_svoTI_AnalyticalOccluders) && m_texInfo.arrAnalyticalOccluders[0][0].radius)
		rtFlags |= g_HWSR_MaskBit[HWSR_ENVIRONMENT_CUBEMAP];

	if (bPixelShader && e_svoTI_AnalyticalOccluders && m_texInfo.arrAnalyticalOccluders[1][0].radius)
		rtFlags |= g_HWSR_MaskBit[HWSR_SPRITE];

	if (!bPixelShader && e_svoTI_SunRSMInject)
		rtFlags |= g_HWSR_MaskBit[HWSR_AMBIENT_OCCLUSION];

	#if !CRY_PLATFORM_CONSOLE
	if (bPixelShader && e_svoTI_RsmUseColors > 0)
		rtFlags |= g_HWSR_MaskBit[HWSR_VOLUMETRIC_FOG];
	#endif

	if (e_svoTI_ShadowsFromSun && bDiffuseMode && bPixelShader)
		rtFlags |= g_HWSR_MaskBit[HWSR_REVERSE_DEPTH];

	if (e_svoTI_SpecularFromDiffuse && bDiffuseMode && bPixelShader)
		rtFlags |= g_HWSR_MaskBit[HWSR_PROJECTION_MULTI_RES];

	if (e_svoTI_ShadowsFromHeightmap && bPixelShader)
		rtFlags |= g_HWSR_MaskBit[HWSR_QUALITY1];

	if (e_svoTI_TranslucentBrightness && bPixelShader)
		rtFlags |= g_HWSR_MaskBit[HWSR_NO_TESSELLATION];

// 	if (e_svoTI_RT_Active && bPixelShader && !bDiffuseMode)
// 		rtFlags |= g_HWSR_MaskBit[HWSR_QUALITY];

	return rtFlags;
}

int CSvoRenderer::GetIntegratioMode() const
{
	return e_svoTI_IntegrationMode;
}

int CSvoRenderer::GetIntegratioMode(bool& bSpecTracingInUse) const
{
	// Code Modification - SVOGI Triangle Reflections Mode: The tiled shading stage asks here whether the GI specular
	// target replaces the probe specular. Mode 3 fills that target like mode 2 does, so it has to answer yes as well.
	bSpecTracingInUse = e_svoTI_ReflectionMethod < 0 || e_svoTI_LegacyReflectionComposition
		? (e_svoTI_IntegrationMode >= 2) || (e_svoTI_SpecularFromDiffuse != 0)
		: IsFullGIMode();
	return e_svoTI_IntegrationMode;
}

bool CSvoRenderer::IsActive()
{
	return CSvoRenderer::s_pInstance && CSvoRenderer::s_pInstance->e_svoTI_Apply;
}

// Code Modification - RT Reflections Replace SSR: The ray traced reflection already resolves what is on screen, so the scene
// screen space reflection must never be drawn over it. Same conditions as the ray traced state in PublishReflectionStatus,
// read from this frame's settings so the switch takes effect in the frame the method changes. r_SSReflections keeps its
// value: it comes back when another method is chosen, and the ocean, which reads it directly, keeps its own choice.
bool CSvoRenderer::ReplacesScreenSpaceReflections()
{
	const CSvoRenderer* pSvo = CSvoRenderer::s_pInstance;
	if (!pSvo || !pSvo->e_svoEnabled || !pSvo->e_svoTI_Active || !pSvo->e_svoTI_Apply || !pSvo->e_svoRender
		|| pSvo->e_svoTI_SpecularAmplifier <= 0.0f)
		return false;
	return ITimeOfDay::ResolveReflectionMethod(pSvo->e_svoTI_ReflectionMethod, pSvo->e_svoTI_IntegrationMode)
		== ITimeOfDay::EReflectionMethod::RayTracing;
}
// End of Code Modification - RT Reflections Replace SSR

void CSvoRenderer::InitCVarValues()
{
	#define INIT_SVO_CVAR(_type, _var)                              \
	  if (strstr( # _type, "float"))                                \
	    _var = (_type)gEnv->pConsole->GetCVar( # _var)->GetFVal();  \
	  else                                                          \
	    _var = (_type)gEnv->pConsole->GetCVar( # _var)->GetIVal();  \

	// Code Modification - Ray Tracing CVar Single Name: These options are registered under their public name only.
	#define INIT_SVO_CVAR_PUBLIC(_type, _var, _public)              \
	  if (strstr( # _type, "float"))                                \
	    _var = (_type)gEnv->pConsole->GetCVar( # _public)->GetFVal(); \
	  else                                                          \
	    _var = (_type)gEnv->pConsole->GetCVar( # _public)->GetIVal();
	// End of Code Modification - Ray Tracing CVar Single Name
	INIT_ALL_SVO_CVARS;
	#undef INIT_SVO_CVAR
	#undef INIT_SVO_CVAR_PUBLIC // Code Modification - Ray Tracing CVar Single Name
}

CTexture* CSvoRenderer::GetTroposphereMinRT()
{
	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	if (IsActive() && e_svoTI_Troposphere_Active && m_pRT_AIR_MIN)
		return m_pRT_AIR_MIN;
	#endif
	return NULL;
}

CTexture* CSvoRenderer::GetTroposphereMaxRT()
{
	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	if (IsActive() && e_svoTI_Troposphere_Active && m_pRT_AIR_MAX)
		return m_pRT_AIR_MAX;
	#endif
	return NULL;
}

CTexture* CSvoRenderer::GetTroposphereShadRT()
{
	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	if (IsActive() && e_svoTI_Troposphere_Active && m_pRT_SHAD_MIN_MAX)
		return m_pRT_SHAD_MIN_MAX;
	#endif
	return NULL;
}

CTexture* CSvoRenderer::GetTracedSunShadowsRT()
{
	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	if (IsActive() && e_svoTI_ShadowsFromSun && m_pRT_SHAD_FIN_0)
		return m_pRT_SHAD_FIN_0;
	#endif
	return NULL;
}

CTexture* CSvoRenderer::GetDiffuseFinRT()
{
	return m_pPasses->m_tsDiff.pRT_FIN_OUT_0;
}

CTexture* CSvoRenderer::GetSpecularFinRT()
{
	return m_pPasses->m_tsSpec.pRT_FIN_OUT_0;
}

void CSvoRenderer::UpscalePass(SSvoTargetsSet* pTS)
{
	// Code Modification - BVH Raster Diffuse: Publish the completed cone, demosaic, and upscale chain.
	const bool isDiffuse = pTS == &m_pPasses->m_tsDiff;
	const bool diffuseSourceReady = m_pPasses->bVoxelDiffuseReady;
	if (isDiffuse)
		m_pPasses->bVoxelDiffuseReady = false;
	// End of Code Modification - BVH Raster Diffuse
	CSvoFullscreenPass& rp = pTS->passUpscale;

	const char* szTechFinalName = "UpScalePass";

	if (!e_svoTI_Active || !e_svoTI_Apply || !e_svoRender || !m_pShader)
		return;

	rp.SetTechnique(m_pShader, szTechFinalName, GetRunTimeFlags(pTS == &m_pPasses->m_tsDiff));
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);

	rp.SetRenderTarget(0, pTS->pRT_FIN_OUT_0);

	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	if (pTS == &m_pPasses->m_tsDiff && m_pRT_SHAD_FIN_0 && (e_svoTI_ShadowsFromSun || e_svoTI_SpecularFromDiffuse))
		rp.SetRenderTarget(1, m_pRT_SHAD_FIN_0);
	#endif

	// compute specular form results of diffuse tracing
	if (pTS == &m_pPasses->m_tsDiff && e_svoTI_SpecularFromDiffuse)
		rp.SetRenderTarget(2, m_pPasses->m_tsSpec.pRT_FIN_OUT_0);

	rp.SetRequireWorldPos(true);
	rp.SetRequirePerViewConstantBuffer(true);

	SetupGBufferTextures(rp);

	rp.SetTexture(10, pTS->pRT_ALD_DEM_MIN_0);
	rp.SetTexture(11, pTS->pRT_RGB_DEM_MIN_0);
	rp.SetTexture(12, pTS->pRT_ALD_DEM_MAX_0);
	rp.SetTexture(13, pTS->pRT_RGB_DEM_MAX_0);

	rp.SetTexture(9, pTS->pRT_FIN_OUT_1);

	if (pTS == &m_pPasses->m_tsSpec && m_pPasses->m_tsDiff.pRT_FIN_OUT_0)
	{
		rp.SetTexture(15, m_pPasses->m_tsDiff.pRT_FIN_OUT_0);
	}
	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	else if (pTS == &m_pPasses->m_tsDiff && m_pRT_SHAD_MIN_MAX && e_svoTI_ShadowsFromSun)
	{
		rp.SetTexture(15, m_pRT_SHAD_MIN_MAX);
	}
	#endif
	else
	{
		rp.SetTexture(15, CRendererResources::s_ptexBlack);
	}

	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	if (pTS == &m_pPasses->m_tsDiff && m_pRT_SHAD_FIN_1 && e_svoTI_ShadowsFromSun)
		rp.SetTexture(16, m_pRT_SHAD_FIN_1);
	#endif

	rp.SetTexture(8, GetUtils().GetVelocityObjectRT(RenderView()));

	SetupCommonSamplers(rp);

	rp.BeginConstantUpdate();

	SetupCommonConstants(pTS, rp, pTS->pRT_ALD_0);

	const bool bExecuted = rp.Execute();
	if (isDiffuse)
		m_pPasses->bVoxelDiffuseReady = diffuseSourceReady && bExecuted && pTS->pRT_FIN_OUT_0; // Code Modification - BVH Raster Diffuse
	if (pTS == &m_pPasses->m_tsSpec || bSpecularFromDiffuse)
		m_pPasses->bVoxelSpecularReady = bExecuted && m_pPasses->m_tsSpec.pRT_FIN_OUT_0;
	// End of Code Modification - Independent Indirect Lighting
	// Code Modification - Water Volume Planar SVOGI: Keep probes active while the GI shaders compile.
	if (m_bTracingWaterVolume)
	{
		if (pTS == &m_pPasses->m_tsDiff)
			m_bWaterVolumeDiffuseReady = bExecuted;
		else
			m_bWaterVolumeSpecularReady = bExecuted;
	}
	// End of Code Modification - Water Volume Planar SVOGI
}

template<class T>
void CSvoRenderer::SetupRsmSunTextures(T& rp)
{
	const int rsmDepthTexSlot = 29;
	const int rsmColorTexSlot = 30;
	const int rsmNormlTexSlot = 31;

	CTexture* pRsmDepthMap = CRendererResources::s_ptexBlack;
	CTexture* pRsmColorMap = CRendererResources::s_ptexBlack;
	CTexture* pRsmNormalMap = CRendererResources::s_ptexBlack;

	if (ShadowMapFrustum* pRsmFrustum = GetRsmSunFrustum(RenderView()))
	{
		assert(!pRsmFrustum->bUseShadowsPool);

		pRsmDepthMap = pRsmFrustum->pDepthTex;

		if (CTexture* pColorMap = GetRsmColorMap(*m_pRenderView->GetGraphicsPipeline().get(), *pRsmFrustum))
			pRsmColorMap = pColorMap;

		if (CTexture* pNormalMap = GetRsmNormlMap(*m_pRenderView->GetGraphicsPipeline().get(), *pRsmFrustum))
			pRsmNormalMap = pNormalMap;
	}

	rp.SetTexture(rsmDepthTexSlot, pRsmDepthMap);
	rp.SetTexture(rsmColorTexSlot, pRsmColorMap);
	rp.SetTexture(rsmNormlTexSlot, pRsmNormalMap);
}

template<class T>
void CSvoRenderer::SetupRsmSunConstants(T& rp)
{
	static CCryNameR lightProjParamName("SVO_RsmSunShadowProj");
	static CCryNameR rsmSunColparamName("SVO_RsmSunCol");
	static CCryNameR rsmSunDirparamName("SVO_RsmSunDir");
	Matrix44A shadowMat;
	shadowMat.SetIdentity();

	ShadowMapFrustum* pRsmFrustum = GetRsmSunFrustum(RenderView());

	const auto& viewInfo = RenderView()->GetViewInfo(CCamera::eEye_Left);

	if (pRsmFrustum && GetRsmColorMap(*m_pRenderView->GetGraphicsPipeline().get(), *pRsmFrustum))
	{
		CShadowUtils::SShadowsSetupInfo shadowsSetup = gcpRendD3D->ConfigShadowTexgen(RenderView(), pRsmFrustum, 0);

		assert(!pRsmFrustum->bUseShadowsPool);

		// set up shadow matrix
		shadowMat = shadowsSetup.ShadowMat;
		const Vec4 vEye(viewInfo.cameraOrigin, 0.f);
		Vec4 vecTranslation(vEye.Dot((Vec4&)shadowMat.m00), vEye.Dot((Vec4&)shadowMat.m10), vEye.Dot((Vec4&)shadowMat.m20), vEye.Dot((Vec4&)shadowMat.m30));
		shadowMat.m03 += vecTranslation.x;
		shadowMat.m13 += vecTranslation.y;
		shadowMat.m23 += vecTranslation.z;
		shadowMat.m33 += vecTranslation.w;
		(Vec4&)shadowMat.m20 *= shadowsSetup.RecpFarDist;
		rp.SetConstantArray(lightProjParamName, alias_cast<Vec4*>(&shadowMat), 4);

		Vec4 vData(gEnv->p3DEngine->GetSunColor(), e_svoTI_InjectionMultiplier);
		rp.SetConstantArray(rsmSunColparamName, (Vec4*)&vData, 1);
		Vec4 vData2(gEnv->p3DEngine->GetSunDirNormalized(), (float)e_svoTI_SunRSMInject);
		rp.SetConstantArray(rsmSunDirparamName, (Vec4*)&vData2, 1);
	}
	else
	{
		Vec4 vData(0, 0, 0, 0);
		rp.SetConstantArray(rsmSunColparamName, (Vec4*)&vData, 1);
		Vec4 vData2(0, 0, 0, 0);
		rp.SetConstantArray(rsmSunDirparamName, (Vec4*)&vData2, 1);
	}
}

ISvoRenderer* CD3D9Renderer::GetISvoRenderer()
{
	return CSvoRenderer::GetInstance(true);
}

template<class T>
void CSvoRenderer::BindTiledLights(PodArray<I3DEngine::SLightTI>& lightsTI, T& rp)
{
	std::shared_ptr<CGraphicsPipeline> pActivePipeline = m_pRenderView->GetGraphicsPipeline();
	auto* tiledLights = pActivePipeline->GetStage<CTiledLightVolumesStage>();
	auto* pShadowMapStage = pActivePipeline->GetStage<CShadowMapStage>();

	rp.SetBuffer(16, tiledLights->GetLightShadeInfoBuffer());
	rp.SetTexture(19, tiledLights->GetProjectedLightAtlas());
	rp.SetTexture(20, pShadowMapStage->m_pTexRT_ShadowPool);

	CTexture* ptexRsmCol = CRendererResources::s_ptexBlack;
	CTexture* ptexRsmNor = CRendererResources::s_ptexBlack;
	if (CSvoRenderer::GetInstance()->IsActive() && CSvoRenderer::GetInstance()->GetSpecularFinRT())
	{
		if (CTexture* pTexPoolCol = CSvoRenderer::GetInstance()->GetRsmPoolCol())
		{
			if (CTexture::IsTextureExist(pTexPoolCol))
				ptexRsmCol = pTexPoolCol;
		}
		if (CTexture* pTexPoolNor = CSvoRenderer::GetInstance()->GetRsmPoolNor())
		{
			if (CTexture::IsTextureExist(pTexPoolNor))
				ptexRsmNor = pTexPoolNor;
		}
	}

	rp.SetTexture(26, ptexRsmCol);
	rp.SetTexture(27, ptexRsmNor);

	CTiledLightVolumesStage::STiledLightShadeInfo* tiledLightShadeInfo = tiledLights->GetTiledLightShadeInfo();

	for (int l = 0; l < lightsTI.Count(); l++)
	{
		I3DEngine::SLightTI& svoLight = lightsTI[l];

		if (!svoLight.vDirF.w)
			continue;

		for (uint32 lightIdx = 0; lightIdx < MaxNumTileLights && tiledLightShadeInfo[lightIdx].lightType != CTiledLightVolumesStage::tlTypeNone; ++lightIdx)
		{
			if ((tiledLightShadeInfo[lightIdx].lightType == CTiledLightVolumesStage::tlTypeRegularProjector) && svoLight.vPosR.IsEquivalent(tiledLightShadeInfo[lightIdx].posRad, .5f))
			{
				if (svoLight.vCol.w > 0)
					svoLight.vCol.w = ((float)lightIdx + 100);
				else
					svoLight.vCol.w = -((float)lightIdx + 100);
			}
		}
	}
}

ShadowMapFrustum* CSvoRenderer::GetRsmSunFrustum(const CRenderView* pRenderView) const
{
	for (const auto& pFrustumToRender : pRenderView->GetShadowFrustumsByType(CRenderView::eShadowFrustumRenderType_SunDynamic))
	{
		if (pFrustumToRender->pFrustum->nShadowMapLod == e_svoTI_GsmCascadeLod)
		{
			return pFrustumToRender->pFrustum;
		}
	}

	return nullptr;
}

// Code Modification - RT Reflection Unused RSM: The albedo and normal targets of the sun cascade only feed the light
// injection of the voxel tree. With GI off there is no tree and the light reflection shader traces its own sun shadow,
// so the cascade is drawn as a plain shadow map (it cost about 0.05 ms of GPU at 4K). Lightweight 0 keeps the old path.
bool CSvoRenderer::RsmConsumed()
{
	const CSvoRenderer* pSvo = CSvoRenderer::GetInstance();
	return !pSvo || !pSvo->e_svoTI_BVH_Lightweight || !pSvo->m_texInfo.bDiffuseGIOff || pSvo->m_texInfo.pTexTree || gEnv->IsEditor();
}
// End of Code Modification - RT Reflection Unused RSM

CTexture* CSvoRenderer::GetRsmColorMap(CGraphicsPipeline& graphicsPipeline, const ShadowMapFrustum& rFr, bool bCheckUpdate)
{
#if defined(FEATURE_SVO_GI_ALLOW_HQ) || !CRY_PLATFORM_CONSOLE
	auto* pShadowMapStage = graphicsPipeline.GetStage<CShadowMapStage>();
	// Code Modification - RT Reflection Unused RSM: see RsmConsumed
	if (IsActive() && RsmConsumed() && (rFr.nShadowMapLod == CSvoRenderer::GetInstance()->e_svoTI_GsmCascadeLod) && CSvoRenderer::GetInstance()->e_svoTI_InjectionMultiplier && CSvoRenderer::GetInstance()->e_svoTI_RsmUseColors >= 0)
	{
		if (bCheckUpdate)
			CSvoRenderer::GetInstance()->CheckCreateUpdateRT(s_pRsmColorMap, rFr.nShadowMapSize, rFr.nShadowMapSize, eTF_R8G8B8A8, eTT_2D, FT_STATE_CLAMP, "SVO_SUN_RSM_COLOR");

		return CTexture::IsTextureExist(s_pRsmColorMap) ? s_pRsmColorMap.get() : nullptr;
	}

	// Code Modification - RT Reflection Unused RSM: see RsmConsumed
	if (IsActive() && RsmConsumed() && rFr.bUseShadowsPool && CSvoRenderer::GetInstance()->e_svoTI_InjectionMultiplier && CSvoRenderer::GetInstance()->e_svoTI_RsmUseColors >= 0 && rFr.m_Flags & DLF_USE_FOR_SVOGI)
	{
		if (bCheckUpdate)
			CSvoRenderer::GetInstance()->CheckCreateUpdateRT(s_pRsmPoolCol, pShadowMapStage->m_pTexRT_ShadowPool->GetWidth(), pShadowMapStage->m_pTexRT_ShadowPool->GetHeight(), eTF_R8G8B8A8, eTT_2D, FT_STATE_CLAMP, "SVO_PRJ_RSM_COLOR");

		return CTexture::IsTextureExist(s_pRsmPoolCol) ? s_pRsmPoolCol.get() : nullptr;
	}
#endif
	return NULL;
}

CTexture* CSvoRenderer::GetRsmNormlMap(CGraphicsPipeline& graphicsPipeline, const ShadowMapFrustum& rFr, bool bCheckUpdate)
{
#if defined(FEATURE_SVO_GI_ALLOW_HQ) || !CRY_PLATFORM_CONSOLE
	auto* pShadowMapStage = graphicsPipeline.GetStage<CShadowMapStage>();
	// Code Modification - RT Reflection Unused RSM: see RsmConsumed
	if (IsActive() && RsmConsumed() && (rFr.nShadowMapLod == CSvoRenderer::GetInstance()->e_svoTI_GsmCascadeLod) && CSvoRenderer::GetInstance()->e_svoTI_InjectionMultiplier && CSvoRenderer::GetInstance()->e_svoTI_RsmUseColors >= 0)
	{
		if (bCheckUpdate)
			CSvoRenderer::GetInstance()->CheckCreateUpdateRT(s_pRsmNormlMap, rFr.nShadowMapSize, rFr.nShadowMapSize, eTF_R8G8B8A8, eTT_2D, FT_STATE_CLAMP, "SVO_SUN_RSM_NORMAL");

		return CTexture::IsTextureExist(s_pRsmNormlMap) ? s_pRsmNormlMap.get() : nullptr;
	}

	// Code Modification - RT Reflection Unused RSM: see RsmConsumed
	if (IsActive() && RsmConsumed() && rFr.bUseShadowsPool && CSvoRenderer::GetInstance()->e_svoTI_InjectionMultiplier && CSvoRenderer::GetInstance()->e_svoTI_RsmUseColors >= 0 && rFr.m_Flags & DLF_USE_FOR_SVOGI)
	{
		if (bCheckUpdate)
			CSvoRenderer::GetInstance()->CheckCreateUpdateRT(s_pRsmPoolNor, pShadowMapStage->m_pTexRT_ShadowPool->GetWidth(), pShadowMapStage->m_pTexRT_ShadowPool->GetHeight(), eTF_R8G8B8A8, eTT_2D, FT_STATE_CLAMP, "SVO_PRJ_RSM_NORMAL");

		return CTexture::IsTextureExist(s_pRsmPoolNor) ? s_pRsmPoolNor.get() : nullptr;
	}
#endif
	return NULL;
}

void CSvoRenderer::GetRsmTextures(_smart_ptr<CTexture>& pRsmColorMap, _smart_ptr<CTexture>& pRsmNormlMap, _smart_ptr<CTexture>& pRsmPoolCol, _smart_ptr<CTexture>& pRsmPoolNor)
{
#if defined(FEATURE_SVO_GI_ALLOW_HQ) || !CRY_PLATFORM_CONSOLE
	bool useRSM = gEnv->IsEditor() || (CSvoRenderer::GetInstance()->e_svoTI_InjectionMultiplier && CSvoRenderer::GetInstance()->e_svoTI_RsmUseColors >= 0);

	if (useRSM)
	{
		if (!s_pRsmColorMap)
			s_pRsmColorMap = CTexture::GetOrCreateTextureObjectPtr("SVO_SUN_RSM_COLOR", 0, 0, 1, eTT_2D, FT_STATE_CLAMP, eTF_R8G8B8A8);
		if (!s_pRsmNormlMap)
			s_pRsmNormlMap = CTexture::GetOrCreateTextureObjectPtr("SVO_SUN_RSM_NORMAL", 0, 0, 1, eTT_2D, FT_STATE_CLAMP, eTF_R8G8B8A8);
		if (!s_pRsmPoolCol)
			s_pRsmPoolCol = CTexture::GetOrCreateTextureObjectPtr("SVO_PRJ_RSM_COLOR", 0, 0, 1, eTT_2D, FT_STATE_CLAMP, eTF_R8G8B8A8);
		if (!s_pRsmPoolNor)
			s_pRsmPoolNor = CTexture::GetOrCreateTextureObjectPtr("SVO_PRJ_RSM_NORMAL", 0, 0, 1, eTT_2D, FT_STATE_CLAMP, eTF_R8G8B8A8);
	}

	pRsmColorMap = s_pRsmColorMap;
	pRsmNormlMap = s_pRsmNormlMap;
	pRsmPoolCol = s_pRsmPoolCol;
	pRsmPoolNor = s_pRsmPoolNor;
#endif
}

void CSvoRenderer::CheckCreateUpdateRT(_smart_ptr<CTexture>& pTex, int nWidth, int nHeight, ETEX_Format eTF, ETEX_Type eTT, int nTexFlags, const char* szName)
{
	if (!CTexture::IsTextureExist(pTex) || pTex->GetWidth() != nWidth || pTex->GetHeight() != nHeight || pTex->GetTextureDstFormat() != eTF)
	{
		const bool bNeedsDecRef = !CTexture::IsTextureExist(pTex); // NOTE: SD3DPostEffectsUtils::GetOrCreateRenderTarget adds ref when !CTexture::IsTextureExist only

		CTexture* pTexRaw = pTex;
		if (SD3DPostEffectsUtils::GetOrCreateRenderTarget(szName, pTexRaw, nWidth, nHeight, Clr_Unknown, 0, false, eTF))
		{
			pTex = pTexRaw;
			pTex->DisableMgpuSync();

			if (bNeedsDecRef)
				pTex->Release();
		}
	}
}

	#ifdef FEATURE_SVO_GI_ALLOW_HQ

void CSvoRenderer::SVoxPool::Init(ITexture* _pTex)
{
	pTex = (CTexture*)_pTex;

	if (CTexture::IsTextureExist(pTex))
	{
		if (CSvoRenderer::s_pInstance && CSvoRenderer::s_pInstance->GetIntegratioMode())
		{
			if (pTex->GetFlags() & FT_USAGE_UAV_RWTEXTURE)
				pUAV = pTex->GetDevTexture()->LookupUAV(EDefaultResourceViews::UnorderedAccess);
			else
				pSRV = pTex->GetDevTexture()->LookupSRV(EDefaultResourceViews::Default);
		}

		nTexId = pTex->GetTextureID();
	}
}

	#endif


// Code Modification - Ray Tracing File Layout: The reflection and denoiser passes in RayTracing/ and Denoisers/ call these member templates with
// CSvoFullscreenPass. Their definitions stay in this file, so the instantiations are emitted here.
template void CSvoRenderer::SetupCommonSamplers<CSvoFullscreenPass>(CSvoFullscreenPass& rp);
template void CSvoRenderer::SetupCommonConstants<CSvoFullscreenPass>(SSvoTargetsSet* pTS, CSvoFullscreenPass& rp, CTexture* pRT);
template void CSvoRenderer::SetupRsmSunTextures<CSvoFullscreenPass>(CSvoFullscreenPass& rp);
template void CSvoRenderer::SetupRsmSunConstants<CSvoFullscreenPass>(CSvoFullscreenPass& rp);
template void CSvoRenderer::SetupSvoTexturesForRead<CSvoFullscreenPass>(I3DEngine::SSvoStaticTexInfo& texInfo, CSvoFullscreenPass& rp, int nStage, int nStageOpa, int nStageNorm, bool useBasicDiffuseTree);
template void CSvoRenderer::SetupLightSources<CSvoFullscreenPass>(PodArray<I3DEngine::SLightTI>& lightsTI, CSvoFullscreenPass& rp);
// End of Code Modification - Ray Tracing File Layout

#endif
