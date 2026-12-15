// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
#include "StdAfx.h"
#include "WaterInteractionAreaComponent.h"

#include <Cry3DEngine/I3DEngine.h>
#include <CryRenderer/IRenderAuxGeom.h>
#include <CrySerialization/Enum.h>

// Code Modification - Ocean Interaction Area Component: Whole file is new.
// The names shown in the mode list, in order.
SERIALIZATION_ENUM_BEGIN(EWaterAreaMode, "WaterAreaMode")
SERIALIZATION_ENUM(EWaterAreaMode::Ripples, "Ripples", "Ripples")
SERIALIZATION_ENUM(EWaterAreaMode::Ocean, "Ocean", "Ocean")
SERIALIZATION_ENUM(EWaterAreaMode::River, "River", "River")
SERIALIZATION_ENUM(EWaterAreaMode::Pool, "Pool", "Pool")
SERIALIZATION_ENUM_END()

void SWaterInteractionAreaSettings::Serialize(Serialization::IArchive& archive)
{
	archive(active, "Active", "Active");
	archive(boxSize, "BoxSize", "Box Size");
	archive.doc("Size of the box in meters before the entity scale; center it on the water surface");
	archive(activationDistance, "ActivationDistance", "Activation Distance");
	archive.doc("How far the camera may be from the box before it stops simulating; 0 = no limit. Beyond it an Ocean box shows the plain sea again, a River or Pool box keeps showing its water as it was");

	const bool hasMode = archive(mode, "WaterMode", "Water Mode");
	archive.doc("Ripples: only ripples and wakes on the ocean surface. Ocean: the ocean inside the box becomes simulated shallow water "
	            "that runs up the ground. River: water of its own enters through the back side of the box and flows along the "
	            "entity's forward axis (rivers, stairs, falls). Pool: water of its own with no inflow, filled only by water sources");
	if (archive.isInput() && !hasMode && !archive.isEdit())
	{
		// Levels saved before the mode list stored two checkboxes; translate them so those boxes keep their behavior.
		bool simulateWater = true;
		bool independentWater = false;
		archive(simulateWater, "SimulateWater");
		archive(independentWater, "IndependentWater");
		mode = !simulateWater ? EWaterAreaMode::Ripples : (independentWater ? EWaterAreaMode::River : EWaterAreaMode::Ocean);
	}

	// Saving writes every property, so switching the mode back restores the values set before; the editor panel hides
	// those the selected mode does not use.
	const bool showAll = !archive.isEdit();
	const bool simulated = mode != EWaterAreaMode::Ripples;
	if (showAll || simulated)
	{
		archive(cellSize, "CellSize", "Cell Size");
		archive.doc("Size of a simulation cell in meters; large boxes use coarser cells so no side exceeds 1024 cells (256 with the CPU solver)");
		archive(groundFromCollision, "GroundFromCollision", "Ground From Collision");
		archive.doc("Builds the ground of the simulation from the physics proxies (simplified collision meshes) only; off uses the visible meshes of the solid objects plus the collision of objects without a visible mesh");
		archive(onlyWhenVisible, "OnlyWhenVisible", "Only When Visible");
		archive.doc("Pauses the simulation while the box is outside the view; its water stays as it was and continues when the box is seen again");
	}
	if (showAll || mode == EWaterAreaMode::River)
	{
		archive(inflowDepth, "InflowDepth", "Inflow Depth");
		archive.doc("Depth in meters of the water entering through the back side of the box, above the lowest ground of that side; 0 means no inflow");
		archive(inflowSpeed, "InflowSpeed", "Inflow Speed");
		archive.doc("Speed in meters per second of the water entering the box");
	}
	if (showAll || mode == EWaterAreaMode::Ocean)
	{
		archive(edgeBlend, "EdgeBlend", "Edge Blend");
		archive.doc("Fraction of the box on each side where the ocean outside drives the water and blends with it (0 to 0.5)");
	}
	if (showAll || simulated)
	{
		archive(foamAmount, "FoamAmount", "Foam Amount");
		archive.doc("Scale of the foam of breaking fronts, falls and fast shallow flow; 0 = no foam");
		archive(objectPush, "ObjectPush", "Object Push");
		archive.doc("How strongly moving physical objects push the water; 0 = they pass through it and are not searched for");
		archive(flowDetail, "FlowDetail", "Flow Detail");
		archive.doc("Strength of the ripples and foam dragged along the flow of the water; 0 = static detail");
		archive(frontCurl, "FrontCurl", "Front Curl");
		archive.doc("How far the crest of a steep, fast front curls over its face, relative to the front height; 0 = plain surface");
	}
	if (showAll || !simulated)
	{
		archive(wakeStrength, "WakeStrength", "Wake Strength");
		archive.doc("Strength of the wakes moving objects leave in the ripples (0 to 4)");
	}

	if (archive.isInput())
	{
		boxSize = Vec3(max(boxSize.x, 0.1f), max(boxSize.y, 0.1f), max(boxSize.z, 0.1f));
		activationDistance = max(activationDistance, 0.0f);
		cellSize = max(cellSize, 0.05f); // Avoids a degenerate grid.
		inflowDepth = max(inflowDepth, 0.0f);
		inflowSpeed = max(inflowSpeed, 0.0f);
		edgeBlend = clamp_tpl(edgeBlend, 0.0f, 0.5f);
		foamAmount = max(foamAmount, 0.0f);
		objectPush = max(objectPush, 0.0f);
		flowDetail = max(flowDetail, 0.0f);
		frontCurl = max(frontCurl, 0.0f);
		wakeStrength = clamp_tpl(wakeStrength, 0.0f, 4.0f);
	}
}

void SWaterInteractionAreaSettings::FillDesc(SOceanInteractionAreaDesc& desc, const AABB& worldBounds, const Matrix34& worldTM) const
{
	// A rotated box uses its axis-aligned extent because the simulated grid itself is axis-aligned.
	desc.worldBounds = worldBounds;
	desc.activationDistance = activationDistance;
	desc.onlyWhenVisible = onlyWhenVisible;
	// The mode decides which solver runs and where its water comes from.
	desc.simulateWater = mode != EWaterAreaMode::Ripples;
	desc.cellSize = cellSize;
	desc.groundFromCollision = groundFromCollision;
	desc.independentWater = mode == EWaterAreaMode::River || mode == EWaterAreaMode::Pool;
	// The entity's forward axis aims the river, so it is turned with the rotate gizmo.
	const Vec3 forward = worldTM.GetColumn1();
	desc.flowDirection = Vec2(forward.x, forward.y).GetNormalizedSafe(Vec2(0.0f, 1.0f));
	// A pool fills only from its sources.
	desc.inflowDepth = mode == EWaterAreaMode::Pool ? 0.0f : inflowDepth;
	desc.inflowSpeed = inflowSpeed;
	desc.edgeBlend = edgeBlend;
	desc.foamAmount = foamAmount;
	desc.objectPush = objectPush;
	desc.flowDetail = flowDetail;
	desc.frontCurl = frontCurl;
	desc.wakeStrength = wakeStrength;
}

namespace Cry
{
namespace DefaultComponents
{
void CWaterInteractionAreaComponent::Register(Schematyc::CEnvRegistrationScope& componentScope)
{
	{
		auto pFunction = SCHEMATYC_MAKE_ENV_FUNCTION(&CWaterInteractionAreaComponent::SetActive, "{3C0E6B2F-8D1A-4F57-9E2B-6A4D7C81F035}"_cry_guid, "SetActive");
		pFunction->SetDescription("Turns the water box on or off");
		pFunction->SetFlags({ Schematyc::EEnvFunctionFlags::Member, Schematyc::EEnvFunctionFlags::Construction });
		pFunction->BindInput(1, 'act', "Active");
		componentScope.Register(pFunction);
	}
	{
		auto pFunction = SCHEMATYC_MAKE_ENV_FUNCTION(&CWaterInteractionAreaComponent::IsActive, "{9A57D4E8-1B63-4C2F-8E0D-52F3A6B9C714}"_cry_guid, "IsActive");
		pFunction->SetDescription("Returns whether the water box is on");
		pFunction->SetFlags({ Schematyc::EEnvFunctionFlags::Member, Schematyc::EEnvFunctionFlags::Construction });
		pFunction->BindOutput(0, 'act', "Active");
		componentScope.Register(pFunction);
	}
}

CWaterInteractionAreaComponent::~CWaterInteractionAreaComponent()
{
	RemoveArea();
}

void CWaterInteractionAreaComponent::Initialize()
{
	UpdateArea();
}

void CWaterInteractionAreaComponent::ProcessEvent(const SEntityEvent& event)
{
	switch (event.event)
	{
	// Moving, scaling or editing the box (also while dragging in the editor) moves and resizes it.
	case ENTITY_EVENT_XFORM:
	case ENTITY_EVENT_UNHIDE:
	case ENTITY_EVENT_COMPONENT_PROPERTY_CHANGED:
	case ENTITY_EVENT_RESET:
		UpdateArea();
		break;
	case ENTITY_EVENT_HIDE:
	case ENTITY_EVENT_DONE:
		RemoveArea();
		break;
	}
}

Cry::Entity::EventFlags CWaterInteractionAreaComponent::GetEventMask() const
{
	return ENTITY_EVENT_XFORM | ENTITY_EVENT_UNHIDE | ENTITY_EVENT_COMPONENT_PROPERTY_CHANGED | ENTITY_EVENT_RESET | ENTITY_EVENT_HIDE | ENTITY_EVENT_DONE;
}

void CWaterInteractionAreaComponent::SetActive(bool bActive)
{
	m_settings.active = bActive;
	UpdateArea();
}

AABB CWaterInteractionAreaComponent::GetWorldBox() const
{
	// Box Size times the entity scale, centered on the entity (and on the component's own offset).
	const Vec3 halfSize = 0.5f * m_settings.boxSize;
	const Matrix34 worldTM = GetWorldTransformMatrix();
	return AABB::CreateTransformedAABB(worldTM, AABB(-halfSize, halfSize));
}

void CWaterInteractionAreaComponent::UpdateArea()
{
	if (!gEnv->p3DEngine)
		return;

	if (!m_settings.active || GetEntity()->IsHidden() || gEnv->IsDedicated())
	{
		RemoveArea();
		return;
	}

	SOceanInteractionAreaDesc desc;
	m_settings.FillDesc(desc, GetWorldBox(), GetWorldTransformMatrix());
	gEnv->p3DEngine->SetOceanInteractionArea(GetEntityId(), desc);
	m_bRegistered = true;
}

void CWaterInteractionAreaComponent::RemoveArea()
{
	if (m_bRegistered && gEnv->p3DEngine)
		gEnv->p3DEngine->RemoveOceanInteractionArea(GetEntityId());
	m_bRegistered = false;
}

#ifndef RELEASE
void CWaterInteractionAreaComponent::Render(const IEntity& entity, const IEntityComponent& component, SEntityPreviewContext& context) const
{
	// Outlines the box in the editor, so it can be placed on the water.
	if (IRenderAuxGeom* pAux = gEnv->pAuxGeomRenderer)
	{
		const Vec3 halfSize = 0.5f * m_settings.boxSize;
		const ColorB color = context.bSelected ? context.debugDrawInfo.color : ColorB(64, 160, 255);
		pAux->DrawOBB(OBB::CreateOBBfromAABB(Matrix33(IDENTITY), AABB(-halfSize, halfSize)), GetWorldTransformMatrix(), false, color, eBBD_Faceted);
	}
}
#endif
}
}
// End of Code Modification - Ocean Interaction Area Component
