@echo off
rem Launch the minimal game in a window (run by the user).
start "" "G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "%~dp0..\ElvatonSaga.uproject" -game -windowed -ResX=1920 -ResY=1080 -log
