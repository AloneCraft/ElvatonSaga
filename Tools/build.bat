@echo off
rem Build the editor target. Does not use the screen.
call "G:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" ElvatonSagaEditor Win64 Development -Project="%~dp0..\ElvatonSaga.uproject" -WaitMutex -NoHotReload %*
