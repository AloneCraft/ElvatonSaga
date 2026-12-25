# 世界の地図を作る台本

`powershell -File Tools/WorldPlan/run.ps1` で、`WorldData/W2` と、仕様書の地図の画像 2 枚を作り直す。W2 は上書きされる。

| 物 | 場所 |
|---|---|
| 元の地図の画像 | `仕様書/Webからダウンロード/北オフェーリア.jpg` |
| 右下の地形の元 | `WorldData/W1/terrain_mask.evsmask` |
| 手で決めた名前・場所・線 | `data/` |
| 途中の出力（消してよい） | `Work/WorldPlan/` |

`wrap_edge.py` は、右端で切れる陸の続きを左端に作る（DEC-449）。
`check_north.py` は、北の地形の確かめ。
