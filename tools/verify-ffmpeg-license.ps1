<#
.SYNOPSIS
    Rejects a GPL/nonfree FFmpeg build configured through HBN_FFMPEG_ROOT.

.DESCRIPTION
    Release packages copy the FFmpeg DLLs from the configured FFmpeg root.
    The project ships FFmpeg dynamically under LGPL terms, so a GPL-enabled
    build (for example one using x264/x265) must never be packaged. vcpkg
    builds are checked separately by the dependency owner.

.PARAMETER BuildDir
    Configured CMake build directory containing CMakeCache.txt.

.EXAMPLE
    .\tools\verify-ffmpeg-license.ps1 -BuildDir build\win-release
#>
param(
    [Parameter(Mandatory = $true)]
    [string]$BuildDir
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath "$BuildDir\CMakeCache.txt")) {
    throw "build directory is not configured: $BuildDir"
}

$ffmpegRoot = $null
foreach ($line in Get-Content -LiteralPath "$BuildDir\CMakeCache.txt") {
    if ($line -match '^HBN_FFMPEG_ROOT:PATH=(.*)$') {
        $ffmpegRoot = $Matches[1].Trim()
        break
    }
}

if ([string]::IsNullOrWhiteSpace($ffmpegRoot)) {
    Write-Host "FFmpeg license check: no external HBN_FFMPEG_ROOT; verify the vcpkg FFmpeg package and notices before shipping."
    exit 0
}

$ffmpeg = Join-Path $ffmpegRoot "bin\ffmpeg.exe"
if (Test-Path -LiteralPath $ffmpeg) {
    $version = & $ffmpeg -version 2>&1
    if ($LASTEXITCODE -ne 0) {
        throw "failed to read FFmpeg version from $ffmpeg"
    }
    $configuration = @($version | Where-Object { $_ -match '^configuration:' }) | Select-Object -First 1
    if (-not $configuration) {
        throw "FFmpeg version output has no configuration line: $ffmpeg"
    }
    if ($configuration -match '--enable-gpl|--enable-nonfree') {
        throw "FFmpeg at $ffmpegRoot is GPL/nonfree; release packaging requires an LGPL build (disable x264/x265 and other GPL/nonfree components)."
    }
} else {
    $avutil = @(Get-ChildItem -LiteralPath (Join-Path $ffmpegRoot "bin") -Filter "avutil*.dll" -File -ErrorAction SilentlyContinue)
    if ($avutil.Count -eq 0) {
        throw "HBN_FFMPEG_ROOT has neither bin\ffmpeg.exe nor bin\avutil*.dll for license inspection: $ffmpegRoot"
    }
    $bytes = [IO.File]::ReadAllBytes($avutil[0].FullName)
    $text = [Text.Encoding]::ASCII.GetString($bytes)
    if ($text -match '--enable-gpl|--enable-nonfree') {
        throw "FFmpeg at $ffmpegRoot is GPL/nonfree; release packaging requires an LGPL build (disable x264/x265 and other GPL/nonfree components)."
    }
}

Write-Host "FFmpeg license check passed: $ffmpegRoot"
exit 0
