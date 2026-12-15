// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "WaterRippleManager.h"
// Code Modification - Ocean Wetness
#include <CryEntitySystem/IEntity.h>
// End of Code Modification - Ocean Wetness

int CWaterRippleManager::OnEventPhysCollision(const EventPhys* pEvent)
{
	EventPhysCollision* pEventPhysArea = (EventPhysCollision*)pEvent;
	if (!pEventPhysArea)
		return 1;

	// only add nearby hits
	if (pEventPhysArea->idmat[1] == gEnv->pPhysicalWorld->GetWaterMat())
	{
		// Compute the momentum of the object.
		// Clamp the mass so that particles and other "massless" objects still cause ripples.
		const float v = pEventPhysArea->vloc[0].GetLength();
		float fMomentum = v * max(pEventPhysArea->mass[0], 0.025f);

		// Removes small velocity collisions because too many small collisions cause too strong ripples.
		const float velRampMin = 1.0f;
		const float velRampMax = 10.0f;
		const float t = min(1.0f, max(0.0f, (v - velRampMin) / (velRampMax - velRampMin)));
		const float smoothstep = t * t * (3.0f - 2.0f * t);
		fMomentum *= smoothstep;

		if(gEnv->p3DEngine && fMomentum > 0.0f)
		{
			gEnv->p3DEngine->AddWaterRipple(pEventPhysArea->pt, 1.0f, fMomentum);
		}
	}

	return 1;
}

CWaterRippleManager::CWaterRippleManager()
{
}

CWaterRippleManager::~CWaterRippleManager()
{
	Finalize();
}

void CWaterRippleManager::GetMemoryUsage(ICrySizer* pSizer) const
{
	pSizer->AddObject(this, sizeof(*this));
	pSizer->AddObject(m_waterRippleInfos);
}

void CWaterRippleManager::Initialize()
{
	if (gEnv->pPhysicalWorld)
	{
		gEnv->pPhysicalWorld->AddEventClient(EventPhysCollision::id, &OnEventPhysCollision, 1);
	}
}

void CWaterRippleManager::Finalize()
{
	if (gEnv->pPhysicalWorld)
	{
		gEnv->pPhysicalWorld->RemoveEventClient(EventPhysCollision::id, &OnEventPhysCollision, 1);
	}
}

void CWaterRippleManager::OnFrameStart()
{
	m_waterRippleInfos.clear();
}

void CWaterRippleManager::Render(const SRenderingPassInfo& passInfo)
{
	auto* pRenderView = passInfo.GetIRenderView();

	if (pRenderView && passInfo.IsRecursivePass())
	{
		return;
	}

	const float simGridSize = static_cast<float>(SWaterRippleInfo::WaveSimulationGridSize);
	const float simGridRadius = 1.41421356f * 0.5f * simGridSize;
	const float looseSimGridRadius = simGridRadius * 1.5f;
	const float looseSimGridRadius2 = looseSimGridRadius * looseSimGridRadius;
	const Vec3 camPos3D = passInfo.GetCamera().GetPosition();
	// Code Modification - Ocean Interaction Area: Ripples are kept around the simulated area, which can be placed away from the camera.
	const auto* pCVars = Cry3DEngineBase::GetCVars();
	// Code Modification - Ocean Interaction Area Boxes: In mode 0 object wakes only run while the camera is near a
	// placed box; a level without boxes keeps the original path and pays only for this empty check.
	const bool areaActive = pCVars->e_WaterOceanInteraction == 0 && !m_interactionAreas.empty() && SelectActiveArea(camPos3D);
	m_objectWakeCount = 0;
	// End of Code Modification - Ocean Interaction Area Boxes
	// Code Modification - Ocean Local Simulation: A simulated box moves the water itself, so the objects in it push the
	// simulation instead of adding ripple wakes on top of it.
	const bool areaSimulated = areaActive && m_interactionAreas[m_activeAreaIndex].desc.simulateWater;
	if (pCVars->e_WaterOceanInteraction > 0 || (areaActive && !areaSimulated))
		AddObjectWakes(passInfo);
	// End of Code Modification - Ocean Local Simulation
	// Code Modification - Ocean Interaction Area Boxes: Drawn after the wakes so the overlay reports this frame.
	if (pCVars->e_WaterOceanInteractionDebug > 0 && passInfo.IsGeneralPass())
		DrawInteractionAreas(camPos3D);
	// End of Code Modification - Ocean Interaction Area Boxes
	const Vec2 camPos2D = GetInteractionCenter(camPos3D);
	// End of Code Modification - Ocean Interaction Area

	// Code Modification - Ocean Wetness
	AddOceanWetnessActors(passInfo);
	// End of Code Modification - Ocean Wetness

	for (auto& ripple : m_waterRippleInfos)
	{
		// add a ripple which is approximately in the water simulation grid.
		const Vec2 pos2D(ripple.position.x, ripple.position.y);
		if ((pos2D - camPos2D).GetLength2() <= looseSimGridRadius2)
		{
			pRenderView->AddWaterRipple(ripple);
		}
	}
}

// Code Modification - Ocean Interaction Area: Whole functions are new.
Vec2 CWaterRippleManager::GetInteractionCenter(const Vec3& cameraPosition) const
{
	const auto* pCVars = Cry3DEngineBase::GetCVars();
	if (pCVars->e_WaterOceanInteraction == 2)
		return Vec2(pCVars->e_WaterOceanInteractionCenterX, pCVars->e_WaterOceanInteractionCenterY);
	// Code Modification - Ocean Interaction Area Boxes: The active placed box moves the simulation off the camera.
	if (pCVars->e_WaterOceanInteraction == 0 && m_activeAreaIndex >= 0)
		return m_activeAreaCenter;
	// End of Code Modification - Ocean Interaction Area Boxes
	return Vec2(cameraPosition.x, cameraPosition.y);
}

// Collisions with the water only report the moment an object enters it, so an object that keeps moving through the
// surface (a floating crate pushed along, a swimming character, a boat) left no wake. Every frame each moving physical
// object that crosses the water level inside the simulated area adds a disturbance at its waterline, sized by its
// footprint and scaled by its speed; the ripple simulation then propagates it, so the wake follows the object.
void CWaterRippleManager::AddObjectWakes(const SRenderingPassInfo& passInfo)
{
	if (!passInfo.IsGeneralPass() || passInfo.IsRecursivePass() || !gEnv->pPhysicalWorld)
		return;

	const auto* pCVars = Cry3DEngineBase::GetCVars();
	const Vec2 center = GetInteractionCenter(passInfo.GetCamera().GetPosition());
	const float waterLevel = gEnv->p3DEngine->GetWaterLevel();
	if (waterLevel <= WATER_LEVEL_UNKNOWN)
		return;

	const float halfSize = 0.5f * static_cast<float>(SWaterRippleInfo::WaveSimulationGridSize);
	Vec3 boxMin(center.x - halfSize, center.y - halfSize, waterLevel - 10.0f);
	Vec3 boxMax(center.x + halfSize, center.y + halfSize, waterLevel + 10.0f);
	// Code Modification - Ocean Interaction Area Boxes: Only objects inside the placed box leave wakes; its height
	// range replaces the fixed band around the water level.
	if (pCVars->e_WaterOceanInteraction == 0 && m_activeAreaIndex >= 0)
	{
		const AABB& area = m_interactionAreas[m_activeAreaIndex].desc.worldBounds;
		boxMin = Vec3(max(boxMin.x, area.min.x), max(boxMin.y, area.min.y), area.min.z);
		boxMax = Vec3(min(boxMax.x, area.max.x), min(boxMax.y, area.max.y), area.max.z);
		if (boxMin.x >= boxMax.x || boxMin.y >= boxMax.y || waterLevel < boxMin.z || waterLevel > boxMax.z)
			return;
	}
	// End of Code Modification - Ocean Interaction Area Boxes

	IPhysicalEntity** ppEntities = nullptr;
	const int count = gEnv->pPhysicalWorld->GetEntitiesInBox(boxMin, boxMax, ppEntities, ent_rigid | ent_living);
	// The simulation covers WaveSimulationGridSize meters with 256 texels; a ripple scale of 1 spans about 2 texels.
	const float scalePerMeter = 256.0f / (2.0f * static_cast<float>(SWaterRippleInfo::WaveSimulationGridSize));
	// Code Modification - Ocean Local Simulation Controls: The wake strength is a property of the placed box; without
	// a box (the camera or fixed-centre modes) the wakes keep their default strength.
	const float strengthScale = (pCVars->e_WaterOceanInteraction == 0 && m_activeAreaIndex >= 0) ? m_interactionAreas[m_activeAreaIndex].desc.wakeStrength : 1.0f;
	// End of Code Modification - Ocean Local Simulation Controls

	for (int i = 0; i < count && m_waterRippleInfos.size() < SWaterRippleInfo::MaxWaterRipplesInScene; ++i)
	{
		IPhysicalEntity* pEntity = ppEntities[i];
		pe_status_pos statusPos;
		if (!pEntity || !pEntity->GetStatus(&statusPos))
			continue;
		const Vec3 boundsMin = statusPos.pos + statusPos.BBox[0];
		const Vec3 boundsMax = statusPos.pos + statusPos.BBox[1];
		if (boundsMin.z > waterLevel || boundsMax.z < waterLevel)
			continue;

		pe_status_dynamics statusDynamics;
		if (!pEntity->GetStatus(&statusDynamics))
			continue;
		const float speed = Vec2(statusDynamics.v.x, statusDynamics.v.y).GetLength() + 0.5f * fabsf(statusDynamics.v.z);
		if (speed < 0.25f)
			continue;

		const float radius = 0.5f * max(boundsMax.x - boundsMin.x, boundsMax.y - boundsMin.y);
		const float scale = clamp_tpl(radius * scalePerMeter, 1.0f, 24.0f);
		const float strength = min(speed * (0.5f + radius) * strengthScale, 20.0f);
		m_waterRippleInfos.emplace_back(Vec3(statusPos.pos.x, statusPos.pos.y, waterLevel), scale, strength);
		++m_objectWakeCount; // Code Modification - Ocean Interaction Area Boxes: Reported by the debug overlay.
	}
}
// End of Code Modification - Ocean Interaction Area

// Code Modification - Ocean Interaction Area Boxes: Whole functions are new.
// Code Modification - Ocean Local Simulation: The description also carries the local simulation settings.
void CWaterRippleManager::SetInteractionArea(uint32 areaId, const SOceanInteractionAreaDesc& desc)
{
	SOceanInteractionAreaDesc sanitized = desc;
	sanitized.activationDistance = max(desc.activationDistance, 0.0f);
	sanitized.cellSize = max(desc.cellSize, 0.1f);
	// Code Modification - Ocean Local Simulation Controls: The look settings of the box are never negative; the edge
	// keeps the range the border needs (at least a few cells, at most half the box).
	sanitized.edgeBlend = clamp_tpl(desc.edgeBlend, 0.0f, 0.5f);
	sanitized.foamAmount = max(desc.foamAmount, 0.0f);
	sanitized.objectPush = max(desc.objectPush, 0.0f);
	sanitized.flowDetail = max(desc.flowDetail, 0.0f);
	sanitized.frontCurl = max(desc.frontCurl, 0.0f);
	sanitized.wakeStrength = max(desc.wakeStrength, 0.0f);
	// End of Code Modification - Ocean Local Simulation Controls
	for (SInteractionArea& area : m_interactionAreas)
	{
		if (area.id == areaId)
		{
			area.desc = sanitized;
			return;
		}
	}
	m_interactionAreas.push_back({ areaId, sanitized });
}

bool CWaterRippleManager::HasInteractionArea(uint32 areaId) const
{
	for (const SInteractionArea& area : m_interactionAreas)
	{
		if (area.id == areaId)
			return true;
	}
	return false;
}

const SOceanInteractionAreaDesc* CWaterRippleManager::GetActiveSimulationArea(uint32* pAreaId) const
{
	if (Cry3DEngineBase::GetCVars()->e_WaterOceanInteraction != 0 || m_activeAreaIndex < 0 || m_activeAreaIndex >= static_cast<int>(m_interactionAreas.size()))
		return nullptr;
	const SInteractionArea& area = m_interactionAreas[m_activeAreaIndex];
	if (!area.desc.simulateWater)
		return nullptr;
	if (pAreaId)
		*pAreaId = area.id;
	return &area.desc;
}
// End of Code Modification - Ocean Local Simulation

// Code Modification - Ocean Local Simulation Source: Whole functions are new.
void CWaterRippleManager::SetWaterSource(uint32 sourceId, const SOceanWaterSourceDesc& desc)
{
	SOceanWaterSourceDesc sanitized = desc;
	sanitized.radius = max(desc.radius, 0.01f);
	sanitized.flowRate = max(desc.flowRate, 0.0f);
	sanitized.volumeLimit = max(desc.volumeLimit, 0.0f); // Code Modification - Ocean Local Simulation Source Limit
	for (SWaterSource& source : m_waterSources)
	{
		if (source.id == sourceId)
		{
			source.desc = sanitized;
			return;
		}
	}
	m_waterSources.push_back({ sourceId, sanitized });
}

void CWaterRippleManager::RemoveWaterSource(uint32 sourceId)
{
	for (size_t i = 0; i < m_waterSources.size(); ++i)
	{
		if (m_waterSources[i].id == sourceId)
		{
			m_waterSources.erase(m_waterSources.begin() + i);
			return;
		}
	}
}

// Code Modification - Ocean Local Simulation Source Limit: New water in the box, so every source may pour its whole
// volume again.
void CWaterRippleManager::ResetPouredVolumes()
{
	for (SWaterSource& source : m_waterSources)
		source.pouredVolume = 0.0f;
}
// End of Code Modification - Ocean Local Simulation Source Limit
// End of Code Modification - Ocean Local Simulation Source

void CWaterRippleManager::RemoveInteractionArea(uint32 areaId)
{
	for (size_t i = 0; i < m_interactionAreas.size(); ++i)
	{
		if (m_interactionAreas[i].id == areaId)
		{
			m_interactionAreas.erase(m_interactionAreas.begin() + i);
			// The index may now point at another box or past the end; the next frame picks again.
			CryAutoCriticalSectionNoRecursive lock(m_activeAreaLock);
			m_activeAreaIndex = -1;
			return;
		}
	}
}

bool CWaterRippleManager::GetActiveAreaCenter(Vec2& center) const
{
	CryAutoCriticalSectionNoRecursive lock(m_activeAreaLock);
	if (m_activeAreaIndex < 0)
		return false;
	center = m_activeAreaCenter;
	return true;
}

bool CWaterRippleManager::SelectActiveArea(const Vec3& cameraPosition)
{
	int bestIndex = -1;
	float bestDistance2 = FLT_MAX;
	for (size_t i = 0; i < m_interactionAreas.size(); ++i)
	{
		const SInteractionArea& area = m_interactionAreas[i];
		const float distance2 = Distance::Point_AABBSq(cameraPosition, area.desc.worldBounds);
		// Code Modification - Ocean Local Simulation Pause: A distance of 0 keeps the box active from anywhere.
		const bool inRange = area.desc.activationDistance <= 0.0f || distance2 <= sqr(area.desc.activationDistance);
		if (inRange && distance2 < bestDistance2)
		// End of Code Modification - Ocean Local Simulation Pause
		{
			bestIndex = static_cast<int>(i);
			bestDistance2 = distance2;
		}
	}

	Vec2 center(ZERO);
	if (bestIndex >= 0)
	{
		// The simulated square follows the camera like the original, but stays inside the box so its texels are
		// spent on the chosen zone; a box narrower than the square keeps it centred on that axis.
		const AABB& bounds = m_interactionAreas[bestIndex].desc.worldBounds;
		const float halfSize = 0.5f * static_cast<float>(SWaterRippleInfo::WaveSimulationGridSize);
		center.x = (bounds.max.x - bounds.min.x > 2.0f * halfSize)
		           ? clamp_tpl(cameraPosition.x, bounds.min.x + halfSize, bounds.max.x - halfSize)
		           : 0.5f * (bounds.min.x + bounds.max.x);
		center.y = (bounds.max.y - bounds.min.y > 2.0f * halfSize)
		           ? clamp_tpl(cameraPosition.y, bounds.min.y + halfSize, bounds.max.y - halfSize)
		           : 0.5f * (bounds.min.y + bounds.max.y);
	}

	CryAutoCriticalSectionNoRecursive lock(m_activeAreaLock);
	m_activeAreaIndex = bestIndex;
	m_activeAreaCenter = center;
	return bestIndex >= 0;
}

void CWaterRippleManager::DrawInteractionAreas(const Vec3& cameraPosition) const
{
	IRenderAuxGeom* pAuxGeom = gEnv->pRenderer ? gEnv->pRenderer->GetIRenderAuxGeom() : nullptr;
	if (!pAuxGeom)
		return;

	const bool areaMode = Cry3DEngineBase::GetCVars()->e_WaterOceanInteraction == 0;
	for (size_t i = 0; i < m_interactionAreas.size(); ++i)
	{
		const bool active = areaMode && static_cast<int>(i) == m_activeAreaIndex;
		pAuxGeom->DrawAABB(m_interactionAreas[i].desc.worldBounds, false, active ? ColorB(40, 255, 80) : ColorB(160, 160, 160), eBBD_Faceted);
	}

	// The square the ripple texture covers this frame, drawn flat on the water.
	const float waterLevel = gEnv->p3DEngine->GetWaterLevel();
	if (waterLevel > WATER_LEVEL_UNKNOWN)
	{
		const Vec2 center = GetInteractionCenter(cameraPosition);
		const float halfSize = 0.5f * static_cast<float>(SWaterRippleInfo::WaveSimulationGridSize);
		const AABB square(Vec3(center.x - halfSize, center.y - halfSize, waterLevel - 0.05f), Vec3(center.x + halfSize, center.y + halfSize, waterLevel + 0.05f));
		pAuxGeom->DrawAABB(square, false, ColorB(40, 200, 255), eBBD_Faceted);
	}

	const float color[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	const int mode = Cry3DEngineBase::GetCVars()->e_WaterOceanInteraction;
	const uint32 activeId = (areaMode && m_activeAreaIndex >= 0) ? m_interactionAreas[m_activeAreaIndex].id : 0;
	IRenderAuxText::Draw2dLabel(8.0f, 40.0f, 1.6f, color, false, "Ocean interaction: mode %d, boxes %d, active box %s, object wakes %d",
	                            mode, static_cast<int>(m_interactionAreas.size()), activeId ? "yes" : "no", m_objectWakeCount);
}
// End of Code Modification - Ocean Interaction Area Boxes

void CWaterRippleManager::AddWaterRipple(const Vec3 position, float scale, float strength)
{
	if (m_waterRippleInfos.size() < SWaterRippleInfo::MaxWaterRipplesInScene)
	{
		m_waterRippleInfos.emplace_back(position, scale, strength);
	}
}

// Code Modification - Ocean Wetness: Whole function is new.
void CWaterRippleManager::AddOceanWetnessActors(const SRenderingPassInfo& passInfo)
{
	if (!m_pOceanWetnessCVar)
		m_pOceanWetnessCVar = gEnv->pConsole->GetCVar("r_OceanWetness");
	if (!m_pOceanWetnessCVar || m_pOceanWetnessCVar->GetIVal() <= 0)
	{
		for (SWetnessSlot& slot : m_wetnessSlots)
			slot = SWetnessSlot();
		return;
	}

	IRenderView* pRenderView = passInfo.GetIRenderView();
	if (!pRenderView || !passInfo.IsGeneralPass() || passInfo.IsRecursivePass() || !gEnv->pPhysicalWorld)
		return;

	// Characters and objects this far from the camera, horizontally, show their wet surfaces.
	const float kRadius = 40.0f;
	// Objects bigger than this (cliffs, piers, buildings) never travel; they stay with the wetness of the place.
	const float kMaxObjectSize = 30.0f;
	// Objects whose bottom is lower than this above the calm water can be reached by the waves; they keep a slot that
	// gathers their own wetness, so it is already there when they are lifted, whatever happens between frames.
	const float kReachAboveWater = 3.0f;
	// An object counts as moved once it is this far from where it took its slot.
	const float kMoveTolerance = 0.02f;
	// Must match the object drying speed of the renderer (OceanWetness.cpp): a slot is kept until the object dried.
	const float kObjectDryingSpeed = 0.02f;
	// A new owner's start is sent this long, so frames the renderer skips (shaders still compiling) cannot lose it.
	const float kStartResendTime = 3.0f;
	// A slot whose owner was not found for this long may go to another object (other viewports may miss it meanwhile).
	const float kSlotUnseenTime = 2.0f;

	const Vec3 cameraPos = passInfo.GetCamera().GetPosition();
	const float waterLevel = gEnv->p3DEngine->GetWaterLevel();
	const float now = gEnv->pTimer->GetCurrTime();
	const int frameId = passInfo.GetFrameID();
	// Horizontal around the camera; vertically from below the water to well above it, so an editor camera high above
	// the shore still sees the objects at the waterline, and lifted objects stay found.
	const AABB area(Vec3(cameraPos.x - kRadius, cameraPos.y - kRadius, min(waterLevel, cameraPos.z) - kRadius),
	                Vec3(cameraPos.x + kRadius, cameraPos.y + kRadius, max(waterLevel, cameraPos.z) + kRadius));

	struct SCandidate
	{
		uint64 key;
		AABB   bounds;
		float  distance2;
		bool   bCharacter;
		bool   bInReach;
	};
	std::vector<SCandidate> candidates;
	candidates.reserve(64);

	const auto findSlot = [this](uint64 key)
	{
		for (int s = 0; s < SOceanWetnessActor::MaxActors; ++s)
		{
			if (m_wetnessSlots[s].key == key)
				return s;
		}
		return -1;
	};
	const auto addCandidate = [&](uint64 key, const AABB& bounds, bool bCharacter)
	{
		for (const SCandidate& other : candidates)
		{
			if (other.key == key) // An entity can be found both by its physics and by its render node.
				return;
		}
		const bool bInReach = bounds.min.z <= waterLevel + kReachAboveWater;
		if (!bCharacter)
		{
			const Vec3 size = bounds.GetSize();
			if (max(max(size.x, size.y), size.z) > kMaxObjectSize)
				return;
			// Objects out of reach are only followed while they carry wetness.
			if (!bInReach && findSlot(key) < 0)
				return;
		}
		const Vec2 offset(bounds.GetCenter().x - cameraPos.x, bounds.GetCenter().y - cameraPos.y);
		candidates.push_back({ key, bounds, offset.GetLength2(), bCharacter, bInReach });
	};

	// Characters and physical entities (objects picked up, pushed or thrown).
	IPhysicalEntity** ppEntities = nullptr;
	const int count = gEnv->pPhysicalWorld->GetEntitiesInBox(area.min, area.max, ppEntities, ent_sleeping_rigid | ent_rigid | ent_living);
	for (int i = 0; i < count; ++i)
	{
		IPhysicalEntity* pPhysics = ppEntities[i];
		IEntity* pEntity = pPhysics ? static_cast<IEntity*>(pPhysics->GetForeignData(PHYS_FOREIGN_ID_ENTITY)) : nullptr;
		if (!pEntity)
			continue;
		AABB bounds;
		pEntity->GetWorldBounds(bounds);
		if (bounds.IsReset() || bounds.IsEmpty())
			continue;
		// Entity ids and render node addresses never collide: the top bit marks entities.
		addCandidate((uint64(1) << 63) | uint64(pEntity->GetId()), bounds, pPhysics->GetType() == PE_LIVING);
	}

	// Brushes and props placed as entities (static meshes), read from the 3D engine so meshes without collision or with
	// static physics are found as well. A prop is keyed by its entity, a brush by its node (an editor move keeps it).
	std::vector<IRenderNode*> nodes;
	for (const EERType type : { eERType_Brush, eERType_MovableBrush })
	{
		const uint32 nodeCount = gEnv->p3DEngine->GetObjectsByTypeInBox(type, area, nullptr);
		if (nodeCount == 0)
			continue;
		nodes.assign(nodeCount, nullptr);
		const uint32 found = gEnv->p3DEngine->GetObjectsByTypeInBox(type, area, nodes.data());
		for (uint32 i = 0; i < min(found, nodeCount); ++i)
		{
			IRenderNode* pNode = nodes[i];
			if (!pNode)
				continue;
			const AABB bounds = pNode->GetBBox();
			if (bounds.IsReset() || bounds.IsEmpty())
				continue;
			const IEntity* pOwner = pNode->GetOwnerEntity();
			addCandidate(pOwner ? (uint64(1) << 63) | uint64(pOwner->GetId()) : uint64(UINT_PTR(pNode)), bounds, false);
		}
	}

	// Characters first, then objects that already carry wetness, then the nearest.
	std::sort(candidates.begin(), candidates.end(), [&](const SCandidate& a, const SCandidate& b)
	{
		if (a.bCharacter != b.bCharacter)
			return a.bCharacter;
		const bool aOwns = findSlot(a.key) >= 0;
		const bool bOwns = findSlot(b.key) >= 0;
		if (aOwns != bOwns)
			return aOwns;
		return a.distance2 < b.distance2;
	});

	// Objects out of reach give their slot back once their wetness has dried.
	for (SWetnessSlot& slot : m_wetnessSlots)
	{
		if (slot.key && !slot.bCharacter && now - slot.lastInReachTime > slot.lifetime)
			slot = SWetnessSlot();
	}

	int sent = 0;
	for (const SCandidate& candidate : candidates)
	{
		if (sent >= SOceanWetnessActor::MaxActors)
			break;

		int slotIndex = findSlot(candidate.key);
		if (slotIndex < 0)
		{
			// A free slot, else the one unseen for the longest time, if it was unseen long enough.
			for (int s = 0; s < SOceanWetnessActor::MaxActors; ++s)
			{
				const SWetnessSlot& slot = m_wetnessSlots[s];
				if (slot.key == 0)
				{
					slotIndex = s;
					break;
				}
				if (slot.lastFrame == frameId || now - slot.lastSeenTime < kSlotUnseenTime)
					continue;
				if (slotIndex < 0 || slot.lastSeenTime < m_wetnessSlots[slotIndex].lastSeenTime)
					slotIndex = s;
			}
			if (slotIndex < 0)
				continue;
			SWetnessSlot& newSlot = m_wetnessSlots[slotIndex];
			newSlot = SWetnessSlot();
			newSlot.key = candidate.key;
			newSlot.bCharacter = candidate.bCharacter;
			// A new object starts with the wetness the place already has under it.
			newSlot.start = candidate.bCharacter ? SOceanWetnessActor::eStart_Dry : SOceanWetnessActor::eStart_FromWorld;
			newSlot.startUntil = now + kStartResendTime;
			newSlot.anchor = candidate.bounds;
			newSlot.lastInReachTime = now;
		}

		SWetnessSlot& slot = m_wetnessSlots[slotIndex];
		slot.lastFrame = frameId;
		slot.lastSeenTime = now;
		if (!slot.bCharacter)
		{
			if (candidate.bInReach)
				slot.lastInReachTime = now;
			if (!slot.bDisplaced)
				slot.bDisplaced = !IsEquivalent(slot.anchor.min, candidate.bounds.min, kMoveTolerance) || !IsEquivalent(slot.anchor.max, candidate.bounds.max, kMoveTolerance);
			// Kept until even its top could have dried, plus a margin.
			slot.lifetime = (candidate.bounds.GetSize().z + 0.5f) / kObjectDryingSpeed + 10.0f;
		}
		if (slot.start != SOceanWetnessActor::eStart_Keep && now > slot.startUntil)
			slot.start = SOceanWetnessActor::eStart_Keep;

		SOceanWetnessActor actor;
		actor.boundsMin = candidate.bounds.min;
		actor.boundsMax = candidate.bounds.max;
		actor.previousMin = slot.anchor.IsReset() ? candidate.bounds.min : slot.anchor.min;
		actor.previousMax = slot.anchor.IsReset() ? candidate.bounds.max : slot.anchor.max;
		actor.slot = slotIndex;
		actor.start = slot.start;
		actor.bCharacter = candidate.bCharacter;
		actor.bDisplaced = slot.bDisplaced;
		// Code Modification - Ocean Wetness Object Ground: Highest terrain at the corners and centre of the bounds.
		if (!candidate.bCharacter)
		{
			if (const CTerrain* pTerrain = Cry3DEngineBase::GetTerrain())
			{
				const AABB& b = candidate.bounds;
				const Vec2 points[5] = { Vec2(b.min.x, b.min.y), Vec2(b.max.x, b.min.y), Vec2(b.min.x, b.max.y), Vec2(b.max.x, b.max.y), Vec2(b.GetCenter()) };
				for (const Vec2& p : points)
					actor.groundHeight = max(actor.groundHeight, pTerrain->GetZApr(p.x, p.y));
			}
		}
		// End of Code Modification - Ocean Wetness Object Ground
		pRenderView->AddOceanWetnessActor(actor);
		++sent;
	}
}
// End of Code Modification - Ocean Wetness
