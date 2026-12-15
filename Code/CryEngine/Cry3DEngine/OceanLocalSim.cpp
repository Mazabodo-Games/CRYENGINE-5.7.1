// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Ocean Local Simulation: Whole file is new, see OceanLocalSim.h for the purpose.
#include "StdAfx.h"
#include "OceanLocalSim.h"
#include "OceanShoreField.h"
#include "WaterRippleManager.h"
#include "terrain.h"
#include "3dEngine.h"

namespace
{
const float kGravity = 9.81f;
// Water thinner than this counts as dry and is removed, so wet films never creep over the whole beach.
const float kDryDepth = 0.004f;
// Rendered depth below which a cell shows the ground instead of water.
const float kWetRenderDepth = 0.01f;
const float kMaxVelocity = 10.0f;
// Limits the push of a sudden height jump (a wall, a waterfall edge) so one step cannot fling the water.
const float kMaxAcceleration = 40.0f;
// Quadratic bed friction (divided by the depth, so it mostly slows the thin swash) and a light linear damping.
const float kBedFriction = 0.012f;
const float kDamping = 0.03f;
const int   kMaxCellsPerAxis = 256;
const int   kMaxSubsteps = 8;
const float kCourant = 0.35f;
// The ground is read over several frames so the first activation never stalls a frame.
const int   kGroundRaysPerFrame = 4096;
// Rays start this far above the water level: higher parts of piers and rocks never touch the water anyway, and a
// deck high above the surface would otherwise hide the water below it.
const float kGroundRayClearance = 3.0f;
// Dry cells are drawn this far below the ground so the water surface hides under the sand and rocks. They follow the
// ground up to kDryRenderCeiling above the water: a wet cell next to them on a rock then meets them inside the rock
// instead of spiking down to the sea, while the surface never rises into tall objects such as decks.
const float kDryRenderOffset = 0.5f;
const float kDryRenderCeiling = 1.5f;
// A film of water thinner than this sinks into the ground as it thins out: drawn at its real height it would lie
// exactly on the sand and rocks and flicker through them.
const float kThinFilmDepth = 0.08f;
// Code Modification - Ocean Local Simulation GPU: The GPU solver affords far finer cells than the CPU one; the ground
// is then read with more rays per frame, and the ocean along the border is evaluated on a coarse grid of about a meter,
// which is plenty for the swell and keeps that CPU work independent of the cell size.
const int   kMaxCellsPerAxisGpu = 1024;
const int   kMaxSubstepsGpu = 16;
const int   kGroundRaysPerFrameGpu = 16384;
const float kBorderTexelSize = 1.0f;
const int   kMaxBorderTexels = 128;
// The dense mesh of the box reaches this far past it, so the ocean displacement at its edge never opens a gap.
const float kPatchMargin = 2.0f;
const int   kMinPatchQuads = 64;
// Beyond this the triangles of the far side of a large box get smaller than a pixel; the normals are per pixel anyway.
// Code Modification - Ocean Local Simulation Mesh Filter: 256 left a 120 m box at 0.48 m per quad, four cells: a
// breaking front one or two cells wide could only be drawn as a comb of teeth. 512 halves that (keep the shader's
// LocalSimPatchPitch in step).
const int   kMaxPatchQuads = 512;
// End of Code Modification - Ocean Local Simulation Mesh Filter
// End of Code Modification - Ocean Local Simulation GPU

float SampleGrid(const float* pValues, int width, int height, float x, float y)
{
	x = clamp_tpl(x, 0.0f, float(width - 1));
	y = clamp_tpl(y, 0.0f, float(height - 1));
	const int x0 = min(int(x), width - 1);
	const int y0 = min(int(y), height - 1);
	const int x1 = min(x0 + 1, width - 1);
	const int y1 = min(y0 + 1, height - 1);
	const float tx = x - x0;
	const float ty = y - y0;
	const float bottom = pValues[y0 * width + x0] + (pValues[y0 * width + x1] - pValues[y0 * width + x0]) * tx;
	const float top = pValues[y1 * width + x0] + (pValues[y1 * width + x1] - pValues[y1 * width + x0]) * tx;
	return bottom + (top - bottom) * ty;
}

// Same hashes and noise as WaterShoreWaves.cfi, so the waves forced through the border match the ones drawn outside.
float ShoreWaveHash(float n)
{
	const float value = sinf(n * 12.9898f) * 43758.5453f;
	return value - floorf(value);
}

float ShoreWaveHash2(const Vec2& p)
{
	const float value = sinf(p.x * 127.1f + p.y * 311.7f) * 43758.5453f;
	return value - floorf(value);
}

float ShoreWaveValueNoise(const Vec2& p)
{
	const Vec2 cell(floorf(p.x), floorf(p.y));
	Vec2 f(p.x - cell.x, p.y - cell.y);
	f.x = f.x * f.x * (3.0f - 2.0f * f.x);
	f.y = f.y * f.y * (3.0f - 2.0f * f.y);
	const float a = ShoreWaveHash2(cell);
	const float b = ShoreWaveHash2(cell + Vec2(1.0f, 0.0f));
	const float c = ShoreWaveHash2(cell + Vec2(0.0f, 1.0f));
	const float d = ShoreWaveHash2(cell + Vec2(1.0f, 1.0f));
	return LERP(LERP(a, b, f.x), LERP(c, d, f.x), f.y);
}

float SmoothStep(float edge0, float edge1, float x)
{
	const float t = clamp_tpl((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}
}

COceanLocalSim::~COceanLocalSim()
{
	Release();
}

void COceanLocalSim::Release()
{
	if (m_textureId > 0 && GetRenderer())
		GetRenderer()->RemoveTexture(m_textureId);
	m_textureId = 0;
	// Code Modification - Ocean Local Simulation GPU: Without the ground texture the renderer frees its own state too.
	if (m_groundTextureId > 0 && GetRenderer())
		GetRenderer()->RemoveTexture(m_groundTextureId);
	if (m_borderTextureId > 0 && GetRenderer())
		GetRenderer()->RemoveTexture(m_borderTextureId);
	m_groundTextureId = 0;
	m_borderTextureId = 0;
	m_borderSizeX = 0;
	m_borderSizeY = 0;
	m_objectCount = 0;
	m_sourceCount = 0; // Code Modification - Ocean Local Simulation Source
	stl::free_container(m_rayMask);
	stl::free_container(m_borderCoarseList);
	stl::free_container(m_borderTexels);
	// End of Code Modification - Ocean Local Simulation GPU
	// Code Modification - Ocean Local Simulation Ground: Only needed while capturing.
	stl::free_container(m_visibleTop);
	stl::free_container(m_upAbove);
	stl::free_container(m_downAbove);
	// End of Code Modification - Ocean Local Simulation Ground
	m_textureSizeX = 0;
	m_textureSizeY = 0;
	m_ready = false;
	m_groundReady = false;
	m_areaId = 0;
	m_sizeX = 0;
	m_sizeY = 0;
	stl::free_container(m_ground);
	stl::free_container(m_groundRaw);
	stl::free_container(m_eta);
	stl::free_container(m_foam);
	stl::free_container(m_u);
	stl::free_container(m_v);
	stl::free_container(m_scratchU);
	stl::free_container(m_scratchV);
	stl::free_container(m_scratchCell);
	stl::free_container(m_scratchFoam);
	stl::free_container(m_outflowScale);
	stl::free_container(m_borderWeight);
	stl::free_container(m_borderList);
	stl::free_container(m_borderTargets);
	stl::free_container(m_texels);
}

Vec4 COceanLocalSim::GetParams0() const
{
	const float sizeX = m_sizeX * m_cellSize;
	const float sizeY = m_sizeY * m_cellSize;
	return Vec4(m_origin.x, m_origin.y, sizeX > 0.0f ? 1.0f / sizeX : 0.0f, sizeY > 0.0f ? 1.0f / sizeY : 0.0f);
}

Vec4 COceanLocalSim::GetParams1() const
{
	return Vec4(m_cellSize, m_borderCells * m_cellSize, m_ready ? 1.0f : 0.0f, m_crestHeight);
}

bool COceanLocalSim::Update(const SRenderingPassInfo& passInfo, float waterLevel, const SOceanShoreWaveSettings& shore,
                            const COceanShoreField* pShoreField, float shoreTime)
{
	// Reflections, shadows and other secondary views reuse what the main view simulated this frame.
	if (!passInfo.IsGeneralPass() || passInfo.IsRecursivePass())
		return m_ready; // Code Modification - Ocean Local Simulation GPU: The GPU path has no texture of its own here.

	m_ready = false;
	m_paused = false; // Code Modification - Ocean Local Simulation Pause
	const auto* pCVars = GetCVars();
	const CWaterRippleManager* pRippleManager = Get3DEngine()->GetWaterRippleManager();
	uint32 areaId = 0;
	const SOceanInteractionAreaDesc* pDesc = (pCVars->e_WaterOceanLocalSim > 0 && pRippleManager) ? pRippleManager->GetActiveSimulationArea(&areaId) : nullptr;
	if (!pDesc)
	{
		// The camera left every simulated box: free the simulation once the box itself is gone or the feature is
		// off, but keep it while the box still exists so coming back resumes the same water.
		if (m_sizeX > 0 && (pCVars->e_WaterOceanLocalSim <= 0 || !pRippleManager || !pRippleManager->HasInteractionArea(m_areaId)))
			Release();
		// Code Modification - Ocean Local Simulation Pause: Beyond the activation distance the ocean of an Ocean box goes
		// back to the plain sea, as before, but a river or pool has no sea to fall back to: its water vanished. It now
		// stays drawn as it was, and nothing advances it until the camera comes back.
		else if (m_sizeX > 0 && pCVars->e_WaterOceanInteraction == 0 && IsIndependent() && m_groundReady)
		{
			m_boxVisible = passInfo.GetCamera().IsAABBVisible_F(m_desc.worldBounds);
			Pause();
			return m_ready;
		}
		// End of Code Modification - Ocean Local Simulation Pause
		return false;
	}

	// Code Modification - Ocean Local Simulation River: The console may override the box properties, so a placed box can
	// be compared with another ground source or kind of water without editing the level.
	SOceanInteractionAreaDesc effectiveDesc = *pDesc;
	ApplyConsoleOverrides(effectiveDesc);
	pDesc = &effectiveDesc;
	// End of Code Modification - Ocean Local Simulation River

	// Code Modification - Ocean Local Simulation GPU: 1 runs the solver on the GPU, 2 keeps the CPU solver.
	const bool gpu = pCVars->e_WaterOceanLocalSim == 1;
	// End of Code Modification - Ocean Local Simulation GPU
	const bool areaChanged = areaId != m_areaId
	                         || gpu != m_gpu // Code Modification - Ocean Local Simulation GPU: Switching the solver restarts the water.
	                         || !IsEquivalent(pDesc->worldBounds.min, m_desc.worldBounds.min, 0.01f)
	                         || !IsEquivalent(pDesc->worldBounds.max, m_desc.worldBounds.max, 0.01f)
	                         || fabsf(pDesc->cellSize - m_desc.cellSize) > 0.001f
	                         || fabsf(pDesc->edgeBlend - m_borderFraction) > 0.001f // Code Modification - Ocean Local Simulation Controls: Box property, not a console value.
	                         || fabsf(waterLevel - m_waterLevel) > 0.01f
	                         // Code Modification - Ocean Local Simulation Ground: Another ground source needs a new capture.
	                         || pDesc->groundFromCollision != m_desc.groundFromCollision
	                         // End of Code Modification - Ocean Local Simulation Ground
	                         // Code Modification - Ocean Local Simulation River: Another kind of water, or another inflow side.
	                         || pDesc->independentWater != m_desc.independentWater
	                         || !IsEquivalent(pDesc->flowDirection, m_desc.flowDirection, 0.01f)
	                         // End of Code Modification - Ocean Local Simulation River
	                         || m_sizeX == 0;
	if (areaChanged)
	{
		m_gpu = gpu; // Code Modification - Ocean Local Simulation GPU: Reset sizes the grid for the solver in use.
		Reset(*pDesc, areaId, waterLevel);
	}
	// Code Modification - Ocean Local Simulation River: The inflow can be tuned while the water keeps running.
	else if (pDesc->inflowDepth != m_desc.inflowDepth || pDesc->inflowSpeed != m_desc.inflowSpeed)
	{
		m_desc.inflowDepth = pDesc->inflowDepth;
		m_desc.inflowSpeed = pDesc->inflowSpeed;
		if (m_groundReady)
			UpdateInflowSurface();
	}
	// End of Code Modification - Ocean Local Simulation River
	// Code Modification - Ocean Local Simulation Controls: The look of the water follows the box properties while it
	// keeps running; none of them needs a new grid.
	m_desc.foamAmount = max(pDesc->foamAmount, 0.0f);
	m_desc.objectPush = max(pDesc->objectPush, 0.0f);
	m_desc.flowDetail = max(pDesc->flowDetail, 0.0f);
	m_desc.frontCurl = max(pDesc->frontCurl, 0.0f);
	// End of Code Modification - Ocean Local Simulation Controls

	// Code Modification - Ocean Local Simulation Pause: Only When Visible stops the water while the box is outside the
	// main view; it resumes from the same state when the box comes back into view. A box never seen yet does not even
	// capture its ground.
	m_boxVisible = passInfo.GetCamera().IsAABBVisible_F(pDesc->worldBounds);
	if (pDesc->onlyWhenVisible && !m_boxVisible)
	{
		if (!m_groundReady)
			return false;
		Pause();
		return m_ready;
	}
	// End of Code Modification - Ocean Local Simulation Pause

	if (!m_groundReady)
	{
		if (!CaptureGround())
			return false;
		m_groundReady = true;
		// Code Modification - Ocean Local Simulation GPU: The GPU starts its water at rest when the generation changes.
		if (m_gpu)
		{
			UploadGround();
			UpdateInflowSurface(); // Code Modification - Ocean Local Simulation River: Needs the ground of the inflow side.
			++m_generation;
			// Code Modification - Ocean Local Simulation Source Limit: The water starts again, so does what the sources may pour.
			if (CWaterRippleManager* pSourceManager = Get3DEngine()->GetWaterRippleManager())
				pSourceManager->ResetPouredVolumes();
			// End of Code Modification - Ocean Local Simulation Source Limit
		}
		else
		// End of Code Modification - Ocean Local Simulation GPU
		InitializeWater();
	}

	const CTimeValue startTime = gEnv->pTimer->GetAsyncTime();

	// The water deeper than the depth whose wave speed matches the shoreline waves behaves as that depth, so the
	// waves entering through the border keep the speed of the waves drawn outside and only slow down on the beach.
	const float waveSpeed = pShoreField ? max(shore.speed, 1.0f) : 5.0f;
	const float maxDepth = max(waveSpeed * waveSpeed / kGravity, 0.5f);
	if (fabsf(maxDepth - m_maxDepth) > 0.01f)
	{
		m_maxDepth = maxDepth;
		for (size_t i = 0; i < m_ground.size(); ++i)
		{
			m_ground[i] = max(m_groundRaw[i], -m_maxDepth);
			m_eta[i] = max(m_eta[i], m_ground[i]);
		}
	}
	m_crestHeight = max(0.5f * (pShoreField ? shore.height : 0.6f), 0.3f);
	m_foamLevel = pShoreField ? max(shore.foam, 0.0f) : 1.0f;
	// Code Modification - Ocean Local Simulation Breaking: Low waves spill: their front stays a wide rounded slope that
	// rolls up the beach. Tall waves plunge: the front stands up and the crest curls over it. The height decides between
	// them (below 0.8 m they spill, from 2 m they plunge); the GPU solver adds the local slope of the beach, steeper
	// ground making the waves plunge sooner. Water of its own (rivers, pools) keeps the plain solver.
	{
		const float waveHeight = pShoreField ? max(shore.height, 0.0f) : 0.6f;
		// Only the GPU solver has the spilling front: the CPU solver keeps its previous look, curl included.
		const bool bBreaking = m_gpu && GetCVars()->e_WaterOceanLocalSimBreaking > 0 && !IsIndependent();
		const float plunge = clamp_tpl((waveHeight - 0.8f) / 1.2f, 0.0f, 1.0f);
		m_breaking = bBreaking ? Vec4(1.0f, plunge, waveHeight, 0.0f) : Vec4(ZERO);
	}
	// End of Code Modification - Ocean Local Simulation Breaking

	const float frameTime = clamp_tpl(gEnv->pTimer->GetFrameTime(ITimer::ETIMER_UI), 0.0f, 1.0f / 15.0f);
	const float waveCelerity = sqrtf(kGravity * (m_maxDepth + 2.0f * m_crestHeight)) + 4.0f;
	const float maxStep = kCourant * m_cellSize / waveCelerity;
	const int maxSubsteps = m_gpu ? kMaxSubstepsGpu : kMaxSubsteps; // Code Modification - Ocean Local Simulation GPU: Finer cells need more steps.
	const int substeps = frameTime > 0.0f ? clamp_tpl(int(ceilf(frameTime / maxStep)), 1, maxSubsteps) : 0;
	// A frame longer than the step budget slows the water down instead of breaking the stability limit.
	const float stepTime = substeps > 0 ? min(frameTime / substeps, maxStep) : 0.0f;

	// Code Modification - Ocean Local Simulation GPU: The renderer advances the water; this side only prepares its inputs.
	m_stepTime = stepTime;
	if (m_gpu)
	{
		if (substeps > 0)
		{
			PrepareCoarseBorder(shore, pShoreField, shoreTime - 0.5f * stepTime * substeps);
			CollectObjects(waterLevel);
		}
		CollectSources(stepTime * substeps); // Code Modification - Ocean Local Simulation Source
		m_ready = m_groundTextureId > 0 && m_borderTextureId > 0;
	}
	else
	{
	// End of Code Modification - Ocean Local Simulation GPU
	if (substeps > 0)
	{
		// The ocean outside is evaluated once per frame, halfway through it: the analytic waves are the costly part of
		// the border and barely move within one frame.
		PrepareBorder(shore, pShoreField, shoreTime - 0.5f * stepTime * substeps);
		ApplyObjects(frameTime, waterLevel);
		std::copy(m_eta.begin(), m_eta.end(), m_scratchCell.begin());
		for (int step = 0; step < substeps; ++step)
			Step(stepTime);
		UpdateFoam(stepTime * substeps, m_scratchCell);
	}

	Upload();
	m_ready = m_textureId > 0;
	} // Code Modification - Ocean Local Simulation GPU: End of the CPU solver branch.

	m_lastSubsteps = substeps;
	m_lastUpdateMs = (gEnv->pTimer->GetAsyncTime() - startTime).GetMilliSeconds();
	if (pCVars->e_WaterOceanInteractionDebug > 0)
		DebugDraw(waterLevel);

	return m_ready;
}

// Code Modification - Ocean Local Simulation Pause: Whole function is new.
// Nothing steps the water this frame: no substeps, objects or sources go to the renderer (which then skips every pass
// and keeps the texture it drew last) and the sources pour nothing, so their volume limit stays exact.
void COceanLocalSim::Pause()
{
	m_paused = true;
	m_lastSubsteps = 0;
	m_objectCount = 0;
	m_sourceCount = 0;
	m_ready = m_gpu ? (m_groundTextureId > 0 && m_borderTextureId > 0) : m_textureId > 0;
}
// End of Code Modification - Ocean Local Simulation Pause

void COceanLocalSim::Reset(const SOceanInteractionAreaDesc& desc, uint32 areaId, float waterLevel)
{
	m_desc = desc;
	m_areaId = areaId;
	m_waterLevel = waterLevel;
	m_borderFraction = desc.edgeBlend; // Code Modification - Ocean Local Simulation Controls: Box property, not a console value.

	// Code Modification - Ocean Local Simulation River: The grid is axis aligned, so the water enters through the side
	// facing away from the dominant axis of the flow direction.
	m_inflowSide = 0;
	m_inflowSurface = 0.0f;
	if (m_gpu && desc.independentWater && desc.flowDirection.GetLength2() > 1e-4f)
	{
		const Vec2& flow = desc.flowDirection;
		if (fabsf(flow.x) >= fabsf(flow.y))
			m_inflowSide = flow.x > 0.0f ? 1 : 2;
		else
			m_inflowSide = flow.y > 0.0f ? 3 : 4;
	}
	// End of Code Modification - Ocean Local Simulation River

	// Square cells; a box too large for the requested size gets coarser cells so neither axis passes the limit.
	const Vec3 size = desc.worldBounds.GetSize();
	// Code Modification - Ocean Local Simulation GPU: The GPU grid may be four times finer per axis.
	const int maxCells = m_gpu ? kMaxCellsPerAxisGpu : kMaxCellsPerAxis;
	m_cellSize = max(max(desc.cellSize, 0.05f), max(size.x, size.y) / maxCells);
	m_sizeX = clamp_tpl(int(size.x / m_cellSize + 0.5f), 8, maxCells);
	m_sizeY = clamp_tpl(int(size.y / m_cellSize + 0.5f), 8, maxCells);
	// End of Code Modification - Ocean Local Simulation GPU
	const Vec3 center = desc.worldBounds.GetCenter();
	m_origin = Vec2(center.x - 0.5f * m_sizeX * m_cellSize, center.y - 0.5f * m_sizeY * m_cellSize);

	const int cells = m_sizeX * m_sizeY;

	// Code Modification - Ocean Local Simulation GPU: Textures of another grid or solver are useless now.
	if (GetRenderer())
	{
		for (int* pTextureId : { &m_textureId, &m_groundTextureId, &m_borderTextureId })
		{
			if (*pTextureId > 0)
				GetRenderer()->RemoveTexture(*pTextureId);
			*pTextureId = 0;
		}
	}
	m_textureSizeX = 0;
	m_textureSizeY = 0;
	m_objectCount = 0;
	++m_generation;
	m_captureRow = 0;
	m_groundReady = false;
	m_ready = false;

	// The GPU keeps the water itself: only the ground is needed here, and the coarse grid of the ocean outside.
	if (m_gpu)
	{
		m_groundRaw.assign(cells, 0.0f);
		stl::free_container(m_ground);
		stl::free_container(m_eta);
		stl::free_container(m_foam);
		stl::free_container(m_u);
		stl::free_container(m_v);
		stl::free_container(m_scratchU);
		stl::free_container(m_scratchV);
		stl::free_container(m_scratchCell);
		stl::free_container(m_scratchFoam);
		stl::free_container(m_outflowScale);
		stl::free_container(m_borderWeight);
		stl::free_container(m_borderList);
		stl::free_container(m_borderTargets);
		stl::free_container(m_texels);

		m_borderCells = clamp_tpl(int(m_borderFraction * min(m_sizeX, m_sizeY) + 0.5f), 3, max(min(m_sizeX, m_sizeY) / 2 - 1, 3));
		const float gridSizeX = m_sizeX * m_cellSize;
		const float gridSizeY = m_sizeY * m_cellSize;
		m_borderSizeX = clamp_tpl(int(ceilf(gridSizeX / kBorderTexelSize)), 8, kMaxBorderTexels);
		m_borderSizeY = clamp_tpl(int(ceilf(gridSizeY / kBorderTexelSize)), 8, kMaxBorderTexels);
		m_borderTexels.assign(m_borderSizeX * m_borderSizeY, Vec4(ZERO));
		m_borderCoarseList.clear();
		// Only the texels the band samples are evaluated, plus one for the bilinear interpolation.
		const float texelX = gridSizeX / m_borderSizeX;
		const float texelY = gridSizeY / m_borderSizeY;
		const float reach = m_borderCells * m_cellSize + 1.5f * max(texelX, texelY);
		for (int y = 0; y < m_borderSizeY; ++y)
		{
			for (int x = 0; x < m_borderSizeX; ++x)
			{
				const float toEdgeX = min(x + 0.5f, m_borderSizeX - 0.5f - x) * texelX;
				const float toEdgeY = min(y + 0.5f, m_borderSizeY - 0.5f - y) * texelY;
				if (min(toEdgeX, toEdgeY) < reach)
					m_borderCoarseList.push_back(y * m_borderSizeX + x);
			}
		}
		return;
	}
	stl::free_container(m_borderCoarseList);
	stl::free_container(m_borderTexels);
	// End of Code Modification - Ocean Local Simulation GPU
	m_ground.assign(cells, 0.0f);
	m_groundRaw.assign(cells, 0.0f);
	m_eta.assign(cells, 0.0f);
	m_foam.assign(cells, 0.0f);
	m_scratchCell.assign(cells, 0.0f);
	m_scratchFoam.assign(cells, 0.0f);
	m_outflowScale.assign(cells, 1.0f);
	m_borderWeight.assign(cells, 0.0f);
	m_borderList.clear();
	m_texels.assign(cells, Vec4(ZERO));
	m_u.assign((m_sizeX + 1) * m_sizeY, 0.0f);
	m_v.assign(m_sizeX * (m_sizeY + 1), 0.0f);
	m_scratchU.assign(m_u.size(), 0.0f);
	m_scratchV.assign(m_v.size(), 0.0f);

	// The border band drives the water towards the ocean outside: fully at the edge, fading towards the inside.
	m_borderCells = clamp_tpl(int(m_borderFraction * min(m_sizeX, m_sizeY) + 0.5f), 3, max(min(m_sizeX, m_sizeY) / 2 - 1, 3));
	for (int y = 0; y < m_sizeY; ++y)
	{
		for (int x = 0; x < m_sizeX; ++x)
		{
			const int distance = min(min(x, y), min(m_sizeX - 1 - x, m_sizeY - 1 - y));
			const float t = 1.0f - float(distance) / float(m_borderCells);
			m_borderWeight[CellIndex(x, y)] = distance < m_borderCells ? t * t : 0.0f;
			if (distance < m_borderCells)
				m_borderList.push_back(CellIndex(x, y));
		}
	}
	m_borderTargets.assign(m_borderList.size(), Vec4(ZERO));

	m_captureRow = 0;
	m_groundReady = false;
	m_ready = false;
}

bool COceanLocalSim::CaptureGround()
{
	FUNCTION_PROFILER_3DENGINE;

	const CTerrain* pTerrain = GetTerrain();
	IPhysicalWorld* pPhysics = gEnv->pPhysicalWorld;
	const AABB& bounds = m_desc.worldBounds;
	const float bottom = min(bounds.min.z, m_waterLevel - 1.0f);
	// Code Modification - Ocean Local Simulation River: Water of its own may stand anywhere in the box, so the whole box
	// height is read; the clearance above the sea only applies to water driven by the ocean.
	const float rayTop = IsIndependent() ? bounds.max.z : max(min(bounds.max.z, m_waterLevel + kGroundRayClearance), m_waterLevel + 0.5f);
	// End of Code Modification - Ocean Local Simulation River

	// Rays only find the static objects; without any in the box the terrain alone is enough.
	if (m_captureRow == 0)
	{
		// Code Modification - Ocean Local Simulation Ground: The visible meshes of the solid objects are drawn into the
		// grid first; their physics proxies then need no rays, the others (objects that only collide) still get them.
		std::vector<IPhysicalEntity*> rasterizedPhysics;
		if (!m_desc.groundFromCollision)
			RasterizeVisibleGeometry(bottom, rayTop, rasterizedPhysics);
		// End of Code Modification - Ocean Local Simulation Ground
		IPhysicalEntity** ppEntities = nullptr;
		const int staticCount = pPhysics ? pPhysics->GetEntitiesInBox(Vec3(bounds.min.x, bounds.min.y, bottom), Vec3(bounds.max.x, bounds.max.y, rayTop), ppEntities, ent_static) : 0;
		m_hasStaticObjects = false; // Code Modification - Ocean Local Simulation Ground: Set by the first masked column below.
		// Code Modification - Ocean Local Simulation GPU: Only the columns under the bounds of a static object get a ray,
		// which keeps the capture of a fine grid short when the objects cover a small part of the box.
		m_rayMask.assign(m_sizeX * m_sizeY, 0);
		const float invCell = 1.0f / m_cellSize;
		for (int i = 0; i < staticCount; ++i)
		{
			pe_status_pos statusPos;
			if (!ppEntities[i] || !ppEntities[i]->GetStatus(&statusPos))
				continue;
			// Code Modification - Ocean Local Simulation Ground: Already in the grid with its visible mesh.
			if (std::find(rasterizedPhysics.begin(), rasterizedPhysics.end(), ppEntities[i]) != rasterizedPhysics.end())
				continue;
			m_hasStaticObjects = true;
			// End of Code Modification - Ocean Local Simulation Ground
			const int x0 = max(int(floorf((statusPos.pos.x + statusPos.BBox[0].x - m_origin.x) * invCell)) - 1, 0);
			const int y0 = max(int(floorf((statusPos.pos.y + statusPos.BBox[0].y - m_origin.y) * invCell)) - 1, 0);
			const int x1 = min(int(floorf((statusPos.pos.x + statusPos.BBox[1].x - m_origin.x) * invCell)) + 1, m_sizeX - 1);
			const int y1 = min(int(floorf((statusPos.pos.y + statusPos.BBox[1].y - m_origin.y) * invCell)) + 1, m_sizeY - 1);
			for (int y = y0; y <= y1; ++y)
				for (int x = x0; x <= x1; ++x)
					m_rayMask[CellIndex(x, y)] = 1;
		}
		// End of Code Modification - Ocean Local Simulation GPU
	}

	// What blocks a player is solid enough to block water: the physics proxies of rocks, piers and walls.
	const int rayFlags = (geom_colltype_player << rwi_colltype_bit) | rwi_stop_at_pierceable;
	const int raysPerFrame = m_gpu ? kGroundRaysPerFrameGpu : kGroundRaysPerFrame; // Code Modification - Ocean Local Simulation GPU: More cells, more rays.
	const int rowsPerFrame = m_hasStaticObjects ? max(1, raysPerFrame / m_sizeX) : m_sizeY;
	const int lastRow = min(m_captureRow + rowsPerFrame, m_sizeY);
	for (int y = m_captureRow; y < lastRow; ++y)
	{
		for (int x = 0; x < m_sizeX; ++x)
		{
			const float worldX = m_origin.x + (x + 0.5f) * m_cellSize;
			const float worldY = m_origin.y + (y + 0.5f) * m_cellSize;
			float height = max(pTerrain ? pTerrain->GetZApr(worldX, worldY) : bottom, bottom);
			// Code Modification - Ocean Local Simulation Ground: A column whose solid continues above the ray start (a
			// rock taller than the clearance) is a wall up to it; an upward face above it with a downward face
			// below (a deck, a ledge high above) leaves the water free underneath.
			if (!m_visibleTop.empty())
			{
				const int cell = CellIndex(x, y);
				height = max(height, m_upAbove[cell] < m_downAbove[cell] ? rayTop : m_visibleTop[cell]);
			}
			// End of Code Modification - Ocean Local Simulation Ground
			if (m_hasStaticObjects && rayTop > height && m_rayMask[CellIndex(x, y)]) // Code Modification - Ocean Local Simulation GPU: Masked columns.
			{
				ray_hit hit;
				if (pPhysics->RayWorldIntersection(Vec3(worldX, worldY, rayTop), Vec3(0.0f, 0.0f, height - rayTop), ent_static, rayFlags, &hit, 1))
					height = max(height, hit.pt.z);
			}
			m_groundRaw[CellIndex(x, y)] = height - m_waterLevel;
		}
	}
	m_captureRow = lastRow;
	// Code Modification - Ocean Local Simulation GPU: The mask is only needed while capturing.
	if (m_captureRow >= m_sizeY)
	{
		stl::free_container(m_rayMask);
		// Code Modification - Ocean Local Simulation Ground: Only needed while capturing.
		stl::free_container(m_visibleTop);
		stl::free_container(m_upAbove);
		stl::free_container(m_downAbove);
		// End of Code Modification - Ocean Local Simulation Ground
	}
	// End of Code Modification - Ocean Local Simulation GPU
	return m_captureRow >= m_sizeY;
}

// Code Modification - Ocean Local Simulation Ground: The physics proxy of a rock is usually a much coarser hull than
// the rock itself, so water stopped by it floats beside the visible stone. The visible meshes of the solid objects
// are drawn into the grid instead: every triangle writes its height into the cells whose centres it covers, and its
// edges are sampled at half a cell so thin parts (posts, the rim of a wall) never fall between the cell centres.
// This happens once per capture and costs about the number of triangles in the box.
void COceanLocalSim::RasterizeVisibleGeometry(float bottom, float rayTop, std::vector<IPhysicalEntity*>& rasterizedPhysics)
{
	FUNCTION_PROFILER_3DENGINE;

	const int cells = m_sizeX * m_sizeY;
	m_visibleTop.assign(cells, -FLT_MAX);
	m_upAbove.assign(cells, FLT_MAX);
	m_downAbove.assign(cells, FLT_MAX);
	m_rasterizedObjects = 0;
	m_rasterizedTriangles = 0;

	const AABB& bounds = m_desc.worldBounds;
	const AABB box(Vec3(bounds.min.x, bounds.min.y, bottom), Vec3(bounds.max.x, bounds.max.y, max(bounds.max.z, rayTop)));

	// Draws one render mesh; false when its geometry is not loaded (streamed out), so the physics fills in for it.
	const auto rasterizeMesh = [&](IStatObj* pStatObj, const Matrix34& worldTM, IMaterial* pMaterial) -> bool
	{
		IRenderMesh* pMesh = pStatObj ? pStatObj->GetRenderMesh() : nullptr;
		if (!pMesh || pMesh->GetIndicesCount() == 0)
			return false;
		IRenderMesh::ThreadAccessLock lock(pMesh);
		int stride = 0;
		const byte* pPositions = pMesh->GetPosPtr(stride, FSL_READ);
		const vtx_idx* pIndices = pMesh->GetIndexPtr(FSL_READ);
		bool bComplete = pPositions && pIndices;
		if (bComplete)
		{
			// A mirrored transform flips the winding, and the faces would read as pointing down.
			const bool bMirrored = Matrix33(worldTM).Determinant() < 0.0f;
			const int vertexCount = pMesh->GetVerticesCount();
			const TRenderChunkArray& chunks = pMesh->GetChunks();
			for (const CRenderChunk& chunk : chunks)
			{
				// Invisible parts (collision helpers, nodraw shells) are no surface the player sees.
				if ((chunk.m_nMatFlags & MTL_FLAG_NODRAW) || !chunk.pRE)
					continue;
				if (pMaterial)
				{
					const SShaderItem& shaderItem = pMaterial->GetShaderItem(chunk.m_nMatID);
					if (!shaderItem.m_pShader || (shaderItem.m_pShader->GetFlags() & EF_NODRAW))
						continue;
				}
				const int lastIndex = chunk.nFirstIndexId + chunk.nNumIndices;
				for (int i = chunk.nFirstIndexId; i + 2 < lastIndex; i += 3)
				{
					if (int(pIndices[i]) >= vertexCount || int(pIndices[i + 1]) >= vertexCount || int(pIndices[i + 2]) >= vertexCount)
						continue;
					const Vec3 v0 = worldTM * *reinterpret_cast<const Vec3*>(pPositions + stride * pIndices[i]);
					const Vec3 v1 = worldTM * *reinterpret_cast<const Vec3*>(pPositions + stride * pIndices[i + 1]);
					const Vec3 v2 = worldTM * *reinterpret_cast<const Vec3*>(pPositions + stride * pIndices[i + 2]);
					Vec3 normal = (v1 - v0).Cross(v2 - v0);
					const float length = normal.GetLength();
					if (length < 1e-8f)
						continue;
					if (bMirrored)
						normal = -normal;
					// Walls add nothing a column can see from above; their rims belong to the faces next to them.
					const float upness = normal.z / length;
					if (fabsf(upness) < 0.1f)
						continue;
					RasterizeTriangle(v0, v1, v2, upness > 0.0f, bottom, rayTop);
				}
			}
		}
		pMesh->UnlockStream(VSF_GENERAL);
		pMesh->UnlockIndexStream();
		return bComplete;
	};

	for (const EERType type : { eERType_Brush, eERType_Vegetation })
	{
		std::vector<IRenderNode*> nodes(Get3DEngine()->GetObjectsByTypeInBox(type, box, nullptr, ~0ull));
		if (!nodes.empty())
			nodes.resize(Get3DEngine()->GetObjectsByTypeInBox(type, box, nodes.data(), ~0ull));
		for (size_t n = 0; n < nodes.size(); ++n)
		{
			IRenderNode* pNode = nodes[n];
			if (!pNode || (pNode->GetRndFlags() & ERF_HIDDEN))
				continue;
			Matrix34A worldTM;
			IStatObj* pStatObj = pNode->GetEntityStatObj(0, &worldTM);
			if (!pStatObj)
				continue;
			// Only what blocks the player blocks the water: grass, seaweed and other decoration stay out.
			IPhysicalEntity* pPhysics = pNode->GetPhysics();
			if (!pPhysics && !(type == eERType_Vegetation && pStatObj->GetPhysGeom()))
				continue;

			IMaterial* pMaterial = pNode->GetMaterial();
			bool bComplete = true;
			if (pStatObj->GetRenderMesh())
			{
				bComplete = rasterizeMesh(pStatObj, worldTM, pMaterial ? pMaterial : pStatObj->GetMaterial());
			}
			else if (pStatObj->GetSubObjectCount() > 0)
			{
				// A compound object that is not merged draws its parts with their own transforms.
				for (int s = 0; s < pStatObj->GetSubObjectCount(); ++s)
				{
					IStatObj::SSubObject* pSubObject = pStatObj->GetSubObject(s);
					if (!pSubObject || pSubObject->nType != STATIC_SUB_OBJECT_MESH || pSubObject->bHidden || !pSubObject->pStatObj)
						continue;
					IMaterial* pSubMaterial = pMaterial ? pMaterial : pSubObject->pStatObj->GetMaterial();
					bComplete = rasterizeMesh(pSubObject->pStatObj, worldTM * pSubObject->tm, pSubMaterial) && bComplete;
				}
			}
			else
			{
				bComplete = false;
			}
			++m_rasterizedObjects;
			if (bComplete && pPhysics)
				rasterizedPhysics.push_back(pPhysics);
		}
	}
}

void COceanLocalSim::RasterizeTriangle(const Vec3& v0, const Vec3& v1, const Vec3& v2, bool upFacing, float bottom, float rayTop)
{
	if (max(max(v0.z, v1.z), v2.z) < bottom)
		return;

	// Grid coordinates: cell (x, y) has its centre at (x + 0.5, y + 0.5).
	const float invCell = 1.0f / m_cellSize;
	const Vec2 p0((v0.x - m_origin.x) * invCell, (v0.y - m_origin.y) * invCell);
	const Vec2 p1((v1.x - m_origin.x) * invCell, (v1.y - m_origin.y) * invCell);
	const Vec2 p2((v2.x - m_origin.x) * invCell, (v2.y - m_origin.y) * invCell);
	const float minX = min(min(p0.x, p1.x), p2.x);
	const float maxX = max(max(p0.x, p1.x), p2.x);
	const float minY = min(min(p0.y, p1.y), p2.y);
	const float maxY = max(max(p0.y, p1.y), p2.y);
	if (maxX < 0.0f || maxY < 0.0f || minX > float(m_sizeX) || minY > float(m_sizeY))
		return;
	++m_rasterizedTriangles;

	// Cell centres inside the triangle take the height of its plane there.
	const float area = (p1 - p0).Cross(p2 - p0);
	if (fabsf(area) > 1e-6f)
	{
		const float invArea = 1.0f / area;
		const int x0 = max(int(ceilf(minX - 0.5f)), 0);
		const int x1 = min(int(floorf(maxX - 0.5f)), m_sizeX - 1);
		const int y0 = max(int(ceilf(minY - 0.5f)), 0);
		const int y1 = min(int(floorf(maxY - 0.5f)), m_sizeY - 1);
		for (int y = y0; y <= y1; ++y)
		{
			for (int x = x0; x <= x1; ++x)
			{
				const Vec2 centre(x + 0.5f, y + 0.5f);
				const float b1 = (centre - p0).Cross(p2 - p0) * invArea;
				const float b2 = (p1 - p0).Cross(centre - p0) * invArea;
				const float b0 = 1.0f - b1 - b2;
				if (b0 < -1e-4f || b1 < -1e-4f || b2 < -1e-4f)
					continue;
				AddSurfaceSample(CellIndex(x, y), b0 * v0.z + b1 * v1.z + b2 * v2.z, upFacing, rayTop);
			}
		}
	}

	// The edges, sampled at half a cell, catch what is thinner than a cell.
	const Vec3* vertices[3] = { &v0, &v1, &v2 };
	const Vec2* points[3] = { &p0, &p1, &p2 };
	for (int e = 0; e < 3; ++e)
	{
		const Vec2& a = *points[e];
		const Vec2& b = *points[(e + 1) % 3];
		const float za = vertices[e]->z;
		const float zb = vertices[(e + 1) % 3]->z;
		const int steps = max(1, int(ceilf((b - a).GetLength() * 2.0f)));
		for (int i = 0; i <= steps; ++i)
		{
			const float t = float(i) / float(steps);
			const Vec2 p = a + (b - a) * t;
			const int x = int(floorf(p.x));
			const int y = int(floorf(p.y));
			if (x < 0 || y < 0 || x >= m_sizeX || y >= m_sizeY)
				continue;
			AddSurfaceSample(CellIndex(x, y), za + (zb - za) * t, upFacing, rayTop);
		}
	}
}

void COceanLocalSim::AddSurfaceSample(int cell, float z, bool upFacing, float rayTop)
{
	if (upFacing)
	{
		if (z <= rayTop)
			m_visibleTop[cell] = max(m_visibleTop[cell], z);
		else
			m_upAbove[cell] = min(m_upAbove[cell], z);
	}
	else if (z > rayTop)
	{
		m_downAbove[cell] = min(m_downAbove[cell], z);
	}
}
// End of Code Modification - Ocean Local Simulation Ground

// Code Modification - Ocean Local Simulation River: The river is expected near the middle of the inflow side: its bed
// is the lowest ground of the middle half, the water stands the inflow depth above it, and it enters along the run of
// cells around the bed that lie below that surface. Lower ground further along the side (a valley beside the river,
// the beach outside a raised channel) is not flooded, it is not connected to the bed.
void COceanLocalSim::UpdateInflowSurface()
{
	m_inflowSurface = 0.0f;
	m_inflowFirst = 0;
	m_inflowLast = -1;
	if (m_inflowSide == 0 || m_groundRaw.empty())
		return;
	const int count = m_inflowSide <= 2 ? m_sizeY : m_sizeX;
	const auto ground = [&](int i)
	{
		const int x = m_inflowSide == 1 ? 0 : (m_inflowSide == 2 ? m_sizeX - 1 : i);
		const int y = m_inflowSide == 3 ? 0 : (m_inflowSide == 4 ? m_sizeY - 1 : i);
		return m_groundRaw[CellIndex(x, y)];
	};
	int bed = count / 2;
	for (int i = count / 4; i < count - count / 4; ++i)
	{
		if (ground(i) < ground(bed))
			bed = i;
	}
	m_inflowSurface = ground(bed) + m_desc.inflowDepth;
	m_inflowFirst = bed;
	m_inflowLast = bed;
	while (m_inflowFirst > 0 && ground(m_inflowFirst - 1) < m_inflowSurface)
		--m_inflowFirst;
	while (m_inflowLast + 1 < count && ground(m_inflowLast + 1) < m_inflowSurface)
		++m_inflowLast;
}

bool COceanLocalSim::HasActiveIndependentWater() const
{
	if (GetCVars()->e_WaterOceanLocalSim != 1)
		return false;
	const CWaterRippleManager* pRippleManager = Get3DEngine()->GetWaterRippleManager();
	const SOceanInteractionAreaDesc* pDesc = pRippleManager ? pRippleManager->GetActiveSimulationArea() : nullptr;
	if (!pDesc)
		return m_paused && m_ready && IsIndependent(); // Code Modification - Ocean Local Simulation Pause: The paused water is still drawn.
	SOceanInteractionAreaDesc effectiveDesc = *pDesc;
	ApplyConsoleOverrides(effectiveDesc);
	return effectiveDesc.independentWater;
}

void COceanLocalSim::ApplyConsoleOverrides(SOceanInteractionAreaDesc& desc)
{
	const auto* pCVars = GetCVars();
	if (pCVars->e_WaterOceanLocalSimGround >= 0)
		desc.groundFromCollision = pCVars->e_WaterOceanLocalSimGround == 1;
	if (pCVars->e_WaterOceanLocalSimIndependent >= 0)
		desc.independentWater = pCVars->e_WaterOceanLocalSimIndependent == 1;
	// Code Modification - Ocean Local Simulation Source: A box filled only by its water sources needs no inflow.
	if (pCVars->e_WaterOceanLocalSimInflow == 0)
		desc.inflowDepth = 0.0f;
	// End of Code Modification - Ocean Local Simulation Source
	// Code Modification - Ocean Local Simulation Pause
	if (pCVars->e_WaterOceanLocalSimOnlyWhenVisible >= 0)
		desc.onlyWhenVisible = pCVars->e_WaterOceanLocalSimOnlyWhenVisible == 1;
	// End of Code Modification - Ocean Local Simulation Pause
}
// End of Code Modification - Ocean Local Simulation River

void COceanLocalSim::InitializeWater()
{
	for (size_t i = 0; i < m_ground.size(); ++i)
	{
		m_ground[i] = max(m_groundRaw[i], -m_maxDepth);
		m_eta[i] = max(m_ground[i], 0.0f);
		m_foam[i] = 0.0f;
	}
	std::fill(m_u.begin(), m_u.end(), 0.0f);
	std::fill(m_v.begin(), m_v.end(), 0.0f);
}

void COceanLocalSim::Step(float dt)
{
	AdvectVelocities(dt);
	IntegrateVelocities(dt);
	IntegrateHeights(dt);
	ApplyBorder(dt);
}

// Semi-Lagrangian transport of the staggered velocities: each face looks back along the flow, which carries the
// momentum of currents, bores and object wakes across the box and stays stable for any step.
void COceanLocalSim::AdvectVelocities(float dt)
{
	const float cellsPerVelocity = dt / m_cellSize;
	const int sx = m_sizeX;
	const int sy = m_sizeY;

	for (int y = 0; y < sy; ++y)
	{
		for (int x = 0; x <= sx; ++x)
		{
			const int face = FaceUIndex(x, y);
			const float u = m_u[face];
			const int xa = max(x - 1, 0);
			const int xb = min(x, sx - 1);
			const float v = 0.25f * (m_v[FaceVIndex(xa, y)] + m_v[FaceVIndex(xb, y)] + m_v[FaceVIndex(xa, y + 1)] + m_v[FaceVIndex(xb, y + 1)]);
			m_scratchU[face] = (u == 0.0f && v == 0.0f) ? 0.0f : SampleGrid(m_u.data(), sx + 1, sy, x - u * cellsPerVelocity, y - v * cellsPerVelocity);
		}
	}
	for (int y = 0; y <= sy; ++y)
	{
		for (int x = 0; x < sx; ++x)
		{
			const int face = FaceVIndex(x, y);
			const float v = m_v[face];
			const int ya = max(y - 1, 0);
			const int yb = min(y, sy - 1);
			const float u = 0.25f * (m_u[FaceUIndex(x, ya)] + m_u[FaceUIndex(x + 1, ya)] + m_u[FaceUIndex(x, yb)] + m_u[FaceUIndex(x + 1, yb)]);
			m_scratchV[face] = (u == 0.0f && v == 0.0f) ? 0.0f : SampleGrid(m_v.data(), sx, sy + 1, x - u * cellsPerVelocity, y - v * cellsPerVelocity);
		}
	}
	m_u.swap(m_scratchU);
	m_v.swap(m_scratchV);
}

// The water accelerates down the slope of its surface. A dry cell whose ground stands above the neighbouring water is a
// wall, and water never leaves a dry cell, which together give the wet/dry front on the beach and around obstacles.
void COceanLocalSim::IntegrateVelocities(float dt)
{
	const int sx = m_sizeX;
	const int sy = m_sizeY;
	const float invCell = 1.0f / m_cellSize;
	const float maxVelocity = min(kMaxVelocity, 0.5f * m_cellSize / max(dt, 1e-4f));

	auto updateFace = [&](float velocity, int left, int right) -> float
	{
		const float depthLeft = Depth(left);
		const float depthRight = Depth(right);
		if (depthLeft <= kDryDepth && depthRight <= kDryDepth)
			return 0.0f;
		if ((depthLeft <= kDryDepth && m_ground[left] >= m_eta[right]) || (depthRight <= kDryDepth && m_ground[right] >= m_eta[left]))
			return 0.0f;

		const float acceleration = clamp_tpl(-kGravity * (m_eta[right] - m_eta[left]) * invCell, -kMaxAcceleration, kMaxAcceleration);
		velocity += acceleration * dt;
		const float faceDepth = max(0.5f * (depthLeft + depthRight), 0.05f);
		velocity /= 1.0f + dt * (kDamping + kBedFriction * fabsf(velocity) / faceDepth);
		velocity = clamp_tpl(velocity, -maxVelocity, maxVelocity);
		if ((velocity > 0.0f && depthLeft <= kDryDepth) || (velocity < 0.0f && depthRight <= kDryDepth))
			return 0.0f;
		return velocity;
	};

	for (int y = 0; y < sy; ++y)
	{
		for (int x = 1; x < sx; ++x)
			m_u[FaceUIndex(x, y)] = updateFace(m_u[FaceUIndex(x, y)], CellIndex(x - 1, y), CellIndex(x, y));
		// Open sides: the outer faces carry the flow of their inner neighbour, the border band does the rest.
		m_u[FaceUIndex(0, y)] = Depth(CellIndex(0, y)) > kDryDepth ? m_u[FaceUIndex(1, y)] : 0.0f;
		m_u[FaceUIndex(sx, y)] = Depth(CellIndex(sx - 1, y)) > kDryDepth ? m_u[FaceUIndex(sx - 1, y)] : 0.0f;
	}
	for (int x = 0; x < sx; ++x)
	{
		for (int y = 1; y < sy; ++y)
			m_v[FaceVIndex(x, y)] = updateFace(m_v[FaceVIndex(x, y)], CellIndex(x, y - 1), CellIndex(x, y));
		m_v[FaceVIndex(x, 0)] = Depth(CellIndex(x, 0)) > kDryDepth ? m_v[FaceVIndex(x, 1)] : 0.0f;
		m_v[FaceVIndex(x, sy)] = Depth(CellIndex(x, sy - 1)) > kDryDepth ? m_v[FaceVIndex(x, sy - 1)] : 0.0f;
	}
}

// Conservative update of the water column from the water flows through the faces (upwind depth). Outflows of a cell are
// scaled down so it never gives more water than it holds, which keeps the depth positive on the drying beach.
void COceanLocalSim::IntegrateHeights(float dt)
{
	const int sx = m_sizeX;
	const int sy = m_sizeY;
	const float ratio = dt / m_cellSize;

	// The face flows reuse the scratch velocity buffers.
	std::vector<float>& flowX = m_scratchU;
	std::vector<float>& flowY = m_scratchV;
	for (int y = 0; y < sy; ++y)
	{
		for (int x = 0; x <= sx; ++x)
		{
			const float u = m_u[FaceUIndex(x, y)];
			const int upwind = u > 0.0f ? CellIndex(max(x - 1, 0), y) : CellIndex(min(x, sx - 1), y);
			flowX[FaceUIndex(x, y)] = u * TransportDepth(upwind);
		}
	}
	for (int y = 0; y <= sy; ++y)
	{
		for (int x = 0; x < sx; ++x)
		{
			const float v = m_v[FaceVIndex(x, y)];
			const int upwind = v > 0.0f ? CellIndex(x, max(y - 1, 0)) : CellIndex(x, min(y, sy - 1));
			flowY[FaceVIndex(x, y)] = v * TransportDepth(upwind);
		}
	}

	for (int y = 0; y < sy; ++y)
	{
		for (int x = 0; x < sx; ++x)
		{
			const int cell = CellIndex(x, y);
			const float outflow = (max(flowX[FaceUIndex(x + 1, y)], 0.0f) - min(flowX[FaceUIndex(x, y)], 0.0f)
			                       + max(flowY[FaceVIndex(x, y + 1)], 0.0f) - min(flowY[FaceVIndex(x, y)], 0.0f)) * ratio;
			const float depth = Depth(cell);
			m_outflowScale[cell] = outflow > depth ? depth / outflow : 1.0f;
		}
	}

	// Each face flow is limited by the cell it leaves; water entering from outside the box is not limited.
	for (int y = 0; y < sy; ++y)
	{
		for (int x = 0; x <= sx; ++x)
		{
			float& faceFlow = flowX[FaceUIndex(x, y)];
			if (faceFlow > 0.0f && x > 0)
				faceFlow *= m_outflowScale[CellIndex(x - 1, y)];
			else if (faceFlow < 0.0f && x < sx)
				faceFlow *= m_outflowScale[CellIndex(x, y)];
		}
	}
	for (int y = 0; y <= sy; ++y)
	{
		for (int x = 0; x < sx; ++x)
		{
			float& faceFlow = flowY[FaceVIndex(x, y)];
			if (faceFlow > 0.0f && y > 0)
				faceFlow *= m_outflowScale[CellIndex(x, y - 1)];
			else if (faceFlow < 0.0f && y < sy)
				faceFlow *= m_outflowScale[CellIndex(x, y)];
		}
	}

	int wetCells = 0;
	for (int y = 0; y < sy; ++y)
	{
		for (int x = 0; x < sx; ++x)
		{
			const int cell = CellIndex(x, y);
			const float divergence = flowX[FaceUIndex(x + 1, y)] - flowX[FaceUIndex(x, y)] + flowY[FaceVIndex(x, y + 1)] - flowY[FaceVIndex(x, y)];
			float eta = m_eta[cell] - divergence * ratio;
			// Almost no water left: it evaporates, so the cell is cleanly dry again.
			if (eta - m_ground[cell] < kDryDepth)
				eta = m_ground[cell];
			else
				++wetCells;
			m_eta[cell] = eta;
		}
	}
	m_wetCells = wetCells;
}

// Code Modification - Ocean Shore Wave Sets: Mirror of ShoreWaveSetWarp, ShoreWaveCrestOffset, ShoreWaveSetPatch and
// ShoreWaveSetHeight in WaterShoreWaves.cfi,
// so the waves entering the box keep the sets of the waves drawn outside. Both must change together.
namespace
{
const float kShoreWaveSetCrests = 7.0f;
const float kShoreWaveSetSpacing = 0.35f;
const float kShoreWaveTwoPi = 6.28318531f;

float ShoreWaveSetWarp(float phase, float sets)
{
	return phase + sets * kShoreWaveSetSpacing * kShoreWaveSetCrests / kShoreWaveTwoPi * sinf(kShoreWaveTwoPi * phase / kShoreWaveSetCrests);
}

float ShoreWaveCrestOffset(const Vec2& worldXY, float wavelength, float sets)
{
	const float noise = 0.7f * ShoreWaveValueNoise(worldXY / 45.0f) + 0.3f * ShoreWaveValueNoise(worldXY / 17.0f + Vec2(31.0f, 31.0f));
	return sets * 1.1f * min(1.0f, 15.0f / wavelength) * (noise - 0.5f);
}

float ShoreWaveSetPatch(const Vec2& worldXY, float crestIndex, float sets)
{
	const float noise = ShoreWaveValueNoise(worldXY / 35.0f + Vec2(crestIndex * 1.7f, crestIndex * 0.9f));
	return LERP(1.0f, 0.15f + 1.35f * SmoothStep(0.3f, 0.75f, noise), sets);
}

float ShoreWaveSetHeight(float crestIndex, float sets)
{
	const float wave = 0.5f + 0.5f * cosf(kShoreWaveTwoPi * (crestIndex + 0.5f) / kShoreWaveSetCrests);
	return LERP(1.0f, (0.55f + 0.75f * wave * wave) / 0.83f, sets);
}
}
// End of Code Modification - Ocean Shore Wave Sets

// Analytic shoreline wave of WaterShoreWaves.cfi (height only, before the barrel): the ocean outside the box.
float COceanLocalSim::BorderTargetHeight(const Vec2& worldXY, float time, const SOceanShoreWaveSettings& shore, const COceanShoreField& field, Vec2& waveDirection) const
{
	waveDirection = Vec2(ZERO);
	Vec4 texel;
	if (!field.Sample(worldXY, texel))
		return 0.0f;

	const Vec4 fieldParams = field.GetFieldParams();
	const Vec2 fieldUV((worldXY.x - fieldParams.x) * fieldParams.z, (worldXY.y - fieldParams.y) * fieldParams.z);
	const float windowFade = clamp_tpl(min(fieldUV.x, 1.0f - fieldUV.x) * 16.0f, 0.0f, 1.0f) * clamp_tpl(min(fieldUV.y, 1.0f - fieldUV.y) * 16.0f, 0.0f, 1.0f);

	const float distanceToShore = texel.x;
	const float depth = texel.y;
	const Vec2 towardsShore(texel.z, texel.w);
	const float directionLength = towardsShore.GetLength();

	const float height = shore.height;
	const float wavelength = max(shore.wavelength, 1.0f);
	const float range = max(shore.range, 1.0f);
	const float runup = max(shore.runup, 0.01f);

	const float formation = clamp_tpl((range - distanceToShore) / (0.4f * range), 0.0f, 1.0f);
	const float confidence = clamp_tpl(directionLength * 2.5f - 1.0f, 0.0f, 1.0f);
	const float beach = clamp_tpl(1.0f + distanceToShore / runup, 0.0f, 1.0f);
	const float envelope = formation * confidence * beach * windowFade;
	if (envelope <= 0.0f)
		return 0.0f;

	// Code Modification - Ocean Shore Wave Sets: Same warp as the shader.
	const float sets = GetCVars()->e_WaterOceanShoreWaveSets > 0 ? 1.0f : 0.0f;
	const float phase = ShoreWaveSetWarp((distanceToShore + shore.speed * time) / wavelength + ShoreWaveCrestOffset(worldXY, wavelength, sets), sets);
	// End of Code Modification - Ocean Shore Wave Sets
	const float crestCoordinate = phase - 0.5f;
	const float crestIndex = floorf(crestCoordinate);
	const float crestBlend = SmoothStep(0.0f, 1.0f, crestCoordinate - crestIndex);
	const float waveRandom = LERP(ShoreWaveHash(crestIndex), ShoreWaveHash(crestIndex + 1.0f), crestBlend);
	const float alongShore = ShoreWaveValueNoise(worldXY * 0.02f + Vec2(crestCoordinate * 0.37f, 0.0f));
	float heightVariation = LERP(1.0f, (0.35f + 1.1f * waveRandom) * (0.55f + 0.9f * alongShore), shore.variation);
	heightVariation *= LERP(ShoreWaveSetHeight(crestIndex, sets) * ShoreWaveSetPatch(worldXY, crestIndex, sets),
		ShoreWaveSetHeight(crestIndex + 1.0f, sets) * ShoreWaveSetPatch(worldXY, crestIndex + 1.0f, sets), crestBlend); // Code Modification - Ocean Shore Wave Sets

	const float shoaling = 1.0f + 0.6f * clamp_tpl(1.0f - distanceToShore / range, 0.0f, 1.0f);
	float amplitude = 0.5f * height * heightVariation * shoaling * envelope;
	const float depthRatio = 2.0f * amplitude / max(depth, 0.05f);
	const float breakAmount = SmoothStep(0.55f, 0.95f, depthRatio) * clamp_tpl(shore.breaking, 0.0f, 1.0f);
	const float collapse = SmoothStep(0.9f, 1.7f, depthRatio);
	amplitude *= LERP(1.0f, 0.35f, collapse);

	const float fraction = phase - floorf(phase);
	const float phi = (fraction - 0.5f) * 2.0f * gf_PI;
	// Code Modification - Ocean Breaking Curl Controls: The barrel is a material slider the CPU cannot read; the border
	// of the CPU solver assumes the default barrel, which only shapes the crest, not where the water is.
	const float skew = min(0.5f + 1.3f * max(breakAmount, collapse), 1.0f);
	// End of Code Modification - Ocean Breaking Curl Controls
	const float warpedPhi = phi - skew * 0.5f * (1.0f - cosf(phi));

	waveDirection = directionLength > 1e-4f ? towardsShore / directionLength : Vec2(ZERO);
	return amplitude * cosf(warpedPhi);
}

// The border band is pulled towards the ocean outside: its height and the velocity of a wave travelling towards the
// shore, so the swell enters the box and the water reflected inside leaves it without bouncing off the edge.
void COceanLocalSim::PrepareBorder(const SOceanShoreWaveSettings& shore, const COceanShoreField* pShoreField, float time)
{
	for (size_t i = 0; i < m_borderList.size(); ++i)
	{
		const int cell = m_borderList[i];
		const int x = cell % m_sizeX;
		const int y = cell / m_sizeX;
		const Vec2 worldXY(m_origin.x + (x + 0.5f) * m_cellSize, m_origin.y + (y + 0.5f) * m_cellSize);
		Vec2 waveDirection(ZERO);
		const float target = pShoreField ? BorderTargetHeight(worldXY, time, shore, *pShoreField, waveDirection) : 0.0f;
		// Land above the water stays as it is; the wave runs up on it from the inside.
		if (m_groundRaw[cell] >= 0.0f && target <= m_ground[cell])
		{
			m_borderTargets[i] = Vec4(ZERO);
			continue;
		}
		// Shallow-water wave velocity: the water moves with the crest and back under the trough.
		const float stillDepth = clamp_tpl(-m_ground[cell], 0.3f, m_maxDepth);
		const float speed = target * sqrtf(kGravity / stillDepth);
		m_borderTargets[i] = Vec4(max(target, m_ground[cell]), waveDirection.x * speed, waveDirection.y * speed, 1.0f);
	}
}

void COceanLocalSim::ApplyBorder(float dt)
{
	const float relaxation = 1.0f - expf(-dt * 20.0f);
	for (size_t i = 0; i < m_borderList.size(); ++i)
	{
		const Vec4& target = m_borderTargets[i];
		if (target.w <= 0.0f)
			continue;
		const int cell = m_borderList[i];
		const int x = cell % m_sizeX;
		const int y = cell / m_sizeX;
		const float weight = m_borderWeight[cell];
		const float blend = weight >= 1.0f ? 1.0f : weight * relaxation;
		m_eta[cell] += (target.x - m_eta[cell]) * blend;

		float& left = m_u[FaceUIndex(x, y)];
		float& right = m_u[FaceUIndex(x + 1, y)];
		float& bottom = m_v[FaceVIndex(x, y)];
		float& top = m_v[FaceVIndex(x, y + 1)];
		left += (target.y - left) * blend;
		right += (target.y - right) * blend;
		bottom += (target.z - bottom) * blend;
		top += (target.z - top) * blend;
	}
}

// Moving physical objects that cross the water push it with their own velocity, which raises a bow wave in front and
// leaves a trough and a wake behind; objects going down or up through the surface drop or lift the water under them.
void COceanLocalSim::ApplyObjects(float dt, float waterLevel)
{
	m_lastObjects = 0;
	const float strength = m_desc.objectPush; // Code Modification - Ocean Local Simulation Controls: Box property.
	if (strength <= 0.0f || !gEnv->pPhysicalWorld)
		return;

	const AABB& bounds = m_desc.worldBounds;
	IPhysicalEntity** ppEntities = nullptr;
	const int count = gEnv->pPhysicalWorld->GetEntitiesInBox(Vec3(bounds.min.x, bounds.min.y, waterLevel - 3.0f), Vec3(bounds.max.x, bounds.max.y, waterLevel + 3.0f), ppEntities, ent_rigid | ent_living);
	const float invCell = 1.0f / m_cellSize;
	const float blend = min(1.0f, dt * 12.0f * strength);

	for (int i = 0; i < count; ++i)
	{
		IPhysicalEntity* pEntity = ppEntities[i];
		pe_status_pos statusPos;
		pe_status_dynamics statusDynamics;
		if (!pEntity || !pEntity->GetStatus(&statusPos) || !pEntity->GetStatus(&statusDynamics))
			continue;
		const Vec3 boundsMin = statusPos.pos + statusPos.BBox[0];
		const Vec3 boundsMax = statusPos.pos + statusPos.BBox[1];
		if (boundsMin.z > waterLevel + 0.3f || boundsMax.z < waterLevel - 2.5f)
			continue;
		const Vec3 velocity = statusDynamics.v;
		if (velocity.GetLengthSquared() < 0.01f)
			continue;

		const int x0 = max(int(floorf((boundsMin.x - m_origin.x) * invCell)), 0);
		const int y0 = max(int(floorf((boundsMin.y - m_origin.y) * invCell)), 0);
		const int x1 = min(int(floorf((boundsMax.x - m_origin.x) * invCell)), m_sizeX - 1);
		const int y1 = min(int(floorf((boundsMax.y - m_origin.y) * invCell)), m_sizeY - 1);
		if (x0 > x1 || y0 > y1)
			continue;
		++m_lastObjects;

		for (int y = y0; y <= y1; ++y)
		{
			for (int x = x0; x <= x1 + 1; ++x)
			{
				float& u = m_u[FaceUIndex(x, y)];
				u += (velocity.x * strength - u) * blend;
			}
		}
		for (int y = y0; y <= y1 + 1; ++y)
		{
			for (int x = x0; x <= x1; ++x)
			{
				float& v = m_v[FaceVIndex(x, y)];
				v += (velocity.y * strength - v) * blend;
			}
		}
		const float drop = clamp_tpl(velocity.z, -6.0f, 6.0f) * dt * 0.5f * strength;
		for (int y = y0; y <= y1; ++y)
		{
			for (int x = x0; x <= x1; ++x)
			{
				const int cell = CellIndex(x, y);
				if (Depth(cell) > kDryDepth)
					m_eta[cell] = max(m_eta[cell] + drop, m_ground[cell]);
			}
		}
	}
}

// Whitewater appears on the steep rising front of a bore and in fast, thin swash, is carried by the flow and fades.
void COceanLocalSim::UpdateFoam(float dt, const std::vector<float>& previousEta)
{
	const int sx = m_sizeX;
	const int sy = m_sizeY;
	const float cellsPerVelocity = dt / m_cellSize;
	const float invTwoCells = 0.5f / m_cellSize;
	const float scale = m_desc.foamAmount * m_foamLevel; // Code Modification - Ocean Local Simulation Controls: Box property.
	const float fade = expf(-dt * 0.9f);

	for (int y = 0; y < sy; ++y)
	{
		for (int x = 0; x < sx; ++x)
		{
			const int cell = CellIndex(x, y);
			const float depth = Depth(cell);
			if (depth <= kDryDepth)
			{
				m_scratchFoam[cell] = 0.0f;
				continue;
			}

			const float u = 0.5f * (m_u[FaceUIndex(x, y)] + m_u[FaceUIndex(x + 1, y)]);
			const float v = 0.5f * (m_v[FaceVIndex(x, y)] + m_v[FaceVIndex(x, y + 1)]);
			float foam = SampleGrid(m_foam.data(), sx, sy, x - u * cellsPerVelocity, y - v * cellsPerVelocity);

			// Dry neighbours do not count: the slope towards the sand is not a breaking front.
			auto neighbourEta = [&](int nx, int ny)
			{
				const int neighbour = CellIndex(clamp_tpl(nx, 0, sx - 1), clamp_tpl(ny, 0, sy - 1));
				return Depth(neighbour) > kDryDepth ? m_eta[neighbour] : m_eta[cell];
			};
			const float slopeX = (neighbourEta(x + 1, y) - neighbourEta(x - 1, y)) * invTwoCells;
			const float slopeY = (neighbourEta(x, y + 1) - neighbourEta(x, y - 1)) * invTwoCells;
			const float slope = sqrtf(slopeX * slopeX + slopeY * slopeY);
			const float rise = (m_eta[cell] - previousEta[cell]) / max(dt, 1e-4f);
			const float breaking = clamp_tpl((slope - 0.35f) * 3.0f, 0.0f, 1.0f) * clamp_tpl(rise * 1.5f, 0.0f, 1.0f);
			const float swash = clamp_tpl(sqrtf(u * u + v * v) - 2.0f, 0.0f, 1.0f) * clamp_tpl(1.0f - depth / 0.4f, 0.0f, 1.0f);

			foam = (foam + dt * (2.0f * breaking + 0.6f * swash) * scale) * fade;
			m_scratchFoam[cell] = clamp_tpl(foam, 0.0f, 0.85f);
		}
	}
	m_foam.swap(m_scratchFoam);
}

void COceanLocalSim::Upload()
{
	IRenderer* pRenderer = GetRenderer();
	if (!pRenderer || m_eta.empty())
		return;

	// Code Modification - Ocean Local Simulation GPU: zw hold the velocity of the water at the cell centre, as written by
	// the GPU solver, so the shader drags its surface detail and foam along the flow with either solver.
	for (int y = 0; y < m_sizeY; ++y)
	{
		for (int x = 0; x < m_sizeX; ++x)
		{
			const int i = CellIndex(x, y);
			const float depth = max(m_eta[i] - m_ground[i], 0.0f);
			const bool wet = depth > kWetRenderDepth;
			const float height = wet ? m_eta[i] - max(kThinFilmDepth - depth, 0.0f) : min(m_groundRaw[i], kDryRenderCeiling) - kDryRenderOffset;
			const float u = wet ? 0.5f * (m_u[FaceUIndex(x, y)] + m_u[FaceUIndex(x + 1, y)]) : 0.0f;
			const float v = wet ? 0.5f * (m_v[FaceVIndex(x, y)] + m_v[FaceVIndex(x, y + 1)]) : 0.0f;
			m_texels[i] = Vec4(height, wet ? m_foam[i] : -1.0f, u, v); // Dry cells are marked -1: the shader does not draw them.
		}
	}
	// End of Code Modification - Ocean Local Simulation GPU

	if (m_textureId > 0 && (m_textureSizeX != m_sizeX || m_textureSizeY != m_sizeY))
	{
		pRenderer->RemoveTexture(m_textureId);
		m_textureId = 0;
	}

	unsigned char* pData = reinterpret_cast<unsigned char*>(m_texels.data());
	if (m_textureId > 0)
	{
		pRenderer->UploadToVideoMemory(pData, m_sizeX, m_sizeY, eTF_R32G32B32A32F, eTF_R32G32B32A32F, 0, false, FILTER_BILINEAR, m_textureId);
	}
	else
	{
		m_textureId = pRenderer->UploadToVideoMemory(pData, m_sizeX, m_sizeY, eTF_R32G32B32A32F, eTF_R32G32B32A32F, 0, false, FILTER_BILINEAR);
		m_textureSizeX = m_sizeX;
		m_textureSizeY = m_sizeY;
	}
}

void COceanLocalSim::DebugDraw(float waterLevel) const
{
	IRenderAuxGeom* pAux = GetRenderer() ? GetRenderer()->GetIRenderAuxGeom() : nullptr;
	if (!pAux)
		return;

	// The simulated grid and the inner edge of the border band, flat on the water.
	const float z = waterLevel + 0.1f;
	const float sizeX = m_sizeX * m_cellSize;
	const float sizeY = m_sizeY * m_cellSize;
	const float band = m_borderCells * m_cellSize;
	const Vec3 outer[4] = { Vec3(m_origin.x, m_origin.y, z), Vec3(m_origin.x + sizeX, m_origin.y, z), Vec3(m_origin.x + sizeX, m_origin.y + sizeY, z), Vec3(m_origin.x, m_origin.y + sizeY, z) };
	const Vec3 inner[4] = { Vec3(m_origin.x + band, m_origin.y + band, z), Vec3(m_origin.x + sizeX - band, m_origin.y + band, z), Vec3(m_origin.x + sizeX - band, m_origin.y + sizeY - band, z), Vec3(m_origin.x + band, m_origin.y + sizeY - band, z) };
	pAux->DrawPolyline(outer, 4, true, RGBA8(0x30, 0x90, 0xff, 0xff), 2.0f);
	pAux->DrawPolyline(inner, 4, true, RGBA8(0x30, 0xff, 0xff, 0xff), 1.0f);

	const float color[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	// Code Modification - Ocean Local Simulation GPU: The water lives on the GPU; its time shows in the GPU profiler
	// under OCEAN_LOCAL_SIMULATION, this is only the CPU side (ground, border and objects).
	if (m_gpu)
	{
		IRenderAuxText::Draw2dLabel(8.0f, 60.0f, 1.6f, color, false, "Ocean local simulation (GPU): %d x %d cells of %.3f m, %d substeps, CPU %.2f ms, border %d x %d, objects %d",
		                            m_sizeX, m_sizeY, m_cellSize, m_lastSubsteps, m_lastUpdateMs, m_borderSizeX, m_borderSizeY, m_lastObjects);
		// Code Modification - Ocean Local Simulation Ground: Where the ground came from, and the inflow of a river.
		IRenderAuxText::Draw2dLabel(8.0f, 80.0f, 1.6f, color, false, "Ground: %s, %d visible objects, %d triangles; %s, inflow side %d, surface %.2f m, speed %.2f m/s",
		                            m_desc.groundFromCollision ? "collision proxies" : "visible meshes", m_rasterizedObjects, m_rasterizedTriangles,
		                            IsIndependent() ? "independent water" : "ocean water", m_inflowSide, m_inflowSurface, m_desc.inflowSpeed);
		// End of Code Modification - Ocean Local Simulation Ground
		// Code Modification - Ocean Local Simulation Source: The sources pouring into the box, each with a marker.
		IRenderAuxText::Draw2dLabel(8.0f, 100.0f, 1.6f, color, false, "Water sources in the box: %d", m_sourceCount);
		for (int i = 0; i < m_sourceCount; ++i)
		{
			const Vec4& source = m_sources[i];
			pAux->DrawCylinder(Vec3(source.x, source.y, m_desc.worldBounds.max.z), Vec3(0.0f, 0.0f, 1.0f), source.z, 0.2f, RGBA8(0x30, 0xc0, 0xff, 0xff));
		}
		// End of Code Modification - Ocean Local Simulation Source
		return;
	}
	// End of Code Modification - Ocean Local Simulation GPU
	IRenderAuxText::Draw2dLabel(8.0f, 60.0f, 1.6f, color, false, "Ocean local simulation: %d x %d cells of %.2f m, %d substeps, %.2f ms, wet cells %d, objects %d",
	                            m_sizeX, m_sizeY, m_cellSize, m_lastSubsteps, m_lastUpdateMs, m_wetCells, m_lastObjects);
}

void COceanLocalSim::GetMemoryUsage(ICrySizer* pSizer) const
{
	pSizer->AddObject(this, sizeof(*this));
	pSizer->AddContainer(m_ground);
	pSizer->AddContainer(m_groundRaw);
	pSizer->AddContainer(m_eta);
	pSizer->AddContainer(m_foam);
	pSizer->AddContainer(m_u);
	pSizer->AddContainer(m_v);
	pSizer->AddContainer(m_scratchU);
	pSizer->AddContainer(m_scratchV);
	pSizer->AddContainer(m_scratchCell);
	pSizer->AddContainer(m_scratchFoam);
	pSizer->AddContainer(m_outflowScale);
	pSizer->AddContainer(m_borderWeight);
	pSizer->AddContainer(m_borderList);
	pSizer->AddContainer(m_borderTargets);
	pSizer->AddContainer(m_texels);
	// Code Modification - Ocean Local Simulation GPU
	pSizer->AddContainer(m_rayMask);
	pSizer->AddContainer(m_borderCoarseList);
	pSizer->AddContainer(m_borderTexels);
	// End of Code Modification - Ocean Local Simulation GPU
}

// Code Modification - Ocean Local Simulation GPU: Inputs of the GPU solver and the parameters of the frame.
void COceanLocalSim::UploadGround()
{
	IRenderer* pRenderer = GetRenderer();
	if (!pRenderer || m_groundRaw.empty())
		return;
	if (m_groundTextureId > 0)
		pRenderer->RemoveTexture(m_groundTextureId);
	// Raw ground only: the GPU applies the depth limit itself, which follows the wave speed of the ocean every frame.
	std::vector<Vec4> texels(m_groundRaw.size());
	for (size_t i = 0; i < m_groundRaw.size(); ++i)
		texels[i] = Vec4(m_groundRaw[i], 0.0f, 0.0f, 0.0f);
	m_groundTextureId = pRenderer->UploadToVideoMemory(reinterpret_cast<unsigned char*>(texels.data()), m_sizeX, m_sizeY, eTF_R32G32B32A32F, eTF_R32G32B32A32F, 0, false, FILTER_POINT);
}

// The ocean outside along the band: its surface and the direction towards the shore, on a coarse grid that the GPU
// interpolates. The texels inside the box keep zero and are never sampled.
void COceanLocalSim::PrepareCoarseBorder(const SOceanShoreWaveSettings& shore, const COceanShoreField* pShoreField, float time)
{
	IRenderer* pRenderer = GetRenderer();
	if (!pRenderer || m_borderTexels.empty())
		return;

	const float texelX = m_sizeX * m_cellSize / m_borderSizeX;
	const float texelY = m_sizeY * m_cellSize / m_borderSizeY;
	for (const int texel : m_borderCoarseList)
	{
		const int x = texel % m_borderSizeX;
		const int y = texel / m_borderSizeX;
		const Vec2 worldXY(m_origin.x + (x + 0.5f) * texelX, m_origin.y + (y + 0.5f) * texelY);
		Vec2 waveDirection(ZERO);
		const float target = pShoreField ? BorderTargetHeight(worldXY, time, shore, *pShoreField, waveDirection) : 0.0f;
		m_borderTexels[texel] = Vec4(target, waveDirection.x, waveDirection.y, 0.0f);
	}

	unsigned char* pData = reinterpret_cast<unsigned char*>(m_borderTexels.data());
	if (m_borderTextureId > 0)
		pRenderer->UploadToVideoMemory(pData, m_borderSizeX, m_borderSizeY, eTF_R32G32B32A32F, eTF_R32G32B32A32F, 0, false, FILTER_POINT, m_borderTextureId);
	else
		m_borderTextureId = pRenderer->UploadToVideoMemory(pData, m_borderSizeX, m_borderSizeY, eTF_R32G32B32A32F, eTF_R32G32B32A32F, 0, false, FILTER_POINT);
}

// Moving physical objects crossing the water: their footprint and velocity, applied by the GPU every step.
void COceanLocalSim::CollectObjects(float waterLevel)
{
	m_objectCount = 0;
	m_lastObjects = 0;
	if (m_desc.objectPush <= 0.0f || !gEnv->pPhysicalWorld) // Code Modification - Ocean Local Simulation Controls: Box property; 0 skips the object query.
		return;

	const AABB& bounds = m_desc.worldBounds;
	IPhysicalEntity** ppEntities = nullptr;
	const int count = gEnv->pPhysicalWorld->GetEntitiesInBox(Vec3(bounds.min.x, bounds.min.y, waterLevel - 3.0f), Vec3(bounds.max.x, bounds.max.y, waterLevel + 3.0f), ppEntities, ent_rigid | ent_living);
	const Vec2 gridMax = m_origin + Vec2(m_sizeX * m_cellSize, m_sizeY * m_cellSize);
	for (int i = 0; i < count && m_objectCount < CREWaterOcean::SWaterOceanParam::LocalSimMaxObjects; ++i)
	{
		IPhysicalEntity* pEntity = ppEntities[i];
		pe_status_pos statusPos;
		pe_status_dynamics statusDynamics;
		if (!pEntity || !pEntity->GetStatus(&statusPos) || !pEntity->GetStatus(&statusDynamics))
			continue;
		const Vec3 boundsMin = statusPos.pos + statusPos.BBox[0];
		const Vec3 boundsMax = statusPos.pos + statusPos.BBox[1];
		if (boundsMin.z > waterLevel + 0.3f || boundsMax.z < waterLevel - 2.5f)
			continue;
		if (statusDynamics.v.GetLengthSquared() < 0.01f)
			continue;
		if (boundsMax.x < m_origin.x || boundsMax.y < m_origin.y || boundsMin.x > gridMax.x || boundsMin.y > gridMax.y)
			continue;
		m_objects[2 * m_objectCount] = Vec4(boundsMin.x, boundsMin.y, boundsMax.x, boundsMax.y);
		m_objects[2 * m_objectCount + 1] = Vec4(statusDynamics.v, 0.0f);
		++m_objectCount;
	}
	m_lastObjects = m_objectCount;
}

// Code Modification - Ocean Local Simulation Source: Whole function is new.
// Sources inside the box pour into the cells whose centre lies within their spot. The cells are counted here exactly
// as the shader tests them, so the water added per second matches the flow rate whatever the cell size.
void COceanLocalSim::CollectSources(float pourTime)
{
	m_sourceCount = 0;
	CWaterRippleManager* pRippleManager = Get3DEngine()->GetWaterRippleManager();
	if (!pRippleManager || m_sizeX == 0)
		return;
	const AABB& bounds = m_desc.worldBounds;
	// Code Modification - Ocean Local Simulation Source Impact: Clock of the eddies around the landing spots, wrapped so
	// the shader keeps its precision.
	const float eddyTime = fmodf(gEnv->pTimer->GetCurrTime(), 600.0f);
	// End of Code Modification - Ocean Local Simulation Source Impact
	for (CWaterRippleManager::SWaterSource& source : pRippleManager->GetWaterSourcesForUpdate())
	{
		if (m_sourceCount >= CREWaterOcean::SWaterOceanParam::LocalSimMaxSources)
			break;
		const SOceanWaterSourceDesc& desc = source.desc;
		if (desc.flowRate <= 0.0f || !bounds.IsContainPoint(desc.position))
			continue;
		// Code Modification - Ocean Local Simulation Source Limit: A source with a volume limit pours what is left of it,
		// then stops; the last frame pours only the rest, so the pool gets exactly the volume asked for.
		float flowRate = desc.flowRate;
		if (desc.volumeLimit > 0.0f)
		{
			const float remaining = desc.volumeLimit - source.pouredVolume;
			if (remaining <= 0.0f)
				continue;
			if (pourTime > 0.0f)
				flowRate = min(flowRate, remaining / pourTime);
		}
		// The GPU only runs the water once its ground and border are uploaded; m_ready is set right after this.
		if (m_groundTextureId > 0 && m_borderTextureId > 0)
			source.pouredVolume += flowRate * pourTime;
		// End of Code Modification - Ocean Local Simulation Source Limit
		// Never smaller than the cell under the source: a thin pipe over coarse cells still pours (a cell centre is at
		// most 0.71 cells away from any point of the cell).
		const float radius = max(desc.radius, 0.75f * m_cellSize);
		const Vec2 center = (Vec2(desc.position.x, desc.position.y) - m_origin) / m_cellSize;
		const float radiusCells = radius / m_cellSize;
		const int x0 = max(int(floorf(center.x - radiusCells)) - 1, 0);
		const int x1 = min(int(ceilf(center.x + radiusCells)) + 1, m_sizeX - 1);
		const int y0 = max(int(floorf(center.y - radiusCells)) - 1, 0);
		const int y1 = min(int(ceilf(center.y + radiusCells)) + 1, m_sizeY - 1);
		int cells = 0;
		for (int y = y0; y <= y1; ++y)
		{
			for (int x = x0; x <= x1; ++x)
			{
				if ((Vec2(x + 0.5f, y + 0.5f) - center).GetLength2() <= radiusCells * radiusCells)
					++cells;
			}
		}
		if (cells == 0)
			continue;
		// Code Modification - Ocean Local Simulation Source Impact: The height of the source sets how fast its water lands.
		m_sourceParams[m_sourceCount] = Vec4(desc.position.z - m_waterLevel, eddyTime, 0.0f, 0.0f);
		// End of Code Modification - Ocean Local Simulation Source Impact
		m_sources[m_sourceCount++] = Vec4(desc.position.x, desc.position.y, radius, flowRate / (cells * m_cellSize * m_cellSize)); // Code Modification - Ocean Local Simulation Source Limit: flowRate may be cut by the limit.
	}
}
// End of Code Modification - Ocean Local Simulation Source

void COceanLocalSim::FillOceanParam(CREWaterOcean::SWaterOceanParam& param) const
{
	param.localSimTextureId = 0;
	param.localSimParams0 = Vec4(ZERO);
	param.localSimParams1 = Vec4(ZERO);
	param.localSimGroundTextureId = 0;
	param.localSimBorderTextureId = 0;
	param.localSimGeneration = m_generation;
	param.localSimGrid = Vec4(ZERO);
	param.localSimPhysics = Vec4(ZERO);
	param.localSimPatch = Vec4(ZERO);
	param.localSimObjectCount = 0;
	param.localSimFlow = Vec4(ZERO);  // Code Modification - Ocean Local Simulation River
	param.localSimInflow = Vec4(ZERO); // Code Modification - Ocean Local Simulation River
	param.localSimCurl = 0.0f;        // Code Modification - Ocean Local Simulation Curl
	param.localSimSourceCount = 0;    // Code Modification - Ocean Local Simulation Source
	param.localSimBreaking = Vec4(ZERO); // Code Modification - Ocean Local Simulation Breaking
	if (m_sizeX == 0)
		return;

	const auto* pCVars = GetCVars();
	if (m_gpu)
	{
		// The ground goes out even while the box is not drawn: it keeps the water on the GPU for when the camera returns.
		if (!m_groundReady || m_groundTextureId <= 0)
			return;
		param.localSimGroundTextureId = m_groundTextureId;
		param.localSimBorderTextureId = m_borderTextureId;
		param.localSimGrid = Vec4(float(m_sizeX), float(m_sizeY), m_ready ? float(m_lastSubsteps) : 0.0f, m_stepTime);
		// Code Modification - Ocean Local Simulation Controls: Foam and object push come from the box properties.
		param.localSimPhysics = Vec4(m_maxDepth, m_desc.foamAmount * m_foamLevel, m_desc.objectPush, float(m_borderCells));
		// End of Code Modification - Ocean Local Simulation Controls
		param.localSimBreaking = m_breaking; // Code Modification - Ocean Local Simulation Breaking
		param.localSimObjectCount = m_ready ? m_objectCount : 0;
		for (int i = 0; i < 2 * param.localSimObjectCount; ++i)
			param.localSimObjects[i] = m_objects[i];
		// Code Modification - Ocean Local Simulation Source
		param.localSimSourceCount = m_ready ? m_sourceCount : 0;
		for (int i = 0; i < param.localSimSourceCount; ++i)
		{
			param.localSimSources[i] = m_sources[i];
			param.localSimSourceParams[i] = m_sourceParams[i]; // Code Modification - Ocean Local Simulation Source Impact
		}
		// End of Code Modification - Ocean Local Simulation Source
		// Code Modification - Ocean Local Simulation River: Inflow side, its surface and speed, and the independent flag.
		if (IsIndependent())
		{
			param.localSimFlow = Vec4(m_desc.inflowDepth > 0.0f && m_inflowLast >= m_inflowFirst ? float(m_inflowSide) : 0.0f, m_inflowSurface, m_desc.inflowSpeed, 1.0f);
			param.localSimInflow = Vec4(float(m_inflowFirst), float(m_inflowLast), 0.0f, 0.0f);
		}
		// End of Code Modification - Ocean Local Simulation River
	}
	else if (m_ready)
	{
		param.localSimTextureId = m_textureId;
	}
	if (!m_ready)
		return;

	param.localSimParams0 = GetParams0();
	param.localSimParams1 = GetParams1();
	const int quads = clamp_tpl(max(m_sizeX, m_sizeY), kMinPatchQuads, kMaxPatchQuads);
	// Code Modification - Ocean Local Simulation Pause: The dense mesh of a box outside the view covers no pixel, but its
	// vertices were still processed every frame.
	const bool drawPatch = pCVars->e_WaterOceanLocalSimMesh > 0 && m_boxVisible;
	// End of Code Modification - Ocean Local Simulation Pause
	// Code Modification - Ocean Local Simulation River: Water of its own does not blend into the ocean at the edge of
	// the box (it may stand meters above it): no blend band (y = 0 gives a hard edge) and no mesh past the box.
	const bool bIndependent = IsIndependent();
	if (bIndependent)
		param.localSimParams1.y = 0.0f;
	// Code Modification - Ocean Local Simulation Controls: The flow detail comes from the box properties.
	param.localSimPatch = Vec4(bIndependent ? 0.0f : kPatchMargin, drawPatch ? 1.0f : 0.0f, m_desc.flowDetail, float(quads));
	// End of Code Modification - Ocean Local Simulation Controls
	// End of Code Modification - Ocean Local Simulation River
	param.localSimCurl = m_desc.frontCurl; // Code Modification - Ocean Local Simulation Curl (Controls: box property, not a console value)
	// Code Modification - Ocean Local Simulation Breaking: Spilling waves never curl; Front Curl stays the upper limit of
	// the plunging ones. The beach slope does not reach this side, so a little curl stays for steep ground at mid heights.
	if (m_breaking.x > 0.0f)
		param.localSimCurl *= min(m_breaking.y + 0.25f * SmoothStep(0.5f, 1.0f, m_breaking.z), 1.0f);
	// End of Code Modification - Ocean Local Simulation Breaking
}
// End of Code Modification - Ocean Local Simulation GPU
// End of Code Modification - Ocean Local Simulation
