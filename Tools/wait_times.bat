@echo off
rem Measure the waiting time of startup, new game and load, three times, and judge the medians (spec 20.06).
rem Usage: wait_times.bat          three runs
rem        wait_times.bat first    one run, not judged. Use it right after restarting the PC.
rem No window, no sound. Exit code: 0 pass, 1 fail, 2 not judged.
python -I "%~dp0wait_times.py" %*
exit /b %ERRORLEVEL%
