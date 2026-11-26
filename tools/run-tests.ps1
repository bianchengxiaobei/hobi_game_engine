[CmdletBinding()]
param(
    [ValidateSet("auto", "quick", "anim", "render", "full")]
    [string]$Mode = "auto",
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Release",
    [switch]$SkipBuild,
    [switch]$DryRun
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
$StdDir = Join-Path $RepoRoot "build\win-$($Config.ToLowerInvariant())"
$FullDir = Join-Path $RepoRoot "build\render-smoke"

function Invoke-Tool {
    param(
        [Parameter(Mandatory = $true)][string]$Exe,
        [Parameter(Mandatory = $true)][string[]]$Arguments
    )
    $line = "$Exe $($Arguments -join ' ')"
    Write-Host "==> $line"
    if ($DryRun) {
        return
    }
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "command failed with exit code ${LASTEXITCODE}: $line"
    }
}

function Require-BuildDir {
    param([string]$Path)
    if (-not (Test-Path -LiteralPath (Join-Path $Path "CMakeCache.txt"))) {
        throw "build directory is not configured: $Path"
    }
}

function Get-ChangedFiles {
    $lines = & git -C $RepoRoot status --porcelain=v1
    if ($LASTEXITCODE -ne 0) {
        throw "git status failed"
    }
    foreach ($line in $lines) {
        if ($line.Length -lt 4) {
            continue
        }
        $path = $line.Substring(3).Trim()
        if ($path -match " -> ") {
            $path = ($path -split " -> ")[-1]
        }
        $path.Replace('"', '')
    }
}

function Select-Mode {
    $changed = @(Get-ChangedFiles)
    if ($changed.Count -eq 0) {
        Write-Host "no changed files; using quick mode"
        return "quick"
    }

    $nonDocs = @($changed | Where-Object { $_ -notmatch "(^docs/|\.md$)" })
    if ($nonDocs.Count -eq 0) {
        Write-Host "documentation-only change; no tests required"
        return "none"
    }

    Write-Host "changed files:"
    $nonDocs | ForEach-Object { Write-Host "  $_" }

    if ($nonDocs | Where-Object {
            $_ -match "(^tests[\\/](integration|golden)[\\/]|^src[\\/]render[\\/]|^include[\\/]hbn[\\/]render[\\/]|^include[\\/]hbn[\\/]components[\\/]|^src[\\/]scene[\\/](scene_resolve|render_sync)\.cpp$)"
        }) {
        return "render"
    }
    if ($nonDocs | Where-Object {
            $_ -match "(^src[\\/]animation[\\/]|^include[\\/]hbn[\\/]animation[\\/]|^src[\\/]scene[\\/]animator\.cpp$|^include[\\/]hbn[\\/]scene[\\/](animator\.hpp|components\.hpp)$|^tests[\\/]unit[\\/](animation|animator)[\\/])"
        }) {
        return "anim"
    }
    if ($nonDocs | Where-Object {
            $_ -match "(CMakeLists\.txt$|^cmake[\\/])"
        }) {
        return "full"
    }
    return "quick"
}

function Build-Config {
    param([string]$Directory, [string]$Label)
    if ($SkipBuild) {
        return
    }
    Require-BuildDir $Directory
    Invoke-Tool "cmake" @("--build", $Directory, "--config", $Label)
}

function Test-Config {
    param([string]$Directory, [string]$Label, [string]$Filter)
    Require-BuildDir $Directory
    $arguments = @("--test-dir", $Directory, "-C", $Label, "--output-on-failure")
    if ($Filter) {
        $arguments += @("-R", $Filter)
    }
    Invoke-Tool "ctest" $arguments
}

if ($Mode -eq "auto") {
    $Mode = Select-Mode
}
if ($Mode -eq "none") {
    return
}
Write-Host "test mode: $Mode ($Config)"

$fullModes = @("anim", "render", "full")
$needFull = $fullModes -contains $Mode

Build-Config $StdDir $Config
if ($needFull) {
    Build-Config $FullDir $Config
}

Test-Config $StdDir $Config ""

switch ($Mode) {
    "anim" {
        Test-Config $FullDir $Config "hbn\.(animation|animator)|hbn\.render\.animated_d3d11"
    }
    "render" {
        Test-Config $FullDir $Config "hbn\.(render|scene|asset|animation|animator)"
    }
    "full" {
        Test-Config $FullDir $Config ""
    }
}
