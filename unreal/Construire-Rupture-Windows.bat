@echo off
setlocal
cd /d "%~dp0"
call "%CD%\Configurer-Rupture-Cache.bat" || exit /b 1
set "PROJECT=%CD%\RupturePC.uproject"
set "RUPTURE_EXPORT=%CD%\Generated\Pilot"
set "RUPTURE_SECTOR=Pilot"
set "RUPTURE_HEADLESS=1"
set "UE_ROOT=D:\Program Files\UE_5.8"
if not exist "%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" set "UE_ROOT=%ProgramFiles%\Epic Games\UE_5.6"
if not exist "%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" set /p "UE_ROOT=Dossier racine d'Unreal Engine : "
if not exist "%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" (echo Unreal Engine introuvable. & exit /b 1)
if not exist "%RUPTURE_EXPORT%\traffic-routes.json" (echo Paquet gameplay absent. & exit /b 1)
if not exist "Content\RuptureRegion\index.json" (echo Paquet regional absent. & exit /b 1)
where python >nul 2>nul || (echo Python necessaire pour verifier les donnees. & exit /b 1)
python Tools\build-career.py Content\RuptureRegion || exit /b 1
python Tools\verify-region-runtime.py Content\RuptureRegion || exit /b 1
python Tools\verify-gameplay.py "%RUPTURE_EXPORT%" || exit /b 1
call "%UE_ROOT%\Engine\Build\BatchFiles\Build.bat" RupturePCEditor Win64 Development -Project="%PROJECT%" -WaitMutex -NoHotReloadFromIDE -NoUBA -NoUbaLocal -MaxParallelActions=1
if errorlevel 1 exit /b 1
"%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%PROJECT%" -ExecutePythonScript="%CD%\Tools\import-pilot.py" -unattended -nop4 -NoSound -NullRHI -log
if errorlevel 1 exit /b 1
if not exist "Content\Rupture\Pilot\Maps\L_Abergement_Region.umap" (echo Import du niveau echoue. & exit /b 1)
findstr /x /c:"/Game/Rupture/Pilot/Maps/L_Abergement_Region" "%RUPTURE_EXPORT%\drive-import-complete.txt" >nul || (echo Import non confirme. & exit /b 1)
if not exist "%CD%\Dist" mkdir "%CD%\Dist"
call "%UE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -project="%PROJECT%" -noP4 -platform=Win64 -clientconfig=Development -build -cook -map=/Game/Rupture/Pilot/Maps/L_Abergement_Region -stage -pak -iostore -prereqs -archive -archivedirectory="%CD%\Dist" -unattended -NoCompileEditor -ubtargs="-NoUBA -NoUbaLocal -MaxParallelActions=1"
if errorlevel 1 exit /b 1
if not exist "Dist\Windows\RupturePC.exe" (echo Executable absent apres packaging. & exit /b 1)
python Tools\verify-region-runtime.py "Dist\Windows\RupturePC\Content\RuptureRegion" || exit /b 1
echo Verification de demarrage et de conduite dans le jeu compile...
set "SMOKE_REPORT=%CD%\Dist\RuptureSmokeResult.txt"
if exist "%SMOKE_REPORT%" del "%SMOKE_REPORT%"
python Tools\run-windows-smoke.py "%CD%\Dist\Windows\RupturePC.exe" "%SMOKE_REPORT%" || exit /b 1
echo Build Windows, donnees regionales et test de conduite valides.
echo Le jeu est dans Dist\Windows\RupturePC.exe
powershell -NoProfile -File "%CD%\Tools\build-installer.ps1"
if errorlevel 1 exit /b 1
echo Installateur : Dist\Installer\Rupture_Installation.exe
