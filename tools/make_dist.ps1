# Builds the zip to give to other players: dist\RoadCraft-TrackIR-<version>.zip
#   version.dll, TrackIRCheck.exe, Install.bat / Uninstall.bat (+ installer\), README.txt, licenses\
# Build first:  cmake --build build --config Release
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$version = if ((Get-Content (Join-Path $root 'CMakeLists.txt') -Raw) -match 'project\(\w+ VERSION ([\d.]+)') { $Matches[1] } else { throw 'version not found' }
$dll = Join-Path $root 'build\Release\version.dll'
$probe = Join-Path $root 'build\Release\trackir_probe.exe'
foreach ($f in $dll, $probe) { if (-not (Test-Path $f)) { throw "Missing $f - build Release first." } }
if ((Get-Item $dll).VersionInfo.ProductName -ne 'RoadCraft TrackIR') { throw 'version.dll is not RoadCraft TrackIR' }

$name = "RoadCraft-TrackIR-$version"
$stage = Join-Path $root "dist\$name"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item (Join-Path $root 'package\*') $stage -Recurse
Copy-Item $dll $stage
Copy-Item $probe (Join-Path $stage 'TrackIRCheck.exe')
$readme = Join-Path $stage 'README.txt'
(Get-Content $readme -Raw).Replace('{VERSION}', $version) | Set-Content $readme -NoNewline

# Nothing personal goes out: no user names or paths from this PC in any text file.
$me = $env:USERNAME
foreach ($f in Get-ChildItem $stage -Recurse -File) {
    if (Select-String -Path $f.FullName -Pattern ([regex]::Escape($me)), 'C:\\Users' -SimpleMatch:$false -Quiet) {
        throw "Personal path or name in $($f.Name) - not packaging."
    }
}

$zip = Join-Path $root "dist\$name.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path $stage -DestinationPath $zip
Write-Host "Made $zip ($([math]::Round((Get-Item $zip).Length / 1KB)) KB)"
