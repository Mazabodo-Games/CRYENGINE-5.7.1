// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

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

// Code Modification - RTAO Instance Masks: Ray queries can leave out whole categories of instances. Reflections keep
// tracing with 0xFF and see everything, as before.
enum ESvoBvhHardwareInstanceMask : uint8_t
{
	eSvoBvhHardwareMask_Static     = 0x01,
	eSvoBvhHardwareMask_Terrain    = 0x02, // heightmap tiles, a coarse grid that would occlude the terrain it approximates
	eSvoBvhHardwareMask_Vegetation = 0x04,
	eSvoBvhHardwareMask_Dynamic    = 0x08, // characters, attachments and cloth
	// Code Modification - RT Sun Shadows Merged Vegetation: Auto-merged vegetation, refitted only every few frames. Reflections
	// and AO still see it (they trace 0xFF / without terrain); the sun shadow rays leave it out and keep the map shadow instead.
	eSvoBvhHardwareMask_MergedVegetation = 0x10,
	// End of Code Modification - RT Sun Shadows Merged Vegetation
	// Code Modification - RT Player Body: Meshes that only shadow rays or only reflection rays may hit (ESvoBvhInstanceFlags 64
	// and 128, from r_RT_Reflections_PlayerBody). Each carries only its own bit, so a ray mask without that bit misses it:
	// reflection rays leave out ShadowOnly, sun shadow and AO rays leave out ReflectionOnly.
	eSvoBvhHardwareMask_ShadowOnly     = 0x20,
	eSvoBvhHardwareMask_ReflectionOnly = 0x40,
	// End of Code Modification - RT Player Body
};
// End of Code Modification - RTAO Instance Masks

struct SSvoBvhHardwareInstance
{
	float    objectToWorld[3][4];
	uint32_t meshIndex;
	bool     bAlphaTest;
	uint8_t  instanceMask = eSvoBvhHardwareMask_Static; // Code Modification - RTAO Instance Masks
};

class CSvoBvhHardwareScene
{
public:
	CSvoBvhHardwareScene();
	~CSvoBvhHardwareScene();

	// False when the device has no inline ray queries (needs ray tracing tier 1.1); the caller then stays on software.
	// Code Modification - RT Reflection Fast Trace Structures: Latched here because a refit must use the flags of its build.
	bool Init(ID3D12Device* pDevice, bool fastTraceStructures = false);
	// End of Code Modification - RT Reflection Fast Trace Structures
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
	bool BuildInstances(ID3D12GraphicsCommandList* pCommandList, const SSvoBvhHardwareInstance* pInstances, uint32_t numInstances, bool localDescs,
	                    bool allowUpdate); // Code Modification - DXR TLAS Update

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
	// Code Modification - DXR Instance Upload Ring: The TLAS is rebuilt almost every frame while the GPU still reads the
	// previous instance list; creating a new upload buffer each time stalled the render thread for milliseconds.
	// Buffers the GPU may still read wait here, mapped, until their fence completes and they are written again.
	struct SInstanceDescBuffer
	{
		ID3D12Resource* pResource;
		void*           pMapped;
		uint32_t        capacity;
		uint64_t        fence;
	};
	static const size_t                    kMaxSpareInstanceDescs = 4;
	std::vector<SInstanceDescBuffer>       m_spareInstanceDescs;
	void                                   ReleaseSpareInstanceDescs(bool retire);
	// End of Code Modification - DXR Instance Upload Ring
	// Code Modification - DXR TLAS Update: Poses move every frame while the instance list stays the same; the top level is
	// then updated in place, and rebuilt when the list changes or after a number of updates (bounds grow looser).
	uint64_t                               m_topLevelSignature = 0;
	uint32_t                               m_topLevelInstances = 0;
	uint32_t                               m_topLevelUpdates = 0;
	bool                                   m_topLevelUpdatable = false;
	bool                                   m_fastTraceStructures = false; // Code Modification - RT Reflection Fast Trace Structures
	// End of Code Modification - DXR TLAS Update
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
	bool                      bSunShadowBackfaceSkip; // Code Modification - RT Reflection Sun Backface Skip
	bool                      bSunShadowFromSunSide;  // Code Modification - RT Reflections Vegetation Translucency: back-lit alpha-tested hits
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

// Code Modification - RTAO: Native passes of the ray traced ambient occlusion (SvoBvhHardwareAO.hlsl).
// Everything one dispatch reads and writes. Textures are passed as resources with the format of their views, because
// the views are written into this pass' own descriptor heap; buffers are bound by address. A null resource gets a
// null view, which reads zero.
enum { kSvoBvhHardwareAOSrvCount = 14 };  // t5..t18 (t17, t18: far field, Code Modification - RTAO Far Field)

struct SSvoBvhHardwareAOArgs
{
	D3D12_GPU_VIRTUAL_ADDRESS sceneAddress;      // 0 while there is no acceleration structure (no ray query runs then)
	D3D12_GPU_VIRTUAL_ADDRESS instancesAddress;
	D3D12_GPU_VIRTUAL_ADDRESS trianglesAddress;
	D3D12_GPU_VIRTUAL_ADDRESS attributesAddress;
	D3D12_GPU_VIRTUAL_ADDRESS materialsAddress;
	ID3D12Resource*           pSrv[kSvoBvhHardwareAOSrvCount]; // t5..t18, see SvoBvhHardwareAO.hlsl
	DXGI_FORMAT               srvFormat[kSvoBvhHardwareAOSrvCount];
	bool                      srvArray[kSvoBvhHardwareAOSrvCount]; // texture array views (the material atlases)
	ID3D12Resource*           pUav[3];           // u0..u2
	DXGI_FORMAT               uavFormat[3];
	uint32_t                  dispatchConstants[4];
	uint32_t                  width;             // threads, in pixels or traced cells
	uint32_t                  height;
};

class CSvoBvhHardwareAOPass
{
public:
	enum EPass { ePass_Trace, ePass_Temporal, ePass_Filter, ePass_Composite, ePass_Count };
	enum { kConstantSize = 512 };

	CSvoBvhHardwareAOPass();
	~CSvoBvhHardwareAOPass();

	// Creates the root signature and the pipelines from SvoBvhHardwareAO.hlsl compiled as cs_6_5. Driver compilation
	// of the pipelines takes long enough to be done on a worker thread before the passes are first used.
	bool Init(ID3D12Device* pDevice, const void* const pShaderBytecode[ePass_Count], const size_t shaderSize[ePass_Count]);
	void Release();
	bool IsReady() const { return m_pRootSignature != nullptr; }

	// Uploads the constants every dispatch of this frame reads. False when all upload slots are still in use.
	bool BeginFrame(const void* pConstants, size_t size, uint64_t submissionFence, uint64_t completedFence);

	// Leaves this pass' descriptor heap, root signature and pipeline bound on the command list: the caller must make the
	// renderer rebind its own state afterwards.
	bool Execute(ID3D12GraphicsCommandList* pCommandList, EPass pass, const SSvoBvhHardwareAOArgs& args, uint64_t submissionFence, uint64_t completedFence);

private:
	ID3D12Device*         m_pDevice;
	ID3D12RootSignature*  m_pRootSignature;
	ID3D12PipelineState*  m_pPipelineStates[ePass_Count];
	ID3D12DescriptorHeap* m_pDescriptorHeap;
	ID3D12Resource*       m_pConstantBuffer;   // upload heap, mapped for the lifetime of the buffer
	uint8_t*              m_pConstantsMapped;
	uint32_t              m_descriptorSize;
	enum { kDescriptorRangeCount = 128, kDescriptorsPerRange = kSvoBvhHardwareAOSrvCount + 3, kConstantSlots = 32 };
	uint64_t              m_descriptorFences[kDescriptorRangeCount] = {};
	uint64_t              m_constantFences[kConstantSlots] = {};
	uint32_t              m_currentConstantSlot = 0;
};
// End of Code Modification - RTAO
// End of Code Modification - SVOGI Triangle Reflections Hardware Scene
