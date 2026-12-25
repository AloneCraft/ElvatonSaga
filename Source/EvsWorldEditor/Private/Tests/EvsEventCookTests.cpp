// 配布物へ入れるシーケンスの一覧（DEC-291、手引き 42）の試験。
// GameData の写し（Work/Scratch/EventCookTest）に試しの台本を足し、一覧に入る物と入らない物を見る（正本は書き換えない）。
// 書き出した物に本当に入ったかは、Tools/package.bat を流して手で確かめる。
#include "Misc/AutomationTest.h"
#include "EvsEventCook.h"
#include "EvsEvents.h"
#include "EvsGameSubsystems.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsEckFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventCookListTest, "Evs.Editor.EventCook.List", EvsEckFlags)
bool FEvsEventCookListTest::RunTest(const FString& Parameters)
{
	const FString Scratch = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work/Scratch/EventCookTest"));
	const FString Dir = Scratch / TEXT("GameData");
	IPlatformFile& Disk = FPlatformFileManager::Get().GetPlatformFile();
	Disk.DeleteDirectoryRecursively(*Scratch);
	Disk.CreateDirectoryTree(*Dir);
	Disk.CopyDirectoryTree(*Dir, *UEvsMasterDataSubsystem::GetGameDataDirectory(), true);
	const FString Root = EvsEvent::CinematicRoot();

	// いまの台本だけ：映像が 1 つも無くても、誤りにせず、入れる物が空になるだけ。
	const EvsEventCook::FCinematicList None = EvsEventCook::MakeList(Dir, [](const FString&) { return false; });
	TestEqual(TEXT("映像が 1 つも無ければ、入れる物は無い"), None.Packages.Num(), 0);
	TestEqual(TEXT("映像が無いことは、誤りにしない"), None.Errors.Num(), 0);
	// 第 1 章の映像 3 本は、台本でなく章のデータ（chapters.json。DEC-445）が指す。
	const TArray<FString> ChapterFilms = { Root + TEXT("LS_Evs01_FerryDiscovery"), Root + TEXT("LS_Evs01_LakeReveal"), Root + TEXT("LS_Evs01_MarketMorning") };
	for (const FString& Film : ChapterFilms)
	{
		TestTrue(FString::Printf(TEXT("章が指す %s は、まだ無ければ名前を残す"), *Film), None.Missing.ContainsByPredicate([&Film](const FString& Path) { return Path.StartsWith(Film + TEXT(".")); }));
	}

	// 試しの台本：上の段・もしの中・場合の中・どれでもなければの中・置き場の外・同じ映像を別の書き方で・まだ無い映像。台詞の文にも名前を書く。
	const FString Text = TEXT(
		"{\n"
		"  \"id\": \"ev_cooktest\",\n"
		"  \"start\": { \"by\": [\"use\"], \"who\": \"talker_a\" },\n"
		"  \"do\": [\n"
		"    { \"say\": \"l1\", \"text\": \"\\\"playCinematic\\\": \\\"SEQ_CookInText\\\"\" },\n"
		"    { \"playCinematic\": \"SEQ_CookTop\" },\n"
		"    { \"playCinematic\": \"/Game/Evs/Art/Ground/Sequences/SEQ_CookTop.SEQ_CookTop\" },\n"
		"    { \"if\": \"event.ev_none\", \"then\": [ { \"playCinematic\": \"Tower/SEQ_CookThen\" } ], \"else\": [ { \"playCinematic\": \"/Game/Other/SEQ_CookFar\" } ] },\n"
		"    { \"choose\": [ { \"when\": \"event.ev_none\", \"do\": [ { \"playCinematic\": \"SEQ_CookCase\" } ] }, { \"else\": [ { \"playCinematic\": \"SEQ_CookNone\" } ] } ] }\n"
		"  ]\n"
		"}\n");
	const FString File = Dir / TEXT("events/ev_cooktest.event.json");
	FFileHelper::SaveStringToFile(Text, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	auto HasTestAsset = [](const FString& ObjectPath) { return ObjectPath.Contains(TEXT("SEQ_Cook")) && !ObjectPath.Contains(TEXT("SEQ_CookNone")); };
	const EvsEventCook::FCinematicList List = EvsEventCook::MakeList(Dir, HasTestAsset);
	for (const FString& Message : List.Errors)
	{
		AddError(Message);
	}
	TArray<FString> Want = { TEXT("/Game/Other/SEQ_CookFar"), Root + TEXT("SEQ_CookCase"), Root + TEXT("SEQ_CookTop"), Root + TEXT("Tower/SEQ_CookThen") };
	Want.Sort();
	TestTrue(FString::Printf(TEXT("台本が指す映像だけが、1 つずつ入る（%s）"), *FString::Join(List.Packages, TEXT("、"))), List.Packages == Want);
	TestTrue(TEXT("まだ無い映像は、入れずに名前を残す"), List.Missing.Contains(Root + TEXT("SEQ_CookNone.SEQ_CookNone")));

	// 壊れた台本：その台本の映像は入らないが、止まらない。
	FFileHelper::SaveStringToFile(TEXT("{ \"id\": \"ev_cooktest\", \"do\": [ { \"playCinematic\": \"SEQ_CookTop\""), *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	const EvsEventCook::FCinematicList Broken = EvsEventCook::MakeList(Dir, HasTestAsset);
	TestTrue(TEXT("壊れた台本の映像は入れず、誤りを残す"), Broken.Packages.Num() == 0 && Broken.Errors.Num() > 0);

	// 台本が 1 つも無い・GameData が無い。
	Disk.DeleteDirectoryRecursively(*(Dir / TEXT("events")));
	TestTrue(TEXT("台本が 1 つも無ければ、章が指す映像だけが入る"), EvsEventCook::MakeList(Dir, [](const FString&) { return true; }).Packages == ChapterFilms);
	const EvsEventCook::FCinematicList Nothing = EvsEventCook::MakeList(Scratch / TEXT("NotThere"), [](const FString&) { return true; });
	TestTrue(TEXT("GameData が無ければ、入れる物は無く、誤りを残す"), Nothing.Packages.Num() == 0 && Nothing.Errors.Num() > 0);
	IFileManager::Get().DeleteDirectory(*Scratch, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventCookAssetTest, "Evs.Editor.EventCook.Asset", EvsEckFlags)
bool FEvsEventCookAssetTest::RunTest(const FString& Parameters)
{
	FString Folder = EvsEvent::CinematicRoot();
	Folder.RemoveFromEnd(TEXT("/"));
	IAssetRegistry* Registry = IAssetRegistry::Get();
	if (!TestNotNull(TEXT("資産の台帳"), Registry))
	{
		return false;
	}
	Registry->ScanPathsSynchronous({ Folder, TEXT("/Engine/BasicShapes") });
	TestFalse(TEXT("無い名前は入れない"), EvsEventCook::IsSequenceAsset(EvsEvent::CinematicObjectPath(TEXT("SEQ_EvsNotThere"))));
	TestFalse(TEXT("資産の場所として読めない名前は入れない"), EvsEventCook::IsSequenceAsset(EvsEvent::CinematicObjectPath(TEXT("/"))));
	TestFalse(TEXT("シーケンスでない資産は入れない"), EvsEventCook::IsSequenceAsset(TEXT("/Engine/BasicShapes/Cube.Cube")));
	TArray<FAssetData> Assets;
	Registry->GetAssetsByPath(FName(*Folder), Assets, true, true);
	int32 Sequences = 0;
	for (const FAssetData& Asset : Assets)
	{
		if (Asset.AssetClassPath == FTopLevelAssetPath(TEXT("/Script/LevelSequence"), TEXT("LevelSequence")))
		{
			++Sequences;
			TestTrue(FString::Printf(TEXT("置き場のシーケンス %s は入れられる"), *Asset.AssetName.ToString()), EvsEventCook::IsSequenceAsset(Asset.GetObjectPathString()));
		}
	}
	AddInfo(FString::Printf(TEXT("置き場のシーケンス：%d 本"), Sequences));

	// 置き場をフォルダーごと入れる設定があると、台本が指さない映像まで入る。
	TArray<FString> AlwaysCook;
	GConfig->GetArray(TEXT("/Script/UnrealEd.ProjectPackagingSettings"), TEXT("DirectoriesToAlwaysCook"), AlwaysCook, GGameIni);
	TestTrue(TEXT("いつも入れるフォルダーの設定を読める"), AlwaysCook.Num() > 0);
	for (const FString& Entry : AlwaysCook)
	{
		FString Path;
		FParse::Value(*Entry, TEXT("Path="), Path);
		TestFalse(FString::Printf(TEXT("映像の置き場を、フォルダーごと入れない（%s）"), *Entry), Path.IsEmpty() || (Folder + TEXT("/")).StartsWith(Path + TEXT("/")));
	}
	return true;
}

#endif
