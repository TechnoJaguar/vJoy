<#
Signs out\package\vjoyum.cat with a certificate generated on THIS machine and makes this
machine (only) trust it. No certificate is bought and none leaves the PC.

It changes the machine's certificate stores, so it does
nothing unless -Apply is given. Run elevated.

What -Apply does:
  1. creates a self-signed code-signing certificate in LocalMachine\My (key not exportable)
  2. signs vjoyum.cat with it (SHA-256)
  3. adds the public certificate to LocalMachine\Root and LocalMachine\TrustedPublisher,
     which is what Plug and Play checks when it stages a driver package
  4. deletes the certificate and its private key from LocalMachine\My, so that nothing
     else can ever be signed with a key this machine trusts

Undo: tools\uninstall.ps1 -Apply -RemoveCertificate
#>
param(
    [switch]$Apply,
    [string]$Package    = (Join-Path (Split-Path -Parent $PSScriptRoot) 'out\package'),
    [string]$KitRoot    = 'C:\Program Files (x86)\Windows Kits\10',
    [string]$KitVersion = '10.0.26100.0'
)
$ErrorActionPreference = 'Stop'
$subject  = "CN=vJoy user-mode driver (local build on $env:COMPUTERNAME)"
$cat      = Join-Path $Package 'vjoyum.cat'
$signtool = Join-Path $KitRoot "bin\$KitVersion\x64\signtool.exe"

if (-not (Test-Path $cat)) { throw "No catalog at $cat. Run tools\build.ps1 first." }

if (-not $Apply) {
    Write-Host "Dry run. With -Apply this would:"
    Write-Host "  - create a self-signed code-signing certificate '$subject'"
    Write-Host "  - sign $cat"
    Write-Host "  - trust that certificate in LocalMachine\Root and LocalMachine\TrustedPublisher"
    Write-Host "  - delete its private key"
    return
}

$identity = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (-not $identity.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run this elevated.' }

# A rebuild gets a new certificate: stop trusting the previous ones first
Get-ChildItem Cert:\LocalMachine\Root, Cert:\LocalMachine\TrustedPublisher | Where-Object { $_.Subject -eq $subject } | ForEach-Object { Remove-Item $_.PSPath }

$cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $subject `
    -CertStoreLocation Cert:\LocalMachine\My -KeyExportPolicy NonExportable `
    -KeyUsage DigitalSignature -HashAlgorithm SHA256 -NotAfter (Get-Date).AddYears(10)
try {
    & $signtool sign /fd SHA256 /sm /s My /sha1 $cert.Thumbprint $cat
    if ($LASTEXITCODE -ne 0) { throw "signtool failed ($LASTEXITCODE)" }

    $cer = Join-Path $Package 'vjoyum-local.cer'
    Export-Certificate -Cert $cert -FilePath $cer | Out-Null
    Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
    Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null
}
finally {
    # Removes the certificate together with its private key
    Remove-Item "Cert:\LocalMachine\My\$($cert.Thumbprint)" -DeleteKey -ErrorAction SilentlyContinue
}

Write-Host "Signed and trusted on this machine. Thumbprint: $($cert.Thumbprint)"
Get-AuthenticodeSignature $cat | Format-List Status, StatusMessage
