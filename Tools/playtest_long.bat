@echo off
rem Repeat the play test for 2 hours. Between laps it makes a save fail, reads a broken save and unplugs the controller (spec 20.08.03).
rem Arg1 = minutes (default 120). At least two laps always run. No window, no sound.
rem Output: Work\PlayTestLong\result.txt, soak.json and soak_minutes.jsonl (one line per minute). Log: Work\Logs\playtest_long.log
rem Exit code 0 only if the first line of result.txt is PASS.
setlocal
set MINUTES=%~1
if "%MINUTES%"=="" set MINUTES=120
set OUT=%~dp0..\Work\PlayTestLong\result.txt
if not exist "%~dp0..\Work\PlayTestLong" mkdir "%~dp0..\Work\PlayTestLong"
if exist "%OUT%" del /q "%OUT%"
"G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%~dp0..\ElvatonSaga.uproject" -game -RenderOffscreen -ResX=1280 -ResY=720 -unattended -nosplash -nosound -EvsPlayTest -EvsPlayTestMinutes=%MINUTES% -EvsPlayTestOut="%OUT%" -abslog="%~dp0..\Work\Logs\playtest_long.log"
if not exist "%OUT%" (
  echo No result file was written: %OUT%
  exit /b 1
)
type "%OUT%"
findstr /B /C:"PASS" "%OUT%" >nul
if errorlevel 1 exit /b 1
exit /b 0
