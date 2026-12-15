// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
#pragma once

// Code Modification - Ocean Local Simulation Source: Whole file is new.
#include "Legacy/Helpers/DesignerEntityComponent.h"

////////////////////////////////////////////////////////
// Point placed inside a WaterInteractionArea box with Simulate Water that pours water into the simulation: a pipe, a
// spring or a tap filling a pool, or water falling from a higher pool. The water lands on the ground or the water below
// the entity and spreads from there, so a box of water of its own can be filled from anywhere inside it, not only
// through its inflow side. It only pours while its box runs on the GPU near the camera. The falling stream itself is
// not drawn; place a particle effect at the same spot for it.
////////////////////////////////////////////////////////
class CWaterSourceEntity final
	: public CDesignerEntityComponent<>
	, public IEntityPropertyGroup
{
	CRY_ENTITY_COMPONENT_INTERFACE_AND_CLASS_GUID(CWaterSourceEntity, "WaterSource", "b7e2a4c1-5d3f-4e8a-9c61-2f8d0a7b3e15"_cry_guid);

public:
	virtual ~CWaterSourceEntity();

	// CDesignerEntityComponent
	virtual void                    ProcessEvent(const SEntityEvent& event) override;
	virtual Cry::Entity::EventFlags GetEventMask() const override;
	virtual IEntityPropertyGroup*   GetPropertyGroup() final { return this; }
	virtual void                    OnResetState() override;
	// ~CDesignerEntityComponent

	// IEntityPropertyGroup
	virtual const char* GetLabel() const override { return "WaterSource Properties"; }

	virtual void SerializeProperties(Serialization::IArchive& archive) override
	{
		archive(m_bActive, "Active", "Active");
		archive(m_flowRate, "FlowRate", "Flow Rate");
		archive.doc("Water poured per second, in cubic meters (0.001 is one liter per second, 0.25 a large pipe)");
		archive(m_radius, "Radius", "Radius");
		archive.doc("Radius in meters of the spot the water lands on; never smaller than one simulation cell");
		// Code Modification - Ocean Local Simulation Source Limit: Fill a pool and leave it full.
		archive(m_volumeLimit, "VolumeLimit", "Volume Limit");
		archive.doc("Total water poured before the source stops, in cubic meters (a 4 x 4 m pool 0.5 m deep holds 8); 0 = pours without end. The count starts again when the water of the box starts again or the source is switched off and on");
		// End of Code Modification - Ocean Local Simulation Source Limit

		if (archive.isInput())
		{
			m_flowRate = max(m_flowRate, 0.0f);
			m_radius = max(m_radius, 0.01f);
			m_volumeLimit = max(m_volumeLimit, 0.0f); // Code Modification - Ocean Local Simulation Source Limit
			OnResetState();
		}
	}
	// ~IEntityPropertyGroup

private:
	void UpdateSource();
	void RemoveSource();

	bool  m_bActive = true;
	float m_flowRate = 0.25f;
	float m_radius = 0.25f;
	float m_volumeLimit = 0.0f; // Code Modification - Ocean Local Simulation Source Limit: No limit by default.
	bool  m_bRegistered = false;
};
// End of Code Modification - Ocean Local Simulation Source
