// 世界のレベルで出す敵の群れの出どころ（世界の文書の群れか、仮の場面の群れか）の試験。
// 決め方：世界の文書（レベルの世界情報）の群れと仮の場面の群れを両方出す（DEC-287。DEC-277 の「どちらか一方」を置き換えた）。
// 確かめるのは外から見える結果：どちらを使ったか、出す群れの種類・数・位置、場面の群れの中心に場面の中心を足すこと、記録に出る出どころの名前。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Egs の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsWorldActors.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EgsFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsWorldEnemyGroup EgsWorldGroup(const TCHAR* Id, const TCHAR* Type, int32 Count, double X, double Y, double Spread)
	{
		FEvsWorldEnemyGroup Group;
		Group.Id = Id;
		Group.UnitType = Type;
		Group.Count = Count;
		Group.Center = FVector2D(X, Y);
		Group.SpreadM = Spread;
		return Group;
	}

	FEvsEnemyGroupDef EgsScenarioGroup(const TCHAR* Type, int32 Count, double X, double Y, float Spread)
	{
		FEvsEnemyGroupDef Group;
		Group.UnitType = Type;
		Group.Count = Count;
		Group.Center = FVector2D(X, Y);
		Group.SpreadM = Spread;
		return Group;
	}
}

// 出どころの判定（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEgsSourceRuleTest, "Evs.Game.WorldEnemies.SourceRule", EgsFlags)
bool FEvsEgsSourceRuleTest::RunTest(const FString& Parameters)
{
	using namespace EvsEnemySource;
	TArray<FEvsEnemyGroupDef> Scenario;
	Scenario.Add(EgsScenarioGroup(TEXT("mon_001"), 12, 120.0, 40.0, 12.f));
	Scenario.Add(EgsScenarioGroup(TEXT("mon_003"), 10, -60.0, 180.0, 10.f));
	const FVector2D Origin(1000.0, -500.0);
	TArray<FPlacedGroup> Out;

	// 世界の群れが無ければ、場面の群れ。中心には場面の中心を足す。
	{
		const ESource Source = Resolve(TArray<FEvsWorldEnemyGroup>(), Scenario, Origin, Out);
		TestTrue(TEXT("世界の群れが無ければ、仮の場面の群れを使う"), Source == ESource::Scenario);
		TestEqual(TEXT("場面の群れがそのまま出る"), Out.Num(), 2);
		if (Out.Num() == 2)
		{
			TestTrue(TEXT("1 つ目の種類"), Out[0].UnitType == FName(TEXT("mon_001")));
			TestEqual(TEXT("1 つ目の数"), Out[0].Count, 12);
			TestTrue(TEXT("場面の群れの中心に、場面の中心を足す"), Out[0].CenterM.Equals(FVector2D(1120.0, -460.0)));
			TestTrue(TEXT("散らばり"), FMath::IsNearlyEqual(Out[0].SpreadM, 12.f));
			TestTrue(TEXT("数を決める種の元は、場面に書いた中心のまま（今までの決まりを変えない）"), Out[0].PackSeedBase.Equals(FVector2D(120.0, 40.0)));
		}
		TestEqual(TEXT("出どころの名前（場面）"), FString(SourceName(Source)), FString(TEXT("仮の場面の敵の群れ")));
	}

	// 世界の群れと場面の群れの両方があれば、両方を出す（DEC-287）。世界の群れが先で、中心は世界座標のまま。
	{
		TArray<FEvsWorldEnemyGroup> World;
		World.Add(EgsWorldGroup(TEXT("ENM-000001"), TEXT("mon_005"), 4, -250.0, 300.0, 6.0));
		const ESource Source = Resolve(World, Scenario, Origin, Out);
		TestTrue(TEXT("両方あれば、両方を使う"), Source == ESource::Both);
		TestEqual(TEXT("世界の群れ 1 と場面の群れ 2 が出る"), Out.Num(), 3);
		if (Out.Num() == 3)
		{
			TestTrue(TEXT("世界の群れには世界の印がある"), Out[0].bFromWorld);
			TestTrue(TEXT("場面の群れには世界の印が無い"), !Out[1].bFromWorld && !Out[2].bFromWorld);
			TestTrue(TEXT("場面の群れの中心には、場面の中心を足す"), Out[1].CenterM.Equals(FVector2D(1120.0, -460.0)));
			TestTrue(TEXT("種類"), Out[0].UnitType == FName(TEXT("mon_005")));
			TestEqual(TEXT("数"), Out[0].Count, 4);
			TestTrue(TEXT("中心は世界座標のまま（場面の中心を足さない）"), Out[0].CenterM.Equals(FVector2D(-250.0, 300.0)));
			TestTrue(TEXT("散らばり"), FMath::IsNearlyEqual(Out[0].SpreadM, 6.f));
		}
		TestEqual(TEXT("出どころの名前（両方）"), FString(SourceName(Source)), FString(TEXT("世界の文書と仮の場面の敵の群れ")));
	}

	// 世界の群れだけなら、世界の群れだけ。
	{
		TArray<FEvsWorldEnemyGroup> World;
		World.Add(EgsWorldGroup(TEXT("ENM-000001"), TEXT("mon_005"), 4, -250.0, 300.0, 6.0));
		const ESource Source = Resolve(World, TArray<FEvsEnemyGroupDef>(), Origin, Out);
		TestTrue(TEXT("場面の群れが無ければ、世界の群れだけ"), Source == ESource::World);
		TestEqual(TEXT("世界の群れ 1"), Out.Num(), 1);
		TestEqual(TEXT("出どころの名前（世界）"), FString(SourceName(Source)), FString(TEXT("世界の文書の敵の群れ")));
	}

	// どちらも空なら、場面の群れ（空）。
	{
		const ESource Source = Resolve(TArray<FEvsWorldEnemyGroup>(), TArray<FEvsEnemyGroupDef>(), Origin, Out);
		TestTrue(TEXT("どちらも空なら場面の側"), Source == ESource::Scenario);
		TestEqual(TEXT("出す群れが無い"), Out.Num(), 0);
	}

	// 再び呼んでも、前の結果が残らない。
	{
		TArray<FEvsWorldEnemyGroup> World;
		World.Add(EgsWorldGroup(TEXT("ENM-000001"), TEXT("mon_005"), 4, 0.0, 0.0, 6.0));
		World.Add(EgsWorldGroup(TEXT("ENM-000002"), TEXT("mon_001"), 2, 10.0, 10.0, 0.0));
		Resolve(World, Scenario, Origin, Out);
		TestEqual(TEXT("世界の群れ 2 つと場面の群れ 2 つ"), Out.Num(), 4);
		Resolve(TArray<FEvsWorldEnemyGroup>(), Scenario, Origin, Out);
		TestEqual(TEXT("次の呼び出しで、前の結果が消える"), Out.Num(), 2);
		TestTrue(TEXT("場面の群れに切り替わっている"), Out[0].UnitType == FName(TEXT("mon_001")));
	}
	return true;
}

// 遊びの中：世界情報に群れが無ければ場面の群れ、あれば世界の群れと場面の群れの両方で、敵を出す（DEC-287）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEgsSourceInGameTest, "Evs.Game.WorldEnemies.InGame", EgsFlags)
bool FEvsEgsSourceInGameTest::RunTest(const FString& Parameters)
{
	// (1) 世界のレベルが無い（今までの試験の世界）：場面の群れを使う。
	{
		FTestWorldWrapper Wrapper;
		if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
			!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
		{
			Wrapper.ForwardErrorMessages(this);
			Wrapper.DestroyTestWorld(true);
			return false;
		}
		UWorld* World = Wrapper.GetTestWorld();
		AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
		UEvsMasterDataSubsystem* Master = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
		if (TestNotNull(TEXT("進行役"), GameMode) && TestNotNull(TEXT("マスターデータ"), Master))
		{
			TestTrue(TEXT("世界のレベルが無ければ、仮の場面の群れを使う"), GameMode->GetEnemySource() == EvsEnemySource::ESource::Scenario);
			TestEqual(TEXT("出した群れの数が、場面の群れの数と同じ"), GameMode->GetEnemyGroupCount(), Master->Get().Scenario.EnemyGroups.Num());
		}
		Wrapper.DestroyTestWorld(true);
	}

	// (2) 世界のレベルの世界情報に群れがある：世界の群れと場面の群れの両方を使う。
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
		// 場面が指す世界のレベル（場面の worldId）に見せる。町が 1 つ以上あれば世界のレベルとみなされる。
		Info->WorldId = Master->Get().Scenario.WorldId;
		FEvsTownAnchor Anchor;
		Anchor.TownId = TEXT("EGS-TOWN");
		Anchor.Name = TEXT("試験の町");
		Anchor.RadiusM = 40.0;
		Info->Towns.Add(Anchor);
		Info->StartTownId = Anchor.TownId;
		Info->EnemyGroups.Add(EgsWorldGroup(TEXT("ENM-000001"), TEXT("mon_001"), 3, 60.0, 70.0, 5.0));
		Info->EnemyGroups.Add(EgsWorldGroup(TEXT("ENM-000002"), TEXT("mon_003"), 2, -60.0, 70.0, 5.0));
		if (TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
		{
			AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
			if (TestNotNull(TEXT("進行役"), GameMode))
			{
				const bool bScenario = Master->Get().Scenario.EnemyGroups.Num() > 0;
				TestTrue(TEXT("世界の文書の群れがあれば、場面の群れと両方を使う"), GameMode->GetEnemySource() == (bScenario ? EvsEnemySource::ESource::Both : EvsEnemySource::ESource::World));
				TestEqual(TEXT("出した群れの数が、世界の群れ 2 と場面の群れの数の和"), GameMode->GetEnemyGroupCount(), 2 + Master->Get().Scenario.EnemyGroups.Num());
			}
		}
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
	}
	return true;
}

#endif
