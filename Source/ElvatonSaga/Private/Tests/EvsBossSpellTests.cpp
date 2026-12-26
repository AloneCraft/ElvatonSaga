// ボスの魔法（DEC-442。手引き 48）の試験：割り当ての表、アグーラの強さと動き、大きな体のボスの魔法が届くこと。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Bsp の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "EvsCombatMath.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags BspFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName BspAgura(TEXT("mon_r100"));
	constexpr float BspBigHp = 1000000.f;

	struct FBspRow
	{
		const TCHAR* Unit;
		const TCHAR* Spell;	// 空なら、魔法を使わない
	};
	// 決定 DEC-442 の表。
	const FBspRow BspRows[] = {
		{ TEXT("mon_r044"), TEXT("zan") },					// ザルマ
		{ TEXT("mon_r102"), TEXT("meta_flare") },			// アイラ
		{ TEXT("mon_r092"), TEXT("thunder") },				// エルダ
		{ TEXT("mon_r100"), TEXT("meta_thunder") },			// アグーラ
		{ TEXT("mon_r094"), TEXT("meta_thunder") },			// アラナス
		{ TEXT("mon_r099"), TEXT("meta_thunder") },			// デルラン（4）
		{ TEXT("mon_boss_sea_serpent"), TEXT("meta_flare") },	// シーサーペント
		{ TEXT("ch07_light_guardian"), TEXT("thunder") },	// 光の番人
		{ TEXT("ch08_zone"), TEXT("meta_thunder") },		// ゾーン
		{ TEXT("mon_r096"), TEXT("") }, { TEXT("mon_r097"), TEXT("") }, { TEXT("mon_r098"), TEXT("") },	// デルラン（1）〜（3）
		{ TEXT("mon_r095"), TEXT("") }, { TEXT("mon_r101"), TEXT("") },	// カロンの姿をしたもの（1）（2）
		{ TEXT("mon_r010"), TEXT("") },						// イド
		{ TEXT("mon_boss_star_giant"), TEXT("") } };		// 星の巨人（DEC-412・485）

	bool BspLoad(FAutomationTestBase& Test, FEvsMasterData& Data)
	{
		TArray<FString> Errors;
		if (Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors))
		{
			return true;
		}
		for (const FString& Error : Errors)
		{
			Test.AddError(Error);
		}
		return false;
	}

	// 場面を組み立てない素のワールドに、本物のデータの敵を出す道具。
	struct FBspWorld
	{
		FTestWorldWrapper Wrapper;
		IConsoleVariable* AutoBuild = nullptr;
		int32 SavedAutoBuild = 1;
		UEvsUnitSubsystem* Units = nullptr;

		bool Start(FAutomationTestBase& Test)
		{
			AutoBuild = IConsoleManager::Get().FindConsoleVariable(TEXT("evs.Scenario.AutoBuild"));
			if (AutoBuild)
			{
				SavedAutoBuild = AutoBuild->GetInt();
				AutoBuild->Set(0);
			}
			const bool bStarted = Wrapper.CreateTestWorld(EWorldType::Game) && Wrapper.BeginPlayInTestWorld();	// 仲間は入れない（出した敵と勝手に戦い、撃つ条件が変わるため）
			UWorld* World = Wrapper.GetTestWorld();
			Units = bStarted && World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
			if (!Test.TestNotNull(TEXT("試験用のワールドと、人物の表がある"), Units))
			{
				Wrapper.ForwardErrorMessages(&Test);
				return false;
			}
			return true;
		}

		~FBspWorld()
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

		void Tick(int32 Frames)
		{
			for (int32 Frame = 0; Frame < Frames; ++Frame)
			{
				Wrapper.TickTestWorld(1.f / 60.f);
			}
		}

		// 遊びと同じ道すじ（種類 → 生成の指定 → 魔法）で、原点に敵を出す。
		int32 SpawnFoe(const FEvsMasterData& Data, const FEvsUnitTypeDef& Type)
		{
			const FEvsBehaviorProgram* Program = Data.Behaviors.FindByPredicate([&Type](const FEvsBehaviorProgram& P) { return P.Name == Type.Behavior; });
			TArray<FString> Errors;
			const int32 Behavior = Program ? Units->RegisterBehaviorProgram(*Program, Errors) : INDEX_NONE;
			FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(Type, 0, 1, Behavior);
			Params.Team = EEvsTeam::Enemy;
			EvsGameplay::AddSpells(Params, Type, Data.Spells);
			Params.Location = FVector::ZeroVector;
			return Units->SpawnUnit(Params);
		}

		// 動かず、何もしない味方。bHero なら主人公の体と同じ印を付ける。
		int32 SpawnAlly(double X, double Y, float Defense, bool bHero = false)
		{
			FEvsUnitSpawnParams Params;
			Params.Team = EEvsTeam::Ally;
			Params.Location = FVector(X, Y, 0.0);
			Params.MaxHp = BspBigHp;
			Params.Attack = 0.f;
			Params.Defense = Defense;
			Params.Agility = 1000.f;	// 体当たりが出れば、よけることがある速さ
			Params.SpeedCm = 0.f;
			Params.RadiusCm = 40.f;
			Params.BehaviorIndex = INDEX_NONE;
			Params.bActorDriven = bHero;
			return Units->SpawnUnit(Params);
		}

		float Lost(int32 UnitId) const
		{
			float Hp = 0.f, MaxHp = 0.f;
			return Units->GetUnitHealth(UnitId, Hp, MaxHp) ? MaxHp - Hp : BspBigHp;
		}

		FVector At(int32 UnitId) const
		{
			FVector Location = FVector::ZeroVector;
			Units->GetUnitLocation(UnitId, Location);
			return Location;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBossSpellTableTest, "Evs.Game.BossSpell.Table", BspFlags)
bool FEvsBossSpellTableTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	if (!TestTrue(TEXT("GameData を読める"), BspLoad(*this, Data)))
	{
		return false;
	}
	TSet<FName> Listed;
	for (const FBspRow& Row : BspRows)
	{
		const FName Id(Row.Unit);
		Listed.Add(Id);
		const FEvsUnitTypeDef* Type = Data.FindUnitType(Id);
		if (!TestNotNull(FString::Printf(TEXT("%s がある"), Row.Unit), Type))
		{
			continue;
		}
		FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(*Type, 0, 1, INDEX_NONE);
		EvsGameplay::AddSpells(Params, *Type, Data.Spells);
		if (FString(Row.Spell).IsEmpty())
		{
			TestTrue(FString::Printf(TEXT("%s は、魔法を使わない"), *Type->Name), Type->Spells.Num() == 0 && Params.Spells.Num() == 0 && Type->Behavior == TEXT("enemy_default"));
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s が唱えるのは %s だけ"), *Type->Name, Row.Spell), Params.Spells.Num() == 1 && Params.Spells[0].Id == FName(Row.Spell));
		TestEqual(FString::Printf(TEXT("%s の行動プログラム"), *Type->Name), Type->Behavior, FString(Id == BspAgura ? TEXT("enemy_provoked_caster") : TEXT("enemy_caster")));
	}
	for (const FEvsUnitTypeDef& Type : Data.UnitTypes)
	{
		if (Type.Boss)
		{
			TestTrue(FString::Printf(TEXT("ボス %s は、割り当ての表にある"), *Type.Name), Listed.Contains(Type.Id));
		}
		if (Type.Id != BspAgura)
		{
			TestTrue(FString::Printf(TEXT("%s は、魔法用の強さと間隔を持たない（いままでと同じ）"), *Type.Id.ToString()), Type.SpellAttack == 0.f && Type.SpellIntervalSec == 0.f);
		}
	}

	// アグーラ：強さと間隔が生成の指定まで届く。1 発では、いちばん弱い傭兵（体力 700・守り 50）も倒れず、続けて受ければ倒れる。
	const FEvsUnitTypeDef* Agura = Data.FindUnitType(BspAgura);
	if (!TestNotNull(TEXT("アグーラがある"), Agura))
	{
		return false;
	}
	FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(*Agura, 0, 1, INDEX_NONE);
	EvsGameplay::AddSpells(Params, *Agura, Data.Spells);
	if (!TestTrue(TEXT("アグーラの魔法が 1 つある"), Params.Spells.Num() == 1))
	{
		return false;
	}
	const FEvsSpellSlot& Slot = Params.Spells[0];
	TestTrue(TEXT("アグーラ：攻撃は 0 のまま、魔法用の強さがある"), Params.Attack == 0.f && Params.SpellAttack == Agura->SpellAttack && Params.SpellAttack > 0.f);
	TestTrue(TEXT("アグーラ：撃つ間隔は、種類の値になる"), Agura->SpellIntervalSec > 0.f && Slot.CooldownSec == Agura->SpellIntervalSec);
	TestTrue(TEXT("アグーラ：ほかのボス（毎秒 3.8m）よりずっと遅い"), Params.SpeedCm > 0.f && Params.SpeedCm <= 100.f);
	TestTrue(TEXT("アグーラ：大技は広い範囲に当たる"), Slot.RadiusCm >= 1000.f);
	EvsCombat::FDamageInput Input;
	Input.Attack = Params.SpellAttack;
	Input.PowerScale = Slot.Power;
	Input.Defense = 50.f;
	const float WeakMax = EvsCombat::ComputeDamage(Input, 1.f);
	const float WeakMin = EvsCombat::ComputeDamage(Input, 0.f);
	TestTrue(FString::Printf(TEXT("1 発では、体力 700・守り 50 の傭兵は倒れない（最大 %.0f）"), WeakMax), WeakMax < 700.f);
	TestTrue(FString::Printf(TEXT("2 発続けて受けると、倒れる（最小 %.0f × 2）"), WeakMin), WeakMin * 2.f >= 700.f);
	Input.Defense = 150.f;
	const float ToughMin = EvsCombat::ComputeDamage(Input, 0.f);
	TestTrue(FString::Printf(TEXT("守り 150 の人にも、大きな被害（最小 %.0f）"), ToughMin), ToughMin >= 300.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBossSpellAguraTest, "Evs.Game.BossSpell.Agura", BspFlags)
bool FEvsBossSpellAguraTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	FBspWorld World;
	if (!TestTrue(TEXT("GameData を読める"), BspLoad(*this, Data)) || !World.Start(*this))
	{
		return false;
	}
	const FEvsUnitTypeDef* Agura = Data.FindUnitType(BspAgura);
	if (!TestNotNull(TEXT("アグーラがある"), Agura))
	{
		return false;
	}
	const float SpeedCm = Agura->SpeedM * 100.f;

	// (1) 攻撃されるまでは撃たず、相手へゆっくり近づく。
	const int32 BossId = World.SpawnFoe(Data, *Agura);
	const int32 NearId = World.SpawnAlly(1200.0, 0.0, 80.f);
	World.Tick(60 * 10);
	const double Moved = World.At(BossId).Size2D();
	TestTrue(FString::Printf(TEXT("(1) 10 秒で、ごくゆっくり近づく（%.0fcm）"), Moved), Moved > SpeedCm * 4.f && Moved <= SpeedCm * 10.f + 5.f);
	TestEqual(TEXT("(1) 攻撃されるまで、撃たない"), World.Units->SpellCastCount, 0);

	// (2) 体が触れる近さに 5 秒いても、体当たりをしない。
	const double TouchCm = Agura->RadiusM * 100.0 + 40.0 + 60.0;
	const FVector Boss = World.At(BossId);
	World.Units->SetUnitLocation(NearId, Boss + FVector(TouchCm, 0.0, 0.0));
	bool bDodged = false;
	for (int32 Frame = 0; Frame < 60 * 5; ++Frame)
	{
		World.Tick(1);
		bDodged |= World.Units->IsUnitDodging(NearId);
	}
	TestEqual(TEXT("(2) 触れていても、被害は無い"), World.Lost(NearId), 0.f);
	TestFalse(TEXT("(2) 相手がよける動きも出ない"), bDodged);
	TestEqual(TEXT("(2) まだ撃たない"), World.Units->SpellCastCount, 0);

	// (3) 1 でも傷を負うと撃ち始める。狙った人から 11m の主人公にも当たり、13.5m の人には当たらない。
	const int32 HeroId = World.SpawnAlly(Boss.X + TouchCm, 1100.0, 80.f, true);
	const int32 FarId = World.SpawnAlly(Boss.X + TouchCm, -1350.0, 80.f);
	World.Units->SetUnitHealth(BossId, Agura->MaxHp - 1.f);
	int32 Frames = 0;
	while (Frames < 60 * 2 && World.Units->SpellCastCount == 0)
	{
		World.Tick(1);
		++Frames;
	}
	TestEqual(TEXT("(3) 傷を負うと、すぐに撃つ"), World.Units->SpellCastCount, 1);
	World.Tick(60 * 2);
	// 守り 80：300 × 3 × 100 ÷ 180 = 500。ゆらぎで 450〜550。
	EvsCombat::FDamageInput Input;
	Input.Attack = Agura->SpellAttack;
	Input.PowerScale = 3.f;
	Input.Defense = 80.f;
	const float Low = EvsCombat::ComputeDamage(Input, 0.f), High = EvsCombat::ComputeDamage(Input, 1.f);
	const float NearLost = World.Lost(NearId), HeroLost = World.Lost(HeroId);
	TestTrue(FString::Printf(TEXT("(3) 狙った人に当たる（%.0f。%.0f〜%.0f）"), NearLost, Low, High), NearLost >= Low && NearLost <= High);
	TestTrue(FString::Printf(TEXT("(3) 11m 離れた主人公にも当たる（%.0f）"), HeroLost), HeroLost >= Low && HeroLost <= High);
	TestEqual(TEXT("(3) 13.5m 離れた人には当たらない（散れば避けられる）"), World.Lost(FarId), 0.f);

	// (4) 決めた間隔で撃ち続ける。間に、ほかの被害は無い。
	const int32 Before = World.Units->SpellCastCount;
	World.Tick(FMath::RoundToInt(60.f * Agura->SpellIntervalSec * 2.f));
	TestEqual(TEXT("(4) 間隔の 2 倍の時間に、もう 2 回撃つ"), World.Units->SpellCastCount - Before, 2);
	const float Total = World.Lost(NearId);
	TestTrue(FString::Printf(TEXT("(4) 被害は、大技の 3 発分だけ（%.0f）"), Total), Total >= Low * 3.f && Total <= High * 3.f);
	World.Units->DespawnAllUnits();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsBossSpellReachTest, "Evs.Game.BossSpell.Reach", BspFlags)
bool FEvsBossSpellReachTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	FBspWorld World;
	if (!TestTrue(TEXT("GameData を読める"), BspLoad(*this, Data)) || !World.Start(*this))
	{
		return false;
	}
	for (const FBspRow& Row : BspRows)
	{
		const FEvsUnitTypeDef* Type = Data.FindUnitType(FName(Row.Unit));
		if (!Type || Type->Id == BspAgura)
		{
			continue;	// アグーラは Evs.Game.BossSpell.Agura で確かめる
		}
		const bool bCaster = !FString(Row.Spell).IsEmpty();
		// 持ち場のある章の敵は近くで、ほかは 20m 先から始める（体が大きくても、近づいて届くか）。
		const double StartX = Type->LeashM > 0.f ? 500.0 : 2000.0;
		World.Units->DespawnAllUnits();
		World.Units->Projectiles.Reset();
		World.Units->SpellCastCount = 0;
		const int32 BossId = World.SpawnFoe(Data, *Type);
		const int32 AllyId = World.SpawnAlly(StartX, 0.0, 80.f);
		World.Units->SetUnitAgility(AllyId, 0.f);	// 体当たりをよけない人にして、結果をいつも同じにする
		double Gap = 0.0;
		for (int32 Frame = 0; Frame < 60 * 8 && World.Units->SpellCastCount == 0; ++Frame)
		{
			World.Tick(1);
			Gap = FVector::Dist2D(World.At(BossId), World.At(AllyId)) - Type->RadiusM * 100.0 - 40.0;	// 体の端から端まで
		}
		if (!bCaster)
		{
			TestEqual(FString::Printf(TEXT("%s は、8 秒たっても唱えない"), *Type->Name), World.Units->SpellCastCount, 0);
			TestTrue(FString::Printf(TEXT("%s は、いままでどおり体当たりをする"), *Type->Name), World.Lost(AllyId) > 0.f);
			continue;
		}
		const FEvsSpellDef* Spell = Data.Spells.FindByPredicate([&Row](const FEvsSpellDef& S) { return S.Id == FName(Row.Spell); });
		if (!TestNotNull(FString::Printf(TEXT("魔法 %s がある"), Row.Spell), Spell))
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s は、届く距離で唱える（体の端から %.0fcm）"), *Type->Name, Gap), World.Units->SpellCastCount == 1 && Gap > 0.0 && Gap <= Spell->RangeM * 100.0 + 10.0);
		if (StartX > 1000.0)
		{
			World.Tick(75);	// 玉が着くまで（16m ÷ 毎秒 20m）。体当たりは、まだ届かない
			EvsCombat::FDamageInput Input;
			Input.Attack = Type->Attack;
			Input.PowerScale = Spell->Power;
			Input.Defense = 80.f;
			const float Lost = World.Lost(AllyId);
			TestTrue(FString::Printf(TEXT("%s の魔法が当たる（%.0f）"), *Type->Name, Lost), Lost >= EvsCombat::ComputeDamage(Input, 0.f) && Lost <= EvsCombat::ComputeDamage(Input, 1.f));
		}
		// 待ち時間の間は、いままでどおり体当たりをする。
		const float AfterSpell = World.Lost(AllyId);
		World.Tick(60 * 4);
		TestTrue(FString::Printf(TEXT("%s は、待ち時間の間に近づいて攻撃する"), *Type->Name), World.Lost(AllyId) > AfterSpell);
	}
	World.Units->DespawnAllUnits();
	return true;
}

#endif
