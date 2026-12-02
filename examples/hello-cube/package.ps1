param(
    [string]$BuildDir = "build/win-release",
    [ValidateSet("Debug", "Release", "RelWithDebInfo")]
    [string]$Configuration = "Release",
    [string]$Output = "build/hello-cube-package",
    [string]$Version = "0.9.0",
    [switch]$SkipSmoke
)

$ErrorActionPreference = "Stop"

$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
function Resolve-RepoPath {
    param([string]$Path)
    if ([IO.Path]::IsPathRooted($Path)) {
        return [IO.Path]::GetFullPath($Path)
    }
    return [IO.Path]::GetFullPath((Join-Path $root $Path))
}

$BuildDir = Resolve-RepoPath $BuildDir
$Output = Resolve-RepoPath $Output
$exampleDir = Join-Path $BuildDir "examples/hello-cube/$Configuration"
$scriptDir = Join-Path $BuildDir "examples/hello-cube/scripts"
$assetsDir = Join-Path $BuildDir "examples/hello-cube/assets/package/windows/hello_cube/1.0.0"
$executable = Join-Path $exampleDir "hbn_example_hello_cube.exe"

if (-not (Test-Path -LiteralPath $executable)) {
    throw "example executable not found: $executable"
}
if (-not (Test-Path -LiteralPath (Join-Path $scriptDir "HelloCube.Scripts.dll"))) {
    throw "example scripts not found: $scriptDir"
}
if (-not (Test-Path -LiteralPath $assetsDir)) {
    throw "example assets not found: $assetsDir"
}

if (Test-Path -LiteralPath $Output) {
    Remove-Item -LiteralPath $Output -Recurse -Force
}
New-Item -ItemType Directory -Path (Join-Path $Output "scripts") -Force | Out-Null
New-Item -ItemType Directory -Path (Join-Path $Output "assets") -Force | Out-Null

Copy-Item -LiteralPath $executable -Destination $Output
foreach ($dll in Get-ChildItem -LiteralPath $exampleDir -File -Filter "*.dll") {
    Copy-Item -LiteralPath $dll.FullName -Destination $Output
}
foreach ($script in Get-ChildItem -LiteralPath $scriptDir -File |
         Where-Object { $_.Extension -in ".dll", ".json" }) {
    Copy-Item -LiteralPath $script.FullName -Destination (Join-Path $Output "scripts")
}
Copy-Item -Path (Join-Path $assetsDir "*") -Destination (Join-Path $Output "assets") -Recurse

$packageJson = @"
{
  "schema": 1,
  "package": "hello-cube",
  "version": "$Version",
  "runtime": "hbn_example_hello_cube.exe",
  "assets": "assets",
  "launch": "run.bat"
}
"@
[IO.File]::WriteAllText((Join-Path $Output "package.json"), $packageJson,
    (New-Object System.Text.UTF8Encoding($false)))

$runBat = @"
@echo off
setlocal
"%~dp0hbn_example_hello_cube.exe" "--assets-root=%~dp0assets" "--package=hello_cube" "--script-assembly=%~dp0scripts\HelloCube.Scripts.dll" "--script-runtime-config=%~dp0scripts\Hobi.Scripting.runtimeconfig.json" "--script-bootstrap=%~dp0scripts\Hobi.Scripting.dll" "--script-class=SpinScript" %*
exit /b %ERRORLEVEL%
"@
[IO.File]::WriteAllText((Join-Path $Output "run.bat"), $runBat,
    (New-Object System.Text.UTF8Encoding($false)))

if (-not $SkipSmoke) {
    $process = Start-Process -FilePath "cmd.exe" `
        -ArgumentList @("/c", "run.bat --headless --frames=3") `
        -WorkingDirectory $Output `
        -Wait `
        -PassThru `
        -NoNewWindow
    if ($process.ExitCode -ne 0) {
        throw "packaged example smoke failed with exit code $($process.ExitCode)"
    }
}

$zip = Join-Path (Split-Path -Parent $Output) "hello-cube-$Version-win64.zip"
if (Test-Path -LiteralPath $zip) {
    Remove-Item -LiteralPath $zip -Force
}
Compress-Archive -Path (Join-Path $Output "*") -DestinationPath $zip
$hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
Write-Output "hello-cube package: $Output"
Write-Output "hello-cube zip: $zip"
Write-Output "$hash  $(Split-Path -Leaf $zip)"
exit 0
