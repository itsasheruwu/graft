[CmdletBinding()]
param([string]$BuildDirectory = 'build', [string]$OutputDirectory = 'dist', [switch]$Sign)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$source = Join-Path $root "$BuildDirectory\Release"
$destination = Join-Path $root "$OutputDirectory\Graft-Windows-x64"
$files = @('Graft.exe', 'GraftUpdater.exe', 'GraftNativeHost.exe', 'GraftIntegrationCli.exe', 'Microsoft.WindowsAppRuntime.Bootstrap.dll',
    'resources\discord-codex.png', 'resources\discord-claude-code.png', 'resources\graft-256.png', 'resources\graft.ico', 'resources\graft-spotify-bridge.js')
# Only copy files listed in the release archive. A loaded folder may also
# contain browser-generated metadata or unrelated local files.
$bundle = [IO.Compression.ZipFile]::OpenRead((Join-Path $root 'resources\Graft-Chrome-1.0.4.zip'))
try {
    foreach ($entry in $bundle.Entries) {
        if (!$entry.Name) { continue }
        $files += 'Extension\' + $entry.FullName.Replace('/','\')
    }
} finally { $bundle.Dispose() }
foreach ($file in $files) {
    if (-not (Test-Path -LiteralPath (Join-Path $source $file))) { throw "Missing Release file $file. Run .\build.ps1 -Configuration Release -Test first." }
}
New-Item -ItemType Directory -Path (Join-Path $destination 'resources') -Force | Out-Null
foreach ($file in $files) {
    $inputFile = Join-Path $source $file
    $outputFile = Join-Path $destination $file
    if ((Test-Path -LiteralPath $outputFile) -and (Get-FileHash -LiteralPath $inputFile).Hash -eq (Get-FileHash -LiteralPath $outputFile).Hash) { continue }
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($outputFile))
    Copy-Item -LiteralPath $inputFile -Destination $outputFile -Force
}
foreach ($file in @('LICENSE', 'THIRD_PARTY_NOTICES.md')) { Copy-Item -LiteralPath (Join-Path $root $file) -Destination $destination -Force }
$documents = @('FEATURE_PARITY.md','CODEX_RESETS.md','UPDATES.md')
foreach ($document in $documents) { Copy-Item -LiteralPath (Join-Path $root "docs\$document") -Destination $destination -Force }
$licenseLine = Get-Content -LiteralPath (Join-Path $root "$BuildDirectory\CMakeCache.txt") | Where-Object { $_ -match '^GRAFT_FOUNDATION_ROOT:[^=]+=' } | Select-Object -First 1
if (-not $licenseLine) { throw 'Cannot locate the Microsoft bootstrap license in the CMake cache.' }
$foundation = $licenseLine.Substring($licenseLine.IndexOf('=') + 1)
Copy-Item -LiteralPath (Join-Path $foundation 'license.txt') -Destination (Join-Path $destination 'Microsoft-WindowsAppSDK-LICENSE.txt') -Force
@'
Graft for Windows — x64

Extract this whole folder to a permanent location, then open Graft.exe.
Keep GraftUpdater.exe, GraftNativeHost.exe, the Bootstrap DLL, and resources beside it.
Do not run the application from inside the ZIP.
For tray/services only, run Graft.exe --background; this never activates a window.
GraftIntegrationCli.exe --status reports configured state and saved runtime health.

Requires Windows 10 1809 or newer, Windows App Runtime 1.8 x64,
and the Microsoft Visual C++ v14 x64 Redistributable.
Runtime: https://learn.microsoft.com/windows/apps/windows-app-sdk/downloads
VC++: https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist

Open Connection and set up the bundled browser bridge.
In chrome://extensions or edge://extensions, turn on Developer mode,
choose Load unpacked and select the Extension folder beside Graft.exe.
For a separate copy, enter its actual extension ID under manual setup.
Register after moving the app to its permanent location; register again if moved.
Open Discord desktop, then turn on Share AI agent activity in Windows Tweaks.
The built-in connection works for both Codex and Claude Code.
The activity name and image switch automatically.
Optional Spotify support requires Spotify desktop and Spicetify, then app setup.
Optional integrations and system changes are off until you choose them.

Close hides the window by default. Choose Quit Graft in the tray to exit.
Caffeinate and watchers can continue with the window hidden.
Sound Booster runs in the browser extension. Native mixing is excluded.
Codex automatic resets require separate opt-in and an eligible expiring credit.
Physical lid events require suitable hardware. Previews animate Graft only.
Windows Tweaks includes automatic updates and Check for Updates.
Graft verifies signed update manifests and ZIP checksums. See UPDATES.md.
The portable executables do not have Windows Authenticode signatures.
See FEATURE_PARITY.md for supported features and requirements.
Mac/extension reference: https://github.com/itsasheruwu/graft
'@ | Set-Content -LiteralPath (Join-Path $destination 'START-HERE.txt') -Encoding utf8
$archive = Join-Path $root "$OutputDirectory\Graft-Windows-x64.zip"
$manifest = Join-Path $root "$OutputDirectory\Graft-Windows-x64.update.json"
if (Test-Path -LiteralPath $manifest) { Remove-Item -LiteralPath $manifest }
# A previous portable folder can contain screenshots, integration notes or user files.
# Only distribute the explicit payload, even when reusing a destination.
$payload = $files + $documents + @('LICENSE','THIRD_PARTY_NOTICES.md','Microsoft-WindowsAppSDK-LICENSE.txt','START-HERE.txt')
$stream = [IO.File]::Create($archive)
try {
    $zip = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($relative in $payload) {
            $entry = 'Graft-Windows-x64/' + $relative.Replace('\','/')
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,(Join-Path $destination $relative),$entry)
        }
    } finally { $zip.Dispose() }
} finally { $stream.Dispose() }
$hash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  Graft-Windows-x64.zip" | Set-Content -LiteralPath "$archive.sha256" -Encoding ascii
Write-Host "Packaged $archive"
Write-Host "SHA256 $hash"
if ($Sign) {
    foreach ($file in $files) {
        if ($file.EndsWith('.exe')) {
            $bytes = [IO.File]::ReadAllBytes((Join-Path $destination $file))
            foreach ($encoding in @([Text.Encoding]::ASCII,[Text.Encoding]::Unicode)) {
                if ($encoding.GetString($bytes).Contains($env:USERPROFILE,[StringComparison]::OrdinalIgnoreCase)) {
                    throw "Source path embedded in $file. Rebuild in Release mode before signing."
                }
            }
        }
    }
    $versionLine = Get-Content -LiteralPath (Join-Path $root "$BuildDirectory\CMakeCache.txt") | Where-Object { $_ -match '^CMAKE_PROJECT_VERSION:STATIC=' }
    $version = $versionLine.Split('=')[1]
    & (Join-Path $root 'tools\Sign-Update.ps1') -Archive $archive -Version $version -Output $manifest
    & (Join-Path $source 'GraftUpdater.exe') --verify $manifest $archive
    if ($LASTEXITCODE -ne 0) { throw 'The compiled updater rejected this package.' }
}
