REM Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
REM Anyone interested is welcome to use and improve it.

@echo off
rem Bridge Export Tool setup: opens the installer window.
rem Uses the packed BridgeExportToolSetup.exe when present, otherwise a local Python with PySide6.
setlocal
set "HERE=%~dp0"
if exist "%HERE%installer\BridgeExportToolSetup.exe" (
    start "" "%HERE%installer\BridgeExportToolSetup.exe"
    exit /b 0
)
for %%P in (pyw.exe pythonw.exe) do (
    where %%P >nul 2>nul && (
        %%P -c "import PySide6" >nul 2>nul && (
            start "" %%P "%HERE%installer\bridge_export_installer.py"
            exit /b 0
        )
    )
)
echo Bridge Export Tool setup needs installer\BridgeExportToolSetup.exe or Python 3 with PySide6 (pip install PySide6).
pause
exit /b 1
