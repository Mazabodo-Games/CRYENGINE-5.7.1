// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator Billboard LOD: Fit planes to LOD0 and lay them out in one atlas.
#include "StdAfx.h"
#include "BillboardBackend.h"
#include "LODGeneratorBvh.h"
#include "LODGeneratorTasks.h"

#include <Cry3DEngine/I3DEngine.h>
#include <Cry3DEngine/IIndexedMesh.h>
#include <Cry3DEngine/IStatObj.h>

#include <algorithm>
#include <vector>

namespace
{
struct SPlaneTriangle
{
	Vec3 position[3];
	Vec3 faceNormal;
	Vec3 boundsMin;
	Vec3 boundsMax;
	Vec3 centroid;
};

using CPlaneBvh = LODGeneratorBvh::TTriangleBvh<SPlaneTriangle>;

void AppendTriangles(const CMesh& mesh, const Matrix34& transform, std::vector<SPlaneTriangle>& triangles)
{
	if (!mesh.m_pPositions || !mesh.m_pIndices)
	{
		return;
	}
	for (int index = 0; index + 2 < mesh.GetIndexCount(); index += 3)
	{
		SPlaneTriangle triangle;
		for (int corner = 0; corner < 3; ++corner)
		{
			triangle.position[corner] = transform.TransformPoint(mesh.m_pPositions[mesh.m_pIndices[index + corner]]);
		}
		triangle.faceNormal = (triangle.position[1] - triangle.position[0])
			.Cross(triangle.position[2] - triangle.position[0])
			.GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
		triangle.boundsMin = LODGeneratorBvh::MinComponents(triangle.position[0], LODGeneratorBvh::MinComponents(triangle.position[1], triangle.position[2]));
		triangle.boundsMax = LODGeneratorBvh::MaxComponents(triangle.position[0], LODGeneratorBvh::MaxComponents(triangle.position[1], triangle.position[2]));
		triangle.centroid = (triangle.position[0] + triangle.position[1] + triangle.position[2]) / 3.0f;
		triangles.push_back(triangle);
	}
}

// Same geometry the material bake projects: the root mesh plus every visible mesh sub-object.
void CollectTriangles(IStatObj* pObject, std::vector<SPlaneTriangle>& triangles)
{
	IIndexedMesh* pRootIndexedMesh = pObject->GetIndexedMesh(true);
	if (CMesh* pRootMesh = pRootIndexedMesh ? pRootIndexedMesh->GetMesh() : nullptr)
	{
		AppendTriangles(*pRootMesh, Matrix34(IDENTITY), triangles);
	}
	for (int subObjectIndex = 0; subObjectIndex < pObject->GetSubObjectCount(); ++subObjectIndex)
	{
		IStatObj::SSubObject* pSubObject = pObject->GetSubObject(subObjectIndex);
		if (!pSubObject || pSubObject->bHidden || pSubObject->nType != STATIC_SUB_OBJECT_MESH || !pSubObject->pStatObj)
		{
			continue;
		}
		IIndexedMesh* pIndexedMesh = pSubObject->pStatObj->GetIndexedMesh(true);
		if (CMesh* pMesh = pIndexedMesh ? pIndexedMesh->GetMesh() : nullptr)
		{
			AppendTriangles(*pMesh, pSubObject->tm, triangles);
		}
	}
}

struct SPlane
{
	Vec3  normal;     // Facing direction; the plane is seen from this side.
	Vec3  right;
	Vec3  up;
	Vec3  origin;     // Point on the plane at local (0,0).
	float minimumU = 0.0f;
	float maximumU = 0.0f;
	float minimumV = 0.0f;
	float maximumV = 0.0f;
	// Atlas placement in texels.
	int   atlasX = 0;
	int   atlasY = 0;
	int   atlasWidth = 0;
	int   atlasHeight = 0;
	// Bands: horizontal strips of equal height from the top (maximumV) down, each trimmed to the covered span
	// of u. Empty means one full rectangle; a band with x > y is empty and emits no quad.
	std::vector<Vec2> bandSpans;
};

// Collects covered samples in plane coordinates so bands can be trimmed to the silhouette.
struct SCoverage
{
	std::vector<Vec2> samples;
	float cell = 0.0f;
};

// Per band, the u span of the covered samples whose v falls in the band (plus one sample cell of margin).
std::vector<Vec2> ComputeBandSpans(const SCoverage& coverage, float minimumV, float maximumV, int bandCount)
{
	std::vector<Vec2> spans(bandCount, Vec2(FLT_MAX, -FLT_MAX));
	const float bandHeight = (maximumV - minimumV) / bandCount;
	for (const Vec2& sample : coverage.samples)
	{
		// A sample cell straddling a band border counts for both bands, so no covered texel is cut away.
		for (int band = 0; band < bandCount; ++band)
		{
			const float top = maximumV - bandHeight * band;
			const float bottom = top - bandHeight;
			if (sample.y + coverage.cell >= bottom && sample.y - coverage.cell <= top)
			{
				spans[band].x = min(spans[band].x, sample.x - coverage.cell);
				spans[band].y = max(spans[band].y, sample.x + coverage.cell);
			}
		}
	}
	return spans;
}

void MakeBasis(const Vec3& normal, Vec3& right, Vec3& up)
{
	// Keep world Z as "up" on every side plane so baked images stay upright; top and bottom planes use Y.
	const Vec3 worldUp = fabs_tpl(normal.z) > 0.9f ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(0.0f, 0.0f, 1.0f);
	right = worldUp.Cross(normal).GetNormalizedSafe(Vec3(1.0f, 0.0f, 0.0f));
	up = normal.Cross(right).GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
}

// Outward directions in priority order: the four sides, top, bottom, then diagonals. The order makes a
// small count give the most useful set (sides first: props are mostly seen from the side).
std::vector<Vec3> CloudDirections(int count)
{
	const float d = sqrtf(0.5f);
	const float e = 0.57735f;
	static const Vec3 kDirections[] =
	{
		Vec3(1, 0, 0), Vec3(-1, 0, 0), Vec3(0, 1, 0), Vec3(0, -1, 0), Vec3(0, 0, 1), Vec3(0, 0, -1),
		Vec3(d, d, 0), Vec3(-d, d, 0), Vec3(d, -d, 0), Vec3(-d, -d, 0),
		Vec3(e, e, e), Vec3(-e, e, e), Vec3(e, -e, e), Vec3(-e, -e, e),
		Vec3(e, e, -e), Vec3(-e, e, -e), Vec3(e, -e, -e), Vec3(-e, -e, -e)
	};
	const int available = static_cast<int>(sizeof(kDirections) / sizeof(kDirections[0]));
	return std::vector<Vec3>(kDirections, kDirections + clamp_tpl(count, 3, available));
}

// Shelf packing of the plane rectangles at a given texel density. Returns false when they do not fit.
bool PackShelves(std::vector<SPlane>& planes, float texelsPerMeter, int resolution, int padding)
{
	std::vector<int> order(planes.size());
	for (int index = 0; index < static_cast<int>(order.size()); ++index)
	{
		order[index] = index;
		SPlane& plane = planes[index];
		plane.atlasWidth = max(4, static_cast<int>(ceilf((plane.maximumU - plane.minimumU) * texelsPerMeter)));
		plane.atlasHeight = max(4, static_cast<int>(ceilf((plane.maximumV - plane.minimumV) * texelsPerMeter)));
	}
	std::sort(order.begin(), order.end(), [&](int a, int b)
	{
		return planes[a].atlasHeight != planes[b].atlasHeight ? planes[a].atlasHeight > planes[b].atlasHeight : a < b;
	});
	int cursorX = padding;
	int cursorY = padding;
	int shelfHeight = 0;
	for (int index : order)
	{
		SPlane& plane = planes[index];
		if (cursorX + plane.atlasWidth + padding > resolution)
		{
			cursorX = padding;
			cursorY += shelfHeight + padding;
			shelfHeight = 0;
		}
		if (cursorX + plane.atlasWidth + padding > resolution || cursorY + plane.atlasHeight + padding > resolution)
		{
			return false;
		}
		plane.atlasX = cursorX;
		plane.atlasY = cursorY;
		cursorX += plane.atlasWidth + padding;
		shelfHeight = max(shelfHeight, plane.atlasHeight);
	}
	return true;
}

// Four vertices per plane rectangle (or per band). UV v grows downwards in the atlas while "up" grows upwards on
// the plane; atlas UVs map linearly from plane coordinates, so trimmed bands keep the texels they cover.
void BuildPlaneMesh(const std::vector<SPlane>& planes, int resolution, const AABB& bounds, CMesh& mesh)
{
	struct SRectangle
	{
		int   plane;
		float minimumU, maximumU, minimumV, maximumV;
	};
	std::vector<SRectangle> rectangles;
	for (int planeIndex = 0; planeIndex < static_cast<int>(planes.size()); ++planeIndex)
	{
		const SPlane& plane = planes[planeIndex];
		if (plane.bandSpans.empty())
		{
			rectangles.push_back({ planeIndex, plane.minimumU, plane.maximumU, plane.minimumV, plane.maximumV });
			continue;
		}
		const int bandCount = static_cast<int>(plane.bandSpans.size());
		const float bandHeight = (plane.maximumV - plane.minimumV) / bandCount;
		for (int band = 0; band < bandCount; ++band)
		{
			const Vec2& span = plane.bandSpans[band];
			if (span.x > span.y)
			{
				continue;
			}
			const float top = plane.maximumV - bandHeight * band;
			rectangles.push_back({ planeIndex,
				max(span.x, plane.minimumU), min(span.y, plane.maximumU), top - bandHeight, top });
		}
	}

	const int vertexCount = static_cast<int>(rectangles.size()) * 4;
	const int indexCount = static_cast<int>(rectangles.size()) * 6;
	mesh.SetVertexCount(vertexCount);
	mesh.SetTexCoordsCount(vertexCount);
	mesh.ReallocStream(CMesh::NORMALS, vertexCount);
	mesh.ReallocStream(CMesh::TANGENTS, vertexCount);
	mesh.SetIndexCount(indexCount);
	for (int rectangleIndex = 0; rectangleIndex < static_cast<int>(rectangles.size()); ++rectangleIndex)
	{
		const SRectangle& rectangle = rectangles[rectangleIndex];
		const SPlane& plane = planes[rectangle.plane];
		const float cornerU[4] = { rectangle.minimumU, rectangle.maximumU, rectangle.maximumU, rectangle.minimumU };
		const float cornerV[4] = { rectangle.maximumV, rectangle.maximumV, rectangle.minimumV, rectangle.minimumV };
		const float width = max(plane.maximumU - plane.minimumU, 1e-6f);
		const float height = max(plane.maximumV - plane.minimumV, 1e-6f);
		for (int corner = 0; corner < 4; ++corner)
		{
			const int vertex = rectangleIndex * 4 + corner;
			const float atlasU = (cornerU[corner] - plane.minimumU) / width;
			const float atlasV = (plane.maximumV - cornerV[corner]) / height;
			mesh.m_pPositions[vertex] = plane.origin + plane.right * cornerU[corner] + plane.up * cornerV[corner];
			mesh.m_pNorms[vertex] = SMeshNormal(plane.normal);
			mesh.m_pTexCoord[vertex] = SMeshTexCoord(
				(plane.atlasX + atlasU * plane.atlasWidth) / resolution,
				(plane.atlasY + atlasV * plane.atlasHeight) / resolution);
			// dP/du = right and dP/dv = -up for this layout; Illum rebuilds the normal from T x B and the sign.
			mesh.m_pTangents[vertex] = SMeshTangents(plane.right, -plane.up, plane.normal);
		}
		// Wound so (p1 - p0) x (p2 - p0) equals the plane normal, the front-face convention of the source meshes.
		const vtx_idx first = static_cast<vtx_idx>(rectangleIndex * 4);
		const vtx_idx quad[6] = { first, static_cast<vtx_idx>(first + 3), static_cast<vtx_idx>(first + 2), first, static_cast<vtx_idx>(first + 2), static_cast<vtx_idx>(first + 1) };
		memcpy(mesh.m_pIndices + rectangleIndex * 6, quad, sizeof(quad));
	}

	SMeshSubset subset;
	subset.nFirstIndexId = 0;
	subset.nNumIndices = indexCount;
	subset.nFirstVertId = 0;
	subset.nNumVerts = vertexCount;
	subset.nMatID = 0;
	subset.nPhysicalizeType = PHYS_GEOM_TYPE_NONE;
	subset.vCenter = bounds.GetCenter();
	subset.fRadius = bounds.GetRadius();
	mesh.m_subsets.push_back(subset);
	mesh.m_bbox = bounds;
}

IStatObj* CreateObjectOnMainThread(CMesh& mesh, IMaterial* pMaterial)
{
	IStatObj* pCreated = nullptr;
	LODGeneratorTasks::RunOnMainThread([&]()
	{
		IStatObj* pObject = gEnv->p3DEngine->CreateStatObj();
		IIndexedMesh* pIndexedMesh = pObject ? pObject->GetIndexedMesh(true) : nullptr;
		if (!pIndexedMesh)
		{
			return;
		}
		pIndexedMesh->SetMesh(mesh);
		pIndexedMesh->CalcBBox();
		// Same finalisation as the mesh LODs: without it the in-memory render mesh keeps an empty object box and the
		// preview draws the planes collapsed to a point.
		pIndexedMesh->Optimize();
		pObject->SetBBoxMin(mesh.m_bbox.min);
		pObject->SetBBoxMax(mesh.m_bbox.max);
		pObject->SetMaterial(pMaterial);
		pObject->Invalidate(false);
		pCreated = pObject;
	});
	return pCreated;
}

// Octahedral direction mapping shared with the Illum %IMPOSTOR vertex shader: grid coordinates in [-1, 1]
// to a unit direction. The hemisphere variant maps the square onto z >= 0 only.
Vec3 DecodeOctahedral(float x, float y, bool hemisphere)
{
	if (hemisphere)
	{
		const float px = (x + y) * 0.5f;
		const float py = (x - y) * 0.5f;
		return Vec3(px, py, 1.0f - fabs_tpl(px) - fabs_tpl(py)).GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
	}
	Vec3 direction(x, y, 1.0f - fabs_tpl(x) - fabs_tpl(y));
	if (direction.z < 0.0f)
	{
		const float foldedX = (1.0f - fabs_tpl(y)) * (x >= 0.0f ? 1.0f : -1.0f);
		const float foldedY = (1.0f - fabs_tpl(x)) * (y >= 0.0f ? 1.0f : -1.0f);
		direction.x = foldedX;
		direction.y = foldedY;
	}
	return direction.GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
}
}

bool CBillboardBackend::Generate(IStatObj* pLod0, const SBillboardSettings& settings, SBillboardResult& result) const
{
	result = SBillboardResult();
	std::vector<SPlaneTriangle> triangles;
	LODGeneratorTasks::RunOnMainThread([&]()
	{
		if (pLod0)
		{
			CollectTriangles(pLod0, triangles);
		}
	});
	if (triangles.empty())
	{
		result.errorMessage = "LOD0 has no triangles to fit billboard planes to.";
		return false;
	}

	AABB bounds(AABB::RESET);
	for (const SPlaneTriangle& triangle : triangles)
	{
		bounds.Add(triangle.boundsMin);
		bounds.Add(triangle.boundsMax);
	}
	const Vec3 center = bounds.GetCenter();
	const float diagonal = max(bounds.GetSize().GetLength(), 0.001f);
	result.projectionDistance = diagonal;
	const CPlaneBvh bvh(triangles, LODGeneratorBvh::EPruning::SkipEqualDistance);

	// Impostor: a grid of views baked onto per-frame quads (the bake proxy), and one runtime quad that the
	// Illum %IMPOSTOR vertex shader turns to the camera and points at the nearest frame of the atlas.
	if (settings.mode == EBillboardMode::Impostor)
	{
		const bool horizontal = settings.impostorCoverage == EImpostorCoverage::Horizontal;
		const int columns = clamp_tpl(settings.impostorColumns, 2, 32);
		const int rows = horizontal ? clamp_tpl(settings.impostorRows, 1, 32) : columns;
		const int resolution = clamp_tpl(settings.resolution, 64, 4096);
		// Horizontal views turn about the vertical axis through the centre: a cylinder bounds every view.
		// Other coverages may look from any angle, so the quad must cover the bounding sphere.
		float halfWidth = 0.0f;
		for (const SPlaneTriangle& triangle : triangles)
		{
			for (const Vec3& position : triangle.position)
			{
				const Vec3 offset = position - center;
				halfWidth = max(halfWidth, horizontal ? sqrtf(offset.x * offset.x + offset.y * offset.y) : offset.GetLength());
			}
		}
		halfWidth = max(halfWidth, 0.001f);
		const float halfHeight = horizontal ? max(bounds.GetSize().z * 0.5f, 0.001f) : halfWidth;

		std::vector<SPlane> frames;
		for (int row = 0; row < rows; ++row)
		{
			for (int column = 0; column < columns; ++column)
			{
				SPlane frame;
				if (horizontal)
				{
					const float angle = gf_PI2 * static_cast<float>(row * columns + column) / static_cast<float>(rows * columns);
					frame.normal = Vec3(cosf(angle), sinf(angle), 0.0f);
				}
				else
				{
					frame.normal = DecodeOctahedral(
						(column + 0.5f) / columns * 2.0f - 1.0f,
						(row + 0.5f) / rows * 2.0f - 1.0f,
						settings.impostorCoverage == EImpostorCoverage::Hemisphere);
				}
				MakeBasis(frame.normal, frame.right, frame.up);
				frame.origin = center;
				frame.minimumU = -halfWidth;
				frame.maximumU = halfWidth;
				frame.minimumV = -halfHeight;
				frame.maximumV = halfHeight;
				frame.atlasX = column * resolution / columns;
				frame.atlasY = row * resolution / rows;
				frame.atlasWidth = (column + 1) * resolution / columns - frame.atlasX;
				frame.atlasHeight = (row + 1) * resolution / rows - frame.atlasY;
				frames.push_back(frame);
			}
		}
		const AABB frameBounds(center - Vec3(halfWidth, halfWidth, halfHeight), center + Vec3(halfWidth, halfWidth, halfHeight));
		CMesh proxyMesh;
		BuildPlaneMesh(frames, resolution, frameBounds, proxyMesh);

		// The runtime quad: its UVs are the frame corners and its positions only set the bounding box, because
		// the vertex shader rebuilds the corners from the material's centre and half sizes every frame.
		SPlane runtime;
		runtime.normal = Vec3(0.0f, -1.0f, 0.0f);
		runtime.right = Vec3(1.0f, 0.0f, 0.0f);
		runtime.up = Vec3(0.0f, 0.0f, 1.0f);
		runtime.origin = center;
		runtime.minimumU = -halfWidth;
		runtime.maximumU = halfWidth;
		runtime.minimumV = -halfHeight;
		runtime.maximumV = halfHeight;
		runtime.atlasWidth = resolution;
		runtime.atlasHeight = resolution;
		// Bands for the impostor: one shared quad shape serves every view, so each band spans the union of what
		// all views cover in it. The vertex shader maps any corner UV inside the frame, so trimmed bands need no
		// shader change.
		const int impostorBands = clamp_tpl(settings.bands, 1, 16);
		if (impostorBands > 1)
		{
			SCoverage coverage;
			const int samples = 48;
			coverage.cell = halfWidth * 2.0f / samples;
			for (const SPlane& frame : frames)
			{
				for (int y = 0; y < samples; ++y)
				{
					for (int x = 0; x < samples; ++x)
					{
						const float u = ((x + 0.5f) / samples * 2.0f - 1.0f) * halfWidth;
						const float v = ((y + 0.5f) / samples * 2.0f - 1.0f) * halfHeight;
						const Vec3 origin = center + frame.right * u + frame.up * v + frame.normal * diagonal;
						if (bvh.Raycast(origin, -frame.normal, diagonal * 2.0f).triangle >= 0)
						{
							coverage.samples.push_back(Vec2(u, v));
						}
					}
				}
			}
			coverage.cell = max(coverage.cell, halfHeight * 2.0f / samples);
			runtime.bandSpans = ComputeBandSpans(coverage, -halfHeight, halfHeight, impostorBands);
		}
		CMesh runtimeMesh;
		BuildPlaneMesh(std::vector<SPlane>(1, runtime), resolution, frameBounds, runtimeMesh);
		// Static positions only feed culling and LOD distances (the vertex shader rebuilds every corner), so place
		// the first and last corners on opposite corners of the view volume the turning quad can occupy.
		if (runtimeMesh.GetVertexCount() >= 2)
		{
			runtimeMesh.m_pPositions[0] = center - Vec3(halfWidth, halfWidth, halfHeight);
			runtimeMesh.m_pPositions[runtimeMesh.GetVertexCount() - 1] = center + Vec3(halfWidth, halfWidth, halfHeight);
		}

		if (LODGeneratorTasks::IsCancelRequested())
		{
			result.errorMessage = "Cancelled.";
			return false;
		}
		result.pBakeProxy = CreateObjectOnMainThread(proxyMesh, pLod0->GetMaterial());
		result.pStatObj = CreateObjectOnMainThread(runtimeMesh, pLod0->GetMaterial());
		if (!result.pBakeProxy || !result.pStatObj)
		{
			result.errorMessage = "The engine could not allocate the impostor meshes.";
			return false;
		}
		result.projectionDistance = diagonal;
		result.planeCount = rows * columns;
		result.atlasCoverage = 1.0f;
		result.extraStringGenMask = "%IMPOSTOR";
		result.publicParams.Format(
			"ImpostorCenterX=%g;ImpostorCenterY=%g;ImpostorCenterZ=%g;ImpostorHalfWidth=%g;"
			"ImpostorColumns=%d;ImpostorRows=%d;ImpostorCoverage=%d;ImpostorHalfHeight=%g",
			center.x, center.y, center.z, halfWidth, columns, rows, static_cast<int>(settings.impostorCoverage), halfHeight);
		return true;
	}

	const int bandCount = clamp_tpl(settings.bands, 1, 16);

	// Candidate planes: a facing direction plus how far along it the plane sits from the centre.
	std::vector<Vec3> directions;
	std::vector<bool> fitToSurface;
	if (settings.mode == EBillboardMode::Cloud)
	{
		directions = CloudDirections(settings.planeCount);
		fitToSurface.assign(directions.size(), true);
	}
	else
	{
		// The first plane faces the horizontal axis with the larger silhouette, so a single plane shows the
		// broad side of the model. Every plane gets a back face baked from the opposite side.
		const Vec3 size = bounds.GetSize();
		const Vec3 baseDirection = size.x * size.z >= size.y * size.z ? Vec3(0.0f, -1.0f, 0.0f) : Vec3(-1.0f, 0.0f, 0.0f);
		const int crossPlanes = clamp_tpl(settings.crossPlanes, 1, 3);
		for (int plane = 0; plane < crossPlanes; ++plane)
		{
			const Vec3 front = Matrix33::CreateRotationZ(gf_PI * static_cast<float>(plane) / static_cast<float>(crossPlanes)) * baseDirection;
			directions.push_back(front);
			directions.push_back(-front);
		}
		fitToSurface.assign(directions.size(), false);
	}

	// Each plane is cropped to the silhouette seen along its direction and, for the cloud, moved to the
	// median depth of the visible surface so parallax between neighbouring planes stays small.
	const int fitSamples = 96;
	std::vector<SPlane> planes;
	for (size_t directionIndex = 0; directionIndex < directions.size(); ++directionIndex)
	{
		if (LODGeneratorTasks::IsCancelRequested())
		{
			result.errorMessage = "Cancelled.";
			return false;
		}
		SPlane plane;
		plane.normal = directions[directionIndex].GetNormalized();
		MakeBasis(plane.normal, plane.right, plane.up);
		const float halfExtent = diagonal * 0.5f;
		float minimumU = FLT_MAX, maximumU = -FLT_MAX, minimumV = FLT_MAX, maximumV = -FLT_MAX;
		std::vector<float> depths;
		depths.reserve(fitSamples * fitSamples);
		SCoverage coverage;
		coverage.cell = halfExtent * 2.0f / fitSamples;
		for (int y = 0; y < fitSamples; ++y)
		{
			for (int x = 0; x < fitSamples; ++x)
			{
				const float u = ((x + 0.5f) / fitSamples * 2.0f - 1.0f) * halfExtent;
				const float v = ((y + 0.5f) / fitSamples * 2.0f - 1.0f) * halfExtent;
				const Vec3 origin = center + plane.right * u + plane.up * v + plane.normal * diagonal;
				const LODGeneratorBvh::SRayHit hit = bvh.Raycast(origin, -plane.normal, diagonal * 2.0f);
				if (hit.triangle < 0)
				{
					continue;
				}
				const float cell = halfExtent * 2.0f / fitSamples;
				minimumU = min(minimumU, u - cell);
				maximumU = max(maximumU, u + cell);
				minimumV = min(minimumV, v - cell);
				maximumV = max(maximumV, v + cell);
				depths.push_back(diagonal - hit.distance);
				coverage.samples.push_back(Vec2(u, v));
			}
		}
		if (depths.empty())
		{
			continue;
		}
		std::nth_element(depths.begin(), depths.begin() + depths.size() / 2, depths.end());
		const float medianDepth = depths[depths.size() / 2];
		const float offset = fitToSurface[directionIndex] ? clamp_tpl(settings.fidelity, 0.0f, 1.0f) * medianDepth : 0.0f;
		plane.origin = center + plane.normal * offset;
		plane.minimumU = minimumU;
		plane.maximumU = maximumU;
		plane.minimumV = minimumV;
		plane.maximumV = maximumV;
		if (bandCount > 1)
		{
			plane.bandSpans = ComputeBandSpans(coverage, minimumV, maximumV, bandCount);
		}
		planes.push_back(plane);
	}
	if (planes.empty())
	{
		result.errorMessage = "No billboard plane sees any part of LOD0.";
		return false;
	}

	// Largest texel density at which every rectangle fits: all planes share one world-space density.
	const int resolution = clamp_tpl(settings.resolution, 64, 4096);
	const int padding = clamp_tpl(settings.padding, 1, 64);
	float low = 1.0f;
	float high = static_cast<float>(resolution) / max(diagonal * 0.01f, 0.0001f);
	if (!PackShelves(planes, low, resolution, padding))
	{
		result.errorMessage = "The billboard planes do not fit the atlas; raise the resolution or lower the plane count.";
		return false;
	}
	for (int iteration = 0; iteration < 32; ++iteration)
	{
		const float middle = (low + high) * 0.5f;
		(PackShelves(planes, middle, resolution, padding) ? low : high) = middle;
	}
	PackShelves(planes, low, resolution, padding);

	float coveredArea = 0.0f;
	for (const SPlane& plane : planes)
	{
		coveredArea += static_cast<float>(plane.atlasWidth * plane.atlasHeight);
	}
	CMesh mesh;
	BuildPlaneMesh(planes, resolution, bounds, mesh);
	if (LODGeneratorTasks::IsCancelRequested())
	{
		result.errorMessage = "Cancelled.";
		return false;
	}
	result.pStatObj = CreateObjectOnMainThread(mesh, pLod0->GetMaterial());
	if (!result.pStatObj)
	{
		result.errorMessage = "The engine could not allocate the billboard mesh.";
		return false;
	}
	result.planeCount = static_cast<int>(planes.size());
	result.atlasCoverage = coveredArea / static_cast<float>(resolution * resolution);
	return true;
}
// End of Code Modification - LOD Generator Billboard LOD
