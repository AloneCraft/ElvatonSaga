// 全再生成の計測（DEC-374(7)・377(8)）：段階ごとの秒、保存しないこと、記録の中身、前の記録を消さないこと。
// 画面なしで流すので、高さの書き込みは省く（本物の計測は Evs.MeasureBuildWorld）。
#include "Misc/AutomationTest.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "EvsWorldEditorSubsystem.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldBuildTimingTest, "Evs.Editor.WorldBuildTiming", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEvsWorldBuildTimingTest::RunTest(const FString& Parameters)
{
	UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("サブシステム"), Subsystem))
	{
		return false;
	}
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work/Scratch/world_build_timing_test"));
	IFileManager& Files = IFileManager::Get();
	Files.DeleteDirectory(*Dir, false, true);
	const FString World = TEXT("T1");
	const FString LevelFile = FPackageName::LongPackageNameToFilename(UEvsWorldEditorSubsystem::GetWorldLevelPath(World), FPackageName::GetMapPackageExtension());
	const FString DocFile = UEvsWorldEditorSubsystem::GetWorldDirectory(World) / TEXT("world.json");
	const FDateTime LevelBefore = Files.GetTimeStamp(*LevelFile);
	const FDateTime DocBefore = Files.GetTimeStamp(*DocFile);

	FString First, Second, Summary;
	TArray<FString> Errors;
	TestTrue(FString::Printf(TEXT("1 回目の計測（%s）"), *FString::Join(Errors, TEXT("、"))), Subsystem->MeasureBuildWorld(World, false, Dir, First, Summary, Errors));
	TestTrue(TEXT("2 回目の計測"), Subsystem->MeasureBuildWorld(World, false, Dir, Second, Summary, Errors));
	AddInfo(Summary);
	TArray<FString> Found;
	Files.FindFiles(Found, *(Dir / TEXT("*.json")), true, false);
	TestTrue(TEXT("続けて測っても、前の記録が残る"), First != Second && Found.Num() == 2);
	TestTrue(TEXT("レベルも世界のデータも書かない"), Files.GetTimeStamp(*LevelFile) == LevelBefore && Files.GetTimeStamp(*DocFile) == DocBefore);

	FString Text;
	TSharedPtr<FJsonObject> Root;
	if (TestTrue(TEXT("記録を読み直せる"), FFileHelper::LoadFileToString(Text, *First) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid()))
	{
		TestEqual(TEXT("世界の名前"), Root->GetStringField(TEXT("world")), World);
		TestTrue(TEXT("大きさ・計画の印・時刻"), Root->GetNumberField(TEXT("sizeM")) > 0.0 && !Root->GetStringField(TEXT("planHash")).IsEmpty() && !Root->GetStringField(TEXT("at")).IsEmpty());
		TestEqual(TEXT("小さな世界は、合否を付けない"), Root->GetStringField(TEXT("verdict")), FString(TEXT("not_judged")));
		TestTrue(TEXT("機械の名前"), !Root->GetObjectField(TEXT("environment"))->GetStringField(TEXT("cpu")).IsEmpty());
		const TSharedPtr<FJsonObject> Seconds = Root->GetObjectField(TEXT("seconds"));
		double Sum = 0.0;
		for (const TCHAR* Name : { TEXT("plan"), TEXT("height"), TEXT("merge"), TEXT("actors") })
		{
			const double Value = Seconds->GetNumberField(Name);
			TestTrue(FString::Printf(TEXT("%s は 0 以上"), Name), Value >= 0.0);
			Sum += Value;
		}
		const double Apply = Seconds->GetNumberField(TEXT("apply"));
		TestTrue(TEXT("計画に時間がかかっている"), Seconds->GetNumberField(TEXT("plan")) > 0.0);
		TestTrue(FString::Printf(TEXT("合計は段階の和より小さくない（和 %.3f・反映 %.3f・合計 %.3f）"), Sum, Apply, Seconds->GetNumberField(TEXT("total"))),
			Apply + 0.001 >= Sum && Seconds->GetNumberField(TEXT("total")) + 0.001 >= Apply);
	}
	// 合否は、南の世界を地形まで作ったときだけ付く（DEC-457）。
	TestEqual(TEXT("ちょうど 120 秒は合格"), UEvsWorldEditorSubsystem::JudgeBuildWorld(TEXT("W1"), true, 120.0), FString(TEXT("pass")));
	TestEqual(TEXT("120 秒を超えたら不合格"), UEvsWorldEditorSubsystem::JudgeBuildWorld(TEXT("W1"), true, 120.1), FString(TEXT("fail")));
	TestEqual(TEXT("地形を作らない回は、判定しない"), UEvsWorldEditorSubsystem::JudgeBuildWorld(TEXT("W1"), false, 10.0), FString(TEXT("not_judged")));
	TestEqual(TEXT("ほかの世界は、判定しない"), UEvsWorldEditorSubsystem::JudgeBuildWorld(TEXT("W2"), true, 500.0), FString(TEXT("not_judged")));
	Subsystem->ClearGenerated();
	Files.DeleteDirectory(*Dir, false, true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
