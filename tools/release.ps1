param(
    [ValidateSet("Debug", "Release", "RelWithDebInfo")]
    [string]$Configuration = "Release",
    [string]$BuildDir = "build/win-release",
    [string]$ArtifactDir = "build/release-artifacts",
    [string]$Package = "hbn_sample",
    [string]$Version = "0.0.0-dev",
    [string]$AssetsDir = "",
    [string]$ScriptAssembly = "",
    [string]$ScriptRuntimeConfig = "",
    [string]$ScriptBootstrap = "",
    [string]$ScriptClass = "",
    [string]$Preset = "win-release",
    [switch]$Configure,
    [switch]$SkipBuild,
    [switch]$SkipTests,
    [switch]$SkipPackage,
    [switch]$SkipExample,
    [switch]$SkipSymbols,
    [switch]$SkipSmoke,
    [switch]$SkipSceneCheck,
    [int]$SoakSeconds = 0
)

$ErrorActionPreference = "Stop"
if ($env:CL -notmatch '(^|\s)/FS(\s|$)') {
    $env:CL = "$env:CL /FS".Trim()
}

$root = Split-Path -Parent $PSScriptRoot
function Resolve-RepoPath {
    param([string]$Path)
    if ([IO.Path]::IsPathRooted($Path)) {
        return [IO.Path]::GetFullPath($Path)
    }
    return [IO.Path]::GetFullPath((Join-Path $root $Path))
}

function Invoke-Checked {
    param([string]$Description, [scriptblock]$Command)
    & $Command
    $code = $LASTEXITCODE
    if ($code -ne 0) {
        throw "$Description failed with exit code $code"
    }
}

function Find-BuiltFile {
    param([string]$Name)
    $found = @(Get-ChildItem -LiteralPath $BuildDir -Recurse -File -Filter $Name)
    if ($found.Count -eq 0) {
        throw "built file not found under ${BuildDir}: $Name"
    }
    $preferred = @($found | Where-Object { $_.FullName -match "\\$Configuration\\" })
    $selected = if ($preferred.Count -gt 0) { $preferred[0] } else { $found[0] }
    return $selected.FullName
}

function Write-Utf8NoBom {
    param([string]$Path, [string]$Text)
    $encoding = New-Object System.Text.UTF8Encoding($false)
    [IO.File]::WriteAllText($Path, $Text, $encoding)
}

$BuildDir = Resolve-RepoPath $BuildDir
$ArtifactDir = Resolve-RepoPath $ArtifactDir
if ($AssetsDir) {
    $AssetsDir = Resolve-RepoPath $AssetsDir
}

if (-not (Test-Path -LiteralPath "$BuildDir\CMakeCache.txt")) {
    throw "build directory is not configured: $BuildDir"
}

if ($Configure) {
    Invoke-Checked "configure" { cmake --preset $Preset }
}
Invoke-Checked "ffmpeg license check" {
    & (Join-Path $PSScriptRoot "verify-ffmpeg-license.ps1") -BuildDir $BuildDir
}
if (-not $SkipBuild) {
    Invoke-Checked "build" { cmake --build $BuildDir --config $Configuration --parallel }
}
if (-not $SkipTests) {
    Invoke-Checked "tests" {
        ctest --test-dir $BuildDir -C $Configuration --timeout 120 --output-on-failure
    }
}

$game = Find-BuiltFile "hobi_new_game.exe"
$gameDir = Split-Path -Parent $game
$packager = $null
if (-not $SkipPackage) {
    $packager = Find-BuiltFile "hbn_packager.exe"
}

if (-not (Test-Path -LiteralPath $ArtifactDir)) {
    New-Item -ItemType Directory -Path $ArtifactDir | Out-Null
}

$packageOutput = Join-Path $ArtifactDir "package"
$fixtureRoot = Join-Path $ArtifactDir "fixture"
if (-not $SkipPackage) {
    foreach ($old in @($packageOutput, $fixtureRoot)) {
        if (Test-Path -LiteralPath $old) {
            Remove-Item -LiteralPath $old -Recurse -Force
        }
    }
    if (-not $AssetsDir) {
        if ($Package -ne "hbn_sample") {
            throw "the generated fixture only provides hbn_sample; pass -AssetsDir for $Package"
        }
        $samplePack = Find-BuiltFile "hbn_sample_pack.exe"
        Invoke-Checked "sample fixture" { & $samplePack $fixtureRoot }
        $AssetsDir = Join-Path $fixtureRoot "package/windows/$Package/1.0.0"
    }
    if (-not (Test-Path -LiteralPath $AssetsDir)) {
        throw "asset directory does not exist: $AssetsDir"
    }

    $packagerArgs = @(
        "--game=$game",
        "--runtime-dir=$gameDir",
        "--assets=$AssetsDir",
        "--output=$packageOutput",
        "--package=$Package",
        "--package-version=$Version",
        "--force"
    )
    if ($ScriptAssembly -or $ScriptRuntimeConfig -or $ScriptBootstrap -or $ScriptClass) {
        if (-not $ScriptAssembly -or -not $ScriptRuntimeConfig -or -not $ScriptBootstrap) {
            throw "script assembly, runtime config and bootstrap must be provided together"
        }
        $packagerArgs += "--script-assembly=$(Resolve-RepoPath $ScriptAssembly)"
        $packagerArgs += "--script-runtime-config=$(Resolve-RepoPath $ScriptRuntimeConfig)"
        $packagerArgs += "--script-bootstrap=$(Resolve-RepoPath $ScriptBootstrap)"
        if ($ScriptClass) {
            $packagerArgs += "--script-class=$ScriptClass"
        }
    }
    Invoke-Checked "package" { & $packager @packagerArgs }
    if (-not (Test-Path -LiteralPath (Join-Path $packageOutput "run.bat"))) {
        throw "packager did not produce run.bat in $packageOutput"
    }

    if (-not $SkipSmoke) {
        $smoke = @("--headless", "--frames=3", "--no-audio")
        if (-not $SkipSceneCheck) {
            $smoke += "--expect-scene"
        }
        if ($ScriptClass) {
            $smoke += "--script-expect-instances=1"
        }
        $process = Start-Process -FilePath "cmd.exe" `
            -ArgumentList @("/c", "run.bat $($smoke -join ' ')") `
            -WorkingDirectory $packageOutput `
            -Wait `
            -PassThru `
            -NoNewWindow
        if ($process.ExitCode -ne 0) {
            throw "packaged smoke run failed with exit code $($process.ExitCode)"
        }
    }
}

$symbolsDir = Join-Path $ArtifactDir "symbols"
$symbolsZip = $null
if (-not $SkipSymbols) {
    if (Test-Path -LiteralPath $symbolsDir) {
        Remove-Item -LiteralPath $symbolsDir -Recurse -Force
    }
    New-Item -ItemType Directory -Path $symbolsDir | Out-Null

    $gamePdb = Join-Path $gameDir "hobi_new_game.pdb"
    if (-not (Test-Path -LiteralPath $gamePdb)) {
        throw "game PDB is missing: $gamePdb (configure with -DHBN_MSVC_DEBUG_INFO=ON)"
    }
    Copy-Item -LiteralPath $gamePdb -Destination $symbolsDir

    if (Test-Path -LiteralPath $packageOutput) {
        $pdbIndex = @{}
        foreach ($pdb in Get-ChildItem -LiteralPath $BuildDir -Recurse -File -Filter "*.pdb") {
            if (-not $pdbIndex.ContainsKey($pdb.BaseName)) {
                $pdbIndex[$pdb.BaseName] = $pdb.FullName
            }
        }
        foreach ($dll in Get-ChildItem -LiteralPath $packageOutput -File -Filter "*.dll") {
            if ($pdbIndex.ContainsKey($dll.BaseName)) {
                Copy-Item -LiteralPath $pdbIndex[$dll.BaseName] -Destination $symbolsDir -Force
            }
        }
    }

    $symbolFiles = @(Get-ChildItem -LiteralPath $symbolsDir -File)
    if ($symbolFiles.Count -eq 0) {
        throw "no PDB files were collected for release symbols"
    }
    $symbolsZip = Join-Path $ArtifactDir "hobi_new-$Version-win64-symbols.zip"
    if (Test-Path -LiteralPath $symbolsZip) {
        Remove-Item -LiteralPath $symbolsZip -Force
    }
    Compress-Archive -Path (Join-Path $symbolsDir "*") -DestinationPath $symbolsZip
}

$packageZip = $null
if (-not $SkipPackage) {
    $packageZip = Join-Path $ArtifactDir "hobi_new-$Version-win64.zip"
    if (Test-Path -LiteralPath $packageZip) {
        Remove-Item -LiteralPath $packageZip -Force
    }
    Compress-Archive -Path (Join-Path $packageOutput "*") -DestinationPath $packageZip
}

$exampleZip = $null
if (-not $SkipPackage -and -not $SkipExample) {
    $exampleExe = Join-Path $BuildDir "examples/hello-cube/$Configuration/hbn_example_hello_cube.exe"
    if (Test-Path -LiteralPath $exampleExe) {
        $examplePackageOutput = Join-Path $ArtifactDir "hello-cube-package"
        $exampleArgs = @{
            BuildDir = $BuildDir
            Configuration = $Configuration
            Output = $examplePackageOutput
            Version = $Version
        }
        if ($SkipSmoke) {
            $exampleArgs.SkipSmoke = $true
        }
        Invoke-Checked "hello-cube package" {
            & (Join-Path $root "examples/hello-cube/package.ps1") @exampleArgs
        }
        $exampleZip = Join-Path $ArtifactDir "hello-cube-$Version-win64.zip"
        if (-not (Test-Path -LiteralPath $exampleZip)) {
            throw "hello-cube package did not produce a zip: $exampleZip"
        }
    } else {
        Write-Output "hello-cube package: skipped (example executable not built)"
    }
}

if (-not $SkipSmoke -and $packageZip) {
    $archiveSmokeDir = Join-Path $ArtifactDir "archive-smoke"
    if (Test-Path -LiteralPath $archiveSmokeDir) {
        Remove-Item -LiteralPath $archiveSmokeDir -Recurse -Force
    }
    try {
        Expand-Archive -LiteralPath $packageZip -DestinationPath $archiveSmokeDir
        $smoke = @("--headless", "--frames=3", "--no-audio")
        if (-not $SkipSceneCheck) {
            $smoke += "--expect-scene"
        }
        if ($ScriptClass) {
            $smoke += "--script-expect-instances=1"
        }
        $process = Start-Process -FilePath "cmd.exe" `
            -ArgumentList @("/c", "run.bat $($smoke -join ' ')") `
            -WorkingDirectory $archiveSmokeDir `
            -Wait `
            -PassThru `
            -NoNewWindow
        if ($process.ExitCode -ne 0) {
            throw "extracted release zip smoke run failed with exit code $($process.ExitCode)"
        }
    } finally {
        if (Test-Path -LiteralPath $archiveSmokeDir) {
            Remove-Item -LiteralPath $archiveSmokeDir -Recurse -Force
        }
    }
}

if (-not $SkipSmoke -and $exampleZip) {
    $exampleArchiveSmokeDir = Join-Path $ArtifactDir "hello-cube-archive-smoke"
    if (Test-Path -LiteralPath $exampleArchiveSmokeDir) {
        Remove-Item -LiteralPath $exampleArchiveSmokeDir -Recurse -Force
    }
    try {
        Expand-Archive -LiteralPath $exampleZip -DestinationPath $exampleArchiveSmokeDir
        $process = Start-Process -FilePath "cmd.exe" `
            -ArgumentList @("/c", "run.bat --headless --frames=3") `
            -WorkingDirectory $exampleArchiveSmokeDir `
            -Wait `
            -PassThru `
            -NoNewWindow
        if ($process.ExitCode -ne 0) {
            throw "extracted hello-cube zip smoke run failed with exit code $($process.ExitCode)"
        }
    } finally {
        if (Test-Path -LiteralPath $exampleArchiveSmokeDir) {
            Remove-Item -LiteralPath $exampleArchiveSmokeDir -Recurse -Force
        }
    }
}

if ($SoakSeconds -gt 0) {
    if ($SkipPackage -or -not $AssetsDir) {
        throw "soak requires a packaged build and assets"
    }
    $soakArgs = @("--expect-scene")
    if ($ScriptClass) {
        $soakArgs += "--script-expect-instances=1"
    }
    Invoke-Checked "soak" {
        & (Join-Path $root "tools/soak.ps1") `
            -Executable $game `
            -Frames ($SoakSeconds * 60) `
            -SampleSeconds 60 `
            -WarmupSeconds 5 `
            -Configuration $Configuration `
            -AssetRoot $AssetsDir `
            -Package $Package `
            -ExtraArgs $soakArgs
    }
}

$commit = ""
$dirty = $false
try {
    $commit = (& git -C $root rev-parse --short HEAD 2>$null | Select-Object -First 1)
    $dirty = [bool](& git -C $root status --porcelain 2>$null | Select-Object -First 1)
} catch {
    $commit = ""
}

$artifacts = @()
foreach ($file in @($packageZip, $exampleZip, $symbolsZip)) {
    if ($file -and (Test-Path -LiteralPath $file)) {
        $hash = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
        $artifacts += [ordered]@{
            file = Split-Path -Leaf $file
            bytes = (Get-Item -LiteralPath $file).Length
            sha256 = $hash
        }
    }
}

$manifest = [ordered]@{
    name = "hobi_new"
    version = $Version
    package = $Package
    example = if ($exampleZip) { "hello-cube" } else { "" }
    configuration = $Configuration
    commit = $commit
    dirty = $dirty
    generatedAt = (Get-Date).ToUniversalTime().ToString("o")
    tests = (-not $SkipTests)
    packaged = (-not $SkipPackage)
    smoke = (-not $SkipPackage -and -not $SkipSmoke)
    artifacts = $artifacts
}
$manifestPath = Join-Path $ArtifactDir "release-manifest.json"
Write-Utf8NoBom $manifestPath ($manifest | ConvertTo-Json -Depth 5)

$checksumLines = @()
foreach ($file in @($packageZip, $exampleZip, $symbolsZip, $manifestPath)) {
    if ($file -and (Test-Path -LiteralPath $file)) {
        $hash = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
        $checksumLines += "$hash  $(Split-Path -Leaf $file)"
    }
}
Write-Utf8NoBom (Join-Path $ArtifactDir "SHA256SUMS") (($checksumLines -join "`n") + "`n")

Write-Output "release rehearsal: version=$Version configuration=$Configuration"
Write-Output "artifacts: $ArtifactDir"
foreach ($line in $checksumLines) {
    Write-Output $line
}
exit 0
