<#
Installs the signed package and creates the vJoy device.

It changes the driver store and the device tree, so it does
nothing unless -Apply is given. Run elevated, after tools\build.ps1 and tools\sign-package.ps1 -Apply.

The stock vJoy driver uses the same hardware id and the same control interface, so both
cannot be installed together. If the stock driver is present, this script stops unless
-ReplaceStock is given; with it, the stock device and its driver package are removed first
(its configuration under services\vjoy\Parameters is kept and reused).

It does not enable test-signing and does not change boot or Secure Boot settings.
Undo: tools\uninstall.ps1 -Apply, then reinstall stock vJoy from its installer if wanted.
#>
param(
    [switch]$Apply,
    [switch]$ReplaceStock,
    [string]$Package    = (Join-Path (Split-Path -Parent $PSScriptRoot) 'out\package'),
    [string]$KitRoot    = 'C:\Program Files (x86)\Windows Kits\10',
    [string]$KitVersion = '10.0.26100.0'
)
$ErrorActionPreference = 'Stop'
$hardwareId = 'root\VID_1234&PID_BEAD&REV_0222'
$inf    = Join-Path $Package 'vjoyum.inf'
$cat    = Join-Path $Package 'vjoyum.cat'
$devcon = Join-Path $KitRoot "Tools\$KitVersion\x64\devcon.exe"    # a release would ship its own small installer instead

if (-not (Test-Path $inf)) { throw "No package at $Package. Run tools\build.ps1 first." }

$signature = Get-AuthenticodeSignature $cat
$existing  = @(Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue | Where-Object { $_.HardwareID -contains $hardwareId })
$stockPackages = @(Get-CimInstance Win32_PnPSignedDriver | Where-Object { $_.HardWareID -eq $hardwareId -and $_.InfName -like 'oem*.inf' -and $_.DriverProviderName -ne 'vJoy user-mode prototype' })

Write-Host "Catalog signature : $($signature.Status)"
Write-Host "Devices with the vJoy hardware id now: $($existing.Count)"
foreach ($p in $stockPackages) { Write-Host "Stock driver package: $($p.InfName) $($p.DriverVersion) ($($p.DriverProviderName))" }

if (-not $Apply) {
    Write-Host ''
    Write-Host 'Dry run. With -Apply this would:'
    if ($existing.Count) { Write-Host '  - remove the existing vJoy device and its driver package (only with -ReplaceStock)' }
    Write-Host "  - stage $inf in the driver store (pnputil /add-driver)"
    Write-Host "  - create a root device with hardware id $hardwareId and install the driver on it"
    return
}

$identity = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
if (-not $identity.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run this elevated.' }
if ($signature.Status -ne 'Valid') { throw "The catalog is not signed with a certificate this machine trusts ($($signature.Status)). Run tools\sign-package.ps1 -Apply." }

if ($existing.Count) {
    if (-not $ReplaceStock) { throw 'A vJoy device is already installed. Close every feeder, then rerun with -ReplaceStock to replace it.' }
    foreach ($d in $existing) {
        pnputil /remove-device $d.InstanceId
        if ($LASTEXITCODE -ne 0) { throw "Could not remove $($d.InstanceId)" }
    }
    foreach ($p in $stockPackages) {
        pnputil /delete-driver $p.InfName /uninstall
        if ($LASTEXITCODE -ne 0) { throw "Could not delete $($p.InfName)" }
    }
}

# The key vJoyConf stores device configurations under; kept if it already exists
if (-not (Test-Path 'HKLM:\SYSTEM\CurrentControlSet\services\vjoy\Parameters')) {
    New-Item -Path 'HKLM:\SYSTEM\CurrentControlSet\services\vjoy\Parameters' -Force | Out-Null
}

pnputil /add-driver $inf
if ($LASTEXITCODE -ne 0) { throw "pnputil refused the package ($LASTEXITCODE). Nothing was installed." }

& $devcon install $inf $hardwareId
if ($LASTEXITCODE -ne 0) { throw "devcon could not create the device ($LASTEXITCODE)." }

Get-PnpDevice -PresentOnly | Where-Object { $_.HardwareID -contains $hardwareId -or $_.InstanceId -like 'HID\VID_1234&PID_BEAD*' } |
    Format-Table Status, Class, FriendlyName, InstanceId -AutoSize
