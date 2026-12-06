#include "EvsBehavior.h"

bool EvsBehavior::IsActionSupported(EEvsAction Action)
{
	switch (Action)
	{
	case EEvsAction::AttackNearest:
	case EEvsAction::FollowLeader:
	case EEvsAction::HoldPosition:
	case EEvsAction::HealWeakestAlly:	// 回復（仕様書 07.07、決定記録 DEC-003）
	case EEvsAction::CastSpell:			// 魔法（仕様書 07.04、決定記録 DEC-104）
	case EEvsAction::AttackWeakest:		// いちばん弱った敵を攻撃（DEC-196）
	case EEvsAction::Retreat:			// 下がる（DEC-196）
	case EEvsAction::CureAlly:			// 治療（DEC-202）
	case EEvsAction::BuffAllies:		// 強化（DEC-202）
		return true;
	case EEvsAction::None:
	default:
		return false;
	}
}

namespace
{
	struct FCompileContext
	{
		const FEvsBehaviorProgram& Program;
		TMap<int32, int32> IndexById;
		TArray<FString>& Errors;
		TArray<uint8> VisitState;	// 0 = 未訪問、1 = 訪問中、2 = 済み
		int32 MaxDepthSeen = 0;
	};

	bool ResolveList(FCompileContext& Ctx, const TArray<int32>& Ids, TArray<int32>& OutIndices, const TCHAR* What, int32 OwnerId)
	{
		bool bOk = true;
		for (const int32 Id : Ids)
		{
			if (const int32* Index = Ctx.IndexById.Find(Id))
			{
				OutIndices.Add(*Index);
			}
			else
			{
				Ctx.Errors.Add(FString::Printf(TEXT("「%s」: ブロック %d の %s が、存在しないブロック %d を指しています"), *Ctx.Program.Name, OwnerId, What, Id));
				bOk = false;
			}
		}
		return bOk;
	}

	// 循環と深さを調べる。
	bool Visit(FCompileContext& Ctx, int32 Index, int32 Depth)
	{
		if (Depth > EvsBehavior::MaxDepth)
		{
			Ctx.Errors.Add(FString::Printf(TEXT("「%s」: 入れ子が深すぎます（上限 %d 段）"), *Ctx.Program.Name, EvsBehavior::MaxDepth));
			return false;
		}
		if (Ctx.VisitState[Index] == 1)
		{
			Ctx.Errors.Add(FString::Printf(TEXT("「%s」: ブロック %d が循環しています"), *Ctx.Program.Name, Ctx.Program.Blocks[Index].Id));
			return false;
		}
		Ctx.MaxDepthSeen = FMath::Max(Ctx.MaxDepthSeen, Depth);
		const FEvsBehaviorBlock& Block = Ctx.Program.Blocks[Index];
		if (Block.Kind != EEvsBlockKind::If)
		{
			Ctx.VisitState[Index] = 2;
			return true;
		}
		Ctx.VisitState[Index] = 1;
		bool bOk = true;
		for (const TArray<int32>* List : { &Block.Then, &Block.Else })
		{
			for (const int32 ChildId : *List)
			{
				if (const int32* ChildIndex = Ctx.IndexById.Find(ChildId))
				{
					bOk &= Visit(Ctx, *ChildIndex, Depth + 1);
				}
			}
		}
		Ctx.VisitState[Index] = 2;
		return bOk;
	}

	bool EvaluateCondition(const FEvsCompiledProgram::FBlock& Block, const FEvsBehaviorInput& Input)
	{
		switch (Block.Condition)
		{
		case EEvsCondition::Always: return true;
		case EEvsCondition::EnemyWithin: return Input.bHasEnemy && Input.EnemyDistanceCm <= Block.Param * 100.f;
		case EEvsCondition::SelfHpBelow: return Input.SelfHpPct < Block.Param;
		case EEvsCondition::AllyHpBelow: return Input.WeakestAllyHpPct < Block.Param;
		case EEvsCondition::OrderIs: return static_cast<int32>(Input.Order) == FMath::RoundToInt32(Block.Param);
		case EEvsCondition::SelfMpBelow: return Input.SelfMpPct >= 0.f && Input.SelfMpPct < Block.Param;
		case EEvsCondition::EnemiesAtLeast: return Input.EnemiesNear >= FMath::RoundToInt32(Block.Param);
		case EEvsCondition::NearestEnemyTypeIs: return !Block.EnemyType.IsNone() && Input.NearestEnemyType == Block.EnemyType;
		case EEvsCondition::AllyHasStatus: return Input.bAllyAfflicted;
		default: return false;
		}
	}

	bool EvaluateList(const FEvsCompiledProgram& Program, const int32* Indices, int32 Num, const FEvsBehaviorInput& Input, FEvsBehaviorResult& Result, int32 Depth)
	{
		if (Depth > EvsBehavior::MaxDepth)
		{
			return false;
		}
		for (int32 I = 0; I < Num; ++I)
		{
			const FEvsCompiledProgram::FBlock& Block = Program.Blocks[Indices[I]];
			if (Block.Kind == EEvsBlockKind::Action)
			{
				if (EvsBehavior::IsActionSupported(Block.Action))
				{
					Result.Action = Block.Action;
					Result.BlockId = Block.Id;
					Result.Spell = Block.Spell;
					return true;
				}
				// 未実装の行動は「実行できない」として、次の候補へ進む。成功したことにはしない。
				++Result.SkippedUnsupported;
				continue;
			}
			const bool bTrue = EvaluateCondition(Block, Input);
			const int32 Start = bTrue ? Block.ThenStart : Block.ElseStart;
			const int32 Count = bTrue ? Block.ThenNum : Block.ElseNum;
			if (Count > 0 && EvaluateList(Program, &Program.Links[Start], Count, Input, Result, Depth + 1))
			{
				return true;
			}
		}
		return false;
	}
}

bool EvsBehavior::Compile(const FEvsBehaviorProgram& Program, FEvsCompiledProgram& OutCompiled, TArray<FString>& OutErrors)
{
	const int32 ErrorsBefore = OutErrors.Num();
	FCompileContext Ctx{ Program, {}, OutErrors, {}, 0 };

	for (int32 Index = 0; Index < Program.Blocks.Num(); ++Index)
	{
		const FEvsBehaviorBlock& Block = Program.Blocks[Index];
		if (Ctx.IndexById.Contains(Block.Id))
		{
			OutErrors.Add(FString::Printf(TEXT("「%s」: ブロックの ID %d が重複しています"), *Program.Name, Block.Id));
		}
		Ctx.IndexById.Add(Block.Id, Index);
		if (Block.Kind == EEvsBlockKind::If && Block.Then.Num() == 0 && Block.Else.Num() == 0)
		{
			OutErrors.Add(FString::Printf(TEXT("「%s」: IF ブロック %d の中身が空です"), *Program.Name, Block.Id));
		}
		if (Block.Kind == EEvsBlockKind::If && Block.Condition == EEvsCondition::NearestEnemyTypeIs && Block.EnemyType.IsNone())
		{
			OutErrors.Add(FString::Printf(TEXT("「%s」: IF ブロック %d の敵の種類が未設定です"), *Program.Name, Block.Id));
		}
		if (Block.Kind == EEvsBlockKind::Action && Block.Action == EEvsAction::None)
		{
			OutErrors.Add(FString::Printf(TEXT("「%s」: 行動ブロック %d の行動が未設定です"), *Program.Name, Block.Id));
		}
		if (Block.Kind == EEvsBlockKind::Action && (Block.Then.Num() > 0 || Block.Else.Num() > 0))
		{
			OutErrors.Add(FString::Printf(TEXT("「%s」: 行動ブロック %d に子を付けることはできません"), *Program.Name, Block.Id));
		}
	}
	if (Program.Root.Num() == 0)
	{
		OutErrors.Add(FString::Printf(TEXT("「%s」: 最上位のブロックがありません"), *Program.Name));
	}

	FEvsCompiledProgram Compiled;
	Compiled.Name = Program.Name;
	Compiled.Blocks.Reserve(Program.Blocks.Num());
	for (const FEvsBehaviorBlock& Block : Program.Blocks)
	{
		FEvsCompiledProgram::FBlock Out;
		Out.Id = Block.Id;
		Out.Kind = Block.Kind;
		Out.Condition = Block.Condition;
		Out.Param = Block.Param;
		Out.Action = Block.Action;
		Out.EnemyType = Block.EnemyType;
		Out.Spell = Block.Spell;
		TArray<int32> ThenIndices;
		TArray<int32> ElseIndices;
		ResolveList(Ctx, Block.Then, ThenIndices, TEXT("成立時の続き"), Block.Id);
		ResolveList(Ctx, Block.Else, ElseIndices, TEXT("不成立時の続き"), Block.Id);
		Out.ThenStart = Compiled.Links.Num();
		Out.ThenNum = ThenIndices.Num();
		Compiled.Links.Append(ThenIndices);
		Out.ElseStart = Compiled.Links.Num();
		Out.ElseNum = ElseIndices.Num();
		Compiled.Links.Append(ElseIndices);
		Compiled.Blocks.Add(Out);
	}
	ResolveList(Ctx, Program.Root, Compiled.Root, TEXT("最上位"), -1);

	if (OutErrors.Num() == ErrorsBefore)
	{
		Ctx.VisitState.SetNumZeroed(Program.Blocks.Num());
		for (const int32 RootIndex : Compiled.Root)
		{
			if (!Visit(Ctx, RootIndex, 1))
			{
				break;
			}
		}
	}
	if (OutErrors.Num() != ErrorsBefore)
	{
		return false;
	}
	OutCompiled = MoveTemp(Compiled);
	return true;
}

EEvsAction EvsBehavior::StandDownAction(EEvsAction Action)
{
	switch (Action)
	{
	case EEvsAction::AttackNearest:
	case EEvsAction::AttackWeakest:
	case EEvsAction::CastSpell:
	case EEvsAction::BuffAllies:	// 強める相手がいないときは攻撃するので、下がっている間は付いていく
		return EEvsAction::FollowLeader;
	default:
		return Action;
	}
}

FEvsBehaviorResult EvsBehavior::Evaluate(const FEvsCompiledProgram& Program, const FEvsBehaviorInput& Input)
{
	FEvsBehaviorResult Result;
	if (Program.Root.Num() > 0)
	{
		EvaluateList(Program, Program.Root.GetData(), Program.Root.Num(), Input, Result, 1);
	}
	return Result;
}

EEvsAction EvsBehavior::FallbackAction(EEvsTeam Team, int32 PersonId, bool bIsLeader)
{
	return Team == EEvsTeam::Ally && PersonId != 0 && !bIsLeader ? EEvsAction::FollowLeader : EEvsAction::None;
}

FVector2D EvsFormation::SlotOffset(int32 Slot, const FVector2D& Forward)
{
	const FVector2D F = Forward.IsNearlyZero() ? FVector2D(1.0, 0.0) : Forward.GetSafeNormal();
	const FVector2D Right(-F.Y, F.X);
	Slot = FMath::Max(Slot, 0);
	if (Slot < VRows * 2)
	{
		const double Row = Slot / 2 + 1;
		const double Side = (Slot % 2 == 0) ? -1.0 : 1.0;
		return -F * (SpacingCm * Row) + Right * (SpacingCm * SpreadPerRow * Row * Side);
	}
	// V に入りきらない人（多数の仲間）は、V の最後の列より後ろに、横 BlockWidth 人ずつの列で並ぶ。何人いても主人公より前へ出ない。
	const int32 BlockWidth = VRows * 2 + 1;
	const double Gap = SpacingCm * 0.67;
	const int32 Extra = Slot - VRows * 2;
	const double Back = SpacingCm * (VRows + 1) + Gap * (Extra / BlockWidth);
	const double Side = Gap * (Extra % BlockWidth - (BlockWidth - 1) / 2);
	return -F * Back + Right * Side;
}
