// Copyright 2015-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "DX12Base.hpp"
#include "DX12CommandList.hpp"
#include "DX12AsyncCommandQueue.hpp"

namespace NCryDX12
{

class CSwapChain : public CRefCounted
{
public:
	static CSwapChain* Create(CCommandListPool& commandQueue, IDXGIFactory4ToCall* factory, DXGI_SWAP_CHAIN_DESC* pDesc);
	static CSwapChain* Create(CCommandListPool& commandQueue, IDXGISwapChain1ToCall* swapchain, DXGI_SWAP_CHAIN_DESC1* pDesc);

protected:
	CSwapChain(CCommandListPool& commandQueue, IDXGISwapChain3ToCall* dxgiSwapChain, DXGI_SWAP_CHAIN_DESC* pDesc);

	virtual ~CSwapChain();

public:
	ILINE IDXGISwapChain3ToCall* GetDXGISwapChain() const
	{
		return m_pDXGISwapChain;
	}

	ILINE UINT GetBackBufferCount()
	{
		return m_Desc.BufferCount;
	}

	// Get the index of the back-buffer which is to be used for the next Present().
	// Cache the value for multiple calls between Present()s, as the cost of GetCurrentBackBufferIndex() could be high.
	ILINE UINT GetCurrentBackbufferIndex() const
	{
		if (!m_bChangedBackBufferIndex)
			return m_nCurrentBackBufferIndex;

		// Code Modification - DX12 Swap Chain Present: The index changes only when this chain's present returns.
		WaitForPendingPresents();
#if CRY_PLATFORM_DURANGO
		m_nCurrentBackBufferIndex = 0;
#else
		m_nCurrentBackBufferIndex = m_pDXGISwapChain->GetCurrentBackBufferIndex();
#endif
		m_bChangedBackBufferIndex = false;

		return m_nCurrentBackBufferIndex;
	}
	ILINE CResource& GetBackBuffer(UINT index)
	{
		return m_BackBuffers[index];
	}
	ILINE CResource& GetCurrentBackBuffer()
	{
		return m_BackBuffers[GetCurrentBackbufferIndex()];
	}

	ILINE bool IsPresentScheduled() const
	{
		// Code Modification - DX12 Swap Chain Present: Other chains on the queue do not own this backbuffer.
		return m_presentPending.load(std::memory_order_acquire);
	}

	// Run Present() asynchronuously, which means the next back-buffer index is not queryable within this function.
	// Instead defer acquiring the next index to the next call of GetCurrentBackbufferIndex().
	void Present(UINT SyncInterval, UINT Flags)
	{
		// Code Modification - DX12 Swap Chain Present: Only one present for this chain may be outstanding.
		WaitForPendingPresents();
		m_asyncQueue.Present(m_pDXGISwapChain, m_PresentResult, SyncInterval, Flags, m_Desc, m_presentPending);
		// End of Code Modification - DX12 Swap Chain Present
		m_bChangedBackBufferIndex = true;
	}
	
	ILINE HRESULT SetFullscreenState(BOOL Fullscreen, IDXGIOutput4ToCall* pTarget)
	{
		// Code Modification - DX12 Swap Chain Resize: A queued present reads m_Desc.Windowed.
		WaitForPendingPresents();
		m_Desc.Windowed = !Fullscreen;
		return m_pDXGISwapChain->SetFullscreenState(Fullscreen, pTarget);
	}

	// Code Modification - DX12 Swap Chain Present: Reading this value must not wait for the queued presentation.
	HRESULT GetLastPresentReturnValue() const { return m_PresentResult.load(std::memory_order_relaxed); }

	HRESULT ResizeTarget(const DXGI_MODE_DESC* pNewTargetParameters);
	HRESULT ResizeBuffers(UINT BufferCount, UINT Width, UINT Height, DXGI_FORMAT NewFormat, UINT SwapChainFlags);

	HRESULT AcquireBuffers();
	void    UnblockBuffers(NCryDX12::CCommandList* pCommandList);
	void    VerifyBufferCounters();
	void    ForfeitBuffers();
	void    FlushAndWaitForBuffers();

private:
	// Code Modification - DX12 Swap Chain Resize: Drain the CPU-side DXGI calls before mutating the chain.
	void WaitForPendingPresents() const;

	CAsyncCommandQueue&  m_asyncQueue;
	CCommandListPool&    m_pCommandQueue;

	DXGI_SWAP_CHAIN_DESC m_Desc;
	mutable bool         m_bChangedBackBufferIndex;
	mutable UINT         m_nCurrentBackBufferIndex;

	// Code Modification - DX12 Swap Chain Present: Track the task that borrows this chain's descriptor and result.
	std::atomic<HRESULT>  m_PresentResult;
	std::atomic<bool>     m_presentPending{ false };
	DX12_PTR(IDXGISwapChain3ToCall) m_pDXGISwapChain;

	std::vector<CResource> m_BackBuffers;
};

}
