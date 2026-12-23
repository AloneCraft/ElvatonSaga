// エレメンタルの荷電粒子砲（DEC-421）：データの印と、生成の指定への写し。当たりは Evs.Mass.Sim.ParticleBeam で確かめる。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameParticleBeamDataTest, "Evs.Game.Data.ParticleBeam",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FEvsGameParticleBeamDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	int32 Count = 0;
	for (const FEvsUnitTypeDef& Type : Data.UnitTypes)
	{
		TestEqual(FString::Printf(TEXT("%s：生成の指定へ、荷電粒子砲の印がそのまま写る"), *Type.Id.ToString()), EvsGameplay::MakeSpawnParams(Type, 0, 1, INDEX_NONE).bParticleBeam, Type.ParticleBeam);
		if (Type.ParticleBeam)
		{
			++Count;
			TestEqual(TEXT("荷電粒子砲を持つのは、エレメンタルだけ"), Type.Name, FString(TEXT("エレメンタル")));
		}
	}
	TestEqual(TEXT("荷電粒子砲を持つ敵の数"), Count, 1);
	return true;
}

#endif
