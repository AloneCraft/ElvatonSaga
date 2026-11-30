// 「新しい世界」（実装仕様 M1_レベルエディター/05「新しい世界を作る」、受入 P7）を、レベルエディターの専用タブで人と同じ順番に操作する試験。
// 順：断られる場合 → 新しい世界を作る（空の意味データ・新しいレベル・光源・Landscape・世界情報）→ 町を 2 つ足して街道でつなぐ
//     → 保存（意味データとレベルを一緒に）→ 開き直すと、町と街道が残り、反映済みの計画ハッシュが文書と一致する（「生成物が古い」にならない）。
// 作る世界は試験用の ID（TNEWWORLD）で、最後に世界のフォルダーとレベルのファイルを消す。正本の WorldData/T1 は書き換えない。
// Landscape へ書くので、名前を「EvsGpu.」で始め、Tools/test_gpu.bat で実行する。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "RHIGlobals.h"
#include "Landscape.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "EvsWorldActors.h"
#include "EvsWorldApplier.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldGen.h"
#include "EvsWorldPanel.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsPanelNewWorld
{
	const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	template <typename T>
	int32 CountActors(UWorld* World)
	{
		int32 Count = 0;
		for (TActorIterator<T> It(World); It; ++It)
		{
			++Count;
		}
		return Count;
	}

	int32 CountKind(UWorld* World, const TCHAR* Kind)
	{
		int32 Count = 0;
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			Count += It->Kind == FName(Kind) ? 1 : 0;
		}
		return Count;
	}

	FString LevelFile(const FString& WorldId)
	{
		return FPackageName::LongPackageNameToFilename(UEvsWorldEditorSubsystem::GetWorldLevelPath(WorldId), FPackageName::GetMapPackageExtension());
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPanelNewWorldTest, "EvsGpu.Editor.Panel.NewWorld", EvsPanelNewWorld::TestFlags)
bool FEvsPanelNewWorldTest::RunTest(const FString& Parameters)
{
	using namespace EvsPanelNewWorld;
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
		return false;
	}
	const FString WorldId = TEXT("TNEWWORLD");
	const FString WorldDir = UEvsWorldEditorSubsystem::GetWorldDirectory(WorldId);
	const FString MapFile = LevelFile(WorldId);
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("サブシステム"), Subsystem) || !UEditorLoadingAndSavingUtils::NewBlankMap(false))
	{
		return false;
	}
	Subsystem->CloseWorld();
	// 前回の残りがあれば消す。どこで終わっても、試験で作った世界とレベルを消す。
	auto CleanUp = [&]()
	{
		Subsystem->CloseWorld();
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		IFileManager::Get().DeleteDirectory(*WorldDir, false, true);
		IFileManager::Get().Delete(*MapFile, false, true, true);
	};
	CleanUp();
	ON_SCOPE_EXIT { CleanUp(); };

	TSharedRef<SEvsWorldPanel> Panel = SNew(SEvsWorldPanel);
	int32 StepNo = 0;
	auto Step = [&](const TCHAR* What)
	{
		const FString Status = Panel->GetStatusText();
		UE_LOG(LogEvsEditor, Display, TEXT("操作 %02d「%s」→ 状態の文：%s"), ++StepNo, What, *Status);
		TestFalse(FString::Printf(TEXT("操作 %02d「%s」：状態の文が出る"), StepNo, What), Status.IsEmpty());
		return Status;
	};

	// 1. 断られる場合：正本の T1 の ID、英数字以外。何も書かない。
	Panel->ClickNewWorld(TEXT("T1"), TEXT(""), 7);
	TestTrue(TEXT("T1 の ID では作れない"), Step(TEXT("T1 で新しい世界")).Contains(TEXT("作れません")));
	Panel->ClickNewWorld(TEXT("新しい"), TEXT(""), 7);
	TestTrue(TEXT("英数字以外の ID では作れない"), Step(TEXT("日本語の ID で新しい世界")).Contains(TEXT("作れません")));
	TestFalse(TEXT("断られたときは、レベルのファイルを作らない"), FPaths::FileExists(MapFile));

	// 2. 新しい世界を作る。
	Panel->ClickNewWorld(WorldId, TEXT("試験の新しい世界"), 4242);
	const FString Created = Step(TEXT("新しい世界を作る"));
	if (!TestTrue(TEXT("新しい世界を作れた旨が出る"), Created.Contains(TEXT("新しい世界")) && Created.Contains(TEXT("保存しました"))))
	{
		return false;
	}
	UWorld* World = GEditor->GetEditorWorldContext().World();
	TestTrue(TEXT("世界が開いている"), Subsystem->IsOpen() && Subsystem->GetDoc().World.WorldId == WorldId);
	TestEqual(TEXT("表示名"), Subsystem->GetDoc().World.Name, FString(TEXT("試験の新しい世界")));
	TestEqual(TEXT("種"), Subsystem->GetDoc().World.Seed, static_cast<int64>(4242));
	TestEqual(TEXT("広さ"), Subsystem->GetDoc().World.SizeM, 4032);
	TestTrue(TEXT("空の意味データ（町・川・山地なし）"), Subsystem->GetDoc().Towns.Num() == 0 && Subsystem->GetDoc().Sketch.Rivers.Num() == 0 && Subsystem->GetDoc().Sketch.Mountains.Num() == 0);
	TestTrue(TEXT("WorldData/<世界ID>/world.json ができる"), FPaths::FileExists(WorldDir / TEXT("world.json")));
	TestTrue(TEXT("レベルのファイル（L_EvsWorld_<世界ID>）ができる"), FPaths::FileExists(MapFile));
	TestEqual(TEXT("開いているレベルが、その世界のレベル"), World ? World->GetOutermost()->GetName() : FString(), UEvsWorldEditorSubsystem::GetWorldLevelPath(WorldId));
	TestEqual(TEXT("Landscape が 1 つある"), CountActors<ALandscape>(World), 1);
	TestEqual(TEXT("世界情報が 1 つある"), CountActors<AEvsWorldInfo>(World), 1);
	TestTrue(TEXT("光源（太陽・空の光・霧）がある"), CountActors<ADirectionalLight>(World) >= 1 && CountActors<ASkyLight>(World) >= 1 && CountActors<AExponentialHeightFog>(World) >= 1);
	TestFalse(TEXT("空の世界の検査に誤りが無い"), Subsystem->GetLastCheck().HasError());
	Panel->ClickNewWorld(WorldId, TEXT(""), 1);
	TestTrue(TEXT("同じ ID ではもう作れない（上書きしない）"), Step(TEXT("同じ ID で新しい世界")).Contains(TEXT("作れません")));

	// 3. 町を 2 つ足して街道でつなぎ、反映する。
	FString TownA, TownB, Road, Error;
	TestTrue(FString::Printf(TEXT("町 A を足せる（%s）"), *Error), Subsystem->AddTown(FVector2D(-600.0, 200.0), 120.0, TownA, Error));
	TestTrue(FString::Printf(TEXT("町 B を足せる（%s）"), *Error), Subsystem->AddTown(FVector2D(600.0, -200.0), 120.0, TownB, Error));
	TestTrue(FString::Printf(TEXT("町 A と B を街道でつなげる（%s）"), *Error), Subsystem->AddConnection(TownA, TownB, Road, Error));
	Panel->ClickApply();
	const FString Applied = Step(TEXT("町と街道を反映する"));
	TestTrue(TEXT("反映した旨が出る"), Applied.Contains(TEXT("反映しました")));
	TestFalse(TEXT("町と街道を足した世界の検査に誤りが無い"), Subsystem->GetLastCheck().HasError());
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Subsystem->GetDoc());
	TestEqual(TEXT("街道が 1 本できる"), Plan.Highways.Num(), 1);
	TestEqual(TEXT("ビューポートに街道が 1 本置かれる"), CountKind(World, TEXT("Highway")), 1);
	TestTrue(TEXT("町の建物が置かれる"), CountKind(World, TEXT("Building")) > 0 && CountKind(World, TEXT("Building")) == Plan.Buildings.Num());

	// 3b. UE のレベル保存（Ctrl+S）でも、意味データが一緒に保存される（DEC-144）。
	{
		TestTrue(TEXT("町と街道を足した後は、未保存の変更がある"), Subsystem->IsDirty());
		TestTrue(TEXT("UE のレベル保存ができる"), UEditorLoadingAndSavingUtils::SaveMap(World, UEvsWorldEditorSubsystem::GetWorldLevelPath(WorldId)));
		TestFalse(TEXT("レベルを保存すると、意味データも保存される（未保存の変更が無くなる）"), Subsystem->IsDirty());
		FEvsWorldDoc OnDisk;
		TArray<FString> LoadErrors;
		TestTrue(TEXT("保存した意味データに、足した町が入っている"), EvsWorldDocIO::Load(WorldDir, OnDisk, LoadErrors) && OnDisk.FindTown(TownA) && OnDisk.FindTown(TownB));
	}

	// 4. 保存（意味データとレベルを一緒に）。開き直すと、町と街道が残り、反映済みの計画ハッシュが文書から求めたものと一致する。
	const FDateTime MapTimeBefore = IFileManager::Get().GetTimeStamp(*MapFile);
	Panel->ClickSave();
	TestTrue(TEXT("保存した旨が出る"), Step(TEXT("保存する")).Contains(TEXT("保存しました")));
	TestTrue(TEXT("保存すると、レベルのファイルも書き直される"), IFileManager::Get().GetTimeStamp(*MapFile) >= MapTimeBefore && !Subsystem->IsDirty());
	const FString HashBefore = EvsWorldGen::PlanHash(Plan);
	Subsystem->CloseWorld();
	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	UWorld* Reloaded = UEditorLoadingAndSavingUtils::LoadMap(UEvsWorldEditorSubsystem::GetWorldLevelPath(WorldId));
	TArray<FString> Errors;
	if (!TestNotNull(TEXT("保存したレベルを開ける"), Reloaded) || !TestTrue(TEXT("保存した世界を開ける"), Subsystem->OpenWorld(WorldId, Errors)))
	{
		return false;
	}
	TestEqual(TEXT("開き直しても町が 2 つある"), Subsystem->GetDoc().Towns.Num(), 2);
	TestEqual(TEXT("開き直しても接続が 1 つある"), Subsystem->GetDoc().Roads.Connections.Num(), 1);
	TestEqual(TEXT("開き直した文書の計画ハッシュが、保存前と同じ"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Subsystem->GetDoc())), HashBefore);
	TestEqual(TEXT("レベルの反映済みの計画ハッシュが、文書と一致する（「生成物が古い」にならない）"), EvsWorldApplier::AppliedPlanHash(Reloaded), HashBefore);
	TestEqual(TEXT("開き直したレベルに、街道が 1 本残る"), CountKind(Reloaded, TEXT("Highway")), 1);

	// 5. 専用タブの「開く」：生成物が最新なら作り直さない。古ければ「生成物が古い」と出し、自動では作り直さない（04「版と競合」、受入 P6）。
	Panel->ClickOpen();
	const FString OpenedFresh = Step(TEXT("最新のレベルで開く"));
	TestTrue(TEXT("最新なら、作り直さなかった旨が出る（「生成物が古い」は出ない）"), OpenedFresh.Contains(TEXT("作り直しませんでした")) && !OpenedFresh.Contains(TEXT("生成物が古い")));
	TestTrue(TEXT("最新のレベルを使うと、取っ手も置かれる"), Subsystem->GetHandles().Num() > 0);
	AEvsWorldInfo* Info = nullptr;
	for (TActorIterator<AEvsWorldInfo> It(Reloaded); It; ++It)
	{
		Info = *It;
	}
	if (TestNotNull(TEXT("世界情報がある"), Info))
	{
		Info->AppliedPlanHash = TEXT("0000000000000000");	// 別の計画で作られたレベルの代わり
		const int32 BuildingsBefore = CountKind(Reloaded, TEXT("Building"));
		Panel->ClickOpen();
		const FString OpenedStale = Step(TEXT("古いレベルで開く"));
		TestTrue(TEXT("古いときは「生成物が古い」と全再生成を促す旨が出る"), OpenedStale.Contains(TEXT("生成物が古い")) && OpenedStale.Contains(TEXT("全再生成")));
		TestEqual(TEXT("古いときは自動では作り直さない（反映済みの計画ハッシュは変わらない）"), Info->AppliedPlanHash, FString(TEXT("0000000000000000")));
		TestEqual(TEXT("古いときは生成物を触らない"), CountKind(Reloaded, TEXT("Building")), BuildingsBefore);
		Panel->ClickRegenerate();
		Step(TEXT("全再生成する"));
		TestEqual(TEXT("全再生成すると、反映済みの計画ハッシュが文書と一致する"), EvsWorldApplier::AppliedPlanHash(Reloaded), HashBefore);
	}

	// 6. 専用タブのボタンで、町を足し、街道でつなぎ、街道を消し、町を消す（04「編集操作の一覧」）。
	{
		const TArray<FString> TownsBefore = [&]() { TArray<FString> Ids; for (const FEvsTownDef& T : Subsystem->GetDoc().Towns) { Ids.Add(T.Id); } return Ids; }();
		Panel->ClickAddTownAt(FVector2D(0.0, 900.0));
		TestTrue(TEXT("ボタンで町を足すと、足した旨が出る"), Step(TEXT("町を足す")).Contains(TEXT("足しました")));
		FString TownC;
		for (const FEvsTownDef& T : Subsystem->GetDoc().Towns)
		{
			TownC = TownsBefore.Contains(T.Id) ? TownC : T.Id;
		}
		if (TestFalse(TEXT("町が 1 つ増える"), TownC.IsEmpty()))
		{
			TestEqual(TEXT("足した町が一覧で選ばれる"), Panel->GetSelectedId(), TownC);
			Panel->SelectRow(TownA);
			Panel->ClickMarkConnectFrom();
			Panel->SelectRow(TownC);
			Panel->ClickConnectTo();
			TestTrue(TEXT("起点の町と選んだ町を街道でつなげる"), Step(TEXT("町 A と足した町をつなぐ")).Contains(TEXT("つなぎました")));
			TestEqual(TEXT("街道が 2 本になる"), CountKind(Reloaded, TEXT("Highway")), 2);
			const FEvsConnectionDef* NewRoad = Subsystem->GetDoc().Roads.Connections.FindByPredicate([&](const FEvsConnectionDef& C) { return C.ToTown == TownC || C.FromTown == TownC; });
			if (TestNotNull(TEXT("足した接続がある"), NewRoad))
			{
				const FString RoadId = NewRoad->Id;
				Panel->SelectRow(RoadId);
				Panel->ClickRemove();
				TestTrue(TEXT("選んだ街道を消せる"), Step(TEXT("街道を消す")).Contains(TEXT("消しました")) && !Subsystem->GetDoc().Roads.Connections.ContainsByPredicate([&](const FEvsConnectionDef& C) { return C.Id == RoadId; }));
				TestEqual(TEXT("街道を消すと、ビューポートの街道も 1 本に戻る"), CountKind(Reloaded, TEXT("Highway")), 1);
			}
			Panel->SelectRow(TownC);
			Panel->ClickRemove();
			TestTrue(TEXT("選んだ町を消せる（無人の実行では確認の窓を出さない）"), Step(TEXT("町を消す")).Contains(TEXT("消しました")) && !Subsystem->GetDoc().FindTown(TownC));
			TestEqual(TEXT("町を消すと、町が 2 つに戻る"), Subsystem->GetDoc().Towns.Num(), 2);
		}
	}

	// 7. 一覧の右クリックのメニュー（05「一覧の右クリック」。DEC-146）。
	{
		using EvsWorldPanelDetail::EEvsContextAction;
		Panel->SelectRow(TownA);
		TestTrue(TEXT("町の右クリックに、建物を足す・再レイアウト・視点が出る"), Panel->GetContextActions().Contains(EEvsContextAction::AddBuilding) && Panel->GetContextActions().Contains(EEvsContextAction::Relayout) && Panel->GetContextActions().Contains(EEvsContextAction::Focus));
		Panel->ClickContext(EEvsContextAction::Focus);
		TestTrue(TEXT("ここへ視点を移せる"), Step(TEXT("町へ視点を移す")).Contains(TEXT("視点を移しました")));
		Panel->ClickContext(EEvsContextAction::AddBuilding);
		TestTrue(TEXT("右クリックから民家を足せる"), Step(TEXT("民家を足す")).Contains(TEXT("足しました")));
		const FString BuildingId = Panel->GetSelectedId();
		const FEvsBuildingDef* Added = Subsystem->GetDoc().FindBuilding(BuildingId);
		if (TestNotNull(TEXT("足した建物が選ばれる"), Added))
		{
			TestTrue(TEXT("建物の右クリックに、複製・世界固定が出る"), Panel->GetContextActions().Contains(EEvsContextAction::Duplicate) && Panel->GetContextActions().Contains(EEvsContextAction::ToggleWorldFixed));
			Panel->ClickContext(EEvsContextAction::ToggleWorldFixed);
			TestTrue(TEXT("右クリックで世界固定にできる"), Step(TEXT("世界固定にする")).Contains(TEXT("世界固定にしました")) && Subsystem->GetDoc().FindBuilding(BuildingId)->Placement == EEvsPlacement::WorldFixed);
			Panel->SelectRow(BuildingId);
			Panel->ClickContext(EEvsContextAction::ToggleWorldFixed);
			TestTrue(TEXT("もう一度選ぶと世界固定を解除できる"), Step(TEXT("世界固定を解除する")).Contains(TEXT("外しました")) && Subsystem->GetDoc().FindBuilding(BuildingId)->Placement == EEvsPlacement::Manual);
			Panel->SelectRow(BuildingId);
			const int32 CountBefore = Subsystem->GetDoc().FindTown(TownA)->Buildings.Num();
			Panel->ClickContext(EEvsContextAction::Duplicate);
			TestTrue(TEXT("右クリックで建物を複製できる"), Step(TEXT("建物を複製する")).Contains(TEXT("複製して")) && Panel->GetSelectedId() != BuildingId);
			TestTrue(TEXT("複製すると建物が増える"), Subsystem->GetDoc().FindTown(TownA)->Buildings.Num() > CountBefore);
		}
		Panel->SelectRow(TownA);
		Panel->ClickContext(EEvsContextAction::Relayout);
		TestTrue(TEXT("右クリックで町を再レイアウトできる"), Step(TEXT("町を再レイアウトする")).Contains(TEXT("再レイアウトしました")));
		TestTrue(TEXT("再レイアウトしても、手で置いた建物は残る"), Subsystem->GetDoc().FindBuilding(BuildingId) != nullptr);
		Panel->ClearRowSelection();
		TestEqual(TEXT("何も選んでいなければ、右クリックの項目は出ない"), Panel->GetContextActions().Num(), 0);
	}

	// 9. 検査だけ実行・門を付け直す・世界の種を変える・マップを広げる（DEC-152）。
	{
		using EvsWorldPanelDetail::EEvsContextAction;
		Panel->ClickCheckOnly();
		TestTrue(TEXT("検査だけ実行できる"), Step(TEXT("検査だけ実行")).Contains(TEXT("検査だけ実行しました")));
		const int32 RevBefore = Subsystem->GetRevision();
		TestTrue(FString::Printf(TEXT("状態の 1 行に文書 revision が出る（%s）"), *Panel->GetStateLine()), Panel->GetStateLine().Contains(FString::Printf(TEXT("文書 revision %d"), RevBefore)));
		Panel->SelectRow(TownA);
		TestTrue(TEXT("町の右クリックに「門を付け直す」が出る"), Panel->GetContextActions().Contains(EEvsContextAction::ResetGates));
		Panel->ClickContext(EEvsContextAction::ResetGates);
		TestTrue(TEXT("門を付け直せる"), Step(TEXT("門を付け直す")).Contains(TEXT("門を付け直しました")));
		TestEqual(TEXT("編集が成り立つと、文書 revision が 1 進む（DEC-166）"), Subsystem->GetRevision(), RevBefore + 1);
		TestTrue(TEXT("未保存の変更があると、状態の 1 行に * が出る"), Panel->GetStateLine().Contains(TEXT("未保存 *")));
		const int64 OldSeed = Subsystem->GetDoc().World.Seed;
		const int32 NewSeed = static_cast<int32>(OldSeed % 900000) + 11;
		Panel->ClickSetWorldSeed(NewSeed);
		TestTrue(TEXT("世界の種を変えられる"), Step(TEXT("世界の種を変える")).Contains(TEXT("世界の種を")) && Subsystem->GetDoc().World.Seed == NewSeed);
		Panel->ClickExpand(0);
		TestTrue(TEXT("未保存のときは、マップを広げるのを断る"), Step(TEXT("未保存で広げる")).Contains(TEXT("先に保存")));
		Panel->ClickSave();
		Panel->ClickExpand(0);
		const FString Expanded = Step(TEXT("マップを広げる"));
		TestTrue(TEXT("マップを広げると、別名の世界として保存し、レベルへは反映しない旨が出る"), Expanded.Contains(TEXT("8064")) && Expanded.Contains(TEXT("レベルへは反映しません")));
		const FString NewDir = UEvsWorldEditorSubsystem::GetWorldDirectory(WorldId + TEXT("_b8064"));
		TestTrue(TEXT("広げた世界のフォルダーができる"), FPaths::DirectoryExists(NewDir));
		IFileManager::Get().DeleteDirectory(*NewDir, false, true);	// 試験で作った世界を片付ける
	}

	// 10. 街道の右クリック：中継点を足す・消す（DEC-165）。
	{
		using EvsWorldPanelDetail::EEvsContextAction;
		Panel->SelectRow(Road);
		TestTrue(TEXT("街道の右クリックに「中継点を足す」が出る"), Panel->GetContextActions().Contains(EEvsContextAction::AddWaypoint));
		Panel->ClickContext(EEvsContextAction::AddWaypoint);
		const FEvsConnectionDef* C = Subsystem->GetDoc().Roads.Connections.FindByPredicate([&Road](const FEvsConnectionDef& X) { return X.Id == Road; });
		TestTrue(TEXT("右クリックで中継点を足せる"), Step(TEXT("中継点を足す")).Contains(TEXT("中継点を足しました")) && C && C->Waypoints.Num() == 1);
		Panel->SelectRow(Road);
		TestTrue(TEXT("中継点があると「最後の中継点を消す」が出る"), Panel->GetContextActions().Contains(EEvsContextAction::RemoveWaypoint));
		Panel->ClickContext(EEvsContextAction::RemoveWaypoint);
		C = Subsystem->GetDoc().Roads.Connections.FindByPredicate([&Road](const FEvsConnectionDef& X) { return X.Id == Road; });
		TestTrue(TEXT("右クリックで中継点を消せる"), Step(TEXT("中継点を消す")).Contains(TEXT("消しました")) && C && C->Waypoints.Num() == 0);
	}

	// 8. 保護範囲を足すボタン（DEC-147）。
	{
		const int32 AreasBefore = Subsystem->GetDoc().Protect.Areas.Num();
		Panel->ClickAddProtectAt(FVector2D(0.0, -900.0));
		TestTrue(TEXT("ボタンで保護範囲を足せる"), Step(TEXT("保護範囲を足す")).Contains(TEXT("足しました")) && Subsystem->GetDoc().Protect.Areas.Num() == AreasBefore + 1);
	}

	// 11. 一覧は木の形（05「専用タブの構成」。DEC-167）：世界の下に町・街道と橋・川・山地・森・保護範囲、町の下に門と建物。
	{
		using EvsWorldPanelDetail::EEvsContextAction;
		const FEvsWorldDoc& Doc = Subsystem->GetDoc();
		const TArray<FString> Lines = Panel->GetTreeLines();
		auto HasLine = [&Lines](const FString& Prefix) { return Lines.ContainsByPredicate([&Prefix](const FString& L) { return L.StartsWith(Prefix); }); };
		TestTrue(TEXT("根は世界"), Lines.Num() > 0 && Lines[0].StartsWith(TEXT("世界 ") + Doc.World.WorldId));
		TestTrue(TEXT("世界の下に 6 つの見出し"), HasLine(FString::Printf(TEXT("・町（%d）"), Doc.Towns.Num())) && HasLine(FString::Printf(TEXT("・街道と橋（%d）"), Doc.Roads.Connections.Num()))
			&& HasLine(FString::Printf(TEXT("・川（%d）"), Doc.Sketch.Rivers.Num())) && HasLine(FString::Printf(TEXT("・山地（%d）"), Doc.Sketch.Mountains.Num()))
			&& HasLine(FString::Printf(TEXT("・森（%d）"), Doc.Sketch.Forests.Num())) && HasLine(FString::Printf(TEXT("・保護範囲（%d）"), Doc.Protect.Areas.Num())));
		TestTrue(TEXT("町は見出しの下（深さ 2）、その下に門と建物の見出し（深さ 3）"), Doc.Towns.Num() > 0 && HasLine(TEXT("・・町 ") + Doc.Towns[0].Name)
			&& HasLine(FString::Printf(TEXT("・・・門（%d）"), Doc.Towns[0].Gates.Num())) && HasLine(TEXT("・・・建物（手で置いた ")));
		const FString AreaId = Doc.Protect.Areas.Num() > 0 ? Doc.Protect.Areas.Last().Id : FString();
		TestTrue(TEXT("保護範囲の行を選べる"), Panel->SelectRow(AreaId) && Panel->GetSelectedId() == AreaId);
		TestTrue(TEXT("保護範囲の行の右クリックは「視点を移す」だけ"), Panel->GetContextActions() == TArray<EEvsContextAction>({ EEvsContextAction::Focus }));
		Panel->ClickMove(1.0, 0.0);
		TestTrue(TEXT("保護範囲はボタンで動かさず、理由を出す"), Step(TEXT("保護範囲を動かす")).Contains(TEXT("動かせません")));
		Panel->ClickRemove();
		TestTrue(TEXT("保護範囲はボタンで消さず、理由を出す"), Step(TEXT("保護範囲を消す")).Contains(TEXT("消せません")) && Subsystem->GetDoc().Protect.Areas.ContainsByPredicate([&AreaId](const FEvsProtectArea& A) { return A.Id == AreaId; }));
		Panel->ClickContext(EEvsContextAction::Focus);
		TestTrue(TEXT("保護範囲へ視点を移せる"), Step(TEXT("保護範囲へ視点")).Contains(TEXT("視点を移しました")));
		if (Doc.Towns.Num() > 0 && Doc.Towns[0].Gates.Num() > 0)
		{
			const FString GateId = Doc.Towns[0].Gates[0].Id;
			TestTrue(TEXT("門の行を選べる"), Panel->SelectRow(GateId));
			Panel->ClickContext(EEvsContextAction::Focus);
			TestTrue(TEXT("門の行から町へ視点を移せる"), Step(TEXT("門へ視点")).Contains(TEXT("視点を移しました")));
		}
		// 町の取っ手は、文書の門の数だけ門の印を持つ（05「取っ手」。DEC-168）。
		for (const FEvsTownDef& T : Doc.Towns)
		{
			const AEvsHandleActor* TownHandle = Subsystem->FindHandle(T.Id);
			TestTrue(FString::Printf(TEXT("町 %s の取っ手に門の印が %d 個"), *T.Id, T.Gates.Num()), TownHandle && TownHandle->GetGateAngles().Num() == T.Gates.Num());
		}
		int32 ManualCount = 0;
		for (const FEvsTownDef& T : Doc.Towns)
		{
			for (const FEvsBuildingDef& B : T.Buildings)
			{
				ManualCount += B.Placement != EEvsPlacement::Auto ? 1 : 0;
			}
		}
		TestEqual(TEXT("町・建物・街道の行の数（見出し・門などは数えない）"), Panel->GetRowLabels().Num(), Doc.Towns.Num() + Doc.Roads.Connections.Num() + ManualCount);
	}
	return true;
}

#endif
