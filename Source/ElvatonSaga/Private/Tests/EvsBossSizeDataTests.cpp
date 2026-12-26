// 中ボスの大きさ（DEC-423・426）：縦・横・高さとも元の 3 倍。当たりと押し合いの半径も同じだけ広い。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsCombatMath.h"
#include "EvsGameSubsystems.h"
#include "Internationalization/Regex.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameBossSizeDataTest, "Evs.Game.Data.BossSize",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FEvsGameBossSizeDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	// 大きくする前の、描く大きさと体の半径（m）。
	struct FBase { const TCHAR* Id; float Scale; float RadiusM; };
	const FBase Bases[] = {
		{ TEXT("mon_r010"), 1.53f, .61f }, { TEXT("mon_r044"), 1.f, .5f }, { TEXT("mon_r092"), 1.49f, .6f }, { TEXT("mon_r094"), 1.f, .6f },
		{ TEXT("mon_r095"), 1.45f, .58f }, { TEXT("mon_r096"), 1.f, .58f }, { TEXT("mon_r097"), 1.f, .6f }, { TEXT("mon_r098"), 1.f, .6f },
		{ TEXT("mon_r099"), 1.f, .61f }, { TEXT("mon_r100"), 1.f, .63f }, { TEXT("mon_r101"), 1.51f, .6f }, { TEXT("mon_r102"), 1.f, .55f },
		{ TEXT("mon_boss_sea_serpent"), 1.7f, .7f }, { TEXT("mon_boss_star_giant"), 1.f, .63f } };
	TSet<FName> Bosses;
	for (const FBase& Base : Bases)
	{
		Bosses.Add(Base.Id);
		const FEvsUnitTypeDef* Type = Data.FindUnitType(FName(Base.Id));
		if (TestNotNull(FString::Printf(TEXT("%s がある"), Base.Id), Type))
		{
			TestEqual(FString::Printf(TEXT("%s：描く大きさは 3 倍"), *Type->Name), Type->VisualScale, Base.Scale * 3.f, 0.011f);
			TestEqual(FString::Printf(TEXT("%s：体の半径も 3 倍"), *Type->Name), Type->RadiusM, Base.RadiusM * 3.f, 0.011f);
		}
	}
	for (const FEvsUnitTypeDef& Type : Data.UnitTypes)
	{
		if (!Bosses.Contains(Type.Id))
		{
			TestEqual(FString::Printf(TEXT("%s は、大きい体の扱いにならない"), *Type.Name), EvsCombat::BigBodyExtraCm(Type.RadiusM * 100.f), 0.f);
		}
	}
	// 世界のデータに置く数も 1 体（利用者の指示。DEC-425）。
	for (const TCHAR* File : { TEXT("enemies.json"), TEXT("dungeons.json") })
	{
		FString Text;
		if (!TestTrue(File, FFileHelper::LoadFileToString(Text, *(FPaths::ProjectDir() / TEXT("WorldData/W1") / File))))
		{
			continue;
		}
		const FRegexPattern Pattern(TEXT("\"unitType\":\\s*\"([^\"]+)\",\\s*\"count\":\\s*(\\d+)"));
		FRegexMatcher Matcher(Pattern, Text);
		while (Matcher.FindNext())
		{
			if (Bosses.Contains(FName(*Matcher.GetCaptureGroup(1))))
			{
				TestEqual(FString::Printf(TEXT("%s の %s は 1 体"), File, *Matcher.GetCaptureGroup(1)), Matcher.GetCaptureGroup(2), FString(TEXT("1")));
			}
		}
	}
	return true;
}

#endif
