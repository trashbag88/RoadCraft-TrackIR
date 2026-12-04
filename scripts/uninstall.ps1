# Removes RoadCraft TrackIR's version.dll from the game folder (only if it is ours).
# Its settings file (RoadCraft_TrackIR.ini) and logs are left, in case you reinstall.
param([string]$GameBin = '')
$ErrorActionPreference = 'Stop'
if (-not $GameBin) {  # RoadCraft's game folder, from Steam's library list
    . (Join-Path $PSScriptRoot '..\package\installer\Find-RoadCraft.ps1')
    $GameBin = Find-RoadCraft
    if (-not $GameBin) { throw 'RoadCraft was not found in your Steam libraries; pass -GameBin <its root\bin\pc folder>.' }
}

if (Get-Process -Name 'Roadcraft - Retail', 'Roadcraft' -ErrorAction SilentlyContinue) {
    throw 'RoadCraft is running. Close the game first, then run this again.'
}
$dst = Join-Path $GameBin 'version.dll'
if (-not (Test-Path $dst)) { Write-Host 'RoadCraft TrackIR is not installed.'; return }
$name = (Get-Item $dst).VersionInfo.ProductName
if ($name -ne 'RoadCraft TrackIR') { throw "$dst is not RoadCraft TrackIR ($name); leaving it." }
Remove-Item $dst
Write-Host "Removed $dst"
