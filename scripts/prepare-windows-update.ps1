param(
    [Parameter(Mandatory = $true)][string]$AppDirectory,
    [Parameter(Mandatory = $true)][ValidateSet('win-x64', 'win-arm64')][string]$Runtime,
    [Parameter(Mandatory = $true)][ValidatePattern('^(0|[1-9][0-9]{0,8})(\.(0|[1-9][0-9]{0,8})){3}$')][string]$Version,
    [ValidatePattern('^[a-zA-Z0-9-]{1,64}$')][string]$BuildId = 'local',
    [ValidateSet('Release', 'Debug')][string]$Configuration = 'Release'
)

$ErrorActionPreference = 'Stop'
if ($env:OSMIUM_WINDOWS_UPDATE_PUBLIC_KEY_FILE) {
    $osmiumUpdateKeyText = [IO.File]::ReadAllText($env:OSMIUM_WINDOWS_UPDATE_PUBLIC_KEY_FILE).Trim()
    if ($osmiumUpdateKeyText -cnotmatch '^-----BEGIN PUBLIC KEY-----[\r\nA-Za-z0-9+/=]+-----END PUBLIC KEY-----$') {
        throw 'The update trust key must contain a PEM public key.'
    }
}
$osmiumUpdateApp = (Resolve-Path -LiteralPath $AppDirectory).Path.TrimEnd([IO.Path]::DirectorySeparatorChar)
$osmiumUpdateExe = Get-Item -LiteralPath (Join-Path $osmiumUpdateApp 'Osmium.exe')
if ($osmiumUpdateExe.VersionInfo.FileVersion -ne $Version) {
    throw 'The Windows update version must match the built executable.'
}
$osmiumUpdaterProject = Join-Path $PSScriptRoot '..\src\Osmium.Updater\Osmium.Updater.vcxproj'
$osmiumUpdaterOutput = Join-Path $osmiumUpdateApp 'updater'
if (Test-Path -LiteralPath $osmiumUpdaterOutput) {
    $osmiumUpdaterResolved = (Resolve-Path -LiteralPath $osmiumUpdaterOutput).Path
    if ($osmiumUpdaterResolved -ne (Join-Path $osmiumUpdateApp 'updater') -or
        (Get-Item -LiteralPath $osmiumUpdaterOutput).Attributes.HasFlag([IO.FileAttributes]::ReparsePoint)) {
        throw 'The updater output directory is invalid.'
    }
    Remove-Item -LiteralPath $osmiumUpdaterResolved -Recurse -Force -ErrorAction Stop
}
$osmiumUpdaterPlatform = if ($Runtime -eq 'win-arm64') { 'ARM64' } else { 'x64' }
$osmiumUpdaterMsbuild = (Get-Command msbuild.exe -ErrorAction SilentlyContinue).Source
if (-not $osmiumUpdaterMsbuild) {
    $osmiumUpdaterVsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $osmiumUpdaterVsWhere) {
        $osmiumUpdaterMsbuild = & $osmiumUpdaterVsWhere -latest -products '*' -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
    }
}
if (-not $osmiumUpdaterMsbuild) { throw 'MSBuild was not found for the native updater project.' }
$osmiumUpdaterArguments = @(
    $osmiumUpdaterProject,
    '/restore',
    '/t:Build',
    "/p:Configuration=$Configuration",
    "/p:Platform=$osmiumUpdaterPlatform",
    "/p:OsmiumUpdaterOutputDir=$osmiumUpdaterOutput\"
)
if ($env:OSMIUM_WINDOWS_UPDATE_PUBLIC_KEY_FILE) {
    $osmiumUpdaterArguments += "/p:OSMIUM_WINDOWS_UPDATE_PUBLIC_KEY_FILE=$env:OSMIUM_WINDOWS_UPDATE_PUBLIC_KEY_FILE"
}
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    & $osmiumUpdaterMsbuild @osmiumUpdaterArguments
    if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath (Join-Path $osmiumUpdaterOutput 'Osmium.Updater.exe'))) {
        throw 'The native standalone updater did not build successfully.'
    }
}
finally {
    Pop-Location
}

$osmiumUpdateFiles = @(Get-ChildItem -LiteralPath $osmiumUpdateApp -File -Recurse | ForEach-Object {
    $osmiumUpdatePath = $_.FullName.Substring($osmiumUpdateApp.Length + 1).Replace('\', '/')
    if ($_.Extension -notin '.pdb', '.lib', '.exp', '.xml' -and
        $osmiumUpdatePath -notmatch '(^|/)(BuildHost-[^/]*|obj)(/|$)' -and $osmiumUpdatePath -notmatch '^updater/' -and
        $osmiumUpdatePath -notin 'osmium-update.json', 'osmium-update-files.json') {
        $osmiumUpdatePath
    }
} | Sort-Object)
$osmiumUpdateMetadata = [ordered]@{ format = 1; product = 'Osmium'; version = $Version; arch = $Runtime.Substring(4); build = $BuildId }
$osmiumUpdateEncoding = [Text.UTF8Encoding]::new($false)
[IO.File]::WriteAllText((Join-Path $osmiumUpdateApp 'osmium-update.json'),
    ($osmiumUpdateMetadata | ConvertTo-Json -Compress), $osmiumUpdateEncoding)
[IO.File]::WriteAllText((Join-Path $osmiumUpdateApp 'osmium-update-files.json'),
    (ConvertTo-Json -InputObject $osmiumUpdateFiles -Compress), $osmiumUpdateEncoding)
