# Chooses which head-tracking mod RoadCraft runs with. Both turn the game camera, so only
# one may act; RoadCraft TrackIR (version.dll) stays off by itself whenever RoadCraft VR
# (dxgi.dll) is loaded. This script parks / restores the VR mod's dxgi.dll:
#
#   -Mode TrackIR  move RoadCraft VR's dxgi.dll to the backup folder (TrackIR acts)
#   -Mode VR       put RoadCraft VR's dxgi.dll back                  (VR acts, TrackIR waits)
#   -Mode Status   show what is installed
#
# Nothing else is touched: RoadCraftNoAutoReverse (dinput8.dll), configs and logs stay.
param(
    [Parameter(Mandatory)][ValidateSet('TrackIR', 'VR', 'Status')][string]$Mode,
    [string]$GameBin = '',
    [string]$Parked = (Join-Path $HOME 'pc-admin\backups\roadcraft-vr')
)
$ErrorActionPreference = 'Stop'
if (-not $GameBin) {  # RoadCraft's game folder, from Steam's library list
    . (Join-Path $PSScriptRoot '..\package\installer\Find-RoadCraft.ps1')
    $GameBin = Find-RoadCraft
    if (-not $GameBin) { throw 'RoadCraft was not found in your Steam libraries; pass -GameBin <its root\bin\pc folder>.' }
}

function Product($path) { if (Test-Path $path) { (Get-Item $path).VersionInfo.ProductName } }

$dxgi = Join-Path $GameBin 'dxgi.dll'
$parkedDxgi = Join-Path $Parked 'dxgi.dll'
$tir = Join-Path $GameBin 'version.dll'

function Show-Status {
    $vrHere = (Product $dxgi) -eq 'RoadCraft VR'
    $vrParked = (Product $parkedDxgi) -eq 'RoadCraft VR'
    $tirHere = (Product $tir) -eq 'RoadCraft TrackIR'
    Write-Host ("RoadCraft VR:      " + $(if ($vrHere) { 'installed (dxgi.dll) - VR owns the camera' } elseif ($vrParked) { "parked in $Parked" } else { 'not installed' }))
    Write-Host ("RoadCraft TrackIR: " + $(if (-not $tirHere) { 'not installed (run install.ps1)' } elseif ($vrHere) { 'installed, waiting (VR is installed)' } else { 'installed, active' }))
}

if ($Mode -eq 'Status') { Show-Status; return }

if (Get-Process -Name 'Roadcraft - Retail', 'Roadcraft' -ErrorAction SilentlyContinue) {
    throw 'RoadCraft is running. Close the game first, then run this again.'
}

if ($Mode -eq 'TrackIR') {
    if ((Product $dxgi) -eq 'RoadCraft VR') {
        New-Item -ItemType Directory -Force $Parked | Out-Null
        if (Test-Path $parkedDxgi) { Remove-Item $parkedDxgi }  # an older parked copy
        Move-Item $dxgi $parkedDxgi
        Write-Host "Parked RoadCraft VR's dxgi.dll in $Parked"
    } elseif (Test-Path $dxgi) {
        Write-Host "dxgi.dll in the game folder is not RoadCraft VR ($(Product $dxgi)); left as it is."
    }
    if ((Product $tir) -ne 'RoadCraft TrackIR') { Write-Host 'RoadCraft TrackIR is not installed yet: run install.ps1.' }
} else {
    if ((Product $dxgi) -eq 'RoadCraft VR') {
        Write-Host 'RoadCraft VR is already installed.'
    } elseif (Test-Path $dxgi) {
        throw "A different dxgi.dll ($(Product $dxgi)) is in the game folder; not replacing it."
    } elseif ((Product $parkedDxgi) -eq 'RoadCraft VR') {
        Move-Item $parkedDxgi $dxgi
        Write-Host 'Restored RoadCraft VR (dxgi.dll).'
    } else {
        throw "No parked RoadCraft VR in $Parked - reinstall it with the VR repo's scripts\install.ps1."
    }
}
Show-Status
