@echo off
cd /d "%~dp0"
where node >nul 2>nul || (echo Installer Node.js 22 ou plus recent. & pause & exit /b 1)
node --experimental-default-type=module tools/generate-world-region.mjs
if errorlevel 1 (echo Generation interrompue. Voir les erreurs ci-dessus.) else (echo Voir world-engine-output. Rien n'est modifie dans le jeu.)
pause
