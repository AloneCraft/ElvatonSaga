@echo off
rem Launch the minimal game WITHOUT a window, save two screenshots to Work\Screens, then exit.
rem For visual verification by AI. Does not use the screen or keyboard.
"G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%~dp0..\ElvatonSaga.uproject" -game -RenderOffscreen -ResX=1600 -ResY=900 -unattended -nosplash -nosound -EvsAutoShot -log -abslog="%~dp0..\Work\Logs\autoshot.log" %*
