<#
Builds and checks everything that can be built without touching the machine:
  1. host tests of the device logic (out\tests)
  2. the UMDF driver DLL (out\driver\Release\vjoyum.dll)
  3. the driver package folder (out\package: vjoyum.dll, vjoyum.inf, unsigned vjoyum.cat)
  4. Microsoft's INF verifier on the package INF

Nothing here installs, loads, signs or registers anything.
Needs Visual Studio (C++ tools) and the WDK. -VJoySource is only used for the ABI cross-check.
#>
param(
    [string]$VJoySource = (Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'vJoy'),   # a clone of BrunnerInnovation/vJoy next to this repository
    [string]$VsRoot     = 'C:\Program Files\Microsoft Visual Studio\18\Community',
    [string]$KitRoot    = 'C:\Program Files (x86)\Windows Kits\10',
    [string]$KitVersion = '10.0.26100.0'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out  = Join-Path $root 'out'
$failed = @()

function Invoke-Step([string]$Name, [scriptblock]$Body) {
    Write-Host "== $Name"
    & $Body
    if ($LASTEXITCODE -ne 0) { $script:failed += $Name; Write-Host "   FAILED (exit $LASTEXITCODE)" }
}

# ---- 1. host tests ----
$tests = Join-Path $out 'tests'
New-Item -ItemType Directory -Force $tests | Out-Null
$vsdev = Join-Path $VsRoot 'Common7\Tools\VsDevCmd.bat'

Invoke-Step 'compile and run test_core' {
    cmd /c "`"$vsdev`" -arch=amd64 -no_logo 2>nul & cd /d `"$tests`" & cl /nologo /W4 /WX /O1 /D_CRT_SECURE_NO_WARNINGS `"$root\tests\test_core.c`" `"$root\core\vjcore.c`" /Fe:test_core.exe >build_core.log 2>&1 && .\test_core.exe"
}
if (Test-Path (Join-Path $VJoySource 'inc\public.h')) {
    Invoke-Step 'compile and run test_abi (against the real vJoy headers)' {
        cmd /c "`"$vsdev`" -arch=amd64 -no_logo 2>nul & cd /d `"$tests`" & cl /nologo /W3 /EHsc /std:c++17 /I `"$VJoySource\inc`" `"$root\tests\test_abi.cpp`" /Fe:test_abi.exe >build_abi.log 2>&1 && .\test_abi.exe"
    }
} else {
    Write-Host "== test_abi skipped: no vJoy source at $VJoySource"
}

Invoke-Step 'run the installer-library tests (temporary folders and registry key only)' {
    powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'tests\test_lib.ps1')
}

# ---- 2. driver ----
# WDK 10.0.26100 ships build tasks for Visual Studio 2022 only, hence VisualStudioVersion=17.0.
# Spectre-mitigated libraries are not installed on the development PC. Package verification and
# catalog creation are done below with the tools directly, because the MSBuild tasks for them
# do not load under that override.
$msbuild = Join-Path $VsRoot 'MSBuild\Current\Bin\MSBuild.exe'
Invoke-Step 'build vjoyum.dll (UMDF 2.15, Release x64)' {
    & $msbuild (Join-Path $root 'driver\vjoyum.vcxproj') /nologo /v:m /p:Configuration=Release /p:Platform=x64 `
        /p:VisualStudioVersion=17.0 /p:SpectreMitigation=false /p:SkipPackageVerification=true /p:EnableInf2cat=false
}

# ---- 3. package folder ----
$package = Join-Path $out 'package'
if (Test-Path $package) { Remove-Item -Recurse -Force $package }
New-Item -ItemType Directory -Force $package | Out-Null
$dll = Join-Path $out 'driver\Release\vjoyum.dll'
$inf = Join-Path $out 'driver\obj\Release\vjoyum.inf'      # stamped copy (DriverVer, architecture, UMDF version)
if ((Test-Path $dll) -and (Test-Path $inf)) {
    Copy-Item $dll, $inf $package
    Invoke-Step 'create the (unsigned) catalog' {
        & (Join-Path $KitRoot "bin\$KitVersion\x86\Inf2Cat.exe") /driver:$package /os:10_x64 /uselocaltime
    }
    # ---- 4. INF verifier ----
    Invoke-Step 'InfVerif (Windows driver rules)' {
        & (Join-Path $KitRoot "Tools\$KitVersion\x64\infverif.exe") /v /w (Join-Path $package 'vjoyum.inf')
    }
} else {
    $failed += 'package (driver did not build)'
}

Write-Host ''
if ($failed.Count) { Write-Host "FAILED: $($failed -join '; ')"; exit 1 }
Write-Host "All steps passed. Package: $package"
Get-ChildItem $package | Format-Table Name, Length -AutoSize
