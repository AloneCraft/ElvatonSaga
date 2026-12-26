---
spec_id: EVS-SPEC-001422
display_id: 20.03.01.01
title: 対象GPUと画質の記録
project: ELVATON SAGA（エルヴァトンサーガ）
parent_id: EVS-SPEC-000753
depth: 4
revision: '1.0'
updated_at: '2026-12-03'
structure_status: 利用者の階層追加指示を反映
content_status: 具体場面・受入条件（DEC-475）
implementation_status: 未確認
verification_status: ゲーム実装未検証
child_ids: []
related_ids: []
decision_ids: []
---

# 20.03.01.01 対象GPUと画質の記録

[20.03 GPU使用量](../概要.md) ／ [20.03.01 計測条件と対象GPU](../01_計測条件と対象GPU.md)

## 具体場面

人数とカメラを固定した戦場で描画品質だけを変えて計測する。

この場面で確認する点は「対象GPUと画質の記録」。適用する決定と対象範囲は、[20.03.01 計測条件と対象GPU](../01_計測条件と対象GPU.md) とその上位仕様を参照する。

## 親仕様から引き継ぐ受入条件

採らないと決めた機能の条件は使わない（DEC-475）。チェック欄は未実施を表す。

- [ ] 結果から対象GPUと描画条件を特定でき、同じ条件で再計測できる。
- [ ] 画面同期による待機と描画処理の負荷を混同せず、比較条件として示せる。
