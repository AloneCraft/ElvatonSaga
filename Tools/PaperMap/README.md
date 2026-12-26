# 紙の地図を描く

世界のデータから、古い紙に描いた地図を作る台本（DEC-450）。ふだんはエディターの「紙の地図を焼く」がこれを呼ぶ。

```
python -X utf8 Tools/PaperMap/make.py W1
python -X utf8 Tools/PaperMap/make.py W2 --width 2048 --print-width 0
```

- 要る物：Python 3、Microsoft Edge、`ExternalFonts/YujiBoku-Regular.ttf`。ネットワークは使わない。
- 出る場所：`Work/PaperMap/<世界 ID>/`（`--out` で変えられる）。横 4096 で 1 枚 1 分ほど。

| ファイル | 中身 |
|---|---|
| `clean.png` | 汚れの無い絵。手で描き足すときの元 |
| `stain.png` | しみ・はげ・破れの縁の色と、その濃さ（透明度） |
| `relief.png` | 赤・緑＝紙の面の向き（中間が平ら、右と下が正）、青＝明るさ÷1.1、透明度＝紙がある所 |
| `print.png` | 全部を重ねた印刷用の絵 |
| `info.json` | 地図の枠・折り目・題・町の場所など |

- 地形の分類は、ゲームの地形と同じ「ゆがめた位置」で読む（`make.py` の `warped`。DEC-121・494）。C++ の `FEvsMaskTerrain::WarpPoint` を変えたら、ここも直す。
- 描く中身は `draw.js`。南と世界で違う所は `pick(南, 世界)` で選ぶ。長さは横 2400 の紙の上の値で書くので、`--width` を変えても絵は同じ。
- 重ねる式は、`draw.js` の `compose` と、エディターの `EvsPaperMapMaterial.cpp` の 2 か所にある。片方を変えたら、もう片方も同じにする。
- 材質 `M_PaperMap` は、無いときだけ作る。式を変えたら、エディターで `M_PaperMap` を消してから焼く（消さないと前の式のまま）。
- 乱数の順番を変えると、山や木の並びが変わる。足すときは終わりに足す。
- 町の名前は `GameData/towns.json` の `displayName`。終わりの「城下」は取る。

## 雪の土地

世界のデータの地形の分類には雪が無い（平地になっている）。W2 の雪は `W2_snow.txt` に持つ。
W2 の地形を作り直したら、`Tools/WorldPlan` が出す雪のある分類から作り直す。

```
python -X utf8 Tools/PaperMap/make.py W2 --make-snow Work/WorldPlan/world_plan_mask.raw
```
