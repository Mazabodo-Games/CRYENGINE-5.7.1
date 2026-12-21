// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Shared Collision Generators: See CollisionGen.h. Moved here from the Bridge Export Tool importer so
// the LOD Generator builds the same collision from the same code.
#include "StdAfx.h"
#include "CollisionGen.h"

#include <Cry3DEngine/I3DEngine.h>
#include <Cry3DEngine/IStatObj.h>
#include <Cry3DEngine/IIndexedMesh.h>
#include <CryPhysics/physinterface.h>
#include <CrySystem/IConsole.h>
#include <algorithm>
#include <chrono>
#include <map>
#include <set>
#include <tuple>

namespace CollisionGen
{
// The physical world and triangle limit of the running BuildCollisionGeometry call. Sandbox leaves them unset and uses
// gEnv; the Resource Compiler has no gEnv and passes its own (see SCollisionContext).
static thread_local IPhysicalWorld* t_pWorld = nullptr;
static thread_local int t_triangleLimit = 0;

static IPhysicalWorld* World()
{
	return t_pWorld ? t_pWorld : (gEnv ? gEnv->pPhysicalWorld : nullptr);
}
// Scans and sculpts have far more triangles than a physics mesh accepts (16 bit indices, and e_PhysProxyTriLimit at
// load), so they are simplified first instead of being cut off.
//! Vertex clustering: snaps every point to a grid of the given cell count along the longest side, merges each cell to the
//! mean of its points and drops triangles that collapse or repeat. Keeps the overall shape and closed surfaces closed.
void ClusterMesh(const std::vector<Vec3>& positions, const std::vector<int>& indices, int cells,
                 std::vector<Vec3>& outPositions, std::vector<int>& outIndices)
{
	AABB bounds(AABB::RESET);
	for (const Vec3& p : positions)
		bounds.Add(p);
	const float cell = max(max(bounds.GetSize().x, bounds.GetSize().y), max(bounds.GetSize().z, 1e-4f)) / cells;
	std::map<std::tuple<int, int, int>, int> cellIndex;
	std::vector<int> remap(positions.size());
	std::vector<Vec3> sums;
	std::vector<int> counts;
	for (size_t i = 0; i < positions.size(); ++i)
	{
		const Vec3 g = (positions[i] - bounds.min) / cell;
		auto inserted = cellIndex.emplace(std::make_tuple(int(g.x), int(g.y), int(g.z)), static_cast<int>(sums.size()));
		if (inserted.second)
		{
			sums.push_back(Vec3(ZERO));
			counts.push_back(0);
		}
		remap[i] = inserted.first->second;
		sums[remap[i]] += positions[i];
		++counts[remap[i]];
	}
	outPositions.resize(sums.size());
	for (size_t i = 0; i < sums.size(); ++i)
		outPositions[i] = sums[i] / float(counts[i]);
	std::set<std::tuple<int, int, int>> seen;
	outIndices.clear();
	for (size_t t = 0; t + 2 < indices.size(); t += 3)
	{
		const int a = remap[indices[t]], b = remap[indices[t + 1]], c = remap[indices[t + 2]];
		if (a == b || b == c || a == c)
			continue;
		int key[3] = { a, b, c };
		std::sort(key, key + 3);
		if (!seen.insert(std::make_tuple(key[0], key[1], key[2])).second)
			continue;
		outIndices.push_back(a);
		outIndices.push_back(b);
		outIndices.push_back(c);
	}
}

//! Makes a mesh fit a physics triangle budget: unchanged when it already fits, otherwise the finest clustering grid that
//! stays within the budget (binary search). Returns the 16 bit indices CreateMesh takes.
void FitMeshToBudget(const std::vector<Vec3>& positions, const std::vector<int>& indices, int maxTriangles,
                     std::vector<Vec3>& outPositions, std::vector<unsigned short>& outIndices)
{
	std::vector<Vec3> fitPositions = positions;
	std::vector<int> fitIndices = indices;
	if (int(indices.size() / 3) > maxTriangles || positions.size() >= 0xFFFF)
	{
		int low = 4, high = 2048;
		std::vector<Vec3> tryPositions;
		std::vector<int> tryIndices;
		ClusterMesh(positions, indices, low, fitPositions, fitIndices);
		while (low < high)
		{
			const int middle = (low + high + 1) / 2;
			ClusterMesh(positions, indices, middle, tryPositions, tryIndices);
			if (int(tryIndices.size() / 3) <= maxTriangles && tryPositions.size() < 0xFFFF)
			{
				low = middle;
				fitPositions.swap(tryPositions);
				fitIndices.swap(tryIndices);
			}
			else
				high = middle - 1;
		}
	}
	outPositions.swap(fitPositions);
	outIndices.assign(fitIndices.begin(), fitIndices.end());
}

//! Largest triangle count one collision mesh may have: what the engine keeps at load, and the physics index limit.
int CollisionTriangleBudget()
{
	if (t_triangleLimit > 0)
		return clamp_tpl(t_triangleLimit, 4, 32000);
	ICVar* pLimit = gEnv && gEnv->pConsole ? gEnv->pConsole->GetCVar("e_PhysProxyTriLimit") : nullptr;
	return clamp_tpl(pLimit ? pLimit->GetIVal() : 5000, 4, 32000);
}

//! Registers a generated geometry for a CGF part: solid, surface from sub-material 0.
phys_geometry* RegisterProxy(IGeometry* pGeometry)
{
	IGeomManager* pGeoman = World()->GetGeomManager();
	if (pGeometry->GetType() == GEOM_TRIMESH)
	{
		mesh_data* pData = static_cast<mesh_data*>(const_cast<void*>(static_cast<const void*>(pGeometry->GetData())));
		if (pData && pData->pMats)
			memset(pData->pMats, 0, pData->nTris);
	}
	phys_geometry* pPhys = pGeoman->RegisterGeometry(pGeometry, 0);
	pPhys->nMats = PHYS_GEOM_TYPE_DEFAULT;
	pGeometry->Release(); // RegisterGeometry holds its own reference.
	return pPhys;
}

//! Registers a triangle mesh proxy, simplified first when it is over the collision budget.
phys_geometry* RegisterMeshProxy(const std::vector<Vec3>& positions, const std::vector<int>& indices, std::vector<string>& warnings, const char* szWhat)
{
	std::vector<Vec3> fitPositions;
	std::vector<unsigned short> fitIndices;
	const int budget = CollisionTriangleBudget();
	FitMeshToBudget(positions, indices, budget, fitPositions, fitIndices);
	const int triangles = static_cast<int>(fitIndices.size() / 3);
	if (triangles <= 0)
		return nullptr;
	if (triangles * 3 != int(indices.size()))
		warnings.push_back(string().Format("%s simplified from %d to %d triangles to stay within e_PhysProxyTriLimit (%d), which the engine enforces at load.",
		                                   szWhat, int(indices.size() / 3), triangles, budget));
	std::vector<char> materials(triangles, 0);
	IGeometry* pMesh = World()->GetGeomManager()->CreateMesh(fitPositions.data(), fitIndices.data(), materials.data(), nullptr, triangles,
	                                                                      mesh_OBB | mesh_AABB | mesh_multicontact1 | mesh_full_serialization, 0.0f);
	return pMesh ? RegisterProxy(pMesh) : nullptr;
}

//! Convex hull of a point set as one mesh proxy. Large sets are thinned first (per grid cell, the point farthest from
//! the centre), because the hull builder fails on tens of thousands of points (measured: 6 triangles for 40k points).
phys_geometry* BuildHullProxy(const std::vector<Vec3>& positions)
{
	IPhysUtils* pUtils = World()->GetPhysUtils();
	const int budget = CollisionTriangleBudget();
	Vec3 centre(ZERO);
	AABB bounds(AABB::RESET);
	for (const Vec3& p : positions)
	{
		centre += p;
		bounds.Add(p);
	}
	centre /= float(max<size_t>(positions.size(), 1));
	const float longest = max(max(bounds.GetSize().x, bounds.GetSize().y), max(bounds.GetSize().z, 1e-4f));
	for (int cells = 64; cells >= 4; cells /= 2)
	{
		std::vector<Vec3> points;
		if (positions.size() <= 6000 && cells == 64)
			points = positions;
		else
		{
			std::map<std::tuple<int, int, int>, int> farthest;
			for (size_t i = 0; i < positions.size(); ++i)
			{
				const Vec3 g = (positions[i] - bounds.min) * (cells / longest);
				auto inserted = farthest.emplace(std::make_tuple(int(g.x), int(g.y), int(g.z)), int(i));
				if (!inserted.second && (positions[i] - centre).GetLengthSquared() > (positions[inserted.first->second] - centre).GetLengthSquared())
					inserted.first->second = int(i);
			}
			for (const auto& entry : farthest)
				points.push_back(positions[entry.second]);
		}
		index_t* pHull = nullptr;
		const int hullTriangles = pUtils->qhull(points.data(), static_cast<int>(points.size()), pHull);
		if (hullTriangles > 0 && pHull && (hullTriangles <= budget || cells <= 4))
		{
			std::vector<int> hullIndices(pHull, pHull + hullTriangles * 3);
			pUtils->DeletePointer(pHull);
			std::vector<string> ignored;
			return RegisterMeshProxy(points, hullIndices, ignored, "Hull");
		}
		if (pHull)
			pUtils->DeletePointer(pHull);
	}
	return nullptr;
}

// Voxel based generators. The physics system's own Proxify/Boxify leave most of a dense organic model uncovered
// (measured: 35-38% of the volume on a 80k triangle sculpt). Everything below works on a solid voxel grid of the part,
// so holes, tunnels and bowls are kept.
//! Fit parameters clamped from SCollisionParams.
struct SQuality
{
	int   voxelMeshTriangles; // Voxel + decimation: triangles of the final mesh
	float keepPercent;        // Voxel + decimation: when > 0, keep this share of the voxel mesh instead of a fixed count
	float coverage;           // Primitives: share of the model volume to cover before stopping
	float fill;               // Primitives: a box only grows over layers at least this full
	float minPiece;           // Primitives: smallest new volume a piece must add, as a share of the model
	bool  merge;              // Primitives: merge boxes whose common bounds stay nearly as full
	bool  roundShapes;        // Primitives: also try spheres and capsules
	float concavity;          // Convex pieces: split while a piece's hull is more than this share air
	float minHull;            // Convex pieces: never split off a piece smaller than this share of the model
	int   maxHulls;           // Convex pieces: most hulls per part
};

SQuality ToQuality(const SCollisionParams& params)
{
	SQuality q;
	q.voxelMeshTriangles = clamp_tpl(params.targetTriangles, 20, 32000);
	q.keepPercent = clamp_tpl(params.keepPercent, 0.0f, 100.0f);
	q.coverage = clamp_tpl(params.boxCoverage, 0.3f, 1.0f);
	q.fill = clamp_tpl(params.boxFill, 0.3f, 1.0f);
	q.minPiece = clamp_tpl(params.boxMinPiecePercent, 0.0f, 50.0f) * 0.01f;
	q.merge = params.boxMerge;
	q.roundShapes = params.boxRoundShapes;
	q.concavity = clamp_tpl(params.convexConcavity, 0.01f, 0.95f);
	q.minHull = clamp_tpl(params.convexMinHullPercent, 0.0f, 50.0f) * 0.01f;
	q.maxHulls = clamp_tpl(params.convexMaxHulls, 1, 128);
	return q;
}

struct SGrid
{
	Vec3               origin;
	float              cell = 1.0f;
	int                nx = 0, ny = 0, nz = 0;
	std::vector<uint8> filled;
	int  Index(int x, int y, int z) const { return (z * ny + y) * nx + x; }
	bool Filled(int x, int y, int z) const { return x >= 0 && y >= 0 && z >= 0 && x < nx && y < ny && z < nz && filled[Index(x, y, z)]; }
	Vec3 Corner(float x, float y, float z) const { return origin + Vec3(x, y, z) * cell; }
};

//! Solid voxels: a cell is solid when its centre is inside for at least two of the three axis directions (crossing
//! parity; the vote keeps open scans and small cracks from leaking). Cells the surface passes through are added only
//! where no inside cell touches them, so parts thinner than a cell are kept without growing the whole model by a shell.
void Voxelize(const std::vector<Vec3>& positions, const std::vector<int>& indices, int resolution, SGrid& grid)
{
	AABB bounds(AABB::RESET);
	for (const Vec3& p : positions)
		bounds.Add(p);
	const Vec3 size = bounds.GetSize();
	grid.cell = max(max(size.x, size.y), max(size.z, 1e-3f)) / resolution;
	grid.origin = bounds.min - Vec3(grid.cell);
	grid.nx = int(size.x / grid.cell) + 3;
	grid.ny = int(size.y / grid.cell) + 3;
	grid.nz = int(size.z / grid.cell) + 3;
	const int dims[3] = { grid.nx, grid.ny, grid.nz };
	std::vector<uint8> votes(size_t(grid.nx) * grid.ny * grid.nz, 0);
	const int triangles = int(indices.size() / 3);
	std::vector<float> crossings;
	for (int a = 0; a < 3; ++a)
	{
		const int b = (a + 1) % 3, c = (a + 2) % 3;
		// Bucket triangles by the rows (along b) they span, so each line only tests nearby triangles.
		std::vector<std::vector<int>> rows(dims[b]);
		for (int t = 0; t < triangles; ++t)
		{
			float lo = FLT_MAX, hi = -FLT_MAX;
			for (int k = 0; k < 3; ++k)
			{
				const float v = (positions[indices[t * 3 + k]][b] - grid.origin[b]) / grid.cell - 0.5f;
				lo = min(lo, v);
				hi = max(hi, v);
			}
			for (int r = max(0, int(ceil_tpl(lo))); r <= min(dims[b] - 1, int(floor_tpl(hi))); ++r)
				rows[r].push_back(t);
		}
		for (int ib = 0; ib < dims[b]; ++ib)
		{
			const float pb = grid.origin[b] + (ib + 0.5f) * grid.cell;
			for (int ic = 0; ic < dims[c]; ++ic)
			{
				const float pc = grid.origin[c] + (ic + 0.5f) * grid.cell;
				crossings.clear();
				for (int t : rows[ib])
				{
					const Vec3& p0 = positions[indices[t * 3]];
					const Vec3& p1 = positions[indices[t * 3 + 1]];
					const Vec3& p2 = positions[indices[t * 3 + 2]];
					const float d = (p1[b] - p0[b]) * (p2[c] - p0[c]) - (p2[b] - p0[b]) * (p1[c] - p0[c]);
					if (fabs_tpl(d) < 1e-14f)
						continue;
					const float u = ((pb - p0[b]) * (p2[c] - p0[c]) - (p2[b] - p0[b]) * (pc - p0[c])) / d;
					const float v = ((p1[b] - p0[b]) * (pc - p0[c]) - (pb - p0[b]) * (p1[c] - p0[c])) / d;
					if (u < 0.0f || v < 0.0f || u + v > 1.0f)
						continue;
					crossings.push_back(p0[a] + u * (p1[a] - p0[a]) + v * (p2[a] - p0[a]));
				}
				std::sort(crossings.begin(), crossings.end());
				size_t crossed = 0;
				int cellIndex[3];
				cellIndex[b] = ib;
				cellIndex[c] = ic;
				for (int ia = 0; ia < dims[a]; ++ia)
				{
					const float pa = grid.origin[a] + (ia + 0.5f) * grid.cell;
					while (crossed < crossings.size() && crossings[crossed] < pa)
						++crossed;
					if (crossed & 1)
					{
						cellIndex[a] = ia;
						++votes[grid.Index(cellIndex[0], cellIndex[1], cellIndex[2])];
					}
				}
			}
		}
	}
	grid.filled.assign(votes.size(), 0);
	for (size_t i = 0; i < votes.size(); ++i)
		grid.filled[i] = votes[i] >= 2;
	// Surface cells, sampled at half a cell, so parts thinner than a cell are kept.
	const std::vector<uint8> inside(grid.filled);
	auto touchesInside = [&](int x, int y, int z)
	{
		for (int axis = 0; axis < 3; ++axis)
			for (int sign = -1; sign <= 1; sign += 2)
			{
				const int xx = x + (axis == 0) * sign, yy = y + (axis == 1) * sign, zz = z + (axis == 2) * sign;
				if (xx >= 0 && yy >= 0 && zz >= 0 && xx < grid.nx && yy < grid.ny && zz < grid.nz && inside[grid.Index(xx, yy, zz)])
					return true;
			}
		return inside[grid.Index(x, y, z)] != 0;
	};
	for (int t = 0; t < triangles; ++t)
	{
		const Vec3& p0 = positions[indices[t * 3]];
		const Vec3& p1 = positions[indices[t * 3 + 1]];
		const Vec3& p2 = positions[indices[t * 3 + 2]];
		const float longest = max(max((p1 - p0).GetLength(), (p2 - p0).GetLength()), (p2 - p1).GetLength());
		const int steps = clamp_tpl(int(longest / (grid.cell * 0.5f)) + 1, 1, 256);
		for (int i = 0; i <= steps; ++i)
		{
			for (int j = 0; i + j <= steps; ++j)
			{
				const Vec3 p = p0 + (p1 - p0) * (float(i) / steps) + (p2 - p0) * (float(j) / steps);
				const Vec3 g = (p - grid.origin) / grid.cell;
				const int x = clamp_tpl(int(g.x), 0, grid.nx - 1), y = clamp_tpl(int(g.y), 0, grid.ny - 1), z = clamp_tpl(int(g.z), 0, grid.nz - 1);
				if (!touchesInside(x, y, z))
					grid.filled[grid.Index(x, y, z)] = 1;
			}
		}
	}
}

//! Summed volume table: solid cell count of any cell box in constant time.
struct SVolumeTable
{
	int nx, ny, nz;
	std::vector<int> sums;
	explicit SVolumeTable(const SGrid& grid) : nx(grid.nx + 1), ny(grid.ny + 1), nz(grid.nz + 1), sums(size_t(nx) * ny * nz, 0)
	{
		for (int z = 1; z < nz; ++z)
			for (int y = 1; y < ny; ++y)
				for (int x = 1; x < nx; ++x)
					sums[At(x, y, z)] = grid.filled[grid.Index(x - 1, y - 1, z - 1)]
					                    + sums[At(x - 1, y, z)] + sums[At(x, y - 1, z)] + sums[At(x, y, z - 1)]
					                    - sums[At(x - 1, y - 1, z)] - sums[At(x - 1, y, z - 1)] - sums[At(x, y - 1, z - 1)]
					                    + sums[At(x - 1, y - 1, z - 1)];
	}
	size_t At(int x, int y, int z) const { return (size_t(z) * ny + y) * nx + x; }
	//! Solid cells in [x0,x1) x [y0,y1) x [z0,z1).
	int Count(int x0, int y0, int z0, int x1, int y1, int z1) const
	{
		return sums[At(x1, y1, z1)] - sums[At(x0, y1, z1)] - sums[At(x1, y0, z1)] - sums[At(x1, y1, z0)]
		       + sums[At(x0, y0, z1)] + sums[At(x0, y1, z0)] + sums[At(x1, y0, z0)] - sums[At(x0, y0, z0)];
	}
};

//! Distance from every solid cell to the nearest empty cell, in cells (two pass chamfer).
std::vector<float> DistanceToSurface(const SGrid& grid)
{
	std::vector<float> d(grid.filled.size());
	for (size_t i = 0; i < d.size(); ++i)
		d[i] = grid.filled[i] ? 1e9f : 0.0f;
	auto relax = [&](int x, int y, int z, int sign)
	{
		float& value = d[grid.Index(x, y, z)];
		if (value == 0.0f)
			return;
		for (int dz = -1; dz <= 1; ++dz)
			for (int dy = -1; dy <= 1; ++dy)
				for (int dx = -1; dx <= 1; ++dx)
				{
					// Forward pass looks at already visited neighbours (before this cell), backward pass at those after it.
					const int order = dz * 9 + dy * 3 + dx;
					if (order * sign >= 0)
						continue;
					const int xx = x + dx, yy = y + dy, zz = z + dz;
					const float step = sqrt_tpl(float(dx * dx + dy * dy + dz * dz));
					const float neighbour = (xx < 0 || yy < 0 || zz < 0 || xx >= grid.nx || yy >= grid.ny || zz >= grid.nz) ? 0.0f : d[grid.Index(xx, yy, zz)];
					value = min(value, neighbour + step);
				}
	};
	for (int z = 0; z < grid.nz; ++z)
		for (int y = 0; y < grid.ny; ++y)
			for (int x = 0; x < grid.nx; ++x)
				relax(x, y, z, 1);
	for (int z = grid.nz - 1; z >= 0; --z)
		for (int y = grid.ny - 1; y >= 0; --y)
			for (int x = grid.nx - 1; x >= 0; --x)
				relax(x, y, z, -1);
	return d;
}

//! Voxel + decimation: the outer faces of the solid voxels as one closed mesh, smoothed so the stair steps follow the
//! model again (Taubin smoothing does not shrink it), then simplified to the quality's triangle count.
bool BuildVoxelMesh(const SGrid& grid, int targetTriangles, float keepPercent, std::vector<Vec3>& positions, std::vector<int>& indices)
{
	std::map<std::tuple<int, int, int>, int> corners;
	auto corner = [&](int x, int y, int z)
	{
		auto inserted = corners.emplace(std::make_tuple(x, y, z), int(positions.size()));
		if (inserted.second)
			positions.push_back(grid.Corner(float(x), float(y), float(z)));
		return inserted.first->second;
	};
	auto quad = [&](int a, int b, int c, int d)
	{
		const int q[6] = { a, b, c, a, c, d };
		indices.insert(indices.end(), q, q + 6);
	};
	for (int z = 0; z < grid.nz; ++z)
		for (int y = 0; y < grid.ny; ++y)
			for (int x = 0; x < grid.nx; ++x)
			{
				if (!grid.Filled(x, y, z))
					continue;
				// Corner order gives outward facing triangles.
				if (!grid.Filled(x + 1, y, z)) quad(corner(x + 1, y, z), corner(x + 1, y + 1, z), corner(x + 1, y + 1, z + 1), corner(x + 1, y, z + 1));
				if (!grid.Filled(x - 1, y, z)) quad(corner(x, y, z), corner(x, y, z + 1), corner(x, y + 1, z + 1), corner(x, y + 1, z));
				if (!grid.Filled(x, y + 1, z)) quad(corner(x, y + 1, z), corner(x, y + 1, z + 1), corner(x + 1, y + 1, z + 1), corner(x + 1, y + 1, z));
				if (!grid.Filled(x, y - 1, z)) quad(corner(x, y, z), corner(x + 1, y, z), corner(x + 1, y, z + 1), corner(x, y, z + 1));
				if (!grid.Filled(x, y, z + 1)) quad(corner(x, y, z + 1), corner(x + 1, y, z + 1), corner(x + 1, y + 1, z + 1), corner(x, y + 1, z + 1));
				if (!grid.Filled(x, y, z - 1)) quad(corner(x, y, z), corner(x, y + 1, z), corner(x + 1, y + 1, z), corner(x + 1, y, z));
			}
	if (indices.empty())
		return false;
	std::vector<std::set<int>> neighbours(positions.size());
	for (size_t t = 0; t + 2 < indices.size(); t += 3)
		for (int k = 0; k < 3; ++k)
		{
			neighbours[indices[t + k]].insert(indices[t + (k + 1) % 3]);
			neighbours[indices[t + (k + 1) % 3]].insert(indices[t + k]);
		}
	std::vector<Vec3> moved(positions.size());
	for (int iteration = 0; iteration < 12; ++iteration)
	{
		const float factor = (iteration & 1) ? -0.53f : 0.5f;
		for (size_t v = 0; v < positions.size(); ++v)
		{
			Vec3 average(ZERO);
			for (int n : neighbours[v])
				average += positions[n];
			moved[v] = neighbours[v].empty() ? positions[v] : positions[v] + (average / float(neighbours[v].size()) - positions[v]) * factor;
		}
		positions.swap(moved);
	}
	if (keepPercent > 0.0f)
		targetTriangles = min(targetTriangles, max(20, int(indices.size() / 3 * keepPercent * 0.01f)));
	if (int(indices.size() / 3) > targetTriangles)
	{
		std::vector<Vec3> fitPositions;
		std::vector<unsigned short> fitIndices;
		FitMeshToBudget(positions, indices, targetTriangles, fitPositions, fitIndices);
		positions.swap(fitPositions);
		indices.assign(fitIndices.begin(), fitIndices.end());
	}
	return !indices.empty();
}

struct SPrimitive
{
	// Every field starts at zero: a sphere leaves axis and halfHeight unset, and Bounds() reads them (it used to read
	// stack garbage, which made sphere bounds and so the chosen shapes change between builds).
	int   type = 0;                         // primitives::box / sphere / capsule ::type
	int   box[6] = {};                      // box: cell range [x0,y0,z0) .. [x1,y1,z1)
	Vec3  center = Vec3(0.0f), axis = Vec3(0.0f); // sphere and capsule, in cells
	float radius = 0.0f, halfHeight = 0.0f; // in cells
	bool Inside(const Vec3& p) const
	{
		if (type == primitives::box::type)
			return p.x >= box[0] && p.y >= box[1] && p.z >= box[2] && p.x <= box[3] && p.y <= box[4] && p.z <= box[5];
		if (type == primitives::sphere::type)
			return (p - center).GetLengthSquared() <= radius * radius;
		const float along = clamp_tpl((p - center).Dot(axis), -halfHeight, halfHeight);
		return (p - (center + axis * along)).GetLengthSquared() <= radius * radius;
	}
	void Bounds(const SGrid& grid, int b[6]) const
	{
		if (type == primitives::box::type)
		{
			memcpy(b, box, sizeof(box));
			return;
		}
		const Vec3 reach = Vec3(radius) + Vec3(fabs_tpl(axis.x), fabs_tpl(axis.y), fabs_tpl(axis.z)) * halfHeight;
		const Vec3 lo = center - reach, hi = center + reach;
		b[0] = max(0, int(lo.x)); b[1] = max(0, int(lo.y)); b[2] = max(0, int(lo.z));
		b[3] = min(grid.nx, int(hi.x) + 1); b[4] = min(grid.ny, int(hi.y) + 1); b[5] = min(grid.nz, int(hi.z) + 1);
	}
};

//! Primitives: boxes, spheres and capsules placed greedily from the thickest uncovered region outwards. Each step grows
//! a box from that seed, also tries the sphere and capsule that fit the same region, and keeps whichever covers the
//! most new solid volume for the least air. Boxes that can merge without adding much air are merged at the end.
std::vector<SPrimitive> FitPrimitives(const SGrid& grid, const SQuality& quality, int maxPieces, float& coverage)
{
	const SVolumeTable table(grid);
	const std::vector<float> depth = DistanceToSurface(grid);
	const int solid = table.Count(0, 0, 0, grid.nx, grid.ny, grid.nz);
	std::vector<uint8> covered(grid.filled.size(), 0);
	std::vector<uint8> tried(grid.filled.size(), 0);
	std::vector<SPrimitive> pieces;
	int coveredCount = 0;
	const int minGain = max(1, int(solid * quality.minPiece));
	while (int(pieces.size()) < maxPieces && coveredCount < quality.coverage * solid)
	{
		int seed = -1;
		for (size_t i = 0; i < grid.filled.size(); ++i)
		{
			if (grid.filled[i] && !covered[i] && !tried[i] && (seed < 0 || depth[i] > depth[seed]))
				seed = int(i);
		}
		if (seed < 0)
			break;
		const int sx = seed % grid.nx, sy = (seed / grid.nx) % grid.ny, sz = seed / (grid.nx * grid.ny);
		int b[6] = { sx, sy, sz, sx + 1, sy + 1, sz + 1 };
		for (bool grew = true; grew; )
		{
			grew = false;
			for (int face = 0; face < 6; ++face)
			{
				const int axis = face % 3;
				const bool upper = face >= 3;
				const int limit = axis == 0 ? grid.nx : axis == 1 ? grid.ny : grid.nz;
				int layer[6];
				memcpy(layer, b, sizeof(layer));
				if (upper)
				{
					if (b[axis + 3] >= limit) continue;
					layer[axis] = b[axis + 3];
					layer[axis + 3] = b[axis + 3] + 1;
				}
				else
				{
					if (b[axis] <= 0) continue;
					layer[axis] = b[axis] - 1;
					layer[axis + 3] = b[axis];
				}
				const int volume = (layer[3] - layer[0]) * (layer[4] - layer[1]) * (layer[5] - layer[2]);
				if (table.Count(layer[0], layer[1], layer[2], layer[3], layer[4], layer[5]) >= quality.fill * volume)
				{
					if (upper) ++b[axis + 3]; else --b[axis];
					grew = true;
				}
			}
		}
		SPrimitive candidates[3];
		candidates[0].type = primitives::box::type;
		memcpy(candidates[0].box, b, sizeof(b));
		const Vec3 seedCentre(sx + 0.5f, sy + 0.5f, sz + 0.5f);
		candidates[1].type = primitives::sphere::type;
		candidates[1].center = seedCentre;
		candidates[1].radius = max(depth[seed], 0.5f) + 0.5f;
		const Vec3 extent(float(b[3] - b[0]), float(b[4] - b[1]), float(b[5] - b[2]));
		const int longAxis = extent.x >= extent.y && extent.x >= extent.z ? 0 : extent.y >= extent.z ? 1 : 2;
		candidates[2].type = primitives::capsule::type;
		candidates[2].center = Vec3((b[0] + b[3]) * 0.5f, (b[1] + b[4]) * 0.5f, (b[2] + b[5]) * 0.5f);
		candidates[2].axis = Vec3(longAxis == 0, longAxis == 1, longAxis == 2);
		candidates[2].radius = 0.5f * min(extent[(longAxis + 1) % 3], extent[(longAxis + 2) % 3]);
		candidates[2].halfHeight = max(0.0f, extent[longAxis] * 0.5f - candidates[2].radius);
		int best = -1;
		float bestScore = 0.0f;
		int bestGain = 0;
		for (int c = 0; c < 3; ++c)
		{
			if (c > 0 && !quality.roundShapes)
				continue;
			if (c == 2 && (candidates[2].halfHeight < candidates[2].radius * 0.5f || candidates[2].radius < 1.0f))
				continue; // not elongated: the box or sphere already describes it
			int bounds[6];
			candidates[c].Bounds(grid, bounds);
			int gain = 0, air = 0;
			for (int z = bounds[2]; z < bounds[5]; ++z)
				for (int y = bounds[1]; y < bounds[4]; ++y)
					for (int x = bounds[0]; x < bounds[3]; ++x)
					{
						if (!candidates[c].Inside(Vec3(x + 0.5f, y + 0.5f, z + 0.5f)))
							continue;
						const int i = grid.Index(x, y, z);
						if (!grid.filled[i])
							++air;
						else if (!covered[i])
							++gain;
					}
			const float score = gain - 1.5f * air;
			if (gain >= minGain && (best < 0 || score > bestScore))
			{
				best = c;
				bestScore = score;
				bestGain = gain;
			}
		}
		if (best < 0)
		{
			tried[seed] = 1;
			continue;
		}
		int bounds[6];
		candidates[best].Bounds(grid, bounds);
		for (int z = bounds[2]; z < bounds[5]; ++z)
			for (int y = bounds[1]; y < bounds[4]; ++y)
				for (int x = bounds[0]; x < bounds[3]; ++x)
				{
					const int i = grid.Index(x, y, z);
					if (grid.filled[i] && !covered[i] && candidates[best].Inside(Vec3(x + 0.5f, y + 0.5f, z + 0.5f)))
					{
						covered[i] = 1;
						++coveredCount;
					}
				}
		pieces.push_back(candidates[best]);
	}
	// Merge boxes whose common bounds are still mostly solid: fewer pieces for nearly the same fit.
	for (bool merged = quality.merge; merged; )
	{
		merged = false;
		for (size_t i = 0; i < pieces.size() && !merged; ++i)
			for (size_t j = i + 1; j < pieces.size() && !merged; ++j)
			{
				if (pieces[i].type != primitives::box::type || pieces[j].type != primitives::box::type)
					continue;
				int u[6];
				for (int k = 0; k < 3; ++k)
				{
					u[k] = min(pieces[i].box[k], pieces[j].box[k]);
					u[k + 3] = max(pieces[i].box[k + 3], pieces[j].box[k + 3]);
				}
				const int volume = (u[3] - u[0]) * (u[4] - u[1]) * (u[5] - u[2]);
				if (table.Count(u[0], u[1], u[2], u[3], u[4], u[5]) >= quality.fill * volume)
				{
					memcpy(pieces[i].box, u, sizeof(u));
					pieces.erase(pieces.begin() + j);
					merged = true;
				}
			}
	}
	coverage = solid ? float(coveredCount) / solid : 0.0f;
	return pieces;
}

//! Points whose convex hull wraps the solid cells of a grid region: per line along X only the outer faces of the first and
//! last solid cell matter (every cell between lies inside their hull). Corners get a tiny fixed offset because the hull
//! builder is unreliable on large sets of exactly coplanar points.
void RegionHullPoints(const SGrid& grid, const int r[6], std::vector<Vec3>& points, int& solid)
{
	points.clear();
	solid = 0;
	std::set<std::tuple<int, int, int>> seen;
	auto add = [&](int cx, int cy, int cz)
	{
		if (!seen.insert(std::make_tuple(cx, cy, cz)).second)
			return;
		const uint32 hash = uint32(cx * 73856093) ^ uint32(cy * 19349663) ^ uint32(cz * 83492791);
		const Vec3 jitter(float(hash % 97), float((hash / 97) % 89), float((hash / 8633) % 83));
		points.push_back(grid.Corner(float(cx), float(cy), float(cz)) + jitter * (grid.cell * 1e-5f));
	};
	for (int z = r[2]; z < r[5]; ++z)
		for (int y = r[1]; y < r[4]; ++y)
		{
			int first = -1, last = -1;
			for (int x = r[0]; x < r[3]; ++x)
			{
				if (!grid.Filled(x, y, z))
					continue;
				++solid;
				if (first < 0)
					first = x;
				last = x;
			}
			if (first < 0)
				continue;
			for (int k = 0; k < 4; ++k)
			{
				add(first, y + (k & 1), z + (k >> 1));
				add(last + 1, y + (k & 1), z + (k >> 1));
			}
		}
}

//! Volume of the convex hull of a point set, or 0 when it is flat.
float HullVolume(const std::vector<Vec3>& points)
{
	if (points.size() < 4)
		return 0.0f;
	std::vector<Vec3> copy(points);
	index_t* pHull = nullptr;
	const int triangles = World()->GetPhysUtils()->qhull(copy.data(), int(copy.size()), pHull);
	float volume = 0.0f;
	for (int t = 0; t < triangles && pHull; ++t)
		volume += copy[pHull[t * 3]].Dot(copy[pHull[t * 3 + 1]].Cross(copy[pHull[t * 3 + 2]])) / 6.0f;
	if (pHull)
		World()->GetPhysUtils()->DeletePointer(pHull);
	return fabs_tpl(volume);
}

//! Convex pieces: the part's convex hull, split along grid planes while a piece's hull holds too much air (a bowl, a
//! tunnel, the gap between two arms), always splitting the piece that wastes the most volume first.
std::vector<std::vector<Vec3>> FitConvexPieces(const SGrid& grid, const SQuality& quality, int maxPieces)
{
	struct SRegion { int r[6]; float hull; int solid; };
	const float cellVolume = grid.cell * grid.cell * grid.cell;
	auto describe = [&](const int r[6], SRegion& region)
	{
		memcpy(region.r, r, sizeof(region.r));
		std::vector<Vec3> points;
		RegionHullPoints(grid, r, points, region.solid);
		region.hull = HullVolume(points);
	};
	auto waste = [&](const SRegion& region) { return region.hull - region.solid * cellVolume; };
	std::vector<SRegion> regions(1);
	const int all[6] = { 0, 0, 0, grid.nx, grid.ny, grid.nz };
	describe(all, regions[0]);
	const int totalSolid = regions[0].solid;
	while (int(regions.size()) < maxPieces)
	{
		int worst = -1;
		for (size_t i = 0; i < regions.size(); ++i)
		{
			const SRegion& region = regions[i];
			if (region.hull > 0.0f && waste(region) > quality.concavity * region.hull && (worst < 0 || waste(region) > waste(regions[worst])))
				worst = int(i);
		}
		if (worst < 0)
			break;
		const SRegion parent = regions[worst];
		SRegion bestA, bestB;
		float bestHull = FLT_MAX;
		for (int axis = 0; axis < 3; ++axis)
		{
			const int lo = parent.r[axis], hi = parent.r[axis + 3];
			if (hi - lo < 2)
				continue;
			for (int k = 1; k <= 3; ++k)
			{
				const int cut = lo + (hi - lo) * k / 4;
				if (cut <= lo || cut >= hi)
					continue;
				int ra[6], rb[6];
				memcpy(ra, parent.r, sizeof(ra));
				memcpy(rb, parent.r, sizeof(rb));
				ra[axis + 3] = cut;
				rb[axis] = cut;
				SRegion a, b;
				describe(ra, a);
				describe(rb, b);
				if (a.solid == 0 || b.solid == 0 || a.solid < quality.minHull * totalSolid || b.solid < quality.minHull * totalSolid)
					continue;
				if (a.hull + b.hull < bestHull)
				{
					bestHull = a.hull + b.hull;
					bestA = a;
					bestB = b;
				}
			}
		}
		if (bestHull == FLT_MAX || bestHull >= parent.hull * 0.98f)
		{
			regions[worst].hull = -regions[worst].hull; // cannot improve: mark settled (negative hull is skipped)
			continue;
		}
		regions[worst] = bestA;
		regions.push_back(bestB);
	}
	std::vector<std::vector<Vec3>> result;
	for (const SRegion& region : regions)
	{
		std::vector<Vec3> points;
		int solid = 0;
		RegionHullPoints(grid, region.r, points, solid);
		if (points.size() >= 4)
			result.push_back(points);
	}
	return result;
}

//! Collision proxy for one fitted primitive (grid cells to part space).
phys_geometry* RegisterPrimitive(const SGrid& grid, const SPrimitive& piece)
{
	IGeomManager* pGeoman = World()->GetGeomManager();
	IGeometry* pGeometry = nullptr;
	if (piece.type == primitives::box::type)
	{
		primitives::box box;
		box.Basis.SetIdentity();
		box.bOriented = 0;
		const Vec3 lo = grid.Corner(float(piece.box[0]), float(piece.box[1]), float(piece.box[2]));
		const Vec3 hi = grid.Corner(float(piece.box[3]), float(piece.box[4]), float(piece.box[5]));
		box.center = (lo + hi) * 0.5f;
		box.size = (hi - lo) * 0.5f;
		pGeometry = pGeoman->CreatePrimitive(primitives::box::type, &box);
	}
	else if (piece.type == primitives::sphere::type)
	{
		primitives::sphere sphere;
		sphere.center = grid.Corner(piece.center.x, piece.center.y, piece.center.z);
		sphere.r = piece.radius * grid.cell;
		pGeometry = pGeoman->CreatePrimitive(primitives::sphere::type, &sphere);
	}
	else
	{
		primitives::capsule capsule;
		capsule.center = grid.Corner(piece.center.x, piece.center.y, piece.center.z);
		capsule.axis = piece.axis;
		capsule.r = piece.radius * grid.cell;
		capsule.hh = piece.halfHeight * grid.cell;
		pGeometry = pGeoman->CreatePrimitive(primitives::capsule::type, &capsule);
	}
	return pGeometry ? RegisterProxy(pGeometry) : nullptr;
}
ECollisionMode ParseCollisionMode(const char* szMode)
{
	const string mode = szMode ? szMode : "";
	if (mode == "none")
		return ECollisionMode::None;
	if (mode == "voxel")
		return ECollisionMode::Voxel;
	if (mode == "boxes")
		return ECollisionMode::Boxes;
	if (mode == "convex")
		return ECollisionMode::Convex;
	if (mode == "bounding_box")
		return ECollisionMode::BoundingBox;
	return ECollisionMode::RenderMesh;
}

SCollisionParams SCollisionParams::Preset(const char* szQuality)
{
	// Same values as QUALITY_PRESETS in the DCC tools (bridge_export_core/organize.py).
	const string quality = szQuality ? szQuality : "";
	SCollisionParams p;
	if (quality == "low")
	{
		p.resolution = 30; p.targetTriangles = 400; p.boxFill = 0.80f; p.boxCoverage = 0.85f; p.boxMinPiecePercent = 1.0f;
		p.maxPieces = 16; p.convexMaxHulls = 8; p.convexConcavity = 0.30f; p.convexMinHullPercent = 2.0f;
	}
	else if (quality == "high")
	{
		p.resolution = 80; p.targetTriangles = 3000; p.boxFill = 0.94f; p.boxCoverage = 0.96f; p.boxMinPiecePercent = 0.1f;
		p.maxPieces = 64; p.convexMaxHulls = 64; p.convexConcavity = 0.08f; p.convexMinHullPercent = 0.2f;
	}
	return p;
}

std::vector<phys_geometry*> BuildCollisionGeometry(const std::vector<Vec3>& positions, const std::vector<int>& indices,
                                                   const SCollisionParams& params, SCollisionReport& report,
                                                   const SCollisionContext& context)
{
	// Scoped: the next call (or the Sandbox path, which passes no context) goes back to gEnv.
	struct SScope
	{
		SScope(const SCollisionContext& c) { t_pWorld = c.pWorld; t_triangleLimit = c.triangleLimit; }
		~SScope() { t_pWorld = nullptr; t_triangleLimit = 0; }
	} scope(context);
	return BuildCollisionGeometry(positions, indices, params, report);
}

std::vector<phys_geometry*> BuildCollisionGeometry(const std::vector<Vec3>& positions, const std::vector<int>& indices,
                                                   const SCollisionParams& params, SCollisionReport& report)
{
	const auto start = std::chrono::steady_clock::now();
	std::vector<phys_geometry*> result;
	report.sourceTriangles = static_cast<int>(indices.size() / 3);
	if (params.mode == ECollisionMode::None || !World())
		return result;
	if (positions.empty() || indices.size() < 3)
	{
		report.warnings.push_back("No collision: the part has no usable triangles.");
		return result;
	}
	IGeomManager* pGeoman = World()->GetGeomManager();

	if (params.mode == ECollisionMode::BoundingBox)
	{
		AABB bounds(AABB::RESET);
		for (const Vec3& p : positions)
			bounds.Add(p);
		primitives::box box;
		box.Basis.SetIdentity();
		box.bOriented = 0;
		box.center = bounds.GetCenter();
		box.size = Vec3(max(bounds.GetSize().x, 0.01f), max(bounds.GetSize().y, 0.01f), max(bounds.GetSize().z, 0.01f)) * 0.5f;
		if (IGeometry* pBox = pGeoman->CreatePrimitive(primitives::box::type, &box))
			result.push_back(RegisterProxy(pBox));
	}
	else if (params.mode == ECollisionMode::RenderMesh)
	{
		// The model itself, simplified only when the engine would refuse it at load.
		if (phys_geometry* pPhys = RegisterMeshProxy(positions, indices, report.warnings, "Collision mesh"))
			result.push_back(pPhys);
	}
	else
	{
		// Voxel, Primitives and Convex hulls work on a solid voxel grid of the part, so dense single meshes get a tight
		// fit instead of a few loose shapes.
		SGrid grid;
		const SQuality quality = ToQuality(params);
		int resolution = clamp_tpl(params.resolution, 4, 400);
		if (params.voxelSize > 0.0f)
		{
			AABB bounds(AABB::RESET);
			for (const Vec3& p : positions)
				bounds.Add(p);
			const float longest = max(max(bounds.GetSize().x, bounds.GetSize().y), bounds.GetSize().z);
			resolution = clamp_tpl(int(ceil_tpl(longest / params.voxelSize)), 4, 400);
		}
		Voxelize(positions, indices, resolution, grid);
		report.voxels.Format("%dx%dx%d", grid.nx, grid.ny, grid.nz);
		const char* szMode = params.mode == ECollisionMode::Voxel ? "voxel" : params.mode == ECollisionMode::Boxes ? "boxes" : "convex";
		if (params.mode == ECollisionMode::Voxel)
		{
			std::vector<Vec3> meshPositions;
			std::vector<int> meshIndices;
			if (BuildVoxelMesh(grid, min(quality.voxelMeshTriangles, CollisionTriangleBudget()), quality.keepPercent, meshPositions, meshIndices))
			{
				if (phys_geometry* pPhys = RegisterMeshProxy(meshPositions, meshIndices, report.warnings, "Voxel mesh"))
					result.push_back(pPhys);
			}
		}
		else if (params.mode == ECollisionMode::Boxes)
		{
			float coverage = 0.0f;
			for (const SPrimitive& piece : FitPrimitives(grid, quality, clamp_tpl(params.maxPieces, 1, 128), coverage))
			{
				if (phys_geometry* pPhys = RegisterPrimitive(grid, piece))
				{
					result.push_back(pPhys);
					++(piece.type == primitives::box::type ? report.boxes : piece.type == primitives::sphere::type ? report.spheres : report.capsules);
				}
			}
			report.coverage = coverage;
			if (coverage < quality.coverage - 0.02f)
				report.warnings.push_back(string().Format("Primitives cover %d%% of the model; raise Max pieces or use Voxel + decimation for a closer fit.", int(coverage * 100.0f)));
		}
		else
		{
			for (const std::vector<Vec3>& piece : FitConvexPieces(grid, quality, quality.maxHulls))
			{
				if (phys_geometry* pPhys = BuildHullProxy(piece))
					result.push_back(pPhys);
			}
		}
		// A part thinner than a voxel gives the generators nothing to work with; its convex hull still collides.
		if (result.empty())
		{
			report.warnings.push_back(string().Format("The %s generator found no shape at this resolution; used a convex hull for this part.", szMode));
			if (phys_geometry* pPhys = BuildHullProxy(positions))
				result.push_back(pPhys);
		}
	}
	if (result.empty())
		report.warnings.push_back("No collision shape could be built for this part.");
	for (phys_geometry* pPhys : result)
	{
		if (pPhys->pGeom->GetType() == GEOM_TRIMESH)
			report.meshTriangles += static_cast<const mesh_data*>(pPhys->pGeom->GetData())->nTris;
	}
	report.shapes = static_cast<int>(result.size());
	report.buildMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	return result;
}

//! One collision part: a hidden placeholder mesh carrying the geometry. The loader treats parts named "$physics_proxy"
//! as collision of their parent part and never draws them.
void AddCollisionPart(IStatObj* pRoot, phys_geometry* pPhys, int parentSlot)
{
	static CMesh s_placeholder;
	if (!s_placeholder.GetVertexCount())
	{
		s_placeholder.SetIndexCount(3);
		s_placeholder.SetVertexCount(3);
		for (int i = 0; i < 3; ++i)
		{
			s_placeholder.m_bbox.Add(s_placeholder.m_pPositions[i] = Vec3(0.01f * (i == 1), 0.01f * (i == 2), 0.0f));
			s_placeholder.m_pIndices[i] = i;
			s_placeholder.m_pNorms[i] = SMeshNormal(Vec3(0.0f, 0.0f, 1.0f));
		}
		s_placeholder.m_subsets.resize(1);
		SMeshSubset& subset = s_placeholder.m_subsets[0];
		subset = SMeshSubset();
		subset.nNumIndices = subset.nNumVerts = 3;
		subset.nPhysicalizeType = PHYS_GEOM_TYPE_NONE;
		subset.fRadius = 1.0f;
	}
	IStatObj* pProxy = gEnv->p3DEngine->CreateStatObj();
	pProxy->GetIndexedMesh(true)->SetMesh(s_placeholder);
	pProxy->Invalidate(false);
	pProxy->SetPhysGeom(pPhys, PHYS_GEOM_TYPE_DEFAULT);
	pProxy->SetGeoName("$physics_proxy");
	IStatObj::SSubObject& part = pRoot->AddSubObject(pProxy);
	part.name = "$physics_proxy";
	part.nType = STATIC_SUB_OBJECT_MESH;
	part.nParent = parentSlot;
	part.localTM.SetIdentity();
	part.tm.SetIdentity();
}
} // namespace CollisionGen
// End of Code Modification - Shared Collision Generators
