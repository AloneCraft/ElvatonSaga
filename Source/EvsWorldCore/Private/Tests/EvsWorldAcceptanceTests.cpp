// レベルエディター（仕様書 22・M1）の受入の試験。M1-08「作業順序と受入条件」と 22.09.01 の受入条件案のうち、
// 生成コア（EvsWorldCore）だけで外から確かめられるものを確かめる。ワールドにも正本の WorldData/T1 にも書かない
// （書き出しは Saved/Automation の下の作業用のフォルダーへ行う）。
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsWorldCheck.h"
#include "EvsWorldEdit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsWorldAcceptFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FString EvsAcceptT1Dir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("T1"));
	}

	bool EvsAcceptLoadT1(FAutomationTestBase& Test, FEvsWorldDoc& OutDoc)
	{
		TArray<FString> Errors;
		if (!EvsWorldDocIO::Load(EvsAcceptT1Dir(), OutDoc, Errors))
		{
			for (const FString& Error : Errors)
			{
				Test.AddError(Error);
			}
			return false;
		}
		return true;
	}

	// フォルダーの中のファイル（名前の順）の中身を読む。
	TMap<FString, TArray<uint8>> EvsAcceptReadFolder(const FString& Dir)
	{
		TArray<FString> Names;
		IFileManager::Get().FindFiles(Names, *(Dir / TEXT("*")), true, false);
		Names.Sort();
		TMap<FString, TArray<uint8>> Out;
		for (const FString& Name : Names)
		{
			TArray<uint8> Bytes;
			FFileHelper::LoadFileToArray(Bytes, *(Dir / Name));
			Out.Add(Name, MoveTemp(Bytes));
		}
		return Out;
	}
}

// M1-08 P1「T1 を読み、書き出し、読み直した結果が一致する（往復で差が出ない）」。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldAcceptRoundTripTest, "Evs.Core.WorldAccept.RoundTripT1", EvsWorldAcceptFlags)
bool FEvsWorldAcceptRoundTripTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Original;
	if (!EvsAcceptLoadT1(*this, Original))
	{
		return false;
	}
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("EvsWorldAcceptRoundTrip"));
	IFileManager::Get().DeleteDirectory(*Root, false, true);
	const FString DirA = Root / TEXT("A");
	const FString DirB = Root / TEXT("B");
	TArray<FString> Errors;
	if (!TestTrue(TEXT("T1 を作業用のフォルダーへ書き出せる"), EvsWorldDocIO::Save(DirA, Original, Errors)))
	{
		AddError(FString::Join(Errors, TEXT(" / ")));
		return false;
	}
	FEvsWorldDoc Reloaded;
	if (!TestTrue(TEXT("書き出した文書を読み直せる（検証を通る）"), EvsWorldDocIO::Load(DirA, Reloaded, Errors)))
	{
		AddError(FString::Join(Errors, TEXT(" / ")));
		return false;
	}
	TestTrue(TEXT("読み直した文書を、もう一度書き出せる"), EvsWorldDocIO::Save(DirB, Reloaded, Errors));

	// 1 回目と 2 回目の書き出しが、ファイルの数・名前・中身まで一致する。
	const TMap<FString, TArray<uint8>> FilesA = EvsAcceptReadFolder(DirA);
	const TMap<FString, TArray<uint8>> FilesB = EvsAcceptReadFolder(DirB);
	TestTrue(FString::Printf(TEXT("書き出したファイルがある（%d 個）"), FilesA.Num()), FilesA.Num() > 0);
	TestEqual(TEXT("書き出したファイルの数が同じ"), FilesB.Num(), FilesA.Num());
	int32 Differ = 0;
	for (const TPair<FString, TArray<uint8>>& Pair : FilesA)
	{
		const TArray<uint8>* Other = FilesB.Find(Pair.Key);
		if (!Other || *Other != Pair.Value)
		{
			++Differ;
			AddInfo(FString::Printf(TEXT("往復で違うファイル：%s"), *Pair.Key));
		}
	}
	TestEqual(TEXT("読み直して書き出したファイルの中身が、1 回目と同じ"), Differ, 0);

	// 読み直した文書は、同じ計画になる（計画ハッシュは文書と地形の入力から求める）。
	TestEqual(TEXT("読み直した文書の計画ハッシュが元と同じ"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Reloaded)), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Original)));
	TestEqual(TEXT("次の番号（nextSerial）が往復で変わらない"), Reloaded.World.NextSerial, Original.World.NextSerial);
	IFileManager::Get().DeleteDirectory(*Root, false, true);
	return true;
}

// 22.09.01.01「同じ入力からの再生成」：同じ文書からは同じ計画になる。生成の規則の版を変えると計画ハッシュが変わる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldAcceptReproduceTest, "Evs.Core.WorldAccept.Reproduce", EvsWorldAcceptFlags)
bool FEvsWorldAcceptReproduceTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc DocA;
	FEvsWorldDoc DocB;
	if (!EvsAcceptLoadT1(*this, DocA) || !EvsAcceptLoadT1(*this, DocB))
	{
		return false;
	}
	const FEvsGenPlan PlanA = EvsWorldGen::BuildPlan(DocA);
	const FString Hash = EvsWorldGen::PlanHash(PlanA);
	TestEqual(TEXT("同じ文書から 2 回作った計画のハッシュが同じ"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(DocA)), Hash);
	TestEqual(TEXT("別々に読んだ同じ文書から作った計画のハッシュが同じ"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(DocB)), Hash);
	TestTrue(TEXT("計画に川・橋・街道・建物がある（全体を比べている）"), PlanA.Rivers.Num() > 0 && PlanA.Bridges.Num() > 0 && PlanA.Highways.Num() > 0 && PlanA.Buildings.Num() > 0);

	// 生成の規則の版（world.json の generatorVersion）は、計画ハッシュの入力に入る。版が違えば、前の版の生成物を「古い」と分かる。
	FEvsWorldDoc NewVersion = DocA;
	NewVersion.World.GeneratorVersion += 1;
	TestNotEqual(TEXT("規則の版を変えると計画ハッシュが変わる"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(NewVersion)), Hash);
	NewVersion.World.GeneratorVersion -= 1;
	TestEqual(TEXT("版を戻すと計画ハッシュも戻る"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(NewVersion)), Hash);
	return true;
}

// M1-08 P4「川幅を橋の上限を超える幅にすると CHK-08 が不合格になる」。
// 川幅は意味データの決まりで 6〜60m（02「川」）なので、70m の川は読み込みでも編集でも断る。上限の 60m では、
// 橋の長さ（川を渡る長さ＋両岸の橋台 4m ずつ）が 60m を超えるので、CHK-08 で不合格になる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldAcceptWideRiverTest, "Evs.Core.WorldAccept.WideRiver", EvsWorldAcceptFlags)
bool FEvsWorldAcceptWideRiverTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	if (!EvsAcceptLoadT1(*this, Doc) || !TestTrue(TEXT("T1 に川がある"), Doc.Sketch.Rivers.Num() > 0))
	{
		return false;
	}
	const FString RiverId = Doc.Sketch.Rivers[0].Id;
	auto BridgeErrors = [&RiverId](const FEvsWorldDoc& D)
	{
		int32 Count = 0;
		for (const FEvsCheckIssue& Issue : EvsWorldCheck::Run(D, EvsWorldGen::BuildPlan(D)))
		{
			Count += Issue.Severity == EEvsCheckSeverity::Error && Issue.CheckId == TEXT("CHK-08") && Issue.RelatedIds.Contains(RiverId) ? 1 : 0;
		}
		return Count;
	};
	TestEqual(TEXT("元の T1（川幅 20m）では、この川の CHK-08 の誤りが無い"), BridgeErrors(Doc), 0);

	FString Error;
	{
		FEvsWorldDoc Wide = Doc;
		TestFalse(TEXT("川幅 70m への編集は断る（6〜60m）"), EvsWorldEdit::SetRiver(Wide, RiverId, 70.0, TOptional<double>(), Error));
		TestEqual(TEXT("断ったときは川幅が変わらない"), Wide.Sketch.Rivers[0].WidthM, Doc.Sketch.Rivers[0].WidthM);
		Wide.Sketch.Rivers[0].WidthM = 70.0;	// ファイルを手で書き換えたときと同じ
		TArray<FString> Errors;
		TestFalse(TEXT("川幅 70m の文書は、読み込みの検証で断る"), EvsWorldDocOps::Validate(Wide, Errors));
	}
	FEvsWorldDoc Wide = Doc;
	if (!TestTrue(TEXT("川幅を上限の 60m にできる"), EvsWorldEdit::SetRiver(Wide, RiverId, 60.0, TOptional<double>(), Error)))
	{
		AddError(Error);
		return false;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Wide);
	double Longest = 0.0;
	for (const FEvsGenBridge& Bridge : Plan.Bridges)
	{
		if (Bridge.RiverId == RiverId)
		{
			Longest = FMath::Max(Longest, Bridge.LengthM);
		}
	}
	TestTrue(FString::Printf(TEXT("川幅 60m では橋が上限 %.0fm を超える（いちばん長い橋 %.1fm）"), EvsWorldGen::BridgeMaxLengthM, Longest), Longest > EvsWorldGen::BridgeMaxLengthM);
	TestTrue(TEXT("川幅 60m では、この川の CHK-08 が不合格になる"), BridgeErrors(Wide) > 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
