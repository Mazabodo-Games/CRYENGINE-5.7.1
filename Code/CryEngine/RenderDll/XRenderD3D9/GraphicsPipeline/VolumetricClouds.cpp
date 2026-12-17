// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "VolumetricClouds.h"

//#include "DriverD3D.h"
#include "D3DPostProcess.h"
#include "GraphicsPipeline/VolumetricFog.h"
#include "GraphicsPipeline/Fog.h"
#include "Common/TypedConstantBuffer.h"
// Code Modification - SVOGI Dynamic Sky Environment: The reflected sky reads the inputs of the sky stage.
#include "Sky.h"
#include <Cry3DEngine/ITimeOfDay.h> // Code Modification - Independent Indirect Lighting
// End of Code Modification - SVOGI Dynamic Sky Environment

//////////////////////////////////////////////////////////////////////////
//#define ENABLE_DETAILED_PROFILING
//#define ENABLE_FULL_SIZE_FOG

//////////////////////////////////////////////////////////////////////////
struct VCCloudRenderContext
{
	CTexture* scaledTarget;
	CTexture* scaledZTarget;
	int32     cloudVolumeTexId;
	int32     cloudNoiseTexId;
	int32     edgeNoiseTexId;
	int32     fullscreenWidth;
	int32     fullscreenHeight;
	int32     screenWidth;
	int32     screenHeight;
	int32     screenDepth;
	bool      stereoReproj;
	bool      bRightEye;
	bool      bReprojectionFromLeftToRight;
	bool      bFog;
	bool      renderFogShadow;
	bool      bVolumetricFog;
	bool      bCloudVolTex;
	bool      bCloudBlocker;
	bool      bScreenSpaceCloudBlocker;
	bool      bFastPath;
	bool      bStereoMultiGPURendering;
};

namespace
{
const static int32 VCVerticalShadowTexSize = 8;
const static f32 VCMinSphereRadius = 100000.0f;
const static f32 VCMaxSphereRadius = 10000000.0f;
const static f32 VCDropletDensity = 1e9f; // 10^8 to 10^9 is typical droplets density in clouds.
const static f32 VCDropletRadius = 0.000015f;// 2 to 15 micro meter is typical droplet size in clouds.
const static f32 VCSigmaE = PI * VCDropletRadius * VCDropletRadius;
const static f32 VCScatterCoefficient = VCDropletDensity * VCSigmaE;
const static Vec3 VCBaseNoiseScale = Vec3(0.00003125f, 0.00003125f, 0.00003125f);
const static f32 VCMinRaymarchStepNum = 8.0f;
const static f32 VCEdgeNoiseScale = 19.876521f;
const static int32 VCFrameCountCycle = 1024;

struct SCloudShadowShaderParam
{
	Vec4 sunLightDirection;    // xyz: sun light direction, w: unused
	Vec4 cloudGenParams;       // x: cloud bottom altitude, y: cloud layer thickness, z: global cloudiness, w: extinction coefficient
	Vec4 tilingParams;         // xy: tiling shadow region size, zw: unused
	Vec4 texParams;            // xyz: shadow voxel size, w: unused
	Vec4 noiseParams;          // xyz: noise scale, w: unused
	Vec4 baseScaleParams;      // xyz: tiling size for base cloud density texture, w: unused
	Vec4 baseOffsetParams;     // xyz: tiling offset, w: unused
	Vec4 densityParams;        // x: global cloud density scale, y: density remap min, z: density remap max, w: additional noise intensity
	Vec4 edgeNoiseScaleParams; // xyz: edge noise scale, w: unused
	Vec4 edgeTurbulenceParams; // x: edge turbulence, y: edge threshold, z: enable edge erode, w: enable abs for edge noise

	Vec4 cloudShadowAnimParams; // PB_CloudShadowAnimParams

	// Cloud blockers
	Vec4 cloudBlockerPos[4];   // xyz: the center position of the cloud blocker, w: number of blockers
	Vec4 cloudBlockerParam[4]; // x: reciprocal of length between decay start and end, y: decay start, z: decay influence, w: one minus decay influence
};

// Code Modification - SVOGI Dynamic Sky Environment: Mirrors CBSvoSkyEnvironment in Clouds.cfx.
struct SSvoSkyEnvironmentShaderParam
{
	Vec4 partialMie;
	Vec4 partialRayleigh;
	Vec4 sunDirection;
	Vec4 phaseFunction;
	Vec4 nightColorBase;
	Vec4 nightColorDelta;
	Vec4 nightZenithShift;
	Vec4 moonDirectionSize;
	Vec4 moonTexGenRight;
	Vec4 moonTexGenUp;
	Vec4 moonColor;
	Vec4 moonInnerCorona;
	Vec4 moonOuterCorona;
	Vec4 starParams;
	Vec4 outputParams;     // x = face size, y = cloud samples, z = clouds on, w = cloud self shadow samples
	Vec4 fallbackSkyColor; // xyz = below the horizon, w = cloud brightness
	Vec4 faceParams;       // x = first face written by this dispatch (Code Modification - RT Reflections Sky Cube Sliced)
};
// End of Code Modification - SVOGI Dynamic Sky Environment

struct SReprojectionParam
{
	Vec4     screenSize;
	Vec4     reprojectionParams; // xy: factors for converting linear depth to non-linear depth, zw: unused
	Matrix44 reprojectionMatrix;
};

// this structure must exactly match VolumetricCloudsConstantBuffer in Clouds.cfx.
struct SVolumetricCloudsShaderParam
{
	Vec3     shadeColorFromSun; // PB_CloudShadingColorSun
	f32      waterLevel;        // PB_WaterLevel

	Vec3     cameraPos; // PF_CameraPos
	f32      nearClipDist;

	Vec3     cameraFrontVector;
	float    farClipDist;

	Vec3     sunLightDirection;
	f32      reciprocalFarClipDist;

	Vec4     cloudShadowAnimParams; // PB_CloudShadowAnimParams

	Vec4     screenSize;
	Vec4     frustumTL;
	Vec4     frustumTR;
	Vec4     frustumBL;

	Vec3     skylightRayleighInScatter;
	f32      skyLightingFactor;

	Vec3     atmosphericScattering;
	f32      sunIntensityForAtmospheric;

	f32      sunSingleScatter;
	f32      sunLowOrderScatter;
	f32      sunLowOrderScatterAnisotropy;
	f32      sunHighOrderScatter;

	Vec3     groundAlbedo;
	f32      groundLightingFactor;

	f32      scatterCoefficient;
	f32      extinction;
	f32      powderFactor;
	f32      shadingLOD;

	f32      altitude;
	f32      thickness;
	f32      cloudiness;
	f32      padding0;

	Vec3     vInvTiling;
	f32      radius;

	f32      multiScatterAttenuation;
	f32      multiScatterPreservation;
	f32      projRatio0;
	f32      projRatio1;

	Vec3     cloudNoiseScale;
	f32      frameCount;

	Vec3     invBaseTexTiling;
	f32      jitteredSamplingPosition;

	Vec3     cloudOffset;
	f32      padding1;

	f32      maxGlobalCloudDensity;
	f32      minRescaleCloudTexDensity;
	f32      maxRescaleCloudTexDensity;
	f32      additionalNoiseIntensity;

	Vec3     edgeTurbulenceNoiseScale;
	f32      padding2;

	f32      edgeTurbulence;
	f32      edgeThreshold;
	f32      edgeNoiseErode;
	f32      edgeNoiseAbs;

	f32      maxViewableDistance;
	f32      maxRayMarchDistance;
	f32      maxRayMarchStep;
	f32      horizonHeight;

	Vec4     cloudBlockerPos[4];
	Vec4     cloudBlockerParam[4];

	Matrix44 leftToRightReprojMatrix;

	// voluemtric fog shadow parameters
	Vec4 volFogShadowDarkening;
	Vec4 volFogShadowDarkeningSunAmb;

	// fog parameters
	Vec4 vfParams;      // PB_VolumetricFogParams
	Vec4 vfRampParams;  // PB_VolumetricFogRampParams
	Vec4 vfSunDir;      // PB_VolumetricFogSunDir
	Vec3 vfColGradBase; // PB_FogColGradColBase
	f32  padding3;
	Vec3 vfColGradDelta; // PB_FogColGradColDelta
	f32  padding4;
	Vec4 vfColGradParams; // PB_FogColGradParams
	Vec4 vfColGradRadial; // PB_FogColGradRadial

	// voxel-based volumetric fog parameters
	Vec4 vfSamplingParams;           // PB_VolumetricFogSamplingParams
	Vec4 vfDistributionParams;       // PB_VolumetricFogDistributionParams
	Vec4 vfScatteringParams;         // PB_VolumetricFogScatteringParams
	Vec4 vfScatteringBlendParams;    // PB_VolumetricFogScatteringBlendParams
	Vec4 vfScatteringColor;          // PB_VolumetricFogScatteringColor
	Vec4 vfScatteringSecondaryColor; // PB_VolumetricFogScatteringSecondaryColor
	Vec4 vfHeightDensityParams;      // PB_VolumetricFogHeightDensityParams
	Vec4 vfHeightDensityRampParams;  // PB_VolumetricFogHeightDensityRampParams
	Vec4 vfDistanceParams;           // PB_VolumetricFogDistanceParams
	Vec4 vfGlobalEnvProbeParams0;    // PB_VolumetricFogGlobalEnvProbe0
	Vec4 vfGlobalEnvProbeParams1;    // PB_VolumetricFogGlobalEnvProbe1
	Vec4 vfTimeParams;               // PB_time

	// upscale parameters
	Vec4 fullScreenSize;
	Vec4 cloudBlockerSSPos;
	Vec4 cloudBlockerSSParam;
};

int32 VCGetDownscaleRatio()
{
	return clamp_tpl<int32>(CRenderer::CV_r_VolumetricClouds, 1, 2); // half and quarter res are available.
}

int32 VCGetDownscaledResolution(int32 resolution, int32 downscaleRatio)
{
	for (int32 i = 0; i < downscaleRatio; ++i)
	{
		resolution = (resolution + 1) / 2;
	}
	return resolution;
}

// calculate Van der Corput sequence
f32 VCGetVdC(uint32 index)
{
	index = (index << 16u) | (index >> 16u);
	index = ((index & 0x55555555u) << 1u) | ((index & 0xAAAAAAAAu) >> 1u);
	index = ((index & 0x33333333u) << 2u) | ((index & 0xCCCCCCCCu) >> 2u);
	index = ((index & 0x0F0F0F0Fu) << 4u) | ((index & 0xF0F0F0F0u) >> 4u);
	index = ((index & 0x00FF00FFu) << 8u) | ((index & 0xFF00FF00u) >> 8u);
	return static_cast<f32>(index) / static_cast<f32>(0xFFFFFFFFu);
}

f32 VCGetCloudBlockerDecayDistance(f32 decayStart, f32 decayEnd)
{
	f32 decayDistance = (decayEnd - decayStart);
	decayDistance = (abs(decayDistance) < 1.0f) ? ((decayDistance < 0.0f) ? -1.0f : 1.0f) : decayDistance;
	return decayDistance;
}

int32 VCGetCloudShadowTexSize()
{
	int32 size = clamp_tpl<int32>(CRenderer::CV_r_VolumetricCloudsShadowResolution, 16, 512);
	size = size - (size % 16); // keep multiple of 16.
	return size;
}

int32 VCGetCloudRaymarchStepNum()
{
	int32 num = clamp_tpl<int32>(CRenderer::CV_r_VolumetricCloudsRaymarchStepNum, 16, 256);
	num = num - (num % 16); // keep multiple of 16.
	return num;
}

uint64 GetRTMask(const VCCloudRenderContext& context)
{
	uint64 rtMask = 0;
	rtMask |= context.bFog ? g_HWSR_MaskBit[HWSR_FOG] : 0;
	rtMask |= context.bVolumetricFog ? g_HWSR_MaskBit[HWSR_VOLUMETRIC_FOG] : 0;
	rtMask |= context.renderFogShadow ? g_HWSR_MaskBit[HWSR_SAMPLE0] : 0;
#if 0 // temporarily disabled until these features are implemented.
	rtMask |= context.bUseLightning ? g_HWSR_MaskBit[HWSR_SAMPLE1] : 0;
#endif
	rtMask |= context.bReprojectionFromLeftToRight ? g_HWSR_MaskBit[HWSR_SAMPLE1] : 0;
	rtMask |= context.bCloudVolTex ? g_HWSR_MaskBit[HWSR_SAMPLE3] : 0;
	rtMask |= context.bCloudBlocker ? g_HWSR_MaskBit[HWSR_SAMPLE4] : 0;
	rtMask |= context.bFastPath ? g_HWSR_MaskBit[HWSR_SAMPLE5] : 0;
	// Code Modification - Volumetric Clouds Skip Empty Erode: SAMPLE6 is referenced nowhere else in Clouds.cfx and no
	// Clouds pass sets it, so without the CVar every cloud permutation is the original one.
	rtMask |= (CRenderer::CV_r_VolumetricCloudsSkipEmptyErode != 0) ? g_HWSR_MaskBit[HWSR_SAMPLE6] : 0;
	// End of Code Modification - Volumetric Clouds Skip Empty Erode

	// TODO: remove after old graphics pipeline is removed.
	rtMask |= g_HWSR_MaskBit[HWSR_SAMPLE2]; // enables explicit constant buffer.

	return rtMask;
}

Matrix44 VCGetReprojectionMatrix(
  const Matrix44& matViewReprojTarget,
  const Matrix44& matProjReprojTarget,
  const Matrix44& matViewCurrent,
  const Matrix44& matProjCurrent)
{
	// Compute reprojection matrix with highest possible precision to minimize numeric diffusion
	Matrix44_tpl<f64> matReprojection64;

	Matrix44A matProj = matProjCurrent;
	if (gcpRendD3D->GetS3DRend().GetStereoMode() != EStereoMode::STEREO_MODE_DUAL_RENDERING)
	{
		// Ensure jittering is removed from projection matrix
		matProj.m20 = 0.0f;
		matProj.m21 = 0.0f;
	}

	Matrix44_tpl<f64> matViewInv, matProjInv;
	mathMatrixLookAtInverse(&matViewInv, &matViewCurrent);
	CRY_VERIFY(mathMatrixPerspectiveFovInverse(&matProjInv, &matProj));

	Matrix44_tpl<f64> matScaleBias1 = Matrix44_tpl<f64>(
	  0.5, 0, 0, 0,
	  0, -0.5, 0, 0,
	  0, 0, 1, 0,
	  0.5, 0.5, 0, 1);
	Matrix44_tpl<f64> matScaleBias2 = Matrix44_tpl<f64>(
	  2.0, 0, 0, 0,
	  0, -2.0, 0, 0,
	  0, 0, 1, 0,
	  -1.0, 1.0, 0, 1);

	matReprojection64 = matProjInv * matViewInv * Matrix44_tpl<f64>(matViewReprojTarget) * Matrix44_tpl<f64>(matProjReprojTarget);
	matReprojection64 = matScaleBias2 * matReprojection64 * matScaleBias1;

	Matrix44 result = matReprojection64;
	return result;
}
}

//////////////////////////////////////////////////////////////////////////

bool CVolumetricCloudsStage::IsRenderable()
{
	static ICVar* pClouds = gEnv->pConsole->GetCVar("e_Clouds");
	bool renderClouds = false;
	if (pClouds && (pClouds->GetIVal() != 0))
	{
		renderClouds = true;
	}

	return renderClouds && (CRenderer::CV_r_VolumetricClouds > 0);
}

Vec4 CVolumetricCloudsStage::GetVolumetricCloudShadowParams(const CCamera& camera, const Vec2& cloudOffset, const Vec2& vTiling)
{
	const int32 shadowTexSize = VCGetCloudShadowTexSize();
	const Vec2 texSize((f32)shadowTexSize, (f32)shadowTexSize);
	const Vec2 vInvTiling(1.0f / vTiling.x, 1.0f / vTiling.y);
	const Vec2 voxelLength(vTiling.x / texSize.x, vTiling.y / texSize.y);
	const Vec2 invVoxelLength(1.0f / voxelLength.x, 1.0f / voxelLength.y);

	// don't need to take care of stereo multi-GPU rendering here because of no effect for the result.
	const Vec3& camPos = camera.GetPosition();

	// shift world position along with camera movement, which is aligned to certain interval.
	Vec2 worldAlignmentOffset;
	worldAlignmentOffset.x = std::floor(camPos.x * invVoxelLength.x) * voxelLength.x;
	worldAlignmentOffset.y = std::floor(camPos.y * invVoxelLength.y) * voxelLength.y;

	// offset wind movement to align the position to certain interval.
	f32 intpart;
	worldAlignmentOffset.x -= std::modf(cloudOffset.x * invVoxelLength.x, &intpart) * voxelLength.x;
	worldAlignmentOffset.y -= std::modf(cloudOffset.y * invVoxelLength.y, &intpart) * voxelLength.y;

	return Vec4(worldAlignmentOffset.x, worldAlignmentOffset.y, vInvTiling.x, vInvTiling.y);
}

CVolumetricCloudsStage::CVolumetricCloudsStage(CGraphicsPipeline& graphicsPipeline)
	: CGraphicsPipelineStage(graphicsPipeline)
	, m_passGenerateCloudShadow(&graphicsPipeline)
	, m_cleared(MaxFrameNum)
	, m_tick(-1)
{
	for (int32 e = 0; e < MaxEyeNum; ++e)
	{
		m_nUpdateFrameID[e] = -1;

		for (int32 i = 0; i < MaxFrameNum; ++i)
		{
			m_viewMatrix[e][i].SetIdentity();
			m_projMatrix[e][i].SetIdentity();
		}

		for (int32 i = 0; i < 2; ++i)
		{
			m_pDownscaledMaxTex[e][i] = nullptr;
			m_pDownscaledMinTex[e][i] = nullptr;
		}
		m_pScaledPrevDepthTex[e] = nullptr;
	}

	for (auto& pass : m_passComputeDensityAndShadow)
		pass.SetGraphicsPipeline(&graphicsPipeline);
	for (auto& pass : m_passRenderClouds)
		pass.SetGraphicsPipeline(&graphicsPipeline);

	for (auto& pass0 : m_passTemporalReprojectionDepthMax)
	{
		for (auto& pass1 : pass0)
		{
			pass1.SetGraphicsPipeline(&graphicsPipeline);
		}
	}
	for (auto& pass0 : m_passTemporalReprojectionDepthMin)
	{
		for (auto& pass1 : pass0)
		{
			pass1.SetGraphicsPipeline(&graphicsPipeline);
		}
	}
	// Code Modification - Volumetric Clouds Merged Reprojection: Same pipeline binding as the two passes it replaces.
	for (auto& pass0 : m_passTemporalReprojectionMerged)
	{
		for (auto& pass1 : pass0)
		{
			pass1.SetGraphicsPipeline(&graphicsPipeline);
		}
	}
	// End of Code Modification - Volumetric Clouds Merged Reprojection
	for (auto& pass0 : m_passUpscale)
	{
		for (auto& pass1 : pass0)
		{
			pass1.SetGraphicsPipeline(&graphicsPipeline);
		}
	}

	m_pCloudDepthTex = nullptr;
	m_pDownscaledMaxTempTex = nullptr;
	m_pDownscaledMinTempTex = nullptr;
	m_pDownscaledLeftEyeTex = nullptr;
	m_pCloudDensityTex = nullptr;
	m_pCloudShadowTex = nullptr;

	m_blockerPosArray.Reserve(CRenderView::MaxCloudBlockerWorldSpaceNum);
	m_blockerParamArray.Reserve(CRenderView::MaxCloudBlockerWorldSpaceNum);
	m_blockerSSPosArray.Reserve(CRenderView::MaxCloudBlockerScreenSpaceNum);
	m_blockerSSParamArray.Reserve(CRenderView::MaxCloudBlockerScreenSpaceNum);
}

CVolumetricCloudsStage::~CVolumetricCloudsStage()
{
}

void CVolumetricCloudsStage::Init()
{
	std::string name = "$VolCloudShadows" + m_graphicsPipeline.GetUniqueIdentifierName();
	m_pTexVolCloudShadow = CTexture::GetOrCreateTextureObject(name.c_str(), 0, 0, 0, eTT_3D, FT_NOMIPS | FT_USAGE_UNORDERED_ACCESS, eTF_Unknown);

	m_pCloudMiePhaseFuncTex = CTexture::ForNamePtr("%ENGINE%/EngineAssets/Shading/cloud_mie_phase_function.dds", FT_DONT_STREAM | FT_NOMIPS, eTF_Unknown);
	m_pNoiseTex = CTexture::ForNamePtr("%ENGINE%/EngineAssets/Textures/noise3d.dds", FT_DONT_STREAM | FT_NOMIPS, eTF_Unknown);

	const char* tname[MaxEyeNum][2] =
	{
		{
			"$VolCloudScaledMax0",
			"$VolCloudScaledMax1",
		},
		{
			"$VolCloudScaledMax0_R",
			"$VolCloudScaledMax1_R",
		},
	};
	const char* tnameMin[MaxEyeNum][2] =
	{
		{
			"$VolCloudScaledMin0",
			"$VolCloudScaledMin1",
		},
		{
			"$VolCloudScaledMin0_R",
			"$VolCloudScaledMin1_R",
		},
	};
	const char* tnamePrevDepth[MaxEyeNum] =
	{
		"$VolCloudPrevDepthScaled",
		"$VolCloudPrevDepthScaled_R",
	};

	const uint32 rtFlags = FT_NOMIPS | FT_USAGE_UNORDERED_ACCESS | FT_USAGE_RENDERTARGET;

	// Code Modification - Volumetric Cloud Reflection Resources: Main and reflected views resize independently and must retain separate temporal histories and UAVs.
	const auto createCloudTarget = [this](const char* baseName, ETEX_Type type, uint32 flags)
	{
		const std::string name = baseName + m_graphicsPipeline.GetUniqueIdentifierName();
		return CTexture::GetOrCreateTextureObject(name.c_str(), 0, 0, 0, type, flags, eTF_Unknown);
	};

	for (int e = 0; e < MaxEyeNum; ++e)
	{
		for (int i = 0; i < 2; ++i)
		{
			CRY_ASSERT(m_pDownscaledMaxTex[e][i] == nullptr);
			m_pDownscaledMaxTex[e][i] = createCloudTarget(tname[e][i], eTT_2D, rtFlags);

			CRY_ASSERT(m_pDownscaledMinTex[e][i] == nullptr);
			m_pDownscaledMinTex[e][i] = createCloudTarget(tnameMin[e][i], eTT_2D, rtFlags);
		}

		CRY_ASSERT(m_pScaledPrevDepthTex[e] == nullptr);
		m_pScaledPrevDepthTex[e] = createCloudTarget(tnamePrevDepth[e], eTT_2D, m_graphicsPipelineResources.m_pTexLinearDepthScaled[0]->GetFlags());
	}

	CRY_ASSERT(m_pCloudDepthTex == nullptr);
	m_pCloudDepthTex = createCloudTarget("$VolCloudDepthScaled", eTT_2D, rtFlags);

	CRY_ASSERT(m_pDownscaledMaxTempTex == nullptr);
	m_pDownscaledMaxTempTex = createCloudTarget("$VolCloudMaxTmp", eTT_2D, rtFlags);

	CRY_ASSERT(m_pDownscaledMinTempTex == nullptr);
	m_pDownscaledMinTempTex = createCloudTarget("$VolCloudMinTmp", eTT_2D, rtFlags);

	CRY_ASSERT(m_pDownscaledLeftEyeTex == nullptr);
	m_pDownscaledLeftEyeTex = createCloudTarget("$VolCloudLeftEye", eTT_2D, rtFlags);

	CRY_ASSERT(m_pCloudDensityTex == nullptr);
	m_pCloudDensityTex = createCloudTarget("$VolCloudDensityTmp", eTT_3D, rtFlags);

	CRY_ASSERT(m_pCloudShadowTex == nullptr);
	m_pCloudShadowTex = createCloudTarget("$VolCloudShadowTmp", eTT_3D, rtFlags);

	// End of Code Modification - Volumetric Cloud Reflection Resources

	CRY_ASSERT(m_pCloudShadowConstantBuffer.get() == nullptr);
	m_pCloudShadowConstantBuffer = gcpRendD3D->m_DevBufMan.CreateConstantBuffer(sizeof(SCloudShadowShaderParam));

	CRY_ASSERT(m_pRenderCloudConstantBuffer.get() == nullptr);
	m_pRenderCloudConstantBuffer = gcpRendD3D->m_DevBufMan.CreateConstantBuffer(sizeof(SVolumetricCloudsShaderParam));

	CRY_ASSERT(m_pReprojectionConstantBuffer.get() == nullptr);
	m_pReprojectionConstantBuffer = gcpRendD3D->m_DevBufMan.CreateConstantBuffer(sizeof(SReprojectionParam));
}

void CVolumetricCloudsStage::Update()
{
	CD3D9Renderer* const __restrict rd = gcpRendD3D;
	const bool bVolumetricClouds = rd->m_bVolumetricCloudsEnabled;
	if (!bVolumetricClouds)
		return;

	const int32 screenWidth  = m_graphicsPipeline.GetRenderResolution().x;
	const int32 screenHeight = m_graphicsPipeline.GetRenderResolution().y;
	const bool bStereo = rd->IsStereoEnabled();
	const bool stereoReproj = bStereo && CRenderer::CV_r_VolumetricCloudsStereoReprojection != 0;

	// TODO: move this texture to view-dependent structure if volumetric clouds is rendered in multiple view ports such as split screens.
	if (m_pTexVolCloudShadow)
	{
		const int shadowTexSize = VCGetCloudShadowTexSize();
		const int w = shadowTexSize;
		const int h = shadowTexSize;
		const int d = VCVerticalShadowTexSize;
		const ETEX_Format shadowTexFormat = eTF_R11G11B10F;
		const int nRTFlags = FT_NOMIPS | FT_USAGE_UNORDERED_ACCESS;

		const int width  = m_pTexVolCloudShadow->GetWidth();
		const int height = m_pTexVolCloudShadow->GetHeight();
		const bool exist = CTexture::IsTextureExist(m_pTexVolCloudShadow);

		if (w != width || h != height || !exist)
		{
			m_pTexVolCloudShadow->Create3DTexture(w, h, d, 1, nRTFlags, nullptr, shadowTexFormat);
			if (m_pTexVolCloudShadow->GetFlags() & FT_FAILED)
			{
				CryFatalError("Couldn't allocate texture.");
			}
		}
	}

	const int32 scale = VCGetDownscaleRatio();
	const int32 scaledWidth = VCGetDownscaledResolution(screenWidth, scale);
	const int32 scaledHeight = VCGetDownscaledResolution(screenHeight, scale);
	const int32 depth = VCGetCloudRaymarchStepNum();
	const uint32 rtFlags = FT_NOMIPS | FT_USAGE_UNORDERED_ACCESS | FT_USAGE_RENDERTARGET;

	bool bReset = false;

	const auto createTexture2D = [=](CTexture* pTex, ETEX_Format texFormat, uint32 flags, bool cond) -> bool
	{
		if (pTex != nullptr
		    && (scaledWidth != pTex->GetWidth()
		        || scaledHeight != pTex->GetHeight()
		        || !CTexture::IsTextureExist(pTex))
		    && cond)
		{
			pTex->Create2DTexture(scaledWidth, scaledHeight, 1, flags, nullptr, texFormat);
			if (pTex->GetFlags() & FT_FAILED)
			{
				CryFatalError("Couldn't allocate texture.");
			}

			return true;
		}
		return false;
	};

	for (int e = 0; e < MaxEyeNum; ++e)
	{
		auto condStereo = e == 0 || (e == 1 && bStereo);

		for (int i = 0; i < 2; ++i)
		{
			bReset |= createTexture2D(m_pDownscaledMaxTex[e][i], eTF_R16G16B16A16F, rtFlags, condStereo);
			bReset |= createTexture2D(m_pDownscaledMinTex[e][i], eTF_R16G16B16A16F, rtFlags, condStereo);
		}

		bReset |= createTexture2D(m_pScaledPrevDepthTex[e], m_graphicsPipelineResources.m_pTexLinearDepthScaled[0]->GetDstFormat(), m_graphicsPipelineResources.m_pTexLinearDepthScaled[0]->GetFlags(), condStereo);
	}

	createTexture2D(m_pCloudDepthTex, eTF_R32F, rtFlags, true);

	createTexture2D(m_pDownscaledMaxTempTex, eTF_R16G16B16A16F, rtFlags, true);

	createTexture2D(m_pDownscaledMinTempTex, eTF_R16G16B16A16F, rtFlags, true);

	if (stereoReproj)
	{
		createTexture2D(m_pDownscaledLeftEyeTex, eTF_R16G16B16A16F, rtFlags, true);
	}
	else
	{
		if (m_pDownscaledLeftEyeTex != nullptr
		    && CTexture::IsTextureExist(m_pDownscaledLeftEyeTex))
		{
			m_pDownscaledLeftEyeTex->ReleaseDeviceTexture(false);
		}
	}

	auto createTexture3D = [=](CTexture* pTex, ETEX_Format texFormat)
	{
		if (pTex != nullptr
		    && (scaledWidth != pTex->GetWidth()
		        || scaledHeight != pTex->GetHeight()
		        || depth != pTex->GetDepth()
		        || !CTexture::IsTextureExist(pTex)))
		{
			pTex->Create3DTexture(scaledWidth, scaledHeight, depth, 1, rtFlags, nullptr, texFormat);
			if (pTex->GetFlags() & FT_FAILED)
			{
				CryFatalError("Couldn't allocate texture.");
			}
		}
	};

	if (CRenderer::CV_r_VolumetricCloudsPipeline != 0)
	{
		createTexture3D(m_pCloudDensityTex, eTF_R16F);

		createTexture3D(m_pCloudShadowTex, eTF_R11G11B10F);
	}
	else
	{
		if (m_pCloudDensityTex != nullptr
		    && CTexture::IsTextureExist(m_pCloudDensityTex))
		{
			m_pCloudDensityTex->ReleaseDeviceTexture(false);
		}

		if (m_pCloudShadowTex != nullptr
		    && CTexture::IsTextureExist(m_pCloudShadowTex))
		{
			m_pCloudShadowTex->ReleaseDeviceTexture(false);
		}
	}

	if (bReset)
	{
		m_cleared = MaxFrameNum;
	}
}

void CVolumetricCloudsStage::ExecuteShadowGen()
{
	FUNCTION_PROFILER_RENDERER();

	const int64 nCurrentFrameID = RenderView()->GetFrameId();
	const int32 currEye = static_cast<int32>(RenderView()->GetCurrentEye());
	const bool bLeftEye = (nCurrentFrameID != m_nUpdateFrameID[currEye]) && (currEye == CCamera::eEye_Left);
	const bool bRightEye = (nCurrentFrameID != m_nUpdateFrameID[currEye]) && (currEye == CCamera::eEye_Right);

	if (!AreTexturesValid())
		return;

	if (bLeftEye)
	{
		++m_tick;

		GenerateCloudBlockerList();
		GenerateCloudBlockerSSList();
	}

	// update previous view-projection matrix
	if (bLeftEye || bRightEye)
	{
		SRenderViewInfo viewInfos[2];
		const size_t viewInfoCount = m_graphicsPipeline.GenerateViewInfo(viewInfos);

		const int32 currentFrameIndex = GetCurrentFrameIndex();

		CRY_ASSERT(viewInfoCount == 1 || viewInfoCount == 2);
		const bool bStereoMultiGPURendering = (viewInfoCount == 2);

		if (bStereoMultiGPURendering)
		{
			m_viewMatrix[CCamera::eEye_Left][currentFrameIndex] = viewInfos[CCamera::eEye_Left].viewMatrix;
			m_projMatrix[CCamera::eEye_Left][currentFrameIndex] = viewInfos[CCamera::eEye_Left].projMatrix;
			m_viewMatrix[CCamera::eEye_Right][currentFrameIndex] = viewInfos[CCamera::eEye_Right].viewMatrix;
			m_projMatrix[CCamera::eEye_Right][currentFrameIndex] = viewInfos[CCamera::eEye_Right].projMatrix;
		}
		else
		{
			m_viewMatrix[currEye][currentFrameIndex] = viewInfos[0].viewMatrix;
			m_projMatrix[currEye][currentFrameIndex] = viewInfos[0].projMatrix;
		}
	}

	// Only generate once per frame.
	if (bLeftEye)
	{
		ExecuteVolumetricCloudShadowGen();
	}

	m_nUpdateFrameID[currEye] = nCurrentFrameID;
}

// Code Modification - RT Reflections Sky Cube Skip Unchanged: Everything SvoSkyEnvironmentCS reads, laid out for a
// byte compare. The constant blocks are copied whole; only fields the compute shader never reads and that change every
// frame on their own (camera rotation, projection, frame counter, time, fog jitter) are cleared, so a static sky keeps
// the same key. Each texture contributes its ID, device texture and loaded mip, so a reload, recreation or streamed mip
// that changes its content under the same ID also changes the key.
struct SSvoSkyEnvironmentInputTexture
{
	uint64 deviceTexture;
	int32  id;
	int32  loadedMip;
};

struct SSvoSkyEnvironmentInputKey
{
	SSvoSkyEnvironmentShaderParam  sky;
	SVolumetricCloudsShaderParam   clouds;
	uint64                         rtMask;
	int32                          faceSize;
	int32                          skyDomeTextureTimeStamp;
	SSvoSkyEnvironmentInputTexture textures[9];
};

static SSvoSkyEnvironmentInputTexture GetSvoSkyEnvironmentInputTexture(const CTexture* pTexture)
{
	SSvoSkyEnvironmentInputTexture input;
	input.deviceTexture = pTexture ? (uint64)(uintptr_t)pTexture->GetDevTexture() : 0;
	input.id = pTexture ? pTexture->GetID() : -1;
	input.loadedMip = pTexture ? (int32)pTexture->StreamGetLoadedMip() : -1;
	return input;
}
// End of Code Modification - RT Reflections Sky Cube Skip Unchanged

// Code Modification - SVOGI Dynamic Sky Environment: Evaluate the procedural sky and the live cloud density into a small
// cube.
//
// How it works: every frame, between the SVOGI update and the specular trace (StandardGraphicsPipeline), one compute
// dispatch writes the six faces of a 64 or 128 texel cube (e_svoTI_ReflectSkyCloudsQuality). For each texel it takes
// the direction, evaluates the sky from the same Mie/Rayleigh tables, moon and stars the visible sky pass uses
// (CSkyStage::GetSvoSkyEnvironmentData), then marches 12 or 24 steps through the cloud layer with the same density
// function as the visible clouds. Below the horizon it blends to the level probe. The SVOGI specular cone trace and the
// triangle reflections read this cube where their rays find nothing (CSvoRenderer::BindSkyEnvironment, slot 6), so the
// reflected sky moves with time of day and wind. Cost: one small dispatch per frame; nothing runs in modes 0 and 1 or
// with e_svoTI_ReflectSkyClouds 0. Only integration modes 2 and 3 read it, so nothing runs in modes 0 and 1, and switching it off releases
// everything the feature owns.
void CVolumetricCloudsStage::ExecuteSvoSkyEnvironment(CSkyStage* pSkyStage, CTexture* pFallbackEnvironment, bool probeGISky)
{
	static ICVar* s_pEnable = gEnv->pConsole->GetCVar("e_svoTI_ReflectSkyClouds");
	static ICVar* s_pQuality = gEnv->pConsole->GetCVar("e_svoTI_ReflectSkyCloudsQuality");
	static ICVar* s_pBrightness = gEnv->pConsole->GetCVar("e_svoTI_ReflectSkyCloudsBrightness");
	// Code Modification - SVOGI Sky Environment Cadence
	static ICVar* s_pUpdateInterval = gEnv->pConsole->GetCVar("e_svoTI_ReflectSkyCloudsUpdateInterval");
	// End of Code Modification - SVOGI Sky Environment Cadence
	static ICVar* s_pMode = gEnv->pConsole->GetCVar("e_svoTI_IntegrationMode");
	static ICVar* s_pReflections = gEnv->pConsole->GetCVar("e_svoTI_ReflectionMethod"); // Code Modification - Independent Indirect Lighting
	static ICVar* s_pActive = gEnv->pConsole->GetCVar("e_svoTI_Active");
	static ICVar* s_pApply = gEnv->pConsole->GetCVar("e_svoTI_Apply");

	// Code Modification - Independent Indirect Lighting: Generate the live sky only for methods that sample it.
	const int integrationMode = s_pMode ? s_pMode->GetIVal() : 0;
	const int reflectionOverride = s_pReflections ? s_pReflections->GetIVal() : -1;
	const auto method = ITimeOfDay::ResolveReflectionMethod(reflectionOverride, integrationMode);
	const bool skyConsumer = method == ITimeOfDay::EReflectionMethod::RayTracing
		|| method == ITimeOfDay::EReflectionMethod::Voxel;
	// Code Modification - RT Hit Environment: The second-hit fallback also needs a sky when reflected clouds are off.
	static const ICVar* pHitEnvironment = gEnv->pConsole->GetCVar("r_RT_Reflections_HitEnvironmentFallback");
	const bool reflectClouds = s_pEnable && s_pEnable->GetIVal() != 0;
	const bool useHitSky = method == ITimeOfDay::EReflectionMethod::RayTracing && pHitEnvironment && pHitEnvironment->GetIVal() != 0;
	// Code Modification - Probe GI Live Sky: Diffuse sky demand is independent of the reflection method.
	// Code Modification - Live Sky Global Probe: The probe sky also needs the cube.
	static ICVar* s_pLiveProbe = gEnv->pConsole->GetCVar("e_svoTI_LiveSkyGlobalProbe");
	const bool liveSkyProbe = s_pLiveProbe && s_pLiveProbe->GetIVal() != 0;
	const bool bEnabled = ((reflectClouds && skyConsumer) || useHitSky || probeGISky || liveSkyProbe)
	// End of Code Modification - Live Sky Global Probe
	                      && s_pActive && s_pActive->GetIVal() != 0
	                      && s_pApply && s_pApply->GetIVal() != 0;
	// End of Code Modification - RT Hit Environment
	// End of Code Modification - Independent Indirect Lighting
	// Code Modification - SVOGI Dynamic Sky Environment Release: Passes keep the cube in their resource sets until they
	// are rebuilt, which happens on their next execution. Freeing it right away left them pointing at a released
	// texture; a few frames later every one of them has been rebound to the probe.
	// Code Modification - SVOGI Sky Environment Cadence: Refresh on re-enable even during the release grace period.
	if (!bEnabled)
	{
		m_svoSkyEnvironmentUpdatedFrame = -1;
		// Code Modification - RT Reflections Sky Cube Skip Unchanged: Re-enabling always writes the cube again.
		m_svoSkyEnvironmentInputKey.clear();
		// End of Code Modification - RT Reflections Sky Cube Skip Unchanged
	}
	// End of Code Modification - SVOGI Sky Environment Cadence
	if (!bEnabled && m_pSvoSkyEnvironmentTexture && ++m_svoSkyEnvironmentDisabledFrames < 8)
		return;
	m_svoSkyEnvironmentDisabledFrames = 0;
	// End of Code Modification - SVOGI Dynamic Sky Environment Release
	if (!bEnabled)
	{
		if (m_pSvoSkyEnvironmentTexture)
		{
			m_pSvoSkyEnvironmentTexture = nullptr;
			m_pSvoSkyEnvironmentConstantBuffer = nullptr;
			m_svoSkyEnvironmentQuality = -1;
		}
		m_pPassSvoSkyEnvironment.reset();
		return;
	}

	// Recursive views (planar reflections) render their own sky; they keep the original environment.
	if (!pSkyStage || !RenderView() || RenderView()->IsRecursive())
		return;

	SSvoSkyEnvironmentData skyData;
	if (!pSkyStage->GetSvoSkyEnvironmentData(skyData))
		return;

	const int32 quality = clamp_tpl(s_pQuality ? s_pQuality->GetIVal() : 2, 0, 2);
	const float cloudBrightness = max(s_pBrightness ? s_pBrightness->GetFVal() : 0.5f, 0.0f);
	const int32 faceSize = quality == 0 ? 64 : 128;
	const int32 cloudSampleCount = quality == 0 ? 12 : 24;
	const int32 sunShadowSampleCount = quality == 2 ? 4 : 0;

	if (!m_pSvoSkyEnvironmentTexture || m_svoSkyEnvironmentQuality != quality || !CTexture::IsTextureExist(m_pSvoSkyEnvironmentTexture))
	{
		if (m_pSvoSkyEnvironmentTexture && CTexture::IsTextureExist(m_pSvoSkyEnvironmentTexture))
			m_pSvoSkyEnvironmentTexture->ReleaseDeviceTexture(false);
		m_pSvoSkyEnvironmentTexture = CTexture::GetOrCreateTextureCube("$SvoDynamicSkyEnvironment", faceSize, 1,
		                                                               FT_DONT_STREAM | FT_NOMIPS | FT_USAGE_UNORDERED_ACCESS, eTF_R16G16B16A16F);
		m_svoSkyEnvironmentQuality = quality;
		// Code Modification - SVOGI Sky Environment Cadence: A new texture has no rendered faces yet.
		m_svoSkyEnvironmentUpdatedFrame = -1;
		// End of Code Modification - SVOGI Sky Environment Cadence
		// Code Modification - RT Reflections Sky Cube Skip Unchanged: A new texture has no rendered faces yet.
		m_svoSkyEnvironmentInputKey.clear();
		// End of Code Modification - RT Reflections Sky Cube Skip Unchanged
	}
	if (!m_pSvoSkyEnvironmentTexture || !CTexture::IsTextureExist(m_pSvoSkyEnvironmentTexture))
		return;

	if (!m_pSvoSkyEnvironmentConstantBuffer)
		m_pSvoSkyEnvironmentConstantBuffer = gcpRendD3D->m_DevBufMan.CreateConstantBuffer(sizeof(SSvoSkyEnvironmentShaderParam));
	if (!m_pSvoSkyEnvironmentConstantBuffer)
		return;
	if (!m_pPassSvoSkyEnvironment)
		m_pPassSvoSkyEnvironment.reset(new CComputeRenderPass());

	// The cloud constants this frame; the visible cloud pass fills the same buffer again later with the same values.
	// Code Modification - RT Hit Environment: A sky-only request respects the reflected clouds toggle.
	const bool bCloudsEnabled = reflectClouds && gcpRendD3D->m_bVolumetricCloudsEnabled && AreTexturesValid();
	// Code Modification - SVOGI Sky Environment Cadence: Refresh all six faces together and reuse the previous cube in between.
	const int interval = clamp_tpl(s_pUpdateInterval ? s_pUpdateInterval->GetIVal() : 1, 1, 8);
	const int frame = RenderView()->GetFrameId();
	if (interval > 1 && m_svoSkyEnvironmentUpdatedFrame >= 0 && frame >= m_svoSkyEnvironmentUpdatedFrame
	    && frame - m_svoSkyEnvironmentUpdatedFrame < interval
	    && m_svoSkyEnvironmentBrightness == cloudBrightness && m_svoSkyEnvironmentClouds == bCloudsEnabled)
		return;
	// End of Code Modification - SVOGI Sky Environment Cadence
	VCCloudRenderContext cloudContext;
	ZeroStruct(cloudContext);
	// Code Modification - RT Reflections Sky Cube Skip Unchanged: Multi-GPU frames alternate between device copies of
	// the cube, so only a single GPU can keep the last one. 0 keeps the original path with no key work at all.
	static ICVar* s_pSkipUnchanged = gEnv->pConsole->GetCVar("r_RT_Reflections_SkyCubeSkipUnchanged");
	const bool bSkipUnchanged = s_pSkipUnchanged && s_pSkipUnchanged->GetIVal() != 0 && gcpRendD3D->GetActiveGPUCount() == 1;
	if (!bSkipUnchanged)
		m_svoSkyEnvironmentInputKey.clear();
	SSvoSkyEnvironmentInputKey inputKey;
	if (bSkipUnchanged)
		memset(&inputKey, 0, sizeof(inputKey)); // padding bytes take part in the compare
	if (bCloudsEnabled)
		GenerateCloudShaderParam(cloudContext, bSkipUnchanged ? &inputKey.clouds : nullptr);
	// End of Code Modification - RT Reflections Sky Cube Skip Unchanged

	CTexture* pCloudVolumeTexture = CRendererResources::s_ptexBlack;
	CTexture* pCloudNoiseTexture = m_pNoiseTex;
	CTexture* pCloudEdgeNoiseTexture = m_pNoiseTex;
	if (bCloudsEnabled)
	{
		if (cloudContext.cloudVolumeTexId > 0)
			if (CTexture* pTexture = CTexture::GetByID(cloudContext.cloudVolumeTexId)) pCloudVolumeTexture = pTexture;
		if (cloudContext.cloudNoiseTexId > 0)
			if (CTexture* pTexture = CTexture::GetByID(cloudContext.cloudNoiseTexId)) pCloudNoiseTexture = pTexture;
		if (cloudContext.edgeNoiseTexId > 0)
			if (CTexture* pTexture = CTexture::GetByID(cloudContext.edgeNoiseTexId)) pCloudEdgeNoiseTexture = pTexture;
	}

	CTexture* pFallbackCube = pFallbackEnvironment ? pFallbackEnvironment : CRendererResources::s_ptexBlackCM;
	const uint64 rtMask =
	  ((bCloudsEnabled && cloudContext.bCloudVolTex) ? g_HWSR_MaskBit[HWSR_SAMPLE3] : 0) |
	  ((bCloudsEnabled && cloudContext.bCloudBlocker) ? g_HWSR_MaskBit[HWSR_SAMPLE4] : 0);

	CComputeRenderPass& pass = *m_pPassSvoSkyEnvironment;
	// Code Modification - RT Reflections Sky Cube Skip Unchanged: A pass that changed its bindings, its shader or one of
	// its resources this frame always dispatches.
	const bool bPassDirty = pass.IsDirty(rtMask, faceSize, skyData.pMieTexture->GetID(), skyData.pRayleighTexture->GetID(),
	                 skyData.pMoonTexture->GetID(), pFallbackCube->GetID(), pCloudVolumeTexture->GetID(),
	                 pCloudNoiseTexture->GetID(), pCloudEdgeNoiseTexture->GetID(), m_pCloudMiePhaseFuncTex->GetID());
	if (bPassDirty)
	// End of Code Modification - RT Reflections Sky Cube Skip Unchanged
	{
		static CCryNameTSCRC techniqueName("SvoSkyEnvironment");
		pass.SetTechnique(CShaderMan::s_ShaderClouds, techniqueName, rtMask);
		pass.SetOutputUAV(3, m_pSvoSkyEnvironmentTexture);
		pass.SetTexture(0, skyData.pMieTexture);
		pass.SetTexture(1, skyData.pRayleighTexture);
		pass.SetTexture(2, skyData.pMoonTexture);
		pass.SetTexture(6, pCloudNoiseTexture);
		pass.SetTexture(7, pCloudEdgeNoiseTexture);
		pass.SetTexture(10, pFallbackCube);
		// Same normalised phase table as the visible clouds, or the reflected clouds come out several times too bright.
		pass.SetTexture(12, m_pCloudMiePhaseFuncTex);
		pass.SetTexture(15, pCloudVolumeTexture);
		pass.SetSampler(1, EDefaultSamplerStates::TrilinearWrap);
		pass.SetSampler(2, EDefaultSamplerStates::TrilinearClamp);
	}

	CTypedConstantBuffer<SSvoSkyEnvironmentShaderParam, 256> cb(m_pSvoSkyEnvironmentConstantBuffer);
	cb->partialMie = skyData.partialMie;
	cb->partialRayleigh = skyData.partialRayleigh;
	cb->sunDirection = skyData.sunDirection;
	cb->phaseFunction = skyData.phaseFunction;
	cb->nightColorBase = skyData.nightColorBase;
	cb->nightColorDelta = skyData.nightColorDelta;
	cb->nightZenithShift = skyData.nightZenithShift;
	cb->moonDirectionSize = skyData.moonDirectionSize;
	cb->moonTexGenRight = skyData.moonTexGenRight;
	cb->moonTexGenUp = skyData.moonTexGenUp;
	cb->moonColor = skyData.moonColor;
	cb->moonInnerCorona = skyData.moonInnerCorona;
	cb->moonOuterCorona = skyData.moonOuterCorona;
	cb->starParams = skyData.starParams;
	cb->outputParams = Vec4((float)faceSize, (float)cloudSampleCount, bCloudsEnabled ? 1.0f : 0.0f, (float)sunShadowSampleCount);
	cb->fallbackSkyColor = Vec4(skyData.nightColorBase.x, skyData.nightColorBase.y, skyData.nightColorBase.z, cloudBrightness);
	// Code Modification - RT Reflections Sky Cube Sliced: Two faces per frame once the cube is complete; a cube without
	// rendered faces (new texture, re-enabled, shader compiling) is written whole. 0 keeps the six face dispatch.
	static ICVar* s_pSliced = gEnv->pConsole->GetCVar("r_RT_Reflections_SkyCubeSliced");
	const bool bSliced = s_pSliced && s_pSliced->GetIVal() != 0 && m_svoSkyEnvironmentUpdatedFrame >= 0
		&& gcpRendD3D->GetActiveGPUCount() == 1; // multi-GPU frames alternate between device copies of the cube
	if (!bSliced)
		m_svoSkyEnvironmentSliceStableCount = 0;
	const int firstFace = bSliced ? 2 * (m_svoSkyEnvironmentNextSlice % 3) : 0;
	cb->faceParams = Vec4((float)firstFace, 0.0f, 0.0f, 0.0f);
	// End of Code Modification - RT Reflections Sky Cube Sliced

	// Code Modification - RT Reflections Sky Cube Skip Unchanged: Same inputs write the same texels, so the cube from the
	// last dispatch is already this frame's result. Any change, even one the eye cannot see, dispatches this frame.
	if (bSkipUnchanged)
	{
		inputKey.sky = *cb.operator->();
		inputKey.sky.starParams.y = 0.0f; // animation time; the shader reads only the star intensity (x)
		inputKey.sky.faceParams = Vec4(0.0f); // Code Modification - RT Reflections Sky Cube Sliced: which faces, not what they show
		if (bCloudsEnabled)
		{
			// Not read by SvoSkyEnvironmentCS (see Clouds.cfx); these follow the camera rotation, the projection, the
			// frame counter, the animation time or the fog jitter. Camera position, sun, wind offset and every cloud
			// shape and lighting parameter stay in the key.
			SVolumetricCloudsShaderParam& clouds = inputKey.clouds;
			clouds.nearClipDist = 0.0f;
			clouds.cameraFrontVector = Vec3(0.0f);
			clouds.farClipDist = 0.0f;
			clouds.reciprocalFarClipDist = 0.0f;
			clouds.cloudShadowAnimParams = Vec4(0.0f);
			clouds.screenSize = Vec4(0.0f);
			clouds.frustumTL = Vec4(0.0f);
			clouds.frustumTR = Vec4(0.0f);
			clouds.frustumBL = Vec4(0.0f);
			clouds.projRatio0 = 0.0f;
			clouds.projRatio1 = 0.0f;
			clouds.frameCount = 0.0f;
			clouds.jitteredSamplingPosition = 0.0f;
			clouds.padding1 = 0.0f; // Code Modification - Volumetric Clouds Interleaved Trace: per-frame trace pixel, unused by the sky cube
			clouds.leftToRightReprojMatrix.SetIdentity();
			clouds.volFogShadowDarkening = Vec4(0.0f);
			clouds.volFogShadowDarkeningSunAmb = Vec4(0.0f);
			clouds.vfParams = Vec4(0.0f);
			clouds.vfRampParams = Vec4(0.0f);
			clouds.vfSunDir = Vec4(0.0f);
			clouds.vfColGradBase = Vec3(0.0f);
			clouds.vfColGradDelta = Vec3(0.0f);
			clouds.vfColGradParams = Vec4(0.0f);
			clouds.vfColGradRadial = Vec4(0.0f);
			clouds.vfSamplingParams = Vec4(0.0f);
			clouds.vfDistributionParams = Vec4(0.0f);
			clouds.vfScatteringParams = Vec4(0.0f);
			clouds.vfScatteringBlendParams = Vec4(0.0f);
			clouds.vfScatteringColor = Vec4(0.0f);
			clouds.vfScatteringSecondaryColor = Vec4(0.0f);
			clouds.vfHeightDensityParams = Vec4(0.0f);
			clouds.vfHeightDensityRampParams = Vec4(0.0f);
			clouds.vfDistanceParams = Vec4(0.0f);
			clouds.vfGlobalEnvProbeParams0 = Vec4(0.0f);
			clouds.vfGlobalEnvProbeParams1 = Vec4(0.0f);
			clouds.vfTimeParams = Vec4(0.0f);
			clouds.fullScreenSize = Vec4(0.0f);
			clouds.cloudBlockerSSPos = Vec4(0.0f);
			clouds.cloudBlockerSSParam = Vec4(0.0f);
		}
		inputKey.rtMask = rtMask;
		inputKey.faceSize = faceSize;
		inputKey.skyDomeTextureTimeStamp = skyData.skyDomeTextureTimeStamp;
		inputKey.textures[0] = GetSvoSkyEnvironmentInputTexture(skyData.pMieTexture);
		inputKey.textures[1] = GetSvoSkyEnvironmentInputTexture(skyData.pRayleighTexture);
		inputKey.textures[2] = GetSvoSkyEnvironmentInputTexture(skyData.pMoonTexture);
		inputKey.textures[3] = GetSvoSkyEnvironmentInputTexture(pFallbackCube);
		inputKey.textures[4] = GetSvoSkyEnvironmentInputTexture(pCloudVolumeTexture);
		inputKey.textures[5] = GetSvoSkyEnvironmentInputTexture(pCloudNoiseTexture);
		inputKey.textures[6] = GetSvoSkyEnvironmentInputTexture(pCloudEdgeNoiseTexture);
		inputKey.textures[7] = GetSvoSkyEnvironmentInputTexture(m_pCloudMiePhaseFuncTex);
		inputKey.textures[8] = GetSvoSkyEnvironmentInputTexture(m_pSvoSkyEnvironmentTexture);

		// Code Modification - RT Reflections Sky Cube Sliced: Sliced, every face must have been written with these inputs
		// (three dispatches in a row with the same key) before the cube can be kept.
		const bool bKeyUnchanged = m_svoSkyEnvironmentInputKey.size() == sizeof(inputKey)
		    && memcmp(m_svoSkyEnvironmentInputKey.data(), &inputKey, sizeof(inputKey)) == 0;
		if (bSliced)
			m_svoSkyEnvironmentSliceStableCount = bKeyUnchanged ? m_svoSkyEnvironmentSliceStableCount : 0;
		if (!bPassDirty && m_svoSkyEnvironmentUpdatedFrame >= 0 && bKeyUnchanged
		    && (!bSliced || m_svoSkyEnvironmentSliceStableCount >= 3))
		// End of Code Modification - RT Reflections Sky Cube Sliced
		{
			// Counts as this interval's update, so e_svoTI_ReflectSkyCloudsUpdateInterval keeps its original schedule.
			m_svoSkyEnvironmentUpdatedFrame = frame;
			return;
		}
	}
	// End of Code Modification - RT Reflections Sky Cube Skip Unchanged
	cb.CopyToDevice();

	// Code Modification - SVOGI Sky Environment Cloud Constants: The buffer gets device memory on its first upload, and
	// only the cloud passes upload it. With clouds never rendered (r_VolumetricClouds 0) binding it here crashed.
	// The shader does not march clouds in that case, so zeros are enough.
	if (!bCloudsEnabled && !m_pRenderCloudConstantBuffer->GetCode())
	{
		std::vector<uint8> zeros(CDeviceBufferManager::AlignBufferSizeForStreaming(sizeof(SVolumetricCloudsShaderParam)), 0);
		if (!m_pRenderCloudConstantBuffer->UpdateBuffer(zeros.data(), sizeof(SVolumetricCloudsShaderParam)))
			return;
	}
	// End of Code Modification - SVOGI Sky Environment Cloud Constants

	pass.SetInlineConstantBuffer(3, m_pRenderCloudConstantBuffer);
	pass.SetInlineConstantBuffer(4, m_pSvoSkyEnvironmentConstantBuffer);
	pass.SetDispatchSize((faceSize + 7) / 8, (faceSize + 7) / 8, bSliced ? 2 : 6); // Code Modification - RT Reflections Sky Cube Sliced
	// Code Modification - SVOGI Sky Environment Profiling: Measure the shared cube separately from the screen cloud pass.
	PROFILE_LABEL_SCOPE("TI_SKY_ENVIRONMENT");
	pass.PrepareResourcesForUse(GetDeviceObjectFactory().GetCoreCommandList());
	pass.Execute(GetDeviceObjectFactory().GetCoreCommandList(), EShaderStage_Compute);
	// Code Modification - SVOGI Sky Environment Cadence: Compilation may leave a dispatch pending for the next frame.
	if (!pass.IsDirty())
	{
		++m_svoSkyEnvironmentDispatchCount; // Code Modification - Live Sky Global Probe: new faces to filter
		m_svoSkyEnvironmentUpdatedFrame = frame;
		m_svoSkyEnvironmentBrightness = cloudBrightness;
		m_svoSkyEnvironmentClouds = bCloudsEnabled;
		// Code Modification - RT Reflections Sky Cube Sliced: The next dispatch writes the next pair of faces; a whole cube
		// counts as all three slices written with these inputs.
		if (bSliced)
		{
			m_svoSkyEnvironmentNextSlice = (m_svoSkyEnvironmentNextSlice + 1) % 3;
			++m_svoSkyEnvironmentSliceStableCount;
		}
		else
			m_svoSkyEnvironmentSliceStableCount = 3;
		// End of Code Modification - RT Reflections Sky Cube Sliced
		// Code Modification - RT Reflections Sky Cube Skip Unchanged: The cube now holds the result of these inputs.
		if (bSkipUnchanged)
			m_svoSkyEnvironmentInputKey.assign((const uint8*)&inputKey, (const uint8*)&inputKey + sizeof(inputKey));
		// End of Code Modification - RT Reflections Sky Cube Skip Unchanged
	}
	// Code Modification - RT Reflections Sky Cube Skip Unchanged: Nothing was written; the next frame must dispatch.
	else
		m_svoSkyEnvironmentInputKey.clear();
	// End of Code Modification - RT Reflections Sky Cube Skip Unchanged
	// End of Code Modification - SVOGI Sky Environment Cadence
}
// End of Code Modification - SVOGI Dynamic Sky Environment

// Code Modification - Live Sky Global Probe: Runs after the sky cube; refilters only when the sky cube was written since
// the last filter. With e_svoTI_LiveSkyGlobalProbe 0 it releases its passes and texture and does nothing else.
void CVolumetricCloudsStage::ExecuteSvoLiveSkyProbe()
{
	static ICVar* s_pLiveProbe = gEnv->pConsole->GetCVar("e_svoTI_LiveSkyGlobalProbe");
	CTexture* pSource = m_pSvoSkyEnvironmentTexture.get();
	const bool bEnabled = s_pLiveProbe && s_pLiveProbe->GetIVal() != 0 && pSource && CTexture::IsTextureExist(pSource)
		&& m_svoSkyEnvironmentUpdatedFrame >= 0 && RenderView() && !RenderView()->IsRecursive();
	if (!bEnabled)
	{
		if (!(s_pLiveProbe && s_pLiveProbe->GetIVal() != 0))
		{
			for (auto& pPass : m_pPassSvoLiveSkyProbe)
				pPass.reset();
			for (auto& pBuffer : m_pSvoLiveSkyProbeConstantBuffer)
				pBuffer = nullptr;
			m_pSvoLiveSkyProbeTexture = nullptr;
			m_svoLiveSkyProbeFilteredCount = -1;
		}
		return;
	}

	const int faceSize = pSource->GetWidth();
	if (!m_pSvoLiveSkyProbeTexture || !CTexture::IsTextureExist(m_pSvoLiveSkyProbeTexture) || m_pSvoLiveSkyProbeTexture->GetWidth() != faceSize)
	{
		if (m_pSvoLiveSkyProbeTexture && CTexture::IsTextureExist(m_pSvoLiveSkyProbeTexture))
			m_pSvoLiveSkyProbeTexture->ReleaseDeviceTexture(false);
		m_pSvoLiveSkyProbeTexture = CTexture::GetOrCreateTextureCube("$SvoLiveSkyGlobalProbe", faceSize, SvoLiveSkyProbeMips,
		                                                             FT_DONT_STREAM | FT_FORCE_MIPS | FT_USAGE_UNORDERED_ACCESS, eTF_R16G16B16A16F);
		m_svoLiveSkyProbeFilteredCount = -1;
		for (auto& pPass : m_pPassSvoLiveSkyProbe)
			pPass.reset();
	}
	if (!m_pSvoLiveSkyProbeTexture || !CTexture::IsTextureExist(m_pSvoLiveSkyProbeTexture)
	    || m_pSvoLiveSkyProbeTexture->GetNumMips() < SvoLiveSkyProbeMips)
		return;
	if (m_svoLiveSkyProbeFilteredCount == m_svoSkyEnvironmentDispatchCount)
		return;

	PROFILE_LABEL_SCOPE("TI_SKY_LIVE_PROBE");
	bool bAllExecuted = true;
	for (int mip = 0; mip < SvoLiveSkyProbeMips; ++mip)
	{
		if (!m_pPassSvoLiveSkyProbe[mip])
			m_pPassSvoLiveSkyProbe[mip].reset(new CComputeRenderPass());
		if (!m_pSvoLiveSkyProbeConstantBuffer[mip])
			m_pSvoLiveSkyProbeConstantBuffer[mip] = gcpRendD3D->m_DevBufMan.CreateConstantBuffer(sizeof(Vec4));
		if (!m_pSvoLiveSkyProbeConstantBuffer[mip])
			return;
		CComputeRenderPass& pass = *m_pPassSvoLiveSkyProbe[mip];
		if (pass.IsDirty(pSource->GetID(), m_pSvoLiveSkyProbeTexture->GetID()))
		{
			static CCryNameTSCRC techniqueName("SvoLiveSkyFilter");
			pass.SetTechnique(CShaderMan::s_ShaderClouds, techniqueName, 0);
			const SResourceView uav = SResourceView::UnorderedAccessView(DeviceFormats::ConvertFromTexFormat(eTF_R16G16B16A16F), 0, 6, mip);
			pass.SetOutputUAV(3, m_pSvoLiveSkyProbeTexture, m_pSvoLiveSkyProbeTexture->GetDevTexture()->GetOrCreateResourceViewHandle(uav));
			pass.SetTexture(16, pSource);
			pass.SetSampler(2, EDefaultSamplerStates::TrilinearClamp);
		}
		// Mip m serves roughness m / 6 (TILED_SHADING_SPECPROBE_MAXMIP); the cone follows the GGX lobe width (about the
		// squared roughness in radians), and never drops below two texels of this level.
		const int mipSize = max(faceSize >> mip, 1);
		const float roughness = float(mip) / float(SvoLiveSkyProbeMips - 1);
		const float texelAngle = 2.0f * gf_PI / (4.0f * float(mipSize));
		const float halfAngle = mip == 0 ? 0.0f : min(max(1.2f * roughness * roughness, 2.0f * texelAngle), 1.4f);
		const int taps = mip == 0 ? 0 : 32;
		CTypedConstantBuffer<Vec4, 256> cb(m_pSvoLiveSkyProbeConstantBuffer[mip]);
		cb->x = float(mipSize); cb->y = halfAngle; cb->z = float(taps); cb->w = 0.0f;
		cb.CopyToDevice();
		pass.SetInlineConstantBuffer(5, m_pSvoLiveSkyProbeConstantBuffer[mip]);
		pass.SetDispatchSize((mipSize + 7) / 8, (mipSize + 7) / 8, 6);
		pass.PrepareResourcesForUse(GetDeviceObjectFactory().GetCoreCommandList());
		pass.Execute(GetDeviceObjectFactory().GetCoreCommandList(), EShaderStage_Compute);
		bAllExecuted &= !pass.IsDirty();
	}
	// A shader still compiling leaves the mips unwritten; the probe stays on the captured cubemap until they are.
	if (bAllExecuted)
		m_svoLiveSkyProbeFilteredCount = m_svoSkyEnvironmentDispatchCount;
}
// End of Code Modification - Live Sky Global Probe

void CVolumetricCloudsStage::Execute(CTexture* pColorTargetOverride)
{
	FUNCTION_PROFILER_RENDERER();

	CD3D9Renderer* const __restrict rd = gcpRendD3D;

	if (!AreTexturesValid())
		return;

	// Code Modification - Planar Reflection Cloud Target: The dedicated recursive capture owns its final color texture while all raymarch intermediates remain pipeline-local.
	CTexture* pCompositeTarget = pColorTargetOverride ? pColorTargetOverride : m_graphicsPipelineResources.m_pTexHDRTarget;
	if (!pCompositeTarget)
		return;
	// End of Code Modification - Planar Reflection Cloud Target

	PROFILE_LABEL_SCOPE("VOLUMETRIC_CLOUDS");

	// Code Modification - Volumetric Clouds Interleaved Trace: Trace one pixel of each 2x2 quad only when last frame's
	// history matches this view. The first frame after enabling, a skipped frame, a texture reset (resolution change, which
	// also copies the trace into the history), a camera cut and the modes the shader does not cover trace every pixel.
	m_interleavedTraceCode = -1;
	if (CRenderer::CV_r_VolumetricCloudsInterleavedTrace != 0)
	{
		const int frameId = RenderView()->GetFrameId();
		const CCamera& camera = RenderView()->GetCamera(CCamera::eEye_Left);
		const Vec3 cameraPos = camera.GetPosition();
		const Vec3 cameraDir = camera.GetViewdir();
		const bool bHistoryContinues = m_interleavedTraceLastFrame >= 0 && m_interleavedTraceLastFrame + 1 == frameId
		                               && (cameraPos - m_interleavedTraceCameraPos).GetLengthSquared() < sqr(10.0f)
		                               && cameraDir.Dot(m_interleavedTraceCameraDir) > 0.7f;
		const bool bSupported = !rd->IsStereoEnabled() && rd->GetActiveGPUCount() == 1
		                        && CRenderer::CV_r_VolumetricCloudsPipeline == 0
		                        && !m_graphicsPipeline.GetVrProjectionManager()->IsMultiResEnabledStatic();
		if (bHistoryContinues && bSupported && m_cleared <= 0)
		{
			// Diagonal pairs first, so any two consecutive frames cover the quad evenly.
			static const int32 traceOrder[4] = { 0, 3, 1, 2 };
			m_interleavedTraceCode = traceOrder[m_tick & 3];
		}
		m_interleavedTraceLastFrame = frameId;
		m_interleavedTraceCameraPos = cameraPos;
		m_interleavedTraceCameraDir = cameraDir;
	}
	else
	{
		m_interleavedTraceLastFrame = -1;
	}
	// End of Code Modification - Volumetric Clouds Interleaved Trace

	VCCloudRenderContext context;
	GenerateCloudShaderParam(context);

	ExecuteComputeDensityAndShadow(context);
	ExecuteRenderClouds(context);

	{
		const int32 curEye = static_cast<int32>(RenderView()->GetCurrentEye());
		const int32 gpuCount = rd->GetActiveGPUCount();

#ifdef ENABLE_FULL_SIZE_FOG
		auto* pVolFogStage = m_graphicsPipeline.GetStage<CVolumetricFogStage>());
#endif

		CShader* pShader = CShaderMan::s_ShaderClouds;

		const int32 bufferIndex = GetBufferIndex(gpuCount, context.bStereoMultiGPURendering);

		CRY_ASSERT(curEye == 0 || curEye == 1);
		CTexture* prevMaxTex = bufferIndex ? m_pDownscaledMaxTex[curEye][0] : m_pDownscaledMaxTex[curEye][1];
		CTexture* currMaxTex = bufferIndex ? m_pDownscaledMaxTex[curEye][1] : m_pDownscaledMaxTex[curEye][0];
		CTexture* prevMinTex = bufferIndex ? m_pDownscaledMinTex[curEye][0] : m_pDownscaledMinTex[curEye][1];
		CTexture* currMinTex = bufferIndex ? m_pDownscaledMinTex[curEye][1] : m_pDownscaledMinTex[curEye][0];
		CTexture* prevScaledDepth = m_pScaledPrevDepthTex[curEye];

		CRY_ASSERT(prevScaledDepth->GetWidth() == context.scaledZTarget->GetWidth());
		CRY_ASSERT(prevScaledDepth->GetHeight() == context.scaledZTarget->GetHeight());

		const SResourceRegionMapping mapping =
		{
			{ 0, 0, 0, 0 },                                             // src position
			{ 0, 0, 0, 0 },                                             // dst position
			m_pDownscaledMinTempTex->GetDevTexture()->GetDimension(),   // dst size
			1, //D3D11_COPY_NO_OVERWRITE
		};

		if (m_cleared > 0)
		{
			GetDeviceObjectFactory().GetCoreCommandList().GetCopyInterface()->Copy(context.scaledTarget->GetDevTexture(), prevMaxTex->GetDevTexture(), mapping);
			GetDeviceObjectFactory().GetCoreCommandList().GetCopyInterface()->Copy(m_pDownscaledMinTempTex->GetDevTexture(), prevMinTex->GetDevTexture(), mapping);
			GetDeviceObjectFactory().GetCoreCommandList().GetCopyInterface()->Copy(context.scaledZTarget->GetDevTexture(), prevScaledDepth->GetDevTexture(), mapping);

			m_cleared -= 1;
		}

		// Code Modification - Volumetric Clouds Interleaved Trace: The reprojection reads only this frame's traced pixels.
		const uint64 interleavedReprojectionMask = (m_interleavedTraceCode >= 0) ? g_HWSR_MaskBit[HWSR_DEBUG0] : 0;
		// End of Code Modification - Volumetric Clouds Interleaved Trace

		// Code Modification - Volumetric Clouds Merged Reprojection: Both histories read the same depths, cloud depth and
		// reprojected position, so one draw with two targets replaces the two full-screen passes. Same inputs per target.
		if (CRenderer::CV_r_VolumetricCloudsMergeReprojection != 0)
		{
#ifdef ENABLE_DETAILED_PROFILING
			PROFILE_LABEL_SCOPE("REPROJECTION_CLOUDS_MERGED");
#endif

			auto& pass = m_passTemporalReprojectionMerged[curEye][bufferIndex];

			const bool bNewTemporalFilter = (CRenderer::CV_r_VolumetricCloudsTemporalReprojection != 0);

			uint64 rtMask = bNewTemporalFilter ? g_HWSR_MaskBit[HWSR_SAMPLE1] : 0;
			rtMask |= g_HWSR_MaskBit[HWSR_SAMPLE2]; // enables explicit constant buffer.
			rtMask |= interleavedReprojectionMask;

			if (pass.IsDirty(rtMask, bNewTemporalFilter, currMaxTex->GetID(), prevMaxTex->GetID(), currMinTex->GetID(), prevMinTex->GetID(), context.scaledTarget->GetID()))
			{
				static CCryNameTSCRC shaderName = "ReprojectCloudsMerged";
				pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_None);
				pass.SetTechnique(pShader, shaderName, rtMask);

				pass.SetRenderTarget(0, currMaxTex);
				pass.SetRenderTarget(1, currMinTex);

				pass.SetState(GS_NODEPTHTEST);

				pass.SetFlags(CPrimitiveRenderPass::ePassFlags_VrProjectionPass);

				// Slots 0-4 are the max-depth pass bindings; 5 and 6 are the min-depth pass's own color inputs.
				pass.SetTexture(0, context.scaledZTarget);
				pass.SetTexture(1, context.scaledTarget);
				pass.SetTexture(2, prevMaxTex);
				pass.SetTexture(3, m_pCloudDepthTex);
				pass.SetTexture(4, bNewTemporalFilter ? CRendererResources::s_ptexBlack : prevScaledDepth);
				pass.SetTexture(5, m_pDownscaledMinTempTex);
				pass.SetTexture(6, prevMinTex);

				pass.SetSampler(0, EDefaultSamplerStates::TrilinearClamp);

				pass.SetRequireWorldPos(true);
			}

			pass.SetInlineConstantBuffer(EConstantBufferShaderSlot(3), m_pReprojectionConstantBuffer.get());

			pass.Execute();
		}
		else
		{
		// End of Code Modification - Volumetric Clouds Merged Reprojection

		// apply temporal re-projection to clouds texture for max-depth.
		{
#ifdef ENABLE_DETAILED_PROFILING
			PROFILE_LABEL_SCOPE("REPROJECTION_CLOUDS_MAX_DEPTH");
#endif

			// each eyes and ticks are rendered with specific shader and shader resources.
			auto& pass = m_passTemporalReprojectionDepthMax[curEye][bufferIndex];

			// enables less flicker temporal reprojection filter.
			const bool bNewTemporalFilter = (CRenderer::CV_r_VolumetricCloudsTemporalReprojection != 0);

			uint64 rtMask = g_HWSR_MaskBit[HWSR_SAMPLE0]; // activates using max-depth.
			rtMask |= bNewTemporalFilter ? g_HWSR_MaskBit[HWSR_SAMPLE1] : 0;
			// TODO: remove after old graphics pipeline is removed.
			rtMask |= g_HWSR_MaskBit[HWSR_SAMPLE2]; // enables explicit constant buffer.
			rtMask |= interleavedReprojectionMask; // Code Modification - Volumetric Clouds Interleaved Trace

			if (pass.IsDirty(rtMask, bNewTemporalFilter, currMaxTex->GetID(), prevMaxTex->GetID()))
			{
				static CCryNameTSCRC shaderName = "ReprojectClouds";
				pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_None);
				pass.SetTechnique(pShader, shaderName, rtMask);

				pass.SetRenderTarget(0, currMaxTex);

				pass.SetState(GS_NODEPTHTEST);

				pass.SetFlags(CPrimitiveRenderPass::ePassFlags_VrProjectionPass);

				pass.SetTexture(0, context.scaledZTarget);
				pass.SetTexture(1, context.scaledTarget);
				pass.SetTexture(2, prevMaxTex);
				pass.SetTexture(3, m_pCloudDepthTex);
				pass.SetTexture(4, bNewTemporalFilter ? CRendererResources::s_ptexBlack : prevScaledDepth);

				pass.SetSampler(0, EDefaultSamplerStates::TrilinearClamp);

				pass.SetRequireWorldPos(true);
			}

			pass.SetInlineConstantBuffer(EConstantBufferShaderSlot(3), m_pReprojectionConstantBuffer.get());

			pass.Execute();
		}

		// apply temporal re-projection to clouds texture for min-depth.
		{
#ifdef ENABLE_DETAILED_PROFILING
			PROFILE_LABEL_SCOPE("REPROJECTION_CLOUDS_MIN_DEPTH");
#endif

			// each eyes and ticks are rendered with specific shader and shader resources.
			auto& pass = m_passTemporalReprojectionDepthMin[curEye][bufferIndex];

			// enables less flicker temporal reprojection filter.
			const bool bNewTemporalFilter = (CRenderer::CV_r_VolumetricCloudsTemporalReprojection != 0);

			uint64 rtMask = bNewTemporalFilter ? g_HWSR_MaskBit[HWSR_SAMPLE1] : 0;
			// TODO: remove after old graphics pipeline is removed.
			rtMask |= g_HWSR_MaskBit[HWSR_SAMPLE2]; // enables explicit constant buffer.
			rtMask |= interleavedReprojectionMask; // Code Modification - Volumetric Clouds Interleaved Trace

			if (pass.IsDirty(rtMask, bNewTemporalFilter, currMinTex->GetID(), prevMinTex->GetID()))
			{

				static CCryNameTSCRC shaderName = "ReprojectClouds";
				pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_None);
				pass.SetTechnique(pShader, shaderName, rtMask);

				pass.SetRenderTarget(0, currMinTex);

				pass.SetState(GS_NODEPTHTEST);

				pass.SetFlags(CPrimitiveRenderPass::ePassFlags_VrProjectionPass);

				pass.SetTexture(0, context.scaledZTarget);
				pass.SetTexture(1, m_pDownscaledMinTempTex);
				pass.SetTexture(2, prevMinTex);
				pass.SetTexture(3, m_pCloudDepthTex);
				pass.SetTexture(4, bNewTemporalFilter ? CRendererResources::s_ptexBlack : prevScaledDepth);

				pass.SetSampler(0, EDefaultSamplerStates::TrilinearClamp);

				pass.SetRequireWorldPos(true);
			}

			pass.SetInlineConstantBuffer(EConstantBufferShaderSlot(3), m_pReprojectionConstantBuffer.get());

			pass.Execute();
		}

		// Code Modification - Volumetric Clouds Merged Reprojection: Closes the original two-pass path.
		}
		// End of Code Modification - Volumetric Clouds Merged Reprojection

		// copy current downscaled depth for next frame's temporal re-projection
		GetDeviceObjectFactory().GetCoreCommandList().GetCopyInterface()->Copy(context.scaledZTarget->GetDevTexture(), prevScaledDepth->GetDevTexture(), mapping);

		// upscale and blend it with scene.
		{
#ifdef ENABLE_DETAILED_PROFILING
			PROFILE_LABEL_SCOPE("UPSCALE_CLOUDS");
#endif

			// each eyes and ticks are rendered with specific shader and shader resources.
			auto& pass = m_passUpscale[curEye][bufferIndex];

			int32 inputFlag = 0;
			inputFlag |= context.bScreenSpaceCloudBlocker ? BIT(0) : 0;
#ifdef ENABLE_FULL_SIZE_FOG
			inputFlag |= context.bFog ? BIT(1) : 0;
			inputFlag |= context.bVolumetricFog ? BIT(2) : 0;
			inputFlag |= context.renderFogShadow ? BIT(3) : 0;
#endif

			CTexture* zTarget = RenderView()->GetDepthTarget();

			if (pass.IsDirty(inputFlag, CRenderer::CV_r_VolumetricClouds, currMinTex->GetID(), currMaxTex->GetID(), zTarget->GetID(), context.scaledZTarget->GetID(), pCompositeTarget->GetID()))
			{
				uint64 rtMask = 0;
				rtMask |= context.bScreenSpaceCloudBlocker ? g_HWSR_MaskBit[HWSR_SAMPLE4] : 0;
#ifdef ENABLE_FULL_SIZE_FOG
				rtMask |= context.bFog ? g_HWSR_MaskBit[HWSR_FOG] : 0;
				rtMask |= context.bVolumetricFog ? g_HWSR_MaskBit[HWSR_VOLUMETRIC_FOG] : 0;
				rtMask |= context.renderFogShadow ? g_HWSR_MaskBit[HWSR_SAMPLE0] : 0;
#endif

				// TODO: remove after old graphics pipeline is removed.
				rtMask |= g_HWSR_MaskBit[HWSR_SAMPLE2]; // enables explicit constant buffer.

				static CCryNameTSCRC shaderName = "CloudsBlend";
				pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_None);
				pass.SetTechnique(pShader, shaderName, rtMask);

				pass.SetRenderTarget(0, pCompositeTarget);
				pass.SetDepthTarget(zTarget);

				// using GS_BLDST_SRCALPHA because GS_BLDST_ONEMINUSSRCALPHA causes banding artifact when alpha value is very low.
				pass.SetState(GS_NODEPTHTEST | GS_BLSRC_ONE | GS_BLDST_SRCALPHA);

				pass.SetFlags(CPrimitiveRenderPass::ePassFlags_VrProjectionPass);

				pass.SetTexture(0, m_graphicsPipelineResources.m_pTexLinearDepth);
				pass.SetTexture(1, context.scaledZTarget);
				pass.SetTexture(2, currMaxTex);
				pass.SetTexture(3, currMinTex);
				pass.SetTexture(4, m_pCloudDepthTex);

				pass.SetSampler(0, EDefaultSamplerStates::PointClamp);

#ifdef ENABLE_FULL_SIZE_FOG
				if (context.bVolumetricFog)
				{
					pVolFogStage->BindVolumetricFogResources(pass, 9, 2);
				}
	#if defined(VOLUMETRIC_FOG_SHADOWS)
				else if (context.renderFogShadow)
				{
					pass.SetTexture(8, CRendererResources::s_ptexVolFogShadowBuf[0]);
					pass.SetSampler(2, EDefaultSamplerStates::TrilinearClamp);
				}
	#endif
#endif

				pass.SetRequireWorldPos(true);

				pass.SetRequirePerViewConstantBuffer(true);
			}

			pass.SetInlineConstantBuffer(EConstantBufferShaderSlot(3), m_pRenderCloudConstantBuffer.get());

			pass.Execute();
		}
	}
}

void CVolumetricCloudsStage::ExecuteVolumetricCloudShadowGen()
{
	PROFILE_LABEL_SCOPE("VOLUMETRIC_CLOUD_SHADOWS_GEN");

	CD3D9Renderer* const __restrict rd = gcpRendD3D;

	SVolumetricCloudTexInfo texInfo;
	rd->GetVolumetricCloudTextureInfo(texInfo);

	CShader* pShader = CShaderMan::s_ShaderClouds;
	auto& pass = m_passGenerateCloudShadow;

	assert(m_pTexVolCloudShadow != nullptr);
	const int32 widthVolShadowTex = m_pTexVolCloudShadow->GetWidth();
	const int32 heightVolShadowTex = m_pTexVolCloudShadow->GetHeight();
	const int32 depthVolShadowTex = m_pTexVolCloudShadow->GetDepth();

	CTexture* cloudVolumeTex = CRendererResources::s_ptexBlack;
	if (texInfo.cloudTexId > 0)
	{
		CTexture* pTex = CTexture::GetByID(texInfo.cloudTexId);
		if (pTex)
		{
			cloudVolumeTex = pTex;
		}
	}
	const bool bCloudVolTex = (texInfo.cloudTexId > 0);
	const bool bCloudBlocker = (m_blockerPosArray.Num() > 0);

	CTexture* cloudNoiseTex = m_pNoiseTex;
	if (texInfo.cloudNoiseTexId > 0)
	{
		CTexture* pTex = CTexture::GetByID(texInfo.cloudNoiseTexId);
		if (pTex)
		{
			cloudNoiseTex = pTex;
		}
	}

	CTexture* cloudEdgeNoiseTex = m_pNoiseTex;
	if (texInfo.edgeNoiseTexId > 0)
	{
		CTexture* pTex = CTexture::GetByID(texInfo.edgeNoiseTexId);
		if (pTex)
		{
			cloudEdgeNoiseTex = pTex;
		}
	}

	int32 inputFlag = 0;
	inputFlag |= bCloudVolTex ? BIT(0) : 0;
	inputFlag |= bCloudBlocker ? BIT(1) : 0;

	if (pass.IsDirty(inputFlag, cloudVolumeTex->GetID(), cloudNoiseTex->GetID(), cloudEdgeNoiseTex->GetID()))
	{
		uint64 rtMask = 0;
		rtMask |= bCloudVolTex ? g_HWSR_MaskBit[HWSR_SAMPLE3] : 0;
		rtMask |= bCloudBlocker ? g_HWSR_MaskBit[HWSR_SAMPLE4] : 0;

		// TODO: remove after old graphics pipeline is removed.
		rtMask |= g_HWSR_MaskBit[HWSR_SAMPLE2]; // enables explicit constant buffer.

		static CCryNameTSCRC shaderName = "CloudShadowGen";
		pass.SetTechnique(pShader, shaderName, rtMask);

		pass.SetOutputUAV(0, m_pTexVolCloudShadow);

		pass.SetTexture(0, cloudNoiseTex);
		pass.SetTexture(1, cloudEdgeNoiseTex);

		pass.SetSampler(0, EDefaultSamplerStates::TrilinearWrap);

		// set cloud base texture.
		pass.SetTexture(15, cloudVolumeTex);
	}

	const Vec3 texSize((f32)widthVolShadowTex, (f32)heightVolShadowTex, (f32)depthVolShadowTex);
	GenerateCloudShadowGenShaderParam(texSize);

	pass.SetInlineConstantBuffer(3, m_pCloudShadowConstantBuffer);

	// Tile sizes defined in [numthreads()] in shader
	const uint32 nTileSizeX = 16;
	const uint32 nTileSizeY = 16;
	const uint32 nTileSizeZ = 1;
	const uint32 dispatchSizeX = (widthVolShadowTex / nTileSizeX) + ((widthVolShadowTex % nTileSizeX) > 0 ? 1 : 0);
	const uint32 dispatchSizeY = (heightVolShadowTex / nTileSizeY) + ((heightVolShadowTex % nTileSizeY) > 0 ? 1 : 0);
	const uint32 dispatchSizeZ = (depthVolShadowTex / nTileSizeZ) + ((depthVolShadowTex % nTileSizeZ) > 0 ? 1 : 0);

	pass.SetDispatchSize(dispatchSizeX, dispatchSizeY, dispatchSizeZ);

	{
		// Prepare buffers and textures which have been used by pixel shaders for use in the compute queue
		// Reduce resource state switching by requesting the most inclusive resource state
		pass.PrepareResourcesForUse(GetDeviceObjectFactory().GetCoreCommandList());

		{
			const bool bAsynchronousCompute = (CRenderer::CV_r_D3D12AsynchronousCompute & BIT(eStage_VolumetricClouds - eStage_FIRST_ASYNC_COMPUTE)) ? true : false;
			SScopedComputeCommandList computeCommandList(bAsynchronousCompute);

			pass.Execute(computeCommandList, EShaderStage_Compute);
		}
	}
}

void CVolumetricCloudsStage::GenerateCloudShadowGenShaderParam(const Vec3& texSize)
{
	SRenderViewShaderConstants& PF = RenderView()->GetShaderConstants();

	// Fetch the cloud parameters.
	Vec3 cloudGenParams;
	Vec3 cloudTurbulenceParams;
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_GEN_PARAMS, cloudGenParams);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_TURBULENCE, cloudTurbulenceParams);

	Vec3 cloudGlobalNoiseScale;
	Vec3 cloudTurbulenceNoiseScale;
	Vec3 cloudTurbulenceNoiseParams;
	Vec3 cloudDensityParams;
	Vec3 cloudMiscParams;
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_GLOBAL_NOISE_SCALE, cloudGlobalNoiseScale);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_TURBULENCE_NOISE_SCALE, cloudTurbulenceNoiseScale);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_TURBULENCE_NOISE_PARAMS, cloudTurbulenceNoiseParams);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_DENSITY_PARAMS, cloudDensityParams);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_MISC_PARAM, cloudMiscParams);

	const f32 cloudiness = cloudGenParams.x;
	const f32 altitude = cloudGenParams.y;
	const f32 thickness = max(1e-3f, cloudGenParams.z);
	const Vec3 cloudNoiseScale = VCBaseNoiseScale.CompMul(cloudGlobalNoiseScale);
	const f32 edgeNoiseErode = cloudTurbulenceNoiseParams.x;
	const f32 edgeNoiseAbs = cloudTurbulenceNoiseParams.y;
	const f32 edgeTurbulence = (edgeNoiseErode > 0.0f) ? 2.0f * cloudTurbulenceParams.x : 8.0f * cloudTurbulenceParams.x;
	const f32 edgeThreshold = cloudTurbulenceParams.y + 1e-4f;
	const f32 absorptionFactor = cloudTurbulenceParams.z; // 1 to 5 percent is absorbed in clouds at most.

	const f32 extinction = VCScatterCoefficient + (VCScatterCoefficient * absorptionFactor);

	const f32 cloudShadowTilingSize = cloudMiscParams.z;
	const Vec3 vTiling(cloudShadowTilingSize, cloudShadowTilingSize, thickness);

	const Vec3 voxelLength(vTiling.x / texSize.x, vTiling.y / texSize.y, vTiling.z / texSize.z);

	const Vec3& baseTexTiling = PF.pVolCloudTilingSize;
	const Vec3 invBaseTexTiling(1.0f / baseTexTiling.x, 1.0f / baseTexTiling.y, 1.0f / baseTexTiling.z);

	const Vec3 edgeTurbulenceNoiseScale = VCBaseNoiseScale.CompMul(cloudTurbulenceNoiseScale * VCEdgeNoiseScale);

	const f32 maxGlobalCloudDensity = cloudDensityParams.x;
	const f32 minRescaleCloudTexDensity = cloudDensityParams.y;
	const f32 maxRescaleCloudTexDensity = cloudDensityParams.z;

	const f32 additionalNoiseIntensity = cloudMiscParams.x;

	const Vec3 cloudOffset(PF.pVolCloudTilingOffset.x, PF.pVolCloudTilingOffset.y, PF.pVolCloudTilingOffset.z - altitude);

	// set up constant buffer and upload to GPU.
	CTypedConstantBuffer<SCloudShadowShaderParam, 256> cb(m_pCloudShadowConstantBuffer);
	CRY_ASSERT(m_pCloudShadowConstantBuffer->m_size >= sizeof(SCloudShadowShaderParam));

	const Vec3 sunLightDirection = PF.pSunDirection;
	cb->sunLightDirection = Vec4(sunLightDirection, 0.0f);

	cb->cloudGenParams = Vec4(altitude, thickness, cloudiness, extinction);

	cb->tilingParams = Vec4(vTiling.x, vTiling.y, 0, 0);

	cb->texParams = Vec4(voxelLength.x, voxelLength.y, voxelLength.z, 0);

	cb->noiseParams = Vec4(cloudNoiseScale.x, cloudNoiseScale.y, cloudNoiseScale.z, 0);

	cb->baseScaleParams = Vec4(invBaseTexTiling.x, invBaseTexTiling.y, invBaseTexTiling.z, 0);

	cb->baseOffsetParams = Vec4(cloudOffset.x, cloudOffset.y, cloudOffset.z, 0);

	cb->densityParams = Vec4(maxGlobalCloudDensity, minRescaleCloudTexDensity, maxRescaleCloudTexDensity, additionalNoiseIntensity);

	cb->edgeNoiseScaleParams = Vec4(edgeTurbulenceNoiseScale.x, edgeTurbulenceNoiseScale.y, edgeTurbulenceNoiseScale.z, 0);

	cb->edgeTurbulenceParams = Vec4(edgeTurbulence, edgeThreshold, edgeNoiseErode, edgeNoiseAbs);

	cb->cloudShadowAnimParams = PF.pCloudShadowAnimParams;

	std::copy_n(m_blockerPosArray.begin(), m_blockerPosArray.size(), cb->cloudBlockerPos);
	std::copy_n(m_blockerParamArray.begin(), m_blockerParamArray.size(), cb->cloudBlockerParam);

	cb.CopyToDevice();
}

void CVolumetricCloudsStage::ExecuteComputeDensityAndShadow(const VCCloudRenderContext& context)
{
	if (CRenderer::CV_r_VolumetricCloudsPipeline != 0) // Inject clouds density and shadow to frustum aligned volume texture.
	{
#ifdef ENABLE_DETAILED_PROFILING
		PROFILE_LABEL_SCOPE("INJECT_CLOUD_SHADOW");
#endif

		const int32 currentRenderEye = static_cast<int32>(RenderView()->GetCurrentEye());

		CShader* pShader = CShaderMan::s_ShaderClouds;

		// each eyes are rendered with specific shader and shader resources.
		auto& pass = m_passComputeDensityAndShadow[currentRenderEye];

		const uint64 rtMask = GetRTMask(context);

		// set cloud base texture.
		CTexture* cloudVolumeTex = CRendererResources::s_ptexBlack;
		if (context.bCloudVolTex)
		{
			CTexture* pTex = CTexture::GetByID(context.cloudVolumeTexId);
			if (pTex)
			{
				cloudVolumeTex = pTex;
			}
		}

		if (pass.IsDirty(rtMask, CRenderer::CV_r_VolumetricClouds, cloudVolumeTex->GetID()))
		{
			static CCryNameTSCRC shaderName = "InjectCloudDensityAndShadow";
			pass.SetTechnique(pShader, shaderName, rtMask);

			pass.SetOutputUAV(0, m_pCloudShadowTex);
			pass.SetOutputUAV(1, m_pCloudDensityTex);

			pass.SetTexture(0, context.scaledZTarget);

			const bool bLtoR = context.bReprojectionFromLeftToRight;
			pass.SetTexture(2, bLtoR ? m_pScaledPrevDepthTex[CCamera::eEye_Left].get() : CRendererResources::s_ptexBlack);

			pass.SetTexture(5, m_pTexVolCloudShadow);

			pass.SetSampler(0, EDefaultSamplerStates::BilinearBorder_Black);
			pass.SetSampler(1, EDefaultSamplerStates::TrilinearWrap);
			pass.SetSampler(2, EDefaultSamplerStates::TrilinearClamp);

			pass.SetTexture(15, cloudVolumeTex);
		}

		// set cloud noise texture.
		CTexture* cloudNoiseTex = m_pNoiseTex;
		if (context.cloudNoiseTexId > 0)
		{
			CTexture* pTex = CTexture::GetByID(context.cloudNoiseTexId);
			if (pTex)
			{
				cloudNoiseTex = pTex;
			}
		}
		CTexture* cloudEdgeNoiseTex = m_pNoiseTex;
		if (context.edgeNoiseTexId > 0)
		{
			CTexture* pTex = CTexture::GetByID(context.edgeNoiseTexId);
			if (pTex)
			{
				cloudEdgeNoiseTex = pTex;
			}
		}
		pass.SetTexture(6, cloudNoiseTex);
		pass.SetTexture(7, cloudEdgeNoiseTex);

		pass.SetInlineConstantBuffer(3, m_pRenderCloudConstantBuffer);

		int screenWidth = context.screenWidth;
		int screenHeight = context.screenHeight;
		int gridWidth = screenWidth;
		int gridHeight = screenHeight;

		if (m_graphicsPipeline.GetVrProjectionManager()->IsMultiResEnabledStatic())
		{
			m_graphicsPipeline.GetVrProjectionManager()->GetProjectionSize(screenWidth, screenHeight, gridWidth, gridHeight);

			auto constantBuffer = m_graphicsPipeline.GetVrProjectionManager()->GetProjectionConstantBuffer(screenWidth, screenHeight);
			pass.SetInlineConstantBuffer(eConstantBufferShaderSlot_VrProjection, constantBuffer);
		}

		// Tile sizes defined in [numthreads()] in shader
		const uint32 nTileSizeX = 8;
		const uint32 nTileSizeY = 8;
		const uint32 dispatchSizeX = gridWidth / nTileSizeX + (gridWidth % nTileSizeX > 0 ? 1 : 0);
		const uint32 dispatchSizeY = gridHeight / nTileSizeY + (gridHeight % nTileSizeY > 0 ? 1 : 0);
		const uint32 dispatchSizeZ = 1;

		pass.SetDispatchSize(dispatchSizeX, dispatchSizeY, dispatchSizeZ);

		{
			// Prepare buffers and textures which have been used by pixel shaders for use in the compute queue
			// Reduce resource state switching by requesting the most inclusive resource state
			pass.PrepareResourcesForUse(GetDeviceObjectFactory().GetCoreCommandList());

			{
				const bool bAsynchronousCompute = (CRenderer::CV_r_D3D12AsynchronousCompute & BIT(eStage_VolumetricClouds - eStage_FIRST_ASYNC_COMPUTE)) ? true : false;
				SScopedComputeCommandList computeCommandList(bAsynchronousCompute);

				pass.Execute(computeCommandList, EShaderStage_Compute);
			}
		}
	}
}

void CVolumetricCloudsStage::ExecuteRenderClouds(const VCCloudRenderContext& context)
{
#ifdef ENABLE_DETAILED_PROFILING
	PROFILE_LABEL_SCOPE("RENDER_CLOUDS");
#endif

	const int32 currentRenderEye = static_cast<int32>(RenderView()->GetCurrentEye());
	auto* pVolFogStage = m_graphicsPipeline.GetStage<CVolumetricFogStage>();

	CShader* pShader = CShaderMan::s_ShaderClouds;

	// each eyes are rendered with specific shader and shader resources.
	auto& pass = m_passRenderClouds[currentRenderEye];

	// Code Modification - Volumetric Clouds Interleaved Trace: DEBUG0 is referenced nowhere else in Clouds.cfx and no Clouds
	// pass sets it; it is only set on frames Execute chose to interleave (monolithic pipeline only).
	const uint64 rtMask = GetRTMask(context) | ((m_interleavedTraceCode >= 0) ? g_HWSR_MaskBit[HWSR_DEBUG0] : 0);
	// End of Code Modification - Volumetric Clouds Interleaved Trace

	int32 inputFlag = 0;
	inputFlag |= CRenderer::CV_r_VolumetricClouds & 0xF;
	inputFlag |= (CRenderer::CV_r_VolumetricCloudsPipeline & 0xF) << 4;

	// set cloud base texture.
	CTexture* cloudVolumeTex = CRendererResources::s_ptexBlack;
	if (context.bCloudVolTex)
	{
		CTexture* pTex = CTexture::GetByID(context.cloudVolumeTexId);
		if (pTex)
		{
			cloudVolumeTex = pTex;
		}
	}

	if (pass.IsDirty(rtMask, inputFlag, cloudVolumeTex->GetID()))
	{
		const bool bMono = (CRenderer::CV_r_VolumetricCloudsPipeline == 0);
		static CCryNameTSCRC shaderName0 = "RenderCloud_Monolithic";
		static CCryNameTSCRC shaderName1 = "RenderCloud";
		CCryNameTSCRC& shaderName = bMono ? shaderName0 : shaderName1;
		pass.SetTechnique(pShader, shaderName, rtMask);

		pass.SetOutputUAV(0, context.scaledTarget);
		pass.SetOutputUAV(1, m_pCloudDepthTex);
		pass.SetOutputUAV(2, m_pDownscaledMinTempTex);

		pass.SetTexture(0, context.scaledZTarget);

		const bool bLtoR = context.bReprojectionFromLeftToRight;
		pass.SetTexture(1, bLtoR ? m_pDownscaledLeftEyeTex.get() : CRendererResources::s_ptexBlack);
		pass.SetTexture(2, bLtoR ? m_pScaledPrevDepthTex[CCamera::eEye_Left].get() : CRendererResources::s_ptexBlack);

		pass.SetTexture(3, bMono ? CRendererResources::s_ptexBlack : m_pCloudDensityTex.get());
		pass.SetTexture(4, bMono ? CRendererResources::s_ptexBlack : m_pCloudShadowTex.get());

		pass.SetTexture(5, m_pTexVolCloudShadow);
		pass.SetTexture(12, m_pCloudMiePhaseFuncTex);

		pass.SetSampler(0, EDefaultSamplerStates::BilinearBorder_Black);
		pass.SetSampler(1, EDefaultSamplerStates::TrilinearWrap);
		pass.SetSampler(2, EDefaultSamplerStates::TrilinearClamp);

		if (context.bVolumetricFog)
		{
			pVolFogStage->BindVolumetricFogResources(pass, 9, -1);
		}
#if defined(VOLUMETRIC_FOG_SHADOWS)
		else if (context.renderFogShadow)
		{
			auto* pFogStage = m_graphicsPipeline.GetStage<CFogStage>();
			pass.SetTexture(8, pFogStage->m_pTexVolFogShadowBuf[0]);
			pass.SetSampler(3, EDefaultSamplerStates::PointClamp);
		}
#endif

		pass.SetTexture(15, cloudVolumeTex);
	}

	// set cloud noise texture.
	CTexture* cloudNoiseTex = m_pNoiseTex;
	if (context.cloudNoiseTexId > 0)
	{
		CTexture* pTex = CTexture::GetByID(context.cloudNoiseTexId);
		if (pTex)
		{
			cloudNoiseTex = pTex;
		}
	}
	CTexture* cloudEdgeNoiseTex = m_pNoiseTex;
	if (context.edgeNoiseTexId > 0)
	{
		CTexture* pTex = CTexture::GetByID(context.edgeNoiseTexId);
		if (pTex)
		{
			cloudEdgeNoiseTex = pTex;
		}
	}
	pass.SetTexture(6, cloudNoiseTex);
	pass.SetTexture(7, cloudEdgeNoiseTex);

	pass.SetInlineConstantBuffer(3, m_pRenderCloudConstantBuffer);

	int screenWidth = context.screenWidth;
	int screenHeight = context.screenHeight;
	int gridWidth = screenWidth;
	int gridHeight = screenHeight;

	if (m_graphicsPipeline.GetVrProjectionManager()->IsMultiResEnabledStatic())
	{
		m_graphicsPipeline.GetVrProjectionManager()->GetProjectionSize(screenWidth, screenHeight, gridWidth, gridHeight);

		auto constantBuffer = m_graphicsPipeline.GetVrProjectionManager()->GetProjectionConstantBuffer(screenWidth, screenHeight);
		pass.SetInlineConstantBuffer(eConstantBufferShaderSlot_VrProjection, constantBuffer);
	}

	// Tile sizes defined in [numthreads()] in shader
	const uint32 nTileSizeX = 8;
	const uint32 nTileSizeY = 8;
	const uint32 dispatchSizeX = gridWidth / nTileSizeX + (gridWidth % nTileSizeX > 0 ? 1 : 0);
	const uint32 dispatchSizeY = gridHeight / nTileSizeY + (gridHeight % nTileSizeY > 0 ? 1 : 0);
	const uint32 dispatchSizeZ = 1;

	// Code Modification - Volumetric Clouds Interleaved Trace: Each 2x2 block of 8x8 groups covers 16x16 pixels (one group
	// per pixel of the 2x2 quads), so the grid is rounded up to 16 and doubled; pixels past the edge write nowhere.
	if (m_interleavedTraceCode >= 0)
	{
		const uint32 blockSize = 2 * nTileSizeX;
		pass.SetDispatchSize(2 * ((gridWidth + blockSize - 1) / blockSize), 2 * ((gridHeight + blockSize - 1) / blockSize), dispatchSizeZ);
	}
	else
	// End of Code Modification - Volumetric Clouds Interleaved Trace
	pass.SetDispatchSize(dispatchSizeX, dispatchSizeY, dispatchSizeZ);

	{
		// Prepare buffers and textures which have been used by pixel shaders for use in the compute queue
		// Reduce resource state switching by requesting the most inclusive resource state
		pass.PrepareResourcesForUse(GetDeviceObjectFactory().GetCoreCommandList());

		{
			const bool bAsynchronousCompute = (CRenderer::CV_r_D3D12AsynchronousCompute & BIT(eStage_VolumetricClouds - eStage_FIRST_ASYNC_COMPUTE)) ? true : false;
			SScopedComputeCommandList computeCommandList(bAsynchronousCompute);

			pass.Execute(computeCommandList, EShaderStage_Compute);
		}
	}

	// keep texture's ref-counter more than zero until the render-passes which use the texture are destructed.
	m_pVolCloudTex = cloudVolumeTex;
	m_pVolCloudNoiseTex = cloudNoiseTex;
	m_pVolCloudEdgeNoiseTex = cloudEdgeNoiseTex;
}

// Code Modification - RT Reflections Sky Cube Skip Unchanged: Optional copy of the view 0 constants.
void CVolumetricCloudsStage::GenerateCloudShaderParam(::VCCloudRenderContext& context, void* pOutViewParams)
// End of Code Modification - RT Reflections Sky Cube Skip Unchanged
{
	CD3D9Renderer* const __restrict rd = gcpRendD3D;

	SRenderViewShaderConstants& PF = RenderView()->GetShaderConstants();

	auto* pVolFogStage = m_graphicsPipeline.GetStage<CVolumetricFogStage>();
	CRY_ASSERT(pVolFogStage);

	SRenderViewInfo viewInfos[2];
	const size_t viewInfoCount = m_graphicsPipeline.GenerateViewInfo(viewInfos);

	const int32 width  = m_graphicsPipeline.GetRenderResolution().x;
	const int32 height = m_graphicsPipeline.GetRenderResolution().y;
	const bool bStereo = rd->IsStereoEnabled();
	const bool bReverseDepth = true;
	const f32 time = m_graphicsPipeline.GetAnimationTime().GetSeconds();
	const int32 curEye = static_cast<int32>(RenderView()->GetCurrentEye());
	const int32 gpuCount = rd->GetActiveGPUCount();

	SVolumetricCloudTexInfo texInfo;
	rd->GetVolumetricCloudTextureInfo(texInfo);

	context.cloudVolumeTexId = texInfo.cloudTexId;
	context.cloudNoiseTexId = texInfo.cloudNoiseTexId;
	context.edgeNoiseTexId = texInfo.edgeNoiseTexId;
	context.bRightEye = (curEye == CCamera::eEye_Right);
	context.bFog = (RenderView()->IsGlobalFogEnabled() && !(m_graphicsPipeline.IsPipelineFlag(CGraphicsPipeline::EPipelineFlags::NO_SHADER_FOG)));

#if defined(VOLUMETRIC_FOG_SHADOWS)
	context.renderFogShadow = rd->m_bVolFogShadowsEnabled;
#else
	context.renderFogShadow = false;
#endif
	context.bVolumetricFog = rd->m_bVolumetricFogEnabled;

	Vec3 cloudGenParams;
	Vec3 cloudScatteringLowParams;
	Vec3 cloudScatteringHighParams;
	Vec3 cloudGroundColorParams;
	Vec3 cloudScatteringMulti;
	Vec3 cloudWindAndAtmosphericParams;
	Vec3 cloudTurbulenceParams;
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_GEN_PARAMS, cloudGenParams);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_SCATTERING_LOW, cloudScatteringLowParams);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_SCATTERING_HIGH, cloudScatteringHighParams);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_GROUND_COLOR, cloudGroundColorParams);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_SCATTERING_MULTI, cloudScatteringMulti);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_WIND_ATMOSPHERIC, cloudWindAndAtmosphericParams);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_TURBULENCE, cloudTurbulenceParams);

	Vec3 cloudEnvParams;
	Vec3 cloudGlobalNoiseScale;
	Vec3 cloudRenderParams;
	Vec3 cloudTurbulenceNoiseScale;
	Vec3 cloudTurbulenceNoiseParams;
	Vec3 cloudDensityParams;
	Vec3 cloudMiscParams;
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_ENV_PARAMS, cloudEnvParams);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_GLOBAL_NOISE_SCALE, cloudGlobalNoiseScale);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_RENDER_PARAMS, cloudRenderParams);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_TURBULENCE_NOISE_SCALE, cloudTurbulenceNoiseScale);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_TURBULENCE_NOISE_PARAMS, cloudTurbulenceNoiseParams);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_DENSITY_PARAMS, cloudDensityParams);
	gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_MISC_PARAM, cloudMiscParams);

	context.fullscreenWidth = width;
	context.fullscreenHeight = height;

	const int32 scale = VCGetDownscaleRatio();
	context.screenWidth = VCGetDownscaledResolution(width, scale);
	context.screenHeight = VCGetDownscaledResolution(height, scale);
	context.screenDepth = VCGetCloudRaymarchStepNum();
	context.stereoReproj = bStereo && CRenderer::CV_r_VolumetricCloudsStereoReprojection != 0;

	// enable cloud blocker which decays cloud density.
	context.bCloudBlocker = (m_blockerPosArray.Num() > 0);

	// decay cloud density with cloud blocker entity on screen space.
	context.bScreenSpaceCloudBlocker = (m_blockerSSPosArray.Num() > 0);

	// enable reprojection from left eye to right eye.
	context.bReprojectionFromLeftToRight = (context.stereoReproj && context.bRightEye);

	// enable user specified cloud volume texture.
	context.bCloudVolTex = (context.cloudVolumeTexId > 0);

	const uint32 downscaleIndex = max(0, scale - 1);
	context.scaledTarget = m_pDownscaledMaxTempTex;
	if (context.stereoReproj && !context.bRightEye)
	{
		context.scaledTarget = m_pDownscaledLeftEyeTex; // left eye is re-projected to right eye.
	}
	context.scaledZTarget = m_graphicsPipelineResources.m_pTexLinearDepthScaled[downscaleIndex > 0];

	// enable fast path when clouds are always rendered in low shading mode, and viewable region is covered by cloud shadow map.
	const f32 shadingLOD = cloudMiscParams.y;
	const f32 cloudShadowTilingSize = cloudMiscParams.z;
	const f32 maxViewableDistance = cloudRenderParams.x;
	context.bFastPath = (shadingLOD >= 1.0f && cloudShadowTilingSize >= (maxViewableDistance * 2.0f));

	CRY_ASSERT(viewInfoCount == 1 || viewInfoCount == 2);
	context.bStereoMultiGPURendering = (viewInfoCount == 2);
	CRY_ASSERT(!context.bStereoMultiGPURendering || (context.bStereoMultiGPURendering && (gpuCount == 2)));

	// update constant buffer for cloud rendering and upscaling.
	{
		CryStackAllocWithSizeVectorCleared(SVolumetricCloudsShaderParam, viewInfoCount, bufferData, CDeviceBufferManager::AlignBufferSizeForStreaming);

		// if stereo multi-GPU rendering is enabled, this loop fills two constant buffer data for left and right eye.
		for (int32 i = 0; i < viewInfoCount; ++i)
		{
			const auto& viewInfo = viewInfos[i];
			SVolumetricCloudsShaderParam& cb = bufferData[i];

			cb.shadeColorFromSun = PF.pCloudShadingColorSun;
			cb.waterLevel = PF.vWaterLevel.x; // static water ocean level

			cb.cameraPos = viewInfo.cameraOrigin;
			cb.cameraFrontVector = viewInfo.cameraVZ.GetNormalized();

			cb.sunLightDirection = PF.pSunDirection;

			cb.nearClipDist = viewInfo.nearClipPlane;
			cb.farClipDist = viewInfo.farClipPlane;
			cb.reciprocalFarClipDist = 1.0f / viewInfo.farClipPlane;

			cb.cloudShadowAnimParams = PF.pCloudShadowAnimParams;

			const f32 fScreenWidth = static_cast<f32>(context.screenWidth);
			const f32 fScreenHeight = static_cast<f32>(context.screenHeight);
			cb.screenSize = Vec4(fScreenWidth, fScreenHeight, 1.0f / fScreenWidth, 1.0f / fScreenHeight);

			Vec3 vRT, vLT, vLB, vRB;
			const bool bMirrorCull = (viewInfo.flags & SRenderViewInfo::eFlags_MirrorCull) != 0;
			SD3DPostEffectsUtils::GetFrustumCorners(vRT, vLT, vLB, vRB, *viewInfo.pCamera, bMirrorCull);
			cb.frustumTL = Vec4(vLT.x, vLT.y, vLT.z, 0.0f);
			cb.frustumTR = Vec4(vRT.x, vRT.y, vRT.z, 0.0f);
			cb.frustumBL = Vec4(vLB.x, vLB.y, vLB.z, 0.0f);

			gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_SKYLIGHT_RAYLEIGH_INSCATTER, cb.skylightRayleighInScatter);

			gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLCLOUD_ATMOSPHERIC_SCATTERING, cb.atmosphericScattering);
			cb.sunIntensityForAtmospheric = cloudWindAndAtmosphericParams.z;

			cb.sunSingleScatter = cloudScatteringLowParams.x;
			cb.sunLowOrderScatter = cloudScatteringLowParams.y;
			cb.sunLowOrderScatterAnisotropy = cloudScatteringLowParams.z;
			cb.sunHighOrderScatter = cloudScatteringHighParams.x;
			cb.skyLightingFactor = cloudScatteringHighParams.y;
			cb.groundLightingFactor = cloudScatteringHighParams.z;
			cb.groundAlbedo = cloudGroundColorParams;

			const f32 altitude = cloudGenParams.y;
			const f32 thickness = max(1e-3f, cloudGenParams.z);
			cb.cloudiness = cloudGenParams.x;
			cb.altitude = altitude;
			cb.thickness = thickness;
			cb.padding0 = 0.0f;

			const f32 absorptionFactor = cloudTurbulenceParams.z; // 1 to 5 percent is absorbed in clouds at most.
			cb.extinction = VCScatterCoefficient + (VCScatterCoefficient * absorptionFactor);
			cb.scatterCoefficient = VCScatterCoefficient;
			cb.powderFactor = cloudScatteringMulti.z;
			cb.shadingLOD = shadingLOD;

			cb.multiScatterAttenuation = cloudScatteringMulti.x;
			cb.multiScatterPreservation = cloudScatteringMulti.y;
			const f64 zn = viewInfo.nearClipPlane;
			const f64 zf = viewInfo.farClipPlane;
			cb.projRatio0 = static_cast<f32>(bReverseDepth ? zn / (zn - zf) : zf / (zf - zn));
			cb.projRatio1 = static_cast<f32>(bReverseDepth ? zn / (zf - zn) : zn / (zn - zf));

			cb.radius = clamp_tpl<f32>(cloudEnvParams.x, VCMinSphereRadius, VCMaxSphereRadius);
			cb.horizonHeight = cloudEnvParams.z;
			cb.cloudNoiseScale = VCBaseNoiseScale.CompMul(cloudGlobalNoiseScale);

			const Vec3 vTiling(cloudShadowTilingSize, cloudShadowTilingSize, thickness);
			cb.vInvTiling = Vec3(1.0f / vTiling.x, 1.0f / vTiling.y, 1.0f / vTiling.z);

			const Vec3& baseTexTiling = PF.pVolCloudTilingSize;
			cb.invBaseTexTiling = Vec3(1.0f / baseTexTiling.x, 1.0f / baseTexTiling.y, 1.0f / baseTexTiling.z);

			const int32 iFrameCount = m_tick % VCFrameCountCycle;
			cb.frameCount = f32(iFrameCount);
			cb.jitteredSamplingPosition = VCGetVdC(iFrameCount);

			cb.cloudOffset = Vec3(PF.pVolCloudTilingOffset.x, PF.pVolCloudTilingOffset.y, PF.pVolCloudTilingOffset.z - altitude);
			cb.padding1 = 0.0f;
			// Code Modification - Volumetric Clouds Interleaved Trace: cloudBaseOffsetParams.w carries the traced pixel of each
			// 2x2 quad; only the interleaved permutation reads it, and it stays 0 while the CVar is off.
			if (m_interleavedTraceCode >= 0)
				cb.padding1 = static_cast<f32>(m_interleavedTraceCode);
			// End of Code Modification - Volumetric Clouds Interleaved Trace

			cb.maxGlobalCloudDensity = cloudDensityParams.x;
			cb.minRescaleCloudTexDensity = cloudDensityParams.y;
			cb.maxRescaleCloudTexDensity = cloudDensityParams.z;
			cb.additionalNoiseIntensity = cloudMiscParams.x;

			cb.edgeTurbulenceNoiseScale = VCBaseNoiseScale.CompMul(cloudTurbulenceNoiseScale * VCEdgeNoiseScale);
			cb.padding2 = 0.0f;

			const f32 edgeNoiseErode = cloudTurbulenceNoiseParams.x;
			cb.edgeTurbulence = (edgeNoiseErode > 0.0f) ? 2.0f * cloudTurbulenceParams.x : 8.0f * cloudTurbulenceParams.x;
			cb.edgeThreshold = cloudTurbulenceParams.y + 1e-4f;
			cb.edgeNoiseErode = edgeNoiseErode;
			cb.edgeNoiseAbs = cloudTurbulenceNoiseParams.y;

			cb.maxViewableDistance = maxViewableDistance;
			cb.maxRayMarchDistance = cloudRenderParams.y;
			cb.maxRayMarchStep = static_cast<f32>(VCGetCloudRaymarchStepNum());

			std::copy_n(m_blockerPosArray.begin(), m_blockerPosArray.size(), cb.cloudBlockerPos);
			std::copy_n(m_blockerParamArray.begin(), m_blockerParamArray.size(), cb.cloudBlockerParam);

			// don't need to take care of stereo multi-GPU rendering because stereo reprojection isn't used with it.
			const int32 currentFrameIndex = GetCurrentFrameIndex();
			cb.leftToRightReprojMatrix = VCGetReprojectionMatrix(
			  m_viewMatrix[CCamera::eEye_Left][currentFrameIndex],
			  m_projMatrix[CCamera::eEye_Left][currentFrameIndex],
			  viewInfo.viewMatrix,
			  viewInfo.projMatrix);

			// volumetric fog shadow parameters
#if defined(VOLUMETRIC_FOG_SHADOWS)
			if (context.renderFogShadow)
			{
				Vec3 volFogShadowDarkeningP;
				gEnv->p3DEngine->GetGlobalParameter(E3DPARAM_VOLFOG_SHADOW_DARKENING, volFogShadowDarkeningP);
				cb.volFogShadowDarkening = Vec4(volFogShadowDarkeningP, 0);

				const f32 aSun = (1.0f - clamp_tpl(volFogShadowDarkeningP.y, 0.0f, 1.0f)) * 1.0f;
				const f32 bSun = 1.0f - aSun;
				const f32 aAmb = (1.0f - clamp_tpl(volFogShadowDarkeningP.z, 0.0f, 1.0f)) * 0.4f;
				const f32 bAmb = 1.0f - aAmb;
				cb.volFogShadowDarkeningSunAmb = Vec4(aSun, bSun, aAmb, bAmb);
			}
			else
			{
				cb.volFogShadowDarkening = Vec4(0.0f);
				cb.volFogShadowDarkeningSunAmb = Vec4(0.0f);
			}
#else
			cb.volFogShadowDarkening = Vec4(0.0f);
			cb.volFogShadowDarkeningSunAmb = Vec4(0.0f);
#endif

			// fog parameters
			cb.vfParams = PF.pVolumetricFogParams;          // PB_VolumetricFogParams
			cb.vfRampParams = PF.pVolumetricFogRampParams;  // PB_VolumetricFogRampParams
			cb.vfSunDir = PF.pVolumetricFogSunDir;          // PB_VolumetricFogSunDir
			cb.vfColGradBase = Vec3(PF.pFogColGradColBase); // PB_FogColGradColBase
			cb.padding3 = 0.0f;
			cb.vfColGradDelta = Vec3(PF.pFogColGradColDelta); // PB_FogColGradColDelta
			cb.padding4 = 0.0f;
			cb.vfColGradParams = PF.pFogColGradParams; // PB_FogColGradParams
			cb.vfColGradRadial = PF.pFogColGradRadial; // PB_FogColGradRadial

			// voluemtric for parameters
			cb.vfSamplingParams = PF.pVolumetricFogSamplingParams;                      // PB_VolumetricFogSamplingParams
			cb.vfDistributionParams = PF.pVolumetricFogDistributionParams;              // PB_VolumetricFogDistributionParams
			cb.vfScatteringParams = PF.pVolumetricFogScatteringParams;                  // PB_VolumetricFogScatteringParams
			cb.vfScatteringBlendParams = PF.pVolumetricFogScatteringBlendParams;        // PB_VolumetricFogScatteringBlendParams
			cb.vfScatteringColor = PF.pVolumetricFogScatteringColor;                    // PB_VolumetricFogScatteringColor
			cb.vfScatteringSecondaryColor = PF.pVolumetricFogScatteringSecondaryColor;  // PB_VolumetricFogScatteringSecondaryColor
			cb.vfHeightDensityParams = PF.pVolumetricFogHeightDensityParams;            // PB_VolumetricFogHeightDensityParams
			cb.vfHeightDensityRampParams = PF.pVolumetricFogHeightDensityRampParams;    // PB_VolumetricFogHeightDensityRampParams
			cb.vfDistanceParams = PF.pVolumetricFogDistanceParams;                      // PB_VolumetricFogDistanceParams
			cb.vfGlobalEnvProbeParams0 = pVolFogStage->GetGlobalEnvProbeShaderParam0(); // PB_VolumetricFogGlobalEnvProbe0
			cb.vfGlobalEnvProbeParams1 = pVolFogStage->GetGlobalEnvProbeShaderParam1(); // PB_VolumetricFogGlobalEnvProbe1
			cb.vfTimeParams = Vec4(time, time * 0.5f, time * 0.25f, time * 0.125f);     // PB_time

			// upscale parameters
			const f32 fullScreenWidth = static_cast<f32>(context.fullscreenWidth);
			const f32 fullScreenHeight = static_cast<f32>(context.fullscreenHeight);
			cb.fullScreenSize = Vec4(fullScreenWidth, fullScreenHeight, 0.0f, 0.0f);
			std::copy_n(m_blockerSSPosArray.begin(), m_blockerSSPosArray.size(), &(cb.cloudBlockerSSPos));
			std::copy_n(m_blockerSSParamArray.begin(), m_blockerSSParamArray.size(), &(cb.cloudBlockerSSParam));
		}

		// upload data to constant buffer on GPU.
		const auto size = sizeof(SVolumetricCloudsShaderParam);
		CRY_ASSERT(m_pRenderCloudConstantBuffer->m_size >= size);
		m_pRenderCloudConstantBuffer->UpdateBuffer(&bufferData[0], size, 0, viewInfoCount);
		// Code Modification - RT Reflections Sky Cube Skip Unchanged: The sky cube reads view 0 of this upload.
		if (pOutViewParams)
			memcpy(pOutViewParams, &bufferData[0], size);
		// End of Code Modification - RT Reflections Sky Cube Skip Unchanged
	}

	// update constant buffer for temporal reprojection.
	{
		CryStackAllocWithSizeVectorCleared(SReprojectionParam, viewInfoCount, bufferData, CDeviceBufferManager::AlignBufferSizeForStreaming);
		const int32 previousFrameIndex = GetPreviousFrameIndex(gpuCount, context.bStereoMultiGPURendering);

		// if stereo multi-GPU rendering is enabled, this loop fills two constant buffer data for left and right eye.
		for (int32 i = 0; i < viewInfoCount; ++i)
		{
			const auto& viewInfo = viewInfos[i];
			SReprojectionParam& cb = bufferData[i];

			const int32 eyeIndex = context.bStereoMultiGPURendering ? i : curEye;

			const Matrix44 matReproj = VCGetReprojectionMatrix(
			  m_viewMatrix[eyeIndex][previousFrameIndex],
			  m_projMatrix[eyeIndex][previousFrameIndex],
			  viewInfo.viewMatrix,
			  viewInfo.projMatrix);
			const f64 zn = viewInfo.nearClipPlane;
			const f64 zf = viewInfo.farClipPlane;
			const f32 projRatio0 = static_cast<f32>(bReverseDepth ? zn / (zn - zf) : zf / (zf - zn));
			const f32 projRatio1 = static_cast<f32>(bReverseDepth ? zn / (zf - zn) : zn / (zn - zf));
			const f32 fScreenWidth = static_cast<f32>(context.screenWidth);
			const f32 fScreenHeight = static_cast<f32>(context.screenHeight);

			cb.screenSize = Vec4(fScreenWidth, fScreenHeight, 1.0f / fScreenWidth, 1.0f / fScreenHeight);
			cb.reprojectionParams = Vec4(projRatio0, projRatio1, 0.0f, 0.0f);
			// Code Modification - Volumetric Clouds Interleaved Trace: z tells the reprojection which pixel of each quad is fresh.
			if (m_interleavedTraceCode >= 0)
				cb.reprojectionParams.z = static_cast<f32>(m_interleavedTraceCode);
			// End of Code Modification - Volumetric Clouds Interleaved Trace
			cb.reprojectionMatrix = matReproj;
		}

		const auto size = sizeof(SReprojectionParam);
		CRY_ASSERT(m_pReprojectionConstantBuffer->m_size >= size);
		m_pReprojectionConstantBuffer->UpdateBuffer(&bufferData[0], size, 0, viewInfoCount);
	}
}

int32 CVolumetricCloudsStage::GetBufferIndex(const int32 gpuCount, bool bStereoMultiGPURendering) const
{
	int32 bufferIndex;
	if (bStereoMultiGPURendering)
	{
		bufferIndex = m_tick & 0x1;
	}
	else
	{
		bufferIndex = (m_tick / gpuCount) & 0x1;
	}
	return bufferIndex;
}

int32 CVolumetricCloudsStage::GetCurrentFrameIndex() const
{
	return m_tick % MaxFrameNum;
}

int32 CVolumetricCloudsStage::GetPreviousFrameIndex(const int32 gpuCount, bool bStereoMultiGPURendering) const
{
	int32 frameIndex;
	if (bStereoMultiGPURendering)
	{
		frameIndex = max((m_tick - 1) % MaxFrameNum, 0);
	}
	else
	{
		frameIndex = max((m_tick - gpuCount) % MaxFrameNum, 0);
	}
	return frameIndex;
}

bool CVolumetricCloudsStage::AreTexturesValid() const
{
	CD3D9Renderer* const __restrict rd = gcpRendD3D;
	const bool bStereo = rd->IsStereoEnabled();

	bool bDownscaledRTs = CTexture::IsTextureExist(m_pCloudDepthTex)
	                      && CTexture::IsTextureExist(m_pDownscaledMaxTempTex)
	                      && CTexture::IsTextureExist(m_pDownscaledMinTempTex);

	const int eyeNum = bStereo ? MaxEyeNum : 1;
	for (int e = 0; e < eyeNum; ++e)
	{
		for (int i = 0; i < 2; ++i)
		{
			bDownscaledRTs = bDownscaledRTs && CTexture::IsTextureExist(m_pDownscaledMaxTex[e][i]);
			bDownscaledRTs = bDownscaledRTs && CTexture::IsTextureExist(m_pDownscaledMinTex[e][i]);
		}
		bDownscaledRTs = bDownscaledRTs && CTexture::IsTextureExist(m_pScaledPrevDepthTex[e]);
	}

	bool stereoReproj = bStereo && CRenderer::CV_r_VolumetricCloudsStereoReprojection != 0;
	bDownscaledRTs = bDownscaledRTs && (!stereoReproj || CTexture::IsTextureExist(m_pDownscaledLeftEyeTex));

	if (CRenderer::CV_r_VolumetricCloudsPipeline != 0)
	{
		bDownscaledRTs = bDownscaledRTs && CTexture::IsTextureExist(m_pCloudDensityTex);
		bDownscaledRTs = bDownscaledRTs && CTexture::IsTextureExist(m_pCloudShadowTex);
	}

	return (CTexture::IsTextureExist(m_pTexVolCloudShadow) && bDownscaledRTs);
}

void CVolumetricCloudsStage::GenerateCloudBlockerList()
{
	CRenderView* pRenderView = RenderView();
	CRY_ASSERT(pRenderView);

	const auto& blockers = pRenderView->GetCloudBlockers(0);
	auto numBlocker = blockers.size();
	CRY_ASSERT(numBlocker <= CRenderView::MaxCloudBlockerWorldSpaceNum);

	// build blocker list for current frame.
	m_blockerPosArray.SetUse(0);
	m_blockerParamArray.SetUse(0);

	for (auto& blocker : blockers)
	{
		m_blockerPosArray.push_back(Vec4(blocker.position, (float)numBlocker));

		const Vec3& param = blocker.param;
		const float decayStart = param.x;
		const float decayEnd = param.y;
		const float decayDistance = VCGetCloudBlockerDecayDistance(decayStart, decayEnd); // to avoid floating point exception.
		const float invDecayDist = 1.0f / decayDistance;
		const float decayInfluence = param.z;
		const float invDecayInfluence = 1.0f - decayInfluence;
		m_blockerParamArray.push_back(Vec4(invDecayDist, decayStart, decayInfluence, invDecayInfluence));
	}
}

void CVolumetricCloudsStage::GenerateCloudBlockerSSList()
{
	CRenderView* pRenderView = RenderView();
	CRY_ASSERT(pRenderView);

	const auto& blockers = pRenderView->GetCloudBlockers(1);
	CRY_ASSERT(static_cast<int32>(blockers.size()) <= CRenderView::MaxCloudBlockerScreenSpaceNum);

	// build screen space blocker list for current frame.
	m_blockerSSPosArray.SetUse(0);
	m_blockerSSParamArray.SetUse(0);

	for (auto& blocker : blockers)
	{
		m_blockerSSPosArray.push_back(Vec4(blocker.position, 0.0f));

		const Vec3& param = blocker.param;
		const float decayIntensity = clamp_tpl(1.0f - param.z, 0.0f, 1.0f) * 10.0f;
		m_blockerSSParamArray.push_back(Vec4(param.y, decayIntensity, 0.0f, 0.0f));
	}
}
