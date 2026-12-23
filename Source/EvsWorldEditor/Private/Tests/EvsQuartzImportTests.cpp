// Quartz の取り込みの一覧（Tools/quartz_pick.txt）の試験。一覧の読みと、GameData/audio.json の素材の指定との食い違いが無いこと。
// 取り込みそのもの（コマンドレット EvsImportQuartz）は、元のプロジェクトのファイルが要るので、台本 Work/Scratch/import_quartz.sh で主が実行して確かめる。
#include "Misc/AutomationTest.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "EvsQuartzImport.h"
#include "EvsAudioTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsQuartzFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQuartzPickTest, "Evs.Editor.QuartzPick", EvsQuartzFlags)
bool FEvsQuartzPickTest::RunTest(const FString& Parameters)
{
	using namespace EvsQuartzImport;
	// 一覧の読み。
	{
		TArray<FEntry> Entries;
		TArray<FString> Errors;
		const FString Good = TEXT("# 説明\n\nA-1\t/Game/Music/Audio/Magic/A\tonce\t用途\nB_2\t/Game/Music/Audio/Music/B\tloop\n");
		TestTrue(TEXT("正しい一覧を読める"), ParsePick(Good, Entries, Errors));
		TestEqual(TEXT("行の数（コメントと空行は飛ばす）"), Entries.Num(), 2);
		TestTrue(TEXT("列が読める"), Entries.Num() == 2 && Entries[0].DestName == TEXT("A-1") && !Entries[0].bLoop && Entries[0].Use == TEXT("用途") && Entries[1].bLoop);

		const TCHAR* Bad[] = {
			TEXT("A\t/Game/Music/AdvancedVillagePack/X\tonce\n"),	// 第三者のパック
			TEXT("A\t/Game/Music/Audio/X.X\tonce\n"),				// 物の名前つき
			TEXT("A\t/Game/Music/Audio/\tonce\n"),					// 末尾が /
			TEXT("A b\t/Game/Music/Audio/X\tonce\n"),				// 名前に空白
			TEXT("\t/Game/Music/Audio/X\tonce\n"),					// 名前が空（先頭のタブ）
			TEXT("A\t/Game/Music/Audio/X\trepeat\n"),				// loop でも once でもない
			TEXT("A\t/Game/Music/Audio/X\n"),						// 列が足りない
			TEXT("A\t/Game/Music/Audio/X\tonce\nA\t/Game/Music/Audio/Y\tonce\n"),	// 名前の重複
		};
		for (const TCHAR* Text : Bad)
		{
			TArray<FEntry> Out;
			TArray<FString> Why;
			TestFalse(FString::Printf(TEXT("正しくない一覧は断る「%s」"), *FString(Text).Left(40).Replace(TEXT("\t"), TEXT("<tab>")).Replace(TEXT("\n"), TEXT("<nl>"))), ParsePick(Text, Out, Why));
			TestTrue(TEXT("断った理由が出る"), Why.Num() > 0);
		}
	}

	// 実際の一覧と audio.json。
	{
		FString PickText;
		FString AudioText;
		const FString PickPath = FPaths::ProjectDir() / TEXT("Tools/quartz_pick.txt");
		const FString AudioPath = FPaths::ProjectDir() / TEXT("GameData/audio.json");
		if (!TestTrue(TEXT("一覧（Tools/quartz_pick.txt）を読める"), FFileHelper::LoadFileToString(PickText, *PickPath))
			|| !TestTrue(TEXT("audio.json を読める"), FFileHelper::LoadFileToString(AudioText, *AudioPath)))
		{
			return false;
		}
		TArray<FEntry> Entries;
		TArray<FString> Errors;
		const bool bPickOk = ParsePick(PickText, Entries, Errors);
		TestTrue(FString::Printf(TEXT("実際の一覧に誤りが無い（%s）"), Errors.Num() > 0 ? *Errors[0] : TEXT("")), bPickOk);
		FEvsAudioFile Audio;
		if (!TestTrue(TEXT("audio.json を解釈できる"), FJsonObjectConverter::JsonObjectStringToUStruct(AudioText, &Audio, 0, 0)))
		{
			return false;
		}
		TSet<FString> Used;
		for (const FEvsAudioCueDef& Cue : Audio.Cues)
		{
			// 曲は、このゲームのために作った物（/Game/Evs/Audio/Music）で、Quartz の一覧には載せない（DEC-396）。
			if (Cue.Asset.IsEmpty() || Cue.Asset.StartsWith(TEXT("/Game/Evs/Audio/Music/")))
			{
				continue;
			}
			const FString Package = EvsAudio::AssetPackageOf(Cue.Asset);
			const FString Name = FPackageName::GetShortName(Package);
			const FEntry* Entry = Entries.FindByPredicate([&Name](const FEntry& E) { return E.DestName == Name; });
			TestTrue(FString::Printf(TEXT("音 %s の素材 %s が取り込みの一覧にある"), *Cue.Id.ToString(), *Name), Entry != nullptr);
			TestEqual(FString::Printf(TEXT("音 %s の素材は取り込み先（/Game/Evs/Audio/Quartz）の下"), *Cue.Id.ToString()), Package, FString(TEXT("/Game/Evs/Audio/Quartz/")) + Name);
			if (Entry)
			{
				TestEqual(FString::Printf(TEXT("音 %s：曲だけが繰り返す（loop）"), *Cue.Id.ToString()), Entry->bLoop, Cue.Kind == TEXT("music"));
			}
			Used.Add(Name);
		}
		for (const FEntry& Entry : Entries)
		{
			TestTrue(FString::Printf(TEXT("一覧の %s は、audio.json のどれかの音が使う"), *Entry.DestName), Used.Contains(Entry.DestName));
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
