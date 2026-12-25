---
spec_id: EVS-SPEC-001424
display_id: 20.03.03.01
title: GPU時間と使用率の対応
project: ELVATON SAGA（エルヴァトンサーガ）
parent_id: EVS-SPEC-000755
depth: 4
revision: '1.0'
updated_at: '2026-12-03'
structure_status: 利用者の階層追加指示を反映
content_status: 具体場面・受入条件（DEC-447）
implementation_status: 未確認
verification_status: ゲーム実装未検証
child_ids: []
related_ids: []
decision_ids: []
---

# 20.03.03.01 GPU時間と使用率の対応

[20.03 GPU使用量](../概要.md) ／ [20.03.03 GPU時間・使用率の検証](../03_GPU時間・使用率の検証.md)

## 具体場面

人数とカメラを固定した戦場で描画品質だけを変えて計測する。

この場面で確認する点は「GPU時間と使用率の対応」。適用する決定と対象範囲は、[20.03.03 GPU時間・使用率の検証](../03_GPU時間・使用率の検証.md) とその上位仕様を参照する。

## 親仕様から引き継ぐ受入条件

採らないと決めた機能の条件は使わない（DEC-447）。チェック欄は未実施を表す。

- [ ] 遅延したGPU結果を元の描画へ結び付け、誤ったフレームの原因として扱わない。
- [ ] 採用基準に対する合否と、GPU以外の待機が支配する条件を分けて報告できる。
