// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Ray Trace mode of the ocean and water volume reflections, and the ray dispatch it shares with the object RT
// reflections. Member functions of CSvoRenderer declared in D3D_SVO.h, moved here unchanged from D3D_SVO.cpp.

// Code Modification - Ray Tracing File Layout: The water RT reflection code lived in D3D_SVO.cpp; it has its own translation unit now.
#include "StdAfx.h"

#if defined(FEATURE_SVO_GI)

	#include <Cry3DEngine/I3DEngine.h>
	#include <Cry3DEngine/ITimeOfDay.h>
	#include <CrySystem/ICmdLine.h>
	#include "../D3DPostProcess.h"
	#include "../D3D_SVO.h"
	#include "Common/RenderView.h"
	#include "../GraphicsPipeline/TiledLightVolumes.h"
	#include "../GraphicsPipeline/ShadowMap.h"
	#include "../GraphicsPipeline/VolumetricClouds.h"
	#include "../GraphicsPipeline/VolumetricFog.h"
	#include "../GraphicsPipeline/DLSS/StreamlineDLSS.h"
	#include "../GraphicsPipeline/PostAA.h"
	#include "SvoRendererInternal.h"
// End of Code Modification - Ray Tracing File Layout

// Code Modification - Water Reflections: Ray Trace mode of the ocean and water volume reflections.
CTexture* CSvoRenderer::GetWaterReflectionTrace(int family, const CRenderView* pRenderView) const
{
	if (family < 0 || family >= eWaterReflection_Count || !pRenderView)
		return nullptr;
	const SWaterReflectionTrace& trace = m_waterReflectionTrace[family];
	return trace.pOutputView == pRenderView && trace.outputFrame == pRenderView->GetFrameId() && CTexture::IsTextureExist(trace.pResult)
		? trace.pResult.get() : nullptr;
}

void CSvoRenderer::UpdateWaterReflectionRayTrace(CRenderView* pRenderView)
{
	const int threadID = gRenDev->GetRenderThreadID();
	const N3DEngineCommon::SOceanInfo& oceanInfo = gcpRendD3D->m_p3DEngineCommon[threadID].m_OceanInfo;
	const bool requested[eWaterReflection_Count] =
	{
		CRenderer::GetOceanReflectionMode() == CRenderer::eWaterReflectionMode_RayTrace,
		CRenderer::GetWaterVolumeReflectionMode() == CRenderer::eWaterReflectionMode_RayTrace
	};
	const bool visible[eWaterReflection_Count] =
	{
		(oceanInfo.m_nOceanRenderFlags & OCR_OCEANVOLUME_VISIBLE) != 0,
		pRenderView->m_bWaterVolumeRayTracePlane
	};
	const Vec4 planes[eWaterReflection_Count] =
	{
		Vec4(0.0f, 0.0f, 1.0f, oceanInfo.m_fWaterLevel),
		pRenderView->m_waterVolumeRayTracePlane
	};

	// Same readiness rule as the opaque ray traced reflections; without it the water keeps its cubemap and SSR.
	const bool bSceneReady = m_texInfo.pTexTree || m_texInfo.pProbeGILights || m_texInfo.bDiffuseGIOff;
	const bool bCanTrace = m_bvhGpu.bReady && m_pShader && e_svoTI_Active && e_svoTI_Apply && e_svoRender
		&& !m_texInfo.bSvoFreeze && bSceneReady;

	m_bWaterReflectionShaderWaiting = false; // Code Modification - Water Reflections RT Prewarm
	for (int family = 0; family < eWaterReflection_Count; ++family)
	{
		if (!requested[family])
		{
			// The mode is off: nothing of it stays allocated.
			if (m_waterReflectionTrace[family].pPasses || m_waterReflectionTrace[family].pResult)
				m_waterReflectionTrace[family] = SWaterReflectionTrace();
			continue;
		}
		if (bCanTrace && visible[family])
		{
			PROFILE_LABEL_SCOPE("TI_WATER_RT");
			// Code Modification - Water Reflections RT Shared: the shared hits when the object search carried them, otherwise the own ray pass.
			const bool bSharedFamily = m_waterReflectionShared.bActive
				&& (family == eWaterReflection_Ocean ? m_waterReflectionShared.mask.y : m_waterReflectionShared.mask.z) > 0.5f;
			// Code Modification - Water Reflections RT Prewarm: A visible water surface whose trace did not shade is waiting for its
			// shader; the prewarm then holds its next submission, so the water's own permutation is not queued behind opaque variants.
			bool bShaded = bSharedFamily && ShadeWaterReflectionShared(pRenderView, family, m_waterReflectionShared.planes[family]);
			if (!bShaded)
				bShaded = TraceWaterReflection(pRenderView, family, planes[family]);
			m_bWaterReflectionShaderWaiting |= !bShaded;
			// End of Code Modification - Water Reflections RT Prewarm
			// End of Code Modification - Water Reflections RT Shared
		}
	}
}

bool CSvoRenderer::TraceWaterReflection(CRenderView* pRenderView, int family, const Vec4& plane)
{
	SWaterReflectionTrace& trace = m_waterReflectionTrace[family];
	auto pPipeline = pRenderView->GetGraphicsPipeline();
	if (!trace.pPasses || trace.pPasses->currentKey != pPipeline->GetKey())
		trace.pPasses = stl::make_unique<SSvoPrimitivePasses>(pPipeline.get());

	const bool bOcean = family == eWaterReflection_Ocean;
	const float scale = clamp_tpl(bOcean ? CRenderer::CV_r_oceanreflections_rt_resolution_scale : CRenderer::CV_r_watervolumereflections_rt_resolution_scale, 0.25f, 1.0f);
	const int geometry = clamp_tpl(bOcean ? CRenderer::CV_r_oceanreflections_rt_geometry : CRenderer::CV_r_watervolumereflections_rt_geometry, 0, 2);
	const int shadows = bOcean ? CRenderer::CV_r_oceanreflections_rt_shadows : CRenderer::CV_r_watervolumereflections_rt_shadows;
	const int gi = clamp_tpl(bOcean ? CRenderer::CV_r_oceanreflections_rt_gi : CRenderer::CV_r_watervolumereflections_rt_gi, 0, 2);

	const Vec2i screenResolution(pRenderView->GetRenderResolution());
	const int width = max(int(screenResolution.x * scale), 1);
	const int height = max(int(screenResolution.y * scale), 1);
	const char* prefix = bOcean ? "$WaterReflectionTraceOcean" : "$WaterReflectionTraceVolume";
	const auto name = [prefix](const char* suffix) { return stack_string(prefix) + suffix; };
	CheckCreateUpdateRT(trace.pResult, width, height, eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP, name("Result").c_str());
	if (!CTexture::IsTextureExist(trace.pResult))
		return false;

	// Geometry 0 is sky only: no ray is searched, the shading pass lights every miss with the sky and fog.
	const bool bSearch = geometry > 0;
	if (bSearch)
	{
		// Full float precision: the search and the shading pass must agree on the ray to the last bit.
		CheckCreateUpdateRT(trace.pOrigin, width, height, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP, name("Origin").c_str());
		CheckCreateUpdateRT(trace.pDirection, width, height, eTF_R32G32B32A32F, eTT_2D, FT_STATE_CLAMP, name("Direction").c_str());
		// Written by the hardware search with unordered access, or by the software search as render targets.
		_smart_ptr<CTexture>* hitTargets[2] = { &trace.pHit, &trace.pIds };
		const ETEX_Format hitFormats[2] = { eTF_R32G32B32A32F, eTF_R32G32F };
		const char* hitNames[2] = { "Hit", "Ids" };
		for (int i = 0; i < 2; ++i)
		{
			_smart_ptr<CTexture>& pTarget = *hitTargets[i];
			if (!CTexture::IsTextureExist(pTarget) || pTarget->GetWidth() != width || pTarget->GetHeight() != height)
				pTarget = CTexture::GetOrCreateRenderTargetPtr(name(hitNames[i]).c_str(), width, height, Clr_Unknown, eTT_2D,
					FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_UNORDERED_ACCESS, hitFormats[i]);
		}
		if (!CTexture::IsTextureExist(trace.pOrigin) || !CTexture::IsTextureExist(trace.pDirection)
		    || !CTexture::IsTextureExist(trace.pHit) || !CTexture::IsTextureExist(trace.pIds))
			return false;
	}

	m_bTracingWaterReflection = true;
	m_waterReflectionPlane = plane;
	m_waterReflectionSettings = Vec4(float(geometry), bSearch ? 1.0f : 0.0f, float(gi), shadows > 0 ? 1.0f : 0.0f);
	m_bWaterReflectionHitMaterial = (bOcean ? CRenderer::CV_r_oceanreflections_rt_hit_material : CRenderer::CV_r_watervolumereflections_rt_hit_material) > 0; // Code Modification - Water Reflections RT Hit Material
	m_pPasses.swap(trace.pPasses);

	bool bShaded = false;
	if (bSearch)
	{
		bool bSearched = false;
		{
			PROFILE_LABEL_SCOPE("TI_WATER_RT_RAYGEN");
			bSearched = BvhReflectionShadePass(m_pPasses->m_passBvhRayGen, "WaterReflectionRayGenPass", trace.pOrigin, trace.pDirection, nullptr, nullptr, true);
		}
		if (bSearched)
		{
			bool bHardware = false;
#if (CRY_RENDERER_DIRECT3D >= 120)
			if (e_svoTI_BVH_Backend == 1 && InitBvhHardware() && !m_bvhHardwareScene.IsPrebuildPending())
			{
				// The sun is light 0 of the voxel lighting when its radius says "directional", as for the opaque reflections.
				Vec3 vSunDirection(0.0f, 0.0f, 1.0f);
				if (m_arrLightsStatic.Count() && m_arrLightsStatic[0].vPosR.w > 2000.0f)
				{
					const Vec3 vCameraPos = pRenderView->GetCamera(CCamera::eEye_Left).GetPosition();
					vSunDirection = (Vec3(m_arrLightsStatic[0].vPosR.x, m_arrLightsStatic[0].vPosR.y, m_arrLightsStatic[0].vPosR.z) - vCameraPos).GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
				}
				bHardware = BvhHardwareTrace(trace.pOrigin, trace.pDirection, trace.pHit, trace.pIds, vSunDirection);
			}
#endif
			// Direct3D 11, the software backend, or a hardware search that could not run this frame.
			if (!bHardware)
			{
				PROFILE_LABEL_SCOPE("TI_WATER_RT_SW_SEARCH");
				m_bBvhSoftwareSplitTrace = true;
				bSearched = BvhReflectionShadePass(m_pPasses->m_passBvhTraceRays, "BvhReflectionTraceRaysPass", trace.pHit, trace.pIds, trace.pOrigin, trace.pDirection);
				m_bBvhSoftwareSplitTrace = false;
			}
		}
		if (bSearched)
		{
			PROFILE_LABEL_SCOPE("TI_WATER_RT_HIT_LIGHTING");
			bShaded = BvhReflectionShadePass(m_pPasses->m_passBvhShadeHardware, "WaterReflectionShadePass", trace.pResult, nullptr, trace.pHit, trace.pIds);
		}
	}
	else
	{
		PROFILE_LABEL_SCOPE("TI_WATER_RT_SKY");
		// The hit slots are declared by the shader but not read without a search.
		bShaded = BvhReflectionShadePass(m_pPasses->m_passBvhShadeHardware, "WaterReflectionShadePass", trace.pResult, nullptr,
			CRendererResources::s_ptexBlack, CRendererResources::s_ptexBlack);
	}

	m_pPasses.swap(trace.pPasses);
	m_bTracingWaterReflection = false;

	if (bShaded)
	{
		trace.pOutputView = pRenderView;
		trace.outputFrame = pRenderView->GetFrameId();
	}
	return bShaded;
}
// End of Code Modification - Water Reflections

// Code Modification - Water Reflections RT Shared: Shared ray dispatch of the object RT reflections and the water Ray Trace mode.
void CSvoRenderer::PrepareWaterReflectionShared(CRenderView* pRenderView)
{
	SWaterReflectionShared& shared = m_waterReflectionShared;
	shared.bActive = false;
	shared.mask = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
	shared.pHit = nullptr;
	shared.pIds = nullptr;
	shared.pHitView = nullptr;
	shared.hitFrame = -1;
	// Only the main view carries water rays; the planar capture and other recursive views trace their own scene.
	if (m_bTracingWaterVolume || pRenderView->IsRecursive())
		return;

	const int threadID = gRenDev->GetRenderThreadID();
	const N3DEngineCommon::SOceanInfo& oceanInfo = gcpRendD3D->m_p3DEngineCommon[threadID].m_OceanInfo;
	// Geometry 0 (sky only) searches nothing, so it keeps its own cheap pass.
	const bool bOcean = CRenderer::GetOceanReflectionMode() == CRenderer::eWaterReflectionMode_RayTrace
		&& CRenderer::CV_r_oceanreflections_rt_shared > 0 && CRenderer::CV_r_oceanreflections_rt_geometry > 0
		&& (oceanInfo.m_nOceanRenderFlags & OCR_OCEANVOLUME_VISIBLE) != 0;
	const bool bVolume = CRenderer::GetWaterVolumeReflectionMode() == CRenderer::eWaterReflectionMode_RayTrace
		&& CRenderer::CV_r_watervolumereflections_rt_shared > 0 && CRenderer::CV_r_watervolumereflections_rt_geometry > 0
		&& pRenderView->m_bWaterVolumeRayTracePlane;
	shared.planes[eWaterReflection_Ocean] = Vec4(0.0f, 0.0f, 1.0f, oceanInfo.m_fWaterLevel);
	shared.planes[eWaterReflection_WaterVolume] = pRenderView->m_waterVolumeRayTracePlane;
	shared.mask = Vec4(1.0f, bOcean ? 1.0f : 0.0f, bVolume ? 1.0f : 0.0f, -1.0f);
	shared.bActive = bOcean || bVolume;
}

void CSvoRenderer::RecordWaterReflectionSharedHits(CTexture* pHit, CTexture* pIds)
{
	if (!m_waterReflectionShared.bActive || m_bTracingWaterReflection || m_bTracingWaterVolume)
		return;
	m_waterReflectionShared.pHit = pHit;
	m_waterReflectionShared.pIds = pIds;
	m_waterReflectionShared.pHitView = RenderView();
	m_waterReflectionShared.hitFrame = RenderView() ? RenderView()->GetFrameId() : -1;
}

// Lights the water hits of the shared search. The water shading pass rebuilds the same ray as the ray generation (same
// plane constant, same pixel, same trace resolution) and skips the pixels another plane or the objects own.
bool CSvoRenderer::ShadeWaterReflectionShared(CRenderView* pRenderView, int family, const Vec4& plane)
{
	const SWaterReflectionShared& shared = m_waterReflectionShared;
	if (!shared.bActive || shared.pHitView != pRenderView || shared.hitFrame != pRenderView->GetFrameId()
	    || !CTexture::IsTextureExist(shared.pHit) || !CTexture::IsTextureExist(shared.pIds))
		return false;

	SWaterReflectionTrace& trace = m_waterReflectionTrace[family];
	auto pPipeline = pRenderView->GetGraphicsPipeline();
	if (!trace.pPasses || trace.pPasses->currentKey != pPipeline->GetKey())
		trace.pPasses = stl::make_unique<SSvoPrimitivePasses>(pPipeline.get());

	const bool bOcean = family == eWaterReflection_Ocean;
	const int geometry = clamp_tpl(bOcean ? CRenderer::CV_r_oceanreflections_rt_geometry : CRenderer::CV_r_watervolumereflections_rt_geometry, 0, 2);
	const int shadows = bOcean ? CRenderer::CV_r_oceanreflections_rt_shadows : CRenderer::CV_r_watervolumereflections_rt_shadows;
	const int gi = clamp_tpl(bOcean ? CRenderer::CV_r_oceanreflections_rt_gi : CRenderer::CV_r_watervolumereflections_rt_gi, 0, 2);

	// The result has the size of the object trace; the water stage resolve samples it by UV.
	CheckCreateUpdateRT(trace.pResult, shared.pHit->GetWidth(), shared.pHit->GetHeight(), eTF_R16G16B16A16F, eTT_2D, FT_STATE_CLAMP,
		bOcean ? "$WaterReflectionTraceOceanResult" : "$WaterReflectionTraceVolumeResult");
	if (!CTexture::IsTextureExist(trace.pResult))
		return false;
	// The own ray targets are not used while shared.
	trace.pOrigin = nullptr;
	trace.pDirection = nullptr;
	trace.pHit = nullptr;
	trace.pIds = nullptr;

	m_bTracingWaterReflection = true;
	m_waterReflectionSharedFamily = family;
	m_waterReflectionPlane = plane;
	m_waterReflectionSettings = Vec4(float(geometry), 1.0f, float(gi), shadows > 0 ? 1.0f : 0.0f);
	m_bWaterReflectionHitMaterial = (bOcean ? CRenderer::CV_r_oceanreflections_rt_hit_material : CRenderer::CV_r_watervolumereflections_rt_hit_material) > 0; // Code Modification - Water Reflections RT Hit Material
	m_pPasses.swap(trace.pPasses);
	bool bShaded;
	{
		PROFILE_LABEL_SCOPE("TI_WATER_RT_SHARED_HIT_LIGHTING");
		bShaded = BvhReflectionShadePass(m_pPasses->m_passBvhShadeHardware, "WaterReflectionShadePass", trace.pResult, nullptr, shared.pHit, shared.pIds);
	}
	m_pPasses.swap(trace.pPasses);
	m_waterReflectionSharedFamily = -1;
	m_bTracingWaterReflection = false;

	if (bShaded)
	{
		trace.pOutputView = pRenderView;
		trace.outputFrame = pRenderView->GetFrameId();
	}
	return bShaded;
}
// End of Code Modification - Water Reflections RT Shared

// Code Modification - Ray Tracing File Layout: Closes the FEATURE_SVO_GI guard opened at the top of this file.
#endif
// End of Code Modification - Ray Tracing File Layout
