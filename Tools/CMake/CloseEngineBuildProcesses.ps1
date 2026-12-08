# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string]$EngineRoot,
    [Parameter(Mandatory)]
    [string]$Target,
    [switch]$Elevated
)

$ErrorActionPreference = 'Stop'
$engineRootPath = [IO.Path]::GetFullPath($EngineRoot).TrimEnd('\')
$enginePrefix = $engineRootPath + '\'

# Code Modification - Engine Build Preflight: Verify shutdown before a linker can touch this engine's files.
$binaryNames = @('Sandbox.exe', 'GameLauncher.exe', 'WindowsLauncher.exe', 'Cry3DEngine.dll')
if ($Target -notin @('ALL_BUILD', 'REGEN')) {
    $binaryNames += "$Target.dll", "$Target.exe"
}
$binaryDirectories = 'Bin/win_x64', 'Bin/win_x64_release' | ForEach-Object {
    Join-Path $engineRootPath $_
}

function Get-LockedBuildFiles {
    foreach ($directory in $binaryDirectories) {
        if ($Target -eq 'ALL_BUILD') {
            $paths = Get-ChildItem -LiteralPath $directory -File -ErrorAction SilentlyContinue |
                Where-Object Extension -In @('.dll', '.exe') | Select-Object -ExpandProperty FullName
        } else {
            $paths = $binaryNames | Select-Object -Unique | ForEach-Object { Join-Path $directory $_ }
        }
        foreach ($path in $paths) {
            if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { continue }
            try {
                $share = [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete
                [IO.File]::Open($path, [IO.FileMode]::Open, [IO.FileAccess]::Write, $share).Dispose()
            } catch {
                $path
            }
        }
    }
}

$hasHiddenEditor = $false
$failedToClose = $false
$processes = Get-CimInstance Win32_Process -Filter "Name='Sandbox.exe' OR Name='GameLauncher.exe' OR Name='WindowsLauncher.exe'"
foreach ($process in $processes) {
    $path = $process.ExecutablePath
    if (-not $path) {
        $hasHiddenEditor = $true
        continue
    }
    if (-not $path.StartsWith($enginePrefix, [StringComparison]::OrdinalIgnoreCase)) { continue }

    $running = Get-Process -Id $process.ProcessId -ErrorAction SilentlyContinue
    if (-not $running) { continue }
    try {
        Write-Host "  Closing $($process.Name) PID $($running.Id)"
        Stop-Process -InputObject $running -Force
        if (-not $running.WaitForExit(10000)) {
            throw "Process $($running.Id) has not exited."
        }
    } catch {
        if (Get-Process -Id $process.ProcessId -ErrorAction SilentlyContinue) {
            Write-Warning $_.Exception.Message
            $failedToClose = $true
        }
    }
}

$locked = @(Get-LockedBuildFiles)
if (-not $failedToClose -and $locked.Count -eq 0) { exit 0 }

# Elevate only shutdown, then recheck file access under the build's own token.
if (-not $Elevated -and ($failedToClose -or $hasHiddenEditor)) {
    Write-Host '  Requesting Windows elevation to close this engine''s editor or launcher.'
    $arguments = @(
        '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
        '-File', ('"{0}"' -f $PSCommandPath),
        '-EngineRoot', ('"{0}"' -f $engineRootPath),
        '-Target', ('"{0}"' -f $Target),
        '-Elevated'
    )
    try {
        $closure = Start-Process -FilePath (Join-Path $PSHOME 'powershell.exe') -ArgumentList $arguments -Verb RunAs -WindowStyle Hidden -Wait -PassThru
        $locked = @(Get-LockedBuildFiles)
        if ($closure.ExitCode -eq 0 -and $locked.Count -eq 0) { exit 0 }
    } catch {
        Write-Warning $_.Exception.Message
    }
}

foreach ($path in $locked) { Write-Host "  [ERROR] Build output unavailable for writing: $path" }
Write-Host '  [ERROR] Engine shutdown or output check failed. Build was not started.'
exit 1
# End of Code Modification - Engine Build Preflight
