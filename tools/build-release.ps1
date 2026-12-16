<#
Assembles the end-user zip from the already built and tested package (run tools\build.ps1 first).
The catalog in the zip is UNSIGNED: each user signs it on their own PC with release\Install.cmd.
Changes nothing on the machine.
#>
param(
    [string]$Label      = (Get-Date -Format 'yyyy-MM-dd'),
    [string]$KitRoot    = 'C:\Program Files (x86)\Windows Kits\10',
    [string]$KitVersion = '10.0.26100.0'
)
$ErrorActionPreference = 'Stop'
$root  = Split-Path -Parent $PSScriptRoot
$name  = "vjoy-usermode-driver-preview-$Label"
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

$bytes = [IO.File]::ReadAllBytes((Join-Path $stage 'driver\vjoyum.dll'))
foreach ($enc in [Text.Encoding]::ASCII, [Text.Encoding]::Unicode) {
    if ($enc.GetString($bytes).IndexOf($env:USERNAME, [StringComparison]::OrdinalIgnoreCase) -ge 0) { throw 'vjoyum.dll contains the build user name' }
}

$zip = Join-Path $dist "$name.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path $stage -DestinationPath $zip
Get-ChildItem $stage -Recurse -File | ForEach-Object { $_.FullName.Substring($stage.Length + 1) }
Write-Host ''
Write-Host "Zip: $zip ($([int]((Get-Item $zip).Length / 1KB)) KB)"
Write-Host "SHA256: $((Get-FileHash $zip -Algorithm SHA256).Hash)"
