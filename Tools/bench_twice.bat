@echo off
rem Measure the same scene twice and judge both results together (spec 20.01.03: pass only when both runs pass).
rem Usage: bench_twice.bat                       100 allies vs 200 enemies (same as bench.bat)
rem        bench_twice.bat -EvsBenchScene=walk   walk from the forest edge to the riverbed
rem        bench_twice.bat -EvsBenchScene=town   fixed view of the Sinas castle town
rem        bench_twice.bat -EvsBenchPeople=600   battle steps: 30, 100, 300, 600
rem No window. Results: Work\CombatProto\bench_perf_run1.json and bench_perf_run2.json. Exit code: 0 pass, 1 fail, 2 not judged.
setlocal
set OUT=%~dp0..\Work\CombatProto
if exist "%OUT%\bench_perf_run1.json" del /q "%OUT%\bench_perf_run1.json"
if exist "%OUT%\bench_perf_run2.json" del /q "%OUT%\bench_perf_run2.json"
call "%~dp0bench.bat" %* -EvsBenchRun=1
call "%~dp0bench.bat" %* -EvsBenchRun=2
python -I "%~dp0bench_judge.py"
exit /b %ERRORLEVEL%
