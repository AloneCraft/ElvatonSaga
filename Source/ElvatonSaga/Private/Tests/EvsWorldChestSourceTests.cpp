// 世界のレベルで出す宝箱の出どころ（世界の文書の宝箱と、仮の場面の宝箱を両方出す。DEC-289）の試験。
// 確かめるのは外から見える結果：出す宝箱の並び・位置・中身、名前の重なりと正しくない宝箱を出さないこと、ゲームの中に出る宝箱の数と位置。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Ecs の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsWorldActors.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EcsFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsWorldChest EcsWorldChest(const TCHAR* Id, double X, double Y, const TCHAR* Item, int32 Count)
	{
		FEvsWorldChest Chest;
		Chest.Id = Id;
		Chest.Center = FVector2D(X, Y);
		FEvsWorldChestItem Line;
		Line.Item = Item;
		Line.Count = Count;
		Chest.Items.Add(Line);
		return Chest;
	}

	FEvsChestDef EcsScenarioChest(const TCHAR* Id, double X, double Y)
	{
		FEvsChestDef Def;
		Def.Id = Id;
		Def.Location = FVector2D(X, Y);
		Def.Item = TEXT("potion");
		Def.Count = 1;
		return Def;
	}
}

// 出どころの決め方（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEcsResolveTest, "Evs.Game.WorldChests.SourceRule", EcsFlags)
bool FEvsEcsResolveTest::RunTest(const FString& Parameters)
{
	const TSet<FName> ItemIds = { TEXT("potion"), TEXT("antidote") };
	const FVector2D Origin(1000.0, -500.0);
	TArray<FEvsChestDef> Out;
	TArray<FString> Skipped;

	// 世界の宝箱を先に、場面の宝箱を後に。世界の宝箱の位置は、場面の中心からの差に直す。
	EvsChestSource::Resolve({ EcsWorldChest(TEXT("CHS-000001"), 1030.0, -470.0, TEXT("antidote"), 2) }, { EcsScenarioChest(TEXT("chest_a"), 5.0, 6.0) }, Origin, ItemIds, Out, Skipped);
	TestEqual(TEXT("両方出す：2 つ"), Out.Num(), 2);
	TestEqual(TEXT("飛ばしたものは無い"), Skipped.Num(), 0);
	if (Out.Num() == 2)
	{
		TestEqual(TEXT("1 つ目は世界の宝箱"), Out[0].Id, FName(TEXT("CHS-000001")));
		TestTrue(TEXT("世界の宝箱の位置は場面の中心からの差（30, 30）"), Out[0].Location.Equals(FVector2D(30.0, 30.0)));
		const TArray<FEvsChestEntry> Contents = EvsChest::Contents(Out[0]);
		TestTrue(TEXT("世界の宝箱の中身は どくけし 2"), Contents.Num() == 1 && Contents[0].Item == FName(TEXT("antidote")) && Contents[0].Count == 2);
		TestEqual(TEXT("2 つ目は場面の宝箱（そのまま）"), Out[1].Id, FName(TEXT("chest_a")));
		TestTrue(TEXT("場面の宝箱の位置は変えない"), Out[1].Location.Equals(FVector2D(5.0, 6.0)));
	}

	// どちらか一方だけでもよい。
	EvsChestSource::Resolve({}, { EcsScenarioChest(TEXT("chest_a"), 5.0, 6.0) }, Origin, ItemIds, Out, Skipped);
	TestEqual(TEXT("世界の宝箱が無ければ場面の宝箱だけ"), Out.Num(), 1);
	EvsChestSource::Resolve({ EcsWorldChest(TEXT("CHS-000001"), 0.0, 0.0, TEXT("potion"), 1) }, {}, Origin, ItemIds, Out, Skipped);
	TestEqual(TEXT("場面の宝箱が無ければ世界の宝箱だけ"), Out.Num(), 1);

	// 出さないもの：名前の重なり（世界どうし・世界と場面）、品が無い、個数が範囲の外、名前が空。
	Skipped.Reset();
	EvsChestSource::Resolve({
			EcsWorldChest(TEXT("CHS-000001"), 0.0, 0.0, TEXT("potion"), 1),
			EcsWorldChest(TEXT("CHS-000001"), 10.0, 0.0, TEXT("potion"), 1),
			EcsWorldChest(TEXT("chest_a"), 20.0, 0.0, TEXT("potion"), 1),
			EcsWorldChest(TEXT("CHS-000004"), 30.0, 0.0, TEXT("no_such_item"), 1),
			EcsWorldChest(TEXT("CHS-000005"), 40.0, 0.0, TEXT("potion"), 0),
			EcsWorldChest(TEXT(""), 50.0, 0.0, TEXT("potion"), 1) },
		{ EcsScenarioChest(TEXT("chest_a"), 5.0, 6.0), EcsScenarioChest(TEXT("chest_b"), 7.0, 8.0) }, Origin, ItemIds, Out, Skipped);
	TArray<FName> Ids;
	for (const FEvsChestDef& Def : Out) { Ids.Add(Def.Id); }
	TestEqual(TEXT("出すのは CHS-000001・chest_a（世界）・chest_b の 3 つ"), Ids.Num(), 3);
	TestTrue(TEXT("並びは CHS-000001・chest_a・chest_b"), Ids.Num() == 3 && Ids[0] == FName(TEXT("CHS-000001")) && Ids[1] == FName(TEXT("chest_a")) && Ids[2] == FName(TEXT("chest_b")));
	TestTrue(TEXT("同じ名前の 2 つ目の chest_a は、世界の方（位置 20 − 中心）を残す"), Out.Num() == 3 && Out[1].Location.Equals(FVector2D(20.0, 0.0) - Origin));
	TestEqual(TEXT("出さなかった 5 つに理由がある"), Skipped.Num(), 5);
	return true;
}

// ゲームの中：世界情報に宝箱があれば、場面の宝箱と一緒に出る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEcsInGameTest, "Evs.Game.WorldChests.InGame", EcsFlags)
bool FEvsEcsInGameTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる（世界情報つき）"), Wrapper.CreateTestWorld(EWorldType::Game)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsMasterDataSubsystem* Master = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
	if (!TestNotNull(TEXT("世界情報を置ける"), Info) || !TestNotNull(TEXT("マスターデータ"), Master))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Info->WorldId = Master->Get().Scenario.WorldId;
	FEvsTownAnchor Anchor;
	Anchor.TownId = TEXT("ECS-TOWN");
	Anchor.Name = TEXT("試験の町");
	Anchor.RadiusM = 40.0;
	Info->Towns.Add(Anchor);
	Info->StartTownId = Anchor.TownId;
	// 町の中の宝箱（DEC-453）：ガレリアがある世界では、町の中心からのずれの位置に出る。
	Anchor.TownId = TEXT("TWN-000008");
	Anchor.Name = TEXT("もう 1 つの試験の町");	// 町のデータと名前が合うと、ほかの町が無いという警告が出るので替える
	Anchor.PlazaM = FVector2D(500.0, 600.0);
	Info->Towns.Add(Anchor);
	Info->Chests.Add(EcsWorldChest(TEXT("CHS-000001"), 160.0, 170.0, TEXT("potion"), 2));
	Info->Chests.Add(EcsWorldChest(TEXT("CHS-000002"), -160.0, 170.0, TEXT("no_such_item"), 1));	// 出さない（警告だけ）
	AddExpectedError(TEXT("世界の宝箱 CHS-000002 を出しません"), EAutomationExpectedErrorFlags::Contains, 1);
	if (TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		int32 Count = 0;
		bool bFoundWorldChest = false;
		bool bFoundTownChest = false;
		const FEvsChestDef* TownChest = Master->Get().Scenario.Chests.FindByPredicate([](const FEvsChestDef& C) { return C.Town == TEXT("TWN-000008"); });
		for (TActorIterator<AEvsChest> It(World); It; ++It)
		{
			++Count;
			const FVector L = It->GetActorLocation();
			bFoundWorldChest |= FVector2D(L.X, L.Y).Equals(FVector2D(16000.0, 17000.0), 1.0);
			bFoundTownChest |= TownChest && FVector2D(L.X, L.Y).Equals((FVector2D(500.0, 600.0) + TownChest->Location) * 100.0, 1.0);
		}
		TestEqual(TEXT("出た宝箱の数が、正しい世界の宝箱 1 と場面の宝箱の数の和"), Count, 1 + Master->Get().Scenario.Chests.Num());
		TestTrue(TEXT("ガレリアの宝箱は、町の中心からのずれの位置に出る"), bFoundTownChest);
		TestTrue(TEXT("世界の宝箱は世界座標 (160, 170) m に出る"), bFoundWorldChest);
	}
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
