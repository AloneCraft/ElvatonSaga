# W1の反映と引き継ぎ

## 現在の共有W1

2026-12-17 に作業場所を G:/UE/5.8/ElvatonSaga の main に統一した。編集、ビルド、試験、コミット、通常起動をこの場所で行う。以前の Work/RingCheck は移行時点の保管用。別コピーから main の参照だけを進める運用は廃止した。連絡は [Claude_Codex_連絡.md](../../Work/Scratch/連絡/Claude_Codex_連絡.md) を使う。

坑道・山道・石垣を含む 10c7571 の地図（SHA256 3333ec9a9c5dbfdcdf638b76d76ea37334b9d886371c20b3cdf32b021129f9ad）に第1章の美術を再適用した。反映後のW1は a5bba3f2207ab5b34d81a188cee03b002d1abdc6a761301dbf1ceb4fc296963e。0f6a340 の案内表示を維持。比較撮影専用の追加砂利は含まない。移行前の本体の控えは Work/Scratch/Unify1217/backup に保管。

通常起動は G:\UE\5.8\ElvatonSaga\Tools\run_game.bat。生成時は -RenderOffscreen -EvsVegNoAssetPack を併用する。再生成前に W1 と塗装記録を退避し、新しく生成した地図に美術を再適用してゲーム画面で確かめる。過去の地図で最新のゲーム内容を上書きしない。

UEの通常起動で素材が灰色になる場合、M_EvsClover、M_IcelandicBoulder、M_FallenFirTree、M_BeechFern_Ground、M_DeadLeaves_Ground の Used with Instanced Static Meshes を確認する。材質を再作成するときもこの設定を維持する。

美術の撮影と検証では -dx12 -sm6 を併用する。プロジェクト設定を変更しない。別の描画あり旧検証先 Work/RingCheck/Work/Scratch/W1723 は既存の植生素材の扱いが共有版と異なるため、接地と再生成の試験専用。

## 以前の地図で検証した配置

RingCheck の地図は Content/Evs/Maps/L_EvsWorld_W1.umap。生成元 dd0bc35、計画 395b7865da589ff1、適用後の地図 SHA256 は b2f653e90e6608b91daa0c66412386c421d505425aef48e4d9e5721ad44f005b。湖面は /Game/Evs/Art/Ground/M_EvsLakeClear。全湖を持つ EVS_LakeSurface_LAKES で三角形の材質番号だけを第1章の水域で1にする。既存の番号0を維持し、元の当たりは無効のまま。第1章の湖面は Single Layer Water。水位、他の湖、干上がった川底は維持する。

破損した車輪は Morning_WheelBroken（DynamicMeshActor）。元の Morning_Wheel と同じ中心に置き、元の表示をエディターとゲームの双方で無効にする。両方とも当たりなし。車輪の材質は /Game/Evs/Art/Ground/ の M_EvsWornCrimson、M_EvsWornCedar、M_EvsWornIron。地図を移す際はこれら3点と M_EvsLakeClear を含める。車輪の反映前は Work/Scratch/Install-Wheel/original.umap、川岸の反映前は Work/Scratch/Install-Edge/original.umap。

今回の元地図は Work/Scratch/Install-dd0bc35/original.umap に退避。Git LFS の dd0bc35 の地図と同じ。復旧時も利用者の編集を失わないよう、編集停止と現行ファイルの退避を先に行う。現行ハッシュが変わった場合は旧版の地図をそのまま戻さない。

## 山肌

W1 の既存30区画と外周の未設定69区画は /Game/Evs/Art/Ground/M_EvsGroundRidge と T_EvsRidgeWorld_N を使う。地図と一緒に移す。直前の地図は Work/Scratch/Install-Ridge/original.umap。地形が同じ場合は下記の手順4と5の保存・照合の各起動に -EvsRidgeFinal を加える。元の M_EvsGround と同じ6層を使う。地形の高さ、範囲や元の地表グラフを変更した場合は、新しい検証コピーで元の地表から広域法線と材質を作り直す。固定の法線画像は地形の変更を自動追従しない。章全体の再生成を通した確認は未実施。

## レベルエディター側

1. 地図の作り直し前に保存済みの地図、関連資産、最新の塗装記録を専用コピーに揃える。初回の基準は Registration/W1PaintState.json。直前に適用した状態がある場合はそちらを chapter-state.json として使う。元の地図とコピーのハッシュを記録する。
2. 検証用の非表示UEで ground_trial.py を -EvsReloadCinema -EvsExportPaint で実行する。撮影、保存、再生成を同時に指定しない。地図の位置・塗装範囲を照合し、観測した変更を paint-export.json に新規出力する。同名ファイルは上書きしない。手で消した画素も全層を一緒に保持する。記録対象は章の305×434点、間隔2m。範囲外の手編集を復元する仕組みは未実装。
3. 生成後に戻すときは別の検証先で paint-export.json の内容を chapter-state.json として読み込ませる。元の地図へ直接書かない。README の再生成手順を使い、既存の重み、地形変更、配置除外との競合で止まった場合は差分を調べる。試験用 trial-strokes.json を利用者の記録として使わない。
4. 川岸の50m区画を復元する場合はこの手順と次の手順の両方に -EvsRiverEdge を追加する。新規生成した空の地図への復元では -EvsReapply -EvsFreshWorld -EvsGroundMerge -EvsUpdateSurface -EvsColony -EvsLeaf -EvsWood -EvsCascade -EvsRapids -EvsRiparian -EvsOutcrops -EvsPaintedBars -EvsCoarseSand -EvsGravelBands -EvsGradedGrit -EvsPockets -EvsCrags -EvsDebris を指定する。土砂の中心と半径は SLD-001643 と登録値を照合する。山崩れと上流の岩壁は地形から配置し、川底の粒は塗装の重みから配置する。
5. 地図再読込で -EvsReloadCinema -EvsInventory -EvsCheckArt -EvsDebris -EvsLakeSave -EvsRestoreWheel を使う。旧湖面の範囲設定後に4つの保存済み材質を読み、破損版を再構築する。別の起動で -EvsLakeSave を -EvsLakeVerify に替え、適用範囲と再読込を照合する。両方の起動で -EvsRestoreWheel を維持する。すでに破損版がある地図は確認だけ行う。新規地図からの一貫した再生成は未検証。既存の生成コマンドに自動接続する処理は未実装。表面生成の更新に伴うマテリアル名の変更にも注意する。

## 共有W1の林床の復元

林床の追加前の地図は Work/Scratch/Install-Forest/original.umap。手順4と5で -EvsForestFloor を追加する。林床は -EvsColony が作る Morning_MeadowAndShingle の樹木と地面の重みを利用する。林床用の2個のアクター Morning_ForestLitter と Morning_ForestBrush は当たりなし。名前と EvsForestGenerated タグを確認し、メッシュと各個体の位置・向き・大きさの記録が一致したときだけ置換する。従来の個体記録なしの配置は直接移動した個体がある場合に更新前に止まる。-EvsForestEdits を併用する検証経路では chapter-state.json の forest と対応する地図をセットで維持する。手が入った個体の保存・再配置は README.md を参照。手動で追加したい物は別アクターに置く。自動生成の検証コピーでは保存、再生成、再読込、手修正検出まで確認。章全体の作り直し経由は未検証。

## Claudeのゲーム側

章のシーケンスは /Game/Evs/Art/Ground/Sequences/LS_Evs01_MarketMorning と LS_Evs01_FerryDiscovery。市場の開始と渡し場の発見を別々に扱う。シーケンスが物語の進行を決めない。開始済み判定、入力とUIの退避、会話中の競合回避、通常終了とスキップ時に同じ復帰処理を通すこと、ロード時の重複防止はゲーム側への接続事項。自動再生と復帰は未統合。生成コマンド実行前に Claude_Codex_連絡.md で外観の退避と反映の時間を調整する。

## 手塗りの補助配置（検証中）

-EvsPaintDetails が有効な第1章の記録には、塗装の手修正のうち林地・川底を塗った点を brush_cells、配置禁止点を brush_exclude として保存する。地形更新時は配置禁止点を再計算する。標準ブラシの結果を読み取る処理は -EvsBrushPreview 付きの検証コピーで明示起動する。8×8点単位で補助配置を更新する。ゲーム側からの起動は不要。[操作と保存手順](README.md#標準ブラシに連動する補助配置検証用)。
