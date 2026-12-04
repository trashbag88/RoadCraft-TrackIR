# Shared by the installer and uninstaller: where RoadCraft is.
$exeName = 'Roadcraft - Retail.exe'

# Every Steam library (from Steam's own list), checked for RoadCraft's game folder.
function Find-RoadCraft {
    $libs = @()
    $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -Name SteamPath -ErrorAction SilentlyContinue).SteamPath
    if ($steam) {
        $steam = $steam -replace '/', '\'
        $libs += $steam
        $vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
        if (Test-Path $vdf) {
            foreach ($line in Get-Content $vdf) {
                if ($line -match '"path"\s+"([^"]+)"') { $libs += ($Matches[1] -replace '\\\\', '\') }
            }
        }
    }
    foreach ($lib in ($libs | Select-Object -Unique)) {
        $bin = Join-Path $lib 'steamapps\common\RoadCraft\root\bin\pc'
        if (Test-Path (Join-Path $bin $exeName)) { return $bin }
    }
    return $null
}

# A folder picker, for a game that is not in a Steam library Steam knows about.
function Ask-Folder {
    Add-Type -AssemblyName System.Windows.Forms
    $dlg = New-Object System.Windows.Forms.FolderBrowserDialog
    $dlg.Description = "Pick RoadCraft's game folder: the one with '$exeName' in it (usually ...\steamapps\common\RoadCraft\root\bin\pc)"
    if ($dlg.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK) { return $null }
    $p = $dlg.SelectedPath
    foreach ($c in @($p, (Join-Path $p 'root\bin\pc'))) { if (Test-Path (Join-Path $c $exeName)) { return $c } }
    return $null
}
