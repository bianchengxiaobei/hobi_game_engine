[CmdletBinding()]
param(
    [ValidateSet("auto", "quick", "anim", "camera", "timeline", "data", "render", "full")]
    [string]$Mode = "auto",
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Release",
    [string]$Filter = "",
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

    if ($nonDocs | Where-Object { $_ -match "(CMakeLists\.txt$|^cmake[\\/]|^\.github[\\/]|^tests[\\/]perf[\\/])" }) {
        return "full"
    }
    if ($nonDocs | Where-Object {
            $_ -match "^tests[\\/]integration[\\/]" -and $_ -notmatch "render_smoke\.cpp$"
        }) {
        return "full"
    }

    $modes = @()
    if ($nonDocs | Where-Object {
            $_ -match "(^tests[\\/](golden)[\\/]|^tests[\\/]integration[\\/]render_smoke\.cpp$|^tests[\\/]unit[\\/]render[\\/]|^src[\\/]render[\\/]|^include[\\/]hbn[\\/]render[\\/]|^include[\\/]hbn[\\/]components[\\/]|^src[\\/]scene[\\/]render_sync\.cpp$)"
        }) {
        $modes += "render"
    }
    if ($nonDocs | Where-Object {
            $_ -match "(^src[\\/]animation[\\/]|^include[\\/]hbn[\\/]animation[\\/]|^src[\\/]scene[\\/]animator\.cpp$|^include[\\/]hbn[\\/]scene[\\/]animator\.hpp$|^include[\\/]hbn[\\/]scene[\\/]components\.hpp$|^tests[\\/]unit[\\/](animation|animator)[\\/])"
        }) {
        $modes += "anim"
    }
    if ($nonDocs | Where-Object {
            $_ -match "(^src[\\/]camera[\\/]|^include[\\/]hbn[\\/]camera[\\/]|^tests[\\/]unit[\\/]camera[\\/])"
        }) {
        $modes += "camera"
    }
    if ($nonDocs | Where-Object {
            $_ -match "(^src[\\/]timeline[\\/]|^include[\\/]hbn[\\/]timeline[\\/]|^tests[\\/]unit[\\/]timeline[\\/])"
        }) {
        $modes += "timeline"
    }
    if ($nonDocs | Where-Object {
            $_ -match "(^src[\\/]asset[\\/]|^include[\\/]hbn[\\/]asset[\\/]|^src[\\/]scene[\\/](scene_resolve|scene_loader|scene_writer|prefab)\.cpp$|^include[\\/]hbn[\\/]scene[\\/](scene_resolve|scene_loader|scene_writer|prefab)\.hpp$|^tests[\\/]unit[\\/](asset|scene)[\\/]|^tests[\\/]fixtures[\\/])"
        }) {
        $modes += "data"
    }

    if ($modes.Count -gt 1) {
        Write-Host "change spans multiple test groups; using full mode"
        return "full"
    }
    if ($modes.Count -eq 1) {
        return $modes[0]
    }
    return "quick"
}

function Build-Config {
    param([string]$Directory, [string]$Label, [string[]]$Targets = @())
    if ($SkipBuild) {
        return
    }
    Require-BuildDir $Directory
    $arguments = @("--build", $Directory, "--config", $Label)
    if ($Targets.Count -gt 0) {
        $arguments += "--target"
        $arguments += $Targets
    }
    Invoke-Tool "cmake" $arguments
}

function Test-Config {
    param([string]$Directory, [string]$Label, [string]$Filter = "", [string]$Exclude = "")
    Require-BuildDir $Directory
    $arguments = @("--test-dir", $Directory, "-C", $Label, "--output-on-failure")
    if ($Filter) {
        $arguments += @("-R", $Filter)
    }
    if ($Exclude) {
        $arguments += @("-E", $Exclude)
    }
    Invoke-Tool "ctest" $arguments
}

if ($Mode -eq "auto") {
    $Mode = Select-Mode
}
if ($Mode -eq "none") {
    return
}

$testDir = $FullDir
$buildTargets = @()
$testFilter = ""
$testExclude = ""

switch ($Mode) {
    "quick" {
        $testDir = $StdDir
    }
    "anim" {
        # HBN_HAS_ANIM only exists in the full build; build just the animation targets.
        $buildTargets = @("hbn_animation_tests", "hbn_animator_tests", "hbn_animator_bench")
        $testFilter = "^hbn\.(animation|animator)\."
    }
    "camera" {
        $buildTargets = @("hbn_camera_tests")
        $testFilter = "^hbn\.camera\."
    }
    "timeline" {
        $buildTargets = @("hbn_timeline_tests")
        $testFilter = "^hbn\.timeline\."
    }
    "data" {
        $buildTargets = @("hbn_asset_tests", "hbn_scene_tests")
        $testFilter = "^hbn\.(asset|scene)\."
        $testExclude = "^hbn\.asset\.sample_pack_create$"
    }
    "render" {
        $buildTargets = @("hbn_render_tests", "hbn_scene_tests", "hbn_asset_tests", "hbn_render_smoke")
        $testFilter = "^hbn\.(render|scene|asset)\."
        $testExclude = "bench_|sample_pack_create"
    }
    "full" {
        # The full build already contains the standard suite; do not run it twice.
    }
}

if ($Filter) {
    $testFilter = $Filter
    $testExclude = ""
}

Write-Host "test mode: $Mode ($Config)"
if ($buildTargets.Count -gt 0) {
    Write-Host "build targets: $($buildTargets -join ', ')"
} else {
    Write-Host "build targets: all"
}
if ($testFilter) {
    Write-Host "test filter: $testFilter"
}
if ($testExclude) {
    Write-Host "test exclude: $testExclude"
}

Build-Config $testDir $Config $buildTargets
Test-Config $testDir $Config $testFilter $testExclude
