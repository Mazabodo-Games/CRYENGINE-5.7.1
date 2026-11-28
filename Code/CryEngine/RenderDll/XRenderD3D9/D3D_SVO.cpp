// Copyright 2014-2021 Crytek GmbH / Crytek Group. All rights reserved.

/*=============================================================================

   Revision history:
* Created by Vladimir Kajalin

   =============================================================================*/

#include "StdAfx.h"

#if defined(FEATURE_SVO_GI)

	#include <Cry3DEngine/I3DEngine.h>
	// Code Modification - BVH Backend Diagnostics: Read the opt-in render log flag.
	#include <CrySystem/ICmdLine.h>
	#include "D3DPostProcess.h"
	#include "D3D_SVO.h"
	#include "Common/RenderView.h"
	#include "GraphicsPipeline/TiledLightVolumes.h"
	#include "GraphicsPipeline/ShadowMap.h"
	// Code Modification - SVOGI Dynamic Sky Environment: The cube is owned by the clouds stage.
	#include "GraphicsPipeline/VolumetricClouds.h"
	// Code Modification - SVOGI Reflection Fog: The reflection fog reads the fog volume of this stage.
	#include "GraphicsPipeline/VolumetricFog.h"
	// End of Code Modification - SVOGI Reflection Fog
	// End of Code Modification - SVOGI Dynamic Sky Environment

_smart_ptr<CTexture> CSvoRenderer::s_pRsmColorMap;
_smart_ptr<CTexture> CSvoRenderer::s_pRsmNormlMap;
_smart_ptr<CTexture> CSvoRenderer::s_pRsmPoolCol;
_smart_ptr<CTexture> CSvoRenderer::s_pRsmPoolNor;

CSvoRenderer* CSvoRenderer::s_pInstance = 0;

SSvoPrimitivePasses::SSvoPrimitivePasses(CGraphicsPipeline* pGraphicsPipeline)
	: m_tsDiff(pGraphicsPipeline)
	, m_tsSpec(pGraphicsPipeline)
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
	// Code Modification - BVH Reflection Denoiser: Run reconstruction independently of composition.
	, m_passBvhReconstruct(pGraphicsPipeline)
	, m_passBvhTemporal(pGraphicsPipeline)
	, m_passBvhRayGen(pGraphicsPipeline)
	, m_passBvhShadeHardware(pGraphicsPipeline)
	, m_passBvhAppendNodes(pGraphicsPipeline)
	, m_passBvhAppendTriangles(pGraphicsPipeline)
	, m_passBvhAppendAttributes(pGraphicsPipeline)
	, m_passBvhAtlasBlit(pGraphicsPipeline)
	, m_passBvhAtlasMips(pGraphicsPipeline)
	// End of Code Modification - SVOGI Triangle Reflections Passes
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

	if (!gEnv->p3DEngine->GetSvoStaticTextures(m_texInfo, &m_arrLightsStatic, &m_arrLightsDynamic))
		return;

	// Code Modification - SVOGI Triangle Reflections GPU Scene
	UpdateBvhGpuScene();
	// End of Code Modification - SVOGI Triangle Reflections GPU Scene

	m_pRenderView = pRenderView;

	// Code Modification - Water Volume Planar SVOGI Sun Injection: The reflected view
	// runs before the main shadow pass and can lack a sun frustum of its own.
	m_pWaterVolumeSunDepth = nullptr;
	m_pWaterVolumeSunColor = nullptr;
	m_pWaterVolumeSunNormals = nullptr;
	if (!pRenderView->IsRecursive() && CRenderer::CV_r_watervolumeplanarreflection > 0 &&
	    CRenderer::CV_r_watervolumeplanarreflection_svogi > 0)
	{
		if (const ShadowMapFrustum* pSun = GetRsmSunFrustum(pRenderView))
		{
			auto& pipeline = *pRenderView->GetGraphicsPipeline();
			m_pWaterVolumeSunColor = GetRsmColorMap(pipeline, *pSun);
			if (m_pWaterVolumeSunColor && CTexture::IsTextureExist(pSun->pDepthTex))
			{
				const auto setup = gcpRendD3D->ConfigShadowTexgen(pRenderView, pSun, 0);
				m_pWaterVolumeSunDepth = pSun->pDepthTex;
				m_pWaterVolumeSunNormals = GetRsmNormlMap(pipeline, *pSun);
				m_waterVolumeSunProjection = setup.ShadowMat;
				m_waterVolumeSunRecpFar = setup.RecpFarDist;
			}
		}
	}
	// End of Code Modification - Water Volume Planar SVOGI Sun Injection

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
		// Code Modification - SVOGI DX12 Resource States: Keep the atmosphere output pools out of the SRV table.
		SetupSvoTexturesForRead(m_texInfo, rp, -1, 1);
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

		// Code Modification - SVOGI DX12 Resource States: The injection shader reads RGB0 through UAV 2.
		SetupSvoTexturesForRead(m_texInfo, rp, -1);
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

		// Code Modification - SVOGI DX12 Resource States: Keep RGB0 writable without a conflicting SRV.
		SetupSvoTexturesForRead(m_texInfo, rp, -1);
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
		// Code Modification - SVOGI DX12 Resource States: Propagation reads albedo through the existing SRV.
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
		// Code Modification - SVOGI DX12 Compute Bindings: Only the second propagation pass reads the direct pool as a UAV.
		uint64 flags = GetRunTimeFlags(true, false);
		if (vp_RGB1.pUAV && !e_svoTI_Diffuse_Cache)
			flags |= g_HWSR_MaskBit[HWSR_REVERSE_DEPTH];
		rp.SetTechnique(m_pShader, szTechFinalName, flags);
		// End of Code Modification - SVOGI DX12 Compute Bindings
		// update RGB3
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
		// Code Modification - SVOGI DX12 Compute Bindings: Each clear permutation declares only the allocated pools.
		uint64 flags = 0;
		if (vp_RGB1.pUAV) flags |= g_HWSR_MaskBit[HWSR_SAMPLE0];
		if (vp_RGB2.pUAV) flags |= g_HWSR_MaskBit[HWSR_SAMPLE1];
		if (vp_RGB3.pUAV) flags |= g_HWSR_MaskBit[HWSR_SAMPLE2];
		if (vp_ALDI.pUAV) flags |= g_HWSR_MaskBit[HWSR_SAMPLE3];
		if (vp_RGB4.pUAV && vp_OPAC.pUAV) flags |= g_HWSR_MaskBit[HWSR_SAMPLE4];
		rp.SetTechnique(m_pShader, szTechFinalName, flags);
		// End of Code Modification - SVOGI DX12 Compute Bindings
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

// Code Modification - SVOGI Screen Depth Trace History: Reject stale HDR across view changes and resize.
CTexture* CSvoRenderer::GetScreenDepthTraceHistory() const
{
	if (e_svoTI_SSDepthTrace <= 0.0f || m_bTracingWaterVolume || RenderView()->IsRecursive())
		return nullptr;

	const CRenderView* pView = RenderView();
	const auto& resources = pView->GetGraphicsPipeline()->GetPipelineResources();
	const int eye = pView->GetCurrentEye();
	CTexture* pHistory = resources.m_pTexHDRTargetPrev[eye];
	if (resources.m_hdrTargetPrevFrame[eye] < 0 || resources.m_hdrTargetPrevFrame[eye] + 1 != pView->GetFrameId()
		|| !CTexture::IsTextureExist(pHistory) || !CTexture::IsTextureExist(resources.m_pTexHDRTarget)
		|| pHistory->GetWidth() != resources.m_pTexHDRTarget->GetWidth() || pHistory->GetHeight() != resources.m_pTexHDRTarget->GetHeight())
		return nullptr;
	return pHistory;
}
// End of Code Modification - SVOGI Screen Depth Trace History

void CSvoRenderer::ConeTracePass(SSvoTargetsSet* pTS)
{
	CSvoFullscreenPass& rp = pTS->passConeTrace;

	CheckAllocateRT(pTS == &m_pPasses->m_tsSpec);

	if (!e_svoTI_Active || !e_svoTI_Apply || !e_svoRender || !m_pShader || m_texInfo.bSvoFreeze || !m_texInfo.pTexTree)
		return;

	const char* szTechFinalName = "ConeTracePass";
	const bool bBindDynamicLights = !GetIntegratioMode() && e_svoTI_InjectionMultiplier && m_arrLightsDynamic.Count();

	// Code Modification - SVOGI Reflection Fog: Only the specular cone trace of modes 2 and 3 gets the fog permutation.
	const bool bReflectionFog = (pTS == &m_pPasses->m_tsSpec) && IsReflectionFogActive();
	// Code Modification - SVOGI Screen Depth Trace History: Do not occlude or reflect from an uninitialised screen buffer.
	CTexture* pScreenHistory = GetScreenDepthTraceHistory();
	const uint64 screenTraceMask = pScreenHistory ? 0 : g_HWSR_MaskBit[HWSR_BLEND_WITH_TERRAIN_COLOR];
	rp.SetTechnique(m_pShader, szTechFinalName, (GetRunTimeFlags(pTS == &m_pPasses->m_tsDiff) & ~screenTraceMask) | GetReflectionFogFlags(bReflectionFog));
	// End of Code Modification - SVOGI Screen Depth Trace History
	// End of Code Modification - SVOGI Reflection Fog
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);

	rp.SetRenderTarget(0, pTS->pRT_ALD_0);
	rp.SetRenderTarget(1, pTS->pRT_RGB_0);
	rp.SetRequireWorldPos(true);
	rp.SetRequirePerViewConstantBuffer(true);

	SetupRsmSunTextures(rp);

	SetupSvoTexturesForRead(m_texInfo, rp, (e_svoTI_Active ? e_svoTI_NumberOfBounces : 0), 0, 0);

	// Code Modification - SVOGI Dynamic Sky Environment: Specular misses read the live sky; diffuse keeps the probe.
	BindSkyEnvironment(rp, pTS == &m_pPasses->m_tsDiff);
	// End of Code Modification - SVOGI Dynamic Sky Environment
	// Code Modification - SVOGI Reflection Fog
	BindReflectionFogTextures(rp, bReflectionFog);
	// End of Code Modification - SVOGI Reflection Fog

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

	// Code Modification - SVOGI Screen Depth Trace History
	if (pScreenHistory && GetIntegratioMode())
		rp.SetTexture(12, pScreenHistory);
	// End of Code Modification - SVOGI Screen Depth Trace History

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
	// Code Modification - SVOGI Reflection Fog
	SetupReflectionFogConstants(rp, bReflectionFog);
	// End of Code Modification - SVOGI Reflection Fog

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

		if ((pTS == &m_pPasses->m_tsDiff) && m_pPasses->reprojectionFrame != pRenderView->GetFrameId())
		{
			const bool bFirstView = m_pPasses->reprojectionFrame < 0;
			m_pPasses->reprojectionFrame = pRenderView->GetFrameId();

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
			if (bFirstView)
			{
				m_pPasses->previousView = matView;
				m_pPasses->previousProjection = matProj;
			}
			rd->GetReprojectionMatrix(m_pPasses->reprojection, matView, matProj, m_pPasses->previousView, m_pPasses->previousProjection, cam.GetFarPlane());
			m_pPasses->previousView = matView;
			m_pPasses->previousProjection = matProj;
		}
		rp.SetConstantArray(paramName, (Vec4*)m_pPasses->reprojection.GetData(), 3);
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
		Vec4 vData(m_bTracingWaterVolume ? pRenderView->GetCamera(CCamera::eEye_Left).GetPosition() : gEnv->pSystem->GetViewCamera().GetPosition(), 0);
		rp.SetConstantArray(paramName, (Vec4*)&vData, 1);
	}

	{
		static CCryNameR paramName("SVO_ViewProj");
		static CCryNameR paramNamePrev("SVO_ViewProjPrev");

		Matrix44A mViewProj;
		mViewProj = viewInfo.cameraProjMatrix;
		mViewProj.Transpose();

		rp.SetConstantArray(paramName, alias_cast<Vec4*>(&mViewProj), 4);
		rp.SetConstantArray(paramNamePrev, alias_cast<Vec4*>(&m_pPasses->previousViewProjection), 4);
	}

	if (pRT)
	{
		std::shared_ptr<CGraphicsPipeline> pActivePipeline = pRenderView->GetGraphicsPipeline();

		int nTargetSize = pRT->GetWidth() + pRT->GetHeight() + int(e_svoTI_SkyColorMultiplier > 0) + e_svoTI_Diffuse_Cache + e_svoTI_ShadowsFromSun;
		const bool bSkipPlanarHistory = m_bTracingWaterVolume && CRenderer::CV_r_planarreflection_svogi_temporal_filtering == 0;
		bool bNoReprojection = bSkipPlanarHistory || (rp.nPrevTargetSize != nTargetSize) || (pActivePipeline->GetRenderFlags() & SHDF_CUBEMAPGEN) || (rd->GetActiveGPUCount() > 1);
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
		const Vec2i screenResolution = m_bTracingWaterVolume
			? Vec2i(RenderView()->GetRenderResolution())
			: Vec2i(CRendererResources::s_renderWidth, CRendererResources::s_renderHeight);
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

// Code Modification - SVOGI Triangle Reflections GPU Scene: Brings the GPU copy of the reflected triangle set in line
// with the snapshots of the 3D engine. The mesh buffers are persistent and have spare room: a mesh that enters the set
// is copied into the free tail, and nothing already there is touched or sent again. Sending the whole set again every
// time one mesh arrives is what makes a moving camera stutter.
// Code Modification - DX12 BVH Mode Transitions: Release scene data before retiring reusable upload buffers.
void CSvoRenderer::ReleaseBvhGpuScene(bool retainUploadBuffers)
{
	SSvoBvhGpuScene& gpu = m_bvhGpu;
	for (int i = 0; i < SSvoBvhGpuScene::eBuffer_Count; ++i)
	{
		if (retainUploadBuffers && (i < SSvoBvhGpuScene::eBuffer_BlasNodes || i > SSvoBvhGpuScene::eBuffer_Attributes))
			continue;
		gpu.buffers[i].Release();
		gpu.capacity[i] = 0;
	}
	if (!retainUploadBuffers)
	{
		for (int i = 0; i < 3; ++i)
		{
			gpu.staging[i].Release();
			gpu.stagingCapacity[i] = 0;
		}
	}
	for (SSvoBvhMaterialAtlas& atlas : gpu.atlases)
	{
		atlas.items.clear();
		atlas.pTexArray = nullptr;
	}
	gpu.pAtlasScratch = nullptr;
	gpu.atlasSize = 0;
	gpu.materials.clear();
	gpu.uploadedMaterials.clear();
	// Code Modification - BVH Hit Materials: An empty upload cache describes released GPU resources.
	gpu.uploadedHitMaps.clear();
	gpu.pInstances = nullptr;
	gpu.layoutGeneration = 0;
	gpu.numUploadedMeshes = 0;
	// Code Modification - SVOGI Deformable Reflections: Forget payloads held by the released GPU buffers.
	gpu.uploadedMeshData.clear();
	gpu.uploadedGeometryGeneration = 0;
	// End of Code Modification - SVOGI Deformable Reflections
	gpu.numTlasNodes = 0;
	gpu.bReady = false;
}
// End of Code Modification - DX12 BVH Mode Transitions

// Small data that changes often (instances, their tree, materials): rewritten in place, with room to grow.
// Code Modification - BVH Buffer Allocation Failure: Let the caller retry before publishing the scene.
bool CSvoRenderer::UploadBvhBuffer(SSvoBvhGpuScene::EBuffer id, const void* pData, uint32 count, uint32 stride)
{
	CGpuBuffer& buffer = m_bvhGpu.buffers[id];
	const uint32 needed = max(count, 1u);

	if (!buffer.IsAvailable() || m_bvhGpu.capacity[id] < needed)
	{
		m_bvhGpu.capacity[id] = needed + needed / 2 + 16;
		buffer.Create(m_bvhGpu.capacity[id], stride, DXGI_FORMAT_UNKNOWN,
		              CDeviceObjectFactory::USAGE_CPU_WRITE | CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE, nullptr);
	}
	if (!buffer.IsAvailable())
		return false;
	if (count)
		buffer.UpdateBufferContent(pData, count * stride);
	return true;
}
// End of Code Modification - BVH Buffer Allocation Failure

// Copies 'count' elements into a persistent mesh buffer starting at 'dstOffset': the data goes to a CPU writable
// staging buffer and a compute pass moves it into place on the GPU.
bool CSvoRenderer::AppendBvhElements(CSvoComputePass& rp, const char* szTechnique, int stagingId, SSvoBvhGpuScene::EBuffer dstId, const void* pData, uint32 count, uint32 stride, uint32 dstOffset)
{
	if (!count)
		return true;

	SSvoBvhGpuScene& gpu = m_bvhGpu;
	// Code Modification - BVH Geometry Upload: Do not publish a range that exceeds the destination allocation.
	if (!pData || !gpu.buffers[dstId].IsAvailable() || dstOffset > gpu.capacity[dstId] ||
	    count > gpu.capacity[dstId] - dstOffset)
		return false;
	// End of Code Modification - BVH Geometry Upload

	CGpuBuffer& staging = gpu.staging[stagingId];

	if (!staging.IsAvailable() || gpu.stagingCapacity[stagingId] < count)
	{
		gpu.stagingCapacity[stagingId] = count + count / 2 + 1024;
		staging.Create(gpu.stagingCapacity[stagingId], stride, DXGI_FORMAT_UNKNOWN,
		               CDeviceObjectFactory::USAGE_CPU_WRITE | CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE, nullptr);
	}
	// Code Modification - BVH Buffer Allocation Failure: Do not record copies from a missing staging buffer.
	if (!staging.IsAvailable())
		return false;
	staging.UpdateBufferContent(pData, count * stride);

#if (CRY_RENDERER_DIRECT3D >= 120)
	// Code Modification - BVH Geometry Upload: A byte copy avoids the append dispatch that hangs on DX12.
	// Keep it in the graphics list so the ray pass sees the upload without a separate queue submission.
	auto* pList = GetDeviceObjectFactory().GetCoreCommandList().GetDX12CommandList();
	auto& source = DX12_EXTRACT_BUFFER(staging.GetDevBuffer()->GetBuffer())->GetDX12Resource();
	auto& destination = DX12_EXTRACT_BUFFER(gpu.buffers[dstId].GetDevBuffer()->GetBuffer())->GetDX12Resource();
	pList->TrackResourceUsage(source, D3D12_RESOURCE_STATE_COPY_SOURCE, CMDTYPE_WRITE, CMDTYPE_READ);
	pList->TrackResourceUsage(destination, D3D12_RESOURCE_STATE_COPY_DEST, CMDTYPE_ANY, CMDTYPE_WRITE);
	pList->PendingResourceBarriers();
	pList->GetD3D12CommandList()->CopyBufferRegion(destination.GetD3D12Resource(), uint64(dstOffset) * stride,
		source.GetD3D12Resource(), 0, uint64(count) * stride);
	pList->m_nCommands += CLCOUNT_COPY;
	return true;
	// End of Code Modification - BVH Geometry Upload
#else
	// 64 threads per group. One dispatch dimension holds at most 65535 groups, so a long copy wraps into rows.
	const uint32 groupsX = min((count + 63u) / 64u, 1024u);
	const uint32 rowSize = groupsX * 64u;
	const uint32 groupsY = (count + rowSize - 1u) / rowSize;

	rp.SetTechnique(m_pShader, szTechnique, 0);
	rp.SetBuffer(0, &staging);
	rp.SetOutputUAV(0, &gpu.buffers[dstId]);

	rp.BeginConstantUpdate();
	static CCryNameR paramName("SVO_BvhAppendParams");
	rp.SetConstant(paramName, Vec4(float(dstOffset), float(count), float(rowSize), 0.0f));

	rp.SetDispatchSize(groupsX, groupsY, 1);
	rp.PrepareResourcesForUse(GetDeviceObjectFactory().GetCoreCommandList());

	// A pass whose shader is still being compiled stays dirty and dispatches nothing. That happens right after a level
	// opens, which is exactly when the first meshes arrive. The caller has to know, or it would count as uploaded data
	// that never reached the buffer, and the rays would find an empty scene until something forced a new upload.
	if (rp.IsDirty())
		return false;

	SScopedComputeCommandList computeCommandList(false);
	rp.Execute(computeCommandList, EShaderStage_All);
	return true;
#endif
}

void CSvoRenderer::UpdateBvhGpuScene()
{
	SSvoBvhGpuScene& gpu = m_bvhGpu;
	gpu.bReady = false;

	if (e_svoTI_IntegrationMode != 3)
	{
		const bool hasScene = gpu.capacity[SSvoBvhGpuScene::eBuffer_Triangles] || gpu.atlasSize;
#if (CRY_RENDERER_DIRECT3D >= 120)
		// Code Modification - DX12 BVH Mode Transitions: Reuse upload buffers across rapid mode switches.
		// Expire them while the mode is idle so other modes recover the memory.
		static const bool retainUploads = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectionretainuploads") != nullptr;
		if (hasScene)
		{
			constexpr float uploadRetentionSeconds = 3.0f;
			if (retainUploads)
				gpu.uploadRetentionDeadline = gEnv->pTimer->GetAsyncCurTime() + uploadRetentionSeconds;
			ReleaseBvhGpuScene(retainUploads);
		}
		else if (gpu.uploadRetentionDeadline != 0.0f && gEnv->pTimer->GetAsyncCurTime() >= gpu.uploadRetentionDeadline)
		{
			gpu.uploadRetentionDeadline = 0.0f;
			ReleaseBvhGpuScene(false);
			static const bool logBackend = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectionbackendlog") != nullptr;
			if (logBackend)
				CryLogAlways("DX12 BVH upload retention expired: releasing inactive upload buffers");
		}
		// End of Code Modification - DX12 BVH Mode Transitions
#else
		if (hasScene)
			ReleaseBvhGpuScene(false);
#endif
		return;
	}

#if (CRY_RENDERER_DIRECT3D >= 120)
	// Code Modification - DX12 BVH Mode Transitions: Active BVH use ends the idle interval.
	gpu.uploadRetentionDeadline = 0.0f;
#endif
	const I3DEngine::SSvoBvhGeometry* pGeometry = m_texInfo.pBvhGeometry;
	I3DEngine::SSvoBvhInstances* pInstances = m_texInfo.pBvhInstances;
	if (!pGeometry || !pInstances || !m_pPasses)
		return;

	if (!CheckBvhMaterialAtlases())
		return;

	// ---- Mesh buffers. A new layout, or one that outgrew the buffers, starts over with fresh room to grow.
	const uint32 numNodes = pGeometry->numNodes;
	const uint32 numCorners = pGeometry->numTriangles * 3;
	if (gpu.layoutGeneration != pGeometry->layoutGeneration
	    || numNodes > gpu.capacity[SSvoBvhGpuScene::eBuffer_BlasNodes]
	    || numCorners > gpu.capacity[SSvoBvhGpuScene::eBuffer_Triangles])
	{
		// Code Modification - BVH Geometry Upload: Only the shader copy backend needs UAV views of the mesh buffers.
		uint32 flags = CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE;
		#if (CRY_RENDERER_DIRECT3D < 120)
			flags |= CDeviceObjectFactory::BIND_UNORDERED_ACCESS;
		#endif
		// End of Code Modification - BVH Geometry Upload
		// A quarter of spare room: enough that meshes trickling in rarely force a new allocation, without doubling the
		// memory of a large set.
		const uint32 nodeCapacity = numNodes + numNodes / 4 + 4096;
		const uint32 cornerCapacity = numCorners + numCorners / 4 + 3 * 4096;

		gpu.buffers[SSvoBvhGpuScene::eBuffer_BlasNodes].Create(nodeCapacity, 64, DXGI_FORMAT_UNKNOWN, flags, nullptr);
		gpu.buffers[SSvoBvhGpuScene::eBuffer_Triangles].Create(cornerCapacity, 16, DXGI_FORMAT_UNKNOWN, flags, nullptr);
		gpu.buffers[SSvoBvhGpuScene::eBuffer_Attributes].Create(cornerCapacity, 8, DXGI_FORMAT_UNKNOWN, flags, nullptr);
		// Code Modification - BVH Buffer Allocation Failure: Retire the partial layout before any draw can see it.
		if (!gpu.buffers[SSvoBvhGpuScene::eBuffer_BlasNodes].IsAvailable()
			|| !gpu.buffers[SSvoBvhGpuScene::eBuffer_Triangles].IsAvailable()
			|| !gpu.buffers[SSvoBvhGpuScene::eBuffer_Attributes].IsAvailable())
		{
			ReleaseBvhGpuScene(false);
			return;
		}
		// End of Code Modification - BVH Buffer Allocation Failure
		gpu.capacity[SSvoBvhGpuScene::eBuffer_BlasNodes] = nodeCapacity;
		gpu.capacity[SSvoBvhGpuScene::eBuffer_Triangles] = cornerCapacity;
		gpu.capacity[SSvoBvhGpuScene::eBuffer_Attributes] = cornerCapacity;

		gpu.layoutGeneration = pGeometry->layoutGeneration;
		gpu.numUploadedMeshes = 0;
		// Code Modification - SVOGI Deformable Reflections: Reallocation invalidates every uploaded mesh payload.
		gpu.uploadedMeshData.clear();
		gpu.uploadedGeometryGeneration = 0;
		// End of Code Modification - SVOGI Deformable Reflections
		// The instances on the GPU pointed into the old buffers.
		gpu.pInstances = nullptr;
		gpu.numTlasNodes = 0;
	}

	// ---- Meshes not on the GPU yet, oldest first, up to this frame's byte budget. Their places are contiguous (the
	// layout only grows at its end), so one copy per buffer moves the whole batch.
	const uint32 numMeshes = uint32(pGeometry->meshes.size());
	if (gpu.numUploadedMeshes < numMeshes)
	{
		const size_t budget = size_t(max(e_svoTI_BVH_UploadKBPerFrame, 64)) * 1024;
		const uint32 first = gpu.numUploadedMeshes;
		uint32 last = first;
		size_t bytes = 0;
		std::vector<uint8> nodes, triangles, attributes;

		while (last < numMeshes)
		{
			const I3DEngine::SSvoBvhMeshData& data = *pGeometry->meshes[last].pData;
			const size_t meshBytes = data.nodes.data.size() + data.triangles.data.size() + data.attributes.data.size();
			// A single mesh may exceed the budget; it still has to go, alone.
			if (last > first && bytes + meshBytes > budget)
				break;
			nodes.insert(nodes.end(), data.nodes.data.begin(), data.nodes.data.end());
			triangles.insert(triangles.end(), data.triangles.data.begin(), data.triangles.data.end());
			attributes.insert(attributes.end(), data.attributes.data.begin(), data.attributes.data.end());
			bytes += meshBytes;
			++last;
		}

		const I3DEngine::SSvoBvhMeshRange& firstRange = pGeometry->meshes[first];
		const bool bNodes = AppendBvhElements(m_pPasses->m_passBvhAppendNodes, "BvhAppendNodes", 0, SSvoBvhGpuScene::eBuffer_BlasNodes,
		                                      nodes.data(), uint32(nodes.size() / 64), 64, firstRange.nodeOffset);
		const bool bTriangles = AppendBvhElements(m_pPasses->m_passBvhAppendTriangles, "BvhAppendTriangles", 1, SSvoBvhGpuScene::eBuffer_Triangles,
		                                          triangles.data(), uint32(triangles.size() / 16), 16, firstRange.triOffset * 3);
		const bool bAttributes = AppendBvhElements(m_pPasses->m_passBvhAppendAttributes, "BvhAppendAttributes", 2, SSvoBvhGpuScene::eBuffer_Attributes,
		                                           attributes.data(), uint32(attributes.size() / 8), 8, firstRange.triOffset * 3);

		// The batch only counts when all three copies ran; otherwise the same meshes are sent again next frame. Copying a
		// batch twice is harmless, it writes the same data to the same places.
		if (bNodes && bTriangles && bAttributes)
		{
			gpu.numUploadedMeshes = last;
			// Code Modification - SVOGI Deformable Reflections: Record the exact pose sent in this batch.
			for (uint32 i = first; i < last; ++i)
				gpu.uploadedMeshData.push_back(pGeometry->meshes[i].pData);
			// End of Code Modification - SVOGI Deformable Reflections
		}
	}

	// Code Modification - SVOGI Deformable Reflections: Apply revised mesh ranges before publishing the matching TLAS.
	if (gpu.numUploadedMeshes == numMeshes && gpu.uploadedGeometryGeneration != pGeometry->generation)
	{
		for (uint32 i = 0; i < numMeshes; ++i)
		{
			const I3DEngine::SSvoBvhMeshRange& range = pGeometry->meshes[i];
			if (gpu.uploadedMeshData[i] == range.pData)
				continue;
			const I3DEngine::SSvoBvhMeshData& data = *range.pData;
			if (!AppendBvhElements(m_pPasses->m_passBvhAppendNodes, "BvhAppendNodes", 0, SSvoBvhGpuScene::eBuffer_BlasNodes,
			                       data.nodes.data.data(), data.nodes.Count(), data.nodes.stride, range.nodeOffset)
			    || !AppendBvhElements(m_pPasses->m_passBvhAppendTriangles, "BvhAppendTriangles", 1, SSvoBvhGpuScene::eBuffer_Triangles,
			                          data.triangles.data.data(), data.triangles.Count(), data.triangles.stride, range.triOffset * 3)
			    || !AppendBvhElements(m_pPasses->m_passBvhAppendAttributes, "BvhAppendAttributes", 2, SSvoBvhGpuScene::eBuffer_Attributes,
			                          data.attributes.data.data(), data.attributes.Count(), data.attributes.stride, range.triOffset * 3))
			{
				// A partial upload must never be traced against the previous TLAS.
				gpu.pInstances = nullptr;
				gpu.numTlasNodes = 0;
				return;
			}

			gpu.uploadedMeshData[i] = range.pData;
		}
		gpu.uploadedGeometryGeneration = pGeometry->generation;
	}
	// End of Code Modification - SVOGI Deformable Reflections

	// ---- Instances. A snapshot is taken over only when every mesh it can point at is on the GPU; until then the
	// previous one stays, and it stays valid because no mesh ever moves within a layout.
	if (pInstances->tlasNodes.Count() == 0)
	{
		gpu.pInstances = nullptr;
		gpu.numTlasNodes = 0;
	}
	else if (gpu.pInstances != pInstances && gpu.numUploadedMeshes == numMeshes && pInstances->geometryGeneration == pGeometry->generation)
	{
		// Code Modification - BVH Buffer Allocation Failure: A partial instance upload cannot be used with the previous snapshot.
		if (!UploadBvhBuffer(SSvoBvhGpuScene::eBuffer_TlasNodes, pInstances->tlasNodes.data.data(), pInstances->tlasNodes.Count(), pInstances->tlasNodes.stride)
			|| !UploadBvhBuffer(SSvoBvhGpuScene::eBuffer_Instances, pInstances->instances.data.data(), pInstances->instances.Count(), pInstances->instances.stride))
		{
			gpu.pInstances = nullptr;
			gpu.numTlasNodes = 0;
			return;
		}
		// End of Code Modification - BVH Buffer Allocation Failure
		gpu.pInstances = pInstances;
		gpu.numTlasNodes = pInstances->tlasNodes.Count();
		// Code Modification - BVH Material Uploads: Instance updates can leave the resolved material table unchanged.
		// Keep its GPU copy for the byte comparison below, including when vegetation publishes a new pose.
	}

	if (!gpu.pInstances)
		return;

	// ---- Material records of the instances on the GPU. The 3D engine leaves the atlas slice open, because only the
	// renderer knows which textures are loaded and where they sit. Slices can move when the least recently used one is
	// replaced, so this runs every frame; it is a few hundred records.
	// Code Modification - BVH Hair Texture Coordinates: Resolve atlas slices using the shared material stride.
	using SMaterialRecord = I3DEngine::SSvoBvhMaterial;
	const I3DEngine::SSvoBvhInstances& active = *gpu.pInstances;
	const uint32 numMaterials = active.materials.Count();
	gpu.materials = active.materials.data;
	SMaterialRecord* pRecords = reinterpret_cast<SMaterialRecord*>(gpu.materials.data());

	// Alpha tested materials ask for their slices first: without its texture a cut out surface cannot be drawn
	// correctly at all, while an opaque one still has its average colour.
	for (int pass = 0; pass < 2; ++pass)
	{
		for (uint32 i = 0; i < numMaterials; ++i)
		{
			// Code Modification - SVOGI Triangle Reflections Terrain: Terrain records read their colour elsewhere.
			if (pRecords[i].emissiveAndSlice[3] < -1.5f)
				continue;
			// End of Code Modification - SVOGI Triangle Reflections Terrain
			const float alphaRef = pRecords[i].diffuseAndAlphaRef[3];
			const bool bAlphaTested = alphaRef > 0.0f && alphaRef <= 1.0f;
			if (bAlphaTested != (pass == 0))
				continue;

			const int sliceCode = GetBvhMaterialSliceCode(active.materialTextureIds[i]);
			pRecords[i].emissiveAndSlice[3] = float(sliceCode);
			if (sliceCode >= 0)
				continue;

			if (bAlphaTested)
			{
				// No texture, so no cut out shape. Treating the surface as solid would turn leaves and hair cards into
				// opaque plates; the ray ignores it instead, and the voxel reflection shows through until the texture
				// has its slice.
				pRecords[i].diffuseAndAlphaRef[3] = 2.0f;
			}
			else
			{
				const Vec3& tint = active.materialFallbackTints[i];
				pRecords[i].diffuseAndAlphaRef[0] *= tint.x;
				pRecords[i].diffuseAndAlphaRef[1] *= tint.y;
				pRecords[i].diffuseAndAlphaRef[2] *= tint.z;
			}
		}
	}
	// Code Modification - BVH Hit Materials: Reserve base-color and alpha slices first, then request the extra maps.
	if (e_svoTI_BVH_HitMaterialMaps && active.hitMaterialMaps.size() == numMaterials)
	{
		std::vector<I3DEngine::SSvoBvhHitMaterialMaps> slices;
		slices.reserve(numMaterials);
		for (const auto& source : active.hitMaterialMaps)
		{
			const Vec4i& ids = source.maps;
			auto& resolved = slices.emplace_back(source);
			// Code Modification - BVH Emittance: An unresolved map must not behave like an unmasked emitter.
			const int emittanceSlice = GetBvhMaterialSliceCode(ids.w);
			resolved.maps = Vec4i(GetBvhMaterialSliceCode(ids.x), GetBvhMaterialSliceCode(ids.y),
				GetBvhMaterialSliceCode(ids.z), ids.w > 0 && emittanceSlice < 0 ? -2 : emittanceSlice);
			// End of Code Modification - BVH Emittance
		}
		// Code Modification - BVH Hit Material Detail: Give the regular material maps priority over tiled details.
		for (auto& resolved : slices)
			resolved.detailMap = GetBvhMaterialSliceCode(resolved.detailMap);
		// End of Code Modification - BVH Hit Material Detail
		if (!gpu.buffers[SSvoBvhGpuScene::eBuffer_HitMaterialMaps].IsAvailable()
			|| gpu.uploadedHitMaps.size() != slices.size()
			|| memcmp(gpu.uploadedHitMaps.data(), slices.data(), slices.size() * sizeof(slices[0])) != 0)
		{
			// Code Modification - BVH Buffer Allocation Failure: Retry before publishing the material map cache.
			if (!UploadBvhBuffer(SSvoBvhGpuScene::eBuffer_HitMaterialMaps, slices.data(), numMaterials, sizeof(slices[0])))
				return;
			gpu.uploadedHitMaps.swap(slices);
		}
	}
	// End of Code Modification - BVH Hit Materials
	UploadBvhMaterialAtlases();

	if (!gpu.buffers[SSvoBvhGpuScene::eBuffer_Materials].IsAvailable() || gpu.materials != gpu.uploadedMaterials)
	{
		// Code Modification - BVH Buffer Allocation Failure: Keep the pending materials for retry.
		if (!UploadBvhBuffer(SSvoBvhGpuScene::eBuffer_Materials, gpu.materials.data(), numMaterials, sizeof(SMaterialRecord)))
			return;
		gpu.uploadedMaterials = gpu.materials;
	}

	gpu.bReady = true;
}
// End of Code Modification - SVOGI Triangle Reflections GPU Scene

// Code Modification - SVOGI Triangle Reflections Material Atlas: Diffuse textures of the reflected materials, copied
// mip by mip into texture arrays the trace shaders can index by slice.
bool CSvoRenderer::CheckBvhMaterialAtlases()
{
	SSvoBvhGpuScene& gpu = m_bvhGpu;

	int size = 64;
	while (size < e_svoTI_BVH_MaterialTexRes && size < 2048)
		size *= 2;
	const int numSlices = clamp_tpl(e_svoTI_BVH_MaterialSlices, 1, 1023);

	if (gpu.atlasSize == size && gpu.atlases[0].pTexArray && int(gpu.atlases[0].items.size()) == numSlices)
		return true;

	// One uncompressed array, plus the scratch target every texture is prepared in. Both carry the full mip chain, so
	// all levels of a slice can be copied over in one go.
	SSvoBvhMaterialAtlas& atlas = gpu.atlases[0];
	stack_string name;
	name.Format("$SvoBvhMaterialAtlas_%d_%d", size, numSlices);
	atlas.pTexArray = CTexture::GetOrCreateTextureArray(name.c_str(), size, size, numSlices, CTexture::CalcNumMips(size, size), eTT_2DArray, FT_DONT_STREAM, eTF_R8G8B8A8);
	atlas.items.assign(numSlices, SSvoBvhMaterialAtlas::SItem());
	name.Format("$SvoBvhMaterialScratch_%d", size);
	gpu.pAtlasScratch = CTexture::GetOrCreateRenderTarget(name.c_str(), size, size, Clr_Unknown, eTT_2D, FT_DONT_STREAM | FT_FORCE_MIPS, eTF_R8G8B8A8);
	if (!atlas.pTexArray || (atlas.pTexArray->GetFlags() & FT_FAILED)
	    || !gpu.pAtlasScratch || (gpu.pAtlasScratch->GetFlags() & FT_FAILED)
	    || gpu.pAtlasScratch->GetNumMips() != atlas.pTexArray->GetNumMips())
	{
		gpu.atlasSize = 0;
		return false;
	}

	gpu.atlasSize = size;
	// Every slice assignment is gone with the old arrays.
	gpu.uploadedMaterials.clear();
	return true;
}

// Returns slice + array * 1024 + first copied mip * 4096 (see SvoBvhSampleMaterialAtlas), or -1 when the texture cannot
// be sampled from an atlas this frame.
int CSvoRenderer::GetBvhMaterialSliceCode(int textureId)
{
	SSvoBvhGpuScene& gpu = m_bvhGpu;
	SSvoBvhMaterialAtlas& atlas = gpu.atlases[0];

	// Any loaded 2D texture can be drawn into a slice, whatever its size, aspect or format.
	CTexture* pTexture = textureId > 0 ? CTexture::GetByID(textureId) : nullptr;
	if (!pTexture || !atlas.pTexArray || !pTexture->IsLoaded() || pTexture->GetTexType() != eTT_2D || !pTexture->GetDevTexture())
		return -1;

	const int frame = gRenDev->GetRenderFrameID();

	int slice = -1;
	int oldestSlice = -1;
	int oldestFrame = frame;
	for (int i = 0, n = int(atlas.items.size()); i < n; ++i)
	{
		if (atlas.items[i].pTexture == pTexture)
		{
			slice = i;
			break;
		}
		if (atlas.items[i].accessFrame < oldestFrame)
		{
			oldestFrame = atlas.items[i].accessFrame;
			oldestSlice = i;
		}
	}

	if (slice < 0)
	{
		// Every slice was used this frame: the texture waits, its material shows the average colour meanwhile.
		if (oldestSlice < 0)
			return -1;
		slice = oldestSlice;
		atlas.items[slice].pTexture = pTexture;
		atlas.items[slice].lowestTransferredMip = 100;
	}

	SSvoBvhMaterialAtlas::SItem& item = atlas.items[slice];
	item.accessFrame = frame;

	// Nothing drawn yet: the slice still holds the previous texture.
	if (item.lowestTransferredMip >= 100)
		return -1;

	return slice;
}

void CSvoRenderer::UploadBvhMaterialAtlases()
{
	SSvoBvhGpuScene& gpu = m_bvhGpu;
	SSvoBvhMaterialAtlas& atlas = gpu.atlases[0];
	if (!atlas.pTexArray || !gpu.pAtlasScratch || !CShaderMan::s_shPostEffects)
		return;

	const int frame = gRenDev->GetRenderFrameID();
	const int atlasSize = atlas.pTexArray->GetWidth();
	const int numMips = atlas.pTexArray->GetNumMips();
	// Each fill is a draw, a mip chain and a copy. A few per frame keep a newly entered area from stalling the frame;
	// the materials still waiting show their average colour for those frames.
	int fillsLeft = 4;

	for (uint32 slice = 0, numSlices = uint32(atlas.items.size()); slice < numSlices && fillsLeft > 0; ++slice)
	{
		SSvoBvhMaterialAtlas::SItem& item = atlas.items[slice];
		if (!item.pTexture || item.accessFrame != frame)
			continue;

		CTexture* pSource = item.pTexture;
		const int sourceSize = max(pSource->GetWidth(), pSource->GetHeight());
		const int8 availableMip = pSource->IsStreamed() ? pSource->StreamGetLoadedMip() : 0;

		// Ask the streamer for more only while the texture holds less detail than a slice can show.
		if (pSource->IsStreamed() && availableMip > 0 && (sourceSize >> availableMip) < atlasSize)
		{
			pSource->PrecacheAsynchronously(0.0f, FPR_STARTLOADING | FPR_HIGHPRIORITY, pSource->GetStreamRoundInfo(0).nRoundUpdateId + 1);
			pSource->PrecacheAsynchronously(0.0f, FPR_STARTLOADING | FPR_HIGHPRIORITY, pSource->GetStreamRoundInfo(1).nRoundUpdateId + 1);
		}

		// Fill a new slice, or one whose texture has since loaded a finer level the slice can still gain from.
		const bool bNeverFilled = item.lowestTransferredMip >= 100;
		if (!bNeverFilled)
		{
			const bool bNothingFiner = availableMip >= item.lowestTransferredMip;
			const bool bSliceAlreadyFull = (sourceSize >> item.lowestTransferredMip) >= atlasSize;
			if (bNothingFiner || bSliceAlreadyFull)
				continue;
		}

		// 1. Resize the texture into the scratch target. The default view of an sRGB texture converts to linear when
		//    it is read, so the slice ends up holding linear colour and the reflection shader uses it as it is.
		static CCryNameTSCRC techTexToTex("TextureToTexture");
		CSvoFullscreenPass& rp = m_pPasses->m_passBvhAtlasBlit;
		rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_None);
		rp.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
		rp.SetRenderTarget(0, gpu.pAtlasScratch);
		// Code Modification - BVH Hit Materials: UNORM atlas slices must preserve the sign of signed normal maps.
		const ETEX_Format sourceFormat = pSource->GetDstFormat();
		const bool bSigned = sourceFormat == eTF_BC5S || sourceFormat == eTF_R8G8S || sourceFormat == eTF_R16G16S
			|| sourceFormat == eTF_R8G8B8A8S || sourceFormat == eTF_R16G16B16A16S;
		static CCryNameTSCRC techSignedToUnorm("TextureSignedXYToUnorm");
		rp.SetTechnique(CShaderMan::s_shPostEffects, bSigned ? techSignedToUnorm : techTexToTex, 0);
		rp.SetState(GS_NODEPTHTEST);
		rp.SetTextureSamplerPair(0, pSource, EDefaultSamplerStates::TrilinearClamp);
		rp.BeginConstantUpdate();
		// The draw does nothing while its shader is still compiling; the slice then stays unfilled and is tried again.
		if (!rp.Execute())
			continue;

		// Code Modification - BVH Gloss Mips: Use the authored filtering for the single-channel BC4
		// smoothness maps. Averaging the atlas base level again loses the source mip's contrast.
		CTexture* pAuthoredMipSource = sourceFormat == eTF_BC4U && pSource->GetNumMips() > 1 ? pSource : nullptr;
		m_pPasses->m_passBvhAtlasMips.Execute(gpu.pAtlasScratch, 0, pAuthoredMipSource);
		// End of Code Modification - BVH Gloss Mips

		// 3. Copy all levels into the slice. Same format and size on both sides, so this is a plain copy.
		const SResourceRegionMapping mapping =
		{
			{ 0, 0, 0, 0 },                                                         // src position
			{ 0, 0, 0, D3D11CalcSubresource(0, slice, numMips) },                   // dst position
			{ UINT(atlasSize), UINT(atlasSize), 1, UINT(numMips) },                 // size
			D3D11_COPY_NO_OVERWRITE_REVERT
		};
		GetDeviceObjectFactory().GetCoreCommandList().GetCopyInterface()->Copy(
			gpu.pAtlasScratch->GetDevTexture(),
			atlas.pTexArray->GetDevTexture(),
			mapping);

		item.lowestTransferredMip = availableMip;
		--fillsLeft;
	}
}
// End of Code Modification - SVOGI Triangle Reflections Material Atlas

// Code Modification - SVOGI Triangle Reflections Passes: Traces the reflection of smooth pixels against the triangles
// of the scene and lays it over the voxel specular. Runs after the voxel passes, so the voxel result is there for
// every pixel the triangles do not answer.
// One body serves every technique that needs the receiver, the scene buffers and the voxel lighting inputs: the software
// trace, and on the hardware backend the ray generation and the shading of the hits the GPU found.
// Code Modification - BVH DXR Fallback: Report whether the selected producer ran.
bool CSvoRenderer::BvhReflectionShadePass(CSvoFullscreenPass& rp, const char* szTechnique, CTexture* pTarget, CTexture* pSecondTarget, CTexture* pHardwareHit, CTexture* pHardwareIds, bool bRayGen)
{
	SSvoBvhGpuScene& gpu = m_bvhGpu;

	// Code Modification - SVOGI Reflection Fog: Ray generation skips fog, but the shading passes may write metadata.
	const bool bReflectionFog = !bRayGen && IsReflectionFogActive();
	// Code Modification - BVH Hit Materials: Compile the extra sampling out of ray generation and the legacy path.
	const bool bHitMaps = !bRayGen && e_svoTI_BVH_HitMaterialMaps && gpu.pInstances
		&& gpu.uploadedHitMaps.size() == gpu.pInstances->materials.Count() && !gpu.uploadedHitMaps.empty()
		&& gpu.buffers[SSvoBvhGpuScene::eBuffer_HitMaterialMaps].GetDevBuffer();
	const uint64 hitFlags = bHitMaps ? g_HWSR_MaskBit[HWSR_DECAL_TEXGEN_2D] : 0;
	// Code Modification - SVOGI Screen Depth Trace History: Ray generation and non-matching views have no screen colour source.
	CTexture* pScreenHistory = bRayGen ? nullptr : GetScreenDepthTraceHistory();
	const uint64 screenTraceMask = pScreenHistory ? 0 : g_HWSR_MaskBit[HWSR_BLEND_WITH_TERRAIN_COLOR];
	// Code Modification - BVH Screen Depth Trace Motion: Test rejecting stale HDR for moving raster hits.
	static const bool testDepthTraceMotion = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectiondepthtracemotion") != nullptr;
	CTexture* pVelocity = testDepthTraceMotion && pScreenHistory ? GetUtils().GetVelocityObjectRT(RenderView()) : nullptr;
	const bool useVelocity = CTexture::IsTextureExist(pVelocity);
	const uint64 motionFlag = useVelocity ? g_HWSR_MaskBit[HWSR_SAMPLE6] : 0;
	rp.SetTechnique(m_pShader, szTechnique, (GetRunTimeFlags(false) & ~screenTraceMask) | GetReflectionFogFlags(bReflectionFog) | hitFlags | motionFlag);
	if (useVelocity)
		rp.SetTexture(8, pVelocity);
	// End of Code Modification - BVH Screen Depth Trace Motion
	// End of Code Modification - SVOGI Screen Depth Trace History
	if (bHitMaps)
		rp.SetBuffer(58, &gpu.buffers[SSvoBvhGpuScene::eBuffer_HitMaterialMaps]);
	// End of Code Modification - BVH Hit Materials
	// End of Code Modification - SVOGI Reflection Fog
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);
	rp.SetRenderTarget(0, pTarget);
	// Code Modification - BVH Reflection Denoiser: Drop the previous metadata attachment when switching off.
	rp.SetRenderTarget(1, pSecondTarget);
	rp.SetRequireWorldPos(true);
	rp.SetRequirePerViewConstantBuffer(true);

	// The hit is lit with the voxel lighting functions, which read the same textures as the cone trace pass.
	SetupRsmSunTextures(rp);
	SetupSvoTexturesForRead(m_texInfo, rp, (e_svoTI_Active ? e_svoTI_NumberOfBounces : 0), 0, 0);
	// Code Modification - SVOGI Dynamic Sky Environment: Triangle rays that find nothing read the live sky as well.
	BindSkyEnvironment(rp, false);
	// End of Code Modification - SVOGI Dynamic Sky Environment
	// Code Modification - SVOGI Reflection Fog
	BindReflectionFogTextures(rp, bReflectionFog);
	// End of Code Modification - SVOGI Reflection Fog
	SetupGBufferTextures(rp);

	// Code Modification - SVOGI Screen Depth Trace History
	if (pScreenHistory)
		rp.SetTexture(12, pScreenHistory);
	// End of Code Modification - SVOGI Screen Depth Trace History

	const bool setupCloudShadows = gcpRendD3D->m_bShadowsEnabled && gcpRendD3D->m_bCloudShadowsEnabled;
	rp.SetTexture(15, (setupCloudShadows && gcpRendD3D->GetCloudShadowTextureId() > 0) ? CTexture::GetByID(gcpRendD3D->GetCloudShadowTextureId()) : CRendererResources::s_ptexWhite);

	// Slots as declared in CommonSVOBvh.cfi.
	rp.SetBuffer(50, &gpu.buffers[SSvoBvhGpuScene::eBuffer_TlasNodes]);
	rp.SetBuffer(51, &gpu.buffers[SSvoBvhGpuScene::eBuffer_Instances]);
	rp.SetBuffer(52, &gpu.buffers[SSvoBvhGpuScene::eBuffer_BlasNodes]);
	rp.SetBuffer(53, &gpu.buffers[SSvoBvhGpuScene::eBuffer_Triangles]);
	rp.SetBuffer(54, &gpu.buffers[SSvoBvhGpuScene::eBuffer_Attributes]);
	rp.SetBuffer(55, &gpu.buffers[SSvoBvhGpuScene::eBuffer_Materials]);
	rp.SetTexture(56, gpu.atlases[0].pTexArray);
	// Code Modification - SVOGI Triangle Reflections Terrain: The terrain colour pool; its first item covers the whole level.
	{
		int terrainColor = 0, terrainNormal = 0, terrainHeight = 0;
		if (ITerrain* pTerrain = gEnv->p3DEngine->GetITerrain())
			pTerrain->GetAtlasTexId(terrainColor, terrainNormal, terrainHeight);
		CTexture* pTerrainColor = terrainColor > 0 ? CTexture::GetByID(terrainColor) : nullptr;
		// Through its sRGB view, as the terrain renderer binds it (CSceneGBufferStage), so the shader reads linear colour.
		if (pTerrainColor && CTexture::IsTextureExist(pTerrainColor))
			rp.SetTexture(63, pTerrainColor, EDefaultResourceViews::sRGB);
		else
			rp.SetTexture(63, CRendererResources::s_ptexGray);
	}
	// End of Code Modification - SVOGI Triangle Reflections Terrain
	if (pHardwareHit && pHardwareIds)
	{
		rp.SetTexture(61, pHardwareHit);
		rp.SetTexture(62, pHardwareIds);
	}

	SetupCommonSamplers(rp);

	rp.BeginConstantUpdate();
	SetupCommonConstants(&m_pPasses->m_tsSpec, rp, pTarget);
	SetupRsmSunConstants(rp);
	// The lights the voxel lighting was injected with; the hit is lit by the same ones.
	SetupLightSources(m_arrLightsStatic, rp);

	const CCamera& camera = RenderView()->GetCamera(CCamera::eEye_Left);
	const float pixelAngle = 2.0f * tanf(camera.GetFov() * 0.5f) / float(max(pTarget->GetHeight(), 1));

	static CCryNameR paramName0("SVO_BvhParams0");
	static CCryNameR paramName1("SVO_BvhParams1");
	static CCryNameR paramName2("SVO_BvhParams2");
	static CCryNameR paramName3("SVO_BvhParams3");
	// Code Modification - BVH Hit Indirect Cost: The unused trace parameter carries the quality setting to both backends.
	// Code Modification - BVH Secondary Hit Indirect: A global reduction takes priority over the secondary-only setting.
	const float reducedIndirectGather = e_svoTI_BVH_HitIndirectCones == 3 ? 1.0f : (e_svoTI_BVH_HitSecondaryIndirectCones == 3 ? 2.0f : 0.0f);
	// End of Code Modification - BVH Secondary Hit Indirect
	const Vec4 params0(max(e_svoTI_BVH_MaxDistRay, 0.0f), max(e_svoTI_BVH_MaxDistCam, 0.0f),
	                   clamp_tpl(e_svoTI_BVH_MinSmoothness, 0.0f, 1.0f), reducedIndirectGather);
	// End of Code Modification - BVH Hit Indirect Cost
	// w = divider of the trace resolution (1 / e_svoTI_BVH_ResScale); the compose pass upsamples when it is above 1.
	const Vec4 params1(float(e_svoTI_BVH_Debug), e_svoTI_BVH_SunShadowRay ? 1.0f : 0.0f, max(e_svoTI_BVH_HitIndirect, 0.0f), 1.0f / clamp_tpl(e_svoTI_BVH_ResScale, 0.25f, 1.0f));
	const Vec4 params2(float(pTarget->GetWidth()), float(pTarget->GetHeight()), 1.0f / float(pTarget->GetWidth()), 1.0f / float(pTarget->GetHeight()));
	// What a ray that finds no triangle shows is decided by this control alone. The screen space depth trace of the level
	// is part of the voxel reflection, so it reaches smooth pixels only as far as this lets the voxel reflection through;
	// tying the two together automatically brought the soft voxel shapes back whenever the trace was on.
	const float voxelFallback = clamp_tpl(e_svoTI_BVH_VoxelFallback, 0.0f, 1.0f);
	const Vec4 params3(pixelAngle, float(gpu.atlasSize), float(clamp_tpl(e_svoTI_BVH_Samples, 1, 4)), voxelFallback);
	rp.SetConstantArray(paramName0, &params0, 1);
	rp.SetConstantArray(paramName1, &params1, 1);
	rp.SetConstantArray(paramName2, &params2, 1);
	rp.SetConstantArray(paramName3, &params3, 1);
	// Code Modification - BVH Traversal Bounds: The instance allocation includes room for streaming.
	static CCryNameR sceneCountsName("SVO_BvhSceneCounts");
	const Vec4 sceneCounts(float(gpu.numTlasNodes), gpu.pInstances ? float(gpu.pInstances->instances.Count()) : 0.0f, 0.0f, 0.0f);
	rp.SetConstantArray(sceneCountsName, &sceneCounts, 1);
	// End of Code Modification - BVH Traversal Bounds
	static CCryNameR paramName4("SVO_BvhParams4");
	// The same multiplier the lighting of the scene applies to the sun's highlight (time of day, "Sun specular multiplier").
	const float sunSpecularMultiplier = gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_SUN_SPECULAR_MULTIPLIER);
	// Code Modification - BVH Reflection Temporal History: Keep rays stable when there is no compatible history to filter them.
	const bool bHardware = bRayGen || pHardwareHit != nullptr;
	const bool bVaryRays = e_svoTI_BVH_ReflectionDenoiser == 2 && e_svoTI_BVH_Debug == 0
		&& (bRayGen || pSecondTarget) && CanReuseBvhReflectionHistory(bHardware, pTarget->GetWidth(), pTarget->GetHeight());
	const float samplePhase = bVaryRays
		? float((RenderView()->GetFrameId() & 63) + 1) : 0.0f;
	// Code Modification - BVH Reflection Temporal History: Only the temporal pass needs hit identity.
	const Vec4 params4(max(e_svoTI_BVH_HitSpecular, 0.0f), max(sunSpecularMultiplier, 0.0f), samplePhase,
		e_svoTI_BVH_ReflectionDenoiser == 2 && pSecondTarget ? 1.0f : 0.0f);
	rp.SetConstantArray(paramName4, &params4, 1);
	// Code Modification - BVH Mirror Ray Density: Use the same parity for ray generation and shading.
	const bool bMirrorCheckerboard = e_svoTI_BVH_MirrorCheckerboard && e_svoTI_BVH_ReflectionDenoiser > 0
		&& !e_svoTI_BVH_Debug && e_svoTI_BVH_ResScale >= 1.0f;
	const Vec4 mirrorSampling(bMirrorCheckerboard ? float((RenderView()->GetFrameId() & 1) + 1) : 0.0f, 0, 0, 0);
	rp.SetConstantArray(CCryNameR("SVO_BvhMirrorSampling"), &mirrorSampling, 1);
	// End of Code Modification - BVH Mirror Ray Density
	// Code Modification - SVOGI Triangle Reflections Terrain: Mapping of the terrain base colour, from the snapshot.
	static CCryNameR paramNameTerrain("SVO_BvhTerrainParams");
	const Vec4 terrainParams = gpu.pInstances ? gpu.pInstances->terrainBaseTexGen : Vec4(0.0f, 0.0f, 0.0f, 0.0f);
	rp.SetConstantArray(paramNameTerrain, &terrainParams, 1);
	// End of Code Modification - SVOGI Triangle Reflections Terrain
	// Code Modification - SVOGI Reflection Fog
	SetupReflectionFogConstants(rp, bReflectionFog);
	// End of Code Modification - SVOGI Reflection Fog

	return rp.Execute();
}

// Code Modification - BVH Reflection Stability: A failed trace can leave the target holding an older frame.
bool CSvoRenderer::BvhReflectionTracePass(CTexture* pMetadata)
{
	// Code Modification - BVH GPU Profiling: Compare the fused software trace and lighting with the DXR passes.
	PROFILE_LABEL_SCOPE("TI_BVH_SW_TRACE_SHADE");
	const char* technique = pMetadata ? "BvhReflectionTraceMetaPass" : "BvhReflectionTracePass";
	return BvhReflectionShadePass(m_pPasses->m_passBvhTrace, technique, m_pPasses->pRT_BVH_TRACE, pMetadata, nullptr, nullptr);
}
// End of Code Modification - BVH Reflection Stability

// Code Modification - BVH Reflection Denoiser: Filter the raw reflection before applying voxel fallback.
bool CSvoRenderer::BvhReflectionReconstructPass(CTexture* pMetadata)
{
	PROFILE_LABEL_SCOPE("TI_BVH_RECONSTRUCTION");
	CSvoFullscreenPass& rp = m_pPasses->m_passBvhReconstruct;
	CTexture* pTrace = m_pPasses->pRT_BVH_TRACE;
	rp.SetTechnique(m_pShader, "BvhReflectionReconstructPass", GetRunTimeFlags(false));
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);
	rp.SetRenderTarget(0, m_pPasses->pRT_BVH_RECON);
	rp.SetRequireWorldPos(true);
	rp.SetRequirePerViewConstantBuffer(true);
	SetupGBufferTextures(rp);
	rp.SetTexture(59, pTrace);
	// Keep the metadata binding within the shared DX11/DX12 SRV range.
	rp.SetTexture(57, pMetadata);
	SetupCommonSamplers(rp);

	rp.BeginConstantUpdate();
	SetupCommonConstants(&m_pPasses->m_tsSpec, rp, m_pPasses->pRT_BVH_RECON);
	const float width = float(pTrace->GetWidth());
	const float height = float(pTrace->GetHeight());
	const Vec4 params1(0.0f, 0.0f, 0.0f, 1.0f / clamp_tpl(e_svoTI_BVH_ResScale, 0.25f, 1.0f));
	const Vec4 params2(width, height, 1.0f / width, 1.0f / height);
	rp.SetConstantArray(CCryNameR("SVO_BvhParams1"), &params1, 1);
	rp.SetConstantArray(CCryNameR("SVO_BvhParams2"), &params2, 1);
	// Code Modification - BVH Mirror Ray Density: Reconstruct missing mirror samples in the shared spatial pass.
	const bool bMirrorCheckerboard = e_svoTI_BVH_MirrorCheckerboard && !e_svoTI_BVH_Debug && e_svoTI_BVH_ResScale >= 1.0f;
	const Vec4 mirrorSampling(bMirrorCheckerboard ? float((RenderView()->GetFrameId() & 1) + 1) : 0.0f,
	                          e_svoTI_BVH_MirrorCheckerboard == 2 ? 1.0f : 0.0f, 0, 0);
	rp.SetConstantArray(CCryNameR("SVO_BvhMirrorSampling"), &mirrorSampling, 1);
	// End of Code Modification - BVH Mirror Ray Density
	return rp.Execute();
}
// End of Code Modification - BVH Reflection Denoiser

// Code Modification - BVH Reflection Temporal History: Share the eligibility test between tracing and accumulation.
void CSvoRenderer::GetBvhReflectionHistorySettings(Vec4& traceSettings, Vec4& shadingSettings) const
{
	// Code Modification - BVH Hit Indirect Cost: Discard history after changing the diffuse gather directions.
	const int shadingFlags = (e_svoTI_BVH_SunShadowRay ? 1 : 0)
		| (e_svoTI_BVH_HitMaterialMaps ? 2 : 0) | (e_svoTI_SSDepthTrace ? 4 : 0)
		| (e_svoTI_BVH_HitIndirectCones == 3 ? 8 : 0)
		// Code Modification - BVH Secondary Hit Indirect: Invalidate history only when the effective secondary gather changes.
		| (e_svoTI_BVH_HitIndirectCones != 3 && e_svoTI_BVH_HitSecondaryIndirectCones == 3 ? 16 : 0)
		// Code Modification - BVH Mirror Ray Density: Reject history after toggling the coverage pattern.
		| (e_svoTI_BVH_MirrorCheckerboard && e_svoTI_BVH_ResScale >= 1.0f ? 32 : 0)
		| (e_svoTI_BVH_MirrorCheckerboard == 2 && e_svoTI_BVH_ResScale >= 1.0f ? 64 : 0);
		// End of Code Modification - BVH Mirror Ray Density
	// End of Code Modification - BVH Secondary Hit Indirect
	// End of Code Modification - BVH Hit Indirect Cost
	traceSettings = Vec4(e_svoTI_BVH_MinSmoothness, e_svoTI_BVH_MaxDistCam, e_svoTI_BVH_MaxDistRay, float(e_svoTI_BVH_Samples));
	shadingSettings = Vec4(e_svoTI_BVH_HitIndirect, e_svoTI_BVH_HitSpecular, e_svoTI_BVH_VoxelFallback, float(shadingFlags));
}

bool CSvoRenderer::CanReuseBvhReflectionHistory(bool bHardware, int width, int height) const
{
	const SSvoPrimitivePasses& passes = *m_pPasses;
	const CRenderView& view = *RenderView();
	if (view.GetCurrentEye() != CCamera::eEye_Left || passes.bvhHistoryFrame < 0
	    || passes.bvhHistoryFrame + 1 != view.GetFrameId())
		return false;
	const SRenderViewInfo& viewInfo = view.GetViewInfo(CCamera::eEye_Left);
	const CCamera& camera = view.GetCamera(CCamera::eEye_Left);
	const int readIndex = passes.bvhHistoryIndex;
	Vec4 traceSettings, shadingSettings;
	GetBvhReflectionHistorySettings(traceSettings, shadingSettings);
	return passes.pRT_BVH_HISTORY[readIndex] && passes.pRT_BVH_HISTORY[readIndex]->GetDevTexture()
		&& passes.pRT_BVH_HISTORY_GUIDE[readIndex] && passes.pRT_BVH_HISTORY_GUIDE[readIndex]->GetDevTexture()
		&& passes.pRT_BVH_HISTORY[readIndex]->GetWidth() == width && passes.pRT_BVH_HISTORY[readIndex]->GetHeight() == height
		&& passes.bBvhHistoryHardware == bHardware
		&& passes.bvhHistoryLayout == m_bvhGpu.layoutGeneration
		&& memcmp(&passes.bvhHistoryTraceSettings, &traceSettings, sizeof(Vec4)) == 0
		&& memcmp(&passes.bvhHistoryShadingSettings, &shadingSettings, sizeof(Vec4)) == 0
		&& (passes.bvhHistoryCameraPosition - camera.GetPosition()).GetLengthSquared() < sqr(5.0f)
		&& passes.bvhHistoryCameraDirection.Dot(camera.GetViewdir()) > 0.94f
		&& memcmp(&passes.bvhHistoryProjection, &viewInfo.unjitteredProjMatrix, sizeof(Matrix44A)) == 0;
}
// End of Code Modification - BVH Reflection Temporal History

// Code Modification - BVH Reflection Temporal History: Reproject the receiver and validate the reflected hit per pixel.
CTexture* CSvoRenderer::BvhReflectionTemporalPass(bool bHardware)
{
	PROFILE_LABEL_SCOPE("TI_BVH_TEMPORAL");
	SSvoPrimitivePasses& passes = *m_pPasses;
	const CRenderView& view = *RenderView();
	if (view.GetCurrentEye() != CCamera::eEye_Left)
		return nullptr;

	const SRenderViewInfo& viewInfo = view.GetViewInfo(CCamera::eEye_Left);
	const CCamera& camera = view.GetCamera(CCamera::eEye_Left);
	const int frame = view.GetFrameId();
	const int readIndex = passes.bvhHistoryIndex;
	const int writeIndex = 1 - readIndex;
	const int width = passes.pRT_BVH_RECON->GetWidth();
	const int height = passes.pRT_BVH_RECON->GetHeight();
	const bool bUseHistory = CanReuseBvhReflectionHistory(bHardware, width, height);
	passes.bvhHistoryFrame = -1;

	CheckCreateUpdateRT(passes.pRT_BVH_HISTORY[writeIndex], width, height, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP,
		writeIndex ? "SVO_BVH_HISTORY_1" : "SVO_BVH_HISTORY_0");
	CheckCreateUpdateRT(passes.pRT_BVH_HISTORY_GUIDE[writeIndex], width, height, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP,
		writeIndex ? "SVO_BVH_HISTORY_GUIDE_1" : "SVO_BVH_HISTORY_GUIDE_0");
	CTexture* pTarget = passes.pRT_BVH_HISTORY[writeIndex];
	CTexture* pGuideTarget = passes.pRT_BVH_HISTORY_GUIDE[writeIndex];
	if (!pTarget || !pTarget->GetDevTexture() || !pGuideTarget || !pGuideTarget->GetDevTexture())
		return nullptr;

	CSvoFullscreenPass& rp = passes.m_passBvhTemporal;
	rp.SetTechnique(m_pShader, "BvhReflectionTemporalPass", GetRunTimeFlags(false));
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);
	rp.SetRenderTarget(0, pTarget);
	rp.SetRenderTarget(1, pGuideTarget);
	rp.SetRequireWorldPos(true);
	rp.SetRequirePerViewConstantBuffer(true);
	SetupGBufferTextures(rp);
	SetupCommonSamplers(rp);
	rp.SetTexture(59, passes.pRT_BVH_RECON);
	rp.SetTexture(57, passes.pRT_BVH_TRACE_META);
	rp.SetTexture(58, bUseHistory ? passes.pRT_BVH_HISTORY[readIndex].get() : CRendererResources::s_ptexBlack);
	rp.SetTexture(61, bUseHistory ? passes.pRT_BVH_HISTORY_GUIDE[readIndex].get() : CRendererResources::s_ptexBlack);

	rp.BeginConstantUpdate();
	SetupCommonConstants(&passes.m_tsDiff, rp, pTarget);
	const Vec4 settings(bUseHistory ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
	const Vec4 resolution(float(width), float(height), 1.0f / float(width), 1.0f / float(height));
	rp.SetConstantArray(CCryNameR("SVO_BvhParams1"), &settings, 1);
	rp.SetConstantArray(CCryNameR("SVO_BvhParams2"), &resolution, 1);
	if (!rp.Execute())
		return nullptr;

	passes.bvhHistoryFrame = frame;
	passes.bvhHistoryIndex = writeIndex;
	passes.bvhHistoryCameraPosition = camera.GetPosition();
	passes.bvhHistoryCameraDirection = camera.GetViewdir();
	passes.bvhHistoryProjection = viewInfo.unjitteredProjMatrix;
	passes.bvhHistoryLayout = m_bvhGpu.layoutGeneration;
	GetBvhReflectionHistorySettings(passes.bvhHistoryTraceSettings, passes.bvhHistoryShadingSettings);
	passes.bBvhHistoryHardware = bHardware;
	return pTarget;
}
// End of Code Modification - BVH Reflection Temporal History

void CSvoRenderer::BvhReflectionComposePass(CTexture* pReconstruction)
{
	// Code Modification - BVH GPU Profiling: Attribute full-resolution composition independently of reconstruction.
	PROFILE_LABEL_SCOPE("TI_BVH_COMPOSE");
	CSvoFullscreenPass& rp = m_pPasses->m_passBvhCompose;
	// Code Modification - BVH Reflection Denoiser: Avoid running the legacy blur on reconstructed radiance.
	CTexture* pTrace = pReconstruction ? pReconstruction : m_pPasses->pRT_BVH_TRACE.get();
	rp.SetTechnique(m_pShader, pReconstruction ? "BvhReflectionComposeReconstructedPass" : "BvhReflectionComposePass", GetRunTimeFlags(false));
	// End of Code Modification - BVH Reflection Denoiser
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);
	rp.SetRenderTarget(0, m_pPasses->pRT_BVH_FIN_OUT);
	rp.SetRequireWorldPos(true);
	rp.SetRequirePerViewConstantBuffer(true);

	SetupGBufferTextures(rp);
	rp.SetTexture(59, pTrace);
	rp.SetTexture(60, m_pPasses->m_tsSpec.pRT_FIN_OUT_0);
	SetupCommonSamplers(rp);

	rp.BeginConstantUpdate();
	SetupCommonConstants(&m_pPasses->m_tsSpec, rp, m_pPasses->pRT_BVH_FIN_OUT);

	static CCryNameR paramName1("SVO_BvhParams1");
	static CCryNameR paramName2("SVO_BvhParams2");
	// Code Modification - BVH Reflection Denoiser: Pass the live cleanup strength through the compose-only parameter.
	const float cleanupStrength = clamp_tpl(e_svoTI_BVH_ReflectionDenoiserStrength, 0.0f, 3.0f);
	const Vec4 params1(float(e_svoTI_BVH_Debug), cleanupStrength, 0.0f, 1.0f / clamp_tpl(e_svoTI_BVH_ResScale, 0.25f, 1.0f));
	// End of Code Modification - BVH Reflection Denoiser
	const Vec4 params2(float(pTrace->GetWidth()), float(pTrace->GetHeight()), 1.0f / float(pTrace->GetWidth()), 1.0f / float(pTrace->GetHeight()));
	rp.SetConstantArray(paramName1, &params1, 1);
	rp.SetConstantArray(paramName2, &params2, 1);

	m_pPasses->bBvhSpecularReady = rp.Execute();
}
// End of Code Modification - SVOGI Triangle Reflections Passes

// Code Modification - SVOGI Triangle Reflections Hardware Backend: Lets the ray tracing hardware of the GPU find the
// triangle. Everything around the search (rays, materials, lighting, composition) is shared with the software backend.
#if (CRY_RENDERER_DIRECT3D >= 120)
bool CSvoRenderer::InitBvhHardware()
{
	if (!m_bBvhHardwareInitTried)
	{
		m_bBvhHardwareInitTried = true;

		ID3D12Device* pDevice = GetDeviceObjectFactory().GetDX12Device()->GetD3D12Device();
		if (!m_bvhHardwareScene.Init(pDevice))
		{
			CryLogAlways("SVO triangle reflections: no inline ray queries on this device, using the software backend");
			return false;
		}

		// Compiled ahead of time as Shader Model 6.5; the shader system of the engine cannot produce it.
		CCryFile file;
		if (!file.Open("%ENGINE%/Shaders/HWScripts/SvoBvhHardwareTrace.cso", "rb"))
		{
			CryLogAlways("SVO triangle reflections: SvoBvhHardwareTrace.cso not found, using the software backend");
			return false;
		}
		std::vector<uint8> bytecode(file.GetLength());
		if (bytecode.empty() || file.ReadRaw(bytecode.data(), bytecode.size()) != bytecode.size())
			return false;

		if (!m_bvhHardwareTrace.Init(pDevice, bytecode.data(), bytecode.size()))
			CryLogAlways("SVO triangle reflections: the hardware trace pipeline could not be created, using the software backend");
	}

	return m_bvhHardwareScene.IsSupported() && m_bvhHardwareTrace.IsReady();
}

bool CSvoRenderer::BvhHardwareTrace(CTexture* pRayOrigin, CTexture* pRayDirection, CTexture* pHit, CTexture* pIds, const Vec3& vSunDirection)
{
	// Code Modification - BVH GPU Profiling: Keep acceleration structure work in the parent and measure ray queries separately.
	PROFILE_LABEL_SCOPE("TI_BVH_DXR_TRACE");
	SSvoBvhGpuScene& gpu = m_bvhGpu;

	CDeviceCommandListRef coreCommandList = GetDeviceObjectFactory().GetCoreCommandList();
	NCryDX12::CCommandList* pDX12CommandList = coreCommandList.GetDX12CommandList();
	ID3D12GraphicsCommandList* pCommandList = pDX12CommandList->GetD3D12CommandList();

	auto bufferResource = [&](SSvoBvhGpuScene::EBuffer id) -> NCryDX12::CResource&
	{
		return DX12_EXTRACT_BUFFER(gpu.buffers[id].GetDevBuffer()->GetBuffer())->GetDX12Resource();
	};
	auto textureResource = [](CTexture* pTexture) -> NCryDX12::CResource&
	{
		return DX12_EXTRACT_ICRYDX12RESOURCE(pTexture->GetDevTexture()->GetBaseTexture())->GetDX12Resource();
	};

	// Code Modification - BVH DXR Resource Lifetime: Native dispatch bypasses the engine's resource-set
	// binding, so register the reads and writes before buffers can be recycled on a resize or mode change.
	const D3D12_RESOURCE_STATES readState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Instances), readState);
	pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Triangles), readState);
	pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Attributes), readState);
	pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Materials), readState);
	pDX12CommandList->TrackResourceSRVUsage(textureResource(pRayOrigin), readState);
	pDX12CommandList->TrackResourceSRVUsage(textureResource(pRayDirection), readState);
	for (SSvoBvhMaterialAtlas& atlas : gpu.atlases)
		pDX12CommandList->TrackResourceSRVUsage(textureResource(atlas.pTexArray), readState);
	pDX12CommandList->TrackResourceUsage(textureResource(pHit), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, CMDTYPE_ANY, CMDTYPE_WRITE);
	pDX12CommandList->TrackResourceUsage(textureResource(pIds), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, CMDTYPE_ANY, CMDTYPE_WRITE);
	pDX12CommandList->PendingResourceBarriers();
	// End of Code Modification - BVH DXR Resource Lifetime

	// The acceleration structures follow the software buffers: same layout, same meshes, same instance snapshot.
	// Code Modification - BVH DXR Stability: The core command list submits on the graphics queue.
	const uint64 submissionFence = pDX12CommandList->GetCurrentFenceValue();
	const uint64 completedFence = GetDeviceObjectFactory().GetDX12Device()->GetScheduler().GetFenceManager().AdvanceCompletion(CMDQUEUE_GRAPHICS);
	m_bvhHardwareScene.BeginFrame(submissionFence, completedFence);
	// End of Code Modification - BVH DXR Stability
	// Code Modification - BVH DXR Refit Batching: Retire the optional allocation when serial refits are requested.
	if (!e_svoTI_BVH_DXRBatchRefits)
		m_bvhHardwareScene.DisableRefitBatching();
	// End of Code Modification - BVH DXR Refit Batching
	const I3DEngine::SSvoBvhGeometry* pGeometry = m_texInfo.pBvhGeometry;
	const D3D12_GPU_VIRTUAL_ADDRESS trianglesAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Triangles).GetGPUVirtualAddress();

	if (m_bvhHardwareLayoutGeneration != gpu.layoutGeneration)
	{
		m_bvhHardwareScene.ResetGeometry();
		m_bvhHardwareLayoutGeneration = gpu.layoutGeneration;
		// Code Modification - SVOGI Deformable Reflections: Mesh revisions are specific to a packed layout.
		m_bvhHardwareGeometryGeneration = 0;
		m_bvhHardwareMeshData.clear();
		// End of Code Modification - SVOGI Deformable Reflections
		m_pBvhHardwareInstances = nullptr;
	}

	// Code Modification - SVOGI Deformable Reflections: Build arrivals and refit only uploaded meshes with a new pose.
	const uint32 firstNew = m_bvhHardwareScene.GetNumMeshes();
	if (firstNew < gpu.numUploadedMeshes || m_bvhHardwareGeometryGeneration != gpu.uploadedGeometryGeneration)
	{
		std::vector<SSvoBvhHardwareMesh> meshes(gpu.numUploadedMeshes);
		std::vector<uint32> changed;
		for (uint32 i = 0; i < gpu.numUploadedMeshes; ++i)
		{
			meshes[i].triOffset = pGeometry->meshes[i].triOffset;
			meshes[i].numTriangles = pGeometry->meshes[i].numTriangles;
			meshes[i].bDeformable = gpu.uploadedMeshData[i]->bDeformable;
			if (i < firstNew && m_bvhHardwareMeshData[i] != gpu.uploadedMeshData[i])
				changed.push_back(i);
		}

		if (firstNew < gpu.numUploadedMeshes)
		{
			// Code Modification - BVH GPU Profiling: Separate streamed mesh builds from pose refits.
			PROFILE_LABEL_SCOPE("TI_BVH_DXR_BLAS_BUILD");
			// End of Code Modification - BVH GPU Profiling
			if (!m_bvhHardwareScene.AppendGeometry(pCommandList, trianglesAddress, meshes.data(), uint32(meshes.size())))
				return false;
			m_bvhHardwareMeshData.insert(m_bvhHardwareMeshData.end(), gpu.uploadedMeshData.begin() + firstNew, gpu.uploadedMeshData.end());
			m_pBvhHardwareInstances = nullptr;
		}

		if (!changed.empty())
		{
			// Code Modification - BVH GPU Profiling: Track the cost of uploading a new pose to the acceleration structure.
			PROFILE_LABEL_SCOPE("TI_BVH_DXR_BLAS_REFIT");
			// End of Code Modification - BVH GPU Profiling
			// Code Modification - BVH DXR Refit Batching: Select the scratch strategy without affecting traced geometry.
			if (!m_bvhHardwareScene.UpdateGeometry(pCommandList, trianglesAddress, meshes.data(), changed.data(),
			                                      uint32(changed.size()), e_svoTI_BVH_DXRBatchRefits != 0))
			// End of Code Modification - BVH DXR Refit Batching
				return false;
			for (uint32 index : changed)
				m_bvhHardwareMeshData[index] = gpu.uploadedMeshData[index];
			m_pBvhHardwareInstances = nullptr;

			if (e_svoTI_BVH_Debug)
			{
				static bool loggedRefit = false;
				if (!loggedRefit)
				{
					loggedRefit = true;
					CryLogAlways("SVO triangle reflections: DXR refit updated %u deformable meshes", uint32(changed.size()));
				}
			}
		}
		m_bvhHardwareGeometryGeneration = gpu.uploadedGeometryGeneration;
	}
	// End of Code Modification - SVOGI Deformable Reflections

	if (m_pBvhHardwareInstances != gpu.pInstances)
	{
		// Code Modification - BVH GPU Profiling: Measure top-level rebuilds separately from mesh refits.
		PROFILE_LABEL_SCOPE("TI_BVH_DXR_TLAS_BUILD");
		// End of Code Modification - BVH GPU Profiling
		// Same order as the instance buffer, so InstanceID is the index the shading pass uses.
		struct SInstanceRecord
		{
			float  worldToObject[3][4];
			float  objectToWorld[3][4];
			uint32 nodeOffset, triOffset, instanceId, flags, materialOffset, meshIndex, pad1, pad2;
		};
		const uint32 numInstances = gpu.pInstances->instances.Count();
		const SInstanceRecord* pRecords = reinterpret_cast<const SInstanceRecord*>(gpu.pInstances->instances.data.data());
		std::vector<SSvoBvhHardwareInstance> instances(numInstances);
		for (uint32 i = 0; i < numInstances; ++i)
		{
			memcpy(instances[i].objectToWorld, pRecords[i].objectToWorld, sizeof(instances[i].objectToWorld));
			instances[i].meshIndex = pRecords[i].meshIndex;
			instances[i].bAlphaTest = (pRecords[i].flags & 2u) != 0;
		}
		if (!m_bvhHardwareScene.BuildInstances(pCommandList, instances.data(), numInstances))
			return false;
		m_pBvhHardwareInstances = gpu.pInstances;
	}

	SSvoBvhHardwareTraceArgs args = {};
	args.sceneAddress = m_bvhHardwareScene.GetSceneAddress();
	args.instancesAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Instances).GetGPUVirtualAddress();
	args.trianglesAddress = trianglesAddress;
	args.attributesAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Attributes).GetGPUVirtualAddress();
	args.materialsAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Materials).GetGPUVirtualAddress();
	args.pRayOrigin = textureResource(pRayOrigin).GetD3D12Resource();
	args.pRayDirection = textureResource(pRayDirection).GetD3D12Resource();
	for (int i = 0; i < SSvoBvhGpuScene::eAtlasCount; ++i)
	{
		args.pMaterialAtlas[i] = textureResource(gpu.atlases[i].pTexArray).GetD3D12Resource();
		args.materialAtlasFormat[i] = args.pMaterialAtlas[i]->GetDesc().Format;
	}
	args.pOutHit = textureResource(pHit).GetD3D12Resource();
	args.pOutIds = textureResource(pIds).GetD3D12Resource();
	args.sunDirection[0] = vSunDirection.x;
	args.sunDirection[1] = vSunDirection.y;
	args.sunDirection[2] = vSunDirection.z;
	args.bSunShadowRay = e_svoTI_BVH_SunShadowRay != 0;
	args.width = uint32(pHit->GetWidth());
	args.height = uint32(pHit->GetHeight());

	// Code Modification - BVH DXR Stability: Let the software backend run if all ranges are still in use.
	// Code Modification - BVH GPU Profiling: Measure the native dispatch apart from geometry updates and barriers.
	{
		PROFILE_LABEL_SCOPE("TI_BVH_DXR_QUERY");
		if (!m_bvhHardwareTrace.Execute(pCommandList, args, submissionFence, completedFence))
			return false;
	}
	// End of Code Modification - BVH GPU Profiling

	// The pass bound its own heap, root signature and pipeline behind the engine's back: hand the heaps back and make
	// the engine rebind the rest on its next draw.
	pDX12CommandList->SetResourceAndSamplerStateHeaps();
	coreCommandList.Reset();
	return true;
}
#endif

// Returns false whenever the hardware backend did not produce the trace target; the caller then traces in software.
bool CSvoRenderer::BvhReflectionHardwarePasses(CTexture* pMetadata)
{
#if (CRY_RENDERER_DIRECT3D >= 120)
	if (e_svoTI_BVH_Backend != 1 || !InitBvhHardware())
		return false;

	// Code Modification - BVH DXR Fallback Diagnostics: Attribute a fallback to the stage that failed.
	const auto reportFallback = [](const char* stage, bool& logged)
	{
		static const bool logBackend = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectionbackendlog") != nullptr;
		if (logBackend && !logged)
		{
			logged = true;
			CryLogAlways("SVO triangle reflections: DXR fallback at %s", stage);
		}
		return false;
	};
	// End of Code Modification - BVH DXR Fallback Diagnostics

	CTexture* pTrace = m_pPasses->pRT_BVH_TRACE;
	const int width = pTrace->GetWidth();
	const int height = pTrace->GetHeight();

	// Full float precision: the hardware pass and the shading pass must agree on the ray to the last bit.
	CheckCreateUpdateRT(m_pPasses->pRT_BVH_RAY_ORIGIN, width, height, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_RAY_ORIGIN");
	CheckCreateUpdateRT(m_pPasses->pRT_BVH_RAY_DIRECTION, width, height, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_RAY_DIRECTION");

	// Written by the compute pass, so they need unordered access, which CheckCreateUpdateRT does not ask for.
	_smart_ptr<CTexture>* hitTargets[2] = { &m_pPasses->pRT_BVH_HIT, &m_pPasses->pRT_BVH_IDS };
	const ETEX_Format hitFormats[2] = { eTF_R32G32B32A32F, eTF_R32G32F };
	const char* hitNames[2] = { "SVO_BVH_HIT", "SVO_BVH_IDS" };
	for (int i = 0; i < 2; ++i)
	{
		_smart_ptr<CTexture>& pTarget = *hitTargets[i];
		if (!CTexture::IsTextureExist(pTarget) || pTarget->GetWidth() != width || pTarget->GetHeight() != height)
			pTarget = CTexture::GetOrCreateRenderTargetPtr(hitNames[i], width, height, Clr_Unknown, eTT_2D, FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_UNORDERED_ACCESS, hitFormats[i]);
	}

	if (!CTexture::IsTextureExist(m_pPasses->pRT_BVH_RAY_ORIGIN) || !CTexture::IsTextureExist(m_pPasses->pRT_BVH_RAY_DIRECTION)
	    || !CTexture::IsTextureExist(m_pPasses->pRT_BVH_HIT) || !CTexture::IsTextureExist(m_pPasses->pRT_BVH_IDS))
	{
		static bool logged = false;
		return reportFallback("ray target setup", logged);
	}

	// The sun is light 0 of the lights the voxel lighting uses when its radius says "directional" (the test the shaders
	// use too). Without a sun the shadow ray simply reports "lit".
	Vec3 vSunDirection(0.0f, 0.0f, 1.0f);
	if (m_arrLightsStatic.Count() && m_arrLightsStatic[0].vPosR.w > 2000.0f)
	{
		const Vec3 vCameraPos = RenderView()->GetCamera(CCamera::eEye_Left).GetPosition();
		vSunDirection = (Vec3(m_arrLightsStatic[0].vPosR.x, m_arrLightsStatic[0].vPosR.y, m_arrLightsStatic[0].vPosR.z) - vCameraPos).GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
	}

	// Code Modification - BVH DXR Fallback: A failed raygen must not dispatch against stale ray textures.
	// Code Modification - BVH GPU Profiling: Ray generation has a separate cost at full reflection resolution.
	{
		PROFILE_LABEL_SCOPE("TI_BVH_DXR_RAYGEN");
		const char* technique = "BvhReflectionRayGenPass";
		if (!BvhReflectionShadePass(m_pPasses->m_passBvhRayGen, technique, m_pPasses->pRT_BVH_RAY_ORIGIN, m_pPasses->pRT_BVH_RAY_DIRECTION, nullptr, nullptr, true))
		{
			static bool logged = false;
			return reportFallback(technique, logged);
		}
	}
	// End of Code Modification - BVH GPU Profiling
	// End of Code Modification - BVH DXR Fallback

	if (!BvhHardwareTrace(m_pPasses->pRT_BVH_RAY_ORIGIN, m_pPasses->pRT_BVH_RAY_DIRECTION, m_pPasses->pRT_BVH_HIT, m_pPasses->pRT_BVH_IDS, vSunDirection))
	{
		static bool logged = false;
		return reportFallback("native trace", logged);
	}

	// Code Modification - BVH DXR Fallback: Publish hardware output only after its shading pass succeeds.
	const char* technique = pMetadata ? "BvhReflectionShadeHardwareMetaPass" : "BvhReflectionShadeHardwarePass";
	// Code Modification - BVH GPU Profiling: Compare material and light evaluation with the traversal cost.
	{
		PROFILE_LABEL_SCOPE("TI_BVH_DXR_HIT_LIGHTING");
		if (!BvhReflectionShadePass(m_pPasses->m_passBvhShadeHardware, technique, pTrace, pMetadata, m_pPasses->pRT_BVH_HIT, m_pPasses->pRT_BVH_IDS))
		{
			static bool logged = false;
			return reportFallback(technique, logged);
		}
	}
	// End of Code Modification - BVH GPU Profiling

	static bool s_loggedHardwareTrace = false;
	if (!s_loggedHardwareTrace)
	{
		s_loggedHardwareTrace = true;
		CryLogAlways("SVO triangle reflections: DXR ray query pass active");
	}
	return true;
	// End of Code Modification - BVH DXR Fallback
#else
	return false;
#endif
}
// End of Code Modification - SVOGI Triangle Reflections Hardware Backend

void CSvoRenderer::DrawPonts(PodArray<SVF_P3F_C4B_T2F>& arrVerts)
{
	std::shared_ptr<CGraphicsPipeline> pActivePipeline = m_pRenderView->GetGraphicsPipeline();
	SPostEffectsUtils::UpdateFrustumCorners(*pActivePipeline);

	CVertexBuffer strip(arrVerts.GetElements(), EDefaultInputLayouts::P3F_C4B_T2F);

	// OLD PIPELINE
	ASSERT_LEGACY_PIPELINE
	//gRenDev->DrawPrimitivesInternal(&strip, arrVerts.Count() / max(1, e_svoRender), eptPointList);
}

// Code Modification - Water Volume Planar SVOGI: Reuse the voxel scene, then trace the reflected GBuffer into independent screen-space targets.
void CSvoRenderer::UpdateWaterVolumePlanar(CRenderView* pRenderView)
{
	m_pWaterVolumeOutputView = nullptr;
	m_bWaterVolumeSpecularReady = false;
	m_bWaterVolumeDiffuseReady = false;
	if (!e_svoEnabled || !e_svoTI_Active || !e_svoTI_Apply || !e_svoRender ||
	    !m_pShader || !m_texInfo.bSvoReady || m_texInfo.bSvoFreeze || !m_texInfo.pTexTree)
		return;

	auto pPipeline = pRenderView->GetGraphicsPipeline();
	if (!m_pWaterVolumePasses || m_pWaterVolumePasses->currentKey != pPipeline->GetKey())
		m_pWaterVolumePasses = stl::make_unique<SSvoPrimitivePasses>(pPipeline.get());

	m_pPasses.swap(m_pWaterVolumePasses);
	m_bTracingWaterVolume = true;
	UpdateRender(pRenderView);
	m_bTracingWaterVolume = false;
	m_pPasses.swap(m_pWaterVolumePasses);

	m_pWaterVolumeOutputView = pRenderView;
	m_waterVolumeOutputFrame = pRenderView->GetFrameId();
}

CTexture* CSvoRenderer::GetWaterVolumePlanarDiffuse(const CRenderView* pRenderView) const
{
	if (!m_bWaterVolumeDiffuseReady || (pRenderView && (pRenderView != m_pWaterVolumeOutputView || pRenderView->GetFrameId() != m_waterVolumeOutputFrame)))
		return nullptr;
	return m_pWaterVolumePasses->m_tsDiff.pRT_FIN_OUT_0;
}

CTexture* CSvoRenderer::GetWaterVolumePlanarSpecular(const CRenderView* pRenderView) const
{
	return m_bWaterVolumeSpecularReady && GetWaterVolumePlanarDiffuse(pRenderView)
		? m_pWaterVolumePasses->m_tsSpec.pRT_FIN_OUT_0.get() : nullptr;
}
// End of Code Modification - Water Volume Planar SVOGI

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

	if (!m_bTracingWaterVolume && e_svoEnabled && e_svoTI_Active && e_svoTI_Apply && m_texInfo.bSvoReady && e_svoTI_ShadowsFromSun && m_pRT_SHAD_MIN_MAX)
	{
		PROFILE_LABEL_SCOPE("TI_GEN_SHAD");

		TraceSunShadowsPass();
	}
	#endif

	{
		PROFILE_LABEL_SCOPE("TI_GEN_DIFF");

		ConeTracePass(&m_pPasses->m_tsDiff);
	}
	// Code Modification - SVOGI Triangle Reflections Mode: Mode 3 runs the voxel specular exactly like mode 2; the
	// triangle reflections are laid over it afterwards.
	if (IsFullGIMode() && e_svoTI_SpecularAmplifier)
	{
		PROFILE_LABEL_SCOPE("TI_GEN_SPEC");

		ConeTracePass(&m_pPasses->m_tsSpec);
	}

	{
		PROFILE_LABEL_SCOPE("TI_DEMOSAIC_DIFF");

		DemosaicPass(&m_pPasses->m_tsDiff);
	}
	// Code Modification - SVOGI Triangle Reflections Mode: Mode 3 runs the voxel specular exactly like mode 2; the
	// triangle reflections are laid over it afterwards.
	if (IsFullGIMode() && e_svoTI_SpecularAmplifier)
	{
		PROFILE_LABEL_SCOPE("TI_DEMOSAIC_SPEC");

		DemosaicPass(&m_pPasses->m_tsSpec);
	}

	{
		PROFILE_LABEL_SCOPE("TI_UPSCALE_DIFF");

		UpscalePass(&m_pPasses->m_tsDiff);
	}
	// Code Modification - SVOGI Triangle Reflections Mode: Mode 3 runs the voxel specular exactly like mode 2; the
	// triangle reflections are laid over it afterwards.
	if (IsFullGIMode() && e_svoTI_SpecularAmplifier && (m_bTracingWaterVolume || !e_svoTI_SpecularFromDiffuse))
	{
		PROFILE_LABEL_SCOPE("TI_UPSCALE_SPEC");

		UpscalePass(&m_pPasses->m_tsSpec);
	}

	// Code Modification - BVH Shader Compilation: Keep the voxel passes synchronous in Sandbox, then restore
	// the selected compile mode so a missing triangle permutation can use the voxel result while compiling.
	if (gEnv->IsEditor())
		CRenderer::CV_r_shadersasynccompiling = nPrevAsync;
	// End of Code Modification - BVH Shader Compilation

	// Code Modification - SVOGI Triangle Reflections Passes: Mode 3 only, main view only. The reflected view of a water
	// volume keeps the voxel specular, as in mode 2. If the triangle set is not ready the flag stays false and
	// GetSpecularFinRT hands out the voxel result, so there is never a frame without a specular target.
	m_pPasses->bBvhSpecularReady = false;
	// Code Modification - BVH Backend Diagnostics: Classify the result that actually reaches composition.
	bool bComposedHardware = false;
	int appliedDenoiser = 0;
	// End of Code Modification - BVH Backend Diagnostics
	if (e_svoTI_IntegrationMode == 3 && !m_bTracingWaterVolume && m_bvhGpu.bReady && e_svoTI_SpecularAmplifier
	    && e_svoTI_Active && e_svoTI_Apply && e_svoRender && m_pShader && !m_texInfo.bSvoFreeze && m_texInfo.pTexTree
	    && m_pPasses->m_tsSpec.pRT_FIN_OUT_0)
	{
		PROFILE_LABEL_SCOPE("TI_BVH_REFLECTIONS");

		const Vec2i screenResolution(CRendererResources::s_renderWidth, CRendererResources::s_renderHeight);
		// e_svoTI_BVH_ResScale is the fraction of the screen the trace covers: 1 = every pixel, 0.5 = half each way.
		const float scale = clamp_tpl(e_svoTI_BVH_ResScale, 0.25f, 1.0f);
		CheckCreateUpdateRT(m_pPasses->pRT_BVH_TRACE, max(int(screenResolution.x * scale), 1), max(int(screenResolution.y * scale), 1), eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_TRACE");
		CheckCreateUpdateRT(m_pPasses->pRT_BVH_FIN_OUT, screenResolution.x, screenResolution.y, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_FIN_SPEC_OUT");

		if (m_pPasses->pRT_BVH_TRACE && m_pPasses->pRT_BVH_FIN_OUT)
		{
			// Code Modification - BVH Reflection Denoiser: Allocate only for the selected mode on the primary view.
			CTexture* pMetadata = nullptr;
			if ((e_svoTI_BVH_ReflectionDenoiser == 1 || e_svoTI_BVH_ReflectionDenoiser == 2) && e_svoTI_BVH_Debug == 0)
			{
				const int width = m_pPasses->pRT_BVH_TRACE->GetWidth();
				const int height = m_pPasses->pRT_BVH_TRACE->GetHeight();
				CheckCreateUpdateRT(m_pPasses->pRT_BVH_TRACE_META, width, height, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_TRACE_META");
				CheckCreateUpdateRT(m_pPasses->pRT_BVH_RECON, width, height, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_BVH_RECON");
				if (m_pPasses->pRT_BVH_RECON && m_pPasses->pRT_BVH_RECON->GetDevTexture()
				    && m_pPasses->pRT_BVH_TRACE_META && m_pPasses->pRT_BVH_TRACE_META->GetDevTexture())
					pMetadata = m_pPasses->pRT_BVH_TRACE_META;
			}
			const bool bHardware = BvhReflectionHardwarePasses(pMetadata);
			const bool bTraced = bHardware || BvhReflectionTracePass(pMetadata);
			// Code Modification - BVH Backend Diagnostics: Keep the result of the metadata-free hardware retry.
			const bool bHardwareRetry = !bTraced && pMetadata && BvhReflectionHardwarePasses(nullptr);
			if (bTraced || bHardwareRetry || (pMetadata && BvhReflectionTracePass(nullptr)))
			{
				const bool bReconstructed = bTraced && pMetadata && BvhReflectionReconstructPass(pMetadata);
				CTexture* pReconstruction = bReconstructed ? m_pPasses->pRT_BVH_RECON.get() : nullptr;
				if (pReconstruction && e_svoTI_BVH_ReflectionDenoiser == 2)
				{
					if (CTexture* pHistory = BvhReflectionTemporalPass(bHardware))
						pReconstruction = pHistory;
				}
				BvhReflectionComposePass(pReconstruction);
				// Code Modification - BVH Backend Diagnostics: Report spatial or temporal only when its output composes.
				bComposedHardware = bHardware || bHardwareRetry;
				if (pReconstruction && m_pPasses->bBvhSpecularReady)
					appliedDenoiser = pReconstruction == m_pPasses->pRT_BVH_RECON ? 1 : 2;
				// End of Code Modification - BVH Backend Diagnostics
				if (pReconstruction && !m_pPasses->bBvhSpecularReady)
					BvhReflectionComposePass(nullptr);
			}
			// End of Code Modification - BVH Reflection Denoiser
		}
	}
	// End of Code Modification - SVOGI Triangle Reflections Passes

	// Code Modification - BVH Backend Diagnostics: Log only on request so regular profiling excludes the I/O.
	static const bool bLogBvhBackend = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectionbackendlog") != nullptr;
	if (bLogBvhBackend && !m_bTracingWaterVolume && !pRenderView->IsRecursive() && e_svoTI_IntegrationMode == 3)
	{
		const char* backend = m_pPasses->bBvhSpecularReady ? (bComposedHardware ? "DXR" : "software") : "voxel";
		CryLogAlways("SVO BVH frame: render=%d view=%d backend=%s denoiser=%d",
			gRenDev->GetRenderFrameID(), pRenderView->GetFrameId(), backend, appliedDenoiser);
		// Code Modification - BVH Backend Diagnostics: Record scene readiness separately from pass composition.
		if ((pRenderView->GetFrameId() % 120) == 0)
			CryLogAlways("SVO BVH readiness: gpu=%d uploads=%u/%zu scene=%d specular=%g output=%d active=%d depthTrace=%g history=%d",
				m_bvhGpu.bReady, m_bvhGpu.numUploadedMeshes, m_texInfo.pBvhGeometry ? m_texInfo.pBvhGeometry->meshes.size() : size_t(0),
				m_texInfo.pBvhInstances != nullptr, e_svoTI_SpecularAmplifier, !!m_pPasses->m_tsSpec.pRT_FIN_OUT_0, e_svoTI_Active, e_svoTI_SSDepthTrace, GetScreenDepthTraceHistory() != nullptr);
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

	m_pRenderView = nullptr;
}

void CSvoRenderer::DemosaicPass(SSvoTargetsSet* pTS)
{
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

	rp.Execute();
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
	// Code Modification - SVOGI DX12 Resource States: A negative stage reserves RGB0 for UAV access.
	if (nStage >= 0 && CTexture::IsTextureExist(pTexRgb0))
		rp.SetTexture(25, pTexRgb0);

	#endif
}

void CSvoRenderer::CheckAllocateRT(bool bSpecPass)
{
	const Vec2i screenResolution = m_bTracingWaterVolume
			? Vec2i(RenderView()->GetRenderResolution())
			: Vec2i(CRendererResources::s_renderWidth, CRendererResources::s_renderHeight);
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
		CheckCreateUpdateRT(tsDiff.pRT_ALD_0, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SVO_PLANAR_DIFF_ALD" : "SVO_DIFF_ALD");
		CheckCreateUpdateRT(tsDiff.pRT_ALD_1, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SV1_PLANAR_DIFF_ALD" : "SV1_DIFF_ALD");
		CheckCreateUpdateRT(tsDiff.pRT_RGB_0, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SVO_PLANAR_DIFF_RGB" : "SVO_DIFF_RGB");
		CheckCreateUpdateRT(tsDiff.pRT_RGB_1, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SV1_PLANAR_DIFF_RGB" : "SV1_DIFF_RGB");
	}
	else
	{
		CheckCreateUpdateRT(tsSpec.pRT_ALD_0, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SVO_PLANAR_SPEC_ALD" : "SVO_SPEC_ALD");
		CheckCreateUpdateRT(tsSpec.pRT_ALD_1, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SV1_PLANAR_SPEC_ALD" : "SV1_SPEC_ALD");
		CheckCreateUpdateRT(tsSpec.pRT_RGB_0, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SVO_PLANAR_SPEC_RGB" : "SVO_SPEC_RGB");
		CheckCreateUpdateRT(tsSpec.pRT_RGB_1, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SV1_PLANAR_SPEC_RGB" : "SV1_SPEC_RGB");
	}

	if (!bSpecPass)
	{
	#ifdef FEATURE_SVO_GI_ALLOW_HQ
		if (!m_bTracingWaterVolume && e_svoTI_Troposphere_Active)
		{
			CheckCreateUpdateRT(m_pRT_NID_0, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_NID");
			CheckCreateUpdateRT(m_pRT_AIR_MIN, nAirW, nAirH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_AIR_MIN");
			CheckCreateUpdateRT(m_pRT_AIR_MAX, nAirW, nAirH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_AIR_MAX");
		}
		if (!m_bTracingWaterVolume && e_svoTI_ShadowsFromSun || e_svoTI_SpecularFromDiffuse)
		{
			CheckCreateUpdateRT(m_pRT_SHAD_MIN_MAX, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_SHAD_MIN_MAX");
			CheckCreateUpdateRT(m_pRT_SHAD_FIN_0, nWidth, nHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SVO_SHAD_FIN");
			CheckCreateUpdateRT(m_pRT_SHAD_FIN_1, nWidth, nHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, "SV1_SHAD_FIN");
		}
	#endif

		CheckCreateUpdateRT(tsDiff.pRT_RGB_DEM_MIN_0, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SVO_PLANAR_DIFF_FIN_RGB_MIN" : "SVO_DIFF_FIN_RGB_MIN");
		CheckCreateUpdateRT(tsDiff.pRT_ALD_DEM_MIN_0, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SVO_PLANAR_DIFF_FIN_ALD_MIN" : "SVO_DIFF_FIN_ALD_MIN");
		CheckCreateUpdateRT(tsDiff.pRT_RGB_DEM_MAX_0, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SVO_PLANAR_DIFF_FIN_RGB_MAX" : "SVO_DIFF_FIN_RGB_MAX");
		CheckCreateUpdateRT(tsDiff.pRT_ALD_DEM_MAX_0, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SVO_PLANAR_DIFF_FIN_ALD_MAX" : "SVO_DIFF_FIN_ALD_MAX");
		CheckCreateUpdateRT(tsDiff.pRT_RGB_DEM_MIN_1, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SV1_PLANAR_DIFF_FIN_RGB_MIN" : "SV1_DIFF_FIN_RGB_MIN");
		CheckCreateUpdateRT(tsDiff.pRT_ALD_DEM_MIN_1, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SV1_PLANAR_DIFF_FIN_ALD_MIN" : "SV1_DIFF_FIN_ALD_MIN");
		CheckCreateUpdateRT(tsDiff.pRT_RGB_DEM_MAX_1, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SV1_PLANAR_DIFF_FIN_RGB_MAX" : "SV1_DIFF_FIN_RGB_MAX");
		CheckCreateUpdateRT(tsDiff.pRT_ALD_DEM_MAX_1, nInW, nInH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SV1_PLANAR_DIFF_FIN_ALD_MAX" : "SV1_DIFF_FIN_ALD_MAX");

		CheckCreateUpdateRT(tsDiff.pRT_FIN_OUT_0, nWidth, nHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SVO_PLANAR_FIN_DIFF_OUT" : "SVO_FIN_DIFF_OUT");
		CheckCreateUpdateRT(tsDiff.pRT_FIN_OUT_1, nWidth, nHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SV1_PLANAR_FIN_DIFF_OUT" : "SV1_FIN_DIFF_OUT");
	}
	else
	{
		CheckCreateUpdateRT(tsSpec.pRT_RGB_DEM_MIN_0, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SVO_PLANAR_SPEC_FIN_RGB_MIN" : "SVO_SPEC_FIN_RGB_MIN");
		CheckCreateUpdateRT(tsSpec.pRT_ALD_DEM_MIN_0, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SVO_PLANAR_SPEC_FIN_ALD_MIN" : "SVO_SPEC_FIN_ALD_MIN");
		CheckCreateUpdateRT(tsSpec.pRT_RGB_DEM_MAX_0, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SVO_PLANAR_SPEC_FIN_RGB_MAX" : "SVO_SPEC_FIN_RGB_MAX");
		CheckCreateUpdateRT(tsSpec.pRT_ALD_DEM_MAX_0, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SVO_PLANAR_SPEC_FIN_ALD_MAX" : "SVO_SPEC_FIN_ALD_MAX");
		CheckCreateUpdateRT(tsSpec.pRT_RGB_DEM_MIN_1, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SV1_PLANAR_SPEC_FIN_RGB_MIN" : "SV1_SPEC_FIN_RGB_MIN");
		CheckCreateUpdateRT(tsSpec.pRT_ALD_DEM_MIN_1, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SV1_PLANAR_SPEC_FIN_ALD_MIN" : "SV1_SPEC_FIN_ALD_MIN");
		CheckCreateUpdateRT(tsSpec.pRT_RGB_DEM_MAX_1, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SV1_PLANAR_SPEC_FIN_RGB_MAX" : "SV1_SPEC_FIN_RGB_MAX");
		CheckCreateUpdateRT(tsSpec.pRT_ALD_DEM_MAX_1, specW, specH, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SV1_PLANAR_SPEC_FIN_ALD_MAX" : "SV1_SPEC_FIN_ALD_MAX");

		CheckCreateUpdateRT(tsSpec.pRT_FIN_OUT_0, nWidth, nHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SVO_PLANAR_FIN_SPEC_OUT" : "SVO_FIN_SPEC_OUT");
		CheckCreateUpdateRT(tsSpec.pRT_FIN_OUT_1, nWidth, nHeight, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, m_bTracingWaterVolume ? "SV1_PLANAR_FIN_SPEC_OUT" : "SV1_FIN_SPEC_OUT");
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
		if (!m_bTracingWaterVolume)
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
			sData[0].f[1] = 0;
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

// Code Modification - SVOGI Dynamic Sky Environment: Slot 6 always gets a valid cube. SetupSvoTexturesForRead only
// binds the level probe when there is one, so without a probe the slot kept the sky cube of an earlier frame. Once the
// feature was switched off that cube was released, the pass could no longer be built and stopped running, and the
// specular target kept an old frame that no longer lined up with the camera.
void CSvoRenderer::BindSkyEnvironment(CSvoFullscreenPass& rp, bool bDiffuse)
{
	CTexture* pEnvironment = GetDynamicSkyEnvironment(bDiffuse);
	if (!pEnvironment)
		pEnvironment = m_texInfo.pGlobalSpecCM ? static_cast<CTexture*>(m_texInfo.pGlobalSpecCM.get()) : CRendererResources::s_ptexBlackCM;
	rp.SetTexture(6, pEnvironment);
}

CTexture* CSvoRenderer::GetDynamicSkyEnvironment(bool bDiffuse)
{
	if (bDiffuse || !e_svoTI_ReflectSkyClouds || !IsFullGIMode() || m_bTracingWaterVolume)
		return nullptr;
	CRenderView* pRenderView = RenderView();
	if (!pRenderView || pRenderView->IsRecursive() || !pRenderView->GetGraphicsPipeline())
		return nullptr;
	CVolumetricCloudsStage* pClouds = pRenderView->GetGraphicsPipeline()->GetStage<CVolumetricCloudsStage>();
	CTexture* pTexture = pClouds ? pClouds->GetSvoSkyEnvironmentTexture() : nullptr;
	return (pTexture && CTexture::IsTextureExist(pTexture)) ? pTexture : nullptr;
}
// End of Code Modification - SVOGI Dynamic Sky Environment

// Code Modification - SVOGI Reflection Fog: The fog pass of the screen fogs the path from the camera to each pixel. A
// reflection adds a second path, from the reflecting surface to what it reflects, which no pass fogged: a far building
// seen in a puddle stayed sharp and bright through fog that hid the same building on screen. The specular passes of
// integration modes 2 and 3 now fog that second path in the shader (Total_Illumination.cfx, SvoReflectionFog*), with
// the fog the screen uses:
//   - global height fog: the closed form of the fog pass over the reflected distance; the level values reach the
//     shader through the usual per batch fog parameters, so editing them in the level changes the reflections at once;
//   - volumetric fog (r_VolumetricFog): 8 steps along the reflected ray. Inside the camera fog volume the local
//     extinction and in scattering are read from it (two slices per step; the volume of the previous frame, because
//     the volumetric fog stage runs after SVOGI); outside it the analytic volumetric fog of the level is used.
// Rays that find nothing are fogged up to the far plane, as the sky is on screen.
// Cost: only these two passes; the global fog adds a few instructions per reflected pixel, the volumetric fog up to
// 16 volume samples per ray. Off (e_svoTI_ReflectFog 0, the panel checkbox, modes 0 and 1, the water view) the passes
// keep their original permutation and bind nothing.
bool CSvoRenderer::IsReflectionFogActive() const
{
	if (!e_svoTI_ReflectFog || !IsFullGIMode() || m_bTracingWaterVolume)
		return false;
	CRenderView* pRenderView = RenderView();
	return pRenderView && !pRenderView->IsRecursive() && pRenderView->IsGlobalFogEnabled() && pRenderView->GetGraphicsPipeline();
}

uint64 CSvoRenderer::GetReflectionFogFlags(bool bActive) const
{
	// The fog permutation of the forward shaders is not used by this shader otherwise, so it selects the fogged specular.
	return bActive ? g_HWSR_MaskBit[HWSR_FOG] : 0;
}

void CSvoRenderer::BindReflectionFogTextures(CSvoFullscreenPass& rp, bool bActive)
{
	m_bReflectionFogVolume = false;
	if (!bActive)
		return;

	CTexture* pVolume = nullptr;
	CTexture* pProbe0 = CRendererResources::s_ptexBlackCM;
	CTexture* pProbe1 = CRendererResources::s_ptexBlackCM;
	if (gcpRendD3D->m_bVolumetricFogEnabled)
	{
		if (CVolumetricFogStage* pFogStage = RenderView()->GetGraphicsPipeline()->GetStage<CVolumetricFogStage>())
		{
			// It hands out a black 2D texture while the volume does not exist; only a real 3D volume is read.
			CTexture* pTexture = pFogStage->GetVolumetricFogTex();
			if (pTexture && pTexture != CRendererResources::s_ptexBlack && pTexture->GetTexType() == eTT_3D && CTexture::IsTextureExist(pTexture))
				pVolume = pTexture;
			pProbe0 = pFogStage->GetGlobalEnvProbeTex0();
			pProbe1 = pFogStage->GetGlobalEnvProbeTex1();
		}
	}
	m_bReflectionFogVolume = pVolume != nullptr;

	// Slots as declared in Total_Illumination.cfx. The 3D slot always gets a 3D texture.
	rp.SetTexture(21, pVolume ? pVolume : CRendererResources::s_ptexWhite3D);
	rp.SetTexture(22, pProbe0);
	rp.SetTexture(23, pProbe1);
}

void CSvoRenderer::SetupReflectionFogConstants(CSvoFullscreenPass& rp, bool bActive)
{
	if (!bActive)
		return;

	// x = the fog volume is bound, y = volumetric fog of the level is on (on screen it replaces the global fog, so it does
	// in the reflections too), z = steps along a ray through the volumetric fog, w = unused.
	static CCryNameR paramName("SVO_ReflectFogParams");
	const Vec4 params(m_bReflectionFogVolume ? 1.0f : 0.0f, gcpRendD3D->m_bVolumetricFogEnabled ? 1.0f : 0.0f, 8.0f, 0.0f);
	rp.SetConstantArray(paramName, &params, 1);
}
// End of Code Modification - SVOGI Reflection Fog

uint64 CSvoRenderer::GetRunTimeFlags(bool bDiffuseMode, bool bPixelShader)
{
	uint64 rtFlags = 0;

	if (e_svoTI_LowSpecMode > 0) // simplify shaders
		rtFlags |= g_HWSR_MaskBit[HWSR_SAMPLE0];

	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	// Code Modification - SVOGI Dynamic Sky Environment: The cube uses the existing environment branch of the shader, so it
	// needs no new permutation.
	if ((m_texInfo.pGlobalSpecCM || GetDynamicSkyEnvironment(bDiffuseMode)) && GetIntegratioMode()) // use global env CM
		rtFlags |= g_HWSR_MaskBit[HWSR_SAMPLE1];
	// End of Code Modification - SVOGI Dynamic Sky Environment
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

	if (bPixelShader && e_svoTI_SSDepthTrace) // SS depth trace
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

	if (!m_bTracingWaterVolume && e_svoTI_ShadowsFromSun && bDiffuseMode && bPixelShader)
		rtFlags |= g_HWSR_MaskBit[HWSR_REVERSE_DEPTH];

	if (!m_bTracingWaterVolume && e_svoTI_SpecularFromDiffuse && bDiffuseMode && bPixelShader)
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
	bSpecTracingInUse = (e_svoTI_IntegrationMode >= 2) || (e_svoTI_SpecularFromDiffuse != 0);
	return e_svoTI_IntegrationMode;
}

bool CSvoRenderer::IsActive()
{
	return CSvoRenderer::s_pInstance && CSvoRenderer::s_pInstance->e_svoTI_Apply;
}

void CSvoRenderer::InitCVarValues()
{
	#define INIT_SVO_CVAR(_type, _var)                              \
	  if (strstr( # _type, "float"))                                \
	    _var = (_type)gEnv->pConsole->GetCVar( # _var)->GetFVal();  \
	  else                                                          \
	    _var = (_type)gEnv->pConsole->GetCVar( # _var)->GetIVal();  \

	INIT_ALL_SVO_CVARS;
	#undef INIT_SVO_CVAR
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
	// Code Modification - SVOGI Triangle Reflections Passes: The lighting passes read the composed target only when
	// this frame wrote it.
	if (m_pPasses->bBvhSpecularReady && m_pPasses->pRT_BVH_FIN_OUT)
		return m_pPasses->pRT_BVH_FIN_OUT;
	// End of Code Modification - SVOGI Triangle Reflections Passes
	return m_pPasses->m_tsSpec.pRT_FIN_OUT_0;
}

void CSvoRenderer::UpscalePass(SSvoTargetsSet* pTS)
{
	CSvoFullscreenPass& rp = pTS->passUpscale;

	const char* szTechFinalName = "UpScalePass";

	if (!e_svoTI_Active || !e_svoTI_Apply || !e_svoRender || !m_pShader)
		return;

	rp.SetTechnique(m_pShader, szTechFinalName, GetRunTimeFlags(pTS == &m_pPasses->m_tsDiff));
	rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
	rp.SetState(GS_NODEPTHTEST);

	rp.SetRenderTarget(0, pTS->pRT_FIN_OUT_0);

	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	if (!m_bTracingWaterVolume && pTS == &m_pPasses->m_tsDiff && m_pRT_SHAD_FIN_0 && (e_svoTI_ShadowsFromSun || e_svoTI_SpecularFromDiffuse))
		rp.SetRenderTarget(1, m_pRT_SHAD_FIN_0);
	#endif

	// compute specular form results of diffuse tracing
	if (!m_bTracingWaterVolume && pTS == &m_pPasses->m_tsDiff && e_svoTI_SpecularFromDiffuse)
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
	else if (!m_bTracingWaterVolume && pTS == &m_pPasses->m_tsDiff && m_pRT_SHAD_MIN_MAX && e_svoTI_ShadowsFromSun)
	{
		rp.SetTexture(15, m_pRT_SHAD_MIN_MAX);
	}
	#endif
	else
	{
		rp.SetTexture(15, CRendererResources::s_ptexBlack);
	}

	#ifdef FEATURE_SVO_GI_ALLOW_HQ
	if (!m_bTracingWaterVolume && pTS == &m_pPasses->m_tsDiff && m_pRT_SHAD_FIN_1 && e_svoTI_ShadowsFromSun)
		rp.SetTexture(16, m_pRT_SHAD_FIN_1);
	#endif

	rp.SetTexture(8, GetUtils().GetVelocityObjectRT(RenderView()));

	SetupCommonSamplers(rp);

	rp.BeginConstantUpdate();

	SetupCommonConstants(pTS, rp, pTS->pRT_ALD_0);

	const bool bExecuted = rp.Execute();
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

	// Code Modification - Water Volume Planar SVOGI Sun Injection: Use a matched depth,
	// color and normal set from the main sun RSM if the recursive view has no RSM.
	if (m_bTracingWaterVolume && m_pWaterVolumeSunDepth)
	{
		pRsmDepthMap = m_pWaterVolumeSunDepth;
		pRsmColorMap = m_pWaterVolumeSunColor;
		if (m_pWaterVolumeSunNormals)
			pRsmNormalMap = m_pWaterVolumeSunNormals;
	}
	else if (ShadowMapFrustum* pRsmFrustum = GetRsmSunFrustum(RenderView()))
	{
		assert(!pRsmFrustum->bUseShadowsPool);

		pRsmDepthMap = pRsmFrustum->pDepthTex;

		if (CTexture* pColorMap = GetRsmColorMap(*m_pRenderView->GetGraphicsPipeline().get(), *pRsmFrustum))
			pRsmColorMap = pColorMap;

		if (CTexture* pNormalMap = GetRsmNormlMap(*m_pRenderView->GetGraphicsPipeline().get(), *pRsmFrustum))
			pRsmNormalMap = pNormalMap;
	}

	// End of Code Modification - Water Volume Planar SVOGI Sun Injection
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

	// Code Modification - Water Volume Planar SVOGI Sun Injection: Translate the
	// world-space sun projection by the reflected camera origin used by cone tracing.
	const bool bUseMainSun = m_bTracingWaterVolume && m_pWaterVolumeSunDepth;
	if (bUseMainSun || (pRsmFrustum && GetRsmColorMap(*m_pRenderView->GetGraphicsPipeline(), *pRsmFrustum)))
	{
		float recpFar = m_waterVolumeSunRecpFar;
		shadowMat = m_waterVolumeSunProjection;
		if (!bUseMainSun)
		{
			assert(!pRsmFrustum->bUseShadowsPool);
			const auto setup = gcpRendD3D->ConfigShadowTexgen(RenderView(), pRsmFrustum, 0);
			shadowMat = setup.ShadowMat;
			recpFar = setup.RecpFarDist;
		}
		const Vec4 vEye(viewInfo.cameraOrigin, 0.f);
		Vec4 vecTranslation(vEye.Dot((Vec4&)shadowMat.m00), vEye.Dot((Vec4&)shadowMat.m10), vEye.Dot((Vec4&)shadowMat.m20), vEye.Dot((Vec4&)shadowMat.m30));
		shadowMat.m03 += vecTranslation.x;
		shadowMat.m13 += vecTranslation.y;
		shadowMat.m23 += vecTranslation.z;
		shadowMat.m33 += vecTranslation.w;
		(Vec4&)shadowMat.m20 *= recpFar;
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

// End of Code Modification - Water Volume Planar SVOGI Sun Injection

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

CTexture* CSvoRenderer::GetRsmColorMap(CGraphicsPipeline& graphicsPipeline, const ShadowMapFrustum& rFr, bool bCheckUpdate)
{
#if defined(FEATURE_SVO_GI_ALLOW_HQ) || !CRY_PLATFORM_CONSOLE
	auto* pShadowMapStage = graphicsPipeline.GetStage<CShadowMapStage>();
	if (IsActive() && (rFr.nShadowMapLod == CSvoRenderer::GetInstance()->e_svoTI_GsmCascadeLod) && CSvoRenderer::GetInstance()->e_svoTI_InjectionMultiplier && CSvoRenderer::GetInstance()->e_svoTI_RsmUseColors >= 0)
	{
		if (bCheckUpdate)
			CSvoRenderer::GetInstance()->CheckCreateUpdateRT(s_pRsmColorMap, rFr.nShadowMapSize, rFr.nShadowMapSize, eTF_R8G8B8A8, eTT_2D, FT_STATE_CLAMP, "SVO_SUN_RSM_COLOR");

		return CTexture::IsTextureExist(s_pRsmColorMap) ? s_pRsmColorMap.get() : nullptr;
	}

	if (IsActive() && rFr.bUseShadowsPool && CSvoRenderer::GetInstance()->e_svoTI_InjectionMultiplier && CSvoRenderer::GetInstance()->e_svoTI_RsmUseColors >= 0 && rFr.m_Flags & DLF_USE_FOR_SVOGI)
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
	if (IsActive() && (rFr.nShadowMapLod == CSvoRenderer::GetInstance()->e_svoTI_GsmCascadeLod) && CSvoRenderer::GetInstance()->e_svoTI_InjectionMultiplier && CSvoRenderer::GetInstance()->e_svoTI_RsmUseColors >= 0)
	{
		if (bCheckUpdate)
			CSvoRenderer::GetInstance()->CheckCreateUpdateRT(s_pRsmNormlMap, rFr.nShadowMapSize, rFr.nShadowMapSize, eTF_R8G8B8A8, eTT_2D, FT_STATE_CLAMP, "SVO_SUN_RSM_NORMAL");

		return CTexture::IsTextureExist(s_pRsmNormlMap) ? s_pRsmNormlMap.get() : nullptr;
	}

	if (IsActive() && rFr.bUseShadowsPool && CSvoRenderer::GetInstance()->e_svoTI_InjectionMultiplier && CSvoRenderer::GetInstance()->e_svoTI_RsmUseColors >= 0 && rFr.m_Flags & DLF_USE_FOR_SVOGI)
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

#endif
