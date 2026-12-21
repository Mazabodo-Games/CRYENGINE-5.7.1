# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

# Code Modification - Bridge Export Tool Build: Editor-only plugin that receives DCC exports over a pipe and shared memory.
start_sources()
sources_platform(ALL)

add_sources("NoUberFile"
	SOURCE_GROUP "Root"
		"StdAfx.h"
		"StdAfx.cpp"
		"BridgeExportToolPlugin.h"
		"BridgeExportToolPlugin.cpp"
		"BridgeServer.h"
		"BridgeServer.cpp"
		"BridgeImporter.h"
		"BridgeImporter.cpp"
		"BridgePythonCommands.cpp"
	# Code Modification - Shared Collision Generators: Collision builders shared with the LOD Generator, compiled from source.
	SOURCE_GROUP "Shared/CollisionGen"
		"../_Shared/CollisionGen/CollisionGen.h"
		"../_Shared/CollisionGen/CollisionGen.cpp"
	# End of Code Modification - Shared Collision Generators
	# Code Modification - Bridge Export Tool Shared Compile: Mesh, material and collision source code shared with the
	# Resource Compiler converter that exports without Sandbox.
	SOURCE_GROUP "Shared/BridgeCompile"
		"../_Shared/BridgeCompile/BridgeJson.h"
		"../_Shared/BridgeCompile/BridgeCompile.h"
		"../_Shared/BridgeCompile/BridgeCompile.cpp"
	# End of Code Modification - Bridge Export Tool Shared Compile
	# Code Modification - Bridge Export Tool LODs: LOD files for sent models. The LOD Generator backends are compiled here by
	# path (never its window, plugin entry or lodgen Python commands); LodAdapter is the only file that includes them.
	SOURCE_GROUP "Shared/BridgeCompile/LOD"
		"../_Shared/BridgeCompile/LodAdapter.h"
		"../_Shared/BridgeCompile/LodAdapter.cpp"
		"../_Shared/BridgeCompile/LodRequest.cpp"
	SOURCE_GROUP "LODGenerator Backends"
		"../LODGenerator/MeshoptimizerBackend.h"
		"../LODGenerator/MeshoptimizerBackend.cpp"
		"../LODGenerator/VoxelRemeshBackend.h"
		"../LODGenerator/VoxelRemeshBackend.cpp"
		"../LODGenerator/XAtlasBackend.h"
		"../LODGenerator/XAtlasBackend.cpp"
		"../LODGenerator/NormalTransferBackend.h"
		"../LODGenerator/NormalTransferBackend.cpp"
		"../LODGenerator/MaterialBakeBackend.h"
		"../LODGenerator/MaterialBakeBackend.cpp"
		"../LODGenerator/BillboardBackend.h"
		"../LODGenerator/BillboardBackend.cpp"
		"../LODGenerator/LODGeneratorBvh.h"
		"../LODGenerator/LODGeneratorTasks.h"
		"../LODGenerator/LODGeneratorTasks.cpp"
	SOURCE_GROUP "SDK/meshoptimizer"
		"../../../SDKs/meshoptimizer/meshoptimizer.h"
		"../../../SDKs/meshoptimizer/allocator.cpp"
		"../../../SDKs/meshoptimizer/simplifier.cpp"
		"../../../SDKs/meshoptimizer/vfetchoptimizer.cpp"
	SOURCE_GROUP "SDK/xatlas"
		"../../../SDKs/xatlas/xatlas.h"
		"../../../SDKs/xatlas/xatlas.cpp"
	# End of Code Modification - Bridge Export Tool LODs
	# The engine mesh compiler is not exported by Cry3DEngine; the mesh importer plugin builds the same sources.
	SOURCE_GROUP "MeshCompiler"
		"../../../CryEngine/Cry3DEngine/MeshCompiler/TangentSpaceCalculation.h"
		"../../../CryEngine/Cry3DEngine/MeshCompiler/TangentSpaceCalculation.cpp"
		"../../../CryEngine/Cry3DEngine/MeshCompiler/MeshCompiler.h"
		"../../../CryEngine/Cry3DEngine/MeshCompiler/MeshCompiler.cpp"
		"../../../CryEngine/Cry3DEngine/MeshCompiler/ForsythFaceReorderer.h"
		"../../../CryEngine/Cry3DEngine/MeshCompiler/ForsythFaceReorderer.cpp"
)

end_sources()

CryEditorPlugin(BridgeExportTool PCH "StdAfx.cpp" SOLUTION_FOLDER "Sandbox/Plugins")

# Code Modification - Bridge Export Tool LODs: The third-party SDK sources do not include StdAfx.h, so they must not use
# the plugin's precompiled header.
set_source_files_properties(
	"${CRYENGINE_DIR}/Code/SDKs/meshoptimizer/allocator.cpp"
	"${CRYENGINE_DIR}/Code/SDKs/meshoptimizer/simplifier.cpp"
	"${CRYENGINE_DIR}/Code/SDKs/meshoptimizer/vfetchoptimizer.cpp"
	"${CRYENGINE_DIR}/Code/SDKs/xatlas/xatlas.cpp"
	PROPERTIES COMPILE_FLAGS "/Y-"
)
# End of Code Modification - Bridge Export Tool LODs

target_include_directories(${THIS_PROJECT} PRIVATE
	"${CRYENGINE_DIR}/Code/Sandbox/EditorInterface"
	"${CRYENGINE_DIR}/Code/Sandbox/Plugins/EditorCommon"
	"${CRYENGINE_DIR}/Code/Sandbox/EditorQt"
	"${CRYENGINE_DIR}/Code/Sandbox/EditorQt/Include"
	"${CRYENGINE_DIR}/Code/Sandbox/Plugins/MFCToolsPlugin"
	"${SDK_DIR}/TangentBasisComputation"
	# Code Modification - Bridge Export Tool LODs: LOD Generator backends and the SDKs they include.
	"${CRYENGINE_DIR}/Code/Sandbox/Plugins/LODGenerator"
	"${CRYENGINE_DIR}/Code/SDKs/meshoptimizer"
	"${CRYENGINE_DIR}/Code/SDKs/xatlas"
	# End of Code Modification - Bridge Export Tool LODs
)

find_package(Qt5 COMPONENTS Widgets Core Gui REQUIRED)
target_link_libraries(${THIS_PROJECT} PRIVATE Sandbox EditorCommon MFCToolsPlugin mikkelsen Qt5::Widgets Qt5::Core Qt5::Gui)
# End of Code Modification - Bridge Export Tool Build
