// 取り消し・やり直しと再生成をまたいで、文書と生成物が元に戻ることの試験。ワールドに触れない。
//
// 専用タブ（UEvsWorldEditorSubsystem）の取り消しは「編集の前の文書の写しを積み、取り消すとその写しへ戻す。
// 発番の番号（nextSerial）だけは戻さない」という方式（決定記録 DEC-123・DEC-050）。生成は決定的なので、
// 文書が戻れば生成物（計画）も戻るはずである。ここでは、その積み方を画面なしで写し、
// 次の 4 つを確かめる：
//   1. 取り消した文書が、編集の前の文書と（nextSerial を除いて）全項目で同じ。
//   2. 取り消した文書から作り直した計画（生成物）が、編集の前の計画とハッシュも部品ごとも同じ。
//   3. やり直しは、編集の後の文書と計画へ戻る。
//   4. 取り消しても発番の番号は戻らず、取り消した編集の ID が別の物へ再利用されない。
// 専用タブそのものの取り消し（Landscape への反映を含む）は EvsGpu.Editor.Panel.UndoAndCheck が確かめる。
#include "Misc/AutomationTest.h"
#include "UObject/Class.h"
#include "EvsWorldDoc.h"
#include "EvsWorldCheck.h"
#include "EvsWorldComplete.h"
#include "EvsWorldEdit.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsWunTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 発番の番号を除いて、文書の全項目が同じか（専用タブの「保存したときの文書との比べ」と同じ決まり。DEC-155）。
	bool WunSameDoc(const FEvsWorldDoc& A, const FEvsWorldDoc& B)
	{
		FEvsWorldDoc X = A;
		FEvsWorldDoc Y = B;
		X.World.NextSerial = 0;
		Y.World.NextSerial = 0;
		return FEvsWorldDoc::StaticStruct()->CompareScriptStruct(&X, &Y, PPF_None);
	}

	bool WunSameParts(const TMap<FString, FString>& A, const TMap<FString, FString>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (const TPair<FString, FString>& Pair : A)
		{
			const FString* Other = B.Find(Pair.Key);
			if (!Other || *Other != Pair.Value)
			{
				return false;
			}
		}
		return true;
	}

	// ある時点の文書と、それから作った生成物の指紋。
	struct FWunState
	{
		FEvsWorldDoc Doc;
		FString PlanHash;
		TMap<FString, FString> Parts;
	};

	FWunState WunCapture(const FEvsWorldDoc& Doc)
	{
		FWunState State;
		State.Doc = Doc;
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		State.PlanHash = EvsWorldGen::PlanHash(Plan);
		State.Parts = EvsWorldGen::PlanHashParts(Plan);
		return State;
	}

	// 専用タブの積み方（EvsWorldEditorSubsystem の CommitEdit・Undo・Redo）の写し。
	struct FWunModel
	{
		FEvsWorldDoc Doc;
		TArray<FEvsWorldDoc> UndoStack;
		TArray<FEvsWorldDoc> RedoStack;

		// 編集を当てる。成り立たなければ文書を変えず、積まない。成り立てば補完して、前の文書を積む。
		template <typename OpType>
		bool Edit(OpType&& Op, FString& OutError)
		{
			FEvsWorldDoc Before = Doc;
			if (!Op(Doc, OutError))
			{
				return false;
			}
			EvsWorldComplete::Complete(Doc);
			UndoStack.Add(MoveTemp(Before));
			RedoStack.Reset();
			return true;
		}

		bool Undo()
		{
			if (UndoStack.Num() == 0)
			{
				return false;
			}
			const int32 Serial = Doc.World.NextSerial;
			FEvsWorldDoc Previous = UndoStack.Pop();
			RedoStack.Add(MoveTemp(Doc));
			Doc = MoveTemp(Previous);
			Doc.World.NextSerial = FMath::Max(Doc.World.NextSerial, Serial);
			return true;
		}

		bool Redo()
		{
			if (RedoStack.Num() == 0)
			{
				return false;
			}
			const int32 Serial = Doc.World.NextSerial;
			FEvsWorldDoc Next = RedoStack.Pop();
			UndoStack.Add(MoveTemp(Doc));
			Doc = MoveTemp(Next);
			Doc.World.NextSerial = FMath::Max(Doc.World.NextSerial, Serial);
			return true;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldUndoRegenTest, "Evs.Core.WorldEdit.UndoRedoRegen", EvsWunTestFlags)
bool FEvsWorldUndoRegenTest::RunTest(const FString& Parameters)
{
	FWunModel Model;
	Model.Doc.World.WorldId = TEXT("WUNTEST");
	Model.Doc.World.Name = TEXT("取り消しと再生成の試験");
	Model.Doc.World.Seed = 90210;
	Model.Doc.World.SizeM = 4032;
	Model.Doc.World.NextSerial = 1;

	FString Error;
	FString TownA, TownB, TownC, ConAB, ConBC;
	bool bSetup = EvsWorldEdit::AddTown(Model.Doc, FVector2D(-800.0, 0.0), 100.0, TownA, Error);
	bSetup &= EvsWorldEdit::AddTown(Model.Doc, FVector2D(800.0, 0.0), 100.0, TownB, Error);
	bSetup &= EvsWorldEdit::AddTown(Model.Doc, FVector2D(0.0, 1200.0), 100.0, TownC, Error);
	bSetup &= EvsWorldEdit::AddConnection(Model.Doc, TownA, TownB, ConAB, Error);
	bSetup &= EvsWorldEdit::AddConnection(Model.Doc, TownB, TownC, ConBC, Error);
	if (!TestTrue(FString::Printf(TEXT("初めの世界を作れる %s"), *Error), bSetup))
	{
		return false;
	}
	EvsWorldComplete::Complete(Model.Doc);

	// 編集の列。建物を足す／町を動かす／形式を変えて街路と自動の建物を作り直す／接続を消す／世界の種を変える（全再生成）。
	FString AddedBuilding;
	TArray<TFunction<bool(FEvsWorldDoc&, FString&)>> Ops;
	Ops.Add([&](FEvsWorldDoc& Doc, FString& Err)
	{
		FVector2D Spot;
		return EvsWorldEdit::FindFreeSpot(Doc, TownA, EEvsBuildingType::Shop, Spot)
			&& EvsWorldEdit::AddBuilding(Doc, TownA, EEvsBuildingType::Shop, Spot, 0.0, AddedBuilding, Err);
	});
	Ops.Add([&](FEvsWorldDoc& Doc, FString& Err) { return EvsWorldEdit::MoveTown(Doc, TownB, FVector2D(900.0, 200.0), Err); });
	Ops.Add([&](FEvsWorldDoc& Doc, FString& Err)
	{
		EvsWorldEdit::FTownSettings Settings;
		Settings.Layout = EEvsTownLayout::Grid;
		return EvsWorldEdit::SetTown(Doc, TownC, Settings, Err);
	});
	Ops.Add([&](FEvsWorldDoc& Doc, FString& Err) { return EvsWorldEdit::RemoveConnection(Doc, ConBC, Err); });
	Ops.Add([&](FEvsWorldDoc& Doc, FString& Err) { return EvsWorldEdit::SetWorldSeed(Doc, 4242, Err); });

	// 前向き：1 つずつ編集して、そのたびの文書と生成物を覚える。States[0] が最初の状態。
	TArray<FWunState> States;
	States.Add(WunCapture(Model.Doc));
	for (int32 I = 0; I < Ops.Num(); ++I)
	{
		Error.Reset();
		const bool bEdited = Model.Edit(Ops[I], Error);
		if (!TestTrue(FString::Printf(TEXT("編集 %d が成り立つ %s"), I + 1, *Error), bEdited))
		{
			return false;
		}
		States.Add(WunCapture(Model.Doc));
		TestTrue(FString::Printf(TEXT("編集 %d の後、文書が変わっている"), I + 1), !WunSameDoc(States[I].Doc, States[I + 1].Doc));
		TestTrue(FString::Printf(TEXT("編集 %d の後、生成物が変わる"), I + 1), States[I].PlanHash != States[I + 1].PlanHash);
	}
	const int32 SerialAfterEdits = Model.Doc.World.NextSerial;
	TestTrue(TEXT("足した建物の ID が入った"), !AddedBuilding.IsEmpty());

	// 取り消し：1 つずつ戻し、文書も、作り直した生成物も、その前の状態と同じになる。
	for (int32 I = Ops.Num(); I >= 1; --I)
	{
		TestTrue(FString::Printf(TEXT("編集 %d を取り消せる"), I), Model.Undo());
		const FWunState& Want = States[I - 1];
		TestTrue(FString::Printf(TEXT("取り消し %d：文書が前の状態と全項目で同じ"), I), WunSameDoc(Model.Doc, Want.Doc));
		TestTrue(TEXT("取り消した文書は補完済み（もう一度補完しても変わらない）"), [&]() { FEvsWorldDoc Copy = Model.Doc; return !EvsWorldComplete::Complete(Copy); }());
		const FWunState Now = WunCapture(Model.Doc);
		TestEqual(FString::Printf(TEXT("取り消し %d：生成物のハッシュが前の状態と同じ"), I), Now.PlanHash, Want.PlanHash);
		TestTrue(FString::Printf(TEXT("取り消し %d：生成物の部品ごとの指紋も同じ"), I), WunSameParts(Now.Parts, Want.Parts));
		TArray<FString> Errors;
		const bool bValid = EvsWorldDocOps::Validate(Model.Doc, Errors);
		TestTrue(FString::Printf(TEXT("取り消し %d：文書の制約を満たす %s"), I, *FString::Join(Errors, TEXT(" / "))), bValid);
		TestEqual(FString::Printf(TEXT("取り消し %d：参照の切れ・循環が無い"), I), EvsWorldCheck::CheckReferences(Model.Doc).Num(), 0);
		TestTrue(FString::Printf(TEXT("取り消し %d：発番の番号は戻らない"), I), Model.Doc.World.NextSerial >= SerialAfterEdits);
	}
	TestFalse(TEXT("これ以上は取り消せない"), Model.Undo());

	// 取り消した後の新しい編集は、取り消した編集の ID を使い回さない（発番の番号を戻さない決まり。DEC-050）。
	{
		const int32 RedoCountBefore = Model.RedoStack.Num();
		TestEqual(TEXT("やり直せる編集が 5 つ残っている"), RedoCountBefore, 5);
		FString Another;
		FVector2D Spot;
		TestTrue(TEXT("取り消した後に、別の建物を足せる空きがある"), EvsWorldEdit::FindFreeSpot(Model.Doc, TownA, EEvsBuildingType::Shop, Spot));
		FEvsWorldDoc Probe = Model.Doc;
		TestTrue(TEXT("取り消した後に建物を足せる"), EvsWorldEdit::AddBuilding(Probe, TownA, EEvsBuildingType::Shop, Spot, 0.0, Another, Error));
		TestTrue(FString::Printf(TEXT("新しい建物の ID（%s）は、取り消した建物の ID（%s）と違う"), *Another, *AddedBuilding), Another != AddedBuilding);
	}

	// やり直し：1 つずつ進め、編集の後の文書と生成物へ戻る。
	for (int32 I = 1; I <= Ops.Num(); ++I)
	{
		TestTrue(FString::Printf(TEXT("編集 %d をやり直せる"), I), Model.Redo());
		const FWunState& Want = States[I];
		TestTrue(FString::Printf(TEXT("やり直し %d：文書が編集の後と全項目で同じ"), I), WunSameDoc(Model.Doc, Want.Doc));
		const FWunState Now = WunCapture(Model.Doc);
		TestEqual(FString::Printf(TEXT("やり直し %d：生成物のハッシュが編集の後と同じ"), I), Now.PlanHash, Want.PlanHash);
		TestTrue(FString::Printf(TEXT("やり直し %d：生成物の部品ごとの指紋も同じ"), I), WunSameParts(Now.Parts, Want.Parts));
	}
	TestFalse(TEXT("これ以上はやり直せない"), Model.Redo());

	// 成り立たない編集は、文書を変えず、取り消しの履歴にも残さない。
	{
		const int32 UndoCount = Model.UndoStack.Num();
		const FEvsWorldDoc Before = Model.Doc;
		FString NewTown;
		TestFalse(TEXT("近すぎる町は断る"), Model.Edit([&](FEvsWorldDoc& Doc, FString& Err) { FString Id; return EvsWorldEdit::AddTown(Doc, FVector2D(900.0, 250.0), 100.0, Id, Err); }, Error));
		TestTrue(TEXT("断った編集で文書が変わらない"), WunSameDoc(Model.Doc, Before));
		TestEqual(TEXT("断った編集は履歴に残らない"), Model.UndoStack.Num(), UndoCount);
	}
	return true;
}

#endif
