// 戦闘の受入の試験のうち、ゲーム側のデータと決まりごと（GameData の値）で確かめるもの。仕様書 07.12.04.01「ボアのたねとラゴンの影」。
// 処理を通した被害（影への剣・魔法・体当たり・たま）は Source/EvsMass の Evs.Mass.Combat.Acceptance.Invulnerable が確かめる。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には CbGame の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsCombatGameAcceptFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
}

// 12.04.01：邪悪の印のある敵（いま 16 種）にはボアのたねが 3 倍（守りを引いたあとに掛ける）。デスマスクはその 1 つ。
// ほかのたまは邪悪の印で変わらない。受ける被害の倍率が 0 の敵（ラゴンの影）は 2 種だけで、守りを引かないたまはけむりだまだけ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCombatGameAcceptEvilTest, "Evs.Game.Combat.Acceptance.EvilAndShadow", EvsCombatGameAcceptFlags)
bool FEvsCombatGameAcceptEvilTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	const bool bLoaded = Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}
	if (!TestTrue(TEXT("GameData を読める"), bLoaded))
	{
		return false;
	}
	const FEvsItemDef* Adan = Data.FindItem(TEXT("ball_adan"));
	const FEvsItemDef* Boa = Data.FindItem(TEXT("ball_boa"));
	const FEvsItemDef* Smoke = Data.FindItem(TEXT("ball_kemuri"));
	const FEvsUnitTypeDef* DeathMask = Data.FindUnitType(TEXT("mon_031"));
	if (!TestTrue(TEXT("アダンのみ・ボアのたね・けむりだま・デスマスクがある"), Adan && Boa && Smoke && DeathMask))
	{
		return false;
	}

	// 邪悪の印の数と、デスマスク（ふつうの敵と同じ守りでの 3 倍）。
	// 原作の敵の邪悪の印は 16 種。本作で足した敵（原作の ROM に無い。値は【仮】。オケアノスのシーサーペント DEC-283）は数えない。
	// 章の敵（ゾーン。DEC-326）も本作で足した敵なので数えない。
	const FName SeaSerpent(TEXT("mon_boss_sea_serpent"));
	const FName Zone(TEXT("ch08_zone"));
	int32 EvilCount = 0;
	for (const FEvsUnitTypeDef& Type : Data.UnitTypes)
	{
		EvilCount += (Type.Evil && Type.Id != SeaSerpent && Type.Id != Zone) ? 1 : 0;
	}
	TestEqual(TEXT("原作の敵で邪悪の印のある種類は 16"), EvilCount, 16);
	const FEvsUnitTypeDef* SeaSerpentType = Data.FindUnitType(SeaSerpent);
	TestTrue(TEXT("本作で足したシーサーペントがあり、邪悪の印がある"), SeaSerpentType && SeaSerpentType->Evil);
	const FEvsUnitTypeDef* ZoneType = Data.FindUnitType(Zone);
	TestTrue(TEXT("本作で足したゾーン（第 8 章）があり、邪悪の印がある（ボアのたねが効く）"), ZoneType && ZoneType->Evil);
	TestTrue(TEXT("デスマスクに邪悪の印がある"), DeathMask->Evil);
	const float DeathMaskBoa = EvsBall::Damage(*Boa, DeathMask->Defense, true);
	const float PlainBoa = EvsBall::Damage(*Boa, DeathMask->Defense, false);
	// 3 倍してから守りを引く（DEC-236）：デスマスク（守り 76）には 30 × 3 − 38 = 52、ふつうの敵なら最低 1。
	TestEqual(TEXT("ボアのたねの被害は、デスマスクには 威力 × 3 − 守り ÷ 2"), DeathMaskBoa, FMath::Max(1.f, FMath::RoundToFloat(Boa->BallDamage * 3.f - DeathMask->Defense * 0.5f)));
	TestTrue(TEXT("デスマスクには、同じ守りのふつうの敵より大きく効く"), DeathMaskBoa > PlainBoa * 3.f);

	// 全種類について：邪悪の印のある敵だけボアのたねが 3 倍、アダンのみは変わらず、けむりだまはいつも 200。
	for (const FEvsUnitTypeDef& Type : Data.UnitTypes)
	{
		const float PlainBoaDamage = EvsBall::Damage(*Boa, Type.Defense, false);
		TestEqual(*FString::Printf(TEXT("%s へのボアのたね（邪悪の印 %s）"), *Type.Id.ToString(), Type.Evil ? TEXT("あり") : TEXT("なし")),
			EvsBall::Damage(*Boa, Type.Defense, Type.Evil), Type.Evil ? FMath::Max(1.f, FMath::RoundToFloat(Boa->BallDamage * 3.f - FMath::Max(0.f, Type.Defense) * 0.5f)) : PlainBoaDamage);
		TestEqual(*FString::Printf(TEXT("%s へのアダンのみは邪悪の印で変わらない"), *Type.Id.ToString()),
			EvsBall::Damage(*Adan, Type.Defense, Type.Evil), EvsBall::Damage(*Adan, Type.Defense, false));
		TestEqual(*FString::Printf(TEXT("%s へのけむりだまは守りも邪悪の印も関わらず 200"), *Type.Id.ToString()),
			EvsBall::Damage(*Smoke, Type.Defense, Type.Evil), 200.f);
	}

	// スレトのつめは火の属性（DEC-305）：火に強い敵（resistFire 0.5）には被害の元が半分、そのほかの敵には変わらない。
	const FEvsItemDef* Sureto = Data.FindItem(FName(TEXT("ball_sureto")));
	TestTrue(TEXT("スレトのつめは火の属性"), Sureto && Sureto->BallElement == EEvsElement::Fire);
	int32 FireResistCount = 0;
	if (Sureto)
	{
		for (const FEvsUnitTypeDef& Type : Data.UnitTypes)
		{
			const float Mult = EvsBall::ElementMultiplierFor(*Sureto, Type.ResistFire, Type.ResistIce);
			TestEqual(*FString::Printf(TEXT("%s へのスレトのつめの倍率は火の耐性そのまま"), *Type.Id.ToString()), Mult, Type.ResistFire);
			FireResistCount += Type.ResistFire < 1.f ? 1 : 0;
			TestEqual(*FString::Printf(TEXT("%s へのスレトのつめの被害は、倍率を掛けてから守りを引く"), *Type.Id.ToString()),
				EvsBall::Damage(*Sureto, Type.Defense, false, Mult),
				FMath::Max(1.f, FMath::RoundToFloat(Sureto->BallDamage * Mult - FMath::Max(0.f, Type.Defense) * 0.5f)));
		}
		TestEqual(TEXT("アダンのみ・ボアのたねなど属性のないたまは、耐性があっても倍率 1"), EvsBall::ElementMultiplierFor(*Adan, 0.5f, 0.5f), 1.f);
		TestTrue(TEXT("火に強い敵がいる"), FireResistCount > 0);
	}

	// ラゴンの影：受ける被害の倍率が 1 でない種類は mon_r015・mon_r016 だけで、どちらも 0.05（手引き 01 の手順 1。DEC-365）。
	// 倒せず（霧になって戻る）、状態異常と即死が効かない。邪悪の印は無い。
	TArray<FName> Shadows;
	for (const FEvsUnitTypeDef& Type : Data.UnitTypes)
	{
		if (Type.DamageTakenScale != 1.f)
		{
			Shadows.Add(Type.Id);
			TestEqual(*FString::Printf(TEXT("%s の受ける被害の倍率は 0.05（無敵ではない）"), *Type.Id.ToString()), Type.DamageTakenScale, 0.05f);
			TestTrue(*FString::Printf(TEXT("%s は倒せず、状態異常と即死が効かない"), *Type.Id.ToString()), Type.Unkillable && Type.StatusImmune);
			TestTrue(*FString::Printf(TEXT("%s は敵で、邪悪の印は無い"), *Type.Id.ToString()), Type.Team == EEvsTeam::Enemy && !Type.Evil);
		}
	}
	TestEqual(TEXT("受ける被害の倍率が 1 でない種類は 2 種"), Shadows.Num(), 2);
	TestTrue(TEXT("それは mon_r015 と mon_r016（ラゴンの影）"), Shadows.Contains(FName(TEXT("mon_r015"))) && Shadows.Contains(FName(TEXT("mon_r016"))));

	// 無敵を通るのは、守りを引かないたま（けむりだま）だけ。ゲームの側は BallIgnoresDefense をそのまま通す（AEvsGameMode::ThrowBall）。
	int32 IgnoringBalls = 0;
	for (const FEvsItemDef& Item : Data.Items)
	{
		if (Item.Kind == EEvsItemKind::Ball && Item.BallIgnoresDefense)
		{
			++IgnoringBalls;
			TestTrue(TEXT("守りを引かないたまはけむりだま"), Item.Id == FName(TEXT("ball_kemuri")));
		}
	}
	TestEqual(TEXT("守りを引かないたまは 1 種だけ"), IgnoringBalls, 1);
	return true;
}

#endif
