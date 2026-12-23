// エレメンタルの荷電粒子砲（DEC-421）の試験。溜め → 正面へまっすぐ貫く光線 → 戻り。
// 注意：同じ名前の入れ物が他の試験のファイルとぶつからないよう（まとめ読み込みのため）、このファイルの補助には Pb の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "HAL/IConsoleManager.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "NiagaraComponent.h"
#include "EvsBehavior.h"
#include "EvsCombatMath.h"
#include "EvsUnitSubsystem.h"
#include "EvsUnitVisualizer.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsParticleBeamFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	constexpr float PbFullHp = 100000.f;

	// 場面を組み立てない素のゲーム用ワールド（人物の処理だけが動く）。
	struct FPbWorld
	{
		FTestWorldWrapper Wrapper;
		IConsoleVariable* AutoBuild = nullptr;
		int32 SavedAutoBuild = 1;

		bool Start()
		{
			AutoBuild = IConsoleManager::Get().FindConsoleVariable(TEXT("evs.Scenario.AutoBuild"));
			if (AutoBuild)
			{
				SavedAutoBuild = AutoBuild->GetInt();
				AutoBuild->Set(0);
			}
			return Wrapper.CreateTestWorld(EWorldType::Game) && Wrapper.BeginPlayInTestWorld();
		}

		~FPbWorld()
		{
			if (Wrapper.GetTestWorld())
			{
				Wrapper.EndPlayInTestWorld();
				Wrapper.DestroyTestWorld(true);
			}
			if (AutoBuild)
			{
				AutoBuild->Set(SavedAutoBuild);
			}
		}

		UEvsUnitSubsystem* Units() const
		{
			UWorld* World = Wrapper.GetTestWorld();
			return World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
		}

		void Tick(int32 Frames)
		{
			for (int32 Frame = 0; Frame < Frames; ++Frame)
			{
				Wrapper.TickTestWorld(1.f / 60.f);
			}
		}
	};

	FEvsBehaviorProgram PbAttackProgram()
	{
		FEvsBehaviorBlock Block;
		Block.Id = 1;
		Block.Kind = EEvsBlockKind::Action;
		Block.Action = EEvsAction::AttackNearest;
		FEvsBehaviorProgram Program;
		Program.Name = TEXT("pb_attack_nearest");
		Program.Root = { 1 };
		Program.Blocks = { Block };
		return Program;
	}

	FEvsUnitSpawnParams PbUnit(EEvsTeam Team, const FVector& Location, int32 Behavior, bool bBeam = false, float Agility = 0.f)
	{
		FEvsUnitSpawnParams P;
		P.Team = Team;
		P.Location = Location;
		P.MaxHp = PbFullHp;
		P.Attack = 60.f;
		P.RangeCm = 140.f;
		P.IntervalSec = 1.3f;
		P.SpeedCm = 0.f;
		P.RadiusCm = 38.f;
		P.AggroCm = 5000.f;
		P.Agility = Agility;
		P.bParticleBeam = bBeam;
		P.BehaviorIndex = Behavior;
		return P;
	}

	float PbLost(UEvsUnitSubsystem& Units, int32 UnitId)
	{
		float Hp = 0.f;
		float MaxHp = 0.f;
		return Units.GetUnitHealth(UnitId, Hp, MaxHp) ? PbFullHp - Hp : PbFullHp;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassParticleBeamTest, "Evs.Mass.Sim.ParticleBeam", EvsParticleBeamFlags)
bool FEvsMassParticleBeamTest::RunTest(const FString& Parameters)
{
	namespace Beam = EvsCombat::ParticleBeam;
	const FVector2D Zero(0.0, 0.0);
	const FVector2D Ahead(1.0, 0.0);
	TestTrue(TEXT("届く距離ちょうどの正面は、光線の中"), Beam::IsInside(Zero, Ahead, FVector2D(Beam::RangeCm, 0.0)));
	TestFalse(TEXT("届く距離を越えると、光線の外"), Beam::IsInside(Zero, Ahead, FVector2D(Beam::RangeCm + 1.0, 0.0)));
	TestTrue(TEXT("幅ちょうどは、光線の中"), Beam::IsInside(Zero, Ahead, FVector2D(500.0, -Beam::HalfWidthCm)));
	TestFalse(TEXT("幅を越えると、光線の外"), Beam::IsInside(Zero, Ahead, FVector2D(500.0, Beam::HalfWidthCm + 1.0)));
	TestFalse(TEXT("後ろは、光線の外"), Beam::IsInside(Zero, Ahead, FVector2D(-10.0, 0.0)));

	FPbWorld TestWorld;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), TestWorld.Start()))
	{
		TestWorld.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = TestWorld.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	TArray<FString> Errors;
	const int32 Attack = Units->RegisterBehaviorProgram(PbAttackProgram(), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), Attack != INDEX_NONE))
	{
		return false;
	}
	auto Reset = [&]()
	{
		Units->DespawnAllUnits();
		Units->BeamStartCount = 0;
		Units->BeamHitCount = 0;
	};
	auto WaitStart = [&](int32 UnitId)
	{
		for (int32 Frame = 0; Frame < 120 && !Units->IsUnitBeaming(UnitId); ++Frame)
		{
			TestWorld.Tick(1);
		}
		return Units->IsUnitBeaming(UnitId);
	};
	const int32 ChargeFrames = FMath::FloorToInt(Beam::ChargeSec * 60.f);
	const int32 FireFrames = FMath::CeilToInt(Beam::FireSec * 60.f);

	// (1) まっすぐ貫く：線の上の 2 人（速さが高くても）に当たり、横の相手・自分の仲間には当たらない。溜めの間は被害が無い。
	{
		Reset();
		const int32 Shooter = Units->SpawnUnit(PbUnit(EEvsTeam::Enemy, FVector::ZeroVector, Attack, true));
		const int32 Near = Units->SpawnUnit(PbUnit(EEvsTeam::Ally, FVector(400.0, 0.0, 0.0), Attack));
		const int32 Far = Units->SpawnUnit(PbUnit(EEvsTeam::Ally, FVector(1500.0, 0.0, 0.0), Attack, false, 1000.f));
		const int32 Side = Units->SpawnUnit(PbUnit(EEvsTeam::Ally, FVector(700.0, 250.0, 0.0), Attack));
		const int32 Friend = Units->SpawnUnit(PbUnit(EEvsTeam::Enemy, FVector(900.0, 0.0, 0.0), Attack));
		if (!TestTrue(TEXT("届く距離に相手がいると、溜め始める"), WaitStart(Shooter)))
		{
			return false;
		}
		TArray<FEvsStatusMark> Marks;
		Units->CollectStatusMarks(Marks);
		TestTrue(TEXT("溜めの間、頭上に印が出る"), Marks.ContainsByPredicate([](const FEvsStatusMark& M) { return M.Kind == EEvsStatusKind::Charging; }));
		TestWorld.Tick(ChargeFrames - 6);
		TestEqual(TEXT("溜めの間は、被害が無い"), PbLost(*Units, Near) + PbLost(*Units, Far) + PbLost(*Units, Side), 0.f);
		TestWorld.Tick(12 + FireFrames);
		TestTrue(TEXT("線の上の近い相手に当たる"), PbLost(*Units, Near) > 0.f);
		TestTrue(TEXT("その後ろの相手も貫く（速さでは避けられない）"), PbLost(*Units, Far) > 0.f);
		TestEqual(TEXT("横に離れた相手には当たらない"), PbLost(*Units, Side), 0.f);
		TestEqual(TEXT("撃つ側の仲間には当たらない"), PbLost(*Units, Friend), 0.f);
		TestEqual(TEXT("当たった回数は、2 人 × 1 回の照射の回数"), Units->BeamHitCount, 2 * Beam::Pulses);
		TestWorld.Tick(FMath::CeilToInt(Beam::RecoverSec * 60.f) + 6);
		TestFalse(TEXT("戻りが終わると、動けるようになる"), Units->IsUnitBeaming(Shooter));
		TestWorld.Tick(FMath::FloorToInt(Beam::CooldownSec * 60.f) - 60);
		TestEqual(TEXT("待ち時間の間は、次を溜め始めない"), Units->BeamStartCount, 1);
		TestWorld.Tick(120);
		TestEqual(TEXT("待ち時間が明けると、また溜め始める"), Units->BeamStartCount, 2);
	}

	// (2) 溜めの間に線の上から離れれば、当たらない（向きは溜めの始めに決まる）。
	{
		Reset();
		const int32 Shooter = Units->SpawnUnit(PbUnit(EEvsTeam::Enemy, FVector::ZeroVector, Attack, true));
		const int32 Runner = Units->SpawnUnit(PbUnit(EEvsTeam::Ally, FVector(600.0, 0.0, 0.0), Attack));
		TestTrue(TEXT("溜め始めた"), WaitStart(Shooter));
		Units->SetUnitLocation(Runner, FVector(600.0, 300.0, 0.0));
		TestWorld.Tick(ChargeFrames + FireFrames + 12);
		TestEqual(TEXT("横へ離れた相手には当たらない"), PbLost(*Units, Runner), 0.f);
	}

	// (3) 溜めの途中で止められたら（ストップ）、撃たない。
	{
		Reset();
		const int32 Shooter = Units->SpawnUnit(PbUnit(EEvsTeam::Enemy, FVector::ZeroVector, Attack, true));
		const int32 Victim = Units->SpawnUnit(PbUnit(EEvsTeam::Ally, FVector(600.0, 0.0, 0.0), Attack));
		TestTrue(TEXT("溜め始めた"), WaitStart(Shooter));
		TestWorld.Tick(30);
		Units->AddUnitStatus(Shooter, EEvsStatusKind::Stop, 3.f, 0.f);
		TestWorld.Tick(ChargeFrames);
		TestFalse(TEXT("止められると、溜めが消える"), Units->IsUnitBeaming(Shooter));
		TestEqual(TEXT("止められた砲は、当たらない"), PbLost(*Units, Victim), 0.f);
	}

	// (4) 届かない相手には溜めない。荷電粒子砲を持たない敵は撃たない。
	{
		Reset();
		Units->SpawnUnit(PbUnit(EEvsTeam::Enemy, FVector::ZeroVector, Attack, true));
		Units->SpawnUnit(PbUnit(EEvsTeam::Ally, FVector(Beam::RangeCm + 200.0, 0.0, 0.0), Attack));
		TestWorld.Tick(120);
		TestEqual(TEXT("届く距離より遠い相手には、溜めない"), Units->BeamStartCount, 0);
		Reset();
		Units->SpawnUnit(PbUnit(EEvsTeam::Enemy, FVector::ZeroVector, Attack, false));
		Units->SpawnUnit(PbUnit(EEvsTeam::Ally, FVector(600.0, 0.0, 0.0), Attack));
		TestWorld.Tick(180);
		TestEqual(TEXT("持たない敵は、溜めない"), Units->BeamStartCount, 0);
	}

	// (5) 見た目：溜めの始まりから砲の動きになり、当たっても崩れず、終わると待機へ戻る。
	if (UEvsUnitSubsystem::ShouldShowVisuals())
	{
		Reset();
		FEvsTypeVisual Look;
		Look.Model = TEXT("/Game/Characters/Creatures/Elemental/Meshes/SK_Elemental");
		Look.ModelHeightM = 1.79f;
		Units->SetTypeVisual(9190, Look);
		FEvsUnitSpawnParams Params = PbUnit(EEvsTeam::Enemy, FVector::ZeroVector, Attack, true);
		Params.TypeIndex = 9190;
		const int32 Shooter = Units->SpawnUnit(Params);
		Units->SpawnUnit(PbUnit(EEvsTeam::Ally, FVector(600.0, 0.0, 0.0), Attack));
		TestTrue(TEXT("溜め始めた"), WaitStart(Shooter));
		TestWorld.Tick(2);
		const AEvsUnitVisualizer* Visualizer = nullptr;
		for (TActorIterator<AEvsUnitVisualizer> It(TestWorld.Wrapper.GetTestWorld()); It; ++It)
		{
			Visualizer = *It;
		}
		const FEvsCreatureBody* Body = Visualizer ? Visualizer->FindCreature(Shooter) : nullptr;
		if (TestTrue(TEXT("エレメンタルは、光の付いた骨付きモデルで描く"), Body && Body->Component && Body->Effect && Body->Playing))
		{
			TestEqual(TEXT("溜めの始まりから、砲の動きになる"), Body->Playing->GetName(), FString(TEXT("AS_Elemental_Beam")));
			TestTrue(TEXT("砲の動きの長さは、溜め・照射・戻りの合計と同じ"), FMath::IsNearlyEqual(Body->Playing->GetPlayLength(), Beam::TotalSec, 0.02f));
			FEvsDamageRequest Hit;
			if (Units->GetUnitEntityHandle(Shooter, Hit.Target))
			{
				Hit.Input.Attack = 10.f;
				Units->DamageRequests.Add(Hit);
			}
			TestWorld.Tick(10);
			Body = Visualizer->FindCreature(Shooter);
			TestEqual(TEXT("溜めの間に当たっても、砲の動きを続ける"), Body && Body->Playing ? Body->Playing->GetName() : FString(), FString(TEXT("AS_Elemental_Beam")));
			TestWorld.Tick(FMath::CeilToInt(Beam::TotalSec * 60.f));
			Body = Visualizer->FindCreature(Shooter);
			TestEqual(TEXT("終わると、待機へ戻る"), Body && Body->Playing ? Body->Playing->GetName() : FString(), FString(TEXT("AS_Elemental_Idle")));
		}
	}
	else
	{
		AddInfo(TEXT("この起動では見た目を作らない。砲の動きは確かめない"));
	}
	Units->DespawnAllUnits();
	return true;
}

#endif
