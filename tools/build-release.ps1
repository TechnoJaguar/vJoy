<#
Assembles the end-user zip from the already built and tested package (run tools\build.ps1 first).
The catalog in the zip is UNSIGNED: each user signs it on their own PC with release\Install.cmd.
The vJoy programs (vJoyConf, vJoyFeeder, vJoyList, JoyMonitor, vJoyInterface.dll, ...) are not built
here: they are copied unmodified from an installed official vJoy 2.2.2.0 (-AppsDir), after checking
that their signatures are intact. Changes nothing on the machine.
#>
param(
    [string]$Label      = '0.1.0-preview.2',
    [string]$AppsDir    = (Join-Path $env:ProgramFiles 'vJoy\x64'),
    [string]$KitRoot    = 'C:\Program Files (x86)\Windows Kits\10',
    [string]$KitVersion = '10.0.26100.0'
)
$ErrorActionPreference = 'Stop'
$root  = Split-Path -Parent $PSScriptRoot
$name  = "vjoy-usermode-$Label"
$dist  = Join-Path $root 'dist'
$stage = Join-Path $dist $name
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force (Join-Path $stage 'driver') | Out-Null

# Driver binaries exactly as built; the catalog is regenerated so that it carries no signature
Copy-Item (Join-Path $root 'out\package\vjoyum.dll'), (Join-Path $root 'out\package\vjoyum.inf') (Join-Path $stage 'driver')
& (Join-Path $KitRoot "bin\$KitVersion\x86\Inf2Cat.exe") "/driver:$(Join-Path $stage 'driver')" /os:10_x64 /uselocaltime | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'Inf2Cat failed' }
if ((Get-AuthenticodeSignature (Join-Path $stage 'driver\vjoyum.cat')).Status -ne 'NotSigned') { throw 'catalog is unexpectedly signed' }

Copy-Item (Join-Path $root 'release\*') $stage

# ---- the vJoy programs, as published by the vJoy project ----
$appsStage = Join-Path $stage 'apps\x64'
New-Item -ItemType Directory -Force $appsStage | Out-Null
$required = 'vJoyInterface.dll', 'vJoyInterfaceWrap.dll', 'vJoyInstall.dll', 'vJoyConf.exe', 'vJoyConfig.exe', 'vJoyFeeder.exe', 'vJoyList.exe', 'JoyMonitor.exe'
foreach ($r in $required) { if (-not (Test-Path (Join-Path $AppsDir $r))) { throw "$r not found in $AppsDir. Install the official vJoy 2.2.2.0 first, or pass -AppsDir." } }
# Files that the official release signs must still carry a valid signature of the vJoy project's signers
$mustBeSigned = 'vJoyInterface.dll', 'vJoyInterfaceWrap.dll', 'vJoyConf.exe', 'vJoyFeeder.exe', 'vJoyList.exe', 'JoyMonitor.exe'
$rows = @()
foreach ($file in Get-ChildItem $AppsDir -File | Sort-Object Name) {
    $sig = Get-AuthenticodeSignature $file.FullName
    $signer = ''
    if ($sig.SignerCertificate) { $signer = ($sig.SignerCertificate.Subject -replace '^CN=([^,]+).*', '$1') }
    if ($mustBeSigned -contains $file.Name) {
        if ($sig.Status -ne 'Valid') { throw "$($file.Name): signature is $($sig.Status)" }
        if ($signer -notmatch 'Brunner Elektronik AG|Shaul Eizikovich') { throw "$($file.Name): unexpected signer '$signer'" }
    }
    Copy-Item $file.FullName $appsStage
    $status = [string]$sig.Status; if ($status -eq 'NotSigned') { $status = 'not signed' }
    $rows += ('{0,-26} {1,-16} {2,-12} {3,-24} {4}' -f $file.Name, $file.VersionInfo.FileVersion, $status, $signer, (Get-FileHash $file.FullName -Algorithm SHA256).Hash)
}
@"
vJoy programs included in apps\x64
==================================

These files are NOT built by this project. They are copied unmodified from the official vJoy
2.2.2.0 release (https://github.com/BrunnerInnovation/vJoy/releases), as installed by its installer.
Where the release signs a file, the signature is intact and was checked when this zip was assembled.
vJoy is MIT-licensed (Copyright (c) 2017 Shaul Eizikovich and contributors); see LICENSE.txt.

Other components in that folder:
- msvcp120.dll, msvcr120.dll, msvcp140.dll, msvcp140_1.dll, vcruntime140.dll, mfc140u.dll are Microsoft
  Visual C++ runtime libraries, redistributed as the vJoy installer redistributes them.
- LBIndustrialCtrls.dll (LBSoft di Bonotto Luca) is a third-party control library used by the vJoyFeeder
  demo, redistributed as the vJoy installer does. Its licence terms were not checked by this project.
- Only 64-bit programs are included. 32-bit feeders bring their own 32-bit vJoyInterface.dll.

File                       Version          Signature    Signed by                SHA-256
$($rows -join "`r`n")
"@ | Set-Content -LiteralPath (Join-Path $stage 'THIRD-PARTY.txt') -Encoding ASCII
# Source, so that the binaries can be inspected and rebuilt
$src = Join-Path $stage 'source'
New-Item -ItemType Directory -Force $src | Out-Null
Copy-Item (Join-Path $root 'DESIGN.md'), (Join-Path $root 'README.md'), (Join-Path $root 'LICENSE') $src
foreach ($d in 'core', 'driver', 'tests', 'tools', 'release') { Copy-Item (Join-Path $root $d) $src -Recurse }

# The zip is meant for other people: take the developer's own folder names out of the text files
Get-ChildItem $stage -Recurse -File -Include *.md,*.ps1,*.c,*.h,*.cpp,*.txt,*.inf,*.vcxproj | Where-Object { $_.DirectoryName -ne (Join-Path $stage 'driver') } | ForEach-Object {
    $text = [IO.File]::ReadAllText($_.FullName)
    $clean = $text -replace [regex]::Escape($env:USERPROFILE), '%USERPROFILE%' -replace [regex]::Escape($env:COMPUTERNAME), 'THIS-PC'
    if ($clean -ne $text) { [IO.File]::WriteAllText($_.FullName, $clean) }
}

# Nothing in the zip, binaries included, may contain the build machine's user or computer name
foreach ($file in Get-ChildItem $stage -Recurse -File) {
    $bytes = [IO.File]::ReadAllBytes($file.FullName)
    foreach ($enc in [Text.Encoding]::ASCII, [Text.Encoding]::Unicode) {
        $s = $enc.GetString($bytes)
        foreach ($needle in $env:USERNAME, $env:COMPUTERNAME) {
            if ($needle -and $s.IndexOf($needle, [StringComparison]::OrdinalIgnoreCase) -ge 0) { throw "$($file.Name) contains '$needle'" }
        }
    }
}

$zip = Join-Path $dist "$name.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path $stage -DestinationPath $zip
Get-ChildItem $stage -Recurse -File | ForEach-Object { $_.FullName.Substring($stage.Length + 1) }
Write-Host ''
Write-Host "Zip: $zip ($([int]((Get-Item $zip).Length / 1KB)) KB)"
Write-Host "SHA256: $((Get-FileHash $zip -Algorithm SHA256).Hash)"
