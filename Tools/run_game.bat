@echo off
setlocal
rem Keep normal play and developer review on the canonical project.
set "EVS_PROJECT_ROOT=G:\UE\5.8\ElvatonSaga"
set "EVS_PROJECT_FILE=%EVS_PROJECT_ROOT%\ElvatonSaga.uproject"
if not exist "%EVS_PROJECT_FILE%" (
    echo Project file not found: "%EVS_PROJECT_FILE%"
    exit /b 1
)
start "" /D "%EVS_PROJECT_ROOT%" "G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "%EVS_PROJECT_FILE%" -game -windowed -ResX=1920 -ResY=1080 -log %*
