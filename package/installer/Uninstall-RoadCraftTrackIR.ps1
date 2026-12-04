# RoadCraft TrackIR - uninstaller. Removes version.dll (only if it is this mod's) and,
# if you say so, its settings and log files. Run it with Uninstall.bat.
param([string]$GameFolder = '')
$ErrorActionPreference = 'Stop'
trap { Write-Host ''; Write-Host "Not uninstalled: $($_.Exception.Message)" -ForegroundColor Red; exit 1 }
. (Join-Path $PSScriptRoot 'Find-RoadCraft.ps1')

Write-Host ''
Write-Host 'RoadCraft TrackIR - uninstaller' -ForegroundColor Cyan
Write-Host ''
$bin = if ($GameFolder) { $GameFolder } else { Find-RoadCraft }
if (-not $bin) { $bin = Ask-Folder }
if (-not $bin -or -not (Test-Path (Join-Path $bin $exeName))) { throw "RoadCraft's folder was not found." }
if (Get-Process -Name 'Roadcraft - Retail', 'Roadcraft' -ErrorAction SilentlyContinue) {
    throw 'RoadCraft is running. Close the game first, then run Uninstall.bat again.'
}
$dst = Join-Path $bin 'version.dll'
if (Test-Path $dst) {
    $name = (Get-Item $dst).VersionInfo.ProductName
    if ($name -ne 'RoadCraft TrackIR') { throw "version.dll in $bin belongs to another mod ($name); leaving it." }
    Remove-Item $dst
    Write-Host "Removed $dst" -ForegroundColor Green
} else {
    Write-Host 'RoadCraft TrackIR is not installed.'
}
$extra = Get-ChildItem $bin -File | Where-Object { $_.Name -like 'RoadCraft_TrackIR*' -or $_.Name -like 'roadcraft_trackir*' }
if ($extra) {
    $a = Read-Host "Also delete its settings and logs ($($extra.Count) files: RoadCraft_TrackIR.ini, logs)? [y/N]"
    if ($a -match '^[yY]') { $extra | Remove-Item; Write-Host 'Deleted.' } else { Write-Host 'Kept.' }
}
