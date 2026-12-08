# Installs Dark Souls Access into the game's DATA folder (next to DARKSOULS.exe).
# Any file it would replace is backed up to backup-game-files\ first, and every file it places is recorded
# in installed-files.json, so uninstall.ps1 can put the game back exactly as it was.
param([string]$Game = "C:\Program Files (x86)\Steam\steamapps\common\Dark Souls Prepare to Die Edition\DATA")
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
if (-not (Test-Path -LiteralPath (Join-Path $Game 'DARKSOULS.exe'))) { throw "DARKSOULS.exe not found in $Game" }
$running = [bool](Get-Process -Name 'DARKSOULS' -ErrorAction SilentlyContinue)
if ($running) { 'Dark Souls is running: the new files take effect the next time it starts.' }
Get-ChildItem -LiteralPath $Game -Filter '*.old-dsaccess' -ErrorAction SilentlyContinue | ForEach-Object { Remove-Item -LiteralPath $_.FullName -ErrorAction SilentlyContinue }
$backup = Join-Path $here 'backup-game-files'
New-Item -ItemType Directory -Force $backup | Out-Null
$manifestPath = Join-Path $here 'installed-files.json'
$manifest = @()
# Windows PowerShell's ConvertFrom-Json hands back a JSON array as one object; ForEach-Object unrolls it.
if (Test-Path -LiteralPath $manifestPath) { $manifest = @(Get-Content $manifestPath -Raw | ConvertFrom-Json | ForEach-Object { $_ }) }

function Place([string]$source, [string]$name) {
    $dst = Join-Path $Game $name
    $entry = $manifest | Where-Object { $_.file -eq $dst } | Select-Object -First 1
    if (-not $entry) {
        $had = Test-Path -LiteralPath $dst
        $bak = Join-Path $backup "$name.original"
        if ($had) { Copy-Item -LiteralPath $dst -Destination $bak -Force; "backed up original $name" }
        $entry = [pscustomobject]@{ file = $dst; hadOriginal = $had; backup = $bak }
        $script:manifest += $entry
    }
    if ((Test-Path -LiteralPath $dst) -and (Get-FileHash -LiteralPath $dst).Hash -eq (Get-FileHash -LiteralPath $source).Hash) { "$name already current"; return }
    # A running game holds dinput8.dll open; it can still be renamed aside, and the new copy loads next time.
    try { Copy-Item -LiteralPath $source -Destination $dst -Force -ErrorAction Stop }
    catch { Rename-Item -LiteralPath $dst -NewName "$name.old-dsaccess" -Force; Copy-Item -LiteralPath $source -Destination $dst -Force }
    "installed $name"
}

Place (Join-Path $here 'build\dinput8.dll') 'dinput8.dll'
Place (Join-Path $here 'nvda\nvdaControllerClient.dll') 'nvdaControllerClient.dll'
Place (Join-Path $here 'data\dsaccess-nav.bin') 'dsaccess-nav.bin'
Place (Join-Path $here 'data\dsaccess-goals.txt') 'dsaccess-goals.txt'
Place (Join-Path $here 'data\dsaccess-places.txt') 'dsaccess-places.txt'
Place (Join-Path $here 'data\dsaccess-locks.txt') 'dsaccess-locks.txt'
Place (Join-Path $here 'data\dsaccess-lifts.txt') 'dsaccess-lifts.txt'
$ini = Join-Path $Game 'dsaccess.ini'
if (-not (Test-Path -LiteralPath $ini)) {
    $tmp = Join-Path $env:TEMP 'dsaccess.ini'
    Set-Content -LiteralPath $tmp -Encoding ascii -Value "[DarkSoulsAccess]`r`n; Set Enabled=0 to turn the mod off without uninstalling.`r`nEnabled=1`r`n; Debug=1 logs every menu's texts and changing fields to %LOCALAPPDATA%\Dark Souls Access\dsaccess.log.`r`nDebug=0`r`n`r`n[Beacons]`r`n; Ping=0 turns the beacon sound off. AttackCues=0 turns the attack tones off.`r`nPing=1`r`nAttackCues=1`r`n; TestKeys=1 is for testing: F5 acts as L3 and test-input.txt drives a virtual controller.`r`nTestKeys=0"
    Place $tmp 'dsaccess.ini'
    Remove-Item -LiteralPath $tmp
}
ConvertTo-Json -InputObject @($manifest) | Set-Content -LiteralPath $manifestPath -Encoding utf8
"Recorded $($manifest.Count) files in installed-files.json"
