@echo off
setlocal
cd /d "%~dp0"
rem Remplit les emplacements de materiau des voitures, puis compile et relance le jeu.
set "UE_ROOT=D:\Program Files\UE_5.8"
set "LOG=%CD%\Saved\Logs\Materiaux-Voitures.log"
if not exist "%CD%\Saved\Logs" mkdir "%CD%\Saved\Logs"
taskkill /F /FI "IMAGENAME eq UnrealEditor.exe" /FI "WINDOWTITLE eq RupturePC*" >nul 2>&1
powershell -NoProfile -Command "Get-CimInstance Win32_Process | Where-Object { $_.Name -eq 'UnrealEditor.exe' -and $_.CommandLine -like '*-game*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }" >nul 2>&1
timeout /t 5 /nobreak >nul
if exist "%CD%\Saved\slots-ok.txt" del "%CD%\Saved\slots-ok.txt"
set "RUPTURE_CARS=bmw-m3-e46,bmw-m2-f87,bmw-m4-g82,audi-rs3-8y,mercedes-amg-c63-s,porsche-911-gt3,alpine-a110-s,toyota-gr-supra-a90,ford-mustang-dark-horse,chevrolet-corvette-c8,mazda-mx5-nd,lotus-emira-v6,ferrari-458-italia"
echo Materiaux des voitures (quelques minutes)...
echo Reimport> "%LOG%"
"%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%CD%\RupturePC.uproject" /Engine/Maps/Templates/Template_Default -ExecutePythonScript="%CD%\Tools\assign-car-slots.py" -nullrhi -unattended -nosplash -nosound -noerrordialogs -abslog="%CD%\Saved\Logs\Materiaux-Voitures-Editor.log" >> "%LOG%" 2>&1
if exist "%CD%\Saved\slots-ok.txt" (echo MATERIAUX_OK>> "%LOG%") else (echo MATERIAUX_ECHEC>> "%LOG%" & exit /b 1)
call "%CD%\Compiler-et-Jouer-Carriere.bat"
