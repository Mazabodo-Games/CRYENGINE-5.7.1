# CRYENGINE 5.7.1 Custom

**This is an independent, non-commercial project for the CRYENGINE community.** I share fixes, tools, and rendering features here so you can pick the ones you like and use them in your own CRYENGINE 5.7.1 build.

This build starts with stock CRYENGINE 5.7.1. I've added rendering features, Sandbox tools, and fixes for issues I ran into while working on my projects. Browse the [commit history](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commits/main/) for the full list of changes, or jump to the [feature overview](#what-changed-in-this-version).

## What's Next

I plan to refine the existing fixes, improve rendering performance, and add new features. One area I'd like to explore is making face shadows follow an animated character's head without relying on specific bone names.

I'd love to hear how this build runs in your projects. [Share your test results or suggest a feature](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/issues/new). What worked, what broke, and what would you like to see next?

### Before you benchmark

Load the level, apply your preset, then check the active settings in the console. Change one feature at a time and keep the camera and resolution fixed. Use the values below to check which features are running before you enable anything else.

- **Diffuse GI** - Use `r_GI` for session overrides. `-1` follows the level, `0` turns diffuse GI off, `1` selects Basic SVOGI, `2` Advanced SVOGI, `3` Probe GI, `4` Surfel GI, and `5` Split Radiance Cascades. Older `e_svoTI_IntegrationMode` values use different numbering. For example, Basic SVOGI was mode `0` and is now `r_GI=1`.
- **Reflections** - `r_GI=0` can leave ray-traced reflections running. For a baseline without BVH reflections, SSR, or SVOGI depth tracing, use `r_GI_Reflections=1` (environment probes), `r_SSReflections=0` and `e_svoTI_SSDepthTrace=0`. `r_GI_Reflections=0` also selects Default.
- **Sun shadows** - `r_ShadowsSunMode` selects the original filter (`0`), PCSS soft shadows (`1`), or near-camera ray tracing (`2`, DX12). Check `r_ShadowsSunModeActiveState` for what actually ran. States `3` and `4` show soft shadows while ray tracing is preparing or unavailable.

For performance reports, include your GPU, DX11 or DX12, resolution, and frame times if available. Alongside `sys_spec` or `sys_spec_full`, list the relevant CVar names and values for each run, including overrides and the equivalent settings in any build you're comparing against. If a setting follows the level, include the selected Environment Editor mode.

## Windows Build Quick Start

The recommended way to build on Windows is to run the batch files from the repository root. They use the bundled CMake and share the same dependency checks and SDK setup.

1. Run [CMake_CreateSolution_vs2022.bat](CMake_CreateSolution_vs2022.bat) to generate the Visual Studio 2022 solution after downloading or cloning the source.
2. Use [CMake_Configure.bat](CMake_Configure.bat) if you want to change CMake options. Click **Configure** and **Generate** to apply them.
3. Run [CMake_Build.bat](CMake_Build.bat) to compile. For a full Profile build, run `CMake_Build.bat ALL Profile Build`.

See [Building](#building) for the Visual Studio requirements and manual SDK setup.

## What Changed in This Version

This table summarizes the changes published in this repository. Each link opens the commit for that feature or fix.

| Area | Changes | Commits |
| --- | --- | --- |
| BVH and DXR | Software BVH triangle tracing, an optional DXR backend, and reflections of animated characters, cloth, hair, and deformable vegetation. | [Ray tracing](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/c5096072225e6d4e03f37ad229f5bc4d9e673cdd) |
| SVOGI and Reflections | Independent controls for diffuse GI and reflections, cloud shadows, distant terrain, and specular fallback through probes and sky. Includes denoising, checkerboard tracing, upscaling, blur, and multiple mirror bounces. | [SVOGI and Reflections](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/9088c363b4b311e13145cf722acea02b0e47eaf0) |
| Directional Occlusion | GT-SSDO with temporal accumulation, a reference mode for validation, and ray-traced ambient occlusion (RTAO). The original SSDO remains the default. | [GT-SSDO](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/5407f127899d15c95c2bddd5c2a56cfdc512817f), [RTAO](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/c9998f83b261d6db006f33b5621c63c658bdc1d0) |
| Ocean and Water Volumes | Planar reflections with clipping, GI, clouds, and fog, plus material controls for blur, refraction, and foam. | [Planar Reflections](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/6325b500150066cde2165d66bf9f2f55dcebbf37) |
| Terrain, Roads, and Decals | Relief POM and self-shadowing from sunlight and local lights, including support for projected decals. | [POM](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/e971713bca2b03d2de894a02b9e2b7a945abda9e) |
| Character Shaders | Forward lighting and GI for eyes, cloud shadows and alpha coverage for hair, and light scattering and tangent frames for skin. | [Eyes](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/75d97c6c374a6fe572df0eee1de813e9624be83b), [Hair](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/d7d863a07a77d9e4df8c45e887f6bf2db5d2c490), [Skin](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/d277078885b9a595f39abb7420e8c1e55d56d077) |
| Shadows | First-person shadows and real-time changes to sun shadow resolution. | [First-Person Shadows](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/87b9a07db94257fee0b5d44c1bd554f52f73cadc), [Sun Shadow Resolution](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/58f37f2009c3fd038aa507e60b89277e9727c0bf) |
| Sandbox | Classic menus and docking, numeric slider fixes, viewport selection defaults, updates while unfocused, and background launch. | [Menus and Docking](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/7e001788b1d600db1791985b0d8ceb4f2bba3b17), [Viewport Selection](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/accc8a981ade9259502397fd187dc69296a0bd80), [Background Updates](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/db693f1432e093af6ce876e2cd9f0036f4fa0226), [Background Launch](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/db693f1432e093af6ce876e2cd9f0036f4fa0226) |
| DX12 and GameSDK | Resource and swap-chain lifetime fixes, GPU diagnostics, and weapon sensor cleanup on GameSDK shutdown. | [DX12](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/e46e78ea4463a52e115bab8680aa434cf6dad642), [GameSDK](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/c477d66cb61bc7ef61302802da8931f34e5bc514) |
| Build and Engine Defaults | Build scripts, checks for locked binaries, and updates to engine defaults and the custom DefaultNoUVs textures. | [Build Setup](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/dc89d2edac9c9ae82d18b250afd4386b31b32154), [Engine Defaults](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/accc8a981ade9259502397fd187dc69296a0bd80) |
| Probe Global Illumination | Volumetric probes, surface radiosity and screen probe gather with environment controls and lighting integration. | [Probe Global Illumination](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/dfb24a54db2b3b2e5fda2d1894dab61a813b8699) |
| Internal Resolution | Optional internal rendering scale from 20% to 200%, bounded by device limits. | [Internal Resolution](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/e0aabbb243911aab85c3f9fac546769580528a71) |
| LOD Generator | Sandbox tools for LOD chains, mesh simplification, voxel remeshing, UV unwrap and material baking. | [LOD Generator](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/f9db1a56fcb2447c4c765a0856d8a2b6168efc65) |
| Shader Cache Builder | Compile shader cache jobs from Sandbox with per-job settings and cache validation. | [Shader Cache Builder](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/5506720b8889e330d13154f7a083983a97261f29) |
| Project Packager | Package selected levels and assets, build PAK files and stage runtime dependencies. | [Project Packager](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/ad69a1e31441cfeb84f52d6121aaa5f96c47945a) |

## CRYENGINE Documentation

This repository houses the source code for CRYENGINE.
Instructions on getting started with Git can be found [here](https://docs.cryengine.com/display/CEPROG/Getting+Started+with+git), along with details on working with projects created via the CRYENGINE Launcher and Git source code.
   
   
## Building
The Windows batch scripts use the bundled CMake and Visual Studio 2022 or Build Tools 2022. In Visual Studio Installer, select **Desktop development with C++**, the **MSVC v143 x64/x86** toolset, and **Windows SDK 10.0.20348.0**. Sandbox also requires **C++ MFC for v143**.

1. Run `CMake_CreateSolution_vs2022.bat` to generate the solution. The preflight downloads or extracts the official Crytek SDK archive, which includes OpenVR, Qt, and zlib.
2. For Sandbox, the preflight copies an installed **Autodesk FBX SDK 2016.1** from its default location. If it is missing, the preflight downloads the Autodesk installer and displays its path. Run it, accept the license, then rerun the batch file.
3. If you need to change build options, use `CMake_Configure.bat` to open the CMake GUI for the generated solution, then click **Configure** and **Generate**.
4. Run `CMake_Build.bat ALL Profile Build` to compile, or select a specific target. All three batch files run the same preflight. They can be run directly from the repository root using the bundled CMake, so you can start with the batch files even on a fresh checkout. The LOD Generator requires separately installed meshoptimizer and xatlas sources in `Code/SDKs`.
5. If you would like to associate this Engine with the project\'s [right-click context menu](https://docs.cryengine.com/display/CEMANUAL/Project+Tools) in Windows File Explorer:
    1. Run the file `Tools/CryVersionSelector/install.bat`.
6. If you would like to register this Engine to appear in the "Switch Engine version" [project context menu options](https://docs.cryengine.com/display/CEMANUAL/Project+Tools):
    1. Open the `cryengine.cryengine` file in the repository folder root with a plain text file editor (eg, Notepad).
    2. Modify the line `"id": "engine-5.7",` to something unique. For example: `"id": "engine-5.7-git1",`.
    3. Set the display name for CRYENGINE 5.7.1 in the `info.name` field. For example, use `"name": "CRYENGINE 5.7.1 - Mazabodo",`.

       **Note:** If you prefer to label this build as a community edition, use `"name": "CRYENGINE 5.7.1 Community Edition",` as the display name.
    
**Note:** The generated Visual Studio solution file will be located at `solutions_cmake/win64/CRYENGINE_Win64.sln`
   
### Manual SDK setup

If the Crytek SDK download fails, download [CRYENGINE_v5.7.0_SDKs.zip](https://github.com/CRYTEK/CRYENGINE_ReadMe/releases/download/5.7.0/CRYENGINE_v5.7.0_SDKs.zip), place the ZIP in the repository root, and rerun the batch file. You can also extract the archive contents directly into `Code/SDKs`.

If the FBX installer download fails, download and run the [Autodesk FBX SDK 2016.1 installer](https://images.autodesk.com/adsk/files/fbx20161_fbxsdk_vs2015_win0.exe). Accept the license, install to the default location, and rerun the batch file. For a manual copy, put the SDK contents in `Code/SDKs/FbxSdk` with `include/fbxsdk.h` and `lib/vs2015/x64` inside that folder.

Some optional CMake features require separately licensed proprietary SDKs. See the [CRYENGINE CMake documentation](https://docs.cryengine.com/display/CEPROG/CMake).

## Branches
- The `Release` branch provides stable snapshots of the Engine. Most of the commits to this branch are [tagged](https://github.com/CRYTEK/CRYENGINE/releases).
- The `Stabilisation` branch is used for fixing bugs in the run-up to release. This branch is created by branching from `main` or the previous release, depending on if it's a major (feature) or minor (stability) release respectively.
- A `Release_Candidate` branch may be created for a few days before a release, if we need to make critical fixes before the actual release.
Development takes place primarily in the `Main` branch. This branch is not currently available for the general public.
   
   
## Pull Requests
Pull requests are currently on hold, while we fix all the workflow issues the current process had. For more details, see this [announcement post](https://www.cryengine.com/news/cryengine-on-github-live-updates-to-main-will-go-on-hiatus). We apologize for the inconvenience.
   
   
## Licenses
The source code in this repository is governed by the CRYENGINE license agreement, which is contained in [LICENSE.md](LICENSE.md), adjacent to this README.md file. See also the FAQ [here](FAQ.md).
```diff
+ Please note that as of March 20th 2018, the new CRYENGINE business model is in effect.
+ That means 5% royalties apply to projects developed and published on CRYENGINE 5.0 and beyond.
+ Check our new FAQ.md for all facts and exemptions.
```
CRYENGINE uses certain third-party software/code which is governed by respective third-party licenses. You may find such third-party licenses in the distribution under `/Tools/thirdparty_licenses`, in addition, you may find a list of all third-party software/code, the licenses and further information with regard to the usage of third-party software/code in CRYENGINE in the [online Documentation](https://docs.cryengine.com/display/RN/Third+Party+SDKs+in+5.7) and/or in the online [FAQ.](FAQ.md) Please carefully review the information from the online documentation and the online FAQ.