// 仮の洞窟（WFC で作ったダンジョンの並び）をゲームの中で組み立てる受入の試験（利用者の決定 2026-12-08：出発点の近くに仮の洞窟・1 階・8m のマス・仮の箱）。
// 確かめるのは外から見える結果：並びの読み込み、入口の位置、壁の箱の数と当たり、通路は通れる、輪・ステップの範囲（長方形）、中で輪を使うと入口の外へ出る。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Dbt の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "CollisionQueryParams.h"
#include "EvsDungeon.h"
#include "EvsDungeonActor.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsGroundSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "EvsTestTiming.h"
#include "EvsTestParty.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags DbtFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
}

// 読み込み：仮の場面のダンジョンは GameData/dungeons の並びを読み、成り立ち（入口から出口へ届く）、WFC の部屋が 3 つ以上ある。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDbtDataTest, "Evs.Game.DungeonBuild.Acceptance.Data", DbtFlags)
bool FEvsDbtDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		for (const FString& Error : Errors)
		{
			AddError(Error);
		}
		return false;
	}
	if (!TestTrue(TEXT("仮の場面にダンジョンがある"), Data.Scenario.Dungeons.Num() > 0 && Data.Dungeons.Num() == Data.Scenario.Dungeons.Num()))
	{
		return false;
	}
	const FEvsDungeonLayout& Cave = Data.Dungeons[0];
	TestEqual(TEXT("並びの ID が場面の ID と同じ"), Cave.Id, Data.Scenario.Dungeons[0].Id.ToString());
	TestTrue(TEXT("並びが成り立つ"), EvsDungeon::Check(Cave).bOk);
	TestEqual(TEXT("1 マスは 8m"), Cave.CellM, 8.0);
	TestTrue(TEXT("部屋が 3 つ以上"), EvsDungeon::Spots(Cave).Num() >= 3);

	// 成り立たない並びは読み込みで断る（入口から出口へ届かない）。
	FEvsDungeonLayout Cut = Cave;
	for (FString& Row : Cut.Rows)
	{
		Row.ReplaceCharInline(EvsDungeon::Corridor, EvsDungeon::Wall);
	}
	TestFalse(TEXT("通路を埋めた並びは、出口へ届かないので成り立たない"), EvsDungeon::Check(Cut).bOk);
	return true;
}

// ワールド：場面を組み立てると、仮の洞窟が入口の位置に立ち、壁は当たり、通路は通れる。中は輪の使える場所で、輪で入口の外へ出る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDbtWorldTest, "Evs.Game.DungeonBuild.Acceptance.World", DbtFlags)
bool FEvsDbtWorldTest::RunTest(const FString& Parameters)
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
	UGameInstance* GameInstance = World->GetGameInstance();
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	UEvsProgressSubsystem* Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("人物の表"), Units) || !TestNotNull(TEXT("マスターデータ"), Master)
		|| !TestNotNull(TEXT("持ち物"), Inventory) || !TestNotNull(TEXT("進行"), Progress)
		|| !TestTrue(TEXT("仮の洞窟が 1 つ立っている"), GameMode->GetDungeonActors().Num() == 1 && GameMode->GetDungeonActors()[0] != nullptr))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	const AEvsDungeonActor* Cave = GameMode->GetDungeonActors()[0];
	const FEvsDungeonLayout& L = Cave->GetLayout();
	const FEvsScenarioDungeonDef& Def = Master->Get().Scenario.Dungeons[0];
	TestTrue(TEXT("組み立てた並びは、読み込んだ並びと同じ"), L.Rows == Master->Get().Dungeons[0].Rows);
	const TArray<FIntPoint> In = EvsDungeon::FindCells(L, EvsDungeon::Entrance);
	const TArray<FIntPoint> Out = EvsDungeon::FindCells(L, EvsDungeon::Exit);
	if (!TestTrue(TEXT("入口と出口が 1 つずつ"), In.Num() == 1 && Out.Num() == 1))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	const FVector2D InM = EvsDungeon::CellCenterM(L, In[0]);
	TestTrue(TEXT("入口のマスの中心は、場面の基準＋決めたずれ"), InM.Equals(GameMode->GetScenarioOrigin() + Def.Entrance, 0.01));

	// 壁の箱：歩けるマスに接する壁のマスの数だけ。
	int32 Expected = 0;
	for (int32 Y = 0; Y < L.Height; ++Y)
	{
		for (int32 X = 0; X < L.Width; ++X)
		{
			bool bNext = false;
			for (int32 Dy = -1; Dy <= 1; ++Dy)
			{
				for (int32 Dx = -1; Dx <= 1; ++Dx)
				{
					bNext |= EvsDungeon::IsWalkable(EvsDungeon::CellAt(L, X + Dx, Y + Dy));
				}
			}
			Expected += (EvsDungeon::CellAt(L, X, Y) == EvsDungeon::Wall && bNext) ? 1 : 0;
		}
	}
	TestEqual(TEXT("壁の箱は、歩けるマスに接する壁のマスの数"), Cave->GetWallCount(), Expected);

	// 当たり：入口から北の通路へは通れ、入口から西の壁へは当たる（腰の高さの線で確かめる）。
	auto Hits = [World, Ground](const FVector2D& FromM, const FVector2D& ToM)
	{
		const auto Z = [Ground](const FVector2D& P) { return (Ground && Ground->HasTerrain() ? Ground->GetGroundZ(P.X * 100.0, P.Y * 100.0) : 0.0) + 100.0; };
		FHitResult Hit;
		return World->LineTraceSingleByChannel(Hit, FVector(FromM * 100.0, Z(FromM)), FVector(ToM * 100.0, Z(ToM)), ECC_Visibility, FCollisionQueryParams(TEXT("DbtTrace"), true));
	};
	TestTrue(TEXT("入口の北は通路"), EvsDungeon::IsWalkable(EvsDungeon::CellAt(L, In[0].X, In[0].Y - 1)));
	TestFalse(TEXT("入口から北の通路へは何にも当たらない"), Hits(InM, EvsDungeon::CellCenterM(L, In[0] + FIntPoint(0, -1))));
	TestTrue(TEXT("入口の西は壁"), EvsDungeon::CellAt(L, In[0].X - 1, In[0].Y) == EvsDungeon::Wall);
	TestTrue(TEXT("入口から西の壁へは当たる"), Hits(InM, EvsDungeon::CellCenterM(L, In[0] + FIntPoint(-1, 0))));

	// 輪・ステップの範囲：並び全体の長方形。出口はダンジョン、入口の 1 マス南（外）は地上。
	const TArray<EvsTravel::FDungeonSite>& Sites = GameMode->GetTravelDungeons();
	TestTrue(TEXT("輪の範囲に洞窟がある（長方形）"), Sites.ContainsByPredicate([&](const EvsTravel::FDungeonSite& S)
	{
		return S.Id == Def.Id && S.HalfSizeM.Equals(EvsDungeon::BoundsHalfSizeM(L));
	}));
	const FVector2D OutsideM = EvsDungeon::CellCenterM(L, In[0] + FIntPoint(0, 1));
	const FVector2D ExitM = EvsDungeon::CellCenterM(L, Out[0]);
	auto PutLeader = [Units](const FVector2D& PosM) { Units->SetLeaderLocation(FVector(PosM.X * 100.0, PosM.Y * 100.0, Units->GetLeaderLocation().Z)); };
	Progress->SetFlags({});
	GameMode->SetTravelTowns({});
	PutLeader(OutsideM);
	GameMode->UpdateQuestGoals();
	TestTrue(TEXT("入口の外は地上"), GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Overworld);
	PutLeader(InM);
	GameMode->UpdateQuestGoals();
	PutLeader(ExitM);
	GameMode->UpdateQuestGoals();
	TestTrue(TEXT("出口（いのりの輪の円）はダンジョンの中"), GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Dungeon);

	// 中で輪を使うと、入口の外（中へ入る直前に外で最後に立っていた位置）へ出る。
	FEvsInventoryState Rings;
	Rings.Items.Add(TEXT("tool_inori_no_wa"), 1);
	Inventory->SetState(Rings);
	FString Message;
	TestTrue(FString::Printf(TEXT("洞窟の中で輪を使える（%s）"), *Message), GameMode->UseTravelItem(TEXT("tool_inori_no_wa"), Message));
	const FVector Leader = Units->GetLeaderLocation();
	TestTrue(TEXT("入口の外へ出る"), FVector2D::Distance(FVector2D(Leader.X, Leader.Y), OutsideM * 100.0) < 1.0);
	TestTrue(TEXT("いまは地上"), GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Overworld);

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 洞窟の中の道（利用者の決定「洞窟だけ道をたどる」）：入口にいる仲間は、奥の部屋の主人公のそばまで、壁のマスに一度も入らずに歩いて来る。
// 比べ：洞窟の並びを渡さないと、同じ場面で仲間は壁を通り抜ける（この試験が通り抜けを見分けられることの確かめ）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDbtWalkTest, "Evs.Game.DungeonBuild.Acceptance.Walk", DbtFlags)
bool FEvsDbtWalkTest::RunTest(const FString& Parameters)
{
	using EvsTestTiming::FrameSec;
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
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	UEvsPartySubsystem* Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
	if (!TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("人物の表"), Units) || !TestNotNull(TEXT("名簿"), Party)
		|| !TestTrue(TEXT("洞窟の並びが人物の表に渡っている"), Units->GetDungeons().Num() == 1))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	const FEvsDungeonLayout L = Units->GetDungeons()[0];
	const TArray<FIntPoint> In = EvsDungeon::FindCells(L, EvsDungeon::Entrance);
	const TArray<FIntPoint> Out = EvsDungeon::FindCells(L, EvsDungeon::Exit);
	TArray<int32> Companions;
	for (const FEvsPartyMember& Member : Party->GetRoster().Members)
	{
		const int32 UnitId = Member.Protagonist ? 0 : GameMode->FindCompanionUnitId(Member.PersonId);
		if (UnitId != 0)
		{
			Companions.Add(UnitId);
		}
	}
	if (!TestTrue(TEXT("入口と出口と仲間がいる"), In.Num() == 1 && Out.Num() == 1 && Companions.Num() > 0))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	auto GroundAt = [Ground](const FVector2D& PosM)
	{
		return FVector(PosM * 100.0, Ground && Ground->HasTerrain() ? Ground->GetGroundZ(PosM.X * 100.0, PosM.Y * 100.0) : 0.0);
	};
	const FVector Leader = GroundAt(EvsDungeon::CellCenterM(L, Out[0]));
	const FVector2D StartM = EvsDungeon::CellCenterM(L, In[0]);

	// 仲間を入口に置き、主人公を奥の部屋に置いて歩かせる。壁のマスに入った回数と、最後の主人公までの距離を数える。
	auto Walk = [&](float Seconds, int32& OutWallFrames, double& OutFarthestM)
	{
		for (int32 Index = 0; Index < Companions.Num(); ++Index)
		{
			Units->SetUnitLocation(Companions[Index], GroundAt(StartM + FVector2D(0.0, (Index - Companions.Num() / 2) * 0.6)));	// 入口のマス（幅 8m）の中に並べる
		}
		OutWallFrames = 0;
		const int32 Frames = FMath::CeilToInt(Seconds / FrameSec);
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			Units->SetLeaderLocation(Leader);
			Wrapper.TickTestWorld(FrameSec);
			for (const int32 UnitId : Companions)
			{
				FVector Where;
				if (Units->GetUnitLocation(UnitId, Where))
				{
					const FIntPoint Cell = EvsDungeon::CellAtM(L, FVector2D(Where) * 0.01);
					if (EvsDungeon::ContainsM(L, FVector2D(Where) * 0.01) && EvsDungeon::CellAt(L, Cell.X, Cell.Y) == EvsDungeon::Wall)
					{
						if (OutWallFrames++ < 5)
						{
							AddInfo(FString::Printf(TEXT("壁のマスにいた：コマ %d・単位 %d・マス (%d, %d)・位置 (%.1f, %.1f) m"), Frame, UnitId, Cell.X, Cell.Y, Where.X * 0.01, Where.Y * 0.01));
						}
					}
				}
			}
		}
		OutFarthestM = 0.0;
		for (const int32 UnitId : Companions)
		{
			FVector Where;
			if (Units->GetUnitLocation(UnitId, Where))
			{
				OutFarthestM = FMath::Max(OutFarthestM, FVector2D::Distance(FVector2D(Where), FVector2D(Leader)) * 0.01);
			}
		}
	};
	int32 WallFrames = 0;
	double FarthestM = 0.0;
	Walk(90.f, WallFrames, FarthestM);
	AddInfo(FString::Printf(TEXT("道をたどる：仲間 %d 人、壁のマスにいたコマ %d、主人公からいちばん遠い仲間 %.1f m"), Companions.Num(), WallFrames, FarthestM));
	TestEqual(TEXT("仲間は壁のマスに一度も入らない"), WallFrames, 0);
	TestTrue(TEXT("仲間は奥の部屋の主人公のそば（2 マス＝16m 以内）まで来る"), FarthestM <= 16.0);

	// 比べ：並びを渡さなければ、まっすぐ向かって壁を通り抜ける。
	Units->SetDungeons({});
	Walk(30.f, WallFrames, FarthestM);
	AddInfo(FString::Printf(TEXT("並びを渡さない：壁のマスにいたコマ %d"), WallFrames));
	TestTrue(TEXT("並びを渡さないと、仲間は壁を通り抜ける（試験が見分けられる）"), WallFrames > 0);

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
