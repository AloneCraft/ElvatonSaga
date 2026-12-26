#include "EvsWorldEditorSubsystem.h"
#include "EvsDungeonWfc.h"
#include "EvsPassagePie.h"
#include "EvsPerfRecord.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "EvsWorldCli.h"
#include "Misc/Crc.h"
#include "EvsPaperMapBake.h"
#include "EvsPcgVegetation.h"
#include "EvsTerrainPaint.h"
#include "EvsVegetation.h"
#include "Async/ParallelFor.h"
#include "Landscape.h"
#include "EvsWorldDirty.h"
#include "EvsWorldApplier.h"
#include "EvsMapImportEditor.h"
#include "EvsWorldEdit.h"
#include "EvsWorldEnemies.h"
#include "EvsWorldChestCheck.h"
#include "EvsWorldComplete.h"
#include "HAL/FileManager.h"
#include "EvsWorldGen.h"
#include "EvsWorldActors.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "HAL/IConsoleManager.h"
#include "EvsHandleActor.h"
#include "UObject/ObjectSaveContext.h"
#include "Editor/EditorEngine.h"
#include "Misc/App.h"
#include "Misc/MessageDialog.h"
#include "NavigationSystem.h"
#include "Engine/Selection.h"
#include "EngineUtils.h"
#include "Misc/PackageName.h"
#include "FileHelpers.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"

DEFINE_LOG_CATEGORY(LogEvsEditor);


FString UEvsWorldEditorSubsystem::GetWorldDirectory(const FString& WorldId)
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / WorldId);
}

TArray<FString> UEvsWorldEditorSubsystem::ListWorldIds()
{
	TArray<FString> Folders;
	IFileManager::Get().FindFiles(Folders, *(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData")) / TEXT("*")), false, true);
	TArray<FString> Ids;
	for (const FString& Folder : Folders)
	{
		if (FPaths::FileExists(GetWorldDirectory(Folder) / TEXT("world.json")))
		{
			Ids.Add(Folder);
		}
	}
	Ids.Sort();
	return Ids;
}

FString UEvsWorldEditorSubsystem::SuggestNewWorldId()
{
	for (int32 Number = 2; Number < 10000; ++Number)
	{
		const FString Id = FString::Printf(TEXT("W%d"), Number);
		if (!FPaths::DirectoryExists(GetWorldDirectory(Id)))
		{
			return Id;
		}
	}
	return FString();
}

bool UEvsWorldEditorSubsystem::IsValidNewWorldId(const FString& WorldId, FString& OutError)
{
	// 画面なしの入口と共通の判定（EvsMapImportEditor::ValidateNewWorldId）。
	return EvsMapImportEditor::ValidateNewWorldId(FPaths::ProjectDir() / TEXT("WorldData"), WorldId, OutError);
}

bool UEvsWorldEditorSubsystem::ImportMapImageAsNewWorld(const FString& ImagePath, const FString& WorldId, FString& OutSummary, TArray<FString>& OutErrors, double ArrangeStrength, int64 ArrangeSeed)
{
	// 画面なしの入口（op=importmap）と同じ関数を通す。ID の判定・出力先・失敗時の後片付けはその中。
	FEvsMapImportRequest Request;
	Request.ImagePath = ImagePath;
	Request.WorldId = WorldId;
	Request.Name = WorldId;
	Request.ArrangeStrength = ArrangeStrength;
	Request.ArrangeSeed = ArrangeSeed;
	FString WorldDir;
	const FEvsMapImportResult Result = EvsMapImportEditor::ImportMapImageAsNewWorld(FPaths::ProjectDir() / TEXT("WorldData"), Request, WorldDir);
	OutSummary = Result.MakeSummary();
	if (!Result.bOk)
	{
		OutErrors.Append(Result.Errors);
		return false;
	}
	return OpenWorld(WorldId, OutErrors);
}

bool UEvsWorldEditorSubsystem::OpenWorld(const FString& WorldId, TArray<FString>& OutErrors)
{
	ClearPending();
	AppliedDoc.Reset();	// 開き直したら、最初の反映は全部を作り直す
	FEvsWorldDoc Loaded;
	if (!EvsWorldDocIO::Load(GetWorldDirectory(WorldId), Loaded, OutErrors))
	{
		return false;
	}
	if (Loaded.World.WorldId != WorldId)
	{
		OutErrors.Add(FString::Printf(TEXT("フォルダー名（%s）と worldId（%s）が一致しません"), *WorldId, *Loaded.World.WorldId));
		return false;
	}
	// 開いたときに一度だけ補完して持つ（DEC-142）。補完は門・自動の街路と建物に、文書の発番の番号から ID を付ける。
	// 補完の前の形のまま持つと、断られた編集や取り消しで発番の番号だけ進んだとき、同じ文書から違う ID が付き、計画ハッシュが変わってしまう。
	// 補完は 2 回目から何も変えない（受入 P5）ので、ここで固めれば以後の計画ハッシュは文書だけで決まる。
	EvsWorldComplete::Complete(Loaded);
	Doc = MoveTemp(Loaded);
	bOpen = true;
	bDirty = false;
	Revision = 0;
	SavedDoc = Doc;
	ClearUndo();
	LastCheck = FEvsCheckReport();
	OnDocChanged.Broadcast();
	return true;
}

FString UEvsWorldEditorSubsystem::GetWorldLevelPath(const FString& WorldId)
{
	return TEXT("/Game/Evs/Maps/L_EvsWorld_") + WorldId;
}

bool UEvsWorldEditorSubsystem::CreateNewWorld(const FString& WorldId, const FString& DisplayName, int32 SizeM, int64 Seed, bool bPromptSaveCurrent, FString& OutSummary, TArray<FString>& OutErrors)
{
	FString IdError;
	if (!IsValidNewWorldId(WorldId, IdError))
	{
		OutErrors.Add(IdError);
		return false;
	}
	if (SizeM != 4032)
	{
		OutErrors.Add(FString::Printf(TEXT("広さ %d m の世界は作れません。M1 でレベルへ反映できる広さは 4032m だけです（広い世界は「マップを広げる」で検査だけ行います）"), SizeM));
		return false;
	}
	const FString LevelPath = GetWorldLevelPath(WorldId);
	if (FPackageName::DoesPackageExist(LevelPath))
	{
		OutErrors.Add(FString::Printf(TEXT("同じ名前のレベル %s がすでにあります（上書きしません）"), *LevelPath));
		return false;
	}
	if (bPromptSaveCurrent && !FEditorFileUtils::SaveDirtyPackages(true, true, false))
	{
		OutErrors.Add(TEXT("いまのレベルの保存を取りやめたので、新しい世界は作りませんでした"));
		return false;
	}

	// 1. 空の意味データを書いて開く。
	FEvsWorldDoc NewDoc;
	NewDoc.World.WorldId = WorldId;
	NewDoc.World.Name = DisplayName.IsEmpty() ? WorldId : DisplayName;
	NewDoc.World.Seed = Seed;
	NewDoc.World.SizeM = SizeM;
	TArray<FString> Errors;
	const FString Directory = GetWorldDirectory(WorldId);
	if (!EvsWorldDocOps::Validate(NewDoc, Errors) || !EvsWorldDocIO::Save(Directory, NewDoc, Errors) || !OpenWorld(WorldId, Errors))
	{
		IFileManager::Get().DeleteDirectory(*Directory, false, true);
		OutErrors.Append(Errors);
		return false;
	}

	if (!BuildLevelForOpenWorld(LevelPath, OutErrors))
	{
		return false;
	}
	OutSummary = FString::Printf(TEXT("新しい世界 %s（%s、%d m 四方、種 %lld）を作り、レベル %s に保存しました"), *WorldId, *NewDoc.World.Name, SizeM, Seed, *LevelPath);
	return true;
}

bool UEvsWorldEditorSubsystem::BuildLevelForOpenWorld(const FString& LevelPath, TArray<FString>& OutErrors)
{
	UWorld* World = FillLevelForOpenWorld(true, OutErrors);
	if (!World)
	{
		return false;
	}
	if (!UEditorLoadingAndSavingUtils::SaveMap(World, LevelPath))
	{
		OutErrors.Add(FString::Printf(TEXT("レベル %s を保存できません"), *LevelPath));
		return false;
	}
	return true;
}

UWorld* UEvsWorldEditorSubsystem::FillLevelForOpenWorld(bool bWriteLandscape, TArray<FString>& OutErrors)
{
	// 新しいレベルに光源を置く（生成物の印は付けない。全再生成でも消さない）。
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!World)
	{
		OutErrors.Add(TEXT("新しいレベルを作れません"));
		return nullptr;
	}
	if (ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(FVector(0.0, 0.0, 50000.0), FRotator(-40.0, 135.0, 0.0)))
	{
		Sun->SetActorLabel(TEXT("EVS_Sun"));
		Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		if (UDirectionalLightComponent* Light = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
		{
			Light->SetAtmosphereSunLight(true);
		}
	}
	if (ASkyLight* Sky = World->SpawnActor<ASkyLight>(FVector(0.0, 0.0, 60000.0), FRotator::ZeroRotator))
	{
		Sky->SetActorLabel(TEXT("EVS_SkyLight"));
		Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		Sky->GetLightComponent()->bRealTimeCapture = true;
	}
	if (AActor* Atmosphere = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator))
	{
		USkyAtmosphereComponent* Component = NewObject<USkyAtmosphereComponent>(Atmosphere, TEXT("SkyAtmosphere"));
		Atmosphere->SetRootComponent(Component);
		Atmosphere->AddInstanceComponent(Component);
		Component->RegisterComponent();
		Atmosphere->SetActorLabel(TEXT("EVS_SkyAtmosphere"));
	}
	if (AExponentialHeightFog* Fog = World->SpawnActor<AExponentialHeightFog>(FVector(0.0, 0.0, 2000.0), FRotator::ZeroRotator))
	{
		Fog->SetActorLabel(TEXT("EVS_Fog"));
	}

	// 全再生成（Landscape・世界情報も置く）。
	AppliedDoc.Reset();
	const FEvsApplyResult Applied = ApplyToLevel(bWriteLandscape);
	if (!Applied.bOk)
	{
		OutErrors.Add(TEXT("反映できません：") + Applied.Error);
		return nullptr;
	}
	EvsWorldApplier::WriteGroundGrid(World, Doc);	// ゲームの人物が歩く面の高さ（DEC-143）
	return World;
}

namespace
{
	// いまのコミットの印。Git の中のファイルを読むだけ（分からなければ空）。
	FString EvsReadCommitMark()
	{
		const FString Git = FPaths::ProjectDir() / TEXT(".git");
		FString Head;
		if (!FFileHelper::LoadFileToString(Head, *(Git / TEXT("HEAD"))))
		{
			return FString();
		}
		Head.TrimStartAndEndInline();
		if (Head.RemoveFromStart(TEXT("ref: ")))
		{
			FString Commit;
			return FFileHelper::LoadFileToString(Commit, *(Git / Head)) ? Commit.TrimStartAndEnd() : FString();
		}
		return Head;
	}
}

FString UEvsWorldEditorSubsystem::JudgeBuildWorld(const FString& WorldId, bool bWriteLandscape, double TotalSeconds)
{
	if (!bWriteLandscape || WorldId != TEXT("W1"))
	{
		return TEXT("not_judged");
	}
	return TotalSeconds <= BuildWorldLimitSeconds ? TEXT("pass") : TEXT("fail");
}

bool UEvsWorldEditorSubsystem::MeasureBuildWorld(const FString& WorldId, bool bWriteLandscape, const FString& OutDir, FString& OutFile, FString& OutSummary, TArray<FString>& OutErrors)
{
	if (!OpenWorld(WorldId, OutErrors))
	{
		return false;
	}
	const double Start = FPlatformTime::Seconds();
	if (!FillLevelForOpenWorld(bWriteLandscape, OutErrors))
	{
		return false;
	}
	const double Total = FPlatformTime::Seconds() - Start;

	const TSharedRef<FJsonObject> Seconds = MakeShared<FJsonObject>();
	Seconds->SetNumberField(TEXT("plan"), LastApply.PlanSeconds);
	Seconds->SetNumberField(TEXT("height"), LastApply.HeightSeconds);
	Seconds->SetNumberField(TEXT("merge"), LastApply.MergeSeconds);
	Seconds->SetNumberField(TEXT("actors"), LastApply.ActorSeconds);
	Seconds->SetNumberField(TEXT("apply"), LastApply.TotalSeconds);
	Seconds->SetNumberField(TEXT("total"), Total);	// 反映の後の検査と、歩く面の高さの書き込みも入る
	FEvsPerfCondition Condition;
	EvsPerf::FillEnvironment(Condition);
	const TSharedRef<FJsonObject> Environment = MakeShared<FJsonObject>();
	Environment->SetStringField(TEXT("build"), Condition.Build);
	Environment->SetStringField(TEXT("engine"), Condition.Engine);
	Environment->SetStringField(TEXT("platform"), Condition.Platform);
	Environment->SetStringField(TEXT("cpu"), Condition.Cpu);
	Environment->SetStringField(TEXT("gpu"), Condition.Gpu);
	Environment->SetNumberField(TEXT("cores"), Condition.Cores);
	Environment->SetBoolField(TEXT("rendering"), Condition.bRendering);
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("world"), WorldId);
	Root->SetNumberField(TEXT("sizeM"), Doc.World.SizeM);
	Root->SetStringField(TEXT("planHash"), LastApply.PlanHash);
	Root->SetBoolField(TEXT("landscape"), bWriteLandscape);
	const FString Verdict = JudgeBuildWorld(WorldId, bWriteLandscape, Total);
	Root->SetStringField(TEXT("verdict"), Verdict);
	Root->SetNumberField(TEXT("limitSeconds"), BuildWorldLimitSeconds);
	Root->SetStringField(TEXT("at"), FDateTime::Now().ToIso8601());
	Root->SetStringField(TEXT("commit"), EvsReadCommitMark());
	Root->SetObjectField(TEXT("seconds"), Seconds);
	Root->SetObjectField(TEXT("environment"), Environment);

	const FString Dir = OutDir.IsEmpty() ? FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work/Reports/WorldBuildTiming")) : OutDir;
	const FString Base = Dir / FString::Printf(TEXT("%s_%s"), *WorldId, *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")));
	OutFile = Base + TEXT(".json");
	for (int32 Number = 2; FPaths::FileExists(OutFile); ++Number)
	{
		OutFile = FString::Printf(TEXT("%s_%d.json"), *Base, Number);	// 前の記録を上書きしない
	}
	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	FJsonSerializer::Serialize(Root, Writer);
	if (!FFileHelper::SaveStringToFile(Text, *OutFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutErrors.Add(TEXT("計測の記録を書けません：") + OutFile);
		return false;
	}
	OutSummary = FString::Printf(TEXT("%s（%d m）の全再生成：合計 %.1f 秒（計画 %.1f・高さ %.1f・合成 %.1f・生成物 %.1f）。%s。記録 %s"),
		*WorldId, Doc.World.SizeM, Total, LastApply.PlanSeconds, LastApply.HeightSeconds, LastApply.MergeSeconds, LastApply.ActorSeconds,
		Verdict == TEXT("pass") ? TEXT("合格（120 秒以内）") : Verdict == TEXT("fail") ? TEXT("不合格（120 秒を超えた）") : TEXT("判定しない"), *OutFile);
	return true;
}

bool UEvsWorldEditorSubsystem::PlaceScenarioField(FString& OutSummary, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(Base, Plan);
	// 始めの町（世界情報と同じ決め方）。
	TMap<FString, FString> Parent;
	TFunction<FString(const FString&)> Root = [&Parent, &Root](const FString& X) -> FString { const FString* P = Parent.Find(X); return (!P || *P == X) ? X : Root(*P); };
	for (const FEvsTownDef& Town : Doc.Towns) { Parent.Add(Town.Id, Town.Id); }
	for (const FEvsGenStrip& Road : Plan.Highways)
	{
		if (const FEvsConnectionDef* C = Doc.Roads.Connections.FindByPredicate([&Road](const FEvsConnectionDef& X) { return X.Id == Road.OwnerId; }))
		{
			if (Parent.Contains(C->FromTown) && Parent.Contains(C->ToTown)) { Parent[Root(C->FromTown)] = Root(C->ToTown); }
		}
	}
	TMap<FString, int32> GroupSize;
	for (const FEvsTownDef& Town : Doc.Towns) { GroupSize.FindOrAdd(Root(Town.Id))++; }
	const FEvsTownDef* Start = nullptr;
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		if (!Start || GroupSize[Root(Town.Id)] > GroupSize[Root(Start->Id)] || (GroupSize[Root(Town.Id)] == GroupSize[Root(Start->Id)] && (Town.RadiusM > Start->RadiusM || (Town.RadiusM == Start->RadiusM && Town.Id < Start->Id))))
		{
			Start = &Town;
		}
	}
	if (!Doc.Start.TownId.IsEmpty())
	{
		if (const FEvsTownDef* Designated = Doc.FindTown(Doc.Start.TownId)) { Start = Designated; }	// 指定があればそれ（世界情報と同じ）
	}
	if (!Start)
	{
		OutError = TEXT("町がありません");
		return false;
	}
	// 候補の方向：始めの町から出る街道の向き、そのあと 8 方位。
	TArray<FVector2D> Dirs;
	for (const FEvsGenStrip& Road : Plan.Highways)
	{
		if (Road.PointsM.Num() < 2) { continue; }
		const bool bNearStart = FVector2D::Distance(Road.PointsM[0], Start->Center) < FVector2D::Distance(Road.PointsM.Last(), Start->Center);
		const FVector2D Far = bNearStart ? Road.PointsM[FMath::Min(Road.PointsM.Num() - 1, Road.PointsM.Num() / 3)] : Road.PointsM[FMath::Max(0, Road.PointsM.Num() * 2 / 3)];
		if (FVector2D::Distance(bNearStart ? Road.PointsM[0] : Road.PointsM.Last(), Start->Center) < Start->RadiusM + 80.0)
		{
			Dirs.Add((Far - Start->Center).GetSafeNormal());
		}
	}
	const double HalfM = 200.0;	// 仮の場面が広がる範囲（約 360m × 300m）に余裕を足した 400m 四方
	const double Sea = Doc.Terrain.SeaLevelM;
	auto Clear = [&](const FVector2D& C, FString& Why) -> bool
	{
		const double WorldHalf = Doc.World.SizeM * 0.5 - 20.0;
		if (FMath::Abs(C.X) + HalfM > WorldHalf || FMath::Abs(C.Y) + HalfM > WorldHalf) { Why = TEXT("世界の外"); return false; }
		const FBox2D Box(C - FVector2D(HalfM, HalfM), C + FVector2D(HalfM, HalfM));
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			const FVector2D Q(FMath::Clamp(Town.Center.X, Box.Min.X, Box.Max.X), FMath::Clamp(Town.Center.Y, Box.Min.Y, Box.Max.Y));
			if (FVector2D::Distance(Q, Town.Center) < Town.RadiusM + 20.0) { Why = TEXT("町にかかる"); return false; }
		}
		for (const FEvsGenRiver& River : Plan.Rivers)
		{
			for (const FVector2D& P : River.PointsM) { if (Box.ExpandBy(River.WidthM + 20.0).IsInside(P)) { Why = TEXT("川にかかる"); return false; } }
		}
		for (const FEvsGenBuilding& B : Plan.Buildings) { if (Box.ExpandBy(10.0).IsInside(B.WorldPosM)) { Why = TEXT("建物にかかる"); return false; } }
		for (const FEvsGenStrip& Street : Plan.Streets) { for (const FVector2D& P : Street.PointsM) { if (Box.IsInside(P)) { Why = TEXT("街路にかかる"); return false; } } }
		double Low = TNumericLimits<double>::Max(), High = TNumericLimits<double>::Lowest();
		for (double Y = Box.Min.Y; Y <= Box.Max.Y + 1e-6; Y += 20.0)
		{
			for (double X = Box.Min.X; X <= Box.Max.X + 1e-6; X += 20.0)
			{
				const double H = Terrain.HeightM(X, Y);
				Low = FMath::Min(Low, H);
				High = FMath::Max(High, H);
			}
		}
		if (Low < Sea + 1.5) { Why = TEXT("海にかかる"); return false; }
		if (High - Low > 25.0) { Why = FString::Printf(TEXT("高さの差 %.0fm"), High - Low); return false; }
		return true;
	};
	FVector2D Found = FVector2D::ZeroVector;
	bool bFound = false;
	TArray<FString> Tried;
	// 始めの町、次に同じ組（街道で行き来できる）のほかの町（半径の大きい順）の周りを、街道の向き → 16 方位、町の端から 220〜700m で試す。
	TArray<const FEvsTownDef*> Around;
	Around.Add(Start);
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		if (&Town != Start && Root(Town.Id) == Root(Start->Id)) { Around.Add(&Town); }
	}
	Around.StableSort([Start](const FEvsTownDef& A, const FEvsTownDef& B) { return (&A == Start) != (&B == Start) ? &A == Start : A.RadiusM > B.RadiusM; });
	for (int32 K = 0; K < 16; ++K) { Dirs.Add(FVector2D(FMath::Cos(K * UE_DOUBLE_PI / 8.0), FMath::Sin(K * UE_DOUBLE_PI / 8.0))); }
	for (const FEvsTownDef* Town : Around)
	{
		for (const FVector2D& Dir : Dirs)
		{
			for (double Extra = 220.0; Extra <= 700.0 && !bFound; Extra += 60.0)
			{
				const FVector2D C = Town->Center + Dir * (Town->RadiusM + Extra);
				FString Why;
				if (Clear(C, Why)) { Found = C; bFound = true; Start = Town; }
				else if (Tried.Num() < 12) { Tried.Add(Why); }
			}
			if (bFound) { break; }
		}
		if (bFound) { break; }
	}
	if (!bFound)
	{
		OutError = FString::Printf(TEXT("町 %s の近くに開けた所が見つかりません（%s）"), *Start->Id, *FString::Join(Tried, TEXT("・")));
		return false;
	}
	const FVector2D Center = EvsWorldDocOps::QuantizePoint(Found);
	const bool bOk = EditDoc([&](FEvsWorldDoc& D)
	{
		D.Protect.Areas.RemoveAll([](const FEvsProtectArea& A) { return A.Name == EvsWorldApplier::ScenarioFieldName(); });
		FEvsProtectArea Area;
		Area.Id = EvsWorldDocOps::IssueId(D, TEXT("PRT"));
		Area.Name = EvsWorldApplier::ScenarioFieldName();
		Area.Polygon = { Center + FVector2D(-HalfM, -HalfM), Center + FVector2D(HalfM, -HalfM), Center + FVector2D(HalfM, HalfM), Center + FVector2D(-HalfM, HalfM) };
		Area.KeepTerrain = false;
		Area.NoRoad = false;
		Area.NoVegetation = true;
		Area.NoBuilding = true;
		D.Protect.Areas.Add(Area);
		return true;
	}, OutError);
	if (bOk)
	{
		OutSummary = FString::Printf(TEXT("仮の場面を、町 %s（%s）の外 (%.0f, %.0f) に置きました（%.0fm 四方、植生なし・建物なし）"), *Start->Id, *Start->Name, Center.X, Center.Y, HalfM * 2.0);
	}
	return bOk;
}

bool UEvsWorldEditorSubsystem::BuildWorldLevel(const FString& WorldId, bool bOverwrite, FString& OutSummary, TArray<FString>& OutErrors)
{
	if (WorldId == TEXT("T1"))
	{
		// T1 は正本なので、そのレベルも作らない（試験は写しで行う）。
		OutErrors.Add(TEXT("T1 のレベルは作りません（正本の世界）"));
		return false;
	}
	const FString LevelPath = GetWorldLevelPath(WorldId);
	if (FPackageName::DoesPackageExist(LevelPath) && !bOverwrite)
	{
		OutErrors.Add(FString::Printf(TEXT("レベル %s がすでにあります（作り直すときは上書きを指定してください）"), *LevelPath));
		return false;
	}
	if (!OpenWorld(WorldId, OutErrors) || !BuildLevelForOpenWorld(LevelPath, OutErrors))
	{
		return false;
	}
	OutSummary = FString::Printf(TEXT("世界 %s のレベル %s を作りました（町 %d・計画 %s）"), *WorldId, *LevelPath, Doc.Towns.Num(), *LastApply.PlanHash.Left(8));
	return true;
}

namespace
{
	// 汚れ範囲のうち、地面の高さが本当に変わった所だけを残す。街道の範囲は大きな囲みの四角なので、そのままだと変わらない所まで書き直してしまう。
	void EvsKeepChangedHeights(const FEvsWorldDoc& Before, const FEvsGenPlan& PlanBefore, const FEvsWorldDoc& After, const FEvsGenPlan& PlanAfter, FEvsDirtyArea& InOut)
	{
		const FEvsTerrainSampler SamplerBefore = Before.MakeTerrainSampler();
		const FEvsTerrainSampler SamplerAfter = After.MakeTerrainSampler();
		const FEvsGenTerrain GroundBefore(SamplerBefore, PlanBefore);
		const FEvsGenTerrain GroundAfter(SamplerAfter, PlanAfter);
		const double Half = After.World.SizeM * 0.5;
		const double Spacing = After.World.GridSpacingM;
		const double CellM = Spacing * 32.0;
		TArray<FBox2D> Cells;
		TSet<FIntPoint> Seen;
		for (const FBox2D& Rect : InOut.Rects)
		{
			for (int32 X = FMath::FloorToInt32((Rect.Min.X + Half) / CellM); X * CellM - Half < Rect.Max.X; ++X)
			{
				for (int32 Y = FMath::FloorToInt32((Rect.Min.Y + Half) / CellM); Y * CellM - Half < Rect.Max.Y; ++Y)
				{
					bool bSeen = false;
					Seen.Add(FIntPoint(X, Y), &bSeen);
					if (!bSeen)
					{
						const FVector2D Min(X * CellM - Half, Y * CellM - Half);
						Cells.Add(FBox2D(Min, Min + FVector2D(CellM, CellM)));
					}
				}
			}
		}
		TArray<uint8> Changed;
		Changed.SetNumZeroed(Cells.Num());
		ParallelFor(Cells.Num(), [&](int32 Index)
		{
			for (int32 I = 0; I <= 32 && !Changed[Index]; ++I)
			{
				for (int32 J = 0; J <= 32; ++J)
				{
					const double X = Cells[Index].Min.X + I * Spacing;
					const double Y = Cells[Index].Min.Y + J * Spacing;
					if (FMath::Abs(GroundBefore.HeightM(X, Y) - GroundAfter.HeightM(X, Y)) > 1.0e-4)
					{
						Changed[Index] = 1;
						break;
					}
				}
			}
		});
		InOut.Rects.Reset();
		for (int32 Index = 0; Index < Cells.Num(); ++Index)
		{
			if (Changed[Index])
			{
				InOut.Rects.Add(Cells[Index]);
			}
		}
		InOut.AreaFraction = InOut.Rects.Num() * CellM * CellM / FMath::Square(static_cast<double>(After.World.SizeM));
	}

	// 植生のタイルのうち、置く物か、その足もとの高さが本当に変わったものだけを残す。
	bool EvsKeepChangedTiles(UWorld* World, const FEvsWorldDoc& Before, const FEvsGenPlan& PlanBefore, const FEvsWorldDoc& After, const FEvsGenPlan& PlanAfter, FEvsDirtyArea& InOut, FString& OutError)
	{
		const FEvsTerrainSampler SamplerBefore = Before.MakeTerrainSampler();
		const FEvsTerrainSampler SamplerAfter = After.MakeTerrainSampler();
		const FEvsGenTerrain GroundBefore(SamplerBefore, PlanBefore);
		const FEvsGenTerrain GroundAfter(SamplerAfter, PlanAfter);
		const TSharedRef<const EvsVegetation::FRules> RulesBefore = MakeShared<EvsVegetation::FRules>(Before, PlanBefore, GroundBefore);
		const TSharedRef<const EvsVegetation::FRules> RulesAfter = MakeShared<EvsVegetation::FRules>(After, PlanAfter, GroundAfter);
		TSet<FIntPoint> Keep;
		for (const FIntPoint& Tile : InOut.Tiles)
		{
			TArray<FEvsVegInstance> A;
			TArray<FEvsVegInstance> B;
			if (!EvsPcgVegetation::GenerateTile(World, RulesBefore, Before.World.Seed, Tile, A, OutError) || !EvsPcgVegetation::GenerateTile(World, RulesAfter, After.World.Seed, Tile, B, OutError))
			{
				return false;
			}
			bool bSame = A.Num() == B.Num();
			for (int32 I = 0; bSame && I < A.Num(); ++I)
			{
				bSame = A[I].Kind == B[I].Kind && A[I].PosM.Equals(B[I].PosM, 1.0e-3) && FMath::IsNearlyEqual(A[I].YawDeg, B[I].YawDeg, 1.0e-3) && FMath::IsNearlyEqual(A[I].Scale, B[I].Scale, 1.0e-4)
					&& FMath::Abs(GroundBefore.HeightM(A[I].PosM.X, A[I].PosM.Y) - GroundAfter.HeightM(B[I].PosM.X, B[I].PosM.Y)) < 1.0e-3;
			}
			if (bSame)
			{
				InOut.ActorIds.Remove(FString::Printf(TEXT("VEG_%d_%d"), Tile.X, Tile.Y));
			}
			else
			{
				Keep.Add(Tile);
			}
		}
		InOut.Tiles = MoveTemp(Keep);
		return true;
	}
}

bool UEvsWorldEditorSubsystem::UpdateWorldLevel(const FString& WorldId, const FString& BeforeDir, bool bSave, FString& OutSummary, TArray<FString>& OutErrors)
{
	const FString LevelPath = GetWorldLevelPath(WorldId);
	if (WorldId == TEXT("T1") || !FPackageName::DoesPackageExist(LevelPath))
	{
		OutErrors.Add(FString::Printf(TEXT("レベル %s を直せません（T1 か、レベルがありません）"), *LevelPath));
		return false;
	}
	FEvsWorldDoc Before;
	if (!EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(BeforeDir), Before, OutErrors))
	{
		return false;
	}
	EvsWorldComplete::Complete(Before);
	UWorld* World = UEditorLoadingAndSavingUtils::LoadMap(LevelPath);
	if (!World || !OpenWorld(WorldId, OutErrors))
	{
		OutErrors.Add(FString::Printf(TEXT("レベル %s か意味データを開けません"), *LevelPath));
		return false;
	}
	const FEvsGenPlan PlanBefore = EvsWorldGen::BuildPlan(Before);
	const FEvsGenPlan PlanAfter = EvsWorldGen::BuildPlan(Doc);

	// いまのレベルが、本当に BeforeDir の意味データから作られた物か。地面の高さが違えば、差分の元にできない。
	TSet<FString> Known;
	for (const FEvsCheckIssue& Issue : EvsWorldApplier::CheckApplied(World, Before, nullptr))
	{
		UE_LOG(LogEvsEditor, Display, TEXT("直す前からある指摘：%s"), *Issue.ToString());
		Known.Add(Issue.ToString());
		if (Issue.CheckId == TEXT("CHK-U3"))
		{
			OutErrors.Add(TEXT("レベルの地面が、渡された前の意味データと合いません：") + Issue.ToString());
		}
	}
	if (OutErrors.Num() > 0)
	{
		return false;
	}
	FEvsDirtyArea Dirty = EvsWorldDirty::Compute(Before, PlanBefore, Doc, PlanAfter);
	if (Dirty.bFull)
	{
		OutErrors.Add(TEXT("差分では入れられない違いです（全再生成が要ります）"));
		return false;
	}
	const int32 RawTiles = Dirty.Tiles.Num();
	EvsKeepChangedHeights(Before, PlanBefore, Doc, PlanAfter, Dirty);
	FString Error;
	if (!EvsKeepChangedTiles(World, Before, PlanBefore, Doc, PlanAfter, Dirty, Error))
	{
		OutErrors.Add(TEXT("植生を比べられません：") + Error);
		return false;
	}

	// 番号だけが変わった建物（自動で建つ建物は、番号を保存していないと、世界の次の番号が進むたびに番号が変わる）。
	// 形も場所も同じなら作り直さず、番号を付け替える。建物に付けた美術を失わないため。
	TMap<FString, FString> Renamed;	// 前の番号 → 新しい番号
	for (const FEvsGenBuilding& Old : PlanBefore.Buildings)
	{
		if (PlanAfter.Buildings.ContainsByPredicate([&Old](const FEvsGenBuilding& B) { return B.Id == Old.Id; }))
		{
			continue;
		}
		const FEvsGenBuilding* New = PlanAfter.Buildings.FindByPredicate([&](const FEvsGenBuilding& B)
		{
			return B.TownId == Old.TownId && B.Type == Old.Type && B.WorldPosM.Equals(Old.WorldPosM, 1.0e-3) && FMath::IsNearlyEqual(B.WorldYawDeg, Old.WorldYawDeg, 1.0e-3)
				&& B.SizeM.Equals(Old.SizeM, 1.0e-3) && B.bHasPad == Old.bHasPad && FMath::IsNearlyEqual(B.PadHeightM, Old.PadHeightM, 1.0e-3)
				&& !PlanBefore.Buildings.ContainsByPredicate([&B](const FEvsGenBuilding& Other) { return Other.Id == B.Id; });
		});
		if (New)
		{
			Renamed.Add(Old.Id, New->Id);
			UE_LOG(LogEvsEditor, Display, TEXT("番号だけを付け替える建物：%s → %s"), *Old.Id, *New->Id);
		}
	}

	// レベルにある生成物の形が、新しい意味データの形と違えば作り直す（生成の仕方そのものが変わった分も、ここで拾う）。
	{
		const FEvsTerrainSampler Sampler = Doc.MakeTerrainSampler();
		const FEvsGenTerrain Ground(Sampler, PlanAfter);
		const TMap<FString, FString> Hashes = EvsWorldGen::ActorInputHashes(PlanAfter, Ground);
		TSet<FString> Present;
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			if (const FString* NewId = Renamed.Find(It->SemanticId))
			{
				const FString OldId = It->SemanticId;
				Dirty.ActorIds.Remove(OldId);
				Dirty.ActorIds.Remove(*NewId);
				Present.Add(*NewId);
				if (bSave)
				{
					It->Modify();
					It->SetActorLabel(It->GetActorLabel().Replace(*OldId, **NewId));
					It->SemanticId = *NewId;
					It->InputHash = Hashes.FindRef(*NewId);
				}
				continue;
			}
			Present.Add(It->SemanticId);
			const FString* Hash = Hashes.Find(It->SemanticId);
			const bool bStale = Hash && It->InputHash != *Hash;
			if (bStale)
			{
				Dirty.ActorIds.Add(It->SemanticId);
			}
			if (bStale || (!Hash && Dirty.ActorIds.Contains(It->SemanticId)))
			{
				const FBox Box = It->GetComponentsBoundingBox(true);
				UE_LOG(LogEvsEditor, Display, TEXT("作り直す生成物：%s（%s）　範囲 X %.0f〜%.0f・Y %.0f〜%.0f"), *It->SemanticId, *It->GetActorLabel(), Box.Min.X * 0.01, Box.Max.X * 0.01, Box.Min.Y * 0.01, Box.Max.Y * 0.01);
			}
		}
		for (const TPair<FString, FString>& Pair : Hashes)
		{
			if (!Present.Contains(Pair.Key) && !Dirty.ActorIds.Contains(Pair.Key))
			{
				Dirty.ActorIds.Add(Pair.Key);
			}
		}
	}
	for (const FBox2D& Rect : Dirty.Rects)
	{
		UE_LOG(LogEvsEditor, Verbose, TEXT("書き直す地面：X %.0f〜%.0f・Y %.0f〜%.0f"), Rect.Min.X, Rect.Max.X, Rect.Min.Y, Rect.Max.Y);
	}
	FBox2D All(ForceInit);
	for (const FBox2D& Rect : Dirty.Rects) { All += Rect; }
	OutSummary = FString::Printf(TEXT("世界 %s：地面 %d 区画（世界の %.2f%%。X %.0f〜%.0f・Y %.0f〜%.0f）・植生のタイル %d（調べたのは %d）・生成物の候補 %d"),
		*WorldId, Dirty.Rects.Num(), Dirty.AreaFraction * 100.0, All.Min.X, All.Max.X, All.Min.Y, All.Max.Y, Dirty.Tiles.Num(), RawTiles, Dirty.ActorIds.Num());
	if (!bSave)
	{
		return true;
	}

	LastApply = EvsWorldApplier::ApplyIncremental(World, Doc, Dirty);
	if (!LastApply.bOk)
	{
		OutErrors.Add(TEXT("反映できません：") + LastApply.Error);
		return false;
	}
	// 仮の色付けは分類の色なので、分類が変わったら塗り直す。美術の材質が付いていれば触らない。
	if (ALandscape* Landscape = EvsWorldApplier::FindLandscape(World); Landscape && Landscape->LandscapeMaterial && Landscape->LandscapeMaterial->GetName().StartsWith(TEXT("EVS_TerrainPaint_Temp")))
	{
		EvsTerrainPaint::ApplyToLandscape(Landscape, Doc.TerrainMaskData.Get(), static_cast<double>(Doc.World.SizeM));
	}
	LastApply.PostIssues = EvsWorldApplier::CheckApplied(World, Doc, &Dirty);
	LastApply.PostIssues.Append(EvsWorldApplier::CheckApplied(World, Doc, nullptr));
	for (const FEvsCheckIssue& Issue : LastApply.PostIssues)
	{
		if (!Known.Contains(Issue.ToString()))
		{
			OutErrors.AddUnique(TEXT("反映の後の検査：") + Issue.ToString());
		}
	}
	if (OutErrors.Num() > 0)
	{
		return false;
	}
	EvsWorldApplier::SetAppliedRevision(World, Revision);
	EvsWorldApplier::WriteGroundGrid(World, Doc);
	AppliedDoc = Doc;
	TGuardValue<bool> SavingGuard(bSavingWorld, true);
	if (!UEditorLoadingAndSavingUtils::SaveMap(World, LevelPath))
	{
		OutErrors.Add(FString::Printf(TEXT("レベル %s を保存できません"), *LevelPath));
		return false;
	}
	OutSummary += FString::Printf(TEXT("。保存しました（計画 %s）"), *LastApply.PlanHash.Left(8));
	return true;
}

bool UEvsWorldEditorSubsystem::SaveWorld(TArray<FString>& OutErrors)
{
	if (!bOpen)
	{
		OutErrors.Add(TEXT("世界を開いていません"));
		return false;
	}
	if (!EvsWorldDocIO::Save(GetWorldDirectory(Doc.World.WorldId), Doc, OutErrors))
	{
		return false;
	}
	// 開いているレベルがこの世界のレベルなら、一緒に保存する（意味データだけ・レベルだけが新しくなる状態を作らない）。
	if (UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr)
	{
		const bool bOwnLevel = World->GetOutermost()->GetName() == GetWorldLevelPath(Doc.World.WorldId);
		if (bOwnLevel)
		{
			EvsWorldApplier::WriteGroundGrid(World, Doc);	// ゲームの人物が歩く面の高さ（DEC-143）
		}
		TGuardValue<bool> SavingGuard(bSavingWorld, true);
		if (bOwnLevel && !UEditorLoadingAndSavingUtils::SaveMap(World, GetWorldLevelPath(Doc.World.WorldId)))
		{
			OutErrors.Add(TEXT("意味データは保存しましたが、レベルを保存できません"));
			return false;
		}
	}
	bDirty = false;
	SavedDoc = Doc;
	OnDocChanged.Broadcast();
	return true;
}

void UEvsWorldEditorSubsystem::CloseWorld()
{
	CancelNavCheck();
	NavCheck = FEvsNavCheckState();
	ClearPending();
	ClearHandles();
	AppliedDoc.Reset();
	Doc = FEvsWorldDoc();
	bOpen = false;
	bDirty = false;
	SavedDoc.Reset();
	ClearUndo();
	LastCheck = FEvsCheckReport();
	OnDocChanged.Broadcast();
}

void UEvsWorldEditorSubsystem::MarkChanged()
{
	++Revision;
	bDirty = DiffersFromSaved();
	OnDocChanged.Broadcast();
}

bool UEvsWorldEditorSubsystem::DiffersFromSaved() const
{
	if (!SavedDoc.IsSet())
	{
		return true;
	}
	// 発番の番号（nextSerial）は取り消しても戻さない（04）。保存していない番号はファイルに残らないので、比べない。
	FEvsWorldDoc A = Doc;
	FEvsWorldDoc B = SavedDoc.GetValue();
	A.World.NextSerial = 0;
	B.World.NextSerial = 0;
	return !FEvsWorldDoc::StaticStruct()->CompareScriptStruct(&A, &B, PPF_None);
}

void UEvsWorldEditorSubsystem::PushUndo(FEvsWorldDoc&& Before)
{
	UndoStack.Add(MoveTemp(Before));
	if (UndoStack.Num() > MaxUndoDepth)
	{
		UndoStack.RemoveAt(0);
	}
	RedoStack.Reset();	// 新しい編集をしたら、やり直せる先は無くなる
}

void UEvsWorldEditorSubsystem::ClearUndo()
{
	UndoStack.Reset();
	RedoStack.Reset();
}

bool UEvsWorldEditorSubsystem::Undo(FString& OutError)
{
	ClearPending();
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	if (UndoStack.Num() == 0)
	{
		OutError = TEXT("取り消せる操作がありません");
		return false;
	}
	// nextSerial は戻さない。取り消した操作で発番した番号も欠番にする（実装仕様 04）。
	const int32 Serial = Doc.World.NextSerial;
	FEvsWorldDoc Previous = UndoStack.Pop();
	RedoStack.Add(MoveTemp(Doc));
	Doc = MoveTemp(Previous);
	Doc.World.NextSerial = FMath::Max(Doc.World.NextSerial, Serial);
	MarkChanged();
	return true;
}

bool UEvsWorldEditorSubsystem::Redo(FString& OutError)
{
	ClearPending();
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	if (RedoStack.Num() == 0)
	{
		OutError = TEXT("やり直せる操作がありません");
		return false;
	}
	const int32 Serial = Doc.World.NextSerial;
	FEvsWorldDoc Next = RedoStack.Pop();
	UndoStack.Add(MoveTemp(Doc));
	Doc = MoveTemp(Next);
	Doc.World.NextSerial = FMath::Max(Doc.World.NextSerial, Serial);
	MarkChanged();
	return true;
}

int32 FEvsCheckReport::CountErrors() const
{
	int32 Count = 0;
	for (const FEvsCheckIssue& Issue : Issues)
	{
		Count += Issue.Severity == EEvsCheckSeverity::Error ? 1 : 0;
	}
	return Count;
}

int32 FEvsCheckReport::CountWarnings() const
{
	return Issues.Num() - CountErrors();
}

namespace EvsEditorSubsystemImpl
{
	// 文書の制約（CHK-01・02）→ 生成の計画に対する検査、の順。制約違反があれば計画の検査には進まず、誤りとして返す。未確認の一覧も添える。
	FEvsCheckReport MakeCheckReport(const FEvsWorldDoc& Doc)
	{
		FEvsCheckReport Report;
		Report.bRan = true;
		Report.NotRun = EvsWorldCheck::ListNotRun();
		TArray<FString> DocErrors;
		if (!EvsWorldDocOps::Validate(Doc, DocErrors))
		{
			for (const FString& Message : DocErrors)
			{
				FEvsCheckIssue Issue;
				Issue.CheckId = TEXT("CHK-01");
				Issue.Severity = EEvsCheckSeverity::Error;
				Issue.TargetId = Doc.World.WorldId;
				Issue.Message = Message;
				Report.Issues.Add(Issue);
			}
			return Report;
		}
		// 参照の切れ・種類違い・別の町を指す参照（CHK-01 の詳しい版）。あれば計画の検査には進まない（22.16.01「生成前に検査する」）。
		Report.Issues = EvsWorldCheck::CheckReferences(Doc);
		if (Report.Issues.Num() > 0)
		{
			return Report;
		}
		Report.Issues = EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
		// 敵の群れ（enemies.json）：種類が図鑑にあるか、町の円の中か。群れが無ければ何も足さない。
		Report.Issues.Append(EvsWorldEnemies::CheckWithDefaultTypes(Doc));
		// 宝箱（chests.json）：品が items.json にあるか。宝箱が無ければ何も足さない。
		Report.Issues.Append(EvsWorldChestCheck::CheckWithDefaultItems(Doc));
		return Report;
	}

	FString IssueKey(const FEvsCheckIssue& Issue)
	{
		return Issue.CheckId + TEXT("|") + Issue.TargetId + TEXT("|") + FString::Join(Issue.RelatedIds, TEXT(","));
	}
}

const FEvsCheckReport& UEvsWorldEditorSubsystem::RunCheck()
{
	LastCheck = bOpen ? EvsEditorSubsystemImpl::MakeCheckReport(Doc) : FEvsCheckReport();
	LastCheck.bRan = true;
	if (!bOpen)
	{
		LastCheck.NotRun = EvsWorldCheck::ListNotRun();
	}
	return LastCheck;
}

bool UEvsWorldEditorSubsystem::CommitEdit(FEvsWorldDoc&& Before, FString& OutError)
{
	// 編集の後の文書も補完して持つ（DEC-142）。編集の操作は補完した写しへ当てるが、操作の後には補完しないので、
	// そのままだと橋の一覧などが古いまま残る（町を川の反対側へ動かすと、消えた橋が文書に残り、新しい橋が書かれなかった）。
	EvsWorldComplete::Complete(Doc);
	FEvsCheckReport After = EvsEditorSubsystemImpl::MakeCheckReport(Doc);
	if (After.HasError())
	{
		TSet<FString> Existing;
		for (const FEvsCheckIssue& Issue : EvsEditorSubsystemImpl::MakeCheckReport(Before).Issues)
		{
			if (Issue.Severity == EEvsCheckSeverity::Error)
			{
				Existing.Add(EvsEditorSubsystemImpl::IssueKey(Issue));
			}
		}
		TArray<FString> Shown;
		int32 NewErrors = 0;
		for (const FEvsCheckIssue& Issue : After.Issues)
		{
			if (Issue.Severity == EEvsCheckSeverity::Error && !Existing.Contains(EvsEditorSubsystemImpl::IssueKey(Issue)))
			{
				++NewErrors;
				if (Shown.Num() < 3)
				{
					Shown.Add(Issue.ToString());
				}
			}
		}
		if (NewErrors > 0)
		{
			// 保留案と修正候補：新しい誤りだけから候補を作る（もともとある誤りの候補は出さない）。
			TArray<FEvsCheckIssue> NewIssues;
			for (const FEvsCheckIssue& Issue : After.Issues)
			{
				if (Issue.Severity == EEvsCheckSeverity::Error && !Existing.Contains(EvsEditorSubsystemImpl::IssueKey(Issue)))
				{
					NewIssues.Add(Issue);
				}
			}
			Fixes = EvsWorldFix::Suggest(Doc, NewIssues);
			Pending = Doc;
			LastCheck = MoveTemp(After);	// 何が悪かったか分かるよう、断った編集の結果を検査の一覧に残す（文書は変わらない）
			const int32 Serial = Doc.World.NextSerial;
			Doc = MoveTemp(Before);
			Doc.World.NextSerial = FMath::Max(Doc.World.NextSerial, Serial);	// 発番した番号は欠番にする
			OutError = FString::Printf(TEXT("検査で誤りが出るため、この編集は断りました（文書は変えていません）：%s%s"), *FString::Join(Shown, TEXT(" / ")),
				NewErrors > Shown.Num() ? *FString::Printf(TEXT(" ほか %d 件"), NewErrors - Shown.Num()) : TEXT(""));
			return false;
		}
	}
	LastCheck = MoveTemp(After);
	ClearPending();	// 次の編集で保留案を捨てる（実装仕様 04）
	PushUndo(MoveTemp(Before));
	MarkChanged();
	return true;
}

void UEvsWorldEditorSubsystem::ClearPending()
{
	Pending.Reset();
	Fixes.Reset();
}

bool UEvsWorldEditorSubsystem::ApplyFix(int32 FixIndex, FString& OutError)
{
	if (!bOpen || !Pending.IsSet() || !Fixes.IsValidIndex(FixIndex))
	{
		OutError = TEXT("使える修正候補がありません");
		return false;
	}
	FEvsWorldDoc Candidate = Pending.GetValue();
	if (!EvsWorldFix::Apply(Candidate, Fixes[FixIndex], OutError))
	{
		return false;
	}
	// 候補を当てた文書を、ふつうの編集と同じく検査する（断られたら、新しい保留案と候補に置き換わる）。
	Candidate.World.NextSerial = FMath::Max(Candidate.World.NextSerial, Doc.World.NextSerial);
	FEvsWorldDoc Before = MoveTemp(Doc);
	Doc = MoveTemp(Candidate);
	return CommitEdit(MoveTemp(Before), OutError);
}

TArray<FEvsPendingOutline> UEvsWorldEditorSubsystem::GetPendingOutlines() const
{
	TArray<FEvsPendingOutline> Out;
	if (!bOpen || !Pending.IsSet())
	{
		return Out;
	}
	const FEvsWorldDoc& Tried = Pending.GetValue();
	const FEvsGenPlan TriedPlan = EvsWorldGen::BuildPlan(Tried);
	const FEvsGenPlan NowPlan = EvsWorldGen::BuildPlan(Doc);
	const FEvsTerrainSampler Base = Tried.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(Base, TriedPlan);
	for (const FEvsTownDef& Town : Tried.Towns)
	{
		const FEvsTownDef* Now = Doc.FindTown(Town.Id);
		if (Now && FVector2D::Distance(Now->Center, Town.Center) < 0.01 && FMath::Abs(Now->RadiusM - Town.RadiusM) < 0.01)
		{
			continue;
		}
		FEvsPendingOutline Outline;
		Outline.bTown = true;
		Outline.Id = Town.Id;
		Outline.CenterM = FVector(Town.Center.X, Town.Center.Y, Terrain.HeightM(Town.Center.X, Town.Center.Y));
		Outline.RadiusM = Town.RadiusM;
		Out.Add(Outline);
	}
	for (const FEvsGenBuilding& B : TriedPlan.Buildings)
	{
		const FEvsGenBuilding* Now = NowPlan.Buildings.FindByPredicate([&B](const FEvsGenBuilding& X) { return X.Id == B.Id; });
		if (Now && FVector2D::Distance(Now->WorldPosM, B.WorldPosM) < 0.01 && FMath::Abs(FMath::FindDeltaAngleDegrees(Now->WorldYawDeg, B.WorldYawDeg)) < 0.01)
		{
			continue;
		}
		// 町ごと動いた建物は町の円で分かるので、箱は出さない。
		if (Out.ContainsByPredicate([&B](const FEvsPendingOutline& O) { return O.bTown && O.Id == B.TownId; }))
		{
			continue;
		}
		FEvsPendingOutline Outline;
		Outline.Id = B.Id;
		Outline.CenterM = FVector(B.WorldPosM.X, B.WorldPosM.Y, Terrain.HeightM(B.WorldPosM.X, B.WorldPosM.Y));
		Outline.SizeM = FVector2D(B.SizeM.X, B.SizeM.Y);
		Outline.YawDeg = B.WorldYawDeg;
		Out.Add(Outline);
	}
	return Out;
}

bool UEvsWorldEditorSubsystem::AddBuilding(const FString& TownId, EEvsBuildingType Type, const FVector2D& LocalPos, double LocalYawDeg, FString& OutBuildingId, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	FEvsWorldDoc Before = Doc;
	if (!EvsWorldEdit::AddBuilding(Doc, TownId, Type, LocalPos, LocalYawDeg, OutBuildingId, OutError))
	{
		return false;
	}
	return CommitEdit(MoveTemp(Before), OutError);
}

bool UEvsWorldEditorSubsystem::AddBuildingAtFreeSpot(const FString& TownId, EEvsBuildingType Type, FString& OutBuildingId, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	FVector2D Spot;
	if (!EvsWorldGen::FindFreeSpot(Doc, TownId, Type, Spot))
	{
		OutError = TEXT("町の中に空いている場所がありません");
		return false;
	}
	return AddBuilding(TownId, Type, Spot, 0.0, OutBuildingId, OutError);
}

bool UEvsWorldEditorSubsystem::MoveBuilding(const FString& BuildingId, const FVector2D& NewLocalPos, double NewLocalYawDeg, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	// 写しの上で動かし、街路・自動で並べた建物にかからないことを確かめてから書き戻す（探索で、重なっても動いていたのを見つけた）。
	FEvsWorldDoc Moved = Doc;
	if (!EvsWorldEdit::MoveBuilding(Moved, BuildingId, NewLocalPos, NewLocalYawDeg, OutError) ||
		!EvsWorldGen::CheckManualBuilding(Moved, BuildingId, OutError))
	{
		return false;
	}
	FEvsWorldDoc Before = MoveTemp(Doc);
	Doc = MoveTemp(Moved);
	return CommitEdit(MoveTemp(Before), OutError);
}

bool UEvsWorldEditorSubsystem::RemoveBuilding(const FString& BuildingId, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	FEvsWorldDoc Before = Doc;
	if (!EvsWorldEdit::RemoveBuilding(Doc, BuildingId, OutError))
	{
		return false;
	}
	return CommitEdit(MoveTemp(Before), OutError);
}

bool UEvsWorldEditorSubsystem::MoveTown(const FString& TownId, const FVector2D& NewCenter, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	FEvsWorldDoc Before = Doc;
	if (!EvsWorldEdit::MoveTown(Doc, TownId, NewCenter, OutError))
	{
		return false;
	}
	return CommitEdit(MoveTemp(Before), OutError);
}

bool UEvsWorldEditorSubsystem::EditDoc(TFunctionRef<bool(FEvsWorldDoc&)> Op, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	FEvsWorldDoc Before = Doc;
	if (!Op(Doc))
	{
		Doc = MoveTemp(Before);
		return false;
	}
	return CommitEdit(MoveTemp(Before), OutError);
}

bool UEvsWorldEditorSubsystem::AddTown(const FVector2D& Center, double RadiusM, FString& OutTownId, FString& OutError)
{
	return EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::AddTown(D, Center, RadiusM, OutTownId, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::RemoveTown(const FString& TownId, TArray<FString>& OutRemovedIds, FString& OutError)
{
	return EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::RemoveTown(D, TownId, OutRemovedIds, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::AddConnection(const FString& FromTown, const FString& ToTown, FString& OutConnectionId, FString& OutError)
{
	return EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::AddConnection(D, FromTown, ToTown, OutConnectionId, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::SetTown(const FString& TownId, const EvsWorldEdit::FTownSettings& Settings, FString& OutError)
{
	return EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::SetTown(D, TownId, Settings, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::MoveRiverPoint(const FString& RiverId, int32 Index, const FVector2D& NewPos, FString& OutError)
{
	return EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::MoveRiverPoint(D, RiverId, Index, NewPos, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::RemoveConnection(const FString& ConnectionId, FString& OutError)
{
	return EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::RemoveConnection(D, ConnectionId, OutError); }, OutError);
}

int32 UEvsWorldEditorSubsystem::ClearGenerated()
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	return EvsWorldApplier::ClearGeneratedActors(World);
}

FEvsApplyResult UEvsWorldEditorSubsystem::ApplyToLevel(bool bWriteLandscape)
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	const int32 RevisionAtStart = Revision;	// 04「版と競合」：計算の間に文書が進んだら、その結果を捨てる
	if (!bOpen)
	{
		LastApply = FEvsApplyResult();
		LastApply.Error = TEXT("世界を開いていません");
		return LastApply;
	}
	if (bWriteLandscape && AppliedDoc.IsSet() && EvsWorldApplier::FindLandscape(World))
	{
		// 増分：前に反映した文書との違いから汚れ範囲を求め、そこだけを作り直す。結果は全再生成と同じになる（04「影響範囲の計算」）。
		const FEvsGenPlan Before = EvsWorldGen::BuildPlan(AppliedDoc.GetValue());
		const FEvsGenPlan After = EvsWorldGen::BuildPlan(Doc);
		const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(AppliedDoc.GetValue(), Before, Doc, After);
		LastApply = EvsWorldApplier::ApplyIncremental(World, Doc, Dirty);
		LastApply.bIncremental = !Dirty.bFull;
		LastApply.DirtyFraction = Dirty.bFull ? 1.0 : Dirty.AreaFraction;
		if (LastApply.bOk)
		{
			LastApply.PostIssues = EvsWorldApplier::CheckApplied(World, Doc, &Dirty);
		}
	}
	else
	{
		LastApply = EvsWorldApplier::Apply(World, Doc, bWriteLandscape);
		if (LastApply.bOk && bWriteLandscape)
		{
			LastApply.PostIssues = EvsWorldApplier::CheckApplied(World, Doc, nullptr);
		}
	}
	for (const FEvsCheckIssue& Issue : LastApply.PostIssues)
	{
		UE_LOG(LogEvsEditor, Warning, TEXT("反映の不具合（全再生成で直ります）：%s"), *Issue.ToString());
	}
	if (LastApply.bOk && Revision != RevisionAtStart)
	{
		// 反映は今は一気に行うので起きないが、決まりとして守る。
		LastApply.bOk = false;
		LastApply.Error = FString::Printf(TEXT("反映の間に文書が進みました（revision %d → %d）。この反映を捨てます。もう一度反映してください"), RevisionAtStart, Revision);
		AppliedDoc.Reset();
		return LastApply;
	}
	if (LastApply.bOk)
	{
		EvsWorldApplier::SetAppliedRevision(World, Revision);
	}
	if (LastApply.bOk && bWriteLandscape)
	{
		AppliedDoc = Doc;
		SyncHandles();	// 地面の高さが決まった後に、取っ手を文書へ合わせる
		StartNavCheck(World);	// ナビの組み立てを待ってから CHK-U1（06「反映の順序」7）
	}
	else
	{
		AppliedDoc.Reset();	// 高さを書かなかった：次は全部を作り直す
	}
	return LastApply;
}

void UEvsWorldEditorSubsystem::StartNavCheck(UWorld* World)
{
	CancelNavCheck();
	NavCheck = FEvsNavCheckState();
	if (!World)
	{
		return;
	}
	NavCheck.bPending = true;
	NavCheckWorld = World;
	NavCheckBegin = FPlatformTime::Seconds();
	NavDirtySince = -1.0;
	NavCheckTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UEvsWorldEditorSubsystem::TickNavCheck), 0.25f);
}

void UEvsWorldEditorSubsystem::CancelNavCheck()
{
	if (NavCheckTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(NavCheckTicker);
		NavCheckTicker.Reset();
	}
	NavCheck.bPending = false;
}

bool UEvsWorldEditorSubsystem::TickNavCheck(float DeltaSec)
{
	UWorld* World = NavCheckWorld.Get();
	if (!bOpen || !World || !NavCheck.bPending)
	{
		NavCheckTicker.Reset();
		NavCheck.bPending = false;
		return false;
	}
	const double Now = FPlatformTime::Seconds();
	const double Waited = Now - NavCheckBegin;
	auto Finish = [this, Waited]()
	{
		NavCheck.bPending = false;
		NavCheck.bDone = true;
		NavCheck.WaitedSeconds = Waited;
		NavCheckTicker.Reset();
		for (const FEvsCheckIssue& Issue : NavCheck.Issues)
		{
			UE_LOG(LogEvsEditor, Warning, TEXT("反映の不具合（全再生成で直ります）：%s"), *Issue.ToString());
		}
		UE_LOG(LogEvsEditor, Display, TEXT("CHK-U1：%s（%d 組・待ち %.1f 秒）"), NavCheck.bTimedOut ? TEXT("未確認（ナビの組み立てが 300 秒で終わらない）") : NavCheck.Issues.Num() == 0 ? TEXT("合格") : TEXT("不合格"), NavCheck.Pairs, Waited);
		OnNavCheckDone.Broadcast();
	};
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (Waited > 300.0 || !Nav)
	{
		NavCheck.bTimedOut = true;
		Finish();
		return false;
	}
	if (Nav->IsNavigationBuildingLocked(static_cast<uint8>(~ENavigationBuildLock::NoUpdateInEditor)) || Nav->IsNavigationBuildInProgress())
	{
		NavDirtySince = -1.0;
		return true;	// 読み込み待ちの鍵か、組み立ての途中
	}
	if (Nav->IsNavigationDirty() || !Nav->GetDefaultNavDataInstance())
	{
		// 自動で組み立て直されないとき（エディターの自動更新が切れているなど）は、3 秒待ってから組み立てる。
		NavDirtySince = NavDirtySince < 0.0 ? Now : NavDirtySince;
		if (Now - NavDirtySince > 3.0)
		{
			Nav->Build();
			NavDirtySince = -1.0;
		}
		return true;
	}
	NavCheck.Issues = EvsWorldApplier::CheckNavPaths(World, Doc, NavCheck.Pairs);
	Finish();
	return false;
}

const FEvsPassageReport& UEvsWorldEditorSubsystem::RunPassageCheck(bool bShort)
{
	LastPassage = FEvsPassageReport();
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	FString Applied, Current;
	if (!bOpen || !World || GetLevelState(Applied, Current) != ELevelState::UpToDate)
	{
		LastPassage.Error = TEXT("レベルの生成物が意味データと合っていません。先に反映してください");
		return LastPassage;
	}
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!Nav || Nav->IsNavigationBuildingLocked(static_cast<uint8>(~ENavigationBuildLock::NoUpdateInEditor)))
	{
		LastPassage.Error = TEXT("ナビメッシュを組み立てられません（マップを開いた直後の読み込み待ち）。少し待ってから押してください");
		return LastPassage;
	}
	Nav->Build();
	FEvsPassageSettings Settings;
	Settings.bShort = bShort;
	LastPassage = EvsPassageCheck::Run(World, Doc, Settings);
	return LastPassage;
}

bool UEvsWorldEditorSubsystem::StartPassagePie(bool bShort, TFunction<void(const FEvsPassageReport&)> OnDone, FString& OutError)
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	FString Applied, Current;
	if (!bOpen || !World || GetLevelState(Applied, Current) != ELevelState::UpToDate)
	{
		OutError = TEXT("レベルの生成物が意味データと合っていません。先に反映してください");
		return false;
	}
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!Nav || Nav->IsNavigationBuildingLocked(static_cast<uint8>(~ENavigationBuildLock::NoUpdateInEditor)))
	{
		OutError = TEXT("ナビメッシュを組み立てられません（マップを開いた直後の読み込み待ち）。少し待ってから押してください");
		return false;
	}
	Nav->Build();	// PIE の世界は、この世界の写しから始まる
	FEvsPassageSettings Settings;
	Settings.bShort = bShort;
	TWeakObjectPtr<UEvsWorldEditorSubsystem> Weak(this);
	return EvsPassagePie::Start(Doc, Settings, [Weak, OnDone](const FEvsPassageReport& Report)
	{
		if (UEvsWorldEditorSubsystem* Self = Weak.Get())
		{
			Self->LastPassage = Report;
		}
		if (OnDone)
		{
			OnDone(Report);
		}
	}, OutError);
}

UEvsWorldEditorSubsystem::ELevelState UEvsWorldEditorSubsystem::GetLevelState(FString& OutAppliedHash, FString& OutDocHash) const
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	OutAppliedHash = EvsWorldApplier::AppliedPlanHash(World);
	OutDocHash = bOpen ? EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Doc)) : FString();
	if (OutAppliedHash.IsEmpty() || !EvsWorldApplier::FindLandscape(World))
	{
		return ELevelState::NoGenerated;
	}
	return OutAppliedHash == OutDocHash ? ELevelState::UpToDate : ELevelState::Stale;
}

bool UEvsWorldEditorSubsystem::AdoptLevel()
{
	FString Applied, Current;
	if (!bOpen || GetLevelState(Applied, Current) != ELevelState::UpToDate)
	{
		return false;
	}
	AppliedDoc = Doc;
	SyncHandles();
	return true;
}

FEvsApplyResult UEvsWorldEditorSubsystem::RegenerateAll()
{
	AppliedDoc.Reset();
	return ApplyToLevel(true);
}

// ---------------- UEvsWorldCommandlet ----------------

int32 UEvsWorldCommandlet::Main(const FString& Params)
{
	// 中身は生成コアの EvsWorldCli（試験からも呼べる）。ここは引数を読んで、報告をファイルと記録へ出すだけ。
	TMap<FString, FString> Args;
	for (const TCHAR* Key : { TEXT("world"), TEXT("op"), TEXT("script"), TEXT("mode"), TEXT("size"), TEXT("out"), TEXT("png"), TEXT("image"), TEXT("labels"), TEXT("arrange"), TEXT("arrangeseed"), TEXT("name"), TEXT("root"), TEXT("prefer"), TEXT("seed"), TEXT("tries"), TEXT("floors"), TEXT("rules"), TEXT("enemyRules"), TEXT("chestRules"), TEXT("only"), TEXT("redo"), TEXT("rect"), TEXT("step") })
	{
		FString Value;
		if (FParse::Value(*Params, *(FString(Key) + TEXT("=")), Value, false))	// 「,」で切らない（rect=x0,y0,x1,y1 や、名前の並びのため）
		{
			Args.Add(Key, Value);
		}
	}
	if (FParse::Param(*Params, TEXT("dry")))
	{
		Args.Add(TEXT("dry"), TEXT("1"));
	}
	if (FParse::Param(*Params, TEXT("save")))
	{
		Args.Add(TEXT("save"), TEXT("1"));
	}
	if (FParse::Param(*Params, TEXT("replace")))
	{
		Args.Add(TEXT("replace"), TEXT("1"));
	}
	if (FParse::Param(*Params, TEXT("allowErrors")))
	{
		Args.Add(TEXT("allowErrors"), TEXT("1"));
	}
	const FString WorldsRoot = FPaths::ProjectDir() / TEXT("WorldData");
	if (Args.FindRef(TEXT("op")) == TEXT("dungeon"))
	{
		// ダンジョンの並びを WFC で作り、ファイルへ書く（利用者の決定 2026-12-08）。中身は EvsDungeonWfc::Generate（試験と同じ）。
		// 例：-run=EvsWorld -op=dungeon -name=test_cave [-seed=1] [-tries=50] [-floors=2] [-out=<書き出し先。省略は GameData/dungeons/<name>.json>]
		const FString Name = Args.FindRef(TEXT("name"));
		if (Name.IsEmpty())
		{
			UE_LOG(LogEvsEditor, Error, TEXT("-name=<ダンジョンの ID> が要ります"));
			return 2;
		}
		EvsDungeonWfc::FParams DungeonParams;
		DungeonParams.Id = Name;
		if (Args.Contains(TEXT("floors")) && !EvsDungeonPlacement::ParseFloors(Args.FindRef(TEXT("floors")), DungeonParams.Floors))
		{
			UE_LOG(LogEvsEditor, Error, TEXT("-floors=<階の数> は 1 以上の整数にしてください：%s"), *Args.FindRef(TEXT("floors")));
			return 2;
		}
		const int32 Seed = Args.Contains(TEXT("seed")) ? FCString::Atoi(*Args.FindRef(TEXT("seed"))) : 1;
		const int32 Tries = Args.Contains(TEXT("tries")) ? FCString::Atoi(*Args.FindRef(TEXT("tries"))) : 50;
		FEvsDungeonLayout Layout;
		int32 Used = 0;
		TArray<FString> Errors;
		if (!EvsDungeonWfc::Generate(DungeonParams, Seed, Tries, Layout, Used, Errors))
		{
			UE_LOG(LogEvsEditor, Error, TEXT("ダンジョン %s を %d 回で作れませんでした：%s"), *Name, Tries, *FString::Join(Errors, TEXT("／")));
			return 1;
		}
		const FString OutPath = Args.Contains(TEXT("out")) ? Args.FindRef(TEXT("out"))
			: FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("GameData") / TEXT("dungeons") / (Name + TEXT(".json")));
		FString Json;
		if (!EvsDungeon::ToJson(Layout, Json) || !FFileHelper::SaveStringToFile(Json, *OutPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			UE_LOG(LogEvsEditor, Error, TEXT("ダンジョンの並びを書けません：%s"), *OutPath);
			return 2;
		}
		for (const FString& Row : Layout.Rows)
		{
			UE_LOG(LogEvsEditor, Display, TEXT("%s"), *Row);
		}
		UE_LOG(LogEvsEditor, Display, TEXT("ダンジョン %s を書きました：種 %d（%d 回目）・%d 階・部屋 %d・%s"), *Name, Layout.Seed, Used, EvsDungeon::FloorCount(Layout), EvsDungeon::Spots(Layout).Num(), *OutPath);
		return 0;
	}
	if (Args.FindRef(TEXT("op")) == TEXT("papermap"))
	{
		// 紙の地図を焼く（14.08.04）。生成コアの Run はアセットを作れないので、エディター側の同じ処理（Evs.BakePaperMap と共通）を呼ぶ。
		// 例：-run=EvsWorld -world=W1 -op=papermap -size=4096 -png=<書き出し先> [-activate] [-noasset]
		FEvsPaperMapBakeOptions Options;
		Options.WorldId = Args.FindRef(TEXT("world"));
		if (FCString::Atoi(*Args.FindRef(TEXT("size"))) > 0)
		{
			Options.ImageSize = FCString::Atoi(*Args.FindRef(TEXT("size")));
		}
		Options.PngDir = Args.FindRef(TEXT("png"));
		if (Args.Contains(TEXT("print")))	// 印刷用の PNG の横。-print=0 なら書かない
		{
			Options.PrintImageSize = FCString::Atoi(*Args.FindRef(TEXT("print")));
		}
		Options.bActivate = FParse::Param(*Params, TEXT("activate"));
		// -noasset：見た目を確かめるための PNG だけを書き、アセットもゲームで使う版も変えない。
		Options.bWriteAsset = !FParse::Param(*Params, TEXT("noasset"));
		const FEvsPaperMapBakeResult Baked = EvsPaperMapBake::BakeWorld(FPaths::ConvertRelativePathToFull(WorldsRoot), Options);
		if (!Baked.bOk)
		{
			UE_LOG(LogEvsEditor, Error, TEXT("紙の地図を焼けませんでした：%s"), *Baked.Error);
			return 2;
		}
		UE_LOG(LogEvsEditor, Display, TEXT("%s"), *EvsPaperMapBake::DescribeResult(Baked));
		return 0;
	}
	// 地図画像の取り込み（M1-09）。専用タブのボタンと同じ関数（EvsMapImportEditor::ImportMapImageAsNewWorld）を通る。
	// 例：-run=EvsWorld -op=importmap -image=<PNG> -out=<新しい世界ID> [-labels=<対応表 JSON>] [-arrange=0.5 -arrangeseed=2] [-root=<世界を置く場所。省略は WorldData>] [-report=<JSON>]
	const bool bImportMap = Args.FindRef(TEXT("op")) == TEXT("importmap");
	const FEvsCliResult Result = bImportMap
		? EvsMapImportEditor::RunImportCli(Args.Contains(TEXT("root")) ? Args.FindRef(TEXT("root")) : WorldsRoot, Args)
		: EvsWorldCli::Run(WorldsRoot, Args, [](const FEvsDungeonPlanEntry& Entry, FEvsDungeonLayout& OutLayout, FString& OutError)
		{
			// 世界のダンジョンの並び（DEC-290）：部品の数は表の modules、階の数は表の floors、入口は南の縁のまん中の部品。
			// 種は名前（key）から決める（同じ種だと、同じ大きさのダンジョンがみな同じ形になるため）。
			EvsDungeonWfc::FParams DungeonParams;
			DungeonParams.Id = Entry.Key;
			DungeonParams.ModulesX = Entry.Modules;
			DungeonParams.ModulesY = Entry.Modules;
			DungeonParams.Floors = Entry.Floors;
			DungeonParams.EntranceModuleX = Entry.Modules / 2;
			int32 Used = 0;
			TArray<FString> Errors;
			const int32 StartSeed = 1 + static_cast<int32>(FCrc::StrCrc32(*Entry.Key) % 100000u);
			if (!EvsDungeonWfc::Generate(DungeonParams, StartSeed, 50, OutLayout, Used, Errors))
			{
				OutError = FString::Join(Errors, TEXT("／"));
				return false;
			}
			return true;
		});
	for (const FString& Message : Result.Messages)
	{
		UE_LOG(LogEvsEditor, Display, TEXT("%s"), *Message);
	}
	FString ReportPath;
	if (FParse::Value(*Params, TEXT("report="), ReportPath) && Result.Report.IsValid())
	{
		FString Json;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Json);
		FJsonSerializer::Serialize(Result.Report.ToSharedRef(), Writer);
		if (!FFileHelper::SaveStringToFile(Json, *ReportPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			UE_LOG(LogEvsEditor, Error, TEXT("報告を書けません: %s"), *ReportPath);
			return 2;
		}
	}
	UE_LOG(LogEvsEditor, Display, TEXT("終了コード %d"), Result.ExitCode);
	return Result.ExitCode;
}

// ---- 取っ手（実装仕様 05「取っ手」、DEC-135） ----

void UEvsWorldEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (GEditor)
	{
		EndMoveHandle = GEditor->OnEndObjectMovement().AddUObject(this, &UEvsWorldEditorSubsystem::OnObjectMoved);
	}
	SelectionHandle = USelection::SelectionChangedEvent.AddUObject(this, &UEvsWorldEditorSubsystem::OnSelectionChanged);
	if (GEngine)
	{
		ActorDeletedHandle = GEngine->OnLevelActorDeleted().AddUObject(this, &UEvsWorldEditorSubsystem::OnActorDeleted);
		ActorAddedHandle = GEngine->OnLevelActorAdded().AddUObject(this, &UEvsWorldEditorSubsystem::OnActorAdded);
	}
	PostSaveHandle = FEditorDelegates::PostSaveWorldWithContext.AddUObject(this, &UEvsWorldEditorSubsystem::OnPostSaveWorld);
}

void UEvsWorldEditorSubsystem::Deinitialize()
{
	CancelNavCheck();
	if (GEditor)
	{
		GEditor->OnEndObjectMovement().Remove(EndMoveHandle);
	}
	USelection::SelectionChangedEvent.Remove(SelectionHandle);
	if (GEngine)
	{
		GEngine->OnLevelActorDeleted().Remove(ActorDeletedHandle);
		GEngine->OnLevelActorAdded().Remove(ActorAddedHandle);
	}
	FEditorDelegates::PostSaveWorldWithContext.Remove(PostSaveHandle);
	if (MovedTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(MovedTicker);
		MovedTicker.Reset();
	}
	Super::Deinitialize();
}

namespace EvsEditorSubsystemImpl
{
	struct FHandleSpec
	{
		EEvsHandleKind Kind = EEvsHandleKind::Town;
		FString Id;
		int32 Index = INDEX_NONE;
		FVector2D PosM = FVector2D::ZeroVector;
		double YawDeg = 0.0;
		FVector2D ExtentM = FVector2D::ZeroVector;
	};

	FString HandleKey(EEvsHandleKind Kind, const FString& Id, int32 Index)
	{
		return FString::Printf(TEXT("%d|%s|%d"), static_cast<int32>(Kind), *Id, Index);
	}

	// 文書から、取っ手の一覧を作る。
	TArray<FHandleSpec> MakeHandleSpecs(const FEvsWorldDoc& Doc)
	{
		TArray<FHandleSpec> Out;
		auto Add = [&Out](EEvsHandleKind Kind, const FString& Id, int32 Index, const FVector2D& Pos, double Yaw, const FVector2D& Extent)
		{
			FHandleSpec Spec;
			Spec.Kind = Kind;
			Spec.Id = Id;
			Spec.Index = Index;
			Spec.PosM = Pos;
			Spec.YawDeg = Yaw;
			Spec.ExtentM = Extent;
			Out.Add(Spec);
		};
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			Add(EEvsHandleKind::Town, Town.Id, INDEX_NONE, Town.Center, Town.YawDeg, FVector2D(Town.RadiusM, Town.RadiusM));
			for (const FEvsBuildingDef& B : Town.Buildings)
			{
				if (B.Placement == EEvsPlacement::Auto)
				{
					continue;	// 自動で並べた建物は文書に位置を持たない（計画が決める）
				}
				const FVector Size = EvsWorldDocOps::BuildingSizeM(B.Type);	// 幅（正面）, 奥行, 高さ
				const bool bFixed = B.Placement == EEvsPlacement::WorldFixed;
				const FVector2D Pos = bFixed ? B.WorldPos : EvsWorldDocOps::TownToWorld(Town, B.LocalPos);
				const double Yaw = bFixed ? B.WorldYawDeg : Town.YawDeg + B.LocalYawDeg;
				Add(EEvsHandleKind::Building, B.Id, INDEX_NONE, Pos, Yaw, FVector2D(Size.Y * 0.5, Size.X * 0.5));
			}
		}
		for (const FEvsRiverDef& River : Doc.Sketch.Rivers)
		{
			for (int32 I = 0; I < River.Points.Num(); ++I)
			{
				Add(EEvsHandleKind::RiverPoint, River.Id, I, River.Points[I], 0.0, FVector2D::ZeroVector);
			}
		}
		for (const FEvsMountainDef& M : Doc.Sketch.Mountains)
		{
			Add(EEvsHandleKind::Mountain, M.Id, INDEX_NONE, M.Center, M.YawDeg, M.RadiusM);
		}
		for (const FEvsForestDef& F : Doc.Sketch.Forests)
		{
			Add(EEvsHandleKind::Forest, F.Id, INDEX_NONE, F.Center, F.YawDeg, F.RadiusM);
		}
		for (const FEvsConnectionDef& C : Doc.Roads.Connections)
		{
			for (int32 I = 0; I < C.Waypoints.Num(); ++I)
			{
				Add(EEvsHandleKind::Waypoint, C.Id, I, C.Waypoints[I], 0.0, FVector2D::ZeroVector);
			}
			if (C.HasBridgeAt)
			{
				Add(EEvsHandleKind::Waypoint, C.Id, -2, C.BridgeAt, 0.0, FVector2D::ZeroVector);	// 橋の固定点（添字 -2）
			}
		}
		for (const FEvsProtectArea& Area : Doc.Protect.Areas)
		{
			for (int32 I = 0; I < Area.Polygon.Num(); ++I)
			{
				Add(EEvsHandleKind::ProtectVertex, Area.Id, I, Area.Polygon[I], 0.0, FVector2D::ZeroVector);
			}
		}
		return Out;
	}

	// 取っ手を消す前に、選択から外す（選ばれたまま消さない）。
	void ReleaseHandlesFromSelection(const TArray<AEvsHandleActor*>& ToDestroy)
	{
		if (!GEditor || ToDestroy.Num() == 0)
		{
			return;
		}
		bool bAny = false;
		for (AEvsHandleActor* Handle : ToDestroy)
		{
			if (Handle && Handle->IsSelected())
			{
				GEditor->SelectActor(Handle, false, false);
				bAny = true;
			}
		}
		if (bAny)
		{
			GEditor->NoteSelectionChange();
		}
	}

	// 真下の地面（Landscape・生成物。取っ手は当たりを持たない）の高さ［cm］。当たらなければ平地の基準の高さ。
	double GroundZCm(UWorld* World, const FVector2D& PosM, double FallbackM)
	{
		FHitResult Hit;
		const FVector Top(PosM.X * 100.0, PosM.Y * 100.0, 200000.0);
		if (World && World->LineTraceSingleByChannel(Hit, Top, Top - FVector(0.0, 0.0, 400000.0), ECC_Visibility))
		{
			return Hit.ImpactPoint.Z;
		}
		return FallbackM * 100.0;
	}
}

void UEvsWorldEditorSubsystem::SyncHandles()
{
	using namespace EvsEditorSubsystemImpl;
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World || !bOpen)
	{
		ClearHandles();
		return;
	}
	TMap<FString, AEvsHandleActor*> Existing;
	for (const TWeakObjectPtr<AEvsHandleActor>& Weak : Handles)
	{
		AEvsHandleActor* Handle = Weak.Get();
		if (Handle && Handle->GetWorld() == World)
		{
			Existing.Add(HandleKey(Handle->Kind, Handle->SemanticId, Handle->PointIndex), Handle);
		}
	}
	Handles.Reset();
	for (const FHandleSpec& Spec : MakeHandleSpecs(Doc))
	{
		const FString Key = HandleKey(Spec.Kind, Spec.Id, Spec.Index);
		AEvsHandleActor* Handle = nullptr;
		if (AEvsHandleActor** Found = Existing.Find(Key))
		{
			Handle = *Found;
			Existing.Remove(Key);
		}
		else
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags = RF_Transient;
			TGuardValue<bool> SpawnGuard(bManagingHandles, true);
			Handle = World->SpawnActor<AEvsHandleActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
			if (!Handle)
			{
				continue;
			}
			Handle->SetActorLabel(Spec.Index == INDEX_NONE ? FString::Printf(TEXT("EVS_Handle_%s"), *Spec.Id) : FString::Printf(TEXT("EVS_Handle_%s_%d"), *Spec.Id, Spec.Index));
			Handle->SetFolderPath(TEXT("EVS/取っ手"));
		}
		Handle->Setup(Spec.Kind, Spec.Id, Spec.Index, Spec.PosM, Spec.YawDeg, GroundZCm(World, Spec.PosM, Doc.World.PlainBaseHeightM), Spec.ExtentM);
		// 詳細パネルの値を文書に合わせる（DEC-145）。
		if (const FEvsTownDef* Town = Spec.Kind == EEvsHandleKind::Town ? Doc.FindTown(Spec.Id) : nullptr)
		{
			TArray<double> GateAngles;
			for (const FEvsGateDef& Gate : Town->Gates)
			{
				GateAngles.Add(Gate.AngleDeg);
			}
			Handle->SetGateAngles(GateAngles);
			Handle->TownRadiusM = Town->RadiusM;
			Handle->TownLayout = Town->Layout;
			Handle->TownSeed = Town->Seed;
			Handle->TownBuildingQuota = Town->BuildingQuota;
		}
		if (const FEvsMountainDef* M = Spec.Kind == EEvsHandleKind::Mountain ? Doc.Sketch.Mountains.FindByPredicate([&Spec](const FEvsMountainDef& X) { return X.Id == Spec.Id; }) : nullptr)
		{
			Handle->MountainRadiusM = M->RadiusM;
			Handle->MountainPeakM = M->PeakHeightM;
		}
		if (const FEvsForestDef* F = Spec.Kind == EEvsHandleKind::Forest ? Doc.Sketch.Forests.FindByPredicate([&Spec](const FEvsForestDef& X) { return X.Id == Spec.Id; }) : nullptr)
		{
			Handle->ForestRadiusM = F->RadiusM;
			Handle->ForestDensity = F->Density;
		}
		if (const FEvsRiverDef* R = Spec.Kind == EEvsHandleKind::RiverPoint ? Doc.Sketch.Rivers.FindByPredicate([&Spec](const FEvsRiverDef& X) { return X.Id == Spec.Id; }) : nullptr)
		{
			Handle->RiverWidthM = R->WidthM;
			Handle->RiverDepthM = R->DepthM;
		}
		if (const FEvsProtectArea* A = Spec.Kind == EEvsHandleKind::ProtectVertex ? Doc.Protect.Areas.FindByPredicate([&Spec](const FEvsProtectArea& X) { return X.Id == Spec.Id; }) : nullptr)
		{
			Handle->ProtectKeepTerrain = A->KeepTerrain;
			Handle->ProtectNoRoad = A->NoRoad;
			Handle->ProtectNoVegetation = A->NoVegetation;
			Handle->ProtectNoBuilding = A->NoBuilding;
		}
		Handles.Add(Handle);
	}
	TGuardValue<bool> Guard(bManagingHandles, true);
	TArray<AEvsHandleActor*> ToDestroy;
	Existing.GenerateValueArray(ToDestroy);
	ReleaseHandlesFromSelection(ToDestroy);
	for (AEvsHandleActor* Left : ToDestroy)
	{
		World->EditorDestroyActor(Left, false);
	}
}

void UEvsWorldEditorSubsystem::ClearHandles()
{
	TGuardValue<bool> Guard(bManagingHandles, true);
	EvsEditorSubsystemImpl::ReleaseHandlesFromSelection(GetHandles());
	for (const TWeakObjectPtr<AEvsHandleActor>& Weak : Handles)
	{
		if (AEvsHandleActor* Handle = Weak.Get())
		{
			if (UWorld* World = Handle->GetWorld())
			{
				World->EditorDestroyActor(Handle, false);
			}
		}
	}
	Handles.Reset();
	MovedHandles.Reset();
}

TArray<AEvsHandleActor*> UEvsWorldEditorSubsystem::GetHandles() const
{
	TArray<AEvsHandleActor*> Out;
	for (const TWeakObjectPtr<AEvsHandleActor>& Weak : Handles)
	{
		if (AEvsHandleActor* Handle = Weak.Get())
		{
			Out.Add(Handle);
		}
	}
	return Out;
}

AEvsHandleActor* UEvsWorldEditorSubsystem::FindHandle(const FString& SemanticId, int32 PointIndex) const
{
	for (AEvsHandleActor* Handle : GetHandles())
	{
		if (Handle->SemanticId == SemanticId && Handle->PointIndex == PointIndex)
		{
			return Handle;
		}
	}
	return nullptr;
}

void UEvsWorldEditorSubsystem::OnObjectMoved(UObject& Object)
{
	AEvsHandleActor* Handle = Cast<AEvsHandleActor>(&Object);
	if (!Handle || !Handles.Contains(Handle))
	{
		return;
	}
	MovedHandles.AddUnique(Handle);
	// 複数の取っ手をまとめて動かしたときは、1 つの編集にまとめる（同じフレームの通知を集め、次のフレームで処理する）。
	if (!MovedTicker.IsValid())
	{
		MovedTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
		{
			MovedTicker.Reset();
			ProcessMovedHandles();
			return false;
		}));
	}
}

bool UEvsWorldEditorSubsystem::ApplyHandleMove(AEvsHandleActor& Handle, bool& OutChanged, FString& OutError)
{
	const FVector L = Handle.GetActorLocation();
	const FVector2D Pos(L.X * 0.01, L.Y * 0.01);
	const double Yaw = Handle.GetActorRotation().Yaw;
	const bool bMoved = !Pos.Equals(Handle.DocPosM, 0.01);
	const bool bTurned = FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, Handle.DocYawDeg)) > 0.01;
	OutChanged = bMoved || bTurned;	// 高さ（Z）と大きさの変化は無視する
	if (!OutChanged)
	{
		return true;
	}
	switch (Handle.Kind)
	{
	case EEvsHandleKind::Town:
		return (!bMoved || EvsWorldEdit::MoveTown(Doc, Handle.SemanticId, Pos, OutError))
			&& (!bTurned || EvsWorldEdit::RotateTown(Doc, Handle.SemanticId, Yaw, OutError));
	case EEvsHandleKind::Building:
	{
		FEvsTownDef* Town = nullptr;
		if (!Doc.FindBuilding(Handle.SemanticId, &Town) || !Town)
		{
			OutError = FString::Printf(TEXT("建物 %s がありません"), *Handle.SemanticId);
			return false;
		}
		const FVector2D Local = EvsWorldDocOps::WorldToTown(*Town, Pos);
		return EvsWorldEdit::MoveBuilding(Doc, Handle.SemanticId, Local, Yaw - Town->YawDeg, OutError)
			&& EvsWorldGen::CheckManualBuilding(Doc, Handle.SemanticId, OutError);
	}
	case EEvsHandleKind::RiverPoint:
		return EvsWorldEdit::MoveRiverPoint(Doc, Handle.SemanticId, Handle.PointIndex, Pos, OutError);
	case EEvsHandleKind::Mountain:
		return EvsWorldEdit::MoveMountain(Doc, Handle.SemanticId, Pos, Yaw, OutError);
	case EEvsHandleKind::Forest:
		return EvsWorldEdit::MoveForest(Doc, Handle.SemanticId, Pos, Yaw, OutError);
	case EEvsHandleKind::Waypoint:
		return EvsWorldEdit::MoveWaypoint(Doc, Handle.SemanticId, Handle.PointIndex, Pos, OutError);
	case EEvsHandleKind::ProtectVertex:
		return EvsWorldEdit::MoveProtectVertex(Doc, Handle.SemanticId, Handle.PointIndex, Pos, OutError);
	default:
		OutError = FString::Printf(TEXT("%s の取っ手の種類が分かりません"), *Handle.SemanticId);
		return false;
	}
}

bool UEvsWorldEditorSubsystem::ProcessMovedHandles()
{
	TArray<AEvsHandleActor*> Moved;
	for (const TWeakObjectPtr<AEvsHandleActor>& Weak : MovedHandles)
	{
		if (AEvsHandleActor* Handle = Weak.Get())
		{
			Moved.Add(Handle);
		}
	}
	MovedHandles.Reset();
	if (Moved.Num() == 0 || !bOpen)
	{
		return false;
	}
	FEvsWorldDoc Before = Doc;
	FString Error;
	bool bAny = false;
	bool bOk = true;
	TArray<FString> Ids;
	for (AEvsHandleActor* Handle : Moved)
	{
		bool bChanged = false;
		if (!ApplyHandleMove(*Handle, bChanged, Error))
		{
			bOk = false;
			break;
		}
		bAny |= bChanged;
		if (bChanged)
		{
			Ids.Add(Handle->SemanticId);
		}
	}
	if (bOk && !bAny)
	{
		Doc = MoveTemp(Before);
		SyncHandles();	// 高さや大きさだけ変えられた取っ手を戻す
		return false;
	}
	if (!bOk)
	{
		Doc = MoveTemp(Before);
		SyncHandles();	// 取っ手を操作の前の位置へ戻す
		OnHandleEdit.Broadcast(false, TEXT("動かせません：") + Error);
		return true;
	}
	if (!CommitEdit(MoveTemp(Before), Error))
	{
		SyncHandles();
		OnHandleEdit.Broadcast(false, TEXT("動かせません：") + Error);
		return true;
	}
	const FEvsApplyResult Result = ApplyToLevel(true);	// 成立すれば、反映の後に取っ手も合わせ直す
	const FString Incremental = Result.bIncremental ? FString::Printf(TEXT("、増分：世界の %.1f%%"), Result.DirtyFraction * 100.0) : FString();
	OnHandleEdit.Broadcast(Result.bOk, Result.bOk
		? FString::Printf(TEXT("取っ手で %s を動かしました。反映しました（%.1f 秒%s）"), *FString::Join(Ids, TEXT("・")), Result.HeightSeconds + Result.MergeSeconds + Result.ActorSeconds, *Incremental)
		: TEXT("取っ手で動かしましたが、反映できません：") + Result.Error);
	return true;
}

bool UEvsWorldEditorSubsystem::SetBuildingWorldFixed(const FString& BuildingId, bool bWorldFixed, FString& OutError)
{
	return bOpen && EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::SetBuildingWorldFixed(D, BuildingId, bWorldFixed, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::RelayoutTown(const FString& TownId, FString& OutError)
{
	return bOpen && EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::RelayoutTown(D, TownId, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::DuplicateBuilding(const FString& BuildingId, const FVector2D& OffsetLocal, FString& OutNewId, FString& OutError)
{
	return bOpen && EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::DuplicateBuilding(D, BuildingId, OffsetLocal, OutNewId, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::AddEnemyGroup(const FString& UnitType, int32 Count, const FVector2D& Center, double SpreadM, FString& OutGroupId, FString& OutError)
{
	return EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::AddEnemyGroup(D, UnitType, Count, Center, SpreadM, OutGroupId, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::MoveEnemyGroup(const FString& GroupId, const FVector2D& NewCenter, FString& OutError)
{
	return EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::MoveEnemyGroup(D, GroupId, NewCenter, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::SetEnemyGroup(const FString& GroupId, const EvsWorldEdit::FEnemyGroupSettings& Settings, FString& OutError)
{
	return EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::SetEnemyGroup(D, GroupId, Settings, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::RemoveEnemyGroup(const FString& GroupId, FString& OutError)
{
	return EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::RemoveEnemyGroup(D, GroupId, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::AddProtectArea(const TArray<FVector2D>& Polygon, FString& OutAreaId, FString& OutError)
{
	return bOpen && EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::AddProtectArea(D, Polygon, OutAreaId, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::ResetGates(const FString& TownId, FString& OutError)
{
	return bOpen && EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::ResetGates(D, TownId, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::AddWaypoint(const FString& ConnectionId, int32 Index, const FVector2D& Pos, FString& OutError)
{
	return bOpen && EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::AddWaypoint(D, ConnectionId, Index, Pos, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::RemoveWaypoint(const FString& ConnectionId, int32 Index, FString& OutError)
{
	return bOpen && EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::RemoveWaypoint(D, ConnectionId, Index, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::ClearBridgeAt(const FString& ConnectionId, FString& OutError)
{
	return bOpen && EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::SetBridgeAt(D, ConnectionId, TOptional<FVector2D>(), OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::SetWorldSeed(int64 NewSeed, FString& OutError)
{
	return bOpen && EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::SetWorldSeed(D, NewSeed, OutError); }, OutError);
}

bool UEvsWorldEditorSubsystem::ExpandToNewWorld(const FString& Mode, int32 SizeM, FString& OutWorldId, FString& OutSummary, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	if (bDirty)
	{
		OutError = TEXT("未保存の変更があります。先に保存してください（保存した世界を広げます）");
		return false;
	}
	const FString Base = Doc.World.WorldId + (Mode == TEXT("border") ? FString::Printf(TEXT("_b%d"), SizeM) : FString::Printf(TEXT("_s%d"), SizeM));
	OutWorldId = Base;
	for (int32 N = 2; FPaths::DirectoryExists(GetWorldDirectory(OutWorldId)); ++N)
	{
		OutWorldId = FString::Printf(TEXT("%s_%d"), *Base, N);	// 前に作った世界は上書きしない
	}
	TMap<FString, FString> Args;
	Args.Add(TEXT("world"), Doc.World.WorldId);
	Args.Add(TEXT("op"), TEXT("expand"));
	Args.Add(TEXT("mode"), Mode);
	Args.Add(TEXT("size"), FString::FromInt(SizeM));
	Args.Add(TEXT("out"), OutWorldId);
	const FEvsCliResult Result = EvsWorldCli::Run(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData")), Args);
	if (Result.ExitCode == 2)
	{
		OutError = FString::Join(Result.Messages, TEXT(" / "));
		return false;
	}
	FString ReportPath;
	if (Result.Report.IsValid())
	{
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("Reports"));
		IFileManager::Get().MakeDirectory(*Dir, true);
		ReportPath = Dir / FString::Printf(TEXT("expand_%s.json"), *OutWorldId);
		FString Text;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
		FJsonSerializer::Serialize(Result.Report.ToSharedRef(), Writer);
		FFileHelper::SaveStringToFile(Text, *ReportPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
	OutSummary = FString::Printf(TEXT("%s。生成コアの検査のみ（レベルへは反映しません）。%s。報告：%s"), *FString::Join(Result.Messages, TEXT(" / ")),
		Result.ExitCode == 0 ? TEXT("検査に合格") : TEXT("検査に誤りがあります"), *ReportPath);
	return true;
}

bool UEvsWorldEditorSubsystem::FocusViewportOn(const FString& SemanticId, FVector& OutCenterCm)
{
	if (!bOpen)
	{
		return false;
	}
	// 取っ手があれば、その位置（地面の高さつき）を使う。街道は両端の町の取っ手の間。
	double ExtentCm = 3000.0;
	if (const AEvsHandleActor* Handle = FindHandle(SemanticId))
	{
		OutCenterCm = Handle->GetActorLocation();
		if (const FEvsTownDef* Town = Doc.FindTown(SemanticId))
		{
			ExtentCm = Town->RadiusM * 120.0;
		}
	}
	else if (const FEvsConnectionDef* Connection = Doc.Roads.Connections.FindByPredicate([&SemanticId](const FEvsConnectionDef& C) { return C.Id == SemanticId; }))
	{
		const AEvsHandleActor* From = FindHandle(Connection->FromTown);
		const AEvsHandleActor* To = Connection->HasToPoint ? nullptr : FindHandle(Connection->ToTown);
		if (!From || (!To && !Connection->HasToPoint))
		{
			return false;
		}
		// 点で終わる道（DEC-465）は、終わりの点に取っ手が無い。高さは出発の町と同じとみなす。
		const FVector FromCm = From->GetActorLocation();
		const FVector ToCm = To ? To->GetActorLocation() : FVector(Connection->ToPoint.X * 100.0, Connection->ToPoint.Y * 100.0, FromCm.Z);
		OutCenterCm = (FromCm + ToCm) * 0.5;
		ExtentCm = FVector::Dist(FromCm, ToCm) * 0.6;
	}
	else if (Doc.Sketch.Passes.ContainsByPredicate([&SemanticId](const FEvsPassDef& P) { return P.Id == SemanticId; }))
	{
		// 峠（DEC-468）は取っ手を持たない。通り道の真ん中へ移す。
		const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
		const FEvsPassShape* Pass = Base.GetPasses().FindByPredicate([&SemanticId](const FEvsPassShape& P) { return P.Id == SemanticId; });
		if (!Pass)
		{
			return false;
		}
		const int32 Middle = Pass->PointsM.Num() / 2;
		OutCenterCm = FVector(Pass->PointsM[Middle] * 100.0, Pass->ProfileM[Middle] * 100.0);
		ExtentCm = FVector2D::Distance(Pass->PointsM[0], Pass->PointsM.Last()) * 60.0;
	}
	else
	{
		// 川・保護範囲は点ごとの取っ手（番号つき）だけを持つ。全部の点を囲む範囲の真ん中へ移す（DEC-167）。
		FBox Box(ForceInit);
		for (const AEvsHandleActor* PointHandle : GetHandles())
		{
			if (PointHandle->SemanticId == SemanticId)
			{
				Box += PointHandle->GetActorLocation();
			}
		}
		if (!Box.IsValid)
		{
			return false;
		}
		OutCenterCm = Box.GetCenter();
		ExtentCm = FMath::Max(3000.0, Box.GetExtent().Size2D() * 1.2);
	}
	if (GEditor)
	{
		GEditor->MoveViewportCamerasToBox(FBox::BuildAABB(OutCenterCm, FVector(ExtentCm, ExtentCm, ExtentCm * 0.3)), true);
	}
	LastFocusCm = OutCenterCm;
	return true;
}

FVector UEvsWorldEditorSubsystem::FocusViewportOnPoint(const FVector2D& PointM, double ExtentM)
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	const FVector Center(PointM.X * 100.0, PointM.Y * 100.0, World ? EvsEditorSubsystemImpl::GroundZCm(World, PointM, Doc.World.PlainBaseHeightM) : 0.0);
	if (GEditor)
	{
		GEditor->MoveViewportCamerasToBox(FBox::BuildAABB(Center, FVector(ExtentM * 100.0, ExtentM * 100.0, ExtentM * 30.0)), true);
	}
	LastFocusCm = Center;
	return Center;
}

bool UEvsWorldEditorSubsystem::ApplyHandleProperties(AEvsHandleActor& Handle)
{
	if (!bOpen)
	{
		return false;
	}
	FString Error;
	const EEvsHandleKind Kind = Handle.Kind;
	const FString Id = Handle.SemanticId;
	const bool bOk = EditDoc([&](FEvsWorldDoc& D) -> bool
	{
		switch (Kind)
		{
		case EEvsHandleKind::Town:
		{
			EvsWorldEdit::FTownSettings Settings;
			Settings.RadiusM = Handle.TownRadiusM;
			Settings.Layout = Handle.TownLayout;
			Settings.Seed = Handle.TownSeed;
			Settings.BuildingQuota = Handle.TownBuildingQuota;
			if (const FEvsTownDef* Old = D.FindTown(Id))
			{
				for (const TPair<FString, int32>& Pair : Old->BuildingQuota)
				{
					if (!Settings.BuildingQuota.Contains(Pair.Key))
					{
						Settings.BuildingQuota.Add(Pair.Key, 0);	// 詳細パネルで消した種類
					}
				}
			}
			return EvsWorldEdit::SetTown(D, Id, Settings, Error);
		}
		case EEvsHandleKind::Mountain:
		{
			FEvsMountainDef* M = D.Sketch.Mountains.FindByPredicate([&Id](const FEvsMountainDef& X) { return X.Id == Id; });
			if (!M || Handle.MountainRadiusM.X <= 0.0 || Handle.MountainRadiusM.Y <= 0.0 || Handle.MountainPeakM <= 0.0)
			{
				Error = TEXT("山地の大きさと高さは正の値にしてください");
				return false;
			}
			M->RadiusM = FVector2D(EvsWorldDocOps::QuantizeLength(Handle.MountainRadiusM.X), EvsWorldDocOps::QuantizeLength(Handle.MountainRadiusM.Y));
			M->PeakHeightM = EvsWorldDocOps::QuantizeLength(Handle.MountainPeakM);
			return true;
		}
		case EEvsHandleKind::Forest:
		{
			FEvsForestDef* F = D.Sketch.Forests.FindByPredicate([&Id](const FEvsForestDef& X) { return X.Id == Id; });
			if (!F || Handle.ForestRadiusM.X <= 0.0 || Handle.ForestRadiusM.Y <= 0.0 || Handle.ForestDensity < 0.0 || Handle.ForestDensity > 1.0)
			{
				Error = TEXT("森の大きさは正、密度は 0〜1 にしてください");
				return false;
			}
			F->RadiusM = FVector2D(EvsWorldDocOps::QuantizeLength(Handle.ForestRadiusM.X), EvsWorldDocOps::QuantizeLength(Handle.ForestRadiusM.Y));
			F->Density = Handle.ForestDensity;
			return true;
		}
		case EEvsHandleKind::RiverPoint:
			return EvsWorldEdit::SetRiver(D, Id, Handle.RiverWidthM, Handle.RiverDepthM, Error);
		case EEvsHandleKind::ProtectVertex:
		{
			EvsWorldEdit::FProtectSettings Settings;
			Settings.KeepTerrain = Handle.ProtectKeepTerrain;
			Settings.NoRoad = Handle.ProtectNoRoad;
			Settings.NoVegetation = Handle.ProtectNoVegetation;
			Settings.NoBuilding = Handle.ProtectNoBuilding;
			return EvsWorldEdit::SetProtectArea(D, Id, Settings, Error);
		}
		default:
			Error = TEXT("この取っ手には、詳細パネルで変えられる値がありません");
			return false;
		}
	}, Error);
	if (!bOk)
	{
		SyncHandles();	// 取っ手の値を文書へ戻す
		OnHandleEdit.Broadcast(false, TEXT("値を変えられません：") + Error);
		return false;
	}
	const FEvsApplyResult Result = ApplyToLevel(true);
	OnHandleEdit.Broadcast(Result.bOk, FString::Printf(TEXT("%s の値を変えました。%s"), *Id, Result.bOk ? TEXT("反映しました") : *(TEXT("反映できません：") + Result.Error)));
	return true;
}

void UEvsWorldEditorSubsystem::SelectHandle(const FString& SemanticId)
{
	AEvsHandleActor* Handle = FindHandle(SemanticId);
	if (!Handle)
	{
		Handle = FindHandle(SemanticId, 0);	// 川・保護範囲は点ごとの取っ手だけ。最初の点を選ぶ（DEC-167）
	}
	if (!GEditor || !Handle)
	{
		return;
	}
	TGuardValue<bool> Guard(bSelectingHandle, true);
	GEditor->SelectNone(false, true);
	GEditor->SelectActor(Handle, true, true);
}

void UEvsWorldEditorSubsystem::OnSelectionChanged(UObject* Object)
{
	if (bSelectingHandle || !GEditor)
	{
		return;
	}
	USelection* Selection = GEditor->GetSelectedActors();
	if (Selection && Selection->Num() == 1)
	{
		const AEvsHandleActor* Handle = Selection->GetTop<AEvsHandleActor>();
		if (Handle && Handles.Contains(Handle))
		{
			OnHandleSelected.Broadcast(Handle->SemanticId);
		}
	}
}

// 使い方：Evs.BuildWorldLevel <worldId> [overwrite]
// 既にある世界のレベル（/Game/Evs/Maps/L_EvsWorld_<worldId>）を作る：光源を置き、全再生成して保存する（DEC-143）。T1 は作らない。
static FAutoConsoleCommand GEvsBuildWorldLevelCommand(
	TEXT("Evs.BuildWorldLevel"),
	TEXT("既にある世界のレベルを作る。使い方: Evs.BuildWorldLevel <worldId> [overwrite]"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
		if (!Subsystem || Args.Num() < 1)
		{
			UE_LOG(LogEvsEditor, Error, TEXT("使い方: Evs.BuildWorldLevel <worldId> [overwrite]"));
			return;
		}
		FString Summary;
		TArray<FString> Errors;
		if (Subsystem->BuildWorldLevel(Args[0], Args.Num() > 1 && Args[1] == TEXT("overwrite"), Summary, Errors))
		{
			UE_LOG(LogEvsEditor, Display, TEXT("レベルを作りました：%s"), *Summary);
		}
		else
		{
			UE_LOG(LogEvsEditor, Error, TEXT("レベルを作れません：%s"), *FString::Join(Errors, TEXT(" / ")));
		}
	}));

// 使い方：Evs.UpdateWorldLevel <worldId> <前の意味データのフォルダー> [save]
// いまのレベルへ、意味データの差分だけを入れる（DEC-494）。手で足した美術を残す。save を付けなければ、作り直す物を記録するだけ。
static FAutoConsoleCommand GEvsUpdateWorldLevelCommand(
	TEXT("Evs.UpdateWorldLevel"),
	TEXT("いまのレベルへ、意味データの差分だけを入れる。使い方: Evs.UpdateWorldLevel <worldId> <前の意味データのフォルダー> [save]"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
		if (!Subsystem || Args.Num() < 2)
		{
			UE_LOG(LogEvsEditor, Error, TEXT("使い方: Evs.UpdateWorldLevel <worldId> <前の意味データのフォルダー> [save]"));
			return;
		}
		FString Summary;
		TArray<FString> Errors;
		if (Subsystem->UpdateWorldLevel(Args[0], Args[1], Args.Num() > 2 && Args[2] == TEXT("save"), Summary, Errors))
		{
			UE_LOG(LogEvsEditor, Display, TEXT("レベルの差分：%s"), *Summary);
		}
		else
		{
			UE_LOG(LogEvsEditor, Error, TEXT("レベルの差分を入れられません（保存していません）：%s　%s"), *FString::Join(Errors, TEXT(" / ")), *Summary);
		}
	}));

// 使い方：Evs.MeasureBuildWorld <worldId>
// 全再生成の時間を測って記録する（DEC-374(7)）。何も保存しない。終わると、開いているのは保存していない計測用のレベルになる。
static FAutoConsoleCommand GEvsMeasureBuildWorldCommand(
	TEXT("Evs.MeasureBuildWorld"),
	TEXT("世界の全再生成の時間を測り、Work/Reports/WorldBuildTiming へ記録する（保存はしない）。使い方: Evs.MeasureBuildWorld <worldId>"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
		if (!Subsystem || Args.Num() < 1)
		{
			UE_LOG(LogEvsEditor, Error, TEXT("使い方: Evs.MeasureBuildWorld <worldId>"));
			return;
		}
		FString File;
		FString Summary;
		TArray<FString> Errors;
		if (Subsystem->MeasureBuildWorld(Args[0], true, FString(), File, Summary, Errors))
		{
			UE_LOG(LogEvsEditor, Display, TEXT("計測しました：%s"), *Summary);
		}
		else
		{
			UE_LOG(LogEvsEditor, Error, TEXT("計測できません：%s"), *FString::Join(Errors, TEXT(" / ")));
		}
	}));

// 使い方：Evs.PlaceScenarioField <worldId>
// 仮の場面を置く開けた所を選び、保護範囲「仮の場面」として世界に足して保存する（DEC-143）。T1 には書かない。
static FAutoConsoleCommand GEvsPlaceScenarioFieldCommand(
	TEXT("Evs.PlaceScenarioField"),
	TEXT("仮の場面を置く開けた所を選び、世界に保存する。使い方: Evs.PlaceScenarioField <worldId>"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
		TArray<FString> Errors;
		if (!Subsystem || Args.Num() < 1 || Args[0] == TEXT("T1") || !Subsystem->OpenWorld(Args[0], Errors))
		{
			UE_LOG(LogEvsEditor, Error, TEXT("使い方: Evs.PlaceScenarioField <worldId>（T1 には書かない）%s"), *FString::Join(Errors, TEXT(" / ")));
			return;
		}
		FString Summary, Error;
		if (Subsystem->PlaceScenarioField(Summary, Error) && Subsystem->SaveWorld(Errors))
		{
			UE_LOG(LogEvsEditor, Display, TEXT("%s"), *Summary);
		}
		else
		{
			UE_LOG(LogEvsEditor, Error, TEXT("仮の場面を置けません：%s %s"), *Error, *FString::Join(Errors, TEXT(" / ")));
		}
	}));

// ---- Delete キー・複製・Ctrl+S（実装仕様 05「取っ手」「保存と読み込み」、DEC-144） ----

void UEvsWorldEditorSubsystem::OnActorDeleted(AActor* Actor)
{
	AEvsHandleActor* Handle = Cast<AEvsHandleActor>(Actor);
	if (bManagingHandles || !Handle || !bOpen || !Handles.Contains(Handle))
	{
		return;
	}
	// 利用者が取っ手を消した（Delete キー）：要素を消す編集として、次のフレームでまとめて処理する。
	DeletedHandles.AddUnique({ Handle->Kind, Handle->SemanticId, Handle->PointIndex });
	ScheduleHandleWork();
}

void UEvsWorldEditorSubsystem::OnActorAdded(AActor* Actor)
{
	AEvsHandleActor* Handle = Cast<AEvsHandleActor>(Actor);
	if (bManagingHandles || !Handle || !bOpen || Handles.Contains(Handle))
	{
		return;
	}
	// 利用者が取っ手を複製した（Ctrl+D、Alt を押しながらの移動）。複製の取っ手は消し、建物なら同じ種類の建物を足す。
	DuplicatedHandles.Add(Handle);
	ScheduleHandleWork();
}

void UEvsWorldEditorSubsystem::ScheduleHandleWork()
{
	if (!MovedTicker.IsValid())
	{
		MovedTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
		{
			MovedTicker.Reset();
			ProcessMovedHandles();
			ProcessDeletedAndDuplicated();
			return false;
		}));
	}
}

bool UEvsWorldEditorSubsystem::ProcessDeletedAndDuplicated()
{
	bool bAny = false;
	// 複製：建物だけ受け付ける。
	TArray<TWeakObjectPtr<AEvsHandleActor>> Dups = MoveTemp(DuplicatedHandles);
	DuplicatedHandles.Reset();
	for (const TWeakObjectPtr<AEvsHandleActor>& Weak : Dups)
	{
		AEvsHandleActor* Dup = Weak.Get();
		if (!Dup)
		{
			continue;
		}
		bAny = true;
		const EEvsHandleKind Kind = Dup->Kind;
		const FString SourceId = Dup->SemanticId;
		const FVector L = Dup->GetActorLocation();
		{
			TGuardValue<bool> Guard(bManagingHandles, true);
			if (UWorld* World = Dup->GetWorld())
			{
				World->EditorDestroyActor(Dup, false);
			}
		}
		FString Error;
		FString NewId;
		if (Kind != EEvsHandleKind::Building)
		{
			OnHandleEdit.Broadcast(false, FString::Printf(TEXT("%s の取っ手は複製できません（複製できるのは建物だけです）"), *SourceId));
			continue;
		}
		FEvsTownDef* Town = nullptr;
		if (!Doc.FindBuilding(SourceId, &Town) || !Town)
		{
			continue;
		}
		const FVector2D Local = EvsWorldDocOps::WorldToTown(*Town, FVector2D(L.X * 0.01, L.Y * 0.01));
		const FVector2D Offset = Local - Doc.FindBuilding(SourceId)->LocalPos;
		if (EditDoc([&](FEvsWorldDoc& D) { return EvsWorldEdit::DuplicateBuilding(D, SourceId, Offset, NewId, Error); }, Error))
		{
			const FEvsApplyResult Result = ApplyToLevel(true);
			OnHandleEdit.Broadcast(Result.bOk, FString::Printf(TEXT("建物 %s を複製して %s を足しました。%s"), *SourceId, *NewId, Result.bOk ? TEXT("反映しました") : *(TEXT("反映できません：") + Result.Error)));
		}
		else
		{
			OnHandleEdit.Broadcast(false, TEXT("複製できません：") + Error);
		}
	}
	// 消す：消える物の一覧を確かめてから（無人の実行では確かめない）。制約に反する削除は断る。
	TArray<FDeletedHandle> Dels = MoveTemp(DeletedHandles);
	DeletedHandles.Reset();
	for (const FDeletedHandle& Del : Dels)
	{
		bAny = true;
		FString Error;
		TArray<FString> Removed;
		auto Op = [&](FEvsWorldDoc& D) -> bool
		{
			switch (Del.Kind)
			{
			case EEvsHandleKind::Town: return EvsWorldEdit::RemoveTown(D, Del.Id, Removed, Error);
			case EEvsHandleKind::Building: Removed = { Del.Id }; return EvsWorldEdit::RemoveBuilding(D, Del.Id, Error);
			case EEvsHandleKind::Mountain: Removed = { Del.Id }; return EvsWorldEdit::RemoveMountain(D, Del.Id, Error);
			case EEvsHandleKind::Forest: Removed = { Del.Id }; return EvsWorldEdit::RemoveForest(D, Del.Id, Error);
			case EEvsHandleKind::ProtectVertex: Removed = { Del.Id }; return EvsWorldEdit::RemoveProtectArea(D, Del.Id, Error);
			default:
				Error = FString::Printf(TEXT("%s の取っ手（川の点・街道の中継点）は消せません（川は 2 点より少なくできないため、中継点は今は消す操作が無いため）"), *Del.Id);
				return false;
			}
		};
		FEvsWorldDoc Probe = Doc;
		if (!Op(Probe))
		{
			OnHandleEdit.Broadcast(false, TEXT("消せません：") + Error);
			continue;
		}
		if (!FApp::IsUnattended() && FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(FString::Printf(TEXT("次の %d 個を消します。よろしいですか？\n\n%s"), Removed.Num(), *FString::Join(Removed, TEXT("、"))))) != EAppReturnType::Yes)
		{
			OnHandleEdit.Broadcast(false, TEXT("消すのをやめました"));
			continue;
		}
		Removed.Reset();
		if (EditDoc(Op, Error))
		{
			const FEvsApplyResult Result = ApplyToLevel(true);
			OnHandleEdit.Broadcast(Result.bOk, FString::Printf(TEXT("%s を消しました（一緒に消えた物 %d 個）。%s"), *Del.Id, FMath::Max(0, Removed.Num() - 1), Result.bOk ? TEXT("反映しました") : *(TEXT("反映できません：") + Result.Error)));
		}
		else
		{
			OnHandleEdit.Broadcast(false, TEXT("消せません：") + Error);
		}
	}
	if (bAny)
	{
		SyncHandles();	// 断られた削除の取っ手を戻し、複製や削除の結果に合わせる
	}
	return bAny;
}

void UEvsWorldEditorSubsystem::OnPostSaveWorld(UWorld* World, FObjectPostSaveContext Context)
{
	// UE のレベル保存（Ctrl+S）で、その世界のレベルを保存したら、意味データも一緒に保存する（意味データだけ・レベルだけが新しくなる状態を作らない）。
	if (!bOpen || !bDirty || bSavingWorld || !World || World->GetOutermost()->GetName() != GetWorldLevelPath(Doc.World.WorldId))
	{
		return;
	}
	TArray<FString> Errors;
	if (EvsWorldDocIO::Save(GetWorldDirectory(Doc.World.WorldId), Doc, Errors))
	{
		bDirty = false;
		SavedDoc = Doc;
		OnDocChanged.Broadcast();
		OnHandleEdit.Broadcast(true, TEXT("レベルの保存に合わせて、意味データも保存しました"));
	}
	else
	{
		OnHandleEdit.Broadcast(false, TEXT("レベルは保存しましたが、意味データを保存できません：") + FString::Join(Errors, TEXT(" / ")));
	}
}
