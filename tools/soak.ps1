param(
    [string]$Executable = "",
    [int]$Frames = 216000,
    [int]$SampleSeconds = 60,
    [int]$WarmupSeconds = 5,
    [string]$Configuration = "Debug",
    [double]$MaxGrowthMB = 1.0,
    [string]$AssetRoot = "",
    [string]$Package = "hbn_sample",
    [string[]]$ExtraArgs = @()
)

$ErrorActionPreference = "Stop"

if (-not $Executable) {
    $root = Split-Path -Parent $PSScriptRoot
    $candidates = @(
        (Join-Path $root "build/render-smoke/game/$Configuration/hobi_new_game.exe"),
        (Join-Path $root "build/full-debug/game/$Configuration/hobi_new_game.exe")
    )
    $Executable = $candidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
}

if (-not $Executable -or -not (Test-Path -LiteralPath $Executable)) {
    throw "soak executable not found: $Executable"
}

$arguments = @("--headless", "--realtime", "--frames=$Frames")
if ($AssetRoot) {
    $arguments += "--assets-root=$AssetRoot"
    $arguments += "--package=$Package"
}
$arguments += $ExtraArgs

$process = Start-Process -FilePath $Executable `
    -ArgumentList $arguments `
    -PassThru

$samples = @()
$baseline = 0.0
$peak = 0.0
try {
    if ($WarmupSeconds -gt 0) {
        Start-Sleep -Seconds $WarmupSeconds
    }
    while (-not $process.HasExited) {
        $process.Refresh()
        $memoryMB = [math]::Round($process.PrivateMemorySize64 / 1MB, 3)
        if ($samples.Count -eq 0) {
            $baseline = $memoryMB
        }
        $peak = [math]::Max($peak, $memoryMB)
        $samples += $memoryMB
        $timestamp = Get-Date -Format "HH:mm:ss"
        Write-Output "$timestamp frames=$Frames memory=${memoryMB}MB"
        Start-Sleep -Seconds $SampleSeconds
    }
    $process.WaitForExit()
} finally {
    if (-not $process.HasExited) {
        $process.Kill()
        $process.WaitForExit()
    }
}

$exitCode = $process.ExitCode
if ($exitCode -ne 0) {
    throw "soak process exited with code $exitCode"
}
if ($samples.Count -eq 0) {
    throw "soak produced no memory samples"
}

$growth = [math]::Round($peak - $baseline, 3)
$final = if ($samples.Count -gt 0) { $samples[-1] } else { 0.0 }
Write-Output "soak: samples=$($samples.Count) baseline=${baseline}MB final=${final}MB peak=${peak}MB growth=${growth}MB"

if ($growth -gt $MaxGrowthMB) {
    throw "soak memory growth $growth MB exceeds $MaxGrowthMB MB"
}
