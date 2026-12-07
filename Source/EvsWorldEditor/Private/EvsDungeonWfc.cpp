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

	// 部品の重み：壁 0.30、四方が開いた部屋の床 0.22、残りの 14 種（通路・角・行き止まり・T 字）で 0.48 を分ける。
	constexpr float WallWeight = 0.30f;
	constexpr float RoomWeight = 0.22f;
	constexpr float OtherWeightSum = 0.48f;

	// 部品は 8m のマス 1 つ。WFC は部品を物の場所（SoftObjectPath）で区別するので、開いた辺の組ごとに別の名前を付ける（読み込みはしない）。
	FWaveFunctionCollapseOption OptionFor(int32 Mask)
	{
		const FString Name = FString::Printf(TEXT("EvsDungeonCell%02d"), Mask);
		return FWaveFunctionCollapseOption(FString::Printf(TEXT("/Game/Evs/DungeonWfc/%s.%s"), *Name, *Name));
	}

	int32 MaskOf(const FWaveFunctionCollapseOption& Option)
	{
		for (int32 Mask = 0; Mask <= AllSides; ++Mask)
		{
			if (Option == OptionFor(Mask))
			{
				return Mask;
			}
		}
		return INDEX_NONE;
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

	// 隣り合ってよいか：向き合う辺の開き方が同じで、歩けるマスどうしは閉じた辺で接しない。
	bool CanTouch(int32 A, int32 B, const FSidePair& Pair)
	{
		const bool OpenA = (A & Pair.Mine) != 0;
		const bool OpenB = (B & Pair.Theirs) != 0;
		if (OpenA != OpenB)
		{
			return false;
		}
		return OpenA || A == 0 || B == 0;
	}

	UWaveFunctionCollapseModel* BuildModel()
	{
		UWaveFunctionCollapseModel* Model = NewObject<UWaveFunctionCollapseModel>(GetTransientPackage());
		Model->TileSize = 800.0f;
		for (int32 A = 0; A <= AllSides; ++A)
		{
			FWaveFunctionCollapseAdjacencyToOptionsMap Entry;
			for (const FSidePair& Pair : SidePairs)
			{
				FWaveFunctionCollapseOptions Allowed;
				for (int32 B = 0; B <= AllSides; ++B)
				{
					if (CanTouch(A, B, Pair))
					{
						Allowed.Options.Add(OptionFor(B));
					}
				}
				Entry.AdjacencyToOptionsMap.Add(Pair.Adjacency, Allowed);
			}
			Entry.Weight = A == 0 ? WallWeight : A == AllSides ? RoomWeight : OtherWeightSum / 14.0f;
			Model->Constraints.Add(OptionFor(A), Entry);
		}
		return Model;
	}

	bool OnBorder(const EvsDungeonWfc::FParams& P, const FIntPoint& C)
	{
		return C.X == 0 || C.Y == 0 || C.X == P.Width - 1 || C.Y == P.Height - 1;
	}

	// 固定するマスの開いた辺：外周の壁へ向く辺は閉じ、内側へ向く辺は開く。
	int32 PinnedMask(const EvsDungeonWfc::FParams& P, const FIntPoint& C)
	{
		int32 Mask = 0;
		const auto Inner = [&P](const FIntPoint& N) { return N.X > 0 && N.Y > 0 && N.X < P.Width - 1 && N.Y < P.Height - 1; };
		Mask |= Inner(C + FIntPoint(0, -1)) ? SideN : 0;
		Mask |= Inner(C + FIntPoint(1, 0)) ? SideE : 0;
		Mask |= Inner(C + FIntPoint(0, 1)) ? SideS : 0;
		Mask |= Inner(C + FIntPoint(-1, 0)) ? SideW : 0;
		return Mask;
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
	if (P.Width < 5 || P.Height < 5)
	{
		OutError = TEXT("ダンジョンの大きさは 5 マス以上");
		return false;
	}
	if (!OnBorder(P, P.Entrance) || PinnedMask(P, P.Entrance) == 0)
	{
		OutError = TEXT("入口は外の縁の、角でないマス");
		return false;
	}
	if (OnBorder(P, P.Exit) || P.Exit.X >= P.Width || P.Exit.Y >= P.Height)
	{
		OutError = TEXT("出口は内側のマス");
		return false;
	}
	UWaveFunctionCollapseSubsystem* Wfc = GEditor ? GEditor->GetEditorSubsystem<UWaveFunctionCollapseSubsystem>() : nullptr;
	if (!Wfc)
	{
		OutError = TEXT("WFC の仕組み（WaveFunctionCollapse プラグイン）がありません");
		return false;
	}
	FRestoreWfc Restore(Wfc);
	TStrongObjectPtr<UWaveFunctionCollapseModel> Model(BuildModel());
	Wfc->WFCModel = Model.Get();
	Wfc->Resolution = FIntVector(P.Width, P.Height, 1);
	Wfc->OriginLocation = FVector::ZeroVector;
	Wfc->Orientation = FRotator::ZeroRotator;
	Wfc->bUseEmptyBorder = false;
	Wfc->StarterOptions.Reset();
	for (int32 Y = 0; Y < P.Height; ++Y)
	{
		for (int32 X = 0; X < P.Width; ++X)
		{
			if (OnBorder(P, FIntPoint(X, Y)) && FIntPoint(X, Y) != P.Entrance)
			{
				Wfc->StarterOptions.Add(FIntVector(X, Y, 0), OptionFor(0));
			}
		}
	}
	Wfc->StarterOptions.Add(FIntVector(P.Entrance.X, P.Entrance.Y, 0), OptionFor(PinnedMask(P, P.Entrance)));
	Wfc->StarterOptions.Add(FIntVector(P.Exit.X, P.Exit.Y, 0), OptionFor(PinnedMask(P, P.Exit)));

	TArray<FWaveFunctionCollapseTile> Tiles;
	TArray<int32> Remaining;
	TMap<int32, FWaveFunctionCollapseQueueElement> Queue;
	Wfc->InitializeWFC(Tiles, Remaining);
	if (Tiles.Num() != P.Width * P.Height || !Wfc->ObservationPropagation(Tiles, Remaining, Queue, Seed))
	{
		OutError = FString::Printf(TEXT("種 %d：WFC が矛盾で止まりました"), Seed);
		return false;
	}

	OutLayout = FEvsDungeonLayout();
	OutLayout.Id = P.Id;
	OutLayout.Width = P.Width;
	OutLayout.Height = P.Height;
	OutLayout.CellM = P.CellM;
	OutLayout.OriginM = P.OriginM;
	OutLayout.Seed = Seed;
	OutLayout.GeneratorVersion = GeneratorVersion;
	for (int32 Y = 0; Y < P.Height; ++Y)
	{
		FString Row;
		for (int32 X = 0; X < P.Width; ++X)
		{
			const FWaveFunctionCollapseTile& Tile = Tiles[Y * P.Width + X];	// WFC の並びは X が速く回る
			const int32 Mask = Tile.RemainingOptions.Num() == 1 ? MaskOf(Tile.RemainingOptions[0]) : INDEX_NONE;
			if (Mask == INDEX_NONE)
			{
				OutError = FString::Printf(TEXT("種 %d：(%d, %d) の部品が 1 つに決まっていません"), Seed, X, Y);
				return false;
			}
			const FIntPoint C(X, Y);
			Row.AppendChar(C == P.Entrance ? EvsDungeon::Entrance : C == P.Exit ? EvsDungeon::Exit
				: Mask == 0 ? EvsDungeon::Wall : Mask == AllSides ? EvsDungeon::Room : EvsDungeon::Corridor);
		}
		OutLayout.Rows.Add(MoveTemp(Row));
	}
	return true;
}

bool EvsDungeonWfc::Generate(const FParams& P, int32 StartSeed, int32 MaxTries, FEvsDungeonLayout& OutLayout, int32& OutTries, TArray<FString>& OutErrors)
{
	FString LastSolveError;
	const bool bOk = EvsDungeon::GenerateChecked([&](int32 Seed, FEvsDungeonLayout& Out)
	{
		return SolveOnce(P, Seed, Out, LastSolveError);
	}, StartSeed, MaxTries, OutLayout, OutTries, OutErrors);
	if (!bOk && !LastSolveError.IsEmpty() && OutErrors.Num() == 1 && OutErrors[0].Contains(TEXT("矛盾")))
	{
		OutErrors = { LastSolveError };
	}
	return bOk;
}
