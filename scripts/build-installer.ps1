<#
.SYNOPSIS
    One-command Windows build for Osmium: FFmpeg SDK, native engine, managed app and Inno Setup installer.

.DESCRIPTION
    Runs the same steps as .github/workflows/Build and Package.yml on a local machine:

      1. stages the FFmpeg SDK (scripts/setup-ffmpeg.ps1) when it is missing or -ForceFfmpeg is given
      2. builds native\osmium-engine\OsmiumEngine.vcxproj with MSBuild (x64 or ARM64)
      3. verifies the native runtime files the app and installer need
      4. builds src\Osmium.App with the .NET SDK for the matching runtime identifier
      5. compiles Osmium.Installer\setup.iss with Inno Setup 6
      6. with -Android also builds the arm64 (aarch64) Android APK through
         scripts\build-android-arm64.ps1

    Prerequisites: Visual Studio with the "Desktop development with C++" workload, the .NET SDK,
    and Inno Setup 6 (winget install JRSoftware.InnoSetup). The virtual display driver binaries are
    checked into native\drivers, so no WDK is required.

    If the current shell exports the same variable twice with different casing (HTTPS_PROXY and
    https_proxy), .NET Framework refuses to build an environment dictionary and MSBuild fails every
    CL.exe call with MSB6001. The script detects that and starts the children with a de-duplicated
    environment block.

.PARAMETER Arch
    Target architecture, x64 (default) or arm64.

.PARAMETER Configuration
    Release (default) or Debug.

.PARAMETER ForceFfmpeg
    Re-download and re-stage the FFmpeg SDK even when it is already present.

.PARAMETER SkipNative
    Reuse the existing native\bin\<platform>\<config> output instead of rebuilding the engine.

.PARAMETER Portable
    Also write a portable ZIP next to the installer (debug symbols removed).

.PARAMETER Clean
    Delete intermediate output before building.

.PARAMETER Android
    Also build the Android arm64 (aarch64) APK.

.PARAMETER AndroidKeystore
    Keystore used for the Android release build. When it is not given, the
    git-ignored mobile\android\key.properties is used, and the password comes
    from ANDROID_KEYSTORE_PASSWORD.

.PARAMETER AndroidKeyAlias
    Alias of the signing key inside the Android keystore. Default: shirkneko.

.PARAMETER AndroidAppBundle
    Also build the Android App Bundle (.aab).

.PARAMETER AndroidSplitPerAbi
    Also produce the per-ABI Android APK (app-arm64-v8a-release.apk).

.PARAMETER TagWithCommit
    Also copy the installer to <name>-<short sha>.exe, matching the CI artifact naming.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\build-installer.ps1

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File scripts\build-installer.ps1 -Arch arm64 -Portable
#>
[CmdletBinding()]
param(
    # Target architecture: x64 (default) or arm64.
    [ValidateSet("x64", "arm64")]
    [string]$Arch = "x64",

    [ValidateSet("Release", "Debug")]
    [string]$Configuration = "Release",

    # Re-download the FFmpeg SDK even if it is already staged.
    [switch]$ForceFfmpeg,

    # Skip the native engine build and reuse native\bin\<platform>\<config>.
    [switch]$SkipNative,

    # Also produce a portable ZIP next to the installer.
    [switch]$Portable,

    # Remove intermediate output before building.
    [switch]$Clean,

    # Also copy the installer to <name>-<short sha>.exe (matches the CI artifact naming).
    [switch]$TagWithCommit,

    # Also build the Android arm64 (aarch64) APK with scripts\build-android-arm64.ps1.
    [switch]$Android,

    # Keystore for the Android release build (optional: mobile\android\key.properties is used when present).
    [string]$AndroidKeystore,

    # Alias of the signing key inside the Android keystore.
    [string]$AndroidKeyAlias = "shirkneko",

    # Also build the Android App Bundle (.aab) next to the APK.
    [switch]$AndroidAppBundle,

    # Also produce the per-ABI Android APK (app-arm64-v8a-release.apk).
    [switch]$AndroidSplitPerAbi
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$archLower = $Arch.ToLowerInvariant()
if ($archLower -eq "arm64") {
    $targetPlatform = "ARM64"
    $targetRid = "win-arm64"
    $installerArch = "arm64"
}
else {
    $targetPlatform = "x64"
    $targetRid = "win-x64"
    $installerArch = "x64"
}

$nativeBinDir = Join-Path $repoRoot "native\bin\$targetPlatform\$Configuration"
$appOutDir = Join-Path $repoRoot "src\Osmium.App\bin\$targetPlatform\$Configuration\net8.0-windows10.0.26100.0\$targetRid"
$installerDir = Join-Path $repoRoot "Osmium.Installer\installer"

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
function Find-VsInstallDir {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $found = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
            -property installationPath 2>$null
        if ($found) { return ($found | Select-Object -First 1).Trim() }
    }

    foreach ($base in @("$env:ProgramFiles\Microsoft Visual Studio", "${env:ProgramFiles(x86)}\Microsoft Visual Studio")) {
        if (-not (Test-Path $base)) { continue }
        $candidates = Get-ChildItem $base -Directory -ErrorAction SilentlyContinue |
            ForEach-Object { Get-ChildItem $_.FullName -Directory -ErrorAction SilentlyContinue } |
            Where-Object { Test-Path (Join-Path $_.FullName "VC\Tools\MSVC") } |
            Sort-Object Name -Descending
        if ($candidates) { return ($candidates | Select-Object -First 1).FullName }
    }

    return $null
}

function Find-DotnetExe {
    $cmd = Get-Command "dotnet" -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $fallback = Join-Path $env:ProgramFiles "dotnet\dotnet.exe"
    if (Test-Path $fallback) { return $fallback }
    return $null
}

function Find-IsccExe {
    $candidates = @(
        (Join-Path $env:LOCALAPPDATA "Programs\Inno Setup 6\ISCC.exe"),
        (Join-Path ${env:ProgramFiles(x86)} "Inno Setup 6\ISCC.exe"),
        ("$env:ProgramFiles\Inno Setup 6\ISCC.exe")
    )
    foreach ($c in $candidates) { if (Test-Path $c) { return $c } }
    return $null
}

# ---------------------------------------------------------------------------
# Child process launcher
#
# Some shells export the same variable twice with different casing (HTTPS_PROXY
# and https_proxy, for example). .NET Framework builds a case-insensitive
# dictionary from the environment block and throws "Item has already been
# added", which makes MSBuild fail every CL.exe call with MSB6001. When that is
# detected the child is started here with a de-duplicated block.
# ---------------------------------------------------------------------------
function Test-DuplicateEnvironment {
    $seen = New-Object "System.Collections.Generic.HashSet[string]" ([StringComparer]::OrdinalIgnoreCase)
    foreach ($name in [Environment]::GetEnvironmentVariables().Keys) {
        if (-not $seen.Add([string]$name)) { return $true }
    }
    return $false
}

function Initialize-CleanLauncher {
    if (([System.Management.Automation.PSTypeName]'BuildRunner').Type) { return }
    $source = @'
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;

public static class BuildRunner
{
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern IntPtr GetEnvironmentStringsW();

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool FreeEnvironmentStringsW(IntPtr block);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool CreateProcessW(string app, StringBuilder cmd, IntPtr pa, IntPtr ta,
        bool inherit, uint flags, IntPtr env, string cwd, ref STARTUPINFO si, out PROCESS_INFORMATION pi);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern uint WaitForSingleObject(IntPtr h, uint ms);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool GetExitCodeProcess(IntPtr h, out uint code);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool CloseHandle(IntPtr h);

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct STARTUPINFO
    {
        public int cb;
        public string lpReserved;
        public string lpDesktop;
        public string lpTitle;
        public int dwX;
        public int dwY;
        public int dwXSize;
        public int dwYSize;
        public int dwXCountChars;
        public int dwYCountChars;
        public int dwFillAttribute;
        public int dwFlags;
        public short wShowWindow;
        public short cbReserved2;
        public IntPtr lpReserved2;
        public IntPtr hStdInput;
        public IntPtr hStdOutput;
        public IntPtr hStdError;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct PROCESS_INFORMATION
    {
        public IntPtr hProcess;
        public IntPtr hThread;
        public int dwProcessId;
        public int dwThreadId;
    }

    public static int Exec(string exe, string commandLine, string workDir)
    {
        IntPtr src = GetEnvironmentStringsW();
        if (src == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());

        HashSet<string> seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        StringBuilder sb = new StringBuilder();
        long p = src.ToInt64();
        while (true)
        {
            string entry = Marshal.PtrToStringUni(new IntPtr(p));
            if (entry == null || entry.Length == 0) break;
            int eq = entry.IndexOf('=');
            string key = (eq > 0) ? entry.Substring(0, eq) : entry;
            if (seen.Add(key))
            {
                sb.Append(entry);
                sb.Append('\0');
            }
            p += (entry.Length + 1) * 2L;
        }
        FreeEnvironmentStringsW(src);
        sb.Append('\0');

        IntPtr envBlock = Marshal.StringToHGlobalUni(sb.ToString());
        STARTUPINFO si = new STARTUPINFO();
        si.cb = Marshal.SizeOf(typeof(STARTUPINFO));
        StringBuilder cmd = new StringBuilder(commandLine);
        PROCESS_INFORMATION pi;
        const uint CREATE_UNICODE_ENVIRONMENT = 0x00000400;
        bool ok = CreateProcessW(exe, cmd, IntPtr.Zero, IntPtr.Zero, true,
            CREATE_UNICODE_ENVIRONMENT, envBlock, workDir, ref si, out pi);
        if (!ok)
        {
            int err = Marshal.GetLastWin32Error();
            Marshal.FreeHGlobal(envBlock);
            throw new Win32Exception(err);
        }

        WaitForSingleObject(pi.hProcess, 0xFFFFFFFF);
        uint code;
        GetExitCodeProcess(pi.hProcess, out code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        Marshal.FreeHGlobal(envBlock);
        return (int)code;
    }
}
'@
    Add-Type -TypeDefinition $source -Language CSharp
}

function ConvertTo-CommandLine {
    param([string[]]$Items)
    $parts = @()
    foreach ($item in $Items) {
        if ($item -match '[\s"]') {
            $parts += '"' + ($item -replace '"', '\"') + '"'
        }
        else {
            $parts += $item
        }
    }
    return ($parts -join ' ')
}

function Invoke-Exe {
    param(
        [Parameter(Mandatory = $true)][string]$Exe,
        [Parameter(Mandatory = $true)][string[]]$Arguments,
        [Parameter(Mandatory = $true)][string]$WorkingDirectory,
        [switch]$CleanEnvironment
    )

    if ($CleanEnvironment) {
        Initialize-CleanLauncher
        $line = '"' + $Exe + '" ' + (ConvertTo-CommandLine -Items $Arguments)
        Write-Host "    (clean environment) $Exe" -ForegroundColor DarkGray
        return [BuildRunner]::Exec($Exe, $line, $WorkingDirectory)
    }

    Push-Location $WorkingDirectory
    try {
        # Out-Host keeps the child's output visible without letting it leak into the return value.
        & $Exe @Arguments | Out-Host
        return [int]$LASTEXITCODE
    }
    finally {
        Pop-Location
    }
}

function Get-AppVersion {
    $iss = Join-Path $repoRoot "Osmium.Installer\setup.iss"
    if (Test-Path $iss) {
        $line = Select-String -Path $iss -Pattern '^\s*#define\s+AppVersion\s+"([^"]+)"' | Select-Object -First 1
        if ($line) { return $line.Matches[0].Groups[1].Value }
    }
    $csproj = Join-Path $repoRoot "src\Osmium.App\Osmium.App.csproj"
    if (Test-Path $csproj) {
        $line = Select-String -Path $csproj -Pattern '<Version>([^<]+)</Version>' | Select-Object -First 1
        if ($line) { return $line.Matches[0].Groups[1].Value }
    }
    return "0.0.0"
}

function Get-ShortCommit {
    try {
        $sha = & git -C $repoRoot rev-parse --short HEAD 2>$null
        if ($sha) { return ([string]$sha).Trim() }
    }
    catch {
    }
    return ""
}

# ---------------------------------------------------------------------------
# Build
# ---------------------------------------------------------------------------
$started = Get-Date
Write-Host "Osmium local build" -ForegroundColor White
Write-Host "  repo   : $repoRoot"
Write-Host "  target : $archLower ($targetRid)"
Write-Host "  config : $Configuration"

$vsDir = Find-VsInstallDir
if (-not $vsDir) {
    Fail "Visual Studio with the C++ toolset was not found. Install 'Desktop development with C++'."
}
$msbuild = Join-Path $vsDir "MSBuild\Current\Bin\MSBuild.exe"
if (-not (Test-Path $msbuild)) { Fail "MSBuild.exe was not found under '$vsDir'." }
$dotnet = Find-DotnetExe
if (-not $dotnet) { Fail "The .NET SDK ('dotnet') was not found. Install .NET 8 SDK or newer." }
$iscc = Find-IsccExe
if (-not $iscc) { Fail "Inno Setup 6 was not found. Install it with: winget install JRSoftware.InnoSetup" }

Write-Ok "VS      : $vsDir"
Write-Ok "dotnet  : $dotnet"
Write-Ok "ISCC    : $iscc"

$needsCleanEnv = Test-DuplicateEnvironment
if ($needsCleanEnv) {
    Write-Note "Duplicate environment variables found; children run with a de-duplicated block."
}

if ($Clean) {
    Write-Step "Cleaning intermediates"
    foreach ($p in @($nativeBinDir, $appOutDir,
            (Join-Path $repoRoot "src\Osmium.App\obj"),
            (Join-Path $repoRoot "src\Osmium.Core\obj"))) {
        if (Test-Path $p) { Remove-Item -LiteralPath $p -Recurse -Force -ErrorAction SilentlyContinue }
    }
    Write-Ok "Build output removed"
}

# 1) FFmpeg SDK -------------------------------------------------------------
if (-not $SkipNative) {
    $ffmpegRoot = Join-Path $repoRoot ("native\deps\ffmpeg" + $(if ($archLower -eq "arm64") { "-arm64" } else { "" }))
    $stamp = Join-Path $ffmpegRoot ".stamp"
    if ($ForceFfmpeg -or -not (Test-Path $stamp)) {
        Write-Step "Preparing FFmpeg SDK ($archLower)"
        & (Join-Path $PSScriptRoot "setup-ffmpeg.ps1") -Arch $archLower
        if (-not $?) { Fail "setup-ffmpeg.ps1 failed." }
        Write-Ok "FFmpeg SDK staged in $ffmpegRoot"
    }
    else {
        Write-Ok "FFmpeg SDK already staged"
    }
}

# 2) Native engine ----------------------------------------------------------
if (-not $SkipNative) {
    Write-Step "Building native engine ($targetPlatform/$Configuration)"
    $engineProj = Join-Path $repoRoot "native\osmium-engine\OsmiumEngine.vcxproj"
    $engineArgs = @(
        $engineProj, "/m", "/nologo", "/v:m",
        "/p:Configuration=$Configuration", "/p:Platform=$targetPlatform"
    )

    $code = Invoke-Exe -Exe $msbuild -Arguments $engineArgs -WorkingDirectory $repoRoot `
        -CleanEnvironment:$needsCleanEnv
    if ($code -ne 0) { Fail "Native build failed (exit $code)." }
    Write-Ok "OsmiumEngine.dll built"
}
else {
    Write-Ok "Native build skipped (-SkipNative)"
}

$requiredNative = @(
    "OsmiumEngine.dll", "SDL3.dll", "avcodec-62.dll", "avutil-60.dll", "swscale-9.dll",
    "swresample-6.dll", "gamecontrollerdb.txt",
    "drivers\osmium_vdd\OsmiumVdd.dll", "drivers\osmium_vdd\OsmiumVdd.inf",
    "drivers\osmium_vdd\osmiumvdd.cat"
)
if ($archLower -eq "x64") { $requiredNative += "drivers\usbip2_ude\usbip2_ude.sys" }

Write-Step "Verifying native output"
foreach ($rel in $requiredNative) {
    $full = Join-Path $nativeBinDir $rel
    if (-not (Test-Path $full)) { Fail "Missing native file: $full" }
}
Write-Ok "$($requiredNative.Count) files present in $nativeBinDir"

# 3) Managed app ------------------------------------------------------------
Write-Step "Building Osmium.App ($targetPlatform/$Configuration)"
$env:DOTNET_NOLOGO = "1"
$env:DOTNET_CLI_TELEMETRY_OPTOUT = "1"
$appProj = Join-Path $repoRoot "src\Osmium.App\Osmium.App.csproj"
$appArgs = @(
    "build", $appProj, "-c", $Configuration,
    "/p:Platform=$targetPlatform", "/p:RuntimeIdentifier=$targetRid", "-v:m"
)
$code = Invoke-Exe -Exe $dotnet -Arguments $appArgs -WorkingDirectory $repoRoot
if ($code -ne 0) { Fail "Managed build failed (exit $code)." }
if (-not (Test-Path (Join-Path $appOutDir "Osmium.exe"))) {
    Fail "Osmium.exe was not produced in $appOutDir"
}
Write-Ok "Osmium.exe produced"

# 4) Installer --------------------------------------------------------------
$version = Get-AppVersion
$shortSha = Get-ShortCommit
Write-Step "Compiling installer (v$version, $installerArch)"
$isccArgs = @("/DTargetArch=$installerArch", (Join-Path $repoRoot "Osmium.Installer\setup.iss"))
$code = Invoke-Exe -Exe $iscc -Arguments $isccArgs -WorkingDirectory $repoRoot -CleanEnvironment:$needsCleanEnv
if ($code -ne 0) { Fail "Inno Setup compile failed (exit $code)." }

$setupExe = Get-ChildItem $installerDir -Filter "*.exe" -ErrorAction SilentlyContinue |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
if (-not $setupExe) { Fail "No installer executable was produced in $installerDir" }
Write-Ok "Installer: $($setupExe.Name)"

$taggedExe = $null
if ($TagWithCommit -and $shortSha) {
    $taggedExe = Join-Path $installerDir ("$($setupExe.BaseName)-$shortSha.exe")
    Copy-Item $setupExe.FullName $taggedExe -Force
    Write-Ok "Tagged copy: $(Split-Path -Leaf $taggedExe)"
}

# 5) Optional portable ZIP --------------------------------------------------
$zipPath = $null
if ($Portable) {
    Write-Step "Packaging portable ZIP"
    $suffix = if ($shortSha) { "-$shortSha" } else { "" }
    $zipPath = Join-Path $installerDir "Osmium-Portable-$targetRid-v$version$suffix.zip"
    if (Test-Path $zipPath) { Remove-Item -LiteralPath $zipPath -Force }
    Get-ChildItem $appOutDir -Recurse -File -ErrorAction SilentlyContinue |
        Where-Object { $_.Extension -in @(".pdb", ".lib", ".exp", ".xml") } |
        Remove-Item -Force -ErrorAction SilentlyContinue
    Compress-Archive -Path (Join-Path $appOutDir "*") -DestinationPath $zipPath -CompressionLevel Optimal
    Write-Ok "Portable ZIP: $(Split-Path -Leaf $zipPath)"
}

# 6) Optional Android arm64 build -------------------------------------------
$androidOut = $null
if ($Android) {
    Write-Step "Building the Android arm64 (aarch64) APK"
    $androidScript = Join-Path $PSScriptRoot "build-android-arm64.ps1"
    if (-not (Test-Path $androidScript)) {
        Fail "build-android-arm64.ps1 not found next to this script"
    }

    $androidArgs = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $androidScript)
    if ($AndroidKeystore) { $androidArgs += @("-KeystorePath", $AndroidKeystore) }
    if ($AndroidKeyAlias) { $androidArgs += @("-KeyAlias", $AndroidKeyAlias) }
    if ($AndroidAppBundle) { $androidArgs += "-AppBundle" }
    if ($AndroidSplitPerAbi) { $androidArgs += "-SplitPerAbi" }

    # The keystore password stays out of the command line: it is taken from
    # ANDROID_KEYSTORE_PASSWORD or from the git-ignored key.properties.
    $code = Invoke-Exe -Exe "powershell.exe" -Arguments $androidArgs -WorkingDirectory $repoRoot
    if ($code -ne 0) {
        Fail "the Android build failed ($code)"
    }
    $androidOut = Join-Path $repoRoot "mobile\build\output"
    Write-Ok "Android artifacts: $androidOut"
}

$elapsed = (Get-Date) - $started
Write-Host ""
Write-Host "Build finished in $([int]$elapsed.TotalSeconds)s" -ForegroundColor Green
Write-Host "  app       : $appOutDir"
Write-Host "  native    : $nativeBinDir"
Write-Host "  installer : $($setupExe.FullName)"
if ($taggedExe) { Write-Host "  tagged    : $taggedExe" }
if ($zipPath) { Write-Host "  portable  : $zipPath" }
