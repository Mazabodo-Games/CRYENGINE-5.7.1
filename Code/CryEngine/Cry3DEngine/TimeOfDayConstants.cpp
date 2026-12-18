// Copyright 2018-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "TimeOfDayConstants.h"
#include "TimeOfDay.h" // Code Modification - Engine Default Values

#include <CrySerialization/IArchive.h>
#include <CrySerialization/Decorators/Range.h>
#include <CrySerialization/Decorators/Resources.h>
#include <CrySerialization/Decorators/ActionButton.h> // Code Modification - Editor Overrides Console GI Selection
#include <CrySerialization/Enum.h>
// Code Modification - GI Panel Debug Rows: The debug views are combos whose names depend on the active GI mode.
#include <CrySerialization/StringList.h>
// End of Code Modification - GI Panel Debug Rows
#include <tuple>
#include "SVO/SceneTreeManager.h" // Code Modification - GI Selector: The panel follows the effective GI choice.

// Code Modification - Independent Indirect Lighting: Register the reflection labels used by the level property tree.
// Code Modification - GI Selector Renumber: The labels carry the console numbers (r_GI, r_GI_Reflections), which start with Off. The
// enum values stored in levels are unchanged; Off is listed first only in the menu. Diffuse Off is the Active checkbox, not an entry.
SERIALIZATION_ENUM_BEGIN_NESTED(ITimeOfDay, EReflectionMethod, "Reflection Method")
// Code Modification - Single Default Reflections: Off and Default both drew the environment cubemaps with SSR, so they are one
// "Default" entry; SSR and the SVOGI Depth Trace are its own switches. Off is no longer listed, and old levels load it as Default.
SERIALIZATION_ENUM(ITimeOfDay::EReflectionMethod::Default, "Default", "1 Default")
// End of Code Modification - Single Default Reflections
SERIALIZATION_ENUM(ITimeOfDay::EReflectionMethod::Voxel, "Voxel", "2 Voxel")
SERIALIZATION_ENUM(ITimeOfDay::EReflectionMethod::RayTracing, "RayTracing", "3 Ray Traced")
SERIALIZATION_ENUM_END()
SERIALIZATION_ENUM_BEGIN_NESTED(ITimeOfDay, EDiffuseGIMode, "Diffuse GI Mode")
SERIALIZATION_ENUM(ITimeOfDay::EDiffuseGIMode::Basic, "Basic", "1 SVOGI Basic")
SERIALIZATION_ENUM(ITimeOfDay::EDiffuseGIMode::Advanced, "Advanced", "2 SVOGI Advanced")
SERIALIZATION_ENUM(ITimeOfDay::EDiffuseGIMode::ProbeGI, "ProbeGI", "3 Probe GI")
// Code Modification - GI Integration Modes: Diffuse GI modes of their own, listed beside Probe GI instead of under Probe Method.
// Code Modification - GI Selector Cost Order: Listed and numbered by cost (Surfel GI 4, Split Radiance Cascades 5), the same numbers
// as r_GI. The saved names and enum values are unchanged, so levels keep their mode.
SERIALIZATION_ENUM(ITimeOfDay::EDiffuseGIMode::SurfelGI, "SurfelGI", "4 Surfel GI")
SERIALIZATION_ENUM(ITimeOfDay::EDiffuseGIMode::SplitRadianceCascades, "SplitRadianceCascades", "5 Split Radiance Cascades")
// End of Code Modification - GI Selector Cost Order
// End of Code Modification - GI Integration Modes
SERIALIZATION_ENUM_END()
// End of Code Modification - GI Selector Renumber
// Code Modification - Probe GI Method: Expose placement separately from diffuse and reflection selection.
SERIALIZATION_ENUM_BEGIN_NESTED(ITimeOfDay, EProbeGIMethod, "Probe Method")
SERIALIZATION_ENUM(ITimeOfDay::EProbeGIMethod::VolumetricProbes, "VolumetricProbes", "Volumetric Probes")
SERIALIZATION_ENUM(ITimeOfDay::EProbeGIMethod::SurfaceRadiosity, "SurfaceRadiosity", "Surface Radiosity")
SERIALIZATION_ENUM(ITimeOfDay::EProbeGIMethod::ScreenProbeGather, "ScreenProbeGather", "Screen Probe Gather") // Code Modification - Screen Probe Gather
// Code Modification - GI Integration Modes: Split Radiance Cascades and Surfel GI are selected as Integration Mode 4 and 5, so the
// Probe Method list offers only the Probe GI methods. Saved levels that stored them as Probe Methods are migrated on load.
// End of Code Modification - GI Integration Modes
SERIALIZATION_ENUM_END()
// End of Code Modification - Probe GI Method
// End of Code Modification - Independent Indirect Lighting

// Code Modification - Probe GI Ambient Occlusion: Match the existing renderer method identifiers.
// Code Modification - RTAO: RayTraced = 4 is r_ssdoMethod 4; the values stay the console values, so nothing saved changes.
// Code Modification - Single Screen Space AO: one occluder based method is left, value 1, shown as GT-SSDO (it was listed as
// CTAO; the "CTAO" item name stays for anything that stored it). Value 2, the removed analytic occluder method, is no list item:
// NormalizeAOMethod shows and keeps it as 1, the method the renderer runs for it.
enum class EProbeAOMethod { SSDO = 0, GTSSDO = 1, LegacyAnalyticOccluders = 2, Reference = 3, RayTraced = 4 };
SERIALIZATION_ENUM_BEGIN(EProbeAOMethod, "AO Method")
// End of Code Modification - RTAO
SERIALIZATION_ENUM(EProbeAOMethod::SSDO, "SSDO", "SSDO")
SERIALIZATION_ENUM(EProbeAOMethod::GTSSDO, "CTAO", "GT-SSDO")
// End of Code Modification - Single Screen Space AO
SERIALIZATION_ENUM(EProbeAOMethod::Reference, "Reference", "Reference (Debug)")
SERIALIZATION_ENUM(EProbeAOMethod::RayTraced, "RayTraced", "RTAO (ray traced)") // Code Modification - RTAO
SERIALIZATION_ENUM_END()
// End of Code Modification - Probe GI Ambient Occlusion

// Code Modification - RTAO Hybrid Partner: the values are those of r_RTAO_ScreenDetail; 1 keeps its first meaning (GT-SSDO).
// Code Modification - Single Screen Space AO: 3 named the same method under its former name and runs as 1 (no list item).
enum class ERayTracedAOPartner { Off = 0, GTSSDO = 1, SSDO = 2, LegacyGTSSDOName = 3 };
SERIALIZATION_ENUM_BEGIN(ERayTracedAOPartner, "Screen Space Partner")
SERIALIZATION_ENUM(ERayTracedAOPartner::Off, "Off", "Off (rays only)")
SERIALIZATION_ENUM(ERayTracedAOPartner::GTSSDO, "GTSSDO", "RTAO + GT-SSDO")
SERIALIZATION_ENUM(ERayTracedAOPartner::SSDO, "SSDO", "RTAO + SSDO")
// End of Code Modification - Single Screen Space AO
SERIALIZATION_ENUM_END()
// End of Code Modification - RTAO Hybrid Partner

// Code Modification - Ambient Occlusion Group: the choices of the rows that are not plain console values.
enum class ERayTracedAOQuality { HalfCheckerboard = 0, Half = 1, Full = 2 };
SERIALIZATION_ENUM_BEGIN(ERayTracedAOQuality, "RTAO Quality")
SERIALIZATION_ENUM(ERayTracedAOQuality::HalfCheckerboard, "HalfCheckerboard", "Half resolution, checkerboard")
SERIALIZATION_ENUM(ERayTracedAOQuality::Half, "Half", "Half resolution")
SERIALIZATION_ENUM(ERayTracedAOQuality::Full, "Full", "Full resolution")
SERIALIZATION_ENUM_END()
enum class ERayTracedAORays { One = 1, Two = 2, Four = 4 };
SERIALIZATION_ENUM_BEGIN(ERayTracedAORays, "RTAO Rays Per Pixel")
SERIALIZATION_ENUM(ERayTracedAORays::One, "One", "1")
SERIALIZATION_ENUM(ERayTracedAORays::Two, "Two", "2")
SERIALIZATION_ENUM(ERayTracedAORays::Four, "Four", "4")
SERIALIZATION_ENUM_END()
enum class EAODebugView { Off = 0, FinalAO = 1, RayTracedOnly = 2, ScreenSpaceOnly = 3 };
SERIALIZATION_ENUM_BEGIN(EAODebugView, "AO Debug View")
SERIALIZATION_ENUM(EAODebugView::Off, "Off", "Off")
SERIALIZATION_ENUM(EAODebugView::FinalAO, "FinalAO", "Final AO")
SERIALIZATION_ENUM(EAODebugView::RayTracedOnly, "RayTracedOnly", "RTAO only")
SERIALIZATION_ENUM(EAODebugView::ScreenSpaceOnly, "ScreenSpaceOnly", "Screen space only")
SERIALIZATION_ENUM_END()
// The screen space methods only: the ray traced one has its own checkbox. The values are those of r_ssdoMethod.
// Code Modification - Single Screen Space AO: SSDO and GT-SSDO (value 1, formerly listed as CTAO); 2 is shown as 1.
enum class EScreenAOMethod { SSDO = 0, GTSSDO = 1, Reference = 3 };
SERIALIZATION_ENUM_BEGIN(EScreenAOMethod, "Screen Space AO Method")
SERIALIZATION_ENUM(EScreenAOMethod::SSDO, "SSDO", "SSDO")
SERIALIZATION_ENUM(EScreenAOMethod::GTSSDO, "CTAO", "GT-SSDO")
// End of Code Modification - Single Screen Space AO
SERIALIZATION_ENUM(EScreenAOMethod::Reference, "Reference", "Reference (Debug)")
SERIALIZATION_ENUM_END()
// End of Code Modification - Ambient Occlusion Group

// Code Modification - Environment RT Menu Parity: Same preset steps and debug view names as the Performance Debug menu, so
// both name the same state.
namespace
{
struct SRtQualityStep { const char* name; float scale; };
constexpr SRtQualityStep s_rtQualitySteps[] = {
	{ "Maximum FPS", 0.25f }, { "Performance", 0.50f }, { "Balanced Quality", 0.67f }, { "Maximum Quality", 1.00f } };
// Code Modification - RT Debug View Order: The list order is free of the r_RT_Reflections_Debug values, so the most used
// view (Instance Colours) comes right after Off without renumbering the console variable.
struct SRtDebugView { int value; const char* name; };
constexpr SRtDebugView s_rtDebugViews[] = {
	{ 0, "Off" }, { 2, "Instance Colours" }, { 1, "Hit Mask" }, { 3, "Hit Distance" }, { 4, "Hit Normal" },
	{ 5, "BVH Nodes Visited" }, { 6, "Hit Albedo" }, { 7, "Hit UVs" } };
// End of Code Modification - RT Debug View Order

// -1 = the scale matches no preset step (Custom).
int FindRtQualityStep(float scale)
{
	for (int i = 0; i < int(CRY_ARRAY_COUNT(s_rtQualitySteps)); ++i)
		if (fabsf(s_rtQualitySteps[i].scale - scale) < 0.005f)
			return i;
	return -1;
}

// Debug views are a look at the trace, not a level setting: a level saved in one would open in the game showing it, so this
// row edits the console variable directly and is never written to the preset.
void SerializeRtDebugView(Serialization::IArchive& ar)
{
	ICVar* const pDebug = ar.isEdit() && gEnv->pConsole ? gEnv->pConsole->GetCVar("r_RT_Reflections_Debug") : nullptr;
	if (!pDebug)
		return;
	// Code Modification - RT Debug View Order: Rows map to console values through the table; an unknown value shows Off.
	Serialization::StringList names;
	int current = 0;
	for (int i = 0; i < int(CRY_ARRAY_COUNT(s_rtDebugViews)); ++i)
	{
		names.push_back(s_rtDebugViews[i].name);
		if (s_rtDebugViews[i].value == pDebug->GetIVal())
			current = i;
	}
	Serialization::StringListValue view(names, current);
	ar(view, "RTDebugView", "RT Debug View");
	ar.doc("Shows the traced reflection data instead of the final image. Editor only, not saved with the preset.");
	if (ar.isInput() && view.index() >= 0 && view.index() != current)
		pDebug->Set(s_rtDebugViews[view.index()].value);
	// End of Code Modification - RT Debug View Order
}
}
// End of Code Modification - Environment RT Menu Parity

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

// Code Modification - Property Reset: While the editor builds reference rows, console-backed controls show the reference value
// (default or last saved) and must not write it, because that pass only describes values the user may choose to restore.
bool IsPanelReferencePass(Serialization::IArchive& ar)
{
	const auto* pLevelEdit = ar.isEdit() ? ar.context<ITimeOfDay::SLevelIndirectLightingEdit>() : nullptr;
	return pLevelEdit && pLevelEdit->consoleValueSource;
}

float ReadPanelConsoleValue(Serialization::IArchive& ar, ICVar* pCVar)
{
	const auto* pLevelEdit = ar.isEdit() ? ar.context<ITimeOfDay::SLevelIndirectLightingEdit>() : nullptr;
	string value;
	// Code Modification - Engine Default Values: A row that opted in shows its engine default in every reference pass.
	if (pLevelEdit && pLevelEdit->consoleValueSource && gEnv->p3DEngine)
	{
		if (const char* szDefault = static_cast<CTimeOfDay*>(gEnv->p3DEngine->GetTimeOfDay())->FindEngineDefaultConsoleValue(pCVar->GetName()))
			return static_cast<float>(atof(szDefault));
	}
	// End of Code Modification - Engine Default Values
	if (pLevelEdit && pLevelEdit->consoleValueSource && pLevelEdit->consoleValueSource(pCVar->GetName(), value))
		return static_cast<float>(atof(value.c_str()));
	return pCVar->GetFVal();
}
// End of Code Modification - Property Reset

// Code Modification - Engine Default Values: The opt-in for rows that reset to the engine default (see SEngineDefaultRow).
// A console row calls it before reading its value. The default is the value the console variable was registered with, before any
// configuration file, level or console change.
void UseEngineDefaultOnReset(Serialization::IArchive& ar, const char* szCVarName)
{
	const auto* const pLevelEdit = ar.isEdit() ? ar.context<ITimeOfDay::SLevelIndirectLightingEdit>() : nullptr;
	ICVar* const pCVar = pLevelEdit && gEnv->pConsole && gEnv->p3DEngine ? gEnv->pConsole->GetCVar(szCVarName) : nullptr;
	const char* const szDefault = pCVar ? pCVar->GetDefaultValue() : nullptr;
	CTimeOfDay* const pTimeOfDay = szDefault ? static_cast<CTimeOfDay*>(gEnv->p3DEngine->GetTimeOfDay()) : nullptr;
	if (pTimeOfDay && !pTimeOfDay->FindEngineDefaultConsoleValue(szCVarName))
		pTimeOfDay->RegisterEngineDefaultRow(szCVarName, szDefault);
}

// A row that is not a console variable gives its hard-coded default and the field it edits, which must be part of the level
// settings of the edit context (pLevelEdit->settings), as Discard Changes writes it after the panel pass that registered it.
// Call it before serializing the row: in a reference pass it puts the default in the field, which the editor restores afterwards.
template<class T>
void UseEngineDefaultOnReset(Serialization::IArchive& ar, const char* szRowName, T& field, const T& engineDefault)
{
	auto* const pLevelEdit = ar.isEdit() ? ar.context<ITimeOfDay::SLevelIndirectLightingEdit>() : nullptr;
	if (!pLevelEdit)
		return;
	if (pLevelEdit->consoleValueSource)
	{
		field = engineDefault;
		return;
	}
	T* const pField = &field;
	if (gEnv->p3DEngine)
		static_cast<CTimeOfDay*>(gEnv->p3DEngine->GetTimeOfDay())->RegisterEngineDefaultRow(szRowName, pLevelEdit, [pField, engineDefault]() { *pField = engineDefault; });
}
// End of Code Modification - Engine Default Values

// Code Modification - Ray Tracing Quality Controls: Only send edits made in the property tree to the console.
template<typename T, typename TField>
void SerializeReflectionConsoleValue(Serialization::IArchive& ar, T& displayed, TField&& field,
	const char* name, const char* label, const char* help = nullptr)
{
	ICVar* const pCVar = gEnv->pConsole ? gEnv->pConsole->GetCVar(name) : nullptr;
	if (!pCVar)
		return;

	if (ar.isOutput())
		displayed = static_cast<T>(ReadPanelConsoleValue(ar, pCVar)); // Code Modification - Property Reset
	const T previous = static_cast<T>(pCVar->GetFVal()); // Code Modification - Probe GI Inspector: Compare against live settings on input.
	if (ar(field, name, label) && ar.isInput() && displayed != previous && !IsPanelReferencePass(ar)) // Code Modification - Property Reset
		pCVar->Set(static_cast<float>(displayed));
	// Code Modification - Environment Editor Tooltips: The legacy property tree retains the help pointer after serialization.
	ar.doc(help ? help : pCVar->GetHelp());
}
// End of Code Modification - Ray Tracing Quality Controls
// Code Modification - Ambient Occlusion Group: One group for every GI mode. Ray traced AO and screen space AO are switched on
// and off on their own and combined when both are on. The rows map onto the console values that already drive the AO, so
// levels saved before keep their meaning. Every GI mode uses r_ssdo* (Code Modification - Independent Screen AO: no GI mode has
// an AO profile of its own). RTAO plus a screen space method is r_ssdoMethod 4 with r_RTAO_ScreenDetail naming the partner.
namespace AmbientOcclusionGroup
{
float ReadValue(Serialization::IArchive& ar, const char* name, float fallback)
{
	ICVar* const pCVar = gEnv->pConsole->GetCVar(name);
	return pCVar ? ReadPanelConsoleValue(ar, pCVar) : fallback;
}

// The value the console holds now, also during a reference pass.
float LiveValue(const char* name)
{
	ICVar* const pCVar = gEnv->pConsole->GetCVar(name);
	return pCVar ? pCVar->GetFVal() : 0.0f;
}

void WriteValue(const char* name, float value)
{
	if (ICVar* const pCVar = gEnv->pConsole->GetCVar(name))
	{
		if (pCVar->GetFVal() != value)
			pCVar->Set(value);
	}
}

// The screen space method a r_RTAO_ScreenDetail value runs, and back.
// Code Modification - Single Screen Space AO: every partner other than SSDO is GT-SSDO.
EProbeAOMethod PartnerMethod(int partner)
{
	return partner == int(ERayTracedAOPartner::SSDO) ? EProbeAOMethod::SSDO : EProbeAOMethod::GTSSDO;
}

int PartnerOf(EProbeAOMethod method)
{
	return method == EProbeAOMethod::SSDO ? int(ERayTracedAOPartner::SSDO) : int(ERayTracedAOPartner::GTSSDO);
}

// A console value of r_ssdoMethod as the method that runs: the removed 2 runs GT-SSDO.
EProbeAOMethod NormalizeAOMethod(float value)
{
	const int method = clamp_tpl(static_cast<int>(value), 0, 4);
	return method == int(EProbeAOMethod::LegacyAnalyticOccluders) ? EProbeAOMethod::GTSSDO : static_cast<EProbeAOMethod>(method);
}
// End of Code Modification - Single Screen Space AO

}


void SerializeAmbientOcclusion(Serialization::IArchive& ar) // Code Modification - Independent Screen AO: same rows in every GI mode
{
	using namespace AmbientOcclusionGroup;
	if (!gEnv->pConsole || !ar.openBlock("ProbeAmbientOcclusion", "Ambient Occlusion"))
		return;

	// Code Modification - Engine Default Values: Every console value of this group returns to its engine default, on Reset to
	// Default, Revert to Saved Value and Discard Changes alike. All of them opt in, not only the rows on screen, so Discard Changes
	// also returns the hidden ones.
	static const char* const s_engineDefaultRows[] =
	{
		"r_ssdo", "r_ssdoMethod", "r_ssdoRadius", "r_ssdoGTRadius", "r_ssdoGTMinScreenRadius", "r_ssdoAmountAmbient", "r_ssdoDebug",
		"r_RTAO_ScreenDetail", "r_RTAO_Radius", "r_RTAO_Power", "r_RTAO_Bias", "r_RTAO_MaxDistance", "r_RTAO_MaxDistanceFade",
		"r_RTAO_Quality", "r_RTAO_RaysPerPixel", "r_RTAO_TemporalFrames", "r_RTAO_FarRadius", "r_RTAO_NormalDetail",
		"r_RTAO_NormalDetailStrength", "r_RTAO_FarFallback", "r_RTAO_CombinedStrength", "r_RTAO_Debug",
	};
	for (const char* szName : s_engineDefaultRows)
		UseEngineDefaultOnReset(ar, szName);
	// End of Code Modification - Engine Default Values

	// Reference rows show the reference value and never write the console (Property Reset).
	const bool referencePass = IsPanelReferencePass(ar);
	const char* const enabledName = "r_ssdo"; // Code Modification - Independent Screen AO
	const char* const methodName = "r_ssdoMethod"; // Code Modification - Independent Screen AO
	const bool wasEnabled = ReadValue(ar, enabledName, 0.0f) > 0.0f;
	const auto storedMethod = NormalizeAOMethod(ReadValue(ar, methodName, 0.0f)); // Code Modification - Single Screen Space AO
	const int storedPartner = clamp_tpl(static_cast<int>(ReadValue(ar, "r_RTAO_ScreenDetail", 0.0f)), 0, 3);

	const bool wasRayTraced = wasEnabled && storedMethod == EProbeAOMethod::RayTraced;
	const bool wasScreenSpace = wasEnabled && (storedMethod != EProbeAOMethod::RayTraced || storedPartner != 0);
	const EProbeAOMethod storedScreenMethod = storedMethod == EProbeAOMethod::RayTraced ? PartnerMethod(storedPartner) : storedMethod;

	// Which rows exist follows the live console values in every pass, also while the reference rows are built: Reset to Default
	// and Revert to Saved Value match rows by name, so a reference with the ray traced rows hidden (its AO method differs) would
	// leave those rows without a reference and their menu entries disabled. The checkboxes still show the reference value.
	const bool liveEnabled = LiveValue(enabledName) > 0.0f;
	const auto liveMethod = NormalizeAOMethod(LiveValue(methodName)); // Code Modification - Single Screen Space AO
	const int livePartner = clamp_tpl(static_cast<int>(LiveValue("r_RTAO_ScreenDetail")), 0, 3);
	const bool showRayTraced = liveEnabled && liveMethod == EProbeAOMethod::RayTraced;
	const bool showScreenSpace = liveEnabled && (liveMethod != EProbeAOMethod::RayTraced || livePartner != 0);
	const auto liveScreenMethod = static_cast<EScreenAOMethod>(clamp_tpl(static_cast<int>(liveMethod == EProbeAOMethod::RayTraced ? PartnerMethod(livePartner) : liveMethod), 0, 3));

	bool rayTraced = wasRayTraced;
	bool screenSpace = wasScreenSpace;
	EScreenAOMethod screenMethod = static_cast<EScreenAOMethod>(clamp_tpl(static_cast<int>(storedScreenMethod), 0, 3));
	const EScreenAOMethod storedScreen = screenMethod;
	bool changed = false;
	changed |= ar(rayTraced, "AORayTraced", "Ray Traced AO") && ar.isInput() && rayTraced != wasRayTraced;
	ar.doc("Traces rays against the triangle scene (DX12 with the BVH). With Screen Space AO also on, both are combined.");

	const bool dx12 = !gEnv->pRenderer || gEnv->pRenderer->GetRenderType() == ERenderType::Direct3D12;
	if (showRayTraced)
	{
		if (!dx12)
		{
			string status = "Needs DX12: the screen space result is shown instead";
			ar(status, "RayTracedAOStatus", "!RTAO Status");
			ar.doc("The ray traced path runs on DX12 with the BVH. On other renderers GT-SSDO is shown.");
		}
		else
		{
			const char* const rayRadiusName = "r_RTAO_Radius"; // Code Modification - Independent Screen AO
			float radius = 1.5f;
			SerializeReflectionConsoleValue(ar, radius, yasli::Range<float>(radius, 0.05f, 250.0f), rayRadiusName, "Radius (m)",
				"Ray length: occluders farther than this do not darken; the occlusion fades with the hit distance.");
			float power = 1.0f;
			SerializeReflectionConsoleValue(ar, power, yasli::Range<float>(power, 0.1f, 4.0f), "r_RTAO_Power", "Power",
				"Contrast of the ray traced occlusion. 1 keeps it as traced.");
			float bias = 0.015f;
			SerializeReflectionConsoleValue(ar, bias, yasli::Range<float>(bias, 0.0f, 0.5f), "r_RTAO_Bias", "Bias (m)",
				"Distance a ray skips before it can hit: raise it to ignore self occlusion on coarse meshes.");
			// The rays never go past the BVH reach (camera distance plus ray distance of the ray traced scene), so the slider stops there.
			const float bvhReach = max(LiveValue("r_RT_Reflections_MaxCameraDistance") + LiveValue("r_RT_Reflections_MaxRayDistance"), 1.0f);
			float maxDistance = 0.0f;
			SerializeReflectionConsoleValue(ar, maxDistance, yasli::Range<float>(maxDistance, 0.0f, bvhReach), "r_RTAO_MaxDistance", "Max Distance (m)",
				"How far from the camera the rays are cast, up to the BVH reach. 0 uses the whole reach.");
			float falloff = 0.15f;
			SerializeReflectionConsoleValue(ar, falloff, yasli::Range<float>(falloff, 0.01f, 1.0f), "r_RTAO_MaxDistanceFade", "Falloff (fade at max distance)",
				"Part of the max distance over which the ray traced occlusion fades out.");
			if (ICVar* const pQuality = gEnv->pConsole->GetCVar("r_RTAO_Quality"))
			{
				const auto previous = static_cast<ERayTracedAOQuality>(clamp_tpl(static_cast<int>(ReadPanelConsoleValue(ar, pQuality)), 0, 2));
				ERayTracedAOQuality quality = previous;
				if (ar(quality, "r_RTAO_Quality", "Quality") && ar.isInput() && quality != previous && !referencePass)
					pQuality->Set(static_cast<int>(quality));
				ar.doc("Resolution of the rays. Full resolution is sharper and costs about twice as much.");
			}
			if (ICVar* const pRays = gEnv->pConsole->GetCVar("r_RTAO_RaysPerPixel"))
			{
				const int stored = static_cast<int>(ReadPanelConsoleValue(ar, pRays));
				const auto previous = stored >= 4 ? ERayTracedAORays::Four : (stored >= 2 ? ERayTracedAORays::Two : ERayTracedAORays::One);
				ERayTracedAORays rays = previous;
				if (ar(rays, "r_RTAO_RaysPerPixel", "Rays Per Pixel") && ar.isInput() && rays != previous && !referencePass)
					pRays->Set(static_cast<int>(rays));
				ar.doc("Rays traced per pixel. More rays show less noise; each one adds its trace cost.");
			}
			int temporalFrames = 32;
			SerializeReflectionConsoleValue(ar, temporalFrames, yasli::Range<int>(temporalFrames, 1, 64), "r_RTAO_TemporalFrames", "Temporal Frames",
				"Frames the history accumulates. Fewer react faster to motion and show more noise.");
			float farRadius = 0.0f;
			SerializeReflectionConsoleValue(ar, farRadius, yasli::Range<float>(farRadius, 0.0f, 250.0f), "r_RTAO_FarRadius", "Far Radius (m)",
				"0 off. A cheap second ray on a quarter of the pixels adds the occlusion of distant geometry up to this distance.");
			// A screen space partner already brings its own normal map detail and covers the pixels beyond the reach, so
			// these two rows only act on the rays alone.
			if (!showScreenSpace)
			{
				bool normalDetail = false;
				SerializeReflectionConsoleValue(ar, normalDetail, normalDetail, "r_RTAO_NormalDetail", "Normal Map Detail",
					"Adds the relief of normal maps (rock, bark, planks) that the rays cannot see. A few depth reads per pixel.");
				if (LiveValue("r_RTAO_NormalDetail") > 0.0f)
				{
					float detailStrength = 2.0f;
					SerializeReflectionConsoleValue(ar, detailStrength, yasli::Range<float>(detailStrength, 0.0f, 4.0f), "r_RTAO_NormalDetailStrength",
						"Normal Map Detail Strength", "How strongly the normal map relief darkens.");
				}
				bool farFallback = false;
				SerializeReflectionConsoleValue(ar, farFallback, farFallback, "r_RTAO_FarFallback", "Far Fallback",
					"GT-SSDO keeps running so the pixels beyond the ray reach get its occlusion. Costs one GT-SSDO pass.");
			}
		}
	}

	changed |= ar(screenSpace, "AOScreenSpace", "Screen Space AO") && ar.isInput() && screenSpace != wasScreenSpace;
	ar.doc("Occlusion from the depth buffer. With Ray Traced AO also on, it adds the small contacts on top of the rays.");
	if (showScreenSpace)
	{
		changed |= ar(screenMethod, "ProbeAOMethod", "Method") && ar.isInput() && screenMethod != storedScreen;
		ar.doc("SSDO is the original method, GT-SSDO adds the normal map detail. Reference is for debugging."); // Code Modification - Single Screen Space AO
		{
			const char* const radiusName = liveScreenMethod == EScreenAOMethod::SSDO ? "r_ssdoRadius" : "r_ssdoGTRadius"; // Code Modification - Independent Screen AO
			float radius = 1.0f;
			SerializeReflectionConsoleValue(ar, radius, yasli::Range<float>(radius, 0.05f, 5.0f), radiusName, "Radius (m)",
				"Increase the radius to keep larger contacts visible from farther away.");
		}
		// Code Modification - Screen AO Min Screen Radius: GT-SSDO only; the original SSDO has its own minimum.
		if (liveScreenMethod == EScreenAOMethod::GTSSDO) // Code Modification - Single Screen Space AO
		{
			float minScreenRadius = 0.0f;
			SerializeReflectionConsoleValue(ar, minScreenRadius, yasli::Range<float>(minScreenRadius, 0.0f, 0.2f), "r_ssdoGTMinScreenRadius",
				"Min Screen Radius", "Smallest size on screen (part of the screen height) the AO keeps far away, so distant rocks and trees stay shaded. 0 is off.");
		}
		// End of Code Modification - Screen AO Min Screen Radius
		if (showRayTraced && dx12)
		{
			float combined = 1.0f;
			SerializeReflectionConsoleValue(ar, combined, yasli::Range<float>(combined, 0.0f, 1.0f), "r_RTAO_CombinedStrength", "Combined Strength",
				"How much the screen space AO darkens on top of the rays. 1 keeps the darker of both.");
		}
	}

	if (showRayTraced || showScreenSpace)
	{
		const char* const strengthName = "r_ssdoAmountAmbient"; // Code Modification - Independent Screen AO
		float strength = 1.0f;
		SerializeReflectionConsoleValue(ar, strength, yasli::Range<float>(strength, 0.0f, 4.0f), strengthName,
			"Strength", "How strongly the occlusion darkens the indirect lighting.");

		// Session only: r_ssdoDebug and r_RTAO_Debug are not saved with the level.
		const int ssdoDebug = static_cast<int>(ReadValue(ar, "r_ssdoDebug", 0.0f));
		const int rtaoDebug = static_cast<int>(ReadValue(ar, "r_RTAO_Debug", 0.0f));
		const EAODebugView previousView = ssdoDebug != 1 ? EAODebugView::Off
			: (rtaoDebug == 2 ? EAODebugView::RayTracedOnly : (rtaoDebug == 6 ? EAODebugView::ScreenSpaceOnly : EAODebugView::FinalAO));
		EAODebugView view = previousView;
		if (ar(view, "AODebugView", "Debug View (session only)") && ar.isInput() && view != previousView && !referencePass)
		{
			WriteValue("r_ssdoDebug", view == EAODebugView::Off ? 0.0f : 1.0f);
			WriteValue("r_RTAO_Debug", view == EAODebugView::RayTracedOnly ? 2.0f : (view == EAODebugView::ScreenSpaceOnly ? 6.0f : 0.0f));
		}
		ar.doc("Shows the AO buffer instead of the image. RTAO only and Screen space only need both kinds of AO on. Not saved.");
	}

	if (changed && !referencePass)
	{
		if (!rayTraced && !screenSpace)
			WriteValue(enabledName, 0.0f);
		else
		{
			WriteValue(enabledName, 1.0f);
			if (rayTraced)
			{
				WriteValue(methodName, float(int(EProbeAOMethod::RayTraced)));
				WriteValue("r_RTAO_ScreenDetail", screenSpace ? float(PartnerOf(static_cast<EProbeAOMethod>(screenMethod))) : 0.0f);
			}
			else
			{
				WriteValue(methodName, float(int(screenMethod)));
				WriteValue("r_RTAO_ScreenDetail", 0.0f);
			}
		}
	}
	ar.closeBlock();
}
// End of Code Modification - Ambient Occlusion Group

// Code Modification - GI Panel Debug Rows: Defined below with the debug view lists.
void SerializeProbeGIDebugRows(Serialization::IArchive& ar, ITimeOfDay::EProbeGIMethod method);
// End of Code Modification - GI Panel Debug Rows

// Code Modification - Probe GI Inspector: Reuse the renderer's controls without writing them into shared environment presets.
void SerializeProbeQuality(Serialization::IArchive& ar, ITimeOfDay::EProbeGIMethod method)
{
	// Code Modification - GI Quality Group Label: Surfel GI and Split Radiance Cascades use no probes, so the group is named after
	// the active GI method. The block name stays "ProbeQuality" so saved editor state and existing rows keep working.
	const char* szQualityLabel = "Probe Quality";
	if (method == ITimeOfDay::EProbeGIMethod::SurfelGI)
		szQualityLabel = "Surfel GI Quality";
	else if (method == ITimeOfDay::EProbeGIMethod::SplitRadianceCascades)
		szQualityLabel = "Radiance Cascades Quality";
	if (!gEnv->pConsole || !ar.openBlock("ProbeQuality", szQualityLabel))
		return;
	// End of Code Modification - GI Quality Group Label
	// Code Modification - Engine Default Values: Reset to Default on these rows restores the registered default of each console
	// value, not a configuration, level or command line value.
	static const char* const s_engineDefaultRows[] =
	{
		"e_ti_ProbeGI_LightScale", "e_ti_ProbeGI_RayDistance", "e_ti_ProbeGI_CellSize", "e_ti_ProbeGI_ScreenTraces", "e_ti_ProbeGI_Performance",
		"e_ti_ProbeGI_Relocation", "e_ti_ProbeGI_Classification", "e_ti_ProbeGI_SmoothWeights", "e_ti_ProbeGI_FireflyClamp",
		"e_ti_ProbeGI_ScreenProbeAtrous", "e_ti_ProbeGI_ScreenProbeLongHistory", "e_ti_ProbeGI_ScreenProbeOwnsSky", "e_ti_ProbeGI_ScreenProbeRIS",
		"e_ti_ProbeGI_ScreenProbeNearField",
		"e_ti_SRC_ProbeSpacing", "e_ti_SRC_Cascades", "e_ti_SRC_HistorySamples", "e_ti_SRC_BounceGain", "e_ti_SRC_Performance",
		"e_ti_SurfelGI_RaysPerSurfel", "e_ti_SurfelGI_HistoryFrames", "e_ti_SurfelGI_SurfelPixelRadius", "e_ti_SurfelGI_MultiBounce",
		"e_ti_SurfelGI_PathGuiding", "e_ti_SurfelGI_ExactHitLookup", "e_ti_SurfelGI_Performance",
	};
	for (const char* szName : s_engineDefaultRows)
		UseEngineDefaultOnReset(ar, szName);
	// End of Code Modification - Engine Default Values

	float lightScale = 0.0f;
	float rayDistance = 0.0f;
	SerializeReflectionConsoleValue(ar, lightScale, yasli::Range<float>(lightScale, 0.0f, 8.0f),
		"e_ti_ProbeGI_LightScale", "Bounce Intensity");
	// Code Modification - GI Slider Wiring: Split Radiance Cascades traces to e_ti_SRC_MaxDistance; this value only sizes its BVH
	// coverage, so the slider had no visible effect in that mode (0.5% image change in the slider sweep).
	if (method != ITimeOfDay::EProbeGIMethod::SplitRadianceCascades)
	{
		SerializeReflectionConsoleValue(ar, rayDistance, yasli::Range<float>(rayDistance, 2.0f, 128.0f),
			"e_ti_ProbeGI_RayDistance", "Ray Distance (m)");
	}
	// End of Code Modification - GI Slider Wiring

	if (method == ITimeOfDay::EProbeGIMethod::VolumetricProbes)
	{
		float spacing = 0.0f;
		SerializeReflectionConsoleValue(ar, spacing, yasli::Range<float>(spacing, 0.15f, 4.0f),
			"e_ti_ProbeGI_CellSize", "Fine Grid Spacing (m)");
		// Code Modification - GI Panel Feature Rows: The on/off features of the volumetric grid. They edit console values that the
		// level saves in ModeSettings when they differ from the default, so each level keeps its own choice.
		bool relocation = false;
		SerializeReflectionConsoleValue(ar, relocation, relocation, "e_ti_ProbeGI_Relocation", "Relocation",
			"Moves probes stuck inside geometry or against a wall to free space in their cell, using the rays already traced.");
		bool classification = false;
		SerializeReflectionConsoleValue(ar, classification, classification, "e_ti_ProbeGI_Classification", "Classification",
			"Probes stuck in geometry or far from any surface update rarely, so the update budget goes to useful probes.");
		bool smoothWeights = false;
		SerializeReflectionConsoleValue(ar, smoothWeights, smoothWeights, "e_ti_ProbeGI_SmoothWeights", "Smooth Weights",
			"Blends about ten probes with a smooth falloff instead of eight trilinear corners; hides the grid, about 3x the probe reads.");
		bool fireflyClamp = false;
		SerializeReflectionConsoleValue(ar, fireflyClamp, fireflyClamp, "e_ti_ProbeGI_FireflyClamp", "Firefly Clamp",
			"Limits a probe update to twice its history so a few rays on a small bright spot do not flash.");
		// End of Code Modification - GI Panel Feature Rows
	}
	// Code Modification - Screen Probe Gather: Screen traces are an optional first step for this diffuse method.
	if (method == ITimeOfDay::EProbeGIMethod::ScreenProbeGather)
	{
		bool screenTraces = false;
		SerializeReflectionConsoleValue(ar, screenTraces, screenTraces,
			"e_ti_ProbeGI_ScreenTraces", "GI Screen Traces",
			"Try visible depth first. The screen probe grid and scene tracing remain active when disabled.");
		// Code Modification - GI Panel Feature Rows: The on/off features of the screen probes, saved per level like the rows above.
		// The a-trous passes only run with the temporal filtering (e_ti_ProbeGI_ScreenProbeFiltering 2), so the row is hidden otherwise.
		const ICVar* const pFiltering = gEnv->pConsole->GetCVar("e_ti_ProbeGI_ScreenProbeFiltering");
		if (!pFiltering || pFiltering->GetIVal() == 2)
		{
			bool atrous = false;
			SerializeReflectionConsoleValue(ar, atrous, atrous, "e_ti_ProbeGI_ScreenProbeAtrous", "A-trous Filter",
				"Two edge-aware filter passes over the accumulated screen probes; less noise without blurring edges.");
		}
		bool longHistory = false;
		SerializeReflectionConsoleValue(ar, longHistory, longHistory, "e_ti_ProbeGI_ScreenProbeLongHistory", "Long History",
			"Keeps up to 96 frames of probe history, clamped to the neighbourhood so lighting changes still show at once.");
		bool ownsSky = false;
		SerializeReflectionConsoleValue(ar, ownsSky, ownsSky, "e_ti_ProbeGI_ScreenProbeOwnsSky", "GI Owns Sky",
			"Screen probe rays that leave the scene take the sky light; the environment ambient is not counted twice.");
		bool ris = false;
		SerializeReflectionConsoleValue(ar, ris, ris, "e_ti_ProbeGI_ScreenProbeRIS", "RIS Light Sampling",
			"Each ray hit shadow tests one local light chosen by importance instead of every light in range.");
		// Code Modification - Screen Probe Near Field
		bool nearField = false;
		SerializeReflectionConsoleValue(ar, nearField, nearField, "e_ti_ProbeGI_ScreenProbeNearField", "Near Field + World Probes",
			"Traces probe rays a short distance and takes the farther light from the volumetric probe field; faster, less noise.");
		// End of Code Modification - Screen Probe Near Field
		// End of Code Modification - GI Panel Feature Rows
	}
	// End of Code Modification - Screen Probe Gather
	// Code Modification - Surfel GI: Controls of the surfel cache. They edit console values, which the level saves with its GI mode (GI Mode Persistence).
	if (method == ITimeOfDay::EProbeGIMethod::SurfelGI)
	{
		int raysPerSurfel = 0;
		SerializeReflectionConsoleValue(ar, raysPerSurfel, yasli::Range<int>(raysPerSurfel, 1, 64),
			"e_ti_SurfelGI_RaysPerSurfel", "Rays per Surfel Update");
		int history = 0;
		SerializeReflectionConsoleValue(ar, history, yasli::Range<int>(history, 2, 256),
			"e_ti_SurfelGI_HistoryFrames", "Surfel History (updates)");
		float pixelRadius = 0.0f;
		SerializeReflectionConsoleValue(ar, pixelRadius, yasli::Range<float>(pixelRadius, 2.0f, 64.0f),
			"e_ti_SurfelGI_SurfelPixelRadius", "Surfel Size (pixels)");
		// Code Modification - GI Debug Views For Every Mode: The numeric Surfel Debug View moved under Performance as a named Debug View.
		// Code Modification - GI Panel Feature Rows: The on/off features of the surfel cache; the e_ti_SurfelGI_ prefix rule saves them.
		bool multiBounce = false;
		SerializeReflectionConsoleValue(ar, multiBounce, multiBounce, "e_ti_SurfelGI_MultiBounce", "Multi Bounce",
			"Feeds the surfel light at ray hits back for every further bounce; off keeps one bounce.");
		bool pathGuiding = false;
		SerializeReflectionConsoleValue(ar, pathGuiding, pathGuiding, "e_ti_SurfelGI_PathGuiding", "Path Guiding",
			"Steers part of each surfel's rays towards the bright directions it has learned; off samples the cosine only.");
		bool exactHitLookup = false;
		SerializeReflectionConsoleValue(ar, exactHitLookup, exactHitLookup, "e_ti_SurfelGI_ExactHitLookup", "Exact Hit Lookup",
			"Each ray hit scans the surfels of its cell with a visibility test for the bounce term; several ms more.");
		// End of Code Modification - GI Panel Feature Rows
	}
	// End of Code Modification - Surfel GI
	// Code Modification - Split Radiance Cascades: Controls of mode 4. They edit console values, which the level saves with its GI mode (GI Mode Persistence).
	if (method == ITimeOfDay::EProbeGIMethod::SplitRadianceCascades)
	{
		float spacing = 0.0f;
		SerializeReflectionConsoleValue(ar, spacing, yasli::Range<float>(spacing, 0.1f, 2.0f),
			"e_ti_SRC_ProbeSpacing", "Probe Spacing (m)", "Cascade 0 spacing near the camera; farther probes double it per octave of distance.");
		int cascades = 0;
		SerializeReflectionConsoleValue(ar, cascades, yasli::Range<int>(cascades, 2, 5),
			"e_ti_SRC_Cascades", "Cascades");
		float history = 0.0f;
		SerializeReflectionConsoleValue(ar, history, yasli::Range<float>(history, 8.0f, 1024.0f),
			"e_ti_SRC_HistorySamples", "History (samples per direction)", "Higher is calmer with a still camera; lower follows moving lights faster.");
		float bounce = 0.0f;
		SerializeReflectionConsoleValue(ar, bounce, yasli::Range<float>(bounce, 0.0f, 0.98f),
			"e_ti_SRC_BounceGain", "Multiple Bounces", "0 keeps a single bounce.");
		// Code Modification - GI Debug Views For Every Mode: The numeric Cascades Debug View moved under Performance as a named Debug View.
	}
	// End of Code Modification - Split Radiance Cascades
	// Code Modification - GI Performance Levels: Cost level of the active mode. Each mode has its own console value, so switching
	// modes never carries one mode's level into another; level 0 is the original path of every mode.
	{
		const char* performanceName = "e_ti_ProbeGI_Performance";
		const char* performanceHelp = "0 original path. 1 slower update rotation, same look once converged. 2 and 3 fewer rays per probe.";
		if (method == ITimeOfDay::EProbeGIMethod::SplitRadianceCascades)
		{
			performanceName = "e_ti_SRC_Performance";
			performanceHelp = "0 original path. 1 exact rewrites and fewer rays for converged directions, same look. 2 half-resolution gather with edge-aware upsample. 3 lower ray budget. 4 coarser grid at 4K, fewest rays."; // Code Modification - Split Radiance Cascades Performance Level 4
		}
		else if (method == ITimeOfDay::EProbeGIMethod::SurfelGI)
		{
			performanceName = "e_ti_SurfelGI_Performance";
			performanceHelp = "0 original path. 1 visible surfels refreshed half as often, same look once converged. 2 half the rays per update. 3 coarser gather. 4 quarter rays, coarsest gather, fewer filter passes."; // Code Modification - Surfel GI Performance Level 4
		}
		int performance = 0;
		// Code Modification - GI Performance Level 4: Surfel GI and Split Radiance Cascades have a fourth level.
		const int maxPerformance = method == ITimeOfDay::EProbeGIMethod::SplitRadianceCascades || method == ITimeOfDay::EProbeGIMethod::SurfelGI ? 4 : 3;
		SerializeReflectionConsoleValue(ar, performance, yasli::Range<int>(performance, 0, maxPerformance), performanceName, "Performance", performanceHelp);
		// End of Code Modification - GI Performance Level 4
	}
	// End of Code Modification - GI Performance Levels
	SerializeProbeGIDebugRows(ar, method); // Code Modification - GI Panel Debug Rows: Under Performance, as the other modes have theirs.
	ar.closeBlock();
}
// End of Code Modification - Probe GI Inspector

// Code Modification - GI Panel Debug Rows: Debug views picked by name instead of by number, for the GI mode that runs. They edit
// the console value directly and are session only: GI Mode Persistence never saves them, and a level load turns them off again
// (CTimeOfDay::LoadLevelGIValues), so a debug view left on can never ship inside a level.
struct SGIDebugViewEntry
{
	int         value;
	const char* label;
};

// Shows a combo bound to an integer console variable. Returns the value now in effect (the reference value during the reference
// pass), or -1 when the variable does not exist, in which case no row is shown.
int SerializeGIDebugViewCombo(Serialization::IArchive& ar, const char* cvarName, const char* label,
	const SGIDebugViewEntry* entries, size_t entryCount, const char* help)
{
	ICVar* const pCVar = gEnv->pConsole ? gEnv->pConsole->GetCVar(cvarName) : nullptr;
	if (!pCVar)
		return -1;

	// The reference pass shows the reference value (off), so the row's reset arrow can restore it.
	const bool referencePass = IsPanelReferencePass(ar);
	const int shown = static_cast<int>(ReadPanelConsoleValue(ar, pCVar));
	Serialization::StringList names;
	int index = -1;
	for (size_t i = 0; i < entryCount; ++i)
	{
		names.push_back(string(entries[i].label));
		if (entries[i].value == shown)
			index = static_cast<int>(i);
	}
	// A value typed in the console that the list does not name is shown as it is, instead of being silently replaced.
	if (index < 0)
	{
		string other;
		other.Format("Console value %d", shown);
		names.push_back(other);
		index = static_cast<int>(names.size()) - 1;
	}
	Serialization::StringListValue selection(names, index);
	if (ar(selection, cvarName, label) && ar.isInput() && !referencePass)
	{
		const int chosen = selection.index();
		if (chosen >= 0 && static_cast<size_t>(chosen) < entryCount && entries[chosen].value != pCVar->GetIVal())
			pCVar->Set(entries[chosen].value);
	}
	// The legacy property tree keeps the help pointer after serialization, so only string literals are passed here.
	ar.doc(help);
	return referencePass ? shown : pCVar->GetIVal();
}

// Code Modification - GI Debug Views For Every Mode: Probe GI, Surfel GI and Split Radiance Cascades share this row; SVOGI has its own.
// Probe GI (r_GI 3): Each Probe method lists only the views that
// apply to it, and the row is hidden for a method without views.
void SerializeProbeGIDebugRows(Serialization::IArchive& ar, ITimeOfDay::EProbeGIMethod method)
{
	if (!gEnv->pConsole)
		return;
	static const SGIDebugViewEntry s_volumetricViews[] =
	{
		{ 0, "Off" }, { 1, "Probe Spheres" }, { 2, "Valid Probes by Cascade" }, { 3, "Cached Irradiance" }, { 4, "Placement Status" },
	};
	static const SGIDebugViewEntry s_surfaceViews[] =
	{
		{ 0, "Off" }, { 5, "Irradiance Near Visible Surfaces" }, { 6, "Surface Radiosity Anchors" },
	};
	// Code Modification - Screen Probe Debug Views: Values 7 to 15 inspect each stage of Screen Probe Gather, the tools for
	// finding where its cost and noise come from.
	static const SGIDebugViewEntry s_screenProbeViews[] =
	{
		{ 0, "Off" }, { 7, "Screen Probe Placement" }, { 8, "Probe Radiance (raw)" },
		{ 9, "Probe Radiance (after spatial filter)" }, { 10, "Probe Radiance (after temporal)" },
		{ 11, "Ray Hit Type (red screen, green BVH, blue miss, white world field)" }, { 12, "Hit Distance" },
		{ 13, "History Length (red new, blue full)" }, { 14, "Spatial Noise" }, { 15, "BVH Traversal Cost" },
	};
	// End of Code Modification - Screen Probe Debug Views
	// Code Modification - GI Debug Views For Every Mode: Surfel GI and Split Radiance Cascades get the same named Debug View under
	// Performance as Probe GI, on their own console values (their numbers were only explained in a tooltip before).
	if (method == ITimeOfDay::EProbeGIMethod::SurfelGI)
	{
		static const SGIDebugViewEntry s_surfelViews[] =
		{
			{ 0, "Off" }, { 1, "Surfels" }, { 2, "Coverage" }, { 3, "Variance and History" }, { 4, "Grid Cascade" },
		};
		SerializeGIDebugViewCombo(ar, "e_ti_SurfelGI_Debug", "Debug View", s_surfelViews, CRY_ARRAY_COUNT(s_surfelViews),
			"Surfel GI debug display (e_ti_SurfelGI_Debug); replaces the diffuse GI. Not saved; turned off on level load.");
		return;
	}
	if (method == ITimeOfDay::EProbeGIMethod::SplitRadianceCascades)
	{
		static const SGIDebugViewEntry s_cascadeViews[] =
		{
			{ 0, "Off" }, { 1, "Irradiance (no AO)" }, { 2, "Probe Coverage" }, { 3, "Distance LOD" }, { 4, "History" }, { 5, "Normal Class" },
		};
		SerializeGIDebugViewCombo(ar, "e_ti_SRC_Debug", "Debug View", s_cascadeViews, CRY_ARRAY_COUNT(s_cascadeViews),
			"Radiance Cascades debug display (e_ti_SRC_Debug); replaces the diffuse GI. Not saved; turned off on level load.");
		return;
	}
	// End of Code Modification - GI Debug Views For Every Mode
	const SGIDebugViewEntry* entries = nullptr;
	size_t entryCount = 0;
	const char* help = "Probe GI debug display (e_ti_ProbeGI_DebugProbes). Not saved; turned off on level load.";
	if (method == ITimeOfDay::EProbeGIMethod::VolumetricProbes)
	{
		entries = s_volumetricViews;
		entryCount = CRY_ARRAY_COUNT(s_volumetricViews);
	}
	else if (method == ITimeOfDay::EProbeGIMethod::SurfaceRadiosity)
	{
		entries = s_surfaceViews;
		entryCount = CRY_ARRAY_COUNT(s_surfaceViews);
	}
	else if (method == ITimeOfDay::EProbeGIMethod::ScreenProbeGather)
	{
		entries = s_screenProbeViews;
		entryCount = CRY_ARRAY_COUNT(s_screenProbeViews);
		help = "Probe GI debug display (e_ti_ProbeGI_DebugProbes). The screen probe views replace the diffuse GI with one colour per "
			"probe; heat maps run blue (low) to red (high). Not saved; turned off on level load.";
	}
	if (!entries)
		return;

	// A view of another Probe method left on after the method changed is turned off, so the list always shows the value in effect.
	ICVar* const pDebugProbes = gEnv->pConsole->GetCVar("e_ti_ProbeGI_DebugProbes");
	if (!pDebugProbes)
		return;
	if (!IsPanelReferencePass(ar))
	{
		bool listed = false;
		for (size_t i = 0; i < entryCount; ++i)
			listed |= entries[i].value == pDebugProbes->GetIVal();
		if (!listed)
			pDebugProbes->Set(0);
	}
	const int debugProbes = SerializeGIDebugViewCombo(ar, "e_ti_ProbeGI_DebugProbes", "Debug View", entries, entryCount, help);
	// The sphere options are read only by the sphere renderer (e_ti_ProbeGI_DebugProbes 1 with the Volumetric method).
	if (method == ITimeOfDay::EProbeGIMethod::VolumetricProbes && debugProbes == 1)
	{
		static const SGIDebugViewEntry s_sphereColors[] =
		{
			{ 0, "White" }, { 1, "Relocation" }, { 2, "Distance" }, { 3, "Backfaces" }, { 4, "Irradiance" }, { 5, "State" }, { 6, "Age" },
		};
		const int sphereColor = SerializeGIDebugViewCombo(ar, "e_ti_ProbeGI_DebugProbeView", "Sphere Color", s_sphereColors, CRY_ARRAY_COUNT(s_sphereColors),
			"White: matte ball lit by the sun. Relocation: offset green to red. Distance: blue near to red far. Backfaces: share of rays "
			"hitting back faces. Irradiance: stored light per direction. State: green active, yellow low priority, red stuck. Age: frames since the last trace.");
		// The mirror material replaces only the white ball; the coloured views are unlit.
		if (sphereColor == 0)
		{
			bool mirror = false;
			SerializeReflectionConsoleValue(ar, mirror, mirror, "e_ti_ProbeGI_DebugProbeMirror", "Mirror Spheres",
				"Draws the white spheres as perfect mirrors that show the reflections.");
		}
		bool nearestCascade = true;
		SerializeReflectionConsoleValue(ar, nearestCascade, nearestCascade, "e_ti_ProbeGI_DebugProbeNearestCascade", "Nearest Cascade Only",
			"Draws only the finest cascade (cheap, the probes that light nearby surfaces); cleared draws every cascade.");
	}
}
// End of Code Modification - GI Panel Debug Rows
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
	const auto activeBefore = active; // Code Modification - Editor Overrides Console GI Selection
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
	// Code Modification - Preset Ray Tracing Quality: Reset optional tuning together with the other preset defaults.
	reflectionQuality = {};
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

// Code Modification - Preset Ray Tracing Quality: Keep archive fields independent from the live console.
void SReflectionQualityPreset::Serialize(Serialization::IArchive& ar)
{
	const auto previous = *this;
	if (!ar.isEdit())
		ar(authored, "Authored");
	// Code Modification - Environment RT Menu Parity: Rows follow the Performance Debug menu order.
	SerializeRtDebugView(ar);
	if (ar.isEdit())
	{
		// Derived from the trace resolution, so the preset name can never disagree with the saved scale.
		Serialization::StringList names;
		for (const auto& step : s_rtQualitySteps)
			names.push_back(step.name);
		names.push_back("Custom");
		const int current = FindRtQualityStep(resolutionScale);
		Serialization::StringListValue choice(names, current < 0 ? int(names.size()) - 1 : current);
		ar(choice, "RTQualityPreset", "RT Quality Preset");
		ar.doc("Same steps as the Performance Debug menu: they set the trace resolution. "
		       "Editing the resolution by hand shows Custom.");
		if (ar.isInput() && choice.index() >= 0 && choice.index() < int(CRY_ARRAY_COUNT(s_rtQualitySteps)) && choice.index() != current)
			resolutionScale = s_rtQualitySteps[choice.index()].scale;
	}
	ar(characters, "Characters", "Characters in Reflections");
	ar.doc("Animated characters and their attachments appear in ray-traced reflections.");
	ar(vegetation, "Vegetation", "Vegetation in Reflections");
	ar.doc("Vegetation appears in ray-traced reflections. Off is cheaper with dense foliage.");
	// End of Code Modification - Environment RT Menu Parity
	// Code Modification - RT Backend Console Only: The backend row was removed; r_RT_Reflections_Backend (default 1) decides it.
	// End of Code Modification - RT Backend Console Only
	ar(rayDistance, "RayDistance", "Ray Distance");
	ar.doc("Maximum reflection ray distance in meters.");
	ar(cameraDistance, "CameraDistance", "Camera Distance");
	ar.doc("Maximum camera distance for ray-traced reflections, in meters.");
	// Code Modification - Environment RT Menu Parity: Mirror bounces and the fill for what the bounce limit cuts belong together.
	// Each extra bounce runs the full hit shader (the first one about 5 ms at 4K on woodland), so 0 stays the default.
	{
		int bounces = int(clamp_tpl(mirrorBounces, 0.0f, 12.0f));
		ar(yasli::Range<int>(bounces, 0, 12), "MirrorBounces", "Additional Mirror Bounces");
		ar.doc("Reflections inside reflections. 0 = off (fastest), 1 to 12 = extra mirror bounces.");
		if (ar.isInput())
			mirrorBounces = float(bounces);
	}
	ar(environmentAtUnresolved, "EnvironmentAtUnresolvedHits", "Environment at Unresolved Hits");
	ar.doc("Fills what the bounce limit or a skipped ray leaves out with local probes and sky.");
	ar(yasli::Range<float>(voxelFallback, 0.0f, 1.0f), "VoxelFallback", "Voxel Fallback");
	ar.doc("0 = off. Above 0 the voxel reflection shows where ray-traced coverage fades out.");
	ar(sunShadows, "SunShadows", "Sun Shadows in Reflections");
	ar.doc("On: the sun on a reflected surface is shadowed by a ray (crisp). Off: by a voxel cone only.");
	// End of Code Modification - Environment RT Menu Parity
	ar(yasli::Range<float>(minSmoothness, 0.0f, 1.0f), "MinimumSmoothness", "Minimum Smoothness");
	ar(yasli::Range<float>(resolutionScale, 0.25f, 1.0f), "ResolutionScale", "Trace Resolution Scale");
	ar(yasli::Range<int>(samples, 1, 4), "SoftwareSamples", "Software Samples");
	// Code Modification - RT Reflections NRD Denoiser: Presets can select the NRD mode.
	ar(yasli::Range<int>(denoiser, 0, 3), "Denoiser", "Denoiser");
	// Code Modification - RT Reflections Denoiser Status: Name what each mode filters.
	ar.doc("0 = raw trace. 1 = stable: fills skipped pixels and blurs rough receivers, looks like 0 on mirrors. "
	       "2 = progressive: rough reflections converge over frames. 3 = NRD ReLAX (D3D12 with NRD.dll/NRI.dll, otherwise 2).");
	// End of Code Modification - RT Reflections Denoiser Status
	// End of Code Modification - RT Reflections NRD Denoiser
	// Code Modification - NRD Denoiser Rows: Only denoiser 3 reads these, so they appear only while it is selected.
	if (denoiser == 3)
	{
		ar(yasli::Range<int>(nrdHistoryFrames, 0, 255), "NrdHistoryFrames", "Denoiser NRD History Frames");
		ar.doc("Frames blended over time. Fewer = sharper and less ghosting, more noise. 30 = default.");
		ar(yasli::Range<int>(nrdFastHistoryFrames, 0, 255), "NrdFastHistoryFrames", "Denoiser NRD Fast History Frames");
		ar.doc("Short history that limits the main one. Fewer = reacts faster to change. 6 = default.");
		ar(yasli::Range<float>(nrdBlurRadius, 0.0f, 100.0f), "NrdBlurRadius", "Denoiser NRD Blur Radius");
		ar.doc("Pre-blur radius in pixels. Smaller = more detail, more noise. 50 = default.");
		ar(yasli::Range<int>(nrdSpatialPasses, 2, 8), "NrdSpatialPasses", "Denoiser NRD Spatial Passes");
		ar.doc("Spatial filter passes. Fewer = less blur, faster. 5 = default.");
		ar(yasli::Range<float>(nrdAntilagReset, 0.0f, 1.0f), "NrdAntilagReset", "Denoiser NRD Anti-lag Reset");
		ar.doc("History dropped where the image changed. Higher = less ghosting. 0.5 = default.");
		ar(yasli::Range<float>(nrdAntilagSigma, 0.1f, 10.0f), "NrdAntilagSigma", "Denoiser NRD Anti-lag Threshold");
		ar.doc("Change needed before history is dropped. Lower = drops it sooner, less ghosting. 4.5 = default.");
		ar(yasli::Range<float>(nrdMovingHitHistory, 0.0f, 1.0f), "NrdCharacterHistory", "Denoiser NRD Character History");
		ar.doc("History kept on characters and animated meshes. Lower = less ghosting, more grain. 0.2 = default.");
		ar(nrdMovingHitTrail, "NrdCharacterTrail", "Denoiser NRD Remove Character Trail");
		ar.doc("Drops the history where a character was the frame before, removing the trail it leaves.");
		// Code Modification - RT Reflection NRD Character Still History
		ar(yasli::Range<float>(nrdCharacterStillHistory, 0.0f, 1.0f), "NrdCharacterStillHistory", "Denoiser NRD Character Still History");
		ar.doc("History kept on a character that did not move since the last frame. Higher = calmer silhouette. 0.8 = default.");
		// End of Code Modification - RT Reflection NRD Character Still History
	}
	// End of Code Modification - NRD Denoiser Rows
	// Code Modification - Progressive Denoiser Rows: Only denoiser 2 reads these, so they appear only while it is selected.
	if (denoiser == 2)
	{
		ar(yasli::Range<float>(progressiveStillFrames, 2.0f, 64.0f), "ProgressiveStillFrames", "Denoiser 2 Still Frames");
		ar.doc("Frames blended on rough reflections with a still camera. Fewer = sharper, more noise. 32 = default.");
		ar(yasli::Range<float>(progressiveMovingFrames, 2.0f, 32.0f), "ProgressiveMovingFrames", "Denoiser 2 Moving Frames");
		ar.doc("Frames blended on rough reflections while the camera moves. Fewer = less ghosting. 3 = default.");
		ar(yasli::Range<float>(progressiveMirrorBlend, 0.0f, 0.95f), "ProgressiveMirrorBlend", "Denoiser 2 Polished History");
		ar.doc("History weight on polished reflections. Lower = less ghosting, more shimmer. 0.875 = default.");
		ar(progressiveMirrorHistory, "ProgressiveMirrorHistory", "Denoiser 2 Mirror History");
		ar.doc("Short history on perfect mirrors. Off = original.");
		ar(progressiveMotionDenoise, "ProgressiveMotionDenoise", "Denoiser 2 Motion Denoise");
		ar.doc("Spatial filter on smooth reflections while the camera moves. Off = original.");
	}
	// End of Code Modification - Progressive Denoiser Rows
	ar(yasli::Range<float>(roughnessReduction, 0.0f, 1.0f), "RoughnessRayReduction", "Roughness Ray Reduction");
	if (ar.isEdit() && ar.isInput() && !(*this == previous))
		authored = true;
}

SReflectionQualityPreset SReflectionQualityPreset::FromConsole()
{
	SReflectionQualityPreset quality;
	const auto read = [](const char* name, auto& value)
	{
		if (const auto* cvar = gEnv->pConsole->GetCVar(name))
			value = static_cast<std::decay_t<decltype(value)>>(cvar->GetFVal());
	};
	read("r_RT_Reflections_MaxRayDistance", quality.rayDistance);
	read("r_RT_Reflections_MaxCameraDistance", quality.cameraDistance);
	read("r_RT_Reflections_MinSmoothness", quality.minSmoothness);
	read("r_RT_Reflections_ResolutionScale", quality.resolutionScale);
	read("r_RT_Reflections_Samples", quality.samples);
	read("r_RT_Reflections_Denoiser", quality.denoiser);
	read("r_RT_Reflections_RoughnessTraceReduction", quality.roughnessReduction);
	// Code Modification - Environment RT Menu Parity
	read("r_RT_Reflections_DynamicGeometry", quality.characters);
	read("r_RT_Reflections_Vegetation", quality.vegetation);
	read("r_RT_Reflections_HitSpecular", quality.mirrorBounces);
	read("r_RT_Reflections_HitEnvironmentFallback", quality.environmentAtUnresolved);
	read("r_RT_Reflections_VoxelFallback", quality.voxelFallback);
	read("r_RT_Reflections_SunShadowRay", quality.sunShadows);
	// End of Code Modification - Environment RT Menu Parity
	// Code Modification - NRD Denoiser Rows
	read("r_RT_Reflections_Denoiser_NRD_HistoryFrames", quality.nrdHistoryFrames);
	read("r_RT_Reflections_Denoiser_NRD_FastHistoryFrames", quality.nrdFastHistoryFrames);
	read("r_RT_Reflections_Denoiser_NRD_BlurRadius", quality.nrdBlurRadius);
	read("r_RT_Reflections_Denoiser_NRD_SpatialPasses", quality.nrdSpatialPasses);
	read("r_RT_Reflections_Denoiser_NRD_AntilagReset", quality.nrdAntilagReset);
	read("r_RT_Reflections_Denoiser_NRD_AntilagThreshold", quality.nrdAntilagSigma);
	read("r_RT_Reflections_Denoiser_NRD_CharacterHistory", quality.nrdMovingHitHistory);
	read("r_RT_Reflections_Denoiser_NRD_CharacterTrail", quality.nrdMovingHitTrail);
	read("r_RT_Reflections_Denoiser_NRD_CharacterStillHistory", quality.nrdCharacterStillHistory); // Code Modification - RT Reflection NRD Character Still History
	// End of Code Modification - NRD Denoiser Rows
	// Code Modification - Progressive Denoiser Rows
	read("r_RT_Reflections_Denoiser_2_StillFrames", quality.progressiveStillFrames);
	read("r_RT_Reflections_Denoiser_2_MovingFrames", quality.progressiveMovingFrames);
	read("r_RT_Reflections_Denoiser_2_MirrorBlend", quality.progressiveMirrorBlend);
	read("r_RT_Reflections_Denoiser_2_MirrorHistory", quality.progressiveMirrorHistory);
	read("r_RT_Reflections_Denoiser_2_MotionDenoise", quality.progressiveMotionDenoise);
	// End of Code Modification - Progressive Denoiser Rows
	return quality;
}

void SReflectionQualityPreset::Apply() const
{
	if (!gEnv->pConsole)
		return;
	const auto apply = [](const char* name, auto value)
	{
		if (auto* cvar = gEnv->pConsole->GetCVar(name))
			cvar->Set(value);
	};
	apply("r_RT_Reflections_MaxRayDistance", rayDistance);
	apply("r_RT_Reflections_MaxCameraDistance", cameraDistance);
	apply("r_RT_Reflections_MinSmoothness", minSmoothness);
	apply("r_RT_Reflections_ResolutionScale", resolutionScale);
	apply("r_RT_Reflections_Samples", samples);
	apply("r_RT_Reflections_Denoiser", denoiser);
	apply("r_RT_Reflections_RoughnessTraceReduction", roughnessReduction);
	// Code Modification - Environment RT Menu Parity
	apply("r_RT_Reflections_DynamicGeometry", characters ? 1 : 0);
	apply("r_RT_Reflections_Vegetation", vegetation ? 1 : 0);
	apply("r_RT_Reflections_HitSpecular", mirrorBounces);
	apply("r_RT_Reflections_HitEnvironmentFallback", environmentAtUnresolved ? 1 : 0);
	apply("r_RT_Reflections_VoxelFallback", voxelFallback);
	apply("r_RT_Reflections_SunShadowRay", sunShadows ? 1 : 0);
	// End of Code Modification - Environment RT Menu Parity
	// Code Modification - NRD Denoiser Rows
	apply("r_RT_Reflections_Denoiser_NRD_HistoryFrames", nrdHistoryFrames);
	apply("r_RT_Reflections_Denoiser_NRD_FastHistoryFrames", nrdFastHistoryFrames);
	apply("r_RT_Reflections_Denoiser_NRD_BlurRadius", nrdBlurRadius);
	apply("r_RT_Reflections_Denoiser_NRD_SpatialPasses", nrdSpatialPasses);
	apply("r_RT_Reflections_Denoiser_NRD_AntilagReset", nrdAntilagReset);
	apply("r_RT_Reflections_Denoiser_NRD_AntilagThreshold", nrdAntilagSigma);
	apply("r_RT_Reflections_Denoiser_NRD_CharacterHistory", nrdMovingHitHistory);
	apply("r_RT_Reflections_Denoiser_NRD_CharacterTrail", nrdMovingHitTrail ? 1 : 0);
	apply("r_RT_Reflections_Denoiser_NRD_CharacterStillHistory", nrdCharacterStillHistory); // Code Modification - RT Reflection NRD Character Still History
	// End of Code Modification - NRD Denoiser Rows
	// Code Modification - Progressive Denoiser Rows
	apply("r_RT_Reflections_Denoiser_2_StillFrames", progressiveStillFrames);
	apply("r_RT_Reflections_Denoiser_2_MovingFrames", progressiveMovingFrames);
	apply("r_RT_Reflections_Denoiser_2_MirrorBlend", progressiveMirrorBlend);
	apply("r_RT_Reflections_Denoiser_2_MirrorHistory", progressiveMirrorHistory ? 1 : 0);
	apply("r_RT_Reflections_Denoiser_2_MotionDenoise", progressiveMotionDenoise ? 1 : 0);
	// End of Code Modification - Progressive Denoiser Rows
}

bool SReflectionQualityPreset::operator==(const SReflectionQualityPreset& other) const
{
	// Code Modification - Environment RT Menu Parity: The new rows take part in the change check that reapplies the preset.
	return std::tie(authored, rayDistance, cameraDistance, minSmoothness, resolutionScale, samples, denoiser, roughnessReduction,
	                characters, vegetation, mirrorBounces, environmentAtUnresolved, voxelFallback, sunShadows,
	                nrdHistoryFrames, nrdFastHistoryFrames, nrdBlurRadius, nrdSpatialPasses, nrdAntilagReset, nrdAntilagSigma, // Code Modification - NRD Denoiser Rows
	                nrdMovingHitHistory, nrdMovingHitTrail, nrdCharacterStillHistory, // Code Modification - RT Reflection NRD Character Still History
	                progressiveStillFrames, progressiveMovingFrames, progressiveMirrorBlend, progressiveMirrorHistory, progressiveMotionDenoise) // Code Modification - Progressive Denoiser Rows
		== std::tie(other.authored, other.rayDistance, other.cameraDistance, other.minSmoothness, other.resolutionScale, other.samples, other.denoiser, other.roughnessReduction,
		            other.characters, other.vegetation, other.mirrorBounces, other.environmentAtUnresolved, other.voxelFallback, other.sunShadows,
		            other.nrdHistoryFrames, other.nrdFastHistoryFrames, other.nrdBlurRadius, other.nrdSpatialPasses, other.nrdAntilagReset,
		            other.nrdAntilagSigma, other.nrdMovingHitHistory, other.nrdMovingHitTrail, other.nrdCharacterStillHistory,
		            other.progressiveStillFrames, other.progressiveMovingFrames, other.progressiveMirrorBlend, other.progressiveMirrorHistory,
		            other.progressiveMotionDenoise); // Code Modification - NRD Denoiser Rows
	// End of Code Modification - Environment RT Menu Parity
}
// End of Code Modification - Preset Ray Tracing Quality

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
	// End of Code Modification - Total Illumination Labels
	// End of Code Modification - GI CVar Aliases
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
