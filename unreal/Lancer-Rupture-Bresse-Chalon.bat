@echo off
setlocal
cd /d "%~dp0"
where node >nul 2>nul || (echo Installer Node.js 22. & pause & exit /b 1)
where python >nul 2>nul || (echo Installer Python 3. & pause & exit /b 1)
python -m pip install Pillow || (pause & exit /b 1)
call npm install --prefix Tools --no-audit --no-fund || (pause & exit /b 1)
set "RUPTURE_EXPORT=%CD%\Generated\Bresse_Chalon"
set "RUPTURE_SECTOR=Bresse_Chalon"
set "RES=2K"
if /I "%~1"=="1K" set "RES=1K"
node --experimental-default-type=module Tools/export-bfc.mjs --tiles 0_-6,0_-5,1_-5,2_-5,-1_-5,-2_-5 --resolution %RES% --gameplay --cache Generated\Cache --out "%RUPTURE_EXPORT%" || (pause & exit /b 1)
python Tools/verify-export.py "%RUPTURE_EXPORT%" || (pause & exit /b 1)
call "%CD%\Ouvrir-Rupture-Conduite.bat"
