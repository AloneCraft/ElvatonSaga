#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Editor.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldEdit.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsEditorTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
}

// 編集操作（ワールドなし）。試験世界 T1 を読み、建物を足す・動かす・消す、町を動かす、保存して読み直す。
// 正本の WorldData/T1 は書き換えない（別のフォルダーへ保存する）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorEditBasicTest, "Evs.Editor.Edit.Basic", EvsEditorTestFlags)
bool FEvsEditorEditBasicTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	const bool bLoaded = EvsWorldDocIO::Load(UEvsWorldEditorSubsystem::GetWorldDirectory(TEXT("T1")), Doc, Errors);
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}
	if (!TestTrue(TEXT("試験世界 T1 を読める"), bLoaded))
	{
		return false;
	}
	TestEqual(TEXT("町が3つある"), Doc.Towns.Num(), 3);
	TestEqual(TEXT("街道の接続が3本ある"), Doc.Roads.Connections.Num(), 3);
	const FString TownId = Doc.Towns[0].Id;
	const int32 SerialBefore = Doc.World.NextSerial;

	// 足す：空いている場所を探して 5 棟。
	TArray<FString> NewIds;
	for (int32 Index = 0; Index < 5; ++Index)
	{
		FVector2D Spot;
		FString NewId;
		FString Error;
		if (TestTrue(TEXT("空いている場所が見つかる"), EvsWorldEdit::FindFreeSpot(Doc, TownId, EEvsBuildingType::House, Spot)))
		{
			TestTrue(TEXT("建物を足せる"), EvsWorldEdit::AddBuilding(Doc, TownId, EEvsBuildingType::House, Spot, 0.0, NewId, Error));
			NewIds.Add(NewId);
		}
	}
	// 編集の前に補完するので、文書には自動の建物と街路も書かれる（DEC-128）。数えるのは手置きの建物だけ。
	int32 ManualCount = 0;
	for (const FEvsBuildingDef& B : Doc.FindTown(TownId)->Buildings)
	{
		ManualCount += B.Placement == EEvsPlacement::Manual ? 1 : 0;
	}
	TestEqual(TEXT("5 棟が足されている"), ManualCount, 5);
	TestTrue(TEXT("発番した数だけ番号が進む（補完の発番を含む）"), Doc.World.NextSerial >= SerialBefore + 5);
	TArray<FString> CheckErrors;
	TestTrue(TEXT("足した建物どうしが重ならず、町の範囲に入っている"), EvsWorldEdit::CheckTownBuildings(*Doc.FindTown(TownId), CheckErrors));

	// 重なる位置・範囲外へは足せない。足せなかったときは何も変わらない。
	{
		const FEvsWorldDoc Before = Doc;
		FString NewId;
		FString Error;
		const FVector2D Occupied = Doc.FindTown(TownId)->Buildings[0].LocalPos;
		TestFalse(TEXT("ほかの建物と重なる位置へは足せない"), EvsWorldEdit::AddBuilding(Doc, TownId, EEvsBuildingType::House, Occupied, 0.0, NewId, Error));
		TestFalse(TEXT("町の範囲の外へは足せない"), EvsWorldEdit::AddBuilding(Doc, TownId, EEvsBuildingType::House, FVector2D(1000.0, 0.0), 0.0, NewId, Error));
		TestFalse(TEXT("存在しない町へは足せない"), EvsWorldEdit::AddBuilding(Doc, TEXT("TWN-999999"), EEvsBuildingType::House, FVector2D::ZeroVector, 0.0, NewId, Error));
		TestEqual(TEXT("足せなかったときは番号を使わない"), Doc.World.NextSerial, Before.World.NextSerial);
		TestEqual(TEXT("足せなかったときは建物が増えない"), Doc.FindTown(TownId)->Buildings.Num(), Before.Towns[0].Buildings.Num());
	}

	// 動かす。
	{
		FString Error;
		const FString MovedId = NewIds.Last();
		// 行き先は、街路と自動の建物を避けた空き地を探して決める（G4 の配置で町の中の空きは変わるため）。
		FVector2D Free;
		const FEvsBuildingDef* ToMove = Doc.FindBuilding(MovedId);
		TestTrue(TEXT("動かす先の空き地が見つかる"), ToMove && EvsWorldGen::FindFreeSpot(Doc, TownId, ToMove->Type, Free));
		TestTrue(TEXT("空いている場所へ動かせる"), EvsWorldEdit::MoveBuilding(Doc, MovedId, Free, 90.0, Error));
		const FEvsBuildingDef* Moved = Doc.FindBuilding(MovedId);
		TestTrue(TEXT("動かした位置になっている"), Moved && Moved->LocalPos.Equals(Free, 1e-9) && Moved->LocalYawDeg == 90.0);
		TestTrue(TEXT("動かした建物は「利用者が置いた」になる"), Moved && Moved->Placement == EEvsPlacement::Manual);
		TestFalse(TEXT("範囲の外へは動かせない"), EvsWorldEdit::MoveBuilding(Doc, MovedId, FVector2D(500.0, 0.0), 0.0, Error));
		Moved = Doc.FindBuilding(MovedId);
		TestTrue(TEXT("動かせなかったときは位置が変わらない"), Moved && Moved->LocalPos.Equals(Free, 1e-9));
		TestFalse(TEXT("ほかの建物に重なる位置へは動かせない"), EvsWorldEdit::MoveBuilding(Doc, MovedId, Doc.FindTown(TownId)->Buildings[0].LocalPos, 0.0, Error));
		const FVector2D Rough(12.34567, -7.65432);
		if (EvsWorldEdit::MoveBuilding(Doc, MovedId, FVector2D(-70.0, 70.0) + Rough * 0.001, 12.345678, Error))
		{
			Moved = Doc.FindBuilding(MovedId);
			TestTrue(TEXT("位置は mm に丸められる"), Moved && FMath::IsNearlyEqual(Moved->LocalPos.X * 1000.0, FMath::RoundToDouble(Moved->LocalPos.X * 1000.0), 1e-6));
			TestTrue(TEXT("角度は 0.01 度に丸められる"), Moved && FMath::IsNearlyEqual(Moved->LocalYawDeg, 12.35, 1e-9));
		}
	}

	// 町を動かす：建物の町座標は変わらない。
	{
		FString Error;
		const FVector2D LocalBefore = Doc.FindTown(TownId)->Buildings[0].LocalPos;
		const FVector2D CenterBefore = Doc.FindTown(TownId)->Center;
		TestTrue(TEXT("町を動かせる"), EvsWorldEdit::MoveTown(Doc, TownId, CenterBefore + FVector2D(50.0, -30.0), Error));
		TestTrue(TEXT("町を動かしても、建物の町座標は変わらない"), Doc.FindTown(TownId)->Buildings[0].LocalPos == LocalBefore);
		TestFalse(TEXT("ほかの町に近すぎる位置へは動かせない"), EvsWorldEdit::MoveTown(Doc, TownId, Doc.Towns[1].Center + FVector2D(50.0, 0.0), Error));
		TestFalse(TEXT("世界の範囲の外へは動かせない"), EvsWorldEdit::MoveTown(Doc, TownId, FVector2D(1990.0, 0.0), Error));
		TestTrue(TEXT("動かせなかったときは町の位置が変わらない"), Doc.FindTown(TownId)->Center.Equals(CenterBefore + FVector2D(50.0, -30.0), 1e-9));
	}

	// 消す：番号は戻らない。
	{
		FString Error;
		const int32 SerialNow = Doc.World.NextSerial;
		TestTrue(TEXT("建物を消せる"), EvsWorldEdit::RemoveBuilding(Doc, NewIds[1], Error));
		TestFalse(TEXT("消した建物はもう消せない"), EvsWorldEdit::RemoveBuilding(Doc, NewIds[1], Error));
		TestEqual(TEXT("消しても番号は戻らない"), Doc.World.NextSerial, SerialNow);
		FVector2D Spot;
		FString NewId;
		EvsWorldEdit::FindFreeSpot(Doc, TownId, EEvsBuildingType::Shop, Spot);
		EvsWorldEdit::AddBuilding(Doc, TownId, EEvsBuildingType::Shop, Spot, 0.0, NewId, Error);
		TestTrue(TEXT("消した ID が再利用されない"), !NewId.IsEmpty() && !NewIds.Contains(NewId));
	}

	// 別のフォルダーへ保存して読み直すと、同じ内容になる。
	{
		const FString TempDir = FPaths::ProjectSavedDir() / TEXT("EvsTests") / TEXT("EditBasic");
		IFileManager::Get().DeleteDirectory(*TempDir, false, true);
		TArray<FString> SaveErrors;
		TestTrue(TEXT("編集した文書を保存できる"), EvsWorldDocIO::Save(TempDir, Doc, SaveErrors));
		FEvsWorldDoc Reloaded;
		TestTrue(TEXT("読み直せる"), EvsWorldDocIO::Load(TempDir, Reloaded, SaveErrors));
		for (const FString& Error : SaveErrors)
		{
			AddError(Error);
		}
		TestEqual(TEXT("町の数"), Reloaded.Towns.Num(), Doc.Towns.Num());
		TestEqual(TEXT("次の番号"), Reloaded.World.NextSerial, Doc.World.NextSerial);
		const FEvsTownDef* TownA = Reloaded.FindTown(TownId);
		if (TestNotNull(TEXT("町が読み直せている"), TownA))
		{
			TestEqual(TEXT("建物の数"), TownA->Buildings.Num(), Doc.FindTown(TownId)->Buildings.Num());
			bool bSame = TownA->Buildings.Num() == Doc.FindTown(TownId)->Buildings.Num();
			for (int32 Index = 0; bSame && Index < TownA->Buildings.Num(); ++Index)
			{
				const FEvsBuildingDef& A = TownA->Buildings[Index];
				const FEvsBuildingDef& B = Doc.FindTown(TownId)->Buildings[Index];
				bSame = A.Id == B.Id && A.Type == B.Type && A.LocalPos == B.LocalPos && A.LocalYawDeg == B.LocalYawDeg && A.Placement == B.Placement;
			}
			TestTrue(TEXT("建物の ID・種類・位置・向きが、保存の前後で完全に一致する"), bSame);
		}
	}
	return true;
}

// エディターのサブシステム：開く → 足す → 反映 → 動かす・消す → 閉じる。正本は保存しない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEditorSubsystemTest, "Evs.Editor.Subsystem.OpenEdit", EvsEditorTestFlags)
bool FEvsEditorSubsystemTest::RunTest(const FString& Parameters)
{
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("レベルエディターのサブシステムがある"), Subsystem))
	{
		return false;
	}
	FString NewId;
	FString Error;
	TestFalse(TEXT("開く前は編集できない"), Subsystem->AddBuildingAtFreeSpot(TEXT("TWN-000005"), EEvsBuildingType::House, NewId, Error));

	TArray<FString> Errors;
	TestFalse(TEXT("存在しない世界は開けない"), Subsystem->OpenWorld(TEXT("NO_SUCH_WORLD"), Errors));
	Errors.Reset();
	const bool bOpened = Subsystem->OpenWorld(TEXT("T1"), Errors);
	for (const FString& OpenError : Errors)
	{
		AddError(OpenError);
	}
	if (!TestTrue(TEXT("試験世界 T1 を開ける"), bOpened))
	{
		return false;
	}
	TestFalse(TEXT("開いた直後は未保存の変更がない"), Subsystem->IsDirty());
	// 検査の流れには参照の検査（切れ・種類違い・別の町）が入る。正しい T1 では文書と参照の誤り（CHK-01）が出ない。
	{
		const FEvsCheckReport& Report = Subsystem->RunCheck();
		TestTrue(TEXT("検査を実行した"), Report.bRan);
		int32 RefErrors = 0;
		for (const FEvsCheckIssue& Issue : Report.Issues)
		{
			if (Issue.CheckId == TEXT("CHK-01") && Issue.Severity == EEvsCheckSeverity::Error)
			{
				++RefErrors;
				AddInfo(Issue.Message);
			}
		}
		TestEqual(TEXT("T1 に文書と参照の誤りが無い"), RefErrors, 0);
	}
	const FString TownId = Subsystem->GetDoc().Towns[0].Id;
	{ const bool bAdded = Subsystem->AddBuildingAtFreeSpot(TownId, EEvsBuildingType::Inn, NewId, Error); TestTrue(FString::Printf(TEXT("空いている場所へ建物を足せる（理由：%s）"), *Error), bAdded); }
	TestTrue(TEXT("足すと未保存の変更になる"), Subsystem->IsDirty());
	// 取り消して開いたときの状態に戻ると、未保存の印が消える。やり直すと、また付く（DEC-155）。
	{
		FString UndoError;
		const int32 RevBefore = Subsystem->GetRevision();
		TestTrue(TEXT("足したのを取り消せる"), Subsystem->Undo(UndoError));
		TestEqual(TEXT("取り消すと文書の revision が 1 進む（DEC-166）"), Subsystem->GetRevision(), RevBefore + 1);
		TestFalse(TEXT("取り消して開いたときの状態に戻ると、未保存でなくなる"), Subsystem->IsDirty());
		TestTrue(TEXT("やり直せる"), Subsystem->Redo(UndoError));
		TestTrue(TEXT("やり直すと、また未保存になる"), Subsystem->IsDirty());
	}
	// 地形は書かず（GPU が要るため。地形まで含めた反映は EvsGpu.Editor.WorldGen.ApplyT1）、建物・街路・街道だけを置き直す。
	const FEvsApplyResult Applied = Subsystem->ApplyToLevel(false);
	TestTrue(TEXT("反映できる"), Applied.bOk);
	TestEqual(TEXT("足した宿の分を含めて、計画の数だけ建物が置かれる"), Applied.Buildings, EvsWorldGen::BuildPlan(Subsystem->GetDoc()).Buildings.Num());
	// 行き先は、街路・自動で並べた建物と重ならない空き地にする（重なる所へは断る）。
	FVector2D Free;
	TestTrue(TEXT("動かす先の空き地が見つかる"), EvsWorldGen::FindFreeSpot(Subsystem->GetDoc(), TownId, EEvsBuildingType::Inn, Free));
	TestTrue(FString::Printf(TEXT("動かせる（理由：%s）"), *Error), Subsystem->MoveBuilding(NewId, Free, 45.0, Error) || (AddInfo(Error), false));
	const FEvsBuildingDef* Moved = Subsystem->GetDoc().FindBuilding(NewId);
	const FVector2D MovedPos = Moved ? Moved->LocalPos : FVector2D::ZeroVector;
	TestFalse(TEXT("町の中心（広場）の上へは動かせない"), Subsystem->MoveBuilding(NewId, FVector2D::ZeroVector, 0.0, Error));
	const FEvsBuildingDef* AfterRefuse = Subsystem->GetDoc().FindBuilding(NewId);
	TestTrue(TEXT("断られたときは位置が変わらない"), AfterRefuse && AfterRefuse->LocalPos.Equals(MovedPos));
	TestTrue(TEXT("消せる"), Subsystem->RemoveBuilding(NewId, Error));
	TestTrue(TEXT("消した後も反映できる"), Subsystem->ApplyToLevel(false).bOk);
	TestTrue(TEXT("生成物を消せる"), Subsystem->ClearGenerated() > 0);
	// 正本を書き換えないよう、保存せずに閉じる。
	Subsystem->CloseWorld();
	TestFalse(TEXT("閉じた後は開いていない"), Subsystem->IsOpen());
	return true;
}

#endif
