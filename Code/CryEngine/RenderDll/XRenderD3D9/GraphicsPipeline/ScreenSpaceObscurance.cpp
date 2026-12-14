// Copyright 2015-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "ScreenSpaceObscurance.h"

#include "D3DPostProcess.h"
#include "D3D_SVO.h"
#include "GraphicsPipeline/HeightMapAO.h"
#include "GraphicsPipeline/TiledShading.h"

struct ObscuranceConstants
{
	Vec4 screenSize;
	Vec4 nearFarClipDist;
	Vec4 viewSpaceParams;
	Vec4 ssdoParams;
	Vec4 hmaoParams;
};

// Code Modification - Independent Screen AO: The screen-space AO follows only the renderer settings (r_ssdo, r_ssdoMethod,
// r_ssdoRadius, r_ssdoGTRadius, r_RTAO_*) in every GI mode. No GI mode switches it, selects its method or scales its radius
// and strength, so the AO and the GI can be chosen apart.
bool CScreenSpaceObscuranceStage::IsObscuring() const
{
	return CRendererCVars::CV_r_ssdo != 0;
}

CScreenSpaceObscuranceStage::EMethod CScreenSpaceObscuranceStage::GetMethod() const
{
	const int method = CRendererCVars::CV_r_ssdoMethod;
	if (method == eMethod_RayTraced)
		return eMethod_RayTraced;
	// Code Modification - Single Screen Space AO: The removed analytic occluder method (2) runs the remaining GT-SSDO (1).
	if (method == eMethod_LegacyAnalyticOccluders)
		return eMethod_GTSSDO;
	// End of Code Modification - Single Screen Space AO
	return EMethod(clamp_tpl<int>(method, eMethod_SSDO, eMethod_Reference));
}
// End of Code Modification - Independent Screen AO

void CScreenSpaceObscuranceStage::Init()
{
	m_passObscurance.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_VS);
	m_passObscurance.AllocateTypedConstantBuffer<ObscuranceConstants>(eConstantBufferShaderSlot_PerPrimitive, EShaderStage_Pixel);
}

void CScreenSpaceObscuranceStage::Update()
{
	// Code Modification - RTAO: Leaving the ray traced method frees its targets only when asked to; keeping them makes
	// switching back instant.
	if (m_bRayTracedActive && (!IsObscuring() || GetMethod() != eMethod_RayTraced))
	{
		m_bRayTracedActive = false;
#if defined(FEATURE_SVO_GI)
		if (CRendererCVars::CV_r_RTAO_ReleaseOnDisable && CSvoRenderer::GetInstance())
			CSvoRenderer::GetInstance()->ReleaseRayTracedAO();
#endif
	}
	// End of Code Modification - RTAO

	if (IsObscuring())
	{
		// Code Modification - GTDO: Only the original SSDO supports half-resolution output.
		const bool bLowResOutput = (GetMethod() == eMethod_SSDO) && (CRendererCVars::CV_r_ssdoHalfRes == 3);

		CClearSurfacePass::Execute(m_graphicsPipelineResources.m_pTexSceneNormalsBent, Clr_Median);
		CClearSurfacePass::Execute(m_graphicsPipelineResources.m_pTexSceneSpecularTmp[bLowResOutput], Clr_Median);
	}
}

void CScreenSpaceObscuranceStage::Execute()
{
	PROFILE_LABEL_SCOPE("DIRECTIONAL_OCC");

	// Code Modification - GTDO: Choose the output size before dispatching either sampling path.
	const EMethod method = GetMethod();
	// Code Modification - RTAO Hybrid Partner: the screen space method under the rays. r_RTAO_ScreenDetail picks it
	// (1 GT-SSDO, 2 SSDO, 3 the old name of GT-SSDO); without it GT-SSDO is the seed and the fallback. The other methods run themselves.
	EMethod screenMethod = method;
	if (method == eMethod_RayTraced)
		screenMethod = CRendererCVars::CV_r_RTAO_ScreenDetail == 2 ? eMethod_SSDO : eMethod_GTSSDO; // Code Modification - Single Screen Space AO: 1 and 3 run the same method
	// End of Code Modification - RTAO Hybrid Partner
	// Code Modification - Probe GI Ambient Occlusion: Keep a world-space radius across camera distances.
	// Code Modification - Independent Screen AO: the radius is the renderer value in every GI mode.
	const float worldRadius = screenMethod == eMethod_SSDO ? CRenderer::CV_r_ssdoRadius : CRendererCVars::CV_r_ssdoGTRadius;
	// End of Code Modification - Independent Screen AO
	// Code Modification - RTAO: The ray traced method runs GT-SSDO underneath, so switching between both keeps its history.
	const int historyMethod = int(screenMethod); // Code Modification - RTAO Hybrid Partner: the partner keeps its own history
	// End of Code Modification - RTAO
	if (historyMethod != m_previousMethod || worldRadius != m_previousRadius) // Code Modification - RTAO: historyMethod
	{
		m_previousMethod = historyMethod; // Code Modification - RTAO: historyMethod
		m_previousRadius = worldRadius;
		m_temporalLastFrameID = -100;
	}
	// End of Code Modification - Probe GI Ambient Occlusion
	const bool bLowResOutput = (method == eMethod_SSDO) && (CRendererCVars::CV_r_ssdoHalfRes == 3);
	// End of Code Modification - GTDO
	CTexture* CRendererResources__s_ptexSceneSpecular = m_graphicsPipelineResources.m_pTexSceneSpecularTmp[bLowResOutput];

	CShader* pShader = CShaderMan::s_shDeferredShading;

	auto* heightMapAO = m_graphicsPipeline.GetStage<CHeightMapAOStage>();
	const bool bHMAOEnabled = (heightMapAO != nullptr) && (CRendererCVars::CV_r_HeightMapAO > 0);

	// Obscurance generation
	// Code Modification - GTDO: Keep the packed depth, lookup tables and temporal passes out of native SSDO.
	if (screenMethod != eMethod_SSDO) // Code Modification - RTAO Hybrid Partner: SSDO as the partner takes the original path
	{
		// Code Modification - RTAO: GT-SSDO first: the fallback beyond the BVH, the seed of new history and the whole
		// result until the rays are ready. Once the rays run with the BVH and a history it is skipped, and only computed
		// after all when the rays could not produce the frame.
		bool bScreenAO = true;
#if defined(FEATURE_SVO_GI)
		if (method == eMethod_RayTraced && CSvoRenderer::GetInstance() && CSvoRenderer::GetInstance()->CanSkipScreenAO(RenderView()->GetFrameId()))
			bScreenAO = false;
#endif
		if (bScreenAO)
			ExecuteOccluderMethods(screenMethod, CRendererResources__s_ptexSceneSpecular, worldRadius); // Code Modification - RTAO Hybrid Partner
		if (method == eMethod_RayTraced && !ExecuteRayTraced(bScreenAO) && !bScreenAO)
			ExecuteOccluderMethods(eMethod_GTSSDO, CRendererResources__s_ptexSceneSpecular, worldRadius); // Code Modification - Single Screen Space AO: the remaining GT-SSDO
		// End of Code Modification - RTAO
	}
	else
	// End of Code Modification - GTDO
	{
		uint64 rtMask = 0;
		rtMask |= CRendererCVars::CV_r_ssdoHalfRes ? g_HWSR_MaskBit[HWSR_SAMPLE0] : 0;
		rtMask |= bHMAOEnabled ? g_HWSR_MaskBit[HWSR_SAMPLE1] : 0;
		rtMask |= CRendererCVars::CV_r_DeferredShadingTiled == CTiledShadingStage::eDeferredMode_Disabled ? g_HWSR_MaskBit[HWSR_SAMPLE2] : 0;

		// Extreme magnification as happening with small FOVs will cause banding issues with half-res depth
		if (CRendererCVars::CV_r_ssdoHalfRes == 2 && RAD2DEG(RenderView()->GetCamera(CCamera::eEye_Left).GetFov()) < 30)
			rtMask &= ~g_HWSR_MaskBit[HWSR_SAMPLE0];

		static CCryNameTSCRC techSampling("SSDO_Sampling");

		m_passObscurance.SetPrimitiveFlags(CRenderPrimitive::eFlags_None);
		m_passObscurance.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
		m_passObscurance.SetTechnique(pShader, techSampling, rtMask);
		m_passObscurance.SetRenderTarget(0, CRendererResources__s_ptexSceneSpecular);
		m_passObscurance.SetState(GS_NODEPTHTEST);
		m_passObscurance.SetRequirePerViewConstantBuffer(true);
		m_passObscurance.SetFlags(CPrimitiveRenderPass::ePassFlags_VrProjectionPass);

		// These 'pairs' all used the same samplerstate!!
		m_passObscurance.SetTexture(0, m_graphicsPipelineResources.m_pTexSceneNormalsMap);
		m_passObscurance.SetTexture(1, m_graphicsPipelineResources.m_pTexLinearDepth);
		m_passObscurance.SetTexture(5, m_graphicsPipelineResources.m_pTexLinearDepthScaled[bLowResOutput]);
		if (bHMAOEnabled)
		{
			m_passObscurance.SetTexture(11, heightMapAO->GetHeightMapAOScreenDepthTex());
			m_passObscurance.SetTexture(12, heightMapAO->GetHeightMapAOTex());
		}
		m_passObscurance.SetSampler(0, EDefaultSamplerStates::PointClamp);

		m_passObscurance.SetTexture(3, CRendererResources::s_ptexAOVOJitter);
		m_passObscurance.SetSampler(1, EDefaultSamplerStates::PointWrap);

		{
			SRenderViewInfo viewInfo[CCamera::eEye_eCount];
			size_t viewInfoCount = m_graphicsPipeline.GenerateViewInfo(viewInfo);

			Vec4 viewSpaceParams[CCamera::eEye_eCount];
			for (uint32 i = 0; i < viewInfoCount; i++)
			{
				Matrix44 projMat = viewInfo[i].projMatrix;
				float stereoShift = projMat.m20 * 2.0f;
				viewSpaceParams[i] = Vec4(2.0f / projMat.m00, 2.0f / projMat.m11, (-1.0f + stereoShift) / projMat.m00, -1.0f / projMat.m11);
			}

			auto constants = m_passObscurance.BeginTypedConstantUpdate<ObscuranceConstants>(eConstantBufferShaderSlot_PerPrimitive, EShaderStage_Pixel);

			constants->screenSize = Vec4((float)m_graphicsPipelineResources.m_pTexLinearDepth->GetWidth(), (float)m_graphicsPipelineResources.m_pTexLinearDepth->GetHeight(), 1.0f / (float)CRendererResources__s_ptexSceneSpecular->GetWidth(), 1.0f / (float)CRendererResources__s_ptexSceneSpecular->GetHeight());
			constants->nearFarClipDist = Vec4(viewInfo[0].nearClipPlane, viewInfo[0].farClipPlane, 0, 0);

			// Code Modification - Independent Screen AO: the voxel GI no longer scales the radius (e_svoTI_SSAOAmount).
			const float radius = worldRadius / viewInfo[0].farClipPlane;
			// End of Code Modification - Independent Screen AO
			constants->ssdoParams = Vec4(radius * 0.5f * viewInfo[0].projMatrix.m00, radius * 0.5f * viewInfo[0].projMatrix.m11,
			                             CRenderer::CV_r_ssdoRadiusMin, CRenderer::CV_r_ssdoRadiusMax);

			constants->viewSpaceParams = viewSpaceParams[0];

			if (bHMAOEnabled)
			{
				assert(heightMapAO->GetHeightMapAOTex() && heightMapAO->GetHeightMapAOScreenDepthTex());
				assert(heightMapAO->GetHeightMapAOTex()->GetWidth() == heightMapAO->GetHeightMapAOScreenDepthTex()->GetWidth() && heightMapAO->GetHeightMapAOTex()->GetHeight() == heightMapAO->GetHeightMapAOScreenDepthTex()->GetHeight());
				const float resolutionFactor = (float)heightMapAO->GetHeightMapAOTex()->GetWidth() / (float)CRendererResources__s_ptexSceneSpecular->GetWidth();
				constants->hmaoParams = Vec4(1.0f / (float)heightMapAO->GetHeightMapAOTex()->GetWidth(), 1.0f / (float)heightMapAO->GetHeightMapAOTex()->GetHeight(), resolutionFactor, 0);
			}
			else
			{
				constants->hmaoParams = Vec4(0, 0, 0, 0);
			}

			if (viewInfoCount > 1)
			{
				constants.BeginStereoOverride(true);
				constants->viewSpaceParams = viewSpaceParams[1];
			}

			m_passObscurance.EndTypedConstantUpdate(constants);
		}

		m_passObscurance.Execute();
	}

	// Filtering pass
	// Code Modification - GTDO: Occluder-based methods resolve their result before the native filter.
	if (screenMethod != eMethod_SSDO) // Code Modification - RTAO Hybrid Partner: screenMethod
	{
		// The occluder based methods filter their own output
	}
	else if (CRenderer::CV_r_ssdo != 99)
	// End of Code Modification - GTDO
	{
		const int32 sizeX = m_graphicsPipelineResources.m_pTexLinearDepth->GetWidth();
		const int32 sizeY = m_graphicsPipelineResources.m_pTexLinearDepth->GetHeight();
		const int32 srcSizeX = CRendererResources__s_ptexSceneSpecular->GetWidth();
		const int32 srcSizeY = CRendererResources__s_ptexSceneSpecular->GetHeight();

		if (m_passFilter.IsDirty(bLowResOutput))
		{
			static CCryNameTSCRC techFilter("SSDO_Filter");
			m_passFilter.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
			m_passFilter.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
			m_passFilter.SetTechnique(pShader, techFilter, 0);
			m_passFilter.SetRenderTarget(0, m_graphicsPipelineResources.m_pTexSceneNormalsBent);
			m_passFilter.SetState(GS_NODEPTHTEST);
			m_passFilter.SetTexture(0, CRendererResources__s_ptexSceneSpecular);
			m_passFilter.SetTexture(1, m_graphicsPipelineResources.m_pTexLinearDepth);
			m_passFilter.SetSampler(0, EDefaultSamplerStates::LinearClamp);
			m_passFilter.SetSampler(1, EDefaultSamplerStates::PointClamp);
		}

		static CCryNameR sourceTexSizeName("SSDO_SourceTexSize");
		static CCryNameR blurOffsetName("SSDO_BlurOffset");
		static CCryNameR blurKernelName("SSDO_BlurKernel");

		m_passFilter.BeginConstantUpdate();

		Vec4 v = Vec4((float)srcSizeX, (float)srcSizeY, 0, 0);
		m_passFilter.SetConstant(sourceTexSizeName, v, eHWSC_Pixel);
		v = Vec4(0.5f / (float)sizeX, 0.5f / (float)sizeY, 1.0f / (float)srcSizeX, 1.0f / (float)srcSizeY);
		m_passFilter.SetConstant(blurOffsetName, v, eHWSC_Pixel);
		v = Vec4(2.0f / srcSizeX, 0, 2.0f / srcSizeY, 10.0f);  // w: weight coef
		m_passFilter.SetConstant(blurKernelName, v, eHWSC_Pixel);

		m_passFilter.Execute();
	}
	else  // For debugging
	{
		PostProcessUtils().StretchRect(CRendererResources__s_ptexSceneSpecular, m_graphicsPipelineResources.m_pTexSceneNormalsBent);
	}

	// Code Modification - RTAO Hybrid Partner: with SSDO underneath, the rays combine with its filtered result.
	if (method == eMethod_RayTraced && screenMethod == eMethod_SSDO)
		ExecuteRayTraced(true);
	// End of Code Modification - RTAO Hybrid Partner

	if (IsColorBleeding())
	{
		// Generate low frequency scene albedo for color bleeding (convolution not gamma correct but acceptable)
		m_passAlbedoDownsample0.Execute(m_graphicsPipelineResources.m_pTexSceneDiffuse, m_graphicsPipelineResources.m_pTexDisplayTargetScaled[0]);
		m_passAlbedoDownsample1.Execute(m_graphicsPipelineResources.m_pTexDisplayTargetScaled[0], m_graphicsPipelineResources.m_pTexDisplayTargetScaled[1]);
		m_passAlbedoDownsample2.Execute(m_graphicsPipelineResources.m_pTexDisplayTargetScaled[1], m_graphicsPipelineResources.m_pTexAOColorBleed);
		m_passAlbedoBlur.Execute(m_graphicsPipelineResources.m_pTexAOColorBleed, m_graphicsPipelineResources.m_pTexDisplayTargetScaled[2], 1.0f, 4.0f);
	}
}

//////////////////////////////////////////////////////////////////////////
// Code Modification - GTDO: Run the upstream occluder methods within the existing SSDO stage.
// Occluder based methods: GT-SSDO (formerly named CTAO) and the ray marched reference
// GT-SSDO is based on the CORTAO reference implementation by Daniel Isheden (MIT License, https://github.com/theagentd/CORTAO)
//////////////////////////////////////////////////////////////////////////

namespace
{
struct SOccluderLUTDesc
{
	int         rayCount;      // Has to match the ray count the sampling shader was compiled for
	int         directionRes;
	int         radiusRes;
	ETEX_Format format;        // 16 ray bits per channel
	const char* szName;
};

const SOccluderLUTDesc s_occluderLUTs[] =
{
	{ 16, 24, 16, eTF_R16,          "$SsdoOccluderLUT16" },
	// Code Modification - Single Screen Space AO: the 32 and 64 ray tables served only the removed analytic occluders.
};

// For every occluder direction (sphere mapped, tangent space) and occluder radius, precompute the mask of rays blocked by it.
// Ray i is stored in bit (i % 16) of channel (i / 16).
void GenerateOccluderLUT(const SOccluderLUTDesc& desc, std::vector<uint16>& lut)
{
	const int rayCount = desc.rayCount;
	const int channels = rayCount / 16;
	const float goldenAngle = gf_PI * (3.0f - sqrtf(5.0f));
	const float maxOccluderRadius = sqrtf(2.0f);

	std::vector<Vec3> rayDirections(rayCount);
	for (int i = 0; i < rayCount; ++i)
	{
		const float angle = i * goldenAngle;
		const float radius = sqrtf((i + 0.5f) / rayCount);
		const float x = cosf(angle) * radius;
		const float y = sinf(angle) * radius;
		rayDirections[i] = Vec3(x, y, sqrtf(max(1.0f - x * x - y * y, 0.0f)));
	}

	const int sliceSize = desc.directionRes * desc.directionRes;
	lut.assign(sliceSize * desc.radiusRes * channels, 0);

	std::vector<int> closestTexel(rayCount);
	std::vector<float> closestCosAngle(rayCount);

	for (int z = 0; z < desc.radiusRes; ++z)
	{
		const float occluderRadius = maxOccluderRadius * (z + 0.5f) / desc.radiusRes;
		const float occluderCosAngle = 1.0f - occluderRadius * occluderRadius * 0.5f;

		uint16* pSlice = &lut[z * sliceSize * channels];

		std::fill(closestTexel.begin(), closestTexel.end(), -1);
		std::fill(closestCosAngle.begin(), closestCosAngle.end(), -1.0f);

		for (int y = 0; y < desc.directionRes; ++y)
		{
			for (int x = 0; x < desc.directionRes; ++x)
			{
				// Decode sphere map
				const float ex = (x + 0.5f) / desc.directionRes * 2.0f - 1.0f;
				const float ey = (y + 0.5f) / desc.directionRes * 2.0f - 1.0f;
				const float ez = max(1.0f - ex * ex - ey * ey, 0.0f);
				const float scale = 2.0f * sqrtf(ez);
				const Vec3 occluderDirection(ex * scale, ey * scale, ez * 2.0f - 1.0f);

				if (occluderDirection.z == -1.0f)
					continue;

				const int texel = y * desc.directionRes + x;
				uint16* pTexel = pSlice + texel * channels;

				for (int i = 0; i < rayCount; ++i)
				{
					const float cosAngle = occluderDirection.Dot(rayDirections[i]);
					if (cosAngle > closestCosAngle[i])
					{
						closestCosAngle[i] = cosAngle;
						closestTexel[i] = texel;
					}
					if (cosAngle > occluderCosAngle)
						pTexel[i >> 4] |= uint16(1 << (i & 15));
				}
			}
		}

		// Small occluders can fall between all rays, make sure every ray is blocked by the texel closest to it
		for (int i = 0; i < rayCount; ++i)
		{
			if (closestTexel[i] >= 0)
				pSlice[closestTexel[i] * channels + (i >> 4)] |= uint16(1 << (i & 15));
		}
	}
}
}

bool CScreenSpaceObscuranceStage::PrepareOccluderResources(int width, int height, int rayCountIndex)
{
	_smart_ptr<CTexture>& pOccluderLUT = m_pTexOccluderLUT[rayCountIndex];
	if (!pOccluderLUT)
	{
		const SOccluderLUTDesc& desc = s_occluderLUTs[rayCountIndex];

		std::vector<uint16> lut;
		GenerateOccluderLUT(desc, lut);

		pOccluderLUT = CTexture::GetOrCreate3DTexture(desc.szName, desc.directionRes, desc.directionRes, desc.radiusRes, 1,
		                                              FT_DONT_STREAM | FT_NOMIPS, reinterpret_cast<const byte*>(lut.data()), desc.format);
	}

	if (!m_pTexPackedData)
	{
		// TODO: Vulkan lacks individual subresource states, which the mip chain passes rely on (see CMipmapGenPass)
#if CRY_RENDERER_VULKAN
		const uint32 flags = FT_DONT_STREAM | FT_NOMIPS;
#else
		const uint32 flags = FT_DONT_STREAM | FT_FORCE_MIPS;
#endif
		const std::string texName = "$SsdoPackedData" + m_graphicsPipeline.GetUniqueIdentifierName();
		m_pTexPackedData = CTexture::GetOrCreateRenderTarget(texName.c_str(), width, height, Clr_Empty, eTT_2D, flags, eTF_Unknown);
	}

	if (m_pTexPackedData->Invalidate(width, height, eTF_R32F) || !CTexture::IsTextureExist(m_pTexPackedData))
		m_pTexPackedData->CreateRenderTarget(eTF_R32F, Clr_Empty);

	return CTexture::IsTextureExist(m_pTexPackedData) && CTexture::IsTextureExist(pOccluderLUT);
}

bool CScreenSpaceObscuranceStage::PrepareReferenceResources(int width, int height)
{
	for (int i = 0; i < 2; ++i)
	{
		if (!m_pTexRefAccum[i])
		{
			const std::string texName = (i == 0 ? "$SsdoRefAccum0" : "$SsdoRefAccum1") + m_graphicsPipeline.GetUniqueIdentifierName();
			m_pTexRefAccum[i] = CTexture::GetOrCreateRenderTarget(texName.c_str(), width, height, Clr_Empty, eTT_2D, FT_DONT_STREAM | FT_NOMIPS, eTF_Unknown);
		}

		if (m_pTexRefAccum[i]->Invalidate(width, height, eTF_R32G32B32A32F) || !CTexture::IsTextureExist(m_pTexRefAccum[i]))
		{
			m_pTexRefAccum[i]->CreateRenderTarget(eTF_R32G32B32A32F, Clr_Empty);
			m_refFrameCount = 0;
		}
	}

	return CTexture::IsTextureExist(m_pTexRefAccum[0]) && CTexture::IsTextureExist(m_pTexRefAccum[1]);
}

bool CScreenSpaceObscuranceStage::PrepareTemporalResources(int width, int height)
{
	const ETEX_Format depthFormat = m_graphicsPipelineResources.m_pTexLinearDepth->GetDstFormat();

	struct STarget
	{
		_smart_ptr<CTexture>* ppTex;
		const char*           szName;
		ETEX_Format           format;
	};
	const STarget targets[] =
	{
		{ &m_pTexTemporalCurrent,    "$SsdoTemporalCurrent",  eTF_R8G8B8A8     },
		{ &m_pTexTemporalHistory[0], "$SsdoTemporalHistory0", eTF_R16G16B16A16 },
		{ &m_pTexTemporalHistory[1], "$SsdoTemporalHistory1", eTF_R16G16B16A16 },
		{ &m_pTexTemporalDepth,      "$SsdoTemporalDepth",    depthFormat      },
	};

	bool bReady = true;
	for (const STarget& target : targets)
	{
		_smart_ptr<CTexture>& pTex = *target.ppTex;
		if (!pTex)
		{
			const std::string texName = target.szName + m_graphicsPipeline.GetUniqueIdentifierName();
			pTex = CTexture::GetOrCreateRenderTarget(texName.c_str(), width, height, Clr_Empty, eTT_2D, FT_DONT_STREAM | FT_NOMIPS, eTF_Unknown);
		}

		if (pTex->Invalidate(width, height, target.format) || !CTexture::IsTextureExist(pTex))
		{
			pTex->CreateRenderTarget(target.format, Clr_Empty);
			m_temporalLastFrameID = -100;  // The history is gone
		}

		bReady &= CTexture::IsTextureExist(pTex);
	}

	return bReady;
}

void CScreenSpaceObscuranceStage::ExecuteOccluderMethods(EMethod method, CTexture* pTempTex, float radius)
{
	PROFILE_LABEL_SCOPE("SSDO_OCCLUDERS");

	CShader* pShader = CShaderMan::s_shDeferredShading;
	CTexture* pLinearDepthTex = m_graphicsPipelineResources.m_pTexLinearDepth;
	CTexture* pTargetTex = m_graphicsPipelineResources.m_pTexSceneNormalsBent;

	const int width = pLinearDepthTex->GetWidth();
	const int height = pLinearDepthTex->GetHeight();

	// Code Modification - Single Screen Space AO: GT-SSDO counts 16 rays; r_ssdoGTRays only drove the removed analytic occluders.
	const int rayCountIndex = 0;
	// End of Code Modification - Single Screen Space AO

	if (!PrepareOccluderResources(width, height, rayCountIndex))
		return;

	auto* heightMapAO = m_graphicsPipeline.GetStage<CHeightMapAOStage>();
	const bool bHMAOEnabled = (heightMapAO != nullptr) && (CRendererCVars::CV_r_HeightMapAO > 0);

	SRenderViewInfo viewInfo[CCamera::eEye_eCount];
	m_graphicsPipeline.GenerateViewInfo(viewInfo);

	// Own temporal accumulation, independent of temporal AA (which the editor doesn't support)
	const bool bTemporal = (method != eMethod_Reference) && (CRendererCVars::CV_r_ssdoGTTemporal != 0) && PrepareTemporalResources(width, height);

	// The sampling pattern is only animated when a temporal filter is going to resolve it afterwards
	const bool bTemporalAA = !gcpRendD3D->IsEditorMode() && ((1 << CRendererCVars::CV_r_AntialiasingMode) & eAT_REQUIRES_PREVIOUSFRAME_MASK) != 0;
	const uint32 patternFrame = bTemporal ? m_temporalFrame : uint32(gRenDev->GetRenderFrameID());
	const uint32 randomSeed = (bTemporal || bTemporalAA) ? patternFrame * 2654435761u : 0x9E3779B9u;

	// Mips smaller than this don't contribute anything useful
	const int lastMip = clamp_tpl(int(logf(float(min(width, height)) / 32.0f) / logf(2.0f)), 0, min(int(m_pTexPackedData->GetNumMips()), kMaxPackedMips) - 1);

	const Vec4 screenSize(float(width), float(height), 1.0f / float(width), 1.0f / float(height));
	const Vec4 prepassParams(viewInfo[0].farClipPlane, float(randomSeed & 0xFFFF), float(randomSeed >> 16), 0.0f);

	static CCryNameR screenSizeName("CTAO_ScreenSize");
	static CCryNameR prepassParamsName("CTAO_PrepassParams");
	static CCryNameR mipParamsName("CTAO_MipParams");
	static CCryNameR unprojectParamsName("CTAO_UnprojectParams");
	static CCryNameR projectParamsName("CTAO_ProjectParams");
	static CCryNameR radiusParamsName("CTAO_RadiusParams");
	static CCryNameR occluderParamsName("CTAO_OccluderParams");
	static CCryNameR patternParamsName("CTAO_PatternParams");
	static CCryNameR hmaoParamsName("CTAO_HMAOParams");

	// Pack linear depth and view space normals
	{
		if (m_passPack.IsDirty(m_pTexPackedData->GetTextureID(), width, height))
		{
			static CCryNameTSCRC techPrepass("CTAO_Prepass");

			auto rtv = SResourceView::RenderTargetView(DeviceFormats::ConvertFromTexFormat(m_pTexPackedData->GetDstFormat()), 0, -1, 0);

			m_passPack.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
			m_passPack.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
			m_passPack.SetTechnique(pShader, techPrepass, 0);
			m_passPack.SetRenderTarget(0, m_pTexPackedData, m_pTexPackedData->GetDevTexture()->GetOrCreateResourceViewHandle(rtv));
			m_passPack.SetState(GS_NODEPTHTEST);
			m_passPack.SetRequirePerViewConstantBuffer(true);
			m_passPack.SetTexture(0, m_graphicsPipelineResources.m_pTexSceneNormalsMap);
			m_passPack.SetTexture(1, pLinearDepthTex);
		}

		m_passPack.BeginConstantUpdate();
		m_passPack.SetConstant(prepassParamsName, prepassParams, eHWSC_Pixel);
		m_passPack.Execute();
	}

	// Mip chain, improves the cache coherency of far away samples
	for (int mip = 1; mip <= lastMip; ++mip)
	{
		auto& pass = m_passPackMips[mip - 1];

		if (pass.IsDirty(m_pTexPackedData->GetTextureID(), width, height))
		{
			static CCryNameTSCRC techPrepassMip("CTAO_PrepassMip");

			auto rtv = SResourceView::RenderTargetView(DeviceFormats::ConvertFromTexFormat(m_pTexPackedData->GetDstFormat()), 0, -1, mip);
			auto srv = SResourceView::ShaderResourceView(DeviceFormats::ConvertFromTexFormat(m_pTexPackedData->GetDstFormat()), 0, -1, mip - 1, 1);

			pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
			pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
			pass.SetTechnique(pShader, techPrepassMip, 0);
			pass.SetRenderTarget(0, m_pTexPackedData, m_pTexPackedData->GetDevTexture()->GetOrCreateResourceViewHandle(rtv));
			pass.SetState(GS_NODEPTHTEST);
			pass.SetTexture(2, m_pTexPackedData, m_pTexPackedData->GetDevTexture()->GetOrCreateResourceViewHandle(srv));
		}

		const int srcWidth = max(width >> (mip - 1), 1);
		const int srcHeight = max(height >> (mip - 1), 1);

		pass.BeginConstantUpdate();
		pass.SetConstant(prepassParamsName, prepassParams, eHWSC_Pixel);
		pass.SetConstant(mipParamsName, Vec4(float(srcWidth - 1), float(srcHeight - 1), float(mip), 0.0f), eHWSC_Pixel);
		pass.Execute();
	}

#if (CRY_RENDERER_DIRECT3D >= 120)
	if (lastMip > 0)
	{
		// Revert state of resource to one coherent resource-state after writing the mips
		CDeviceCommandListRef commandList = GetDeviceObjectFactory().GetCoreCommandList();
		CCryDX12Resource<ID3D11ResourceToImplement>* DX11res = reinterpret_cast<CCryDX12Resource<ID3D11ResourceToImplement>*>(m_pTexPackedData->GetDevTexture()->GetBaseTexture());
		NCryDX12::CResource& DX12res = DX11res->GetDX12Resource();
		NCryDX12::CCommandList* DX12cmd = commandList.GetDX12CommandList();

		DX12cmd->SetResourceState(DX12res, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES);
	}
#endif

	// View space: x right, y up, -z forward. Texture space: y down.
	const Matrix44& projMat = viewInfo[0].projMatrix;
	const float invProjX = 1.0f / projMat.m00;
	const float invProjY = 1.0f / projMat.m11;

	const Vec4 unprojectParams(2.0f * invProjX, -2.0f * invProjY, (projMat.m20 - 1.0f) * invProjX, (projMat.m21 + 1.0f) * invProjY);
	const Vec4 projectParams(0.5f * projMat.m00, -0.5f * projMat.m11, 0.5f * projMat.m20 - 0.5f, -0.5f * projMat.m21 - 0.5f);

	const float maxScreenRadius = clamp_tpl(CRendererCVars::CV_r_ssdoGTMaxScreenRadius, 0.01f, 0.5f);
	const float maxApparentRadius = invProjY * maxScreenRadius * 2.0f;
	// Code Modification - Screen AO Min Screen Radius: like r_ssdoRadiusMin of the original SSDO, a lower bound on the screen
	// size keeps distant rocks and trees shaded instead of shrinking the sphere to a few pixels. 0 (the default) adds no bound.
	const float minScreenRadius = min(clamp_tpl(CRendererCVars::CV_r_ssdoGTMinScreenRadius, 0.0f, 0.5f), maxScreenRadius);
	const float minApparentRadius = invProjY * minScreenRadius * 2.0f;
	const float minRadiusCoefficient = minApparentRadius / sqrtf(minApparentRadius * minApparentRadius + 1.0f);
	// End of Code Modification - Screen AO Min Screen Radius
	const float mipBias = -4.0f;

	const Vec4 radiusParams(
		max(radius, 0.01f),
		maxApparentRadius / sqrtf(maxApparentRadius * maxApparentRadius + 1.0f),
		invProjX / float(width) * sqrtf(2.0f),
		logf(projMat.m11 * float(height) * 0.5f) / logf(2.0f) + mipBias);

	if (method == eMethod_Reference)
	{
		ExecuteReference(screenSize, unprojectParams, projectParams, radiusParams, viewInfo[0].farClipPlane, viewInfo[0].cameraProjMatrix);
		return;
	}

	// 16x16 interleaved pattern with two filter passes, or 4x4 with a single pass.
	// Measured without temporal AA, the 16 strata of the 4x4 pattern leave about 2.5 times the noise of the 16x16 pattern
	// behind for the ray counting of GT-SSDO.
	// With the temporal accumulation the 4x4 pattern is enough per frame: its 16 strata are extended to the full 256
	// by stepping through the second level over 16 frames, which needs a much smaller spatial filter.
	const bool bLargePattern = CRendererCVars::CV_r_ssdoGTPattern == 0 ? !bTemporal : (CRendererCVars::CV_r_ssdoGTPattern >= 2);
	const int numFilterPasses = bLargePattern ? 2 : 1;

	// Bit reversed order, so that any run of 2, 4 or 8 frames is spread evenly as well
	static const float s_coarseStrata[16] = { 0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15 };
	const float coarseStratum = bTemporal ? s_coarseStrata[m_temporalFrame & 15] : 8.0f;

	// The last filter pass has to end up in pTargetTex, or in the input of the temporal pass
	CTexture* pFilteredTex = bTemporal ? m_pTexTemporalCurrent.get() : pTargetTex;
	CTexture* pSamplingTex = (numFilterPasses == 2) ? pTargetTex : pTempTex;

	// Occluder sampling
	{
		CFullscreenPass& pass = m_passCtaoSampling; // Code Modification - Single Screen Space AO: the only occluder sampling pass

		// Samples per pixel: 8, 12, 16, 24, 32
		const int quality = clamp_tpl(CRendererCVars::CV_r_ssdoGTQuality, 0, 4);

		uint64 rtMask = 0;
		rtMask |= (quality & 1) ? g_HWSR_MaskBit[HWSR_SAMPLE0] : 0;
		rtMask |= (quality & 2) ? g_HWSR_MaskBit[HWSR_SAMPLE1] : 0;
		rtMask |= (quality & 4) ? g_HWSR_MaskBit[HWSR_SAMPLE3] : 0;
		rtMask |= bHMAOEnabled ? g_HWSR_MaskBit[HWSR_SAMPLE2] : 0;

		// The height map AO stage only provides its textures once the level has a height map AO frustum, and switches
		// them with r_HeightMapAO. Until then it hands out a white texture, so the pass has to follow those changes.
		CTexture* pHMAODepthTex = bHMAOEnabled ? heightMapAO->GetHeightMapAOScreenDepthTex() : nullptr;
		CTexture* pHMAOTex = bHMAOEnabled ? heightMapAO->GetHeightMapAOTex() : nullptr;
		const int hmaoDepthTexID = pHMAODepthTex ? pHMAODepthTex->GetTextureID() : -1;
		const int hmaoTexID = pHMAOTex ? pHMAOTex->GetTextureID() : -1;

		if (pass.IsDirty(rtMask, m_pTexPackedData->GetTextureID(), pSamplingTex->GetTextureID(), width, height, hmaoDepthTexID, hmaoTexID))
		{
			static CCryNameTSCRC techCtaoSampling("CTAO_Sampling");

			pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
			pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
			pass.SetTechnique(pShader, techCtaoSampling, rtMask);
			pass.SetRenderTarget(0, pSamplingTex);
			pass.SetState(GS_NODEPTHTEST);
			pass.SetRequirePerViewConstantBuffer(true);

			pass.SetTexture(0, m_graphicsPipelineResources.m_pTexSceneNormalsMap);
			pass.SetTexture(2, m_pTexPackedData);
			pass.SetTexture(3, m_pTexOccluderLUT[rayCountIndex]);
			// Always set, also without height map AO: the pass keeps what was bound before, and the textures of the
			// height map AO stage stop being valid when r_HeightMapAO is switched off, which then keeps the whole pass
			// from being drawn.
			pass.SetTexture(1, pLinearDepthTex);
			pass.SetTexture(11, bHMAOEnabled ? pHMAODepthTex : CRendererResources::s_ptexWhite);
			pass.SetTexture(12, bHMAOEnabled ? pHMAOTex : CRendererResources::s_ptexWhite);
			pass.SetSampler(0, EDefaultSamplerStates::PointClamp);
			pass.SetSampler(1, EDefaultSamplerStates::PointBorder_Black);
		}

		const float maxSlopeCompensation = 4.0f;
		const float backfaceThreshold = 0.5f;
		const Vec4 occluderParams(1.0f / maxSlopeCompensation, backfaceThreshold, clamp_tpl(CRendererCVars::CV_r_ssdoGTBackfaceBoost, 0.0f, 1.0f), float(lastMip));

		pass.BeginConstantUpdate();
		pass.SetConstant(screenSizeName, screenSize, eHWSC_Pixel);
		pass.SetConstant(prepassParamsName, prepassParams, eHWSC_Pixel);
		pass.SetConstant(unprojectParamsName, unprojectParams, eHWSC_Pixel);
		pass.SetConstant(projectParamsName, projectParams, eHWSC_Pixel);
		pass.SetConstant(radiusParamsName, radiusParams, eHWSC_Pixel);
		pass.SetConstant(occluderParamsName, occluderParams, eHWSC_Pixel);
		pass.SetConstant(patternParamsName, Vec4(bLargePattern ? 1.0f : 0.0f, coarseStratum, minRadiusCoefficient, 0.0f), eHWSC_Pixel); // Code Modification - Screen AO Min Screen Radius: z

		if (bHMAOEnabled)
		{
			const float resolutionFactor = (float)pHMAOTex->GetWidth() / (float)pSamplingTex->GetWidth();
			pass.SetConstant(hmaoParamsName, Vec4(1.0f / (float)pHMAOTex->GetWidth(), 1.0f / (float)pHMAOTex->GetHeight(), resolutionFactor, 0), eHWSC_Pixel);
		}

		pass.Execute();
	}

	// Edge aware 4x4 box blur matching the interleaved sampling pattern.
	// The large pattern needs a pass with a tap spacing of 4 pixels in front of the dense one.
	static CCryNameR detailParamsName("CTAO_DetailParams");
	const float detailStrength = max(CRendererCVars::CV_r_ssdoGTDetail, 0.0f);

	for (int i = 0; i < numFilterPasses; ++i)
	{
		auto& pass = m_passOccluderFilter[i];
		const bool bWidePass = (numFilterPasses == 2) && (i == 0);
		CTexture* pSrcTex = (i == 0) ? pSamplingTex : pTempTex;
		CTexture* pDstTex = (i == numFilterPasses - 1) ? pFilteredTex : pTempTex;

		if (pass.IsDirty(m_pTexPackedData->GetTextureID(), pSrcTex->GetTextureID(), pDstTex->GetTextureID(), width, height))
		{
			static CCryNameTSCRC techFilter("CTAO_Filter");

			pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
			pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
			pass.SetTechnique(pShader, techFilter, 0);
			pass.SetRenderTarget(0, pDstTex);
			pass.SetState(GS_NODEPTHTEST);
			pass.SetRequirePerViewConstantBuffer(true);
			pass.SetTexture(0, pSrcTex);
			pass.SetTexture(1, pLinearDepthTex);
			pass.SetTexture(2, m_pTexPackedData);
			pass.SetTexture(7, m_graphicsPipelineResources.m_pTexSceneNormalsMap);
		}

		static CCryNameR filterParamsName("CTAO_FilterParams");

		// The occlusion of the normal map detail goes on top of whatever writes the final result,
		// after all filtering, which would blur it away
		const bool bFinalPass = !bTemporal && (i == numFilterPasses - 1);

		const float passSelector = bWidePass ? 3.0f : 1.0f;  // > 2 selects the wide pass in CTAO_Filter_PS
		const float depthSensitivity = 512.0f;
		const float normalSensitivity = 16.0f / 32.0f;  // Normal differences are in units of the 5 bit packed components

		pass.BeginConstantUpdate();
		pass.SetConstant(filterParamsName, Vec4(passSelector, depthSensitivity, normalSensitivity, 0.0f), eHWSC_Pixel);
		pass.SetConstant(detailParamsName, Vec4(bFinalPass ? detailStrength : 0.0f, 0.0f, 0.0f, 0.0f), eHWSC_Pixel);
		pass.Execute();
	}

	// Temporal accumulation: blends the result with the history, reprojected through the depth of the current frame.
	// Occlusion belongs to the surface, so camera motion alone doesn't invalidate the history, only disocclusions do.
	if (bTemporal)
	{
		const int frameID = gRenDev->GetRenderFrameID();
		const bool bHistoryValid = (frameID - m_temporalLastFrameID) >= 0 && (frameID - m_temporalLastFrameID) <= 1;

		const int dstIndex = 1 - m_temporalIndex;
		CTexture* pHistoryTex = m_pTexTemporalHistory[m_temporalIndex];
		CTexture* pNewHistoryTex = m_pTexTemporalHistory[dstIndex];
		auto& pass = m_passTemporal[dstIndex];

		// Code Modification - Screen AO Motion History: the object velocity written by the GBuffer stage (zero where only the
		// camera moved), the same buffer temporal AA and the GI reprojection read.
		CTexture* pVelocityTex = m_graphicsPipelineResources.m_pTexVelocityObjects[0];
		if (!CTexture::IsTextureExist(pVelocityTex))
			pVelocityTex = CRendererResources::s_ptexBlack;
		// End of Code Modification - Screen AO Motion History

		if (pass.IsDirty(pFilteredTex->GetTextureID(), pHistoryTex->GetTextureID(), pNewHistoryTex->GetTextureID(), pTargetTex->GetTextureID(), width, height, pVelocityTex->GetTextureID())) // Code Modification - Screen AO Motion History: velocity
		{
			static CCryNameTSCRC techTemporal("CTAO_Temporal");

			pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
			pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
			pass.SetTechnique(pShader, techTemporal, 0);
			pass.SetRenderTarget(0, pTargetTex);
			pass.SetRenderTarget(1, pNewHistoryTex);
			pass.SetState(GS_NODEPTHTEST);
			pass.SetRequirePerViewConstantBuffer(true);
			pass.SetTexture(0, pFilteredTex);
			pass.SetTexture(1, pLinearDepthTex);
			pass.SetTexture(5, pHistoryTex);
			pass.SetTexture(6, m_pTexTemporalDepth);
			pass.SetTexture(7, m_graphicsPipelineResources.m_pTexSceneNormalsMap);
			pass.SetTexture(8, pVelocityTex); // Code Modification - Screen AO Motion History
			pass.SetSampler(2, EDefaultSamplerStates::LinearClamp);
		}

		static CCryNameR temporalParamsName("CTAO_TemporalParams");

		// Exponential average with the weight of a window of that many frames
		const float frames = float(clamp_tpl(CRendererCVars::CV_r_ssdoGTTemporalFrames, 1, 64));
		const float currentWeight = 2.0f / (frames + 1.0f);
		const float depthTolerance = 0.03f;

		pass.BeginConstantUpdate();
		pass.SetConstant(temporalParamsName, Vec4(currentWeight, depthTolerance, bHistoryValid ? 1.0f : 0.0f, viewInfo[0].farClipPlane), eHWSC_Pixel);
		// Code Modification - CTAO Stable History: GT-SSDO counts blocked rays, whose result changes strongly between the strata of
		// the pattern; with the same exponential window the still view kept a visible shimmer.
		// y is the weight of a window twice as long, which the shader uses while the view holds and leaves as it moves (0: off).
		const float stillWeight = (method == eMethod_GTSSDO && CRendererCVars::CV_r_ssdoCTAOStableHistory != 0) ? 2.0f / (min(frames * 2.0f, 64.0f) + 1.0f) : 0.0f; // Code Modification - Single Screen Space AO: eMethod_GTSSDO
		// Code Modification - Screen AO Motion History: z = 1 follows moving objects through the velocity buffer and clips the
		// history to the neighbourhood of this frame; 0 keeps the camera-only reprojection.
		const float motionHistory = CRendererCVars::CV_r_ssdoGTMotionHistory != 0 ? 1.0f : 0.0f;
		pass.SetConstant(detailParamsName, Vec4(detailStrength, stillWeight, motionHistory, 0.0f), eHWSC_Pixel);
		// End of Code Modification - Screen AO Motion History
		// End of Code Modification - CTAO Stable History
		pass.Execute();

		// Keep the depth for the disocclusion test of the next frame
		GetDeviceObjectFactory().GetCoreCommandList().GetCopyInterface()->Copy(pLinearDepthTex->GetDevTexture(), m_pTexTemporalDepth->GetDevTexture());

		m_temporalIndex = dstIndex;
		m_temporalLastFrameID = frameID;
		++m_temporalFrame;
	}
}

// Brute force reference: cosine distributed rays marched through the depth buffer, averaged over many frames while the view is static.
// Only meaningful without temporal AA, as the projection jitter restarts the accumulation.
void CScreenSpaceObscuranceStage::ExecuteReference(const Vec4& screenSize, const Vec4& unprojectParams, const Vec4& projectParams, const Vec4& radiusParams, float farClipPlane, const Matrix44& viewProjMatrix)
{
	CShader* pShader = CShaderMan::s_shDeferredShading;
	CTexture* pTargetTex = m_graphicsPipelineResources.m_pTexSceneNormalsBent;

	const int width = int(screenSize.x);
	const int height = int(screenSize.y);

	if (!PrepareReferenceResources(width, height))
		return;

	// Restart the accumulation whenever something affecting the result changed
	const Vec4 settings(radiusParams.x, radiusParams.y, max(CRendererCVars::CV_r_ssdoRefThickness, 0.001f), 0.0f);
	if (memcmp(&viewProjMatrix, &m_refViewProjMatrix, sizeof(Matrix44)) != 0 || memcmp(&settings, &m_refSettings, sizeof(Vec4)) != 0)
	{
		m_refViewProjMatrix = viewProjMatrix;
		m_refSettings = settings;
		m_refFrameCount = 0;
	}

	static CCryNameR screenSizeName("CTAO_ScreenSize");
	static CCryNameR prepassParamsName("CTAO_PrepassParams");
	static CCryNameR unprojectParamsName("CTAO_UnprojectParams");
	static CCryNameR projectParamsName("CTAO_ProjectParams");
	static CCryNameR radiusParamsName("CTAO_RadiusParams");
	static CCryNameR refParamsName("SSDORef_Params");

	const int maxFrames = max(CRendererCVars::CV_r_ssdoRefFrames, 1);
	if (m_refFrameCount < maxFrames)
	{
		const int dstIndex = 1 - m_refAccumIndex;
		CTexture* pSrcTex = m_pTexRefAccum[m_refAccumIndex];
		CTexture* pDstTex = m_pTexRefAccum[dstIndex];
		auto& pass = m_passRefSampling[dstIndex];

		if (pass.IsDirty(m_pTexPackedData->GetTextureID(), pSrcTex->GetTextureID(), pDstTex->GetTextureID(), width, height))
		{
			static CCryNameTSCRC techRefSampling("SSDORef_Sampling");

			pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
			pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
			pass.SetTechnique(pShader, techRefSampling, 0);
			pass.SetRenderTarget(0, pDstTex);
			pass.SetState(GS_NODEPTHTEST);
			pass.SetRequirePerViewConstantBuffer(true);
			pass.SetTexture(0, m_graphicsPipelineResources.m_pTexSceneNormalsMap);
			pass.SetTexture(2, m_pTexPackedData);
			pass.SetTexture(4, pSrcTex);
			pass.SetSampler(1, EDefaultSamplerStates::PointBorder_Black);
		}

		// Every frame traces a different set of rays
		const uint32 frameSeed = uint32(m_refFrameCount + 1) * 2654435761u;
		const Vec4 prepassParams(farClipPlane, float(frameSeed & 0xFFFF), float(frameSeed >> 16), 0.0f);
		const float blendWeight = 1.0f / float(m_refFrameCount + 1);

		pass.BeginConstantUpdate();
		pass.SetConstant(screenSizeName, screenSize, eHWSC_Pixel);
		pass.SetConstant(prepassParamsName, prepassParams, eHWSC_Pixel);
		pass.SetConstant(unprojectParamsName, unprojectParams, eHWSC_Pixel);
		pass.SetConstant(projectParamsName, projectParams, eHWSC_Pixel);
		pass.SetConstant(radiusParamsName, radiusParams, eHWSC_Pixel);
		pass.SetConstant(refParamsName, Vec4(settings.z, blendWeight, 0.0f, 0.0f), eHWSC_Pixel);
		pass.Execute();

		m_refAccumIndex = dstIndex;
		++m_refFrameCount;
	}

	// Convert the running average to the encoding expected by tiled shading
	{
		auto& pass = m_passRefResolve[m_refAccumIndex];
		CTexture* pSrcTex = m_pTexRefAccum[m_refAccumIndex];

		if (pass.IsDirty(pSrcTex->GetTextureID(), pTargetTex->GetTextureID(), width, height))
		{
			static CCryNameTSCRC techRefResolve("SSDORef_Resolve");

			pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
			pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
			pass.SetTechnique(pShader, techRefResolve, 0);
			pass.SetRenderTarget(0, pTargetTex);
			pass.SetState(GS_NODEPTHTEST);
			pass.SetTexture(4, pSrcTex);
		}

		pass.BeginConstantUpdate();
		pass.Execute();
	}
}

// Code Modification - RTAO: Hands the view to the ray traced ambient occlusion of the SVO renderer, which overwrites the
// GT-SSDO result in the output where it has rays.
bool CScreenSpaceObscuranceStage::ExecuteRayTraced(bool bScreenAOValid)
{
	m_bRayTracedActive = true;
#if defined(FEATURE_SVO_GI)
	CSvoRenderer* pSvoRenderer = CSvoRenderer::GetInstance();
	if (!pSvoRenderer)
		return false;

	SRenderViewInfo viewInfo[CCamera::eEye_eCount];
	m_graphicsPipeline.GenerateViewInfo(viewInfo);

	CTexture* pLinearDepthTex = m_graphicsPipelineResources.m_pTexLinearDepth;

	CSvoRenderer::SRayTracedAOFrame frame;
	frame.pLinearDepth = pLinearDepthTex;
	frame.pNormals = m_graphicsPipelineResources.m_pTexSceneNormalsMap;
	frame.pDiffuse = m_graphicsPipelineResources.m_pTexSceneDiffuse;
	frame.pScreenAO = m_graphicsPipelineResources.m_pTexSceneNormalsBent;
	frame.viewProj = viewInfo[0].cameraProjMatrix.GetTransposed();
	frame.prevViewProj = viewInfo[0].prevCameraProjMatrix.GetTransposed();
	frame.cameraPos = viewInfo[0].cameraOrigin;
	frame.farClip = viewInfo[0].farClipPlane;
	frame.bScreenAOValid = bScreenAOValid;
	frame.frameId = RenderView()->GetFrameId();
	frame.radius = CRendererCVars::CV_r_RTAO_Radius; // Code Modification - Independent Screen AO: the renderer radius in every GI mode

	// The basis of CV_ScreenToWorldBasis, for the linear depth / far stored in the depth target.
	Vec4r vWBasisX, vWBasisY, vWBasisZ, vCamPos;
	CShadowUtils::ProjectScreenToWorldExpansionBasis(Matrix44(IDENTITY), *viewInfo[0].pCamera, RenderView()->m_vProjMatrixSubPixoffset,
	                                                 float(pLinearDepthTex->GetWidth()), float(pLinearDepthTex->GetHeight()),
	                                                 vWBasisX, vWBasisY, vWBasisZ, vCamPos, true);
	frame.screenToWorld.SetColumn(0, Vec3(float(vWBasisX.x), float(vWBasisX.y), float(vWBasisX.z)));
	frame.screenToWorld.SetColumn(1, Vec3(float(vWBasisY.x), float(vWBasisY.y), float(vWBasisY.z)));
	frame.screenToWorld.SetColumn(2, Vec3(float(vWBasisZ.x), float(vWBasisZ.y), float(vWBasisZ.z)));
	frame.screenToWorld.SetColumn(3, viewInfo[0].cameraOrigin);

	return pSvoRenderer->RenderRayTracedAO(frame);
#else
	return false;
#endif
}
// End of Code Modification - RTAO

void CScreenSpaceObscuranceStage::ExecuteDebugView(CTexture* pOutputTex)
{
	CTexture* pSrcTex = m_graphicsPipelineResources.m_pTexSceneNormalsBent;
	if (!CTexture::IsTextureExist(pSrcTex) || !CTexture::IsTextureExist(pOutputTex))
		return;

	if (m_passDebugView.IsDirty(pSrcTex->GetTextureID(), pOutputTex->GetTextureID(), pOutputTex->GetWidth(), pOutputTex->GetHeight()))
	{
		static CCryNameTSCRC techDebugView("SSDO_DebugView");

		m_passDebugView.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
		m_passDebugView.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
		m_passDebugView.SetTechnique(CShaderMan::s_shDeferredShading, techDebugView, 0);
		m_passDebugView.SetRenderTarget(0, pOutputTex);
		m_passDebugView.SetState(GS_NODEPTHTEST);
		m_passDebugView.SetRequirePerViewConstantBuffer(true);
		m_passDebugView.SetTexture(0, m_graphicsPipelineResources.m_pTexSceneNormalsMap);
		m_passDebugView.SetTexture(1, m_graphicsPipelineResources.m_pTexLinearDepth);
		m_passDebugView.SetTexture(5, pSrcTex);
	}

	static CCryNameR debugParamsName("SSDO_DebugParams");

	// x: mode, y: ambient amount, zw: source pixels per output pixel
	const Vec4 debugParams(
		float(CRendererCVars::CV_r_ssdoDebug),
		CRendererCVars::CV_r_ssdoAmountAmbient,
		float(pSrcTex->GetWidth()) / float(pOutputTex->GetWidth()),
		float(pSrcTex->GetHeight()) / float(pOutputTex->GetHeight()));

	m_passDebugView.BeginConstantUpdate();
	m_passDebugView.SetConstant(debugParamsName, debugParams, eHWSC_Pixel);
	m_passDebugView.Execute();
}
// End of Code Modification - GTDO
