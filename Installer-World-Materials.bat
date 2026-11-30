@echo off
cd /d "%~dp0"
py -3 -m pip install Pillow
if errorlevel 1 goto end
py -3 tools\build-world-materials.py
:end
pause
