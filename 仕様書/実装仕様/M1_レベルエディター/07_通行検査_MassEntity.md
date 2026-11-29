# M1-07 通行検査（MassEntity）

生成した町・街道・橋・屋内を、多数の仲間が実際に通れるかを調べる（22.14.02、DEC-016、DEC-031）。
あわせて、M2 以降で使う MassEntity の土台（人物を Entity として持ち、Processor で動かす形）を最小限で作る。

## 何を調べるか

100人が一団で「町A の広場 → 街道と橋 → 町B の広場 → 街道と橋 → 町C の広場」と進み、最後に先頭の10人が町C の宿の屋内へ入る。
これで、門・橋・狭い街路・扉の4種類の狭い場所を通す。

## 人物（Entity）の定義

| 項目 | 値 |
|---|---|
| 人数 | 100（設定で 10〜300 に変えられる） |
| 体の大きさ | 半径 0.4m、高さ 1.8m |
| 速さ | 最大 4.5m/s、加速度 8m/s² |
| 見た目 | カプセルの静的メッシュ。インスタンス描画（`MassRepresentation` の静的メッシュ表示）。アクターは作らない |
| 衝突 | 物理衝突は持たない。互いの回避は Mass の回避処理で行う |

### 構成（Mass の Entity Config）

`Content/Evs/Mass/DA_EvsWalker`（`UMassEntityConfigAsset`）に次の Trait を付ける。

| Trait（クラス名） | 出どころ | 用途 |
|---|---|---|
| `UMassMovementTrait` | MassGameplay（`MassMovement`） | 速度と位置の更新 |
| `UMassSteeringTrait` | MassAI（`MassNavigation`） | 目標点へ向かう力 |
| `UMassObstacleAvoidanceTrait` | MassAI（`MassNavigation`） | 人どうしの回避 |
| `UMassSmoothOrientationTrait` | MassAI（`MassNavigation`） | 向きをなめらかに変える |
| `UMassMovableVisualizationTrait` | MassGameplay（`MassRepresentation`） | カプセルのインスタンス描画 |
| `UMassLODCollectorTrait` | MassGameplay（`MassLOD`） | 描画の距離段階 |
| `UEvsWalkerTrait`（自作） | `EvsMass` | 下の自作 Fragment を付ける |

> **いまの実装（DEC-139）**：この表の Trait は使わない。DEC-071 のとおり、自作の Fragment と Processor（下の表）だけで動かす。`DA_EvsWalker` の資産も作らない。Processor は自動では動かさず、`UEvsPathSubsystem::Step` が決まった順に呼ぶ（エディターの世界で画面なしに動かすため）。PIE で見せるときの人物の見た目は、エンジンの円柱のインスタンス描画で代える（DEC-148）。

上の6つは UE 5.8.4 のソースに存在することを確認した（2026-11-27）。`UMassNavMeshNavigationTrait`（MassAI）も存在するが、M1 では使わず、経路は自作の `UEvsPathFollowProcessor` で追う。理由は、M2 の戦闘で経路以外の移動（隊列・接敵・退避）を同じ仕組みへ足せるようにするためである。

### 自作の Fragment と Processor（`EvsMass`）

| 名前 | 種類 | 内容 |
|---|---|---|
| `FEvsPersonIdFragment` | Fragment | 人物の通し番号（保存や物語で使う人物ID の代わり。M1 は 0〜99） |
| `FEvsPathFragment` | Fragment | 経路の番号、いま向かっている経路点の番号、目的地の種類 |
| `FEvsPassageStatsFragment` | Fragment | 出発時刻、進んだ距離、止まっている連続時間、最長の停止時間、到着時刻 |
| `FEvsWalkerTag` | Tag | 通行検査の人物であることの印 |
| `UEvsPathSubsystem` | World Subsystem | 経路の点列を番号で預かる（Fragment に可変長の配列を持たせない） |
| `UEvsPathFollowProcessor` | Processor | 経路点に近づいたら次の点へ進め、`FMassMoveTargetFragment` に目標を書く。Steering より前に実行する |
| `UEvsGroundSnapProcessor` | Processor | Z をナビメッシュの面へ合わせる（`UNavigationSystemV1::ProjectPointToNavigation`、探す範囲は上下 2m）。地面・橋・床のどれでも正しい高さになる。Movement の後に実行する。面が見つからない人は前の Z を保ち、その回数を集計に残す |
| `UEvsPassageStatsProcessor` | Processor | 速さ 0.2m/s 未満が続いた時間を数え、到着を記録する |

守ること：

- Processor は Fragment だけを読み書きする。アクターやコンポーネントを探さない。
- 人物の同一性は `FEvsPersonIdFragment` で追う。Entity のハンドルを保存や報告の ID に使わない（22.16.01、19.02.02）。
- 経路の要求は `UEvsPathSubsystem` が受け、1フレームあたり最大 20 件まで `UNavigationSystemV1::FindPathSync` で解く。
- **ナビメッシュに問い合わせる処理は、必ずゲームスレッドで行う。** Mass の Processor は標準では別スレッドで動くので、`UEvsGroundSnapProcessor` は `bRequiresGameThreadExecution = true` にする。`UEvsPathFollowProcessor` と `UEvsPassageStatsProcessor` は Fragment と `UEvsPathSubsystem` の読み取りだけにし、別スレッドで動かしてよい（`UEvsPathSubsystem` の経路の表は、検査の開始前に作り終え、検査中は書き換えない）。
- 経路が長いので、[06 の「経路探索の上限」](06_UEへの反映.md)の設定を前提にする。

## 経路

1. 出発の並び：町A の広場の中心に、10 × 10、間隔 1.2m。広場に収まらなければ間隔を保って街路へ伸ばす。
2. 各人の経路は、UE のナビメッシュで「出発点 → 町B の広場の中心 → 町C の広場の中心」を解く。先頭の10人（番号 0〜9）は、さらに「→ 町C の宿（建物ID の最も小さい宿）の扉の内側の基準点から奥へ 2m」を足す。
3. 目的地では、広場の中に 1.2m 間隔の格子で待機位置を割り当てる（番号順）。屋内の10人は部屋の中に 1.0m 間隔で割り当てる。
4. 経路点は、6m を超える区間だけ 4m おきに割って足す。ナビメッシュの経路の角の点は落とさない（角を落とすと、次の点が壁の向こうへ出る。DEC-139）。経路点への到達判定は水平距離 1.0m 以内（最後の点は 0.5m 以内）、かつ高さの差 1.5m 以内（橋の上の点の真下で着いたとみなさないため）。
   - 4 秒で 1m 進まない人は、今の位置から行き先まで経路を引き直す。町 B をまだ通っていない人は、町 B を経て引き直す。
   - 待機位置は、格子の候補のうちナビメッシュの上にある点だけを、中心から近い順に番号順で割り当てる。
5. 部分経路しか得られない人がいたら、その時点で「到達不能」として記録し、検査を不合格にする。

## 合格の条件

| 番号 | 条件 |
|---|---|
| PAS-1 | 100人すべてが自分の目的地に到着する |
| PAS-2 | どの人も、止まっている連続時間（速さ 0.2m/s 未満）が 15 秒を超えない。ただし目的地に着いた後は数えない |
| PAS-3 | 最後の人の到着までの時間が `2.0 × (最長の経路の長さ ÷ 4.5m/s) + 30 秒` 以内 |
| PAS-4 | 検査中の平均フレーム時間が 16.7ms 以下（60fps 以上）。最悪の1%のフレームの平均が 33.3ms 以下 |
| PAS-5 | 検査中に、Mass の Processor からエラーや確保失敗のログが出ない |

- PAS-4 は基準機（RTX 4060 Ti）・1920×1080・エディターの「新しいウィンドウで実行（PIE）」・画質は初期設定で測る。通行検査は戦闘より軽いので、基準は 60fps のままとする（戦闘の基準は DEC-064）。画面なしの実行で測った値は参考とし、合否に使わない。
- 不合格のときは、条件ごとに「誰が・どこで・何秒」を報告に出す。

## 出力

`Work/Passage/<世界ID>_<日時>.json` に次を書く。

- 設定（人数・速さ・世界ID・計画ハッシュ）
- 各人の経路の長さ・到着時刻・最長の停止時間・最長の停止位置
- 停止が 5 秒を超えた場所の一覧（位置・人数・最長時間）。狭すぎる場所の候補になる
- 橋・門・扉を通過した人数と、通過にかかった時間（最初の人から最後の人まで）
- フレーム時間の平均・最悪1%・最大
- PAS-1〜5 の合否

専用タブの「通行検査」ボタンで実行でき、終わると検査結果の一覧に要約が出る。停止が長かった場所は、行を選ぶと視点が移る。

## 実行のしかた

- 手動：専用タブの「通行検査」。PIE を始め、終わったら自動で止める。
- 自動：試験 `EvsGpu.Mass.Passage.T1`（地形を書くので GPU の試験。T1 を反映し、ナビメッシュを組み立ててから歩かせる。`AEvsPassageTest` は作らない。DEC-139）。
- 制限時間は PAS-3 の上限 + 60 秒。超えたら不合格で止める。
- T1 の全行程は約 4km で、歩くだけで 15 分ほどかかる。開発中の確認用に、短い試験 `EvsGpu.Mass.Passage.Short` も作る：町B の広場 → 門 → 最寄りの橋を渡って 100m 先、の1区間だけを100人で歩く（門・街路・橋を通る）。合否の条件は同じ。**受入に使うのは全行程の `EvsGpu.Mass.Passage.T1` である。** 画面なしで 0.1 秒ずつ計算するので、全行程（約 13 分ぶん）も十数秒で終わる。
- **いまの実装（DEC-139・148）**：専用タブには 2 つのボタンがある。「通行検査」は、PIE を使わず、開いているレベルでナビメッシュを組み立てて画面なしで一気に計算する。「通行検査を PIE で見る」は、新しい窓（1920×1080）で PIE を始め、毎フレーム人を進めて円柱で描き、フレーム時間（PAS-4）を測る。全員が着くか制限時間を超えたら PIE を自動で止める。どちらも同じ判定の部品（`FEvsPassageRun`）を使う。
- 検査中の視点は自由に動かせるカメラ（`ADefaultPawn`）とし、開始時に出発地点の上空 60m から見下ろす位置へ置く。PIE の間だけゲームモードを `AGameModeBase` に差し替えて、その初期の視点を使う（DEC-148。`AEvsGameMode` は使わない）。

## 狭い場所が見つかったとき

通行検査は**地形や建物を自動で直さない**。報告するだけである。対処は次のどちらかを利用者が選ぶ（22.14.02）。

- 空間を直す：街路の幅・扉の幅・橋の幅など、[03 の定数表](03_生成規則.md)や町の設定を変える。
- 動き方で直す：隊列や追従の規則で対処する。これは 06 章（パーティー）の課題として M2 へ渡す。
