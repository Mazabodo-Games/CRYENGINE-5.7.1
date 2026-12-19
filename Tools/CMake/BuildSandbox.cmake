option(PLUGIN_SAMPLE_EDITOR_PLUGIN "Build SamplePlugin" OFF)

set(CMAKE_AUTOMOC_RELAXED_MODE TRUE)

#modules
include("${TOOLS_CMAKE_DIR}/modules/FbxSdk.cmake")
include("${TOOLS_CMAKE_DIR}/modules/Python.cmake")
#---

add_subdirectory("Code/Sandbox/Libs/CryQt")

set(EDITOR_DIR "Code/Sandbox/EditorQt" )
add_subdirectory("Code/Sandbox/EditorQt")
add_subdirectory("Code/Sandbox/Plugins/3DConnexionPlugin")
add_subdirectory("Code/Sandbox/Plugins/EditorConsole")

add_subdirectory("Code/Sandbox/Plugins/EditorCommon")
add_subdirectory("Code/Sandbox/EditorInterface")

add_subdirectory("Code/Sandbox/Plugins/CryDesigner")
add_subdirectory("Code/Sandbox/Plugins/EditorAudioControlsEditor")
add_subdirectory("Code/Sandbox/Plugins/EditorAudioControlsEditor/common")
if(AUDIO_FMOD)
	add_subdirectory("Code/Sandbox/Plugins/EditorAudioControlsEditor/EditorFmod")
endif()
if(AUDIO_SDL_MIXER)
	add_subdirectory("Code/Sandbox/Plugins/EditorAudioControlsEditor/EditorSDLMixer")
endif()
if(AUDIO_PORTAUDIO)
	add_subdirectory("Code/Sandbox/Plugins/EditorAudioControlsEditor/EditorPortAudio")
endif()
if (AUDIO_WWISE)
	add_subdirectory("Code/Sandbox/Plugins/EditorAudioControlsEditor/EditorWwise")
endif()
if (AUDIO_ADX2)
	add_subdirectory("Code/Sandbox/Plugins/EditorAudioControlsEditor/EditorAdx2")
endif()
add_subdirectory("Code/Sandbox/Plugins/EditorAnimation")
if(PLUGIN_DRS)
add_subdirectory("Code/Sandbox/Plugins/EditorDynamicResponseSystem")
endif()
add_subdirectory("Code/Sandbox/Plugins/EditorEnvironment")
add_subdirectory("Code/Sandbox/Plugins/EditorParticle")
if (PLUGIN_SCHEMATYC_EXPERIMENTAL)
	add_subdirectory("Code/Sandbox/Plugins/EditorSchematyc")
endif()
if (PLUGIN_SCHEMATYC)
	add_subdirectory("Code/Sandbox/Plugins/EditorSchematyc2")
endif()
add_subdirectory("Code/Sandbox/Plugins/EditorTrackView")
add_subdirectory("Code/Sandbox/Plugins/EditorBehaviorTree")
add_subdirectory("Code/Sandbox/Plugins/EditorUDR")
add_subdirectory("Code/Sandbox/Plugins/EditorGameSDK")
add_subdirectory("Code/Sandbox/Plugins/FbxPlugin")
add_subdirectory("Code/Sandbox/Plugins/MeshImporter")
add_subdirectory("Code/Sandbox/Plugins/PerforcePlugin")
add_subdirectory("Code/Sandbox/Plugins/PerforcePlugin_Legacy")
add_subdirectory("Code/Sandbox/Plugins/SandboxPythonBridge")
add_subdirectory("Code/Sandbox/Libs/SandboxPython")

if (PLUGIN_SAMPLE_EDITOR_PLUGIN)
	add_subdirectory("Code/Sandbox/Plugins/SamplePlugin")
endif()
add_subdirectory("Code/Sandbox/Plugins/VehicleEditor")
add_subdirectory("Code/Sandbox/Plugins/SmartObjectEditor")
add_subdirectory("Code/Sandbox/Plugins/DialogEditor")
add_subdirectory("Code/Sandbox/Plugins/MFCToolsPlugin")
add_subdirectory("Code/Sandbox/Plugins/FacialEditorPlugin")
add_subdirectory("Code/Sandbox/Plugins/DependencyGraph")
add_subdirectory("Code/Sandbox/Plugins/MaterialEditorPlugin")
add_subdirectory("Code/Sandbox/Plugins/PrefabAssetType")
add_subdirectory("Code/Sandbox/Plugins/CryTestRunnerPlugin")
# Code Modification - Project Packager: Register the Windows packaging tools with Sandbox.
if(WIN32
	AND EXISTS "${CRYENGINE_DIR}/Code/SDKs/zlib-1.2.11/contrib/minizip/zip.c"
	AND EXISTS "${CRYENGINE_DIR}/Code/SDKs/zlib-1.2.11/contrib/minizip/ioapi.c"
	AND EXISTS "${CRYENGINE_DIR}/Code/SDKs/zlib-1.2.11/contrib/minizip/iowin32.c")
	add_subdirectory("Code/Sandbox/Plugins/ProjectPackager")
endif()
# End of Code Modification - Project Packager
# Code Modification - LOD Generator: Register static-mesh LOD authoring with Sandbox.
if(WIN32
	AND EXISTS "${CRYENGINE_DIR}/Code/SDKs/meshoptimizer/meshoptimizer.h"
	AND EXISTS "${CRYENGINE_DIR}/Code/SDKs/meshoptimizer/allocator.cpp"
	AND EXISTS "${CRYENGINE_DIR}/Code/SDKs/meshoptimizer/simplifier.cpp"
	AND EXISTS "${CRYENGINE_DIR}/Code/SDKs/meshoptimizer/vfetchoptimizer.cpp"
	AND EXISTS "${CRYENGINE_DIR}/Code/SDKs/xatlas/xatlas.h"
	AND EXISTS "${CRYENGINE_DIR}/Code/SDKs/xatlas/xatlas.cpp")
	add_subdirectory("Code/Sandbox/Plugins/LODGenerator")
endif()
# End of Code Modification - LOD Generator
# Code Modification - Texture Toolkit Registration: Add the editor-only texture tool; its image codecs are Windows ones.
if(WIN32)
	add_subdirectory("Code/Sandbox/Plugins/TextureToolkit")
endif()
# End of Code Modification - Texture Toolkit Registration
# Code Modification - Bridge Export Tool Registration: Add the editor-only DCC bridge (named pipe and shared memory are Windows APIs).
if(WIN32)
	add_subdirectory("Code/Sandbox/Plugins/BridgeExportTool")
endif()
# End of Code Modification - Bridge Export Tool Registration
# Code Modification - FlowGraph AI Control Registration: Add the editor-only plugin that exposes flow graph commands to tools.
if(WIN32)
	add_subdirectory("Code/Sandbox/Plugins/FlowGraphAIControl")
endif()
# End of Code Modification - FlowGraph AI Control Registration
# Code Modification - Shader Cache Builder: Install the shader cache workflow as a Windows Sandbox pane.
if(WIN32)
	add_subdirectory("Code/Sandbox/Plugins/GlobalShaderCacheBuilder")
endif()
# End of Code Modification - Shader Cache Builder
if(OPTION_SANDBOX_SUBSTANCE)
	include("${CRYENGINE_DIR}/Tools/CMake/modules/Substance.cmake")
	add_subdirectory("Code/Sandbox/Libs/CrySubstance")
	add_subdirectory("Code/Sandbox/Plugins/EditorSubstance")
endif()
if(OPTION_CRYMONO)
	add_subdirectory("Code/Sandbox/Plugins/EditorCSharp")
endif()
if(OPTION_UNIT_TEST AND PLUGIN_SAMPLE_EDITOR_PLUGIN)
	add_subdirectory("${CRYENGINE_DIR}/Code/Sandbox/UnitTests/SamplePluginUnitTest")
endif()
#libs
add_subdirectory ("Code/Libs/prt")

