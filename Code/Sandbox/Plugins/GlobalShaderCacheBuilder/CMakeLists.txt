# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

# Code Modification - Global Shader Cache Builder: Build the map-independent cache baker as an isolated Sandbox plugin.
start_sources()
sources_platform(ALL)

add_sources("NoUberFile"
	SOURCE_GROUP "Root"
		"GlobalShaderCacheBuilderPlugin.h"
		"GlobalShaderCacheBuilderPlugin.cpp"
		"GlobalShaderCacheBuilderWindow.h"
		"GlobalShaderCacheBuilderWindow.cpp"
		"GlobalShaderCacheBuilderWorker.h"
		"GlobalShaderCacheBuilderWorker.cpp"
		"StdAfx.h"
		"StdAfx.cpp"
)

end_sources()

CryEditorPlugin(GlobalShaderCacheBuilder PCH "StdAfx.cpp" SOLUTION_FOLDER "Sandbox/Plugins")

target_include_directories(${THIS_PROJECT} PRIVATE
	"${CRYENGINE_DIR}/Code/Sandbox/EditorInterface"
	"${CRYENGINE_DIR}/Code/Sandbox/Plugins/EditorCommon"
	"${CRYENGINE_DIR}/Code/Sandbox/EditorQt"
)

find_package(Qt5 COMPONENTS Widgets Core Gui REQUIRED)
target_link_libraries(${THIS_PROJECT} PRIVATE Sandbox EditorCommon Qt5::Widgets Qt5::Core Qt5::Gui)
# End of Code Modification - Global Shader Cache Builder
