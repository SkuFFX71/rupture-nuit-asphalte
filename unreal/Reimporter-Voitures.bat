@echo off
setlocal
cd /d "%~dp0"
rem Reimporte les voitures corrigees (jantes), puis relance le jeu.
set "UE_ROOT=D:\Program Files\UE_5.8"
set "LOG=%CD%\Saved\Logs\Reimport-Voitures.log"
if not exist "%CD%\Saved\Logs" mkdir "%CD%\Saved\Logs"
taskkill /F /FI "IMAGENAME eq UnrealEditor.exe" /FI "WINDOWTITLE eq RupturePC*" >nul 2>&1
powershell -NoProfile -Command "Get-CimInstance Win32_Process | Where-Object { $_.Name -eq 'UnrealEditor.exe' -and $_.CommandLine -like '*-game*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }" >nul 2>&1
timeout /t 5 /nobreak >nul
if exist "%CD%\Saved\reimport-ok.txt" del "%CD%\Saved\reimport-ok.txt"
set "RUPTURE_CARS=ford-mustang-dark-horse,porsche-911-gt3,alpine-a110-s"
echo Reimport des voitures (quelques minutes)...
echo Reimport> "%LOG%"
"%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%CD%\RupturePC.uproject" /Engine/Maps/Templates/Template_Default -ExecutePythonScript="%CD%\Tools\reimport-cars.py" -nullrhi -unattended -nosplash -nosound -noerrordialogs -abslog="%CD%\Saved\Logs\Reimport-Voitures-Editor.log" >> "%LOG%" 2>&1
if exist "%CD%\Saved\reimport-ok.txt" (echo REIMPORT_OK>> "%LOG%") else (echo REIMPORT_ECHEC>> "%LOG%" & exit /b 1)
call "%CD%\Lancer-Rupture-12Go.bat"
