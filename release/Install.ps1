<#
vJoy user-mode driver (preview) - installer.

Runs on a plain Windows 10 (1803 or later) / Windows 11 x64 PC with nothing but Windows itself:
no WDK, no signtool, no test-signing mode, no boot setting, no stock vJoy installation.

What it does, after showing the plan and getting a typed YES:
  1. creates a code-signing certificate ON THIS PC and signs the driver catalog with it
  2. makes this PC trust that certificate (LocalMachine Trusted Root + Trusted Publishers)
  3. deletes the certificate's private key, so nothing else can ever be signed with it
  4. copies the vJoy programs (vJoyConf, vJoyFeeder, vJoyList, JoyMonitor, vJoyInterface.dll, ...)
     to Program Files\vJoy\x64, adds Start Menu shortcuts and an "Apps & features" entry
  5. if a stock vJoy driver is installed: saves your device configuration, backs the driver up,
     removes it (the two cannot coexist) and puts the configuration back
  6. adds the driver to the driver store and creates the vJoy device

Undo everything with Uninstall.cmd.

Switches: -Yes skips the typed confirmation (for unattended use).
Written for Windows PowerShell 5.1, which every supported Windows has.
#>
param(
    [switch]$Yes
)
$ErrorActionPreference = 'Stop'

$Version     = '0.1.0-preview.2'
$HardwareId  = 'root\VID_1234&PID_BEAD&REV_0222'
$Provider    = 'vJoy user-mode prototype'
$CertSubject = "CN=vJoy user-mode driver (local build on $env:COMPUTERNAME)"
$Source      = Join-Path $PSScriptRoot 'driver'
$AppsSource  = Join-Path $PSScriptRoot 'apps\x64'
$WorkRoot    = Join-Path $env:ProgramData 'vJoy-usermode'
$Work        = Join-Path $WorkRoot 'package'
$Backup      = Join-Path $WorkRoot 'stock-vjoy-backup'
$ConfigSave  = Join-Path $WorkRoot 'device-configuration-backup.reg'
$LogFile     = Join-Path $WorkRoot 'install.log'
$AppRoot     = Join-Path $env:ProgramFiles 'vJoy'
$StartMenu   = Join-Path $env:ProgramData 'Microsoft\Windows\Start Menu\Programs\vJoy'
$UninstBase  = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall'

. (Join-Path $PSScriptRoot 'VjLib.ps1')

function Write-Step([string]$Text) { Write-Host "  $Text" }
function Stop-WithMessage([string]$Text) {
    Write-Host ''
    Write-Host "STOPPED: $Text" -ForegroundColor Red
    Write-Host 'Nothing further was changed.'
    if (-not $Yes) { Read-Host 'Press Enter to close' | Out-Null }
    exit 1
}

# ---- elevation ----
$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host 'Administrator rights are needed. Windows will ask for them now.'
    $argList = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"")
    if ($Yes) { $argList += '-Yes' }
    try { Start-Process -FilePath 'powershell.exe' -ArgumentList $argList -Verb RunAs | Out-Null }
    catch { Write-Host 'Elevation was declined. Nothing was changed.' }
    exit
}

# ---- checks that change nothing ----
Write-Host ''
Write-Host 'vJoy user-mode driver (preview) - install' -ForegroundColor Cyan
Write-Host ''

if (-not [Environment]::Is64BitOperatingSystem -or $env:PROCESSOR_ARCHITECTURE -ne 'AMD64') {
    Stop-WithMessage 'This package is for 64-bit (x64) Windows only.'
}
$build = [Environment]::OSVersion.Version.Build
if ($build -lt 17134) { Stop-WithMessage "Windows 10 version 1803 (build 17134) or later is needed. This PC is build $build." }
foreach ($f in 'driver\vjoyum.dll', 'driver\vjoyum.inf', 'driver\vjoyum.cat', 'apps\x64\vJoyInterface.dll', 'apps\x64\vJoyConf.exe', 'VjLib.ps1', 'Uninstall.ps1', 'Uninstall.cmd') {
    if (-not (Test-Path (Join-Path $PSScriptRoot $f))) { Stop-WithMessage "Missing file: $f. Extract the whole zip first." }
}
foreach ($f in 'drivers\vhf.sys', 'drivers\WUDFRd.sys', 'vhfum.dll') {
    if (-not (Test-Path (Join-Path $env:SystemRoot "System32\$f"))) { Stop-WithMessage "This Windows installation lacks $f, which the driver needs." }
}

# Present vJoy-like root devices: ours (by provider) or a stock vJoy (anything else)
$present = @(Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue |
    Where-Object { ($_.HardwareID -join ';') -match 'root\\VID_1234&PID_(BEAD|0FFB|1FFB)' })
$stock = @(); $ours = @()
foreach ($d in $present) {
    $inf  = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName 'DEVPKEY_Device_DriverInfPath' -ErrorAction SilentlyContinue).Data
    $prov = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName 'DEVPKEY_Device_DriverProvider' -ErrorAction SilentlyContinue).Data
    $item = New-Object PSObject -Property @{ InstanceId = $d.InstanceId; Inf = $inf; Provider = $prov; Name = $d.FriendlyName }
    if ($prov -eq $Provider) { $ours += $item } else { $stock += $item }
}
$existingApps = @(Get-ChildItem (Join-Path $AppRoot 'x64') -File -ErrorAction SilentlyContinue)

Write-Host 'This will:'
Write-Step "1. Create a code-signing certificate on this PC: $CertSubject"
Write-Step '2. Sign the driver catalog with it, then trust it in this PC''s'
Write-Step '   Trusted Root and Trusted Publishers stores (this PC only)'
Write-Step '3. Delete the certificate''s private key'
Write-Step "4. Copy the vJoy programs (vJoyConf, vJoyFeeder, vJoyList, JoyMonitor, vJoyInterface.dll, ...) to"
Write-Step "   $AppRoot\x64, with Start Menu shortcuts."
if ($existingApps.Count) {
    Write-Step "   $($existingApps.Count) files are already there; identical ones are left alone, different ones are saved and replaced."
}
if ($ours.Count)  { Write-Step '5. Replace the vJoy user-mode driver that is already installed' }
elseif ($stock.Count) {
    Write-Step "5. SAVE your device configuration, BACK UP and REMOVE the stock vJoy driver now installed"
    Write-Step "   ($($stock[0].Name), $($stock[0].Inf)), then put the configuration back."
    Write-Step "   Backups go to $WorkRoot"
} else { Write-Step '5. (no existing vJoy driver found)' }
Write-Step '6. Add the driver to the driver store and create the vJoy device'
Write-Host ''
Write-Host 'Notes:'
Write-Step '- Close every program that uses vJoy first (vJoyConf, vJoyFeeder, feeders, SimHub, Joystick Gremlin, games).'
Write-Step '- Force feedback is not supported by this driver.'
Write-Step '- Your vJoyConf device configuration is kept and reused.'
Write-Step '- Trusting a certificate is a security decision. See README.txt, "What you are trusting".'
Write-Host ''
if (-not $Yes) {
    $answer = Read-Host 'Type YES to continue, anything else to cancel'
    if ($answer -cne 'YES') { Write-Host 'Cancelled. Nothing was changed.'; Read-Host 'Press Enter to close' | Out-Null; exit }
}

New-Item -ItemType Directory -Force $WorkRoot | Out-Null
Start-Transcript -Path $LogFile -Append | Out-Null
$ok = $false
try {
    # ---- working copy: the extracted zip stays untouched ----
    if (Test-Path $Work) { Remove-Item -Recurse -Force $Work }
    New-Item -ItemType Directory -Force $Work | Out-Null
    Copy-Item (Join-Path $Source '*') $Work
    # The uninstaller lives on the PC too, so that the zip is not needed to remove it
    Copy-Item (Join-Path $PSScriptRoot 'Uninstall.ps1'), (Join-Path $PSScriptRoot 'Uninstall.cmd'), (Join-Path $PSScriptRoot 'VjLib.ps1') $WorkRoot -Force

    # ---- 1-3. certificate, signature, trust, delete key ----
    Write-Host 'Signing...'
    Get-ChildItem Cert:\LocalMachine\Root, Cert:\LocalMachine\TrustedPublisher |
        Where-Object { $_.Subject -eq $CertSubject } | ForEach-Object { Remove-Item $_.PSPath }

    $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $CertSubject `
        -CertStoreLocation Cert:\LocalMachine\My -KeyExportPolicy NonExportable `
        -KeyUsage DigitalSignature -HashAlgorithm SHA256 -NotAfter (Get-Date).AddYears(10)
    try {
        $cer = Join-Path $WorkRoot 'local-certificate.cer'
        Export-Certificate -Cert $cert -FilePath $cer | Out-Null
        Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
        Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null
        $sig = Set-AuthenticodeSignature -FilePath (Join-Path $Work 'vjoyum.cat') -Certificate $cert -HashAlgorithm SHA256
        if ($sig.Status -ne 'Valid') { throw "Signing the catalog failed: $($sig.StatusMessage)" }
    }
    finally {
        Remove-Item "Cert:\LocalMachine\My\$($cert.Thumbprint)" -DeleteKey -ErrorAction SilentlyContinue
    }
    Write-Step "Signed. Certificate thumbprint: $($cert.Thumbprint)"

    # ---- 4. programs (first among the changes that can fail on files in use) ----
    Write-Host 'Copying the vJoy programs...'
    if (Test-Path (Join-Path $WorkRoot 'apps-manifest.json')) { [void](Uninstall-VjApps -WorkRoot $WorkRoot) }   # earlier run of this installer
    [void](Install-VjApps -SourceDir $AppsSource -AppRoot $AppRoot -StartMenuDir $StartMenu -WorkRoot $WorkRoot -UninstallBase $UninstBase -Version $Version)

    # ---- 5. existing drivers ----
    [void](Save-VjConfig -To $ConfigSave)       # Windows may delete the stock driver's registry key with the package
    foreach ($d in $stock) {
        Write-Host "Backing up and removing the stock vJoy driver ($($d.Inf))..."
        if ($d.Inf -like 'oem*.inf') {
            New-Item -ItemType Directory -Force $Backup | Out-Null
            & pnputil.exe /export-driver $d.Inf $Backup | Out-Null
            if ($LASTEXITCODE -ne 0) { throw "Could not back up $($d.Inf); the stock driver was left in place." }
        }
        $null = cmd.exe /c "reg.exe export HKLM\SYSTEM\CurrentControlSet\services\vjoy `"$(Join-Path $WorkRoot 'services-vjoy-backup.reg')`" /y >nul 2>&1"
        & pnputil.exe /remove-device $d.InstanceId | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "Could not remove the stock vJoy device. Close every program that uses vJoy and run the installer again." }
        if ($d.Inf -like 'oem*.inf') { & pnputil.exe /delete-driver $d.Inf /uninstall | Out-Null }
    }
    foreach ($d in $ours) {
        Write-Host 'Removing the previous version of this driver...'
        & pnputil.exe /remove-device $d.InstanceId | Out-Null
        if ($d.Inf -like 'oem*.inf') { & pnputil.exe /delete-driver $d.Inf /uninstall | Out-Null }
    }

    # The key vJoyConf stores device configurations under; the saved configuration goes back if it vanished
    if (Restore-VjConfig -From $ConfigSave) { Write-Step 'Your vJoy device configuration was restored.' }
    if (-not (Test-Path 'HKLM:\SYSTEM\CurrentControlSet\services\vjoy\Parameters')) {
        New-Item -Path 'HKLM:\SYSTEM\CurrentControlSet\services\vjoy\Parameters' -Force | Out-Null
    }

    # ---- 6. driver store and device ----
    Write-Host 'Installing the driver...'
    $inf = Join-Path $Work 'vjoyum.inf'
    $pnpOut = & pnputil.exe /add-driver $inf
    if ($LASTEXITCODE -ne 0) { throw "Windows refused the driver package (pnputil exit $LASTEXITCODE): $($pnpOut -join ' ')" }

    Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
public static class VjRootDevice {
    [StructLayout(LayoutKind.Sequential)]
    struct SP_DEVINFO_DATA { public int cbSize; public Guid ClassGuid; public int DevInst; public IntPtr Reserved; }
    [DllImport("setupapi.dll", SetLastError = true)]
    static extern IntPtr SetupDiCreateDeviceInfoList(ref Guid ClassGuid, IntPtr hwndParent);
    [DllImport("setupapi.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool SetupDiCreateDeviceInfoW(IntPtr set, string name, ref Guid ClassGuid, string desc, IntPtr hwnd, int flags, ref SP_DEVINFO_DATA data);
    [DllImport("setupapi.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool SetupDiSetDeviceRegistryPropertyW(IntPtr set, ref SP_DEVINFO_DATA data, int prop, byte[] buffer, int size);
    [DllImport("setupapi.dll", SetLastError = true)]
    static extern bool SetupDiCallClassInstaller(int function, IntPtr set, ref SP_DEVINFO_DATA data);
    [DllImport("setupapi.dll", SetLastError = true)]
    static extern bool SetupDiDestroyDeviceInfoList(IntPtr set);
    [DllImport("newdev.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool UpdateDriverForPlugAndPlayDevicesW(IntPtr hwnd, string hardwareId, string infPath, int flags, out bool reboot);

    // Creates a root-enumerated device with the given hardware id and installs the INF on it.
    public static bool Create(string className, Guid classGuid, string hardwareId, string infPath) {
        IntPtr set = SetupDiCreateDeviceInfoList(ref classGuid, IntPtr.Zero);
        if (set == new IntPtr(-1)) throw new Win32Exception(Marshal.GetLastWin32Error(), "SetupDiCreateDeviceInfoList");
        try {
            SP_DEVINFO_DATA data = new SP_DEVINFO_DATA();
            data.cbSize = Marshal.SizeOf(typeof(SP_DEVINFO_DATA));
            if (!SetupDiCreateDeviceInfoW(set, className, ref classGuid, null, IntPtr.Zero, 1 /* DICD_GENERATE_ID */, ref data))
                throw new Win32Exception(Marshal.GetLastWin32Error(), "SetupDiCreateDeviceInfo");
            byte[] ids = Encoding.Unicode.GetBytes(hardwareId + "\0\0");
            if (!SetupDiSetDeviceRegistryPropertyW(set, ref data, 1 /* SPDRP_HARDWAREID */, ids, ids.Length))
                throw new Win32Exception(Marshal.GetLastWin32Error(), "SetupDiSetDeviceRegistryProperty");
            if (!SetupDiCallClassInstaller(0x19 /* DIF_REGISTERDEVICE */, set, ref data))
                throw new Win32Exception(Marshal.GetLastWin32Error(), "DIF_REGISTERDEVICE");
        } finally { SetupDiDestroyDeviceInfoList(set); }
        bool reboot;
        if (!UpdateDriverForPlugAndPlayDevicesW(IntPtr.Zero, hardwareId, infPath, 1 /* INSTALLFLAG_FORCE */, out reboot))
            throw new Win32Exception(Marshal.GetLastWin32Error(), "UpdateDriverForPlugAndPlayDevices");
        return reboot;
    }
}
'@
    $needsReboot = [VjRootDevice]::Create('HIDClass', [Guid]'745a17a0-74d3-11d0-b6fe-00a0c90f57da', $HardwareId, $inf)

    Start-Sleep -Seconds 3
    $device = @(Get-PnpDevice -PresentOnly | Where-Object { ($_.HardwareID -join ';') -match [regex]::Escape($HardwareId) })
    $joysticks = @(Get-PnpDevice -PresentOnly | Where-Object { $_.InstanceId -like 'HID\HID_DEVICE_SYSTEM_VHF&COL*' })
    Write-Host ''
    if ($device.Count -and $device[0].Status -eq 'OK') {
        $ok = $true
        Write-Host "Installed. vJoy device status: OK. Game controllers created: $($joysticks.Count)." -ForegroundColor Green
        Write-Step "Programs: $AppRoot\x64 (Start Menu: vJoy). Use 'Configure vJoy' to change devices, axes and buttons."
        if ($needsReboot) { Write-Step 'Windows asks for a restart to finish.' }
        Write-Step 'Restart the programs that use vJoy.'
    } else {
        $state = 'not found'
        if ($device.Count) { $state = $device[0].Status }
        Write-Host "The driver was installed but the device did not start (status: $state)." -ForegroundColor Yellow
        Write-Step "See README.txt, 'If it does not work'. Log: $LogFile"
    }
}
catch {
    Write-Host ''
    Write-Host "FAILED: $($_.Exception.Message)" -ForegroundColor Red
    Write-Step "Log: $LogFile"
    Write-Step 'Run Uninstall.cmd to remove whatever was installed, including the certificate.'
}
finally {
    Stop-Transcript | Out-Null
}
if (-not $Yes) { Read-Host 'Press Enter to close' | Out-Null }
if (-not $ok) { exit 1 }
