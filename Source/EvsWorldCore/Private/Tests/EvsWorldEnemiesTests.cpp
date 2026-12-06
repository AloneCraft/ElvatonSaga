// 世界の文書の敵の群れ（enemies.json）の試験：読み書きの往復、古い文書が読めること、編集、検査、間隔を広げる操作。ワールドに触れない。
// 試験の出力は Work/TestOut の下だけに書く（正本の WorldData は読むだけで、書き換えない）。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Ewe の頭を付ける。
#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
#include "EvsWorldEnemies.h"
#include "EvsWorldScale.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EweFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsWorldDoc EweMakeDoc()
	{
		FEvsWorldDoc Doc;
		Doc.World.WorldId = TEXT("EWETEST");
		Doc.World.Name = TEXT("敵の群れの試験");
		Doc.World.Seed = 4242;
		Doc.World.SizeM = 4032;
		Doc.World.NextSerial = 1;
		return Doc;
	}

	FString EweOutDir(const TCHAR* Name)
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("TestOut") / TEXT("Ewe") / Name);
	}

	bool EweHasIssue(const TArray<FEvsCheckIssue>& Issues, const TCHAR* CheckId, EEvsCheckSeverity Severity, const FString& TargetId)
	{
		return Issues.ContainsByPredicate([CheckId, Severity, &TargetId](const FEvsCheckIssue& I) { return I.CheckId == CheckId && I.Severity == Severity && I.TargetId == TargetId; });
	}

	int32 EweCountErrors(const TArray<FEvsCheckIssue>& Issues)
	{
		int32 Count = 0;
		for (const FEvsCheckIssue& Issue : Issues)
		{
			Count += Issue.Severity == EEvsCheckSeverity::Error ? 1 : 0;
		}
		return Count;
	}

	TArray<FString> EweListFiles(const FString& Dir)
	{
		TArray<FString> Files;
		IFileManager::Get().FindFilesRecursive(Files, *Dir, TEXT("*.json"), true, false);
		for (FString& File : Files)
		{
			FPaths::MakePathRelativeTo(File, *(Dir + TEXT("/")));
		}
		Files.Sort();
		return Files;
	}
}

// 読み書きの往復：群れを書くと enemies.json ができ、読み直すと同じ。群れが無ければファイルを書かず、古いものは消す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEweRoundTripTest, "Evs.Core.WorldEnemies.RoundTrip", EweFlags)
bool FEvsEweRoundTripTest::RunTest(const FString& Parameters)
{
	const FString Dir = EweOutDir(TEXT("RoundTrip"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	FEvsWorldDoc Doc = EweMakeDoc();
	FString Error, A, B;
	TestTrue(TEXT("群れ A を足せる"), EvsWorldEdit::AddEnemyGroup(Doc, TEXT("mon_001"), 12, FVector2D(120.0, 40.0), 12.0, A, Error));
	TestTrue(TEXT("群れ B を足せる"), EvsWorldEdit::AddEnemyGroup(Doc, TEXT("mon_003"), 10, FVector2D(-60.5, 180.25), 10.0, B, Error));
	TestTrue(TEXT("ID が付く（種類の頭 ENM-）"), A.StartsWith(TEXT("ENM-")) && B.StartsWith(TEXT("ENM-")) && A != B);

	TArray<FString> Errors;
	const bool bSaved = EvsWorldDocIO::Save(Dir, Doc, Errors);
	if (!TestTrue(FString::Printf(TEXT("書ける %s"), *FString::Join(Errors, TEXT(" / "))), bSaved))
	{
		return false;
	}
	TestTrue(TEXT("群れがあれば enemies.json ができる"), FPaths::FileExists(Dir / TEXT("enemies.json")));
	FString Text;
	FFileHelper::LoadFileToString(Text, *(Dir / TEXT("enemies.json")));
	TestTrue(TEXT("enemies.json に敵の種類の項目が書かれている"), Text.Contains(TEXT("\"unitType\"")) && Text.Contains(TEXT("mon_003")));

	FEvsWorldDoc Loaded;
	Errors.Reset();
	const bool bLoaded = EvsWorldDocIO::Load(Dir, Loaded, Errors);
	if (!TestTrue(FString::Printf(TEXT("読み直せる %s"), *FString::Join(Errors, TEXT(" / "))), bLoaded))
	{
		return false;
	}
	TestEqual(TEXT("群れの数が同じ"), Loaded.Enemies.Groups.Num(), 2);
	if (Loaded.Enemies.Groups.Num() == 2)
	{
		for (int32 Index = 0; Index < 2; ++Index)
		{
			const FEvsWorldEnemyGroup& X = Doc.Enemies.Groups[Index];
			const FEvsWorldEnemyGroup& Y = Loaded.Enemies.Groups[Index];
			TestTrue(FString::Printf(TEXT("群れ %d の項目が往復で変わらない"), Index),
				X.Id == Y.Id && X.UnitType == Y.UnitType && X.Count == Y.Count && X.Center.Equals(Y.Center, 1e-6) && FMath::IsNearlyEqual(X.SpreadM, Y.SpreadM));
		}
	}
	TestEqual(TEXT("次の番号も往復する"), Loaded.World.NextSerial, Doc.World.NextSerial);

	// 群れを全部消して書き直すと、古い enemies.json は消える。
	Doc.Enemies.Groups.Reset();
	Errors.Reset();
	TestTrue(TEXT("群れの無い文書を書ける"), EvsWorldDocIO::Save(Dir, Doc, Errors));
	TestFalse(TEXT("群れが無ければ、古い enemies.json を消す"), FPaths::FileExists(Dir / TEXT("enemies.json")));
	FEvsWorldDoc Empty;
	Errors.Reset();
	TestTrue(TEXT("読み直せる"), EvsWorldDocIO::Load(Dir, Empty, Errors));
	TestEqual(TEXT("群れが無い"), Empty.Enemies.Groups.Num(), 0);

	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

// 古い世界（enemies.json の無い世界）：そのまま読め、書いても enemies.json を足さない（ほかのファイルの形も変えない）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEweOldWorldTest, "Evs.Core.WorldEnemies.OldWorldCompat", EweFlags)
bool FEvsEweOldWorldTest::RunTest(const FString& Parameters)
{
	const FString SourceDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("T1"));
	TestFalse(TEXT("正本 T1 に enemies.json は無い"), FPaths::FileExists(SourceDir / TEXT("enemies.json")));
	FEvsWorldDoc Doc;
	TArray<FString> Errors;
	const bool bLoadedOld = EvsWorldDocIO::Load(SourceDir, Doc, Errors);
	if (!TestTrue(FString::Printf(TEXT("古い世界 T1 をそのまま読める %s"), *FString::Join(Errors, TEXT(" / "))), bLoadedOld))
	{
		return false;
	}
	TestEqual(TEXT("項目が無い世界は、群れ 0"), Doc.Enemies.Groups.Num(), 0);
	TestEqual(TEXT("文書の版は 1 のまま"), Doc.World.FormatVersion, 1);

	// 別の場所へ書いても enemies.json は出ず、ファイルの一覧は T1 と同じ。
	const FString Dir = EweOutDir(TEXT("OldWorld"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	Errors.Reset();
	TestTrue(TEXT("別の場所へ書ける"), EvsWorldDocIO::Save(Dir, Doc, Errors));
	TestFalse(TEXT("群れの無い世界を書いても enemies.json は出ない"), FPaths::FileExists(Dir / TEXT("enemies.json")));
	const TArray<FString> Before = EweListFiles(SourceDir);
	const TArray<FString> After = EweListFiles(Dir);
	TestEqual(TEXT("書き出したファイルの一覧が、T1 と同じ"), FString::Join(After, TEXT(",")), FString::Join(Before, TEXT(",")));
	FString OriginalWorldJson, WrittenWorldJson;
	FFileHelper::LoadFileToString(OriginalWorldJson, *(SourceDir / TEXT("world.json")));
	FFileHelper::LoadFileToString(WrittenWorldJson, *(Dir / TEXT("world.json")));
	TestFalse(TEXT("world.json に敵の群れの項目を足していない"), WrittenWorldJson.Contains(TEXT("enemies")) || WrittenWorldJson.Contains(TEXT("Enemies")));
	TestEqual(TEXT("world.json の版の項目が同じ"), WrittenWorldJson.Contains(TEXT("\"formatVersion\": 1")), OriginalWorldJson.Contains(TEXT("\"formatVersion\": 1")));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

// 形の制約（Validate）：数 0 以下・散らばりが負・種類が空・世界の外・ID の重複は、書けず読めない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEweValidateTest, "Evs.Core.WorldEnemies.Validate", EweFlags)
bool FEvsEweValidateTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Good = EweMakeDoc();
	FString Id, Error;
	EvsWorldEdit::AddEnemyGroup(Good, TEXT("mon_001"), 3, FVector2D(10.0, 10.0), 5.0, Id, Error);
	TArray<FString> Errors;
	TestTrue(TEXT("正しい群れは通る"), EvsWorldDocOps::Validate(Good, Errors));

	auto Rejects = [&](const TCHAR* What, TFunctionRef<void(FEvsWorldEnemyGroup&)> Break, const TCHAR* Needle)
	{
		FEvsWorldDoc Bad = Good;
		Break(Bad.Enemies.Groups[0]);
		TArray<FString> BadErrors;
		const bool bValid = EvsWorldDocOps::Validate(Bad, BadErrors);
		TestFalse(FString::Printf(TEXT("%s：断る"), What), bValid);
		TestTrue(FString::Printf(TEXT("%s：理由に %s が出る（%s）"), What, Needle, *FString::Join(BadErrors, TEXT(" / "))), FString::Join(BadErrors, TEXT(" / ")).Contains(Needle));
		TArray<FString> SaveErrors;
		const FString Dir = EweOutDir(TEXT("Rejected"));
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		TestFalse(FString::Printf(TEXT("%s：書くのも断る"), What), EvsWorldDocIO::Save(Dir, Bad, SaveErrors));
		TestFalse(FString::Printf(TEXT("%s：断ったときは enemies.json を書かない"), What), FPaths::FileExists(Dir / TEXT("enemies.json")));
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
	};
	Rejects(TEXT("数が 0"), [](FEvsWorldEnemyGroup& G) { G.Count = 0; }, TEXT("count"));
	Rejects(TEXT("数が負"), [](FEvsWorldEnemyGroup& G) { G.Count = -4; }, TEXT("count"));
	Rejects(TEXT("散らばりが負"), [](FEvsWorldEnemyGroup& G) { G.SpreadM = -1.0; }, TEXT("spreadM"));
	Rejects(TEXT("種類が空"), [](FEvsWorldEnemyGroup& G) { G.UnitType.Reset(); }, TEXT("unitType"));
	Rejects(TEXT("世界の外"), [](FEvsWorldEnemyGroup& G) { G.Center = FVector2D(2100.0, 0.0); }, TEXT("世界の範囲の外"));
	Rejects(TEXT("位置が数でない"), [](FEvsWorldEnemyGroup& G) { G.Center.X = NAN; }, TEXT("center.x"));

	// ID の重複。
	FEvsWorldDoc Dup = Good;
	FEvsWorldEnemyGroup Copy = Dup.Enemies.Groups[0];
	Dup.Enemies.Groups.Add(Copy);
	Errors.Reset();
	TestFalse(TEXT("ID の重複は断る"), EvsWorldDocOps::Validate(Dup, Errors));
	return true;
}

// 編集操作：足す・動かす・変える・消す。失敗したら文書は変わらない。ID は欠番にして再利用しない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEweEditTest, "Evs.Core.WorldEnemies.Edit", EweFlags)
bool FEvsEweEditTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc = EweMakeDoc();
	FString A, B, C, Error;
	TestTrue(TEXT("足せる"), EvsWorldEdit::AddEnemyGroup(Doc, TEXT("mon_001"), 12, FVector2D(120.0004, 40.0), 12.0, A, Error));
	TestEqual(TEXT("群れが 1 つ"), Doc.Enemies.Groups.Num(), 1);
	TestTrue(TEXT("位置は mm に丸める"), Doc.Enemies.Groups[0].Center.Equals(FVector2D(120.0, 40.0), 1e-9));
	TestEqual(TEXT("番号が進む"), Doc.World.NextSerial, 2);

	// 断られる足し方：文書が変わらない（番号も進まない）。
	const FEvsWorldDoc Snapshot = Doc;
	auto Unchanged = [&](const TCHAR* What)
	{
		TestEqual(FString::Printf(TEXT("%s：群れの数が変わらない"), What), Doc.Enemies.Groups.Num(), Snapshot.Enemies.Groups.Num());
		TestEqual(FString::Printf(TEXT("%s：番号が進まない"), What), Doc.World.NextSerial, Snapshot.World.NextSerial);
		TestFalse(FString::Printf(TEXT("%s：理由が出る"), What), Error.IsEmpty());
		Error.Reset();
	};
	TestFalse(TEXT("数 0 は断る"), EvsWorldEdit::AddEnemyGroup(Doc, TEXT("mon_001"), 0, FVector2D(0.0, 0.0), 5.0, C, Error));
	Unchanged(TEXT("数 0"));
	TestFalse(TEXT("数が負は断る"), EvsWorldEdit::AddEnemyGroup(Doc, TEXT("mon_001"), -3, FVector2D(0.0, 0.0), 5.0, C, Error));
	Unchanged(TEXT("数が負"));
	TestFalse(TEXT("種類が空は断る"), EvsWorldEdit::AddEnemyGroup(Doc, TEXT(""), 3, FVector2D(0.0, 0.0), 5.0, C, Error));
	Unchanged(TEXT("種類が空"));
	TestFalse(TEXT("散らばりが負は断る"), EvsWorldEdit::AddEnemyGroup(Doc, TEXT("mon_001"), 3, FVector2D(0.0, 0.0), -5.0, C, Error));
	Unchanged(TEXT("散らばりが負"));
	TestFalse(TEXT("世界の外は断る"), EvsWorldEdit::AddEnemyGroup(Doc, TEXT("mon_001"), 3, FVector2D(2017.0, 0.0), 5.0, C, Error));
	Unchanged(TEXT("世界の外"));
	TestTrue(TEXT("世界の端（ちょうど）は置ける"), EvsWorldEdit::AddEnemyGroup(Doc, TEXT("mon_001"), 1, FVector2D(2016.0, -2016.0), 0.0, C, Error));
	TestEqual(TEXT("散らばり 0 の群れも足せる"), Doc.Enemies.Groups.Num(), 2);

	// 動かす。
	TestTrue(TEXT("動かせる"), EvsWorldEdit::MoveEnemyGroup(Doc, A, FVector2D(-300.0, 250.0), Error));
	TestTrue(TEXT("動いた"), Doc.Enemies.Groups[0].Center.Equals(FVector2D(-300.0, 250.0)));
	TestTrue(TEXT("種類と数は変わらない"), Doc.Enemies.Groups[0].UnitType == TEXT("mon_001") && Doc.Enemies.Groups[0].Count == 12);
	TestFalse(TEXT("世界の外へは動かせない"), EvsWorldEdit::MoveEnemyGroup(Doc, A, FVector2D(0.0, 5000.0), Error));
	TestTrue(TEXT("断られたら動かない"), Doc.Enemies.Groups[0].Center.Equals(FVector2D(-300.0, 250.0)));
	Error.Reset();
	TestFalse(TEXT("無い ID は動かせない"), EvsWorldEdit::MoveEnemyGroup(Doc, TEXT("ENM-999999"), FVector2D(0.0, 0.0), Error));
	TestFalse(TEXT("理由が出る"), Error.IsEmpty());
	Error.Reset();

	// 種類と数を変える（入っている物だけ）。
	EvsWorldEdit::FEnemyGroupSettings Settings;
	Settings.UnitType = FString(TEXT("mon_005"));
	Settings.Count = 4;
	TestTrue(TEXT("種類と数を変えられる"), EvsWorldEdit::SetEnemyGroup(Doc, A, Settings, Error));
	TestTrue(TEXT("種類が変わった"), Doc.Enemies.Groups[0].UnitType == TEXT("mon_005"));
	TestEqual(TEXT("数が変わった"), Doc.Enemies.Groups[0].Count, 4);
	TestTrue(TEXT("入れなかった散らばりは変わらない"), FMath::IsNearlyEqual(Doc.Enemies.Groups[0].SpreadM, 12.0));
	EvsWorldEdit::FEnemyGroupSettings OnlySpread;
	OnlySpread.SpreadM = 3.5;
	TestTrue(TEXT("散らばりだけ変えられる"), EvsWorldEdit::SetEnemyGroup(Doc, A, OnlySpread, Error));
	TestTrue(TEXT("散らばりが変わり、種類と数は残る"), FMath::IsNearlyEqual(Doc.Enemies.Groups[0].SpreadM, 3.5) && Doc.Enemies.Groups[0].Count == 4 && Doc.Enemies.Groups[0].UnitType == TEXT("mon_005"));
	EvsWorldEdit::FEnemyGroupSettings ZeroCount;
	ZeroCount.Count = 0;
	TestFalse(TEXT("数を 0 にはできない"), EvsWorldEdit::SetEnemyGroup(Doc, A, ZeroCount, Error));
	TestEqual(TEXT("断られたら数は変わらない"), Doc.Enemies.Groups[0].Count, 4);
	Error.Reset();
	TestFalse(TEXT("無い ID は変えられない"), EvsWorldEdit::SetEnemyGroup(Doc, TEXT("ENM-999999"), Settings, Error));
	Error.Reset();

	// 消す。ID は再利用しない。
	TestTrue(TEXT("消せる"), EvsWorldEdit::RemoveEnemyGroup(Doc, A, Error));
	TestEqual(TEXT("1 つ減る"), Doc.Enemies.Groups.Num(), 1);
	TestFalse(TEXT("消した ID はもう無い"), EvsWorldEdit::RemoveEnemyGroup(Doc, A, Error));
	Error.Reset();
	FString D;
	TestTrue(TEXT("また足せる"), EvsWorldEdit::AddEnemyGroup(Doc, TEXT("mon_001"), 2, FVector2D(0.0, 0.0), 1.0, D, Error));
	TestTrue(TEXT("消した ID を再利用しない"), D != A && D != B);

	TArray<FString> Errors;
	TestTrue(FString::Printf(TEXT("編集の後も文書の制約を満たす %s"), *FString::Join(Errors, TEXT(" / "))), EvsWorldDocOps::Validate(Doc, Errors));
	return true;
}

// 検査：種類が図鑑に無い・数・世界の外は誤り。町の円の中は注意（断らない）。種類の一覧を読めないときは未確認を知らせる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEweCheckTest, "Evs.Core.WorldEnemies.Check", EweFlags)
bool FEvsEweCheckTest::RunTest(const FString& Parameters)
{
	// 本物の unit_types.json から図鑑の敵を読む。
	TArray<FEvsEnemyTypeInfo> Known;
	FString Error;
	const bool bRead = EvsWorldEnemies::ReadEnemyTypes(EvsWorldEnemies::DefaultUnitTypesPath(), Known, Error);
	if (!TestTrue(FString::Printf(TEXT("unit_types.json を読める %s"), *Error), bRead))
	{
		return false;
	}
	TestTrue(TEXT("図鑑の敵 mon_001 がある"), Known.ContainsByPredicate([](const FEvsEnemyTypeInfo& T) { return T.Id == TEXT("mon_001"); }));
	TestFalse(TEXT("主人公（味方）は図鑑の敵に入らない"), Known.ContainsByPredicate([](const FEvsEnemyTypeInfo& T) { return T.Id == TEXT("hero"); }));
	TestTrue(TEXT("図鑑の敵が 1 つ以上ある"), Known.Num() > 0);

	FEvsWorldDoc Doc = EweMakeDoc();
	FString Town, Inside, Outside, Unknown;
	TestTrue(TEXT("町を足せる"), EvsWorldEdit::AddTown(Doc, FVector2D(-800.0, 0.0), 100.0, Town, Error));
	if (Doc.Towns.Num() != 1)
	{
		return false;
	}
	const FVector2D TownCenter = Doc.Towns[0].Center;
	TestTrue(TEXT("町の円の中に足せる（断らない）"), EvsWorldEdit::AddEnemyGroup(Doc, TEXT("mon_001"), 3, TownCenter, 5.0, Inside, Error));
	TestTrue(TEXT("町の外へ足せる"), EvsWorldEdit::AddEnemyGroup(Doc, TEXT("mon_003"), 3, FVector2D(0.0, 600.0), 5.0, Outside, Error));
	TestTrue(TEXT("図鑑に無い種類も、編集では足せる（検査で誤りになる）"), EvsWorldEdit::AddEnemyGroup(Doc, TEXT("no_such_monster"), 3, FVector2D(500.0, 500.0), 5.0, Unknown, Error));

	const TArray<FEvsCheckIssue> Issues = EvsWorldEnemies::Check(Doc, &Known);
	TestTrue(TEXT("図鑑に無い種類は誤り（CHK-E1）"), EweHasIssue(Issues, TEXT("CHK-E1"), EEvsCheckSeverity::Error, Unknown));
	TestTrue(TEXT("町の円の中は注意（CHK-E4）"), EweHasIssue(Issues, TEXT("CHK-E4"), EEvsCheckSeverity::Warning, Inside));
	TestFalse(TEXT("町の円の中は誤りにしない"), EweHasIssue(Issues, TEXT("CHK-E4"), EEvsCheckSeverity::Error, Inside));
	TestFalse(TEXT("町の外の群れには何も出ない"), Issues.ContainsByPredicate([&Outside](const FEvsCheckIssue& I) { return I.TargetId == Outside; }));
	TestEqual(TEXT("誤りはちょうど 1 件（種類）"), EweCountErrors(Issues), 1);
	const FEvsCheckIssue* Warned = Issues.FindByPredicate([](const FEvsCheckIssue& I) { return I.CheckId == TEXT("CHK-E4"); });
	TestTrue(TEXT("注意に、町の ID と位置が付く"), Warned && Warned->RelatedIds.Contains(Town) && Warned->bHasLocation);
	// 同じ入力から、同じ並びの結果になる。
	const TArray<FEvsCheckIssue> Again = EvsWorldEnemies::Check(Doc, &Known);
	bool bSame = Again.Num() == Issues.Num();
	for (int32 Index = 0; bSame && Index < Issues.Num(); ++Index)
	{
		bSame = Issues[Index].ToString() == Again[Index].ToString();
	}
	TestTrue(TEXT("同じ入力から同じ結果が返る"), bSame);

	// 町の円の境目（ちょうど半径）は円の中。外へ出ると注意が消える。
	{
		FEvsWorldDoc Edge = EweMakeDoc();
		FString EdgeTown, OnEdge, JustOut;
		EvsWorldEdit::AddTown(Edge, FVector2D(-800.0, 0.0), 100.0, EdgeTown, Error);
		const FVector2D Center = Edge.Towns[0].Center;
		EvsWorldEdit::AddEnemyGroup(Edge, TEXT("mon_001"), 1, Center + FVector2D(0.0, 100.0), 0.0, OnEdge, Error);
		EvsWorldEdit::AddEnemyGroup(Edge, TEXT("mon_001"), 1, Center + FVector2D(0.0, 100.5), 0.0, JustOut, Error);
		const TArray<FEvsCheckIssue> EdgeIssues = EvsWorldEnemies::Check(Edge, &Known);
		TestTrue(TEXT("ちょうど半径の位置は町の円の中"), EweHasIssue(EdgeIssues, TEXT("CHK-E4"), EEvsCheckSeverity::Warning, OnEdge));
		TestFalse(TEXT("半径の外は町の円の外"), EweHasIssue(EdgeIssues, TEXT("CHK-E4"), EEvsCheckSeverity::Warning, JustOut));
	}

	// 数と世界の外は、文書を直接こわして確かめる（編集では作れない）。
	{
		FEvsWorldDoc Bad = Doc;
		Bad.Enemies.Groups[1].Count = 0;
		Bad.Enemies.Groups[1].Center = FVector2D(5000.0, 0.0);
		const TArray<FEvsCheckIssue> BadIssues = EvsWorldEnemies::Check(Bad, &Known);
		TestTrue(TEXT("数が 0 以下は誤り（CHK-E2）"), EweHasIssue(BadIssues, TEXT("CHK-E2"), EEvsCheckSeverity::Error, Outside));
		TestTrue(TEXT("世界の外は誤り（CHK-E3）"), EweHasIssue(BadIssues, TEXT("CHK-E3"), EEvsCheckSeverity::Error, Outside));
	}

	// 種類の一覧を読めなかったとき：種類は確かめられないので、未確認を注意として 1 件だけ知らせる（合格に数えない）。
	{
		const TArray<FEvsCheckIssue> NoList = EvsWorldEnemies::Check(Doc, nullptr);
		TestEqual(TEXT("一覧なしでも、種類の誤りは出さない（確かめていない）"), EweCountErrors(NoList), 0);
		int32 NotChecked = 0;
		for (const FEvsCheckIssue& Issue : NoList)
		{
			NotChecked += Issue.CheckId == TEXT("CHK-E1") && Issue.Severity == EEvsCheckSeverity::Warning ? 1 : 0;
		}
		TestEqual(TEXT("確かめられなかったことを 1 件知らせる"), NotChecked, 1);
	}

	// 群れが無い文書は、何も出さない（一覧を読めなくても）。
	TestEqual(TEXT("群れが無ければ検査は空"), EvsWorldEnemies::Check(EweMakeDoc(), nullptr).Num(), 0);
	return true;
}

// 図鑑の敵の読み方：team が Enemy（大小を問わない）か、team の欄が無いものが敵。味方は除く。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEweReadTypesTest, "Evs.Core.WorldEnemies.ReadTypes", EweFlags)
bool FEvsEweReadTypesTest::RunTest(const FString& Parameters)
{
	const FString Dir = EweOutDir(TEXT("ReadTypes"));
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	IFileManager::Get().MakeDirectory(*Dir, true);
	const FString Path = Dir / TEXT("unit_types.json");
	const FString Json = TEXT("{ \"types\": [ { \"id\": \"a\", \"name\": \"敵A\", \"team\": \"Enemy\" }, { \"id\": \"b\", \"name\": \"味方B\", \"team\": \"Ally\" }, { \"id\": \"c\", \"name\": \"欄なしC\" }, { \"id\": \"d\", \"team\": \"enemy\" }, { \"name\": \"idなし\" } ] }");
	if (!TestTrue(TEXT("試験の一覧を書ける"), FFileHelper::SaveStringToFile(Json, *Path)))
	{
		return false;
	}
	TArray<FEvsEnemyTypeInfo> Types;
	FString Error;
	TestTrue(TEXT("読める"), EvsWorldEnemies::ReadEnemyTypes(Path, Types, Error));
	TestEqual(TEXT("敵は 3 つ（A・欄なしの C・小文字の enemy の D）"), Types.Num(), 3);
	if (Types.Num() == 3)
	{
		TestTrue(TEXT("ファイルの並びのまま"), Types[0].Id == TEXT("a") && Types[1].Id == TEXT("c") && Types[2].Id == TEXT("d"));
		TestEqual(TEXT("名前も読む"), Types[0].Name, FString(TEXT("敵A")));
	}
	TArray<FEvsEnemyTypeInfo> Missing;
	TestFalse(TEXT("無いファイルは読めない"), EvsWorldEnemies::ReadEnemyTypes(Dir / TEXT("none.json"), Missing, Error));
	TestFalse(TEXT("理由が出る"), Error.IsEmpty());
	TestEqual(TEXT("読めないときは空"), Missing.Num(), 0);
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}

// 間隔を広げると、群れの位置も町や川と同じ倍率で動く（数・種類・散らばりは変わらない）。外周を足すときは位置を変えない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEweExpandTest, "Evs.Core.WorldEnemies.Expand", EweFlags)
bool FEvsEweExpandTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc = EweMakeDoc();
	FString Id, Error;
	EvsWorldEdit::AddEnemyGroup(Doc, TEXT("mon_001"), 7, FVector2D(100.0, -200.0), 9.0, Id, Error);
	FEvsWorldDoc Border = Doc;
	TestTrue(TEXT("外周を足せる"), EvsWorldScale::ExpandBorder(Border, 8064, Error));
	TestTrue(TEXT("外周を足しても群れの位置は同じ"), Border.Enemies.Groups[0].Center.Equals(FVector2D(100.0, -200.0)));
	FEvsWorldDoc Spacing = Doc;
	TestTrue(TEXT("間隔を広げられる"), EvsWorldScale::ExpandSpacing(Spacing, 2, Error));
	TestEqual(TEXT("世界が 2 倍"), Spacing.World.SizeM, 8064);
	TestTrue(TEXT("群れの位置が 2 倍"), Spacing.Enemies.Groups[0].Center.Equals(FVector2D(200.0, -400.0)));
	TestTrue(TEXT("数・種類・散らばりは変わらない"), Spacing.Enemies.Groups[0].Count == 7 && Spacing.Enemies.Groups[0].UnitType == TEXT("mon_001") && FMath::IsNearlyEqual(Spacing.Enemies.Groups[0].SpreadM, 9.0));
	TArray<FString> Errors;
	TestTrue(TEXT("広げた後も文書の制約を満たす"), EvsWorldDocOps::Validate(Spacing, Errors));
	return true;
}

#endif
