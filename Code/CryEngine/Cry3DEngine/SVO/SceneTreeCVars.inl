// Copyright 2013-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include <CrySystem/ConsoleRegistration.h>

#ifdef CVAR_CPP

	#undef REGISTER_CVAR_AUTO_STRING
	#define REGISTER_CVAR_AUTO_STRING(_name, _def_val, _flags, _comment) \
	  _name = REGISTER_STRING(( # _name), _def_val, _flags, _comment)

	#undef REGISTER_CVAR_AUTO
	#define REGISTER_CVAR_AUTO(_type, _var, _def_val, _flags, _comment) \
	  m_arrVars.Add(REGISTER_CVAR(_var, _def_val, _flags, _comment))

PodArray<ICVar*> m_arrVars;

#else

	#undef REGISTER_CVAR_AUTO_STRING
	#define REGISTER_CVAR_AUTO_STRING(_name, _def_val, _flags, _comment) \
	  ICVar * _name;

	#undef REGISTER_CVAR_AUTO
	#define REGISTER_CVAR_AUTO(_type, _var, _def_val, _flags, _comment) \
	  _type _var;

#endif

// Code Modification - Ray Tracing CVar Names: List only the public names.
// Code Modification - Ray Tracing CVar Single Name: Each ray tracing reflection option has one console name, the
// public r_RT_Reflections_* one. The former hidden e_svoTI_BVH_* aliases are gone: two names for one variable let configs
// and menus disagree about which one they set. The C++ member keeps its internal name, and the renderer reads the public
// name (INIT_SVO_CVAR_PUBLIC in D3D_SVO.h). No level stores the old names, so no load-time mapping is needed.
#undef REGISTER_RT_REFLECTION_CVAR
#ifdef CVAR_CPP
	#define REGISTER_RT_REFLECTION_CVAR(_type, _var, _public, _def_val, _flags, _comment) \
	  m_arrVars.Add(REGISTER_CVAR3(#_public, _var, _def_val, _flags, _comment))
#else
	#define REGISTER_RT_REFLECTION_CVAR(_type, _var, _public, _def_val, _flags, _comment) \
	  _type _var;
#endif
// End of Code Modification - Ray Tracing CVar Single Name
// End of Code Modification - Ray Tracing CVar Names

// Code Modification - Probe GI: Keep experimental field controls independent of the legacy mode.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_Enable, 0, VF_NULL, "Enable the experimental Probe GI diffuse producer on DX11");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ValidatedScene, 0, VF_NULL,
                   "Assertion for a verified supported scene\n"
                   "with complete triangle residency\n"
                   "See the integration guide");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_AllowSkyMiss, 0, VF_NULL,
                   "A complete finite trace miss may evaluate the sky\n"
                   "only when the test scene justifies this assumption");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SparseSlots, 0, VF_NULL,
                   "Physical probe slots reserved for visible surface requests\n"
                   "Zero uses dense clipmaps"); // Code Modification - Probe Sparse Allocation
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SparseKeepFrames, 0, VF_NULL,
                   "Protect recently requested sparse probes from eviction\n"
                   "for this many frames"); // Code Modification - Probe Sparse Residency
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_GridResolution, 14, VF_NULL, "Probe cells per axis, 4 to 64, subject to the total physical capacity");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_Clipmaps, 4, VF_NULL, "Automatic camera clipmaps, 1 to 6");
// Code Modification - Probe Clipmap Anchoring: Allow position-only layout for checking direction-dependent lighting.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ClipmapScrollMargin, 2, VF_NULL,
                   "Clipmap movement hysteresis in cells, 0 to 2\n"
                   "Zero anchors each level to the current camera cell");
// Code Modification - Probe Cascade Transition: Make a wider crossfade available for scrolling grids.
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ClipmapBlendCells, 1.0f, VF_NULL, "Cascade crossfade width in cells, 1 to 4");
// Code Modification - Probe Distance Transition: Preserve the close range crossfade while widening distant transitions.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_DistanceBlend, -1, VF_NULL,
                   "Continuous cascade boundaries:\n"
                   "-1 = automatic for sparse probes\n"
                   "0 = off\n"
                   "1 = on\n"
                   "Wider blends apply at distance");
// Code Modification - Probe GI Default Fine Spacing: Spacings below 2 m flicker and lose distant lighting while the camera moves away.
// Levels that relied on the former 0.65 default keep it on load (CTimeOfDay::LoadLevelGIValues).
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_CellSize, 2.0f, VF_NULL, "First clipmap spacing in meters (default 2)");
// End of Code Modification - Probe GI Default Fine Spacing
// Code Modification - Probe Cascade Spacing: Make intermediate spacing tunable within the existing probe capacity.
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ClipmapSpacingRatio, 2.0f, VF_NULL, "Ratio of probe spacing between successive clipmaps, 1.25 to 2");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_RayDistance, 32.0f, VF_NULL, "Finite primary and directional shadow ray reach in meters");
// Code Modification - Probe Update Priority: Optionally warm the field toward the primary view first.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_PrioritizeView, 0, VF_NULL,
                   "Prefer probes in front of the camera during initial updates\n"
                   "Preserve offscreen updates");
// Code Modification - Probe Surface Priority: Spend the existing trace budget where visible pixels read the field.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_PrioritizeVisibleSurfaces, 0, VF_NULL,
                   "Visible probe priority:\n"
                   "0 = disabled\n"
                   "1 = continuous\n"
                   "2 = first update only");
// Code Modification - Probe Bounce Coverage: Test residency at indirect hits without changing the ray budget.
// Code Modification - Probe GI Surface Defaults: Validated surface-method defaults; only Surface Radiosity and Screen Probe Gather read this control.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_BounceCoverage, 1, VF_NULL,
                   "Request sparse probe cells at nearby indirect hits\n"
                   "for Surface Radiosity and Screen Probe Gather:\n"
                   "0 = off (original path)\n"
                   "1 = on (default)");
// End of Code Modification - Probe GI Surface Defaults
// End of Code Modification - Probe Bounce Coverage
// Code Modification - Surface Ray Budget: Tune surface transport independently of the volumetric ray grid.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SurfaceRays, 8, VF_NULL, "Cosine-weighted rays per surface anchor update (8 to 64)");
// End of Code Modification - Surface Ray Budget
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_UpdateBudget, 100, VF_NULL, "Maximum updated probes per frame");
// Code Modification - Probe GI Performance: One cost level for the probe field of r_GI 3 (Volumetric, Surface and Screen methods).
// Code Modification - GI Performance Defaults: Start one level below the cheapest, a good cost/look balance at 4K.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_Performance, 2, VF_NULL,
                   "Probe GI field cost level (r_GI 3):\n"
                   "0 = original path\n"
                   "1 = half the probe updates per frame\n"
                   "    A converged field looks the same,\n"
                   "    lighting changes settle more slowly\n"
                   "2 = 1 + at most 12 x 12 rays per probe (default)\n"
                   "3 = a quarter of the updates and at most 8 x 8 rays per probe\n"
                   "Level 1 keeps the converged field\n"
                   "The smaller ray grid of levels 2 and 3 rebuilds it.");
// End of Code Modification - GI Performance Defaults
// End of Code Modification - Probe GI Performance
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_RayResolution, 16, VF_NULL,
                   "Directional ray resolution\n"
                   "Rays per updated probe are the square of this value");
// Code Modification - Probe Visibility Resolution: Allow independent evaluation of the visibility atlas.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_VisibilityResolution, 0, VF_NULL,
                   "Directional visibility resolution\n"
                   "0 matches the ray grid\n"
                   "Explicit values are clamped to [4,16]");
// Code Modification - Probe Angular Visibility: Filter one-ray visibility bins without reducing directional resolution.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_FilterMatchedVisibility, 0, VF_NULL,
                   "Visibility for matching angular grids:\n"
                   "0 = per ray\n"
                   "1 = angular filter\n"
                   "2 = clamp isolated long rays"); // Code Modification - Probe Visibility Outliers
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_IrradianceResolution, 6, VF_NULL, "Directional irradiance resolution per probe");
// Code Modification - Probe Surface Placement: Keep the uniform grid available for direct comparisons.
// Code Modification - Probe Surface Gather: Keep the additional BVH trace pass opt-in.
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_SurfaceGather, 0.0f, VF_NULL,
                   "Experimental surface hemisphere gather blend\n"
                   "0 disables the additional pass");
// Code Modification - Probe GI Temporal Resolve: Allow direct comparison with the unfiltered diffuse gather.
// Code Modification - Probe GI Surface Defaults: Measured at the default field settings, the resolve cut crawling pixels from 0.80% to 0.08%
// (Surface Radiosity) and 0.43% to 0.10% (Screen Probe Gather), the level of Volumetric Probes.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_TemporalResolve, 1, VF_NULL,
                   "Reproject diffuse irradiance on matching receivers:\n"
                   "0 = off (original path)\n"
                   "1 = Surface Radiosity, Screen Probe Gather and\n"
                   "    Split Radiance Cascades while Volumetric Probes keep\n"
                   "    the original output (default)\n"
                   "2 = every method");
// End of Code Modification - Probe GI Surface Defaults
// End of Code Modification - Probe GI Temporal Resolve
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ScreenTraces, 0, VF_NULL, "Use screen-space tracing first in the Screen Probe Gather method"); // Code Modification - Screen Probe Gather: Keep the experimental trace opt-in.
// Code Modification - Screen Probe Secondary Fill: On by default at the user's request; without the secondary probes the stair
// surfaces behind balusters and the baseboard tops had no screen probe and showed dark bands.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_AdaptiveScreenProbes, 1, VF_NULL, "Add a secondary screen probe where a tile contains distinct surfaces"); // Code Modification - Adaptive Screen Probes
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SurfacePlacement, 0, VF_NULL, "Use visible surfaces to reposition probes within their logical cells");
// Code Modification - Probe GI Relocation: On by default at the user's request; 0 restores the original fixed probe positions.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_Relocation, 1, VF_NULL,
                   "Volumetric Probes: move a probe that sits inside geometry\n"
                   "or against a wall to free space within its cell,\n"
                   "using the rays it already traced (no extra rays).\n"
                   "1 = on (default)\n"
                   "0 = probes stay at their cell centers (original path)");
// End of Code Modification - Probe GI Relocation
// Code Modification - Probe GI Classification: 0 keeps the original update queue.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_Classification, 0, VF_NULL,
                   "Volumetric Probes: probes stuck in geometry\n"
                   "or with no surface within sampling reach\n"
                   "are refreshed only on the slow age-only turns,\n"
                   "so their updates go to useful probes.\n"
                   "0 = original update queue (default)\n"
                   "1 = on");
// End of Code Modification - Probe GI Classification
// Code Modification - Probe GI Smooth Weights: 0 keeps the trilinear probe weights.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SmoothWeights, 0, VF_NULL,
                   "Volumetric Probes: blend about ten overlapping probes\n"
                   "with a smooth distance falloff\n"
                   "instead of the eight trilinear corners,\n"
                   "which hides the grid pattern at coarse spacing.\n"
                   "About three times the probe reads of the gather.\n"
                   "0 = trilinear (default)\n"
                   "1 = on");
// End of Code Modification - Probe GI Smooth Weights
// Code Modification - Probe GI Firefly Clamp: 0 keeps the original temporal blend.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_FireflyClamp, 0, VF_NULL,
                   "Volumetric Probes: within one lighting state,\n"
                   "limit a probe update to twice its history\n"
                   "so a few rays on a small bright spot do not flash.\n"
                   "0 = original blend (default)\n"
                   "1 = on");
// End of Code Modification - Probe GI Firefly Clamp
// Code Modification - Screen Probe Full Resolution Gather: On by default at the user's request; it removes the dark lines on
// thin faces that the half resolution gather leaves, at the cost of a full resolution gather and compose.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_FullResolutionGather, 1, VF_NULL,
                   "Screen Probe Gather with e_ti_ProbeGI_Downsample 2:\n"
                   "0 = gather at half resolution (original)\n"
                   "1 = gather at full resolution, probes stay at the\n"
                   "    half resolution density (12 pixel tiles)");
// End of Code Modification - Screen Probe Full Resolution Gather
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_Downsample, 2, VF_NULL,
                   "Gather at half or full width and height\n"
                   "2 uses depth and normal aware upsampling");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ContactOcclusion, 0.65f, VF_NULL,
                   "Short-range diffuse contact visibility strength\n"
                   "Zero bypasses the screen-space taps");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ContactRadiusPixels, 32.0f, VF_NULL, "Maximum screen-space contact radius at full resolution");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ContactMaxDistance, 0.65f, VF_NULL, "World-distance limit for contact occlusion in meters");
// Code Modification - Independent Screen AO: e_ti_ProbeGI_NativeAO, e_ti_ProbeGI_AOMethod, e_ti_ProbeGI_AORadius and
// e_ti_ProbeGI_AOStrength were removed: the screen-space AO is set only by r_ssdo* and r_RTAO_* in every GI mode.
// Code Modification - Probe GI Translucent Gather: Foliage and skin got almost no field light in r_GI 3 to 6 and showed only the
// environment probe. The switch loosens the upsample for the transmittance lighting model and adds the light from behind.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_TranslucentGather, 0, VF_NULL,
                   "r_GI 3 to 6, foliage and skin (transmittance materials):\n"
                   "1 = two-sided upsample with looser normal and depth weights\n"
                   "    plus the light from behind scaled by transmittance,\n"
                   "    and contact occlusion faded by transmittance\n"
                   "0 = original upsample (default)\n"
                   "Costs a 3x3 tap footprint on those pixels only");
// End of Code Modification - Probe GI Translucent Gather
// End of Code Modification - Independent Screen AO
// Code Modification - Probe GI Debug: Display placement validity or the active cascade without a GPU readback.
// Code Modification - Probe Demand Debug: Expose the visible interpolation subset alongside the full volume.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_DebugProbes, 0, VF_NULL,
                   "Probe display:\n"
                   "0 = off\n"
                   "1 or 3 = cached irradiance\n"
                   "    (with the Volumetric method 1 draws spheres at the relocated\n"
                   "    positions, coloured by e_ti_ProbeGI_DebugProbeView)\n"
                   "2 = valid probes by cascade\n"
                   "4 = placement status\n"
                   "5 = irradiance near visible surfaces\n"
                   "6 = surface radiosity anchors\n"
                   "Screen Probe Gather (r_GI_ProbeMethod 2) in the diffuse GI output:\n"
                   "7 = probe placement (green probe, magenta adaptive probe,\n"
                   "    red tile without probe)\n"
                   "8 = raw probe radiance\n"
                   "9 = after the spatial filter\n"
                   "10 = after the temporal pass\n"
                   "11 = ray hit type (red screen-space hit, green BVH hit, blue miss,\n"
                   "     white world field beyond the near field)\n"
                   "12 = hit distance\n"
                   "13 = history length (red new, blue full)\n"
                   "14 = spatial noise\n"
                   "15 = BVH traversal cost (blue 0 to red 160 node visits per ray)"); // Code Modification - Surface Radiosity Debug
// Code Modification - Probe GI Sphere Debug: Debug only; read while e_ti_ProbeGI_DebugProbes is 1 with the Volumetric method.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_DebugProbeView, 0, VF_NULL,
                   "Colouring of the Volumetric probe spheres\n"
                   "(e_ti_ProbeGI_DebugProbes 1).\n"
                   "Spheres are 15% of the spacing at the relocated position.\n"
                   "0 = white matte ball lit by the sun\n"
                   "    (per-vertex Lambert, specular 0.12, glossiness 0.15)\n"
                   "1 = relocation offset as a share of the 0.44-cell maximum:\n"
                   "    green centered, yellow, red maximum\n"
                   "    line from the cell center\n"
                   "    dark gray stuck or inactive\n"
                   "2 = distance from the camera: blue near to red at 24 spacings\n"
                   "3 = share of rays hitting back faces: green none to red all\n"
                   "    gray not traced\n"
                   "4 = stored irradiance in each sphere direction\n"
                   "    stuck dark red, inactive dimmed\n"
                   "5 = state: green active, yellow low priority (classified inactive),\n"
                   "    red stuck in geometry, gray not traced\n"
                   "6 = frames since the last completed trace: green now to red at 300");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_DebugProbeMirror, 0, VF_NULL,
                   "Volumetric probe spheres, view 0:\n"
                   "0 = white matte material\n"
                   "    (albedo 0.75, specular 0.12, glossiness 0.15)\n"
                   "1 = perfect mirror that shows the reflections");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_DebugProbeNearestCascade, 1, VF_NULL,
                   "Volumetric probe spheres:\n"
                   "1 = draws only the finest cascade\n"
                   "    (cheap, the probes that light nearby surfaces)\n"
                   "0 = every cascade\n"
                   "    (e_ti_ProbeGI_DebugClipmap still picks one)");
// End of Code Modification - Probe GI Sphere Debug
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_DebugClipmap, -1, VF_NULL, "Cascade displayed by the probe overlay; -1 displays all cascades");
// Code Modification - Probe GI Debug Shape: Keep the overlay geometry independent of what it displays.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_DebugProbeShape, 0, VF_NULL,
                   "Geometry for the probe overlay:\n"
                   "0 = spheres\n"
                   "1 = cubes");
// Code Modification - Probe GI Debug Lighting: Isolate the energy sources that can tint indirect light.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_DebugLighting, 0, VF_NULL,
                   "Lighting isolation:\n"
                   "0 = full\n"
                   "1 = sun only\n"
                   "2 = first bounce from direct lights\n"
                   "3 = emissive only\n"
                   "4 = multiple bounces from direct lights");
// Code Modification - Probe GI Sampling Bias: Let indoor tests tune the two receiver offsets in cell units.
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_NormalBias, 0.2f, VF_NULL, "Sample offset along the surface normal, in probe cell units");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ViewBias, 0.2f, VF_NULL, "Maximum diffuse sample offset toward the camera, in probe cell units");
// Code Modification - Probe Publication Fade: Keep the original gather available for comparison.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_PublicationFadeFrames, 8, VF_NULL,
                   "Diffuse gather fade-in for newly valid world-space probes\n"
                   "0 = off\n"
                   "1 to 16 frames");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_FarViewBias, 0.0f, VF_NULL,
                   "Far diffuse sample offset toward the camera, in probe cell units\n"
                   "Zero keeps ViewBias at every distance"); // Code Modification - Probe Distant Sampling
// End of Code Modification - Probe GI Sampling Bias
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_VisibilityFloor, 0.0f, VF_NULL,
                   "Minimum cached visibility\n"
                   "Zero prevents fully occluded probes from contributing");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ReflectionIndirect, 1.0f, VF_NULL,
                   "Scale the probe field at ray traced reflection hits\n"
                   "Zero disables this lookup");
// Code Modification - Probe Light Attenuation: Allow comparison with existing local-light content.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_PhysicalLightFalloff, 0, VF_NULL, "Use renderer attenuation for regular point and projector lights");
// Code Modification - Probe Local Lighting History: Opt in to a separate radiance layer for local sources.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SplitLocalHistory, 0, VF_NULL,
                   "Local indirect history:\n"
                   "0 = unified\n"
                   "1 = separate from directional\n"
                   "2 = two independent local groups");
// Code Modification - Probe Bounce Chroma: Calibrate recurrent color independently of the direct bounce.
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_RecurrentSaturation, 1.0f, VF_NULL,
                   "Saturation retained by recurrent diffuse illumination\n"
                   "in the main atlas\n"
                   "1 preserves the original path");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_LightScale, 1.3f, VF_NULL, "Indirect sun and local light calibration multiplier");
// Code Modification - Probe GI Live Sky: Opt in after checking that the trace scene covers occluders.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_LiveSky, 0, VF_NULL, "Use the dynamic sky cubemap for verified Probe GI ray misses");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_SkyScale, 0.0f, VF_NULL,
                   "Upper and lower sky radiance multiplier\n"
                   "Set after calibrating the test scene");
// Code Modification - Probe GI Surface Stability: Each control keeps the original transport at its default value.
// Code Modification - Probe GI Method Routing: The override covers the appended methods.
// Code Modification - GI Integration Modes: Split Radiance Cascades and Surfel GI are chosen with the level's Integration Mode 4 and 5;
// values 3 and 4 here stay as legacy session aliases for test scripts.
// Code Modification - GI Selector: Legacy alias only; r_GI and r_GI_ProbeMethod are the console path and take precedence.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_MethodOverride, -1, VF_NULL,
                   "Legacy, use r_GI / r_GI_ProbeMethod.\n"
                   "-1 = level setting\n"
                   "0 = Volumetric Probes\n"
                   "1 = Surface Radiosity\n"
                   "2 = Screen Probe Gather (r_GI 3 with that r_GI_ProbeMethod)\n"
                   "3 = Split Radiance Cascades (r_GI 5)\n"
                   "4 = Surfel GI (r_GI 4)"); // Code Modification - GI Selector Renumber: Values are unchanged. GI Selector Cost Order: their r_GI equivalents follow the cost order.
// End of Code Modification - GI Selector
// End of Code Modification - GI Integration Modes
// Code Modification - GI Selector: One console variable picks the whole GI system, as the level's Integration Mode does, and a
// second one picks the Probe GI method. Both are session values: the level keeps its saved choice and they are never written into it.
// Code Modification - GI Off Mode: Off turns the diffuse GI off while r_GI_Reflections keeps working.
// Code Modification - GI Selector Renumber: Off is 0 and the systems follow in panel order. These console numbers are never saved;
// CSvoManager maps them to the level enum, whose saved values do not change.
REGISTER_CVAR_AUTO(int, r_GI, -1, VF_NULL,
                   "Diffuse GI for this session, without editing the level:\n"
                   "-1 = level (Total Illumination Active and Integration Mode)\n"
                   "0 = Off (the GI system stops as with Active cleared;\n"
                   "    environment probes light the scene)\n"
                   "1 = SVOGI Basic\n"
                   "2 = SVOGI Advanced\n"
                   "3 = Probe GI\n"
                   "4 = Surfel GI\n"
                   "5 = Split Radiance Cascades\n" // Code Modification - GI Selector Cost Order
                   "Reflections keep their own setting, also with 0,\n"
                   "except Voxel, which falls back to Default.");
// End of Code Modification - GI Selector Renumber
// End of Code Modification - GI Off Mode
REGISTER_CVAR_AUTO(int, r_GI_ProbeMethod, -1, VF_NULL,
                   "Probe GI method for this session,\n"
                   "used when the GI system is Probe GI:\n"
                   "-1 = level Probe Method\n"
                   "0 = Volumetric Probes\n"
                   "1 = Surface Radiosity\n"
                   "2 = Screen Probe Gather");
// Code Modification - GI Shader Disk Cache: The first switch to a GI method froze the frame while its compute shaders compiled.
// On by default at the user's request, so a GI switch is instant from the second session on; 0 restores the original path.
REGISTER_CVAR_AUTO(int, r_GI_ShaderDiskCache, 1, VF_NULL,
                   "GI compute shaders (Probe GI, Split Radiance Cascades, Surfel GI):\n"
                   "0 = compile in every session (original path)\n"
                   "1 = (default) keep compiled bytecode in\n"
                   "    %USER%/Shaders/Cache/GICompute, keyed by expanded source,\n"
                   "    defines and compiler, so later sessions load it without compiling");
// End of Code Modification - GI Shader Disk Cache
// Code Modification - GI Shader Prewarm: Compile the GI compute shaders on a background thread instead of inside the switch frame.
// On by default at the user's request: every GI mode is ready before it is first selected; 0 restores the original path.
REGISTER_CVAR_AUTO(int, r_GI_ShaderPrewarm, 1, VF_NULL,
                   "GI compute shaders compiled on below-normal-priority\n"
                   "background threads from the first frame of the level:\n"
                   "0 = off (original path)\n"
                   "1 = (default) every GI mode, the current one first\n"
                   "2 = only the modes the current GI selection uses\n"
                   "3 = every mode and every permutation\n"
                   "    (to build the cache that ships in Engine/Shaders/Cache/GICompute:\n"
                   "    run a level once, then copy %USER%/Shaders/Cache/GICompute there)");
// On by default at the user's request: a GI switch never freezes the frame; 0 restores the original path.
REGISTER_CVAR_AUTO(int, r_GI_AsyncModeSwitch, 1, VF_NULL,
                   "Switching to a GI mode whose shaders are not compiled yet:\n"
                   "0 = compile in that frame and freeze until done (original path)\n"
                   "1 = (default) compile in the background and show that GI once ready,\n"
                   "    without freezing");
// End of Code Modification - GI Shader Prewarm
// The r_GI_ prefix is required: the renderer already owns r_Reflections (planar reflections on/off), and a second registration
// under that name is rejected, which left this selector unregistered and its storage uninitialized.
// Code Modification - GI Reflections Off: Default can still let the diffuse GI scale the probe specular, Off never does.
// Code Modification - GI Selector Renumber: Off is 0, the methods follow; the level enum keeps Default 0, Voxel 1, Ray Tracing 2, Off 3.
REGISTER_CVAR_AUTO(int, r_GI_Reflections, -1, VF_NULL,
                   "Reflections for this session, independent of the diffuse GI\n"
                   "and without editing the level:\n"
                   "-1 = level Reflections setting\n"
                   // Code Modification - Single Default Reflections: Off (0) is merged into Default, named as in the Environment Editor.
                   "1 = Default: nearby environment probes (cubemaps), plus SSR\n"
                   "    when r_SSReflections is on and the SVOGI Depth Trace\n"
                   "    when it is above 0 (0 is still accepted as 1)\n"
                   // End of Code Modification - Single Default Reflections
                   "2 = Voxel (needs voxel GI data;\n"
                   "    with GI Off it falls back to 1 with a warning)\n"
                   "3 = Ray Tracing (BVH; stays available with GI Off)\n"
                   // Code Modification - Single Default Reflections: the former 0/1 note is one line now that 0 is an alias of 1.
                   "with GI Off, 1 stops all scene work");
                   // End of Code Modification - Single Default Reflections
// End of Code Modification - GI Selector Renumber
// End of Code Modification - GI Reflections Off
// End of Code Modification - GI Selector
// End of Code Modification - Probe GI Method Routing
// Code Modification - Probe GI Surface Defaults: The values validated in the Cornell and kitchen stability tests are the defaults for the surface methods; 0 in any control restores the original path.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SurfaceAnchorMode, 1, VF_NULL,
                   "Surface radiosity anchors:\n"
                   "0 = triangle sub-cells read at the tile center (original path)\n"
                   "1 = projected surface grid with bilinear reads that stay continuous\n"
                   "    while the camera moves (default)");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_SurfaceAnchorSpacing, 0.25f, VF_NULL,
                   "Projected surface grid spacing in meters\n"
                   "for e_ti_ProbeGI_SurfaceAnchorMode 1 (0.06 to 1, default 0.25)");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SurfaceHistoryFrames, 16, VF_NULL,
                   "Surface radiosity accumulation:\n"
                   "0 = averages 4 updates and then keeps 1/8 of each new estimate\n"
                   "    (original path)\n"
                   "5 to 31 = averages that many updates and keeps 1/N afterwards\n"
                   "    (default 16)");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_SurfaceFireflyRatio, 0.0f, VF_NULL,
                   "Clamp each surface ray to this multiple\n"
                   "of the anchor's accumulated luminance\n"
                   "0 disables the clamp");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_FeedbackCoverage, 1, VF_NULL,
                   "Bounce feedback at ray hits:\n"
                   "0 = scales by field coverage (original path)\n"
                   "1 = uses the renormalized field value wherever any probe contributes\n"
                   "    for Surface Radiosity and Screen Probe Gather\n"
                   "    while Volumetric Probes keep the original path (default)\n"
                   "2 = renormalizes for every method");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_EmissionScale, 0.1f, VF_NULL, "Scale of material emittance seen by Probe GI rays");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_MaxRayRadiance, 64.0f, VF_NULL, "Maximum linear radiance accepted from one Probe GI ray (0.5 to 64)");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_EmissionMaps, 1, VF_NULL,
                   "Mask Probe GI emission with each material emittance map,\n"
                   "as at ray traced reflection hits\n"
                   "(requires r_RT_Reflections_HitMaterialMaps):\n"
                   "0 = uniform material emission (original path)\n"
                   "1 = masked for Surface Radiosity and Screen Probe Gather\n"
                   "    while Volumetric Probes keep uniform emission (default)\n"
                   "2 = masked for every method");
// End of Code Modification - Probe GI Surface Defaults
// End of Code Modification - Probe GI Surface Stability
// Code Modification - Screen Probe Filtering: Probe-stage filtering for the Screen Probe Gather method; 0 preserves the shared world-cell path.
// Code Modification - Probe GI Surface Defaults: Temporal screen probe filtering is the validated default; 0 restores the shared world-cell path.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ScreenProbeFiltering, 2, VF_NULL,
                   "Screen Probe Gather filtering:\n"
                   "0 = shared world-cell history (original path)\n"
                   "1 = fresh per-probe traces with spatial filtering\n"
                   "2 = also screen-space temporal accumulation with reprojection\n"
                   "    and disocclusion rejection (default)");
// Code Modification - Screen Probe Directional Lighting: Probes carry the luminance direction of their rays so receivers with other
// normals (props, corners, curved surfaces) can reuse nearby probes instead of falling back to the volumetric field.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ScreenProbeDirectional, 0, VF_NULL,
                   "Screen Probe Gather with filtering 1 or 2:\n"
                   "0 = one irradiance value per probe (original path)\n"
                   "1 = add a luminance direction per probe and evaluate it\n"
                   "    with each pixel normal, which also accepts neighbor probes\n"
                   "    on differently oriented surfaces");
// End of Code Modification - Screen Probe Directional Lighting
// Code Modification - Screen Probe Jitter: A probe fixed at the tile center samples one pixel forever; moving it each frame lets the
// temporal accumulation integrate the whole tile, which reduces aliasing on props smaller than a tile.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ScreenProbeJitter, 0, VF_NULL,
                   "Screen Probe Gather with filtering 2:\n"
                   "0 = probes at the tile center (original path)\n"
                   "1 = move each probe inside its tile on a 16-frame pattern");
// End of Code Modification - Screen Probe Jitter
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ScreenProbeTemporalFrames, 16.0f, VF_NULL,
                   "Maximum accumulated frames for e_ti_ProbeGI_ScreenProbeFiltering 2\n"
                   "(1 to 64, default 16)");
// Code Modification - Screen Probe History Support: With 0 the accumulated frame count is scaled every frame by the reprojection
// weight, which includes a distance falloff between neighboring probes on the same plane; the count then settles near
// 1 / (1 - weight) for a still camera and the maximum above has no effect. 1 measures history support by plane and normal
// agreement only, so a still camera reaches the configured maximum; the change is a few ALU operations per probe.
// Code Modification - Screen Probe Light Sampling
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ScreenProbeRIS, 0, VF_NULL,
                   "Screen Probe Gather (r_GI_ProbeMethod 2):\n"
                   "1 = each screen probe ray hit shadow tests one local light,\n"
                   "    drawn among all lights in range by its unshadowed light\n"
                   "    (resampled importance sampling, unbiased), instead of every light\n"
                   "    directional lights keep their own ray.\n"
                   "0 = original (one shadow ray per light).");
// End of Code Modification - Screen Probe Light Sampling
// Code Modification - Screen Probe Sky
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ScreenProbeOwnsSky, 0, VF_NULL,
                   "Screen Probe Gather (r_GI_ProbeMethod 2):\n"
                   "1 = screen probe rays that leave the scene take the sky\n"
                   "    (time-of-day sky colour, or e_ti_ProbeGI_SkyScale when set)\n"
                   "    the environment ambient is already replaced where the GI covers,\n"
                   "    so the sky is not counted twice.\n"
                   "0 = original (misses are dark).");
// End of Code Modification - Screen Probe Sky
// Code Modification - Screen Probe Near Field
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ScreenProbeNearField, 0, VF_NULL,
                   "Screen Probe Gather (r_GI_ProbeMethod 2):\n"
                   "1 = traces screen probe rays only two finest-cascade cells\n"
                   "    through the BVH and takes the light from beyond that point\n"
                   "    from the volumetric probe field, where the field has support\n"
                   "    (far rays are the most expensive and the noisiest).\n"
                   "0 = original (full-length rays).");
// End of Code Modification - Screen Probe Near Field
// Code Modification - Screen Probe Checkerboard
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ScreenProbeCheckerboard, 0, VF_NULL,
                   "Screen Probe Gather\n"
                   "(r_GI_ProbeMethod 2, e_ti_ProbeGI_ScreenProbeFiltering 2):\n"
                   "1 = traces half of the screen probes each frame in a checkerboard\n"
                   "    the other half is filled from traced neighbours\n"
                   "    on the same surface and from its own history,\n"
                   "    which roughly halves the probe ray trace cost.\n"
                   "0 = original (every probe traces every frame).");
// End of Code Modification - Screen Probe Checkerboard
// Code Modification - Screen Probe Long History
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ScreenProbeLongHistory, 0, VF_NULL,
                   "Screen Probe Gather (r_GI_ProbeMethod 2):\n"
                   "1 = keeps up to 96 frames of probe history,\n"
                   "    clamped to this frame's 3x3 probe neighbourhood\n"
                   "    so lighting changes still show at once.\n"
                   "0 = original (e_ti_ProbeGI_ScreenProbeTemporalFrames, at most 64).");
// End of Code Modification - Screen Probe Long History
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ScreenProbeAtrous, 0, VF_NULL,
                   "Screen Probe Gather with filtering 2:\n"
                   "1 = runs two edge-aware a-trous passes (steps of 1 and 2 tiles,\n"
                   "    luminance compared against the local spread)\n"
                   "    over the accumulated probes before the gather\n"
                   "0 = off (original path, no passes)"); // Code Modification - Screen Probe A-Trous Filter
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ScreenProbeHistorySupport, 1, VF_NULL,
                   "Screen Probe Gather with filtering 2:\n"
                   "0 = scale the accumulated frame count by the full reprojection weight\n"
                   "    (original path)\n"
                   "1 = scale it by plane and normal agreement only\n"
                   "    so a still camera reaches e_ti_ProbeGI_ScreenProbeTemporalFrames\n"
                   "    (default)");
// End of Code Modification - Screen Probe History Support
// End of Code Modification - Probe GI Surface Defaults
// End of Code Modification - Screen Probe Filtering
// Code Modification - Surface Ray Guiding: Variance reduction for interiors lit by a small bright patch; 0 preserves the original sampling.
// Code Modification - Probe GI Surface Defaults: Guided sampling and the same-plane filter are the validated defaults; 0 restores cosine-only, unfiltered estimates.
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_SurfaceRayGuiding, 0.5f, VF_NULL,
                   "Fraction of surface and screen probe rays steered toward directions\n"
                   "that were bright in the previous update\n"
                   "(0 cosine only as in the original path, up to 0.9, default 0.5)\n"
                   "Rays are reweighted so the estimate stays unbiased");
// Code Modification - Surface Guide Stratification: Guided rays used an independent random point inside their bin, which discards the
// stratification the unguided golden-angle spiral gives eight rays. A per-bin low-discrepancy sequence keeps the same bin probabilities
// and weights, so the estimate stays unbiased at no extra rays. It is applied to Surface Radiosity only, where it measured lower noise in
// both test scenes; Screen Probe Gather keeps the original placement because its kitchen noise tail grew.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SurfaceGuideStratification, 1, VF_NULL,
                   "Placement of guided Surface Radiosity rays inside their bin:\n"
                   "0 = independent random points (original path)\n"
                   "1 = a low-discrepancy sequence per bin (default)\n"
                   "Screen Probe Gather always uses the original placement");
// End of Code Modification - Surface Guide Stratification
// Code Modification - Surface Grazing Coverage: Grazing views compress a projected cell below one gather tile, which used to hand the
// pixel to the coarser volumetric field and left blotches on faces such as the top of a box seen from eye height.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SurfaceGrazingCoverage, 1, VF_NULL,
                   "With e_ti_ProbeGI_SurfaceAnchorMode 1, keep the bilinear surface grid\n"
                   "on surfaces whose cells cover less than one gather tile:\n"
                   "0 = fade to the volumetric field as in the original path\n"
                   "1 = keep the surface grid (default)");
// End of Code Modification - Surface Grazing Coverage
// Code Modification - Surface Wide Upsample: Small props and curved receivers rarely contain a tile center, so the nearest four
// tiles reject them and they flicker between surface and field lighting while the camera pans.
// Code Modification - Screen Probe Curved Fill: On by default at the user's request, since without it thin edges show dark lines.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SurfaceWideUpsample, 1, VF_NULL,
                   "Surface gather reconstruction:\n"
                   "0 = nearest four tiles (original path)\n"
                   "1 = also search the surrounding tile ring with depth and normal\n"
                   "    weights when the nearest tiles do not support the pixel\n"
                   "    (12 extra taps only for those pixels)");
// End of Code Modification - Surface Wide Upsample
// Code Modification - Probe GI Edge Upsample: Thin faces at concave edges are narrower than one gather pixel, so the compose
// upsample found no tap on their plane and drew them as dark, tile-stepped lines. On by default at the user's request.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_EdgeUpsample, 1, VF_NULL,
                   "Probe GI compose upsample at thin edges:\n"
                   "0 = original 2x2 and 3x3 search\n"
                   "1 = pixels still unsupported also search 5x5\n"
                   "    and accept nearby parallel planes\n"
                   "    (25 extra taps only for those pixels)");
// End of Code Modification - Probe GI Edge Upsample
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_SurfaceSpatialFilter, 1.0f, VF_NULL,
                   "Weight of accumulated same-plane neighbor cells\n"
                   "mixed into each new estimate with e_ti_ProbeGI_SurfaceAnchorMode 1\n"
                   "(0 off as in the original path, up to 2, default 1)");
// End of Code Modification - Probe GI Surface Defaults
// End of Code Modification - Surface Ray Guiding
// End of Code Modification - Probe GI

// Code Modification - Surfel GI: Controls of the persistent surfel cache. They take effect only while Integration Mode 4
// (Surfel GI) is selected; the other integration modes never run this work.
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_MaxSurfels, 131072, VF_NULL,
                   "Surfel GI: capacity of the surfel pool (4096..1048576,\n"
                   "32 bytes of geometry and 32 of lighting each plus 48 of cell lists)\n"
                   "Changing it restarts the cache");
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_RayBudget, 65536, VF_NULL,
                   "Surfel GI: rays traced per frame\n"
                   "Divided by e_ti_SurfelGI_RaysPerSurfel it gives the surfels updated\n"
                   "per frame (changing it restarts the cache)");
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_RaysPerSurfel, 8, VF_NULL,
                   "Surfel GI: rays per surfel update (1..64),\n"
                   "cosine distributed along a per-surfel low-discrepancy sequence");
// Code Modification - Surfel GI Performance
// Code Modification - GI Performance Defaults: Start one level below the cheapest, a good cost/look balance at 4K.
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_Performance, 3, VF_NULL,
                   "Surfel GI cost level (r_GI 4):\n"
                   "0 = original path\n"
                   "1 = visible surfels refreshed half as often\n"
                   "    a converged cache looks the same,\n"
                   "    lighting changes settle more slowly\n"
                   "2 = 1 + half the rays per surfel update\n"
                   "    and half the frame's ray budget\n"
                   "3 = 2 + the gather one resolution step coarser (default)\n"
                   "4 = a quarter of the rays and ray budget,\n"
                   "    visible surfels refreshed every 8 frames,\n"
                   "    gather up to 1/6 per axis (360 lines at 4K),\n"
                   "    two cleanup filter passes"); // Code Modification - Surfel GI Performance Level 4
// End of Code Modification - GI Performance Defaults
// End of Code Modification - Surfel GI Performance
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_HistoryFrames, 256, VF_NULL,
                   "Surfel GI: length of the long-term mean in updates\n"
                   "The short mean takes over only when lighting really changes");
REGISTER_CVAR_AUTO(float, e_ti_SurfelGI_CoverageTarget, 1.5f, VF_NULL,
                   "Surfel GI: a tile spawns a surfel while its least covered pixel\n"
                   "is below this summed kernel weight");
REGISTER_CVAR_AUTO(float, e_ti_SurfelGI_MaxCoverage, 4.0f, VF_NULL,
                   "Surfel GI: surfels whose position is covered more than this\n"
                   "by the others are thinned out\n"
                   "(1.5 keeps about one to one and a half surfels per point)");
// Code Modification - Surfel GI Surfel Size: 24 gather pixels instead of 16. Each surfel then averages its rays over a
// larger area, so a wall reached after moving shows no surfel-sized mottling while its surfels are still converging; the
// pool also holds fewer surfels, which lowers the trace and gather work.
REGISTER_CVAR_AUTO(float, e_ti_SurfelGI_SurfelPixelRadius, 24.0f, VF_NULL,
                   "Surfel GI: target surfel radius in gather pixels\n"
                   "at its distance from the camera");
// End of Code Modification - Surfel GI Surfel Size
REGISTER_CVAR_AUTO(float, e_ti_SurfelGI_MinRadius, 0.04f, VF_NULL, "Surfel GI: smallest surfel radius in meters");
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_MaxLife, 1200, VF_NULL, "Surfel GI: frames a surfel may stay unseen before it is recycled");
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_UnseenFrames, 120, VF_NULL,
                   "Surfel GI: unseen surfels older than this stop updating\n"
                   "and may be recycled when the pool is crowded");
REGISTER_CVAR_AUTO(float, e_ti_SurfelGI_RecycleOccupancy, 0.8f, VF_NULL, "Surfel GI: pool occupancy above which unseen surfels are recycled early");
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_InViewInterval, 2, VF_NULL,
                   "Surfel GI: frames between ray updates of a surfel in view (1..16)\n"
                   "1 refreshes every visible surfel every frame (highest cost)\n"
                   "Higher values divide the trace cost\n"
                   "at the price of slower reaction to lighting changes");
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_ExactHitLookup, 0, VF_NULL,
                   "Surfel GI: 1 makes every ray hit scan the surfels of its grid cell\n"
                   "with the visibility test for the multi-bounce term (several ms more)\n"
                   "0 reads a per-cell directional summary built once per frame");
REGISTER_CVAR_AUTO(float, e_ti_SurfelGI_RaySpawn, 0.125f, VF_NULL,
                   "Surfel GI: share of surfel updates that may place a new surfel\n"
                   "where a ray hit a surface without surfels (surfaces outside the view),\n"
                   "so the bounce lighting no longer depends\n"
                   "on where the camera has looked\n"
                   "0 places surfels from the screen only");
REGISTER_CVAR_AUTO(float, e_ti_SurfelGI_GridCellSize, 0.5f, VF_NULL,
                   "Surfel GI: cell size in meters of the finest camera-centred cascade\n"
                   "(32 cells across; each next cascade doubles it)\n"
                   "Changing it restarts the cache");
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_GridCascades, 6, VF_NULL,
                   "Surfel GI: number of grid cascades (1..8)\n"
                   "Surfels outside the last one are recycled\n"
                   "Changing it restarts the cache");
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_MultiBounce, 1, VF_NULL,
                   "Surfel GI: 1 feeds the surfel radiance at ray hits back\n"
                   "for every further bounce\n"
                   "0 = one bounce only");
// Code Modification - Surfel GI Auto Downsample: auto (0) keeps the 480x270 gather under DLSS at 960x540 and limits native
// 1080p to a 640x360 gather, which matched the divisor-2 image (P95 2/255) while cutting the pass from 3.3 to about 2.1 ms.
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_Downsample, 0, VF_NULL,
                   "Surfel GI: gather resolution divisor (1..4)\n"
                   "before the depth-aware upsample\n"
                   "0 picks the smallest divisor (2..4)\n"
                   "that keeps the gather at or below 360 lines");
// End of Code Modification - Surfel GI Auto Downsample
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_Debug, 0, VF_NULL,
                   "Surfel GI debug view in the diffuse GI output:\n"
                   "0 = off\n"
                   "1 = surfels (colour per surfel)\n"
                   "2 = coverage (red below target, green target, blue over-covered)\n"
                   "3 = variance (red) and history (green)\n"
                   "4 = grid cascade");
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_Stats, 0, VF_NULL, "Surfel GI: log pool counters every N frames (0 off)");
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_PathGuiding, 1, VF_NULL,
                   "Surfel GI: 1 guides part of each surfel's rays towards the bright\n"
                   "directions it has learned (8x8 map per surfel)\n"
                   "0 = cosine sampling only");
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_Variant, 0, VF_NULL,
                   "Surfel GI estimator:\n"
                   "0 = multi-scale mean (warm-up average, then a long mean\n"
                   "    that follows the short mean on sustained change)\n"
                   "1 = shared average (neighbour irradiance sharing,\n"
                   "    full rays for 20 updates, running average)");
REGISTER_CVAR_AUTO(int, e_ti_SurfelGI_Reset, 0, VF_NULL, "Surfel GI: any change of this value discards every surfel once");
// End of Code Modification - Surfel GI

REGISTER_CVAR_AUTO(int, e_svoLoadTree, 0, VF_NULL, "Start SVO generation or loading from disk");
REGISTER_CVAR_AUTO(int, e_svoDispatchX, 64, VF_NULL, "Controls parameters of SVO compute shaders execution");
REGISTER_CVAR_AUTO(int, e_svoDispatchY, SVO_BRICK_ALLOC_CHUNK_SIZE, VF_NULL, "Controls parameters of SVO compute shaders execution");
REGISTER_CVAR_AUTO(int, e_svoDVR, 0, VF_NULL, "Activate Direct Volume Rendering of SVO (trace and output results to the screen)");
REGISTER_CVAR_AUTO(float, e_svoDVR_DistRatio, 0, VF_NULL, "Controls voxels LOD ratio for streaming and tracing");
REGISTER_CVAR_AUTO(int, e_svoEnabled, 0, VF_NULL, "Activates SVO subsystem");
// Code Modification - SVO GI Albedo Debug: Expose the voxel color separately from lighting and LOD.
REGISTER_CVAR_AUTO(int, e_svoDebug, 0, VF_NULL, "6 = Visualize voxel LOD\n7 = Visualize postponed nodes and not ready meshes\n8 = Visualize stored voxel albedo");
REGISTER_CVAR_AUTO(int, e_svoMaxBricksOnCPU, /*800*/ 1024 * 8, VF_NULL, "Maximum number of voxel bricks allowed to cache on CPU side");
REGISTER_CVAR_AUTO(int, e_svoMaxBrickUpdates, 8, VF_NULL, "Limits the number of bricks uploaded from CPU to GPU per frame");
REGISTER_CVAR_AUTO(int, e_svoMaxStreamRequests, 256, VF_NULL, "Limits the number of brick streaming or building requests per frame");
REGISTER_CVAR_AUTO(float, e_svoMaxNodeSize, 32, VF_NULL, "Maximum SVO node size for voxelization (bigger nodes stays empty)");
REGISTER_CVAR_AUTO(float, e_svoMaxAreaSize, 32, VF_NULL, "Maximum SVO node size for detailed voxelization");
REGISTER_CVAR_AUTO(int, e_svoMaxAreaMeshSizeKB, 8000, VF_NULL, "Maximum number of KB per area allowed to allocate for voxelization mesh");
REGISTER_CVAR_AUTO(int, e_svoRender, 1, VF_NULL, "Enables CPU side (every frame) SVO traversing and update");
REGISTER_CVAR_AUTO(int, e_svoTI_ResScaleBase, 2, VF_NULL, "Defines resolution of GI cone-tracing targets; 2=half res");
REGISTER_CVAR_AUTO(int, e_svoTI_ResScaleAir, 4, VF_NULL, "Defines resolution of GI cone-tracing targets; 2=half res");
REGISTER_CVAR_AUTO(int, e_svoTI_ResScaleSpecular, 1, VF_NULL, "Defines resolution of specular targets; 2=half res");
REGISTER_CVAR_AUTO(int, e_svoTI_DualTracing, 2, VF_NULL, "Double the number of rays per fragment\n1 = Always ON; 2 = Active only in multi-GPU mode");
REGISTER_CVAR_AUTO(float, e_svoTI_PointLightsMultiplier, 1.f, VF_NULL, "Modulates point light injection (controls the intensity of bounce light)");
REGISTER_CVAR_AUTO(float, e_svoTI_EmissiveMultiplier, 4.f, VF_NULL, "Modulates emissive materials light injection\nAllows controlling emission separately from post process glow");
REGISTER_CVAR_AUTO(float, e_svoTI_VegetationMaxOpacity, .18f, VF_NULL, "Limits the opacity of vegetation voxels");
REGISTER_CVAR_AUTO(int, e_svoTI_VoxelizationPostpone, 2, VF_NULL, "1 - Postpone voxelization until all needed meshes are streamed in\n2 - Postpone voxelization and request streaming of missing meshes\nUse e_svoDebug = 7 to visualize postponed nodes and not ready meshes");
// Code Modification - SVO GI Diffuse Textures: Match the source engine's default diffuse sampling.
REGISTER_CVAR_AUTO(int, e_svoTI_KeepLowResDiffuse, 1, VF_NULL,
                   "Enable 32-bit diffuse copies and static diffuse UV transforms in SVOGI.\n"
                   "Rebuild voxel geometry after changing.");
// Code Modification - SVO GI Terrain Detail Layers: Match the source engine's default painted layer sampling.
REGISTER_CVAR_AUTO(int, e_svoTI_TerrainDetailLayerColor, 1, VF_NULL,
                   "Sample painted terrain detail diffuse layers when building voxels.\n"
                   "Rebuild voxel geometry after changing.");
// Code Modification - SVOGI Distant Terrain: The root heightfield behind local reflection coverage is a fix, not an option,
// so it has no console variable; r_RT_Reflections_Terrain 0 still removes terrain from the ray traced reflections.
// End of Code Modification - SVOGI Distant Terrain
REGISTER_CVAR_AUTO(float, e_svoTI_MinVoxelOpacity, 0.1f, VF_NULL, "Voxelize only geometry with opacity higher than specified value");
REGISTER_CVAR_AUTO(float, e_svoTI_MinReflectance, 0.2f, VF_NULL, "Controls light bouncing from very dark surfaces (and from surfaces missing in RSM)");
REGISTER_CVAR_AUTO(int, e_svoTI_ObjectsLod, 1, VF_NULL, "Mesh LOD used for voxelization\nChanges are visible only after re-voxelization (click <Update geometry> or restart)");
// Code Modification - SVOGI Diffuse Energy: This changes the diffuse color stored in freshly voxelized geometry.
REGISTER_CVAR_AUTO(int, e_svoTI_MaterialDiffuseEnergy, 0, VF_REQUIRE_LEVEL_RELOAD,
                   "Apply Illum diffuse energy conservation to voxelized materials\n"
                   "with constant specular color.\n"
                   "0 = legacy (default)\n"
                   "1 = enabled\n"
                   "Set before voxelization and regenerate any compiled voxel data.");
REGISTER_CVAR_AUTO(float, e_svoTI_AnalyticalOccludersRange, 4.f, VF_NULL, "Shadow length");
REGISTER_CVAR_AUTO(float, e_svoTI_AnalyticalOccludersSoftness, 0.5f, VF_NULL, "Shadow softness");
REGISTER_CVAR_AUTO(int, e_svoRootless, !gEnv->IsEditor(), VF_NULL, "Limits the area covered by SVO. Limits number of tree levels and speedup the tracing.");
REGISTER_CVAR_AUTO(float, e_svoTI_DistantSsaoAmount, 0.5f, VF_NULL, "Large scale SSAO intensity in the distance");
REGISTER_CVAR_AUTO(float, e_svoTI_PointLightsMaxDistance, 20.f, VF_NULL, "Maximum distance at which point lights produce light bounces");
// Code Modification - GI Mode Switch Async Voxelization: The synchronous voxelization is meant for level start. A runtime switch
// from a probe GI mode to SVOGI ran it too and froze the main thread for up to e_svoTI_MaxSyncUpdateTime.
// Code Modification - RT Scene Ownership: The triangle scene used to be destroyed with the voxel tree on every GI mode switch.
REGISTER_CVAR_AUTO(int, r_RT_KeepSceneOnGISwitch, 1, VF_NULL,
                   "Ray tracing scene when a GI mode switch rebuilds the voxel tree:\n"
                   "1 = kept (default). A switch to or from a probe GI mode\n"
                   "    changes the gather radius and can still re-layout\n"
                   "    a scene that is at its triangle budget\n"
                   "0 = rebuilt with the voxel tree (original)");
// End of Code Modification - RT Scene Ownership
REGISTER_CVAR_AUTO(int, e_svoTI_AsyncModeSwitchVoxelization, 1, VF_NULL,
                   "Voxel tree rebuild after a GI mode switch during play:\n"
                   "1 = streams in the background, no freeze (default)\n"
                   "0 = synchronous update of up to e_svoTI_MaxSyncUpdateTime (original)");
// End of Code Modification - GI Mode Switch Async Voxelization
REGISTER_CVAR_AUTO(float, e_svoTI_MaxSyncUpdateTime, 2.f, VF_NULL, "Limit the time (in seconds) allowed for synchronous voxelization (usually happens on level start)");

#ifdef CVAR_CPP
m_arrVars.Clear();
#endif

// UI parameters
REGISTER_CVAR_AUTO(int, e_svoTI_Active, 0, VF_NULL, "Activates voxel GI for the level"); // default value of 0 allows GI to be activated in level settings

REGISTER_CVAR_AUTO(int, e_svoTI_IntegrationMode, 0, VF_EXPERIMENTAL,
                   "GI computations may be used in several ways:\n"
                   "0 = Basic diffuse GI mode\n"
                   "      GI completely replaces default diffuse ambient lighting\n"
                   "      Single light bounce (fully real-time) is supported for sun and projectors (use '_TI_DYN' in light name)\n"
                   "      Default ambient specular (usually coming from env probes) is modulated by intensity of diffuse GI\n"
                   "      This mode takes less memory (only opacity is voxelized) and works acceptable on consoles\n"
                   "      Optionally this mode may be converted into low cost AO-only mode: set InjectionMultiplier=0 and UseLightProbes=true\n"
                   "1 = Advanced diffuse GI mode (experimental)\n"
                   "      GI completely replaces default diffuse ambient lighting\n"
                   "      Two indirect light bounces are supported for sun and semi-static lights (use '_TI' in light name)\n"
                   "      Single fully dynamic light bounce is supported for projectors (use '_TI_DYN' in light name)\n"
                   "      Default ambient specular is modulated by intensity of diffuse GI\n"
                   "      Please perform scene re-voxelization if IntegrationMode was changed (use UpdateGeometry)\n"
                   "2 = Full GI mode (very experimental)\n"
                   "      Both ambient diffuse and ambient specular lighting is computed by voxel cone tracing\n"
                   "      This mode works fine only on good modern PC\n"
                   // Code Modification - SVOGI Triangle Reflections Mode: Describe the new value so the console help matches the code.
                   "3 = legacy Full GI with triangle-traced reflections when e_svoTI_ReflectionMethod is -1.\n"
                   "For new levels, select diffuse GI with this CVar and select the reflection method independently."
                   // End of Code Modification - SVOGI Triangle Reflections Mode
                   );

// Code Modification - Independent Indirect Lighting: Default to triangle reflections independently of diffuse GI.
REGISTER_CVAR_AUTO(int, e_svoTI_ReflectionMethod, 2, VF_EXPERIMENTAL,
                   "Indirect reflection method:\n"
                   "-1 = follow legacy integration mode\n"
                   "0 = Default\n"
                   "1 = Voxel\n"
                   "2 = Ray Tracing (default)\n"
                   "The level environment can override this selection.\n"
                   "r_RT_Reflections_Backend selects software or hardware ray tracing.");
REGISTER_CVAR_AUTO(int, e_svoTI_LegacyReflectionComposition, 0, VF_EXPERIMENTAL,
                   "Specular composition:\n"
                   "0 = independent reflection composition (default)\n"
                   "1 = preserve the legacy voxel and probe composition\n"
                   "    for migrated levels.\n"
                   "ReflectionMethod -1 also uses legacy composition.");
// End of Code Modification - Independent Indirect Lighting
REGISTER_CVAR_AUTO(float, e_svoTI_InjectionMultiplier, 0, VF_NULL,
                   "Modulates light injection (controls the intensity of bounce light)");
REGISTER_CVAR_AUTO(float, e_svoTI_SkyColorMultiplier, 0, VF_NULL,
                   "Controls amount of the sky light\nThis value may be multiplied with TOD fog color");
REGISTER_CVAR_AUTO(float, e_svoTI_UseTODSkyColor, 0, VF_NULL,
                   "if non 0 - modulate sky light with TOD fog color (top)\nValues between 0 and 1 controls the color saturation");
REGISTER_CVAR_AUTO(float, e_svoTI_PortalsDeform, 0, VF_EXPERIMENTAL,
                   "Adjusts the sky light tracing kernel so that more rays are cast in direction of portals\nThis helps getting more detailed sky light indoor but may cause distortion of all other indirect lighting");
REGISTER_CVAR_AUTO(float, e_svoTI_PortalsInject, 0, VF_EXPERIMENTAL,
                   "Inject portal lighting into SVO\nThis helps getting better indoor sky light even with single bounce");
REGISTER_CVAR_AUTO(float, e_svoTI_DiffuseAmplifier, 0, VF_EXPERIMENTAL,
                   "Adjusts the output brightness of cone traced indirect diffuse component");
REGISTER_CVAR_AUTO(int, e_svoTI_NumberOfBounces, 0, VF_EXPERIMENTAL,
                   "Maximum number of indirect bounces (from 0 to 2)\nFirst indirect bounce is completely dynamic\nThe rest of the bounces are cached in SVO and mostly static");
REGISTER_CVAR_AUTO(float, e_svoTI_Saturation, 0, VF_NULL,
                   "Controls color saturation of propagated light");
REGISTER_CVAR_AUTO(float, e_svoTI_PropagationBooster, 0, VF_EXPERIMENTAL,
                   "Controls fading of the light during in-SVO propagation\nValues greater than 1 help propagating light further but may bring more light leaking artifacts");
REGISTER_CVAR_AUTO(float, e_svoTI_DiffuseBias, 0, VF_NULL,
                   "Constant ambient value added to GI\nHelps preventing completely black areas\nIf negative - modulate ambient with near range AO (prevents constant ambient in completely occluded indoor areas)");
REGISTER_CVAR_AUTO(float, e_svoTI_PointLightsBias, 0.2f, VF_EXPERIMENTAL,
                   "Modulates non shadowed injection from point light (helps simulating multiple bounces)");
REGISTER_CVAR_AUTO(float, e_svoTI_DiffuseConeWidth, 0, VF_NULL,
                   "Controls wideness of diffuse cones\nWider cones work faster but may cause over-occlusion and more light leaking\nNarrow cones are slower and may bring more noise");
REGISTER_CVAR_AUTO(float, e_svoTI_ConeMaxLength, 0, VF_NULL,
                   "Maximum length of the tracing rays (in meters)\nShorter rays work faster");
REGISTER_CVAR_AUTO(float, e_svoTI_SpecularAmplifier, 0, VF_NULL,
                   "Adjusts the output brightness of specular component");
REGISTER_CVAR_AUTO(int, e_svoTI_UpdateLighting, 0, VF_EXPERIMENTAL,
                   "When switched from OFF to ON - forces single full update of cached lighting\nIf stays enabled - automatically updates lighting if some light source was modified");
REGISTER_CVAR_AUTO(int, e_svoTI_UpdateGeometry, 0, VF_NULL,
                   "When switched from OFF to ON - forces single complete re-voxelization of the scene\nThis is needed if terrain, brushes or vegetation were modified");
REGISTER_CVAR_AUTO(float, e_svoMinNodeSize, 0, VF_NULL,
                   "Smallest SVO node allowed to create during level voxelization\nSmaller values helps getting more detailed lighting but may work slower and use more memory in pool\nIt may be necessary to increase VoxelPoolResolution in order to prevent running out of voxel pool");
REGISTER_CVAR_AUTO(int, e_svoTI_SkipNonGILights, 0, VF_NULL,
                   "Disable all lights except sun and lights marked to be used for GI\nThis mode ignores all local environment probes and ambient lights");
REGISTER_CVAR_AUTO(int, e_svoTI_LowSpecMode, 0, VF_NULL,
                   "Set low spec mode\nValues greater than 0 scale down internal render targets and simplify shaders\nIf set to -2 it will be initialized by value specified in sys_spec_Shading.cfg (on level load or on spec change)");
REGISTER_CVAR_AUTO(int, e_svoTI_HalfresKernelPrimary, 0, VF_NULL,
                   "Use less rays for first bounce and AO\nThis gives faster frame rate and sharper lighting but may increase noise and GI aliasing");
REGISTER_CVAR_AUTO(int, e_svoTI_HalfresKernelSecondary, 0, VF_EXPERIMENTAL,
                   "Use less rays for secondary bounce\nThis gives faster update of cached lighting but may reduce the precision of secondary bounce\nDifference is only visible with number of bounces more than 1");
REGISTER_CVAR_AUTO(int, e_svoTI_UseLightProbes, 0, VF_NULL,
                   "If enabled - environment probes lighting is multiplied with GI\nIf disabled - diffuse contribution of environment probes is replaced with GI\nIn modes 1-2 it enables usage of global env probe for sky light instead of TOD fog color");
REGISTER_CVAR_AUTO(float, e_svoTI_VoxelizationLODRatio, 0, VF_NULL,
                   "Controls distance LOD ratio for voxelization\nBigger value helps getting more detailed lighting at distance but may work slower and will use more memory in pool\nIt may be necessary to increase VoxelPoolResolution parameter in order to prevent running out of voxel pool");
REGISTER_CVAR_AUTO(int, e_svoTI_VoxelizationMapBorder, 0.f, VF_EXPERIMENTAL,
                   "Skip voxelization of geometry close to the edges of the map\nIn case of offline voxelization this will speedup the export process and reduce data size on disk.");
REGISTER_CVAR_AUTO(int, e_svoVoxelPoolResolution, 0, VF_NULL,
                   "Size of volume textures (x,y,z dimensions) used for SVO data storage\nValid values are 128 and 256\nEngine has to be restarted if this value was modified\nToo big pool size may cause long stalls when some GI parameter was changed");
REGISTER_CVAR_AUTO(float, e_svoTI_SSAOAmount, 0, VF_NULL,
                   "Allows to scale down SSAO (SSDO) amount and radius when GI is active");
REGISTER_CVAR_AUTO(float, e_svoTI_ObjectsMaxViewDistance, 0, VF_NULL,
                   "Voxelize only objects with maximum view distance greater than this value (only big and important objects)\nIf set to 0 - disable this check and also disable skipping of too small triangles\nChanges are visible after full re-voxelization (click <Update geometry> or restart)");
REGISTER_CVAR_AUTO(float, e_svoTI_ObjectsMaxViewDistanceScale, 1, VF_NULL,
                   "Scales e_svoTI_ObjectsMaxViewDistance, so it can be different on consoles.");
REGISTER_CVAR_AUTO(int, e_svoTI_SunRSMInject, 0, VF_EXPERIMENTAL,
                   "Enable additional RSM sun injection\nHelps getting sun bounces in over-occluded areas where primary injection methods are not able to inject enough sun light");
REGISTER_CVAR_AUTO(float, e_svoTI_SSDepthTrace, 0, VF_EXPERIMENTAL,
                   "SVOGI Depth Trace tests for reflected hits in screen depth and samples valid previous-frame scene color. 0 = off (default).\n"
                   "Works with a compatible reflection method while SVOGI is active and applied. See e_svoTI_SSDepthTraceDisablesSSReflections for SSR priority.");
// Code Modification - SVOGI Screen Trace Exclusion: The depth trace above and the screen space reflections both
// trace the screen for the same job, so running them together pays twice and layers one result over the other.
REGISTER_CVAR_AUTO(int, e_svoTI_SSDepthTraceDisablesSSReflections, 1, VF_NULL,
                   "1 = Give e_svoTI_SSDepthTrace priority over r_SSReflections\n"
                   "    while an eligible method requests it (default).\n"
                   "Restores the previous r_SSReflections value, including 0,\n"
                   "when the request ends.\n"
                   "0 = Allow both screen space traces when supported.");
// End of Code Modification - SVOGI Screen Trace Exclusion
// Code Modification - SVOGI Dynamic Sky Environment: Reflections in integration modes 2 and 3 read the live sky and
// volumetric clouds where their rays find nothing, instead of a probe captured once or a constant colour.
REGISTER_CVAR_AUTO(int, e_svoTI_ReflectSkyClouds, 1, VF_NULL,
                   "Show the live sky and volumetric clouds on misses\n"
                   "in Voxel and Ray Tracing reflections.\n"
                   "A small cubemap is computed from sky tables and cloud density\n"
                   "at e_svoTI_ReflectSkyCloudsUpdateInterval.\n"
                   "0 = use the level environment probe.");
REGISTER_CVAR_AUTO(int, e_svoTI_ReflectSkyCloudsQuality, 2, VF_NULL,
                   "Quality of the reflected sky:\n"
                   "0 = 64 texel faces and 12 cloud samples\n"
                   "1 = 128 and 24\n"
                   "2 = 128 and 24 with cloud self shadowing");
REGISTER_CVAR_AUTO(float, e_svoTI_ReflectSkyCloudsBrightness, 0.5f, VF_NULL,
                   "Brightness of the volumetric clouds in the reflected sky");
// Code Modification - SVOGI Sky Environment Cadence
REGISTER_CVAR_AUTO(int, e_svoTI_ReflectSkyCloudsUpdateInterval, 1, VF_NULL,
                   "Frames between full reflected sky cubemap updates (1-8; default 1)");
// End of Code Modification - SVOGI Sky Environment Cadence
// Code Modification - Live Sky Global Probe: The global environment probe is a cubemap captured once, so its sky never
// follows time of day or clouds. Its specular can read the live sky cube instead, filtered into mips for rough surfaces.
REGISTER_CVAR_AUTO(int, e_svoTI_LiveSkyGlobalProbe, 0, VF_NULL,
                   "Global environment probe specular from the live sky:\n"
                   "0 = off (original captured cubemap, default)\n"
                   "1 = live sky and volumetric clouds\n"
                   "Needs the live sky cube (Voxel or Ray Tracing\n"
                   "reflections). Local probes keep their cubemaps.");
// End of Code Modification - Live Sky Global Probe
// End of Code Modification - SVOGI Dynamic Sky Environment
// Code Modification - SVOGI Reflection Fog: The screen fog only covers the path from the camera to the reflecting
// surface; without this the path from that surface to what it reflects stays clear, and far reflections look sharp
// and bright through fog that hides the same objects on screen.
REGISTER_CVAR_AUTO(int, e_svoTI_ReflectFog, 1, VF_NULL,
                   "Apply the level fog along the reflected path\n"
                   "in Voxel and Ray Tracing reflections.\n"
                   "Global height fog: the same formula as on screen,\n"
                   "over the distance from the surface to the hit\n"
                   "Volumetric fog (r_VolumetricFog): 8 steps along the ray\n"
                   "through the fog volume of the previous frame,\n"
                   "the analytic volumetric fog outside it.\n"
                   "Rays that miss are fogged to the far plane, as the sky on screen\n"
                   "0 = disable fog along the reflected path.");
// End of Code Modification - SVOGI Reflection Fog
// Code Modification - SVOGI Volumetric Cloud Shadows: The screen sun shadow already reads the shadow volume of the
// volumetric clouds; SVOGI only knew the old 2D cloud shadow texture, so GI and reflections stayed lit under clouds.
REGISTER_CVAR_AUTO(int, e_svoTI_VolumetricCloudShadows, 1, VF_NULL,
                   "Legacy volumetric cloud shadow policy for diffuse GI and reflections.\n"
                   "Also supplies the inherited value\n"
                   "for e_svoTI_VoxelReflectionCloudShadows.");
REGISTER_CVAR_AUTO(int, e_svoTI_VoxelReflectionCloudShadows, -1, VF_NULL,
                   "Volumetric cloud shadows for the Voxel reflection method.\n"
                   "-1 = inherit e_svoTI_VolumetricCloudShadows\n"
                   "0 = off\n"
                   "1 = on\n"
                   "Reads the existing cloud shadow volume during the specular cone trace.\n"
                   "Diffuse GI keeps its own policy.");
// End of Code Modification - SVOGI Volumetric Cloud Shadows
REGISTER_CVAR_AUTO(int, e_svoTI_AnalyticalOccluders, 0, VF_NULL,
                   "Enable basic support for hand-placed occlusion shapes like box, cylinder and capsule\nThis also enables indirect shadows from characters (shadow capsules are defined in .chrparams file)");
REGISTER_CVAR_AUTO(int, e_svoTI_AnalyticalGI, 0, VF_EXPERIMENTAL,
                   "Completely replace voxel tracing with analytical shapes tracing\nLight bouncing is supported only in integration mode 0");
REGISTER_CVAR_AUTO(int, e_svoTI_TraceVoxels, 1, VF_EXPERIMENTAL,
                   "Include voxels into tracing\nAllows to exclude voxel tracing if only proxies are needed");
REGISTER_CVAR_AUTO(float, e_svoTI_TranslucentBrightness, 0, VF_NULL,
                   "Adjusts the brightness of semi translucent surfaces\nAffects mostly vegetation leaves and grass\n"
									 "Setting this parameter to zero disables custom GI processing for translucent surfaces");
REGISTER_CVAR_AUTO(int, e_svoStreamVoxels, 0, VF_EXPERIMENTAL,
                   "Enable steaming of voxel data from disk instead of run-time voxelization\n"
                   "Steaming used only in launcher, in the editor voxels are always run-time generated\n"
                   "If enabled, level export will include voxels pre-computation process which may take up to one hour for big complex levels");

// dump cvars for UI help
#ifdef CVAR_CPP
	#ifdef DUMP_UI_PARAMETERS
{
	FILE* pFile = 0;
	fopen_s(&pFile, "cvars_dump.txt", "wt");
	for (int i = 0; i < m_arrVars.Count(); i++)
	{
		ICVar* pCVar = m_arrVars[i];

		if (pCVar->GetFlags() & VF_EXPERIMENTAL)
			continue;

		int offset = strstr(pCVar->GetName(), "e_svoTI_") ? 8 : 5;

		#define IsLowerCC(c) (c >= 'a' && c <= 'z')
		#define IsUpperCC(c) (c >= 'A' && c <= 'Z')

		string sText = pCVar->GetName() + offset;

		for (int i = 1; i < sText.length() - 1; i++)
		{
			// insert spaces between words
			if ((IsLowerCC(sText[i - 1]) && IsUpperCC(sText[i])) || (IsLowerCC(sText[i + 1]) && IsUpperCC(sText[i - 1]) && IsUpperCC(sText[i])))
				sText.insert(i++, ' ');

			// convert single upper cases letters to lower case
			if (IsUpperCC(sText[i]) && IsLowerCC(sText[i + 1]))
			{
				unsigned char cNew = (sText[i] + ('a' - 'A'));
				sText.replace(i, 1, 1, cNew);
			}
		}

		fputs(sText.c_str(), pFile);
		fputs("\n", pFile);

		sText = pCVar->GetHelp();
		sText.insert(0, "\t");
		sText.replace("\n", "\n\t");

		fputs(sText.c_str(), pFile);
		fputs("\n", pFile);
		fputs("\n", pFile);
	}
	fclose(pFile);
}
	#endif // DUMP_UI_PARAMETERS
#endif   // CVAR_CPP

REGISTER_CVAR_AUTO(float, e_svoTI_VoxelOpacityMultiplier, 1, VF_NULL, "Allows making voxels more opaque, helps reducing light leaks");
REGISTER_CVAR_AUTO(float, e_svoTI_SkyLightBottomMultiplier, 0, VF_NULL, "Modulates sky light coming from the bottom");
// Code Modification - RT Reflection Defaults: Enable applying level lighting by default while preserving the runtime debug override.
REGISTER_CVAR_AUTO(int, e_svoTI_Apply, 1, VF_NULL, "Apply Total Illumination when active for the level: 1 = apply (default), 0 = temporarily disable for debugging");
REGISTER_CVAR_AUTO(float, e_svoTI_Diffuse_Spr, 0, VF_NULL, "Adjusts the kernel of diffuse tracing; big value will merge all cones into single vector");
REGISTER_CVAR_AUTO(int, e_svoTI_Diffuse_Cache, 0, VF_NULL, "Pre-bake lighting in SVO and use it instead of cone tracing");
REGISTER_CVAR_AUTO(int, e_svoTI_SpecularFromDiffuse, 0, VF_EXPERIMENTAL, "Compute simplified specular lighting using intermediate results of diffuse SVO tracing\nIn this mode environment probes are not used. It works fine for materials with low smoothness but works wrong for mirrors");
REGISTER_CVAR_AUTO(int, e_svoTI_DynLights, 1, VF_NULL, "Allow single real-time indirect bounce from marked dynamic lights");
REGISTER_CVAR_AUTO(int, e_svoTI_ForceGIForAllLights, 0, VF_NULL, "Force dynamic GI for all lights except ambient lights and sun\nThis allows to quickly get dynamic GI working in unprepared scenes");
REGISTER_CVAR_AUTO(float, e_svoTI_ConstantAmbientDebug, 0, VF_NULL, "Replace GI computations with constant ambient color for GI debugging");
REGISTER_CVAR_AUTO(int, e_svoTI_ShadowsFromSun, 0, VF_EXPERIMENTAL, "Calculate sun shadows using SVO ray tracing\nNormally supposed to be used in combination with normal shadow maps and screen space shadows");
REGISTER_CVAR_AUTO(float, e_svoTI_ShadowsSoftness, 1.25f, VF_EXPERIMENTAL, "Controls softness of ray traced shadows");
REGISTER_CVAR_AUTO(int, e_svoTI_ShadowsFromHeightmap, 0, VF_EXPERIMENTAL, "Include terrain heightmap (whole level) into ray-traced sun shadows");
REGISTER_CVAR_AUTO(int, e_svoTI_Troposphere_Active, 0, VF_EXPERIMENTAL, "Activates SVO atmospheric effects (completely replaces default fog computations)\nIt is necessary to re-voxelize the scene after activation");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_Brightness, 0, VF_EXPERIMENTAL, "Controls intensity of atmospheric effects.");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_Ground_Height, 0, VF_EXPERIMENTAL, "Minimum height for atmospheric effects");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_Layer0_Height, 0, VF_EXPERIMENTAL, "Layered fog level");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_Layer1_Height, 0, VF_EXPERIMENTAL, "Layered fog level");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_Snow_Height, 0, VF_EXPERIMENTAL, "Snow on objects height");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_Layer0_Rand, 0, VF_EXPERIMENTAL, "Layered fog randomness");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_Layer1_Rand, 0, VF_EXPERIMENTAL, "Layered fog randomness");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_Layer0_Dens, 0, VF_EXPERIMENTAL, "Layered fog Density");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_Layer1_Dens, 0, VF_EXPERIMENTAL, "Layered fog Density");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_CloudGen_Height, 1000.f, VF_EXPERIMENTAL, "Maximum height for atmospheric effects");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_CloudGen_Freq, 0, VF_EXPERIMENTAL, "CloudsGen magic number");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_CloudGen_FreqStep, 0, VF_EXPERIMENTAL, "CloudsGen magic number");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_CloudGen_Scale, 0, VF_EXPERIMENTAL, "CloudsGen magic number");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_CloudGenTurb_Freq, 0, VF_EXPERIMENTAL, "CloudsGen magic number");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_CloudGenTurb_Scale, 0, VF_EXPERIMENTAL, "CloudsGen magic number");
REGISTER_CVAR_AUTO(float, e_svoTI_Troposphere_Density, 0, VF_EXPERIMENTAL, "Density of the atmosphere");
REGISTER_CVAR_AUTO(int, e_svoTI_Troposphere_Subdivide, 0, VF_EXPERIMENTAL, "Build detailed SVO also in areas not filled by geometry");
REGISTER_CVAR_AUTO(float, e_svoTI_RsmConeMaxLength, 12.f, VF_NULL, "Maximum length of the RSM rays (in meters)\nShorter rays work faster");
#if !CRY_PLATFORM_CONSOLE
REGISTER_CVAR_AUTO(int, e_svoTI_RsmUseColors, 1, VF_NULL, "Render also albedo colors and normals during RSM generation and use it in cone tracing");
#else
REGISTER_CVAR_AUTO(int, e_svoTI_RsmUseColors, 0, VF_NULL, "Render also albedo colors and normals during RSM generation and use it in cone tracing");
#endif
REGISTER_CVAR_AUTO(int, e_svoTI_Reflect_Vox_Max, 100, VF_NULL, "Controls amount of voxels allowed to refresh every frame");
REGISTER_CVAR_AUTO(int, e_svoTI_Reflect_Vox_MaxEdit, 10000, VF_NULL, "Controls amount of voxels allowed to refresh every frame during lights editing");
REGISTER_CVAR_AUTO(int, e_svoTI_Reflect_Vox_Max_Overhead, 50, VF_NULL, "Controls amount of voxels allowed to refresh every frame");
REGISTER_CVAR_AUTO(int, e_svoTI_RT_Active, 0, VF_EXPERIMENTAL, "Activates mesh ray tracing for reflections\nIt is necessary to re-voxelize the scene after activation");
REGISTER_CVAR_AUTO(float, e_svoTI_RT_MaxDistRay, 0, VF_EXPERIMENTAL, "Maximum ray distance for mesh tracing");
REGISTER_CVAR_AUTO(float, e_svoTI_RT_MaxDistCam, 0, VF_EXPERIMENTAL, "Maximum camera distance for mesh tracing");
REGISTER_CVAR_AUTO(float, e_svoTI_RT_MinGloss, 0, VF_EXPERIMENTAL, "Minimum surface glossiness for mesh tracing");
REGISTER_CVAR_AUTO(float, e_svoTI_RT_MinRefl, 0, VF_EXPERIMENTAL, "Minimum surface reflectance for mesh tracing");
// Code Modification - Ray Tracing File Layout: The r_RT_Reflections_* variables live in their own file under RayTracing.
#include "../RayTracing/RayTracingCVars.inl"
// End of Code Modification - Ray Tracing File Layout
REGISTER_CVAR_AUTO(int, e_svoTI_RT_MaxTrisPerVoxel, 100, VF_EXPERIMENTAL, "Maximum number of triangles registered per voxel");
REGISTER_CVAR_AUTO(int, e_svoTI_RT_MaxTexRes, 512, VF_EXPERIMENTAL, "Maximum texture size for GPU tracing");
REGISTER_CVAR_AUTO(float, e_svoTI_RT_SafetyBorder, 0.25f, VF_EXPERIMENTAL, "Extend the area of voxel to triangle intersection. This makes sure the ray finds all necessary triangles");
REGISTER_CVAR_AUTO(float, e_svoTI_Specular_Sev, 1, VF_NULL, "Controls severity of specular cones; this value limits the material glossiness");
REGISTER_CVAR_AUTO(float, e_svoVoxDistRatio, 14.f, VF_NULL, "Limits the distance where real-time GPU voxelization used");
REGISTER_CVAR_AUTO(int, e_svoVoxGenRes, 512, VF_NULL, "GPU voxelization dummy render target resolution");
REGISTER_CVAR_AUTO(float, e_svoVoxNodeRatio, 4.f, VF_NULL, "Limits the real-time GPU voxelization only to leaf SVO nodes");
REGISTER_CVAR_AUTO(int, e_svoTI_GsmCascadeLod, 2, VF_NULL, "Sun shadow cascade LOD for RSM GI");
REGISTER_CVAR_AUTO(float, e_svoTI_TemporalFilteringBase, .25f, VF_NULL, "Controls amount of temporal smoothing\n0 = less noise and aliasing, 1 = less ghosting");
REGISTER_CVAR_AUTO(float, e_svoTI_HighGlossOcclusion, 0.f, VF_NULL, "Normally specular contribution of env probes is corrected by diffuse GI\nThis parameter controls amount of correction (usually darkening) for very glossy and reflective surfaces");
REGISTER_CVAR_AUTO(int, e_svoTI_VoxelizeUnderTerrain, 0, VF_NULL, "0 = Skip underground triangles during voxelization");
REGISTER_CVAR_AUTO(int, e_svoTI_VoxelizeHiddenObjects, 0, VF_NULL, "0 = Skip hidden objects during voxelization");
REGISTER_CVAR_AUTO(int, e_svoTI_AsyncCompute, 0, VF_NULL, "Use asynchronous compute for SVO updates");

#if defined (CRY_PLATFORM_CONSOLE) || defined (CRY_PLATFORM_MOBILE)
const int svoTI_numStreamingThreads = 1;
#else
const int svoTI_numStreamingThreads = 2;
#endif

REGISTER_CVAR_AUTO(int, e_svoTI_NumStreamingThreads, svoTI_numStreamingThreads, VF_NULL, "Set number of voxelization data streaming threads");

// Code Modification - Split Radiance Cascades CVars: Probe GI method 3 settings live in their own file.
#include "SceneTreeSRCCVars.inl"
// End of Code Modification - Split Radiance Cascades CVars

// Code Modification - GI CVar Aliases: Neutral names for the shared GI switches; registration only, no new members.
#include "GICVars.inl"
// End of Code Modification - GI CVar Aliases
