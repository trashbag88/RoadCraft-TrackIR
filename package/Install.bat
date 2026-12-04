@echo off
rem RoadCraft TrackIR - double-click to install. Close RoadCraft first.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0installer\Install-RoadCraftTrackIR.ps1" %*
echo.
pause
