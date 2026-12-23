// デスゲイズの分裂した目の弾（利用者の決定 2026-12-05。説明書の「体を分裂させて武器にする」）の試験。
// 遠距離（届く距離 5m 以上）は矢と同じ仕組みで弾を飛ばす。即死の目（Evs.Mass.Sim.DeathGaze）はこれまでどおり。
// 前ぶれ（目が光ってから 2 秒）の間は弾を撃たない、という選び方もここで確かめる。
// 注意：同じ名前の入れ物が他の試験のファイルとぶつからないよう（まとめ読み込みのため）、このファイルの補助には De の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "EvsBehavior.h"
#include "EvsCombatMath.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsDeathEyeFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 場面を組み立てない素のゲーム用ワールド（人物の処理だけが動く）。
	struct FDeWorld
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

		~FDeWorld()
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

	FEvsBehaviorProgram DeAttackProgram()
	{
		FEvsBehaviorBlock Block;
		Block.Id = 1;
		Block.Kind = EEvsBlockKind::Action;
		Block.Action = EEvsAction::AttackNearest;
		FEvsBehaviorProgram Program;
		Program.Name = TEXT("de_attack_nearest");
		Program.Root = { 1 };
		Program.Blocks = { Block };
		return Program;
	}

	// 動かないデスゲイズ。EvsGameplay::MakeSpawnParams が mon_073 に作る指定（遠くは目の弾・近くは体当たり）と同じ形にしてある。
	FEvsUnitSpawnParams DeEye(const FVector& Location, int32 Behavior)
	{
		FEvsUnitSpawnParams Eye;
		Eye.Team = EEvsTeam::Enemy;
		Eye.Location = Location;
		Eye.MaxHp = 100000.f;
		Eye.Attack = 40.f;			// 目の弾の攻撃力
		Eye.MeleeAttack = 80.f;		// 体当たりの攻撃力（目の弾はその半分）
		Eye.MeleeRangeCm = 150.f;
		Eye.RangeCm = 900.f;		// 目の弾が届く距離（9m）
		Eye.IntervalSec = 1.3f;
		Eye.SpeedCm = 0.f;
		Eye.RadiusCm = 40.f;
		Eye.AggroCm = 3000.f;
		Eye.Agility = 240.f;		// 速さ 240 の相手にも、弾が速さで外れない（外れる確率 = (相手の速さ − 撃つ人の速さ) ÷ 割る数）ようにそろえる
		Eye.bDeathGaze = true;
		Eye.BehaviorIndex = Behavior;
		return Eye;
	}

	FEvsUnitSpawnParams DeVictim(const FVector& Location, float Agility, int32 Behavior)
	{
		FEvsUnitSpawnParams V;
		V.Team = EEvsTeam::Ally;
		V.Location = Location;
		V.MaxHp = 100000.f;
		V.Attack = 1.f;
		V.RangeCm = 150.f;
		V.IntervalSec = 1.f;
		V.SpeedCm = 0.f;
		V.RadiusCm = 40.f;
		V.Agility = Agility;
		V.BehaviorIndex = Behavior;
		return V;
	}

	float DeHp(UEvsUnitSubsystem& Units, int32 UnitId)
	{
		float Hp = 0.f;
		float MaxHp = 0.f;
		return Units.GetUnitHealth(UnitId, Hp, MaxHp) ? Hp : 0.f;
	}

	bool DeEyeShotInFlight(const UEvsUnitSubsystem& Units)
	{
		return Units.Projectiles.ContainsByPredicate([](const FEvsProjectile& Shot) { return Shot.bEyeShot && !Shot.bArea; });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMassDeathEyeShotTest, "Evs.Mass.Sim.DeathEyeShot", EvsDeathEyeFlags)
bool FEvsMassDeathEyeShotTest::RunTest(const FString& Parameters)
{
	FDeWorld TestWorld;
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
	const int32 AttackIdx = Units->RegisterBehaviorProgram(DeAttackProgram(), Errors);
	if (!TestTrue(TEXT("行動プログラムを登録できる"), AttackIdx != INDEX_NONE))
	{
		return false;
	}
	auto Reset = [&](float Roll)
	{
		Units->DespawnAllUnits();
		Units->GazeRollOverride = Roll;
		Units->GazeStartCount = 0;
		Units->GazeKillCount = 0;
		Units->GazeResistCount = 0;
	};

	// (1) 届かない相手（9m より遠い・10m より遠い）には、弾も目の光も出さない。
	{
		Reset(-1.f);
		Units->SpawnUnit(DeEye(FVector::ZeroVector, AttackIdx));
		const int32 FarId = Units->SpawnUnit(DeVictim(FVector(1200.0, 0.0, 0.0), 0.f, AttackIdx));
		bool bAnyShot = false;
		for (int32 Frame = 0; Frame < 60 * 4; ++Frame)
		{
			TestWorld.Tick(1);
			bAnyShot |= DeEyeShotInFlight(*Units);
		}
		TestFalse(TEXT("12m 離れた相手には、目の弾を飛ばさない"), bAnyShot);
		TestEqual(TEXT("12m 離れた相手の体力は減らない"), DeHp(*Units, FarId), 100000.f);
		TestEqual(TEXT("12m 離れた相手には、目も光らない"), Units->GazeStartCount, 0);
	}

	// (2) 離れた相手（6m）：前ぶれの間は弾を撃たない。前ぶれのあと（速さで防がれた相手には）弾が飛んで当たり、被害が出る。
	{
		Reset(0.5f);	// 速さ 240（防ぐ確率 0.6）の相手は、乱数 0.5 で防ぐ
		const int32 EyeId = Units->SpawnUnit(DeEye(FVector::ZeroVector, AttackIdx));
		const int32 VictimId = Units->SpawnUnit(DeVictim(FVector(600.0, 0.0, 0.0), 240.f, AttackIdx));
		int32 Frame = 0;
		while (!Units->IsUnitGazeCharging(EyeId) && Frame++ < 120)
		{
			TestWorld.Tick(1);
		}
		TestTrue(TEXT("6m の相手に、目が光った"), Units->IsUnitGazeCharging(EyeId));
		bool bShotDuringWarn = false;
		for (int32 Warn = 0; Warn < 60 * 3 && Units->IsUnitGazeCharging(EyeId); ++Warn)	// 前ぶれは 2 秒（WarnSec）。3 秒まで待つ
		{
			TestWorld.Tick(1);
			// 光り終えたコマでは、即死の判定のすぐあとに弾を撃ってよい（前ぶれのあと）。まだ光っている間だけ数える。
			bShotDuringWarn |= Units->IsUnitGazeCharging(EyeId) && DeEyeShotInFlight(*Units);
		}
		TestFalse(TEXT("3 秒のうちに前ぶれが終わった"), Units->IsUnitGazeCharging(EyeId));
		TestFalse(TEXT("前ぶれの間は、目の弾を飛ばさない"), bShotDuringWarn);
		TestEqual(TEXT("前ぶれの間は、体力が減らない"), DeHp(*Units, VictimId), 100000.f);

		// 前ぶれが終わった（即死を試した）。そのあとの 1 秒ほどで弾が飛ぶ。
		TestEqual(TEXT("速さで防いだ数が 1"), Units->GazeResistCount, 1);
		bool bShotSeen = false;
		for (int32 Later = 0; Later < 90; ++Later)
		{
			TestWorld.Tick(1);
			bShotSeen |= DeEyeShotInFlight(*Units);
		}
		TestTrue(TEXT("前ぶれのあと、白い目の弾（目の弾の印の付いた弾）が飛んだ"), bShotSeen);
		TestTrue(TEXT("弾が当たり、相手の体力が減った"), DeHp(*Units, VictimId) < 100000.f);
		TestTrue(TEXT("防がれて、相手は生きている"), DeHp(*Units, VictimId) > 0.f);
	}

	// (3) 即死の目は、これまでどおり働く（前ぶれの 1 秒後はまだ生きていて、2 秒余り後に正面の相手が即死する）。
	{
		Reset(-1.f);
		const int32 EyeId = Units->SpawnUnit(DeEye(FVector::ZeroVector, AttackIdx));
		const int32 VictimId = Units->SpawnUnit(DeVictim(FVector(600.0, 0.0, 0.0), 0.f, AttackIdx));
		int32 Frame = 0;
		while (!Units->IsUnitGazeCharging(EyeId) && Frame++ < 120)
		{
			TestWorld.Tick(1);
		}
		TestTrue(TEXT("目が光った"), Units->IsUnitGazeCharging(EyeId));
		TestWorld.Tick(60);
		TestTrue(TEXT("前ぶれの 1 秒後は、まだ生きている"), DeHp(*Units, VictimId) > 0.f);
		TestWorld.Tick(70);
		TestEqual(TEXT("前ぶれから 2 秒余り後に、正面の相手が即死した"), DeHp(*Units, VictimId), 0.f);
		TestEqual(TEXT("即死が 1 回"), Units->GazeKillCount, 1);
	}

	// (4) 即死よけ（せいなるマント。利用者の決定 2026-12-06）：乱数が防げない値（0.99）でも、必ず防ぐ。持たない人は同じ条件で倒れる。
	// 分裂した目の弾（ふつうの被害）は、即死よけを持っていても受ける。
	{
		Reset(0.99f);
		Units->GazeProofCount = 0;
		const int32 EyeId = Units->SpawnUnit(DeEye(FVector::ZeroVector, AttackIdx));
		FEvsUnitSpawnParams ProofParams = DeVictim(FVector(600.0, 0.0, 0.0), 0.f, AttackIdx);
		ProofParams.bGazeProof = true;
		const int32 ProofId = Units->SpawnUnit(ProofParams);
		TestTrue(TEXT("生まれたときの指定が、人物の戦闘の値へ渡る"), Units->GetUnitGazeProof(ProofId));
		int32 Frame = 0;
		while (!Units->IsUnitGazeCharging(EyeId) && Frame++ < 120)
		{
			TestWorld.Tick(1);
		}
		TestTrue(TEXT("即死よけの相手にも、目が光る"), Units->IsUnitGazeCharging(EyeId));
		for (int32 Warn = 0; Warn < 60 * 3 && Units->IsUnitGazeCharging(EyeId); ++Warn)	// 前ぶれは 2 秒（WarnSec）。3 秒ぶん待つ
		{
			TestWorld.Tick(1);
		}
		TestFalse(TEXT("3 秒のうちに前ぶれが終わった（光り終えた）"), Units->IsUnitGazeCharging(EyeId));
		TestTrue(TEXT("乱数 0.99（速さでは防げない値）でも、即死よけの人は倒れない"), DeHp(*Units, ProofId) > 0.f);
		TestEqual(TEXT("即死よけで防いだ数が 1"), Units->GazeProofCount, 1);
		TestEqual(TEXT("即死は 0 回"), Units->GazeKillCount, 0);
		TestEqual(TEXT("速さの乱数で防いだ数には入れない"), Units->GazeResistCount, 0);
		// 目の弾は防がない：このあとの弾で、体力が減る。
		bool bShotSeen = false;
		for (int32 Later = 0; Later < 90; ++Later)
		{
			TestWorld.Tick(1);
			bShotSeen |= DeEyeShotInFlight(*Units);
		}
		TestTrue(TEXT("前ぶれのあと、目の弾が飛んだ"), bShotSeen);
		TestTrue(TEXT("目の弾（ふつうの被害）は即死よけでも受ける"), DeHp(*Units, ProofId) < 100000.f);
		TestTrue(TEXT("目の弾では倒れない"), DeHp(*Units, ProofId) > 0.f);

		// 対照：同じ条件で即死よけを持たない人は、倒れる。
		Reset(0.99f);
		Units->GazeProofCount = 0;
		const int32 EyeId2 = Units->SpawnUnit(DeEye(FVector::ZeroVector, AttackIdx));
		const int32 PlainId = Units->SpawnUnit(DeVictim(FVector(600.0, 0.0, 0.0), 0.f, AttackIdx));
		TestFalse(TEXT("持たない人は、即死よけが付かない"), Units->GetUnitGazeProof(PlainId));
		Frame = 0;
		while (!Units->IsUnitGazeCharging(EyeId2) && Frame++ < 120)
		{
			TestWorld.Tick(1);
		}
		for (int32 Warn = 0; Warn < 60 * 3 && Units->IsUnitGazeCharging(EyeId2); ++Warn)
		{
			TestWorld.Tick(1);
		}
		TestFalse(TEXT("対照でも、3 秒のうちに光り終えた"), Units->IsUnitGazeCharging(EyeId2));
		TestEqual(TEXT("即死よけを持たない人は、倒れる"), DeHp(*Units, PlainId), 0.f);
		TestEqual(TEXT("即死が 1 回"), Units->GazeKillCount, 1);
		TestEqual(TEXT("即死よけで防いだ数は 0"), Units->GazeProofCount, 0);

		// 付け外し：外すと次から効く、付けると防ぐ（装備を付け替えたとき）。
		Reset(0.99f);
		const int32 EyeId3 = Units->SpawnUnit(DeEye(FVector::ZeroVector, AttackIdx));
		const int32 SwapId = Units->SpawnUnit(DeVictim(FVector(600.0, 0.0, 0.0), 0.f, AttackIdx));
		TestTrue(TEXT("あとから即死よけを付けられる"), Units->SetUnitGazeProof(SwapId, true) && Units->GetUnitGazeProof(SwapId));
		TestTrue(TEXT("あとから即死よけを外せる"), Units->SetUnitGazeProof(SwapId, false) && !Units->GetUnitGazeProof(SwapId));
		TestFalse(TEXT("無い人物には付け外しできない"), Units->SetUnitGazeProof(987654, true));
		Frame = 0;
		while (!Units->IsUnitGazeCharging(EyeId3) && Frame++ < 120)
		{
			TestWorld.Tick(1);
		}
		Units->SetUnitGazeProof(SwapId, true);	// 前ぶれの途中で付けても、撃つ時に効く
		for (int32 Warn = 0; Warn < 60 * 3 && Units->IsUnitGazeCharging(EyeId3); ++Warn)
		{
			TestWorld.Tick(1);
		}
		TestTrue(TEXT("前ぶれの途中で付けると、倒れない"), DeHp(*Units, SwapId) > 0.f);
	}

	Units->DespawnAllUnits();
	Units->GazeRollOverride = -1.f;
	return true;
}

#endif
