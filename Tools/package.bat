@echo off
rem Package the game for Win64 (Development). Does not use the screen.
rem Arg1 = output folder (default: D:\CodexTemp\ElvatonSaga\Package). Log: Work\Logs\package_latest.log
rem Parallel compile jobs: EVS_BUILD_JOBS (default 5). Shared machine rule: all AI chats together use at most 16 logical CPUs.
set OUT=%~1
if "%OUT%"=="" set OUT=D:\CodexTemp\ElvatonSaga\Package
if "%EVS_BUILD_JOBS%"=="" set EVS_BUILD_JOBS=5
call "G:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -project="%~dp0..\ElvatonSaga.uproject" -platform=Win64 -clientconfig=Development -build -cook -stage -pak -archive -archivedirectory="%OUT%" -unattended -utf8output -nop4 -nocompileeditor -skipbuildeditor -ubtargs="-MaxParallelActions=%EVS_BUILD_JOBS%" > "%~dp0..\Work\Logs\package_latest.log" 2>&1
set RESULT=%ERRORLEVEL%
findstr /C:"BUILD SUCCESSFUL" "%~dp0..\Work\Logs\package_latest.log" >nul
if errorlevel 1 set RESULT=1
echo package result %RESULT%
exit /b %RESULT%
