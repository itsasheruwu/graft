[CmdletBinding()]
param([string]$OutputDirectory = 'dist', [string]$BuildDirectory = 'build')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$package = Join-Path $root $OutputDirectory
$build = Join-Path $root $BuildDirectory
$fixture = Join-Path $build ("update-fixture-" + [guid]::NewGuid().ToString('N'))
$cache = Join-Path $fixture 'cache'
$target = Join-Path $fixture 'Graft Windows'
New-Item -ItemType Directory -Path $cache,$target | Out-Null
$feed = Join-Path $cache 'Graft-Windows-x64.update.json'
$archive = Join-Path $cache 'Graft-Windows-x64.zip'
Copy-Item -LiteralPath "$package\Graft-Windows-x64.update.json" -Destination $feed
Copy-Item -LiteralPath "$package\Graft-Windows-x64.zip" -Destination $archive
$updater = Join-Path $target 'GraftUpdater.exe'
Copy-Item -LiteralPath "$build\Release\GraftUpdateTests.exe" -Destination $updater
Set-Content -LiteralPath "$target\fixture.marker" -Value 'preserve this'
Set-Content -LiteralPath "$target\Graft.exe" -Value 'old version'
$original = (Get-FileHash -LiteralPath $updater).Hash
$wrapper = Get-Content -LiteralPath $feed -Raw | ConvertFrom-Json
$signature = [Convert]::FromBase64String($wrapper.signature)
$signature[5] = $signature[5] -bxor 1
$wrapper.signature = [Convert]::ToBase64String($signature)
$wrapper | ConvertTo-Json -Compress | Set-Content -LiteralPath $feed -Encoding utf8NoBOM
& $updater --fixture $cache
if ($LASTEXITCODE -ne 1) { throw 'Modified signature accepted' }
Copy-Item -LiteralPath "$package\Graft-Windows-x64.update.json" -Destination $feed -Force
$bytes = [IO.File]::ReadAllBytes($archive)
$bytes[50] = $bytes[50] -bxor 1
[IO.File]::WriteAllBytes($archive,$bytes)
& $updater --fixture $cache
if ($LASTEXITCODE -ne 1) { throw 'Modified archive accepted' }
Copy-Item -LiteralPath "$package\Graft-Windows-x64.zip" -Destination $archive -Force
& $updater --same-version $cache
if ($LASTEXITCODE -ne 1) { throw 'Duplicate release accepted' }
$locked = [IO.File]::OpenRead("$target\Graft.exe")
try {
    & $updater --fixture $cache
    if ($LASTEXITCODE -ne 1) { throw 'Locked app update should have failed' }
} finally { $locked.Dispose() }
if ((Get-Content -LiteralPath "$target\Graft.exe") -ne 'old version' -or
    (Get-FileHash -LiteralPath $updater).Hash -ne $original -or
    (Get-ChildItem -LiteralPath $target -File -Recurse).Count -ne 3) { throw 'Rollback did not restore the previous installation' }
& $updater --fixture $cache
if ($LASTEXITCODE -ne 0) { throw 'Valid upgrade failed' }
if ((Get-Content -LiteralPath "$target\fixture.marker") -ne 'preserve this') { throw 'Lost unrelated file' }
if ((Test-Path -LiteralPath $archive) -or (Test-Path -LiteralPath $feed)) { throw 'Update cache not cleared' }
$expected = Join-Path $package 'Graft-Windows-x64'
$zip = [IO.Compression.ZipFile]::OpenRead("$package\Graft-Windows-x64.zip")
try {
    foreach ($entry in $zip.Entries) {
        $name = $entry.FullName.Substring('Graft-Windows-x64/'.Length)
        if ((Get-FileHash -LiteralPath "$expected\$name").Hash -ne (Get-FileHash -LiteralPath "$target\$name").Hash) { throw "Incorrect installed file $name" }
    }
    Write-Host "Verified rollback, self-replacement and all $($zip.Entries.Count) installed files in $target"
} finally { $zip.Dispose() }
& $updater --verify "$package\Graft-Windows-x64.update.json" "$package\Graft-Windows-x64.zip"
if ($LASTEXITCODE -ne 0) { throw 'Installed release helper could not verify release' }
