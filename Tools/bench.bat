@echo off
rem Launch WITHOUT a window, spawn 100 allies vs 200 enemies, measure average fps (reference only), then exit.
rem For visual verification by AI. Does not use the screen or keyboard.
"G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%~dp0..\ElvatonSaga.uproject" -game -RenderOffscreen -ResX=1920 -ResY=1080 -unattended -nosplash -nosound -EvsBench -log -abslog="%~dp0..\Work\Logs\bench.log" %*
