<#
Removes the prototype device and its driver package; with -RemoveCertificate also the
locally generated certificate from the trust stores.

Does nothing unless -Apply is given. Run elevated.
The device configurations under services\vjoy\Parameters are left alone.
#>
param(
    [switch]$Apply,
    [switch]$RemoveCertificate
)
$ErrorActionPreference = 'Stop'
$hardwareId = 'root\VID_1234&PID_BEAD&REV_0222'
$provider   = 'vJoy user-mode prototype'
$subject    = "CN=vJoy user-mode driver (local build on $env:COMPUTERNAME)"

$devices  = @(Get-CimInstance Win32_PnPSignedDriver | Where-Object { $_.HardWareID -eq $hardwareId -and $_.DriverProviderName -eq $provider })
$certs    = @(Get-ChildItem Cert:\LocalMachine\Root, Cert:\LocalMachine\TrustedPublisher | Where-Object { $_.Subject -eq $subject })

Write-Host "Prototype devices: $($devices.Count); trusted local certificates: $($certs.Count)"
if (-not $Apply) { Write-Host 'Dry run. Use -Apply to remove them.'; return }

$identity = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (-not $identity.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run this elevated.' }

foreach ($d in $devices) {
    pnputil /remove-device $d.DeviceID
    pnputil /delete-driver $d.InfName /uninstall
}
if ($RemoveCertificate) {
    foreach ($c in $certs) { Remove-Item $c.PSPath }
}
Write-Host 'Done.'
