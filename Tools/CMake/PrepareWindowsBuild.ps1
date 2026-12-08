# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string]$EngineRoot
)

$ErrorActionPreference = 'Stop'

# Code Modification - Windows Build Setup: Share the same dependency checks across all three batch entry points.
function Test-FbxSdk([string]$Directory) {
    $required = @('include/fbxsdk.h')
    foreach ($configuration in 'debug', 'release') {
        $required += "lib/vs2015/x64/$configuration/libfbxsdk-md.lib"
        $required += "lib/vs2015/x64/$configuration/libfbxsdk.dll"
    }
    foreach ($file in $required) {
        if (-not (Test-Path -LiteralPath (Join-Path $Directory $file) -PathType Leaf)) { return $false }
    }
    return $true
}

try {
    $root = (Resolve-Path -LiteralPath $EngineRoot).Path
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere -PathType Leaf)) {
        throw 'Install Visual Studio 2022 or Visual Studio 2022 Build Tools with Desktop development with C++.'
    }
    $instances = @(& $vswhere -version '[17.0,18.0)' -products '*' -property installationPath)
    if ($LASTEXITCODE -ne 0 -or $instances.Count -eq 0) {
        throw 'No complete Visual Studio 2022 installation was found. The bundled batch files use the VS 2022 generator.'
    }
    $cache = @('solutions_cmake/CMakeCache.txt', 'solutions_cmake/win64/CMakeCache.txt') |
        ForEach-Object { Join-Path $root $_ } | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } |
        Select-Object -First 1
    $sandbox = $true
    if ($cache) {
        $settings = Get-Content -LiteralPath $cache
        $sandbox = $settings -notcontains 'OPTION_SANDBOX:BOOL=OFF'
        $instanceSetting = $settings | Where-Object { $_ -match '^CMAKE_GENERATOR_INSTANCE:[^=]+=' } | Select-Object -First 1
        if ($instanceSetting) {
            $instance = ($instanceSetting -split '=', 2)[1].Replace('/', '\')
            if ($instance) {
                $instances = @($instances | Where-Object { $_ -eq $instance })
                if ($instances.Count -eq 0) { throw "The solution uses an unavailable Visual Studio instance: $instance. Regenerate it with VS 2022." }
            }
        }
    }
    $vsRoot = $null
    $selectedToolset = $null
    foreach ($instance in $instances) {
        if (-not (Test-Path -LiteralPath (Join-Path $instance 'MSBuild/Current/Bin/MSBuild.exe'))) { continue }
        $toolsets = Get-ChildItem -LiteralPath (Join-Path $instance 'VC/Tools/MSVC') -Directory -ErrorAction SilentlyContinue |
            Where-Object Name -Match '^14\.[34]\d\.\d+$' | Sort-Object { [version]$_.Name } -Descending
        foreach ($toolset in $toolsets) {
            if (-not (Test-Path -LiteralPath (Join-Path $toolset.FullName 'bin/Hostx64/x64/cl.exe'))) { continue }
            if ($sandbox -and -not (Test-Path -LiteralPath (Join-Path $toolset.FullName 'atlmfc/include/afxwin.h'))) { continue }
            $vsRoot = $instance
            $selectedToolset = $toolset.Name
            break
        }
        if ($vsRoot) { break }
    }
    if (-not $vsRoot) {
        throw 'In Visual Studio Installer, add MSVC v143 C++ x64/x86 build tools and MSBuild. Sandbox also requires C++ MFC for v143 (x86 & x64).'
    }
    $sdk = '10.0.20348.0'
    $kits = (Get-ItemProperty 'HKLM:/SOFTWARE/Microsoft/Windows Kits/Installed Roots' -Name KitsRoot10 -ErrorAction SilentlyContinue).KitsRoot10
    if (-not $kits -or -not (Test-Path -LiteralPath (Join-Path $kits "Include/$sdk/um/Windows.h")) -or
        -not (Test-Path -LiteralPath (Join-Path $kits "Lib/$sdk/um/x64/kernel32.lib")) -or
        -not (Test-Path -LiteralPath (Join-Path $kits "Lib/$sdk/ucrt/x64/ucrt.lib"))) {
        throw "Install Windows SDK $sdk from Visual Studio Installer. The engine toolchain uses that version."
    }

    $cmake = Join-Path $root 'Tools/CMake/Win32/bin/cmake.exe'
    if (-not (Test-Path -LiteralPath $cmake -PathType Leaf)) { throw "Bundled CMake is missing: $cmake" }
    $sdkDirectory = Join-Path $root 'Code/SDKs'
    & $cmake "-DCRYENGINE_DIR=$root" "-DSDK_DIR=$sdkDirectory" -DOPTION_ENGINE=ON -P (Join-Path $root 'Tools/CMake/DownloadSDKs.cmake') |
        ForEach-Object { [Console]::Error.WriteLine($_) }
    if ($LASTEXITCODE -ne 0) { throw 'Crytek SDK setup failed. See the CMake error above.' }

    if ($sandbox) {
        $fbx = Join-Path $sdkDirectory 'FbxSdk'
        if (-not (Test-FbxSdk $fbx)) {
            $installed = @($env:ProgramFiles, ${env:ProgramFiles(x86)}) | Where-Object { $_ } |
                ForEach-Object { Join-Path $_ 'Autodesk/FBX/FBX SDK/2016.1' } |
                Where-Object { Test-FbxSdk $_ } | Select-Object -First 1
            if ($installed) {
                [void](New-Item -ItemType Directory -Force -Path $fbx)
                Copy-Item -Path (Join-Path $installed '*') -Destination $fbx -Recurse -Force
            } else {
                $url = 'https://images.autodesk.com/adsk/files/fbx20161_fbxsdk_vs2015_win0.exe'
                $installer = Join-Path $env:TEMP 'fbx20161_fbxsdk_vs2015_win0.exe'
                if (-not (Test-Path -LiteralPath $installer -PathType Leaf)) {
                    [Console]::Error.WriteLine('Downloading the Autodesk FBX SDK 2016.1 installer...')
                    $partial = "$installer.download"
                    try {
                        Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $partial
                        Move-Item -LiteralPath $partial -Destination $installer -Force
                    } finally {
                        if (Test-Path -LiteralPath $partial) { Remove-Item -LiteralPath $partial -Force }
                    }
                }
                throw "Run the Autodesk installer at $installer, accept the license, install to its default location, then rerun this batch file. Installer: $url"
            }
            if (-not (Test-FbxSdk $fbx)) { throw "The FBX SDK copy is incomplete: $fbx" }
        }
        if (-not (Test-Path -LiteralPath (Join-Path $sdkDirectory 'meshoptimizer/meshoptimizer.h')) -or
            -not (Test-Path -LiteralPath (Join-Path $sdkDirectory 'xatlas/xatlas.h'))) {
            [Console]::Error.WriteLine('Optional: Sandbox LOD Generator needs meshoptimizer and xatlas sources in Code/SDKs.')
        }
    }
    # Keep stdout reserved for the toolchain values read by the batch callers.
    Write-Output "$vsRoot|$selectedToolset"
} catch {
    [Console]::Error.WriteLine("[ERROR] $($_.Exception.Message)")
    exit 2
}
# End of Code Modification - Windows Build Setup
