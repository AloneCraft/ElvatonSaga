// 宝箱（仕様書 11.06）の受入の試験。利用者の決定（2026-12-06。DEC-246）：鍵は無く、調べれば開く。中身は決まった品だけ（くじは無い）。
// 持ち物が満杯で全部は入らないときは、入る分だけ渡し、残りは箱に残って、保存しても消えない。
// 確かめるのは外から見える結果だけ：持ち物の数・進行の印・宝箱の名前の表示・お知らせの文・記録の往復。
// 確かめない案：鍵・罠・二人同時の操作・開ける途中の中断（鍵が無く、開けるのは一瞬で終わるため。DEC-246）、抽選（くじは使わない）。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsChestAcceptance
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsChestEntry Row(const TCHAR* Item, int32 Count)
	{
		FEvsChestEntry Entry;
		Entry.Item = Item;
		Entry.Count = Count;
		return Entry;
	}

	FEvsInventoryState Bag(std::initializer_list<TPair<const TCHAR*, int32>> Items)
	{
		FEvsInventoryState State;
		for (const TPair<const TCHAR*, int32>& Item : Items)
		{
			State.Items.Add(Item.Key, Item.Value);
		}
		return State;
	}

	void DeleteTestSlots()
	{
		for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
		{
			IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index)), false, true, true);
		}
	}
}

// 11.06.01・11.06.03 の決まり（ワールドに触れない関数）：中身の行、入る分だけの受け取り、空の判定、印の名前、データの確かめ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChestAcceptanceRulesTest, "Evs.Game.Chest.Acceptance.Rules", EvsChestAcceptance::Flags)
bool FEvsChestAcceptanceRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsChestAcceptance;
	// 中身の行：items が空なら item と count の 1 行。items があれば item と count は使わない。
	FEvsChestDef Single;
	Single.Id = TEXT("one");
	Single.Item = TEXT("potion");
	Single.Count = 3;
	TArray<FEvsChestEntry> Contents = EvsChest::Contents(Single);
	TestTrue(TEXT("item と count だけの箱は 1 行"), Contents.Num() == 1 && Contents[0].Item == FName(TEXT("potion")) && Contents[0].Count == 3);
	FEvsChestDef Multi = Single;
	Multi.Items = { Row(TEXT("old_sword"), 1), Row(TEXT("potion"), 5) };
	Contents = EvsChest::Contents(Multi);
	TestTrue(TEXT("items があれば、その行だけ（item と count は使わない）"), Contents.Num() == 2 && Contents[0].Item == FName(TEXT("old_sword")) && Contents[1].Count == 5);

	// 入る分だけ：がんやくを 97 個持っていれば、5 個のうち 2 個。剣は 1 個とも入る。
	TArray<int32> Give = EvsChest::Receivable(Contents, { 0, 0 }, Bag({ { TEXT("potion"), 97 } }));
	TestTrue(TEXT("満杯に近い品は入る分だけ、ほかの品は全部"), Give.Num() == 2 && Give[0] == 1 && Give[1] == 2);
	TestEqual(TEXT("受け取り済みの分は配らない（残り 3 個のうち、空き 2 個）"), EvsChest::Receivable(Contents, { 1, 2 }, Bag({ { TEXT("potion"), 97 } }))[1], 2);
	TestEqual(TEXT("99 個持っていれば 0 個"), EvsChest::Receivable(Contents, { 0, 0 }, Bag({ { TEXT("potion"), 99 } }))[1], 0);
	// 同じ品が 2 行にあっても、合わせて空きを超えない。
	const TArray<FEvsChestEntry> Twice = { Row(TEXT("potion"), 2), Row(TEXT("potion"), 2) };
	Give = EvsChest::Receivable(Twice, { 0, 0 }, Bag({ { TEXT("potion"), 96 } }));
	TestTrue(TEXT("同じ品の 2 行は、合わせて空きの 3 個まで（2 個と 1 個）"), Give[0] == 2 && Give[1] == 1);

	// 空の判定。
	TestFalse(TEXT("何も受け取っていない箱は空でない"), EvsChest::IsEmpty(Contents, { 0, 0 }));
	TestFalse(TEXT("一部だけ受け取った箱は空でない"), EvsChest::IsEmpty(Contents, { 1, 4 }));
	TestTrue(TEXT("全部受け取った箱は空"), EvsChest::IsEmpty(Contents, { 1, 5 }));

	// 印の名前：全部受け取った印は前からの保存と同じ「chest.<Id>」。
	TestEqual(TEXT("空の印は chest.<Id>（前からの保存と同じ）"), EvsChest::EmptyFlag(TEXT("chest_a")), FName(TEXT("chest.chest_a")));
	TestEqual(TEXT("一部の印は chest.<Id>.<行>.<数>"), EvsChest::TakenFlag(TEXT("chest_a"), 1, 3), FName(TEXT("chest.chest_a.1.3")));

	// データの確かめ：名前の重なり・空の名前・無い品・個数の範囲外を見つける。正しいデータは通す。
	const TSet<FName> ItemIds = { TEXT("potion"), TEXT("old_sword") };
	TArray<FString> Errors;
	FEvsChestDef Other = Multi;
	Other.Id = TEXT("two");
	TestTrue(TEXT("名前の違う 2 つの正しい宝箱は通る"), EvsChest::Validate({ Single, Other }, ItemIds, Errors) && Errors.Num() == 0);
	Errors.Reset();
	TestFalse(TEXT("同じ名前の宝箱が 2 つあれば断る"), EvsChest::Validate({ Single, Single }, ItemIds, Errors));
	FEvsChestDef NoName = Single;
	NoName.Id = NAME_None;
	Errors.Reset();
	TestFalse(TEXT("名前の無い宝箱は断る"), EvsChest::Validate({ NoName }, ItemIds, Errors));
	FEvsChestDef Unknown = Other;
	Unknown.Items = { Row(TEXT("no_such_item"), 1) };
	Errors.Reset();
	TestFalse(TEXT("無い品の宝箱は断る"), EvsChest::Validate({ Unknown }, ItemIds, Errors));
	for (const int32 Bad : { 0, -1, 100 })
	{
		FEvsChestDef Wrong = Other;
		Wrong.Items = { Row(TEXT("potion"), Bad) };
		Errors.Reset();
		TestFalse(*FString::Printf(TEXT("個数 %d の宝箱は断る（1〜99）"), Bad), EvsChest::Validate({ Wrong }, ItemIds, Errors));
	}
	return true;
}

// 11.06.01〜03 をゲームの中で：同じ見た目の別の箱を別々に開け、満杯で一部を受け取って保存・読み込みしても残りが合い、
// 受け取った分をもう一度もらえない。前からの保存（空の印だけ）も空の箱として読める。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChestAcceptanceWorldTest, "Evs.Game.Chest.Acceptance.World", EvsChestAcceptance::Flags)
bool FEvsChestAcceptanceWorldTest::RunTest(const FString& Parameters)
{
	using namespace EvsChestAcceptance;
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UGameInstance* GameInstance = World->GetGameInstance();
	UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
	UEvsProgressSubsystem* Progress = GameInstance->GetSubsystem<UEvsProgressSubsystem>();
	UEvsSaveSubsystem* Save = GameInstance->GetSubsystem<UEvsSaveSubsystem>();
	if (!TestNotNull(TEXT("持ち物"), Inventory) || !TestNotNull(TEXT("進行"), Progress) || !TestNotNull(TEXT("記録"), Save))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	DeleteTestSlots();

	// 同じ見た目の 2 つの箱：剣 1 本とがんやく 5 個の箱、がんやく 2 個の箱。
	FEvsChestDef BigDef;
	BigDef.Id = TEXT("accept_chest_big");
	BigDef.Items = { Row(TEXT("old_sword"), 1), Row(TEXT("potion"), 5) };
	FEvsChestDef SmallDef;
	SmallDef.Id = TEXT("accept_chest_small");
	SmallDef.Item = TEXT("potion");
	SmallDef.Count = 2;
	AEvsChest* Big = World->SpawnActor<AEvsChest>(FVector(0.0, 0.0, 0.0), FRotator::ZeroRotator);
	AEvsChest* Small = World->SpawnActor<AEvsChest>(FVector(0.0, 300.0, 0.0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("宝箱を置ける"), Big) || !TestNotNull(TEXT("2 つ目の宝箱を置ける"), Small))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Big->Setup(BigDef);
	Small->Setup(SmallDef);
	TestEqual(TEXT("開ける前の名前"), Big->GetLabel(), FString(TEXT("宝箱（E で開ける）")));

	// 満杯に近い（がんやく 97 個）：剣は 1 本、がんやくは 2 個だけ受け取り、3 個は箱に残る。
	FEvsInventoryState Start;
	Start.Items.Add(TEXT("potion"), 97);
	Inventory->SetState(Start);
	FString Message;
	TestTrue(TEXT("満杯に近くても、入る分は受け取れる"), Big->Interact(nullptr, Message));
	TestTrue(FString::Printf(TEXT("受け取った品と、残りが箱にあることを知らせる（%s）"), *Message),
		Message.Contains(TEXT("を 1 個")) && Message.Contains(TEXT("を 2 個")) && Message.Contains(TEXT("残りは宝箱に入ったまま")));
	TestTrue(TEXT("剣 1 本と、がんやく 99 個"), Inventory->GetCount(TEXT("old_sword")) == 1 && Inventory->GetCount(TEXT("potion")) == 99);
	TestFalse(TEXT("残りがあるので、空の印は立たない"), Progress->HasFlag(Big->GetFlagName()));
	TestTrue(TEXT("受け取った数は行ごとの印で持つ（全部受け取った剣の行も）"), Progress->HasFlag(EvsChest::TakenFlag(BigDef.Id, 1, 2)) && Progress->HasFlag(EvsChest::TakenFlag(BigDef.Id, 0, 1)));
	TestEqual(TEXT("残りのある箱の名前"), Big->GetLabel(), FString(TEXT("宝箱（まだ中身がある・E で受け取る）")));
	TestFalse(TEXT("99 個のままでは、残りを受け取れない"), Big->Interact(nullptr, Message));
	TestTrue(FString::Printf(TEXT("受け取れない理由が出る（%s）"), *Message), Message.Contains(TEXT("持ち物がいっぱい")));
	TestEqual(TEXT("受け取れなかったとき、剣も増えない（もう 1 本もらえない）"), Inventory->GetCount(TEXT("old_sword")), 1);

	// 別の箱は別々：小さい箱は、大きい箱を開けたことと関係なく閉じたまま。
	TestEqual(TEXT("同じ見た目の別の箱は、閉じたまま"), Small->GetLabel(), FString(TEXT("宝箱（E で開ける）")));

	// 保存してから、残りをもらい、読み込む：記録したときの残り（3 個）に戻る。
	FString Error;
	const FString Slot = UEvsSaveSubsystem::SlotName(0);
	TestTrue(FString::Printf(TEXT("一部を受け取った状態で記録できる（%s）"), *Error), Save->SaveToSlot(Slot, FVector::ZeroVector, Error));
	Inventory->RemoveItem(TEXT("potion"), 50);
	TestTrue(TEXT("空きを作ると、残りの 3 個を受け取れる"), Big->Interact(nullptr, Message) && Inventory->GetCount(TEXT("potion")) == 52);
	TestTrue(TEXT("全部受け取ると、空の印だけが残り、行ごとの印は消える"), Progress->HasFlag(Big->GetFlagName()) && !Progress->HasFlag(EvsChest::TakenFlag(BigDef.Id, 1, 2))
		&& !Progress->HasFlag(EvsChest::TakenFlag(BigDef.Id, 1, 5)) && !Progress->HasFlag(EvsChest::TakenFlag(BigDef.Id, 0, 1)));
	TestEqual(TEXT("空の箱の名前"), Big->GetLabel(), FString(TEXT("宝箱（空）")));
	FVector Where;
	TestTrue(FString::Printf(TEXT("記録を読み込める（%s）"), *Error), Save->LoadFromSlot(Slot, Where, Error));
	TestTrue(TEXT("読み込むと、記録したときの残り（がんやく 3 個）に戻り、空の印は無い"), !Big->IsEmpty() && !Progress->HasFlag(Big->GetFlagName()));
	TestTrue(TEXT("持ち物も記録したとき（剣 1 本・がんやく 99 個）"), Inventory->GetCount(TEXT("old_sword")) == 1 && Inventory->GetCount(TEXT("potion")) == 99);
	const TArray<int32> Taken = Big->GetTaken();
	TestTrue(TEXT("読み込んだ受け取り済みの数：剣 1・がんやく 2"), Taken.Num() == 2 && Taken[0] == 1 && Taken[1] == 2);
	Inventory->RemoveItem(TEXT("potion"), 10);
	TestTrue(TEXT("読み込んだ後、残りの 3 個だけを受け取れる"), Big->Interact(nullptr, Message) && Inventory->GetCount(TEXT("potion")) == 92 && Inventory->GetCount(TEXT("old_sword")) == 1);
	for (int32 Again = 0; Again < 3; ++Again)
	{
		TestFalse(*FString::Printf(TEXT("空の箱をもう一度調べても何も出ない（%d 回目）"), Again + 1), Big->Interact(nullptr, Message));
	}
	TestTrue(TEXT("何度調べても、持ち物は変わらない"), Inventory->GetCount(TEXT("potion")) == 92 && Inventory->GetCount(TEXT("old_sword")) == 1);

	// 小さい箱を全部受け取る：1 回で空になり、行ごとの印は作らない。
	TestTrue(TEXT("小さい箱は 1 回で全部受け取れる"), Small->Interact(nullptr, Message) && Inventory->GetCount(TEXT("potion")) == 94);
	TestTrue(TEXT("全部受け取った箱は、空の印だけ"), Progress->HasFlag(Small->GetFlagName()) && !Progress->HasFlag(EvsChest::TakenFlag(SmallDef.Id, 0, 2)));

	// 前からの保存：空の印（chest.<Id>）だけを持っていれば、中身が何行あっても空の箱として読む。
	Progress->ClearFlag(Big->GetFlagName());
	TestFalse(TEXT("印を消すと、空でない"), Big->IsEmpty());
	Progress->SetFlag(EvsChest::EmptyFlag(BigDef.Id));
	TestTrue(TEXT("前からの保存の空の印だけで、空の箱になる"), Big->IsEmpty() && Big->GetLabel() == TEXT("宝箱（空）"));

	DeleteTestSlots();
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
