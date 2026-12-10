// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Ray traced reflection console variables (r_RT_Reflections_*).
// Code Modification - Ray Tracing File Layout: Split out of SVO/SceneTreeCVars.inl and included there at the point where
// this block used to be, so the same macros declare the members in cvars.h and register the variables in SceneTree.cpp
// in the original order.
// End of Code Modification - Ray Tracing File Layout

// Code Modification - SVOGI Triangle Reflections CVars: Integration mode 3 has its own controls. The e_svoTI_RT_* group
// above belongs to the per voxel triangle lists and changes the voxel brick layout, so it is not reused.
// Code Modification - RT Reflection Defaults: Use the same default traversal on DX11 and DX12 and bound the ray budget.
// Code Modification - RT Reflection Performance Preset Defaults: Start with the menu's Performance preset (hardware rays,
// half resolution, characters and vegetation in the reflection), measured at 31.8% FPS loss on woodland at 4K.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_Backend, r_RT_Reflections_Backend, 1, VF_NULL,
                   "Traversal backend when the effective reflection method is Ray Tracing.\n"
                   "0 = Software: the pixel shader traverses the hierarchy\n"
                   "    on Direct3D 11 and 12.\n"
                   "1 = Hardware (default): GPU ray queries (Direct3D 12 with ray tracing tier 1.1)\n"
                   "    falls back to 0 when unavailable");
// End of Code Modification - RT Reflection Performance Preset Defaults
// Code Modification - Preset Ray Tracing Quality: Align the renderer defaults with new environment presets.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_MaxDistRay, r_RT_Reflections_MaxRayDistance, 32.0f, VF_NULL,
                   "Maximum triangle-ray length in meters (default 32).\n"
                   "Rays that do not hit within this distance\n"
                   "use the configured miss handling.");
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_MaxDistCam, r_RT_Reflections_MaxCameraDistance, 32.0f, VF_NULL,
                   "Camera distance in meters at which ray-traced reflection coverage\n"
                   "fades to the active base (default 32).");
// End of Code Modification - Preset Ray Tracing Quality
// End of Code Modification - RT Reflection Defaults
// Code Modification - Reflection CVar Help: Explain eligibility separately from resolution, coverage, and filtering.
// Code Modification - RT Reflection Defaults: Retain rougher receivers at the default reduced trace resolution.
// Code Modification - RT Reflection Performance Defaults: Surfaces rougher than 0.4 keep the cheaper reflection, as is common
// for real time ray traced reflections; 0.40 restores the previous coverage.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_MinSmoothness, r_RT_Reflections_MinSmoothness, 0.60f, VF_NULL,
                   "Minimum receiver smoothness for ray-traced reflections\n"
                   "(default 0.60, previously 0.40).\n"
                   "Coverage fades in over the next 0.1.\n"
                   "r_RT_Reflections_RoughnessTraceReduction controls pixel coverage\n"
                   "among eligible receivers.");
// Code Modification - SVOGI Triangle Reflections Resolution: A fraction of the screen, as the other resolution controls read.
// Code Modification - RT Reflection Defaults: Trace at half resolution per axis to limit pixel cost.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_ResScale, r_RT_Reflections_ResolutionScale, 0.5f, VF_NULL,
                   "Internal reflection resolution per axis, from 0.25 to 1.\n"
                   "1 = native\n"
                   "0.5 (default) = half width and height (960 x 540 at 1080p).\n"
                   "Output is composited at full resolution.");
// Code Modification - BVH Reflection Denoiser: Select the sampling and reconstruction path with one control.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_ReflectionDenoiser, r_RT_Reflections_Denoiser, 2, VF_NULL,
                   // Code Modification - RT Reflections Denoiser Status: Describe what mode 1 changes, so 0 and 1 are not expected to differ on mirrors.
                   "0 = raw trace: no reconstruction, no history.\n"
                   "1 = stable: one fixed ray per pixel, skipped pixels reconstructed,\n"
                   "    rough receivers (roughness above ~0.14) blurred,\n"
                   "    and a temporal pass that steadies the fixed rays\n"
                   "    under camera jitter.\n"
                   "    Smooth receivers look like mode 0,\n"
                   "    because a fixed mirror ray has no noise to filter.\n"
                   "2 = progressive (default): the glossy rays change every frame\n"
                   "    and history accumulates them, so rough reflections converge.\n"
                   "Modes 1 and 2 reject history on motion and lighting changes.\n"
                   "The log line 'RT Reflections: denoiser requested'\n"
                   "shows the running mode.\n"
                   // End of Code Modification - RT Reflections Denoiser Status
                   // Code Modification - RT Reflections NRD Denoiser: Document the library-based modes next to the built-in ones.
                   "3 = NVIDIA NRD ReLAX (specular) on the trace, before upscaling;\n"
                   "    uses mode 2 when NRD.dll/NRI.dll are missing\n"
                   "    or the API is not D3D11/D3D12.");
                   // End of Code Modification - RT Reflections NRD Denoiser
// Code Modification - BVH Hit Materials: Enable the textured hit path independently of the denoiser.
// Code Modification - RT Reflections Vegetation Translucency: Leaves and grass lit from behind were dark in the reflection.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_VegetationTranslucency, 1, VF_NULL,
                   "Sun light through leaves and grass at ray traced reflection hits\n"
                   "(Transmittance Color and Multiplier of the Vegetation material;\n"
                   "needs r_RT_Reflections_HitMaterialMaps):\n"
                   "1 = on (default): one extra shadow ray per back-lit leaf hit\n"
                   "    without the ray query, none with it\n"
                   "0 = off (original)");
// End of Code Modification - RT Reflections Vegetation Translucency
// Code Modification - RT Reflections Blend Layer: Illum blend layer materials (moss, dirt over rock) showed only their base
// layer in ray traced reflections, so they did not match the raster image.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_BlendLayer, 1, VF_NULL,
                   "Second material layer (Illum Blend Layer)\n"
                   "at ray traced reflection hits:\n"
                   "diffuse, normal and gloss of layer 2,\n"
                   "mixed by the blend mask and vertex alpha\n"
                   "(up to 4 more atlas slices per material;\n"
                   "with r_RT_Reflections_HitMaterialMaps 0,\n"
                   "only the layer 2 colour, 2 slices).\n"
                   "Usage: r_RT_Reflections_BlendLayer [0/1]\n"
                   "0 = off (base layer only)\n"
                   "1 = on (default)");
// End of Code Modification - RT Reflections Blend Layer
// Code Modification - RT Reflections Vertex Colors: Illum %VERTCOLORS darkens the albedo by the painted vertex colour (occlusion on
// rocks), which the hits ignored, so reflected rocks came out up to three times lighter than on screen.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_VertexColors, 1, VF_NULL,
                   "Vertex colour at ray traced reflection hits\n"
                   "(Illum materials with Vertex Colors):\n"
                   "the albedo is multiplied by its grey level,\n"
                   "also with r_RT_Reflections_HitMaterialMaps 0.\n"
                   "Usage: r_RT_Reflections_VertexColors [0/1]\n"
                   "0 = off (original)\n"
                   "1 = on (default)");
// End of Code Modification - RT Reflections Vertex Colors
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_HitMaterialMaps, r_RT_Reflections_HitMaterialMaps, 1, VF_NULL,
                   "Evaluate normal, specular, smoothness and emittance maps\n"
                   "at ray-traced reflection hits");
// Code Modification - RT Reflections Average Material Maps: Without the maps a hit used the bare smoothness constant, which the
// raster pass always scales by the gloss map, so glossy-mapped materials (skin, cloth) turned to chrome in the reflection.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_AverageMaterialMaps, 1, VF_NULL,
                   "With r_RT_Reflections_HitMaterialMaps 0, scale each material's\n"
                   "smoothness and specular colour by the average of its\n"
                   "gloss and specular maps (16x16 copy, read once per texture):\n"
                   "1 = on (default), no GPU cost\n"
                   "0 = off (original constants)");
// End of Code Modification - RT Reflections Average Material Maps
// Code Modification - BVH Mirror Ray Density: Opt in to fewer traced pixels at native resolution.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_MirrorCheckerboard, r_RT_Reflections_MirrorCheckerboard, 0, VF_EXPERIMENTAL,
                   "Reduce traced pixels on smooth receivers\n"
                   "at r_RT_Reflections_ResolutionScale 1 with denoiser mode 1 or 2.\n"
                   "0 = full density on perfect mirrors (default)\n"
                   "1 = alternate checkerboard parity each frame\n"
                   "2 = checkerboard with directional reconstruction\n"
                   "3 = as 2, also below native resolution."); // Code Modification - RT Reflection Checkerboard Any Scale
// End of Code Modification - BVH Mirror Ray Density
// Code Modification - BVH Roughness Ray Density: Keep pixel coverage independent of reflection resolution and angular spread.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_RoughnessTraceReduction, r_RT_Reflections_RoughnessTraceReduction, 1.0f, VF_EXPERIMENTAL,
                   "How much roughness reduces the number of traced pixels\n"
                   "at the chosen r_RT_Reflections_ResolutionScale.\n"
                   "0 = disable roughness-based skipping\n"
                   "1 = original reduction (default)\n"
                   "Intermediate values keep more pixels.\n"
                   "The minimum smoothness, trace distance,\n"
                   "and optional mirror checkerboard still control eligibility.\n"
                   "Rough reflections keep their angular spread.");
// End of Code Modification - SVOGI Triangle Reflections Resolution
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_Samples, r_RT_Reflections_Samples, 1, VF_NULL,
                   "Maximum primary rays per traced pixel for the software backend,\n"
                   "from 1 to 4 (default 1).\n"
                   "Extra rays are weighted by roughness.\n"
                   "Hardware DXR traces one primary ray per eligible pixel.\n"
                   "Use r_RT_Reflections_ResolutionScale or the density controls\n"
                   "to change how many pixels trace.");
// End of Code Modification - Reflection CVar Help
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_SunShadowRay, r_RT_Reflections_SunShadowRay, 1, VF_NULL,
                   "1 = the sun light on a reflected surface\n"
                   "    is shadowed by a triangle ray (crisp)\n"
                   "0 = by a voxel cone only");
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_HitIndirect, r_RT_Reflections_HitIndirect, 1.0f, VF_NULL,
                   "Scale of the voxel GI gathered at a reflected surface\n"
                   "0 = direct light and emissive only (cheaper)");
// Code Modification - BVH Raster Diffuse: Preserve world-space sampling as an independent comparison mode.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_ReuseRasterDiffuse, 1, VF_NULL,
                   "Reuse current SVOGI diffuse irradiance at depth- and normal-matched\n"
                   "BVH hits in integration mode 1.\n"
                   "0 = world-space gather only\n"
                   "1 = enabled (default).");
// Code Modification - BVH Hit Diffuse Probes: Use captured irradiance where raster SVOGI cannot validate the hit.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_HitDiffuseProbes, 0, VF_NULL,
                   "Use diffuse environment-probe irradiance for reflected hits\n"
                   "without validated raster irradiance.\n"
                   "0 = voxel gather (default)\n"
                   "1 = use available probes before the voxel fallback.");
// Code Modification - BVH Hit Indirect Cost: Preserve the original diffuse gather as the quality reference.
// Code Modification - BVH Diffuse Irradiance: Preserve the existing quality values for saved configurations.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_HitIndirectCones, r_RT_Reflections_HitIndirectCones, 4, VF_NULL,
                   "Indirect diffuse sampling at reflected hits:\n"
                   "4 = broad world-space gather (default)\n"
                   "3 = legacy three-cone ring.");
// Code Modification - BVH Secondary Hit Indirect: Keep the primary gather at reference quality when only the secondary ray needs a cheaper option.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_HitSecondaryIndirectCones, r_RT_Reflections_HitSecondaryIndirectCones, 4, VF_NULL,
                   "Indirect diffuse sampling at secondary reflected hits:\n"
                   "4 = follow HitIndirectCones (default)\n"
                   "3 = use the legacy three-cone ring.");
// End of Code Modification - BVH Diffuse Irradiance
// Code Modification - BVH DXR Refit Batching: Compare bounded parallel scratch with the serialized refit path.
// Code Modification - BVH DXR Refit Batching Default: Batched refits produced identical images and cut BLAS refit time on woodland, so they are the default.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_DXRBatchRefits, r_RT_Reflections_BVH_DXRBatchRefits, 1, VF_EXPERIMENTAL,
                   "DXR only: batch up to four independent BLAS refits\n"
                   "0 = serialized (original path)\n"
                   "1 = batched with up to 4 MiB of scratch\n"
                   "Default: 1");
// End of Code Modification - BVH DXR Refit Batching Default
// End of Code Modification - BVH DXR Refit Batching
// Code Modification - BVH GPU Local Scene Buffers: Opt in to keeping the data every ray reads in video memory.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_GpuLocalBuffers, r_RT_Reflections_BVH_GpuLocalBuffers, 0, VF_EXPERIMENTAL,
                   "DX12 only: keep the ray tracing instance tree, instances and materials\n"
                   "in video memory instead of the CPU writable upload heap\n"
                   "(same data, copied when it changes).\n"
                   "0 = upload heap (default)\n"
                   "1 = video memory.");
// End of Code Modification - BVH GPU Local Scene Buffers
// Code Modification - BVH Wide Nodes: Opt in to the four-wide software hierarchy for reflection rays.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_WideNodes, r_RT_Reflections_BVH_WideNodes, 0, VF_EXPERIMENTAL,
                   "Software rays of the reflection passes walk four-wide nodes\n"
                   "with quantized child boxes (same hits, about half the node reads).\n"
                   "0 = binary hierarchy (default)\n"
                   "1 = four-wide copy, uploaded next to the binary one\n"
                   "    (up to twice the hierarchy memory on the GPU).\n"
                   "Changing it uploads the scene again.");
// End of Code Modification - BVH Wide Nodes
// Code Modification - BVH Split Trace: Opt in to a search-only software pass ahead of the lighting pass.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_SplitTrace, r_RT_Reflections_SplitTrace, 0, VF_EXPERIMENTAL,
                   "Software backend: search the hierarchy in its own pass\n"
                   "and light the hits in a second pass, as the hardware backend does.\n"
                   "The search then runs without the registers of the lighting code.\n"
                   "0 = one fused pass (default)\n"
                   "1 = split, two extra 32-bit float targets at the trace resolution.\n"
                   "Debug views and more than one sample per pixel keep the fused pass.");
// End of Code Modification - BVH Split Trace
// Code Modification - BVH Hit Indirect Cache: Reuse the indirect light of reflected hits across pixels and frames.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_HitIndirectCache, r_RT_Reflections_HitIndirectCache, 0, VF_EXPERIMENTAL,
                   "Keep the voxel indirect light found at reflected hits\n"
                   "in a world-space hash grid and reuse it\n"
                   "instead of tracing the three diffuse cones again.\n"
                   "0 = trace the cones at every hit (default)\n"
                   "1 = cache, 4 MiB on the GPU, allocated while on.\n"
                   "Hits that reuse the screen's diffuse lighting do not touch the cache.");
// Code Modification - BVH Hit Indirect Cache Cell Size: 6.25 cm cells keep the cached light within the noise of the traced
// result on curved mirrors (25 cm cells averaged the dark band at wall corners away) and still save most of the cone cost.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_HitIndirectCacheCellSize, r_RT_Reflections_HitIndirectCacheCellSize, 0.0625f, VF_EXPERIMENTAL,
                   "Edge of a cache cell in meters within 8 m of the camera\n"
                   "(default 0.0625).\n"
                   "The cells double each time the distance doubles beyond it.\n"
                   "Larger cells are reused more often and save more time,\n"
                   "but average the light over a wider area.");
// End of Code Modification - BVH Hit Indirect Cache Cell Size
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_HitIndirectCacheMaxAge, r_RT_Reflections_HitIndirectCacheMaxAge, 8, VF_EXPERIMENTAL,
                   "Frames a cached value is reused after its last update.\n"
                   "Older cells trace the cones again and blend the result in.");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_HitIndirectCacheDebug, r_RT_Reflections_HitIndirectCacheDebug, 0, VF_EXPERIMENTAL,
                   "1 = replace the cached indirect light by green\n"
                   "and the traced one by red in the reflections.");
// End of Code Modification - BVH Hit Indirect Cache
// Code Modification - BVH Hit Lighting Cache: Same hash grid, holding all the diffuse light of a reflected hit.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_HitLightingCache, r_RT_Reflections_HitLightingCache, 0, VF_EXPERIMENTAL,
                   "Keep all the diffuse light found at reflected hits\n"
                   "(sun with its shadow, local lights, indirect light)\n"
                   "in the world-space hash grid of r_RT_Reflections_HitIndirectCache\n"
                   "and reuse it: a reused hit only reads its material,\n"
                   "skipping the light loop, the sun shadow ray and the indirect gather.\n"
                   "0 = light every hit (default)\n"
                   "1 = cache, 4 MiB on the GPU while on\n"
                   "Highlights of local lights are left out of reused hits.\n"
                   "The sun highlight keeps the cached sun shadow.\n"
                   "Cells are keyed by position, normal and object, and about one hit\n"
                   "in sixteen is lit again to follow moving lights and objects.\n"
                   "Uses the CellSize, MaxAge and Debug settings of\n"
                   "r_RT_Reflections_HitIndirectCache, and replaces that cache while on.");
// End of Code Modification - BVH Hit Lighting Cache
// End of Code Modification - BVH Secondary Hit Indirect
// End of Code Modification - BVH Hit Indirect Cost
// Code Modification - RT Reflection Defaults: Keep dense foliage out of the default reflection geometry budget.
// Code Modification - RT Reflection Performance Preset Defaults: Vegetation reflects by default, as in the menu preset.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_Vegetation, r_RT_Reflections_Vegetation, 1, VF_NULL,
                   "1 = vegetation objects are part of the reflected triangle set (default)\n"
                   "0 = left out, cheaper with dense foliage");
// End of Code Modification - RT Reflection Performance Preset Defaults
// Code Modification - BVH Vegetation: Bound the per-instance refit work in dense outdoor scenes.
// Code Modification - BVH Foliage Physics Option: Leaf physics only runs on plants the camera draws, and following it in
// the reflection made them shake while they were on screen. Off, reflected plants only bend with the wind.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_FoliagePhysics, r_RT_Reflections_FoliagePhysics, 0, VF_NULL,
                   "1 = reflected plants follow the leaf physics of hits and collisions\n"
                   "0 = wind bending only (default)");
// End of Code Modification - BVH Foliage Physics Option
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_VegetationDeformTriangles, r_RT_Reflections_VegetationDeformTriangles, 12000, VF_NULL,
                   "Maximum vegetation triangles with wind bending\n"
                   "in reflections per frame.\n"
                   "0 = static vegetation");
// Code Modification - BVH Auto Merge Cadence: Tune pose scheduling within the shared deformation budget.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_AutoMergeNearInterval, r_RT_Reflections_AutoMergeNearInterval, 2, VF_NULL,
                   "Frames between pose updates for each of the 24 nearest\n"
                   "Auto Merge plants in BVH reflections (1-60).\n"
                   "1 = every frame\n"
                   "2 = default");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_AutoMergeFarUpdates, r_RT_Reflections_AutoMergeFarUpdates, 4, VF_NULL,
                   "Maximum distant Auto Merge plant pose updates requested\n"
                   "per frame in BVH reflections.\n"
                   "4 = default\n"
                   "0 = hold cached poses\n"
                   "Limited by r_RT_Reflections_VegetationDeformTriangles");
// Code Modification - BVH Auto Merge Cadence: Allow bounded retries for unchanged or unavailable poses.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_AutoMergeFarRetry, r_RT_Reflections_AutoMergeFarRetry, 0, VF_EXPERIMENTAL,
                   "Probe up to twice the distant pose quota to replace unchanged\n"
                   "samples, while keeping the same refit limit.\n"
                   "0 = off\n"
                   "1 = on");
// End of Code Modification - BVH Auto Merge Cadence
// Code Modification - SVOGI Deformable Reflections: Opt into the per-frame skinning and geometry upload.
// Code Modification - RT Reflection Defaults: Keep per-frame skinning and geometry upload opt-in.
// Code Modification - RT Reflection Performance Preset Defaults: Characters reflect by default, as in the menu preset.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_DynamicGeometry, r_RT_Reflections_DynamicGeometry, 1, VF_NULL,
                   "0 = leave animated skin attachments out of triangle\n"
                   "reflections\n"
                   "1 = include them (default)");
// End of Code Modification - RT Reflection Performance Preset Defaults
// End of Code Modification - SVOGI Deformable Reflections
// Code Modification - BVH Reflection Geometry: Default to the full-detail mesh when building the reflection scene.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_ObjectsLod, r_RT_Reflections_ObjectsLod, 0, VF_NULL,
                   "Mesh LOD the reflected triangle set is built from.\n"
                   "0 = full detail, default");
// Code Modification - BVH Character Lod: Characters are posed on the CPU and uploaded every frame, so their vertex count is
// the main per frame cost of characters in reflections; a coarser LOD keeps the silhouette in a reflection at a fraction of it.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_CharacterLod, r_RT_Reflections_CharacterLod, 1, VF_NULL,
                   "Lowest-detail limit for reflected character skins:\n"
                   "the LOD used is the larger of this and r_RT_Reflections_ObjectsLod,\n"
                   "clamped to the LODs the skin has.\n"
                   "0 = as before, same LOD as other objects");
// End of Code Modification - BVH Character Lod
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_MaxInstances, r_RT_Reflections_BVH_MaxInstances, 2048, VF_NULL, "Most mesh instances in the reflected triangle set");
// Code Modification - BVH Solid Geometry First: 0 keeps the distance-only order once the instance cap is reached. On by default.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_SolidFirst, r_RT_Reflections_BVH_SolidFirst, 1, VF_NULL,
                   "When the instance cap is reached, keep brushes first,\n"
                   "then trees, then grass, so plants cannot push solid objects\n"
                   "out of the reflection.\n"
                   "0 = nearest first regardless of type\n"
                   "1 = solid geometry first");
// End of Code Modification - BVH Solid Geometry First
// Code Modification - BVH Always Rendered Objects: 0 keeps the object tree only. On by default.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_AlwaysRendered, r_RT_Reflections_BVH_AlwaysRendered, 1, VF_NULL,
                   "Also reflects characters and objects flagged to be rendered always\n"
                   "(for example cinematic characters)");
// End of Code Modification - BVH Always Rendered Objects
// Code Modification - RT Player Body: The ray tracing scene took the main camera rule, so in first person the arms and weapon
// drawn in the nearest pass cast ray traced shadows and showed in reflections, while the full body that casts the raster
// shadow was left out. 0 keeps that rule for every ray.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_PlayerBody, 1, VF_NULL,
                   "Which meshes of characters and entities enter ray traced\n"
                   "reflections, sun shadows and ambient occlusion:\n"
                   "0 = main camera rule for every ray (original)\n"
                   "1 = (default) reflections follow the recursion flags,\n"
                   "    shadows and AO follow the shadow caster flags;\n"
                   "    meshes drawn in the nearest pass (first person\n"
                   "    arms and weapon) are left out of both\n"
                   "2 = as 1, and the local player is hidden in reflections\n"
                   "    (still casts ray traced shadows)");
// End of Code Modification - RT Player Body
// Code Modification - BVH Parallel Skinning: 0 keeps the single threaded pose. On by default.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_ParallelSkinning, r_RT_Reflections_BVH_ParallelSkinning, 1, VF_NULL,
                   "Poses reflected characters in ranges on the job workers\n"
                   "instead of the main thread alone (same result)");
// End of Code Modification - BVH Parallel Skinning
// Code Modification - BVH CPU Cost: Cheaper ways to do the same per frame work; 0 keeps the previous code. On by default.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_FastSort, r_RT_Reflections_BVH_FastSort, 1, VF_NULL,
                   "Reads each candidate box once when the instance cap is reached\n"
                   "and the candidates are sorted.\n"
                   "Same order as 0");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_FastHash, r_RT_Reflections_BVH_FastHash, 1, VF_NULL,
                   "Detects changes of the reflected instances eight bytes at a time\n"
                   "instead of one");
// Code Modification - BVH Pose Upload Ring: On by default; the per-mesh path stalled the render thread for 15-20 ms now and then.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_BatchPoseUploads, r_RT_Reflections_BVH_BatchPoseUploads, 1, VF_NULL,
                   "DX12 only: sends all meshes that changed pose in one staging write\n"
                   "per buffer instead of one write per mesh");
// Code Modification - BVH Sway Positions Only: Same bytes reach the GPU either way; 0 copies and re-sends them.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_SwayPositionsOnly, r_RT_Reflections_BVH_SwayPositionsOnly, 1, VF_NULL,
                   "Swaying vegetation shares the attributes of its bind mesh\n"
                   "and sends only the moved positions and nodes to the GPU.\n"
                   "Same result.\n"
                   "0 = original path: copies and uploads the attributes every sway update");
// End of Code Modification - BVH Sway Positions Only
// Code Modification - DXR TLAS Update: 0 rebuilds the top level every time, as before.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_DXRTlasUpdate, r_RT_Reflections_BVH_DXRTlasUpdate, 1, VF_NULL,
                   "DXR only: when only poses changed, updates the top level structure\n"
                   "in place instead of building it again\n"
                   "(rebuilt when the instance list changes and every 30 updates)");
// End of Code Modification - DXR TLAS Update
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_DXRLocalInstanceDescs, r_RT_Reflections_BVH_DXRLocalInstanceDescs, 1, VF_NULL,
                   "DXR only: fills each instance description in normal memory\n"
                   "and copies it to the upload buffer at once.\n"
                   "0 = writes field by field into the upload buffer, which reads it back");
// End of Code Modification - BVH CPU Cost
// Code Modification - RT Reflection Sun Backface Skip: A hit facing away from the sun is shadowed by its own surface, so
// the hardware trace answers it without a shadow ray. 0 keeps the ray for every hit.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_SunShadowBackfaceSkip, r_RT_Reflections_SunShadowBackfaceSkip, 1, VF_NULL,
                   "Hits facing away from the sun skip the sun shadow ray\n"
                   "(their own surface shadows them; alpha-tested surfaces keep it)\n"
                   "0 = shadow ray for every hit\n"
                   "1 = skip on back-facing hits (default)");
// End of Code Modification - RT Reflection Sun Backface Skip
// Code Modification - RT Reflection Distant Terrain Ceiling: A missed ray climbing above the highest terrain point cannot
// meet the distant heightfield any more, so its march ends there. 0 marches every step.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_DistantTerrainCeiling, r_RT_Reflections_DistantTerrainCeiling, 1, VF_NULL,
                   "Missed rays climbing above the highest terrain point\n"
                   "stop marching the distant terrain (same image)\n"
                   "0 = march every step\n"
                   "1 = stop above the terrain (default)");
// End of Code Modification - RT Reflection Distant Terrain Ceiling
// Code Modification - RT Reflection Fast Trace Structures: Read once when the ray tracing scene starts. Off by default:
// on woodland the trace-optimized vegetation refit cost 0.39 ms against 0.1 ms, more than the 0.02 ms the rays saved.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_FastTraceStructures, r_RT_Reflections_FastTraceStructures, 0, VF_NULL,
                   "Build moving meshes and the scene top level for trace speed\n"
                   "(same image; read when ray tracing starts)\n"
                   "0 = fast build (default)\n"
                   "1 = fast trace");
// End of Code Modification - RT Reflection Fast Trace Structures
// Code Modification - Denoiser CVar Names: Each denoiser's settings carry its name (r_RT_Reflections_Denoiser_NRD_* for denoiser 3,
// r_RT_Reflections_Denoiser_2_* for denoiser 2), so it is clear which one a setting changes.
// End of Code Modification - Denoiser CVar Names
// Code Modification - RT Reflection NRD Moving Hit History: The NRD history follows the mirror, not what it reflects, so a
// reflected character walking past a still mirror left a long trail. Small cost: one extra 8-bit target in mode 3 only.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_NrdMovingHitReset, r_RT_Reflections_Denoiser_NRD_CharacterShortHistory, 1, VF_NULL,
                   "NRD (denoiser 3): keeps a short history where the reflection\n"
                   "shows a character or another animated mesh\n"
                   "(short trail behind them; scenery unchanged)\n"
                   "0 = full history everywhere\n"
                   "1 = short history on animated meshes (default)");
// End of Code Modification - RT Reflection NRD Moving Hit History
// Code Modification - RT Reflection NRD Tuning: Denoiser 3 ran with fixed library defaults; these expose the main trade-offs.
// The defaults are those values, so the image and cost are unchanged until one is edited.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_NrdHistoryFrames, r_RT_Reflections_Denoiser_NRD_HistoryFrames, 30, VF_NULL,
                   "NRD (denoiser 3): frames of history blended over time (0-255)\n"
                   "more = smoother, longer trails when things move\n"
                   "less = sharper and faster to react, more noise\n"
                   "30 = default");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_NrdSpatialPasses, r_RT_Reflections_Denoiser_NRD_SpatialPasses, 5, VF_NULL,
                   "NRD (denoiser 3): spatial filter passes (2-8)\n"
                   "fewer = faster, less blur, more noise\n"
                   "more = slower, smoother\n"
                   "5 = default");
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_NrdBlurRadius, r_RT_Reflections_Denoiser_NRD_BlurRadius, 50.0f, VF_NULL,
                   "NRD (denoiser 3): pre-blur radius in pixels (0-100)\n"
                   "smaller = more detail, more noise\n"
                   "0 = off; keep above 0 while rough surfaces\n"
                   "    skip rays (r_RT_Reflections_RoughnessTraceReduction)\n"
                   "50 = default");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_NrdAntiFirefly, r_RT_Reflections_Denoiser_NRD_AntiFirefly, 1, VF_NULL,
                   "NRD (denoiser 3): remove isolated bright pixels\n"
                   "1 = on (default)\n"
                   "0 = off, slightly faster, sparkles can remain");
// End of Code Modification - RT Reflection NRD Tuning
// Code Modification - RT Reflection NRD Character Ghosting: A character moving in a still mirror left a trail: the pixels it
// just left show the scenery again, kept their full history and faded the character out over many frames. These tune the
// short history on animated meshes, drop the history where one was last frame, and expose the ReLAX anti-lag.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_NrdMovingHitHistory, r_RT_Reflections_Denoiser_NRD_CharacterHistory, 0.2f, VF_NULL,
                   "NRD (denoiser 3): history kept where the reflection shows\n"
                   "a character or another animated mesh (0-1)\n"
                   "lower = less ghosting, more grain on them\n"
                   "0.2 = about 6 of 30 frames (default)\n"
                   "Needs r_RT_Reflections_Denoiser_NRD_CharacterShortHistory 1.");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_NrdMovingHitTrail, r_RT_Reflections_Denoiser_NRD_CharacterTrail, 1, VF_NULL,
                   "NRD (denoiser 3): also drop the history where an animated\n"
                   "mesh was in the reflection the frame before\n"
                   "(removes the trail it leaves behind)\n"
                   "0 = off (original)\n"
                   "1 = on (default)\n"
                   "Needs r_RT_Reflections_Denoiser_NRD_CharacterShortHistory 1.");
// Code Modification - RT Reflection NRD Character Still History: History on a character that did not change since the last
// frame; used with the trail option on. 1 = full history (no shimmer on a still character), lower = faster but noisier.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_NrdCharacterStillHistory, r_RT_Reflections_Denoiser_NRD_CharacterStillHistory, 0.8f, VF_NULL,
                   "NRD (denoiser 3): history kept on a character\n"
                   "that did not move since the last frame (0-1)\n"
                   "higher = calmer silhouette when still\n"
                   "0.8 = default\n"
                   "Needs r_RT_Reflections_Denoiser_NRD_CharacterTrail 1.");
// End of Code Modification - RT Reflection NRD Character Still History
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_NrdFastHistoryFrames, r_RT_Reflections_Denoiser_NRD_FastHistoryFrames, 6, VF_NULL,
                   "NRD (denoiser 3): frames of the fast history that clamps\n"
                   "the main one (0-255)\n"
                   "lower = reacts faster to change, less ghosting\n"
                   "6 = default");
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_NrdAntilagReset, r_RT_Reflections_Denoiser_NRD_AntilagReset, 0.5f, VF_NULL,
                   "NRD (denoiser 3): how much history is dropped where\n"
                   "the image changed (0-1)\n"
                   "higher = less ghosting, more noise after a change\n"
                   "0.5 = default");
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_NrdAntilagSigma, r_RT_Reflections_Denoiser_NRD_AntilagThreshold, 4.5f, VF_NULL,
                   "NRD (denoiser 3): change needed before history is dropped\n"
                   "(above 0)\n"
                   "lower = drops history sooner, less ghosting\n"
                   "4.5 = default");
// End of Code Modification - RT Reflection NRD Character Ghosting
// Code Modification - BVH Empty Pixel Skips: The filter passes give the same result where nothing was traced; 0 runs them in full. On by default.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_SkipEmptyBlur, r_RT_Reflections_SkipEmptyBlur, 1, VF_NULL,
                   "Rough blur skips pixels whose whole footprint holds no reflection\n"
                   "(same image)");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_SkipEmptyCompose, r_RT_Reflections_SkipEmptyCompose, 1, VF_NULL,
                   "Reflections below full resolution: compose skips pixels\n"
                   "whose four trace samples hold no reflection (same image)");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_SkipEmptyTemporal, r_RT_Reflections_SkipEmptyTemporal, 1, VF_NULL, "Temporal pass returns early on pixels that traced no ray (same image)");
// End of Code Modification - BVH Empty Pixel Skips
// Code Modification - RT Reflections Mirror History: Perfect mirrors (roughness 0) kept no history, so at half trace
// resolution their reflections stair-stepped and shimmered next to the smooth glossy ones.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_MirrorHistory, r_RT_Reflections_Denoiser_2_MirrorHistory, 0, VF_NULL,
                   "Denoiser 2: history on mirrors\n"
                   "and near mirrors\n"
                   "0 = original (default; no history on perfect mirrors,\n"
                   "    about 2 frames on near mirrors)\n"
                   "1 = about 3 frames on perfect mirrors, full history\n"
                   "    from roughness 0.04 (smears in motion)");
// End of Code Modification - RT Reflections Mirror History
// Code Modification - RT Reflections Motion Denoise: Smooth receivers keep only a few history frames in motion and turned noisy.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_MotionDenoise, r_RT_Reflections_Denoiser_2_MotionDenoise, 0, VF_NULL,
                   "Denoiser 2: spatial filter on smooth\n"
                   "reflections while the camera moves\n"
                   "(a still camera is unchanged)\n"
                   "0 = off (original, default)\n"
                   "1 = on");
// End of Code Modification - RT Reflections Motion Denoise
// Code Modification - RT Reflection Glossy Blur: Rough receivers sampled a wide lobe with one ray per pixel, which left noise
// for the denoisers to average (ghosting, trails). With this on every receiver traces the lobe of a polished surface and the
// result is blurred by its real roughness afterwards, as screen space reflections do. Off keeps the original sampling.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_GlossyBlur, r_RT_Reflections_GlossyBlur, 1, VF_NULL, /* Code Modification - Denoiser 2 Low Ghosting Defaults: chosen by the user in game; the original values are in the help */ 
                   "Rough reflections: trace them as polished and\n"
                   "blur them by roughness afterwards (no noise,\n"
                   "no history needed; blur is not distance aware)\n"
                   "0 = off (original sampling)\n"
                   "1 = on (default)");
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_GlossyBlurSmoothness, r_RT_Reflections_GlossyBlur_Smoothness, 0.94f, VF_NULL, /* Code Modification - RT Reflection Glossy Blur Default: 0.94 keeps the denoiser 2 history short (no trails), chosen by the user in game */
                   "Smoothness of the traced look when\n"
                   "r_RT_Reflections_GlossyBlur is 1 (0.5-1)\n"
                   "rougher receivers trace like this and get blurred\n"
                   "Not used by denoiser 3 (NRD)\n"
                   "0.7 = about 180 in the Material Editor\n"
                   "0.94 = about 240, almost all blur (default)");
// End of Code Modification - RT Reflection Glossy Blur
// Code Modification - Progressive Denoiser Settings: The history lengths of denoiser 2 were fixed in the shader. The defaults
// are those values, so the image is unchanged until one is edited.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_ProgressiveStillFrames, r_RT_Reflections_Denoiser_2_StillFrames, 8.0f, VF_NULL, /* Code Modification - Denoiser 2 Low Ghosting Defaults: chosen by the user in game; the original values are in the help */ 
                   "Denoiser 2: frames blended on rough\n"
                   "reflections with a still camera (2-64)\n"
                   "less = sharper, faster to react, more noise\n"
                   "8 = default, 32 = original");
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_ProgressiveMovingFrames, r_RT_Reflections_Denoiser_2_MovingFrames, 2.0f, VF_NULL, /* Code Modification - Denoiser 2 Low Ghosting Defaults: chosen by the user in game; the original values are in the help */ 
                   "Denoiser 2: frames blended on rough\n"
                   "reflections while the camera moves (2-32)\n"
                   "less = less ghosting, more noise\n"
                   "2 = default, 3 = original");
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_ProgressiveMirrorBlend, r_RT_Reflections_Denoiser_2_MirrorBlend, 0.5f, VF_NULL, /* Code Modification - Denoiser 2 Low Ghosting Defaults: chosen by the user in game; the original values are in the help */ 
                   "Denoiser 2: history weight on polished\n"
                   "reflections (0-0.95)\n"
                   "less = less ghosting, more shimmer\n"
                   "0.5 = default, 0.875 = original");
// End of Code Modification - Progressive Denoiser Settings
// Code Modification - RT Reflections Screen First: The lightweight hit pass marches the screen depth before shading the
// triangle; a pixel the screen covers fully gets the same color without the material and light work. 0 shades first.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_ScreenFirst, r_RT_Reflections_ScreenFirst, 1, VF_NULL,
                   "Lightweight hit lighting: march the screen depth first\n"
                   "and skip the triangle shading where the screen\n"
                   "fully covers the pixel (same image)\n"
                   "0 = original path (every pixel shaded)\n"
                   "1 = screen first (default)");
// End of Code Modification - RT Reflections Screen First
// Code Modification - RT Reflections Hit Reuse Rays: The ray generation already decided which pixels trace and which are
// holes; the hit pass reads that decision instead of decoding the depth, G-buffer and water planes again for them.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_HitReuseRays, r_RT_Reflections_HitReuseRays, 1, VF_NULL,
                   "Hit lighting reads the ray generation output:\n"
                   "pixels without a ray and hole pixels skip the\n"
                   "G-buffer and water setup (same image)\n"
                   "0 = original path (every pixel set up again)\n"
                   "1 = reuse the ray generation decision (default)");
// End of Code Modification - RT Reflections Hit Reuse Rays
// Code Modification - RT Reflections Sky Cube Skip Unchanged: The reflected sky cube is a pure function of the sky and
// cloud constants, its input textures and its size. When all of them match the last written cube, writing it again
// gives the same texels, so the dispatch is skipped and the cube keeps its content.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_SkyCubeSkipUnchanged, r_RT_Reflections_SkyCubeSkipUnchanged, 1, VF_NULL,
                   "Reflected sky cube: skip the update when the sky,\n"
                   "clouds, camera height, textures and settings are\n"
                   "the same as the last update (same image)\n"
                   "0 = original path (update every interval)\n"
                   "1 = skip unchanged updates (default)");
// End of Code Modification - RT Reflections Sky Cube Skip Unchanged
// Code Modification - RT Reflections Sky Cube Sliced: The reflected sky cube (all six faces, clouds marched per texel) was
// written whole every frame. The sky and clouds move slowly, so writing two faces per frame refreshes the whole cube every
// third frame at a third of the cost. A new or re-enabled cube is still written whole.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_SkyCubeSliced, r_RT_Reflections_SkyCubeSliced, 1, VF_NULL,
                   "Reflected sky cube: write two of the six faces per\n"
                   "frame (whole cube every third frame)\n"
                   "0 = original path (all faces every update)\n"
                   "1 = two faces per frame (default)");
// End of Code Modification - RT Reflections Sky Cube Sliced
// Code Modification - RT Reflections Vegetation Radius: Alpha tested foliage is the costliest geometry for the reflection rays;
// far trees are small in a reflection, so a shorter radius for them saves ray time.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_VegetationRadius, r_RT_Reflections_VegetationRadius, 0.0f, VF_NULL,
                   "Distance from the camera in meters up to which\n"
                   "vegetation is in the ray traced reflections\n"
                   "0 = same as all other objects (original, default)");
// End of Code Modification - RT Reflections Vegetation Radius
// Code Modification - BVH Chained Pose Jobs: Each posed character mesh starts its triangle and hierarchy jobs as soon as its
// own skinning jobs are done, instead of the main thread starting them for all meshes after the render jobs.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_ChainedPoseJobs, r_RT_Reflections_BVH_ChainedPoseJobs, 1, VF_NULL,
                   "Reflected characters: each mesh runs its pose\n"
                   "phases on job threads one after the other, so the\n"
                   "main thread waits less at the end of the update\n"
                   "0 = original path (phases started by the main thread)\n"
                   "1 = chained phases (default)");
// End of Code Modification - BVH Chained Pose Jobs
// Code Modification - RT Reflections Fog Adaptive Steps: The fog of a reflected ray took eight steps through the camera fog
// volume whatever its length. Short rays cross almost the same medium over every step, so they take fewer.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_FogAdaptiveSteps, r_RT_Reflections_FogAdaptiveSteps, 1, VF_NULL,
                   "Fog of reflected rays: steps follow the ray length\n"
                   "(one per 1.5 m, eight from 12 m and for the sky)\n"
                   "0 = original path (always eight steps)\n"
                   "1 = steps follow the length (default)");
// End of Code Modification - RT Reflections Fog Adaptive Steps
// Code Modification - RT Reflections Compose In Shading: The full resolution compose pass writes a screen sized RGBA16F
// target that only tiled shading reads when GI is off. Tiled shading can do the same four tap upsample from the trace
// resolution result itself. Off by default: the result is the same up to rounding, not bit for bit.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_ComposeInShading, r_RT_Reflections_ComposeInShading, 0, VF_NULL,
                   "Reflections below full resolution with GI off:\n"
                   "tiled shading upsamples the reflection itself and\n"
                   "the full resolution compose pass is skipped.\n"
                   "The compose still runs when forward, transparent\n"
                   "or water objects are on screen.\n"
                   "0 = original path (compose pass, default)\n"
                   "1 = upsample inside tiled shading");
// End of Code Modification - RT Reflections Compose In Shading
// Code Modification - RT Reflections Receiver Key: The reconstruction and compose taps sit on trace pixel centres and each
// read the full resolution depth and two G-buffer targets at scattered addresses. The ray generation copies those three
// values once per trace pixel into a small key; the taps read the copy, which holds the same bits.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_ReceiverKey, r_RT_Reflections_ReceiverKey, 1, VF_NULL,
                   "Ray generation stores the depth, normal and\n"
                   "smoothness under each trace pixel; reconstruction\n"
                   "and compose taps read that copy instead of the\n"
                   "full resolution targets (same image)\n"
                   "0 = original path (full resolution reads)\n"
                   "1 = read the stored copy (default)");
// End of Code Modification - RT Reflections Receiver Key
// Code Modification - RT Reflections Lightweight Path: One switch for the cheaper filter and hit lighting chain, so the
// original chain stays available for comparison.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_Lightweight, r_RT_Reflections_Lightweight, 1, VF_NULL,
                   "1 = lightweight reflection chain (default):\n"
                   "short reconstruction kernel, short rough blur\n"
                   "and cheaper lighting at the hit.\n"
                   "0 = original chain (wide reconstruction, full blur,\n"
                   "full hit lighting).");
// End of Code Modification - RT Reflections Lightweight Path
// Code Modification - RT Reflections Lightweight Roughness Cut: The lightweight chain traces receivers up to roughness 0.4
// only, like common real time ray traced reflections; rougher receivers keep the probe reflection. Raising the effective
// limit here leaves r_RT_Reflections_MinSmoothness untouched for the original chain.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_LightweightMinSmoothness, r_RT_Reflections_LightweightMinSmoothness, 0.60f, VF_NULL,
                   "Lower bound of r_RT_Reflections_MinSmoothness\n"
                   "while r_RT_Reflections_Lightweight is 1 (default 0.60).\n"
                   "0 = use r_RT_Reflections_MinSmoothness as set.");
// End of Code Modification - RT Reflections Lightweight Roughness Cut
// Code Modification - BVH Gather Cache: Rebuilding the list of static instances (brushes, plants) every frame was the largest
// main thread cost of the reflections. Characters are still gathered every frame.
// Code Modification - BVH Vegetation Sway Refresh: The wind poses no longer wait for a full gather (they follow every third
// frame), and entity meshes are gathered every frame, so the full gather can be rarer. Previously 3.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_GatherInterval, r_RT_Reflections_BVH_GatherInterval, 12, VF_NULL,
   "Frames between full gathers of the static BVH instances\n"
   "(brushes, vegetation).\n"
   "Characters and entity meshes are gathered every frame,\n"
   "and plant wind poses are refreshed every third frame in between.\n"
   "1 = gather everything every frame (original).\n"
   "A camera jump of more than 5 m forces a full gather.");
// End of Code Modification - BVH Gather Cache
// Code Modification - BVH Deferred Finish
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_DeferredFinish, r_RT_Reflections_BVH_DeferredFinish, 1, VF_NULL,
   "1 = the main thread finishes the reflection scene\n"
   "(character skinning, instances) after it submitted the frame's\n"
   "render jobs, so the skinning overlaps that work.\n"
   "0 = finish right after the gather (original).");
// End of Code Modification - BVH Deferred Finish
// Code Modification - BVH Budget Priority: A small test level already needs three million triangles; a mesh past the
// budget is missing from every reflection. Raising it costs video memory only for what the level actually holds.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_MaxTriangles, r_RT_Reflections_BVH_MaxTriangles, 4000000, VF_NULL,
                   "Triangles kept on the GPU.\n"
                   "Above this the set shrinks to the meshes currently in range");
// End of Code Modification - BVH Budget Priority
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_BuildsPerFrame, r_RT_Reflections_BVH_BuildsPerFrame, 2, VF_NULL,
                   "Mesh hierarchies started per frame.\n"
                   "The rest wait and keep their voxel reflection meanwhile");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_UploadKBPerFrame, r_RT_Reflections_BVH_UploadKBPerFrame, 4096, VF_NULL,
                   "Most mesh data (kilobytes) sent to the GPU per frame\n"
                   "when meshes enter the reflected triangle set.\n"
                   "The rest follows on later frames");
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_MaterialTexRes, r_RT_Reflections_MaterialTexRes, 512, VF_NULL,
                   "Edge in texels of one slice of the reflection material atlases\n"
                   "(power of two)");
// Code Modification - RT Reflection Material Atlas Size: 96 slices ran out with vegetation in reflections, so alpha-tested
// leaves took the slices and terrain and rock normal/detail maps fell back to flat shading; 192 showed no FPS change.
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_MaterialSlices, r_RT_Reflections_MaterialSlices, 192, VF_NULL,
                   "Diffuse textures each reflection material atlas holds\n"
                   "(least recently used ones make room), at most 1023");
// End of Code Modification - RT Reflection Material Atlas Size
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_Debug, r_RT_Reflections_Debug, 0, VF_NULL,
                   "Shows the triangle reflection on every surface\n"
                   "instead of the final image\n"
                   "1 = hit mask\n"
                   "2 = instance colours\n"
                   "3 = hit distance\n"
                   "4 = hit normal\n"
                   "5 = hierarchy nodes visited\n"
                   "6 = hit albedo\n"
                   "7 = hit texture coordinates");
// Code Modification - SVOGI Triangle Reflections Terrain
REGISTER_RT_REFLECTION_CVAR(int, e_svoTI_BVH_Terrain, r_RT_Reflections_Terrain, 1, VF_NULL,
                   "1 = terrain tiles around the camera are part of\n"
                   "the reflected triangle set");
// Code Modification - RT Reflection Defaults: Use a coarser terrain grid to limit reflection geometry cost.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_TerrainStep, r_RT_Reflections_TerrainStep, 4.0f, VF_NULL,
                   "Spacing in meters of the reflected terrain grid\n"
                   "(0.25 to 8; default 4).\n"
                   "Tiles are 32 cells a side.");
// End of Code Modification - SVOGI Triangle Reflections Terrain
// Code Modification - Reflection CVar Help: Describe ray misses separately from the screen trace overlay.
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_VoxelFallback, r_RT_Reflections_VoxelFallback, 0.0f, VF_NULL,
                   // Code Modification - Ray Tracing Voxel Handoff: Independent reflections use the trace coverage fade.
                   "Independent Ray Tracing: 0 disables the voxel base (default).\n"
                   "A positive value enables it where ray tracing coverage fades out.\n"
                   // Code Modification - Basic GI Voxel Fallback: Document the extra voxel work in Basic mode.
                   "Basic Diffuse GI requests voxel radiance for reflections\n"
                   "while this is enabled.\n"
                   "Legacy composition:\n"
                   "0 = shows the sky on triangle misses\n"
                   "1 = shows the voxel base\n"
                   "e_svoTI_SSDepthTrace can contribute a valid screen hit\n"
                   "independently of this blend.");
// Code Modification - BVH Mirror Bounces: Describe the path limit and the existing first-bounce strength control.
// Code Modification - RT Reflection One Bounce Default: One bounce keeps the lightweight hit shading; an extra mirror
// bounce forces the full shader and cost about 5 ms at 4K on woodland (85 instead of 162 FPS).
REGISTER_RT_REFLECTION_CVAR(float, e_svoTI_BVH_HitSpecular, r_RT_Reflections_HitSpecular, 0.0f, VF_NULL,
// End of Code Modification - RT Reflection One Bounce Default
                   // Code Modification - BVH Mirror Bounce Limit: The shader clamp was raised from 5 to 12.
                   "Maximum additional mirror bounces within a triangle reflection:\n"
                   "0 = off (default)\n"
                   "1 to 12 = bounce limit\n"
                   // End of Code Modification - BVH Mirror Bounce Limit
                   "Values between 0 and 1 blend in the first additional bounce.");
// End of Code Modification - BVH Mirror Bounces
// Code Modification - RT Reflections Screen Depth Over Hits: The screen depth trace covered only misses (sky, clouds).
REGISTER_CVAR_AUTO(int, r_RT_Reflections_ScreenDepthOverHits, 1, VF_NULL,
                   "With e_svoTI_SSDepthTrace on, the screen trace also covers\n"
                   "ray traced hits (objects missing from the RT scene):\n"
                   "1 = on, up to 100 extra screen steps per hit not seen on screen (default)\n"
                   "0 = misses only (original)");
// End of Code Modification - RT Reflections Screen Depth Over Hits
// Code Modification - RT Reflections Voxel Readiness: After a probe GI mode the voxel tree streams again, and the reflection gain
// waited for it, so every hit, miss and sky sample of the ray traced reflection was black until the tree was ready.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_VoxelReadyIndependent, 1, VF_NULL,
                   "Ray traced reflections while the SVOGI voxel tree streams\n"
                   "(after switching from Probe, Surfel or SRC GI):\n"
                   "1 = keep the reflection, lit like GI off until the tree is ready (default)\n"
                   "0 = black until the tree is ready (original)");
// End of Code Modification - RT Reflections Voxel Readiness
// Code Modification - RT Hit Environment: Expose the local probe and sky fallback independently of the bounce limit.
// Code Modification - RT Reflection Defaults: Supply indirect specular for eligible reflected hits by default.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_HitEnvironmentFallback, 1, VF_NULL,
                   "Fill untraced specular on eligible glossy, highly reflective hits\n"
                   "using local probes and sky.\n"
                   "0 = off\n"
                   "1 = enabled (default)\n"
                   "The fallback fills the uncovered portion of the lobe when a ray\n"
                   "has partial coverage, is skipped, or reaches the bounce limit."); // Code Modification - BVH Hit Material Parity
// End of Code Modification - RT Hit Environment
// Code Modification - RT Reflections Hit Texture Full Res: The texture level of a reflected hit follows the angle of one trace pixel; with
// r_RT_Reflections_ResolutionScale below 1 the reflected normal, gloss and colour maps come blurrier than on screen.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_HitTextureFullRes, 0, VF_NULL,
                   "Texture detail of reflected hits.\n"
                   "0 = mip of the trace pixel (default)\n"
                   "1 = mip of a screen pixel: sharper normal,\n"
                   "gloss and colour maps when\n"
                   "r_RT_Reflections_ResolutionScale is below 1.\n"
                   "Costs some texture bandwidth.");
// End of Code Modification - RT Reflections Hit Texture Full Res
// Code Modification - RT Reflection Probe Permutation Fallback: Keep triangle reflections visible when a Probe GI permutation cannot execute.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_ProbeFallback, 1, VF_NULL,
                   "With Probe GI, retry a reflection pass whose Probe permutation\n"
                   "fails to execute.\n"
                   "0 = off (no retry)\n"
                   "1 = retry without the Probe field lookup,\n"
                   "then without the triangle-only lighting (default).\n"
                   "Costs nothing while the Probe permutation runs.\n"
                   "The first working combination is logged once.");
// End of Code Modification - RT Reflection Probe Permutation Fallback
// Code Modification - RT Reflections Hit Probe Fallback: GI modes whose hit has no indirect field bound light it from the environment probes.
REGISTER_CVAR_AUTO(int, r_RT_Reflections_HitProbeFallback, 0, VF_NULL,
                   "r_GI 3-5: light the shadowed side of a reflected hit from the diffuse\n"
                   "environment probes when no GI field is bound for the hit\n"
                   "(Probe field not ready or dropped, Surfel/SRC field off).\n"
                   "Without it the hit gets sun and sky only.\n"
                   "0 = original path (default)\n"
                   "1 = probe ambient at those hits\n"
                   "State changes are logged at most once per second.");
// End of Code Modification - RT Reflections Hit Probe Fallback
// Code Modification - BVH Mirror Path Falloff: Optional path-traced look for mirror bounces; zero keeps the original path.
REGISTER_CVAR_AUTO(float, r_RT_Reflections_BounceEnergy, 1.0f, VF_NULL,
                   "Extra energy factor per mirror bounce, on top of the material's\n"
                   "Fresnel reflectance, 0 to 1.\n"
                   "1 = reflectance only (default).\n"
                   "A real mirror keeps its reflectance of the light on each bounce,\n"
                   "so n bounces carry reflectance^n.\n"
                   "0.85 leaves about 14% after 12 bounces.");
REGISTER_CVAR_AUTO(int, r_RT_Reflections_BounceTermination, 0, VF_NULL,
                   "End of a mirror path at the r_RT_Reflections_HitSpecular limit.\n"
                   "0 = the last hit reads local probes and sky (default)\n"
                   "1 = its mirror share ends the path like a path tracer,\n"
                   "so deep reflections fade out.");
REGISTER_CVAR_AUTO(float, r_RT_Reflections_BounceBlur, 0.0f, VF_NULL,
                   "Roughness added per meter of reflected path to the probe and sky\n"
                   "fill of mirror bounces, 0 to 0.25.\n"
                   "0 = off (default).\n"
                   "Models a lobe that spreads with distance.\n"
                   "Traced geometry stays sharp.");
REGISTER_CVAR_AUTO(float, r_RT_Reflections_BounceBlurMax, 0.5f, VF_NULL,
                   "Maximum roughness r_RT_Reflections_BounceBlur can add, 0 to 1.");
REGISTER_CVAR_AUTO(float, r_RT_Reflections_BounceDistanceFalloff, 0.0f, VF_NULL,
                   "Artistic darkening of mirror bounces by exp(-segment length / value)\n"
                   "in meters.\n"
                   "0 = off (default).\n"
                   "Physically, mirror paths darken per bounce through reflectance,\n"
                   "not with distance, except through fog.");
// End of Code Modification - BVH Mirror Path Falloff
// End of Code Modification - SVOGI Triangle Reflections CVars
#undef REGISTER_RT_REFLECTION_CVAR
