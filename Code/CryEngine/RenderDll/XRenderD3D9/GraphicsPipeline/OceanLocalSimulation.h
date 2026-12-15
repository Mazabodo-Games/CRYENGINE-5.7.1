// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Ocean Local Simulation GPU: Whole file is new.
// GPU side of the shallow-water simulation of a WaterInteractionArea box (OceanLocalSim.cfx) and the dense mesh that
// draws the box. The 3D engine captures the ground, evaluates the ocean along the border and lists the moving objects;
// the render element of the ocean runs these passes once per frame before the water is drawn.
#pragma once

#include <CryRenderer/RenderElements/CREWaterOcean.h>
#include "Common/ComputeRenderPass.h"
#include "../../Common/TypedConstantBuffer.h"

class CGraphicsPipeline;

class COceanLocalSimulationGpu
{
public:
	COceanLocalSimulationGpu() = default;
	~COceanLocalSimulationGpu();

	//! Advances the simulation sent by the 3D engine once per frame. Returns the texture for the ocean shader, or null
	//! while there is nothing to draw (no active box, shaders still compiling). The state is kept while the box exists,
	//! so returning to it resumes the same water; it is freed when the 3D engine stops sending the ground.
	CTexture* Update(const CREWaterOcean::SWaterOceanParam& param, CGraphicsPipeline& graphicsPipeline);
	void      Release();

private:
	struct SConstants
	{
		Vec4 grid;     // x = cells along x, y = cells along y, z = cell size (m), w = step time (s)
		Vec4 physics;  // x = depth of the ocean wave speed (m), y = foam generation, z = object push strength, w = border band (cells)
		Vec4 box;      // xy = grid minimum corner, zw = grid size (m)
		Vec4 border;   // xy = texels of the coarse ocean grid, z = number of water sources, w = number of objects
		// Code Modification - Ocean Local Simulation River: x = inflow side, y = inflow surface (m), z = inflow speed (m/s), w = 1 for water of its own.
		Vec4 flow;
		Vec4 inflow;   // x = first, y = last cell along the inflow side
		// End of Code Modification - Ocean Local Simulation River
		Vec4 objects[2 * CREWaterOcean::SWaterOceanParam::LocalSimMaxObjects];
		Vec4 sources[CREWaterOcean::SWaterOceanParam::LocalSimMaxSources]; // Code Modification - Ocean Local Simulation Source: xy = world position, z = radius (m), w = rise per second (m/s).
		Vec4 sourceParams[CREWaterOcean::SWaterOceanParam::LocalSimMaxSources]; // Code Modification - Ocean Local Simulation Source Impact: x = source height (m), y = eddy time (s).
		Vec4 breaking; // Code Modification - Ocean Local Simulation Breaking: x = on, y = plunge of this wave height (0..1), z = wave height (m).
	};

	bool PrepareTextures(int sizeX, int sizeY, bool& bRecreated);
	void CreatePasses(CGraphicsPipeline& graphicsPipeline);
	bool Run(CComputeRenderPass& pass, CDeviceCommandListRef RESTRICT_REFERENCE commandList);

private:
	_smart_ptr<CTexture>                       m_pStateA;
	_smart_ptr<CTexture>                       m_pStateB;
	_smart_ptr<CTexture>                       m_pRender;
	std::unique_ptr<CComputeRenderPass>        m_pPassInit;
	std::unique_ptr<CComputeRenderPass>        m_pPassVelocity;
	std::unique_ptr<CComputeRenderPass>        m_pPassHeight;
	std::unique_ptr<CComputeRenderPass>        m_pPassRender;
	CTypedConstantBuffer<SConstants, 256>      m_constants;
	CGraphicsPipeline*                         m_pGraphicsPipeline = nullptr;
	uint32                                     m_generation = 0;
	int                                        m_lastFrameId = -1;
	bool                                       m_bInitialized = false;
	bool                                       m_bRendered = false;
	bool                                       m_bRenderValid = false; // Code Modification - Ocean Local Simulation Pause: m_pRender holds the current water.
};

//! Dense grid drawn over the simulated box (plus a margin) with the ocean shader, so the simulation has enough vertices
//! wherever the camera is, independent of how coarse the ocean mesh is there. Vertex layout: st = (u, -1 - v), which
//! the shader recognises by the negative st.y; the ocean mesh itself never uses negative texture coordinates.
class COceanLocalSimPatch
{
public:
	COceanLocalSimPatch() = default;
	~COceanLocalSimPatch();

	//! Builds the buffers for a grid of quads x quads in the topology of the ocean's pipeline states.
	bool Prepare(int quads, bool bTriangleList);
	void Release();

	const CDeviceInputStream* GetVertexStreams() const { return m_vertexStreams; }
	const CDeviceInputStream* GetIndexStream() const   { return m_indexStream; }
	uint32                    GetIndexCount() const    { return m_indexCount; }

private:
	stream_handle_t           m_vertexBuffer = ~0u;
	stream_handle_t           m_indexBuffer = ~0u;
	const CDeviceInputStream* m_vertexStreams = nullptr;
	const CDeviceInputStream* m_indexStream = nullptr;
	uint32                    m_indexCount = 0;
	int                       m_quads = 0;
	bool                      m_bTriangleList = false;
};
// End of Code Modification - Ocean Local Simulation GPU
