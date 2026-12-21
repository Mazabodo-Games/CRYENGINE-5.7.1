# Bridge Export Tool: installation

Sends models and materials from 3ds Max and Blender straight into the CRYENGINE 5.7.1 Sandbox.

## Install

1. Double-click `Install_BridgeExportTool.bat`.
2. The window lists what was found on this PC: 3ds Max 2022 or newer, Blender 4.0 or newer and CRYENGINE 5.7.1 folders. Everything without the tool is checked.
3. Leave checked what you want and press **Install**. The status line shows the result.

Close Sandbox before installing into a CRYENGINE folder (its plugin file is in use while it runs).

## After installing

- **3ds Max:** restart Max. Open the tool from the **Bridge Export Tool** menu or the viewport right-click quad menu.
- **Blender:** Edit > Preferences > Add-ons, enable **Bridge Export Tool**. The panel is in the 3D viewport sidebar (N), tab **Bridge Export**.
- **CRYENGINE:** start Sandbox and open a level. The DCC tools find it on their own (Connect button).

## Uninstall

Run the same `.bat`, check the entries to remove and press **Uninstall**. Only the files the installer copied are removed; each install keeps a list of its files (`BridgeExportTool.install.json`).

## What goes where

| Target | Files |
|---|---|
| 3ds Max | `%LOCALAPPDATA%\Autodesk\3dsMax\<year> - 64bit\ENU\scripts\BridgeExportTool\` and `...\scripts\startup\BridgeExportTool_startup.ms` |
| Blender | `%APPDATA%\Blender Foundation\Blender\<version>\scripts\addons\bridge_export_tool\` |
| CRYENGINE | `<engine>\bin\win_x64\EditorPlugins\BridgeExportTool.dll` |

The `BridgeExportTool.dll` in the installer is built for CRYENGINE 5.7.1 (build 571); other engine versions are not listed.

## Exporting with no Sandbox open

When no Sandbox is open for the chosen engine and project, an export is written straight into the project folder by
the engine's Resource Compiler (`<engine>\Tools\rc\ResourceCompilerPC.dll` with the Bridge Export Tool converter;
CRYENGINE 5.7.1 in `E:\CRYENGINE-5.7.1` has it). The .cgf and .mtl are ready at once; the textures are copied and
converted by the Texture Toolkit the next time Sandbox opens that project. With Sandbox open, the export goes through
the live connection and is placed in the level. An engine whose Resource Compiler lacks the converter shows a message
saying so.

## Characters tab

Pick the skeleton (Blender armature, Max Biped root or bone root) and press one of:
- **Export .chr (skeleton)**: the skeleton only.
- **Export .skin (+ bone report)**: one .skin per skinned mesh, plus a report of bones used, bones missing from the
  Reference .chr, unweighted and truncated vertices and dropped vertex groups.
- **Export character (.chr + .skin + .cdf)**: everything, with the .cdf listing each skin.

Characters always compile through the engine's Resource Compiler, with or without Sandbox open (the skinning
compile exists only there). Files go to `<destination>/<character name>/`. Options: max influences (4 or 8), Face +Y
(turns the character 180 degrees so it faces the engine's forward axis), rename profile (Bip001 -> Bip01,
Mixamo -> Bip01). A root that is not an identity "Bip01" gets an identity "Bip01" root added above it. One .skin
holds at most 65536 vertices; split larger meshes.

## LODs (Props tab)

Tick **Generate LODs** (off by default, remembered) to have Sandbox build `<name>_lod1..5.cgf` next to the sent
.cgf. Nothing is built in Max or Blender and the scene file never changes: the engine builds the levels from the
project's .cgf, with the same code as the LOD Generator plugin (reduction, voxel remesh, cross planes, plane cloud,
impostor; texture bakes also run in Sandbox). Presets: Prop, Vegetation, Custom; 1-5 levels, one method per level;
card methods only on the last level. With no Sandbox open the job waits in
`%LOCALAPPDATA%\BridgeExportTool\pending\*.lodjob.json` and runs when Sandbox opens the project. **Add LODs to sent
model** builds or rebuilds the levels of an object already sent. Only files the bridge wrote (listed in
`<name>.bridgelods.json`) are ever replaced or deleted; hand-made LOD files are kept.
