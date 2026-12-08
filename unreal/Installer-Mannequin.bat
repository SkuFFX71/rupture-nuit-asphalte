@echo off
rem Copie le mannequin Unreal (Manny) et ses animations depuis les modeles du moteur.
setlocal
cd /d "%~dp0"
set "UE_ROOT=D:\Program Files\UE_5.8"
set "SRC=%UE_ROOT%\Templates\TemplateResources\High\Characters\Content"
if not exist "%SRC%\Mannequins" (echo Mannequin introuvable dans %SRC% & pause & exit /b 1)
robocopy "%SRC%" "%CD%\Content\Characters" /E /NFL /NDL /NJH /NJS >nul
echo Mannequin installe dans Content\Characters.
rem Armes modelisees d'Epic (pistolet, fusil) du pack d'armes du moteur.
set "ARMES=%UE_ROOT%\Templates\TemplateResources\Standard\Weapons\Content"
if exist "%ARMES%\Pistol" (robocopy "%ARMES%" "%CD%\Content\Weapons" /E /NFL /NDL /NJH /NJS >nul & echo Armes installees dans Content\Weapons.)
