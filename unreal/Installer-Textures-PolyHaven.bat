@echo off
setlocal
cd /d "%~dp0"
rem Telecharge des textures Poly Haven (CC0, 4K) et les importe dans Rupture, puis relance le jeu.
set "UE_ROOT=D:\Program Files\UE_5.8"
set "SRC=%CD%\Saved\PolyHaven"
set "LOG=%CD%\Saved\Logs\PolyHaven.log"
if not exist "%CD%\Saved\Logs" mkdir "%CD%\Saved\Logs"
if not exist "%SRC%" mkdir "%SRC%"
taskkill /F /FI "IMAGENAME eq UnrealEditor.exe" /FI "WINDOWTITLE eq RupturePC*" >nul 2>&1
rem Jeu encore en chargement (pas encore de fenetre) : reconnu a son option -game, jamais l'editeur.
powershell -NoProfile -Command "Get-CimInstance Win32_Process | Where-Object { $_.Name -eq 'UnrealEditor.exe' -and $_.CommandLine -like '*-game*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }" >nul 2>&1
set /a ATTENTE=0
:attente_jeu
timeout /t 3 /nobreak >nul
set /a ATTENTE+=3
tasklist /FI "IMAGENAME eq UnrealEditor.exe" 2>nul | find /I "UnrealEditor.exe" >nul && if %ATTENTE% LSS 45 goto attente_jeu
tasklist /FI "IMAGENAME eq UnrealEditor.exe" 2>nul | find /I "UnrealEditor.exe" >nul && (echo L editeur Unreal est ouvert : ferme-le puis relance. & echo EDITEUR_OUVERT> "%LOG%" & pause & exit /b 1)
echo Telechargement des textures Poly Haven (CC0)...
echo Telechargement> "%LOG%"
for %%T in (asphalt_02 gravel_road leafy_grass beige_wall_001 clay_roof_tiles) do (
 for %%M in (diff nor_dx arm) do (
  if not exist "%SRC%\%%T_%%M_4k.jpg" (
   curl.exe -L -s -f -o "%SRC%\%%T_%%M_4k.jpg" "https://dl.polyhaven.org/file/ph-assets/Textures/jpg/4k/%%T/%%T_%%M_4k.jpg" || echo ECHEC %%T %%M>> "%LOG%"
  )
 )
)
if exist "%SRC%\import-ok.txt" del "%SRC%\import-ok.txt"
echo Import dans Unreal (quelques minutes)...
set "RUPTURE_PH_SRC=%SRC%"
"%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%CD%\RupturePC.uproject" /Engine/Maps/Templates/Template_Default -ExecutePythonScript="%CD%\Tools\import-polyhaven.py" -nullrhi -unattended -nosplash -nosound -noerrordialogs -abslog="%CD%\Saved\Logs\PolyHaven-Import.log" >> "%LOG%" 2>&1
if exist "%SRC%\import-ok.txt" (echo IMPORT_OK>> "%LOG%") else (echo IMPORT_ECHEC>> "%LOG%" & echo L import a echoue. Claude lit Saved\Logs\PolyHaven-Import.log & exit /b 1)
call "%CD%\Lancer-Rupture-12Go.bat"
