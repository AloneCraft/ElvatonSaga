// 人の形の見た目の試験：上から落ちる火の玉（DEC-344）、近くの攻撃と倒れる動き・動きのつなぎ（DEC-345）、号令で指した敵の描き方（DEC-348・370(2)）。
// 見た目の部品は、画面に出さない起動でも作られるが、姿勢は自動では進まない。流している動きの名前・位置・部品の数を確かめ、
// 動きのつなぎの試験だけは、部品の姿勢を直接進めて（HvPose）骨の位置を比べる。
#include "EvsAcceptanceCommon.h"
#include "EvsBlendAnimInstance.h"
#include "EvsUnitVisualizer.h"
#include "EvsWorldActors.h"
#include "EvsDungeon.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "EngineUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsHumanVisualFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	const AEvsUnitVisualizer* HvFindVisualizer(const EvsAcc::FWorld& World)
	{
		for (TActorIterator<AEvsUnitVisualizer> It(World.Wrapper.GetTestWorld()); It; ++It)
		{
			return *It;
		}
		return nullptr;
	}

	const UAnimSingleNodeInstance* HvSingle(const AEvsUnitVisualizer& Visualizer, int32 UnitId)
	{
		const USkeletalMeshComponent* Body = Visualizer.FindHuman(UnitId);
		return Body ? Body->GetSingleNodeInstance() : nullptr;
	}

	// 流している動きの素材の名前。人の形で描いていなければ空。
	FString HvPlaying(const AEvsUnitVisualizer& Visualizer, int32 UnitId)
	{
		const UAnimSingleNodeInstance* Single = HvSingle(Visualizer, UnitId);
		return Single && Single->GetAnimationAsset() ? Single->GetAnimationAsset()->GetName() : FString();
	}

	// 部品の動きを Dt 秒進めて、姿勢を作る。
	void HvPose(USkeletalMeshComponent& Body, float Dt)
	{
		Body.TickAnimation(Dt, false);
		Body.RefreshBoneTransforms();
	}

	// 2 つの姿勢で、いちばん離れている骨の距離（cm）。比べられなければ、とても大きな値。
	double HvGap(const TArray<FTransform>& A, const TArray<FTransform>& B)
	{
		if (A.IsEmpty() || A.Num() != B.Num())
		{
			return 1.0e9;
		}
		double Gap = 0.0;
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			Gap = FMath::Max(Gap, FVector::Dist(A[Index].GetLocation(), B[Index].GetLocation()));
		}
		return Gap;
	}

	// 姿勢を比べるために、部品を直に進める用意。更新の間引きと、後から足す補正を切る。
	void HvPrepare(USkeletalMeshComponent& Body)
	{
		Body.bEnableUpdateRateOptimizations = false;
		Body.SetDisablePostProcessBlueprint(true);
	}

	USkeletalMeshComponent* HvMakeBody(UWorld* World, USkeletalMesh* Mesh, bool bBlending)
	{
		AActor* Holder = World && Mesh ? World->SpawnActor<AActor>() : nullptr;
		if (!Holder)
		{
			return nullptr;
		}
		USkeletalMeshComponent* Body = NewObject<USkeletalMeshComponent>(Holder);
		Body->SetSkeletalMesh(Mesh);
		HvPrepare(*Body);
		if (bBlending)
		{
			UEvsBlendAnimInstance::Install(*Body);
		}
		Body->RegisterComponent();
		Body->SetComponentTickEnabled(false);	// 世界の時刻だけが進み、姿勢は試験が進める
		return Body;
	}

	// 混ぜないエンジンの再生で、動き Motion の Position 秒の姿勢を作る。
	TArray<FTransform> HvPlainPose(USkeletalMeshComponent& Plain, UAnimSequence* Motion, float Position)
	{
		Plain.PlayAnimation(Motion, false);
		Plain.SetPosition(Position, false);
		HvPose(Plain, 0.f);
		return Plain.GetComponentSpaceTransforms();
	}

	// 世界を 1 こま進め、部品の姿勢も進める。前のこまの姿勢とのずれ（cm）を返す。
	double HvStepPose(EvsAcc::FWorld& World, USkeletalMeshComponent& Body)
	{
		const TArray<FTransform> Before = Body.GetComponentSpaceTransforms();
		World.Tick(1);
		HvPose(Body, 1.f / 60.f);
		return HvGap(Before, Body.GetComponentSpaceTransforms());
	}

	void HvHit(UEvsUnitSubsystem& Units, int32 UnitId, float Damage)
	{
		FEvsDamageRequest Request;
		if (Units.GetUnitEntityHandle(UnitId, Request.Target))
		{
			Request.Input.Attack = Damage;
			Request.bFixedDamage = true;
			Units.DamageRequests.Add(Request);
		}
	}

	struct FHvShot
	{
		bool bFired = false;
		int32 FlightFrames = 0;		// 玉が飛んでいたコマの数
		float FallHeightCm = 0.f;
		bool bAboveAim = true;		// ずっと、狙った所の真上にいたか
		bool bAlwaysDown = true;	// ずっと下がり続けたか
		bool bSameAsLocation = true;	// 描く位置が、玉の位置と同じか
		float HpLost = 0.f;
	};

	// 動かない術者が、14m 先の動かない敵へ、属性 Element の魔法を 1 回だけ唱える。
	FHvShot HvRunShot(EvsAcc::FWorld& World, UEvsUnitSubsystem& Units, int32 CastIndex, int32 IdleIndex, EEvsElement Element)
	{
		Units.DespawnAllUnits();
		FEvsUnitSpawnParams Caster = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, CastIndex);
		Caster.SpeedCm = 0.f;
		Caster.SpellPower = 1.f;
		Caster.SpellRangeCm = 3000.f;
		Caster.SpellCooldownSec = 30.f;
		Caster.SpellElement = Element;
		Units.SpawnUnit(Caster);
		FEvsUnitSpawnParams Dummy = EvsAcc::Unit(EEvsTeam::Enemy, 1400.0, 0.0, IdleIndex);
		Dummy.MaxHp = 1000.f;
		const int32 DummyId = Units.SpawnUnit(Dummy);
		FHvShot Shot;
		double LastZ = TNumericLimits<double>::Max();
		for (int32 Frame = 0; Frame < 60 * 4; ++Frame)
		{
			World.Tick(1);
			if (Units.Projectiles.IsEmpty())
			{
				if (Shot.bFired)
				{
					break;
				}
				continue;
			}
			Shot.bFired = true;
			++Shot.FlightFrames;
			const FEvsProjectile& Orb = Units.Projectiles[0];
			const FVector Drawn = EvsVisual::AreaShotLocation(Orb);
			Shot.FallHeightCm = Orb.FallHeightCm;
			Shot.bAboveAim &= FVector::Dist2D(Drawn, Orb.AimPoint) < 1.0 && Drawn.Z >= Orb.AimPoint.Z - 1.0;
			Shot.bAlwaysDown &= Drawn.Z < LastZ;
			Shot.bSameAsLocation &= Drawn.Equals(Orb.Location, 0.01);
			LastZ = Drawn.Z;
		}
		World.Tick(2);
		Shot.HpLost = EvsAcc::HpLost(Units, DummyId);
		return Shot;
	}
}

// ザン・メタザン（火）は、狙った所の真上から落ちて見える。着く時刻と被害は、ほかの魔法の玉と同じ（DEC-344）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHumanVisualFireFallTest, "Evs.Mass.Visual.FireFall", EvsHumanVisualFlags)
bool FEvsHumanVisualFireFallTest::RunTest(const FString& Parameters)
{
	// (1) 描く位置の決まり。
	FEvsProjectile Orb;
	Orb.bArea = true;
	Orb.Start = FVector(0.0, 0.0, 120.0);
	Orb.AimPoint = FVector(1000.0, 200.0, 50.0);
	Orb.Location = Orb.Start;
	TestTrue(TEXT("(1) 高さが 0 なら、玉の位置のまま描く"), EvsVisual::AreaShotLocation(Orb).Equals(Orb.Location));
	Orb.FallHeightCm = 1200.f;
	TestTrue(TEXT("(1) 始めは、狙った所の真上 12m"), EvsVisual::AreaShotLocation(Orb).Equals(Orb.AimPoint + FVector(0.0, 0.0, 1200.0), 0.1));
	Orb.Location = (Orb.Start + Orb.AimPoint) * 0.5;
	TestTrue(TEXT("(1) 道のりの半分では、半分の高さ"), EvsVisual::AreaShotLocation(Orb).Equals(Orb.AimPoint + FVector(0.0, 0.0, 600.0), 0.1));
	Orb.Location = Orb.AimPoint;
	TestTrue(TEXT("(1) 終わりは、狙った所"), EvsVisual::AreaShotLocation(Orb).Equals(Orb.AimPoint, 0.1));
	Orb.Start = Orb.AimPoint;
	TestTrue(TEXT("(1) 道のりが 0 でも、狙った所に描く"), EvsVisual::AreaShotLocation(Orb).Equals(Orb.AimPoint, 0.1));

	// (2) 唱えてから着くまで。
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
	const int32 CastIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("hv_cast"), EEvsAction::CastSpell));
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("hv_cast_idle"), EEvsAction::HoldPosition));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), CastIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}
	const FHvShot Fire = HvRunShot(World, *Units, CastIndex, IdleIndex, EEvsElement::Fire);
	TestTrue(TEXT("(2) 火の魔法を唱える"), Fire.bFired);
	TestEqual(TEXT("(2) 外では 12m の高さから落ちる"), Fire.FallHeightCm, UEvsUnitSubsystem::FireFallCm);
	TestTrue(TEXT("(2) 火の玉は、狙った所の真上を、下がり続ける"), Fire.bAboveAim && Fire.bAlwaysDown);
	TestTrue(TEXT("(2) 着くと被害を与える"), Fire.HpLost > 0.f);
	for (const EEvsElement Element : { EEvsElement::Water, EEvsElement::Lightning, EEvsElement::None })
	{
		const FHvShot Other = HvRunShot(World, *Units, CastIndex, IdleIndex, Element);
		TestTrue(FString::Printf(TEXT("(2) 属性 %d の玉は、今までどおり手元からまっすぐ飛ぶ"), static_cast<int32>(Element)), Other.bFired && Other.bSameAsLocation && Other.HpLost > 0.f);
		TestEqual(FString::Printf(TEXT("(2) 属性 %d の玉と火の玉は、着くまでの時間が同じ"), static_cast<int32>(Element)), Fire.FlightFrames, Other.FlightFrames);
	}

	// (3) ダンジョンの中では、天井（床から 6m 足らず）より下から落ちる。
	FEvsDungeonLayout Layout;
	Layout.Width = 4;
	Layout.Height = 4;
	Layout.Rows = { TEXT("####"), TEXT("#..#"), TEXT("#..#"), TEXT("####") };
	const FVector Inside(EvsDungeon::BoundsCenterM(Layout) * 100.0, 0.0);
	Units->SetDungeons({ Layout });
	TestEqual(TEXT("(3) ダンジョンの中は低い所から落ちる"), Units->FireFallHeightCm(Inside), UEvsUnitSubsystem::FireFallInDungeonCm);
	TestTrue(TEXT("(3) その高さは天井より低い"), UEvsUnitSubsystem::FireFallInDungeonCm + 30.f < (EvsDungeon::FloorHeightM - EvsDungeon::SlabThicknessM) * 100.0);
	TestEqual(TEXT("(3) ダンジョンの外は変わらない"), Units->FireFallHeightCm(Inside + FVector(1.0e6, 0.0, 0.0)), UEvsUnitSubsystem::FireFallCm);
	return true;
}

// 人の形で描く人の選び方と、攻撃の動きの選び方。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHumanVisualPickTest, "Evs.Mass.Visual.Pick", EvsHumanVisualFlags)
bool FEvsHumanVisualPickTest::RunTest(const FString& Parameters)
{
	TArray<FEvsUnitVisualSample> Samples;
	for (int32 I = 0; I < 6; ++I)
	{
		FEvsUnitVisualSample& Sample = Samples.AddDefaulted_GetRef();
		Sample.Feet.SetLocation(FVector(100.0 * (6 - I), 0.0, 0.0));	// 後ろの人ほど近い
		Sample.UnitId = I + 1;
	}
	const TArray<int32> Last3 = { 3, 4, 5 };
	TestTrue(TEXT("近い順に、枠の数だけ選ぶ"), EvsVisual::PickBodies(Samples, FVector::ZeroVector, 3) == Last3);
	Samples[0].bFocused = true;
	const TArray<int32> WithFocus = { 0, 4, 5 };
	TestTrue(TEXT("指された敵は、いちばん遠くても選ぶ。枠の数は増えない"), EvsVisual::PickBodies(Samples, FVector::ZeroVector, 3) == WithFocus);
	for (FEvsUnitVisualSample& Sample : Samples)
	{
		Sample.bFocused = true;
	}
	TestTrue(TEXT("全員が指されていても、近い順に枠の数だけ"), EvsVisual::PickBodies(Samples, FVector::ZeroVector, 3) == Last3);
	TestEqual(TEXT("枠が人数より多ければ全員"), EvsVisual::PickBodies(Samples, FVector::ZeroVector, 48).Num(), 6);
	TestTrue(TEXT("枠が 0 か負なら、誰も選ばない"), EvsVisual::PickBodies(Samples, FVector::ZeroVector, 0).IsEmpty() && EvsVisual::PickBodies(Samples, FVector::ZeroVector, -1).IsEmpty());
	TestTrue(TEXT("誰もいなければ空"), EvsVisual::PickBodies({}, FVector::ZeroVector, 48).IsEmpty());

	for (int32 Count = 1; Count < 20; ++Count)
	{
		const int32 Clip = EvsVisual::PickAttackClip(7, Count, 4);
		TestTrue(TEXT("攻撃の動きは 0〜3 の番号"), Clip >= 0 && Clip < 4);
		TestNotEqual(TEXT("続けて同じ動きにならない"), Clip, EvsVisual::PickAttackClip(7, Count + 1, 4));
	}
	TestEqual(TEXT("動きが 1 本だけなら、その 1 本"), EvsVisual::PickAttackClip(7, 3, 1), 0);
	TestEqual(TEXT("動きが無ければ、選ばない"), EvsVisual::PickAttackClip(7, 3, 0), static_cast<int32>(INDEX_NONE));
	for (const TCHAR* Name : { TEXT("Attack1"), TEXT("Attack2"), TEXT("Attack3"), TEXT("AttackCharged"), TEXT("Death") })
	{
		TestNotNull(FString::Printf(TEXT("動き %s を読める"), Name), EvsVisual::LoadMannequinAnim(Name));
	}
	return true;
}

// 仲間（人の形で描く人物）は、近くの攻撃を出すと攻撃の動き、倒れると倒れる動きを流す（DEC-345）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHumanVisualMotionTest, "Evs.Mass.Visual.AttackAndFall", EvsHumanVisualFlags)
bool FEvsHumanVisualMotionTest::RunTest(const FString& Parameters)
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
	if (!UEvsUnitSubsystem::ShouldShowVisuals())
	{
		AddInfo(TEXT("この起動では見た目を作らない。動きは確かめない"));
		return true;
	}
	const int32 AttackIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("hv_attack"), EEvsAction::AttackNearest));
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("hv_idle"), EEvsAction::HoldPosition));
	if (!TestTrue(TEXT("行動プログラムを登録できる"), AttackIndex != INDEX_NONE && IdleIndex != INDEX_NONE))
	{
		return false;
	}
	TSet<FString> AttackNames;
	for (const TCHAR* Name : { TEXT("Attack1"), TEXT("Attack2"), TEXT("Attack3"), TEXT("AttackCharged") })
	{
		if (const UAnimSequence* Attack = EvsVisual::LoadMannequinAnim(Name))
		{
			AttackNames.Add(Attack->GetName());
		}
	}
	const UAnimSequence* Death = EvsVisual::LoadMannequinAnim(TEXT("Death"));
	const UAnimSequence* Idle = EvsVisual::LoadMannequinAnim(TEXT("Idle"));
	if (!TestTrue(TEXT("攻撃・倒れる・待機の動きを読める"), AttackNames.Num() == 4 && Death && Idle))
	{
		return false;
	}

	// 剣で斬る仲間（6 秒に 1 回）と、弓の仲間（1 秒に 1 回）。的は動かず、倒れない。
	FEvsUnitSpawnParams Fighter = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, AttackIndex);
	Fighter.IntervalSec = 6.f;
	Fighter.SpeedCm = 0.f;
	const int32 FighterId = Units->SpawnUnit(Fighter);
	FEvsUnitSpawnParams Archer = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 20000.0, AttackIndex);
	Archer.RangeCm = 1000.f;
	Archer.SpeedCm = 0.f;
	const int32 ArcherId = Units->SpawnUnit(Archer);
	auto SpawnDummy = [&](double X, double Y)
	{
		FEvsUnitSpawnParams Params = EvsAcc::Unit(EEvsTeam::Enemy, X, Y, IdleIndex);
		Params.MaxHp = 1.0e6f;
		return Units->SpawnUnit(Params);
	};
	const int32 NearDummy = SpawnDummy(100.0, 0.0);
	SpawnDummy(900.0, 20000.0);

	// 攻撃の動きが始まるまで進める。始まった動きの名前（始まらなければ空）。
	const AEvsUnitVisualizer* Visualizer = nullptr;
	bool bArcherSwung = false;
	int32 ArcherShots = 0;
	auto RunToAttack = [&]()
	{
		for (int32 Frame = 0; Frame < 60 * 8; ++Frame)
		{
			World.Tick(1);
			Visualizer = HvFindVisualizer(World);
			if (!Visualizer)
			{
				continue;
			}
			ArcherShots += Units->Projectiles.Num() > 0 ? 1 : 0;
			bArcherSwung |= AttackNames.Contains(HvPlaying(*Visualizer, ArcherId));
			if (const FString Name = HvPlaying(*Visualizer, FighterId); AttackNames.Contains(Name))
			{
				return Name;
			}
		}
		return FString();
	};
	const FString First = RunToAttack();
	if (!TestNotNull(TEXT("見た目の部品がある"), Visualizer) || !TestFalse(TEXT("近くの攻撃を出すと、攻撃の動きになる"), First.IsEmpty()))
	{
		return false;
	}
	const float LostAtStart = EvsAcc::HpLost(*Units, NearDummy);
	TestTrue(TEXT("動きが始まったコマには、もう被害が入っている（動きを待たない。ずれは 0.1 秒まで）"), LostAtStart > 0.f);
	const UAnimSingleNodeInstance* Single = HvSingle(*Visualizer, FighterId);
	TestTrue(FString::Printf(TEXT("引く動作の途中（0.2 秒の所）から流す（%.2f 秒）"), Single ? Single->GetCurrentTime() : -1.f), Single && Single->GetCurrentTime() >= 0.15f);
	const USkeletalMeshComponent* FighterBody = Visualizer->FindHuman(FighterId);

	World.Tick(60 * 5);
	TestEqual(TEXT("攻撃の動きが終わると、待機へ戻る"), HvPlaying(*Visualizer, FighterId), Idle->GetName());
	const FString Second = RunToAttack();
	TestTrue(FString::Printf(TEXT("次の攻撃は、前と違う動きになる（%s → %s）"), *First, *Second), !Second.IsEmpty() && Second != First);
	TestTrue(TEXT("弓の仲間は矢を撃っている"), ArcherShots > 0);
	TestFalse(TEXT("弓の攻撃では、斬る動きをしない"), bArcherSwung);

	// 人が増えたり減ったりしても、同じ人は同じ部品のまま（途中の動きが途切れない）。
	const int32 GuestId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Ally, 300.0, 300.0, IdleIndex));
	World.Tick(2);
	TestNotNull(TEXT("増えた人も人の形で描く"), Visualizer->FindHuman(GuestId));
	Units->DespawnUnit(ArcherId);
	World.Tick(2);
	TestTrue(TEXT("片付けた人は、倒れる動きを流さずすぐ消える"), !Visualizer->FindHuman(ArcherId) && Visualizer->GetHumanCount(EEvsTeam::Ally, true) == 0);
	TestTrue(TEXT("残った人の部品は変わらない"), Visualizer->FindHuman(FighterId) == FighterBody);

	// 倒れる：攻撃の途中でも、倒れる動きに替わり、倒れた所に残って、少し後に消える。
	HvHit(*Units, FighterId, 1.0e7f);
	World.Tick(2);
	TestEqual(TEXT("倒れると、倒れる動きになる"), HvPlaying(*Visualizer, FighterId), Death->GetName());
	TestEqual(TEXT("倒れた体は 1 つ"), Visualizer->GetHumanCount(EEvsTeam::Ally, true), 1);
	TestTrue(TEXT("倒れた所に残る"), FighterBody && FVector::Dist2D(FighterBody->GetComponentLocation(), FVector::ZeroVector) < 50.0 && FighterBody->IsVisible());
	TestEqual(TEXT("足元の円盤と、立っている人の形は、残った人の分だけ"), Visualizer->GetInstanceCount(EEvsTeam::Ally), 1);
	TestEqual(TEXT("立っている人の形は 1 人"), Visualizer->GetHumanCount(EEvsTeam::Ally), 1);
	World.Tick(FMath::CeilToInt32((Death->GetPlayLength() + 1.5f) * 60.f));
	TestTrue(TEXT("倒れる動きが終わって少しすると、消える"), !Visualizer->FindHuman(FighterId) && Visualizer->GetHumanCount(EEvsTeam::Ally, true) == 0);

	// 一度に多く倒れても、残る体は上限まで。新しい人は、空いた部品で描ける。
	TArray<int32> Crowd;
	for (int32 I = 0; I < AEvsUnitVisualizer::MaxFallenPerTeam + 4; ++I)
	{
		Crowd.Add(Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Ally, 200.0 * I, 1000.0, IdleIndex)));
	}
	World.Tick(2);
	for (const int32 Id : Crowd)
	{
		HvHit(*Units, Id, 1.0e7f);
	}
	World.Tick(2);
	TestEqual(TEXT("残る体は上限まで"), Visualizer->GetHumanCount(EEvsTeam::Ally, true), AEvsUnitVisualizer::MaxFallenPerTeam);
	const int32 NewId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Ally, 0.0, 500.0, IdleIndex));
	World.Tick(2);
	TestEqual(TEXT("新しい人は、待機の動きで描く"), HvPlaying(*Visualizer, NewId), Idle->GetName());
	return true;
}

// 動きを替えると、見えていた姿勢から 0.2 秒で新しい動きへつながる（DEC-345。手引き 40）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHumanVisualBlendTest, "Evs.Mass.Visual.Blend", EvsHumanVisualFlags)
bool FEvsHumanVisualBlendTest::RunTest(const FString& Parameters)
{
	EvsAcc::FWorld World;
	if (!TestTrue(TEXT("試験用のワールドを開始できる"), World.Start()))
	{
		World.Wrapper.ForwardErrorMessages(this);
		return false;
	}
	UAnimSequence* Idle = EvsVisual::LoadMannequinAnim(TEXT("Idle"));
	UAnimSequence* Jog = EvsVisual::LoadMannequinAnim(TEXT("Jog"));
	UAnimSequence* Attack = EvsVisual::LoadMannequinAnim(TEXT("Attack1"));
	UAnimSequence* Death = EvsVisual::LoadMannequinAnim(TEXT("Death"));
	USkeletalMeshComponent* Body = HvMakeBody(World.Wrapper.GetTestWorld(), EvsVisual::LoadMannequin(false), true);
	USkeletalMeshComponent* Plain = HvMakeBody(World.Wrapper.GetTestWorld(), EvsVisual::LoadMannequin(false), false);
	if (!TestTrue(TEXT("モデルと動きを読める"), Idle && Jog && Attack && Death && Body && Plain))
	{
		return false;
	}
	const float AttackFrom = 0.2f;
	auto Step = [&](int32 Frames)
	{
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			HvStepPose(World, *Body);
		}
	};
	auto StartAttack = [&](bool bBlend)
	{
		UEvsBlendAnimInstance::PlayMotion(*Body, *Attack, false, bBlend);
		Body->SetPosition(AttackFrom, false);
		HvPose(*Body, 0.f);
	};

	// (1) 替えた瞬間は前の姿勢、途中はどちらとも違い、0.2 秒を過ぎると新しい動きそのもの。
	UEvsBlendAnimInstance::PlayMotion(*Body, *Idle, true, false);
	Step(10);
	const TArray<FTransform> Standing = Body->GetComponentSpaceTransforms();
	const TArray<FTransform> Swinging = HvPlainPose(*Plain, Attack, AttackFrom);
	if (!TestTrue(FString::Printf(TEXT("(1) 試験の前提：待機と攻撃の姿勢ははっきり違う（%.1f cm）"), HvGap(Standing, Swinging)), HvGap(Standing, Swinging) > 5.0 && HvGap(Standing, Swinging) < 1.0e6))
	{
		return false;
	}
	StartAttack(true);
	TestTrue(FString::Printf(TEXT("(1) 替えた瞬間は、前の姿勢のまま（ずれ %.2f cm）"), HvGap(Standing, Body->GetComponentSpaceTransforms())), HvGap(Standing, Body->GetComponentSpaceTransforms()) < 1.0);
	TestTrue(TEXT("(1) 動きの位置は、替えたときから進む"), FMath::IsNearlyEqual(Body->GetPosition(), AttackFrom, 0.01f));
	Step(6);
	const TArray<FTransform> Halfway = Body->GetComponentSpaceTransforms();
	TestTrue(TEXT("(1) 途中は、前の姿勢とも新しい動きとも違う"), HvGap(Standing, Halfway) > 1.0 && HvGap(HvPlainPose(*Plain, Attack, Body->GetPosition()), Halfway) > 1.0);
	Step(7);
	const double AfterGap = HvGap(HvPlainPose(*Plain, Attack, Body->GetPosition()), Body->GetComponentSpaceTransforms());
	TestTrue(FString::Printf(TEXT("(1) 0.2 秒を過ぎると、新しい動きの姿勢（ずれ %.2f cm）"), AfterGap), AfterGap < 0.5);

	// (2) 混ぜている途中でもう一度替えても飛ばない。倒れる動きの終わりの姿勢は変わらない。
	UEvsBlendAnimInstance::PlayMotion(*Body, *Jog, true, true);
	Step(5);
	const TArray<FTransform> Between = Body->GetComponentSpaceTransforms();
	UEvsBlendAnimInstance::PlayMotion(*Body, *Death, false, true);
	HvPose(*Body, 0.f);
	TestTrue(TEXT("(2) 途中で替えても、見えていた姿勢から続く"), HvGap(Between, Body->GetComponentSpaceTransforms()) < 1.0);
	Step(FMath::CeilToInt32(Death->GetPlayLength() * 60.f) + 10);
	const double EndGap = HvGap(HvPlainPose(*Plain, Death, Death->GetPlayLength()), Body->GetComponentSpaceTransforms());
	TestTrue(FString::Printf(TEXT("(2) 倒れる動きの終わりの姿勢は、混ぜない再生と同じ（ずれ %.2f cm）"), EndGap), EndGap < 0.5);

	// (3) 混ぜないと言えば、すぐに切り替わる（部品を別の人に使い回すとき）。
	StartAttack(false);
	TestTrue(TEXT("(3) 混ぜないと言えば、すぐ新しい動きの姿勢"), HvGap(Swinging, Body->GetComponentSpaceTransforms()) < 0.5);

	// (4) しばらく姿勢を作っていなかった（画面の外にいた）部品は、昔の姿勢から混ぜない。
	UEvsBlendAnimInstance::PlayMotion(*Body, *Idle, true, false);
	Step(10);
	World.Tick(20);
	StartAttack(true);
	TestTrue(TEXT("(4) 長く見えていなかった部品は、すぐ新しい動きの姿勢"), HvGap(Swinging, Body->GetComponentSpaceTransforms()) < 0.5);

	// (5) 長い動きの終わり近くで短い動きへ替え、再生の更新より先に姿勢を作っても、エンジンの確かめに落ちない。
	// 前の動きの再生位置の記録が残っていると、新しい動きの長さを超えて落ち、報告を作る間（10 秒ほど）止まる。
	TestTrue(TEXT("(5) 試験の前提：倒れる動きは、攻撃の動きより長い"), Death->GetPlayLength() - 0.05f > Attack->GetPlayLength());
	UEvsBlendAnimInstance::PlayMotion(*Body, *Death, false, false);
	Body->SetPosition(Death->GetPlayLength() - 0.05f, false);
	HvPose(*Body, 1.f / 60.f);
	UEvsBlendAnimInstance::PlayMotion(*Body, *Attack, false, false);
	Body->SetPosition(AttackFrom, false);
	Body->RefreshBoneTransforms();
	TestTrue(TEXT("(5) 更新の前でも、新しい動きの姿勢になる"), HvGap(Swinging, Body->GetComponentSpaceTransforms()) < 0.5);
	return true;
}

// 戦いの中でも、攻撃・食らい・倒れるの替わり目で姿勢が飛ばない。部品を別の人に使い回すときは混ぜない（DEC-345。手引き 40）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHumanVisualBlendInBattleTest, "Evs.Mass.Visual.BlendInBattle", EvsHumanVisualFlags)
bool FEvsHumanVisualBlendInBattleTest::RunTest(const FString& Parameters)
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
	if (!UEvsUnitSubsystem::ShouldShowVisuals())
	{
		AddInfo(TEXT("この起動では見た目を作らない。動きは確かめない"));
		return true;
	}
	const int32 AttackIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("hv_blend_attack"), EEvsAction::AttackNearest));
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("hv_blend_idle"), EEvsAction::HoldPosition));
	UAnimSequence* Idle = EvsVisual::LoadMannequinAnim(TEXT("Idle"));
	const UAnimSequence* Death = EvsVisual::LoadMannequinAnim(TEXT("Death"));
	if (!TestTrue(TEXT("行動と動きを用意できる"), AttackIndex != INDEX_NONE && IdleIndex != INDEX_NONE && Idle && Death))
	{
		return false;
	}
	const AEvsUnitVisualizer* Visualizer = nullptr;
	// 動かない人物を出して、描いている部品を試験で進められるようにする。
	auto SpawnBody = [&](const FEvsUnitSpawnParams& Params, int32& OutId)
	{
		OutId = Units->SpawnUnit(Params);
		World.Tick(3);
		Visualizer = HvFindVisualizer(World);
		USkeletalMeshComponent* Body = Visualizer ? const_cast<USkeletalMeshComponent*>(Visualizer->FindHuman(OutId)) : nullptr;
		if (Body)
		{
			HvPrepare(*Body);
			HvPose(*Body, 0.f);
		}
		return Body;
	};
	auto FighterAt = [&](double Y)
	{
		FEvsUnitSpawnParams Params = EvsAcc::Unit(EEvsTeam::Ally, 0.0, Y, AttackIndex);
		Params.IntervalSec = 6.f;
		Params.SpeedCm = 0.f;
		return Params;
	};
	auto SpawnDummy = [&](double Y)
	{
		FEvsUnitSpawnParams Params = EvsAcc::Unit(EEvsTeam::Enemy, 100.0, Y, IdleIndex);
		Params.MaxHp = 1.0e6f;
		Units->SpawnUnit(Params);
	};
	// 流している動きの名前が替わるまで進める。替わったこまの、前のこまとの姿勢のずれ（cm）。替わらなければ負。
	auto GapAtChange = [&](USkeletalMeshComponent& Body, TFunctionRef<FString()> Name)
	{
		const FString Old = Name();
		for (int32 Frame = 0; Frame < 60 * 8; ++Frame)
		{
			const double Gap = HvStepPose(World, Body);
			if (Name() != Old)
			{
				return Gap;
			}
		}
		return -1.0;
	};
	auto TestSmooth = [&](const TCHAR* What, double Gap)
	{
		TestTrue(FString::Printf(TEXT("%s（ずれ %.2f cm）"), What, Gap), Gap >= 0.0 && Gap < 1.0);
	};

	// 攻撃の始まりと、攻撃の途中で倒れたとき。
	int32 FighterId = 0;
	USkeletalMeshComponent* Fighter = SpawnBody(FighterAt(0.0), FighterId);
	if (!TestNotNull(TEXT("仲間を人の形で描く"), Fighter))
	{
		return false;
	}
	auto FighterMotion = [&]() { return HvPlaying(*Visualizer, FighterId); };
	TestEqual(TEXT("相手がいない間は待機"), FighterMotion(), Idle->GetName());
	SpawnDummy(0.0);
	TestSmooth(TEXT("攻撃を始めたこまで、姿勢が飛ばない"), GapAtChange(*Fighter, FighterMotion));
	TestTrue(TEXT("待機から攻撃の動きに替わっている"), FighterMotion() != Idle->GetName());
	for (int32 Frame = 0; Frame < 10; ++Frame)
	{
		HvStepPose(World, *Fighter);
	}
	HvHit(*Units, FighterId, 1.0e7f);
	TestSmooth(TEXT("攻撃の途中で倒れても、姿勢が飛ばない"), GapAtChange(*Fighter, FighterMotion));
	TestEqual(TEXT("倒れる動きになっている"), FighterMotion(), Death->GetName());

	// 攻撃の途中の人が消えて、同じ部品が別の人に替わる。空いた部品が 1 つだけになるよう、倒れた体が片付くのを待ってから始める。
	World.Tick(FMath::CeilToInt32((Death->GetPlayLength() + 1.5f) * 60.f));
	int32 LeaverId = 0;
	USkeletalMeshComponent* Shared = SpawnBody(FighterAt(5000.0), LeaverId);
	if (!TestNotNull(TEXT("次の仲間も人の形で描く"), Shared))
	{
		return false;
	}
	SpawnDummy(5000.0);
	GapAtChange(*Shared, [&]() { return HvPlaying(*Visualizer, LeaverId); });
	for (int32 Frame = 0; Frame < 10; ++Frame)
	{
		HvStepPose(World, *Shared);
	}
	const TArray<FTransform> LeaverPose = Shared->GetComponentSpaceTransforms();
	Units->DespawnUnit(LeaverId);
	FEvsUnitSpawnParams Newcomer = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 9000.0, IdleIndex);
	Newcomer.SpeedCm = 0.f;
	const int32 NewcomerId = Units->SpawnUnit(Newcomer);
	for (int32 Frame = 0; Frame < 5 && !Visualizer->FindHuman(NewcomerId); ++Frame)
	{
		World.Tick(1);
	}
	USkeletalMeshComponent* Plain = HvMakeBody(World.Wrapper.GetTestWorld(), EvsVisual::LoadMannequin(false), false);
	if (TestTrue(TEXT("空いた部品を、次の人に使う"), Visualizer->FindHuman(NewcomerId) == Shared) && TestNotNull(TEXT("比べる部品を作れる"), Plain))
	{
		HvPose(*Shared, 0.f);
		const TArray<FTransform> IdlePose = HvPlainPose(*Plain, Idle, Shared->GetPosition());
		TestTrue(TEXT("試験の前提：前の人の姿勢は、待機とはっきり違う"), HvGap(LeaverPose, IdlePose) > 5.0);
		TestTrue(FString::Printf(TEXT("次の人は、前の人の姿勢から混ざらない（ずれ %.2f cm）"), HvGap(IdlePose, Shared->GetComponentSpaceTransforms())), HvGap(IdlePose, Shared->GetComponentSpaceTransforms()) < 0.5);
	}

	// 専用のモデルの敵が食らったとき。
	FEvsTypeVisual Worm;
	Worm.Model = TEXT("/Game/Characters/Creatures/EyelessWorm/Meshes/SK_EyelessWorm");
	Worm.ModelHeightM = 1.1f;
	Units->SetTypeVisual(9193, Worm);
	FEvsUnitSpawnParams WormParams = EvsAcc::Unit(EEvsTeam::Enemy, 0.0, -20000.0, IdleIndex);
	WormParams.MaxHp = 1000.f;
	WormParams.TypeIndex = 9193;
	const int32 WormId = Units->SpawnUnit(WormParams);
	World.Tick(3);
	const FEvsCreatureBody* WormBody = Visualizer->FindCreature(WormId);
	USkeletalMeshComponent* WormMesh = WormBody ? Cast<USkeletalMeshComponent>(WormBody->Component) : nullptr;
	if (!TestNotNull(TEXT("敵を専用のモデルで描く"), WormMesh))
	{
		return false;
	}
	HvPrepare(*WormMesh);
	for (int32 Frame = 0; Frame < 30; ++Frame)
	{
		HvStepPose(World, *WormMesh);
	}
	auto WormMotion = [&]()
	{
		const FEvsCreatureBody* Found = Visualizer->FindCreature(WormId);
		return Found && Found->Playing ? Found->Playing->GetName() : FString();
	};
	HvHit(*Units, WormId, 10.f);
	TestSmooth(TEXT("専用のモデルの敵が食らっても、姿勢が飛ばない"), GapAtChange(*WormMesh, WormMotion));
	TestEqual(TEXT("食らいの動きになっている"), WormMotion(), FString(TEXT("AS_EyelessWorm_Hurt")));
	return true;
}

// 号令「この敵を攻める」で指した敵は、48 人の枠より遠くても人の形で描く。枠の数は増えない（DEC-348・370(2)）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHumanVisualFocusTest, "Evs.Mass.Visual.Focused", EvsHumanVisualFlags)
bool FEvsHumanVisualFocusTest::RunTest(const FString& Parameters)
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
	if (!UEvsUnitSubsystem::ShouldShowVisuals())
	{
		AddInfo(TEXT("この起動では見た目を作らない。描き方は確かめない"));
		return true;
	}
	const int32 IdleIndex = EvsAcc::Register(*Units, EvsAcc::OneAction(TEXT("hv_focus_idle"), EEvsAction::HoldPosition));
	const int32 PersonId = 100;
	FEvsUnitSpawnParams Companion = EvsAcc::Unit(EEvsTeam::Ally, 0.0, 0.0, IdleIndex);
	Companion.PersonId = PersonId;
	Units->SpawnUnit(Companion);
	const int32 Limit = AEvsUnitVisualizer::MaxBodiesPerTeam;
	int32 FarthestId = 0;
	for (int32 I = 0; I < Limit + 12; ++I)
	{
		FarthestId = Units->SpawnUnit(EvsAcc::Unit(EEvsTeam::Enemy, 300.0 * (I + 1), 0.0, IdleIndex));
	}
	World.Tick(3);
	const AEvsUnitVisualizer* Visualizer = HvFindVisualizer(World);
	if (!TestNotNull(TEXT("見た目の部品がある"), Visualizer))
	{
		return false;
	}
	TestEqual(TEXT("人の形の敵は 48 人まで"), Visualizer->GetHumanCount(EEvsTeam::Enemy), Limit);
	TestNull(TEXT("いちばん遠い敵は、人の形でない"), Visualizer->FindHuman(FarthestId));
	Units->SetPersonOrders({ { PersonId, EEvsPartyOrder::Attack } });
	TestTrue(TEXT("いちばん遠い敵を指せる"), Units->SetPersonFocus(PersonId, FarthestId));
	World.Tick(2);
	TestNotNull(TEXT("指した敵は、遠くても人の形になる"), Visualizer->FindHuman(FarthestId));
	TestEqual(TEXT("人の形の数は増えない"), Visualizer->GetHumanCount(EEvsTeam::Enemy), Limit);
	TestEqual(TEXT("敵は全員、足元の円盤か柱で描かれている"), Visualizer->GetInstanceCount(EEvsTeam::Enemy), Limit + 12);
	Units->SetPersonOrders({ { PersonId, EEvsPartyOrder::Follow } });
	World.Tick(2);
	TestNull(TEXT("号令をやめると、いつもの描き方へ戻る"), Visualizer->FindHuman(FarthestId));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
