@echo off
setlocal
powershell.exe -NoLogo -NoProfile -ExecutionPolicy RemoteSigned -File "%~dp0installer\windows.ps1" -Action Check
if errorlevel 1 (
    pause
    exit /b 1
)
pause
exit /b 0
