@echo off
rem Start the game right in front of the monsters to check their looks and motions by hand.
rem They come back after you defeat them all. No companions, no damage to the hero, no saving.
rem Arg1 (optional) = monster ids separated by commas, in quotes. Default: mon_001,mon_003
set "IDS=%~1"
if "%IDS%"=="" set "IDS=mon_001,mon_003"
call "%~dp0run_game.bat" -EvsMeet=%IDS%
