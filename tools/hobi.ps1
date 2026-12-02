[CmdletBinding()]
param(
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]] $CliArguments
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = $env:HOBI_CLI

if ([string]::IsNullOrWhiteSpace($exe)) {
    $buildRoot = Join-Path $root 'build'
    $candidates = Get-ChildItem -LiteralPath $buildRoot -Filter hobi_cli.exe -File -Recurse `
        -ErrorAction SilentlyContinue |
        Sort-Object -Property LastWriteTime -Descending
    if (-not $candidates) {
        [Console]::Error.WriteLine("hobi.ps1: hobi_cli.exe not found under $buildRoot; build the hobi_cli target or set HOBI_CLI")
        exit 7
    }
    $exe = $candidates[0].FullName
}

& $exe @CliArguments
exit $LASTEXITCODE
