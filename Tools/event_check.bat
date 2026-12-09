@echo off
rem Compile all events in GameData\events without the editor window (DEC-291).
rem Errors are written as "file(line,col): error: message" to Work\Logs\event_check.txt and shown here. Exit code 1 if there is an error.
set OUT=%~dp0..\Work\Logs\event_check.txt
if not exist "%~dp0..\Work\Logs" mkdir "%~dp0..\Work\Logs"
if exist "%OUT%" del /q "%OUT%"
"G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%~dp0..\ElvatonSaga.uproject" -run=EvsEventCheck -unattended -nullrhi -nosplash -nosound -abslog="%~dp0..\Work\Logs\event_check.log" >nul
if not exist "%OUT%" (
  echo No result was written: %OUT%
  exit /b 1
)
powershell -NoProfile -Command "Get-Content -Encoding UTF8 '%OUT%'"
findstr /C:": error: " "%OUT%" >nul
if errorlevel 1 exit /b 0
exit /b 1
