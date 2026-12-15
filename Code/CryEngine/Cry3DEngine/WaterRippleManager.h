// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once


class CWaterRippleManager final
{
public:
	static int32 OnEventPhysCollision(const EventPhys* pEvent);

public:
	CWaterRippleManager();
	~CWaterRippleManager();

	void GetMemoryUsage(ICrySizer* pSizer) const;

	void Initialize();

	void Finalize();

	void OnFrameStart();

	void Render(const SRenderingPassInfo& passInfo);

	void AddWaterRipple(const Vec3 position, float scale, float strength);

	// Code Modification - Ocean Interaction Area: Centre of the simulated ripple area (the camera, a fixed point placed
	// with CVars, or a placed area box).
	Vec2 GetInteractionCenter(const Vec3& cameraPosition) const;

	// Boxes placed in the level (one per entity). Main thread only.
	// Code Modification - Ocean Local Simulation: The description also carries the local simulation settings.
	void SetInteractionArea(uint32 areaId, const SOceanInteractionAreaDesc& desc);
	// End of Code Modification - Ocean Local Simulation
	void RemoveInteractionArea(uint32 areaId);
	// Centre picked for the latest frame; read by the renderer on its own thread.
	bool GetActiveAreaCenter(Vec2& center) const;
	// End of Code Modification - Ocean Interaction Area

	// Code Modification - Ocean Local Simulation: The box picked for the latest frame when it asks for a local water
	// simulation (main thread only); null otherwise, so the ocean runs no simulation work.
	const SOceanInteractionAreaDesc* GetActiveSimulationArea(uint32* pAreaId = nullptr) const;
	bool HasInteractionArea(uint32 areaId) const;
	// End of Code Modification - Ocean Local Simulation

	// Code Modification - Ocean Local Simulation Source: Water sources placed in the level (one per entity), read by
	// the simulated box that contains them. Main thread only.
	struct SWaterSource
	{
		uint32                id;
		SOceanWaterSourceDesc desc;
		float                 pouredVolume = 0.0f; //!< Code Modification - Ocean Local Simulation Source Limit: Water poured into the current simulation (m^3).
	};
	void SetWaterSource(uint32 sourceId, const SOceanWaterSourceDesc& desc);
	void RemoveWaterSource(uint32 sourceId);
	const std::vector<SWaterSource>& GetWaterSources() const { return m_waterSources; }
	// Code Modification - Ocean Local Simulation Source Limit: The simulated box counts what each source pours and
	// starts the count again when its water starts again.
	std::vector<SWaterSource>& GetWaterSourcesForUpdate() { return m_waterSources; }
	void ResetPouredVolumes();
	// End of Code Modification - Ocean Local Simulation Source Limit
	// End of Code Modification - Ocean Local Simulation Source

private:
	// Code Modification - Ocean Interaction Area: Wakes of physical objects that move through the water surface inside the area.
	void AddObjectWakes(const SRenderingPassInfo& passInfo);
	// End of Code Modification - Ocean Interaction Area
	// Code Modification - Ocean Interaction Area Boxes: Picks the placed box nearest to the camera inside its
	// activation distance, so nothing runs while the camera is away from every box.
	bool SelectActiveArea(const Vec3& cameraPosition);
	void DrawInteractionAreas(const Vec3& cameraPosition) const;

	struct SInteractionArea
	{
		uint32 id;
		// Code Modification - Ocean Local Simulation: Bounds, activation distance and local simulation settings.
		SOceanInteractionAreaDesc desc;
		// End of Code Modification - Ocean Local Simulation
	};
	std::vector<SInteractionArea>       m_interactionAreas;
	int                                 m_activeAreaIndex = -1;
	Vec2                                m_activeAreaCenter = Vec2(ZERO);
	int                                 m_objectWakeCount = 0;
	mutable CryCriticalSectionNonRecursive m_activeAreaLock;
	// End of Code Modification - Ocean Interaction Area Boxes

	// Code Modification - Ocean Wetness: Characters near the camera, and objects moved after the water reached them, keep
	// a renderer slot that holds their wet level, so it follows them, also through a teleport. Only runs while
	// r_OceanWetness is on.
	void AddOceanWetnessActors(const SRenderingPassInfo& passInfo);
	struct SWetnessSlot
	{
		uint64 key = 0;                      // Entity id (characters and entities) or render node address (brushes).
		int    lastFrame = -1;               // Last frame it was sent.
		float  lastSeenTime = 0;             // Last time a pass found it.
		float  lastInReachTime = 0;          // Objects: last time the water could reach them; the slot is kept until they dried.
		float  lifetime = 0;                 // Objects: how long the slot is kept out of reach, from the object's height.
		float  startUntil = 0;               // The start below is sent until this time, so a frame the renderer skips cannot lose it.
		uint8  start = 0;                    // SOceanWetnessActor::EStart of the new owner.
		AABB   anchor = AABB(AABB::RESET);   // Objects: bounds when the slot was taken.
		bool   bDisplaced = false;           // Objects: moved since the slot was taken.
		bool   bCharacter = false;
	};
	SWetnessSlot m_wetnessSlots[SOceanWetnessActor::MaxActors];
	ICVar*                                            m_pOceanWetnessCVar = nullptr;
	// End of Code Modification - Ocean Wetness
	std::vector<SWaterRippleInfo> m_waterRippleInfos;
	std::vector<SWaterSource>     m_waterSources; // Code Modification - Ocean Local Simulation Source
};
