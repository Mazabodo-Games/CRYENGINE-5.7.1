# Code Modification - SDK Bootstrap: Use the same Crytek archive for CMake and the Windows batch preflight.
if (EXISTS "${CRYENGINE_DIR}/Tools/branch_bootstrap/bootstrap.exe" OR (PROJECT_BUILD AND NOT OPTION_ENGINE))
    return()
endif()

set(sdk_archive "${CRYENGINE_DIR}/CRYENGINE_v5.7.0_SDKs.zip")
set(sdk_required_files "")
if (CMAKE_SCRIPT_MODE_FILE)
    list(APPEND sdk_required_files
        "OpenVR/headers/openvr.h"
        "Qt/5.12.3_pyside2/Qt/lib/cmake/Qt5/Qt5Config.cmake"
        "zlib-1.2.11/contrib/minizip/zip.c")
endif()
set(sdk_extract FALSE)
if (NOT IS_DIRECTORY "${SDK_DIR}")
    set(sdk_extract TRUE)
endif()
foreach(sdk_file IN LISTS sdk_required_files)
    if (NOT EXISTS "${SDK_DIR}/${sdk_file}")
        set(sdk_extract TRUE)
    endif()
endforeach()

if (sdk_extract)
    if (NOT EXISTS "${sdk_archive}")
        message(STATUS "Downloading the Crytek SDK archive")
        file(DOWNLOAD
            "https://github.com/CRYTEK/CRYENGINE_ReadMe/releases/download/5.7.0/CRYENGINE_v5.7.0_SDKs.zip"
            "${sdk_archive}.download" STATUS sdk_download_status SHOW_PROGRESS TLS_VERIFY ON)
        list(GET sdk_download_status 0 sdk_download_code)
        if (NOT sdk_download_code EQUAL 0)
            file(REMOVE "${sdk_archive}.download")
            message(FATAL_ERROR "Crytek SDK download failed: ${sdk_download_status}")
        endif()
        file(RENAME "${sdk_archive}.download" "${sdk_archive}")
    endif()
    message(STATUS "Extracting ${sdk_archive} into ${SDK_DIR}")
    file(MAKE_DIRECTORY "${SDK_DIR}")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E tar xf "${sdk_archive}"
        WORKING_DIRECTORY "${SDK_DIR}" RESULT_VARIABLE sdk_extract_result)
    if (NOT sdk_extract_result STREQUAL "0")
        message(FATAL_ERROR "Could not extract ${sdk_archive}. Replace the archive and rerun setup.")
    endif()
    foreach(sdk_file IN LISTS sdk_required_files)
        if (NOT EXISTS "${SDK_DIR}/${sdk_file}")
            message(FATAL_ERROR "Crytek SDK archive did not supply ${sdk_file}")
        endif()
    endforeach()
endif()
# End of Code Modification - SDK Bootstrap
