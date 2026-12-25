#include "EvsDungeon.h"
#include "JsonObjectConverter.h"
#include "Misc/SecureHash.h"

TCHAR EvsDungeon::CellAt(const FEvsDungeonLayout& Layout, int32 X, int32 Y)
{
	if (Y < 0 || Y >= Layout.Rows.Num() || X < 0 || X >= Layout.Rows[Y].Len())
	{
		return Wall;
	}
	return Layout.Rows[Y][X];
}

bool EvsDungeon::IsWalkable(TCHAR Cell)
{
	return Cell == Room || Cell == Corridor || Cell == Entrance || Cell == Exit;
}

TArray<FIntPoint> EvsDungeon::FindCells(const FEvsDungeonLayout& Layout, TCHAR Cell)
{
	TArray<FIntPoint> Found;
	for (int32 Y = 0; Y < Layout.Rows.Num(); ++Y)
	{
		for (int32 X = 0; X < Layout.Rows[Y].Len(); ++X)
		{
			if (Layout.Rows[Y][X] == Cell)
			{
				Found.Add(FIntPoint(X, Y));
			}
		}
	}
	return Found;
}

TSet<FIntPoint> EvsDungeon::Reachable(const FEvsDungeonLayout& Layout, const FIntPoint& From)
{
	TSet<FIntPoint> Seen;
	if (!IsWalkable(CellAt(Layout, From.X, From.Y)))
	{
		return Seen;
	}
	TArray<FIntPoint> Open = { From };
	Seen.Add(From);
	const FIntPoint Steps[] = { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) };
	while (Open.Num() > 0)
	{
		const FIntPoint Now = Open.Pop(EAllowShrinking::No);
		for (const FIntPoint& Step : Steps)
		{
			const FIntPoint Next = Now + Step;
			if (!Seen.Contains(Next) && IsWalkable(CellAt(Layout, Next.X, Next.Y)))
			{
				Seen.Add(Next);
				Open.Add(Next);
			}
		}
	}
	return Seen;
}

EvsDungeon::FCheck EvsDungeon::Check(const FEvsDungeonLayout& Layout)
{
	FCheck Result;
	if (Layout.Width <= 0 || Layout.Height <= 0 || Layout.Rows.Num() != Layout.Height)
	{
		Result.Errors.Add(FString::Printf(TEXT("%s：行の数 %d が高さ %d と合いません"), *Layout.Id, Layout.Rows.Num(), Layout.Height));
		return Result;
	}
	for (int32 Y = 0; Y < Layout.Rows.Num(); ++Y)
	{
		if (Layout.Rows[Y].Len() != Layout.Width)
		{
			Result.Errors.Add(FString::Printf(TEXT("%s：%d 行目の長さ %d が幅 %d と合いません"), *Layout.Id, Y + 1, Layout.Rows[Y].Len(), Layout.Width));
		}
		for (const TCHAR Cell : Layout.Rows[Y])
		{
			if (Cell != Wall && !IsWalkable(Cell))
			{
				Result.Errors.Add(FString::Printf(TEXT("%s：%d 行目に使えない文字「%c」があります"), *Layout.Id, Y + 1, Cell));
				break;
			}
		}
	}
	if (Result.Errors.Num() > 0)
	{
		return Result;
	}
	const TArray<FIntPoint> Entrances = FindCells(Layout, Entrance);
	const TArray<FIntPoint> Exits = FindCells(Layout, Exit);
	if (Entrances.Num() != 1)
	{
		Result.Errors.Add(FString::Printf(TEXT("%s：入口が %d つあります（ちょうど 1 つ）"), *Layout.Id, Entrances.Num()));
	}
	else
	{
		const FIntPoint In = Entrances[0];
		if (In.X != 0 && In.Y != 0 && In.X != Layout.Width - 1 && In.Y != Layout.Height - 1)
		{
			Result.Errors.Add(FString::Printf(TEXT("%s：入口 (%d, %d) が外の縁にありません"), *Layout.Id, In.X, In.Y));
		}
	}
	if (Exits.Num() == 0)
	{
		Result.Errors.Add(FString::Printf(TEXT("%s：出口がありません"), *Layout.Id));
	}
	if (Entrances.Num() == 1)
	{
		const TSet<FIntPoint> Seen = Reachable(Layout, Entrances[0]);
		for (const FIntPoint& Out : Exits)
		{
			if (!Seen.Contains(Out))
			{
				Result.Errors.Add(FString::Printf(TEXT("%s：入口から出口 (%d, %d) へ届きません"), *Layout.Id, Out.X, Out.Y));
			}
		}
		for (int32 Y = 0; Y < Layout.Height; ++Y)
		{
			for (int32 X = 0; X < Layout.Width; ++X)
			{
				Result.UnreachableWalkable += (IsWalkable(Layout.Rows[Y][X]) && !Seen.Contains(FIntPoint(X, Y))) ? 1 : 0;
			}
		}
	}
	Result.bOk = Result.Errors.Num() == 0;
	return Result;
}

namespace
{
	const FIntPoint EvsDungeonSteps[] = { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) };

	// From から歩けるマスへの歩く距離（届かないマスは入らない）。
	TMap<FIntPoint, int32> WalkDistances(const FEvsDungeonLayout& Layout, const FIntPoint& From)
	{
		TMap<FIntPoint, int32> Dist;
		if (!EvsDungeon::IsWalkable(EvsDungeon::CellAt(Layout, From.X, From.Y)))
		{
			return Dist;
		}
		TArray<FIntPoint> Queue = { From };
		Dist.Add(From, 0);
		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			const FIntPoint Now = Queue[Head];
			const int32 D = Dist[Now];
			for (const FIntPoint& Step : EvsDungeonSteps)
			{
				const FIntPoint Next = Now + Step;
				if (!Dist.Contains(Next) && EvsDungeon::IsWalkable(EvsDungeon::CellAt(Layout, Next.X, Next.Y)))
				{
					Dist.Add(Next, D + 1);
					Queue.Add(Next);
				}
			}
		}
		return Dist;
	}

	bool IsRoomCell(TCHAR C)
	{
		return C == EvsDungeon::Room || C == EvsDungeon::Exit;
	}
}

TArray<EvsDungeon::FSpot> EvsDungeon::Spots(const FEvsDungeonLayout& Layout)
{
	TArray<FSpot> Result;
	const TArray<FIntPoint> Entrances = FindCells(Layout, Entrance);
	if (Entrances.Num() != 1)
	{
		return Result;
	}
	const TMap<FIntPoint, int32> FromEntrance = WalkDistances(Layout, Entrances[0]);
	const TArray<FIntPoint> Exits = FindCells(Layout, Exit);
	const TMap<FIntPoint, int32> FromExit = Exits.Num() > 0 ? WalkDistances(Layout, Exits[0]) : TMap<FIntPoint, int32>();

	struct FRoom
	{
		FSpot Spot;
		int32 ExitDistance = MAX_int32;
	};
	TArray<FRoom> Rooms;
	TSet<FIntPoint> Seen;
	for (int32 Y = 0; Y < Layout.Rows.Num(); ++Y)
	{
		for (int32 X = 0; X < Layout.Rows[Y].Len(); ++X)
		{
			const FIntPoint Start(X, Y);
			if (Seen.Contains(Start) || !IsRoomCell(Layout.Rows[Y][X]) || !FromEntrance.Contains(Start))
			{
				continue;
			}
			// まとまりを集める（行の順に始めるので、集め方は毎回同じ）。
			TArray<FIntPoint> Cells = { Start };
			Seen.Add(Start);
			TSet<FIntPoint> Doors;
			for (int32 Head = 0; Head < Cells.Num(); ++Head)
			{
				for (const FIntPoint& Step : EvsDungeonSteps)
				{
					const FIntPoint Next = Cells[Head] + Step;
					const TCHAR C = CellAt(Layout, Next.X, Next.Y);
					if (IsRoomCell(C))
					{
						if (!Seen.Contains(Next))
						{
							Seen.Add(Next);
							Cells.Add(Next);
						}
					}
					else if (IsWalkable(C))
					{
						Doors.Add(Next);
					}
				}
			}
			FRoom Info;
			Info.Spot.Size = Cells.Num();
			Info.Spot.bDeadEnd = Doors.Num() <= 1;
			Info.Spot.Distance = MAX_int32;
			FVector2D Sum = FVector2D::ZeroVector;
			for (const FIntPoint& C : Cells)
			{
				Sum += FVector2D(C.X, C.Y);
				Info.Spot.Distance = FMath::Min(Info.Spot.Distance, FromEntrance.FindRef(C));
				if (const int32* D = FromExit.Find(C))
				{
					Info.ExitDistance = FMath::Min(Info.ExitDistance, *D);
				}
			}
			const FVector2D Mean = Sum / Cells.Num();
			Info.Spot.Center = Cells[0];
			double Best = TNumericLimits<double>::Max();
			for (const FIntPoint& C : Cells)
			{
				const double D2 = FVector2D::DistSquared(FVector2D(C.X, C.Y), Mean);
				const bool bBetter = D2 < Best - 1e-9
					|| (FMath::Abs(D2 - Best) <= 1e-9 && (C.Y < Info.Spot.Center.Y || (C.Y == Info.Spot.Center.Y && C.X < Info.Spot.Center.X)));
				if (bBetter)
				{
					Best = D2;
					Info.Spot.Center = C;
				}
			}
			Rooms.Add(Info);
		}
	}
	Rooms.Sort([](const FRoom& A, const FRoom& B)
	{
		if (A.Spot.Distance != B.Spot.Distance)
		{
			return A.Spot.Distance < B.Spot.Distance;
		}
		if (A.Spot.Center.Y != B.Spot.Center.Y)
		{
			return A.Spot.Center.Y < B.Spot.Center.Y;
		}
		return A.Spot.Center.X < B.Spot.Center.X;
	});
	int32 Boss = INDEX_NONE;
	for (int32 i = 0; i < Rooms.Num(); ++i)
	{
		Rooms[i].Spot.Number = i + 1;
		if (Rooms[i].Spot.Size >= BossMinSize && Rooms[i].ExitDistance != MAX_int32
			&& (Boss == INDEX_NONE || Rooms[i].ExitDistance < Rooms[Boss].ExitDistance))
		{
			Boss = i;
		}
	}
	if (Boss != INDEX_NONE)
	{
		Rooms[Boss].Spot.bBossCandidate = true;
	}
	for (const FRoom& R : Rooms)
	{
		Result.Add(R.Spot);
	}
	return Result;
}

bool EvsDungeon::FindMouthCell(const FEvsDungeonLayout& Layout, FIntPoint& OutCell)
{
	const TArray<FIntPoint> Exits = FindCells(Layout, Exit);
	if (Exits.Num() == 0)
	{
		return false;
	}
	for (const FIntPoint& Step : { FIntPoint(0, 1), FIntPoint(0, -1), FIntPoint(1, 0), FIntPoint(-1, 0) })
	{
		const FIntPoint Next = Exits[0] + Step;
		const TCHAR Cell = CellAt(Layout, Next.X, Next.Y);
		if (IsWalkable(Cell) && Cell != Exit && Cell != Entrance)
		{
			OutCell = Next;
			return true;
		}
	}
	return false;
}

FVector2D EvsDungeon::CellCenterM(const FEvsDungeonLayout& Layout, const FIntPoint& Cell)
{
	return Layout.OriginM + FVector2D(-(Cell.Y + 0.5) * Layout.CellM, (Cell.X + 0.5) * Layout.CellM);
}

FIntPoint EvsDungeon::CellAtM(const FEvsDungeonLayout& Layout, const FVector2D& PosM)
{
	const FVector2D Local = PosM - Layout.OriginM;
	return FIntPoint(FMath::FloorToInt32(Local.Y / Layout.CellM), FMath::FloorToInt32(-Local.X / Layout.CellM));
}

bool EvsDungeon::PlaceEntranceAt(FEvsDungeonLayout& Layout, const FVector2D& EntranceM)
{
	const TArray<FIntPoint> Entrances = FindCells(Layout, Entrance);
	if (Entrances.Num() != 1)
	{
		return false;
	}
	Layout.OriginM = FVector2D::ZeroVector;
	Layout.OriginM = EntranceM - CellCenterM(Layout, Entrances[0]);
	return true;
}

FVector2D EvsDungeon::BoundsHalfSizeM(const FEvsDungeonLayout& Layout)
{
	return FVector2D(Layout.Height * Layout.CellM * 0.5, Layout.Width * Layout.CellM * 0.5);
}

FVector2D EvsDungeon::BoundsCenterM(const FEvsDungeonLayout& Layout)
{
	const FVector2D Half = BoundsHalfSizeM(Layout);
	return Layout.OriginM + FVector2D(-Half.X, Half.Y);
}

bool EvsDungeon::ContainsM(const FEvsDungeonLayout& Layout, const FVector2D& PosM)
{
	const FIntPoint C = CellAtM(Layout, PosM);
	return C.X >= 0 && C.Y >= 0 && C.X < Layout.Width && C.Y < Layout.Height;
}

namespace
{
	bool InLayout(const FEvsDungeonLayout& L, const FIntPoint& C)
	{
		return C.X >= 0 && C.Y >= 0 && C.X < L.Width && C.Y < L.Height;
	}

	// 壁のマスなら、いちばん近い歩けるマス（チェビシェフ距離の輪を広げる。同じ輪では行・列の小さい方）。
	bool NearestWalkable(const FEvsDungeonLayout& L, const FIntPoint& C, FIntPoint& Out)
	{
		if (EvsDungeon::IsWalkable(EvsDungeon::CellAt(L, C.X, C.Y)))
		{
			Out = C;
			return true;
		}
		const int32 MaxRing = FMath::Max(L.Width, L.Height);
		for (int32 Ring = 1; Ring <= MaxRing; ++Ring)
		{
			bool bFound = false;
			int32 BestD2 = MAX_int32;
			for (int32 Y = C.Y - Ring; Y <= C.Y + Ring; ++Y)
			{
				for (int32 X = C.X - Ring; X <= C.X + Ring; ++X)
				{
					if (FMath::Max(FMath::Abs(X - C.X), FMath::Abs(Y - C.Y)) != Ring || !EvsDungeon::IsWalkable(EvsDungeon::CellAt(L, X, Y)))
					{
						continue;
					}
					const int32 D2 = FMath::Square(X - C.X) + FMath::Square(Y - C.Y);
					if (D2 < BestD2)
					{
						BestD2 = D2;
						Out = FIntPoint(X, Y);
						bFound = true;
					}
				}
			}
			if (bFound)
			{
				return true;
			}
		}
		return false;
	}
}

FVector2D EvsDungeon::NextWaypointM(const FEvsDungeonLayout& L, const FVector2D& FromM, const FVector2D& GoalM)
{
	const TArray<FIntPoint> Entrances = FindCells(L, Entrance);
	if (Entrances.Num() != 1 || L.CellM <= 0.0)
	{
		return GoalM;
	}
	const FIntPoint In = Entrances[0];
	const FIntPoint FromCell = CellAtM(L, FromM);
	const FIntPoint GoalCell = CellAtM(L, GoalM);
	const bool bFromIn = InLayout(L, FromCell);
	const bool bGoalIn = InLayout(L, GoalCell);
	if (!bFromIn && !bGoalIn)
	{
		return GoalM;
	}
	// 入口の 1 マス外（入口の隣で、並びの外にあるマス）。
	FIntPoint Outside = In + FIntPoint(0, 1);
	for (const FIntPoint Step : { FIntPoint(0, 1), FIntPoint(0, -1), FIntPoint(1, 0), FIntPoint(-1, 0) })
	{
		if (!InLayout(L, In + Step))
		{
			Outside = In + Step;
			break;
		}
	}
	const FVector2D OutsideM = CellCenterM(L, Outside);
	if (!bFromIn)
	{
		// 外から中へ：入口の 1 マス外へ寄ってから、入口へ。
		return FVector2D::Distance(FromM, OutsideM) <= L.CellM * 0.5 ? CellCenterM(L, In) : OutsideM;
	}
	FIntPoint Start;
	if (!NearestWalkable(L, FromCell, Start))
	{
		return GoalM;
	}
	if (Start != FromCell)
	{
		return CellCenterM(L, Start);	// 壁の中にいる（押し合いなどで入った）ときは、近い床へ出る
	}
	FIntPoint Target;
	if (!bGoalIn)
	{
		if (FromCell == In)
		{
			return OutsideM;	// 入口に着いたので、入口の外へ出る（そこからは外の目標へまっすぐ）
		}
		Target = In;
	}
	else if (!NearestWalkable(L, GoalCell, Target))
	{
		return GoalM;
	}
	if (Target == FromCell)
	{
		return bGoalIn && Target == GoalCell ? GoalM : CellCenterM(L, Target);
	}
	// 目指すマスからの歩く距離を求め、いまのマスの隣でいちばん近いものへ進む。
	TMap<FIntPoint, int32> Dist;
	TArray<FIntPoint> Queue = { Target };
	Dist.Add(Target, 0);
	const FIntPoint Steps[] = { FIntPoint(0, -1), FIntPoint(1, 0), FIntPoint(0, 1), FIntPoint(-1, 0) };
	for (int32 Head = 0; Head < Queue.Num() && !Dist.Contains(FromCell); ++Head)
	{
		const FIntPoint Now = Queue[Head];
		for (const FIntPoint& Step : Steps)
		{
			const FIntPoint Next = Now + Step;
			if (!Dist.Contains(Next) && IsWalkable(CellAt(L, Next.X, Next.Y)))
			{
				Dist.Add(Next, Dist[Now] + 1);
				Queue.Add(Next);
			}
		}
	}
	const int32* Here = Dist.Find(FromCell);
	if (!Here)
	{
		return GoalM;	// 道が無い（壁で止まる）
	}
	for (const FIntPoint& Step : Steps)
	{
		const int32* D = Dist.Find(FromCell + Step);
		if (D && *D == *Here - 1)
		{
			return CellCenterM(L, FromCell + Step);
		}
	}
	return GoalM;
}

FVector2D EvsDungeon::ClampMoveM(const FEvsDungeonLayout& L, const FVector2D& FromM, const FVector2D& ToM)
{
	auto Blocked = [&L](const FVector2D& P)
	{
		const FIntPoint C = CellAtM(L, P);
		return InLayout(L, C) && !IsWalkable(CellAt(L, C.X, C.Y));
	};
	if (!Blocked(ToM) || Blocked(FromM))
	{
		return ToM;	// 壁の中から出る動きは止めない（閉じ込めない）
	}
	const FVector2D OnlyX(ToM.X, FromM.Y);
	if (!Blocked(OnlyX))
	{
		return OnlyX;
	}
	const FVector2D OnlyY(FromM.X, ToM.Y);
	if (!Blocked(OnlyY))
	{
		return OnlyY;
	}
	return FromM;
}

FString EvsDungeon::Hash(const FEvsDungeonLayout& Layout)
{
	FString Text = FString::Printf(TEXT("D|%s|%d|%d|%lld|%lld|%lld|%d|%d\n"), *Layout.Id, Layout.Width, Layout.Height,
		FMath::RoundToInt64(Layout.CellM * 1000.0), FMath::RoundToInt64(Layout.OriginM.X * 1000.0), FMath::RoundToInt64(Layout.OriginM.Y * 1000.0),
		Layout.Seed, Layout.GeneratorVersion);
	for (const FString& Row : Layout.Rows)
	{
		Text += Row + TEXT("\n");
	}
	FTCHARToUTF8 Utf8(*Text);
	return FMD5::HashBytes(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
}

bool EvsDungeon::ToJson(const FEvsDungeonLayout& Layout, FString& OutJson)
{
	return FJsonObjectConverter::UStructToJsonObjectString(Layout, OutJson);
}

bool EvsDungeon::FromJson(const FString& Json, FEvsDungeonLayout& OutLayout, FString& OutError)
{
	OutLayout = FEvsDungeonLayout();
	if (!FJsonObjectConverter::JsonObjectStringToUStruct(Json, &OutLayout, 0, 0))
	{
		OutError = TEXT("ダンジョンのデータを JSON として読めません");
		return false;
	}
	return true;
}

bool EvsDungeon::GenerateChecked(TFunctionRef<bool(int32 Seed, FEvsDungeonLayout& Out)> Generate, int32 StartSeed, int32 MaxTries,
	FEvsDungeonLayout& OutLayout, int32& OutTries, TArray<FString>& OutErrors)
{
	OutTries = 0;
	OutErrors.Reset();
	for (int32 Try = 0; Try < MaxTries; ++Try)
	{
		const int32 Seed = StartSeed + Try;
		FEvsDungeonLayout Candidate;
		++OutTries;
		if (!Generate(Seed, Candidate))
		{
			OutErrors = { FString::Printf(TEXT("種 %d：作れませんでした（矛盾で止まった）"), Seed) };
			continue;
		}
		Candidate.Seed = Seed;
		const FCheck Result = Check(Candidate);
		if (Result.bOk)
		{
			OutLayout = MoveTemp(Candidate);
			OutErrors.Reset();
			return true;
		}
		OutErrors = Result.Errors;
	}
	return false;
}
