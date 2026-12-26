@echo off
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || exit /b 1
if not exist ".\heavy01_launcher.exe" goto missing
if not exist "bin\launcher.dll" goto missing
if not exist "cstrike\bin\client.dll" goto missing
if not exist "cstrike\heavy01.dem" goto missing

call :run 1 1 1 || goto failed
call :run 2 0 1 || goto failed
call :run 3 0 0 || goto failed
call :run 4 1 0 || goto failed
call :run 5 1 0 || goto failed
call :run 6 0 0 || goto failed
call :run 7 0 1 || goto failed
call :run 8 1 1 || goto failed
echo Done. See cstrike\SourceBench.txt and cstrike\SourceBench.csv.
popd
exit /b 0

:run
echo [%1/8] Flashlight models %2, depth texture %3
set "csv=0"
set "txt=0"
if exist "cstrike\SourceBench.csv" for %%F in ("cstrike\SourceBench.csv") do set "csv=%%~zF"
if exist "cstrike\SourceBench.txt" for %%F in ("cstrike\SourceBench.txt") do set "txt=%%~zF"
".\heavy01_launcher.exe" -game cstrike -fullscreen -w 1920 -h 1080 -novid -console -language japanese -timedemo_comment light_%1_m%2_d%3 +r_flashlightmodels %2 +r_flashlightdepthtexture %3 +timedemo_profile 1 +timedemo_runcount 1 +timedemoquit heavy01
if not "%errorlevel%"=="0" exit /b 1
if not exist "cstrike\SourceBench.csv" exit /b 1
if not exist "cstrike\SourceBench.txt" exit /b 1
for %%F in ("cstrike\SourceBench.csv") do if %%~zF LEQ %csv% exit /b 1
for %%F in ("cstrike\SourceBench.txt") do if %%~zF LEQ %txt% exit /b 1
exit /b 0

:missing
echo Extract both files next to hl2_launcher.exe. Check cstrike\heavy01.dem.
goto stop

:failed
echo Game failed or a report did not grow. Stopping the series.
:stop
popd
pause
exit /b 1
