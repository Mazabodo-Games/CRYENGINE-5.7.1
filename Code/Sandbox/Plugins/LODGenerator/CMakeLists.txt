# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

# Code Modification - LOD Generator: Build the editor-only LOD authoring plugin without linking it into runtime targets.
start_sources()
sources_platform(ALL)

add_sources("NoUberFile"
	SOURCE_GROUP "Root"
		"LODGeneratorPlugin.h"
		"LODGeneratorPlugin.cpp"
		"LODGeneratorWindow.h"
		"LODGeneratorWindow.cpp"
		"LODPreviewWidget.h"
		"LODPreviewWidget.cpp"
		"MeshoptimizerBackend.h"
		"MeshoptimizerBackend.cpp"
		"VoxelRemeshBackend.h"
		"VoxelRemeshBackend.cpp"
		"NormalTransferBackend.h"
		"NormalTransferBackend.cpp"
		"XAtlasBackend.h"
		"XAtlasBackend.cpp"
		"MaterialBakeBackend.h"
		"MaterialBakeBackend.cpp"
		# Code Modification - LOD Generator Shared Services: Shared BVH queries, background task helpers and the lodgen Python commands.
		"LODGeneratorBvh.h"
		"LODGeneratorTasks.h"
		"LODGeneratorTasks.cpp"
		"LODGeneratorPythonCommands.cpp"
		# End of Code Modification - LOD Generator Shared Services
		# Code Modification - LOD Generator Billboard LOD: Plane-based last LOD (cloud or crossed planes).
		"BillboardBackend.h"
		"BillboardBackend.cpp"
		# End of Code Modification - LOD Generator Billboard LOD
		"StdAfx.h"
		"StdAfx.cpp"
	SOURCE_GROUP "SDK/meshoptimizer"
		"../../../SDKs/meshoptimizer/meshoptimizer.h"
		"../../../SDKs/meshoptimizer/allocator.cpp"
		"../../../SDKs/meshoptimizer/simplifier.cpp"
		"../../../SDKs/meshoptimizer/vfetchoptimizer.cpp"
	SOURCE_GROUP "SDK/xatlas"
		"../../../SDKs/xatlas/xatlas.h"
		"../../../SDKs/xatlas/xatlas.cpp"
)

end_sources()

CryEditorPlugin(LODGenerator PCH "StdAfx.cpp" SOLUTION_FOLDER "Sandbox/Plugins")

# Code Modification - LOD Generator SDK Isolation: Keep upstream meshoptimizer translation units independent from the Sandbox precompiled header.
set_source_files_properties(
	"${CRYENGINE_DIR}/Code/SDKs/meshoptimizer/allocator.cpp"
	"${CRYENGINE_DIR}/Code/SDKs/meshoptimizer/simplifier.cpp"
	"${CRYENGINE_DIR}/Code/SDKs/meshoptimizer/vfetchoptimizer.cpp"
	"${CRYENGINE_DIR}/Code/SDKs/xatlas/xatlas.cpp"
	PROPERTIES COMPILE_FLAGS "/Y-"
)
# End of Code Modification - LOD Generator SDK Isolation

target_include_directories(${THIS_PROJECT} PRIVATE
	"${CRYENGINE_DIR}/Code/Sandbox/EditorInterface"
	"${CRYENGINE_DIR}/Code/Sandbox/Plugins/EditorCommon"
	"${CRYENGINE_DIR}/Code/Sandbox/EditorQt"
	"${CRYENGINE_DIR}/Code/Sandbox/Plugins/MFCToolsPlugin"
	"${CRYENGINE_DIR}/Code/SDKs/meshoptimizer"
	"${CRYENGINE_DIR}/Code/SDKs/xatlas"
)

find_package(Qt5 COMPONENTS Widgets Core Gui REQUIRED)
target_link_libraries(${THIS_PROJECT} PRIVATE Sandbox EditorCommon MFCToolsPlugin Qt5::Widgets Qt5::Core Qt5::Gui)
# End of Code Modification - LOD Generator
