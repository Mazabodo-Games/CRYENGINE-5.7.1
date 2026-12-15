// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Ocean Local Simulation: Whole file is new.
// A WaterInteractionArea box with SimulateWater turns the ocean inside it into a real shallow-water simulation while
// the camera is near it. The ground of the box is read once from the terrain and the physics proxies of the static
// objects (their simplified collision geometry), so the water runs up the beach, wraps around rocks and piers and is
// blocked by walls. The ocean outside drives the water through the border of the box, moving physical objects push
// it, and the result is uploaded every frame as a small float texture that the ocean shader blends in.
#pragma once

#include "Cry3DEngineBase.h"
// Code Modification - Ocean Local Simulation GPU: The GPU simulation is described to the renderer in the ocean parameters.
#include <CryRenderer/RenderElements/CREWaterOcean.h>
// End of Code Modification - Ocean Local Simulation GPU

struct SOceanShoreWaveSettings;
class COceanShoreField;

class COceanLocalSim : public Cry3DEngineBase
{
public:
	COceanLocalSim() = default;
	~COceanLocalSim();

	//! Advances the simulation of the active simulated box for this frame (general pass only) and uploads it.
	//! pShoreField may be null when the shoreline waves are off; the border then holds the calm ocean.
	//! Returns true when a simulation texture is ready for rendering.
	bool Update(const SRenderingPassInfo& passInfo, float waterLevel, const SOceanShoreWaveSettings& shore,
	            const COceanShoreField* pShoreField, float shoreTime);
	void Release();

	int  GetTextureId() const { return m_ready ? m_textureId : 0; }
	//! xy = world position of the grid's minimum corner, zw = 1 / grid size in meters.
	Vec4 GetParams0() const;
	//! x = cell size (m), y = width of the border blend (m), z = 1 when valid, w = height that counts as a full crest (m).
	Vec4 GetParams1() const;

	void GetMemoryUsage(ICrySizer* pSizer) const;

	// Code Modification - Ocean Local Simulation GPU: e_WaterOceanLocalSim 1 runs the solver on the GPU at a much finer
	// cell size; this side then only captures the ground, evaluates the ocean along the border and lists the objects.
	//! Writes everything the renderer needs for this frame (GPU inputs, or the CPU texture, and the dense box mesh).
	void FillOceanParam(CREWaterOcean::SWaterOceanParam& param) const;
	// End of Code Modification - Ocean Local Simulation GPU

	// Code Modification - Ocean Local Simulation River: A box with water of its own may lie far from any visible sea,
	// where the occlusion test of the ocean would skip the render element that draws it.
	//! True while the box near the camera simulates water independent of the ocean.
	bool HasActiveIndependentWater() const;
	// End of Code Modification - Ocean Local Simulation River

private:
	void  Reset(const SOceanInteractionAreaDesc& desc, uint32 areaId, float waterLevel);
	bool  CaptureGround();
	void  InitializeWater();
	void  Step(float dt);
	void  AdvectVelocities(float dt);
	void  IntegrateVelocities(float dt);
	void  IntegrateHeights(float dt);
	void  UpdateFoam(float dt, const std::vector<float>& previousEta);
	void  PrepareBorder(const SOceanShoreWaveSettings& shore, const COceanShoreField* pShoreField, float time);
	void  ApplyBorder(float dt);
	void  ApplyObjects(float dt, float waterLevel);
	void  Upload();
	void  DebugDraw(float waterLevel) const;

	float BorderTargetHeight(const Vec2& worldXY, float time, const SOceanShoreWaveSettings& shore, const COceanShoreField& field, Vec2& waveDirection) const;

	// Code Modification - Ocean Local Simulation GPU: Inputs of the GPU solver.
	void  UploadGround();
	void  PrepareCoarseBorder(const SOceanShoreWaveSettings& shore, const COceanShoreField* pShoreField, float time);
	void  CollectObjects(float waterLevel);
	// End of Code Modification - Ocean Local Simulation GPU
	void  CollectSources(float pourTime); // Code Modification - Ocean Local Simulation Source: pourTime = simulated time of this frame (Source Limit).

	// Code Modification - Ocean Local Simulation Ground: Top of the visible solid meshes per column, see CaptureGround.
	void  RasterizeVisibleGeometry(float bottom, float rayTop, std::vector<IPhysicalEntity*>& rasterizedPhysics);
	void  RasterizeTriangle(const Vec3& v0, const Vec3& v1, const Vec3& v2, bool upFacing, float bottom, float rayTop);
	void  AddSurfaceSample(int cell, float z, bool upFacing, float rayTop);
	// End of Code Modification - Ocean Local Simulation Ground

	// Code Modification - Ocean Local Simulation River
	bool  IsIndependent() const { return m_gpu && m_desc.independentWater; }
	// Code Modification - Ocean Local Simulation Pause: Keeps drawing the last water without advancing it.
	void  Pause();
	// End of Code Modification - Ocean Local Simulation Pause
	void  UpdateInflowSurface();
	//! e_WaterOceanLocalSimGround and e_WaterOceanLocalSimIndependent replace the box properties when not -1;
	//! e_WaterOceanLocalSimInflow 0 turns the inflow off.
	static void ApplyConsoleOverrides(SOceanInteractionAreaDesc& desc);
	// End of Code Modification - Ocean Local Simulation River

	int   CellIndex(int x, int y) const  { return y * m_sizeX + x; }
	int   FaceUIndex(int x, int y) const { return y * (m_sizeX + 1) + x; }
	int   FaceVIndex(int x, int y) const { return y * m_sizeX + x; }
	float Depth(int cell) const          { return max(m_eta[cell] - m_ground[cell], 0.0f); }
	// Depth that carries the flow. Shallow water keeps the full nonlinear depth, so waves steepen into bores and run
	// up the beach; offshore the part above or below the still water counts less, because without the dispersion of
	// real waves every swell would otherwise steepen into a bore long before it reaches the shallows.
	float TransportDepth(int cell) const
	{
		const float depth = Depth(cell);
		const float stillDepth = max(-m_ground[cell], 0.0f);
		const float nonlinearity = 0.35f + 0.65f * clamp_tpl(1.0f - stillDepth / 1.5f, 0.0f, 1.0f);
		return max(stillDepth + (depth - stillDepth) * nonlinearity, 0.0f);
	}

private:
	// Cell centred: ground (effective, relative to the water level), water surface (relative to the water level), foam.
	std::vector<float> m_ground;
	std::vector<float> m_groundRaw;
	std::vector<float> m_eta;
	std::vector<float> m_foam;
	// Staggered velocities: u on the faces between columns ((sizeX + 1) * sizeY), v between rows (sizeX * (sizeY + 1)).
	std::vector<float> m_u;
	std::vector<float> m_v;
	// Scratch buffers reused every step.
	std::vector<float> m_scratchU;
	std::vector<float> m_scratchV;
	std::vector<float> m_scratchCell;
	std::vector<float> m_scratchFoam;
	std::vector<float> m_outflowScale;
	std::vector<float> m_borderWeight;
	// Cells of the border band and, per frame, the ocean they are driven towards: x = surface, yz = velocity, w = 1
	// when the cell is driven (land above the water is left alone).
	std::vector<int>   m_borderList;
	std::vector<Vec4>  m_borderTargets;
	std::vector<Vec4>  m_texels;

	SOceanInteractionAreaDesc m_desc;
	uint32 m_areaId = 0;
	Vec2   m_origin = Vec2(ZERO);
	float  m_cellSize = 1.0f;
	int    m_sizeX = 0;
	int    m_sizeY = 0;
	int    m_borderCells = 0;
	float  m_borderFraction = 0.0f;
	bool   m_hasStaticObjects = false;
	float  m_waterLevel = 0.0f;
	float  m_maxDepth = 2.5f;
	float  m_crestHeight = 0.6f;
	float  m_foamLevel = 1.0f;
	// Code Modification - Ocean Local Simulation Breaking: How the waves of the current height break, see FillOceanParam.
	Vec4   m_breaking = Vec4(ZERO);
	// End of Code Modification - Ocean Local Simulation Breaking
	int    m_captureRow = 0;
	bool   m_groundReady = false;
	bool   m_ready = false;
	bool   m_paused = false; // Code Modification - Ocean Local Simulation Pause: Drawn as it was, not simulated, this frame.
	bool   m_boxVisible = true; // Code Modification - Ocean Local Simulation Pause: The box is inside the main view this frame.
	int    m_textureId = 0;
	int    m_textureSizeX = 0;
	int    m_textureSizeY = 0;

	// Code Modification - Ocean Local Simulation GPU: State of the GPU path (m_gpu), see FillOceanParam.
	bool                 m_gpu = false;
	// Cells whose column may hold a static object and needs a ray; all others take the terrain height.
	std::vector<uint8>   m_rayMask;
	int                  m_captureCell = 0;
	int                  m_groundTextureId = 0;
	int                  m_borderTextureId = 0;
	int                  m_borderSizeX = 0;
	int                  m_borderSizeY = 0;
	std::vector<int>     m_borderCoarseList;
	std::vector<Vec4>    m_borderTexels;
	uint32               m_generation = 0;
	float                m_stepTime = 0.0f;
	int                  m_objectCount = 0;
	Vec4                 m_objects[2 * CREWaterOcean::SWaterOceanParam::LocalSimMaxObjects];
	// End of Code Modification - Ocean Local Simulation GPU

	// Code Modification - Ocean Local Simulation Ground: Surfaces of the visible meshes found in each column while
	// capturing (relative to the world, not the water level): the highest upward face below the ray start, and the
	// lowest upward and downward faces above it. A column whose solid reaches past the ray start is a wall up to it.
	std::vector<float>   m_visibleTop;
	std::vector<float>   m_upAbove;
	std::vector<float>   m_downAbove;
	int                  m_rasterizedObjects = 0;
	int                  m_rasterizedTriangles = 0;
	// End of Code Modification - Ocean Local Simulation Ground

	// Code Modification - Ocean Local Simulation River: Side the water enters through (0 none, 1 = -x, 2 = +x,
	// 3 = -y, 4 = +y) and its surface relative to the water level.
	int                  m_inflowSide = 0;
	float                m_inflowSurface = 0.0f;
	// Cells along the inflow side (y for the x sides, x for the y sides) the water enters through.
	int                  m_inflowFirst = 0;
	int                  m_inflowLast = -1;
	// End of Code Modification - Ocean Local Simulation River

	// Code Modification - Ocean Local Simulation Source: Water sources inside the box this frame, see CollectSources.
	int                  m_sourceCount = 0;
	Vec4                 m_sources[CREWaterOcean::SWaterOceanParam::LocalSimMaxSources];
	// End of Code Modification - Ocean Local Simulation Source
	// Code Modification - Ocean Local Simulation Source Impact: Height and eddy time of each source, see CollectSources.
	Vec4                 m_sourceParams[CREWaterOcean::SWaterOceanParam::LocalSimMaxSources];
	// End of Code Modification - Ocean Local Simulation Source Impact

	// Debug statistics of the last update.
	float  m_lastUpdateMs = 0.0f;
	int    m_lastSubsteps = 0;
	int    m_lastObjects = 0;
	int    m_wetCells = 0;
};
// End of Code Modification - Ocean Local Simulation
