param(
    [string]$BuildDir = "build/win-release",
    [string]$Cli = "",
    [int]$Frames = 3
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrEmpty($Cli)) {
    $Cli = Join-Path $root $BuildDir "tools/hobi_cli/hobi_cli.exe"
}
if (-not (Test-Path -LiteralPath $Cli)) {
    throw "hobi_cli not found: $Cli"
}
$project = $PSScriptRoot
$report = Join-Path $project "build/run.json"
$shot = Join-Path $project "build/run.png"
Push-Location $project
try {
    & $Cli script build --project $project --json
    if ($LASTEXITCODE -ne 0) { throw "script build failed" }
    & $Cli run --project $project --headless --frames=$Frames --report-json=$report --json
    if ($LASTEXITCODE -ne 0) { throw "headless run failed" }
    if (-not (Test-Path -LiteralPath $report)) { throw "run report missing" }
    $text = Get-Content -LiteralPath $report -Raw
    if ($text -notmatch '"ok"\s*:\s*true') { throw "run report not ok" }
    & $Cli run --project $project --window --frames=2 --screenshot=$shot --report-json=(Join-Path $project "build/screenshot.json") --json
    if ($LASTEXITCODE -ne 0) { throw "screenshot run failed" }
    if (-not (Test-Path -LiteralPath $shot)) { throw "screenshot missing" }
    Write-Output "csharp-slice verification passed"
}
finally {
    Pop-Location
}
