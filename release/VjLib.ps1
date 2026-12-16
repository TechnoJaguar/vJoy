<#
Helpers shared by Install.ps1 and Uninstall.ps1 (dot-sourced; not run on its own).
Written for Windows PowerShell 5.1.

Everything that touches files, shortcuts or registry values outside the driver itself is here,
takes its locations as parameters, and records what it did in a manifest, so that the
uninstaller can undo exactly that and the logic can be tested against temporary folders.
#>

# The stock vJoy installer (Inno Setup) registers itself under this key. Feeders look in it for
# DllX64Location, so the same key is used when it does not exist yet.
$script:VjStockAppKey = '{8E31F76F-74C3-47F1-9550-E041EEDC5FBB}_is1'

function Get-VjSha256([string]$Path) {
    return (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash
}

# ---------------------------------------------------------------------------------------------
# vJoyConf device configuration (HKLM\SYSTEM\CurrentControlSet\services\vjoy\Parameters\DeviceNN)
# ---------------------------------------------------------------------------------------------

# Removing the stock driver package can delete its whole service key, and with it the device
# configuration that vJoyConf wrote. Save the DeviceNN part first; put it back afterwards.
function Save-VjConfig([string]$To, [string]$Key = 'HKLM\SYSTEM\CurrentControlSet\services\vjoy\Parameters') {
    $raw = Join-Path ([IO.Path]::GetTempPath()) ('vjcfg-' + [Guid]::NewGuid().ToString('N') + '.reg')
    try {
        $null = cmd.exe /c "reg.exe export `"$Key`" `"$raw`" /y >nul 2>&1"
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path $raw)) { return $false }
        $text = [IO.File]::ReadAllText($raw, [Text.Encoding]::Unicode)
        $blocks = $text -split "(\r?\n){2,}"
        $keep = @()
        foreach ($b in $blocks) {
            if ($b -match '^\s*\[[^\]]*\\Parameters\\Device\d+\]') { $keep += $b.Trim() }
        }
        if ($keep.Count -eq 0) { return $false }
        $out = 'Windows Registry Editor Version 5.00' + "`r`n`r`n" + ($keep -join "`r`n`r`n") + "`r`n"
        New-Item -ItemType Directory -Force (Split-Path -Parent $To) | Out-Null
        [IO.File]::WriteAllText($To, $out, [Text.Encoding]::Unicode)
        return $true
    }
    finally { Remove-Item $raw -Force -ErrorAction SilentlyContinue }
}

# Imports the saved configuration only if no device configuration exists now (never overwrites).
function Restore-VjConfig([string]$From, [string]$PsKey = 'HKLM:\SYSTEM\CurrentControlSet\services\vjoy\Parameters') {
    if (-not (Test-Path $From)) { return $false }
    $now = @()
    if (Test-Path $PsKey) { $now = @(Get-ChildItem $PsKey -ErrorAction SilentlyContinue | Where-Object { $_.PSChildName -like 'Device*' }) }
    if ($now.Count -gt 0) { return $false }
    $null = cmd.exe /c "reg.exe import `"$From`" >nul 2>&1"
    return ($LASTEXITCODE -eq 0)
}

# ---------------------------------------------------------------------------------------------
# vJoy programs: vJoyConf, vJoyFeeder, vJoyList, JoyMonitor, vJoyInterface.dll and friends
# ---------------------------------------------------------------------------------------------

function New-VjShortcut([string]$Path, [string]$Target, [string]$WorkDir) {
    $shell = New-Object -ComObject WScript.Shell
    $lnk = $shell.CreateShortcut($Path)
    $lnk.TargetPath = $Target
    if ($WorkDir) { $lnk.WorkingDirectory = $WorkDir }
    $lnk.Save()
}

<#
Copies the programs from SourceDir (the x64 folder of the zip) to AppRoot\x64 and records what it did.
 - a file that does not exist yet is added (and removed again on uninstall)
 - an identical file is left alone (and kept on uninstall: someone else's install put it there)
 - a different file is moved to BackupDir first, then replaced (and put back on uninstall)
Also creates Start Menu shortcuts that do not exist yet and the "Apps & features" entry if the
stock vJoy installer's key is missing. Returns the manifest; it is also saved to ManifestPath.
Throws, after saving the manifest of what was done so far, if a file is in use.
#>
function Install-VjApps {
    param(
        [Parameter(Mandatory)][string]$SourceDir,
        [Parameter(Mandatory)][string]$AppRoot,
        [Parameter(Mandatory)][string]$StartMenuDir,
        [Parameter(Mandatory)][string]$WorkRoot,
        [Parameter(Mandatory)][string]$UninstallBase,
        [string]$Version = ''
    )
    $dest      = Join-Path $AppRoot 'x64'
    $backupDir = Join-Path $WorkRoot 'replaced-app-files'
    $manifestPath = Join-Path $WorkRoot 'apps-manifest.json'
    $m = [ordered]@{
        version = $Version; appRoot = $AppRoot; startMenuDir = $StartMenuDir
        dirsCreated = @(); files = @(); shortcuts = @(); registry = $null
    }
    $failed = @()
    try {
        foreach ($d in @($AppRoot, $dest)) {
            if (-not (Test-Path $d)) { New-Item -ItemType Directory -Force $d | Out-Null; $m.dirsCreated += $d }
        }
        foreach ($src in Get-ChildItem $SourceDir -File) {
            $target = Join-Path $dest $src.Name
            $entry = [ordered]@{ path = $target; action = ''; backup = '' }
            try {
                if (-not (Test-Path $target)) {
                    Copy-Item -LiteralPath $src.FullName -Destination $target
                    $entry.action = 'added'
                }
                elseif ((Get-VjSha256 $target) -eq (Get-VjSha256 $src.FullName)) {
                    $entry.action = 'identical'
                }
                else {
                    New-Item -ItemType Directory -Force $backupDir | Out-Null
                    $bak = Join-Path $backupDir $src.Name
                    Copy-Item -LiteralPath $target -Destination $bak -Force
                    Copy-Item -LiteralPath $src.FullName -Destination $target -Force
                    $entry.action = 'replaced'; $entry.backup = $bak
                }
            }
            catch { $failed += $src.Name; $entry.action = 'failed' }
            $m.files += $entry
        }

        # Start Menu: only shortcuts that do not exist
        $links = @(
            @{ n = 'Configure vJoy';          t = (Join-Path $dest 'vJoyConf.exe') },
            @{ n = 'Monitor vJoy';            t = (Join-Path $dest 'JoyMonitor.exe') },
            @{ n = 'vJoy Device List';        t = (Join-Path $dest 'vJoyList.exe') },
            @{ n = 'vJoy Feeder (Demo)';      t = (Join-Path $dest 'vJoyFeeder.exe') },
            @{ n = 'Uninstall vJoy user-mode driver'; t = (Join-Path $WorkRoot 'Uninstall.cmd') }
        )
        if (-not (Test-Path $StartMenuDir)) { New-Item -ItemType Directory -Force $StartMenuDir | Out-Null; $m.dirsCreated += $StartMenuDir }
        foreach ($l in $links) {
            $lp = Join-Path $StartMenuDir ($l.n + '.lnk')
            if ((Test-Path $l.t) -and -not (Test-Path $lp)) {
                New-VjShortcut -Path $lp -Target $l.t -WorkDir (Split-Path -Parent $l.t)
                $m.shortcuts += $lp
            }
        }

        # "Apps & features" entry and the DLL location feeders look up
        $key = Join-Path $UninstallBase $script:VjStockAppKey
        $reg = [ordered]@{ key = $key; createdKey = $false; values = @() }
        if (-not (Test-Path $key)) {
            New-Item -Path $key -Force | Out-Null
            $reg.createdKey = $true
            $uninstCmd = 'cmd.exe /c ""' + (Join-Path $WorkRoot 'Uninstall.cmd') + '""'
            $vals = [ordered]@{
                DisplayName = 'vJoy (user-mode driver, preview)'; DisplayVersion = $Version
                Publisher = 'vJoy-UserMode'; InstallLocation = $AppRoot; UninstallString = $uninstCmd
            }
            foreach ($k in $vals.Keys) { New-ItemProperty -Path $key -Name $k -Value $vals[$k] -PropertyType String -Force | Out-Null; $reg.values += $k }
            foreach ($k in 'NoModify', 'NoRepair') { New-ItemProperty -Path $key -Name $k -Value 1 -PropertyType DWord -Force | Out-Null; $reg.values += $k }
        }
        if (-not (Get-ItemProperty -Path $key -Name 'DllX64Location' -ErrorAction SilentlyContinue)) {
            New-ItemProperty -Path $key -Name 'DllX64Location' -Value $dest -PropertyType String -Force | Out-Null
            $reg.values += 'DllX64Location'
        }
        $m.registry = $reg
    }
    finally {
        New-Item -ItemType Directory -Force $WorkRoot | Out-Null
        ($m | ConvertTo-Json -Depth 6) | Set-Content -LiteralPath $manifestPath -Encoding UTF8
    }
    if ($failed.Count) {
        throw ("These files are in use: " + ($failed -join ', ') + ". Close vJoyConf, vJoyFeeder, JoyMonitor and every program that uses vJoy, then run the installer again.")
    }
    return $m
}

# Undoes Install-VjApps from its manifest. Returns a short summary string.
function Uninstall-VjApps {
    param(
        [Parameter(Mandatory)][string]$WorkRoot
    )
    $manifestPath = Join-Path $WorkRoot 'apps-manifest.json'
    if (-not (Test-Path $manifestPath)) { return 'no program manifest found; nothing to remove' }
    $m = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
    $removed = 0; $restored = 0; $kept = 0; $stuck = @()

    foreach ($f in @($m.files)) {
        switch ($f.action) {
            'added' {
                try { if (Test-Path -LiteralPath $f.path) { Remove-Item -LiteralPath $f.path -Force }; $removed++ }
                catch { $stuck += $f.path }
            }
            'replaced' {
                try { Copy-Item -LiteralPath $f.backup -Destination $f.path -Force; $restored++ }
                catch { $stuck += $f.path }
            }
            default { $kept++ }
        }
    }
    foreach ($s in @($m.shortcuts)) { Remove-Item -LiteralPath $s -Force -ErrorAction SilentlyContinue }
    if ($m.registry) {
        if ($m.registry.createdKey) { Remove-Item -Path $m.registry.key -Recurse -Force -ErrorAction SilentlyContinue }
        else { foreach ($v in @($m.registry.values)) { Remove-ItemProperty -Path $m.registry.key -Name $v -ErrorAction SilentlyContinue } }
    }
    # Folders this installer created, deepest first, only if empty
    foreach ($d in @($m.dirsCreated) | Sort-Object { $_.Length } -Descending) {
        if ((Test-Path -LiteralPath $d) -and -not (Get-ChildItem -LiteralPath $d -Force -ErrorAction SilentlyContinue)) {
            Remove-Item -LiteralPath $d -Force -ErrorAction SilentlyContinue
        }
    }
    if (-not $stuck.Count) {
        Remove-Item -LiteralPath $manifestPath -Force -ErrorAction SilentlyContinue
        Remove-Item -LiteralPath (Join-Path $WorkRoot 'replaced-app-files') -Recurse -Force -ErrorAction SilentlyContinue
    }
    $msg = "programs: $removed removed, $restored restored to the previous version, $kept left in place"
    if ($stuck.Count) { $msg += "; in use and not changed: " + (($stuck | ForEach-Object { Split-Path -Leaf $_ }) -join ', ') }
    return $msg
}
