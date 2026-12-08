REM Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
REM Anyone interested is welcome to use and improve it.

:: =============================================================================
:: CRYENGINE 5.7.1 - CMake_CreateSolution_vs2022.bat
::
::  First run  : generates the solution, saves a log, shows a summary popup, then closes.
::  Second run : regenerates the solution silently and closes. No cmake-gui.
::               To change engine options, run CMake_Configure.bat instead.
::
::  To force a full re-generation: delete the solutions_cmake folder and run again.
::
::  -- FOR HUMAN USERS ----------------------------------------------------------
::    Double-click to generate or regenerate the solution at any time.
::
::  -- FOR AI ASSISTANTS --------------------------------------------------------
::    Run this file ONLY when new .cpp files or CMakeLists.txt were added/changed.
::    Do NOT run it for regular code edits to existing .cpp/.h files -- just
::    compile directly with CMake_Build.bat in that case.
::
::    This .bat always runs silently and exits automatically. No interaction needed.
::    After regenerating, compile with CMake_Build.bat as usual.
::
::    Exit codes:
::      0 = Solution generated/regenerated successfully
::      1 = CMake generation failed  (see solutions_cmake\cmake_generate.log)
::      2 = Missing tools (CMake, VS 2022)
::
::  -- NOTES --------------------------------------------------------------------
::    * To change engine options (enable/disable plugins, C#, etc.),
::      run CMake_Configure.bat. That is a manual user operation.
::
:: =============================================================================
@echo off
setlocal enabledelayedexpansion

set "ROOT=%~dp0."
set "SOLUTION_PATH=%~dp0solutions_cmake"
set "BUNDLED_CMAKE=%~dp0Tools\CMake\Win32\bin\cmake.exe"
set "BUNDLED_CMAKE_GUI=%~dp0Tools\CMake\Win32\bin\cmake-gui.exe"
set "TOOLCHAIN=Tools\CMake\toolchain\windows\WindowsPC-MSVC.cmake"
set "CMAKE_LOG=%SOLUTION_PATH%\cmake_generate.log"
set "ROOT_CMAKE_CACHE=%ROOT%\CMakeCache.txt"
set "ROOT_CMAKE_FILES=%ROOT%\CMakeFiles"
:: ---- User preferences ----
:: Set SILENT_OPEN=1 to skip the popup and open Visual Studio automatically.
set "SILENT_OPEN=1"
:: Set COUNTDOWN=1 to enable the auto-close countdown (10 s) on the popup.
set "COUNTDOWN=0"

:: ---- Validate bundled tools ----
if not exist "%BUNDLED_CMAKE%" (
    echo ERROR: Bundled CMake not found at:
    echo   %BUNDLED_CMAKE%
    echo.
    echo Make sure the Tools\CMake\Win32 SDK was downloaded.
    echo Run download_sdks.py or restore the Tools folder from the original source.
    pause & exit /b 1
)
if not exist "%BUNDLED_CMAKE_GUI%" (
    echo ERROR: Bundled cmake-gui not found at:
    echo   %BUNDLED_CMAKE_GUI%
    pause & exit /b 1
)

REM Code Modification - Windows Build Setup: Check the toolchain and prepare missing SDKs before using CMake or MSBuild.
set "VS2022_PATH="
for /f "tokens=1,* delims=|" %%I in ('powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0Tools\CMake\PrepareWindowsBuild.ps1" -EngineRoot "%~dp0."') do (set "VS2022_PATH=%%I" & set "MSVC_VER=%%J")
if not defined VS2022_PATH exit /b 2
REM End of Code Modification - Windows Build Setup

:: ---- Read engine version from Configure.cmake ----
set "ENGINE_VERSION=unknown"
for /f tokens^=2^ delims^=^" %%V in ('findstr /c:"set(VERSION " "%ROOT%\Tools\CMake\Configure.cmake" 2^>nul') do set "ENGINE_VERSION=%%V"

call :CLEAN_IN_SOURCE_CMAKE_CACHE

:: ---- Check if a solution already exists ----
mkdir "%SOLUTION_PATH%" >nul 2>&1
set "SLN_FILE="
for /f %%F in ('dir /b "%SOLUTION_PATH%\*.sln" 2^>nul') do set "SLN_FILE=%%F"

if defined SLN_FILE goto :REGEN

:: =============================================================
:: FIRST RUN -- solution does not exist, generate it
:: =============================================================
title CRYENGINE %ENGINE_VERSION% - Generating Solution...
echo ================================================================
echo  CryEngine %ENGINE_VERSION%  ^|  Visual Studio 2022  ^|  Win64
echo ================================================================
echo  VS 2022  : %VS2022_PATH%
echo  MSVC     : %MSVC_VER%
echo  Output   : %SOLUTION_PATH%
echo  Log      : %CMAKE_LOG%
echo ================================================================
echo.

call :CLEAN_STALE_SOLUTION_CACHE
set "TOOLSET_ARG="
if not exist "%SOLUTION_PATH%\CMakeCache.txt" set "TOOLSET_ARG=-T version=%MSVC_VER%"

:: ---- Run CMake via PowerShell Tee-Object (real-time output + saves log) ----
set "PS_CMAKE=%TEMP%\cry_cmake_%RANDOM%.ps1"
(
    echo Push-Location "%SOLUTION_PATH%"
    echo ^& "%BUNDLED_CMAKE%" -G "Visual Studio 17 2022" -A x64 %TOOLSET_ARG% -D CMAKE_GENERATOR_INSTANCE="%VS2022_PATH%" -D CMAKE_TOOLCHAIN_FILE="%ROOT%\%TOOLCHAIN%" -D CMAKE_SYSTEM_VERSION=10.0.20348.0 -D OPTION_SHADERCACHEGEN=ON "%ROOT%" 2^>^&1 ^| Tee-Object -FilePath "%CMAKE_LOG%"
    echo $ec = $LASTEXITCODE
    echo Pop-Location
    echo exit $ec
) > "%PS_CMAKE%"
powershell -NoProfile -ExecutionPolicy Bypass -File "%PS_CMAKE%"
set "CMAKE_ERROR=!errorlevel!"
del /q "%PS_CMAKE%" >nul 2>&1

if !CMAKE_ERROR! neq 0 (
    echo.
    echo ================================================================
    echo  ERROR: CMake generation failed.
    echo  Full log saved to: %CMAKE_LOG%
    echo ================================================================
    pause & exit /b 1
)

:: Pick up the generated .sln name (version is embedded in the filename)
for /f %%F in ('dir /b "%SOLUTION_PATH%\*.sln" 2^>nul') do set "SLN_FILE=%%F"

:: ---- Silent mode: skip popup, open VS directly ----
if "%SILENT_OPEN%"=="1" (
    start "" "%SOLUTION_PATH%\%SLN_FILE%"
    exit /b 0
)

:: ---- Show popup ----
set "PS_TMP=%TEMP%\cry_popup_%RANDOM%.ps1"
set "PS_COUNTDOWN=%COUNTDOWN%"
(
    echo Add-Type -AssemblyName System.Windows.Forms
    echo Add-Type -AssemblyName System.Drawing
    echo $sln       = '%SOLUTION_PATH%\%SLN_FILE%'
    echo $countdown = '%PS_COUNTDOWN%' -eq '1'
    echo $n         = 10
    echo $bg        = [System.Drawing.Color]::FromArgb^(45,45,48^)
    echo $btnBg     = [System.Drawing.Color]::FromArgb^(63,63,70^)
    echo $btnHover  = [System.Drawing.Color]::FromArgb^(85,85,92^)
    echo $fg        = [System.Drawing.Color]::FromArgb^(220,220,220^)
    echo $fgSub     = [System.Drawing.Color]::FromArgb^(150,150,150^)
    echo $accent    = [System.Drawing.Color]::FromArgb^(78,142,200^)
    echo $form = New-Object System.Windows.Forms.Form
    echo $form.Text            = 'CryEngine %ENGINE_VERSION%  -  Solution Ready'
    echo $form.ClientSize      = New-Object System.Drawing.Size^(500,218^)
    echo $form.StartPosition   = 'CenterScreen'
    echo $form.FormBorderStyle = 'FixedDialog'
    echo $form.MaximizeBox     = $false
    echo $form.MinimizeBox     = $false
    echo $form.TopMost         = $true
    echo $form.BackColor       = $bg
    echo $form.Font            = New-Object System.Drawing.Font^('Segoe UI',9^)
    echo $lbl = New-Object System.Windows.Forms.Label
    echo $lbl.Location  = New-Object System.Drawing.Point^(16,14^)
    echo $lbl.Size      = New-Object System.Drawing.Size^(468,110^)
    echo $lbl.ForeColor = $fg
    echo $lbl.Font      = New-Object System.Drawing.Font^('Consolas',8.5^)
    echo $lbl.Text      = "Solution generated successfully!`r`n`r`n  Location : %SOLUTION_PATH%`r`n  File     : %SLN_FILE%`r`n  Log      : %CMAKE_LOG%"
    echo $form.Controls.Add^($lbl^)
    echo $sep = New-Object System.Windows.Forms.Panel
    echo $sep.Location  = New-Object System.Drawing.Point^(0,132^)
    echo $sep.Size      = New-Object System.Drawing.Size^(500,1^)
    echo $sep.BackColor = [System.Drawing.Color]::FromArgb^(62,62,66^)
    echo $form.Controls.Add^($sep^)
    echo $tip = New-Object System.Windows.Forms.Label
    echo $tip.Location  = New-Object System.Drawing.Point^(16,138^)
    echo $tip.Size      = New-Object System.Drawing.Size^(468,24^)
    echo $tip.ForeColor = $fg
    echo $tip.Text      = 'Open the .bat again anytime to modify engine settings.'
    echo $form.Controls.Add^($tip^)
    echo $btnO = New-Object System.Windows.Forms.Button
    echo $btnO.Text      = 'Open in Visual Studio'
    echo $btnO.Location  = New-Object System.Drawing.Point^(110,178^)
    echo $btnO.Size      = New-Object System.Drawing.Size^(168,28^)
    echo $btnO.BackColor = $btnBg
    echo $btnO.ForeColor = $fg
    echo $btnO.FlatStyle = 'Flat'
    echo $btnO.FlatAppearance.BorderColor = $accent
    echo $btnO.FlatAppearance.MouseOverBackColor = $btnHover
    echo $btnO.Add_Click^({ Start-Process $sln; $form.Close^(^) }^)
    echo $form.Controls.Add^($btnO^)
    echo $btnC = New-Object System.Windows.Forms.Button
    echo $btnC.Text      = 'Close'
    echo $btnC.Location  = New-Object System.Drawing.Point^(286,178^)
    echo $btnC.Size      = New-Object System.Drawing.Size^(104,28^)
    echo $btnC.BackColor = $btnBg
    echo $btnC.ForeColor = $fg
    echo $btnC.FlatStyle = 'Flat'
    echo $btnC.FlatAppearance.BorderColor = [System.Drawing.Color]::FromArgb^(62,62,66^)
    echo $btnC.FlatAppearance.MouseOverBackColor = $btnHover
    echo $btnC.Add_Click^({ $form.Close^(^) }^)
    echo $form.Controls.Add^($btnC^)
    echo $form.CancelButton = $btnC
    echo if ^($countdown^) {
    echo     $t = New-Object System.Windows.Forms.Timer
    echo     $t.Interval = 1000
    echo     $t.Add_Tick^({
    echo         $script:n--
    echo         if ^($script:n -le 0^) { $t.Stop^(^); $form.Close^(^) }
    echo         else { $btnC.Text = "Close ($script:n)" }
    echo     }^)
    echo     $btnC.Text = "Close ($n)"
    echo     $t.Start^(^)
    echo }
    echo [void]$form.ShowDialog^(^)
) > "%PS_TMP%"
powershell -NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File "%PS_TMP%"
del /q "%PS_TMP%" >nul 2>&1
exit /b 0

:: =============================================================
:: SECOND RUN -- solution exists, regenerate silently and close
:: To change engine options, run CMake_Configure.bat instead.
:: =============================================================
:REGEN
title CRYENGINE %ENGINE_VERSION% - Regenerating Solution...
echo ================================================================
echo  CryEngine %ENGINE_VERSION%  ^|  Regenerating Solution
echo ================================================================
echo  Output   : %SOLUTION_PATH%
echo  Log      : %CMAKE_LOG%
echo ================================================================
echo.

call :CLEAN_STALE_SOLUTION_CACHE
set "TOOLSET_ARG="
if not exist "%SOLUTION_PATH%\CMakeCache.txt" set "TOOLSET_ARG=-T version=%MSVC_VER%"

set "PS_CMAKE=%TEMP%\cry_cmake_%RANDOM%.ps1"
(
    echo Push-Location "%SOLUTION_PATH%"
    echo ^& "%BUNDLED_CMAKE%" -G "Visual Studio 17 2022" -A x64 %TOOLSET_ARG% -D CMAKE_GENERATOR_INSTANCE="%VS2022_PATH%" -D CMAKE_TOOLCHAIN_FILE="%ROOT%\%TOOLCHAIN%" -D CMAKE_SYSTEM_VERSION=10.0.20348.0 -D OPTION_SHADERCACHEGEN=ON "%ROOT%" 2^>^&1 ^| Tee-Object -FilePath "%CMAKE_LOG%"
    echo $ec = $LASTEXITCODE
    echo Pop-Location
    echo exit $ec
) > "%PS_CMAKE%"
powershell -NoProfile -ExecutionPolicy Bypass -File "%PS_CMAKE%"
set "CMAKE_ERROR=!errorlevel!"
del /q "%PS_CMAKE%" >nul 2>&1

if !CMAKE_ERROR! neq 0 (
    echo.
    echo ================================================================
    echo  ERROR: CMake regeneration failed.
    echo  Full log saved to: %CMAKE_LOG%
    echo ================================================================
    pause & exit /b 1
)

echo.
echo ================================================================
echo  Solution regenerated successfully.
echo  Log: %CMAKE_LOG%
echo ================================================================
exit /b 0

:CLEAN_IN_SOURCE_CMAKE_CACHE
if exist "%ROOT_CMAKE_CACHE%" (
    echo Removing conflicting in-source CMakeCache from repo root...
    del /q "%ROOT_CMAKE_CACHE%"
)
if exist "%ROOT_CMAKE_FILES%" (
    echo Removing conflicting in-source CMakeFiles from repo root...
    rd /s /q "%ROOT_CMAKE_FILES%"
)
exit /b 0

:CLEAN_STALE_SOLUTION_CACHE
set "STALE=0"
set "CMAKE_SYSTEM_FILE="
if exist "%SOLUTION_PATH%\CMakeCache.txt" (
    findstr /i "Visual Studio 17 2022" "%SOLUTION_PATH%\CMakeCache.txt" >nul 2>&1
    if !errorlevel! neq 0 set "STALE=1"
)
for /r "%SOLUTION_PATH%\CMakeFiles" %%F in (CMakeSystem.cmake) do (
    if not defined CMAKE_SYSTEM_FILE set "CMAKE_SYSTEM_FILE=%%F"
)
if defined CMAKE_SYSTEM_FILE (
    findstr /i "10.0.20348.0" "!CMAKE_SYSTEM_FILE!" >nul 2>&1
    if !errorlevel! neq 0 set "STALE=1"
)
if "!STALE!"=="1" (
    echo Removing stale CMake cache from solutions_cmake ^(generator or SDK mismatch^)...
    if exist "%SOLUTION_PATH%\CMakeCache.txt" del /q "%SOLUTION_PATH%\CMakeCache.txt"
    if exist "%SOLUTION_PATH%\CMakeFiles" rd /s /q "%SOLUTION_PATH%\CMakeFiles"
    echo Done.
    echo.
)
exit /b 0
