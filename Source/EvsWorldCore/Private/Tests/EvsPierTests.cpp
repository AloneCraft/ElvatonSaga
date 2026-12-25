// 桟橋の置き場所（GameData/towns.json の pier と farPiers。手引き 22、DEC-459）と、世界の地面の突き合わせ。
// 確かめるのは、遊べるかどうか：町から歩いて着く、そばに立つ人の足元も平ら、向いた先に水がある。W1 と W2 の両方で見る。
#include "Misc/AutomationTest.h"
#include "Async/ParallelFor.h"
#include "Dom/JsonObject.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsDungeon.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsPierTest
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	struct FRow
	{
		FString Name;
		FVector2D PlaceM = FVector2D::ZeroVector;
		FVector2D FromM = FVector2D::ZeroVector;	// ここから歩いて来られること
		double YawDeg = 0.0;
		double WaterM = 0.0;
		double FlatM = 5.0;	// 平らかを見る半径（町の桟橋は、そばに人が立つ）
	};

	FVector2D PointOf(const FJsonObject& Pier)
	{
		const TSharedPtr<FJsonObject> P = Pier.GetObjectField(TEXT("location"));
		return FVector2D(P->GetNumberField(TEXT("x")), P->GetNumberField(TEXT("y")));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPierPlaceTest, "Evs.Core.World.Piers", EvsPierTest::Flags)
bool FEvsPierPlaceTest::RunTest(const FString& Parameters)
{
	using namespace EvsPierTest;
	const FString Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	FString Text;
	TSharedPtr<FJsonObject> Root;
	if (!TestTrue(TEXT("towns.json を読める"), FFileHelper::LoadFileToString(Text, *(Project / TEXT("GameData") / TEXT("towns.json")))
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid()))
	{
		return false;
	}
	for (const TCHAR* World : { TEXT("W1"), TEXT("W2") })
	{
		FEvsWorldDoc Doc;
		TArray<FString> Errors;
		if (!TestTrue(FString(World) + TEXT(" を読める"), EvsWorldDocIO::Load(Project / TEXT("WorldData") / World, Doc, Errors)))
		{
			return false;
		}
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
		const FEvsMaskTerrain* Mask = Base.GetMaskTerrain();
		const FEvsGenTerrain Terrain(Base, Plan);
		if (!TestTrue(TEXT("分類つきの地形がある"), Mask != nullptr))
		{
			return false;
		}
		TArray<FRow> Rows;
		for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(TEXT("towns")))
		{
			const TSharedPtr<FJsonObject> Town = Value->AsObject();
			const TSharedPtr<FJsonObject>* Pier = nullptr;
			if (!Town->TryGetObjectField(TEXT("pier"), Pier))
			{
				continue;
			}
			const FString Name = Town->GetStringField(TEXT("name"));
			const FEvsTownDef* Found = Doc.Towns.FindByPredicate([&Name](const FEvsTownDef& T) { return T.Name == Name; });
			if (TestTrue(Name + TEXT("：世界に町がある"), Found != nullptr))
			{
				Rows.Add({ Name, Found->Center + PointOf(**Pier), Found->Center, (*Pier)->GetNumberField(TEXT("yawDeg")), (*Pier)->GetNumberField(TEXT("waterM")) });
			}
		}
		TestEqual(FString(World) + TEXT("：桟橋のある町は 7 つ"), Rows.Num(), 7);
		for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(TEXT("farPiers")))
		{
			const TSharedPtr<FJsonObject> Pier = Value->AsObject();
			if (Pier->GetStringField(TEXT("world")) != World || Pier->GetStringField(TEXT("id")) != TEXT("pier_yuria"))
			{
				continue;	// 輪の島々の上り坂は Evs.Core.WorldDungeons.WestCavesReach が見る
			}
			const FEvsTownDef* Castle = Doc.Towns.FindByPredicate([](const FEvsTownDef& T) { return T.Name == TEXT("アーカサス城下"); });
			const FEvsWorldDungeon* Cave = Doc.Dungeons.Dungeons.FindByPredicate([](const FEvsWorldDungeon& D) { return D.Key == TEXT("yuria_cave"); });
			if (TestTrue(TEXT("ユリア島の町と洞窟がある"), Castle && Cave))
			{
				const double Yaw = Pier->GetNumberField(TEXT("yawDeg")), WaterM = Pier->GetNumberField(TEXT("waterM"));
				Rows.Add({ TEXT("ユリア島（アーカサス城下から）"), PointOf(*Pier), Castle->Center, Yaw, WaterM, 3.0 });
				Rows.Add({ TEXT("ユリア島（洞窟から）"), PointOf(*Pier), EvsDungeon::CellCenterM(Cave->Layout, EvsDungeon::FindCells(Cave->Layout, EvsDungeon::Entrance)[0]), Yaw, WaterM, 3.0 });
			}
		}
		TestEqual(FString(World) + TEXT("：町の 7 つと、ユリア島の 2 通りを見る"), Rows.Num(), 9);

		for (const FRow& Row : Rows)
		{
			const FString Name = FString(World) + TEXT(" ") + Row.Name;
			// 調べる所と、着いた一行やそばに立つ人の足元が、乾いた平らな所。
			const double Top = Terrain.HeightM(Row.PlaceM.X, Row.PlaceM.Y);
			TestTrue(Name + TEXT("：調べる所は水面より上"), Top > Row.WaterM + 0.5);
			double Off = 0.0;
			for (int32 Dir = 0; Dir < 16; ++Dir)
			{
				const double Angle = UE_DOUBLE_PI * Dir / 8.0;
				Off = FMath::Max(Off, FMath::Abs(Terrain.HeightM(Row.PlaceM.X + FMath::Cos(Angle) * Row.FlatM, Row.PlaceM.Y + FMath::Sin(Angle) * Row.FlatM) - Top));
			}
			TestTrue(FString::Printf(TEXT("%s：まわり %.0fm は平ら（差 %.2fm）"), *Name, Row.FlatM, Off), Off < 1.5);
			// 建物に重ならない。
			bool bClear = true;
			for (const FEvsGenBuilding& Building : Plan.Buildings)
			{
				bClear = bClear && FVector2D::Distance(Building.WorldPosM, Row.PlaceM) > FVector2D(Building.SizeM.X, Building.SizeM.Y).Size() * 0.5 + 3.0;
			}
			TestTrue(Name + TEXT("：建物から離れている"), bClear);
			// 向いた先の 60m 以内（EvsShip::SearchM）に、桟橋と同じ水面の水がある。
			const double Yaw = FMath::DegreesToRadians(Row.YawDeg);
			double WetAt = -1.0;
			for (double S = 1.0; S <= 60.0 && WetAt < 0.0; S += 0.5)
			{
				const FVector2D P = Row.PlaceM + FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw)) * S;
				const double SurfaceM = Mask->IsLakeAt(P.X, P.Y) ? Mask->LakeWaterLevelM() : Doc.Terrain.SeaLevelM;
				WetAt = Terrain.HeightM(P.X, P.Y) < Row.WaterM - 0.5 && (FMath::IsNearlyEqual(SurfaceM, Row.WaterM, 0.01) || Row.Name == TEXT("サイナス城下")) ? S : -1.0;	// サイナスは川（水面の高さは地形に無い）
			}
			TestTrue(FString::Printf(TEXT("%s：向いた先に水がある（%.1fm）"), *Name, WetAt), WetAt > 0.0);

			// 4m の升で、30 度までの地面だけを歩いて着く（仲間も来られる）。
			const double CellM = 4.0;
			const double MaxGrade = FMath::Tan(FMath::DegreesToRadians(30.0));
			const FVector2D Min(FMath::Min(Row.FromM.X, Row.PlaceM.X) - 160.0, FMath::Min(Row.FromM.Y, Row.PlaceM.Y) - 160.0);
			const FVector2D Max(FMath::Max(Row.FromM.X, Row.PlaceM.X) + 160.0, FMath::Max(Row.FromM.Y, Row.PlaceM.Y) + 160.0);
			const int32 CountX = static_cast<int32>((Max.X - Min.X) / CellM), CountY = static_cast<int32>((Max.Y - Min.Y) / CellM);
			TArray<float> Height;
			Height.SetNumUninitialized(CountX * CountY);
			ParallelFor(CountX, [&](int32 X)
			{
				for (int32 Y = 0; Y < CountY; ++Y)
				{
					Height[X * CountY + Y] = static_cast<float>(Terrain.HeightM(Min.X + (X + 0.5) * CellM, Min.Y + (Y + 0.5) * CellM));
				}
			});
			auto CellOf = [&](const FVector2D& P) { return FIntPoint(FMath::Clamp(static_cast<int32>((P.X - Min.X) / CellM), 1, CountX - 2), FMath::Clamp(static_cast<int32>((P.Y - Min.Y) / CellM), 1, CountY - 2)); };
			auto CanStand = [&](const FIntPoint& C)
			{
				const int32 At = C.X * CountY + C.Y;
				const double GradeX = (Height[At + CountY] - Height[At - CountY]) / (2.0 * CellM), GradeY = (Height[At + 1] - Height[At - 1]) / (2.0 * CellM);
				const double WX = Min.X + (C.X + 0.5) * CellM, WY = Min.Y + (C.Y + 0.5) * CellM;
				return GradeX * GradeX + GradeY * GradeY <= MaxGrade * MaxGrade && Height[At] > Doc.Terrain.SeaLevelM - 0.3 && !(Mask->IsLakeAt(WX, WY) && Height[At] <= Mask->LakeWaterLevelM() - 0.3);
			};
			TArray<uint8> Seen;
			Seen.SetNumZeroed(CountX * CountY);
			TArray<FIntPoint> Queue = { CellOf(Row.FromM) };
			Seen[Queue[0].X * CountY + Queue[0].Y] = 1;
			for (int32 Head = 0; Head < Queue.Num(); ++Head)
			{
				const FIntPoint Cell = Queue[Head];
				for (const FIntPoint& Step : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
				{
					const FIntPoint Next(Cell.X + Step.X, Cell.Y + Step.Y);
					if (Next.X > 0 && Next.Y > 0 && Next.X < CountX - 1 && Next.Y < CountY - 1 && !Seen[Next.X * CountY + Next.Y] && CanStand(Next))
					{
						Seen[Next.X * CountY + Next.Y] = 1;
						Queue.Add(Next);
					}
				}
			}
			const FIntPoint Goal = CellOf(Row.PlaceM);
			TestTrue(Name + TEXT("：町から桟橋まで歩ける"), Seen[Goal.X * CountY + Goal.Y] != 0);
		}
	}
	return true;
}

#endif
