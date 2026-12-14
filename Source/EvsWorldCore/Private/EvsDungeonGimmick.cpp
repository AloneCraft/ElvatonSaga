#include "EvsDungeonGimmick.h"

namespace
{
	bool EdgIsDoorKind(const FString& Kind) { return Kind == EvsDungeonGimmick::Door || Kind == EvsDungeonGimmick::Lock; }
}

FEvsDungeonLayout EvsDungeonGimmick::RuntimeLayout(const FEvsDungeonLayout& Layout, const TArray<FEvsWorldGimmick>& Gimmicks, const TSet<FString>& OpenIds)
{
	FEvsDungeonLayout Out = Layout;
	for (const FEvsWorldGimmick& G : Gimmicks)
	{
		if (!EdgIsDoorKind(G.Kind) || OpenIds.Contains(G.Id) || !Out.Rows.IsValidIndex(G.Row))
		{
			continue;
		}
		FString& Row = Out.Rows[G.Row];
		if (Row.IsValidIndex(G.Col))
		{
			Row[G.Col] = EvsDungeon::Wall;
		}
	}
	return Out;
}

const FEvsWorldGimmick* EvsDungeonGimmick::FindAt(const TArray<FEvsWorldGimmick>& Gimmicks, int32 Col, int32 Row)
{
	return Gimmicks.FindByPredicate([Col, Row](const FEvsWorldGimmick& G) { return G.Col == Col && G.Row == Row; });
}

bool EvsDungeonGimmick::Validate(const FEvsDungeonLayout& Layout, const TArray<FEvsWorldGimmick>& Gimmicks, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FString> Ids;
	TSet<FIntPoint> Cells;
	for (const FEvsWorldGimmick& G : Gimmicks)
	{
		const FString Who = FString::Printf(TEXT("仕掛け %s"), *G.Id);
		if (G.Kind != Door && G.Kind != Switch && G.Kind != Lock)
		{
			OutErrors.Add(Who + TEXT("の種類は door・switch・lock のどれか：") + G.Kind);
			continue;
		}
		if (G.Id.IsEmpty() || Ids.Contains(G.Id))
		{
			OutErrors.Add(Who + TEXT("の Id は空でなく、重ならない"));
			continue;
		}
		Ids.Add(G.Id);
		if (Cells.Contains(FIntPoint(G.Col, G.Row)))
		{
			OutErrors.Add(Who + TEXT("は、ほかの仕掛けと同じマス"));
		}
		Cells.Add(FIntPoint(G.Col, G.Row));
		const TCHAR Cell = EvsDungeon::CellAt(Layout, G.Col, G.Row);
		if (EdgIsDoorKind(G.Kind) && Cell != EvsDungeon::Corridor)
		{
			OutErrors.Add(Who + TEXT("（扉・鍵穴）は通路のマスに置く"));
		}
		if (G.Kind == Switch && Cell != EvsDungeon::Room && Cell != EvsDungeon::Corridor)
		{
			OutErrors.Add(Who + TEXT("（スイッチ）は部屋か通路のマスに置く"));
		}
		if (G.Kind == Lock && G.Item.IsEmpty())
		{
			OutErrors.Add(Who + TEXT("（鍵穴）には使う持ち物（item）が要る"));
		}
	}
	for (const FEvsWorldGimmick& G : Gimmicks)
	{
		if (G.Kind == Switch)
		{
			const FEvsWorldGimmick* TargetDoor = Gimmicks.FindByPredicate([&G](const FEvsWorldGimmick& D) { return D.Id == G.Target && D.Kind == EvsDungeonGimmick::Door; });
			if (!TargetDoor)
			{
				OutErrors.Add(FString::Printf(TEXT("仕掛け %s（スイッチ）の target %s は、扉ではありません"), *G.Id, *G.Target));
			}
		}
	}
	return OutErrors.Num() == Before;
}

bool EvsDungeonGimmick::Solvable(const FEvsDungeonLayout& Layout, const TArray<FEvsWorldGimmick>& Gimmicks, const TSet<FString>& HeldItems)
{
	const TArray<FIntPoint> Entrances = EvsDungeon::FindCells(Layout, EvsDungeon::Entrance);
	const TArray<FIntPoint> Exits = EvsDungeon::FindCells(Layout, EvsDungeon::Exit);
	if (Entrances.Num() != 1 || Exits.Num() == 0)
	{
		return false;
	}
	TSet<FString> Open;
	for (int32 Round = 0; Round <= Gimmicks.Num() + 1; ++Round)
	{
		const FEvsDungeonLayout Now = RuntimeLayout(Layout, Gimmicks, Open);
		const TSet<FIntPoint> Reach = EvsDungeon::Reachable(Now, Entrances[0]);
		bool bChanged = false;
		for (const FEvsWorldGimmick& G : Gimmicks)
		{
			if (G.Kind == Switch && Reach.Contains(FIntPoint(G.Col, G.Row)) && !Open.Contains(G.Target))
			{
				Open.Add(G.Target);
				bChanged = true;
			}
			if (G.Kind == Lock && !Open.Contains(G.Id) && HeldItems.Contains(G.Item))
			{
				// 鍵穴のすぐ隣（上下左右）に届いていれば開けられる。
				const FIntPoint Neighbors[4] = { FIntPoint(G.Col + 1, G.Row), FIntPoint(G.Col - 1, G.Row), FIntPoint(G.Col, G.Row + 1), FIntPoint(G.Col, G.Row - 1) };
				for (const FIntPoint& N : Neighbors)
				{
					if (Reach.Contains(N))
					{
						Open.Add(G.Id);
						bChanged = true;
						break;
					}
				}
			}
		}
		if (!bChanged)
		{
			for (const FIntPoint& X : Exits)
			{
				if (!Reach.Contains(X)) { return false; }
			}
			return true;
		}
	}
	return false;
}

bool EvsDungeonGimmick::AutoPlace(const FEvsDungeonLayout& Layout, const FString& Mode, const FString& Salt, const TSet<FIntPoint>& Avoid,
	TArray<FEvsWorldGimmick>& OutGimmicks, FIntPoint& OutKeyCell, FString& OutWhy)
{
	const TArray<FIntPoint> Entrances = EvsDungeon::FindCells(Layout, EvsDungeon::Entrance);
	const TArray<FIntPoint> Exits = EvsDungeon::FindCells(Layout, EvsDungeon::Exit);
	if (Mode != TEXT("switch") && Mode != TEXT("lock"))
	{
		OutWhy = TEXT("仕掛けの種類は switch か lock");
		return false;
	}
	if (Entrances.Num() != 1 || Exits.Num() == 0)
	{
		OutWhy = TEXT("入口か出口がありません");
		return false;
	}
	struct FCandidate { FIntPoint Door; FIntPoint Spot; };
	TArray<FCandidate> Candidates;
	for (int32 Y = 0; Y < Layout.Height; ++Y)
	{
		for (int32 X = 0; X < Layout.Width; ++X)
		{
			if (EvsDungeon::CellAt(Layout, X, Y) != EvsDungeon::Corridor)
			{
				continue;
			}
			FEvsDungeonLayout Closed = Layout;
			Closed.Rows[Y][X] = EvsDungeon::Wall;
			const TSet<FIntPoint> Reach = EvsDungeon::Reachable(Closed, Entrances[0]);
			if (!Exits.ContainsByPredicate([&Reach](const FIntPoint& P) { return !Reach.Contains(P); }))
			{
				continue;	// 塞いでも出口へ届く：扉にならない
			}
			// 扉の手前の部屋のマス：入口から遠いものを優先し、同じなら種で選ぶ。
			bool bFound = false;
			FIntPoint Best(0, 0);
			int32 BestScore = -1;
			for (const FIntPoint& P : Reach)
			{
				if (EvsDungeon::CellAt(Layout, P.X, P.Y) != EvsDungeon::Room || Avoid.Contains(P))
				{
					continue;
				}
				const int32 Dist = FMath::Abs(P.X - Entrances[0].X) + FMath::Abs(P.Y - Entrances[0].Y);
				const int32 Score = Dist * 1000 + static_cast<int32>(FCrc::StrCrc32(*FString::Printf(TEXT("%s:%d,%d"), *Salt, P.X, P.Y)) % 1000u);
				if (Score > BestScore) { BestScore = Score; Best = P; bFound = true; }
			}
			if (bFound)
			{
				Candidates.Add({ FIntPoint(X, Y), Best });
			}
		}
	}
	if (Candidates.Num() == 0)
	{
		OutWhy = TEXT("扉にできる通路か、その手前に置ける部屋のマスがありません");
		return false;
	}
	const FCandidate& Pick = Candidates[FCrc::StrCrc32(*(Salt + TEXT(":door"))) % static_cast<uint32>(Candidates.Num())];
	OutGimmicks.Reset();
	FEvsWorldGimmick DoorG;
	DoorG.Col = Pick.Door.X;
	DoorG.Row = Pick.Door.Y;
	if (Mode == TEXT("switch"))
	{
		DoorG.Id = TEXT("door1");
		DoorG.Kind = TEXT("door");
		FEvsWorldGimmick Sw;
		Sw.Id = TEXT("switch1");
		Sw.Kind = TEXT("switch");
		Sw.Col = Pick.Spot.X;
		Sw.Row = Pick.Spot.Y;
		Sw.Target = DoorG.Id;
		OutGimmicks.Add(DoorG);
		OutGimmicks.Add(Sw);
	}
	else
	{
		DoorG.Id = TEXT("lock1");
		DoorG.Kind = TEXT("lock");
		DoorG.Item = TEXT("tool_kagi");
		OutGimmicks.Add(DoorG);
		OutKeyCell = Pick.Spot;
	}
	return true;
}
