@echo off
rem Run automation tests that need the GPU, without showing a window (-RenderOffscreen instead of -nullrhi).
rem Arg1 = test name filter (default: "EvsGpu."). Output: Work\TestReports\gpu_latest\index.json and Work\Logs\test_gpu_latest.log
set FILTER=%1
if "%FILTER%"=="" set FILTER=EvsGpu.
rem Delete the old report first, so that a crashed run is not reported as a pass (DEC-117).
if exist "%~dp0..\Work\TestReports\gpu_latest\index.json" del /q "%~dp0..\Work\TestReports\gpu_latest\index.json"
"G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%~dp0..\ElvatonSaga.uproject" -ini:Engine:[ConsoleVariables]:HomeScreen.EnableHomeScreen=0 -ini:EditorSettings:[/Script/UnrealEd.AnalyticsPrivacySettings]:bSendUsageData=False -ExecCmds="Automation RunTests %FILTER%" -TestExit="Automation Test Queue Empty" -ReportExportPath="%~dp0..\Work\TestReports\gpu_latest" -unattended -RenderOffscreen -nosplash -nosound -abslog="%~dp0..\Work\Logs\test_gpu_latest.log" %2 %3 %4
set EDITOR_EXIT=%ERRORLEVEL%
if not exist "%~dp0..\Work\TestReports\gpu_latest\index.json" (
  echo No test report was written. The editor may have crashed. Editor exit code: %EDITOR_EXIT%
  exit /b 1
)
python -I "%~dp0check_tests.py" "%~dp0..\Work\TestReports\gpu_latest\index.json"
