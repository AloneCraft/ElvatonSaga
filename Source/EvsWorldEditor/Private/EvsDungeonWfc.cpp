#include "EvsDungeonWfc.h"
#include "Editor.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "WaveFunctionCollapseModel.h"
#include "WaveFunctionCollapseSubsystem.h"

namespace
{
	// 辺の印（ビット）。北 = 行が小さい側、東 = 列が大きい側。
	constexpr int32 SideN = 1;
	constexpr int32 SideE = 2;
	constexpr int32 SideS = 4;
	constexpr int32 SideW = 8;
	constexpr int32 AllSides = SideN | SideE | SideS | SideW;

	enum class EKind : uint8 { Corridor, Room, StairLow, StairHigh };	// 通路の開き方 0 は岩。階段は下の階（Low）と上の階（High）で 1 組

	struct FModule
	{
		EKind Kind = EKind::Corridor;
		int32 Mask = 0;
		int32 Dir = 0;	// 階段の上る向き（EvsDungeon::StairStep）
	};

	// 向きの辺（0 北・1 東・2 南・3 西）。
	int32 SideOf(int32 Dir)
	{
		constexpr int32 Sides[] = { SideN, SideE, SideS, SideW };
		return Sides[Dir & 3];
	}

	// WFC は部品を物の場所（SoftObjectPath）で区別するので、部品ごとに別の名前を付ける（読み込みはしない）。
	FWaveFunctionCollapseOption OptionFor(const FModule& M)
	{
		if (M.Kind == EKind::StairLow || M.Kind == EKind::StairHigh)
		{
			const FString Stair = FString::Printf(TEXT("EvsDungeonStair%s%d"), M.Kind == EKind::StairLow ? TEXT("Low") : TEXT("High"), M.Dir);
			return FWaveFunctionCollapseOption(FString::Printf(TEXT("/Game/Evs/DungeonWfc/%s.%s"), *Stair, *Stair));
		}
		const FString Name = FString::Printf(TEXT("EvsDungeon%s%02d"), M.Kind == EKind::Room ? TEXT("Room") : TEXT("Corridor"), M.Mask);
		return FWaveFunctionCollapseOption(FString::Printf(TEXT("/Game/Evs/DungeonWfc/%s.%s"), *Name, *Name));
	}

	TArray<FModule> AllModules(int32 Floors)
	{
		TArray<FModule> Modules;
		for (int32 Mask = 0; Mask <= AllSides; ++Mask)
		{
			Modules.Add({ EKind::Corridor, Mask });
		}
		for (int32 Mask = 1; Mask <= AllSides; ++Mask)	// 閉じた部屋（開き方 0）は届かないので作らない
		{
			Modules.Add({ EKind::Room, Mask });
		}
		for (int32 Dir = 0; Floors > 1 && Dir < 4; ++Dir)
		{
			Modules.Add({ EKind::StairLow, SideOf(Dir + 2), Dir });	// 乗り口は、上る向きの反対側
			Modules.Add({ EKind::StairHigh, SideOf(Dir), Dir });	// 降り口は、上る向きの先
		}
		return Modules;
	}

	bool ModuleOf(const FWaveFunctionCollapseOption& Option, int32 Floors, FModule& Out)
	{
		for (const FModule& M : AllModules(Floors))
		{
			if (Option == OptionFor(M))
			{
				Out = M;
				return true;
			}
		}
		return false;
	}

	// 隣（WFC の向き）を見るときの、自分の辺と相手の辺。WFC の X+ は東（列 +1）、Y+ は南（行 +1）。
	struct FSidePair
	{
		EWaveFunctionCollapseAdjacency Adjacency;
		int32 Mine;
		int32 Theirs;
	};
	const FSidePair SidePairs[] = {
		{ EWaveFunctionCollapseAdjacency::Front, SideE, SideW },
		{ EWaveFunctionCollapseAdjacency::Back, SideW, SideE },
		{ EWaveFunctionCollapseAdjacency::Right, SideS, SideN },
		{ EWaveFunctionCollapseAdjacency::Left, SideN, SideS },
	};

	UWaveFunctionCollapseModel* BuildModel(const EvsDungeonWfc::FParams& P)
	{
		UWaveFunctionCollapseModel* Model = NewObject<UWaveFunctionCollapseModel>(GetTransientPackage());
		Model->TileSize = EvsDungeonWfc::ModuleCells * P.CellM * 100.0;
		const TArray<FModule> Modules = AllModules(P.Floors);
		for (const FModule& A : Modules)
		{
			FWaveFunctionCollapseAdjacencyToOptionsMap Entry;
			for (const FSidePair& Pair : SidePairs)
			{
				FWaveFunctionCollapseOptions Allowed;
				for (const FModule& B : Modules)
				{
					if (((A.Mask & Pair.Mine) != 0) == ((B.Mask & Pair.Theirs) != 0))
					{
						Allowed.Options.Add(OptionFor(B));
					}
				}
				Entry.AdjacencyToOptionsMap.Add(Pair.Adjacency, Allowed);
			}
			if (P.Floors > 1)
			{
				// 上下の決まり：階段の下と上は、同じ向きの 1 組だけが重なる。ほかの部品の上下には、階段の片割れが来ない。
				FWaveFunctionCollapseOptions Above;
				FWaveFunctionCollapseOptions Below;
				for (const FModule& B : Modules)
				{
					const bool bPairUp = A.Kind == EKind::StairLow && B.Kind == EKind::StairHigh && A.Dir == B.Dir;
					const bool bPairDown = A.Kind == EKind::StairHigh && B.Kind == EKind::StairLow && A.Dir == B.Dir;
					if (bPairUp || (A.Kind != EKind::StairLow && B.Kind != EKind::StairHigh))
					{
						Above.Options.Add(OptionFor(B));
					}
					if (bPairDown || (A.Kind != EKind::StairHigh && B.Kind != EKind::StairLow))
					{
						Below.Options.Add(OptionFor(B));
					}
				}
				Entry.AdjacencyToOptionsMap.Add(EWaveFunctionCollapseAdjacency::Up, Above);
				Entry.AdjacencyToOptionsMap.Add(EWaveFunctionCollapseAdjacency::Down, Below);
			}
			Entry.Weight = A.Kind == EKind::StairLow || A.Kind == EKind::StairHigh ? P.StairWeight / 4.0f : A.Kind == EKind::Room ? P.RoomWeight / 15.0f : A.Mask == 0 ? P.RockWeight : P.CorridorWeight / 15.0f;
			Model->Constraints.Add(OptionFor(A), Entry);
		}
		return Model;
	}

	// 階段の部品の中の、下端のマス。上る向きの先と手前が、部品の辺のまん中の列・行（1）にそろう。
	FIntPoint StairLowCell(int32 Dir)
	{
		constexpr int32 Forward = 1;
		constexpr int32 Backward = 2;
		return FIntPoint(Dir == 3 ? Backward : Forward, Dir == 0 ? Backward : Forward);
	}

	// 部品 1 つを 4×4 マスへ書く（左上 = Origin）。東と南の 1 列は部品の境の壁で、開いた辺だけ戸口・道を通す。
	void WriteModule(TArray<FString>& Rows, const FIntPoint& Origin, const FModule& M)
	{
		const auto Put = [&Rows, &Origin](int32 X, int32 Y, TCHAR C) { Rows[Origin.Y + Y][Origin.X + X] = C; };
		if (M.Kind == EKind::StairLow || M.Kind == EKind::StairHigh)
		{
			const FIntPoint Step = EvsDungeon::StairStep(M.Dir);
			const FIntPoint Low = StairLowCell(M.Dir);
			for (int32 I = 0; I < EvsDungeon::StairCells; ++I)
			{
				Put(Low.X + Step.X * I, Low.Y + Step.Y * I, M.Kind == EKind::StairLow ? EvsDungeon::StairUp : EvsDungeon::StairVoid);
			}
			const FIntPoint Door = M.Kind == EKind::StairLow ? Low - Step : Low + Step * EvsDungeon::StairCells;	// 乗り口か降り口
			Put(Door.X, Door.Y, EvsDungeon::Corridor);
			return;
		}
		if (M.Kind == EKind::Room)
		{
			for (int32 Y = 0; Y < 3; ++Y)
			{
				for (int32 X = 0; X < 3; ++X)
				{
					Put(X, Y, EvsDungeon::Room);
				}
			}
			if (M.Mask & SideE) { Put(3, 1, EvsDungeon::Corridor); }
			if (M.Mask & SideS) { Put(1, 3, EvsDungeon::Corridor); }
			return;	// 北と西の戸口は、隣の部品の東・南の列にある
		}
		if (M.Mask == 0)
		{
			return;	// 岩
		}
		Put(1, 1, EvsDungeon::Corridor);
		if (M.Mask & SideN) { Put(1, 0, EvsDungeon::Corridor); }
		if (M.Mask & SideW) { Put(0, 1, EvsDungeon::Corridor); }
		if (M.Mask & SideE) { Put(2, 1, EvsDungeon::Corridor); Put(3, 1, EvsDungeon::Corridor); }
		if (M.Mask & SideS) { Put(1, 2, EvsDungeon::Corridor); Put(1, 3, EvsDungeon::Corridor); }
	}

	// WFC の設定は 1 つの仕組み（エディターの部品）が持つので、使ったあと元へ戻す。
	struct FRestoreWfc
	{
		UWaveFunctionCollapseSubsystem* Wfc;
		TObjectPtr<UWaveFunctionCollapseModel> Model;
		FIntVector Resolution;
		FVector Origin;
		FRotator Orientation;
		bool bEmptyBorder;
		TMap<FIntVector, FWaveFunctionCollapseOption> Starters;

		explicit FRestoreWfc(UWaveFunctionCollapseSubsystem* InWfc)
			: Wfc(InWfc), Model(InWfc->WFCModel), Resolution(InWfc->Resolution), Origin(InWfc->OriginLocation),
			  Orientation(InWfc->Orientation), bEmptyBorder(InWfc->bUseEmptyBorder), Starters(InWfc->StarterOptions)
		{
		}
		~FRestoreWfc()
		{
			Wfc->WFCModel = Model;
			Wfc->Resolution = Resolution;
			Wfc->OriginLocation = Origin;
			Wfc->Orientation = Orientation;
			Wfc->bUseEmptyBorder = bEmptyBorder;
			Wfc->StarterOptions = Starters;
		}
	};
}

bool EvsDungeonWfc::SolveOnce(const FParams& P, int32 Seed, FEvsDungeonLayout& OutLayout, FString& OutError)
{
	if (P.ModulesX < 2 || P.ModulesY < 2 || P.EntranceModuleX < 0 || P.EntranceModuleX >= P.ModulesX || P.Floors < 1)
	{
		OutError = TEXT("部品の数は東西・南北とも 2 以上、入口の部品は南の列の中、階は 1 以上");
		return false;
	}
	UWaveFunctionCollapseSubsystem* Wfc = GEditor ? GEditor->GetEditorSubsystem<UWaveFunctionCollapseSubsystem>() : nullptr;
	if (!Wfc)
	{
		OutError = TEXT("WFC の仕組み（WaveFunctionCollapse プラグイン）がありません");
		return false;
	}
	const int32 GridX = P.ModulesX + 2;	// 外周の 1 周を足した WFC の大きさ
	const int32 GridY = P.ModulesY + 2;
	// 2 階以上なら、いちばん下といちばん上に岩だけの層を足す（階段が、無い階へ抜けない）。
	const int32 GridZ = P.Floors > 1 ? P.Floors + 2 : 1;
	const int32 FirstZ = P.Floors > 1 ? 1 : 0;	// 1 階のある層
	FRestoreWfc Restore(Wfc);
	TStrongObjectPtr<UWaveFunctionCollapseModel> Model(BuildModel(P));
	Wfc->WFCModel = Model.Get();
	Wfc->Resolution = FIntVector(GridX, GridY, GridZ);
	Wfc->OriginLocation = FVector::ZeroVector;
	Wfc->Orientation = FRotator::ZeroRotator;
	Wfc->bUseEmptyBorder = false;
	Wfc->StarterOptions.Reset();
	const FIntPoint EntranceRing(P.EntranceModuleX + 1, GridY - 1);
	for (int32 Z = 0; Z < GridZ; ++Z)
	{
		const bool bRockLayer = Z < FirstZ || Z >= FirstZ + P.Floors;
		for (int32 Y = 0; Y < GridY; ++Y)
		{
			for (int32 X = 0; X < GridX; ++X)
			{
				if (bRockLayer || X == 0 || Y == 0 || X == GridX - 1 || Y == GridY - 1)
				{
					const FModule Pinned = Z == FirstZ && FIntPoint(X, Y) == EntranceRing ? FModule{ EKind::Corridor, SideN } : FModule{ EKind::Corridor, 0 };
					Wfc->StarterOptions.Add(FIntVector(X, Y, Z), OptionFor(Pinned));
				}
			}
		}
	}

	TArray<FWaveFunctionCollapseTile> Tiles;
	TArray<int32> Remaining;
	TMap<int32, FWaveFunctionCollapseQueueElement> Queue;
	bool bSolved = false;
	{
		// WFC は行き詰まるとエラーを記録するが、ここでは種を変えて作り直す普通の道すじなので、解く間だけ WFC の記録を止める。
		// 行き詰まったことは、下の OutError（呼んだ側が受け取る）で知らせる。
		const ELogVerbosity::Type Before = LogWFC.GetVerbosity();
		LogWFC.SetVerbosity(ELogVerbosity::Fatal);
		Wfc->InitializeWFC(Tiles, Remaining);
		bSolved = Tiles.Num() == GridX * GridY * GridZ && Wfc->ObservationPropagation(Tiles, Remaining, Queue, Seed);
		LogWFC.SetVerbosity(Before);
	}
	if (!bSolved)
	{
		OutError = FString::Printf(TEXT("種 %d：WFC が行き詰まりました"), Seed);
		return false;
	}

	// 並びのマス目へ写す。西の 1 列と北の 1 行は外の壁、部品 (mx, my) は 1＋4×mx 列・1＋4×my 行から。
	FEvsDungeonLayout L;
	L.Id = P.Id;
	L.Width = ModuleCells * P.ModulesX + 1;
	L.Height = ModuleCells * P.ModulesY + 1;
	L.CellM = P.CellM;
	L.OriginM = P.OriginM;
	L.Seed = Seed;
	L.GeneratorVersion = P.Floors > 1 ? GeneratorVersion2 : GeneratorVersion;
	L.Rows.Init(FString::ChrN(L.Width, EvsDungeon::Wall), L.Height);
	L.UpperFloors.SetNum(P.Floors - 1);
	for (int32 Floor = 0; Floor < P.Floors; ++Floor)
	{
		if (Floor > 0)
		{
			L.UpperFloors[Floor - 1].Rows.Init(FString::ChrN(L.Width, EvsDungeon::Wall), L.Height);
		}
		TArray<FString>& Rows = Floor == 0 ? L.Rows : L.UpperFloors[Floor - 1].Rows;
		for (int32 My = 0; My < P.ModulesY; ++My)
		{
			for (int32 Mx = 0; Mx < P.ModulesX; ++Mx)
			{
				const FWaveFunctionCollapseTile& Tile = Tiles[((FirstZ + Floor) * GridY + My + 1) * GridX + (Mx + 1)];	// WFC の並びは X が速く回り、次が Y、次が Z
				FModule M;
				if (Tile.RemainingOptions.Num() != 1 || !ModuleOf(Tile.RemainingOptions[0], P.Floors, M))
				{
					OutError = FString::Printf(TEXT("種 %d：部品 (%d, %d) が 1 つに決まっていません"), Seed, Mx, My);
					return false;
				}
				const FIntPoint Origin(1 + ModuleCells * Mx, 1 + ModuleCells * My);
				WriteModule(Rows, Origin, M);
				if (M.Kind == EKind::StairLow)
				{
					const FIntPoint Low = Origin + StairLowCell(M.Dir);
					FEvsDungeonStair Stair;
					Stair.Floor = Floor;
					Stair.Col = Low.X;
					Stair.Row = Low.Y;
					Stair.Dir = M.Dir;
					L.Stairs.Add(Stair);
				}
			}
		}
	}
	const FIntPoint EntranceCell(1 + ModuleCells * P.EntranceModuleX + 1, L.Height - 1);
	if (L.Rows[EntranceCell.Y][EntranceCell.X] != EvsDungeon::Corridor)
	{
		OutError = FString::Printf(TEXT("種 %d：入口の部品が南へ開いていません"), Seed);
		return false;
	}
	L.Rows[EntranceCell.Y][EntranceCell.X] = EvsDungeon::Entrance;

	// 入口から届かない床は壁で埋める（宝箱や敵を置けない場所を残さない）。
	const TSet<FIntVector> Reached = EvsDungeon::ReachableAll(L, FIntVector(EntranceCell.X, EntranceCell.Y, 0));
	TSet<FIntVector> Voids;	// 残す階段の真上の吹き抜け
	L.Stairs.RemoveAll([&Reached](const FEvsDungeonStair& S) { return !Reached.Contains(FIntVector(S.Col, S.Row, S.Floor)); });
	for (const FEvsDungeonStair& S : L.Stairs)
	{
		const FIntPoint Step = EvsDungeon::StairStep(S.Dir);
		Voids.Add(FIntVector(S.Col, S.Row, S.Floor + 1));
		Voids.Add(FIntVector(S.Col + Step.X, S.Row + Step.Y, S.Floor + 1));
	}
	for (int32 Floor = 0; Floor < P.Floors; ++Floor)
	{
		TArray<FString>& Rows = Floor == 0 ? L.Rows : L.UpperFloors[Floor - 1].Rows;
		for (int32 Y = 0; Y < L.Height; ++Y)
		{
			for (int32 X = 0; X < L.Width; ++X)
			{
				const FIntVector Node(X, Y, Floor);
				if (!Reached.Contains(Node) && !Voids.Contains(Node))
				{
					Rows[Y][X] = EvsDungeon::Wall;
				}
			}
		}
		if (Floor > 0 && !L.Stairs.ContainsByPredicate([Floor](const FEvsDungeonStair& S) { return S.Floor == Floor - 1; }))
		{
			OutError = FString::Printf(TEXT("種 %d：%d 階へ上る階段がありません"), Seed, Floor + 1);
			return false;
		}
	}

	// 出口：入口から歩いていちばん遠い部屋のまん中（同じ距離なら、置ける場所の一覧で先の部屋）。
	const TArray<EvsDungeon::FSpot> Spots = EvsDungeon::Spots(L);
	if (Spots.Num() < P.MinRooms)
	{
		OutError = FString::Printf(TEXT("種 %d：入口から届く部屋が %d（%d 以上）"), Seed, Spots.Num(), P.MinRooms);
		return false;
	}
	const EvsDungeon::FSpot* Far = &Spots[0];
	for (const EvsDungeon::FSpot& S : Spots)
	{
		Far = S.Distance > Far->Distance ? &S : Far;
	}
	L.Rows[Far->Center.Y][Far->Center.X] = EvsDungeon::Exit;
	OutLayout = MoveTemp(L);
	return true;
}

bool EvsDungeonWfc::Generate(const FParams& P, int32 StartSeed, int32 MaxTries, FEvsDungeonLayout& OutLayout, int32& OutTries, TArray<FString>& OutErrors)
{
	FString LastSolveError;
	const bool bOk = EvsDungeon::GenerateChecked([&](int32 Seed, FEvsDungeonLayout& Out)
	{
		return SolveOnce(P, Seed, Out, LastSolveError);
	}, StartSeed, MaxTries, OutLayout, OutTries, OutErrors);
	if (!bOk && !LastSolveError.IsEmpty() && OutErrors.Num() == 1 && OutErrors[0].Contains(TEXT("作れませんでした")))
	{
		OutErrors = { LastSolveError };
	}
	return bOk;
}
