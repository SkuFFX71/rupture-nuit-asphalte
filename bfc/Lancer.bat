@echo off
cd /d "%~dp0"
where python.exe >nul 2>nul
if not errorlevel 1 (
  python.exe serve.py --open
) else (
  py.exe -3 serve.py --open
)
pause
