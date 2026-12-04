// 画面なしの入口（EvsWorldCli）とマップを広げる操作の試験。T1 の写しを一時のフォルダーに置いて使う（正本は書き換えない）。
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "EvsWorldCli.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsWorldScale.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FString EvsCliTestRoot()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("EvsTests") / TEXT("CliWorlds"));
	}

	// T1 を一時の場所へ写す。
	bool EvsCliTestCopyT1(FAutomationTestBase& Test)
	{
		const FString Root = EvsCliTestRoot();
		IFileManager::Get().DeleteDirectory(*Root, false, true);
		const FString From = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("T1"));
		const bool bOk = IFileManager::Get().Copy(TEXT(""), TEXT("")) == COPY_Fail ? true : true;	// 下の再帰の写しを使う
		TArray<FString> Files;
		IFileManager::Get().FindFilesRecursive(Files, *From, TEXT("*"), true, false);
		for (const FString& File : Files)
		{
			FString Rel = File;
			FPaths::MakePathRelativeTo(Rel, *(From + TEXT("/")));
			if (IFileManager::Get().Copy(*(Root / TEXT("T1") / Rel), *File) != COPY_OK)
			{
				Test.AddError(FString::Printf(TEXT("写せません: %s"), *File));
				return false;
			}
		}
		return bOk && Files.Num() > 0;
	}

	FEvsCliResult EvsCliTestRun(const TMap<FString, FString>& Args)
	{
		return EvsWorldCli::Run(EvsCliTestRoot(), Args);
	}

	FString EvsCliTestPart(const TSharedPtr<FJsonObject>& Obj, const FString& Key)
	{
		const TSharedPtr<FJsonObject>* Parts = nullptr;
		return (Obj.IsValid() && Obj->TryGetObjectField(TEXT("parts"), Parts)) ? (*Parts)->GetStringField(Key) : FString();
	}

	FEvsCliResult EvsCliTestEdit(const FString& Json)
	{
		const FString Path = EvsCliTestRoot() / TEXT("script.json");
		FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		return EvsCliTestRun({ { TEXT("world"), TEXT("T1") }, { TEXT("op"), TEXT("edit") }, { TEXT("script"), Path } });
	}

	TSharedPtr<FJsonObject> EvsCliTestStep(const FEvsCliResult& R, int32 Index)
	{
		const TArray<TSharedPtr<FJsonValue>>* Steps = nullptr;
		return (R.Report.IsValid() && R.Report->TryGetArrayField(TEXT("steps"), Steps) && Steps->IsValidIndex(Index)) ? (*Steps)[Index]->AsObject() : nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldCliTest, "Evs.Core.WorldCli.Ops", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FEvsWorldCliTest::RunTest(const FString& Parameters)
{
	if (!TestTrue(TEXT("T1 を一時の場所へ写せる"), EvsCliTestCopyT1(*this)))
	{
		return false;
	}
	const FString TownA = TEXT("TWN-000005"), TownB = TEXT("TWN-000006"), TownC = TEXT("TWN-000007");
	const FString RoadAB = TEXT("CON-000008");

	// check：T1 は誤りなく合格（終了コード 0）。
	const FEvsCliResult Check = EvsCliTestRun({ { TEXT("world"), TEXT("T1") }, { TEXT("op"), TEXT("check") } });
	TestEqual(FString::Printf(TEXT("check の終了コードは 0（%s）"), *FString::Join(Check.Messages, TEXT(" / "))), Check.ExitCode, 0);
	// hash：計画ハッシュと、町・街道・川ごとの部分ハッシュ。
	const FEvsCliResult Hash = EvsCliTestRun({ { TEXT("world"), TEXT("T1") }, { TEXT("op"), TEXT("hash") } });
	TestEqual(TEXT("hash の終了コードは 0"), Hash.ExitCode, 0);
	const FString PartA = EvsCliTestPart(Hash.Report, TEXT("town:") + TownA);
	const FString PartB = EvsCliTestPart(Hash.Report, TEXT("town:") + TownB);
	const FString PartAB = EvsCliTestPart(Hash.Report, TEXT("highway:") + RoadAB);
	TestTrue(TEXT("部分ハッシュ（町 A・町 B・街道 A–B・川）がある"), !PartA.IsEmpty() && !PartB.IsEmpty() && !PartAB.IsEmpty() && !EvsCliTestPart(Hash.Report, TEXT("river:RIV-000004")).IsEmpty());
	TestEqual(TEXT("check と hash の計画ハッシュが同じ"), Check.Report->GetStringField(TEXT("planHash")), Hash.Report->GetStringField(TEXT("planHash")));
	// 知らない操作・世界は実行できない（終了コード 2）。
	TestEqual(TEXT("知らない操作は終了コード 2"), EvsCliTestRun({ { TEXT("world"), TEXT("T1") }, { TEXT("op"), TEXT("nope") } }).ExitCode, 2);
	TestEqual(TEXT("無い世界は終了コード 2"), EvsCliTestRun({ { TEXT("world"), TEXT("NOWORLD") }, { TEXT("op"), TEXT("check") } }).ExitCode, 2);

	// edit（受入 S3）：町 C を (-1100, -500) → (-900, -700)。反映され、町 A・町 B・街道 A–B の部分ハッシュは変わらない。
	{
		const FEvsCliResult R = EvsCliTestEdit(TEXT("{ \"ops\": [ { \"op\": \"moveTown\", \"id\": \"TWN-000007\", \"center\": [-900, -700] } ] }"));
		const TSharedPtr<FJsonObject> Step = EvsCliTestStep(R, 0);
		if (TestTrue(TEXT("S3：1 段の結果がある"), Step.IsValid()))
		{
			TestTrue(FString::Printf(TEXT("S3：反映される（%s）"), *FString::Join(R.Messages, TEXT(" / "))), Step->GetBoolField(TEXT("applied")));
			TestEqual(TEXT("S3：町 A は変わらない"), EvsCliTestPart(Step, TEXT("town:") + TownA), PartA);
			TestEqual(TEXT("S3：町 B は変わらない"), EvsCliTestPart(Step, TEXT("town:") + TownB), PartB);
			TestEqual(TEXT("S3：街道 A–B は変わらない"), EvsCliTestPart(Step, TEXT("highway:") + RoadAB), PartAB);
		}
		TestEqual(TEXT("S3：終了コード 0"), R.ExitCode, 0);
	}
	// edit（受入 S4）：町 B を川の真上 (0, -150) へ → 断られる（CHK-03）。計画は前のまま。
	{
		const FEvsCliResult R = EvsCliTestEdit(TEXT("{ \"ops\": [ { \"op\": \"moveTown\", \"id\": \"TWN-000006\", \"center\": [0, -150] } ] }"));
		const TSharedPtr<FJsonObject> Step = EvsCliTestStep(R, 0);
		if (TestTrue(TEXT("S4：1 段の結果がある"), Step.IsValid()))
		{
			TestFalse(TEXT("S4：断られる"), Step->GetBoolField(TEXT("applied")));
			TestTrue(FString::Printf(TEXT("S4：理由に CHK-03（%s）"), *Step->GetStringField(TEXT("refused"))), Step->GetStringField(TEXT("refused")).Contains(TEXT("CHK-03")));
			TestEqual(TEXT("S4：計画は前のまま"), Step->GetStringField(TEXT("planHash")), Hash.Report->GetStringField(TEXT("planHash")));
		}
		TestEqual(TEXT("S4：断った操作があると終了コード 1"), R.ExitCode, 1);
	}
	// edit（受入 S12）：町 B の形式を変える → 町 B が作り直され、町 A は変わらない。
	{
		const FEvsCliResult R = EvsCliTestEdit(TEXT("{ \"ops\": [ { \"op\": \"setTown\", \"id\": \"TWN-000006\", \"layout\": \"organic\" } ] }"));
		const TSharedPtr<FJsonObject> Step = EvsCliTestStep(R, 0);
		if (TestTrue(TEXT("S12：1 段の結果がある"), Step.IsValid()))
		{
			TestTrue(FString::Printf(TEXT("S12：反映される（%s）"), *FString::Join(R.Messages, TEXT(" / "))), Step->GetBoolField(TEXT("applied")));
			TestNotEqual(TEXT("S12：町 B は作り直される"), EvsCliTestPart(Step, TEXT("town:") + TownB), PartB);
			TestEqual(TEXT("S12：町 A は変わらない"), EvsCliTestPart(Step, TEXT("town:") + TownA), PartA);
		}
	}
	// edit（受入 S14）：町 C を北へ 30m だけ動かす → 町 A・町 B は変わらない（門を付け直さない）。
	{
		const FEvsCliResult R = EvsCliTestEdit(TEXT("{ \"ops\": [ { \"op\": \"moveTown\", \"id\": \"TWN-000007\", \"center\": [-1070, -500] } ] }"));
		const TSharedPtr<FJsonObject> Step = EvsCliTestStep(R, 0);
		if (TestTrue(TEXT("S14：1 段の結果がある"), Step.IsValid()))
		{
			TestTrue(FString::Printf(TEXT("S14：反映される（%s）"), *FString::Join(R.Messages, TEXT(" / "))), Step->GetBoolField(TEXT("applied")));
			TestEqual(TEXT("S14：町 A は変わらない"), EvsCliTestPart(Step, TEXT("town:") + TownA), PartA);
			TestEqual(TEXT("S14：町 B は変わらない"), EvsCliTestPart(Step, TEXT("town:") + TownB), PartB);
			// 増分の生成：30m だけ動かしたときの汚れ範囲は、世界の一部（全再生成にならない）で、作り直す生成物を含む。
			const TSharedPtr<FJsonObject>* Dirty = nullptr;
			if (TestTrue(TEXT("S14：汚れ範囲（dirty）が報告に出る"), Step->TryGetObjectField(TEXT("dirty"), Dirty)))
			{
				TestFalse(TEXT("S14：汚れ範囲は世界の一部（全再生成にならない）"), (*Dirty)->GetBoolField(TEXT("full")));
				const double Fraction = (*Dirty)->GetNumberField(TEXT("areaFraction"));
				TestTrue(FString::Printf(TEXT("S14：汚れ範囲は世界の 0〜60%%（%.1f%%）"), Fraction * 100.0), Fraction > 0.0 && Fraction < 0.6);
				TestTrue(TEXT("S14：作り直す生成物がある"), (*Dirty)->GetNumberField(TEXT("actors")) > 0.0);
			}
		}
	}
	// edit の save は、正本の名前 T1 へは保存しない。
	{
		const FString Path = EvsCliTestRoot() / TEXT("script.json");
		const FEvsCliResult R = EvsCliTestRun({ { TEXT("world"), TEXT("T1") }, { TEXT("op"), TEXT("edit") }, { TEXT("script"), Path }, { TEXT("save"), TEXT("1") } });
		TestEqual(TEXT("T1 へは保存しない（終了コード 2）"), R.ExitCode, 2);
	}

	// expand（受入 S7・S8・P5）：外周を足す・間隔を広げる。町の大きさと中身はそのまま、検査に合格する。
	{
		const FEvsCliResult Border = EvsCliTestRun({ { TEXT("world"), TEXT("T1") }, { TEXT("op"), TEXT("expand") }, { TEXT("mode"), TEXT("border") }, { TEXT("size"), TEXT("8064") }, { TEXT("out"), TEXT("TB8064") } });
		TestEqual(FString::Printf(TEXT("外周を足して 8064 にでき、検査に合格（%s）"), *FString::Join(Border.Messages, TEXT(" / "))), Border.ExitCode, 0);
		const FEvsCliResult Spacing2 = EvsCliTestRun({ { TEXT("world"), TEXT("T1") }, { TEXT("op"), TEXT("expand") }, { TEXT("mode"), TEXT("spacing") }, { TEXT("size"), TEXT("8064") }, { TEXT("out"), TEXT("TS8064") } });
		TestEqual(FString::Printf(TEXT("間隔を 2 倍に広げて 8064 にでき、検査に合格（%s）"), *FString::Join(Spacing2.Messages, TEXT(" / "))), Spacing2.ExitCode, 0);
		const FEvsCliResult Spacing4 = EvsCliTestRun({ { TEXT("world"), TEXT("T1") }, { TEXT("op"), TEXT("expand") }, { TEXT("mode"), TEXT("spacing") }, { TEXT("size"), TEXT("16128") }, { TEXT("out"), TEXT("TS16128") } });
		TestEqual(FString::Printf(TEXT("間隔を 4 倍に広げて 16128 にでき、検査に合格（%s）"), *FString::Join(Spacing4.Messages, TEXT(" / "))), Spacing4.ExitCode, 0);
		TestEqual(TEXT("同じ名前へもう一度は作らない（上書きしない）"), EvsCliTestRun({ { TEXT("world"), TEXT("T1") }, { TEXT("op"), TEXT("expand") }, { TEXT("mode"), TEXT("border") }, { TEXT("size"), TEXT("8064") }, { TEXT("out"), TEXT("TB8064") } }).ExitCode, 2);

		FEvsWorldDoc T1, B, S2;
		TArray<FString> Errors;
		if (TestTrue(TEXT("広げた世界を読める"), EvsWorldDocIO::Load(EvsCliTestRoot() / TEXT("T1"), T1, Errors) && EvsWorldDocIO::Load(EvsCliTestRoot() / TEXT("TB8064"), B, Errors) && EvsWorldDocIO::Load(EvsCliTestRoot() / TEXT("TS8064"), S2, Errors)))
		{
			// 外周を足す：旧範囲の基本地形が完全に同じ（1000 点の標本）。
			const FEvsTerrainSampler OldBase = T1.MakeTerrainSampler();
			const FEvsTerrainSampler NewBase = B.MakeTerrainSampler();
			bool bSameBase = true;
			for (int32 I = 0; I < 1000; ++I)
			{
				const double X = (FMath::Frac(I * 0.6180339887) - 0.5) * T1.World.SizeM;
				const double Y = (FMath::Frac(I * 0.7548776662) - 0.5) * T1.World.SizeM;
				bSameBase &= OldBase.BaseHeight(X, Y) == NewBase.BaseHeight(X, Y);
			}
			TestTrue(TEXT("外周を足す：旧範囲の基本地形が完全に同じ"), bSameBase);
			// 間隔を広げる：町の中心は 2 倍、半径と建物の町座標はそのまま。
			bool bTowns = T1.Towns.Num() == S2.Towns.Num();
			for (int32 I = 0; bTowns && I < T1.Towns.Num(); ++I)
			{
				const FEvsTownDef* After = S2.FindTown(T1.Towns[I].Id);
				bTowns &= After && After->Center.Equals(T1.Towns[I].Center * 2.0, 1e-6) && After->RadiusM == T1.Towns[I].RadiusM;
				for (const FEvsBuildingDef& Bd : T1.Towns[I].Buildings)
				{
					const FEvsBuildingDef* Ab = After ? After->Buildings.FindByPredicate([&Bd](const FEvsBuildingDef& X) { return X.Id == Bd.Id; }) : nullptr;
					bTowns &= Ab && Ab->LocalPos == Bd.LocalPos;
				}
			}
			TestTrue(TEXT("間隔を広げる：町の中心が 2 倍、半径と建物の町座標はそのまま"), bTowns);
		}
	}

	// bench：各段の所要時間が出る。
	{
		const FEvsCliResult Bench = EvsCliTestRun({ { TEXT("world"), TEXT("T1") }, { TEXT("op"), TEXT("bench") } });
		TestEqual(TEXT("bench の終了コードは 0"), Bench.ExitCode, 0);
		const TSharedPtr<FJsonObject>* Times = nullptr;
		TestTrue(TEXT("bench：所要時間がある"), Bench.Report.IsValid() && Bench.Report->TryGetObjectField(TEXT("times"), Times) && (*Times)->HasField(TEXT("checkSeconds")));
		for (const FString& M : Bench.Messages)
		{
			AddInfo(M);
		}
	}
	IFileManager::Get().DeleteDirectory(*EvsCliTestRoot(), false, true);
	return true;
}

// edit は 04 の操作一覧のすべての操作名を受け付ける（05「編集操作の JSON」。DEC-165）。対象が無くて断られてもよいが、「知らない操作」にはならない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldCliAllOpsTest, "Evs.Core.WorldCli.AllOps", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FEvsWorldCliAllOpsTest::RunTest(const FString& Parameters)
{
	if (!TestTrue(TEXT("T1 を一時の場所へ写せる"), EvsCliTestCopyT1(*this)))
	{
		return false;
	}
	const TCHAR* Names[] = { TEXT("moveTown"), TEXT("rotateTown"), TEXT("addTown"), TEXT("removeTown"), TEXT("setTown"), TEXT("relayoutTown"), TEXT("resetGates"),
		TEXT("addBuilding"), TEXT("moveBuilding"), TEXT("removeBuilding"), TEXT("duplicateBuilding"), TEXT("setBuildingWorldFixed"),
		TEXT("addConnection"), TEXT("removeConnection"), TEXT("moveWaypoint"), TEXT("addWaypoint"), TEXT("removeWaypoint"), TEXT("setBridgeAt"),
		TEXT("moveRiverPoint"), TEXT("setRiver"), TEXT("moveMountain"), TEXT("moveForest"), TEXT("removeMountain"), TEXT("removeForest"),
		TEXT("addProtectArea"), TEXT("setProtectArea"), TEXT("moveProtectVertex"), TEXT("removeProtectArea"), TEXT("setWorldSeed") };
	FString Json = TEXT("{ \"ops\": [");
	for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
	{
		Json += FString::Printf(TEXT("%s{ \"op\": \"%s\", \"id\": \"NONE-000000\" }"), I > 0 ? TEXT(",") : TEXT(""), Names[I]);
	}
	Json += TEXT("] }");
	const FEvsCliResult R = EvsCliTestEdit(Json);
	for (int32 I = 0; I < UE_ARRAY_COUNT(Names); ++I)
	{
		const TSharedPtr<FJsonObject> Step = EvsCliTestStep(R, I);
		FString Refused;
		if (Step.IsValid())
		{
			Step->TryGetStringField(TEXT("refused"), Refused);
		}
		TestTrue(FString::Printf(TEXT("%s を受け付ける（%s）"), Names[I], *Refused), Step.IsValid() && !Refused.Contains(TEXT("知らない操作")));
	}
	IFileManager::Get().DeleteDirectory(*EvsCliTestRoot(), false, true);
	return true;
}

#endif
