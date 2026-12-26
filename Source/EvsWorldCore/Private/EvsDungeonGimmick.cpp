#include "EvsDungeonGimmick.h"
#include "Misc/Crc.h"

namespace
{
	bool EdgIsDoorKind(const FString& Kind) { return Kind == EvsDungeonGimmick::Door || Kind == EvsDungeonGimmick::Lock || Kind == EvsDungeonGimmick::Secret; }
}

FEvsDungeonLayout EvsDungeonGimmick::RuntimeLayout(const FEvsDungeonLayout& Layout, const TArray<FEvsWorldGimmick>& Gimmicks, const TSet<FString>& OpenIds, const TMap<FString, FIntPoint>* RockAt)
{
	FEvsDungeonLayout Out = Layout;
	const auto Wall = [&Out](int32 Col, int32 Row)
	{
		if (Out.Rows.IsValidIndex(Row) && Out.Rows[Row].IsValidIndex(Col))
		{
			Out.Rows[Row][Col] = EvsDungeon::Wall;
		}
	};
	for (const FEvsWorldGimmick& G : Gimmicks)
	{
		if (EdgIsDoorKind(G.Kind) && !OpenIds.Contains(G.Id))
		{
			Wall(G.Col, G.Row);
		}
		else if (G.Kind == Rock)
		{
			const FIntPoint* Moved = RockAt ? RockAt->Find(G.Id) : nullptr;
			Wall(Moved ? Moved->X : G.Col, Moved ? Moved->Y : G.Row);
		}
	}
	return Out;
}

TMap<FString, FIntPoint> EvsDungeonGimmick::InitialRocks(const TArray<FEvsWorldGimmick>& Gimmicks)
{
	TMap<FString, FIntPoint> Out;
	for (const FEvsWorldGimmick& G : Gimmicks)
	{
		if (G.Kind == Rock) { Out.Add(G.Id, FIntPoint(G.Col, G.Row)); }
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
		if (G.Kind != Door && G.Kind != Switch && G.Kind != Lock && G.Kind != Rock && G.Kind != Plate && G.Kind != Secret)
		{
			OutErrors.Add(Who + TEXT("の種類は door・switch・lock・rock・plate・secret のどれか：") + G.Kind);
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
			OutErrors.Add(Who + TEXT("（扉・鍵穴・隠し扉）は通路のマスに置く"));
		}
		if (G.Kind == Switch && Cell != EvsDungeon::Room && Cell != EvsDungeon::Corridor)
		{
			OutErrors.Add(Who + TEXT("（スイッチ）は部屋か通路のマスに置く"));
		}
		if ((G.Kind == Rock || G.Kind == Plate) && Cell != EvsDungeon::Room)
		{
			OutErrors.Add(Who + TEXT("（岩・板）は部屋のマスに置く"));
		}
		if ((G.Kind == Lock || G.Kind == Secret) && G.Item.IsEmpty())
		{
			OutErrors.Add(Who + TEXT("（鍵穴・隠し扉）には使う持ち物（item）が要る"));
		}
		if (EvsIceBridge::IsBridge(G))
		{
			const auto Open = [&Layout, &G](int32 Dx, int32 Dy) { return EvsDungeon::IsWalkable(EvsDungeon::CellAt(Layout, G.Col + Dx, G.Row + Dy)); };
			if (!(Open(-1, 0) && Open(1, 0)) && !(Open(0, -1) && Open(0, 1)))
			{
				OutErrors.Add(Who + TEXT("（氷の橋）は、まっすぐ渡れる通路のマスに置く"));
			}
		}
	}
	for (const FEvsWorldGimmick& G : Gimmicks)
	{
		if (G.Kind == Switch || G.Kind == Plate)
		{
			const FEvsWorldGimmick* TargetDoor = Gimmicks.FindByPredicate([&G](const FEvsWorldGimmick& D) { return D.Id == G.Target && D.Kind == EvsDungeonGimmick::Door; });
			if (!TargetDoor)
			{
				OutErrors.Add(FString::Printf(TEXT("仕掛け %s（スイッチ・板）の target %s は、扉ではありません"), *G.Id, *G.Target));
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
			const bool bHasRock = Gimmicks.ContainsByPredicate([](const FEvsWorldGimmick& R) { return R.Kind == EvsDungeonGimmick::Rock; });
			if ((G.Kind == Switch || (G.Kind == Plate && bHasRock)) && Reach.Contains(FIntPoint(G.Col, G.Row)) && !Open.Contains(G.Target))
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
	if (Mode != TEXT("switch") && Mode != TEXT("lock") && Mode != TEXT("rock"))
	{
		OutWhy = TEXT("仕掛けの種類は switch・lock・rock のどれか");
		return false;
	}
	if (Entrances.Num() != 1 || Exits.Num() == 0)
	{
		OutWhy = TEXT("入口か出口がありません");
		return false;
	}
	struct FCandidate { FIntPoint Door; FIntPoint Spot; FIntPoint Rock; FIntPoint Plate; };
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
			if (Mode == TEXT("rock"))
			{
				// 押す人の立つマス P・岩 R・板 S が、部屋の中で一列に並ぶ所を探す（P から S の向きへ押す）。岩と板のマスは、塞いでも
				// 扉の手前の行き来が切れない（切れると詰む）。
				const auto Cuts = [&](const FIntPoint& Cell)
				{
					FEvsDungeonLayout Blocked = Closed;
					Blocked.Rows[Cell.Y][Cell.X] = EvsDungeon::Wall;
					return EvsDungeon::Reachable(Blocked, Entrances[0]).Num() != Reach.Num() - 1;
				};
				bool bFoundRock = false;
				FCandidate Best{ FIntPoint(X, Y), FIntPoint(0, 0), FIntPoint(0, 0), FIntPoint(0, 0) };
				uint32 BestScore = 0;
				for (const FIntPoint& P : Reach)
				{
					if (EvsDungeon::CellAt(Layout, P.X, P.Y) != EvsDungeon::Room || Avoid.Contains(P)) { continue; }
					for (const FIntPoint& D : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
					{
						const FIntPoint R = P + D;
						const FIntPoint S = P + D * 2;
						if (!Reach.Contains(R) || !Reach.Contains(S)
							|| EvsDungeon::CellAt(Layout, R.X, R.Y) != EvsDungeon::Room || EvsDungeon::CellAt(Layout, S.X, S.Y) != EvsDungeon::Room
							|| Avoid.Contains(R) || Avoid.Contains(S) || Cuts(R) || Cuts(S))
						{
							continue;
						}
						const uint32 Score = FCrc::StrCrc32(*FString::Printf(TEXT("%s:rock:%d,%d,%d,%d"), *Salt, P.X, P.Y, D.X, D.Y)) | 1u;
						if (Score > BestScore) { BestScore = Score; Best.Rock = R; Best.Plate = S; bFoundRock = true; }
					}
				}
				if (bFoundRock) { Candidates.Add(Best); }
				continue;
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
	if (Mode == TEXT("rock"))
	{
		DoorG.Id = TEXT("door1");
		DoorG.Kind = TEXT("door");
		FEvsWorldGimmick RockG;
		RockG.Id = TEXT("rock1");
		RockG.Kind = TEXT("rock");
		RockG.Col = Pick.Rock.X;
		RockG.Row = Pick.Rock.Y;
		FEvsWorldGimmick PlateG;
		PlateG.Id = TEXT("plate1");
		PlateG.Kind = TEXT("plate");
		PlateG.Col = Pick.Plate.X;
		PlateG.Row = Pick.Plate.Y;
		PlateG.Target = DoorG.Id;
		OutGimmicks.Add(DoorG);
		OutGimmicks.Add(RockG);
		OutGimmicks.Add(PlateG);
	}
	else if (Mode == TEXT("switch"))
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

bool EvsDungeonGimmick::PlaceGate(const FEvsDungeonLayout& Layout, const TArray<FEvsWorldGimmick>& Existing, const FString& Item, const FString& Salt,
	FEvsWorldGimmick& OutGate, FString& OutWhy)
{
	const TArray<FIntPoint> Entrances = EvsDungeon::FindCells(Layout, EvsDungeon::Entrance);
	const TArray<FIntPoint> Exits = EvsDungeon::FindCells(Layout, EvsDungeon::Exit);
	if (Entrances.Num() != 1 || Exits.Num() == 0 || Item.IsEmpty())
	{
		OutWhy = TEXT("入口・出口・鍵の持ち物のどれかがありません");
		return false;
	}
	bool bFound = false;
	int32 BestDist = MAX_int32;
	uint32 BestTie = 0;
	FIntPoint Best(0, 0);
	for (int32 Y = 0; Y < Layout.Height; ++Y)
	{
		for (int32 X = 0; X < Layout.Width; ++X)
		{
			if (EvsDungeon::CellAt(Layout, X, Y) != EvsDungeon::Corridor || FindAt(Existing, X, Y))
			{
				continue;
			}
			FEvsDungeonLayout Closed = Layout;
			Closed.Rows[Y][X] = EvsDungeon::Wall;
			const TSet<FIntPoint> Reach = EvsDungeon::Reachable(Closed, Entrances[0]);
			if (!Exits.ContainsByPredicate([&Reach](const FIntPoint& P) { return !Reach.Contains(P); }))
			{
				continue;
			}
			const int32 Dist = FMath::Abs(X - Entrances[0].X) + FMath::Abs(Y - Entrances[0].Y);
			const uint32 Tie = FCrc::StrCrc32(*FString::Printf(TEXT("%s:gate:%d,%d"), *Salt, X, Y));
			if (!bFound || Dist < BestDist || (Dist == BestDist && Tie > BestTie))
			{
				bFound = true; BestDist = Dist; BestTie = Tie; Best = FIntPoint(X, Y);
			}
		}
	}
	if (!bFound)
	{
		OutWhy = TEXT("関門にできる通路がありません");
		return false;
	}
	OutGate = FEvsWorldGimmick();
	OutGate.Id = TEXT("gate1");
	OutGate.Kind = TEXT("lock");
	OutGate.Col = Best.X;
	OutGate.Row = Best.Y;
	OutGate.Item = Item;
	return true;
}

// ---------------- EvsIceBridge ----------------

bool EvsIceBridge::IsBridge(const FEvsWorldGimmick& Gimmick)
{
	return Gimmick.Kind == EvsDungeonGimmick::Lock && Gimmick.Item == ItemId;
}

EvsIceBridge::EEvent EvsIceBridge::Step(FState& State, const FEvsWorldGimmick& Bridge, const FIntPoint& HeroCell, int32 HeldCount, double NowSec)
{
	const FIntPoint ToBridge = FIntPoint(Bridge.Col, Bridge.Row) - HeroCell;
	switch (State.Phase)
	{
	case EPhase::Broken:
		if (FMath::Abs(ToBridge.X) + FMath::Abs(ToBridge.Y) != 1)
		{
			State.bToldNeed = false;	// 離れた：次に来たら、また知らせる
			return EEvent::None;
		}
		if (HeldCount <= 0)
		{
			const bool bTold = State.bToldNeed;
			State.bToldNeed = true;
			return bTold ? EEvent::None : EEvent::NeedItem;
		}
		State = FState();
		State.Phase = EPhase::Building;
		State.Dir = ToBridge;
		State.BuildStartSec = NowSec;
		return EEvent::UseItem;
	case EPhase::Building:
		if (NowSec - State.BuildStartSec < BuildSec)
		{
			return EEvent::None;
		}
		State.Phase = EPhase::Whole;
		return EEvent::Opened;
	case EPhase::Whole:
		State.bStepped |= ToBridge == FIntPoint(0, 0);
		if (!State.bStepped || -(ToBridge.X * State.Dir.X + ToBridge.Y * State.Dir.Y) < PastCells)
		{
			return EEvent::None;	// まだ渡り終えていない（引き返しても、橋は残る）
		}
		State = FState();
		return EEvent::Collapsed;
	}
	return EEvent::None;
}

bool EvsIceBridge::ItemGoesBack(const FEvsDungeonLayout& Layout, const TArray<FEvsWorldGimmick>& Gimmicks, const TSet<FString>& OpenIds, int32 HeldCount)
{
	const TArray<FIntPoint> Entrances = EvsDungeon::FindCells(Layout, EvsDungeon::Entrance);
	if (HeldCount > 0 || Entrances.Num() != 1)
	{
		return false;
	}
	TSet<FString> Open = OpenIds;
	for (const FEvsWorldGimmick& G : Gimmicks)
	{
		if (IsBridge(G)) { Open.Remove(G.Id); }
	}
	const FEvsDungeonLayout Now = EvsDungeonGimmick::RuntimeLayout(Layout, Gimmicks, Open);
	const TSet<FIntPoint> Reach = EvsDungeon::Reachable(Now, Entrances[0]);
	for (const FEvsWorldGimmick& G : Gimmicks)
	{
		if (!IsBridge(G)) { continue; }
		bool bThis = false, bBeyond = false;	// 橋の隣に、入口から行ける所と、行けない所がある
		for (const FIntPoint& D : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
		{
			const FIntPoint Next = FIntPoint(G.Col, G.Row) + D;
			if (EvsDungeon::IsWalkable(EvsDungeon::CellAt(Now, Next.X, Next.Y)))
			{
				(Reach.Contains(Next) ? bThis : bBeyond) = true;
			}
		}
		if (bThis && bBeyond) { return true; }
	}
	return false;
}

double EvsIceBridge::RowPlaced(double Progress, int32 Row)
{
	return FMath::Clamp(Progress * Rows - Row, 0.0, 1.0);
}

double EvsIceBridge::RowDropCm(double Sec, int32 Row)
{
	const double Falling = FMath::Max(0.0, Sec - 0.12 * Row);
	return 490.0 * Falling * Falling;
}

FVector2D EvsIceBridge::WorldDir(const FIntPoint& CellDir)
{
	return FVector2D(-CellDir.Y, CellDir.X);
}

EvsIceBridge::FPose EvsIceBridge::MakePose(const FVector2D& CenterCm, const FVector2D& Along, double CellCm, TFunctionRef<double(double XCm, double YCm)> GroundZ)
{
	const double Half = CellCm * 0.5;
	const FVector2D Side(-Along.Y, Along.X);
	const auto At = [&](double A, double S)
	{
		const FVector2D P = CenterCm + Along * A + Side * S;
		return GroundZ(P.X, P.Y);
	};
	const double Back = At(-Half, 0.0);
	const double Front = At(Half, 0.0);
	double Lift = 0.0;
	for (int32 I = -2; I <= 2; ++I)
	{
		for (int32 J = -2; J <= 2; ++J)
		{
			const double A = Half * 0.5 * I;
			Lift = FMath::Max(Lift, At(A, Half * 0.5 * J) - FMath::Lerp(Back, Front, (A + Half) / CellCm));
		}
	}
	FPose Pose;
	Pose.CenterCm = FVector(CenterCm.X, CenterCm.Y, (Back + Front) * 0.5 + Lift);
	Pose.PitchDeg = FMath::RadiansToDegrees(FMath::Atan2(Front - Back, CellCm));
	Pose.YawDeg = FMath::RadiansToDegrees(FMath::Atan2(Along.Y, Along.X));
	return Pose;
}
