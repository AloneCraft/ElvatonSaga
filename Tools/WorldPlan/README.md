# 世界の地図を作る台本

`powershell -File Tools/WorldPlan/run.ps1` で、`WorldData/W2` と、仕様書の地図の画像 2 枚を作り直す。W2 は上書きされる。

| 物 | 場所 |
|---|---|
| 元の地図の画像 | `仕様書/Webからダウンロード/北オフェーリア.jpg` |
| 右下の地形の元 | `WorldData/W1/terrain_mask.evsmask` |
| 手で決めた名前・場所・線 | `data/` |
| 北の町・道・洞窟・敵・宝箱・峠・浅瀬の値 | `data/w2_north.json`（`make_w2.py` が読む。`no` は番号で、一度決めたら変えない） |
| 途中の出力（消してよい） | `Work/WorldPlan/` |

- `wrap_edge.py` は、右端で切れる陸の続きを左端に作る（DEC-477）。
- `terrain_warp.py` は、ゲームが地形の表をゆがめて読む式の写し。`make_w2.py` は、これで北のゆがみを打ち消した表を書く（DEC-466）。起伏のノイズの原点は `terrain.json` の `noiseOriginM` で、南が W1 と同じ地形になる値を書く（DEC-467）。C++ の式や既定値を変えたら、ここも直す。
- `check_north.py` は、北の地形の確かめ。
- `check_w2.py` は、出来た W2 のデータの確かめ。`python Tools/WorldPlan/check_w2.py` で流し、誤りがあれば 1 で終わる。
