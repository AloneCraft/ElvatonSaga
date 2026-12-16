// 段々の町（terraces）の地面の高さの規則の試験：普通の町は基準面と同じ、段は平ら、階段の道はゆるい坂、段の壁は歩けない急さ、段の数の確かめ。
// ワールドに触れない（人工の基準面だけで調べる）。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Etr の頭を付ける。
#include "Misc/AutomationTest.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EtrFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	constexpr double EtrWalkLimit = 0.58;	// 歩ける勾配の上限（歩行格子）

	// 中心 (100, 50)、半径 60m、4 段（壁は 12m ずつ）、登る向きは +X の段々の町の基準面。
	FEvsGenTownPad EtrTerracedPad()
	{
		FEvsGenTownPad Pad;
		Pad.TownId = TEXT("etr");
		Pad.CenterM = FVector2D(100.0, 50.0);
		Pad.RadiusM = 60.0;
		Pad.HeightM = 18.0;
		Pad.TerraceCount = 4;
		Pad.TerraceDir = FVector2D(1.0, 0.0);
		Pad.TerraceHeightsM = { 0.0, 12.0, 24.0, 36.0 };
		Pad.MaxTerraceWallM = 12.0;
		return Pad;
	}

	// 登る向きの座標 U と、直角の座標 V の点（段の幅は 30m。境目は U = -30, 0, 30）。
	FVector2D EtrAt(const FEvsGenTownPad& Pad, double U, double V)
	{
		return Pad.CenterM + Pad.TerraceDir * U + FVector2D(-Pad.TerraceDir.Y, Pad.TerraceDir.X) * V;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEtrRulesTest, "Evs.Core.Terrace.Rules", EtrFlags)
bool FEvsEtrRulesTest::RunTest(const FString& Parameters)
{
	// (a) 普通の町：地面の高さは基準面と同じ。
	{
		FEvsGenTownPad Plain;
		Plain.CenterM = FVector2D(10.0, -20.0);
		Plain.RadiusM = 80.0;
		Plain.HeightM = 7.5;
		Plain.SlopeX = 0.03;
		Plain.SlopeY = -0.02;
		bool bSame = true;
		for (double X = -50.0; X <= 70.0; X += 13.0)
		{
			for (double Y = -90.0; Y <= 50.0; Y += 17.0)
			{
				bSame &= FMath::IsNearlyEqual(Plain.GroundHeightAt(FVector2D(X, Y)), Plain.PlaneHeightAt(FVector2D(X, Y)), 1e-9);
			}
		}
		TestTrue(TEXT("普通の町は、地面の高さが基準面と同じ"), bSame);
		FEvsGenTownPad OneBand = EtrTerracedPad();
		OneBand.TerraceCount = 1;	// 2 未満は段々として扱わない
		TestTrue(TEXT("段の数が 2 未満なら基準面のまま"), FMath::IsNearlyEqual(OneBand.GroundHeightAt(OneBand.CenterM), OneBand.PlaneHeightAt(OneBand.CenterM), 1e-9));
	}

	const FEvsGenTownPad Pad = EtrTerracedPad();

	// (b) 階段の道と壁から離れた所は、段の高さで平ら。
	{
		const double Centers[4] = { -45.0, -15.0, 15.0, 45.0 };
		bool bFlat = true;
		for (int32 K = 0; K < 4; ++K)
		{
			for (double DU = -12.0; DU <= 12.0; DU += 3.0)
			{
				for (double V = 8.0; V <= 20.0; V += 4.0)
				{
					for (const double Sign : { -1.0, 1.0 })
					{
						bFlat &= FMath::IsNearlyEqual(Pad.GroundHeightAt(EtrAt(Pad, Centers[K] + DU, Sign * V)), Pad.TerraceHeightsM[K], 1e-9);
					}
				}
			}
		}
		TestTrue(TEXT("段の中は、階段の道と壁から離れれば平ら（段の高さ）"), bFlat);
	}

	// (c) 階段の道：登る向きに高さが下がらず、1m あたりの勾配が歩ける上限より小さい。端は両端の段の高さ。
	{
		bool bMonotonic = true;
		double MaxGrade = 0.0;
		double Previous = Pad.GroundHeightAt(EtrAt(Pad, -Pad.RadiusM, 0.0));
		for (double U = -Pad.RadiusM + 1.0; U <= Pad.RadiusM + 1e-9; U += 1.0)
		{
			const double Height = Pad.GroundHeightAt(EtrAt(Pad, U, 0.0));
			bMonotonic &= Height >= Previous - 1e-9;
			MaxGrade = FMath::Max(MaxGrade, FMath::Abs(Height - Previous));	// 1m ごとの差 = 勾配
			Previous = Height;
		}
		TestTrue(TEXT("階段の道は、登る向きに高さが下がらない"), bMonotonic);
		TestTrue(FString::Printf(TEXT("階段の道の勾配が歩ける上限より小さい（最大 %.3f）"), MaxGrade), MaxGrade < EtrWalkLimit);
		TestTrue(TEXT("階段の道は、いちばん低い段の中心で低い段の高さ"), FMath::IsNearlyEqual(Pad.GroundHeightAt(EtrAt(Pad, -45.0, 0.0)), 0.0, 1e-9));
		TestTrue(TEXT("階段の道は、いちばん高い段の中心で高い段の高さ"), FMath::IsNearlyEqual(Pad.GroundHeightAt(EtrAt(Pad, 45.0, 0.0)), 36.0, 1e-9));
		TestTrue(TEXT("階段の道の幅の内（半幅 4m）でも同じ高さ"), FMath::IsNearlyEqual(Pad.GroundHeightAt(EtrAt(Pad, 0.0, EvsWorldGen::StairLaneHalfWidthM)), Pad.GroundHeightAt(EtrAt(Pad, 0.0, 0.0)), 1e-9));
	}

	// (d) 階段の道の外では、段の境目をまたぐと 1m で歩けない急さの差が付く。
	{
		bool bSteep = true;
		for (int32 Boundary = 1; Boundary < 4; ++Boundary)
		{
			const double U = -Pad.RadiusM + Boundary * (2.0 * Pad.RadiusM / 4.0);
			for (const double V : { -20.0, -10.0, 10.0, 20.0 })
			{
				const double Low = Pad.GroundHeightAt(EtrAt(Pad, U - 0.5, V));
				const double High = Pad.GroundHeightAt(EtrAt(Pad, U + 0.5, V));
				bSteep &= (High - Low) > EtrWalkLimit * 1.0;
			}
		}
		TestTrue(TEXT("階段の道の外の壁は、1m の勾配が歩ける上限を超える"), bSteep);
		TestTrue(TEXT("壁の定数が決まりの範囲"), EvsWorldGen::TerraceWallBlendM > 0.0 && EvsWorldGen::TerraceWallMaxM >= Pad.MaxTerraceWallM && EvsWorldGen::TerraceKeepoutM > 0.0);
	}

	// 横道：半径 60m・4 段なら、段の下端（-60、-30、0、30）から 3m + 2.5m だけ内側。上側の奥行きに 8x7 の家（余白込み 8m）が入る。
	{
		bool bAt = true;
		for (int32 K = 0; K < 4; ++K)
		{
			const double Low = -60.0 + 30.0 * K;
			bAt &= FMath::IsNearlyEqual(EvsWorldGen::TerraceCrossStreetU(60.0, 4, K), Low + 5.5, 1e-9);
			// 家（奥行き 7m + 余白 1.5m×2）を、街路の縁 + 下がり 2m の先に置いて、次の壁から TerraceKeepoutM 以上残る。
			const double Far = Low + 5.5 + 2.5 + EvsWorldGen::BuildingSetbackM + 7.0 + 1.5;
			bAt &= Far <= Low + 30.0 - EvsWorldGen::TerraceKeepoutM;
		}
		TestTrue(TEXT("横道は各段の低い端に沿い、上側に家が入る奥行きがある"), bAt);
	}

	// 段の数の確かめ：0 と 2〜6 は通り、1 と 7 は誤りに「terraces」が出る。
	{
		FEvsWorldDoc Doc;
		FEvsTownDef Town;
		Town.Id = TEXT("etr_town");
		Town.Name = TEXT("etr_town");
		Doc.Towns.Add(Town);
		auto ErrorsAbout = [&Doc](int32 Terraces)
		{
			Doc.Towns[0].Terraces = Terraces;
			TArray<FString> Errors;
			EvsWorldDocOps::Validate(Doc, Errors);
			return FString::Join(Errors, TEXT("\n")).Contains(TEXT("terraces"));
		};
		TestFalse(TEXT("terraces 0 は誤りにならない"), ErrorsAbout(0));
		TestFalse(TEXT("terraces 2 は誤りにならない"), ErrorsAbout(2));
		TestFalse(TEXT("terraces 6 は誤りにならない"), ErrorsAbout(6));
		TestTrue(TEXT("terraces 1 は誤り"), ErrorsAbout(1));
		TestTrue(TEXT("terraces 7 は誤り"), ErrorsAbout(7));
		TestTrue(TEXT("terraces が負なら誤り"), ErrorsAbout(-1));
	}

	// (f) 石垣の標本（DEC-331）：境ごと・左右ごとの連なり。階段の道の外側だけ、境の線の上で、段の差が 12m 前後、v が増える向きに並ぶ。
	{
		const FEvsTerrainSettings Settings;
		const TArray<FEvsMountainDef> NoMountains;
		const FEvsGenTerrain Terrain(Settings, NoMountains, TArray<FEvsGenTownPad>{ Pad });
		const TArray<TArray<FEvsGenTerraceWallPoint>> Runs = EvsWorldGen::TerraceWallRuns(Pad, Terrain);
		TestEqual(TEXT("境 3 本 × 左右で、石垣の連なりは 6 本"), Runs.Num(), 6);
		const FVector2D Side(-Pad.TerraceDir.Y, Pad.TerraceDir.X);
		bool bAllOk = true;
		bool bRiseOk = true;
		bool bOrdered = true;
		for (const TArray<FEvsGenTerraceWallPoint>& Run : Runs)
		{
			bAllOk &= Run.Num() >= 2;
			double Previous = -1.0e9;
			for (const FEvsGenTerraceWallPoint& Point : Run)
			{
				const double V = FVector2D::DotProduct(Point.BoundaryM - Pad.CenterM, Side);
				const double U = FVector2D::DotProduct(Point.BoundaryM - Pad.CenterM, Pad.TerraceDir);
				const bool bOnBoundary = FMath::IsNearlyEqual(FMath::Fmod(U + Pad.RadiusM, 30.0), 0.0, 1e-6) || FMath::IsNearlyEqual(FMath::Fmod(U + Pad.RadiusM, 30.0), 30.0, 1e-6);
				bAllOk &= bOnBoundary && FMath::Abs(V) >= EvsWorldGen::StairLaneHalfWidthM + EvsWorldGen::TerraceWallBlendM - 1e-6;
				bRiseOk &= Point.HighM - Point.LowM >= EvsWorldGen::TerraceWallMinRiseM;
				bOrdered &= V > Previous;
				Previous = V;
			}
			// 町の中（半径の内側）の標本は、段の差が壁の高さ 12m と同じ。
			const FEvsGenTerraceWallPoint& First = Run[0];
			const FEvsGenTerraceWallPoint& Last = Run.Last();
			const FEvsGenTerraceWallPoint& Mid = FMath::Abs(FVector2D::DotProduct(First.BoundaryM - Pad.CenterM, Side)) < FMath::Abs(FVector2D::DotProduct(Last.BoundaryM - Pad.CenterM, Side)) ? First : Last;
			bRiseOk &= FMath::IsNearlyEqual(Mid.HighM - Mid.LowM, 12.0, 0.5);
		}
		TestTrue(TEXT("石垣の標本は、階段の道の外側の、境の線の上にある"), bAllOk);
		TestTrue(TEXT("石垣の標本の段の差は、最小の差以上で、町の中は壁の高さ"), bRiseOk);
		TestTrue(TEXT("石垣の連なりは v が増える向きに並ぶ"), bOrdered);
		FEvsGenTownPad Plain = Pad;
		Plain.TerraceCount = 0;
		TestEqual(TEXT("普通の町には石垣の標本が無い"), EvsWorldGen::TerraceWallRuns(Plain, Terrain).Num(), 0);
	}

	// (e) terraces が 0 のとき JSON に書かない：読み書きの補助（StripOptionalKeys）が内部の名前空間にあり、
	//     単独で呼べる入口が無いので、この試験では扱わない（EvsWorldDocIO::Save を通す往復の試験は、世界の文書一式が要るため）。
	return true;
}

#endif
