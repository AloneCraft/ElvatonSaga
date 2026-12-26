// ゲームモード：場所の種類・笛・フライ・ステップ・スルー。
#include "EvsGameFrameworkInternal.h"

using namespace EvsGameInternal;

namespace
{
	// 笛の記録・フライの登録ができる施設の定義：魂の保管所とマジックギルド（種類が違う・無ければ nullptr）。
	const FEvsServiceDef* EvsFindVault(const UEvsMasterDataSubsystem* Master, FName VaultId)
	{
		const FEvsServiceDef* Def = Master ? Master->Get().Scenario.Services.FindByPredicate([VaultId](const FEvsServiceDef& S) { return S.Id == VaultId; }) : nullptr;
		return Def && (Def->Kind == EEvsServiceKind::SoulVault || Def->Kind == EEvsServiceKind::Guild) ? Def : nullptr;
	}
}

FName AEvsGameMode::GetCurrentTownId() const
{
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units)
	{
		return NAME_None;
	}
	const FVector Leader = Units->GetLeaderLocation();
	const int32 Index = EvsTravel::FindTownAt(FVector2D(Leader.X * 0.01, Leader.Y * 0.01), TravelTowns);
	return TravelTowns.IsValidIndex(Index) ? TravelTowns[Index].Id : NAME_None;
}

EEvsPlaceKind AEvsGameMode::GetCurrentPlaceKind() const
{
	EvsTravel::FPlaceFacts Facts;
	Facts.bInsideTown = !GetCurrentTownId().IsNone();
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (Units)
	{
		const FVector Leader = Units->GetLeaderLocation();
		Facts.bInDungeon = EvsTravel::FindDungeonAt(FVector2D(Leader.X * 0.01, Leader.Y * 0.01), TravelDungeons) != INDEX_NONE;
	}
	// 海は、まだ世界に無いので偽のまま（場所の範囲ができたら、ここへつなぐ）。ダンジョンの円も、いまの世界には無い（試験の場だけ）。
	return EvsTravel::KindAt(Facts);
}

void AEvsGameMode::UpdateDungeonEntrance()
{
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (TravelDungeons.Num() == 0 || !Progress || !Units)
	{
		return;
	}
	const FVector Leader = Units->GetLeaderLocation();
	const bool bInDungeon = EvsTravel::FindDungeonAt(FVector2D(Leader.X * 0.01, Leader.Y * 0.01), TravelDungeons) != INDEX_NONE;
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	// 外から歩いて入ったときだけ暗転する（DEC-280・345。出るときは暗転しない）。切り替える中身は無い。
	if (UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
		Flow && Flow->GetState().Screen == EEvsScreen::Playing && bInDungeon && !EntranceWatch.bWasInside && EntranceWatch.bHasOutside)
	{
		Flow->FadeThen([]() {});
	}
	if (EntranceWatch.Observe(bInDungeon, FVector2D(Leader.X, Leader.Y), Flags))
	{
		Progress->SetFlags(Flags);
	}
}

bool AEvsGameMode::UpdateDungeonExitTo()
{
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units)
	{
		return false;
	}
	const FVector Leader = Units->GetLeaderLocation();
	const FVector2D LeaderM(Leader.X * 0.01, Leader.Y * 0.01);
	for (const EvsTravel::FDungeonSite& Site : TravelDungeons)
	{
		if (!Site.bHasExitTo
			|| FMath::Abs(LeaderM.X - Site.ExitCellM.X) > Site.ExitCellHalfM || FMath::Abs(LeaderM.Y - Site.ExitCellM.Y) > Site.ExitCellHalfM)
		{
			continue;
		}
		if (Site.FloorCount > 1 && FMath::Abs(Leader.Z - Site.ExitFloorZCm) > EvsDungeon::FloorHeightM * 50.0)
		{
			continue;	// 出口の真上か真下の、別の階
		}
		// 出る先は、ダンジョンの外（並びの長方形の外）。外なら、出たあと同じ出口を踏み直さない。
		if (!ReturnToEntrance(Site.ExitToM * 100.0))
		{
			return false;
		}
		if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
		{
			Notice->Post(TEXT("出口を抜けて、外へ出た"));
		}
		return true;
	}
	return false;
}

bool AEvsGameMode::CanUseDungeonMouth() const
{
	const UEvsBattleSubsystem* Battle = GetWorld() ? GetWorld()->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	return !bFlying && !bRitual && !Dialogue.IsOpen() && !EventRunner.IsRunning() && !IsCinematicPlaying() && !(Battle && Battle->IsInBattle());
}

bool AEvsGameMode::UpdateDungeonBackEntrance()
{
	UWorld* World = GetWorld();
	const UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	UEvsScreenFlowSubsystem* Flow = World ? World->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	if (!Units || !Flow || !Flow->AllowsGameplayInput() || !CanUseDungeonMouth())
	{
		return false;	// 位置も覚え直さない：口の中で戦闘や会話が終わったら、そこで入る
	}
	const FVector Leader = Units->GetLeaderLocation();
	const FVector2D NowM(Leader.X * 0.01, Leader.Y * 0.01);
	const int32 Index = bMouthLastKnown ? EvsTravel::FindMouthEntered(MouthLastM, NowM, TravelDungeons) : INDEX_NONE;
	bMouthLastKnown = true;
	MouthLastM = NowM;
	if (Index == INDEX_NONE || EvsTravel::FindDungeonAt(NowM, TravelDungeons) != INDEX_NONE)
	{
		return false;
	}
	// まっ暗になってから移す（外から入るときの暗転。DEC-280・345）。
	return Flow->FadeThen([WeakThis = TWeakObjectPtr<AEvsGameMode>(this), Site = TravelDungeons[Index]]()
	{
		AEvsGameMode* This = WeakThis.Get();
		if (This && This->CanUseDungeonMouth())
		{
			This->EnterDungeonFromExit(Site);
		}
	});
}

void AEvsGameMode::EnterDungeonFromExit(const EvsTravel::FDungeonSite& Site)
{
	const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	if (!Units)
	{
		return;
	}
	UpdateDungeonEntrance();	// いま外で立っている位置を、見張りに覚えさせる
	const FVector Start = Units->GetLeaderLocation();
	const FVector2D InsideCm = Site.BackEntranceM * 100.0;
	const bool bFloors = Site.FloorCount > 1;
	CaptureCompanionZOffsets(Start);
	if (bFloors)
	{
		// 階の床は平らなので、外の坂での高さの差は持ち込まない（下の階へ落とさない）。
		for (auto& Pair : FlightCompanionZOffsetCm) { Pair.Value = 0.0; }
	}
	const double FloorZ = bFloors ? Site.ExitFloorZCm : (Ground && Ground->HasTerrain() ? Ground->GetGroundZ(InsideCm.X, InsideCm.Y) : Start.Z);
	ApplyFlightPosition(FVector(InsideCm.X, InsideCm.Y, FloorZ));
	bMouthLastKnown = true;
	MouthLastM = Site.BackEntranceM;
	UpdateDungeonEntrance();	// 中へ入ったので、入口を覚える
}

void AEvsGameMode::CaptureCompanionZOffsets(const FVector& Start)
{
	FlightCompanionZOffsetCm.Reset();
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units)
	{
		return;
	}
	for (const TPair<int32, int32>& Pair : CompanionUnitByPerson)
	{
		FVector Old;
		if (Units->GetUnitLocation(Pair.Value, Old))
		{
			FlightCompanionZOffsetCm.Add(Pair.Value, Old.Z - Start.Z);
		}
	}
}

bool AEvsGameMode::ReturnToEntrance(const FVector2D& EntranceCm)
{
	UWorld* World = GetWorld();
	const UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	if (!Units || !Progress)
	{
		return false;
	}
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	const FVector Start = Units->GetLeaderLocation();
	const double GroundZ = Ground && Ground->HasTerrain() ? Ground->GetGroundZ(EntranceCm.X, EntranceCm.Y) : Start.Z;
	CaptureCompanionZOffsets(Start);
	ApplyFlightPosition(FVector(EntranceCm.X, EntranceCm.Y, GroundZ));
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	if (EvsTravel::ForgetEntrance(Flags))
	{
		Progress->SetFlags(Flags);
	}
	UpdateDungeonEntrance();	// 外へ出たので、見張りも外にいる状態へ
	bMouthLastKnown = true;	// 着いた所が口の中でも、一度離れて歩いて入り直すまでは入らない
	MouthLastM = EntranceCm * 0.01;
	return true;
}

FString AEvsGameMode::GetTownName(FName TownId) const
{
	const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([TownId](const EvsTravel::FTownSite& T) { return T.Id == TownId; });
	return Town && !Town->Name.IsEmpty() ? Town->Name : TownId.ToString();
}

TArray<FString> AEvsGameMode::DescribeFlyTowns() const
{
	TArray<FString> Names;
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	if (Progress)
	{
		TArray<FName> Flags;
		Progress->GetFlags(Flags);
		for (const FName Id : EvsTravel::FlyTowns(Flags))
		{
			Names.Add(GetTownName(Id));
		}
	}
	return Names;
}

FString AEvsGameMode::DescribeFluteTown() const
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	TArray<FName> Flags;
	if (Progress)
	{
		Progress->GetFlags(Flags);
	}
	const FName Town = EvsTravel::FluteTown(Flags);
	return Town.IsNone() ? FString() : GetTownName(Town);
}

TArray<FEvsServiceDef> AEvsGameMode::FindShipDestinations(FName FromPier) const
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	return Master ? EvsShip::Destinations(Master->Get().Scenario.Services, FromPier, [Progress](FName Flag) { return Progress && Progress->HasFlag(Flag); }) : TArray<FEvsServiceDef>();
}

bool AEvsGameMode::IsSeaFogged() const
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	return !Progress || !Progress->HasFlag(EvsShip::SeaFogFlag);
}

TArray<FString> AEvsGameMode::DescribeShipDestinations() const
{
	TArray<FString> Names;
	for (const FEvsServiceDef& Pier : FindShipDestinations(ShipFromPier))
	{
		Names.Add(Pier.Town.IsNone() ? Pier.Pier.Name : GetTownName(Pier.Town));	// 町でない桟橋は、桟橋の名前（DEC-487）
	}
	return Names;
}

bool AEvsGameMode::ConfirmShipChoice(FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	if (!Master || !Inventory || !Flow || !EvsShip::CanBoard(Inventory->GetState(), OutMessage))
	{
		return false;
	}
	const TArray<FEvsServiceDef> Ports = FindShipDestinations(ShipFromPier);
	const int32 Index = Flow->GetState().GuildCursor;
	if (!Ports.IsValidIndex(Index))
	{
		OutMessage = TEXT("行き先を 選べません");
		return false;
	}
	// お金・時刻・MP・品は減らさない（決めに無い）。
	const FString Town = DescribeShipDestinations()[Index];
	Flow->CloseGuildMenu();
	ShipFromPier = NAME_None;
	WarpPartyNear(GetServicePositionM(Ports[Index]) * 100.0, 0.0, Town + TEXT(" の桟橋"));
	OutMessage = Town + TEXT("の　桟橋に　ついた");
	return true;
}

bool AEvsGameMode::GetTimeGatePositionM(const FEvsTimeGateDef& Gate, FVector2D& OutM) const
{
	const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([&Gate](const EvsTravel::FTownSite& T) { return T.Name == Gate.Town; });
	if (!Town || !Gate.HasPlace())
	{
		return false;
	}
	OutM = Town->Center + FVector2D(Gate.At[0], Gate.At[1]);
	return true;
}

void AEvsGameMode::SpawnTimeGates()
{
	for (AEvsTimeGatePoint* Old : TimeGates)
	{
		if (Old)
		{
			Old->Destroy();
		}
	}
	TimeGates.Reset();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	if (!Master)
	{
		return;
	}
	for (const FEvsTimeGateDef& Gate : Master->Get().TimeGates.Gates)
	{
		FVector2D PlaceM;
		if (!GetTimeGatePositionM(Gate, PlaceM))
		{
			continue;	// 置き場所がまだ決まっていない門は出さない
		}
		FVector Location(PlaceM.X * 100.0, PlaceM.Y * 100.0, 0.0);
		Location.Z = (Ground && Ground->HasTerrain() ? Ground->GetGroundZ(Location.X, Location.Y) : 0.0) + 160.0;
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AEvsTimeGatePoint* Point = GetWorld()->SpawnActor<AEvsTimeGatePoint>(Location, FRotator::ZeroRotator, Params))
		{
			Point->Setup(Gate.Id);
			TimeGates.Add(Point);
		}
	}
}

bool AEvsGameMode::UseTimeGate(FName GateId, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	const FEvsTimeGateDef* Gate = Master ? EvsTimeGate::Find(Master->Get().TimeGates, GateId) : nullptr;
	const FEvsTimeGateDef* Link = Gate ? EvsTimeGate::Find(Master->Get().TimeGates, Gate->Link) : nullptr;
	if (!Link || !Progress || bFlying || (Battle && Battle->IsInBattle()))
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	if (!EvsTimeGate::CanUse(*Gate, [Progress](FName Flag) { return Progress->HasFlag(Flag); }, OutMessage))
	{
		return false;
	}
	FVector2D PlaceM;
	if (!GetTimeGatePositionM(*Link, PlaceM))
	{
		// 相手の門の置き場所がまだ無ければ、相手の町の降りる所へ。
		const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([Link](const EvsTravel::FTownSite& T) { return T.Name == Link->Town; });
		if (!Town)
		{
			OutMessage = TEXT("いまは使えません");
			return false;
		}
		PlaceM = GetLandingM(*Town);
	}
	WarpPartyNear(PlaceM * 100.0, 0.0, Link->Town + TEXT(" の時の門"));
	OutMessage = Link->Town + TEXT("の　門に　ついた");
	return true;
}

FVector2D AEvsGameMode::GetServicePositionM(const FEvsServiceDef& Def) const
{
	if (Def.AtTown)
	{
		// 町のデータ（towns.json）から作った施設：Town の町の広場の中心からのずれ。
		if (const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([&Def](const EvsTravel::FTownSite& T) { return T.Id == Def.Town; }))
		{
			return Town->Center + Def.Location;
		}
	}
	if (Def.AtWorld)
	{
		return Def.Location;	// 町でない桟橋（DEC-487）
	}
	return (Def.AtStartTown && bHasStartTown ? StartTownPlazaM : ScenarioOrigin) + Def.Location;
}

FName AEvsGameMode::GetServiceTownId(const FEvsServiceDef& Def) const
{
	const FName Explicit = !Def.Town.IsNone() ? Def.Town : (Def.AtStartTown && bHasStartTown ? StartTownId : NAME_None);
	return EvsTravel::TownOfVault(Explicit, GetServicePositionM(Def), TravelTowns);
}

bool AEvsGameMode::RecordFluteAtVault(FName VaultId, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const FEvsServiceDef* Vault = EvsFindVault(Master, VaultId);
	if (!Vault || !Progress)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	const FName Town = GetServiceTownId(*Vault);
	if (Town.IsNone())
	{
		OutMessage = Vault->Name + TEXT("：ここは町の中にないので、笛に記録できない");
		return false;
	}
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	const FName Before = EvsTravel::FluteTown(Flags);
	EvsTravel::RecordFlute(Flags, Town);
	Progress->SetFlags(Flags);
	OutMessage = EvsTravel::RitualNotice(false, GetTownName(Town), !Before.IsNone() && Before != Town ? GetTownName(Before) : FString());
	BeginRitual(Town);
	return true;
}

bool AEvsGameMode::RegisterFlyAtVault(FName VaultId, FString& OutMessage)
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	const FEvsServiceDef* Vault = EvsFindVault(Master, VaultId);
	if (!Vault || !Progress)
	{
		OutMessage = TEXT("いまは使えません");
		return false;
	}
	const FName Town = GetServiceTownId(*Vault);
	if (Town.IsNone())
	{
		OutMessage = Vault->Name + TEXT("：ここは町の中にないので、フライに登録できない");
		return false;
	}
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	switch (EvsTravel::RegisterFly(Flags, Town))
	{
	case EvsTravel::ERegisterFly::Added:
		Progress->SetFlags(Flags);
		OutMessage = EvsTravel::RitualNotice(true, GetTownName(Town));
		BeginRitual(Town);
		return true;
	case EvsTravel::ERegisterFly::AlreadyRegistered:
		OutMessage = FString::Printf(TEXT("%s：「%s」は もう フライに 登録してある"), *Vault->Name, *GetTownName(Town));
		return false;
	case EvsTravel::ERegisterFly::Full:
		if (!Flow || !Flow->SwitchToFlyReplace(EvsTravel::FlyTowns(Flags).Num()))
		{
			OutMessage = TEXT("いまは使えません");
			return false;
		}
		PendingFlyRegisterTown = Town;
		OutMessage = FString::Printf(TEXT("登録は %d か所で いっぱい。「%s」を登録するために、どの町を 消しますか？"), EvsTravel::MaxFlyTowns, *GetTownName(Town));
		return true;
	case EvsTravel::ERegisterFly::NoTown:
		break;
	}
	OutMessage = Vault->Name + TEXT("：町が分からない");
	return false;
}

bool AEvsGameMode::BeginFlight(FName TownId)
{
	const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([TownId](const EvsTravel::FTownSite& T) { return T.Id == TownId; });
	return Town && BeginFlightAt(GetLandingM(*Town));
}

bool AEvsGameMode::IsLandingFree(const FVector2D& PosM, FString* OutReason) const
{
	return IsPositionOpen(PosM, true, nullptr, OutReason);
}

bool AEvsGameMode::IsPositionOpen(const FVector2D& PosM, bool bClearOfMarkers, const double* FeetZCm, FString* OutReason) const
{
	auto Fail = [OutReason](const TCHAR* Reason) { if (OutReason) { *OutReason = Reason; } return false; };
	UWorld* World = GetWorld();
	if (!World)
	{
		return true;
	}
	const FVector2D Cm = PosM * 100.0;
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	if (Ground && Ground->HasWaterRule() && Ground->IsBlockedAt(Cm.X, Cm.Y))
	{
		return Fail(Ground->IsDeepWaterAt(Cm.X, Cm.Y) ? TEXT("入れない水") : Ground->IsMountainBlockedAt(Cm.X, Cm.Y) ? TEXT("崩れていない山") : TEXT("倒木・大岩の列のそば"));
	}
	// ダンジョンの並びの範囲なら、壁のマスには降りない（町の中のほこらなど）。
	for (const FEvsWorldDungeon& D : LevelDungeons)
	{
		const FVector2D Off = PosM - EvsDungeon::BoundsCenterM(D.Layout);
		const FVector2D Half = EvsDungeon::BoundsHalfSizeM(D.Layout);
		if (FMath::Abs(Off.X) <= Half.X && FMath::Abs(Off.Y) <= Half.Y)
		{
			const FIntPoint Cell = EvsDungeon::CellAtM(D.Layout, PosM);
			// 高さが分かるときは、その階で見る（多階建て）。
			const int32 Floor = FeetZCm && EvsDungeon::FloorCount(D.Layout) > 1 ? EvsDungeon::FloorAtHeightM(D.Layout, PosM, (*FeetZCm - DungeonBaseZCm(D.Layout)) * 0.01) : 0;
			if (!EvsDungeon::IsWalkable(EvsDungeon::CellAt(D.Layout, Cell.X, Cell.Y, Floor)))
			{
				return Fail(TEXT("ダンジョンの壁"));
			}
		}
	}
	// 話す人・井戸などの目印と、施設の目印のそばには降りない（重なって話しかけられなくなるため）。
	const double ClearCm = EvsTravel::LandingClearM * 100.0;
	for (const AEvsTalker* Talker : Talkers)
	{
		if (bClearOfMarkers && Talker && FVector2D::DistSquared(FVector2D(Talker->GetActorLocation()), Cm) < ClearCm * ClearCm)
		{
			return Fail(TEXT("人の目印のそば"));
		}
	}
	for (const AEvsServicePoint* Point : Services)
	{
		if (bClearOfMarkers && Point && FVector2D::DistSquared(FVector2D(Point->GetActorLocation()), Cm) < ClearCm * ClearCm)
		{
			return Fail(TEXT("施設の目印のそば"));
		}
	}
	// 建物・屋台・小物：主人公の体（カプセル）を立たせて、動かない物に重なるかを調べる。
	const double GroundCm = FeetZCm ? *FeetZCm : Ground && Ground->HasTerrain() ? Ground->GetGroundZ(Cm.X, Cm.Y) : 0.0;
	float Radius = 42.f;
	float HalfHeight = 96.f;
	TArray<const AActor*> Ignore;
	for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
	{
		Radius = It->GetCapsuleComponent()->GetScaledCapsuleRadius();
		HalfHeight = It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		Ignore.Add(*It);
	}
	FCollisionQueryParams Query(SCENE_QUERY_STAT(EvsLanding), false);
	Query.AddIgnoredActors(Ignore);
	// 足元は地面に少し埋まるので、30cm 浮かせて調べる（坂の地面そのものには当てない）。
	const FVector Center(Cm.X, Cm.Y, GroundCm + HalfHeight + 30.0);
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	TArray<FOverlapResult> Hits;
	if (World->OverlapMultiByObjectType(Hits, Center, FQuat::Identity, Objects, FCollisionShape::MakeCapsule(Radius, HalfHeight), Query) || Hits.Num() > 0)
	{
		if (OutReason)
		{
			const AActor* Hit = Hits.Num() > 0 ? Hits[0].GetActor() : nullptr;
			*OutReason = FString::Printf(TEXT("物に重なる（%s）"), Hit ? *Hit->GetActorNameOrLabel() : TEXT("?"));
		}
		return false;
	}
	return true;
}

FVector2D AEvsGameMode::GetLandingM(const EvsTravel::FTownSite& Town, bool* bOutMoved, bool* bOutFound) const
{
	// 探すのは町の円の中だけ（町の外へ降りると、町に着いたことにならない）。
	bool bFound = true;
	const FVector2D Spot = EvsTravel::FindLandingSpotM(Town.Center, FMath::Max(0.0, Town.RadiusM - 1.0), [this](const FVector2D& P) { return IsLandingFree(P); }, bFound);
	if (bOutMoved)
	{
		*bOutMoved = !Spot.Equals(Town.Center, 0.01);
	}
	if (bOutFound)
	{
		*bOutFound = bFound;
	}
	return Spot;
}

void AEvsGameMode::LogLandingSpots() const
{
	if (TravelTowns.Num() == 0)
	{
		return;
	}
	int32 AtCenter = 0;
	TArray<FString> Moved;
	TArray<FString> NotFound;
	for (const EvsTravel::FTownSite& Town : TravelTowns)
	{
		bool bMoved = false;
		bool bFound = true;
		const FVector2D Spot = GetLandingM(Town, &bMoved, &bFound);
		if (!bFound)
		{
			NotFound.Add(Town.Name);
		}
		else if (bMoved)
		{
			FString Reason;
			IsLandingFree(Town.Center, &Reason);
			Moved.Add(FString::Printf(TEXT("%s：中心 (%.0f, %.0f) は%s → (%.0f, %.0f) へ %.0fm ずらす"), *Town.Name, Town.Center.X, Town.Center.Y, *Reason, Spot.X, Spot.Y, FVector2D::Distance(Spot, Town.Center)));
		}
		else
		{
			++AtCenter;
		}
	}
	UE_LOG(LogEvsGame, Display, TEXT("笛・フライの降りる所：町 %d のうち 広場の中心 %d・ずらした %d（%s）・空きが無く中心のまま %d（%s）"),
		TravelTowns.Num(), AtCenter, Moved.Num(), *FString::Join(Moved, TEXT("、")), NotFound.Num(), *FString::Join(NotFound, TEXT("、")));
	if (NotFound.Num() > 0)
	{
		UE_LOG(LogEvsGame, Warning, TEXT("笛・フライで降りる所が空いていない町があります（町の中心に降ります）：%s"), *FString::Join(NotFound, TEXT("、")));
	}
}

void AEvsGameMode::PlanFlightAt(const FVector2D& CenterM, EvsTravel::FFlightPlan& OutPlan, TArray<double>& OutGroundZ) const
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	OutGroundZ.Reset();
	if (!Units)
	{
		OutPlan = EvsTravel::FFlightPlan();
		return;
	}
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	const FVector Start = Units->GetLeaderLocation();
	auto GroundZ = [Ground, &Start](double XCm, double YCm) { return Ground && Ground->HasTerrain() ? Ground->GetGroundZ(XCm, YCm) : Start.Z; };
	const FVector End(CenterM.X * 100.0, CenterM.Y * 100.0, GroundZ(CenterM.X * 100.0, CenterM.Y * 100.0));
	OutPlan = EvsTravel::MakeFlightPlan(Start, End, GroundZ);
	constexpr int32 Samples = 64;
	for (int32 Index = 0; Index <= Samples; ++Index)
	{
		const double Alpha = static_cast<double>(Index) / static_cast<double>(Samples);
		OutGroundZ.Add(GroundZ(FMath::Lerp(Start.X, End.X, Alpha), FMath::Lerp(Start.Y, End.Y, Alpha)));
	}
}

bool AEvsGameMode::BeginFlightAt(const FVector2D& CenterM)
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	UEvsScreenFlowSubsystem* Flow = World ? World->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	if (!Units || !Flow || bFlying)
	{
		return false;
	}
	// メニュー・ギルドの選びの中から使ったときは、それを閉じてから飛ぶ。ほかの画面（店・題名など）では飛ばない。
	const EEvsScreen Screen = Flow->GetState().Screen;
	if (Screen != EEvsScreen::Playing && Screen != EEvsScreen::Menu && Screen != EEvsScreen::GuildMenu)
	{
		return false;
	}
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	const FVector Start = Units->GetLeaderLocation();
	auto GroundZ = [Ground, &Start](double XCm, double YCm) { return Ground && Ground->HasTerrain() ? Ground->GetGroundZ(XCm, YCm) : Start.Z; };
	const FVector End(CenterM.X * 100.0, CenterM.Y * 100.0, GroundZ(CenterM.X * 100.0, CenterM.Y * 100.0));
	FlightPlan = EvsTravel::MakeFlightPlan(Start, End, GroundZ);
	CaptureCompanionZOffsets(Start);
	if (Screen == EEvsScreen::Menu)
	{
		Flow->CloseMenu();
	}
	else if (Screen == EEvsScreen::GuildMenu)
	{
		Flow->CloseGuildMenu();
	}
	if (!Flow->OpenFlight())
	{
		return false;
	}
	bFlying = true;
	FlightElapsedSec = 0.0;
	{
		const FVector Heading = End - Start;
		const bool bHasHeading = FVector2D(Heading).Size() > 100.0;	// 同じ所へ飛ぶときは、向きを変えない
		const float HeadingYaw = FMath::RadiansToDegrees(FMath::Atan2(Heading.Y, Heading.X));
		for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
		{
			It->SetFlightView(true, bHasHeading ? HeadingYaw : It->GetControlRotation().Yaw);
		}
		if (AEvsPlayerController* FlightPc = Cast<AEvsPlayerController>(World->GetFirstPlayerController()))
		{
			FlightPc->SetFullTickWhenPaused(true);
		}
	}
	// 飛んでいる間はゲームを止める（世界の時計も止まる）ので、止まらない時計で進める。
	FlightTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float DeltaSec)
	{
		AdvanceFlight(DeltaSec);
		return bFlying;
	}));
	return true;
}

void AEvsGameMode::ApplyFlightPosition(const FVector& FeetCm)
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units)
	{
		return;
	}
	for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
	{
		It->SetActorLocation(FeetCm + FVector(0.0, 0.0, It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 20.0), false, nullptr, ETeleportType::TeleportPhysics);
	}
	Units->SetLeaderLocation(FeetCm);
	// 同行中の仲間も一緒に。主人公の周りへ円に並べ、高さは飛ぶ前の主人公との差を保つ。
	int32 Index = 0;
	const int32 Count = CompanionUnitByPerson.Num();
	for (const TPair<int32, int32>& Pair : CompanionUnitByPerson)
	{
		const double* ZOffset = FlightCompanionZOffsetCm.Find(Pair.Value);
		if (!ZOffset)
		{
			continue;
		}
		const double Angle = 2.0 * UE_DOUBLE_PI * static_cast<double>(Index++) / static_cast<double>(FMath::Max(Count, 1));
		Units->SetUnitLocation(Pair.Value, FVector(FeetCm.X + FMath::Cos(Angle) * 300.0, FeetCm.Y + FMath::Sin(Angle) * 300.0, FeetCm.Z + *ZOffset));
	}
}

void AEvsGameMode::AdvanceFlight(double DeltaSec)
{
	if (!bFlying)
	{
		return;
	}
	FlightElapsedSec += FMath::Max(DeltaSec, 0.0);
	ApplyFlightPosition(EvsTravel::FlightPosition(FlightPlan, FlightElapsedSec));
	if (FlightElapsedSec >= FlightPlan.TotalSec())
	{
		EndFlight();
	}
}

void AEvsGameMode::EndFlight()
{
	if (!bFlying)
	{
		return;
	}
	ApplyFlightPosition(FlightPlan.EndCm);
	bFlying = false;
	if (UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr)
	{
		Flow->CloseFlight();
	}
	for (TActorIterator<AEvsPlayerCharacter> It(GetWorld()); It; ++It)
	{
		It->SetFlightView(false, 0.f);
	}
	if (AEvsPlayerController* FlightPc = GetWorld() ? Cast<AEvsPlayerController>(GetWorld()->GetFirstPlayerController()) : nullptr)
	{
		FlightPc->SetFullTickWhenPaused(false);
	}
	if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
	{
		const FName Here = GetCurrentTownId();
		Notice->Post(Here.IsNone() ? FString(TEXT("目的の場所に 着いた")) : FString::Printf(TEXT("「%s」に 着いた"), *GetTownName(Here)));
	}
}

bool AEvsGameMode::UseTravelItem(FName ItemId, FString& OutMessage)
{
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const EEvsTravelTool Tool = EvsTravel::ToolOfItem(ItemId);
	if (!Inventory || !Progress || Tool == EEvsTravelTool::None)
	{
		OutMessage = TEXT("使えません");
		return false;
	}
	if (bFlying)
	{
		OutMessage = TEXT("いまは 飛んでいる");
		return false;
	}
	// 持ち物の写しで確かめる：断ったときは、持ち物を書き換えない（品が減らない）。
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	FVector2D EntranceCm;
	const bool bHasEntrance = EvsTravel::EntranceOf(Flags, EntranceCm);
	FEvsInventoryState Items = Inventory->GetState();
	if (!EvsTravel::TryUseItem(Items, ItemId, GetCurrentPlaceKind(), bHasEntrance, OutMessage))
	{
		return false;
	}
	if (Tool == EEvsTravelTool::PrayerRing)
	{
		// いのりのわ：ダンジョンの中で、入った入口の外へ出る（飛ばず、すぐ着く）。メニューから使ったときは閉じる。
		if (!ReturnToEntrance(EntranceCm))
		{
			OutMessage = TEXT("いのりのわ：いまは使えない（品は減らない）");
			return false;
		}
		UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
		if (Flow && Flow->GetState().Screen == EEvsScreen::Menu)
		{
			Flow->CloseMenu();
		}
		Inventory->SetState(Items);
		return true;
	}
	const FName Destination = EvsTravel::FluteTown(Flags);
	if (Destination.IsNone())
	{
		OutMessage = TEXT("かぜのふえ：記録した町が まだ無い（魂の保管所で、笛に町を記録する。笛は減らない）");
		return false;
	}
	if (Destination == GetCurrentTownId())
	{
		OutMessage = FString::Printf(TEXT("かぜのふえ：もう記録した町「%s」の中にいる（笛は減らない）"), *GetTownName(Destination));
		return false;
	}
	if (!BeginFlight(Destination))
	{
		OutMessage = TEXT("かぜのふえ：いまは飛べない、または記録した町の場所が分からない（笛は減らない）");
		return false;
	}
	Inventory->SetState(Items);
	OutMessage = FString::Printf(TEXT("%s。「%s」へ 飛んでいく"), *OutMessage, *GetTownName(Destination));
	return true;
}

bool AEvsGameMode::PrepareFly(int32 CasterPersonId, FString& OutMessage, const FEvsSpellDef*& OutSpell, int32& OutUnitId, float& OutMp) const
{
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Party || !Master || !Units)
	{
		OutMessage = TEXT("使えません");
		return false;
	}
	OutSpell = Master->Get().Spells.FindByPredicate([](const FEvsSpellDef& S) { return S.Travel == FName(TEXT("Fly")); });
	const FEvsPartyMember* Caster = EvsParty::Find(Party->GetRoster(), CasterPersonId);
	if (!OutSpell || !Caster)
	{
		OutMessage = TEXT("フライ：唱える人かフライの定義が ありません");
		return false;
	}
	OutUnitId = Caster->Protagonist ? Units->GetLeaderUnitId() : FindCompanionUnitId(CasterPersonId);
	float MaxMp = 0.f;
	OutMp = 0.f;
	if (OutUnitId == 0 || !Units->GetUnitMp(OutUnitId, OutMp, MaxMp))
	{
		OutMessage = FString::Printf(TEXT("フライ：%s は いま ワールドにいない"), *Caster->Name);
		return false;
	}
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	TArray<FName> Flags;
	if (Progress)
	{
		Progress->GetFlags(Flags);
	}
	return EvsTravel::CanCastFly(*Caster, EvsTravel::FlyLearned(Flags), *OutSpell, OutMp, GetCurrentPlaceKind(), OutMessage);
}

int32 AEvsGameMode::PickFlyCaster(FString& OutError) const
{
	// 原作の ROM では MP はパーティー全体で 1 つ（区画 15 の $4A・$4B）。今作は人ごとに MP を持つので（DEC-341）、
	// 同行中の人のうち、フライを唱えられる（MP が足りる）人で、MP がいちばん多い人が唱える（同じなら名簿の先）。
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	int32 Best = 0;
	float BestMp = -1.f;
	FString BestFailure = TEXT("フライを 唱えられる人がいない");
	float BestFailureMp = -1.f;
	if (Party)
	{
		for (const FEvsPartyMember& Member : Party->GetRoster().Members)
		{
			FString Message;
			const FEvsSpellDef* Spell = nullptr;
			int32 UnitId = 0;
			float Mp = 0.f;
			if (PrepareFly(Member.PersonId, Message, Spell, UnitId, Mp))
			{
				if (Mp > BestMp)
				{
					Best = Member.PersonId;
					BestMp = Mp;
				}
			}
			else if (UnitId != 0 && Mp > BestFailureMp)
			{
				BestFailure = Message;	// MP が足りない・場所が使えない・まだ手に入れていない、など。MP が多い人の理由を出す
				BestFailureMp = Mp;
			}
		}
	}
	if (Best == 0)
	{
		OutError = BestFailure;
	}
	return Best;
}

bool AEvsGameMode::CastFly(FString& OutMessage)
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	const UEvsBattleSubsystem* Battle = GetWorld() ? GetWorld()->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	if (!Progress || !Flow || bFlying)
	{
		OutMessage = TEXT("使えません");
		return false;
	}
	if (Battle && Battle->IsInBattle())
	{
		OutMessage = TEXT("フライ：戦闘中は唱えられない（MP は減らない）");	// 原作の ROM では、戦闘で唱える魔法の効き目の表にフライが無い（推定）
		return false;
	}
	const int32 CasterPersonId = PickFlyCaster(OutMessage);
	if (CasterPersonId == 0)
	{
		return false;
	}
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	const int32 Registered = EvsTravel::FlyTowns(Flags).Num();
	if (Registered == 0)
	{
		OutMessage = TEXT("フライ：登録した町が まだ無い（魂の保管所で、町を登録する。MP は減らない）");
		return false;
	}
	if (Flow->GetState().Screen == EEvsScreen::Menu)
	{
		Flow->CloseMenu();	// 持ち物の画面から選んだときは、閉じてから行き先の選びを出す
	}
	if (!Flow->OpenFlyTownChoice(Registered))
	{
		OutMessage = TEXT("フライ：いまは唱えられない（MP は減らない）");
		return false;
	}
	PendingFlyCasterPerson = CasterPersonId;
	OutMessage = TEXT("フライ：どの町へ とびますか？");
	return true;
}

bool AEvsGameMode::CastStep(FString& OutMessage)
{
	UWorld* World = GetWorld();
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	UEvsScreenFlowSubsystem* Flow = World ? World->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	const UEvsBattleSubsystem* Battle = World ? World->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	const FEvsSpellDef* Spell = Master ? Master->Get().Spells.FindByPredicate([](const FEvsSpellDef& S) { return S.Travel == FName(TEXT("Step")); }) : nullptr;
	if (!Progress || !Party || !Units || !Flow || !Spell || bFlying)
	{
		OutMessage = TEXT("使えません");
		return false;
	}
	if (Battle && Battle->IsInBattle())
	{
		OutMessage = TEXT("ステップ：戦闘中は唱えられない（MP は減らない）");
		return false;
	}
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	FVector2D EntranceCm;
	const bool bHasEntrance = EvsTravel::EntranceOf(Flags, EntranceCm);
	// 【仮】唱える人はフライと同じ決め方：唱えられる同行中の人のうち、MP がいちばん多い人（同じなら名簿の先）。
	int32 BestUnit = 0;
	float BestMp = -1.f;
	FString BestFailure = TEXT("ステップを 唱えられる人がいない");
	float BestFailureMp = -1.f;
	for (const FEvsPartyMember& Member : Party->GetRoster().Members)
	{
		const int32 UnitId = Member.Protagonist ? Units->GetLeaderUnitId() : FindCompanionUnitId(Member.PersonId);
		float Mp = 0.f;
		float MaxMp = 0.f;
		if (UnitId == 0 || !Units->GetUnitMp(UnitId, Mp, MaxMp))
		{
			continue;
		}
		FString Reason;
		if (EvsTravel::CanCastStep(Member, EvsTravel::StepLearned(Flags), *Spell, Mp, GetCurrentPlaceKind(), bHasEntrance, Reason))
		{
			if (Mp > BestMp)
			{
				BestUnit = UnitId;
				BestMp = Mp;
			}
		}
		else if (Mp > BestFailureMp)
		{
			BestFailure = Reason;
			BestFailureMp = Mp;
		}
	}
	if (BestUnit == 0)
	{
		OutMessage = BestFailure;
		return false;
	}
	if (!ReturnToEntrance(EntranceCm))
	{
		OutMessage = TEXT("ステップ：いまは唱えられない（MP は減らない）");
		return false;
	}
	Units->SetUnitMp(BestUnit, BestMp - Spell->MpCost);
	if (Flow->GetState().Screen == EEvsScreen::Menu)
	{
		Flow->CloseMenu();
	}
	OutMessage = TEXT("ステップを 唱えた（入った入口の外へ出る）");
	return true;
}

double AEvsGameMode::LeaderSeaDistanceM() const
{
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const UEvsGroundSubsystem* Ground = GetWorld() ? GetWorld()->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	if (!Units || !Ground)
	{
		return 1.0e6;
	}
	const FVector Leader = Units->GetLeaderLocation();
	return Ground->SeaDistanceM(Leader.X, Leader.Y);
}

bool AEvsGameMode::UseSeaFlute(FName ItemId, FString& OutMessage)
{
	UWorld* World = GetWorld();
	const UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsItemDef* Item = Master ? Master->Get().FindItem(ItemId) : nullptr;
	if (!Units || !Inventory || !Item || !EvsSeaQuiet::IsFlute(*Item))
	{
		OutMessage = TEXT("使えません");
		return false;
	}
	float LeaderHp = 0.f;
	float LeaderMaxHp = 0.f;
	if (Units->GetLeaderUnitId() != 0 && Units->GetUnitHealth(Units->GetLeaderUnitId(), LeaderHp, LeaderMaxHp) && LeaderHp <= 0.f)
	{
		OutMessage = TEXT("主人公が倒れているので使えない");
		return false;
	}
	if (bFlying)
	{
		OutMessage = TEXT("いまは 飛んでいる");
		return false;
	}
	if (!EvsSeaQuiet::CanUse(*Item, Inventory->GetCount(ItemId), GetCurrentPlaceKind(), LeaderSeaDistanceM(), OutMessage))
	{
		return false;
	}
	if (!Inventory->RemoveItem(ItemId, 1))
	{
		OutMessage = TEXT("その品物を 持っていない");
		return false;
	}
	// 重ねて吹いたら、残りは足さずに始めの長さへ戻す【仮】。世界の時計なので、メニューで止まっている間は減らない。
	SeaQuietItem = ItemId;
	SeaQuietUntil = World->GetTimeSeconds() + Item->SeaQuietSec;
	UpdateSeaQuiet();
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->RequestCueAt(TEXT("Spell"), Units->GetLeaderLocation());
	}
	OutMessage = FString::Printf(TEXT("%sを ふいた。潮風が 気配を かくす"), *Item->Name);
	return true;
}

void AEvsGameMode::UpdateSeaQuiet()
{
	if (SeaQuietItem.IsNone())
	{
		return;
	}
	const UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsItemDef* Item = Master ? Master->Get().FindItem(SeaQuietItem) : nullptr;
	if (!Units || !Item)
	{
		ClearSeaQuiet();
		return;
	}
	const double LeftSec = SeaQuietUntil - World->GetTimeSeconds();
	if (LeftSec <= 0.0)
	{
		ClearSeaQuiet();
		if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
		{
			Notice->Post(TEXT("潮風が やんだ"));
		}
		return;
	}
	Units->SetEnemyNoticeScale(EvsSeaQuiet::NoticeScale(*Item, LeftSec, GetCurrentPlaceKind(), LeaderSeaDistanceM()));
}

void AEvsGameMode::ClearSeaQuiet()
{
	SeaQuietItem = NAME_None;
	SeaQuietUntil = 0.0;
	if (UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr)
	{
		Units->SetEnemyNoticeScale(1.f);
	}
}

bool AEvsGameMode::IsThroughActive() const
{
	const UWorld* World = GetWorld();
	return World && EvsTravel::ThroughActive(World->GetTimeSeconds(), ThroughUntilSec);
}

bool AEvsGameMode::CastThrough(FString& OutMessage)
{
	UWorld* World = GetWorld();
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	UEvsScreenFlowSubsystem* Flow = World ? World->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	const UEvsBattleSubsystem* Battle = World ? World->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	const FEvsSpellDef* Spell = Master ? Master->Get().Spells.FindByPredicate([](const FEvsSpellDef& S) { return S.Travel == FName(TEXT("Through")); }) : nullptr;
	if (!Progress || !Party || !Units || !Flow || !Spell || bFlying)
	{
		OutMessage = TEXT("使えません");
		return false;
	}
	if (Battle && Battle->IsInBattle())
	{
		OutMessage = TEXT("スルー：戦闘中は唱えられない（MP は減らない）");
		return false;
	}
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	// 【仮】唱える人はフライ・ステップと同じ決め方：唱えられる同行中の人のうち、MP がいちばん多い人（同じなら名簿の先）。
	int32 BestUnit = 0;
	float BestMp = -1.f;
	FString BestFailure = TEXT("スルーを 唱えられる人がいない");
	float BestFailureMp = -1.f;
	for (const FEvsPartyMember& Member : Party->GetRoster().Members)
	{
		const int32 UnitId = Member.Protagonist ? Units->GetLeaderUnitId() : FindCompanionUnitId(Member.PersonId);
		float Mp = 0.f;
		float MaxMp = 0.f;
		if (UnitId == 0 || !Units->GetUnitMp(UnitId, Mp, MaxMp))
		{
			continue;
		}
		FString Reason;
		if (EvsTravel::CanCastThrough(Member, EvsTravel::ThroughLearned(Flags), *Spell, Mp, Reason))
		{
			if (Mp > BestMp)
			{
				BestUnit = UnitId;
				BestMp = Mp;
			}
		}
		else if (Mp > BestFailureMp)
		{
			BestFailure = Reason;
			BestFailureMp = Mp;
		}
	}
	if (BestUnit == 0)
	{
		OutMessage = BestFailure;
		return false;
	}
	Units->SetUnitMp(BestUnit, BestMp - Spell->MpCost);
	ThroughUntilSec = World->GetTimeSeconds() + EvsTravel::ThroughSec;
	if (Flow->GetState().Screen == EEvsScreen::Menu)
	{
		Flow->CloseMenu();
	}
	OutMessage = FString::Printf(TEXT("スルーを 唱えた（%d 秒のあいだ、決まった壁を 通り抜けられる）"), FMath::RoundToInt(EvsTravel::ThroughSec));
	return true;
}

bool AEvsGameMode::ConfirmTownChoice(FString& OutMessage)
{
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Progress || !Flow || !Units || Flow->GetState().Screen != EEvsScreen::GuildMenu || Flow->GetState().GuildPane == EEvsGuildPane::Root)
	{
		return false;
	}
	TArray<FName> Flags;
	Progress->GetFlags(Flags);
	const TArray<FName> Registered = EvsTravel::FlyTowns(Flags);
	const int32 Index = Flow->GetState().GuildCursor;
	if (!Registered.IsValidIndex(Index))
	{
		OutMessage = TEXT("町を 選べません");
		return false;
	}
	if (Flow->GetState().GuildPane == EEvsGuildPane::FlyTownReplace)
	{
		const FName Old = Registered[Index];
		if (!EvsTravel::ReplaceFly(Flags, Old, PendingFlyRegisterTown))
		{
			OutMessage = TEXT("登録を 入れ替えられません");
			return false;
		}
		Progress->SetFlags(Flags);
		const FName Added = PendingFlyRegisterTown;
		OutMessage = EvsTravel::RitualNotice(true, GetTownName(Added), GetTownName(Old));
		PendingFlyRegisterTown = NAME_None;
		Flow->BackToGuildRoot();
		BeginRitual(Added);
		return true;
	}
	// フライの行き先：唱えた人と、その時の MP・場所をもう一度確かめてから飛ぶ。
	const FName Destination = Registered[Index];
	const FEvsSpellDef* Spell = nullptr;
	int32 UnitId = 0;
	float Mp = 0.f;
	if (!PrepareFly(PendingFlyCasterPerson, OutMessage, Spell, UnitId, Mp))
	{
		return false;
	}
	if (Destination == GetCurrentTownId())
	{
		OutMessage = FString::Printf(TEXT("フライ：もう「%s」の中にいる（MP は減らない）"), *GetTownName(Destination));
		return false;
	}
	if (!BeginFlight(Destination))
	{
		OutMessage = TEXT("フライ：いまは飛べない、またはその町の場所が分からない（MP は減らない）");
		return false;
	}
	Units->SetUnitMp(UnitId, Mp - Spell->MpCost);
	PendingFlyCasterPerson = 0;
	OutMessage = FString::Printf(TEXT("フライを 唱えた。「%s」へ 飛んでいく"), *GetTownName(Destination));
	return true;
}
