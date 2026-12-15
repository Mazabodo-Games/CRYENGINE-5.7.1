// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#include "StdAfx.h"
#include "WaterVolumePlanarReflectionSelection.h"

#include "WaterVolumePlanarReflectionBlur.h"
#include "WaterVolumePlanarReflectionSurface.h"
#include "WaterVolumePlanarReflectionVisibility.h"

#include "CompiledRenderObject.h"
#include "DriverD3D.h"
#include "../../../../Common/RendererCVars.h"
#include "Common/RenderView.h"
#include <Cry3DEngine/I3DEngine.h>
#include <CryMath/Cry_GeoIntersect.h>
#include <CryPhysics/physinterface.h>
#include <CryRenderer/RenderElements/CREWaterVolume.h>

namespace WaterVolumePlanarReflections
{
namespace
{
struct SWaterVolumeSelectionCandidate
{
	int32                 renderItemIndex;
	int32                 stableCandidateId;
	CREWaterVolume*       pWaterVolumeRE;
	IWaterVolumeRenderNode* pWaterVolumeNode;
	Plane                 plane;
	Matrix34              objectMatrix;
	AABB                  surfaceBounds;
	SSurfaceScreenMetrics metrics;
	float                 screenCoveragePercent;
	float                 distance;
	float                 frontness;
	float                 reflectionBlurScale;
};

int32 GetStableWaterVolumeCandidateId(const CRenderObject* pRenderObject, const CREWaterVolume* pWaterVolumeRE)
{
	// Code Modification - Water Volume Planar Reflection Selection: Render-list indices
	// are rebuilt every frame and cannot identify an owner across visibility or sort changes.
	// Prefer the engine object ID and retain the render element address as a stable fallback.
	uintptr_t ownerId = 0;
	if (pRenderObject && pRenderObject->GetObjData())
		ownerId = pRenderObject->GetObjData()->m_uniqueObjectId;
	if (ownerId == 0)
		ownerId = reinterpret_cast<uintptr_t>(pWaterVolumeRE);

#if CRY_PLATFORM_64BIT
	ownerId ^= ownerId >> 32;
#endif
	return static_cast<int32>(ownerId & 0x7fffffff);
	// End of Code Modification - Water Volume Planar Reflection Selection
}

int32 GetStableWaterVolumeCandidateId(const IWaterVolumeRenderNode* pWaterVolumeNode)
{
	uintptr_t ownerId = reinterpret_cast<uintptr_t>(pWaterVolumeNode);
#if CRY_PLATFORM_64BIT
	ownerId ^= ownerId >> 32;
#endif
	return static_cast<int32>(ownerId & 0x7fffffff);
}

struct SWaterVolumeSelectionScreenSample
{
	Vec2  normalizedScreenPosition;
	float weight;
};

CRenderObject* GetWaterVolumeRenderObject(const SRendItem& renderItem)
{
	if ((renderItem.nBatchFlags & FB_COMPILED_OBJECT) && renderItem.pCompiledObject)
		return renderItem.pCompiledObject->m_pRO;

	return renderItem.pRenderObject;
}

const Matrix34& GetWaterVolumeRenderObjectMatrix(const CRenderObject* pRenderObject)
{
	static const Matrix34 identity = Matrix34::CreateIdentity();
	// Code Modification - Water Volume Planar Reflection Selection Stability: Selection reads the render object submitted for this view.
	// The 5.7 render object exposes its transform directly after submission.
	return pRenderObject ? pRenderObject->GetMatrix() : identity;
	// End of Code Modification - Water Volume Planar Reflection Selection Stability
}

Plane NormalizeWaterVolumePlane(const Plane& plane)
{
	Plane normalizedPlane = plane;
	const float normalLengthSq = normalizedPlane.n.GetLengthSquared();
	if (normalLengthSq <= 1e-6f)
		return normalizedPlane;

	const float normalLength = sqrt_tpl(normalLengthSq);
	normalizedPlane.n /= normalLength;
	normalizedPlane.d /= normalLength;
	if (normalizedPlane.n.z < 0.0f)
	{
		normalizedPlane.n = -normalizedPlane.n;
		normalizedPlane.d = -normalizedPlane.d;
	}
	return normalizedPlane;
}

bool IsSameWaterVolumePlane(const Plane& a, const Plane& b)
{
	const Plane normalizedA = NormalizeWaterVolumePlane(a);
	const Plane normalizedB = NormalizeWaterVolumePlane(b);
	return normalizedA.n.Dot(normalizedB.n) >= 0.999f && fabs_tpl(normalizedA.d - normalizedB.d) <= 0.1f;
}

float CalculateWaterVolumeFrontness(const CCamera& camera, const AABB& surfaceBounds)
{
	const Vec3 toSurfaceCenter = surfaceBounds.GetCenter() - camera.GetPosition();
	if (toSurfaceCenter.GetLengthSquared() <= 1e-6f)
		return 1.0f;

	return clamp_tpl(toSurfaceCenter.GetNormalized().Dot(camera.GetViewdir()), 0.0f, 1.0f);
}

float CalculateNearestWaterVolumeSurfaceDistanceSq(const Vec3& cameraPos, const AABB& waterBounds, const Plane& waterPlane)
{
	const float dx = cameraPos.x < waterBounds.min.x
		? waterBounds.min.x - cameraPos.x
		: (cameraPos.x > waterBounds.max.x ? cameraPos.x - waterBounds.max.x : 0.0f);
	const float dy = cameraPos.y < waterBounds.min.y
		? waterBounds.min.y - cameraPos.y
		: (cameraPos.y > waterBounds.max.y ? cameraPos.y - waterBounds.max.y : 0.0f);
	const float planeDistance = fabs_tpl(cameraPos.Dot(waterPlane.n) - waterPlane.d);

	// Code Modification - Water Volume Planar Reflection Selection: Mode 0 should
	// choose the nearest water surface, not the nearest fog/depth volume. A deep or
	// wide water AABB can contain the camera and otherwise win with distance zero even
	// when another authored surface plane is the water body the player is actually near.
	return dx * dx + dy * dy + planeDistance * planeDistance;
	// End of Code Modification - Water Volume Planar Reflection Selection
}

// Code Modification - Water Volume Planar Reflection Selection: Mode 0 must be
// independent from the main view render list. Looking away from the water can remove
// the surface from EFSLIST_WATER, and editor movement can briefly detach the node
// from the octree, so nearest-volume selection reads lifetime-tracked WaterVolume
// render nodes first and uses their current world plane.
bool SelectNearestRegisteredWaterVolumePlane(const CCamera& camera, Plane& outPlane, SDominantWaterVolumeSelectionDebugInfo& outDebugInfo)
{
	if (!gEnv || !gEnv->p3DEngine)
		return false;

	const uint32 liveWaterVolumeCount = gEnv->p3DEngine->GetLiveWaterVolumeRenderNodes(nullptr);
	const uint32 waterVolumeCount = liveWaterVolumeCount > 0
		? liveWaterVolumeCount
		: gEnv->p3DEngine->GetObjectsByType(eERType_WaterVolume, nullptr);
	if (waterVolumeCount == 0)
		return false;

	std::vector<IRenderNode*> waterVolumes(waterVolumeCount, nullptr);
	if (liveWaterVolumeCount > 0)
		gEnv->p3DEngine->GetLiveWaterVolumeRenderNodes(waterVolumes.data(), liveWaterVolumeCount);
	else
		gEnv->p3DEngine->GetObjectsByType(eERType_WaterVolume, waterVolumes.data());

	const Vec3 cameraPos = camera.GetPosition();
	float bestDistanceSq = FLT_MAX;
	int32 bestCandidateIndex = -1;
	Plane bestPlane;
	AABB bestBounds(AABB::RESET);
	float bestReflectionBlurScale = 0.0f;

	for (uint32 candidateIndex = 0; candidateIndex < waterVolumeCount; ++candidateIndex)
	{
		IRenderNode* pRenderNode = waterVolumes[candidateIndex];
		if (!pRenderNode || pRenderNode->GetRenderNodeType() != eERType_WaterVolume)
			continue;

		IWaterVolumeRenderNode* pWaterVolume = static_cast<IWaterVolumeRenderNode*>(pRenderNode);
		Plane candidatePlane;
		if (!pWaterVolume->GetWaterPlane(candidatePlane))
			continue;

		const AABB candidateBounds = pRenderNode->GetBBox();
		if (candidateBounds.IsReset() || !candidateBounds.IsNonZero())
			continue;

		const float candidateDistanceSq = CalculateNearestWaterVolumeSurfaceDistanceSq(cameraPos, candidateBounds, candidatePlane);
		if (candidateDistanceSq < bestDistanceSq)
		{
			bestDistanceSq = candidateDistanceSq;
			bestCandidateIndex = int32(candidateIndex);
			bestPlane = candidatePlane;
			bestBounds = candidateBounds;
			bestReflectionBlurScale = GetBlurScale(pRenderNode);
		}
	}

	if (bestCandidateIndex < 0)
		return false;

	outPlane = bestPlane;
	outDebugInfo = SDominantWaterVolumeSelectionDebugInfo();
	outDebugInfo.distance = sqrt_tpl(max(0.0f, bestDistanceSq));
	outDebugInfo.frontness = CalculateWaterVolumeFrontness(camera, bestBounds);
	outDebugInfo.score = -outDebugInfo.distance;
	outDebugInfo.candidateIndex = bestCandidateIndex;
	outDebugInfo.selectionMode = eSelectionMode_NearestAlways;
	outDebugInfo.reflectionBlurScale = bestReflectionBlurScale;
	// Mode 0 selects outside the current render list, so retain the compatibility
	// fallback conservatively because other visible planes cannot be proven absent.
	outDebugInfo.hasSecondaryPlane = true;
	return true;
}
// End of Code Modification - Water Volume Planar Reflection Selection

bool BuildWaterVolumeSelectionSampleRay(const CCamera& camera, const SRenderViewport& viewport, const Vec2& normalizedScreenPosition, Ray& outRay)
{
	const int32 viewportWidth = max(1, viewport.width);
	const int32 viewportHeight = max(1, viewport.height);
	const Vec2i viewportTopLeft(viewport.x, viewport.y);
	const Vec2i viewportSize(viewportWidth, viewportHeight);
	const float sampleX = static_cast<float>(viewport.x) + clamp_tpl(normalizedScreenPosition.x, 0.0f, 1.0f) * static_cast<float>(viewportWidth);
	// Flip Y for Unproject; debug samples remain in top-left screen space.
	const float sampleY = static_cast<float>(viewport.y) + clamp_tpl(1.0f - normalizedScreenPosition.y, 0.0f, 1.0f) * static_cast<float>(viewportHeight);

	Vec3 nearPoint;
	Vec3 farPoint;
	if (!camera.Unproject(Vec3(sampleX, sampleY, 0.0f), nearPoint, viewportTopLeft, viewportSize) ||
	    !camera.Unproject(Vec3(sampleX, sampleY, 1.0f), farPoint, viewportTopLeft, viewportSize))
		return false;

	const Vec3 direction = farPoint - nearPoint;
	if (direction.GetLengthSquared() <= 1e-6f)
		return false;

	// Start at the real camera position so near-plane placement cannot miss visible water.
	outRay.origin = camera.GetPosition();
	outRay.direction = direction.GetNormalized();
	return true;
}

void BuildPersistentWaterVolumeSelectionCandidates(
	const CCamera& camera,
	const SRenderViewport& viewport,
	std::vector<SWaterVolumeSelectionCandidate>& candidates)
{
	if (!gEnv || !gEnv->p3DEngine)
		return;

	const uint32 liveWaterVolumeCount = gEnv->p3DEngine->GetLiveWaterVolumeRenderNodes(nullptr);
	if (liveWaterVolumeCount == 0)
		return;

	std::vector<IRenderNode*> waterVolumes(liveWaterVolumeCount, nullptr);
	const uint32 copiedWaterVolumeCount = min(liveWaterVolumeCount, gEnv->p3DEngine->GetLiveWaterVolumeRenderNodes(waterVolumes.data(), liveWaterVolumeCount));
	const Vec3 cameraPosition = camera.GetPosition();
	for (uint32 waterVolumeIndex = 0; waterVolumeIndex < copiedWaterVolumeCount; ++waterVolumeIndex)
	{
		IRenderNode* pRenderNode = waterVolumes[waterVolumeIndex];
		if (!pRenderNode || pRenderNode->GetRenderNodeType() != eERType_WaterVolume || (pRenderNode->GetRndFlags() & ERF_HIDDEN))
			continue;

		IWaterVolumeRenderNode* pWaterVolumeNode = static_cast<IWaterVolumeRenderNode*>(pRenderNode);
		Plane candidatePlane;
		AABB surfaceBounds;
		if (!pWaterVolumeNode->GetWaterPlane(candidatePlane) ||
		    candidatePlane.n.GetLengthSquared() < 1e-6f ||
		    !pWaterVolumeNode->GetWaterSurfaceBounds(surfaceBounds))
		{
			continue;
		}

		const float candidateDistanceSq = CalculateNearestWaterVolumeSurfaceDistanceSq(cameraPosition, surfaceBounds, candidatePlane);
		const float candidateDistance = sqrt_tpl(max(0.0f, candidateDistanceSq));
		// Preserve the normal WaterVolume draw-distance contract even though sampled
		// selection no longer depends on the draw list itself.
		if (candidateDistance > pRenderNode->GetMaxViewDist() || !pRenderNode->GetMaterial(nullptr))
			continue;

		const float candidateFrontness = CalculateWaterVolumeFrontness(camera, surfaceBounds);
		SSurfaceScreenMetrics metrics = {};
		metrics.coverage = CalculatePlanarScreenCoverage(camera, surfaceBounds, viewport);
		metrics.centerProximity = candidateFrontness;
		metrics.viewPresence = metrics.coverage > 0.0f ? 1.0f : 0.0f;

		SWaterVolumeSelectionCandidate candidate = {};
		candidate.stableCandidateId = GetStableWaterVolumeCandidateId(pWaterVolumeNode);
		candidate.renderItemIndex = candidate.stableCandidateId;
		candidate.pWaterVolumeRE = nullptr;
		candidate.pWaterVolumeNode = pWaterVolumeNode;
		candidate.plane = candidatePlane;
		candidate.objectMatrix = Matrix34::CreateIdentity();
		candidate.surfaceBounds = surfaceBounds;
		candidate.metrics = metrics;
		candidate.screenCoveragePercent = metrics.coverage * 100.0f;
		candidate.distance = candidateDistance;
		candidate.frontness = candidateFrontness;
		candidate.reflectionBlurScale = GetBlurScale(pRenderNode);
		candidates.push_back(candidate);
	}
}

bool IntersectWaterVolumeSurfaceRay(const CREWaterVolume::SParams& params, const Matrix34& objectMatrix, const Ray& ray, Vec3& outHitPosition, float& outHitDistance)
{
	if (!params.m_pVertices || params.m_numVertices < 3)
		return false;

	bool foundHit = false;
	float nearestHitDistanceSq = FLT_MAX;
	Vec3 nearestHitPosition(ZERO);

	const auto testTriangle = [&ray, &foundHit, &nearestHitDistanceSq, &nearestHitPosition](const Vec3& v0, const Vec3& v1, const Vec3& v2)
	{
		Vec3 hitPosition(ZERO);
		if (!Intersect::Ray_Triangle(ray, v0, v1, v2, hitPosition) && !Intersect::Ray_Triangle(ray, v0, v2, v1, hitPosition))
			return;

		const float hitDistanceSq = (hitPosition - ray.origin).GetLengthSquared();
		if (!foundHit || hitDistanceSq < nearestHitDistanceSq)
		{
			foundHit = true;
			nearestHitDistanceSq = hitDistanceSq;
			nearestHitPosition = hitPosition;
		}
	};

	if (params.m_pIndices && params.m_numIndices >= 3)
	{
		for (size_t i = 0; i + 2 < params.m_numIndices; i += 3)
		{
			const uint16 index0 = params.m_pIndices[i + 0];
			const uint16 index1 = params.m_pIndices[i + 1];
			const uint16 index2 = params.m_pIndices[i + 2];
			if (index0 >= params.m_numVertices || index1 >= params.m_numVertices || index2 >= params.m_numVertices)
				continue;

			testTriangle(objectMatrix * params.m_pVertices[index0].xyz, objectMatrix * params.m_pVertices[index1].xyz, objectMatrix * params.m_pVertices[index2].xyz);
		}
	}
	else
	{
		const Vec3 originVertex = objectMatrix * params.m_pVertices[0].xyz;
		for (size_t i = 1; i + 1 < params.m_numVertices; ++i)
			testTriangle(originVertex, objectMatrix * params.m_pVertices[i].xyz, objectMatrix * params.m_pVertices[i + 1].xyz);
	}

	if (!foundHit)
		return false;

	outHitPosition = nearestHitPosition;
	outHitDistance = sqrt_tpl(nearestHitDistanceSq);
	return true;
}

bool IntersectWaterVolumeSelectionCandidate(const SWaterVolumeSelectionCandidate& candidate, const Ray& ray, Vec3& outHitPosition, float& outHitDistance)
{
	if (candidate.pWaterVolumeNode)
	{
		return candidate.pWaterVolumeNode->IntersectWaterSurface(
			ray.origin,
			ray.direction,
			outHitPosition,
			outHitDistance);
	}

	return candidate.pWaterVolumeRE && candidate.pWaterVolumeRE->m_pParams &&
	       IntersectWaterVolumeSurfaceRay(*candidate.pWaterVolumeRE->m_pParams, candidate.objectMatrix, ray, outHitPosition, outHitDistance);
}

bool IsWaterVolumeSelectionHitVisible(const Ray& ray, const Vec3& hitPosition, const float hitDistance)
{
	if (!gEnv || !gEnv->pPhysicalWorld)
		return true;

	// Code Modification - Water Volume Planar Reflection Surface Visibility: Stop before the mathematical water hit with a distance-scaled margin to avoid self-intersection with its physics area.
	const float endpointMargin = clamp_tpl(hitDistance * 0.002f, 0.05f, 0.25f);
	float remainingRayLength = max(hitDistance - endpointMargin, 0.0f);
	// End of Code Modification - Water Volume Planar Reflection Surface Visibility
	if (remainingRayLength <= 0.0f)
		return true;

	// Code Modification - Water Volume Planar Reflection Surface Visibility: Visibility queries are isolated from players, weapons, characters, and their proxies.
	// Terrain, static geometry, and movable rigid bodies can occlude the water surface without consulting or mutating first-person entities.
	const int occluderTypes = ent_terrain | ent_static | ent_rigid | ent_sleeping_rigid;
	// Collision meshes do not guarantee consistent winding from every camera position. Testing both faces prevents a rock from exposing
	// a hidden water sample only at specific viewing angles; transparent surfaces are still handled explicitly below.
	const unsigned int rayFlags = rwi_stop_at_pierceable | rwi_ignore_noncolliding;
	Vec3 rayOrigin = ray.origin;
	for (int passThroughCount = 0; passThroughCount < 8; ++passThroughCount)
	{
		ray_hit worldHit;
		const int hitCount = gEnv->pPhysicalWorld->RayWorldIntersection(
			rayOrigin,
			ray.direction * remainingRayLength,
			occluderTypes,
			rayFlags,
			&worldHit,
			1);

		if (hitCount <= 0 || worldHit.dist < 0.0f)
			return true;

		// Code Modification - Water Volume Planar Reflection Surface Visibility: The visibility ray must ignore WaterVolume physics areas.
		// Editor/script Z movement can put the water area's physical surface between the camera sample and the freshly submitted render surface, which
		// makes sample-based modes reject the correct volume and fall back to SSR even though the planar owner is still valid.
		const bool bCanPassThroughHit =
			IsWaterVolumePhysicalHit(worldHit) ||
			IsTransparentPhysicalHit(worldHit);
		// End of Code Modification - Water Volume Planar Reflection Surface Visibility
		if (!bCanPassThroughHit)
			return false;

		const float passThroughDistance = min(remainingRayLength, max(worldHit.dist + 0.05f, 0.05f));
		rayOrigin += ray.direction * passThroughDistance;
		remainingRayLength -= passThroughDistance;
		if (remainingRayLength <= 0.0f)
			return true;
	}
	// End of Code Modification - Water Volume Planar Reflection Surface Visibility
	return false;
}

struct SWaterVolumeSelectionHit
{
	int32 candidateIndex;
	Vec3  hitPosition;
	float hitDistance;
};

bool FindOptimizedDenseSampleWinner(
	const std::vector<SWaterVolumeSelectionCandidate>& candidates,
	const Ray& sampleRay,
	int32& outWinningCandidateIndex,
	float& outWinningHitDistance,
	bool& outSampleHitWaterSurface,
	bool& outSampleHitOccludedWaterSurface)
{
	std::vector<SWaterVolumeSelectionHit> candidateHits;
	candidateHits.reserve(candidates.size());

	// Code Modification - Water Volume Planar Reflection Dense Selection: Reject rays
	// outside a candidate's expanded surface bounds before walking every water triangle.
	// Sorting the remaining hits preserves the nearest-visible winner while avoiding a
	// separate physics query for every farther WaterVolume after a visible hit is found.
	for (size_t candidateIndex = 0; candidateIndex < candidates.size(); ++candidateIndex)
	{
		const SWaterVolumeSelectionCandidate& candidate = candidates[candidateIndex];
		Vec3 boundsHitPosition(ZERO);
		if (!Intersect::Ray_AABB(sampleRay, candidate.surfaceBounds, boundsHitPosition))
			continue;

		Vec3 hitPosition(ZERO);
		float hitDistance = 0.0f;
		if (!IntersectWaterVolumeSelectionCandidate(candidate, sampleRay, hitPosition, hitDistance))
			continue;

		SWaterVolumeSelectionHit hit = {};
		hit.candidateIndex = static_cast<int32>(candidateIndex);
		hit.hitPosition = hitPosition;
		hit.hitDistance = hitDistance;
		candidateHits.push_back(hit);
	}

	outSampleHitWaterSurface = !candidateHits.empty();
	std::sort(candidateHits.begin(), candidateHits.end(), [](const SWaterVolumeSelectionHit& left, const SWaterVolumeSelectionHit& right)
	{
		return left.hitDistance != right.hitDistance
			? left.hitDistance < right.hitDistance
			: left.candidateIndex < right.candidateIndex;
	});

	for (const SWaterVolumeSelectionHit& hit : candidateHits)
	{
		if (!IsWaterVolumeSelectionHitVisible(sampleRay, hit.hitPosition, hit.hitDistance))
		{
			outSampleHitOccludedWaterSurface = true;
			continue;
		}

		outWinningCandidateIndex = hit.candidateIndex;
		outWinningHitDistance = hit.hitDistance;
		return true;
	}
	// End of Code Modification - Water Volume Planar Reflection Dense Selection

	return false;
}

float ScoreWaterVolumeSelectionByScreenSamples(
	const std::vector<SWaterVolumeSelectionCandidate>& candidates,
	const Plane* pPreviousPlane,
	const int32 previousCandidateIndex,
	Plane& outPlane,
	SDominantWaterVolumeSelectionDebugInfo& outDebugInfo,
	const int32 selectionMode,
	const CCamera& camera,
	const SRenderViewport& viewport)
{
	// Code Modification - Water Volume Planar Reflections: Raycast samples make the
	// dominant planar owner follow the visible water surface instead of a hidden
	// volume's bounds or a fragile screen-size CVar. Mode 1 keeps a focused center
	// pattern; modes 2 and 3 use the same dense screen coverage.
	static const SWaterVolumeSelectionScreenSample kFocusedSelectionSamples[] =
	{
		{ Vec2(0.50f, 0.50f), 4.0f },
		{ Vec2(0.34f, 0.50f), 2.0f },
		{ Vec2(0.66f, 0.50f), 2.0f },
		{ Vec2(0.50f, 0.34f), 2.0f },
		{ Vec2(0.50f, 0.66f), 2.0f },
	};
	static const SWaterVolumeSelectionScreenSample kCoverageSelectionSamples[] =
	{
		{ Vec2(0.18f, 0.18f), 1.0f }, { Vec2(0.34f, 0.18f), 1.0f }, { Vec2(0.50f, 0.18f), 1.0f }, { Vec2(0.66f, 0.18f), 1.0f }, { Vec2(0.82f, 0.18f), 1.0f },
		{ Vec2(0.18f, 0.34f), 1.0f }, { Vec2(0.34f, 0.34f), 1.0f }, { Vec2(0.50f, 0.34f), 1.0f }, { Vec2(0.66f, 0.34f), 1.0f }, { Vec2(0.82f, 0.34f), 1.0f },
		{ Vec2(0.18f, 0.50f), 1.0f }, { Vec2(0.34f, 0.50f), 1.0f }, { Vec2(0.50f, 0.50f), 1.5f }, { Vec2(0.66f, 0.50f), 1.0f }, { Vec2(0.82f, 0.50f), 1.0f },
		{ Vec2(0.18f, 0.66f), 1.0f }, { Vec2(0.34f, 0.66f), 1.0f }, { Vec2(0.50f, 0.66f), 1.0f }, { Vec2(0.66f, 0.66f), 1.0f }, { Vec2(0.82f, 0.66f), 1.0f },
		{ Vec2(0.18f, 0.82f), 1.0f }, { Vec2(0.34f, 0.82f), 1.0f }, { Vec2(0.50f, 0.82f), 1.0f }, { Vec2(0.66f, 0.82f), 1.0f }, { Vec2(0.82f, 0.82f), 1.0f },
	};
	const SWaterVolumeSelectionScreenSample* pSelectionSamples = (selectionMode == eSelectionMode_FocusedSamples) ? kFocusedSelectionSamples : kCoverageSelectionSamples;
	const int32 selectionSampleCount = (selectionMode == eSelectionMode_FocusedSamples) ? CRY_ARRAY_COUNT(kFocusedSelectionSamples) : CRY_ARRAY_COUNT(kCoverageSelectionSamples);
	// End of Code Modification - Water Volume Planar Reflections
	// Code Modification - Water Volume Planar Reflection Selection Stability: Unproject
	// reads the camera's cached render matrices. Calculate them on a local copy so sample
	// rays do not depend on whether Sandbox or GameLauncher prepared that cache earlier.
	CCamera sampleCamera = camera;
	sampleCamera.CalculateRenderMatrices();
	// End of Code Modification - Water Volume Planar Reflection Selection Stability

	std::vector<float> candidateVotes(candidates.size(), 0.0f);
	std::vector<float> candidateNearestHitDistance(candidates.size(), FLT_MAX);
	float previousPlaneScore = -FLT_MAX;
	int32 previousPlaneCandidateIndex = -1;
	outDebugInfo.screenSampleCount = min(selectionSampleCount, WaterVolumePlanarReflections::MaxDebugScreenSamples);
	for (int32 sampleIndex = 0; sampleIndex < outDebugInfo.screenSampleCount; ++sampleIndex)
		outDebugInfo.screenSamples[sampleIndex] = Vec4(pSelectionSamples[sampleIndex].normalizedScreenPosition.x, pSelectionSamples[sampleIndex].normalizedScreenPosition.y, pSelectionSamples[sampleIndex].weight, -1.0f);

	for (int32 sampleIndex = 0; sampleIndex < selectionSampleCount; ++sampleIndex)
	{
		const SWaterVolumeSelectionScreenSample& sample = pSelectionSamples[sampleIndex];
		Ray sampleRay;
		if (!BuildWaterVolumeSelectionSampleRay(sampleCamera, viewport, sample.normalizedScreenPosition, sampleRay))
			continue;

		int32 winningCandidateIndex = -1;
		float winningHitDistance = FLT_MAX;
		bool bSampleHitWaterSurface = false;
		bool bSampleHitOccludedWaterSurface = false;

		if (selectionMode == eSelectionMode_DenseSamples)
		{
			FindOptimizedDenseSampleWinner(
				candidates,
				sampleRay,
				winningCandidateIndex,
				winningHitDistance,
				bSampleHitWaterSurface,
				bSampleHitOccludedWaterSurface);
		}
		else
		{
			// Mode 1 keeps the focused selector. Mode 3 is an intentionally inefficient
			// debug-only copy of the former dense loop and should be removed after mode 2
			// is confirmed on every target system.
			for (size_t candidateIndex = 0; candidateIndex < candidates.size(); ++candidateIndex)
			{
				const SWaterVolumeSelectionCandidate& candidate = candidates[candidateIndex];
				Vec3 hitPosition(ZERO);
				float hitDistance = 0.0f;
				if (!IntersectWaterVolumeSelectionCandidate(candidate, sampleRay, hitPosition, hitDistance))
					continue;

				bSampleHitWaterSurface = true;
				if (!IsWaterVolumeSelectionHitVisible(sampleRay, hitPosition, hitDistance))
				{
					bSampleHitOccludedWaterSurface = true;
					continue;
				}

				if (hitDistance < winningHitDistance)
				{
					winningHitDistance = hitDistance;
					winningCandidateIndex = static_cast<int32>(candidateIndex);
				}
			}
		}

		if (winningCandidateIndex >= 0)
		{
			candidateVotes[winningCandidateIndex] += sample.weight;
			candidateNearestHitDistance[winningCandidateIndex] = min(candidateNearestHitDistance[winningCandidateIndex], winningHitDistance);
			if (sampleIndex < outDebugInfo.screenSampleCount)
				outDebugInfo.screenSamples[sampleIndex].w = float(candidates[winningCandidateIndex].stableCandidateId);
		}
		else if (sampleIndex < outDebugInfo.screenSampleCount && bSampleHitWaterSurface && bSampleHitOccludedWaterSurface)
		{
			// -2 distinguishes a water-surface hit rejected by physical occlusion from an empty screen sample.
			outDebugInfo.screenSamples[sampleIndex].w = -2.0f;
		}
	}

	// Code Modification - Water Volume Planar Reflection Selection Stability: A lone outer dense sample can pass through a small collision seam
	// and repeatedly reactivate a fully occluded WaterVolume. The weighted center sample remains sufficient by itself, while outer samples need
	// agreement from at least one neighbor. Focused mode keeps its original behavior because every focused sample already has weight 2 or greater.
	const float minimumVisibleVote = (selectionMode >= eSelectionMode_DenseSamples) ? 1.5f : 2.0f;
	// End of Code Modification - Water Volume Planar Reflection Selection Stability
	const float keepCurrentVoteMargin = 2.0f;
	float bestScore = -FLT_MAX;
	int32 bestCandidateIndex = -1;
	for (size_t candidateIndex = 0; candidateIndex < candidates.size(); ++candidateIndex)
	{
		const SWaterVolumeSelectionCandidate& candidate = candidates[candidateIndex];
		const float voteScore = candidateVotes[candidateIndex];
		if (voteScore < minimumVisibleVote)
			continue;

		const float distanceTieBreaker = 1.0f / (1.0f + candidate.distance);
		const float candidateScore = voteScore + distanceTieBreaker * 0.1f;
		if (candidateScore > bestScore)
		{
			bestScore = candidateScore;
			bestCandidateIndex = static_cast<int32>(candidateIndex);
		}

		const bool bIsPreviousOwner = previousCandidateIndex >= 0
			? candidate.stableCandidateId == previousCandidateIndex
			: (pPreviousPlane && IsSameWaterVolumePlane(candidate.plane, *pPreviousPlane));
		if (bIsPreviousOwner)
		{
			previousPlaneScore = candidateScore;
			previousPlaneCandidateIndex = static_cast<int32>(candidateIndex);
		}
	}

	if (bestCandidateIndex < 0)
		return -FLT_MAX;

	if (previousPlaneCandidateIndex >= 0 && previousPlaneScore > 0.0f && bestScore <= (previousPlaneScore + keepCurrentVoteMargin))
		bestCandidateIndex = previousPlaneCandidateIndex;

	const SWaterVolumeSelectionCandidate& winningCandidate = candidates[bestCandidateIndex];
	outPlane = winningCandidate.plane;
	outDebugInfo.coveragePercent = winningCandidate.screenCoveragePercent;
	outDebugInfo.centerProximity = winningCandidate.metrics.centerProximity;
	outDebugInfo.frontness = winningCandidate.frontness;
	outDebugInfo.distance = winningCandidate.distance;
	outDebugInfo.score = (bestCandidateIndex >= 0) ? candidateVotes[bestCandidateIndex] : 0.0f;
	outDebugInfo.reflectionBlurScale = winningCandidate.reflectionBlurScale;
	outDebugInfo.candidateIndex = winningCandidate.stableCandidateId;
	outDebugInfo.selectionMode = selectionMode;
	return bestScore;
}
}

int32 GetSelectionMode()
{
	const int32 rawSelectionMode = CRenderer::CV_r_watervolumeplanarreflection_selection_mode;
	return rawSelectionMode >= eSelectionMode_NearestAlways && rawSelectionMode <= eSelectionMode_DenseSamplesLegacyDebug
		? rawSelectionMode
		: eSelectionMode_DenseSamples;
}

bool IsSameSelectionOwner(const Plane& a, const int32 aCandidateIndex, const Plane& b, const int32 bCandidateIndex)
{
	// Code Modification - Water Volume Planar Reflections Transition: Sampled modes
	// must treat the same submitted WaterVolume as the same owner even when editor or
	// gameplay code moves it vertically. The plane distance changes during Z movement,
	// so plane-only identity makes the transition logic fade to SSR as if a different
	// water body had won the selection.
	if (aCandidateIndex >= 0 && bCandidateIndex >= 0 && aCandidateIndex == bCandidateIndex)
		return true;

	return IsSameWaterVolumePlane(a, b);
	// End of Code Modification - Water Volume Planar Reflections Transition
}

// Code Modification - Water Volume Planar Reflections: Pick the dominant visible water-volume
// reflection plane. The planar RT can only stay geometrically correct for one water plane at a
// time, so the selector favors the surface that dominates the current image: large visible area
// first, then how centered it is, with distance only as a weak tiebreaker. A small hysteresis
// keeps the current plane when two surfaces have very similar scores to avoid nervous swapping.
bool SelectDominantPlane(CRenderView* pRenderView, const CCamera& camera, const SRenderViewport& viewport, const Plane* pPreviousPlane, const int32 previousCandidateIndex, Plane& outPlane, SDominantWaterVolumeSelectionDebugInfo* pOutDebugInfo)
{
	// Code Modification - Planar Reflection Profiling: Selection performs render-list
	// scanning, surface projection, and physics visibility sampling on the main thread.
	// Code Modification - Water Volume Selection Profiling: Main-thread selection must never issue timestamps on the render thread's immediate context.
	FUNCTION_PROFILER_RENDERER();
	// End of Code Modification - Water Volume Selection Profiling
	// End of Code Modification - Planar Reflection Profiling

	CRY_ASSERT(pRenderView);

	const auto& waterRenderItems = pRenderView->GetRenderItems(EFSLIST_WATER);
	const Vec3 cameraPos = camera.GetPosition();
	const int selectionMode = GetSelectionMode();
	float bestScore = -FLT_MAX;
	bool found = false;
	SDominantWaterVolumeSelectionDebugInfo bestDebugInfo = { 0 };

	if (selectionMode == eSelectionMode_NearestAlways)
	{
		// Mode 0 must run before reading EFSLIST_WATER because that list disappears
		// when the player looks away from the surface, which would otherwise stop the
		// planar RT and make FPS jump upward.
		if (SelectNearestRegisteredWaterVolumePlane(camera, outPlane, bestDebugInfo))
		{
			if (pOutDebugInfo)
				*pOutDebugInfo = bestDebugInfo;
			return true;
		}
	}

	std::vector<SWaterVolumeSelectionCandidate> candidates;
	if (selectionMode > eSelectionMode_NearestAlways)
	{
		// Code Modification - Water Volume Planar Reflection Selection Stability: Sampled
		// modes operate on persistent WaterVolume geometry. EFSLIST_WATER remains a draw
		// optimization and must not become a frame-to-frame visibility signal.
		BuildPersistentWaterVolumeSelectionCandidates(camera, viewport, candidates);
		// End of Code Modification - Water Volume Planar Reflection Selection Stability
	}
	else
	{
		candidates.reserve(waterRenderItems.size());

		const int32 count = waterRenderItems.size();
		for (int32 i = 0; i < count; ++i)
		{
			const SRendItem& renderItem = waterRenderItems[i];
			if (!renderItem.pElem || renderItem.pElem->m_Type != eDATA_WaterVolume)
				continue;

			CREWaterVolume* pWaterVolumeRE = static_cast<CREWaterVolume*>(renderItem.pElem);
			if (!pWaterVolumeRE->m_drawWaterSurface || !pWaterVolumeRE->m_pParams)
				continue;

			const CRenderObject* pRenderObject = GetWaterVolumeRenderObject(renderItem);
			const Matrix34& objectMatrix = GetWaterVolumeRenderObjectMatrix(pRenderObject);

			Plane candidatePlane;
			pWaterVolumeRE->mfGetPlane(candidatePlane);

			if (candidatePlane.n.GetLengthSquared() < 1e-6f)
				continue;

			AABB surfaceBounds;
			if (!CalculateSurfaceBounds(*pWaterVolumeRE->m_pParams, objectMatrix, surfaceBounds))
				continue;

			const float candidateDistanceSq = surfaceBounds.GetDistanceSqr(cameraPos);
			SSurfaceScreenMetrics metrics = CalculateSurfaceScreenMetrics(camera, *pWaterVolumeRE->m_pParams, objectMatrix, viewport);
			const float candidateScreenCoverage = metrics.coverage * 100.0f;
			const float candidateDistance = sqrt_tpl(max(0.0f, candidateDistanceSq));
			const float candidateFrontness = CalculateWaterVolumeFrontness(camera, surfaceBounds) * metrics.viewPresence;
			const float candidateReflectionBlurScale = GetBlurScale(renderItem);

			SWaterVolumeSelectionCandidate candidate = {};
			candidate.renderItemIndex = i;
			candidate.stableCandidateId = GetStableWaterVolumeCandidateId(pRenderObject, pWaterVolumeRE);
			candidate.pWaterVolumeRE = pWaterVolumeRE;
			candidate.pWaterVolumeNode = nullptr;
			candidate.plane = candidatePlane;
			candidate.objectMatrix = objectMatrix;
			candidate.surfaceBounds = surfaceBounds;
			candidate.metrics = metrics;
			candidate.screenCoveragePercent = candidateScreenCoverage;
			candidate.distance = candidateDistance;
			candidate.frontness = candidateFrontness;
			candidate.reflectionBlurScale = candidateReflectionBlurScale;
			candidates.push_back(candidate);
		}
	}

	if (!candidates.empty())
	{
		if (selectionMode == eSelectionMode_NearestAlways)
		{
			for (const SWaterVolumeSelectionCandidate& candidate : candidates)
			{
				const float candidateScore = -candidate.distance;
				if (!found || candidateScore > bestScore)
				{
					bestScore = candidateScore;
					outPlane = candidate.plane;
					found = true;
					bestDebugInfo.coveragePercent = candidate.screenCoveragePercent;
					bestDebugInfo.centerProximity = candidate.metrics.centerProximity;
					bestDebugInfo.frontness = candidate.frontness;
					bestDebugInfo.distance = candidate.distance;
					bestDebugInfo.score = candidateScore;
					bestDebugInfo.reflectionBlurScale = candidate.reflectionBlurScale;
					bestDebugInfo.candidateIndex = candidate.stableCandidateId;
					bestDebugInfo.selectionMode = selectionMode;
				}
			}
		}
		else
		{
			Plane sampledPlane;
			SDominantWaterVolumeSelectionDebugInfo sampledDebugInfo = { 0 };
			const float sampledScore = ScoreWaterVolumeSelectionByScreenSamples(candidates, pPreviousPlane, previousCandidateIndex, sampledPlane, sampledDebugInfo, selectionMode, camera, viewport);
			if (sampledScore > -FLT_MAX)
			{
				sampledDebugInfo.selectionMode = selectionMode;
				outPlane = sampledPlane;
				bestDebugInfo = sampledDebugInfo;
				bestScore = sampledScore;
				found = true;
			}
			else
			{
				sampledDebugInfo.selectionMode = selectionMode;
				bestDebugInfo = sampledDebugInfo;

				// Code Modification - Water Volume Planar Reflection Visibility: Sampled
				// modes must never replace an occluded/missed surface with the nearest volume.
				// That fallback selected water behind opaque rocks and bypassed the visibility contract.
				// End of Code Modification - Water Volume Planar Reflection Visibility
			}
		}
	}

	// Code Modification - Water Volume Planar Reflection Performance: The legacy
	// reflection target is only needed when a visible surface uses a geometrically
	// different plane. Multiple coplanar water volumes can share the selected planar
	// projection without paying a second water reflection generation pass.
	if (found)
	{
		bestDebugInfo.hasSecondaryPlane = false;
		for (const SWaterVolumeSelectionCandidate& candidate : candidates)
		{
			if (!IsSameWaterVolumePlane(candidate.plane, outPlane))
			{
				bestDebugInfo.hasSecondaryPlane = true;
				break;
			}
		}
	}
	// End of Code Modification - Water Volume Planar Reflection Performance

	if (pOutDebugInfo)
		*pOutDebugInfo = bestDebugInfo;

	return found;
}
// End of Code Modification - Water Volume Planar Reflections

bool TryFallbackToPreviousPlane(
	const int32 selectionMode,
	const SFrameData* pPreviousFrameData,
	const Plane& previousPlane,
	Plane& outPlane,
	SDominantWaterVolumeSelectionDebugInfo& outDebugInfo)
{
	// Code Modification - Water Volume Planar Reflection Selection: Mode 0 is meant
	// to keep the nearest-volume planar pass alive independently from the visible
	// water render list. If the global render-node lookup misses for a frame while
	// the camera turns away, keep the last valid plane instead of dropping the planar
	// RT and making the renderer fall back to the cheaper SSR/cubemap path.
	if (selectionMode != eSelectionMode_NearestAlways || !pPreviousFrameData)
		return false;

	outPlane = previousPlane;
	outDebugInfo = SDominantWaterVolumeSelectionDebugInfo();
	outDebugInfo.selectionMode = eSelectionMode_NearestAlways;
	outDebugInfo.candidateIndex = pPreviousFrameData->debugCandidateIndex;
	outDebugInfo.reflectionBlurScale = pPreviousFrameData->reflectionBlurScale;
	outDebugInfo.hasSecondaryPlane = true;
	return true;
	// End of Code Modification - Water Volume Planar Reflection Selection
}
}

