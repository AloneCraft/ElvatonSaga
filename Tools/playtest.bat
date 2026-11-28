@echo off
rem Run the in-game play test (-EvsPlayTest) windowless and report PASS/FAIL.
rem Output: Work\PlayTest\result.txt  Log: Work\Logs\playtest_latest.log  Exit code 0 only if first line is PASS.
set OUT=%~dp0..\Work\PlayTest\result.txt
if not exist "%~dp0..\Work\PlayTest" mkdir "%~dp0..\Work\PlayTest"
if exist "%OUT%" del /q "%OUT%"
"G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%~dp0..\ElvatonSaga.uproject" -game -RenderOffscreen -ResX=1280 -ResY=720 -unattended -nosplash -nosound -EvsPlayTest -EvsPlayTestOut="%OUT%" -log -abslog="%~dp0..\Work\Logs\playtest_latest.log"
if not exist "%OUT%" (
  echo No result file was written: %OUT%
  exit /b 1
)
type "%OUT%"
findstr /B /C:"PASS" "%OUT%" >nul
if errorlevel 1 exit /b 1
exit /b 0
