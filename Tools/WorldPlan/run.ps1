# 世界の地図（W2 のデータと仕様書の画像 2 枚）を作り直す。途中の出力は Work/WorldPlan に置く。
param([string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path, [string]$Python = 'python')
$ErrorActionPreference = 'Stop'
$w = Join-Path $Root 'Work\WorldPlan'; New-Item -ItemType Directory -Force $w | Out-Null
Set-Location $Root
& "$PSScriptRoot\compose.ps1" -Root $Root
Copy-Item "$w\world_plan_mask.raw" "$w\world_plan_mask_base.raw" -Force
& $Python -X utf8 "$PSScriptRoot\north_terrain.py"; if ($LASTEXITCODE) { throw 'north_terrain.py が失敗した' }
& $Python -X utf8 "$PSScriptRoot\wrap_edge.py"; if ($LASTEXITCODE) { throw 'wrap_edge.py が失敗した' }
& $Python -X utf8 "$PSScriptRoot\make_w2.py"; if ($LASTEXITCODE) { throw 'make_w2.py が失敗した' }
& $Python -X utf8 "$PSScriptRoot\check_w2.py"; if ($LASTEXITCODE) { throw 'check_w2.py が誤りを見つけた' }
& "$PSScriptRoot\overview.ps1" -Root $Root
& "$PSScriptRoot\draw_w2.ps1" -Out "$w\w2_paper.png"
& "$PSScriptRoot\label_w2.ps1" -In "$w\w2_paper.png" -Out "$w\w2_map.png"
& "$PSScriptRoot\shrink.ps1"
$doc = Join-Path $Root '仕様書\04_ワールド\01_ワールド全体構造'
Copy-Item "$w\w2_map_small.jpg" "$doc\世界の地図.jpg" -Force
Copy-Item "$w\world_plan.png" "$doc\世界の見取り図.png" -Force
