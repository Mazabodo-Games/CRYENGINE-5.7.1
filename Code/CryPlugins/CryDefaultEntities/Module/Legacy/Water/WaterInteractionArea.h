// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
#pragma once

// Code Modification - Ocean Interaction Area Boxes: Whole file is new.
#include "Legacy/Helpers/DesignerEntityComponent.h"

#include <CrySerialization/Math.h>

// Code Modification - Ocean Interaction Area Component: The mode list and every property now live in
// SWaterInteractionAreaSettings, shared with the component, so both save the same names.
#include "DefaultComponents/Effects/WaterInteractionAreaComponent.h"
// End of Code Modification - Ocean Interaction Area Component

////////////////////////////////////////////////////////
// Box placed in the level that decides where the ocean ripple simulation runs. Its Water Mode decides whether the water
// inside only ripples or becomes a shallow-water simulation that collides with the terrain and the static objects. While the camera is within the
// activation distance of the box, the simulated ripple square follows the camera inside it and moving physical
// objects inside it leave wakes; far from every box nothing extra runs. Its size is BoxSize times the entity scale,
// so it can be resized with the scale gizmo or the properties.
////////////////////////////////////////////////////////
class CWaterInteractionAreaEntity final
	: public CDesignerEntityComponent<>
	, public IEntityPropertyGroup
{
	CRY_ENTITY_COMPONENT_INTERFACE_AND_CLASS_GUID(CWaterInteractionAreaEntity, "WaterInteractionArea", "6f0c2d8e-4b5a-4c1e-9a77-3d2b8e51f0a4"_cry_guid);

public:
	virtual ~CWaterInteractionAreaEntity();

	// CDesignerEntityComponent
	virtual void                    ProcessEvent(const SEntityEvent& event) override;
	virtual Cry::Entity::EventFlags GetEventMask() const override;
	virtual IEntityPropertyGroup*   GetPropertyGroup() final { return this; }
	virtual void                    OnResetState() override;
	// ~CDesignerEntityComponent

	// IEntityPropertyGroup
	virtual const char* GetLabel() const override { return "WaterInteractionArea Properties"; }

	// Code Modification - Ocean Local Simulation Water Mode: Defined in the .cpp, next to the names of the modes.
	virtual void SerializeProperties(Serialization::IArchive& archive) override;
	// End of Code Modification - Ocean Local Simulation Water Mode
	// ~IEntityPropertyGroup

private:
	void UpdateArea();
	void RemoveArea();

	// Code Modification - Ocean Interaction Area Component: Same properties and saved names as the component.
	SWaterInteractionAreaSettings m_settings;
	// End of Code Modification - Ocean Interaction Area Component
	bool  m_bRegistered = false;
};
// End of Code Modification - Ocean Interaction Area Boxes
