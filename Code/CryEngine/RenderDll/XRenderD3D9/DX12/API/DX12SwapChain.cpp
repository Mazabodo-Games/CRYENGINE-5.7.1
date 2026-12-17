// Copyright 2015-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "DX12SwapChain.hpp"
// Code Modification - DLSS Streamline
#include <GraphicsPipeline/DLSS/StreamlineDLSS.h>
// End of Code Modification - DLSS Streamline
//#define I_WONT_USE_THE_FRAME_DEBUGGER // MSVC frame debugger has different internal ref-counts

namespace NCryDX12
{

CSwapChain* CSwapChain::Create(CCommandListPool& commandQueue, IDXGIFactory4ToCall* pFactory, DXGI_SWAP_CHAIN_DESC* pDesc)
{
	IDXGISwapChainToCall* pDXGISwapChain = nullptr;
	IDXGISwapChain3ToCall* pDXGISwapChain3 = nullptr;
	ID3D12CommandQueue* pQueue12 = commandQueue.GetD3D12CommandQueue();

	// If discard isn't implemented/supported/fails, try the newer swap-types
#if defined(__dxgi1_4_h__) || defined(__d3d11_x_h__)
	if (pDesc->SwapEffect == DXGI_SWAP_EFFECT_SEQUENTIAL)
	{
		// - flip_sequentially is win 8
		pDesc->SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
		pDesc->BufferCount = std::max(2U, pDesc->BufferCount);
	}
#ifdef __dxgi1_4_h__
	else if (pDesc->SwapEffect == DXGI_SWAP_EFFECT_DISCARD)
	{
		// - flip_discard is win 10
		pDesc->SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
		pDesc->BufferCount = std::max(2U, pDesc->BufferCount);
	}
#endif
#endif

#ifdef DX12_LINKEDADAPTER
	// Put swap-chain on node "0"
	if (commandQueue.GetDevice()->IsMultiAdapter())
	{
		pQueue12 = commandQueue.GetDevice()->GetNativeObject(pQueue12, 0);
	}
#endif

#ifdef __dxgi1_3_h__
	{
		BOOL bAllowTearing = FALSE;
		IDXGIFactory5ToCall* pFactory5 = nullptr;
		if (S_OK == pFactory->QueryInterface(IID_GFX_ARGS(&pFactory5)) &&
			S_OK == pFactory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &bAllowTearing, sizeof(bAllowTearing)))
		{
		}

		if (bAllowTearing)
		{
			pDesc->Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
		}
	}
#endif

	// Code Modification - DLSS Reflex and Frame Generation: With sl.dlss_g loaded (r_DLSS_FG at boot) the swap chain is
	// created through Streamline's factory proxy so DLSS-G owns the real swap chain; otherwise the native path below.
	HRESULT hr = E_FAIL;
	long frameGenResult = 0;
	const bool bFrameGenSwapChain = CStreamlineDLSS::Get().CreateFrameGenSwapChain(pFactory, pQueue12, pDesc, reinterpret_cast<void**>(&pDXGISwapChain), frameGenResult);
	if (bFrameGenSwapChain)
		hr = HRESULT(frameGenResult);
	else
		hr = pFactory->CreateSwapChain(pQueue12, pDesc, &pDXGISwapChain);
	// End of Code Modification - DLSS Reflex and Frame Generation

	if (hr == S_OK && pDXGISwapChain)
	{
		hr = pDXGISwapChain->QueryInterface(IID_GFX_ARGS(&pDXGISwapChain3));
		pDXGISwapChain->Release();

		// Code Modification - DLSS Streamline: With manual hooking, SL runs its per-present bookkeeping only through its
		// swap chain proxy. This is the native DXGI swap chain under the CryDX12 wrapper; no-op unless SL was loaded.
		if (hr == S_OK && pDXGISwapChain3 && !bFrameGenSwapChain) // Code Modification - DLSS Reflex and Frame Generation: already SL's proxy
			CStreamlineDLSS::Get().UpgradeSwapChain(reinterpret_cast<void**>(&pDXGISwapChain3));
		// End of Code Modification - DLSS Streamline

		if (hr == S_OK && pDXGISwapChain3)
		{
			auto result = new CSwapChain(commandQueue, pDXGISwapChain3, pDesc);
			// Code Modification - DX12 Backbuffer Lifetime: Publish a swap chain only after acquiring every buffer.
			if (FAILED(result->AcquireBuffers()))
			{
				delete result;
				return nullptr;
			}
			// End of Code Modification - DX12 Backbuffer Lifetime
			return result;
		}
	}

	return nullptr;
}

CSwapChain* CSwapChain::Create(CCommandListPool& commandQueue, IDXGISwapChain1ToCall* swapchain, DXGI_SWAP_CHAIN_DESC1* pDesc)
{
	IDXGISwapChainToCall* pDXGISwapChain = swapchain;
	IDXGISwapChain3ToCall* pDXGISwapChain3 = nullptr;

	HRESULT hr = S_OK;
	if (pDXGISwapChain)
	{
		hr = pDXGISwapChain->QueryInterface(IID_GFX_ARGS(&pDXGISwapChain3));
		pDXGISwapChain->Release();

		if (hr == S_OK && pDXGISwapChain3)
		{
			auto result = new CSwapChain(commandQueue, pDXGISwapChain3, nullptr);
			// Code Modification - DX12 Backbuffer Lifetime: Publish a swap chain only after acquiring every buffer.
			if (FAILED(result->AcquireBuffers()))
			{
				delete result;
				return nullptr;
			}
			// End of Code Modification - DX12 Backbuffer Lifetime
			return result;
		}
	}

	return nullptr;
}

///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

//---------------------------------------------------------------------------------------------------------------------
CSwapChain::CSwapChain(CCommandListPool& commandQueue, IDXGISwapChain3ToCall* dxgiSwapChain, DXGI_SWAP_CHAIN_DESC* pDesc)
	: CRefCounted()
	, m_bChangedBackBufferIndex(true)
	, m_nCurrentBackBufferIndex(0)
	, m_pCommandQueue(commandQueue)
	, m_asyncQueue(commandQueue.GetAsyncCommandQueue())
{
	if (pDesc)
	{
		m_Desc = *pDesc;
	}
	else
	{
		dxgiSwapChain->GetDesc(&m_Desc);
	}

	m_PresentResult = S_OK;
	// Code Modification - DX12 Backbuffer Lifetime: Adopt the reference returned by QueryInterface.
	m_pDXGISwapChain.Assign_NoAddRef(dxgiSwapChain);
	// End of Code Modification - DX12 Backbuffer Lifetime
}

//---------------------------------------------------------------------------------------------------------------------
CSwapChain::~CSwapChain()
{
	// Code Modification - DX12 Swap Chain Resize: Queued presents still reference this chain's state.
	WaitForPendingPresents();
	ForfeitBuffers();
}

HRESULT CSwapChain::ResizeTarget(const DXGI_MODE_DESC* pNewTargetParameters)
{
	// Code Modification - DX12 Swap Chain Resize: Serialize native mode changes with queued presents.
	WaitForPendingPresents();
	m_bChangedBackBufferIndex = true;

	return m_pDXGISwapChain->ResizeTarget(
	  pNewTargetParameters);
}

HRESULT CSwapChain::ResizeBuffers(UINT BufferCount, UINT Width, UINT Height, DXGI_FORMAT NewFormat, UINT SwapChainFlags)
{
	m_bChangedBackBufferIndex = true;

	m_pDXGISwapChain->GetDesc(&m_Desc);

	// DXGI ERROR: IDXGISwapChain::ResizeBuffers: Cannot add or remove the DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING flag using ResizeBuffers. 
	m_Desc.BufferCount = BufferCount ? BufferCount : m_Desc.BufferCount;
	m_Desc.BufferDesc.Width = Width ? Width : m_Desc.BufferDesc.Width;
	m_Desc.BufferDesc.Height = Height ? Height : m_Desc.BufferDesc.Height;
	m_Desc.BufferDesc.Format = NewFormat != DXGI_FORMAT_UNKNOWN ? NewFormat : m_Desc.BufferDesc.Format;
#ifdef __dxgi1_3_h__
	m_Desc.Flags = (m_Desc.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) | (SwapChainFlags & ~DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING);
#endif

	return m_pDXGISwapChain->ResizeBuffers(
	  m_Desc.BufferCount,
	  m_Desc.BufferDesc.Width,
	  m_Desc.BufferDesc.Height,
	  m_Desc.BufferDesc.Format,
	  m_Desc.Flags);
}

HRESULT CSwapChain::AcquireBuffers()
{
	CDevice* pDevice = m_pCommandQueue.GetDevice();

	m_BackBuffers.reserve(m_Desc.BufferCount);

#ifdef DX12_LINKEDADAPTER
	if (pDevice->IsMultiAdapter())
	{
		// Buffers created using ResizeBuffers1 with a non-null pCreationNodeMask array are visible to all nodes.
		std::vector<UINT> createNodeMasks(m_Desc.BufferCount, 0x1);
		std::vector<IUnknown*> presentCommandQueues(m_Desc.BufferCount, pDevice->GetNativeObject(m_pCommandQueue.GetD3D12CommandQueue(), 0));

		if (m_pDXGISwapChain->ResizeBuffers1(
			m_Desc.BufferCount,
			m_Desc.BufferDesc.Width,
			m_Desc.BufferDesc.Height,
			m_Desc.BufferDesc.Format,
			m_Desc.Flags,
			&createNodeMasks[0],
			&presentCommandQueues[0]) != S_OK)
			DX12_ERROR("Failed to re-locate the swap-chain's backbuffer(s) to all device nodes!");
	}
#endif

	for (int i = 0; i < m_Desc.BufferCount; ++i)
	{
		ID3D12Resource* pResource12 = nullptr;
		// Code Modification - DX12 Backbuffer Lifetime: Keep DXGI indices contiguous and discard an incomplete acquisition.
		const HRESULT result = m_pDXGISwapChain->GetBuffer(i, IID_GFX_ARGS(&pResource12));
		if (FAILED(result) || !pResource12)
		{
			DX12_ERROR("Could not acquire DX12 swap chain buffer %d: HRESULT 0x%08x", i, unsigned(result));
			m_BackBuffers.clear();
			return FAILED(result) ? result : E_FAIL;
		}
		// End of Code Modification - DX12 Backbuffer Lifetime
		{
#ifdef DX12_LINKEDADAPTER
			if (pDevice->IsMultiAdapter())
			{
				ID3D12Resource* pResource12s[2] = { pResource12, nullptr };

				pDevice->DuplicateNativeCommittedResource(
					1U << 1U,
					pDevice->GetNodeMask(),
					pResource12s[0],
					&pResource12s[1]);

	#if !defined(RELEASE) && defined(I_WONT_USE_THE_FRAME_DEBUGGER)
				ULONG refCount0 = pResource12s[0]->AddRef() - 1;
				pResource12s[0]->Release();
				ULONG refCount1 = pResource12s[1]->AddRef() - 1;
				pResource12s[1]->Release();
				DX12_ASSERT(refCount0 == 1 + i, "RefCount corruption!");
				DX12_ASSERT(refCount1 == 1 + 0, "RefCount corruption!");
	#endif  // !RELEASE

				// Get broadcast resource from node "0" valid for all nodes
				pResource12 = pDevice->CreateBroadcastObject(pResource12s);

	#if !defined(RELEASE) && defined(I_WONT_USE_THE_FRAME_DEBUGGER)
				ULONG refCount = pResource12s[0]->Release();
				DX12_ASSERT(refCount == 1 + i, "RefCount corruption!");
	#else
				pResource12s[0]->Release();
	#endif  // !RELEASE
			}
#endif

			m_BackBuffers.emplace_back(pDevice);
			m_BackBuffers[i].Init(pResource12, D3D12_RESOURCE_STATE_PRESENT);
			m_BackBuffers[i].SetDX12SwapChain(this);

			SetDebugName(pResource12, stack_string().Format("SwapChain %08x, Buffer %x", (UINT64)m_pDXGISwapChain.get(), i));

#if !defined(RELEASE) && defined(I_WONT_USE_THE_FRAME_DEBUGGER)
			ULONG refCount = pResource12->Release();
			if (pDevice->IsMultiAdapter())
			{
				DX12_ASSERT(refCount == 1 + 0, "RefCount corruption!");
			}
			else
			{
				DX12_ASSERT(refCount == 1 + i, "RefCount corruption!");
			}
#else
			pResource12->Release();
#endif  // !RELEASE
		}
	}
	return S_OK;
}

void CSwapChain::UnblockBuffers(CCommandList* pCommandList)
{
	for (int i = 0; i < m_Desc.BufferCount; ++i)
	{
		D3D12_RESOURCE_STATES resourceState = m_BackBuffers[i].GetAnnouncedState();
		if (resourceState != (D3D12_RESOURCE_STATES)-1)
		{
			m_BackBuffers[i].EndTransitionBarrier(pCommandList, resourceState);
		}
	}
}

void CSwapChain::VerifyBufferCounters()
{
#if !defined(RELEASE) && defined(I_WONT_USE_THE_FRAME_DEBUGGER)
	CDevice* pDevice = m_pCommandQueue.GetDevice();

	for (auto& buffer : m_BackBuffers)
	{
		ID3D12Resource* pResource12 = buffer.GetD3D12Resource();

		ULONG refCount = pResource12->AddRef() - 1;
		pResource12->Release();
		if (pDevice->IsMultiAdapter())
		{
			// 1x for m_BackBuffers
			DX12_ASSERT(refCount == 1, "RefCount corruption!");
		}
		else
		{
			// 1x for m_BackBuffers + counter is shared
			DX12_ASSERT(refCount == 1 * m_Desc.BufferCount, "RefCount corruption!");
		}
	}
#endif // !RELEASE
}

void CSwapChain::ForfeitBuffers()
{
	VerifyBufferCounters();

	m_BackBuffers.clear();
}

void CSwapChain::FlushAndWaitForBuffers()
{
	// Code Modification - DX12 Swap Chain Resize: The last back-buffer fence can signal before Present executes.
	WaitForPendingPresents();
	UINT64 fenceValues[CMDQUEUE_NUM] = { 0ULL, 0ULL, 0ULL };

	// Code Modification - DX12 Swap Chain Resize: The description can outlive the allocated back buffers.
	for (auto& buffer : m_BackBuffers)
	{
		std::upr(fenceValues[CMDQUEUE_GRAPHICS], buffer.GetFenceValue(CMDQUEUE_GRAPHICS, CMDTYPE_ANY));
		std::upr(fenceValues[CMDQUEUE_COMPUTE ], buffer.GetFenceValue(CMDQUEUE_COMPUTE , CMDTYPE_ANY));
		std::upr(fenceValues[CMDQUEUE_COPY    ], buffer.GetFenceValue(CMDQUEUE_COPY    , CMDTYPE_ANY));
	}

	// Wait that that front has passed before continuing
	if (!m_BackBuffers.empty())
	{
		auto* pDevice = m_BackBuffers.front().GetDevice();
		pDevice->FlushAndWaitForGPU(fenceValues);
	}
	// End of Code Modification - DX12 Swap Chain Resize
}

// Code Modification - DX12 Swap Chain Resize: Present tasks borrow the chain descriptor until they return.
void CSwapChain::WaitForPendingPresents() const
{
	while (IsPresentScheduled())
	{
		CryMT::CryYieldThread();
	}
}
// End of Code Modification - DX12 Swap Chain Resize

}
