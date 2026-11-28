@echo off
rem Run automation tests headless. Arg1 = test name filter (default: "Evs." with the trailing dot).
rem Output: Work\TestReports\latest\index.json and Work\Logs\test_latest.log
set FILTER=%1
if "%FILTER%"=="" set FILTER=Evs.
"G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%~dp0..\ElvatonSaga.uproject" -ini:Engine:[ConsoleVariables]:HomeScreen.EnableHomeScreen=0 -ExecCmds="Automation RunTests %FILTER%" -TestExit="Automation Test Queue Empty" -ReportExportPath="%~dp0..\Work\TestReports\latest" -unattended -nullrhi -nosplash -nosound -log -abslog="%~dp0..\Work\Logs\test_latest.log" %2 %3 %4
python -I "%~dp0check_tests.py" "%~dp0..\Work\TestReports\latest\index.json"
