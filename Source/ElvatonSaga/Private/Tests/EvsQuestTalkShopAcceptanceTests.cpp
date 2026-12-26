// クエスト（13）・会話（03.05・14.10）・店（12.02〜12.05）の受入の試験。
// 各節の「受入条件案」のうち、いまの実装（DEC-174・177・181・183・184・185・221・231）で外から確かめられるものを確かめる。
// 確かめるのは外から見える結果だけ：進み具合の状態と数、お金と持ち物、画面の遷移、話者と台詞、保存と読み込みの往復、データの検査の結果。
// 採っていない案（失敗・時限・繰り返し・排他の依頼・件数の上限・店の在庫と補充・営業時間・日付変更・噂・選択肢の分岐など）は、ここでは確かめない。
// 物語・台詞・店の品・値段の中身は利用者がまだ決めていない（進捗管理の U1）ので、仮の値を決めてしまわないよう、中身の数値は確かめない（数える・形を確かめるだけ）。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Qts の頭を付ける。
#include "Misc/AutomationTest.h"
#include "HAL/PlatformFileManager.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "JsonObjectConverter.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "MovieScene.h"
#include "MovieSceneMarkedFrame.h"
#include "MovieSceneObjectBindingID.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags QtsFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsPersonDef QtsPerson(int32 Id, const TCHAR* Name, bool bProtagonist, bool bInitiallyJoined = true)
	{
		FEvsPersonDef Person;
		Person.PersonId = Id;
		Person.Name = Name;
		Person.UnitType = TEXT("hero");
		Person.Protagonist = bProtagonist;
		Person.InitiallyJoined = bInitiallyJoined;
		return Person;
	}

	// 倒す目標のクエスト（Type が空ならどの敵でも数える）。
	FEvsQuestDef QtsKill(const TCHAR* Id, const TCHAR* Type, int32 Count, const TCHAR* Requires = TEXT(""))
	{
		FEvsQuestDef Def;
		Def.Id = Id;
		Def.Title = Id;
		Def.Kind = EEvsQuestKind::KillCount;
		Def.TargetUnitType = Type;
		Def.TargetCount = Count;
		Def.RequiresQuest = Requires;
		Def.Giver = TEXT("g");
		return Def;
	}

	bool QtsHasError(const TArray<FString>& Errors, const TCHAR* Part)
	{
		return Errors.ContainsByPredicate([Part](const FString& Error) { return Error.Contains(Part); });
	}

	int32 QtsEntries(const FEvsQuestLog& Log, FName Id)
	{
		int32 Count = 0;
		for (const FEvsQuestProgress& Progress : Log.Quests)
		{
			Count += Progress.Id == Id ? 1 : 0;
		}
		return Count;
	}

	int32 QtsOwned(const FEvsInventoryState& Inventory, const TCHAR* Id)
	{
		return EvsInventory::GetCount(Inventory, FName(Id));
	}

	// 試験で作った記録の枠（「autotest_」の付いたもの）を消す。利用者の記録は触らない。
	void QtsDeleteTestSlots()
	{
		for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
		{
			IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index)), false, true, true);
		}
	}

	// 試験用のゲーム世界と、よく使う仕組み。
	struct FQtsRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		UGameInstance* GameInstance = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsScreenFlowSubsystem* Flow = nullptr;
		UEvsMasterDataSubsystem* Master = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		UEvsQuestSubsystem* Quest = nullptr;
		UEvsPartySubsystem* Party = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		UEvsUnitSubsystem* Units = nullptr;

		bool Open(FAutomationTestBase& Test)
		{
			if (!Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
				!Test.TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
			{
				Wrapper.ForwardErrorMessages(&Test);
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			World = Wrapper.GetTestWorld();
			GameInstance = World->GetGameInstance();
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
			Units = World->GetSubsystem<UEvsUnitSubsystem>();
			Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
			Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
			Quest = GameInstance ? GameInstance->GetSubsystem<UEvsQuestSubsystem>() : nullptr;
			Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
			Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
			const bool bReady = Test.TestNotNull(TEXT("進行役"), GameMode) && Test.TestNotNull(TEXT("画面の流れ"), Flow) && Test.TestNotNull(TEXT("人物の表"), Units)
				&& Test.TestNotNull(TEXT("マスターデータ"), Master) && Test.TestNotNull(TEXT("持ち物"), Inventory) && Test.TestNotNull(TEXT("クエスト"), Quest)
				&& Test.TestNotNull(TEXT("名簿"), Party) && Test.TestNotNull(TEXT("進行"), Progress);
			if (!bReady)
			{
				Close(Test);
				return false;
			}
			QtsDeleteTestSlots();
			return true;
		}

		void Close(FAutomationTestBase& Test)
		{
			QtsDeleteTestSlots();
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}

		EEvsQuestState State(const TCHAR* Id) const
		{
			const FEvsQuestProgress* P = EvsQuest::Find(Quest->GetLog(), FName(Id));
			return P ? P->State : EEvsQuestState::Inactive;
		}

		int32 Count(const TCHAR* Id) const
		{
			const FEvsQuestProgress* P = EvsQuest::Find(Quest->GetLog(), FName(Id));
			return P ? P->Count : 0;
		}

		int32 Gold() const { return Inventory->GetState().Gold; }

		// お金と、品物を 1 種類だけ（無ければ空の持ち物）にそろえる。
		void SetInventory(int32 Money, FName ItemId = NAME_None, int32 Num = 0)
		{
			FEvsInventoryState Next;
			Next.Gold = Money;
			if (!ItemId.IsNone() && Num > 0)
			{
				Next.Items.Add(ItemId, Num);
			}
			Inventory->SetState(Next);
		}

		// 話して依頼の画面が出て、それが QuestId なら受ける（受けた時点で目標を満たしていれば、報告待ちになっていてもよい）。
		bool TalkAndAccept(const TCHAR* TalkerId, const TCHAR* QuestId)
		{
			FString Speaker, Line, Message;
			const bool bOffered = GameMode->Talk(FName(TalkerId), Speaker, Line) && Flow->GetState().Screen == EEvsScreen::QuestOffer && Flow->GetState().OfferQuestId == FName(QuestId);
			return bOffered && GameMode->AcceptQuestOffer(Message) && State(QuestId) != EEvsQuestState::Inactive;
		}

		// 依頼の画面が開いていれば断って閉じる。
		void DeclineIfOffered()
		{
			FString Message;
			if (Flow->GetState().Screen == EEvsScreen::QuestOffer)
			{
				GameMode->DeclineQuestOffer(Message);
			}
		}

		void KillMany(const TCHAR* Type, int32 Times)
		{
			for (int32 Index = 0; Index < Times; ++Index)
			{
				Quest->NotifyKill(FName(Type));
			}
		}
	};
}

// ================= クエスト =================

// 13.02.01.01・13.02.03・13.03・13.04・13.05・13.07：状態の遷移と数え方、前提と輪の検査（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsQuestRulesTest, "Evs.Game.Quest.Acceptance.Rules", QtsFlags)
bool FEvsQtsQuestRulesTest::RunTest(const FString& Parameters)
{
	// 受ける前の通知は数えず、記録も作らない。受けた後の分だけを数える（DEC-183）。
	const FEvsQuestDef Hunt = QtsKill(TEXT("hunt"), TEXT("mon_a"), 3);
	FEvsQuestLog Log;
	TestFalse(TEXT("受ける前の撃破は数えない"), EvsQuest::NotifyKill(Log, Hunt, TEXT("mon_a")));
	TestFalse(TEXT("受ける前の持ち物の更新は進めない"), EvsQuest::UpdateCollect(Log, Hunt, 5));
	TestFalse(TEXT("受ける前の報酬は受け取れない"), EvsQuest::ClaimReward(Log, Hunt));
	TestEqual(TEXT("受ける前は、進み具合の記録も作らない"), Log.Quests.Num(), 0);
	TestTrue(TEXT("受けられる"), EvsQuest::Accept(Log, Hunt));
	TestEqual(TEXT("受けた時点の数は 0（受ける前の分は残らない）"), EvsQuest::Find(Log, Hunt.Id)->Count, 0);
	TestFalse(TEXT("受注要求の再送では二重に受けない"), EvsQuest::Accept(Log, Hunt));
	TestEqual(TEXT("進み具合の記録は 1 件のまま"), QtsEntries(Log, Hunt.Id), 1);
	TestFalse(TEXT("進行中の依頼は、もう出せない"), EvsQuest::IsOffered(Log, Hunt));

	// 状態の遷移：進行中の報酬は受け取れない。報告待ちは受け直せない。報酬を受け取った後は何も動かない。
	TestFalse(TEXT("進行中は報酬を受け取れない"), EvsQuest::ClaimReward(Log, Hunt));
	TestEqual(TEXT("受け取れなかったとき、状態は進行中のまま"), EvsQuest::Find(Log, Hunt.Id)->State, EEvsQuestState::Active);
	EvsQuest::NotifyKill(Log, Hunt, TEXT("mon_a"));
	EvsQuest::NotifyKill(Log, Hunt, TEXT("mon_a"));
	EvsQuest::NotifyKill(Log, Hunt, TEXT("mon_a"));
	TestEqual(TEXT("目標に届くと報告待ち"), EvsQuest::Find(Log, Hunt.Id)->State, EEvsQuestState::Completed);
	TestFalse(TEXT("報告待ちは受け直せない"), EvsQuest::Accept(Log, Hunt));
	TestEqual(TEXT("受け直そうとしても、状態は報告待ちのまま"), EvsQuest::Find(Log, Hunt.Id)->State, EEvsQuestState::Completed);
	TestFalse(TEXT("報告待ちの後に撃破が届いても数は増えない"), EvsQuest::NotifyKill(Log, Hunt, TEXT("mon_a")));
	TestEqual(TEXT("数は目標で止まる"), EvsQuest::Find(Log, Hunt.Id)->Count, 3);
	TestFalse(TEXT("報告待ちの間も、依頼としては出ない"), EvsQuest::IsOffered(Log, Hunt));
	TestTrue(TEXT("報酬を受け取れる"), EvsQuest::ClaimReward(Log, Hunt));
	TestFalse(TEXT("報告の連打でも二度は受け取れない"), EvsQuest::ClaimReward(Log, Hunt));
	TestFalse(TEXT("受け取った後は受け直せない（繰り返しは無い）"), EvsQuest::Accept(Log, Hunt));
	TestFalse(TEXT("受け取った後は撃破で動かない"), EvsQuest::NotifyKill(Log, Hunt, TEXT("mon_a")));
	TestEqual(TEXT("受け取った後の状態"), EvsQuest::Find(Log, Hunt.Id)->State, EEvsQuestState::Rewarded);
	TestFalse(TEXT("受け取った後は、依頼としても出ない"), EvsQuest::IsOffered(Log, Hunt));

	// 同じ対象を指す依頼は、それぞれが自分の数で進む。種類を決めていない依頼はどの敵でも数える。別の種類の依頼は動かない。
	const FEvsQuestDef HuntB = QtsKill(TEXT("hunt_b"), TEXT("mon_a"), 2);
	const FEvsQuestDef Any = QtsKill(TEXT("hunt_any"), TEXT(""), 1);
	const FEvsQuestDef Other = QtsKill(TEXT("hunt_other"), TEXT("mon_z"), 1);
	const TArray<FEvsQuestDef> Group = { Hunt, HuntB, Any, Other };
	FEvsQuestLog Shared;
	for (const FEvsQuestDef& Def : Group)
	{
		EvsQuest::Accept(Shared, Def);
	}
	auto Kill = [&](const TCHAR* Type) { for (const FEvsQuestDef& Def : Group) { EvsQuest::NotifyKill(Shared, Def, FName(Type)); } };
	Kill(TEXT("mon_a"));
	TestTrue(TEXT("1 回の撃破で、同じ種類を指す 2 つの依頼がそれぞれ 1 進む"), EvsQuest::Find(Shared, Hunt.Id)->Count == 1 && EvsQuest::Find(Shared, HuntB.Id)->Count == 1);
	TestEqual(TEXT("種類を決めていない依頼は、どの敵でも数えて報告待ちになる"), EvsQuest::Find(Shared, Any.Id)->State, EEvsQuestState::Completed);
	TestEqual(TEXT("別の種類の依頼は動かない"), EvsQuest::Find(Shared, Other.Id)->Count, 0);
	Kill(TEXT("mon_a"));
	TestEqual(TEXT("目標の少ない依頼が先に報告待ちになる（もう一方は進行中のまま）"), EvsQuest::Find(Shared, HuntB.Id)->State, EEvsQuestState::Completed);
	TestEqual(TEXT("もう一方は進行中のまま 2 / 3"), EvsQuest::Find(Shared, Hunt.Id)->Count, 2);
	TestEqual(TEXT("報告待ちの数は再送で増えない"), EvsQuest::Find(Shared, Any.Id)->Count, 1);

	// 集める：受けた後に、持っている数で進む（受ける前から持っている分も数える。DEC-183）。
	FEvsQuestDef Gather;
	Gather.Id = TEXT("gather");
	Gather.Kind = EEvsQuestKind::Collect;
	Gather.TargetItem = TEXT("potion");
	Gather.TargetCount = 2;
	FEvsQuestLog GatherLog;
	EvsQuest::Accept(GatherLog, Gather);
	TestTrue(TEXT("受けた時点で 5 個持っていれば、すぐ報告待ち"), EvsQuest::UpdateCollect(GatherLog, Gather, 5) && EvsQuest::Find(GatherLog, Gather.Id)->State == EEvsQuestState::Completed);
	TestEqual(TEXT("数は目標で止まる"), EvsQuest::Find(GatherLog, Gather.Id)->Count, 2);
	TestTrue(TEXT("0 個に減ると進行中へ戻り、数も 0"), EvsQuest::UpdateCollect(GatherLog, Gather, 0) && EvsQuest::Find(GatherLog, Gather.Id)->State == EEvsQuestState::Active && EvsQuest::Find(GatherLog, Gather.Id)->Count == 0);
	EvsQuest::UpdateCollect(GatherLog, Gather, 2);
	EvsQuest::ClaimReward(GatherLog, Gather);
	TestFalse(TEXT("報酬を受け取った後は、持ち物が減っても進行中へ戻らない"), EvsQuest::UpdateCollect(GatherLog, Gather, 0));
	TestEqual(TEXT("受け取った後の状態は変わらない"), EvsQuest::Find(GatherLog, Gather.Id)->State, EEvsQuestState::Rewarded);

	// たどり着く・護衛：円の縁（距離＝半径）は中。半径は 0.5m を下回らない。
	FEvsQuestDef Reach;
	Reach.Id = TEXT("reach");
	Reach.Kind = EEvsQuestKind::Reach;
	Reach.TargetLocation = FVector2D(0.0, 45.0);
	Reach.TargetRadiusM = 6.f;
	FEvsQuestLog ReachLog;
	EvsQuest::Accept(ReachLog, Reach);
	TestFalse(TEXT("半径の外（6.01m）では進まない"), EvsQuest::NotifyLocation(ReachLog, Reach, FVector2D(0.0, 51.01)));
	TestTrue(TEXT("半径のちょうど縁（6m）は中"), EvsQuest::NotifyLocation(ReachLog, Reach, FVector2D(0.0, 51.0)));
	FEvsQuestDef Tiny = Reach;
	Tiny.Id = TEXT("tiny");
	Tiny.TargetRadiusM = 0.f;
	EvsQuest::Accept(ReachLog, Tiny);
	TestFalse(TEXT("半径 0 でも、0.5m の外では進まない"), EvsQuest::NotifyLocation(ReachLog, Tiny, FVector2D(0.0, 45.6)));
	TestTrue(TEXT("半径 0 でも、0.5m の内では進む"), EvsQuest::NotifyLocation(ReachLog, Tiny, FVector2D(0.0, 45.4)));
	FEvsQuestDef Talk;
	Talk.Id = TEXT("talk");
	Talk.Kind = EEvsQuestKind::Talk;
	Talk.TargetTalker = TEXT("t1");
	FEvsQuestLog TalkLog;
	EvsQuest::Accept(TalkLog, Talk);
	TestFalse(TEXT("話す：相手が空の通知では進まない"), EvsQuest::NotifyTalk(TalkLog, Talk, NAME_None));
	TestFalse(TEXT("話す：別の人では進まない"), EvsQuest::NotifyTalk(TalkLog, Talk, TEXT("t2")));
	TestTrue(TEXT("話す：相手で報告待ち"), EvsQuest::NotifyTalk(TalkLog, Talk, TEXT("t1")));
	TestFalse(TEXT("話す：報告待ちの後に同じ相手へ話しても、何も変わらない"), EvsQuest::NotifyTalk(TalkLog, Talk, TEXT("t1")));

	// 13.07 前提：候補 3 件（前提は一つずつ）。前提の報酬を受け取るまで、次は出ない（進行中・報告待ちでも出ない）。
	const FEvsQuestDef A = QtsKill(TEXT("a"), TEXT("m"), 1);
	const FEvsQuestDef B = QtsKill(TEXT("b"), TEXT("m"), 1, TEXT("a"));
	const FEvsQuestDef C = QtsKill(TEXT("c"), TEXT("m"), 1, TEXT("b"));
	const TArray<FEvsQuestDef> Chain = { A, B, C };
	auto OfferedIds = [&Chain](const FEvsQuestLog& L)
	{
		FString Ids;
		for (const FEvsQuestDef& Def : Chain)
		{
			Ids += EvsQuest::IsOffered(L, Def) ? Def.Id.ToString() : FString();
		}
		return Ids;
	};
	FEvsQuestLog ChainLog;
	TestEqual(TEXT("始めは前提の無い a だけが出る"), OfferedIds(ChainLog), FString(TEXT("a")));
	EvsQuest::Accept(ChainLog, A);
	TestEqual(TEXT("a を進行中にすると、何も出ない"), OfferedIds(ChainLog), FString());
	EvsQuest::NotifyKill(ChainLog, A, TEXT("m"));
	TestEqual(TEXT("a が報告待ちでも、b は出ない"), OfferedIds(ChainLog), FString());
	EvsQuest::ClaimReward(ChainLog, A);
	TestEqual(TEXT("a の報酬を受け取ると b が出る（c はまだ）"), OfferedIds(ChainLog), FString(TEXT("b")));
	EvsQuest::Accept(ChainLog, B);
	EvsQuest::NotifyKill(ChainLog, B, TEXT("m"));
	EvsQuest::ClaimReward(ChainLog, B);
	TestEqual(TEXT("b の報酬を受け取ると c が出る"), OfferedIds(ChainLog), FString(TEXT("c")));
	TestFalse(TEXT("報酬を受け取った b は、もう出ない"), EvsQuest::IsOffered(ChainLog, B));

	// 循環の検査：3 件の輪・自分自身が前提、は、輪の中のすべての依頼 ID を理由に出す。分かれて合流する正常な形は通る。
	TArray<FString> Errors;
	const TArray<FEvsQuestDef> Ring = { QtsKill(TEXT("r1"), TEXT("m"), 1, TEXT("r3")), QtsKill(TEXT("r2"), TEXT("m"), 1, TEXT("r1")), QtsKill(TEXT("r3"), TEXT("m"), 1, TEXT("r2")) };
	TestFalse(TEXT("3 件の輪は通らない"), EvsQuest::Validate(Ring, Errors));
	TestTrue(TEXT("輪の中の依頼 ID（r1・r2・r3）がすべて理由に出る"), QtsHasError(Errors, TEXT("r1")) && QtsHasError(Errors, TEXT("r2")) && QtsHasError(Errors, TEXT("r3")));
	Errors.Reset();
	const bool bSelfOk = EvsQuest::Validate({ QtsKill(TEXT("self"), TEXT("m"), 1, TEXT("self")) }, Errors);
	TestFalse(TEXT("自分自身が前提のクエストは通らない"), bSelfOk);
	TestTrue(TEXT("理由に自分の ID が出る"), QtsHasError(Errors, TEXT("self")));
	Errors.Reset();
	TestTrue(TEXT("一つの前提から分かれる 2 件と、そこへ合流する 1 件は通る"),
		EvsQuest::Validate({ QtsKill(TEXT("p"), TEXT("m"), 1), QtsKill(TEXT("d1"), TEXT("m"), 1, TEXT("p")), QtsKill(TEXT("d2"), TEXT("m"), 1, TEXT("p")), QtsKill(TEXT("j"), TEXT("m"), 1, TEXT("d1")) }, Errors) && Errors.Num() == 0);
	return true;
}

// 13.06.02・12.07.01・13.01.01・13.01.02：報酬が持ち物へ入るか、参照の検査の表、一覧の 1 行（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsQuestRewardRulesTest, "Evs.Game.Quest.Acceptance.RewardAndLinks", QtsFlags)
bool FEvsQtsQuestRewardRulesTest::RunTest(const FString& Parameters)
{
	// 報酬の品物が入るか（同じ品は 99 個まで。DEC-174）：入らないときは報告させず、報酬を失わない。
	FEvsQuestDef Def = QtsKill(TEXT("q"), TEXT("m"), 1);
	FEvsInventoryState Inventory;
	TestTrue(TEXT("報酬の品物が無ければ、いつも入る"), EvsQuest::RewardFits(Inventory, Def));
	Def.RewardItem = TEXT("potion");
	Def.RewardItemCount = 2;
	Inventory.Items.Add(TEXT("potion"), 97);
	TestTrue(TEXT("97 個＋2 個は、ちょうど 99 個で入る"), EvsQuest::RewardFits(Inventory, Def));
	Inventory.Items[TEXT("potion")] = 98;
	TestFalse(TEXT("98 個＋2 個は、99 個を超えるので入らない"), EvsQuest::RewardFits(Inventory, Def));
	Def.RewardItemCount = 0;
	TestTrue(TEXT("数が 0 なら、渡すものが無いので入る"), EvsQuest::RewardFits(Inventory, Def));
	// 集める品物と報酬の品物が同じなら、渡した後の数で数える。
	FEvsQuestDef Gather;
	Gather.Id = TEXT("gather");
	Gather.Kind = EEvsQuestKind::Collect;
	Gather.TargetItem = TEXT("potion");
	Gather.TargetCount = 2;
	Gather.RewardItem = TEXT("potion");
	Gather.RewardItemCount = 2;
	Inventory.Items[TEXT("potion")] = 99;
	TestTrue(TEXT("集める 2 個を渡した後の 97 個＋2 個は入る"), EvsQuest::RewardFits(Inventory, Gather));
	Gather.RewardItemCount = 3;
	TestFalse(TEXT("集める 2 個を渡した後の 97 個＋3 個は入らない"), EvsQuest::RewardFits(Inventory, Gather));
	Gather.RewardItem = TEXT("antidote");
	Gather.RewardItemCount = 1;
	TestTrue(TEXT("集める品物と別の報酬は、その品物の数で数える"), EvsQuest::RewardFits(Inventory, Gather));

	// 参照の検査（定義の表）。
	const TSet<FName> Talkers = { TEXT("g"), TEXT("t") };
	const TSet<FName> Items = { TEXT("potion") };
	auto Check = [&](const FEvsQuestDef& Quest, const TCHAR* Expect, const TCHAR* What)
	{
		TArray<FString> Errors;
		const bool bOk = EvsQuest::ValidateLinks({ Quest }, Talkers, Items, Errors);
		if (Expect)
		{
			TestFalse(What, bOk);
			TestTrue(*FString::Printf(TEXT("%s（理由に「%s」）"), What, Expect), QtsHasError(Errors, Expect));
		}
		else
		{
			TestTrue(What, bOk && Errors.Num() == 0);
		}
	};
	FEvsQuestDef Base = QtsKill(TEXT("base"), TEXT("m"), 1);
	Base.RewardGold = 10;
	Check(Base, nullptr, TEXT("正しい定義は通る"));
	FEvsQuestDef NoGiver = Base;
	NoGiver.Giver = NAME_None;
	Check(NoGiver, TEXT("依頼人が無い"), TEXT("依頼人も自動の受注も無いクエストは出せない"));
	NoGiver.AutoAccept = true;
	Check(NoGiver, nullptr, TEXT("自動の受注なら依頼人が無くてよい"));
	FEvsQuestDef BadGiver = Base;
	BadGiver.Giver = TEXT("x");
	Check(BadGiver, TEXT("依頼人「x」"), TEXT("依頼人が話せる人にいない"));
	{
		// 消える条件（until）を持つ人は、依頼人にも相手にもできない（DEC-349）。
		const TSet<FName> Leaving = { TEXT("t") };
		TArray<FString> Errors;
		FEvsQuestDef LeavingGiver = Base;
		LeavingGiver.Giver = TEXT("t");
		TestTrue(TEXT("消える人が依頼人なら誤り"), !EvsQuest::ValidateLinks({ LeavingGiver }, Talkers, Items, Errors, Leaving) && QtsHasError(Errors, TEXT("依頼人「t」")) && QtsHasError(Errors, TEXT("until")));
		Errors.Reset();
		FEvsQuestDef LeavingTarget = Base;
		LeavingTarget.Giver = NAME_None;
		LeavingTarget.AutoAccept = true;
		LeavingTarget.Kind = EEvsQuestKind::Talk;
		LeavingTarget.TargetTalker = TEXT("t");
		TestTrue(TEXT("消える人が話す相手なら誤り"), !EvsQuest::ValidateLinks({ LeavingTarget }, Talkers, Items, Errors, Leaving) && QtsHasError(Errors, TEXT("相手「t」")));
	}
	FEvsQuestDef BadTalk = Base;
	BadTalk.Kind = EEvsQuestKind::Talk;
	BadTalk.TargetTalker = TEXT("x");
	Check(BadTalk, TEXT("相手「x」"), TEXT("話す相手が話せる人にいない"));
	BadTalk.TargetTalker = TEXT("t");
	Check(BadTalk, nullptr, TEXT("話す相手が話せる人にいれば通る"));
	FEvsQuestDef BadRadius = Base;
	BadRadius.Kind = EEvsQuestKind::Escort;
	BadRadius.TargetTalker = TEXT("t");
	BadRadius.TargetRadiusM = 0.f;
	Check(BadRadius, TEXT("半径が 0 以下"), TEXT("護衛の場所の半径が 0 以下"));
	FEvsQuestDef BadCollect = Base;
	BadCollect.Kind = EEvsQuestKind::Collect;
	BadCollect.TargetItem = TEXT("nope");
	Check(BadCollect, TEXT("品物にない"), TEXT("集める品物が品物にない"));
	FEvsQuestDef Negative = Base;
	Negative.RewardGold = -1;
	Check(Negative, TEXT("報酬の数が負"), TEXT("報酬のお金が負"));
	FEvsQuestDef HalfItem = Base;
	HalfItem.RewardItem = TEXT("potion");
	HalfItem.RewardItemCount = 0;
	Check(HalfItem, TEXT("片方だけ"), TEXT("報酬の品物があるのに数が 0（渡らない）"));
	FEvsQuestDef HalfCount = Base;
	HalfCount.RewardItemCount = 3;
	Check(HalfCount, TEXT("片方だけ"), TEXT("報酬の数があるのに品物が無い（渡らない）"));
	FEvsQuestDef TooMany = Base;
	TooMany.RewardItem = TEXT("potion");
	TooMany.RewardItemCount = 100;
	Check(TooMany, TEXT("持てる上限"), TEXT("報酬の品物の数が 99 を超える（渡せない）"));
	TooMany.RewardItemCount = 99;
	Check(TooMany, nullptr, TEXT("報酬の品物の数がちょうど 99 なら通る"));

	// 一覧の 1 行（HUD とメニューの「クエスト」。14.11）：判定の結果と同じ状態・数を出す。
	FEvsQuestDef Hunt = QtsKill(TEXT("hunt"), TEXT("m"), 10);
	Hunt.Title = TEXT("魔物退治");
	FEvsQuestProgress Progress;
	Progress.Id = Hunt.Id;
	TestTrue(TEXT("未発生は一覧に出さない（空の文）"), EvsQuest::ProgressLine(Hunt, Progress, TEXT("依頼人")).IsEmpty());
	Progress.State = EEvsQuestState::Active;
	Progress.Count = 3;
	TestEqual(TEXT("倒す：進行中は、頭に状態、後ろに数"), EvsQuest::ProgressLine(Hunt, Progress, TEXT("依頼人")), FString(TEXT("進行中  魔物退治  3 / 10")));
	FEvsQuestDef Reach = Hunt;
	Reach.Kind = EEvsQuestKind::Reach;
	TestEqual(TEXT("たどり着く：数は出さない"), EvsQuest::ProgressLine(Reach, Progress, TEXT("依頼人")), FString(TEXT("進行中  魔物退治")));
	Progress.State = EEvsQuestState::Completed;
	TestEqual(TEXT("報告待ちは依頼人の名前を添える"), EvsQuest::ProgressLine(Hunt, Progress, TEXT("依頼人")), FString(TEXT("報告待ち  魔物退治  （依頼人 へ）")));
	TestEqual(TEXT("依頼人の名前が分からなければ添えない"), EvsQuest::ProgressLine(Hunt, Progress, FString()), FString(TEXT("報告待ち  魔物退治")));
	Progress.State = EEvsQuestState::Rewarded;
	TestEqual(TEXT("報酬を受け取ったら達成"), EvsQuest::ProgressLine(Hunt, Progress, TEXT("依頼人")), FString(TEXT("達成  魔物退治")));
	return true;
}

// 14.11.01（DEC-345）：一覧は 報告待ち → 進行中 → 達成 の順。同じ状態の中は受けた順で、記録の並びは変えない（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsDisplayOrderTest, "Evs.Game.Quest.Acceptance.DisplayOrder", QtsFlags)
bool FEvsQtsDisplayOrderTest::RunTest(const FString& Parameters)
{
	auto Ids = [](const FEvsQuestLog& Log)
	{
		FString Text;
		for (const FEvsQuestProgress* Progress : EvsQuest::DisplayOrder(Log))
		{
			Text += Progress->Id.ToString() + TEXT(" ");
		}
		return Text.TrimEnd();
	};
	FEvsQuestLog Log;
	TestEqual(TEXT("何も受けていなければ、空"), Ids(Log), FString());
	auto Add = [&Log](const TCHAR* Id, EEvsQuestState State)
	{
		FEvsQuestProgress Progress;
		Progress.Id = Id;
		Progress.State = State;
		Log.Quests.Add(Progress);
	};
	Add(TEXT("done_z"), EEvsQuestState::Rewarded);
	Add(TEXT("going_z"), EEvsQuestState::Active);
	Add(TEXT("none"), EEvsQuestState::Inactive);
	Add(TEXT("wait_z"), EEvsQuestState::Completed);
	Add(TEXT("done_a"), EEvsQuestState::Rewarded);
	Add(TEXT("going_a"), EEvsQuestState::Active);
	Add(TEXT("wait_a"), EEvsQuestState::Completed);
	TestEqual(TEXT("報告待ち → 進行中 → 達成。同じ状態は受けた順。未発生は出さない"), Ids(Log), FString(TEXT("wait_z wait_a going_z going_a done_z done_a")));
	TestTrue(TEXT("記録の並びは変わらない"), Log.Quests.Num() == 7 && Log.Quests[0].Id == FName(TEXT("done_z")) && Log.Quests[6].Id == FName(TEXT("wait_a")));
	if (FEvsQuestProgress* Going = EvsQuest::Find(Log, TEXT("going_a")))
	{
		Going->State = EEvsQuestState::Completed;
	}
	TestEqual(TEXT("目標に届くと、報告待ちの並びへ移る"), Ids(Log), FString(TEXT("wait_z going_a wait_a going_z done_z done_a")));
	return true;
}

// 13.04.03・18：進行の途中で保存して読み直す。どの状態も、数も、報酬を受け取った事実も保たれ、二重には受け取れない（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsQuestSaveTest, "Evs.Game.Quest.Acceptance.SaveRoundTrip", QtsFlags)
bool FEvsQtsQuestSaveTest::RunTest(const FString& Parameters)
{
	const FEvsQuestDef Done = QtsKill(TEXT("q_done"), TEXT("m"), 2);
	const FEvsQuestDef Wait = QtsKill(TEXT("q_wait"), TEXT("m"), 2);
	const FEvsQuestDef Going = QtsKill(TEXT("q_going"), TEXT("m"), 3);
	const FEvsQuestDef Fresh = QtsKill(TEXT("q_fresh"), TEXT("m"), 1);
	FEvsSaveData Data;
	Data.FormatVersion = EvsSave::CurrentFormatVersion;
	FString Error;
	EvsParty::AddMember(Data.Roster, QtsPerson(1, TEXT("主人公"), true), Error);
	auto Add = [&Data](const FEvsQuestDef& Def, EEvsQuestState State, int32 Count)
	{
		FEvsQuestProgress P;
		P.Id = Def.Id;
		P.State = State;
		P.Count = Count;
		Data.QuestLog.Quests.Add(P);
	};
	Add(Done, EEvsQuestState::Rewarded, 2);
	Add(Wait, EEvsQuestState::Completed, 2);
	Add(Going, EEvsQuestState::Active, 2);
	Data.Flags = { EvsQuest::DoneFlagName(Done.Id), TEXT("story.met") };

	FString Json;
	FEvsSaveData Loaded;
	TestTrue(TEXT("保存データを JSON にできる"), EvsSave::ToJson(Data, Json));
	if (!TestTrue(TEXT("読み戻せる"), EvsSave::FromJson(Json, Loaded, Error)))
	{
		return false;
	}
	TestEqual(TEXT("クエストの件数が保たれる"), Loaded.QuestLog.Quests.Num(), 3);
	auto Same = [&](const FEvsQuestDef& Def, EEvsQuestState State, int32 Count)
	{
		const FEvsQuestProgress* P = EvsQuest::Find(Loaded.QuestLog, Def.Id);
		return P && P->State == State && P->Count == Count;
	};
	TestTrue(TEXT("報酬を受け取った依頼がそのまま"), Same(Done, EEvsQuestState::Rewarded, 2));
	TestTrue(TEXT("報告待ちの依頼がそのまま"), Same(Wait, EEvsQuestState::Completed, 2));
	TestTrue(TEXT("進行中の依頼が、数ごとそのまま"), Same(Going, EEvsQuestState::Active, 2));
	TestTrue(TEXT("報酬を受け取った印と物語の印が保たれる"), Loaded.Flags.Contains(EvsQuest::DoneFlagName(Done.Id)) && Loaded.Flags.Contains(FName(TEXT("story.met"))));

	// 読み直した後の働き：二重に受け取れない・数は続きから進む・まだ受けていない依頼は受けられる。
	TestFalse(TEXT("読み直した後、受け取り済みの報酬をもう一度は受け取れない"), EvsQuest::ClaimReward(Loaded.QuestLog, Done));
	TestTrue(TEXT("読み直した後、報告待ちの報酬を受け取れる"), EvsQuest::ClaimReward(Loaded.QuestLog, Wait));
	TestFalse(TEXT("受け取りの連打で、二度は受け取れない"), EvsQuest::ClaimReward(Loaded.QuestLog, Wait));
	TestFalse(TEXT("読み直した進行中の依頼を、受け直して数を戻すことはできない"), EvsQuest::Accept(Loaded.QuestLog, Going));
	TestTrue(TEXT("数は 2 の続きから進み、3 で報告待ち"), EvsQuest::NotifyKill(Loaded.QuestLog, Going, TEXT("m")) && Same(Going, EEvsQuestState::Completed, 3));
	TestTrue(TEXT("記録の無い依頼は受けられる"), EvsQuest::Accept(Loaded.QuestLog, Fresh) && QtsEntries(Loaded.QuestLog, Fresh.Id) == 1);
	return true;
}

// 13.01・13.06.01・13.07・12.07.01：実際の GameData のクエストの整合と、壊したデータを断ること。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsQuestDataTest, "Evs.Game.Quest.Acceptance.Data", QtsFlags)
bool FEvsQtsQuestDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	const bool bLoaded = Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}
	if (!TestTrue(TEXT("GameData を誤りなく読める"), bLoaded && Errors.Num() == 0))
	{
		return false;
	}
	TSet<FName> Talkers;
	for (const FEvsTalkerDef& Talker : Data.Scenario.Talkers)
	{
		Talkers.Add(Talker.Id);
	}
	// すべての依頼が、前提をたどれば出せる（出せない依頼が無い）。
	TSet<FName> Reachable;
	for (int32 Round = 0; Round <= Data.Quests.Num(); ++Round)
	{
		for (const FEvsQuestDef& Def : Data.Quests)
		{
			if (Def.RequiresQuest.IsNone() || Reachable.Contains(Def.RequiresQuest))
			{
				Reachable.Add(Def.Id);
			}
		}
	}
	TestEqual(TEXT("すべての依頼が、前提をたどって出せる"), Reachable.Num(), Data.Quests.Num());
	int32 TotalGold = 0;
	for (const FEvsQuestDef& Def : Data.Quests)
	{
		TestTrue(*FString::Printf(TEXT("%s の依頼人は話せる人にいる"), *Def.Id.ToString()), Def.AutoAccept || Talkers.Contains(Def.Giver));
		FEvsInventoryState Empty;
		TestTrue(*FString::Printf(TEXT("%s の報酬の品物は、空の持ち物へ入る"), *Def.Id.ToString()), EvsQuest::RewardFits(Empty, Def));
		TotalGold += Def.RewardGold;
	}
	// 利用者が報酬を決めるときの材料（確かめではなく、記録）：報酬のお金の合計と、店の一番安い品の値段。
	AddInfo(FString::Printf(TEXT("クエスト %d 件の報酬のお金の合計は %d（仮の値）"), Data.Quests.Num(), TotalGold));

	// 壊したデータを断る：GameData の写しの quests.json を書き換えて読む。
	const FString Source = UEvsMasterDataSubsystem::GetGameDataDirectory();
	const FString Copy = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("QtsQuestData");
	IFileManager& Files = IFileManager::Get();
	auto Tamper = [&](TFunctionRef<void(FEvsQuestFile&)> Edit, const TCHAR* Expect)
	{
		Files.DeleteDirectory(*Copy, false, true);
		TArray<FString> Names;
		Files.FindFiles(Names, *(Source / TEXT("*.json")), true, false);
		for (const FString& Name : Names)
		{
			Files.Copy(*(Copy / Name), *(Source / Name));
		}
		// ダンジョンの並び（GameData/dungeons/。仮の場面の dungeons が指す）も写す。
		FPlatformFileManager::Get().GetPlatformFile().CopyDirectoryTree(*(Copy / TEXT("dungeons")), *(Source / TEXT("dungeons")), true);
		FString Text;
		FEvsQuestFile File;
		if (!TestTrue(TEXT("quests.json を読める"), FFileHelper::LoadFileToString(Text, *(Copy / TEXT("quests.json"))) &&
			FJsonObjectConverter::JsonObjectStringToUStruct(Text, &File, 0, 0) && File.Quests.Num() > 0))
		{
			return;
		}
		Edit(File);
		FString Out;
		FJsonObjectConverter::UStructToJsonObjectString(File, Out);
		FFileHelper::SaveStringToFile(Out, *(Copy / TEXT("quests.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FEvsMasterData Bad;
		TArray<FString> BadErrors;
		TestFalse(*FString::Printf(TEXT("壊したデータ（%s）は読み込みで断る"), Expect), Bad.LoadFrom(Copy, BadErrors));
		TestTrue(*FString::Printf(TEXT("理由に「%s」が出る"), Expect), QtsHasError(BadErrors, Expect));
	};
	Tamper([](FEvsQuestFile& File) { File.Quests[0].Giver = TEXT("no_such_talker"); }, TEXT("no_such_talker"));
	Tamper([](FEvsQuestFile& File) { File.Quests[0].RewardItem = TEXT("potion"); File.Quests[0].RewardItemCount = 100; }, TEXT("持てる上限"));
	Tamper([](FEvsQuestFile& File) { File.Quests[0].RewardGold = -5; }, TEXT("報酬の数が負"));
	Files.DeleteDirectory(*Copy, false, true);
	return true;
}

// 13.02・13.04・13.05・13.06・14.11：話す→受ける・断る→目標→報告、のゲームの流れ（ワールドあり）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsQuestLoopTest, "Evs.Game.Quest.Acceptance.Loop", QtsFlags)
bool FEvsQtsQuestLoopTest::RunTest(const FString& Parameters)
{
	FQtsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const FEvsQuestDef* Hunt = Rig.Master->Get().FindQuest(TEXT("q_first_hunt"));
	const FEvsQuestDef* Gather = Rig.Master->Get().FindQuest(TEXT("q_gather"));
	if (!TestTrue(TEXT("仮のクエスト（魔物退治・薬あつめ）がある"), Hunt && Gather && Hunt->Giver == TEXT("talker_a") && Gather->Giver == TEXT("talker_b")))
	{
		Rig.Close(*this);
		return false;
	}
	FString Speaker, Line, Message;

	// 13.02.03：断っても何も変わらない（記録も作らず、お金も持ち物も同じ）。また話せば出る。受注の再送では二重に受けない。
	Rig.SetInventory(500, TEXT("potion"), 1);
	TestTrue(TEXT("依頼人に話すと依頼の画面が出て、ゲームを止める"), Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line) && Rig.Flow->GetState().Screen == EEvsScreen::QuestOffer && Rig.Flow->IsHoldingGame());
	TestTrue(TEXT("断れて、遊びへ戻る"), Rig.GameMode->DeclineQuestOffer(Message) && Rig.Flow->GetState().Screen == EEvsScreen::Playing && !Rig.Flow->IsHoldingGame());
	TestEqual(TEXT("断っても、進み具合の記録は作られない"), QtsEntries(Rig.Quest->GetLog(), Hunt->Id), 0);
	TestTrue(TEXT("断っても、お金と持ち物は変わらない"), Rig.Gold() == 500 && Rig.Inventory->GetCount(TEXT("potion")) == 1);
	TestFalse(TEXT("画面が閉じた後の「断る」は何もしない"), Rig.GameMode->DeclineQuestOffer(Message));
	TestFalse(TEXT("画面が閉じた後の「受ける」は受けられない（受注要求の再送）"), Rig.GameMode->AcceptQuestOffer(Message));
	TestEqual(TEXT("再送でも、記録は作られない"), QtsEntries(Rig.Quest->GetLog(), Hunt->Id), 0);
	// 受ける前の撃破は数えない（13.03.01）。
	Rig.KillMany(TEXT("mon_001"), 3);
	TestEqual(TEXT("受ける前の撃破は、受けた後に残らない"), Rig.Count(TEXT("q_first_hunt")), 0);
	TestTrue(TEXT("断った後にまた話すと、また受けられる"), Rig.TalkAndAccept(TEXT("talker_a"), TEXT("q_first_hunt")));
	TestFalse(TEXT("受けた後の「受ける」の再送で二重に受けない"), Rig.GameMode->AcceptQuestOffer(Message));
	TestEqual(TEXT("記録は 1 件のまま"), QtsEntries(Rig.Quest->GetLog(), Hunt->Id), 1);
	TestEqual(TEXT("受けた時点の数は 0"), Rig.Count(TEXT("q_first_hunt")), 0);
	Rig.KillMany(TEXT("mon_no_such_type"), 4);
	TestEqual(TEXT("対象でない敵は数えない"), Rig.Count(TEXT("q_first_hunt")), 0);
	Rig.KillMany(TEXT("mon_001"), 9);
	TestEqual(TEXT("9 体倒した時点では進行中で、数は 9"), Rig.State(TEXT("q_first_hunt")) == EEvsQuestState::Active ? Rig.Count(TEXT("q_first_hunt")) : -1, 9);
	// 一覧の 1 行（14.11）：状態と数が、判定の結果と同じ。
	{
		const FEvsQuestProgress* P = EvsQuest::Find(Rig.Quest->GetLog(), Hunt->Id);
		TestEqual(TEXT("一覧の行は進行中の数を出す"), P ? EvsQuest::ProgressLine(*Hunt, *P, TEXT("仮の村人")) : FString(), FString::Printf(TEXT("進行中  %s  9 / %d"), *Hunt->Title, Hunt->TargetCount));
	}
	Rig.KillMany(TEXT("mon_001"), 1);
	TestEqual(TEXT("10 体で報告待ち"), Rig.State(TEXT("q_first_hunt")), EEvsQuestState::Completed);
	Rig.KillMany(TEXT("mon_001"), 5);
	TestEqual(TEXT("報告待ちの間に撃破が届いても、数は目標で止まる"), Rig.Count(TEXT("q_first_hunt")), Hunt->TargetCount);

	// 13.06.02：報酬の品物が持ち物へ入らないとき、報告は受け付けず、報酬は失われない。入れるようにしてから話すと、一度だけ受け取れる。
	Rig.SetInventory(500, TEXT("potion"), EvsInventory::MaxStack);
	TestTrue(TEXT("持ち物がいっぱいでも話せる"), Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line));
	TestEqual(TEXT("入らない間は、報告待ちのまま（報酬は失われない）"), Rig.State(TEXT("q_first_hunt")), EEvsQuestState::Completed);
	TestTrue(TEXT("お金も品物も変わらず、終えた印も立たない"), Rig.Gold() == 500 && Rig.Inventory->GetCount(TEXT("potion")) == EvsInventory::MaxStack && !Rig.Progress->HasFlag(EvsQuest::DoneFlagName(TEXT("q_first_hunt"))));
	TestTrue(TEXT("理由が言葉で出る（仮の台詞）"), Line.StartsWith(TEXT("【仮】")) && Line.Contains(TEXT("受け取れません")));
	TestTrue(TEXT("画面は遊びのまま"), Rig.Flow->GetState().Screen == EEvsScreen::Playing);
	TestFalse(TEXT("直接の報告も同じく断られる"), Rig.Quest->Report(TEXT("q_first_hunt"), Message));
	TestEqual(TEXT("断られても、報告待ちのまま"), Rig.State(TEXT("q_first_hunt")), EEvsQuestState::Completed);
	Rig.SetInventory(500, TEXT("potion"), EvsInventory::MaxStack - Hunt->RewardItemCount);
	TestTrue(TEXT("ちょうど入る数にして話すと報酬を受け取れる"), Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line) && Rig.State(TEXT("q_first_hunt")) == EEvsQuestState::Rewarded);
	TestEqual(TEXT("報酬のお金が入る"), Rig.Gold(), 500 + Hunt->RewardGold);
	TestEqual(TEXT("報酬の品物が入って、ちょうど 99 個"), Rig.Inventory->GetCount(TEXT("potion")), EvsInventory::MaxStack);
	TestTrue(TEXT("終えた印が立つ（DEC-185）"), Rig.Progress->HasFlag(EvsQuest::DoneFlagName(TEXT("q_first_hunt"))));
	// 報告の連打：二度目は報酬が増えない（次の依頼が出るだけ）。
	const int32 GoldAfter = Rig.Gold();
	Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line);
	Rig.DeclineIfOffered();
	TestEqual(TEXT("報告の後にまた話しても、お金は増えない"), Rig.Gold(), GoldAfter);
	TestEqual(TEXT("品物も増えない"), Rig.Inventory->GetCount(TEXT("potion")), EvsInventory::MaxStack);
	TestFalse(TEXT("直接の報告を重ねても受け付けない"), Rig.Quest->Report(TEXT("q_first_hunt"), Message));
	TestEqual(TEXT("お金は増えないまま"), Rig.Gold(), GoldAfter);

	// 13.03.03：集める依頼。受ける前から持っている分も数える。報告の前に品物を失えば、報告できず進行中へ戻る。
	Rig.SetInventory(0, TEXT("potion"), Gather->TargetCount);
	TestTrue(TEXT("品物を持ったまま「薬あつめ」を受けると、すぐ報告待ち"), Rig.TalkAndAccept(TEXT("talker_b"), TEXT("q_gather")) && Rig.State(TEXT("q_gather")) == EEvsQuestState::Completed);
	Rig.Inventory->RemoveItem(TEXT("potion"), 1);
	TestTrue(TEXT("報告の前に 1 つ失った状態で依頼人に話す"), Rig.GameMode->Talk(TEXT("talker_b"), Speaker, Line));
	TestEqual(TEXT("報告できず、進行中へ戻る"), Rig.State(TEXT("q_gather")), EEvsQuestState::Active);
	TestTrue(TEXT("お金は増えず、残りの品物も渡されない"), Rig.Gold() == 0 && Rig.Inventory->GetCount(TEXT("potion")) == Gather->TargetCount - 1);
	TestFalse(TEXT("終えた印は立たない"), Rig.Progress->HasFlag(EvsQuest::DoneFlagName(TEXT("q_gather"))));
	Rig.Inventory->AddItem(TEXT("potion"), 1);
	Rig.GameMode->UpdateQuestGoals();
	TestTrue(TEXT("取り戻して報告すると、品物を渡して報酬を受け取る"), Rig.GameMode->Talk(TEXT("talker_b"), Speaker, Line) && Rig.State(TEXT("q_gather")) == EEvsQuestState::Rewarded);
	TestEqual(TEXT("渡した品物が持ち物から減る"), Rig.Inventory->GetCount(TEXT("potion")), 0);
	TestEqual(TEXT("報酬のお金が入る"), Rig.Gold(), Gather->RewardGold);
	Rig.DeclineIfOffered();

	// 13.04.03：途中で保存して読み直す。進行中の数・報告待ち・報酬を受け取った事実が戻り、二重に受け取れない。
	Rig.GameMode->ResetForNewGame();
	TestEqual(TEXT("はじめからで、受け取った印も消える"), Rig.Progress->HasFlag(EvsQuest::DoneFlagName(TEXT("q_first_hunt"))) ? 1 : 0, 0);
	TestTrue(TEXT("はじめからの後に受け直せる"), Rig.TalkAndAccept(TEXT("talker_a"), TEXT("q_first_hunt")));
	Rig.KillMany(TEXT("mon_001"), 4);
	TestTrue(FString::Printf(TEXT("進行中（4 / 10）で記録できる（%s）"), *Message), Rig.GameMode->SaveToSlotIndex(0, Message));
	Rig.KillMany(TEXT("mon_001"), 6);
	TestEqual(TEXT("記録の後に進めて、報告待ちにする"), Rig.State(TEXT("q_first_hunt")), EEvsQuestState::Completed);
	TestTrue(FString::Printf(TEXT("読み込める（%s）"), *Message), Rig.GameMode->LoadFromSlotIndex(0, Message));
	TestTrue(TEXT("読み込むと、記録したときの進行中の 4 に戻る"), Rig.State(TEXT("q_first_hunt")) == EEvsQuestState::Active && Rig.Count(TEXT("q_first_hunt")) == 4);
	TestEqual(TEXT("記録は 1 件のまま（二重にならない）"), QtsEntries(Rig.Quest->GetLog(), Hunt->Id), 1);
	Rig.KillMany(TEXT("mon_001"), 6);
	TestEqual(TEXT("読み込んだ後、続きから進んで報告待ちになる"), Rig.State(TEXT("q_first_hunt")), EEvsQuestState::Completed);
	Rig.SetInventory(0);
	TestTrue(TEXT("報告して報酬を受け取る"), Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line) && Rig.State(TEXT("q_first_hunt")) == EEvsQuestState::Rewarded);
	Rig.DeclineIfOffered();
	const int32 GoldRewarded = Rig.Gold();
	TestTrue(FString::Printf(TEXT("報酬を受け取った後で記録できる（%s）"), *Message), Rig.GameMode->SaveToSlotIndex(1, Message));
	Rig.GameMode->ResetForNewGame();
	TestEqual(TEXT("はじめからで、依頼は受ける前に戻る"), Rig.State(TEXT("q_first_hunt")), EEvsQuestState::Inactive);
	TestTrue(FString::Printf(TEXT("読み込める（%s）"), *Message), Rig.GameMode->LoadFromSlotIndex(1, Message));
	TestEqual(TEXT("報酬を受け取った事実が戻る"), Rig.State(TEXT("q_first_hunt")), EEvsQuestState::Rewarded);
	TestTrue(TEXT("終えた印も戻る"), Rig.Progress->HasFlag(EvsQuest::DoneFlagName(TEXT("q_first_hunt"))));
	TestEqual(TEXT("お金が記録のときに戻る"), Rig.Gold(), GoldRewarded);
	TestFalse(TEXT("読み込んだ後、同じ報酬をもう一度は受け取れない"), Rig.Quest->Report(TEXT("q_first_hunt"), Message));
	Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line);
	Rig.DeclineIfOffered();
	TestEqual(TEXT("読み込んだ後に依頼人へ話しても、お金は増えない"), Rig.Gold(), GoldRewarded);

	Rig.Close(*this);
	return true;
}

// ================= 会話 =================

// 03.05.01・03.05.03・14.10：話せる人の定義と物語の進み具合の決まり（ワールドなし）。
// 台詞の選び方（状況の台詞・依頼が先）はイベントの命令で組む（DEC-291）。その決まりの試験は Evs.Game.Event.*。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsTalkRulesTest, "Evs.Game.Talk.Acceptance.Rules", QtsFlags)
bool FEvsQtsTalkRulesTest::RunTest(const FString& Parameters)
{
	// 物語の進み具合：「story.」で始まる印だけを数える。
	TestEqual(TEXT("「story.」で始まる印だけを数える"), EvsDialogue::CountStoryFlags({ TEXT("story.a"), TEXT("xstory.b"), TEXT("quest.story.c"), TEXT("story"), TEXT("story.d") }), 2);
	TestEqual(TEXT("印が無ければ 0"), EvsDialogue::CountStoryFlags({}), 0);
	TestEqual(TEXT("終えた印の名前は「quest.」＋クエスト ID"), EvsQuest::DoneFlagName(TEXT("q9")), FName(TEXT("quest.q9")));
	TestTrue(TEXT("クエスト ID が空なら印も無い"), EvsQuest::DoneFlagName(NAME_None).IsNone());

	// 話せる人の定義の検査の表。
	auto Make = [](const TCHAR* Id, const TCHAR* Name)
	{
		FEvsTalkerDef T;
		T.Id = Id;
		T.Name = Name;
		return T;
	};
	auto Check = [&](const TArray<FEvsTalkerDef>& Talkers, const TCHAR* Expect, const TCHAR* What)
	{
		TArray<FString> Errors;
		const bool bOk = EvsDialogue::ValidateTalkers(Talkers, Errors);
		if (Expect)
		{
			TestFalse(What, bOk);
			TestTrue(*FString::Printf(TEXT("%s（理由に「%s」）"), What, Expect), QtsHasError(Errors, Expect));
		}
		else
		{
			TestTrue(What, bOk && Errors.Num() == 0);
		}
	};
	Check({ Make(TEXT("a"), TEXT("甲")), Make(TEXT("b"), TEXT("甲")) }, nullptr, TEXT("同名の話者でも、ID が違えば通る（表示は人ごとに定義どおり）"));
	Check({ Make(TEXT("a"), TEXT("甲")), Make(TEXT("a"), TEXT("乙")) }, TEXT("重複"), TEXT("ID の重なり"));
	Check({ Make(TEXT("a"), TEXT("")) }, TEXT("話者"), TEXT("名前（話者）が空"));
	return true;
}

// 03.05・14.10：実際の GameData の話せる人とイベントの整合（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsTalkDataTest, "Evs.Game.Talk.Acceptance.Data", QtsFlags)
bool FEvsQtsTalkDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	const bool bLoaded = Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}
	if (!TestTrue(TEXT("GameData を誤りなく読める"), bLoaded && Errors.Num() == 0))
	{
		return false;
	}
	// イベントの誤りは読み込み全体を断らないので、ここで落とす（DEC-291 の 6 節：試験の前に誤りがあれば落ちる）。
	for (const FEvsEventError& Error : Data.EventErrors)
	{
		AddError(Error.ToString());
	}
	TestEqual(TEXT("イベントに誤りが無い"), Data.EventErrors.Num(), 0);
	TestTrue(TEXT("話せる人がいる"), Data.Scenario.Talkers.Num() > 0);
	// 話せる人はみな、話しかけて始まるイベントと、ぶつかって始まるイベントを持つ。
	for (const FEvsTalkerDef& Talker : Data.Scenario.Talkers)
	{
		TestNotNull(*FString::Printf(TEXT("%s に話しかけのイベントがある"), *Talker.Id.ToString()), Data.FindEvent(Talker.Id, TEXT("talk")));
		TestNotNull(*FString::Printf(TEXT("%s にぶつかりのイベントがある"), *Talker.Id.ToString()), Data.FindEvent(Talker.Id, TEXT("bump")));
	}
	// 依頼人がいるクエストには、その依頼人がいて、その人のイベントが依頼と報告を出す。
	for (const FEvsQuestDef& Def : Data.Quests)
	{
		if (Def.Giver.IsNone())
		{
			continue;
		}
		const FEvsTalkerDef* Giver = Data.Scenario.Talkers.FindByPredicate([&Def](const FEvsTalkerDef& T) { return T.Id == Def.Giver; });
		TestTrue(*FString::Printf(TEXT("%s の依頼人が話せる人にいて、話者の名前がある"), *Def.Id.ToString()), Giver && !Giver->Name.IsEmpty());
		const FEvsEventDef* Event = Data.FindEvent(Def.Giver, TEXT("talk"));
		TestTrue(*FString::Printf(TEXT("%s の依頼人のイベントが、依頼と報告を出す"), *Def.Id.ToString()),
			Event && EvsEvent::FindIf(*Event, TEXT("can_offer:") + Def.Id.ToString()) && EvsEvent::FindIf(*Event, TEXT("can_report:") + Def.Id.ToString()));
	}
	return true;
}

namespace
{
	// 仮の村人のイベントの、ふだんの台詞（「魔物退治」を終える前）と状況の台詞（終えた後）。
	void QtsVillagerLines(const FEvsMasterData& Data, TArray<FString>& OutPlain, TArray<FString>& OutAfter)
	{
		const FEvsEventDef* Event = Data.FindEvent(TEXT("talker_a"), TEXT("talk"));
		const FEvsEventCommand* Case = Event ? EvsEvent::FindIf(*Event, TEXT("quest.q_first_hunt")) : nullptr;
		const FEvsEventCommand* Choose = Event ? EvsEvent::FindChoose(*Event, TEXT("quest.q_first_hunt")) : nullptr;
		OutPlain = Choose ? EvsEvent::SayTexts(Choose->Else) : TArray<FString>();
		OutAfter = Case ? EvsEvent::SayTexts(Case->Then) : TArray<FString>();
	}
}

// 03.05.01・03.05.03・14.10.01：話す→話者と台詞、依頼と状況の台詞の順、はじめからで戻ること（ワールドあり）。
// 神殿でまきものを受け取る（DEC-379・387）：最後まで聞くと 1 つもらえ、二度目は台詞だけ。途中で閉じるともらえない。持てなければ、あとでもらえる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsTempleScrollTest, "Evs.Game.Talk.Acceptance.TempleScroll", QtsFlags)
bool FEvsQtsTempleScrollTest::RunTest(const FString& Parameters)
{
	FQtsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	struct FTemple { const TCHAR* Priest; const TCHAR* Scroll; const TCHAR* Learned; };
	const FTemple Temples[] = {
		{ TEXT("temple_gine"), TEXT("scroll_fly"), TEXT("magic.fly") }, { TEXT("temple_garu"), TEXT("scroll_step"), TEXT("magic.step") },
		{ TEXT("temple_gura_thunder"), TEXT("scroll_thunder"), nullptr }, { TEXT("temple_gura_meta"), TEXT("scroll_meta_thunder"), nullptr },
		{ TEXT("temple_marun"), TEXT("scroll_stop"), nullptr }, { TEXT("temple_galeria_typhoon"), TEXT("scroll_typhoon"), nullptr } };
	double T = FPlatformTime::Seconds() + 10.0;
	FString Speaker, Line;
	auto ReadToEnd = [&]()
	{
		int32 Lines = 1;
		for (int32 Guard = 0; Guard < 40; ++Guard)
		{
			T += 10.0;
			const EvsTalkWindow::EStep Step = Rig.GameMode->AdvanceDialogue(T);
			Lines += Step == EvsTalkWindow::EStep::NextLine ? 1 : 0;
			if (Step == EvsTalkWindow::EStep::Closed)
			{
				return Lines;
			}
		}
		return -1;
	};
	for (const FTemple& Temple : Temples)
	{
		const FString Name = Temple.Scroll;
		const FName Flag(*(TEXT("story.temple_") + Name));
		const FEvsTalkerDef* Priest = Rig.Master->Get().Scenario.Talkers.FindByPredicate([&Temple](const FEvsTalkerDef& D) { return D.Id == FName(Temple.Priest); });
		TestTrue(*FString::Printf(TEXT("%s：神官は町に立つ"), *Name), Priest && !Priest->Town.IsEmpty());
		Rig.SetInventory(0, Temple.Scroll, EvsInventory::MaxStack);
		TestTrue(*FString::Printf(TEXT("%s：話せる"), *Name), Rig.GameMode->Talk(Temple.Priest, Speaker, Line));
		TestTrue(*FString::Printf(TEXT("%s：もう持てないときは、台詞 1 つだけで印も立たない"), *Name), ReadToEnd() == 1 && !Rig.Progress->HasFlag(Flag));
		Rig.SetInventory(0);
		Rig.GameMode->Talk(Temple.Priest, Speaker, Line);
		Rig.GameMode->CloseDialogue();
		TestTrue(*FString::Printf(TEXT("%s：途中で閉じるともらえない"), *Name), Rig.Inventory->GetCount(Temple.Scroll) == 0 && !Rig.Progress->HasFlag(Flag));
		Rig.GameMode->Talk(Temple.Priest, Speaker, Line);
		TestTrue(*FString::Printf(TEXT("%s：最後まで聞くと 1 つもらえる"), *Name), ReadToEnd() >= 2 && Rig.Inventory->GetCount(Temple.Scroll) == 1 && Rig.Progress->HasFlag(Flag));
		if (Temple.Learned)
		{
			TestTrue(*FString::Printf(TEXT("%s：移動の魔法は、受け取ると全員が覚える"), *Name), Rig.Progress->HasFlag(Temple.Learned));
		}
		Rig.GameMode->Talk(Temple.Priest, Speaker, Line);
		TestTrue(*FString::Printf(TEXT("%s：二度目は台詞 1 つだけで、増えない"), *Name), ReadToEnd() == 1 && Rig.Inventory->GetCount(Temple.Scroll) == 1);
	}
	Rig.Close(*this);
	return true;
}

// 第 1 章の寄り道 3 つ（脚本は 第01章_舟の出ない朝/寄り道.md）：受ける → 果たす → 報告する。断っても、また頼まれる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsChapterErrandsTest, "Evs.Game.Talk.Acceptance.ChapterErrands", QtsFlags)
bool FEvsQtsChapterErrandsTest::RunTest(const FString& Parameters)
{
	FQtsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	double T = FPlatformTime::Seconds() + 10.0;
	FString Speaker, Line, Message;
	// 話しかけて、窓が閉じるか依頼の画面が開くまでの台詞をつなげて返す。
	auto TalkAll = [&](const TCHAR* Who)
	{
		FString All;
		if (!Rig.GameMode->Talk(Who, Speaker, Line))
		{
			return All;
		}
		All = Line;
		for (int32 Guard = 0; Guard < 40 && Rig.Flow->GetState().Screen != EEvsScreen::QuestOffer; ++Guard)
		{
			T += 10.0;
			const EvsTalkWindow::EStep Step = Rig.GameMode->AdvanceDialogue(T);
			if (Step == EvsTalkWindow::EStep::Closed)
			{
				break;
			}
			FString Shown;
			bool bDone = false;
			if (Step == EvsTalkWindow::EStep::NextLine && Rig.GameMode->GetDialogueView(Speaker, Shown, bDone, T + 5.0))
			{
				All += TEXT("|") + Shown;
			}
		}
		return All;
	};
	auto AcceptFrom = [&](const TCHAR* Giver, const TCHAR* Quest)
	{
		TalkAll(Giver);
		TestTrue(*FString::Printf(TEXT("%s：話すと頼まれる"), Quest), Rig.Flow->GetState().Screen == EEvsScreen::QuestOffer);
		TestTrue(*FString::Printf(TEXT("%s：断れる"), Quest), Rig.GameMode->DeclineQuestOffer(Message) && Rig.State(Quest) == EEvsQuestState::Inactive);
		Rig.GameMode->CloseDialogue();
		TalkAll(Giver);
		TestTrue(*FString::Printf(TEXT("%s：断ったあとも、また頼まれて受けられる"), Quest), Rig.GameMode->AcceptQuestOffer(Message) && Rig.State(Quest) == EEvsQuestState::Active);
		Rig.GameMode->CloseDialogue();
	};

	// 頼み手も届け先も、章が進んでもいなくならない（DEC-349）。
	for (const TCHAR* Id : { TEXT("ch01_okami"), TEXT("ch01_boy"), TEXT("ch01_merchant"), TEXT("ch01_guard"), TEXT("ch01_post") })
	{
		const FEvsTalkerDef* Def = Rig.Master->Get().Scenario.Talkers.FindByPredicate([Id](const FEvsTalkerDef& D) { return D.Id == FName(Id); });
		TestTrue(*FString::Printf(TEXT("%s は、サイナス城下にいつもいる"), Id), Def && Def->Town == TEXT("TWN-000801") && Def->From.IsEmpty() && Def->Until.IsEmpty());
	}

	// 1. 忘れた籠：門衛に話すと届く。
	Rig.SetInventory(0);
	TestFalse(TEXT("受ける前の門衛は、籠の話をしない"), TalkAll(TEXT("ch01_guard")).Contains(TEXT("忘れたのか")));
	AcceptFrom(TEXT("ch01_okami"), TEXT("q_ch01_basket"));
	TestTrue(TEXT("届ける前のおかみは、届け先を教える"), TalkAll(TEXT("ch01_okami")).Contains(TEXT("石段の下")));
	TestTrue(TEXT("門衛が籠を受け取る"), TalkAll(TEXT("ch01_guard")).Contains(TEXT("また忘れたのか")) && Rig.State(TEXT("q_ch01_basket")) == EEvsQuestState::Completed);
	TalkAll(TEXT("ch01_okami"));
	TestTrue(TEXT("おかみに知らせると、お金 50 をもらう"), Rig.State(TEXT("q_ch01_basket")) == EEvsQuestState::Rewarded && Rig.Gold() == 50);
	TestTrue(TEXT("終わったあとのおかみ"), TalkAll(TEXT("ch01_okami")).Contains(TEXT("車へ縛っとくよ")) && Rig.Gold() == 50);
	TestFalse(TEXT("終わったあとの門衛は、いつもの台詞に戻る"), TalkAll(TEXT("ch01_guard")).Contains(TEXT("忘れたのか")));

	// 2. 杭のしるし：杭を調べる。お金は無く、がんやくを 1 つ。
	TestFalse(TEXT("受ける前の杭は、高さを言わない"), TalkAll(TEXT("ch01_post")).Contains(TEXT("胸の高さ")));
	AcceptFrom(TEXT("ch01_boy"), TEXT("q_ch01_post"));
	TestTrue(TEXT("杭を調べると、しるしの高さが分かる"), TalkAll(TEXT("ch01_post")).Contains(TEXT("胸の高さ")) && Rig.State(TEXT("q_ch01_post")) == EEvsQuestState::Completed);
	TalkAll(TEXT("ch01_boy"));
	TestTrue(TEXT("男の子から、がんやくを 1 つもらう（お金は増えない）"), Rig.State(TEXT("q_ch01_post")) == EEvsQuestState::Rewarded && Rig.Inventory->GetCount(TEXT("potion")) == 1 && Rig.Gold() == 50);

	// 3. 捨ててきた荷：受けたあとに倒したフットビーストを 5 体（城下の東に群れが 2 つある）。
	Rig.Quest->NotifyKill(TEXT("mon_014"));
	AcceptFrom(TEXT("ch01_merchant"), TEXT("q_ch01_cargo"));
	TestEqual(TEXT("受ける前に倒した分は数えない"), Rig.Count(TEXT("q_ch01_cargo")), 0);
	for (const TCHAR* Kind : { TEXT("mon_014"), TEXT("mon_001"), TEXT("mon_014"), TEXT("mon_014"), TEXT("mon_021"), TEXT("mon_014") })
	{
		Rig.Quest->NotifyKill(Kind);
	}
	TestTrue(TEXT("ほかの種類は数えず、4 体では、まだ果たしていない"), Rig.State(TEXT("q_ch01_cargo")) == EEvsQuestState::Active && Rig.Count(TEXT("q_ch01_cargo")) == 4);
	Rig.Quest->NotifyKill(TEXT("mon_014"));
	TalkAll(TEXT("ch01_merchant"));
	TestTrue(TEXT("5 体倒して商人に知らせると、お金 100 をもらう"), Rig.State(TEXT("q_ch01_cargo")) == EEvsQuestState::Rewarded && Rig.Gold() == 150);
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsTalkLoopTest, "Evs.Game.Talk.Acceptance.Loop", QtsFlags)
bool FEvsQtsTalkLoopTest::RunTest(const FString& Parameters)
{
	FQtsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const TArray<FEvsTalkerDef>& Talkers = Rig.Master->Get().Scenario.Talkers;
	TArray<FString> PlainLines, AfterLines;
	QtsVillagerLines(Rig.Master->Get(), PlainLines, AfterLines);
	if (!TestTrue(TEXT("仮の村人のイベントに、ふだんの台詞と、状況の台詞がある"), PlainLines.Num() >= 2 && AfterLines.Num() > 0))
	{
		Rig.Close(*this);
		return false;
	}
	FString Speaker, Line, Message;

	// 話者：人ごとに、定義した名前が出る。ほかの人の名前が残らない。話せない相手は偽を返し、会話の表示も変えない。
	// 施設のそばに立つ人（いずみの詩人。DEC-298）は、その施設がある世界にだけ出る。
	// 物語の章の人（town を持つ人。DEC-318）は、その町がある世界にだけ出る（この試験の世界には町が無い）。
	// ダンジョンの中の人（dungeon を持つ人。DEC-324）も、そのダンジョンがある世界にだけ出る（この試験の世界にはダンジョンが無い）。
	// ユリア神殿の人（place を持つ人。DEC-488）も、島のある世界にだけ出る。
	const TArray<FEvsServiceDef>& RigServices = Rig.Master->Get().Scenario.Services;
	const int32 Placeable = Talkers.FilterByPredicate([&RigServices](const FEvsTalkerDef& T)
	{
		return T.Town.IsEmpty() && T.Dungeon.IsEmpty() && T.Place.IsNone() && (T.NearService.IsNone() || RigServices.ContainsByPredicate([&T](const FEvsServiceDef& S) { return S.Id == T.NearService; }));
	}).Num();
	TestNull(TEXT("町の無い世界には、章の人（魚屋）は出ない"), Rig.GameMode->FindTalker(TEXT("ch01_fishmonger")));
	TestEqual(TEXT("場面の話せる人のうち、置き場所のある人の数だけ、ゲームにいる"), Rig.GameMode->GetTalkerCount(), Placeable);
	for (const FEvsTalkerDef& Def : Talkers)
	{
		FString CurrentSpeaker, CurrentLine;
		TestTrue(*FString::Printf(TEXT("%s に話せる"), *Def.Id.ToString()), Rig.GameMode->Talk(Def.Id, Speaker, Line));
		// 主人公から話しかける台本（山仕事の人。DEC-471）は、1 行目の話者が、話しかけた相手ではない。
		const FEvsEventDef* Event = Rig.Master->Get().FindEvent(Def.Id, TEXT("talk"));
		const bool bOtherFirst = Event && Event->Do.Num() > 0 && Event->Do[0].Kind == EEvsEventCommand::Say && !Event->Do[0].Who.IsNone() && Event->Do[0].Who != Def.Id;
		TestTrue(*FString::Printf(TEXT("%s の話者は定義の名前（%s）"), *Def.Id.ToString(), *Speaker), bOtherFirst ? !Speaker.IsEmpty() && Speaker != Def.Name : Speaker == Def.Name);
		TestTrue(*FString::Printf(TEXT("%s の会話が画面の表示と同じ（話者も本文も）"), *Def.Id.ToString()), Rig.GameMode->GetCurrentDialogue(CurrentSpeaker, CurrentLine) && CurrentSpeaker == Speaker && CurrentLine == Line);
		Rig.DeclineIfOffered();
	}
	{
		FString CurrentSpeaker, CurrentLine;
		TestFalse(TEXT("いない人とは話せない"), Rig.GameMode->Talk(TEXT("no_such"), Speaker, Line));
		TestTrue(TEXT("話せなかったとき、会話の表示は前のまま"), Rig.GameMode->GetCurrentDialogue(CurrentSpeaker, CurrentLine) && CurrentSpeaker == Talkers.Last().Name);
	}
	Rig.GameMode->ResetForNewGame();
	TestEqual(TEXT("はじめからで、物語の進み具合は 0 に戻る"), EvsDialogue::CountStoryFlags([&]() { TArray<FName> F; Rig.Progress->GetFlags(F); return F; }()), 0);

	// 一回の会話（DEC-291）：依頼や報告はその一言だけ。受けた後は、ふだんの台詞を先頭から最後まで順に送り、最後で閉じる。話し直すと、また先頭から。
	double T = FPlatformTime::Seconds() + 10.0;
	auto NextLine = [&]()
	{
		EvsTalkWindow::EStep Step = EvsTalkWindow::EStep::Ignored;
		do
		{
			T += 10.0;
			Step = Rig.GameMode->AdvanceDialogue(T);
		} while (Step == EvsTalkWindow::EStep::NextPage || Step == EvsTalkWindow::EStep::ShowAll);
		return Step;
	};
	auto Current = [&]() { FString S, L; return Rig.GameMode->GetCurrentDialogue(S, L) ? L : FString(); };
	TestTrue(TEXT("依頼が出る"), Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line) && Line.StartsWith(TEXT("【依頼】")));
	Rig.DeclineIfOffered();
	TestTrue(TEXT("依頼の会話は一言だけ（送ると閉じる）"), NextLine() == EvsTalkWindow::EStep::Closed);
	TestTrue(TEXT("断ってまた話すと、また依頼が出る"), Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line) && Line.StartsWith(TEXT("【依頼】")));
	Message.Reset();
	TestTrue(TEXT("受ける"), Rig.GameMode->AcceptQuestOffer(Message));
	TestTrue(TEXT("受けた後の会話は、ふだんの台詞の先頭から"), Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line) && Line == PlainLines[0]);
	for (int32 Index = 1; Index < PlainLines.Num(); ++Index)
	{
		TestTrue(*FString::Printf(TEXT("送ると、ふだんの台詞の %d つ目"), Index + 1), NextLine() == EvsTalkWindow::EStep::NextLine && Current() == PlainLines[Index]);
	}
	TestTrue(TEXT("最後の台詞で送ると閉じる"), NextLine() == EvsTalkWindow::EStep::Closed && !Rig.GameMode->IsDialogueOpen());
	TestTrue(TEXT("話し直すと、また先頭から"), Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line) && Line == PlainLines[0]);

	// 依頼が出せるうちは、状況の台詞の印が立っていても、依頼が先（DEC-185 ⑤）。受けた後に、状況の台詞が先頭から出る。
	Rig.GameMode->ResetForNewGame();
	Rig.Progress->SetFlag(EvsQuest::DoneFlagName(TEXT("q_first_hunt")));
	TestTrue(TEXT("状況の印が立っていても、依頼が先に出る"), Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line) && Line.StartsWith(TEXT("【依頼】")) && Rig.Flow->GetState().Screen == EEvsScreen::QuestOffer);
	Rig.GameMode->AcceptQuestOffer(Message);
	TestTrue(TEXT("受けた後は、状況の台詞が先頭から出る"), Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line) && Line == AfterLines[0]);
	if (AfterLines.Num() > 1)
	{
		TestTrue(TEXT("送ると、状況の台詞の次"), NextLine() == EvsTalkWindow::EStep::NextLine && Current() == AfterLines[1]);
	}

	// 物語の進み具合：初めて話した人ごとに 1 つだけ進む。同じ人と何度話しても増えない。はじめからで戻る。
	Rig.GameMode->ResetForNewGame();
	int32 Expected = 0;
	// 品を渡すか受け取るまで立たない印（条件 item:・room: の中だけにある印。ローラのひ・ゆうしゃのしるし・ペンダント・船乗りのお礼など）は、話すだけのこの試験では数えない。
	TFunction<bool(const TArray<FEvsEventCommand>&)> HasTalkFlag;
	HasTalkFlag = [&HasTalkFlag](const TArray<FEvsEventCommand>& Block) -> bool
	{
		for (const FEvsEventCommand& C : Block)
		{
			const bool bNeedsItem = C.Kind == EEvsEventCommand::If && (C.Cond.StartsWith(TEXT("item:")) || C.Cond.StartsWith(TEXT("room:")));
			if ((C.Kind == EEvsEventCommand::Flag && C.Name.ToString().StartsWith(TEXT("story."))) || HasTalkFlag(C.Cases) || (!bNeedsItem && HasTalkFlag(C.Then)) || HasTalkFlag(C.Else))
			{
				return true;
			}
		}
		return false;
	};
	auto IsElsewhere = [](const FEvsTalkerDef& T) { return !T.Town.IsEmpty() || !T.Dungeon.IsEmpty() || !T.Place.IsNone(); };	// 章の人・ダンジョンの中の人・神殿の人は、この世界にいない
	for (const FEvsTalkerDef& Def : Talkers)
	{
		if (IsElsewhere(Def))
		{
			continue;
		}
		const FEvsEventDef* Event = Rig.Master->Get().FindEvent(Def.Id, TEXT("talk"));
		Expected += Event && HasTalkFlag(Event->Do) ? 1 : 0;
	}
	for (int32 Round = 0; Round < 2; ++Round)
	{
		for (const FEvsTalkerDef& Def : Talkers)
		{
			if (IsElsewhere(Def)) { continue; }
			Rig.GameMode->Talk(Def.Id, Speaker, Line);
			Rig.DeclineIfOffered();
		}
	}
	TArray<FName> Flags;
	Rig.Progress->GetFlags(Flags);
	TestEqual(TEXT("全員と 2 回ずつ話しても、物語の進み具合は印を持つ人の数"), EvsDialogue::CountStoryFlags(Flags), Expected);
	Rig.GameMode->ResetForNewGame();
	TestTrue(TEXT("はじめからで、最初の台詞から出る"), Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line) && Line.StartsWith(TEXT("【依頼】")));
	Rig.DeclineIfOffered();
	Rig.Close(*this);
	return true;
}


// 14.10・DEC-291：会話の窓の決まり（ワールドなし）。枚の分け方・1 文字ずつ出す・送り・読み返し・ぶつかって話す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsTalkWindowRulesTest, "Evs.Game.Talk.Acceptance.Window", QtsFlags)
bool FEvsQtsTalkWindowRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsTalkWindow;
	auto Pages = [](const FString& Text, int32 PerLine = CharsPerLine, int32 PerPage = LinesPerPage) { return FString::Join(SplitPages(Text, PerLine, PerPage), TEXT("|")); };
	auto Step = [](EStep S) { return static_cast<int32>(S); };
	// 枚の分け方：字数と改行で折り、3 行で 1 枚。
	TestEqual(TEXT("短い文は 1 枚 1 行"), Pages(TEXT("こんにちは")), FString(FString(TEXT("こんにちは"))));
	TestEqual(TEXT("空の文は空の 1 枚"), Pages(TEXT("")), FString(FString(FString())));
	TestEqual(TEXT("字数で折る（4 字の行）"), Pages(TEXT("あいうえおかきく"), 4, 3), FString(FString(TEXT("あいうえ\nおかきく"))));
	TestEqual(TEXT("3 行を超えると次の枚"), Pages(TEXT("あいうえおかきくけこ"), 2, 3), FString(FString(TEXT("あい\nうえ\nおか"))+ TEXT("|") +FString(TEXT("きく\nけこ"))));
	TestEqual(TEXT("改行はそのまま行の区切り"), Pages(TEXT("あ\nい"), 20, 3), FString(FString(TEXT("あ\nい"))));
	TestEqual(TEXT("句読点は行の頭に置かず、前の行に付ける"), Pages(TEXT("あいう。え"), 3, 3), FString(FString(TEXT("あいう。\nえ"))));
	TestEqual(TEXT("閉じかっこも行の頭に置かない"), Pages(TEXT("「あい」"), 3, 3), FString(FString(TEXT("「あい」"))));
	for (const FString& Page : SplitPages(TEXT("とても長い台詞を窓に入れても、どの枚も三行を超えないし、字が消えることもない。最後まで読める。"), 8, 3))
	{
		TArray<FString> Rows;
		Page.ParseIntoArray(Rows, TEXT("\n"), false);
		TestTrue(TEXT("どの枚も 3 行まで"), Rows.Num() <= 3);
	}
	{
		const FString Long = TEXT("とても長い台詞を窓に入れても、どの枚も三行を超えないし、字が消えることもない。最後まで読める。");
		FString Joined;
		for (const FString& Page : SplitPages(Long, 8, 3))
		{
			Joined += Page.Replace(TEXT("\n"), TEXT(""));
		}
		TestEqual(TEXT("枚をつなぐと元の文に戻る（字が欠けない）"), Joined, Long);
	}

	// 文字の速さ：ゆっくり < ふつう、すぐは一度に全部。
	TestTrue(TEXT("ゆっくりはふつうより遅い"), CharsPerSecond(0) > 0.0 && CharsPerSecond(0) < CharsPerSecond(1));
	TestEqual(TEXT("すぐは 0（一度に全部）"), CharsPerSecond(2), 0.0);

	// 1 文字ずつ出す・送る。
	FState State;
	TestFalse(TEXT("台詞が無ければ開かない"), Open(State, {}, 0.0, 10.0) || State.IsOpen());
	const TArray<FLine> Lines = { FLine{ TEXT("甲"), TEXT("あいうえお") }, FLine{ TEXT("乙"), TEXT("かき") } };
	TestTrue(TEXT("開く"), Open(State, Lines, 100.0, 10.0) && State.IsOpen());
	TestEqual(TEXT("開いた瞬間は 0 字"), VisibleChars(State, 100.0), 0);
	TestEqual(TEXT("0.3 秒で 3 字（毎秒 10 字）"), VisibleText(State, 100.3), FString(TEXT("あいう")));
	TestEqual(TEXT("開いた直後の送りは受けない"), Step(Advance(State, 100.1)), Step(EStep::Ignored));
	TestEqual(TEXT("出している途中で送ると全部出す"), Step(Advance(State, 100.3)), Step(EStep::ShowAll));
	TestTrue(TEXT("全部出ると ▼（出し終えた）"), IsPageDone(State, 100.3) && VisibleText(State, 100.3) == TEXT("あいうえお"));
	TestEqual(TEXT("出し終えて送ると次の台詞"), Step(Advance(State, 100.4)), Step(EStep::NextLine));
	TestEqual(TEXT("次の台詞の話す人"), State.Lines[State.Line].Speaker, FString(TEXT("乙")));
	TestEqual(TEXT("次の台詞はまた 0 字から"), VisibleChars(State, 100.4), 0);
	TestEqual(TEXT("時間がたてば全部出る"), VisibleText(State, 105.0), FString(TEXT("かき")));
	TestEqual(TEXT("最後の枚で送ると閉じる"), Step(Advance(State, 105.0)), Step(EStep::Closed));
	TestFalse(TEXT("閉じた"), State.IsOpen());
	TestEqual(TEXT("閉じているときは何もしない"), Step(Advance(State, 200.0)), Step(EStep::Ignored));
	TestTrue(TEXT("時間がたっても勝手には閉じない"), Open(State, Lines, 0.0, 10.0) && State.IsOpen() && VisibleChars(State, 10000.0) == 5 && State.IsOpen());
	TestTrue(TEXT("すぐ：開いた時に全部出ている"), Open(State, Lines, 0.0, 0.0) && IsPageDone(State, 0.0));
	TestEqual(TEXT("すぐでも、開いた直後の送りは受けない"), Step(Advance(State, 0.05)), Step(EStep::Ignored));
	const TArray<FLine> TwoPages = { FLine{ TEXT("甲"), TEXT("あいうえおかきくけこさしすせそたちつてとなにぬねのはひふへほまみむめもやゆよらりるれろわをんアイウエオカキクケコサシスセソタチツテト") } };
	TestTrue(TEXT("長い台詞は 2 枚以上"), Open(State, TwoPages, 0.0, 0.0) && State.Pages.Num() >= 2);
	TestEqual(TEXT("1 枚目で送ると次の枚"), Step(Advance(State, 1.0)), Step(EStep::NextPage));
	TestEqual(TEXT("次の枚の直後の送りも受けない"), Step(Advance(State, 1.1)), Step(EStep::Ignored));

	// 読み返し：古いものから捨て、上限まで残す。
	TArray<FLine> History;
	for (int32 Index = 0; Index < HistoryMax + 5; ++Index)
	{
		AddHistory(History, FLine{ TEXT("甲"), FString::FromInt(Index) });
	}
	TestEqual(TEXT("読み返しは上限まで"), History.Num(), HistoryMax);
	TestEqual(TEXT("古いものから捨てる"), History[0].Text, FString::FromInt(5));
	TestEqual(TEXT("いちばん新しいものが最後"), History.Last().Text, FString::FromInt(HistoryMax + 4));

	// ぶつかって話す：歩いて向かっていて、触れる距離で、話し始めてよいとき。
	const FVector2D Hero(0.0, 0.0);
	const FVector2D Near(80.0, 0.0);
	TestTrue(TEXT("向かって歩いて触れると話す"), ShouldBumpTalk(Hero, FVector2D(1.0, 0.0), Near, true));
	TestFalse(TEXT("歩いていなければ話さない"), ShouldBumpTalk(Hero, FVector2D::ZeroVector, Near, true));
	TestFalse(TEXT("離れる向きなら話さない"), ShouldBumpTalk(Hero, FVector2D(-1.0, 0.0), Near, true));
	TestFalse(TEXT("横へ歩いているだけなら話さない"), ShouldBumpTalk(Hero, FVector2D(0.0, 1.0), Near, true));
	TestFalse(TEXT("遠ければ話さない"), ShouldBumpTalk(Hero, FVector2D(1.0, 0.0), FVector2D(BumpTalkCm + 10.0, 0.0), true));
	TestFalse(TEXT("離れるまでは同じ人と話し始めない"), ShouldBumpTalk(Hero, FVector2D(1.0, 0.0), Near, false));
	return true;
}

// 14.10・DEC-291：会話の窓をゲームの中で（ワールドあり）。窓は時間で消えない、離れると閉じる、ぶつかって話す、同じ人とは離れるまで話し始めない、読み返し。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsTalkWindowLoopTest, "Evs.Game.Talk.Acceptance.WindowLoop", QtsFlags)
bool FEvsQtsTalkWindowLoopTest::RunTest(const FString& Parameters)
{
	FQtsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	AEvsTalker* Villager = Rig.GameMode->FindTalker(TEXT("talker_a"));
	if (!TestNotNull(TEXT("仮の村人がいる"), Villager))
	{
		Rig.Close(*this);
		return false;
	}
	const FVector At = Villager->GetActorLocation();
	const FVector Touch = At - FVector(80.0, 0.0, 0.0);	// 相手の 80cm 手前（触れる距離）
	const FVector Far = At - FVector(EvsTalkWindow::CloseDistanceCm + 100.0, 0.0, 0.0);
	const FVector2D Toward(1.0, 0.0);
	FString Speaker, Line, Message;

	TestFalse(TEXT("歩いていなければ、触れていても話さない"), Rig.GameMode->UpdateDialogue(Touch, FVector2D::ZeroVector) || Rig.GameMode->IsDialogueOpen());
	TestFalse(TEXT("離れる向きに歩いていれば話さない"), Rig.GameMode->UpdateDialogue(Touch, -Toward) || Rig.GameMode->IsDialogueOpen());
	TestTrue(TEXT("向かって歩いてぶつかると話し始める"), Rig.GameMode->UpdateDialogue(Touch, Toward) && Rig.GameMode->IsDialogueOpen() && Rig.GameMode->GetDialogueTalker() == TEXT("talker_a"));
	TestTrue(TEXT("依頼人なので、依頼の画面も開く"), Rig.Flow->GetState().Screen == EEvsScreen::QuestOffer);
	TestEqual(TEXT("読み返しに 1 件入る"), Rig.GameMode->GetDialogueHistory().Num(), 1);
	Rig.DeclineIfOffered();
	TestTrue(TEXT("断っても、窓は送るまで残る（時間では消えない）"), Rig.GameMode->IsDialogueOpen());
	TestFalse(TEXT("窓が開いている間は、ぶつかっても話し直さない"), Rig.GameMode->UpdateDialogue(Touch, Toward));
	double T = FPlatformTime::Seconds() + 10.0;
	TestEqual(TEXT("一言の会話は送ると閉じる"), static_cast<int32>(Rig.GameMode->AdvanceDialogue(T)), static_cast<int32>(EvsTalkWindow::EStep::Closed));
	TestFalse(TEXT("話した相手とは、離れるまでぶつかっても話し始めない"), Rig.GameMode->UpdateDialogue(Touch, Toward) || Rig.GameMode->IsDialogueOpen());
	Rig.GameMode->UpdateDialogue(Far, FVector2D::ZeroVector);
	TestTrue(TEXT("一度離れると、またぶつかって話せる"), Rig.GameMode->UpdateDialogue(Touch, Toward) && Rig.GameMode->IsDialogueOpen());
	Rig.DeclineIfOffered();
	TestFalse(TEXT("相手から離れると窓が閉じる"), Rig.GameMode->UpdateDialogue(Far, FVector2D::ZeroVector) || Rig.GameMode->IsDialogueOpen());
	TestEqual(TEXT("読み返しは話した分だけ"), Rig.GameMode->GetDialogueHistory().Num(), 2);

	// 受けた後のふだんの台詞：一回の会話で全部送ると、読み返しに台詞の数だけ増える。
	TestTrue(TEXT("話して受ける"), Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line) && Rig.GameMode->AcceptQuestOffer(Message));
	const int32 Before = Rig.GameMode->GetDialogueHistory().Num();
	TestTrue(TEXT("受けた後に話す"), Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line));
	int32 Shown = 1;
	for (int32 Guard = 0; Guard < 50 && Rig.GameMode->IsDialogueOpen(); ++Guard)
	{
		T += 10.0;
		Shown += Rig.GameMode->AdvanceDialogue(T) == EvsTalkWindow::EStep::NextLine ? 1 : 0;
	}
	TArray<FString> PlainLines, AfterLines;
	QtsVillagerLines(Rig.Master->Get(), PlainLines, AfterLines);
	TestTrue(TEXT("最後まで送ると閉じる"), !Rig.GameMode->IsDialogueOpen());
	TestTrue(TEXT("出した台詞の数は、ふだんの台詞の数"), PlainLines.Num() > 0 && Shown == PlainLines.Num());
	TestEqual(TEXT("読み返しも台詞の数だけ増える"), Rig.GameMode->GetDialogueHistory().Num(), Before + Shown);
	TestTrue(TEXT("読み返しの最後は、最後に出た台詞"), PlainLines.Num() > 0 && Rig.GameMode->GetDialogueHistory().Last().Text == PlainLines.Last());

	Rig.GameMode->ResetForNewGame();
	TestTrue(TEXT("はじめからで、窓と読み返しが空になる"), !Rig.GameMode->IsDialogueOpen() && Rig.GameMode->GetDialogueHistory().Num() == 0);
	Rig.Close(*this);
	return true;
}

// ================= 店・宿・雇い場 =================

// 12.02〜12.05：買う・売る・泊まる・雇う・生き返らせるの決まりの境界（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsShopRulesTest, "Evs.Game.Shop.Acceptance.Rules", QtsFlags)
bool FEvsQtsShopRulesTest::RunTest(const FString& Parameters)
{
	FEvsItemDef Potion;
	Potion.Id = TEXT("potion");
	Potion.Name = TEXT("がんやく");
	Potion.Price = 73;
	FString Error;

	// 12.03.02：お金の境界。ちょうどなら買え、1 足りなければ何も変えない。
	FEvsInventoryState Wallet;
	Wallet.Gold = 72;
	TestFalse(TEXT("1 足りなければ買えない"), EvsServices::Buy(Wallet, Potion, Error));
	TestTrue(TEXT("買えなかったとき、お金も持ち物も同じ"), Wallet.Gold == 72 && QtsOwned(Wallet, TEXT("potion")) == 0 && Wallet.Items.Num() == 0);
	TestTrue(TEXT("理由にお金の不足が出る"), Error.Contains(TEXT("お金が足りません")));
	Wallet.Gold = 73;
	TestTrue(TEXT("ちょうどなら買える"), EvsServices::Buy(Wallet, Potion, Error));
	TestTrue(TEXT("お金は 0 になり、品物が 1 つ入る"), Wallet.Gold == 0 && QtsOwned(Wallet, TEXT("potion")) == 1);
	// 同じ品は 99 個まで（DEC-174）：超えるときは、買わず、お金も減らさない。
	FEvsInventoryState Full;
	Full.Gold = 1000;
	Full.Items.Add(TEXT("potion"), 98);
	TestTrue(TEXT("98 個から 1 つ買えて、99 個になる"), EvsServices::Buy(Full, Potion, Error) && QtsOwned(Full, TEXT("potion")) == 99);
	const int32 GoldAtCap = Full.Gold;
	TestFalse(TEXT("99 個持っていれば、もう買えない"), EvsServices::Buy(Full, Potion, Error));
	TestTrue(TEXT("買えなかったとき、お金も個数も同じ"), Full.Gold == GoldAtCap && QtsOwned(Full, TEXT("potion")) == 99);
	TestTrue(TEXT("理由に 99 個の上限が出る"), Error.Contains(TEXT("99")));
	FEvsItemDef Broken = Potion;
	Broken.Price = -1;
	TestFalse(TEXT("値段が負の品は買えない"), EvsServices::Buy(Full, Broken, Error));

	// 12.03.01：売値は買値の半分（端数は切り捨て。DEC-184）。値段が 1 以下の品は売れない。
	auto Priced = [](int32 Price) { FEvsItemDef Item; Item.Id = TEXT("x"); Item.Name = TEXT("x"); Item.Price = Price; return Item; };
	TestEqual(TEXT("73 の品の売値は 36（端数を切り捨てる）"), EvsServices::SellPrice(Priced(73)), 36);
	TestEqual(TEXT("165 の品の売値は 82"), EvsServices::SellPrice(Priced(165)), 82);
	TestEqual(TEXT("3 の品の売値は 1"), EvsServices::SellPrice(Priced(3)), 1);
	TestEqual(TEXT("1 の品の売値は 0"), EvsServices::SellPrice(Priced(1)), 0);
	TestEqual(TEXT("値段が 0 や負なら売値は 0（負の売値にならない）"), EvsServices::SellPrice(Priced(0)) + EvsServices::SellPrice(Priced(-9)), 0);
	// 12.03.03：買ってすぐ売り戻すと、必ず損をする（お金を増やす往復が無い）。売ると 0 個の印も残らない。
	FEvsInventoryState Loop;
	Loop.Gold = 100;
	EvsServices::Buy(Loop, Potion, Error);
	EvsServices::Sell(Loop, Potion, Error);
	TestEqual(TEXT("買って売り戻すと、お金は 100 − 73 + 36 = 63"), Loop.Gold, 63);
	TestEqual(TEXT("売り切ると、持ち物の項目そのものが消える（0 個の項目が残らない）"), Loop.Items.Num(), 0);
	Loop.Items.Add(TEXT("potion"), 3);
	TestTrue(TEXT("3 個から 1 つ売ると 2 個"), EvsServices::Sell(Loop, Potion, Error) && QtsOwned(Loop, TEXT("potion")) == 2);

	// 12.04.01：宿代の境界。ちょうどなら払え、1 足りなければ何も変えない。0 円なら払わず成り立つ。負の値段は断る。
	FEvsInventoryState Inn;
	// 宿で眠る：朝の前は同じ日の朝、朝ちょうどとそれより後は次の日の朝（利用者の決定 2026-12-06）。
	{
		double Hours = 5.99;
		int32 Day = 4;
		TestTrue(TEXT("朝の前に眠ると同じ日の朝"), EvsWorldTime::SleepUntilMorning(Hours, Day) == 0 && Day == 4 && Hours == EvsWorldTime::MorningHour);
		TestTrue(TEXT("朝ちょうどに眠ると次の日の朝"), EvsWorldTime::SleepUntilMorning(Hours, Day) == 1 && Day == 5 && Hours == EvsWorldTime::MorningHour);
		Hours = 23.99;
		TestTrue(TEXT("夜中の前に眠ると次の日の朝"), EvsWorldTime::SleepUntilMorning(Hours, Day) == 1 && Day == 6 && Hours == EvsWorldTime::MorningHour);
	}
	Inn.Gold = 49;
	TestFalse(TEXT("宿代が 1 足りなければ泊まれない"), EvsServices::PayInn(Inn, 50, Error));
	TestEqual(TEXT("泊まれなかったとき、お金は変わらない"), Inn.Gold, 49);
	Inn.Gold = 50;
	TestTrue(TEXT("ちょうどなら泊まれる"), EvsServices::PayInn(Inn, 50, Error) && Inn.Gold == 0);
	Inn.Gold = 7;
	TestTrue(TEXT("0 円の宿は払わずに成り立つ"), EvsServices::PayInn(Inn, 0, Error) && Inn.Gold == 7);
	TestFalse(TEXT("負の宿代は断る"), EvsServices::PayInn(Inn, -1, Error));
	TestEqual(TEXT("断ったとき、お金は変わらない"), Inn.Gold, 7);
	// 宿泊料：同行中の人だけを数える。戦闘不能と一時離脱の人の分は取らない（DEC-386）。
	{
		FEvsPartyRoster Guests;
		for (const EEvsMemberState State : { EEvsMemberState::Active, EEvsMemberState::Active, EEvsMemberState::Down, EEvsMemberState::Away })
		{
			Guests.Members.AddDefaulted_GetRef().State = State;
		}
		TestEqual(TEXT("同行 2 人・戦闘不能 1 人・離脱 1 人なら 2 人分"), EvsServices::InnFee(Guests, 50), 100);
	}

	// 12.05：雇う（DEC-239）。値段は人ごとではなく、選んだ値段の段で決まる。ちょうどなら雇え、1 足りなければ名簿もお金も変えない。
	// 同じ人は二度雇えない。雇った人は傭兵で、選んだ段の階級から始まる。段の表は試験用の仮の表（本物の値は mercenary_ranks.json）。
	FEvsGrowthTable Table;
	FEvsMercRankDef Soldier;
	Soldier.Rank = 1;
	Soldier.Name = TEXT("兵士");
	Soldier.HirePrice = 100;
	Soldier.HireStartExp = 5;
	FEvsMercRankDef Swordsman;
	Swordsman.Rank = 2;
	Swordsman.Name = TEXT("剣士");
	Swordsman.HirePrice = 200;
	Swordsman.HireStartExp = 15;
	FEvsMercRankDef Unhirable;
	Unhirable.Rank = 6;
	Unhirable.Name = TEXT("雇えない段");
	Unhirable.HirePrice = 0;
	Table.MercRanks = { Soldier, Swordsman, Unhirable };
	FEvsPartyRoster Roster;
	EvsParty::AddMember(Roster, QtsPerson(1, TEXT("主人公"), true), Error);
	const FEvsPersonDef Merc = QtsPerson(12, TEXT("傭兵"), false, false);
	FEvsInventoryState Hire;
	Hire.Gold = 99;
	TestFalse(TEXT("1 足りなければ雇えない"), EvsServices::Hire(Roster, Hire, Merc, Table, 1, Error));
	TestTrue(TEXT("雇えなかったとき、名簿もお金も同じ"), Roster.Members.Num() == 1 && Hire.Gold == 99);
	Hire.Gold = 500;
	TestFalse(TEXT("表に無い段では雇えない"), EvsServices::Hire(Roster, Hire, Merc, Table, 99, Error));
	TestFalse(TEXT("値段の無い段では雇えない"), EvsServices::Hire(Roster, Hire, Merc, Table, 6, Error));
	TestTrue(TEXT("断ったとき、名簿もお金も同じ"), Roster.Members.Num() == 1 && Hire.Gold == 500);
	Hire.Gold = 100;
	TestTrue(TEXT("兵士の段の値段ちょうどなら雇える"), EvsServices::Hire(Roster, Hire, Merc, Table, 1, Error) && Roster.Members.Num() == 2 && Hire.Gold == 0);
	TestTrue(TEXT("雇った人は傭兵で、兵士の階級・始めの経験値から始まる"), EvsParty::Find(Roster, 12) && EvsParty::Find(Roster, 12)->bMercenary
		&& EvsParty::Find(Roster, 12)->Rank == 1 && EvsParty::Find(Roster, 12)->RankExp == 5);
	Hire.Gold = 500;
	TestFalse(TEXT("同じ人は二度雇えない"), EvsServices::Hire(Roster, Hire, Merc, Table, 1, Error));
	TestTrue(TEXT("二度目は、名簿もお金も変わらない"), Roster.Members.Num() == 2 && Hire.Gold == 500);
	const FEvsPersonDef Elite = QtsPerson(13, TEXT("傭兵"), false, false);
	TestTrue(TEXT("剣士の段（200）で雇うと、剣士の階級から始まる"), EvsServices::Hire(Roster, Hire, Elite, Table, 2, Error) && Hire.Gold == 300
		&& EvsParty::Find(Roster, 13)->Rank == 2 && EvsParty::Find(Roster, 13)->RankExp == 15);
	// 雇う人数の上限は無い（払える維持費が上限。DEC-175・177）：名簿の人数で断られることは無い。
	for (int32 Id = 14; Id < 14 + 20; ++Id)
	{
		Hire.Gold = 100;
		FEvsPersonDef More = QtsPerson(Id, TEXT("傭兵"), false, false);
		TestTrue(*FString::Printf(TEXT("%d 人目の傭兵も雇える（人数の上限は無い）"), Id - 11), EvsServices::Hire(Roster, Hire, More, Table, 1, Error));
	}

	// 12.04.03・DEC-174：マジックギルドは、払える人数だけ、名簿の順に生き返らせる。1 人も払えなければ何も変えない。
	FEvsPartyRoster Fallen;
	EvsParty::AddMember(Fallen, QtsPerson(1, TEXT("主人公"), true), Error);
	for (int32 Id = 2; Id <= 4; ++Id)
	{
		EvsParty::AddMember(Fallen, QtsPerson(Id, TEXT("仲間"), false), Error);
		EvsParty::Find(Fallen, Id)->State = EEvsMemberState::Down;
	}
	FEvsInventoryState Guild;
	Guild.Gold = 120;
	int32 Revived = -1;
	TestTrue(TEXT("120 で、1 人 50 なら 2 人生き返らせる"), EvsServices::ReviveAtGuild(Fallen, Guild, 50, Revived, Error) && Revived == 2);
	TestTrue(TEXT("名簿の順に 2 人が戻り、3 人目は戦闘不能のまま"), EvsParty::Find(Fallen, 2)->State == EEvsMemberState::Active && EvsParty::Find(Fallen, 3)->State == EEvsMemberState::Active && EvsParty::Find(Fallen, 4)->State == EEvsMemberState::Down);
	TestEqual(TEXT("お金は 2 人分の 100 だけ減る"), Guild.Gold, 20);
	TestFalse(TEXT("残りの 20 では 1 人も払えず、断る"), EvsServices::ReviveAtGuild(Fallen, Guild, 50, Revived, Error));
	TestTrue(TEXT("断ったとき、お金も状態も同じ"), Guild.Gold == 20 && EvsParty::Find(Fallen, 4)->State == EEvsMemberState::Down && Revived == 0);
	Guild.Gold = 50;
	TestTrue(TEXT("ちょうど 1 人分なら生き返らせられる"), EvsServices::ReviveAtGuild(Fallen, Guild, 50, Revived, Error) && Revived == 1 && Guild.Gold == 0);
	TestFalse(TEXT("戦闘不能の仲間がいなければ断る"), EvsServices::ReviveAtGuild(Fallen, Guild, 50, Revived, Error));
	TestFalse(TEXT("値段が負なら断る"), EvsServices::ReviveAtGuild(Fallen, Guild, -1, Revived, Error));

	// 定義の検査の表。
	TArray<FEvsItemDef> Items;
	Items.Add(Potion);
	FEvsItemDef Free = Potion;
	Free.Id = TEXT("free");
	Free.Price = 0;
	Items.Add(Free);
	TArray<FEvsPersonDef> People = { QtsPerson(1, TEXT("主人公"), true), QtsPerson(2, TEXT("仲間"), false, true), QtsPerson(12, TEXT("傭兵"), false, false), QtsPerson(13, TEXT("傭兵"), false, false) };
	auto Check = [&](const FEvsServiceDef& Service, const TCHAR* Expect, const TCHAR* What)
	{
		TArray<FString> Errors;
		const bool bOk = EvsServices::ValidateStock({ Service }, Items, People, Errors);
		if (Expect)
		{
			TestFalse(What, bOk);
			TestTrue(*FString::Printf(TEXT("%s（理由に「%s」）"), What, Expect), QtsHasError(Errors, Expect));
		}
		else
		{
			TestTrue(What, bOk && Errors.Num() == 0);
		}
	};
	FEvsServiceDef Shop;
	Shop.Id = TEXT("s");
	Shop.Kind = EEvsServiceKind::Shop;
	Shop.Items = { TEXT("potion") };
	Check(Shop, nullptr, TEXT("正しい店は通る"));
	FEvsServiceDef Empty = Shop;
	Empty.Items.Reset();
	Check(Empty, TEXT("売る品が 1 つも無い"), TEXT("品の無い店"));
	FEvsServiceDef Dup = Shop;
	Dup.Items = { TEXT("potion"), TEXT("potion") };
	Check(Dup, TEXT("二度ある"), TEXT("同じ品が二度ある店"));
	FEvsServiceDef FreeShop = Shop;
	FreeShop.Items = { TEXT("free") };
	Check(FreeShop, TEXT("ただで買える"), TEXT("値段が 0 の品を売る店"));
	FEvsServiceDef BadInn;
	BadInn.Id = TEXT("i");
	BadInn.Kind = EEvsServiceKind::Inn;
	BadInn.Price = -1;
	Check(BadInn, TEXT("値段が負"), TEXT("宿代が負"));
	BadInn.Price = 0;
	Check(BadInn, nullptr, TEXT("宿代が 0 の宿は通る"));
	FEvsServiceDef NoId = Shop;
	NoId.Id = NAME_None;
	Check(NoId, TEXT("空か重複"), TEXT("ID の無い施設"));
	FEvsServiceDef Recruit;
	Recruit.Id = TEXT("r");
	Recruit.Kind = EEvsServiceKind::Recruiter;
	Recruit.People = { 12 };
	Check(Recruit, nullptr, TEXT("正しい雇い場は通る"));
	FEvsServiceDef NoPeople = Recruit;
	NoPeople.People.Reset();
	Check(NoPeople, TEXT("1 人もいない"), TEXT("雇える人のいない雇い場"));
	FEvsServiceDef DupPeople = Recruit;
	DupPeople.People = { 12, 12 };
	Check(DupPeople, TEXT("二度いる"), TEXT("同じ人が二度いる雇い場"));
	FEvsServiceDef Joined = Recruit;
	Joined.People = { 2 };
	Check(Joined, TEXT("雇えない"), TEXT("始めから仲間の人を雇う雇い場"));
	Joined.People = { 1 };
	Check(Joined, TEXT("雇えない"), TEXT("主人公を雇う雇い場"));
	// 重複した施設 ID は、並べて検査したときに見つかる。
	TArray<FString> DupErrors;
	TestFalse(TEXT("施設の ID が重なると通らない"), EvsServices::ValidateStock({ Shop, Shop }, Items, People, DupErrors));
	TestTrue(TEXT("理由に重複が出る"), QtsHasError(DupErrors, TEXT("重複")));
	return true;
}

// 12.02・12.03・12.05：実際の GameData の店・宿・雇い場の整合（ワールドなし）。
// 台本の映像（DEC-374(8)・377(7)）：流れる間は待ち、曲を止める。終わると・飛ばすと続きへ進み、曲が戻る。資産が無ければ止まらない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsCinematicTest, "Evs.Game.EventCinematic.Play", QtsFlags)
bool FEvsQtsCinematicTest::RunTest(const FString& Parameters)
{
	FQtsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	// 試しの映像：中身の無い 0.2 秒のシーケンス（保存しない）。
	ULevelSequence* Sequence = NewObject<ULevelSequence>(GetTransientPackage(), TEXT("LS_EvsQtsTest"), RF_Transient);
	Sequence->Initialize();
	Sequence->GetMovieScene()->SetPlaybackRange(FFrameNumber(0), (0.2 * Sequence->GetMovieScene()->GetTickResolution()).FloorToFrame().Value);
	TStrongObjectPtr<ULevelSequence> Keep(Sequence);
	UEvsAudioSubsystem* Audio = Rig.GameMode->GetGameInstance()->GetSubsystem<UEvsAudioSubsystem>();
	auto AddEvent = [&](const TCHAR* Who, const FString& Asset)
	{
		FEvsEventDef Event;
		TArray<FEvsEventError> Errors;
		TestTrue(TEXT("試しの台本を読める"), EvsEvent::Parse(FString::Printf(TEXT("{ \"id\": \"ev_%s\", \"start\": { \"by\": [\"talk\"], \"who\": \"%s\" }, \"do\": [ { \"say\": \"l1\", \"text\": \"まえ\" },"
			" { \"playCinematic\": \"%s\" }, { \"say\": \"l2\", \"text\": \"あと\" }, { \"flag\": \"story.%s\" } ] }"), Who, Who, *Asset, Who), *FString::Printf(TEXT("ev_%s.event.json"), Who), Event, Errors));
		const_cast<FEvsMasterData&>(Rig.Master->Get()).Events.Add(Event);	// この試験の世界だけのデータ
	};
	AddEvent(TEXT("qts_movie"), Sequence->GetPathName());
	AddEvent(TEXT("qts_none"), TEXT("LS_NotThere"));
	FString Speaker, Line;
	double Now = FPlatformTime::Seconds();	// 窓を開いた時刻は実の時計なので、それより後から始める
	auto Send = [&]() { Rig.GameMode->AdvanceDialogue(Now += 100.0); Rig.GameMode->AdvanceDialogue(Now += 100.0); };	// 全部出して、送る
	auto Shows = [&](const TCHAR* Want) { FString Text; bool bDone = false; return Rig.GameMode->GetDialogueView(Speaker, Text, bDone, Now += 100.0) && Text.Contains(Want); };

	const FName MusicBefore = Audio ? Audio->GetCurrentMusic() : NAME_None;
	TestTrue(TEXT("台本が始まる"), Rig.GameMode->Talk(TEXT("qts_movie"), Speaker, Line));
	Rig.GameMode->AdvanceDialogue(Now += 100.0);
	if (!Rig.GameMode->IsCinematicPlaying()) { Rig.GameMode->AdvanceDialogue(Now += 100.0); }
	if (TestTrue(TEXT("台詞を送ると映像が始まり、窓は閉じる"), Rig.GameMode->IsCinematicPlaying() && !Rig.GameMode->IsDialogueOpen()))
	{
		TestTrue(TEXT("曲は止まる（場面の曲の名前は覚えたまま）"), Audio && Audio->IsMusicSuspended() && !Audio->IsMusicPlaying() && Audio->GetCurrentMusic() == MusicBefore);
		Rig.GameMode->UpdateCinematic();
		TestTrue(TEXT("終わるまでは進まない"), Rig.GameMode->IsCinematicPlaying() && !Rig.GameMode->IsDialogueOpen());
		Rig.GameMode->UpdateStageHold();
		TestTrue(TEXT("映像の間は、世界の時間を止める"), Rig.Flow->IsHoldingForScene());
		TestTrue(TEXT("映像の間は、カメラを手で動かせない"), Rig.GameMode->IsCameraLockedByScript());
		for (int32 Frame = 0; Frame < 60 && Rig.GameMode->IsCinematicPlaying(); ++Frame)
		{
			Rig.Wrapper.TickTestWorld(1.f / 30.f);
			Rig.GameMode->UpdateCinematic();
		}
		TestTrue(TEXT("終わると次の台詞が出る"), !Rig.GameMode->IsCinematicPlaying() && Shows(TEXT("あと")));
		Rig.GameMode->UpdateStageHold();
		TestTrue(TEXT("映像のあとも、台本が続く間は止めたまま"), Rig.Flow->IsHoldingForScene());
		TestTrue(TEXT("曲が戻る"), Audio && !Audio->IsMusicSuspended());
	}
	Rig.GameMode->CloseDialogue();
	Rig.GameMode->UpdateStageHold();
	TestFalse(TEXT("台本が終わると、止めるのをやめる"), Rig.Flow->IsHoldingForScene());
	TestFalse(TEXT("台本が終わると、カメラを手で動かせる"), Rig.GameMode->IsCameraLockedByScript());

	// 映像の途中で飛ばす。
	Rig.GameMode->Talk(TEXT("qts_movie"), Speaker, Line);
	Rig.GameMode->AdvanceDialogue(Now += 100.0);
	if (!Rig.GameMode->IsCinematicPlaying()) { Rig.GameMode->AdvanceDialogue(Now += 100.0); }
	TestTrue(TEXT("飛ばすと映像が止まり、台本は最後まで進む"), Rig.GameMode->IsCinematicPlaying() && Rig.GameMode->SkipScript() && !Rig.GameMode->IsCinematicPlaying()
		&& !Rig.GameMode->IsDialogueOpen() && Rig.Progress->HasFlag(TEXT("story.qts_movie")));
	TestTrue(TEXT("飛ばしても曲が戻る"), Audio && !Audio->IsMusicSuspended());
	Rig.GameMode->UpdateCinematic();
	TestFalse(TEXT("飛ばした後は、何も出ない"), Rig.GameMode->IsDialogueOpen());

	// 資産が無い。
	Rig.GameMode->Talk(TEXT("qts_none"), Speaker, Line);
	Rig.GameMode->AdvanceDialogue(Now += 100.0);
	if (!Shows(TEXT("あと"))) { Rig.GameMode->AdvanceDialogue(Now += 100.0); }
	TestTrue(TEXT("資産が無ければ、止まらずに次の台詞が出る。曲も止めない"), !Rig.GameMode->IsCinematicPlaying() && Shows(TEXT("あと")) && Audio && !Audio->IsMusicSuspended());
	Rig.GameMode->CloseDialogue();
	Rig.Close(*this);
	return true;
}

// 台詞の目印と役の当てはめ（DEC-291(7)。手引き 43）：目印で止まって台詞を出し、送ると続きが流れる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsCinematicMarksTest, "Evs.Game.EventCinematic.Marks", QtsFlags)
bool FEvsQtsCinematicMarksTest::RunTest(const FString& Parameters)
{
	using EStep = EvsTalkWindow::EStep;
	FQtsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	// 試しの映像（保存しない）：1 秒。始まりに m1、0.3 秒に m2 と m3。役は「門衛」だけ。
	ULevelSequence* Sequence = NewObject<ULevelSequence>(GetTransientPackage(), TEXT("LS_EvsQtsMarks"), RF_Transient);
	Sequence->Initialize();
	TStrongObjectPtr<ULevelSequence> Keep(Sequence);
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	auto TickAt = [MovieScene](double Seconds) { return (Seconds * MovieScene->GetTickResolution()).FloorToFrame(); };
	MovieScene->SetPlaybackRange(FFrameNumber(0), TickAt(1.0).Value);
	auto Mark = [&](const TCHAR* Label, double Seconds)
	{
		FMovieSceneMarkedFrame Frame(TickAt(Seconds));
		Frame.Label = Label;
		MovieScene->AddMarkedFrame(Frame);
	};
	Mark(TEXT("line:m2"), 0.3);
	Mark(TEXT("line:m3"), 0.3);
	Mark(TEXT("覚え書き"), 0.1);
	Mark(TEXT("line:m1"), 0.0);
	const FName Guard(TEXT("門衛"));
	MovieScene->TagBinding(Guard, UE::MovieScene::FFixedObjectBindingID(MovieScene->AddPossessable(TEXT("Guard"), AEvsTalker::StaticClass()), MovieSceneSequenceID::Root));

	FEvsEventDef Event;
	TArray<FEvsEventError> Errors;
	TestTrue(TEXT("試しの台本を読める"), EvsEvent::Parse(FString::Printf(TEXT("{ \"id\": \"ev_qts_marks\", \"start\": { \"by\": [\"talk\"], \"who\": \"qts_marks\" }, \"do\": [ { \"say\": \"l1\", \"text\": \"まえ\" },"
		" { \"playCinematic\": \"%s\", \"cast\": [{ \"role\": \"門衛\", \"who\": \"talker_a\" }, { \"role\": \"無い役\", \"who\": \"talker_a\" }],"
		" \"lines\": [ { \"say\": \"m1\", \"text\": \"一つ目\" }, { \"say\": \"m2\", \"text\": \"二つ目\" }, { \"say\": \"m3\", \"text\": \"三つ目\" } ] },"
		" { \"say\": \"l2\", \"text\": \"あと\" }, { \"flag\": \"story.qts_marks\" } ] }"), *Sequence->GetPathName()), TEXT("ev_qts_marks.event.json"), Event, Errors));
	const_cast<FEvsMasterData&>(Rig.Master->Get()).Events.Add(Event);	// この試験の世界だけのデータ
	UEvsAudioSubsystem* Audio = Rig.GameMode->GetGameInstance()->GetSubsystem<UEvsAudioSubsystem>();
	FString Speaker, Line;
	double Now = FPlatformTime::Seconds();
	auto Send = [&]()	// 窓の文を全部出して、1 回だけ送る
	{
		EStep Step = Rig.GameMode->AdvanceDialogue(Now += 100.0);
		return Step == EStep::ShowAll ? Rig.GameMode->AdvanceDialogue(Now += 100.0) : Step;
	};
	auto Shows = [&](const TCHAR* Want) { FString Text; bool bDone = false; return Rig.GameMode->GetDialogueView(Speaker, Text, bDone, Now += 100.0) && Text.Contains(Want); };
	auto Player = [&]() -> ULevelSequencePlayer*	// いま流れているか、止まっている映像
	{
		for (TActorIterator<ALevelSequenceActor> It(Rig.World); It; ++It)
		{
			ULevelSequencePlayer* Found = It->GetSequencePlayer();
			if (Found && Found->GetSequence() == Sequence && (Found->IsPlaying() || Found->IsPaused()))
			{
				return Found;
			}
		}
		return nullptr;
	};
	auto Begin = [&]()	// 1 つ目の台詞が出る所まで
	{
		Rig.GameMode->UpdateStageHold();	// 前の台本が終わったので、止めるのをやめる
		Rig.Progress->SetFlags({});
		Rig.GameMode->Talk(TEXT("qts_marks"), Speaker, Line);
		Send();
		Rig.GameMode->UpdateCinematic();
		return Rig.GameMode->IsCinematicPlaying() && Shows(TEXT("一つ目"));
	};
	auto RunUntil = [&](TFunctionRef<bool()> Done)
	{
		for (int32 Frame = 0; Frame < 120 && !Done(); ++Frame)
		{
			Rig.Wrapper.TickTestWorld(1.f / 30.f);
			Rig.GameMode->UpdateCinematic();
		}
		return Done();
	};

	if (TestTrue(TEXT("始まりの目印なら、映像の始めで台詞が出る"), Begin()))
	{
		AEvsTalker* Villager = Rig.GameMode->FindTalker(TEXT("talker_a"));
		const FMovieSceneObjectBindingIDs* Tagged = MovieScene->AllTaggedBindings().Find(Guard);
		ULevelSequencePlayer* Movie = Player();
		if (TestTrue(TEXT("映像は止まっていて、役と村人がいる"), Movie && Movie->IsPaused() && Villager && Tagged && Tagged->IDs.Num() == 1))
		{
			const TArray<UObject*> Bound = Movie->GetBoundObjects(Tagged->IDs[0]);
			TestTrue(TEXT("役「門衛」は村人になる"), Bound.Num() == 1 && Bound[0] == Villager);
		}
		TestTrue(TEXT("台詞の間も曲は止めたまま"), Audio && Audio->IsMusicSuspended());
		Rig.GameMode->UpdateStageHold();
		TestTrue(TEXT("台詞の間も世界の時間は止めたまま"), Rig.Flow->IsHoldingForScene());
		Rig.GameMode->UpdateDialogue(FVector(9.0e6, 9.0e6, 0.0), FVector2D::ZeroVector);
		TestTrue(TEXT("映像の途中の台詞は、離れても閉じない"), Rig.GameMode->IsDialogueOpen());
		RunUntil([]() { return false; });
		TestTrue(TEXT("送るまでは、何コマたっても進まない"), Rig.GameMode->IsCinematicPlaying() && Shows(TEXT("一つ目")));

		TestTrue(TEXT("送ると窓が閉じ、続きが流れる"), Send() == EStep::Closed && !Rig.GameMode->IsDialogueOpen() && Rig.GameMode->IsCinematicPlaying() && Player() && Player()->IsPlaying());
		TestTrue(TEXT("次の目印で、次の台詞が出る"), RunUntil([&]() { return Rig.GameMode->IsDialogueOpen(); }) && Shows(TEXT("二つ目")));
		Movie = Player();
		TestTrue(TEXT("止まったのは目印の時刻"), Movie && Movie->IsPaused() && FMath::IsNearlyEqual(Movie->GetCurrentTime().AsSeconds(), 0.3, 0.02));
		TestTrue(TEXT("同じ時刻の目印は、続けて次の台詞を出す"), Send() == EStep::NextLine && Shows(TEXT("三つ目")));
		TestTrue(TEXT("最後の台詞を送ると、残りが流れる"), Send() == EStep::Closed && Rig.GameMode->IsCinematicPlaying() && !Rig.GameMode->IsDialogueOpen());
		TestTrue(TEXT("映像が終わると、映像の次の台詞が出る"), RunUntil([&]() { return !Rig.GameMode->IsCinematicPlaying(); }) && Shows(TEXT("あと")));
		TestTrue(TEXT("曲が戻る"), Audio && !Audio->IsMusicSuspended());
		Send();
		TestTrue(TEXT("台本の残りも行う"), !Rig.GameMode->IsDialogueOpen() && Rig.Progress->HasFlag(TEXT("story.qts_marks")));
	}
	Rig.GameMode->CloseDialogue();

	// 目印で止まっている所から飛ばす。
	if (TestTrue(TEXT("もう一度、始めの台詞から流れる"), Begin()))
	{
		TestTrue(TEXT("飛ばすと映像も窓も閉じ、台本は最後まで進む"), Rig.GameMode->SkipScript() && !Rig.GameMode->IsCinematicPlaying() && !Rig.GameMode->IsDialogueOpen()
			&& Rig.Progress->HasFlag(TEXT("story.qts_marks")) && !Player());
		TestTrue(TEXT("飛ばしても曲が戻る"), Audio && !Audio->IsMusicSuspended());
		Rig.GameMode->UpdateCinematic();
		TestFalse(TEXT("飛ばした後は、残りの台詞が出ない"), Rig.GameMode->IsDialogueOpen());
	}
	// 次の目印へ流れている途中で飛ばす：目印の絵で止まらず、最後の絵まで進む（役の人を途中の場所に残さない）。
	if (TestTrue(TEXT("飛ばした後も、また始めの台詞から流れる"), Begin()))
	{
		Send();
		Rig.Wrapper.TickTestWorld(1.f / 30.f);
		Rig.GameMode->UpdateCinematic();
		ULevelSequencePlayer* Movie = Player();
		if (TestTrue(TEXT("次の目印の手前を流れている"), Movie && Movie->IsPlaying() && Movie->GetCurrentTime().AsSeconds() < 0.3))
		{
			double Shown = 0.0;	// 絵にした時刻のうち、いちばん後（秒）
			const FFrameRate Rate = Movie->GetFrameRate();
			Movie->OnSequenceUpdated().AddLambda([&Shown, Rate](const UMovieSceneSequencePlayer&, FFrameTime Current, FFrameTime) { Shown = FMath::Max(Shown, Rate.AsSeconds(Current)); });
			TestTrue(TEXT("流れている途中でも飛ばせる"), Rig.GameMode->SkipScript() && !Rig.GameMode->IsCinematicPlaying() && !Rig.GameMode->IsDialogueOpen()
				&& Rig.Progress->HasFlag(TEXT("story.qts_marks")) && Audio && !Audio->IsMusicSuspended());
			Movie->OnSequenceUpdated().Clear();
			TestTrue(FString::Printf(TEXT("最後の絵まで進む（%.2f 秒）"), Shown), Shown > 0.9);
		}
	}
	// 目印で止まっている所で閉じる。
	if (TestTrue(TEXT("飛ばした後も、始めから流れる"), Begin()))
	{
		Rig.GameMode->CloseDialogue();
		Rig.GameMode->UpdateCinematic();
		TestTrue(TEXT("途中で閉じると、残りの命令は行わない"), !Rig.GameMode->IsCinematicPlaying() && !Rig.GameMode->IsDialogueOpen() && !Rig.Progress->HasFlag(TEXT("story.qts_marks")) && Audio && !Audio->IsMusicSuspended());
	}
	Rig.Close(*this);
	return true;
}

// 演出を飛ばす（DEC-349(12)・370(4)）：カメラを使う台本と、カメラのある章の場面だけ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsSkipScriptTest, "Evs.Game.Talk.Acceptance.SkipScript", QtsFlags)
bool FEvsQtsSkipScriptTest::RunTest(const FString& Parameters)
{
	FQtsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Speaker, Line, Message;
	const FName Temple(TEXT("story.ch05_temple"));
	Rig.Progress->SetFlags({});
	if (TestTrue(TEXT("カメラを使う台本が始まる"), Rig.GameMode->Talk(TEXT("ch05_clerk"), Speaker, Line)))
	{
		const int32 History = Rig.GameMode->GetDialogueHistory().Num();
		TestTrue(TEXT("飛ばせる"), Rig.GameMode->CanSkipScript() && !Rig.Progress->HasFlag(Temple));
		Rig.GameMode->UpdateStageHold();
		TestTrue(TEXT("カメラの台本の間は、世界の時間を止める"), Rig.Flow->IsHoldingForScene());
		TestTrue(TEXT("飛ばすと窓が閉じ、印は立つ"), Rig.GameMode->SkipScript() && !Rig.GameMode->IsDialogueOpen() && Rig.Progress->HasFlag(Temple));
		Rig.GameMode->UpdateStageHold();
		TestFalse(TEXT("飛ばすと、止めるのをやめる"), Rig.Flow->IsHoldingForScene());
		TestEqual(TEXT("見ていない台詞は、読み返しに足さない"), Rig.GameMode->GetDialogueHistory().Num(), History);
		TestTrue(TEXT("もう一度話しかけられる"), Rig.GameMode->Talk(TEXT("ch05_clerk"), Speaker, Line) && Line.Contains(TEXT("水路図")));
		Rig.GameMode->CloseDialogue();
	}
	if (TestTrue(TEXT("カメラを使わない会話が始まる"), Rig.GameMode->Talk(TEXT("talker_a"), Speaker, Line)))
	{
		Rig.GameMode->UpdateStageHold();
		TestFalse(TEXT("ふつうの会話では、時間を止めない"), Rig.Flow->IsHoldingForScene());
		TestTrue(TEXT("ふつうの会話は飛ばせず、窓も閉じない"), !Rig.GameMode->CanSkipScript() && !Rig.GameMode->SkipScript() && Rig.GameMode->IsDialogueOpen());
		TestTrue(TEXT("依頼の画面を閉じる"), Rig.GameMode->DeclineQuestOffer(Message) && Rig.Flow->GetState().Screen == EEvsScreen::Playing);	// 残すと、次の台本が依頼の画面を開けない
		Rig.GameMode->CloseDialogue();
	}
	TestFalse(TEXT("窓が無ければ何もしない"), Rig.GameMode->SkipScript());

	// 依頼を含む台本：返事は必ず待ち、返事のあとは残りを飛ばす。
	{
		FEvsEventDef Event;
		TArray<FEvsEventError> Errors;
		TestTrue(TEXT("試しの台本を読める"), EvsEvent::Parse(TEXT("{ \"id\": \"ev_qts\", \"start\": { \"by\": [\"talk\"], \"who\": \"qts_giver\" }, \"do\": [ { \"camera\": \"hero\" }, { \"say\": \"l1\", \"text\": \"あ\" },"
			" { \"offer\": \"q_first_hunt\", \"accepted\": [ { \"say\": \"l2\", \"text\": \"い\" }, { \"flag\": \"story.qts\" } ], \"declined\": [] } ] }"), TEXT("ev_qts.event.json"), Event, Errors));
		const_cast<FEvsMasterData&>(Rig.Master->Get()).Events.Add(Event);	// この試験の世界だけのデータ
		Rig.Quest->SetLog(FEvsQuestLog());
		TestTrue(TEXT("依頼のある台本が始まる"), Rig.GameMode->Talk(TEXT("qts_giver"), Speaker, Line));
		TestTrue(TEXT("飛ばすと、依頼の画面で止まる"), Rig.GameMode->SkipScript() && Rig.Flow->GetState().Screen == EEvsScreen::QuestOffer && !Rig.Progress->HasFlag(TEXT("story.qts")));
		const bool bAccepted = Rig.GameMode->AcceptQuestOffer(Message);
		TestTrue(FString::Printf(TEXT("依頼を受けられる（%s）"), *Message), bAccepted);
		TestTrue(TEXT("受けると残りが進む"), Rig.Progress->HasFlag(TEXT("story.qts")));
		TestFalse(TEXT("受けると窓が閉じる"), Rig.GameMode->IsDialogueOpen());
	}

	// 章の場面。
	const FEvsChapterDef* Chapter = EvsChapter::Find(Rig.Master->Get().Chapters, TEXT("ch04"));
	if (TestNotNull(TEXT("第 4 章"), Chapter))
	{
		EvsTravel::FTownSite Town;
		Town.Id = FName(*Chapter->Town);
		Town.Center = FVector2D(500.0, 500.0);
		Town.RadiusM = 100.0;
		Rig.GameMode->SetTravelTowns({ Town });
		FEvsChapterLineDef Plain;
		Plain.Who = TEXT("hero");
		Plain.Text = TEXT("ふつうの行");
		FEvsChapterLineDef Camera = Plain;
		Camera.Camera = TEXT("10,10");
		Rig.GameMode->ShowScene({ Plain, Camera }, Chapter);
		TestTrue(TEXT("カメラのある場面は飛ばせる"), Rig.GameMode->CanSkipScript() && Rig.GameMode->SkipScript() && !Rig.GameMode->IsDialogueOpen());
		Rig.GameMode->ShowScene({ Plain, Plain }, Chapter);
		TestTrue(TEXT("カメラも光る線も無い場面は飛ばせない"), !Rig.GameMode->SkipScript() && Rig.GameMode->IsDialogueOpen());
		Rig.GameMode->CloseDialogue();
	}
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsShopDataTest, "Evs.Game.Shop.Acceptance.Data", QtsFlags)
bool FEvsQtsShopDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	const bool bLoaded = Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}
	if (!TestTrue(TEXT("GameData を誤りなく読める"), bLoaded && Errors.Num() == 0))
	{
		return false;
	}
	Errors.Reset();
	TestTrue(TEXT("施設の定義に誤りが無い"), EvsServices::ValidateStock(Data.Scenario.Services, Data.Items, Data.People, Errors) && Errors.Num() == 0);
	int32 ShopCount = 0;
	int32 CheapestShopPrice = MAX_int32;
	for (const FEvsServiceDef& Service : Data.Scenario.Services)
	{
		if (Service.Kind != EEvsServiceKind::Shop)
		{
			continue;
		}
		++ShopCount;
		for (const FName ItemId : Service.Items)
		{
			const FEvsItemDef* Item = Data.FindItem(ItemId);
			if (!TestNotNull(*FString::Printf(TEXT("店 %s の品「%s」が品物にある"), *Service.Id.ToString(), *ItemId.ToString()), Item))
			{
				continue;
			}
			CheapestShopPrice = FMath::Min(CheapestShopPrice, Item->Price);
			// 買って売り戻すと必ず損をする（お金を増やす往復が無い）。
			TestTrue(*FString::Printf(TEXT("%s を買って売り戻すと、お金が減る（買値 %d・売値 %d）"), *Item->Name, Item->Price, EvsServices::SellPrice(*Item)), Item->Price > EvsServices::SellPrice(*Item));
			// けむりだまは、仮の場面のどの店にも並ばない（DEC-231。仮の宝箱に置く。町で売るのはアルデラだけ。DEC-363(3)）。
			TestTrue(*FString::Printf(TEXT("店 %s にけむりだまは並ばない"), *Service.Id.ToString()), ItemId != FName(TEXT("ball_kemuri")));
		}
	}
	TestTrue(TEXT("店がある"), ShopCount > 0);
	// 全品について：売値は買値の半分以下で、負でない。
	for (const FEvsItemDef& Item : Data.Items)
	{
		const int32 Sell = EvsServices::SellPrice(Item);
		TestTrue(*FString::Printf(TEXT("%s の売値は 0 以上で、買値の半分以下"), *Item.Id.ToString()), Sell >= 0 && Sell * 2 <= FMath::Max(0, Item.Price));
	}
	// 傭兵（DEC-239）：雇う値段は人ごとではなく、値段の段（mercenary_ranks.json）。雇える段が 1 つ以上ある。値段の並びは利用者が決める材料として記録する。
	const TArray<int32> HireRanks = EvsGrowth::HireRanks(Data.Growth);
	TestTrue(TEXT("雇える段がある"), HireRanks.Num() > 0);
	FString Prices;
	for (const int32 Rank : HireRanks)
	{
		const FEvsMercRankDef* Def = EvsGrowth::RankDef(Data.Growth, Rank);
		TestTrue(*FString::Printf(TEXT("段 %d の値段は 0 より大きい"), Rank), Def && Def->HirePrice > 0);
		Prices += Def ? FString::Printf(TEXT("%s %d "), *Def->Name, Def->HirePrice) : FString();
	}
	AddInfo(FString::Printf(TEXT("店 %d 軒・いちばん安い品 %d・雇う段の値段：%s"), ShopCount, CheapestShopPrice, *Prices));
	return true;
}

// 12.02〜12.05・18：店の一覧から買う・売る・泊まる・雇う、のゲームの流れ（ワールドあり）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQtsShopLoopTest, "Evs.Game.Shop.Acceptance.Loop", QtsFlags)
bool FEvsQtsShopLoopTest::RunTest(const FString& Parameters)
{
	FQtsRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	FString Message;
	const TArray<const FEvsItemDef*> Stock = Rig.GameMode->GetShopItems(TEXT("shop_a"));
	if (!TestTrue(TEXT("仮の店に品がある"), Stock.Num() > 0))
	{
		Rig.Close(*this);
		return false;
	}
	const FEvsItemDef& First = *Stock[0];

	// 12.03.02・12.03.03：連打しても、払える数だけ買える。お金が負にならない。買っても品ぞろえは減らない（店に在庫は無い）。
	Rig.SetInventory(First.Price * 3 + 10);
	int32 Bought = 0;
	for (int32 Press = 0; Press < 5; ++Press)
	{
		Bought += Rig.GameMode->BuyFromShop(TEXT("shop_a"), 0, Message) ? 1 : 0;
	}
	TestEqual(TEXT("5 回押しても、3 つ分のお金で買えるのは 3 つ"), Bought, 3);
	TestEqual(TEXT("お金は 3 つ分だけ減り、残りは 10"), Rig.Gold(), 10);
	TestEqual(TEXT("持ち物は 3 つ増える"), Rig.Inventory->GetCount(First.Id), 3);
	TestTrue(TEXT("買っても、店の品ぞろえも値段も変わらない"), Rig.GameMode->GetShopItems(TEXT("shop_a")).Num() == Stock.Num() && Rig.GameMode->GetShopItems(TEXT("shop_a"))[0]->Price == First.Price);
	// 範囲の外の行・知らない店では、何も起きない。
	TestFalse(TEXT("行の番号が負なら買えない"), Rig.GameMode->BuyFromShop(TEXT("shop_a"), -1, Message));
	TestFalse(TEXT("行の番号が品の数以上なら買えない"), Rig.GameMode->BuyFromShop(TEXT("shop_a"), Stock.Num(), Message));
	TestFalse(TEXT("知らない店では買えない"), Rig.GameMode->BuyFromShop(TEXT("no_such"), 0, Message));
	TestTrue(TEXT("何も起きなかった（お金も個数も同じ）"), Rig.Gold() == 10 && Rig.Inventory->GetCount(First.Id) == 3);

	// 12.03.02：同じ品は 99 個まで。99 個持っていれば買えず、お金も減らない。98 個なら買える。
	Rig.SetInventory(First.Price * 2, First.Id, EvsInventory::MaxStack);
	TestFalse(TEXT("99 個持っていると買えない"), Rig.GameMode->BuyFromShop(TEXT("shop_a"), 0, Message));
	TestTrue(TEXT("お金も個数も同じ"), Rig.Gold() == First.Price * 2 && Rig.Inventory->GetCount(First.Id) == EvsInventory::MaxStack);
	TestTrue(TEXT("理由に 99 個の上限が出る"), Message.Contains(TEXT("99")));
	Rig.SetInventory(First.Price * 2, First.Id, EvsInventory::MaxStack - 1);
	TestTrue(TEXT("98 個なら買える"), Rig.GameMode->BuyFromShop(TEXT("shop_a"), 0, Message) && Rig.Inventory->GetCount(First.Id) == EvsInventory::MaxStack);

	// 12.03.03：店の一覧を開いて何も買わずに出ても、何も払わない。
	Rig.SetInventory(1000);
	TestTrue(FString::Printf(TEXT("店を使うと一覧が開く（%s）"), *Message), Rig.GameMode->UseService(TEXT("shop_a"), Message) && Rig.Flow->GetState().Screen == EEvsScreen::Shop);
	TestTrue(TEXT("何も買わずに出られる"), Rig.Flow->CloseShop() && Rig.Flow->GetState().Screen == EEvsScreen::Playing);
	TestEqual(TEXT("お金は減らない"), Rig.Gold(), 1000);
	// 付けている装備は持ち物に入っていないので、売れない（DEC-184 ③）。売れる物は持ち物にある売値のある品だけ。
	{
		const FEvsPartyMember* Hero = EvsParty::FindProtagonist(Rig.Party->GetRoster());
		const bool bEquipped = Hero && !Hero->Weapon.IsNone();
		TestTrue(TEXT("主人公は武器を付けている（試験の前提）"), bEquipped);
		TestEqual(TEXT("持ち物が空なら、売れる物は無い（付けている装備は含まれない）"), Rig.GameMode->GetSellableItems().Num(), 0);
		Rig.SetInventory(0, First.Id, 1);
		const TArray<const FEvsItemDef*> Sellable = Rig.GameMode->GetSellableItems();
		TestTrue(TEXT("持ち物にある品だけが売れる物に並ぶ"), Sellable.Num() == 1 && Sellable[0]->Id == First.Id);
		TestTrue(TEXT("売れて、半値が入り、品が持ち物から消える"), Rig.GameMode->SellAtShop(TEXT("shop_a"), 0, Message) && Rig.Gold() == EvsServices::SellPrice(First) && Rig.Inventory->GetCount(First.Id) == 0);
		TestFalse(TEXT("売り切った品は、もう売れない"), Rig.GameMode->SellAtShop(TEXT("shop_a"), 0, Message));
	}

	// 12.04.01・12.04.02：宿代が 1 足りなければ泊まれず、体力もお金も変わらない。ちょうどなら泊まれて、全員の体力が戻る。
	const FEvsServiceDef* InnDef = Rig.Master->Get().Scenario.Services.FindByPredicate([](const FEvsServiceDef& S) { return S.Id == TEXT("inn_a"); });
	const FEvsPartyMember* Companion = Rig.Party->GetRoster().Members.FindByPredicate([](const FEvsPartyMember& M) { return !M.Protagonist && M.State == EEvsMemberState::Active; });
	const int32 CompanionUnit = Companion ? Rig.GameMode->FindCompanionUnitId(Companion->PersonId) : 0;
	if (TestTrue(TEXT("宿と、ワールドにいる仲間がいる（試験の前提）"), InnDef && CompanionUnit != 0))
	{
		// 宿泊料は、同行している人数 × 1 人分（DEC-386）。
		const int32 Guests = EvsParty::CountByState(Rig.Party->GetRoster(), EEvsMemberState::Active);
		const int32 InnFee = InnDef->Price * Guests;
		TestTrue(TEXT("主人公と仲間がいるので、宿泊料は 1 人分より高い（試験の前提）"), Guests >= 2 && InnFee > InnDef->Price);
		float Hp = 0.f;
		float MaxHp = 0.f;
		Rig.Units->SetUnitHealth(CompanionUnit, 1.f);
		Rig.SetInventory(InnFee - 1);
		TestFalse(TEXT("宿代が 1 足りなければ泊まれない"), Rig.GameMode->UseService(TEXT("inn_a"), Message));
		TestTrue(TEXT("お金も体力も変わらない"), Rig.Gold() == InnFee - 1 && Rig.Units->GetUnitHealth(CompanionUnit, Hp, MaxHp) && Hp == 1.f);
		// 夜に泊まると、次の日の朝になる（利用者の決定 2026-12-06）。泊まれなかったときは時刻も変わらない。
		Rig.Progress->TimeOfDayHours = 21.5;
		const int32 DayBefore = Rig.Progress->DayIndex;
		Rig.SetInventory(InnFee - 1);
		Rig.GameMode->UseService(TEXT("inn_a"), Message);
		TestTrue(TEXT("泊まれなかったとき、時刻も日も変わらない"), Rig.Progress->TimeOfDayHours == 21.5 && Rig.Progress->DayIndex == DayBefore);
		Rig.SetInventory(InnFee);
		TestTrue(FString::Printf(TEXT("宿代がちょうどなら泊まれる（%s）"), *Message), Rig.GameMode->UseService(TEXT("inn_a"), Message));
		TestEqual(TEXT("宿代が引かれる"), Rig.Gold(), 0);
		TestTrue(TEXT("体力が最大へ戻る"), Rig.Units->GetUnitHealth(CompanionUnit, Hp, MaxHp) && Hp == MaxHp);
		TestTrue(FString::Printf(TEXT("夜に泊まると次の日の朝になる（%d 日目 %.2f 時）"), Rig.Progress->DayIndex, Rig.Progress->TimeOfDayHours),
			Rig.Progress->DayIndex == DayBefore + 1 && Rig.Progress->TimeOfDayHours == EvsWorldTime::MorningHour);
		TestTrue(TEXT("泊まった知らせに、朝になったことが出る"), Message.Contains(TEXT("朝になり")));
		// 夜明け前に泊まると、同じ日の朝になる。
		Rig.Progress->TimeOfDayHours = 3.0;
		Rig.SetInventory(InnFee);
		Rig.GameMode->UseService(TEXT("inn_a"), Message);
		TestTrue(TEXT("夜明け前に泊まると、同じ日の朝になる"), Rig.Progress->DayIndex == DayBefore + 1 && Rig.Progress->TimeOfDayHours == EvsWorldTime::MorningHour);
		// お触れのあとは、宿の主人が声をかける。宿代は同じ（DEC-363）。
		TestFalse(TEXT("お触れの前は、宿の主人は何も言わない"), Message.Contains(TEXT("お触れ")));
		const FName Decree(TEXT("story.folk_sinas_decree"));
		Rig.Progress->SetFlag(Decree);
		Rig.SetInventory(InnFee - 1);
		TestFalse(TEXT("お触れのあとも、宿代が 1 足りなければ泊まれない"), Rig.GameMode->UseService(TEXT("inn_a"), Message));
		TestFalse(TEXT("泊まれなかったときは、声をかけない"), Message.Contains(TEXT("お触れ")));
		Rig.SetInventory(InnFee);
		TestTrue(TEXT("お触れのあとに泊まれる"), Rig.GameMode->UseService(TEXT("inn_a"), Message));
		TestTrue(TEXT("宿の主人が「お触れの若者だね」と言い、宿代は同じ"), Message.Contains(TEXT("お触れの若者だね")) && Rig.Gold() == 0);
		Rig.Progress->ClearFlag(Decree);
	}

	// 12.05：雇い場。雇う値段が 1 足りなければ雇えず、名簿もお金も変わらない。ちょうどなら雇えて、名簿とワールドに入る。
	const FEvsServiceDef* RecruitDef = Rig.Master->Get().Scenario.Services.FindByPredicate([](const FEvsServiceDef& S) { return S.Id == TEXT("recruit_a"); });
	const FEvsPersonDef* FirstHire = nullptr;
	if (RecruitDef)
	{
		for (const int32 PersonId : RecruitDef->People)
		{
			const FEvsPersonDef* Person = Rig.Master->Get().People.FindByPredicate([PersonId](const FEvsPersonDef& P) { return P.PersonId == PersonId; });
			if (Person && !EvsParty::Find(Rig.Party->GetRoster(), PersonId))
			{
				FirstHire = Person;
				break;
			}
		}
	}
	if (TestNotNull(TEXT("雇える人がいる（試験の前提）"), FirstHire))
	{
		// 値段は選んでいる段で決まる（DEC-239。始めは兵士の段）。
		const int32 Tier = Rig.Party->GetRecruitTier();
		const FEvsMercRankDef* TierDef = EvsGrowth::RankDef(Rig.Master->Get().Growth, Tier);
		TestNotNull(TEXT("選んでいる段が表にある"), TierDef);
		const int32 Cost = TierDef ? TierDef->HirePrice : 0;
		const int32 RosterBefore = Rig.Party->GetRoster().Members.Num();
		const int32 AlliesBefore = Rig.Units->GetAliveCount(EEvsTeam::Ally);
		if (Cost > 0)
		{
			Rig.SetInventory(Cost - 1);
			TestFalse(TEXT("段の値段が 1 足りなければ雇えない"), Rig.GameMode->UseService(TEXT("recruit_a"), Message));
			TestTrue(TEXT("名簿もお金も同じ"), Rig.Party->GetRoster().Members.Num() == RosterBefore && Rig.Gold() == Cost - 1);
		}
		Rig.SetInventory(Cost);
		TestTrue(FString::Printf(TEXT("ちょうどなら雇える（%s）"), *Message), Rig.GameMode->UseService(TEXT("recruit_a"), Message));
		const FEvsPartyMember* Hired = EvsParty::Find(Rig.Party->GetRoster(), FirstHire->PersonId);
		TestTrue(TEXT("並びの先頭の人が、選んだ段の階級の傭兵として名簿に入る"), Hired && Hired->bMercenary && Hired->Rank == Tier && Rig.Party->GetRoster().Members.Num() == RosterBefore + 1);
		TestEqual(TEXT("ワールドにも 1 人増える"), Rig.Units->GetAliveCount(EEvsTeam::Ally), AlliesBefore + 1);
		TestEqual(TEXT("お金が雇う値段だけ減る"), Rig.Gold(), 0);
	}

	// 18：買った結果が、保存して読み直しても同じ（二重にならず、消えない）。
	Rig.SetInventory(First.Price * 5, First.Id, 1);
	TestTrue(TEXT("買える"), Rig.GameMode->BuyFromShop(TEXT("shop_a"), 0, Message));
	const int32 GoldAfterBuy = Rig.Gold();
	TestTrue(FString::Printf(TEXT("記録できる（%s）"), *Message), Rig.GameMode->SaveToSlotIndex(0, Message));
	Rig.SetInventory(0);
	TestTrue(FString::Printf(TEXT("読み込める（%s）"), *Message), Rig.GameMode->LoadFromSlotIndex(0, Message));
	TestTrue(TEXT("お金と個数が、買った直後のまま戻る"), Rig.Gold() == GoldAfterBuy && Rig.Inventory->GetCount(First.Id) == 2);
	TestTrue(TEXT("読み込んだ後も、続けて買える"), Rig.GameMode->BuyFromShop(TEXT("shop_a"), 0, Message) && Rig.Inventory->GetCount(First.Id) == 3 && Rig.Gold() == GoldAfterBuy - First.Price);

	Rig.Close(*this);
	return true;
}

#endif
