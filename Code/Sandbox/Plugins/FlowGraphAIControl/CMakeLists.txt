# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

start_sources()
sources_platform(ALL)

add_sources("NoUberFile"
	SOURCE_GROUP "Root"
		"StdAfx.h"
		"StdAfx.cpp"
		"FlowGraphAIControlPlugin.cpp"
		"FlowGraphOperations.h"
		"FlowGraphOperations.cpp"
)

end_sources()

CryEditorPlugin(FlowGraphAIControlPlugin PCH "StdAfx.cpp" SOLUTION_FOLDER "Sandbox/Plugins")

use_xt()

target_include_directories(${THIS_PROJECT} PRIVATE ../../EditorQt)
target_include_directories(${THIS_PROJECT} PRIVATE ../../EditorQt/Include)
target_include_directories(${THIS_PROJECT} PRIVATE ../MFCToolsPlugin)

target_link_libraries(${THIS_PROJECT} PRIVATE Sandbox)
target_link_libraries(${THIS_PROJECT} PRIVATE MFCToolsPlugin)
