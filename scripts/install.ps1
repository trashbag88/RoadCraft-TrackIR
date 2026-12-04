# Copies the built version.dll (RoadCraft TrackIR) next to the RoadCraft game executable.
# Refuses while the game runs, and refuses to overwrite a version.dll that isn't ours.
# Leaves every other mod alone (RoadCraft VR's dxgi.dll, RoadCraftNoAutoReverse's dinput8.dll).
param(
    [string]$GameBin = '',
    [ValidateSet('Release', 'Debug')][string]$Config = 'Release'
)
$ErrorActionPreference = 'Stop'
if (-not $GameBin) {  # RoadCraft's game folder, from Steam's library list
    . (Join-Path $PSScriptRoot '..\package\installer\Find-RoadCraft.ps1')
    $GameBin = Find-RoadCraft
    if (-not $GameBin) { throw 'RoadCraft was not found in your Steam libraries; pass -GameBin <its root\bin\pc folder>.' }
}

$src = Join-Path $PSScriptRoot "..\build\$Config\version.dll"
if (-not (Test-Path $src)) { throw "Build output not found: $src (run: cmake --build --preset $($Config.ToLower()))" }
if (-not (Test-Path (Join-Path $GameBin 'Roadcraft - Retail.exe'))) { throw "RoadCraft not found in $GameBin" }
if (Get-Process -Name 'Roadcraft - Retail', 'Roadcraft' -ErrorAction SilentlyContinue) {
    throw 'RoadCraft is running. Close the game first, then run this again.'
}

$dst = Join-Path $GameBin 'version.dll'
if (Test-Path $dst) {
    $name = (Get-Item $dst).VersionInfo.ProductName
    if ($name -ne 'RoadCraft TrackIR') { throw "A different version.dll ($name) is already installed at $dst; not overwriting it." }
}
Copy-Item $src $dst -Force
Write-Host "Installed $dst"

$vr = Join-Path $GameBin 'dxgi.dll'
if ((Test-Path $vr) -and (Get-Item $vr).VersionInfo.ProductName -eq 'RoadCraft VR') {
    Write-Host 'Note: RoadCraft VR (dxgi.dll) is also installed. While it is, TrackIR stays off.'
    Write-Host '      To play with TrackIR:  .\Switch-RoadCraftMod.ps1 -Mode TrackIR'
}
