# W1の反映と引き継ぎ

## 現在の共有W1
2026-12-26、ラバン城・イシュの移動、アルデラ、ドルフの山、坑道の分を、`Evs.UpdateWorldLevel` で本体の地図へ差分だけ入れた（DEC-494）。前の地図 `1e8e5be2` と全アクターを比べ、美術と手置きの 770 個、第1章の範囲の生成物は同じだった（サイナス城下の自動の建物 7 棟は番号だけ BLD-002082〜002088 に変わった）。世界のデータだけが変わったときは、空から作り直さずにこの方法を使う。前の地図と塗装記録の控えは `Work/Backup/W1_20261226`。

2026-12-20 時点の現行の本体地図は `1e8e5be2`、塗装記録は `036ba193`（SHA256先頭8文字）。復元時は倒木の `-EvsRiverLogSeat` と川底の `-EvsBakeShingleGrass -EvsPaintedRiverFinish -EvsRiverAngularTone` を既存の手順に併用する。岸辺の追加469個とブナの遠景候補はこの地図に未適用。実行時は必ず本体の最新版を照合する。中流と下流の候補を用いた[配置の復元試験](../../Work/Scratch/RiverWrackRebuild1220/comparison.json)は地形の形状を維持した範囲での結果。

2026-12-17 に作業場所を G:/UE/5.8/ElvatonSaga の main に統一した。編集、ビルド、試験、コミット、通常起動をこの場所で行う。Unreal プロジェクトの正本はルートの `ElvatonSaga.uproject` のみ。以前の `Work/RingCheck` は移行記録に現れる旧作業場所。検証用に一時複製した場合は結果と必要な差分を本体側へ残し、複製プロジェクトとランチャーの旧登録を片付ける。連絡は [Claude_Codex_連絡.md](../../Work/Scratch/連絡/Claude_Codex_連絡.md) を使う。

2026-12-19 の本体W1は `faca8c5b`。林縁の川岸に木片と礫を加えた `407aa875` に、山崩れ側の砂州の乾湿を調整する専用材質を適用した。以下の各段階のハッシュは個別作業の検証記録。再生成するときは作業開始時の本体W1と塗装記録を先に確認する。[砂州の反映記録](../../Work/Scratch/SandbarMoisture1219/installed.json)・[木片と礫の反映記録](../../Work/Scratch/RiverDriftwood1218/installed.json)。

坑道・山道・石垣を含む 60d9264 の地図（SHA256 3333ec9a9c5dbfdcdf638b76d76ea37334b9d886371c20b3cdf32b021129f9ad）に第1章の美術を再適用した。最初の美術反映後は a5bba3f2。山崩れ寄りの砂州に浅い筋と堆積を加えた復元後の地図 a837b86d に、山崩れ側の砂州の乾湿を加えたW1（692bfa6a）に川岸と林床の植生の寸法差を加えたW1は e332a49e0c4f7041fab4db4ac57932fe82d4f07514db848a0262d01345bf195f。上流の岩棚66個を含む。W1の朝の太陽は方位64度、高さ29度。再生成で同じ角度を適用し、時刻・天候の明るさと色の処理を維持する。群落・川岸・林床は、同じ座標から根元を保った下草の高さと広がりを計算する。専用材質 M_EvsSandbarBanks を一緒に移す。舟側には従来の材質を使う。砂州の三角形数と当たりを維持し、砂利と植生は描画面の高さに追従する。再生成時は群落と川岸が同じ高さの計算を使う。3d0d1e3 の案内表示を維持。この時点では比較撮影用の細砂利を保存しなかった。移行前の本体の控えは Work/Scratch/Unify1217/backup に保管。

試用した MAE Beech Forest の元パックは `Saved/IntegrationArchive/2026-12-18/MAEBeechForest-source` に退避。現在の W1 用に移した素材は `Content/Evs/Art/Forest` にあり、通常の再生成は `-EvsVegNoAssetPack` を使う。

通常起動は G:\UE\5.8\ElvatonSaga\Tools\run_game.bat。生成時は -RenderOffscreen -EvsVegNoAssetPack を併用する。再生成前に W1 と塗装記録を退避し、新しく生成した地図に美術を再適用してゲーム画面で確かめる。過去の地図で最新のゲーム内容を上書きしない。

UEの通常起動で素材が灰色になる場合、M_EvsClover、M_IcelandicBoulder、M_FallenFirTree、M_BeechFern_Ground、M_DeadLeaves_Ground の Used with Instanced Static Meshes を確認する。材質を再作成するときもこの設定を維持する。

WindowsのDX12・SM6向けに、Naniteを有効にしたメッシュで使う材質は Nanite の利用設定も保存する。エディター内で表示できる場合も、CookしたPlayerのログで `missing usage flag Nanite` と `invalid ShaderMap` を確認する。2026-12-18の修正では、Playerが報告した既存材質18点を本体で更新し、前者の警告が18点から0点になった。検証用のCookでSM5を対象から外すと、後者のエラーも3件から0件になった。SM6専用の指定は検証コマンドにだけ適用した。[対象と退避](../../Work/Scratch/Chapter01WindowsMaterials1218/installed.json)・[試験条件](../../Work/Scratch/Chapter01WindowsMaterials1218/verification.md)。

川岸の50m区画は Morning_RiverExposure で露出補正を -0.30 EV にし、区画外へ11mかけてなじませる。範囲判定用の箱は距離照会専用で、すべての当たりチャンネルを無視し、重なり通知を無効にする。距離照会も無効にすると露出範囲に入ったことをゲームが判定できない。再生成時は -EvsRiverEdge で配置する。変更前の地図は Work/Scratch/RiverQuality1217/ExposureInstall/before.umap。通常SM5で市場から開始し、検証用に林縁へ移した後に約8mの歩行を撮影した。夕方・夜間と移動中に露出が切り替わる境界は未検証。

ブナを加える前の本体W1を通常SM5のゲームモードで非表示起動し、市場の開始画面と、林縁から川岸を経由して川底まで8.11m歩いた際の接地を再確認した。画像と記録は Work/Screens/Main1217/VisualWalk にある。

シダ2種 SM_BeechFern_04 と SM_BeechFern_15 の通常SM5用の簡略形状は Nanite の元三角形数に対する目標9%。SM5接写で葉先を保ち、18%版より頂点数を抑えるため。更新した既存アセットを保持し、ソースから作り直すときは同じ目標を適用して通常起動で確認する。

接写で手前を大きく覆っていた `SM_BeechFern_15` は Landscape Grass の株だった。地形材質を作り直す際は `ground_material.py` の設定に従い、`GT_Understory` での倍率を0.82〜1.38、`GT_Shore` では0.75〜1.30にする。密度と表示距離は従来どおりで、シダの簡略形状は9%を使う。構図の比較は、Landscape Grassが生成されてから行う。[原因を切り分けた画像](../../Work/Screens/LeafSilhouette1218/Warmed/)・[草丈と描画負荷の比較](../../Work/Scratch/LeafSilhouette1218/performance.json)。

樹木 SM_EuropeanHornbeam_Forest_04 と SM_EuropeanHornbeam_Forest_06 のSM5用の簡略形状は元三角形数に対する目標5%。葉を不透明の形状で表す既存素材で、低視点の枝のつながりが見えるようにする。9%目標のシダとは別の設定。作り直す場合は葉と枝の輪郭、当たりの設定、林内での描画負荷を確認する。

ブナの反映後の本体W1は ae2ce73170c15970c7b3a9bbda30ebe394427227855a7c2c6ea11bb5719d1128。川岸のイヌシデ12本を残し、奥37本を `SM_Beech_Tree_a` と `SM_Beech_Tree_c` に替えた。素材58点は `/Game/Evs/Art/Forest/Beech` にまとめ、165.78MiB。反映前の本体W1は Work/Scratch/RiverQuality1217/BeechPortableInstall/before.umap に保管した。[反映したファイルとハッシュ](../../Work/Screens/RiverBeech1217/InstalledManifest.json)。

この林縁を復元する場合は、手順4・5に `-EvsBeechBank` を加える。林縁・川岸・川底の確認地点から15m以内【仮】のイヌシデを保ち、奥をブナへ替える。幹の平面位置、根元の高さと樹高を揃え、林床とブラシの補助配置には両方の幹を使う。別起動の地図照合では同じ選別と移動後の素材パスを確かめる。反映後の本体を通常SM5で非表示起動し、主人公の視界と林縁から川底まで8.09mの歩行を確認した。[縮小記録](../../Work/Screens/RiverBeech1217/BeechMedium.jsonl)・[本体の走行記録](../../Work/Screens/RiverBeech1217/InstalledGame/events.jsonl)。

2026-12-18の本体W1は 64828f794b9f802e131e12038edee7cd25641d48c081bd591e0487421dd72775。上流の草地と林縁の群落2,276個を加え、通常のDX12・SM5でゲームを起動して読み直した。再適用・確認には `-EvsPcgMeadow` を加える。反映前の地図は Work/Scratch/UpperMeadow1218/before-install に退避した。[本体への反映記録](../../Work/Scratch/UpperMeadow1218/installed.json)。

前の本体W1 e8324a2c では、上流の岩列を保存し、通常ゲームで新しい岩539個を読み直した。再適用・確認には `-EvsBarrierVariety` を加える。岩列の反映前の地図は Work/Scratch/BarrierShape1218/before-install に退避した。[岩列の反映記録](../../Work/Scratch/BarrierShape1218/installed.json)。

前の本体W1 1455bbb1 ではPCGの樹木に沿う林床を76区画に追加した。再適用・確認には `-EvsPcgGroundcover` を加える。この林床の反映前の地図は Work/Scratch/PcgCover1218/before-install に退避した。[林床の反映記録](../../Work/Scratch/PcgCover1218/installed.json)。

直前の本体W1 ade1a9a0 では、川岸を含む地形1区画に接写用材質 M_EvsGroundRidgeClose を割り当てた。生成時と確認時には `-EvsRidgeFinal -EvsGroundCloseDetail` を加える。地図と材質を一緒に退避・再適用する。[接写用材質の反映記録](../../Work/Scratch/SoilDetail1218/installed.json)。

その直前の本体W1 17b07330ae8e2987e49021b24e764c9eb28d2772550924fd195c927b3c0817d6 では、川底の50m区画に細砂利14,173個を加え、山崩れ側の砂州の外周をぼかす M_EvsSandbarBanksFeathered を適用した。古い地図は反映記録の backup にある。再生成の手順4と手順5の両方に -EvsGradedEdge -EvsFeatheredBanks を追加する。手順5では細砂利と砂州の材質を照合する。地表6層の重み、植生の配置、砂州の大きさと当たりの設定は反映前後で一致した。通常視点の比較はCPU描画のSM5で取得し、物理GPUでの描画負荷と移動中の縁の見え方は未計測。[砂州材質の反映記録](../../Work/Scratch/RiverBed1218/installed-feathered.json)・[砂州の縁の比較](../../Work/Screens/RiverBed1218/FeatheredSoftware/GameHeight.png)。

現在の `-EvsFeatheredBanks` は山崩れ側の砂州に `M_EvsSandbarRecentWater` を割り当てる。流れの方向に沿う湿った筋の色と粗さを変え、砂州の縁で効果を薄める。既存の砂と泥の凹凸を使い、テクスチャやメッシュを追加しない。湿りの強さは材質の `SedimentWetness` で調整できる。渡し場側は本体で使っている `M_RiverStudy_be2f8dbad83c` を再利用する。再適用の読み戻しでは、2つの砂州がそれぞれの材質を参照していることを照合する。[本体の描画比較](../../Work/Screens/SandbarMoisture1219/Installed/)。

本体W1 `faca8c5b` を空のレベルから作り直した試験で、2つの砂州の材質と当たり、地表6層、川岸1,381個、城の石段、山肌・湖面と車輪、町の小物を照合した。メモリ負荷を抑えるために、地表・川岸、山肌・湖面、町と水面、細砂利をそれぞれ別のUE起動で復元し、各回の地図を保存して次へ渡した。細砂利の焼き直しには、現行の `Ground.cpp` から `BakeShingleGrass` を含む `Ground.dll` をビルドして使う。地表の自動生成値に差が出た林床8点と草地30点の範囲は比較記録に残した。[再生成と再読込の記録](../../Work/Scratch/W1SandbarRegen1219/completed.json)・[地表の差分](../../Work/Scratch/W1SandbarRegen1219/paint-differences.json)・[ゲーム画面](../../Work/Screens/W1SandbarRegen1219/)。

美術の撮影と検証では -dx12 -sm6 を併用する。プロジェクト設定を変更しない。別の描画あり旧検証先 Work/RingCheck/Work/Scratch/W1723 は既存の植生素材の扱いが共有版と異なるため、接地と再生成の試験専用。

## 以前の地図で検証した配置

RingCheck の地図は Content/Evs/Maps/L_EvsWorld_W1.umap。生成元 13ab674、計画 395b7865da589ff1、適用後の地図 SHA256 は b2f653e90e6608b91daa0c66412386c421d505425aef48e4d9e5721ad44f005b。湖面は /Game/Evs/Art/Ground/M_EvsLakeClear。全湖を持つ EVS_LakeSurface_LAKES で三角形の材質番号だけを第1章の水域で1にする。既存の番号0を維持し、元の当たりは無効のまま。第1章の湖面は Single Layer Water。水位、他の湖、干上がった川底は維持する。

破損した車輪は Morning_WheelBroken（DynamicMeshActor）。元の Morning_Wheel と同じ中心に置き、元の表示をエディターとゲームの双方で無効にする。両方とも当たりなし。車輪の材質は /Game/Evs/Art/Ground/ の M_EvsWornCrimson、M_EvsWornCedar、M_EvsWornIron。地図を移す際はこれら3点と M_EvsLakeClear を含める。車輪の反映前は Work/Scratch/Install-Wheel/original.umap、川岸の反映前は Work/Scratch/Install-Edge/original.umap。

今回の元地図は Work/Scratch/Install-dd0bc35/original.umap に退避。Git LFS の 13ab674 の地図と同じ。復旧時も利用者の編集を失わないよう、編集停止と現行ファイルの退避を先に行う。現行ハッシュが変わった場合は旧版の地図をそのまま戻さない。

## 山肌

上流の水面 RIV-001641 の周囲に岩棚用アクター Morning_FallLedges を置く。既存の Quixel の SM_IcelandicBoulder を使い、地形の高さと傾斜に合わせて向き・大きさ・間隔を変える。岩棚の当たりは無効。水面には既存の M_EvsRapids を使う。再生成時は手順4で -EvsCrags に加えて -EvsFallLedges を指定する。手置き用の岩は別のアクターに置く。直前の地図は Work/Scratch/RiverQuality1217/FallInstall/before.umap。岩棚を含む地図の保存・再読込と、現行W1を基準にした章全体の再生成を確認済み。

W1 の既存30区画と外周の未設定69区画は /Game/Evs/Art/Ground/M_EvsGroundRidge と T_EvsRidgeWorld_N を使う。地図と一緒に移す。直前の地図は Work/Scratch/Install-Ridge/original.umap。地形が同じ場合は下記の手順4と5の保存・照合の各起動に -EvsRidgeFinal を加える。元の M_EvsGround と同じ6層を使う。地形の高さ、範囲や元の地表グラフを変更した場合は、新しい検証コピーで元の地表から広域法線と材質を作り直す。固定の法線画像は地形の変更を自動追従しない。現行W1を基準にした章全体の再生成で99区画を確認済み。

## レベルエディター側

本体の地図 e332a49e を基準に、検証用のコピーで W1 を空のレベルから生成し、川岸・林床・山肌・湖と車輪を復元した。地表6層の塗装は 305×434 点で書き出し前と再読込後が一致した。結果を [再生成後の画像と照合記録](../../Work/Screens/RiverRegeneration1217/) に置いた。

この確認では手順4に -EvsFallLedges -EvsForestFloor -EvsForestEdits -EvsOutcropGroup -EvsPaintDetails -EvsRestoreLandscapeArt を加えた。地形に合わせて山肌を作り直すときは、検証コピーの古い M_EvsGroundRidge と T_EvsRidgeWorld_N を退避する。これは湖と車輪も同じ起動で復元する経路なので、再読込時は手順5の -EvsLakeSave を省き、-EvsLakeVerify -EvsRidgeFinal -EvsRiverEdge -EvsForestFloor -EvsOutcropGroup を使う。

別の復元試験で、地表APIから川底と林床を円形に加筆・消去した57点を生成直後の地図に戻した。補助配置45個と林床の削除・移動の試験記録も、保存した地図を開き直して照合した。

2026-12-18の本体W1（17b07330）からの試験では、標準Circle BrushをUE内の自動操作で呼び出し、68点の筆跡を記録した。新しいW1に再適用して別起動で、地表6層の手塗り、補助配置98個、細砂利13,080個、砂州の外周材質を照合した。利用者のマウスでの対話操作は未確認。試験用の筆跡を本体の塗装記録に使わない。[復元結果](../../Work/Scratch/RiverBed1218/Regen1218/restoration.json)。

本体W1（1455bbb1）相当の検証コピーで、標準Circle Brushの筆跡13点を含む地図から手編集の記録を書き出し、空のレベルから `Evs.BuildWorldLevel W1` で生成した検証地図に適用した。別起動で地表6層の各132,370点、PCGの樹木413本・その樹木に沿う林床1,305個、従来の林床11,421個、補助配置21個、接写材質と湖・車輪を確認した。塗装記録がPCG林床の有効状態を保持し、再適用時にも読み継がれる経路を使った。ゲーム起動では筆跡の範囲外75区画の林床を配置ハッシュで照合し、歩行を確認した。[復元結果](../../Work/Scratch/PcgRegen1218/restoration.json)・[ゲーム画像](../../Work/Screens/PcgRegen1218/)・[実GPUでの比較](../../Work/Scratch/PcgRegen1218/gpu-comparison.json)。

本体W1（64828f79）からの復元試験でも、手塗りを書き出して空のW1から作り直した。以降の手順に `-EvsPcgMeadow` と `-EvsBarrierVariety` を加え、別起動で地表6層、筆跡13点、補助配置23個、上流の群落2,206個、岩列539個を確認した。保存用の筆跡と再生成した地図は検証専用コピーに置いた。[復元結果](../../Work/Scratch/LiveMeadow1218/restoration.json)。

1. 地図の作り直し前に保存済みの地図、関連資産、最新の塗装記録を専用コピーに揃える。初回の基準は Registration/W1PaintState.json。直前に適用した状態がある場合はそちらを chapter-state.json として使う。元の地図とコピーのハッシュを記録する。
2. 検証用の非表示UEで ground_trial.py を -EvsReloadCinema -EvsExportPaint で実行する。撮影、保存、再生成を同時に指定しない。地図の位置・塗装範囲を照合し、観測した変更を paint-export.json に新規出力する。同名ファイルは上書きしない。手で消した画素も全層を一緒に保持する。記録対象は章の305×434点、間隔2m。範囲外の手編集を復元する仕組みは未実装。

   塗装した重みは地表、川底の砂利、ブラシに連動する補助配置に使う。既存の群落・川岸・林床の自動配置は、手塗りを重ねる前の生成用の重みから復元する。これにより地表の筆跡を戻したときも、保存前に見えていた草木が再生成だけで間引かれない。既存の林床を個別に削除・移動した場合は、林床の手編集記録を使う。
3. 生成後に戻すときは別の検証先で paint-export.json の内容を chapter-state.json として読み込ませる。元の地図へ直接書かない。保存時と同じ配置除外範囲では筆跡を戻し、草木や小物は除外したままにする。筆跡が新しく道路・建物などの除外範囲に入った場合は停止して差分を調べる。保存した除外範囲が入っていない旧記録は、従来の競合判定を使う。試験用 trial-strokes.json を利用者の記録として使わない。
4. 川岸の50m区画を復元する場合はこの手順と次の手順の両方に -EvsRiverEdge を追加する。新規生成した空の地図への復元では -EvsReapply -EvsFreshWorld -EvsGroundMerge -EvsUpdateSurface -EvsColony -EvsLeaf -EvsWood -EvsCascade -EvsRapids -EvsRiparian -EvsOutcrops -EvsPaintedBars -EvsCoarseSand -EvsGravelBands -EvsGradedGrit -EvsPockets -EvsCrags -EvsDebris を指定する。土砂の中心と半径は SLD-001643 と登録値を照合する。山崩れと上流の岩壁は地形から配置し、川底の粒は塗装の重みから配置する。

   検証コピーに本体の木材8点が揃っている場合は、`-EvsWood` と一緒に `-EvsReuseWood` を使える。舟、荷車、魚籠、ロープの割り当てを行いながら、保存済みの色・法線・粗さを持つ材質を読み込む。木材そのものを作り直す場合は `-EvsWood` を使う。

5. 地図再読込で -EvsReloadCinema -EvsInventory -EvsCheckArt -EvsDebris -EvsLakeSave -EvsRestoreWheel を使う。旧湖面の範囲設定後に4つの保存済み材質を読み、破損版を再構築する。別の起動で -EvsLakeSave を -EvsLakeVerify に替え、適用範囲と再読込を照合する。両方の起動で -EvsRestoreWheel を維持する。すでに破損版がある地図は確認だけ行う。新規地図から湖面と車輪を復元し、別起動で再読込を確認済み。既存の生成コマンドに自動接続する処理は未実装。表面生成の更新に伴うマテリアル名の変更にも注意する。

### 上流の岩列

`ground_trial.py` を使う手順4の再適用と手順5の再読込に `-EvsBarrierVariety` を加えると、登録した `BAR-001644` の線に沿って岩列の見た目を復元する。川岸の50m区画の岩149個は既存の配置を使う。区画外は既存の Quixel の岩2種から、根元を地形に合わせて低い岩・大岩・隙間を埋める中型の岩を置く。岩の外接箱の水平距離を、登録線から0.8m以内に収める。

`Morning_BarrierOutcrops` に追加した岩には当たりを付けない。通行を止める既存の生成アクターと線分を使う。再適用や塗装の書き出し時に岩列の生成結果に手編集を検出すると停止する。岩列に手で追加する小物は、個別のアクターとして置く。

### 上流の草地と林縁

手順4・5に `-EvsPcgMeadow` を加えると、上流の岩列手前に、地表の草地・森林・川岸の塗装を使った群落を作る。対象は中心 X −858m・Y −3097m から半径25m。外縁5mで密度を落とし、道路、川底、建物の除外範囲には配置しない。木の根元に寄せる `-EvsPcgGroundcover` の林床も併用できる。別の場所に展開するには、配置処理に中心座標と半径を渡す。

岩列の奥に置いた `Morning_UpperGrove` は、既存のブナ2種と根元の低木・シダ・落ち葉をまとめた装飾アクター。再適用と再読込に `-EvsUpperGrove` を加える。道路と川底の塗装、既存の当たり、岩列、近くの樹木を避け、木立自体には当たりを付けない。既存のアクターか塗装記録に上流の木立がある場合は更新時に引き継ぐ。検証用の標準ブラシでは筆跡が木立の周囲にあると一時表示を更新し、`brush_preview.save()` で配置を確定する。生成済みの木立を直接移動していた場合は上書きを避けて停止する。[木立を含むブラシ試験](../../Work/Scratch/GroveBrush1218/study.json)・[表示と負荷の比較](../../Work/Screens/UpperGrove1218/)。

本体W1 cc31f6e0 を基準に、道を塗った試験筆跡37点を書き出し、空のW1から再適用した。地表6層とブラシ確定後の木立の種類・個数を別起動で照合した。試験筆跡と復元した地図は検証コピーに保管した。[書き出し・再生成の照合](../../Work/Scratch/GroveBrush1218/restoration.json)。

本体W1 `b24a1d67` では、同じ木の根元から最大4.65mに落ち葉と下草の群落1,309個を加えた。既存の木15本の位置・向き・大きさ、地表6層と既存の当たりは照合済み。再適用は従来の `-EvsUpperGrove` を使う。新しい林床も、道・川底・岩列・傾斜の条件に従い、塗り直した場所の周囲は標準ブラシのプレビューから更新する。[同一視点の前後](../../Work/Screens/GroveFloor1218/)・[本体の反映記録](../../Work/Scratch/GroveFloor1218/installed.json)。

本体W1 `3eecd081` の上流の木立には、シダとクローバーの専用材質2点を割り当てた。`/Game/Evs/Art/Ground/Grove/` の両材質を同時に引き継ぐ。`-EvsUpperGrove` の再適用とブラシ塗装の確定時に同じ材質を使う。塗装中の一時プレビューはメッシュ既定の材質を使う。既存の配置1,217個と当たりを照合し、地上28cmの林と川底・川岸をゲームモードで撮影した。天空光2.5を1.6に下げる案は、川岸の暗部をつぶし、葉の明るい部分が残ったため採用しなかった。[変更前](../../Work/Screens/ForestLightUnpaused1218/Grove-1.00.png)・[本体での変更後](../../Work/Screens/GroveLeafInstalled1218/Grove-1.00.png)・[反映記録](../../Work/Scratch/GroveLeaf1218/installed.json)。

空のW1からの検証では、木立の道と川底の消去を合わせた筆跡74点を復元した。上流の木と林床1,384個の位置・回転・倍率を再読込で照合。続けて道を加え、標準ブラシの一時表示、取り消し、やり直しと、保存後のゲーム内の見え方を確認した。[再生成の照合](../../Work/Scratch/GroveRestore1218/restoration.json)・[木立と道の比較](../../Work/Screens/GroveRestore1218/)。

本体W1 `3eecd081` からの再試験でも、地表6層と試験筆跡74点、専用葉材質、再通水面、朝露を含む開始シーケンスを再読込で照合した。標準のサークルブラシで道を追加し、35点の塗装変化と木立の再配置を確認。取り消しでは元に戻り、やり直して保存した木立にも専用葉材質が割り当たった。[再生成の記録](../../Work/Scratch/GroveLeafRegen1218/restoration.json)・[塗装と保存の記録](../../Work/Scratch/GroveLeafRegen1218/grove-brush.json)。

塗装後に保存した検証コピーをゲームモードで再読込し、木立の個数・葉の材質と実際に歩けることを照合した。試験で追加した道は検証コピーに保存した。[ゲーム内の画面と実測](../../Work/Screens/GroveLeafRegen1218/Painted/)。

「補助配置のプレビューを開始」で安定した塗装を読み、対象区画の群落を一時表示する。終了時は保存済みの群落を表示し、筆跡は地表に残す。「塗装と補助配置を保存」で対象の群落を作り直し、再生成用の塗装記録に `pcg_meadow` を記録する。既存の群落を個別に編集した場合は更新を止める。手置きの草木や落ち葉を残す場合は、別のアクターに置く。

### サイナス城の敷石

本体W1 `d3ab03cc` に `Morning_CastleApproach` を追加した。城の登録済みの階段接続点から街道側の約15mに、地形の高さに合わせて敷石213枚を配置した。材質は既存の街路の石材を使い、装飾メッシュに当たりは付けない。再適用と再読込は検証コピーの `ground_trial.py` に `-EvsCastleApproach` を付ける。城本体の配置を適用した後で敷石を作る。地表6層と既存配置は比較で一致し、DX12・SM5のゲーム起動で石段8段の高さと上り動作を確認した。[修正前](../../Work/Screens/CastleApproach1218/Before/)・[本体の修正後](../../Work/Screens/CastleApproach1218/Installed/)・[本体反映と退避](../../Work/Scratch/CastleApproach1218/installed.json)。

空のW1からの再生成でも、敷石213枚と道・川底の試験筆跡74点を復元した。別起動で敷石の位置と当たりなし、地表6層、上流の木立と林床、湖の4カットを照合した。[再生成の照合](../../Work/Scratch/CastleApproach1218/restoration.json)。

### サイナス城の石材

城の石段と壁は、既存のQuixelの石材アトラス `T_StoneWall_A`、`T_StoneWall_N` から、スキャンされた石面だけを参照する。石面の向きに合わせて貼り、地衣類の反復が段に沿ってそろいすぎないよう投影位置を緩やかにずらす。アトラス内の、元のメッシュがサンプリングしない余白を含めて貼ると、角張った模様が出る。城の材質3点 `M_Chapter_Lime`、`M_Chapter_Sand`、`M_Chapter_Ash` は以前と同じパスを使う。地図の再生成ではこの3点を引き継ぐ。旧版の材質から作り直す際は、検証コピーで `castle_stone_materials.update(unreal, name)` に `Lime`、`Sand`、`Ash` を渡す。

最新W1の検証コピーで、石段の接写、正面、側面を同じ構図で比較し、8段の当たりの高さを前後で照合した。地図・城のメッシュと材質の割り当てを維持して反映した。[石段の修正前](../../Work/Screens/CastleStoneFinal1218/Steps-Base.png)・[修正後](../../Work/Screens/CastleStoneFinal1218/Steps-Fixed.png)・[反映記録](../../Work/Scratch/CastleStoneFinal1218/installed.json)。

## 共有W1の林床の復元

林縁の座標（X -919.448m、Y -2981.740m）のイヌシデ1本は、元の向きに235度を足す。根元と寸法を保ったまま、通常カメラで枝葉が主人公を覆う角度を減らす。再配置は -EvsColony に含む。対象は資産名と座標で選ぶ。塗装や地図の更新で木がその位置に生成されない場合は、別の木へ適用しない。直前の地図は Work/Scratch/RiverQuality1217/CanopyCrownInstall/before.umap。

林床の追加前の地図は Work/Scratch/Install-Forest/original.umap。手順4と5で -EvsForestFloor を追加する。林床は -EvsColony が作る Morning_MeadowAndShingle の樹木と地面の重みを利用する。林床用の2個のアクター Morning_ForestLitter と Morning_ForestBrush は当たりなし。名前と EvsForestGenerated タグを確認し、メッシュと各個体の位置・向き・大きさの記録が一致したときだけ置換する。従来の個体記録なしの配置は直接移動した個体がある場合に更新前に止まる。-EvsForestEdits を併用する検証経路では chapter-state.json の forest と対応する地図をセットで維持する。手が入った個体の保存・再配置は README.md を参照。手動で追加したい物は別アクターに置く。自動生成の検証コピーでは保存、再生成、再読込、手修正検出まで確認。現行W1を基準にした章全体の再生成で林床11,421個を再読込。

### 落ち葉と折れ枝の細部

50m四方の林縁の細部を検証コピーで試す場合は、手順4の配置と手順5の照合に `-EvsForestLitterDetail` を加える。木の根元と地面の塗装から、林床と川岸に落ち葉・折れ枝を置く。川岸の重みが強い川底との境目にも低い落ち葉の溜まりを作る。道と川底の中心部を避け、地面の法線に合わせて置く。既存の落ち葉2種と朽ち木1種を共用し、1アクターにインスタンスをまとめる。補助配置には当たりがなく、18〜24.5mで表示を切り替える。

`Morning_ForestLitterDetail` の配置と衝突・表示の設定を保存時の状態と照合する。直接編集した場合は塗装の書き出しや更新前に止まる。手置きは別アクターに置く。Circle Brushで地面を塗り直した後、この細部の配置は章の再適用時に更新する。

この配置試験では、接写用材質を適用する前の本体W1 17b07330を基準にした。検証コピーで配置501個を保存し、通常ゲームで配置の内容を読み直した。同じ近接構図のCPU描画を比べたところ、手前の土の画素は変わらなかった。配置点を投影すると画面に入る近距離の個体は上半分に限られた。[比較画像と撮影位置](../../Work/Screens/ForestBed1218/RaisedFinal/)。

### 足元の地表材質

既存の砂利テクスチャの色と法線を、川を中心とする約50m四方の地表に重ねる。川岸・川底・林床の塗装の重みによって強さを決め、道の重みで弱める。外周4.5mと、カメラから約4.4〜10mの範囲で細部をなじませる。塗装の重みを材質から直接読む。

`-EvsGroundCloseDetail` は、再生成で山肌の材質を割り当てた後に有効になる。元の材質から接写用の材質を作る処理は `ground_close_detail.py` にある。すでに割り当てた材質は再利用し、該当区画に別の担当の材質がある場合は止まる。元の地表材質を作り直すときは、専用コピーで接写用材質も作り直して比較する。[前後比較と低めの視点](../../Work/Screens/SoilDetail1218/)。

## 市場の共通屋台

店がゲーム起動時に読む `/Game/Evs/Meshes/SM_EvsStall` に木材と天幕を割り当てた。ゲーム側が灰色にする材質枠0は空にし、実際の面を枠1〜4に置く。外形・接客アクターの位置・当たりは既存のものを使うので、W1の再生成では屋台の別配置は不要。共通屋台を使う店には同じ外観が適用される。

保管するのは屋台メッシュと `/Game/Evs/Art/Ground/M_EvsStallCanvas`。仮屋台から作り直す場合はエディターのPythonで `Tools/make_stall.py` を `-EvsStallFinish` 付きで実行する。登録時から形状や材質枠が変わった屋台は先に確認する。既存の仕上げ済みメッシュは再利用する。[前後の比較画像](../../Work/Screens/MarketStall1218/)。

## 市場と街路の地表

サイナス城下の広場と街路6本は、共有の `/Game/Evs/Art/Morning/M_Paving` を使う。Quixelのアトラスから石の表面だけを使い、目地と石を部分的に覆う踏み土を世界座標で重ねる。道のメッシュの継ぎ目で座標が切り替わらない。石の格子の間隔は58×38cmで、並びと目地の幅に小さな差を付ける。W1に美術を再適用するときは従来と同じ材質名を参照する。元の材質から作り直すときは、検証用に複製したプロジェクトでエディターのPythonから `market_paving.py` を `-EvsMarketPavingRebuild` 付きで実行する。[初期の材質比較](../../Work/Screens/MarketPaving1218/)・[石目と踏み土の修正前後](../../Work/Screens/MarketPavingWeathered1218/)。

道端は `/Game/Evs/Art/Morning/T_EvsMarketPavingEdge` で下のLandscapeへなじませる。検証用コピーで `ground_trial.py` の再適用と再読込の両方に `-EvsMarketPavingEdge` を加えると、広場と街路の材質を戻した後に7箇所の三角形から10cm刻みのマスクを作り、別起動で座標・材質の接続・マスクの照合値を確認する。重なる部分はひと続きにし、外周から約85cmで切り替える。地図の範囲が変わった場合は既存の材質内のマスク座標も更新する。道端だけを作り直すときは、広場と街路の材質を戻した検証用W1で `market_paving_edge.py` を同じ引数付きで実行する。道のメッシュと当たりを維持する。近接視点では広場内の継ぎ目が一部残る。[道端の比較](../../Work/Screens/MarketEdge1218/)。

本体W1（64828f79）を基準に空のレベルから再生成したW1（9516695c）へ、道端と試験の筆跡13点を復元した。元画像が本体反映時のマスクと一致し、通常DX12・SM5で広場・街路7箇所と共通屋台94台を照合した。作り直した地図は検証用コピーに保管した。[再生成の記録](../../Work/Scratch/MarketRegen1218/restoration.json)・[ゲームでの照合](../../Work/Screens/MarketRegen1218/result.json)。

### 市場口から家並みまでの草地

市場口の舗装の外は、`market_verge.py` で既存のLandscape Paintの草地層 `Meadow` を強める。既存の道、建物、調査点の除外と、川底・林床の重みを見て範囲を決める。第1章の地表の再生成では `ground_chapter.py` がこの処理を使う。市場口の補助配置は `pcg_groundcover.chapter_patches()` を上流と共用し、`-EvsPcgMeadow`、または保存した塗装記録の `pcg_meadow` を使って再生成する。草、シダ、落ち葉、小石は既存の素材をインスタンスで配置する。標準ブラシのプレビューも同じ配置範囲と除外を使う。

本体W1 `b8ea902e` に3区画を反映した。塗装の更新は草地139点、補助配置1,631個。市場の舗装と通路の当たりは既存のものを使い、追加の配置には当たりがない。上流の配置の照合値は同じだった。[変更前](../../Work/Screens/MarketVerge1218/Before/Verge.png)・[変更後](../../Work/Screens/MarketVergePcg1218/After/Verge.png)・[地上26cm](../../Work/Screens/MarketVergePcg1218/After/Low.png)・[本体への反映](../../Work/Scratch/MarketVergePcg1218/installed.json)。

検証コピーの市場口を標準のサークルブラシで道として塗り、塗った範囲から補助配置が外れることを確認した。取り消しとやり直しの両方で表示が追従し、上流の配置は維持した。[ブラシの確認結果](../../Work/Scratch/MarketVergeBrush1218/brush.json)。

本体W1 `b8ea902e` に対応する塗装記録を読み、検証コピーで市場口の試験筆跡21点を保存した。生成直後のW1に美術を適用し、別起動で地表6層の各132,370点と筆跡、市場口3区画と上流1区画の補助配置の位置・向き・大きさを照合した。再生成した地図は `8173b4b0`。塗装記録の林床欄は、地図の林床と識別情報が一致する組を使う。古い形式の地図を扱う場合は、現在の林床が自動配置の照合値を保っていることを確認してから、その地図に対応する記録を使う。[今回の再生成元の塗装記録](../../Work/Scratch/MarketVergeRoundTrip1218/source-state.json)・[復元結果](../../Work/Scratch/MarketVergeRoundTrip1218/completed.json)・[再生成後のゲーム画面](../../Work/Screens/MarketVergeRoundTrip1218/After/)。

## 渡し舟と桟橋の足元の泥

本体W1 `07c2b5a9` に `Morning_FerryMud` を追加した。渡し舟の船底と桟橋の杭6本の位置を読み、地形の高さに沿って湿った泥を配置する。外周は透明度を下げて周囲の砂利になじませる。`M_EvsFerryMud` は既存のQuixelの泥の色と法線テクスチャを共用する。追加した面は2,298三角形で当たりはない。

再適用と読み戻しには、舟・杭の配置を復元した検証コピーで `ground_trial.py` に `-EvsFerryMud` を付ける。泥は船底と杭の位置から作る章固有の装飾。Landscape Paintの6層は元のまま使う。地図を作り直した場合は舟と杭を復元してから泥を作る。通常DX12・SM5と撮影用DX12・SM6でそれぞれ3視点を撮影した。[前後の画像](../../Work/Screens/FerryMudV21218/Compare/)・[本体での確認結果](../../Work/Scratch/FerryMudV21218/installed.json)・[撮影用SM6の画像](../../Work/Screens/FerryMudV21218/SM6/)。

本体W1 `07c2b5a9` と生成入力52点を基準に、空のW1から地表6層、試験筆跡74点、泥2,298三角形を復元した。保存後の別起動で泥の頂点116か所と地形の高さを照合し、当たりなしと本体と同じ材質を確認した。再生成したW1 `6d786a79` を通常DX12・SM5のゲームで開き、渡し場の3視点を撮影した。物語イベントで水が戻った際の見え方は未確認。[再生成と再読込](../../Work/Scratch/FerryMudRegen1218/restoration.json)・[再生成した地図の描画](../../Work/Screens/FerryMudRegen1218/Rebuilt/)。

## 川の対岸の木立

本体W1 `675cc9f1` に、手前の岩列と樹冠の奥に見えるブナ22本、低木44個、シダ22個を配置した。既存のブナ2種と林床素材を共用する。地表の塗装、道・川床・設置物の除外、岩列からの距離、地形の傾きから植える場所を選ぶ。木立は `Morning_FarBankGrove` のインスタンスにまとめ、当たりを付けない。

再適用と再読込に `-EvsFarBankGrove` を使う。標準ブラシの保存時には地域を塗装記録の `far_bank_grove` に記録する。木立のアクターに手編集がある場合は置き換えを停止する。検証コピーで道を21点塗ると、その範囲の木が一時表示から退き、取り消しとやり直しに連動した。上流の木立は同じ配置だった。この試験の筆跡は保存していない。本体W1 c256ec7fの塗装から空のW1を復元した地図17a4218aで、対岸のブナ22本と下草66個を読み戻し、川岸のゲーム画面を3視点で確認した。この検証地図で標準ブラシを使って対岸に道を21点塗り、「塗装と補助配置を保存」で確定した。空の地図から再生成した12736e97を別起動で開き、21点を含む地表6層の全値と対岸・上流の木立の各個体の位置・回転・大きさが保存時と一致した。対岸では同じ88個の中で、道を塗った箇所のブナの配置が変わった。[手塗りの保存と復元](../../Work/Scratch/FarBankPaintRestore1218/completed.json)・[復元した道のゲーム画面](../../Work/Screens/FarBankPaintRestore1218/LowBank-1.png)。[再生成記録](../../Work/Scratch/LatestW1Restore1218/completed.json)・[再生成後のゲーム画面](../../Work/Screens/LatestW1Restore1218/)。[前後比較](../../Work/Screens/FarBankGrove1218/Compare/)・[標準ブラシの検証](../../Work/Scratch/FarBankGrove1218/brush.json)・[本体の反映結果](../../Work/Scratch/FarBankGrove1218/installed.json)。

## 林縁から川底までの歩行確認

本体W1 `07c2b5a9` の通常ゲームモードで「はじめから」の後に一行を試験の開始位置へ移し、林縁、川岸、川底の順に移動入力で歩く。カメラは主人公を90cm後方から追う既存のものを使う。途中で一行を移し直さず、歩行と停止を確認する。同じUE起動で撮影なしのCSV計測と、画面を時系列で保存する歩行を別々に行う。設定の比較はDX12・SM6・1920×1080で、内部解像度を起動時の指定だけで100%または85%にする。実ビルドによる公開用の受入は別途確認する。[計測と撮影の処理](../../Work/Scratch/Chapter01Walk1218/capture.py)・[歩行動画](../../Work/Screens/Chapter01Walk1218/ForestToRiver.mp4)・[100%計測](../../Work/Screens/Chapter01Walk1218/measurement.json)・[85%計測](../../Work/Screens/Chapter01Walk85_1218/measurement.json)。

同じ経路で草・クローバー・落ち葉4種の影を一時的に切り替えた。読み込み済みの成分と、移動中に生成する草タイプの双方を試験に含めた。影の深度描画の中央値は通常7.84ms、下草の影を切ると7.56ms、通常へ戻すと8.73ms。通常状態でも計測値に幅があるため、現行の影を採用する。[同じ起動内での比較](../../Work/Screens/Chapter01ShadowsStream1218/measurement.json)。

## 川底の角石と細砂利

本体W1 `e0866095` では、地表の川底レイヤーから角石と細砂利を別々に生成する。既存の `GT_Shingle` の角石2種の設定を `GT_ShingleCoarse` に、丸石3種と細砂利を `GT_ShingleFine` に引き継いだ。角石は岸と流れに沿って密度を変え、細砂利は塗装済みの地面全体に残す。既存の素材と塗装の重みを使う。

空のレベルから復元する場合は、`Ground.cpp` から [補助DLLを作り直し](README.md#標準ブラシに連動する補助配置検証用)、再適用と再読込に `-EvsBakeShingleGrass` を付ける。再適用は描画ありで実行する。`shingle_bands.py` が山肌と接写用の材質を更新して草マップを焼き、再読込で角石と細砂利の接続を照合する。対象範囲の標準ブラシで川底を塗り直した場合も、通常起動用の地図に反映する際は草マップを更新する。検証では対象99区画の草マップを書き出して通常設定で確認した。[前後の画像](../../Work/Screens/ShingleBands1218/)・[本体と退避先の記録](../../Work/Scratch/ShingleBands1218/installed.json)。

### 川を横切る倒木の接地試験

美術再適用時の `-EvsRiverLogSeat` は、`WorldData/W1/sketch.json` の障害物の線と `Registration/modules.json` の登録から対象の倒木を選ぶ。検証コピーの `chapter`、`refresh`、`rebuild` で適用し、`verify` にも同じ引数を付ける。通常ゲームでは計算しない。元の平面位置、向き、幅、当たりを保ち、斜面に沿って幹を傾ける。描画用の幹の下端を16区間で測り、両端に支持点を設ける。幹の途中は隙間が残り得る。下端の測定値が62cmを超えた分は高さを下げる。全体の外接箱の角が線から80cm以内に入らない場合は中止する。登録と平面位置が異なる場合、既に別の傾きがある場合、幅や寸法の異なるものは反映を止める。高さだけの手修正は自動的に区別できないので事前に元の地図を保護する。本体W1には6列24本を適用済み。

### 川底の角石と砂・泥の仕上げ

川底の自動配置の角石には川石と同じ材質を使う。美術再適用と照合時に `-EvsBakeShingleGrass -EvsRiverAngularTone` を使う。`GT_ShingleCoarse` 内の `SM_HovsBeachRock` 2種だけに `M_EvsRiverStone` を指定する。共有メッシュ・道の石・細砂利・手置きの岩は変えない。既に別の材質指定がある場合は保存せずに止める。指定は保存後も残るので、元の外観に戻すときは事前に控えた `GT_ShingleCoarse` を復元する。砂・泥の適用範囲の変更とは独立している。本体では表示終了距離32.5mと53mの角石が `M_EvsRiverStone`、17mの道の石は `M_HovsBeachRock` を使う。同じメッシュのため用途を分けて照合する。[本体の照合結果](../../Work/Screens/RiverDelivery1220/ByDistance/result.json)・[同一構図の比較](../../Work/Screens/RiverPaintFinish1220/Rebuilt/)・[本体での接続照合](../../Work/Scratch/RiverDelivery1220/graph.json)。

美術再適用と照合時に `-EvsBakeShingleGrass -EvsPaintedRiverFinish` を併用すると、通常用・接写用の地表材質の仕上げ範囲を川底の塗装全体に広げる。既存の堆積模様の基準点は変えない。`Riverbed` の重みが 0.12 以下では効果なし、0.73 以上で最大になり、`Trail` が 1 なら効果は消える。`RiverMoisture` が濃い場所では泥の色と粗さを下げる。追加引数は美術再適用時の材質更新用で、通常ゲームの起動用ではない。更新した材質は次回以降も広い範囲を維持する。元に戻す場合は保存前に控えた `M_EvsGroundRidge` と `M_EvsGroundRidgeClose` の両方を復元する。本体にも反映済み。[変更前の控えの場所と反映記録](../../Work/Scratch/RiverDelivery1220/installed.json)。

旧試験版では上流の座標 X −804m・Y −3101.4m を中心に、約50m四方の川底で砂と泥の色と粗さを調整した。`river_finish.py` は角石を配置する際と同じ堆積パターンを使い、`Riverbed`、`RiverMoisture`、`Trail` の重みから砂の筋と湿った泥を混ぜる。旧版は範囲の端6mで元の材質へなじませていた。外部素材の追加はなく、既存の砂テクスチャを共用する。[本体の比較画像](../../Work/Screens/RiverFinish1218/)・[材質の反映と退避](../../Work/Scratch/RiverFinish1218/installed.json)・[空のW1からの復元](../../Work/Scratch/RiverFinish1218/restoration.json)。

同じ範囲の `Morning_RiverStoneBars` は、大小の礫を流れに沿って寄せた装飾。再適用と再読込に `-EvsRiverStoneBars` を追加する。配置は川底、湿り、道、配置除外を参照し、歩行の当たりは地形と既存の配置を使う。地表へ埋めた礫は露出高さを約24cm以下にした。既存の丸石3種とQuixelの角石1種を使い、階層付きインスタンスでまとめて35〜53mで表示を切り替える。

検証コピーの「塗装と補助配置を保存」で、道・川底・湿りの筆跡が礫の範囲にあれば再配置する。配置の有無を塗装記録にも保存する。手置きの小物を残す場合は個別のアクターに置く。自動生成した礫の位置や倍率を手で変えた場合は、上書きを避けるため保存・書き出し前に停止する。[描画とフレーム時間の比較](../../Work/Screens/RiverStones1218/Compare/result.json)・[本体の反映記録](../../Work/Scratch/RiverStones1218/installed.json)。

### 川に残った流木

検証用の再適用に `-EvsRiverDriftwood` を加えると、川底と岸の塗装が重なる場所に、既存の `SM_MossyLog` と `SM_HovsBeachRock` から朽ち木・細枝・角石のまとまりを配置する。長さ0.55〜1.65mの朽ち木を軸に、近くに短い木片と小石を寄せる。木片は中心と両端を調べ、道、建物などの配置除外、手塗りを避ける。向きは川の流れに対してばらつかせ、川底の中央は砂と砂利が見えるように空ける。既存の川岸小物と同じ当たりなしのアクターにまとめ、塗装記録の `river_driftwood` を再適用時に引き継ぐ。

`/Game/Evs/Art/Procedural/River/BP_RiverDebris` の子Blueprint `BP_RiverDebris_Woodland` では、種、まとまりの間隔、空ける割合、木片の長さを調整できる。編集した値を反映するときは再適用に `-EvsUseRiverDebrisBlueprint` を追加する。通常の再生成は記録済みの `river_debris_profile` を使い、同じ版の地図を復元する。別UE起動で親と子の設定を読み、同じ川岸の塗装から73個と124個の配置に分かれることを照合した。[Blueprintの読み戻し](../../Work/Scratch/RiverDebrisBlueprint1218/reload.json)。

W1 `407aa875` の川岸19か所に木片42個と角石82個を保存した。保存前に既存の岸辺小物1,257個すべての変換と、ほかのアクターおよび当たりの照合値が一致した。地表6層と手塗りの記録も一致した。別起動のDX12・SM6のゲームでは、保存済みの木片42個と、追加以前からある213個を含む角石295個、当たりなしの設定を読み戻し、変更前と同じ3視点を撮影した。以前のW1と塗装記録は `Work/Scratch/RiverDriftwood1218/BeforeInstall` に退避した。[配置と当たりの照合](../../Work/Scratch/RiverDriftwood1218/install-author.json)・[保存済みW1のゲーム画面](../../Work/Screens/RiverDriftwood1218/Installed/)。

同じW1を開いて、岸辺のアクターをUEのメモリ上でいったん取り除き、記録した塗装と設定から作り直した。岸辺の1,381個の素材、位置、向き、大きさは保存時とすべて一致した。半径5mの消去に相当する川底の重み12頂点を与えた試験では、変更点に小物がなくなり、元の塗装と設定で1,381個に戻った。本体の地図と塗装記録は保存していない。[岸辺を作り直した照合記録](../../Work/Scratch/RiverDriftwood1218/roundtrip.json)。

標準Circle Brushの保存メニューは、岸辺の再配置で `river_driftwood` と `river_debris_profile` を引き継ぐ。古い塗装記録にブラシの補助配置の範囲が入っていない場合は、町・道・イベントの除外を地図の入力から復元する。林床や砂利の配置とは別に、流木と岸辺の小物の更新は保存時に行う。検証コピーのCircle BrushをUE内から操作し、半径5.1mの円で川底を消去、取り消し、やり直し、保存した。別起動で地表6層、川底12頂点の筆跡、川岸の小物を照合した。木片は42個から37個、角石は295個から259個になった。試験筆跡は本体に反映せず、検証用プロジェクトを削除した。[ブラシ操作](../../Work/Scratch/RiverDebrisBrush1218/brush.json)・[別起動での再読込](../../Work/Scratch/RiverDebrisBrush1218/reload.json)。

本体W1 `407aa875` を起点に、塗装を検証コピーから書き出し、空のレベルで `Evs.BuildWorldLevel W1` を実行して美術を再適用した。別起動で対象の地表6層（各132,370点）、岸辺の小物1,381個、城の石段、林床、畑と水田、水たまりと再通水面、湖と車輪を照合した。本体の塗装記録の手塗りは0点。川底・湿り・道・岸の草は一致し、再生成した林床8点と草地30点の重みは市場奥の丘の範囲で変化した。DX12・SM6のゲームモードで川岸の同じ3構図を撮影した。草マップは章の対象99区画が生成され、全1,024区画との差925区画についてUEが警告を出した。根元に連動する林床の書き出しでは、非表示のコマンドレットで木の描画境界がゼロの場合に保存済みの個体座標で範囲を判定する。[検証結果](../../Work/Scratch/RiverDebrisFullRegen1218/completed.json)・[ゲーム画面](../../Work/Screens/RiverDebrisFullRegen1218/)。

### 水が引いた後の水たまり

水面の縁に青白い筋が出る場合は、`M_EvsRiverPuddles` の第3版を使う。浅い水と泥の接点は深さと頂点の透明度で薄くし、低い角度で強まる青い反射を抑えた。水面の中心には小石が透ける程度の反射を残す。既存の水たまりを再適用すると、同名の第1・第2版の材質だけを更新する。水面の形、位置、水位、当たりはそのまま使う。第3版を本体に取り込む場合は旧材質のハッシュを照合し、既存の材質パスへ反映する。[材質の候補](../../Work/Scratch/PuddleEdge1219/verified.json)・[低い視点と接写の比較](../../Work/Screens/PuddleEdge1219/Compare/)。

本体W1 `b01e90ed` へ反映した `Morning_RiverPuddles` は、上流2か所、林縁3か所、渡し場付近3か所に浅い水面を置く。中心の水深は4.5〜8.0cm。川底の高さ、川底と湿りの重み、道の除外を使い、低い場所に水平の面を置く。水面の縁は深さと頂点のアルファで泥へなじませ、浅い部分では砂利が透ける。表示用の面は当たりなし。空のW1への再適用と読み込みには `-EvsRiverPuddles` を追加する。[本体の4視点](../../Work/Screens/RiverPuddles1218/Installed/)・[反映と退避](../../Work/Scratch/RiverPuddles1218/installed.json)。

空のW1から地表6層、試験筆跡74点、水たまり8か所を復元した。8か所の座標と水位は本体への反映時と一致した。復元地図 `ab7e20b3` の渡し場で既存の再通水アクターを表示し、浅い水たまりの約1.46m上に水面ができることを測った。川岸からの試験表示では、既存材質の青みと直線的な岸の縁が目立った。章イベントを進める試験と、イベントによる水たまりの表示制御は保留。[再生成結果](../../Work/Scratch/PuddleRegen1218/restoration.json)・[川岸からの乾いた状態と通水試験](../../Work/Screens/PuddleRegen1218/Bank/)。

### 再通水する川の水面

W1の復元と再読込の引数に `-EvsRefillWater` を加える。`refill_water.py` は既存の再通水用アクター `EVS_RiverRefill_RIV-001642_refill` に専用の `M_EvsRiverRefill` を割り当てる。284三角形に川幅方向のUVを追加し、岸との境目で透明度をなじませる。共有水面材質、メッシュの頂点位置、当たりは従来どおり。材質には接触地点のワールド座標（cm）を受け取る `FootImpact` と、ゲーム時刻（秒）を受け取る `FootImpactTime` がある。波紋は約0.8秒で消える。現在は試験入力での描画まで確認。実際の足の接地、干上がった川底の水たまり、複数の足音の重なりは未接続。章イベントを通した通水は未検証。[ゲームモードの比較画像](../../Work/Screens/RefillWater1218/Installed/)・[形状と当たりの照合記録](../../Work/Scratch/RefillWater1218/verify.json)。

空のW1から地表6層、試験筆跡74点、水たまり8か所と再通水面を一緒に復元した。別起動で専用材質と水面284面の頂点位置、当たり無効を照合した。[再生成と再読込の記録](../../Work/Scratch/RefillWaterRegen1218/restoration.json)。

標準ブラシで川底を編集する検証コピーには `-EvsBrushPreview -EvsBakeShingleGrass` を付ける。いつもの「塗装と補助配置を保存」で川底の重みが変わっていれば、草マップを焼き直してから地図を保存する。最新W1 `e0866095` と照合した入力から空のW1を再生成し、先に保存した試験筆跡37点を復元した。続いて川底の37点を標準Circle Brushの消去操作で変更し、取り消しとやり直し、保存、DX12・SM5のゲーム起動で土と砂利の境界を確認した。試験の筆跡は検証コピーに保存した。[再生成の記録](../../Work/Scratch/ShingleRestore1218/restoration.json)・[消去前後のゲーム画像](../../Work/Screens/ShingleRestore1218/)・[ブラシの保存記録](../../Work/Scratch/ShingleRestore1218/brush-check.json)。

## Claudeのゲーム側

### 上流の木立への導入

`/Game/Evs/Art/Ground/Sequences/LS_Evs01_UpperGroveApproach` は、上流の木立へ入る箇所の6.5秒・2カットの導入。地上21cmのシダと低木から視点を上げ、木立の方向へ焦点を送る。地形に対する高さと焦点距離は `upper_grove_shots.json` で指定する。作成・再読込は検証コピーで `ground_cinema.py` に `-EvsUpperGroveCinema` を付ける。市場と渡し場は既存の手順を使う。

脚本の湖面と赤い車輪の発見は、斜面を登ってからの別場面として扱う。この導入の画は手前の植生と木立を対象とし、ゲーム進行の起点や台詞は未接続。製品側へ接続する際は、上流へ向かう通常進行の中で開始位置を確かめ、再生中に一行がレンズを塞がない立ち位置と、復帰時に進行方向が分かる視点を使う。直接再生の通常終了と途中停止では、視点と入力を復帰させて移動できることを本体で確認した。[実ゲームの映像](../../Work/Screens/GroveCinema1218/Grove.mp4)・[本体での復帰記録](../../Work/Scratch/GroveCinema1218/installed-capture.json)。

市場の開始と渡し場の発見には、/Game/Evs/Art/Ground/Sequences/LS_Evs01_MarketMorning と LS_Evs01_FerryDiscovery を使う。物語の進行は既存のゲーム側で管理する。開始済み判定、入力とUIの退避、会話中の競合回避、通常終了とスキップ時に同じ復帰処理を通すこと、ロード時の重複防止は、ゲーム側でつないだ（2026-12-25。組み立てと試験はこれから。[手引き 49](../../仕様書/実装仕様/手引き/49_第1章の映像のつなぎ.md)）。生成コマンド実行前に Claude_Codex_連絡.md で外観の退避と反映の時間を調整する。

市場の開始シーケンスは先頭に2秒の朝露を置き、草の間の朝日、町、舟着き場、魚屋の荷車へつなぐ。24fpsの全324フレーム。朝露の草と滴は先頭48フレームの間だけシーケンス内で生成し、当たりを持たない。カメラと尺は `morning_shots.json`、葉のメッシュ・材質・滴の動きは `morning_dew.py` に記録した。市場の演出だけを扱うには検証コピーで `ground_cinema.py` に `-EvsMarketMorningCinema` を付ける。既存の演出を開いた場合は照合のみ行う。作り直す際は検証コピーから当該シーケンスを退避して起動する。通常の「はじめから」では、暗転が明けてから自動で流れる（手引き 49）。

朝露のカットは、落下中の滴に朝日の反射と丸みが見えるよう、カメラのモーションブラー量を `0.08` に設定する。再生成時は `morning_shots.json` のそのカットの値を使用する。正式名のアセットで、4カットの再生と、通常終了・途中停止からの操作復帰を最新W1の検証コピーで確認した。[同一フレームの修正前](../../Work/Screens/MorningDewClear1218/Current/0039.png)・[修正後](../../Work/Screens/MorningDewRelease1218/Opening/0039.png)・[再生と操作復帰の記録](../../Work/Scratch/MorningDewRelease1218/final-capture.json)。

町のカットと魚屋の荷車の間に、岸越しに舟着き場を望む2.5秒を加えた。町側の土手で舟底と泥の接点を隠し、船べりと桟橋を先に見せる。舟が泥に着いて動かないことは脚本どおり、魚屋と下りたあとの `ch01.2` の既存カットで見せる。本体W1 `407aa875` をDX12・SM6のゲームモードで起動し、5カットの描画、朝露の落下、通常終了と途中停止後の視点・移動の復帰を確認した。[描画と操作復帰](../../Work/Scratch/OpeningRiver1218/installed-capture.json)・[舟着き場のカット](../../Work/Screens/OpeningRiver1218/Installed/Opening/0240.png)。

Windowsの書き出しでは、イベントの台本の `playCinematic` と章のデータ（`GameData/chapters.json`）が指す演出だけを配布物へ含める（`EvsEventCook`。DEC-291）。置き場のフォルダーをまとめて含める指定は、2026-12-25 に外した。市場の朝・舟の発見・湖の3本は章のデータが指すので、朝露のメッシュ・材質も含めて自動で入る（書き出しての確認はこれから）。上流の木立の1本は、どこからも指していないので入らない。再生開始・終了・スキップの処理はゲーム側で扱う。[一覧の作り方](../../仕様書/実装仕様/手引き/42_配布するシーケンスの一覧.md)。

### ゲーム側の接続

次の起点につないだ（2026-12-25。組み立てと試験はこれから。[手引き 49](../../仕様書/実装仕様/手引き/49_第1章の映像のつなぎ.md)）。

| 演出 | 起点 | 演出の後に行うこと |
|---|---|---|
| 市場の朝 `ch01.start` | `AEvsPlayerController::StartNewFromTitle` で `StartNewGame()` が成功し、第1章の主人公とカメラが揃った後 | 起動前に保存した視点と操作へ戻し、「魚屋と話す」をそのまま開始する |
| 舟の発見 `ch01.2` | `AEvsGameMode::UpdateChapter` で、進行前の `ChapterStep` が1であり、`EvsChapter::Advance` が第1章の第2手順の完了を返した後 | 既存の `ShowScene(Step.Scene, Chapter)` を一度だけ開く |
| 湖と赤い車輪の発見 | `AEvsGameMode::UpdateChapter` で、進行前の `ChapterStep` が4であり、`EvsChapter::Advance` が第1章の第5手順の完了を返した後 | 視点と操作を戻し、既存の `ShowScene(Step.Scene, Chapter)` を一度だけ開く |

市場の演出は新規開始の成功を起点にする。「つづきから」や情報を読んだだけのレベル再読込では開始しない。渡し場の演出は既存の到着判定を使う。舟を見た手順の完了を演出側で追加したり、終了時に再度 `Advance` を呼んだりしない。演出中は既存の会話カメラと競合しないようにし、再生の終了・スキップ・再生失敗を同じ復帰処理へ渡す。演出が取得した入力制限だけを解除する。視点と画面の状態を戻してから、保留した会話を開く。

本体W1 64828f79 を通常のDX12・SM5で起動し、両方のシーケンスを実GPUで連続撮影した。市場の3カットと渡し場の2カットに加え、操作に戻って歩き始める部分も動画に収めた。確認用の再生では視点復帰時にカメラカットを明示し、通常終了と途中停止でプレイヤーの視点と入力が戻ることを確認した。渡し場への移動は確認用の一行移動を使った。製品側の接続後も、シーケンス終了とスキップで同じ復帰処理を使い、画面の切替を明示する。[市場の動画](../../Work/Screens/MorningFilm1218/Market.mp4)・[渡し場の動画](../../Work/Screens/MorningFilm1218/Ferry.mp4)・[再生と復帰の記録](../../Work/Screens/MorningFilm1218/final-capture.json)。

ゲーム側の受入では、新規開始後に市場の演出を一度再生し、終了とスキップの両方で魚屋と話せることを確認する。舟着き場では2番目の手順を一度だけ完了し、演出の前後でシナリオ本文が重複せず表示されることを確認する。保存して読み直しても済んだ演出を再生しないこと、戦闘中や会話途中に割り込まないことも確認する。専用の非表示試験で演出を直接再生する結果は、これらの起点を接続した結果とは別に扱う。

### 湖と赤い車輪の発見

`/Game/Evs/Art/Ground/Sequences/LS_Evs01_LakeReveal` は、第1章の第5手順に使う10秒・4カットの演出。土砂の壁を見上げ、斜面の上で湖を見せ、赤い車輪に寄り、下流の町と城を振り返る。カメラの位置は `lake_reveal_shots.json` に記録した。検証用コピーのW1で `ground_cinema.py` に `-EvsLakeRevealCinema` を付けて作成または再読込する。湖の水位や車輪の位置を変えた場合は、車輪に寄るカットの高さと焦点を見直す。

本編接続時は、小山への到着で一度だけ開始し、既存の章進行を再実行せずに台詞へ戻る。自動再生はつないだ（手引き 49）。既存の流木の衝突を伝える場面に合わせた音声が残っている。試験では検証用に現地へ移動して直接再生した。[現地の映像](../../Work/Screens/LakeCinema1218/Lake.mp4)・[再生の記録](../../Work/Screens/LakeCinema1218/final-capture.json)。

土砂の壁のカットで手前に見える大岩 `MQ_IcelandicBoulder_474` は、川底側の下面を地面に寄せるため130cm下げた。本体W1は `d4d60f32`。再適用時は `-EvsGroundMerge` の接地処理が登録どおりの岩に同じ調整を行う。手で位置・向き・大きさを変えた岩には適用しない。斜面を作り直した場合は、地表と岩の下面を見直す。通行用の当たりは従来のまま。[接地の前後](../../Work/Screens/SlideContact1218/)・[本体の反映記録と退避先](../../Work/Scratch/SlideContact1218/installed.json)。

本体W1 `d4d60f32` を基準に、空のレベルから検証用W1 `f31cff0d` を再生成した。修正後の大岩の位置、地表6層、試験筆跡37点、木立、湖面、車輪、同シーケンスの4カットを別起動で照合した。[再生成と再読込の記録](../../Work/Scratch/SlideRegen1218/restoration.json)。

`verify_cinema_runtime.py` は本体W1をゲームとして開き、「はじめから」の後に市場・渡し場・木立・湖の4本を直接再生する。`UnrealEditor-Cmd.exe` の引数に `-game -unattended -RenderOffscreen -nullrhi -ForceEnablePython -EvsVerifyCinema -UseFixedTimeStep -FPS=24` を加え、`-UserDir` は `Work/Scratch` 内の実行ごとに新しい絶対パスにする。`-ExecCmds="py <スクリプトの絶対パス>"` で実行する。各演出のフレーム範囲とカメラの切り替え、再生中の移動と視点入力の制限、終了と途中停止の両方で元の視点・向きに戻って歩けることを調べる。確認用保存先の `CinemaVerification/result.json` にW1・シーケンスのハッシュと計測結果を記録する。描画と本編の開始・スキップ操作は別途確認する。

## 別の地域で地表を作る

地表6層と配置除外は `surface.ground_area()` で作る。世界の地形設定、スケッチ、世界座標での矩形、樹木、街路、建物の範囲、配置を避ける地点を渡す。斜面の角度は対象の格子と同じ順に渡せる。出力はUEのグリッドにそろえた範囲、6層の重み、除外マスク。第1章も同じ生成処理を使い、章固有の入力は `ground_chapter.chapter()` が用意する。[塗装の生成処理](surface.py)・[第1章の入力](ground_chapter.py)。

検証コピーのUEでは `ground_area_editor.apply_town()` に、対象世界の設定とスケッチ、町データ、塗装する範囲を渡す。 傾斜はそのレベルのLandscapeの当たりから取得し、50度以上では自動の草地・林床・川岸植生を抑える。道と川の重みは傾斜で変更しない。町データから街路を、レベルの生成アクターから木の位置と建物等の当たりを読む。町データに含まれない経路やイベント地点は、配置元で確認した世界座標を `extra_streets` と `keep_clear` に渡す。既に別の材質で上書きされている地形区画は保護する。[UEへ適用する処理](ground_area_editor.py)。

手直しするときは Landscape Mode の Paint で対象の層と Circle Brush を選ぶ。筆を離したあと、`ground_area_editor.save_town_paint(ue, world, previous, destination)` に直前の地域記録と新しいJSONの保存先を渡す。6層を地図から読み戻し、地域の座標、生成した重み、手で変えた地点、配置の除外を一緒に記録する。保存処理は地図の保存を行わない。ゲームで確認する場合は草マップを焼き直して地図を保存し、JSONを地図と対で管理する。次回の `apply_town()` でこのJSONを `previous` に渡す。対象範囲の塗装が空の地図へ復元するときは `rebuilt=True` も渡す。

W1のヴォルタで約116m×111mの範囲に適用し、街路に沿う道の重みと周囲の草地、建物等11か所の除外を確認した。同じ入力から2回適用し、塗装記録の一致と既存アクターの当たりを照合した。追加した2区画を含む草マップを保存し、DX12・SM5で別に起動したゲームで表示を確認した。試験世界T1は、1m間隔の格子で川底・川岸の計算を確認した。ヴォルタの試験は地表が対象で、町の建物には仮の外観が残る。[ヴォルタの適用結果](../../Work/Scratch/AreaSurface1218/author.json)・[ゲーム画面](../../Work/Screens/AreaSurface1218/Verified/)・[第1章の変更前後の照合](../../Work/Scratch/AreaSurface1218/w1-after.json)。

山腹のラゴン城では180m×160mの範囲に適用し、急斜面253頂点の草を除き、緩い地面の生成値を維持した。保存後に別のUE起動で6層と試験用に直接変更した重み1点を照合し、DX12・SM6の通常ゲームで草の描画を確認した。本体W1への反映は行っていない。[比較と保存の記録](../../Work/Scratch/AreaSlopeVerified1218/author.json)・[再読込](../../Work/Scratch/AreaSlopeVerified1218/reload.json)・[ゲーム画面](../../Work/Screens/AreaSlopeVerified1218/)。

ラゴン城では、同じ地域適用の手順で標準Circle Brushによる草地29点の消去、取り消し、やり直しを確認した。保存した記録から塗装が空の検証地図を作り直し、傾斜を使った6層と、以前の手修正を含む30点を復元した。DX12・SM6で地表、道端、筆跡の接写を照合した。[筆跡](../../Work/Scratch/RagonBrush1218/brush.json)・[再適用](../../Work/Scratch/RagonBrush1218/author.json)・[ゲーム画面](../../Work/Screens/RagonBrush1218/)。

ヴォルタで標準ブラシによる草地28点の消去、取り消し、やり直しを試した。対象範囲の塗装が空のW1を別に開き、保存したJSONから6層の全値と手修正28点を再現した。地図を保存し、別のDX12・SM5ゲーム起動で草と小石を2視点から確認した。路面と建物には仮の外観が残る。[復元の照合](../../Work/Scratch/AreaBrush1218/completed.json)・[復元後のゲーム画面](../../Work/Screens/AreaBrush1218/Verified/)。

## 村の地表をパラメーターで調整する

### 干上がった川岸の区間を追加する

[地域の地表ツール](ground_area_editor.py)の `apply_river_reach()` に、UEのワールド、下絵、既存の地域の塗装記録、区間IDを渡す。初回は `river_id`、川の点列の先頭から測る `distance_m`、区間の全長 `length_m` も渡す。中心と向きは下絵から読み、横の幅は川幅から求める。既定は既存の `BP_RiverDebris_Woodland`。子Blueprintを指定すると乱数種、間隔、置かない確率、流木の大きさを差し替えられる。

`apply_river_reach()` は現在の地表を読み、道、保護範囲、手で修正した点を避けて、干上がった岸に流木、小石、落ち葉、下草を置く。同じ区間IDで呼ぶと、その区間の配置を更新する。返り値の `river_reaches` に区間・Blueprint・使用した設定値が入るので、塗装記録とレベルを対で保存する。連続した急なカーブでは、短い区間を使って岸の向きに合わせる。Blueprintの変更を反映するときは、区間を適用する際にBlueprintを明示する。
流木の片側に細枝・落ち葉・小石を寄せるには、同じ関数に `wrack_density=1.0` を渡す。範囲は0～2で、0に戻すとこの追加分だけを取り除く。新規区間で省略した場合は0、既存区間では前回値を使う。値は各区間の `profile.wrackDensity` に保存し、子Blueprintを切り替えても引き継ぐ。枝は既存の `SM_MossyLog` を長軸に沿って細くしたもので、専用の枝は未使用。岸の塗装と川底の塗装が重なった湿った場所で、流木が置けるときだけ発生する。道路、手塗り保護、配置除外に触れた候補は中心と長軸上の4点で除く。
検証用W1で手塗りプレビューを起動すると、`river_reaches` に登録された岸辺の流木・枝・小石・落ち葉・下草も筆跡の確定後に一時表示が切り替わる。元の塗装に戻すと一時表示を破棄して元のアクターを再表示する。川底の砂利の帯（`stone_bars`）は保存時に再計算する。プレビューを止めるだけでは地図に配置を確定しない。

`stone_bars=True` を指定すると、川幅と区間の向きを使って、川底に丸石と角石の溜まりを追加する。道、岸寄りの薄い塗装、手で修正した地点は避け、地形に沿わせて一部を埋める。既存の丸石3種と角石1種を再利用し、区間ごとに当たりのない階層付きインスタンスへまとめる。設定と配置数は区間の `stone_bars` に保存し、次の適用や再生成で引き継ぐ。区間の礫を外すときは `stone_bars=False` を指定する。川岸の流木や上流に手を入れた既存の礫の配置とは別に管理する。

礫のある区間に `wet_stones=True` を指定すると、丸石だけに水が引いた直後の湿りを付ける。地表の `RiverMoisture` を丸石の位置で読み、湿りが強い場所では色を暗くして粗さを下げる。丸石ごとの値は同じ描画用インスタンスに保存する。区間と塗装が同じなら、湿りを切り替えても丸石の位置と向きを保持する。保存した区間はブラシで湿りを修正した場合も値を更新する。今回の材質は `M_EvsRiverStoneRecentWater`。角石は既存の材質を使う。

保存済みの区間を開くときは、塗装記録の配置数、地図に記録した位置・向き・寸法の照合値、当たりと丸石の湿りを確認する。地形への接地判定は、区間を作るときと筆跡で配置が変わったときに行う。描画ありの再生成と描画なしの再読込では同じ地形を判定しても結果が変わる場合があるため、保存した礫を照合するときは地形への判定を取り直さない。

一度登録した区間は、標準ブラシの「塗装と補助配置を保存」および地域の `save_town_paint()` で引き継ぐ。筆跡によって配置候補が変わった区間だけ作り直す。生成済みのアクターを手で動かした区間がある場合は処理を止めるので、手置きの小物は個別のアクターに置く。「手編集を書き出し」の `paint-export.json` に区間と設定値が含まれる。空のレベルを作り直した際は、塗装と同じ再適用で記録済みの区間を復元する。レベルエディターから最初の区間を登録する操作と、ブラシ操作中の即時反映は未実装。

上流32mの区間のサークルブラシで消去した筆跡を、空のレベルから作り直したW1に戻した。地図を別のUE起動で開き、地表6層と16頂点の筆跡、上流742個と下流876個の配置を、保存時の位置・向き・倍率まで照合した。この試験では地表と川岸の復元を確認した。DX12・SM6のゲームモードで各区間の追加分を表示・非表示にし、同じ視点から撮影した。試験用プロジェクトは片付け、生成直後の地図と検証記録を残した。[復元後の再読込記録](../../Work/Scratch/RiverReachSave1218/readback.json)・[比較画像](../../Work/Screens/RiverReachSave1218/)。

本体W1の検証コピーで、川 `RIV-001642` の90m地点と250m地点に各32mの区間を設け、既定のBlueprintでそれぞれ868個と876個を配置した。片方を再適用しても、他方および第1章の既存区画の配置の照合値は一致した。別起動で地表6層と両方の配置を確認し、DX12・SM6のゲームモードで各区間の追加分を隠した状態と表示した状態を撮影した。UEのコマンドレットは保存と照合の完了後、終了処理でPythonのアクセス違反を記録した。描画用のゲームモードは正常に終了した。[再読込の記録](../../Work/Scratch/RiverReachReuse1218/reload.json)・[ゲーム画面](../../Work/Screens/RiverReachReuse1218/)。

既存の地域適用 `ground_area_editor.apply_town()` に `meadow_profile` を渡すと、町データの中心と半径に沿って、通行の少ない土の草地を増やせる。指定するのは草地の密度 `density`（0〜1）、群落の大きさ `patchSizeM`、外周のぼかし幅 `edgeFadeM`、必要なら `seed`。設定は地域の塗装記録に保存し、次の適用で引き継ぐ。密度0で従来の生成に戻り、Circle Brushの手修正は既存手順で重ねる。道・川底・建物周囲・配置除外は地表生成の既存の判定を使う。

サイナス城下とヴォルタのW1の町データに異なる設定を適用し、変更は草地だけで、除外マスクと他の地表層が一致することを計算で確認した。サイナス城下は本体W1 `ba5ee0d3` の検証コピーへ適用して、草地2,909頂点と他の5層を読み戻した。ゲームモードで市場口、道端、家並みの3視点を撮り直したところ、草地の塗装だけでは目立つ裸地が解消しなかったため、候補を本体に採用していない。[変更前](../../Work/Screens/VillageGroundVisual1218/Before/)・[変更後](../../Work/Screens/VillageGroundVisual1218/After/)・[塗装の照合](../../Work/Scratch/VillageGroundVisual1218/author.json)。

道と川底、畑と水田、手修正箇所を避けて丈の低い草と小石を配置する処理を既存の補助配置ツールに追加した。設定は `settlement_groundcover` として町ID、密度、セル間隔、種、外周のぼかし、配置区画、草の材質を扱う。設定の初期値は `settlement_blueprint.groundcover_profile()` が町の子Blueprintから読む。町IDで配置を分け、当たりを付けない。ブラシを保存すると、配置点に影響する変更があった場合に作り直す。

サイナス城下の検証では、追加するキクユ草に `M_EvsSettlementKikuyu` を割り当てた。低草と小石2,965個を保存し、ゲームモードで3構図を比較した。別起動で元の地表6層かつ各132,370点が一致し、配置3区画、材質と当たりを確認した。本体W1を使用するゲームが動作中のため、候補地図と材質を退避中。[再読込記録](../../Work/Scratch/SettlementGrass1219/readback.json)・[ゲーム画面](../../Work/Screens/SettlementGrass1219/)。

サイナス城下の候補地図で、UE内の標準Circle Brushを半径3.9mで使い、`Meadow` を9点消去した。取り消しとやり直しの後で「塗装と補助配置を保存」し、2,965個の低草・小石が2,927個に減った。別のUE起動で6層各132,370点、手修正の9点、低草・小石2,927個、専用材質、当たりなしを照合した。同じ視点のDX12・SM6ゲーム画面で、消去した範囲の草が減って土が見えることを確認した。試験用の筆跡は候補への反映に含めない。[標準ブラシの操作と保存](../../Work/Scratch/SainasBrush1219/brush.json)・[別起動での再読込](../../Work/Scratch/SainasBrush1219/reload.json)・[消去前](../../Work/Screens/SainasBrush1219/Before.png)・[消去後](../../Work/Screens/SainasBrush1219/After.png)。

町の保存で直前の塗装記録があるときは、64m区画ごとに筆跡を反映した配置候補を照合し、種類・位置・向き・大きさのいずれかが変わった区画だけを作り直す。空になった区画は削除する。変更対象を選ぶ前に、従来どおり町全体の生成アクターに手編集や重複がないかを確認する。サイナス城下で同じ筆跡を再実行し、境界をまたぐ2区画を更新し、離れた1区画（63個）は同じアクターと同じ配置を保持した。草地の記録は最適化前の試験と同じハッシュだった。[区画と配置の照合](../../Work/Scratch/SainasTileBrush1219/brush.json)。

章の林床と上流側の群落も、塗装保存時は64m区画の配置候補を照合する。林床は既存のPCG樹木の位置、群落は既存の範囲設定を両方の塗装データに適用して比較する。林床と群落の生成アクターを照合してから、配置が異なる区画を更新する。全面生成と照合専用の処理では全区画を扱う。サイナス城下の同じ円形ブラシで、林床76区画、群落4区画のアクターと配置の指紋が一致することを確認した。[保存時の照合](../../Work/Scratch/ChapterCoverTiles1219/brush.json)。

この筆跡を含むW1 `d6d3aa1b` をWindows Development向けにCookし、既存の実行ファイルと組み合わせてDX12・SM6で起動した。実行時の草マップ生成は無効（`grass.GrassMap.UseRuntimeGeneration=0`）。一覧に出た1,019区画のうち94区画に高さデータがあり、8区画で草地・粗砂利と細砂利・岸・道の落ち葉と小石・道端・林床の8種類の重みを確認した。Landscape Grassを切ると、川底の角石と町・木立の下草の一部が消えた。城下の草が白く見える箇所の一部も消え、川岸の手前の白っぽい葉は残った。保存警告に挙がった各区画と、第1章全域の必要な配置範囲の照合は未検証。[実行時の集計](../../Work/Scratch/PackagedGrass1219/grass-proof.json)・[同じ場所での切り替え画像](../../Work/Screens/PackagedGrass1219/Comparison/)。

続く比較では、川岸の白っぽい株が `SM_KikuyuGrass_01` だと分かった。別に配置した個体だけを実行中に調整すると川岸の白さは抑えられ、城下の白い群落は残った。検証コピーで同じメッシュの既定材質を `M_EvsSettlementKikuyu` に変更して保存すると、別起動で城下の群落も緑寄りになった。保存した2素材を再適用するときは、既定材質の変更がこのメッシュを共用する配置に及ぶことを踏まえ、元のメッシュと材質の有無・ハッシュを照合する。地形、配置の数、モデルの範囲と当たりは変えない。素材2点は本体反映前の候補として退避済み。[退避の照合](../../Work/Scratch/GrassTint1219/archived.json)・[再起動時の材質の照合と画像](../../Work/Screens/GrassTint1219/Saved/)。

城下の配置を含む `5a37df4b` と変更済みの2素材を同じDX12・SM6のゲーム起動で確認した。城下の低草・小石2,965個のうちキクユ草2,521個と、川岸・林床など既存3アクターのキクユ草3,909個が同じ材質を使う。川岸の流木42個と角石295個も読み戻せた。市街3構図は同じ材質で城下の追加配置を非表示・表示と切り替え、川岸も1枚撮影した。本体への反映候補は地図、草地の設定を追記した塗装記録、素材2点を一組にした。反映前に組み合わせのハッシュと本体の使用状況を照合する。[反映候補4点](../../Work/Scratch/SettlementCombined1219/VerifiedCandidate/manifest.json)・[ゲーム画面と照合結果](../../Work/Screens/SettlementCombined1219/Candidate/)。

空のW1から再生成した前回の保存点 `f08fd2af` を検証コピーで開き、城下の草地設定を適用した。標準Circle Brushで消去した記録 `f8a5de23` から9頂点の値を復元し、既存の「塗装と補助配置を保存」で確定した。別起動のW1 `8ad575a4` で、地表6層それぞれの132,370点を照合した。筆跡の位置は元の全層の値に一致し、その他は再生成した地表の値を保った。城下の低草と小石2,927個、林床76区画、群落4区画、川岸の流木42個・角石295個、キクユ草の材質を確認した。試験用の筆跡は本体反映候補に含めない。保存時にUEのLandscape Grass生成警告が残っている。[再読込の照合](../../Work/Scratch/SettlementRestore1219/readback.json)・[ゲーム画面](../../Work/Screens/SettlementRestore1219/)。

`-EvsBakeShingleGrass` の判定は、章用の材質を使うLandscape区画ごとに行う。未生成・旧版でも、草や小石に連動する5層について合成後の重みがすべてゼロで、保存済みの草の重みもない区画は焼き直しから外す。塗装がある、以前の草の重みが残っている、または合成値を確認できない区画は照合対象とする。W1 `8ad575a4` で章用材質の99区画を調べ、72区画が現在のハッシュと一致し、そのうち12区画は草や小石の重みを持っていた。残り27区画は合成後の塗装と草の重みが空だった。前回の筆跡9点と地表6層は変更していない。[区画別の照合](../../Work/Scratch/GrassMapCoverage1219/audit.json)・[再起動後の照合](../../Work/Scratch/GrassMapCoverage1219/readback.json)。

同じW1 `8ad575a4` とキクユ草の2素材をWindows Development向けにCookし、既存の実行ファイルをDX12・SM6で起動した。実行時の草マップ生成は無効で、エディターで重みがあった12区画と、Windows版で重みを読み込んだ12区画が識別子まで一致した。草地、粗砂利、細砂利、岸、道の落ち葉と小石、道端、林床の8種類があり、城下・川岸・上流の木立の同じ構図でLandscape Grassを切り替えて表示を確認した。撮影後の自動判定は失敗したため、終了ログ、地図・描画モード、6枚の画像を別処理で照合した。UE標準の全域保存時の警告と、Shipping・性能の判定は未検証。[配布版の区画照合](../../Work/Scratch/PackagedRestore1219/grass-proof.json)・[切り替えの画像](../../Work/Screens/PackagedRestore1219/Comparison/)。

草地の共通Blueprintは `/Game/Evs/Art/Procedural/Settlement/BP_SettlementMeadow`。サイナス城下とヴォルタの子Blueprintは末尾が `_Sainas` と `_Volta`。エディターのクラス既定値の「地表・草地」で密度、群落の大きさ、外周のぼかし幅、種を編集できる。地域の適用処理に `meadow_blueprint` でアセットパスを渡すと、町IDを照合して現在の設定を読む。地表の塗装記録はパスと読み取った値を一緒に保存する。通常の更新はBlueprintの現在値を使い、空の地図への復元は保存時の値を使う。[別起動での設定の照合](../../Work/Scratch/SettlementBlueprint1218/reload.json)。

低草と小石も配置する場合は、`settlement_blueprint.groundcover_profile()` で同じ子Blueprintから設定を読み、`apply_town()` の `groundcover` に渡す。町の中心と半径が既定の配置範囲。必要なら `patches` に中心X、中心Y、半径の組を、`step_m` に配置候補の間隔をメートルで渡す。キクユ草専用材質のパスを使うときは `grassMaterial` に指定する。町の塗装を保存すると、筆跡は地域記録の `data` に、低草と小石の設定は `settlement_groundcover` に残る。その記録を次の `apply_town(previous=...)` に渡すと、筆跡のある地点を除いて同じ町の配置を再計算する。子Blueprintを修正した設定を低草・小石にも使うときは、新しい `groundcover` を明示する。

サイナス城下の候補地図にヴォルタの設定を適用した試験では、ヴォルタの160m四方に27,174個を生成した。草地の重み1頂点を直接消して地域記録を保存し、再適用後も値は0、低草・小石は27,173個だった。サイナス城下の3区画の配置ハッシュは変化しなかった。候補間隔0.50mで同じ記録から配置点を計算すると13,936個になる。密度候補の計算結果で、外観と負荷は候補ごとに描画して評価する。今回の消去は地形の重みを変更した試験。[保存結果](../../Work/Scratch/VoltaCover1219/author.json)・[配置間隔の比較](../../Work/Scratch/VoltaCover1219/density-comparison.json)。

同じ検証地図を別のDX12・SM6ゲーム起動で読み直し、両方の町の配置数、キクユ草の材質、当たりなしを確認した。ヴォルタの追加分だけの表示を切り替え、町の端と道端を撮影した。町の端の空き地で草が増え、街路と建物には仮の外観が残る。フレーム間隔は本体ゲームとGPUを共有した撮影中の値を記録した。単独起動時の性能評価は未実施。[別起動での照合と撮影結果](../../Work/Screens/VoltaCover1219/Verified/result.json)。

道・広場、建物際、川岸、畑などの子Blueprintへの展開は残っている。広い範囲の材質と加筆はLandscape、下草や小石の配置はPCGやLandscape Grassで扱う。石畳の縁や畦の継ぎ目は、既存の配置規則で整わない箇所に限ってWFCの適用を判断する。子ごとに再生成範囲を絞り、道路・建物・イベント・手修正の除外を共通入力にする。

## 市場と街道の家の壁材

家と店13軒に使う `/Game/Evs/Art/Morning/M_VillageStone` と `M_VillageBeam` は、建物の中心を基準に壁面の向きへ投影する。従来は一定方向へ投影していたため、特定方向の側壁で模様が線状に伸びていた。壁面の向きは5度刻みで扱い、同じ壁面で画像の模様が細かく揺れるのを抑える。石と梁は既存の色を使い、既存の法線テクスチャを追加して凹凸を出す。

石壁材 `M_VillageStone` の更新版は、城で照合済みの石材アトラスの平面部分だけを壁に投影し、輪郭や周囲の写り込みを避ける。旧版の壁材も `town_wall_materials.update` で更新できる。[石壁の前後比較](../../Work/Screens/TownStonePlane1218/Compare/)・[本体の照合](../../Work/Screens/TownStonePlane1218/Installed/result.json)。

家並みの再適用は既存の材質パスを読む。2点を地図と合わせて引き継ぐ。旧版から材質を再作成するには検証コピーで `town_wall_materials.update(unreal, 材質名)` を呼ぶ。元のIDと色・粗さを引き継ぎ、古い投影式を照合してから更新する。[同じ構図の比較](../../Work/Screens/TownWalls1218/CompareV4/)・[作成処理](town_wall_materials.py)。

家13軒の共通屋根 `/Game/Evs/Art/Morning/MorningGable` は、梁や板を結合した更新版を引き継ぐ。[gable.py](gable.py) で形を作り直す場合も重複面を除く結合を行う。元の寸法、材質スロットの順序、各アクターの当たりなしの設定を維持する。

## 市場と街道の建物の足元

家並みを戻してから、地表の適用・再生成に `-EvsTownFoundations` を付ける。建物の位置・向きと屋根の寸法を読み、舗装を除いたLandscapeに幅約0.6〜1.1mの土を置く。出入口を塞がないように各壁面の中央に幅3.2mの余白を取る。土の外縁は地表へなじませ、小石・クローバー・落ち葉はまとめて配置する。追加した装飾に当たりは付けない。

`Morning_TownFoundations` と `/Game/Evs/Art/Ground/M_EvsTownFoundations` を一緒に保存する。アクターが存在する場合は照合し、既存の配置を保持する。新規生成では建物ラベルをもとに同じ位置を選ぶ。再読込の照合にも `-EvsTownFoundations` を付ける。他の章に適用する場合は、家の位置・向き、外壁の寸法、出入口の余白、対象外の舗装をその章の家並みから渡せるように調整する。[実装](town_foundations.py)・[同じ視点での比較](../../Work/Screens/TownFoundations1218/CompareV2/)。

本体W1 `d5520227` を基準に、空のW1から作り直した検証コピーで地表6層と試験筆跡74点を照合した。壁際の土は13軒・794三角形、小物は197個で本体の配置記録と一致し、追加アクターの当たりは無効だった。`-EvsBakeShingleGrass` で道の小石と落ち葉も再適用し、二つの草タイプが地表材質につながっていることを別起動で確認した。ゲームモードで復元後の市場・川底・林・渡し場・城も撮影した。[復元の照合記録](../../Work/Scratch/TownRegen1218/restoration.json)・[ゲーム画面](../../Work/Screens/TownRegen1218/)・[再適用に使った引数](../../Work/Scratch/TownRegen1218/reapply-rebuild-args.json)・[再読込に使った引数](../../Work/Scratch/TownRegen1218/verify-rebuild-args.json)。

## 配置を編集できる状態での描画最適化

地表の重みと手塗り、PCGの入力、個別に配置したアクターは編集元として保持する。木立のように同じ素材を繰り返す箇所は、既存のインスタンス配置を使う。動かない物の静的設定は、既存の当たりや役割を確認して個別に決める。地形、当たり、物語に使う物と配置を一体のメッシュに置き換える作業は行わない。

元アクターの置き換えを伴うメッシュ統合は、配置と見た目を仕上げた後に判断する。必要な箇所は元の配置から描画用メッシュを作り直せる形にする。遠景の軽量化は、小さい区画で効果と見え方を調べてから広げる。性能の比較は同じゲーム起動の中で、同じ視点、経路、解像度を使い、開始時の状態に戻した計測も残す。[第1章の性能検証の要件](EnvironmentGoal.md#9-素材品質性能)。

## 植生品質を低くしたときの地表

プロジェクトの `Config/DefaultScalability.ini` で、植生品質LowのLandscape Grassの密度倍率を0から0.20にする。Landscape Paintと連動する小石・落ち葉・下草を低い品質でも残すための設定。Medium、High、Epic、Cinematicはエンジン既定の0.40、0.80、1.00、1.00を使う。通常のFoliageとPCGの密度設定はエンジンの既定値に従う。

本体W1 `ba5ee0d3` の川底・林床・道端をDX12・SM6のゲームモードで撮影した。設定前のLowは撮影地点付近にLandscape Grassの部品が0。設定後のLowは各地点で22部品、メッシュ13種類を検出し、すべての部品に当たりがないことを確認した。22は描画用の部品数で、草や石の個数とは異なる。川底の砂利と林床の植生を画像で確認した。比較した設定は植生品質の項目で、描画品質全体のプリセット、配布用ビルドでの性能、Cinematicの影・距離・撮影設定はこの試験の対象外。[変更前の画像と記録](../../Work/Screens/Chapter01Scalability1218/Baseline/)・[変更後の画像と記録](../../Work/Screens/Chapter01Scalability1218/Installed/)。

## 第1章の風と環境音

W1の市場口、川岸、上流の林に、距離で音量が変わる環境音を置く。市場口は話し声のざわめき、川岸と林は草木を抜ける風の音を使う。`/Game/Evs/Audio/Chapter01` に風・雑踏・左右の足音の音源と足音の距離設定を置く。音源は `sound_sources.py` で合成した暫定素材。既存の8方向の歩行アニメーションに `EvsChapter01Footsteps` トラックを追加し、足が着くタイミングで左右の音を出す。地面の材質による足音の切り替えは未実装。

上流の林のシダとクローバーは、専用材質で根元を固定し、葉先を揺らす。W1の再適用では音素材と専用材質を引き継いで `-EvsChapterAudio` を指定する。レベル上の環境音の位置を再適用し、専用材質を確認する。歩行通知はアニメーションに保存されている。空のW1から復元した地図17a4218aを別起動で開き、環境音3か所と歩行8方向の通知を照合した。ゲームのログでも市場の雑踏と川岸の風音の再生を確認した。[再生成記録](../../Work/Scratch/LatestW1Restore1218/completed.json)。[本体の反映記録](../../Work/Scratch/Chapter01Sound1218/installed.json)・[上流の林床のゲーム画面](../../Work/Screens/Chapter01Sound1218/InstalledVerify/)。

## 窯場の裏の高台

市場の開始位置から約127m先に見える高台（SLD-001655）は、地形の生成には残し、地表の崩土判定から外す。川の山崩れ SLD-001643 には従来の崩土を使う。高台は草地と既存のブナ・低木・シダを組み合わせる。会話地点の中心から9mは木立と低木の配置を空ける。高さ、既存の道、建物、川底、物語の判定、既存の当たりは維持する。

空のW1への初回適用では `-EvsMarketRiseGrove` を再適用と再読込に指定する。塗装記録の `market_rise_grove` が有効なら、ほかの木立と同じ手順で引き継ぐ。木の表示距離は160〜215mで、手前に来ると下草が表示される。道と川底の塗装をBrushで保存すると、小物を再計算する。[開始視点の反映前](../../Work/Screens/MarketRiseRefined1218/Before/Entry.png)・[反映後](../../Work/Screens/MarketRiseFinal1218/After/Entry.png)。

高台の手前斜面には `-EvsMarketRiseGround` で既存の低木、草、落ち葉、小石を追加できる。配置位置、種、間隔、低木の表示距離は `upper_grove.py` の `Grove` の設定を使う。道と川底、会話地点の9m以内、既存の配置除外と手で修正した地表は避ける。低木は145〜195m、細かい草や小石は26〜39mで表示を終える。保存した地図と、`market_rise_ground` を持つ塗装記録を対で引き継ぐ。空のレベルへ再適用するときも同じ塗装と除外に従う。候補地図では高台を別起動で照合済み。検証用のUEで標準Circle Brushを使い、草地を半径3.9m消去した。取り消しとやり直し、保存、別起動の順に確認し、草地の7点と配置1,438個、地表6層が一致した。本体には試験の筆跡を含めず、W1 `5615d1ec` と塗装記録 `036ba193` を対で反映した。空のW1から再生成した後も手編集の7点を全6層で保持し、高台の1,438個を別起動で照合した。消去前と比較するときは、再生成後の地表を基準に手編集7点の草地の重みを消去前に戻し、除外を解除して対照を作る。重みが0のままでは除外の有無にかかわらず配置されない。[再生成結果](../../Work/Scratch/MarketSlopeRegen1219/readback.json)。[消去と保存の記録](../../Work/Scratch/MarketSlopeBrush1219/brush.json)・[読み戻し](../../Work/Scratch/MarketSlopeBrush1219/reload.json)。[同じ構図での比較](../../Work/Screens/MarketSlopeGround1219/Compare/)・[保存候補](../../Work/Scratch/MarketSlopeGround1219/VerifiedCandidate/manifest.json)。

## 林縁の川岸と川底の境目

林縁の約50m四方で、川岸・川底・湿りの塗装値を読み、草、クローバー、落ち葉、小石を密度の異なる群落にする。道・建物の除外範囲と手塗りの地点は優先し、川底の中央部は砂利が見える量を残す。既存の5点の素材を再利用し、補助配置は当たりのない1アクターにまとめる。通常起動では保存済みの配置が表示される。

空のW1に初めて適用するときは、再適用と再読込に `-EvsRiverMargin` を指定する。既に `river_margin` がある塗装記録から復元するときは、その項目を引き継ぐ。標準ブラシの保存で区画内の重みや手塗りの範囲が変わった場合は、川岸の小物を作り直す。自動配置のアクターそのものを手編集した場合は保存・置換を止める。手で置く小物には別のアクターを使う。[前後3視点](../../Work/Screens/RiverMarginRefined1218/After/)・[本体のゲーム画面](../../Work/Screens/RiverMarginNormal1218/After/)。

## サイナス城下の畑と水田

畑の中心は X −1019、Y −2870、区画は12.8×8.8m。水田の中心は X −1003.7、Y −2874.1、区画は11.8×8.4m。作物の種類・丈・色は暫定。岸に水が引いた朝に、浅い水が畦の内側に残る見え方にした。既存の土と泥のQuixelテクスチャを使う。当たりを持たない美術用アクター2つで表し、地形の高さは維持する。

再適用には `-EvsVillageFields` を指定する。前の地図から作った塗装記録の `village_fields` が有効なら次の復元にも引き継がれる。畑の内側は草地層の自動生成値を落とし、手塗りの地点は塗装記録から戻す。道、川底、建物などの除外範囲に新しく重なった場合は停止する。標準ブラシで塗装を保存するときも、畑と水田の保存情報を引き継ぐ。

### 他の町で畑と水田を使う

町の地表を適用する `ground_area_editor.apply_town()` の `field_profile` に、町IDの `townId` と区画の配列 `plots` を渡す。各区画は固有の `id`、畑なら `Dry`・水田なら `Rice` を指定する `kind`、中心座標 `centerCm`、半幅と半奥行きの `halfCm`、作物配置の `seed` を持つ。`rowCm` と `plantCm` は列と株の間隔で、省略すると種類ごとの既定値を使う。座標と間隔の単位はcmとする。

設定は地域の塗装記録の `settlement_fields` に保存する。次の適用は同じ記録を `previous` に渡し、調整するときは新しい `field_profile` も渡す。再生成した地図へ復元する場合は `rebuilt=True` を渡す。道路・川底・建物の除外と区画内の高低差を施工前に確認し、畑と水田の周囲には低草と小石を置かない。保存済みの区画アクターの位置や形状を直接編集した場合は、設定の再適用を止める。ブラシの筆跡は地域の塗装記録で引き継ぐ。[町への適用処理](ground_area_editor.py)・[区画の生成](town_fields.py)。

### Blueprintで区画の位置と作物間隔を調整する

エディターのコンテンツブラウザで `/Game/Evs/Art/Procedural/Settlement/Fields` を開く。町の子Blueprintは `BP_SettlementFields` を継承し、クラスの既定値に町ID（`TownId`）と区画クラスの一覧（`PlotClasses`）を持つ。区画は `BP_SettlementFieldPlot` の子Blueprintで編集する。町の中心から北・東への距離、区画の半寸法、配置の種、列と株の間隔を指定できる。距離と間隔はcm。列・株間を0にすると畑・水田それぞれの既定値を使う。ヴォルタの構成は `BP_SettlementFields_Volta` と `Volta` フォルダーにある区画2点を参照できる。

適用時は町の子Blueprintのパスを `apply_town(field_blueprint=...)` に渡す。地域の塗装記録にはBlueprintのパスと、適用時に読み取った区画の値が入る。以後の通常更新は記録したパスから現在の設定を読み直す。空の地図への復元は記録時の値を使う。復元と同時に新しい値も適用する場合は、`field_blueprint` を明示する。数値を直接渡す `field_profile` も使える。設定用Blueprintはコンテンツから指定し、レベルへの配置は生成ツールが行う。[町のBlueprintを読む処理](settlement_blueprint.py)。

## 手塗りの補助配置（検証中）

### 道の小石と落ち葉

本体W1 `d7890e38` の地表材質は、`Trail` の塗装から踏み土に砂利の細かな凹凸と小石を付ける。森林・川岸の重みが混じる道の縁には落ち葉を足す。水が引いた川底では道用の小石を抑え、既存の川石の分布を使う。追加素材は当たりなし。新しい外部素材の取り込みはない。再生成の際は `-EvsBakeShingleGrass` と `GT_TrailStones`・`GT_TrailLitter` を引き継ぐ。検証用のブラシで道・川底・林地・川岸の塗装を保存すると、同じ引数で地表の配置データを焼き直す。着色前後で地表6層の重みと既存アクターの当たり設定を照合した。塗った道のゲーム表示を検証コピーで確認後、既存W1へ反映して3視点を撮影した。[ブラシで塗った道の描画](../../Work/Screens/TrailGround1218/Painted/)・[本体の低い視点](../../Work/Screens/TrailGround1218/Installed/Trail-1.00.png)・[反映記録](../../Work/Scratch/TrailGround1218/installed.json)。

### 道端の下草

本体W1 `7146838e` の `GT_TrailVerge` は、道の重みが弱まる場所で草地・林床・川岸の重みを参照し、既存の草、クローバー、小さいシダを出す。道の中心と川底では密度をゼロにする。葉のかたまりに濃淡を付け、表示の終点は23.7m。当たりは無効。追加の重みレイヤーは作らず、地表6層と既存アクターの当たり設定を照合した。

W1の再適用では `GT_TrailVerge` を引き継いで `-EvsBakeShingleGrass` を指定する。草タイプを初めて作る検証コピーでは `-EvsTrailVerge` を加える。道端の3種類の表示を本体のゲームで確認した。同じ本体を基準に空のW1から作り直し、試験筆跡74点・地表6層・道端の草タイプの接続を別のUE起動で照合した。[本体の前後比較](../../Work/Screens/TrailVerge1218/CompareCanopy/)・[本体への反映記録](../../Work/Scratch/TrailVerge1218/installed.json)・[空のW1からの復元](../../Work/Scratch/VergeBrush1218/restoration.json)。

再生成したW1では、道の重みを保って草地だけを標準のサークルブラシで29点消去し、取り消しとやり直しを確認した。「塗装と補助配置を保存」で草地だけの編集でも99区画の草マップを焼き直し、保存した筆跡と実際の地表データの一致を照合した。保存した地図をDX12・SM5のゲームで開き直し、消去した地点と周囲の下草を撮影した。消去の筆跡は検証コピーに保存した。[ブラシと保存の記録](../../Work/Scratch/VergeBrush1218/brush.json)・[別のゲーム起動での画面](../../Work/Screens/VergeBrush1218/)。

-EvsPaintDetails が有効な第1章の記録には、塗装の手修正のうち林地・川底を塗った点を brush_cells、配置禁止点を brush_exclude として保存する。地形更新時は配置禁止点を再計算する。標準ブラシの結果を読み取る処理は -EvsBrushPreview 付きの検証コピーで明示起動する。8×8点単位で補助配置を更新する。ゲーム側からの起動は不要。[操作と保存手順](README.md#標準ブラシに連動する補助配置検証用)。

レベルエディターの既存PCGは、256m区画の植生を生成して地図に保存する。第1章全域の復元・再読込に `-EvsPcgGroundcover` を加えると、このPCG出力の樹木位置とLandscapeの合成済み塗装から、低い草・シダ・落ち葉・低木を再計算する。道・川底・建物の除外範囲、および既に手を入れた川岸と市場は避ける。追加した林床は64m区画ごとにまとめ、当たりを付けない。各個体の抽選は樹木の位置から決める。

プレイ中の配置は保存済みの地図を使う。標準ブラシの操作中は補助配置とPCGの樹木に由来する林床の一時表示が追従し、検証用の保存操作で林床の配置も地図に書き込む。地図と一緒に退避する塗装記録に、この林床を使うことを記録し、再生成時も引き継ぐ。生成済みの林床を個別に動かした場合は、上書きを避けるため検証用の保存・再生成を止める。別の章に適用するときは、地形の重みと除外マスクを同じ格子で用意し、その章の手配置を避ける範囲を渡す。既存のPCGグラフ内へ塗装値を戻す処理は未実装。ダンジョンのWFCは従来の配置経路を使う。[既存PCGの植生生成規則](../../仕様書/実装仕様/M1_レベルエディター/03_生成規則.md)。
