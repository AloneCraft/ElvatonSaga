// 取っ手（実装仕様 M1_レベルエディター/05「取っ手」、受入 P7「取っ手を動かして離すと、合格なら反映され、不合格なら取っ手が元の位置へ戻って理由が出る」）の試験。
// 人の操作の代わりに、取っ手の位置を変えて GEditor の「動かし終わった」の通知を出す（利用者のマウスは使わない）。
// T1 の写し（THANDLE）で行い、最後に消す。正本の WorldData/T1 は書き換えない。Landscape へ書くので、名前を「EvsGpu.」で始める。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/ScopeExit.h"
#include "RHIGlobals.h"
#include "Engine/Selection.h"
#include "EvsHandleActor.h"
#include "EvsWorldActors.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsHandleTest
{
	const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	int32 ExpectedHandleCount(const FEvsWorldDoc& Doc)
	{
		int32 Count = Doc.Towns.Num() + Doc.Sketch.Mountains.Num() + Doc.Sketch.Forests.Num();
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			Count += Town.Buildings.FilterByPredicate([](const FEvsBuildingDef& B) { return B.Placement != EEvsPlacement::Auto; }).Num();
		}
		for (const FEvsRiverDef& River : Doc.Sketch.Rivers)
		{
			Count += River.Points.Num();
		}
		for (const FEvsConnectionDef& C : Doc.Roads.Connections)
		{
			Count += C.Waypoints.Num() + (C.HasBridgeAt ? 1 : 0);
		}
		for (const FEvsProtectArea& Area : Doc.Protect.Areas)
		{
			Count += Area.Polygon.Num();
		}
		return Count;
	}

	// 計画のうち、その町の最初の建物の生成物の位置［cm］。
	TOptional<FVector> FirstTownBuildingActor(UWorld* World, const FEvsWorldDoc& Doc, const FString& TownId, FString& OutId)
	{
		for (const FEvsGenBuilding& B : EvsWorldGen::BuildPlan(Doc).Buildings)
		{
			if (B.TownId != TownId)
			{
				continue;
			}
			for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
			{
				if (It->SemanticId == B.Id)
				{
					OutId = B.Id;
					return It->GetActorLocation();
				}
			}
		}
		return TOptional<FVector>();
	}

	// 取っ手を動かして離したことにし、処理する。
	bool MoveAndRelease(UEvsWorldEditorSubsystem* Subsystem, AEvsHandleActor* Handle, const FVector& NewLocation, const FRotator* NewRotation = nullptr)
	{
		Handle->SetActorLocation(NewLocation);
		if (NewRotation)
		{
			Handle->SetActorRotation(*NewRotation);
		}
		GEditor->BroadcastEndObjectMovement(*Handle);
		return Subsystem->ProcessMovedHandles();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsHandleTest, "EvsGpu.Editor.Handles", EvsHandleTest::TestFlags)
bool FEvsHandleTest::RunTest(const FString& Parameters)
{
	using namespace EvsHandleTest;
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
		return false;
	}
	const FString WorldId = TEXT("THANDLE");
	const FString WorldDir = UEvsWorldEditorSubsystem::GetWorldDirectory(WorldId);
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!TestNotNull(TEXT("サブシステムとマップ"), Subsystem) || !World)
	{
		return false;
	}
	Subsystem->CloseWorld();
	IFileManager::Get().DeleteDirectory(*WorldDir, false, true);
	ON_SCOPE_EXIT
	{
		Subsystem->ClearGenerated();
		Subsystem->CloseWorld();
		IFileManager::Get().DeleteDirectory(*WorldDir, false, true);
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
	};
	// T1 を写して開く（写しの world.json の worldId を書き換える）。
	{
		FEvsWorldDoc Copy;
		TArray<FString> Errors;
		if (!TestTrue(TEXT("T1 を読める"), EvsWorldDocIO::Load(UEvsWorldEditorSubsystem::GetWorldDirectory(TEXT("T1")), Copy, Errors)))
		{
			return false;
		}
		Copy.World.WorldId = WorldId;
		if (!TestTrue(TEXT("写しを書ける"), EvsWorldDocIO::Save(WorldDir, Copy, Errors)) || !TestTrue(TEXT("写しを開ける"), Subsystem->OpenWorld(WorldId, Errors)))
		{
			return false;
		}
	}
	FString LastMessage;
	bool bLastOk = false;
	int32 EditEvents = 0;
	const FDelegateHandle EditHandle = Subsystem->OnHandleEdit.AddLambda([&](bool bOk, const FString& Message) { bLastOk = bOk; LastMessage = Message; ++EditEvents; });
	FString SelectedFromViewport;
	const FDelegateHandle SelectHandle = Subsystem->OnHandleSelected.AddLambda([&](const FString& Id) { SelectedFromViewport = Id; });
	ON_SCOPE_EXIT
	{
		Subsystem->OnHandleEdit.Remove(EditHandle);
		Subsystem->OnHandleSelected.Remove(SelectHandle);
	};

	// 1. 反映すると、文書の要素ごとに取っ手ができる。保存されない一時の部品で、「EVS/取っ手」フォルダーにまとまる。
	if (!TestTrue(TEXT("全再生成できる"), Subsystem->RegenerateAll().bOk))
	{
		return false;
	}
	const TArray<AEvsHandleActor*> Handles = Subsystem->GetHandles();
	TestEqual(TEXT("取っ手の数が、文書の要素（町・手置きの建物・川の点・山地・森・中継点・保護範囲の頂点）の数と同じ"), Handles.Num(), ExpectedHandleCount(Subsystem->GetDoc()));
	TestTrue(TEXT("取っ手はレベルに保存されない（一時の部品）"), Handles.Num() > 0 && Handles.FilterByPredicate([](const AEvsHandleActor* H) { return !H->HasAnyFlags(RF_Transient); }).Num() == 0);
	TestTrue(TEXT("取っ手は「EVS/取っ手」フォルダーにまとまる"), Handles.FilterByPredicate([](const AEvsHandleActor* H) { return H->GetFolderPath() != FName(TEXT("EVS/取っ手")); }).Num() == 0);

	// 2. 町の取っ手を 50m 動かして離すと、町と生成物が動き、取っ手の位置も合う。
	const FEvsTownDef TownA = Subsystem->GetDoc().Towns[0];
	AEvsHandleActor* TownHandle = Subsystem->FindHandle(TownA.Id);
	FString BuildingId;
	const TOptional<FVector> BuildingBefore = FirstTownBuildingActor(World, Subsystem->GetDoc(), TownA.Id, BuildingId);
	if (!TestNotNull(TEXT("町 A の取っ手がある"), TownHandle) || !TestTrue(TEXT("町 A の建物の生成物がある"), BuildingBefore.IsSet()))
	{
		return false;
	}
	TestTrue(TEXT("町の取っ手は、町の中心にある"), FVector2D(TownHandle->GetActorLocation().X, TownHandle->GetActorLocation().Y).Equals(TownA.Center * 100.0, 1.0));
	const int32 UndoBefore = Subsystem->GetUndoCount();
	const FVector2D Target = TownA.Center + FVector2D(50.0, 0.0);
	TestTrue(TEXT("動かした取っ手が処理される"), MoveAndRelease(Subsystem, TownHandle, FVector(Target.X * 100.0, Target.Y * 100.0, TownHandle->GetActorLocation().Z)));
	TestTrue(FString::Printf(TEXT("町の取っ手を動かすと反映した旨が出る：%s"), *LastMessage), bLastOk && LastMessage.Contains(TEXT("反映しました")));
	TestTrue(TEXT("文書の町が 50m 動く"), Subsystem->GetDoc().FindTown(TownA.Id)->Center.Equals(Target, 0.01));
	TestEqual(TEXT("取っ手の編集は、取り消しの積みに 1 つ入る"), Subsystem->GetUndoCount(), UndoBefore + 1);
	FString BuildingIdAfter;
	const TOptional<FVector> BuildingAfter = FirstTownBuildingActor(World, Subsystem->GetDoc(), TownA.Id, BuildingIdAfter);
	TestTrue(TEXT("町の建物の生成物が、町と一緒に約 50m 動く"), BuildingAfter.IsSet() && FMath::IsNearlyEqual(BuildingAfter->X - BuildingBefore->X, 5000.0, 50.0));
	TownHandle = Subsystem->FindHandle(TownA.Id);
	TestTrue(TEXT("取っ手の位置も、動いた町の中心に合う"), TownHandle && FVector2D(TownHandle->GetActorLocation().X, TownHandle->GetActorLocation().Y).Equals(Target * 100.0, 1.0));

	// 3. 高さだけを変えたときは、編集にしない（高さは地面に合わせ直す）。
	{
		const FVector Before = TownHandle->GetActorLocation();
		const int32 Events = EditEvents;
		TestFalse(TEXT("高さだけ変えた取っ手は、編集にならない"), MoveAndRelease(Subsystem, TownHandle, Before + FVector(0.0, 0.0, 5000.0)));
		TestEqual(TEXT("高さだけ変えたときは、知らせを出さない"), EditEvents, Events);
		TestTrue(TEXT("高さは地面に合わせ直す"), Subsystem->FindHandle(TownA.Id)->GetActorLocation().Equals(Before, 1.0));
	}

	// 4. 川の真上へ動かすと断られ、文書は変わらず、取っ手は元の位置へ戻る。
	if (Subsystem->GetDoc().Sketch.Rivers.Num() > 0)
	{
		const FVector2D OnRiver = Subsystem->GetDoc().Sketch.Rivers[0].Points[Subsystem->GetDoc().Sketch.Rivers[0].Points.Num() / 2];
		const int32 UndoNow = Subsystem->GetUndoCount();
		MoveAndRelease(Subsystem, Subsystem->FindHandle(TownA.Id), FVector(OnRiver.X * 100.0, OnRiver.Y * 100.0, 0.0));
		TestTrue(FString::Printf(TEXT("川の上へは動かせない旨が出る：%s"), *LastMessage), !bLastOk && LastMessage.Contains(TEXT("動かせません")));
		TestTrue(TEXT("断られたとき、文書の町は動かない"), Subsystem->GetDoc().FindTown(TownA.Id)->Center.Equals(Target, 0.01));
		TestEqual(TEXT("断られたとき、取り消しの積みは増えない"), Subsystem->GetUndoCount(), UndoNow);
		const AEvsHandleActor* Back = Subsystem->FindHandle(TownA.Id);
		TestTrue(TEXT("断られたとき、取っ手は元の位置へ戻る"), Back && FVector2D(Back->GetActorLocation().X, Back->GetActorLocation().Y).Equals(Target * 100.0, 1.0));
	}

	// 5. 町を回す・山地を動かす（DEC-144）。
	{
		const FRotator Turned(0.0, TownA.YawDeg + 30.0, 0.0);
		MoveAndRelease(Subsystem, Subsystem->FindHandle(TownA.Id), Subsystem->FindHandle(TownA.Id)->GetActorLocation(), &Turned);
		TestTrue(FString::Printf(TEXT("町の取っ手を回すと、町の向きが変わる：%s"), *LastMessage), bLastOk && FMath::IsNearlyEqual(FMath::FindDeltaAngleDegrees(Subsystem->GetDoc().FindTown(TownA.Id)->YawDeg, TownA.YawDeg + 30.0), 0.0, 0.05));
	}
	if (Subsystem->GetDoc().Sketch.Mountains.Num() > 0)
	{
		const FEvsMountainDef Mountain = Subsystem->GetDoc().Sketch.Mountains[0];
		AEvsHandleActor* MountainHandle = Subsystem->FindHandle(Mountain.Id);
		if (TestNotNull(TEXT("山地の取っ手がある"), MountainHandle))
		{
			MoveAndRelease(Subsystem, MountainHandle, MountainHandle->GetActorLocation() + FVector(3000.0, 0.0, 0.0));
			TestTrue(FString::Printf(TEXT("山地の取っ手を動かすと、山地が動く：%s"), *LastMessage), bLastOk && Subsystem->GetDoc().Sketch.Mountains[0].Center.Equals(Mountain.Center + FVector2D(30.0, 0.0), 0.05));
		}
	}

	// 5b. 詳細パネルで町の半径を変える（DEC-145）。値を変えて「変え終わった」の通知を出すと、文書の町の半径が変わる。
	{
		AEvsHandleActor* H = Subsystem->FindHandle(TownA.Id);
		const double Before = Subsystem->GetDoc().FindTown(TownA.Id)->RadiusM;
		H->TownRadiusM = Before + 20.0;
		FProperty* Prop = FindFProperty<FProperty>(AEvsHandleActor::StaticClass(), GET_MEMBER_NAME_CHECKED(AEvsHandleActor, TownRadiusM));
		FPropertyChangedEvent Event(Prop, EPropertyChangeType::ValueSet);
		H->PostEditChangeProperty(Event);
		TestTrue(FString::Printf(TEXT("詳細パネルで町の半径を変えると、文書の半径が変わる：%s"), *LastMessage), bLastOk && FMath::IsNearlyEqual(Subsystem->GetDoc().FindTown(TownA.Id)->RadiusM, Before + 20.0, 0.01));
		AEvsHandleActor* H2 = Subsystem->FindHandle(TownA.Id);
		H2->TownRadiusM = 1000.0;	// 範囲の外（60〜400m）
		FPropertyChangedEvent Bad(Prop, EPropertyChangeType::ValueSet);
		H2->PostEditChangeProperty(Bad);
		TestTrue(FString::Printf(TEXT("範囲の外の半径は断られ、取っ手の値も文書へ戻る：%s"), *LastMessage), !bLastOk && FMath::IsNearlyEqual(Subsystem->FindHandle(TownA.Id)->TownRadiusM, Before + 20.0, 0.01));
		// 建物の数：家を 1 つ増やす
		AEvsHandleActor* H3 = Subsystem->FindHandle(TownA.Id);
		const int32 HousesBefore = Subsystem->GetDoc().FindTown(TownA.Id)->BuildingQuota.FindRef(TEXT("House"));
		H3->TownBuildingQuota.FindOrAdd(TEXT("House")) = HousesBefore + 1;
		FProperty* QuotaProp = FindFProperty<FProperty>(AEvsHandleActor::StaticClass(), GET_MEMBER_NAME_CHECKED(AEvsHandleActor, TownBuildingQuota));
		FPropertyChangedEvent QuotaEvent(QuotaProp, EPropertyChangeType::ValueSet);
		H3->PostEditChangeProperty(QuotaEvent);
		TestTrue(FString::Printf(TEXT("詳細パネルで家の数を増やすと、文書の数が変わる：%s"), *LastMessage), bLastOk && Subsystem->GetDoc().FindTown(TownA.Id)->BuildingQuota.FindRef(TEXT("House")) == HousesBefore + 1);
	}

	// 5c. 詳細パネルで川の幅を変える（DEC-147）。
	if (Subsystem->GetDoc().Sketch.Rivers.Num() > 0)
	{
		const FString RiverId = Subsystem->GetDoc().Sketch.Rivers[0].Id;
		const double WidthBefore = Subsystem->GetDoc().Sketch.Rivers[0].WidthM;
		AEvsHandleActor* H = Subsystem->FindHandle(RiverId, 0);
		if (TestNotNull(TEXT("川の点の取っ手がある"), H))
		{
			const double NewWidth = WidthBefore >= 50.0 ? WidthBefore - 4.0 : WidthBefore + 4.0;
			H->RiverWidthM = NewWidth;
			FPropertyChangedEvent Event(FindFProperty<FProperty>(AEvsHandleActor::StaticClass(), GET_MEMBER_NAME_CHECKED(AEvsHandleActor, RiverWidthM)), EPropertyChangeType::ValueSet);
			H->PostEditChangeProperty(Event);
			TestTrue(FString::Printf(TEXT("詳細パネルで川の幅を変えると、文書の幅が変わる：%s"), *LastMessage), bLastOk && FMath::IsNearlyEqual(Subsystem->GetDoc().Sketch.Rivers[0].WidthM, NewWidth, 0.01));
		}
	}

	// 6. 建物の取っ手：手置きの建物を足し、取っ手で少し動かす（合格する方向が 1 つはある）。
	{
		FString NewId, Error;
		TestTrue(FString::Printf(TEXT("建物を足せる（%s）"), *Error), Subsystem->AddBuildingAtFreeSpot(TownA.Id, EEvsBuildingType::House, NewId, Error));
		Subsystem->ApplyToLevel(true);
		AEvsHandleActor* BuildingHandle = Subsystem->FindHandle(NewId);
		if (TestNotNull(TEXT("足した建物の取っ手がある"), BuildingHandle))
		{
			const FVector2D LocalBefore = Subsystem->GetDoc().FindBuilding(NewId)->LocalPos;
			bool bMoved = false;
			for (int32 Dir = 0; Dir < 8 && !bMoved; ++Dir)
			{
				const double A = UE_DOUBLE_PI * 0.25 * Dir;
				AEvsHandleActor* H = Subsystem->FindHandle(NewId);
				MoveAndRelease(Subsystem, H, H->GetActorLocation() + FVector(FMath::Cos(A) * 200.0, FMath::Sin(A) * 200.0, 0.0));
				bMoved = bLastOk && !Subsystem->GetDoc().FindBuilding(NewId)->LocalPos.Equals(LocalBefore, 0.01);
			}
			TestTrue(FString::Printf(TEXT("建物の取っ手で建物を 2m 動かせる（最後の文：%s）"), *LastMessage), bMoved);
			TestEqual(TEXT("取っ手で動かした建物は手置きのまま"), Subsystem->GetDoc().FindBuilding(NewId)->Placement, EEvsPlacement::Manual);
		}
	}

	// 6b. 複製と Delete キー（DEC-144）：建物の取っ手を複製すると同じ種類の建物が足され、建物の取っ手を消すと建物が消える。
	{
		const FEvsTownDef* T = Subsystem->GetDoc().FindTown(TownA.Id);
		const FEvsBuildingDef* Manual = T ? T->Buildings.FindByPredicate([](const FEvsBuildingDef& B) { return B.Placement == EEvsPlacement::Manual; }) : nullptr;
		AEvsHandleActor* Source = Manual ? Subsystem->FindHandle(Manual->Id) : nullptr;
		if (TestNotNull(TEXT("手置きの建物の取っ手がある"), Source))
		{
			const FString SourceId = Manual->Id;
			const int32 CountBefore = T->Buildings.FilterByPredicate([](const FEvsBuildingDef& B) { return B.Placement != EEvsPlacement::Auto; }).Num();
			bool bDuplicated = false;
			for (int32 Dir = 0; Dir < 8 && !bDuplicated; ++Dir)
			{
				const double A = UE_DOUBLE_PI * 0.25 * Dir;
				FActorSpawnParameters Params;
				Params.ObjectFlags = RF_Transient;
				AEvsHandleActor* Copy = World->SpawnActor<AEvsHandleActor>(Source->GetActorLocation() + FVector(FMath::Cos(A) * 1200.0, FMath::Sin(A) * 1200.0, 0.0), Source->GetActorRotation(), Params);
				if (Copy)
				{
					Copy->Kind = EEvsHandleKind::Building;
					Copy->SemanticId = SourceId;
				}
				Subsystem->ProcessDeletedAndDuplicated();
				const FEvsTownDef* T2 = Subsystem->GetDoc().FindTown(TownA.Id);
				bDuplicated = bLastOk && T2 && T2->Buildings.FilterByPredicate([](const FEvsBuildingDef& B) { return B.Placement != EEvsPlacement::Auto; }).Num() == CountBefore + 1;
			}
			TestTrue(FString::Printf(TEXT("建物の取っ手を複製すると、同じ種類の建物が足される：%s"), *LastMessage), bDuplicated);
			// Delete キーの代わりに、取っ手を消す（無人の実行では確認の窓を出さない）。
			AEvsHandleActor* ToDelete = Subsystem->FindHandle(SourceId);
			if (TestNotNull(TEXT("消す建物の取っ手がある"), ToDelete))
			{
				World->EditorDestroyActor(ToDelete, false);
				Subsystem->ProcessDeletedAndDuplicated();
				TestTrue(FString::Printf(TEXT("建物の取っ手を消すと、建物が文書から消える：%s"), *LastMessage), bLastOk && Subsystem->GetDoc().FindBuilding(SourceId) == nullptr);
			}
		}
	}

	// 7. 2 つの取っ手を同じフレームに動かすと、1 つの編集にまとまる。
	if (Subsystem->GetDoc().Towns.Num() >= 2)
	{
		const FString IdA = Subsystem->GetDoc().Towns[0].Id;
		const FString IdB = Subsystem->GetDoc().Towns[1].Id;
		const FVector2D CenterA = Subsystem->GetDoc().FindTown(IdA)->Center;
		const FVector2D CenterB = Subsystem->GetDoc().FindTown(IdB)->Center;
		const int32 UndoNow = Subsystem->GetUndoCount();
		AEvsHandleActor* HA = Subsystem->FindHandle(IdA);
		AEvsHandleActor* HB = Subsystem->FindHandle(IdB);
		HA->SetActorLocation(HA->GetActorLocation() + FVector(0.0, 2000.0, 0.0));
		HB->SetActorLocation(HB->GetActorLocation() + FVector(0.0, 2000.0, 0.0));
		GEditor->BroadcastEndObjectMovement(*HA);
		GEditor->BroadcastEndObjectMovement(*HB);
		Subsystem->ProcessMovedHandles();
		TestTrue(FString::Printf(TEXT("2 つの町を一緒に動かせる：%s"), *LastMessage), bLastOk);
		TestTrue(TEXT("2 つの町とも 20m 動く"), Subsystem->GetDoc().FindTown(IdA)->Center.Equals(CenterA + FVector2D(0.0, 20.0), 0.01) && Subsystem->GetDoc().FindTown(IdB)->Center.Equals(CenterB + FVector2D(0.0, 20.0), 0.01));
		TestEqual(TEXT("2 つを一緒に動かしても、取り消しの積みは 1 つだけ増える"), Subsystem->GetUndoCount(), UndoNow + 1);
	}

	// 8. 選択の連動：一覧から選ぶと取っ手が選ばれ、ビューポートで取っ手を選ぶと知らせが出る。
	{
		const FString IdB = Subsystem->GetDoc().Towns.Last().Id;
		Subsystem->SelectHandle(IdB);
		USelection* Selection = GEditor->GetSelectedActors();
		TestTrue(TEXT("一覧から選ぶと、その町の取っ手が選ばれる"), Selection && Selection->Num() == 1 && Selection->GetTop<AEvsHandleActor>() == Subsystem->FindHandle(IdB));
		SelectedFromViewport.Reset();
		GEditor->SelectNone(true, true);	// 選択の解除を知らせる（知らせないと、レベルエディターの画面が古い選択の参照を持ち続ける）
		GEditor->SelectActor(Subsystem->FindHandle(TownA.Id), true, true);
		TestEqual(TEXT("ビューポートで取っ手を選ぶと、その要素の ID が知らされる"), SelectedFromViewport, TownA.Id);
		GEditor->SelectNone(true, true);	// 選択の解除を知らせる（知らせないと、レベルエディターの画面が古い選択の参照を持ち続ける）
	}

	// 9. 閉じると取っ手は消える。
	Subsystem->CloseWorld();
	TestEqual(TEXT("閉じると取っ手は消える"), Subsystem->GetHandles().Num(), 0);
	int32 Left = 0;
	for (TActorIterator<AEvsHandleActor> It(World); It; ++It)
	{
		Left += IsValid(*It) ? 1 : 0;
	}
	TestEqual(TEXT("閉じた後、レベルに取っ手が残らない"), Left, 0);
	return true;
}

#endif
