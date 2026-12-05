// Copyright 2018-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "TimeOfDayConstants.h"

#include <CrySerialization/IArchive.h>
#include <CrySerialization/Decorators/Range.h>
#include <CrySerialization/Decorators/Resources.h>
#include <CrySerialization/Enum.h>

// Code Modification - Independent Indirect Lighting: Register the reflection labels used by the level property tree.
SERIALIZATION_ENUM_BEGIN_NESTED(ITimeOfDay, EReflectionMethod, "Reflection Method")
SERIALIZATION_ENUM(ITimeOfDay::EReflectionMethod::Default, "Default", "Default")
SERIALIZATION_ENUM(ITimeOfDay::EReflectionMethod::Voxel, "Voxel", "Voxel")
SERIALIZATION_ENUM(ITimeOfDay::EReflectionMethod::RayTracing, "RayTracing", "Ray Tracing")
SERIALIZATION_ENUM_END()
SERIALIZATION_ENUM_BEGIN_NESTED(ITimeOfDay, EDiffuseGIMode, "Diffuse GI Mode")
SERIALIZATION_ENUM(ITimeOfDay::EDiffuseGIMode::Basic, "Basic", "0 - Basic Diffuse GI")
SERIALIZATION_ENUM(ITimeOfDay::EDiffuseGIMode::Advanced, "Advanced", "1 - Advanced Diffuse GI")
SERIALIZATION_ENUM(ITimeOfDay::EDiffuseGIMode::ProbeGI, "ProbeGI", "3 - Probe GI")
SERIALIZATION_ENUM_END()
// Code Modification - Probe GI Method: Expose placement separately from diffuse and reflection selection.
SERIALIZATION_ENUM_BEGIN_NESTED(ITimeOfDay, EProbeGIMethod, "Probe Method")
SERIALIZATION_ENUM(ITimeOfDay::EProbeGIMethod::VolumetricProbes, "VolumetricProbes", "Volumetric Probes")
SERIALIZATION_ENUM(ITimeOfDay::EProbeGIMethod::SurfaceRadiosity, "SurfaceRadiosity", "Surface Radiosity")
SERIALIZATION_ENUM(ITimeOfDay::EProbeGIMethod::ScreenProbeGather, "ScreenProbeGather", "Screen Probe Gather") // Code Modification - Screen Probe Gather
SERIALIZATION_ENUM_END()
// End of Code Modification - Probe GI Method
// End of Code Modification - Independent Indirect Lighting

// Code Modification - Probe GI Ambient Occlusion: Match the existing renderer method identifiers.
enum class EProbeAOMethod { SSDO = 0, CTAO = 1, GTSSDO = 2, Reference = 3 };
SERIALIZATION_ENUM_BEGIN(EProbeAOMethod, "Screen-space AO Method")
SERIALIZATION_ENUM(EProbeAOMethod::SSDO, "SSDO", "SSDO")
SERIALIZATION_ENUM(EProbeAOMethod::CTAO, "CTAO", "CTAO")
SERIALIZATION_ENUM(EProbeAOMethod::GTSSDO, "GTSSDO", "GT-SSDO")
SERIALIZATION_ENUM(EProbeAOMethod::Reference, "Reference", "Reference (Debug)")
SERIALIZATION_ENUM_END()
// End of Code Modification - Probe GI Ambient Occlusion

namespace
{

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

// Code Modification - Ray Tracing Quality Controls: Only send edits made in the property tree to the console.
template<typename T, typename TField>
void SerializeReflectionConsoleValue(Serialization::IArchive& ar, T& displayed, TField&& field,
	const char* name, const char* label, const char* help = nullptr)
{
	ICVar* const pCVar = gEnv->pConsole ? gEnv->pConsole->GetCVar(name) : nullptr;
	if (!pCVar)
		return;

	if (ar.isOutput())
		displayed = static_cast<T>(pCVar->GetFVal());
	const T previous = static_cast<T>(pCVar->GetFVal()); // Code Modification - Probe GI Inspector: Compare against live settings on input.
	if (ar(field, name, label) && ar.isInput() && displayed != previous)
		pCVar->Set(static_cast<float>(displayed));
	// Code Modification - Environment Editor Tooltips: The legacy property tree retains the help pointer after serialization.
	ar.doc(help ? help : pCVar->GetHelp());
}
// End of Code Modification - Ray Tracing Quality Controls
// Code Modification - Probe GI Ambient Occlusion: Tune the main-view native AO without editing the renderer-wide profile.
void SerializeProbeAmbientOcclusion(Serialization::IArchive& ar)
{
	if (!gEnv->pConsole || !ar.openBlock("ProbeAmbientOcclusion", "Screen-space AO"))
		return;

	ICVar* const pEnabled = gEnv->pConsole->GetCVar("e_ti_ProbeGI_NativeAO");
	const bool wasEnabled = pEnabled && pEnabled->GetIVal() > 0;
	bool enabled = wasEnabled;
	if (ar(enabled, "ProbeAOEnabled", "Enabled") && ar.isInput() && pEnabled && enabled != wasEnabled)
		pEnabled->Set(enabled ? 1 : 0);
	ar.doc("Enable native screen-space ambient occlusion for the Probe GI main view.");

	if (enabled)
	{
		EProbeAOMethod method = EProbeAOMethod::SSDO;
		if (auto* pMethod = gEnv->pConsole->GetCVar("e_ti_ProbeGI_AOMethod"))
		{
			const auto previous = static_cast<EProbeAOMethod>(clamp_tpl(pMethod->GetIVal(), 0, 3));
			method = previous;
			if (ar(method, "ProbeAOMethod", "Method") && ar.isInput() && method != previous)
				pMethod->Set(static_cast<int>(method));
			ar.doc("Use SSDO, CTAO or GT-SSDO. Reference is intended for debugging.");
		}
		const char* radiusName = "e_ti_ProbeGI_AORadius";
		const auto* pRadius = gEnv->pConsole->GetCVar(radiusName);
		float radius = pRadius ? pRadius->GetFVal() : 1.0f;
		SerializeReflectionConsoleValue(ar, radius, yasli::Range<float>(radius, 0.05f, 5.0f),
			radiusName, "Radius (m)", "Increase the radius to keep larger contacts visible from farther away.");
		const auto* pStrength = gEnv->pConsole->GetCVar("e_ti_ProbeGI_AOStrength");
		float strength = pStrength ? pStrength->GetFVal() : 1.0f;
		SerializeReflectionConsoleValue(ar, strength, yasli::Range<float>(strength, 0.0f, 4.0f),
			"e_ti_ProbeGI_AOStrength", "Indirect Strength");
	}
	ar.closeBlock();
}
// End of Code Modification - Probe GI Ambient Occlusion

// Code Modification - Probe GI Inspector: Reuse the renderer's controls without writing them into shared environment presets.
void SerializeProbeQuality(Serialization::IArchive& ar, ITimeOfDay::EProbeGIMethod method)
{
	if (!gEnv->pConsole || !ar.openBlock("ProbeQuality", "Probe Quality"))
		return;

	float lightScale = 0.0f;
	float rayDistance = 0.0f;
	SerializeReflectionConsoleValue(ar, lightScale, yasli::Range<float>(lightScale, 0.0f, 8.0f),
		"e_ti_ProbeGI_LightScale", "Bounce Intensity");
	SerializeReflectionConsoleValue(ar, rayDistance, yasli::Range<float>(rayDistance, 2.0f, 128.0f),
		"e_ti_ProbeGI_RayDistance", "Ray Distance (m)");

	if (method == ITimeOfDay::EProbeGIMethod::VolumetricProbes)
	{
		float spacing = 0.0f;
		SerializeReflectionConsoleValue(ar, spacing, yasli::Range<float>(spacing, 0.15f, 4.0f),
			"e_ti_ProbeGI_CellSize", "Fine Grid Spacing (m)");
	}
	// Code Modification - Screen Probe Gather: Screen traces are an optional first step for this diffuse method.
	if (method == ITimeOfDay::EProbeGIMethod::ScreenProbeGather)
	{
		bool screenTraces = false;
		SerializeReflectionConsoleValue(ar, screenTraces, screenTraces,
			"e_ti_ProbeGI_ScreenTraces", "GI Screen Traces",
			"Try visible depth first. The screen probe grid and scene tracing remain active when disabled.");
	}
	// End of Code Modification - Screen Probe Gather
	ar.closeBlock();
}
// End of Code Modification - Probe GI Inspector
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
	if (pLevelEdit && pLevelEdit->available && pLevelEdit->settings.diffuseMode == int(ITimeOfDay::EDiffuseGIMode::ProbeGI)
		&& pLevelEdit->settings.reflections != ITimeOfDay::EReflectionMethod::Voxel)
		return;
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
	const bool showVoxelFields = pLevelEdit && pLevelEdit->available
		&& pLevelEdit->settings.reflections == ITimeOfDay::EReflectionMethod::Voxel;
	const bool showRayTracingFields = pLevelEdit && pLevelEdit->available
		&& pLevelEdit->settings.reflections == ITimeOfDay::EReflectionMethod::RayTracing;
	// Code Modification - Probe GI Inspector: Keep legacy serialization and choose viewport controls from the current selection.
	bool showVoxelDiffuse = !pLevelEdit || !pLevelEdit->available;
	// End of Code Modification - Probe GI Inspector
	if (pLevelEdit)
	{
		if (pLevelEdit->available)
		{
			auto& settings = pLevelEdit->settings;
			// Code Modification - Probe GI: The diffuse producer is selected independently of reflections.
			auto diffuseMode = static_cast<ITimeOfDay::EDiffuseGIMode>(settings.diffuseMode);
			if (ar(diffuseMode, "LevelDiffuseMode", "Integration Mode") && ar.isInput())
				settings.diffuseMode = static_cast<int>(diffuseMode);
			showVoxelDiffuse = diffuseMode != ITimeOfDay::EDiffuseGIMode::ProbeGI; // Code Modification - Probe GI Inspector
			ar.doc("Selects diffuse indirect lighting. Probe GI uses the triangle scene on Direct3D 11 and 12. Other renderers use Advanced Diffuse GI.");
			// Code Modification - Probe GI Method: Show the method and contact controls where they apply.
			if (diffuseMode == ITimeOfDay::EDiffuseGIMode::ProbeGI)
			{
				ar(settings.probeMethod, "LevelProbeMethod", "Probe Method");
				// Code Modification - Screen-Space Probe Gather: Describe the first tracing step independently of reflection settings.
				ar.doc("Volumetric Probes uses a world-space grid. Surface Radiosity uses geometry anchors. Screen Probe Gather places probes on the visible depth buffer and traces against scene geometry, with optional screen traces.");
				// End of Code Modification - Screen-Space Probe Gather
				SerializeProbeQuality(ar, settings.probeMethod); // Code Modification - Probe GI Inspector
				SerializeProbeAmbientOcclusion(ar);
			}
			// End of Code Modification - Probe GI Method
			ar(settings.reflections, "LevelReflections", "Reflections");
			ar.doc("Default uses environment cubemaps and available screen traces. Voxel uses voxel radiance. Ray Tracing traces scene geometry using a BVH.");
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
			if (showVoxelDiffuse || showVoxelFields || showRayTracingFields)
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
	// Code Modification - Ray Tracing Quality Controls: Expose the current triangle renderer's controls.
	if (showRayTracingFields && ar.openBlock("RayTracingQuality", "Ray Tracing Quality"))
	{
		auto& edit = *pLevelEdit;
		SerializeReflectionConsoleValue(ar, edit.preferHardwareReflections, edit.preferHardwareReflections,
			"r_RT_Reflections_Backend", "Prefer Hardware Ray Tracing", "Prefer DXR on supported DX12 hardware. The renderer uses software tracing when DXR is unavailable.");
		SerializeReflectionConsoleValue(ar, edit.reflectionRayDistance, edit.reflectionRayDistance,
			"r_RT_Reflections_MaxRayDistance", "Ray Distance", "Maximum reflection ray distance in meters.");
		SerializeReflectionConsoleValue(ar, edit.reflectionCameraDistance, edit.reflectionCameraDistance,
			"r_RT_Reflections_MaxCameraDistance", "Camera Distance", "Maximum camera distance in meters at which surfaces can receive ray-traced reflections.");
		SerializeReflectionConsoleValue(ar, edit.reflectionMinSmoothness, yasli::Range<float>(edit.reflectionMinSmoothness, 0.0f, 1.0f),
			"r_RT_Reflections_MinSmoothness", "Minimum Smoothness");
		SerializeReflectionConsoleValue(ar, edit.reflectionResolutionScale, yasli::Range<float>(edit.reflectionResolutionScale, 0.25f, 1.0f),
			"r_RT_Reflections_ResolutionScale", "Trace Resolution Scale");
		SerializeReflectionConsoleValue(ar, edit.reflectionSamples, yasli::Range<int>(edit.reflectionSamples, 1, 4),
			"r_RT_Reflections_Samples", "Software Samples");
		SerializeReflectionConsoleValue(ar, edit.reflectionDenoiser, yasli::Range<int>(edit.reflectionDenoiser, 0, 2),
			"r_RT_Reflections_Denoiser", "Denoiser", "0 = raw trace, 1 = stable, 2 = progressive (default).");
		SerializeReflectionConsoleValue(ar, edit.roughnessTraceReduction, yasli::Range<float>(edit.roughnessTraceReduction, 0.0f, 1.0f),
			"r_RT_Reflections_RoughnessTraceReduction", "Roughness Ray Reduction");
		ar.closeBlock();
	}
	// End of Code Modification - Ray Tracing Quality Controls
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
