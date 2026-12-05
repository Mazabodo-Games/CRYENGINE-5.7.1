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

// Code Modification - Ray Tracing CVar Names: Keep legacy commands functional and list only the public names.
#ifdef CVAR_CPP
	#define REGISTER_RT_REFLECTION_CVAR(_type, _var, _public, _def_val, _flags, _comment) \
	  REGISTER_CVAR_AUTO(_type, _var, _def_val, (_flags) | VF_INVISIBLE, _comment); \
	  m_arrVars.Add(REGISTER_CVAR3(#_public, _var, _var, _flags, _comment))
#else
	#define REGISTER_RT_REFLECTION_CVAR(_type, _var, _public, _def_val, _flags, _comment) \
	  REGISTER_CVAR_AUTO(_type, _var, _def_val, _flags, _comment)
#endif
// End of Code Modification - Ray Tracing CVar Names

// Code Modification - Probe GI: Keep experimental field controls independent of the legacy mode.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_Enable, 0, VF_NULL, "Enable the experimental Probe GI diffuse producer on DX11");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ValidatedScene, 0, VF_NULL, "Assertion for a verified supported scene with complete triangle residency; see the integration guide");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_AllowSkyMiss, 0, VF_NULL, "A complete finite trace miss may evaluate the sky only when the test scene justifies this assumption");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SparseSlots, 0, VF_NULL, "Physical probe slots reserved for visible surface requests; zero uses dense clipmaps"); // Code Modification - Probe Sparse Allocation
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SparseKeepFrames, 0, VF_NULL, "Protect recently requested sparse probes from eviction for this many frames"); // Code Modification - Probe Sparse Residency
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_GridResolution, 14, VF_NULL, "Probe cells per axis, 4 to 64, subject to the total physical capacity");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_Clipmaps, 4, VF_NULL, "Automatic camera clipmaps, 1 to 6");
// Code Modification - Probe Clipmap Anchoring: Allow position-only layout for checking direction-dependent lighting.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ClipmapScrollMargin, 2, VF_NULL, "Clipmap movement hysteresis in cells, 0 to 2; zero anchors each level to the current camera cell");
// Code Modification - Probe Cascade Transition: Make a wider crossfade available for scrolling grids.
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ClipmapBlendCells, 1.0f, VF_NULL, "Cascade crossfade width in cells, 1 to 4");
// Code Modification - Probe Distance Transition: Preserve the close range crossfade while widening distant transitions.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_DistanceBlend, -1, VF_NULL, "Continuous cascade boundaries: -1 automatic for sparse probes, 0 off, 1 on; wider blends apply at distance");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_CellSize, 0.65f, VF_NULL, "First clipmap spacing in meters");
// Code Modification - Probe Cascade Spacing: Make intermediate spacing tunable within the existing probe capacity.
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ClipmapSpacingRatio, 2.0f, VF_NULL, "Ratio of probe spacing between successive clipmaps, 1.25 to 2");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_RayDistance, 32.0f, VF_NULL, "Finite primary and directional shadow ray reach in meters");
// Code Modification - Probe Update Priority: Optionally warm the field toward the primary view first.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_PrioritizeView, 0, VF_NULL, "Prefer probes in front of the camera during initial updates; preserve offscreen updates");
// Code Modification - Probe Surface Priority: Spend the existing trace budget where visible pixels read the field.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_PrioritizeVisibleSurfaces, 0, VF_NULL, "Visible probe priority: 0 disabled, 1 continuous, 2 first update only");
// Code Modification - Probe Bounce Coverage: Test residency at indirect hits without changing the ray budget.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_BounceCoverage, 0, VF_NULL, "Request sparse probe cells at nearby indirect hits for surface lighting: 0 off, 1 on");
// End of Code Modification - Probe Bounce Coverage
// Code Modification - Surface Ray Budget: Tune surface transport independently of the volumetric ray grid.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SurfaceRays, 8, VF_NULL, "Cosine-weighted rays per surface anchor update (8 to 64)");
// End of Code Modification - Surface Ray Budget
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_UpdateBudget, 100, VF_NULL, "Maximum updated probes per frame");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_RayResolution, 16, VF_NULL, "Directional ray resolution; rays per updated probe are the square of this value");
// Code Modification - Probe Visibility Resolution: Allow independent evaluation of the visibility atlas.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_VisibilityResolution, 0, VF_NULL, "Directional visibility resolution; 0 matches the ray grid, explicit values are clamped to [4,16]");
// Code Modification - Probe Angular Visibility: Filter one-ray visibility bins without reducing directional resolution.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_FilterMatchedVisibility, 0, VF_NULL, "Visibility for matching angular grids: 0 per ray, 1 angular filter, 2 clamp isolated long rays"); // Code Modification - Probe Visibility Outliers
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_IrradianceResolution, 6, VF_NULL, "Directional irradiance resolution per probe");
// Code Modification - Probe Surface Placement: Keep the uniform grid available for direct comparisons.
// Code Modification - Probe Surface Gather: Keep the additional BVH trace pass opt-in.
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_SurfaceGather, 0.0f, VF_NULL, "Experimental surface hemisphere gather blend, 0 disables the additional pass");
// Code Modification - Probe GI Temporal Resolve: Allow direct comparison with the unfiltered diffuse gather.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_TemporalResolve, 0, VF_NULL, "Reproject diffuse irradiance on matching receivers (0 off, 1 on)");
// End of Code Modification - Probe GI Temporal Resolve
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_ScreenTraces, 0, VF_NULL, "Use screen-space tracing first in the Screen Probe Gather method"); // Code Modification - Screen Probe Gather: Keep the experimental trace opt-in.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_AdaptiveScreenProbes, 0, VF_NULL, "Add a secondary screen probe where a tile contains distinct surfaces"); // Code Modification - Adaptive Screen Probes
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SurfacePlacement, 0, VF_NULL, "Use visible surfaces to reposition probes within their logical cells");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_Downsample, 2, VF_NULL, "Gather at half or full width and height; 2 uses depth and normal aware upsampling");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ContactOcclusion, 0.65f, VF_NULL, "Short-range diffuse contact visibility strength; zero bypasses the screen-space taps");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ContactRadiusPixels, 32.0f, VF_NULL, "Maximum screen-space contact radius at full resolution");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ContactMaxDistance, 0.65f, VF_NULL, "World-distance limit for contact occlusion in meters");
// Code Modification - Probe GI Ambient Occlusion: Scope the native AO preset to the probe-lit view.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_NativeAO, 1, VF_NULL, "Probe GI screen-space AO: -1 use renderer settings and probe contact, 0 off, 1 on");
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_AOMethod, 1, VF_NULL, "Probe GI native screen-space AO method: 0 SSDO, 1 CTAO, 2 GT-SSDO, 3 reference");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_AORadius, 1.35f, VF_NULL, "Probe GI ambient occlusion radius in meters");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_AOStrength, 1.65f, VF_NULL, "Probe GI ambient occlusion applied only to indirect diffuse");
// End of Code Modification - Probe GI Ambient Occlusion
// Code Modification - Probe GI Debug: Display placement validity or the active cascade without a GPU readback.
// Code Modification - Probe Demand Debug: Expose the visible interpolation subset alongside the full volume.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_DebugProbes, 0, VF_NULL, "Probe display: 0 off, 1 or 3 cached irradiance, 2 valid probes by cascade, 4 placement status, 5 irradiance near visible surfaces, 6 surface radiosity anchors"); // Code Modification - Surface Radiosity Debug
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_DebugClipmap, -1, VF_NULL, "Cascade displayed by the probe overlay; -1 displays all cascades");
// Code Modification - Probe GI Debug Shape: Keep the overlay geometry independent of what it displays.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_DebugProbeShape, 0, VF_NULL, "Geometry for the probe overlay: 0 spheres, 1 cubes");
// Code Modification - Probe GI Debug Lighting: Isolate the energy sources that can tint indirect light.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_DebugLighting, 0, VF_NULL, "Lighting isolation: 0 full, 1 sun only, 2 first bounce from direct lights, 3 emissive only, 4 multiple bounces from direct lights");
// Code Modification - Probe GI Sampling Bias: Let indoor tests tune the two receiver offsets in cell units.
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_NormalBias, 0.2f, VF_NULL, "Sample offset along the surface normal, in probe cell units");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ViewBias, 0.2f, VF_NULL, "Maximum diffuse sample offset toward the camera, in probe cell units");
// Code Modification - Probe Publication Fade: Keep the original gather available for comparison.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_PublicationFadeFrames, 8, VF_NULL, "Diffuse gather fade-in for newly valid world-space probes, 0 off, 1 to 16 frames");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_FarViewBias, 0.0f, VF_NULL, "Far diffuse sample offset toward the camera, in probe cell units; zero keeps ViewBias at every distance"); // Code Modification - Probe Distant Sampling
// End of Code Modification - Probe GI Sampling Bias
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_VisibilityFloor, 0.0f, VF_NULL, "Minimum cached visibility; zero prevents fully occluded probes from contributing");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_ReflectionIndirect, 1.0f, VF_NULL, "Scale the probe field at ray traced reflection hits; zero disables this lookup");
// Code Modification - Probe Light Attenuation: Allow comparison with existing local-light content.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_PhysicalLightFalloff, 0, VF_NULL, "Use renderer attenuation for regular point and projector lights");
// Code Modification - Probe Local Lighting History: Opt in to a separate radiance layer for local sources.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_SplitLocalHistory, 0, VF_NULL, "Local indirect history: 0 unified, 1 separate from directional, 2 two independent local groups");
// Code Modification - Probe Bounce Chroma: Calibrate recurrent color independently of the direct bounce.
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_RecurrentSaturation, 1.0f, VF_NULL, "Saturation retained by recurrent diffuse illumination in the main atlas; 1 preserves the original path");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_LightScale, 1.3f, VF_NULL, "Indirect sun and local light calibration multiplier");
// Code Modification - Probe GI Live Sky: Opt in after checking that the trace scene covers occluders.
REGISTER_CVAR_AUTO(int, e_ti_ProbeGI_LiveSky, 0, VF_NULL, "Use the dynamic sky cubemap for verified Probe GI ray misses");
REGISTER_CVAR_AUTO(float, e_ti_ProbeGI_SkyScale, 0.0f, VF_NULL, "Upper and lower sky radiance multiplier; set after calibrating the test scene");
// End of Code Modification - Probe GI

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
REGISTER_CVAR_AUTO(int, e_svoTI_KeepLowResDiffuse, 1, VF_NULL, "Enable 32-bit diffuse copies and static diffuse UV transforms in SVOGI. Rebuild voxel geometry after changing.");
// Code Modification - SVO GI Terrain Detail Layers: Match the source engine's default painted layer sampling.
REGISTER_CVAR_AUTO(int, e_svoTI_TerrainDetailLayerColor, 1, VF_NULL, "Sample painted terrain detail diffuse layers when building voxels. Rebuild voxel geometry after changing.");
// Code Modification - SVOGI Distant Terrain: Restore terrain beyond local reflection coverage with the root heightfield.
REGISTER_CVAR_AUTO(int, e_svoTI_DistantTerrainReflections, 1, VF_NULL, "Use terrain height and macro color when a specular ray continues beyond SVOGI coverage.");
REGISTER_CVAR_AUTO(float, e_svoTI_MinVoxelOpacity, 0.1f, VF_NULL, "Voxelize only geometry with opacity higher than specified value");
REGISTER_CVAR_AUTO(float, e_svoTI_MinReflectance, 0.2f, VF_NULL, "Controls light bouncing from very dark surfaces (and from surfaces missing in RSM)");
REGISTER_CVAR_AUTO(int, e_svoTI_ObjectsLod, 1, VF_NULL, "Mesh LOD used for voxelization\nChanges are visible only after re-voxelization (click <Update geometry> or restart)");
// Code Modification - SVOGI Diffuse Energy: This changes the diffuse color stored in freshly voxelized geometry.
REGISTER_CVAR_AUTO(int, e_svoTI_MaterialDiffuseEnergy, 0, VF_REQUIRE_LEVEL_RELOAD,
                   "Apply Illum diffuse energy conservation to voxelized materials with constant specular color. 0 = legacy (default), 1 = enabled. Set before voxelization and regenerate any compiled voxel data.");
REGISTER_CVAR_AUTO(float, e_svoTI_AnalyticalOccludersRange, 4.f, VF_NULL, "Shadow length");
REGISTER_CVAR_AUTO(float, e_svoTI_AnalyticalOccludersSoftness, 0.5f, VF_NULL, "Shadow softness");
REGISTER_CVAR_AUTO(int, e_svoRootless, !gEnv->IsEditor(), VF_NULL, "Limits the area covered by SVO. Limits number of tree levels and speedup the tracing.");
REGISTER_CVAR_AUTO(float, e_svoTI_DistantSsaoAmount, 0.5f, VF_NULL, "Large scale SSAO intensity in the distance");
REGISTER_CVAR_AUTO(float, e_svoTI_PointLightsMaxDistance, 20.f, VF_NULL, "Maximum distance at which point lights produce light bounces");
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
                   "Indirect reflection method: -1 = follow legacy integration mode, 0 = Default, 1 = Voxel, 2 = Ray Tracing (default).\n"
                   "The level environment can override this selection. r_RT_Reflections_Backend selects software or hardware ray tracing.");
REGISTER_CVAR_AUTO(int, e_svoTI_LegacyReflectionComposition, 0, VF_EXPERIMENTAL,
                   "Specular composition: 0 = independent reflection composition (default); 1 = preserve the legacy voxel and probe composition for migrated levels.\n"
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
                   "1 = Give e_svoTI_SSDepthTrace priority over r_SSReflections while an eligible method requests it (default).\n"
                   "Restores the previous r_SSReflections value, including 0, when the request ends.\n"
                   "0 = Allow both screen space traces when supported.");
// End of Code Modification - SVOGI Screen Trace Exclusion
// Code Modification - SVOGI Dynamic Sky Environment: Reflections in integration modes 2 and 3 read the live sky and
// volumetric clouds where their rays find nothing, instead of a probe captured once or a constant colour.
REGISTER_CVAR_AUTO(int, e_svoTI_ReflectSkyClouds, 1, VF_NULL,
                   "Show the live sky and volumetric clouds on misses in Voxel and Ray Tracing reflections.\n"
                   "A small cubemap is computed from sky tables and cloud density at e_svoTI_ReflectSkyCloudsUpdateInterval.\n"
                   "0 = use the level environment probe.");
REGISTER_CVAR_AUTO(int, e_svoTI_ReflectSkyCloudsQuality, 2, VF_NULL,
                   "Quality of the reflected sky: 0 = 64 texel faces and 12 cloud samples, 1 = 128 and 24, 2 = 128 and 24 with cloud self shadowing");
REGISTER_CVAR_AUTO(float, e_svoTI_ReflectSkyCloudsBrightness, 0.5f, VF_NULL,
                   "Brightness of the volumetric clouds in the reflected sky");
// Code Modification - SVOGI Sky Environment Cadence
REGISTER_CVAR_AUTO(int, e_svoTI_ReflectSkyCloudsUpdateInterval, 1, VF_NULL,
                   "Frames between full reflected sky cubemap updates (1-8; default 1)");
// End of Code Modification - SVOGI Sky Environment Cadence
// End of Code Modification - SVOGI Dynamic Sky Environment
// Code Modification - SVOGI Reflection Fog: The screen fog only covers the path from the camera to the reflecting
// surface; without this the path from that surface to what it reflects stays clear, and far reflections look sharp
// and bright through fog that hides the same objects on screen.
REGISTER_CVAR_AUTO(int, e_svoTI_ReflectFog, 1, VF_NULL,
                   "Apply the level fog along the reflected path in Voxel and Ray Tracing reflections.\n"
                   "Global height fog: the same formula as on screen, over the distance from the surface to the hit\n"
                   "Volumetric fog (r_VolumetricFog): 8 steps along the ray through the fog volume of the previous frame,\n"
                   "the analytic volumetric fog outside it. Rays that miss are fogged to the far plane, as the sky on screen\n"
                   "0 = disable fog along the reflected path.");
// End of Code Modification - SVOGI Reflection Fog
// Code Modification - SVOGI Volumetric Cloud Shadows: The screen sun shadow already reads the shadow volume of the
// volumetric clouds; SVOGI only knew the old 2D cloud shadow texture, so GI and reflections stayed lit under clouds.
REGISTER_CVAR_AUTO(int, e_svoTI_VolumetricCloudShadows, 1, VF_NULL,
                   "Legacy volumetric cloud shadow policy for diffuse GI and reflections. Also supplies the inherited value for e_svoTI_VoxelReflectionCloudShadows.");
REGISTER_CVAR_AUTO(int, e_svoTI_VoxelReflectionCloudShadows, -1, VF_NULL,
                   "Volumetric cloud shadows for the Voxel reflection method. -1 = inherit e_svoTI_VolumetricCloudShadows; 0 = off; 1 = on.\n"
                   "Reads the existing cloud shadow volume during the specular cone trace. Diffuse GI keeps its own policy.");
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
// Code Modification - SVOGI Triangle Reflections CVars: Integration mode 3 has its own controls. The e_svoTI_RT_* group
// above belongs to the per voxel triangle lists and changes the voxel brick layout, so it is not reused.
// Code Modification - RT Reflection Defaults: Use the same default traversal on DX11 and DX12 and bound the ray budget.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_Backend, r_RT_Reflections_Backend, 0, VF_NULL,
                   "Traversal backend when the effective reflection method is Ray Tracing.\n"
                   "0 = Software (default): the pixel shader traverses the hierarchy on Direct3D 11 and 12.\n"
                   "1 = Hardware: GPU ray queries (Direct3D 12 with ray tracing tier 1.1); falls back to 0 when unavailable");
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_MaxDistRay, r_RT_Reflections_MaxRayDistance, 16.0f, VF_NULL, "Maximum triangle-ray length in meters (default 16). Rays that do not hit within this distance use the configured miss handling.");
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_MaxDistCam, r_RT_Reflections_MaxCameraDistance, 24.0f, VF_NULL, "Camera distance in meters at which ray-traced reflection coverage fades to the active base (default 24).");
// End of Code Modification - RT Reflection Defaults
// Code Modification - Reflection CVar Help: Explain eligibility separately from resolution, coverage, and filtering.
// Code Modification - RT Reflection Defaults: Retain rougher receivers at the default reduced trace resolution.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_MinSmoothness, r_RT_Reflections_MinSmoothness, 0.40f, VF_NULL,
                   "Minimum receiver smoothness for ray-traced reflections (default 0.40). Coverage fades in over the next 0.1.\n"
                   "e_svoTI_BVH_RoughnessTraceReduction controls pixel coverage among eligible receivers.");
// Code Modification - SVOGI Triangle Reflections Resolution: A fraction of the screen, as the other resolution controls read.
// Code Modification - RT Reflection Defaults: Trace at half resolution per axis to limit pixel cost.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_ResScale, r_RT_Reflections_ResolutionScale, 0.5f, VF_NULL,
                   "Internal reflection resolution per axis, from 0.25 to 1. 1 = native; 0.5 (default) = half width and height (960 x 540 at 1080p).\n"
                   "Output is composited at full resolution.");
// Code Modification - BVH Reflection Denoiser: Select the sampling and reconstruction path with one control.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_ReflectionDenoiser, r_RT_Reflections_Denoiser, 2, VF_NULL,
                   "0 = raw trace, 1 = fixed glossy sampling with temporal stabilization, 2 = progressive glossy sampling (default).\n"
                   "Both filtered modes reuse valid history and respond to motion and lighting changes.");
// Code Modification - BVH Hit Materials: Enable the textured hit path independently of the denoiser.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_HitMaterialMaps, r_RT_Reflections_HitMaterialMaps, 1, VF_NULL, "Evaluate normal, specular, smoothness and emittance maps at ray-traced reflection hits");
// Code Modification - BVH Mirror Ray Density: Opt in to fewer traced pixels at native resolution.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_MirrorCheckerboard, r_RT_Reflections_MirrorCheckerboard, 0, VF_EXPERIMENTAL,
                   "Reduce traced pixels on smooth receivers at e_svoTI_BVH_ResScale 1 with denoiser mode 1 or 2.\n"
                   "0 = full density on perfect mirrors (default); 1 = alternate checkerboard parity each frame; 2 = checkerboard with directional reconstruction.");
// End of Code Modification - BVH Mirror Ray Density
// Code Modification - BVH Roughness Ray Density: Keep pixel coverage independent of reflection resolution and angular spread.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_RoughnessTraceReduction, r_RT_Reflections_RoughnessTraceReduction, 1.0f, VF_EXPERIMENTAL,
                   "How much roughness reduces the number of traced pixels at the chosen e_svoTI_BVH_ResScale.\n"
                   "0 = disable roughness-based skipping, 1 = original reduction (default), intermediate values keep more pixels.\n"
                   "The minimum smoothness, trace distance, and optional mirror checkerboard still control eligibility. Rough reflections keep their angular spread.");
// End of Code Modification - SVOGI Triangle Reflections Resolution
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_Samples, r_RT_Reflections_Samples, 1, VF_NULL,
                   "Maximum primary rays per traced pixel for the software backend, from 1 to 4 (default 1). Extra rays are weighted by roughness.\n"
                   "Hardware DXR traces one primary ray per eligible pixel. Use e_svoTI_BVH_ResScale or the density controls to change how many pixels trace.");
// End of Code Modification - Reflection CVar Help
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_SunShadowRay, r_RT_Reflections_SunShadowRay, 1, VF_NULL, "1 = the sun light on a reflected surface is shadowed by a triangle ray (crisp), 0 = by a voxel cone only");
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_HitIndirect, r_RT_Reflections_HitIndirect, 1.0f, VF_NULL, "Scale of the voxel GI gathered at a reflected surface; 0 = direct light and emissive only (cheaper)");
// Code Modification - BVH Raster Diffuse: Preserve world-space sampling as an independent comparison mode.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_ReuseRasterDiffuse, 1, VF_NULL, "Reuse current SVOGI diffuse irradiance at depth- and normal-matched BVH hits in integration mode 1. 0 = world-space gather only; 1 = enabled (default).");
// Code Modification - BVH Hit Diffuse Probes: Use captured irradiance where raster SVOGI cannot validate the hit.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_HitDiffuseProbes, 0, VF_NULL, "Use diffuse environment-probe irradiance for reflected hits without validated raster irradiance. 0 = voxel gather (default); 1 = use available probes before the voxel fallback.");
// Code Modification - BVH Hit Indirect Cost: Preserve the original diffuse gather as the quality reference.
// Code Modification - BVH Diffuse Irradiance: Preserve the existing quality values for saved configurations.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_HitIndirectCones, r_RT_Reflections_HitIndirectCones, 4, VF_NULL, "Indirect diffuse sampling at reflected hits: 4 = broad world-space gather (default), 3 = legacy three-cone ring.");
// Code Modification - BVH Secondary Hit Indirect: Keep the primary gather at reference quality when only the secondary ray needs a cheaper option.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_HitSecondaryIndirectCones, r_RT_Reflections_HitSecondaryIndirectCones, 4, VF_NULL, "Indirect diffuse sampling at secondary reflected hits: 4 = follow HitIndirectCones (default), 3 = use the legacy three-cone ring.");
// End of Code Modification - BVH Diffuse Irradiance
// Code Modification - BVH DXR Refit Batching: Compare bounded parallel scratch with the serialized refit path.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_DXRBatchRefits, r_RT_Reflections_BVH_DXRBatchRefits, 0, VF_EXPERIMENTAL, "DXR only: batch up to four independent BLAS refits (0 = serialized, 1 = batched with up to 4 MiB of scratch)");
// End of Code Modification - BVH DXR Refit Batching
// End of Code Modification - BVH Secondary Hit Indirect
// End of Code Modification - BVH Hit Indirect Cost
// Code Modification - RT Reflection Defaults: Keep dense foliage out of the default reflection geometry budget.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_Vegetation, r_RT_Reflections_Vegetation, 0, VF_NULL, "1 = vegetation objects are part of the reflected triangle set; 0 = left out (default), cheaper with dense foliage");
// Code Modification - BVH Vegetation: Bound the per-instance refit work in dense outdoor scenes.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_VegetationDeformTriangles, r_RT_Reflections_VegetationDeformTriangles, 12000, VF_NULL, "Maximum vegetation triangles with wind bending in reflections per frame; 0 = static vegetation");
// Code Modification - BVH Auto Merge Cadence: Tune pose scheduling within the shared deformation budget.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_AutoMergeNearInterval, r_RT_Reflections_AutoMergeNearInterval, 2, VF_NULL, "Frames between pose updates for each of the 24 nearest Auto Merge plants in BVH reflections (1-60; 1 = every frame, 2 = default)");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_AutoMergeFarUpdates, r_RT_Reflections_AutoMergeFarUpdates, 4, VF_NULL, "Maximum distant Auto Merge plant pose updates requested per frame in BVH reflections (4 = default, 0 = hold cached poses); limited by e_svoTI_BVH_VegetationDeformTriangles");
// Code Modification - BVH Auto Merge Cadence: Allow bounded retries for unchanged or unavailable poses.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_AutoMergeFarRetry, r_RT_Reflections_AutoMergeFarRetry, 0, VF_EXPERIMENTAL, "Probe up to twice the distant pose quota to replace unchanged samples, while keeping the same refit limit (0 = off, 1 = on)");
// End of Code Modification - BVH Auto Merge Cadence
// Code Modification - SVOGI Deformable Reflections: Opt into the per-frame skinning and geometry upload.
// Code Modification - RT Reflection Defaults: Keep per-frame skinning and geometry upload opt-in.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_DynamicGeometry, r_RT_Reflections_DynamicGeometry, 0, VF_NULL, "0 = leave animated skin attachments out of triangle reflections (default); 1 = include them");
// End of Code Modification - SVOGI Deformable Reflections
// Code Modification - BVH Reflection Geometry: Default to the full-detail mesh when building the reflection scene.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_ObjectsLod, r_RT_Reflections_ObjectsLod, 0, VF_NULL, "Mesh LOD the reflected triangle set is built from (0 = full detail, default)");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_MaxInstances, r_RT_Reflections_BVH_MaxInstances, 2048, VF_NULL, "Most mesh instances in the reflected triangle set");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_MaxTriangles, r_RT_Reflections_BVH_MaxTriangles, 1500000, VF_NULL, "Triangles kept on the GPU; above this the set shrinks to the meshes currently in range");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_BuildsPerFrame, r_RT_Reflections_BVH_BuildsPerFrame, 2, VF_NULL, "Mesh hierarchies started per frame; the rest wait and keep their voxel reflection meanwhile");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_UploadKBPerFrame, r_RT_Reflections_BVH_UploadKBPerFrame, 4096, VF_NULL, "Most mesh data (kilobytes) sent to the GPU per frame when meshes enter the reflected triangle set; the rest follows on later frames");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_MaterialTexRes, r_RT_Reflections_MaterialTexRes, 512, VF_NULL, "Edge in texels of one slice of the reflection material atlases (power of two)");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_MaterialSlices, r_RT_Reflections_MaterialSlices, 96, VF_NULL, "Diffuse textures each reflection material atlas holds (least recently used ones make room), at most 1023");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_Debug, r_RT_Reflections_Debug, 0, VF_NULL,
                   "Shows the triangle reflection on every surface instead of the final image\n"
                   "1 = hit mask, 2 = instance colours, 3 = hit distance, 4 = hit normal, 5 = hierarchy nodes visited, 6 = hit albedo, 7 = hit texture coordinates");
// Code Modification - SVOGI Triangle Reflections Terrain
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_Terrain, r_RT_Reflections_Terrain, 1, VF_NULL, "1 = terrain tiles around the camera are part of the reflected triangle set");
// Code Modification - RT Reflection Defaults: Use a coarser terrain grid to limit reflection geometry cost.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_TerrainStep, r_RT_Reflections_TerrainStep, 4.0f, VF_NULL, "Spacing in meters of the reflected terrain grid (0.25 to 8; default 4). Tiles are 32 cells a side.");
// End of Code Modification - SVOGI Triangle Reflections Terrain
// Code Modification - Reflection CVar Help: Describe ray misses separately from the screen trace overlay.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_VoxelFallback, r_RT_Reflections_VoxelFallback, 0.0f, VF_NULL,
                   // Code Modification - Ray Tracing Voxel Handoff: Independent reflections use the trace coverage fade.
                   "Independent Ray Tracing: 0 disables the voxel base (default). A positive value enables it where ray tracing coverage fades out.\n"
                   // Code Modification - Basic GI Voxel Fallback: Document the extra voxel work in Basic mode.
                   "Basic Diffuse GI requests voxel radiance for reflections while this is enabled.\n"
                   "Legacy composition: 0 shows the sky on triangle misses and 1 shows the voxel base.\n"
                   "e_svoTI_SSDepthTrace can contribute a valid screen hit independently of this blend.");
// Code Modification - BVH Mirror Bounces: Describe the path limit and the existing first-bounce strength control.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_HitSpecular, r_RT_Reflections_HitSpecular, 1.0f, VF_NULL,
                   "Maximum additional mirror bounces within a triangle reflection: 0 = off, 1 to 5 = bounce limit.\n"
                   "Values between 0 and 1 blend in the first additional bounce.");
// End of Code Modification - BVH Mirror Bounces
// Code Modification - RT Hit Environment: Expose the local probe and sky fallback independently of the bounce limit.
// Code Modification - RT Reflection Defaults: Supply indirect specular for eligible reflected hits by default.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_HitEnvironmentFallback, 1, VF_NULL,
                   "Fill untraced specular on eligible glossy, highly reflective hits using local probes and sky. 0 = off, 1 = enabled (default).\n"
                   "The fallback fills the uncovered portion of the lobe when a ray has partial coverage, is skipped, or reaches the bounce limit."); // Code Modification - BVH Hit Material Parity
// End of Code Modification - RT Hit Environment
// End of Code Modification - SVOGI Triangle Reflections CVars
#undef REGISTER_RT_REFLECTION_CVAR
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
