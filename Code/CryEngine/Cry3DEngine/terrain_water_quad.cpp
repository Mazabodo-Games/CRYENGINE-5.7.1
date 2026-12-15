// Copyright 2004-2021 Crytek GmbH / Crytek Group. All rights reserved.

// -------------------------------------------------------------------------
//  File name:   terrain_water_quad.cpp
//  Version:     v1.00
//  Created:     28/8/2001 by Vladimir Kajalin
//  Compilers:   Visual Studio.NET
//  Description: Create and draw terrain water geometry (screen space grid, cycle buffers)
// -------------------------------------------------------------------------
//  History:
//
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"

#include "terrain_water.h"
#include "PolygonClipContext.h"
#include "3dEngine.h"
#include "ObjMan.h"
#include "MatMan.h"
#include "VisAreas.h"
// Code Modification - Ocean Clipmap Mesh: Vertex de-duplication while building the ring mesh.
#include <unordered_map>
// End of Code Modification - Ocean Clipmap Mesh

namespace
{
static const float OCEAN_FOG_DENSITY_MINIMUM = 0.0001f;

// Code Modification - Ocean Underwater Fog Darkness: The underwater fog is rendered by
// WaterFogVolume.cfx rather than Water.cfx, so the ocean material parameter cannot reach that
// pass through the regular surface-material constants. This helper bridges the
// OceanUnderwaterFogDarkness material value to m_wvoParams.m_underwaterFogDarkness; the render
// element then packs it into cUnderWaterInScatterConst.y for WaterFogVolume.cfx. Without this
// bridge, the GPU fog pass would always receive the default darkness value.
float GetOceanMaterialFloatParam(IMaterial* pMaterial, const char* szParamName, const float defaultValue)
{
	if (!pMaterial || !szParamName)
	{
		return defaultValue;
	}

	SShaderItem& shaderItem = pMaterial->GetShaderItem(0);
	if (!shaderItem.m_pShaderResources)
	{
		return defaultValue;
	}

	DynArrayRef<SShaderParam>& shaderParams = shaderItem.m_pShaderResources->GetParameters();
	for (int i = 0; i < shaderParams.size(); ++i)
	{
		const SShaderParam& shaderParam = shaderParams[i];
		if (stricmp(shaderParam.m_Name, szParamName) != 0)
		{
			continue;
		}

		switch (shaderParam.m_Type)
		{
		case eType_HALF:
		case eType_FLOAT:
			return shaderParam.m_Value.m_Float;
		case eType_SHORT:
			return static_cast<float>(shaderParam.m_Value.m_Short);
		case eType_INT:
		case eType_TEXTURE_HANDLE:
			return static_cast<float>(shaderParam.m_Value.m_Int);
		default:
			return defaultValue;
		}
	}

	return defaultValue;
}
// End of Code Modification - Ocean Underwater Fog Darkness

std::tuple<uint32, uint32> GenerateOceanSurfaceVertices(
  SVF_P3F_C4B_T2F* pDestVertices,
  vtx_idx* pDestIndices,
  int32 nScrGridSizeY,
  float fRcpScrGridSizeY,
  int32 nScrGridSizeX,
  float fRcpScrGridSizeX,
  bool bUseTessHW,
  int32 swathWidth)
{
	if (!pDestVertices || !pDestIndices)
	{
		return std::make_tuple(0u, 0u);
	}

	SVF_P3F_C4B_T2F* pVertices = pDestVertices;
	vtx_idx* pIndices = pDestIndices;
	uint32 verticesCount = 0;
	uint32 indicesCount = 0;

	SVF_P3F_C4B_T2F tmp;
	Vec3 vv;
	vv.z = 0;

	// Grid vertex generation
	for (int32 y(0); y < nScrGridSizeY; ++y)
	{
		vv.y = (float)y * fRcpScrGridSizeY;// + fRcpScrGridSize;

		for (int32 x(0); x < nScrGridSizeX; ++x)
		{
			// vert 1
			vv.x = (float)x * fRcpScrGridSizeX;// + fRcpScrGridSize;

			// store in z edges information
			float fx = fabs((vv.x) * 2.0f - 1.0f);
			float fy = fabs((vv.y) * 2.0f - 1.0f);
			//float fEdgeDisplace = sqrt_tpl(fx*fx + fy * fy);//max(fx, fy);
			float fEdgeDisplace = max(fx, fy);
			//sqrt_tpl(fx*fx + fy * fy);
			vv.z = fEdgeDisplace; //!((y==0 ||y == nScrGridSize-1) || (x==0 || x == nScrGridSize-1));

			tmp.xyz = vv;
			*pVertices = tmp;
			++pVertices;
			++verticesCount;
		}
	}

	auto AddIndex = [&pIndices, &indicesCount](vtx_idx index)
	{
		*pIndices = index;
		++pIndices;
		++indicesCount;
	};

	if (bUseTessHW)
	{
		// Normal approach
		int32 nIndex = 0;
		for (int32 y(0); y < nScrGridSizeY - 1; ++y)
		{
			for (int32 x(0); x < nScrGridSizeX - 1; ++x, ++nIndex)
			{
				AddIndex(nScrGridSizeX * y + x);
				AddIndex(nScrGridSizeX * y + x + 1);
				AddIndex(nScrGridSizeX * (y + 1) + x);

				AddIndex(nScrGridSizeX * (y + 1) + x);
				AddIndex(nScrGridSizeX * y + x + 1);
				AddIndex(nScrGridSizeX * (y + 1) + x + 1);

				//m_pMeshIndices.Add( nIndex );
				//m_pMeshIndices.Add( nIndex + 1);
				//m_pMeshIndices.Add( nIndex + nScrGridSizeX);

				//m_pMeshIndices.Add( nIndex + nScrGridSizeX);
				//m_pMeshIndices.Add( nIndex + 1);
				//m_pMeshIndices.Add( nIndex + nScrGridSizeX + 1);
			}
		}
	}
	else
	{
		// Grid index generation

		if (swathWidth <= 0)
		{
			// Normal approach
			int32 nIndex = 0;
			for (int32 y(0); y < nScrGridSizeY - 1; ++y)
			{
				for (int32 x(0); x < nScrGridSizeX; ++x, ++nIndex)
				{
					AddIndex(nIndex);
					AddIndex(nIndex + nScrGridSizeX);
				}

				if (nScrGridSizeY - 2 > y)
				{
					AddIndex(nIndex + nScrGridSizeY - 1);
					AddIndex(nIndex);
				}
			}
		}
		else
		{
			// Boustrophedonic walk
			//
			//  0  1  2  3  4
			//  5  6  7  8  9
			// 10 11 12 13 14
			// 15 16 17 18 19
			//
			// Should generate the following indices
			// 0 5 1 6 2 7 3 8 4 9 9 14 14 9 13 8 12 7 11 6 10 5 5 10 10 15 11 16 12 17 13 18 14 19
			//

			int32 startX = 0, endX = swathWidth - 1;

			do
			{

				for (int32 y(0); y < nScrGridSizeY - 1; y += 2)
				{
					// Forward
					for (int32 x(startX); x <= endX; ++x)
					{
						AddIndex(y * nScrGridSizeX + x);
						AddIndex((y + 1) * nScrGridSizeX + x);
					}

					// Can we go backwards?
					if (y + 2 < nScrGridSizeY)
					{
						// Restart strip by duplicating last and first of next strip
						AddIndex((y + 1) * nScrGridSizeX + endX);
						AddIndex((y + 2) * nScrGridSizeX + endX);

						//Backward
						for (int32 x(endX); x >= startX; --x)
						{
							AddIndex((y + 2) * nScrGridSizeX + x);
							AddIndex((y + 1) * nScrGridSizeX + x);
						}

						// Restart strip
						if (y + 2 == nScrGridSizeY - 1 && endX < nScrGridSizeX - 1)
						{
							if (endX < nScrGridSizeX - 1)
							{
								// Need to restart at the top of the next column
								AddIndex((nScrGridSizeY - 1) * nScrGridSizeX + startX);
								AddIndex(endX);
							}
						}
						else
						{
							AddIndex((y + 1) * nScrGridSizeX + startX);
							AddIndex((y + 2) * nScrGridSizeX + startX);
						}
					}
					else
					{
						// We can restart to next column
						if (endX < nScrGridSizeX - 1)
						{
							// Restart strip for next swath
							AddIndex((nScrGridSizeY - 1) * nScrGridSizeX + endX);
							AddIndex(endX);
						}
					}
				}

				startX = endX;
				endX = startX + swathWidth - 1;

				if (endX >= nScrGridSizeX) endX = nScrGridSizeX - 1;

			}
			while (startX < nScrGridSizeX - 1);

		}
	}

	return std::make_tuple(verticesCount, indicesCount);
}

// Code Modification - Ocean Clipmap Mesh: Builds the world-space ring mesh of e_WaterOceanMesh 1. Positions are
// offsets in meters from the ring centre; Water.cfx adds the centre (the camera snapped to the coarsest vertex
// spacing) and morphs every level towards the next coarser one with the distance to the camera, so the density
// falls off continuously and the snapping never shows. Level 0 is a full square with n cells per half side; every
// further level is a square annulus with the same cell count, twice the spacing and a hole that exactly matches the
// previous level. Vertices on a seam are shared by both levels, so the mesh is watertight for any per-vertex
// displacement, and the outer boundary vertices of an inner level that do not exist on the coarser level are
// collapsed onto their lower even neighbour, which is where the shader's morph also moves them. Beyond the last
// level, skirt rows double the radius each time and the final row is pushed to the horizon.
// Vertex layout: xyz = offset and edge value (as the screen grid), st.x = level, st.y = skirt row (0 = ring,
// OceanRingHorizonRow = final row).
static const int OceanRingSkirtRows = 4;
static const float OceanRingHorizonRow = 99.0f;

struct SOceanRingMesh
{
	std::vector<SVF_P3F_C4B_T2F> vertices;
	std::vector<vtx_idx>         indices;
};

struct SOceanRingLayout
{
	float tileSize = 8.0f;
	int   tileQuads = 64;
	int   levels = 6;

	int   CellsPerHalfSide() const { return 2 * tileQuads; }
	float FinestSpacing() const    { return tileSize / (float)tileQuads; }
	float FinestHalfSize() const   { return FinestSpacing() * (float)CellsPerHalfSide(); }
	// The whole mesh moves in steps of the coarsest spacing, a multiple of twice every morphing level's spacing, so
	// the parity used by the morph is the same in mesh and in world space.
	float SnapStep() const         { return FinestSpacing() * (float)(1 << (levels - 1)); }
	float Radius() const           { return FinestHalfSize() * (float)(1 << (levels - 1)); }
};

void GenerateOceanRingMesh(SOceanRingMesh& mesh, const SOceanRingLayout& layout)
{
	mesh.vertices.clear();
	mesh.indices.clear();

	const int n = layout.CellsPerHalfSide();
	const int levels = layout.levels;
	const float spacing = layout.FinestSpacing();
	const float radius = layout.Radius();

	// Vertices are keyed by their integer position in finest-spacing units plus the skirt row, so levels share
	// their seams. The first (finest) level that creates a vertex labels it, and seam vertices are always on the
	// even grid of that level, so the morph never moves them.
	std::unordered_map<uint64, vtx_idx> vertexMap;
	vertexMap.reserve((size_t)(2 * n + 1) * (2 * n + 1) * levels);
	auto GetVertex = [&](int x, int y, int level, int skirtRow) -> vtx_idx
	{
		const uint64 key = ((uint64)(uint32)x << 35) | ((uint64)((uint32)y & 0xFFFFFFFFu) << 3) | (uint64)skirtRow;
		auto it = vertexMap.find(key);
		if (it != vertexMap.end())
			return it->second;

		SVF_P3F_C4B_T2F vertex;
		ZeroStruct(vertex);
		vertex.xyz.x = (float)x * spacing;
		vertex.xyz.y = (float)y * spacing;
		// Same meaning as the screen grid's edge value: the tessellated path fades the FFT normals with it.
		const float squareDistance = max(fabs_tpl(vertex.xyz.x), fabs_tpl(vertex.xyz.y)) * (float)(skirtRow > 0 ? (1 << skirtRow) : 1);
		vertex.xyz.z = (skirtRow == OceanRingSkirtRows) ? 1.0f : min(squareDistance / max(2.0f * radius, 500.0f), 0.97f);
		vertex.st.x = (float)level;
		vertex.st.y = (skirtRow == OceanRingSkirtRows) ? OceanRingHorizonRow : (float)skirtRow;
		const vtx_idx index = (vtx_idx)mesh.vertices.size();
		mesh.vertices.push_back(vertex);
		vertexMap.emplace(key, index);
		return index;
	};

	// Triangles are kept counter-clockwise seen from above; ones collapsed by the seam stitching are dropped.
	auto AddTriangle = [&](const Vec2i& a, const Vec2i& b, const Vec2i& c, vtx_idx ia, vtx_idx ib, vtx_idx ic)
	{
		if (ia == ib || ib == ic || ia == ic)
			return;
		const int64 area = (int64)(b.x - a.x) * (c.y - a.y) - (int64)(b.y - a.y) * (c.x - a.x);
		if (area == 0)
			return;
		mesh.indices.push_back(ia);
		mesh.indices.push_back(area > 0 ? ib : ic);
		mesh.indices.push_back(area > 0 ? ic : ib);
	};

	for (int level = 0; level < levels; ++level)
	{
		const int step = 1 << level;
		const int hole = (level == 0) ? 0 : n / 2;
		const bool bStitch = level + 1 < levels;

		// Level cell coordinates to finest units, with the seam collapse on the outer boundary.
		auto Resolve = [&](int i, int j) -> Vec2i
		{
			if (bStitch)
			{
				if (abs(i) == n && (j & 1))
					--j;
				else if (abs(j) == n && (i & 1))
					--i;
			}
			return Vec2i(i * step, j * step);
		};

		for (int j = -n; j < n; ++j)
		{
			for (int i = -n; i < n; ++i)
			{
				if (hole && i >= -hole && i < hole && j >= -hole && j < hole)
					continue;

				const Vec2i p00 = Resolve(i, j), p10 = Resolve(i + 1, j), p01 = Resolve(i, j + 1), p11 = Resolve(i + 1, j + 1);
				const vtx_idx v00 = GetVertex(p00.x, p00.y, level, 0), v10 = GetVertex(p10.x, p10.y, level, 0);
				const vtx_idx v01 = GetVertex(p01.x, p01.y, level, 0), v11 = GetVertex(p11.x, p11.y, level, 0);
				// Every 2x2 block has its four diagonals through the block centre, which is what lets the odd
				// vertices collapse onto their lower even neighbour without folding triangles.
				if (((i + j) & 1) == 0)
				{
					AddTriangle(p00, p10, p11, v00, v10, v11);
					AddTriangle(p00, p11, p01, v00, v11, v01);
				}
				else
				{
					AddTriangle(p00, p10, p01, v00, v10, v01);
					AddTriangle(p10, p11, p01, v10, v11, v01);
				}
			}
		}
	}

	// Skirt rows: copies of the last level's boundary at 2, 4, 8... times its radius, the final one at the horizon.
	// They keep the FFT and the shoreline waves on real vertices well past the rings instead of one flat sheet.
	const int lastStep = 1 << (levels - 1);
	std::vector<Vec2i> perimeter;
	perimeter.reserve(8 * n);
	for (int i = -n; i < n; ++i) perimeter.emplace_back(i, -n);
	for (int j = -n; j < n; ++j) perimeter.emplace_back(n, j);
	for (int i = n; i > -n; --i) perimeter.emplace_back(i, n);
	for (int j = n; j > -n; --j) perimeter.emplace_back(-n, j);
	for (int row = 0; row < OceanRingSkirtRows; ++row)
	{
		for (size_t k = 0; k < perimeter.size(); ++k)
		{
			const Vec2i a = perimeter[k] * lastStep;
			const Vec2i b = perimeter[(k + 1) % perimeter.size()] * lastStep;
			const vtx_idx ia = GetVertex(a.x, a.y, levels - 1, row), ib = GetVertex(b.x, b.y, levels - 1, row);
			const vtx_idx fa = GetVertex(a.x, a.y, levels - 1, row + 1), fb = GetVertex(b.x, b.y, levels - 1, row + 1);
			// Orientation from the scaled positions; the outer row is at least twice as far out.
			AddTriangle(a, b, b * 2, ia, ib, fb);
			AddTriangle(a, b * 2, a * 2, ia, fb, fa);
		}
	}
}
// End of Code Modification - Ocean Clipmap Mesh
}

ITimer* COcean::m_pOceanTimer = 0;
CREWaterOcean* COcean::m_pOceanRE = 0;
uint32 COcean::m_nVisiblePixelsCount = ~0;

COcean::COcean(IMaterial* pMat)
	: m_pMaterial(pMat)
{
	m_pBottomCapRenderMesh = 0;

	memset(m_fRECustomData, 0, sizeof(m_fRECustomData));
	memset(m_fREOceanBottomCustomData, 0, sizeof(m_fREOceanBottomCustomData));

	m_fLastFov = 0;
	m_fLastVisibleFrameTime = 0.0f;

	m_pShaderOcclusionQuery = GetRenderer() ?
	                          GetRenderer()->EF_LoadShader("OcclusionTest", 0) : nullptr;
	memset(m_pREOcclusionQueries, 0, sizeof(m_pREOcclusionQueries));

	m_nLastVisibleFrameId = 0;

	m_pBottomCapMaterial = GetMatMan()->LoadMaterial("%ENGINE%/EngineAssets/Materials/Water/WaterOceanBottom", false);
	m_pFogIntoMat = GetMatMan()->LoadMaterial("%ENGINE%/EngineAssets/Materials/Fog/OceanInto", false);
	m_pFogOutofMat = GetMatMan()->LoadMaterial("%ENGINE%/EngineAssets/Materials/Fog/OceanOutof", false);
	m_pFogIntoMatLowSpec = GetMatMan()->LoadMaterial("%ENGINE%/EngineAssets/Materials/Fog/OceanIntoLowSpec", false);
	m_pFogOutofMatLowSpec = GetMatMan()->LoadMaterial("%ENGINE%/EngineAssets/Materials/Fog/OceanOutofLowSpec", false);

	for (int i = 0; i < RT_COMMAND_BUF_COUNT; i++)
	{
		if (GetRenderer())
		{
			m_pWVRE[i] = static_cast<CREWaterVolume*>(GetRenderer()->EF_CreateRE(eDATA_WaterVolume));
			if (m_pWVRE[i])
			{
				m_pWVRE[i]->m_drawWaterSurface = false;
				m_pWVRE[i]->m_pParams = &m_wvParams[i];
				m_pWVRE[i]->m_pOceanParams = &m_wvoParams[i];
				// Code Modification - Water Fog Shadows: Lets the render element pick the ocean fog switches,
				// also on low spec where m_pOceanParams is cleared.
				m_pWVRE[i]->m_isOcean = true;
				// End of Code Modification - Water Fog Shadows
			}
		}
		else
		{
			m_pWVRE[i] = nullptr;
		}
	}

	m_pOceanRE = GetRenderer() ?
	             static_cast<CREWaterOcean*>(GetRenderer()->EF_CreateRE(eDATA_WaterOcean)) : nullptr;

	m_nVertsCount = 0;
	m_nIndicesCount = 0;

	m_bOceanFFT = false;
}

COcean::~COcean()
{
	for (int32 x = 0; x < CYCLE_BUFFERS_NUM; ++x)
	{
		if (m_pREOcclusionQueries[x])
			m_pREOcclusionQueries[x]->Release(true);
	}

	m_pBottomCapRenderMesh = NULL;

	SAFE_RELEASE(m_pOceanRE);
	for (int i = 0; i < RT_COMMAND_BUF_COUNT; i++)
		SAFE_RELEASE(m_pWVRE[i]);

	// Code Modification - Ocean Shore Waves: Free the shoreline field texture with the ocean.
	m_shoreField.Release();
	// End of Code Modification - Ocean Shore Waves
	// Code Modification - Ocean Local Simulation: Free the simulation and its texture with the ocean.
	m_localSim.Release();
	// End of Code Modification - Ocean Local Simulation
}

int32 COcean::GetMemoryUsage()
{
	int32 nSize = 0;

	nSize += sizeofVector(m_pBottomCapVerts);
	nSize += sizeofVector(m_pBottomCapIndices);

	return nSize;
}

void COcean::Update(const SRenderingPassInfo& passInfo)
{
	FUNCTION_PROFILER_3DENGINE;

	C3DEngine* p3DEngine = (C3DEngine*)Get3DEngine();
	IRenderer* pRenderer = GetRenderer();
	if (passInfo.IsRecursivePass() || !passInfo.RenderWaterOcean() || !m_pMaterial)
		return;

	const CCamera& rCamera = passInfo.GetCamera();
	//int32 nFillThreadID = passInfo.ThreadID();
	uint32 nBufID = passInfo.GetFrameID() % CYCLE_BUFFERS_NUM;

	Vec3 vCamPos = rCamera.GetPosition();
	float fWaterLevel = p3DEngine->GetWaterLevel();

	// No hardware FFT support
	m_bOceanFFT = false;
	if (GetCVars()->e_WaterOceanFFT && pRenderer->EF_GetShaderQuality(eST_Water) >= eSQ_High)
	{
		m_bOceanFFT = true;
	}

	if (vCamPos.z < fWaterLevel)
	{
		// if camera is in indoors and lower than ocean level
		// and exit portals are higher than ocean level - skip ocean rendering
		CVisArea* pVisArea = (CVisArea*)p3DEngine->GetVisAreaFromPos(vCamPos);
		if (pVisArea && !pVisArea->IsPortal())
		{
			for (int32 i = 0; i < pVisArea->m_lstConnections.Count(); i++)
			{
				if (pVisArea->m_lstConnections[i]->IsConnectedToOutdoor() && pVisArea->m_lstConnections[i]->m_boxArea.min.z < fWaterLevel)
					break; // there is portal making ocean visible

				if (i == pVisArea->m_lstConnections.Count())
					return; // ocean surface is not visible
			}
		}
	}

	bool bWaterVisible = IsVisible(AABB(), 0.0f, passInfo);
	float _fWaterPlaneSize = rCamera.GetFarPlane();

	// Check if water surface occluded
	if (fabs(m_fLastFov - rCamera.GetFov()) < 0.01f && GetCVars()->e_HwOcclusionCullingWater && passInfo.IsGeneralPass())
	{
		AABB boxOcean(Vec3(vCamPos.x - _fWaterPlaneSize, vCamPos.y - _fWaterPlaneSize, fWaterLevel),
		              Vec3(vCamPos.x + _fWaterPlaneSize, vCamPos.y + _fWaterPlaneSize, fWaterLevel));

		if ((!GetVisAreaManager()->IsOceanVisible() && rCamera.IsAABBVisible_EM(boxOcean)) ||
		    (GetVisAreaManager()->IsOceanVisible() && rCamera.IsAABBVisible_E(boxOcean)))
		{
			// make element if not ready
			if (!m_pREOcclusionQueries[nBufID])
			{
				m_pREOcclusionQueries[nBufID] = (CREOcclusionQuery*)GetRenderer()->EF_CreateRE(eDATA_OcclusionQuery);
				m_pREOcclusionQueries[nBufID]->m_pRMBox = (CRenderMesh*)GetObjManager()->GetRenderMeshBox();
			}

			// get last test result
			//	if((m_pREOcclusionQueries[nFillThreadID][nBufID]->m_nCheckFrame - passInfo.GetFrameID())<2)
			{
				COcean::m_nVisiblePixelsCount = m_pREOcclusionQueries[nBufID]->m_nVisSamples;
				if (COcean::m_nVisiblePixelsCount > 16)
				{
					m_nLastVisibleFrameId = passInfo.GetFrameID();
					bWaterVisible = true;
				}
			}

			// request new test
			m_pREOcclusionQueries[nBufID]->m_vBoxMin(boxOcean.min.x, boxOcean.min.y, boxOcean.min.z - 1.0f);
			m_pREOcclusionQueries[nBufID]->m_vBoxMax(boxOcean.max.x, boxOcean.max.y, boxOcean.max.z);

			m_pREOcclusionQueries[nBufID]->mfReadResult_Try(COcean::m_nVisiblePixelsCount);
			if (!m_pREOcclusionQueries[nBufID]->m_nDrawFrame || m_pREOcclusionQueries[nBufID]->HasSucceeded())
			{
				SShaderItem shItem(m_pShaderOcclusionQuery);
				CRenderObject* pObj = GetIdentityCRenderObject(passInfo);
				if (!pObj)
					return;
				passInfo.GetIRenderView()->AddRenderObject(m_pREOcclusionQueries[nBufID], shItem, pObj, passInfo, EFSLIST_WATER_VOLUMES, 0);
			}
		}
	}
	else
	{
		m_nLastVisibleFrameId = passInfo.GetFrameID();
		bWaterVisible = true;
	}

	// Code Modification - Ocean Local Simulation River: A river or pool box is drawn by the ocean's render element, but
	// it may stand inland where no sea is visible and the occlusion test above would skip the ocean altogether. The
	// sea itself then still draws hidden behind the terrain, the price of drawing the box.
	if (m_localSim.HasActiveIndependentWater())
		bWaterVisible = true;
	// End of Code Modification - Ocean Local Simulation River

	if (bWaterVisible || vCamPos.z < fWaterLevel)
	{
		m_p3DEngine->SetOceanRenderFlags(OCR_OCEANVOLUME_VISIBLE);

		// lazy mesh creation
		if (bWaterVisible)
		{
			Create(passInfo);
		}
	}
}

void COcean::Create(const SRenderingPassInfo& passInfo)
{
	// Code Modification - Ocean Clipmap Mesh: Mode 1 builds the world-space rings once (and again when their CVars
	// change) instead of the screen-space grid. Switching back forces the original grid to be rebuilt.
	{
		SOceanRingLayout layout;
		switch (GetCVars()->e_WaterOceanMeshQuality)
		{
		// Low / Medium / High / Ultra: finest spacing 25 / 12.5 / 9.4 / 9.4 cm, radius 512 / 512 / 768 / 1536 m.
		case 0: layout.tileSize = 8.0f;  layout.tileQuads = 32;  layout.levels = 6; break;
		case 1: layout.tileSize = 8.0f;  layout.tileQuads = 64;  layout.levels = 6; break;
		case 2: layout.tileSize = 12.0f; layout.tileQuads = 128; layout.levels = 6; break;
		case 3: layout.tileSize = 12.0f; layout.tileQuads = 128; layout.levels = 7; break;
		default:
			layout.tileSize = clamp_tpl(GetCVars()->e_WaterOceanMeshTileSize, 2.0f, 64.0f);
			layout.tileQuads = (clamp_tpl(GetCVars()->e_WaterOceanMeshTileQuads, 8, 256) + 3) & ~3;
			layout.levels = clamp_tpl(GetCVars()->e_WaterOceanMeshLevels, 1, 10);
			break;
		}
		// The morph of level 0 needs its area to be clearly larger than one snap step.
		while (layout.levels > 1 && layout.FinestHalfSize() < 4.0f * layout.SnapStep())
			--layout.levels;

		// Code Modification - Ocean Plunging Breaker Mesh: The folded sheet needs the dense rings around the camera, so
		// the breaker uses them without changing the user's e_WaterOceanMesh.
		const bool bBreakerMesh = COceanShoreField::IsBreakerActive(
			COceanShoreField::GetEffectiveSettings(static_cast<C3DEngine*>(Get3DEngine())->m_oceanShoreWaves));
		// End of Code Modification - Ocean Plunging Breaker Mesh
		const int ringMeshKey = (GetCVars()->e_WaterOceanMesh > 0 || bBreakerMesh) // Code Modification - Ocean Plunging Breaker Mesh
		                        ? (1 + layout.tileQuads * 16 + layout.levels + 65536 * (int)(layout.tileSize * 16.0f))
		                        : 0;
		// Code Modification - Ocean Clipmap Mesh: The key lives in the ocean object, which is recreated with every level.
		if (ringMeshKey != m_ringMeshKey)
		{
			m_ringMeshKey = ringMeshKey;
			m_nVertsCount = 0;
			m_nIndicesCount = 0;
			m_nPrevGridDim = 0;
			m_oceanRingParams = Vec4(ZERO);

			if (ringMeshKey)
			{
				SOceanRingMesh ringMesh;
				GenerateOceanRingMesh(ringMesh, layout);

				SVF_P3F_C4B_T2F* pReqVertices = nullptr;
				vtx_idx* pReqIndices = nullptr;
				if (m_pOceanRE->RequestVerticesBuffer(&pReqVertices, (uint8**)&pReqIndices, (uint32)ringMesh.vertices.size(), (uint32)ringMesh.indices.size(), sizeof(vtx_idx)))
				{
					memcpy(pReqVertices, ringMesh.vertices.data(), ringMesh.vertices.size() * sizeof(SVF_P3F_C4B_T2F));
					memcpy(pReqIndices, ringMesh.indices.data(), ringMesh.indices.size() * sizeof(vtx_idx));
					m_nVertsCount = (uint32)ringMesh.vertices.size();
					m_nIndicesCount = (uint32)ringMesh.indices.size();
					m_oceanRingParams = Vec4(layout.FinestSpacing(), layout.FinestHalfSize(), layout.SnapStep(), (float)layout.levels);

					// The render element takes the topology of the new buffers from this flag.
					m_pOceanRE->m_oceanParam[passInfo.ThreadID()].oceanMeshParams.x = 1.0f;
					m_pOceanRE->SubmitVerticesBuffer(m_nVertsCount, m_nIndicesCount, sizeof(vtx_idx), pReqVertices, (uint8*)pReqIndices);
					m_pOceanRE->m_oceanParam[passInfo.ThreadID()].oceanMeshParams.x = 0.0f;

					CryLog("Ocean ring mesh: %u vertices, %u triangles, %.3f m finest spacing, %d levels, %.0f m radius",
					       m_nVertsCount, m_nIndicesCount / 3, layout.FinestSpacing(), layout.levels, layout.Radius());
				}
			}
		}
		if (ringMeshKey)
			return;
	}
	// End of Code Modification - Ocean Clipmap Mesh

	// Calculate water geometry and update vertex buffers
	int32 nScrGridSizeX = 20 * GetCVars()->e_WaterTessellationAmount;

	nScrGridSizeX = (GetCVars()->e_WaterTessellationAmountX && GetCVars()->e_WaterTessellationAmountY) ? GetCVars()->e_WaterTessellationAmountX : nScrGridSizeX;
	int32 nScrGridSizeY = (GetCVars()->e_WaterTessellationAmountX && GetCVars()->e_WaterTessellationAmountY) ? GetCVars()->e_WaterTessellationAmountY : nScrGridSizeX;

	// Store permanently the swath width
	static int32 swathWidth = 0;
	static bool bUsingFFT = false;
	static bool bUseTessHW = false;
	bool bUseWaterTessHW;
	GetRenderer()->EF_Query(EFQ_WaterTessellation, bUseWaterTessHW);

	if (!bUseWaterTessHW && m_bOceanFFT)
		nScrGridSizeX = nScrGridSizeY = 20 * 10; // for hi/very specs - use maximum tessellation

	// Code Modification - Ocean Tessellation Radius: A wider hardware-tessellated grid gets proportionally more cells, so
	// the cells near the camera keep their size and the tessellation factors (edge length / distance) stay the same.
	if (bUseWaterTessHW)
	{
		const float gridScale = COceanShoreField::GetTessellationRadius() / COceanShoreField::kOriginalTessellationRadius;
		if (gridScale > 1.0f)
		{
			nScrGridSizeX = min(int32(ceilf(nScrGridSizeX * gridScale)), 1024);
			nScrGridSizeY = min(int32(ceilf(nScrGridSizeY * gridScale)), 1024);
		}
	}
	// End of Code Modification - Ocean Tessellation Radius

	// swath width must be equal or shorter than nScrGridSizeX, otherwise it causes corrupted indices.
	const int32 currentSwathWidth = min(nScrGridSizeX, GetCVars()->e_WaterTessellationSwathWidth);

	// Generate screen space grid
	if ((m_bOceanFFT && bUsingFFT != m_bOceanFFT) || bUseTessHW != bUseWaterTessHW || swathWidth != currentSwathWidth || !m_nVertsCount || !m_nIndicesCount || nScrGridSizeX * nScrGridSizeY != m_nPrevGridDim)
	{
		const CCamera& pCam = passInfo.GetCamera();

		m_nPrevGridDim = nScrGridSizeX * nScrGridSizeY;
		m_nVertsCount = 0;
		m_nIndicesCount = 0;

		bUsingFFT = m_bOceanFFT;
		bUseTessHW = bUseWaterTessHW;
		// Update the swath width
		swathWidth = currentSwathWidth;

		// Render ocean with screen space tessellation
		const int32 nScreenY = pCam.GetViewSurfaceX();
		const int32 nScreenX = pCam.GetViewSurfaceZ();
		if (!nScreenY || !nScreenX)
			return;

		const float fRcpScrGridSizeX = 1.0f / ((float) nScrGridSizeX - 1);
		const float fRcpScrGridSizeY = 1.0f / ((float) nScrGridSizeY - 1);

		SVF_P3F_C4B_T2F* pReqVertices = nullptr;
		vtx_idx* pReqIndices = nullptr;
		const uint32 reqVerticesCount = nScrGridSizeX * nScrGridSizeY;
		const uint32 reqIndicesCount  = nScrGridSizeX * nScrGridSizeY * 6;
		const bool result = m_pOceanRE->RequestVerticesBuffer(&pReqVertices, (uint8**)&pReqIndices, reqVerticesCount, reqIndicesCount, sizeof(vtx_idx));

		if (!result)
		{
			return;
		}

		auto counts = GenerateOceanSurfaceVertices(pReqVertices, pReqIndices, nScrGridSizeY, fRcpScrGridSizeY, nScrGridSizeX, fRcpScrGridSizeX, bUseTessHW, swathWidth);

		m_nVertsCount = std::get<0>(counts);
		m_nIndicesCount = std::get<1>(counts);
		CRY_ASSERT(m_nVertsCount <= reqVerticesCount);
		CRY_ASSERT(m_nIndicesCount <= reqIndicesCount);

		m_pOceanRE->SubmitVerticesBuffer(m_nVertsCount, m_nIndicesCount, sizeof(vtx_idx), pReqVertices, (uint8*)pReqIndices);
	}
}

void COcean::Render(const SRenderingPassInfo& passInfo)
{
	FUNCTION_PROFILER_3DENGINE;

	DBG_LOCK_TO_THREAD(this);

	// if reaches render stage - means ocean is visible

	C3DEngine* p3DEngine = (C3DEngine*)Get3DEngine();

	float fWaterLevel = p3DEngine->GetWaterLevel();

	const int fillThreadID = passInfo.ThreadID();

	CRenderObject* pObject = passInfo.GetIRenderView()->AllocateTemporaryRenderObject();
	if (!pObject)
		return;
	pObject->SetMatrix(Matrix34::CreateIdentity());
	pObject->m_pRenderNode = this;

	m_fLastFov = passInfo.GetCamera().GetFov();

	// test for multiple lights and shadows support
	m_Camera = passInfo.GetCamera();
	pObject->m_fAlpha = 1.f;//m_fWaterTranspRatio;

	m_fRECustomData[0] = p3DEngine->m_oceanWindDirection;
	m_fRECustomData[1] = p3DEngine->m_oceanWindSpeed;
	m_fRECustomData[2] = 0.0f; // used to be m_oceanWavesSpeed
	m_fRECustomData[3] = p3DEngine->m_oceanWavesAmount;
	m_fRECustomData[4] = p3DEngine->m_oceanWavesSize;

	sincos_tpl(p3DEngine->m_oceanWindDirection, &m_fRECustomData[6], &m_fRECustomData[5]);
	m_fRECustomData[7] = fWaterLevel;
	m_fRECustomData[8] = m_fRECustomData[9] = m_fRECustomData[10] = m_fRECustomData[11] = 0.0f;

	bool isFastpath = GetCVars()->e_WaterOcean == 2;
	bool bUsingMergedFog = false;

	{
		Vec3 camPos(passInfo.GetCamera().GetPosition());

		// Check if we outside water volume - we can enable fast path with merged fog version
		if (camPos.z - fWaterLevel >= p3DEngine->m_oceanWavesSize)
		{
			Vec3 cFinalFogColor = gEnv->p3DEngine->GetSunColor().CompMul(m_p3DEngine->m_oceanFogColor);
			Vec4 vFogParams = Vec4(cFinalFogColor, max(OCEAN_FOG_DENSITY_MINIMUM, m_p3DEngine->m_oceanFogDensity) * 1.44269502f);// log2(e) = 1.44269502

			m_fRECustomData[8] = vFogParams.x;
			m_fRECustomData[9] = vFogParams.y;
			m_fRECustomData[10] = vFogParams.z;
			m_fRECustomData[11] = vFogParams.w;
			if (isFastpath)
				bUsingMergedFog = true;
		}
	}

	{
		CMatInfo* pMatInfo = (CMatInfo*)(IMaterial*)m_pMaterial;
		float fInstanceDistance = GetTerrain()->GetDistanceToSectorWithWater();
		pMatInfo->PrecacheMaterial(fInstanceDistance, 0, false);
	}

	if (!GetCVars()->e_WaterOceanFFT || !m_bOceanFFT)
	{
		m_pOceanRE->m_oceanParam[fillThreadID].bWaterOceanFFT = false;
	}
	else
	{
		m_pOceanRE->m_oceanParam[fillThreadID].bWaterOceanFFT = m_bOceanFFT;
	}

	// Code Modification - Ocean Shore Waves: The Simulated mode needs the shoreline field around the
	// camera. Everything stays off (no field build, original shader permutation) unless the level asks
	// for it and e_WaterOceanShoreWaves allows it; the field is only refreshed from the main view.
	{
		CREWaterOcean::SWaterOceanParam& oceanParam = m_pOceanRE->m_oceanParam[fillThreadID];
		// Code Modification - Ocean Plunging Breaker Controls: Console overrides on top of the level values.
		const SOceanShoreWaveSettings shore = COceanShoreField::GetEffectiveSettings(p3DEngine->m_oceanShoreWaves);
		// End of Code Modification - Ocean Plunging Breaker Controls
		bool bShoreWaves = false;
		const int shoreWavesCVar = GetCVars()->e_WaterOceanShoreWaves;
		const bool bShoreWavesRequested = shoreWavesCVar == 2 || (shoreWavesCVar == 1 && shore.IsSimulated());
		if (bShoreWavesRequested && shore.height > 0.0f)
		{
			bShoreWaves = passInfo.IsGeneralPass()
			              ? m_shoreField.Update(passInfo.GetCamera().GetPosition(), fWaterLevel, shore)
			              : m_shoreField.GetTextureId() > 0;
		}
		else if (m_shoreField.GetTextureId() > 0)
		{
			m_shoreField.Release();
		}

		oceanParam.bShoreWaves = bShoreWaves;
		oceanParam.shoreFieldTextureId = bShoreWaves ? m_shoreField.GetTextureId() : 0;
		oceanParam.shoreFieldParams = bShoreWaves ? m_shoreField.GetFieldParams() : Vec4(ZERO);
		// Debug view 2 draws the field on the water surface; the shader reads it from the valid flag.
		if (bShoreWaves && GetCVars()->e_WaterOceanShoreFieldDebug == 2)
			oceanParam.shoreFieldParams.w = 2.0f;
		oceanParam.shoreWaveParams0 = Vec4(shore.height, shore.wavelength, shore.speed, shore.range);
		oceanParam.shoreWaveParams1 = Vec4(shore.breaking, shore.foam, shore.variation, shore.runup);
		// Code Modification - Ocean Breaking Curl Controls: The barrel shape now comes from the ocean material sliders
		// (Breaking curl, Curl lip size); the constant stays allocated but unused.
		oceanParam.shoreWaveParams2 = Vec4(ZERO);
		// End of Code Modification - Ocean Breaking Curl Controls
		// Code Modification - Ocean Plunging Breaker Controls: x = break distance (0 = from depth), y = break length,
		// z = lip throw, w = 1 + peel. All zero keeps the previous wave shape; w also selects the breaker permutation.
		if (bShoreWaves && COceanShoreField::IsBreakerActive(shore))
		{
			oceanParam.shoreWaveParams2 = Vec4(
				max(GetCVars()->e_WaterOceanShoreBreakerDistance, 0.0f),
				clamp_tpl(GetCVars()->e_WaterOceanShoreBreakerLength, 4.0f, 80.0f),
				clamp_tpl(GetCVars()->e_WaterOceanShoreBreakerLipThrow, 0.5f, 1.2f),
				1.0f + clamp_tpl(GetCVars()->e_WaterOceanShoreBreakerPeel, 0.0f, 1.0f));
		}
		// End of Code Modification - Ocean Plunging Breaker Controls
		// Code Modification - Ocean Shore Wave Time: A fixed time lets comparisons capture the same wave with different settings.
		const float fixedShoreTime = GetCVars()->e_WaterOceanShoreWavesFixedTime;
		oceanParam.shoreWaveParams3 = Vec4(fixedShoreTime >= 0.0f ? 1.0f : 0.0f, max(fixedShoreTime, 0.0f), 0.0f, 0.0f);
		// End of Code Modification - Ocean Shore Wave Time
		// Code Modification - Ocean Shore Wave Coverage: z = distance from the camera where the waves end, w = width of
		// their fade; 0 keeps the original shader path, where only the field window limits them.
		if (COceanShoreField::IsPatchCoverageEnabled())
		{
			oceanParam.shoreWaveParams3.z = COceanShoreField::GetCoverageRadius(); // Code Modification - Ocean Tessellation Radius
			oceanParam.shoreWaveParams3.w = COceanShoreField::kCoverageFadeWidth;
		}
		// End of Code Modification - Ocean Shore Wave Coverage
		// Code Modification - Ocean Shore Swash: Sheet running up the beach and wave sets; zero keeps the previous waves.
		oceanParam.shoreWaveParams4 = bShoreWaves ? Vec4(GetCVars()->e_WaterOceanShoreSwash > 0 ? 1.0f : 0.0f, GetCVars()->e_WaterOceanShoreWaveSets > 0 ? 1.0f : 0.0f, 0.0f, 0.0f) : Vec4(ZERO);
		// End of Code Modification - Ocean Shore Swash

		if (bShoreWaves && GetCVars()->e_WaterOceanShoreFieldDebug == 1 && passInfo.IsGeneralPass())
			m_shoreField.DebugDraw(fWaterLevel);
	}
	// End of Code Modification - Ocean Shore Waves

	// Code Modification - Ocean Local Simulation: The active WaterInteractionArea box with SimulateWater replaces the
	// ocean inside it with a shallow-water simulation. It needs no shoreline waves (the border then holds the calm
	// ocean) and costs nothing without such a box near the camera; it is drawn by the shoreline-wave permutation.
	{
		CREWaterOcean::SWaterOceanParam& oceanParam = m_pOceanRE->m_oceanParam[fillThreadID];
		// Same clock as the shoreline waves of the shader, so the swell fed through the border matches the one outside.
		const float fixedShoreTime = GetCVars()->e_WaterOceanShoreWavesFixedTime;
		const float shoreTime = fixedShoreTime >= 0.0f ? fixedShoreTime : gEnv->pTimer->GetFrameStartTime(ITimer::ETIMER_UI).GetSeconds();
		const COceanShoreField* pShoreField = (oceanParam.bShoreWaves && oceanParam.shoreFieldTextureId > 0) ? &m_shoreField : nullptr;
		// Code Modification - Ocean Plunging Breaker Controls: The simulated box follows the same overridden swell.
		const bool bLocalSim = m_localSim.Update(passInfo, fWaterLevel, COceanShoreField::GetEffectiveSettings(p3DEngine->m_oceanShoreWaves), pShoreField, shoreTime);
		// End of Code Modification - Ocean Plunging Breaker Controls
		// Code Modification - Ocean Local Simulation GPU: The GPU solver needs its inputs even while the box is not drawn.
		m_localSim.FillOceanParam(oceanParam);
		// End of Code Modification - Ocean Local Simulation GPU
		oceanParam.bShoreWaves = oceanParam.bShoreWaves || bLocalSim;
	}
	// End of Code Modification - Ocean Local Simulation

	// Code Modification - Ocean Clipmap Mesh: Layout of the ring mesh for Water.cfx, which snaps the rings to the
	// camera itself. x stays 0 here: Create() raises it only while submitting ring buffers (it selects their
	// topology) and the render element sets the shader flag from the buffers it actually holds.
	{
		CREWaterOcean::SWaterOceanParam& oceanParam = m_pOceanRE->m_oceanParam[fillThreadID];
		oceanParam.oceanMeshParams = Vec4(ZERO);
		oceanParam.oceanMeshParams1 = Vec4(ZERO);
		// Code Modification - Ocean Plunging Breaker Mesh: m_oceanRingParams is only set while the rings are built, which
		// includes the breaker mode; the breaker raises the near-shore tessellation.
		const bool bBreaker = oceanParam.shoreWaveParams2.w > 0.0f;
		if (m_oceanRingParams.x > 0.0f) // Ring parameters are only non-zero while ring buffers are built.
		{
			const float shoreTessellation = bBreaker
				? max(GetCVars()->e_WaterOceanMeshShoreTessellation, GetCVars()->e_WaterOceanShoreBreakerTessellation)
				: GetCVars()->e_WaterOceanMeshShoreTessellation;
			oceanParam.oceanMeshParams.y = clamp_tpl(shoreTessellation, 1.0f, 8.0f);
		// End of Code Modification - Ocean Plunging Breaker Mesh
			oceanParam.oceanMeshParams.z = m_oceanRingParams.x;
			oceanParam.oceanMeshParams.w = m_oceanRingParams.y;
			// A band width of 0 follows the wave range of the level, so the whole shoaling zone gets the detail.
			const float bandWidth = GetCVars()->e_WaterOceanMeshShoreBandWidth > 0.0f
			                        ? GetCVars()->e_WaterOceanMeshShoreBandWidth
			                        : p3DEngine->m_oceanShoreWaves.range;
			oceanParam.oceanMeshParams1 = Vec4(bandWidth, max(GetCVars()->e_WaterOceanMeshShoreBandFalloff, 1.0f), m_oceanRingParams.z, m_oceanRingParams.w);
		}
		// Code Modification - Ocean Tessellation Radius: On the screen grid w carries the grid half size; 0 keeps the
		// original constant in Water.cfx (GetGridVertexPos).
		else if (COceanShoreField::GetTessellationRadius() > COceanShoreField::kOriginalTessellationRadius)
		{
			oceanParam.oceanMeshParams.w = COceanShoreField::GetTessellationRadius();
		}
		// End of Code Modification - Ocean Tessellation Radius
	}
	// End of Code Modification - Ocean Clipmap Mesh

	pObject->m_pCurrMaterial = m_pMaterial;
	SShaderItem& shaderItem(m_pMaterial->GetShaderItem(0));
	m_pOceanRE->m_CustomData = &m_fRECustomData[0];
	passInfo.GetIRenderView()->AddRenderObject(m_pOceanRE, shaderItem, pObject, passInfo, EFSLIST_WATER, 0);

	if (GetCVars()->e_WaterOceanBottom)
		RenderBottomCap(passInfo);

	if (!bUsingMergedFog)
		RenderFog(passInfo);
}

void COcean::RenderBottomCap(const SRenderingPassInfo& passInfo)
{
	const CCamera& pCam = passInfo.GetCamera();
	Vec3 vCamPos = pCam.GetPosition();

	// Render ocean with screen space tessellation
	const int32 nScreenY = pCam.GetViewSurfaceX();
	const int32 nScreenX = pCam.GetViewSurfaceZ();
	if (!nScreenY || !nScreenX)
		return;

	// Calculate water geometry and update vertex buffers
	int32 nScrGridSize = 5;
	float fRcpScrGridSize = 1.0f / (float) nScrGridSize;

	if (!m_pBottomCapVerts.Count() || !m_pBottomCapIndices.Count() || nScrGridSize * nScrGridSize != m_pBottomCapVerts.Count())
	{

		m_pBottomCapVerts.Clear();
		m_pBottomCapIndices.Clear();

		SVF_P3F_C4B_T2F tmp;
		Vec3 vv;
		vv.z = 0;

		// Grid vertex generation
		for (int32 y(0); y < nScrGridSize; ++y)
		{
			vv.y = (float) y * fRcpScrGridSize + fRcpScrGridSize;
			for (int32 x(0); x < nScrGridSize; ++x)
			{
				vv.x = (float) x * fRcpScrGridSize + fRcpScrGridSize;
				tmp.xyz = vv;
				m_pBottomCapVerts.Add(tmp);
			}
		}

		// Normal approach
		int32 nIndex = 0;
		for (int32 y(0); y < nScrGridSize - 1; ++y)
		{
			for (int32 x(0); x < nScrGridSize; ++x, ++nIndex)
			{
				m_pBottomCapIndices.Add(nIndex);
				m_pBottomCapIndices.Add(nIndex + nScrGridSize);
			}

			if (nScrGridSize - 2 > y)
			{
				m_pBottomCapIndices.Add(nIndex + nScrGridSize - 1);
				m_pBottomCapIndices.Add(nIndex);
			}
		}

		m_pBottomCapRenderMesh = GetRenderer()->CreateRenderMeshInitialized(
		  m_pBottomCapVerts.GetElements(),
		  m_pBottomCapVerts.Count(),
		  EDefaultInputLayouts::P3F_C4B_T2F,
		  m_pBottomCapIndices.GetElements(),
		  m_pBottomCapIndices.Count(),
		  prtTriangleStrip,
		  "OceanBottomGrid", "OceanBottomGrid",
		  eRMT_Static);

		m_pBottomCapRenderMesh->SetChunk(m_pBottomCapMaterial, 0, m_pBottomCapVerts.Count(), 0, m_pBottomCapIndices.Count(), 1.0f);
	}

	CRenderObject* pObject = passInfo.GetIRenderView()->AllocateTemporaryRenderObject();
	if (!pObject)
		return;
	pObject->SetMatrix(Matrix34::CreateIdentity());
	pObject->m_pRenderNode = this;

	// make distance to water level near to zero
	m_pBottomCapRenderMesh->SetBBox(vCamPos, vCamPos);

	m_Camera = passInfo.GetCamera();
	pObject->m_fAlpha = 1.f;

	m_pBottomCapRenderMesh->AddRenderElements(m_pBottomCapMaterial, pObject, passInfo, EFSLIST_GENERAL, 0);
}

void COcean::RenderFog(const SRenderingPassInfo& passInfo)
{
	if (!GetCVars()->e_Fog || !GetCVars()->e_FogVolumes)
		return;

	C3DEngine* p3DEngine(Get3DEngine());

	const int fillThreadID = passInfo.ThreadID();

	CRenderObject* pROVol(passInfo.GetIRenderView()->AllocateTemporaryRenderObject());
	if (!pROVol)
		return;

	bool isFastpath = GetCVars()->e_WaterOcean == 2;
	bool isLowSpec(GetCVars()->e_ObjQuality == CONFIG_LOW_SPEC || isFastpath);
	if (pROVol && m_pWVRE[fillThreadID] && ((!isLowSpec && m_pFogIntoMat && m_pFogOutofMat) ||
	                                        (isLowSpec && m_pFogIntoMatLowSpec && m_pFogOutofMatLowSpec)))
	{
		Vec3 camPos(passInfo.GetCamera().GetPosition());
		float waterLevel(p3DEngine->GetWaterLevel());
		Vec3 planeOrigin(camPos.x, camPos.y, waterLevel);

		// fill water volume param structure
		m_wvParams[fillThreadID].m_center = planeOrigin;
		m_wvParams[fillThreadID].m_fogPlane.Set(Vec3(0, 0, 1), -waterLevel);

		float distCamToFogPlane(camPos.z + m_wvParams[fillThreadID].m_fogPlane.d);
		m_wvParams[fillThreadID].m_viewerCloseToWaterPlane = (distCamToFogPlane) < 0.5f;
		m_wvParams[fillThreadID].m_viewerInsideVolume = distCamToFogPlane < 0.00f;
		m_wvParams[fillThreadID].m_viewerCloseToWaterVolume = true;
		// Code Modification - Water Fog Shadows: The ocean has no entity Fog Shadowing, so the ocean material slider
		// drives the fog shadow strength on both the high and low spec paths. With r_OceanFogShadows 0 the ocean keeps
		// the original 0.5 default, so the stock low spec single tap is unchanged.
		static ICVar* const pOceanFogShadows = gEnv->pConsole->GetCVar("r_OceanFogShadows");
		const bool bOceanFogShadowMarch = pOceanFogShadows && pOceanFogShadows->GetIVal() > 0;
		m_wvParams[fillThreadID].m_fogShadowing = bOceanFogShadowMarch
			? clamp_tpl(GetOceanMaterialFloatParam(m_pMaterial, "OceanUnderwaterFogShadowing", 0.5f), 0.0f, 1.0f)
			: 0.5f;
		// End of Code Modification - Water Fog Shadows

		if (!isFastpath || (distCamToFogPlane < p3DEngine->m_oceanWavesSize))
		{
			if (isLowSpec)
			{
				m_wvParams[fillThreadID].m_fogColor = m_p3DEngine->m_oceanFogColor;
				m_wvParams[fillThreadID].m_fogDensity = m_p3DEngine->m_oceanFogDensity;

				m_wvoParams[fillThreadID].m_fogColor = Vec3(0, 0, 0);        // not needed for low spec
				m_wvoParams[fillThreadID].m_fogColorShallow = Vec3(0, 0, 0); // not needed for low spec
				m_wvoParams[fillThreadID].m_fogDensity = 0;                  // not needed for low spec

				m_pWVRE[fillThreadID]->m_pOceanParams = 0;
			}
			else
			{
				m_wvParams[fillThreadID].m_fogColor = Vec3(0, 0, 0); // not needed, we set ocean specific params below
				m_wvParams[fillThreadID].m_fogDensity = 0;           // not needed, we set ocean specific params below

				m_wvoParams[fillThreadID].m_fogColor = m_p3DEngine->m_oceanFogColor;
				m_wvoParams[fillThreadID].m_fogColorShallow = m_p3DEngine->m_oceanFogColorShallow;
				m_wvoParams[fillThreadID].m_fogDensity = max(OCEAN_FOG_DENSITY_MINIMUM, m_p3DEngine->m_oceanFogDensity);
				// Code Modification - Ocean Underwater Fog Darkness: Forward the ocean material
				// slider through the ocean-specific fog parameters, since the underwater pass is
				// rendered by WaterFogVolume.cfx instead of the surface shader.
				m_wvoParams[fillThreadID].m_underwaterFogDarkness =
					clamp_tpl(GetOceanMaterialFloatParam(m_pMaterial, "OceanUnderwaterFogDarkness", 0.0f), 0.0f, 1.0f);
				// End of Code Modification - Ocean Underwater Fog Darkness

				m_pWVRE[fillThreadID]->m_pOceanParams = &m_wvoParams[fillThreadID];
			}

			// tessellate plane
			float planeSize(2.0f * passInfo.GetCamera().GetFarPlane());
			size_t subDivSize(min(64, 1 + (int32) (planeSize / 512.0f)));
			if (isFastpath)
				subDivSize = 4;

			size_t numSubDivVerts((subDivSize + 1) * (subDivSize + 1));

			if (m_wvVertices[fillThreadID].size() != numSubDivVerts)
			{
				m_wvVertices[fillThreadID].resize(numSubDivVerts);
				m_wvParams[fillThreadID].m_pVertices = &m_wvVertices[fillThreadID][0];
				m_wvParams[fillThreadID].m_numVertices = m_wvVertices[fillThreadID].size();

				m_wvIndices[fillThreadID].resize(subDivSize * subDivSize * 6);
				m_wvParams[fillThreadID].m_pIndices = &m_wvIndices[fillThreadID][0];
				m_wvParams[fillThreadID].m_numIndices = m_wvIndices[fillThreadID].size();

				size_t ind(0);
				for (uint32 y(0); y < subDivSize; ++y)
				{
					for (uint32 x(0); x < subDivSize; ++x, ind += 6)
					{
						m_wvIndices[fillThreadID][ind + 0] = static_cast<uint16>((y) * (subDivSize + 1) + (x));
						m_wvIndices[fillThreadID][ind + 1] = static_cast<uint16>((y) * (subDivSize + 1) + (x + 1));
						m_wvIndices[fillThreadID][ind + 2] = static_cast<uint16>((y + 1) * (subDivSize + 1) + (x + 1));

						m_wvIndices[fillThreadID][ind + 3] = static_cast<uint16>((y) * (subDivSize + 1) + (x));
						m_wvIndices[fillThreadID][ind + 4] = static_cast<uint16>((y + 1) * (subDivSize + 1) + (x + 1));
						m_wvIndices[fillThreadID][ind + 5] = static_cast<uint16>((y + 1) * (subDivSize + 1) + (x));
					}
				}
			}
			{
				float xyDelta(2.0f * planeSize / (float) subDivSize);
				float zDelta(waterLevel - camPos.z);

				size_t ind(0);
				float yd(-planeSize);
				for (uint32 y(0); y <= subDivSize; ++y, yd += xyDelta)
				{
					float xd(-planeSize);
					for (uint32 x(0); x <= subDivSize; ++x, xd += xyDelta, ++ind)
					{
						m_wvVertices[fillThreadID][ind].xyz = Vec3(xd, yd, zDelta);
						m_wvVertices[fillThreadID][ind].st = Vec2(0, 0);
					}
				}
			}

			// fill in data for render object
			pROVol->SetMatrix(Matrix34::CreateIdentity());
			pROVol->m_fSort = 0;

			auto pMaterial =
			  m_wvParams[fillThreadID].m_viewerInsideVolume
			  ? (isLowSpec ? m_pFogOutofMatLowSpec.get() : m_pFogOutofMat.get())
			  : (isLowSpec ? m_pFogIntoMatLowSpec.get() : m_pFogIntoMat.get());

			pROVol->m_pCurrMaterial = pMaterial;

			// get shader item
			SShaderItem& shaderItem(pMaterial->GetShaderItem(0));

			// add to renderer
			passInfo.GetIRenderView()->AddRenderObject(m_pWVRE[fillThreadID], shaderItem, pROVol, passInfo, EFSLIST_WATER_VOLUMES, distCamToFogPlane < -0.1f);
		}
	}
}

bool COcean::IsVisible(const AABB& nodeBox, const float nodeDistance, const SRenderingPassInfo& passInfo) const
{
	if (abs(m_nLastVisibleFrameId - passInfo.GetFrameID()) <= 2)
		m_fLastVisibleFrameTime = 0.0f;

	m_fLastVisibleFrameTime += gEnv->pTimer->GetFrameTime();

	if (m_fLastVisibleFrameTime > 2.0f)                                 // at least 2 seconds
		return (abs(m_nLastVisibleFrameId - passInfo.GetFrameID()) < 64); // and at least 64 frames

	return true; // keep water visible for a couple frames - or at least 1 second - minimizes popping during fast camera movement
}

void COcean::SetTimer(ITimer* pTimer)
{
	assert(pTimer);
	m_pOceanTimer = pTimer;
}

float COcean::GetWave(const Vec3& pPos, int32 nFrameID)
{
	// todo: optimize...

	IRenderer* pRenderer(GetRenderer());
	if (!pRenderer)
		return 0.0f;

	EShaderQuality nShaderQuality = pRenderer->EF_GetShaderQuality(eST_Water);

	if (!m_pOceanTimer || nShaderQuality < eSQ_High)
		return 0.0f;

	// Return height - matching computation on GPU

	C3DEngine* p3DEngine(Get3DEngine());

	bool bOceanFFT = false;
	if (GetCVars()->e_WaterOceanFFT && nShaderQuality >= eSQ_High)
		bOceanFFT = true;

	if (bOceanFFT)
	{
		Vec4 pDispPos = Vec4(0, 0, 0, 0);

		if (m_pOceanRE)
		{
			// Get height from FFT grid

			Vec4* pGridFFT = m_pOceanRE->GetDisplaceGrid();
			if (!pGridFFT)
				return 0.0f;

			// match scales used in shader
			float fScaleX = pPos.x * 0.0125f * p3DEngine->m_oceanWavesAmount * 1.25f;
			float fScaleY = pPos.y * 0.0125f * p3DEngine->m_oceanWavesAmount * 1.25f;

			float fu = fScaleX * 64.0f;
			float fv = fScaleY * 64.0f;
			int32 u1 = ((int32)fu) & 63;
			int32 v1 = ((int32)fv) & 63;
			int32 u2 = (u1 + 1) & 63;
			int32 v2 = (v1 + 1) & 63;

			// Fractional parts
			float fracu = fu - floorf(fu);
			float fracv = fv - floorf(fv);

			// Get weights
			float w1 = (1 - fracu) * (1 - fracv);
			float w2 = fracu * (1 - fracv);
			float w3 = (1 - fracu) * fracv;
			float w4 = fracu * fracv;

			Vec4 h1 = pGridFFT[u1 + v1 * 64];
			Vec4 h2 = pGridFFT[u2 + v1 * 64];
			Vec4 h3 = pGridFFT[u1 + v2 * 64];
			Vec4 h4 = pGridFFT[u2 + v2 * 64];

			// scale and sum the four heights
			pDispPos = h1 * w1 + h2 * w2 + h3 * w3 + h4 * w4;
		}

		// match scales used in shader
		return pDispPos.z * 0.06f * p3DEngine->m_oceanWavesSize;
	}

	// constant to scale down values a bit
	const float fAnimAmplitudeScale = 1.0f / 5.0f;

	static int32 s_nFrameID = 0;
	static Vec3 vFlowDir = Vec3(0, 0, 0);
	static Vec4 vFrequencies = Vec4(0, 0, 0, 0);
	static Vec4 vPhases = Vec4(0, 0, 0, 0);
	static Vec4 vAmplitudes = Vec4(0, 0, 0, 0);

	// Update per-frame data
	if (s_nFrameID != nFrameID)
	{
		sincos_tpl(p3DEngine->m_oceanWindDirection, &vFlowDir.y, &vFlowDir.x);
		vFrequencies = Vec4(0.233f, 0.455f, 0.6135f, -0.1467f) * 5.0f;
		vPhases = Vec4(0.1f, 0.159f, 0.557f, 0.2199f) * p3DEngine->m_oceanWavesAmount;
		vAmplitudes = Vec4(1.0f, 0.5f, 0.25f, 0.5f) * p3DEngine->m_oceanWavesSize;

		s_nFrameID = nFrameID;
	}

	float fPhase = sqrt_tpl(pPos.x * pPos.x + pPos.y * pPos.y);
	Vec4 vCosPhase = vPhases * (fPhase + pPos.x);

	Vec4 vWaveFreq = vFrequencies * m_pOceanTimer->GetCurrTime();

	Vec4 vCosWave = Vec4(cos_tpl(vWaveFreq.x * vFlowDir.x + vCosPhase.x),
	                     cos_tpl(vWaveFreq.y * vFlowDir.x + vCosPhase.y),
	                     cos_tpl(vWaveFreq.z * vFlowDir.x + vCosPhase.z),
	                     cos_tpl(vWaveFreq.w * vFlowDir.x + vCosPhase.w));

	Vec4 vSinPhase = vPhases * (fPhase + pPos.y);
	Vec4 vSinWave = Vec4(sin_tpl(vWaveFreq.x * vFlowDir.y + vSinPhase.x),
	                     sin_tpl(vWaveFreq.y * vFlowDir.y + vSinPhase.y),
	                     sin_tpl(vWaveFreq.z * vFlowDir.y + vSinPhase.z),
	                     sin_tpl(vWaveFreq.w * vFlowDir.y + vSinPhase.w));

	return (vCosWave.Dot(vAmplitudes) + vSinWave.Dot(vAmplitudes)) * fAnimAmplitudeScale;
}

uint32 COcean::GetVisiblePixelsCount()
{
	return m_nVisiblePixelsCount;
}

void COcean::OffsetPosition(const Vec3& delta)
{
}

Vec3 COcean::GetPos(bool) const
{
	return Vec3(0, 0, 0);
}

IMaterial* COcean::GetMaterial(Vec3* pHitPos) const
{
	return m_pMaterial;
}
