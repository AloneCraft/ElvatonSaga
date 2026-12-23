// デスゲイズの分裂した目の弾（利用者の決定 2026-12-05）：データの値と、生成の指定への写し。
// 弾が飛んで当たるかは Evs.Mass.Sim.DeathEyeShot で確かめる。値はすべて【仮】。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsCombatMath.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameDeathEyeShotDataTest, "Evs.Game.Data.DeathEyeShot",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FEvsGameDeathEyeShotDataTest::RunTest(const FString& Parameters)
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
	const FEvsUnitTypeDef* Eye = Data.FindUnitType(TEXT("mon_073"));
	if (!TestTrue(TEXT("mon_073 は「デスゲイズ」"), Eye && Eye->Name == TEXT("デスゲイズ")))
	{
		return false;
	}
	TestTrue(TEXT("デスゲイズは、即死の目を残している"), Eye->DeathGaze);
	TestTrue(TEXT("デスゲイズは、目の弾が届く距離を持つ"), Eye->EyeShotRangeM > 0.f);
	TestTrue(TEXT("目の弾の攻撃力の倍率は、0 より大きく 1 以下（図鑑の攻撃力より強くならない）"), Eye->EyeShotDamageScale > 0.f && Eye->EyeShotDamageScale <= 1.f);

	const FEvsUnitSpawnParams P = EvsGameplay::MakeSpawnParams(*Eye, 0, 1, INDEX_NONE);
	TestTrue(TEXT("デスゲイズは遠距離（届く距離 5m 以上）で、矢と同じ仕組みの弾を飛ばす（音の攻撃ではない）"), P.RangeCm >= 500.f && !P.bSonic);
	TestTrue(TEXT("目の弾が届く距離は、即死の目の届く距離（正面 10m）より近い"), P.RangeCm == Eye->EyeShotRangeM * 100.f && P.RangeCm < EvsCombat::Gaze::RangeCm);
	TestTrue(TEXT("目の弾の攻撃力は、体当たり（図鑑の攻撃力）に倍率を掛けた値"),
		FMath::IsNearlyEqual(P.MeleeAttack, Eye->Attack, 0.001f) && FMath::IsNearlyEqual(P.Attack, Eye->Attack * Eye->EyeShotDamageScale, 0.001f));
	TestTrue(TEXT("近づかれたら体当たり（剣を持つ扱い）で、下がらない"), P.MeleeAttack > 0.f && P.MeleeRangeCm >= Eye->RangeM * 100.f);
	TestTrue(TEXT("即死の目は生成の指定にも写っている"), P.bDeathGaze);

	// 目の弾を外すと、これまでの体当たりだけのデスゲイズになる（値が 0 のときは何も変えない）。
	FEvsUnitTypeDef NoShot = *Eye;
	NoShot.EyeShotRangeM = 0.f;
	const FEvsUnitSpawnParams Plain = EvsGameplay::MakeSpawnParams(NoShot, 0, 1, INDEX_NONE);
	TestTrue(TEXT("目の弾が無ければ、体当たりだけ（届く距離 1.4m・剣の欄は使わない）"), Plain.RangeCm < 500.f && Plain.MeleeAttack == 0.f && FMath::IsNearlyEqual(Plain.Attack, Eye->Attack, 0.001f));

	// 目の弾を持つのは、デスゲイズだけ。
	int32 Strays = 0;
	for (const FEvsUnitTypeDef& Type : Data.UnitTypes)
	{
		if (Type.EyeShotRangeM != 0.f && Type.Id != FName(TEXT("mon_073")))
		{
			++Strays;
			AddError(FString::Printf(TEXT("%s に、デスゲイズ以外の目の弾が付いている"), *Type.Id.ToString()));
		}
	}
	TestEqual(TEXT("デスゲイズ以外に目の弾は付いていない"), Strays, 0);
	return true;
}

#endif
