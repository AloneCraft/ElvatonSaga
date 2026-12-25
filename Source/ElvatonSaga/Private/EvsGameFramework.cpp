// 画面の描きと、ゲームモードの始まり・人と物の出し入れ・はじめから。
#include "EvsGameFrameworkInternal.h"
#include "EvsCombatMath.h"

using namespace EvsGameInternal;

namespace
{
	// 自動試験が、場面を組み立てない素のワールドを使うための切り替え。
	TAutoConsoleVariable<int32> CVarAutoBuildScenario(
		TEXT("evs.Scenario.AutoBuild"), 1,
		TEXT("1: ゲームの開始時に GameData/scenario_minimal.json の場面を組み立てる。0: 組み立てない（自動試験用）。"));

	// はじめからの出発点（DEC-318）：1 なら第 1 章の町の出発点（世界にその町があるとき）。0 なら仮の場面（遊びの試験が使う）。
	TAutoConsoleVariable<int32> CVarChapterStart(
		TEXT("evs.Chapter.Start"), 1,
		TEXT("1: はじめからを第 1 章の町（サイナス城下の市場口）で始める（遊びの試験の起動では使わない）。0: 仮の場面で始める。"));
}

void AEvsHUD::DrawHUD()
{
	Super::DrawHUD();
	const AEvsPlayerController* PC = Cast<AEvsPlayerController>(PlayerOwner);
	if (!PC || !Canvas)
	{
		return;
	}
	const FLinearColor Edge(0.55f, 0.85f, 1.f, 1.f);
	// 左ドラッグの囲み（薄い塗りと縁）。
	FBox2D Box;
	if (PC->GetSelectBox(Box))
	{
		const FVector2D Size = Box.GetSize();
		DrawRect(FLinearColor(0.55f, 0.85f, 1.f, 0.12f), Box.Min.X, Box.Min.Y, Size.X, Size.Y);
		DrawLine(Box.Min.X, Box.Min.Y, Box.Max.X, Box.Min.Y, Edge, 1.5f);
		DrawLine(Box.Max.X, Box.Min.Y, Box.Max.X, Box.Max.Y, Edge, 1.5f);
		DrawLine(Box.Max.X, Box.Max.Y, Box.Min.X, Box.Max.Y, Edge, 1.5f);
		DrawLine(Box.Min.X, Box.Max.Y, Box.Min.X, Box.Min.Y, Edge, 1.5f);
	}
	// 選んだ仲間の頭の上に、下向きの三角の印。
	const AEvsGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	const UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!GameMode || !Units)
	{
		return;
	}
	auto DrawMark = [this](float X, float Y, float W, float H, const FLinearColor& Color)
	{
		DrawLine(X - W, Y - H, X + W, Y - H, Color, 3.f);
		DrawLine(X + W, Y - H, X, Y, Color, 3.f);
		DrawLine(X, Y, X - W, Y - H, Color, 3.f);
	};
	for (const int32 PersonId : PC->GetSelectedPersons())
	{
		FVector Feet;
		if (!Units->GetUnitLocation(GameMode->FindCompanionUnitId(PersonId), Feet))
		{
			continue;
		}
		const FVector At = Project(Feet + FVector(0.0, 0.0, 230.0));
		if (At.Z <= 0.0)
		{
			continue;	// カメラの後ろ
		}
		const float X = At.X, Y = At.Y;
		// コントローラーで選んでいる途中の候補（十字キーの左右で動く人）は、金色の大きな印（DEC-295）。
		const bool bCandidate = PC->IsPadSelecting() && PersonId == PC->GetPadCandidate();
		const FLinearColor Color = bCandidate ? FLinearColor(1.f, 0.82f, 0.3f, 1.f) : Edge;
		const float W = bCandidate ? 13.f : 9.f, H = bCandidate ? 17.f : 12.f;
		DrawMark(X, Y, W, H, Color);
	}
	// 号令「この敵を攻める」で指した敵の頭の上に、同じ形の赤い印（DEC-370）。倒れるか、号令が変わると消える。
	for (const int32 EnemyId : OrderedEnemies(*Units))
	{
		FVector Feet;
		if (Units->GetUnitLocation(EnemyId, Feet))
		{
			const FVector At = Project(Feet + FVector(0.0, 0.0, 230.0));
			if (At.Z > 0.0)
			{
				DrawMark(At.X, At.Y, 9.f, 12.f, FLinearColor(1.f, 0.35f, 0.3f, 1.f));
			}
		}
	}
}

TArray<int32> AEvsHUD::OrderedEnemies(const UEvsUnitSubsystem& Units)
{
	TArray<int32> Out;
	for (const TPair<int32, FMassEntityHandle>& Focus : Units.GetPersonFocus())
	{
		if (const int32 EnemyId = Units.GetPersonFocusUnitId(Focus.Key))
		{
			Out.AddUnique(EnemyId);
		}
	}
	return Out;
}

TArray<FVector2D> AEvsHUD::MeasureAlwaysOnWindows(FIntPoint ScreenPx)
{
	const TSharedRef<SEvsHudWidget> Target = Widget.IsValid() ? Widget.ToSharedRef() : SNew(SEvsHudWidget).OwnerHud(this);
	return Target->MeasureAlwaysOnWindows(ScreenPx);
}

void AEvsHUD::BeginPlay()
{
	Super::BeginPlay();
	UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!Viewport)
	{
		return;	// 画面なしの実行では表示を作らない
	}
	SAssignNew(Widget, SEvsHudWidget).OwnerHud(this);
	Viewport->AddViewportWidgetContent(Widget.ToSharedRef(), 10);
}

void AEvsHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Widget.IsValid())
	{
		Widget->ReleaseGuideArrows();
	}
	if (Widget.IsValid())
	{
		if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
		{
			Viewport->RemoveViewportWidgetContent(Widget.ToSharedRef());
		}
		Widget.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

AEvsGameMode::AEvsGameMode()
{
	DefaultPawnClass = AEvsPlayerCharacter::StaticClass();
	PlayerControllerClass = AEvsPlayerController::StaticClass();
	HUDClass = AEvsHUD::StaticClass();
}

void AEvsGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	if (CVarAutoBuildScenario.GetValueOnGameThread() != 0)
	{
		BuildScene();
	}
}

void AEvsGameMode::BuildScene()
{
	UWorld* World = GetWorld();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!World || !Master || !Master->IsLoaded())
	{
		UE_LOG(LogEvsGame, Error, TEXT("マスターデータを読めていないため、場面を組み立てられません"));
		return;
	}
	const FEvsScenarioDef& Scenario = Master->Get().Scenario;

	// 世界のレベル（W1 など）なら、地形と光はレベルのものを使う（DEC-143）。
	AEvsWorldInfo* LevelInfo = nullptr;
	for (TActorIterator<AEvsWorldInfo> It(World); It; ++It)
	{
		if (It->Towns.Num() > 0 && (Scenario.WorldId.IsEmpty() || It->WorldId == Scenario.WorldId))
		{
			LevelInfo = *It;
			break;
		}
	}
	LevelEnemyGroups = LevelInfo ? LevelInfo->EnemyGroups : TArray<FEvsWorldEnemyGroup>();	// 世界の文書の敵の群れ（SpawnEnemies が仮の場面の群れと両方出す。DEC-287）
	LevelChests = LevelInfo ? LevelInfo->Chests : TArray<FEvsWorldChest>();	// 世界の文書の宝箱（SpawnChests が仮の場面の宝箱と両方出す。DEC-289）
	// 世界のダンジョン（DEC-290）：並びは SpawnDungeons が組み立て、中の宝箱と敵の群れは野のものと同じく出す（位置は世界座標）。
	LevelDungeons = LevelInfo ? LevelInfo->Dungeons : TArray<FEvsWorldDungeon>();
	for (const FEvsWorldDungeon& Dungeon : LevelDungeons)
	{
		LevelChests.Append(Dungeon.Chests);
		LevelEnemyGroups.Append(Dungeon.EnemyGroups);
	}
	ResolveDungeonBosses();
	if (!Scenario.WorldId.IsEmpty() && !LevelInfo)
	{
		// 自動の試験は空の試験の世界で場面を組み立てるので、代わりの地形は想定どおり（知らせだけ）。実際のゲームでは警告にする。
		if (GIsAutomationTesting)
		{
			UE_LOG(LogEvsGame, Display, TEXT("場面の世界 %s のレベルが開いていません（自動の試験の世界）。コードで作る小さな地形で代えます"), *Scenario.WorldId);
		}
		else
		{
			UE_LOG(LogEvsGame, Warning, TEXT("場面の世界 %s のレベルが開いていません。コードで作る小さな地形で代えます"), *Scenario.WorldId);
		}
	}
	ADirectionalLight* LevelSun = nullptr;
	if (LevelInfo)
	{
		for (TActorIterator<ADirectionalLight> It(World); It; ++It)
		{
			if (It->ActorHasTag(TEXT("EVS_Moon")))
			{
				continue;	// 昼夜の見た目が足した月の光は、太陽ではない
			}
			LevelSun = *It;
			break;
		}
	}
	// 光と空。
	if (ADirectionalLight* Sun = LevelSun ? LevelSun : World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-50.0, 35.0, 0.0)))
	{
		Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		if (UDirectionalLightComponent* SunLight = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
		{
			SunLight->SetAtmosphereSunLight(true);
		}
		// 太陽の向きは、時刻に合わせて動かす（昼夜）。
		if (UEvsWorldTimeSubsystem* Time = World->GetSubsystem<UEvsWorldTimeSubsystem>())
		{
			Time->WeatherSeed = Scenario.TerrainSeed;
			Time->SetSun(Sun);
		}
	}
	if (!LevelInfo)
	{
		World->SpawnActor<ASkyAtmosphere>();
	}
	if (ASkyLight* Sky = LevelInfo ? nullptr : World->SpawnActor<ASkyLight>())
	{
		Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		Sky->GetLightComponent()->SetRealTimeCapture(true);
	}
	if (!LevelInfo)
	{
		World->SpawnActor<AExponentialHeightFog>();
	}
	// 空の光・霧・月を、昼夜と天候の見た目の役へ渡す（空と明るさと雨。遊びの数値には効かせない）。
	if (UEvsWorldTimeSubsystem* Time = World->GetSubsystem<UEvsWorldTimeSubsystem>())
	{
		Time->CollectSky();
	}

	// 地形。【暫定】計算で作るなだらかな地形を、動的メッシュで表示する（世界のレベルでは作らない）。
	FEvsTerrainSettings Settings;
	Settings.Seed = Scenario.TerrainSeed;
	const TArray<FEvsMountainDef> NoMountains;
	const FEvsTerrainSampler Sampler(Settings, NoMountains);
	if (!LevelInfo)
	{
		if (AEvsWorldInfo* Info = World->SpawnActor<AEvsWorldInfo>())
		{
			Info->WorldId = TEXT("minimal");
			Info->SetTerrain(Settings, NoMountains);
		}
		if (AEvsTerrainActor* Terrain = World->SpawnActor<AEvsTerrainActor>())
		{
			Terrain->Build(Sampler, 0.0, 0.0, Scenario.TerrainSizeM, Scenario.TerrainCellM);
		}
	}

	// 場面の位置の基準：世界のレベルなら基準の町の広場、そうでなければ原点。
	ScenarioOrigin = FVector2D::ZeroVector;
	// 施設：先に仮の場面のものへ戻し（再び場面を組み立てても、前の世界の施設を引きずらない）、町のデータがある世界のレベルでだけ差し替える（下の ApplyTownFacilities）。
	if (UEvsMasterDataSubsystem* MasterRw = GetGameSubsystem<UEvsMasterDataSubsystem>(this))
	{
		MasterRw->RestoreLoadedServices();
	}
	// 笛・フライの行き先と、町に入った記録に使う町の円（世界のレベルの町の目印。コードで作る小さな地形には町が無い）。
	TravelTowns.Reset();
	bHasStartTown = false;
	if (LevelInfo)
	{
		if (const FEvsTownAnchor* StartAnchor = LevelInfo->FindTown(LevelInfo->StartTownId))
		{
			bHasStartTown = true;
			StartTownId = FName(*StartAnchor->TownId);
			StartTownPlazaM = StartAnchor->PlazaM;
		}
		for (const FEvsTownAnchor& Anchor : LevelInfo->Towns)
		{
			EvsTravel::FTownSite Site;
			Site.Id = FName(*Anchor.TownId);
			Site.Name = Anchor.Name;
			Site.Center = Anchor.PlazaM;
			Site.RadiusM = Anchor.RadiusM;
			TravelTowns.Add(Site);
		}
	}
	ApplyTownFacilities(LevelInfo);	// 世界のレベルでなければ、仮の場面の施設のままと記録するだけ
	// 足場の悪い所（ぬかるみ・岩場）：いまの世界の ID と合う領域だけを、人物の仕組みへ渡す（作り直すたびに入れ替える。合うものが無ければ空）。
	if (UEvsUnitSubsystem* FootingUnits = World->GetSubsystem<UEvsUnitSubsystem>())
	{
		FootingUnits->SetFootingAreas(EvsFootingData::Select(Master->Get().Footing, LevelInfo ? LevelInfo->WorldId : FString(TEXT("minimal"))));
	}
	TerrainWorldId = LevelInfo ? LevelInfo->WorldId : FString(TEXT("minimal"));
	RegisterMountains();
	if (LevelInfo)
	{
		const FString AnchorId = Scenario.AnchorTown.IsEmpty() ? LevelInfo->StartTownId : Scenario.AnchorTown;
		if (Scenario.AnchorTown.IsEmpty() && LevelInfo->bHasScenarioField)
		{
			// 仮の場面は、始めの町の外の開けた所にまとめて置く（利用者の決定。DEC-143）。
			ScenarioOrigin = LevelInfo->ScenarioFieldM;
			UE_LOG(LogEvsGame, Display, TEXT("世界 %s のレベルで始めます：仮の場面の中心 (%.0f, %.0f)"), *LevelInfo->WorldId, ScenarioOrigin.X, ScenarioOrigin.Y);
		}
		else if (const FEvsTownAnchor* Anchor = LevelInfo->FindTown(AnchorId))
		{
			ScenarioOrigin = Anchor->PlazaM;
			UE_LOG(LogEvsGame, Display, TEXT("世界 %s のレベルで始めます：基準の町 %s（%s）の広場 (%.0f, %.0f)"), *LevelInfo->WorldId, *Anchor->TownId, *Anchor->Name, Anchor->PlazaM.X, Anchor->PlazaM.Y);
		}
		else
		{
			UE_LOG(LogEvsGame, Warning, TEXT("基準の町 %s が世界情報にありません。原点を基準にします"), *AnchorId);
		}
	}

	// 主人公の出発点。高さは地面の高さのサブシステム（世界のレベルでは歩く面の高さの表）から。
	const UEvsGroundSubsystem* StartGround = World->GetSubsystem<UEvsGroundSubsystem>();
	FVector2D StartM = ScenarioOrigin + Scenario.PlayerStart;
	// 遊びの試験（-EvsPlayTest）は、仮の場面の手順を確かめるので、仮の場面で始める。
	if (CVarChapterStart.GetValueOnGameThread() != 0 && !EvsPlayTest::IsRequested())
	{
		// 「はじめから」は第 1 章の町で始める（DEC-318）。その町が無い世界では仮の場面のまま。
		const FEvsChapterDef* First = EvsChapter::Find(Master->Get().Chapters, EvsChapter::FirstChapter);
		FVector2D TownM;
		if (First && GetChapterTownCenterM(*First, TownM))
		{
			StartM = TownM + First->Start;
			UE_LOG(LogEvsGame, Display, TEXT("はじめからは第 %d 章「%s」の町 %s で始めます (%.0f, %.0f)"), First->Number, *First->Title, *First->Town, StartM.X, StartM.Y);
		}
	}
	StartLocation = FVector(StartM.X * 100.0, StartM.Y * 100.0,
		LevelInfo && StartGround && StartGround->HasTerrain() ? StartGround->GetGroundZ(StartM.X * 100.0, StartM.Y * 100.0) : Sampler.BaseHeight(StartM.X, StartM.Y) * 100.0);
	PlayerStart = World->SpawnActor<APlayerStart>(StartLocation + FVector(0.0, 0.0, 120.0), FRotator::ZeroRotator);
	bSceneBuilt = true;
}

AActor* AEvsGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	if (PlayerStart)
	{
		return PlayerStart;
	}
	return Super::ChoosePlayerStart_Implementation(Player);
}

void AEvsGameMode::RegisterBehaviors()
{
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Units || !Master)
	{
		return;
	}
	// 種類ごとの見た目（DEC-178・391）。
	const TArray<FEvsUnitTypeDef>& Types = Master->Get().UnitTypes;
	for (int32 Index = 0; Index < Types.Num(); ++Index)
	{
		static const TCHAR* Names[] = { TEXT("Cube"), TEXT("Sphere"), TEXT("Cylinder"), TEXT("Cone") };
		for (int32 Shape = 0; Shape < UE_ARRAY_COUNT(Names); ++Shape)
		{
			if (Types[Index].VisualShape == Names[Shape])
			{
				FEvsTypeVisual Visual;
				Visual.Shape = static_cast<EEvsShape>(Shape);
				Visual.Color = Types[Index].VisualColor;
				Visual.Scale = FMath::Max(0.2f, Types[Index].VisualScale);
				Visual.Model = Types[Index].VisualModel;
				Visual.ModelHeightM = Types[Index].VisualModelHeightM;
				Units->SetTypeVisual(Index, Visual);
			}
		}
	}
	// 行動ブロックの「いちばん近い敵の種類が」のため、種類の番号 → ID を渡す（DEC-196）。
	TArray<FName> TypeIds;
	for (const FEvsUnitTypeDef& Type : Types)
	{
		TypeIds.Add(Type.Id);
	}
	Units->SetTypeIds(TypeIds);
	// 編集中のプログラム（始めは GameData/behaviors.json の写し、読み込んだ後は保存した内容）を登録する。
	const UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this);
	for (const FEvsBehaviorProgram& Program : Edit ? Edit->GetPrograms() : Master->Get().Behaviors)
	{
		TArray<FString> Errors;
		if (Units->RegisterBehaviorProgram(Program, Errors) == INDEX_NONE)
		{
			for (const FString& Error : Errors)
			{
				UE_LOG(LogEvsGame, Error, TEXT("行動プログラムを登録できません: %s"), *Error);
			}
		}
	}
}

int32 AEvsGameMode::FindBehaviorIndex(const FString& Name) const
{
	const UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	return Units ? Units->FindBehaviorProgram(Name) : INDEX_NONE;
}

void AEvsGameMode::ApplyTownFacilities(const AEvsWorldInfo* LevelInfo)
{
	UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Master || !LevelInfo || Master->Get().Towns.Towns.Num() == 0)
	{
		// 世界のレベルでない（試験の小さな世界など）か、町のデータが無い：仮の場面の施設のまま。
		UE_LOG(LogEvsGame, Display, TEXT("施設は仮の場面のもの（scenario_minimal.json）を使います（%s）"), LevelInfo ? TEXT("towns.json が空か、ありません") : TEXT("世界のレベルではありません"));
		return;
	}
	TArray<EvsTownData::FTownRef> WorldTowns;
	for (const FEvsTownAnchor& Anchor : LevelInfo->Towns)
	{
		EvsTownData::FTownRef Ref;
		Ref.Id = FName(*Anchor.TownId);
		Ref.Name = Anchor.Name;
		Ref.PlazaM = Anchor.PlazaM;
		Ref.InnDoorsM = Anchor.InnDoorsM;
		Ref.ShopDoorsM = Anchor.ShopDoorsM;
		Ref.HallDoorsM = Anchor.HallDoorsM;
		WorldTowns.Add(Ref);
	}
	const EvsTownData::FBuildResult Result = EvsTownData::Build(Master->Get().Towns, WorldTowns, StartTownId, Master->GetLoadedServices());
	for (const FString& Warning : Result.Warnings)
	{
		UE_LOG(LogEvsGame, Warning, TEXT("町のデータ: %s"), *Warning);
	}
	UE_LOG(LogEvsGame, Display, TEXT("%s"), *Result.Summary);
	if (Result.bUseTownData)
	{
		TArray<FEvsServiceDef> All = Result.Services;
		All.Append(EvsTownData::FarPierServices(Master->Get().Towns, LevelInfo->WorldId));	// 町でない桟橋（DEC-459）
		Master->SetActiveServices(All);
	}
}

void AEvsGameMode::SpawnServices()
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	if (!Master)
	{
		return;
	}
	for (AEvsServicePoint* Old : Services)
	{
		if (Old)
		{
			Old->Destroy();
		}
	}
	Services.Reset();
	for (AEvsPier* Old : Piers)
	{
		if (Old)
		{
			Old->Destroy();
		}
	}
	Piers.Reset();
	for (const FEvsServiceDef& Def : Master->Get().Scenario.Services)
	{
		const FVector2D PlaceM = GetServicePositionM(Def);
		FVector Location(PlaceM.X * 100.0, PlaceM.Y * 100.0, 0.0);
		Location.Z = (Ground && Ground->HasTerrain() ? Ground->GetGroundZ(Location.X, Location.Y) : 0.0) + 110.0;
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AEvsServicePoint* Point = GetWorld()->SpawnActor<AEvsServicePoint>(Location, FRotator::ZeroRotator, Params))
		{
			Point->Setup(Def);
			Services.Add(Point);
		}
		if (Def.Kind == EEvsServiceKind::Pier && Def.Pier.Drawn && Ground && Ground->HasTerrain())
		{
			if (AEvsPier* Pier = GetWorld()->SpawnActor<AEvsPier>(FVector(PlaceM.X * 100.0, PlaceM.Y * 100.0, 0.0), FRotator::ZeroRotator, Params))
			{
				Pier->Setup(Def, PlaceM, [Ground](double XCm, double YCm) { return Ground->GetGroundZ(XCm, YCm); });
				Piers.Add(Pier);
			}
		}
	}
}

void AEvsGameMode::SpawnTalkers()
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	if (!Master)
	{
		return;
	}
	for (const FEvsTalkerDef& Def : Master->Get().Scenario.Talkers)
	{
		// 町・ダンジョン・神殿に立つ人：それが無い世界（仮の世界・試験の世界）では出さない。
		FVector2D BaseM;
		if (!FindPlaceBaseM(Def.Town, Def.Dungeon, Def.Spot, Def.Place, BaseM))
		{
			continue;
		}
		if (Def.Town.IsEmpty() && Def.Dungeon.IsEmpty() && !Def.NearService.IsNone())
		{
			// 施設のそばに立つ人（いずみの詩人）：その施設が無い世界（町のデータを使わない試験の世界など）では出さない。
			const FEvsServiceDef* Near = Master->Get().Scenario.Services.FindByPredicate([&Def](const FEvsServiceDef& S) { return S.Id == Def.NearService; });
			if (!Near)
			{
				continue;
			}
			BaseM = GetServicePositionM(*Near);
		}
		FVector Location((BaseM.X + Def.Location.X) * 100.0, (BaseM.Y + Def.Location.Y) * 100.0, 0.0);
		Location.Z = (Ground && Ground->HasTerrain() ? Ground->GetGroundZ(Location.X, Location.Y) : 0.0) + 90.0;
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AEvsTalker* Talker = GetWorld()->SpawnActor<AEvsTalker>(Location, FRotator::ZeroRotator, Params))
		{
			Talker->Setup(Def);
			Talkers.Add(Talker);
		}
	}
}

void AEvsGameMode::StartPlay()
{
	// 行動プログラムは、人物を出す前に登録しておく。
	RegisterBehaviors();
	// ここで各アクターの BeginPlay が呼ばれ、主人公が人物として登録される。
	Super::StartPlay();
	if (!bSceneBuilt)
	{
		return;
	}
	LogLandingSpots();	// 人と施設を出した後に、町ごとの降りる所を確かめる（DEC-341）
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	if (Units)
	{
		if (!Units->GetLeaderActor())
		{
			// 主人公のいないワールド（自動試験）では、出発点を主人公の位置として扱う。
			Units->SetLeaderLocation(StartLocation);
		}
		Units->OnUnitDied.AddUObject(this, &AEvsGameMode::HandleUnitDied);
		Units->OnCombatEvent.AddUObject(this, &AEvsGameMode::HandleCombatEvent);
	}
	if (UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>())
	{
		Battle->SetRespawnLocation(StartLocation);
		Battle->OnBattleStateChanged.AddUObject(this, &AEvsGameMode::HandleBattleStateChanged);
	}
	SpawnMissingCompanions();
	SpawnEnemies();
	SpawnChests();
	SpawnDungeons();
	SpawnSpecialTerrain();
	SpawnYuriaIsland();
	SpawnServices();
	SpawnTimeGates();
	SpawnTalkers();
	GetWorldTimerManager().SetTimer(QuestGoalTimer, this, &AEvsGameMode::UpdateQuestGoals, 0.25f, true);
	SetupTitleScreen();
	AudioSceneTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		UpdateAudioScene();
		return true;
	}), 0.1f);
	UpdateAudioScene();
	SetupAutoShot();
	if (EvsPlayTest::IsRequested())
	{
		EvsPlayTest::Start(this);
	}
}

void AEvsGameMode::UpdateAudioScene() const
{
	UWorld* World = GetWorld();
	UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this);
	if (!World || !Audio)
	{
		return;
	}
	const UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
	const bool bOnTitle = Flow && Flow->GetState().Screen == EEvsScreen::Title;
	Audio->SetScreen(bOnTitle, bOnTitle && Flow->IsGameOver());
	Audio->SetPlace(!GetCurrentTownId().IsNone());
}

int32 AEvsGameMode::SpawnMissingCompanions()
{
	if (IsMeetingForCheck())
	{
		return 0;	// 敵の見た目を確かめる起動では、敵が隠れないように、仲間を出さない
	}
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsGroundSubsystem* Ground = World ? World->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	if (!Units || !Master || !Party)
	{
		return 0;
	}
	const FVector Around = Units->GetLeaderLocation();
	int32 Spawned = 0;
	int32 Slot = 0;
	for (const FEvsPartyMember& Member : Party->GetRoster().Members)
	{
		if (Member.Protagonist || Member.State != EEvsMemberState::Active)
		{
			continue;
		}
		++Slot;
		if (CompanionUnitByPerson.Contains(Member.PersonId))
		{
			continue;
		}
		int32 TypeIndex = INDEX_NONE;
		const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(Member.UnitType, &TypeIndex);
		if (!Type)
		{
			UE_LOG(LogEvsGame, Error, TEXT("%s の単位の種類「%s」がありません。ワールドへ出せません"), *Member.Name, *Member.UnitType.ToString());
			continue;
		}
		FEvsUnitSpawnParams Params = EvsGameplay::MakeMemberSpawnParams(*Type, TypeIndex, Member, FindBehaviorIndex(EvsParty::BehaviorNameFor(Member, *Type)), Master->Get().Items, Master->Get().Spells, Master->Get().Growth);
		Params.PersonId = Member.PersonId;
		Params.Team = EEvsTeam::Ally;
		const FVector2D Offset = ScatterOffset(Slot, 400.f);
		// 水やダンジョンの壁の中には出さず、主人公の足元へ出す（物語の途中で、狭い所でも加わる。DEC-461）。
		const FVector2D At = FVector2D(Around) + Offset;
		const bool bFree = IsFreeForParty(At) && (!Ground || !Ground->IsBarrierObstructing(FVector2D(Around), At));
		Params.Location = bFree ? FVector(At.X, At.Y, Around.Z) : Around;
		if (Ground && Ground->HasTerrain())
		{
			Params.Location.Z = Ground->GetGroundZ(Params.Location.X, Params.Location.Y);
		}
		const int32 NewUnitId = Units->SpawnUnit(Params);
		if (NewUnitId != 0)
		{
			CompanionUnitByPerson.Add(Member.PersonId, NewUnitId);
			++Spawned;
		}
	}
	SyncPartyOrders();	// 組・1 人への号令を、出した人物にも効かせる（DEC-171）
	return Spawned;
}

bool AEvsGameMode::AddPersonToRoster(int32 PersonId, bool bSpawn)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsPersonDef* Person = Master ? Master->Get().People.FindByPredicate([PersonId](const FEvsPersonDef& P) { return P.PersonId == PersonId; }) : nullptr;
	if (!Party || !Person || EvsParty::Find(Party->GetRoster(), PersonId))
	{
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	FString Error;
	if (!EvsParty::AddMember(Roster, *Person, Error))
	{
		UE_LOG(LogEvsGame, Error, TEXT("仲間を加えられません: %s"), *Error);
		return false;
	}
	Party->SetRoster(Roster);
	if (bSpawn)
	{
		SpawnMissingCompanions();
	}
	UE_LOG(LogEvsGame, Display, TEXT("%s が仲間に加わりました"), *Person->Name);
	return true;
}

bool AEvsGameMode::SetMemberAway(int32 PersonId)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (!Party)
	{
		return false;
	}
	SyncPoisonToRoster();	// 戻ったとき、毒の重さを離れたときのままにする
	FEvsPartyRoster Roster = Party->GetRoster();
	FString Error;
	if (!EvsParty::SetAway(Roster, PersonId, Error))
	{
		UE_LOG(LogEvsGame, Warning, TEXT("離脱させられません: %s"), *Error);
		return false;
	}
	Party->SetRoster(Roster);
	if (const int32* UnitId = CompanionUnitByPerson.Find(PersonId))
	{
		if (Units)
		{
			Units->DespawnUnit(*UnitId);
		}
		CompanionUnitByPerson.Remove(PersonId);
	}
	SyncPartyOrders();
	return true;
}

bool AEvsGameMode::ReturnMember(int32 PersonId)
{
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Party)
	{
		return false;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	FString Error;
	if (!EvsParty::ReturnFromAway(Roster, PersonId, Error))
	{
		UE_LOG(LogEvsGame, Warning, TEXT("戻せません: %s"), *Error);
		return false;
	}
	Party->SetRoster(Roster);
	SpawnMissingCompanions();
	// 毒のまま離れた人は、毒のまま戻る。
	const FEvsPartyMember* Member = EvsParty::Find(Roster, PersonId);
	UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>();
	if (const int32 UnitId = FindCompanionUnitId(PersonId); Units && UnitId != 0 && Member->PoisonLevel > 0)
	{
		Units->AddUnitStatus(UnitId, EEvsStatusKind::Poison, 1.f, static_cast<float>(Member->PoisonLevel));
	}
	return true;
}

int32 AEvsGameMode::ReapplyChapterJoiners()
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Progress || !Master)
	{
		return 0;
	}
	TArray<int32> People;
	EvsChapter::CollectJoiners(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, [Progress](FName Flag) { return Progress->HasFlag(Flag); }, People);
	int32 Added = 0;
	for (const int32 PersonId : People)
	{
		Added += AddPersonToRoster(PersonId, false) ? 1 : 0;
	}
	return Added;
}

void AEvsGameMode::SpawnEnemies()
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	if (!Units || !Master)
	{
		return;
	}
	// 世界のレベルの世界情報（世界の文書）の群れと、仮の場面の群れを、両方出す（利用者の決定 2026-12-08。DEC-287）。
	TArray<EvsEnemySource::FPlacedGroup> Groups;
	EnemySource = EvsEnemySource::Resolve(LevelEnemyGroups, Master->Get().Scenario.EnemyGroups, ScenarioOrigin, Groups);
	EnemyGroupCount = Groups.Num();
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	UE_LOG(LogEvsGame, Display, TEXT("敵の群れの出どころ：%s（群れ %d）"), EvsEnemySource::SourceName(EnemySource), EnemyGroupCount);
	for (const EvsEnemySource::FPlacedGroup& Group : Groups)
	{
		int32 TypeIndex = INDEX_NONE;
		const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(Group.UnitType, &TypeIndex);
		if (!Type)
		{
			if (Group.bFromWorld)
			{
				UE_LOG(LogEvsGame, Warning, TEXT("世界の文書の敵の群れの種類「%s」が unit_types.json にありません。この群れは出しません"), *Group.UnitType.ToString());
			}
			continue;
		}
		if (!Type->DefeatFlag.IsNone() && Progress && Progress->HasFlag(Type->DefeatFlag))
		{
			continue;	// 倒したら二度と出ない敵（星の巨人。DEC-457）
		}
		if (Group.bFromWorld && IsDungeonBossType(Group.UnitType))
		{
			// ボスは決まったダンジョンに 1 体だけ（DEC-355）。世界の文書の群れにいる同じ敵は出さない（DEC-462）。
			UE_LOG(LogEvsGame, Display, TEXT("ボスの種類「%s」の群れ（%.0f, %.0f）は出しません"), *Group.UnitType.ToString(), Group.CenterM.X, Group.CenterM.Y);
			continue;
		}
		const int32 BehaviorIndex = FindBehaviorIndex(Type->Behavior);
		// 群れで出す敵（イルガルーン：8〜12 体）は、場面に書いた数が群れの範囲に入らなければ、群れの数にする（仕様書 05.07.04）。
		const int32 PackSeed = FMath::RoundToInt(Group.PackSeedBase.X * 7.f + Group.PackSeedBase.Y * 13.f);
		// 大きい体の敵（中ボス）は、置いた数に関わらず 1 体だけ出す（利用者の指示。DEC-425）。
		const int32 GroupCount = EvsCombat::BigBodyExtraCm(Type->RadiusM * 100.f) > 0.f ? 1 : EvsTrait::PackCount(Type->PackMin, Type->PackMax, Group.Count, PackSeed);
		for (int32 Index = 0; Index < GroupCount; ++Index)
		{
			FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(*Type, TypeIndex, 1, BehaviorIndex);
			Params.Team = EEvsTeam::Enemy;
			EvsGameplay::AddSpells(Params, *Type, Master->Get().Spells);	// ロック・フレイアは魔法を唱える（DEC-182 の変更。説明書の伝承 4 の N）
			const FVector2D Offset = ScatterOffset(Index, Group.SpreadM * 100.f);
			Params.Location = FVector(Group.CenterM.X * 100.0 + Offset.X, Group.CenterM.Y * 100.0 + Offset.Y, 0.0);
			if (Ground && Ground->HasTerrain())
			{
				Params.Location.Z = Ground->GetGroundZ(Params.Location.X, Params.Location.Y);
			}
			const int32 SpawnedId = Units->SpawnUnit(Params);
			if (Type->DamageTakenScale != 1.f)
			{
				Units->SetUnitDamageTakenScale(SpawnedId, Type->DamageTakenScale);	// 無敵の敵（DEC-230）
			}
			// 倒せない・状態異常と即死が効かない（ラゴンの影。DEC-365）。ふつうの種類は既定の値のまま。
			Units->SetUnitSealTraits(SpawnedId, Type->Unkillable, Type->StatusImmune, Type->ChargeSec, Type->HitMaxHpRatio);
		}
	}
}

void AEvsGameMode::SpawnChests()
{
	UWorld* World = GetWorld();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	if (!Master)
	{
		return;
	}
	// 世界の宝箱と仮の場面の宝箱を両方出す（DEC-289）。出せない世界の宝箱は、理由を警告に出して飛ばす。
	TSet<FName> ItemIds;
	for (const FEvsItemDef& Item : Master->Get().Items)
	{
		ItemIds.Add(Item.Id);
	}
	// 町やダンジョンの中に置く場面の宝箱（DEC-460）は、場面の基準からのずれに直す。その町やダンジョンが無い世界では出さない。
	TArray<FEvsChestDef> ScenarioChests;
	for (const FEvsChestDef& Def : Master->Get().Scenario.Chests)
	{
		FVector2D BaseM;
		if (FindPlaceBaseM(Def.Town, Def.Dungeon, Def.Spot, NAME_None, BaseM))
		{
			ScenarioChests.Add_GetRef(Def).Location = BaseM + Def.Location - ScenarioOrigin;
		}
	}
	TArray<FEvsChestDef> Defs;
	TArray<FString> Skipped;
	EvsChestSource::Resolve(LevelChests, ScenarioChests, ScenarioOrigin, ItemIds, Defs, Skipped);
	EvsChestSource::DropDeadOpenFlags(Defs, Master->Get().UnitTypes, Skipped);
	for (const FString& Reason : Skipped)
	{
		UE_LOG(LogEvsGame, Warning, TEXT("%s"), *Reason);
	}
	if (LevelChests.Num() > 0)
	{
		UE_LOG(LogEvsGame, Display, TEXT("宝箱：世界の宝箱 %d と仮の場面の宝箱 %d から、%d を出します"), LevelChests.Num(), ScenarioChests.Num(), Defs.Num());
	}
	for (const FEvsChestDef& Def : Defs)
	{
		FVector Location((ScenarioOrigin.X + Def.Location.X) * 100.0, (ScenarioOrigin.Y + Def.Location.Y) * 100.0, 0.0);
		if (Ground && Ground->HasTerrain())
		{
			Location.Z = Ground->GetGroundZ(Location.X, Location.Y);
		}
		Location.Z += 30.0;
		if (AEvsChest* Chest = World->SpawnActor<AEvsChest>(Location, FRotator::ZeroRotator))
		{
			Chest->Setup(Def);
			Chests.Add(Chest);
		}
	}
}

void AEvsGameMode::HandleCombatEvent(EEvsCombatEvent Event)
{
	UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this);
	if (!Audio)
	{
		return;
	}
	switch (Event)
	{
	case EEvsCombatEvent::EnemyHit: Audio->RequestCue(TEXT("EnemyHit")); break;
	case EEvsCombatEvent::AllyHurt: Audio->RequestCue(TEXT("AllyHurt")); break;
	case EEvsCombatEvent::Spell: Audio->RequestCue(TEXT("Spell")); break;
	default: break;
	}
}

void AEvsGameMode::HandleUnitDied(const FEvsUnitDeath& Death)
{
	// 章の敵を倒した（DEC-325）：印を立てる。手順は UpdateChapter が進める。
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	FName LostFoe;
	if (const TPair<FName, double>* Lost = ChapterFoeLost.Find(Death.UnitId))
	{
		LostFoe = Lost->Key;	// 消えたのを先に見つけていた番人
		ChapterFoeLost.Remove(Death.UnitId);
	}
	for (TPair<FName, int32>& Pair : ChapterFoeUnits)
	{
		if (((Pair.Value != 0 && Pair.Value == Death.UnitId) || Pair.Key == LostFoe) && Master && Progress)
		{
			Pair.Value = Pair.Value == Death.UnitId ? 0 : Pair.Value;
			for (const FEvsChapterDef& Chapter : Master->Get().Chapters.Chapters)
			{
				for (const FEvsChapterFoeDef& Foe : Chapter.Foes)
				{
					if (Foe.Id == Pair.Key)
					{
						Progress->SetFlag(Foe.Flag);
						UE_LOG(LogEvsGame, Display, TEXT("章の敵 %s を倒しました（印 %s）"), *Foe.Id.ToString(), *Foe.Flag.ToString());
					}
				}
			}
		}
	}
	// 倒したら二度と出ない敵（DEC-457）：印を立て、その印で開く宝箱の見た目を直して知らせる。
	if (Death.Team == EEvsTeam::Enemy && Master && Progress && Master->Get().UnitTypes.IsValidIndex(Death.TypeIndex))
	{
		const FName Flag = Master->Get().UnitTypes[Death.TypeIndex].DefeatFlag;
		if (!Flag.IsNone() && !Progress->HasFlag(Flag))
		{
			Progress->SetFlag(Flag);
			bool bUnlocked = false;
			for (AEvsChest* Chest : Chests)
			{
				if (Chest && Chest->GetOpenFlag() == Flag)
				{
					Chest->RefreshVisual();
					bUnlocked = true;
				}
			}
			if (bUnlocked)
			{
				if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
				{
					Notice->Post(TEXT("奥で、宝箱のふたが動いた"));	// 【仮】の文（手引き 36）
				}
			}
		}
	}
	HandleDungeonBossDied(Death.UnitId);
	if (Death.Team == EEvsTeam::Ally && Death.PersonId > 0)
	{
		CompanionUnitByPerson.Remove(Death.PersonId);
	}
}

void AEvsGameMode::HandleBattleStateChanged(bool bInBattle)
{
	if (bInBattle)
	{
		return;
	}
	// 戦闘で名簿から外れた傭兵（雇い直せる）への号令を、人物の側の表からも消す（仕様書 06.03.03）。
	SyncPartyOrders();
	// 傭兵だけ、戦闘の後に自分で体力が最大まで戻り、毒が消える（原作どおり。DEC-229）。物語の仲間と主人公はそのまま。
	{
		UWorld* World = GetWorld();
		UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
		const UEvsPartySubsystem* RosterParty = GetGameSubsystem<UEvsPartySubsystem>(this);
		if (Units && RosterParty)
		{
			for (const FEvsPartyMember& Member : RosterParty->GetRoster().Members)
			{
				const int32 UnitId = EvsParty::RecoversAfterBattle(Member) ? FindMemberUnitId(*this, World, Member) : 0;
				float Hp = 0.f;
				float MaxHp = 0.f;
				if (UnitId != 0 && Units->GetUnitHealth(UnitId, Hp, MaxHp) && Hp > 0.f)
				{
					Units->SetUnitHealth(UnitId, MaxHp);
					Units->CureUnitPoison(UnitId, TNumericLimits<int32>::Max());
				}
			}
		}
	}
	// 戦闘不能の仲間は、戦闘が終わっても戻らない。マジックギルドで生き返らせる（原作どおり。DEC-174）。
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const int32 Down = Party ? EvsParty::CountByState(Party->GetRoster(), EEvsMemberState::Down) : 0;
	UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this);
	if (Down > 0 && Notice)
	{
		Notice->Post(FString::Printf(TEXT("戦闘不能の仲間が %d 人いる（マジックギルドで生き返らせる）"), Down));
	}
}

void AEvsGameMode::ResetForNewGame()
{
	if (UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this))
	{
		Party->ResetToInitial();
	}
	if (UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this))
	{
		Inventory->SetState(FEvsInventoryState());
	}
	if (UEvsQuestSubsystem* Quests = GetGameSubsystem<UEvsQuestSubsystem>(this))
	{
		Quests->ResetToInitial();
	}
	if (UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this))
	{
		Progress->SetFlags({});
		Progress->PlayTimeSec = 0.0;
		Progress->TimeOfDayHours = 8.0;
		Progress->DayIndex = 0;
		Progress->ChapterId = EvsChapter::FirstChapter;
		Progress->ChapterStep = 0;
	}
	if (UEvsWorldTimeSubsystem* Time = GetWorld()->GetSubsystem<UEvsWorldTimeSubsystem>())
	{
		Time->OnWorldStateReplaced();	// 天候の固定は保存しないので、はじめからで解く
	}
	if (UEvsBehaviorEditSubsystem* Edit = GetGameSubsystem<UEvsBehaviorEditSubsystem>(this))
	{
		Edit->ResetToMaster();
	}
	RegisterBehaviors();	// 編集で変えたプログラムを、マスターデータのものへ戻して登録し直す
	if (UEvsUnitSubsystem* Units = GetWorld()->GetSubsystem<UEvsUnitSubsystem>())
	{
		Units->SetPartyOrder(EEvsPartyOrder::Follow);
		Units->SetPersonOrders({});
		Units->SetAllySpellsAllowed(true);
	}
	RebuildUnitsFromState();
	if (UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>())
	{
		Battle->CloseCommand();
		Battle->RespawnLeader();
	}
	// 護衛で連れていた人も、置かれた場所へ戻す。
	for (AEvsTalker* Talker : Talkers)
	{
		if (Talker)
		{
			Talker->ResetToHome();
		}
	}
	ResetDialogue();
}

// 仲間ごとの、ワールドの単位ID。主人公は操作する人物の単位、仲間は出した単位。いなければ 0。
int32 EvsGameInternal::FindMemberUnitId(const AEvsGameMode& Mode, UWorld* World, const FEvsPartyMember& Member)
{
	if (Member.Protagonist)
	{
		int32 UnitId = 0;
		for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
		{
			UnitId = It->GetUnitId();
		}
		return UnitId;
	}
	return Mode.FindCompanionUnitId(Member.PersonId);
}

void AEvsGameMode::SyncPoisonToRoster()
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Units || !Party)
	{
		return;
	}
	FEvsPartyRoster Roster = Party->GetRoster();
	bool bChanged = false;
	for (FEvsPartyMember& Member : Roster.Members)
	{
		// ワールドにいない人（離脱中など）は、名簿に残っている値のまま。倒れた人は、毒も抜ける。
		int32 Level = Member.PoisonLevel;
		const int32 UnitId = FindMemberUnitId(*this, World, Member);
		if (UnitId != 0)
		{
			Level = Units->GetUnitPoisonLevel(UnitId);
		}
		else if (Member.State == EEvsMemberState::Down)
		{
			Level = 0;
		}
		if (Level != Member.PoisonLevel)
		{
			Member.PoisonLevel = Level;
			bChanged = true;
		}
	}
	if (bChanged)
	{
		Party->SetRoster(Roster);
	}
}

void AEvsGameMode::ApplyPoisonFromRoster()
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	if (!Units || !Party)
	{
		return;
	}
	for (const FEvsPartyMember& Member : Party->GetRoster().Members)
	{
		if (Member.PoisonLevel <= 0)
		{
			continue;
		}
		const int32 UnitId = FindMemberUnitId(*this, World, Member);
		if (UnitId != 0)
		{
			Units->AddUnitStatus(UnitId, EEvsStatusKind::Poison, 1.f, static_cast<float>(Member.PoisonLevel));	// 毒は時間で消えない形で付く
		}
	}
}

void AEvsGameMode::RebuildUnitsFromState()
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units)
	{
		return;
	}
	ResetGimmicksForLoadedState();
	bRainbowPlanted = false;
	UpdateYuriaIsland();	// 虹の橋の上で記録していても落ちないよう、人を置く前に床を架ける（DEC-460）
	Units->DespawnAllUnits();
	CompanionUnitByPerson.Reset();
	ChapterFoeUnits.Reset();	// 章の敵は UpdateChapterFoes が出し直す
	ChapterFoeLost.Reset();
	ChapterFoeRuns.Reset();
	ResetDungeonBossRuns();	// ボスは UpdateDungeonBosses が、倒していない姿から出し直す
	for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
	{
		It->RegisterUnit();
	}
	if (!Units->GetLeaderActor())
	{
		Units->SetLeaderLocation(StartLocation);
	}
	SpawnMissingCompanions();
	ApplyPoisonFromRoster();	// 読み込みで、毒の人は毒のまま出る（DEC-209）
	// 【暫定】敵は、倒した数に関係なく最初の配置で出し直す（敵の状態は保存していない）。
	SpawnEnemies();
	for (AEvsChest* Chest : Chests)
	{
		if (Chest)
		{
			Chest->RefreshVisual();
		}
	}
}
