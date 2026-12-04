[CmdletBinding()]
param(
    [ValidateSet("auto", "quick", "physics", "anim", "camera", "timeline", "vfx", "audio", "data", "asset", "render", "secondary", "veg", "ui", "editor", "l10n", "cli", "video", "sandbox", "world", "ai", "input", "debugtools", "full")]
    [string]$Mode = "auto",
    [ValidateSet("Debug", "Release", "RelWithDebInfo")]
    [string]$Config = "Release",
    [string]$Filter = "",
    [string]$Agent = "",
    [string]$BuildDir = "",
    [string]$Scope = "",
    [int]$Parallel = 0,
    [switch]$Ninja,
    [switch]$Reconfigure,
    [switch]$Reset,
    [switch]$SkipBuild,
    [switch]$DryRun
)

$ErrorActionPreference = "Stop"
if ($env:CL -notmatch '(^|\s)/FS(\s|$)') {
    $env:CL = "$env:CL /FS".Trim()
}
$RepoRoot = Split-Path -Parent $PSScriptRoot
$StdDir = Join-Path $RepoRoot "build\win-$($Config.ToLowerInvariant())"
$FullDir = Join-Path $RepoRoot "build\render-smoke"

if (-not $Agent -and $env:HBN_AGENT) {
    $Agent = $env:HBN_AGENT
}
if (-not $Agent -and -not $BuildDir -and $env:OPENCODE -and $env:OPENCODE_PID) {
    $Agent = "opencode-$env:OPENCODE_PID"
}
if ($Agent) {
    if ($Agent -notmatch '^[A-Za-z0-9._-]+$') {
        throw "invalid -Agent '$Agent': use letters, digits, '.', '_' or '-'"
    }
    $sccacheDir = Join-Path $RepoRoot "build\_sccache"
    if (-not $DryRun -and -not (Test-Path -LiteralPath $sccacheDir)) {
        $null = New-Item -ItemType Directory -Path $sccacheDir -Force
    }
    if (-not $env:SCCACHE_DIR) {
        $env:SCCACHE_DIR = $sccacheDir
    }
    if (-not $env:SCCACHE_CACHE_SIZE) {
        $env:SCCACHE_CACHE_SIZE = "20G"
    }
}
if ($Reconfigure -and -not $Agent) {
    throw "-Reconfigure requires -Agent"
}
if ($Ninja -and -not $Agent) {
    throw "-Ninja requires -Agent"
}
if ($Reset -and -not $Agent) {
    throw "-Reset requires -Agent (or set HBN_AGENT/OPENCODE_PID)"
}
if ($Reset -and $SkipBuild) {
    throw "-Reset cannot be combined with -SkipBuild"
}
if ($BuildDir -and -not [System.IO.Path]::IsPathRooted($BuildDir)) {
    $BuildDir = Join-Path $RepoRoot $BuildDir
}

function Invoke-Tool {
    param(
        [Parameter(Mandatory = $true)][string]$Exe,
        [Parameter(Mandatory = $true)][string[]]$Arguments,
        [string]$WorkDir = ""
    )
    $line = "$Exe $($Arguments -join ' ')"
    Write-Host "==> $line"
    if ($DryRun) {
        return
    }
    $exitCode = 0
    $previousErrorAction = $ErrorActionPreference
    $nativePreference = $null
    if (Get-Variable -Name PSNativeCommandUseErrorActionPreference -ErrorAction SilentlyContinue) {
        $nativePreference = $PSNativeCommandUseErrorActionPreference
        $PSNativeCommandUseErrorActionPreference = $false
    }
    if ($WorkDir) {
        Push-Location -LiteralPath $WorkDir
    }
    try {
        $ErrorActionPreference = "Continue"
        & $Exe @Arguments
        $exitCode = $LASTEXITCODE
    }
    finally {
        $ErrorActionPreference = $previousErrorAction
        if ($null -ne $nativePreference) {
            $PSNativeCommandUseErrorActionPreference = $nativePreference
        }
        if ($WorkDir) {
            Pop-Location
        }
    }
    if ($exitCode -ne 0) {
        throw "command failed with exit code ${exitCode}: $line"
    }
}

function Require-BuildDir {
    param([string]$Path)
    if ($DryRun) {
        return
    }
    if (-not (Test-Path -LiteralPath (Join-Path $Path "CMakeCache.txt"))) {
        throw "build directory is not configured: $Path"
    }
}

function Test-PathInScope {
    param([string]$Path, [string[]]$Prefixes)
    $normalized = $Path.Replace('\', '/').ToLowerInvariant()
    foreach ($prefix in $Prefixes) {
        $normalizedPrefix = $prefix.ToLowerInvariant()
        if ($normalized -eq $normalizedPrefix -or $normalized.StartsWith($normalizedPrefix + '/')) {
            return $true
        }
    }
    return $false
}

function Get-ScopePrefixes {
    param([string]$Value)
    if (-not $Value) {
        return @()
    }
    return @($Value -split '[;,]' |
        ForEach-Object { $_.Trim().Replace('\', '/').TrimEnd('/') } |
        Where-Object { $_ })
}

function Get-AgentTier {
    param([string]$Mode)
    switch ($Mode) {
        "physics" { return "cpu" }
        "anim" { return "cpu" }
        "camera" { return "cpu" }
        "timeline" { return "cpu" }
        "audio" { return "cpu" }
        "ai" { return "ai" }
        "video" { return "video" }
        "sandbox" { return "cpu" }
        "input" { return "cpu" }
        "l10n" { return "cpu" }
        "debugtools" { return "cpu" }
        "world" { return "world" }
        "full" { return "full" }
        default { return "base" }
    }
}

function Get-LaneExpectation {
    param([string]$Tier)
    $expected = [ordered]@{
        HBN_ENABLE_NAV = "OFF"
        HBN_ENABLE_AI = "OFF"
        HBN_ENABLE_VIDEO = "OFF"
        HBN_ENABLE_STREAMING = "OFF"
        HBN_ENABLE_EDITOR = "ON"
        HBN_ENABLE_AUDIO = "ON"
        HBN_ENABLE_UI = "ON"
        HBN_ENABLE_SCRIPT_CSHARP = "ON"
        HBN_ENABLE_VFX = "ON"
        HBN_BUILD_TESTS = "ON"
        VCPKG_MANIFEST_INSTALL = "OFF"
    }
    switch ($Tier) {
        "ai" {
            $expected["HBN_ENABLE_NAV"] = "ON"
            $expected["HBN_ENABLE_AI"] = "ON"
            $expected["HBN_BUILD_NAV_BAKE"] = "ON"
        }
        "video" {
            $expected["HBN_ENABLE_VIDEO"] = "ON"
        }
        "world" {
            $expected["HBN_ENABLE_STREAMING"] = "ON"
        }
        "full" {
            $expected["HBN_ENABLE_NAV"] = "ON"
            $expected["HBN_ENABLE_AI"] = "ON"
            $expected["HBN_ENABLE_VIDEO"] = "ON"
            $expected["HBN_ENABLE_STREAMING"] = "ON"
            $expected["HBN_BUILD_NAV_BAKE"] = "ON"
            $expected["HBN_BUILD_WORLD_BAKE"] = "ON"
        }
    }
    if ($Tier -in @("cpu", "ai", "world")) {
        $expected["HBN_HDRP_AUTO"] = "OFF"
        $expected["HBN_ECS_ROOT"] = ""
        $expected["HBN_HDRP_ROOT"] = ""
    }
    return $expected
}

function Get-CacheValues {
    param([string]$Path)
    $values = @{}
    foreach ($line in [System.IO.File]::ReadLines($Path)) {
        if ($line -match '^([A-Za-z0-9_]+):[A-Za-z]+=(.*)$') {
            $values[$matches[1]] = $matches[2]
        }
    }
    return $values
}

function Get-LocalDependencyArgs {
    param([switch]$NoRenderer)
    $cacheCandidates = @(
        (Join-Path $RepoRoot "build\render-smoke\CMakeCache.txt"),
        (Join-Path $RepoRoot "build\full-debug\CMakeCache.txt"),
        (Join-Path $RepoRoot "build\win-debug\CMakeCache.txt"),
        (Join-Path $RepoRoot "build\win-release\CMakeCache.txt")
    )
    $keys = @(
        "HBN_ECS_ROOT",
        "HBN_HDRP_ROOT",
        "HBN_ECS_VFX_ROOT",
        "HBN_PARCEL_ROOT",
        "HBN_INPUT_ROOT",
        "HBN_ANIM_ROOT",
        "HBN_CAMERA_ROOT",
        "HBN_TIMELINE_ROOT",
        "HBN_FFMPEG_ROOT",
        "HBG_BGFX_CMAKE_DIR",
        "HBG_BGFX_SOURCE_DIR",
        "HBG_GLFW_DIR",
        "HBG_CGLTF_DIR",
        "HBG_MIKKTSPACE_DIR",
        "HBG_NLOHMANN_JSON_DIR",
        "BGFX_DIR",
        "BIMG_DIR",
        "BX_DIR"
    )
    $rendererKeys = @(
        "HBN_ECS_ROOT",
        "HBN_HDRP_ROOT",
        "HBN_ECS_VFX_ROOT",
        "HBG_BGFX_CMAKE_DIR",
        "HBG_BGFX_SOURCE_DIR",
        "HBG_GLFW_DIR",
        "HBG_CGLTF_DIR",
        "HBG_MIKKTSPACE_DIR",
        "HBG_NLOHMANN_JSON_DIR",
        "BGFX_DIR",
        "BIMG_DIR",
        "BX_DIR"
    )
    $pairs = [ordered]@{}
    foreach ($cache in $cacheCandidates) {
        if (-not (Test-Path -LiteralPath $cache)) {
            continue
        }
        try {
            $values = Get-CacheValues $cache
        }
        catch {
            continue
        }
        foreach ($key in $keys) {
            if ($NoRenderer -and $key -in $rendererKeys) {
                continue
            }
            $value = $values[$key]
            if ($value -and -not $pairs.Contains($key) -and (Test-Path -LiteralPath $value)) {
                $pairs[$key] = $value
            }
        }
    }

    $hdrpRoot = $null
    if (-not $NoRenderer) {
        $hdrpRoot = $pairs["HBN_HDRP_ROOT"]
    }
    if ($hdrpRoot) {
        $hdrpDeps = Join-Path $hdrpRoot "build\vs2022\_deps"
        $hdrpMap = [ordered]@{
            HBG_BGFX_CMAKE_DIR = "bgfx.cmake-src"
            HBG_BGFX_SOURCE_DIR = "bgfx-src"
            HBG_GLFW_DIR = "glfw-src"
            HBG_CGLTF_DIR = "cgltf-src"
            HBG_MIKKTSPACE_DIR = "mikktspace-src"
            HBG_NLOHMANN_JSON_DIR = "nlohmann_json-src"
            BGFX_DIR = "bgfx-src"
            BIMG_DIR = "bimg-src"
            BX_DIR = "bx-src"
        }
        foreach ($entry in $hdrpMap.GetEnumerator()) {
            $candidate = Join-Path $hdrpDeps $entry.Value
            if (-not $pairs.Contains($entry.Key) -and (Test-Path -LiteralPath $candidate)) {
                $pairs[$entry.Key] = $candidate
            }
        }
    }

    $result = @()
    foreach ($entry in $pairs.GetEnumerator()) {
        $result += "-D$($entry.Key)=$($entry.Value)"
    }
    return $result
}

function Assert-LaneCache {
    param([string]$Directory, [string]$Tier)
    $cache = Join-Path $Directory "CMakeCache.txt"
    if (-not (Test-Path -LiteralPath $cache)) {
        if ($DryRun) {
            Write-Host "skip lane check for $Directory (dry run, not configured yet)"
            return
        }
        throw "build directory is not configured: $Directory"
    }
    $values = Get-CacheValues $cache
    $mismatches = @()
    foreach ($entry in (Get-LaneExpectation $Tier).GetEnumerator()) {
        $actual = $values[$entry.Key]
        if ($null -eq $actual) {
            if ($entry.Key -in @("HBN_ENABLE_NAV", "HBN_ENABLE_AI", "HBN_ENABLE_VIDEO", "HBN_ENABLE_STREAMING")) {
                $actual = "OFF"
            }
            else {
                $actual = "<missing>"
            }
        }
        if ($actual -ne $entry.Value) {
            $mismatches += "$($entry.Key)=$actual (expected $($entry.Value))"
        }
    }
    if ($mismatches.Count -gt 0) {
        throw "build directory '$Directory' was configured for a different lane: $($mismatches -join ', '). Use a fresh -Agent name or remove the directory; do not reconfigure a shared lane in place."
    }
}

function New-PathMutexName {
    param([string]$Path, [string]$Prefix)
    $sha = [System.Security.Cryptography.SHA1]::Create()
    try {
        $bytes = $sha.ComputeHash([System.Text.Encoding]::UTF8.GetBytes($Path.ToLowerInvariant()))
    }
    finally {
        $sha.Dispose()
    }
    $hash = -join ($bytes[0..7] | ForEach-Object { $_.ToString("x2") })
    return "$Prefix$hash"
}

function Invoke-WithBuildLock {
    param([string]$Directory, [scriptblock]$Action)
    $name = New-PathMutexName $Directory "Local\hbn-build-"
    $mutex = New-Object -TypeName System.Threading.Mutex -ArgumentList $false, $name
    $acquired = $false
    try {
        try {
            $acquired = $mutex.WaitOne([TimeSpan]::FromMinutes(60))
        }
        catch [System.Threading.AbandonedMutexException] {
            $acquired = $true
        }
        if (-not $acquired) {
            throw "timed out waiting for another build in $Directory"
        }
        & $Action
    }
    finally {
        if ($acquired) {
            $mutex.ReleaseMutex()
        }
        $mutex.Dispose()
    }
}

function Enable-CompilerCache {
    if (-not $Agent) {
        return
    }
    if ($env:HBN_COMPILER_CACHE_EXECUTABLE) {
        return
    }
    $sccache = $null
    $command = Get-Command sccache.exe -ErrorAction SilentlyContinue
    if ($command -and $command.Source) {
        $sccache = $command.Source
    }
    if (-not $sccache) {
        foreach ($root in @(Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Directory -Filter "Mozilla.sccache_*" -ErrorAction SilentlyContinue)) {
            $candidate = Get-ChildItem -LiteralPath $root.FullName -Recurse -Filter "sccache.exe" -ErrorAction SilentlyContinue |
                Select-Object -First 1
            if ($candidate) {
                $sccache = $candidate.FullName
                break
            }
        }
    }
    if (-not $sccache) {
        Write-Host "compiler cache: sccache not found; agent builds continue without a cache"
        return
    }
    $directory = Split-Path -Parent $sccache
    if (@($env:PATH -split ';') -notcontains $directory) {
        $env:PATH = "$directory;$env:PATH"
    }
    Write-Host "compiler cache: $sccache"
}

function Enter-VsDevEnvironment {
    if (Get-Command cl.exe -ErrorAction SilentlyContinue) {
        return
    }
    $programFilesX86 = [Environment]::GetFolderPath("ProgramFilesX86")
    $vswhere = Join-Path $programFilesX86 "Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path -LiteralPath $vswhere)) {
        throw "vswhere.exe not found; run from a Developer PowerShell or install Visual Studio C++ tools"
    }
    $installation = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $installation) {
        throw "Visual Studio C++ tools not found"
    }
    $devCmd = Join-Path $installation "Common7\Tools\VsDevCmd.bat"
    if (-not (Test-Path -LiteralPath $devCmd)) {
        throw "VsDevCmd.bat not found: $devCmd"
    }
    $lines = & cmd.exe /c "`"$devCmd`" -arch=x64 -host_arch=x64 >nul && set"
    if ($LASTEXITCODE -ne 0) {
        throw "VsDevCmd.bat failed with exit code $LASTEXITCODE"
    }
    foreach ($line in $lines) {
        if ($line -match '^([^=]+)=(.*)$') {
            Set-Item -Path "env:$($matches[1])" -Value $matches[2]
        }
    }
    if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
        throw "cl.exe is still unavailable after VsDevCmd.bat"
    }
    if ($env:CL -notmatch '(^|\s)/FS(\s|$)') {
        $env:CL = "$env:CL /FS".Trim()
    }
}

function Enable-Ninja {
    if (Get-Command ninja.exe -ErrorAction SilentlyContinue) {
        return
    }
    foreach ($root in @(Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Directory -Filter "Ninja-build.Ninja_*" -ErrorAction SilentlyContinue)) {
        $candidate = Get-ChildItem -LiteralPath $root.FullName -Recurse -Filter "ninja.exe" -ErrorAction SilentlyContinue |
            Select-Object -First 1
        if ($candidate) {
            $env:PATH = "$(Split-Path -Parent $candidate.FullName);$env:PATH"
            return
        }
    }
    throw "ninja.exe not found; install Ninja or run from a shell that has it on PATH"
}

function Test-AgentConfigured {
    param([string]$Directory)
    $cache = Join-Path $Directory "CMakeCache.txt"
    if (-not (Test-Path -LiteralPath $cache)) {
        return $false
    }
    if ($Ninja) {
        return Test-Path -LiteralPath (Join-Path $Directory "build.ninja")
    }
    $solution = Get-ChildItem -LiteralPath $Directory -Filter "*.sln" -ErrorAction SilentlyContinue |
        Select-Object -First 1
    return [bool]$solution
}

function Ensure-AgentConfigured {
    param([string]$Directory, [string]$Tier, [switch]$Reconfigure)
    $cache = Join-Path $Directory "CMakeCache.txt"
    if ((Test-AgentConfigured $Directory) -and -not $Reconfigure) {
        if ($Ninja) {
            $values = Get-CacheValues $cache
            $currentType = $values["CMAKE_BUILD_TYPE"]
            if ($currentType -and $currentType -ne $Config) {
                throw "ninja build directory '$Directory' is configured for $currentType, not $Config; use -Reconfigure"
            }
        }
        return
    }
    $preset = if ($Ninja) { "agent-ninja-$Tier" } else { "agent-$Tier" }
    $configureArgs = @("--preset", $preset)
    if ($Ninja) {
        $configureArgs += "-DCMAKE_BUILD_TYPE=$Config"
    }
    $depArgs = @(Get-LocalDependencyArgs -NoRenderer:($Tier -in @("cpu", "ai", "world")))
    if ($depArgs.Count -gt 0) {
        $configureArgs += $depArgs
        Write-Host "local deps: $($depArgs -join ' ')"
    }
    $cmakeVersionLine = (& cmake --version | Select-Object -First 1)
    if ($cmakeVersionLine -match '(\d+)\.(\d+)') {
        $cmakeMajor = [int]$matches[1]
        $cmakeMinor = [int]$matches[2]
        if ($cmakeMajor -gt 3 -or ($cmakeMajor -eq 3 -and $cmakeMinor -ge 27)) {
            $configureArgs += "-Wno-unused-cli"
        }
    }
    $previousAgent = $env:HBN_AGENT
    $env:HBN_AGENT = $Agent
    try {
        Write-Host "configuring $Directory via preset $preset (HBN_AGENT=$Agent)"
        Invoke-Tool "cmake" $configureArgs -WorkDir $RepoRoot
    }
    finally {
        $env:HBN_AGENT = $previousAgent
    }
    if ($DryRun) {
        return
    }
    if (-not (Test-Path -LiteralPath $cache)) {
        throw "configure did not create $cache; check HBN_AGENT=$Agent and preset $preset"
    }
}

function Test-VcpkgTreeReady {
    param([string]$Shared, [string[]]$Required)
    $ready = Join-Path $Shared ".hbn-ready"
    if (Test-Path -LiteralPath $ready) {
        return $true
    }
    $share = Join-Path $Shared "x64-windows\share"
    if (-not (Test-Path -LiteralPath $share)) {
        return $false
    }
    foreach ($package in $Required) {
        if (-not (Test-Path -LiteralPath (Join-Path $share $package))) {
            return $false
        }
    }
    $null = New-Item -ItemType File -Path $ready -Force
    return $true
}

function Ensure-SharedVcpkg {
    $shared = Join-Path $RepoRoot "build\vcpkg_installed"
    $required = @("box2d", "ffmpeg-bin2c", "recastnavigation", "behaviortree_cpp", "openal-soft", "rmlui", "Jolt", "glfw3", "entt", "spdlog")
    if (Test-Path -LiteralPath (Join-Path $shared ".hbn-ready")) {
        return
    }
    if ($DryRun) {
        Write-Host "shared vcpkg tree missing or unverified: $shared (dry run)"
        return
    }
    if (Test-VcpkgTreeReady -Shared $shared -Required $required) {
        return
    }
    $source = Join-Path $RepoRoot "build\render-smoke\vcpkg_installed"
    if (-not (Test-Path -LiteralPath (Join-Path $source "x64-windows\share"))) {
        throw "shared vcpkg tree not found at $shared and no usable source at $source. Configure one build dir once (for example cmake --preset win-debug) and copy its vcpkg_installed to $shared."
    }
    $mutexName = New-PathMutexName $shared "Local\hbn-vcpkg-"
    $mutex = New-Object -TypeName System.Threading.Mutex -ArgumentList $false, $mutexName
    $acquired = $false
    try {
        try {
            $acquired = $mutex.WaitOne([TimeSpan]::FromMinutes(30))
        }
        catch [System.Threading.AbandonedMutexException] {
            $acquired = $true
        }
        if (-not $acquired) {
            throw "timed out waiting to prepare the shared vcpkg tree"
        }
        if (Test-VcpkgTreeReady -Shared $shared -Required $required) {
            return
        }
        Write-Host "seeding shared vcpkg tree from $source"
        $parent = Split-Path -Parent $shared
        if (-not (Test-Path -LiteralPath $parent)) {
            $null = New-Item -ItemType Directory -Path $parent -Force
        }
        $robocopy = Get-Command robocopy -ErrorAction SilentlyContinue
        if ($robocopy) {
            & robocopy $source $shared /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
            if ($LASTEXITCODE -ge 8) {
                throw "robocopy failed with exit code $LASTEXITCODE while seeding $shared"
            }
        }
        else {
            Copy-Item -LiteralPath $source -Destination $shared -Recurse -Force
        }
        if (-not (Test-VcpkgTreeReady -Shared $shared -Required $required)) {
            throw "shared vcpkg tree at $shared is incomplete after seeding; missing one of: $($required -join ', ')"
        }
    }
    finally {
        if ($acquired) {
            $mutex.ReleaseMutex()
        }
        $mutex.Dispose()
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
    param([string]$Scope = "")
    $changed = @(Get-ChangedFiles)
    $prefixes = @(Get-ScopePrefixes $Scope)
    if ($prefixes.Count -gt 0) {
        $outside = @($changed | Where-Object { -not (Test-PathInScope $_ $prefixes) })
        $changed = @($changed | Where-Object { Test-PathInScope $_ $prefixes })
        if ($outside.Count -gt 0) {
            Write-Host "warning: $($outside.Count) changed file(s) outside -Scope are ignored:"
            $outside | Select-Object -First 10 | ForEach-Object { Write-Host "  $_" }
            if ($outside.Count -gt 10) {
                Write-Host "  ..."
            }
        }
        if ($changed.Count -eq 0) {
            Write-Host "no changed files inside -Scope"
            return "none"
        }
    }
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

    $physicsChanges = @($nonDocs | Where-Object {
            $_ -match "(^src[\\/]physics2d[\\/]|^include[\\/]hbn[\\/]physics2d[\\/]|^tests[\\/]unit[\\/]physics2d[\\/])"
        })
    if ($physicsChanges.Count -eq $nonDocs.Count) {
        return "physics"
    }
    $l10nChanges = @($nonDocs | Where-Object {
            $_ -match "(^src[\\/]l10n[\\/]|^include[\\/]hbn[\\/]l10n[\\/]|^tools[\\/]lang_pack[\\/]|^tests[\\/]unit[\\/]l10n[\\/]|^editor[\\/]l10n[\\/]|^src[\\/]editor[\\/]editor_localization|^include[\\/]hbn[\\/]editor[\\/]editor_localization|^tests[\\/]unit[\\/]editor[\\/]test_editor_localization)"
        })
    if ($l10nChanges.Count -eq $nonDocs.Count) {
        return "l10n"
    }
    $editorChanges = @($nonDocs | Where-Object {
            $_ -match "(^editor[\\/]|^src[\\/]editor[\\/]|^include[\\/]hbn[\\/]editor[\\/]|^tests[\\/]unit[\\/]editor[\\/]|^tests[\\/]integration[\\/]editor_|^tests[\\/]fixtures[\\/]editor[\\/])"
        })
    if ($editorChanges.Count -eq $nonDocs.Count) {
        return "editor"
    }
    $cliChanges = @($nonDocs | Where-Object {
            $_ -match "(^tools[\\/]hobi_cli[\\/]|^tools[\\/]hobi\.ps1$|^tests[\\/]integration[\\/](cli_(smoke\.cmake|demo_setup\.cmake|screenshot_check\.cpp|package\.cmake|package_game\.cpp|release\.cmake)|game_scene_runtime\.cmake)$|^templates[\\/]|^src[\\/]session[\\/]|^include[\\/]hbn[\\/]session[\\/]|^tests[\\/]unit[\\/]session[\\/]|^game[\\/])"
        })
    if ($cliChanges.Count -eq $nonDocs.Count) {
        return "cli"
    }
    $aiChanges = @($nonDocs | Where-Object {
            $_ -match "(^src[\\/](ai|nav)[\\/]|^include[\\/]hbn[\\/](ai|nav)[\\/]|^tools[\\/]nav_bake[\\/]|^tests[\\/]unit[\\/](ai|nav)[\\/]|^include[\\/]hbn[\\/]scene[\\/]ai_components\.hpp$|^tests[\\/]integration[\\/]packager_ai_assets\.cmake$)"
        })
    if ($aiChanges.Count -eq $nonDocs.Count) {
        return "ai"
    }
    $sandboxChanges = @($nonDocs | Where-Object {
            $_ -match "(^src[\\/](platform|plugin)[\\/]|^include[\\/]hbn[\\/](platform|plugin)[\\/]|^tests[\\/]unit[\\/](platform|plugin)[\\/])"
        })
    if ($sandboxChanges.Count -eq $nonDocs.Count) {
        return "sandbox"
    }

    $inputChanges = @($nonDocs | Where-Object {
            $_ -match "(^src[\\/]input[\\/]|^include[\\/]hbn[\\/]input[\\/]|^tests[\\/]unit[\\/]input[\\/]|^tests[\\/]integration[\\/](input_|cli_input_|frame_loop_smoke)|^tests[\\/]fixtures[\\/]input[\\/]|^tools[\\/]hobi_cli[\\/](commands_input|input_plan)\.[ch]pp$|^include[\\/]hbn[\\/]app[\\/]frame_loop\.hpp$|^src[\\/]app[\\/]frame_loop\.cpp$)"
        })
    if ($inputChanges.Count -eq $nonDocs.Count) {
        return "input"
    }
    if ($nonDocs | Where-Object {
            $_ -match "(CMakeLists\.txt$|^cmake[\\/]|^\.github[\\/]|^tests[\\/]perf[\\/]|^src[\\/]input[\\/]|^include[\\/]hbn[\\/]input[\\/]|^vcpkg\.json$|^vcpkg-configuration\.json$|^deps\.lock\.json$)"
        }) {
        return "full"
    }
    $uiChanges = @($nonDocs | Where-Object {
            $_ -match "(^src[\\/]ui[\\/]|^include[\\/]hbn[\\/]ui[\\/]|^tests[\\/]unit[\\/]ui[\\/]|^tests[\\/]integration[\\/]ui_(smoke\.cpp|pixel\.png)$|^src[\\/]render[\\/]ui_renderer\.cpp$|^include[\\/]hbn[\\/]render[\\/]ui_renderer\.hpp$)"
        })
    if ($uiChanges.Count -eq $nonDocs.Count) {
        return "ui"
    }
    if ($nonDocs | Where-Object {
            $_ -match "^tests[\\/]integration[\\/]" -and $_ -notmatch "render_smoke\.cpp$"
        }) {
        return "full"
    }

    $modes = @()
    if ($nonDocs | Where-Object {
            $_ -match "(^tests[\\/](golden)[\\/]|^tests[\\/]integration[\\/](render_smoke|ui_smoke)\.cpp$|^tests[\\/]unit[\\/](render|ui)[\\/]|^src[\\/](render|ui)[\\/]|^include[\\/]hbn[\\/](render|ui)[\\/]|^include[\\/]hbn[\\/]components[\\/]|^src[\\/]scene[\\/]render_sync\.cpp$)"
        }) {
        $modes += "render"
    }
    if ($nonDocs | Where-Object {
            $_ -match "(^src[\\/]animation[\\/]|^include[\\/]hbn[\\/]animation[\\/]|^tools[\\/](anim_retarget|anim_compress)[\\/]|^src[\\/]scene[\\/]animator\.cpp$|^include[\\/]hbn[\\/]scene[\\/]animator\.hpp$|^include[\\/]hbn[\\/]scene[\\/]components\.hpp$|^tests[\\/]unit[\\/](animation|animator|anim_retarget|anim_compress)[\\/])"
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
            $_ -match "(^src[\\/]vfx[\\/]|^include[\\/]hbn[\\/]vfx[\\/]|^tests[\\/]unit[\\/]vfx[\\/])"
        }) {
        $modes += "vfx"
    }
    if ($nonDocs | Where-Object {
            $_ -match "(^src[\\/]audio[\\/]|^include[\\/]hbn[\\/]audio[\\/]|^tests[\\/]unit[\\/]audio[\\/])"
        }) {
        $modes += "audio"
    }
    if ($nonDocs | Where-Object {
            $_ -match "(^src[\\/]video[\\/]|^include[\\/]hbn[\\/]video[\\/]|^include[\\/]hbn[\\/]scene[\\/]video_components\.hpp$|^tests[\\/]unit[\\/]video[\\/]|^tests[\\/]fixtures[\\/]video[\\/])"
        }) {
        $modes += "video"
    }
    $videoChanges = @($nonDocs | Where-Object {
            $_ -match "(^src[\\/]video[\\/]|^include[\\/]hbn[\\/]video[\\/]|^include[\\/]hbn[\\/]scene[\\/]video_components\.hpp$|^tests[\\/]unit[\\/]video[\\/]|^tests[\\/]fixtures[\\/]video[\\/])"
        })
    if ($videoChanges.Count -eq $nonDocs.Count) {
        return "video"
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
    $arguments = @("--build", $Directory)
    if (-not $Ninja) {
        $arguments += @("--config", $Label)
    }
    if ($Targets.Count -gt 0) {
        $arguments += "--target"
        $arguments += $Targets
    }
    if ($Parallel -gt 0) {
        $arguments += @("--parallel", "$Parallel")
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
    if ($Agent -and -not $Scope) {
        Write-Host "warning: -Agent with -Mode auto and no -Scope sees the whole working tree; pass -Mode <lane> or -Scope <paths>"
    }
    $Mode = Select-Mode -Scope $Scope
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
    "physics" {
        $buildTargets = @("hbn_physics2d_tests", "hbn_script_tests", "hbn_scene_tests")
        $testFilter = "^hbn\.(physics2d|script|scene)\."
    }
    "anim" {
        # HBN_HAS_ANIM only exists in the full build; build just the animation targets.
        $buildTargets = @("hbn_animation_tests", "hbn_animator_tests", "hbn_anim_retarget_tests", "hbn_anim_retarget", "hbn_anim_compress_tests", "hbn_anim_compress", "hbn_animator_bench")
        $testFilter = "^hbn\.(animation|animator|anim_retarget|anim_compress)\."
    }
    "camera" {
        $buildTargets = @("hbn_camera_tests")
        $testFilter = "^hbn\.camera\."
    }
    "timeline" {
        $buildTargets = @("hbn_timeline_tests")
        $testFilter = "^hbn\.timeline\."
    }
    "vfx" {
        $buildTargets = @("hbn_vfx_tests", "hbn_vfx_smoke")
        $testFilter = "^hbn\.vfx\."
    }
    "audio" {
        $buildTargets = @("hbn_audio_tests")
        $testFilter = "^hbn\.audio\."
    }
    { $_ -in @("data", "asset") } {
        $buildTargets = @("hbn_asset_tests", "hbn_asset_reload_tests", "hbn_asset_import_tests", "hbn_asset_language_pack_tests", "hbn_asset_variant_runtime", "hbn_scene_tests")
        $testFilter = "^hbn\.(asset|scene|asset_import)\."
        $testExclude = "^hbn\.asset\.sample_pack_create$"
    }
    "world" {
        $buildTargets = @("hbn_terrain_tests", "hbn_vegetation_tests", "hbn_streaming_tests", "hbn_water_tests")
        $testFilter = "^hbn\.(terrain|vegetation|streaming|water)\."
        $testExclude = "render system|chunk render|atlas residency|atlas registers|chunk meshes register|HLOD proxy|bake CLI|bench_stream|async loader, streaming provider and cell renderer"
    }
    "veg" {
        $buildTargets = @("hbn_vegetation_tests", "hbn_vegetation_render_smoke")
        $testFilter = "^hbn\.vegetation\.|^hbn\.render\.vegetation"
    }
    "render" {
        $buildTargets = @("hbn_render_tests", "hbn_render_stats_tests", "hbn_render_modernization_contract_tests", "hbn_render_capture_tests", "hbn_render_gpu_marker_tests", "hbn_render_dynamic_mesh_tests", "hbn_render_debug_draw_tests", "hbn_render_debug_shaders_tests", "hbn_scene_tests", "hbn_asset_tests", "hbn_render_smoke", "hbn_render_pick_smoke", "hbn_render_modernization_smoke", "hbn_render_pso_smoke", "hbn_secondary_session_smoke", "hbn_terrain_render_smoke", "hbn_terrain_lod_render_smoke", "hbn_terrain_splat_render_smoke", "hbn_terrain_character_render_smoke", "hbn_vegetation_render_smoke", "hbn_video_surface_smoke", "hbn_ui_tests", "hbn_ui_smoke")
        $testFilter = "^hbn\.(render|scene|asset|ui)\."
        $testExclude = "bench_|sample_pack_create"
    }
    "secondary" {
        $buildTargets = @("hbn_secondary_tests", "hbn_destruction_tests", "hbn_render_smoke",
            "hbn_secondary_session_smoke", "hbn_secondary_bench", "hbn_destruction_bench")
        $testFilter = "^hbn\.(secondary|destruction)\.|^hbn\.physics\..*soft body|^hbn\.scene\.(soft body|spring bone|scene and prefab round-trip destructibles)|^hbn\.packager\.secondary_assets$"
    }
    "ui" {
        $buildTargets = @("hbn_ui_tests", "hbn_ui_smoke")
        $testFilter = "^hbn\.ui\."
    }
    "editor" {
        $buildTargets = @("hbn_editor_tests", "hbn_editor_project_tests",
            "hbn_editor_animator_document_tests", "hbn_editor_asset_import_tests",
            "hbn_editor_material_tests", "hbn_editor_material_extract_tests",
            "hbn_editor_profiler_tests", "hbn_editor_l10n_tests",
            "hbn_editor_water_panel_tests", "hobi_editor", "hbn_packager")
        $testFilter = "^hbn\.editor\."
    }
    "l10n" {
        $buildTargets = @("hbn_l10n_tests", "hbn_editor_l10n_tests", "hbn_asset_language_pack_tests",
            "hbn_lang_pack_tests", "hbn_app_tests")
        $testFilter = "^hbn\.(l10n|app|editor\.l10n)\.|^hbn\.lang_pack\.|^hbn\.asset\.language pack|^hbn\.contract\.l10n_coverage$"
    }
    "debugtools" {
        $buildTargets = @("hbn_min_smoke", "hbn_render_capture_tests", "hbn_render_gpu_marker_tests",
            "hbn_diagnostics_tests", "hbn_editor_profiler_tests")
        $testFilter = "^hbn\.(render\.(gpu marker|frame capture)|diagnostics\.(cvar|console|debug_cvars)|editor\.profiler_model)|^hbn\.integration\.min_smoke$"
    }
    "cli" {
        $testDir = $StdDir
        $buildTargets = @("hobi_cli", "hobi_new_game", "hbn_editor_tests", "hbn_editor_project_tests",
            "hbn_cli_screenshot_check", "hbn_cli_package_game", "hbn_cli_scale_tests")
        if (Test-Path -LiteralPath (Join-Path $RepoRoot "src\session\CMakeLists.txt")) {
            $buildTargets += "hbn_session_tests"
        }
        $testFilter = "^hbn\.cli\.|^hbn\.editor\..*command (service|stack)|^hbn\.editor\.editor project|^hbn\.session\.|^hbn\.integration\.game_scene_runtime$"
    }
    "input" {
        $testDir = $StdDir
        $buildTargets = @("hbn_input_tests", "hbn_input_smoke", "hbn_input_gamepad_smoke",
            "hbn_input_stub_smoke", "hbn_cli_input_commands_tests", "hbn_cli_input_doctor_stub_tests")
        $testFilter = "^hbn\.(input\.|cli\.input\.)"
    }
    "video" {
        $testDir = $StdDir
        $buildTargets = @("hbn_video_tests")
        $testFilter = "^hbn\.video\."
    }
    "sandbox" {
        $buildTargets = @("hbn_platform_tests", "hbn_platform_smoke", "hbn_plugin_tests",
            "hbn_sandbox_ipc_child", "hbn_plugin_host", "hbn_hello_plugin")
        $testFilter = "^hbn\.(platform|plugin)\."
    }
    "ai" {
        $testDir = $StdDir
        $buildTargets = @("hbn_nav_tests", "hbn_ai_tests", "hbn_nav_bake", "hbn_ai_nav_bench")
        $testFilter = "^hbn\.(nav|ai)\.|^hbn\.contract\.(nav|ai)_matrix$"
    }
    "full" {
        # The full build already contains the standard suite; do not run it twice.
    }
}

$agentTier = ""
if ($Agent) {
    $agentTier = Get-AgentTier $Mode
    $agentLeaf = if ($Ninja) { "ninja-$agentTier" } else { $agentTier }
    $agentDirectory = Join-Path (Join-Path $RepoRoot "build\agents") (Join-Path $Agent $agentLeaf)
    if ($BuildDir) {
        $same = [string]::Equals(
            [System.IO.Path]::GetFullPath($BuildDir).TrimEnd('\'),
            [System.IO.Path]::GetFullPath($agentDirectory).TrimEnd('\'),
            [System.StringComparison]::OrdinalIgnoreCase)
        if (-not $same) {
            throw "-BuildDir is not supported with -Agent; the agent preset controls the build directory ($agentDirectory)"
        }
    }
    $testDir = $agentDirectory
    $normalized = $testDir.Replace('\', '/')
    if ($normalized -match '/build/(win-(debug|release)|render-smoke|full-debug)(/|$)') {
        throw "refusing to use shared build directory '$testDir' with -Agent"
    }
} elseif ($BuildDir) {
    $testDir = $BuildDir
}

if (-not $Agent -and -not $BuildDir -and $Mode -notin @("quick", "full")) {
    Write-Host "hint: multi-agent use '-Agent <name>' (or set HBN_AGENT); shared build dirs are for humans/CI"
}

if ($Filter) {
    $testFilter = $Filter
    $testExclude = ""
}

Write-Host "test mode: $Mode ($Config)"
if ($Agent) {
    Write-Host "agent: $Agent (lane $agentTier)"
    Write-Host "build dir: $testDir"
}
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

if ($Agent) {
    Invoke-WithBuildLock $testDir {
        if ($Reset) {
            if ($DryRun) {
                Write-Host "would reset $testDir"
            }
            elseif (Test-Path -LiteralPath $testDir) {
                Write-Host "resetting $testDir"
                Remove-Item -LiteralPath $testDir -Recurse -Force
            }
        }
        if ($Ninja) {
            Enter-VsDevEnvironment
            Enable-Ninja
        }
        Enable-CompilerCache
        Ensure-SharedVcpkg
        Ensure-AgentConfigured -Directory $testDir -Tier $agentTier -Reconfigure:$Reconfigure
        Assert-LaneCache $testDir $agentTier
        Build-Config $testDir $Config $buildTargets
        Test-Config $testDir $Config $testFilter $testExclude
    }
}
else {
    Build-Config $testDir $Config $buildTargets
    Test-Config $testDir $Config $testFilter $testExclude
}