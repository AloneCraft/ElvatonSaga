# 場所の画を撮る

ゲームの世界の決めた場所を、空のカメラから撮る。画面は出ない。約 2 分で 8 枚。レベルを直した後の見比べに使う。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File Tools\PlaceShots\run.ps1
```

- 出力：`Work/Screens/Places/<名前>.png`（1600×900）。記録：`Work/Logs/place_shots.log`。`EVS_PLACE_ERROR` が無く、`EVS_PLACE_DONE` が出れば終わり。
- 場所の表は `w1.json`。別の表を使うときは、1 つ目の引数に渡す。項目の意味は `ue_place_shots.py` の頭に書いてある。
- 題名の画面のまま撮るので、町の人は見えるが、物語は進まない。
