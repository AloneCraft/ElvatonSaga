// 城（EEvsBuildingType::Castle）と、W1 のサイナス城下（城・窯場・高台・城の脇の坂）の試験。ワールドに触れない。
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsWalkGrid.h"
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

namespace
{
	// 世界 W1 を読み、計画を作る。読めなければ false。
	bool CastleLoadW1(FEvsWorldDoc& OutDoc, FEvsGenPlan& OutPlan)
	{
		TArray<FString> Errors;
		if (!EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W1")), OutDoc, Errors))
		{
			return false;
		}
		OutPlan = EvsWorldGen::BuildPlan(OutDoc);
		return true;
	}

	// 点から折れ線までの最短の距離。
	double CastleDistToPolyline(const FVector2D& P, const TArray<FVector2D>& Line)
	{
		double Best = TNumericLimits<double>::Max();
		for (int32 I = 0; I + 1 < Line.Num(); ++I)
		{
			const FVector2D D = Line[I + 1] - Line[I];
			const double L2 = D.SizeSquared();
			const double T = L2 > 1e-9 ? FMath::Clamp(FVector2D::DotProduct(P - Line[I], D) / L2, 0.0, 1.0) : 0.0;
			Best = FMath::Min(Best, FVector2D::Distance(P, Line[I] + D * T));
		}
		return Best;
	}
}

// 北岸の窯場：「エナの窯」「窯場の家」「夜番の家」の手置きの民家が、川・街路・ほかの建物と重ならずに置かれ、検査の誤りにならない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCastleW1KilnTest, "Evs.Core.Castle.W1Kiln", EvsCastleTestFlags)
bool FEvsCastleW1KilnTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	FEvsGenPlan Plan;
	if (!TestTrue(TEXT("ゲームの世界 W1 を読める"), CastleLoadW1(Doc, Plan)))
	{
		return false;
	}
	const FEvsTownDef* Sinas = Doc.FindTown(TEXT("TWN-000801"));
	if (!TestNotNull(TEXT("サイナス城下がある"), Sinas))
	{
		return false;
	}
	const TCHAR* Names[3] = { TEXT("エナの窯"), TEXT("窯場の家"), TEXT("夜番の家") };
	TArray<FString> KilnIds;
	for (const TCHAR* Name : Names)
	{
		const FEvsBuildingDef* Def = Sinas->Buildings.FindByPredicate([Name](const FEvsBuildingDef& B) { return B.Name == Name; });
		if (TestNotNull(FString::Printf(TEXT("「%s」がある"), Name), Def))
		{
			TestTrue(FString::Printf(TEXT("「%s」は手置きの民家"), Name), Def->Type == EEvsBuildingType::House && Def->Placement == EEvsPlacement::Manual);
			KilnIds.Add(Def->Id);
			// 川の北の岸（町の中心から見て、川の中心線より北＝ X が大きい側）にある。
			const FEvsGenBuilding* Gen = Plan.Buildings.FindByPredicate([Def](const FEvsGenBuilding& B) { return B.Id == Def->Id; });
			if (TestNotNull(FString::Printf(TEXT("「%s」が計画にある"), Name), Gen))
			{
				TArray<FVector2D> Line;
				for (const FEvsRiverDef& River : Doc.Sketch.Rivers)
				{
					if (River.Id == TEXT("RIV-001642") && EvsWorldGen::RiverCenterline(River, Line))
					{
						double BestX = 0.0;
						double BestDist = TNumericLimits<double>::Max();
						for (const FVector2D& P : Line)
						{
							if (FMath::Abs(P.Y - Gen->WorldPosM.Y) < BestDist)
							{
								BestDist = FMath::Abs(P.Y - Gen->WorldPosM.Y);
								BestX = P.X;
							}
						}
						TestTrue(FString::Printf(TEXT("「%s」は川の北岸（川の中心線より北）にある"), Name), Gen->WorldPosM.X > BestX);
					}
				}
			}
		}
	}
	TestEqual(TEXT("窯場の家は 3 軒"), KilnIds.Num(), 3);

	TestEqual(TEXT("置ききれなかった建物は無い"), Plan.Unplaced.FindRef(Sinas->Id), 0);
	for (const FEvsCheckIssue& Issue : EvsWorldCheck::Run(Doc, Plan))
	{
		if (Issue.Severity != EEvsCheckSeverity::Error)
		{
			continue;
		}
		for (const FString& Id : KilnIds)
		{
			if (Issue.ToString().Contains(Id))
			{
				AddError(FString::Printf(TEXT("窯場の家に関する誤り：%s"), *Issue.ToString()));
			}
		}
	}
	return true;
}

// 窯場の裏の高台：町の半径の外にある小山で、頂は周りより 6m 以上高く、窯場から頂までの斜面は人が歩いて上れる（25 度以下）。
// 川・北へ出る街道にかからない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCastleW1HillTest, "Evs.Core.Castle.W1Hill", EvsCastleTestFlags)
bool FEvsCastleW1HillTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	FEvsGenPlan Plan;
	if (!TestTrue(TEXT("ゲームの世界 W1 を読める"), CastleLoadW1(Doc, Plan)))
	{
		return false;
	}
	const FEvsTownDef* Sinas = Doc.FindTown(TEXT("TWN-000801"));
	const FEvsLandslideDef* Hill = Doc.Sketch.Landslides.FindByPredicate([](const FEvsLandslideDef& L) { return L.Name == TEXT("窯場の裏の高台"); });
	if (!TestNotNull(TEXT("サイナス城下がある"), Sinas) || !TestNotNull(TEXT("窯場の裏の高台がある"), Hill))
	{
		return false;
	}
	TestEqual(TEXT("高台に大岩は置かない"), Hill->Boulders, 0);
	TestTrue(TEXT("高台の高さは 8〜10m"), Hill->HeightM >= 8.0 && Hill->HeightM <= 10.0);
	TestTrue(TEXT("高台の半径は 35〜45m"), Hill->RadiusM >= 35.0 && Hill->RadiusM <= 45.0);
	TestTrue(TEXT("高台の中心は町の半径の外"), FVector2D::Distance(Hill->Center, Sinas->Center) > Sinas->RadiusM);

	const FEvsGenTerrain Terrain(Doc.MakeTerrainSampler(), Plan);
	const double Top = Terrain.HeightM(Hill->Center.X, Hill->Center.Y);
	double RingSum = 0.0;
	const int32 RingCount = 24;
	for (int32 I = 0; I < RingCount; ++I)
	{
		const double Angle = 2.0 * UE_DOUBLE_PI * I / RingCount;
		RingSum += Terrain.HeightM(Hill->Center.X + (Hill->RadiusM + 10.0) * FMath::Cos(Angle), Hill->Center.Y + (Hill->RadiusM + 10.0) * FMath::Sin(Angle));
	}
	TestTrue(FString::Printf(TEXT("高台の頂は周りより 6m 以上高い（頂 %.1fm・周り %.1fm）"), Top, RingSum / RingCount), Top - RingSum / RingCount >= 6.0);

	// 窯場（夜番の家）から頂までの直線。2m ごとの勾配の最大が 25 度（tan = 0.466）以下。
	const FEvsBuildingDef* Kiln = Sinas->Buildings.FindByPredicate([](const FEvsBuildingDef& B) { return B.Name == TEXT("夜番の家"); });
	const FEvsGenBuilding* KilnGen = Kiln ? Plan.Buildings.FindByPredicate([Kiln](const FEvsGenBuilding& B) { return B.Id == Kiln->Id; }) : nullptr;
	if (TestNotNull(TEXT("窯場の家が計画にある"), KilnGen))
	{
		const FVector2D From = KilnGen->WorldPosM;
		const double Length = FVector2D::Distance(From, Hill->Center);
		const double MaxTan = FMath::Tan(FMath::DegreesToRadians(25.0));
		double Worst = 0.0;
		double Previous = Terrain.HeightM(From.X, From.Y);
		for (double D = 2.0; D <= Length + 1e-6; D += 2.0)
		{
			const FVector2D P = From + (Hill->Center - From) * (FMath::Min(D, Length) / Length);
			const double H = Terrain.HeightM(P.X, P.Y);
			Worst = FMath::Max(Worst, FMath::Abs(H - Previous) / 2.0);
			Previous = H;
		}
		TestTrue(FString::Printf(TEXT("窯場から高台の頂までの勾配は 25 度以下（最大 %.1f 度・距離 %.0fm）"), FMath::RadiansToDegrees(FMath::Atan(Worst)), Length), Worst <= MaxTan);
	}

	// 川にかからない。
	for (const FEvsRiverDef& River : Doc.Sketch.Rivers)
	{
		TArray<FVector2D> Line;
		if (EvsWorldGen::RiverCenterline(River, Line))
		{
			const double Nearest = CastleDistToPolyline(Hill->Center, Line);
			TestTrue(FString::Printf(TEXT("高台は川 %s にかからない（中心から %.0fm）"), *River.Id, Nearest), Nearest > Hill->RadiusM + River.WidthM * 0.5);
		}
	}
	// 北の門の街道 CON-000806 の点が、高台の輪の中に入らない。
	for (const FEvsGenStrip& Highway : Plan.Highways)
	{
		if (Highway.OwnerId == TEXT("CON-000806"))
		{
			for (const FVector2D& P : Highway.PointsM)
			{
				TestTrue(TEXT("北へ出る街道は高台にかからない"), FVector2D::Distance(P, Hill->Center) > Hill->RadiusM);
			}
		}
	}
	return true;
}

// 城の脇の坂と荷入れ口：右の側面の外に、勾配 15% 以下の坂が正面の縁から上り、上りきった先の側面の壁に荷入れ口がある。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCastleW1RampTest, "Evs.Core.Castle.W1Ramp", EvsCastleTestFlags)
bool FEvsCastleW1RampTest::RunTest(const FString& Parameters)
{
	// 寸法の決まり。
	TestTrue(TEXT("坂の勾配は 15% 以下"), EvsCastle::PodiumM / EvsCastle::RampSlopeLengthM <= EvsCastle::RampMaxGradient);
	TestEqual(TEXT("坂は縁で地面の高さ"), EvsCastle::RampHeightM(0.0), 0.0);
	TestEqual(TEXT("坂は上りきると本体の床の高さ"), EvsCastle::RampHeightM(EvsCastle::RampSlopeLengthM), EvsCastle::PodiumM);
	TestTrue(TEXT("坂は上りきった先も床の高さのまま"), FMath::IsNearlyEqual(EvsCastle::RampHeightM(EvsCastle::CargoGateFromFrontM), EvsCastle::PodiumM));
	TestTrue(TEXT("荷入れ口は坂を上りきった先の踊り場にある"), EvsCastle::CargoGateFromFrontM - EvsCastle::CargoGateHalfWidthM >= EvsCastle::RampSlopeLengthM);
	TestTrue(TEXT("荷入れ口の幅 4m・高さ 4m"), FMath::IsNearlyEqual(EvsCastle::CargoGateHalfWidthM * 2.0, 4.0) && FMath::IsNearlyEqual(EvsCastle::CargoGateHeightM, 4.0));
	const FVector Size = EvsWorldDocOps::BuildingSizeM(EEvsBuildingType::Castle);
	TestTrue(TEXT("城の幅は本体と坂を含む"), Size.X >= (EvsCastle::KeepHalfWidthM + EvsCastle::RampWidthM) * 2.0 - 1e-6);

	FEvsWorldDoc Doc;
	FEvsGenPlan Plan;
	if (!TestTrue(TEXT("ゲームの世界 W1 を読める"), CastleLoadW1(Doc, Plan)))
	{
		return false;
	}
	const FEvsGenBuilding* Castle = Plan.Buildings.FindByPredicate([](const FEvsGenBuilding& B) { return B.Type == EEvsBuildingType::Castle; });
	if (!TestNotNull(TEXT("計画に城がある"), Castle))
	{
		return false;
	}
	const double HX = Castle->SizeM.X * 0.5;	// 正面の向きの半分（奥行）
	const double HY = Castle->SizeM.Y * 0.5;	// 横の半分（幅）
	const double Yaw = FMath::DegreesToRadians(Castle->WorldYawDeg);
	const FVector2D Front(FMath::Cos(Yaw), FMath::Sin(Yaw));
	const FVector2D Right(-Front.Y, Front.X);
	auto ToLocal = [&](const FVector2D& World) { const FVector2D D = World - Castle->WorldPosM; return FVector2D(FVector2D::DotProduct(D, Front), FVector2D::DotProduct(D, Right)); };

	const FVector2D Foot = ToLocal(EvsCastle::RampFootM(Castle->WorldPosM, Castle->WorldYawDeg, Castle->SizeM.X));
	const FVector2D Cargo = ToLocal(EvsCastle::CargoGateM(Castle->WorldPosM, Castle->WorldYawDeg, Castle->SizeM.X));
	// 坂の下：底面の正面の縁の上で、本体の右の側面の外（本体の壁の外から底面の右端まで）。
	TestTrue(FString::Printf(TEXT("坂の下は底面の正面の縁（正面から %.2fm）"), HX - Foot.X), FMath::Abs(Foot.X - HX) < 1e-6);
	TestTrue(FString::Printf(TEXT("坂の下は本体の右の脇（横 %.1fm）"), Foot.Y), Foot.Y > EvsCastle::KeepHalfWidthM && Foot.Y < HY);
	// 荷入れ口：本体の右の側面の壁の外で、側面の壁の中ほど（正面の壁と背面の壁にかからない）。
	TestTrue(FString::Printf(TEXT("荷入れ口の前は坂の中心線の上（横 %.1fm）"), Cargo.Y), FMath::Abs(Cargo.Y - Foot.Y) < 1e-6);
	const double KeepFront = HX - EvsCastle::StairLengthM;
	TestTrue(FString::Printf(TEXT("荷入れ口は側面の壁の中（奥行方向 %.1fm）"), Cargo.X),
		Cargo.X - EvsCastle::CargoGateHalfWidthM >= -HX + 1.0 && Cargo.X + EvsCastle::CargoGateHalfWidthM <= KeepFront - 1.0);
	TestTrue(TEXT("踊り場の奥端は背面の壁の手前"), HX - EvsCastle::CargoGateFromFrontM - EvsCastle::RampLandingBackM >= -HX + 1.0);
	// 荷入れ口は城門（正面）と違う面にある（石段とは別の入口）。
	TestTrue(TEXT("荷入れ口は城門の石段の幅の外"), Cargo.Y > EvsCastle::StairHalfWidthM + 1.0);
	return true;
}

// 世界 W1 のガレリア（第 5 章の舞台）：手置きの「中央神殿」と「療養所」が計画に置かれ、検査の誤りにならない。
// 物語の人の立ち位置（市門のそば・井戸・神殿の前・療養所の前・水運びの曲がり角・使いの立つ所）へ、市門から歩いて着ける。
// サイナス城下の中心から、ガレリアの市門のそばへも歩いて着ける（街道でつながっている）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCastleW1GaleriaTest, "Evs.Core.Castle.W1Galeria", EvsCastleTestFlags)
bool FEvsCastleW1GaleriaTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	FEvsGenPlan Plan;
	if (!TestTrue(TEXT("ゲームの世界 W1 を読める"), CastleLoadW1(Doc, Plan)))
	{
		return false;
	}
	const FEvsTownDef* Galeria = Doc.FindTown(TEXT("TWN-000008"));
	const FEvsTownDef* Sinas = Doc.FindTown(TEXT("TWN-000801"));
	if (!TestNotNull(TEXT("ガレリアがある"), Galeria) || !TestNotNull(TEXT("サイナス城下がある"), Sinas))
	{
		return false;
	}

	// 1. 手置きの建物が 2 つあり、計画に置かれている。
	TArray<FString> NewIds;
	const FEvsBuildingDef* Temple = Galeria->Buildings.FindByPredicate([](const FEvsBuildingDef& B) { return B.Name == TEXT("中央神殿"); });
	const FEvsBuildingDef* Clinic = Galeria->Buildings.FindByPredicate([](const FEvsBuildingDef& B) { return B.Name == TEXT("療養所"); });
	if (TestNotNull(TEXT("「中央神殿」がある"), Temple))
	{
		TestTrue(TEXT("「中央神殿」は手置きの神殿"), Temple->Type == EEvsBuildingType::Temple && Temple->Placement == EEvsPlacement::Manual);
		NewIds.Add(Temple->Id);
	}
	if (TestNotNull(TEXT("「療養所」がある"), Clinic))
	{
		TestTrue(TEXT("「療養所」は手置きの民家"), Clinic->Type == EEvsBuildingType::House && Clinic->Placement == EEvsPlacement::Manual);
		NewIds.Add(Clinic->Id);
	}
	for (const FString& Id : NewIds)
	{
		TestTrue(FString::Printf(TEXT("%s が計画にある"), *Id), Plan.Buildings.ContainsByPredicate([&Id](const FEvsGenBuilding& B) { return B.Id == Id; }));
	}
	TestEqual(TEXT("置ききれなかった建物は無い"), Plan.Unplaced.FindRef(Galeria->Id), 0);

	// 2. 検査の誤りにならない。
	for (const FEvsCheckIssue& Issue : EvsWorldCheck::Run(Doc, Plan))
	{
		if (Issue.Severity != EEvsCheckSeverity::Error)
		{
			continue;
		}
		for (const FString& Id : NewIds)
		{
			if (Issue.ToString().Contains(Id))
			{
				AddError(FString::Printf(TEXT("ガレリアの新しい建物に関する誤り：%s"), *Issue.ToString()));
			}
		}
	}

	// 3. 歩ける升目で、市門のそばから物語の立ち位置へ着ける。
	const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(Base, Plan);
	const FEvsWalkGrid Grid = EvsWalkGrid::BuildWalkGrid(Doc, Plan, Terrain);
	const FVector2D GateLocal(36.0, -60.0);
	FVector2D GateNear = EvsWorldDocOps::TownToWorld(*Galeria, GateLocal);
	if (!Grid.IsWalkable(GateNear))
	{
		FVector2D Found;
		if (TestTrue(TEXT("市門のそばの点の近くに歩ける所がある"), Grid.FindNearestWalkable(GateNear, 3, Found)))
		{
			AddInfo(FString::Printf(TEXT("市門のそば (36,-60) は歩けない。%.1fm 離れた所を使う"), FVector2D::Distance(GateNear, Found)));
			GateNear = Found;
		}
	}
	struct FSpot { const TCHAR* Name; FVector2D Local; };
	const FSpot Spots[] = {
		{ TEXT("共同井戸のそば"), FVector2D(-24.0, -16.0) },
		{ TEXT("神殿の前"), FVector2D(-30.0, -26.0) },
		{ TEXT("療養所の前"), FVector2D(-50.0, -16.0) },
		{ TEXT("水運びの曲がり角"), FVector2D(-45.0, -12.0) },
		{ TEXT("使いの立つ所"), FVector2D(30.0, -57.0) },
	};
	for (const FSpot& Spot : Spots)
	{
		FVector2D Target = EvsWorldDocOps::TownToWorld(*Galeria, Spot.Local);
		if (!Grid.IsWalkable(Target))
		{
			FVector2D Found;
			if (!Grid.FindNearestWalkable(Target, 3, Found))
			{
				AddError(FString::Printf(TEXT("%s (%.0f,%.0f) の 3m 以内に歩ける所が無い"), Spot.Name, Spot.Local.X, Spot.Local.Y));
				continue;
			}
			AddInfo(FString::Printf(TEXT("%s (%.0f,%.0f) は歩けない。%.1fm 離れた所を使う"), Spot.Name, Spot.Local.X, Spot.Local.Y, FVector2D::Distance(Target, Found)));
			Target = Found;
		}
		TestTrue(FString::Printf(TEXT("市門のそばから「%s」へ歩いて着ける"), Spot.Name), Grid.Reachable(GateNear, Target));
	}

	// 4. サイナス城下の中心付近から、ガレリアの市門のそばへ歩いて着ける。
	FVector2D SinasStart = Sinas->Center;
	if (!Grid.IsWalkable(SinasStart) && !Grid.FindNearestWalkable(SinasStart, 20, SinasStart))
	{
		AddError(TEXT("サイナス城下の中心の近くに歩ける所が無い"));
	}
	else
	{
		TestTrue(TEXT("サイナス城下の中心付近から、ガレリアの市門のそばへ歩いて着ける"), Grid.Reachable(SinasStart, GateNear));
	}
	return true;
}

// 世界 W1 のガレリアの「大階段」（第 6 章の舞台。DEC-324）：手置きの大階段が計画に置かれ、検査の誤りにならない。
// 踊り場は石段の下より台の高さぶん高く、荷車坂は勾配 15% 以下で石段の下の側から踊り場へ上る。
// 石段の下・荷車坂の下から踊り場へ、踊り場から共同井戸のそばと市門のそばへ、歩ける升目で着ける。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCastleW1GrandStairTest, "Evs.Core.Castle.W1GrandStair", EvsCastleTestFlags)
bool FEvsCastleW1GrandStairTest::RunTest(const FString& Parameters)
{
	// 種類と寸法の決まり。
	EEvsBuildingType Parsed = EEvsBuildingType::House;
	TestTrue(TEXT("GrandStair を読める"), EvsWorldGen::ParseBuildingType(TEXT("GrandStair"), Parsed) && Parsed == EEvsBuildingType::GrandStair);
	TestEqual(TEXT("GrandStair の名前へ戻せる"), FString(EvsWorldGen::BuildingTypeKey(EEvsBuildingType::GrandStair)), FString(TEXT("GrandStair")));
	TestTrue(TEXT("大階段は目印の建物（割り当てに数えない）"), EvsWorldDocOps::IsLandmarkBuilding(EEvsBuildingType::GrandStair));
	TestTrue(TEXT("大階段は上を歩ける"), EvsWorldDocOps::IsWalkableStructure(EEvsBuildingType::GrandStair));
	TestFalse(TEXT("城は上を歩ける建物ではない"), EvsWorldDocOps::IsWalkableStructure(EEvsBuildingType::Castle));
	TestEqual(TEXT("城の番号は 5 のまま"), static_cast<int32>(EEvsBuildingType::Castle), 5);
	TestEqual(TEXT("大階段の番号は 6"), static_cast<int32>(EEvsBuildingType::GrandStair), 6);
	TestTrue(TEXT("荷車坂の勾配は 15% 以下"), EvsGrandStair::PodiumM / EvsGrandStair::RampSlopeLengthM <= EvsGrandStair::RampMaxGradient);
	TestTrue(TEXT("荷車坂は底面の奥行の内側"), EvsGrandStair::RampSlopeLengthM <= EvsGrandStair::DepthM);
	TestEqual(TEXT("荷車坂は縁で地面の高さ"), EvsGrandStair::RampHeightM(0.0), 0.0);
	TestEqual(TEXT("荷車坂は上りきると踊り場の高さ"), EvsGrandStair::RampHeightM(EvsGrandStair::RampSlopeLengthM), EvsGrandStair::PodiumM);
	TestEqual(TEXT("石段は 8 段"), EvsGrandStair::StairSteps, 8);
	{
		const FVector Size = EvsWorldDocOps::BuildingSizeM(EEvsBuildingType::GrandStair);
		TestTrue(TEXT("底面は石段と踊り場と荷車坂を含む"), FMath::IsNearlyEqual(Size.X, EvsGrandStair::DepthM) && Size.Y >= (EvsGrandStair::LandingHalfWidthM + EvsGrandStair::RampWidthM) * 2.0 - 1e-6);
	}

	FEvsWorldDoc Doc;
	FEvsGenPlan Plan;
	if (!TestTrue(TEXT("ゲームの世界 W1 を読める"), CastleLoadW1(Doc, Plan)))
	{
		return false;
	}
	const FEvsTownDef* Galeria = Doc.FindTown(TEXT("TWN-000008"));
	if (!TestNotNull(TEXT("ガレリアがある"), Galeria))
	{
		return false;
	}

	// 1. 手置きの「大階段」がちょうど 1 つあり、計画に置かれ、検査の誤りにならない。
	const FEvsBuildingDef* Def = Galeria->Buildings.FindByPredicate([](const FEvsBuildingDef& B) { return B.Name == TEXT("大階段"); });
	if (!TestNotNull(TEXT("「大階段」がある"), Def))
	{
		return false;
	}
	TestTrue(TEXT("「大階段」は手置きの GrandStair"), Def->Type == EEvsBuildingType::GrandStair && Def->Placement == EEvsPlacement::Manual);
	TestEqual(TEXT("大階段はガレリアに 1 つだけ"), Galeria->Buildings.FilterByPredicate([](const FEvsBuildingDef& B) { return B.Type == EEvsBuildingType::GrandStair; }).Num(), 1);
	const FEvsGenBuilding* Stair = Plan.Buildings.FindByPredicate([Def](const FEvsGenBuilding& B) { return B.Id == Def->Id; });
	if (!TestNotNull(TEXT("大階段が計画にある"), Stair))
	{
		return false;
	}
	TestEqual(TEXT("置ききれなかった建物は無い"), Plan.Unplaced.FindRef(Galeria->Id), 0);
	for (const FEvsCheckIssue& Issue : EvsWorldCheck::Run(Doc, Plan))
	{
		if (Issue.Severity == EEvsCheckSeverity::Error && Issue.ToString().Contains(Def->Id))
		{
			AddError(FString::Printf(TEXT("大階段に関する誤り：%s"), *Issue.ToString()));
		}
	}

	// 2. 歩く面の高さ：踊り場の上は、石段の下より台の高さぶん高い（歩く面の高さの表は EvsGrandStair::SurfaceHeightM で書く）。
	const double Yaw = FMath::DegreesToRadians(Stair->WorldYawDeg);
	const FVector2D Front(FMath::Cos(Yaw), FMath::Sin(Yaw));
	const FVector2D Right(-Front.Y, Front.X);
	auto ToLocal = [&](const FVector2D& World) { const FVector2D D = World - Stair->WorldPosM; return FVector2D(FVector2D::DotProduct(D, Front), FVector2D::DotProduct(D, Right)); };
	// 計画に置かれた建物の位置・向きから求めた高さ（地面は 0 とする）。底面の外・石段の脇は地面のまま（0）。
	auto SurfaceAt = [&](const FVector2D& World)
	{
		const FVector2D L = ToLocal(World);
		double H = 0.0;
		return EvsGrandStair::SurfaceHeightM(L.X, L.Y, H) ? H : 0.0;
	};
	const FVector2D StairFoot = EvsGrandStair::StairFootM(Stair->WorldPosM, Stair->WorldYawDeg);
	const FVector2D RampFoot = EvsGrandStair::RampFootM(Stair->WorldPosM, Stair->WorldYawDeg);
	const FVector2D Landing = EvsGrandStair::LandingCenterM(Stair->WorldPosM, Stair->WorldYawDeg);
	TestEqual(TEXT("石段の下は地面の高さ"), SurfaceAt(StairFoot), 0.0);
	TestEqual(TEXT("荷車坂の下は地面の高さ"), SurfaceAt(RampFoot), 0.0);
	TestTrue(FString::Printf(TEXT("踊り場の上は石段の下より台の高さ（%.2fm）ぶん高い"), EvsGrandStair::PodiumM), FMath::IsNearlyEqual(SurfaceAt(Landing) - SurfaceAt(StairFoot), EvsGrandStair::PodiumM, 1e-6));
	// 石段は 1 段ずつ（StepRiseM）高くなる。1 段目の中ほどと最上段の中ほど。
	TestTrue(TEXT("石段の 1 段目は StepRiseM"), FMath::IsNearlyEqual(SurfaceAt(Stair->WorldPosM + Front * (EvsGrandStair::DepthM * 0.5 - 0.5)), EvsGrandStair::StepRiseM, 1e-6));
	TestTrue(TEXT("石段の最上段は踊り場と同じ高さ"), FMath::IsNearlyEqual(SurfaceAt(Stair->WorldPosM + Front * (EvsGrandStair::DepthM * 0.5 - EvsGrandStair::StairSteps + 0.5)), EvsGrandStair::PodiumM, 1e-6));
	// 荷車坂の中心線：正面の縁から奥へ 0.5m ごとに、隣との勾配が 15% 以下で、上りきると踊り場の高さ。
	{
		double Previous = SurfaceAt(RampFoot);
		double Worst = 0.0;
		for (double D = 0.5; D <= EvsGrandStair::DepthM - 0.25; D += 0.5)
		{
			const double H = SurfaceAt(RampFoot - Front * D);
			Worst = FMath::Max(Worst, FMath::Abs(H - Previous) / 0.5);
			Previous = H;
		}
		TestTrue(FString::Printf(TEXT("荷車坂の中心線の勾配は 15%% 以下（最大 %.1f%%）"), Worst * 100.0), Worst <= EvsGrandStair::RampMaxGradient + 1e-9);
		TestTrue(TEXT("荷車坂は上りきると踊り場の高さ"), FMath::IsNearlyEqual(Previous, EvsGrandStair::PodiumM, 1e-6));
	}

	// 3・4. 歩ける升目（1 回だけ作る）。
	const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(Base, Plan);
	const FEvsWalkGrid Grid = EvsWalkGrid::BuildWalkGrid(Doc, Plan, Terrain);
	auto Walkable = [&](const TCHAR* Name, FVector2D Point, FVector2D& Out)
	{
		if (Grid.IsWalkable(Point))
		{
			Out = Point;
			return true;
		}
		if (Grid.FindNearestWalkable(Point, 3, Out))
		{
			AddInfo(FString::Printf(TEXT("%s は歩けない。%.1fm 離れた所を使う"), Name, FVector2D::Distance(Point, Out)));
			return true;
		}
		AddError(FString::Printf(TEXT("%s の 3m 以内に歩ける所が無い"), Name));
		return false;
	};
	FVector2D StairFootW, RampFootW, LandingW, WellW, GateW;
	const bool bAllPoints = Walkable(TEXT("石段の下"), StairFoot, StairFootW) & Walkable(TEXT("荷車坂の下"), RampFoot, RampFootW) & Walkable(TEXT("踊り場"), Landing, LandingW)
		& Walkable(TEXT("共同井戸のそば"), EvsWorldDocOps::TownToWorld(*Galeria, FVector2D(-24.0, -16.0)), WellW)
		& Walkable(TEXT("市門のそば"), EvsWorldDocOps::TownToWorld(*Galeria, FVector2D(36.0, -60.0)), GateW);
	if (bAllPoints)
	{
		TestTrue(TEXT("石段の下から荷車坂の下へ歩いて着ける"), Grid.Reachable(StairFootW, RampFootW));
		TestTrue(TEXT("荷車坂の下から踊り場へ歩いて着ける"), Grid.Reachable(RampFootW, LandingW));
		TestTrue(TEXT("石段の下から踊り場へ歩いて着ける"), Grid.Reachable(StairFootW, LandingW));
		TestTrue(TEXT("踊り場から共同井戸のそばへ歩いて着ける"), Grid.Reachable(LandingW, WellW));
		TestTrue(TEXT("踊り場から市門のそばへ歩いて着ける"), Grid.Reachable(LandingW, GateW));
	}
	return true;
}

#endif
