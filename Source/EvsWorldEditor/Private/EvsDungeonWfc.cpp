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

	enum class EKind : uint8 { Corridor, Room };	// 通路の開き方 0 は岩

	struct FModule
	{
		EKind Kind = EKind::Corridor;
		int32 Mask = 0;
	};

	// WFC は部品を物の場所（SoftObjectPath）で区別するので、部品ごとに別の名前を付ける（読み込みはしない）。
	FWaveFunctionCollapseOption OptionFor(const FModule& M)
	{
		const FString Name = FString::Printf(TEXT("EvsDungeon%s%02d"), M.Kind == EKind::Room ? TEXT("Room") : TEXT("Corridor"), M.Mask);
		return FWaveFunctionCollapseOption(FString::Printf(TEXT("/Game/Evs/DungeonWfc/%s.%s"), *Name, *Name));
	}

	TArray<FModule> AllModules()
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
		return Modules;
	}

	bool ModuleOf(const FWaveFunctionCollapseOption& Option, FModule& Out)
	{
		for (const FModule& M : AllModules())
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
		const TArray<FModule> Modules = AllModules();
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
			Entry.Weight = A.Kind == EKind::Room ? P.RoomWeight / 15.0f : A.Mask == 0 ? P.RockWeight : P.CorridorWeight / 15.0f;
			Model->Constraints.Add(OptionFor(A), Entry);
		}
		return Model;
	}

	// 部品 1 つを 4×4 マスへ書く（左上 = Origin）。東と南の 1 列は部品の境の壁で、開いた辺だけ戸口・道を通す。
	void WriteModule(TArray<FString>& Rows, const FIntPoint& Origin, const FModule& M)
	{
		const auto Put = [&Rows, &Origin](int32 X, int32 Y, TCHAR C) { Rows[Origin.Y + Y][Origin.X + X] = C; };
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
	if (P.ModulesX < 2 || P.ModulesY < 2 || P.EntranceModuleX < 0 || P.EntranceModuleX >= P.ModulesX)
	{
		OutError = TEXT("部品の数は東西・南北とも 2 以上、入口の部品は南の列の中");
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
	FRestoreWfc Restore(Wfc);
	TStrongObjectPtr<UWaveFunctionCollapseModel> Model(BuildModel(P));
	Wfc->WFCModel = Model.Get();
	Wfc->Resolution = FIntVector(GridX, GridY, 1);
	Wfc->OriginLocation = FVector::ZeroVector;
	Wfc->Orientation = FRotator::ZeroRotator;
	Wfc->bUseEmptyBorder = false;
	Wfc->StarterOptions.Reset();
	const FIntPoint EntranceRing(P.EntranceModuleX + 1, GridY - 1);
	for (int32 Y = 0; Y < GridY; ++Y)
	{
		for (int32 X = 0; X < GridX; ++X)
		{
			if (X == 0 || Y == 0 || X == GridX - 1 || Y == GridY - 1)
			{
				const FModule Pinned = FIntPoint(X, Y) == EntranceRing ? FModule{ EKind::Corridor, SideN } : FModule{ EKind::Corridor, 0 };
				Wfc->StarterOptions.Add(FIntVector(X, Y, 0), OptionFor(Pinned));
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
		bSolved = Tiles.Num() == GridX * GridY && Wfc->ObservationPropagation(Tiles, Remaining, Queue, Seed);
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
	L.GeneratorVersion = GeneratorVersion;
	L.Rows.Init(FString::ChrN(L.Width, EvsDungeon::Wall), L.Height);
	for (int32 My = 0; My < P.ModulesY; ++My)
	{
		for (int32 Mx = 0; Mx < P.ModulesX; ++Mx)
		{
			const FWaveFunctionCollapseTile& Tile = Tiles[(My + 1) * GridX + (Mx + 1)];	// WFC の並びは X が速く回る
			FModule M;
			if (Tile.RemainingOptions.Num() != 1 || !ModuleOf(Tile.RemainingOptions[0], M))
			{
				OutError = FString::Printf(TEXT("種 %d：部品 (%d, %d) が 1 つに決まっていません"), Seed, Mx, My);
				return false;
			}
			WriteModule(L.Rows, FIntPoint(1 + ModuleCells * Mx, 1 + ModuleCells * My), M);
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
	const TSet<FIntPoint> Reached = EvsDungeon::Reachable(L, EntranceCell);
	for (int32 Y = 0; Y < L.Height; ++Y)
	{
		for (int32 X = 0; X < L.Width; ++X)
		{
			if (!Reached.Contains(FIntPoint(X, Y)))
			{
				L.Rows[Y][X] = EvsDungeon::Wall;
			}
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
