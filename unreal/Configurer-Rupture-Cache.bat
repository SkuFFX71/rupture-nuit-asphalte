@echo off
rem Process-local cache settings; no global Windows settings changed.
if not defined RUPTURE_CACHE set "RUPTURE_CACHE=%~dp0Saved\RuptureCache"
if exist D:\ if not defined RUPTURE_CACHE_EXTERNAL set "RUPTURE_CACHE=D:\RuptureCache"
if not exist "%RUPTURE_CACHE%" mkdir "%RUPTURE_CACHE%"
if not exist "%RUPTURE_CACHE%\Temp" mkdir "%RUPTURE_CACHE%\Temp"
if not exist "%RUPTURE_CACHE%\DDC" mkdir "%RUPTURE_CACHE%\DDC"
if not exist "%RUPTURE_CACHE%\Zen" mkdir "%RUPTURE_CACHE%\Zen"
if not exist "%RUPTURE_CACHE%\Temp" (echo Cache temporaire indisponible. & exit /b 1)
if not exist "%RUPTURE_CACHE%\DDC" (echo Cache DDC indisponible. & exit /b 1)
if not exist "%RUPTURE_CACHE%\Zen" (echo Cache Zen indisponible. & exit /b 1)
set "TEMP=%RUPTURE_CACHE%\Temp"
set "TMP=%TEMP%"
set "UE-LocalDataCachePath=%RUPTURE_CACHE%\DDC"
set "UE-ZenDataPath=%RUPTURE_CACHE%\Zen"
echo Cache de travail : %RUPTURE_CACHE%
exit /b 0
