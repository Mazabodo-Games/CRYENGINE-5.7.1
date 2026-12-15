// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
#pragma once

// Code Modification - Ocean Interaction Area Component: Whole file is new.
#include <CrySchematyc/ResourceTypes.h>
#include <CrySchematyc/MathTypes.h>
#include <CrySchematyc/Env/IEnvRegistrar.h>
#include <CrySerialization/Math.h>

class CPlugin_CryDefaultEntities;
struct SOceanInteractionAreaDesc;

// What the water inside the box does.
enum class EWaterAreaMode
{
	Ripples, // Only the ripples and wakes of moving objects on the ocean surface.
	Ocean,   // The ocean inside the box becomes a shallow-water simulation that runs up the ground.
	River,   // Water of its own entering through the back side of the box and flowing along the entity's forward axis.
	Pool,    // Water of its own with no inflow: only water sources inside the box fill it.
};

// Properties of a water interaction box, shared by the component and the older entity class so both save the same
// names and levels made with either keep working.
struct SWaterInteractionAreaSettings
{
	bool           active = true;
	Vec3           boxSize = Vec3(50.0f, 50.0f, 20.0f);
	float          activationDistance = 30.0f;
	EWaterAreaMode mode = EWaterAreaMode::Ocean;
	float          cellSize = 0.125f;            // Fine cells by default, so waves keep their shape.
	bool           groundFromCollision = false;  // Visible meshes by default.
	bool           onlyWhenVisible = false;      // Keeps the box running out of view.
	float          inflowDepth = 0.5f;           // River mode only.
	float          inflowSpeed = 1.5f;
	float          edgeBlend = 0.12f;
	float          foamAmount = 1.0f;
	float          objectPush = 1.0f;
	float          flowDetail = 1.0f;
	float          frontCurl = 1.0f;
	float          wakeStrength = 1.0f;

	// The property panel shows only what the selected mode uses; saving writes every value.
	void Serialize(Serialization::IArchive& archive);
	// Fills the description the 3D engine takes; worldBounds is the axis-aligned extent of the box in the world.
	void FillDesc(SOceanInteractionAreaDesc& desc, const AABB& worldBounds, const Matrix34& worldTM) const;

	bool operator==(const SWaterInteractionAreaSettings& other) const
	{
		return active == other.active && boxSize == other.boxSize && activationDistance == other.activationDistance && mode == other.mode
		       && cellSize == other.cellSize && groundFromCollision == other.groundFromCollision && onlyWhenVisible == other.onlyWhenVisible
		       && inflowDepth == other.inflowDepth && inflowSpeed == other.inflowSpeed && edgeBlend == other.edgeBlend
		       && foamAmount == other.foamAmount && objectPush == other.objectPush && flowDetail == other.flowDetail
		       && frontCurl == other.frontCurl && wakeStrength == other.wakeStrength;
	}
	bool operator!=(const SWaterInteractionAreaSettings& other) const { return !(*this == other); }

	static void ReflectType(Schematyc::CTypeDesc<SWaterInteractionAreaSettings>& desc)
	{
		desc.SetGUID("{67449749-6A6A-4035-AF6B-7BDB9A5FC81D}"_cry_guid);
		desc.SetLabel("Water Interaction Area Settings");
	}
};

namespace Cry
{
namespace DefaultComponents
{
// Box that decides where the ocean ripple and shallow-water simulation runs. While the camera is within the activation
// distance of the box, the water inside follows its Water Mode; far from every box nothing extra runs. Its size is
// Box Size times the entity scale, so it can be resized with the scale gizmo.
class CWaterInteractionAreaComponent
	: public IEntityComponent
#ifndef RELEASE
	, public IEntityComponentPreviewer
#endif
{
public:
	friend CPlugin_CryDefaultEntities;
	static void Register(Schematyc::CEnvRegistrationScope& componentScope);

	virtual ~CWaterInteractionAreaComponent();

	// IEntityComponent
	virtual void                    Initialize() final;
	virtual void                    ProcessEvent(const SEntityEvent& event) final;
	virtual Cry::Entity::EventFlags GetEventMask() const final;
	// ~IEntityComponent

#ifndef RELEASE
	// IEntityComponentPreviewer
	virtual IEntityComponentPreviewer* GetPreviewer() final { return this; }
	virtual void                       SerializeProperties(Serialization::IArchive& archive) final {}
	virtual void                       Render(const IEntity& entity, const IEntityComponent& component, SEntityPreviewContext& context) const final;
	// ~IEntityComponentPreviewer
#endif

	void SetActive(bool bActive);
	bool IsActive() const { return m_settings.active; }

	static void ReflectType(Schematyc::CTypeDesc<CWaterInteractionAreaComponent>& desc)
	{
		desc.SetGUID("{B0DBDE48-1F9D-483D-B222-0873452F6EBC}"_cry_guid);
		desc.SetEditorCategory("Effects");
		desc.SetLabel("Water Interaction Area");
		desc.SetDescription("Box where the ocean ripples, or a shallow-water simulation (ocean, river or pool), run near the camera");
		desc.SetComponentFlags({ IEntityComponent::EFlags::Transform, IEntityComponent::EFlags::Socket, IEntityComponent::EFlags::Attach, IEntityComponent::EFlags::ClientOnly });
		desc.AddMember(&CWaterInteractionAreaComponent::m_settings, 'sett', "Settings", "Settings", "Water box properties", SWaterInteractionAreaSettings());
	}

protected:
	AABB GetWorldBox() const;
	void UpdateArea();
	void RemoveArea();

	SWaterInteractionAreaSettings m_settings;
	bool                          m_bRegistered = false;
};
}
}
// End of Code Modification - Ocean Interaction Area Component
