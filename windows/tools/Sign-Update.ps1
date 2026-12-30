[CmdletBinding()]
param([switch]$Initialize, [string]$Archive, [string]$Version, [string]$Output)
$ErrorActionPreference = 'Stop'
$keyName = 'Graft.Windows.Release.1'
$pin = Join-Path $PSScriptRoot '..\src\UpdateKey.h'
if (-not [Security.Cryptography.CngKey]::Exists($keyName)) {
    if (-not $Initialize -or (Test-Path -LiteralPath $pin)) { throw "The original Windows release signing key is required." }
    $creation = [Security.Cryptography.CngKeyCreationParameters]::new()
    $creation.ExportPolicy = [Security.Cryptography.CngExportPolicies]::None
    $creation.KeyUsage = [Security.Cryptography.CngKeyUsages]::Signing
    $key = [Security.Cryptography.CngKey]::Create([Security.Cryptography.CngAlgorithm]::ECDsaP256, $keyName, $creation)
} else {
    $key = [Security.Cryptography.CngKey]::Open($keyName)
}
try {
    $public = [Convert]::ToBase64String($key.Export([Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob))
    $header = @('#pragma once',('namespace graft::updates { inline constexpr char publicKey[] = "' + $public + '"; }'))
    if ($Initialize -and !(Test-Path -LiteralPath $pin)) {
        Set-Content -LiteralPath $pin -Value $header -Encoding ascii
    }
    if (((Get-Content -LiteralPath $pin) -join '') -cne ($header -join '')) { throw "Signing key differs from the embedded public key." }
    if ($Initialize) { return }
    if ($Version -notmatch '^\d+\.\d+\.\d+$' -or !$Archive -or !$Output) { throw "Archive, Version and Output are required." }
    $item = Get-Item -LiteralPath $Archive
    $body = [ordered]@{
        product = 'Graft-Windows-x64'
        version = $Version
        size = $item.Length
        sha256 = (Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    } | ConvertTo-Json -Compress
    $payload = [Text.Encoding]::UTF8.GetBytes($body)
    $signer = [Security.Cryptography.ECDsaCng]::new($key)
    try {
        $signature = $signer.SignData($payload, [Security.Cryptography.HashAlgorithmName]::SHA256)
        if (!$signer.VerifyData($payload,$signature,[Security.Cryptography.HashAlgorithmName]::SHA256)) { throw "Signature verification failed." }
        [ordered]@{manifest=[Convert]::ToBase64String($payload);signature=[Convert]::ToBase64String($signature)} |
            ConvertTo-Json -Compress | Set-Content -LiteralPath $Output -Encoding utf8NoBOM
    } finally { $signer.Dispose() }
} finally { $key.Dispose() }
