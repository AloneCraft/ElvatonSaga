// アルデラ（仕様書の呼び名はラゴン城。DEC-480・483。手引き 57）の、W1 のデータの試験。
// 確かめるのは、遊べるかどうか：坑道と山道の出口から町へ入れ、どの建物の扉の前へも、町の人の前へも歩ける。段の割り当て（宿は下、館は上）が守られている。
#include "Misc/AutomationTest.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsDungeon.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsAlderaTownTest
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsAlderaTownTest, "Evs.Core.WorldTowns.Aldera", EvsAlderaTownTest::Flags)
bool FEvsAlderaTownTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	const FString Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	if (!TestTrue(TEXT("W1 を読める"), EvsWorldDocIO::Load(Project / TEXT("WorldData") / TEXT("W1"), Doc, Errors)))
	{
		return false;
	}
	const FString TownId = TEXT("TWN-001602");
	const FEvsTownDef* Town = Doc.FindTown(TownId);
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsGenTownPad* Pad = Plan.Pads.FindByPredicate([&TownId](const FEvsGenTownPad& P) { return P.TownId == TownId; });
	const FEvsGenPlaza* Plaza = Plan.Plazas.FindByPredicate([&TownId](const FEvsGenPlaza& P) { return P.TownId == TownId; });
	const FEvsWorldDungeon* Tunnel = Doc.Dungeons.Dungeons.FindByPredicate([](const FEvsWorldDungeon& D) { return D.Key == TEXT("ragon_tunnel"); });
	if (!TestTrue(TEXT("町・ならし・広場・坑道がある"), Town && Pad && Plaza && Tunnel))
	{
		return false;
	}

	// 大きさと段（DEC-480）。
	TestEqual(TEXT("名前はアルデラ"), Town->Name, FString(TEXT("アルデラ")));
	TestEqual(TEXT("半径 90m"), Town->RadiusM, 90.0);
	TestEqual(TEXT("6 段"), Pad->TerraceCount, 6);
	TestTrue(TEXT("段の壁は 14m 以下"), Pad->MaxTerraceWallM <= EvsWorldGen::TerraceWallMaxM);
	TestTrue(TEXT("切土・盛土は、ふつうの町の上限 12m を超え、段々の町の上限 22m に収まる"),
		Pad->MaxCutFillM > EvsWorldGen::SiteCutFillLimitM(0) && Pad->MaxCutFillM <= EvsWorldGen::SiteCutFillLimitM(Pad->TerraceCount));

	// 建物 24 棟と、段の割り当て（下から 0〜5）。
	auto TierOf = [Pad](const FVector2D& P)
	{
		const double U = FVector2D::DotProduct(P - Pad->CenterM, Pad->TerraceDir);
		return FMath::Clamp(FMath::FloorToInt32((U + Pad->RadiusM) / (2.0 * Pad->RadiusM / Pad->TerraceCount)), 0, Pad->TerraceCount - 1);
	};
	int32 Total = 0;
	TArray<int32> InnTiers, ShopTiers, HallTiers;
	TSet<int32> HouseTiers;
	for (const FEvsGenBuilding& B : Plan.Buildings)
	{
		if (B.TownId != TownId)
		{
			continue;
		}
		++Total;
		const int32 Tier = TierOf(B.WorldPosM);
		if (B.Type == EEvsBuildingType::Inn) { InnTiers.Add(Tier); }
		else if (B.Type == EEvsBuildingType::Shop) { ShopTiers.Add(Tier); }
		else if (B.Type == EEvsBuildingType::Hall) { HallTiers.Add(Tier); }
		else { HouseTiers.Add(Tier); }
	}
	TestEqual(TEXT("建物は 24 棟"), Total, 24);
	TestTrue(TEXT("宿はいちばん下の段、老王の館はいちばん上の段に 1 棟ずつ"), InnTiers.Num() == 1 && InnTiers[0] == 0 && HallTiers.Num() == 1 && HallTiers[0] == 5);
	TestTrue(TEXT("店は 2 棟。1 つ目（武器屋）が 2 段目、2 つ目（道具屋）が 3 段目（towns.json の施設の順と同じ）"), ShopTiers.Num() == 2 && ShopTiers[0] == 1 && ShopTiers[1] == 2);
	TestEqual(TEXT("家は下から 5 つの段に分かれる"), HouseTiers.Num(), 5);

	// 町のまわりを 1m の升に分け、坂 30 度までと建物の外だけを歩いて、坑道の出口から着ける所を調べる。
	const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(Base, Plan);
	const int32 Side = 240;
	const FVector2D Corner = Town->Center - FVector2D(Side * 0.5, Side * 0.5);
	auto At = [Side](int32 X, int32 Y) { return X * Side + Y; };
	auto CenterOf = [Corner](int32 X, int32 Y) { return Corner + FVector2D(X + 0.5, Y + 0.5); };
	auto CellOf = [Corner, Side](const FVector2D& P) { return FIntPoint(FMath::Clamp(FMath::FloorToInt32(P.X - Corner.X), 1, Side - 2), FMath::Clamp(FMath::FloorToInt32(P.Y - Corner.Y), 1, Side - 2)); };
	TArray<double> Height;
	TArray<uint8> Blocked, Seen;
	Height.SetNumZeroed(Side * Side);
	Blocked.SetNumZeroed(Side * Side);
	Seen.SetNumZeroed(Side * Side);
	for (int32 X = 0; X < Side; ++X)
	{
		for (int32 Y = 0; Y < Side; ++Y)
		{
			const FVector2D P = CenterOf(X, Y);
			Height[At(X, Y)] = Terrain.HeightM(P.X, P.Y);
			for (const FEvsGenBuilding& B : Plan.Buildings)
			{
				if (B.TownId == TownId)
				{
					const double Yaw = FMath::DegreesToRadians(B.WorldYawDeg);
					const FVector2D Front(FMath::Cos(Yaw), FMath::Sin(Yaw)), D = P - B.WorldPosM;
					Blocked[At(X, Y)] |= FMath::Abs(FVector2D::DotProduct(D, Front)) < B.SizeM.X * 0.5 + 0.5 && FMath::Abs(D.X * -Front.Y + D.Y * Front.X) < B.SizeM.Y * 0.5 + 0.5 ? 1 : 0;
				}
			}
		}
	}
	const double MaxRise = FMath::Tan(FMath::DegreesToRadians(30.0));
	TArray<FIntPoint> Queue;
	Queue.Add(CellOf(FVector2D(Tunnel->ExitToX, Tunnel->ExitToY)));
	Seen[At(Queue[0].X, Queue[0].Y)] = 1;
	for (int32 Head = 0; Head < Queue.Num(); ++Head)
	{
		const FIntPoint Cell = Queue[Head];
		for (const FIntPoint& Step : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
		{
			const int32 X = Cell.X + Step.X, Y = Cell.Y + Step.Y;
			if (X >= 0 && Y >= 0 && X < Side && Y < Side && !Seen[At(X, Y)] && !Blocked[At(X, Y)] && FMath::Abs(Height[At(X, Y)] - Height[At(Cell.X, Cell.Y)]) <= MaxRise)
			{
				Seen[At(X, Y)] = 1;
				Queue.Add(FIntPoint(X, Y));
			}
		}
	}
	auto Reached = [&](const FVector2D& P) { const FIntPoint Cell = CellOf(P); return Seen[At(Cell.X, Cell.Y)] != 0; };
	TestTrue(TEXT("坑道の出口は、町の円の中か、すぐ外（10m 以内）"), FVector2D::Distance(FVector2D(Tunnel->ExitToX, Tunnel->ExitToY), Town->Center) <= Town->RadiusM + 10.0);
	TestTrue(TEXT("坑道の出口から、いちばん上の段の広場まで歩ける"), Reached(Plaza->CenterM));
	for (const FEvsGenBuilding& B : Plan.Buildings)
	{
		if (B.TownId == TownId)
		{
			const double Yaw = FMath::DegreesToRadians(B.WorldYawDeg);
			TestTrue(FString::Printf(TEXT("建物 %s の扉の前へ歩ける"), *B.Id), Reached(B.WorldPosM + FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw)) * (B.SizeM.X * 0.5 + 1.5)));
		}
	}

	// 山道の終わりが、町の門に着く。
	const FEvsGenStrip* Trail = Plan.Highways.FindByPredicate([](const FEvsGenStrip& S) { return S.OwnerId.StartsWith(TEXT("CON-001861")); });
	if (TestTrue(TEXT("山道がある"), Trail && Trail->PointsM.Num() > 1))
	{
		const FVector2D& A = Trail->PointsM[0];
		const FVector2D& Z = Trail->PointsM.Last();
		const FVector2D End = FVector2D::Distance(A, Town->Center) < FVector2D::Distance(Z, Town->Center) ? A : Z;
		TestTrue(TEXT("山道の端は町の円の縁にあり、坑道の出口と行き来できる"), FMath::Abs(FVector2D::Distance(End, Town->Center) - Town->RadiusM) <= 10.0 && Reached(End));
	}

	// 町の人 40 人（GameData の location は広場の中心からのずれ）：歩いて行ける平らな所に、互いに 4m 以上離れて立つ。どの段にも人がいる。
	FString Text;
	TSharedPtr<FJsonObject> Scenario;
	if (!TestTrue(TEXT("scenario_minimal.json を読める"), FFileHelper::LoadFileToString(Text, *(Project / TEXT("GameData") / TEXT("scenario_minimal.json")))
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Scenario) && Scenario.IsValid()))
	{
		return false;
	}
	TArray<FVector2D> People;
	TSet<int32> PeopleTiers;
	for (const TSharedPtr<FJsonValue>& Value : Scenario->GetArrayField(TEXT("talkers")))
	{
		const TSharedPtr<FJsonObject> Talker = Value->AsObject();
		FString Where;
		if (!Talker->TryGetStringField(TEXT("town"), Where) || Where != TownId)
		{
			continue;
		}
		const FString Id = Talker->GetStringField(TEXT("id"));
		const TSharedPtr<FJsonObject> Location = Talker->GetObjectField(TEXT("location"));
		const FVector2D P = Plaza->CenterM + FVector2D(Location->GetNumberField(TEXT("x")), Location->GetNumberField(TEXT("y")));
		const FIntPoint Cell = CellOf(P);
		double Low = Height[At(Cell.X, Cell.Y)], High = Low;
		bool bOpen = true;
		for (int32 DX = -1; DX <= 1; ++DX)
		{
			for (int32 DY = -1; DY <= 1; ++DY)
			{
				Low = FMath::Min(Low, Height[At(Cell.X + DX, Cell.Y + DY)]);
				High = FMath::Max(High, Height[At(Cell.X + DX, Cell.Y + DY)]);
				bOpen &= Seen[At(Cell.X + DX, Cell.Y + DY)] != 0;
			}
		}
		TestTrue(Id + TEXT(" は町の円の中の、歩いて行ける平らな所に立つ"), bOpen && High - Low <= 0.6 && FVector2D::Distance(P, Town->Center) < Town->RadiusM);
		for (const FVector2D& Other : People)
		{
			TestTrue(Id + TEXT(" は、ほかの人から 4m 以上離れて立つ"), FVector2D::Distance(P, Other) >= 4.0);
		}
		People.Add(P);
		PeopleTiers.Add(TierOf(P));
	}
	TestEqual(TEXT("町の人は 40 人"), People.Num(), 40);
	TestEqual(TEXT("どの段にも人がいる"), PeopleTiers.Num(), 6);
	return true;
}

#endif
