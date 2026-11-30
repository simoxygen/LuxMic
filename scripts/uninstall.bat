@echo off
setlocal
title LuxMic uninstaller
net session >nul 2>&1
if %errorlevel% neq 0 (
  powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
  exit /b
)
tasklist /FI "IMAGENAME eq obs64.exe" 2>nul | find /I "obs64.exe" >nul
if %errorlevel% equ 0 (
  echo  Close OBS first, then press a key.
  pause
)
set "DEST=%ProgramData%\obs-studio\plugins\obs-dpdfnet"
if exist "%DEST%" (
  rmdir /s /q "%DEST%"
  echo  LuxMic removed.
) else (
  echo  LuxMic was not installed.
)
pause
endlocal
