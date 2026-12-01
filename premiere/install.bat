@echo off
setlocal
title LuxMic Clean - install
set "SRC=%~dp0panel"
set "DST=%APPDATA%\Adobe\CEP\extensions\com.luxmic.clean"
if not exist "%SRC%\CSXS\manifest.xml" (
  echo Unzip the whole folder first, then run install.bat again.
  pause
  exit /b 1
)
tasklist /fi "imagename eq Adobe Premiere Pro.exe" 2>nul | find /i "Premiere" >nul
if not errorlevel 1 (
  echo Close Premiere Pro first, then run install.bat again.
  pause
  exit /b 1
)
if exist "%DST%" rmdir /s /q "%DST%"
mkdir "%DST%" >nul 2>&1
xcopy "%SRC%" "%DST%" /e /i /q /y >nul
if errorlevel 1 (
  echo Copy failed.
  pause
  exit /b 1
)
for %%V in (9 10 11 12 13) do reg add "HKCU\Software\Adobe\CSXS.%%V" /v PlayerDebugMode /t REG_SZ /d 1 /f >nul 2>&1
echo Installed. Open Premiere, then Window ^> Extensions ^> LuxMic Clean.
pause
