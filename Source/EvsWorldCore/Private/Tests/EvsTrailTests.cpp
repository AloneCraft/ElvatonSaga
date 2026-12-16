// 山道（接続の trail）の地面の整地の試験：急な曲がり角の内側で、最も近い線分が切り替わる所に段ができない（DEC-331）。
// ワールドに触れない（人工の道と平らな地形だけで調べる）。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Etl の頭を付ける。
#include "Misc/AutomationTest.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EtlFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 直角に曲がる道：(0,0) から +X へ 40m、そこから +Y へ 40m。点は 4m おき、縦断は道のり 1m あたり 0.2m 上がる。
	FEvsGenStrip EtlCornerRoad(bool bTrail)
	{
		FEvsGenStrip Road;
		Road.OwnerId = TEXT("CON-ETL");
		Road.Kind = TEXT("Highway");
		Road.WidthM = 10.0;
		Road.bTrail = bTrail;
		for (int32 I = 0; I <= 10; ++I)
		{
			Road.PointsM.Add(FVector2D(4.0 * I, 0.0));
		}
		for (int32 I = 1; I <= 10; ++I)
		{
			Road.PointsM.Add(FVector2D(40.0, 4.0 * I));
		}
		for (int32 I = 0; I < Road.PointsM.Num(); ++I)
		{
			Road.ProfileM.Add(20.0 + 0.8 * I);
		}
		return Road;
	}

	// 曲がり角の内側（40m, 0 の角の、内側の対角線 y = 40 - x）を横切る 1m の高低差の最大。
	double EtlWorstStepAcrossInnerAxis(const FEvsGenTerrain& Terrain)
	{
		double Worst = 0.0;
		for (double T = 6.0; T <= 12.0; T += 0.5)
		{
			const double X = 40.0 - T;
			const double Y = T;
			const double Step = FMath::Abs(Terrain.HeightM(X - 0.35, Y - 0.35) - Terrain.HeightM(X + 0.35, Y + 0.35)) / (0.7 * FMath::Sqrt(2.0));
			Worst = FMath::Max(Worst, Step);
		}
		return Worst;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEtlCornerTest, "Evs.Core.Trail.CornerBlend", EtlFlags)
bool FEvsEtlCornerTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	Doc.World.SizeM = 4032;
	const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();

	FEvsGenPlan Plain;
	Plain.Highways.Add(EtlCornerRoad(false));
	const FEvsGenTerrain PlainTerrain(Base, Plain);
	const double PlainStep = EtlWorstStepAcrossInnerAxis(PlainTerrain);

	FEvsGenPlan Trail;
	Trail.Highways.Add(EtlCornerRoad(true));
	const FEvsGenTerrain TrailTerrain(Base, Trail);
	const double TrailStep = EtlWorstStepAcrossInnerAxis(TrailTerrain);

	TestTrue(FString::Printf(TEXT("ふつうの街道は、曲がり角の内側に歩けない段ができる（%.2f）"), PlainStep), PlainStep > 0.58);
	TestTrue(FString::Printf(TEXT("山道は、曲がり角の内側でも段ができない（%.2f）"), TrailStep), TrailStep < 0.58);
	TestTrue(TEXT("山道の中心線の高さは、縦断の高さのまま"), FMath::Abs(TrailTerrain.HeightM(20.0, 0.0) - (20.0 + 0.8 * 5.0)) < 0.05);
	return true;
}

#endif
