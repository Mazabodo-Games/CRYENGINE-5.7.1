# CRYENGINE 5.7.1 Custom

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
| BVH and DXR | Software BVH triangle tracing, an optional DXR backend, and reflections of animated characters, cloth, hair, and deformable vegetation. | [Ray tracing](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/591f317e8205a0894f500ece787b6a8616e12e7e) |
| SVOGI and Reflections | Independent controls for diffuse GI and reflections, cloud shadows, distant terrain, and specular fallback through probes and sky. Includes denoising, checkerboard tracing, upscaling, blur, and multiple mirror bounces. | [SVOGI and Reflections](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/b4814f7023f2da4139d4a810a5092943c5da308f) |
| Directional Occlusion | CTAO, GT-SSDO, and a reference mode with temporal accumulation. The original SSDO remains the default. | [GTDO](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/9182f0f19a1ce47c1e1caaf678522b3b9c578a88) |
| Ocean and Water Volumes | Planar reflections with clipping, GI, clouds, and fog, plus material controls for blur, refraction, and foam. | [Planar Reflections](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/1ca8d1fe407f4bba87eb939941618039473a1c91) |
| Terrain, Roads, and Decals | Relief POM and self-shadowing from sunlight and local lights, including support for projected decals. | [POM](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/1cd7e8e3ac0f7aed14118e2af037bbc40ff7edcb) |
| Character Shaders | Forward lighting and GI for eyes, cloud shadows and alpha coverage for hair, and light scattering and tangent frames for skin. | [Eyes](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/f06d82a0acad0d3bda6ee7568ff6e304dbed4a18), [Hair](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/f3c53b7eda7cb09ae4cd8c9b5861dd2ce9ea0c70), [Skin](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/84059ac0d97d410787b9a850fe2396716354e4d4) |
| Shadows | First-person shadows and real-time changes to sun shadow resolution. | [First-Person Shadows](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/39a4758ccf5046110923b3bc92a878948c4009a0), [Sun Shadow Resolution](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/b6bd13eb5c5d03a28c16dc07831b765e6c9e986c) |
| Sandbox | Classic menus and docking, numeric slider fixes, viewport selection defaults, updates while unfocused, and background launch. | [Menus and Docking](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/1d88df6fba97c00bdc0d676825a39a9d0154c3a5), [Viewport Selection](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/bae65736de6839b85fef215afa0e049758539c56), [Background Updates](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/bb68d938680237fcd5bdf05790d862b77ce54833), [Background Launch](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/c74f3f3e3e702b503d926b8bc37a3c384a1a170e) |
| DX12 and GameSDK | Resource and swap-chain lifetime fixes, GPU diagnostics, and weapon sensor cleanup on GameSDK shutdown. | [DX12](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/603c64de94a842b5d2d635d21f98570cb6b94952), [GameSDK](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/725c4e8f5d2d0e056881999a81e35522a3832073) |
| Build and Engine Defaults | Build scripts, checks for locked binaries, and updates to engine defaults and the custom DefaultNoUVs textures. | [Build Setup](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/bae65736de6839b85fef215afa0e049758539c56), [Engine Defaults](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/a44a43eede1c3846646203f7ebafc6a67c595bba) |
| Probe Global Illumination | Volumetric probes, surface radiosity and screen probe gather with environment controls and lighting integration. | [Probe Global Illumination](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/e6aee2e3f083e1858f788e7dab6863e2034a23cb) |
| Internal Resolution | Optional internal rendering scale from 20% to 200%, bounded by device limits. | [Internal Resolution](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/3f6f012963c1853279d48323869e9bdfe3a0e9ed) |
| LOD Generator | Sandbox tools for LOD chains, mesh simplification, voxel remeshing, UV unwrap and material baking. | [LOD Generator](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/4190a5f2ffe2227fba1a2604d6c2001305705dc4) |
| Shader Cache Builder | Compile shader cache jobs from Sandbox with per-job settings and cache validation. | [Shader Cache Builder](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/65f8854eeda37afb4f5cce6ccd8e037eccf42ee2) |
| Project Packager | Package selected levels and assets, build PAK files and stage runtime dependencies. | [Project Packager](https://github.com/Mazabodo-Games/CRYENGINE-5.7.1/commit/46a3b5430692513da6112364f949fa0fa759a6f8) |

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