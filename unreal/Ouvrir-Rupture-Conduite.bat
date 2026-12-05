@echo off
setlocal
cd /d "%~dp0"
call "%CD%\Configurer-Rupture-Cache.bat" || (pause & exit /b 1)
set "UE=%ProgramFiles%\Epic Games\UE_5.6\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%UE%" if exist "D:\Program Files\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" set "UE=D:\Program Files\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%UE%" set /p "UE=Chemin complet vers UnrealEditor.exe : "
if not exist "%UE%" (echo Unreal Engine introuvable. & pause & exit /b 1)
for %%I in ("%UE%") do set "BIN=%%~dpI"
set "UBT=%BIN%..\..\Build\BatchFiles\Build.bat"
for %%R in ("%BIN%..\..\..") do set "UE_ROOT=%%~fR"
if not exist "%UBT%" (echo Unreal Build Tool introuvable. & pause & exit /b 1)
if not defined RUPTURE_EXPORT set "RUPTURE_EXPORT=%CD%\Generated\Pilot"
if not defined RUPTURE_SECTOR set "RUPTURE_SECTOR=Pilot"
if not exist "%RUPTURE_EXPORT%\manifest.json" (echo Paquet de carte absent. Utiliser le lanceur de conversion ou extraire le kit complet. & pause & exit /b 1)
if not exist "%RUPTURE_EXPORT%\vehicle-library.json" (echo Bibliotheque automobile absente. & pause & exit /b 1)
if not exist "%RUPTURE_EXPORT%\traffic-routes.json" (echo Itineraires PNJ absents. & pause & exit /b 1)
if not exist "Content\RuptureRegion\index.json" (echo Donnees regionales absentes : utiliser le kit R0.4 complet. & pause & exit /b 1)
echo Compilation du module natif. Visual Studio 2022 avec C++ et Windows SDK requis.
call "%UBT%" RupturePCEditor Win64 Development -Project="%CD%\RupturePC.uproject" -WaitMutex -NoHotReloadFromIDE -NoUBA -NoUbaLocal -MaxParallelActions=1
if errorlevel 1 (echo Compilation echouee. Voir les messages ci-dessus. & pause & exit /b 1)
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%CD%\Reprendre-Import-Rupture.ps1" -UnrealRoot "%UE_ROOT%"
if errorlevel 1 (echo L import peut etre repris au prochain lancement. & pause & exit /b 1)
"%UE%" "%CD%\RupturePC.uproject"
