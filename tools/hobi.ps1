[CmdletBinding()]
param(
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]] $CliArguments
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = $env:HOBI_CLI

if (-not [string]::IsNullOrWhiteSpace($exe)) {
    if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) {
        [Console]::Error.WriteLine("hobi.ps1: HOBI_CLI does not point to a file: $exe")
        exit 7
    }
    $exe = (Resolve-Path -LiteralPath $exe).Path
} else {
    $buildRoot = Join-Path $root 'build'
    $patterns = @(
        (Join-Path $buildRoot '*\tools\hobi_cli\*\hobi_cli.exe'),
        (Join-Path $buildRoot 'agents\*\*\tools\hobi_cli\*\hobi_cli.exe')
    )
    $candidates = foreach ($pattern in $patterns) {
        Get-ChildItem -Path $pattern -File -ErrorAction SilentlyContinue
    }
    $candidates = $candidates | Sort-Object -Property LastWriteTime -Descending
    if (-not $candidates) {
        [Console]::Error.WriteLine("hobi.ps1: hobi_cli.exe not found under $buildRoot; build the hobi_cli target or set HOBI_CLI")
        exit 7
    }
    $exe = $candidates[0].FullName
}

& $exe @CliArguments
exit $LASTEXITCODE
