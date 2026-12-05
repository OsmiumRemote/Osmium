<#
.SYNOPSIS
    One-command Android arm64 (aarch64) release build for the Osmium mobile client.

.DESCRIPTION
    Builds the Flutter app under mobile\ as an arm64-v8a APK, the same way
    .github/workflows/Build Mobile.yml does it, but on a local machine:

      1. locates the Flutter SDK (PATH, -FlutterExe or the usual install spots)
      2. writes mobile\android\key.properties when a keystore is given, so the
         release build is signed with the real key instead of the debug key
      3. runs "flutter pub get" and
         "flutter build apk --release --target-platform=android-arm64"
      4. verifies the APK really contains lib/arm64-v8a and nothing else
      5. copies the artifacts next to each other with the version and the short
         commit in the file name

    Without a keystore the build still works, but Gradle falls back to the
    debug key: such an APK cannot update an installed release.

    If the current shell exports the same variable twice with different casing
    (HTTPS_PROXY and https_proxy), the JVM can fail with a duplicate
    environment key. The script removes the duplicated spelling first.

.PARAMETER KeystorePath
    Release keystore (.keystore or .jks). When given, key.properties is written
    from -StorePassword, -KeyAlias and -KeyPassword.

.PARAMETER StorePassword
    Password of the keystore itself.

.PARAMETER KeyAlias
    Alias of the signing key inside the keystore. Default: osmium.

.PARAMETER KeyPassword
    Password of the signing key. Default: the same as -StorePassword.

.PARAMETER AppBundle
    Also build the App Bundle (.aab) for the Play Store.

.PARAMETER SplitPerAbi
    Also split the APK per ABI (produces app-arm64-v8a-release.apk).

.PARAMETER DebugBuild
    Build the debug variant instead of the release one.

.PARAMETER FlutterExe
    Path to flutter.bat. Default: found on PATH or in the usual install spots.

.PARAMETER OutputDir
    Where the artifacts are copied to. Default: mobile\build\output.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\build-android-arm64.ps1 `
        -KeystorePath "F:\other\Android\android_key\keystore\zako-key.keystore" `
        -StorePassword "secret" -KeyAlias "zako"

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\build-android-arm64.ps1 -DebugBuild
#>

[CmdletBinding()]
param(
    [string]$KeystorePath,
    [string]$StorePassword,
    [string]$KeyAlias = "shirkneko",
    [string]$KeyPassword,
    [string]$FlutterExe,
    [string]$OutputDir,
    [switch]$AppBundle,
    [switch]$SplitPerAbi,
    [switch]$DebugBuild
)

$ErrorActionPreference = "Stop"

# The secrets never belong in this file: they are read from the environment
# (the same names the CI uses) or from the git-ignored key.properties.
if (-not $StorePassword) { $StorePassword = $env:ANDROID_KEYSTORE_PASSWORD }
if (-not $KeyPassword) { $KeyPassword = $env:ANDROID_KEY_PASSWORD }
if ($env:ANDROID_KEY_ALIAS) { $KeyAlias = $env:ANDROID_KEY_ALIAS }

$repoRoot = Split-Path -Parent $PSScriptRoot
$mobileDir = Join-Path $repoRoot "mobile"
$androidDir = Join-Path $mobileDir "android"
$keyProps = Join-Path $androidDir "key.properties"

function Write-Step {
    param([string]$Text)
    Write-Host ""
    Write-Host "==> $Text" -ForegroundColor Cyan
}

function Write-Ok {
    param([string]$Text)
    Write-Host "    $Text" -ForegroundColor Green
}

function Write-Note {
    param([string]$Text)
    Write-Host "    $Text" -ForegroundColor Yellow
}

function Fail {
    param([string]$Text)
    Write-Host ""
    Write-Host "ERROR: $Text" -ForegroundColor Red
    exit 1
}

# ---------------------------------------------------------------------------
# Tool discovery
# ---------------------------------------------------------------------------
function Find-FlutterExe {
    param([string]$Explicit)

    if ($Explicit) {
        if (-not (Test-Path $Explicit)) { Fail "flutter not found at $Explicit" }
        return $Explicit
    }

    $onPath = Get-Command flutter -ErrorAction SilentlyContinue
    if ($onPath) { return $onPath.Source }

    $candidates = @(
        (Join-Path $env:TEMP "flutter-sdk\flutter\bin\flutter.bat"),
        (Join-Path $env:LOCALAPPDATA "flutter\bin\flutter.bat"),
        (Join-Path $env:USERPROFILE "flutter\bin\flutter.bat"),
        (Join-Path $env:ProgramFiles "flutter\bin\flutter.bat"),
        "C:\src\flutter\bin\flutter.bat"
    )
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path $candidate)) { return $candidate }
    }
    return $null
}

function Find-AndroidSdk {
    $candidates = @(
        $env:ANDROID_SDK_ROOT,
        $env:ANDROID_HOME,
        (Join-Path $env:LOCALAPPDATA "Android\Sdk"),
        (Join-Path $env:USERPROFILE "AppData\Local\Android\Sdk"),
        "D:\.gradle\android_sdk",
        "C:\Android\Sdk"
    )
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path $candidate)) { return $candidate }
    }
    return $null
}

function Remove-DuplicateEnvironment {
    # .NET and the JVM both trip over the same variable exported twice with a
    # different case; keep the first spelling and drop the others.
    $seen = @{}
    $drop = @()
    foreach ($entry in [Environment]::GetEnvironmentVariables("Process").GetEnumerator()) {
        $key = [string]$entry.Key
        $lower = $key.ToLowerInvariant()
        if ($seen.ContainsKey($lower)) {
            $drop += $key
        }
        else {
            $seen[$lower] = $key
        }
    }
    foreach ($key in $drop) {
        try { Remove-Item "Env:$key" -Force -ErrorAction Stop } catch { }
    }
    return $drop.Count
}

function Get-ShortCommit {
    $sha = & git -C $repoRoot rev-parse --short HEAD 2>$null
    if ($sha) { return ([string]$sha).Trim() }
    return ""
}

function Get-MobileVersion {
    $pubspec = Join-Path $mobileDir "pubspec.yaml"
    if (-not (Test-Path $pubspec)) { return "1.0.0" }
    $line = Get-Content $pubspec | Where-Object { $_ -match '^\s*version:' } | Select-Object -First 1
    if (-not $line) { return "1.0.0" }
    $value = ($line -replace '^\s*version:\s*', '').Trim()
    if ($value -match '^([0-9.]+)') { return $Matches[1] }
    return "1.0.0"
}

function Get-ApkAbis {
    param([string]$ApkPath)
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [System.IO.Compression.ZipFile]::OpenRead($ApkPath)
    try {
        return @($zip.Entries |
            Where-Object { $_.FullName -like "lib/*/*.so" } |
            ForEach-Object { ($_.FullName -split '/')[1] } |
            Sort-Object -Unique)
    }
    finally {
        $zip.Dispose()
    }
}

function Invoke-Flutter {
    param([string[]]$Arguments)
    Push-Location $mobileDir
    # Flutter/Gradle write harmless warnings to stderr. With Stop (used for the
    # rest of the script) PowerShell turns those into terminating errors.
    $previous = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        & $script:Flutter @Arguments | Out-Host
        return [int]$LASTEXITCODE
    }
    finally {
        $ErrorActionPreference = $previous
        Pop-Location
    }
}

# ---------------------------------------------------------------------------
# Run
# ---------------------------------------------------------------------------
Write-Host "Osmium Android arm64 build" -ForegroundColor White
Write-Ok "repo   : $repoRoot"
Write-Ok "mobile : $mobileDir"

$flutter = Find-FlutterExe -Explicit $FlutterExe
if (-not $flutter) {
    Fail "Flutter SDK not found. Install it or pass -FlutterExe <path to flutter.bat>"
}
$script:Flutter = $flutter
Write-Ok "flutter : $flutter"

$dropped = Remove-DuplicateEnvironment
if ($dropped -gt 0) {
    Write-Note "$dropped duplicate environment entries removed"
}

$sdk = Find-AndroidSdk
if ($sdk) {
    Write-Ok "sdk    : $sdk"
    $env:ANDROID_SDK_ROOT = $sdk
    $env:ANDROID_HOME = $sdk
}
else {
    Write-Note "no Android SDK found: set ANDROID_SDK_ROOT or install Android Studio"
}

$variant = if ($DebugBuild) { "debug" } else { "release" }

# --- signing -----------------------------------------------------------------
if (-not $DebugBuild) {
    if ($KeystorePath) {
        if (-not (Test-Path $KeystorePath)) { Fail "keystore not found: $KeystorePath" }
        if (-not $StorePassword) { Fail "-StorePassword is required with -KeystorePath" }
        if (-not $KeyPassword) { $KeyPassword = $StorePassword }

        $storeFile = (Resolve-Path $KeystorePath).Path -replace '\\', '/'
        $keyPropsText = @(
            "storeFile=$storeFile"
            "storePassword=$StorePassword"
            "keyAlias=$KeyAlias"
            "keyPassword=$KeyPassword"
        ) -join "`r`n"
        # No BOM: java.util.Properties would read the first key as "﻿storeFile".
        [IO.File]::WriteAllText($keyProps, $keyPropsText, (New-Object System.Text.UTF8Encoding $false))
        Write-Ok "key.properties written (alias: $KeyAlias)"
    }
    elseif (Test-Path $keyProps) {
        Write-Ok "key.properties found, using it"
    }
    else {
        Write-Note "no keystore given and no key.properties: the APK falls back to the debug key"
    }
}

# --- build -------------------------------------------------------------------
Write-Step "Fetching Dart dependencies"
$code = Invoke-Flutter @("pub", "get")
if ($code -ne 0) { Fail "flutter pub get failed ($code)" }

# The app declares abiFilters for arm64-v8a and x86_64. With both present the
# universal APK is not arm64-only, and --split-per-abi conflicts with it. Patch
# the filter for the duration of this build and restore the file afterwards.
$gradleFile = Join-Path $androidDir "app\build.gradle.kts"
$gradleBytes = [IO.File]::ReadAllBytes($gradleFile)
$gradlePatched = $false
$failure = $null

try {
    $gradleText = [Text.Encoding]::UTF8.GetString($gradleBytes)
    # AGP forbids ndk.abiFilters together with splits.abi, even when both say
    # arm64-v8a, so the filter has to be removed while the split APK is built.
    $arm64Text = $gradleText -replace 'abiFilters\s*\+= listOf\([^)]*\)', '// abiFilters supplied by build-android-arm64.ps1'
    if ($arm64Text -ne $gradleText) {
        [IO.File]::WriteAllText(
            $gradleFile,
            $arm64Text,
            (New-Object System.Text.UTF8Encoding $false)
        )
        $gradlePatched = $true
        Write-Ok "abiFilters narrowed to arm64-v8a for this build"
    }

    Write-Step "Building arm64-v8a APK ($variant)"
    $apkArgs = @("build", "apk", "--target-platform=android-arm64")
    # A locally installed Flutter newer than the CI pin rejects the repo's AGP
    # version before Gradle even starts. The check is advisory; Gradle itself
    # is the authority on whether the toolchain actually works.
    $apkArgs += "--android-skip-build-dependency-validation"
    if ($DebugBuild) { $apkArgs += "--debug" } else { $apkArgs += "--release" }
    $apkArgs += "--split-per-abi"
    $code = Invoke-Flutter $apkArgs
    if ($code -ne 0) { throw "flutter build apk failed ($code)" }

    Write-Step "Verifying the APK"
    $apkDir = Join-Path $mobileDir "build\app\outputs\flutter-apk"
    $apk = Join-Path $apkDir "app-arm64-v8a-$variant.apk"
    if (-not (Test-Path $apk)) {
        $apk = Get-ChildItem $apkDir -Filter "app-arm64-v8a-*$variant.apk" -ErrorAction SilentlyContinue |
            Sort-Object LastWriteTime -Descending |
            Select-Object -First 1 -ExpandProperty FullName
    }
    if (-not $apk) { throw "no APK found in $apkDir" }

    $abis = Get-ApkAbis -ApkPath $apk
    Write-Ok "apk  : $apk"
    Write-Ok "abis : $($abis -join ', ')"
    if ($abis -notcontains "arm64-v8a") {
        throw "the APK does not contain lib/arm64-v8a (found: $($abis -join ', '))"
    }
    if ($abis -contains "x86_64" -or $abis -contains "armeabi-v7a") {
        throw "the APK is not arm64-only (found: $($abis -join ', '))"
    }

    # --- copy ----------------------------------------------------------------
    Write-Step "Collecting the artifacts"
    if (-not $OutputDir) { $OutputDir = Join-Path $mobileDir "build\output" }
    New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null

    $version = Get-MobileVersion
    $sha = Get-ShortCommit
    $stamp = if ($sha) { "$version-$sha" } else { $version }

    $copied = @()
    foreach ($file in (Get-ChildItem $apkDir -Filter "app-arm64-v8a-*.apk" -ErrorAction SilentlyContinue)) {
        $target = Join-Path $OutputDir ("Osmium-arm64-" + $file.BaseName + "-$stamp.apk")
        Copy-Item $file.FullName $target -Force
        $copied += $target
    }

    if ($AppBundle) {
        Write-Step "Building the App Bundle ($variant)"
        $bundleArgs = @(
            "build", "appbundle", "--target-platform=android-arm64",
            "--android-skip-build-dependency-validation"
        )
        if ($DebugBuild) { $bundleArgs += "--debug" } else { $bundleArgs += "--release" }
        $code = Invoke-Flutter $bundleArgs
        if ($code -ne 0) { throw "flutter build appbundle failed ($code)" }
        $bundleDir = Join-Path $mobileDir "build\app\outputs\bundle\release"
        foreach ($file in (Get-ChildItem $bundleDir -Filter "*.aab" -ErrorAction SilentlyContinue)) {
            $target = Join-Path $OutputDir ("Osmium-arm64-" + $file.BaseName + "-$stamp.aab")
            Copy-Item $file.FullName $target -Force
            $copied += $target
        }
    }

    Write-Host ""
    foreach ($file in $copied) {
        $item = Get-Item $file
        Write-Ok ("{0}  ({1:N1} MB)" -f $item.Name, ($item.Length / 1MB))
    }
    Write-Host ""
    Write-Host "Output: $OutputDir" -ForegroundColor Cyan
}
catch {
    $failure = $_.Exception.Message
}
finally {
    if ($gradlePatched) {
        [IO.File]::WriteAllBytes($gradleFile, $gradleBytes)
        Write-Ok "build.gradle.kts restored"
    }
}

if ($failure) {
    Write-Host ""
    Write-Host "ERROR: $failure" -ForegroundColor Red
    exit 1
}
