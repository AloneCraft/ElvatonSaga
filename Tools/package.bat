@echo off
rem Package the game for Win64 (Development). Does not use the screen.
rem Arg1 = output folder (default: Work\Package in the project. Work is not in git). Log: Work\Logs\package_latest.log (UTF-8)
rem Parallel compile jobs: EVS_BUILD_JOBS (default 5). Shared machine rule: all AI chats together use at most 16 logical CPUs.
rem The progress is shown in the window and also written to the log. When started by double-click, the window waits for a key at the end
rem (set EVS_NO_PAUSE=1 to skip). Saved as CP932 + CRLF so the Japanese messages show in cmd.
setlocal
set OUT=%~1
if "%OUT%"=="" set OUT=%~dp0..\Work\Package
if "%EVS_BUILD_JOBS%"=="" set EVS_BUILD_JOBS=5
set LOG=%~dp0..\Work\Logs\package_latest.log
echo 配布物を書き出します。数分から十数分かかります。下に進み具合が流れます。
echo 途中でこの窓を閉じると、書き出しが止まります。
echo 書き出し先：%OUT%
echo 記録：%LOG%
echo.
call "G:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -project="%~dp0..\ElvatonSaga.uproject" -platform=Win64 -clientconfig=Development -build -cook -stage -pak -archive -archivedirectory="%OUT%" -unattended -utf8output -nop4 -nocompileeditor -skipbuildeditor -ubtargs="-MaxParallelActions=%EVS_BUILD_JOBS%" 2>&1 | powershell -NoProfile -Command "$w = New-Object IO.StreamWriter($env:LOG, $false, (New-Object Text.UTF8Encoding $false)); try { $input | ForEach-Object { $_; $w.WriteLine($_); $w.Flush() } } finally { $w.Close() }"
set RESULT=0
findstr /C:"BUILD SUCCESSFUL" "%LOG%" >nul
if errorlevel 1 set RESULT=1
if not "%RESULT%"=="0" goto inspected
rem Inspect the output: required files present, no dev-only files or dev launch flags (Tools\package_inspect.py). Fails the package on a problem.
python -I "%~dp0package_inspect.py" inspect "%OUT%" --config Development --out "%~dp0..\Work\Logs\package_manifest.json" --report "%~dp0..\Work\Logs\package_inspect_latest.txt"
if errorlevel 1 set RESULT=1
if not "%RESULT%"=="0" goto inspected
rem Put the inspected package into one zip to hand out (user decision 2026-12-06). Unzip and run ElvatonSaga\ElvatonSaga.exe.
python -I "%~dp0package_inspect.py" zip "%OUT%" --out "%OUT%\ElvatonSaga.zip" --config Development
if errorlevel 1 set RESULT=1
:inspected
echo.
if "%RESULT%"=="0" goto ok
echo 書き出しに失敗しました。上の流れと記録の終わりを見てください。
goto done
:ok
echo 書き出しが終わりました。起動するには %OUT%\Windows\ElvatonSaga.exe を実行します。
echo 配る zip：%OUT%\ElvatonSaga.zip（展開して ElvatonSaga\ElvatonSaga.exe を起動）
:done
echo package result %RESULT%
if defined EVS_NO_PAUSE goto end
echo %cmdcmdline% | findstr /I /C:"%~nx0" >nul
if not errorlevel 1 pause
:end
exit /b %RESULT%
