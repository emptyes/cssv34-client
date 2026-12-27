@echo off
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || exit /b 1
if not exist ".\hl2_launcher.exe" goto missing
if not exist ".\heavy01_launcher.exe" goto missing
if not exist "bin\launcher.dll" goto missing
if not exist "cstrike\bin\client.dll" goto missing
if not exist "cstrike\heavy01.dem" goto missing

call :run 1 base hl2_launcher || goto failed
call :run 2 preload hl2_launcher -preloadflashlight || goto failed
call :run 3 alias heavy01_launcher || goto failed
call :run 4 delay hl2_launcher +wait 180 || goto failed
call :run 5 delay hl2_launcher +wait 180 || goto failed
call :run 6 alias heavy01_launcher || goto failed
call :run 7 preload hl2_launcher -preloadflashlight || goto failed
call :run 8 base hl2_launcher || goto failed
echo Done. See cstrike\SourceBench.txt and cstrike\SourceBench.csv.
popd
exit /b 0

:run
echo [%1/8] Flashlight: %2
set "csv=0"
set "txt=0"
if exist "cstrike\SourceBench.csv" for %%F in ("cstrike\SourceBench.csv") do set "csv=%%~zF"
if exist "cstrike\SourceBench.txt" for %%F in ("cstrike\SourceBench.txt") do set "txt=%%~zF"
".\%3.exe" -game cstrike -fullscreen -w 1920 -h 1080 -novid -console -language japanese -timedemo_comment flash_%1_%2 +r_flashlightmodels 1 +r_flashlightdepthtexture 1 +timedemo_profile 1 +timedemo_runcount 1 %4 %5 +timedemoquit heavy01
if not "%errorlevel%"=="0" exit /b 1
if not exist "cstrike\SourceBench.csv" exit /b 1
if not exist "cstrike\SourceBench.txt" exit /b 1
for %%F in ("cstrike\SourceBench.csv") do if %%~zF LEQ %csv% exit /b 1
for %%F in ("cstrike\SourceBench.txt") do if %%~zF LEQ %txt% exit /b 1
exit /b 0

:missing
echo Check both launchers, game DLLs and cstrike\heavy01.dem.
goto stop

:failed
echo Game failed or a report did not grow. Stopping the series.
:stop
popd
pause
exit /b 1
