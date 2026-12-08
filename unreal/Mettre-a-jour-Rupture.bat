@echo off
setlocal
cd /d "%~dp0"
rem Met a jour les assets (fusil a pompe, vitres transparentes), puis compile et relance le jeu.
set "UE_ROOT=D:\Program Files\UE_5.8"
set "LOG=%CD%\Saved\Logs\Mise-a-jour.log"
if not exist "%CD%\Saved\Logs" mkdir "%CD%\Saved\Logs"
taskkill /F /FI "IMAGENAME eq UnrealEditor.exe" /FI "WINDOWTITLE eq RupturePC*" >nul 2>&1
powershell -NoProfile -Command "Get-CimInstance Win32_Process | Where-Object { $_.Name -eq 'UnrealEditor.exe' -and $_.CommandLine -like '*-game*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }" >nul 2>&1
timeout /t 5 /nobreak >nul
if exist "%CD%\Saved\assets-ok.txt" del "%CD%\Saved\assets-ok.txt"
echo Mise a jour des assets (quelques minutes)...
echo Mise a jour> "%LOG%"
"%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%CD%\RupturePC.uproject" /Engine/Maps/Templates/Template_Default -ExecutePythonScript="%CD%\Tools\update-assets.py" -nullrhi -unattended -nosplash -nosound -noerrordialogs -abslog="%CD%\Saved\Logs\Mise-a-jour-Editor.log" >> "%LOG%" 2>&1
if exist "%CD%\Saved\assets-ok.txt" (echo ASSETS_OK>> "%LOG%") else (echo ASSETS_ECHEC>> "%LOG%" & echo La mise a jour des assets a echoue, voir Saved\Logs\Mise-a-jour-Editor.log & pause & exit /b 1)
call "%CD%\Compiler-et-Jouer-Carriere.bat"
