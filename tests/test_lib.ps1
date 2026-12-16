<#
Tests of release\VjLib.ps1 against temporary folders and a temporary registry key
(HKCU:\Software\VjUserModeTest). Touches nothing else. Run: powershell -File tests\test_lib.ps1
#>
$ErrorActionPreference = 'Stop'
. (Join-Path (Split-Path -Parent $PSScriptRoot) 'release\VjLib.ps1')

$script:checks = 0; $script:failed = 0
function Check([bool]$Cond, [string]$What) {
    $script:checks++
    if (-not $Cond) { $script:failed++; Write-Host "FAIL: $What" -ForegroundColor Red }
}
function Bytes([string]$Text) { [Text.Encoding]::ASCII.GetBytes($Text) }

$tmp  = Join-Path ([IO.Path]::GetTempPath()) ('vjlibtest-' + [Guid]::NewGuid().ToString('N'))
$regBase = 'HKCU:\Software\VjUserModeTest'
New-Item -ItemType Directory -Force $tmp | Out-Null
if (Test-Path $regBase) { Remove-Item $regBase -Recurse -Force }
New-Item -Path $regBase -Force | Out-Null

try {
    $src = Join-Path $tmp 'src'; New-Item -ItemType Directory $src | Out-Null
    foreach ($n in 'vJoyConf.exe', 'vJoyInterface.dll', 'vJoyList.exe', 'JoyMonitor.exe', 'vJoyFeeder.exe') { [IO.File]::WriteAllBytes((Join-Path $src $n), (Bytes "new $n")) }

    function Run-Install($name) {
        $script:app = Join-Path $tmp "$name\ProgramFiles\vJoy"
        $script:menu = Join-Path $tmp "$name\StartMenu\vJoy"
        $script:work = Join-Path $tmp "$name\ProgramData\vJoy-usermode"
        New-Item -ItemType Directory -Force $script:work | Out-Null
        [IO.File]::WriteAllText((Join-Path $script:work 'Uninstall.cmd'), '@echo off')
    }
    function Do-Install {
        return Install-VjApps -SourceDir $src -AppRoot $script:app -StartMenuDir $script:menu -WorkRoot $script:work -UninstallBase $regBase -Version 'test'
    }
    $key = Join-Path $regBase $script:VjStockAppKey

    # ---- A. clean PC ----
    Run-Install 'A'
    $m = Do-Install
    Check ((Get-ChildItem (Join-Path $app 'x64')).Count -eq 5) 'A: five files installed'
    Check (@($m.files | Where-Object action -eq 'added').Count -eq 5) 'A: all recorded as added'
    Check (Test-Path (Join-Path $menu 'Configure vJoy.lnk')) 'A: Configure shortcut'
    Check (Test-Path (Join-Path $menu 'Uninstall vJoy user-mode driver.lnk')) 'A: Uninstall shortcut'
    Check ((Get-ItemProperty $key).DllX64Location -eq (Join-Path $app 'x64')) 'A: DllX64Location value'
    Check ((Get-ItemProperty $key).DisplayName -like 'vJoy*') 'A: Apps and features entry'
    Check ((Get-ItemProperty $key).UninstallString -like '*Uninstall.cmd*') 'A: uninstall string'
    $msg = Uninstall-VjApps -WorkRoot $work
    Check (-not (Test-Path $app)) 'A: program folders removed again'
    Check (-not (Test-Path $menu)) 'A: Start Menu folder removed again'
    Check (-not (Test-Path $key)) 'A: registry key removed again'
    Check (-not (Test-Path (Join-Path $work 'apps-manifest.json'))) 'A: manifest removed'
    Check ($msg -match '5 removed') "A: summary ($msg)"

    # ---- B. an existing stock install: identical, different and unrelated files ----
    Run-Install 'B'
    $dest = Join-Path $app 'x64'; New-Item -ItemType Directory -Force $dest | Out-Null
    [IO.File]::WriteAllBytes((Join-Path $dest 'vJoyInterface.dll'), (Bytes 'new vJoyInterface.dll'))   # identical
    [IO.File]::WriteAllBytes((Join-Path $dest 'vJoyConf.exe'), (Bytes 'OLD vJoyConf'))                  # different
    [IO.File]::WriteAllBytes((Join-Path $dest 'unins000.exe'), (Bytes 'stock uninstaller'))             # unrelated
    New-Item -ItemType Directory -Force $menu | Out-Null
    [IO.File]::WriteAllText((Join-Path $menu 'Configure vJoy.lnk'), 'stock shortcut')
    New-Item -Path $key -Force | Out-Null
    New-ItemProperty -Path $key -Name DisplayName -Value 'vJoy Device Driver' -PropertyType String | Out-Null
    $m = Do-Install
    Check ((Get-Content (Join-Path $dest 'vJoyConf.exe') -Raw) -eq 'new vJoyConf.exe') 'B: different file replaced'
    Check ((Get-Content (Join-Path $work 'replaced-app-files\vJoyConf.exe') -Raw) -eq 'OLD vJoyConf') 'B: old file backed up'
    Check (@($m.files | Where-Object action -eq 'identical').Count -eq 1) 'B: identical file left alone'
    Check ((Get-Content (Join-Path $menu 'Configure vJoy.lnk') -Raw) -eq 'stock shortcut') 'B: existing shortcut untouched'
    Check ((Get-ItemProperty $key).DisplayName -eq 'vJoy Device Driver') 'B: stock registry entry untouched'
    Check ((Get-ItemProperty $key).DllX64Location -eq $dest) 'B: DllX64Location added to the stock key'
    $msg = Uninstall-VjApps -WorkRoot $work
    Check ((Get-Content (Join-Path $dest 'vJoyConf.exe') -Raw) -eq 'OLD vJoyConf') 'B: old file put back'
    Check (Test-Path (Join-Path $dest 'vJoyInterface.dll')) 'B: identical file kept'
    Check (Test-Path (Join-Path $dest 'unins000.exe')) 'B: unrelated file kept'
    Check (-not (Test-Path (Join-Path $dest 'vJoyList.exe'))) 'B: added file removed'
    Check ((Get-Content (Join-Path $menu 'Configure vJoy.lnk') -Raw) -eq 'stock shortcut') 'B: existing shortcut still there'
    Check (-not (Test-Path (Join-Path $menu 'Monitor vJoy.lnk'))) 'B: created shortcut removed'
    Check ((Get-ItemProperty $key).DisplayName -eq 'vJoy Device Driver') 'B: stock registry entry still there'
    Check (-not (Get-ItemProperty $key -Name DllX64Location -ErrorAction SilentlyContinue)) 'B: DllX64Location removed'
    Check (Test-Path $app) 'B: existing program folder kept'
    Remove-Item $key -Recurse -Force

    # ---- C. a file in use ----
    Run-Install 'C'
    $dest = Join-Path $app 'x64'; New-Item -ItemType Directory -Force $dest | Out-Null
    $locked = Join-Path $dest 'vJoyList.exe'
    [IO.File]::WriteAllBytes($locked, (Bytes 'OLD list'))
    $fs = [IO.File]::Open($locked, 'Open', 'Read', 'None')
    $threw = $false
    try { $null = Do-Install } catch { $threw = $true; $err = $_.Exception.Message }
    $fs.Dispose()
    Check $threw 'C: a locked file is reported'
    Check ($err -match 'vJoyList.exe') 'C: message names the file'
    Check (Test-Path (Join-Path $work 'apps-manifest.json')) 'C: manifest saved anyway'
    Check ((Get-Content $locked -Raw) -eq 'OLD list') 'C: locked file unchanged'
    $null = Uninstall-VjApps -WorkRoot $work
    Check (-not (Test-Path (Join-Path $dest 'vJoyConf.exe'))) 'C: files copied before the failure are removed again'
    Check ((Get-Content $locked -Raw) -eq 'OLD list') 'C: locked file still intact after rollback'
    if (Test-Path $key) { Remove-Item $key -Recurse -Force }

    # ---- D. device configuration across a driver removal ----
    $cfg = Join-Path $regBase 'vjoy\Parameters'
    $d1 = Join-Path $cfg 'Device01'; $d2 = Join-Path $cfg 'Device02'
    New-Item -Path $d1, $d2, (Join-Path $cfg 'Wdf') -Force | Out-Null
    New-ItemProperty -Path $d1 -Name HidReportDescriptor -Value ([byte[]](5, 1, 21, 0, 9, 4)) -PropertyType Binary | Out-Null
    New-ItemProperty -Path $d1 -Name HidReportDescriptorSize -Value 6 -PropertyType DWord | Out-Null
    New-ItemProperty -Path $d2 -Name HidReportDescriptorSize -Value 7 -PropertyType DWord | Out-Null
    New-ItemProperty -Path (Join-Path $cfg 'Wdf') -Name WdfMajorVersion -Value 1 -PropertyType DWord | Out-Null
    $saved = Join-Path $tmp 'saved.reg'
    Check (Save-VjConfig -To $saved -Key 'HKCU\Software\VjUserModeTest\vjoy\Parameters') 'D: config saved'
    $txt = [IO.File]::ReadAllText($saved, [Text.Encoding]::Unicode)
    Check ($txt -match 'Device01' -and $txt -match 'Device02') 'D: both devices in the saved file'
    Check ($txt -notmatch 'Wdf') 'D: driver-internal Wdf keys are not saved'
    Check (-not (Restore-VjConfig -From $saved -PsKey $cfg)) 'D: restore does nothing while a configuration exists'
    Remove-Item (Join-Path $regBase 'vjoy') -Recurse -Force      # what removing the stock driver can do
    Check (Restore-VjConfig -From $saved -PsKey $cfg) 'D: restore after the key vanished'
    Check ((Get-ItemProperty $d1).HidReportDescriptorSize -eq 6 -and (Get-ItemProperty $d2).HidReportDescriptorSize -eq 7) 'D: both devices restored'
    Check (((Get-ItemProperty $d1).HidReportDescriptor -join ',') -eq '5,1,21,0,9,4') 'D: descriptor bytes restored'
    Check (-not (Test-Path (Join-Path $cfg 'Wdf'))) 'D: Wdf key not restored'
    Remove-Item (Join-Path $regBase 'vjoy') -Recurse -Force
    Check (-not (Save-VjConfig -To (Join-Path $tmp 'none.reg') -Key 'HKCU\Software\VjUserModeTest\vjoy\Parameters')) 'D: no configuration, nothing saved'
    Check (-not (Restore-VjConfig -From (Join-Path $tmp 'missing.reg') -PsKey $cfg)) 'D: missing backup file is not an error'
}
finally {
    Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
    if (Test-Path $regBase) { Remove-Item $regBase -Recurse -Force }
}

Write-Host "$script:checks checks, $script:failed failed"
if ($script:failed) { exit 1 }
