@echo off
setlocal
set "spot=forest"
if not "%~1"=="" set "spot=%~1"
if /i "%spot%"=="market" goto launch
if /i "%spot%"=="forest" goto launch
if /i "%spot%"=="bank" goto launch
if /i "%spot%"=="riverbed" goto launch
echo Usage: %~nx0 [market^|forest^|bank^|riverbed]
pause
exit /b 2

:launch
set "editor=G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"
for %%I in ("%~dp0..") do set "project=%%~fI"
set "preview=%project%\Work\Scratch\Chapter01ArtPreview"
set "script=%~dp0Chapter01Art\play_preview.py"
set "log=%preview%\Preview.log"
for %%F in ("%editor%" "%project%\ElvatonSaga.uproject" "%project%\Content\Evs\Maps\L_EvsWorld_W1.umap" "%script%") do (
    if not exist "%%~F" (
        echo File not found: "%%~F"
        pause
        exit /b 1
    )
)
if not exist "%preview%\." mkdir "%preview%"
if not exist "%preview%\." (
    echo Could not create the preview directory: "%preview%"
    pause
    exit /b 1
)
echo Starting Unreal Engine 5.8 - Chapter 1 (%spot%).
echo Startup log: "%log%"
if /i "%spot%"=="market" goto market
start "" /wait /d "%project%" "%editor%" "%project%\ElvatonSaga.uproject" /Game/Evs/Maps/L_EvsWorld_W1 -game -windowed -ResX=1920 -ResY=1080 -NoLiveCoding -UserDir="%preview%/" -abslog="%log%" -EvsChapter01Preview=%spot% -ForceEnablePython -ExecCmds="py %script%"
goto finished

:market
start "" /wait /d "%project%" "%editor%" "%project%\ElvatonSaga.uproject" /Game/Evs/Maps/L_EvsWorld_W1 -game -windowed -ResX=1920 -ResY=1080 -NoLiveCoding -UserDir="%preview%/" -abslog="%log%"

:finished
set "exit_code=%errorlevel%"
if not "%exit_code%"=="0" (
    echo Unreal Engine exited with code %exit_code%.
    echo Startup log: "%log%"
    pause
    exit /b %exit_code%
)
if not exist "%log%" (
    echo Unreal Engine closed before creating its startup log.
    echo Expected log: "%log%"
    pause
    exit /b 1
)
exit /b 0
