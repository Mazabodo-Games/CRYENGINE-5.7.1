# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

# Code Modification - Texture Toolkit Build: Build the editor-only texture tool without linking it into runtime targets.
start_sources()
sources_platform(ALL)

add_sources("NoUberFile"
	SOURCE_GROUP "Root"
		"StdAfx.h"
		"StdAfx.cpp"
		"TextureToolkitPlugin.h"
		"TextureToolkitPlugin.cpp"
		"ToolkitWindow.h"
		"ToolkitWindow.cpp"
		"PythonCommands.cpp"
		"NameAliasLibrary.h"
		"NameAliasLibrary.cpp"
		"ImageIo.h"
		"ImageIo.cpp"
		"ConvertPipeline.h"
		"ConvertPipeline.cpp"
		"SourceCleanup.h"
		"SourceCleanup.cpp"
		"Tasks.h"
		"Tasks.cpp"
		"MaterialLinker.h"
		"MaterialLinker.cpp"
		"DdsExport.h"
		"DdsExport.cpp"
	SOURCE_GROUP "Core"
		"Core/TextureTypes.h"
		"Core/NameClassifier.h"
		"Core/NameClassifier.cpp"
		"Core/ChannelMath.h"
		"Core/ChannelMath.cpp"
)

end_sources()

CryEditorPlugin(TextureToolkit PCH "StdAfx.cpp" SOLUTION_FOLDER "Sandbox/Plugins")

# The naming and channel rules use only the standard library so they can be tested outside the editor;
# they must therefore not depend on the Sandbox precompiled header.
set_source_files_properties(
	"Core/NameClassifier.cpp"
	"Core/ChannelMath.cpp"
	PROPERTIES COMPILE_FLAGS "/Y-"
)

target_include_directories(${THIS_PROJECT} PRIVATE
	"${CRYENGINE_DIR}/Code/Sandbox/EditorInterface"
	"${CRYENGINE_DIR}/Code/Sandbox/Plugins/EditorCommon"
	"${CRYENGINE_DIR}/Code/Sandbox/EditorQt"
	"${CRYENGINE_DIR}/Code/Sandbox/Plugins/MFCToolsPlugin"
	"${CMAKE_CURRENT_SOURCE_DIR}"
)

find_package(Qt5 COMPONENTS Widgets Core Gui REQUIRED)
# tiff keeps 16 bit samples that the shared image loader would truncate; windowscodecs reads the
# other source formats without premultiplying alpha.
target_link_libraries(${THIS_PROJECT} PRIVATE Sandbox EditorCommon MFCToolsPlugin tiff windowscodecs Qt5::Widgets Qt5::Core Qt5::Gui)
# End of Code Modification - Texture Toolkit Build
