// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - SVOGI Triangle Reflections Hardware Scene: see SvoBvhHardwareScene_D3D12.h.

// Code Modification - BVH DX12 Build: This translation unit uses the renderer's precompiled header.
#include "StdAfx.h"
#include "HardwareRayTracing.h"
#include <cstring>
#include <CryThreading/IJobManager.h> // Code Modification - DXR Warmup

namespace
{
template<class T>
void SafeRelease(T*& p)
{
	if (p)
	{
		p->Release();
		p = nullptr;
	}
}

uint64_t AlignUp(uint64_t value, uint64_t alignment)
{
	return (value + alignment - 1) & ~(alignment - 1);
}

void AddUavBarrier(ID3D12GraphicsCommandList* pCommandList, ID3D12Resource* pResource)
{
	D3D12_RESOURCE_BARRIER barrier = {};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
	barrier.UAV.pResource = pResource;
	pCommandList->ResourceBarrier(1, &barrier);
}

// Code Modification - SVOGI Deformable Reflections: Builds and refits must agree on triangle format and build flags.
D3D12_RAYTRACING_GEOMETRY_DESC MakeTriangleGeometry(D3D12_GPU_VIRTUAL_ADDRESS triangleBufferAddress, const SSvoBvhHardwareMesh& mesh)
{
	D3D12_RAYTRACING_GEOMETRY_DESC geometry = {};
	geometry.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
	// Opacity is decided per instance. Primitive IDs are the triangle slots used by hit shading.
	geometry.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
	geometry.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
	geometry.Triangles.VertexCount = mesh.numTriangles * 3;
	geometry.Triangles.VertexBuffer.StartAddress = triangleBufferAddress + uint64_t(mesh.triOffset) * 48;
	geometry.Triangles.VertexBuffer.StrideInBytes = 16;
	geometry.Triangles.IndexFormat = DXGI_FORMAT_UNKNOWN;
	return geometry;
}

// Code Modification - RT Reflection Fast Trace Structures: Wind-bent vegetation and skinned meshes are refit, which keeps
// the layout of their first build; building them for trace speed makes every later frame's rays cheaper through them.
D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS MakeBottomLevelInputs(const D3D12_RAYTRACING_GEOMETRY_DESC& geometry, bool deformable, bool fastTrace)
{
	D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
	inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
	inputs.Flags = deformable
	               ? (fastTrace ? D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE : D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD)
	                 | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE
	               : D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
	// End of Code Modification - RT Reflection Fast Trace Structures
	inputs.NumDescs = 1;
	inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
	inputs.pGeometryDescs = &geometry;
	return inputs;
}
// End of Code Modification - SVOGI Deformable Reflections
}

CSvoBvhHardwareScene::CSvoBvhHardwareScene()
	: m_pDevice(nullptr)
	, m_pTopLevel(nullptr)
	, m_pScratch(nullptr)
	, m_pInstanceDescs(nullptr)
	, m_pInstanceDescsMapped(nullptr)
	, m_scratchSize(0)
	, m_topLevelSize(0)
	, m_instanceCapacity(0)
	, m_numInstances(0)
{
}

CSvoBvhHardwareScene::~CSvoBvhHardwareScene()
{
	Release();
}

bool CSvoBvhHardwareScene::Init(ID3D12Device* pDevice, bool fastTraceStructures) // Code Modification - RT Reflection Fast Trace Structures
{
	Release();
	m_fastTraceStructures = fastTraceStructures; // Code Modification - RT Reflection Fast Trace Structures

	if (!pDevice)
		return false;

	ID3D12Device5* pDevice5 = nullptr;
	if (FAILED(pDevice->QueryInterface(__uuidof(ID3D12Device5), reinterpret_cast<void**>(&pDevice5))) || !pDevice5)
		return false;

	// Inline ray queries arrived with tier 1.1; tier 1.0 hardware only has the shader table model, which this pass does not use.
	D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5 = {};
	if (FAILED(pDevice5->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5)))
	    || options5.RaytracingTier < D3D12_RAYTRACING_TIER_1_1)
	{
		pDevice5->Release();
		return false;
	}

	m_pDevice = pDevice5;
	return true;
}

void CSvoBvhHardwareScene::Release()
{
	// Code Modification - DXR Warmup: Finish the CPU-only query before releasing the D3D12 device.
	if (m_pPrebuildJob)
	{
		m_pPrebuildJob->Wait();
		m_pPrebuildJob.reset();
	}
	// End of Code Modification - DXR Warmup
	for (SRetired& retired : m_retired)
		SafeRelease(retired.pResource);
	m_retired.clear();

	if (m_pInstanceDescs && m_pInstanceDescsMapped)
		m_pInstanceDescs->Unmap(0, nullptr);
	m_pInstanceDescsMapped = nullptr;

	ReleaseSpareInstanceDescs(false); // Code Modification - DXR Instance Upload Ring
	SafeRelease(m_pInstanceDescs);
	SafeRelease(m_pScratch);
	// Code Modification - BVH DXR Refit Batching: Release scratch owned by the batched path.
	SafeRelease(m_pRefitBatchScratch);
	// End of Code Modification - BVH DXR Refit Batching
	SafeRelease(m_pTopLevel);
	for (ID3D12Resource*& pBuffer : m_bottomLevelBuffers)
		SafeRelease(pBuffer);
	m_bottomLevelBuffers.clear();
	SafeRelease(m_pDevice);

	m_bottomLevelMeshes.clear();
	m_scratchSize = 0;
	m_topLevelSize = 0;
	m_instanceCapacity = 0;
	m_numInstances = 0;
	// Code Modification - BVH DXR Stability: Fence values belong to the released device.
	m_submissionFence = m_completedFence = m_instanceDescsFence = 0;
}

// Code Modification - DXR Warmup: The driver can size a BLAS from a copied descriptor without touching GPU memory.
void CSvoBvhHardwareScene::WarmUpPrebuild(const SSvoBvhHardwareMesh& mesh, ID3D12Resource* pTriangles)
{
	const auto geometry = MakeTriangleGeometry(pTriangles->GetGPUVirtualAddress(), mesh);
	const _smart_ptr<ID3D12Resource> triangles(pTriangles);
	m_pPrebuildJob.reset(new JobManager::SJobState);
	gEnv->pJobManager->AddLambdaJob("SVOGI DXR Prebuild Warmup", [this, geometry, deformable = mesh.bDeformable, triangles, fastTrace = m_fastTraceStructures] // Code Modification - RT Reflection Fast Trace Structures
	{
		// Keep the descriptor's source allocation alive if the active reflection method changes.
		(void)triangles;
		const auto inputs = MakeBottomLevelInputs(geometry, deformable, fastTrace); // Code Modification - RT Reflection Fast Trace Structures
		D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
		m_pDevice->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
	}, JobManager::eLowPriority, m_pPrebuildJob.get());
}

bool CSvoBvhHardwareScene::IsPrebuildPending()
{
	if (!m_pPrebuildJob)
		return false;
	if (m_pPrebuildJob->IsRunning())
		return true;
	m_pPrebuildJob.reset();
	return false;
}
// End of Code Modification - DXR Warmup

// Code Modification - BVH DXR Stability: CPU frame counts cannot prove GPU completion.
void CSvoBvhHardwareScene::BeginFrame(uint64_t submissionFence, uint64_t completedFence)
{
	m_submissionFence = submissionFence;
	m_completedFence = completedFence;
	CollectRetired(completedFence); // Code Modification - Independent Indirect Lighting
}

// Code Modification - Independent Indirect Lighting: An inactive backend has no BeginFrame to collect its memory.
void CSvoBvhHardwareScene::CollectRetired(uint64_t completedFence)
{
	for (size_t i = 0; i < m_retired.size(); )
	{
		if (m_retired[i].fence <= completedFence)
		{
			SafeRelease(m_retired[i].pResource);
			m_retired[i] = m_retired.back();
			m_retired.pop_back();
		}
		else
		{
			++i;
		}
	}
}
// End of Code Modification - Independent Indirect Lighting
// End of Code Modification - BVH DXR Stability

ID3D12Resource* CSvoBvhHardwareScene::CreateBuffer(uint64_t size, D3D12_HEAP_TYPE heapType, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state)
{
	D3D12_HEAP_PROPERTIES heap = {};
	heap.Type = heapType;
	heap.CreationNodeMask = 1;
	heap.VisibleNodeMask = 1;

	D3D12_RESOURCE_DESC desc = {};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = size > 0 ? size : 256;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	desc.Flags = flags;

	ID3D12Resource* pResource = nullptr;
	if (FAILED(m_pDevice->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, __uuidof(ID3D12Resource), reinterpret_cast<void**>(&pResource))))
		return nullptr;
	return pResource;
}

void CSvoBvhHardwareScene::Retire(ID3D12Resource*& pResource)
{
	if (pResource)
	{
		// Code Modification - BVH DXR Stability: Protect prior submissions and commands already recorded on this list.
		SRetired retired = { pResource, m_submissionFence };
		m_retired.push_back(retired);
		pResource = nullptr;
	}
}

// Code Modification - DXR Instance Upload Ring: Spares are released at once with the device, or retired behind the
// graphics fence when the scene goes away while the GPU may still read them.
void CSvoBvhHardwareScene::ReleaseSpareInstanceDescs(bool retire)
{
	for (SInstanceDescBuffer& spare : m_spareInstanceDescs)
	{
		if (spare.pResource && spare.pMapped)
			spare.pResource->Unmap(0, nullptr);
		if (retire)
			Retire(spare.pResource);
		else
			SafeRelease(spare.pResource);
	}
	m_spareInstanceDescs.clear();
}
// End of Code Modification - DXR Instance Upload Ring

void CSvoBvhHardwareScene::ResetGeometry()
{
	// The GPU may still be tracing against these structures.
	for (ID3D12Resource*& pBuffer : m_bottomLevelBuffers)
		Retire(pBuffer);
	m_bottomLevelBuffers.clear();
	m_bottomLevelMeshes.clear();
	m_numInstances = 0;
}

// Code Modification - Independent Indirect Lighting: The last graphics submission can still reference the scene.
void CSvoBvhHardwareScene::RetireScene()
{
	// Code Modification - DXR Memory Diagnostics: Record buffer sizes before they move behind the graphics fence.
	static const bool logBackend = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectionbackendlog") != nullptr;
	if (logBackend)
	{
		const auto bufferBytes = [](ID3D12Resource* pBuffer) -> uint64_t
		{
			return pBuffer ? pBuffer->GetDesc().Width : 0;
		};
		uint64_t bottomLevelBytes = 0;
		for (ID3D12Resource* pBuffer : m_bottomLevelBuffers)
			bottomLevelBytes += bufferBytes(pBuffer);

		CryLogAlways("SVO DXR scene retiring: graphicsFence=%llu blasCount=%zu blasBytes=%llu tlasBytes=%llu instanceBytes=%llu scratchBytes=%llu refitScratchBytes=%llu",
			static_cast<unsigned long long>(m_submissionFence), m_bottomLevelBuffers.size(),
			static_cast<unsigned long long>(bottomLevelBytes), static_cast<unsigned long long>(bufferBytes(m_pTopLevel)),
			static_cast<unsigned long long>(bufferBytes(m_pInstanceDescs)), static_cast<unsigned long long>(bufferBytes(m_pScratch)),
			static_cast<unsigned long long>(bufferBytes(m_pRefitBatchScratch)));
	}
	// End of Code Modification - DXR Memory Diagnostics

	ResetGeometry();
	if (m_pInstanceDescs && m_pInstanceDescsMapped)
		m_pInstanceDescs->Unmap(0, nullptr);
	m_pInstanceDescsMapped = nullptr;

	Retire(m_pInstanceDescs);
	ReleaseSpareInstanceDescs(true); // Code Modification - DXR Instance Upload Ring
	Retire(m_pScratch);
	Retire(m_pRefitBatchScratch);
	Retire(m_pTopLevel);
	m_scratchSize = 0;
	m_topLevelSize = 0;
	m_instanceCapacity = 0;
	m_instanceDescsFence = 0;
}
// End of Code Modification - Independent Indirect Lighting

bool CSvoBvhHardwareScene::AppendGeometry(ID3D12GraphicsCommandList* pCommandList, D3D12_GPU_VIRTUAL_ADDRESS triangleBufferAddress,
                                          const SSvoBvhHardwareMesh* pMeshes, uint32_t numMeshes)
{
	if (!m_pDevice || !pCommandList)
		return false;

	const uint32_t firstNew = GetNumMeshes();
	if (numMeshes <= firstNew)
		return true;

	ID3D12GraphicsCommandList4* pCommandList4 = nullptr;
	if (FAILED(pCommandList->QueryInterface(__uuidof(ID3D12GraphicsCommandList4), reinterpret_cast<void**>(&pCommandList4))) || !pCommandList4)
		return false;

	const uint32_t numNew = numMeshes - firstNew;
	std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geometries(numNew);
	// Code Modification - BVH DXR Refit Batching: Retain update scratch sizes from the original build query.
	struct SBuildLayout
	{
		uint64_t offset;
		uint64_t updateScratchSize;
	};
	std::vector<SBuildLayout> layout(numNew);
	// End of Code Modification - BVH DXR Refit Batching
	uint64_t totalSize = 0;
	uint64_t scratchSize = 0;

	for (uint32_t i = 0; i < numNew; ++i)
	{
		const SSvoBvhHardwareMesh& mesh = pMeshes[firstNew + i];

		// Code Modification - SVOGI Deformable Reflections: Reserve enough scratch for either operation.
		geometries[i] = MakeTriangleGeometry(triangleBufferAddress, mesh);
		const auto inputs = MakeBottomLevelInputs(geometries[i], mesh.bDeformable, m_fastTraceStructures); // Code Modification - RT Reflection Fast Trace Structures
		// End of Code Modification - SVOGI Deformable Reflections

		D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
		m_pDevice->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
		if (info.ResultDataMaxSizeInBytes == 0)
		{
			pCommandList4->Release();
			return false;
		}

		// Code Modification - BVH DXR Refit Batching: Align independent scratch ranges.
		layout[i] = { totalSize, AlignUp(info.UpdateScratchDataSizeInBytes, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT) };
		// End of Code Modification - BVH DXR Refit Batching
		totalSize += AlignUp(info.ResultDataMaxSizeInBytes, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT);
		if (info.ScratchDataSizeInBytes > scratchSize)
			scratchSize = info.ScratchDataSizeInBytes;
		// Code Modification - SVOGI Deformable Reflections: Reuse the same scratch allocation for pose updates.
		if (info.UpdateScratchDataSizeInBytes > scratchSize)
			scratchSize = info.UpdateScratchDataSizeInBytes;
	}

	// An acceleration structure buffer is created in its own state and never leaves it. One buffer holds the whole
	// batch; the batches of earlier calls stay where they are.
	ID3D12Resource* pBatch = CreateBuffer(totalSize, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
	if (scratchSize > m_scratchSize)
	{
		Retire(m_pScratch);
		m_pScratch = CreateBuffer(scratchSize, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		m_scratchSize = m_pScratch ? scratchSize : 0;
	}

	if (!pBatch || !m_pScratch)
	{
		SafeRelease(pBatch);
		pCommandList4->Release();
		return false;
	}

	m_bottomLevelBuffers.push_back(pBatch);

	for (uint32_t i = 0; i < numNew; ++i)
	{
		// Code Modification - BVH DXR Refit Batching: Associate the scratch requirement with the BLAS.
		const D3D12_GPU_VIRTUAL_ADDRESS address = pBatch->GetGPUVirtualAddress() + layout[i].offset;
		const SSvoBvhHardwareMesh& mesh = pMeshes[firstNew + i];
		m_bottomLevelMeshes.push_back({ address, pBatch, mesh.numTriangles, mesh.bDeformable, layout[i].updateScratchSize });
		// End of Code Modification - BVH DXR Refit Batching

		D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {};
		build.Inputs = MakeBottomLevelInputs(geometries[i], mesh.bDeformable, m_fastTraceStructures); // Code Modification - RT Reflection Fast Trace Structures
		build.DestAccelerationStructureData = address;
		build.ScratchAccelerationStructureData = m_pScratch->GetGPUVirtualAddress();
		pCommandList4->BuildRaytracingAccelerationStructure(&build, 0, nullptr);

		// Every build reuses the same scratch memory, so each must finish before the next one starts writing it.
		AddUavBarrier(pCommandList4, m_pScratch);
	}

	// The top level build that follows reads these structures.
	AddUavBarrier(pCommandList4, pBatch);

	pCommandList4->Release();
	return true;
}

// Code Modification - SVOGI Deformable Reflections: Update only meshes that received a new pose.
bool CSvoBvhHardwareScene::UpdateGeometry(ID3D12GraphicsCommandList* pCommandList, D3D12_GPU_VIRTUAL_ADDRESS triangleBufferAddress,
                                          const SSvoBvhHardwareMesh* pMeshes, const uint32_t* pChanged, uint32_t numChanged, bool batchRefits)
{
	if (!numChanged)
		return true;
	if (!m_pScratch || !pCommandList)
		return false;

	for (uint32_t i = 0; i < numChanged; ++i)
	{
		const uint32_t index = pChanged[i];
		if (index >= m_bottomLevelMeshes.size())
			return false;
		const SBottomLevelMesh& entry = m_bottomLevelMeshes[index];
		if (!entry.bDeformable || !pMeshes[index].bDeformable || entry.numTriangles != pMeshes[index].numTriangles)
			return false;
	}

	ID3D12GraphicsCommandList4* pCommandList4 = nullptr;
	if (FAILED(pCommandList->QueryInterface(__uuidof(ID3D12GraphicsCommandList4), reinterpret_cast<void**>(&pCommandList4))) || !pCommandList4)
		return false;

	// Code Modification - BVH DXR Refit Batching: Share the update command between the scratch strategies.
	auto recordRefit = [&](uint32_t index, D3D12_GPU_VIRTUAL_ADDRESS scratchAddress)
	{
		const SBottomLevelMesh& entry = m_bottomLevelMeshes[index];
		const auto geometry = MakeTriangleGeometry(triangleBufferAddress, pMeshes[index]);
		D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {};
		build.Inputs = MakeBottomLevelInputs(geometry, true, m_fastTraceStructures); // Code Modification - RT Reflection Fast Trace Structures
		build.Inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
		build.SourceAccelerationStructureData = entry.address;
		build.DestAccelerationStructureData = entry.address;
		build.ScratchAccelerationStructureData = scratchAddress;
		pCommandList4->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
	};
	// End of Code Modification - BVH DXR Refit Batching

	// Code Modification - BVH DXR Refit Batching: Run disjoint updates within a bounded scratch allocation.
	constexpr uint32_t batchWidth = 4;
	constexpr uint64_t scratchLimit = 4 * 1024 * 1024;
	bool distinctMeshes = batchRefits && numChanged > 1;
	for (uint32_t i = 1; distinctMeshes && i < numChanged; ++i)
		distinctMeshes = pChanged[i - 1] < pChanged[i];

	for (uint32_t i = 0; i < numChanged; )
	{
		uint32_t end = i;
		uint64_t size = 0;
		while (distinctMeshes && end < numChanged && end - i < batchWidth)
		{
			const auto slice = m_bottomLevelMeshes[pChanged[end]].updateScratchSize;
			if (!slice || slice > scratchLimit - size)
				break;
			size += slice;
			++end;
		}

		if (end - i > 1 && !m_pRefitBatchScratch)
		{
			m_pRefitBatchScratch = CreateBuffer(scratchLimit, D3D12_HEAP_TYPE_DEFAULT,
			                                 D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
			distinctMeshes = m_pRefitBatchScratch != nullptr;
		}
		if (end - i > 1 && m_pRefitBatchScratch)
		{
			// Prior ray queries read the in-place BLASes. The trailing barrier protects scratch reuse and the next TLAS.
			AddUavBarrier(pCommandList4, nullptr);
			D3D12_GPU_VIRTUAL_ADDRESS scratchAddress = m_pRefitBatchScratch->GetGPUVirtualAddress();
			for (; i < end; ++i)
			{
				const uint32_t index = pChanged[i];
				recordRefit(index, scratchAddress);
				scratchAddress += m_bottomLevelMeshes[index].updateScratchSize;
			}
			AddUavBarrier(pCommandList4, nullptr);
			continue;
		}

		const uint32_t index = pChanged[i++];
		const SBottomLevelMesh& entry = m_bottomLevelMeshes[index];
		// End of Code Modification - BVH DXR Refit Batching
		// The graphics queue must finish prior reads before updating in place and finish the update before the new TLAS.
		AddUavBarrier(pCommandList4, entry.pBatch);
		recordRefit(index, m_pScratch->GetGPUVirtualAddress());
		AddUavBarrier(pCommandList4, m_pScratch);
		AddUavBarrier(pCommandList4, entry.pBatch);
	}

	pCommandList4->Release();
	return true;
}
// End of Code Modification - SVOGI Deformable Reflections

// Code Modification - BVH DXR Refit Batching: Preserve scratch until the last referencing submission has completed.
void CSvoBvhHardwareScene::DisableRefitBatching()
{
	Retire(m_pRefitBatchScratch);
}
// End of Code Modification - BVH DXR Refit Batching

bool CSvoBvhHardwareScene::BuildInstances(ID3D12GraphicsCommandList* pCommandList, const SSvoBvhHardwareInstance* pInstances, uint32_t numInstances, bool localDescs, bool allowUpdate)
{
	m_numInstances = 0;

	if (!m_pDevice || !pCommandList || m_bottomLevelBuffers.empty() || numInstances == 0)
		return false;

	ID3D12GraphicsCommandList4* pCommandList4 = nullptr;
	if (FAILED(pCommandList->QueryInterface(__uuidof(ID3D12GraphicsCommandList4), reinterpret_cast<void**>(&pCommandList4))) || !pCommandList4)
		return false;

	// Code Modification - BVH DXR Stability: A queued TLAS build reads the upload buffer asynchronously.
	if (numInstances > m_instanceCapacity || m_instanceDescsFence > m_completedFence)
	{
		// Code Modification - DXR Instance Upload Ring: Park the busy buffer and write into one the GPU has finished with;
		// a new buffer is created only when none is free or large enough.
		if (m_pInstanceDescs && m_pInstanceDescsMapped && numInstances <= m_instanceCapacity)
		{
			SInstanceDescBuffer parked = { m_pInstanceDescs, m_pInstanceDescsMapped, m_instanceCapacity, m_instanceDescsFence };
			m_spareInstanceDescs.push_back(parked);
			m_pInstanceDescs = nullptr;
		}
		else
		{
			if (m_pInstanceDescs && m_pInstanceDescsMapped)
				m_pInstanceDescs->Unmap(0, nullptr);
			Retire(m_pInstanceDescs);
		}
		m_pInstanceDescsMapped = nullptr;

		for (size_t i = 0; i < m_spareInstanceDescs.size(); ++i)
		{
			const SInstanceDescBuffer& spare = m_spareInstanceDescs[i];
			if (spare.fence <= m_completedFence && spare.capacity >= numInstances)
			{
				m_pInstanceDescs = spare.pResource;
				m_pInstanceDescsMapped = spare.pMapped;
				m_instanceCapacity = spare.capacity;
				m_spareInstanceDescs.erase(m_spareInstanceDescs.begin() + i);
				break;
			}
		}
		while (m_spareInstanceDescs.size() > kMaxSpareInstanceDescs)
		{
			SInstanceDescBuffer& oldest = m_spareInstanceDescs.front();
			if (oldest.pMapped)
				oldest.pResource->Unmap(0, nullptr);
			Retire(oldest.pResource);
			m_spareInstanceDescs.erase(m_spareInstanceDescs.begin());
		}

		if (!m_pInstanceDescs)
		{
			if (numInstances > m_instanceCapacity)
				m_instanceCapacity = numInstances + numInstances / 2 + 16;
			m_pInstanceDescs = CreateBuffer(uint64_t(m_instanceCapacity) * sizeof(D3D12_RAYTRACING_INSTANCE_DESC), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
			if (!m_pInstanceDescs || FAILED(m_pInstanceDescs->Map(0, nullptr, &m_pInstanceDescsMapped)))
			{
				m_instanceCapacity = 0;
				pCommandList4->Release();
				return false;
			}
		}
		// End of Code Modification - DXR Instance Upload Ring
	}
	m_instanceDescsFence = m_submissionFence;
	// End of Code Modification - BVH DXR Stability

	D3D12_RAYTRACING_INSTANCE_DESC* pDescs = static_cast<D3D12_RAYTRACING_INSTANCE_DESC*>(m_pInstanceDescsMapped);
	uint64_t signature = 1469598103934665603ull; // Code Modification - DXR TLAS Update: which structure each instance points at
	for (uint32_t i = 0; i < numInstances; ++i)
	{
		const SSvoBvhHardwareInstance& instance = pInstances[i];
		// Code Modification - BVH CPU Cost: The ID, mask and flags share words with other bit fields, so writing them into
		// the mapped upload buffer reads it back, and that memory is write combined: thousands of instances cost
		// milliseconds. A local copy is only written to the buffer, once.
		D3D12_RAYTRACING_INSTANCE_DESC localDesc;
		D3D12_RAYTRACING_INSTANCE_DESC& desc = localDescs ? localDesc : pDescs[i];
		// End of Code Modification - BVH CPU Cost
		memset(&desc, 0, sizeof(desc));
		memcpy(desc.Transform, instance.objectToWorld, sizeof(desc.Transform));
		// The shader reads the instance's data (triangle offset, materials) by this index.
		desc.InstanceID = i;
		desc.InstanceMask = instance.instanceMask; // Code Modification - RTAO Instance Masks: Reflections still trace with 0xFF.
		// Reflections see both sides of a triangle, like the software path. Only instances with an alpha tested or
		// hidden subset pay for the per candidate test in the shader.
		desc.Flags = D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE
		             | (instance.bAlphaTest ? D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_NON_OPAQUE : D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_OPAQUE);
		desc.AccelerationStructure = instance.meshIndex < m_bottomLevelMeshes.size() ? m_bottomLevelMeshes[instance.meshIndex].address : 0;
		// Code Modification - DXR TLAS Update
		signature = (signature ^ (desc.AccelerationStructure + (uint64_t(desc.InstanceMask) << 56) + (uint64_t(desc.Flags) << 48))) * 1099511628211ull;
		// End of Code Modification - DXR TLAS Update
		// Code Modification - BVH CPU Cost
		if (localDescs)
			memcpy(&pDescs[i], &localDesc, sizeof(localDesc));
		// End of Code Modification - BVH CPU Cost
	}

	D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
	inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
	// Rebuilt whenever something moves: a fast build matters more than the last bit of trace speed.
	// Code Modification - RT Reflection Fast Trace Structures: The top level build measures about 0.02 ms while the traces
	// through it cost 0.5 ms; overlapping vegetation boxes make its layout decide how many meshes each ray enters.
	inputs.Flags = m_fastTraceStructures ? D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE
	                                     : D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
	// End of Code Modification - RT Reflection Fast Trace Structures
	// Code Modification - DXR TLAS Update
	if (allowUpdate)
		inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
	// End of Code Modification - DXR TLAS Update
	inputs.NumDescs = numInstances;
	inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
	inputs.InstanceDescs = m_pInstanceDescs->GetGPUVirtualAddress();

	D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
	m_pDevice->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);

	// Code Modification - BVH DXR Stability: A rebuild must wait for prior ray queries reading the same TLAS.
	const bool bReuseTopLevel = m_pTopLevel && info.ResultDataMaxSizeInBytes <= m_topLevelSize;
	// End of Code Modification - BVH DXR Stability
	if (info.ResultDataMaxSizeInBytes > m_topLevelSize)
	{
		Retire(m_pTopLevel);
		m_topLevelSize = AlignUp(info.ResultDataMaxSizeInBytes + info.ResultDataMaxSizeInBytes / 2, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT);
		m_pTopLevel = CreateBuffer(m_topLevelSize, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
		if (!m_pTopLevel)
			m_topLevelSize = 0;
	}
	// Code Modification - DXR TLAS Update: The scratch serves both the build and the update.
	const uint64_t scratchSize = std::max<uint64_t>(info.ScratchDataSizeInBytes, allowUpdate ? info.UpdateScratchDataSizeInBytes : 0);
	if (scratchSize > m_scratchSize)
	{
		Retire(m_pScratch);
		m_pScratch = CreateBuffer(scratchSize, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		m_scratchSize = m_pScratch ? scratchSize : 0;
	}
	// End of Code Modification - DXR TLAS Update

	if (!m_pTopLevel || !m_pScratch)
	{
		pCommandList4->Release();
		m_topLevelUpdatable = false; // Code Modification - DXR TLAS Update
		return false;
	}

	// Code Modification - DXR TLAS Update: Same instances on the same structures as the last build, in the same buffer.
	const uint32_t kMaxTopLevelUpdates = 30;
	const bool bUpdate = allowUpdate && bReuseTopLevel && m_topLevelUpdatable && m_topLevelSignature == signature
		&& m_topLevelInstances == numInstances && m_topLevelUpdates < kMaxTopLevelUpdates;
	if (bUpdate)
	{
		inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
		++m_topLevelUpdates;
	}
	else
	{
		m_topLevelUpdates = 0;
		m_topLevelSignature = signature;
		m_topLevelInstances = numInstances;
	}
	m_topLevelUpdatable = allowUpdate;
	// End of Code Modification - DXR TLAS Update

	D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {};
	build.Inputs = inputs;
	build.DestAccelerationStructureData = m_pTopLevel->GetGPUVirtualAddress();
	build.ScratchAccelerationStructureData = m_pScratch->GetGPUVirtualAddress();
	// Code Modification - DXR TLAS Update: An update reads the previous structure, here the same buffer.
	if (bUpdate)
		build.SourceAccelerationStructureData = m_pTopLevel->GetGPUVirtualAddress();
	// End of Code Modification - DXR TLAS Update
	// Code Modification - BVH DXR Stability: A new allocation has no prior readers.
	if (bReuseTopLevel)
		AddUavBarrier(pCommandList4, m_pTopLevel);
	// End of Code Modification - BVH DXR Stability
	pCommandList4->BuildRaytracingAccelerationStructure(&build, 0, nullptr);

	// The trace pass recorded after this must see the finished structure.
	AddUavBarrier(pCommandList4, m_pTopLevel);
	AddUavBarrier(pCommandList4, m_pScratch);

	m_numInstances = numInstances;
	pCommandList4->Release();
	return true;
}

CSvoBvhHardwareTracePass::CSvoBvhHardwareTracePass()
	: m_pDevice(nullptr)
	, m_pRootSignature(nullptr)
	, m_pPipelineState(nullptr)
	, m_pDescriptorHeap(nullptr)
	, m_descriptorSize(0)
{
}

CSvoBvhHardwareTracePass::~CSvoBvhHardwareTracePass()
{
	Release();
}

void CSvoBvhHardwareTracePass::Release()
{
	SafeRelease(m_pDescriptorHeap);
	memset(m_descriptorFences, 0, sizeof(m_descriptorFences));
	SafeRelease(m_pPipelineState);
	SafeRelease(m_pRootSignature);
	SafeRelease(m_pDevice);
}

bool CSvoBvhHardwareTracePass::Init(ID3D12Device* pDevice, const void* pShaderBytecode, size_t shaderSize)
{
	Release();

	if (!pDevice || !pShaderBytecode || shaderSize == 0)
		return false;

	m_pDevice = pDevice;
	m_pDevice->AddRef();

	// Root layout, matching the registers of SvoBvhHardwareTrace.hlsl:
	//   0      constants b0 (8 x 32 bit)
	//   1..5   root views t0..t4 (scene, instances, triangles, attributes, materials): bound by address, no descriptors
	//   6      table: t5..t9 (ray origin, ray direction, three material atlases)
	//   7      table: u0..u1 (hit, ids)
	D3D12_DESCRIPTOR_RANGE srvRange = {};
	srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	srvRange.NumDescriptors = 5;
	srvRange.BaseShaderRegister = 5;
	srvRange.OffsetInDescriptorsFromTableStart = 0;

	D3D12_DESCRIPTOR_RANGE uavRange = {};
	uavRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
	uavRange.NumDescriptors = 2;
	uavRange.BaseShaderRegister = 0;
	uavRange.OffsetInDescriptorsFromTableStart = 0;

	D3D12_ROOT_PARAMETER params[8] = {};
	params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	params[0].Constants.ShaderRegister = 0;
	params[0].Constants.Num32BitValues = 8;
	for (uint32_t i = 0; i < 5; ++i)
	{
		params[1 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		params[1 + i].Descriptor.ShaderRegister = i;
	}
	params[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[6].DescriptorTable.NumDescriptorRanges = 1;
	params[6].DescriptorTable.pDescriptorRanges = &srvRange;
	params[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[7].DescriptorTable.NumDescriptorRanges = 1;
	params[7].DescriptorTable.pDescriptorRanges = &uavRange;

	D3D12_STATIC_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
	sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	sampler.MaxLOD = D3D12_FLOAT32_MAX;
	sampler.ShaderRegister = 0;

	D3D12_ROOT_SIGNATURE_DESC rootDesc = {};
	rootDesc.NumParameters = 8;
	rootDesc.pParameters = params;
	rootDesc.NumStaticSamplers = 1;
	rootDesc.pStaticSamplers = &sampler;

	ID3DBlob* pBlob = nullptr;
	ID3DBlob* pErrors = nullptr;
	HRESULT hr = D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &pBlob, &pErrors);
	SafeRelease(pErrors);
	if (SUCCEEDED(hr))
		hr = m_pDevice->CreateRootSignature(0, pBlob->GetBufferPointer(), pBlob->GetBufferSize(), __uuidof(ID3D12RootSignature), reinterpret_cast<void**>(&m_pRootSignature));
	SafeRelease(pBlob);
	if (FAILED(hr))
	{
		Release();
		return false;
	}

	D3D12_COMPUTE_PIPELINE_STATE_DESC pipelineDesc = {};
	pipelineDesc.pRootSignature = m_pRootSignature;
	pipelineDesc.CS.pShaderBytecode = pShaderBytecode;
	pipelineDesc.CS.BytecodeLength = shaderSize;
	if (FAILED(m_pDevice->CreateComputePipelineState(&pipelineDesc, __uuidof(ID3D12PipelineState), reinterpret_cast<void**>(&m_pPipelineState))))
	{
		Release();
		return false;
	}

	D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
	heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	// Code Modification - BVH DXR Stability: Reserve independent descriptors for in-flight dispatches.
	heapDesc.NumDescriptors = kDescriptorRangeCount * kDescriptorsPerRange;
	heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	if (FAILED(m_pDevice->CreateDescriptorHeap(&heapDesc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void**>(&m_pDescriptorHeap))))
	{
		Release();
		return false;
	}

	m_descriptorSize = m_pDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	return true;
}

bool CSvoBvhHardwareTracePass::Execute(ID3D12GraphicsCommandList* pCommandList, const SSvoBvhHardwareTraceArgs& args, uint64_t submissionFence, uint64_t completedFence)
{
	if (!m_pPipelineState || !pCommandList || !args.sceneAddress)
		return false;

	// Code Modification - BVH DXR Stability: Reuse a range only after the last dispatch that read it completes.
	uint32_t range = 0;
	while (range < kDescriptorRangeCount && m_descriptorFences[range] > completedFence)
		++range;
	if (range == kDescriptorRangeCount)
		return false;
	m_descriptorFences[range] = submissionFence;
	const uint32_t byteOffset = range * kDescriptorsPerRange * m_descriptorSize;
	D3D12_CPU_DESCRIPTOR_HANDLE cpuStart = m_pDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	D3D12_GPU_DESCRIPTOR_HANDLE gpuStart = m_pDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
	cpuStart.ptr += byteOffset;
	gpuStart.ptr += byteOffset;
	// End of Code Modification - BVH DXR Stability
	auto cpuAt = [&](uint32_t index) { D3D12_CPU_DESCRIPTOR_HANDLE h = cpuStart; h.ptr += size_t(index) * m_descriptorSize; return h; };
	auto gpuAt = [&](uint32_t index) { D3D12_GPU_DESCRIPTOR_HANDLE h = gpuStart; h.ptr += uint64_t(index) * m_descriptorSize; return h; };

	// The targets are recreated on resize, so the views are written every dispatch; seven descriptor writes are cheap.
	D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
	srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srv.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	srv.Texture2D.MipLevels = 1;
	m_pDevice->CreateShaderResourceView(args.pRayOrigin, &srv, cpuAt(0));
	m_pDevice->CreateShaderResourceView(args.pRayDirection, &srv, cpuAt(1));

	for (uint32_t i = 0; i < 3; ++i)
	{
		D3D12_SHADER_RESOURCE_VIEW_DESC atlasSrv = {};
		atlasSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		atlasSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
		// A null resource with a view description is a valid "null view": reads return zero for an array that does not
		// exist yet. Such a view still needs a format.
		atlasSrv.Format = args.pMaterialAtlas[i] ? args.materialAtlasFormat[i] : DXGI_FORMAT_R8G8B8A8_UNORM;
		atlasSrv.Texture2DArray.MipLevels = UINT(-1);
		atlasSrv.Texture2DArray.ArraySize = UINT(-1);
		m_pDevice->CreateShaderResourceView(args.pMaterialAtlas[i], &atlasSrv, cpuAt(2 + i));
	}

	D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
	uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
	uav.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	m_pDevice->CreateUnorderedAccessView(args.pOutHit, nullptr, &uav, cpuAt(5));
	uav.Format = DXGI_FORMAT_R32G32_FLOAT;
	m_pDevice->CreateUnorderedAccessView(args.pOutIds, nullptr, &uav, cpuAt(6));

	struct SConstants
	{
		float    sunDirection[4];
		uint32_t targetSize[2];
		uint32_t padding[2];
	} constants;
	constants.sunDirection[0] = args.sunDirection[0];
	constants.sunDirection[1] = args.sunDirection[1];
	constants.sunDirection[2] = args.sunDirection[2];
	constants.sunDirection[3] = args.bSunShadowRay ? 1.0f : 0.0f;
	constants.targetSize[0] = args.width;
	constants.targetSize[1] = args.height;
	// Code Modification - RT Reflection Sun Backface Skip: x = 1 answers back-facing opaque hits without a shadow ray.
	constants.padding[0] = args.bSunShadowBackfaceSkip ? 1u : 0u;
	// End of Code Modification - RT Reflection Sun Backface Skip
	// Code Modification - RT Reflections Vegetation Translucency: y = 1 starts the shadow ray of a back-lit alpha-tested hit on the
	// sun side of its surface, so it reports whether sun light reaches the back of a leaf instead of always hitting the leaf itself.
	constants.padding[1] = args.bSunShadowFromSunSide ? 1u : 0u;
	// End of Code Modification - RT Reflections Vegetation Translucency

	pCommandList->SetDescriptorHeaps(1, &m_pDescriptorHeap);
	pCommandList->SetComputeRootSignature(m_pRootSignature);
	pCommandList->SetPipelineState(m_pPipelineState);
	pCommandList->SetComputeRoot32BitConstants(0, 8, &constants, 0);
	pCommandList->SetComputeRootShaderResourceView(1, args.sceneAddress);
	pCommandList->SetComputeRootShaderResourceView(2, args.instancesAddress);
	pCommandList->SetComputeRootShaderResourceView(3, args.trianglesAddress);
	pCommandList->SetComputeRootShaderResourceView(4, args.attributesAddress);
	pCommandList->SetComputeRootShaderResourceView(5, args.materialsAddress);
	pCommandList->SetComputeRootDescriptorTable(6, gpuAt(0));
	pCommandList->SetComputeRootDescriptorTable(7, gpuAt(5));
	pCommandList->Dispatch((args.width + 7) / 8, (args.height + 7) / 8, 1);
	return true;
}

// Code Modification - RTAO: Native passes of the ray traced ambient occlusion.
CSvoBvhHardwareAOPass::CSvoBvhHardwareAOPass()
	: m_pDevice(nullptr)
	, m_pRootSignature(nullptr)
	, m_pDescriptorHeap(nullptr)
	, m_pConstantBuffer(nullptr)
	, m_pConstantsMapped(nullptr)
	, m_descriptorSize(0)
{
	memset(m_pPipelineStates, 0, sizeof(m_pPipelineStates));
}

CSvoBvhHardwareAOPass::~CSvoBvhHardwareAOPass()
{
	Release();
}

void CSvoBvhHardwareAOPass::Release()
{
	if (m_pConstantBuffer && m_pConstantsMapped)
		m_pConstantBuffer->Unmap(0, nullptr);
	m_pConstantsMapped = nullptr;
	SafeRelease(m_pConstantBuffer);
	SafeRelease(m_pDescriptorHeap);
	for (ID3D12PipelineState*& pState : m_pPipelineStates)
		SafeRelease(pState);
	SafeRelease(m_pRootSignature);
	SafeRelease(m_pDevice);
	memset(m_descriptorFences, 0, sizeof(m_descriptorFences));
	memset(m_constantFences, 0, sizeof(m_constantFences));
	m_currentConstantSlot = 0;
}

bool CSvoBvhHardwareAOPass::Init(ID3D12Device* pDevice, const void* const pShaderBytecode[ePass_Count], const size_t shaderSize[ePass_Count])
{
	Release();
	if (!pDevice)
		return false;
	for (uint32_t i = 0; i < ePass_Count; ++i)
		if (!pShaderBytecode[i] || !shaderSize[i])
			return false;

	ID3D12Device* pLocalDevice = pDevice;
	pLocalDevice->AddRef();

	// Root layout, matching the registers of SvoBvhHardwareAO.hlsl:
	//   0      constant buffer view b0 (per frame constants, upload heap)
	//   1      constants b1 (4 x 32 bit, per dispatch)
	//   2..6   root views t0..t4 (scene, instances, triangles, attributes, materials)
	//   7      table: t5..t16
	//   8      table: u0..u2
	D3D12_DESCRIPTOR_RANGE srvRange = {};
	srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	srvRange.NumDescriptors = kSvoBvhHardwareAOSrvCount;
	srvRange.BaseShaderRegister = 5;

	D3D12_DESCRIPTOR_RANGE uavRange = {};
	uavRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
	uavRange.NumDescriptors = 3;
	uavRange.BaseShaderRegister = 0;

	D3D12_ROOT_PARAMETER params[9] = {};
	params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	params[0].Descriptor.ShaderRegister = 0;
	params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	params[1].Constants.ShaderRegister = 1;
	params[1].Constants.Num32BitValues = 4;
	for (uint32_t i = 0; i < 5; ++i)
	{
		params[2 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
		params[2 + i].Descriptor.ShaderRegister = i;
	}
	params[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[7].DescriptorTable.NumDescriptorRanges = 1;
	params[7].DescriptorTable.pDescriptorRanges = &srvRange;
	params[8].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	params[8].DescriptorTable.NumDescriptorRanges = 1;
	params[8].DescriptorTable.pDescriptorRanges = &uavRange;

	D3D12_STATIC_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
	sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	sampler.MaxLOD = D3D12_FLOAT32_MAX;
	sampler.ShaderRegister = 0;

	D3D12_ROOT_SIGNATURE_DESC rootDesc = {};
	rootDesc.NumParameters = 9;
	rootDesc.pParameters = params;
	rootDesc.NumStaticSamplers = 1;
	rootDesc.pStaticSamplers = &sampler;

	ID3D12RootSignature* pRootSignature = nullptr;
	ID3D12PipelineState* pStates[ePass_Count] = {};
	ID3D12DescriptorHeap* pHeap = nullptr;
	ID3D12Resource* pConstants = nullptr;
	void* pMapped = nullptr;

	ID3DBlob* pBlob = nullptr;
	ID3DBlob* pErrors = nullptr;
	HRESULT hr = D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &pBlob, &pErrors);
	SafeRelease(pErrors);
	if (SUCCEEDED(hr))
		hr = pLocalDevice->CreateRootSignature(0, pBlob->GetBufferPointer(), pBlob->GetBufferSize(), __uuidof(ID3D12RootSignature), reinterpret_cast<void**>(&pRootSignature));
	SafeRelease(pBlob);

	for (uint32_t i = 0; SUCCEEDED(hr) && i < ePass_Count; ++i)
	{
		D3D12_COMPUTE_PIPELINE_STATE_DESC pipelineDesc = {};
		pipelineDesc.pRootSignature = pRootSignature;
		pipelineDesc.CS.pShaderBytecode = pShaderBytecode[i];
		pipelineDesc.CS.BytecodeLength = shaderSize[i];
		hr = pLocalDevice->CreateComputePipelineState(&pipelineDesc, __uuidof(ID3D12PipelineState), reinterpret_cast<void**>(&pStates[i]));
	}

	if (SUCCEEDED(hr))
	{
		D3D12_DESCRIPTOR_HEAP_DESC heapDesc = {};
		heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
		heapDesc.NumDescriptors = kDescriptorRangeCount * kDescriptorsPerRange;
		heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
		hr = pLocalDevice->CreateDescriptorHeap(&heapDesc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void**>(&pHeap));
	}

	if (SUCCEEDED(hr))
	{
		D3D12_HEAP_PROPERTIES heap = {};
		heap.Type = D3D12_HEAP_TYPE_UPLOAD;
		D3D12_RESOURCE_DESC desc = {};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		desc.Width = uint64_t(kConstantSlots) * kConstantSize;
		desc.Height = 1;
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.SampleDesc.Count = 1;
		desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		hr = pLocalDevice->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
		                                           __uuidof(ID3D12Resource), reinterpret_cast<void**>(&pConstants));
		if (SUCCEEDED(hr))
			hr = pConstants->Map(0, nullptr, &pMapped);
	}

	if (FAILED(hr))
	{
		SafeRelease(pConstants);
		SafeRelease(pHeap);
		for (ID3D12PipelineState*& pState : pStates)
			SafeRelease(pState);
		SafeRelease(pRootSignature);
		SafeRelease(pLocalDevice);
		return false;
	}

	m_pDevice = pLocalDevice;
	for (uint32_t i = 0; i < ePass_Count; ++i)
		m_pPipelineStates[i] = pStates[i];
	m_pDescriptorHeap = pHeap;
	m_pConstantBuffer = pConstants;
	m_pConstantsMapped = static_cast<uint8_t*>(pMapped);
	m_descriptorSize = m_pDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	// Published last: the render thread tests IsReady() once the worker reports completion.
	m_pRootSignature = pRootSignature;
	return true;
}

bool CSvoBvhHardwareAOPass::BeginFrame(const void* pConstants, size_t size, uint64_t submissionFence, uint64_t completedFence)
{
	if (!IsReady() || size > kConstantSize)
		return false;

	// A slot is reused only after the GPU finished the frame that read it.
	uint32_t slot = 0;
	while (slot < kConstantSlots && m_constantFences[slot] > completedFence)
		++slot;
	if (slot == kConstantSlots)
		return false;
	m_constantFences[slot] = submissionFence;
	m_currentConstantSlot = slot;
	memcpy(m_pConstantsMapped + size_t(slot) * kConstantSize, pConstants, size);
	return true;
}

bool CSvoBvhHardwareAOPass::Execute(ID3D12GraphicsCommandList* pCommandList, EPass pass, const SSvoBvhHardwareAOArgs& args, uint64_t submissionFence, uint64_t completedFence)
{
	if (!IsReady() || !pCommandList || pass >= ePass_Count)
		return false;

	uint32_t range = 0;
	while (range < kDescriptorRangeCount && m_descriptorFences[range] > completedFence)
		++range;
	if (range == kDescriptorRangeCount)
		return false;
	m_descriptorFences[range] = submissionFence;
	const uint32_t byteOffset = range * kDescriptorsPerRange * m_descriptorSize;
	D3D12_CPU_DESCRIPTOR_HANDLE cpuStart = m_pDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
	D3D12_GPU_DESCRIPTOR_HANDLE gpuStart = m_pDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
	cpuStart.ptr += byteOffset;
	gpuStart.ptr += byteOffset;
	auto cpuAt = [&](uint32_t index) { D3D12_CPU_DESCRIPTOR_HANDLE h = cpuStart; h.ptr += size_t(index) * m_descriptorSize; return h; };
	auto gpuAt = [&](uint32_t index) { D3D12_GPU_DESCRIPTOR_HANDLE h = gpuStart; h.ptr += uint64_t(index) * m_descriptorSize; return h; };

	for (uint32_t i = 0; i < kSvoBvhHardwareAOSrvCount; ++i)
	{
		D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
		srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		// A null resource with a view description is a valid null view: reads return zero.
		srv.Format = args.srvFormat[i] != DXGI_FORMAT_UNKNOWN ? args.srvFormat[i] : DXGI_FORMAT_R8G8B8A8_UNORM;
		if (args.srvArray[i])
		{
			srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
			srv.Texture2DArray.MipLevels = UINT(-1);
			srv.Texture2DArray.ArraySize = UINT(-1);
		}
		else
		{
			srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
			srv.Texture2D.MipLevels = 1;
		}
		m_pDevice->CreateShaderResourceView(args.pSrv[i], &srv, cpuAt(i));
	}
	for (uint32_t i = 0; i < 3; ++i)
	{
		D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
		uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
		uav.Format = args.uavFormat[i] != DXGI_FORMAT_UNKNOWN ? args.uavFormat[i] : DXGI_FORMAT_R8G8B8A8_UNORM;
		m_pDevice->CreateUnorderedAccessView(args.pUav[i], nullptr, &uav, cpuAt(kSvoBvhHardwareAOSrvCount + i));
	}

	pCommandList->SetDescriptorHeaps(1, &m_pDescriptorHeap);
	pCommandList->SetComputeRootSignature(m_pRootSignature);
	pCommandList->SetPipelineState(m_pPipelineStates[pass]);
	pCommandList->SetComputeRootConstantBufferView(0, m_pConstantBuffer->GetGPUVirtualAddress() + uint64_t(m_currentConstantSlot) * kConstantSize);
	pCommandList->SetComputeRoot32BitConstants(1, 4, args.dispatchConstants, 0);
	pCommandList->SetComputeRootShaderResourceView(2, args.sceneAddress);
	pCommandList->SetComputeRootShaderResourceView(3, args.instancesAddress);
	pCommandList->SetComputeRootShaderResourceView(4, args.trianglesAddress);
	pCommandList->SetComputeRootShaderResourceView(5, args.attributesAddress);
	pCommandList->SetComputeRootShaderResourceView(6, args.materialsAddress);
	pCommandList->SetComputeRootDescriptorTable(7, gpuAt(0));
	pCommandList->SetComputeRootDescriptorTable(8, gpuAt(kSvoBvhHardwareAOSrvCount));
	pCommandList->Dispatch((args.width + 7) / 8, (args.height + 7) / 8, 1);
	return true;
}
// End of Code Modification - RTAO
// End of Code Modification - SVOGI Triangle Reflections Hardware Scene
