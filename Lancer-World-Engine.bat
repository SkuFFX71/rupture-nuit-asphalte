@echo off
cd /d "%~dp0"
start "" http://127.0.0.1:8768/bfc/world-engine/
py -3 -m http.server 8768 --bind 127.0.0.1
pause
