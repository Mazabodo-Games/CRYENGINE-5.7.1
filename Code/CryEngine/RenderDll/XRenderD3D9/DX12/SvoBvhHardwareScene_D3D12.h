// Code Modification - SVOGI Triangle Reflections Hardware Scene: Own the native BLAS and TLAS for Hardware DXR reflections.
// This backend traces primary reflection rays with inline ray queries. The renderer selects it through the
// reflection method and backend controls, independently of the diffuse GI mode.
// The native BLASes reference the packed triangle positions also used by software traversal.
// The acceleration structures and dispatch use Direct3D 12 directly.

#pragma once

#include <d3d12.h>
#include <cstdint>
#include <memory> // Code Modification - DXR Warmup
#include <vector>

namespace JobManager { struct SJobState; } // Code Modification - DXR Warmup

// A mesh inside the packed triangle buffer (three float4 corners per triangle, 48 bytes).
struct SSvoBvhHardwareMesh
{
	uint32_t triOffset;
	uint32_t numTriangles;
	// Code Modification - SVOGI Deformable Reflections: Only meshes with changing vertices need updateable BLASes.
	bool     bDeformable;
};

struct SSvoBvhHardwareInstance
{
	float    objectToWorld[3][4];
	uint32_t meshIndex;
	bool     bAlphaTest;
};

class CSvoBvhHardwareScene
{
public:
	CSvoBvhHardwareScene();
	~CSvoBvhHardwareScene();

	// False when the device has no inline ray queries (needs ray tracing tier 1.1); the caller then stays on software.
	bool Init(ID3D12Device* pDevice);
	void Release();
	bool IsSupported() const { return m_pDevice != nullptr; }

	// Code Modification - DXR Warmup: Start the first driver size query after Ray Tracing is requested.
	void WarmUpPrebuild(const SSvoBvhHardwareMesh& mesh, ID3D12Resource* pTriangles);
	bool IsPrebuildPending();
	// End of Code Modification - DXR Warmup

	// Once per frame: frees structures replaced a few frames ago, after the GPU can no longer be reading them.
	// Code Modification - BVH DXR Stability: Retire memory against the graphics queue timeline.
	void BeginFrame(uint64_t submissionFence, uint64_t completedFence);

	// Forgets every bottom level structure. Call when the packed geometry got a new layout.
	void ResetGeometry();
	// Code Modification - Independent Indirect Lighting: Retire hardware scene memory without forgetting device support.
	void RetireScene();
	void CollectRetired(uint64_t completedFence);
	bool HasRetiredResources() const { return !m_retired.empty(); }
	bool HasSceneAllocations() const
	{
		return !m_bottomLevelBuffers.empty() || m_pTopLevel || m_pScratch || m_pRefitBatchScratch || m_pInstanceDescs;
	}
	// End of Code Modification - Independent Indirect Lighting

	// Builds the bottom level structures of the meshes that have none yet. pMeshes is the whole list in packing order;
	// the first GetNumMeshes() entries are already built and are not touched, so a mesh entering the set costs only
	// its own build. The triangle buffer must be readable as a non pixel shader resource while the command list executes.
	bool AppendGeometry(ID3D12GraphicsCommandList* pCommandList, D3D12_GPU_VIRTUAL_ADDRESS triangleBufferAddress,
	                    const SSvoBvhHardwareMesh* pMeshes, uint32_t numMeshes);

	uint32_t GetNumMeshes() const { return uint32_t(m_bottomLevelMeshes.size()); }

	// Code Modification - SVOGI Deformable Reflections: Refresh existing BLASes whose source vertices changed.
	bool UpdateGeometry(ID3D12GraphicsCommandList* pCommandList, D3D12_GPU_VIRTUAL_ADDRESS triangleBufferAddress,
	                    const SSvoBvhHardwareMesh* pMeshes, const uint32_t* pChanged, uint32_t numChanged, bool batchRefits);
	// Code Modification - BVH DXR Refit Batching: Release optional scratch when its runtime control is disabled.
	void DisableRefitBatching();
	// End of Code Modification - BVH DXR Refit Batching
	// End of Code Modification - SVOGI Deformable Reflections

	// Rebuilds the top level structure. Call when an instance moved, appeared or left. Instance i gets InstanceID i.
	bool BuildInstances(ID3D12GraphicsCommandList* pCommandList, const SSvoBvhHardwareInstance* pInstances, uint32_t numInstances);

	bool                      HasScene() const { return m_pTopLevel != nullptr && m_numInstances > 0; }
	D3D12_GPU_VIRTUAL_ADDRESS GetSceneAddress() const { return m_pTopLevel ? m_pTopLevel->GetGPUVirtualAddress() : 0; }

private:
	struct SRetired
	{
		ID3D12Resource* pResource;
		uint64_t        fence;
	};

	ID3D12Resource* CreateBuffer(uint64_t size, D3D12_HEAP_TYPE heapType, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state);
	void            Retire(ID3D12Resource*& pResource);

	ID3D12Device5*                         m_pDevice;
	std::unique_ptr<JobManager::SJobState>  m_pPrebuildJob; // Code Modification - DXR Warmup
	std::vector<ID3D12Resource*>           m_bottomLevelBuffers;   // one per AppendGeometry call, its structures back to back
	ID3D12Resource*                        m_pTopLevel;
	ID3D12Resource*                        m_pScratch;
	// Code Modification - BVH DXR Refit Batching: Keep the regular build scratch available for the serial path.
	ID3D12Resource*                        m_pRefitBatchScratch = nullptr;
	// End of Code Modification - BVH DXR Refit Batching
	ID3D12Resource*                        m_pInstanceDescs;    // upload heap, mapped for the lifetime of the buffer
	void*                                  m_pInstanceDescsMapped;
	uint64_t                               m_scratchSize;
	uint64_t                               m_topLevelSize;
	uint32_t                               m_instanceCapacity;
	uint32_t                               m_numInstances;
	// Code Modification - BVH DXR Stability: Protect TLAS inputs until the GPU completes their build.
	uint64_t                               m_submissionFence = 0;
	uint64_t                               m_completedFence = 0;
	uint64_t                               m_instanceDescsFence = 0;
	// End of Code Modification - BVH DXR Stability
	// Code Modification - SVOGI Deformable Reflections: Retain the parent resource for barriers around an in-place update.
	struct SBottomLevelMesh
	{
		D3D12_GPU_VIRTUAL_ADDRESS address;
		ID3D12Resource* pBatch; // Owned by m_bottomLevelBuffers.
		uint32_t numTriangles;
		bool bDeformable;
		// Code Modification - BVH DXR Refit Batching: Size each scratch slice from the device's update requirements.
		uint64_t updateScratchSize;
		// End of Code Modification - BVH DXR Refit Batching
	};
	std::vector<SBottomLevelMesh>          m_bottomLevelMeshes;
	// End of Code Modification - SVOGI Deformable Reflections
	std::vector<SRetired>                  m_retired;
};

// Everything one dispatch of SvoBvhHardwareTrace.hlsl needs. Textures are passed as resources because their views are
// written into this pass' own descriptor heap; buffers are bound by address.
struct SSvoBvhHardwareTraceArgs
{
	D3D12_GPU_VIRTUAL_ADDRESS sceneAddress;
	D3D12_GPU_VIRTUAL_ADDRESS instancesAddress;
	D3D12_GPU_VIRTUAL_ADDRESS trianglesAddress;
	D3D12_GPU_VIRTUAL_ADDRESS attributesAddress;
	D3D12_GPU_VIRTUAL_ADDRESS materialsAddress;
	ID3D12Resource*           pRayOrigin;       // R32G32B32A32_FLOAT
	ID3D12Resource*           pRayDirection;    // R32G32B32A32_FLOAT
	ID3D12Resource*           pMaterialAtlas[3];        // texture arrays, one per compression format; may be null
	DXGI_FORMAT               materialAtlasFormat[3];
	ID3D12Resource*           pOutHit;          // R32G32B32A32_FLOAT, unordered access
	ID3D12Resource*           pOutIds;          // R32G32_FLOAT, unordered access
	float                     sunDirection[3];
	bool                      bSunShadowRay;
	uint32_t                  width;
	uint32_t                  height;
};

class CSvoBvhHardwareTracePass
{
public:
	CSvoBvhHardwareTracePass();
	~CSvoBvhHardwareTracePass();

	// pShaderBytecode: SvoBvhHardwareTrace.hlsl compiled as cs_6_5.
	bool Init(ID3D12Device* pDevice, const void* pShaderBytecode, size_t shaderSize);
	void Release();
	bool IsReady() const { return m_pPipelineState != nullptr; }

	// Leaves this pass' descriptor heap, root signature and pipeline bound on the command list: the caller must make the
	// renderer rebind its own state afterwards.
	// Code Modification - BVH DXR Stability: Report when no fence-safe descriptor range is available.
	bool Execute(ID3D12GraphicsCommandList* pCommandList, const SSvoBvhHardwareTraceArgs& args, uint64_t submissionFence, uint64_t completedFence);

private:
	ID3D12Device*         m_pDevice;
	ID3D12RootSignature*  m_pRootSignature;
	ID3D12PipelineState*  m_pPipelineState;
	ID3D12DescriptorHeap* m_pDescriptorHeap;
	uint32_t              m_descriptorSize;
	// Code Modification - BVH DXR Stability: Keep the descriptor allocation bounded.
	enum { kDescriptorRangeCount = 16, kDescriptorsPerRange = 7 };
	uint64_t              m_descriptorFences[kDescriptorRangeCount] = {};
	// End of Code Modification - BVH DXR Stability
};
// End of Code Modification - SVOGI Triangle Reflections Hardware Scene
