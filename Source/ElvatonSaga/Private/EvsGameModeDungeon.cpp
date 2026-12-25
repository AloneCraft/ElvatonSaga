// ゲームモード：ダンジョン・仕掛け・特別な地形。
#include "EvsGameFrameworkInternal.h"
#include "EvsThroughWall.h"

using namespace EvsGameInternal;

double AEvsGameMode::DungeonBaseZCm(const FEvsDungeonLayout& Layout) const
{
	const UEvsGroundSubsystem* Ground = GetWorld() ? GetWorld()->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	const TArray<FIntPoint> In = EvsDungeon::FindCells(Layout, EvsDungeon::Entrance);
	if (!Ground || !Ground->HasTerrain() || In.Num() == 0)
	{
		return 0.0;
	}
	const FVector2D InCm = EvsDungeon::CellCenterM(Layout, In[0]) * 100.0;
	return Ground->GetGroundZ(InCm.X, InCm.Y);
}

void AEvsGameMode::PublishDungeonLayouts()
{
	TArray<double> BaseZ;
	for (const FEvsDungeonLayout& Layout : PlacedLayouts)
	{
		BaseZ.Add(EvsDungeon::FloorCount(Layout) > 1 ? DungeonBaseZCm(Layout) : 0.0);
	}
	if (UEvsUnitSubsystem* DungeonUnits = GetWorld()->GetSubsystem<UEvsUnitSubsystem>())
	{
		DungeonUnits->SetDungeons(PlacedLayouts, BaseZ);
	}
	if (UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>())
	{
		Ground->SetFloorDungeons(PlacedLayouts, BaseZ);
	}
}

void AEvsGameMode::SpawnDungeons()
{
	UWorld* World = GetWorld();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	if (!Master)
	{
		return;
	}
	const FEvsMasterData& Data = Master->Get();
	const auto GroundZ = [Ground](double XCm, double YCm) { return Ground && Ground->HasTerrain() ? Ground->GetGroundZ(XCm, YCm) : 0.0; };
	TArray<FEvsDungeonLayout> Placed;
	for (int32 Index = 0; Index < Data.Scenario.Dungeons.Num() && Index < Data.Dungeons.Num(); ++Index)
	{
		const FEvsScenarioDungeonDef& Def = Data.Scenario.Dungeons[Index];
		FEvsDungeonLayout Layout = Data.Dungeons[Index];
		if (!EvsDungeon::PlaceEntranceAt(Layout, ScenarioOrigin + Def.Entrance))
		{
			continue;	// 読み込みの確かめで入口の無い並びは断っている
		}
		if (AEvsDungeonActor* Actor = World->SpawnActor<AEvsDungeonActor>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			Actor->Build(Layout, GroundZ);
			DungeonActors.Add(Actor);
		}
		Placed.Add(Layout);
		// 輪・ステップの範囲は並び全体の長方形（円だと角の外まで中になる）。
		EvsTravel::FDungeonSite Site;
		Site.Id = Def.Id;
		Site.Center = EvsDungeon::BoundsCenterM(Layout);
		Site.HalfSizeM = EvsDungeon::BoundsHalfSizeM(Layout);
		TravelDungeons.Add(Site);
		UE_LOG(LogEvsGame, Display, TEXT("ダンジョン %s を組み立てました：%d×%d マス・種 %d・入口 (%.0f, %.0f) m"),
			*Def.Id.ToString(), Layout.Width, Layout.Height, Layout.Seed, ScenarioOrigin.X + Def.Entrance.X, ScenarioOrigin.Y + Def.Entrance.Y);
	}
	// 世界のダンジョン（DEC-290）。並びは置いた位置のまま持っている。
	LavaBoxesM.Reset();
	HeatBoxesM.Reset();
	HeatFloorPointsM.Reset();
	for (const FEvsWorldDungeon& Dungeon : LevelDungeons)
	{
		if (!EvsDungeon::Check(Dungeon.Layout).bOk)
		{
			UE_LOG(LogEvsGame, Warning, TEXT("世界のダンジョン %s（%s）の並びが成り立たないので、組み立てません"), *Dungeon.Id, *Dungeon.Name);
			continue;
		}
		// 閉じた扉と鍵穴のマスは、壁として組み立てる（DEC-310）。仕掛けが無ければ、並びのまま。
		TMap<FString, FIntPoint>& Rocks = RockAt.FindOrAdd(Dungeon.Id);
		Rocks = EvsDungeonGimmick::InitialRocks(Dungeon.Gimmicks);
		// 説明書の地形（DEC-327）：地底湖のマスは歩くときは壁、溶岩のマスは床のまま（被害は UpdateSpecialTerrain）。
		const TArray<FIntPoint> LakeCells = Data.DungeonLake.FindRef(Dungeon.Key);
		const TArray<FIntPoint> LavaCells = Data.DungeonLava.FindRef(Dungeon.Key);
		const FEvsDungeonLayout PlayLayout = EvsDungeonPlacement::WithLakeWalls(
			EvsDungeonGimmick::RuntimeLayout(Dungeon.Layout, Dungeon.Gimmicks, OpenGimmicks.FindRef(Dungeon.Id), &Rocks), LakeCells);
		for (const FIntPoint& Cell : LavaCells)
		{
			const FVector2D Center = EvsDungeon::CellCenterM(Dungeon.Layout, Cell);
			const FVector2D Half(Dungeon.Layout.CellM * 0.5, Dungeon.Layout.CellM * 0.5);
			LavaBoxesM.Add(FBox2D(Center - Half, Center + Half));
			HeatBoxesM.Add(EvsSpecialTerrain::HeatBoxFor(LavaBoxesM.Last(), Dungeon.Layout.CellM));
		}
		// 試験用：熱だけを受ける歩けるマス（溶岩の隣で、溶岩でない床）の中心。
		for (const FIntPoint& Cell : LavaCells)
		{
			for (const FIntPoint& Step : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
			{
				const FIntPoint Next = Cell + Step;
				if (!LavaCells.Contains(Next) && EvsDungeon::IsWalkable(EvsDungeon::CellAt(PlayLayout, Next.X, Next.Y)))
				{
					HeatFloorPointsM.Add(EvsDungeon::CellCenterM(Dungeon.Layout, Next));
				}
			}
		}
		if (AEvsDungeonActor* Actor = World->SpawnActor<AEvsDungeonActor>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			TArray<FIntPoint> RockCells;
			Rocks.GenerateValueArray(RockCells);
			Actor->SetRockCells(RockCells);
			Actor->SetSpecialCells(LavaCells, LakeCells);
			Actor->SetSecretCells(SyncSecretDoors(Dungeon));
			Actor->Build(PlayLayout, GroundZ);
			GimmickActorIndex.Add(Dungeon.Id, DungeonActors.Num());
			DungeonActors.Add(Actor);
		}
		GimmickPlacedIndex.Add(Dungeon.Id, Placed.Num());
		Placed.Add(PlayLayout);
		EvsTravel::FDungeonSite Site;
		Site.Id = FName(*Dungeon.Id);
		Site.Center = EvsDungeon::BoundsCenterM(Dungeon.Layout);
		Site.HalfSizeM = EvsDungeon::BoundsHalfSizeM(Dungeon.Layout);
		if (Dungeon.bHasExitTo)
		{
			FIntVector ExitNode;
			if (EvsDungeon::FindExit(Dungeon.Layout, ExitNode))
			{
				Site.bHasExitTo = true;
				Site.FloorCount = EvsDungeon::FloorCount(Dungeon.Layout);
				Site.ExitFloorZCm = Site.FloorCount > 1 ? DungeonBaseZCm(Dungeon.Layout) + ExitNode.Z * EvsDungeon::FloorHeightM * 100.0 : 0.0;
				Site.ExitCellM = EvsDungeon::CellCenterM(Dungeon.Layout, FIntPoint(ExitNode.X, ExitNode.Y));
				Site.ExitCellHalfM = Dungeon.Layout.CellM * 0.5;
				Site.ExitToM = FVector2D(Dungeon.ExitToX, Dungeon.ExitToY);
				if (Dungeon.bEnterFromExit)
				{
					FIntVector BackCell;
					if (EvsDungeonPlacement::BackEntranceCell(Dungeon, LavaCells, LakeCells, BackCell))
					{
						Site.bEnterFromExit = true;
						Site.BackEntranceM = EvsDungeon::CellCenterM(Dungeon.Layout, FIntPoint(BackCell.X, BackCell.Y));
					}
					else
					{
						UE_LOG(LogEvsGame, Warning, TEXT("ダンジョン %s（%s）は、出口の隣に立てるマスが無いので、出口の先の口からは入れません"), *Dungeon.Id, *Dungeon.Name);
					}
				}
			}
		}
		TravelDungeons.Add(Site);
	}
	// ダンジョンの中のいずみ（原作の命の泉。DEC-298）：置き方の表で "spring" の付いたダンジョンに、宝箱と群れのいない部屋を 1 つ選んで置く。
	// 並びは置き直さない（置き直すと宝箱の ID が変わり、保存と合わなくなる）。
	if (LevelDungeons.Num() > 0)
	{
		FEvsDungeonPlacementRules SpringRules;
		FString RulesError;
		UEvsMasterDataSubsystem* ServiceMaster = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
		if (ServiceMaster && EvsDungeonPlacement::ReadRules(EvsDungeonPlacement::DefaultRulesPath(), SpringRules, RulesError))
		{
			TArray<FEvsServiceDef> WithSprings = ServiceMaster->Get().Scenario.Services;
			const int32 Before = WithSprings.Num();
			for (const FEvsWorldDungeon& Dungeon : LevelDungeons)
			{
				const FEvsDungeonPlanEntry* Entry = SpringRules.Find(Dungeon.Key);
				FVector2D SpringM;
				if (!Entry || !Entry->bSpring)
				{
					continue;
				}
				if (!EvsDungeonPlacement::SpringSpot(Dungeon, SpringM))
				{
					UE_LOG(LogEvsGame, Warning, TEXT("ダンジョン %s（%s）に、いずみを置く空いた部屋がありません"), *Dungeon.Id, *Dungeon.Name);
					continue;
				}
				const FName SpringId(*FString::Printf(TEXT("dungeon_%s_spring"), *Dungeon.Key));
				if (WithSprings.ContainsByPredicate([SpringId](const FEvsServiceDef& S) { return S.Id == SpringId; }))
				{
					continue;
				}
				FEvsServiceDef Spring;
				Spring.Id = SpringId;
				Spring.Name = Dungeon.Name + TEXT("のいずみ");
				Spring.Kind = EEvsServiceKind::Spring;
				Spring.Location = SpringM - ScenarioOrigin;
				WithSprings.Add(Spring);
			}
			if (WithSprings.Num() != Before)
			{
				ServiceMaster->SetActiveServices(WithSprings);
				UE_LOG(LogEvsGame, Display, TEXT("ダンジョンの中のいずみを %d 置きました"), WithSprings.Num() - Before);
			}
		}
		else if (ServiceMaster)
		{
			UE_LOG(LogEvsGame, Warning, TEXT("ダンジョンの置き方の表を読めないので、ダンジョンの中のいずみを置きません：%s"), *RulesError);
		}
	}
	if (LevelDungeons.Num() > 0)
	{
		UE_LOG(LogEvsGame, Display, TEXT("ダンジョン：世界のダンジョン %d と仮の場面のダンジョン %d を組み立てました"), LevelDungeons.Num(), Data.Scenario.Dungeons.Num());
	}
	// 仲間と敵は、洞窟の中では歩けるマスをたどり、壁を通り抜けない（利用者の決定「洞窟だけ道をたどる」）。
	PlacedLayouts = Placed;
	PublishDungeonLayouts();
}

const TSet<FString>& AEvsGameMode::GetOpenGimmicks(const FString& DungeonId) const
{
	static const TSet<FString> None;
	const TSet<FString>* Found = OpenGimmicks.Find(DungeonId);
	return Found ? *Found : None;
}

TMap<FString, FIntPoint> AEvsGameMode::GetRockPositions(const FString& DungeonId) const
{
	const TMap<FString, FIntPoint>* Found = RockAt.Find(DungeonId);
	return Found ? *Found : TMap<FString, FIntPoint>();
}

void AEvsGameMode::RebuildGimmickDungeon(const FEvsWorldDungeon& Dungeon)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const TSet<FString>& Open = OpenGimmicks.FindOrAdd(Dungeon.Id);
	TMap<FString, FIntPoint>& Rocks = RockAt.FindOrAdd(Dungeon.Id);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsDungeonLayout PlayLayout = EvsDungeonPlacement::WithLakeWalls(EvsDungeonGimmick::RuntimeLayout(Dungeon.Layout, Dungeon.Gimmicks, Open, &Rocks),
		Master ? Master->Get().DungeonLake.FindRef(Dungeon.Key) : TArray<FIntPoint>());
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	const auto GroundZ = [Ground](double XCm, double YCm) { return Ground && Ground->HasTerrain() ? Ground->GetGroundZ(XCm, YCm) : 0.0; };
	if (const int32* ActorIndex = GimmickActorIndex.Find(Dungeon.Id))
	{
		if (DungeonActors.IsValidIndex(*ActorIndex) && DungeonActors[*ActorIndex])
		{
			TArray<FIntPoint> RockCells;
			Rocks.GenerateValueArray(RockCells);
			DungeonActors[*ActorIndex]->SetRockCells(RockCells);
			DungeonActors[*ActorIndex]->SetSecretCells(SyncSecretDoors(Dungeon));
			DungeonActors[*ActorIndex]->Build(PlayLayout, GroundZ);
		}
	}
	if (const int32* PlacedIndex = GimmickPlacedIndex.Find(Dungeon.Id))
	{
		if (PlacedLayouts.IsValidIndex(*PlacedIndex))
		{
			// スルーの間は、隠し扉を通路にした並びを渡す（仲間がついて来られる）。見た目と当たりは、上の並びのまま。
			PlacedLayouts[*PlacedIndex] = PlayLayout;
			if (IsThroughActive())
			{
				for (const FEvsWorldGimmick& G : Dungeon.Gimmicks)
				{
					if (G.Kind == EvsDungeonGimmick::Secret && PlacedLayouts[*PlacedIndex].Rows.IsValidIndex(G.Row) && PlacedLayouts[*PlacedIndex].Rows[G.Row].IsValidIndex(G.Col))
					{
						PlacedLayouts[*PlacedIndex].Rows[G.Row][G.Col] = EvsDungeon::Corridor;
					}
				}
			}
			PublishDungeonLayouts();
		}
	}
}

TArray<FIntPoint> AEvsGameMode::SyncSecretDoors(const FEvsWorldDungeon& Dungeon)
{
	TArray<FIntPoint> Closed;
	UWorld* World = GetWorld();
	const UEvsGroundSubsystem* Ground = World ? World->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	const auto GroundZ = [Ground](const FVector2D& Cm) { return Ground && Ground->HasTerrain() ? Ground->GetGroundZ(Cm.X, Cm.Y) : 0.0; };
	for (const FEvsWorldGimmick& G : Dungeon.Gimmicks)
	{
		if (!World || G.Kind != EvsDungeonGimmick::Secret)
		{
			continue;
		}
		TArray<TWeakObjectPtr<AActor>>& Actors = SecretActors.FindOrAdd(Dungeon.Id + TEXT(":") + G.Id);
		const TSet<FString>* Open = OpenGimmicks.Find(Dungeon.Id);
		if (Open && Open->Contains(G.Id))
		{
			for (const TWeakObjectPtr<AActor>& Actor : Actors)
			{
				if (Actor.IsValid()) { Actor->Destroy(); }
			}
			Actors.Reset();
			continue;
		}
		const FIntPoint Cell(G.Col, G.Row);
		Closed.Add(Cell);
		if (Actors.Num() > 0)
		{
			continue;
		}
		const double Half = Dungeon.Layout.CellM * 50.0;
		const FVector2D Center = EvsDungeon::CellCenterM(Dungeon.Layout, Cell) * 100.0;
		double Low = GroundZ(Center);
		double High = Low;
		for (const FVector2D Corner : { FVector2D(-Half, -Half), FVector2D(-Half, Half), FVector2D(Half, -Half), FVector2D(Half, Half) })
		{
			Low = FMath::Min(Low, GroundZ(Center + Corner));
			High = FMath::Max(High, GroundZ(Center + Corner));
		}
		Low -= AEvsDungeonActor::WallBelowCm;
		High += AEvsDungeonActor::WallAboveCm;
		if (AEvsThroughWall* Wall = World->SpawnActor<AEvsThroughWall>(FVector(Center, (Low + High) * 0.5), FRotator::ZeroRotator))
		{
			Wall->SetHalfExtentCm(FVector(Half, Half, (High - Low) * 0.5));
			Wall->SetColor(AEvsDungeonActor::WallColor);
			Actors.Add(Wall);
		}
		for (const FIntPoint& Step : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
		{
			const FIntPoint Next = Cell + Step;
			if (!EvsDungeon::IsWalkable(EvsDungeon::CellAt(Dungeon.Layout, Next.X, Next.Y)))
			{
				continue;
			}
			// 壁の面から 60cm 手前。壁の中に置くと、壁にさえぎられて調べられない。
			const FVector2D Toward = (EvsDungeon::CellCenterM(Dungeon.Layout, Next) * 100.0 - Center).GetSafeNormal();
			const FVector2D At = Center + Toward * (Half + 60.0);
			if (AEvsSecretDoorPoint* Point = World->SpawnActor<AEvsSecretDoorPoint>(FVector(At, GroundZ(At) + 100.0), FRotator::ZeroRotator))
			{
				Point->Setup(Dungeon.Id, G.Id);
				Actors.Add(Point);
			}
		}
	}
	return Closed;
}

void AEvsGameMode::PushCompanionsOutOfSecrets(const FEvsWorldDungeon& Dungeon)
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	const TSet<FString>& Open = OpenGimmicks.FindOrAdd(Dungeon.Id);
	const FEvsDungeonLayout Now = EvsDungeonGimmick::RuntimeLayout(Dungeon.Layout, Dungeon.Gimmicks, Open, RockAt.Find(Dungeon.Id));
	for (const TPair<int32, int32>& Pair : CompanionUnitByPerson)
	{
		FVector Location;
		if (!Units || !Units->GetUnitLocation(Pair.Value, Location) || !EvsDungeon::ContainsM(Dungeon.Layout, FVector2D(Location) * 0.01))
		{
			continue;
		}
		const FVector2D AtM = FVector2D(Location) * 0.01;
		const FIntPoint Cell = EvsDungeon::CellAtM(Dungeon.Layout, AtM);
		if (!Dungeon.Gimmicks.ContainsByPredicate([&](const FEvsWorldGimmick& G) { return G.Kind == EvsDungeonGimmick::Secret && !Open.Contains(G.Id) && FIntPoint(G.Col, G.Row) == Cell; }))
		{
			continue;
		}
		double BestSq = TNumericLimits<double>::Max();
		FVector2D BestM = AtM;
		for (const FIntPoint& Step : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
		{
			const FIntPoint Next = Cell + Step;
			const FVector2D NextM = EvsDungeon::CellCenterM(Dungeon.Layout, Next);
			if (EvsDungeon::IsWalkable(EvsDungeon::CellAt(Now, Next.X, Next.Y)) && FVector2D::DistSquared(NextM, AtM) < BestSq)
			{
				BestSq = FVector2D::DistSquared(NextM, AtM);
				BestM = NextM;
			}
		}
		Units->SetUnitLocation(Pair.Value, FVector(BestM * 100.0, Location.Z));
	}
}

bool AEvsGameMode::TryOpenSecret(const FString& DungeonId, const FString& GimmickId, FString& OutMessage)
{
	const FEvsWorldDungeon* Dungeon = LevelDungeons.FindByPredicate([&DungeonId](const FEvsWorldDungeon& D) { return D.Id == DungeonId; });
	const FEvsWorldGimmick* Secret = Dungeon ? Dungeon->Gimmicks.FindByPredicate([&GimmickId](const FEvsWorldGimmick& G) { return G.Id == GimmickId && G.Kind == EvsDungeonGimmick::Secret; }) : nullptr;
	if (!Secret || OpenGimmicks.FindOrAdd(DungeonId).Contains(GimmickId))
	{
		return false;
	}
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	if (!Inventory || Inventory->GetCount(FName(*Secret->Item)) <= 0)
	{
		OutMessage = TEXT("かべの むこうから かぜを かんじる");	// 【仮】
		return false;
	}
	OpenGimmicks[DungeonId].Add(GimmickId);
	if (UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this))
	{
		Progress->SetFlag(FName(*FString::Printf(TEXT("gimmick_open:%s:%s"), *DungeonId, *GimmickId)));
	}
	RebuildGimmickDungeon(*Dungeon);
	OutMessage = TEXT("かくしとびらが ひらいた");	// 【仮】
	return true;
}

void AEvsGameMode::UpdateDungeonGimmicks()
{
	UWorld* World = GetWorld();
	const UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Units || LevelDungeons.Num() == 0)
	{
		return;
	}
	const FVector Leader = Units->GetLeaderLocation();
	const FVector2D LeaderM(Leader.X * 0.01, Leader.Y * 0.01);
	// 開いた扉は、進行の印として保存される（鍵を使って開けたあと、読み込み直しても閉じ直らないため。DEC-312）。
	const auto FlagOf = [](const FEvsWorldDungeon& D, const FString& GimmickId) { return FName(*FString::Printf(TEXT("gimmick_open:%s:%s"), *D.Id, *GimmickId)); };
	const bool bThrough = IsThroughActive();
	const bool bThroughChanged = bThrough != bThroughInLayouts;
	bThroughInLayouts = bThrough;
	for (const FEvsWorldDungeon& Dungeon : LevelDungeons)
	{
		if (Dungeon.Gimmicks.Num() == 0)
		{
			continue;
		}
		if (bThroughChanged && Dungeon.Gimmicks.ContainsByPredicate([](const FEvsWorldGimmick& G) { return G.Kind == EvsDungeonGimmick::Secret; }))
		{
			if (!bThrough) { PushCompanionsOutOfSecrets(Dungeon); }
			RebuildGimmickDungeon(Dungeon);
		}
		TSet<FString>& Open = OpenGimmicks.FindOrAdd(Dungeon.Id);
		TMap<FString, FIntPoint>& Rocks = RockAt.FindOrAdd(Dungeon.Id);
		bool bChanged = false;
		if (Progress)
		{
			for (const FEvsWorldGimmick& G : Dungeon.Gimmicks)
			{
				if ((G.Kind == EvsDungeonGimmick::Door || G.Kind == EvsDungeonGimmick::Lock || G.Kind == EvsDungeonGimmick::Secret) && !Open.Contains(G.Id) && Progress->HasFlag(FlagOf(Dungeon, G.Id)))
				{
					Open.Add(G.Id);	// 読み込んだ保存の、開いた扉
					bChanged = true;
				}
			}
		}
		const auto OpenDoor = [&](const FString& DoorId)
		{
			if (!Open.Contains(DoorId))
			{
				Open.Add(DoorId);
				if (Progress) { Progress->SetFlag(FlagOf(Dungeon, DoorId)); }
				bChanged = true;
			}
		};
		if (!EvsDungeon::ContainsM(Dungeon.Layout, LeaderM))
		{
			// 出た：岩は始めへ戻る（動かしすぎて詰んでも、出入りで直せる）。
			const TMap<FString, FIntPoint> Start = EvsDungeonGimmick::InitialRocks(Dungeon.Gimmicks);
			bool bMoved = false;
			for (const TPair<FString, FIntPoint>& Pair : Start)
			{
				const FIntPoint* Now = Rocks.Find(Pair.Key);
				bMoved |= !Now || *Now != Pair.Value;
			}
			if (bMoved)
			{
				Rocks = Start;
				bChanged = true;
			}
			if (PushHoldKey.StartsWith(Dungeon.Id)) { PushHoldKey.Reset(); PushHoldCount = 0; }
			if (bChanged) { RebuildGimmickDungeon(Dungeon); }
			continue;
		}
		if (EvsDungeon::FloorCount(Dungeon.Layout) > 1
			&& FMath::Abs(Leader.Z - DungeonBaseZCm(Dungeon.Layout)) > EvsDungeon::FloorHeightM * 50.0)
		{
			// 仕掛けは 1 階にだけある。上の階にいる間は、真下の仕掛けを動かさない。
			if (bChanged) { RebuildGimmickDungeon(Dungeon); }
			continue;
		}
		const FIntPoint Cell = EvsDungeon::CellAtM(Dungeon.Layout, LeaderM);
		for (const FEvsWorldGimmick& G : Dungeon.Gimmicks)
		{
			if (G.Kind == EvsDungeonGimmick::Switch && Cell == FIntPoint(G.Col, G.Row))
			{
				OpenDoor(G.Target);	// スイッチを踏んだ：つないだ扉が開く
			}
			else if (G.Kind == EvsDungeonGimmick::Lock && !Open.Contains(G.Id) && Inventory
				&& FMath::Abs(Cell.X - G.Col) + FMath::Abs(Cell.Y - G.Row) == 1)
			{
				FEvsInventoryState State = Inventory->GetState();
				const FName KeyId(*G.Item);
				const FEvsItemDef* Key = Master ? Master->Get().FindItem(KeyId) : nullptr;
				if (Key && Key->KeepWhenOpening)
				{
					if (EvsInventory::GetCount(State, KeyId) > 0)
					{
						OpenDoor(G.Id);	// 減らない鍵（あんこくのしょ。DEC-371(4)）
					}
				}
				else if (EvsInventory::Remove(State, KeyId, 1))	// 鍵穴のすぐ隣で、鍵を持っている：使って開ける
				{
					Inventory->SetState(State);
					OpenDoor(G.Id);
				}
			}
		}
		// 押す岩：隣のマスから、岩の向きを 2 回続けて向いていると 1 マス押せる（0.5 秒）。行き先は空いた部屋のマスだけ。
		{
			const FEvsDungeonLayout Current = EvsDungeonGimmick::RuntimeLayout(Dungeon.Layout, Dungeon.Gimmicks, Open, &Rocks);
			const FVector2D Forward = Units->GetLeaderForward();
			FString Candidate;
			FIntPoint CandidateDir(0, 0);
			const FEvsWorldGimmick* CandidateRock = nullptr;
			for (const FEvsWorldGimmick& G : Dungeon.Gimmicks)
			{
				const FIntPoint* At = G.Kind == EvsDungeonGimmick::Rock ? Rocks.Find(G.Id) : nullptr;
				if (!At) { continue; }
				const FIntPoint D = *At - Cell;
				if (FMath::Abs(D.X) + FMath::Abs(D.Y) != 1) { continue; }
				const FVector2D WorldDir(-D.Y, D.X);	// 行が増えるのは南（-X）、列が増えるのは東（+Y）
				if (FVector2D::DotProduct(Forward, WorldDir) > 0.7)
				{
					Candidate = Dungeon.Id + TEXT(":") + G.Id;
					CandidateDir = D;
					CandidateRock = &G;
					break;
				}
			}
			if (!CandidateRock)
			{
				if (PushHoldKey.StartsWith(Dungeon.Id)) { PushHoldKey.Reset(); PushHoldCount = 0; }
			}
			else
			{
				PushHoldCount = (PushHoldKey == Candidate) ? PushHoldCount + 1 : 1;
				PushHoldKey = Candidate;
				if (PushHoldCount >= 2)
				{
					PushHoldKey.Reset();
					PushHoldCount = 0;
					const FIntPoint To = Rocks[CandidateRock->Id] + CandidateDir;
					const bool bChest = Dungeon.Chests.ContainsByPredicate([&](const FEvsWorldChest& C) { return EvsDungeon::CellAtM(Dungeon.Layout, C.Center) == To; });
					if (EvsDungeon::CellAt(Current, To.X, To.Y) == EvsDungeon::Room && !bChest && To != Cell)
					{
						Rocks[CandidateRock->Id] = To;
						bChanged = true;
						for (const FEvsWorldGimmick& P : Dungeon.Gimmicks)
						{
							if (P.Kind == EvsDungeonGimmick::Plate && FIntPoint(P.Col, P.Row) == To)
							{
								OpenDoor(P.Target);	// 板に岩がのった：つないだ扉が開く
							}
						}
					}
				}
			}
		}
		if (bChanged)
		{
			RebuildGimmickDungeon(Dungeon);
			UE_LOG(LogEvsGame, Display, TEXT("ダンジョン %s の仕掛けが働きました（開いたもの %d）"), *Dungeon.Id, Open.Num());
		}
	}
}

void AEvsGameMode::SpawnSpecialTerrain()
{
	UWorld* World = GetWorld();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = World ? World->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	if (!World || !Master)
	{
		return;
	}
	const FEvsSpecialTerrainFile& Terrain = Master->Get().SpecialTerrain;
	const auto GroundZ = [Ground](double XCm, double YCm) { return Ground && Ground->HasTerrain() ? Ground->GetGroundZ(XCm, YCm) : 0.0; };
	AEvsSpecialTerrainActor* Actor = nullptr;
	auto GetActor = [&]()
	{
		if (!Actor)
		{
			Actor = World->SpawnActor<AEvsSpecialTerrainActor>(FVector::ZeroVector, FRotator::ZeroRotator);
			SpecialTerrainActor = Actor;
		}
		return Actor;
	};
	for (const FEvsQuicksandDef& Sand : Terrain.Quicksands)
	{
		if (Sand.World != TerrainWorldId || Sand.Polygon.Num() < 3)
		{
			continue;
		}
		FVector2D Center = FVector2D::ZeroVector;
		for (const FEvsFootingPoint& P : Sand.Polygon)
		{
			Center += FVector2D(P.X, P.Y) / Sand.Polygon.Num();
		}
		double Radius = 0.0;
		for (const FEvsFootingPoint& P : Sand.Polygon)
		{
			Radius = FMath::Max(Radius, FVector2D::Distance(Center, FVector2D(P.X, P.Y)));
		}
		if (AEvsSpecialTerrainActor* A = GetActor())
		{
			A->AddQuicksand(Center, Radius, GroundZ(Center.X * 100.0, Center.Y * 100.0));
		}
	}
	// 霧の壁：霧の海の線の上の、深い海の所だけに立てる（陸が世界の端まで来ている所には立てない）。
	if (const FEvsFogSeaDef* Fog = EvsSpecialTerrain::FogSeaFor(Terrain, TerrainWorldId); Fog && Ground && Ground->HasTerrain())
	{
		const double Step = AEvsSpecialTerrainActor::FogSegmentM;
		const double Half = Fog->InsideHalfM;
		const int32 Count = FMath::CeilToInt32(Half * 2.0 / Step);
		for (int32 Side = 0; Side < 4; ++Side)
		{
			for (int32 I = 0; I < Count; ++I)
			{
				const double T = -Half + (I + 0.5) * Step;
				// 0 北・1 南（東西に伸びる）・2 東・3 西（南北に伸びる）
				const FVector2D At = Side == 0 ? FVector2D(Half, T) : Side == 1 ? FVector2D(-Half, T) : Side == 2 ? FVector2D(T, Half) : FVector2D(T, -Half);
				if (Ground->IsDeepWaterAt(At.X * 100.0, At.Y * 100.0))
				{
					if (AEvsSpecialTerrainActor* A = GetActor())
					{
						A->AddFogSegment(At, Side >= 2, Step, GroundZ(At.X * 100.0, At.Y * 100.0));
						// 霧の奥の光：何区切りかごとに、霧の線の外の空に光の玉を置く。
						if (I % AEvsSpecialTerrainActor::FogLightEverySegments == AEvsSpecialTerrainActor::FogLightEverySegments / 2)
						{
							const double Out = AEvsSpecialTerrainActor::FogLightOutsideM;
							const FVector2D Beyond = At + (Side == 0 ? FVector2D(Out, 0.0) : Side == 1 ? FVector2D(-Out, 0.0) : Side == 2 ? FVector2D(0.0, Out) : FVector2D(0.0, -Out));
							A->AddFogLight(Beyond, GroundZ(At.X * 100.0, At.Y * 100.0));
						}
					}
				}
			}
		}
	}
	if (Actor)
	{
		UE_LOG(LogEvsGame, Display, TEXT("説明書の地形：流砂 %d・霧の壁 %d 区切り・霧の奥の光 %d・溶岩のマス %d"), Actor->GetQuicksandCount(), Actor->GetFogSegmentCount(), Actor->GetFogLightCount(), LavaBoxesM.Num());
	}
}

void AEvsGameMode::UpdateSpecialTerrain(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	AEvsPlayerCharacter* Hero = PC ? Cast<AEvsPlayerCharacter>(PC->GetPawn()) : nullptr;
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Hero || !Master || !Units)
	{
		return;
	}
	const FVector Feet = Hero->GetFeetLocation();
	const FVector2D HeroM(Feet.X / 100.0, Feet.Y / 100.0);
	LavaNoticeCooldown = FMath::Max(0.0, LavaNoticeCooldown - DeltaSeconds);

	// 溶岩の川（ラゴンの血）：主人公と仲間のうち、溶岩のマスにいる者の体力が 1 秒 50、溶岩の隣の 8 マス（熱）にいる者は 1 秒 10 減る。
	// サラマンダのかわを持っていれば、どちらも減らない。
	HeatNoticeCooldown = FMath::Max(0.0, HeatNoticeCooldown - DeltaSeconds);
	if (LavaBoxesM.Num() > 0)
	{
		const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
		const bool bWarded = Inventory && Inventory->GetCount(EvsSpecialTerrain::LavaWardItem()) > 0;
		using EvsSpecialTerrain::ELavaZone;
		const bool bWasOnLava = bHeroOnLava;
		const bool bWasInHeat = bHeroInHeat;
		const ELavaZone HeroZone = EvsSpecialTerrain::LavaZoneAt(LavaBoxesM, HeatBoxesM, HeroM);
		bHeroOnLava = HeroZone == ELavaZone::Lava;
		bHeroInHeat = HeroZone == ELavaZone::Heat;
		TArray<int32> Burning;
		TArray<int32> Heated;
		auto Sort = [&Burning, &Heated](int32 UnitId, ELavaZone Zone)
		{
			if (Zone == ELavaZone::Lava) { Burning.Add(UnitId); }
			else if (Zone == ELavaZone::Heat) { Heated.Add(UnitId); }
		};
		if (Hero->GetUnitId() != 0)
		{
			Sort(Hero->GetUnitId(), HeroZone);
		}
		if (const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this))
		{
			for (const FEvsPartyMember& Member : Party->GetRoster().Members)
			{
				const int32 UnitId = FindMemberUnitId(*this, World, Member);
				FVector At;
				if (UnitId != 0 && UnitId != Hero->GetUnitId() && Units->GetUnitLocation(UnitId, At))
				{
					Sort(UnitId, EvsSpecialTerrain::LavaZoneAt(LavaBoxesM, HeatBoxesM, FVector2D(At.X / 100.0, At.Y / 100.0)));
				}
			}
		}
		const int32 LavaHit = EvsSpecialTerrain::LavaDamage(Burning.Num() > 0 ? DeltaSeconds : 0.0, bWarded, LavaCarry);
		const int32 HeatHit = EvsSpecialTerrain::HeatDamage(Heated.Num() > 0 ? DeltaSeconds : 0.0, bWarded, HeatCarry);
		for (const int32 UnitId : Burning)
		{
			if (LavaHit > 0)
			{
				Units->QueueTerrainDamage(UnitId, static_cast<float>(LavaHit));
			}
		}
		for (const int32 UnitId : Heated)
		{
			if (HeatHit > 0)
			{
				Units->QueueTerrainDamage(UnitId, static_cast<float>(HeatHit));
			}
		}
		if (bHeroOnLava && !bWasOnLava && LavaNoticeCooldown <= 0.0)
		{
			LavaNoticeCooldown = 5.0;
			if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
			{
				Notice->Post(bWarded ? TEXT("サラマンダのかわが、溶岩の熱を防いでいる") : TEXT("溶岩が体を焼く（サラマンダのかわがあれば防げる）"));
			}
		}
		if (bHeroInHeat && !bWasInHeat && !bWasOnLava && HeatNoticeCooldown <= 0.0 && !bWarded)
		{
			HeatNoticeCooldown = 5.0;
			if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
			{
				Notice->Post(TEXT("溶岩の熱で、そばにいるだけで体が焼ける"));
			}
		}
	}
	else
	{
		bHeroOnLava = false;
		bHeroInHeat = false;
	}

	const FEvsSpecialTerrainFile& Terrain = Master->Get().SpecialTerrain;
	// 流砂：踏むと飲み込まれ、近くの町の外れで目覚める（説明書。持ち物や体力は変わらない）。
	const UEvsInventorySubsystem* SandInventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const bool bSandWarded = SandInventory && SandInventory->GetCount(EvsSpecialTerrain::QuicksandWardItem()) > 0;
	if (const FEvsQuicksandDef* Sand = EvsSpecialTerrain::QuicksandSwallowing(Terrain, TerrainWorldId, HeroM, bSandWarded))
	{
		const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([Sand](const EvsTravel::FTownSite& Site) { return Site.Id == FName(*Sand->Town); });
		if (Town)
		{
			const FVector2D ToM = EvsSpecialTerrain::OutskirtsM(Town->Center, Town->RadiusM, HeroM);
			if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
			{
				Notice->Post(FString::Printf(TEXT("流砂に飲み込まれた……%s の外れで目を覚ました"), *Town->Name));
			}
			WarpPartyNear(ToM * 100.0, Feet.Z, FString::Printf(TEXT("流砂 %s から %s の外れ"), *Sand->Id.ToString(), *Town->Name));
			// 流砂に運ばれたことを覚える（運ばれた先の町の人が話を変える。保存される進行の印）。
			if (UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this))
			{
				Progress->SetFlag(EvsSpecialTerrain::QuicksandCarriedFlag());
			}
			return;
		}
		UE_LOG(LogEvsGame, Warning, TEXT("流砂 %s の運ばれる先の町 %s が、この世界にありません"), *Sand->Id.ToString(), *Sand->Town);
	}
	// 霧の海：世界の端の深い海は、霧で先へ進めない（押し戻す）。
	if (const FEvsFogSeaDef* Fog = EvsSpecialTerrain::FogSeaFor(Terrain, TerrainWorldId))
	{
		const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
		if (EvsSpecialTerrain::OutsideFogLine(*Fog, HeroM) && Ground && Ground->IsDeepWaterAt(Feet.X, Feet.Y))
		{
			const FVector2D BackM = EvsSpecialTerrain::PushBackFromFog(*Fog, HeroM);
			Hero->SetActorLocation(FVector(BackM.X * 100.0, BackM.Y * 100.0, Hero->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
			if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
			{
				Notice->Post(TEXT("霧が深く、この先へは進めない"));
			}
		}
	}
}
