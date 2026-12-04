param(
    [string]$BuildDir = "build/win-release",
    [string]$Version = "0.1.0",
    [string]$Output = "build/csharp-slice-package"
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$cli = Join-Path $root $BuildDir "tools/hobi_cli/hobi_cli.exe"
$project = $PSScriptRoot
$out = if ([IO.Path]::IsPathRooted($Output)) { $Output } else { Join-Path $root $Output }
if (-not (Test-Path -LiteralPath $cli)) { throw "hobi_cli not found: $cli" }
Push-Location $project
try {
    & $cli script build --project $project --json
    if ($LASTEXITCODE -ne 0) { throw "script build failed" }
    & $cli package build --project $project --output=$out --version=$Version --json
    if ($LASTEXITCODE -ne 0) { throw "package build failed" }
    & $cli package verify --dir=$out --json
    if ($LASTEXITCODE -ne 0) { throw "package verify failed" }
}
finally {
    Pop-Location
}
