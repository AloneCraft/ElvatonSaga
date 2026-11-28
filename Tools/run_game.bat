@echo off
rem Launch the minimal game in a window (run by the user). Saved as CP932 so the Japanese messages show in cmd.
rem No -log option: under Windows Terminal its log console stays blank and covers the game window. The log is still written to Saved\Logs.
echo ƒQ[ƒ€‚ð‹N“®‚µ‚Ä‚¢‚Ü‚·B‘‹‚ªo‚é‚Ü‚Å 10 •b‚©‚ç 30 •b‚©‚©‚è‚Ü‚·B
echo ‚±‚Ì•‚¢‰æ–Ê‚Í 5 •bŒã‚ÉŽ©“®‚Å•Â‚¶‚Ü‚·B
start "" "G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "%~dp0..\ElvatonSaga.uproject" -game -windowed -ResX=1920 -ResY=1080
timeout /t 5 /nobreak >nul
exit /b 0
