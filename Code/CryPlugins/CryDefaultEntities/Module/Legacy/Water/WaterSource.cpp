// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
#include "StdAfx.h"
#include "WaterSource.h"

#include <Cry3DEngine/I3DEngine.h>

// Code Modification - Ocean Local Simulation Source: Whole file is new.
class CWaterSourceRegistrator : public IEntityRegistrator
{
	virtual void Register() override
	{
		if (gEnv->pEntitySystem->GetClassRegistry()->FindClass("WaterSource") != nullptr)
		{
			// Skip registration of default engine class if the game has overridden it
			CryLog("Skipping registration of default engine entity class WaterSource, overridden by game");
			return;
		}

		// The helper hides native classes from the editor; this one is meant to be placed by hand.
		IEntityClass* pEntityClass = RegisterEntityWithDefaultComponent<CWaterSourceEntity>("WaterSource", "Environment", "Water.bmp");
		if (pEntityClass)
			pEntityClass->SetFlags(pEntityClass->GetFlags() & ~ECLF_INVISIBLE);
	}
};

CWaterSourceRegistrator g_waterSourceRegistrator;

CRYREGISTER_CLASS(CWaterSourceEntity);

CWaterSourceEntity::~CWaterSourceEntity()
{
	RemoveSource();
}

void CWaterSourceEntity::ProcessEvent(const SEntityEvent& event)
{
	CDesignerEntityComponent::ProcessEvent(event);

	switch (event.event)
	{
	// Moving the entity (also while dragging in the editor) moves the spot the water lands on.
	case ENTITY_EVENT_XFORM:
	case ENTITY_EVENT_UNHIDE:
		UpdateSource();
		break;
	case ENTITY_EVENT_HIDE:
	case ENTITY_EVENT_DONE:
		RemoveSource();
		break;
	}
}

Cry::Entity::EventFlags CWaterSourceEntity::GetEventMask() const
{
	return CDesignerEntityComponent::GetEventMask() | ENTITY_EVENT_XFORM | ENTITY_EVENT_HIDE | ENTITY_EVENT_UNHIDE | ENTITY_EVENT_DONE;
}

void CWaterSourceEntity::OnResetState()
{
	UpdateSource();
}

void CWaterSourceEntity::UpdateSource()
{
	if (!gEnv->p3DEngine)
		return;

	if (!m_bActive || m_flowRate <= 0.0f || GetEntity()->IsHidden() || gEnv->IsDedicated())
	{
		RemoveSource();
		return;
	}

	SOceanWaterSourceDesc desc;
	desc.position = GetEntity()->GetWorldPos();
	desc.radius = m_radius;
	desc.flowRate = m_flowRate;
	desc.volumeLimit = m_volumeLimit; // Code Modification - Ocean Local Simulation Source Limit
	gEnv->p3DEngine->SetOceanWaterSource(GetEntityId(), desc);
	m_bRegistered = true;
}

void CWaterSourceEntity::RemoveSource()
{
	if (m_bRegistered && gEnv->p3DEngine)
		gEnv->p3DEngine->RemoveOceanWaterSource(GetEntityId());
	m_bRegistered = false;
}
// End of Code Modification - Ocean Local Simulation Source
