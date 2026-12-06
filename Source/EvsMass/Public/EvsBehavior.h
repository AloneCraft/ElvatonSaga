#pragma once

#include "CoreMinimal.h"
#include "EvsMassTypes.h"
#include "EvsBehavior.generated.h"

// 行動ブロック（仕様書 08.08、決定記録 DEC-004・DEC-017）。
// Scratch 風の編集画面が作るデータの形であり、編集画面はまだない。
// 型と評価の決まりは 仕様書/実装仕様/全体骨格.md「行動ブロックの型」。

UENUM()
enum class EEvsBlockKind : uint8
{
	If,
	Action,
};

UENUM()
enum class EEvsCondition : uint8
{
	Always,			// 常に
	EnemyWithin,	// 敵が Param［m］以内
	SelfHpBelow,	// 自分の体力が Param［%］未満
	AllyHpBelow,	// 近くの味方の体力が Param［%］未満
	OrderIs,		// 号令が Param（EEvsPartyOrder の値）
	// DEC-196 で足した（保存の値を変えないよう、後ろへ足す）。
	SelfMpBelow,		// 自分の MP が Param［%］未満（MP を持たない人では成り立たない）
	EnemiesAtLeast,		// 10m 以内の敵が Param 人以上
	NearestEnemyTypeIs,	// いちばん近い敵の種類が EnemyType
	AllyHasStatus,		// 近くの味方が毒にかかっている（DEC-202・DEC-209）
};

USTRUCT()
struct EVSMASS_API FEvsBehaviorBlock
{
	GENERATED_BODY()

	UPROPERTY() int32 Id = 0;	// プログラムの中で重複しない番号。並べ替えても変わらない
	UPROPERTY() EEvsBlockKind Kind = EEvsBlockKind::Action;
	UPROPERTY() EEvsCondition Condition = EEvsCondition::Always;
	UPROPERTY() float Param = 0.f;
	UPROPERTY() EEvsAction Action = EEvsAction::None;
	UPROPERTY() FName EnemyType;	// 「いちばん近い敵の種類が」の種類の ID（GameData の unit_types の id）
	UPROPERTY() FName Spell;		// 「魔法を使う」で唱える魔法の ID（GameData の spells の id）。空なら自動（DEC-213）
	UPROPERTY() TArray<int32> Then;	// 成立時に続くブロックの ID
	UPROPERTY() TArray<int32> Else;	// 不成立時に続くブロックの ID
};

USTRUCT()
struct EVSMASS_API FEvsBehaviorProgram
{
	GENERATED_BODY()

	UPROPERTY() FString Name;
	UPROPERTY() TArray<FEvsBehaviorBlock> Blocks;
	UPROPERTY() TArray<int32> Root;	// 最上位のブロックの ID（上から順に評価）
};

// GameData/behaviors.json の形。
USTRUCT()
struct EVSMASS_API FEvsBehaviorFile
{
	GENERATED_BODY()

	UPROPERTY() TArray<FEvsBehaviorProgram> Programs;
};

// 評価に渡す値。
struct FEvsBehaviorInput
{
	bool bHasEnemy = false;
	float EnemyDistanceCm = 0.f;
	float SelfHpPct = 100.f;
	float WeakestAllyHpPct = 100.f;
	EEvsPartyOrder Order = EEvsPartyOrder::Follow;
	float SelfMpPct = -1.f;		// MP を持たない人は -1
	int32 EnemiesNear = 0;		// 10m 以内の敵の数
	FName NearestEnemyType;		// いちばん近い敵の種類の ID（いなければ空）
	bool bAllyAfflicted = false;	// 近くの味方が状態異常にかかっている
};

// 評価の結果。行動が成立したことではなく、「この行動を選んだ」ことを表す。
struct FEvsBehaviorResult
{
	EEvsAction Action = EEvsAction::None;
	int32 BlockId = -1;				// 選んだブロックの ID
	FName Spell;					// 選んだブロックの魔法（DEC-213）
	int32 SkippedUnsupported = 0;	// 未実装のため飛ばした行動ブロックの数
};

// 実行用に変換したプログラム（ID を配列の位置へ直してある）。
struct FEvsCompiledProgram
{
	struct FBlock
	{
		int32 Id = 0;
		EEvsBlockKind Kind = EEvsBlockKind::Action;
		EEvsCondition Condition = EEvsCondition::Always;
		float Param = 0.f;
		EEvsAction Action = EEvsAction::None;
		FName EnemyType;
		FName Spell;
		int32 ThenStart = 0, ThenNum = 0, ElseStart = 0, ElseNum = 0;	// Links の範囲
	};

	FString Name;
	TArray<FBlock> Blocks;
	TArray<int32> Links;	// 子のブロックの位置
	TArray<int32> Root;		// 最上位のブロックの位置
};

namespace EvsBehavior
{
	// 入れ子の深さの上限。超えるプログラムは Compile で拒否する。
	inline constexpr int32 MaxDepth = 8;
	// 「10m 以内の敵が〇人以上」の 10m（DEC-196）。
	inline constexpr float EnemiesNearRadiusCm = 1000.f;

	// いま実行できる行動かどうか。未実装の行動は false。
	EVSMASS_API bool IsActionSupported(EEvsAction Action);

	// 検査して実行用へ変換する。ID の重複・参照切れ・循環・深さの超過・中身のない IF を拒否する。
	// 不正な部分を黙って削らない。
	EVSMASS_API bool Compile(const FEvsBehaviorProgram& Program, FEvsCompiledProgram& OutCompiled, TArray<FString>& OutErrors);

	// 上から順に評価し、最初に行き着いた実行できる行動を返す。
	// 条件の評価だけを行い、攻撃や移動は起こさない。
	EVSMASS_API FEvsBehaviorResult Evaluate(const FEvsCompiledProgram& Program, const FEvsBehaviorInput& Input);
	// 下がっている人（戦闘のコマンド「ようへい」で傭兵に任せている間の、傭兵でない仲間）の行動：攻撃にあたる行動
	// （近い敵・いちばん弱った敵を攻撃、魔法、強める）は「付いていく」に置き換える。回復・治療・待機・下がる・付いていくはそのまま。
	EVSMASS_API EEvsAction StandDownAction(EEvsAction Action);

	// プログラムを評価して、行動が何も選ばれなかったときの行動（DEC-208）。
	// 仲間（味方で、名簿の人物で、主人公ではない人）は主人公に付いていく。敵などは、その場で待つ（None のまま）。
	// 緊急時にプログラムの順番より先に動く決まりは入れない（DEC-208）。
	EVSMASS_API EEvsAction FallbackAction(EEvsTeam Team, int32 PersonId, bool bIsLeader);
}

// 追従の並び（仕様書 06.04、DEC-193）：原作のように、主人公の斜め後ろへ左右交互に並び、後ろほど左右へ広がる（V の字）。
// 並び番号 0 は左の 1 列目、1 は右の 1 列目、2 は左の 2 列目…。VRows 列を超えた人は、V の後ろに横に並ぶ列を作る。
namespace EvsFormation
{
	inline constexpr double SpacingCm = 180.0;	// 1 列ごとに後ろへ下がる距離
	inline constexpr double SpreadPerRow = 0.75;	// 1 列ごとに横へ開く割合（SpacingCm に掛ける）
	inline constexpr int32 VRows = 6;
	// 主人公から見た並び位置のずれ（ワールドの XY）。Forward は主人公の正面（長さ 0 なら +X とみなす）。
	EVSMASS_API FVector2D SlotOffset(int32 Slot, const FVector2D& Forward);
}
