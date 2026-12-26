// W1 の町が、利用者の決めた「レオンの時代の町」の一覧どおりであること（仕様書/実装仕様/世界の中身_レオンの時代の町.md）と、
// 世界の文書の「始めの町」の指定（start.json。省略できる）。画面なし。ワールドに触れない。
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsWorldCheck.h"
#include "EvsWorldEdit.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags WtnTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FString WtnWorldDir(const TCHAR* WorldId)
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / WorldId);
	}

	// 一覧の町の名前（29。アルデラ（仕様書の呼び名はラゴン城）は原作の地図に札が無く、DEC-307 で足した）。札の番号の順ではなく、名前だけ。
	TArray<FString> WtnExpectedNames()
	{
		return {
			TEXT("サイナス城下"), TEXT("ケルダ"), TEXT("モルト"), TEXT("ローラン"), TEXT("ウェルダ"), TEXT("ネヴァ"), TEXT("オケアノス"),
			TEXT("オルファン"), TEXT("ハダル"), TEXT("アルタ"), TEXT("サーラ"), TEXT("アーカサス城下"),
			TEXT("ネレイア"), TEXT("ヴォルタ"), TEXT("カリュオン"), TEXT("アイスパレス"), TEXT("イシュ"), TEXT("シバイ"), TEXT("ラムルーン"), TEXT("トール"), TEXT("ガレリア"),
			TEXT("ゾラ"), TEXT("ミレト"), TEXT("ヘスカ"), TEXT("ドロス島"), TEXT("ドルフ"),
			TEXT("アッシュの村"), TEXT("ラバン城"), TEXT("アルデラ"),
		};
	}

	// 町の名前と、地図画像（1024 x 1024。上が北）の札の位置（列・行）。アレンジ前の換算：
	// X = 4032 - (行 + 0.5) * 7.875、Y = (列 + 0.5) * 7.875 - 4032（取り込み EvsMapImportEditor と同じ）。
	struct FWtnLabel { const TCHAR* Name; int32 Col; int32 Row; };
	const FWtnLabel WtnLabels[] = {
		{ TEXT("ラムルーン"), 795, 55 }, { TEXT("サーラ"), 483, 107 }, { TEXT("ガレリア"), 779, 147 }, { TEXT("オルファン"), 371, 155 },
		{ TEXT("ハダル"), 339, 291 }, { TEXT("ネレイア"), 739, 291 }, { TEXT("イシュ"), 803, 291 }, { TEXT("トール"), 883, 363 },
		{ TEXT("カリュオン"), 827, 379 }, { TEXT("シバイ"), 795, 403 }, { TEXT("アルタ"), 549, 405 }, { TEXT("ヴォルタ"), 907, 455 },
		{ TEXT("アイスパレス"), 907, 479 }, { TEXT("ローラン"), 195, 523 }, { TEXT("ケルダ"), 227, 523 }, { TEXT("モルト"), 171, 595 },
		{ TEXT("ウェルダ"), 331, 619 }, { TEXT("サイナス城下"), 155, 643 }, { TEXT("アッシュの村"), 691, 651 }, { TEXT("アーカサス城下"), 579, 739 },
		{ TEXT("ミレト"), 795, 779 }, { TEXT("ネヴァ"), 147, 795 }, { TEXT("ドロス島"), 907, 819 }, { TEXT("ゾラ"), 819, 823 },
		{ TEXT("ドルフ"), 323, 831 }, { TEXT("ヘスカ"), 875, 867 }, { TEXT("オケアノス"), 139, 883 }, { TEXT("ラバン城"), 371, 116 },
	};
	constexpr double WtnLabelGapMaxM = 400.0;	// 札の位置から町までの、ふつうの上限
	// 上限を超えてよい町（元の地図の札の位置が、アレンジした地形では山・水の上や、ほかの町に近すぎるため、近くの立地へ寄せた町）。値はその町の上限［m］。
	struct FWtnLooseTown { const TCHAR* Name; double MaxM; };
	const FWtnLooseTown WtnLooseTowns[] = {
		{ TEXT("ラムルーン"), 600.0 },	// 札の位置が山に近い
		{ TEXT("ハダル"), 1000.0 },		// 砂漠の札の位置が、アレンジした地形では山
		{ TEXT("アルタ"), 900.0 },		// 森の祭壇の札の位置が、アレンジした地形では山
		{ TEXT("ミレト"), 700.0 },
		{ TEXT("ドルフ"), 1000.0 },		// 札の位置が、アレンジした地形では海。海ぞいを優先して寄せる
		{ TEXT("ラバン城"), 1600.0 },	// 札11 の位置は湖の北で、アレンジした地形では湖の上・急な斜面になるため、湖の東の台地へ動かし（DEC-302）、湖にかからないよう西へ寄せた（DEC-481）
		{ TEXT("ガレリア"), 4000.0 },	// 利用者の決定（2026-12-07「北西の山中にガレリア」）で、札8 からアッシュの村の北西の山中へ動かした
		{ TEXT("アイスパレス"), 5000.0 },	// 利用者の指示（2026-12-16「アイスパレスの洞窟の北の山の中」）で、札23 から洞窟の北の山中へ動かした
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWtnW1ListTest, "Evs.Core.WorldTowns.W1", WtnTestFlags)
bool FEvsWtnW1ListTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("W1 を読める"), EvsWorldDocIO::Load(WtnWorldDir(TEXT("W1")), Doc, Errors)))
	{
		return false;
	}
	TArray<FString> Names;
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		Names.Add(Town.Name);
		TestFalse(*FString::Printf(TEXT("%s は仮の名前（札 N）のまま残っていない"), *Town.Id), Town.Name.StartsWith(TEXT("札")));
	}
	Names.Sort();
	TArray<FString> Expected = WtnExpectedNames();
	Expected.Sort();
	TestEqual(TEXT("町の数が一覧どおり（29）"), Names.Num(), 29);
	TestEqual(TEXT("町の数が名前の一覧と同じ"), Names.Num(), Expected.Num());
	TestEqual(TEXT("町の名前の組が一覧どおり"), Names, Expected);

	// 町は、元の地図の札の位置の近くにある（地図はイメージ。位置関係は保つ）。上限を超える町は、許す一覧（理由つき）にある町だけ。
	const double Half = Doc.World.SizeM * 0.5;
	const double Cell = Doc.World.SizeM / 1024.0;
	for (const FWtnLabel& Label : WtnLabels)
	{
		const FEvsTownDef* Town = Doc.Towns.FindByPredicate([&Label](const FEvsTownDef& T) { return T.Name == Label.Name; });
		if (!TestNotNull(*FString::Printf(TEXT("町「%s」がある"), Label.Name), Town))
		{
			continue;
		}
		const FVector2D LabelM(Half - (Label.Row + 0.5) * Cell, (Label.Col + 0.5) * Cell - Half);
		double Limit = WtnLabelGapMaxM;
		for (const FWtnLooseTown& Loose : WtnLooseTowns)
		{
			if (FCString::Strcmp(Loose.Name, Label.Name) == 0) { Limit = Loose.MaxM; }
		}
		const double Gap = FVector2D::Distance(Town->Center, LabelM);
		TestTrue(*FString::Printf(TEXT("町「%s」は札の位置から %.0fm（上限 %.0fm）"), Label.Name, Gap, Limit), Gap <= Limit);
	}

	// 始めの町：指定があり、サイナス城下である。
	TestFalse(TEXT("始めの町が指定されている"), Doc.Start.TownId.IsEmpty());
	const FEvsTownDef* Start = Doc.FindTown(Doc.Start.TownId);
	if (TestNotNull(TEXT("始めの町が町として存在する"), Start))
	{
		TestEqual(TEXT("始めの町はサイナス城下"), Start->Name, FString(TEXT("サイナス城下")));
	}

	// 検査に誤りが出ない（注意は数えるだけ）。
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	for (const FEvsCheckIssue& Issue : EvsWorldCheck::Run(Doc, Plan))
	{
		// 湖にかかっていると分かっていて、置き直しを待っている町（DEC-342(2)）。直ったら、ここから消す（Evs.Core.WorldCheck.W1 と同じ）。
		const FEvsTownDef* WaitingTown = Issue.CheckId == TEXT("CHK-03") && Issue.ToString().Contains(TEXT("入れない水の点")) ? Doc.FindTown(Issue.TargetId) : nullptr;
		if (WaitingTown && (WaitingTown->Name == TEXT("ラバン城") || WaitingTown->Name == TEXT("イシュ")))
		{
			continue;
		}
		if (Issue.Severity == EEvsCheckSeverity::Error)
		{
			AddError(FString::Printf(TEXT("W1 に誤りが出ました：%s"), *Issue.ToString()));
		}
	}
	return true;
}

// 始めの町の項目が無い古い文書（T1）はそのまま読め、指定なしになる（生成側の決まりで選ばれる）。
// 編集操作・保存・読み直し：指定は往復し、外すと start.json が消え、町を消すと指定も外れる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWtnStartTownTest, "Evs.Core.WorldTowns.StartTown", WtnTestFlags)
bool FEvsWtnStartTownTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("T1 を読める"), EvsWorldDocIO::Load(WtnWorldDir(TEXT("T1")), Doc, Errors)))
	{
		return false;
	}
	TestTrue(TEXT("T1 は始めの町の指定を持たない（古い文書のまま）"), Doc.Start.TownId.IsEmpty());
	TestFalse(TEXT("T1 のフォルダーに start.json は無い"), FPaths::FileExists(WtnWorldDir(TEXT("T1")) / TEXT("start.json")));
	if (!TestTrue(TEXT("T1 に町がある"), Doc.Towns.Num() >= 2))
	{
		return false;
	}
	const FString FirstId = Doc.Towns[0].Id;
	const FString SecondId = Doc.Towns[1].Id;

	FString Error;
	TestFalse(TEXT("無い町は指定できない"), EvsWorldEdit::SetStartTown(Doc, TEXT("TWN-999999"), Error));
	TestTrue(TEXT("指定は変わらない"), Doc.Start.TownId.IsEmpty());
	TestTrue(TEXT("町を指定できる"), EvsWorldEdit::SetStartTown(Doc, SecondId, Error));
	TestEqual(TEXT("指定が入った"), Doc.Start.TownId, SecondId);

	// 名前の編集。
	EvsWorldEdit::FTownSettings Named;
	Named.Name = FString(TEXT("  試験の町  "));
	TestTrue(TEXT("町の名前を変えられる"), EvsWorldEdit::SetTown(Doc, FirstId, Named, Error));
	TestEqual(TEXT("前後の空白は削られる"), Doc.FindTown(FirstId)->Name, FString(TEXT("試験の町")));
	Named.Name = FString(TEXT("   "));
	TestFalse(TEXT("空の名前は断る"), EvsWorldEdit::SetTown(Doc, FirstId, Named, Error));

	// 保存して読み直す（Work の下。正本は書き換えない）。
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("WtnStartTown"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	TestTrue(TEXT("保存できる"), EvsWorldDocIO::Save(Dir, Doc, Errors));
	TestTrue(TEXT("指定ありの世界は start.json を書く"), FPaths::FileExists(Dir / TEXT("start.json")));
	FEvsWorldDoc Back;
	if (TestTrue(TEXT("読み直せる"), EvsWorldDocIO::Load(Dir, Back, Errors)))
	{
		TestEqual(TEXT("指定が往復する"), Back.Start.TownId, SecondId);
		TestEqual(TEXT("名前が往復する"), Back.FindTown(FirstId)->Name, FString(TEXT("試験の町")));

		// 町を消すと、その町の指定も外れる（文書は成り立ったまま）。
		TArray<FString> Removed;
		TestTrue(TEXT("指定の町を消せる"), EvsWorldEdit::RemoveTown(Back, SecondId, Removed, Error));
		TestTrue(TEXT("指定が外れた"), Back.Start.TownId.IsEmpty());
		TArray<FString> ValidateErrors;
		TestTrue(TEXT("文書は成り立つ"), EvsWorldDocOps::Validate(Back, ValidateErrors));
	}

	// 指定を外して保存し直すと、start.json は消える。
	TestTrue(TEXT("指定を外せる"), EvsWorldEdit::SetStartTown(Doc, FString(), Error));
	TestTrue(TEXT("外した文書を保存できる"), EvsWorldDocIO::Save(Dir, Doc, Errors));
	TestFalse(TEXT("指定なしの世界に start.json は残らない"), FPaths::FileExists(Dir / TEXT("start.json")));

	// 存在しない町を指す文書は読み込みを断る。
	Doc.Start.TownId = TEXT("TWN-999999");
	TArray<FString> BadErrors;
	TestFalse(TEXT("存在しない町を指す文書は不正"), EvsWorldDocOps::Validate(Doc, BadErrors));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

#endif
