@echo off
rem Render the original music (node, no external samples) and import it as SoundWave assets. Does not open a window.
rem Output: Work\Music\out\*.wav, Content\Evs\Audio\Music\*.uasset, log: Work\Logs\import_music.log
node "%~dp0music\render.cjs" "%~dp0..\Work\Music\out"
if errorlevel 1 exit /b 1
"G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%~dp0..\ElvatonSaga.uproject" -run=pythonscript -script="%~dp0music\import_music.py" -unattended -nullrhi -nosplash -nosound -abslog="%~dp0..\Work\Logs\import_music.log"
if errorlevel 1 exit /b 1
findstr /c:"EvsMusicImport: DONE" "%~dp0..\Work\Logs\import_music.log"
