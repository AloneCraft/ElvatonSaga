@echo off
rem Record the GPU time of every frame and split it by work (shadow, ground, nanite, translucent, other) (spec 20.03.03).
rem Recording is heavy, so this run is never judged. Judge the frame time with bench_twice.bat.
rem Usage: bench_gpu.bat                       100 allies vs 200 enemies (same span as bench.bat)
rem        bench_gpu.bat -EvsBenchScene=walk   walk from the forest edge to the riverbed
rem        bench_gpu.bat -EvsBenchScene=town   fixed view of the Sinas castle town
rem        bench_gpu.bat -EvsBenchPeople=600   battle steps: 30, 100, 300, 600
rem        bench_gpu.bat -DisableAsyncCompute  put all GPU work in one queue, so that the parts add up (different condition)
rem No window. Results: Work\CombatProto\bench_gpu_latest.json (summary) and bench_gpu.csv (every frame). Exit code: 0 recorded, 2 no usable record.
setlocal
set OUT=%~dp0..\Work\CombatProto
for %%F in (bench_gpu.csv bench_gpu_scene.json bench_gpu_latest.json) do if exist "%OUT%\%%F" del /q "%OUT%\%%F"
call "%~dp0bench.bat" %* -EvsBenchGpu
python -I "%~dp0bench_gpu.py"
exit /b %ERRORLEVEL%
