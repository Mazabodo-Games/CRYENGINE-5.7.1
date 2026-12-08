REM Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
REM Anyone interested is welcome to use and improve it.

:: =============================================================================
:: CRYENGINE 5.7.1 - CMake_Configure.bat
:: Opens cmake-gui to change engine build options.
::
::  -- FOR HUMAN USERS ----------------------------------------------------------
::    Use this to toggle engine features such as:
::      - C# / Mono support
::      - Optional plugins and modules
::      - Renderer backends
::      - Any other CMake cache variables
::
::    After changing options:
::      1. Click Configure
::      2. Click Generate   <- this regenerates the solution, since you did manualy don' need to run "CMake_CreateSolution_vs2022.bat"
::      3. Reload the .sln in Visual Studio if it is open
::
::  -- FOR AI ASSISTANTS --------------------------------------------------------
::    DO NOT run this file. It opens a GUI that requires manual user interaction.
::    Engine options (plugins, C#, etc.) are toggled here by the user only.
::    To regenerate the solution (new .cpp or CMakeLists.txt added), use:
::      CMake_CreateSolution_vs2022.bat
::    To compile existing code changes, use:
::      CMake_Build.bat <target>
::
:: =============================================================================
@echo off
setlocal enabledelayedexpansion
chcp 65001 >nul

set "ROOT=%~dp0."
set "SOLUTION_PATH=%~dp0solutions_cmake"
set "BUNDLED_CMAKE_GUI=%~dp0Tools\CMake\Win32\bin\cmake-gui.exe"

:: ---- Validate cmake-gui -----------------------------------------------------
if not exist "%BUNDLED_CMAKE_GUI%" (
    echo [ERROR] Bundled cmake-gui not found at:
    echo         %BUNDLED_CMAKE_GUI%
    echo.
    echo         Make sure the Tools\CMake\Win32 SDK is present.
    pause & exit /b 2
)

REM Code Modification - Windows Build Setup: Check the toolchain and prepare missing SDKs before using CMake or MSBuild.
set "VS2022_PATH="
for /f "tokens=1,* delims=|" %%I in ('powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0Tools\CMake\PrepareWindowsBuild.ps1" -EngineRoot "%~dp0."') do (set "VS2022_PATH=%%I" & set "MSVC_VER=%%J")
if not defined VS2022_PATH exit /b 2
REM End of Code Modification - Windows Build Setup

:: ---- Solution must exist before configuring ---------------------------------
if not exist "%SOLUTION_PATH%" (
    echo [ERROR] Solution folder not found: %SOLUTION_PATH%
    echo.
    echo         Run CMake_CreateSolution_vs2022.bat first to generate the solution,
    echo         then use this file to change engine options.
    pause & exit /b 2
)

:: ---- Read engine version from Configure.cmake -------------------------------
set "ENGINE_VERSION=unknown"
for /f tokens^=2^ delims^=^" %%V in ('findstr /c:"set(VERSION " "%ROOT%\Tools\CMake\Configure.cmake" 2^>nul') do set "ENGINE_VERSION=%%V"

echo ================================================================
echo  CryEngine %ENGINE_VERSION%  ^|  Configure Engine Options
echo ================================================================
echo.
echo  Opening cmake-gui...
echo.
echo  After changing options:
echo    1. Click  Configure
echo    2. Click  Generate
echo    3. Reload the .sln in Visual Studio if it is open
echo.
echo  To regenerate silently (after adding new .cpp / CMakeLists.txt),
echo  run CMake_CreateSolution_vs2022.bat instead.
echo ================================================================
echo.

start "" "%BUNDLED_CMAKE_GUI%" -S"%ROOT%" -B"%SOLUTION_PATH%"
exit /b 0
