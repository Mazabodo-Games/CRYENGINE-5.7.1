if(WINDOWS)
	add_library(FbxSdk SHARED IMPORTED GLOBAL)
	set_target_properties(FbxSdk PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${SDK_DIR}/FbxSdk/include")
	set_target_properties(FbxSdk PROPERTIES INTERFACE_COMPILE_DEFINITIONS FBXSDK_NEW_API=1)

	if (MSVC_VERSION GREATER 1900) # Visual Studio > 2015
		set(FBX_SUBFOLDER vs2015)
	elseif (MSVC_VERSION EQUAL 1900) # Visual Studio 2015
		set(FBX_SUBFOLDER vs2015)
	elseif (MSVC_VERSION EQUAL 1800) # Visual Studio 2013
		set(FBX_SUBFOLDER vs2013)
	elseif (MSVC_VERSION EQUAL 1700) # Visual Studio 2012
		set(FBX_SUBFOLDER vs2012)
	endif()

	# Code Modification - Windows Build Setup: Diagnose missing Sandbox SDK inputs during CMake configuration.
	foreach(fbx_required IN ITEMS "include/fbxsdk.h"
		"lib/${FBX_SUBFOLDER}/x64/debug/libfbxsdk-md.lib"
		"lib/${FBX_SUBFOLDER}/x64/debug/libfbxsdk.dll"
		"lib/${FBX_SUBFOLDER}/x64/release/libfbxsdk-md.lib"
		"lib/${FBX_SUBFOLDER}/x64/release/libfbxsdk.dll")
		if(NOT EXISTS "${SDK_DIR}/FbxSdk/${fbx_required}")
			message(FATAL_ERROR "Sandbox requires Autodesk FBX SDK 2016.1. Missing ${SDK_DIR}/FbxSdk/${fbx_required}. Run CMake_CreateSolution_vs2022.bat to prepare it.")
		endif()
	endforeach()
	# End of Code Modification - Windows Build Setup

	set_property(TARGET FbxSdk APPEND PROPERTY IMPORTED_CONFIGURATIONS DEBUG)
	set_target_properties(FbxSdk PROPERTIES
		IMPORTED_LOCATION_DEBUG "${SDK_DIR}/FbxSdk/lib/${FBX_SUBFOLDER}/x64/debug/libfbxsdk.dll"
		IMPORTED_IMPLIB_DEBUG "${SDK_DIR}/FbxSdk/lib/${FBX_SUBFOLDER}/x64/debug/libfbxsdk-md.lib")

	set_property(TARGET FbxSdk APPEND PROPERTY IMPORTED_CONFIGURATIONS PROFILE)
	set_target_properties(FbxSdk PROPERTIES
		IMPORTED_LOCATION_PROFILE "${SDK_DIR}/FbxSdk/lib/${FBX_SUBFOLDER}/x64/release/libfbxsdk.dll"
		IMPORTED_IMPLIB_PROFILE "${SDK_DIR}/FbxSdk/lib/${FBX_SUBFOLDER}/x64/release/libfbxsdk-md.lib")

	set_property(TARGET FbxSdk APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
	set_target_properties(FbxSdk PROPERTIES
		IMPORTED_LOCATION_RELEASE "${SDK_DIR}/FbxSdk/lib/${FBX_SUBFOLDER}/x64/release/libfbxsdk.dll"
		IMPORTED_IMPLIB_RELEASE "${SDK_DIR}/FbxSdk/lib/${FBX_SUBFOLDER}/x64/release/libfbxsdk-md.lib")
endif()
