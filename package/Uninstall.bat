@echo off
rem RoadCraft TrackIR - double-click to uninstall. Close RoadCraft first.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0installer\Uninstall-RoadCraftTrackIR.ps1" %*
echo.
pause
