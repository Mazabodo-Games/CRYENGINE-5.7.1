// Copyright 2007-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once
#include "RendElement.h"

class CDeviceCommandList;
class CWaterStage;
namespace water
{
struct SCompiledWaterOcean;
}

class CREWaterOcean : public CRenderElement
{
public:
	struct SWaterOceanParam
	{
		bool bWaterOceanFFT;

		// Ocean Shore Waves: Per fill-thread data of the Simulated ocean mode. When
		// bShoreWaves is false the renderer compiles and binds exactly the original ocean shader.
		bool bShoreWaves;
		int  shoreFieldTextureId;  //!< RGBA32F field: signed shore distance, depth, direction to shore.
		Vec4 shoreFieldParams;     //!< xy = field window min corner, z = 1 / window size, w = valid.
		Vec4 shoreWaveParams0;     //!< x = height, y = wavelength, z = speed, w = range (meters, m/s).
		Vec4 shoreWaveParams1;     //!< x = breaking, y = foam, z = variation, w = runup.
		// Ocean Clipmap Mesh: x = 1 when the vertex buffer holds world-space rings (xy offsets
		// in meters around the camera) instead of the screen-space grid, y = tessellation multiplier in the breaking band,
		// z = finest vertex spacing, w = half size of the finest level (meters).
		Vec4 oceanMeshParams;
		// x = breaking band width from the shoreline (m), y = its falloff (m), z = snap step (m), w = level count.
		Vec4 oceanMeshParams1;
		// Ocean Breaking Curl: x = barrel curl amount of the breaking crests (0 = the plain leaning profile), y = lip size.
		Vec4 shoreWaveParams2;
		// Ocean Shore Wave Time: x = 1 when y holds a fixed animation time for the shoreline waves.
		Vec4 shoreWaveParams3;
		// Ocean Shore Swash: x = 1 for the sheet running up the beach, y = 1 for wave sets.
		Vec4 shoreWaveParams4;
		// Ocean Local Simulation: RGBA32F simulation of the active box (surface height, foam,
		// depth, wet flag); params0 xy = grid minimum corner, zw = 1 / grid size; params1 x = cell size, y = border
		// blend width, z = valid, w = crest height (meters).
		int  localSimTextureId;
		Vec4 localSimParams0;
		Vec4 localSimParams1;
		// Ocean Local Simulation GPU: Inputs of the GPU simulation (localSimTextureId stays 0, the
		// renderer draws its own result). The ground is kept while the box exists, the rest describes this frame.
		enum { LocalSimMaxObjects = 16 };
		int    localSimGroundTextureId;   //!< RGBA32F, x = ground relative to the water level, one texel per cell.
		int    localSimBorderTextureId;   //!< RGBA32F coarse grid over the box: x = ocean surface outside, yz = direction to the shore.
		uint32 localSimGeneration;        //!< Changes whenever the water must restart at rest.
		Vec4   localSimGrid;              //!< x, y = cells, z = substeps this frame, w = step time (s).
		Vec4   localSimPhysics;           //!< x = depth of the ocean wave speed (m), y = foam generation, z = object push, w = border band (cells).
		Vec4   localSimPatch;             //!< x = margin of the dense mesh around the box (m), y = 1 to draw it, z = flow detail strength.
		int    localSimObjectCount;
		Vec4   localSimObjects[2 * LocalSimMaxObjects]; //!< Footprint min xy, max xy; velocity xyz.
		// Ocean Local Simulation River: x = inflow side (0 none, 1 = -x, 2 = +x, 3 = -y, 4 = +y),
		// y = inflow surface relative to the water level (m), z = inflow speed (m/s), w = 1 when the box holds water of
		// its own instead of being driven by the ocean.
		Vec4   localSimFlow;
		Vec4   localSimInflow; //!< x = first, y = last cell along the inflow side that the water enters through.
		// Ocean Local Simulation Curl: How far the crest of a steep front inside the box leans over it (0 = none).
		float  localSimCurl;
		// Ocean Local Simulation Source: Water sources inside the box: xy = world position of the
		// spot the water lands on, z = its radius (m), w = rise of the water per second in each of its cells (m/s).
		enum { LocalSimMaxSources = 8 };
		int    localSimSourceCount;
		Vec4   localSimSources[LocalSimMaxSources];
		// Ocean Local Simulation Source Impact: x = height of the source relative to the water level
		// (m), y = animation time (s) of the eddies around the spot; zw unused.
		Vec4   localSimSourceParams[LocalSimMaxSources];
		// Ocean Local Simulation Breaking: x = 1 when low waves spill into a wide rounded front instead
		// of a step (e_WaterOceanLocalSimBreaking), y = how far the waves of this height plunge (0 = spill, 1 = plunge),
		// z = wave height (m); w unused.
		Vec4   localSimBreaking;

		SWaterOceanParam()
			: bWaterOceanFFT(false)
			// Ocean Shore Waves: Disabled unless the ocean requests it.
			, bShoreWaves(false)
			, shoreFieldTextureId(0)
			, shoreFieldParams(ZERO)
			, shoreWaveParams0(ZERO)
			, shoreWaveParams1(ZERO)
			// Ocean Clipmap Mesh: The screen-space grid unless the 3D engine says otherwise.
			, oceanMeshParams(ZERO)
			, oceanMeshParams1(ZERO)
			// Ocean Breaking Curl: No barrel unless the 3D engine asks for it.
			, shoreWaveParams2(ZERO)
			, shoreWaveParams3(ZERO)
			, shoreWaveParams4(ZERO) // Ocean Shore Swash
			// Ocean Local Simulation: No simulated box unless the 3D engine provides one.
			, localSimTextureId(0)
			, localSimParams0(ZERO)
			, localSimParams1(ZERO)
			// Ocean Local Simulation GPU: Nothing to simulate unless the 3D engine sends it.
			, localSimGroundTextureId(0)
			, localSimBorderTextureId(0)
			, localSimGeneration(0)
			, localSimGrid(ZERO)
			, localSimPhysics(ZERO)
			, localSimPatch(ZERO)
			, localSimObjectCount(0)
			, localSimFlow(ZERO) // Ocean Local Simulation River
			, localSimInflow(ZERO) // Ocean Local Simulation River
			, localSimCurl(0.0f) // Ocean Local Simulation Curl
			, localSimSourceCount(0) // Ocean Local Simulation Source
			, localSimBreaking(ZERO) // Ocean Local Simulation Breaking
		{}
	};

public:
	CREWaterOcean();
	virtual ~CREWaterOcean();

	virtual void GetMemoryUsage(ICrySizer* pSizer) const override
	{
		pSizer->AddObject(this, sizeof(*this));
	}

	virtual bool            Compile(CRenderObject* pObj, uint64 objFlags, ERenderElementFlags elmFlags, const AABB &localAABB, CRenderView *pRenderView, bool updateInstanceDataOnly) override;
	virtual void            DrawToCommandList(CRenderObject* pObj, const struct SGraphicsPipelinePassContext& ctx, CDeviceCommandList* commandList) override;

	virtual bool            RequestVerticesBuffer(SVF_P3F_C4B_T2F** pOutputVertices, uint8** pOutputIndices, uint32 nVerticesCount, uint32 nIndicesCount, uint32 nIndexSizeof);
	virtual bool            SubmitVerticesBuffer(uint32 nVerticesCount, uint32 nIndicesCount, uint32 nIndexSizeof, SVF_P3F_C4B_T2F* pVertices, uint8* pIndices);
	virtual Vec4*           GetDisplaceGrid() const;

	virtual SHRenderTarget* GetReflectionRenderTarget();

public:
	SWaterOceanParam m_oceanParam[RT_COMMAND_BUF_COUNT];

private:
	struct SUpdateRequest
	{
		uint32           nVerticesCount = 0;
		SVF_P3F_C4B_T2F* pVertices = nullptr;
		uint32           nIndicesCount = 0;
		uint8*           pIndices = nullptr;
		uint32           nIndexSizeof = 0;
		// Ocean Clipmap Mesh: The ring mesh is an indexed triangle list even without hardware
		// tessellation, while the screen-space grid is a strip there; the topology travels with its buffers.
		bool             bTriangleList = false;
	};

private:
	void Create(uint32 nVerticesCount, SVF_P3F_C4B_T2F* pVertices, uint32 nIndicesCount, const void* pIndices, uint32 nIndexSizeof);
	void CreateVertexAndIndexBuffer(threadID threadId);
	void FrameUpdate();
	void ReleaseOcean();

	void PrepareForUse(water::SCompiledWaterOcean& compiledObj, bool bInstanceOnly, CDeviceCommandList& RESTRICT_REFERENCE commandList) const;

	void UpdatePerDrawRS(water::SCompiledWaterOcean& RESTRICT_REFERENCE compiledObj, const SWaterOceanParam& oceanParam, const CWaterStage& waterStage);
	// Ocean Shore Waves: Also receives the fill-thread parameters for the shoreline wave constants.
	void UpdatePerDrawCB(water::SCompiledWaterOcean& RESTRICT_REFERENCE compiledObj, const CRenderObject& renderObj, const SWaterOceanParam& oceanParam) const;
	void UpdateVertex(water::SCompiledWaterOcean& compiledObj, int32 primType);

private:
	std::unique_ptr<water::SCompiledWaterOcean> m_pCompiledObject;

	std::unique_ptr<SHRenderTarget>             m_pRenderTarget;

	stream_handle_t                             m_vertexBufferHandle;
	stream_handle_t                             m_indexBufferHandle;

	uint32                      m_nVerticesCount;
	uint32                      m_nIndicesCount;
	uint32                      m_nIndexSizeof;
	// Ocean Clipmap Mesh: Topology of the buffers currently in use, see SUpdateRequest.
	bool                        m_bTriangleListMesh = false;

	std::vector<SUpdateRequest> m_verticesUpdateRequests[RT_COMMAND_BUF_COUNT];

};
