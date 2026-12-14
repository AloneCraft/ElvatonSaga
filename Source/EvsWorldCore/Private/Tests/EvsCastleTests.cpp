// 城（EEvsBuildingType::Castle）の試験。ワールドに触れない。
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsWorldCheck.h"
#include "EvsWorldEdit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsCastleTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
}

// 種類の名前の往復と、城が「手置きだけ・割り当てに数えない・町の外にまたがってよい」目印の建物であること。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCastleTypeTest, "Evs.Core.Castle.Type", EvsCastleTestFlags)
bool FEvsCastleTypeTest::RunTest(const FString& Parameters)
{
	EEvsBuildingType Parsed = EEvsBuildingType::House;
	TestTrue(TEXT("Castle を読める"), EvsWorldGen::ParseBuildingType(TEXT("Castle"), Parsed) && Parsed == EEvsBuildingType::Castle);
	TestEqual(TEXT("Castle の名前へ戻せる"), FString(EvsWorldGen::BuildingTypeKey(EEvsBuildingType::Castle)), FString(TEXT("Castle")));
	TestTrue(TEXT("城は目印の建物"), EvsWorldDocOps::IsLandmarkBuilding(EEvsBuildingType::Castle));
	TestFalse(TEXT("民家は目印の建物ではない"), EvsWorldDocOps::IsLandmarkBuilding(EEvsBuildingType::House));
	const FVector Size = EvsWorldDocOps::BuildingSizeM(EEvsBuildingType::Castle);
	TestTrue(TEXT("城は他の建物より大きい"), Size.X * Size.Y > EvsWorldDocOps::BuildingSizeM(EEvsBuildingType::Temple).X * EvsWorldDocOps::BuildingSizeM(EEvsBuildingType::Temple).Y);
	// 既存の種類の番号は変えない（保存した値の意味を守る）。城は末尾。
	TestEqual(TEXT("館の番号は 4 のまま"), static_cast<int32>(EEvsBuildingType::Hall), 4);
	TestEqual(TEXT("城の番号は 5"), static_cast<int32>(EEvsBuildingType::Castle), 5);
	return true;
}

// 城は buildingQuota に数えない：割り当てが 0 でも文書の検証を通り、自動の建物の数を減らさない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCastleQuotaTest, "Evs.Core.Castle.Quota", EvsCastleTestFlags)
bool FEvsCastleQuotaTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	Doc.World.WorldId = TEXT("CASTLETEST");
	Doc.World.Name = TEXT("城の試験");
	Doc.World.Seed = 11;
	Doc.World.SizeM = 4032;
	Doc.World.NextSerial = 1;
	FEvsTownDef Town;
	Town.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
	Town.Name = Town.Id;
	Town.Center = FVector2D(0.0, 0.0);
	Town.RadiusM = 80.0;
	Town.BuildingQuota.Add(TEXT("House"), 3);
	Doc.Towns.Add(Town);

	FEvsBuildingDef Castle;
	Castle.Id = EvsWorldDocOps::IssueId(Doc, TEXT("BLD"));
	Castle.Name = TEXT("試験の城");
	Castle.Type = EEvsBuildingType::Castle;
	Castle.Placement = EEvsPlacement::Manual;
	Castle.LocalPos = FVector2D(0.0, -90.0);	// 半径 80m の外にまたがる
	Castle.LocalYawDeg = 90.0;
	Doc.Towns[0].Buildings.Add(Castle);

	TArray<FString> Errors;
	const bool bValid = EvsWorldDocOps::Validate(Doc, Errors);
	for (const FString& E : Errors)
	{
		AddInfo(E);
	}
	TestTrue(TEXT("割り当てに無い城があっても検証を通る"), bValid);

	int32 Houses = 0;
	for (const FEvsGenBuilding& B : EvsWorldGen::BuildPlan(Doc).Buildings)
	{
		Houses += B.Type == EEvsBuildingType::House ? 1 : 0;
	}
	TestEqual(TEXT("城があっても、民家は割り当ての数だけ置く"), Houses, 3);
	return true;
}

// 世界 W1 のサイナス城下：城はちょうど 1 つで「サイナス城」。底面が他の建物・街路・川と重ならず、検査の誤りにならない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCastleW1Test, "Evs.Core.Castle.W1", EvsCastleTestFlags)
bool FEvsCastleW1Test::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("ゲームの世界 W1 を読める"), EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W1")), Doc, Errors)))
	{
		return false;
	}
	const FEvsTownDef* Sinas = Doc.FindTown(TEXT("TWN-000801"));
	if (!TestNotNull(TEXT("サイナス城下がある"), Sinas))
	{
		return false;
	}
	const FEvsBuildingDef* Castle = nullptr;
	int32 CastleCount = 0;
	for (const FEvsBuildingDef& B : Sinas->Buildings)
	{
		if (B.Type == EEvsBuildingType::Castle)
		{
			Castle = &B;
			++CastleCount;
		}
	}
	TestEqual(TEXT("サイナス城下の城は 1 つ"), CastleCount, 1);
	if (!Castle)
	{
		return false;
	}
	TestEqual(TEXT("城の名前"), Castle->Name, FString(TEXT("サイナス城")));
	TestTrue(TEXT("城は手置き"), Castle->Placement == EEvsPlacement::Manual);

	// 計画の城（世界座標）を探す。
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsGenBuilding* Gen = Plan.Buildings.FindByPredicate([Castle](const FEvsGenBuilding& B) { return B.Id == Castle->Id; });
	if (!TestNotNull(TEXT("計画に城がある"), Gen))
	{
		return false;
	}
	TestTrue(TEXT("計画の種類も城"), Gen->Type == EEvsBuildingType::Castle);

	// 第 2 章の「古い橋」（GameData/chapters.json の ch02 の手順 3。町の中心から (33, 14.3)）の近くに、計画の橋がある。
	{
		const FVector2D TownCenterM = Gen->WorldPosM - FVector2D(4.151, -85.6);	// 町の向きは 0 度（城の手置きの位置から戻す）
		const FVector2D OldBridgeM = TownCenterM + FVector2D(33.0, 14.3);
		double Nearest = TNumericLimits<double>::Max();
		for (const FEvsGenBridge& Bridge : Plan.Bridges)
		{
			const FVector2D Mid = (Bridge.StartM + Bridge.EndM) * 0.5;
			if (FVector2D::Distance(Mid, TownCenterM) < 150.0)
			{
				AddInfo(FString::Printf(TEXT("サイナス城下の橋：中ほど (%.1f, %.1f)（町の中心から）"), Mid.X - TownCenterM.X, Mid.Y - TownCenterM.Y));
			}
			Nearest = FMath::Min(Nearest, FVector2D::Distance(Mid, OldBridgeM));
		}
		TestTrue(FString::Printf(TEXT("第 2 章の古い橋の場所に橋がある（最短 %.1fm）"), Nearest), Nearest <= 8.0);
	}

	// 川から十分離れている（底面の外接円の半径 + 川幅の半分より遠い）。
	const double Reach = 0.5 * FMath::Sqrt(Gen->SizeM.X * Gen->SizeM.X + Gen->SizeM.Y * Gen->SizeM.Y);
	for (const FEvsRiverDef& River : Doc.Sketch.Rivers)
	{
		TArray<FVector2D> Line;
		if (!EvsWorldGen::RiverCenterline(River, Line))
		{
			continue;
		}
		double Nearest = TNumericLimits<double>::Max();
		for (int32 I = 0; I + 1 < Line.Num(); ++I)
		{
			const FVector2D D = Line[I + 1] - Line[I];
			const double L2 = D.SizeSquared();
			const double T = L2 > 1e-9 ? FMath::Clamp(FVector2D::DotProduct(Gen->WorldPosM - Line[I], D) / L2, 0.0, 1.0) : 0.0;
			Nearest = FMath::Min(Nearest, FVector2D::Distance(Gen->WorldPosM, Line[I] + D * T));
		}
		TestTrue(FString::Printf(TEXT("城は川 %s の水（最短 %.1fm）にかからない"), *River.Id, Nearest), Nearest > River.WidthM * 0.5 + Reach);
	}

	// 検査（CHK-04 の重なり・街路・保護範囲、CHK-05 の川）で、城に関する誤りが出ない。
	for (const FEvsCheckIssue& Issue : EvsWorldCheck::Run(Doc, Plan))
	{
		if (Issue.Severity == EEvsCheckSeverity::Error && Issue.ToString().Contains(Castle->Id))
		{
			AddError(FString::Printf(TEXT("城に関する誤り：%s"), *Issue.ToString()));
		}
	}
	return true;
}

#endif
