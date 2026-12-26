// 戦闘の進行（仕様書 07.01）の受入の試験。各節の「受入条件案」のうち、いまの実装（DEC-175・176）で外から確かめられるものを確かめる。
// 確かめるのは外から見える結果だけ：戦闘中かどうか（IsInBattle）、近くの敵の数、始まり・終わりの知らせの回数、倒した数、お金、ゲームオーバー。
// 採っていない案（参加者 ID・結果 ID・開始要求の記録・部隊単位の参加・撤退を結果として確定する、など）は、ここでは確かめない。
// 「にげる」はコマンドにしない（DEC-175 ④）。敵から離れ続けると戦闘が終わる（DEC-176 ③）ことだけを確かめる。
#include "Misc/AutomationTest.h"
#include "EvsTestTiming.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsBattleSubsystem.h"
#include "EvsGameSubsystems.h"
#include "EvsGameRules.h"
#include "EvsGameFramework.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsBattleAcceptFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	using EvsTestTiming::FrameSec;	// 共通の刻み（EvsTestTiming.h）
	constexpr float BigHp = 1000000.f;

	// 試験用のゲーム世界と、主人公の位置・人物の出し入れ・時間を進める道具。
	// 試験の世界には主人公のアクターがいないので、主人公の位置は SetLeaderLocation で決める（場面の人物から 1km 離す）。
	struct FBattleRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		UEvsUnitSubsystem* Units = nullptr;
		UEvsBattleSubsystem* Battle = nullptr;
		UEvsScreenFlowSubsystem* Flow = nullptr;
		UEvsInventorySubsystem* Inventory = nullptr;
		const UEvsMasterDataSubsystem* Master = nullptr;
		FVector Leader = FVector::ZeroVector;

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
			Units = World->GetSubsystem<UEvsUnitSubsystem>();
			Battle = World->GetSubsystem<UEvsBattleSubsystem>();
			Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
			UGameInstance* GameInstance = World->GetGameInstance();
			Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
			Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
			const bool bReady = Test.TestNotNull(TEXT("人物の表"), Units) && Test.TestNotNull(TEXT("戦闘"), Battle) && Test.TestNotNull(TEXT("画面の流れ"), Flow)
				&& Test.TestNotNull(TEXT("持ち物"), Inventory) && Test.TestNotNull(TEXT("マスターデータ"), Master);
			if (!bReady)
			{
				Wrapper.ForwardErrorMessages(&Test);
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			Leader = Units->GetLeaderLocation() + FVector(0.0, -100000.0, 0.0);
			Units->SetLeaderLocation(Leader);
			return true;
		}

		void Close(FAutomationTestBase& Test)
		{
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}

		// 主人公の位置を保ったまま、Sec 秒進める。
		void Tick(float Sec)
		{
			const int32 Frames = FMath::CeilToInt(Sec / FrameSec);
			for (int32 Frame = 0; Frame < Frames; ++Frame)
			{
				Units->SetLeaderLocation(Leader);
				Wrapper.TickTestWorld(FrameSec);
			}
		}

		const FEvsUnitTypeDef* Type(const TCHAR* Id, int32& OutIndex) const
		{
			OutIndex = INDEX_NONE;
			return Master->Get().FindUnitType(Id, &OutIndex);
		}

		// 動かず、攻めもしない、とても丈夫な敵（Offset は主人公からの距離 cm）。
		int32 SpawnEnemy(int32 TypeIndex, const FVector& Offset, float Hp = BigHp)
		{
			FEvsUnitSpawnParams Params;
			Params.Team = EEvsTeam::Enemy;
			Params.TypeIndex = TypeIndex;
			Params.Location = Leader + Offset;
			Params.MaxHp = Hp;
			Params.Attack = 0.f;
			Params.SpeedCm = 0.f;
			if (Master->Get().UnitTypes.IsValidIndex(TypeIndex))
			{
				const FEvsUnitTypeDef& T = Master->Get().UnitTypes[TypeIndex];
				Params.AggroCm = T.AggroM * 100.f;
				Params.AggroKeepScale = T.AggroKeepScale;
				Params.HiddenRevealCm = T.HiddenRevealM * 100.f;
			}
			return Units->SpawnUnit(Params);
		}

		// 動かず、攻めもしない味方（主人公の代わりに、隠れた敵を現れさせる・同時に倒れる相手になる）。
		int32 SpawnAlly(int32 TypeIndex, const FVector& Offset, float Hp = BigHp, bool bLeaderLike = false)
		{
			FEvsUnitSpawnParams Params;
			Params.Team = EEvsTeam::Ally;
			Params.TypeIndex = TypeIndex;
			Params.Location = Leader + Offset;
			Params.MaxHp = Hp;
			Params.Attack = 0.f;
			Params.SpeedCm = 0.f;
			Params.bActorDriven = bLeaderLike;
			return Units->SpawnUnit(Params);
		}

		void Remove(int32 UnitId)
		{
			Units->DespawnUnit(UnitId);
		}

		void MoveUnit(int32 UnitId, const FVector& Offset)
		{
			Units->SetUnitLocation(UnitId, Leader + Offset);
		}

		// 戦闘が終わった状態（探索中）になるまで進める。
		void SettleToExploring()
		{
			Tick(4.f);
		}
	};
}

// 07.01 の距離の決まり：敵ごとの気づく距離の内側にいれば戦闘、すべての敵の距離の外へ出れば逃げたことになる（DEC-176 ③）。
// 戦闘の範囲を 40m に固定していたとき、60m で気づくアイスナイト（DEC-229 の (13)）が相手だと、気づかれているのに戦闘にならなかった。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBattleRangeAcceptanceTest, "Evs.Game.Battle.Acceptance.Range", EvsBattleAcceptFlags)
bool FEvsBattleRangeAcceptanceTest::RunTest(const FString& Parameters)
{
	// 計算：始まる距離は気づく距離、戦闘中の保つ距離は見失う距離（気づく距離 × 倍率）。
	TestEqual(TEXT("戦闘の前：ふつうの敵は気づく距離"), EvsBattle::EnemyHoldRadiusCm(4000.f, 1.f, false), 4000.f);
	TestEqual(TEXT("戦闘の前：アイスナイトも気づく距離（60m）で始まる"), EvsBattle::EnemyHoldRadiusCm(6000.f, 1.5f, false), 6000.f);
	TestEqual(TEXT("戦闘中：アイスナイトは見失う距離（90m）まで保つ"), EvsBattle::EnemyHoldRadiusCm(6000.f, 1.5f, true), 9000.f);
	TestEqual(TEXT("戦闘中：ふつうの敵は気づく距離のまま"), EvsBattle::EnemyHoldRadiusCm(4000.f, 1.f, true), 4000.f);

	FBattleRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	int32 GruntIndex = INDEX_NONE;
	int32 KnightIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Rig.Type(TEXT("enemy_grunt"), GruntIndex);
	const FEvsUnitTypeDef* Knight = Rig.Type(TEXT("mon_026"), KnightIndex);
	if (TestNotNull(TEXT("敵の種類 enemy_grunt がある"), Grunt) && TestNotNull(TEXT("アイスナイト（mon_026）がある"), Knight)
		&& TestTrue(TEXT("アイスナイトは以前の戦闘の範囲 40m より遠くで気づき、見失う距離はさらに遠い"), Knight->AggroM > 40.f && Knight->AggroKeepScale > 1.f))
	{
		const float GruntAggro = Grunt->AggroM * 100.f;
		const float KnightAggro = Knight->AggroM * 100.f;
		const float KnightKeep = KnightAggro * Knight->AggroKeepScale;

		Rig.SettleToExploring();
		TestFalse(TEXT("敵がいないあいだは探索中"), Rig.Battle->IsInBattle());

		// ふつうの敵：気づく距離の少し外では始まらず、少し内では始まる。
		const int32 GruntId = Rig.SpawnEnemy(GruntIndex, FVector(GruntAggro + 500.f, 0.0, 0.0));
		Rig.Tick(1.f);
		TestFalse(TEXT("敵の気づく距離の 5m 外では、戦闘は始まらない"), Rig.Battle->IsInBattle());
		TestEqual(TEXT("距離の外の敵は、近くの敵に数えない"), Rig.Battle->GetNearbyEnemyCount(), 0);
		Rig.MoveUnit(GruntId, FVector(GruntAggro - 500.f, 0.0, 0.0));
		Rig.Tick(0.5f);
		TestTrue(TEXT("敵の気づく距離の 5m 内に入ると、戦闘が始まる"), Rig.Battle->IsInBattle());
		TestEqual(TEXT("近くの敵が 1 人"), Rig.Battle->GetNearbyEnemyCount(), 1);
		// 逃げる：敵の気づく距離の外へ出て 3 秒（LeaveDelaySec）たつと終わる。それまでは戦闘中。
		Rig.MoveUnit(GruntId, FVector(GruntAggro + 500.f, 0.0, 0.0));
		Rig.Tick(2.f);
		TestTrue(TEXT("敵の距離の外へ出ても、3 秒たつまでは戦闘中"), Rig.Battle->IsInBattle());
		Rig.Tick(1.5f);
		TestFalse(TEXT("3 秒たつと戦闘が終わる（逃げた）"), Rig.Battle->IsInBattle());
		Rig.Remove(GruntId);

		// アイスナイト：60m で気づき、いったん始まれば 90m まで保つ。
		const int32 KnightId = Rig.SpawnEnemy(KnightIndex, FVector((KnightAggro + KnightKeep) * 0.5f, 0.0, 0.0));
		Rig.Tick(1.f);
		TestFalse(TEXT("アイスナイトの 60m の外（75m）では、まだ気づかれていないので戦闘は始まらない"), Rig.Battle->IsInBattle());
		Rig.MoveUnit(KnightId, FVector(KnightAggro - 500.f, 0.0, 0.0));
		Rig.Tick(0.5f);
		TestTrue(TEXT("アイスナイトの 60m の内側（55m）で戦闘が始まる（以前の 40m 固定では始まらなかった）"), Rig.Battle->IsInBattle());
		Rig.MoveUnit(KnightId, FVector((KnightAggro + KnightKeep) * 0.5f, 0.0, 0.0));
		Rig.Tick(5.f);
		TestTrue(TEXT("戦闘中は、見失う距離（90m）の内側の 75m なら、5 秒たっても戦闘が続く"), Rig.Battle->IsInBattle());
		Rig.MoveUnit(KnightId, FVector(KnightKeep + 500.f, 0.0, 0.0));
		Rig.Tick(3.5f);
		TestFalse(TEXT("見失う距離の外（95m）へ出て 3 秒たつと、戦闘が終わる"), Rig.Battle->IsInBattle());
		Rig.MoveUnit(KnightId, FVector((KnightAggro + KnightKeep) * 0.5f, 0.0, 0.0));
		Rig.Tick(1.f);
		TestFalse(TEXT("終わったあとは、また 60m の内側へ入るまで始まらない（75m では始まらない）"), Rig.Battle->IsInBattle());
		Rig.Remove(KnightId);
	}
	Rig.Close(*this);
	return true;
}

// しおかぜのふえ（DEC-417(1)）：感知と同じ倍率が、戦闘の始まる距離にも掛かる。ボスには掛からない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBattleSeaQuietTest, "Evs.Game.Battle.SeaQuiet", EvsBattleAcceptFlags)
bool FEvsBattleSeaQuietTest::RunTest(const FString& Parameters)
{
	FBattleRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	const TSet<FName> Bosses = {
		TEXT("mon_r010"), TEXT("mon_r044"), TEXT("mon_r092"), TEXT("mon_r094"), TEXT("mon_r095"), TEXT("mon_r096"), TEXT("mon_r097"), TEXT("mon_r098"),
		TEXT("mon_r099"), TEXT("mon_r100"), TEXT("mon_r101"), TEXT("mon_r102"), TEXT("mon_boss_sea_serpent"), TEXT("mon_boss_star_giant"), TEXT("ch07_light_guardian"), TEXT("ch08_zone") };
	int32 Marked = 0;
	for (const FEvsUnitTypeDef& UnitType : Rig.Master->Get().UnitTypes)
	{
		Marked += UnitType.Boss ? 1 : 0;
		TestEqual(*FString::Printf(TEXT("種類 %s：ボスの印（ラゴンの影には無い）"), *UnitType.Id.ToString()), UnitType.Boss, Bosses.Contains(UnitType.Id));
	}
	TestEqual(TEXT("ボスの印は 16 種"), Marked, 16);

	int32 GruntIndex = INDEX_NONE;
	int32 BossIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Rig.Type(TEXT("enemy_grunt"), GruntIndex);
	const FEvsUnitTypeDef* Boss = Rig.Type(TEXT("mon_r010"), BossIndex);
	if (TestTrue(TEXT("ふつうの敵とボスは、どちらも 35m で気づく"), Grunt && Boss && Grunt->AggroM == 35.f && Boss->AggroM == 35.f))
	{
		TestTrue(TEXT("ボスを出すと、印が渡る"), EvsGameplay::MakeSpawnParams(*Boss, BossIndex, 1, INDEX_NONE, FEvsEquipBonus()).bBoss);
		Rig.SettleToExploring();
		const FVector At20M(2000.0, 0.0, 0.0);
		Rig.Units->SetEnemyNoticeScale(0.5f);
		const int32 GruntId = Rig.SpawnEnemy(GruntIndex, At20M);
		Rig.Tick(1.f);
		TestTrue(TEXT("倍率 0.5：20m の敵では戦闘が始まらない"), !Rig.Battle->IsInBattle() && Rig.Battle->GetNearbyEnemyCount() == 0);
		Rig.Units->SetEnemyNoticeScale(1.f);
		Rig.Tick(0.5f);
		TestTrue(TEXT("倍率 1：同じ敵で戦闘が始まる"), Rig.Battle->IsInBattle());
		Rig.Units->SetEnemyNoticeScale(0.5f);
		Rig.Tick(4.f);
		TestFalse(TEXT("戦闘中に 0.5 になれば、見失って終わる"), Rig.Battle->IsInBattle());
		Rig.Remove(GruntId);
		Rig.SpawnEnemy(BossIndex, At20M);
		Rig.Tick(1.f);
		TestTrue(TEXT("ボスなら、0.5 でも戦闘が始まる"), Rig.Battle->IsInBattle());
	}
	Rig.Close(*this);
	return true;
}

// ボスと最後の敵の曲の場面（DEC-345）：気づく距離に入ったボスで替わり、同じ戦闘の間は下がらず、戦闘が終わると戻る。
// 曲はまだ足していないので、鳴る曲はふつうの戦闘の曲のまま（代わりの曲。決まりは Evs.Game.Audio.Scene.Rule）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBattleBossSceneTest, "Evs.Game.Battle.BossScene", EvsBattleAcceptFlags)
bool FEvsBattleBossSceneTest::RunTest(const FString& Parameters)
{
	FBattleRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UGameInstance* GameInstance = Rig.World->GetGameInstance();
	UEvsAudioSubsystem* Audio = GameInstance ? GameInstance->GetSubsystem<UEvsAudioSubsystem>() : nullptr;
	int32 GruntIndex = INDEX_NONE;
	int32 BossIndex = INDEX_NONE;
	int32 ZoneIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Rig.Type(TEXT("enemy_grunt"), GruntIndex);
	const FEvsUnitTypeDef* Boss = Rig.Type(TEXT("mon_r010"), BossIndex);
	const FEvsUnitTypeDef* Zone = Rig.Type(TEXT("ch08_zone"), ZoneIndex);
	if (TestNotNull(TEXT("音の仕組み"), Audio) && TestTrue(TEXT("ふつうの敵・ボス・ゾーンの種類がある"), Grunt && Boss && Zone))
	{
		const FName BattleScene(TEXT("Battle"));
		const FName BossScene(TEXT("Boss"));
		const FName FinalScene(TEXT("FinalBoss"));
		auto Near = [](const FEvsUnitTypeDef& Type) { return FVector(Type.AggroM * 50.f, 0.0, 0.0); };	// 気づく距離の半分
		Rig.SettleToExploring();
		TestTrue(TEXT("戦闘の外では、相手の格は「ふつう」"), !Rig.Battle->IsInBattle() && Rig.Battle->GetBattleFoe() == EvsAudio::EFoe::Normal);

		// ふつうの敵だけなら、ふつうの戦闘。遠くのボスは数えない。
		const int32 GruntId = Rig.SpawnEnemy(GruntIndex, Near(*Grunt));
		const int32 BossId = Rig.SpawnEnemy(BossIndex, FVector(0.0, EvsBattle::EnemyHoldRadiusCm(Boss->AggroM * 100.f, Boss->AggroKeepScale, true) + 2000.f, 0.0));
		Rig.Tick(0.5f);
		TestEqual(TEXT("ふつうの敵との戦いは、ふつうの戦闘の場面（気づいていないボスは数えない）"), Audio->GetScene(), BattleScene);
		const FName BattleMusic = Audio->GetCurrentMusic();
		TestFalse(TEXT("戦闘の曲がある"), BattleMusic.IsNone());

		// ボスが加わると、ボスの場面。曲を当てていないので、曲は替わらない。
		Rig.MoveUnit(BossId, FVector(0.0, Boss->AggroM * 50.f, 0.0));
		Rig.Tick(0.5f);
		TestEqual(TEXT("ボスが加わると、ボスの場面"), Audio->GetScene(), BossScene);
		TestEqual(TEXT("ボスの曲を当てていない間は、戦闘の曲のまま"), Audio->GetCurrentMusic(), EvsAudio::MusicForScene(Rig.Master->Get().Audio, BossScene));

		// ボスが消えても、同じ戦闘の間はボスの場面のまま（次の姿が出るまでの間など）。
		Rig.Remove(BossId);
		Rig.Tick(4.f);
		TestTrue(TEXT("ふつうの敵が残り、戦闘が続く"), Rig.Battle->IsInBattle());
		TestEqual(TEXT("同じ戦闘の間は、ボスの場面のまま"), Audio->GetScene(), BossScene);
		Rig.Remove(GruntId);
		Rig.Tick(4.f);
		TestTrue(TEXT("戦闘が終わると、相手の格は「ふつう」へ戻る"), !Rig.Battle->IsInBattle() && Rig.Battle->GetBattleFoe() == EvsAudio::EFoe::Normal);
		TestTrue(TEXT("戦闘が終わると、戦闘の場面ではない"), Audio->GetScene() != BossScene && Audio->GetScene() != BattleScene);
		const int32 SecondId = Rig.SpawnEnemy(GruntIndex, Near(*Grunt));
		Rig.Tick(0.5f);
		TestEqual(TEXT("次のふつうの戦いは、ふつうの戦闘の場面"), Audio->GetScene(), BattleScene);
		Rig.Remove(SecondId);
		Rig.Tick(4.f);

		// 最後の敵は、始めから最後の敵の場面。
		const int32 ZoneId = Rig.SpawnEnemy(ZoneIndex, Near(*Zone));
		Rig.Tick(0.5f);
		TestEqual(TEXT("ゾーンとの戦いは、最後の敵の場面"), Audio->GetScene(), FinalScene);
		Rig.Remove(ZoneId);
		Rig.Tick(4.f);
		TestFalse(TEXT("後片付け：戦闘は終わる"), Rig.Battle->IsInBattle());
	}
	Rig.Close(*this);
	return true;
}

// U18：隠れている敵（サンドマン・サンドワーム）は、現れるまで人物の表に入らない。だから戦闘の始まりにも終わりにも数えない。現れたら数える。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBattleHiddenAcceptanceTest, "Evs.Game.Battle.Acceptance.Hidden", EvsBattleAcceptFlags)
bool FEvsBattleHiddenAcceptanceTest::RunTest(const FString& Parameters)
{
	FBattleRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	int32 GruntIndex = INDEX_NONE;
	int32 SandmanIndex = INDEX_NONE;
	int32 WormIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Rig.Type(TEXT("enemy_grunt"), GruntIndex);
	const FEvsUnitTypeDef* Sandman = Rig.Type(TEXT("mon_046"), SandmanIndex);
	const FEvsUnitTypeDef* Worm = Rig.Type(TEXT("mon_r013"), WormIndex);
	if (TestNotNull(TEXT("敵の種類 enemy_grunt がある"), Grunt) && TestNotNull(TEXT("サンドマン（mon_046）がある"), Sandman) && TestNotNull(TEXT("サンドワーム（mon_r013）がある"), Worm)
		&& TestTrue(TEXT("サンドマン 5m・サンドワーム 2m まで近づくと現れる"), Sandman->HiddenRevealM == 5.f && Worm->HiddenRevealM == 2.f))
	{
		Rig.SettleToExploring();
		TestFalse(TEXT("始めは探索中"), Rig.Battle->IsInBattle());

		// 隠れたサンドマンが 10m 先にいても、戦闘は始まらない。
		const int32 SandId = Rig.SpawnEnemy(SandmanIndex, FVector(1000.0, 0.0, 0.0));
		Rig.Tick(5.f);
		TestFalse(TEXT("サンドマンは 10m 先で隠れている"), Rig.Units->IsUnitRevealed(SandId));
		TestFalse(TEXT("隠れた敵が近くにいても、戦闘は始まらない"), Rig.Battle->IsInBattle());
		TestEqual(TEXT("隠れた敵は、近くの敵に数えない"), Rig.Battle->GetNearbyEnemyCount(), 0);

		// ほかの敵と戦っているあいだも、隠れた敵は数えない。その敵がいなくなれば、隠れた敵が残っていても戦闘は終わる。
		const int32 GruntId = Rig.SpawnEnemy(GruntIndex, FVector(2000.0, 0.0, 0.0));
		Rig.Tick(0.5f);
		TestTrue(TEXT("ふつうの敵が近づけば、戦闘が始まる"), Rig.Battle->IsInBattle());
		TestEqual(TEXT("近くの敵に数えるのは、隠れていないふつうの敵 1 人だけ"), Rig.Battle->GetNearbyEnemyCount(), 1);
		Rig.Remove(GruntId);
		Rig.Tick(3.5f);
		TestFalse(TEXT("隠れた敵だけが近くに残っているとき、戦闘は終わる"), Rig.Battle->IsInBattle());
		TestFalse(TEXT("そのあいだも、サンドマンは隠れたまま"), Rig.Units->IsUnitRevealed(SandId));

		// 近づく者（ここでは味方 1 人）が 5m 以内に入ると現れ、戦闘が始まる。
		const int32 NearId = Rig.SpawnAlly(GruntIndex, FVector(1300.0, 0.0, 0.0));
		Rig.Tick(0.5f);
		TestTrue(TEXT("5m 以内に近づかれたサンドマンは現れる"), Rig.Units->IsUnitRevealed(SandId));
		TestTrue(TEXT("現れた敵は戦闘に数えられ、戦闘が始まる"), Rig.Battle->IsInBattle() && Rig.Battle->GetNearbyEnemyCount() == 1);
		Rig.Remove(NearId);
		Rig.Remove(SandId);
		Rig.Tick(4.f);
		TestFalse(TEXT("後片付け：敵がいなくなれば戦闘は終わる"), Rig.Battle->IsInBattle());

		// サンドワーム：2m まで近づかれないと出てこない。3m では隠れたまま、戦闘にならない。
		const int32 WormId = Rig.SpawnEnemy(WormIndex, FVector(1000.0, 0.0, 0.0));
		const int32 WormNearId = Rig.SpawnAlly(GruntIndex, FVector(1300.0, 0.0, 0.0));
		Rig.Tick(2.f);
		TestFalse(TEXT("サンドワームは 3m 先の相手には出てこない"), Rig.Units->IsUnitRevealed(WormId));
		TestFalse(TEXT("出てこないサンドワームでは、戦闘は始まらない"), Rig.Battle->IsInBattle());
		Rig.MoveUnit(WormNearId, FVector(1150.0, 0.0, 0.0));
		Rig.Tick(0.5f);
		TestTrue(TEXT("1.5m まで近づくと本体が出て、戦闘が始まる"), Rig.Units->IsUnitRevealed(WormId) && Rig.Battle->IsInBattle());
	}
	Rig.Close(*this);
	return true;
}

// 倒した敵の落とし物（利用者の決定 2026-12-06「落とす（確率は仮で一律）」）：落とす品を持つ敵だけが、確率で品を落とす。
// 持ち物がいっぱいなら受け取れず（品は消える）、お金は出る。確率と種は試験で決める（SetDropChance・SetDropSeed）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBattleDropAcceptanceTest, "Evs.Game.Drop.Acceptance.Kill", EvsBattleAcceptFlags)
bool FEvsBattleDropAcceptanceTest::RunTest(const FString& Parameters)
{
	FBattleRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	int32 GruntIndex = INDEX_NONE;
	int32 DropperIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Rig.Type(TEXT("enemy_grunt"), GruntIndex);
	const FEvsUnitTypeDef* Dropper = Rig.Type(TEXT("mon_002"), DropperIndex);	// ラドッグ：がんやく（丸薬）を落とす
	if (TestNotNull(TEXT("落とさない敵 enemy_grunt がある"), Grunt) && TestNotNull(TEXT("落とす敵 mon_002 がある"), Dropper)
		&& TestTrue(TEXT("mon_002 の落とす品は potion（がんやく）"), Dropper->DropItemId == FName(TEXT("potion"))) && TestTrue(TEXT("enemy_grunt は落とす品を持たない"), Grunt->DropItemId.IsNone()))
	{
		const FName Potion(TEXT("potion"));
		Rig.SettleToExploring();
		auto KillOne = [&Rig, GruntIndex](int32 TypeIndex)
		{
			const int32 Enemy = Rig.SpawnEnemy(TypeIndex, FVector(2000.0, 0.0, 0.0), 100.f);
			const int32 Ally = Rig.SpawnAlly(GruntIndex, FVector(2100.0, 0.0, 0.0));
			Rig.Tick(0.5f);
			FVector EnemyAt = FVector::ZeroVector;
			if (Rig.Units->GetUnitLocation(Enemy, EnemyAt))
			{
				Rig.Units->QueueAreaAttack(EnemyAt, 100.f, EEvsTeam::Ally, 1000000.f, Ally);
			}
			Rig.Tick(0.3f);
			Rig.Remove(Ally);
			Rig.Tick(0.1f);
		};
		auto LatestNotice = [&Rig]() -> FString
		{
			TArray<FString> Recent;
			if (UEvsNoticeSubsystem* Notice = Rig.World->GetGameInstance()->GetSubsystem<UEvsNoticeSubsystem>())
			{
				Notice->GetRecent(1, Recent);
			}
			return Recent.Num() > 0 ? Recent[0] : FString();
		};

		// 確率 1：落とす品を持つ敵を倒すと、がんやくが 1 個増え、お知らせが出る。お金も出る。
		Rig.Battle->SetDropChance(1.f);
		int32 PotionBefore = Rig.Inventory->GetCount(Potion);
		int32 GoldBefore = Rig.Inventory->GetState().Gold;
		int32 KillsBefore = Rig.Battle->GetTotalKills();
		KillOne(DropperIndex);
		TestEqual(TEXT("敵を 1 人倒した"), Rig.Battle->GetTotalKills(), KillsBefore + 1);
		TestEqual(TEXT("確率 1 で落とす敵を倒すと、がんやくが 1 個増える"), Rig.Inventory->GetCount(Potion), PotionBefore + 1);
		TestEqual(TEXT("お金も出る"), Rig.Inventory->GetState().Gold, GoldBefore + static_cast<int32>(Dropper->GoldReward));
		TestTrue(TEXT("お知らせに「がんやく を手に入れた」が出る"), LatestNotice().Contains(TEXT("がんやく を手に入れた")));

		// 落とす品を持たない敵は、確率 1 でも何も落とさない。
		const int32 KindsBefore = Rig.Inventory->GetState().Items.Num();
		const int32 PotionMid = Rig.Inventory->GetCount(Potion);
		KillOne(GruntIndex);
		TestEqual(TEXT("落とす品の無い敵を倒しても、持ち物の種類は増えない"), Rig.Inventory->GetState().Items.Num(), KindsBefore);
		TestEqual(TEXT("落とす品の無い敵を倒しても、がんやくは増えない"), Rig.Inventory->GetCount(Potion), PotionMid);

		// 確率 0：落とす敵を倒しても落とさない。
		Rig.Battle->SetDropChance(0.f);
		KillOne(DropperIndex);
		TestEqual(TEXT("確率 0 なら、落とす敵を倒しても何も落ちない"), Rig.Inventory->GetCount(Potion), PotionMid);

		// 持ち物がいっぱい（同じ品が 99 個）：受け取れず 99 個のまま。お金は出る。お知らせで知らせる。
		Rig.Battle->SetDropChance(1.f);
		Rig.Inventory->AddItem(Potion, EvsInventory::MaxStack - Rig.Inventory->GetCount(Potion));
		TestEqual(TEXT("がんやくが 99 個になった"), Rig.Inventory->GetCount(Potion), EvsInventory::MaxStack);
		GoldBefore = Rig.Inventory->GetState().Gold;
		KillOne(DropperIndex);
		TestEqual(TEXT("持ち物がいっぱいのときは 99 個のまま（増えない・減らない）"), Rig.Inventory->GetCount(Potion), EvsInventory::MaxStack);
		TestEqual(TEXT("いっぱいでも、お金は出る"), Rig.Inventory->GetState().Gold, GoldBefore + static_cast<int32>(Dropper->GoldReward));
		TestTrue(TEXT("お知らせで、いっぱいで受け取れなかったことを知らせる"), LatestNotice().Contains(TEXT("持ち物がいっぱい")) && LatestNotice().Contains(TEXT("がんやく")));
	}
	Rig.Close(*this);
	return true;
}

// 07.01.01.01（二重に始まらない）・07.01.02.01（増援が合流しても 1 つの戦闘）・07.01.03.01（最後の敵の撃破と味方の戦闘不能が同時）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBattleLifecycleAcceptanceTest, "Evs.Game.Battle.Acceptance.Lifecycle", EvsBattleAcceptFlags)
bool FEvsBattleLifecycleAcceptanceTest::RunTest(const FString& Parameters)
{
	FBattleRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	int32 GruntIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Rig.Type(TEXT("enemy_grunt"), GruntIndex);
	int32 StartEvents = 0;
	int32 EndEvents = 0;
	FDelegateHandle Handle = Rig.Battle->OnBattleStateChanged.AddLambda([&StartEvents, &EndEvents](bool bInBattle)
	{
		(bInBattle ? StartEvents : EndEvents) += 1;
	});
	if (TestNotNull(TEXT("敵の種類 enemy_grunt がある"), Grunt) && TestTrue(TEXT("enemy_grunt は倒すとお金がもらえる"), Grunt->GoldReward > 0))
	{
		const float Reach = Grunt->AggroM * 100.f;
		Rig.SettleToExploring();
		TestEqual(TEXT("始めは戦闘の知らせが出ていない"), StartEvents + EndEvents, 0);

		// 二重に始まらない：複数の敵を同時に発見しても、戦闘の始まりは 1 回だけ。続けて時間が進んでも増えない。
		const FVector OriginalLeader = Rig.Leader;
		TArray<int32> GroupOne;
		GroupOne.Add(Rig.SpawnEnemy(GruntIndex, FVector(2000.0, 0.0, 0.0)));
		GroupOne.Add(Rig.SpawnEnemy(GruntIndex, FVector(2200.0, 300.0, 0.0)));
		GroupOne.Add(Rig.SpawnEnemy(GruntIndex, FVector(2400.0, -300.0, 0.0)));
		Rig.Tick(1.f);
		TestTrue(TEXT("3 人を同時に発見すると、戦闘になる"), Rig.Battle->IsInBattle());
		TestEqual(TEXT("参加している敵は 3 人"), Rig.Battle->GetNearbyEnemyCount(), 3);
		TestEqual(TEXT("戦闘の始まりの知らせは 1 回だけ"), StartEvents, 1);
		Rig.Tick(2.f);
		TestEqual(TEXT("戦闘が続いているあいだ、始まりの知らせは増えない（二重に始まらない）"), StartEvents, 1);
		TestEqual(TEXT("終わりの知らせもまだ無い"), EndEvents, 0);

		// 増援（別の群れ）が合流しても、戦闘は 1 つのまま。人数だけが増える。
		TArray<int32> GroupTwo;
		GroupTwo.Add(Rig.SpawnEnemy(GruntIndex, FVector(-2500.0, 0.0, 0.0)));
		GroupTwo.Add(Rig.SpawnEnemy(GruntIndex, FVector(-2700.0, 300.0, 0.0)));
		Rig.Tick(1.f);
		TestTrue(TEXT("増援が来ても戦闘中のまま"), Rig.Battle->IsInBattle());
		TestEqual(TEXT("参加している敵が 5 人になる"), Rig.Battle->GetNearbyEnemyCount(), 5);
		TestEqual(TEXT("増援の合流で、始まりの知らせは増えない（1 つの戦闘のまま）"), StartEvents, 1);
		TestEqual(TEXT("増援の合流で、終わりの知らせも出ない"), EndEvents, 0);

		// 一方の群れから離れても、もう一方の群れの距離の内側なら戦闘は続く。全群から離れて 3 秒で終わる（終わりは 1 回だけ）。
		Rig.Leader = OriginalLeader + FVector(-Reach * 0.7, 0.0, 0.0);
		Rig.Tick(4.f);
		TestEqual(TEXT("一方の群れの距離の外へ出ても、増援の群れが距離の内側なら参加している敵は 2 人"), Rig.Battle->GetNearbyEnemyCount(), 2);
		TestTrue(TEXT("そのまま戦闘が続く"), Rig.Battle->IsInBattle());
		TestEqual(TEXT("続いているあいだ、終わりの知らせは出ない"), EndEvents, 0);
		Rig.Leader = OriginalLeader + FVector(-Reach * 3.0, 0.0, 0.0);
		Rig.Tick(2.f);
		TestTrue(TEXT("全群の外へ出ても、3 秒たつまでは戦闘中"), Rig.Battle->IsInBattle());
		Rig.Tick(1.5f);
		TestFalse(TEXT("全群から離れて 3 秒たつと、戦闘が終わる"), Rig.Battle->IsInBattle());
		TestEqual(TEXT("終わりの知らせは 1 回だけ"), EndEvents, 1);
		TestEqual(TEXT("始まりの知らせは 1 回のまま"), StartEvents, 1);
		TestFalse(TEXT("逃げても、ゲームオーバーにはならない"), Rig.Flow->IsGameOver());
		for (const int32 UnitId : GroupOne)
		{
			Rig.Remove(UnitId);
		}
		for (const int32 UnitId : GroupTwo)
		{
			Rig.Remove(UnitId);
		}
		Rig.Leader = OriginalLeader;
		Rig.SettleToExploring();

		// 最後の敵の撃破と、味方の戦闘不能が同じ瞬間：報酬は敵を倒した分だけ 1 回、戦闘は終わり、ゲームオーバーにはならない。
		const int32 KillsBefore = Rig.Battle->GetTotalKills();
		const int32 GoldBefore = Rig.Inventory->GetState().Gold;
		const int32 StartsBefore = StartEvents;
		const int32 EndsBefore = EndEvents;
		const int32 LastEnemy = Rig.SpawnEnemy(GruntIndex, FVector(2000.0, 0.0, 0.0), 100.f);
		const int32 FallingAlly = Rig.SpawnAlly(GruntIndex, FVector(2100.0, 0.0, 0.0), 100.f);
		Rig.Tick(0.5f);
		TestTrue(TEXT("最後の 1 人の敵と戦っている"), Rig.Battle->IsInBattle() && Rig.Battle->GetNearbyEnemyCount() == 1);
		TestEqual(TEXT("この戦闘の始まりの知らせは 1 回"), StartEvents, StartsBefore + 1);
		FVector EnemyAt = FVector::ZeroVector;
		FVector AllyAt = FVector::ZeroVector;
		if (TestTrue(TEXT("敵と味方の位置が分かる"), Rig.Units->GetUnitLocation(LastEnemy, EnemyAt) && Rig.Units->GetUnitLocation(FallingAlly, AllyAt)))
		{
			Rig.Units->QueueAreaAttack(EnemyAt, 100.f, EEvsTeam::Ally, 1000000.f, FallingAlly);	// 味方が最後の敵を倒す
			Rig.Units->QueueAreaAttack(AllyAt, 100.f, EEvsTeam::Enemy, 1000000.f, LastEnemy);	// 同じ瞬間に、敵が味方を倒す
		}
		Rig.Tick(0.3f);
		float Hp = 0.f;
		float MaxHp = 0.f;
		TestTrue(TEXT("最後の敵が倒れた"), !Rig.Units->GetUnitHealth(LastEnemy, Hp, MaxHp) || Hp <= 0.f);
		TestTrue(TEXT("味方も同時に倒れた"), !Rig.Units->GetUnitHealth(FallingAlly, Hp, MaxHp) || Hp <= 0.f);
		TestEqual(TEXT("倒した敵の数は 1 人分だけ増える"), Rig.Battle->GetTotalKills(), KillsBefore + 1);
		TestEqual(TEXT("お金は倒した敵 1 人分だけ増える（報酬が二重にならず、味方が倒れても消えない）"), Rig.Inventory->GetState().Gold, GoldBefore + static_cast<int32>(Grunt->GoldReward));
		Rig.Tick(2.f);
		TestTrue(TEXT("最後の敵を倒した直後も、3 秒たつまでは戦闘中のまま"), Rig.Battle->IsInBattle());
		Rig.Tick(1.f);
		TestFalse(TEXT("最後の敵を倒して 3 秒たつと、戦闘が終わる"), Rig.Battle->IsInBattle());
		TestEqual(TEXT("終わりの知らせは 1 回だけ増える"), EndEvents, EndsBefore + 1);
		TestEqual(TEXT("この戦闘のあいだ、始まりの知らせは 1 回だけ"), StartEvents, StartsBefore + 1);
		TestFalse(TEXT("主人公ではない味方が倒れても、ゲームオーバーにならない"), Rig.Flow->IsGameOver());

		// 最後の敵の撃破と、主人公の戦闘不能が同じ瞬間：報酬は出て、ゲームオーバー（題名へ戻る。つづきから最後の保存へ）になる。
		const int32 KillsBeforeLeader = Rig.Battle->GetTotalKills();
		const int32 GoldBeforeLeader = Rig.Inventory->GetState().Gold;
		const int32 LastEnemy2 = Rig.SpawnEnemy(GruntIndex, FVector(2000.0, 0.0, 0.0), 100.f);
		const int32 FallingLeader = Rig.SpawnAlly(GruntIndex, FVector(2100.0, 0.0, 0.0), 100.f, true);
		Rig.Tick(0.5f);
		TestTrue(TEXT("主人公と最後の敵が向き合っている"), Rig.Battle->IsInBattle() && FallingLeader != 0);
		FVector EnemyAt2 = FVector::ZeroVector;
		FVector LeaderAt = FVector::ZeroVector;
		if (TestTrue(TEXT("敵と主人公の位置が分かる"), Rig.Units->GetUnitLocation(LastEnemy2, EnemyAt2) && Rig.Units->GetUnitLocation(FallingLeader, LeaderAt)))
		{
			Rig.Units->QueueAreaAttack(EnemyAt2, 100.f, EEvsTeam::Ally, 1000000.f, FallingLeader);
			Rig.Units->QueueAreaAttack(LeaderAt, 100.f, EEvsTeam::Enemy, 1000000.f, LastEnemy2);
		}
		Rig.Tick(0.3f);
		TestEqual(TEXT("敵を倒した数は増える"), Rig.Battle->GetTotalKills(), KillsBeforeLeader + 1);
		TestEqual(TEXT("お金も増える（主人公が倒れても、同じ瞬間に倒した敵の報酬は出る）"), Rig.Inventory->GetState().Gold, GoldBeforeLeader + static_cast<int32>(Grunt->GoldReward));
		TestFalse(TEXT("倒れてすぐは、まだゲームオーバーではない（3 秒待つ）"), Rig.Flow->IsGameOver());
		Rig.Tick(3.f);
		TestTrue(TEXT("3 秒たつと、題名へ戻るゲームオーバーになる"), Rig.Flow->IsGameOver() && Rig.Flow->GetState().Screen == EEvsScreen::Title);
	}
	Rig.Battle->OnBattleStateChanged.Remove(Handle);
	Rig.Close(*this);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
