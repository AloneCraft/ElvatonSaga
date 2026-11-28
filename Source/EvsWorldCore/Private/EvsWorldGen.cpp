#include "EvsWorldGen.h"
#include "Hash/CityHash.h"

namespace
{
	double SmoothStep01(double T)
	{
		T = FMath::Clamp(T, 0.0, 1.0);
		return T * T * (3.0 - 2.0 * T);
	}

	// 町座標の点を世界座標へ。
	TArray<FVector2D> ToWorld(const FEvsTownDef& Town, const TArray<FVector2D>& LocalPoints)
	{
		TArray<FVector2D> Result;
		for (const FVector2D& Local : LocalPoints)
		{
			Result.Add(EvsWorldDocOps::TownToWorld(Town, Local));
		}
		return Result;
	}

	// 自動で建物を置く候補の列。街路の片側に沿って、決まった間隔で並べる。
	struct FSlotLine
	{
		FVector2D OriginLocal;	// 列の始まり（町座標）
		FVector2D AlongLocal;	// 列の向き（単位ベクトル）
		FVector2D FacingLocal;	// 建物の正面の向き（街路の方向）
		double OffsetM;			// 街路の中心から、建物の正面までの距離
		double LengthM;			// 列の長さ
		double CursorM = 0.0;	// 次に置く位置
	};
}

// ---------------- FEvsGenTerrain ----------------

FEvsGenTerrain::FEvsGenTerrain(const FEvsTerrainSettings& Settings, const TArray<FEvsMountainDef>& Mountains, const TArray<FEvsGenTownPad>& InPads)
	: Base(Settings, Mountains)
	, Pads(InPads)
{
}

FEvsGenTerrain::FEvsGenTerrain(const FEvsTerrainSampler& InBase, const TArray<FEvsGenTownPad>& InPads)
	: Base(InBase)
	, Pads(InPads)
{
}

double FEvsGenTerrain::HeightM(double X, double Y) const
{
	double Height = Base.BaseHeight(X, Y);
	for (const FEvsGenTownPad& Pad : Pads)
	{
		const double Distance = FVector2D::Distance(FVector2D(X, Y), Pad.CenterM);
		const double Flat = Pad.RadiusM + EvsWorldGen::PadFlatExtraM;
		if (Distance >= Flat + EvsWorldGen::PadBlendM)
		{
			continue;
		}
		const double Weight = 1.0 - SmoothStep01((Distance - Flat) / EvsWorldGen::PadBlendM);
		Height = FMath::Lerp(Height, Pad.HeightM, Weight);
	}
	return Height;
}

// ---------------- EvsWorldGen ----------------

bool EvsWorldGen::ParseBuildingType(const FString& Name, EEvsBuildingType& OutType)
{
	static const TPair<const TCHAR*, EEvsBuildingType> Names[] = {
		{ TEXT("House"), EEvsBuildingType::House },
		{ TEXT("Shop"), EEvsBuildingType::Shop },
		{ TEXT("Inn"), EEvsBuildingType::Inn },
		{ TEXT("Temple"), EEvsBuildingType::Temple },
		{ TEXT("Hall"), EEvsBuildingType::Hall },
	};
	for (const TPair<const TCHAR*, EEvsBuildingType>& Pair : Names)
	{
		if (Name.Equals(Pair.Key, ESearchCase::IgnoreCase))
		{
			OutType = Pair.Value;
			return true;
		}
	}
	return false;
}

const TCHAR* EvsWorldGen::BuildingTypeKey(EEvsBuildingType Type)
{
	switch (Type)
	{
	case EEvsBuildingType::Shop: return TEXT("Shop");
	case EEvsBuildingType::Inn: return TEXT("Inn");
	case EEvsBuildingType::Temple: return TEXT("Temple");
	case EEvsBuildingType::Hall: return TEXT("Hall");
	case EEvsBuildingType::House:
	default: return TEXT("House");
	}
}

void EvsWorldGen::AdjustQuota(FEvsTownDef& Town, EEvsBuildingType Type, int32 Delta)
{
	for (TPair<FString, int32>& Pair : Town.BuildingQuota)
	{
		EEvsBuildingType Parsed;
		if (ParseBuildingType(Pair.Key, Parsed) && Parsed == Type)
		{
			Pair.Value = FMath::Max(0, Pair.Value + Delta);
			return;
		}
	}
	if (Delta > 0)
	{
		Town.BuildingQuota.Add(BuildingTypeKey(Type), Delta);
	}
}

namespace
{
	double DistanceToSegment(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double LengthSq = AB.SizeSquared();
		const double T = LengthSq > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LengthSq, 0.0, 1.0) : 0.0;
		return FVector2D::Distance(P, A + AB * T);
	}

	// 建物の底面を囲む円の半径（余白 1.5m を含む）。重なりを控えめに判定するために使う。
	double FootprintRadius(const FVector& SizeM)
	{
		return 0.5 * FMath::Sqrt(SizeM.X * SizeM.X + SizeM.Y * SizeM.Y) + 1.5;
	}
}

bool EvsWorldGen::FindFreeSpot(const FEvsWorldDoc& Doc, const FString& TownId, EEvsBuildingType Type, FVector2D& OutLocalPos)
{
	const FEvsTownDef* Town = Doc.FindTown(TownId);
	if (!Town)
	{
		return false;
	}
	const FEvsGenPlan Plan = BuildPlan(Doc);
	const double Radius = FootprintRadius(EvsWorldDocOps::BuildingSizeM(Type));
	TArray<TPair<FVector2D, double>> Occupied;	// 町座標の中心と半径
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		if (Building.TownId == TownId)
		{
			Occupied.Add({ EvsWorldDocOps::WorldToTown(*Town, Building.WorldPosM), FootprintRadius(Building.SizeM) });
		}
	}
	TArray<TPair<TArray<FVector2D>, double>> Streets;	// 町座標の折れ線と、避ける幅
	for (const FEvsGenStrip& Strip : Plan.Streets)
	{
		if (Strip.OwnerId.StartsWith(TownId + TEXT("/")))
		{
			TArray<FVector2D> Local;
			for (const FVector2D& Point : Strip.PointsM)
			{
				Local.Add(EvsWorldDocOps::WorldToTown(*Town, Point));
			}
			Streets.Add({ Local, Strip.WidthM * 0.5 + BuildingSetbackM });
		}
	}
	const int32 MaxSteps = FMath::Square(FMath::CeilToInt32(Town->RadiusM / 4.0) * 2 + 1);
	for (int32 Step = 0; Step < MaxSteps; ++Step)
	{
		const double R = 4.0 * FMath::Sqrt(static_cast<double>(Step));
		const double Angle = Step * 2.39996322972865332;
		const FVector2D P = EvsWorldDocOps::QuantizePoint(FVector2D(R * FMath::Cos(Angle), R * FMath::Sin(Angle)));
		if (P.Size() + Radius > Town->RadiusM)
		{
			continue;
		}
		bool bFree = true;
		for (const TPair<TArray<FVector2D>, double>& Street : Streets)
		{
			for (int32 I = 1; I < Street.Key.Num() && bFree; ++I)
			{
				bFree = DistanceToSegment(P, Street.Key[I - 1], Street.Key[I]) >= Street.Value + Radius;
			}
		}
		for (int32 I = 0; I < Occupied.Num() && bFree; ++I)
		{
			bFree = FVector2D::Distance(P, Occupied[I].Key) >= Occupied[I].Value + Radius;
		}
		if (bFree)
		{
			OutLocalPos = P;
			return true;
		}
	}
	return false;
}

bool EvsWorldGen::CheckManualBuilding(const FEvsWorldDoc& Doc, const FString& BuildingId, FString& OutError)
{
	const FEvsGenPlan Plan = BuildPlan(Doc);
	const FEvsGenBuilding* Target = Plan.Buildings.FindByPredicate([&BuildingId](const FEvsGenBuilding& B) { return B.Id == BuildingId; });
	const FEvsTownDef* Town = Target ? Doc.FindTown(Target->TownId) : nullptr;
	if (!Target || !Town)
	{
		OutError = FString::Printf(TEXT("建物 %s がありません"), *BuildingId);
		return false;
	}
	const FVector2D P = EvsWorldDocOps::WorldToTown(*Town, Target->WorldPosM);
	const double Radius = FootprintRadius(Target->SizeM);
	if (P.Size() + Radius > Town->RadiusM)
	{
		OutError = FString::Printf(TEXT("町「%s」の範囲（半径 %.0fm）からはみ出します"), *Town->Name, Town->RadiusM);
		return false;
	}
	for (const FEvsGenStrip& Strip : Plan.Streets)
	{
		if (!Strip.OwnerId.StartsWith(Town->Id + TEXT("/")))
		{
			continue;
		}
		for (int32 I = 1; I < Strip.PointsM.Num(); ++I)
		{
			const FVector2D A = EvsWorldDocOps::WorldToTown(*Town, Strip.PointsM[I - 1]);
			const FVector2D B = EvsWorldDocOps::WorldToTown(*Town, Strip.PointsM[I]);
			if (DistanceToSegment(P, A, B) < Strip.WidthM * 0.5 + BuildingSetbackM + Radius)
			{
				OutError = TEXT("街路にかかります（街路の縁から 2m 以上、建物の大きさの分だけ離してください）");
				return false;
			}
		}
	}
	for (const FEvsGenBuilding& Other : Plan.Buildings)
	{
		if (Other.Id == BuildingId || Other.TownId != Town->Id)
		{
			continue;
		}
		const FVector2D Q = EvsWorldDocOps::WorldToTown(*Town, Other.WorldPosM);
		if (FVector2D::Distance(P, Q) < Radius + FootprintRadius(Other.SizeM))
		{
			OutError = FString::Printf(TEXT("%s建物 %s と重なります"), Other.bAuto ? TEXT("自動で並べた") : TEXT(""), *Other.Id);
			return false;
		}
	}
	return true;
}

FEvsGenPlan EvsWorldGen::BuildPlan(const FEvsWorldDoc& Doc)
{
	FEvsGenPlan Plan;
	const FEvsTerrainSampler BaseTerrain = Doc.MakeTerrainSampler(); // 分類があればその高さ、なければ楕円の山地

	// 町は ID の順に扱う（文書の並び順に左右されないように）。
	TArray<const FEvsTownDef*> Towns;
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		Towns.Add(&Town);
	}
	Towns.Sort([](const FEvsTownDef& A, const FEvsTownDef& B) { return A.Id < B.Id; });

	for (const FEvsTownDef* TownPtr : Towns)
	{
		const FEvsTownDef& Town = *TownPtr;
		const double R = Town.RadiusM;

		FEvsGenTownPad Pad;
		Pad.TownId = Town.Id;
		Pad.CenterM = Town.Center;
		Pad.RadiusM = R;
		Pad.HeightM = BaseTerrain.BaseHeight(Town.Center.X, Town.Center.Y);
		Plan.Pads.Add(Pad);

		// 街路：主街路は町の X 方向、横の街路は Y 方向。碁盤型は X 方向の平行な街路を2本足す。
		const double StreetHalf = R * 0.9;
		auto AddStreet = [&Plan, &Town](const TCHAR* Suffix, double Width, const FVector2D& A, const FVector2D& B)
		{
			FEvsGenStrip Strip;
			Strip.OwnerId = Town.Id + Suffix;
			Strip.Kind = TEXT("Street");
			Strip.WidthM = Width;
			Strip.PointsM = ToWorld(Town, { A, B });
			Plan.Streets.Add(Strip);
		};
		AddStreet(TEXT("/MAIN"), MainStreetWidthM, FVector2D(-StreetHalf, 0.0), FVector2D(StreetHalf, 0.0));
		AddStreet(TEXT("/CROSS"), SubStreetWidthM, FVector2D(0.0, -StreetHalf), FVector2D(0.0, StreetHalf));
		const bool bGrid = Town.Layout == EEvsTownLayout::Grid;
		const double ParallelY = R * 0.45;
		if (bGrid)
		{
			const double Half = FMath::Sqrt(FMath::Max(0.0, StreetHalf * StreetHalf - ParallelY * ParallelY));
			AddStreet(TEXT("/PARALLEL-N"), SubStreetWidthM, FVector2D(-Half, ParallelY), FVector2D(Half, ParallelY));
			AddStreet(TEXT("/PARALLEL-S"), SubStreetWidthM, FVector2D(-Half, -ParallelY), FVector2D(Half, -ParallelY));
		}

		// 利用者が置いた建物は、そのまま使う。
		TMap<EEvsBuildingType, int32> ManualCount;
		for (const FEvsBuildingDef& Building : Town.Buildings)
		{
			FEvsGenBuilding Gen;
			Gen.Id = Building.Id;
			Gen.TownId = Town.Id;
			Gen.Type = Building.Type;
			Gen.bAuto = false;
			const bool bWorldFixed = Building.Placement == EEvsPlacement::WorldFixed;
			Gen.WorldPosM = bWorldFixed ? Building.WorldPos : EvsWorldDocOps::TownToWorld(Town, Building.LocalPos);
			Gen.WorldYawDeg = bWorldFixed ? Building.WorldYawDeg : Town.YawDeg + Building.LocalYawDeg;
			const FVector Size = EvsWorldDocOps::BuildingSizeM(Building.Type);
			Gen.SizeM = FVector(Size.Y, Size.X, Size.Z);
			Plan.Buildings.Add(Gen);
			ManualCount.FindOrAdd(Building.Type)++;
		}

		// 自動で置く建物の一覧。大きい種類から置く（大きいものほど置ける所が少ないため）。
		TArray<EEvsBuildingType> ToPlace;
		for (const EEvsBuildingType Type : { EEvsBuildingType::Temple, EEvsBuildingType::Hall, EEvsBuildingType::Inn, EEvsBuildingType::Shop, EEvsBuildingType::House })
		{
			int32 Quota = 0;
			for (const TPair<FString, int32>& Pair : Town.BuildingQuota)
			{
				EEvsBuildingType Parsed;
				if (ParseBuildingType(Pair.Key, Parsed) && Parsed == Type)
				{
					Quota += Pair.Value;
				}
			}
			const int32 Count = FMath::Max(0, Quota - ManualCount.FindRef(Type));
			for (int32 Index = 0; Index < Count; ++Index)
			{
				ToPlace.Add(Type);
			}
		}

		// 候補の列：主街路の両側、横の街路の両側（碁盤型は平行な街路の外側も）。
		const double MainEdge = MainStreetWidthM * 0.5 + BuildingSetbackM;
		const double SubEdge = SubStreetWidthM * 0.5 + BuildingSetbackM;
		const double LargestDepthM = 26.0;	// 神殿の奥行 22m ＋ 両側の余白（1.5m ずつ）＋ 1m
		const double Clear = SubStreetWidthM * 0.5 + BuildingSetbackM + LargestDepthM;	// 交差点の付近は、いちばん大きな建物の奥行の分だけ空ける
		TArray<FSlotLine> Lines;
		Lines.Add({ FVector2D(Clear, 0.0), FVector2D(1, 0), FVector2D(0, -1), MainEdge, StreetHalf - Clear });
		Lines.Add({ FVector2D(Clear, 0.0), FVector2D(1, 0), FVector2D(0, 1), MainEdge, StreetHalf - Clear });
		Lines.Add({ FVector2D(-Clear, 0.0), FVector2D(-1, 0), FVector2D(0, -1), MainEdge, StreetHalf - Clear });
		Lines.Add({ FVector2D(-Clear, 0.0), FVector2D(-1, 0), FVector2D(0, 1), MainEdge, StreetHalf - Clear });
		const double CrossClear = MainStreetWidthM * 0.5 + BuildingSetbackM + LargestDepthM;
		const double CrossLength = (bGrid ? ParallelY - SubStreetWidthM * 0.5 - BuildingSetbackM : StreetHalf) - CrossClear;
		Lines.Add({ FVector2D(0.0, CrossClear), FVector2D(0, 1), FVector2D(-1, 0), SubEdge, CrossLength });
		Lines.Add({ FVector2D(0.0, CrossClear), FVector2D(0, 1), FVector2D(1, 0), SubEdge, CrossLength });
		Lines.Add({ FVector2D(0.0, -CrossClear), FVector2D(0, -1), FVector2D(-1, 0), SubEdge, CrossLength });
		Lines.Add({ FVector2D(0.0, -CrossClear), FVector2D(0, -1), FVector2D(1, 0), SubEdge, CrossLength });

		int32 AutoIndex = 0;
		int32 LineIndex = 0;
		for (const EEvsBuildingType Type : ToPlace)
		{
			const FVector Size = EvsWorldDocOps::BuildingSizeM(Type);	// （幅, 奥行, 高さ）
			const double Width = Size.X;
			const double Depth = Size.Y;
			bool bPlaced = false;
			// 列を順に回して、空きのある列へ置く（片側だけに偏らないように）。
			for (int32 Attempt = 0; Attempt < Lines.Num() && !bPlaced; ++Attempt)
			{
				FSlotLine& Line = Lines[(LineIndex + Attempt) % Lines.Num()];
				if (Line.CursorM + Width > Line.LengthM)
				{
					continue;
				}
				const double AlongM = Line.CursorM + Width * 0.5;
				// 建物の中心：街路から（正面までの距離 ＋ 奥行の半分）だけ、正面と逆向きへ下がる。
				const FVector2D Local = Line.OriginLocal + Line.AlongLocal * AlongM - Line.FacingLocal * (Line.OffsetM + Depth * 0.5);
				// 建物の角が町の半径に収まるか。
				const double Corner = Local.Size() + FMath::Sqrt(Width * Width + Depth * Depth) * 0.5;
				if (Corner > R)
				{
					Line.CursorM = Line.LengthM;	// この列は使い切った
					continue;
				}
				FEvsGenBuilding Gen;
				Gen.Id = FString::Printf(TEXT("%s/AUTO-%03d"), *Town.Id, AutoIndex++);
				Gen.TownId = Town.Id;
				Gen.Type = Type;
				Gen.bAuto = true;
				Gen.WorldPosM = EvsWorldDocOps::TownToWorld(Town, Local);
				Gen.WorldYawDeg = Town.YawDeg + FMath::RadiansToDegrees(FMath::Atan2(Line.FacingLocal.Y, Line.FacingLocal.X));
				Gen.SizeM = FVector(Depth, Width, Size.Z);
				Plan.Buildings.Add(Gen);
				Line.CursorM += Width + BuildingGapM;
				bPlaced = true;
				LineIndex = (LineIndex + Attempt + 1) % Lines.Num();
			}
			if (!bPlaced)
			{
				Plan.Unplaced.FindOrAdd(Town.Id)++;
			}
		}
	}

	// 街道：町の縁から縁まで、経由点を通る折れ線。接続は ID の順。
	TArray<const FEvsConnectionDef*> Connections;
	for (const FEvsConnectionDef& Connection : Doc.Roads.Connections)
	{
		Connections.Add(&Connection);
	}
	Connections.Sort([](const FEvsConnectionDef& A, const FEvsConnectionDef& B) { return A.Id < B.Id; });
	for (const FEvsConnectionDef* Connection : Connections)
	{
		const FEvsTownDef* From = Doc.FindTown(Connection->FromTown);
		const FEvsTownDef* To = Doc.FindTown(Connection->ToTown);
		if (!From || !To)
		{
			continue;
		}
		TArray<FVector2D> Middle = Connection->Waypoints;
		const FVector2D FirstTarget = Middle.Num() > 0 ? Middle[0] : To->Center;
		const FVector2D LastSource = Middle.Num() > 0 ? Middle.Last() : From->Center;
		const FVector2D Start = From->Center + (FirstTarget - From->Center).GetSafeNormal() * From->RadiusM;
		const FVector2D End = To->Center + (LastSource - To->Center).GetSafeNormal() * To->RadiusM;
		FEvsGenStrip Strip;
		Strip.OwnerId = Connection->Id;
		Strip.Kind = TEXT("Highway");
		Strip.WidthM = Connection->WidthM;
		Strip.PointsM.Add(Start);
		Strip.PointsM.Append(Middle);
		Strip.PointsM.Add(End);
		Plan.Highways.Add(Strip);
	}
	return Plan;
}

FString EvsWorldGen::PlanHash(const FEvsGenPlan& Plan)
{
	FString Text;
	auto Mm = [](double ValueM) { return FMath::RoundToInt64(ValueM * 1000.0); };
	for (const FEvsGenTownPad& Pad : Plan.Pads)
	{
		Text += FString::Printf(TEXT("P|%s|%lld|%lld|%lld|%lld\n"), *Pad.TownId, Mm(Pad.CenterM.X), Mm(Pad.CenterM.Y), Mm(Pad.RadiusM), Mm(Pad.HeightM));
	}
	auto AddStrips = [&Text, &Mm](const TArray<FEvsGenStrip>& Strips)
	{
		for (const FEvsGenStrip& Strip : Strips)
		{
			Text += FString::Printf(TEXT("S|%s|%s|%lld"), *Strip.OwnerId, *Strip.Kind, Mm(Strip.WidthM));
			for (const FVector2D& Point : Strip.PointsM)
			{
				Text += FString::Printf(TEXT("|%lld,%lld"), Mm(Point.X), Mm(Point.Y));
			}
			Text += TEXT("\n");
		}
	};
	AddStrips(Plan.Streets);
	AddStrips(Plan.Highways);
	for (const FEvsGenBuilding& Building : Plan.Buildings)
	{
		Text += FString::Printf(TEXT("B|%s|%d|%lld|%lld|%lld\n"), *Building.Id, static_cast<int32>(Building.Type),
			Mm(Building.WorldPosM.X), Mm(Building.WorldPosM.Y), Mm(Building.WorldYawDeg));
	}
	const FTCHARToUTF8 Utf8(*Text);
	return FString::Printf(TEXT("%016llx"), CityHash64(Utf8.Get(), Utf8.Length()));
}
