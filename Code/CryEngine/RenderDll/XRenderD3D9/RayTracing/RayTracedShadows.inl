// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - RT Sun Shadows: Ray traced sun visibility for the shadow mask (r_ShadowsSunMode 2). Included by
// D3D_SVO.cpp after the AO host, whose helpers (RayTracedAO::TextureResource, ViewFormat) it uses.
//
// Per frame, with the passes of SvoBvhHardwareShadow.hlsl (pass slots of CSvoBvhHardwareAOPass):
//   Trace     (ePass_Trace)     one hard ray toward the sun centre per traced pixel, 8x8 tile classification, max hit distance;
//                               a second dispatch refines the remaining pixels of mixed tiles at half resolution
//   Blocker   (ePass_Temporal)  per pixel penumbra radius from the hit distances around it; only where lit and shadowed meet
//   Filter    (ePass_Filter)    separable depth and normal aware blur with that radius, horizontal then vertical
//   Composite (ePass_Composite) joint bilateral upsample, range weight and the distance the scene is complete along the sun ray
// Deterministic: no frame noise and no history, so the result is stable, moving occluders leave no trail and the mode switches
// at once. Any r_ShadowsSunMode other than 2 returns before allocating or dispatching anything.

bool CSvoRenderer::IsRayTracedSunShadowRequested()
{
	return CRendererCVars::CV_r_ShadowsSunMode == 2;
}

#if (CRY_RENDERER_DIRECT3D >= 120)
namespace RayTracedSunShadow
{
// Mirrors cbuffer SRtShadowConstants of SvoBvhHardwareShadow.hlsl.
struct SConstants
{
	Vec4   screenToWorld[3];
	Vec4   cameraPos;      // w far clip
	uint32 sizes[4];       // xy full resolution, zw traced resolution
	uint32 params0[4];     // x full resolution trace, y instance mask without terrain, zw tile count
	Vec4   params1;        // x minimum ray offset, y ray length, z longest terrain ray start, w tan of the sun half angle
	Vec4   sunDirection;   // xyz toward the sun
	Vec4   params2;        // x pixels per radian, y traced range, z fade width, w radius of the complete scene
	Vec4   params3;        // x partial scene coverage, y maximum ray offset (m), z terrain grid step (m)
};
static_assert(sizeof(SConstants) <= CSvoBvhHardwareAOPass::kConstantSize, "constants exceed the upload slot");

const char* const kPrewarmName = "RT sun shadow DXR passes";
const char* const kShaderFiles[CSvoBvhHardwareAOPass::ePass_Count] =
{
	"%ENGINE%/Shaders/HWScripts/SvoBvhHardwareShadowTrace.cso",
	"%ENGINE%/Shaders/HWScripts/SvoBvhHardwareShadowBlocker.cso",   // ePass_Temporal slot
	"%ENGINE%/Shaders/HWScripts/SvoBvhHardwareShadowFilter.cso",
	"%ENGINE%/Shaders/HWScripts/SvoBvhHardwareShadowComposite.cso",
};
const uint32 kTileSize = 8;
// Longest start of the terrain ray; the shader shortens it when the sun rises steeply over the receiver.
const float kTerrainRayStart = 8.0f;

// FNV-1a over the camera, its basis and the size: a traced mask belongs to one view.
uint32 HashView(const Vec3& cameraPos, const Matrix34& screenToWorld, int width, int height)
{
	uint32 hash = 2166136261u;
	auto mix = [&hash](const void* pData, size_t size)
	{
		const uint8* p = static_cast<const uint8*>(pData);
		for (size_t i = 0; i < size; ++i)
			hash = (hash ^ p[i]) * 16777619u;
	};
	mix(&cameraPos, sizeof(cameraPos));
	mix(&screenToWorld, sizeof(screenToWorld));
	mix(&width, sizeof(width));
	mix(&height, sizeof(height));
	return hash;
}
}

void CSvoRenderer::UpdateRayTracedSunShadowPrewarm(bool bRequested)
{
	if (m_bRtShadowPassReady || m_bRtShadowPassFailed)
		return;

	const EBackgroundShaderWorkState state = GetBackgroundShaderWorkState(RayTracedSunShadow::kPrewarmName);
	if (state == eBackgroundShaderWork_NotQueued)
	{
		if (!bRequested)
			return;
		ID3D12Device* pDevice = GetDeviceObjectFactory().GetDX12Device()->GetD3D12Device();
		CSvoBvhHardwareAOPass* pPass = &m_rtShadowPass;
		QueueBackgroundShaderWork(RayTracedSunShadow::kPrewarmName, [pDevice, pPass](const volatile bool*, std::string& error)
		{
			std::vector<uint8> bytecode[CSvoBvhHardwareAOPass::ePass_Count];
			const void* pBytecode[CSvoBvhHardwareAOPass::ePass_Count] = {};
			size_t sizes[CSvoBvhHardwareAOPass::ePass_Count] = {};
			for (int i = 0; i < CSvoBvhHardwareAOPass::ePass_Count; ++i)
			{
				CCryFile file;
				if (!file.Open(RayTracedSunShadow::kShaderFiles[i], "rb"))
				{
					error = string().Format("%s not found", RayTracedSunShadow::kShaderFiles[i]).c_str();
					return false;
				}
				bytecode[i].resize(file.GetLength());
				if (bytecode[i].empty() || file.ReadRaw(bytecode[i].data(), bytecode[i].size()) != bytecode[i].size())
				{
					error = string().Format("%s could not be read", RayTracedSunShadow::kShaderFiles[i]).c_str();
					return false;
				}
				pBytecode[i] = bytecode[i].data();
				sizes[i] = bytecode[i].size();
			}
			// Ray queries need ray tracing tier 1.1.
			D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5 = {};
			if (FAILED(pDevice->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5)))
			    || options5.RaytracingTier < D3D12_RAYTRACING_TIER_1_1)
			{
				error = "no inline ray queries on this device";
				return false;
			}
			if (!pPass->Init(pDevice, pBytecode, sizes))
			{
				error = "the compute pipelines could not be created";
				return false;
			}
			return true;
		});
		return;
	}
	if (state == eBackgroundShaderWork_Ready)
		m_bRtShadowPassReady = m_rtShadowPass.IsReady();
	else if (state == eBackgroundShaderWork_Failed)
		m_bRtShadowPassFailed = true;
}

bool CSvoRenderer::PrepareRayTracedSunShadowTargets(int width, int height, int traceWidth, int traceHeight)
{
	// Each target keeps only the channels a pass reads; passes read the linear depth at the traced pixel instead of a copy.
	// No history: a reallocation costs nothing visible.
	const int tilesX = (traceWidth + int(RayTracedSunShadow::kTileSize) - 1) / int(RayTracedSunShadow::kTileSize);
	const int tilesY = (traceHeight + int(RayTracedSunShadow::kTileSize) - 1) / int(RayTracedSunShadow::kTileSize);
	struct STarget { _smart_ptr<CTexture>* ppTex; const char* szName; ETEX_Format format; int width; int height; };
	const STarget targets[] =
	{
		{ &m_pRtShadowRaw,      "$RtSunShadowRaw",      eTF_R16G16F,  traceWidth, traceHeight }, // x visibility, y closest hit (m) or code
		{ &m_pRtShadowTiles,    "$RtSunShadowTiles",    eTF_R16G16F,  tilesX,     tilesY      }, // x class, y max hit (m)
		{ &m_pRtShadowRadius,   "$RtSunShadowRadius",   eTF_R16F,     traceWidth, traceHeight },
		{ &m_pRtShadowTemp,     "$RtSunShadowTemp",     eTF_R16F,     traceWidth, traceHeight },
		{ &m_pRtShadowFiltered, "$RtSunShadowFiltered", eTF_R16F,     traceWidth, traceHeight },
		{ &m_pRtShadowOutput,   "$RtSunShadowOutput",   eTF_R8G8B8A8, width,      height      }, // x visibility, y weight, z complete distance, w partial
	};
	for (const STarget& target : targets)
	{
		_smart_ptr<CTexture>& pTex = *target.ppTex;
		if (!CTexture::IsTextureExist(pTex) || pTex->GetWidth() != target.width || pTex->GetHeight() != target.height)
			pTex = CTexture::GetOrCreateRenderTargetPtr(target.szName, target.width, target.height, Clr_Unknown, eTT_2D,
			                                            FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_UNORDERED_ACCESS, target.format);
		if (!CTexture::IsTextureExist(pTex))
			return false;
	}
	// Full-resolution hard visibility of the refined pixels, half resolution only.
	if (traceWidth != width)
	{
		if (!CTexture::IsTextureExist(m_pRtShadowRefined) || m_pRtShadowRefined->GetWidth() != width || m_pRtShadowRefined->GetHeight() != height)
			m_pRtShadowRefined = CTexture::GetOrCreateRenderTargetPtr("$RtSunShadowRefined", width, height, Clr_Unknown, eTT_2D,
			                                                          FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_UNORDERED_ACCESS, eTF_R16F);
		if (!CTexture::IsTextureExist(m_pRtShadowRefined))
			return false;
	}
	else
		m_pRtShadowRefined.reset();
	return true;
}

void CSvoRenderer::ReleaseRayTracedSunShadows()
{
	m_pRtShadowRaw.reset(); m_pRtShadowTiles.reset(); m_pRtShadowRadius.reset(); m_pRtShadowTemp.reset();
	m_pRtShadowFiltered.reset(); m_pRtShadowOutput.reset(); m_pRtShadowRefined.reset();
	m_rtShadowLastFrame = -100;
	m_rtShadowOwnerArea = 0;
}

CTexture* CSvoRenderer::RenderRayTracedSunShadows(const SRayTracedShadowFrame& frame)
{
	using namespace RayTracedSunShadow;
	PROFILE_LABEL_SCOPE("RT_SUN_SHADOW");
	UpdateRayTracedSunShadowPrewarm(true);
	const int backend = CRendererCVars::CV_r_RTAO_Backend < 0 ? e_svoTI_BVH_Backend : CRendererCVars::CV_r_RTAO_Backend;
	const bool bHardwareBvh = m_bRtShadowPassReady && backend == 1 && e_svoEnabled && e_svoRender && m_bvhGpu.bReady
		&& m_texInfo.pBvhGeometry && InitBvhHardwareScene() && !m_bvhHardwareScene.IsPrebuildPending();
	m_rtShadowState = m_bRtShadowPassFailed ? 4 : 3;
	if (m_bRtShadowPassFailed && m_rtShadowLoggedState != 0)
	{
		m_rtShadowLoggedState = 0;
		CryLogAlways("RT sun shadows: the DXR passes are not available, r_ShadowsSunMode 2 shows mode 1");
	}
	if (!bHardwareBvh)
		return nullptr;

	const int width = frame.pLinearDepth->GetWidth();
	const int height = frame.pLinearDepth->GetHeight();
	// One owner view, as the AO does: a smaller second view of the same frames shows mode 1 instead of reallocating the targets.
	const int area = width * height;
	if (area >= m_rtShadowOwnerArea || frame.frameId - m_rtShadowOwnerFrame > 30 || frame.frameId < m_rtShadowOwnerFrame)
	{
		m_rtShadowOwnerArea = area;
		m_rtShadowOwnerFrame = frame.frameId;
	}
	else
		return nullptr;

	const uint32 scale = CRendererCVars::CV_r_RTShadows_Quality >= 1 ? 1u : 2u;
	const uint32 traceWidth = (uint32(width) + scale - 1) / scale;
	const uint32 traceHeight = (uint32(height) + scale - 1) / scale;
	if (!PrepareRayTracedSunShadowTargets(width, height, int(traceWidth), int(traceHeight)))
		return nullptr;
	// A traced mask belongs to one camera. It is reused only by the same camera in the same frame (the same view drawn twice);
	// any other view of that frame shows the soft filter.
	const uint32 viewKey = HashView(frame.cameraPos, frame.screenToWorld, width, height);
	if (m_rtShadowLastFrame == frame.frameId)
		return viewKey == m_rtShadowLastViewKey ? m_pRtShadowOutput.get() : nullptr;

	CDeviceCommandListRef coreCommandList = GetDeviceObjectFactory().GetCoreCommandList();
	NCryDX12::CCommandList* pDX12CommandList = coreCommandList.GetDX12CommandList();
	ID3D12GraphicsCommandList* pCommandList = pDX12CommandList->GetD3D12CommandList();
	const D3D12_RESOURCE_STATES readState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	SSvoBvhGpuScene& gpu = m_bvhGpu;
	auto bufferResource = [&](SSvoBvhGpuScene::EBuffer id) -> NCryDX12::CResource&
	{
		return DX12_EXTRACT_BUFFER(gpu.buffers[id].GetDevBuffer()->GetBuffer())->GetDX12Resource();
	};
	// The native dispatch bypasses the resource sets of the engine: register the scene reads, as the AO does.
	pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Instances), readState);
	pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Triangles), readState);
	pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Attributes), readState);
	pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Materials), readState);
	for (SSvoBvhMaterialAtlas& atlas : gpu.atlases)
		if (CTexture::IsTextureExist(atlas.pTexArray))
			pDX12CommandList->TrackResourceSRVUsage(RayTracedAO::TextureResource(atlas.pTexArray), readState);
	pDX12CommandList->PendingResourceBarriers();

	const uint64 submissionFence = pDX12CommandList->GetCurrentFenceValue();
	const uint64 completedFence = GetDeviceObjectFactory().GetDX12Device()->GetScheduler().GetFenceManager().AdvanceCompletion(CMDQUEUE_GRAPHICS);
	// Reflections and the AO ran earlier this frame and usually updated the structures already.
	bool bSceneReady = false;
	{
		PROFILE_LABEL_SCOPE("RT_SUN_SHADOW_BVH_UPDATE");
		bSceneReady = (m_bvhHardwareSceneFrame == gRenDev->GetRenderFrameID() || UpdateBvhHardwareScene(pCommandList, submissionFence, completedFence))
			&& m_bvhHardwareScene.HasScene();
	}
	if (!bSceneReady)
	{
		pDX12CommandList->SetResourceAndSamplerStateHeaps();
		coreCommandList.Reset();
		return nullptr;
	}

	// The scene holds the instances within MaxDistCam + MaxDistRay of the camera (CSvoBvhScene::Update), widened to the shadow
	// range when r_RTShadows_MaxDistance asks for more, so receivers up to the range still have MaxDistRay of occluders.
	const float shadowRange = CRendererCVars::CV_r_RTShadows_MaxDistance > 0.0f ? CRendererCVars::CV_r_RTShadows_MaxDistance : e_svoTI_BVH_MaxDistCam;
	const float reach = max(shadowRange, 0.0f) + max(e_svoTI_BVH_MaxDistRay, 0.0f);
	const float range = max(shadowRange, 1.0f);

	// Vegetation or characters left out of the ray tracing scene would lose their shadow inside the traced range: the explicit
	// coverage flag makes the composition keep the shadow map wherever it sees an occluder, contact shadows included.
	static ICVar* s_pVegetation = gEnv->pConsole->GetCVar("r_RT_Reflections_Vegetation");
	static ICVar* s_pVegetationRadius = gEnv->pConsole->GetCVar("r_RT_Reflections_VegetationRadius");
	static ICVar* s_pDynamicGeometry = gEnv->pConsole->GetCVar("r_RT_Reflections_DynamicGeometry");
	static ICVar* s_pTerrainStep = gEnv->pConsole->GetCVar("r_RT_Reflections_TerrainStep");
	const bool bVegetationInScene = !s_pVegetation || s_pVegetation->GetIVal() != 0;
	const bool bCharactersInScene = !s_pDynamicGeometry || s_pDynamicGeometry->GetIVal() != 0;
	// Code Modification - RT Sun Shadows Merged Vegetation: Only auto-merged vegetation falls back to the map shadow (soft filter):
	// its poses are refitted in the scene every few frames, so traced shadows of swaying grass and bushes lag and look wrong.
	// Ordinary and breakable vegetation stay ray traced. The rays skip its mask bit, and the partial coverage flag makes the
	// composition keep the map shadow (min) wherever the map sees an occluder, so its shadow comes from the soft filter.
	const bool bMergedVegetationFromMap = m_bBvhHardwareHasMergedVegetation;
	const bool bPartialCoverage = !bVegetationInScene || !bCharactersInScene || bMergedVegetationFromMap;
	// End of Code Modification - RT Sun Shadows Merged Vegetation
	const float vegetationRadius = s_pVegetationRadius ? s_pVegetationRadius->GetFVal() : 0.0f;
	const float completeRadius = vegetationRadius > 0.0f ? min(reach, vegetationRadius) : reach;
	const float terrainStep = clamp_tpl(s_pTerrainStep ? s_pTerrainStep->GetFVal() : 4.0f, 0.25f, 8.0f);

	SConstants c;
	memset(&c, 0, sizeof(c));
	for (int i = 0; i < 3; ++i)
		c.screenToWorld[i] = frame.screenToWorld.GetRow4(i);
	c.cameraPos = Vec4(frame.cameraPos, frame.farClip);
	c.sizes[0] = uint32(width); c.sizes[1] = uint32(height); c.sizes[2] = traceWidth; c.sizes[3] = traceHeight;
	c.params0[0] = scale == 1 ? 1u : 0u;
	c.params0[1] = 0xFFu & ~uint32(eSvoBvhHardwareMask_Terrain) & ~uint32(eSvoBvhHardwareMask_MergedVegetation);  // terrain has its own ray; auto-merged vegetation comes from the map (Code Modification - RT Sun Shadows Merged Vegetation)
	c.params0[1] &= ~uint32(eSvoBvhHardwareMask_ReflectionOnly); // Code Modification - RT Player Body: meshes that cast no raster shadow (or are hidden in the shadow pass) cast none here
	c.params0[2] = (traceWidth + kTileSize - 1) / kTileSize;
	c.params0[3] = (traceHeight + kTileSize - 1) / kTileSize;
	c.params1 = Vec4(0.005f, reach, kTerrainRayStart, frame.tanHalfSunAngle);
	c.sunDirection = Vec4(frame.sunDirection.GetNormalized(), 0.0f);
	c.params2 = Vec4(frame.pixelsPerRadian, range, range * 0.15f, completeRadius);
	c.params3 = Vec4(bPartialCoverage ? 1.0f : 0.0f, 0.05f, terrainStep, 0.0f);
	if (!m_rtShadowPass.BeginFrame(&c, sizeof(c), submissionFence, completedFence))
	{
		pDX12CommandList->SetResourceAndSamplerStateHeaps();
		coreCommandList.Reset();
		return nullptr;
	}

	SSvoBvhHardwareAOArgs base = {};
	base.sceneAddress = m_bvhHardwareScene.GetSceneAddress();
	base.instancesAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Instances).GetGPUVirtualAddress();
	base.trianglesAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Triangles).GetGPUVirtualAddress();
	base.attributesAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Attributes).GetGPUVirtualAddress();
	base.materialsAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Materials).GetGPUVirtualAddress();
	CTexture* const commonInputs[2] = { frame.pLinearDepth, frame.pNormals };  // t5, t6
	for (int i = 0; i < 2; ++i)
	{
		base.pSrv[i] = RayTracedAO::TextureResource(commonInputs[i]).GetD3D12Resource();
		base.srvFormat[i] = RayTracedAO::ViewFormat(commonInputs[i]);
	}
	for (int i = 0; i < SSvoBvhGpuScene::eAtlasCount && i < 3; ++i)  // t9..t11
	{
		base.srvArray[4 + i] = true;
		if (CTexture::IsTextureExist(gpu.atlases[i].pTexArray))
		{
			base.pSrv[4 + i] = RayTracedAO::TextureResource(gpu.atlases[i].pTexArray).GetD3D12Resource();
			base.srvFormat[4 + i] = base.pSrv[4 + i]->GetDesc().Format;
		}
	}

	// inputs -> t12..t15, outputs -> u0..u2; same state registration as the AO dispatch.
	auto dispatch = [&](CSvoBvhHardwareAOPass::EPass pass, CTexture* const inputs[4], CTexture* const outputs[3], uint32 threadsX, uint32 threadsY,
	                    uint32 step, uint32 step2)
	{
		SSvoBvhHardwareAOArgs args = base;
		for (int i = 0; i < 4; ++i)
		{
			if (!inputs[i])
				continue;
			args.pSrv[7 + i] = RayTracedAO::TextureResource(inputs[i]).GetD3D12Resource();
			args.srvFormat[7 + i] = RayTracedAO::ViewFormat(inputs[i]);
			pDX12CommandList->TrackResourceSRVUsage(RayTracedAO::TextureResource(inputs[i]), readState);
		}
		for (int i = 0; i < 2; ++i)
			pDX12CommandList->TrackResourceSRVUsage(RayTracedAO::TextureResource(commonInputs[i]), readState);
		for (int i = 0; i < 3; ++i)
		{
			if (!outputs[i])
				continue;
			args.pUav[i] = RayTracedAO::TextureResource(outputs[i]).GetD3D12Resource();
			args.uavFormat[i] = RayTracedAO::ViewFormat(outputs[i]);
			pDX12CommandList->TrackResourceUsage(RayTracedAO::TextureResource(outputs[i]), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, CMDTYPE_ANY, CMDTYPE_WRITE);
		}
		pDX12CommandList->PendingResourceBarriers();
		args.dispatchConstants[0] = step;
		args.dispatchConstants[1] = step2;
		args.width = threadsX;
		args.height = threadsY;
		return m_rtShadowPass.Execute(pCommandList, pass, args, submissionFence, completedFence);
	};

	const bool bRefine = m_pRtShadowRefined != nullptr;
	bool bOk = true;
	{
		PROFILE_LABEL_SCOPE("RT_SUN_SHADOW_TRACE");
		CTexture* const inputs[4] = { nullptr, nullptr, nullptr, nullptr };
		CTexture* const outputs[3] = { m_pRtShadowRaw, bRefine ? m_pRtShadowRefined.get() : nullptr, m_pRtShadowTiles };
		bOk = bOk && dispatch(CSvoBvhHardwareAOPass::ePass_Trace, inputs, outputs, traceWidth, traceHeight, 0, 0);
	}
	if (bRefine)
	{
		PROFILE_LABEL_SCOPE("RT_SUN_SHADOW_REFINE");
		CTexture* const inputs[4] = { nullptr, m_pRtShadowTiles, nullptr, nullptr };          // t13
		CTexture* const outputs[3] = { nullptr, m_pRtShadowRefined, nullptr };                // u1 only: tiles are read, not written
		bOk = bOk && dispatch(CSvoBvhHardwareAOPass::ePass_Trace, inputs, outputs, uint32(width), uint32(height), 1, 0);
	}
	{
		PROFILE_LABEL_SCOPE("RT_SUN_SHADOW_BLOCKER");
		CTexture* const inputs[4] = { m_pRtShadowRaw, m_pRtShadowTiles, nullptr, nullptr };   // t12, t13
		CTexture* const outputs[3] = { nullptr, m_pRtShadowRadius, nullptr };                 // u1
		bOk = bOk && dispatch(CSvoBvhHardwareAOPass::ePass_Temporal, inputs, outputs, traceWidth, traceHeight, 0, 0);
	}
	{
		PROFILE_LABEL_SCOPE("RT_SUN_SHADOW_FILTER");
		CTexture* const inputsX[4] = { m_pRtShadowRaw, nullptr, nullptr, m_pRtShadowRadius };  // t12, t15
		CTexture* const outputsX[3] = { m_pRtShadowTemp, nullptr, nullptr };                    // u0
		bOk = bOk && dispatch(CSvoBvhHardwareAOPass::ePass_Filter, inputsX, outputsX, traceWidth, traceHeight, 0, 0);
		CTexture* const inputsY[4] = { m_pRtShadowTemp, nullptr, nullptr, m_pRtShadowRadius };
		CTexture* const outputsY[3] = { m_pRtShadowFiltered, nullptr, nullptr };
		bOk = bOk && dispatch(CSvoBvhHardwareAOPass::ePass_Filter, inputsY, outputsY, traceWidth, traceHeight, 1, 0);
	}
	{
		PROFILE_LABEL_SCOPE("RT_SUN_SHADOW_COMPOSITE");
		CTexture* const inputs[4] = { m_pRtShadowFiltered, nullptr, bRefine ? m_pRtShadowRefined.get() : nullptr, m_pRtShadowRadius };  // t12, t14, t15
		CTexture* const outputs[3] = { nullptr, nullptr, m_pRtShadowOutput };                  // u2
		bOk = bOk && dispatch(CSvoBvhHardwareAOPass::ePass_Composite, inputs, outputs, uint32(width), uint32(height), 0, bRefine ? 1 : 0);
	}

	// The passes bound their own heap, root signature and pipeline: hand the heaps back so the engine rebinds on its next draw.
	pDX12CommandList->SetResourceAndSamplerStateHeaps();
	coreCommandList.Reset();
	if (!bOk)
	{
		m_rtShadowLastFrame = -100;
		return nullptr;
	}
	if (m_rtShadowLoggedState != 2)
	{
		m_rtShadowLoggedState = 2;
		CryLogAlways("RT sun shadows: active, DXR ray queries against the triangle scene (range %.0f m)", range);
	}
	m_rtShadowLastFrame = frame.frameId;
	m_rtShadowLastViewKey = viewKey;
	m_rtShadowState = 2;
	return m_pRtShadowOutput;  // bound to t7 of the cascade primitives
}

void CSvoRenderer::UpdateRayTracedSunShadowRelease()
{
	// Leaving mode 2 frees the targets once; the pipelines stay so switching back is instant.
	if (m_rtShadowLastMode == 2 && CRendererCVars::CV_r_ShadowsSunMode != 2)
		ReleaseRayTracedSunShadows();
	m_rtShadowLastMode = CRendererCVars::CV_r_ShadowsSunMode;
}
#else
CTexture* CSvoRenderer::RenderRayTracedSunShadows(const SRayTracedShadowFrame&)
{
	m_rtShadowState = 4;  // DX11: no ray queries, the mask shows mode 1
	return nullptr;
}
void CSvoRenderer::ReleaseRayTracedSunShadows() {}
void CSvoRenderer::UpdateRayTracedSunShadowRelease() {}
#endif
// End of Code Modification - RT Sun Shadows
