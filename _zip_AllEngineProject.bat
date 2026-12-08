@echo off
REM Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
REM Anyone interested is welcome to use and improve it.

setlocal EnableExtensions EnableDelayedExpansion

set "DST_DIR=E:\"
set "SCRIPT=%TEMP%\_zip_engine.ps1"

:: Code Modification - Archive Name Selector: Use a stable custom name by default while preserving folder-based naming as an option.
set "USE_FOLDER_NAME=0"
set "CUSTOM_ARCHIVE_NAME=Code 5.7.1"
:: End of Code Modification - Archive Name Selector

echo === Engine Project Zip ===
echo Destination directory: %DST_DIR%
echo.

:: Code Modification - Engine Export Menu: Present every available operation as a clear numbered option.
echo Option 1 - Create only the engine ZIP without Code\SDKs.
echo Option 2 - Sync E:\CRYENGINE-5.7.1-Custom with Code\SDKs and the original GameSDK.
echo Option 3 - Create the engine ZIP and a separate Code\SDKs ZIP.
echo Option 4 - Create only the Code\SDKs ZIP.
echo.
choice /C 1234 /N /M "Choose an option [1-4]: "
:: End of Code Modification - Engine Export Menu

:: Code Modification - SDK Archive Selector: Keep SDKs in a separate optional timestamped archive.
set "SELECTED_OPTION=%errorlevel%"
if "%SELECTED_OPTION%"=="2" goto CREATE_CUSTOM_ENGINE
set "CREATE_MAIN_ZIP=false"
set "CREATE_SDK_ZIP=false"
if "%SELECTED_OPTION%"=="1" set "CREATE_MAIN_ZIP=true"
if "%SELECTED_OPTION%"=="3" (
    set "CREATE_MAIN_ZIP=true"
    set "CREATE_SDK_ZIP=true"
)
if "%SELECTED_OPTION%"=="4" set "CREATE_SDK_ZIP=true"
echo.
:: End of Code Modification - SDK Archive Selector

:: Write PowerShell helper to temp file
echo Add-Type -Assembly System.IO.Compression.FileSystem                                               > "%SCRIPT%"
echo # Code Modification - Portable Engine Archive: Resolve the engine root from this batch file and exclude bundled SDK files. >> "%SCRIPT%"
echo $base = [System.IO.Path]::GetFullPath('%~dp0').TrimEnd([System.IO.Path]::DirectorySeparatorChar)  >> "%SCRIPT%"
echo # Code Modification - Archive Name Selector: Select the folder name only when explicitly enabled. >> "%SCRIPT%"
echo $useFolderName = ('%USE_FOLDER_NAME%' -eq '1')                                                   >> "%SCRIPT%"
echo $engineName = if ($useFolderName) { Split-Path $base -Leaf } else { '%CUSTOM_ARCHIVE_NAME%' }    >> "%SCRIPT%"
echo # End of Code Modification - Archive Name Selector                                               >> "%SCRIPT%"
echo $archiveStamp = Get-Date -Format 'dd-MM-yyyy_HH-mm'                                              >> "%SCRIPT%"
echo $archiveTag = $archiveStamp                                                                       >> "%SCRIPT%"
echo $archiveIndex = 1                                                                                 >> "%SCRIPT%"
echo $dst = Join-Path '%DST_DIR%' ($engineName + '_' + $archiveTag + '.zip')                           >> "%SCRIPT%"
echo $sdkDstCandidate = Join-Path '%DST_DIR%' ($engineName + '_SDK_' + $archiveTag + '.zip')           >> "%SCRIPT%"
echo $createMainZip = $%CREATE_MAIN_ZIP%                                                              >> "%SCRIPT%"
echo $createSdkZip = $%CREATE_SDK_ZIP%                                                                >> "%SCRIPT%"
echo while (($createMainZip -and (Test-Path $dst)) -or ($createSdkZip -and (Test-Path $sdkDstCandidate))) { >> "%SCRIPT%"
echo     $archiveIndex++                                                                               >> "%SCRIPT%"
echo     $archiveTag = $archiveStamp + '_' + $archiveIndex                                            >> "%SCRIPT%"
echo     $dst = Join-Path '%DST_DIR%' ($engineName + '_' + $archiveTag + '.zip')                       >> "%SCRIPT%"
echo     $sdkDstCandidate = Join-Path '%DST_DIR%' ($engineName + '_SDK_' + $archiveTag + '.zip')       >> "%SCRIPT%"
echo }                                                                                                 >> "%SCRIPT%"
echo $excludedRoot = [System.IO.Path]::GetFullPath((Join-Path $base 'Code\SDKs')).TrimEnd([System.IO.Path]::DirectorySeparatorChar) >> "%SCRIPT%"
echo $items = @(                                                                                       >> "%SCRIPT%"
echo     (Join-Path $base 'Code'),                                                                    >> "%SCRIPT%"
echo     (Join-Path $base 'Editor'),                                                                  >> "%SCRIPT%"
echo     (Join-Path $base 'Engine'),                                                                  >> "%SCRIPT%"
echo     (Join-Path $base 'Tools'),                                                                   >> "%SCRIPT%"
echo     (Join-Path $base 'CMakeLists.txt'),                                                          >> "%SCRIPT%"
echo     (Join-Path $base 'CMakeSettings.json'),                                                      >> "%SCRIPT%"
echo     (Join-Path $base 'CMake_CreateSolution_vs2022.bat'),                                         >> "%SCRIPT%"
echo     (Join-Path $base 'CMake_Configure.bat'),                                                     >> "%SCRIPT%"
echo     (Join-Path $base 'CMake_Build.bat'),                                                         >> "%SCRIPT%"
echo     (Join-Path $base '_zip_AllEngineProject.bat')                                                >> "%SCRIPT%"
echo )                                                                                                 >> "%SCRIPT%"
echo $lvl  = [System.IO.Compression.CompressionLevel]::Fastest                                        >> "%SCRIPT%"
echo $ext  = [System.IO.Compression.ZipFileExtensions]                                                >> "%SCRIPT%"
echo if ($createMainZip) {                                                                             >> "%SCRIPT%"
echo     Write-Host 'Scanning engine files...'                                                        >> "%SCRIPT%"
echo     $allFiles = @()                                                                               >> "%SCRIPT%"
echo     foreach ($item in $items) {                                                                   >> "%SCRIPT%"
echo         if (Test-Path $item -PathType Container) {                                                >> "%SCRIPT%"
echo             $allFiles += Get-ChildItem -Path $item -Recurse -File ^| Where-Object {               >> "%SCRIPT%"
echo                 -not $_.FullName.StartsWith($excludedRoot + [System.IO.Path]::DirectorySeparatorChar, [System.StringComparison]::OrdinalIgnoreCase) >> "%SCRIPT%"
echo             }                                                                                     >> "%SCRIPT%"
echo         } else {                                                                                  >> "%SCRIPT%"
echo             $allFiles += Get-Item $item                                                           >> "%SCRIPT%"
echo         }                                                                                         >> "%SCRIPT%"
echo     }                                                                                             >> "%SCRIPT%"
echo     # End of Code Modification - Portable Engine Archive                                         >> "%SCRIPT%"
echo     $total = $allFiles.Count                                                                      >> "%SCRIPT%"
echo     Write-Host "Found $total files. Creating engine ZIP..."                                       >> "%SCRIPT%"
echo     $zip = [System.IO.Compression.ZipFile]::Open($dst, 'Create')                                 >> "%SCRIPT%"
echo     $i = 0; $prevPct = -1                                                                         >> "%SCRIPT%"
echo     foreach ($f in $allFiles) {                                                                   >> "%SCRIPT%"
echo         $i++                                                                                      >> "%SCRIPT%"
echo         $rel = $f.FullName.Substring($base.Length + 1)                                           >> "%SCRIPT%"
echo         $ext::CreateEntryFromFile($zip, $f.FullName, $rel, $lvl) ^| Out-Null                     >> "%SCRIPT%"
echo         $pct = [int]($i * 100 / $total)                                                          >> "%SCRIPT%"
echo         if ($pct -ne $prevPct) {                                                                  >> "%SCRIPT%"
echo             Write-Host ("  [" + $i + " / " + $total + "]  " + $pct + "%%")                      >> "%SCRIPT%"
echo             $prevPct = $pct                                                                       >> "%SCRIPT%"
echo         }                                                                                         >> "%SCRIPT%"
echo     }                                                                                             >> "%SCRIPT%"
echo     $zip.Dispose()                                                                                >> "%SCRIPT%"
echo     $sz = [math]::Round((Get-Item $dst).Length / 1MB, 1)                                         >> "%SCRIPT%"
echo     Write-Host "Done: $dst  ($sz MB)"                                                            >> "%SCRIPT%"
echo }                                                                                                 >> "%SCRIPT%"
echo if ($createSdkZip) {                                                                              >> "%SCRIPT%"
echo     # Code Modification - Separate SDK Archive: Give every SDK archive an engine-folder name and unique timestamp. >> "%SCRIPT%"
echo     $sdkDst = $sdkDstCandidate                                                                    >> "%SCRIPT%"
echo     Write-Host 'Scanning Code\SDKs files...'                                                     >> "%SCRIPT%"
echo     $sdkFiles = @(Get-ChildItem -Path $excludedRoot -Recurse -File)                               >> "%SCRIPT%"
echo     Write-Host ("Found " + $sdkFiles.Count + " SDK files. Creating separate ZIP...")             >> "%SCRIPT%"
echo     $sdkZip = [System.IO.Compression.ZipFile]::Open($sdkDst, 'Create')                            >> "%SCRIPT%"
echo     foreach ($sdkFile in $sdkFiles) {                                                             >> "%SCRIPT%"
echo         $sdkRelativePath = $sdkFile.FullName.Substring($base.Length + 1)                          >> "%SCRIPT%"
echo         $ext::CreateEntryFromFile($sdkZip, $sdkFile.FullName, $sdkRelativePath, $lvl) ^| Out-Null >> "%SCRIPT%"
echo     }                                                                                             >> "%SCRIPT%"
echo     $sdkZip.Dispose()                                                                             >> "%SCRIPT%"
echo     $sdkSize = [math]::Round((Get-Item $sdkDst).Length / 1MB, 1)                                 >> "%SCRIPT%"
echo     Write-Host "Done: $sdkDst  ($sdkSize MB)"                                                     >> "%SCRIPT%"
echo     # End of Code Modification - Separate SDK Archive                                            >> "%SCRIPT%"
echo }                                                                                                 >> "%SCRIPT%"

powershell -NoProfile -ExecutionPolicy Bypass -File "%SCRIPT%"
set "ERR=%errorlevel%"

del "%SCRIPT%" 2>nul

echo.
if %ERR%==0 (
    echo OK -- zip created successfully.
) else (
    echo FAILED -- check errors above.
)

endlocal & exit /b %ERR%

:: Code Modification - Custom Engine Export: Mirror the custom runtime while sourcing Code\GameSDK only from the original engine.
:CREATE_CUSTOM_ENGINE
set "BASE_DIR=%~dp0"
set "CUSTOM_DIR=E:\CRYENGINE-5.7.1-Custom"
set "ORIGINAL_GAMESDK=E:\CRYENGINE-5.7.1(OriginalCode)\Code\GameSDK"

echo.
echo === Custom Engine Folder Sync ===
echo Custom source: %BASE_DIR%
echo Original GameSDK source: %ORIGINAL_GAMESDK%
echo Destination: %CUSTOM_DIR%
echo.

if not exist "%ORIGINAL_GAMESDK%\." (
    echo FAILED -- original GameSDK was not found:
    echo !ORIGINAL_GAMESDK!
    endlocal & exit /b 1
)

if not exist "%CUSTOM_DIR%\." (
    mkdir "%CUSTOM_DIR%"
    if errorlevel 1 (
        echo FAILED -- could not create destination directory.
        endlocal & exit /b 1
    )
)

for %%D in (bin Editor Engine Templates Tools) do (
    call :MIRROR_TREE "%BASE_DIR%%%D" "%CUSTOM_DIR%\%%D"
    if errorlevel 1 goto CUSTOM_ENGINE_FAILED
)

call :MIRROR_CODE_TREE "%BASE_DIR%Code" "%CUSTOM_DIR%\Code"
if errorlevel 1 goto CUSTOM_ENGINE_FAILED

call :MIRROR_TREE "%ORIGINAL_GAMESDK%" "%CUSTOM_DIR%\Code\GameSDK"
if errorlevel 1 goto CUSTOM_ENGINE_FAILED

for %%F in (
    CMakeLists.txt
    CMakeSettings.json
    CMake_CreateSolution_vs2022.bat
    CMake_Configure.bat
    CMake_Build.bat
    _zip_AllEngineProject.bat
    Setup_Local_Git.bat
    cryengine.cryengine
    editor.cfg
    system.cfg
) do (
    if exist "%BASE_DIR%%%F" copy /Y "%BASE_DIR%%%F" "%CUSTOM_DIR%\%%F" >nul
    if errorlevel 1 (
        echo FAILED -- could not copy %%F.
        goto CUSTOM_ENGINE_FAILED
    )
)

echo.
echo OK -- custom engine folder synchronized successfully.
echo GameSDK source: %ORIGINAL_GAMESDK%
echo Destination: %CUSTOM_DIR%
endlocal & exit /b 0

:MIRROR_TREE
echo Synchronizing %~1
robocopy "%~1" "%~2" /MIR /COPY:DAT /DCOPY:DAT /R:2 /W:2 /XJ /MT:16 /NP
if errorlevel 8 exit /b 1
exit /b 0

:MIRROR_CODE_TREE
echo Synchronizing %~1 with bundled SDKs but without the custom GameSDK
robocopy "%~1" "%~2" /MIR /COPY:DAT /DCOPY:DAT /R:2 /W:2 /XJ /MT:16 /NP /XD "%~1\GameSDK"
if errorlevel 8 exit /b 1
exit /b 0

:CUSTOM_ENGINE_FAILED
echo.
echo FAILED -- custom engine synchronization stopped. Check the ROBOCOPY error above.
endlocal & exit /b 1
:: End of Code Modification - Custom Engine Export
