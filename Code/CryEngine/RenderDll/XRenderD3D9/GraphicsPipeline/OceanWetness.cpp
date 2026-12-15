// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Ocean Wetness: Whole file is new, see OceanWetness.h for the purpose.
#include "StdAfx.h"
#include "OceanWetness.h"

#include "XRenderD3D9/DriverD3D.h"

namespace
{
// Cells of 25 cm: fine enough for the wet line on a beach.
// Code Modification - Ocean Wetness Reach: The map covers 256 m around the camera (was 128 m, 1 MB), so beaches
// further away get wet too instead of keeping a fixed level without waves; 4 MB, four times the cells to update.
const int   kWetnessMapSize = 1024;
// End of Code Modification - Ocean Wetness Reach
const float kWetnessMapCellSize = 0.25f;
// Must match [numthreads] in OceanWetnessUpdate.cfx.
const uint32 kWetnessMapThreadGroupSize = 8;
const uint32 kWetnessTextureFlags = FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_UNORDERED_ACCESS;

// Speed at which the wet line sinks once the water is gone: wet sand, rock and carried objects dry within a few tens
// of seconds (the water visibly runs down); characters a little faster, so the water is seen running down their
// clothes as they walk out of the sea.
// Code Modification - Ocean Wetness Reach: Sand stays wet up to the line of the largest waves of a set, which arrive
// about a minute apart, so the wet band is as wide as on a real beach instead of only where the last wave reached.
const float kWetnessMapDryingSpeed = 0.005f;
// End of Code Modification - Ocean Wetness Reach
const float kWetnessActorDryingSpeed = 0.03f;
// Water clings a little above the surface it reached, and much more where the waves break into whitewater.
const float kWetnessSurfaceMargin = 0.08f;
const float kWetnessWhitewaterMargin = 0.6f;
// The swash wets the ground slightly ahead of the visible front of the wave.
const float kWetnessRunAheadDistance = 0.75f;
// Soft top of the wet area (m), so the line reads as damp fading into dry instead of a hard edge.
// Code Modification - Ocean Wetness Reach: Wider damp fade above the wet line, as sand draws water up from below.
const float kWetnessWetBand = 0.3f;
// End of Code Modification - Ocean Wetness Reach
// After this long without an ocean even the highest wet line has dried; the stage then stops all its work.
const float kWetnessWetLifetime = 600.0f;
// Characters keep their bounds a little larger, so hands, hair and held items fall inside them.
const float kWetnessActorBoundsMargin = 0.25f;
}

COceanWetnessStage::COceanWetnessStage(CGraphicsPipeline& graphicsPipeline)
	: CGraphicsPipelineStage(graphicsPipeline)
	, m_passCopyGBufferNormal(&graphicsPipeline)
	, m_passCopyGBufferSpecular(&graphicsPipeline)
	, m_passCopyGBufferDiffuse(&graphicsPipeline)
	, m_passWetness(&graphicsPipeline)
{
}

COceanWetnessStage::~COceanWetnessStage()
{
	Destroy();
}

void COceanWetnessStage::Init()
{
	// Resources are created on the first frame that needs them, so a disabled stage allocates nothing.
}

void COceanWetnessStage::Destroy()
{
	m_pPassMap.reset();
	m_pPassActors.reset();
	m_pWetMap = nullptr;
	m_pActorState = nullptr;
	m_pUpdateShader = nullptr;
	m_pWetnessShader = nullptr;
	m_constants.Clear();
	m_source = SOceanSource();
	m_sourceFrameId = -1;
	m_lastSourceTime = -1.0f;
	m_lastUpdateTime = -1.0f;
	m_bMapValid = false;
	m_bResourcesReady = false;
}

void COceanWetnessStage::OnCVarsChanged(const CCVarUpdateRecorder& cvarUpdater)
{
	if (CRendererCVars::CV_r_OceanWetness <= 0 && (m_pWetMap || m_pPassMap))
		Destroy();
}

void COceanWetnessStage::Update()
{
	m_actors = RenderView()->GetOceanWetnessActors();
}

void COceanWetnessStage::SetOceanSource(const SOceanSource& source)
{
	// Reflection views compile the same ocean again; the main view's data is the same, so keeping any is fine.
	m_source = source;
	m_sourceFrameId = gRenDev->GetRenderFrameID();
}

bool COceanWetnessStage::PrepareResources()
{
	if (m_bResourcesReady)
		return true;

	const auto prepare = [](_smart_ptr<CTexture>& pTexture, const char* szName, int width, int height, ETEX_Format format) -> bool
	{
		if (!pTexture)
			pTexture = CTexture::GetOrCreateTextureObjectPtr(szName, 0, 0, 0, eTT_2D, kWetnessTextureFlags, eTF_Unknown);
		if (!pTexture)
			return false;
		if (!CTexture::IsTextureExist(pTexture) || pTexture->GetWidth() != width || pTexture->GetHeight() != height)
			pTexture->Create2DTexture(width, height, 1, kWetnessTextureFlags, nullptr, format);
		return CTexture::IsTextureExist(pTexture) && !(pTexture->GetFlags() & FT_FAILED);
	};
	if (!prepare(m_pWetMap, "$OceanWetnessMap", kWetnessMapSize, kWetnessMapSize, eTF_R32F)
	    || !prepare(m_pActorState, "$OceanWetnessActors", 2 * SOceanWetnessActor::MaxActors, 1, eTF_R32F))
		return false;

	m_pUpdateShader = gcpRendD3D.m_cEF.mfForName("OceanWetnessUpdate", EF_SYSTEM, 0, 0);
	m_pWetnessShader = gcpRendD3D.m_cEF.mfForName("OceanWetness", EF_SYSTEM, 0, 0);
	m_pPassMap.reset(new CComputeRenderPass(&m_graphicsPipeline));
	m_pPassMap->SetLabel("OCEAN_WETNESS_MAP");
	m_pPassActors.reset(new CComputeRenderPass(&m_graphicsPipeline));
	m_pPassActors->SetLabel("OCEAN_WETNESS_ACTORS");

	m_bMapValid = false;
	m_bResourcesReady = true;
	return true;
}

bool COceanWetnessStage::RunCompute(CComputeRenderPass& pass)
{
	CDeviceCommandListRef commandList = GetDeviceObjectFactory().GetCoreCommandList();
	pass.PrepareResourcesForUse(commandList);
	if (!pass.IsReadyToDispatch())
		return false;
	pass.Execute(commandList);
	return true;
}

void COceanWetnessStage::Execute()
{
	FUNCTION_PROFILER_RENDERER();

	const float now = m_graphicsPipeline.GetAnimationTime().GetSeconds();
	const int frameId = gRenDev->GetRenderFrameID();
	const bool bOcean = m_sourceFrameId >= 0 && frameId - m_sourceFrameId <= 2;
	if (m_lastSourceTime > now || m_lastUpdateTime > now)
	{
		// The animation clock went back (level load): everything starts dry again.
		m_lastSourceTime = -1.0f;
		m_lastUpdateTime = -1.0f;
		m_bMapValid = false;
	}
	if (bOcean)
		m_lastSourceTime = now;
	// Levels without an ocean, or long after the camera left it, do no work at all.
	if (m_lastSourceTime < 0.0f || now - m_lastSourceTime > kWetnessWetLifetime)
		return;

	if (!PrepareResources())
		return;

	PROFILE_LABEL_SCOPE("OCEAN_WETNESS");

	const auto& viewInfo = GetCurrentViewInfo();
	const Vec3 cameraPos = viewInfo.cameraOrigin;
	const float elapsed = m_lastUpdateTime >= 0.0f ? clamp_tpl(now - m_lastUpdateTime, 0.0f, 1.0f) : 0.0f;
	m_lastUpdateTime = now;

	// The map scrolls with the camera in whole cells and is addressed toroidally, so cells that stay inside the
	// window keep their value and only the cells entering it are cleared.
	const Vec2i previousMin = m_windowMin;
	m_windowMin = Vec2i(int(floorf(cameraPos.x / kWetnessMapCellSize)) - kWetnessMapSize / 2, int(floorf(cameraPos.y / kWetnessMapCellSize)) - kWetnessMapSize / 2);

	const int actorCount = min(int(m_actors.size()), int(SOceanWetnessActor::MaxActors));
	const SOceanSource& source = m_source;
	const float shoreTime = source.shoreWaveParams[3].x > 0.5f ? source.shoreWaveParams[3].y : now;

	SConstants& constants = *m_constants.operator->();
	constants.grid = Vec4(float(kWetnessMapSize), kWetnessMapCellSize, elapsed, m_bMapValid ? 0.0f : 1.0f);
	constants.window = Vec4(float(m_windowMin.x), float(m_windowMin.y), float(previousMin.x), float(previousMin.y));
	constants.timing = Vec4(shoreTime, kWetnessMapDryingSpeed, kWetnessActorDryingSpeed, bOcean ? 1.0f : 0.0f);
	constants.splash = Vec4(kWetnessSurfaceMargin, kWetnessWhitewaterMargin, kWetnessRunAheadDistance, float(actorCount));
	constants.oceanParams0 = source.oceanParams0;
	constants.oceanParams1 = source.oceanParams1;
	constants.shoreField = source.pShoreField ? source.shoreFieldParams : Vec4(ZERO);
	// Code Modification - Ocean Shore Swash: One more constant, the swash and wave sets.
	for (int i = 0; i < 5; ++i)
		constants.shoreWave[i] = source.shoreWaveParams[i];
	// End of Code Modification - Ocean Shore Swash
	constants.localSim0 = source.pLocalSim ? source.localSimParams0 : Vec4(ZERO);
	constants.localSim1 = source.pLocalSim ? source.localSimParams1 : Vec4(ZERO);
	constants.camera = Vec4(cameraPos.x, cameraPos.y, now, source.bFFT ? 1.0f : 0.0f);
	for (int i = 0; i < actorCount; ++i)
	{
		const SOceanWetnessActor& actor = m_actors[i];
		constants.actors[4 * i] = Vec4(actor.boundsMin, float(actor.slot));
		constants.actors[4 * i + 1] = Vec4(actor.boundsMax, float(actor.start));
		constants.actors[4 * i + 2] = Vec4(actor.previousMin, actor.bCharacter ? 1.0f : 0.0f);
		constants.actors[4 * i + 3] = Vec4(actor.previousMax, 0.0f);
	}
	if (m_constants.IsDeviceBufferAllocated())
		m_constants.CopyToDevice();
	else
		m_constants.CreateDeviceBuffer();
	CConstantBuffer* pConstants = m_constants.GetDeviceConstantBuffer().get();

	// The breaker reshapes the surface a lot, so the update follows it with the same permutation the ocean uses.
	const uint64 computeMask = (bOcean && source.bBreaker) ? g_HWSR_MaskBit[HWSR_SAMPLE6] : 0;
	CTexture* pDisplacement = source.bFFT ? CRendererResources::s_ptexWaterOcean : CRendererResources::s_ptexBlack;
	CTexture* pShoreField = source.pShoreField ? source.pShoreField.get() : CRendererResources::s_ptexBlack;
	CTexture* pLocalSim = source.pLocalSim ? source.pLocalSim.get() : CRendererResources::s_ptexBlack;
	for (CComputeRenderPass* pPass : { m_pPassMap.get(), m_pPassActors.get() })
	{
		pPass->SetTexture(0, pDisplacement);
		pPass->SetTexture(45, pShoreField);
		pPass->SetTexture(46, pLocalSim);
		pPass->SetSampler(0, EDefaultSamplerStates::BilinearWrap);
		pPass->SetSampler(5, EDefaultSamplerStates::BilinearClamp);
		pPass->SetInlineConstantBuffer(8, pConstants);
	}
	m_pPassMap->SetTechnique(m_pUpdateShader, CCryNameTSCRC("OceanWetnessMap"), computeMask);
	m_pPassMap->SetOutputUAV(0, m_pWetMap);
	m_pPassMap->SetDispatchSize(kWetnessMapSize / kWetnessMapThreadGroupSize, kWetnessMapSize / kWetnessMapThreadGroupSize, 1);
	m_pPassActors->SetTechnique(m_pUpdateShader, CCryNameTSCRC("OceanWetnessActors"), computeMask);
	m_pPassActors->SetOutputUAV(1, m_pActorState);
	// An object that just moved starts with the wetness of the place it left, read from the map.
	m_pPassActors->SetTexture(1, m_pWetMap);
	m_pPassActors->SetSampler(1, EDefaultSamplerStates::BilinearWrap);
	m_pPassActors->SetDispatchSize(1, 1, 1);

	if (RunCompute(*m_pPassMap))
		m_bMapValid = true;
	if (actorCount > 0)
		RunCompute(*m_pPassActors);
	if (!m_bMapValid && actorCount == 0)
		return;

	// The GBuffer is rewritten in full (albedo and smoothness share encoded channels), so it is read from copies.
	m_passCopyGBufferNormal.Execute(m_graphicsPipelineResources.m_pTexSceneNormalsMap, m_graphicsPipelineResources.m_pTexSceneNormalsBent);
	m_passCopyGBufferSpecular.Execute(m_graphicsPipelineResources.m_pTexSceneSpecular, m_graphicsPipelineResources.m_pTexSceneSpecularTmp[0]);
	m_passCopyGBufferDiffuse.Execute(m_graphicsPipelineResources.m_pTexSceneDiffuse, m_graphicsPipelineResources.m_pTexSceneDiffuseTmp);

	CTexture* pDepthStencilTex = RenderView()->GetDepthTarget();
	auto& pass = m_passWetness;
	if (pass.IsDirty(pDepthStencilTex->GetID()))
	{
		pass.SetPrimitiveFlags(CRenderPrimitive::eFlags_ReflectShaderConstants_PS);
		pass.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
		pass.SetTechnique(m_pWetnessShader, CCryNameTSCRC("OceanWetnessGBuffer"), 0);
		pass.SetState(GS_NODEPTHTEST);

		pass.SetRenderTarget(0, m_graphicsPipelineResources.m_pTexSceneNormalsMap);
		pass.SetRenderTarget(1, m_graphicsPipelineResources.m_pTexSceneSpecular);
		pass.SetRenderTarget(2, m_graphicsPipelineResources.m_pTexSceneDiffuse);

		pass.SetTexture(0, m_graphicsPipelineResources.m_pTexLinearDepth);
		pass.SetTexture(1, m_graphicsPipelineResources.m_pTexSceneNormalsBent);
		pass.SetTexture(2, m_graphicsPipelineResources.m_pTexSceneSpecularTmp[0]);
		pass.SetTexture(3, m_graphicsPipelineResources.m_pTexSceneDiffuseTmp);
		pass.SetTexture(4, m_pWetMap);
		pass.SetTexture(5, m_pActorState);
		pass.SetTexture(9, pDepthStencilTex, SResourceView::eSRV_StencilOnly);

		pass.SetSampler(0, EDefaultSamplerStates::PointClamp);
		pass.SetSampler(1, EDefaultSamplerStates::BilinearWrap);

		// Used by EncodeGBuffer().
		pass.SetTexture(30, CRendererResources::s_ptexNormalsFitting);
		pass.SetSampler(9, EDefaultSamplerStates::PointClamp);

		pass.SetRequirePerViewConstantBuffer(true);
	}

	pass.BeginConstantUpdate();
	const float halfWindow = 0.5f * kWetnessMapSize * kWetnessMapCellSize;
	const Vec2 windowCentre((m_windowMin.x + 0.5f * kWetnessMapSize) * kWetnessMapCellSize, (m_windowMin.y + 0.5f * kWetnessMapSize) * kWetnessMapCellSize);
	static CCryNameR mapParamsName("g_WetMapParams");
	pass.SetConstant(mapParamsName, Vec4(1.0f / (kWetnessMapSize * kWetnessMapCellSize), windowCentre.x, windowCentre.y, halfWindow));
	// Outside the map, far from the camera, only the calm water level is known.
	static CCryNameR wetParamsName("g_WetParams");
	const float outsideLevel = bOcean ? source.oceanParams1.w + kWetnessSurfaceMargin : -1000.0f;
	static CCryNameR actorsName("g_WetActors");
	// Code Modification - Ocean Wetness Object Ground: A third constant per actor holds its ground height.
	Vec4 actors[3 * SOceanWetnessActor::MaxActors];
	// End of Code Modification - Ocean Wetness Object Ground
	// Objects resting where they gathered their wetness are drawn by the map alone, so they look as before; once moved,
	// their own level travels with them.
	int drawnCount = 0;
	for (int i = 0; i < actorCount; ++i)
	{
		const SOceanWetnessActor& actor = m_actors[i];
		if (!actor.bCharacter && !actor.bDisplaced)
			continue;
		// Objects are told apart from characters by a slot code above MaxActors.
		// Code Modification - Ocean Wetness Object Ground: Three constants per actor.
		actors[3 * drawnCount] = Vec4(actor.boundsMin - Vec3(kWetnessActorBoundsMargin), float(actor.slot + (actor.bCharacter ? 0 : 2 * SOceanWetnessActor::MaxActors)));
		actors[3 * drawnCount + 1] = Vec4(actor.boundsMax + Vec3(kWetnessActorBoundsMargin), actor.boundsMin.z);
		actors[3 * drawnCount + 2] = Vec4(actor.groundHeight, 0.0f, 0.0f, 0.0f);
		// End of Code Modification - Ocean Wetness Object Ground
		++drawnCount;
	}
	for (int i = 3 * drawnCount; i < 3 * int(SOceanWetnessActor::MaxActors); ++i) // Code Modification - Ocean Wetness Object Ground
		actors[i] = Vec4(ZERO);
	pass.SetConstant(wetParamsName, Vec4(kWetnessWetBand, float(drawnCount), outsideLevel, m_bMapValid ? 1.0f : 0.0f));
	pass.SetConstantArray(actorsName, actors, 3 * SOceanWetnessActor::MaxActors); // Code Modification - Ocean Wetness Object Ground

	pass.Execute();
}
// End of Code Modification - Ocean Wetness
