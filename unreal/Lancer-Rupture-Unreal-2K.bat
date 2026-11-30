@echo off
setlocal
cd /d "%~dp0"
where node >nul 2>nul || (echo Installer Node.js 22 puis relancer. & pause & exit /b 1)
where python >nul 2>nul || (echo Installer Python 3 puis relancer. & pause & exit /b 1)
python -m pip install Pillow || (pause & exit /b 1)
call npm install --prefix Tools --no-audit --no-fund || (pause & exit /b 1)
node --experimental-default-type=module Tools/export-bfc.mjs --resolution 2K --gameplay || (echo Echec export. & pause & exit /b 1)
python Tools/verify-export.py Generated/Pilot || (pause & exit /b 1)
call "%CD%\Ouvrir-Rupture-Conduite.bat"
