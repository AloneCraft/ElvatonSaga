# 大きいソース 2 つを役割ごとに分ける

## 背景

利用者の依頼（2026-12-22）「現在までの設計、実装の矛盾直して、リファクタリングして」。利用者は、封印の戦いの枝を取り込んで記録と作りをそろえたあと、大きいファイルを分ける進め方を選んだ。

## 現状の観察

- `Source/ElvatonSaga/Private/EvsGameFramework.cpp` は 9,811 行。6 つのクラス（`AEvsTalker`・`AEvsServicePoint`・`AEvsChest`・`AEvsPlayerCharacter`・`AEvsPlayerController`・`AEvsHUD`・`AEvsGameMode`）が 1 つに入っている。`AEvsGameMode` だけで 5,400 行を超える。
- `Source/ElvatonSaga/Private/EvsGameRules.cpp` は 4,507 行。持ち物・名簿・クエスト・保存・会話・行動・画面・移動の魔法など、互いに独立した名前空間が 1 つに入っている。
- ファイルの中だけで使う補助は、`EvsGameFramework.cpp` に 11 個ある。2 か所以上の分け先で使うのは `GetGameSubsystem`・`EvsDialogueNow`・`FindMemberUnitId`・`ScatterOffset`・`PotionItemId` だけ。
- 手を入れる人（Claude と Codex）が同じファイルに当たりやすい。2026-12-22 の取り込みでも、合わせる作業はこの 2 つに集まった。

## 過去設計から引き継ぐ仕様

- `docs/refactoring-designs/` の過去の設計は無い（この文書が最初）。
- ルールの計算はゲームの世界に触れない関数にし、世界に触れる処理はゲームモードに置く（[開発方針](../../仕様書/実装仕様/開発方針.md)）。この分け方は変えない。
- ソースの決まり（`Tools/check_source.py`）を守る。

## 目的

- 1 つの役割を直すときに、開くファイルが 1 つで済むようにする。
- 1 つのファイルを、およそ 1,300 行以下にする。

## 非目的

- 動きの変更。関数の中身・名前・引数は変えない。
- `Public/` のヘッダーの分割（読み込む側の変更が広がるため）。
- 試験・データ・`EvsPlayTest.cpp`・`EvsHudWidget.cpp` の分割。

## 提案設計

関数の定義を、そのまま別の `.cpp` へ移す。C++ のクラスの宣言は変えない。

`EvsGameFramework.cpp` から：

| ファイル | 中身 |
|---|---|
| `EvsGameFrameworkInternal.h` | 共通の `#include` と、2 か所以上で使う補助 |
| `EvsWorldObjects.cpp` | 話せる人・施設の目印・宝箱 |
| `EvsPlayerCharacter.cpp` | 主人公の体 |
| `EvsPlayerController.cpp` | 操作の登録・画面の選び |
| `EvsPlayerControllerPointer.cpp` | コントローラーとマウスで指す・選ぶ |
| `EvsPlayerControllerActions.cpp` | キーごとの行い（調べる・号令・メニュー） |
| `EvsPlayerControllerTools.cpp` | 確認用の画面・開発用の地図・行動の編集 |
| `EvsGameFramework.cpp` | 画面の描き（`AEvsHUD`）と、ゲームモードの始まり・人の出し入れ・はじめから |
| `EvsGameModeTalk.cpp` | 会話・イベント・章・クエスト |
| `EvsGameModeStory.cpp` | 封印の戦い・章の敵・場面のカメラ |
| `EvsGameModeServices.cpp` | 宿・店・ギルド・まきものを覚える・維持費・記録 |
| `EvsGameModeParty.cpp` | 号令・組・役割・装備・行動プログラム |
| `EvsGameModeItems.cpp` | 戦闘のコマンド・たま・薬・持ち物を使う |
| `EvsGameModeTravel.cpp` | 場所の種類・笛・フライ・ステップ・スルー |
| `EvsGameModeDungeon.cpp` | ダンジョン・仕掛け・特別な地形 |
| `EvsGameModeVerify.cpp` | 検証用の撮影と測定（`-EvsShot…`・`-EvsBench…`） |

`EvsGameRules.cpp` から（どれも世界に触れない計算）：

| ファイル | 中身 |
|---|---|
| `EvsGameRules.cpp` | 持ち物・入力・宝箱・成長・クエスト・保存・設定・人の生成・敵と宝箱の出どころ・影 |
| `EvsRulesItems.cpp` | 装備・施設・たま・札・巻物・いずみ・階級 |
| `EvsRulesTalk.cpp` | 会話の窓と会話 |
| `EvsRulesBehavior.cpp` | 行動の編集 |
| `EvsRulesScreen.cpp` | 時刻と天気・画面の流れ |
| `EvsRulesParty.cpp` | 部隊・号令・役割・仲間の画面の並び |
| `EvsRulesTravel.cpp` | 移動の魔法 |

補助は名前の付いた名前空間 `EvsGameInternal` に置く。UE は複数の `.cpp` をまとめて組み立てることがあり、無名の名前空間に同じ名前があると、ぶつかるため。

## 影響範囲

- 変わるのは `Private/` の `.cpp` だけ。`Public/`・試験・データ・保存の形は変わらない。
- 手引きの行番号（`EvsGameFramework.cpp` 〇〇行付近）は古くなる。関数名は変わらないので、関数名で探す。手引き 00 に分け先を書く。

## 移行手順

1. 食い違いの直しを入れた状態で、組み立てと全部の試験を通す（比べる元）。
2. 道具 `Work/Scratch/split_source.py` で、関数を 1 つずつ切り出して並べ替える。切り出した物を全部合わせると、元のファイルと同じ行の集まりになることを、道具が確かめる。
3. 新しい `.cpp` を足した直後は `Tools/build.bat -NoUBTMakefiles` で組み立てる（前の一覧が使い回され、新しいファイルが入らないことがあるため）。
4. 組み立てて、全部の試験をやり直す。件数と結果が 1 と同じことを確かめる。

戻し方：`Work/Backup/2026-12-22_refactor/` に、分ける前の 2 ファイルを置く。

## テスト計画

- 組み立てが通る。新しい警告が無い。
- `Tools/test.bat Evs.` の件数と合否が、分ける前と同じ。
- `Tools/shotscreens.bat` の画面が、分ける前と同じ。

## リスクと対策

| リスク | 対策 |
|---|---|
| 移し忘れ・重複 | 道具が行の集まりを照らす。残れば組み立てで止まる |
| 補助の名前がぶつかる | 名前の付いた名前空間に置く |
| Codex の未反映の編集とぶつかる | 連絡ファイルに書く。関数の中身は変えないので、名前で当て直せる |

## 未決事項

- [ ] `EvsHudWidget.cpp`（約 2,200 行）と `EvsPlayTest.cpp`（約 3,600 行）を分けるか。今回は触らない。

## 合意状態

- 実施済み（2026-12-22）。試験 432 件は、分ける前と後で顔ぶれも合否も同じ。
- 利用者は、取り込みのあとに大きいファイルを分ける進め方を選んだ（2026-12-22）。分け先の名前と境目は Claude が決めた。
