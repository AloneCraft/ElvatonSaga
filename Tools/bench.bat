@echo off
rem Launch WITHOUT a window, spawn 100 allies vs 200 enemies, measure average fps (reference only), then exit.
rem For visual verification by AI. Does not use the screen or keyboard.
rem -ForceRes is required: without it the engine shrinks the picture to 888x500 to fit its imaginary 1280x720 screen. The game does not measure unless the size is 1920x1080.
"G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%~dp0..\ElvatonSaga.uproject" -game -RenderOffscreen -ResX=1920 -ResY=1080 -ForceRes -unattended -nosplash -nosound -EvsBench -abslog="%~dp0..\Work\Logs\bench.log" %*
