// 遠距離攻撃（仕様書 07.03）・魔法（07.04）・妨害（07.09）の受入の試験。
// 各節の「受入条件案」のうち、いまの実装（DEC-104・177・197・209・210・213・218・229）で外から確かめられるものを確かめる。
// 採っていない案（射線の判定・弾薬・詠唱・抵抗）は確かめない。「無いこと」だけを事実として確かめる（壁・味方に遮られない、抵抗が無い）。
// 既存の試験（Evs.Mass.Sim.Ranged・Projectile・SpellMp・SpellStatus・SpellChoice・StopSpell・StopAlreadyStopped）と重ねないよう、境目・組み合わせを中心にする。
#include "EvsAcceptanceCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsRmFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 最初の魔法が出るまで進め、玉が着くまで進め、被害が反映されるまで少し進める。
	void RmRunUntilLanded(EvsAcc::FWorld& World, UEvsUnitSubsystem& Units, int32 CastsBefore)
	{
		for (int32 Frame = 0; Frame < 60 * 4 && Units.SpellCastCount == CastsBefore; ++Frame)
		{
			World.Tick(1);
		}
		for (int32 Wait = 0; Wait < 60 * 3 && Units.Projectiles.Num() > 0; ++Wait)
		{
			World.Tick(1);
		}
		World.Tick(2);
	}

	// 動かない術者（攻撃 40・威力 1・待ち時間 30 秒＝1 回だけ唱える）。
	FEvsUnitSpawnParams RmCaster(EEvsTeam Team, int32 CastIndex, float RadiusCm)
	{
		FEvsUnitSpawnParams Caster = EvsAcc::Unit(Team, 0.0, 0.0, CastIndex);
		Caster.MaxHp = 1000.f;
		Caster.Attack = 40.f;
		Caster.SpellPower = 1.f;
		Caster.SpellRadiusCm = RadiusCm;
		Caster.SpellRangeCm = 3000.f;
		Caster.SpellCooldownSec = 30.f;
		Caster.SpeedCm = 0.f;
		return Caster;
	}

	struct FRmAreaResult
	{
		int32 Casts = 0;
		float Center = 0.f;		// 玉の着いた所にいる敵の被害
		float Inside = 0.f;		// 範囲の端（ちょうど届く所）の敵の被害
		float Outside = 0.f;	// 範囲の外（1cm 外）の敵の被害
		float Friend = 0.f;		// 玉の着いた所にいる、術者と同じ陣営の人の被害
	};

	// 術者（CasterTeam）が、CenterX 先の敵ひとりへ範囲 RadiusCm の魔法を 1 回唱える。範囲の端の敵・外の敵・同じ陣営の味方を置く。
	FRmAreaResult RmRunArea(EvsAcc::FWorld& World, UEvsUnitSubsystem& Units, int32 CastIndex, int32 IdleIndex, EEvsTeam CasterTeam, float RadiusCm, double CenterX)
	{
		const EEvsTeam Foe = CasterTeam == EEvsTeam::Ally ? EEvsTeam::Enemy : EEvsTeam::Ally;
		const double Reach = RadiusCm + 40.0;	// 範囲の半径 ＋ 相手の体の半径
		Units.DespawnAllUnits();
		Units.SpawnUnit(RmCaster(CasterTeam, CastIndex, RadiusCm));
		auto Dummy = [&](EEvsTeam Team, double X, double Y)
		{
			FEvsUnitSpawnParams Params = EvsAcc::Unit(Team, X, Y, IdleIndex);
			Params.MaxHp = 1000.f;
			return Units.SpawnUnit(Params);
		};
		const int32 CenterId = Dummy(Foe, CenterX, 0.0);
		const int32 InsideId = Dummy(Foe, CenterX, Reach);
		const int32 OutsideId = Dummy(Foe, CenterX, -(Reach + 1.0));
		const int32 FriendId = Dummy(CasterTeam, CenterX + 120.0, 0.0);
		const int32 Before = Units.SpellCastCount;
		RmRunUntilLanded(World, Units, Before);
		FRmAreaResult Result;
		Result.Casts = Units.SpellCastCount - Before;
		Result.Center = EvsAcc::HpLost(Units, CenterId);
		Result.Inside = EvsAcc::HpLost(Units, InsideId);
		Result.Outside = EvsAcc::HpLost(Units, OutsideId);
		Result.Friend = EvsAcc::HpLost(Units, FriendId);
		return Result;
	}
}

// 07.03.01.01 射程の内外・07.03.02.01 障害物をまたぐ矢・07.03.03.01 着弾前に倒れた相手。
// 弾薬は無い（採らない）ので、「発射と消費が一度だけ」は「間隔の間に 1 本だけ撃つ」で確かめる。壁は試験の世界に無いので、味方・ほかの敵を射線に置く。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAccRangedTest, "Evs.Mass.Ranged.Acceptance", EvsRmFlags)
bool FEvsAccRangedTest::RunTest(const FString& Parameters)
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
	const int32 AttackIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_ranged_attack"), EEvsAction::AttackNearest));
	const int32 WeakestIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_ranged_weakest"), EEvsAction::AttackWeakest));
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_ranged_idle"), EEvsAction::HoldPosition));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), AttackIndex != INDEX_NONE && WeakestIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}

	// (1) 射程の境目（07.03.01.01）。動かない射手（届く距離 10m・体の半径 40cm）。標的は体の端から端まで 10m ちょうどなら撃ち、1cm 遠ければ撃たない。
	// 間隔 5 秒の間（3 秒）に撃つ矢は 1 本だけ（1 本の被害は 9〜11）。
	auto FireAt = [&](double CentreDistCm)
	{
		Units->DespawnAllUnits();
		FEvsUnitSpawnParams Archer = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, AttackIndex);
		Archer.RangeCm = 1000.f;
		Archer.IntervalSec = 5.f;
		Archer.SpeedCm = 0.f;
		Units->SpawnUnit(Archer);
		const int32 TargetId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Enemy, CentreDistCm, 0.0, IdleIndex));
		World.Tick(60 * 3);
		return EvsAcc::HpLost(*Units, TargetId);
	};
	TestTrue(TEXT("(1) 体の端から端まで 10m ちょうどの標的には当たる（1 本だけ。被害 9〜11）"), EvsAcc::InRange(FireAt(1080.0), 8.f, 12.f));
	TestEqual(TEXT("(1) 1cm 遠い（10.01m）標的には撃たない"), FireAt(1081.0), 0.f);
	TestTrue(TEXT("(1) 動かない射手は、射程の外の標的へ近づけない（撃たれない）まま矢も残さない"), Units->Projectiles.Num() == 0);

	// (2) 矢は壁・味方・ほかの敵に遮られない（DEC-197。視線の判定はしない）。
	// 射手の前 3m に味方、6m に敵（体力満たん）、8.5m に体力が半分の敵。「いちばん弱った敵を攻撃」で 8.5m の敵を狙うと、矢は味方も敵も素通りして当たる。
	Units->DespawnAllUnits();
	FEvsUnitSpawnParams Archer = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, WeakestIndex);
	Archer.RangeCm = 1000.f;
	Archer.IntervalSec = 5.f;
	Archer.SpeedCm = 0.f;
	// 人物の番号が 10 の倍数だと、最初のフレームに標的を探す。そのとき行動（いちばん弱った敵を攻撃）はまだ決まっておらず、近い敵を選んでしまうので、避ける。
	for (int32 Attempt = 0; Attempt < 12; ++Attempt)
	{
		const int32 ArcherId = Units->SpawnUnit(Archer);
		if (ArcherId % 10 != 0)
		{
			break;
		}
		Units->DespawnUnit(ArcherId);
	}
	const int32 FriendId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Ally, 300.0, 0.0, IdleIndex));
	const int32 BlockerId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Enemy, 600.0, 0.0, IdleIndex));
	FEvsUnitSpawnParams Wounded = EvsAcc::Unit(EEvsTeam::Enemy, 850.0, 0.0, IdleIndex);
	Wounded.Hp = 50.f;
	const int32 WoundedId = Units->SpawnUnit(Wounded);
	double NearestToFriend = 1.0e9;
	double NearestToBlocker = 1.0e9;
	for (int32 Frame = 0; Frame < 60 * 3; ++Frame)
	{
		World.Tick(1);
		for (const FEvsProjectile& Shot : Units->Projectiles)
		{
			NearestToFriend = FMath::Min(NearestToFriend, FVector::DistXY(Shot.Location, FVector(300.0, 0.0, 0.0)));
			NearestToBlocker = FMath::Min(NearestToBlocker, FVector::DistXY(Shot.Location, FVector(600.0, 0.0, 0.0)));
		}
	}
	TestTrue(FString::Printf(TEXT("(2) 矢は味方の体（半径 40cm）の上を通り抜けた（最も近づいた距離 %.0fcm）"), NearestToFriend), NearestToFriend <= 50.0);
	TestTrue(FString::Printf(TEXT("(2) 矢は手前の敵の体の上を通り抜けた（最も近づいた距離 %.0fcm）"), NearestToBlocker), NearestToBlocker <= 50.0);
	TestTrue(FString::Printf(TEXT("(2) 矢は狙った奥の敵に当たった（体力 %.0f。当たる前は 50）"), EvsAcc::HpOf(*Units, WoundedId)), EvsAcc::InRange(EvsAcc::HpOf(*Units, WoundedId), 38.f, 42.f));
	TestEqual(TEXT("(2) 間にいた味方は被害を受けない"), EvsAcc::HpLost(*Units, FriendId), 0.f);
	TestEqual(TEXT("(2) 間にいた敵も被害を受けない（弾は当たる相手を狙った 1 人だけ）"), EvsAcc::HpLost(*Units, BlockerId), 0.f);
	TestTrue(TEXT("(2) 当たった矢は消える"), Units->Projectiles.Num() == 0);

	// (3) 同じ標的へ 2 人が撃ち、先の 1 本で倒れる（07.03.03.01「同時衝突」）。倒れた知らせは 1 回だけ。もう 1 本は当たらずに消え、弾も被害の要求も残らない。
	Units->DespawnAllUnits();
	for (const double Y : { -100.0, 100.0 })
	{
		FEvsUnitSpawnParams Shooter = EvsAcc::Unit(EEvsTeam::Ally, 0.0, Y, AttackIndex);
		Shooter.RangeCm = 1000.f;
		Shooter.IntervalSec = 5.f;
		Shooter.SpeedCm = 0.f;
		Units->SpawnUnit(Shooter);
	}
	FEvsUnitSpawnParams Frail = EvsAcc::Unit(EEvsTeam::Enemy, 800.0, 0.0, IdleIndex);
	Frail.MaxHp = 5.f;
	Units->SpawnUnit(Frail);
	int32 DeathCount = 0;
	const FDelegateHandle Handle = Units->OnUnitDied.AddLambda([&DeathCount](const FEvsUnitDeath&) { ++DeathCount; });
	World.Tick(60 * 3);
	Units->OnUnitDied.Remove(Handle);
	TestEqual(TEXT("(3) 標的は倒れた"), Units->GetAliveCount(EEvsTeam::Enemy), 0);
	TestEqual(TEXT("(3) 倒れた知らせは 1 回だけ（2 本目の矢で二重に倒れない）"), DeathCount, 1);
	TestTrue(TEXT("(3) 弾も被害の要求も残らない"), Units->Projectiles.Num() == 0 && Units->DamageRequests.Num() == 0 && Units->PendingDeaths.Num() == 0);

	// (4) 撃った後に標的が射程の外へ出ても、矢は標的を追いかけて当たる。矢に寿命は無く、標的が消えるか当たるまで飛ぶ（DEC-197。現状の事実）。
	Units->DespawnAllUnits();
	FEvsUnitSpawnParams Shooter2 = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, AttackIndex);
	Shooter2.RangeCm = 1000.f;
	Shooter2.IntervalSec = 5.f;
	Shooter2.SpeedCm = 0.f;
	Units->SpawnUnit(Shooter2);
	const int32 RunnerId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Enemy, 800.0, 0.0, IdleIndex));
	for (int32 Frame = 0; Frame < 60 * 2 && Units->Projectiles.Num() == 0; ++Frame)
	{
		World.Tick(1);
	}
	TestTrue(TEXT("(4) 矢が飛んでいる"), Units->Projectiles.Num() == 1);
	Units->SetUnitLocation(RunnerId, FVector(1900.0, 0.0, 0.0));
	World.Tick(60 * 2);
	TestTrue(FString::Printf(TEXT("(4) 射程の外（19m）へ出た標的にも矢は追いついて当たる（被害 %.0f）"), EvsAcc::HpLost(*Units, RunnerId)), EvsAcc::InRange(EvsAcc::HpLost(*Units, RunnerId), 8.f, 12.f));
	TestTrue(TEXT("(4) 当たった矢は消える"), Units->Projectiles.Num() == 0);
	Units->DespawnAllUnits();
	return true;
}

// 07.04.01.01 最後の一回分の MP・07.04.02.01 の射程。MP は原作どおり（DEC-177）。詠唱は無い（採らない）ので、
// 「消費の確定」は「唱えた（玉を撃った）時点」で確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAccMagicTest, "Evs.Mass.Magic.Acceptance", EvsRmFlags)
bool FEvsAccMagicTest::RunTest(const FString& Parameters)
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
	const int32 CastIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_magic_cast"), EEvsAction::CastSpell));
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_magic_idle"), EEvsAction::HoldPosition));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), CastIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}

	// 動かない術者（届く距離 15m・待ち時間 0.5 秒）が、CentreDist 先の動かない的へ 4 秒間唱え続ける。
	struct FRun
	{
		int32 Casts = 0;
		bool bHasMp = false;
		float Mp = 0.f;
	};
	auto Run = [&](float MaxMp, float Cost, double CentreDist)
	{
		Units->DespawnAllUnits();
		FEvsUnitSpawnParams Caster = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, CastIndex);
		Caster.Attack = 40.f;
		Caster.SpellPower = 1.f;
		Caster.SpellRadiusCm = 300.f;
		Caster.SpellRangeCm = 1500.f;
		Caster.SpellCooldownSec = 0.5f;
		Caster.SpeedCm = 0.f;
		Caster.MaxMp = MaxMp;
		Caster.SpellMpCost = Cost;
		const int32 CasterId = Units->SpawnUnit(Caster);
		FEvsUnitSpawnParams Dummy = EvsAcc::Unit(EEvsTeam::Enemy, CentreDist, 0.0, IdleIndex);
		Dummy.MaxHp = 100000.f;
		Units->SpawnUnit(Dummy);
		const int32 Before = Units->SpellCastCount;
		World.Tick(60 * 4);
		FRun Result;
		Result.Casts = Units->SpellCastCount - Before;
		float MaxOut = 0.f;
		Result.bHasMp = Units->GetUnitMp(CasterId, Result.Mp, MaxOut);
		return Result;
	};

	// (1) 最後の 1 回分の MP。MP が 1 回分ちょうどなら唱えられ、使い切る。足りなければ唱えず、MP は減らない。
	const FRun Two = Run(8.f, 4.f, 1000.0);
	TestTrue(TEXT("(1) MP 8・1 回 4 なら 2 回唱え、MP は 0 になる"), Two.Casts == 2 && Two.Mp == 0.f);
	const FRun Exact = Run(4.f, 4.f, 1000.0);
	TestTrue(TEXT("(1) MP が 1 回分ちょうど（4・4）なら、最後の 1 回を唱えられる（MP は 0）"), Exact.Casts == 1 && Exact.Mp == 0.f);
	const FRun Short = Run(3.f, 4.f, 1000.0);
	TestTrue(TEXT("(1) MP が 1 回分に足りない（3・4）なら唱えず、MP は減らない"), Short.Casts == 0 && Short.Mp == 3.f);
	const FRun NoMp = Run(0.f, 4.f, 1000.0);
	TestTrue(TEXT("(1) MP を持たない人（最大 0）は MP に関係なく、待ち時間ごとに唱える"), NoMp.Casts >= 3 && !NoMp.bHasMp);

	// (2) 魔法の射程の境目（体の端から端まで 15m）。届かないときは唱えず、MP も使わない。
	const FRun Edge = Run(40.f, 4.f, 1580.0);
	TestTrue(FString::Printf(TEXT("(2) 体の端から端まで 15m ちょうどの的へ唱えられ、唱えた回数ぶんだけ MP が減る（%d 回・MP %.0f）"), Edge.Casts, Edge.Mp), Edge.Casts >= 1 && Edge.Mp == 40.f - 4.f * Edge.Casts);
	const FRun Beyond = Run(40.f, 4.f, 1581.0);
	TestTrue(TEXT("(2) 1cm 遠い的へは唱えず、MP も減らない"), Beyond.Casts == 0 && Beyond.Mp == 40.f);

	// (3) 消費は唱えた（玉を撃った）時点で確定し、玉が着く前に標的が消えても返らない（07.04.01.01「資源返却」の現状）。
	Units->DespawnAllUnits();
	FEvsUnitSpawnParams Caster = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, CastIndex);
	Caster.Attack = 40.f;
	Caster.SpellPower = 1.f;
	Caster.SpellRangeCm = 1500.f;
	Caster.SpellCooldownSec = 30.f;
	Caster.SpeedCm = 0.f;
	Caster.MaxMp = 8.f;
	Caster.SpellMpCost = 4.f;
	const int32 CasterId = Units->SpawnUnit(Caster);
	FEvsUnitSpawnParams Dummy = EvsAcc::Unit(EEvsTeam::Enemy, 1000.0, 0.0, IdleIndex);
	Dummy.MaxHp = 100000.f;
	const int32 DummyId = Units->SpawnUnit(Dummy);
	for (int32 Frame = 0; Frame < 60 * 3 && Units->Projectiles.Num() == 0; ++Frame)
	{
		World.Tick(1);
	}
	TestTrue(TEXT("(3) 玉が飛んでいる"), Units->Projectiles.Num() == 1);
	TestTrue(TEXT("(3) 標的を消せる"), Units->DespawnUnit(DummyId));
	World.Tick(60 * 3);
	float Mp = 0.f;
	float MaxMp = 0.f;
	Units->GetUnitMp(CasterId, Mp, MaxMp);
	TestEqual(TEXT("(3) 標的が消えても、使った MP は返らない（8 − 4 = 4）"), Mp, 4.f);
	TestTrue(TEXT("(3) 玉は残らない"), Units->Projectiles.Num() == 0 && Units->AreaAttacks.Num() == 0 && Units->DamageRequests.Num() == 0);
	Units->DespawnAllUnits();
	return true;
}

// 07.04.02.01 着弾地点と移動した敵・07.04.04.01 のメタ系（半径 12m に 1 発）。
// 範囲は玉の着いた所を中心に、水平の距離で「半径 ＋ 相手の体の半径」まで。味方（術者と同じ陣営）には当たらない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAccMagicAreaTest, "Evs.Mass.MagicArea.Acceptance", EvsRmFlags)
bool FEvsAccMagicAreaTest::RunTest(const FString& Parameters)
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
	const int32 CastIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_area_cast"), EEvsAction::CastSpell));
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_area_idle"), EEvsAction::HoldPosition));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), CastIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}

	// (1) 範囲の境目（半径 4m）。攻撃 40・守り 0・威力 1 の被害は 36〜44。範囲の端（ちょうど 4m ＋ 体の半径 40cm）は当たり、1cm 外は当たらない。
	// 玉の着いた所にいる術者側の味方には当たらない（友軍への被害は無い）。
	for (const EEvsTeam CasterTeam : { EEvsTeam::Ally, EEvsTeam::Enemy })
	{
		const TCHAR* Label = CasterTeam == EEvsTeam::Ally ? TEXT("味方の術者") : TEXT("敵の術者");
		const FRmAreaResult Small = RmRunArea(World, *Units, CastIndex, IdleIndex, CasterTeam, 400.f, 1000.0);
		TestEqual(FString::Printf(TEXT("(1) %s：魔法は 1 回だけ"), Label), Small.Casts, 1);
		TestTrue(FString::Printf(TEXT("(1) %s：着いた所の相手は被害を受ける（%.0f）"), Label, Small.Center), EvsAcc::InRange(Small.Center, 36.f, 44.f));
		TestTrue(FString::Printf(TEXT("(1) %s：範囲の端（4m ＋ 40cm）の相手も被害を受ける（%.0f）"), Label, Small.Inside), EvsAcc::InRange(Small.Inside, 36.f, 44.f));
		TestEqual(FString::Printf(TEXT("(1) %s：1cm 外の相手は被害を受けない"), Label), Small.Outside, 0.f);
		TestEqual(FString::Printf(TEXT("(1) %s：着いた所にいる術者と同じ陣営の人は被害を受けない"), Label), Small.Friend, 0.f);
	}

	// (2) メタ系（半径 12m）：1 発で範囲の相手すべてに 1 度ずつ当たり、連発しない（待ち時間の間）。境目は半径 12m ＋ 40cm。
	const FRmAreaResult Wide = RmRunArea(World, *Units, CastIndex, IdleIndex, EEvsTeam::Ally, 1200.f, 1500.0);
	TestEqual(TEXT("(2) 半径 12m：魔法は 1 回だけ"), Wide.Casts, 1);
	const int32 CastsAfterFirst = Units->SpellCastCount;
	World.Tick(60 * 3);
	TestEqual(TEXT("(2) 半径 12m：待ち時間（30 秒）の間は連発しない"), Units->SpellCastCount, CastsAfterFirst);
	TestTrue(FString::Printf(TEXT("(2) 半径 12m：中心の相手は 1 度だけ当たる（%.0f）"), Wide.Center), EvsAcc::InRange(Wide.Center, 36.f, 44.f));
	TestTrue(FString::Printf(TEXT("(2) 半径 12m：12m ＋ 40cm の相手は当たる（%.0f）"), Wide.Inside), EvsAcc::InRange(Wide.Inside, 36.f, 44.f));
	TestEqual(TEXT("(2) 半径 12m：1cm 外の相手は当たらない"), Wide.Outside, 0.f);

	// (3) 移動した敵：玉は撃った時の相手の位置（狙った所）へ飛び、途中で相手が動いても追わない。着いた所の範囲が当たる。
	// 標的を遠くへ動かし、遠くにいた別の敵を狙った所へ動かす。被害を受けるのは、狙った所に来た敵だけ。
	Units->DespawnAllUnits();
	Units->SpawnUnit(RmCaster(EEvsTeam::Ally, CastIndex, 400.f));
	FEvsUnitSpawnParams TargetParams = EvsAcc::Unit(EEvsTeam::Enemy, 1000.0, 0.0, IdleIndex);
	TargetParams.MaxHp = 1000.f;
	const int32 TargetId = Units->SpawnUnit(TargetParams);
	FEvsUnitSpawnParams BystanderParams = EvsAcc::Unit(EEvsTeam::Enemy, 1000.0, 1500.0, IdleIndex);
	BystanderParams.MaxHp = 1000.f;
	const int32 BystanderId = Units->SpawnUnit(BystanderParams);
	for (int32 Frame = 0; Frame < 60 * 3 && Units->Projectiles.Num() == 0; ++Frame)
	{
		World.Tick(1);
	}
	if (TestEqual(TEXT("(3) 魔法の玉が飛んでいる"), Units->Projectiles.Num(), 1))
	{
		TestTrue(TEXT("(3) 玉は撃った時の標的の足元を狙っている"), FVector::DistXY(Units->Projectiles[0].AimPoint, FVector(1000.0, 0.0, 0.0)) < 1.0);
		Units->SetUnitLocation(TargetId, FVector(1000.0, 2800.0, 0.0));
		Units->SetUnitLocation(BystanderId, FVector(1000.0, 0.0, 0.0));
		World.Tick(3);
		if (Units->Projectiles.Num() == 1)
		{
			TestTrue(TEXT("(3) 標的が動いても、玉の狙う所は変わらない（追わない）"), FVector::DistXY(Units->Projectiles[0].AimPoint, FVector(1000.0, 0.0, 0.0)) < 1.0);
		}
	}
	for (int32 Wait = 0; Wait < 60 * 3 && Units->Projectiles.Num() > 0; ++Wait)
	{
		World.Tick(1);
	}
	World.Tick(2);
	TestTrue(FString::Printf(TEXT("(3) 狙った所に来た敵に当たる（%.0f）"), EvsAcc::HpLost(*Units, BystanderId)), EvsAcc::InRange(EvsAcc::HpLost(*Units, BystanderId), 36.f, 44.f));
	TestEqual(TEXT("(3) 標的だった敵は、動いて範囲を出たので当たらない"), EvsAcc::HpLost(*Units, TargetId), 0.f);

	// (4) 標的が玉の着く前に消えても、玉は消えない（矢だけが消える。DEC-197）。着いた所の範囲にいる敵に当たる。
	Units->DespawnAllUnits();
	Units->SpawnUnit(RmCaster(EEvsTeam::Ally, CastIndex, 400.f));
	FEvsUnitSpawnParams GoneParams = EvsAcc::Unit(EEvsTeam::Enemy, 1000.0, 0.0, IdleIndex);
	GoneParams.MaxHp = 1000.f;
	const int32 GoneId = Units->SpawnUnit(GoneParams);
	FEvsUnitSpawnParams NearbyParams = EvsAcc::Unit(EEvsTeam::Enemy, 1120.0, 0.0, IdleIndex);
	NearbyParams.MaxHp = 1000.f;
	const int32 NearbyId = Units->SpawnUnit(NearbyParams);
	for (int32 Frame = 0; Frame < 60 * 3 && Units->Projectiles.Num() == 0; ++Frame)
	{
		World.Tick(1);
	}
	TestTrue(TEXT("(4) 標的を消せる"), Units->DespawnUnit(GoneId));
	World.Tick(1);
	TestEqual(TEXT("(4) 標的が消えても、魔法の玉は飛び続ける"), Units->Projectiles.Num(), 1);
	for (int32 Wait = 0; Wait < 60 * 3 && Units->Projectiles.Num() > 0; ++Wait)
	{
		World.Tick(1);
	}
	World.Tick(2);
	TestTrue(FString::Printf(TEXT("(4) 玉は着いた所の範囲にいた別の敵に当たる（%.0f）"), EvsAcc::HpLost(*Units, NearbyId)), EvsAcc::InRange(EvsAcc::HpLost(*Units, NearbyId), 36.f, 44.f));
	TestTrue(TEXT("(4) 着いた玉は消える。弾も被害の要求も残らない"), Units->Projectiles.Num() == 0 && Units->AreaAttacks.Num() == 0 && Units->DamageRequests.Num() == 0);
	Units->DespawnAllUnits();
	return true;
}

// 07.04.03.01 同時に巻き込む対象・07.04.04.01 水の属性。属性ごとの受ける被害の倍率（耐性）。
// 耐性の欄があるのは火と氷だけ。水・雷・属性なしは、耐性の欄に関係なく倍率 1（水への耐性の欄はまだ無い。DEC-229 の (8)）。
// 同じ範囲に、普通の人・火に半分の人・氷に半分の人・火を完全に防ぐ人（倍率 0）を置いて、同じ魔法を 1 回当てる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAccMagicElementTest, "Evs.Mass.MagicElement.Acceptance", EvsRmFlags)
bool FEvsAccMagicElementTest::RunTest(const FString& Parameters)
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
	const int32 CastIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_element_cast"), EEvsAction::CastSpell));
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_element_idle"), EEvsAction::HoldPosition));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), CastIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}
	enum class EExpect : uint8 { Full, Half, Zero };
	struct FElementCase
	{
		EEvsElement Element;
		const TCHAR* Name;
		EExpect Normal, FireHalf, IceHalf, FireImmune;
	};
	const FElementCase Cases[] = {
		{ EEvsElement::Fire, TEXT("火"), EExpect::Full, EExpect::Half, EExpect::Full, EExpect::Zero },
		{ EEvsElement::Ice, TEXT("氷"), EExpect::Full, EExpect::Full, EExpect::Half, EExpect::Full },
		{ EEvsElement::Water, TEXT("水"), EExpect::Full, EExpect::Full, EExpect::Full, EExpect::Full },
		{ EEvsElement::Lightning, TEXT("雷"), EExpect::Full, EExpect::Full, EExpect::Full, EExpect::Full },
		{ EEvsElement::None, TEXT("属性なし"), EExpect::Full, EExpect::Full, EExpect::Full, EExpect::Full },
	};
	for (const FElementCase& Case : Cases)
	{
		Units->DespawnAllUnits();
		FEvsUnitSpawnParams Caster = RmCaster(EEvsTeam::Ally, CastIndex, 400.f);
		Caster.SpellElement = Case.Element;
		Caster.SpellStatus = EEvsStatusKind::Poison;	// 被害が通った人だけが毒になる（耐性で被害が 0 の人はならない）
		Caster.SpellStatusSec = 4.f;
		Caster.SpellStatusMagnitude = 1.f;
		Units->SpawnUnit(Caster);
		auto Target = [&](double Y, float ResistFire, float ResistIce)
		{
			FEvsUnitSpawnParams Params = EvsAcc::Unit(EEvsTeam::Enemy, 1000.0, Y, IdleIndex);
			Params.MaxHp = 1000.f;
			Params.ResistFire = ResistFire;
			Params.ResistIce = ResistIce;
			return Units->SpawnUnit(Params);
		};
		const int32 NormalId = Target(0.0, 1.f, 1.f);
		const int32 FireHalfId = Target(150.0, 0.5f, 1.f);
		const int32 IceHalfId = Target(-150.0, 1.f, 0.5f);
		const int32 FireImmuneId = Target(300.0, 0.f, 1.f);
		const int32 Before = Units->SpellCastCount;
		RmRunUntilLanded(World, *Units, Before);
		TestEqual(FString::Printf(TEXT("%s：魔法は 1 回だけ"), Case.Name), Units->SpellCastCount - Before, 1);
		auto Check = [&](const TCHAR* Who, int32 UnitId, EExpect Expect)
		{
			const float Lost = EvsAcc::HpLost(*Units, UnitId);
			// 攻撃 40・守り 0・威力 1。ゆらぎ 0.9〜1.1 で、全部は 36〜44、半分は 18〜22。
			const bool bOk = Expect == EExpect::Full ? EvsAcc::InRange(Lost, 36.f, 44.f) : (Expect == EExpect::Half ? EvsAcc::InRange(Lost, 18.f, 22.f) : Lost == 0.f);
			TestTrue(FString::Printf(TEXT("%s の魔法：%s の被害は%s（%.0f）"), Case.Name, Who, Expect == EExpect::Full ? TEXT("そのまま 36〜44") : (Expect == EExpect::Half ? TEXT("半分の 18〜22") : TEXT("0")), Lost), bOk);
			TestEqual(FString::Printf(TEXT("%s の魔法：%s が毒になるのは、被害を受けたときだけ"), Case.Name, Who), Units->GetUnitPoisonLevel(UnitId), Expect == EExpect::Zero ? 0 : 1);
		};
		Check(TEXT("普通の人"), NormalId, Case.Normal);
		Check(TEXT("火に半分の人"), FireHalfId, Case.FireHalf);
		Check(TEXT("氷に半分の人"), IceHalfId, Case.IceHalf);
		Check(TEXT("火を完全に防ぐ人（倍率 0）"), FireImmuneId, Case.FireImmune);
	}
	Units->DespawnAllUnits();
	return true;
}

// 07.09 妨害（ストップ。DEC-209・210・218）。「抵抗は無い」（採らない）ことと、制限が禁止した動作だけに及ぶことを確かめる。
// 無敵に効かない・重ねがけしない・自然に切れる・攻撃で解けないは、既存の Evs.Mass.Sim.StopSpell・StopAlreadyStopped が確かめている。
// DEC-210 の本文は半径 3m と書くが、いまの実装の既定は 12m（DEC-218。敵すべての代わり）。ここでは試験用の半径 3m の魔法で境目を見る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAccDisruptTest, "Evs.Mass.Disrupt.Acceptance", EvsRmFlags)
bool FEvsAccDisruptTest::RunTest(const FString& Parameters)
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
	const int32 CastIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_disrupt_cast"), EEvsAction::CastSpell));
	const int32 AttackIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_disrupt_attack"), EEvsAction::AttackNearest));
	const int32 HealIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_disrupt_heal"), EEvsAction::HealWeakestAlly));
	const int32 FollowIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_disrupt_follow"), EEvsAction::FollowLeader));
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("acc_disrupt_idle"), EEvsAction::HoldPosition));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), CastIndex != INDEX_NONE && AttackIndex != INDEX_NONE && HealIndex != INDEX_NONE && FollowIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}

	// (1) ストップの範囲（半径 3m）と、抵抗が無いこと。神官（被害の無いストップだけ。動かない）が 10m 先の敵へ唱える。
	// 速さが極端に高い敵にも、毎回かかる（速さで外れるのは近接・矢・体当たりだけで、魔法は外れない）。
	FEvsUnitSpawnParams Priest = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, CastIndex);
	Priest.SpeedCm = 0.f;
	Priest.SpellPower = 0.f;
	Priest.SpellRadiusCm = 300.f;
	Priest.SpellRangeCm = 1500.f;
	Priest.SpellCooldownSec = 30.f;
	Priest.SpellStatus = EEvsStatusKind::Stop;
	Priest.SpellStatusSec = 5.f;
	Units->SpawnUnit(Priest);
	auto Dummy = [&](double Y, float Agility)
	{
		FEvsUnitSpawnParams Params = EvsAcc::Unit(EEvsTeam::Enemy, 1000.0, Y, IdleIndex);
		Params.MaxHp = 1000.f;
		Params.Agility = Agility;
		return Units->SpawnUnit(Params);
	};
	const int32 CenterId = Dummy(0.0, 0.f);
	const int32 SwiftId = Dummy(150.0, 1000.f);	// 速さ 1000（防ぐ・避ける確率が上限に張り付く値）
	const int32 EdgeId = Dummy(340.0, 0.f);		// 範囲の端（3m ＋ 体の半径 40cm）
	const int32 OutId = Dummy(-341.0, 0.f);		// 1cm 外
	const int32 DodgesBefore = Units->DodgeCount;
	RmRunUntilLanded(World, *Units, 0);
	float Remaining = 0.f;
	TestEqual(TEXT("(1) ストップは 1 回唱えた"), Units->SpellCastCount, 1);
	TestTrue(TEXT("(1) 着いた所の敵は止まった"), Units->GetUnitStatus(CenterId, EEvsStatusKind::Stop, Remaining));
	TestTrue(TEXT("(1) 速さが極端に高い敵も止まる（抵抗は無い）"), Units->GetUnitStatus(SwiftId, EEvsStatusKind::Stop, Remaining));
	TestEqual(TEXT("(1) よけた回数は増えない（魔法は速さで外れない）"), Units->DodgeCount, DodgesBefore);
	TestTrue(TEXT("(1) 範囲の端（3m ＋ 40cm）の敵も止まる"), Units->GetUnitStatus(EdgeId, EEvsStatusKind::Stop, Remaining));
	TestFalse(TEXT("(1) 1cm 外の敵は止まらない（範囲の外へ広がらない）"), Units->GetUnitStatus(OutId, EEvsStatusKind::Stop, Remaining));
	TestEqual(TEXT("(1) 止まった敵の歩く速さは 0"), Units->GetUnitSpeedScale(CenterId), 0.f);
	TestEqual(TEXT("(1) 範囲の外の敵の歩く速さは変わらない"), Units->GetUnitSpeedScale(OutId), 1.f);
	TestEqual(TEXT("(1) 止まった敵の状態の表示は「ストップ」"), Units->GetUnitStatusText(CenterId), FString(TEXT("ストップ")));
	TestEqual(TEXT("(1) ストップは被害を与えない"), EvsAcc::HpLost(*Units, CenterId), 0.f);
	World.Tick(60 * 6);
	TestFalse(TEXT("(1) 5 秒が過ぎると、全員のストップが解ける"), Units->GetUnitStatus(CenterId, EEvsStatusKind::Stop, Remaining) || Units->GetUnitStatus(SwiftId, EEvsStatusKind::Stop, Remaining) || Units->GetUnitStatus(EdgeId, EEvsStatusKind::Stop, Remaining));
	TestTrue(TEXT("(1) 解けた後に、歩く速さの制限・状態の表示が残らない"), Units->GetUnitSpeedScale(CenterId) == 1.f && Units->GetUnitStatusText(CenterId).IsEmpty());
	Units->DespawnAllUnits();

	// (2) 制限は止められた人の動作（移動・攻撃・支援・魔法）だけに及び、解ければ元に戻る。4 つの組を、互いに気づく距離（30m）の外へ離して置く。
	// どの組でも、ストップを 1.5 秒かける。1.0 秒の時点では何もせず、2.5 秒の時点では動いている。
	Units->SetLeaderLocation(FVector(-3000.0, 0.0, 0.0));
	const int32 MoverId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, FollowIndex));
	const int32 AttackerId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Ally, 0.0, 20000.0, AttackIndex));
	FEvsUnitSpawnParams Punching = EvsAcc::Unit(EEvsTeam::Enemy, 200.0, 20000.0, IdleIndex);
	Punching.MaxHp = 100000.f;
	const int32 PunchingId = Units->SpawnUnit(Punching);
	FEvsUnitSpawnParams Healer = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 40000.0, HealIndex);
	Healer.HealPower = 5.f;
	Healer.SpeedCm = 0.f;
	const int32 HealerId = Units->SpawnUnit(Healer);
	FEvsUnitSpawnParams Hurt = EvsAcc::Unit(EEvsTeam::Ally, 180.0, 40000.0, IdleIndex);
	Hurt.MaxHp = 100000.f;
	Hurt.Hp = 1000.f;
	const int32 HurtId = Units->SpawnUnit(Hurt);
	FEvsUnitSpawnParams Mage = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 60000.0, CastIndex);
	Mage.Attack = 40.f;
	Mage.SpellPower = 1.f;
	Mage.SpellRangeCm = 1500.f;
	Mage.SpellCooldownSec = 0.5f;
	Mage.SpeedCm = 0.f;
	Mage.MaxMp = 10.f;
	Mage.SpellMpCost = 4.f;
	const int32 MageId = Units->SpawnUnit(Mage);
	FEvsUnitSpawnParams Post = EvsAcc::Unit(EEvsTeam::Enemy, 800.0, 60000.0, IdleIndex);
	Post.MaxHp = 100000.f;
	Units->SpawnUnit(Post);
	for (const int32 UnitId : { MoverId, AttackerId, HealerId, MageId })
	{
		TestTrue(TEXT("(2) ストップをかけられる"), Units->AddUnitStatus(UnitId, EEvsStatusKind::Stop, 1.5f, 0.f));
	}
	const int32 CastsBefore = Units->SpellCastCount;
	const int32 HealsBefore = Units->HealCount;
	World.Tick(60);
	TestTrue(FString::Printf(TEXT("(2) 止められた追従する人は動かない（%.0fcm）"), FVector::Dist2D(EvsAcc::LocationOf(*Units, MoverId), FVector::ZeroVector)), FVector::Dist2D(EvsAcc::LocationOf(*Units, MoverId), FVector::ZeroVector) < 1.0);
	TestEqual(TEXT("(2) 止められた近接の人は殴らない"), EvsAcc::HpLost(*Units, PunchingId), 0.f);
	TestEqual(TEXT("(2) 止められた回復役は回復しない"), Units->HealCount, HealsBefore);
	TestEqual(TEXT("(2) 止められた魔導師は唱えず、MP も減らない"), Units->SpellCastCount, CastsBefore);
	float Mp = 0.f;
	float MaxMp = 0.f;
	Units->GetUnitMp(MageId, Mp, MaxMp);
	TestEqual(TEXT("(2) 止められた魔導師の MP は満タンのまま"), Mp, 10.f);
	World.Tick(90);
	TestTrue(FString::Printf(TEXT("(2) 解けた追従する人は、また動く（x %.0f）"), EvsAcc::LocationOf(*Units, MoverId).X), EvsAcc::LocationOf(*Units, MoverId).X < -200.0);
	TestTrue(FString::Printf(TEXT("(2) 解けた近接の人は、また殴る（被害 %.0f）"), EvsAcc::HpLost(*Units, PunchingId)), EvsAcc::HpLost(*Units, PunchingId) > 0.f);
	TestTrue(TEXT("(2) 解けた回復役は、また回復する"), Units->HealCount > HealsBefore && EvsAcc::HpOf(*Units, HurtId) > 1000.f);
	TestTrue(TEXT("(2) 解けた魔導師は、また唱え、MP が減る"), Units->SpellCastCount > CastsBefore);
	Units->GetUnitMp(MageId, Mp, MaxMp);
	TestTrue(FString::Printf(TEXT("(2) 解けた魔導師の MP が減った（%.0f）"), Mp), Mp < 10.f);
	TestTrue(TEXT("(2) 解けた後に、ストップの表示が残らない"), Units->GetUnitStatusText(MoverId).IsEmpty() && Units->GetUnitStatusText(AttackerId).IsEmpty());
	Units->DespawnAllUnits();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
