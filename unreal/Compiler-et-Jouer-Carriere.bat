@echo off
setlocal
cd /d "%~dp0"
set "UE_ROOT=D:\Program Files\UE_5.8"
set "LOG=%CD%\Saved\Logs\Build-Carriere.log"
if not exist "%CD%\Saved\Logs" mkdir "%CD%\Saved\Logs"
rem Attend jusqu a 90 s qu un editeur en cours de fermeture se termine.
rem Ferme le jeu s il tourne encore (fenetre "RupturePC ..."), jamais l editeur.
taskkill /F /FI "IMAGENAME eq UnrealEditor.exe" /FI "WINDOWTITLE eq RupturePC*" >nul 2>&1
rem Jeu encore en chargement (pas encore de fenetre) : reconnu a son option -game, jamais l'editeur.
powershell -NoProfile -Command "Get-CimInstance Win32_Process | Where-Object { $_.Name -eq 'UnrealEditor.exe' -and $_.CommandLine -like '*-game*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }" >nul 2>&1
timeout /t 3 /nobreak >nul
rem Ferme un editeur reste bloque sur son ecran de demarrage (ne repond plus).
taskkill /F /FI "IMAGENAME eq UnrealEditor.exe" /FI "STATUS eq NOT RESPONDING" /FI "WINDOWTITLE eq SplashScreenGuard" >nul 2>&1
set /a ATTENTE=0
:attente_editeur
tasklist /FI "IMAGENAME eq UnrealEditor.exe" 2>nul | find /I "UnrealEditor.exe" >nul || goto editeur_ferme
if %ATTENTE% GEQ 90 (echo Rupture est encore ouvert : ferme le jeu, puis relance RUPTURE-CARRIERE. & echo JEU_OUVERT> "%LOG%" & tasklist /V /FI "IMAGENAME eq UnrealEditor.exe" >> "%LOG%" 2>&1 & pause & exit /b 1)
timeout /t 5 /nobreak >nul
set /a ATTENTE+=5
goto attente_editeur
:editeur_ferme
rem Arrete une compilation precedente restee bloquee (UnrealBuildTool / UBA).
taskkill /F /IM UbaHost.exe >nul 2>&1
taskkill /F /IM UbaStorageProxy.exe >nul 2>&1
wmic process where "name='dotnet.exe' and commandline like '%%UnrealBuildTool%%'" call terminate >nul 2>&1
powershell -NoProfile -Command "Get-CimInstance Win32_Process -Filter \"name='dotnet.exe'\" | Where-Object { $_.CommandLine -like '*UnrealBuildTool*' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }" >nul 2>&1
timeout /t 2 /nobreak >nul
echo Compilation de Rupture (carriere Blacklist)... > "%LOG%"
echo Compilation de Rupture (carriere Blacklist), patiente quelques minutes...
call "%UE_ROOT%\Engine\Build\BatchFiles\Build.bat" RupturePCEditor Win64 Development -Project="%CD%\RupturePC.uproject" -WaitMutex -NoHotReloadFromIDE -NoUba -NoUbaLocal -NoPCH -MaxParallelActions=2 >> "%LOG%" 2>&1
if errorlevel 1 (
  echo BUILD_ECHEC>> "%LOG%"
  echo La compilation a echoue. Claude lit le journal : Saved\Logs\Build-Carriere.log
  exit /b 1
)
echo BUILD_OK>> "%LOG%"
call "%CD%\Lancer-Rupture-12Go.bat"
