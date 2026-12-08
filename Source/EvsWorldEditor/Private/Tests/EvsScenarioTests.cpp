// レベルエディターの受入シナリオ S1〜S14（仕様書 実装仕様/M1_レベルエディター/08「受入シナリオ」、P9）の自動試験。
// 名前は仕様書の Evs.Editor.Scenario.* ではなく、Landscape へ書く試験の決まりに合わせて EvsGpu.Editor.Scenario.S01〜S14 にした。
// 生成コアだけで済む S7・S8 も同じ並びに入れた。GPU が要る試験は Tools/test_gpu.bat で実行する。
//
// 決まり：
//   - 正本の WorldData/T1 は書き換えない。S10 だけは保存が要るので、T1 の写し（TSCEN）で行い、最後に世界のフォルダーとレベルのファイルを消す。
//   - 「◯秒以内」は実時間を測って AddInfo で出す。超えても落とさない（時間の合否は環境で揺れるため。「目標超え」と書く）。
//   - 期待は仕様書の表のとおりに書く。落ちたときは、試験を変えず、原因を調べる。
//
// T1 の町（WorldData/T1/towns を読んで確かめた。試験の中でも名前から探す）：
//   町 A = 「試験町A」TWN-000005 中心 (300, -800) 半径 190 Organic 30 棟（民家 20・店 6・宿 2・神殿 1・館 1）
//   町 B = 「試験町B」TWN-000006 中心 (500, 900) 半径 130 Grid 20 棟
//   町 C = 「試験町C」TWN-000007 中心 (-1100, -500) 半径 80 Organic 10 棟
//   接続 A–B = CON-000008、A–C = CON-000009、B–C = CON-000010。川 = RIV-000004（制御点 5 つ。3 番目（添字 2）が (0, -150)）。
//   座標は (X 北, Y 東)。川はおよそ南北に流れ、町 A・C は川の一方の側（Y が負の側）、町 B は反対側にある。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "RHIGlobals.h"
#include "Landscape.h"
#include "NavigationSystem.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Tests/AutomationCommon.h"
#include "EvsHandleActor.h"
#include "EvsPassageCheck.h"
#include "EvsVegetation.h"
#include "EvsPcgVegetation.h"
#include "EvsWorldActors.h"
#include "EvsWorldApplier.h"
#include "EvsWorldCheck.h"
#include "EvsWorldComplete.h"
#include "EvsWorldDirty.h"
#include "EvsWorldEdit.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldGen.h"
#include "EvsWorldPanel.h"
#include "EvsWorldScale.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsScnTest
{
	const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	double Now()
	{
		return FPlatformTime::Seconds();
	}

	// 時間の目標。超えても落とさず、「目標超え」と書く。
	void ReportTime(FAutomationTestBase& Test, const TCHAR* What, double Sec, double LimitSec)
	{
		Test.AddInfo(FString::Printf(TEXT("%s：実時間 %.2f 秒（目標 %.0f 秒以内）%s"), What, Sec, LimitSec, Sec > LimitSec ? TEXT("　目標超え") : TEXT("　目標内")));
	}

	// 生成物の一覧（SemanticId と種類と位置を cm に丸めたもの）。並べて返す。
	TArray<FString> ListActors(UWorld* World)
	{
		TArray<FString> Out;
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			const FVector L = It->GetActorLocation();
			Out.Add(FString::Printf(TEXT("%s|%s|%lld,%lld,%lld"), *It->SemanticId, *It->Kind.ToString(), FMath::RoundToInt64(L.X), FMath::RoundToInt64(L.Y), FMath::RoundToInt64(L.Z)));
		}
		Out.Sort();
		return Out;
	}

	// 世界の 32m 格子のうち最大 400 点の Landscape の高さ［m］。
	TArray<double> SampleHeights(ALandscape* Landscape, int32 SizeM)
	{
		TArray<double> Out;
		const double Half = SizeM * 0.5;
		TArray<FVector2D> Points;
		for (double X = -Half + 16.0; X < Half; X += 32.0)
		{
			for (double Y = -Half + 16.0; Y < Half; Y += 32.0)
			{
				Points.Add(FVector2D(X, Y));
			}
		}
		const int32 Stride = FMath::Max(1, FMath::DivideAndRoundUp(Points.Num(), 400));
		for (int32 I = 0; I < Points.Num(); I += Stride)
		{
			const TOptional<float> H = Landscape ? Landscape->GetHeightAtLocation(FVector(Points[I].X * 100.0, Points[I].Y * 100.0, 500000.0), EHeightfieldSource::Editor) : TOptional<float>();
			Out.Add(H.IsSet() ? H.GetValue() * 0.01 : -1.0e9);
		}
		return Out;
	}

	// Landscape の 1 点の高さ［m］。無ければ -1e9。
	double LandscapeHeightAt(ALandscape* Landscape, const FVector2D& P)
	{
		const TOptional<float> H = Landscape ? Landscape->GetHeightAtLocation(FVector(P.X * 100.0, P.Y * 100.0, 500000.0), EHeightfieldSource::Editor) : TOptional<float>();
		return H.IsSet() ? H.GetValue() * 0.01 : -1.0e9;
	}

	// 植生の部品（階層つきインスタンス）のうち、中心 C から半径 R［m］の円の中にある数。
	int32 CountLevelVegetation(UWorld* World, const FVector2D& C, double R)
	{
		int32 Count = 0;
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			if (It->Kind != FName(TEXT("VegetationTile")))
			{
				continue;
			}
			TArray<UHierarchicalInstancedStaticMeshComponent*> Components;
			It->GetComponents(Components);
			for (UHierarchicalInstancedStaticMeshComponent* Component : Components)
			{
				for (int32 I = 0; I < Component->GetInstanceCount(); ++I)
				{
					FTransform T;
					if (Component->GetInstanceTransform(I, T, true))
					{
						const FVector L = T.GetLocation();
						Count += FVector2D::Distance(FVector2D(L.X * 0.01, L.Y * 0.01), C) < R ? 1 : 0;
					}
				}
			}
		}
		return Count;
	}

	// 文書から PCG で作り直した植生（EvsPcgVegetation）のうち、中心 C から半径 R［m］の円の中にある数。円に重なるタイルだけを作る。
	int32 CountPlannedVegetation(UWorld* World, const FEvsWorldDoc& Doc, const FVector2D& C, double R)
	{
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		const FEvsGenTerrain Terrain(Doc.MakeTerrainSampler(), Plan);
		const TSharedRef<const EvsVegetation::FRules> Rules = MakeShared<EvsVegetation::FRules>(Doc, Plan, Terrain);
		int32 Count = 0;
		const double TileM = EvsVegetation::TileM;
		for (int32 TX = FMath::FloorToInt32((C.X - R) / TileM); TX <= FMath::FloorToInt32((C.X + R) / TileM); ++TX)
		{
			for (int32 TY = FMath::FloorToInt32((C.Y - R) / TileM); TY <= FMath::FloorToInt32((C.Y + R) / TileM); ++TY)
			{
				TArray<FEvsVegInstance> List;
				FString Error;
				EvsPcgVegetation::GenerateTile(World, Rules, Doc.World.Seed, FIntPoint(TX, TY), List, Error);
				for (const FEvsVegInstance& V : List)
				{
					Count += FVector2D::Distance(V.PosM, C) < R ? 1 : 0;
				}
			}
		}
		return Count;
	}

	FString PlanHashOf(const FEvsWorldDoc& Doc)
	{
		return EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Doc));
	}

	FEvsWorldDoc CompletedCopy(const FEvsWorldDoc& Doc)
	{
		FEvsWorldDoc Copy = Doc;
		EvsWorldComplete::Complete(Copy);
		return Copy;
	}

	bool PartSame(const TMap<FString, FString>& A, const TMap<FString, FString>& B, const FString& Key)
	{
		const FString* X = A.Find(Key);
		const FString* Y = B.Find(Key);
		return X && Y && *X == *Y;
	}

	int64 Mm(double ValueM)
	{
		return FMath::RoundToInt64(ValueM * 1000.0);
	}

	// 建物の印（町・種類・世界座標を mm に丸めたもの）。ID に頼らず、位置で比べる。
	FString WorldSig(const FEvsGenBuilding& B)
	{
		return FString::Printf(TEXT("%s|%d|%lld|%lld"), *B.TownId, static_cast<int32>(B.Type), Mm(B.WorldPosM.X), Mm(B.WorldPosM.Y));
	}

	TArray<FString> WorldSigs(const FEvsGenPlan& Plan, const FString& OnlyTownId = FString())
	{
		TArray<FString> Out;
		for (const FEvsGenBuilding& B : Plan.Buildings)
		{
			if (OnlyTownId.IsEmpty() || B.TownId == OnlyTownId)
			{
				Out.Add(WorldSig(B));
			}
		}
		Out.Sort();
		return Out;
	}

	// 町座標での建物の印（町の向きと中心に依らない）。町ごと動かしたとき、町の中の配置が保たれるかを見る。
	TArray<FString> LocalSigs(const FEvsGenPlan& Plan, const FEvsTownDef& Town)
	{
		TArray<FString> Out;
		for (const FEvsGenBuilding& B : Plan.Buildings)
		{
			if (B.TownId == Town.Id)
			{
				const FVector2D Local = EvsWorldDocOps::WorldToTown(Town, B.WorldPosM);
				Out.Add(FString::Printf(TEXT("%d|%lld|%lld"), static_cast<int32>(B.Type), Mm(Local.X), Mm(Local.Y)));
			}
		}
		Out.Sort();
		return Out;
	}

	// 町の街路の印（種類と町座標の点列）。並べて返す。
	TArray<FString> StreetSigs(const FEvsTownDef& Town)
	{
		TArray<FString> Out;
		for (const FEvsStreetDef& Street : Town.Streets)
		{
			FString Sig = Street.Kind + TEXT("|");
			for (const FVector2D& P : Street.Points)
			{
				Sig += FString::Printf(TEXT("%lld,%lld;"), Mm(P.X), Mm(P.Y));
			}
			Out.Add(Sig);
		}
		Out.Sort();
		return Out;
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

	// 検査の結果のうち、誤り（Error）を数える。先頭の数件を AddInfo に出す。
	int32 CountErrors(FAutomationTestBase& Test, const TArray<FEvsCheckIssue>& Issues, const TCHAR* Label)
	{
		int32 Count = 0;
		for (const FEvsCheckIssue& Issue : Issues)
		{
			if (Issue.Severity == EEvsCheckSeverity::Error)
			{
				if (++Count <= 5)
				{
					Test.AddInfo(FString::Printf(TEXT("%s：%s"), Label, *Issue.ToString()));
				}
			}
		}
		return Count;
	}

	bool HasErrorOf(const TArray<FEvsCheckIssue>& Issues, const TCHAR* CheckId, const FString& TargetId)
	{
		return Issues.ContainsByPredicate([CheckId, &TargetId](const FEvsCheckIssue& I) { return I.Severity == EEvsCheckSeverity::Error && I.CheckId == CheckId && I.TargetId == TargetId; });
	}

	// 文書を保存の形（JSON）にした文字列の一覧。nextSerial の行は除く（取り消しても戻さない決まり）。
	bool SerializeDoc(const FEvsWorldDoc& Doc, TMap<FString, FString>& Out)
	{
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("Evs/ScenarioDocTmp");
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		IFileManager::Get().MakeDirectory(*Dir, true);
		TArray<FString> Errors;
		if (!EvsWorldDocIO::Save(Dir, Doc, Errors))
		{
			return false;
		}
		TArray<FString> Files;
		IFileManager::Get().FindFilesRecursive(Files, *Dir, TEXT("*"), true, false);
		for (const FString& File : Files)
		{
			FString Text;
			if (!FFileHelper::LoadFileToString(Text, *File))
			{
				continue;
			}
			TArray<FString> Lines;
			Text.ParseIntoArrayLines(Lines, false);
			Lines.RemoveAll([](const FString& L) { return L.Contains(TEXT("nextSerial")); });
			FString Key = File;
			Key.RemoveFromStart(Dir);
			Out.Add(Key, FString::Join(Lines, TEXT("\n")));
		}
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		return Out.Num() > 0;
	}

	// ある時点の、文書・計画ハッシュ・レベルの状態の控え。
	struct FSnap
	{
		TMap<FString, FString> DocFiles;
		FString PlanHash;
		FString AppliedHash;
		TArray<FString> Actors;
		TArray<double> Heights;
	};

	// 2 つの控えを比べ、違いを Test へ出す。bCompareLevel が false なら文書と計画ハッシュだけ。
	void CompareSnaps(FAutomationTestBase& Test, const TCHAR* Label, const FSnap& A, const FSnap& B, bool bCompareLevel = true)
	{
		TArray<FString> DiffFiles;
		for (const TPair<FString, FString>& Pair : A.DocFiles)
		{
			const FString* Other = B.DocFiles.Find(Pair.Key);
			if (!Other || *Other != Pair.Value)
			{
				DiffFiles.Add(Pair.Key);
			}
		}
		for (const TPair<FString, FString>& Pair : B.DocFiles)
		{
			if (!A.DocFiles.Contains(Pair.Key))
			{
				DiffFiles.Add(Pair.Key);
			}
		}
		Test.TestTrue(FString::Printf(TEXT("%s：文書（nextSerial を除く）が同じ（違うファイル：%s）"), Label, *FString::Join(DiffFiles, TEXT(", "))), DiffFiles.Num() == 0 && A.DocFiles.Num() > 0);
		Test.TestEqual(*FString::Printf(TEXT("%s：計画ハッシュが同じ"), Label), A.PlanHash, B.PlanHash);
		if (!bCompareLevel)
		{
			return;
		}
		Test.TestEqual(*FString::Printf(TEXT("%s：レベルの反映済みの計画ハッシュが同じ"), Label), A.AppliedHash, B.AppliedHash);
		Test.TestEqual(*FString::Printf(TEXT("%s：生成物の数が同じ"), Label), A.Actors.Num(), B.Actors.Num());
		int32 DiffActors = 0;
		for (int32 I = 0; I < FMath::Min(A.Actors.Num(), B.Actors.Num()); ++I)
		{
			if (A.Actors[I] != B.Actors[I] && DiffActors++ < 3)
			{
				Test.AddInfo(FString::Printf(TEXT("%s：違う生成物 %s ／ %s"), Label, *A.Actors[I], *B.Actors[I]));
			}
		}
		Test.TestEqual(*FString::Printf(TEXT("%s：生成物の一覧（ID・種類・位置）が同じ"), Label), DiffActors, 0);
		double Worst = 0.0;
		for (int32 I = 0; I < FMath::Min(A.Heights.Num(), B.Heights.Num()); ++I)
		{
			Worst = FMath::Max(Worst, FMath::Abs(A.Heights[I] - B.Heights[I]));
		}
		Test.TestTrue(FString::Printf(TEXT("%s：Landscape の高さが同じ（最大の差 %.3fm、標本 %d 点）"), Label, Worst, A.Heights.Num()), A.Heights.Num() > 100 && A.Heights.Num() == B.Heights.Num() && Worst <= 0.02);
	}

	// T1 を開き、町 A・B・C などの ID を探す。終わると生成物と世界を片付ける。
	struct FScn
	{
		UEvsWorldEditorSubsystem* Subsystem = nullptr;
		UWorld* World = nullptr;
		FString TownA, TownB, TownC, River, ConAB, ConAC, ConBC;
		bool bOpened = false;

		const FEvsWorldDoc& Doc() const { return Subsystem->GetDoc(); }
		const FEvsTownDef* Town(const FString& Id) const { return Subsystem->GetDoc().FindTown(Id); }

		FString FindTownByName(FAutomationTestBase& Test, const TCHAR* Name, int32 FallbackIndex)
		{
			for (const FEvsTownDef& T : Doc().Towns)
			{
				if (T.Name == Name)
				{
					return T.Id;
				}
			}
			// 名前で見つからないときだけ、並び順で推測する（推測したので、報告に出る）。
			Test.AddInfo(FString::Printf(TEXT("町「%s」を名前で見つけられないので、%d 番目の町と推測した"), Name, FallbackIndex));
			return Doc().Towns.IsValidIndex(FallbackIndex) ? Doc().Towns[FallbackIndex].Id : FString();
		}

		FString FindConnection(const FString& X, const FString& Y) const
		{
			for (const FEvsConnectionDef& C : Doc().Roads.Connections)
			{
				if ((C.FromTown == X && C.ToTown == Y) || (C.FromTown == Y && C.ToTown == X))
				{
					return C.Id;
				}
			}
			return FString();
		}

		// bApply が true なら、開いた後に全部を反映する（取っ手も置かれる）。
		bool Open(FAutomationTestBase& Test, bool bApply)
		{
			if (GUsingNullRHI)
			{
				Test.AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
				return false;
			}
			Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
			World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
			if (!Test.TestNotNull(TEXT("サブシステム"), Subsystem) || !Test.TestNotNull(TEXT("空のマップ"), World))
			{
				return false;
			}
			Subsystem->CloseWorld();
			TArray<FString> Errors;
			if (!Test.TestTrue(TEXT("T1 を開ける"), Subsystem->OpenWorld(TEXT("T1"), Errors)))
			{
				return false;
			}
			bOpened = true;
			TownA = FindTownByName(Test, TEXT("試験町A"), 0);
			TownB = FindTownByName(Test, TEXT("試験町B"), 1);
			TownC = FindTownByName(Test, TEXT("試験町C"), 2);
			River = Doc().Sketch.Rivers.Num() > 0 ? Doc().Sketch.Rivers[0].Id : FString();
			ConAB = FindConnection(TownA, TownB);
			ConAC = FindConnection(TownA, TownC);
			ConBC = FindConnection(TownB, TownC);
			if (!Test.TestTrue(TEXT("町 A・B・C と、川と、3 つの接続が見つかる"), !TownA.IsEmpty() && !TownB.IsEmpty() && !TownC.IsEmpty() && !River.IsEmpty() && !ConAB.IsEmpty() && !ConAC.IsEmpty() && !ConBC.IsEmpty()))
			{
				return false;
			}
			if (bApply)
			{
				const FEvsApplyResult R = Subsystem->ApplyToLevel();
				Test.TestTrue(FString::Printf(TEXT("最初の反映ができる（%s）"), *R.Error), R.bOk);
				Test.TestEqual(*FString::Printf(TEXT("最初の反映の後の検査に誤りが無い（%s）"), R.PostIssues.Num() > 0 ? *R.PostIssues[0].ToString() : TEXT("")), R.PostIssues.Num(), 0);
				return R.bOk;
			}
			return true;
		}

		bool Capture(FSnap& Out) const
		{
			const bool bDoc = SerializeDoc(Doc(), Out.DocFiles);
			Out.PlanHash = PlanHashOf(Doc());
			Out.AppliedHash = EvsWorldApplier::AppliedPlanHash(World);
			Out.Actors = ListActors(World);
			Out.Heights = SampleHeights(EvsWorldApplier::FindLandscape(World), Doc().World.SizeM);
			return bDoc;
		}

		~FScn()
		{
			if (Subsystem)
			{
				Subsystem->ClearGenerated();
				Subsystem->CloseWorld();
			}
			if (bOpened && GEditor)
			{
				UEditorLoadingAndSavingUtils::NewBlankMap(false);
			}
		}
	};

	// 取っ手を動かして離したことにし、処理する（EvsHandleTests.cpp と同じ）。
	bool MoveAndRelease(UEvsWorldEditorSubsystem* Subsystem, AEvsHandleActor* Handle, const FVector& NewLocation)
	{
		Handle->SetActorLocation(NewLocation);
		GEditor->BroadcastEndObjectMovement(*Handle);
		return Subsystem->ProcessMovedHandles();
	}

	// CHK-03 の「町を動かす」の修正候補の番号。無ければ INDEX_NONE。
	int32 FindMoveTownFix(const TArray<FEvsFixSuggestion>& Fixes, const FString& TownId)
	{
		return Fixes.IndexOfByPredicate([&TownId](const FEvsFixSuggestion& F) { return F.CheckId == TEXT("CHK-03") && F.Kind == TEXT("MoveTown") && F.TargetId == TownId; });
	}

	// 町 C を動かす（S3・S9・S10 で共通）。
	bool MoveTownCForS3(FScn& S, FString& OutError)
	{
		return S.Subsystem->MoveTown(S.TownC, FVector2D(-900.0, -700.0), OutError);
	}

	// 町 A の端の門に当たる街道の端が、町の中心から離れている距離（近いほうの端）。街道が無ければ -1。
	double GateDistance(const FEvsGenPlan& Plan, const FString& ConnectionId, const FVector2D& Center)
	{
		const FEvsGenStrip* Strip = Plan.Highways.FindByPredicate([&ConnectionId](const FEvsGenStrip& H) { return H.OwnerId == ConnectionId; });
		if (!Strip || Strip->PointsM.Num() < 2)
		{
			return -1.0;
		}
		return FMath::Min(FVector2D::Distance(Strip->PointsM[0], Center), FVector2D::Distance(Strip->PointsM.Last(), Center));
	}

	bool PlanHasBridge(const FEvsGenPlan& Plan, const FString& ConnectionId)
	{
		return Plan.Bridges.ContainsByPredicate([&ConnectionId](const FEvsGenBridge& B) { return B.ConnectionId == ConnectionId; });
	}

	// 文書を増分の反映でレベルへ当てる（専用タブの「反映」と同じ手順だが、文書は編集操作を通さず外から渡す）。
	// 「町の設定を変える」操作は、サブシステムの公開の入口が無いので、生成コアの EvsWorldEdit::SetTown で作った文書を、
	// 反映の中心（汚れ範囲を求めて ApplyIncremental）へ直接渡す。反映後の検査（CheckApplied）と、レベルの計画ハッシュも確かめる。
	void ApplyDocIncrementally(FAutomationTestBase& Test, FScn& S, const FEvsWorldDoc& After, const TCHAR* Label)
	{
		const FEvsWorldDoc& Before = S.Doc();
		const FEvsGenPlan PlanBefore = EvsWorldGen::BuildPlan(Before);
		const FEvsGenPlan PlanAfter = EvsWorldGen::BuildPlan(After);
		const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(Before, PlanBefore, After, PlanAfter);
		const double T0 = Now();
		const FEvsApplyResult R = EvsWorldApplier::ApplyIncremental(S.World, After, Dirty);
		Test.AddInfo(FString::Printf(TEXT("%s：%s、世界の %.1f%%、実時間 %.2f 秒"), Label, Dirty.bFull ? TEXT("全部") : TEXT("増分"), (Dirty.bFull ? 1.0 : Dirty.AreaFraction) * 100.0, Now() - T0));
		Test.TestTrue(FString::Printf(TEXT("%s：反映できる（%s）"), Label, *R.Error), R.bOk);
		const TArray<FEvsCheckIssue> Post = EvsWorldApplier::CheckApplied(S.World, After, Dirty.bFull ? nullptr : &Dirty);
		Test.TestEqual(*FString::Printf(TEXT("%s：反映の後の検査（CHK-U2・U3・10）に誤りが無い（%s）"), Label, Post.Num() > 0 ? *Post[0].ToString() : TEXT("")), Post.Num(), 0);
		Test.TestEqual(*FString::Printf(TEXT("%s：レベルの反映済みの計画ハッシュが、新しい計画と一致する"), Label), EvsWorldApplier::AppliedPlanHash(S.World), EvsWorldGen::PlanHash(PlanAfter));
		Test.TestEqual(*FString::Printf(TEXT("%s：建物の生成物の数が、計画の建物の数と同じ"), Label), CountKind(S.World, TEXT("Building")), PlanAfter.Buildings.Num());
	}

	// 通行検査の入口（EvsPassageTests.cpp の Start と同じやり方。S11 用）。
	bool StartPassage(FAutomationTestBase& Test, TFunction<void(FAutomationTestBase&, const FEvsPassageReport&)> Verify)
	{
		if (GUsingNullRHI)
		{
			Test.AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
			return false;
		}
		UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
		UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
		TArray<FString> Errors;
		if (!Test.TestNotNull(TEXT("サブシステム"), Subsystem) || !World || !Test.TestTrue(TEXT("T1 を開ける"), Subsystem->OpenWorld(TEXT("T1"), Errors)))
		{
			return false;
		}
		if (!Test.TestTrue(TEXT("反映できる"), Subsystem->ApplyToLevel().bOk))
		{
			Subsystem->CloseWorld();
			return false;
		}
		TWeakObjectPtr<UWorld> WeakWorld = World;
		TSharedRef<double> Begin = MakeShared<double>(FPlatformTime::Seconds());
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, WeakWorld, Begin, Subsystem, Verify]() -> bool
		{
			UWorld* W = WeakWorld.Get();
			UNavigationSystemV1* Nav = W ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(W) : nullptr;
			const uint8 BlockingFlags = static_cast<uint8>(~ENavigationBuildLock::NoUpdateInEditor);
			if (Nav && Nav->IsNavigationBuildingLocked(BlockingFlags))
			{
				if (FPlatformTime::Seconds() - *Begin < 60.0)
				{
					return false;	// 読み込み待ちの鍵が外れるのを待つ
				}
				Test.AddError(TEXT("ナビの組み立ての鍵が 60 秒たっても外れない"));
				Subsystem->CloseWorld();
				return true;
			}
			if (!Test.TestNotNull(TEXT("ナビの仕組みがある"), Nav))
			{
				Subsystem->CloseWorld();
				return true;
			}
			Nav->Build();
			const double T0 = FPlatformTime::Seconds();
			const FEvsPassageReport Report = EvsPassageCheck::Run(W, Subsystem->GetDoc(), FEvsPassageSettings());
			Test.AddInfo(FString::Printf(TEXT("通行検査（全行程）にかかった実時間 %.1f 秒"), FPlatformTime::Seconds() - T0));
			Test.AddInfo(Report.Summary());
			for (int32 I = 0; I < FMath::Min(8, Report.Issues.Num()); ++I)
			{
				Test.AddInfo(Report.Issues[I].ToString());
			}
			Verify(Test, Report);
			Subsystem->ClearGenerated();
			Subsystem->CloseWorld();
			return true;
		}));
		return true;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// S1：全再生成を 2 回行う → すべての検査が合格。2 回の計画ハッシュが一致。
// ---------------------------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScnS01Test, "EvsGpu.Editor.Scenario.S01", EvsScnTest::TestFlags)
bool FEvsScnS01Test::RunTest(const FString& Parameters)
{
	using namespace EvsScnTest;
	FScn S;
	if (!S.Open(*this, false))
	{
		return false;
	}
	const FEvsApplyResult R1 = S.Subsystem->RegenerateAll();
	TestTrue(FString::Printf(TEXT("1 回目の全再生成ができる（%s）"), *R1.Error), R1.bOk && !R1.bIncremental);
	TestEqual(*FString::Printf(TEXT("1 回目の反映の後の検査に誤りが無い（%s）"), R1.PostIssues.Num() > 0 ? *R1.PostIssues[0].ToString() : TEXT("")), R1.PostIssues.Num(), 0);
	FSnap Snap1;
	Snap1.Actors = ListActors(S.World);
	Snap1.Heights = SampleHeights(EvsWorldApplier::FindLandscape(S.World), S.Doc().World.SizeM);
	const FEvsApplyResult R2 = S.Subsystem->RegenerateAll();
	TestTrue(FString::Printf(TEXT("2 回目の全再生成ができる（%s）"), *R2.Error), R2.bOk && !R2.bIncremental);
	TestEqual(*FString::Printf(TEXT("2 回目の反映の後の検査に誤りが無い（%s）"), R2.PostIssues.Num() > 0 ? *R2.PostIssues[0].ToString() : TEXT("")), R2.PostIssues.Num(), 0);
	TestEqual(TEXT("2 回の計画ハッシュが一致する"), R1.PlanHash, R2.PlanHash);
	TestEqual(TEXT("計画ハッシュが、文書から求めたものと一致する"), R2.PlanHash, PlanHashOf(S.Doc()));
	TestEqual(TEXT("レベルの反映済みの計画ハッシュが一致する"), EvsWorldApplier::AppliedPlanHash(S.World), R2.PlanHash);

	// 2 回の結果（生成物と高さ）も同じになる。
	const TArray<FString> Actors2 = ListActors(S.World);
	const TArray<double> Heights2 = SampleHeights(EvsWorldApplier::FindLandscape(S.World), S.Doc().World.SizeM);
	TestTrue(TEXT("2 回の生成物の一覧が同じ"), Snap1.Actors == Actors2);
	double Worst = 0.0;
	for (int32 I = 0; I < FMath::Min(Snap1.Heights.Num(), Heights2.Num()); ++I)
	{
		Worst = FMath::Max(Worst, FMath::Abs(Snap1.Heights[I] - Heights2[I]));
	}
	TestTrue(FString::Printf(TEXT("2 回の Landscape の高さが同じ（最大の差 %.3fm）"), Worst), Snap1.Heights.Num() > 100 && Worst <= 0.02);

	// すべての検査が合格（誤りが 0。注意と未確認は数を出す）。
	const FEvsCheckReport& Report = S.Subsystem->RunCheck();
	TestTrue(TEXT("検査を実行した"), Report.bRan);
	TestEqual(TEXT("検査に誤りが無い"), CountErrors(*this, Report.Issues, TEXT("S1 の検査")), 0);
	AddInfo(FString::Printf(TEXT("S1 の検査：注意 %d 件・未確認 %d 件（合格には数えない）"), Report.CountWarnings(), Report.NotRun.Num()));
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// S2：町 A の民家 1 つを町座標で 15m 動かす。
// ---------------------------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScnS02Test, "EvsGpu.Editor.Scenario.S02", EvsScnTest::TestFlags)
bool FEvsScnS02Test::RunTest(const FString& Parameters)
{
	using namespace EvsScnTest;
	FScn S;
	if (!S.Open(*this, true))
	{
		return false;
	}
	const FEvsGenPlan PlanBefore = EvsWorldGen::BuildPlan(S.Doc());
	const TMap<FString, FString> PartsBefore = EvsWorldGen::PlanHashParts(PlanBefore);
	const FEvsWorldDoc Completed = CompletedCopy(S.Doc());
	const FEvsTownDef* TownA = Completed.FindTown(S.TownA);
	if (!TestNotNull(TEXT("町 A がある"), TownA))
	{
		return false;
	}
	const int32 StreetsBefore = PlanBefore.Streets.Num();
	TArray<FString> SigsBefore = WorldSigs(PlanBefore);

	// 民家を 1 つ選び、町座標で 15m 動かす（8 方向のうち、合格する最初の向き。重なる向きは断られる）。
	const double T0 = Now();
	FString MovedId;
	FVector2D OldLocal = FVector2D::ZeroVector;
	FVector2D NewLocal = FVector2D::ZeroVector;
	bool bMoved = false;
	for (const FEvsBuildingDef& B : TownA->Buildings)
	{
		if (B.Type != EEvsBuildingType::House || bMoved)
		{
			continue;
		}
		for (int32 Dir = 0; Dir < 8 && !bMoved; ++Dir)
		{
			const double Angle = UE_DOUBLE_PI * 0.25 * Dir;
			const FVector2D Candidate = B.LocalPos + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 15.0;
			FString Error;
			if (S.Subsystem->MoveBuilding(B.Id, Candidate, B.LocalYawDeg, Error))
			{
				bMoved = true;
				MovedId = B.Id;
				OldLocal = B.LocalPos;
				NewLocal = Candidate;
			}
		}
	}
	if (!TestTrue(TEXT("町 A の民家を町座標で 15m 動かせる向きがある"), bMoved))
	{
		return false;
	}
	const FEvsApplyResult R = S.Subsystem->ApplyToLevel();
	ReportTime(*this, TEXT("S2 の操作から反映まで"), Now() - T0, 3.0);
	AddInfo(FString::Printf(TEXT("S2：%s、世界の %.2f%%"), R.bIncremental ? TEXT("増分") : TEXT("全部"), R.DirtyFraction * 100.0));
	TestTrue(FString::Printf(TEXT("反映される（%s）"), *R.Error), R.bOk);
	TestEqual(*FString::Printf(TEXT("反映の後の検査に誤りが無い（%s）"), R.PostIssues.Num() > 0 ? *R.PostIssues[0].ToString() : TEXT("")), R.PostIssues.Num(), 0);
	TestEqual(TEXT("レベルの反映済みの計画ハッシュが、文書と一致する"), EvsWorldApplier::AppliedPlanHash(S.World), PlanHashOf(S.Doc()));

	// 重なっていない他の建物（ほかのすべての建物）の位置が不変。動かした建物だけが 15m 動く。
	const FEvsGenPlan PlanAfter = EvsWorldGen::BuildPlan(S.Doc());
	const FEvsTownDef* TownAAfter = S.Town(S.TownA);
	FEvsGenBuilding OldSpot;
	OldSpot.TownId = S.TownA;
	OldSpot.Type = EEvsBuildingType::House;
	OldSpot.WorldPosM = EvsWorldDocOps::TownToWorld(*TownA, OldLocal);
	FEvsGenBuilding NewSpot = OldSpot;
	NewSpot.WorldPosM = EvsWorldDocOps::TownToWorld(*TownAAfter, NewLocal);
	TestTrue(TEXT("動かす前の建物の印が、計画にある"), SigsBefore.RemoveSingle(WorldSig(OldSpot)) == 1);
	SigsBefore.Add(WorldSig(NewSpot));
	SigsBefore.Sort();
	{
		const TArray<FString> SigsAfter = WorldSigs(PlanAfter);
		for (const FString& Sig : SigsBefore) { if (!SigsAfter.Contains(Sig)) { AddInfo(TEXT("S2：前にだけある建物 ") + Sig); } }
		for (const FString& Sig : SigsAfter) { if (!SigsBefore.Contains(Sig)) { AddInfo(TEXT("S2：後にだけある建物 ") + Sig); } }
		AddInfo(FString::Printf(TEXT("S2：動かした建物 %s・前 %s・後 %s"), *MovedId, *WorldSig(OldSpot), *WorldSig(NewSpot)));
	}
	// 仕様 S2「重なっていない他の建物」：動かした建物の新しい位置と、余白（両側 3m）込みで重なりうる建物（中心どうしが、
	// 両方の底面の外接円の半径 + 6m より近い）は、04「重なった auto 建物の置き直し」で置き直されてよいので比べない。
	{
		auto NearMoved = [&](const FString& Sig)
		{
			TArray<FString> Parts;
			Sig.ParseIntoArray(Parts, TEXT("|"));
			if (Parts.Num() < 4)
			{
				return false;
			}
			const FVector2D P(FCString::Atod(*Parts[2]) * 0.001, FCString::Atod(*Parts[3]) * 0.001);
			const FVector2D Q = NewSpot.WorldPosM;
			return FVector2D::Distance(P, Q) < 2.0 * 7.0 + 6.0;	// 底面の外接円の半径は最大 7m（宿 10×14m）
		};
		// 重なりうる建物は、置き直された先がどこでもよい。それ以外の建物は、すべて同じ位置に残る。
		const TArray<FString> After = WorldSigs(PlanAfter);
		const TArray<FString> Far0 = SigsBefore.FilterByPredicate([&](const FString& X) { return !NearMoved(X); });
		const int32 Missing = Far0.FilterByPredicate([&After](const FString& X) { return !After.Contains(X); }).Num();
		TestEqual(FString::Printf(TEXT("動かした建物と重なりうる建物のほか、すべての建物（%d 棟）が同じ位置に残る"), Far0.Num()), Missing, 0);
	}
	TestEqual(TEXT("建物の数が変わらない"), PlanAfter.Buildings.Num(), PlanBefore.Buildings.Num());

	// その建物に入口への道が付く：支道を作れなかった建物の一覧に入らず、CHK-06 の誤りが無い。
	TestFalse(TEXT("動かした建物が、支道を作れなかった建物の一覧（CHK-06）に入らない"), PlanAfter.AccessFailures.Contains(MovedId));
	TestFalse(TEXT("CHK-06 の誤りが無い"), HasErrorOf(S.Subsystem->GetLastCheck().Issues, TEXT("CHK-06"), MovedId));
	AddInfo(FString::Printf(TEXT("S2：町 A の街路の数 %d → %d（入口が街路の縁から 4m より遠いときだけ、支道が足される）"), StreetsBefore, PlanAfter.Streets.Num()));

	// すべての街道（と川・町 B・町 C）の部分ハッシュが不変。町 A だけが変わる。
	const TMap<FString, FString> PartsAfter = EvsWorldGen::PlanHashParts(PlanAfter);
	for (const TPair<FString, FString>& Pair : PartsBefore)
	{
		if (Pair.Key.StartsWith(TEXT("highway:")) || Pair.Key.StartsWith(TEXT("river:")) || Pair.Key == TEXT("town:") + S.TownB || Pair.Key == TEXT("town:") + S.TownC)
		{
			TestTrue(FString::Printf(TEXT("部分ハッシュ %s が不変"), *Pair.Key), PartSame(PartsBefore, PartsAfter, Pair.Key));
		}
	}
	TestFalse(TEXT("町 A の部分ハッシュは変わる（建物を動かしたため）"), PartSame(PartsBefore, PartsAfter, TEXT("town:") + S.TownA));
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// S3：町 C を (-1100, -500) → (-900, -700) へ動かす。
// ---------------------------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScnS03Test, "EvsGpu.Editor.Scenario.S03", EvsScnTest::TestFlags)
bool FEvsScnS03Test::RunTest(const FString& Parameters)
{
	using namespace EvsScnTest;
	FScn S;
	if (!S.Open(*this, true))
	{
		return false;
	}
	const FEvsWorldDoc DocBefore = S.Doc();
	const FEvsTownDef TownCBefore = *S.Town(S.TownC);
	TestTrue(TEXT("町 C は (-1100, -500) にある"), TownCBefore.Center.Equals(FVector2D(-1100.0, -500.0), 0.01));
	const FEvsGenPlan PlanBefore = EvsWorldGen::BuildPlan(DocBefore);
	const TMap<FString, FString> PartsBefore = EvsWorldGen::PlanHashParts(PlanBefore);
	const TArray<FString> LocalBefore = LocalSigs(PlanBefore, TownCBefore);
	ALandscape* Landscape = EvsWorldApplier::FindLandscape(S.World);
	const FVector2D OldCenter = TownCBefore.Center;
	const int32 VegBefore = CountLevelVegetation(S.World, OldCenter, TownCBefore.RadiusM - 2.0);
	TestEqual(TEXT("動かす前、町 C の円の内側には植生が無い"), VegBefore, 0);

	const double T0 = Now();
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("町 C を (-900, -700) へ動かせる（%s）"), *Error), MoveTownCForS3(S, Error)))
	{
		return false;
	}
	const FEvsApplyResult R = S.Subsystem->ApplyToLevel();
	ReportTime(*this, TEXT("S3 の操作から反映まで"), Now() - T0, 20.0);
	AddInfo(FString::Printf(TEXT("S3：%s、世界の %.1f%%"), R.bIncremental ? TEXT("増分") : TEXT("全部"), R.DirtyFraction * 100.0));
	TestTrue(FString::Printf(TEXT("反映される（%s）"), *R.Error), R.bOk);
	TestEqual(*FString::Printf(TEXT("反映の後の検査に誤りが無い（%s）"), R.PostIssues.Num() > 0 ? *R.PostIssues[0].ToString() : TEXT("")), R.PostIssues.Num(), 0);
	TestEqual(TEXT("レベルの反映済みの計画ハッシュが、文書と一致する"), EvsWorldApplier::AppliedPlanHash(S.World), PlanHashOf(S.Doc()));

	// 建物の町座標は不変。
	const FEvsTownDef& TownCAfter = *S.Town(S.TownC);
	const FEvsGenPlan PlanAfter = EvsWorldGen::BuildPlan(S.Doc());
	TestTrue(TEXT("町 C の中心が (-900, -700) になる"), TownCAfter.Center.Equals(FVector2D(-900.0, -700.0), 0.01));
	const TArray<FString> LocalAfter = LocalSigs(PlanAfter, TownCAfter);
	TestTrue(FString::Printf(TEXT("町 C の建物の町座標が変わらない（%d 棟）"), LocalBefore.Num()), LocalBefore.Num() > 0 && LocalBefore == LocalAfter);

	// 街道 A–C・B–C が付き直る。A–B の部分ハッシュは不変。
	const TMap<FString, FString> PartsAfter = EvsWorldGen::PlanHashParts(PlanAfter);
	TestFalse(TEXT("街道 A–C が付き直る（部分ハッシュが変わる）"), PartSame(PartsBefore, PartsAfter, TEXT("highway:") + S.ConAC));
	TestFalse(TEXT("街道 B–C が付き直る（部分ハッシュが変わる）"), PartSame(PartsBefore, PartsAfter, TEXT("highway:") + S.ConBC));
	TestTrue(TEXT("街道 A–B の部分ハッシュは不変"), PartSame(PartsBefore, PartsAfter, TEXT("highway:") + S.ConAB));

	// 旧位置の高さが Base（基本地形）に戻る。旧位置の円の内側の数点で、Landscape の高さと基本地形の高さを比べる。
	const FEvsTerrainSampler Base = S.Doc().MakeTerrainSampler();
	const FVector2D Offsets[] = { FVector2D(0.0, 0.0), FVector2D(40.0, 0.0), FVector2D(-40.0, 0.0), FVector2D(0.0, 40.0), FVector2D(0.0, -40.0), FVector2D(55.0, 55.0), FVector2D(-55.0, -55.0) };
	double WorstBase = 0.0;
	for (const FVector2D& Offset : Offsets)
	{
		const FVector2D P = OldCenter + Offset;
		WorstBase = FMath::Max(WorstBase, FMath::Abs(LandscapeHeightAt(Landscape, P) - Base.BaseHeight(P.X, P.Y)));
	}
	TestTrue(FString::Printf(TEXT("旧位置（町 C の円の内側 %d 点）の高さが Base に戻る（最大の差 %.3fm）"), static_cast<int32>(UE_ARRAY_COUNT(Offsets)), WorstBase), WorstBase <= 0.05);

	// 旧位置に植生が戻る。レベルの植生の数が、文書から PCG で作り直した数と一致し、1 本以上ある。
	const int32 VegPlanned = CountPlannedVegetation(S.World, S.Doc(), OldCenter, TownCBefore.RadiusM - 2.0);
	const int32 VegLevel = CountLevelVegetation(S.World, OldCenter, TownCBefore.RadiusM - 2.0);
	TestTrue(FString::Printf(TEXT("旧位置に植生が戻る（計画 %d 本）"), VegPlanned), VegPlanned > 0);
	TestEqual(TEXT("旧位置のレベルの植生の数が、計画と一致する"), VegLevel, VegPlanned);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// S4：町 B を川の真上 (0, -150) へ動かす → 不合格（CHK-03）。何も変わらない。取っ手が元へ戻る。候補の位置が出て、そこへ動かすと合格する。
// ---------------------------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScnS04Test, "EvsGpu.Editor.Scenario.S04", EvsScnTest::TestFlags)
bool FEvsScnS04Test::RunTest(const FString& Parameters)
{
	using namespace EvsScnTest;
	FScn S;
	if (!S.Open(*this, true))
	{
		return false;
	}
	FString LastMessage;
	bool bLastOk = true;
	const FDelegateHandle EditHandle = S.Subsystem->OnHandleEdit.AddLambda([&](bool bOk, const FString& Message) { bLastOk = bOk; LastMessage = Message; });
	ON_SCOPE_EXIT { S.Subsystem->OnHandleEdit.Remove(EditHandle); };
	const FVector2D BCenter = S.Town(S.TownB)->Center;
	const FVector2D OnRiver(0.0, -150.0);
	FSnap Before;
	TestTrue(TEXT("文書を控えられる"), S.Capture(Before));
	const int32 UndoBefore = S.Subsystem->GetUndoCount();

	// (a) 編集操作で動かす：断られ、文書・計画・レベルは何も変わらない。
	FString Error;
	TestFalse(TEXT("町 B を川の真上へは動かせない"), S.Subsystem->MoveTown(S.TownB, OnRiver, Error));
	TestTrue(FString::Printf(TEXT("断る理由に CHK-03 が出る：%s"), *Error), Error.Contains(TEXT("CHK-03")));
	TestTrue(TEXT("検査の一覧に、町 B の CHK-03 の誤りが残る"), HasErrorOf(S.Subsystem->GetLastCheck().Issues, TEXT("CHK-03"), S.TownB));
	TestTrue(TEXT("町 B はもとの位置のまま"), S.Town(S.TownB)->Center.Equals(BCenter, 0.01));
	TestEqual(TEXT("取り消しの積みは増えない"), S.Subsystem->GetUndoCount(), UndoBefore);
	FSnap AfterReject;
	S.Capture(AfterReject);
	CompareSnaps(*this, TEXT("断られた後"), Before, AfterReject);
	TestTrue(TEXT("保留案がある"), S.Subsystem->HasPending());

	// (b) 取っ手で動かす：断られ、取っ手が元の位置へ戻る。
	AEvsHandleActor* Handle = S.Subsystem->FindHandle(S.TownB);
	if (!TestNotNull(TEXT("町 B の取っ手がある"), Handle))
	{
		return false;
	}
	MoveAndRelease(S.Subsystem, Handle, FVector(OnRiver.X * 100.0, OnRiver.Y * 100.0, Handle->GetActorLocation().Z));
	TestTrue(FString::Printf(TEXT("取っ手で川の上へ動かすと、動かせない旨が出る：%s"), *LastMessage), !bLastOk && LastMessage.Contains(TEXT("動かせません")) && LastMessage.Contains(TEXT("CHK-03")));
	const AEvsHandleActor* Back = S.Subsystem->FindHandle(S.TownB);
	TestTrue(TEXT("取っ手が元の位置（町 B の中心）へ戻る"), Back && FVector2D(Back->GetActorLocation().X, Back->GetActorLocation().Y).Equals(BCenter * 100.0, 1.0));
	FSnap AfterHandle;
	S.Capture(AfterHandle);
	CompareSnaps(*this, TEXT("取っ手が断られた後"), Before, AfterHandle);

	// (c) 修正候補が出て、そこへ動かすと合格する。
	TestTrue(TEXT("修正候補が出る"), S.Subsystem->GetFixes().Num() > 0);
	const int32 FixIndex = FindMoveTownFix(S.Subsystem->GetFixes(), S.TownB);
	if (!TestTrue(TEXT("CHK-03 の「町を動かす」候補がある"), FixIndex != INDEX_NONE))
	{
		return false;
	}
	const FEvsFixSuggestion Fix = S.Subsystem->GetFixes()[FixIndex];
	AddInfo(FString::Printf(TEXT("S4：候補 %s（位置 X=%.1f, Y=%.1f）"), *Fix.Label, Fix.Position.X, Fix.Position.Y));
	TestFalse(TEXT("候補の位置は、断られた位置と違う"), Fix.Position.Equals(OnRiver, 1.0));
	FString FixError;
	TestTrue(FString::Printf(TEXT("候補を当てると合格する（%s）"), *FixError), S.Subsystem->ApplyFix(FixIndex, FixError));
	TestTrue(TEXT("町 B が候補の位置へ動く"), S.Town(S.TownB)->Center.Equals(Fix.Position, 0.01));
	TestFalse(TEXT("候補を当てた後の検査に誤りが無い"), S.Subsystem->GetLastCheck().HasError());
	const FEvsApplyResult R = S.Subsystem->ApplyToLevel();
	TestTrue(FString::Printf(TEXT("候補の位置で反映できる（%s）"), *R.Error), R.bOk && R.PostIssues.Num() == 0);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// S5：町 A を川の反対側 (-300, 700) 付近の合格する位置へ動かす。
// ---------------------------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScnS05Test, "EvsGpu.Editor.Scenario.S05", EvsScnTest::TestFlags)
bool FEvsScnS05Test::RunTest(const FString& Parameters)
{
	using namespace EvsScnTest;
	FScn S;
	if (!S.Open(*this, true))
	{
		return false;
	}
	const FEvsWorldDoc CompletedBefore = CompletedCopy(S.Doc());
	const FEvsGenPlan PlanBefore = EvsWorldGen::BuildPlan(S.Doc());
	TestTrue(TEXT("動かす前：A–B には橋がある"), PlanHasBridge(PlanBefore, S.ConAB));
	TestFalse(TEXT("動かす前：A–C には橋が無い"), PlanHasBridge(PlanBefore, S.ConAC));
	TSet<FString> BridgeIdsBefore;
	FString OldAbBridgeId;
	for (const FEvsBridgeDef& B : CompletedBefore.Roads.Bridges)
	{
		BridgeIdsBefore.Add(B.Id);
		OldAbBridgeId = B.ConnectionId == S.ConAB ? B.Id : OldAbBridgeId;
	}
	TestTrue(FString::Printf(TEXT("動かす前の A–B の橋に ID が付いている（%s）"), *OldAbBridgeId), !OldAbBridgeId.IsEmpty());

	// (-300, 700) へ。断られたら、候補（近くの合格する位置）を当てる。
	const FVector2D Target(-300.0, 700.0);
	FString Error;
	if (!S.Subsystem->MoveTown(S.TownA, Target, Error))
	{
		AddInfo(FString::Printf(TEXT("S5：(-300, 700) の真上は断られた（%s）。近くの合格する位置へ、修正候補で動かす"), *Error));
		const int32 FixIndex = FindMoveTownFix(S.Subsystem->GetFixes(), S.TownA);
		if (!TestTrue(TEXT("(-300, 700) の近くに、合格する位置の候補がある"), FixIndex != INDEX_NONE))
		{
			return false;
		}
		TestTrue(TEXT("候補は (-300, 700) の 400m 以内"), FVector2D::Distance(S.Subsystem->GetFixes()[FixIndex].Position, Target) <= 400.0 + 1.0);
		FString FixError;
		if (!TestTrue(FString::Printf(TEXT("候補を当てられる（%s）"), *FixError), S.Subsystem->ApplyFix(FixIndex, FixError)))
		{
			return false;
		}
	}
	const FVector2D NewCenter = S.Town(S.TownA)->Center;
	AddInfo(FString::Printf(TEXT("S5：町 A の新しい中心 X=%.1f, Y=%.1f"), NewCenter.X, NewCenter.Y));
	const FEvsApplyResult R = S.Subsystem->ApplyToLevel();
	AddInfo(FString::Printf(TEXT("S5：%s、世界の %.1f%%"), R.bIncremental ? TEXT("増分") : TEXT("全部"), R.DirtyFraction * 100.0));
	TestTrue(FString::Printf(TEXT("反映される（%s）"), *R.Error), R.bOk);
	TestEqual(*FString::Printf(TEXT("反映の後の検査に誤りが無い（%s）"), R.PostIssues.Num() > 0 ? *R.PostIssues[0].ToString() : TEXT("")), R.PostIssues.Num(), 0);

	// A–B は橋なし、A–C は橋あり。
	const FEvsGenPlan PlanAfter = EvsWorldGen::BuildPlan(S.Doc());
	TestFalse(TEXT("A–B は橋なしになる"), PlanHasBridge(PlanAfter, S.ConAB));
	TestTrue(TEXT("A–C は橋ありになる"), PlanHasBridge(PlanAfter, S.ConAC));
	// 新しい橋に新しい ID が付き、消えた橋の ID は使われない。
	const FEvsBridgeDef* NewBridge = S.Doc().Roads.Bridges.FindByPredicate([&S](const FEvsBridgeDef& B) { return B.ConnectionId == S.ConAC; });
	if (TestNotNull(TEXT("A–C の橋が文書に書かれる"), NewBridge))
	{
		TestFalse(FString::Printf(TEXT("新しい橋の ID（%s）は、動かす前のどの橋の ID とも違う"), *NewBridge->Id), BridgeIdsBefore.Contains(NewBridge->Id));
		TestTrue(TEXT("計画の橋の ID も、文書の ID と同じ"), PlanAfter.Bridges.ContainsByPredicate([NewBridge](const FEvsGenBridge& B) { return B.Id == NewBridge->Id; }));
	}
	TestFalse(FString::Printf(TEXT("消えた橋の ID（%s）は、文書に残らず再利用もされない"), *OldAbBridgeId), S.Doc().Roads.Bridges.ContainsByPredicate([&OldAbBridgeId](const FEvsBridgeDef& B) { return B.Id == OldAbBridgeId; }));
	TestFalse(TEXT("消えた橋の ID が、計画の橋にも使われない"), PlanAfter.Bridges.ContainsByPredicate([&OldAbBridgeId](const FEvsGenBridge& B) { return B.Id == OldAbBridgeId; }));
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// S6：町 A の半径を 260、民家を 35（合計 45）にする。
// 「町の設定を変える」の入口はサブシステムに無いので、生成コアの EvsWorldEdit::SetTown で作った文書を増分の反映へ渡す。
// ---------------------------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScnS06Test, "EvsGpu.Editor.Scenario.S06", EvsScnTest::TestFlags)
bool FEvsScnS06Test::RunTest(const FString& Parameters)
{
	using namespace EvsScnTest;
	FScn S;
	if (!S.Open(*this, true))
	{
		return false;
	}
	const FEvsGenPlan PlanBefore = EvsWorldGen::BuildPlan(S.Doc());
	const TMap<FString, FString> PartsBefore = EvsWorldGen::PlanHashParts(PlanBefore);
	const TArray<FString> SigsBefore = WorldSigs(PlanBefore, S.TownA);
	const FVector2D CenterA = S.Town(S.TownA)->Center;
	TestEqual(TEXT("動かす前：町 A の建物は 30 棟"), SigsBefore.Num(), 30);
	TestTrue(TEXT("動かす前：A–B・A–C の門（街道の端）が、町 A の円周（半径 190m）にある"), FMath::Abs(GateDistance(PlanBefore, S.ConAB, CenterA) - 190.0) <= 2.0 && FMath::Abs(GateDistance(PlanBefore, S.ConAC, CenterA) - 190.0) <= 2.0);

	FEvsWorldDoc After = S.Doc();
	EvsWorldEdit::FTownSettings Settings;
	Settings.RadiusM = 260.0;
	Settings.BuildingQuota.Add(TEXT("House"), 35);
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("町 A の設定を変えられる（%s）"), *Error), EvsWorldEdit::SetTown(After, S.TownA, Settings, Error)))
	{
		return false;
	}
	const FEvsTownDef* TownAAfter = After.FindTown(S.TownA);
	TestTrue(TEXT("町 A の半径が 260、民家が 35、合計が 45"), TownAAfter && TownAAfter->RadiusM == 260.0 && TownAAfter->BuildingQuota.FindRef(TEXT("House")) == 35);
	const FEvsGenPlan PlanAfter = EvsWorldGen::BuildPlan(After);
	TestEqual(TEXT("町 A の建物が 45 棟になる（15 棟が増える）"), WorldSigs(PlanAfter, S.TownA).Num(), 45);
	TestEqual(TEXT("ほかの町の建物の数が変わらない"), PlanAfter.Buildings.Num() - 45, PlanBefore.Buildings.Num() - 30);

	// 既存 30 棟の位置が不変（新しい計画の建物の中に、すべて同じ位置にある）。
	TArray<FString> SigsAfter = WorldSigs(PlanAfter, S.TownA);
	int32 Missing = 0;
	for (const FString& Sig : SigsBefore)
	{
		Missing += SigsAfter.RemoveSingle(Sig) == 0 ? 1 : 0;
	}
	TestEqual(TEXT("既存の 30 棟の位置が変わらない（消えたか動いた棟の数）"), Missing, 0);
	TestEqual(TEXT("増えたのは 15 棟"), SigsAfter.Num(), 15);

	// 門が新しい円周へ移り、街道が付き直る。
	TestTrue(FString::Printf(TEXT("A–B の門が新しい円周（半径 260m）へ移る（%.1fm）"), GateDistance(PlanAfter, S.ConAB, CenterA)), FMath::Abs(GateDistance(PlanAfter, S.ConAB, CenterA) - 260.0) <= 2.0);
	TestTrue(FString::Printf(TEXT("A–C の門が新しい円周（半径 260m）へ移る（%.1fm）"), GateDistance(PlanAfter, S.ConAC, CenterA)), FMath::Abs(GateDistance(PlanAfter, S.ConAC, CenterA) - 260.0) <= 2.0);
	const TMap<FString, FString> PartsAfter = EvsWorldGen::PlanHashParts(PlanAfter);
	TestFalse(TEXT("街道 A–B が付き直る"), PartSame(PartsBefore, PartsAfter, TEXT("highway:") + S.ConAB));
	TestFalse(TEXT("街道 A–C が付き直る"), PartSame(PartsBefore, PartsAfter, TEXT("highway:") + S.ConAC));
	TestTrue(TEXT("街道 B–C は付き直らない"), PartSame(PartsBefore, PartsAfter, TEXT("highway:") + S.ConBC));
	TestEqual(TEXT("新しい文書の検査に誤りが無い"), CountErrors(*this, EvsWorldCheck::Run(After, PlanAfter), TEXT("S6 の検査")), 0);

	// 反映される（増分の反映の中心へ渡す）。
	ApplyDocIncrementally(*this, S, After, TEXT("S6 の反映"));
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// S7：「外周を足す」で 8064 にする（生成コアのみ）。
// ---------------------------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScnS07Test, "EvsGpu.Editor.Scenario.S07", EvsScnTest::TestFlags)
bool FEvsScnS07Test::RunTest(const FString& Parameters)
{
	using namespace EvsScnTest;
	FEvsWorldDoc Orig;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("T1 を読める"), EvsWorldDocIO::Load(UEvsWorldEditorSubsystem::GetWorldDirectory(TEXT("T1")), Orig, Errors)))
	{
		return false;
	}
	FEvsWorldDoc Expanded = Orig;
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("外周を足して 8064 にできる（%s）"), *Error), EvsWorldScale::ExpandBorder(Expanded, 8064, Error)))
	{
		return false;
	}
	TestEqual(TEXT("広さが 8064 になる"), Expanded.World.SizeM, 8064);
	const FEvsGenPlan Plan0 = EvsWorldGen::BuildPlan(Orig);
	const FEvsGenPlan Plan1 = EvsWorldGen::BuildPlan(Expanded);

	// 旧範囲の高さが一致（03「マップを広げる」：旧範囲の Base は完全に同じ値）：基本地形を旧範囲の 32m 格子で比べる。
	const FEvsTerrainSampler Base0 = Orig.MakeTerrainSampler();
	const FEvsTerrainSampler Base1 = Expanded.MakeTerrainSampler();
	const FEvsGenTerrain Final0(Base0, Plan0);
	const FEvsGenTerrain Final1(Base1, Plan1);
	const double Half = Orig.World.SizeM * 0.5;
	double WorstBase = 0.0;
	double WorstFinal = 0.0;
	int32 Points = 0;
	for (double X = -Half + 16.0; X < Half; X += 32.0)
	{
		for (double Y = -Half + 16.0; Y < Half; Y += 32.0)
		{
			WorstBase = FMath::Max(WorstBase, FMath::Abs(Base0.BaseHeight(X, Y) - Base1.BaseHeight(X, Y)));
			WorstFinal = FMath::Max(WorstFinal, FMath::Abs(Final0.HeightM(X, Y) - Final1.HeightM(X, Y)));
			++Points;
		}
	}
	TestTrue(FString::Printf(TEXT("旧範囲の基本地形の高さが一致する（最大の差 %.6fm、%d 点）"), WorstBase, Points), Points > 1000 && WorstBase <= 1.0e-6);
	// 最終の高さ（川・町・街道を含む）は一致を求めない：外周を足すと川の端を延ばし（DEC-129）、街道も引き直す（03「マップを広げる」）。記録だけ。
	AddInfo(FString::Printf(TEXT("旧範囲の最終の高さの差（参考。川の延長と街道の引き直しで変わりうる）：最大 %.4fm"), WorstFinal));

	// 町・建物が不変。
	TestEqual(TEXT("町の数が同じ"), Expanded.Towns.Num(), Orig.Towns.Num());
	for (const FEvsTownDef& Town : Orig.Towns)
	{
		const FEvsTownDef* Other = Expanded.FindTown(Town.Id);
		TestTrue(FString::Printf(TEXT("町 %s の中心・半径・形式が同じ"), *Town.Id), Other && Other->Center.Equals(Town.Center, 1.0e-6) && Other->RadiusM == Town.RadiusM && Other->Layout == Town.Layout);
		TestTrue(FString::Printf(TEXT("町 %s の建物の位置が同じ"), *Town.Id), WorldSigs(Plan0, Town.Id) == WorldSigs(Plan1, Town.Id) && WorldSigs(Plan0, Town.Id).Num() > 0);
	}
	const TMap<FString, FString> Parts0 = EvsWorldGen::PlanHashParts(Plan0);
	const TMap<FString, FString> Parts1 = EvsWorldGen::PlanHashParts(Plan1);
	for (const FEvsTownDef& Town : Orig.Towns)
	{
		TestTrue(FString::Printf(TEXT("町 %s の部分ハッシュ（ならし・街路・建物）が同じ"), *Town.Id), PartSame(Parts0, Parts1, TEXT("town:") + Town.Id));
	}

	// すべての検査が合格。
	TArray<FString> DocErrors;
	TestTrue(FString::Printf(TEXT("広げた文書の制約（CHK-01・02）に合格する（%s）"), *FString::Join(DocErrors, TEXT(" / "))), EvsWorldDocOps::Validate(Expanded, DocErrors));
	TestEqual(TEXT("広げた文書の検査に誤りが無い"), CountErrors(*this, EvsWorldCheck::Run(Expanded, Plan1), TEXT("S7 の検査")), 0);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// S8：「間隔を広げる」で 2 倍（8064）と 4 倍（16128）にする（生成コアのみ）。
// ---------------------------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScnS08Test, "EvsGpu.Editor.Scenario.S08", EvsScnTest::TestFlags)
bool FEvsScnS08Test::RunTest(const FString& Parameters)
{
	using namespace EvsScnTest;
	FEvsWorldDoc Orig;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("T1 を読める"), EvsWorldDocIO::Load(UEvsWorldEditorSubsystem::GetWorldDirectory(TEXT("T1")), Orig, Errors)))
	{
		return false;
	}
	const FEvsWorldDoc OrigCompleted = CompletedCopy(Orig);
	for (const int32 Factor : { 2, 4 })
	{
		const FString Label = FString::Printf(TEXT("%d 倍"), Factor);
		FEvsWorldDoc Expanded = Orig;
		FString Error;
		if (!TestTrue(FString::Printf(TEXT("%s：間隔を広げられる（%s）"), *Label, *Error), EvsWorldScale::ExpandSpacing(Expanded, Factor, Error)))
		{
			continue;
		}
		TestEqual(*FString::Printf(TEXT("%s：広さが %d になる"), *Label, 4032 * Factor), Expanded.World.SizeM, 4032 * Factor);
		const FEvsWorldDoc ExpandedCompleted = CompletedCopy(Expanded);
		const FEvsGenPlan Plan0 = EvsWorldGen::BuildPlan(Orig);
		const FEvsGenPlan Plan1 = EvsWorldGen::BuildPlan(Expanded);

		// 町の半径・街路・建物の町座標が不変。
		for (const FEvsTownDef& Town : OrigCompleted.Towns)
		{
			const FEvsTownDef* Other = ExpandedCompleted.FindTown(Town.Id);
			if (!TestNotNull(*FString::Printf(TEXT("%s：町 %s がある"), *Label, *Town.Id), Other))
			{
				continue;
			}
			TestEqual(*FString::Printf(TEXT("%s：町 %s の半径が同じ"), *Label, *Town.Id), Other->RadiusM, Town.RadiusM);
			TestTrue(FString::Printf(TEXT("%s：町 %s の街路（町座標）が同じ（%d 本）"), *Label, *Town.Id, Town.Streets.Num()), StreetSigs(Town) == StreetSigs(*Other));
			TestTrue(FString::Printf(TEXT("%s：町 %s の建物の町座標が同じ"), *Label, *Town.Id), LocalSigs(Plan0, *Orig.FindTown(Town.Id)) == LocalSigs(Plan1, *Expanded.FindTown(Town.Id)));
		}
		// 町どうしの距離が k 倍。
		for (int32 I = 0; I < Orig.Towns.Num(); ++I)
		{
			for (int32 J = I + 1; J < Orig.Towns.Num(); ++J)
			{
				const double D0 = FVector2D::Distance(Orig.Towns[I].Center, Orig.Towns[J].Center);
				const double D1 = FVector2D::Distance(Expanded.Towns[I].Center, Expanded.Towns[J].Center);
				TestTrue(FString::Printf(TEXT("%s：町 %s と %s の距離が %d 倍（%.2f → %.2f）"), *Label, *Orig.Towns[I].Id, *Orig.Towns[J].Id, Factor, D0, D1), FMath::IsNearlyEqual(D1, D0 * Factor, 0.01));
			}
		}
		// すべての検査が合格。
		TArray<FString> DocErrors;
		TestTrue(FString::Printf(TEXT("%s：文書の制約（CHK-01・02）に合格する（%s）"), *Label, *FString::Join(DocErrors, TEXT(" / "))), EvsWorldDocOps::Validate(Expanded, DocErrors));
		TestEqual(*FString::Printf(TEXT("%s：検査に誤りが無い"), *Label), CountErrors(*this, EvsWorldCheck::Run(Expanded, Plan1), *FString::Printf(TEXT("S8（%s）の検査"), *Label)), 0);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// S9：S3 の後に Ctrl+Z（Undo）→ S1 の状態と一致。続けて Ctrl+Y（Redo）→ S3 の後の状態と一致。
// ---------------------------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScnS09Test, "EvsGpu.Editor.Scenario.S09", EvsScnTest::TestFlags)
bool FEvsScnS09Test::RunTest(const FString& Parameters)
{
	using namespace EvsScnTest;
	FScn S;
	if (!S.Open(*this, false))
	{
		return false;
	}
	// S1 の状態：全再生成した後。
	const FEvsApplyResult Full = S.Subsystem->RegenerateAll();
	if (!TestTrue(FString::Printf(TEXT("全再生成できる（%s）"), *Full.Error), Full.bOk))
	{
		return false;
	}
	FSnap Snap1;
	TestTrue(TEXT("S1 の状態を控えられる"), S.Capture(Snap1));

	// S3：町 C を動かして反映する。
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("S3：町 C を動かせる（%s）"), *Error), MoveTownCForS3(S, Error)))
	{
		return false;
	}
	const FEvsApplyResult R3 = S.Subsystem->ApplyToLevel();
	TestTrue(FString::Printf(TEXT("S3：反映できる（%s）"), *R3.Error), R3.bOk && R3.PostIssues.Num() == 0);
	FSnap Snap3;
	TestTrue(TEXT("S3 の後の状態を控えられる"), S.Capture(Snap3));
	TestTrue(TEXT("S3 の後は S1 と違う（計画ハッシュ）"), Snap3.PlanHash != Snap1.PlanHash);

	// Ctrl+Z：S1 と一致。
	TestTrue(TEXT("取り消せる"), S.Subsystem->CanUndo());
	FString UndoError;
	TestTrue(FString::Printf(TEXT("Ctrl+Z（取り消し）ができる（%s）"), *UndoError), S.Subsystem->Undo(UndoError));
	const FEvsApplyResult RUndo = S.Subsystem->ApplyToLevel();
	TestTrue(FString::Printf(TEXT("取り消した後に反映できる（%s）"), *RUndo.Error), RUndo.bOk);
	TestEqual(*FString::Printf(TEXT("取り消した後の反映の後の検査に誤りが無い（%s）"), RUndo.PostIssues.Num() > 0 ? *RUndo.PostIssues[0].ToString() : TEXT("")), RUndo.PostIssues.Num(), 0);
	FSnap SnapUndo;
	S.Capture(SnapUndo);
	CompareSnaps(*this, TEXT("Ctrl+Z の後と S1"), Snap1, SnapUndo);

	// Ctrl+Y：S3 の後の状態と一致。
	TestTrue(TEXT("やり直せる"), S.Subsystem->CanRedo());
	FString RedoError;
	TestTrue(FString::Printf(TEXT("Ctrl+Y（やり直し）ができる（%s）"), *RedoError), S.Subsystem->Redo(RedoError));
	const FEvsApplyResult RRedo = S.Subsystem->ApplyToLevel();
	TestTrue(FString::Printf(TEXT("やり直した後に反映できる（%s）"), *RRedo.Error), RRedo.bOk);
	TestEqual(*FString::Printf(TEXT("やり直した後の反映の後の検査に誤りが無い（%s）"), RRedo.PostIssues.Num() > 0 ? *RRedo.PostIssues[0].ToString() : TEXT("")), RRedo.PostIssues.Num(), 0);
	FSnap SnapRedo;
	S.Capture(SnapRedo);
	CompareSnaps(*this, TEXT("Ctrl+Y の後と S3 の後"), Snap3, SnapRedo);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// S10：S3 の後に保存し、エディターを起動し直して開く。続けて全再生成する。
// 「起動し直し」は、世界を閉じ、空のマップにして、保存したレベルを読み直し、世界を開き直すことで代える。
// T1 の写し（TSCEN）で行い、最後に世界のフォルダーとレベルのファイルを消す。
// ---------------------------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScnS10Test, "EvsGpu.Editor.Scenario.S10", EvsScnTest::TestFlags)
bool FEvsScnS10Test::RunTest(const FString& Parameters)
{
	using namespace EvsScnTest;
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
		return false;
	}
	const FString WorldId = TEXT("TSCEN");
	const FString WorldDir = UEvsWorldEditorSubsystem::GetWorldDirectory(WorldId);
	const FString LevelPath = UEvsWorldEditorSubsystem::GetWorldLevelPath(WorldId);
	const FString MapFile = FPackageName::LongPackageNameToFilename(LevelPath, FPackageName::GetMapPackageExtension());
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("サブシステム"), Subsystem) || !UEditorLoadingAndSavingUtils::NewBlankMap(false))
	{
		return false;
	}
	Subsystem->CloseWorld();
	auto CleanUp = [&]()
	{
		Subsystem->ClearGenerated();
		Subsystem->CloseWorld();
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		IFileManager::Get().DeleteDirectory(*WorldDir, false, true);
		IFileManager::Get().Delete(*MapFile, false, true, true);
	};
	CleanUp();
	ON_SCOPE_EXIT { CleanUp(); };

	// T1 を写して開き、反映して、レベルを写しの名前で保存する。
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
	UWorld* World = GEditor->GetEditorWorldContext().World();
	const FEvsApplyResult First = Subsystem->ApplyToLevel();
	if (!TestTrue(FString::Printf(TEXT("最初の反映ができる（%s）"), *First.Error), First.bOk) || !TestTrue(TEXT("レベルを写しの名前で保存できる"), UEditorLoadingAndSavingUtils::SaveMap(World, LevelPath)))
	{
		return false;
	}

	// S3：町 C を動かして反映し、保存する（意味データとレベルを一緒に）。
	const FString TownC = Subsystem->GetDoc().Towns.Last().Id;
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("S3：町 C を動かせる（%s）"), *Error), Subsystem->MoveTown(TownC, FVector2D(-900.0, -700.0), Error)))
	{
		return false;
	}
	const FEvsApplyResult R3 = Subsystem->ApplyToLevel();
	TestTrue(FString::Printf(TEXT("S3：反映できる（%s）"), *R3.Error), R3.bOk && R3.PostIssues.Num() == 0);
	const FString HashAfterS3 = PlanHashOf(Subsystem->GetDoc());
	TestEqual(TEXT("S3 の後：レベルの反映済みの計画ハッシュが文書と一致する"), EvsWorldApplier::AppliedPlanHash(World), HashAfterS3);
	TArray<FString> SaveErrors;
	TestTrue(FString::Printf(TEXT("保存できる（%s）"), *FString::Join(SaveErrors, TEXT(" / "))), Subsystem->SaveWorld(SaveErrors) && !Subsystem->IsDirty());

	// 起動し直しの代わり：世界を閉じ、空のマップにして、保存したレベルを読み直し、世界を開き直す。
	Subsystem->CloseWorld();
	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	UWorld* Reloaded = UEditorLoadingAndSavingUtils::LoadMap(LevelPath);
	TArray<FString> Errors;
	if (!TestNotNull(TEXT("保存したレベルを開ける"), Reloaded) || !TestTrue(TEXT("保存した世界を開ける"), Subsystem->OpenWorld(WorldId, Errors)))
	{
		return false;
	}
	TestEqual(TEXT("開き直した直後：文書の計画ハッシュが S3 の後と一致する"), PlanHashOf(Subsystem->GetDoc()), HashAfterS3);
	TestEqual(TEXT("開き直した直後：レベルの反映済みの計画ハッシュが S3 の後と一致する"), EvsWorldApplier::AppliedPlanHash(Reloaded), HashAfterS3);
	FString Applied, Current;
	TestTrue(TEXT("開き直した直後：レベルの状態が「最新」（古くない）"), Subsystem->GetLevelState(Applied, Current) == UEvsWorldEditorSubsystem::ELevelState::UpToDate);
	{
		// 専用タブの「開く」：「生成物が古い」と出ない。
		TSharedRef<SEvsWorldPanel> Panel = SNew(SEvsWorldPanel);
		Panel->SetWorldIdText(WorldId);
		Panel->ClickOpen();
		const FString Status = Panel->GetStatusText();
		AddInfo(FString::Printf(TEXT("S10：専用タブの「開く」の状態の文：%s"), *Status));
		TestTrue(TEXT("専用タブで開くと、「生成物が古い」と出ない"), !Status.Contains(TEXT("生成物が古い")) && !Status.IsEmpty());
	}

	// 続けて全再生成する：計画ハッシュが S3 の後と一致する。
	const FEvsApplyResult Full = Subsystem->RegenerateAll();
	TestTrue(FString::Printf(TEXT("全再生成できる（%s）"), *Full.Error), Full.bOk);
	TestEqual(TEXT("全再生成の後：計画ハッシュが S3 の後と一致する"), Full.PlanHash, HashAfterS3);
	TestEqual(TEXT("全再生成の後：文書の計画ハッシュが S3 の後と一致する"), PlanHashOf(Subsystem->GetDoc()), HashAfterS3);
	TestEqual(TEXT("全再生成の後：レベルの反映済みの計画ハッシュが S3 の後と一致する"), EvsWorldApplier::AppliedPlanHash(Reloaded), HashAfterS3);
	TestTrue(TEXT("全再生成の後も「生成物が古い」にならない"), Subsystem->GetLevelState(Applied, Current) == UEvsWorldEditorSubsystem::ELevelState::UpToDate);
	TestEqual(*FString::Printf(TEXT("全再生成の後の検査に誤りが無い（%s）"), Full.PostIssues.Num() > 0 ? *Full.PostIssues[0].ToString() : TEXT("")), Full.PostIssues.Num(), 0);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// S11：通行検査を実行する（全行程）→ PAS-1・2・3・5 に合格。
// ---------------------------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScnS11Test, "EvsGpu.Editor.Scenario.S11", EvsScnTest::TestFlags)
bool FEvsScnS11Test::RunTest(const FString& Parameters)
{
	return EvsScnTest::StartPassage(*this, [](FAutomationTestBase& Test, const FEvsPassageReport& Report)
	{
		if (!Test.TestTrue(FString::Printf(TEXT("通行検査（全行程）を実行できる（%s）"), *Report.Error), Report.bRan))
		{
			return;
		}
		Test.TestFalse(TEXT("全行程である（短い版ではない）"), Report.bShort);
		Test.TestTrue(TEXT("PAS-1：全員が自分の目的地に着く"), Report.Pas1);
		Test.TestTrue(TEXT("PAS-2：誰も 15 秒を超えて止まらない"), Report.Pas2);
		Test.TestTrue(TEXT("PAS-3：最後の人が上限の時間までに着く"), Report.Pas3);
		Test.TestTrue(TEXT("PAS-5：Mass の誤り・警告が出ない"), Report.Pas5);
		Test.TestTrue(TEXT("通行検査が合格（Passed）"), Report.Passed());
	});
}

// ---------------------------------------------------------------------------------------------------------------------
// S12：町 B の形式を grid → organic に変える。
// 「町の設定を変える」の入口はサブシステムに無いので、S6 と同じく EvsWorldEdit::SetTown の結果を増分の反映へ渡す。
// ---------------------------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScnS12Test, "EvsGpu.Editor.Scenario.S12", EvsScnTest::TestFlags)
bool FEvsScnS12Test::RunTest(const FString& Parameters)
{
	using namespace EvsScnTest;
	FScn S;
	if (!S.Open(*this, true))
	{
		return false;
	}
	const FEvsWorldDoc CompletedBefore = CompletedCopy(S.Doc());
	const FEvsGenPlan PlanBefore = EvsWorldGen::BuildPlan(S.Doc());
	const TMap<FString, FString> PartsBefore = EvsWorldGen::PlanHashParts(PlanBefore);
	TestTrue(TEXT("変える前：町 B は碁盤の目型（grid）"), S.Town(S.TownB)->Layout == EEvsTownLayout::Grid);
	const int32 BuildingsBefore = WorldSigs(PlanBefore, S.TownB).Num();

	FEvsWorldDoc After = S.Doc();
	EvsWorldEdit::FTownSettings Settings;
	Settings.Layout = EEvsTownLayout::Organic;
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("町 B の形式を変えられる（%s）"), *Error), EvsWorldEdit::SetTown(After, S.TownB, Settings, Error)))
	{
		return false;
	}
	TestTrue(TEXT("町 B が広場中心型（organic）になる"), After.FindTown(S.TownB)->Layout == EEvsTownLayout::Organic);
	const FEvsGenPlan PlanAfter = EvsWorldGen::BuildPlan(After);
	const TMap<FString, FString> PartsAfter = EvsWorldGen::PlanHashParts(PlanAfter);

	// 町 B が作り直される（街路が変わる。建物の数は保たれる）。町 A・町 C の部分ハッシュは不変。
	TestFalse(TEXT("町 B の部分ハッシュが変わる（作り直される）"), PartSame(PartsBefore, PartsAfter, TEXT("town:") + S.TownB));
	TestTrue(TEXT("町 B の街路が作り直される（街路の印が変わる）"), StreetSigs(*CompletedBefore.FindTown(S.TownB)) != StreetSigs(*After.FindTown(S.TownB)));
	TestEqual(TEXT("町 B の建物の数は保たれる"), WorldSigs(PlanAfter, S.TownB).Num(), BuildingsBefore);
	TestTrue(TEXT("町 A の部分ハッシュが不変"), PartSame(PartsBefore, PartsAfter, TEXT("town:") + S.TownA));
	TestTrue(TEXT("町 C の部分ハッシュが不変"), PartSame(PartsBefore, PartsAfter, TEXT("town:") + S.TownC));
	TestEqual(TEXT("新しい文書の検査に誤りが無い"), CountErrors(*this, EvsWorldCheck::Run(After, PlanAfter), TEXT("S12 の検査")), 0);

	ApplyDocIncrementally(*this, S, After, TEXT("S12 の反映"));
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// S13：川の 3 番目の制御点を (0, -150) → (0, 200) へ動かす。続けて、町 A に重なる位置へ動かすと不合格（CHK-03）で何も変わらない。
// 川の制御点を動かす入口は取っ手（サブシステムの FindHandle・ProcessMovedHandles）で行う。
// ---------------------------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScnS13Test, "EvsGpu.Editor.Scenario.S13", EvsScnTest::TestFlags)
bool FEvsScnS13Test::RunTest(const FString& Parameters)
{
	using namespace EvsScnTest;
	FScn S;
	if (!S.Open(*this, true))
	{
		return false;
	}
	FString LastMessage;
	bool bLastOk = false;
	const FDelegateHandle EditHandle = S.Subsystem->OnHandleEdit.AddLambda([&](bool bOk, const FString& Message) { bLastOk = bOk; LastMessage = Message; });
	ON_SCOPE_EXIT { S.Subsystem->OnHandleEdit.Remove(EditHandle); };
	TestTrue(TEXT("川の 3 番目の制御点は (0, -150)"), S.Doc().Sketch.Rivers[0].Points.IsValidIndex(2) && S.Doc().Sketch.Rivers[0].Points[2].Equals(FVector2D(0.0, -150.0), 0.01));
	const FEvsGenPlan PlanBefore = EvsWorldGen::BuildPlan(S.Doc());
	TestTrue(TEXT("動かす前：橋がある"), PlanBefore.Bridges.Num() > 0);

	AEvsHandleActor* Handle = S.Subsystem->FindHandle(S.River, 2);
	if (!TestNotNull(TEXT("川の 3 番目の制御点の取っ手がある"), Handle))
	{
		return false;
	}
	const double T0 = Now();
	MoveAndRelease(S.Subsystem, Handle, FVector(0.0, 200.0 * 100.0, Handle->GetActorLocation().Z));
	AddInfo(FString::Printf(TEXT("S13：取っ手の操作から反映まで %.2f 秒：%s"), Now() - T0, *LastMessage));
	TestTrue(FString::Printf(TEXT("反映される：%s"), *LastMessage), bLastOk && LastMessage.Contains(TEXT("反映しました")));
	TestTrue(TEXT("川の 3 番目の制御点が (0, 200) になる"), S.Doc().Sketch.Rivers[0].Points[2].Equals(FVector2D(0.0, 200.0), 0.01));
	TestEqual(*FString::Printf(TEXT("反映の後の検査に誤りが無い（%s）"), S.Subsystem->GetLastApply().PostIssues.Num() > 0 ? *S.Subsystem->GetLastApply().PostIssues[0].ToString() : TEXT("")), S.Subsystem->GetLastApply().PostIssues.Num(), 0);
	TestEqual(TEXT("レベルの反映済みの計画ハッシュが、文書と一致する"), EvsWorldApplier::AppliedPlanHash(S.World), PlanHashOf(S.Doc()));

	// 橋の位置が川に追従する：橋の中点が、新しい川の中心線から 幅/2 + 点の間隔/2 以内にあり、少なくとも 1 つの橋が動く。
	const FEvsGenPlan PlanAfter = EvsWorldGen::BuildPlan(S.Doc());
	TestEqual(TEXT("橋の数が変わらない"), PlanAfter.Bridges.Num(), PlanBefore.Bridges.Num());
	const FEvsGenRiver* RiverAfter = PlanAfter.Rivers.FindByPredicate([&S](const FEvsGenRiver& R) { return R.RiverId == S.River; });
	if (TestNotNull(TEXT("計画に川がある"), RiverAfter))
	{
		int32 Moved = 0;
		for (const FEvsGenBridge& Bridge : PlanAfter.Bridges)
		{
			const FVector2D Mid = (Bridge.StartM + Bridge.EndM) * 0.5;
			double Nearest = TNumericLimits<double>::Max();
			for (const FVector2D& P : RiverAfter->PointsM)
			{
				Nearest = FMath::Min(Nearest, FVector2D::Distance(P, Mid));
			}
			TestTrue(FString::Printf(TEXT("橋 %s の中点が、新しい川の中心線の上にある（%.1fm）"), *Bridge.Id, Nearest), Nearest <= RiverAfter->WidthM * 0.5 + EvsWorldGen::RiverSpacingM * 0.5);
			const FEvsGenBridge* Old = PlanBefore.Bridges.FindByPredicate([&Bridge](const FEvsGenBridge& B) { return B.ConnectionId == Bridge.ConnectionId && B.RiverId == Bridge.RiverId; });
			Moved += (Old && FVector2D::Distance((Old->StartM + Old->EndM) * 0.5, Mid) > 1.0) ? 1 : 0;
		}
		TestTrue(FString::Printf(TEXT("川を動かしたので、橋の位置も動く（%d 本）"), Moved), Moved > 0);
	}

	// 続けて、町 A に重なる位置へ動かすと不合格（CHK-03）。何も変わらない。
	FSnap Before;
	TestTrue(TEXT("文書を控えられる"), S.Capture(Before));
	const int32 UndoBefore = S.Subsystem->GetUndoCount();
	const FVector2D CenterA = S.Town(S.TownA)->Center;
	Handle = S.Subsystem->FindHandle(S.River, 2);
	if (!TestNotNull(TEXT("反映の後も、川の取っ手がある"), Handle))
	{
		return false;
	}
	MoveAndRelease(S.Subsystem, Handle, FVector(CenterA.X * 100.0, CenterA.Y * 100.0, Handle->GetActorLocation().Z));
	TestTrue(FString::Printf(TEXT("町 A に重なる位置へは動かせない旨が出る（CHK-03）：%s"), *LastMessage), !bLastOk && LastMessage.Contains(TEXT("動かせません")) && LastMessage.Contains(TEXT("CHK-03")));
	TestTrue(TEXT("検査の一覧に、町 A の CHK-03 の誤りが残る"), HasErrorOf(S.Subsystem->GetLastCheck().Issues, TEXT("CHK-03"), S.TownA));
	TestEqual(TEXT("取り消しの積みは増えない"), S.Subsystem->GetUndoCount(), UndoBefore);
	TestTrue(TEXT("川の制御点は (0, 200) のまま"), S.Doc().Sketch.Rivers[0].Points[2].Equals(FVector2D(0.0, 200.0), 0.01));
	const AEvsHandleActor* Back = S.Subsystem->FindHandle(S.River, 2);
	TestTrue(TEXT("取っ手が元の位置（0, 200）へ戻る"), Back && FVector2D(Back->GetActorLocation().X, Back->GetActorLocation().Y).Equals(FVector2D(0.0, 200.0 * 100.0), 1.0));
	FSnap After;
	S.Capture(After);
	CompareSnaps(*this, TEXT("断られた後"), Before, After);
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// S14：町 C を北へ 30m だけ動かす。続けて、町 C を町 A の反対側へ大きく動かす（方位の差が 45 度を超える位置）。
// ---------------------------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsScnS14Test, "EvsGpu.Editor.Scenario.S14", EvsScnTest::TestFlags)
bool FEvsScnS14Test::RunTest(const FString& Parameters)
{
	using namespace EvsScnTest;
	FScn S;
	if (!S.Open(*this, true))
	{
		return false;
	}
	const FEvsWorldDoc DocStart = S.Doc();
	const FEvsGenPlan PlanStart = EvsWorldGen::BuildPlan(DocStart);
	const TMap<FString, FString> PartsStart = EvsWorldGen::PlanHashParts(PlanStart);
	const FVector2D CenterA = S.Town(S.TownA)->Center;
	const FVector2D CenterC0 = S.Town(S.TownC)->Center;

	// (1) 北（+X）へ 30m だけ。
	const double T0 = Now();
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("町 C を北へ 30m 動かせる（%s）"), *Error), S.Subsystem->MoveTown(S.TownC, CenterC0 + FVector2D(30.0, 0.0), Error)))
	{
		return false;
	}
	const FEvsApplyResult R1 = S.Subsystem->ApplyToLevel();
	AddInfo(FString::Printf(TEXT("S14（30m）：%s、世界の %.1f%%、実時間 %.2f 秒"), R1.bIncremental ? TEXT("増分") : TEXT("全部"), R1.DirtyFraction * 100.0, Now() - T0));
	TestTrue(FString::Printf(TEXT("30m 動かすと反映される（%s）"), *R1.Error), R1.bOk);
	TestEqual(*FString::Printf(TEXT("反映の後の検査に誤りが無い（%s）"), R1.PostIssues.Num() > 0 ? *R1.PostIssues[0].ToString() : TEXT("")), R1.PostIssues.Num(), 0);
	const FEvsGenPlan Plan1 = EvsWorldGen::BuildPlan(S.Doc());
	const TMap<FString, FString> Parts1 = EvsWorldGen::PlanHashParts(Plan1);
	TestTrue(TEXT("30m：町 A の街路と建物の部分ハッシュが不変"), PartSame(PartsStart, Parts1, TEXT("town:") + S.TownA));
	TestTrue(TEXT("30m：町 B の街路と建物の部分ハッシュが不変"), PartSame(PartsStart, Parts1, TEXT("town:") + S.TownB));
	TestTrue(TEXT("30m：街道 A–B の部分ハッシュが不変"), PartSame(PartsStart, Parts1, TEXT("highway:") + S.ConAB));
	const FEvsWorldDoc DocAfter30 = S.Doc();	// 補完した文書（門と街路が書かれている）
	{
		// 門を付け直さない：町 A・町 B の門の向き（文書）が、動かす前と同じ。
		const FEvsWorldDoc StartCompleted = CompletedCopy(DocStart);
		for (const FString& TownId : { S.TownA, S.TownB })
		{
			bool bSame = StartCompleted.FindTown(TownId)->Gates.Num() == DocAfter30.FindTown(TownId)->Gates.Num();
			for (const FEvsGateDef& Gate : StartCompleted.FindTown(TownId)->Gates)
			{
				const FEvsGateDef* Other = DocAfter30.FindTown(TownId)->Gates.FindByPredicate([&Gate](const FEvsGateDef& G) { return G.ConnectionId == Gate.ConnectionId; });
				bSame = bSame && Other && FMath::IsNearlyEqual(Other->AngleDeg, Gate.AngleDeg, 0.01);
			}
			TestTrue(FString::Printf(TEXT("30m：町 %s の門を付け直さない（向きが同じ）"), *TownId), bSame);
		}
	}

	// (2) 町 C を町 A の反対側へ大きく動かす。A から見た方位が、動かす前から 45 度を超えて変わる位置のうち、合格する最初のもの。
	auto BearingFromA = [&CenterA](const FVector2D& P) { return FMath::RadiansToDegrees(FMath::Atan2(P.Y - CenterA.Y, P.X - CenterA.X)); };
	const FVector2D CenterC1 = S.Town(S.TownC)->Center;
	const double BearingBefore = BearingFromA(CenterC1);
	const double AnglesDeg[] = { -90.0, 0.0, -45.0, -135.0, 135.0, 45.0, 90.0 };
	const double Distances[] = { 800.0, 600.0, 1000.0 };
	FVector2D Target = FVector2D::ZeroVector;
	bool bMoved = false;
	FString LastError;
	for (const double Distance : Distances)
	{
		for (const double AngleDeg : AnglesDeg)
		{
			const double Rad = FMath::DegreesToRadians(AngleDeg);
			const FVector2D Candidate = CenterA + FVector2D(FMath::Cos(Rad), FMath::Sin(Rad)) * Distance;
			if (bMoved || FMath::Abs(FMath::FindDeltaAngleDegrees(BearingBefore, BearingFromA(Candidate))) <= 45.0)
			{
				continue;
			}
			if (S.Subsystem->MoveTown(S.TownC, Candidate, LastError))
			{
				bMoved = true;
				Target = Candidate;
			}
		}
	}
	if (!TestTrue(FString::Printf(TEXT("町 C を、A から見た方位が 45 度を超えて変わる位置へ動かせる（最後の断り：%s）"), *LastError), bMoved))
	{
		return false;
	}
	const double BearingAfter = BearingFromA(Target);
	AddInfo(FString::Printf(TEXT("S14（大きく）：町 C を X=%.1f, Y=%.1f へ。A から見た方位 %.1f 度 → %.1f 度（差 %.1f 度）"), Target.X, Target.Y, BearingBefore, BearingAfter, FMath::Abs(FMath::FindDeltaAngleDegrees(BearingBefore, BearingAfter))));
	TestFalse(TEXT("動かした後の検査に誤りが無い"), S.Subsystem->GetLastCheck().HasError());
	const FEvsApplyResult R2 = S.Subsystem->ApplyToLevel();
	TestTrue(FString::Printf(TEXT("大きく動かすと反映される（%s）"), *R2.Error), R2.bOk);
	TestEqual(*FString::Printf(TEXT("反映の後の検査に誤りが無い（%s）"), R2.PostIssues.Num() > 0 ? *R2.PostIssues[0].ToString() : TEXT("")), R2.PostIssues.Num(), 0);
	TestEqual(TEXT("レベルの反映済みの計画ハッシュが、文書と一致する"), EvsWorldApplier::AppliedPlanHash(S.World), PlanHashOf(S.Doc()));

	// 町 A の該当する門（A–C）と主街路だけが付け直される。A–B の門と、主街路以外の街路は変わらない。町 B の部分ハッシュは不変。
	const FEvsGenPlan Plan2 = EvsWorldGen::BuildPlan(S.Doc());
	const TMap<FString, FString> Parts2 = EvsWorldGen::PlanHashParts(Plan2);
	TestTrue(TEXT("大きく動かしても、町 B の部分ハッシュが不変"), PartSame(Parts1, Parts2, TEXT("town:") + S.TownB));
	TestTrue(TEXT("大きく動かしても、街道 A–B の部分ハッシュが不変"), PartSame(Parts1, Parts2, TEXT("highway:") + S.ConAB));
	TestFalse(TEXT("町 A の部分ハッシュが変わる（門と主街路が付け直される）"), PartSame(Parts1, Parts2, TEXT("town:") + S.TownA));
	const FEvsTownDef& TownABefore = *DocAfter30.FindTown(S.TownA);
	const FEvsTownDef& TownAAfter = *S.Town(S.TownA);
	const FEvsGateDef* GateAcBefore = TownABefore.Gates.FindByPredicate([&S](const FEvsGateDef& G) { return G.ConnectionId == S.ConAC; });
	const FEvsGateDef* GateAcAfter = TownAAfter.Gates.FindByPredicate([&S](const FEvsGateDef& G) { return G.ConnectionId == S.ConAC; });
	const FEvsGateDef* GateAbBefore = TownABefore.Gates.FindByPredicate([&S](const FEvsGateDef& G) { return G.ConnectionId == S.ConAB; });
	const FEvsGateDef* GateAbAfter = TownAAfter.Gates.FindByPredicate([&S](const FEvsGateDef& G) { return G.ConnectionId == S.ConAB; });
	if (TestTrue(TEXT("町 A に A–C・A–B の門がある"), GateAcBefore && GateAcAfter && GateAbBefore && GateAbAfter))
	{
		TestTrue(FString::Printf(TEXT("町 A の A–C の門が付け直される（向き %.1f → %.1f 度）"), GateAcBefore->AngleDeg, GateAcAfter->AngleDeg), FMath::Abs(FMath::FindDeltaAngleDegrees(GateAcBefore->AngleDeg, GateAcAfter->AngleDeg)) > 1.0);
		TestTrue(TEXT("町 A の A–B の門は付け直されない"), FMath::Abs(FMath::FindDeltaAngleDegrees(GateAbBefore->AngleDeg, GateAbAfter->AngleDeg)) <= 0.01);
	}
	{
		// 変わった街路（前後で印が合わないもの）は、すべて主街路（main）。
		TArray<FString> SigsBefore = StreetSigs(TownABefore);
		TArray<FString> SigsAfter = StreetSigs(TownAAfter);
		TArray<FString> Changed;
		for (const FString& Sig : TArray<FString>(SigsBefore))
		{
			if (SigsAfter.RemoveSingle(Sig) == 0)
			{
				Changed.Add(Sig);
			}
		}
		Changed.Append(SigsAfter);
		int32 NonMain = 0;
		for (const FString& Sig : Changed)
		{
			NonMain += Sig.StartsWith(TEXT("main|")) ? 0 : 1;
		}
		AddInfo(FString::Printf(TEXT("S14：町 A の街路のうち、変わった印の数 %d（主街路以外 %d）"), Changed.Num(), NonMain));
		for (const FString& Sig : Changed)
		{
			AddInfo(TEXT("S14：変わった街路 ") + Sig.Left(200));
		}
		TestTrue(TEXT("町 A で付け直された街路がある"), Changed.Num() > 0);
		// 方位の差が 45 度を超えた町は、街路と区画（G4）を作り直してよい（利用者の決定。03・04 に合わせた。DEC-142）。主街路以外の数は記録だけ。
		TestTrue(TEXT("付け直された街路に、主街路（main）が入る"), Changed.ContainsByPredicate([](const FString& Sig) { return Sig.StartsWith(TEXT("main|")); }));
	}
	AddInfo(FString::Printf(TEXT("S14：町 A の建物のうち、同じ位置に残った %d / %d 棟（作り直してよい）"),
		WorldSigs(Plan1, S.TownA).FilterByPredicate([&](const FString& X) { return WorldSigs(Plan2, S.TownA).Contains(X); }).Num(), WorldSigs(Plan1, S.TownA).Num()));
	TestEqual(TEXT("検査に誤りが無い"), CountErrors(*this, S.Subsystem->RunCheck().Issues, TEXT("S14 の検査")), 0);
	return true;
}

#endif
