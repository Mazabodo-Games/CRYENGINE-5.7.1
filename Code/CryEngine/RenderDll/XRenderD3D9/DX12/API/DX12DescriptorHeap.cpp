// Copyright 2015-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "DX12DescriptorHeap.hpp"

namespace NCryDX12
{

//---------------------------------------------------------------------------------------------------------------------
CDescriptorHeap::CDescriptorHeap(CDevice* device)
	: CDeviceObject(device)
{

}

//---------------------------------------------------------------------------------------------------------------------
CDescriptorHeap::~CDescriptorHeap()
{

}

//---------------------------------------------------------------------------------------------------------------------
bool CDescriptorHeap::Init(const D3D12_DESCRIPTOR_HEAP_DESC& desc)
{
	if (!m_pDescriptorHeap)
	{
		// Code Modification - DX12 Descriptor Allocation Diagnostics: Report the failed allocation before callers can use an invalid heap.
		auto* const device = GetDevice()->GetD3D12Device();
		ID3D12DescriptorHeap* heap = nullptr;
		const HRESULT result = device->CreateDescriptorHeap(&desc, IID_GFX_ARGS(&heap));
		if (FAILED(result) || !heap)
		{
			const HRESULT removalReason = device->GetDeviceRemovedReason();
			CryFatalError("DX12 descriptor heap allocation failed (type %u, size %u, flags 0x%x, HRESULT 0x%08x, device 0x%08x)",
				unsigned(desc.Type), desc.NumDescriptors, unsigned(desc.Flags), unsigned(result), unsigned(removalReason));
			abort();
		}
		// End of Code Modification - DX12 Descriptor Allocation Diagnostics

		m_pDescriptorHeap = heap;
		heap->Release();

		m_Desc12 = m_pDescriptorHeap->GetDesc();
		m_HeapStartCPU = m_pDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
		// Code Modification - DX12 Descriptor Heap Visibility: CPU-only heaps do not expose a GPU handle.
		m_HeapStartGPU = (m_Desc12.Flags & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE)
			? m_pDescriptorHeap->GetGPUDescriptorHandleForHeapStart() : D3D12_GPU_DESCRIPTOR_HANDLE{};
		m_DescSize = GetDevice()->GetD3D12Device()->GetDescriptorHandleIncrementSize(m_Desc12.Type);
	}

	Reset();
	return true;
}

CDescriptorBlock::CDescriptorBlock(const SDescriptorBlock& block)
{
	m_pDescriptorHeap = reinterpret_cast<CDescriptorHeap*>(block.pBuffer);
	m_BlockStart = block.offset;
	m_Capacity = block.size;
	m_Cursor = 0;
}

CDescriptorBlock& CDescriptorBlock::operator=(const SDescriptorBlock& block)
{
	m_pDescriptorHeap = reinterpret_cast<CDescriptorHeap*>(block.pBuffer);
	m_BlockStart = block.offset;
	m_Capacity = block.size;
	m_Cursor = 0;

	return *this;
}

}
