@echo off
REM Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
REM Anyone interested is welcome to use and improve it.

setlocal EnableExtensions EnableDelayedExpansion

REM =============================================================================
REM  Sandbox Startup Crash Test
REM
REM  The test repeatedly starts Sandbox.exe and watches the exact process ID.
REM  A normal cycle lasts WATCH_SECONDS, after which this script closes Sandbox
REM  and starts the next iteration.
REM
REM  The test stops immediately when one of these conditions is detected:
REM    - Sandbox exits before the normal cycle ends.
REM    - Windows Error Reporting opens for Sandbox.
REM
REM  On failure, the script writes the alert and status files, force-closes the
REM  watched Sandbox process if it is still alive, and stops the loop.
REM =============================================================================

set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"

set "SANDBOX_EXE=%ROOT%\bin\win_x64\Sandbox.exe"
set "SANDBOX_WORKDIR=%ROOT%"
set "PROJECT_PATH=%~2"

set "WATCH_SECONDS=35"

set "LOG_DIR=%ROOT%\sandbox_startup_loop_logs"
set "DUMP_DIR=%LOG_DIR%\dumps"
set "LOCAL_DUMPS_KEY=HKCU\Software\Microsoft\Windows\Windows Error Reporting\LocalDumps\Sandbox.exe"
set "EDITOR_LOG=%ROOT%\editor.log"
set "ERROR_LOG=%ROOT%\error.log"

for /f "usebackq delims=" %%D in (`powershell -NoProfile -Command "[Environment]::GetFolderPath('Desktop')"`) do set "DESKTOP_DIR=%%D"
if not defined DESKTOP_DIR set "DESKTOP_DIR=%USERPROFILE%\Desktop"

set "ALERT_FILE=%DESKTOP_DIR%\Sandbox_StartupLoop_CRASH_ALERT.txt"
set "STATUS_FILE=%DESKTOP_DIR%\Sandbox_StartupLoop_STATUS.txt"
set "STOP_FILE=%DESKTOP_DIR%\Sandbox_StartupLoop_STOP.txt"

if /i "%~1"=="RUN" goto prepare_test
if /i "%~1"=="STATUS" goto show_status
if /i "%~1"=="HELP" goto show_help
if /i "%~1"=="SELFTEST" goto self_test
if not "%~1"=="" goto show_help

:menu
cls
echo ================================================================
echo   Sandbox Startup Crash Test
echo ================================================================
echo.
echo   Sandbox : "%SANDBOX_EXE%"
echo   Project : "%PROJECT_PATH%"
echo   Cycle   : %WATCH_SECONDS% seconds
echo   Alert   : "%ALERT_FILE%"
echo   Status  : "%STATUS_FILE%"
echo.
echo   1. Start test
echo   Q. Quit
echo.
choice /c 1Q /n /m "Select [1,Q]: "
if errorlevel 2 exit /b 0
goto prepare_test

:prepare_test
if not exist "%SANDBOX_EXE%" (
	echo Sandbox.exe was not found:
	echo "%SANDBOX_EXE%"
	exit /b 2
)

if not exist "%LOG_DIR%" mkdir "%LOG_DIR%" >nul 2>&1
if not exist "%DUMP_DIR%" mkdir "%DUMP_DIR%" >nul 2>&1
if exist "%STOP_FILE%" del /q "%STOP_FILE%" >nul 2>&1

call :configure_dumps
call :timestamp SESSION_STAMP
set "SESSION_LOG=%LOG_DIR%\startup_loop_%SESSION_STAMP%.log"
set "ITERATION=0"
set "SANDBOX_PID="
set "FAILURE_COUNT=0"

> "%ALERT_FILE%" (
	echo Sandbox Startup Crash Test
	echo Started: %DATE% %TIME%
	echo Result: No crash detected yet.
	echo Session log: %SESSION_LOG%
)

call :write_status "STARTED" "The startup test is running"

> "%SESSION_LOG%" (
	echo Sandbox Startup Crash Test
	echo Started: %DATE% %TIME%
	echo Sandbox: %SANDBOX_EXE%
	echo Project: %PROJECT_PATH%
	echo Cycle seconds: %WATCH_SECONDS%
	echo Dump folder: %DUMP_DIR%
)

echo.
echo Test started. Press Q in this window to stop safely.
echo You can also create this file:
echo "%STOP_FILE%"
echo.

:test_loop
if exist "%STOP_FILE%" goto manual_stop

set /a ITERATION+=1
set "SANDBOX_PID="
call :capture_crash_log_baselines
call :timestamp EVENT_STAMP
echo [%EVENT_STAMP%] Iteration !ITERATION!: starting Sandbox.
echo [%EVENT_STAMP%] Iteration !ITERATION!: starting Sandbox.>>"%SESSION_LOG%"
call :write_status "STARTING" "Iteration !ITERATION!: starting Sandbox"

call :start_sandbox
if not defined SANDBOX_PID (
	set "FAILURE_REASON=Sandbox.exe could not be started"
	goto failure
)

echo Sandbox PID: !SANDBOX_PID!
echo Sandbox PID: !SANDBOX_PID!>>"%SESSION_LOG%"
call :watch_sandbox

if "!WATCH_RESULT!"=="STOP" goto manual_stop
if "!WATCH_RESULT!"=="FAILURE" (
	set "FAILURE_REASON=!WATCH_REASON!"
	goto failure
)

call :timestamp EVENT_STAMP
echo [%EVENT_STAMP%] Iteration !ITERATION!: normal cycle completed; closing PID !SANDBOX_PID!.
echo [%EVENT_STAMP%] Iteration !ITERATION!: normal cycle completed; closing PID !SANDBOX_PID!.>>"%SESSION_LOG%"
call :write_status "RESTARTING" "Normal cycle completed; closing PID !SANDBOX_PID!"
call :close_watched_sandbox
call :wait_seconds_with_stop 2
if "!WAIT_STOPPED!"=="1" goto manual_stop
goto test_loop

:failure
set /a FAILURE_COUNT+=1
call :timestamp EVENT_STAMP
echo.
echo [%EVENT_STAMP%] CRASH DETECTED: !FAILURE_REASON!
echo [%EVENT_STAMP%] CRASH DETECTED: !FAILURE_REASON!>>"%SESSION_LOG%"

> "%ALERT_FILE%" (
	echo Sandbox Startup Crash Detected
	echo Time: %DATE% %TIME%
	echo Iteration: !ITERATION!
	echo PID: !SANDBOX_PID!
	echo Reason: !FAILURE_REASON!
	echo Action: The watched Sandbox process was closed and the loop was stopped.
	echo Session log: %SESSION_LOG%
	echo Dump folder: %DUMP_DIR%
)

call :close_watched_sandbox
call :write_status "CRASH_STOPPED" "!FAILURE_REASON!"

echo.
echo The loop has stopped.
echo Alert: "%ALERT_FILE%"
echo Log: "%SESSION_LOG%"
echo Dumps: "%DUMP_DIR%"
echo.
echo This window will remain open. Press any key when you are finished reviewing the result.
pause >nul
exit /b 1

:manual_stop
call :timestamp EVENT_STAMP
echo [%EVENT_STAMP%] Manual stop requested.
if defined SESSION_LOG echo [%EVENT_STAMP%] Manual stop requested.>>"%SESSION_LOG%"
call :close_watched_sandbox
call :write_status "STOPPED" "Manual stop requested"
if exist "%STOP_FILE%" del /q "%STOP_FILE%" >nul 2>&1
echo Test stopped.
echo.
echo Press any key to close this window.
pause >nul
exit /b 0

:start_sandbox
set "SANDBOX_PID="
for /f "usebackq delims=" %%P in (`powershell -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; if(Test-Path -LiteralPath $env:PROJECT_PATH){$argument='-project ' + [char]34 + $env:PROJECT_PATH + [char]34; $process=Start-Process -FilePath $env:SANDBOX_EXE -WorkingDirectory $env:SANDBOX_WORKDIR -ArgumentList $argument -PassThru}else{$process=Start-Process -FilePath $env:SANDBOX_EXE -WorkingDirectory $env:SANDBOX_WORKDIR -PassThru}; $process.Id" 2^>nul`) do set "SANDBOX_PID=%%P"
exit /b 0

:watch_sandbox
set "WATCH_RESULT=OK"
set "WATCH_REASON=Normal cycle completed"
set /a WATCH_ELAPSED=0

:watch_tick
if exist "%STOP_FILE%" (
	set "WATCH_RESULT=STOP"
	exit /b 0
)

call :is_pid_running "!SANDBOX_PID!"
if "!PID_RUNNING!"=="0" (
	set "WATCH_RESULT=FAILURE"
	set "WATCH_REASON=Sandbox exited by itself before the %WATCH_SECONDS%-second cycle ended"
	exit /b 0
)

set "WERFAULT_FOUND=0"
for /f "usebackq delims=" %%R in (`powershell -NoProfile -ExecutionPolicy Bypass -Command "$target=$env:SANDBOX_PID; $found=$false; $items=Get-CimInstance Win32_Process -Filter ""Name='WerFault.exe'"" -ErrorAction SilentlyContinue; foreach($item in $items){$command=[string]$item.CommandLine; if($command.Contains($target)){$found=$true; break}}; if($found){'1'}else{'0'}" 2^>nul`) do set "WERFAULT_FOUND=%%R"
if "!WERFAULT_FOUND!"=="1" (
	set "WATCH_RESULT=FAILURE"
	set "WATCH_REASON=Windows Error Reporting detected a Sandbox crash"
	exit /b 0
)

call :check_new_crash_signatures
if "!CRASH_LOG_FOUND!"=="1" (
	set "WATCH_RESULT=FAILURE"
	set "WATCH_REASON=New CRITICAL EXCEPTION signature detected in the Sandbox crash log"
	exit /b 0
)

call :write_status "RUNNING" "Iteration !ITERATION!: PID !SANDBOX_PID!, !WATCH_ELAPSED!/%WATCH_SECONDS% seconds"
if !WATCH_ELAPSED! GEQ %WATCH_SECONDS% exit /b 0

call :wait_one_second
if "!USER_STOP!"=="1" (
	set "WATCH_RESULT=STOP"
	exit /b 0
)

:watch_continue
set /a WATCH_ELAPSED+=1
goto watch_tick

:is_pid_running
set "PID_RUNNING=0"
for /f "usebackq delims=" %%R in (`powershell -NoProfile -Command "$process=Get-Process -Id ([int]$env:SANDBOX_PID) -ErrorAction SilentlyContinue; if($null -eq $process){'0'}else{'1'}" 2^>nul`) do set "PID_RUNNING=%%R"
exit /b 0

:capture_crash_log_baselines
set "EDITOR_LOG_BASELINE=0"
set "ERROR_LOG_BASELINE=0"
for /f "usebackq delims=" %%L in (`powershell -NoProfile -Command "$item=Get-Item -LiteralPath $env:EDITOR_LOG -ErrorAction SilentlyContinue; if($null -eq $item){'0'}else{$item.Length}" 2^>nul`) do set "EDITOR_LOG_BASELINE=%%L"
for /f "usebackq delims=" %%L in (`powershell -NoProfile -Command "$item=Get-Item -LiteralPath $env:ERROR_LOG -ErrorAction SilentlyContinue; if($null -eq $item){'0'}else{$item.Length}" 2^>nul`) do set "ERROR_LOG_BASELINE=%%L"
exit /b 0

:check_new_crash_signatures
set "CRASH_LOG_FOUND=0"
set "CHECK_LOG_PATH=%EDITOR_LOG%"
set "CHECK_LOG_BASELINE=%EDITOR_LOG_BASELINE%"
call :check_one_crash_log
if "!CRASH_LOG_FOUND!"=="1" exit /b 0
set "CHECK_LOG_PATH=%ERROR_LOG%"
set "CHECK_LOG_BASELINE=%ERROR_LOG_BASELINE%"
call :check_one_crash_log
exit /b 0

:check_one_crash_log
for /f "usebackq delims=" %%R in (`powershell -NoProfile -ExecutionPolicy Bypass -Command "$path=$env:CHECK_LOG_PATH; if(-not (Test-Path -LiteralPath $path)){'0'; exit}; $item=Get-Item -LiteralPath $path; $baseline=[int64]$env:CHECK_LOG_BASELINE; if($item.Length -lt $baseline){$baseline=0}; $stream=[IO.File]::Open($path,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::ReadWrite); try{$null=$stream.Seek($baseline,[IO.SeekOrigin]::Begin); $reader=New-Object IO.StreamReader($stream); $text=$reader.ReadToEnd(); $critical=$text.IndexOf('<CRITICAL EXCEPTION>',[StringComparison]::OrdinalIgnoreCase) -ge 0; $code=$text.IndexOf('Exception Code:',[StringComparison]::OrdinalIgnoreCase) -ge 0; $access=$text.IndexOf('EXCEPTION_ACCESS_VIOLATION',[StringComparison]::OrdinalIgnoreCase) -ge 0; $stack=$text.IndexOf('[Crashed] Call Stack',[StringComparison]::OrdinalIgnoreCase) -ge 0; if($critical -and ($code -or $access -or $stack)){'1'}else{'0'}}finally{$stream.Dispose()}" 2^>nul`) do set "CRASH_LOG_FOUND=%%R"
exit /b 0

:close_watched_sandbox
if not defined SANDBOX_PID exit /b 0
call :is_pid_running "!SANDBOX_PID!"
if "!PID_RUNNING!"=="0" exit /b 0
taskkill /pid !SANDBOX_PID! /t >nul 2>&1
timeout /t 2 /nobreak >nul
call :is_pid_running "!SANDBOX_PID!"
if "!PID_RUNNING!"=="1" taskkill /pid !SANDBOX_PID! /t /f >nul 2>&1
exit /b 0

:wait_seconds_with_stop
set "WAIT_STOPPED=0"
set /a WAIT_REMAINING=%~1
:wait_seconds_tick
if exist "%STOP_FILE%" (
	set "WAIT_STOPPED=1"
	exit /b 0
)
if !WAIT_REMAINING! LEQ 0 exit /b 0
call :wait_one_second
if "!USER_STOP!"=="1" (
	set "WAIT_STOPPED=1"
	exit /b 0
)

:wait_continue
set /a WAIT_REMAINING-=1
goto wait_seconds_tick

:wait_one_second
set "USER_STOP=0"
if defined SELFTEST_MODE (
	powershell -NoProfile -Command "Start-Sleep -Seconds 1" >nul 2>&1
	exit /b 0
)
choice /c QX /n /t 1 /d X >nul
if errorlevel 2 exit /b 0
set "USER_STOP=1"
exit /b 0

:configure_dumps
reg add "%LOCAL_DUMPS_KEY%" /v DumpFolder /t REG_EXPAND_SZ /d "%DUMP_DIR%" /f >nul 2>&1
reg add "%LOCAL_DUMPS_KEY%" /v DumpCount /t REG_DWORD /d 20 /f >nul 2>&1
reg add "%LOCAL_DUMPS_KEY%" /v DumpType /t REG_DWORD /d 2 /f >nul 2>&1
exit /b 0

:write_status
> "%STATUS_FILE%" (
	echo Sandbox Startup Crash Test Status
	echo Time: %DATE% %TIME%
	echo State: %~1
	echo Detail: %~2
	echo Iteration: !ITERATION!
	echo PID: !SANDBOX_PID!
	echo Alert file: %ALERT_FILE%
	echo Session log: !SESSION_LOG!
	echo Dump folder: %DUMP_DIR%
	echo Stop file: %STOP_FILE%
)
exit /b 0

:timestamp
for /f "usebackq delims=" %%T in (`powershell -NoProfile -Command "Get-Date -Format 'yyyyMMdd_HHmmss'"`) do set "%~1=%%T"
exit /b 0

:show_status
echo Sandbox: "%SANDBOX_EXE%"
echo Project: "%PROJECT_PATH%"
echo Alert: "%ALERT_FILE%"
echo Status: "%STATUS_FILE%"
echo Stop: "%STOP_FILE%"
echo Dumps: "%DUMP_DIR%"
if exist "%SANDBOX_EXE%" (echo Sandbox.exe exists.) else (echo Sandbox.exe is missing.)
exit /b 0

:show_help
echo Usage:
echo   Sandbox_StartupLoop.bat
echo   Sandbox_StartupLoop.bat RUN
echo   Sandbox_StartupLoop.bat STATUS
exit /b 0

:self_test
if not exist "%LOG_DIR%" mkdir "%LOG_DIR%" >nul 2>&1
set "SELFTEST_MODE=1"
set "SELFTEST_STAGE=initialization"
set "STATUS_FILE=%ROOT%\Sandbox_StartupLoop_SELFTEST_STATUS.txt"
set "ITERATION=1"
set "SESSION_LOG=%ROOT%\Sandbox_StartupLoop_SELFTEST.log"
set "EDITOR_LOG=%ROOT%\Sandbox_StartupLoop_SELFTEST_editor.log"
set "ERROR_LOG=%ROOT%\Sandbox_StartupLoop_SELFTEST_error.log"
set "WATCH_SECONDS=1"

set "SELFTEST_STAGE=old crash signature exclusion"
powershell -NoProfile -Command "Set-Content -LiteralPath $env:EDITOR_LOG -Value @('<CRITICAL EXCEPTION>','Exception Code: 0xC0000005') -Encoding ASCII" >nul 2>&1
call :capture_crash_log_baselines
powershell -NoProfile -Command "Add-Content -LiteralPath $env:EDITOR_LOG -Value 'Normal editor warning' -Encoding ASCII" >nul 2>&1
call :check_new_crash_signatures
if not "!CRASH_LOG_FOUND!"=="0" goto self_test_failed

set "SELFTEST_STAGE=new strong crash signature detection"
powershell -NoProfile -Command "Add-Content -LiteralPath $env:EDITOR_LOG -Value @('<CRITICAL EXCEPTION>','Exception Code: 0xC0000005','EXCEPTION_ACCESS_VIOLATION') -Encoding ASCII" >nul 2>&1
call :check_new_crash_signatures
if not "!CRASH_LOG_FOUND!"=="1" goto self_test_failed

if exist "%EDITOR_LOG%" del /q "%EDITOR_LOG%" >nul 2>&1
if exist "%ERROR_LOG%" del /q "%ERROR_LOG%" >nul 2>&1
call :capture_crash_log_baselines

for /f "usebackq delims=" %%P in (`powershell -NoProfile -Command "$process=Start-Process -FilePath $env:ComSpec -ArgumentList '/d /c ping 127.0.0.1 -n 10' -WindowStyle Hidden -PassThru; $process.Id"`) do set "SANDBOX_PID=%%P"
if not defined SANDBOX_PID goto self_test_failed

set "SELFTEST_STAGE=running process detection"
call :is_pid_running "!SANDBOX_PID!"
if not "!PID_RUNNING!"=="1" goto self_test_failed

set "SELFTEST_STAGE=WerFault association"
set "WERFAULT_FOUND=0"
for /f "usebackq delims=" %%R in (`powershell -NoProfile -ExecutionPolicy Bypass -Command "$target=$env:SANDBOX_PID; $found=$false; $items=Get-CimInstance Win32_Process -Filter ""Name='WerFault.exe'"" -ErrorAction SilentlyContinue; foreach($item in $items){$command=[string]$item.CommandLine; if($command.Contains($target)){$found=$true; break}}; if($found){'1'}else{'0'}" 2^>nul`) do set "WERFAULT_FOUND=%%R"
if not "!WERFAULT_FOUND!"=="0" goto self_test_failed

set "SELFTEST_STAGE=normal watch cycle"
call :watch_sandbox
if not "!WATCH_RESULT!"=="OK" goto self_test_failed

set "SELFTEST_STAGE=unexpected exit detection"
powershell -NoProfile -Command "Start-Sleep -Seconds 10" >nul 2>&1
call :watch_sandbox
if not "!WATCH_RESULT!"=="FAILURE" goto self_test_failed

if exist "%STATUS_FILE%" del /q "%STATUS_FILE%" >nul 2>&1
if exist "%SESSION_LOG%" del /q "%SESSION_LOG%" >nul 2>&1
echo SELFTEST_OK
exit /b 0

:self_test_failed
if defined SANDBOX_PID taskkill /pid !SANDBOX_PID! /t /f >nul 2>&1
if exist "%STATUS_FILE%" del /q "%STATUS_FILE%" >nul 2>&1
if exist "%SESSION_LOG%" del /q "%SESSION_LOG%" >nul 2>&1
if exist "%EDITOR_LOG%" del /q "%EDITOR_LOG%" >nul 2>&1
if exist "%ERROR_LOG%" del /q "%ERROR_LOG%" >nul 2>&1
echo SELFTEST_FAILED: !SELFTEST_STAGE!
exit /b 1
