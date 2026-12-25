# 第1章の美術をレベルに戻す

## 通常のゲーム画面で確認する

本体の `Tools/run_chapter01_art.bat` を開き、タイトルで「はじめから」を選ぶ。引数なしでは一行で林縁へ移動する。川岸と川底にも仲間が同行する。PowerShellから川岸や川底を確認するときは、プロジェクトのルートで次を実行する。

```powershell
& .\Tools\run_chapter01_art.bat bank
& .\Tools\run_chapter01_art.bat riverbed
& .\Tools\run_chapter01_art.bat market
```

`market` は市場の通常の開始位置で遊ぶ。どの指定も本体に保存されているW1を通常の描画設定で開き、確認用のセーブや設定は `Work/Scratch/Chapter01ArtPreview` に置く。作業中の候補を見る場合は、本体に反映済みの内容を確認する。川辺では移動後に通常の操作で周囲を歩ける。

起動中はコンソールに起動待ちとログの場所を表示する。起動に失敗したときは終了コードを表示して一時停止する。UEの起動ログは `Work/Scratch/Chapter01ArtPreview/Preview.log` に出力する。

## 湖の比較撮影（2026年12月16日、検証コピー専用）

本体 で `python -B Tools/Chapter01Art/compare_river.py --water` を実行し、`Work/Screens/WaterStudy/Compare.html` を開く。左右を「さざ波　透明度高め」と「さざ波　透明度高め＋車輪の木目・濡れ」にすると車輪の差を見られる。山崩れと岸では後者を選べない。波の時刻は一致しない。

water_trial.py は専用 PaintLab の W1 で -unattended -RenderOffscreen -EvsWaterStudy を使う。-EvsWind 追加時は既存の法線テクスチャを重ね、最後の2枚だけ車輪の材質も変更する。出力先は検証側の Work/Screens/WaterStudy 内の Optics または Wind。既存フォルダーへの再出力は禁止。比較時は poses.json と report.txt も画像と一緒に扱う。共有地図には保存しない。

第1章の湖面5,896三角形の材質を試した。Water Body、浮力、車輪に反応する波は未実装。川底は干上がったままにする。水出力が未接続の時点でコンパイル警告が出たため定数作成を先にした。順序変更後のSalvageで警告の解消を確認。遠岸の境界と鉄輪の縦筋は要調整。

-EvsWind と -EvsSalvage を併用すると波の伸びを抑えた同一水面で車輪を3条件×3視点撮影する。Salvage フォルダーを配置後、本体 で python -B Tools/Chapter01Art/compare_river.py --wheel を実行して Work/Screens/WaterStudy/Wheel.html を開く。破損版は荷車の既存寸法を引き継ぎ、wheel_salvage.py で生成する分割した動的メッシュ。傾きは仮の固定角で浮力はない。比較時は元の車輪を一時的に隠す。

検証コピーに旧湖面がある場合の初回生成では、上の比較設定に -EvsSaveSalvage を追加し、材質4点と地図を保存する。同名材質の上書きは禁止。別起動で保存フラグを -EvsReloadSalvage に置き換え、表示・当たり・材質・三角形数と4方向の画像を確認する。現行の共有W1はこの破損版を反映済み。再生成した地図への復元は [Integration.md](Integration.md) に従う。

W1を作り直したときは、生成済みのW1と本フォルダー、Content/Evs/Art を使う。町の配置は既存の町生成処理で決まる。ダンジョン用のWFCは町へ転用していない。

## 共有W1の現状（2026-12-17）

本体の /Game/Evs/Maps/L_EvsWorld_W1 を開く。60d9264 の坑道入り生成地図に外観を適用済み。Landscape モードの Paint で編集レイヤー Layer と Circle Brush を選ぶ。EVS_Generated は地形生成側が管理する。ForestFloor は林床、Riverbed は川底、RiverMoisture は湿り、Meadow は草地、Trail は道、BankGrowth は岸の草。独立した重みなので他の層を残す必要がある。別アクターの石や大きな草木の更新は下記の塗装試験と引き継ぎの手順を使う。

塗装の保護、再生成、章演出への接続は [W1の反映と引き継ぎ](Integration.md) を参照。既存の章の外観がある地図で初回の全再適用を行わない。

## 既存の見た目との関係

- 城、障害物、植生は生成元の表示だけを止め、既存の当たりを使う。見た目は EVS/美術/第01章 以下の別アクターで持つ。町の家の壁、道、広場、橋、地形は元の形を保って材質を上書きする。
- reapply.py は保存済みの植生24タイルから最新の向きと位置を読み、樹木などをまとめて描画する。townlib.py は町の屋根と木枠、川辺の草むらを置く。layout.json は美術専用の配置表で、ゲームの正本には使わない。UEのcm座標、回転、倍率、メッシュ、材質の順で保存している。
- 対象は今回の町と下絵に限る。common.py は検証した下絵2版と町のハッシュを照合する。川の refillable の有無で形が同じことを確認した。配置や寸法が変わったときは座標、材質の泥の範囲、城、橋、障害物を再確認してから対応する。下絵変更への自動追従や、川に水が戻った後の表示切替は未実装。
- 生成物を作り直すと表示が戻る。手置きの装飾が残った場合も再適用する。同名で別のフォルダーにある物、既存の別の地形材質などで検査に失敗したら、保存せずログを確認する。

## 検証コピーでの手順

1. 本体 の Work/Scratch 直下に新しい空のフォルダーを用意する。最新の ElvatonSaga.uproject、Config、Content、Binaries、WorldData、GameData のコピーを入れる。リンクで本体を参照しない。
2. このフォルダーから common.py、townlib.py、reapply.py、finalcheck.py、layout.json をコピー先の .uproject と同じ場所に置く。Content/Evs/Art が揃っていることを確認する。
3. 全再生成も試すときだけ、W1のない専用コピーで -unattended -RenderOffscreen を指定し、/Engine/Maps/Entry から Evs.BuildWorldLevel W1 を実行する。-nullrhi は地形の合成ができず舟の接地や植生が欠ける。検証コピーの Binaries/Win64 はサブディレクトリのDLLとモジュール定義まで本体と揃える。終了ログを fresh_world.log として検証先に置き、本体 から python -B Tools/Chapter01Art/record_generation.py Work/Scratch/R/Work/Scratch/PaintLab を実行して入力の照合と地図の退避を行う。R は実際の検証先に合わせる。照合後に限り復元時に -EvsFreshWorld を加える。W1を新しい空の地図から作り直すので、手置きの編集を残す本番地図では行わない。
4. 検証コピーだけで、UE5.8 の UnrealEditor-Cmd.exe に次の引数を渡す。絶対パスの区切りは / を推奨する。作業フォルダーと TEMP・TMP は検証コピー、画面は非表示とする。

       "<検証コピー>/ElvatonSaga.uproject" /Game/Evs/Maps/L_EvsWorld_W1 -unattended -RenderOffscreen -nosound -nosplash -NoP4 -NoLiveCoding -ExecCmds="py <検証コピー>/reapply.py" -abslog="<検証コピー>/apply.log"

5. そのプロセスの終了後、reapply.py を finalcheck.py に、apply.log を verify.log に変えて再起動する。ツールは自分を実行している専用のエディターを終了する。利用中のエディターからの実行は禁止。
6. 終了コードだけで成功と判断しない。今回の results.txt に saved、wrong 0 matching True、actors 617、gables 13、banks verified 1 があり、階段が0.3m刻みで2.4mまで上ること、ログのPython例外や参照切れがないことを確認する。Work/Screens/Chapter01Recheck の画像を確認する。
7. 元レベルを開いたエディターがなく、複製時とハッシュが同じことを再確認する。元の地図を退避してから、検証済み地図だけを反映する。途中で元レベルが更新された場合は新しいコピーからやり直す。

## 再編集

CastleCargo.blend は坂つきの城、Gable.blend は民家用の屋根と木枠。Morning24.blend は以前のモデルの編集用で、古い城は採用しない。Blenderスクリプトは別途 Work/Scratch にコピーし、Blenderのバックグラウンド実行で使う。castle.py は城、gable.py は民家の部品、props.py は車輪・荷車・舟、extra.py は籠と縄を出力する。props.py を使うときは ferry_hull.py も同じ場所へコピーする。舟のFBXを再取り込みする場合は、製品側のアセット名 MorningFerry と Oak、Cedar、Pitch の材質スロットの順序を維持する。実行中のBlenderで開かない。

高精細化するときは、同じ配布元、同じ素材・バリエーションを取り直す。最初に別コピーで同じアセットへ再インポートし、テクスチャの色空間と法線設定、メッシュの原点、外寸、向き、材質スロット、当たりを照合する。保存画像自体を縮小してあるため解像度上限だけを上げても元に戻らない。比較画像と容量差を見て採否を決める。

## 川底の形状と影の比較

専用の検証コピー Work/Scratch/PaintLab でのみ使う。waterworn.py は Sediment に丸石3種のGLBを出力する。river_light.py の -EvsWaterworn は34cm未満の対象の約6割を位置に応じて丸石に換え、既存の岩の材質を割り当てる。再取り込み時は元のメッシュを上書きせず、生成側と読み込み側で版名をそろえて変える。地図は保存しない。

共有実行管理を通して非表示で撮影する。検証コピーでD3D12・SM6と仮想シャドウマップを準備し、-EvsRiverCompare で通常、Nanite、Naniteと仮想シャドウマップの3条件を撮る。compare_river.py に「表示名=撮影フォルダー名」を空白区切りで渡すと Work/Screens/RiverLight/Compare.html を更新する。風や描画履歴の差があるため、画素差から性能や解像度の効果は判定しない。

### 砂の起伏と細砂利の試験

waterworn.py が出力する SM_EvsGrit_0.glb は細砂利用の32三角形の形状。-EvsWaterworn と -EvsRiverCompare に -EvsRelief を追加すると、river_relief.py が試験地点の地面に合わせて24m×12mの砂を4cm間隔で作り、小石の高さを合わせる。-EvsGrit も指定すると幅4〜23mmの粒を低い場所に多めに置く。砂は衝突なしの一時的な ProceduralMeshComponent を使用し、Nanite の比較対象に含めない。地面と同じワールド座標を材質に渡す。高さと密度は試験値。現状は地形のブラシに追従しないため、章全体への一括配置には使わない。

### 第1章の検証コピーを比較する

ground_capture.py は Before の9地点の座標を Work/Screens/GroundLab/Before/views.json に記録する。以降は保存済みの座標で撮る。ground_trial.py の verify で -EvsCaptureVerified と -RenderOffscreen を併用すると、6層の編集値と対象区画を再読込してから撮影する。compare_river.py --chapter で画像と座標、観測記録を検査して比較画面を作る。重みの読戻し、画面での地表の変化、草と砂利の生成、接地は別々に確認する。

川底単独の試験で -EvsWorn を加えると丸石に岩と砂を混ぜた材質を使い、粒の高さを砂の三角形から補間する。試験用材質の標高と、章用の地表の湿りを混同しない。章用の地表は RiverMoisture と Riverbed の重みから湿りを決める。

検証コピーの refresh で -EvsGroundMerge と -RenderOffscreen を併用すると、ground_seat.py で舟の底を川底に5cm沈め、桟橋・杭・縄も同じ量だけ上下させる。岩と倒木のうち、外接箱の底が地形より2cmを超えて高い物だけを下げる。いずれも当たりのない指定装飾に限る。編集済みの重みを再適用してから保存する。更新直後の画像と、再起動しての表示確認は区別する。観測記録の loaded_landscape_instances はコンポーネントから取得できた値で、0でも画像上に砂利が見える場合がある。性能測定には使わない。

### 渡し場の除外と演出の確認

検証コピーで -EvsUpdateSurface を使うと登録情報の Boat と Dock の範囲と向きを参照して、地表の川底や湿りを消さずに砂利の出力だけを抑える。補間する格子点のため周囲にも余白が生じる。地形を再作成した場合は地形間隔と登録情報を確認し、材質も再構築する。-EvsGroundMerge と併用すると検証コピーの太陽・天空光と岸の植生も更新する。

-EvsColony は草地、道、川底の重みを使って市場口のシダ・クローバーと渡し場の小石を再配置する。手修正の反映には refresh が必要で、ブラシを動かしている間の即時更新は未対応。-EvsLeaf 併用時はクローバーの反射と透過色も調整する。カメラ付近の草丈は morning_shots.json の軌道を参照する。小粒の石も船体と桟橋の除外範囲を守る。

-EvsCaptureVerified と -EvsReloadCinema を指定すると保存済み地図を照合し、9地点の後で市場と渡し場の2シーケンスを評価する。-EvsColony の撮影でも同じ演出を評価する。各カットの先頭から8フレームごとと最終フレームのカメラ位置・回転・画角・絞り・焦点距離を SceneCapture2D に渡す。compare_cinema.py はカットの切替先、順序、枚数、画像の存在を確認して Work/Screens/GroundLab/Cinema.html を作る。本編の連続再生や復帰動作の試験は別途必要。

### 川砂利と板材の比較

- river_light.py の砂の起伏の撮影に -EvsWorn -EvsGravelBars を併用する。川筋の約24×12mの範囲に river_gravel.py で細長い堆積を作り、同じ起動で追加前後の8地点を撮る。-EvsRoundedBars を足すと追加する大粒のうち角石を約4割から約1割に減らす。いずれも検証用の一時配置。比較は python -B Tools/Chapter01Art/compare_river.py --bars 表示名=撮影フォルダー名 で Work/Screens/RiverLight/Bars.html に出す。
- wood_grain.py で板材と編み材の色と法線を作る。ground_trial.py の -EvsWood は舟、荷車、籠、ロープだけを対象にする。舟は原点を基準に板の低い位置を暗くし、粗さを下げる。泥の高さは仮。木材の共有元を変更しない。

### 生成後の地図で一括復元を試す

PaintLab 専用。検証コピーの地図と chapter-state.json を対で退避し、生成直後の地図（SHA256 の先頭 307bdbd1）を検証コピーに準備する。同じ場所に common.py、townlib.py、layout.json、reapply.py と ground_trial.py を置く。既存の非表示描画の起動に -EvsReapply -EvsGroundMerge -EvsUpdateSurface -EvsColony -EvsLeaf -EvsWood -EvsCaptureVerified を加える。美術の再配置、地形の重み、舟の接地、植生、板材を順に処理し、地図は最後に一度保存する。個別の材質やレイヤー情報は途中で保存されるので、失敗時は検証コピーの状態を確認する。異なる地図や既に第1章の美術がある地図には適用しない。共有地図への直接実行は禁止。

### 河畔の追加配置と編集保持

- -EvsColony -EvsRiparian で渡し場と川筋の試験区画に砂利を追加し、河畔林は草地・林床・岸の重みと街道・川底の除外条件で作る。毎回同じ登録と重みから作り直す。位置、種類、向き、縮尺の抽選はレイヤー判定から独立させる。配置規則を更新した版への初回移行では従来の配置と変わる。河畔林を残す更新では必ず両方の指定を使う。
- -EvsOutcrops は BAR-001644 の川沿いの装飾岩だけを対象に、底面と幅を検査しながら高さを変える。元の当たりや地図の線は変更しない。
- -EvsReloadCinema -EvsTestPaint で、未編集の章の塗装を読み戻し、川底・林床に円形の値を書き、記録を直列化して空のレイヤーから復元し、元に戻す。保存しない。標準ブラシの対話試験や地図の全再生成とは別の試験。

### 砂州と川岸の検証版
登録時の塗装の基準は Registration/W1PaintState.json（手編集0件）。加筆済みの chapter-state.json をこの基準で上書きしない。検証コピーで -EvsColony -EvsRiparian -EvsOutcrops -EvsPaintedBars -EvsCoarseSand を組み合わせ、川筋と渡し場の2区画で砂の高低差を16cm間隔で作り、砂利の高さも合わせる。CoarseSand を省くと8cm。衝突なし。砂州は通常の動的なメッシュで、Naniteの対象外。標準ブラシ直後の追従は未検証。-EvsCascade -EvsRapids は上流の急流用で、干上がった区間には水を足さない。

再読込で -EvsReloadCinema -EvsInventory -EvsCheckArt を指定し、verify.txt と results.txt、撮影結果、ログのエラーを個別に確認する。GroundLab の Fresh と FreshReload は専用コピーで全生成した前後の記録。共有マップの適用済み証明には使えない。

### 細砂利の比較と費用
再読込の撮影に -EvsRiparian -EvsPaintedBars -EvsCoarseSand -EvsGravelBands を加えると、確認済みの塗装から群落と砂州をメモリ上で再構成し、砂利の帯を撮る。さらに -EvsGradedGrit を加えると細粒を増やし、石の傾斜と扁平率を変える。舟・桟橋の除外、川底の消去、街道の重みを両案で尊重する。これらの撮影は地図を保存しない。既存の撮影先と重ならない専用コピーで実施する。
gravel_cost.py は登録時の未編集の重み、RiverLight/20261216-030230/record.txt、W1Merge/Assets.csv を使う。GroundLab/GravelCost.csv の合計は対象群落の石を全てLOD0で数えた推定値。Naniteの実描画数、地形草、GPU時間、保存容量を表さない。

### 岩壁と章の湖面の比較
細砂利の第2案に -EvsPockets を加えると、川の流れに沿って砂が見える面を残す。-EvsCrags は RIV-001641 の中継点付近の地形を照射して急斜面に衝突なしの岩を重ねる。-EvsRidge は撮影先を Ridge にする。Crags は最初の狭い探索範囲の撮影記録。現行の広い探索で比較する場合、旧版の撮影先を再利用しない。
再読込撮影では通常9枚の後、湖の一部だけに別の材質番号を与えた LakeSlide、LakeSurfaceWheel、LakeShingle も撮る。この比較はメモリ内だけで行う。地図へ残す場合は下記の保存工程を使う。元の Wheel は水底を向くため車輪の証拠に使わない。新しい水上の SurfaceWheel と LakeSurfaceWheel は登録済み車輪の高さを使う。Ridge 初回の LakeWheel は旧カメラ。保存後は指定範囲と材質番号1の三角形集合が一致することを照合する。

## 50m四方の川岸と川底

中心は北 -921m、東 -2997.633m、川筋の向きは -41.34度。river_edge.py は Riverbed、Trail、BankGrowth、ForestFloor、Meadow の重みを参照する。道路と塗装を消した範囲を避けて、流れに沿う砂利溜まりと林床を作る。既存の砂州の高さを加味し、落ち葉と細石は地面の法線に合わせる。追加の当たりは無効。Morning_RiverEdgeGravel と Morning_RiverEdgePlants は再生成対象。手置きの品は別アクターにする。

Landscape Paint の変更後は塗装の記録と再生成が必要。[復元手順](Integration.md)の -EvsRiverEdge で新しい塗装値を使う。この2アクターの即時更新は未実装。同名で EvsRiverEdgeGenerated タグがない場合は処理を止める。

検証用 PaintLab で edge_trial.py を -unattended -RenderOffscreen -EvsEdge で実行すると未反映の地図を元に比較できる。塗装記録の一致を確認し、-EvsEdgeSave で保存、別の起動で -EvsEdgeVerify に替えて照合する。出力先は毎回未使用のものを用意する。本体 で python -B Tools/Chapter01Art/compare_river.py --edge を実行すると Work/Screens/RiverEdge/Compare.html を作る。Trial、LowGrass、Mixed は撮影時の3案で、現行コードは Mixed に対応。

## 山肌の格子と遠景

章内の地表がある30区画と周辺の69区画を対象に、地形の高さを12m間隔で測って256×256の法線画像を作る。北・東の勾配を隣接する3列で平均する。高さ26mから36.5mの間で地表法線から広域法線へ移行する。岩盤の色は傾斜も参照する。高さと当たりは編集しない。地図外の標本は0m扱いで、縁付近の再利用時は範囲を再確認する。

専用の新しいPaintLabで -unattended -RenderOffscreen -EvsRidgeProbe を共通に使い、ridge_trial.py を実行する。元の地表と川岸・車輪の保存済み地図、章の塗装記録、GroundLab/Before/views.json と RiverEdge/Reopened/poses.json が必要。外周が未設定なら -EvsRidgeWrite で補完する。次の起動で -EvsRidgeRead -EvsRidgeStore を指定すると元の地表を複製して法線と山肌を保存する。この2資産の同名ファイルが既にある場合は停止する。さらに -EvsRidgeRead -EvsRidgeFinal で保存結果を照合する。各回とも空の出力先を使う。既存地図を再生成する場合は Integration.md を参照。

本体で python -B Tools/Chapter01Art/compare_river.py --ridge を実行し Work/Screens/Ridge/Compare.html を開く。Projection は構築中に一部の地表シェーダーが再コンパイルされたため、変更前には Coverage/Before の6枚を使う。影と照明を切った診断画像は比較対象外。

## 林床と葉の比較

W1の検証コピー PaintLab に forest_trial.py を置き、対応する Tools/Chapter01Art に forest_floor.py と forest_leaf.py を置く。地図、塗装の記録、Ground.dll は川岸の検証と同じものを使う。共有の実行管理を通した非表示のUE起動で -EvsForest -EvsRiparian を指定すると、実際の幹の周りに林床を置き、形状と色を順番に変えて9視点を撮影する。別起動で -EvsCrown を追加すると、樹木の簡略化を弱めた比較を撮る。通常の比較では保存しない。既存の出力先を上書きしないため、再試験には新しい検証用出力先を用意する。

Work/Screens/Forest の Leaves（初期比較）、Shade、Crown が揃ったら compare_forest.py を実行。9視点のカメラ座標と45枚の存在を確認し Compare.html に出力する。Crown は foliage.ForceLOD 0 も併用した検証。共有環境での性能や通常プレイの品質を示すものではない。検証用の形状と色は保存対象外。

検証コピーで -EvsForestSave を付けると既存の川岸・湖面・車輪を照合し林床を2回作成して保存する。別起動で -EvsForestVerify を付けると各個体の配置、当たり、地図の塗装値を確認する。さらに検証コピーのメモリー上で1個を10cm動かし、再配置が中止されることを確認して戻す。地図の保存と再読込、9視点の撮影を実施済み。この試験は個体記録を持たない従来の地図で実施した。個体記録付きの更新は下記の手順で別途検証する。

保存後の検証コピーで -EvsForestCost を指定すると毎フレーム撮影する。SM5では林床の表示有無とシダ・樹木の簡略化を3視点で比較。別起動で -sm6 -dx12 を併用した場合はメッシュの設定を変えず、林床と葉の色を5視点で比較する。各条件で最初の80フレームを除いた120フレームの撮影間隔を記録。2組の出力を Work/Screens/Forest に揃えて forest_cost.py を実行すると地図のハッシュ・視点・件数を照合し Cost.html を作る。GPU単体やゲーム中の速度を表す値ではない。

## 岩の列の比較

共有W1の林床を含む検証コピーに対し forest_trial.py に -EvsForest -EvsBankStones -dx12 -sm6 を指定する。Base は登録時の岩、Tilt は149個を傾けた案、Rubble はさらに950個を足した案。4視点の比較を Work/Screens/Forest/Bends に保存。撮影用の比較では地図を保存しない。

-EvsBankStones と別に -EvsOutcropGroup を -EvsForest -EvsForestSave と併用する試験では、大岩の突出を抑え、1個の階層型インスタンスコンポーネントにまとめる。検証用コピーのみ。-EvsForestVerify と -EvsOutcropGroup で再読込を試験する。元の岩の表示を止めた数と表示した個数の一致、当たりなし、外接箱の投影範囲を照合する。登録線への距離は長辺の中心線を64分割して測定し、標本間隔の半分と短辺の半幅を加えて保守的に評価する。

## 石垣・山道の地図での一括復元

共有W1をコピーしてから未変更の生成地図と入力ファイルのハッシュを照合する。美術入り地図の上に重ねない。Trail91 で用意した full.json は Integration.md の手順4に -EvsForestFloor -EvsOutcropGroup -EvsRestoreLandscapeArt を追加し、旧地形の M_EvsGroundRidge と T_EvsRidgeWorld_N を含めない検証コピーで使う。地面の復元、川岸と林床、露岩を一括で配置し、湖と車輪を復元してから新地形の広域法線と山肌を作る。一括処理は検証中。末尾の「保存済み」と地図ハッシュを確認する。UEプロセスの正常終了だけで判断しない。

この経路の再読込は手順5の -EvsLakeSave を -EvsLakeVerify に替え、-EvsRidgeFinal -EvsForestFloor -EvsRiverEdge -EvsOutcropGroup -EvsRestoreWheel を併用する。新たに作った地図・法線・材質は別起動で確認するまで共有地図に反映しない。

## 林床の個別編集を引き継ぐ（検証用）

UEの起動を伴わない試験は 本体 で python -B Tools/Chapter01Art/check_forest_edits.py を実行する。Work/Screens/Forest/Reopened/report.txt の幹と Registration/W1PaintState.json の塗装値を使う。高さと回転は試験用。地図には書き込まない。

検証コピーでの新規生成時に -EvsForestFloor -EvsForestEdits を指定する。保存後の chapter-state.json には塗装と同時に forest が入り、生成前の平面座標・形状と生成後の位置・向き・倍率の対応が残る。手編集後は地図と直前の記録を同じ検証先に揃えて -EvsReloadCinema -EvsExportPaint で paint-export.json を新規出力する。新しい地図への復元にはその出力を chapter-state.json として渡す。再読込時は -EvsForestFloor で地図と記録を照合する。従来の手編集を含まない記録では以前の照合方法を維持する。

自動配置した個体がなくなれば生成点を削除として保持し、新たに見つかった個体は手配置として残す。移動はこの両方で表す。自動生成時の高さや向きは更新される。手配置は地形が変わってもワールド座標を優先するため、浮き・埋まり・道への重なりは別途確認する。幹そのものを移した場合は生成点が変わり、過去の消去が新しい位置に追従する保証はない。対象は既存10形状の個体で、アクター丸ごとの削除、メッシュ差し替え、衝突設定変更の引き継ぎは対象外。現行W1の再生成試験で、作成した削除・移動の記録をUEで保存して再読込した。標準編集画面からの操作は別途確認する。

## 標準ブラシに連動する補助配置（検証用）

第1章の検証コピーを作るときに -EvsPaintDetails を付ける。小範囲の試験モードは対象外。生成時の chapter-state.json と Ground.dll を同じ Work/Scratch/PaintLab に置く。検証コピーだけに -EvsBrushPreview -dx12 -sm6 を付け、W1を開いた状態でUEのPythonから次を実行する。プロジェクトの描画設定は維持する。

```python
import sys, unreal
from pathlib import Path
lab = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
sys.path.insert(0, str(lab.parents[2] / 'Tools' / 'Chapter01Art'))
import brush_preview
brush_preview.start()
```

Landscape の Paint で Circle Brush を選び、ForestFloor または Riverbed を塗る。濃さに応じて林地には低木・苔むした倒木・石、川底には川石が追加される。RiverMoisture は川石の分布に使う。Trail と保護範囲は配置点から除く。PCGの樹木に由来する林床と上流の群落が有効な地図では、塗装に応じてこれらも一時表示を更新する。0.35秒間隔で同じ値を2回読んでから、変化のあった区画を更新する。個別に変更した生成済みの配置を検出したとき、地図の切替時、プレイ時は監視を停止する。

終了は brush_preview.stop()。プレビューで作った草木と石は終了時に消え、元から保存されていた配置が再表示される。塗装そのものは地図に残る。プレビューは編集履歴を作らず、確定した立体物の更新は塗装の退避・再適用で行う。変更後の Ground.cpp から作った Ground.dll が必要。検証先の PaintLab を作業フォルダーにして、本体の [prepare_ground.ps1](prepare_ground.ps1) を実行すると、そのコピー用の compile.json と link.json が出る。共有実行管理でこの順に実行する。

川底の角石と細砂利を焼き直す場合は、現在の `Ground.cpp` から補助DLLを作り直し、検証用エディターの起動時に `-EvsBrushPreview` と一緒に `-EvsBakeShingleGrass` を付ける。川底レイヤーを編集して「塗装と補助配置を保存」を選ぶと、小石の配置まで保存する。草や砂利を生成するペイント層を調べ、合成後の重みと保存済みの草データが両方空の場合だけ、未更新でも対象外にする。[再生成とブラシの確認結果](Integration.md#川底の角石と細砂利)。

登録済みの川岸区間では、同じ保存操作で筆跡が影響する区間の流木や小石も更新する。未編集の区間は既存の配置を使う。書き出した塗装を地図の再生成で読み込むと、保存時のBlueprintの値で区間を復元する。[川岸区間の登録と再適用](Integration.md#干上がった川岸の区間を追加する)。

`GT_TrailVerge` を含む地図では、`Meadow`（草地）を塗り替えても「塗装と補助配置を保存」で道端の下草を焼き直す。編集したい道端では、`Trail`（道）の塗装が弱まる場所に草地を重ねる。既に強く塗った道の中央や川底には下草が出ない。[道端の下草の設定](Integration.md#道端の下草)。

検証用の地図を保存し、-EvsReloadCinema -EvsExportPaint で塗装の記録を別名に出力する。直前の地図と記録は対で保管し、再適用は [W1の反映と引き継ぎ](Integration.md) を参照する。

専用コピーのUE内で標準ツールを呼び、林床37点と川底25点の加筆、消去、Undo・Redoに補助配置が追従することを確認した。川底の試験では塗装を記録してから補助配置を確定し、別起動で塗装6層と補助配置5区画107個を確認した。プレビューを終了するだけでは補助配置は地図に保存されない。利用者のマウスでの操作は未検証。

現行の上流では、Trailの標準ブラシで道を塗ると、補助配置を伴わない筆跡にも林床と群落の一時表示が追従する。上流の木立がある地図では、木立周辺を塗ったとき、木と根元の下草も一時表示を更新する。Undo・Redo・消しゴムと、プレビュー終了時の表示復帰を確認した。元の配置と塗装の保存ファイルはプレビュー中は維持される。[林床と群落の確認](../../Work/Scratch/LiveMeadow1218/result.json)・[木立を含む確認](../../Work/Scratch/GroveBrush1218/study.json)。

専用コピーでは `brush_preview.save()` でプレビューを終了し、塗装と立体物を地図に保存する。UEのPythonから、ブラシを離した後に実行する。保存前の地図と記録の組は、検証コピー内の `Work/Scratch/BrushSaves/W1-*` に残る。保存に失敗した場合は記録を差し替えず、退避先を確認する。この呼び出しでの保存とUEの別起動からの再読込を検証した。

足元の接写用材質を含むW1では、手塗りで変化した地表を、補助配置を隠したゲーム画面でも確認した。川底への加筆と消去、林床への加筆の17点を保存し、UEを開き直して塗装と2区画27個の補助配置を照合した。撮影はCPUのDX12・SM5。[塗装の前後と立体物の比較](../../Work/Screens/PaintClose1218/)。

検証用エディターの起動後に `brush_preview.install_menu()` を実行すると、「ツール」の「第1章の地表編集」からプレビューの開始・保存・終了を呼び出せる。上のPythonの例では、起動時の `brush_preview.start()` を `brush_preview.install_menu()` に替える。UEで登録処理の完了まで確認し、画面での選択は未確認。

UEを起動しない試験は python -B Tools/Chapter01Art/check_brush_details.py で実行する。旧W1の塗装と一部の障害物を使うため、新しい地図での配置数や操作時間は別途測る。

## 川底の細砂利を比較する

検証コピーで -EvsRiverEdge に -EvsGradedEdge を加える。再生成時も同じ指定が必要。川岸の50m四方にある自作の礫は地面の法線に沿って埋まる深さを変え、蛇行する中央の砂地を避けて細砂利を足す。追加分だけ別のインスタンス群にまとめ、表示終了を【仮】12.5mに指定した。9mからのフェードが実際に効くか、切り替えが目立たないかは撮影で確認する。保存時は岸の二つのアクターに EvsRiverGraded を付け、再読込時はこのタグから比較版を識別して追加分の数と表示終了距離を照合する。従来版と比較版の同じカメラでの描画と時間計測は未実施。

python -B Tools/Chapter01Art/test_graded_edge.py は旧W1の塗装を使って個数・再現性・中央の砂地・道路と消去・近距離用の区分を調べる。粒径は1m幅のモデルを基準に倍率を換算した参考値。三角形数は自作の原形に基づく。

保存済みの川岸を持つ検証コピーで、砂利だけを更新する場合は `edge_trial.py` の保存起動に `-EvsEdge -EvsEdgeSave -EvsGradedEdge -EvsEdgeGravelOnly` を指定する。既存の川岸の植生と地表の塗装を使い、川底の砂利のアクターを更新する。次の起動は `-EvsEdge -EvsEdgeVerify` で照合する。細砂利の有無は保存された砂利のアクターから読み取る。

検証コピーで地表全体を再生成する際に `-EvsFeatheredBanks` を加えると、山崩れ側の砂州に外周のぼかしを試せる。既存の砂州材質と同じ色・凹凸を使い、外周約1mで頂点の重みに応じて徐々に地形が見える。砂州の高さと三角形数は従来の設定を使う。通常視点での縁の見え方と、カメラ移動中のディザのちらつきを確かめてから採用する。

### 一度の起動で川岸の接地と粒径を比較する

従来版の川岸を保存した専用コピーで edge_trial.py に -unattended -RenderOffscreen -dx12 -sm6 -EvsEdge -EvsGradedEdge -EvsCompareEdge を指定する。保存指定と照合専用指定は併用禁止。照合対象の chapter-state.json と Ground.dll、Work/Screens/GroundLab/Before/views.json が必要。細砂利版の川岸を保存した地図では使用しない。

既存の植生を維持し、砂利だけを従来版（Original）、埋まり方を変更した版（Seated）、小粒を加えた版（Graded）の順に切り替える。Shingle、Drift、Bank、Sand の4視点。Sand は地形の当たりから13cm。Work/Screens/RiverEdge/GradedAB 配下に12枚のPNGと poses.json を新規作成する。report.txt の撮影終了、画像内容と実際の接地を確認する。比較用に二重に配置するのでメモリ使用量は本番の値として扱わない。2026-12-17 に坑道入りW1の検証コピーで12枚を出力し、表示切替を確認した。共有地図への比較版の保存は行わない。
