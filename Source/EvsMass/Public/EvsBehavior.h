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
};

// 評価の結果。行動が成立したことではなく、「この行動を選んだ」ことを表す。
struct FEvsBehaviorResult
{
	EEvsAction Action = EEvsAction::None;
	int32 BlockId = -1;				// 選んだブロックの ID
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

	// いま実行できる行動かどうか。未実装の行動は false。
	EVSMASS_API bool IsActionSupported(EEvsAction Action);

	// 検査して実行用へ変換する。ID の重複・参照切れ・循環・深さの超過・中身のない IF を拒否する。
	// 不正な部分を黙って削らない。
	EVSMASS_API bool Compile(const FEvsBehaviorProgram& Program, FEvsCompiledProgram& OutCompiled, TArray<FString>& OutErrors);

	// 上から順に評価し、最初に行き着いた実行できる行動を返す。
	// 条件の評価だけを行い、攻撃や移動は起こさない。
	EVSMASS_API FEvsBehaviorResult Evaluate(const FEvsCompiledProgram& Program, const FEvsBehaviorInput& Input);
}
