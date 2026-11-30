// レベルエディターの専用タブの「検査の結果」と「取り消し・やり直し」を、人と同じ順番で操作する探索の試験。
// 本物のボタンの処理（SEvsWorldPanel::Click*）を呼び、押すたびに、状態の文・検査結果の一覧・文書・ビューポートの生成物を確かめる。
// 正本の WorldData/T1 を書き換えないよう、写しの世界 TUNDO を作って使い、最後に消す（保存は写しにだけ行う）。
// Landscape へ書くので、名前を「EvsGpu.」で始め、Tools/test_gpu.bat で実行する。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "RHIGlobals.h"
#include "EvsWorldActors.h"
#include "EvsWorldApplier.h"
#include "EvsWorldCheck.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldGen.h"
#include "EvsWorldPanel.h"

#if WITH_DEV_AUTOMATION_TESTS

// 町の建物のうち、最後の手置きの建物の ID（補完で置き直された自動の建物も一覧に入るため。DEC-142）。
static FString EvsLastManualIdU(const FEvsTownDef& Town)
{
	FString Id;
	for (const FEvsBuildingDef& B : Town.Buildings)
	{
		Id = B.Placement != EEvsPlacement::Auto ? B.Id : Id;
	}
	return Id;
}


namespace EvsPanelUndoCheck
{
	const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	int32 CountBuildingActors(UWorld* World)
	{
		int32 Count = 0;
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			Count += It->Kind == FName(TEXT("Building")) ? 1 : 0;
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

	int32 TownQuotaTotal(const FEvsTownDef& Town)
	{
		int32 Total = 0;
		for (const TPair<FString, int32>& Pair : Town.BuildingQuota)
		{
			Total += Pair.Value;
		}
		return Total;
	}

	bool HasIssue(const FEvsCheckReport& Report, const TCHAR* CheckId, const FString& TargetId)
	{
		return Report.Issues.ContainsByPredicate([CheckId, &TargetId](const FEvsCheckIssue& Issue)
		{
			return Issue.Severity == EEvsCheckSeverity::Error && Issue.CheckId == CheckId && Issue.TargetId == TargetId;
		});
	}

	// 試験世界 T1 を、別の世界ID として写す（保存はこの写しにだけ行う）。
	bool CopyWorldT1(const FString& WorldId)
	{
		const FString From = UEvsWorldEditorSubsystem::GetWorldDirectory(TEXT("T1"));
		const FString To = UEvsWorldEditorSubsystem::GetWorldDirectory(WorldId);
		IFileManager::Get().DeleteDirectory(*To, false, true);
		FEvsWorldDoc Doc;
		TArray<FString> Errors;
		if (!EvsWorldDocIO::Load(From, Doc, Errors))
		{
			return false;
		}
		Doc.World.WorldId = WorldId;
		return EvsWorldDocIO::Save(To, Doc, Errors);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPanelUndoCheckTest, "EvsGpu.Editor.Panel.UndoAndCheck", EvsPanelUndoCheck::TestFlags)
bool FEvsPanelUndoCheckTest::RunTest(const FString& Parameters)
{
	using namespace EvsPanelUndoCheck;
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
		return false;
	}
	const FString WorldId = TEXT("TUNDO");
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!TestNotNull(TEXT("サブシステムとマップ"), Subsystem) || !World || !TestTrue(TEXT("試験世界を写せる"), CopyWorldT1(WorldId)))
	{
		return false;
	}
	TSharedRef<SEvsWorldPanel> Panel = SNew(SEvsWorldPanel);
	int32 StepNo = 0;
	auto Step = [&](const TCHAR* What)
	{
		const FString Status = Panel->GetStatusText();
		UE_LOG(LogEvsEditor, Display, TEXT("操作 %02d「%s」→ 状態の文：%s ／ 検査：%s ／ 選択：%s ／ 建物 %d ／ 取り消せる %d・やり直せる %d"), ++StepNo, What, *Status,
			*Panel->GetCheckSummaryText(), *Panel->GetSelectedId(), CountBuildingActors(World), Subsystem->GetUndoCount(), Subsystem->GetRedoCount());
		TestFalse(FString::Printf(TEXT("操作 %02d「%s」：状態の文が出る"), StepNo, What), Status.IsEmpty());
		return Status;
	};

	// 1. T1 の写しを開く（開くと検査して反映する）。
	Panel->SetWorldIdText(WorldId);
	Panel->ClickOpen();
	TestTrue(TEXT("開いて反映できる"), Step(TEXT("開く")).Contains(TEXT("反映しました")));
	const FEvsCheckReport& AtOpen = Subsystem->GetLastCheck();
	TestTrue(TEXT("開いたときに検査している"), AtOpen.bRan);
	for (const FEvsCheckIssue& Issue : AtOpen.Issues)
	{
		if (Issue.Severity == EEvsCheckSeverity::Error)
		{
			AddError(FString::Printf(TEXT("T1 の写しに誤りが出た：%s"), *Issue.ToString()));
		}
	}
	TestEqual(TEXT("T1 の写しに誤りは無い"), AtOpen.CountErrors(), 0);
	TestTrue(TEXT("結果が空でも、未確認が出る（合格と読ませない）"), AtOpen.NotRun.Num() > 0);
	bool bAllReasons = true;
	for (const FEvsCheckNotRun& NotRun : AtOpen.NotRun)
	{
		bAllReasons &= !NotRun.CheckId.IsEmpty() && !NotRun.Reason.IsEmpty();
	}
	TestTrue(TEXT("未確認には、検査の番号と理由がある"), bAllReasons);
	TestTrue(TEXT("数の行に、未確認の数が出る"), Panel->GetCheckSummaryText().Contains(FString::Printf(TEXT("未確認 %d"), AtOpen.NotRun.Num())));
	const TArray<FString> RowsAtOpen = Panel->GetCheckRowTexts();
	TestEqual(TEXT("検査結果の一覧の行数 = 誤り + 注意 + 未確認"), RowsAtOpen.Num(), AtOpen.Issues.Num() + AtOpen.NotRun.Num());
	int32 NotRunRows = 0;
	for (const FString& Row : RowsAtOpen)
	{
		NotRunRows += Row.StartsWith(TEXT("▲ 未確認：")) ? 1 : 0;
	}
	TestEqual(TEXT("未確認の行が「未確認：…」で出る"), NotRunRows, AtOpen.NotRun.Num());
	TestTrue(TEXT("開いた直後は、取り消せる操作が無い"), !Subsystem->CanUndo() && !Subsystem->CanRedo());
	Panel->ClickUndo();
	TestTrue(TEXT("取り消せる操作が無いとき、理由を出す"), Step(TEXT("開いた直後に取り消す")).Contains(TEXT("取り消せません")));
	const int32 BuildingsAtOpen = CountBuildingActors(World);
	TestTrue(TEXT("反映で建物ができている"), BuildingsAtOpen > 0);

	// 2. 町 C を選び、建物を足す。
	const FString TownC = Subsystem->GetDoc().Towns.Last().Id;
	Panel->SelectRow(TownC);
	const int32 QuotaBefore = TownQuotaTotal(*Subsystem->GetDoc().FindTown(TownC));
	Panel->ClickAdd(EEvsBuildingType::House);
	Step(TEXT("町 C に民家を足す"));
	const FEvsTownDef* TownAfterAdd = Subsystem->GetDoc().FindTown(TownC);
	const FString NewId = TownAfterAdd ? EvsLastManualIdU(*TownAfterAdd) : FString();	// 最後の手置きの建物（DEC-142）
	if (!TestFalse(TEXT("足せた"), NewId.IsEmpty()))
	{
		return false;
	}
	const int32 SerialAfterAdd = Subsystem->GetDoc().World.NextSerial;
	TestEqual(TEXT("足すと、町の建物の数が 1 つ増える"), TownQuotaTotal(*TownAfterAdd), QuotaBefore + 1);
	TestEqual(TEXT("足すと、ビューポートの建物が 1 つ増える"), CountBuildingActors(World), BuildingsAtOpen + 1);
	TestTrue(TEXT("足したあとは取り消せる"), Subsystem->CanUndo());

	// 3. 取り消す → 建物の数が元に戻る。
	Panel->ClickUndo();
	TestTrue(TEXT("取り消すと、取り消した旨と反映の結果が出る"), Step(TEXT("取り消す")).Contains(TEXT("取り消しました")) && Panel->GetStatusText().Contains(TEXT("反映しました")));
	TestEqual(TEXT("取り消すと、町の建物の数が元に戻る"), TownQuotaTotal(*Subsystem->GetDoc().FindTown(TownC)), QuotaBefore);
	TestNull(TEXT("取り消すと、足した建物が文書から消える"), Subsystem->GetDoc().FindBuilding(NewId));
	TestEqual(TEXT("取り消すと、ビューポートの建物の数が元に戻る"), CountBuildingActors(World), BuildingsAtOpen);
	TestNull(TEXT("取り消すと、足した建物がビューポートから消える"), FindGeneratedActor(World, NewId));
	TestTrue(TEXT("取り消しても nextSerial は戻らない（欠番にする）"), Subsystem->GetDoc().World.NextSerial >= SerialAfterAdd);
	TestTrue(TEXT("取り消したあとは、やり直せる"), Subsystem->CanRedo());
	TestEqual(TEXT("取り消したあとも、誤りは無い"), Subsystem->GetLastCheck().CountErrors(), 0);

	// 4. やり直す → 足した建物が戻る。
	Panel->ClickRedo();
	TestTrue(TEXT("やり直すと、やり直した旨と反映の結果が出る"), Step(TEXT("やり直す")).Contains(TEXT("やり直しました")) && Panel->GetStatusText().Contains(TEXT("反映しました")));
	TestNotNull(TEXT("やり直すと、足した建物が文書に戻る"), Subsystem->GetDoc().FindBuilding(NewId));
	TestEqual(TEXT("やり直すと、町の建物の数が増えた状態に戻る"), TownQuotaTotal(*Subsystem->GetDoc().FindTown(TownC)), QuotaBefore + 1);
	TestEqual(TEXT("やり直すと、ビューポートの建物の数が増えた状態に戻る"), CountBuildingActors(World), BuildingsAtOpen + 1);
	TestNotNull(TEXT("やり直すと、足した建物がビューポートに戻る"), FindGeneratedActor(World, NewId));
	Panel->ClickRedo();
	TestTrue(TEXT("やり直せる操作が無いとき、理由を出す"), Step(TEXT("やり直せないのにやり直す")).Contains(TEXT("やり直せません")));

	// 5. 町 C を川へ向けて 100m ずつ動かし続ける。川に近すぎる位置への移動は、検査（CHK-03）で断られる。
	//    （町どうしの近さは動かす操作が先に断るので、川への近さで起こす。）断られたとき、文書・ビューポート・取り消しの積みは変わらない。
	if (!TestTrue(TEXT("T1 に川がある"), Subsystem->GetDoc().Sketch.Rivers.Num() > 0 && Subsystem->GetDoc().Sketch.Rivers[0].Points.Num() > 0))
	{
		return false;
	}
	const FVector2D CenterBeforeMoves = Subsystem->GetDoc().FindTown(TownC)->Center;
	FVector2D NearestRiverPoint = Subsystem->GetDoc().Sketch.Rivers[0].Points[0];
	for (const FVector2D& P : Subsystem->GetDoc().Sketch.Rivers[0].Points)
	{
		if (FVector2D::Distance(P, CenterBeforeMoves) < FVector2D::Distance(NearestRiverPoint, CenterBeforeMoves))
		{
			NearestRiverPoint = P;
		}
	}
	const FVector2D Toward = (NearestRiverPoint - CenterBeforeMoves).GetSafeNormal() * 10.0;	// 町は 10 倍動くので、1 回 100m
	const int32 UndoBeforeMoves = Subsystem->GetUndoCount();
	Panel->SelectRow(TownC);
	bool bRefused = false;
	int32 SucceededMoves = 0;
	FVector2D CenterBeforeLastMove = CenterBeforeMoves;	// 最後に成立した移動の直前の位置
	FVector2D CenterAfterMoves = CenterBeforeMoves;		// 断られる直前（成立した最後）の位置
	FVector BuildingAfterMoves = FVector::ZeroVector;
	for (int32 I = 0; I < 30 && !bRefused; ++I)
	{
		const FVector2D CenterNow = Subsystem->GetDoc().FindTown(TownC)->Center;
		const AEvsGeneratedActor* ActorNow = FindGeneratedActor(World, NewId);
		const FVector BuildingNow = ActorNow ? ActorNow->GetActorLocation() : FVector::ZeroVector;
		const int32 UndoNow = Subsystem->GetUndoCount();
		Panel->ClickMove(Toward.X, Toward.Y);
		const FString Status = Step(TEXT("町 C を川へ向けて動かす"));
		const bool bMoved = !Subsystem->GetDoc().FindTown(TownC)->Center.Equals(CenterNow);
		if (bMoved)
		{
			++SucceededMoves;
			CenterBeforeLastMove = CenterNow;
			TestTrue(TEXT("成立した移動は反映する"), Status.Contains(TEXT("反映しました")));
			TestEqual(TEXT("成立した移動は、取り消しの積みを 1 つ増やす"), Subsystem->GetUndoCount(), UndoNow + 1);
			TestFalse(TEXT("成立した移動のあとは、誤りが無い"), Subsystem->GetLastCheck().HasError());
			continue;
		}
		bRefused = true;
		CenterAfterMoves = CenterNow;
		BuildingAfterMoves = BuildingNow;
		TestTrue(TEXT("断られたとき、「動かせません」と CHK-03 の理由が状態の文に出る"), Status.Contains(TEXT("動かせません")) && Status.Contains(TEXT("CHK-03")));
		TestTrue(TEXT("断られたとき、文書は変わらない（町の位置が同じ）"), Subsystem->GetDoc().FindTown(TownC)->Center.Equals(CenterNow));
		TestEqual(TEXT("断られたとき、取り消しの積みは増えない"), Subsystem->GetUndoCount(), UndoNow);
		const AEvsGeneratedActor* ActorAfter = FindGeneratedActor(World, NewId);
		TestTrue(TEXT("断られたとき、ビューポートの建物の位置は変わらない"), ActorAfter && ActorAfter->GetActorLocation().Equals(BuildingNow, 0.01));
	}
	if (!TestTrue(TEXT("町を川へ近づけ続けると、川に近すぎる位置への移動が断られる"), bRefused) || !TestTrue(TEXT("断られる前に、移動が 1 回以上成立する"), SucceededMoves >= 1))
	{
		return false;
	}
	const FEvsCheckReport& AtRefuse = Subsystem->GetLastCheck();
	TestTrue(TEXT("断られた編集の誤りに CHK-03（町の立地）が出る"), HasIssue(AtRefuse, TEXT("CHK-03"), TownC));
	TestTrue(TEXT("検査の一覧に、断られた編集の誤りが ✖ で出る"), Panel->GetCheckRowTexts().ContainsByPredicate([](const FString& Row) { return Row.StartsWith(TEXT("✖ 誤り")) && Row.Contains(TEXT("CHK-03")); }));
	TestTrue(TEXT("誤りがあっても、未確認は添えて出る"), Panel->GetCheckRowTexts().ContainsByPredicate([](const FString& Row) { return Row.StartsWith(TEXT("▲ 未確認：")); }));
	TestTrue(TEXT("数の行に、誤りの数が出る"), Panel->GetCheckSummaryText().Contains(FString::Printf(TEXT("誤り %d"), AtRefuse.CountErrors())));
	Panel->ClickRedo();
	TestTrue(TEXT("断られた編集は、やり直しの積みにも入らない"), Step(TEXT("断られた後にやり直す")).Contains(TEXT("やり直せません")));

	// 6. 検査の一覧の行を選ぶと、対象の町が上の一覧で選ばれる。
	Panel->SelectRow(Subsystem->GetDoc().Towns[0].Id);
	int32 ErrorRowIndex = INDEX_NONE;
	const TArray<FString> ErrorRows = Panel->GetCheckRowTexts();
	for (int32 I = 0; I < ErrorRows.Num(); ++I)
	{
		if (ErrorRows[I].StartsWith(TEXT("✖ 誤り")) && ErrorRows[I].Contains(TEXT("CHK-03")) && ErrorRows[I].Contains(TownC))
		{
			ErrorRowIndex = I;
			break;
		}
	}
	TestTrue(TEXT("町 C の誤りの行を選べる"), ErrorRowIndex != INDEX_NONE && Panel->ClickCheckRow(ErrorRowIndex));
	TestTrue(TEXT("位置のある誤りの行を選ぶと、視点がその位置へ移る（DEC-150）"), Subsystem->GetLastFocusCm().IsSet());
	TestEqual(TEXT("誤りの行を選ぶと、対象の町が選ばれる"), Panel->GetSelectedId(), TownC);
	TestFalse(TEXT("未確認の行を選んでも、選択は変わらない"), Panel->ClickCheckRow(ErrorRows.Num() - 1));

	// 7. 取り消す・やり直す：断られる前までに成立した移動だけを戻す・進める。
	Panel->ClickUndo();
	const FString UndoStatus = Step(TEXT("最後に成立した移動を取り消す"));
	TestTrue(TEXT("取り消すと、取り消した旨と反映の結果が出る"), UndoStatus.Contains(TEXT("取り消しました")) && UndoStatus.Contains(TEXT("反映しました")));
	TestFalse(TEXT("取り消したあとは、誤りが無い"), Subsystem->GetLastCheck().HasError());
	TestTrue(TEXT("取り消すと、町の位置が最後に成立した移動の前に戻る"), Subsystem->GetDoc().FindTown(TownC)->Center.Equals(CenterBeforeLastMove, 0.01));
	TestEqual(TEXT("検査の一覧から、誤りの行が消える"), Panel->GetCheckRowTexts().FilterByPredicate([](const FString& Row) { return Row.StartsWith(TEXT("✖ 誤り")); }).Num(), 0);
	Panel->ClickRedo();
	TestTrue(TEXT("やり直すと、最後に成立した移動が戻る（断られた編集は戻らない）"), Step(TEXT("やり直す")).Contains(TEXT("やり直しました")) && Subsystem->GetDoc().FindTown(TownC)->Center.Equals(CenterAfterMoves, 0.01));
	const AEvsGeneratedActor* RedoneActor = FindGeneratedActor(World, NewId);
	TestTrue(TEXT("やり直すと、ビューポートの建物の位置も戻る"), RedoneActor && RedoneActor->GetActorLocation().Equals(BuildingAfterMoves, 0.01));
	TestFalse(TEXT("やり直したあとも、誤りは無い"), Subsystem->GetLastCheck().HasError());
	TestFalse(TEXT("これ以上やり直せない"), Subsystem->CanRedo());

	// 8. 町を動かした分をすべて取り消すと、動かす前の文書に戻る。
	int32 UndoneMoves = 0;
	while (Subsystem->GetUndoCount() > UndoBeforeMoves && UndoneMoves < 40)
	{
		Panel->ClickUndo();
		++UndoneMoves;
	}
	Step(TEXT("町の移動をすべて取り消す"));
	TestTrue(TEXT("町の移動をすべて取り消すと、町の位置が最初に戻る"), Subsystem->GetDoc().FindTown(TownC)->Center.Equals(CenterBeforeMoves, 0.01));
	TestTrue(TEXT("取り消しの途中から新しい編集をすると、やり直しの積みは消える"), [&]()
	{
		Panel->SelectRow(TownC);
		Panel->ClickAdd(EEvsBuildingType::Shop);
		return !Subsystem->CanRedo();
	}());
	TestTrue(TEXT("保存しても、取り消しの積みは残る（保存は写しの世界へ行う）"), [&]()
	{
		const int32 Before = Subsystem->GetUndoCount();
		Panel->ClickSave();
		return Before > 0 && Subsystem->GetUndoCount() == Before && Subsystem->CanUndo();
	}());

	// 9. 修正候補と保留案（04「不合格のときの動き」の 3・4、受入 P7「修正候補のボタンが動く。保留案の表示が動く」）。
	//    町 C を断られる直前の位置へ戻し、もう一歩川へ寄せて断らせる。出た候補のボタンを押すと、合格して反映される。
	{
		FString MoveError;
		TestTrue(FString::Printf(TEXT("町 C を断られる直前の位置へ動かせる（%s）"), *MoveError), Subsystem->MoveTown(TownC, CenterAfterMoves, MoveError));
		TestFalse(TEXT("成立した編集のあとは、保留案が無い"), Subsystem->HasPending());
		Panel->SelectRow(TownC);
		Panel->ClickMove(Toward.X, Toward.Y);
		Step(TEXT("町 C をもう一歩川へ寄せて断らせる"));
		TestTrue(TEXT("断られると、保留案ができる"), Subsystem->HasPending());
		TestTrue(TEXT("断られても、文書の町の位置は変わらない"), Subsystem->GetDoc().FindTown(TownC)->Center.Equals(CenterAfterMoves, 0.01));
		const TArray<FString> FixTexts = Panel->GetFixButtonTexts();
		int32 MoveFix = INDEX_NONE;
		for (int32 I = 0; I < Subsystem->GetFixes().Num(); ++I)
		{
			if (Subsystem->GetFixes()[I].Kind == TEXT("MoveTown") && Subsystem->GetFixes()[I].TargetId == TownC)
			{
				MoveFix = I;
				break;
			}
		}
		AddInfo(FString::Printf(TEXT("修正候補のボタン：%s"), *FString::Join(FixTexts, TEXT(" / "))));
		if (TestTrue(TEXT("町 C を動かす修正候補（CHK-03）が、ボタンとして出る"), MoveFix != INDEX_NONE && FixTexts.IsValidIndex(MoveFix) && FixTexts[MoveFix].Contains(TEXT("CHK-03"))))
		{
			Panel->ClickTogglePending();
			TestTrue(TEXT("「保留案を表示」で、試した位置の町の輪郭が 1 つ以上重なる"), Panel->IsShowingPending() && Panel->GetPendingOutlineCount() >= 1);
			const TArray<FEvsPendingOutline> Outlines = Subsystem->GetPendingOutlines();
			TestTrue(TEXT("保留案の輪郭に、試した位置の町 C がある"), Outlines.ContainsByPredicate([&](const FEvsPendingOutline& O) { return O.bTown && O.Id == TownC && FVector2D(O.CenterM.X, O.CenterM.Y).Equals(CenterAfterMoves + Toward * 10.0, 0.5); }));
			const FVector2D FixPos = Subsystem->GetFixes()[MoveFix].Position;
			const int32 UndoBeforeFix = Subsystem->GetUndoCount();
			Panel->ClickFix(MoveFix);
			const FString FixStatus = Step(TEXT("修正候補のボタンを押す"));
			TestTrue(TEXT("候補を押すと、「修正候補」を当てて反映した旨が出る"), FixStatus.Contains(TEXT("修正候補")) && FixStatus.Contains(TEXT("反映しました")));
			TestTrue(TEXT("候補を押すと、町 C が候補の位置へ動く"), Subsystem->GetDoc().FindTown(TownC)->Center.Equals(FixPos, 0.01));
			TestFalse(TEXT("候補を当てた後は、誤りが無い"), Subsystem->GetLastCheck().HasError());
			TestFalse(TEXT("候補が成立すると、保留案と候補は捨てる"), Subsystem->HasPending() || Panel->GetFixButtonTexts().Num() > 0);
			TestEqual(TEXT("保留案が無くなると、重ねた輪郭も消える"), Panel->GetPendingOutlineCount(), 0);
			TestEqual(TEXT("候補を当てた編集は、取り消しの積みに 1 つ入る"), Subsystem->GetUndoCount(), UndoBeforeFix + 1);
			Panel->ClickTogglePending();
		}
	}

	// 後片付け：写しの世界を消し、生成物を消して閉じる。正本の T1 は触っていない。
	Subsystem->ClearGenerated();
	Subsystem->CloseWorld();
	IFileManager::Get().DeleteDirectory(*UEvsWorldEditorSubsystem::GetWorldDirectory(WorldId), false, true);
	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	return true;
}

#endif
