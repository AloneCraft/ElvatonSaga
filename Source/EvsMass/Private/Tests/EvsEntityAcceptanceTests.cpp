// 人物の実体（MassEntity。仕様書 19.02）の受入の試験。
// 19.02.02「データの受け渡し」の受入条件案のうち、いまの実装（人物ID・単位の番号・Entity の取っ手の三層）で外から確かめられるものを確かめる。
//   (1) 作り直しで Entity の取っ手が変わっても、人物ID で元の人物へ戻る。
//   (2) 作り直し・消失をまたいだ古い結果（前の取っ手を指した被害・回復・矢・古い単位の番号）を受け付けない。
//   (3) 同じ行動プログラムを使う複数の人物の途中の状態が、混ざらない。
// 画面なし（素のゲーム用ワールドで人物の処理だけを動かす）。名前は Evs.Mass.Entity.Acceptance.*。
#include "EvsAcceptanceCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsEntFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 名簿の人（人物ID を持つ味方）。体力・能力・速さ・MP を人ごとに変えて、取り違えを見つけやすくする。
	FEvsUnitSpawnParams EntPerson(int32 PersonId, double X, int32 Program, float MaxHp, float Hp, float Attack, float Defense, float Agility, float MaxMp)
	{
		FEvsUnitSpawnParams Params = EvsAcc::Unit(EEvsTeam::Ally, X, 0.0, Program);
		Params.PersonId = PersonId;
		Params.SpeedCm = 0.f;
		Params.MaxHp = MaxHp;
		Params.Hp = Hp;
		Params.Attack = Attack;
		Params.Defense = Defense;
		Params.Agility = Agility;
		Params.MaxMp = MaxMp;
		return Params;
	}

	// 固定の被害の要求（たまと同じ。ゆらぎも速さの外れも無く、Attack がそのまま被害になる）。
	FEvsDamageRequest EntFixedHit(const FMassEntityHandle& Target, float Attack)
	{
		FEvsDamageRequest Request;
		Request.Target = Target;
		Request.Input.Attack = Attack;
		Request.bFixedDamage = true;
		Request.AttackerAgility = -1.f;
		return Request;
	}
}

// 19.02.02.01「保存読込で実行時ハンドルが変わっても、同じ人物IDの進行・装備へ正しく復元できる」。
// ゲームの決まりごとの側は、名簿（人物ID → 進行・装備）から人物を作り直し、人物ID で結び直す。その土台を確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEntResolveTest, "Evs.Mass.Entity.Acceptance.ResolveByPersonId", EvsEntFlags)
bool FEvsEntResolveTest::RunTest(const FString& Parameters)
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
	const int32 IdleA = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("ent_idle_a"), EEvsAction::HoldPosition));
	const int32 IdleB = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("ent_idle_b"), EEvsAction::AttackNearest));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), IdleA != INDEX_NONE && IdleB != INDEX_NONE && IdleA != IdleB))
	{
		return false;
	}
	constexpr int32 PersonA = 101;
	constexpr int32 PersonB = 102;

	// 保存する前の世界：人物A・人物B・敵（人物ID 0）。能力・体力・MP・行動プログラムを人ごとに違えておく。
	FEvsUnitSpawnParams ParamsA = EntPerson(PersonA, 0.0, IdleA, 150.f, 60.f, 22.f, 5.f, 7.f, 30.f);
	ParamsA.MeleeAttack = 12.f;
	ParamsA.bGazeProof = true;
	FEvsUnitSpawnParams ParamsB = EntPerson(PersonB, 200.0, IdleB, 90.f, 90.f, 9.f, 1.f, 2.f, 0.f);
	FEvsUnitSpawnParams ParamsEnemy = EvsAcc::Unit(EEvsTeam::Enemy, 50000.0, 0.0, IdleA);
	ParamsEnemy.SpeedCm = 0.f;

	const int32 OldA = Units->SpawnUnit(ParamsA);
	const int32 OldB = Units->SpawnUnit(ParamsB);
	const int32 OldEnemy = Units->SpawnUnit(ParamsEnemy);
	if (!TestTrue(TEXT("人物を生成できる"), OldA != 0 && OldB != 0 && OldEnemy != 0))
	{
		return false;
	}
	TestEqual(TEXT("人物ID から単位を引ける（人物A）"), Units->FindUnitByPersonId(PersonA), OldA);
	TestEqual(TEXT("人物ID から単位を引ける（人物B）"), Units->FindUnitByPersonId(PersonB), OldB);
	TestEqual(TEXT("人物ID 0（敵・名簿にいない人）は引けない"), Units->FindUnitByPersonId(0), 0);
	TestEqual(TEXT("ワールドにいない人物ID は引けない"), Units->FindUnitByPersonId(999), 0);
	TestEqual(TEXT("単位から人物ID を引ける"), Units->GetUnitPersonId(OldA), PersonA);

	// 遊んで、人物Aの状態が変わる（体力・MP）。保存の代わりに、その値を控える。
	Units->SetUnitHealth(OldA, 41.f);
	Units->SetUnitMp(OldA, 12.f);
	World.Tick(10);
	float SavedHp = 0.f, SavedMaxHp = 0.f, SavedMp = 0.f, SavedMaxMp = 0.f;
	Units->GetUnitHealth(OldA, SavedHp, SavedMaxHp);
	Units->GetUnitMp(OldA, SavedMp, SavedMaxMp);
	TestEqual(TEXT("控えた体力は遊んだ結果（41）"), SavedHp, 41.f);
	TestEqual(TEXT("控えた MP は遊んだ結果（12）"), SavedMp, 12.f);
	FMassEntityHandle OldHandleA, OldHandleB;
	TestTrue(TEXT("作り直す前の取っ手を取れる"), Units->GetUnitEntityHandle(OldA, OldHandleA) && Units->GetUnitEntityHandle(OldB, OldHandleB));
	TestTrue(TEXT("人物Aと人物Bの取っ手は別"), OldHandleA != OldHandleB);

	// 作り直し：全員を消し、順番を変えて（人物B・敵・人物A）作る。保存した状態から、同じ人物ID で。
	Units->DespawnAllUnits();
	TestEqual(TEXT("消したあとは、人物ID から引けない"), Units->FindUnitByPersonId(PersonA), 0);
	FEvsUnitSpawnParams RestoredA = ParamsA;
	RestoredA.Hp = SavedHp;	// 保存した体力。MP は生成の指定に無いので、下で結び直してから戻す
	const int32 NewB = Units->SpawnUnit(ParamsB);
	const int32 NewEnemy = Units->SpawnUnit(ParamsEnemy);
	const int32 NewA = Units->SpawnUnit(RestoredA);
	if (!TestTrue(TEXT("人物を作り直せる"), NewA != 0 && NewB != 0 && NewEnemy != 0))
	{
		return false;
	}
	TestTrue(TEXT("単位の番号は作り直すたびに新しくなる（古い番号を使い回さない）"), NewA != OldA && NewA != OldB && NewB != OldA && NewB != OldB && NewEnemy != OldEnemy);

	// 人物ID で新しい単位へ結び直せる。結び直した単位が、その人物本人である。
	const int32 ResolvedA = Units->FindUnitByPersonId(PersonA);
	const int32 ResolvedB = Units->FindUnitByPersonId(PersonB);
	TestEqual(TEXT("作り直しのあとも、人物ID で人物Aへ戻る"), ResolvedA, NewA);
	TestEqual(TEXT("作り直しのあとも、人物ID で人物Bへ戻る（作った順が変わっても取り違えない）"), ResolvedB, NewB);
	if (ResolvedA == 0 || ResolvedB == 0)
	{
		return false;
	}
	TestEqual(TEXT("結び直した単位の人物ID は人物A"), Units->GetUnitPersonId(ResolvedA), PersonA);
	TestEqual(TEXT("結び直した単位の人物ID は人物B"), Units->GetUnitPersonId(ResolvedB), PersonB);
	FMassEntityHandle NewHandleA, NewHandleB;
	TestTrue(TEXT("作り直したあとの取っ手を取れる"), Units->GetUnitEntityHandle(ResolvedA, NewHandleA) && Units->GetUnitEntityHandle(ResolvedB, NewHandleB));
	TestTrue(TEXT("人物Aの取っ手は作り直しで変わる（人物ID は変わらない）"), NewHandleA != OldHandleA);
	TestTrue(TEXT("人物Bの取っ手も変わる"), NewHandleB != OldHandleB);

	// 古い番号・古い取っ手では、何も引けない（新しい人物へ誤って届かない）。
	TestEqual(TEXT("古い単位の番号から人物ID は引けない"), Units->GetUnitPersonId(OldA), 0);
	float Hp = 0.f, MaxHp = 0.f;
	TestFalse(TEXT("古い単位の番号から体力は読めない"), Units->GetUnitHealth(OldA, Hp, MaxHp));
	FMassEntityHandle Ignored;
	TestFalse(TEXT("古い単位の番号から取っ手は引けない"), Units->GetUnitEntityHandle(OldA, Ignored));
	TestFalse(TEXT("古い単位の番号へ体力を書き込めない"), Units->SetUnitHealth(OldA, 1.f));

	// 進行・装備・状態が元の人物へ戻る：人物Aには人物Aの値、人物Bには人物Bの値。
	float MaxHpA = 0.f, AttackA = 0.f, DefenseA = 0.f;
	TestTrue(TEXT("人物Aの能力を読める"), Units->GetUnitCombatStats(ResolvedA, MaxHpA, AttackA, DefenseA));
	TestEqual(TEXT("人物Aの最大体力が戻る"), MaxHpA, 150.f);
	TestEqual(TEXT("人物Aの攻撃が戻る"), AttackA, 22.f);
	TestEqual(TEXT("人物Aの防御が戻る"), DefenseA, 5.f);
	TestEqual(TEXT("人物Aの体力が控えた値で戻る"), EvsAcc::HpOf(*Units, ResolvedA), SavedHp);
	TestEqual(TEXT("人物Aの速さが戻る"), Units->GetUnitAgility(ResolvedA), 7.f);
	TestTrue(TEXT("人物Aの即死よけが戻る"), Units->GetUnitGazeProof(ResolvedA));
	float Range = 0.f, Melee = 0.f, MeleeRange = 0.f;
	TestTrue(TEXT("人物Aの攻撃の形を読める"), Units->GetUnitAttackModes(ResolvedA, Range, Melee, MeleeRange));
	TestEqual(TEXT("人物Aの近くの攻撃（剣）が戻る"), Melee, 12.f);
	TestEqual(TEXT("人物Aの行動プログラムが戻る"), Units->GetUnitProgram(ResolvedA), IdleA);
	float MaxHpB = 0.f, AttackB = 0.f, DefenseB = 0.f;
	TestTrue(TEXT("人物Bの能力を読める"), Units->GetUnitCombatStats(ResolvedB, MaxHpB, AttackB, DefenseB));
	TestEqual(TEXT("人物Bの最大体力は人物Aの値に引きずられない"), MaxHpB, 90.f);
	TestEqual(TEXT("人物Bの攻撃は人物Bの値"), AttackB, 9.f);
	TestFalse(TEXT("人物Bの即死よけは無いまま"), Units->GetUnitGazeProof(ResolvedB));
	TestEqual(TEXT("人物Bの行動プログラムは人物Bのもの"), Units->GetUnitProgram(ResolvedB), IdleB);

	// MP などの状態は、結び直した単位へ戻せる。人物Bは MP を持たないままで、Aの値は入らない。
	TestTrue(TEXT("結び直した人物Aへ MP を戻せる"), Units->SetUnitMp(ResolvedA, SavedMp));
	float MpA = 0.f, MaxMpA = 0.f, MpB = 0.f, MaxMpB = 0.f;
	TestTrue(TEXT("人物Aの MP を読める"), Units->GetUnitMp(ResolvedA, MpA, MaxMpA));
	TestEqual(TEXT("人物Aの MP が戻る"), MpA, SavedMp);
	TestFalse(TEXT("人物Bは MP を持たない（Aの MP が入らない）"), Units->GetUnitMp(ResolvedB, MpB, MaxMpB));

	// 作り直しのあとに遊んでも、取り違えない（処理を進めても人物ID の結び付きと値が保たれる）。
	World.Tick(30);
	TestEqual(TEXT("30 コマ進めても、人物ID は同じ単位を指す（人物A）"), Units->FindUnitByPersonId(PersonA), NewA);
	TestEqual(TEXT("30 コマ進めても、人物ID は同じ単位を指す（人物B）"), Units->FindUnitByPersonId(PersonB), NewB);
	TestEqual(TEXT("進めても人物Aの体力は変わらない（敵は遠い）"), EvsAcc::HpOf(*Units, NewA), SavedHp);

	// 1 人だけ消して作り直す：消した人は引けなくなり、残った人の取っ手と単位の番号は変わらない。
	FMassEntityHandle KeptHandleB;
	Units->GetUnitEntityHandle(NewB, KeptHandleB);
	TestTrue(TEXT("人物Aだけを消せる"), Units->DespawnUnit(NewA));
	TestEqual(TEXT("消した人物は人物ID から引けない"), Units->FindUnitByPersonId(PersonA), 0);
	TestEqual(TEXT("残った人物Bは引ける"), Units->FindUnitByPersonId(PersonB), NewB);
	const int32 ReturnedA = Units->SpawnUnit(RestoredA);
	TestTrue(TEXT("戻った人物Aは新しい単位の番号になる"), ReturnedA != 0 && ReturnedA != NewA);
	TestEqual(TEXT("戻った人物Aを人物ID で引ける"), Units->FindUnitByPersonId(PersonA), ReturnedA);
	FMassEntityHandle StillHandleB;
	TestTrue(TEXT("残った人物Bの取っ手を取れる"), Units->GetUnitEntityHandle(NewB, StillHandleB));
	TestTrue(TEXT("ほかの人が出入りしても、人物Bの取っ手は変わらない"), StillHandleB == KeptHandleB);

	Units->DespawnAllUnits();
	return true;
}

// 19.02.02.01「再生成や対象消失を挟んだ古い結果が拒否される」。
// 前の取っ手を指した被害・回復・飛んでいる矢が、消えた人の跡へ作られた新しい人へ当たらない。
// 同じ場所・同じ陣営の新しい人（Entity の番号が再利用されうる）で確かめる。取っ手は番号に作り直しの回数を持つので、番号が同じでも別の人として扱われる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEntStaleResultTest, "Evs.Mass.Entity.Acceptance.StaleResultRejected", EvsEntFlags)
bool FEvsEntStaleResultTest::RunTest(const FString& Parameters)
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
	const int32 Idle = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("ent_stale_idle"), EEvsAction::HoldPosition));
	const int32 Hunter = EvsAcc::Register(*Units, EvsAcc::EnemyWithinOr(TEXT("ent_stale_hunter"), 100000.f, EEvsAction::AttackNearest, EEvsAction::HoldPosition));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), Idle != INDEX_NONE && Hunter != INDEX_NONE))
	{
		return false;
	}
	const FVector Spot(1000.0, 0.0, 0.0);
	auto IdleAt = [&](EEvsTeam Team, float Hp)
	{
		FEvsUnitSpawnParams Params = EvsAcc::Unit(Team, Spot.X, Spot.Y, Idle);
		Params.SpeedCm = 0.f;
		Params.Hp = Hp;
		return Params;
	};
	// 古い取っ手を作る：人物を出し、取っ手を控え、消して、同じ場所へ新しい人を出す。
	auto ReplaceAtSpot = [&](EEvsTeam Team, float NewHp, FMassEntityHandle& OutOldHandle, FMassEntityHandle& OutNewHandle, int32& OutOldId, int32& OutNewId)
	{
		Units->DespawnAllUnits();
		OutOldId = Units->SpawnUnit(IdleAt(Team, -1.f));
		Units->GetUnitEntityHandle(OutOldId, OutOldHandle);
		Units->DespawnUnit(OutOldId);
		OutNewId = Units->SpawnUnit(IdleAt(Team, NewHp));
		Units->GetUnitEntityHandle(OutNewId, OutNewHandle);
	};

	FMassEntityHandle OldHandle, NewHandle;
	int32 OldId = 0, NewId = 0;

	// (1) 古い取っ手を指した被害。同じ場所の新しい人は無傷のまま、要求は片付く。対照として、新しい取っ手を指した被害は通る。
	ReplaceAtSpot(EEvsTeam::Enemy, -1.f, OldHandle, NewHandle, OldId, NewId);
	if (!TestTrue(TEXT("(1) 古い取っ手と新しい取っ手を用意できる"), OldHandle.IsSet() && NewHandle.IsSet() && NewId != 0))
	{
		return false;
	}
	TestTrue(TEXT("(1) 作り直すと取っ手は別のものになる（古い取っ手は新しい人を指さない）"), OldHandle != NewHandle);
	AddInfo(FString::Printf(TEXT("(1) 古い取っ手 index=%d serial=%d、新しい取っ手 index=%d serial=%d（Entity の番号が再利用されたか：%s）"),
		OldHandle.Index, OldHandle.SerialNumber, NewHandle.Index, NewHandle.SerialNumber, OldHandle.Index == NewHandle.Index ? TEXT("はい") : TEXT("いいえ")));
	Units->DamageRequests.Add(EntFixedHit(OldHandle, 30.f));
	World.Tick(5);
	TestEqual(TEXT("(1) 古い取っ手への被害は、新しい人に当たらない"), EvsAcc::HpLost(*Units, NewId), 0.f);
	TestEqual(TEXT("(1) 古い取っ手への被害の要求は、残らず片付く"), Units->DamageRequests.Num(), 0);
	Units->DamageRequests.Add(EntFixedHit(NewHandle, 30.f));
	World.Tick(5);
	TestTrue(TEXT("(1) 対照：新しい取っ手への被害は通る（30）"), EvsAcc::InRange(EvsAcc::HpLost(*Units, NewId), 29.f, 31.f));

	// (2) 古い取っ手を指した回復。傷ついた新しい人は回復されない。対照は通る。
	ReplaceAtSpot(EEvsTeam::Ally, 50.f, OldHandle, NewHandle, OldId, NewId);
	if (!TestTrue(TEXT("(2) 古い取っ手と新しい取っ手を用意できる"), OldHandle.IsSet() && NewHandle.IsSet() && NewId != 0))
	{
		return false;
	}
	FEvsHealRequest StaleHeal;
	StaleHeal.Target = OldHandle;
	StaleHeal.Amount = 20.f;
	Units->HealRequests.Add(StaleHeal);
	World.Tick(5);
	TestEqual(TEXT("(2) 古い取っ手への回復は、新しい人に効かない"), EvsAcc::HpOf(*Units, NewId), 50.f);
	FEvsHealRequest LiveHeal;
	LiveHeal.Target = NewHandle;
	LiveHeal.Amount = 20.f;
	Units->HealRequests.Add(LiveHeal);
	World.Tick(5);
	TestEqual(TEXT("(2) 対照：新しい取っ手への回復は効く（70）"), EvsAcc::HpOf(*Units, NewId), 70.f);

	// (3) 飛んでいる矢：的が消えて、同じ場所へ新しい人が出ても、矢は新しい人へ当たらず消える。対照は当たる。
	Units->DespawnAllUnits();
	const int32 OldTarget = Units->SpawnUnit(IdleAt(EEvsTeam::Enemy, -1.f));
	TestTrue(TEXT("(3) 矢を放てる"), Units->QueueThrownBall(FVector::ZeroVector, OldTarget, 20.f, 2500.f, 0, false));
	Units->DespawnUnit(OldTarget);
	const int32 Replacement = Units->SpawnUnit(IdleAt(EEvsTeam::Enemy, -1.f));
	World.Tick(60 * 2);
	TestEqual(TEXT("(3) 的が消えたあとの矢は、跡の新しい人に当たらない"), EvsAcc::HpLost(*Units, Replacement), 0.f);
	TestEqual(TEXT("(3) 矢は残らず消える"), Units->Projectiles.Num(), 0);
	TestTrue(TEXT("(3) 対照：生きている的への矢は当たる（20）"), Units->QueueThrownBall(FVector::ZeroVector, Replacement, 20.f, 2500.f, 0, false));
	World.Tick(60 * 2);
	TestEqual(TEXT("(3) 対照：生きている的へ当たった被害は 20"), EvsAcc::HpLost(*Units, Replacement), 20.f);

	// (4) 古い単位の番号：消えた人へは、新しく矢を放てない。
	TestFalse(TEXT("(4) 消えた単位の番号へは矢を放てない"), Units->QueueThrownBall(FVector::ZeroVector, OldTarget, 20.f, 2500.f, 0, false));

	// (5) 狙っていた相手が消えて、同じ場所へ別の人が出たとき：古い狙いに居座らず、新しい敵を探し直して攻撃する。
	//     同じ場所の味方（取っ手が違う）は、狙いの取り違えで攻撃されない。
	Units->DespawnAllUnits();
	FEvsUnitSpawnParams Attacker = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, Hunter);
	const int32 AttackerId = Units->SpawnUnit(Attacker);
	FEvsUnitSpawnParams Prey = EvsAcc::Unit(EEvsTeam::Enemy, 400.0, 0.0, Idle);
	Prey.SpeedCm = 0.f;
	Prey.MaxHp = 10000.f;
	const int32 PreyId = Units->SpawnUnit(Prey);
	World.Tick(120);
	TestTrue(TEXT("(5) 対照：狙った敵は攻撃を受けている"), EvsAcc::HpLost(*Units, PreyId) > 0.f);
	TestTrue(TEXT("(5) 攻撃する人は攻撃の行動をとっている"), EvsAcc::ActionOf(*Units, AttackerId) == EEvsAction::AttackNearest);
	Units->DespawnUnit(PreyId);
	FEvsUnitSpawnParams Bystander = EvsAcc::Unit(EEvsTeam::Ally, 400.0, 0.0, Idle);
	Bystander.SpeedCm = 0.f;
	const int32 BystanderId = Units->SpawnUnit(Bystander);
	World.Tick(180);
	TestEqual(TEXT("(5) 狙いが消えたあと、同じ場所の味方は攻撃されない"), EvsAcc::HpLost(*Units, BystanderId), 0.f);
	TestTrue(TEXT("(5) 敵がいなくなったので、古い狙いに居座らず待機へ戻る"), EvsAcc::ActionOf(*Units, AttackerId) == EEvsAction::HoldPosition);
	const int32 NewPreyId = Units->SpawnUnit(Prey);
	World.Tick(180);
	TestTrue(TEXT("(5) 新しく出た敵は、新しい取っ手で見つけ直して攻撃する"), EvsAcc::HpLost(*Units, NewPreyId) > 0.f);

	Units->DespawnAllUnits();
	return true;
}

// 19.02.02.01「同じ行動の定義を使う複数の人物の、途中の状態が混ざらない」。
// 行動プログラムは変換済みの読み取り専用の定義で、途中の状態（選んだ行動・ブロック・号令の読み取り）は人物ごとの Fragment が持つ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEntProgramIsolationTest, "Evs.Mass.Entity.Acceptance.SharedProgramIsolation", EvsEntFlags)
bool FEvsEntProgramIsolationTest::RunTest(const FString& Parameters)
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
	// 体力が 50% 未満なら待機（ブロック 2）、そうでなければ攻撃（ブロック 3）。敵のいない世界でも、選ぶ行動は体力だけで決まる。
	const int32 Shared = EvsAcc::Register(*Units, EvsAcc::ConditionOr(TEXT("ent_shared_hp"), EEvsCondition::SelfHpBelow, 50.f, EEvsAction::HoldPosition, EEvsAction::AttackNearest));
	// 号令が「攻撃」なら攻撃、そうでなければ待機。号令は人ごとの上書きが読まれる。
	const int32 ByOrder = EvsAcc::Register(*Units, EvsAcc::ConditionOr(TEXT("ent_shared_order"), EEvsCondition::OrderIs, static_cast<float>(static_cast<uint8>(EEvsPartyOrder::Attack)), EEvsAction::AttackNearest, EEvsAction::HoldPosition));
	const int32 Other = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("ent_other_hold"), EEvsAction::HoldPosition));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), Shared != INDEX_NONE && ByOrder != INDEX_NONE && Other != INDEX_NONE))
	{
		return false;
	}
	auto Member = [&](int32 PersonId, double X, float Hp, int32 Program)
	{
		FEvsUnitSpawnParams Params = EntPerson(PersonId, X, Program, 100.f, Hp, 10.f, 0.f, 0.f, 0.f);
		return Units->SpawnUnit(Params);
	};
	auto Expect = [&](const TCHAR* Label, int32 UnitId, EEvsAction Action, int32 BlockId)
	{
		EEvsAction Got = EEvsAction::None;
		int32 GotBlock = 0;
		const bool bRead = Units->GetUnitAction(UnitId, Got, GotBlock);
		TestTrue(FString::Printf(TEXT("%s：行動を読める"), Label), bRead);
		TestTrue(FString::Printf(TEXT("%s：行動が期待どおり"), Label), Got == Action);
		TestEqual(FString::Printf(TEXT("%s：選んだブロックが期待どおり"), Label), GotBlock, BlockId);
	};

	// (1) 同じプログラムを使う 3 人。真ん中だけ体力が低い。選んだ行動とブロックは人ごとに別。
	const int32 U1 = Member(201, 0.0, 100.f, Shared);
	const int32 U2 = Member(202, 300.0, 30.f, Shared);
	const int32 U3 = Member(203, 600.0, 100.f, Shared);
	World.Tick(30);
	Expect(TEXT("(1) 体力満タンの 1 人目は攻撃"), U1, EEvsAction::AttackNearest, 3);
	Expect(TEXT("(1) 体力 30% の 2 人目は待機"), U2, EEvsAction::HoldPosition, 2);
	Expect(TEXT("(1) 体力満タンの 3 人目は攻撃"), U3, EEvsAction::AttackNearest, 3);

	// (2) 1 人目の体力だけを下げる。1 人目だけが変わり、ほかの 2 人は途中の状態を保つ。
	Units->SetUnitHealth(U1, 10.f);
	World.Tick(30);
	Expect(TEXT("(2) 体力が下がった 1 人目は待機に変わる"), U1, EEvsAction::HoldPosition, 2);
	Expect(TEXT("(2) 2 人目は待機のまま"), U2, EEvsAction::HoldPosition, 2);
	Expect(TEXT("(2) 3 人目は攻撃のまま（1 人目の変化が移らない）"), U3, EEvsAction::AttackNearest, 3);

	// (3) 2 人目を回復させる。2 人目だけが攻撃に変わる。
	Units->SetUnitHealth(U2, 90.f);
	World.Tick(30);
	Expect(TEXT("(3) 回復した 2 人目は攻撃に変わる"), U2, EEvsAction::AttackNearest, 3);
	Expect(TEXT("(3) 1 人目は待機のまま"), U1, EEvsAction::HoldPosition, 2);
	Expect(TEXT("(3) 3 人目は攻撃のまま"), U3, EEvsAction::AttackNearest, 3);

	// (4) 3 人目だけ別のプログラムへ付け替える。付け替えた人だけが新しい定義に従い、同じ定義を使い続ける人は影響を受けない。
	TestTrue(TEXT("(4) 3 人目の行動プログラムを付け替えられる"), Units->SetUnitProgram(U3, Other));
	World.Tick(30);
	TestEqual(TEXT("(4) 3 人目は別のプログラム"), Units->GetUnitProgram(U3), Other);
	TestEqual(TEXT("(4) 1 人目は同じプログラムのまま"), Units->GetUnitProgram(U1), Shared);
	TestEqual(TEXT("(4) 2 人目は同じプログラムのまま"), Units->GetUnitProgram(U2), Shared);
	Expect(TEXT("(4) 付け替えた 3 人目は常に待機"), U3, EEvsAction::HoldPosition, 1);
	Expect(TEXT("(4) 1 人目は待機のまま"), U1, EEvsAction::HoldPosition, 2);
	Expect(TEXT("(4) 2 人目は攻撃のまま"), U2, EEvsAction::AttackNearest, 3);

	// (5) 1 人を消しても、残る 2 人の途中の状態は変わらない。
	TestTrue(TEXT("(5) 2 人目を消せる"), Units->DespawnUnit(U2));
	World.Tick(30);
	Expect(TEXT("(5) 1 人目は待機のまま"), U1, EEvsAction::HoldPosition, 2);
	Expect(TEXT("(5) 3 人目は待機のまま"), U3, EEvsAction::HoldPosition, 1);
	EEvsAction Gone = EEvsAction::None;
	int32 GoneBlock = 0;
	TestFalse(TEXT("(5) 消えた 2 人目の行動は読めない（残った人の状態を代わりに返さない）"), Units->GetUnitAction(U2, Gone, GoneBlock));

	// (6) 号令の読み取りも、同じプログラムのまま人ごとに別。人物ID ごとの上書きがある人だけが、全体の号令と違う行動になる。
	Units->DespawnAllUnits();
	Units->SetPartyOrder(EEvsPartyOrder::Follow);
	Units->SetPersonOrders({ { 301, EEvsPartyOrder::Attack } });
	const int32 O1 = Member(301, 0.0, 100.f, ByOrder);	// 上書き：攻撃
	const int32 O2 = Member(302, 300.0, 100.f, ByOrder);	// 上書き無し：全体の号令に従う
	const int32 O3 = Member(0, 600.0, 100.f, ByOrder);	// 人物ID 0（名簿の外）：全体の号令に従う
	World.Tick(30);
	Expect(TEXT("(6) 上書きが「攻撃」の人は、全体が追従でも攻撃"), O1, EEvsAction::AttackNearest, 2);
	Expect(TEXT("(6) 上書きの無い人は、全体の号令（追従）に従って待機"), O2, EEvsAction::HoldPosition, 3);
	Expect(TEXT("(6) 人物ID 0 の人も、全体の号令に従って待機"), O3, EEvsAction::HoldPosition, 3);
	Units->SetPartyOrder(EEvsPartyOrder::Attack);
	Units->SetPersonOrders({ { 301, EEvsPartyOrder::Hold } });
	World.Tick(30);
	Expect(TEXT("(6) 全体が攻撃へ変わっても、「待機」の上書きがある人は待機のまま"), O1, EEvsAction::HoldPosition, 3);
	Expect(TEXT("(6) 上書きの無い人は、全体の号令（攻撃）で攻撃に変わる"), O2, EEvsAction::AttackNearest, 2);
	Expect(TEXT("(6) 人物ID 0 の人も攻撃に変わる"), O3, EEvsAction::AttackNearest, 2);

	Units->SetPersonOrders({});
	Units->SetPartyOrder(EEvsPartyOrder::Follow);
	Units->DespawnAllUnits();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
