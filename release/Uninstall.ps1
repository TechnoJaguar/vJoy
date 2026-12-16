<#
vJoy user-mode driver (preview) - uninstaller.

Removes the vJoy user-mode device, its driver package, the programs that the installer copied
(files that were already there before are left; files it replaced are put back), the Start Menu
shortcuts and "Apps & features" entry it created, and the locally generated certificate from this
PC's trust stores. Your vJoyConf device configuration is left alone.

If the installer backed up a stock vJoy driver, -RestoreStock (or answering the question)
puts that driver package back afterwards.

Switches: -Yes skips the questions (and does not restore the stock driver unless -RestoreStock is given).
#>
param(
    [switch]$Yes,
    [switch]$RestoreStock
)
$ErrorActionPreference = 'Stop'

$Provider    = 'vJoy user-mode prototype'
$CertSubject = "CN=vJoy user-mode driver (local build on $env:COMPUTERNAME)"
$WorkRoot    = Join-Path $env:ProgramData 'vJoy-usermode'
$Backup      = Join-Path $WorkRoot 'stock-vjoy-backup'

. (Join-Path $PSScriptRoot 'VjLib.ps1')

$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host 'Administrator rights are needed. Windows will ask for them now.'
    $argList = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"")
    if ($Yes) { $argList += '-Yes' }
    if ($RestoreStock) { $argList += '-RestoreStock' }
    try { Start-Process -FilePath 'powershell.exe' -ArgumentList $argList -Verb RunAs | Out-Null }
    catch { Write-Host 'Elevation was declined. Nothing was changed.' }
    exit
}

Write-Host ''
Write-Host 'vJoy user-mode driver (preview) - uninstall' -ForegroundColor Cyan
Write-Host ''

$devices = @()
foreach ($d in @(Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object { ($_.HardwareID -join ';') -match 'root\\VID_1234&PID_BEAD' })) {
    $prov = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName 'DEVPKEY_Device_DriverProvider' -ErrorAction SilentlyContinue).Data
    $inf  = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName 'DEVPKEY_Device_DriverInfPath' -ErrorAction SilentlyContinue).Data
    if ($prov -eq $Provider) { $devices += New-Object PSObject -Property @{ InstanceId = $d.InstanceId; Inf = $inf } }
}
# Driver packages of ours that are staged but not on a device
$packages = @()
$current = $null
foreach ($line in (& pnputil.exe /enum-drivers)) {
    if ($line -match '^\s*Published Name\s*:\s*(oem\d+\.inf)') { $current = $Matches[1] }
    elseif ($line -match '^\s*Original Name\s*:\s*vjoyum\.inf' -and $current) { $packages += $current }
}
$certs = @(Get-ChildItem Cert:\LocalMachine\Root, Cert:\LocalMachine\TrustedPublisher | Where-Object { $_.Subject -eq $CertSubject })
$haveApps = Test-Path (Join-Path $WorkRoot 'apps-manifest.json')
$haveBackup = Test-Path (Join-Path $Backup 'vjoy.inf')

Write-Host "Found: $($devices.Count) device(s), $($packages.Count) driver package(s), $($certs.Count) trusted certificate entr(ies), installed programs: $haveApps."
if ($haveBackup) { Write-Host "A backup of the stock vJoy driver exists in $Backup." }
Write-Host ''
if (-not $Yes) {
    $answer = Read-Host 'Type YES to remove them, anything else to cancel'
    if ($answer -cne 'YES') { Write-Host 'Cancelled. Nothing was changed.'; Read-Host 'Press Enter to close' | Out-Null; exit }
    if ($haveBackup -and -not $RestoreStock) {
        $RestoreStock = ((Read-Host 'Put the backed-up stock vJoy driver back afterwards? Type YES or NO') -ceq 'YES')
    }
}

foreach ($d in $devices) { & pnputil.exe /remove-device $d.InstanceId | Out-Null }
foreach ($p in ($packages | Select-Object -Unique)) { & pnputil.exe /delete-driver $p /uninstall | Out-Null }
foreach ($c in $certs) { Remove-Item $c.PSPath }
if (Test-Path (Join-Path $WorkRoot 'package')) { Remove-Item -Recurse -Force (Join-Path $WorkRoot 'package') }
Write-Host 'Removed the device, the driver package and the certificate.' -ForegroundColor Green
Write-Host ('  ' + (Uninstall-VjApps -WorkRoot $WorkRoot))

if ($RestoreStock -and $haveBackup) {
    Write-Host 'Restoring the stock vJoy driver...'
    & pnputil.exe /add-driver (Join-Path $Backup 'vjoy.inf') | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host 'Windows did not accept the backed-up driver. Reinstall vJoy from its own installer instead.' -ForegroundColor Yellow
    } else {
        Write-Host 'The stock driver package is back in the driver store. Run the stock vJoy installer, or "Add legacy hardware"'
        Write-Host 'in Device Manager, to recreate its device.'
    }
}

# When started from the copy under ProgramData (Start Menu, Apps & features), remove that copy too,
# after this window has closed. The backups stay.
if ($PSScriptRoot -eq $WorkRoot) {
    $names = 'Install.ps1', 'Install.cmd', 'Uninstall.ps1', 'Uninstall.cmd', 'VjLib.ps1', 'local-certificate.cer'
    $del = ($names | ForEach-Object { 'del /f /q "' + (Join-Path $WorkRoot $_) + '"' }) -join ' & '
    Start-Process -FilePath 'cmd.exe' -ArgumentList ('/c ping -n 4 127.0.0.1 >nul & ' + $del) -WindowStyle Hidden
}if (-not $Yes) { Read-Host 'Press Enter to close' | Out-Null }
