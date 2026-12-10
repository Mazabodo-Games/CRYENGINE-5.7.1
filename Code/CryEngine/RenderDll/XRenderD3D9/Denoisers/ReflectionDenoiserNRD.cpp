// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - RT Reflections NRD Denoiser: New file. See ReflectionDenoiserNRD.h for the design notes.
// This software contains source code provided by NVIDIA Corporation (the NRD integration layer, NRDIntegration.hpp,
// is compiled into this translation unit unchanged). NRD and NRI are distributed under the NVIDIA RTX SDKs license,
// see Code/SDKs/NRD/LICENSE.txt.
#include "StdAfx.h"
#include "ReflectionDenoiserNRD.h"

#include "DriverD3D.h"

#if defined(CRY_NRD) && CRY_PLATFORM_WINDOWS && ((CRY_RENDERER_DIRECT3D >= 110) && !CRY_RENDERER_VULKAN)
	#define REFLECTION_NRD_ENABLED 1
#else
	#define REFLECTION_NRD_ENABLED 0
#endif

#if REFLECTION_NRD_ENABLED
	// The renderer remaps the D3D11 interface names to its DX12 wrapper classes and defines MAX_FRAMES_IN_FLIGHT. The SDK
	// headers forward-declare the real interfaces, so hide the remapping while they are parsed and keep aliases of the
	// real types for the code below.
	#pragma push_macro("ID3D11Device")
	#pragma push_macro("ID3D11Device1")
	#pragma push_macro("ID3D11DeviceContext")
	#pragma push_macro("ID3D11Resource")
	#pragma push_macro("ID3D12Resource")
	#pragma push_macro("ID3D12Device")
	#pragma push_macro("ID3D12CommandList")
	#pragma push_macro("MAX_FRAMES_IN_FLIGHT")
	// Engine macros that collide with SDK identifiers: PLANE_Y (Cry_GeoOverlap.h) is an NRI PlaneBits member, X/TODO/RGBA8
	// are short helper macros of the engine, and the memory macros would reroute the integration layer's CRT allocations.
	#pragma push_macro("PLANE_Y")
	#pragma push_macro("X")
	#pragma push_macro("TODO")
	#pragma push_macro("RGBA8")
	#pragma push_macro("new")
	#pragma push_macro("malloc")
	#pragma push_macro("free")
	#undef ID3D11Device
	#undef ID3D11Device1
	#undef ID3D11DeviceContext
	#undef ID3D11Resource
	#undef ID3D12Resource
	#undef ID3D12Device
	#undef ID3D12CommandList
	#undef MAX_FRAMES_IN_FLIGHT
	#undef PLANE_Y
	#undef X
	#undef TODO
	#undef RGBA8
	#undef new
	#undef malloc
	#undef free
	#include <NRI.h>
	#include <Extensions/NRIHelper.h>
	#include <Extensions/NRIDeviceCreation.h> // nriDestroyDevice, used by the integration layer
	#include <NRD.h>
	// The integration layer is included before the wrapper headers on purpose: it then leaves out its own D3D11/D3D12
	// helpers (RecreateD3D1x/DenoiseD3D1x), which this file does not use and whose D3D11 variant does not compile against
	// the NRI version shipped with it. The device and command buffers are wrapped below instead.
	#include <NRDIntegration.hpp>
	#if (CRY_RENDERER_DIRECT3D >= 120)
		#include <Extensions/NRIWrapperD3D12.h>
	#else
		#include <Extensions/NRIWrapperD3D11.h>
	#endif
namespace NrdNative
{
	#if (CRY_RENDERER_DIRECT3D >= 120)
typedef ::ID3D12Resource    Resource;
typedef ::ID3D12Device      Device;
typedef ::ID3D12CommandList CommandList;
	#else
typedef ::ID3D11Resource      Resource;
typedef ::ID3D11Device        Device;
typedef ::ID3D11DeviceContext DeviceContext;
	#endif
}
	#pragma pop_macro("free")
	#pragma pop_macro("malloc")
	#pragma pop_macro("new")
	#pragma pop_macro("RGBA8")
	#pragma pop_macro("TODO")
	#pragma pop_macro("X")
	#pragma pop_macro("PLANE_Y")
	#pragma pop_macro("MAX_FRAMES_IN_FLIGHT")
	#pragma pop_macro("ID3D12CommandList")
	#pragma pop_macro("ID3D12Device")
	#pragma pop_macro("ID3D12Resource")
	#pragma pop_macro("ID3D11Resource")
	#pragma pop_macro("ID3D11DeviceContext")
	#pragma pop_macro("ID3D11Device1")
	#pragma pop_macro("ID3D11Device")
#endif

#if REFLECTION_NRD_ENABLED
namespace
{
constexpr nrd::Identifier kSpecularDenoiser = 0;

	#if (CRY_RENDERER_DIRECT3D >= 120)
NCryDX12::CResource& GetDX12Resource(CTexture* pTexture)
{
	return DX12_EXTRACT_ICRYDX12RESOURCE(pTexture->GetDevTexture()->GetBaseTexture())->GetDX12Resource();
}
	#endif

bool IsUsable(CTexture* pTexture)
{
	return pTexture && pTexture->GetDevTexture() && pTexture->GetDevTexture()->GetBaseTexture();
}

// The typed format NRI creates its views with. Render targets can be typeless underneath.
DXGIFormat GetTypedFormat(CTexture* pTexture)
{
	return DXGIFormat(DeviceFormats::ConvertFromTexFormat(pTexture->GetDstFormat()));
}

// NRI reports its errors through this callback only; without it they went to the debugger output and a failing native
// path left no trace in the log. Capped so a per-frame error cannot flood the log.
void NRI_CALL LogNriMessage(nri::Message messageType, const char* file, uint32_t line, const char* message, void*)
{
	static int s_count = 0;
	if (messageType == nri::Message::INFO || s_count >= 64)
		return;
	++s_count;
	// Code Modification - RT Reflections Denoiser Status: NRI reports two harmless D3D12 warnings on every device it wraps
	// (PIX entry points missing, an optional feature query the driver does not know). Warnings go to the verbose log so a
	// mode 3 switch does not look like a failure; errors stay in the default log.
	if (messageType == nri::Message::ERROR)
		CryLogAlways("RT Reflections: NRI error: %s (%s:%u)", message, file, line);
	else
		CryLog("RT Reflections: NRI warning: %s (%s:%u)", message, file, line);
	// End of Code Modification - RT Reflections Denoiser Status
}

	#if (CRY_RENDERER_DIRECT3D < 120)
// NRD through NRI on D3D11 ran without errors but wrote a black output in validation. Until that path is validated,
// D3D11 keeps mode 2; -reflectionnrdd3d11 on the command line enables it for testing.
bool IsD3D11PathEnabled()
{
	static const bool bEnabled = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "reflectionnrdd3d11") != nullptr;
	return bEnabled;
}
	#endif
}
#endif

struct CReflectionDenoiserNRD::SImpl
{
#if REFLECTION_NRD_ENABLED
	nrd::Integration integration;
	nri::Device*     pDevice = nullptr;
	nri::CoreInterface core = {};
	#if (CRY_RENDERER_DIRECT3D >= 120)
	nri::WrapperD3D12Interface wrapper = {};
	#else
	nri::WrapperD3D11Interface wrapper = {};
	nri::Queue*                pQueue = nullptr; // replays the recorded commands on the immediate context
	#endif
	uint16 width = 0;
	uint16 height = 0;
	uint32 frameIndex = 0;
	bool   bProbabilisticHoles = false;
	bool   bHasPrevious = false;
	Matrix44A worldToViewPrev;
	Matrix44A viewToClipPrev;
	Vec2      cameraJitterPrev = Vec2(0.0f, 0.0f);
#endif
};

CReflectionDenoiserNRD::~CReflectionDenoiserNRD()
{
	Release();
}

bool CReflectionDenoiserNRD::IsCompiledIn()
{
	return REFLECTION_NRD_ENABLED != 0;
}

bool CReflectionDenoiserNRD::AreModulesAvailable()
{
#if REFLECTION_NRD_ENABLED
	#if (CRY_RENDERER_DIRECT3D < 120)
	// Checked before the libraries load, so D3D11 selects mode 2 up front and allocates nothing for mode 3.
	if (!IsD3D11PathEnabled())
	{
		static bool s_bLogged = false;
		if (!s_bLogged)
		{
			s_bLogged = true;
			CryLogAlways("RT Reflections: NRD on D3D11 is not validated yet, denoiser mode 3 uses mode 2 (-reflectionnrdd3d11 enables it for testing)");
		}
		return false;
	}
	#endif
	// Both libraries are delay-loaded. Load them explicitly from the renderer's folder first: a delay-load failure would
	// raise an exception in the middle of a frame, while a failed LoadLibrary only disables mode 3.
	static int s_state = -1;
	if (s_state < 0)
	{
		wchar_t path[MAX_PATH] = {};
		HMODULE hRenderer = nullptr;
		GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		                   reinterpret_cast<LPCWSTR>(&CReflectionDenoiserNRD::AreModulesAvailable), &hRenderer);
		GetModuleFileNameW(hRenderer, path, MAX_PATH);
		std::wstring dir(path);
		const size_t slash = dir.find_last_of(L"\\/");
		dir.resize(slash != std::wstring::npos ? slash + 1 : 0);

		const HMODULE hNri = LoadLibraryW((dir + L"NRI.dll").c_str());
		const HMODULE hNrd = hNri ? LoadLibraryW((dir + L"NRD.dll").c_str()) : nullptr;
		s_state = hNri && hNrd ? 1 : 0;
		if (s_state)
		{
			const nrd::LibraryDesc& library = *nrd::GetLibraryDesc();
			CryLogAlways("RT Reflections: NRD %u.%u.%u loaded for denoiser mode 3 (ReLAX specular)",
			             library.versionMajor, library.versionMinor, library.versionBuild);
		}
		else
		{
			CryLogAlways("RT Reflections: NRD.dll/NRI.dll not found next to the renderer, denoiser mode 3 unavailable");
		}
	}
	return s_state == 1;
#else
	return false;
#endif
}

void CReflectionDenoiserNRD::Release()
{
#if REFLECTION_NRD_ENABLED
	if (!m_pImpl)
		return;

	// Command lists already recorded or in flight still reference NRD pipelines, descriptors and history textures. The
	// integration does not wait (autoWaitForIdle = false, its NRI device owns no engine queue), so drain the GPU here.
	// This only happens on a mode switch or a resize.
	GetDeviceObjectFactory().FlushToGPU(true, true);
	m_pImpl->integration.Destroy();
	if (m_pImpl->pDevice)
		nri::nriDestroyDevice(m_pImpl->pDevice);
	delete m_pImpl;
	m_pImpl = nullptr;
	CryLogAlways("RT Reflections: NRD denoiser released");
#endif
}

bool CReflectionDenoiserNRD::Denoise(const SInputs& inputs)
{
#if REFLECTION_NRD_ENABLED
	if (!IsUsable(inputs.pMotion) || !IsUsable(inputs.pNormalRoughness) || !IsUsable(inputs.pViewZ)
	    || !IsUsable(inputs.pRadianceHitDist) || !IsUsable(inputs.pOutput) || !AreModulesAvailable())
		return false;

	const uint16 width = uint16(inputs.pOutput->GetWidth());
	const uint16 height = uint16(inputs.pOutput->GetHeight());
	bool bReset = inputs.bResetHistory;

	// The instance owns history textures at the input resolution; a resize or a change of the hit-distance
	// reconstruction mode needs a new instance. Release() drains the GPU first.
	if (m_pImpl && (m_pImpl->width != width || m_pImpl->height != height || m_pImpl->bProbabilisticHoles != inputs.bProbabilisticHoles))
		Release();

	if (!m_pImpl)
	{
		// Code Modification - RT Reflections Shader Prewarm: Time the creation, which compiles NRD's pipelines and allocates its
		// history; this is the cost a switch to mode 3 pays each time the instance is created.
		const CTimeValue creationStart = gEnv->pTimer->GetAsyncTime();
		// End of Code Modification - RT Reflections Shader Prewarm
		SImpl* pImpl = new SImpl;

	#if (CRY_RENDERER_DIRECT3D >= 120)
		nri::DeviceCreationD3D12Desc deviceDesc = {};
		deviceDesc.d3d12Device = reinterpret_cast<NrdNative::Device*>(GetDeviceObjectFactory().GetDX12Device()->GetD3D12Device());
		deviceDesc.callbackInterface.MessageCallback = LogNriMessage;
		// The engine tracks legacy resource states; enhanced barriers would not interoperate with them.
		deviceDesc.disableD3D12EnhancedBarriers = true;
		deviceDesc.disableNVAPIInitialization = true;
		bool ok = nri::nriCreateDeviceFromD3D12Device(deviceDesc, pImpl->pDevice) == nri::Result::SUCCESS;
		ok = ok && nri::nriGetInterface(*pImpl->pDevice, NRI_INTERFACE(nri::WrapperD3D12Interface), &pImpl->wrapper) == nri::Result::SUCCESS;
	#else
		nri::DeviceCreationD3D11Desc deviceDesc = {};
		deviceDesc.d3d11Device = reinterpret_cast<NrdNative::Device*>(gcpRendD3D->GetDevice());
		deviceDesc.callbackInterface.MessageCallback = LogNriMessage;
		deviceDesc.disableNVAPIInitialization = true;
		bool ok = nri::nriCreateDeviceFromD3D11Device(deviceDesc, pImpl->pDevice) == nri::Result::SUCCESS;
		ok = ok && nri::nriGetInterface(*pImpl->pDevice, NRI_INTERFACE(nri::WrapperD3D11Interface), &pImpl->wrapper) == nri::Result::SUCCESS;
	#endif
		ok = ok && nri::nriGetInterface(*pImpl->pDevice, NRI_INTERFACE(nri::CoreInterface), &pImpl->core) == nri::Result::SUCCESS;
	#if (CRY_RENDERER_DIRECT3D < 120)
		ok = ok && pImpl->core.GetQueue(*pImpl->pDevice, nri::QueueType::GRAPHICS, 0, pImpl->pQueue) == nri::Result::SUCCESS;
	#endif

		if (ok)
		{
			const nrd::DenoiserDesc denoiserDesc = { kSpecularDenoiser, nrd::Denoiser::RELAX_SPECULAR };
			nrd::InstanceCreationDesc instanceDesc = {};
			instanceDesc.denoisers = &denoiserDesc;
			instanceDesc.denoisersNum = 1;

			nrd::IntegrationCreationDesc integrationDesc = {};
			cry_strcpy(integrationDesc.name, "RT Reflections");
			integrationDesc.resourceWidth = width;
			integrationDesc.resourceHeight = height;
			// Per-frame constants and descriptors must survive every frame the engine can queue.
			integrationDesc.queuedFrameNum = uint8(MAX_FRAMES_IN_FLIGHT);
			integrationDesc.enableWholeLifetimeDescriptorCaching = false; // input textures are wrapped again every frame
			integrationDesc.autoWaitForIdle = false;                      // Release() drains the engine queue instead
			ok = pImpl->integration.Recreate(integrationDesc, instanceDesc, pImpl->pDevice) == nrd::Result::SUCCESS;
		}

		if (!ok)
		{
			pImpl->integration.Destroy();
			if (pImpl->pDevice)
				nri::nriDestroyDevice(pImpl->pDevice);
			delete pImpl;
			static bool s_bLogged = false;
			if (!s_bLogged)
			{
				s_bLogged = true;
				CryLogAlways("RT Reflections: NRD instance creation failed (%ux%u), denoiser mode 3 falls back to mode 2", width, height);
			}
			return false;
		}

		pImpl->width = width;
		pImpl->height = height;
		pImpl->bProbabilisticHoles = inputs.bProbabilisticHoles;
		m_pImpl = pImpl;
		bReset = true;
		// Code Modification - RT Reflections Shader Prewarm: Report the creation time with the size.
		CryLogAlways("RT Reflections: NRD ReLAX specular created at %ux%u, %.1f MB, %.1f ms", width, height, pImpl->integration.GetTotalMemoryUsageInMb(),
		             (gEnv->pTimer->GetAsyncTime() - creationStart).GetMilliSeconds());
		// End of Code Modification - RT Reflections Shader Prewarm
	}

	SImpl& impl = *m_pImpl;
	if (!impl.bHasPrevious)
		bReset = true;

	// Settings ---------------------------------------------------------------------------------------------------------
	impl.integration.NewFrame();

	nrd::CommonSettings common = {};
	static_assert(sizeof(Matrix44A) >= sizeof(common.viewToClipMatrix), "Matrix layout");
	memcpy(common.viewToClipMatrix, &inputs.viewToClip, sizeof(common.viewToClipMatrix));
	memcpy(common.worldToViewMatrix, &inputs.worldToView, sizeof(common.worldToViewMatrix));
	memcpy(common.viewToClipMatrixPrev, bReset ? &inputs.viewToClip : &impl.viewToClipPrev, sizeof(common.viewToClipMatrixPrev));
	memcpy(common.worldToViewMatrixPrev, bReset ? &inputs.worldToView : &impl.worldToViewPrev, sizeof(common.worldToViewMatrixPrev));
	common.motionVectorScale[0] = 1.0f;
	common.motionVectorScale[1] = 1.0f;
	common.motionVectorScale[2] = 0.0f;
	common.isMotionVectorInWorldSpace = false;
	common.cameraJitter[0] = inputs.cameraJitter.x;
	common.cameraJitter[1] = inputs.cameraJitter.y;
	common.cameraJitterPrev[0] = bReset ? inputs.cameraJitter.x : impl.cameraJitterPrev.x;
	common.cameraJitterPrev[1] = bReset ? inputs.cameraJitter.y : impl.cameraJitterPrev.y;
	common.resourceSize[0] = common.resourceSizePrev[0] = common.rectSize[0] = common.rectSizePrev[0] = width;
	common.resourceSize[1] = common.resourceSizePrev[1] = common.rectSize[1] = common.rectSizePrev[1] = height;
	common.denoisingRange = inputs.denoisingRange;
	common.frameIndex = impl.frameIndex++;
	common.accumulationMode = bReset ? nrd::AccumulationMode::CLEAR_AND_RESTART : nrd::AccumulationMode::CONTINUE;
	common.isHistoryConfidenceAvailable = inputs.pConfidence != nullptr; // Code Modification - RT Reflection NRD Moving Hit History
	impl.integration.SetCommonSettings(common);

	nrd::RelaxSettings relax = {};
	// Skipped rough receivers carry no hit distance; NRD rebuilds it from the neighbours that traced. The 5x5 area
	// covers the sparsest default ray density (1 in 16).
	relax.hitDistanceReconstructionMode = inputs.bProbabilisticHoles ? nrd::HitDistanceReconstructionMode::AREA_5X5 : nrd::HitDistanceReconstructionMode::OFF;
	// Code Modification - RT Reflection NRD Tuning: Clamped to the ranges NRDSettings.h documents. The fast history must stay
	// shorter than the main one to act as its clamp; at or above it NRD turns the fast history off.
	relax.specularMaxAccumulatedFrameNum = uint32_t(clamp_tpl(inputs.historyFrames, 0, int(nrd::RELAX_MAX_HISTORY_FRAME_NUM)));
	// Code Modification - RT Reflection NRD Character Ghosting: The fast history and the anti-lag decide how quickly a change wins.
	relax.specularMaxFastAccumulatedFrameNum = uint32_t(clamp_tpl(inputs.fastHistoryFrames, 0, int(nrd::RELAX_MAX_HISTORY_FRAME_NUM)));
	relax.antilagSettings.resetAmount = clamp_tpl(inputs.antilagReset, 0.0f, 1.0f);
	relax.antilagSettings.spatialSigmaScale = max(inputs.antilagSigma, 0.01f);
	// End of Code Modification - RT Reflection NRD Character Ghosting
	relax.specularMaxFastAccumulatedFrameNum = min(relax.specularMaxFastAccumulatedFrameNum, relax.specularMaxAccumulatedFrameNum);
	relax.atrousIterationNum = uint32_t(clamp_tpl(inputs.spatialPasses, 2, 8));
	relax.specularPrepassBlurRadius = clamp_tpl(inputs.prepassBlurRadius, 0.0f, 100.0f);
	relax.enableAntiFirefly = inputs.bAntiFirefly;
	// End of Code Modification - RT Reflection NRD Tuning
	impl.integration.SetDenoiserSettings(kSpecularDenoiser, &relax);

	impl.worldToViewPrev = inputs.worldToView;
	impl.viewToClipPrev = inputs.viewToClip;
	impl.cameraJitterPrev = inputs.cameraJitter;
	impl.bHasPrevious = true;

	// Resources --------------------------------------------------------------------------------------------------------
	// Code Modification - RT Reflection NRD Moving Hit History: The confidence input is optional, so the output moved to the front and the list
	// has a variable length.
	CTexture* const textures[] = { inputs.pOutput, inputs.pMotion, inputs.pNormalRoughness, inputs.pViewZ, inputs.pRadianceHitDist, inputs.pConfidence };
	const nrd::ResourceType types[] = { nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST, nrd::ResourceType::IN_MV, nrd::ResourceType::IN_NORMAL_ROUGHNESS,
		                                  nrd::ResourceType::IN_VIEWZ, nrd::ResourceType::IN_SPEC_RADIANCE_HITDIST, nrd::ResourceType::IN_SPEC_CONFIDENCE };
	const int outputIndex = 0;
	const int textureCount = inputs.pConfidence ? CRY_ARRAY_COUNT(textures) : CRY_ARRAY_COUNT(textures) - 1;
	// End of Code Modification - RT Reflection NRD Moving Hit History

	// The states match what the engine is told below; restoreInitialState makes NRD return every texture to it, so the
	// engine's own state tracking stays valid after the native work.
	const nri::AccessLayoutStage srvState = { nri::AccessBits::SHADER_RESOURCE, nri::Layout::SHADER_RESOURCE, nri::StageBits::ALL };
	const nri::AccessLayoutStage uavState = { nri::AccessBits::SHADER_RESOURCE_STORAGE, nri::Layout::SHADER_RESOURCE_STORAGE, nri::StageBits::ALL };

	#if (CRY_RENDERER_DIRECT3D >= 120)
	CDeviceCommandListRef coreCommandList = GetDeviceObjectFactory().GetCoreCommandList();
	NCryDX12::CCommandList* pDX12CommandList = coreCommandList.GetDX12CommandList();
	// Native work bypasses the engine's resource sets: announce reads and writes so the scheduler issues the barriers and
	// keeps the resources alive for this command list.
	const D3D12_RESOURCE_STATES d3dSrvState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	for (int i = 1; i < textureCount; ++i) // Code Modification - RT Reflection NRD Moving Hit History: every texture after the output is read
		pDX12CommandList->TrackResourceSRVUsage(GetDX12Resource(textures[i]), d3dSrvState);
	pDX12CommandList->TrackResourceUsage(GetDX12Resource(inputs.pOutput), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, CMDTYPE_ANY, CMDTYPE_WRITE);
	pDX12CommandList->PendingResourceBarriers();
	#endif

	nrd::ResourceSnapshot snapshot;
	snapshot.restoreInitialState = true;
	nri::Texture* wrapped[CRY_ARRAY_COUNT(textures)] = {};
	bool ok = true;
	for (int i = 0; i < textureCount && ok; ++i) // Code Modification - RT Reflection NRD Moving Hit History
	{
	#if (CRY_RENDERER_DIRECT3D >= 120)
		nri::TextureD3D12Desc textureDesc = {};
		textureDesc.d3d12Resource = reinterpret_cast<NrdNative::Resource*>(GetDX12Resource(textures[i]).GetD3D12Resource());
		textureDesc.format = GetTypedFormat(textures[i]);
		ok = impl.wrapper.CreateTextureD3D12(*impl.pDevice, textureDesc, wrapped[i]) == nri::Result::SUCCESS;
	#else
		nri::TextureD3D11Desc textureDesc = {};
		textureDesc.d3d11Resource = reinterpret_cast<NrdNative::Resource*>(textures[i]->GetDevTexture()->GetBaseTexture());
		textureDesc.format = GetTypedFormat(textures[i]);
		ok = impl.wrapper.CreateTextureD3D11(*impl.pDevice, textureDesc, wrapped[i]) == nri::Result::SUCCESS;
	#endif
		if (ok)
		{
			nrd::Resource resource = {};
			resource.nri.texture = wrapped[i];
			resource.state = i == outputIndex ? uavState : srvState;
			snapshot.SetResource(types[i], resource);
		}
	}

	nri::CommandBuffer* pCommandBuffer = nullptr;
	if (ok)
	{
	#if (CRY_RENDERER_DIRECT3D >= 120)
		nri::CommandBufferD3D12Desc commandBufferDesc = {};
		commandBufferDesc.d3d12CommandList = reinterpret_cast<NrdNative::CommandList*>(pDX12CommandList->GetD3D12CommandList());
		ok = impl.wrapper.CreateCommandBufferD3D12(*impl.pDevice, commandBufferDesc, pCommandBuffer) == nri::Result::SUCCESS;
	#else
		// The preparation pass leaves its targets bound as render targets (and earlier compute passes can leave UAVs
		// bound). D3D11 silently binds a NULL SRV for any resource still bound as an output, so NRD would read zero
		// guides and write black. Unbind the outputs first; the engine rebinds its own targets on the next pass.
		{
			D3DDeviceContext* pContext = gcpRendD3D->GetDeviceContext();
			D3DUAV* const nullUAVs[D3D11_1_UAV_SLOT_COUNT] = {};
			pContext->OMSetRenderTargets(0, nullptr, nullptr);
			pContext->CSSetUnorderedAccessViews(0, D3D11_1_UAV_SLOT_COUNT, nullUAVs, nullptr);
		}
		// NRI records on the immediate context through its command buffer emulation; the queue submit replays it.
		nri::CommandBufferD3D11Desc commandBufferDesc = {};
		commandBufferDesc.d3d11DeviceContext = reinterpret_cast<NrdNative::DeviceContext*>(gcpRendD3D->GetDeviceContext());
		ok = impl.wrapper.CreateCommandBufferD3D11(*impl.pDevice, commandBufferDesc, pCommandBuffer) == nri::Result::SUCCESS;
	#endif
	}

	if (ok)
	{
		impl.integration.Denoise(&kSpecularDenoiser, 1, *pCommandBuffer, snapshot);
	#if (CRY_RENDERER_DIRECT3D < 120)
		nri::QueueSubmitDesc submitDesc = {};
		submitDesc.commandBuffers = &pCommandBuffer;
		submitDesc.commandBufferNum = 1;
		ok = impl.core.QueueSubmit(*impl.pQueue, submitDesc) == nri::Result::SUCCESS;
	#endif
	}
	#if (CRY_RENDERER_DIRECT3D < 120)
	// NRD's last dispatch leaves the output bound as a compute UAV, and the engine's next pass reads that texture as an
	// SRV. D3D11 would bind NULL for it (black reflections), and the engine's binding cache does not know about these
	// native bindings. Clear NRD's compute bindings so the following passes bind normally.
	{
		D3DDeviceContext* pContext = gcpRendD3D->GetDeviceContext();
		D3DUAV* const nullUAVs[D3D11_1_UAV_SLOT_COUNT] = {};
		D3DShaderResource* const nullSRVs[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT] = {};
		pContext->CSSetUnorderedAccessViews(0, D3D11_1_UAV_SLOT_COUNT, nullUAVs, nullptr);
		pContext->CSSetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, nullSRVs);
	}
	#endif

	if (pCommandBuffer)
		impl.core.DestroyCommandBuffer(pCommandBuffer);
	for (nri::Texture* pTexture : wrapped)
	{
		if (pTexture)
			impl.core.DestroyTexture(pTexture);
	}

	#if (CRY_RENDERER_DIRECT3D >= 120)
	// NRD bound its own descriptor heaps, root signature and pipelines: give the engine its heaps back.
	pDX12CommandList->SetResourceAndSamplerStateHeaps();
	#endif
	// Force a full rebind of the engine state on the next pass (shaders, resources, constant buffers).
	GetDeviceObjectFactory().GetCoreCommandList().Reset();

	if (!ok)
	{
		static int s_lastLoggedFrame = -1000;
		const int frame = gRenDev->GetRenderFrameID();
		if (frame - s_lastLoggedFrame > 300)
		{
			s_lastLoggedFrame = frame;
			CryLogAlways("RT Reflections: NRD denoise could not be recorded this frame");
		}
	}
	return ok;
#else
	return false;
#endif
}
// End of Code Modification - RT Reflections NRD Denoiser
