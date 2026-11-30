@echo off
setlocal
cd /d "%~dp0"
where node >nul 2>nul || (echo Installer Node.js 22 puis relancer. & pause & exit /b 1)
where python >nul 2>nul || (echo Installer Python 3 puis relancer. & pause & exit /b 1)
python -m pip install Pillow || (pause & exit /b 1)
node --experimental-default-type=module Tools/export-bfc.mjs --resolution 2K || (echo Echec export. & pause & exit /b 1)
python Tools/verify-export.py Generated/Pilot || (pause & exit /b 1)
set "UE=%ProgramFiles%\Epic Games\UE_5.6\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%UE%" set /p "UE=Chemin complet vers UnrealEditor.exe : "
if not exist "%UE%" (echo Unreal Engine introuvable. & pause & exit /b 1)
if exist "Content\Rupture\Pilot\Maps\L_Abergement_Pilot.umap" (
  "%UE%" "%CD%\RupturePC.uproject"
) else (
  "%UE%" "%CD%\RupturePC.uproject" -ExecutePythonScript="%CD%\Tools\import-pilot.py"
)
