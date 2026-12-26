// 上下の階を同じ世界で歩く（DEC-373(4)・377）の受入の試験。2 階建ての並びを世界に置き、高さ・組み立て・歩き・出口・記録を確かめる。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Dfl の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "HAL/FileManager.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "CollisionQueryParams.h"
#include "EvsDungeon.h"
#include "EvsDungeonActor.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsGroundSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "EvsWorldActors.h"
#include "EvsTestTiming.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags DflFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	constexpr double DflBaseZ = 100000.0;	// 場面の物から離れた、空の高さ

	// 試験用の 2 階建て（9×7）。1 階の (2, 3) から東へ上り、2 階の (4, 3) に降りる。(3〜5, 1) と (7, 3〜5) は両方の階に床がある。
	FEvsDungeonLayout DflLayout()
	{
		FEvsDungeonLayout L;
		L.Id = TEXT("two_floors");
		L.Width = 9;
		L.Height = 7;
		L.CellM = 8.0;
		L.Rows = { TEXT("#########"), TEXT("#...X...#"), TEXT("#.#####.#"), TEXT("E+^^###.#"), TEXT("#######.#"), TEXT("#######.#"), TEXT("#########") };
		FEvsDungeonFloor Upper;
		Upper.Rows = { TEXT("#########"), TEXT("###...###"), TEXT("####+####"), TEXT("##vv+...#"), TEXT("#######.#"), TEXT("#######.#"), TEXT("#########") };
		L.UpperFloors.Add(Upper);
		FEvsDungeonStair Stair;
		Stair.Col = 2;
		Stair.Row = 3;
		Stair.Dir = 1;
		L.Stairs.Add(Stair);
		return L;
	}

	FVector2D DflCellCm(const FEvsDungeonLayout& L, int32 X, int32 Y)
	{
		return EvsDungeon::CellCenterM(L, FIntPoint(X, Y)) * 100.0;
	}

	// 場面から離れた空に、平らな地面と 2 階建てを置いた世界。
	struct FDflRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsGroundSubsystem* Ground = nullptr;
		UEvsPartySubsystem* Party = nullptr;
		FEvsDungeonLayout L;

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
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			Units = World->GetSubsystem<UEvsUnitSubsystem>();
			Ground = World->GetSubsystem<UEvsGroundSubsystem>();
			Party = World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UEvsPartySubsystem>() : nullptr;
			if (!Test.TestNotNull(TEXT("進行役"), GameMode) || !Test.TestNotNull(TEXT("人物の表"), Units) || !Test.TestNotNull(TEXT("地面"), Ground) || !Test.TestNotNull(TEXT("名簿"), Party))
			{
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			TSharedRef<FEvsHeightGrid, ESPMode::ThreadSafe> Flat = MakeShared<FEvsHeightGrid, ESPMode::ThreadSafe>();
			Flat->Width = 2;
			Flat->Height = 2;
			Flat->HeightsM.Init(static_cast<float>(DflBaseZ * 0.01), 4);
			Ground->SetHeightGrid(Flat);
			L = DflLayout();
			EvsDungeon::PlaceEntranceAt(L, FVector2D(-1500.0, 1500.0));
			Units->SetDungeons({ L }, { DflBaseZ });
			Ground->SetFloorDungeons({ L }, { DflBaseZ });
			return true;
		}
		void Close(FAutomationTestBase& Test)
		{
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}
		FVector At(int32 X, int32 Y, int32 Floor) const
		{
			return FVector(DflCellCm(L, X, Y), DflBaseZ + Floor * 600.0);
		}
		AEvsDungeonActor* Build()
		{
			AEvsDungeonActor* Actor = World->SpawnActor<AEvsDungeonActor>(FVector::ZeroVector, FRotator::ZeroRotator);
			if (Actor)
			{
				Actor->Build(L, [](double, double) { return DflBaseZ; });
			}
			return Actor;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDflGroundTest, "Evs.Game.Floors.GroundZ", DflFlags)
bool FEvsDflGroundTest::RunTest(const FString& Parameters)
{
	FDflRig Rig;
	if (!Rig.Open(*this)) { return false; }
	auto Expect = [&](const TCHAR* What, const FVector2D& Cm, double Ref, double Height)
	{
		const double Z = Rig.Ground->GetGroundZ(Cm.X, Cm.Y, DflBaseZ + Ref);
		TestTrue(FString::Printf(TEXT("%s は %.0f（出た値 %.0f）"), What, Height, Z - DflBaseZ), FMath::IsNearlyEqual(Z - DflBaseZ, Height, 1.0));
	};
	const FVector2D Overlap = DflCellCm(Rig.L, 7, 4);
	Expect(TEXT("重なる床の 1 階"), Overlap, 0.0, 0.0);
	Expect(TEXT("重なる床の 2 階"), Overlap, 600.0, 600.0);
	Expect(TEXT("階段の下のマスの中心"), DflCellCm(Rig.L, 2, 3), 100.0, 150.0);
	Expect(TEXT("階段の上のマスの中心"), DflCellCm(Rig.L, 3, 3), 400.0, 450.0);
	Expect(TEXT("外"), DflCellCm(Rig.L, -3, 3), 600.0, 0.0);
	FEvsDungeonLayout One = Rig.L;
	One.UpperFloors.Reset();
	One.Stairs.Reset();
	Rig.Ground->SetFloorDungeons({ One }, { DflBaseZ });
	Expect(TEXT("1 階だけのダンジョンは、いつも地形の高さ"), Overlap, 600.0, 0.0);
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDflFloorAtTest, "Evs.Game.Floors.GetFloorAt", DflFlags)
bool FEvsDflFloorAtTest::RunTest(const FString& Parameters)
{
	FDflRig Rig;
	if (!Rig.Open(*this)) { return false; }
	auto FloorOf = [&](int32 X, int32 Y, double Ref)
	{
		int32 Dungeon = INDEX_NONE;
		int32 Floor = INDEX_NONE;
		const FVector2D Cm = DflCellCm(Rig.L, X, Y);
		return Rig.Ground->GetFloorAt(Cm.X, Cm.Y, DflBaseZ + Ref, Dungeon, Floor) && Dungeon == 0 ? Floor : INDEX_NONE;
	};
	TestEqual(TEXT("1 階"), FloorOf(7, 4, 0.0), 0);
	TestEqual(TEXT("2 階"), FloorOf(7, 4, 600.0), 1);
	TestEqual(TEXT("階段は下の階"), FloorOf(3, 3, 450.0), 0);
	TestEqual(TEXT("降り口は 2 階"), FloorOf(4, 3, 600.0), 1);
	TestEqual(TEXT("外は答えない"), FloorOf(-3, 3, 0.0), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("壁の中は答えない"), FloorOf(0, 0, 0.0), static_cast<int32>(INDEX_NONE));
	TestTrue(TEXT("真下の相手は、床ごしに届かない遠さ"), Rig.Units->FloorGapCm(Rig.At(7, 4, 0), Rig.At(7, 4, 1)) > 100000.0);
	TestEqual(TEXT("同じ階の相手は、足す距離が 0"), Rig.Units->FloorGapCm(Rig.At(7, 4, 1), Rig.At(7, 5, 1)), 0.0);
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDflUnitHeightTest, "Evs.Game.Floors.UnitHeight", DflFlags)
bool FEvsDflUnitHeightTest::RunTest(const FString& Parameters)
{
	using EvsTestTiming::FrameSec;
	FDflRig Rig;
	if (!Rig.Open(*this)) { return false; }
	FEvsUnitSpawnParams Params;
	Params.Team = EEvsTeam::Ally;
	Params.TypeIndex = 0;
	Params.MaxHp = 1000.f;
	Params.SpeedCm = 0.f;
	Params.Location = Rig.At(7, 4, 1);
	const int32 Upper = Rig.Units->SpawnUnit(Params);
	Params.Location = Rig.At(7, 5, 0);
	const int32 Lower = Rig.Units->SpawnUnit(Params);
	for (int32 Frame = 0; Frame < 30; ++Frame) { Rig.Wrapper.TickTestWorld(FrameSec); }
	FVector Where;
	TestTrue(TEXT("2 階の人は 2 階の高さのまま"), Rig.Units->GetUnitLocation(Upper, Where) && FMath::IsNearlyEqual(Where.Z, DflBaseZ + 600.0, 1.0));
	TestTrue(TEXT("1 階の人は 1 階の高さのまま"), Rig.Units->GetUnitLocation(Lower, Where) && FMath::IsNearlyEqual(Where.Z, DflBaseZ, 1.0));
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDflBuildTest, "Evs.Game.Floors.Build", DflFlags)
bool FEvsDflBuildTest::RunTest(const FString& Parameters)
{
	FDflRig Rig;
	if (!Rig.Open(*this)) { return false; }
	AEvsDungeonActor* Two = Rig.Build();
	if (TestNotNull(TEXT("組み立てられる"), Two))
	{
		TestEqual(TEXT("床の板は、2 階の吹き抜け以外のマスの数"), Two->GetSlabCount(), 9 * 7 - 2);
		TestEqual(TEXT("階段は 1 つ"), Two->GetRampCount(), 1);
		FEvsDungeonLayout One = Rig.L;
		One.UpperFloors.Reset();
		One.Stairs.Reset();
		One.Rows[3] = TEXT("E+#####.#");
		AEvsDungeonActor* Single = Rig.World->SpawnActor<AEvsDungeonActor>(FVector::ZeroVector, FRotator::ZeroRotator);
		Single->Build(One, [](double, double) { return DflBaseZ; });
		TestEqual(TEXT("1 階だけなら板は無い"), Single->GetSlabCount(), 0);
		TestEqual(TEXT("1 階だけなら階段は無い"), Single->GetRampCount(), 0);
		TestTrue(TEXT("1 階だけの壁はある"), Single->GetWallCount() > 0);
		Two->Build(Rig.L, [](double, double) { return DflBaseZ; });
		TestEqual(TEXT("組み立て直しても、板は増えない"), Two->GetSlabCount(), 9 * 7 - 2);
	}
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDflCeilingTest, "Evs.Game.Floors.Ceiling", DflFlags)
bool FEvsDflCeilingTest::RunTest(const FString& Parameters)
{
	FDflRig Rig;
	if (!Rig.Open(*this)) { return false; }
	Rig.Build();
	auto HitZ = [&](const FVector& From, double Up, ECollisionChannel Channel)
	{
		FHitResult Hit;
		return Rig.World->LineTraceSingleByChannel(Hit, From, From + FVector(0.0, 0.0, Up), Channel, FCollisionQueryParams(NAME_None, false)) ? Hit.ImpactPoint.Z - DflBaseZ : -99999.0;
	};
	const FVector Under = Rig.At(7, 4, 0) + FVector(0.0, 0.0, 100.0);
	TestTrue(TEXT("1 階の真上は、2 階の床の板（下の面 5.7m）"), FMath::IsNearlyEqual(HitZ(Under, 2000.0, ECC_Visibility), 570.0, 2.0));
	TestTrue(TEXT("カメラの当たりも板で止まる"), FMath::IsNearlyEqual(HitZ(Under, 2000.0, ECC_Camera), 570.0, 2.0));
	const FVector OnStair = Rig.At(3, 3, 0) + FVector(0.0, 0.0, 500.0);
	TestTrue(TEXT("階段の上は吹き抜け"), HitZ(OnStair, 2000.0, ECC_Visibility) < -1000.0);
	TestTrue(TEXT("階段の面は、まん中のマスの中心で 4.5m"), FMath::IsNearlyEqual(HitZ(OnStair, -400.0, ECC_Visibility), 450.0, 2.0));
	TestTrue(TEXT("2 階の床の面は 6m"), FMath::IsNearlyEqual(HitZ(Rig.At(7, 4, 1) + FVector(0.0, 0.0, 200.0), -400.0, ECC_Visibility), 600.0, 2.0));
	Rig.Close(*this);
	return true;
}

// 主人公が階段を歩いて上り、また下りる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDflWalkTest, "Evs.Game.Floors.Walk", DflFlags)
bool FEvsDflWalkTest::RunTest(const FString& Parameters)
{
	using EvsTestTiming::FrameSec;
	FDflRig Rig;
	if (!Rig.Open(*this)) { return false; }
	Rig.Build();
	AActor* Floor = Rig.World->SpawnActor<AActor>();
	UBoxComponent* Box = NewObject<UBoxComponent>(Floor);
	Floor->SetRootComponent(Box);
	Box->SetBoxExtent(FVector(10000.0, 10000.0, 100.0));
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	Box->SetWorldLocation(Rig.At(4, 3, 0) - FVector(0.0, 0.0, 100.0));
	Box->RegisterComponent();
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerCharacter* Hero = Rig.World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Rig.At(1, 3, 0) + FVector(0.0, 0.0, 110.0), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("主人公"), Hero))
	{
		Rig.Close(*this);
		return false;
	}
	Hero->GetCharacterMovement()->bRunPhysicsWithNoController = true;
	Hero->GetCharacterMovement()->SetMovementMode(MOVE_Walking);	// 操作役がいないと、歩きの状態が自動では始まらない
	auto WalkTo = [&](const FVector& To)
	{
		for (float Time = 0.f; Time < 30.f && FVector::Dist2D(Hero->GetFeetLocation(), To) > 60.0; Time += FrameSec)
		{
			Hero->AddMovementInput((To - Hero->GetFeetLocation()).GetSafeNormal2D(), 1.f, true);
			Rig.Wrapper.TickTestWorld(FrameSec);
		}
		for (int32 Frame = 0; Frame < 10; ++Frame) { Rig.Wrapper.TickTestWorld(FrameSec); }
		const FVector Feet = Hero->GetFeetLocation();
		return FString::Printf(TEXT("残り %.0f cm・高さ %.0f cm"), FVector::Dist2D(Feet, To), Feet.Z - DflBaseZ);
	};
	const FString Up = WalkTo(Rig.At(4, 3, 1));
	TestTrue(FString::Printf(TEXT("階段を上って、降り口に着く（%s）"), *Up), FVector::Dist2D(Hero->GetFeetLocation(), Rig.At(4, 3, 1)) < 150.0 && FMath::IsNearlyEqual(Hero->GetFeetLocation().Z, DflBaseZ + 600.0, 15.0));
	const FString Down = WalkTo(Rig.At(1, 3, 0));
	TestTrue(FString::Printf(TEXT("下りて、乗り口に戻る（%s）"), *Down), FVector::Dist2D(Hero->GetFeetLocation(), Rig.At(1, 3, 0)) < 150.0 && FMath::IsNearlyEqual(Hero->GetFeetLocation().Z, DflBaseZ, 15.0));
	Rig.Close(*this);
	return true;
}

// 仲間が、階段を通って主人公のいる階へ来る。真下にいても、床を抜けない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDflCompanionTest, "Evs.Game.Floors.CompanionFollow", DflFlags)
bool FEvsDflCompanionTest::RunTest(const FString& Parameters)
{
	using EvsTestTiming::FrameSec;
	FDflRig Rig;
	if (!Rig.Open(*this)) { return false; }
	TArray<int32> Companions;
	for (const FEvsPartyMember& Member : Rig.Party->GetRoster().Members)
	{
		if (const int32 UnitId = Member.Protagonist ? 0 : Rig.GameMode->FindCompanionUnitId(Member.PersonId))
		{
			Companions.Add(UnitId);
		}
	}
	if (!TestTrue(TEXT("仲間がいる"), Companions.Num() > 0))
	{
		Rig.Close(*this);
		return false;
	}
	auto Follow = [&](const TCHAR* What, const FVector& From, const FVector& Leader)
	{
		TMap<int32, double> LastZ;
		for (const int32 UnitId : Companions)
		{
			Rig.Units->SetUnitLocation(UnitId, From);
			LastZ.Add(UnitId, From.Z);
		}
		double MaxJump = 0.0;
		int32 WallFrames = 0;
		for (float Time = 0.f; Time < 90.f; Time += FrameSec)
		{
			Rig.Units->SetLeaderLocation(Leader);
			Rig.Wrapper.TickTestWorld(FrameSec);
			for (const int32 UnitId : Companions)
			{
				FVector Where;
				if (Rig.Units->GetUnitLocation(UnitId, Where))
				{
					MaxJump = FMath::Max(MaxJump, FMath::Abs(Where.Z - LastZ[UnitId]));
					LastZ[UnitId] = Where.Z;
					int32 Dungeon = 0;
					int32 Floor = 0;
					WallFrames += EvsDungeon::ContainsM(Rig.L, FVector2D(Where) * 0.01) && !Rig.Ground->GetFloorAt(Where.X, Where.Y, Where.Z, Dungeon, Floor) ? 1 : 0;
				}
			}
		}
		double Farthest = 0.0;
		double WorstZ = 0.0;
		for (const int32 UnitId : Companions)
		{
			FVector Where;
			if (Rig.Units->GetUnitLocation(UnitId, Where))
			{
				Farthest = FMath::Max(Farthest, FVector::Dist2D(Where, Leader));
				WorstZ = FMath::Max(WorstZ, FMath::Abs(Where.Z - Leader.Z));
			}
		}
		TestTrue(FString::Printf(TEXT("%s：同じ階へ来る（高さの差 %.0f cm）"), What, WorstZ), WorstZ < 5.0);
		TestTrue(FString::Printf(TEXT("%s：主人公のそば（16m 以内）まで来る（%.0f cm）"), What, Farthest), Farthest <= 1600.0);
		TestTrue(FString::Printf(TEXT("%s：高さは少しずつ変わる（1 コマで最大 %.0f cm）"), What, MaxJump), MaxJump < 60.0);
		TestEqual(FString::Printf(TEXT("%s：壁や吹き抜けに入らない"), What), WallFrames, 0);
	};
	Follow(TEXT("乗り口から 2 階へ"), Rig.At(1, 3, 0), Rig.At(4, 3, 1));
	Follow(TEXT("真下から 2 階の奥へ"), Rig.At(7, 5, 0), Rig.At(7, 5, 1));
	Follow(TEXT("2 階から真下へ"), Rig.At(7, 5, 1), Rig.At(7, 5, 0));
	Rig.Close(*this);
	return true;
}

// 敵は、真上の相手を床ごしに攻撃せず、階段を通って追う。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDflEnemyTest, "Evs.Game.Floors.EnemyChase", DflFlags)
bool FEvsDflEnemyTest::RunTest(const FString& Parameters)
{
	using EvsTestTiming::FrameSec;
	FDflRig Rig;
	if (!Rig.Open(*this)) { return false; }
	const UEvsMasterDataSubsystem* Master = Rig.World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	int32 GruntIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Master ? Master->Get().FindUnitType(TEXT("enemy_grunt"), &GruntIndex) : nullptr;
	if (!TestNotNull(TEXT("敵の種類 enemy_grunt"), Grunt))
	{
		Rig.Close(*this);
		return false;
	}
	Rig.Units->SetLeaderLocation(FVector(300000.0, 300000.0, DflBaseZ));	// 主人公は遠く
	FEvsUnitSpawnParams Bait;
	Bait.Team = EEvsTeam::Ally;
	Bait.TypeIndex = GruntIndex;
	Bait.Location = Rig.At(5, 1, 1);	// 回り道の間も、行動の決めの 40m から出ない所
	Bait.MaxHp = 1000000.f;
	Bait.Attack = 0.f;
	Bait.SpeedCm = 0.f;
	const int32 BaitId = Rig.Units->SpawnUnit(Bait);
	FEvsUnitSpawnParams Hunter = Bait;
	Hunter.Team = EEvsTeam::Enemy;
	Hunter.Location = Rig.At(5, 1, 0);
	Hunter.Attack = 1000.f;
	Hunter.SpeedCm = 500.f;
	Hunter.AggroCm = 5000.f;
	Hunter.BehaviorIndex = Rig.GameMode->FindBehaviorIndex(TEXT("enemy_default"));	// 40m までの相手へ向かう
	TestTrue(TEXT("敵の行動がある"), Hunter.BehaviorIndex != INDEX_NONE);
	const int32 HunterId = Rig.Units->SpawnUnit(Hunter);
	float Hp = 0.f;
	float MaxHp = 0.f;
	bool bHitThroughFloor = false;
	bool bReached = false;
	for (float Time = 0.f; Time < 60.f && !bReached; Time += FrameSec)
	{
		Rig.Wrapper.TickTestWorld(FrameSec);
		FVector Where;
		if (Rig.Units->GetUnitLocation(HunterId, Where) && Rig.Units->GetUnitHealth(BaitId, Hp, MaxHp))
		{
			bReached = FMath::IsNearlyEqual(Where.Z, DflBaseZ + 600.0, 5.0);
			bHitThroughFloor |= !bReached && Where.Z < DflBaseZ + 300.0 && Hp < MaxHp;
		}
	}
	TestFalse(TEXT("1 階にいる間は、2 階の相手に攻撃が当たらない"), bHitThroughFloor);
	TestTrue(TEXT("敵は階段を通って 2 階へ来る"), bReached);
	Rig.Close(*this);
	return true;
}

// 仲間は、真下の階の敵に気を取られず、同じ階の敵と戦う。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDflAllyTest, "Evs.Game.Floors.AllyKeepsFloor", DflFlags)
bool FEvsDflAllyTest::RunTest(const FString& Parameters)
{
	using EvsTestTiming::FrameSec;
	FDflRig Rig;
	if (!Rig.Open(*this)) { return false; }
	const UEvsMasterDataSubsystem* Master = Rig.World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	int32 GruntIndex = INDEX_NONE;
	if (!TestTrue(TEXT("敵の種類 enemy_grunt"), Master && Master->Get().FindUnitType(TEXT("enemy_grunt"), &GruntIndex)))
	{
		Rig.Close(*this);
		return false;
	}
	Rig.Units->SetLeaderLocation(FVector(300000.0, 300000.0, DflBaseZ));	// 主人公は遠く
	FEvsUnitSpawnParams Foe;
	Foe.Team = EEvsTeam::Enemy;
	Foe.TypeIndex = GruntIndex;
	Foe.BehaviorIndex = INDEX_NONE;
	Foe.MaxHp = 1000000.f;
	Foe.Attack = 0.f;
	Foe.SpeedCm = 0.f;
	Foe.Location = Rig.At(7, 4, 0);
	const int32 BelowId = Rig.Units->SpawnUnit(Foe);
	FEvsUnitSpawnParams Fighter = Foe;
	Fighter.Team = EEvsTeam::Ally;
	Fighter.Location = Rig.At(7, 4, 1);
	Fighter.Attack = 1000.f;
	Fighter.SpeedCm = 500.f;
	Fighter.AggroCm = 5000.f;
	Fighter.BehaviorIndex = Rig.GameMode->FindBehaviorIndex(TEXT("enemy_default"));
	const int32 FighterId = Rig.Units->SpawnUnit(Fighter);
	FVector Where;
	auto Run = [&](float Seconds) { for (float Time = 0.f; Time < Seconds; Time += FrameSec) { Rig.Wrapper.TickTestWorld(FrameSec); } };
	Run(5.f);
	TestTrue(TEXT("真下の階にしか敵がいなければ、その場を動かない"), Rig.Units->GetUnitLocation(FighterId, Where) && Where.Equals(Rig.At(7, 4, 1), 50.0));
	Foe.Location = Rig.At(7, 5, 1);
	const int32 SameId = Rig.Units->SpawnUnit(Foe);
	Run(10.f);
	float Hp = 0.f;
	float MaxHp = 0.f;
	TestTrue(TEXT("少し遠くても、同じ階の敵を攻撃する"), Rig.Units->GetUnitHealth(SameId, Hp, MaxHp) && Hp < MaxHp);
	TestTrue(TEXT("真下の敵には当たらない"), Rig.Units->GetUnitHealth(BelowId, Hp, MaxHp) && Hp == MaxHp);
	Rig.Close(*this);
	return true;
}

namespace
{
	// 世界情報に 2 階建てを置いて始めた世界。
	struct FDflWorldRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		AEvsGameMode* GameMode = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsProgressSubsystem* Progress = nullptr;
		FEvsDungeonLayout L;
		double BaseZ = 0.0;
		static FVector2D ExitTo() { return FVector2D(-900.0, 900.0); }

		bool Open(FAutomationTestBase& Test, const FEvsDungeonLayout& Layout, bool bEnterFromExit = false)
		{
			if (!Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)))
			{
				Wrapper.ForwardErrorMessages(&Test);
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			World = Wrapper.GetTestWorld();
			UEvsMasterDataSubsystem* Master = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
			AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>();
			if (!Test.TestNotNull(TEXT("世界情報"), Info) || !Test.TestNotNull(TEXT("マスターデータ"), Master))
			{
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			Info->WorldId = Master->Get().Scenario.WorldId;
			FEvsTownAnchor Anchor;
			Anchor.TownId = TEXT("DFL-TOWN");
			Anchor.Name = TEXT("試験の町");
			Anchor.RadiusM = 40.0;
			Info->Towns.Add(Anchor);
			Info->StartTownId = Anchor.TownId;
			FEvsWorldDungeon Dungeon;
			Dungeon.Id = TEXT("DGN-000001");
			Dungeon.Key = TEXT("dfl");
			Dungeon.Name = TEXT("試験の塔");
			Dungeon.Kind = TEXT("tower");
			Dungeon.Layout = Layout;
			Dungeon.bHasExitTo = true;
			Dungeon.ExitToX = ExitTo().X;
			Dungeon.ExitToY = ExitTo().Y;
			Dungeon.bEnterFromExit = bEnterFromExit;
			EvsDungeon::PlaceEntranceAt(Dungeon.Layout, FVector2D(-300.0, 300.0));
			L = Dungeon.Layout;
			Info->Dungeons.Add(Dungeon);
			if (!Test.TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
			{
				Wrapper.ForwardErrorMessages(&Test);
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			GameMode = World->GetAuthGameMode<AEvsGameMode>();
			Units = World->GetSubsystem<UEvsUnitSubsystem>();
			Progress = World->GetGameInstance()->GetSubsystem<UEvsProgressSubsystem>();
			int32 Index = INDEX_NONE;
			if (GameMode && Units && Progress)
			{
				Index = Units->GetDungeons().IndexOfByPredicate([](const FEvsDungeonLayout& Each) { return EvsDungeon::FloorCount(Each) == 2; });
			}
			if (!Test.TestTrue(TEXT("2 階建ての並びが人物の表に渡っている"), Index != INDEX_NONE))
			{
				Close(Test);
				return false;
			}
			BaseZ = Units->GetDungeonBaseZCm()[Index];
			return true;
		}
		void Close(FAutomationTestBase& Test)
		{
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}
		FVector At(int32 X, int32 Y, int32 Floor) const { return FVector(DflCellCm(L, X, Y), BaseZ + Floor * 600.0); }
	};
}

// 2 階の X・Y でも「中」のまま。入口の記憶は、外へ出たときだけ消える。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDflEntranceTest, "Evs.Game.Floors.Entrance", DflFlags)
bool FEvsDflEntranceTest::RunTest(const FString& Parameters)
{
	FDflWorldRig Rig;
	if (!Rig.Open(*this, DflLayout())) { return false; }
	auto Remembers = [&]()
	{
		TArray<FName> Flags;
		FVector2D Cm;
		Rig.Progress->GetFlags(Flags);
		return EvsTravel::EntranceOf(Flags, Cm);
	};
	auto Stand = [&](const FVector& At) { Rig.Units->SetLeaderLocation(At); Rig.GameMode->UpdateQuestGoals(); };
	Rig.Progress->SetFlags({});
	Stand(Rig.At(-3, 3, 0));
	TestFalse(TEXT("外では覚えていない"), Remembers());
	Stand(Rig.At(1, 3, 0));
	TestTrue(TEXT("入ると覚える"), Remembers());
	Stand(Rig.At(7, 4, 1));
	TestTrue(TEXT("2 階でも覚えたまま"), Remembers());
	Stand(Rig.At(-3, 3, 0));
	TestFalse(TEXT("外へ出ると忘れる"), Remembers());
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDflExitTest, "Evs.Game.Floors.ExitFloor", DflFlags)
bool FEvsDflExitTest::RunTest(const FString& Parameters)
{
	auto Try = [this](const TCHAR* What, const FEvsDungeonLayout& Layout, const FIntPoint& Cell, int32 ExitFloor)
	{
		FDflWorldRig Rig;
		if (!Rig.Open(*this, Layout)) { return; }
		Rig.Units->SetLeaderLocation(Rig.At(Cell.X, Cell.Y, 1 - ExitFloor));
		TestFalse(FString::Printf(TEXT("%s：別の階の同じ所では出ない"), What), Rig.GameMode->UpdateDungeonExitTo());
		Rig.Units->SetLeaderLocation(Rig.At(Cell.X, Cell.Y, ExitFloor));
		TestTrue(FString::Printf(TEXT("%s：出口に立つと出る"), What), Rig.GameMode->UpdateDungeonExitTo());
		TestTrue(FString::Printf(TEXT("%s：決めた点へ出る"), What), FVector2D(Rig.Units->GetLeaderLocation()).Equals(FDflWorldRig::ExitTo() * 100.0, 1.0));
		Rig.Close(*this);
	};
	Try(TEXT("1 階の出口"), DflLayout(), FIntPoint(4, 1), 0);
	FEvsDungeonLayout Upper = DflLayout();
	Upper.Rows[1][4] = EvsDungeon::Room;
	Upper.UpperFloors[0].Rows[5][7] = EvsDungeon::Exit;
	Try(TEXT("2 階の出口"), Upper, FIntPoint(7, 5), 1);
	return true;
}

// 出口の先の口から入る（DEC-413(2)）：出口のある階の、出口の隣のマスに、その階の高さで着く。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDflBackEntranceTest, "Evs.Game.Floors.BackEntrance", DflFlags)
bool FEvsDflBackEntranceTest::RunTest(const FString& Parameters)
{
	auto Try = [this](const TCHAR* What, const FEvsDungeonLayout& Layout, const FIntPoint& Cell, int32 Floor)
	{
		FDflWorldRig Rig;
		if (!Rig.Open(*this, Layout, true)) { return; }
		const FVector MouthCm(FDflWorldRig::ExitTo() * 100.0, 5000.0);
		Rig.Units->SetLeaderLocation(MouthCm + FVector(1000.0, 0.0, 0.0));
		TestFalse(FString::Printf(TEXT("%s：口の外では入らない"), What), Rig.GameMode->UpdateDungeonBackEntrance());
		Rig.Units->SetLeaderLocation(MouthCm);
		TestTrue(FString::Printf(TEXT("%s：口へ歩いて入ると入る"), What), Rig.GameMode->UpdateDungeonBackEntrance());
		const FVector Where = Rig.Units->GetLeaderLocation();
		TestTrue(FString::Printf(TEXT("%s：出口の隣のマスに、その階の高さで着く（%s）"), What, *Where.ToCompactString()), Where.Equals(Rig.At(Cell.X, Cell.Y, Floor), 1.0));
		TestFalse(FString::Printf(TEXT("%s：着いた直後に出口を踏まない"), What), Rig.GameMode->UpdateDungeonExitTo());
		Rig.Close(*this);
	};
	Try(TEXT("1 階の出口"), DflLayout(), FIntPoint(5, 1), 0);
	FEvsDungeonLayout Upper = DflLayout();
	Upper.Rows[1][4] = EvsDungeon::Room;
	Upper.UpperFloors[0].Rows[5][7] = EvsDungeon::Exit;
	Try(TEXT("2 階の出口"), Upper, FIntPoint(7, 4), 1);
	return true;
}

// 記録：2 階で残して読み込むと、主人公も仲間も 2 階に戻る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDflSaveTest, "Evs.Game.Floors.SaveRoundTrip", DflFlags)
bool FEvsDflSaveTest::RunTest(const FString& Parameters)
{
	// 利用者の記録に触れない：自動試験の枠の名前であることを確かめてから使う。
	const FString Slot = UEvsSaveSubsystem::SlotName(0);
	if (!TestTrue(TEXT("自動試験の枠"), Slot.StartsWith(TEXT("autotest_")))) { return false; }
	FDflWorldRig Rig;
	if (!Rig.Open(*this, DflLayout())) { return false; }
	const FVector Upstairs = Rig.At(7, 4, 1);
	FString Message;
	// 仲間は主人公の体のそばに出し直すので、体のある主人公で確かめる。
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerCharacter* Hero = Rig.World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Upstairs + FVector(0.0, 0.0, 90.0), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("主人公"), Hero))
	{
		Rig.Close(*this);
		return false;
	}
	Rig.Units->SetLeaderLocation(Upstairs);
	TestTrue(TEXT("記録できる"), Rig.GameMode->SaveToSlotIndex(0, Message));
	Hero->SetActorLocation(FVector(77700.0, 77700.0, 0.0));
	Rig.Units->SetLeaderLocation(FVector(77700.0, 77700.0, 0.0));
	TestTrue(TEXT("読み込める"), Rig.GameMode->LoadFromSlotIndex(0, Message));
	const FVector Back = Hero->GetFeetLocation();
	TestTrue(FString::Printf(TEXT("主人公は 2 階の同じ所に戻る（%s）"), *Back.ToCompactString()), Back.Equals(Upstairs, 25.0));	// 足元を少し浮かせて置く
	int32 Seen = 0;
	const UEvsPartySubsystem* Party = Rig.World->GetGameInstance()->GetSubsystem<UEvsPartySubsystem>();
	for (const FEvsPartyMember& Member : Party->GetRoster().Members)
	{
		const int32 UnitId = Member.Protagonist ? 0 : Rig.GameMode->FindCompanionUnitId(Member.PersonId);
		FVector Where;
		if (UnitId != 0 && Rig.Units->GetUnitLocation(UnitId, Where))
		{
			++Seen;
			TestTrue(FString::Printf(TEXT("%s は 2 階に出る（高さの差 %.0f）"), *Member.Name, Where.Z - Upstairs.Z), FMath::IsNearlyEqual(Where.Z, Upstairs.Z, 25.0));
		}
	}
	TestTrue(TEXT("仲間がいる"), Seen > 0);
	IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(Slot), false, true, true);
	Rig.Close(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsDflTravelTest, "Evs.Game.Floors.Travel", DflFlags)
bool FEvsDflTravelTest::RunTest(const FString& Parameters)
{
	FDflWorldRig Rig;
	if (!Rig.Open(*this, DflLayout())) { return false; }
	for (int32 Floor = 0; Floor < 2; ++Floor)
	{
		Rig.Units->SetLeaderLocation(Rig.At(7, 4, Floor));
		TestTrue(FString::Printf(TEXT("%d 階は「ダンジョンの中」（笛・輪・フライは、いまのダンジョンと同じ扱い）"), Floor + 1), Rig.GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Dungeon);
	}
	Rig.Close(*this);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
