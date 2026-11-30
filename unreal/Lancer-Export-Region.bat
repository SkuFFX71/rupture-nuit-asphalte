@echo off
setlocal
cd /d "%~dp0"
where node >nul 2>nul || (echo Installer Node.js 22. & pause & exit /b 1)
where python >nul 2>nul || (echo Installer Python 3. & pause & exit /b 1)
python -m pip install Pillow || (pause & exit /b 1)
node Tools/export-region.mjs
echo Le plan de toutes les tuiles est dans Generated\Region\plan.json.
echo Cette conversion peut occuper beaucoup de disque. Commencer par un secteur.
set /p "COUNT=Nombre de secteurs a exporter cette fois (0 pour quitter) : "
if "%COUNT%"=="0" exit /b 0
node Tools/export-region.mjs --execute --limit "%COUNT%" --resolution 2K
pause
