// レベルエディターの専用タブを、人と同じ順番で操作する探索の試験。
// 本物のボタンの処理（SEvsWorldPanel::Click*）を呼び、押すたびに、状態の文・一覧・ビューポートの生成物を確かめる。
// 正本の WorldData/T1 を書き換えないよう、写しの世界 TTEST を作って使い、最後に消す。
// Landscape へ書くので、名前を「EvsGpu.」で始め、Tools/test_gpu.bat で実行する。
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RHIGlobals.h"
#include "EvsWorldActors.h"
#include "EvsWorldApplier.h"
#include "EvsWorldEditorSubsystem.h"
#include "EvsWorldGen.h"
#include "EvsWorldPanel.h"

#if WITH_DEV_AUTOMATION_TESTS

// 町の建物のうち、最後の手置きの建物の ID（補完で置き直された自動の建物も一覧に入るため。DEC-142）。
static FString EvsLastManualId(const FEvsTownDef& Town)
{
	FString Id;
	for (const FEvsBuildingDef& B : Town.Buildings)
	{
		Id = B.Placement != EEvsPlacement::Auto ? B.Id : Id;
	}
	return Id;
}


namespace EvsPanelFlow
{
	const EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	int32 CountBuildings(UWorld* World)
	{
		int32 Count = 0;
		for (TActorIterator<AEvsGeneratedActor> It(World); It; ++It)
		{
			Count += It->Kind == FName(TEXT("Building")) ? 1 : 0;
		}
		return Count;
	}

	const AEvsGeneratedActor* FindActor(UWorld* World, const FString& SemanticId)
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

	int32 QuotaTotal(const FEvsTownDef& Town)
	{
		int32 Total = 0;
		for (const TPair<FString, int32>& Pair : Town.BuildingQuota)
		{
			Total += Pair.Value;
		}
		return Total;
	}

	double DistanceToSegment(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double LengthSq = AB.SizeSquared();
		const double T = LengthSq > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LengthSq, 0.0, 1.0) : 0.0;
		return FVector2D::Distance(P, A + AB * T);
	}

	// 町の計画の建物（自動と手で置いたもの）が重ならず、手で置いた建物が街路にかからないか。問題があれば説明を返す。
	TArray<FString> FindConflicts(const FEvsWorldDoc& Doc, const FString& TownId)
	{
		TArray<FString> Problems;
		const FEvsTownDef* Town = Doc.FindTown(TownId);
		if (!Town)
		{
			return Problems;
		}
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		FEvsTownDef Check = *Town;
		Check.Buildings.Reset();
		for (const FEvsGenBuilding& Building : Plan.Buildings)
		{
			if (Building.TownId != TownId)
			{
				continue;
			}
			FEvsBuildingDef Def;
			Def.Id = Building.Id;
			Def.Type = Building.Type;
			Def.LocalPos = EvsWorldDocOps::WorldToTown(*Town, Building.WorldPosM);
			Def.LocalYawDeg = Building.WorldYawDeg - Town->YawDeg;
			Check.Buildings.Add(Def);
			if (Building.bAuto)
			{
				continue;
			}
			// 手で置いた建物の底面の中心が、街路の帯（幅の半分 + 建物の短い辺の半分）に入っていないか。
			const double HalfShort = 0.5 * FMath::Min(Building.SizeM.X, Building.SizeM.Y);
			for (const FEvsGenStrip& Strip : Plan.Streets)
			{
				if (!Strip.OwnerId.StartsWith(TownId + TEXT("/")))
				{
					continue;
				}
				for (int32 I = 1; I < Strip.PointsM.Num(); ++I)
				{
					if (DistanceToSegment(Building.WorldPosM, Strip.PointsM[I - 1], Strip.PointsM[I]) < Strip.WidthM * 0.5 + HalfShort)
					{
						Problems.Add(FString::Printf(TEXT("%s が街路 %s にかかっている"), *Building.Id, *Strip.OwnerId));
					}
				}
			}
		}
		EvsWorldEdit::CheckTownBuildings(Check, Problems);
		return Problems;
	}

	// 試験世界 T1 を、別の世界ID（TTEST）として写す。
	bool CopyT1(const FString& WorldId)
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsPanelHumanFlowTest, "EvsGpu.Editor.Panel.HumanFlow", EvsPanelFlow::TestFlags)
bool FEvsPanelHumanFlowTest::RunTest(const FString& Parameters)
{
	using namespace EvsPanelFlow;
	if (GUsingNullRHI)
	{
		AddError(TEXT("この試験は GPU が要る。-nullrhi ではなく -RenderOffscreen で実行する（Tools/test_gpu.bat）"));
		return false;
	}
	const FString WorldId = TEXT("TTEST");
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	if (!TestNotNull(TEXT("サブシステムとマップ"), Subsystem) || !World || !TestTrue(TEXT("試験世界を写せる"), CopyT1(WorldId)))
	{
		return false;
	}
	TSharedRef<SEvsWorldPanel> Panel = SNew(SEvsWorldPanel);
	int32 StepNo = 0;
	FString LastStatus = Panel->GetStatusText();
	// 操作のたびに記録し、状態の文が出たかを確かめる。
	auto Step = [&](const TCHAR* What)
	{
		const FString Status = Panel->GetStatusText();
		UE_LOG(LogEvsEditor, Display, TEXT("操作 %02d「%s」→ 状態の文：%s ／ 選択：%s ／ 建物 %d"), ++StepNo, What, *Status, *Panel->GetSelectedId(), CountBuildings(World));
		TestFalse(FString::Printf(TEXT("操作 %02d「%s」：状態の文が出る"), StepNo, What), Status.IsEmpty());
		LastStatus = Status;
		return Status;
	};

	// 1. 開く前に足そうとする。
	Panel->ClickAdd(EEvsBuildingType::House);
	TestTrue(TEXT("開く前に足すと、「開く」を案内する"), Step(TEXT("開く前に民家を足す")).Contains(TEXT("開く")));

	// 2. 開く。
	Panel->SetWorldIdText(WorldId);
	Panel->ClickOpen();
	TestTrue(TEXT("開ける"), Step(TEXT("開く")).Contains(TEXT("開きました")));
	const FString TownId = Subsystem->GetDoc().Towns[0].Id;
	TestEqual(TEXT("開くと最初の町が選ばれる"), Panel->GetSelectedId(), TownId);
	TestEqual(TEXT("一覧に町3つと街道3本"), Panel->GetRowLabels().Num(), 6);
	const int32 BuildingsAtOpen = CountBuildings(World);

	// 3. 民家を足す。
	const int32 QuotaBefore = QuotaTotal(*Subsystem->GetDoc().FindTown(TownId));
	Panel->ClickAdd(EEvsBuildingType::House);
	Step(TEXT("民家を足す"));
	const FEvsTownDef* Town = Subsystem->GetDoc().FindTown(TownId);
	const FString NewId = Town ? EvsLastManualId(*Town) : FString();	// 補完で置き直された自動の建物も一覧に入るので、最後の手置きの建物（DEC-142）
	TestEqual(TEXT("足すと、町の建物の数が1つ増える"), QuotaTotal(*Town), QuotaBefore + 1);
	TestEqual(TEXT("足すと、ビューポートの建物が1つ増える"), CountBuildings(World), BuildingsAtOpen + 1);
	TestNotNull(TEXT("足した建物がビューポートにある"), FindActor(World, NewId));
	TestTrue(TEXT("足した建物が、ほかの建物・街路と重ならない"), FindConflicts(Subsystem->GetDoc(), TownId).Num() == 0);
	TestEqual(TEXT("足した直後は、足した建物が選ばれている（続けて動かせる）"), Panel->GetSelectedId(), NewId);	// 仮説 H1

	// 4. 続けて「動かす」を押す。人は、いま足した建物が動くと考える。
	//    足した建物は街路のすぐ脇に置かれるので、街路へ向かう向きは断られる。4 つの向きを順に試し、どれかで動けばよい。
	const FVector2D TownCenterBefore = Subsystem->GetDoc().FindTown(TownId)->Center;
	const FVector2D Directions[] = { FVector2D(5.0, 0.0), FVector2D(-5.0, 0.0), FVector2D(0.0, 5.0), FVector2D(0.0, -5.0) };
	bool bNewMoved = false;
	for (const FVector2D& D : Directions)
	{
		const FVector2D PosBefore = Subsystem->GetDoc().FindBuilding(NewId)->LocalPos;
		Panel->ClickMove(D.X, D.Y);
		Step(TEXT("足した直後に動かす"));
		bNewMoved = !Subsystem->GetDoc().FindBuilding(NewId)->LocalPos.Equals(PosBefore);
		if (bNewMoved)
		{
			break;
		}
	}
	TestTrue(TEXT("足した直後に動かすと、町ではなく足した建物が動く"),
		Subsystem->GetDoc().FindTown(TownId)->Center.Equals(TownCenterBefore) && bNewMoved);

	// 5. 建物を選んで、4 つの向きへ順に何度も動かす。断られるか、重ならずに動くはず。
	Panel->SelectRow(NewId);
	int32 Moved = 0;
	int32 Refused = 0;
	int32 ConflictSteps = 0;
	for (int32 I = 0; I < 12; ++I)
	{
		const FVector2D P0 = Subsystem->GetDoc().FindBuilding(NewId)->LocalPos;
		const FVector2D D = Directions[(I / 3) % 4];
		Panel->ClickMove(D.X, D.Y);
		const FString Status = Step(TEXT("建物を4つの向きへ順に動かす"));
		const bool bMoved = !Subsystem->GetDoc().FindBuilding(NewId)->LocalPos.Equals(P0);
		(bMoved ? Moved : Refused)++;
		const TArray<FString> Problems = FindConflicts(Subsystem->GetDoc(), TownId);
		if (Problems.Num() > 0)
		{
			++ConflictSteps;
			UE_LOG(LogEvsEditor, Display, TEXT("　重なり：%s"), *FString::Join(Problems, TEXT(" / ")));
		}
		TestEqual(TEXT("動かした後も、選択は動かした建物のまま"), Panel->GetSelectedId(), NewId);
	}
	UE_LOG(LogEvsEditor, Display, TEXT("建物を動かした結果：動いた %d 回・断られた %d 回・重なりが起きた %d 回"), Moved, Refused, ConflictSteps);
	TestEqual(TEXT("建物を動かしても、ほかの建物・街路に重ならない（重なるなら断る）"), ConflictSteps, 0);	// 仮説 H2
	TestTrue(TEXT("建物は、断られない向きへは動く"), Moved > 0);

	// 6. 消す。
	const int32 BuildingsBeforeRemove = CountBuildings(World);
	Panel->SelectRow(NewId);
	Panel->ClickRemove();
	Step(TEXT("選んだ建物を消す"));
	TestNull(TEXT("消した建物は意味データから消える"), Subsystem->GetDoc().FindBuilding(NewId));
	TestEqual(TEXT("消すと、ビューポートの建物が1つ減る"), CountBuildings(World), BuildingsBeforeRemove - 1);
	TestEqual(TEXT("消した後は、その建物の町が選ばれる（続けて操作できる）"), Panel->GetSelectedId(), TownId);	// 仮説 H4
	// 町を選んで消すと、所属する建物などと一緒に消える（DEC-134。無人の実行では確認の窓を出さない）。取り消すと戻す（後の手順はこの町を使う）。
	const int32 TownsBeforeRemove = Subsystem->GetDoc().Towns.Num();
	Panel->ClickRemove();
	TestTrue(TEXT("町を選んで消すと、一緒に消えた物の数とともに消した旨が出る"), Step(TEXT("町を選んで消す")).Contains(TEXT("一緒に消えた物")));
	TestTrue(TEXT("町を消すと、文書から町が消える"), !Subsystem->GetDoc().FindTown(TownId) && Subsystem->GetDoc().Towns.Num() == TownsBeforeRemove - 1);
	Panel->ClickUndo();
	TestTrue(TEXT("取り消すと、消した町が戻る"), Step(TEXT("町を消したのを取り消す")).Contains(TEXT("取り消しました")) && Subsystem->GetDoc().FindTown(TownId) != nullptr);

	// 7. 町 C を、最初の町へ向けて動かし続ける。近づきすぎたところで理由つきで断られる。
	//    （前の版は赤の矢印の向きへ 5m×40 回だったが、世界の範囲も町どうしの距離も満たしたままで、断られる前提が誤っていた。）
	const FString TownC = Subsystem->GetDoc().Towns.Last().Id;
	const FVector2D Toward = (Subsystem->GetDoc().FindTown(TownId)->Center - Subsystem->GetDoc().FindTown(TownC)->Center).GetSafeNormal() * 2.5;	// 町は 10 倍動くので、1 回 25m
	Panel->SelectRow(TownC);
	bool bRefusedTown = false;
	for (int32 I = 0; I < 200 && !bRefusedTown; ++I)
	{
		const FVector2D C0 = Subsystem->GetDoc().FindTown(TownC)->Center;
		Panel->ClickMove(Toward.X, Toward.Y);
		const FString Status = Step(TEXT("町 C を最初の町へ向けて動かす"));
		if (Subsystem->GetDoc().FindTown(TownC)->Center.Equals(C0))
		{
			bRefusedTown = true;
			TestTrue(TEXT("町を動かせないときは、理由を出す"), Status.Contains(TEXT("動かせません")));
		}
	}
	TestTrue(TEXT("町をほかの町へ近づけ続けると、近すぎるところで断られる"), bRefusedTown);

	// 8. 街道を選んで動かす。
	Panel->SelectRow(Subsystem->GetDoc().Roads.Connections[0].Id);
	Panel->ClickMove(5.0, 0.0);
	TestTrue(TEXT("街道は動かせないと理由を出す"), Step(TEXT("街道を選んで動かす")).Contains(TEXT("街道")));

	// 9. 各種類を足してから保存し、開き直すと残る。
	Panel->SelectRow(TownId);
	TArray<FString> Added;
	for (const EEvsBuildingType Type : { EEvsBuildingType::House, EEvsBuildingType::Shop, EEvsBuildingType::Inn, EEvsBuildingType::Temple, EEvsBuildingType::Hall })
	{
		Panel->SelectRow(TownId);
		Panel->ClickAdd(Type);
		Step(TEXT("種類ごとに足す"));
		const FEvsTownDef* T = Subsystem->GetDoc().FindTown(TownId);
		if (T && T->Buildings.Num() > 0)
		{
			Added.AddUnique(EvsLastManualId(*T));
		}
	}
	TestEqual(TEXT("5 種類とも足せる"), Added.Num(), 5);
	TestTrue(TEXT("足した建物どうし・自動の建物・街路が重ならない"), FindConflicts(Subsystem->GetDoc(), TownId).Num() == 0);
	Panel->ClickSave();
	TestTrue(TEXT("保存できる"), Step(TEXT("保存")).Contains(TEXT("保存しました")));
	Panel->ClickOpen();
	Step(TEXT("開き直す"));
	int32 Kept = 0;
	for (const FString& Id : Added)
	{
		Kept += (Subsystem->GetDoc().FindBuilding(Id) && FindActor(World, Id)) ? 1 : 0;
	}
	TestEqual(TEXT("保存して開き直すと、足した建物が残り、ビューポートにも出る"), Kept, Added.Num());

	// 後片付け：写しの世界を消し、生成物を消して閉じる。
	Subsystem->ClearGenerated();
	Subsystem->CloseWorld();
	IFileManager::Get().DeleteDirectory(*UEvsWorldEditorSubsystem::GetWorldDirectory(WorldId), false, true);
	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	return true;
}

#endif
