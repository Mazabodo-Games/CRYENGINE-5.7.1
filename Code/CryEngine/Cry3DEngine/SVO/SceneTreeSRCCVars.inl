// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Split Radiance Cascades CVars: Settings of Probe GI method 3 ("mode 4").
// Included at the end of SceneTreeCVars.inl, so the same macros declare the members and register the variables.
// None of these variables does any work unless the level's Integration Mode or r_GI selects Split Radiance Cascades (r_GI 5). Their registered defaults are
// the values the Environment Editor shows for that mode: the panel edits these console values directly.
REGISTER_CVAR_AUTO(int, e_ti_SRC_Cascades, 4, VF_NULL,
                   "Split Radiance Cascades: number of cascades, 2 to 5.\n"
                   "Each cascade doubles the probe spacing, doubles the direction\n"
                   "grid per axis and covers a 4x longer stretch of each ray.");
REGISTER_CVAR_AUTO(float, e_ti_SRC_ProbeSpacing, 0.25f, VF_NULL,
                   "Split Radiance Cascades: cascade 0 probe spacing in meters near\n"
                   "the camera (the distance LOD doubles it per octave of distance).");
REGISTER_CVAR_AUTO(int, e_ti_SRC_BaseDirections, 4, VF_NULL,
                   "Split Radiance Cascades: cascade 0 hemisphere grid is\n"
                   "N x N equal-area directions, 2 to 8.\n"
                   "4 = 16 directions, 64 at cascade 1.");
REGISTER_CVAR_AUTO(float, e_ti_SRC_IntervalScale, 1.0f, VF_NULL,
                   "Split Radiance Cascades: scales the ray interval owned by\n"
                   "each cascade (end of cascade n = 1.6 * spacing * 4^n * scale).");
REGISTER_CVAR_AUTO(float, e_ti_SRC_MaxDistance, 200.0f, VF_NULL,
                   "Split Radiance Cascades: ray length in meters.\n"
                   "Also limited to the confirmed BVH coverage.");
REGISTER_CVAR_AUTO(float, e_ti_SRC_LodDistance, 6.0f, VF_NULL,
                   "Split Radiance Cascades: distance in meters where the probe\n"
                   "spacing starts doubling per octave of distance.");
REGISTER_CVAR_AUTO(float, e_ti_SRC_LodBlend, 0.25f, VF_NULL,
                   "Split Radiance Cascades: fraction of each LOD band that\n"
                   "crossfades into the next LOD, 0.01 to 0.5.");
REGISTER_CVAR_AUTO(int, e_ti_SRC_MaxLod, 5, VF_NULL, "Split Radiance Cascades: highest distance LOD, 0 to 6.");
REGISTER_CVAR_AUTO(int, e_ti_SRC_InsertStride, 2, VF_NULL,
                   "Split Radiance Cascades: probe insertion samples one pixel\n"
                   "per N x N block of the half-resolution G-buffer, 1 to 4.");
REGISTER_CVAR_AUTO(int, e_ti_SRC_RayStride, 2, VF_NULL,
                   "Split Radiance Cascades: one ray per N x N block of the\n"
                   "half-resolution G-buffer per frame, 1 to 4.\n"
                   "2 (default) = one ray per 2 x 2 pixels, about 130k rays at 1080p.");
// Code Modification - Split Radiance Cascades Probe Budget Default: 16384 overflowed on dense foliage (woodland), so probes
// that lost storage lost their history and flashed black; 28672 is the lowest value that stopped it in the user's test.
// The user then chose 65536, the top of the debug menu range, as the default.
REGISTER_CVAR_AUTO(int, e_ti_SRC_ProbeBudget, 65536, VF_NULL,
// End of Code Modification - Split Radiance Cascades Probe Budget Default
                   "Split Radiance Cascades: cascade 0 probe capacity\n"
                   "(higher cascades scale from it).\n"
                   "Check e_ti_SRC_Stats 1 for overflow.");
REGISTER_CVAR_AUTO(float, e_ti_SRC_HistorySamples, 256.0f, VF_NULL,
                   "Split Radiance Cascades: maximum samples kept per direction bin.\n"
                   "Higher is calmer with a still camera,\n"
                   "lower reacts faster to lighting changes.\n"
                   "History is matched by world-space probe key, never reprojected.");
REGISTER_CVAR_AUTO(int, e_ti_SRC_RetainFrames, 60, VF_NULL,
                   "Split Radiance Cascades: frames a probe keeps its history after\n"
                   "no pixel inserts it (it left the view or fell between\n"
                   "insertion samples), 0 to 255.\n"
                   "60 (default) covers a pan away and back of about two seconds,\n"
                   "so the returning view keeps its converged light.\n"
                   "Retained probes never take capacity from visible ones.");
REGISTER_CVAR_AUTO(float, e_ti_SRC_HistoryResetSamples, 4.0f, VF_NULL,
                   "Split Radiance Cascades: history kept when a light is switched\n"
                   "or removed (a lighting discontinuity).");
REGISTER_CVAR_AUTO(float, e_ti_SRC_FireflyRatio, 0.0f, VF_NULL,
                   "Split Radiance Cascades: a new sample may exceed an established\n"
                   "bin's luminance by at most this factor.\n"
                   "0 (default) disables: the clamp darkened bins that see small\n"
                   "bright sources and made the image drift darker with a still camera.");
REGISTER_CVAR_AUTO(float, e_ti_SRC_RadianceClamp, 32.0f, VF_NULL, "Split Radiance Cascades: maximum radiance of one ray sample.");
REGISTER_CVAR_AUTO(float, e_ti_SRC_BounceGain, 0.95f, VF_NULL,
                   "Split Radiance Cascades: weight of the cached cascade 0\n"
                   "irradiance at ray hits (multiple bounces).\n"
                   "0 = one bounce.");
REGISTER_CVAR_AUTO(int, e_ti_SRC_BounceCacheSize, 131072, VF_NULL,
                   "Split Radiance Cascades: entries of the world-space bounce cache\n"
                   "(16 bytes each, rounded up to a power of two).\n"
                   "It keeps the irradiance of surfaces that left the view,\n"
                   "so multiple bounces do not change with the camera.\n"
                   "0 = one bounce only.");
REGISTER_CVAR_AUTO(int, e_ti_SRC_SkyMiss, 1, VF_NULL,
                   "Split Radiance Cascades: rays that leave the scene.\n"
                   "0 = black\n"
                   "1 = sky (default)\n"
                   "2 = sky only when the whole ray stayed inside\n"
                   "    the confirmed BVH coverage.");
REGISTER_CVAR_AUTO(float, e_ti_SRC_SkyScale, 1.0f, VF_NULL,
                   "Split Radiance Cascades: sky radiance scale for misses,\n"
                   "independent of e_ti_ProbeGI_SkyScale.");
REGISTER_CVAR_AUTO(float, e_ti_SRC_EmissionScale, -1.0f, VF_NULL,
                   "Split Radiance Cascades: emissive scale at hits.\n"
                   "Negative uses e_ti_ProbeGI_EmissionScale.");
REGISTER_CVAR_AUTO(float, e_ti_SRC_RayBias, 0.02f, VF_NULL, "Split Radiance Cascades: ray and shadow ray offset in meters.");
REGISTER_CVAR_AUTO(float, e_ti_SRC_PlaneFalloff, 4.0f, VF_NULL,
                   "Split Radiance Cascades: how fast a probe fades for receivers\n"
                   "at another height inside its cell (steps, ledges).");
REGISTER_CVAR_AUTO(int, e_ti_SRC_Debug, 0, VF_NULL,
                   "Split Radiance Cascades view:\n"
                   "0 = off\n"
                   "1 = irradiance without AO\n"
                   "2 = probe coverage\n"
                   "3 = distance LOD\n"
                   "4 = history (red new, green converged)\n"
                   "5 = normal class.");
REGISTER_CVAR_AUTO(int, e_ti_SRC_Stats, 0, VF_NULL,
                   "Split Radiance Cascades:\n"
                   "1 = logs probe counts, capacity overflow and rays every 60 frames.\n"
                   "2 = also adds one GPU profiler section per pass\n"
                   "    (SRC_INSERT, SRC_TRACE, ...) under TI_PROBE_GI in r_profiler.");
// Code Modification - Split Radiance Cascades Performance: one quality/cost level instead of many experimental toggles.
// Each level sets every internal parameter it needs; 0 compiles and runs exactly the original shaders.
// Code Modification - GI Performance Defaults: Start one level below the cheapest, a good cost/look balance at 4K.
REGISTER_CVAR_AUTO(int, e_ti_SRC_Performance, 3, VF_NULL,
                   "Split Radiance Cascades GPU cost level:\n"
                   "0 = original path, the reference look\n"
                   "1 = exact rewrites (probe insert with group sums,\n"
                   "    bounce cache misses skipped through a key bitmap),\n"
                   "    and converged direction bins receive a quarter of the rays,\n"
                   "    so the budget goes to bins still converging\n"
                   "    (new probes while walking or turning).\n"
                   "    Same look, still or moving; lighting changes settle more slowly.\n"
                   "2 = 1 + probes gathered for every other pixel per axis\n"
                   "    with an edge-aware upsample (full gather on edges).\n"
                   "3 = 2 with a lower ray budget: one ray per 3 x 3 pixels,\n"
                   "    converged bins one ray in eight.\n"
                   "    Slightly slower convergence of new areas (default).\n"
                   "4 = 3 on a coarser host grid at high resolutions\n" // Code Modification - Split Radiance Cascades Performance Level 4
                   "    (at most 540 lines, 1/4 per axis at 4K)\n"
                   "    and converged bins one ray in sixteen.\n"
                   "    Softer indirect detail and slower convergence; meant for 4K.");
// End of Code Modification - GI Performance Defaults
// End of Code Modification - Split Radiance Cascades Performance
// End of Code Modification - Split Radiance Cascades CVars
