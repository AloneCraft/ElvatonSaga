// ゲームの決まり（世界に触れない計算。宣言は EvsGameRules.h）：行動プログラムの編集。
#include "EvsGameRules.h"
#include "Misc/ConfigCacheIni.h"
#include "Algo/StableSort.h"
#include "JsonObjectConverter.h"
#include "InputCoreTypes.h"

// ---------------- EvsBehaviorEdit ----------------

FEvsBehaviorEditTypes EvsBehaviorEdit::MakeTypes(const TArray<FEvsUnitTypeDef>& UnitTypes, const TArray<FEvsSpellDef>* SpellDefs)
{
	FEvsBehaviorEditTypes Types;
	for (const FEvsUnitTypeDef& Type : UnitTypes)
	{
		Types.Names.Add(Type.Id, Type.Name);
		if (Type.Team == EEvsTeam::Enemy)
		{
			Types.EnemyTypes.Add(Type.Id);
		}
	}
	if (SpellDefs)
	{
		for (const FEvsSpellDef& Spell : *SpellDefs)
		{
			if (!Spell.Travel.IsNone())
			{
				continue;	// 移動の魔法（フライ）は、戦闘の行動に選べない
			}
			Types.Spells.Add(Spell.Id);
			Types.SpellNames.Add(Spell.Id, Spell.Name);
		}
	}
	return Types;
}

const TCHAR* EvsBehaviorEdit::ActionName(EEvsAction Action)
{
	switch (Action)
	{
	case EEvsAction::AttackNearest: return TEXT("近い敵を攻撃する");
	case EEvsAction::AttackWeakest: return TEXT("いちばん弱った敵を攻撃する");
	case EEvsAction::Retreat: return TEXT("下がる（敵から離れる）");
	case EEvsAction::FollowLeader: return TEXT("主人公に付いていく");
	case EEvsAction::HoldPosition: return TEXT("その場で待つ");
	case EEvsAction::HealWeakestAlly: return TEXT("弱った味方を回復する");
	case EEvsAction::CastSpell: return TEXT("魔法を使う");
	case EEvsAction::CureAlly: return TEXT("状態異常の味方を治す");
	case EEvsAction::BuffAllies: return TEXT("近くの味方を強める");
	case EEvsAction::GuardLeader: return TEXT("主人公のまわりで守る");	// 号令「守れ」の間だけ。ブロックには選べない
	case EEvsAction::None:
	default: return TEXT("何もしない");
	}
}

FString EvsBehaviorEdit::ConditionText(const FEvsBehaviorBlock& Block, const FEvsBehaviorEditTypes* Types)
{
	switch (Block.Condition)
	{
	case EEvsCondition::SelfMpBelow: return FString::Printf(TEXT("自分の MP が %.0f%% 未満"), Block.Param);
	case EEvsCondition::EnemiesAtLeast: return FString::Printf(TEXT("10m 以内の敵が %d 人以上"), FMath::RoundToInt32(Block.Param));
	case EEvsCondition::AllyHasStatus: return TEXT("近くの味方が状態異常にかかっている");
	case EEvsCondition::NearestEnemyTypeIs:
	{
		const FString* Name = Types ? Types->Names.Find(Block.EnemyType) : nullptr;
		return FString::Printf(TEXT("いちばん近い敵が「%s」"), Name ? **Name : (Block.EnemyType.IsNone() ? TEXT("（未設定）") : *Block.EnemyType.ToString()));
	}
	case EEvsCondition::EnemyWithin: return FString::Printf(TEXT("敵が %.0fm 以内にいる"), Block.Param);
	case EEvsCondition::SelfHpBelow: return FString::Printf(TEXT("自分の体力が %.0f%% 未満"), Block.Param);
	case EEvsCondition::AllyHpBelow: return FString::Printf(TEXT("近くの味方の体力が %.0f%% 未満"), Block.Param);
	case EEvsCondition::OrderIs:
	{
		const EEvsPartyOrder Order = static_cast<EEvsPartyOrder>(FMath::RoundToInt32(Block.Param));
		return FString::Printf(TEXT("号令が「%s」"), Order == EEvsPartyOrder::Attack ? TEXT("攻撃") : (Order == EEvsPartyOrder::Hold ? TEXT("待機") : TEXT("追従")));
	}
	case EEvsCondition::Always:
	default: return TEXT("常に");
	}
}

namespace
{
	void FlattenInto(const FEvsBehaviorProgram& Program, const TArray<int32>& Ids, int32 Depth, TArray<FEvsBlockLine>& Out, TSet<int32>& Visited, const FEvsBehaviorEditTypes* Types)
	{
		for (const int32 Id : Ids)
		{
			const FEvsBehaviorBlock* Block = Program.Blocks.FindByPredicate([Id](const FEvsBehaviorBlock& B) { return B.Id == Id; });
			if (!Block || Visited.Contains(Id) || Depth > 8)
			{
				continue;	// 壊れたプログラムでも止まらないように（正しさは Compile が確かめる）
			}
			Visited.Add(Id);
			if (Block->Kind == EEvsBlockKind::If)
			{
				Out.Add({ Id, Depth, FString::Printf(TEXT("もし %s なら"), *EvsBehaviorEdit::ConditionText(*Block, Types)) });
				FlattenInto(Program, Block->Then, Depth + 1, Out, Visited, Types);
				if (Block->Else.Num() > 0)
				{
					Out.Add({ -1, Depth, TEXT("そうでなければ") });
					FlattenInto(Program, Block->Else, Depth + 1, Out, Visited, Types);
				}
			}
			else if (Block->Action == EEvsAction::CastSpell)
			{
				// 唱える魔法を添える（DEC-213）。選んでいなければ自動。
				const FString* SpellName = (Types && !Block->Spell.IsNone()) ? Types->SpellNames.Find(Block->Spell) : nullptr;
				const FString Which = Block->Spell.IsNone() ? FString(TEXT("自動")) : (SpellName ? *SpellName : Block->Spell.ToString());
				Out.Add({ Id, Depth, FString::Printf(TEXT("%s（%s）"), EvsBehaviorEdit::ActionName(Block->Action), *Which) });
			}
			else
			{
				Out.Add({ Id, Depth, EvsBehaviorEdit::ActionName(Block->Action) });
			}
		}
	}
}

TArray<FEvsBlockLine> EvsBehaviorEdit::Flatten(const FEvsBehaviorProgram& Program, const FEvsBehaviorEditTypes* Types)
{
	TArray<FEvsBlockLine> Lines;
	TSet<int32> Visited;
	FlattenInto(Program, Program.Root, 0, Lines, Visited, Types);
	return Lines;
}

bool EvsBehaviorEdit::ChangeBlock(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription, const FEvsBehaviorEditTypes* Types)
{
	FEvsBehaviorBlock* Block = Program.Blocks.FindByPredicate([BlockId](const FEvsBehaviorBlock& B) { return B.Id == BlockId; });
	if (!Block)
	{
		OutDescription = TEXT("ブロックを選んでください");
		return false;
	}
	const FEvsBehaviorBlock Before = *Block;
	if (Block->Kind == EEvsBlockKind::Action)
	{
		static const EEvsAction Order[] = { EEvsAction::AttackNearest, EEvsAction::AttackWeakest, EEvsAction::FollowLeader, EEvsAction::HoldPosition, EEvsAction::HealWeakestAlly, EEvsAction::CureAlly, EEvsAction::BuffAllies, EEvsAction::CastSpell, EEvsAction::Retreat };
		int32 Index = 0;
		for (int32 I = 0; I < UE_ARRAY_COUNT(Order); ++I)
		{
			Index = (Order[I] == Block->Action) ? I : Index;
		}
		// 実装済みの行動だけを選ぶ（未実装の行動を選べるようにしない）。
		for (int32 Step = 1; Step <= UE_ARRAY_COUNT(Order); ++Step)
		{
			const EEvsAction Next = Order[(Index + Step) % UE_ARRAY_COUNT(Order)];
			if (EvsBehavior::IsActionSupported(Next))
			{
				Block->Action = Next;
				break;
			}
		}
		OutDescription = FString::Printf(TEXT("行動を「%s」→「%s」に変えた"), ActionName(Before.Action), ActionName(Block->Action));
	}
	else if (Block->Condition == EEvsCondition::EnemyWithin || Block->Condition == EEvsCondition::SelfHpBelow || Block->Condition == EEvsCondition::AllyHpBelow
		|| Block->Condition == EEvsCondition::SelfMpBelow)
	{
		Block->Param = Block->Param + 10.f > 100.f ? 10.f : FMath::RoundToFloat((Block->Param + 10.f) / 10.f) * 10.f;
		OutDescription = FString::Printf(TEXT("条件を「%s」→「%s」に変えた"), *ConditionText(Before, Types), *ConditionText(*Block, Types));
	}
	else if (Block->Condition == EEvsCondition::EnemiesAtLeast)
	{
		// 敵の数は 1 → 2 → … → 10 → 1 と回す。
		Block->Param = static_cast<float>(FMath::RoundToInt32(Block->Param) % 10 + 1);
		OutDescription = FString::Printf(TEXT("条件を「%s」→「%s」に変えた"), *ConditionText(Before, Types), *ConditionText(*Block, Types));
	}
	else if (Block->Condition == EEvsCondition::NearestEnemyTypeIs)
	{
		if (!Types || Types->EnemyTypes.Num() == 0)
		{
			OutDescription = TEXT("敵の種類の一覧が無いので、変えられません");
			return false;
		}
		// 敵の種類を、マスターデータの並び順で次へ回す。
		const int32 Index = Types->EnemyTypes.IndexOfByKey(Block->EnemyType);
		Block->EnemyType = Types->EnemyTypes[(Index + 1) % Types->EnemyTypes.Num()];
		OutDescription = FString::Printf(TEXT("条件を「%s」→「%s」に変えた"), *ConditionText(Before, Types), *ConditionText(*Block, Types));
	}
	else if (Block->Condition == EEvsCondition::OrderIs)
	{
		// 号令は 追従 → 攻撃 → 待機 → 追従 と回す。
		Block->Param = static_cast<float>((FMath::RoundToInt32(Block->Param) + 1) % 3);
		OutDescription = FString::Printf(TEXT("条件を「%s」→「%s」に変えた"), *ConditionText(Before, Types), *ConditionText(*Block, Types));
	}
	else
	{
		OutDescription = TEXT("このブロックは、いまの編集画面では変えられません（【仮】形だけの編集）");
		return false;
	}
	FEvsCompiledProgram Compiled;
	TArray<FString> Errors;
	if (!EvsBehavior::Compile(Program, Compiled, Errors))
	{
		*Block = Before;
		OutDescription = TEXT("変えると成り立たないので、変えませんでした：") + FString::Join(Errors, TEXT(" / "));
		return false;
	}
	return true;
}

namespace
{
	// ブロックを含む並び（最上位か、どこかの「なら」「そうでなければ」）を探す。
	TArray<int32>* FindParentList(FEvsBehaviorProgram& Program, int32 BlockId)
	{
		if (Program.Root.Contains(BlockId))
		{
			return &Program.Root;
		}
		for (FEvsBehaviorBlock& Block : Program.Blocks)
		{
			if (Block.Then.Contains(BlockId))
			{
				return &Block.Then;
			}
			if (Block.Else.Contains(BlockId))
			{
				return &Block.Else;
			}
		}
		return nullptr;
	}

	int32 NextBlockId(const FEvsBehaviorProgram& Program)
	{
		int32 MaxId = 0;
		for (const FEvsBehaviorBlock& Block : Program.Blocks)
		{
			MaxId = FMath::Max(MaxId, Block.Id);
		}
		return MaxId + 1;
	}

	// 変えた後のプログラムが成り立つか確かめ、成り立たなければ元へ戻す。
	bool KeepIfValid(FEvsBehaviorProgram& Program, const FEvsBehaviorProgram& Before, FString& OutDescription)
	{
		FEvsCompiledProgram Compiled;
		TArray<FString> Errors;
		if (EvsBehavior::Compile(Program, Compiled, Errors))
		{
			return true;
		}
		Program = Before;
		OutDescription = TEXT("変えると成り立たないので、変えませんでした：") + FString::Join(Errors, TEXT(" / "));
		return false;
	}

	float DefaultParam(EEvsCondition Condition)
	{
		switch (Condition)
		{
		case EEvsCondition::EnemyWithin: return 10.f;
		case EEvsCondition::SelfHpBelow: return 50.f;
		case EEvsCondition::AllyHpBelow: return 50.f;
		case EEvsCondition::OrderIs: return static_cast<float>(EEvsPartyOrder::Follow);
		case EEvsCondition::SelfMpBelow: return 30.f;
		case EEvsCondition::EnemiesAtLeast: return 3.f;
		default: return 0.f;
		}
	}
}

bool EvsBehaviorEdit::AddBlockAfter(FEvsBehaviorProgram& Program, int32 AfterBlockId, EEvsBlockKind Kind, int32& OutNewId, FString& OutDescription)
{
	const FEvsBehaviorProgram Before = Program;
	TArray<int32>* List = FindParentList(Program, AfterBlockId);
	const int32 Insert = List ? List->IndexOfByKey(AfterBlockId) + 1 : Program.Root.Num();
	if (!List)
	{
		List = &Program.Root;
	}
	FEvsBehaviorBlock Block;
	Block.Id = NextBlockId(Program);
	Block.Kind = Kind;
	if (Kind == EEvsBlockKind::If)
	{
		Block.Condition = EEvsCondition::EnemyWithin;
		Block.Param = DefaultParam(Block.Condition);
		FEvsBehaviorBlock Child;
		Child.Id = Block.Id + 1;
		Child.Kind = EEvsBlockKind::Action;
		Child.Action = EEvsAction::HoldPosition;
		Block.Then = { Child.Id };
		List->Insert(Block.Id, Insert);
		Program.Blocks.Add(Block);
		Program.Blocks.Add(Child);
		OutDescription = FString::Printf(TEXT("「もし %s なら（その場で待つ）」を足した"), *ConditionText(Block));
	}
	else
	{
		Block.Action = EEvsAction::HoldPosition;
		List->Insert(Block.Id, Insert);
		Program.Blocks.Add(Block);
		OutDescription = FString::Printf(TEXT("「%s」を足した"), ActionName(Block.Action));
	}
	OutNewId = Block.Id;
	return KeepIfValid(Program, Before, OutDescription);
}

bool EvsBehaviorEdit::RemoveBlock(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription)
{
	const FEvsBehaviorProgram Before = Program;
	TArray<int32>* List = FindParentList(Program, BlockId);
	if (!List)
	{
		OutDescription = TEXT("消すブロックを選んでください");
		return false;
	}
	List->Remove(BlockId);
	// 中身ごと消す（どこからも指されなくなったブロックを取り除く）。
	TArray<int32> Stack = { BlockId };
	TSet<int32> Removed;
	while (Stack.Num() > 0)
	{
		const int32 Id = Stack.Pop();
		if (Removed.Contains(Id))
		{
			continue;
		}
		Removed.Add(Id);
		if (const FEvsBehaviorBlock* Block = Program.Blocks.FindByPredicate([Id](const FEvsBehaviorBlock& B) { return B.Id == Id; }))
		{
			Stack.Append(Block->Then);
			Stack.Append(Block->Else);
		}
	}
	Program.Blocks.RemoveAll([&Removed](const FEvsBehaviorBlock& B) { return Removed.Contains(B.Id); });
	OutDescription = FString::Printf(TEXT("ブロックを %d 個消した"), Removed.Num());
	return KeepIfValid(Program, Before, OutDescription);
}

bool EvsBehaviorEdit::MoveBlock(FEvsBehaviorProgram& Program, int32 BlockId, int32 Direction, FString& OutDescription)
{
	TArray<int32>* List = FindParentList(Program, BlockId);
	if (!List || Direction == 0)
	{
		OutDescription = TEXT("動かすブロックを選んでください");
		return false;
	}
	const int32 From = List->IndexOfByKey(BlockId);
	const int32 To = From + (Direction < 0 ? -1 : 1);
	if (!List->IsValidIndex(To))
	{
		OutDescription = Direction < 0 ? TEXT("もう一番上です") : TEXT("もう一番下です");
		return false;
	}
	const FEvsBehaviorProgram Before = Program;
	List->Swap(From, To);
	OutDescription = Direction < 0 ? TEXT("1つ上へ動かした（先に評価される）") : TEXT("1つ下へ動かした（後で評価される）");
	return KeepIfValid(Program, Before, OutDescription);
}

bool EvsBehaviorEdit::CycleCondition(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription, const FEvsBehaviorEditTypes* Types)
{
	FEvsBehaviorBlock* Block = Program.Blocks.FindByPredicate([BlockId](const FEvsBehaviorBlock& B) { return B.Id == BlockId; });
	if (Block && Block->Kind == EEvsBlockKind::Action && Block->Action == EEvsAction::CastSpell)
	{
		// 唱える魔法を次へ（自動 → 魔法の並び → 自動。DEC-213）。
		if (!Types || Types->Spells.Num() == 0)
		{
			OutDescription = TEXT("魔法の一覧がありません");
			return false;
		}
		const int32 At = Block->Spell.IsNone() ? INDEX_NONE : Types->Spells.IndexOfByKey(Block->Spell);
		const int32 Next = At + 1;
		Block->Spell = Next < Types->Spells.Num() ? Types->Spells[Next] : NAME_None;
		const FString* Name = Block->Spell.IsNone() ? nullptr : Types->SpellNames.Find(Block->Spell);
		OutDescription = FString::Printf(TEXT("唱える魔法を %s にしました"), Block->Spell.IsNone() ? TEXT("自動") : (Name ? **Name : *Block->Spell.ToString()));
		return true;
	}
	if (!Block || Block->Kind != EEvsBlockKind::If)
	{
		OutDescription = TEXT("条件のブロック（もし〜なら）か、「魔法を使う」のブロックを選んでください");
		return false;
	}
	const FEvsBehaviorProgram Before = Program;
	static const EEvsCondition Order[] = { EEvsCondition::EnemyWithin, EEvsCondition::SelfHpBelow, EEvsCondition::AllyHpBelow, EEvsCondition::OrderIs,
		EEvsCondition::SelfMpBelow, EEvsCondition::EnemiesAtLeast, EEvsCondition::NearestEnemyTypeIs, EEvsCondition::AllyHasStatus };
	const bool bCanPickType = Types && Types->EnemyTypes.Num() > 0;
	int32 Index = INDEX_NONE;
	for (int32 I = 0; I < UE_ARRAY_COUNT(Order); ++I)
	{
		Index = Order[I] == Block->Condition ? I : Index;
	}
	const FString OldText = ConditionText(*Block, Types);
	EEvsCondition Next = Order[(Index + 1) % UE_ARRAY_COUNT(Order)];
	if (Next == EEvsCondition::NearestEnemyTypeIs && !bCanPickType)
	{
		Next = Order[(Index + 2) % UE_ARRAY_COUNT(Order)];	// 敵の種類の一覧が無ければ、敵の種類の条件は飛ばす
	}
	Block->Condition = Next;
	Block->Param = DefaultParam(Block->Condition);
	Block->EnemyType = Next == EEvsCondition::NearestEnemyTypeIs ? Types->EnemyTypes[0] : NAME_None;
	OutDescription = FString::Printf(TEXT("条件を「%s」→「%s」に変えた"), *OldText, *ConditionText(*Block, Types));
	return KeepIfValid(Program, Before, OutDescription);
}

FString EvsParty::BehaviorNameFor(const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type)
{
	return Member.BehaviorOverride.IsEmpty() ? Type.Behavior : Member.BehaviorOverride;
}

FString EvsParty::PersonalProgramName(int32 PersonId)
{
	return FString::Printf(TEXT("person_%d"), PersonId);
}

bool EvsBehaviorEdit::MakePersonalProgram(TArray<FEvsBehaviorProgram>& Programs, FEvsPartyMember& Member, const FEvsUnitTypeDef& Type, FString& OutName, FString& OutError)
{
	const FString Name = EvsParty::PersonalProgramName(Member.PersonId);
	if (Member.BehaviorOverride == Name && Programs.ContainsByPredicate([&Name](const FEvsBehaviorProgram& P) { return P.Name == Name; }))
	{
		OutName = Name;
		return true;
	}
	const FString BaseName = EvsParty::BehaviorNameFor(Member, Type);
	const FEvsBehaviorProgram* Base = Programs.FindByPredicate([&BaseName](const FEvsBehaviorProgram& P) { return P.Name == BaseName; });
	if (!Base)
	{
		OutError = FString::Printf(TEXT("%s の元にする行動プログラム「%s」がありません"), *Member.Name, *BaseName);
		return false;
	}
	FEvsBehaviorProgram Personal = *Base;
	Personal.Name = Name;
	Programs.RemoveAll([&Name](const FEvsBehaviorProgram& P) { return P.Name == Name; });
	Programs.Add(Personal);
	Member.BehaviorOverride = Name;
	OutName = Name;
	return true;
}

bool EvsBehaviorEdit::ClearPersonalProgram(TArray<FEvsBehaviorProgram>& Programs, FEvsPartyMember& Member, FString& OutError)
{
	if (Member.BehaviorOverride.IsEmpty())
	{
		OutError = FString::Printf(TEXT("%s は役割の行動プログラムを使っています"), *Member.Name);
		return false;
	}
	const FString Name = Member.BehaviorOverride;
	// 一覧から消すのは、この人だけのプログラム（person_<人物ID>）に限る。役割で選んだ共有のプログラム（companion_* など）は、ほかの人も使うので消さない。
	if (Name == EvsParty::PersonalProgramName(Member.PersonId))
	{
		Programs.RemoveAll([&Name](const FEvsBehaviorProgram& P) { return P.Name == Name; });
	}
	Member.BehaviorOverride.Reset();
	return true;
}

TArray<FEvsBehaviorProgram> EvsBehaviorEdit::MergePrograms(const TArray<FEvsBehaviorProgram>& Master, const TArray<FEvsBehaviorProgram>& Saved)
{
	TArray<FEvsBehaviorProgram> Result = Master;
	for (const FEvsBehaviorProgram& Program : Saved)
	{
		FEvsBehaviorProgram* Same = Result.FindByPredicate([&Program](const FEvsBehaviorProgram& P) { return P.Name == Program.Name; });
		if (Same)
		{
			*Same = Program;
		}
		else
		{
			Result.Add(Program);
		}
	}
	return Result;
}

TArray<FEvsBehaviorProgram> EvsBehaviorEdit::MergeValidPrograms(const TArray<FEvsBehaviorProgram>& Master, const TArray<FEvsBehaviorProgram>& Saved, TArray<FString>& OutErrors)
{
	TArray<FEvsBehaviorProgram> Usable;
	for (const FEvsBehaviorProgram& Program : Saved)
	{
		FEvsCompiledProgram Compiled;
		TArray<FString> Errors;
		if (EvsBehavior::Compile(Program, Compiled, Errors))
		{
			Usable.Add(Program);
		}
		else
		{
			OutErrors.Add(FString::Printf(TEXT("保存の行動プログラム「%s」は成り立たないので使いません：%s"), *Program.Name, *FString::Join(Errors, TEXT(" / "))));
		}
	}
	return MergePrograms(Master, Usable);
}

FString EvsBehaviorEdit::PlaceText(const FEvsBehaviorProgram& Program, int32 BlockId)
{
	if (Program.Root.Contains(BlockId))
	{
		return TEXT("最上位");
	}
	for (const FEvsBehaviorBlock& Block : Program.Blocks)
	{
		if (Block.Then.Contains(BlockId))
		{
			return FString::Printf(TEXT("ブロック %d の「なら」の中"), Block.Id);
		}
		if (Block.Else.Contains(BlockId))
		{
			return FString::Printf(TEXT("ブロック %d の「そうでなければ」の中"), Block.Id);
		}
	}
	return TEXT("どこにもつながっていない");
}

bool EvsBehaviorEdit::IndentBlock(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription)
{
	TArray<int32>* List = FindParentList(Program, BlockId);
	if (!List)
	{
		OutDescription = TEXT("中へ入れるブロックを選んでください");
		return false;
	}
	const int32 At = List->IndexOfByKey(BlockId);
	if (At <= 0)
	{
		OutDescription = FString::Printf(TEXT("ブロック %d はいちばん上なので、中へ入れられません（すぐ上に「もし」がありません）"), BlockId);
		return false;
	}
	const int32 AboveId = (*List)[At - 1];
	FEvsBehaviorBlock* Above = Program.Blocks.FindByPredicate([AboveId](const FEvsBehaviorBlock& B) { return B.Id == AboveId; });
	if (!Above || Above->Kind != EEvsBlockKind::If)
	{
		OutDescription = FString::Printf(TEXT("すぐ上のブロック %d は「もし」ではないので、ブロック %d を中へ入れられません"), AboveId, BlockId);
		return false;
	}
	const FEvsBehaviorProgram Before = Program;
	List->RemoveAt(At);
	Above->Then.Add(BlockId);
	OutDescription = FString::Printf(TEXT("ブロック %d を、ブロック %d の「なら」の中へ入れた"), BlockId, AboveId);
	return KeepIfValid(Program, Before, OutDescription);
}

bool EvsBehaviorEdit::OutdentBlock(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription)
{
	if (Program.Root.Contains(BlockId))
	{
		OutDescription = FString::Printf(TEXT("ブロック %d はもう一番外側です"), BlockId);
		return false;
	}
	FEvsBehaviorBlock* Parent = Program.Blocks.FindByPredicate([BlockId](const FEvsBehaviorBlock& B) { return B.Then.Contains(BlockId) || B.Else.Contains(BlockId); });
	if (!Parent)
	{
		OutDescription = TEXT("外へ出すブロックを選んでください");
		return false;
	}
	const int32 ParentId = Parent->Id;
	TArray<int32>* Outer = FindParentList(Program, ParentId);
	if (!Outer)
	{
		OutDescription = FString::Printf(TEXT("ブロック %d の外がどこにもつながっていないので、出せません"), BlockId);
		return false;
	}
	const FEvsBehaviorProgram Before = Program;
	const int32 Insert = Outer->IndexOfByKey(ParentId) + 1;
	Parent->Then.Remove(BlockId);
	Parent->Else.Remove(BlockId);
	Outer->Insert(BlockId, Insert);
	OutDescription = FString::Printf(TEXT("ブロック %d を、ブロック %d の外（すぐ後ろ）へ出した"), BlockId, ParentId);
	return KeepIfValid(Program, Before, OutDescription);
}

bool EvsBehaviorEdit::PersonIdOfProgram(const FString& ProgramName, int32& OutPersonId)
{
	const FString Prefix = TEXT("person_");
	if (!ProgramName.StartsWith(Prefix) || ProgramName.Len() == Prefix.Len())
	{
		return false;
	}
	const FString Digits = ProgramName.Mid(Prefix.Len());
	for (const TCHAR Ch : Digits)
	{
		if (Ch < TEXT('0') || Ch > TEXT('9'))
		{
			return false;
		}
	}
	OutPersonId = FCString::Atoi(*Digits);
	return true;
}

TArray<EvsBehaviorEdit::FEvsBlockIssue> EvsBehaviorEdit::FindUnusableBlocks(const FEvsBehaviorProgram& Program, const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type)
{
	TArray<FEvsBlockIssue> Issues;
	const bool bCanHeal = Type.HealPower > 0.f;
	const TArray<FName> Spells = EvsScroll::SpellsOf(Member, &Type);
	const bool bHasSpell = Spells.Num() > 0 || Type.SpellPower > 0.f;
	for (const FEvsBehaviorBlock& Block : Program.Blocks)
	{
		if (Block.Kind != EEvsBlockKind::Action)
		{
			continue;
		}
		FString Reason;
		switch (Block.Action)
		{
		case EEvsAction::HealWeakestAlly:
		case EEvsAction::CureAlly:
		case EEvsAction::BuffAllies:
			if (!bCanHeal)
			{
				Reason = TEXT("回復の力を持っていません");
			}
			break;
		case EEvsAction::CastSpell:
			if (!bHasSpell)
			{
				Reason = TEXT("魔法を持っていません");
			}
			else if (!Block.Spell.IsNone() && Spells.Num() > 0 && !Spells.Contains(Block.Spell))
			{
				Reason = FString::Printf(TEXT("魔法「%s」を覚えていません"), *Block.Spell.ToString());
			}
			break;
		default:
			break;
		}
		if (!Reason.IsEmpty())
		{
			Issues.Add({ Block.Id, Block.Action, FString::Printf(TEXT("ブロック %d「%s」（%s）：%sは%s"), Block.Id, ActionName(Block.Action), *PlaceText(Program, Block.Id), *Member.Name, *Reason) });
		}
	}
	return Issues;
}

namespace
{
	// Before になかった「使えない行動」の文を挙げる（同じブロックで同じ行動のものはもとからあったとみなす）。
	TArray<FString> NewUnusableTexts(const FEvsBehaviorProgram& Program, const FEvsBehaviorProgram& Before, const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type)
	{
		const TArray<EvsBehaviorEdit::FEvsBlockIssue> Old = EvsBehaviorEdit::FindUnusableBlocks(Before, Member, Type);
		TArray<FString> Out;
		for (const EvsBehaviorEdit::FEvsBlockIssue& Issue : EvsBehaviorEdit::FindUnusableBlocks(Program, Member, Type))
		{
			const bool bExisting = Old.ContainsByPredicate([&Issue](const EvsBehaviorEdit::FEvsBlockIssue& O) { return O.BlockId == Issue.BlockId && O.Action == Issue.Action; });
			if (!bExisting)
			{
				Out.Add(Issue.Text);
			}
		}
		return Out;
	}
}

bool EvsBehaviorEdit::KeepIfUsable(FEvsBehaviorProgram& Program, const FEvsBehaviorProgram& Before, const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type, FString& OutDescription)
{
	const TArray<FString> Added = NewUnusableTexts(Program, Before, Member, Type);
	if (Added.Num() == 0)
	{
		return true;
	}
	Program = Before;
	OutDescription = TEXT("この人には使えない行動なので、変えませんでした：") + FString::Join(Added, TEXT(" / "));
	return false;
}

bool EvsBehaviorEdit::ChangeBlockFor(FEvsBehaviorProgram& Program, int32 BlockId, FString& OutDescription, const FEvsBehaviorEditTypes* Types, const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type)
{
	const FEvsBehaviorProgram Original = Program;
	FString Skipped;
	for (int32 Attempt = 0; Attempt < 16; ++Attempt)
	{
		FString Description;
		if (!ChangeBlock(Program, BlockId, Description, Types))
		{
			Program = Original;
			OutDescription = Description;
			return false;
		}
		const TArray<FString> Added = NewUnusableTexts(Program, Original, Member, Type);
		if (Added.Num() == 0)
		{
			OutDescription = Description + Skipped;
			return true;
		}
		// 使えない行動に回った。理由を覚えて、さらに次へ回す。
		Skipped += FString::Printf(TEXT("（飛ばした：%s）"), *FString::Join(Added, TEXT(" / ")));
	}
	Program = Original;
	OutDescription = TEXT("この人が使える行動がほかにないので、変えませんでした") + Skipped;
	return false;
}
