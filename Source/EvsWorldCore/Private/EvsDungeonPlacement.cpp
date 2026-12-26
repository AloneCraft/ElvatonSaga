#include "EvsDungeonPlacement.h"
#include "EvsDungeonGimmick.h"

#include "Dom/JsonObject.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	double EvsDungeonPointSegDist(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double Len2 = AB.SizeSquared();
		const double T = Len2 > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / Len2, 0.0, 1.0) : 0.0;
		return FVector2D::Distance(P, A + AB * T);
	}

	// 部屋の中心のマス。出口（'X'）なら、隣の部屋の床のマス（北・東・南・西の順）。
	FIntPoint EvsDungeonRoomCell(const FEvsDungeonLayout& Layout, const FIntPoint& Center)
	{
		if (EvsDungeon::CellAt(Layout, Center.X, Center.Y) != EvsDungeon::Exit)
		{
			return Center;
		}
		const FIntPoint Steps[] = { FIntPoint(0, -1), FIntPoint(1, 0), FIntPoint(0, 1), FIntPoint(-1, 0) };
		for (const FIntPoint& Step : Steps)
		{
			const FIntPoint Next = Center + Step;
			if (EvsDungeon::CellAt(Layout, Next.X, Next.Y) == EvsDungeon::Room)
			{
				return Next;
			}
		}
		return Center;
	}
}

const FEvsDungeonPlanEntry* FEvsDungeonPlacementRules::Find(const FString& Key) const
{
	return Dungeons.FindByPredicate([&Key](const FEvsDungeonPlanEntry& E) { return E.Key == Key; });
}

FString EvsDungeonPlacement::DefaultRulesPath()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("GameData") / TEXT("world_dungeon_plan.json"));
}

bool EvsDungeonPlacement::ReadRules(const FString& Path, FEvsDungeonPlacementRules& OutRules, FString& OutError)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		OutError = FString::Printf(TEXT("ダンジョンの置き方の表が読めません：%s"), *Path);
		return false;
	}
	return ParseRules(Text, OutRules, OutError);
}

bool EvsDungeonPlacement::ParseFloors(const FString& Text, int32& OutFloors)
{
	int64 Value = 0;
	for (const TCHAR C : Text)
	{
		if (C < TEXT('0') || C > TEXT('9'))
		{
			return false;
		}
		Value = Value * 10 + (C - TEXT('0'));
		if (Value > MAX_int32)
		{
			return false;
		}
	}
	if (Value < 1)
	{
		return false;	// 空の文字も、ここで断る
	}
	OutFloors = static_cast<int32>(Value);
	return true;
}

bool EvsDungeonPlacement::ParseRules(const FString& JsonText, FEvsDungeonPlacementRules& OutRules, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonText), Root) || !Root.IsValid())
	{
		OutError = TEXT("ダンジョンの置き方の表が JSON として読めません");
		return false;
	}
	FEvsDungeonPlacementRules Rules;
	double N = 0.0;
	if (Root->TryGetNumberField(TEXT("searchRadiusM"), N)) { Rules.SearchRadiusM = N; }
	if (Root->TryGetNumberField(TEXT("searchStepM"), N)) { Rules.SearchStepM = N; }
	if (Root->TryGetNumberField(TEXT("townClearanceM"), N)) { Rules.TownClearanceM = N; }
	if (Root->TryGetNumberField(TEXT("roadClearanceM"), N)) { Rules.RoadClearanceM = N; }
	if (Root->TryGetNumberField(TEXT("gapM"), N)) { Rules.GapM = N; }
	if (Root->TryGetNumberField(TEXT("maxReliefM"), N)) { Rules.MaxReliefM = N; }
	if (Root->TryGetNumberField(TEXT("seaMarginM"), N)) { Rules.SeaMarginM = N; }
	if (Root->TryGetNumberField(TEXT("maxGroups"), N)) { Rules.MaxGroups = static_cast<int32>(N); }
	if (Root->TryGetNumberField(TEXT("groupMaxCount"), N)) { Rules.GroupMaxCount = static_cast<int32>(N); }
	if (Root->TryGetNumberField(TEXT("groupSpreadM"), N)) { Rules.GroupSpreadM = N; }
	if (Rules.SearchStepM <= 0.0 || Rules.SearchRadiusM < 0.0 || Rules.MaxGroups < 0 || Rules.GroupMaxCount < 1 || Rules.GroupSpreadM < 0.0)
	{
		OutError = TEXT("ダンジョンの置き方の表の数（searchStepM・searchRadiusM・maxGroups・groupMaxCount・groupSpreadM）が正しくありません");
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (Root->TryGetArrayField(TEXT("caveTypes"), Values))
	{
		for (const TSharedPtr<FJsonValue>& V : *Values)
		{
			Rules.CaveTypes.Add(V->AsString());
		}
	}
	if (!Root->TryGetArrayField(TEXT("dungeons"), Values) || Values->Num() == 0)
	{
		OutError = TEXT("ダンジョンの置き方の表に dungeons がありません");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& V : *Values)
	{
		const TSharedPtr<FJsonObject> Obj = V->AsObject();
		if (!Obj.IsValid())
		{
			OutError = TEXT("dungeons の要素が JSON の表ではありません");
			return false;
		}
		FEvsDungeonPlanEntry Entry;
		Entry.Key = Obj->GetStringField(TEXT("key"));
		Entry.Name = Obj->GetStringField(TEXT("name"));
		Obj->TryGetStringField(TEXT("kind"), Entry.Kind);
		Obj->TryGetStringField(TEXT("where"), Entry.Where);
		if (Obj->TryGetNumberField(TEXT("tier"), N)) { Entry.Tier = static_cast<int32>(N); }
		if (Obj->TryGetNumberField(TEXT("modules"), N)) { Entry.Modules = static_cast<int32>(N); }
		if (const TSharedPtr<FJsonValue> FloorsValue = Obj->TryGetField(TEXT("floors")); FloorsValue.IsValid())
		{
			// 書き間違いを 1 階だけとして通さない（1 階の並びは後から階を足せず、作り直しになる）。
			N = 0.0;
			if (FloorsValue->Type != EJson::Number || !FloorsValue->TryGetNumber(N) || N < 1.0 || N > MAX_int32 || N != FMath::FloorToDouble(N))
			{
				OutError = FString::Printf(TEXT("ダンジョン %s の floors は 1 以上の整数にしてください"), *Entry.Key);
				return false;
			}
			Entry.Floors = static_cast<int32>(N);
		}
		if (Obj->TryGetNumberField(TEXT("extraChests"), N)) { Entry.ExtraChests = static_cast<int32>(N); }
		Obj->TryGetStringField(TEXT("gimmick"), Entry.Gimmick);
		Obj->TryGetStringField(TEXT("gate"), Entry.Gate);
		if (Obj->HasField(TEXT("extraGates")))
		{
			const TArray<TSharedPtr<FJsonValue>>* GateValues = nullptr;
			bool bGatesOk = Obj->TryGetArrayField(TEXT("extraGates"), GateValues);
			for (int32 Index = 0; bGatesOk && Index < GateValues->Num(); ++Index)
			{
				const TSharedPtr<FJsonObject>* GateObj = nullptr;
				FEvsDungeonGateSpot Spot;
				bGatesOk = (*GateValues)[Index].IsValid() && (*GateValues)[Index]->TryGetObject(GateObj)
					&& (*GateObj)->TryGetStringField(TEXT("item"), Spot.Item) && !Spot.Item.IsEmpty()
					&& (*GateObj)->HasTypedField<EJson::Number>(TEXT("col")) && (*GateObj)->HasTypedField<EJson::Number>(TEXT("row"));
				if (bGatesOk)
				{
					Spot.Cell = FIntPoint(static_cast<int32>((*GateObj)->GetNumberField(TEXT("col"))), static_cast<int32>((*GateObj)->GetNumberField(TEXT("row"))));
					Entry.ExtraGates.Add(MoveTemp(Spot));
				}
			}
			if (!bGatesOk)
			{
				OutError = FString::Printf(TEXT("ダンジョン %s の extraGates の要素は {\"item\": 持ち物, \"col\": 列, \"row\": 行} にしてください"), *Entry.Key);
				return false;
			}
		}
		Obj->TryGetBoolField(TEXT("spring"), Entry.bSpring);
		for (const TPair<const TCHAR*, TArray<FIntPoint>*> Cells : { TPair<const TCHAR*, TArray<FIntPoint>*>(TEXT("lava"), &Entry.Lava), TPair<const TCHAR*, TArray<FIntPoint>*>(TEXT("underLake"), &Entry.UnderLake) })
		{
			const TArray<TSharedPtr<FJsonValue>>* CellValues = nullptr;
			if (Obj->TryGetArrayField(Cells.Key, CellValues))
			{
				for (const TSharedPtr<FJsonValue>& CV : *CellValues)
				{
					const TSharedPtr<FJsonObject> CObj = CV->AsObject();
					if (!CObj.IsValid() || !CObj->HasTypedField<EJson::Number>(TEXT("col")) || !CObj->HasTypedField<EJson::Number>(TEXT("row")))
					{
						OutError = FString::Printf(TEXT("ダンジョン %s の %s の要素は {\"col\": 列, \"row\": 行} にしてください"), *Entry.Key, Cells.Key);
						return false;
					}
					Cells.Value->Add(FIntPoint(static_cast<int32>(CObj->GetNumberField(TEXT("col"))), static_cast<int32>(CObj->GetNumberField(TEXT("row")))));
				}
			}
		}
		Obj->TryGetBoolField(TEXT("peaceful"), Entry.bPeaceful);
		const TSharedPtr<FJsonObject>* At = nullptr;
		if (Obj->TryGetObjectField(TEXT("at"), At))
		{
			Entry.AtM = FVector2D((*At)->GetNumberField(TEXT("x")), (*At)->GetNumberField(TEXT("y")));
		}
		const TSharedPtr<FJsonObject>* ExitTo = nullptr;
		if (Obj->TryGetObjectField(TEXT("exitTo"), ExitTo))
		{
			Entry.bHasExitTo = true;
			Entry.ExitToM = FVector2D((*ExitTo)->GetNumberField(TEXT("x")), (*ExitTo)->GetNumberField(TEXT("y")));
		}
		Obj->TryGetBoolField(TEXT("enterFromExit"), Entry.bEnterFromExit);
		if (Entry.bEnterFromExit && !Entry.bHasExitTo)
		{
			OutError = FString::Printf(TEXT("ダンジョン %s の enterFromExit には、出口の先（exitTo）が要ります"), *Entry.Key);
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* ChestValues = nullptr;
		if (Obj->TryGetArrayField(TEXT("equipment"), ChestValues))
		{
			for (const TSharedPtr<FJsonValue>& CV : *ChestValues)
			{
				TArray<FEvsWorldChestItem> Lines;
				for (const TSharedPtr<FJsonValue>& LV : CV->AsArray())
				{
					const TSharedPtr<FJsonObject> LObj = LV->AsObject();
					if (!LObj.IsValid()) { continue; }
					FEvsWorldChestItem Line;
					Line.Item = LObj->GetStringField(TEXT("item"));
					if (LObj->TryGetNumberField(TEXT("count"), N)) { Line.Count = static_cast<int32>(N); }
					Lines.Add(MoveTemp(Line));
				}
				if (Lines.Num() == 0 || Lines.ContainsByPredicate([](const FEvsWorldChestItem& L) { return L.Item.IsEmpty() || L.Count < 1 || L.Count > 99; }))
				{
					OutError = FString::Printf(TEXT("ダンジョン %s の決まった宝箱の中身が正しくありません（品が空、または個数が 1〜99 の外）"), *Entry.Key);
					return false;
				}
				Entry.Equipment.Add(MoveTemp(Lines));
			}
		}
		if (Entry.Key.IsEmpty() || Entry.Name.IsEmpty() || (Entry.Kind != TEXT("cave") && Entry.Kind != TEXT("tower"))
			|| Entry.Tier < 1 || Entry.Modules < 3 || Entry.ExtraChests < 0)
		{
			OutError = FString::Printf(TEXT("ダンジョン「%s」の案が正しくありません（key・name が要る、kind は cave か tower、tier は 1 以上、modules は 3 以上、extraChests は 0 以上）"), *Entry.Key);
			return false;
		}
		if (Rules.Find(Entry.Key) != nullptr)
		{
			OutError = FString::Printf(TEXT("ダンジョン %s が 2 度書かれています"), *Entry.Key);
			return false;
		}
		Rules.Dungeons.Add(MoveTemp(Entry));
	}
	OutRules = MoveTemp(Rules);
	return true;
}

bool EvsDungeonPlacement::FindSite(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, TFunctionRef<double(double, double)> HeightM, const FEvsDungeonPlacementRules& Rules,
	const FVector2D& AtM, const TArray<FBox2D>& Taken, FEvsDungeonLayout& InOutLayout, FString& OutWhy)
{
	if (EvsDungeon::FindCells(InOutLayout, EvsDungeon::Entrance).Num() != 1)
	{
		OutWhy = TEXT("並びに入口がちょうど 1 つありません");
		return false;
	}
	// 探す点：AtM のまわりの格子の点を、近い順（同じなら X、Y の小さい順）に。
	TArray<FVector2D> Candidates;
	const int32 Steps = FMath::FloorToInt32(Rules.SearchRadiusM / Rules.SearchStepM);
	for (int32 I = -Steps; I <= Steps; ++I)
	{
		for (int32 J = -Steps; J <= Steps; ++J)
		{
			const FVector2D Offset(I * Rules.SearchStepM, J * Rules.SearchStepM);
			if (Offset.Size() <= Rules.SearchRadiusM + KINDA_SMALL_NUMBER)
			{
				Candidates.Add(AtM + Offset);
			}
		}
	}
	Candidates.Sort([&AtM](const FVector2D& A, const FVector2D& B)
	{
		const double DA = FVector2D::DistSquared(A, AtM);
		const double DB = FVector2D::DistSquared(B, AtM);
		if (DA != DB) { return DA < DB; }
		return A.X != B.X ? A.X < B.X : A.Y < B.Y;
	});
	const double Half = Doc.World.SizeM * 0.5;
	const double SeaLevel = Doc.Terrain.SeaLevelM;
	const TArray<FIntPoint> AllCells = [&InOutLayout]()
	{
		TArray<FIntPoint> Cells;
		for (int32 Y = 0; Y < InOutLayout.Height; ++Y)
		{
			for (int32 X = 0; X < InOutLayout.Width; ++X)
			{
				Cells.Add(FIntPoint(X, Y));
			}
		}
		return Cells;
	}();
	int32 Rejected[6] = { 0, 0, 0, 0, 0, 0 };	// 世界の外・町・ほかのダンジョン・街道・海・急な地面
	for (const FVector2D& Candidate : Candidates)
	{
		FEvsDungeonLayout Trial = InOutLayout;
		EvsDungeon::PlaceEntranceAt(Trial, Candidate);
		const FVector2D Center = EvsDungeon::BoundsCenterM(Trial);
		const FVector2D HalfSize = EvsDungeon::BoundsHalfSizeM(Trial);
		const FBox2D Box(Center - HalfSize, Center + HalfSize);
		if (Box.Min.X < -Half || Box.Min.Y < -Half || Box.Max.X > Half || Box.Max.Y > Half)
		{
			++Rejected[0];
			continue;
		}
		// 町：円と長方形のいちばん近い点の距離。
		bool bBlocked = false;
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			const FVector2D Near(FMath::Clamp(Town.Center.X, Box.Min.X, Box.Max.X), FMath::Clamp(Town.Center.Y, Box.Min.Y, Box.Max.Y));
			if (FVector2D::Distance(Near, Town.Center) < Town.RadiusM + Rules.TownClearanceM)
			{
				bBlocked = true;
				break;
			}
		}
		if (bBlocked) { ++Rejected[1]; continue; }
		for (const FBox2D& Other : Taken)
		{
			if (Box.ExpandBy(Rules.GapM).Intersect(Other))
			{
				bBlocked = true;
				break;
			}
		}
		if (bBlocked) { ++Rejected[2]; continue; }
		// 街道：長方形を囲む円で見る（少し控えめに離れる）。
		const double Radius = HalfSize.Size();
		for (const FEvsGenStrip& Strip : Plan.Highways)
		{
			const double Limit = Radius + Strip.WidthM * 0.5 + Rules.RoadClearanceM;
			for (int32 K = 0; K + 1 < Strip.PointsM.Num() && !bBlocked; ++K)
			{
				bBlocked = EvsDungeonPointSegDist(Center, Strip.PointsM[K], Strip.PointsM[K + 1]) < Limit;
			}
			if (bBlocked) { break; }
		}
		if (bBlocked) { ++Rejected[3]; continue; }
		double Low = TNumericLimits<double>::Max();
		double High = TNumericLimits<double>::Lowest();
		for (const FIntPoint& Cell : AllCells)
		{
			const FVector2D P = EvsDungeon::CellCenterM(Trial, Cell);
			const double H = HeightM(P.X, P.Y);
			Low = FMath::Min(Low, H);
			High = FMath::Max(High, H);
			if (Low < SeaLevel + Rules.SeaMarginM)
			{
				bBlocked = true;
				++Rejected[4];
				break;
			}
			if (High - Low > Rules.MaxReliefM)
			{
				bBlocked = true;
				++Rejected[5];
				break;
			}
		}
		if (bBlocked) { continue; }
		InOutLayout = MoveTemp(Trial);
		return true;
	}
	OutWhy = FString::Printf(TEXT("半径 %.0fm の内に置ける所がありません（世界の外 %d・町に近い %d・ほかのダンジョンに近い %d・街道に近い %d・海 %d・急な地面 %d）"),
		Rules.SearchRadiusM, Rejected[0], Rejected[1], Rejected[2], Rejected[3], Rejected[4], Rejected[5]);
	return false;
}

void EvsDungeonPlacement::Fill(FEvsWorldDungeon& Dungeon, const FEvsDungeonPlanEntry& Entry, const FEvsDungeonPlacementRules& Rules,
	const FEvsEnemyPlacementRules& EnemyRules, const FEvsChestPlacementRules& ChestRules, TArray<FEvsEnemyPlacementSkip>& OutSkipped)
{
	const FEvsDungeonLayout& Layout = Dungeon.Layout;
	const TArray<EvsDungeon::FSpot> Spots = EvsDungeon::Spots(Layout);
	Dungeon.Chests.Reset();
	Dungeon.EnemyGroups.Reset();

	// 宝箱の部屋：行き止まりを先に、それぞれ入口から遠い順（同じなら部屋の番号の順）。
	TArray<EvsDungeon::FSpot> ChestRooms = Spots;
	ChestRooms.Sort([](const EvsDungeon::FSpot& A, const EvsDungeon::FSpot& B)
	{
		if (A.bDeadEnd != B.bDeadEnd) { return A.bDeadEnd; }
		if (A.Distance != B.Distance) { return A.Distance > B.Distance; }
		return A.Number < B.Number;
	});
	TArray<TArray<FEvsWorldChestItem>> Contents = Entry.Equipment;
	const FEvsChestTier* ChestTier = ChestRules.FindTier(Entry.Tier);
	for (int32 Index = 0; Index < Entry.ExtraChests; ++Index)
	{
		if (ChestTier == nullptr || ChestTier->Items.Num() == 0)
		{
			OutSkipped.Add({ Entry.Key, FString::Printf(TEXT("宝箱の表に段 %d の候補が無いので、消耗品の宝箱を置かなかった"), Entry.Tier) });
			break;
		}
		const uint32 Hash = FCrc::StrCrc32(*FString::Printf(TEXT("dungeon:%s:%d"), *Entry.Key, Index));
		const FEvsChestCandidate& Pick = ChestTier->Items[Hash % static_cast<uint32>(ChestTier->Items.Num())];
		FEvsWorldChestItem Line;
		Line.Item = Pick.Item;
		Line.Count = Pick.MinCount + static_cast<int32>((Hash / 7u) % static_cast<uint32>(Pick.MaxCount - Pick.MinCount + 1));
		Contents.Add({ Line });
	}
	for (int32 Index = 0; Index < Contents.Num(); ++Index)
	{
		if (!ChestRooms.IsValidIndex(Index))
		{
			OutSkipped.Add({ Entry.Key, FString::Printf(TEXT("部屋が %d しか無いので、宝箱 %d のうち %d を置かなかった"), ChestRooms.Num(), Contents.Num(), Contents.Num() - Index) });
			break;
		}
		FEvsWorldChest Chest;
		Chest.Items = Contents[Index];
		Chest.Center = EvsDungeon::CellCenterM(Layout, EvsDungeonRoomCell(Layout, ChestRooms[Index].Center));
		Dungeon.Chests.Add(MoveTemp(Chest));
	}

	// 敵の群れ：入口にいちばん近い部屋（番号 1）を除き、番号の順に。
	const FEvsEnemyTier* EnemyTier = EnemyRules.FindTier(Entry.Tier);
	TArray<FString> Pool = EnemyTier ? EnemyTier->Types : TArray<FString>();
	if (Entry.Kind == TEXT("cave"))
	{
		Pool.Append(Rules.CaveTypes);
	}
	if (Pool.Num() == 0)
	{
		OutSkipped.Add({ Entry.Key, FString::Printf(TEXT("敵の表に段 %d の敵が無いので、群れを置かなかった"), Entry.Tier) });
		return;
	}
	const int32 MinCount = EnemyTier ? FMath::Min(EnemyTier->MinCount, Rules.GroupMaxCount) : 1;
	const int32 MaxCount = EnemyTier ? FMath::Min(EnemyTier->MaxCount, Rules.GroupMaxCount) : Rules.GroupMaxCount;
	for (const EvsDungeon::FSpot& Spot : Spots)
	{
		if (Entry.bPeaceful || Spot.Number == 1 || Dungeon.EnemyGroups.Num() >= Rules.MaxGroups)
		{
			continue;
		}
		const uint32 Hash = FCrc::StrCrc32(*FString::Printf(TEXT("dungeon:%s:enemy:%d"), *Entry.Key, Spot.Number));
		FEvsWorldEnemyGroup Group;
		Group.UnitType = Pool[Hash % static_cast<uint32>(Pool.Num())];
		Group.Count = MinCount + static_cast<int32>((Hash / 7u) % static_cast<uint32>(FMath::Max(1, MaxCount - MinCount + 1)));
		Group.Center = EvsDungeon::CellCenterM(Layout, EvsDungeonRoomCell(Layout, Spot.Center));
		Group.SpreadM = Rules.GroupSpreadM;
		Dungeon.EnemyGroups.Add(MoveTemp(Group));
	}
}

bool EvsDungeonPlacement::PlaceGate(FEvsWorldDungeon& Dungeon, const FEvsDungeonPlanEntry& Entry, TArray<FEvsEnemyPlacementSkip>& OutSkipped)
{
	if (Entry.Gate.IsEmpty() || Dungeon.Gimmicks.ContainsByPredicate([](const FEvsWorldGimmick& G) { return G.Id == TEXT("gate1"); }))
	{
		return false;
	}
	FEvsWorldGimmick Gate;
	FString Why;
	if (!EvsDungeonGimmick::PlaceGate(Dungeon.Layout, Dungeon.Gimmicks, Entry.Gate, Entry.Key, Gate, Why))
	{
		OutSkipped.Add({ Entry.Key, TEXT("関門を置かなかった：") + Why });
		return false;
	}
	Dungeon.Gimmicks.Add(Gate);
	return true;
}

int32 EvsDungeonPlacement::PlaceExtraGates(FEvsWorldDungeon& Dungeon, const FEvsDungeonPlanEntry& Entry, TArray<FEvsEnemyPlacementSkip>& OutSkipped)
{
	int32 Added = 0;
	const FEvsDungeonLayout Walkable = WithLakeWalls(Dungeon.Layout, Entry.UnderLake);
	const TArray<FIntPoint> Entrances = EvsDungeon::FindCells(Walkable, EvsDungeon::Entrance);
	for (int32 Index = 0; Index < Entry.ExtraGates.Num(); ++Index)
	{
		const FEvsDungeonGateSpot& Spot = Entry.ExtraGates[Index];
		// 開けた印は Id で保存されるので、Id は置けたかどうかによらず表の順で決める（後ろの関門の Id がずれない）。
		const FString Id = FString::Printf(TEXT("gate%d"), Index + 2);
		if (Dungeon.Gimmicks.ContainsByPredicate([&Id](const FEvsWorldGimmick& G) { return G.Id == Id; }))
		{
			continue;
		}
		const auto Skip = [&](const FString& Why)
		{
			OutSkipped.Add({ Entry.Key, FString::Printf(TEXT("関門 %s（列 %d・行 %d）を置かなかった：%s"), *Id, Spot.Cell.X, Spot.Cell.Y, *Why) });
		};
		if (EvsDungeon::CellAt(Dungeon.Layout, Spot.Cell.X, Spot.Cell.Y) != EvsDungeon::Corridor)
		{
			Skip(TEXT("1 階の通路のマスではありません"));
			continue;
		}
		const auto AtCell = [&Dungeon, &Spot](const FVector2D& PosM) { return EvsDungeon::CellAtM(Dungeon.Layout, PosM) == Spot.Cell; };
		if (EvsDungeonGimmick::FindAt(Dungeon.Gimmicks, Spot.Cell.X, Spot.Cell.Y) || Entry.Lava.Contains(Spot.Cell) || Entry.UnderLake.Contains(Spot.Cell)
			|| Dungeon.Chests.ContainsByPredicate([&AtCell](const FEvsWorldChest& C) { return AtCell(C.Center); })
			|| Dungeon.EnemyGroups.ContainsByPredicate([&AtCell](const FEvsWorldEnemyGroup& G) { return AtCell(G.Center); }))
		{
			Skip(TEXT("ほかの仕掛け・宝箱・敵の群れ・溶岩・地底湖と同じマスです"));
			continue;
		}
		// 守る物のある扉か：塞ぐと、部屋の床か出口が 1 つでも入口から切り離される。
		bool bGuards = false;
		if (Entrances.Num() == 1)
		{
			const FIntVector From(Entrances[0].X, Entrances[0].Y, 0);
			FEvsDungeonLayout Closed = Walkable;
			Closed.Rows[Spot.Cell.Y][Spot.Cell.X] = EvsDungeon::Wall;
			const TSet<FIntVector> Left = EvsDungeon::ReachableAll(Closed, From);
			for (const FIntVector& Node : EvsDungeon::ReachableAll(Walkable, From))
			{
				const TCHAR Cell = EvsDungeon::CellAt(Walkable, Node.X, Node.Y, Node.Z);
				bGuards |= (Cell == EvsDungeon::Room || Cell == EvsDungeon::Exit) && !Left.Contains(Node);
			}
		}
		if (!bGuards)
		{
			Skip(TEXT("塞いでも、奥の部屋へ別の道で行けるか、奥に部屋がありません"));
			continue;
		}
		FEvsWorldGimmick Gate;
		Gate.Id = Id;
		Gate.Kind = EvsDungeonGimmick::Lock;
		Gate.Col = Spot.Cell.X;
		Gate.Row = Spot.Cell.Y;
		Gate.Item = Spot.Item;
		TArray<FEvsWorldGimmick> Trial = Dungeon.Gimmicks;
		Trial.Add(Gate);
		TSet<FString> Keys;
		for (const FEvsWorldGimmick& G : Trial)
		{
			if (!G.Item.IsEmpty()) { Keys.Add(G.Item); }
		}
		if (!EvsDungeonGimmick::Solvable(Dungeon.Layout, Trial, Keys))
		{
			Skip(TEXT("入口から出口まで解けなくなります"));
			continue;
		}
		Dungeon.Gimmicks = MoveTemp(Trial);
		++Added;
	}
	return Added;
}

void EvsDungeonPlacement::PlaceGimmick(FEvsWorldDungeon& Dungeon, const FEvsDungeonPlanEntry& Entry, TArray<FEvsEnemyPlacementSkip>& OutSkipped)
{
	Dungeon.Gimmicks.Reset();
	if (Entry.Gimmick.IsEmpty())
	{
		PlaceGate(Dungeon, Entry, OutSkipped);
		PlaceExtraGates(Dungeon, Entry, OutSkipped);
		return;
	}
	TSet<FIntPoint> Avoid;
	for (const FEvsWorldChest& C : Dungeon.Chests) { Avoid.Add(EvsDungeon::CellAtM(Dungeon.Layout, C.Center)); }
	for (const FEvsWorldEnemyGroup& G : Dungeon.EnemyGroups) { Avoid.Add(EvsDungeon::CellAtM(Dungeon.Layout, G.Center)); }
	FIntPoint KeyCell(0, 0);
	FString Why;
	if (!EvsDungeonGimmick::AutoPlace(Dungeon.Layout, Entry.Gimmick, Entry.Key, Avoid, Dungeon.Gimmicks, KeyCell, Why))
	{
		OutSkipped.Add({ Entry.Key, TEXT("仕掛けを置かなかった：") + Why });
		return;
	}
	if (Entry.Gimmick == TEXT("lock"))
	{
		FEvsWorldChest KeyChest;
		FEvsWorldChestItem Line;
		Line.Item = TEXT("tool_kagi");
		Line.Count = 1;
		KeyChest.Items.Add(Line);
		KeyChest.Center = EvsDungeon::CellCenterM(Dungeon.Layout, KeyCell);
		Dungeon.Chests.Add(MoveTemp(KeyChest));
	}
	PlaceGate(Dungeon, Entry, OutSkipped);
	PlaceExtraGates(Dungeon, Entry, OutSkipped);
}

bool EvsDungeonPlacement::SpringSpot(const FEvsWorldDungeon& Dungeon, FVector2D& OutM)
{
	const FEvsDungeonLayout& Layout = Dungeon.Layout;
	const EvsDungeon::FSpot* Best = nullptr;
	FVector2D BestM = FVector2D::ZeroVector;
	for (const EvsDungeon::FSpot& Spot : EvsDungeon::Spots(Layout))
	{
		const FVector2D CenterM = EvsDungeon::CellCenterM(Layout, EvsDungeonRoomCell(Layout, Spot.Center));
		const auto Near = [&CenterM](const FVector2D& Other) { return FVector2D::Distance(CenterM, Other) < 0.5; };
		if (Dungeon.Chests.ContainsByPredicate([&Near](const FEvsWorldChest& C) { return Near(C.Center); })
			|| Dungeon.EnemyGroups.ContainsByPredicate([&Near](const FEvsWorldEnemyGroup& G) { return Near(G.Center); }))
		{
			continue;
		}
		if (Best == nullptr || Spot.Distance > Best->Distance || (Spot.Distance == Best->Distance && Spot.Number < Best->Number))
		{
			Best = &Spot;
			BestM = CenterM;
		}
	}
	OutM = BestM;
	return Best != nullptr;
}

bool EvsDungeonPlacement::BackEntranceCell(const FEvsWorldDungeon& Dungeon, const TArray<FIntPoint>& LavaCells, const TArray<FIntPoint>& LakeCells, FIntVector& OutCell)
{
	const FEvsDungeonLayout& Layout = Dungeon.Layout;
	FIntVector Exit;
	if (!EvsDungeon::FindExit(Layout, Exit))
	{
		return false;
	}
	bool bFound = false;
	int32 BestScore = 0;
	for (const FIntPoint& Step : { FIntPoint(0, -1), FIntPoint(1, 0), FIntPoint(0, 1), FIntPoint(-1, 0) })
	{
		const FIntPoint Cell(Exit.X + Step.X, Exit.Y + Step.Y);
		const TCHAR C = EvsDungeon::CellAt(Layout, Cell.X, Cell.Y, Exit.Z);
		if (C != EvsDungeon::Room && C != EvsDungeon::Corridor)
		{
			continue;
		}
		int32 Score = C == EvsDungeon::Room ? 0 : 1;
		if (Exit.Z == 0)	// 仕掛け・中身・説明書の地形は 1 階だけにある
		{
			if (EvsDungeonGimmick::FindAt(Dungeon.Gimmicks, Cell.X, Cell.Y) || LakeCells.Contains(Cell))
			{
				continue;
			}
			const auto AtCell = [&Layout, &Cell](const FVector2D& PosM) { return EvsDungeon::CellAtM(Layout, PosM) == Cell; };
			if (LavaCells.Contains(Cell)
				|| Dungeon.Chests.ContainsByPredicate([&AtCell](const FEvsWorldChest& Chest) { return AtCell(Chest.Center); })
				|| Dungeon.EnemyGroups.ContainsByPredicate([&AtCell](const FEvsWorldEnemyGroup& Group) { return AtCell(Group.Center); }))
			{
				Score += 2;
			}
		}
		if (!bFound || Score < BestScore)
		{
			bFound = true;
			BestScore = Score;
			OutCell = FIntVector(Cell.X, Cell.Y, Exit.Z);
		}
	}
	return bFound;
}

bool EvsDungeonPlacement::TalkerSpot(const FEvsDungeonLayout& Layout, const FString& Spot, FVector2D& OutM)
{
	if (Spot == TEXT("entrance") || Spot == TEXT("exit"))
	{
		const TArray<FIntPoint> Cells = EvsDungeon::FindCells(Layout, Spot == TEXT("exit") ? EvsDungeon::Exit : EvsDungeon::Entrance);
		if (Cells.Num() == 0)
		{
			return false;
		}
		OutM = EvsDungeon::CellCenterM(Layout, Cells[0]);
		return true;
	}
	if (Spot != TEXT("far") && Spot != TEXT("mid"))
	{
		return false;
	}
	const TArray<EvsDungeon::FSpot> Spots = EvsDungeon::Spots(Layout);
	if (Spots.Num() == 0)
	{
		return false;
	}
	int32 MaxDistance = 0;
	for (const EvsDungeon::FSpot& S : Spots)
	{
		MaxDistance = FMath::Max(MaxDistance, S.Distance);
	}
	const EvsDungeon::FSpot* Best = nullptr;
	for (const EvsDungeon::FSpot& S : Spots)
	{
		const int32 Score = Spot == TEXT("far") ? -S.Distance : FMath::Abs(2 * S.Distance - MaxDistance);
		const int32 BestScore = Best ? (Spot == TEXT("far") ? -Best->Distance : FMath::Abs(2 * Best->Distance - MaxDistance)) : 0;
		if (!Best || Score < BestScore || (Score == BestScore && S.Number < Best->Number))
		{
			Best = &S;
		}
	}
	OutM = EvsDungeon::CellCenterM(Layout, EvsDungeonRoomCell(Layout, Best->Center));
	return true;
}

FEvsDungeonPlacementResult EvsDungeonPlacement::Place(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, TFunctionRef<double(double, double)> HeightM,
	const FEvsDungeonPlacementRules& Rules, const FEvsEnemyPlacementRules& EnemyRules, const FEvsChestPlacementRules& ChestRules,
	const TMap<FString, FEvsDungeonLayout>& Layouts, const TArray<FBox2D>& InitialTaken)
{
	FEvsDungeonPlacementResult Result;
	TArray<FBox2D> Taken = InitialTaken;
	for (const FEvsDungeonPlanEntry& Entry : Rules.Dungeons)
	{
		const FEvsDungeonLayout* Source = Layouts.Find(Entry.Key);
		if (Source == nullptr)
		{
			Result.Skipped.Add({ Entry.Key, TEXT("並びがありません") });
			continue;
		}
		FEvsWorldDungeon Dungeon;
		Dungeon.Key = Entry.Key;
		Dungeon.Name = Entry.Name;
		Dungeon.Kind = Entry.Kind;
		Dungeon.Tier = Entry.Tier;
		Dungeon.Layout = *Source;
		Dungeon.bHasExitTo = Entry.bHasExitTo;
		Dungeon.ExitToX = Entry.ExitToM.X;
		Dungeon.ExitToY = Entry.ExitToM.Y;
		Dungeon.bEnterFromExit = Entry.bEnterFromExit;
		FString Why;
		if (!FindSite(Doc, Plan, HeightM, Rules, Entry.AtM, Taken, Dungeon.Layout, Why))
		{
			Result.Skipped.Add({ Entry.Key, Why });
			continue;
		}
		const FVector2D Center = EvsDungeon::BoundsCenterM(Dungeon.Layout);
		const FVector2D HalfSize = EvsDungeon::BoundsHalfSizeM(Dungeon.Layout);
		Taken.Add(FBox2D(Center - HalfSize, Center + HalfSize));
		Fill(Dungeon, Entry, Rules, EnemyRules, ChestRules, Result.Skipped);
		PlaceGimmick(Dungeon, Entry, Result.Skipped);
		Result.Dungeons.Add(MoveTemp(Dungeon));
	}
	return Result;
}

FEvsDungeonLayout EvsDungeonPlacement::WithLakeWalls(const FEvsDungeonLayout& Layout, const TArray<FIntPoint>& LakeCells)
{
	FEvsDungeonLayout Out = Layout;
	for (const FIntPoint& Cell : LakeCells)
	{
		if (Cell.X >= 0 && Cell.Y >= 0 && Cell.X < Out.Width && Cell.Y < Out.Height && Out.Rows.IsValidIndex(Cell.Y) && Cell.X < Out.Rows[Cell.Y].Len())
		{
			Out.Rows[Cell.Y][Cell.X] = EvsDungeon::Wall;
		}
	}
	return Out;
}

bool EvsDungeonPlacement::CheckSpecialCells(const FEvsWorldDungeon& Dungeon, const FEvsDungeonPlanEntry& Entry, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	const FEvsDungeonLayout& Layout = Dungeon.Layout;
	auto CheckFloor = [&](const TArray<FIntPoint>& Cells, const TCHAR* What)
	{
		for (const FIntPoint& Cell : Cells)
		{
			const TCHAR C = EvsDungeon::CellAt(Layout, Cell.X, Cell.Y);
			const bool bGimmick = Dungeon.Gimmicks.ContainsByPredicate([&Cell](const FEvsWorldGimmick& G) { return G.Col == Cell.X && G.Row == Cell.Y; });
			if (!EvsDungeon::IsWalkable(C) || C == EvsDungeon::Entrance || C == EvsDungeon::Exit || bGimmick)
			{
				OutErrors.Add(FString::Printf(TEXT("ダンジョン %s の%s（列 %d・行 %d）は、入口・出口・仕掛けでない床のマスにしてください"), *Dungeon.Key, What, Cell.X, Cell.Y));
			}
		}
	};
	CheckFloor(Entry.Lava, TEXT("溶岩"));
	CheckFloor(Entry.UnderLake, TEXT("地底湖"));
	for (const FIntPoint& Cell : Entry.Lava)
	{
		if (Entry.UnderLake.Contains(Cell))
		{
			OutErrors.Add(FString::Printf(TEXT("ダンジョン %s の列 %d・行 %d が、溶岩と地底湖の両方にあります"), *Dungeon.Key, Cell.X, Cell.Y));
		}
	}
	if (Entry.UnderLake.Num() > 0 && OutErrors.Num() == Before)
	{
		for (const FEvsWorldChest& Chest : Dungeon.Chests)
		{
			if (Entry.UnderLake.Contains(EvsDungeon::CellAtM(Layout, Chest.Center)))
			{
				OutErrors.Add(FString::Printf(TEXT("ダンジョン %s の地底湖に宝箱 %s があります"), *Dungeon.Key, *Chest.Id));
			}
		}
		for (const FEvsWorldEnemyGroup& Group : Dungeon.EnemyGroups)
		{
			if (Entry.UnderLake.Contains(EvsDungeon::CellAtM(Layout, Group.Center)))
			{
				OutErrors.Add(FString::Printf(TEXT("ダンジョン %s の地底湖に敵の群れ %s の中心があります"), *Dungeon.Key, *Group.Id));
			}
		}
		const FEvsDungeonLayout Walled = WithLakeWalls(Layout, Entry.UnderLake);
		const TArray<FIntPoint> Entrances = EvsDungeon::FindCells(Walled, EvsDungeon::Entrance);
		if (Entrances.Num() > 0)
		{
			const TSet<FIntPoint> Reach = EvsDungeon::Reachable(Walled, Entrances[0]);
			for (const FIntPoint& Exit : EvsDungeon::FindCells(Walled, EvsDungeon::Exit))
			{
				if (!Reach.Contains(Exit))
				{
					OutErrors.Add(FString::Printf(TEXT("ダンジョン %s は、地底湖で出口へ歩いて着けなくなります"), *Dungeon.Key));
				}
			}
			for (const FEvsWorldChest& Chest : Dungeon.Chests)
			{
				if (!Reach.Contains(EvsDungeon::CellAtM(Walled, Chest.Center)))
				{
					OutErrors.Add(FString::Printf(TEXT("ダンジョン %s は、地底湖で宝箱 %s へ歩いて着けなくなります"), *Dungeon.Key, *Chest.Id));
				}
			}
		}
	}
	return OutErrors.Num() == Before;
}
