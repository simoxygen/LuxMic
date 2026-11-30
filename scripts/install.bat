@echo off
setlocal
title LuxMic installer for OBS Studio
echo.
echo  LuxMic - noise suppression + voice polish for OBS Studio
echo  --------------------------------------------------------
echo.

rem --- need admin to write into ProgramData\obs-studio\plugins; ask Windows for it
net session >nul 2>&1
if %errorlevel% neq 0 (
  echo  Asking Windows for administrator permission...
  powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
  exit /b
)

set "SRC=%~dp0obs-dpdfnet"
set "DEST=%ProgramData%\obs-studio\plugins\obs-dpdfnet"

if not exist "%SRC%\bin\64bit\obs-dpdfnet.dll" (
  echo  ERROR: the plugin files were not found next to this installer.
  echo  Right-click the zip, choose "Extract All", and run install.bat from the extracted folder.
  echo.
  pause
  exit /b 1
)

tasklist /FI "IMAGENAME eq obs64.exe" 2>nul | find /I "obs64.exe" >nul
if %errorlevel% equ 0 (
  echo  OBS is running. Please close OBS completely, then press a key to continue.
  pause
  tasklist /FI "IMAGENAME eq obs64.exe" 2>nul | find /I "obs64.exe" >nul
  if %errorlevel% equ 0 (
    echo  OBS is still running. Close it and run install.bat again.
    pause
    exit /b 1
  )
)

echo  Installing to: %DEST%
if exist "%DEST%" rmdir /s /q "%DEST%"
if exist "%DEST%" (
  echo  ERROR: could not remove the old version. Close OBS and try again.
  pause
  exit /b 1
)
mkdir "%ProgramData%\obs-studio\plugins" >nul 2>&1
xcopy "%SRC%" "%DEST%\" /E /I /Y /Q >nul
if %errorlevel% neq 0 (
  echo  ERROR: copying the files failed.
  pause
  exit /b 1
)

rem Files from a downloaded zip carry a "blocked" mark that can stop OBS loading them.
powershell -NoProfile -Command "Get-ChildItem -LiteralPath '%DEST%' -Recurse -File | Unblock-File" >nul 2>&1

if not exist "%DEST%\bin\64bit\obs-dpdfnet.dll" (
  echo  ERROR: install finished but the plugin file is missing. Antivirus may have removed it.
  echo  Check Windows Security > Protection history, allow it, and run install.bat again.
  pause
  exit /b 1
)

echo.
echo  DONE. LuxMic is installed.
echo.
echo  In OBS: Audio Mixer ^> gear next to your mic ^> Filters ^> + ^>
echo          "LuxMic Noise Suppression + Voice Polish"
echo  Tip: OBS Settings ^> Audio ^> Sample Rate 48 kHz.
echo.
pause
endlocal
