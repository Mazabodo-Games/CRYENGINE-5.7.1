// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - RTAO: Ray traced ambient occlusion for the SSDO stage (r_ssdoMethod 4). Included by D3D_SVO.cpp next
// to the hardware reflection trace, whose acceleration structures it shares.
//
// Per frame, with the passes of SvoBvhHardwareAO.hlsl:
//   1. Trace     one cosine distributed ray per traced pixel; depth buffer steps first, the BVH only when they find nothing
//   2. Temporal  camera reprojection of the history and classification of 8x8 tiles as open, occluded or mixed
//   3. Filter    two edge aware a-trous steps on the mixed tiles (r_RTAO_Denoiser 1)
//   4. Composite joint bilateral upsample, fade to GT-SSDO beyond the BVH, multi-bounce, then copied into the SSDO output
// With r_ssdoMethod other than 4 none of this runs and nothing is allocated. Until the pipelines are created on a worker
// thread, and on DX11, the stage keeps the GT-SSDO result it computed before calling this. Once the rays run with the
// BVH and a history, the stage stops computing GT-SSDO (see CanSkipScreenAO).

bool CSvoRenderer::IsRayTracedAORequested()
{
	// Code Modification - Independent Screen AO: only the renderer settings request the rays, in every GI mode.
	return CRendererCVars::CV_r_ssdo != 0 && CRendererCVars::CV_r_ssdoMethod == 4;
	// End of Code Modification - Independent Screen AO
}

#if (CRY_RENDERER_DIRECT3D >= 120)
namespace RayTracedAO
{
// Mirrors the constant buffer SRtaoConstants of SvoBvhHardwareAO.hlsl.
struct SConstants
{
	Matrix44 viewProj;
	Matrix44 prevViewProj;
	Vec4     screenToWorld[3];
	Vec4     cameraPos;
	uint32   sizes[4];
	uint32   params0[4];
	Vec4     params1;
	Vec4     params2;
	Vec4     params3;
	uint32   params4[4];
	Vec4     params5;
	Vec4     params6; // Code Modification - RTAO Panel Controls: x power, y combined strength, z rays per pixel; w motion response (RTAO Motion Response)
};
static_assert(sizeof(SConstants) <= CSvoBvhHardwareAOPass::kConstantSize, "constants exceed the upload slot");

const char* const kPrewarmName = "RTAO DXR passes";
const char* const kShaderFiles[CSvoBvhHardwareAOPass::ePass_Count] =
{
	"%ENGINE%/Shaders/HWScripts/SvoBvhHardwareAOTrace.cso",
	"%ENGINE%/Shaders/HWScripts/SvoBvhHardwareAOTemporal.cso",
	"%ENGINE%/Shaders/HWScripts/SvoBvhHardwareAOFilter.cso",
	"%ENGINE%/Shaders/HWScripts/SvoBvhHardwareAOComposite.cso",
};

// Accumulated frames a pixel without history starts with (the GT-SSDO seed), and the longest history.
const float kSeedFrames = 4.0f;
const float kMaxHistoryFrames = 32.0f;

// Blue noise tile, and the cell size of the tile classification (the thread groups of the passes).
const int kNoiseSize = 64;
const uint32 kTileSize = 8;

// SRV slot of the blue noise texture in SSvoBvhHardwareAOArgs::pSrv (t16).
const int kBlueNoiseSlot = 11;

NCryDX12::CResource& TextureResource(CTexture* pTexture)
{
	return DX12_EXTRACT_ICRYDX12RESOURCE(pTexture->GetDevTexture()->GetBaseTexture())->GetDX12Resource();
}

DXGI_FORMAT ViewFormat(CTexture* pTexture)
{
	return DeviceFormats::ConvertFromTexFormat(pTexture->GetDstFormat());
}

// Void and cluster (Ulichney 1993) on a toroidal 64x64 grid: every rank is placed where the pattern so far leaves the
// largest void, so any threshold of the result is evenly spread. Written into one channel of an interleaved image.
void GenerateBlueNoise(uint8* pOut, int stride, uint32 seed)
{
	const int n = kNoiseSize * kNoiseSize;
	const float sigma = 1.9f;
	std::vector<float> kernel(n);
	for (int y = 0; y < kNoiseSize; ++y)
	{
		for (int x = 0; x < kNoiseSize; ++x)
		{
			const int dx = x < kNoiseSize / 2 ? x : x - kNoiseSize;
			const int dy = y < kNoiseSize / 2 ? y : y - kNoiseSize;
			kernel[y * kNoiseSize + x] = expf(-float(dx * dx + dy * dy) / (2.0f * sigma * sigma));
		}
	}

	std::vector<float> energy(n, 0.0f);
	std::vector<uint8> on(n, 0);
	std::vector<int> rank(n, -1);
	auto splat = [&](int i, float sign)
	{
		const int ix = i % kNoiseSize, iy = i / kNoiseSize;
		for (int j = 0; j < n; ++j)
		{
			const int dx = (j % kNoiseSize - ix) & (kNoiseSize - 1);
			const int dy = (j / kNoiseSize - iy) & (kNoiseSize - 1);
			energy[j] += sign * kernel[dy * kNoiseSize + dx];
		}
	};
	auto extreme = [&](uint8 state, bool bMax)
	{
		int best = -1;
		for (int j = 0; j < n; ++j)
			if (on[j] == state && (best < 0 || (bMax ? energy[j] > energy[best] : energy[j] < energy[best])))
				best = j;
		return best;
	};

	// Initial pattern: a tenth of the points at random, then relaxed by moving the tightest cluster into the largest void.
	uint32 state = seed;
	auto random = [&]() { state = state * 1664525u + 1013904223u; return state >> 8; };
	const int initial = n / 10;
	for (int placed = 0; placed < initial;)
	{
		const int i = int(random() % uint32(n));
		if (!on[i])
		{
			on[i] = 1;
			splat(i, 1.0f);
			++placed;
		}
	}
	for (int iteration = 0; iteration < n; ++iteration)
	{
		const int cluster = extreme(1, true);
		on[cluster] = 0;
		splat(cluster, -1.0f);
		const int voidIndex = extreme(0, false);
		on[voidIndex] = 1;
		splat(voidIndex, 1.0f);
		if (voidIndex == cluster)
			break;
	}

	// Ranks below the initial points: remove the tightest clusters one by one.
	const std::vector<uint8> prototype = on;
	const std::vector<float> prototypeEnergy = energy;
	for (int r = initial - 1; r >= 0; --r)
	{
		const int cluster = extreme(1, true);
		on[cluster] = 0;
		splat(cluster, -1.0f);
		rank[cluster] = r;
	}
	// Ranks above: fill the largest voids one by one.
	on = prototype;
	energy = prototypeEnergy;
	for (int r = initial; r < n; ++r)
	{
		const int voidIndex = extreme(0, false);
		on[voidIndex] = 1;
		splat(voidIndex, 1.0f);
		rank[voidIndex] = r;
	}

	for (int i = 0; i < n; ++i)
		pOut[i * stride] = uint8((rank[i] * 256) / n);
}
}

bool CSvoRenderer::CanSkipScreenAO(int frameId) const
{
	// Decided before the frame from the state of the last one: rays with the BVH and a history to reproject.
	// Code Modification - RTAO Screen Detail: with r_RTAO_ScreenDetail the composite combines both, so GT-SSDO always runs.
	if (CRendererCVars::CV_r_RTAO_ScreenDetail != 0)
		return false;
	// End of Code Modification - RTAO Screen Detail
	// Code Modification - RTAO Far Fallback: CompositeCS fades to GT-SSDO beyond the BVH reach, so it must exist.
	if (CRendererCVars::CV_r_RTAO_FarFallback != 0)
		return false;
	// End of Code Modification - RTAO Far Fallback
	return IsRayTracedAORequested() && m_bRtaoPassReady && m_bRtaoLastHardware && m_rtaoLastFrame == frameId - 1;
}

void CSvoRenderer::UpdateRayTracedAOPrewarm(bool bRequested)
{
	if (m_bRtaoPassReady || m_bRtaoPassFailed)
		return;

	const EBackgroundShaderWorkState state = GetBackgroundShaderWorkState(RayTracedAO::kPrewarmName);
	if (state == eBackgroundShaderWork_NotQueued)
	{
		// Created ahead of the first use when ray traced reflections already run (r_RT_Reflections_ShaderPrewarm), so
		// switching the AO to rays later is instant; otherwise on the first request.
		if (!bRequested && !(s_rtReflectionsShaderPrewarm && m_bvhGpu.bReady))
			return;

		ID3D12Device* pDevice = GetDeviceObjectFactory().GetDX12Device()->GetD3D12Device();
		CSvoBvhHardwareAOPass* pPass = &m_rtaoPass;
		std::vector<uint8>* pNoise = &m_rtaoBlueNoiseData;
		QueueBackgroundShaderWork(RayTracedAO::kPrewarmName, [pDevice, pPass, pNoise](const volatile bool*, std::string& error)
		{
			std::vector<uint8> bytecode[CSvoBvhHardwareAOPass::ePass_Count];
			const void* pBytecode[CSvoBvhHardwareAOPass::ePass_Count] = {};
			size_t sizes[CSvoBvhHardwareAOPass::ePass_Count] = {};
			for (int i = 0; i < CSvoBvhHardwareAOPass::ePass_Count; ++i)
			{
				CCryFile file;
				if (!file.Open(RayTracedAO::kShaderFiles[i], "rb"))
				{
					error = string().Format("%s not found", RayTracedAO::kShaderFiles[i]).c_str();
					return false;
				}
				bytecode[i].resize(file.GetLength());
				if (bytecode[i].empty() || file.ReadRaw(bytecode[i].data(), bytecode[i].size()) != bytecode[i].size())
				{
					error = string().Format("%s could not be read", RayTracedAO::kShaderFiles[i]).c_str();
					return false;
				}
				pBytecode[i] = bytecode[i].data();
				sizes[i] = bytecode[i].size();
			}

			// Ray queries need ray tracing tier 1.1; without them the pipelines cannot be created.
			D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5 = {};
			if (FAILED(pDevice->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5)))
			    || options5.RaytracingTier < D3D12_RAYTRACING_TIER_1_1)
			{
				error = "no inline ray queries on this device";
				return false;
			}

			// Two independent channels: one for the azimuth and one for the elevation of the cosine distributed ray.
			std::vector<uint8> noise(RayTracedAO::kNoiseSize * RayTracedAO::kNoiseSize * 2);
			RayTracedAO::GenerateBlueNoise(noise.data(), 2, 0x9E3779B9u);
			RayTracedAO::GenerateBlueNoise(noise.data() + 1, 2, 0x85EBCA6Bu);
			*pNoise = std::move(noise);  // read by the render thread only after the job reports completion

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
		m_bRtaoPassReady = m_rtaoPass.IsReady();
	else if (state == eBackgroundShaderWork_Failed)
		m_bRtaoPassFailed = true;
}

bool CSvoRenderer::PrepareRayTracedAOTargets(int width, int height)
{
	// Allocated once at full resolution: every r_RTAO_Quality traces into a part of the same targets, so switching the
	// quality never reallocates and the history survives the switch.
	const int tilesX = (width + int(RayTracedAO::kTileSize) - 1) / int(RayTracedAO::kTileSize);
	const int tilesY = (height + int(RayTracedAO::kTileSize) - 1) / int(RayTracedAO::kTileSize);
	struct STarget
	{
		_smart_ptr<CTexture>* ppTex;
		const char*           szName;
		ETEX_Format           format;
		int                   width;
		int                   height;
	};
	const STarget targets[] =
	{
		{ &m_pRtaoRaw,            "$RtaoRaw",          eTF_R8G8B8A8,     width,  height },
		{ &m_pRtaoTraceDepth[0],  "$RtaoTraceDepth0",  eTF_R32F,         width,  height },
		{ &m_pRtaoTraceDepth[1],  "$RtaoTraceDepth1",  eTF_R32F,         width,  height },
		{ &m_pRtaoHistory[0],     "$RtaoHistory0",     eTF_R16G16B16A16F, width, height },
		{ &m_pRtaoHistory[1],     "$RtaoHistory1",     eTF_R16G16B16A16F, width, height },
		{ &m_pRtaoFiltered,       "$RtaoFiltered",     eTF_R16G16B16A16F, width, height },
		{ &m_pRtaoTiles,          "$RtaoTiles",        eTF_R32F,         tilesX, tilesY },
		{ &m_pRtaoOutput,         "$RtaoOutput",       eTF_R8G8B8A8,     width,  height },
	};

	bool bRecreated = false;
	for (const STarget& target : targets)
	{
		_smart_ptr<CTexture>& pTex = *target.ppTex;
		if (!CTexture::IsTextureExist(pTex) || pTex->GetWidth() != target.width || pTex->GetHeight() != target.height)
		{
			pTex = CTexture::GetOrCreateRenderTargetPtr(target.szName, target.width, target.height, Clr_Unknown, eTT_2D,
			                                            FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_UNORDERED_ACCESS, target.format);
			bRecreated = true;
		}
		if (!CTexture::IsTextureExist(pTex))
			return false;
	}

	if (!CTexture::IsTextureExist(m_pRtaoBlueNoise))
	{
		if (m_rtaoBlueNoiseData.size() != size_t(RayTracedAO::kNoiseSize * RayTracedAO::kNoiseSize * 2))
			return false;
		m_pRtaoBlueNoise = CTexture::GetOrCreate2DTexture("$RtaoBlueNoise", RayTracedAO::kNoiseSize, RayTracedAO::kNoiseSize, 1,
		                                                  FT_NOMIPS | FT_DONT_STREAM, m_rtaoBlueNoiseData.data(), eTF_R8G8);
		if (!CTexture::IsTextureExist(m_pRtaoBlueNoise))
			return false;
	}

	if (bRecreated)
		m_rtaoLastFrame = -100;  // The history is gone; the GT-SSDO seeds it again
	return true;
}

// Code Modification - RTAO Far Field: The far targets exist only while the far term is on, so off costs no memory.
bool CSvoRenderer::PrepareRayTracedAOFarTargets(int width, int height, bool bEnabled)
{
	if (!bEnabled)
	{
		m_pRtaoFarRaw.reset();
		m_pRtaoFarHistory[0].reset();
		m_pRtaoFarHistory[1].reset();
		m_bRtaoFarHistoryValid = false;
		return false;
	}
	struct STarget { _smart_ptr<CTexture>* ppTex; const char* szName; ETEX_Format format; };
	const STarget targets[] =
	{
		{ &m_pRtaoFarRaw,        "$RtaoFarRaw",      eTF_R8G8 },
		{ &m_pRtaoFarHistory[0], "$RtaoFarHistory0", eTF_R16G16 },
		{ &m_pRtaoFarHistory[1], "$RtaoFarHistory1", eTF_R16G16 },
	};
	for (const STarget& target : targets)
	{
		_smart_ptr<CTexture>& pTex = *target.ppTex;
		if (!CTexture::IsTextureExist(pTex) || pTex->GetWidth() != width || pTex->GetHeight() != height)
		{
			pTex = CTexture::GetOrCreateRenderTargetPtr(target.szName, width, height, Clr_Unknown, eTT_2D,
			                                            FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_UNORDERED_ACCESS, target.format);
			m_bRtaoFarHistoryValid = false;
		}
		if (!CTexture::IsTextureExist(pTex))
			return false;
	}
	return true;
}
// End of Code Modification - RTAO Far Field

void CSvoRenderer::ReleaseRayTracedAO()
{
	// Code Modification - RTAO Far Field
	PrepareRayTracedAOFarTargets(0, 0, false);
	// End of Code Modification - RTAO Far Field
	m_pRtaoRaw.reset();
	for (int i = 0; i < 2; ++i)
	{
		m_pRtaoTraceDepth[i].reset();
		m_pRtaoHistory[i].reset();
	}
	m_pRtaoFiltered.reset();
	m_pRtaoTiles.reset();
	m_pRtaoOutput.reset();
	m_rtaoLastFrame = -100;
	m_bRtaoLastHardware = false;
}

bool CSvoRenderer::RenderRayTracedAO(const SRayTracedAOFrame& frame)
{
	if (!IsRayTracedAORequested())
	{
		CRendererCVars::CV_r_RTAO_ActiveState = -1; // Code Modification - Display Info Lighting Status
		return false;
	}

	UpdateRayTracedAOPrewarm(true);
	if (!m_bRtaoPassReady)
	{
		CRendererCVars::CV_r_RTAO_ActiveState = m_bRtaoPassFailed ? 2 : 1; // Code Modification - Display Info Lighting Status
		if (m_bRtaoPassFailed && m_rtaoLoggedState != 0)
		{
			m_rtaoLoggedState = 0;
			CryLogAlways("RTAO: the DXR passes are not available, r_ssdoMethod 4 shows GT-SSDO");
		}
		return false;
	}

	// The hardware BVH: its device support, the driver warmup and an uploaded scene. Without it the rays stop at the
	// depth buffer steps and the GT-SSDO fills in, from the first frame on.
	const int backend = CRendererCVars::CV_r_RTAO_Backend < 0 ? e_svoTI_BVH_Backend : CRendererCVars::CV_r_RTAO_Backend;
	const bool bHardwareBvh = backend == 1 && e_svoEnabled && e_svoRender && m_bvhGpu.bReady && m_texInfo.pBvhGeometry
		&& InitBvhHardwareScene() && !m_bvhHardwareScene.IsPrebuildPending();

	CRendererCVars::CV_r_RTAO_ActiveState = bHardwareBvh ? 4 : 3; // Code Modification - Display Info Lighting Status
	if (m_rtaoLoggedState != (bHardwareBvh ? 2 : 1))
	{
		m_rtaoLoggedState = bHardwareBvh ? 2 : 1;
		CryLogAlways("RTAO: active, %s", bHardwareBvh ? "DXR ray queries against the triangle BVH" : "BVH not ready, depth buffer steps with GT-SSDO");
	}

	// Without GT-SSDO the rays alone have to cover the frame, which needs the BVH.
	if (!frame.bScreenAOValid && !bHardwareBvh)
		return false;

	return RayTracedAOPasses(frame, bHardwareBvh);
}

bool CSvoRenderer::RayTracedAOPasses(const SRayTracedAOFrame& frame, bool bHardwareBvh)
{
	PROFILE_LABEL_SCOPE("RTAO");
	using namespace RayTracedAO;

	const int width = frame.pScreenAO->GetWidth();
	const int height = frame.pScreenAO->GetHeight();
	if (frame.pLinearDepth->GetWidth() != width || frame.pLinearDepth->GetHeight() != height)
		return false;

	// The targets and the history belong to one view: the largest one rendering. A smaller view of the same frames (a
	// secondary pipeline at a lower resolution) keeps GT-SSDO, because sharing the targets would reallocate them and
	// reset the history every time the views alternate. A view that stops rendering hands the targets on after a second.
	const int area = width * height;
	if (area >= m_rtaoOwnerArea || frame.frameId - m_rtaoOwnerFrame > 30 || frame.frameId < m_rtaoOwnerFrame)
	{
		m_rtaoOwnerArea = area;
		m_rtaoOwnerFrame = frame.frameId;
	}
	else
		return false;

	if (!PrepareRayTracedAOTargets(width, height))
		return false;

	const int frameID = frame.frameId;
	if (m_rtaoLastFrame == frameID)
		return true;  // Already written for this frame (a second view of the same pipeline)

	CDeviceCommandListRef coreCommandList = GetDeviceObjectFactory().GetCoreCommandList();
	NCryDX12::CCommandList* pDX12CommandList = coreCommandList.GetDX12CommandList();
	ID3D12GraphicsCommandList* pCommandList = pDX12CommandList->GetD3D12CommandList();
	const D3D12_RESOURCE_STATES readState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

	SSvoBvhGpuScene& gpu = m_bvhGpu;
	auto bufferResource = [&](SSvoBvhGpuScene::EBuffer id) -> NCryDX12::CResource&
	{
		return DX12_EXTRACT_BUFFER(gpu.buffers[id].GetDevBuffer()->GetBuffer())->GetDX12Resource();
	};

	if (bHardwareBvh)
	{
		// Same registration as BvhHardwareTrace: the native dispatch bypasses the resource sets of the engine.
		pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Instances), readState);
		pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Triangles), readState);
		pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Attributes), readState);
		pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Materials), readState);
		for (SSvoBvhMaterialAtlas& atlas : gpu.atlases)
			if (CTexture::IsTextureExist(atlas.pTexArray))
				pDX12CommandList->TrackResourceSRVUsage(TextureResource(atlas.pTexArray), readState);
		pDX12CommandList->PendingResourceBarriers();
	}

	const uint64 submissionFence = pDX12CommandList->GetCurrentFenceValue();
	const uint64 completedFence = GetDeviceObjectFactory().GetDX12Device()->GetScheduler().GetFenceManager().AdvanceCompletion(CMDQUEUE_GRAPHICS);

	// The reflections ran before the AO and already updated the structures this frame; otherwise the AO does it.
	bool bSceneReady = false;
	if (bHardwareBvh)
	{
		PROFILE_LABEL_SCOPE("RTAO_BVH_UPDATE");
		bSceneReady = (m_bvhHardwareSceneFrame == gRenDev->GetRenderFrameID() || UpdateBvhHardwareScene(pCommandList, submissionFence, completedFence))
			&& m_bvhHardwareScene.HasScene();
	}
	if (!frame.bScreenAOValid && !bSceneReady)
		return false;  // The stage runs GT-SSDO after all

	// ---- Constants
	const int quality = clamp_tpl(CRendererCVars::CV_r_RTAO_Quality, 0, 2);
	const uint32 scale = quality >= 2 ? 1u : 2u;
	const uint32 traceWidth = (uint32(width) + scale - 1) / scale;
	const uint32 traceHeight = (uint32(height) + scale - 1) / scale;
	// The traced pixel rotates through its 2x2 cell, so the history sees all four.
	static const Vec2 s_cellOffsets[4] = { Vec2(0.0f, 0.0f), Vec2(1.0f, 1.0f), Vec2(1.0f, 0.0f), Vec2(0.0f, 1.0f) };
	const Vec2 offset = scale == 2 ? s_cellOffsets[m_rtaoFrame & 3] : Vec2(0.0f, 0.0f);

	const bool bHistoryValid = m_rtaoLastFrame == frameID - 1 && m_rtaoPrevTraceSize[0] != 0;
	// Code Modification - RTAO Far Field: on only with the BVH (the far ray never uses the depth buffer) and a far radius
	// beyond the near one.
	const float radius = clamp_tpl(frame.radius, 0.05f, 250.0f);
	const float farRadius = min(CRendererCVars::CV_r_RTAO_FarRadius, 250.0f);
	const bool bFarField = PrepareRayTracedAOFarTargets(width, height, bSceneReady && farRadius > radius * 1.25f);
	const bool bFarHistoryValid = bFarField && m_bRtaoFarHistoryValid && bHistoryValid;
	// End of Code Modification - RTAO Far Field
	const int denoiser = clamp_tpl(CRendererCVars::CV_r_RTAO_Denoiser, 0, 1);
	// Code Modification - RTAO Coverage: the BVH holds every instance within MaxCameraDistance + MaxRayDistance of the
	// camera (CSvoBvhScene::Update), so a pixel finds all its occluders up to that radius less the AO ray. Using the camera
	// distance of the reflections alone (32 m) left the pixels between it and the real reach without rays and, with
	// GT-SSDO skipped, without any contact occlusion: distant rocks and walls came out white.
	const float coverage = max(max(e_svoTI_BVH_MaxDistCam, 0.0f) + max(e_svoTI_BVH_MaxDistRay, 0.0f) - radius, 1.0f);
	// End of Code Modification - RTAO Coverage
	// Code Modification - RTAO Max Distance: r_RTAO_MaxDistance shortens the reach of the rays (0 keeps the BVH reach),
	// r_RTAO_MaxDistanceFade is the part of it over which they fade out (0.15 was the fixed value).
	const bool bUserMaxDistance = CRendererCVars::CV_r_RTAO_MaxDistance > 0.0f;
	const float maxDistance = bUserMaxDistance ? min(CRendererCVars::CV_r_RTAO_MaxDistance, coverage) : coverage;
	const float maxDistanceFade = clamp_tpl(CRendererCVars::CV_r_RTAO_MaxDistanceFade, 0.01f, 1.0f);
	// End of Code Modification - RTAO Max Distance

	SConstants constants;
	memset(&constants, 0, sizeof(constants));
	constants.viewProj = frame.viewProj;
	constants.prevViewProj = frame.prevViewProj;
	for (int i = 0; i < 3; ++i)
		constants.screenToWorld[i] = frame.screenToWorld.GetRow4(i);
	constants.cameraPos = Vec4(frame.cameraPos, frame.farClip);
	constants.sizes[0] = uint32(width);
	constants.sizes[1] = uint32(height);
	constants.sizes[2] = traceWidth;
	constants.sizes[3] = traceHeight;
	constants.params0[0] = m_rtaoFrame;
	constants.params0[1] = uint32(quality);
	constants.params0[2] = CRendererCVars::CV_r_RTAO_ScreenTraces ? 1u : 0u;
	// Code Modification - RTAO Max Distance: bit 8 tells CompositeCS that the user set the distance; debug view 6 added.
	constants.params0[3] = uint32(clamp_tpl(CRendererCVars::CV_r_RTAO_Debug, 0, 6)) | (bUserMaxDistance ? 0x100u : 0u);
	// End of Code Modification - RTAO Max Distance
	// Code Modification - RTAO Bias: the ray start offset (r_RTAO_Bias, 0.015 m was the fixed value) skips self hits.
	const float bias = clamp_tpl(CRendererCVars::CV_r_RTAO_Bias, 0.0f, 0.5f);
	// End of Code Modification - RTAO Bias
	constants.params1 = Vec4(radius, bias, maxDistance * (1.0f - maxDistanceFade), maxDistance * maxDistanceFade); // Code Modification - RTAO Far Field / Max Distance / Bias: radius clamped to 250 m
	// Code Modification - RTAO Debug View: GT-SSDO has no multi-bounce term, so r_ssdoDebug shows the occlusion alone
	// for both methods; the lit image keeps the term.
	// Code Modification - Screen AO Direct Light: the multi-bounce lift was applied to the scene but not to the AO view, and
	// on bright surfaces it turned half occlusion into less than a fifth, so the rays looked almost off next to the view. With
	// r_ssdoDirectLightAO the scene gets the occlusion the AO view shows; 0 keeps the original lift.
	const float multiBounce = CRendererCVars::CV_r_ssdoDebug != 0 || CRendererCVars::CV_r_ssdoDirectLightAO > 0.0f ? 0.0f : 1.0f;
	// End of Code Modification - Screen AO Direct Light
	constants.params2 = Vec4(bHistoryValid ? 1.0f : 0.0f, 0.05f, bSceneReady ? 1.0f : 0.0f, multiBounce);
	// End of Code Modification - RTAO Debug View
	constants.params3 = Vec4(offset.x, offset.y, m_rtaoPrevOffset.x, m_rtaoPrevOffset.y);
	constants.params4[0] = m_rtaoPrevTraceSize[0];
	constants.params4[1] = m_rtaoPrevTraceSize[1];
	// Code Modification - RTAO Far Field: the far radius as float bits, negative while its history is new, 0 when off.
	const float farParam = bFarField ? (bFarHistoryValid ? farRadius : -farRadius) : 0.0f;
	memcpy(&constants.params4[2], &farParam, sizeof(farParam));
	// End of Code Modification - RTAO Far Field
	constants.params4[3] = 0xFFu & ~uint32(eSvoBvhHardwareMask_Terrain);  // The coarse terrain grid would occlude the terrain itself
	constants.params4[3] &= ~uint32(eSvoBvhHardwareMask_ReflectionOnly); // Code Modification - RT Player Body: AO occluders follow the shadow caster rule, like the sun shadow rays
	// Code Modification - RTAO Temporal Frames: r_RTAO_TemporalFrames is the history length (32 was the fixed value).
	const float historyFrames = float(clamp_tpl(CRendererCVars::CV_r_RTAO_TemporalFrames, 1, 64));
	constants.params5 = Vec4(denoiser >= 1 ? 1.0f : 0.0f, historyFrames, min(kSeedFrames, historyFrames), frame.bScreenAOValid ? 1.0f : 0.0f);
	// End of Code Modification - RTAO Temporal Frames
	// Code Modification - RTAO Panel Controls: power, combined strength and rays per pixel; the defaults (1, 1, 1) are the
	// tested behaviour and the shader skips each term at its default.
	const int raysPerPixel = CRendererCVars::CV_r_RTAO_RaysPerPixel >= 4 ? 4 : (CRendererCVars::CV_r_RTAO_RaysPerPixel >= 2 ? 2 : 1);
	constants.params6 = Vec4(clamp_tpl(CRendererCVars::CV_r_RTAO_Power, 0.1f, 4.0f), clamp_tpl(CRendererCVars::CV_r_RTAO_CombinedStrength, 0.0f, 1.0f),
		float(raysPerPixel), CRendererCVars::CV_r_RTAO_MotionResponse != 0 ? 1.0f : 0.0f); // Code Modification - RTAO Motion Response: w
	// End of Code Modification - RTAO Panel Controls

	if (!m_rtaoPass.BeginFrame(&constants, sizeof(constants), submissionFence, completedFence))
		return false;

	// ---- Resources
	const int current = m_rtaoIndex;
	const int previous = 1 - m_rtaoIndex;

	SSvoBvhHardwareAOArgs base = {};
	if (bSceneReady)
	{
		base.sceneAddress = m_bvhHardwareScene.GetSceneAddress();
		base.instancesAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Instances).GetGPUVirtualAddress();
		base.trianglesAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Triangles).GetGPUVirtualAddress();
		base.attributesAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Attributes).GetGPUVirtualAddress();
		base.materialsAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Materials).GetGPUVirtualAddress();
	}

	CTexture* commonInputs[5] = { frame.pLinearDepth, frame.pNormals, frame.pDiffuse, frame.pScreenAO, m_pRtaoBlueNoise };
	const int commonSlots[5] = { 0, 1, 2, 3, kBlueNoiseSlot };
	for (int i = 0; i < 5; ++i)
	{
		base.pSrv[commonSlots[i]] = TextureResource(commonInputs[i]).GetD3D12Resource();
		base.srvFormat[commonSlots[i]] = ViewFormat(commonInputs[i]);
	}
	for (int i = 0; i < SSvoBvhGpuScene::eAtlasCount && i < 3; ++i)
	{
		base.srvArray[4 + i] = true;
		if (bSceneReady && CTexture::IsTextureExist(gpu.atlases[i].pTexArray))
		{
			base.pSrv[4 + i] = TextureResource(gpu.atlases[i].pTexArray).GetD3D12Resource();
			base.srvFormat[4 + i] = base.pSrv[4 + i]->GetDesc().Format;
		}
	}

	// One dispatch: registers its reads and writes with the engine's state tracking, then records the native dispatch.
	// Code Modification - RTAO Far Field: farInputs bind t17 and t18 (see SvoBvhHardwareAO.hlsl), null when the term is off.
	auto dispatch = [&](CSvoBvhHardwareAOPass::EPass pass, CTexture* const inputs[4], CTexture* const outputs[3], uint32 threadsX, uint32 threadsY, uint32 step,
	                    CTexture* const* farInputs = nullptr)
	{
		SSvoBvhHardwareAOArgs args = base;
		for (int i = 0; i < 4; ++i)
		{
			if (!inputs[i])
				continue;
			args.pSrv[7 + i] = TextureResource(inputs[i]).GetD3D12Resource();
			args.srvFormat[7 + i] = ViewFormat(inputs[i]);
			pDX12CommandList->TrackResourceSRVUsage(TextureResource(inputs[i]), readState);
		}
		for (int i = 0; farInputs && i < 2; ++i)
		{
			if (!farInputs[i])
				continue;
			args.pSrv[12 + i] = TextureResource(farInputs[i]).GetD3D12Resource();
			args.srvFormat[12 + i] = ViewFormat(farInputs[i]);
			pDX12CommandList->TrackResourceSRVUsage(TextureResource(farInputs[i]), readState);
		}
		// End of Code Modification - RTAO Far Field
		for (int i = 0; i < 5; ++i)
			pDX12CommandList->TrackResourceSRVUsage(TextureResource(commonInputs[i]), readState);
		for (int i = 0; i < 3; ++i)
		{
			if (!outputs[i])
				continue;
			args.pUav[i] = TextureResource(outputs[i]).GetD3D12Resource();
			args.uavFormat[i] = ViewFormat(outputs[i]);
			pDX12CommandList->TrackResourceUsage(TextureResource(outputs[i]), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, CMDTYPE_ANY, CMDTYPE_WRITE);
		}
		pDX12CommandList->PendingResourceBarriers();
		args.dispatchConstants[0] = step;
		args.width = threadsX;
		args.height = threadsY;
		return m_rtaoPass.Execute(pCommandList, pass, args, submissionFence, completedFence);
	};

	bool bOk = true;
	{
		PROFILE_LABEL_SCOPE("RTAO_TRACE");
		// Code Modification - RTAO Adaptive Rays: t14 traced depth and t15 tiles of the previous frame, see SkipConvergedCell.
		const bool bAdaptive = CRendererCVars::CV_r_RTAO_AdaptiveRays != 0 && bHistoryValid;
		base.dispatchConstants[1] = bAdaptive ? 1u : 0u;
		// Code Modification - RTAO Screen Detail: read by CompositeCS (g_dispatch.z); GT-SSDO is valid then, see CanSkipScreenAO.
		base.dispatchConstants[2] = CRendererCVars::CV_r_RTAO_ScreenDetail != 0 && frame.bScreenAOValid ? 1u : 0u;
		// End of Code Modification - RTAO Screen Detail
		// Code Modification - RTAO Normal Detail: the normal map term of GT-SSDO (r_ssdoGTDetail), as float bits for
		// CompositeCS (g_dispatch.w), with r_RTAO_NormalDetail. Left out when GT-SSDO runs underneath: its result carries
		// the term already.
		const bool bNormalDetail = CRendererCVars::CV_r_RTAO_NormalDetail != 0 && base.dispatchConstants[2] == 0;
		const float normalDetail = bNormalDetail ? max(CRendererCVars::CV_r_RTAO_NormalDetailStrength, 0.0f) : 0.0f; // Code Modification - RTAO Panel Controls: own strength
		base.dispatchConstants[3] = alias_cast<uint32>(normalDetail);
		// End of Code Modification - RTAO Normal Detail
		CTexture* const inputs[4] = { nullptr, nullptr, bAdaptive ? m_pRtaoTraceDepth[previous].get() : nullptr, bAdaptive ? m_pRtaoTiles.get() : nullptr };
		// End of Code Modification - RTAO Adaptive Rays
		CTexture* const outputs[3] = { bFarField ? m_pRtaoFarRaw.get() : nullptr, m_pRtaoTraceDepth[current], m_pRtaoRaw }; // Code Modification - RTAO Far Field: u0 far raw
		bOk = bOk && dispatch(CSvoBvhHardwareAOPass::ePass_Trace, inputs, outputs, traceWidth, traceHeight, 0);
	}
	{
		PROFILE_LABEL_SCOPE("RTAO_TEMPORAL");
		CTexture* const inputs[4] = { m_pRtaoRaw, m_pRtaoHistory[previous], m_pRtaoTraceDepth[current], m_pRtaoTraceDepth[previous] };
		// Code Modification - RTAO Far Field: u2 far history of this frame, t17 far raw, t18 far history of the previous frame.
		CTexture* const outputs[3] = { m_pRtaoHistory[current], m_pRtaoTiles, bFarField ? m_pRtaoFarHistory[current].get() : nullptr };
		CTexture* const farInputs[2] = { bFarField ? m_pRtaoFarRaw.get() : nullptr, bFarField ? m_pRtaoFarHistory[previous].get() : nullptr };
		bOk = bOk && dispatch(CSvoBvhHardwareAOPass::ePass_Temporal, inputs, outputs, traceWidth, traceHeight, 0, farInputs);
		// End of Code Modification - RTAO Far Field
	}
	CTexture* pDenoised = m_pRtaoHistory[current];
	if (denoiser >= 1)
	{
		PROFILE_LABEL_SCOPE("RTAO_FILTER");
		// The second step writes into the history of the previous frame, which the temporal pass has consumed.
		CTexture* const stepOutputs[2] = { m_pRtaoFiltered, m_pRtaoHistory[previous] };
		for (int i = 0; i < 2; ++i)
		{
			CTexture* const inputs[4] = { pDenoised, nullptr, m_pRtaoTraceDepth[current], m_pRtaoTiles };
			CTexture* const outputs[3] = { stepOutputs[i], nullptr, nullptr };
			bOk = bOk && dispatch(CSvoBvhHardwareAOPass::ePass_Filter, inputs, outputs, traceWidth, traceHeight, 1u << i);
			pDenoised = stepOutputs[i];
		}
	}
	{
		PROFILE_LABEL_SCOPE("RTAO_COMPOSITE");
		CTexture* const inputs[4] = { pDenoised, m_pRtaoRaw, m_pRtaoTraceDepth[current], m_pRtaoTiles };
		CTexture* const outputs[3] = { nullptr, nullptr, m_pRtaoOutput };
		CTexture* const farInputs[2] = { bFarField ? m_pRtaoFarHistory[current].get() : nullptr, nullptr }; // Code Modification - RTAO Far Field: t17
		bOk = bOk && dispatch(CSvoBvhHardwareAOPass::ePass_Composite, inputs, outputs, uint32(width), uint32(height), 0, farInputs);
	}

	// The passes bound their own heap, root signature and pipeline behind the engine's back: hand the heaps back and make
	// the engine rebind the rest on its next draw.
	pDX12CommandList->SetResourceAndSamplerStateHeaps();
	coreCommandList.Reset();

	if (!bOk)
	{
		m_rtaoLastFrame = -100;
		m_bRtaoLastHardware = false;
		return false;
	}

	// The SSDO output is a render target without unordered access; a copy of the same format costs less than giving it one.
	GetDeviceObjectFactory().GetCoreCommandList().GetCopyInterface()->Copy(m_pRtaoOutput->GetDevTexture(), frame.pScreenAO->GetDevTexture());

	m_bRtaoFarHistoryValid = bFarField; // Code Modification - RTAO Far Field
	m_rtaoIndex = previous;
	m_rtaoLastFrame = frameID;
	m_bRtaoLastHardware = bSceneReady;
	m_rtaoPrevTraceSize[0] = traceWidth;
	m_rtaoPrevTraceSize[1] = traceHeight;
	m_rtaoPrevOffset = offset;
	++m_rtaoFrame;
	return true;
}
#else
bool CSvoRenderer::CanSkipScreenAO(int) const
{
	return false;
}

bool CSvoRenderer::RenderRayTracedAO(const SRayTracedAOFrame&)
{
	return false;  // DX11: the software BVH path is not implemented yet, the stage keeps GT-SSDO
}

void CSvoRenderer::ReleaseRayTracedAO()
{
}
#endif
// End of Code Modification - RTAO
