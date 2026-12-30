# Run after package.ps1 -Sign. Requires PowerShell 7 and Inno Setup 6.
param([string]$Compiler = "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe")
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    $version = [regex]::Match((Get-Content CMakeLists.txt -Raw), 'project\(Graft VERSION ([0-9.]+)').Groups[1].Value
    if (!$version) { throw 'Missing Graft version' }
    $archive = 'dist\Graft-Windows-x64.zip'
    $result = & .\dist\Graft-Windows-x64\GraftUpdater.exe --verify dist\Graft-Windows-x64.update.json $archive
    if ($LASTEXITCODE -or !$result.StartsWith("Verified Windows $version ")) { throw 'Windows package verification failed' }
    $payload = Join-Path $PSScriptRoot 'dist\setup-payload'
    if (Test-Path $payload) { throw 'Use a clean dist/setup-payload directory.' }
    foreach ($item in @(
        @('vclatest.exe','https://aka.ms/vc14/vc_redist.x64.exe'),
        @('WindowsAppRuntimeInstall-x64.exe','https://aka.ms/windowsappsdk/1.8/1.8.260921001/windowsappruntimeinstall-x64.exe')
    )) {
        $file = Join-Path 'dist' $item[0]
        if (!(Test-Path $file)) { Invoke-WebRequest $item[1] -OutFile $file }
        $sig = Get-AuthenticodeSignature $file
        if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Subject -notlike 'CN=Microsoft Corporation,*') { throw "Invalid Microsoft signature on $file" }
    }
    [IO.Compression.ZipFile]::ExtractToDirectory((Resolve-Path $archive).Path, $payload)
    try {
        & $Compiler /Qp "/DReleaseVersion=$version" Graft.iss
        if ($LASTEXITCODE) { throw 'Setup compilation failed' }
    } finally {
        if ((Resolve-Path $payload).Path -eq (Join-Path $PSScriptRoot 'dist\setup-payload')) { Remove-Item -LiteralPath $payload -Recurse -Force }
    }
} finally { Pop-Location }
