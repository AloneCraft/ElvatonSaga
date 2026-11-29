@echo off
rem Copy the UE Third Person template mannequin (Manny/Quinn + animations) into Content/Characters (DEC-131).
set SRC=G:\Program Files\Epic Games\UE_5.8\Templates\TemplateResources\High\Characters\Content
set DST=%~dp0..\Content\Characters
if not exist "%SRC%\Mannequins" (
  echo Mannequin source not found: %SRC%
  exit /b 2
)
robocopy "%SRC%" "%DST%" /E /NFL /NDL /NJH /NJS /NP >nul
if %ERRORLEVEL% GEQ 8 exit /b 1
echo Copied mannequin to %DST%
exit /b 0
