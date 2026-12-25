@echo off
rem Package the game for Win64. Does not use the screen.
rem Arg1 = output folder (default: Work\Package for Development, Work\Package-Shipping for Shipping; Work is untracked). Log: Work\Logs\package_latest.log (UTF-8; package_latest-Shipping.log for Shipping)
rem Arg2, or Arg1 alone, or env EVS_PACKAGE_CONFIG = Development (default) or Shipping. Shipping drops the dev-only launch flags and verification code
rem (UE_BUILD_SHIPPING), is inspected with --config Shipping, and is zipped as ElvatonSaga-Shipping.zip. Development keeps ElvatonSaga.zip.
rem The documents in Distribution\ and the window font (ExternalFonts\) are copied into the output before the inspection.
rem EVS_PACKAGE_EVSGAME_FONT=1 also puts in the font made from the original ROM (default: left out until the rights are checked).
rem Parallel compile jobs: EVS_BUILD_JOBS (default 5). Shared machine rule: all AI chats together use at most 16 logical CPUs.
rem The progress is shown in the window and also written to the log. When started by double-click, the window waits for a key at the end
rem (set EVS_NO_PAUSE=1 to skip). Saved as CP932 + CRLF so the Japanese messages show in cmd.
setlocal
set CONFIG=%~2
set OUT=%~1
rem PowerShell drops an empty "" argument, so a config name given alone would become the output folder. Take it as the config.
if /I "%~1"=="Shipping" set CONFIG=Shipping& set OUT=
if /I "%~1"=="Development" set CONFIG=Development& set OUT=
if "%CONFIG%"=="" set CONFIG=%EVS_PACKAGE_CONFIG%
if "%CONFIG%"=="" set CONFIG=Development
set SUFFIX=
if /I "%CONFIG%"=="Development" set CONFIG=Development
if /I "%CONFIG%"=="Shipping" set CONFIG=Shipping
if "%CONFIG%"=="Shipping" set SUFFIX=-Shipping
rem Shipping leaves out the debug files (.pdb). The inspection fails a Shipping package that has them.
set EXTRA_UAT=
if "%CONFIG%"=="Shipping" set EXTRA_UAT=-nodebuginfo
if "%CONFIG%"=="Development" goto configok
if "%CONFIG%"=="Shipping" goto configok
echo 構成は Development か Shipping を指定してください：%CONFIG%
exit /b 2
:configok
if "%OUT%"=="" set OUT=%~dp0..\Work\Package%SUFFIX%
if "%EVS_BUILD_JOBS%"=="" set EVS_BUILD_JOBS=5
set LOG=%~dp0..\Work\Logs\package_latest%SUFFIX%.log
echo 配布物を書き出します。数分から十数分かかります。下に進み具合が流れます。
echo 途中でこの窓を閉じると、書き出しが止まります。
echo 書き出し先：%OUT%
echo 記録：%LOG%
echo.
rem The archive step writes over the old output and keeps files the packaged game made when it was run before (Saved: saves, settings, crash reports).
rem The inspection fails a package that has them, so move the old Saved out to Work\Scratch first (moved, not deleted).
rem Work\Scratch may be missing (a fresh worktree). Then the move failed silently and the old Saved went into the package.
if not exist "%~dp0..\Work\Scratch" mkdir "%~dp0..\Work\Scratch"
if exist "%OUT%\Windows\ElvatonSaga\Saved" move "%OUT%\Windows\ElvatonSaga\Saved" "%~dp0..\Work\Scratch\package_old_saved_%RANDOM%%RANDOM%" >nul
if not exist "%OUT%\Windows\ElvatonSaga\Saved" goto savedmoved
echo 古い Saved を Work\Scratch へ移せませんでした。開いているファイルを閉じてから、もう一度書き出してください：%OUT%\Windows\ElvatonSaga\Saved
exit /b 1
:savedmoved
rem The archive step only writes over the old output, so a file dropped from the project stayed in the package. Put the old output aside first.
rem It is deleted after a good build and put back after a failed one. Only a folder that looks like our own package is touched.
set OLDPKG=
if not exist "%OUT%\Windows\ElvatonSaga.exe" goto oldaside
if not exist "%OUT%\Windows\Manifest_NonUFSFiles_Win64.txt" goto oldaside
if exist "%OUT%\Windows_previous\ElvatonSaga.exe" rmdir /s /q "%OUT%\Windows_previous"
move "%OUT%\Windows" "%OUT%\Windows_previous" >nul
if not exist "%OUT%\Windows" set OLDPKG=1
if "%OLDPKG%"=="1" goto oldaside
echo 前の書き出しをよけられませんでした。開いているファイルを閉じてから、もう一度書き出してください：%OUT%\Windows
exit /b 1
:oldaside
rem UAT writes UTF-8 (-utf8output), and PowerShell reads the pipe in the code page of the console. Switch it only for this line, or the log turns into broken characters.
for /f "tokens=2 delims=:" %%c in ('chcp') do set OLDCP=%%c
chcp 65001 >nul
call "G:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -project="%~dp0..\ElvatonSaga.uproject" -platform=Win64 -clientconfig=%CONFIG% %EXTRA_UAT% -build -cook -stage -pak -archive -archivedirectory="%OUT%" -unattended -utf8output -nop4 -nocompileeditor -skipbuildeditor -ubtargs="-MaxParallelActions=%EVS_BUILD_JOBS%" 2>&1 | powershell -NoProfile -Command "$w = New-Object IO.StreamWriter($env:LOG, $false, (New-Object Text.UTF8Encoding $false)); try { $input | ForEach-Object { $_; $w.WriteLine($_); $w.Flush() } } finally { $w.Close() }"
chcp %OLDCP% >nul
set RESULT=0
findstr /C:"BUILD SUCCESSFUL" "%LOG%" >nul
if errorlevel 1 set RESULT=1
if not "%OLDPKG%"=="1" goto oldsettled
if "%RESULT%"=="0" rmdir /s /q "%OUT%\Windows_previous"
if "%RESULT%"=="0" goto oldsettled
if exist "%OUT%\Windows" rmdir /s /q "%OUT%\Windows"
move "%OUT%\Windows_previous" "%OUT%\Windows" >nul
:oldsettled
if not "%RESULT%"=="0" goto inspected
rem Copy the documents, the window font and its license next to the packaged game, so that both the inspection and the zip cover them.
python -I "%~dp0package_inspect.py" add-files "%OUT%"
if errorlevel 1 set RESULT=1
if not "%RESULT%"=="0" goto inspected
rem Inspect the output: required files present, no dev-only files or dev launch flags (Tools\package_inspect.py). Fails the package on a problem.
python -I "%~dp0package_inspect.py" inspect "%OUT%" --config %CONFIG% --out "%~dp0..\Work\Logs\package_manifest%SUFFIX%.json" --report "%~dp0..\Work\Logs\package_inspect_latest%SUFFIX%.txt"
if errorlevel 1 set RESULT=1
if not "%RESULT%"=="0" goto inspected
rem Put the inspected package into one zip to hand out (user decision 2026-12-06). Unzip and run ElvatonSaga\ElvatonSaga.exe.
rem The record (SHA-256, size, config, version, commit) is written next to the zip, not into it.
python -I "%~dp0package_inspect.py" zip "%OUT%" --out "%OUT%\ElvatonSaga%SUFFIX%.zip" --record "%OUT%\ElvatonSaga%SUFFIX%_record.json" --config %CONFIG%
if errorlevel 1 set RESULT=1
:inspected
echo.
if "%RESULT%"=="0" goto ok
echo 書き出しに失敗しました。上の流れと記録の終わりを見てください。
goto done
:ok
echo 書き出しが終わりました。起動するには %OUT%\Windows\ElvatonSaga.exe を実行します。
echo 配る zip：%OUT%\ElvatonSaga%SUFFIX%.zip（展開して ElvatonSaga\ElvatonSaga.exe を起動）
echo zip の見分けの記録（SHA-256 など）：%OUT%\ElvatonSaga%SUFFIX%_record.json
:done
echo package result %RESULT%
if defined EVS_NO_PAUSE goto end
echo %cmdcmdline% | findstr /I /C:"%~nx0" >nul
if not errorlevel 1 pause
:end
exit /b %RESULT%
