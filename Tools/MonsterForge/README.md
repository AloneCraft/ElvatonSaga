# MonsterForge

敵の専用モデルを作る道具。元の形は「モンスター図鑑」のドット絵で、手作業のモデルは無い。直すときは、ここのコードを変えて書き出し直す。

| 敵 | 作り | 元になるファイル |
|---|---|---|
| エルダ（`mon_r092`） | 骨付きモデルと 5 つの動き。髪・骨の首・動きはコードで作る。顔だけ `仕様書/Webからダウンロード/エッダ.glb` を使う | `Edda*.cs` |
| イド（`mon_r010`） | Niagara の煙。光るのは目と口だけ。コードは、煙が湧く線と面、目・口・牙を作る。食らいは、Niagara の変数 `Hurt` で煙を散らし、押される動きを `EvsCreatureVisuals.cpp` で出す | `Ido.cs`・`ue_ido_niagara.py` |
| アイレスワーム（`mon_001`） | 骨付きモデルと 5 つの動き（待機・移動・攻撃・食らい・倒れる）。形も模様も動きも、すべてコードで作る | `EyelessWorm.cs` |
| アッピルッダ（`mon_003`。図鑑の表記は「アッピルダ」） | 同上。血を吸ってふくれた大ヒル | `Appirudda.cs` |

| フレイア（`mon_028`） | 顔は骨付きモデルと 5 つの動き。炎の髪・火の粉・吐く火は Niagara（`NS_Freya`）で、顔の骨に付く | `Freya.cs`・`ue_freya_niagara.py` |
| エレメンタル（`mon_019`） | 超立方体。16 個の角が骨で、四次元の回転を三次元へ映した位置へ動かす。動きは 5 つと、荷電粒子砲（`AS_Elemental_Beam`）。光線は Niagara（`NS_Elemental`） | `Elemental.cs`・`Checks.cs`・`ue_elemental.py` |
| 図鑑と、ドット絵のあるボスの残り全部 | 骨付きモデルと 5 つの動き。形も模様も動きも、すべてコードで作る | 敵ごとに 1 ファイル（`Golem.cs`・`Alanas.cs` など） |

どの敵がどのモデルを使うかは [`Tools/monster_models.json`](../monster_models.json) にある（番号 → モデルの場所・高さ・大きさの倍率）。

## 次の敵を足す

1. [KIT.md](KIT.md) を読む。共通の土台は `Kit/` にあり、骸骨・四つ足・虫の脚・蛇・衣・翼・触手・塊の型がある（`KIT_*.md`）。
2. `名前.cs` を 1 つ書く。`public static class 名前 { public static Creature Make(int size) }` の形なら、名簿（`Creature.All`）へ自動で入る。
3. 実物の大きさ（m）で作り、`monster_models.json` の倍率は 1.0 にする。
4. `check 名前` で、三角形の数・骨の数・床への沈み・布の裏返りを確かめる。

よく使う部品：

| ファイル | 中身 |
|---|---|
| `Kit/Folk.cs` | 筋肉のある体・手・足・男の顔・よろい・背中の翼 |
| `Kit/Lady.cs` | 整った女の顔 |
| `Kit/Gown.cs` | 衣を着た人型をまとめて組む（骨・胴・袖・手・足の動き） |
| `Kit/Hovering.cs` | 宙に浮く頭や仮面の動き |
| `Kit/Maws.cs` | 獣と竜の頭 |
| `Kit/Quick.cs` | 棒・溝・表面の点を調べる小道具 |
| `Kit/Crumble.cs` | ばらばらに崩れる倒れ方 |

## 体に付ける Niagara

`…/名前/Meshes/SK_名前` の隣に `…/名前/NS_名前` を置くと、ゲームが `body` の骨に付ける（`EvsCreatureVisuals.cpp`）。原点と向きはモデルと同じにする。渡す値は `User.Fury`（攻撃 0〜1）・`User.Hurt`（食らい 0〜1）・`User.Fade`（倒れた後 1→0）。動きに `AS_名前_Beam` がある敵（エレメンタルだけ）には、`User.Charge`（溜め 0→1）と `User.Beam`（光線の強さ 0〜1）も渡す。

`2エッダPBR.glb` は使えない。荒さの画像が入っておらず、書き出しで止まる。

## 手順

1. 形を書き出す。Visual Studio か VS Code でこのフォルダーを開き、F5 を押す。どれを動かすかは起動の一覧で選ぶ。出力は `Work/MonsterForge/out/` に入る。
2. UE のエディターで取り込む。イドだけは NiagaraToolsets プラグインが要る。Python から次の順に呼ぶ。
   - 骨付きモデルの敵（イドとエルダを除く全部）：`ue_import.creature(出力の場所, 名前)` → `ue_materials.build_creature(名前)` → 遠くで使う軽い形を `regenerate_lod(モデル, 4)` で作る。名前は `.cs` のファイル名
   - フレイア：上の手順の後に、`ue_freya_niagara.flame_material()` → `ue_freya_niagara.build()` → 待つ → `ue_freya_niagara.finish()` → 待って保存する。材質がイドの煙の画像を使うので、イドを先に取り込む
   - エレメンタル：`ue_elemental.load(出力の場所)` → `ue_elemental.build()` → 待つ → `ue_elemental.finish()` → 待って保存する。材質も `load` が作る。`ue_import.creature` は使わない。イドの煙の画像を使うので、イドを先に取り込む。溜め・照射・戻りの長さは、`Elemental.cs` と C++ の `EvsCombat::ParticleBeam` で同じにする
   - エルダ：`ue_import.elda(出力の場所)` → `ue_materials.build_elda()` → 遠くで使う軽い形を `regenerate_lod(モデル, 4)` で作る
   - イド：`ue_import.ido(出力の場所)` → `ue_materials.build_ido()` → `ue_ido_niagara.build()` → **計算の組み立てが終わるのを待つ** → `ue_ido_niagara.finish()` → もう一度待って保存する
3. ゲームでの表示は `GameData/unit_types.json` の `visualModel` と `visualModelHeightM` で決まる。値は `Tools/monster_models.json` に書き、`python Tools/import_monsters.py --models` で写す。

## 形と動きの確かめ方

UE を開かずに、画像で確かめられる。名前は `.cs` のファイル名。

| 命令 | 出るもの |
|---|---|
| `dots 名前 出力.png 視点 元の絵.png 左上のマス 横と縦のマスの数` | 元のドット絵・同じ粗さにした絵・そのままの絵を横に並べた 1 枚 |
| `look 名前 出力.png 視点…` | 止まった形 |
| `pose 名前 出力.png 視点 Attack:*8` | 動きを 8 こまに分けて並べた 1 枚 |

動きの名前は `AS_名前_Idle`・`Walk`・`Attack`・`Hurt`・`Death`。`Hurt`（食らい）は無くてもよい。無い敵は、攻撃を受けても動きが変わらない。攻撃は 0.2 秒目から流すので、当たる瞬間を 0.35〜0.4 秒目に置く。

`finish()` を省くと、最後に足した部品（目と口の炎）が古い計算のまま残り、足元に固まる。

`build()` は、エディターを起動した直後の 1 回目に、部品が欠けることがある（理由は不明）。欠けた `NS_Ido` をゲームで読むと、読み込みの途中でゲームが落ちる。`finish()` は始めに `check()` で確かめ、欠けていれば止まる。止まったら `build()` からやり直す。保存したものを `check()` に通すまで、本体の `Content` へ入れない。
