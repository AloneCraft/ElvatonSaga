@echo off
rem Build the editor target. Does not use the screen.
rem Parallel compile jobs: EVS_BUILD_JOBS (default 5). Shared machine rule: all AI chats together use at most 16 logical CPUs.
if "%EVS_BUILD_JOBS%"=="" set EVS_BUILD_JOBS=5
call "G:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" ElvatonSagaEditor Win64 Development -Project="%~dp0..\ElvatonSaga.uproject" -WaitMutex -NoHotReload -MaxParallelActions=%EVS_BUILD_JOBS% %*
