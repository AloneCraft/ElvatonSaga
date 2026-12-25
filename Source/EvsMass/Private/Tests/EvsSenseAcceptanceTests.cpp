// 行動AIの感知（仕様書 08.01）・移動先選択（08.06）・経路探索（08.07）の受入の試験。
// 各節の「受入条件案」のうち、いまの実装（DEC-196・198・203・208）で外から確かめられるものを確かめる。
// 採っていない案（視線・遮蔽・観測時刻・有効／不明／失効の三値・経路の再探索・行き詰まりの検出）は確かめない。
// 経路探索は無い（DEC-198）ので、「道を探さず、まっすぐ向かう」「瞬間移動で戻さない」を事実として確かめる。
// 既存の試験（Evs.Mass.Sim.FallbackFollow・TargetLost・Evs.Mass.SpatialHash.Query・Evs.Mass.Formation.Slots）と重ねないようにする。
#include "EvsAcceptanceCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsSnFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
}

// 08.01.01.01 感知する味方と敵・08.01.02.01 境界を横切る対象・08.01.03.01 見失った対象の扱い。
// 感知した結果は、行動ブロックの判断（「敵が〇m 以内なら攻撃、そうでなければ待機」など）に現れる。それを外から読む。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAccSenseTest, "Evs.Mass.Sense.Acceptance", EvsSnFlags)
bool FEvsAccSenseTest::RunTest(const FString& Parameters)
{
	EvsAcc::FWorld World;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), World.Start()))
	{
		World.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = World.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	// 敵が 100 km 以内（＝感知した敵がいれば）なら攻撃、いなければ待機。
	const int32 SenseIndex = EvsAcc::Register(*Units, EvsAcc::EnemyWithinOr(TEXT("acc_sense_enemy"), 100000.f, EEvsAction::AttackNearest, EEvsAction::HoldPosition));
	// 敵が 10m 以内なら攻撃、そうでなければ待機（認識値は体の端から端の距離）。
	const int32 Within10Index = EvsAcc::Register(*Units, EvsAcc::EnemyWithinOr(TEXT("acc_sense_within10"), 10.f, EEvsAction::AttackNearest, EEvsAction::HoldPosition));
	// 近くの味方の体力が 99% 未満なら回復、そうでなければ待機。
	const int32 AllyIndex = EvsAcc::Register(*Units, EvsAcc::ConditionOr(TEXT("acc_sense_ally"), EEvsCondition::AllyHpBelow, 99.f, EEvsAction::HealWeakestAlly, EEvsAction::HoldPosition));
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_sense_idle"), EEvsAction::HoldPosition));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), SenseIndex != INDEX_NONE && Within10Index != INDEX_NONE && AllyIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}
	// 動かない観察者（気づく距離 30m）。
	auto Observer = [&](int32 Program)
	{
		FEvsUnitSpawnParams Params = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, Program);
		Params.SpeedCm = 0.f;
		return Params;
	};

	// (1) 敵に気づく距離の境目（08.01.02.01）。気づく距離は中心から中心まで 30m。ちょうどなら気づき、1cm 遠ければ気づかない。
	auto ActionWithEnemyAt = [&](double CentreDist)
	{
		Units->DespawnAllUnits();
		const int32 ObserverId = Units->SpawnUnit(Observer(SenseIndex));
		Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Enemy, CentreDist, 0.0, IdleIndex));
		World.Tick(90);
		return EvsAcc::ActionOf(*Units, ObserverId);
	};
	TestTrue(TEXT("(1) 気づく距離（30m）ちょうどの敵に気づく"), ActionWithEnemyAt(3000.0) == EEvsAction::AttackNearest);
	TestTrue(TEXT("(1) 1cm 遠い敵には気づかない"), ActionWithEnemyAt(3001.0) == EEvsAction::HoldPosition);

	// (2) 認識値の出所：「敵が 10m 以内」は体の端から端の距離。体の半径 40cm どうしなら、中心から 10m80cm でちょうど。
	auto ActionWithin10 = [&](double CentreDist)
	{
		Units->DespawnAllUnits();
		const int32 ObserverId = Units->SpawnUnit(Observer(Within10Index));
		Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Enemy, CentreDist, 0.0, IdleIndex));
		World.Tick(90);
		return EvsAcc::ActionOf(*Units, ObserverId);
	};
	TestTrue(TEXT("(2) 体の端から端まで 10m ちょうどの敵は「10m 以内」"), ActionWithin10(1080.0) == EEvsAction::AttackNearest);
	TestTrue(TEXT("(2) 1cm 遠い敵は「10m 以内」でない"), ActionWithin10(1081.0) == EEvsAction::HoldPosition);

	// (3) 範囲を横切る対象：外から入った敵には、探す間隔（0.5 秒）のうちに気づき、外へ出た敵は、同じ間隔のうちに感知から外れる。
	Units->DespawnAllUnits();
	const int32 WatcherId = Units->SpawnUnit(Observer(SenseIndex));
	const int32 CrosserId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Enemy, 4000.0, 0.0, IdleIndex));
	World.Tick(90);
	TestTrue(TEXT("(3) 範囲の外の敵には気づかない"), EvsAcc::ActionOf(*Units, WatcherId) == EEvsAction::HoldPosition);
	Units->SetUnitLocation(CrosserId, FVector(2500.0, 0.0, 0.0));
	int32 EnterFrames = 0;
	while (EnterFrames < 60 && EvsAcc::ActionOf(*Units, WatcherId) != EEvsAction::AttackNearest)
	{
		World.Tick(1);
		++EnterFrames;
	}
	TestTrue(FString::Printf(TEXT("(3) 範囲に入った敵に 0.67 秒以内に気づく（%d フレーム）"), EnterFrames), EnterFrames <= 40);
	Units->SetUnitLocation(CrosserId, FVector(5000.0, 0.0, 0.0));
	int32 LeaveFrames = 0;
	while (LeaveFrames < 60 && EvsAcc::ActionOf(*Units, WatcherId) != EEvsAction::HoldPosition)
	{
		World.Tick(1);
		++LeaveFrames;
	}
	TestTrue(FString::Printf(TEXT("(3) 範囲から出た敵を 0.67 秒以内に感知から外す（%d フレーム）"), LeaveFrames), LeaveFrames <= 40);

	// (4) 倒れた人は感知しない（体力 0 で残っている人物）。生き返ったら感知する。敵も味方も同じ。
	Units->DespawnAllUnits();
	const int32 GuardId = Units->SpawnUnit(Observer(SenseIndex));
	FEvsUnitSpawnParams Fallen = EvsAcc::Unit(EEvsTeam::Enemy, 1000.0, 0.0, IdleIndex);
	Fallen.Hp = 0.f;
	const int32 FallenId = Units->SpawnUnit(Fallen);
	World.Tick(90);
	TestEqual(TEXT("(4) 倒れた敵の体力は 0 のまま"), EvsAcc::HpOf(*Units, FallenId), 0.f);
	TestTrue(TEXT("(4) 倒れた敵は感知しない（攻撃の行動にならない）"), EvsAcc::ActionOf(*Units, GuardId) == EEvsAction::HoldPosition);
	Units->SetUnitHealth(FallenId, 100.f);
	World.Tick(60);
	TestTrue(TEXT("(4) 起き上がった敵は感知する"), EvsAcc::ActionOf(*Units, GuardId) == EEvsAction::AttackNearest);

	Units->DespawnAllUnits();
	const int32 HealerId = Units->SpawnUnit(Observer(AllyIndex));
	FEvsUnitSpawnParams FallenAlly = EvsAcc::Unit(EEvsTeam::Ally, 500.0, 0.0, IdleIndex);
	FallenAlly.Hp = 0.f;
	const int32 FallenAllyId = Units->SpawnUnit(FallenAlly);
	World.Tick(90);
	TestTrue(TEXT("(4) 倒れた味方は、弱った味方として感知しない（回復の行動にならない）"), EvsAcc::ActionOf(*Units, HealerId) == EEvsAction::HoldPosition);
	Units->SetUnitHealth(FallenAllyId, 50.f);
	World.Tick(60);
	TestTrue(TEXT("(4) 体力が戻った味方は、弱った味方として感知する"), EvsAcc::ActionOf(*Units, HealerId) == EEvsAction::HealWeakestAlly);

	// (5) 味方を感知する範囲の境目（中心から中心まで 20m）。ちょうどなら感知し、1cm 遠ければ感知しない。
	auto ActionWithWoundedAt = [&](double CentreDist)
	{
		Units->DespawnAllUnits();
		const int32 ObserverId = Units->SpawnUnit(Observer(AllyIndex));
		FEvsUnitSpawnParams Wounded = EvsAcc::Unit(EEvsTeam::Ally, CentreDist, 0.0, IdleIndex);
		Wounded.Hp = 50.f;
		Units->SpawnUnit(Wounded);
		World.Tick(90);
		return EvsAcc::ActionOf(*Units, ObserverId);
	};
	TestTrue(TEXT("(5) 20m ちょうどの弱った味方を感知する"), ActionWithWoundedAt(2000.0) == EEvsAction::HealWeakestAlly);
	TestTrue(TEXT("(5) 1cm 遠い弱った味方は感知しない"), ActionWithWoundedAt(2001.0) == EEvsAction::HoldPosition);

	// (6) 隠れた人は感知しない（サンドマン・サンドワーム。現れる距離 5m）。現れる距離は中心から中心まで。
	// 隠れている間は、射手が届く所にいても狙われず、被害も受けない。ちょうど 5m まで近づくと現れ、狙われる。
	auto RunHidden = [&](double CentreDist, bool& bRevealed, EEvsAction& Action, float& Lost)
	{
		Units->DespawnAllUnits();
		FEvsUnitSpawnParams Archer = Observer(SenseIndex);
		Archer.RangeCm = 1000.f;
		const int32 ArcherId = Units->SpawnUnit(Archer);
		FEvsUnitSpawnParams Hidden = EvsAcc::Unit(EEvsTeam::Enemy, CentreDist, 0.0, IdleIndex);
		Hidden.MaxHp = 100000.f;
		Hidden.HiddenRevealCm = 500.f;
		const int32 HiddenId = Units->SpawnUnit(Hidden);
		World.Tick(60 * 4);
		bRevealed = Units->IsUnitRevealed(HiddenId);
		Action = EvsAcc::ActionOf(*Units, ArcherId);
		Lost = EvsAcc::HpLost(*Units, HiddenId);
	};
	{
		bool bRevealed = true;
		EEvsAction Action = EEvsAction::None;
		float Lost = -1.f;
		RunHidden(501.0, bRevealed, Action, Lost);
		TestFalse(TEXT("(6) 5m より 1cm 遠いと、隠れたまま"), bRevealed);
		TestTrue(TEXT("(6) 隠れた敵は感知しない（射手の行動が攻撃にならない）"), Action == EEvsAction::HoldPosition);
		TestEqual(TEXT("(6) 隠れた敵は、射手の届く所でも狙われず、被害を受けない"), Lost, 0.f);
		RunHidden(500.0, bRevealed, Action, Lost);
		TestTrue(TEXT("(6) ちょうど 5m まで近づくと現れる"), bRevealed);
		TestTrue(TEXT("(6) 現れた敵は感知する（射手の行動が攻撃になる）"), Action == EEvsAction::AttackNearest);
		TestTrue(FString::Printf(TEXT("(6) 現れた敵は狙われ、被害を受ける（%.0f）"), Lost), Lost > 0.f);
	}

	// (7) 消えた敵（見失った対象の扱い）：ワールドから消えた敵を、感知した情報として使い続けない。次のフレームで感知から外れる。
	Units->DespawnAllUnits();
	const int32 ChaserId = Units->SpawnUnit(Observer(SenseIndex));
	const int32 VanishId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Enemy, 1000.0, 0.0, IdleIndex));
	World.Tick(90);
	TestTrue(TEXT("(7) 敵がいる間は攻撃の行動"), EvsAcc::ActionOf(*Units, ChaserId) == EEvsAction::AttackNearest);
	TestTrue(TEXT("(7) 敵を消せる"), Units->DespawnUnit(VanishId));
	World.Tick(3);
	TestTrue(TEXT("(7) 消えた敵を根拠に攻撃の行動を続けない（待機になる）"), EvsAcc::ActionOf(*Units, ChaserId) == EEvsAction::HoldPosition);
	Units->DespawnAllUnits();
	return true;
}

// 08.06.01.01 目的地を置く位置・08.06.02.01 対象との位置関係・08.06.03.01 目的地が成立しない場合。
// 動く目的は「行動」と「狙う相手」から毎フレーム決まる。近接・遠距離・支援は、距離帯が違う。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAccMoveTest, "Evs.Mass.Move.Acceptance", EvsSnFlags)
bool FEvsAccMoveTest::RunTest(const FString& Parameters)
{
	EvsAcc::FWorld World;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), World.Start()))
	{
		World.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = World.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	const int32 AttackIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_move_attack"), EEvsAction::AttackNearest));
	const int32 HealIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_move_heal"), EEvsAction::HealWeakestAlly));
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_move_idle"), EEvsAction::HoldPosition));
	// 敵が 30m 以内なら攻撃、いなければ主人公に追従。
	const int32 SwitchIndex = EvsAcc::Register(*Units, EvsAcc::EnemyWithinOr(TEXT("acc_move_switch"), 30.f, EEvsAction::AttackNearest, EEvsAction::FollowLeader));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), AttackIndex != INDEX_NONE && HealIndex != INDEX_NONE && IdleIndex != INDEX_NONE && SwitchIndex != INDEX_NONE))
	{
		return false;
	}

	// (1) 近接・遠距離・支援の距離帯（08.06.02.01）。同じ種類の動かない相手に、役割ごとの距離帯まで寄る。体の半径は 40cm。
	//   近接（届く距離 1.5m）：届く距離の 8 割（1.2m）まで寄る。
	//   遠距離（届く距離 10m）：8 割（8m）まで寄る。4 割（4m）より近いと下がる。間（4〜8m）では動かない。
	//   支援（届く距離 1.5m）：弱った味方へ、届く距離の 8 割まで寄る。敵には寄らない。
	// 寄る・下がるのは、目標の距離を越えた時点から動きの勢いが残るぶん（約 50cm）だけ行き過ぎる。
	auto Spawn = [&](const FEvsUnitSpawnParams& Params) { return Units->SpawnUnit(Params); };
	{
		Units->DespawnAllUnits();
		const int32 MeleeId = Spawn(EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, AttackIndex));
		FEvsUnitSpawnParams Dummy = EvsAcc::Unit(EEvsTeam::Enemy, 1500.0, 0.0, IdleIndex);
		Dummy.MaxHp = 100000.f;
		const int32 DummyId = Spawn(Dummy);
		World.Tick(60 * 8);
		const double Centre = FVector::DistXY(EvsAcc::LocationOf(*Units, MeleeId), EvsAcc::LocationOf(*Units, DummyId));
		TestTrue(FString::Printf(TEXT("(1) 近接は届く距離（1.5m）の中まで寄り、重ならない（中心間 %.0fcm）"), Centre), Centre >= 100.0 && Centre <= 230.0);
		TestTrue(TEXT("(1) 近接は寄って殴る（被害を与える）"), EvsAcc::HpLost(*Units, DummyId) > 0.f);
	}
	auto ArcherCase = [&](double EnemyX)
	{
		Units->DespawnAllUnits();
		FEvsUnitSpawnParams Archer = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, AttackIndex);
		Archer.RangeCm = 1000.f;
		const int32 ArcherId = Spawn(Archer);
		FEvsUnitSpawnParams Dummy = EvsAcc::Unit(EEvsTeam::Enemy, EnemyX, 0.0, IdleIndex);
		Dummy.MaxHp = 100000.f;
		const int32 DummyId = Spawn(Dummy);
		World.Tick(60 * 8);
		return FVector::DistXY(EvsAcc::LocationOf(*Units, ArcherId), EvsAcc::LocationOf(*Units, DummyId));
	};
	{
		const double FarCase = ArcherCase(2500.0);
		TestTrue(FString::Printf(TEXT("(1) 遠距離は遠くの敵へ、届く距離の 8 割（体の端から 8m）まで寄って止まる（中心間 %.0fcm）"), FarCase), FarCase >= 700.0 && FarCase <= 880.0);
		const double InBand = ArcherCase(680.0);
		TestTrue(FString::Printf(TEXT("(1) 遠距離は 4〜8m の間では動かない（中心間 %.0fcm。始めは 680）"), InBand), FMath::Abs(InBand - 680.0) < 10.0);
		const double CloseCase = ArcherCase(250.0);
		TestTrue(FString::Printf(TEXT("(1) 遠距離は 4m より近づかれたら、4m（中心間 480cm）まで下がって止まる（中心間 %.0fcm）"), CloseCase), CloseCase >= 480.0 && CloseCase <= 700.0);
	}
	{
		Units->DespawnAllUnits();
		FEvsUnitSpawnParams Healer = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, HealIndex);
		Healer.HealPower = 10.f;
		const int32 HealerId = Spawn(Healer);
		FEvsUnitSpawnParams Hurt = EvsAcc::Unit(EEvsTeam::Ally, 1500.0, 0.0, IdleIndex);
		Hurt.MaxHp = 100000.f;
		Hurt.Hp = 50.f;
		const int32 HurtId = Spawn(Hurt);
		FEvsUnitSpawnParams Foe = EvsAcc::Unit(EEvsTeam::Enemy, 0.0, 2000.0, IdleIndex);
		Foe.MaxHp = 100000.f;
		Spawn(Foe);
		World.Tick(60 * 8);
		const FVector HealerAt = EvsAcc::LocationOf(*Units, HealerId);
		const double Centre = FVector::DistXY(HealerAt, EvsAcc::LocationOf(*Units, HurtId));
		TestTrue(FString::Printf(TEXT("(1) 支援は弱った味方へ寄り、届く距離の中に入る（中心間 %.0fcm）"), Centre), Centre >= 100.0 && Centre <= 230.0);
		TestTrue(FString::Printf(TEXT("(1) 支援は敵の方へ寄らない（横のずれ %.0fcm）"), FMath::Abs(HealerAt.Y)), FMath::Abs(HealerAt.Y) < 50.0);
		TestTrue(TEXT("(1) 届いたら回復する（体力が増える）"), EvsAcc::HpOf(*Units, HurtId) > 50.f && Units->HealCount >= 1);
		// 範囲内なら動かない：中心間 190cm（体の端から 1.1m）の味方へは、そのまま回復する。
		Units->DespawnAllUnits();
		const int32 StillId = Spawn(Healer);
		FEvsUnitSpawnParams CloseHurt = Hurt;
		CloseHurt.Location = FVector(190.0, 0.0, 0.0);
		Spawn(CloseHurt);
		World.Tick(60 * 3);
		TestTrue(TEXT("(1) 支援は、すでに届く距離の中なら動かない"), FVector::DistXY(EvsAcc::LocationOf(*Units, StillId), FVector::ZeroVector) < 5.0);
	}

	// (2) 追従から攻撃へ切り替えると、目的が更新される（08.06.01.01）。敵が現れたら敵へ向かい、敵が消えたら追従へ戻る（古い目的が残らない）。
	// 主人公は 30m 西。敵は感知した時点の仲間の 15m 東に置く。
	Units->DespawnAllUnits();
	Units->SetLeaderLocation(FVector(-3000.0, 0.0, 0.0));
	const int32 FollowerId = Spawn(EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, SwitchIndex));
	World.Tick(120);
	TestTrue(TEXT("(2) 敵がいない間は主人公に追従する"), EvsAcc::ActionOf(*Units, FollowerId) == EEvsAction::FollowLeader);
	const double FollowX = EvsAcc::LocationOf(*Units, FollowerId).X;
	TestTrue(FString::Printf(TEXT("(2) 追従で主人公（西）へ向かう（x %.0f）"), FollowX), FollowX < -300.0);
	FEvsUnitSpawnParams Foe = EvsAcc::Unit(EEvsTeam::Enemy, FollowX + 1500.0, 0.0, IdleIndex);
	Foe.MaxHp = 100000.f;
	const int32 FoeId = Spawn(Foe);
	World.Tick(40);
	TestTrue(TEXT("(2) 敵に気づいたら、攻撃の行動へ切り替わる"), EvsAcc::ActionOf(*Units, FollowerId) == EEvsAction::AttackNearest);
	const double AttackX1 = EvsAcc::LocationOf(*Units, FollowerId).X;
	World.Tick(90);
	const double AttackX2 = EvsAcc::LocationOf(*Units, FollowerId).X;
	TestTrue(FString::Printf(TEXT("(2) 攻撃に切り替えると、目的が敵（東）へ変わる（x %.0f → %.0f）"), AttackX1, AttackX2), AttackX2 > AttackX1 + 100.0);
	TestTrue(TEXT("(2) 敵を消せる"), Units->DespawnUnit(FoeId));
	World.Tick(3);
	TestTrue(TEXT("(2) 敵が消えたら、追従の行動へ戻る"), EvsAcc::ActionOf(*Units, FollowerId) == EEvsAction::FollowLeader);
	const double BackX1 = EvsAcc::LocationOf(*Units, FollowerId).X;
	World.Tick(90);
	const double BackX2 = EvsAcc::LocationOf(*Units, FollowerId).X;
	TestTrue(FString::Printf(TEXT("(2) 追従へ戻ると、目的が主人公（西）へ戻り、敵のいた所に留まらない（x %.0f → %.0f）"), BackX1, BackX2), BackX2 < BackX1 - 100.0);

	// (3) 目的地が成立しない場合（08.06.03.01）：狙う相手が消えたら、消えた相手の位置へは向かわず、勢いが残るぶん（約 50cm）だけ進んで止まる。
	Units->DespawnAllUnits();
	const int32 HunterId = Spawn(EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, AttackIndex));
	FEvsUnitSpawnParams Distant = EvsAcc::Unit(EEvsTeam::Enemy, 2000.0, 0.0, IdleIndex);
	Distant.MaxHp = 100000.f;
	const int32 DistantId = Spawn(Distant);
	World.Tick(60);
	const FVector Before = EvsAcc::LocationOf(*Units, HunterId);
	TestTrue(TEXT("(3) 相手へ向かって動いていた"), Before.X > 200.0);
	TestTrue(TEXT("(3) 相手を消せる"), Units->DespawnUnit(DistantId));
	World.Tick(90);
	const FVector After = EvsAcc::LocationOf(*Units, HunterId);
	TestTrue(FString::Printf(TEXT("(3) 相手が消えたら、消えた所へは向かわず止まる（%.0fcm しか進まない）"), FVector::DistXY(Before, After)), FVector::DistXY(Before, After) < 100.0);
	Units->DespawnAllUnits();
	return true;
}

// 08.07 経路探索。経路探索は使わない（DEC-198）：追従も戦闘の移動も、道を探さず、目的の方へまっすぐ向かう。
// 離れた仲間は置いていき、瞬間移動で戻さず、主人公の速さにも合わせない。ここでは「まっすぐ」と「瞬間移動しない」を事実として確かめる。
// 壁・扉・通路は試験の世界に無い（実際の通路での引っかかりは、手での確認が必要。DEC-203）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAccPathTest, "Evs.Mass.Path.Acceptance", EvsSnFlags)
bool FEvsAccPathTest::RunTest(const FString& Parameters)
{
	EvsAcc::FWorld World;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), World.Start()))
	{
		World.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = World.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	const int32 FollowIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_path_follow"), EEvsAction::FollowLeader));
	const int32 AttackIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_path_attack"), EEvsAction::AttackNearest));
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_path_idle"), EEvsAction::HoldPosition));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), FollowIndex != INDEX_NONE && AttackIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}

	// 1 フレームごとの位置を記録して、出発点からその時点の位置への直線との最大のずれと、1 フレームの最大の移動量を測る。
	struct FTrack
	{
		double MaxOffLineCm = 0.0;
		double MaxStepCm = 0.0;
		FVector Start = FVector::ZeroVector;
		FVector End = FVector::ZeroVector;
	};
	auto Track = [&](int32 UnitId, int32 Frames)
	{
		FTrack Result;
		TArray<FVector> Points;
		Result.Start = EvsAcc::LocationOf(*Units, UnitId);
		Points.Add(Result.Start);
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			World.Tick(1);
			Points.Add(EvsAcc::LocationOf(*Units, UnitId));
		}
		Result.End = Points.Last();
		const FVector Direction = (Result.End - Result.Start).GetSafeNormal();
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			Result.MaxOffLineCm = FMath::Max(Result.MaxOffLineCm, static_cast<double>(FMath::PointDistToLine(Points[Index], Direction, Result.Start)));
			if (Index > 0)
			{
				Result.MaxStepCm = FMath::Max(Result.MaxStepCm, FVector::Dist(Points[Index], Points[Index - 1]));
			}
		}
		return Result;
	};

	// (1) 追従：主人公が 67m 先（斜め）にいても、並び位置へまっすぐ向かい、1 フレームの移動量は速さ（4.5m/秒）の分だけ。瞬間移動で戻さず、5 秒たっても追いつかない。
	Units->SetLeaderLocation(FVector(-6000.0, 3000.0, 0.0));
	const int32 FollowerId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, FollowIndex));
	const FTrack Follow = Track(FollowerId, 60 * 5);
	TestTrue(FString::Printf(TEXT("(1) 追従は並び位置へまっすぐ向かう（直線からのずれ 最大 %.1fcm）"), Follow.MaxOffLineCm), Follow.MaxOffLineCm < 10.0 && FVector::Dist(Follow.Start, Follow.End) > 1500.0);
	TestTrue(FString::Printf(TEXT("(1) 追従は瞬間移動しない（1 フレームの移動量 最大 %.1fcm。速さ 450cm/秒の 1/60 は 7.5cm）"), Follow.MaxStepCm), Follow.MaxStepCm <= 7.6);
	TestTrue(TEXT("(1) 離れた仲間は置いていかれ、5 秒たっても主人公の所へ着かない（瞬間移動で戻さない）"), FVector::Dist2D(Follow.End, FVector(-6000.0, 3000.0, 0.0)) > 3000.0);

	// (2) 戦闘の移動：標的へまっすぐ向かう。道を探して回り込まない。
	Units->DespawnAllUnits();
	const int32 AttackerId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, AttackIndex));
	FEvsUnitSpawnParams Foe = EvsAcc::Unit(EEvsTeam::Enemy, 2500.0, 800.0, IdleIndex);
	Foe.MaxHp = 100000.f;
	Units->SpawnUnit(Foe);
	const FTrack Attack = Track(AttackerId, 60 * 3);
	TestTrue(FString::Printf(TEXT("(2) 戦闘の移動は標的へまっすぐ向かう（直線からのずれ 最大 %.1fcm）"), Attack.MaxOffLineCm), Attack.MaxOffLineCm < 10.0 && FVector::Dist(Attack.Start, Attack.End) > 800.0);
	TestTrue(FString::Printf(TEXT("(2) 戦闘の移動も瞬間移動しない（1 フレームの移動量 最大 %.1fcm）"), Attack.MaxStepCm), Attack.MaxStepCm <= 7.6);
	Units->DespawnAllUnits();
	return true;
}

// 敵の気づく距離の倍率（しおかぜのふえ。DEC-417(1)）：ボスでない敵だけが縮む。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAccNoticeScaleTest, "Evs.Mass.Sense.NoticeScale", EvsSnFlags)
bool FEvsAccNoticeScaleTest::RunTest(const FString& Parameters)
{
	EvsAcc::FWorld World;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), World.Start()))
	{
		World.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UEvsUnitSubsystem* Units = World.Units();
	if (!TestNotNull(TEXT("人物のサブシステムがある"), Units))
	{
		return false;
	}
	const int32 SenseIndex = EvsAcc::Register(*Units, EvsAcc::EnemyWithinOr(TEXT("acc_notice_sense"), 100000.f, EEvsAction::AttackNearest, EEvsAction::HoldPosition));
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_notice_idle"), EEvsAction::HoldPosition));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), SenseIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}
	// 動かない観察者（気づく距離 30m）が、CentreDist の相手に気づくか。
	int32 ObserverId = 0;
	auto Notices = [&](EEvsTeam Team, bool bBoss, float Scale, double CentreDist)
	{
		Units->DespawnAllUnits();
		FEvsUnitSpawnParams Observer = EvsAcc::Unit(Team, 0.0, 0.0, SenseIndex);
		Observer.SpeedCm = 0.f;
		Observer.bBoss = bBoss;
		ObserverId = Units->SpawnUnit(Observer);
		FEvsUnitSpawnParams Other = EvsAcc::Unit(Team == EEvsTeam::Ally ? EEvsTeam::Enemy : EEvsTeam::Ally, CentreDist, 0.0, IdleIndex);
		Other.SpeedCm = 0.f;
		Units->SpawnUnit(Other);
		Units->SetEnemyNoticeScale(Scale);	// 人物をすべて消すと 1 に戻るので、出した後に決める
		World.Tick(90);
		return EvsAcc::ActionOf(*Units, ObserverId) == EEvsAction::AttackNearest;
	};
	const EEvsTeam Enemy = EEvsTeam::Enemy;
	TestTrue(TEXT("倍率 0.5：敵は 15m ちょうどに気づく"), Notices(Enemy, false, 0.5f, 1500.0));
	TestFalse(TEXT("倍率 0.5：敵は 15.01m には気づかない"), Notices(Enemy, false, 0.5f, 1501.0));
	TestTrue(TEXT("倍率 0.5：ボスは 30m のまま"), Notices(Enemy, true, 0.5f, 3000.0));
	TestTrue(TEXT("倍率 0.5：味方の気づく距離は 30m のまま"), Notices(EEvsTeam::Ally, false, 0.5f, 3000.0));
	TestTrue(TEXT("倍率 1：敵は 30m に気づく"), Notices(Enemy, false, 1.f, 3000.0));
	TestFalse(TEXT("倍率 1：敵は 30.01m には気づかない"), Notices(Enemy, false, 1.f, 3001.0));

	// すでに気づいている敵も、縮んだ距離の外なら見失う。戻せばまた気づく。
	TestTrue(TEXT("25m の相手に気づいている"), Notices(Enemy, false, 1.f, 2500.0));
	Units->SetEnemyNoticeScale(0.5f);
	World.Tick(90);
	TestTrue(TEXT("0.5 倍にすると見失う"), EvsAcc::ActionOf(*Units, ObserverId) == EEvsAction::HoldPosition);
	Units->SetEnemyNoticeScale(1.f);
	World.Tick(90);
	TestTrue(TEXT("1 に戻すと、また気づく"), EvsAcc::ActionOf(*Units, ObserverId) == EEvsAction::AttackNearest);

	Units->SetEnemyNoticeScale(3.f);
	TestEqual(TEXT("倍率は 1 を超えない"), Units->GetEnemyNoticeScale(), 1.f);
	Units->SetEnemyNoticeScale(-1.f);
	TestEqual(TEXT("倍率は 0 を下回らない"), Units->GetEnemyNoticeScale(), 0.f);
	Units->DespawnAllUnits();
	TestEqual(TEXT("人物をすべて消すと 1 に戻る"), Units->GetEnemyNoticeScale(), 1.f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
