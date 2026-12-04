# RoadCraft TrackIR - installer.
# Finds RoadCraft in your Steam libraries (or asks for the folder), and copies version.dll
# next to the game. Nothing else on the PC is changed. Run it with Install.bat.
param([string]$GameFolder = '')
$ErrorActionPreference = 'Stop'
trap { Write-Host ''; Write-Host "Not installed: $($_.Exception.Message)" -ForegroundColor Red; exit 1 }
$here = Split-Path -Parent $PSScriptRoot   # the unzipped folder
$dll = Join-Path $here 'version.dll'
. (Join-Path $PSScriptRoot 'Find-RoadCraft.ps1')

Write-Host ''
Write-Host 'RoadCraft TrackIR - installer' -ForegroundColor Cyan
Write-Host ''
if (-not (Test-Path $dll)) { throw "version.dll is missing from $here - unzip the whole package first." }

if ($GameFolder) {
    if (-not (Test-Path (Join-Path $GameFolder $exeName))) { throw "'$exeName' is not in $GameFolder" }
    $bin = $GameFolder
} else {
    $bin = Find-RoadCraft
    if ($bin) { Write-Host "Found RoadCraft: $bin" }
    else {
        Write-Host 'RoadCraft was not found in your Steam libraries - please pick its folder.'
        $bin = Ask-Folder
        if (-not $bin) { throw "No RoadCraft folder picked (it is the one with '$exeName' in it)." }
    }
}

if (Get-Process -Name 'Roadcraft - Retail', 'Roadcraft' -ErrorAction SilentlyContinue) {
    throw 'RoadCraft is running. Close the game first, then run Install.bat again.'
}

$dst = Join-Path $bin 'version.dll'
if (Test-Path $dst) {
    $name = (Get-Item $dst).VersionInfo.ProductName
    if ($name -ne 'RoadCraft TrackIR') {
        throw "Another mod already uses version.dll in the game folder ($name). Not replacing it - remove that mod first."
    }
    Write-Host 'Updating the installed RoadCraft TrackIR.'
}
Copy-Item $dll $dst -Force
Unblock-File $dst -ErrorAction SilentlyContinue   # downloaded zips mark their files as "from the internet"
Write-Host "Installed: $dst" -ForegroundColor Green

$np = Get-ItemProperty 'HKCU:\Software\NaturalPoint\NaturalPoint\NPClient Location' -Name Path -ErrorAction SilentlyContinue
if (-not $np) {
    Write-Host ''
    Write-Host 'Note: the TrackIR software was not found. Install TrackIR 5 from naturalpoint.com' -ForegroundColor Yellow
    Write-Host '      (or use opentrack with the "freetrack 2.0 Enhanced" output) before playing.' -ForegroundColor Yellow
}
$vr = Join-Path $bin 'dxgi.dll'
if ((Test-Path $vr) -and (Get-Item $vr).VersionInfo.ProductName -eq 'RoadCraft VR') {
    Write-Host ''
    Write-Host 'Note: RoadCraft VR (dxgi.dll) is installed too. While it is, TrackIR stays off.' -ForegroundColor Yellow
}
Write-Host ''
Write-Host 'Done. Start the TrackIR software, then RoadCraft. End = cockpit mouse look off/on; F12 (TrackIR) = centre.'
Write-Host 'Settings: RoadCraft_TrackIR.ini in the game folder (made on the first start). See README.txt.'
