// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - GI CVar Aliases: Neutral e_GI_* names for the switches every GI system shares. Included at the end of
// SceneTreeCVars.inl. Each alias is a second console variable bound to the same storage as the original, so both names always show
// and set the same value. The original names stay primary: system.cfg, the CVar groups, saved levels and test scripts keep working,
// and the level only saves the original names (GI Mode Persistence ignores e_GI_*).
#ifdef CVAR_CPP
	// The current value is passed as the default, so registering the alias never resets a value that a cfg already applied.
	#define REGISTER_GI_ALIAS(_alias, _var, _flags, _comment) \
	  m_arrVars.Add(REGISTER_CVAR3(#_alias, _var, _var, _flags, "Alias of " #_var ".\n" _comment)) // Code Modification - Console Help Format: alias note on its own console line.

REGISTER_GI_ALIAS(e_GI_Active, e_svoTI_Active, VF_NULL, "Activates global illumination for the level.");
REGISTER_GI_ALIAS(e_GI_Apply, e_svoTI_Apply, VF_NULL, "1 applies global illumination when active\n"
                                                     "0 disables it temporarily for debugging.");
REGISTER_GI_ALIAS(e_GI_LightScale, e_ti_ProbeGI_LightScale, VF_NULL, "Bounce Intensity of Probe GI, Split Radiance Cascades and Surfel GI.");
REGISTER_GI_ALIAS(e_GI_RayDistance, e_ti_ProbeGI_RayDistance, VF_NULL, "Ray distance in meters of the triangle-scene GI.");
REGISTER_GI_ALIAS(e_GI_SkyScale, e_ti_ProbeGI_SkyScale, VF_NULL, "Sky radiance multiplier for GI ray misses.");
REGISTER_GI_ALIAS(e_GI_LiveSky, e_ti_ProbeGI_LiveSky, VF_NULL, "Use the dynamic sky cubemap for GI ray misses.");
REGISTER_GI_ALIAS(e_GI_EmissionScale, e_ti_ProbeGI_EmissionScale, VF_NULL, "Scale of material emittance seen by GI rays.");
REGISTER_GI_ALIAS(e_GI_EmissionMaps, e_ti_ProbeGI_EmissionMaps, VF_NULL, "Mask GI emission with each material emittance map.");
// Code Modification - Independent Screen AO: the e_GI_*AO aliases were removed with their targets; the AO is r_ssdo*.

	#undef REGISTER_GI_ALIAS
#endif
// End of Code Modification - GI CVar Aliases
