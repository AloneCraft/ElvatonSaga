---
spec_id: EVS-SPEC-001425
display_id: 20.04.01.01
title: 対象CPUと並列度
project: ELVATON SAGA（エルヴァトンサーガ）
parent_id: EVS-SPEC-000757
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

# 20.04.01.01 対象CPUと並列度

[20.04 CPU使用量](../概要.md) ／ [20.04.01 計測条件と対象CPU](../01_計測条件と対象CPU.md)

## 具体場面

敵味方を増やし、CPU時間と人物処理のどこに変化が出るか測る。

この場面で確認する点は「対象CPUと並列度」。適用する決定と対象範囲は、[20.04.01 計測条件と対象CPU](../01_計測条件と対象CPU.md) とその上位仕様を参照する。

## 親仕様から引き継ぐ受入条件

採らないと決めた機能の条件は使わない（DEC-447）。チェック欄は未実施を表す。

- [ ] 記録から使用機材と並列設定を再現でき、開発用機能の有効状態を判別できる。
- [ ] 同じ入力と人物条件で実行し、処理数の差が比較結果に混入していない。
