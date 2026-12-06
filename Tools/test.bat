@echo off
rem Run automation tests headless. Arg1 = test name filter (default: "Evs." with the trailing dot).
rem Output: Work\TestReports\latest\index.json and Work\Logs\test_latest.log
set FILTER=%1
if "%FILTER%"=="" set FILTER=Evs.
rem Source rules checked by machine before the tests (Tools\check_source.py). Fails the run on a problem.
python -I "%~dp0check_source.py" "%~dp0..\Source"
if errorlevel 1 exit /b 1
rem Delete the old report first, so that a crashed run is not reported as a pass (DEC-117).
if exist "%~dp0..\Work\TestReports\latest\index.json" del /q "%~dp0..\Work\TestReports\latest\index.json"
"G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%~dp0..\ElvatonSaga.uproject" -ini:Engine:[ConsoleVariables]:HomeScreen.EnableHomeScreen=0 -ini:EditorSettings:[/Script/UnrealEd.AnalyticsPrivacySettings]:bSendUsageData=False -ExecCmds="Automation RunTests %FILTER%" -TestExit="Automation Test Queue Empty" -ReportExportPath="%~dp0..\Work\TestReports\latest" -unattended -nullrhi -nosplash -nosound -abslog="%~dp0..\Work\Logs\test_latest.log" %2 %3 %4
set EDITOR_EXIT=%ERRORLEVEL%
if not exist "%~dp0..\Work\TestReports\latest\index.json" (
  echo No test report was written. The editor may have crashed. Editor exit code: %EDITOR_EXIT%
  exit /b 1
)
python -I "%~dp0check_tests.py" "%~dp0..\Work\TestReports\latest\index.json"
