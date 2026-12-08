# Removes every file install.ps1 placed, restoring any original it replaced.
$ErrorActionPreference = 'Stop'
$manifestPath = Join-Path $PSScriptRoot 'installed-files.json'
if (-not (Test-Path -LiteralPath $manifestPath)) { throw 'Nothing recorded as installed (installed-files.json missing).' }
if (Get-Process -Name 'DARKSOULS' -ErrorAction SilentlyContinue) { throw 'Dark Souls is running; close it first.' }
$manifest = @(Get-Content $manifestPath -Raw | ConvertFrom-Json | ForEach-Object { $_ })
$done = 0
foreach ($entry in $manifest) {
    if ($entry.hadOriginal -and (Test-Path -LiteralPath $entry.backup)) { Copy-Item -LiteralPath $entry.backup -Destination $entry.file -Force; "restored $($entry.file)" }
    elseif (Test-Path -LiteralPath $entry.file) { Remove-Item -LiteralPath $entry.file -Force; "removed $($entry.file)" }
    $done++
}
# Old copies of the mod renamed aside by an install while the game was running.
$game = Split-Path $manifest[0].file -Parent
Get-ChildItem -LiteralPath $game -Filter '*.old-dsaccess' -ErrorAction SilentlyContinue | ForEach-Object { Remove-Item -LiteralPath $_.FullName -Force }
Remove-Item -LiteralPath $manifestPath
"Removed or restored $done files."
