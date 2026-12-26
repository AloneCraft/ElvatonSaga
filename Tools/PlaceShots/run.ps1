# 場所の表（JSON）の所を、画面を出さずに撮る。 例： Tools\PlaceShots\run.ps1 Tools\PlaceShots\w1.json
param([string]$Places = "$PSScriptRoot\w1.json", [string]$Out = "$PSScriptRoot\..\..\Work\Screens\Places")
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
New-Item -ItemType Directory -Force $Out | Out-Null
$env:EVS_SHOT_DIR = (Resolve-Path $Out).Path -replace '\\', '/'
$env:EVS_SHOT_PLACES = (Resolve-Path $Places).Path
$py = "$PSScriptRoot\ue_place_shots.py" -replace '\\', '/'
& "G:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$root\ElvatonSaga.uproject" -game -RenderOffscreen -ResX=1600 -ResY=900 -unattended -nosplash -nosound "-ExecCmds=py $py" "-abslog=$root\Work\Logs\place_shots.log" | Out-Null
Select-String -Path "$root\Work\Logs\place_shots.log" -Pattern 'EVS_PLACE' | ForEach-Object { $_.Line.Substring(0, [Math]::Min(200, $_.Line.Length)) }
