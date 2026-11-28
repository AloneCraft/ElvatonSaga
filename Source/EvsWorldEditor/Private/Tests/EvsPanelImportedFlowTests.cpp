// 地図画像から作った世界を、レベルエディターの専用タブで人と同じ順番に操作する試験。
// 順：断られる場合 → 取り込む（新しい世界を作って開く）→ 反映（地形・町・建物）→ 町を 1 つ選んで 50m 動かす → 反映が付き直る
//     → 保存 → 開き直すと町の位置が残る。
// 画像 WorldData/Sources/world_map_reference.png は読むだけ。取り込む世界は試験用の ID（TIMPORT）で作り、最後に消す。
// 正本の WorldData/T1 と WorldData/W1 は書き換えない（断る試験で、中身が変わらないことも確かめる）。
// Landscape へ書くので、名前を「EvsGpu.」で始め、Tools/test_gpu.bat で実行する。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "RHIGlobals.h"
#include "EvsWorldActors.h"
#include "EvsWorldApplier.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldGen.h"
#include "EvsWorldPanel.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsPanelImportedFlow
{
	const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	int32 CountKind(UWorld* World, const TCHAR* Kind)
	{
		int32 Count = 0;
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			Count += It->Kind == FName(Kind) ? 1 : 0;
		}
		return Count;
	}

	const AEvsGeneratedActor* FindGeneratedActor(UWorld* World, const FString& SemanticId)
	{
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			if (It->SemanticId == SemanticId)
			{
				return *It;
			}
		}
		return nullptr;
	}

	FString ReadWorldJson(const FString& WorldId)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *(UEvsWorldEditorSubsystem::GetWorldDirectory(WorldId) / TEXT("world.json")));
		return Text;
	}

	// 計画の中の、その町の建物（自動で並べたものを含む）の、ビューポートでの位置［cm］。置かれていなければ含めない。
	TMap<FString, FVector2D> TownBuildingActorPositions(UWorld* World, const FEvsWorldDoc& Doc, const FString& TownId)
	{
		TMap<FString, FVector2D> Positions;
		for (const FEvsGenBuilding& Building : EvsWorldGen::BuildPlan(Doc).Buildings)
		{
			if (Building.TownId != TownId)
			{
				continue;
			}
			if (const AEvsGeneratedActor* Actor = FindGeneratedActor(World, Building.Id))
			{
				Positions.Add(Building.Id, FVector2D(Actor->GetActorLocation().X, Actor->GetActorLocation().Y));
			}
		}
		return Positions;
	}

	// 計画の中のその町の建物のうち、ビューポートの位置が計画（世界座標［m］× 100）と合わないものの数。置かれていないものも数える。
	int32 CountPlanMismatch(UWorld* World, const FEvsWorldDoc& Doc, const FString& TownId, int32& OutPlanned)
	{
		int32 Mismatch = 0;
		OutPlanned = 0;
		for (const FEvsGenBuilding& Building : EvsWorldGen::BuildPlan(Doc).Buildings)
		{
			if (Building.TownId != TownId)
			{
				continue;
			}
			++OutPlanned;
			const AEvsGeneratedActor* Actor = FindGeneratedActor(World, Building.Id);
			const FVector2D Expected = Building.WorldPosM * 100.0;
			if (!Actor || !FVector2D(Actor->GetActorLocation().X, Actor->GetActorLocation().Y).Equals(Expected, 1.0))
			{
				++Mismatch;
			}
		}
		return Mismatch;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPanelImportedFlowTest, "EvsGpu.Editor.Panel.ImportedFlow", EvsPanelImportedFlow::TestFlags)
bool FEvsPanelImportedFlowTest::RunTest(const FString& Parameters)
{
	using namespace EvsPanelImportedFlow;
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
		return false;
	}
	const FString WorldId = TEXT("TIMPORT");
	const FString WorldDir = UEvsWorldEditorSubsystem::GetWorldDirectory(WorldId);
	const FString ImagePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("Sources") / TEXT("world_map_reference.png"));
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!TestNotNull(TEXT("サブシステムとマップ"), Subsystem) || !World || !TestTrue(TEXT("地図の画像がある"), FPaths::FileExists(ImagePath)))
	{
		return false;
	}
	Subsystem->CloseWorld();
	IFileManager::Get().DeleteDirectory(*WorldDir, false, true);	// 前回の残りがあれば消す
	// どこで終わっても、試験で作った世界とレベルの生成物を消す。
	ON_SCOPE_EXIT
	{
		Subsystem->ClearGenerated();
		Subsystem->CloseWorld();
		IFileManager::Get().DeleteDirectory(*WorldDir, false, true);
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
	};

	TSharedRef<SEvsWorldPanel> Panel = SNew(SEvsWorldPanel);
	int32 StepNo = 0;
	auto Step = [&](const TCHAR* What)
	{
		const FString Status = Panel->GetStatusText();
		UE_LOG(LogEvsEditor, Display, TEXT("操作 %02d「%s」→ 状態の文：%s ／ 選択：%s ／ 建物 %d"), ++StepNo, What, *Status, *Panel->GetSelectedId(), CountKind(World, TEXT("Building")));
		TestFalse(FString::Printf(TEXT("操作 %02d「%s」：状態の文が出る"), StepNo, What), Status.IsEmpty());
		return Status;
	};

	// 1. 世界の一覧：T1 と W1 が出て、世界ではない Sources は出ない。
	{
		const TArray<FString> Ids = Panel->GetWorldOptions();
		TestTrue(TEXT("一覧に T1 がある"), Ids.Contains(TEXT("T1")));
		TestTrue(TEXT("一覧に W1 がある"), Ids.Contains(TEXT("W1")));
		TestFalse(TEXT("一覧に Sources は出ない（世界ではない）"), Ids.Contains(TEXT("Sources")));
		TestTrue(TEXT("サブシステムの一覧と、タブの一覧が同じ"), Ids == UEvsWorldEditorSubsystem::ListWorldIds());
		TestFalse(TEXT("新しい世界の既定のID は、すでにある世界と重ならない"), Ids.Contains(UEvsWorldEditorSubsystem::SuggestNewWorldId()));
	}

	// 2. 取り込めない場合：T1・既存の W1・空のID・使えない文字は断る。中身は変わらない。
	{
		const FString T1Before = ReadWorldJson(TEXT("T1"));
		const FString W1Before = ReadWorldJson(TEXT("W1"));
		TestFalse(TEXT("T1 の world.json を読めた"), T1Before.IsEmpty());
		TestFalse(TEXT("W1 の world.json を読めた"), W1Before.IsEmpty());
		for (const TCHAR* BadId : { TEXT("T1"), TEXT("W1"), TEXT("Sources"), TEXT("a/b"), TEXT("日本語") })
		{
			Panel->SetNewWorldIdText(BadId);
			Panel->ClickImportFile(ImagePath);
			TestTrue(*FString::Printf(TEXT("ID「%s」の取り込みは断る"), BadId), Step(TEXT("使えないIDで取り込む")).Contains(TEXT("取り込めません")));
			TestFalse(*FString::Printf(TEXT("ID「%s」の取り込みでは世界を開かない"), BadId), Subsystem->IsOpen());
		}
		TestTrue(TEXT("T1 の中身は変わらない"), ReadWorldJson(TEXT("T1")) == T1Before);
		TestTrue(TEXT("W1 の中身は変わらない"), ReadWorldJson(TEXT("W1")) == W1Before);
		Panel->SetNewWorldIdText(WorldId);
		Panel->ClickImportFile(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("Sources") / TEXT("none_such_image.png"));
		TestTrue(TEXT("画像が無いときは断る"), Step(TEXT("無い画像を取り込む")).Contains(TEXT("取り込めません")));
		TestFalse(TEXT("失敗したときは、作りかけのフォルダーを残さない"), FPaths::DirectoryExists(WorldDir));
	}

	// 3. 取り込む（新しい世界を作って開き、反映する）。
	Panel->SetNewWorldIdText(WorldId);
	Panel->ClickImportFile(ImagePath);
	TestTrue(TEXT("取り込んで開ける"), Step(TEXT("地図画像を取り込む")).Contains(TEXT("作って開きました")));
	if (!TestTrue(TEXT("世界を開いている"), Subsystem->IsOpen()) || !TestEqual(TEXT("開いたのは新しい世界"), Subsystem->GetDoc().World.WorldId, WorldId))
	{
		return false;
	}
	TestTrue(TEXT("取り込んだ世界のフォルダーができた"), FPaths::FileExists(WorldDir / TEXT("world.json")));
	TestTrue(TEXT("取り込みのあとの状態の文に、反映の結果が出る"), Panel->GetStatusText().Contains(TEXT("反映しました")));
	TestTrue(TEXT("取り込んだ世界は一覧に出る"), Panel->GetWorldOptions().Contains(WorldId));
	TestTrue(TEXT("取り込んだ世界は分類つき"), Subsystem->GetDoc().TerrainMaskData.IsValid());
	const int32 TownCount = Subsystem->GetDoc().Towns.Num();
	if (!TestTrue(TEXT("町が 1 つ以上できる"), TownCount >= 1))
	{
		return false;
	}
	TestNotNull(TEXT("反映で地形（Landscape）ができる"), EvsWorldApplier::FindLandscape(World));
	TestTrue(TEXT("反映で建物ができる"), CountKind(World, TEXT("Building")) > 0);
	TestEqual(TEXT("取り込んだ世界を開くと、最初の町が選ばれる"), Panel->GetSelectedId(), Subsystem->GetDoc().Towns[0].Id);
	TestEqual(TEXT("一覧の行の数は、町 + 手で置いた建物 + 街道"), Panel->GetRowLabels().Num(), TownCount + Subsystem->GetDoc().Roads.Connections.Num());
	TestTrue(TEXT("取り込んだ直後は未保存の変更がない"), !Subsystem->IsDirty());

	// 4. 町を 1 つ選んで 50m 動かす。断られる町・向きがあるので、動くまで町と向きを順に試す。
	const FVector2D Directions[] = { FVector2D(5.0, 0.0), FVector2D(-5.0, 0.0), FVector2D(0.0, 5.0), FVector2D(0.0, -5.0) };
	FString MovedTownId;
	FVector2D MovedFrom = FVector2D::ZeroVector;
	FVector2D MovedBy = FVector2D::ZeroVector;
	TMap<FString, FVector2D> ActorsBefore;
	TArray<FString> CandidateIds;
	for (const FEvsTownDef& Town : Subsystem->GetDoc().Towns)
	{
		CandidateIds.Add(Town.Id);
	}
	for (const FString& CandidateId : CandidateIds)
	{
		for (const FVector2D& D : Directions)
		{
			const FEvsTownDef* Town = Subsystem->GetDoc().FindTown(CandidateId);
			const FVector2D CenterBefore = Town->Center;
			const TMap<FString, FVector2D> Before = TownBuildingActorPositions(World, Subsystem->GetDoc(), CandidateId);
			Panel->SelectRow(CandidateId);
			Panel->ClickMove(D.X, D.Y);
			Step(TEXT("町を選んで動かす"));
			if (!Subsystem->GetDoc().FindTown(CandidateId)->Center.Equals(CenterBefore))
			{
				MovedTownId = CandidateId;
				MovedFrom = CenterBefore;
				MovedBy = D * 10.0;	// 町は 10 倍（5 → 50m）動く
				ActorsBefore = Before;
				break;
			}
		}
		if (!MovedTownId.IsEmpty())
		{
			break;
		}
	}
	if (!TestFalse(TEXT("どれかの町は 50m 動かせる"), MovedTownId.IsEmpty()))
	{
		return false;
	}
	TestTrue(TEXT("動かした町の中心が 50m 動いた"), Subsystem->GetDoc().FindTown(MovedTownId)->Center.Equals(MovedFrom + MovedBy, 0.01));
	TestTrue(TEXT("動かしたあとは未保存"), Subsystem->IsDirty());
	TestTrue(TEXT("動かすと、反映の結果が状態の文に出る"), Panel->GetStatusText().Contains(TEXT("動かしました")) && Panel->GetStatusText().Contains(TEXT("反映しました")));

	// 5. 反映が付き直る：その町の建物の位置が計画と合い、動かす前の位置から 50m ずれた建物がある。
	int32 Planned = 0;
	TestEqual(TEXT("動かした町の建物が、すべて計画の位置にある"), CountPlanMismatch(World, Subsystem->GetDoc(), MovedTownId, Planned), 0);
	TestTrue(TEXT("動かした町に建物がある"), Planned > 0);
	{
		const TMap<FString, FVector2D> After = TownBuildingActorPositions(World, Subsystem->GetDoc(), MovedTownId);
		int32 FollowedTown = 0;
		for (const TPair<FString, FVector2D>& Pair : ActorsBefore)
		{
			if (const FVector2D* Now = After.Find(Pair.Key))
			{
				FollowedTown += Now->Equals(Pair.Value + MovedBy * 100.0, 100.0) ? 1 : 0;	// 1m 以内
			}
		}
		UE_LOG(LogEvsEditor, Display, TEXT("町 %s の建物 %d 棟のうち、町と一緒に 50m 動いたもの %d 棟"), *MovedTownId, ActorsBefore.Num(), FollowedTown);
		TestTrue(TEXT("町を動かすと、その町の建物が一緒に 50m 動く（付き直る）"), FollowedTown > 0);
	}

	// 6. 保存して、開き直すと町の位置が残る。
	const FVector2D CenterSaved = Subsystem->GetDoc().FindTown(MovedTownId)->Center;
	Panel->ClickSave();
	TestTrue(TEXT("保存できる"), Step(TEXT("保存")).Contains(TEXT("保存しました")));
	TestFalse(TEXT("保存すると、未保存でなくなる"), Subsystem->IsDirty());
	Panel->ClickOpen();	// 世界ID の欄には、取り込んだ世界のIDが入っている
	TestTrue(TEXT("開き直せる"), Step(TEXT("開き直す")).Contains(TEXT("開きました")));
	TestEqual(TEXT("開き直したのは取り込んだ世界"), Subsystem->GetDoc().World.WorldId, WorldId);
	if (const FEvsTownDef* Reopened = Subsystem->GetDoc().FindTown(MovedTownId))
	{
		TestTrue(TEXT("開き直すと、動かした町の位置が残っている"), Reopened->Center.Equals(CenterSaved, 0.01));
	}
	else
	{
		AddError(TEXT("開き直したら、動かした町がない"));
	}
	TestEqual(TEXT("開き直したあとも、その町の建物が計画の位置にある"), CountPlanMismatch(World, Subsystem->GetDoc(), MovedTownId, Planned), 0);
	TestEqual(TEXT("町の数は変わらない"), Subsystem->GetDoc().Towns.Num(), TownCount);

	// 7. 同じIDでもう一度取り込むと断る（いま作った世界は上書きしない）。
	{
		const FString Before = ReadWorldJson(WorldId);
		Panel->SetNewWorldIdText(WorldId);
		Panel->ClickImportFile(ImagePath);
		TestTrue(TEXT("すでにあるIDへの取り込みは断る"), Step(TEXT("同じIDで取り込む")).Contains(TEXT("取り込めません")));
		TestTrue(TEXT("断ったあとも、世界の中身は変わらない"), ReadWorldJson(WorldId) == Before);
		TestTrue(TEXT("断ったあとも、開いていた町の位置は残る"), Subsystem->GetDoc().FindTown(MovedTownId)->Center.Equals(CenterSaved, 0.01));
	}
	return true;
}

#endif
