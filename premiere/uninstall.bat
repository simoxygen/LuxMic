@echo off
setlocal
title LuxMic Clean - uninstall
set "DST=%APPDATA%\Adobe\CEP\extensions\com.luxmic.clean"
tasklist /fi "imagename eq Adobe Premiere Pro.exe" 2>nul | find /i "Premiere" >nul
if not errorlevel 1 (
  echo Close Premiere Pro first, then run uninstall.bat again.
  pause
  exit /b 1
)
if exist "%DST%" rmdir /s /q "%DST%"
echo Removed. Your cleaned audio files stay in Documents\LuxMic Clean.
pause
