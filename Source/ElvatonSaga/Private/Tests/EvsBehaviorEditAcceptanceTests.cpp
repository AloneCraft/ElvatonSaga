// 行動AIの編集画面（仕様書 14.07）と、行動プログラムの割り当て（仕様書 08.09）の受入の試験。
// 各節の「受入条件案」のうち、いまの実装（色付きの一覧の画面。DEC-110・111）で外から確かめられるものを確かめる。
// 確かめない案：折り畳み（作らない。利用者が決める）、削除の取り消し・パレットの分類（未確定）、マウスで引っ張る画面（DEC-111 で後回し）。
// 戦闘中の編集は、メニューが世界を止めるので常に止まった間の編集になる（DEC-037・175 ⑥）。この試験は止まった間の編集（メニューの操作が呼ぶ処理）を確かめる。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "HAL/FileManager.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsBehavior.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsPlayerControllerTestAccess.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsBehaviorEditAcceptance
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsBehaviorBlock MakeIf(int32 Id, EEvsCondition Condition, float Param, TArray<int32> Then, TArray<int32> Else = {})
	{
		FEvsBehaviorBlock Block;
		Block.Id = Id;
		Block.Kind = EEvsBlockKind::If;
		Block.Condition = Condition;
		Block.Param = Param;
		Block.Then = MoveTemp(Then);
		Block.Else = MoveTemp(Else);
		return Block;
	}

	FEvsBehaviorBlock MakeAct(int32 Id, EEvsAction Action)
	{
		FEvsBehaviorBlock Block;
		Block.Id = Id;
		Block.Kind = EEvsBlockKind::Action;
		Block.Action = Action;
		return Block;
	}

	bool SameProgram(const FEvsBehaviorProgram& A, const FEvsBehaviorProgram& B)
	{
		if (A.Name != B.Name || A.Root != B.Root || A.Blocks.Num() != B.Blocks.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < A.Blocks.Num(); ++Index)
		{
			const FEvsBehaviorBlock& X = A.Blocks[Index];
			const FEvsBehaviorBlock& Y = B.Blocks[Index];
			if (X.Id != Y.Id || X.Kind != Y.Kind || X.Condition != Y.Condition || X.Param != Y.Param || X.Action != Y.Action
				|| X.EnemyType != Y.EnemyType || X.Spell != Y.Spell || X.Then != Y.Then || X.Else != Y.Else)
			{
				return false;
			}
		}
		return true;
	}

	// 一覧に出る行（深さ・文）を 1 つの文字列にする。画面と中身が一致するかの比べに使う。
	FString LineTexts(const FEvsBehaviorProgram& Program)
	{
		FString Out;
		for (const FEvsBlockLine& Line : EvsBehaviorEdit::Flatten(Program))
		{
			Out += FString::Printf(TEXT("%d:%d:%s\n"), Line.BlockId, Line.Depth, *Line.Text);
		}
		return Out;
	}

	// 保存している構造で、ブロックを入れているブロックの番号（最上位は -1、どこにも入っていなければ -2）。
	int32 ParentOf(const FEvsBehaviorProgram& Program, int32 Id)
	{
		if (Program.Root.Contains(Id))
		{
			return -1;
		}
		for (const FEvsBehaviorBlock& Block : Program.Blocks)
		{
			if (Block.Then.Contains(Id) || Block.Else.Contains(Id))
			{
				return Block.Id;
			}
		}
		return -2;
	}

	// 一覧の見た目（深さと並び）が、保存している構造（親子）と一致しているか。一致していれば空、食い違えば理由。
	// すべてのブロックが 1 回ずつ出る（子の取り残しがない）・親が正しい（意図しない別の「もし」へ入っていない）ことを確かめる。
	FString ShapeProblem(const FEvsBehaviorProgram& Program)
	{
		const TArray<FEvsBlockLine> Lines = EvsBehaviorEdit::Flatten(Program);
		TSet<int32> Seen;
		for (int32 Index = 0; Index < Lines.Num(); ++Index)
		{
			const FEvsBlockLine& Line = Lines[Index];
			if (Line.BlockId < 0)
			{
				continue;
			}
			if (Seen.Contains(Line.BlockId))
			{
				return FString::Printf(TEXT("ブロック %d が一覧に 2 回出る"), Line.BlockId);
			}
			Seen.Add(Line.BlockId);
			const int32 Parent = ParentOf(Program, Line.BlockId);
			if (Parent == -2)
			{
				return FString::Printf(TEXT("ブロック %d がどこにもつながっていない"), Line.BlockId);
			}
			int32 ShownParent = -1;
			for (int32 Back = Index - 1; Line.Depth > 0 && Back >= 0; --Back)
			{
				if (Lines[Back].BlockId >= 0 && Lines[Back].Depth == Line.Depth - 1)
				{
					ShownParent = Lines[Back].BlockId;
					break;
				}
			}
			if (ShownParent != Parent)
			{
				return FString::Printf(TEXT("ブロック %d の親が、一覧では %d・保存では %d"), Line.BlockId, ShownParent, Parent);
			}
		}
		if (Seen.Num() != Program.Blocks.Num())
		{
			return FString::Printf(TEXT("一覧に出るブロック %d 個と、保存しているブロック %d 個が違う"), Seen.Num(), Program.Blocks.Num());
		}
		return FString();
	}

	bool Mentions(const FString& Text, std::initializer_list<const TCHAR*> Words)
	{
		for (const TCHAR* Word : Words)
		{
			if (!Text.Contains(Word))
			{
				return false;
			}
		}
		return true;
	}

	bool ErrorsMention(const TArray<FString>& Errors, const TCHAR* Text)
	{
		return Errors.ContainsByPredicate([Text](const FString& Error) { return Error.Contains(Text); });
	}

	const FEvsBehaviorBlock* FindBlock(const FEvsBehaviorProgram& Program, int32 Id)
	{
		return Program.Blocks.FindByPredicate([Id](const FEvsBehaviorBlock& B) { return B.Id == Id; });
	}
}

// 14.07.01（追加・移動・削除と、見た目の接続と保存構造の一致・型不一致の検出）、14.07.02（複数階層の移動・削除）、
// 14.07.03（複数の不正構造の特定・適用失敗後の旧設定・番号が変わらないこと）、08.09.01（人ごとの能力）、08.09.02（不正な編集の取り消し）の、
// ワールドのいらない部分。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBehaviorEditAcceptanceTest, "Evs.Game.BehaviorEdit.Acceptance", EvsBehaviorEditAcceptance::Flags)
bool FEvsBehaviorEditAcceptanceTest::RunTest(const FString& Parameters)
{
	using namespace EvsBehaviorEditAcceptance;
	FString Message;

	// ---- 14.07.01：追加・移動・削除で作り、見た目と保存構造が一致する ----
	FEvsBehaviorProgram Built;
	Built.Name = TEXT("accept_built");
	Built.Blocks = { MakeAct(1, EEvsAction::HoldPosition) };
	Built.Root = { 1 };
	int32 NewAction = -1;
	int32 NewIf = -1;
	TestTrue(TEXT("(01) 行動を足せる"), EvsBehaviorEdit::AddBlockAfter(Built, 1, EEvsBlockKind::Action, NewAction, Message));
	TestTrue(TEXT("(01) 「もし」を足せる"), EvsBehaviorEdit::AddBlockAfter(Built, NewAction, EEvsBlockKind::If, NewIf, Message));
	TestTrue(TEXT("(01) 足した順に最上位へ並ぶ"), Built.Root == TArray<int32>({ 1, NewAction, NewIf }));
	TestTrue(TEXT("(01) 足した「もし」は中身を持つ（空の「もし」は作れない）"), FindBlock(Built, NewIf) && FindBlock(Built, NewIf)->Then.Num() == 1);
	TestTrue(TEXT("(01) 動かせる"), EvsBehaviorEdit::MoveBlock(Built, NewIf, -1, Message));
	TestTrue(TEXT("(01) 動かした通りに並ぶ"), Built.Root == TArray<int32>({ 1, NewIf, NewAction }));
	TestEqual(TEXT("(01) 追加・移動のあと、一覧の見た目と保存構造が一致する"), ShapeProblem(Built), FString());
	TestTrue(TEXT("(01) 消せる"), EvsBehaviorEdit::RemoveBlock(Built, NewAction, Message));
	TestEqual(TEXT("(01) 消したあとも一致する"), ShapeProblem(Built), FString());
	{
		FEvsCompiledProgram Compiled;
		TArray<FString> Errors;
		TestTrue(TEXT("(01) 作ったプログラムは実行用へ変換できる"), EvsBehavior::Compile(Built, Compiled, Errors));
	}

	// 型の合わない接続（行動ブロックに子を付ける・存在しないブロックを指す）を検出し、ブロックの番号で言う。
	FEvsBehaviorProgram Mismatch = Built;
	Mismatch.Blocks[0].Then = { NewIf };	// 行動ブロック 1 に子
	Mismatch.Blocks.Add(MakeIf(50, EEvsCondition::OrderIs, 0.f, { 99 }));	// 存在しないブロック 99 を指す
	Mismatch.Root.Add(50);
	{
		FEvsCompiledProgram Compiled;
		TArray<FString> Errors;
		TestFalse(TEXT("(01) 型の合わない接続は変換を通らない"), EvsBehavior::Compile(Mismatch, Compiled, Errors));
		TestTrue(TEXT("(01) 行動ブロック 1 に子を付けたことを、番号で言う"), ErrorsMention(Errors, TEXT("行動ブロック 1 に子")));
		TestTrue(TEXT("(01) ブロック 50 が存在しないブロック 99 を指すことを、番号で言う"), ErrorsMention(Errors, TEXT("ブロック 50")) && ErrorsMention(Errors, TEXT("ブロック 99")));
	}

	// ---- 14.07.02：複数階層の移動・削除で、親子関係と表示が一致し、子の取り残しや別の「もし」への接続が起きない ----
	FEvsBehaviorProgram Nest;
	Nest.Name = TEXT("accept_nest");
	Nest.Blocks = { MakeIf(1, EEvsCondition::EnemyWithin, 10.f, { 4 }), MakeIf(2, EEvsCondition::SelfHpBelow, 50.f, { 5 }), MakeAct(3, EEvsAction::HoldPosition), MakeAct(4, EEvsAction::AttackNearest), MakeAct(5, EEvsAction::Retreat) };
	Nest.Root = { 1, 2, 3 };
	TestEqual(TEXT("(02) 始めの形が一致している"), ShapeProblem(Nest), FString());
	TestTrue(TEXT("(02) 行動 3 を、すぐ上の「もし」2 の中へ入れられる"), EvsBehaviorEdit::IndentBlock(Nest, 3, Message));
	TestTrue(TEXT("(02) 入ったのは、すぐ上の「もし」2 の中で、「もし」1 の中ではない（意図しない別の「もし」へ入らない）"),
		FindBlock(Nest, 2)->Then.Contains(3) && !FindBlock(Nest, 1)->Then.Contains(3) && Nest.Root == TArray<int32>({ 1, 2 }));
	TestEqual(TEXT("(02) 入れたあとも一致する"), ShapeProblem(Nest), FString());
	TestTrue(TEXT("(02) 「もし」2（中身ごと）を、「もし」1 の中へ入れられる（2 階層）"), EvsBehaviorEdit::IndentBlock(Nest, 2, Message));
	TestTrue(TEXT("(02) 中身（行動 3 と 5）は、「もし」2 について行き、取り残されない"),
		FindBlock(Nest, 1)->Then == TArray<int32>({ 4, 2 }) && FindBlock(Nest, 2)->Then == TArray<int32>({ 5, 3 }) && Nest.Root == TArray<int32>({ 1 }));
	TestEqual(TEXT("(02) 2 階層でも一致する"), ShapeProblem(Nest), FString());
	{
		const TArray<FEvsBlockLine> Lines = EvsBehaviorEdit::Flatten(Nest);
		const int32 Depth3 = Lines.IndexOfByPredicate([](const FEvsBlockLine& L) { return L.BlockId == 3; });
		TestTrue(TEXT("(02) 行動 3 の深さは 2（外側の「もし」1 の中の、内側の「もし」2 の中）"), Depth3 != INDEX_NONE && Lines[Depth3].Depth == 2);
	}
	TestTrue(TEXT("(02) 行動 3 を「もし」2 の外へ出せる"), EvsBehaviorEdit::OutdentBlock(Nest, 3, Message));
	TestTrue(TEXT("(02) 出た先は、「もし」2 のすぐ後ろ（「もし」1 の中）"), FindBlock(Nest, 1)->Then == TArray<int32>({ 4, 2, 3 }) && !FindBlock(Nest, 2)->Then.Contains(3));
	TestEqual(TEXT("(02) 出したあとも一致する"), ShapeProblem(Nest), FString());
	{
		// 断る場合は、元のまま。
		const FEvsBehaviorProgram Same = Nest;
		TestFalse(TEXT("(02) いちばん上のブロックは、中へ入れられない"), EvsBehaviorEdit::IndentBlock(Nest, 1, Message));
		TestTrue(TEXT("(02) 断ったあとは元のまま"), SameProgram(Nest, Same));
	}
	{
		FEvsBehaviorProgram Plain;
		Plain.Name = TEXT("accept_plain");
		Plain.Blocks = { MakeAct(1, EEvsAction::HoldPosition), MakeAct(2, EEvsAction::AttackNearest) };
		Plain.Root = { 1, 2 };
		const FEvsBehaviorProgram Before = Plain;
		TestFalse(TEXT("(02) すぐ上が行動なら、中へ入れられない"), EvsBehaviorEdit::IndentBlock(Plain, 2, Message));
		TestTrue(TEXT("(02) 断る理由に、上のブロックの番号が出る"), Message.Contains(TEXT("ブロック 1")));
		TestTrue(TEXT("(02) 断ったあとは元のまま"), SameProgram(Plain, Before));
		TestFalse(TEXT("(02) いちばん外側のブロックは、外へ出せない"), EvsBehaviorEdit::OutdentBlock(Plain, 2, Message));
		TestTrue(TEXT("(02) 断ったあとも元のまま"), SameProgram(Plain, Before));
	}
	{
		// 中身が 1 つだけの「もし」から出すと、「もし」が空になって成り立たない。断って元のまま、どの「もし」かを言う。
		FEvsBehaviorProgram Single;
		Single.Name = TEXT("accept_single");
		Single.Blocks = { MakeIf(1, EEvsCondition::OrderIs, 0.f, { 2 }), MakeAct(2, EEvsAction::HoldPosition), MakeAct(3, EEvsAction::AttackNearest) };
		Single.Root = { 1, 3 };
		const FEvsBehaviorProgram Before = Single;
		TestFalse(TEXT("(02) 「もし」の中身が空になる出し方は断る"), EvsBehaviorEdit::OutdentBlock(Single, 2, Message));
		TestTrue(TEXT("(02) 空になる「もし」の番号（1）が出る"), Message.Contains(TEXT("ブロック 1")));
		TestTrue(TEXT("(02) 断ったあとは元のまま"), SameProgram(Single, Before) && ShapeProblem(Single).IsEmpty());
		TestFalse(TEXT("(02) 「もし」の最後の 1 つは消せない"), EvsBehaviorEdit::RemoveBlock(Single, 2, Message));
		TestTrue(TEXT("(02) 消せない理由に、空になる「もし」の番号が出る"), Message.Contains(TEXT("ブロック 1")));
		TestTrue(TEXT("(02) 断ったあとも元のまま"), SameProgram(Single, Before));
		TestTrue(TEXT("(02) 「もし」ごと消すと、中身も消える（子が取り残されない）"), EvsBehaviorEdit::RemoveBlock(Single, 1, Message) && Single.Blocks.Num() == 1 && Single.Root == TArray<int32>({ 3 }));
		TestEqual(TEXT("(02) 消したあとも一致する"), ShapeProblem(Single), FString());
	}
	{
		// 入れ子の深さの上限（8 段）。ブロック 9 個の「もし」を下から順に入れていくと、上限を超える手前で断られる。
		FEvsBehaviorProgram Deep;
		Deep.Name = TEXT("accept_deep");
		for (int32 Id = 1; Id <= 9; ++Id)
		{
			Deep.Blocks.Add(MakeIf(Id, EEvsCondition::OrderIs, 0.f, { 10 + Id }));
			Deep.Root.Add(Id);
		}
		for (int32 Id = 1; Id <= 9; ++Id)
		{
			Deep.Blocks.Add(MakeAct(10 + Id, EEvsAction::HoldPosition));
		}
		bool bAllIn = true;
		for (int32 Id = 9; Id >= 4; --Id)
		{
			bAllIn &= EvsBehaviorEdit::IndentBlock(Deep, Id, Message);
		}
		TestTrue(TEXT("(02) 上限の手前までは、順に入れられる"), bAllIn && ShapeProblem(Deep).IsEmpty());
		const FEvsBehaviorProgram Before = Deep;
		TestFalse(TEXT("(02) 上限を超える入れ方は断る"), EvsBehaviorEdit::IndentBlock(Deep, 3, Message));
		TestTrue(TEXT("(02) 理由に、深すぎることが出る"), Message.Contains(TEXT("深すぎ")));
		TestTrue(TEXT("(02) 断ったあとは元のまま"), SameProgram(Deep, Before));
	}

	// ---- 14.07.03・08.09.02：複数の不正構造をそれぞれ特定でき、直そうとしても元のまま ----
	FEvsBehaviorProgram Broken;
	Broken.Name = TEXT("accept_broken");
	Broken.Blocks = {
		MakeIf(1, EEvsCondition::OrderIs, 0.f, { 2 }),
		MakeAct(2, EEvsAction::HoldPosition),
		MakeIf(3, EEvsCondition::OrderIs, 0.f, {}),		// 中身が空
		MakeAct(4, EEvsAction::None),						// 行動が未設定
		MakeIf(5, EEvsCondition::OrderIs, 0.f, { 42 }),	// 存在しないブロックを指す
		MakeAct(7, EEvsAction::AttackNearest),
		MakeAct(7, EEvsAction::FollowLeader),				// 番号が重複
	};
	Broken.Blocks[1].Then = { 7 };							// 行動ブロック 2 に子
	Broken.Root = { 1, 3, 4, 5 };
	{
		FEvsCompiledProgram Compiled;
		TArray<FString> Errors;
		TestFalse(TEXT("(03) 不正な構造は変換を通らない"), EvsBehavior::Compile(Broken, Compiled, Errors));
		TestTrue(TEXT("(03) 行動ブロック 2 に子が付いていることを特定する"), ErrorsMention(Errors, TEXT("行動ブロック 2 に子")));
		TestTrue(TEXT("(03) 「もし」3 の中身が空なことを特定する"), ErrorsMention(Errors, TEXT("ブロック 3 の中身が空")));
		TestTrue(TEXT("(03) 行動ブロック 4 の行動が未設定なことを特定する"), ErrorsMention(Errors, TEXT("行動ブロック 4 の行動が未設定")));
		TestTrue(TEXT("(03) ブロック 5 が存在しないブロック 42 を指すことを特定する"), ErrorsMention(Errors, TEXT("ブロック 5")) && ErrorsMention(Errors, TEXT("ブロック 42")));
		TestTrue(TEXT("(03) 番号 7 の重複を特定する"), ErrorsMention(Errors, TEXT("ID 7 が重複")));
		TestTrue(TEXT("(03) 1 つの不正で止めず、すべて挙げる（5 つ）"), Errors.Num() >= 5);
	}
	{
		// 直そうとして成り立たなくなる操作は断り、元のまま（08.09.02）。理由にブロックの番号が出る。
		FEvsBehaviorProgram Good;
		Good.Name = TEXT("accept_good");
		Good.Blocks = { MakeIf(1, EEvsCondition::OrderIs, 0.f, { 2 }, { 3 }), MakeAct(2, EEvsAction::HoldPosition), MakeAct(3, EEvsAction::AttackNearest) };
		Good.Root = { 1 };
		const FEvsBehaviorProgram Before = Good;
		TestTrue(TEXT("(03) 「なら」の中を空にするのは、「そうでなければ」があれば成り立つ"), EvsBehaviorEdit::RemoveBlock(Good, 2, Message));
		TestFalse(TEXT("(03) 残った 1 つも消すと、「もし」が空になる。断る"), EvsBehaviorEdit::RemoveBlock(Good, 3, Message));
		TestTrue(TEXT("(03) 理由に「もし」の番号が出る"), Message.Contains(TEXT("ブロック 1")));
		TestEqual(TEXT("(03) 断ったあとも、一覧と構造は一致している"), ShapeProblem(Good), FString());
		TestFalse(TEXT("(03) 最初とは違う（成り立った 1 つ目の削除は効いている）"), SameProgram(Good, Before));
		TestEqual(TEXT("(03) 断られた 2 つ目の削除は、中身を変えていない（ブロックは 2 つ）"), Good.Blocks.Num(), 2);
	}

	// 番号は動かしても変わらない：実行結果のブロックの番号で、一覧の行を引いても、別のブロックを指さない（版の違う画面でも同じ）。
	FEvsBehaviorProgram Stable;
	Stable.Name = TEXT("accept_stable");
	Stable.Blocks = { MakeIf(1, EEvsCondition::EnemyWithin, 10.f, { 3 }), MakeAct(2, EEvsAction::FollowLeader), MakeAct(3, EEvsAction::AttackNearest) };
	Stable.Root = { 1, 2 };
	auto ResultLineText = [](const FEvsBehaviorProgram& Program, int32& OutBlockId) -> FString
	{
		FEvsCompiledProgram Compiled;
		TArray<FString> Errors;
		if (!EvsBehavior::Compile(Program, Compiled, Errors))
		{
			return FString();
		}
		FEvsBehaviorInput Input;	// 敵がいない：「もし」は偽 → 次の行動（追従）
		const FEvsBehaviorResult Result = EvsBehavior::Evaluate(Compiled, Input);
		OutBlockId = Result.BlockId;
		const TArray<FEvsBlockLine> Lines = EvsBehaviorEdit::Flatten(Program);
		const FEvsBlockLine* Found = Lines.FindByPredicate([&Result](const FEvsBlockLine& L) { return L.BlockId == Result.BlockId; });
		return Found ? Found->Text : FString();
	};
	int32 IdBefore = -1;
	const FString TextBefore = ResultLineText(Stable, IdBefore);
	TestTrue(TEXT("(03) 動かす前：実行結果のブロックは、一覧の「付いていく」の行"), IdBefore == 2 && TextBefore == EvsBehaviorEdit::ActionName(EEvsAction::FollowLeader));
	TestTrue(TEXT("(03) 動かす"), EvsBehaviorEdit::MoveBlock(Stable, 2, -1, Message));
	int32 IdAfter = -1;
	const FString TextAfter = ResultLineText(Stable, IdAfter);
	TestTrue(TEXT("(03) 動かしたあと：番号は変わらず、同じブロック（付いていく）の行を指す"), IdAfter == 2 && TextAfter == TextBefore);

	// ---- 08.09.01：人ごとの能力。能力の無い行動は、ブロックの番号と場所つきで挙げ、複製しても能力は増えない ----
	FEvsUnitTypeDef Fighter;
	Fighter.Id = TEXT("accept_fighter");
	FEvsUnitTypeDef Healer;
	Healer.Id = TEXT("accept_healer");
	Healer.HealPower = 30.f;
	Healer.Spells = { TEXT("flare") };
	FEvsPartyMember Jino;
	Jino.PersonId = 3;
	Jino.Name = TEXT("ジノー");
	Jino.UnitType = Fighter.Id;
	FEvsPartyMember Karon;
	Karon.PersonId = 4;
	Karon.Name = TEXT("カロン");
	Karon.UnitType = Healer.Id;

	// 支援役向けの設定（回復と魔法を含む）。
	FEvsBehaviorProgram Support;
	Support.Name = TEXT("accept_support");
	Support.Blocks = { MakeIf(1, EEvsCondition::AllyHpBelow, 50.f, { 2 }), MakeAct(2, EEvsAction::HealWeakestAlly), MakeIf(3, EEvsCondition::EnemiesAtLeast, 3.f, { 4 }), MakeAct(4, EEvsAction::CastSpell), MakeAct(5, EEvsAction::AttackNearest) };
	Support.Root = { 1, 3, 5 };
	{
		TArray<EvsBehaviorEdit::FEvsBlockIssue> Issues = EvsBehaviorEdit::FindUnusableBlocks(Support, Jino, Fighter);
		TestEqual(TEXT("(08.09.01) 前衛に支援役向けの設定を複製すると、使えない行動は 2 つ（回復と魔法）"), Issues.Num(), 2);
		TestTrue(TEXT("(08.09.01) ブロック 2（回復）が、「もし」1 の「なら」の中にあると言う"), Issues.ContainsByPredicate([](const EvsBehaviorEdit::FEvsBlockIssue& I) { return I.BlockId == 2 && Mentions(I.Text, { TEXT("ブロック 2"), TEXT("ブロック 1 の「なら」の中"), TEXT("ジノー") }); }));
		TestTrue(TEXT("(08.09.01) ブロック 4（魔法）が、「もし」3 の「なら」の中にあると言う"), Issues.ContainsByPredicate([](const EvsBehaviorEdit::FEvsBlockIssue& I) { return I.BlockId == 4 && Mentions(I.Text, { TEXT("ブロック 4"), TEXT("ブロック 3 の「なら」の中"), TEXT("魔法を持っていません") }); }));
		TestEqual(TEXT("(08.09.01) 支援役本人には、使えない行動はない"), EvsBehaviorEdit::FindUnusableBlocks(Support, Karon, Healer).Num(), 0);
		TestTrue(TEXT("(08.09.01) 複製しても、ジノーの能力は増えない（魔法なし・回復の力なし）"), EvsScroll::SpellsOf(Jino, &Fighter).Num() == 0 && Fighter.HealPower == 0.f && Jino.LearnedSpells.Num() == 0);

		// 魔法を覚えれば、魔法の分だけ使えるようになる（回復は使えないまま）。
		FEvsPartyMember Learned = Jino;
		Learned.LearnedSpells = { TEXT("flare") };
		Issues = EvsBehaviorEdit::FindUnusableBlocks(Support, Learned, Fighter);
		TestTrue(TEXT("(08.09.01) 魔法を覚えると、使えない行動は回復（ブロック 2）だけ"), Issues.Num() == 1 && Issues[0].BlockId == 2);
		// 唱える魔法を決めたブロックは、その魔法を覚えている必要がある。
		FEvsBehaviorProgram Chosen = Support;
		Chosen.Blocks[3].Spell = TEXT("zan");
		TestTrue(TEXT("(08.09.01) 覚えていない魔法を決めたブロックを挙げる"), EvsBehaviorEdit::FindUnusableBlocks(Chosen, Learned, Fighter).ContainsByPredicate([](const EvsBehaviorEdit::FEvsBlockIssue& I) { return I.BlockId == 4 && I.Text.Contains(TEXT("zan")); }));
	}
	{
		// 変えた結果、使えない行動が増えるなら断って元のまま。もとからあったものは咎めない（直せるように）。
		FEvsBehaviorProgram Before = Support;
		FEvsBehaviorProgram After = Support;
		After.Blocks.Add(MakeAct(6, EEvsAction::BuffAllies));
		After.Root.Add(6);
		TestFalse(TEXT("(08.09.02) 前衛が使えない行動（強化）を足すと断る"), EvsBehaviorEdit::KeepIfUsable(After, Before, Jino, Fighter, Message));
		TestTrue(TEXT("(08.09.02) 断る理由に、そのブロックの番号が出る"), Message.Contains(TEXT("ブロック 6")));
		TestTrue(TEXT("(08.09.02) 断ったあとは元のまま"), SameProgram(After, Before));
		FEvsBehaviorProgram Fixed = Support;
		Fixed.Blocks[1].Action = EEvsAction::AttackNearest;
		TestTrue(TEXT("(08.09.02) もとからある使えない行動（回復）を別の行動へ直す途中は断らない"), EvsBehaviorEdit::KeepIfUsable(Fixed, Support, Jino, Fighter, Message));
	}
	{
		// 行動を次へ回すとき、使えない行動は飛ばす。飛ばしたブロックの番号が理由に出る。
		FEvsBehaviorProgram Wait;
		Wait.Name = TEXT("accept_wait");
		Wait.Blocks = { MakeAct(1, EEvsAction::HoldPosition) };
		Wait.Root = { 1 };
		FEvsBehaviorProgram ForKaron = Wait;
		TestTrue(TEXT("(08.09.01) 支援役は、待つの次の回復へ回せる"), EvsBehaviorEdit::ChangeBlockFor(ForKaron, 1, Message, nullptr, Karon, Healer) && ForKaron.Blocks[0].Action == EEvsAction::HealWeakestAlly && !Message.Contains(TEXT("飛ばした")));
		TestTrue(TEXT("(08.09.01) 前衛は、回復・治療・強化・魔法を飛ばして下がるへ回る"), EvsBehaviorEdit::ChangeBlockFor(Wait, 1, Message, nullptr, Jino, Fighter) && Wait.Blocks[0].Action == EEvsAction::Retreat);
		TestTrue(TEXT("(08.09.01) 飛ばした理由に、ブロックの番号が出る"), Mentions(Message, { TEXT("飛ばした"), TEXT("ブロック 1") }));
	}

	// ---- 08.09：この人だけのプログラムの規則 ----
	{
		FEvsBehaviorProgram Role;
		Role.Name = TEXT("companion_guard");
		Role.Blocks = { MakeAct(1, EEvsAction::FollowLeader) };
		Role.Root = { 1 };
		TArray<FEvsBehaviorProgram> Programs = { Role };
		FEvsPartyMember Member = Jino;
		Member.BehaviorOverride = TEXT("companion_guard");	// 役割で選んだ共有のプログラム（この人だけのものではない）
		FString Error;
		TestTrue(TEXT("(08.09) 役割の共有のプログラムを選んでいる人でも、上書きは外せる"), EvsBehaviorEdit::ClearPersonalProgram(Programs, Member, Error));
		TestTrue(TEXT("(08.09) そのとき、ほかの人も使う共有のプログラムは一覧に残る"), Programs.Num() == 1 && Programs[0].Name == TEXT("companion_guard"));
		int32 PersonId = -1;
		TestTrue(TEXT("(08.09) person_7 は人物 7 のもの"), EvsBehaviorEdit::PersonIdOfProgram(TEXT("person_7"), PersonId) && PersonId == 7);
		TestFalse(TEXT("(08.09) 役割のプログラムは、誰のものでもない"), EvsBehaviorEdit::PersonIdOfProgram(TEXT("companion_guard"), PersonId));
		TestFalse(TEXT("(08.09) 数でない名前も、誰のものでもない"), EvsBehaviorEdit::PersonIdOfProgram(TEXT("person_x"), PersonId) || EvsBehaviorEdit::PersonIdOfProgram(TEXT("person_"), PersonId));
	}

	// ---- 08.09.03：読み込み後の再評価。成り立たない保存は使わず、元の設定が動き、理由にブロックの番号が出る ----
	{
		FEvsBehaviorProgram MasterA;
		MasterA.Name = TEXT("master_a");
		MasterA.Blocks = { MakeAct(1, EEvsAction::AttackNearest) };
		MasterA.Root = { 1 };
		FEvsBehaviorProgram MasterB = MasterA;
		MasterB.Name = TEXT("master_b");
		FEvsBehaviorProgram SavedA = MasterA;			// 保存で壊れた：存在しないブロックを指す
		SavedA.Blocks.Add(MakeIf(2, EEvsCondition::OrderIs, 0.f, { 77 }));
		SavedA.Root.Add(2);
		FEvsBehaviorProgram SavedC = MasterA;			// 保存にしかない（この人だけ）、正しい
		SavedC.Name = TEXT("person_9");
		SavedC.Blocks[0].Action = EEvsAction::HoldPosition;
		FEvsBehaviorProgram SavedD = SavedA;			// 保存にしかなく、壊れている
		SavedD.Name = TEXT("person_10");
		TArray<FString> Errors;
		const TArray<FEvsBehaviorProgram> Merged = EvsBehaviorEdit::MergeValidPrograms({ MasterA, MasterB }, { SavedA, SavedC, SavedD }, Errors);
		TestEqual(TEXT("(08.09.03) 壊れた保存 2 つの理由が出る"), Errors.Num(), 2);
		TestTrue(TEXT("(08.09.03) 理由に、悪いブロックの番号（2）と指す先（77）が出る"), ErrorsMention(Errors, TEXT("ブロック 2")) && ErrorsMention(Errors, TEXT("ブロック 77")));
		const FEvsBehaviorProgram* A = Merged.FindByPredicate([](const FEvsBehaviorProgram& P) { return P.Name == TEXT("master_a"); });
		TestTrue(TEXT("(08.09.03) 壊れた保存の代わりに、マスターの元の設定が残る"), A && SameProgram(*A, MasterA));
		TestTrue(TEXT("(08.09.03) 正しい保存の個別のプログラムは残り、壊れた個別のプログラムは使わない"),
			Merged.ContainsByPredicate([](const FEvsBehaviorProgram& P) { return P.Name == TEXT("person_9"); }) && !Merged.ContainsByPredicate([](const FEvsBehaviorProgram& P) { return P.Name == TEXT("person_10"); }));
		TestTrue(TEXT("(08.09.03) 保存にないマスターのプログラムも残る"), Merged.ContainsByPredicate([](const FEvsBehaviorProgram& P) { return P.Name == TEXT("master_b"); }));
	}
	return true;
}

// 14.07（「仲間」の欄で選んだ人の引き継ぎ・この人だけのプログラムを作る／やめる・適用失敗後の旧設定）、
// 08.09.01〜03（人ごとの能力・取り消し・保存して読み込んだ後の一致）の、試験用のワールドでの部分。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBehaviorEditAcceptanceLoopTest, "Evs.Game.BehaviorEdit.AcceptanceLoop", EvsBehaviorEditAcceptance::Flags)
bool FEvsBehaviorEditAcceptanceLoopTest::RunTest(const FString& Parameters)
{
	using namespace EvsBehaviorEditAcceptance;
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UGameInstance* GameInstance = World->GetGameInstance();
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	UEvsBehaviorEditSubsystem* Edit = GameInstance->GetSubsystem<UEvsBehaviorEditSubsystem>();
	UEvsPartySubsystem* Party = GameInstance->GetSubsystem<UEvsPartySubsystem>();
	const UEvsMasterDataSubsystem* Master = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
	if (!TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("人物の仕組み"), Units) || !TestNotNull(TEXT("行動の編集の仕組み"), Edit)
		|| !TestNotNull(TEXT("名簿"), Party) || !TestNotNull(TEXT("マスターデータ"), Master))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	const int32 JinoId = 3;		// ジノー：魔法も回復の力も持たない（comp_jino）
	const int32 KaronId = 4;	// カロン：支援役（comp_karon）
	const int32 ZenId = 7;		// ゼン：魔導師（comp_zen）
	GameMode->AddPeopleToRoster({ 2, 3, 4, 5, 6, 7, 8, 9 });	// 始めの名簿にはいないので足す（DEC-355(1)）
	if (!TestTrue(TEXT("ジノー・カロン・ゼンが名簿にいる"), EvsParty::Find(Party->GetRoster(), JinoId) && EvsParty::Find(Party->GetRoster(), KaronId) && EvsParty::Find(Party->GetRoster(), ZenId)))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	auto SelectedProgram = [Edit]() -> const FEvsBehaviorProgram& { return Edit->GetPrograms()[Edit->GetSelectedProgram()]; };
	auto FindProgram = [Edit](const TCHAR* Name) -> const FEvsBehaviorProgram* { return Edit->GetPrograms().FindByPredicate([Name](const FEvsBehaviorProgram& P) { return P.Name == Name; }); };
	// 選んでいるプログラムの、そのブロックの行へカーソルを動かす。
	auto Aim = [Edit, &SelectedProgram](int32 BlockId)
	{
		const TArray<FEvsBlockLine> Lines = EvsBehaviorEdit::Flatten(SelectedProgram());
		const int32 At = Lines.IndexOfByPredicate([BlockId](const FEvsBlockLine& L) { return L.BlockId == BlockId; });
		if (At != INDEX_NONE)
		{
			Edit->MoveCursor(At - Edit->GetSelectedLine());
		}
		return At != INDEX_NONE;
	};
	FString Message;
	FString Error;

	// ---- 14.07：「仲間」の欄で選んだ人を、「行動」の欄が引き継ぐ ----
	Party->SelectPerson(JinoId);
	TestTrue(TEXT("(引き継ぎ) ジノーを選ぶと、その人のプログラムが選ばれる"), Edit->FollowPerson(JinoId) && SelectedProgram().Name == TEXT("companion_fighter"));
	Party->SelectPerson(KaronId);
	TestTrue(TEXT("(引き継ぎ) カロン（支援役）に替えると、支援役のプログラムが選ばれる"), Edit->FollowPerson(KaronId) && SelectedProgram().Name == TEXT("companion_support"));
	Party->SelectPerson(ZenId);
	TestTrue(TEXT("(引き継ぎ) ゼン（魔導師）に替えると、魔導師のプログラムが選ばれる"), Edit->FollowPerson(ZenId) && SelectedProgram().Name == TEXT("companion_mage"));
	Party->SelectPerson(GameMode->GetProtagonistPersonId());
	TestFalse(TEXT("(引き継ぎ) 主人公は行動プログラムで動かないので、選びは変わらない"), Edit->FollowPerson(GameMode->GetProtagonistPersonId()));
	TestTrue(TEXT("(引き継ぎ) 選んだ人は覚える（主人公）・プログラムの選びはそのまま"), Edit->GetFollowedPerson() == GameMode->GetProtagonistPersonId() && SelectedProgram().Name == TEXT("companion_mage"));

	// ---- この人だけのプログラムを作る（ジノー）----
	Party->SelectPerson(JinoId);
	Edit->FollowPerson(JinoId);
	const FEvsBehaviorProgram RoleBefore = *FindProgram(TEXT("companion_fighter"));
	const int32 ProgramCountBefore = Edit->GetPrograms().Num();
	TestTrue(FString::Printf(TEXT("(作る) ジノーだけのプログラムを作れる（%s）"), *Message), GameMode->MakePersonalBehaviorForSelected(Message));
	TestTrue(TEXT("(作る) 名簿の上書きの欄が person_3 になる"), EvsParty::Find(Party->GetRoster(), JinoId)->BehaviorOverride == TEXT("person_3"));
	TestTrue(TEXT("(作る) 編集の一覧に person_3 が増え、それが選ばれる"), Edit->GetPrograms().Num() == ProgramCountBefore + 1 && SelectedProgram().Name == TEXT("person_3"));
	TestTrue(TEXT("(作る) 中身は役割のプログラムの写し"), [&]() { FEvsBehaviorProgram Copy = *FindProgram(TEXT("person_3")); Copy.Name = RoleBefore.Name; return SameProgram(Copy, RoleBefore); }());
	TestTrue(TEXT("(作る) 動いている人物の側にも person_3 が登録される"), Units->FindBehaviorProgram(TEXT("person_3")) != INDEX_NONE);
	TestTrue(TEXT("(作る) 役割のプログラムは変わらない"), SameProgram(*FindProgram(TEXT("companion_fighter")), RoleBefore));
	TestTrue(TEXT("(作る) 作ったあとのジノーの使うプログラムは person_3"), Edit->ProgramNameOfPerson(JinoId) == TEXT("person_3"));
	TestTrue(TEXT("(作る) もう一度作っても二重にならない"), GameMode->MakePersonalBehaviorForSelected(Message) && Edit->GetPrograms().Num() == ProgramCountBefore + 1 && Message.Contains(TEXT("もう")));

	// 主人公には作らない。
	{
		Party->SelectPerson(GameMode->GetProtagonistPersonId());
		const int32 Count = Edit->GetPrograms().Num();
		TestFalse(TEXT("(作る) 主人公には作れない"), GameMode->MakePersonalBehaviorForSelected(Message));
		TestTrue(TEXT("(作る) 断る理由に主人公と出る・何も増えない・名簿も変わらない"), Message.Contains(TEXT("主人公")) && Edit->GetPrograms().Num() == Count
			&& EvsParty::Find(Party->GetRoster(), GameMode->GetProtagonistPersonId())->BehaviorOverride.IsEmpty());
		Party->SelectPerson(JinoId);
		Edit->FollowPerson(JinoId);
	}

	// ---- 08.09.01：ジノーだけのプログラムでは、使えない行動へ回さない（飛ばして、番号を理由に出す）----
	{
		const FEvsBehaviorProgram& Personal = SelectedProgram();
		const FEvsBehaviorBlock* Follow = Personal.Blocks.FindByPredicate([](const FEvsBehaviorBlock& B) { return B.Kind == EEvsBlockKind::Action && B.Action == EEvsAction::FollowLeader; });
		if (TestNotNull(TEXT("(能力) 付いていく行動のブロックがある"), Follow))
		{
			const int32 FollowId = Follow->Id;
			FEvsBehaviorProgram Changed;
			TestTrue(TEXT("(能力) 行を選べる"), Aim(FollowId));
			TestTrue(FString::Printf(TEXT("(能力) 1 回目：付いていく → 待つ（%s）"), *Message), Edit->ChangeSelected(Changed, Message) && FindBlock(Changed, FollowId)->Action == EEvsAction::HoldPosition);
			TestTrue(TEXT("(能力) 動いている人物へ反映できる"), GameMode->ApplyBehaviorProgram(Changed, Error));
			TestTrue(FString::Printf(TEXT("(能力) 2 回目：待つ → 下がる。使えない回復・治療・強化・魔法は飛ばす（%s）"), *Message), Edit->ChangeSelected(Changed, Message) && FindBlock(Changed, FollowId)->Action == EEvsAction::Retreat);
			TestTrue(TEXT("(能力) 飛ばした理由に、ブロックの番号（と魔法を持っていないこと）が出る"), Message.Contains(TEXT("飛ばした")) && Message.Contains(FString::Printf(TEXT("ブロック %d"), FollowId)) && Message.Contains(TEXT("魔法を持っていません")));
			TestTrue(TEXT("(能力) ジノーのプログラムに、使えない行動は 1 つも無い"), EvsBehaviorEdit::FindUnusableBlocks(SelectedProgram(), *EvsParty::Find(Party->GetRoster(), JinoId), *Master->Get().FindUnitType(TEXT("comp_jino"))).Num() == 0);
			TestTrue(TEXT("(能力) 動いている人物へ反映できる"), GameMode->ApplyBehaviorProgram(Changed, Error));
		}
	}

	// ---- 支援役向けの設定を前衛へ複製する：能力は増えず、使えない行動と場所がブロック単位で分かる ----
	TestTrue(TEXT("(複製) いったん、この人だけのプログラムをやめる"), (Party->SelectPerson(JinoId), GameMode->ClearPersonalBehaviorForSelected(Message)));
	TestTrue(TEXT("(複製) やめると上書きが空に戻り、person_3 は一覧から消える"), EvsParty::Find(Party->GetRoster(), JinoId)->BehaviorOverride.IsEmpty() && FindProgram(TEXT("person_3")) == nullptr && Edit->GetPrograms().Num() == ProgramCountBefore);
	TestTrue(TEXT("(複製) やめたあと、役割のプログラム（companion_fighter）が選ばれる"), SelectedProgram().Name == TEXT("companion_fighter") && Edit->ProgramNameOfPerson(JinoId) == TEXT("companion_fighter"));
	TestFalse(TEXT("(複製) この人だけのプログラムが無い人には、やめる操作はできない"), GameMode->ClearPersonalBehaviorForSelected(Message));
	{
		// 役割を支援役にして（支援役のプログラムを選んで）から、それを写して個別のプログラムを作る。
		FEvsPartyRoster Roster = Party->GetRoster();
		TestTrue(TEXT("(複製) ジノーの役割を支援役にできる"), EvsParty::SetRole(Roster, JinoId, TEXT("ally_healer"), Master->Get().UnitTypes, Error));
		Party->SetRoster(Roster);
		Edit->FollowPerson(JinoId);
		TestTrue(TEXT("(複製) 支援役のプログラム（companion_support）が選ばれる"), SelectedProgram().Name == TEXT("companion_support"));
		TestEqual(TEXT("(複製) 共有のプログラムを選んでいるだけの間は、使えない行動の指摘は出る（引き継いだ人の分）"), Edit->DescribeViewedIssues().Num(), 4);
		const FEvsBehaviorProgram SupportBefore = *FindProgram(TEXT("companion_support"));
		TestTrue(TEXT("(複製) 写して、ジノーだけのプログラムを作れる（直せるように、作る）"), GameMode->MakePersonalBehaviorForSelected(Message));
		TestTrue(TEXT("(複製) 使えない行動を、ブロックの番号つきで知らせる（回復 2・強化 7・治療 10・魔法 12）"),
			Mentions(Message, { TEXT("使えない行動があります"), TEXT("ブロック 2"), TEXT("ブロック 7"), TEXT("ブロック 10"), TEXT("ブロック 12") }));
		TestEqual(TEXT("(複製) 一覧にも、使えない行動が 4 つ出る"), Edit->DescribeViewedIssues().Num(), 4);
		TestTrue(TEXT("(複製) ジノーの能力は増えない（魔法・回復の力・覚えた魔法）"),
			EvsScroll::SpellsOf(*EvsParty::Find(Party->GetRoster(), JinoId), Master->Get().FindUnitType(TEXT("comp_jino"))).Num() == 0 && Master->Get().FindUnitType(TEXT("comp_jino"))->HealPower == 0.f);
		TestTrue(TEXT("(複製) 支援役のプログラムは変わらない"), SameProgram(*FindProgram(TEXT("companion_support")), SupportBefore));

		// 使えない行動を直す：魔法の行動（ブロック 12）だけを消すと、「もし」11 が空になるので断る。番号が理由に出る。
		const FEvsBehaviorProgram PersonalBefore = SelectedProgram();
		FEvsBehaviorProgram Changed;
		TestTrue(TEXT("(取り消し) ブロック 12 の行を選べる"), Aim(12));
		TestFalse(TEXT("(取り消し) 最後の 1 つの行動だけを消すと、「もし」が空になるので断る"), Edit->RemoveSelected(Changed, Message));
		TestTrue(TEXT("(取り消し) 理由に「もし」の番号（11）が出る"), Message.Contains(TEXT("ブロック 11")));
		TestTrue(TEXT("(取り消し) 断ったあとは元のまま（編集中の中身）"), SameProgram(SelectedProgram(), PersonalBefore));
		TestTrue(TEXT("(取り消し) 「もし」11 ごとなら消せる（もとからあった使えない行動は、咎められない）"), Aim(11) && Edit->RemoveSelected(Changed, Message) && GameMode->ApplyBehaviorProgram(Changed, Error));
		TestEqual(TEXT("(複製) 使えない行動が 3 つへ減る"), Edit->DescribeViewedIssues().Num(), 3);
		TestEqual(TEXT("(02) 編集したあとも、一覧の見た目と保存構造が一致する"), ShapeProblem(SelectedProgram()), FString());
	}

	// ---- 14.07.03：適用に失敗しても、元の設定のまま動く ----
	{
		const int32 Index = Units->FindBehaviorProgram(TEXT("person_3"));
		if (TestTrue(TEXT("(適用失敗) 動いている側に person_3 がある"), Index != INDEX_NONE))
		{
			const FEvsCompiledProgram Running = Units->GetPrograms()[Index];
			FEvsBehaviorProgram Bad = SelectedProgram();
			const FEvsBehaviorBlock Duplicate = Bad.Blocks[0];
			Bad.Blocks.Add(Duplicate);	// 番号の重複
			TestFalse(TEXT("(適用失敗) 不正なプログラムは反映できない"), GameMode->ApplyBehaviorProgram(Bad, Error));
			TestTrue(TEXT("(適用失敗) 理由に、悪いブロックの番号が出る"), Error.Contains(FString::Printf(TEXT("ID %d が重複"), Bad.Blocks[0].Id)));
			const FEvsCompiledProgram& After = Units->GetPrograms()[Index];
			TestTrue(TEXT("(適用失敗) 動いているプログラムは元のまま（ブロックと続きの数が同じ）"), After.Blocks.Num() == Running.Blocks.Num() && After.Links == Running.Links && After.Root == Running.Root);
			FEvsBehaviorInput Near;
			Near.bHasEnemy = true;
			Near.EnemyDistanceCm = 300.f;
			Near.Order = EEvsPartyOrder::Attack;
			FEvsBehaviorInput Far;
			Far.Order = EEvsPartyOrder::Follow;
			TestTrue(TEXT("(適用失敗) 同じ入力に、同じ行動を選ぶ（旧設定が動作する）"),
				EvsBehavior::Evaluate(After, Near).BlockId == EvsBehavior::Evaluate(Running, Near).BlockId && EvsBehavior::Evaluate(After, Far).BlockId == EvsBehavior::Evaluate(Running, Far).BlockId);
		}
		// 編集の取り消し：反映できなかったときに、編集中の中身も元へ戻せる。
		const FEvsBehaviorProgram Before = SelectedProgram();
		FEvsBehaviorProgram Changed;
		if (TestTrue(TEXT("(適用失敗) 行動を足せる"), Edit->AddAfterSelected(EEvsBlockKind::Action, Changed, Message)))
		{
			TestFalse(TEXT("(適用失敗) 足したので、元とは違う"), SameProgram(SelectedProgram(), Before));
			TestTrue(TEXT("(適用失敗) 取り消すと、編集中の中身が元に戻る"), Edit->RevertLastEdit() && SameProgram(SelectedProgram(), Before));
			TestFalse(TEXT("(適用失敗) 取り消しは 1 回だけ"), Edit->RevertLastEdit());
		}
	}

	// ---- 14.07.02：メニューの操作（中へ入れる・外へ出す）を、ジノーだけのプログラムで ----
	{
		FEvsBehaviorProgram Changed;
		const FEvsBehaviorProgram Before = SelectedProgram();
		TestTrue(TEXT("(入れ子) 行を選べる"), Aim(SelectedProgram().Root.Last()));
		const int32 Last = SelectedProgram().Root.Last();
		TestTrue(TEXT("(入れ子) 「もし」を足せる"), Edit->AddAfterSelected(EEvsBlockKind::If, Changed, Message));
		const int32 NewIf = Edit->GetPrograms()[Edit->GetSelectedProgram()].Root.Last();
		TestTrue(TEXT("(入れ子) 足した「もし」が選ばれている"), NewIf != Last && FindBlock(SelectedProgram(), NewIf) != nullptr);
		TestTrue(TEXT("(入れ子) 新しい「もし」の下へ行動を足す"), Edit->AddAfterSelected(EEvsBlockKind::Action, Changed, Message));
		const int32 NewAction = SelectedProgram().Root.Last();
		TestTrue(TEXT("(入れ子) 足した行動を、すぐ上の新しい「もし」の中へ入れられる"), Edit->IndentSelected(Changed, Message) && FindBlock(SelectedProgram(), NewIf)->Then.Contains(NewAction));
		TestEqual(TEXT("(入れ子) 入れたあとも一覧と構造が一致する"), ShapeProblem(SelectedProgram()), FString());
		TestTrue(TEXT("(入れ子) 反映できる"), GameMode->ApplyBehaviorProgram(Changed, Error));
		TestTrue(TEXT("(入れ子) 同じ行動を、外へ出せる"), Aim(NewAction) && Edit->OutdentSelected(Changed, Message) && SelectedProgram().Root.Contains(NewAction));
		TestFalse(TEXT("(入れ子) もう外側なので、これ以上は外へ出せない"), Edit->OutdentSelected(Changed, Message));
		TestTrue(TEXT("(入れ子) 断ったあとも一致している"), ShapeProblem(SelectedProgram()).IsEmpty());
		TestFalse(TEXT("(入れ子) 手が入ったので、最初とは違う"), SameProgram(SelectedProgram(), Before));
	}

	// ---- 08.09.03：保存して読み込んだ後も、画面の一覧と中身が一致し、この人だけのプログラムが残る ----
	{
		FEvsBehaviorProgram Applied = SelectedProgram();
		TestTrue(TEXT("(保存) 動いている側へ反映しておく"), GameMode->ApplyBehaviorProgram(Applied, Error));
		const FString TextsBefore = LineTexts(Applied);
		const FString RoleText = LineTexts(*FindProgram(TEXT("companion_support")));
		const int32 CompiledBlocks = Units->GetPrograms()[Units->FindBehaviorProgram(TEXT("person_3"))].Blocks.Num();
		TestTrue(FString::Printf(TEXT("(保存) 記録できる（%s）"), *Message), GameMode->SaveToSlotIndex(0, Message));
		// 別の状態にしてから読み込む（編集も名簿も初めの状態へ）。
		Edit->ResetToMaster();
		Party->ResetToInitial();
		TestTrue(TEXT("(保存) 初めの状態では、ジノーだけのプログラムは無い"), FindProgram(TEXT("person_3")) == nullptr && !EvsParty::Find(Party->GetRoster(), JinoId));
		TestTrue(FString::Printf(TEXT("(保存) 読み込める（%s）"), *Message), GameMode->LoadFromSlotIndex(0, Message));
		TestTrue(TEXT("(保存) 読み込むと、ジノーの上書きが person_3 に戻る"), EvsParty::Find(Party->GetRoster(), JinoId)->BehaviorOverride == TEXT("person_3"));
		const FEvsBehaviorProgram* Loaded = FindProgram(TEXT("person_3"));
		TestTrue(TEXT("(保存) 読み込むと、編集した person_3 の中身が戻る"), Loaded && SameProgram(*Loaded, Applied));
		TestTrue(TEXT("(保存) 画面の一覧（行の深さと文）が、保存前と一致する"), Loaded && LineTexts(*Loaded) == TextsBefore);
		TestTrue(TEXT("(保存) 見た目と保存構造も一致する"), Loaded && ShapeProblem(*Loaded).IsEmpty());
		TestTrue(TEXT("(保存) 支援役のプログラム（共有）の一覧も変わらない"), FindProgram(TEXT("companion_support")) && LineTexts(*FindProgram(TEXT("companion_support"))) == RoleText);
		const int32 Index = Units->FindBehaviorProgram(TEXT("person_3"));
		TestTrue(TEXT("(保存) 動いている側にも person_3 があり、中身（ブロックの数）が編集中のものと同じ"), Index != INDEX_NONE && Units->GetPrograms()[Index].Blocks.Num() == CompiledBlocks && Loaded && CompiledBlocks == Loaded->Blocks.Num());
		TestTrue(TEXT("(保存) 読み込んだあと、ジノーの使うプログラムは person_3"), Edit->ProgramNameOfPerson(JinoId) == TEXT("person_3"));
		TestEqual(TEXT("(保存) 読み込みで使わなかった保存は無い"), Edit->GetLoadErrors().Num(), 0);
		IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0)), false, true, true);
	}

	// ---- 08.09.03：読み込み後の再評価。成り立たない保存のプログラムは使わず、元の設定が残る ----
	{
		TArray<FEvsBehaviorProgram> Saved = Edit->GetPrograms();
		FEvsBehaviorProgram* Guard = Saved.FindByPredicate([](const FEvsBehaviorProgram& P) { return P.Name == TEXT("companion_guard"); });
		if (TestNotNull(TEXT("(再評価) 盾役のプログラムがある"), Guard))
		{
			const FEvsBehaviorProgram MasterGuard = *Master->Get().Behaviors.FindByPredicate([](const FEvsBehaviorProgram& P) { return P.Name == TEXT("companion_guard"); });
			Guard->Blocks[0].Then.Add(999);	// 存在しないブロック 999 を指す
			// 成り立たない保存を使わないときの警告は、この試験が狙って出すもの（1 回）。
			AddExpectedMessage(TEXT("は成り立たないので使いません"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
			Edit->SetPrograms(Saved);
			TestEqual(TEXT("(再評価) 使わなかった保存は 1 つ"), Edit->GetLoadErrors().Num(), 1);
			TestTrue(TEXT("(再評価) 理由に、悪いブロック（1）と指す先（999）が出る"), Edit->GetLoadErrors().Num() == 1 && Mentions(Edit->GetLoadErrors()[0], { TEXT("ブロック 1"), TEXT("ブロック 999") }));
			TestTrue(TEXT("(再評価) 盾役のプログラムは、マスターの元の設定になる"), FindProgram(TEXT("companion_guard")) && SameProgram(*FindProgram(TEXT("companion_guard")), MasterGuard));
			TestTrue(TEXT("(再評価) 壊れていないほかのプログラム（person_3）は残る"), FindProgram(TEXT("person_3")) != nullptr);
		}
	}

	Wrapper.DestroyTestWorld(true);
	return true;
}

// 手引き 07：Ctrl+Z の取り消し・「初めに戻す」の行・読めなかったプログラムのお知らせ（DEC-345・369・370・375）。
namespace EvsBehaviorEditAcceptance
{
	struct FEditRig
	{
		FTestWorldWrapper Wrapper;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsBehaviorEditSubsystem* Edit = nullptr;
		UEvsNoticeSubsystem* Notice = nullptr;
		const UEvsMasterDataSubsystem* Master = nullptr;

		bool Open(FAutomationTestBase& Test)
		{
			if (!Test.TestTrue(TEXT("ゲームを開始できる"), Wrapper.CreateTestWorld(EWorldType::Game) && EvsTestParty::BeginPlayWithPair(Wrapper)))
			{
				Close(Test);
				return false;
			}
			UWorld* World = Wrapper.GetTestWorld();
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			Units = World->GetSubsystem<UEvsUnitSubsystem>();
			Edit = World->GetGameInstance()->GetSubsystem<UEvsBehaviorEditSubsystem>();
			Notice = World->GetGameInstance()->GetSubsystem<UEvsNoticeSubsystem>();
			Master = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
			const bool bReady = GameMode && Units && Edit && Notice && Master;
			Test.TestTrue(TEXT("要る仕組みがそろう"), bReady);
			if (!bReady)
			{
				Close(Test);
			}
			return bReady;
		}
		void Close(FAutomationTestBase& Test)
		{
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}
		const FEvsBehaviorProgram& Selected() const { return Edit->GetPrograms()[Edit->GetSelectedProgram()]; }
		const FEvsBehaviorProgram* InMaster(const FString& Name) const { return Master->Get().Behaviors.FindByPredicate([&Name](const FEvsBehaviorProgram& P) { return P.Name == Name; }); }
		int32 RunningBlocks(const FString& Name) const
		{
			const int32 Index = Units->FindBehaviorProgram(Name);
			return Index == INDEX_NONE ? -1 : Units->GetPrograms()[Index].Blocks.Num();
		}
		// 行動を 1 つ足して、動いている人物へ反映する。
		bool AddOne()
		{
			FEvsBehaviorProgram Changed;
			FString Text;
			return Edit->AddAfterSelected(EEvsBlockKind::Action, Changed, Text) && GameMode->ApplyBehaviorProgram(Changed, Text);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBehaviorEditUndoTest, "Evs.Game.BehaviorEdit.Undo", EvsBehaviorEditAcceptance::Flags)
bool FEvsBehaviorEditUndoTest::RunTest(const FString& Parameters)
{
	using namespace EvsBehaviorEditAcceptance;
	FEditRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	TestFalse(TEXT("編集していなければ、取り消す物は無い"), Rig.GameMode->UndoBehaviorEdit());
	Rig.Edit->SelectProgramNamed(TEXT("companion_fighter"));
	const FEvsBehaviorProgram Before = Rig.Selected();
	const int32 Running = Rig.RunningBlocks(Before.Name);
	TestTrue(TEXT("行を足せる"), Rig.AddOne());
	TestTrue(TEXT("足した分が、動いている側にもある"), Rig.RunningBlocks(Before.Name) == Running + 1);
	TestTrue(TEXT("取り消せる"), Rig.GameMode->UndoBehaviorEdit());
	TestTrue(TEXT("編集中の中身が、足す前と同じ"), SameProgram(Rig.Selected(), Before));
	TestEqual(TEXT("動いている側も、足す前と同じ数"), Rig.RunningBlocks(Before.Name), Running);
	TestFalse(TEXT("戻せるのは直前の 1 回だけ"), Rig.GameMode->UndoBehaviorEdit());
	TestTrue(TEXT("新しく編集すれば、また戻せる"), Rig.AddOne() && Rig.GameMode->UndoBehaviorEdit() && SameProgram(Rig.Selected(), Before));

	TestTrue(TEXT("足してから「はじめから」にする"), Rig.AddOne());
	Rig.Edit->ResetToMaster();
	TestFalse(TEXT("「はじめから」の後は、前の編集を取り消せない"), Rig.GameMode->UndoBehaviorEdit());
	TestTrue(TEXT("足してから記録の中身を読む"), Rig.AddOne());
	const TArray<FEvsBehaviorProgram> Saved = Rig.Edit->GetPrograms();
	Rig.Edit->SetPrograms(Saved);
	TestFalse(TEXT("読み込んだ後は、前の編集を取り消せない"), Rig.GameMode->UndoBehaviorEdit());
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBehaviorEditResetOneTest, "Evs.Game.BehaviorEdit.ResetOne", EvsBehaviorEditAcceptance::Flags)
bool FEvsBehaviorEditResetOneTest::RunTest(const FString& Parameters)
{
	using namespace EvsBehaviorEditAcceptance;
	FEditRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	// 2 つの役割を変えておく。
	Rig.Edit->SelectProgramNamed(TEXT("companion_support"));
	TestTrue(TEXT("支援役へ足せる"), Rig.AddOne());
	const FEvsBehaviorProgram Support = Rig.Selected();
	Rig.Edit->SelectProgramNamed(TEXT("companion_fighter"));
	TestFalse(TEXT("変えていなければ、戻す物は無い"), Rig.GameMode->ResetSelectedBehavior());
	TestTrue(TEXT("前衛へ足せる"), Rig.AddOne());
	const FEvsBehaviorProgram Edited = Rig.Selected();

	// いちばん下の行。
	Rig.Edit->MoveCursor(1000);
	TestTrue(TEXT("一覧のいちばん下は「初めに戻す」の行"), Rig.Edit->IsResetRowSelected() && Rig.Edit->GetSelectedLine() == EvsBehaviorEdit::Flatten(Edited).Num());
	FEvsBehaviorProgram Changed;
	FString Text;
	TestFalse(TEXT("その行では、足せない・消せない"), Rig.Edit->AddAfterSelected(EEvsBlockKind::Action, Changed, Text) || Rig.Edit->RemoveSelected(Changed, Text));
	TestTrue(TEXT("断られても中身は変わらない"), SameProgram(Rig.Selected(), Edited));

	TestTrue(TEXT("戻せる"), Rig.GameMode->ResetSelectedBehavior());
	const FEvsBehaviorProgram* Master = Rig.InMaster(TEXT("companion_fighter"));
	TestTrue(TEXT("マスターデータと同じ中身になる"), Master && SameProgram(Rig.Selected(), *Master));
	TestTrue(TEXT("動いている側も初めの数になる"), Master && Rig.RunningBlocks(TEXT("companion_fighter")) == Master->Blocks.Num());
	TestTrue(TEXT("行は「初めに戻す」のまま"), Rig.Edit->IsResetRowSelected());
	const FEvsBehaviorProgram* SupportNow = Rig.Edit->GetPrograms().FindByPredicate([](const FEvsBehaviorProgram& P) { return P.Name == TEXT("companion_support"); });
	TestTrue(TEXT("ほかの役割は変わらない"), SupportNow && SameProgram(*SupportNow, Support));
	TestTrue(TEXT("Ctrl+Z で、戻す前の中身になる"), Rig.GameMode->UndoBehaviorEdit() && SameProgram(Rig.Selected(), Edited));

	// この人だけのプログラムには、行が無い。
	UEvsPartySubsystem* Party = Rig.Wrapper.GetTestWorld()->GetGameInstance()->GetSubsystem<UEvsPartySubsystem>();
	Rig.GameMode->AddPeopleToRoster({ 3 });	// ジノーは始めの名簿にいない（DEC-355(1)）
	Party->SelectPerson(3);
	Rig.Edit->FollowPerson(3);
	TestTrue(TEXT("ジノーだけのプログラムを作れる"), Rig.GameMode->MakePersonalBehaviorForSelected(Text) && Rig.Selected().Name == TEXT("person_3"));
	Rig.Edit->MoveCursor(1000);
	TestFalse(TEXT("「初めに戻す」の行は無い"), Rig.Edit->HasResetRow() || Rig.Edit->IsResetRowSelected());
	TestFalse(TEXT("何も起きない"), Rig.GameMode->ResetSelectedBehavior());
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBehaviorEditLoadNoticeTest, "Evs.Game.BehaviorEdit.LoadNotice", EvsBehaviorEditAcceptance::Flags)
bool FEvsBehaviorEditLoadNoticeTest::RunTest(const FString& Parameters)
{
	using namespace EvsBehaviorEditAcceptance;
	FEditRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	AddExpectedMessage(TEXT("は成り立たないので使いません"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3, false);
	// Names の役割のプログラムを壊して記録し、読み込んだ後のお知らせのうち、読めなかった知らせだけを返す。
	auto LoadBroken = [this, &Rig](const TArray<FString>& Names)
	{
		Rig.Edit->ResetToMaster();
		TArray<FEvsBehaviorProgram> Programs = Rig.Edit->GetPrograms();
		for (FEvsBehaviorProgram& Program : Programs)
		{
			if (Names.Contains(Program.Name))
			{
				Program.Blocks[0].Then.Add(999);	// 無いブロックを指す
			}
		}
		Rig.Edit->RestorePrograms(Programs);
		FString Text;
		TestTrue(TEXT("記録できる"), Rig.GameMode->SaveToSlotIndex(0, Text));
		Rig.Edit->ResetToMaster();
		TArray<FString> Before;
		Rig.Notice->GetRecent(100, Before);
		TestTrue(TEXT("読み込める"), Rig.GameMode->LoadFromSlotIndex(0, Text));
		TestEqual(TEXT("使わなかった数"), Rig.Edit->GetLoadErrors().Num(), Names.Num());
		TArray<FString> After;
		Rig.Notice->GetRecent(100, After);
		After.SetNum(FMath::Max(0, After.Num() - Before.Num()));	// 新しい順なので、先頭が増えた分
		return After.FilterByPredicate([](const FString& Line) { return Line.Contains(TEXT("読めない行動プログラム")); });
	};
	TestEqual(TEXT("壊れていなければ、知らせない"), LoadBroken({}).Num(), 0);
	const TArray<FString> One = LoadBroken({ TEXT("companion_guard") });
	TestTrue(TEXT("1 つ壊れていれば、1 個と知らせる"), One.Num() == 1 && One[0] == TEXT("読めない行動プログラムが 1 個あったので、初めの設定を使います"));
	const FEvsBehaviorProgram* Guard = Rig.Edit->GetPrograms().FindByPredicate([](const FEvsBehaviorProgram& P) { return P.Name == TEXT("companion_guard"); });
	TestTrue(TEXT("盾役はマスターデータの中身に戻る"), Guard && SameProgram(*Guard, *Rig.InMaster(TEXT("companion_guard"))));
	const TArray<FString> Two = LoadBroken({ TEXT("companion_guard"), TEXT("companion_support") });
	TestTrue(TEXT("2 つでも、お知らせは 1 回"), Two.Num() == 1 && Two[0].Contains(TEXT("2 個")));
	// その人だけのプログラムが捨てられていたら、役割のプログラムで動く。
	Rig.Edit->ResetToMaster();
	const UEvsPartySubsystem* Party = Rig.Wrapper.GetTestWorld()->GetGameInstance()->GetSubsystem<UEvsPartySubsystem>();
	const FEvsPartyMember* Friend = Party->GetRoster().Members.FindByPredicate([](const FEvsPartyMember& M) { return !M.Protagonist; });
	const FEvsUnitTypeDef* FriendType = Friend && Rig.Master ? Rig.Master->Get().FindUnitType(Friend->UnitType) : nullptr;
	if (TestNotNull(TEXT("仲間の種類"), FriendType))
	{
		FEvsPartyMember Lost = *Friend;
		Lost.BehaviorOverride = TEXT("person_lost");
		TestTrue(TEXT("読めないプログラムの人は、役割のプログラムで動く"), Rig.GameMode->FindMemberBehaviorIndex(Lost, *FriendType) != INDEX_NONE
			&& Rig.GameMode->FindMemberBehaviorIndex(Lost, *FriendType) == Rig.GameMode->FindMemberBehaviorIndex(*Friend, *FriendType));
	}
	IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0)), false, true, true);
	Rig.Close(*this);
	return true;
}

// コントローラー（DEC-379(7)）：「行動」の画面での編集と、B での号令の取り消し。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBehaviorEditPadTest, "Evs.Game.Input.Acceptance.BehaviorPad", EvsBehaviorEditAcceptance::Flags)
bool FEvsBehaviorEditPadTest::RunTest(const FString& Parameters)
{
	using namespace EvsBehaviorEditAcceptance;
	FEditRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UWorld* World = Rig.Wrapper.GetTestWorld();
	UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
	AEvsPlayerController* Controller = World->SpawnActor<AEvsPlayerController>();
	if (!TestTrue(TEXT("画面の流れと操作役"), Flow && Controller))
	{
		Rig.Close(*this);
		return false;
	}
	auto Press = [Controller](const FKey& Key) { return Controller->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1.f)); };
	Rig.Edit->SelectProgramNamed(TEXT("companion_fighter"));
	const int32 Before = Rig.Selected().Blocks.Num();
	Press(EKeys::Gamepad_FaceButton_Top);
	TestEqual(TEXT("遊んでいる間の Y は、行動を変えない"), Rig.Selected().Blocks.Num(), Before);

	TestTrue(TEXT("「行動」の画面を開く"), Flow->OpenMenu(EEvsMenuTab::Behavior) && Flow->GetState().Tab == EEvsMenuTab::Behavior);
	Rig.Edit->SelectProgramNamed(TEXT("companion_fighter"));
	Press(EKeys::Gamepad_LeftTrigger);
	TestEqual(TEXT("LT で「もし」と、その中の「その場で待つ」が増える"), Rig.Selected().Blocks.Num(), Before + 2);
	TestTrue(TEXT("増えたのは「もし」"), Rig.Selected().Blocks.Last(1).Kind == EEvsBlockKind::If);
	const int32 IfId = Rig.Selected().Blocks.Last(1).Id;
	Press(EKeys::Gamepad_FaceButton_Top);
	TestEqual(TEXT("Y で行動が増える"), Rig.Selected().Blocks.Num(), Before + 3);
	const int32 NewId = Rig.Selected().Blocks.Last().Id;
	auto IsInside = [&]()
	{
		const FEvsBehaviorBlock* If = Rig.Selected().Blocks.FindByPredicate([IfId](const FEvsBehaviorBlock& Block) { return Block.Id == IfId; });
		return If && (If->Then.Contains(NewId) || If->Else.Contains(NewId));
	};
	const bool bStartsInside = IsInside();
	Press(bStartsInside ? EKeys::Gamepad_LeftShoulder : EKeys::Gamepad_RightShoulder);
	TestTrue(TEXT("RB で「もし」の中へ、LB で外へ（1 回目）"), IsInside() != bStartsInside);
	Press(bStartsInside ? EKeys::Gamepad_RightShoulder : EKeys::Gamepad_LeftShoulder);
	TestTrue(TEXT("逆のボタンで元へ戻る"), IsInside() == bStartsInside);
	Press(EKeys::Gamepad_FaceButton_Left);
	TestEqual(TEXT("X で、選んだ行動が消える"), Rig.Selected().Blocks.Num(), Before + 2);
	TestTrue(TEXT("R3 は行動の画面が受ける"), Press(EKeys::Gamepad_RightThumbstick));
	TestTrue(TEXT("画面を閉じる"), Flow->CloseMenu());

	// B：号令の取り消し。
	FString Message;
	TestFalse(TEXT("始めは、号令は出ていない"), FEvsPlayerControllerTestAccess::HasOrder(*Controller));
	Rig.GameMode->IssueOrderAll(EEvsPartyOrder::Attack, Message);
	TestTrue(TEXT("全体の号令が出ている"), FEvsPlayerControllerTestAccess::HasOrder(*Controller));
	FEvsPlayerControllerTestAccess::PadB(*Controller);
	TestTrue(TEXT("B で全員が追従へ戻り、メニューは開かない"), !FEvsPlayerControllerTestAccess::HasOrder(*Controller) && Rig.Units->GetPartyOrder() == EEvsPartyOrder::Follow && Flow->GetState().Screen == EEvsScreen::Playing);
	FEvsPlayerControllerTestAccess::PadB(*Controller);
	TestTrue(TEXT("号令が出ていなければ、B でメニューが開く"), Flow->GetState().Screen == EEvsScreen::Menu);
	Rig.Close(*this);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
