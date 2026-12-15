// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
#include "StdAfx.h"
#include "WaterInteractionArea.h"

#include <Cry3DEngine/I3DEngine.h>

// Code Modification - Ocean Interaction Area Boxes: Whole file is new.
class CWaterInteractionAreaRegistrator : public IEntityRegistrator
{
	virtual void Register() override
	{
		if (gEnv->pEntitySystem->GetClassRegistry()->FindClass("WaterInteractionArea") != nullptr)
		{
			// Skip registration of default engine class if the game has overridden it
			CryLog("Skipping registration of default engine entity class WaterInteractionArea, overridden by game");
			return;
		}

		// Code Modification - Ocean Interaction Area Component: New boxes are placed as the Water Interaction Area
		// component, so this class stays hidden from the editor lists; it still loads saved levels and spawns by name.
		RegisterEntityWithDefaultComponent<CWaterInteractionAreaEntity>("WaterInteractionArea", "Environment", "VVVArea.bmp");
		// End of Code Modification - Ocean Interaction Area Component
	}
};

CWaterInteractionAreaRegistrator g_waterInteractionAreaRegistrator;

CRYREGISTER_CLASS(CWaterInteractionAreaEntity);


CWaterInteractionAreaEntity::~CWaterInteractionAreaEntity()
{
	RemoveArea();
}

void CWaterInteractionAreaEntity::ProcessEvent(const SEntityEvent& event)
{
	CDesignerEntityComponent::ProcessEvent(event);

	switch (event.event)
	{
	// Moving or scaling the entity (also while dragging in the editor) moves the box.
	case ENTITY_EVENT_XFORM:
	case ENTITY_EVENT_UNHIDE:
		UpdateArea();
		break;
	case ENTITY_EVENT_HIDE:
	case ENTITY_EVENT_DONE:
		RemoveArea();
		break;
	}
}

Cry::Entity::EventFlags CWaterInteractionAreaEntity::GetEventMask() const
{
	return CDesignerEntityComponent::GetEventMask() | ENTITY_EVENT_XFORM | ENTITY_EVENT_HIDE | ENTITY_EVENT_UNHIDE | ENTITY_EVENT_DONE;
}

// Code Modification - Ocean Interaction Area Component: The properties are shared with the component.
void CWaterInteractionAreaEntity::SerializeProperties(Serialization::IArchive& archive)
{
	m_settings.Serialize(archive);
	if (archive.isInput())
		OnResetState();
}
// End of Code Modification - Ocean Interaction Area Component

void CWaterInteractionAreaEntity::OnResetState()
{
	// The local bounds make the editor select and outline the whole box.
	const Vec3 halfSize = 0.5f * m_settings.boxSize; // Code Modification - Ocean Interaction Area Component
	GetEntity()->SetLocalBounds(AABB(-halfSize, halfSize), true);
	UpdateArea();
}

void CWaterInteractionAreaEntity::UpdateArea()
{
	if (!gEnv->p3DEngine)
		return;

	if (!m_settings.active || GetEntity()->IsHidden() || gEnv->IsDedicated())
	{
		RemoveArea();
		return;
	}

	// World bounds include the entity scale; a rotated box uses its axis-aligned extent because the simulated ripple
	// grid itself is axis-aligned.
	AABB worldBounds;
	GetEntity()->GetWorldBounds(worldBounds);
	// Code Modification - Ocean Interaction Area Component: The description is filled by the settings shared with the component.
	SOceanInteractionAreaDesc desc;
	m_settings.FillDesc(desc, worldBounds, GetEntity()->GetWorldTM());
	gEnv->p3DEngine->SetOceanInteractionArea(GetEntityId(), desc);
	// End of Code Modification - Ocean Interaction Area Component
	m_bRegistered = true;
}

void CWaterInteractionAreaEntity::RemoveArea()
{
	if (m_bRegistered && gEnv->p3DEngine)
		gEnv->p3DEngine->RemoveOceanInteractionArea(GetEntityId());
	m_bRegistered = false;
}
// End of Code Modification - Ocean Interaction Area Boxes
