---
spec_id: EVS-SPEC-001214
display_id: 12.04.02.01
title: 消耗したHPとMP
project: ELVATON SAGA（エルヴァトンサーガ）
parent_id: EVS-SPEC-000469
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

# 12.04.02.01 消耗したHPとMP

[12.04 宿屋](../概要.md) ／ [12.04.02 滞在による効果](../02_滞在による効果.md)

## 具体場面

一行が宿に入る前後で、所持金・時刻・人物別の状態を記録する。

この場面で確認する点は「消耗したHPとMP」。適用する決定と対象範囲は、[12.04.02 滞在による効果](../02_滞在による効果.md) とその上位仕様を参照する。

## 親仕様から引き継ぐ受入条件

採らないと決めた機能の条件は使わない（DEC-447）。チェック欄は未実施を表す。

- [ ] 対象者に異なる負傷・状態を与えて宿泊し、指定した項目だけが変化し、対象外の進行や成長が変わらない。
