// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Internal declarations shared by the CSvoRenderer translation units (D3D_SVO.cpp and the ray tracing, denoiser and
// water files that were split out of it). Not meant to be included outside the renderer's SVO code.

#pragma once

// Code Modification - Ray Tracing File Layout: These renderer-side CVars are defined and registered in D3D_SVO.cpp and
// read by the reflection and denoiser passes, which now live in other translation units.
// r_RT_Reflections_RRGuides: 1 = the reflections publish their hit distance guide to Ray Reconstruction (default).
extern int s_rtReflectionsRRGuides;
// r_RT_Reflections_ShaderPrewarm: 1 = reflection permutations are compiled ahead of use (default).
extern int s_rtReflectionsShaderPrewarm;
// End of Code Modification - Ray Tracing File Layout
