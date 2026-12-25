// ゲームモード：ユリア島（霧・虹の橋・神殿）と時の門（手引き 24・41。DEC-460）。
#include "EvsGameFrameworkInternal.h"
#include "EvsTimeGateActor.h"
#include "EvsYuriaIslandActors.h"

using namespace EvsGameInternal;

const AEvsRainbowBridge* AEvsGameMode::GetRainbowBridge() const
{
	return RainbowBridge;
}

bool AEvsGameMode::FindPlaceBaseM(const FString& Town, const FString& Dungeon, const FString& Spot, FName Place, FVector2D& OutBaseM) const
{
	OutBaseM = ScenarioOrigin;
	if (!Town.IsEmpty())
	{
		// 世界のその町の中心。町が無い世界（仮の世界・試験の世界）では出さない。
		const EvsTravel::FTownSite* Site = TravelTowns.FindByPredicate([&Town](const EvsTravel::FTownSite& T) { return T.Id == FName(*Town); });
		OutBaseM = Site ? Site->Center : OutBaseM;
		return Site != nullptr;
	}
	if (!Dungeon.IsEmpty())
	{
		// 世界のダンジョンの中（DEC-324）。
		const FEvsWorldDungeon* In = LevelDungeons.FindByPredicate([&Dungeon](const FEvsWorldDungeon& D) { return D.Key == Dungeon; });
		return In && EvsDungeonPlacement::TalkerSpot(In->Layout, Spot, OutBaseM);
	}
	if (!Place.IsNone())
	{
		const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
		const FEvsYuriaIslandDef* Island = Master && Place == EvsYuriaIsland::TemplePlace() ? EvsYuriaIsland::Find(Master->Get().YuriaIsland, TerrainWorldId) : nullptr;
		OutBaseM = Island ? Island->Temple : OutBaseM;
		return Island != nullptr;
	}
	return true;
}

void AEvsGameMode::SpawnTimeGates()
{
	UWorld* World = GetWorld();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = World ? World->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	for (AEvsTimeGate* Old : TimeGates)
	{
		if (Old) { Old->Destroy(); }
	}
	TimeGates.Reset();
	if (!World || !Master)
	{
		return;
	}
	for (const FEvsTimeGateDef& Def : Master->Get().TimeGates.Gates)
	{
		FVector2D BaseM;
		if (!Def.HasPlace() || !FindPlaceBaseM(Def.Town.ToString(), FString(), FString(), NAME_None, BaseM))
		{
			continue;	// 場所の無い門と、町の無い世界
		}
		const FVector2D AtCm = (BaseM + Def.At) * 100.0;
		const FVector Location(AtCm.X, AtCm.Y, Ground && Ground->HasTerrain() ? Ground->GetGroundZ(AtCm.X, AtCm.Y) : 0.0);
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		// 門の面は、町の中心を向く。
		if (AEvsTimeGate* Gate = World->SpawnActor<AEvsTimeGate>(Location, FRotator(0.0, FMath::RadiansToDegrees(FMath::Atan2(-Def.At.Y, -Def.At.X)), 0.0), Params))
		{
			Gate->Setup(Def);
			TimeGates.Add(Gate);
		}
	}
	UpdateYuriaIsland();
}

bool AEvsGameMode::UseTimeGate(FName GateId, FString& OutMessage)
{
	const UWorld* World = GetWorld();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsBattleSubsystem* Battle = World ? World->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	const FEvsTimeGateDef* Gate = Master ? EvsTimeGate::Find(Master->Get().TimeGates, GateId) : nullptr;
	const FEvsTimeGateDef* Exit = Gate ? EvsTimeGate::Find(Master->Get().TimeGates, Gate->Link) : nullptr;
	const EvsTravel::FTownSite* Town = Exit ? TravelTowns.FindByPredicate([Exit](const EvsTravel::FTownSite& T) { return T.Id == Exit->Town; }) : nullptr;
	if (!Progress || !Town || bFlying || (Battle && Battle->IsInBattle()) || Dialogue.IsOpen() || EventRunner.IsRunning())
	{
		OutMessage = TEXT("いまは　つかえない");
		return false;
	}
	if (!EvsTimeGate::CanUse(*Gate, [Progress](FName Flag) { return Progress->HasFlag(Flag); }, OutMessage))
	{
		return false;
	}
	// 相手の門に場所がまだ無ければ、その町の降りる所へ。
	const FVector2D ToM = Exit->HasPlace() ? Town->Center + EvsTimeGate::ArrivalOffsetM(*Exit) : GetLandingM(*Town);
	OutMessage = Town->Name + TEXT("の　門に　ついた");	// 【仮】
	WarpPartyNear(ToM * 100.0, 0.0, FString::Printf(TEXT("時の門 %s"), *Exit->Id.ToString()));
	return true;
}

void AEvsGameMode::SpawnYuriaIsland()
{
	UWorld* World = GetWorld();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsGroundSubsystem* Ground = World ? World->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	if (RainbowBridge) { RainbowBridge->Destroy(); }
	if (YuriaTemple) { YuriaTemple->Destroy(); }
	RainbowBridge = nullptr;
	YuriaTemple = nullptr;
	bRainbowPlanted = false;
	if (!World || !Master || !Ground)
	{
		return;
	}
	Ground->SetRaisedDecks({});
	const FEvsYuriaIslandDef* Island = EvsYuriaIsland::Find(Master->Get().YuriaIsland, TerrainWorldId);
	if (!Island)
	{
		return;
	}
	const auto GroundZ = [Ground](double XCm, double YCm) { return Ground->HasTerrain() ? Ground->GetGroundZ(XCm, YCm) : 0.0; };
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	RainbowBridge = World->SpawnActor<AEvsRainbowBridge>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
	if (RainbowBridge)
	{
		RainbowBridge->Setup(*Island, GroundZ);
	}
	YuriaTemple = World->SpawnActor<AEvsYuriaTemple>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
	if (YuriaTemple)
	{
		YuriaTemple->Setup(Island->Temple, GroundZ);
	}
	// 島を囲む霧：深い海の所だけに立てる。
	if (!SpecialTerrainActor)
	{
		SpecialTerrainActor = World->SpawnActor<AEvsSpecialTerrainActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	if (SpecialTerrainActor)
	{
		SpecialTerrainActor->ClearIslandFog();
		for (const EvsSpecialTerrain::FFogWall& Wall : EvsYuriaIsland::FogRing(*Island))
		{
			if (Ground->IsDeepWaterAt(Wall.AtM.X * 100.0, Wall.AtM.Y * 100.0))
			{
				SpecialTerrainActor->AddIslandFogSegment(Wall.AtM, Wall.OutDir.X == 0.0, EvsYuriaIsland::FogSegmentM, GroundZ(Wall.AtM.X * 100.0, Wall.AtM.Y * 100.0));
			}
		}
		UE_LOG(LogEvsGame, Display, TEXT("ユリア島：仮の神殿と、島を囲む霧 %d 区切りを出しました"), SpecialTerrainActor->GetIslandFogCount());
	}
	UpdateYuriaIsland();
}

void AEvsGameMode::UpdateYuriaIsland()
{
	UWorld* World = GetWorld();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	UEvsGroundSubsystem* Ground = World ? World->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	if (!Master || !Progress || !Ground)
	{
		return;
	}
	for (AEvsTimeGate* Gate : TimeGates)
	{
		const FEvsTimeGateDef* Def = Gate ? EvsTimeGate::Find(Master->Get().TimeGates, Gate->GetGateId()) : nullptr;
		if (Def && Progress->HasFlag(Def->Flag) != Gate->IsOpen())
		{
			Gate->SetOpen(!Gate->IsOpen());
		}
	}
	const FEvsYuriaIslandDef* Island = EvsYuriaIsland::Find(Master->Get().YuriaIsland, TerrainWorldId);
	if (!Island)
	{
		return;
	}
	if (SpecialTerrainActor)
	{
		SpecialTerrainActor->SetIslandFogVisible(!Progress->HasFlag(Island->RisenFlag));
	}
	// 橋は、印と違うときだけ作り直す（読み込みと「はじめから」でも、印のとおりになる）。
	const bool bUp = Progress->HasFlag(Island->BridgeFlag);
	if (RainbowBridge && RainbowBridge->IsBuilt() != bUp)
	{
		Ground->SetRaisedDecks({});	// 床の高さは、橋の無い地面から決める
		RainbowBridge->Clear();
		if (bUp)
		{
			FEvsRaisedDeck Deck;
			Deck.StartM = Island->BridgeFrom;
			Deck.EndM = Island->BridgeTo;
			Deck.HalfWidthM = Island->BridgeWidthM * 0.5;
			Deck.HeightsM = EvsYuriaIsland::DeckHeights(*Island, [Ground](double XM, double YM) { return Ground->HasTerrain() ? Ground->GetGroundZ(XM * 100.0, YM * 100.0) * 0.01 : 0.0; });
			Ground->SetRaisedDecks({ Deck });
			RainbowBridge->Build(Deck, bRainbowPlanted);
			// 床の下になった主人公は、床の上へ上げる（種は、床の始まりから 4m 先の斜面でも使えるため）。仲間は、歩く高さが床に合う。
			for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
			{
				const FVector At = It->GetActorLocation();
				const double StandCm = Ground->GetGroundZ(At.X, At.Y) + It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
				if (Ground->IsOnRaisedDeck(At.X, At.Y) && At.Z < StandCm)
				{
					It->SetActorLocation(FVector(At.X, At.Y, StandCm + 20.0), false, nullptr, ETeleportType::TeleportPhysics);
				}
			}
			UE_LOG(LogEvsGame, Display, TEXT("虹の橋が架かりました（床 %d）"), RainbowBridge->GetPlankCount());
		}
	}
	// 種を使ったあとの台詞は、橋が架かってから出す。戦闘中は会話の窓が閉じるので、終わるまで待つ。
	const UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>();
	if (bRainbowPlanted && RainbowBridge && RainbowBridge->IsBuilt() && !Dialogue.IsOpen() && !EventRunner.IsRunning() && !(Battle && Battle->IsInBattle()))
	{
		bRainbowPlanted = false;
		ShowScene(Island->BridgeScene, nullptr);
	}
}

bool AEvsGameMode::TryPlantRainbow(FName ItemId, FString& OutMessage)
{
	UWorld* World = GetWorld();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const UEvsBattleSubsystem* Battle = World ? World->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	if (!Master || !Progress || !Inventory || !Units)
	{
		OutMessage = TEXT("使えません：仕組みがそろっていません");
		return false;
	}
	if (bFlying || (Battle && Battle->IsInBattle()) || Dialogue.IsOpen() || EventRunner.IsRunning())
	{
		OutMessage = TEXT("いまは　つかえない");
		return false;
	}
	const FEvsYuriaIslandDef* Island = EvsYuriaIsland::Find(Master->Get().YuriaIsland, TerrainWorldId);
	if (!Island || Island->Item != ItemId || !EvsYuriaIsland::CanPlant(*Island, FVector2D(Units->GetLeaderLocation()) * 0.01, [Progress](FName Flag) { return Progress->HasFlag(Flag); }))
	{
		OutMessage = TEXT("ここで　つかっても　なにも　おこらない");
		return false;
	}
	if (!Inventory->RemoveItem(ItemId, 1))
	{
		OutMessage = TEXT("使えません：品物を持っていません");
		return false;
	}
	Progress->SetFlag(Island->BridgeFlag);
	bRainbowPlanted = true;	// 次の更新で橋が架かり、続けて台詞が出る
	if (UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>(); Flow && Flow->GetState().Screen == EEvsScreen::Menu)
	{
		Flow->CloseMenu();
	}
	const FEvsItemDef* Item = Master->Get().FindItem(ItemId);
	OutMessage = FString::Printf(TEXT("%sを　まいた"), Item ? *Item->Name : *ItemId.ToString());
	return true;
}
