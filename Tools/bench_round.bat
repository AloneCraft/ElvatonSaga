@echo off
rem Repeat field, town, battle, menu, save and load for 30 minutes and watch the memory (spec 20.02.03).
rem Arg1 = minutes (default 30). Less than 30 minutes is not judged. No window, no sound.
rem Results: Work\CombatProto\bench_round_latest.json and bench_round_minutes.jsonl (one line per minute).
rem Exit code: 0 pass, 1 fail, 2 not judged.
setlocal
set MINUTES=%~1
if "%MINUTES%"=="" set MINUTES=30
set OUT=%~dp0..\Work\CombatProto\bench_round_latest.json
if exist "%OUT%" del /q "%OUT%"
call "%~dp0bench.bat" -EvsBenchScene=round -EvsMemMinutes=%MINUTES%
set CODE=%ERRORLEVEL%
if not exist "%OUT%" (
  echo No result file was written: %OUT%
  exit /b 1
)
exit /b %CODE%
