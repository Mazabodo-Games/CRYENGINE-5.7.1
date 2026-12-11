// Copyright 2018-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "TimeOfDayConstants.h"

#include <CrySerialization/IArchive.h>
#include <CrySerialization/Decorators/Range.h>
#include <CrySerialization/Decorators/Resources.h>

namespace
{

// Code Modification - GI Selector: The panel shows the controls of the GI that actually runs. A console selection can differ from the
// level's saved choice, which stays the value the menus edit and save.
struct SEffectiveGI
{
	int                           diffuseMode;
	ITimeOfDay::EProbeGIMethod    probeMethod;
	ITimeOfDay::EReflectionMethod reflections;
	bool                          reflectionsOff; // Code Modification - GI Reflections Off: Shown as its own value; runs as Default.
};

// Code Modification - GI Selector Renumber: levelActive is the Total Illumination Active checkbox; the panel passes the value being
// edited, so the controls follow it in the same refresh. The level's Reflections Off is read from the settings being edited.
SEffectiveGI ResolveEffectiveGI(const ITimeOfDay::SLevelIndirectLighting& settings, bool levelActive)
{
#if defined(FEATURE_SVO_GI)
	// Code Modification - GI Off Mode: With GI off the reflections resolve as the renderer runs them (Voxel kept, see GI Off Voxel Reflections).
	const int diffuseMode = CSvoManager::ResolveDiffuseModeForActive(&settings, levelActive);
	if (diffuseMode == int(ITimeOfDay::EDiffuseGIMode::Off))
		return { diffuseMode, CSvoManager::ResolveProbeMethod(&settings), CSvoManager::ResolveOffModeReflections(&settings), CSvoManager::AreGIReflectionsOff(&settings) };
	// End of Code Modification - GI Off Mode
	const int reflections = CSvoManager::ResolveReflectionMethod(&settings);
	return { diffuseMode, CSvoManager::ResolveProbeMethod(&settings),
		reflections >= 0 ? static_cast<ITimeOfDay::EReflectionMethod>(reflections) : settings.reflections,
		CSvoManager::AreGIReflectionsOff(&settings) }; // Code Modification - GI Reflections Off
#else
	return { levelActive ? settings.diffuseMode : int(ITimeOfDay::EDiffuseGIMode::Off), settings.probeMethod, settings.reflections,
		settings.reflections == ITimeOfDay::EReflectionMethod::Off };
#endif
}

// Code Modification - Editor Overrides Console GI Selection: The last change wins. A console selection (r_GI, r_GI_ProbeMethod,
// r_GI_Reflections) used to keep overriding the Environment Editor until it was set back to -1 by hand, so an edit in the panel
// seemed to do nothing. Editing the matching row now hands that choice back to the level setting.
void ReleaseConsoleGISelection(const char* szName)
{
	ICVar* pCVar = gEnv->pConsole ? gEnv->pConsole->GetCVar(szName) : nullptr;
	if (pCVar && pCVar->GetIVal() != -1)
	{
		pCVar->Set(-1);
		CryLogAlways("%s set to -1: the Environment Editor selection applies now.", szName);
	}
}
// End of Code Modification - Editor Overrides Console GI Selection

bool IsLevelGIActive()
{
#if defined(FEATURE_SVO_GI)
	return CSvoManager::IsLevelGIActive();
#else
	return true;
#endif
}

bool HasSessionDiffuseMode()
{
#if defined(FEATURE_SVO_GI)
	return CSvoManager::HasSessionDiffuseMode();
#else
	return false;
#endif
}
// End of Code Modification - GI Selector Renumber

const char* GetDiffuseModeName(int diffuseMode)
{
	switch (static_cast<ITimeOfDay::EDiffuseGIMode>(diffuseMode))
	{
	case ITimeOfDay::EDiffuseGIMode::Basic:                 return "SVOGI Basic";
	case ITimeOfDay::EDiffuseGIMode::Advanced:              return "SVOGI Advanced";
	case ITimeOfDay::EDiffuseGIMode::ProbeGI:               return "Probe GI";
	case ITimeOfDay::EDiffuseGIMode::SplitRadianceCascades: return "Split Radiance Cascades";
	case ITimeOfDay::EDiffuseGIMode::SurfelGI:              return "Surfel GI";
	case ITimeOfDay::EDiffuseGIMode::Off:                   return "Off"; // Code Modification - GI Off Mode
	default:                                                return "Level";
	}
}

const char* GetProbeMethodName(ITimeOfDay::EProbeGIMethod method)
{
	switch (method)
	{
	case ITimeOfDay::EProbeGIMethod::VolumetricProbes:  return "Volumetric Probes";
	case ITimeOfDay::EProbeGIMethod::SurfaceRadiosity:  return "Surface Radiosity";
	case ITimeOfDay::EProbeGIMethod::ScreenProbeGather: return "Screen Probe Gather";
	default:                                            return "";
	}
}
// End of Code Modification - GI Selector

//Get help from CVar values with prefix e_svo/e_svoTI_ for Total Illumination
void AddHelp(Serialization::IArchive& ar, const char* name, const char* refix)
{
	if (ICVar* cvar = gEnv->pConsole->GetCVar(string(refix) + name))
		ar.doc(cvar->GetHelp());
}

template<typename T>
void SerializeSvoTi(Serialization::IArchive& ar, T& val, T min, T max, const char* name, const char* userName, const char* prefix = "e_svoTI_")
{
	ar(yasli::Range<T>(val, min, max), name, userName);
	AddHelp(ar, name, prefix);
}

template<typename T>
void SerializeSvoTi(Serialization::IArchive& ar, T& val, const char* name, const char* userName, const char* prefix = "e_svoTI_")
{
	ar(val, name, userName);
	AddHelp(ar, name, prefix);
}
} // unnamed namespace

//////////////////////////////////////////////////////////////////////////
SunImpl::SunImpl()
{
	ResetVariables();
}

void SunImpl::ResetVariables()
{
	latitude = 240.0f;
	longitude = 90.0f;
	sunLinkedToTOD = true;
}

void SunImpl::Serialize(Serialization::IArchive& ar)
{
	ar(yasli::Range(latitude, 0.0f, 360.0f), "Latitude", "Latitude");
	ar(yasli::Range(longitude, 0.0f, 180.0f), "Longitude", "Longitude");
	ar.doc("NorthPole..Equator..SouthPole");

	ar(sunLinkedToTOD, "SunLinkedToTOD", "Sun Linked to TOD");
}

//////////////////////////////////////////////////////////////////////////
MoonImpl::MoonImpl()
{
	ResetVariables();
}

void MoonImpl::ResetVariables()
{
	latitude = 240.0f;
	longitude = 45.0f;
	size = 0.5f;
	texture = "%ENGINE%/EngineAssets/Textures/Skys/Night/half_moon.dds";
}

void MoonImpl::Serialize(Serialization::IArchive& ar)
{
	ar(yasli::Range(latitude, 0.0f, 360.0f), "Latitude", "Latitude");
	ar(yasli::Range(longitude, 0.0f, 180.0f), "Longitude", "Longitude");
	ar.doc("NorthPole..Equator..SouthPole");
	ar(yasli::Range(size, 0.0f, 1.0f), "Size", "Size");
	ar(Serialization::TextureFilename(texture), "Texture", "Texture");
}

//////////////////////////////////////////////////////////////////////////
SkyImpl::SkyImpl()
{
	ResetVariables();
}

void SkyImpl::ResetVariables()
{
	materialDefSpec = "";
	materialLowSpec = "";
}

void SkyImpl::Serialize(Serialization::IArchive& ar)
{
	ar(Serialization::MaterialPicker(materialDefSpec), "MaterialDef", "Material (default-spec)");
	ar(Serialization::MaterialPicker(materialLowSpec), "MaterialLow", "Material (low-spec)");
}

//////////////////////////////////////////////////////////////////////////
WindImpl::WindImpl()
{
	ResetVariables();
}

void WindImpl::ResetVariables()
{
	windVector = Vec3(1.0f, 0.0f, 0.0f);
	breezeGenerationEnabled = false;
	breezeStrength = 1.0f;
	breezeVariance = 1.0f;
	breezeLifeTime = 15.0f;
	breezeCount = 4;
	breezeRadius = 5.0f;
	breezeSpawnRadius = 25.0f;
	breezeSpread = 0.0f;
	breezeMovementSpeed = 8.0f;
	breezeAwakeThreshold = 0.0f;
	breezeFixedHeight = -1.0f;
}

void WindImpl::Serialize(Serialization::IArchive& ar)
{
	ar(windVector, "WindVector", "Wind Vector");
	ar(breezeGenerationEnabled, "BreezeEnabled", "Breeze Enabled");
	ar(breezeStrength, "BreezeStrength", "Breeze Strength");
	ar(breezeVariance, "BreezeVariance", "Breeze Variance");
	ar(breezeLifeTime, "BreezeLifeTime", "Breeze Life Time");
	ar(breezeCount, "BreezeCount", "Breeze Count");
	ar(breezeRadius, "BreezeRadius", "Breeze Radius");
	ar(breezeSpawnRadius, "BreezeSpawnRadius", "Breeze Spawn Radius");
	ar(breezeSpread, "BreezeSpread", "Breeze Spread");
	ar(breezeMovementSpeed, "BreezeMovementSpeed", "Breeze Movement Speed");
	ar(breezeAwakeThreshold, "BreezeAwakeThreshold", "Breeze Awake Threshold");
	ar(breezeFixedHeight, "BreezeFixedHeight", "Breeze Fixed Height");
}

//////////////////////////////////////////////////////////////////////////
CloudShadowsImpl::CloudShadowsImpl()
{
	ResetVariables();
}

void CloudShadowsImpl::ResetVariables()
{
	texture = "";
	speed = Vec3(0.0f, 0.0f, 0.0f);
	tiling = 1.0f;
	brightness = 1.0f;
	invert = false;
}

void CloudShadowsImpl::Serialize(Serialization::IArchive& ar)
{
	ar(Serialization::TextureFilename(texture), "Texture", "Texture");
	ar(speed, "Speed", "Speed");
	ar(tiling, "Tiling", "Tiling");
	ar(brightness, "Brightness", "Brightness");
	ar(invert, "Invert", "Invert");
}

//////////////////////////////////////////////////////////////////////////
ColorGradingImpl::ColorGradingImpl()
{
	ResetVariables();
}

void ColorGradingImpl::ResetVariables()
{
	useTexture = false;
	texture = "";
}

void ColorGradingImpl::Serialize(Serialization::IArchive& ar)
{
	ar(useTexture, "UseStaticTexture", "Use Static Texture");
	ar(Serialization::TextureFilename(texture), "Texture", useTexture ? "Texture" : "!Texture");
}

//////////////////////////////////////////////////////////////////////////
TotalIllumImpl::TotalIllumImpl()
{
	ResetVariables();
}

void TotalIllumImpl::ResetVariables()
{
	active = false;
	injectionMultiplier = 1.0f;
	skyColorMultiplier = 1.0f;
	useTodSkyColor = 0.5f;
	specularAmplifier = 1.0f;
	diffuseBias = 0.05f;
	coneMaxLength = 12.0f;
	ssaoAmount = 0.7f;
	minNodeSize = 8.0f;
	updateGeometry = false;
	lowSpecMode = -2;
}

void TotalIllumImpl::Serialize(Serialization::IArchive& ar)
{
	SerializeSvoTi(ar, active, "Active", "Active");
	// Code Modification - Probe GI Inspector: Show voxel preset settings only while a viewport consumer uses them.
	const auto* pLevelEdit = ar.isEdit() ? ar.context<ITimeOfDay::SLevelIndirectLightingEdit>() : nullptr;
	// Code Modification - Editor Overrides Console GI Selection: Toggling Active hands the GI choice back from r_GI.
	if (pLevelEdit && pLevelEdit->available && ar.isInput() && active != activeBefore)
	{
		ReleaseConsoleGISelection("r_GI");
		ReleaseConsoleGISelection("e_ti_ProbeGI_MethodOverride");
	}
	// End of Code Modification - Editor Overrides Console GI Selection
	// Code Modification - GI Selector Renumber: The stock checkbox keeps its name and storage; cleared, it now selects the same Off as
	// r_GI 0, which leaves the reflections to their own setting.
	if (pLevelEdit && pLevelEdit->available)
		ar.doc("Turns the global illumination on or off for the level. Cleared, no GI work runs (no voxelization, passes or allocations), like r_GI 0; "
			"the Reflections setting keeps working on its own. r_GI and r_GI_Reflections override this for the session.");
	// End of Code Modification - GI Selector Renumber
	// Code Modification - GI Selector: Follow the effective GI and reflections, including a console selection.
	const SEffectiveGI effective = pLevelEdit && pLevelEdit->available ? ResolveEffectiveGI(pLevelEdit->settings, active) // Code Modification - GI Selector Renumber
		: SEffectiveGI{ 0, ITimeOfDay::EProbeGIMethod::VolumetricProbes, ITimeOfDay::EReflectionMethod::Default };
	// Code Modification - GI Selector Renumber: With the GI off (Active cleared or r_GI 0) the voxel settings below do nothing. Only the
	// Specular Amplifier still applies, to ray traced reflections, which run independently of the GI.
	if (pLevelEdit && pLevelEdit->available && effective.diffuseMode == int(ITimeOfDay::EDiffuseGIMode::Off))
	{
		if (effective.reflections == ITimeOfDay::EReflectionMethod::RayTracing)
			SerializeSvoTi(ar, specularAmplifier, 0.0f, 10.0f, "SpecularAmplifier", "Specular Amplifier");
		return;
	}
	// End of Code Modification - GI Selector Renumber
	if (pLevelEdit && pLevelEdit->available && ITimeOfDay::UsesProbeGIHost(effective.diffuseMode) // Code Modification - GI Integration Modes
		&& effective.reflections != ITimeOfDay::EReflectionMethod::Voxel)
	// End of Code Modification - GI Selector
	{
		// Code Modification - RT Reflection Specular Amplifier Visibility: The ray traced reflection pass only runs when
		// e_svoTI_SpecularAmplifier is above zero, and the level still applies this preset value with Probe GI. Keep the
		// field editable for Ray Tracing so a stored zero cannot silently disable the reflections.
		if (effective.reflections == ITimeOfDay::EReflectionMethod::RayTracing) // Code Modification - GI Selector
			SerializeSvoTi(ar, specularAmplifier, 0.0f, 10.0f, "SpecularAmplifier", "Specular Amplifier");
		// End of Code Modification - RT Reflection Specular Amplifier Visibility
		return;
	}
	// End of Code Modification - Probe GI Inspector
	SerializeSvoTi(ar, injectionMultiplier, 0.0f, 32.0f, "InjectionMultiplier", "Injection Multiplier");
	SerializeSvoTi(ar, skyColorMultiplier, 0.0f, 32.0f, "SkyColorMultiplier", "Sky Color Multiplier");
	SerializeSvoTi(ar, useTodSkyColor, 0.0f, 1.0f, "UseTODSkyColor", "Use TOD Sky Color");
	SerializeSvoTi(ar, specularAmplifier, 0.0f, 10.0f, "SpecularAmplifier", "Specular Amplifier");
	SerializeSvoTi(ar, diffuseBias, -4.0f, 4.0f, "DiffuseBias", "Diffuse Bias");
	SerializeSvoTi(ar, coneMaxLength, 2.0f, 100.0f, "ConeMaxLength", "Cone Max Length");
	SerializeSvoTi(ar, updateGeometry, "UpdateGeometry", "Update Geometry");
	SerializeSvoTi(ar, minNodeSize, 0.5f, 512.0f, "MinNodeSize", "Min Node Size", "e_svo");
	SerializeSvoTi(ar, lowSpecMode, -2, 14, "LowSpecMode", "Low Spec Mode");
	SerializeSvoTi(ar, ssaoAmount, 0.0f, 1.0f, "SSAOAmount", "SSAO Amount");
}

//////////////////////////////////////////////////////////////////////////
TotalIllumAdvImpl::TotalIllumAdvImpl()
{
	ResetVariables();
}

void TotalIllumAdvImpl::ResetVariables()
{
	integrationMode = 0;
	portalsDeform = 0.0f;
	portalsInject = 0.0f;
	diffuseAmplifier = 1.0f;
	specularFromDiffuse = false;
	numberOfBounces = 1;
	saturation = 0.8f;
	propagationBooster = 1.5f;
	diffuseConeWidth = 24.0f;
	updateLighting = false;
	halfResKernelPrimary = false;
	halfresKernelSecondary = true;
	useLightProbes = false;
	voxelizationLodRatio = 1;
	voxelizationMapBorder = 0;
	voxelPoolResolution = 128;
	objectsMaxViewDistance = 48;
	sunRSMInject = 0;
	SSDepthTrace = 0;
	shadowsFromSun = false;
	shadowsSoftness = 1.25;
	shadowsFromHeightmap = false;
	troposphere_Active = false;
	troposphere_Brightness = 1.0f;
	troposphere_Density = 1.0f;
	analyticalOccluders = false;
	analyticalGI = false;
	traceVoxels = true;
	streamVoxels = false;
	translucentBrightness = 2.5f;
	pointLightsBias = 0.2f;
	highGlossOcclusion = 0;
	rtActive = false;
	rtMaxDistRay = 24.f;
	rtMaxDistCam = 24.f;
	rtMinGloss = 0.9f;
	rtMinRefl = 0.9f;
	// Code Modification - SVOGI Dynamic Sky Environment: On by default; levels saved before the setting existed get it too.
	reflectSkyClouds = true;
	reflectSkyCloudsQuality = 2;
	reflectSkyCloudsBrightness = 0.5f;
	// End of Code Modification - SVOGI Dynamic Sky Environment
	// Code Modification - SVOGI Reflection Fog: On by default, so levels saved before the setting existed get it too.
	reflectFog = true;
	// End of Code Modification - SVOGI Reflection Fog
	// Code Modification - SVOGI Volumetric Cloud Shadows: On by default, so levels saved before the setting existed get it too.
	volumetricCloudShadows = true;
	// End of Code Modification - SVOGI Volumetric Cloud Shadows
}

void TotalIllumAdvImpl::Serialize(Serialization::IArchive& ar)
{
	// Code Modification - Independent Indirect Lighting: Edit the level settings while leaving the shared preset fields intact.
	auto* pLevelEdit = ar.isEdit() ? ar.context<ITimeOfDay::SLevelIndirectLightingEdit>() : nullptr;
	const bool showLegacyFields = !pLevelEdit;
	// Code Modification - GI Selector: Controls follow the GI and reflections that run, including a console selection.
	const bool levelActive = IsLevelGIActive(); // Code Modification - GI Selector Renumber: The Active checkbox of the Total Illumination block.
	const SEffectiveGI effective = pLevelEdit ? ResolveEffectiveGI(pLevelEdit->settings, levelActive) : SEffectiveGI{ 0, ITimeOfDay::EProbeGIMethod::VolumetricProbes, ITimeOfDay::EReflectionMethod::Default, false };
	const bool showVoxelFields = pLevelEdit && pLevelEdit->available
		&& effective.reflections == ITimeOfDay::EReflectionMethod::Voxel;
	const bool showRayTracingFields = pLevelEdit && pLevelEdit->available
		&& effective.reflections == ITimeOfDay::EReflectionMethod::RayTracing;
	// End of Code Modification - GI Selector
	// Code Modification - Probe GI Inspector: Keep legacy serialization and choose viewport controls from the current selection.
	bool showVoxelDiffuse = !pLevelEdit || !pLevelEdit->available;
	// End of Code Modification - Probe GI Inspector
	if (pLevelEdit)
	{
		if (pLevelEdit->available)
		{
			auto& settings = pLevelEdit->settings;
			// Code Modification - Engine Default Values: The GI selector rows reset to the hard-coded level defaults, not the preset.
			{
				static const ITimeOfDay::SLevelIndirectLighting s_engineDefaults;
				UseEngineDefaultOnReset(ar, "LevelDiffuseMode", settings.diffuseMode, s_engineDefaults.diffuseMode);
				UseEngineDefaultOnReset(ar, "LevelProbeMethod", settings.probeMethod, s_engineDefaults.probeMethod);
				UseEngineDefaultOnReset(ar, "LevelReflections", settings.reflections, s_engineDefaults.reflections);
				UseEngineDefaultOnReset(ar, "LevelSSDepthTrace", settings.ssDepthTrace, s_engineDefaults.ssDepthTrace);
			}
			// End of Code Modification - Engine Default Values
			// Code Modification - Probe GI: The diffuse producer is selected independently of reflections.
			auto diffuseMode = static_cast<ITimeOfDay::EDiffuseGIMode>(settings.diffuseMode);
			// Code Modification - GI Selector Renumber: With Active cleared the saved Integration Mode has no effect, so it is hidden like
			// the other controls without effect; the console can still select a GI, which is then shown below as the active GI.
			if (levelActive)
			{
				if (ar(diffuseMode, "LevelDiffuseMode", "Integration Mode") && ar.isInput())
				{
					// Code Modification - Editor Overrides Console GI Selection: A new Integration Mode replaces the console selection.
					if (static_cast<int>(diffuseMode) != settings.diffuseMode)
					{
						ReleaseConsoleGISelection("r_GI");
						ReleaseConsoleGISelection("e_ti_ProbeGI_MethodOverride");
					}
					// End of Code Modification - Editor Overrides Console GI Selection
					settings.diffuseMode = static_cast<int>(diffuseMode);
				}
				ar.doc("Selects diffuse indirect lighting; the numbers are the r_GI values. Probe GI, Split Radiance Cascades and Surfel GI use the triangle scene on Direct3D 11 and 12. Other renderers use Advanced Diffuse GI. "
					"To turn the GI off, clear Active in Total Illumination (r_GI 0 does the same for the session)."); // Code Modification - Total Illumination Labels
			}
			// End of Code Modification - GI Selector Renumber
			// Code Modification - GI Selector: The menus keep editing the saved choice; a console selection is shown read-only and the
			// controls below follow it, because those are the settings that affect the image.
			const SEffectiveGI effectiveDraft = ResolveEffectiveGI(settings, levelActive); // Code Modification - GI Selector Renumber
			const bool sessionMode = HasSessionDiffuseMode() && effectiveDraft.diffuseMode != (levelActive ? settings.diffuseMode : int(ITimeOfDay::EDiffuseGIMode::Off)); // Code Modification - GI Selector Renumber: Active cleared is the level's own Off.
			const bool sessionMethod = effectiveDraft.diffuseMode == int(ITimeOfDay::EDiffuseGIMode::ProbeGI) && effectiveDraft.probeMethod != settings.probeMethod;
			if (sessionMode || sessionMethod)
			{
				string active = GetDiffuseModeName(effectiveDraft.diffuseMode);
				if (effectiveDraft.diffuseMode == int(ITimeOfDay::EDiffuseGIMode::ProbeGI))
					active += string(" - ") + GetProbeMethodName(effectiveDraft.probeMethod);
				active += " (console, not saved)";
				ar(active, "SessionDiffuseGI", "!Active GI");
				ar.doc("A console selection (r_GI) replaces the saved Active and Integration Mode for this session: 0 Off (the GI system stops as if Active were cleared), 1 SVOGI Basic, 2 SVOGI Advanced, 3 Probe GI, 4 Surfel GI, 5 Split Radiance Cascades. Changing Active, Integration Mode or Probe Method here, or Use Level Setting, sets it back to -1."); // Code Modification - GI Selector Renumber; GI Selector Cost Order: Surfel GI 4, Split Radiance Cascades 5
				// Code Modification - Editor Overrides Console GI Selection: Returns to the saved choice even when it is already selected in the menu.
				ar(Serialization::ActionButton([]()
				{
					ReleaseConsoleGISelection("r_GI");
					ReleaseConsoleGISelection("r_GI_ProbeMethod");
					ReleaseConsoleGISelection("e_ti_ProbeGI_MethodOverride");
				}), "UseLevelDiffuseGI", "Use Level Setting");
				ar.doc("Drops the console GI selection (r_GI, r_GI_ProbeMethod) so the Active and Integration Mode above apply.");
				// End of Code Modification - Editor Overrides Console GI Selection
			}
			// End of Code Modification - GI Selector
			// Code Modification - GI Integration Modes: Modes 3 to 5 all use the triangle scene, so none of them shows voxel diffuse controls.
			const bool usesProbeHost = ITimeOfDay::UsesProbeGIHost(effectiveDraft.diffuseMode); // Code Modification - GI Selector
			const bool giOff = effectiveDraft.diffuseMode == int(ITimeOfDay::EDiffuseGIMode::Off); // Code Modification - GI Off Mode
			showVoxelDiffuse = !usesProbeHost && !giOff; // Code Modification - Probe GI Inspector
			// End of Code Modification - GI Integration Modes
			// Code Modification - Probe GI Method: Show the method and contact controls where they apply.
			if (usesProbeHost) // Code Modification - GI Integration Modes
			{
				// Code Modification - GI Integration Modes: Probe Method chooses among the Probe GI methods only; modes 4 and 5 name their
				// producer, and the quality block then shows only that producer's controls.
				if (diffuseMode == ITimeOfDay::EDiffuseGIMode::ProbeGI && effectiveDraft.diffuseMode == int(ITimeOfDay::EDiffuseGIMode::ProbeGI)) // Code Modification - GI Selector Renumber: Only while the saved Probe GI runs.
				{
					const auto probeMethodBefore = settings.probeMethod; // Code Modification - Editor Overrides Console GI Selection
					ar(settings.probeMethod, "LevelProbeMethod", "Probe Method");
					// Code Modification - Editor Overrides Console GI Selection: A new Probe Method replaces the console selection.
					if (ar.isInput() && settings.probeMethod != probeMethodBefore)
					{
						ReleaseConsoleGISelection("r_GI_ProbeMethod");
						ReleaseConsoleGISelection("e_ti_ProbeGI_MethodOverride");
					}
					// End of Code Modification - Editor Overrides Console GI Selection
					// Code Modification - Screen-Space Probe Gather: Describe the first tracing step independently of reflection settings.
					ar.doc("Volumetric Probes uses a world-space grid. Surface Radiosity uses geometry anchors. Screen Probe Gather places probes on the visible depth buffer and traces against scene geometry, with optional screen traces.");
					// End of Code Modification - Screen-Space Probe Gather
				}
				const auto producer = static_cast<ITimeOfDay::EProbeGIMethod>(
					ITimeOfDay::ResolveLevelProbeGIMethod(effectiveDraft.diffuseMode, effectiveDraft.probeMethod)); // Code Modification - GI Selector
				SerializeProbeQuality(ar, producer); // Code Modification - Probe GI Inspector
				// End of Code Modification - GI Integration Modes
			}
			// End of Code Modification - Probe GI Method
			// Code Modification - Ambient Occlusion Group: in every GI mode; the modes with their own AO profile drive it.
			SerializeAmbientOcclusion(ar); // Code Modification - Independent Screen AO
			// End of Code Modification - Ambient Occlusion Group
			// Code Modification - Single Default Reflections: Off has no menu entry any more; a value still holding it is shown as Default.
			if (settings.reflections == ITimeOfDay::EReflectionMethod::Off)
				settings.reflections = ITimeOfDay::EReflectionMethod::Default;
			// End of Code Modification - Single Default Reflections
			const auto reflectionsBefore = settings.reflections; // Code Modification - Editor Overrides Console GI Selection
			ar(settings.reflections, "LevelReflections", "Reflections");
			// Code Modification - Editor Overrides Console GI Selection: A new Reflections choice replaces r_GI_Reflections.
			if (ar.isInput() && settings.reflections != reflectionsBefore)
				ReleaseConsoleGISelection("r_GI_Reflections");
			// End of Code Modification - Editor Overrides Console GI Selection
			// Code Modification - GI Reflections Off: Name every console value and the exact difference between Default and Off.
			// Code Modification - GI Selector Renumber: The numbers are the r_GI_Reflections values; Off can now be saved with the level.
			// Code Modification - Single Default Reflections: The tooltip says what each entry draws.
			ar.doc("Default: the nearby environment probes (cubemaps) whenever one covers the spot, plus screen space reflections when SSR is on, the SVOGI Depth Trace when it is above 0, and planar reflections. SVOGI Basic or Advanced also darkens that specular with the diffuse GI. Voxel uses voxel radiance (with GI Off the level is voxelized for the reflections only). Ray Traced traces scene geometry using a BVH. "
				"The console variable r_GI_Reflections overrides this for the session: -1 level, 1 Default, 2 Voxel, 3 Ray Traced.");
			// End of Code Modification - Single Default Reflections
			// End of Code Modification - GI Selector Renumber
			// End of Code Modification - GI Reflections Off
			// Code Modification - GI Selector: Reflections have their own console selection, shown like the diffuse one.
			// Code Modification - GI Selector Renumber: The saved Off runs the Default path, so it is compared as such and is not a session change.
			// Code Modification - Single Default Reflections: Off is remapped to Default on load and above, so this check stays as a safeguard.
			const bool levelReflectionsOff = settings.reflections == ITimeOfDay::EReflectionMethod::Off;
			const ITimeOfDay::EReflectionMethod levelReflectionsRun = levelReflectionsOff ? ITimeOfDay::EReflectionMethod::Default : settings.reflections;
			if (effective.reflections != levelReflectionsRun || effective.reflectionsOff != levelReflectionsOff)
			// End of Code Modification - GI Selector Renumber
			{
				static const char* const s_reflectionNames[] = { "Default", "Voxel", "Ray Traced" }; // Code Modification - Single Default Reflections
				string active = string(s_reflectionNames[clamp_tpl(static_cast<int>(effective.reflections), 0, 2)]) + " (console, not saved)";
				// Code Modification - GI Reflections Off
				if (effective.reflectionsOff)
					active = "Default (console, not saved)"; // Code Modification - Single Default Reflections
				// Code Modification - GI Selector Renumber: The console selects a method while the level saved Off.
				else if (levelReflectionsOff && effective.reflections == ITimeOfDay::EReflectionMethod::Default)
					active = "Default (console, not saved)"; // Code Modification - Single Default Reflections
				// End of Code Modification - GI Selector Renumber
				// End of Code Modification - GI Reflections Off
				// Code Modification - GI Off Mode: Say why a saved or selected Voxel choice is not what runs.
				else if (giOff && settings.reflections == ITimeOfDay::EReflectionMethod::Voxel && effective.reflections == ITimeOfDay::EReflectionMethod::Default)
					active = "Default (Voxel needs GI data; GI is Off)"; // Code Modification - Single Default Reflections
				// End of Code Modification - GI Off Mode
				ar(active, "SessionReflections", "!Active Reflections");
				ar.doc("A console selection (r_GI_Reflections) replaces the saved Reflections setting for this session. Changing Reflections here, or Use Level Setting, sets it back to -1.");
				// Code Modification - Editor Overrides Console GI Selection: Returns to the saved choice even when it is already selected in the menu.
				ar(Serialization::ActionButton([]() { ReleaseConsoleGISelection("r_GI_Reflections"); }), "UseLevelReflections", "Use Level Setting");
				ar.doc("Drops the console reflection selection (r_GI_Reflections) so the Reflections setting above applies.");
				// End of Code Modification - Editor Overrides Console GI Selection
			}
			// End of Code Modification - GI Selector
			if (!pLevelEdit->reflectionBackendStatus.empty())
			{
				string backend = pLevelEdit->reflectionBackendStatus;
				ar(backend, "EffectiveReflectionBackend", "!Effective Ray Tracing Backend");
				ar.doc("Backend that produced the latest main-view reflection result, including software fallback.");
			}
			if (!pLevelEdit->screenTraceStatus.empty())
			{
				string status = pLevelEdit->screenTraceStatus;
				ar(status, "EffectiveScreenTraces", "!Screen Trace Status");
				ar.doc("The effective SSR setting and the latest main-view SVOGI Depth Trace state.");
			}
			const int ssr = settings.ssr;
			bool useSsr = ssr > 0;
			if (ar(useSsr, "LevelSSR", "SSR") && ar.isInput() && useSsr != (ssr > 0))
				settings.ssr = useSsr ? 1 : 0;
			AddHelp(ar, "SSReflections", "r_");
			// Code Modification - Probe GI Inspector: The depth trace still applies to explicit reflection methods.
			// Code Modification - GI Off Mode: The depth trace reads the voxel GI history, which does not exist with GI off.
			if ((showVoxelDiffuse || showVoxelFields || showRayTracingFields) && !giOff)
			// End of Code Modification - GI Off Mode
			{
				ar(yasli::Range<float>(settings.ssDepthTrace, 0.0f, 1.4f), "LevelSSDepthTrace", "SVOGI Depth Trace");
				AddHelp(ar, "SSDepthTrace", "e_svoTI_");
			}
			// End of Code Modification - Probe GI Inspector
			if (showVoxelFields)
			{
				const bool previous = settings.voxelReflectionCloudShadows < 0
					? pLevelEdit->inheritedVoxelCloudShadows : settings.voxelReflectionCloudShadows > 0;
				bool enabled = previous;
				if (ar(enabled, "LevelVoxelReflectionCloudShadows", "Volumetric Cloud Shadows") && ar.isInput() && enabled != previous)
					settings.voxelReflectionCloudShadows = enabled ? 1 : 0;
				ar.doc("Apply the volumetric cloud shadow volume to voxel reflections. Requires volumetric clouds with shadows. Diffuse GI keeps its own shadow settings.");
			}
		}
	}
	else
	{
		// Legacy presets still use mode 3 to request the combined voxel and triangle path.
		SerializeSvoTi(ar, integrationMode, 0, 3, "IntegrationMode", "Integration Mode");
	}
	// End of Code Modification - Independent Indirect Lighting
	// Code Modification - Probe GI Inspector: Keep legacy voxel controls out of the triangle-based diffuse method.
	if (showVoxelDiffuse)
	{
		SerializeSvoTi(ar, portalsDeform, 0.0f, 1.0f, "PortalsDeform", "Portals Deform");
		SerializeSvoTi(ar, portalsInject, 0.0f, 10.0f, "PortalsInject", "Portals Inject");
		SerializeSvoTi(ar, diffuseAmplifier, 0.0f, 10.0f, "DiffuseAmplifier", "Diffuse Amplifier");
		if (showLegacyFields || showVoxelFields)
			SerializeSvoTi(ar, specularFromDiffuse, "SpecularFromDiffuse", "Specular From Diffuse");
		SerializeSvoTi(ar, numberOfBounces, 0, 3, "NumberOfBounces", "Number Of Bounces");
		SerializeSvoTi(ar, saturation, 0.0f, 4.0f, "Saturation", "Saturation");
		SerializeSvoTi(ar, propagationBooster, 0.0f, 4.0f, "PropagationBooster", "Propagation Booster");
		SerializeSvoTi(ar, updateLighting, "UpdateLighting", "Update Lighting");
		SerializeSvoTi(ar, halfResKernelPrimary, "HalfresKernelPrimary", "Halfres Kernel Primary");
		SerializeSvoTi(ar, halfresKernelSecondary, "HalfresKernelSecondary", "Halfres Kernel Secondary");
		SerializeSvoTi(ar, useLightProbes, "UseLightProbes", "Use Light Probes");
	}
	if (showVoxelDiffuse || showVoxelFields)
	{
		// Code Modification - Probe GI Inspector: Voxel reflections still use this cone setting with an independent diffuse method.
		SerializeSvoTi(ar, diffuseConeWidth, 1.0f, 36.0f, "DiffuseConeWidth", "Diffuse Cone Width");
		// End of Code Modification - Probe GI Inspector
		SerializeSvoTi(ar, voxelizationLodRatio, 0.5f, 14.0f, "VoxelizationLODRatio", "Voxelization LOD Ratio");
		SerializeSvoTi(ar, voxelizationMapBorder, 0, 1000000, "VoxelizationMapBorder", "Voxelization Map Border");
		SerializeSvoTi(ar, voxelPoolResolution, 128, 256, "VoxelPoolResolution", "Voxel Pool Resolution", "e_svo");
		SerializeSvoTi(ar, objectsMaxViewDistance, 0.0f, 128.0f, "ObjectsMaxViewDistance", "Objects Max View Distance");
	}
	if (showVoxelDiffuse)
	{
		SerializeSvoTi(ar, sunRSMInject, 0, 16, "SunRSMInject", "Sun RSM Inject");
		if (!pLevelEdit) // Code Modification - Independent Indirect Lighting: Keep the original preset field in file archives.
			SerializeSvoTi(ar, SSDepthTrace, 0.0f, 1.4f, "SSDepthTrace", "SS Depth Trace");
		SerializeSvoTi(ar, shadowsFromSun, "ShadowsFromSun", "Shadows From Sun");
		SerializeSvoTi(ar, shadowsSoftness, 0.2f, 5.0f, "ShadowsSoftness", "Shadows Softness");
		SerializeSvoTi(ar, shadowsFromHeightmap, "ShadowsFromHeightmap", "Shadows From Heightmap");
		SerializeSvoTi(ar, troposphere_Active, "Troposphere_Active", "Troposphere Active");
		SerializeSvoTi(ar, troposphere_Brightness, "Troposphere_Brightness", "Troposphere Brightness");
		SerializeSvoTi(ar, troposphere_Density, "Troposphere_Density", "Troposphere Density");
		SerializeSvoTi(ar, analyticalOccluders, "AnalyticalOccluders", "Analytical Occluders");
		SerializeSvoTi(ar, analyticalGI, "AnalyticalGI", "Analytical GI");
		SerializeSvoTi(ar, traceVoxels, "TraceVoxels", "Trace Voxels");
		SerializeSvoTi(ar, streamVoxels, "StreamVoxels", "Stream Voxels", "e_svo");
		SerializeSvoTi(ar, translucentBrightness, 0.0f, 8.0f, "TranslucentBrightness", "Translucent Brightness");
		SerializeSvoTi(ar, pointLightsBias, 0.0f, 1.0f, "PointLightsBias", "Point Lights Bias");
		SerializeSvoTi(ar, highGlossOcclusion, -100.0f, 1.0f, "HighGlossOcclusion", "High Gloss Occlusion");
		// Code Modification - GI Debug Views For Every Mode: SVOGI Basic and Advanced get a named Debug View on e_svoDebug, like the
		// other GI modes. Only in the level panel, never in a preset file: the value is session only and reset on level load.
		if (pLevelEdit && ar.isEdit())
		{
			static const SGIDebugViewEntry s_voxelViews[] =
			{
				{ 0, "Off" }, { 6, "Voxels (colored by LOD)" }, { 8, "Voxel Albedo" }, { 3, "Voxel Brick Bounds" },
				{ 2, "Node Bounds" }, { 7, "Postponed Nodes and Meshes Not Ready" },
			};
			SerializeGIDebugViewCombo(ar, "e_svoDebug", "Debug View", s_voxelViews, CRY_ARRAY_COUNT(s_voxelViews),
				"SVOGI debug display (e_svoDebug), drawn as boxes over the scene. Not saved; turned off on level load.");
		}
		// End of Code Modification - GI Debug Views For Every Mode
	}
	// End of Code Modification - Probe GI Inspector
	// Code Modification - Independent Indirect Lighting: Keep full preset serialization while filtering the level UI by method.
	if (showLegacyFields || showVoxelFields || showRayTracingFields)
	{
		SerializeSvoTi(ar, reflectSkyClouds, "ReflectSkyClouds", "Reflect Sky And Clouds");
		if (showLegacyFields || reflectSkyClouds)
		{
			SerializeSvoTi(ar, reflectSkyCloudsQuality, 0, 2, "ReflectSkyCloudsQuality", "Reflect Sky Quality");
			SerializeSvoTi(ar, reflectSkyCloudsBrightness, 0.0f, 2.0f, "ReflectSkyCloudsBrightness", "Reflect Clouds Brightness");
		}
		SerializeSvoTi(ar, reflectFog, "ReflectFog", "Reflect Fog");
	}
	// Code Modification - Preset Ray Tracing Quality: Use the same fields for the property tree, undo and the .env archive.
	if (!ar.isEdit())
		ar(reflectionQuality, "RayTracingQuality", "Ray Tracing Quality");
	else if (showRayTracingFields && ar.openBlock("RayTracingQuality", "Ray Tracing Quality"))
	{
		// Code Modification - Engine Default Values: These console rows reset to their registered defaults.
		static const char* const s_engineDefaultRows[] =
		{
			"r_RT_Reflections_Denoiser", "r_RT_Reflections_MaxCameraDistance", "r_RT_Reflections_MaxRayDistance",
			"r_RT_Reflections_MinSmoothness", "r_RT_Reflections_ResolutionScale", "r_RT_Reflections_RoughnessTraceReduction", "r_RT_Reflections_Samples",
			// Code Modification - Environment RT Menu Parity
			"r_RT_Reflections_DynamicGeometry", "r_RT_Reflections_Vegetation", "r_RT_Reflections_HitSpecular",
			"r_RT_Reflections_HitEnvironmentFallback", "r_RT_Reflections_VoxelFallback", "r_RT_Reflections_SunShadowRay",
			// End of Code Modification - Environment RT Menu Parity
			// Code Modification - NRD Denoiser Rows
			"r_RT_Reflections_Denoiser_NRD_HistoryFrames", "r_RT_Reflections_Denoiser_NRD_FastHistoryFrames", "r_RT_Reflections_Denoiser_NRD_BlurRadius",
			"r_RT_Reflections_Denoiser_NRD_SpatialPasses", "r_RT_Reflections_Denoiser_NRD_AntilagReset", "r_RT_Reflections_Denoiser_NRD_AntilagThreshold",
			"r_RT_Reflections_Denoiser_NRD_CharacterHistory", "r_RT_Reflections_Denoiser_NRD_CharacterTrail",
			"r_RT_Reflections_Denoiser_NRD_CharacterStillHistory", // Code Modification - RT Reflection NRD Character Still History
			// End of Code Modification - NRD Denoiser Rows
			// Code Modification - Progressive Denoiser Rows
			"r_RT_Reflections_Denoiser_2_StillFrames", "r_RT_Reflections_Denoiser_2_MovingFrames", "r_RT_Reflections_Denoiser_2_MirrorBlend",
			"r_RT_Reflections_Denoiser_2_MirrorHistory", "r_RT_Reflections_Denoiser_2_MotionDenoise",
			// End of Code Modification - Progressive Denoiser Rows
		};
		for (const char* szName : s_engineDefaultRows)
			UseEngineDefaultOnReset(ar, szName);
		// End of Code Modification - Engine Default Values
		reflectionQuality.Serialize(ar);
		ar.closeBlock();
	}
	// End of Code Modification - Preset Ray Tracing Quality
	if (showLegacyFields)
		SerializeSvoTi(ar, volumetricCloudShadows, "VolumetricCloudShadows", "Volumetric Cloud Shadows");
	// End of Code Modification - Independent Indirect Lighting

//  ** Early version of RT is excluded from UI until we integrate proper version from Neon Noir branch **
// 	SerializeSvoTi(ar, rtActive, "RT_Active", "RT Active", "e_svoTI_");
// 	SerializeSvoTi(ar, rtMaxDistRay, "RT_MaxDistRay", "RT Max Dist Ray", "e_svoTI_");
// 	SerializeSvoTi(ar, rtMaxDistCam, "RT_MaxDistCam", "RT Max Dist Cam", "e_svoTI_");
// 	SerializeSvoTi(ar, rtMinGloss, "RT_MinGloss", "RT Min Gloss", "e_svoTI_");
// 	SerializeSvoTi(ar, rtMinRefl, "RT_MinRefl", "RT Min Refl", "e_svoTI_");
}

//////////////////////////////////////////////////////////////////////////
STimeOfDayConstants::STimeOfDayConstants()
{
	Reset();
}

void STimeOfDayConstants::Reset()
{
	sun.ResetVariables();
	moon.ResetVariables();
	sky.ResetVariables();
	wind.ResetVariables();
	cloudShadows.ResetVariables();
	colorGrading.ResetVariables();
	totalIllumination.ResetVariables();
	totalIlluminationAdvanced.ResetVariables();
}

void STimeOfDayConstants::Serialize(Serialization::IArchive& ar)
{
	ar(sun, "Sun", "Sun");
	ar(moon, "Moon", "Moon");
	ar(sky, "Sky", "Skybox");
	ar(wind, "Wind", "Wind");
	ar(cloudShadows, "CloudShadows", "Cloud Shadows");
	ar(colorGrading, "ColorGrading", "Color Grading");
	// Code Modification - GI CVar Aliases: The panels cover every GI system, not only voxel GI. Only the labels change; the block
	// names stay, because shared environment presets store them.
	// Code Modification - Total Illumination Labels: The stock section names are restored; only the labels changed, the saved keys
	// (TotalIllumination, TotalIlluminationAdv) and every CVar name stay as they were, so maps and presets load unchanged.
	ar(totalIllumination, "TotalIllumination", "Total Illumination");
	ar(totalIlluminationAdvanced, "TotalIlluminationAdv", "Total Illumination Advanced");
}

ITimeOfDay::Sun& STimeOfDayConstants::GetSunParams()
{
	return sun;
}

ITimeOfDay::Moon& STimeOfDayConstants::GetMoonParams()
{
	return moon;
}

ITimeOfDay::Sky& STimeOfDayConstants::GetSkyParams()
{
	return sky;
}

ITimeOfDay::Wind& STimeOfDayConstants::GetWindParams()
{
	return wind;
}

ITimeOfDay::CloudShadows& STimeOfDayConstants::GetCloudShadowsParams()
{
	return cloudShadows;
}

ITimeOfDay::ColorGrading& STimeOfDayConstants::GetColorGradingParams()
{
	return colorGrading;
}

ITimeOfDay::TotalIllum& STimeOfDayConstants::GetTotalIlluminationParams()
{
	return totalIllumination;
}

ITimeOfDay::TotalIllumAdv& STimeOfDayConstants::GetTotalIlluminationAdvParams()
{
	return totalIlluminationAdvanced;
}
