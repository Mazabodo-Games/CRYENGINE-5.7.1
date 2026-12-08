@echo off
REM Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
REM Anyone interested is welcome to use and improve it.

setlocal enabledelayedexpansion
REM =============================================================================
REM  CryEngine 5.7.1  --  CMake_Build.bat
REM  Multi-functional build script for Visual Studio 2022 via MSBuild.
REM
REM  -- HUMAN USE ----------------------------------------------------------------
REM    Double-click this file, or run it without arguments, to open the interactive
REM    build menu.
REM
REM  -- COMMAND-LINE / CODE EDITING USE -----------------------------------------
REM    Use this existing script for builds. Do not create extra temporary .bat
REM    files for normal build or test steps.
REM
REM    For command-line builds, pass a target argument. This skips the interactive
REM    menu and keeps the build process predictable:
REM
REM        CMake_Build.bat <TARGET> [Profile|Release] [Build|Rebuild]
REM        CMake_Build.bat MULTI <TARGET...> [Profile|Release] [Build|Rebuild]
REM
REM    Common commands:
REM        CMake_Build.bat CryRenderD3D11 Profile Build
REM        CMake_Build.bat Shaders Profile Build
REM        CMake_Build.bat CrySystem Profile Build
REM        CMake_Build.bat CryGameSDK Profile Build
REM        CMake_Build.bat Sandbox Profile Build
REM        CMake_Build.bat WindowsLauncher Profile Build
REM        CMake_Build.bat ALL Profile Build
REM        CMake_Build.bat MULTI Cry3DEngine CryRenderD3D11 Shaders Profile Build
REM        CMake_Build.bat REGEN
REM
REM    Before each build or CMake regeneration, this script closes Sandbox.exe
REM    and GameLauncher.exe from this engine folder and waits for them to exit.
REM    If the editor was started with higher permissions, Windows can request
REM    elevation for the shutdown step. The build stops if the files stay locked.
REM
REM    If a code-editing assistant is using this project, it should:
REM      1. Read this header before compiling.
REM      2. Use this script with target arguments instead of opening the menu.
REM      3. Avoid creating duplicate build scripts.
REM      4. If manual action is required, stop and tell the user what is needed.
REM      5. After compiling, check these files when available:
REM            solutions_cmake\build_logs\last_build.log
REM            solutions_cmake\build_logs\last_errors.txt
REM
REM  -- TARGET QUICK REFERENCE ---------------------------------------------------
REM      CMake_Build.bat ALL               -> Build entire engine (ALL_BUILD)
REM      CMake_Build.bat Sandbox           -> Build Sandbox editor only
REM      CMake_Build.bat CryAction         -> Build CryAction.dll
REM      CMake_Build.bat CryAnimation      -> Build CryAnimation.dll
REM      CMake_Build.bat CryGameSDK        -> Build CryGameSDK.dll
REM      CMake_Build.bat CrySystem         -> Build CrySystem.dll
REM      CMake_Build.bat CryRenderD3D11    -> Build D3D11 renderer
REM      CMake_Build.bat RC                -> Build Resource Compiler
REM      CMake_Build.bat ProjectPackager   -> Build ProjectPackager Sandbox plugin
REM      CMake_Build.bat GameLauncher      -> Build WindowsLauncher.exe
REM      CMake_Build.bat Shaders           -> Build Shaders project
REM      CMake_Build.bat REGEN             -> Regenerate CMake solution
REM
REM    Optional second argument: configuration. Default is Profile.
REM      CMake_Build.bat CryAction Profile
REM      CMake_Build.bat ALL Release
REM
REM    Optional third argument: build mode. Default is Build.
REM      CMake_Build.bat CryAction Profile Rebuild
REM      CMake_Build.bat ALL Release Rebuild
REM
REM    Exit codes:
REM      0 = Build succeeded
REM      1 = Build failed  (see log in solutions_cmake\build_logs\)
REM      2 = Bad arguments / solution not found
REM
REM  -- LOGS ---------------------------------------------------------------------
REM    Every build saves a timestamped log to:
REM      solutions_cmake\build_logs\
REM
REM    Errors are extracted separately to a _ERRORS_ file in the same folder.
REM    Last build result is always copied to:
REM      solutions_cmake\build_logs\last_build.log
REM      solutions_cmake\build_logs\last_errors.txt
REM
REM  -- NOTES --------------------------------------------------------------------
REM    * For regular edits to existing .cpp/.h files, build the target above.
REM    * Only regenerate CMake when a new .cpp file, new target, or CMakeLists.txt
REM      change requires the Visual Studio solution to be updated:
REM        CMake_CreateSolution_vs2022.bat
REM      or:
REM        CMake_Build.bat REGEN
REM =============================================================================
:: NOTE: Do NOT add "chcp 65001" here.
::       It changes the CMD console font mid-session, altering the window appearance
::       during compilation. The script is English-only so chcp is not needed.

:: ---------- Windows Terminal auto-relaunch ------------------------------------
:: When launched by a human without arguments, open the interactive menu inside
:: Windows Terminal so the output is easier to scroll and read.
::
:: When launched with arguments, keep the current terminal/session. This makes
:: command-line builds predictable for tools and code-editing sessions.
if "%~1"=="" (
    if not defined WT_SESSION (
        where wt.exe >nul 2>&1
        if !ERRORLEVEL!==0 (
            wt.exe cmd.exe /k "%~f0"
            exit /b
        )
    )
)

:: ---------- Paths -------------------------------------------------------------
set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "SOLUTION_ROOT=%ROOT%\solutions_cmake"
set "SOLUTION_DIR=%SOLUTION_ROOT%"
set "LOG_DIR=%SOLUTION_ROOT%\build_logs"
set "BUNDLED_CMAKE=%ROOT%\Tools\CMake\Win32\bin\cmake.exe"
set "TOOLCHAIN=%ROOT%\Tools\CMake\toolchain\windows\WindowsPC-MSVC.cmake"

REM Code Modification - Windows Build Setup: Check the toolchain and prepare missing SDKs before using CMake or MSBuild.
set "VS2022_PATH="
for /f "tokens=1,* delims=|" %%I in ('powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0Tools\CMake\PrepareWindowsBuild.ps1" -EngineRoot "%~dp0."') do (set "VS2022_PATH=%%I" & set "MSVC_VER=%%J")
if not defined VS2022_PATH exit /b 2
REM End of Code Modification - Windows Build Setup
set "MSBUILD=%VS2022_PATH%\MSBuild\Current\Bin\MSBuild.exe"

:: ---------- Find .sln ---------------------------------------------------------
set "SLN="
set "_SLN_COUNT=0"
if exist "%SOLUTION_ROOT%\win64\CRYENGINE_Win64.sln" set "SLN=%SOLUTION_ROOT%\win64\CRYENGINE_Win64.sln"
if not defined SLN if exist "%SOLUTION_ROOT%\CRYENGINE_Win64.sln" set "SLN=%SOLUTION_ROOT%\CRYENGINE_Win64.sln"
if not defined SLN for /f "delims=" %%F in ('dir /s /b "%SOLUTION_ROOT%\CRYENGINE_*.sln" 2^>nul') do (
    set /a "_SLN_COUNT+=1"
    if not defined SLN set "SLN=%%F"
)
if not defined SLN (
    echo [ERROR] No .sln found in: %SOLUTION_ROOT%
    echo         Run CMake_CreateSolution_vs2022.bat first to generate the solution.
    if "%~1"=="" pause
    exit /b 2
)
for %%F in ("%SLN%") do set "_SLN_NAME=%%~nxF"
for %%F in ("%SLN%") do set "SOLUTION_DIR=%%~dpF"
if "%SOLUTION_DIR:~-1%"=="\" set "SOLUTION_DIR=%SOLUTION_DIR:~0,-1%"

:: ---------- Ensure log dir exists ---------------------------------------------
if not exist "%LOG_DIR%" mkdir "%LOG_DIR%"

:: ---------- Command-line mode: target argument provided? ----------------------
if not "%~1"=="" (
    set "_TARGET=%~1"
    if /i "!_TARGET!"=="MULTI" (
        call :BUILD_COMMAND_LINE_MULTI %*
        if errorlevel 2 exit /b 2
        if errorlevel 1 exit /b 1
        exit /b 0
    )
    set "_CFG=%~2"
    if "!_CFG!"=="" set "_CFG=Profile"
    if /i "!_CFG!" NEQ "Profile" (
    if /i "!_CFG!" NEQ "Release" (
        echo [ERROR] Invalid configuration: "!_CFG!"
        echo         Use: Profile or Release.
        exit /b 2
    ))
    set "_MODE=%~3"
    if "!_MODE!"=="" set "_MODE=Build"
    if /i "!_MODE!" NEQ "Build" (
    if /i "!_MODE!" NEQ "Rebuild" (
        echo [ERROR] Invalid mode: "!_MODE!"
        echo         Use: Build or Rebuild.
        exit /b 2
    ))
    call :NORMALIZE_TARGET "!_TARGET!"
    if errorlevel 1 (
        echo [ERROR] Invalid target: "!_TARGET!"
        exit /b 2
    )
    set "_TARGET=!_NORMALIZED_TARGET!"
    if /i "!_TARGET!"=="REGEN" (
        call :REGEN
        if errorlevel 2 exit /b 2
        if errorlevel 1 exit /b 1
        exit /b 0
    )
    call :BUILD "!_TARGET!" "!_CFG!" "!_MODE!"
    if errorlevel 2 exit /b 2
    if errorlevel 1 exit /b 1
    exit /b 0
)

:: =============================================================================
:: INTERACTIVE MENU (human mode)
:: =============================================================================
:MENU
cls
echo.
echo  +==============================================================+
echo  ^|          CryEngine 5.7.1  ^|  Build Menu                    ^|
echo  ^|          Solution: %_SLN_NAME%
echo  +--------------------------------------------------------------+
echo  ^|  Config:  [1] Profile (default)  [2] Release                        ^|
echo  ^|  Mode:    [1] Build (default)   [2] Rebuild  (clean + full recompile) ^|
echo  +--------------------------------------------------------------+
echo  ^|   FULL ENGINE                                                ^|
echo  ^|    [A]  ALL_BUILD  (entire engine -- ~10-12 min on modern CPU)   ^|
echo  +--------------------------------------------------------------+
echo  ^|   SANDBOX / EDITOR                                           ^|
echo  ^|    [B]  Sandbox                (editor executable)          ^|
echo  ^|    [C]  EditorCommon           (shared editor library)      ^|
echo  ^|    [D]  ProjectPackager        (packaging plugin)           ^|
echo  ^|    [E]  EditorAnimation        (animation plugin)           ^|
echo  ^|    [F]  EditorParticle         (particle editor plugin)     ^|
echo  +--------------------------------------------------------------+
echo  ^|   CORE ENGINE MODULES                                        ^|
echo  ^|    [G]  CryAction              (game logic framework)       ^|
echo  ^|    [H]  CryAnimation           (character animation)        ^|
echo  ^|    [I]  CrySystem              (core system)                ^|
echo  ^|    [J]  CryGameSDK             (game SDK)                   ^|
echo  ^|    [K]  Cry3DEngine            (3D engine / terrain)        ^|
echo  ^|    [L]  CryPhysics             (physics)                    ^|
echo  ^|    [M]  CryNetwork             (networking)                 ^|
echo  ^|    [N]  CryAISystem            (artificial intelligence)    ^|
echo  ^|    [O]  CryMovie               (cinematics / track view)    ^|
echo  ^|    [P]  CryScriptSystem        (Lua scripting)              ^|
echo  ^|    [1]  CryEntitySystem        (entity management system)   ^|
echo  +--------------------------------------------------------------+
echo  ^|   RENDERERS                                                  ^|
echo  ^|    [Q]  CryRenderD3D11         (DirectX 11)                 ^|
echo  ^|    [R]  CryRenderD3D12         (DirectX 12)                 ^|
echo  ^|    [S]  CryRenderOpenGL        (OpenGL)                     ^|
echo  +--------------------------------------------------------------+
echo  ^|   TOOLS / LAUNCHERS                                          ^|
echo  ^|    [T]  RC / ResourceCompiler  (asset pipeline tool)        ^|
echo  ^|    [U]  WindowsLauncher        (game exe)                   ^|
echo  ^|    [V]  Shaders                (shader compilation)         ^|
echo  ^|    [W]  LuaCompiler            (Lua compiler tool)          ^|
echo  +--------------------------------------------------------------+
echo  ^|    [X]  Open build_logs folder                               ^|
echo  ^|    [Z]  Regenerate CMake Solution (add new plugins)          ^|
echo  ^|    [0]  Exit                                                 ^|
echo  +==============================================================+
echo  ^|  Multiple builds: enter choices together, e.g. B J I or BJI   ^|
echo  +==============================================================+
echo.

set "CFG=Profile"
set /p "USER_CONFIG= Config choice ([1] Profile (default) / [2] Release, or Enter): "
if "%USER_CONFIG%"=="1" set "CFG=Profile"
if "%USER_CONFIG%"=="2" set "CFG=Release"

set "BUILD_MODE=Build"
set /p "USER_MODE= Mode ([1] Build (default) / [2] Rebuild, or Enter): "
if "%USER_MODE%"=="2" set "BUILD_MODE=Rebuild"

echo.
set /p "USER_CHOICE= Enter choice(s) (or Enter for ALL_BUILD): "

if "%USER_CHOICE%"=="" ( call :BUILD "ALL_BUILD" "%CFG%" "%BUILD_MODE%" & goto :AFTER_BUILD )
if /i "%USER_CHOICE%"=="0" exit /b 0
if /i "%USER_CHOICE%"=="X" ( start "" "%LOG_DIR%" & goto :MENU )
if /i "%USER_CHOICE%"=="Z" ( 
    call :REGEN 
    set "_BUILD_RESULT=!ERRORLEVEL!"
    goto :AFTER_BUILD 
)

call :BUILD_MENU_CHOICES "%USER_CHOICE%" "%CFG%" "%BUILD_MODE%"
set "_BUILD_RESULT=!ERRORLEVEL!"
if !_BUILD_RESULT!==2 (
    echo [!] Invalid choice. Try again.
    timeout /t 1 /nobreak >nul
    goto :MENU
)
goto :AFTER_BUILD

:AFTER_BUILD
echo.
if defined _LAST_LOG echo  Build log  : %_LAST_LOG%
if defined _LAST_ERR echo  Error log  : %_LAST_ERR%
echo.
set "_AGAIN="
set /p "_AGAIN= Build another target? (Y/N): "
if /i "%_AGAIN%"=="Y" goto :MENU
exit /b %_BUILD_RESULT%

:: =============================================================================
:: :BUILD_MENU_CHOICES -- Builds one or more interactive menu selections.
::   %1 = menu choices, with or without separators (for example "B J I" or "BJI")
::   %2 = configuration (Profile / Release)
::   %3 = build mode (Build / Rebuild)
:: =============================================================================
:BUILD_MENU_CHOICES
set "_CHOICES=%~1"
set "_CHOICE_CFG=%~2"
set "_CHOICE_MODE=%~3"
set "_CHOICES=%_CHOICES: =%"
set "_CHOICES=%_CHOICES:,=%"
set "_CHOICES=%_CHOICES:;=%"
set "_BUILD_RESULT=0"

if not defined _CHOICES exit /b 2

:BUILD_MENU_CHOICES_LOOP
if not defined _CHOICES exit /b %_BUILD_RESULT%
set "_CHOICE=!_CHOICES:~0,1!"
set "_CHOICES=!_CHOICES:~1!"
call :TARGET_FROM_MENU_CHOICE "!_CHOICE!"
if errorlevel 1 exit /b 2

echo.
echo   Queued choice !_CHOICE!: !_MENU_TARGET!
call :BUILD "!_MENU_TARGET!" "%_CHOICE_CFG%" "%_CHOICE_MODE%"
set "_BUILD_RESULT=!ERRORLEVEL!"
if not "!_BUILD_RESULT!"=="0" exit /b !_BUILD_RESULT!
goto :BUILD_MENU_CHOICES_LOOP

:: =============================================================================
:: :BUILD_TARGET_LIST -- Builds normalized targets separated by pipe characters.
::   %1 = target list (for example "Cry3DEngine|CryRenderD3D11|Shaders")
::   %2 = configuration (Profile / Release)
::   %3 = build mode (Build / Rebuild)
:: =============================================================================
:BUILD_TARGET_LIST
set "_TARGET_LIST=%~1"
set "_LIST_CFG=%~2"
set "_LIST_MODE=%~3"
set "_BUILD_RESULT=0"

:BUILD_TARGET_LIST_LOOP
if not defined _TARGET_LIST exit /b %_BUILD_RESULT%
for /f "tokens=1* delims=|" %%A in ("!_TARGET_LIST!") do (
    set "_NEXT_TARGET=%%A"
    set "_TARGET_LIST=%%B"
)

echo.
echo   Queued target: !_NEXT_TARGET!
call :BUILD "!_NEXT_TARGET!" "%_LIST_CFG%" "%_LIST_MODE%"
set "_BUILD_RESULT=!ERRORLEVEL!"
if not "!_BUILD_RESULT!"=="0" exit /b !_BUILD_RESULT!
goto :BUILD_TARGET_LIST_LOOP

:: =============================================================================
:: :TARGET_FROM_MENU_CHOICE -- Converts one menu key into an MSBuild target.
::   %1 = one menu key
:: =============================================================================
:TARGET_FROM_MENU_CHOICE
set "_MENU_TARGET="
if /i "%~1"=="A" set "_MENU_TARGET=ALL_BUILD"
if /i "%~1"=="B" set "_MENU_TARGET=Sandbox"
if /i "%~1"=="C" set "_MENU_TARGET=EditorCommon"
if /i "%~1"=="D" set "_MENU_TARGET=ProjectPackager"
if /i "%~1"=="E" set "_MENU_TARGET=EditorAnimation"
if /i "%~1"=="F" set "_MENU_TARGET=EditorParticle"
if /i "%~1"=="G" set "_MENU_TARGET=CryAction"
if /i "%~1"=="H" set "_MENU_TARGET=CryAnimation"
if /i "%~1"=="I" set "_MENU_TARGET=CrySystem"
if /i "%~1"=="J" set "_MENU_TARGET=CryGameSDK"
if /i "%~1"=="K" set "_MENU_TARGET=Cry3DEngine"
if /i "%~1"=="L" set "_MENU_TARGET=CryPhysics"
if /i "%~1"=="M" set "_MENU_TARGET=CryNetwork"
if /i "%~1"=="N" set "_MENU_TARGET=CryAISystem"
if /i "%~1"=="O" set "_MENU_TARGET=CryMovie"
if /i "%~1"=="P" set "_MENU_TARGET=CryScriptSystem"
if /i "%~1"=="1" set "_MENU_TARGET=CryEntitySystem"
if /i "%~1"=="Q" set "_MENU_TARGET=CryRenderD3D11"
if /i "%~1"=="R" set "_MENU_TARGET=CryRenderD3D12"
if /i "%~1"=="S" set "_MENU_TARGET=CryRenderOpenGL"
if /i "%~1"=="T" set "_MENU_TARGET=RC"
if /i "%~1"=="U" set "_MENU_TARGET=WindowsLauncher"
if /i "%~1"=="V" set "_MENU_TARGET=Shaders"
if /i "%~1"=="W" set "_MENU_TARGET=LuaCompiler"
if not defined _MENU_TARGET exit /b 1
exit /b 0

:: =============================================================================
:: :NORMALIZE_TARGET -- Applies command-line target aliases.
::   %1 = command-line target name
:: =============================================================================
:NORMALIZE_TARGET
set "_NORMALIZED_TARGET=%~1"
if /i "%~1"=="ALL"          set "_NORMALIZED_TARGET=ALL_BUILD"
if /i "%~1"=="GameLauncher" set "_NORMALIZED_TARGET=WindowsLauncher"
if /i "%~1"=="GameSDK"      set "_NORMALIZED_TARGET=CryGameSDK"
if not defined _NORMALIZED_TARGET exit /b 1
exit /b 0

:: =============================================================================
:: :BUILD_COMMAND_LINE_MULTI -- Builds multiple command-line targets in one run.
::   Usage: CMake_Build.bat MULTI <TARGET...> [Profile|Release] [Build|Rebuild]
:: =============================================================================
:BUILD_COMMAND_LINE_MULTI
shift
set "_MULTI_TARGETS="
set "_MULTI_CFG=Profile"
set "_MULTI_MODE=Build"

:MULTI_ARG_LOOP
if "%~1"=="" goto :MULTI_ARG_RUN
if /i "%~1"=="Profile" (
    set "_MULTI_CFG=Profile"
    shift
    goto :MULTI_ARG_LOOP
)
if /i "%~1"=="Release" (
    set "_MULTI_CFG=Release"
    shift
    goto :MULTI_ARG_LOOP
)
if /i "%~1"=="Build" (
    set "_MULTI_MODE=Build"
    shift
    goto :MULTI_ARG_LOOP
)
if /i "%~1"=="Rebuild" (
    set "_MULTI_MODE=Rebuild"
    shift
    goto :MULTI_ARG_LOOP
)

call :NORMALIZE_TARGET "%~1"
if errorlevel 1 (
    echo [ERROR] Invalid target in MULTI command: "%~1"
    exit /b 2
)
if /i "!_NORMALIZED_TARGET!"=="REGEN" (
    echo [ERROR] REGEN cannot be combined with MULTI. Run CMake_Build.bat REGEN separately.
    exit /b 2
)
if defined _MULTI_TARGETS (
    set "_MULTI_TARGETS=!_MULTI_TARGETS!|!_NORMALIZED_TARGET!"
) else (
    set "_MULTI_TARGETS=!_NORMALIZED_TARGET!"
)
shift
goto :MULTI_ARG_LOOP

:MULTI_ARG_RUN
if not defined _MULTI_TARGETS (
    echo [ERROR] MULTI requires at least one target.
    echo         Use: CMake_Build.bat MULTI ^<TARGET...^> [Profile^|Release] [Build^|Rebuild]
    exit /b 2
)
set "_TARGET_LIST=!_MULTI_TARGETS!"
set "_LIST_CFG=!_MULTI_CFG!"
set "_LIST_MODE=!_MULTI_MODE!"
set "_BUILD_RESULT=0"

:MULTI_BUILD_TARGET_LOOP
if not defined _TARGET_LIST exit /b !_BUILD_RESULT!
for /f "tokens=1* delims=|" %%A in ("!_TARGET_LIST!") do (
    set "_NEXT_TARGET=%%A"
    set "_TARGET_LIST=%%B"
)

echo.
echo   Queued target: !_NEXT_TARGET!
call :BUILD "!_NEXT_TARGET!" "!_LIST_CFG!" "!_LIST_MODE!"
set "_BUILD_RESULT=!ERRORLEVEL!"
if not "!_BUILD_RESULT!"=="0" exit /b !_BUILD_RESULT!
goto :MULTI_BUILD_TARGET_LOOP

:: =============================================================================
:: :BUILD  --  Runs MSBuild for a given target + config, saves log
::   %1 = MSBuild target name (e.g. "CryAction", "ALL_BUILD")
::   %2 = configuration (Profile / Release)
:: =============================================================================
:BUILD
set "_T=%~1"
set "_C=%~2"
set "_M=%~3"
if "!_M!"=="" set "_M=Build"
set "_BUILD_RESULT=0"

REM Timestamp for log filename using PowerShell (locale-safe)
for /f %%T in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd_HHmm"') do set "_STAMP=%%T"

set "_LOGFILE=%LOG_DIR%\%_STAMP%_%_T%_%_C%.log"
set "_ERRFILE=%LOG_DIR%\%_STAMP%_%_T%_%_C%_ERRORS.txt"
set "_LAST_LOG=%_LOGFILE%"
set "_LAST_ERR=%_ERRFILE%"

echo.
echo ================================================================
echo   Building:      %_T%
echo   Configuration: %_C%
echo   Mode:          %_M%
echo   Log file:      %_LOGFILE%
echo ================================================================
echo.

REM For ALL_BUILD: use the solution. For specific targets: find the .vcxproj and build it directly.
set "_VCXPROJ="
if /i "%_T%"=="ALL_BUILD" (
    set "_MSBUILD_TARGET=%SLN%"
) else (
    set "_COUNT=0"
    for /f "delims=" %%F in ('dir /s /b "%SOLUTION_DIR%\%_T%.vcxproj" 2^>nul') do (
        set /a "_COUNT+=1"
        if not defined _VCXPROJ set "_VCXPROJ=%%F"
    )
    if !_COUNT! GTR 1 (
        echo [WARNING] Multiple .vcxproj found for "%_T%". Using the first:
        echo         !_VCXPROJ!
    )
    if defined _VCXPROJ (
        set "_MSBUILD_TARGET=!_VCXPROJ!"
        echo   Project file: !_VCXPROJ!
    ) else (
        echo [ERROR] Could not find %_T%.vcxproj in solution directory.
        echo         Check target name or run CMake_Build.bat ALL for full build.
        set "_BUILD_RESULT=2"
        exit /b 2
    )
)

set "_BUILD_START=%TIME%"
for /f %%A in ('powershell -NoProfile -Command "[Math]::Max(1, [Environment]::ProcessorCount - 1)"') do set "_CORES=%%A"
REM Code Modification - Engine Build Preflight: Never start MSBuild while this engine's binaries are in use.
call :CLOSE_LOCKING_PROCESSES "!_T!"
if errorlevel 1 (
    set "_BUILD_RESULT=1"
    exit /b 1
)
REM End of Code Modification - Engine Build Preflight
:: NOTE: /tl:off disables MSBuild's Terminal Logger which uses ANSI escape codes
::       and alters the CMD window appearance (colors, rewritten lines) during build.
"%MSBUILD%" "!_MSBUILD_TARGET!" /t:!_M! /p:Configuration="%_C%" /p:Platform=x64 /p:VCToolsVersion="%MSVC_VER%" /m:!_CORES! /nologo /v:minimal /tl:off /flp:LogFile="%_LOGFILE%";Verbosity=normal;Encoding=UTF-8 /consoleloggerparameters:Summary;ForceNoAlign
set "_BUILD_RESULT=!ERRORLEVEL!"
set "_BUILD_END=%TIME%"

REM Extract only errors and warnings into a clean file
(
    echo Build: %_T%  [%_C%]  %_STAMP%
    echo Solution: %SLN%
    echo.
    findstr /r /c:"error C[0-9]" /c:"error LNK" /c:"fatal error" /c:"error MSB" /c:"error :" "%_LOGFILE%" 2>nul
    echo.
    findstr /r /c:"warning C[0-9]" "%_LOGFILE%" 2>nul
) > "%_ERRFILE%"
REM NOTE: If the build failed because a .dll or .exe could not be replaced,
REM Sandbox.exe or GameLauncher.exe may still be running and locking the file.
REM Close the running program first, then retry the same build command.

REM Mirror to "last" files for quick access after each build
copy /y "%_LOGFILE%" "%LOG_DIR%\last_build.log" >nul 2>&1
copy /y "%_ERRFILE%" "%LOG_DIR%\last_errors.txt" >nul 2>&1

echo.
if !_BUILD_RESULT!==0 (
    echo ================================================================
    echo   BUILD SUCCEEDED: %_T%  [%_C%]
    echo   START  : %_BUILD_START%
    echo   END    : %_BUILD_END%
    echo ================================================================
    powershell -c "[console]::beep(500,400)"
) else (
    echo ================================================================
    echo   BUILD FAILED: %_T%  [%_C%]
    echo   Full log  : %_LOGFILE%
    echo   Errors    : %_ERRFILE%
    echo   START  : %_BUILD_START%
    echo   END    : %_BUILD_END%
    echo ================================================================
    echo.
    echo   --- First errors ---
    findstr /i " error " "%_LOGFILE%" 2>nul | findstr /v " 0 Error(s)"
    powershell -c "[console]::beep(300,800)"
    
    REM NOTE: If the build failed due to file locking (Access Denied), close
    REM Sandbox.exe or GameLauncher.exe first, then retry the same command.
)
echo.
exit /b !_BUILD_RESULT!

:: =============================================================================
:: :CLOSE_LOCKING_PROCESSES -- Closes processes that can lock this build output.
:: =============================================================================
:CLOSE_LOCKING_PROCESSES
echo   Checking for running processes that can lock this engine build...
REM Code Modification - Engine Build Preflight: Verify process exit and target availability, including elevated editors.
powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%ROOT%\Tools\CMake\CloseEngineBuildProcesses.ps1" -EngineRoot "%ROOT%" -Target "%~1"
exit /b %ERRORLEVEL%
REM End of Code Modification - Engine Build Preflight

:: =============================================================================
:: :REGEN  --  Re-runs CMake to regenerate the solution (add new plugins, etc.)
:: =============================================================================
:REGEN
if not exist "%BUNDLED_CMAKE%" (
    echo [ERROR] CMake not found at:
    echo         %BUNDLED_CMAKE%
    echo         Make sure the CryEngine Tools folder is present.
    exit /b 2
)
if not exist "%TOOLCHAIN%" (
    echo [ERROR] Toolchain not found at:
    echo         %TOOLCHAIN%
    exit /b 2
)
echo.
echo ================================================================
echo   Regenerating CMake solution (updating with new targets)...
echo   Solution dir: %SOLUTION_DIR%
echo ================================================================
echo.

REM Code Modification - Engine Build Preflight: Do not regenerate while this installation is still in use.
call :CLOSE_LOCKING_PROCESSES "REGEN"
if errorlevel 1 (
    set "_REGEN_RESULT=1"
    exit /b 1
)
REM End of Code Modification - Engine Build Preflight

for /f %%T in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd_HHmm"') do set "_REGEN_STAMP=%%T"
set "REGEN_LOG=%LOG_DIR%\%_REGEN_STAMP%_cmake_regen.log"

if not defined WIN_SDK_VER set "WIN_SDK_VER=10.0.20348.0"
powershell -NoProfile -NonInteractive -Command "& { & '%BUNDLED_CMAKE%' -G 'Visual Studio 17 2022' -A x64 -D CMAKE_GENERATOR_INSTANCE='%VS2022_PATH%' -D CMAKE_TOOLCHAIN_FILE='%TOOLCHAIN%' -D CMAKE_SYSTEM_VERSION='%WIN_SDK_VER%' -D OPTION_SHADERCACHEGEN=ON -S '%ROOT%' -B '%SOLUTION_DIR%' 2>&1 | Tee-Object -FilePath '%REGEN_LOG%'; exit $LASTEXITCODE }"

set "_REGEN_RESULT=!ERRORLEVEL!"
if !_REGEN_RESULT!==0 (
    echo.
    echo   [OK] Solution regenerated successfully.
    echo        Log: %REGEN_LOG%
    copy /y "%REGEN_LOG%" "%LOG_DIR%\last_cmake_regen.log" >nul 2>&1
) else (
    echo.
    echo   [FAILED] CMake regeneration failed.
    echo            Log: %REGEN_LOG%
)
echo.
exit /b !_REGEN_RESULT!
