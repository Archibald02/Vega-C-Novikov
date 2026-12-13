# Inspect the downloaded asset without running it. Supply the trusted digest independently.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Path,
    [Parameter(Mandatory=$true)][ValidatePattern('^[a-fA-F0-9]{64}$')][string]$Sha256,
    [ValidatePattern('^[a-fA-F0-9]{40}$')][string]$PublisherThumbprint
)
$ErrorActionPreference = 'Stop'
$item = Get-Item -LiteralPath $Path -Force
if ($item.PSIsContainer -or $item.Name -notmatch '^QuantPriceLive-[0-9]+\.[0-9]+\.[0-9]+-(Setup-x64\.exe|Windows-x64\.zip)$') {
    throw 'Unexpected file name'
}
if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Link refused' }
if ((Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256).Hash -ne $Sha256) { throw 'SHA-256 mismatch' }
if ($PublisherThumbprint) {
    if ($item.Extension -ne '.exe') { throw 'Authenticode applies to EXE packages only' }
    $sig = Get-AuthenticodeSignature -LiteralPath $item.FullName
    if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Thumbprint -ne $PublisherThumbprint) {
        throw 'Signing certificate did not match the supplied fingerprint'
    }
    Write-Output 'Expected Authenticode certificate verified'
}
Write-Output 'SHA-256 verified. File was not executed.'
