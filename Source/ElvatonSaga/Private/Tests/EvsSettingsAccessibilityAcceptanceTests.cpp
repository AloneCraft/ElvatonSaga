// 設定の画面とアクセシビリティの受入の試験（仕様書 14.04〜14.13、利用者の決定 2026-12-07）。
// 確かめるもの：設定を閉じる前に取り消せる（開いたときの値へ戻る）・項目ごとに既定へ戻る・字幕が設定で出る／出ない・
// 点滅の強さが設定で変わる・色だけに頼らない印（形と記号）が付く・古い設定のファイルも読める。画面なしで外から見える結果だけを確かめる。
// 確かめないもの：画面での見え方（記号の字形・形の見分けやすさ・点滅が目に優しいか）は手での確認。Delete キーの押下は手での確認。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsWorldTimeSubsystem.h"
#include "EvsAudioTypes.h"
#include "EvsMassTypes.h"
#include "EvsTestTiming.h"
#include "EvsTestParty.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsSettingsA11yAcc
{
	const EAutomationTestFlags SettingsA11yFlags =EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	using EvsTestTiming::FrameSec;	// 共通の刻み（EvsTestTiming.h）

	// 試験用のゲーム世界と設定の仕組み。自動試験の設定は「autotest_」の付いた別のファイル（利用者の設定を上書きしない）。
	struct FA11yRig
	{
		FTestWorldWrapper Wrapper;
		UWorld* World = nullptr;
		UEvsSettingsSubsystem* Settings = nullptr;
		UEvsNoticeSubsystem* Notice = nullptr;
		UEvsAudioSubsystem* Audio = nullptr;

		bool Open(FAutomationTestBase& Test)
		{
			if (!Test.TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
				!Test.TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
			{
				Wrapper.ForwardErrorMessages(&Test);
				Wrapper.DestroyTestWorld(true);
				return false;
			}
			World = Wrapper.GetTestWorld();
			UGameInstance* GameInstance = World->GetGameInstance();
			Settings = GameInstance ? GameInstance->GetSubsystem<UEvsSettingsSubsystem>() : nullptr;
			Notice = GameInstance ? GameInstance->GetSubsystem<UEvsNoticeSubsystem>() : nullptr;
			Audio = GameInstance ? GameInstance->GetSubsystem<UEvsAudioSubsystem>() : nullptr;
			if (!(Test.TestNotNull(TEXT("設定"), Settings) && Test.TestNotNull(TEXT("お知らせ"), Notice) && Test.TestNotNull(TEXT("音の仕組み"), Audio)))
			{
				Close(Test);
				return false;
			}
			Settings->ResetToDefaults();
			Settings->CommitEditSession();
			return true;
		}

		void Close(FAutomationTestBase& Test)
		{
			if (Settings)
			{
				Settings->CommitEditSession();
				Settings->ResetToDefaults();
			}
			IFileManager::Get().Delete(*UEvsSettingsSubsystem::GetSettingsPath(), false, true, true);
			Wrapper.ForwardErrorMessages(&Test);
			Wrapper.DestroyTestWorld(true);
		}

		int32 NoticeCount() const
		{
			TArray<FString> Recent;
			Notice->GetRecent(50, Recent);
			return Recent.Num();
		}

		bool LatestNoticeIs(const FString& Expected) const
		{
			TArray<FString> Recent;
			Notice->GetRecent(1, Recent);
			return Recent.Num() == 1 && Recent[0] == Expected;
		}
	};
}

using namespace EvsSettingsA11yAcc;

// 値の行が増えても、Step・Cycle・ValueText の並びが保たれ、新しい 2 行（字幕・点滅）が動く。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSettingsA11yRowsTest, "Evs.Game.Settings.Acceptance.NewRows", SettingsA11yFlags)
bool FEvsSettingsA11yRowsTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("値の行は 9 つ"), EvsSettings::ValueRowCount, 9);
	TestEqual(TEXT("キーの行は値の行の次から"), EvsSettings::FirstKeyRow(), EvsSettings::ValueRowCount);
	TestEqual(TEXT("「すべて既定に戻す」の次が「取り消して閉じる」"), EvsSettings::CancelRow(), EvsSettings::ResetRow() + 1);
	TestEqual(TEXT("「取り消して閉じる」の次が「題名へ戻る」"), EvsSettings::TitleRow(), EvsSettings::CancelRow() + 1);

	FEvsSettings Settings;
	TestFalse(TEXT("字幕は既定で切る"), Settings.bSubtitles);
	TestEqual(TEXT("点滅の強さは既定でふつう"), Settings.FlashReduce, 0);
	TestTrue(TEXT("字幕の行を ←→ で入れ切りできる"), EvsSettings::Step(Settings, EvsSettings::SubtitleRow, 1) && Settings.bSubtitles
		&& EvsSettings::Step(Settings, EvsSettings::SubtitleRow, -1) && !Settings.bSubtitles);
	TestTrue(TEXT("点滅の行を弱めるへ"), EvsSettings::Step(Settings, EvsSettings::FlashRow, 1) && Settings.FlashReduce == 1);
	TestTrue(TEXT("さらに止めるへ"), EvsSettings::Step(Settings, EvsSettings::FlashRow, 1) && Settings.FlashReduce == 2);
	TestFalse(TEXT("止めるより先は無い"), EvsSettings::Step(Settings, EvsSettings::FlashRow, 1));
	TestTrue(TEXT("クリックで回り、いちばん上の次はふつうへ戻る"), EvsSettings::Cycle(Settings, EvsSettings::FlashRow) && Settings.FlashReduce == 0);
	TestTrue(TEXT("字幕の行の文に値が出る"), EvsSettings::ValueText(Settings, EvsSettings::SubtitleRow).Contains(TEXT("出さない")));
	TestTrue(TEXT("点滅の行の文に値が出る"), EvsSettings::ValueText(Settings, EvsSettings::FlashRow).Contains(TEXT("ふつう")));
	FEvsSettings Odd;
	Odd.FlashReduce = 9;
	EvsSettings::Clamp(Odd);
	TestEqual(TEXT("範囲の外の点滅の値は収まる"), Odd.FlashReduce, 2);
	// 会話の文字の速さ（DEC-291）：既定はふつう。ゆっくり・ふつう・すぐの 3 段。
	TestEqual(TEXT("会話の文字の速さは既定でふつう"), FEvsSettings().TalkSpeed, 1);
	FEvsSettings Talk;
	TestTrue(TEXT("文字の速さを「すぐ」へ"), EvsSettings::Step(Talk, EvsSettings::TalkSpeedRow, 1) && Talk.TalkSpeed == 2 && EvsSettings::ValueText(Talk, EvsSettings::TalkSpeedRow).Contains(TEXT("すぐ")));
	TestFalse(TEXT("「すぐ」より先は無い"), EvsSettings::Step(Talk, EvsSettings::TalkSpeedRow, 1));
	TestTrue(TEXT("クリックで回り、いちばん上の次は「ゆっくり」"), EvsSettings::Cycle(Talk, EvsSettings::TalkSpeedRow) && Talk.TalkSpeed == 0);
	FEvsSettings OddTalk;
	OddTalk.TalkSpeed = 7;
	EvsSettings::Clamp(OddTalk);
	TestEqual(TEXT("範囲の外の文字の速さは収まる"), OddTalk.TalkSpeed, 2);
	TestTrue(TEXT("「取り消して閉じる」の行に文がある"), EvsSettings::ValueText(Settings, EvsSettings::CancelRow()).Contains(TEXT("取り消して")));
	return true;
}

// 項目ごとに既定へ戻る：その行だけが戻り、ほかの行は変わらない。既定の行は「変わらない」を返す。キーの行も戻る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSettingsA11yResetItemTest, "Evs.Game.Settings.Acceptance.ResetItem", SettingsA11yFlags)
bool FEvsSettingsA11yResetItemTest::RunTest(const FString& Parameters)
{
	FEvsSettings Changed;
	Changed.MasterVolume = 40;
	Changed.MusicVolume = 20;
	Changed.SfxVolume = 10;
	Changed.TextSize = 2;
	Changed.CameraSpeed = 150;
	Changed.bInvertY = true;
	Changed.bSubtitles = true;
	Changed.FlashReduce = 2;
	Changed.TalkSpeed = 0;
	FString Error;
	TestTrue(TEXT("一時停止のキーを K にした"), EvsSettings::Bind(Changed, 1, TEXT("K"), Error));

	const FEvsSettings Before = Changed;
	TestTrue(TEXT("全体の音量だけを戻す"), EvsSettings::ResetItem(Changed, 0) && Changed.MasterVolume == FEvsSettings().MasterVolume);
	TestTrue(TEXT("ほかの値は変わらない"), Changed.MusicVolume == Before.MusicVolume && Changed.SfxVolume == Before.SfxVolume && Changed.TextSize == Before.TextSize
		&& Changed.CameraSpeed == Before.CameraSpeed && Changed.bInvertY == Before.bInvertY && Changed.bSubtitles == Before.bSubtitles && Changed.FlashReduce == Before.FlashReduce);
	TestFalse(TEXT("もう既定の行を戻しても「変わらない」"), EvsSettings::ResetItem(Changed, 0));
	for (int32 Row = 1; Row < EvsSettings::ValueRowCount; ++Row)
	{
		TestTrue(*FString::Printf(TEXT("値の行 %d を戻すと変わる"), Row), EvsSettings::ResetItem(Changed, Row));
	}
	TestTrue(TEXT("値の行をすべて戻すと、値は既定と同じ"), Changed.MasterVolume == 100 && Changed.MusicVolume == 80 && Changed.SfxVolume == 80 && Changed.TextSize == 0
		&& Changed.CameraSpeed == 100 && !Changed.bInvertY && !Changed.bSubtitles && Changed.FlashReduce == 0 && Changed.TalkSpeed == 1);
	TestEqual(TEXT("値の行を戻してもキーは残る"), EvsSettings::KeyFor(Changed, 1), FName(TEXT("K")));
	TestTrue(TEXT("キーの行を戻すと、一時停止のキーが既定の P になる"), EvsSettings::ResetItem(Changed, EvsSettings::FirstKeyRow() + 1) && EvsSettings::KeyFor(Changed, 1) == FName(TEXT("P")));
	TestFalse(TEXT("既定のキーの行は「変わらない」"), EvsSettings::ResetItem(Changed, EvsSettings::FirstKeyRow() + 1));
	TestFalse(TEXT("「すべて既定に戻す」の行は項目ではない"), EvsSettings::ResetItem(Changed, EvsSettings::ResetRow()));
	TestFalse(TEXT("範囲の外の行は何もしない"), EvsSettings::ResetItem(Changed, -1) || EvsSettings::ResetItem(Changed, EvsSettings::RowCount() + 3));
	TestTrue(TEXT("同じかどうかを比べられる（キーの並び順は問わない）"), EvsSettings::Same(Changed, FEvsSettings()) && !EvsSettings::Same(Before, Changed));
	return true;
}

// 古い設定のファイル（字幕・点滅の項目が無い）も読め、新しい項目は既定になる。新しい項目はファイルに残って読み戻せる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSettingsA11yOldFileTest, "Evs.Game.Settings.Acceptance.OldFile", SettingsA11yFlags)
bool FEvsSettingsA11yOldFileTest::RunTest(const FString& Parameters)
{
	const FString OldJson = TEXT("{ \"Version\": 1, \"MasterVolume\": 60, \"MusicVolume\": 50, \"SfxVolume\": 40, \"TextSize\": 1, \"CameraSpeed\": 120, \"bInvertY\": true, \"Keys\": { \"potion\": \"J\", \"order_guard\": \"H\", \"pause\": \"K\" } }");
	FEvsSettings Loaded;
	TestTrue(TEXT("古い設定のファイルを読める"), EvsSettings::FromJson(OldJson, Loaded));
	TestTrue(TEXT("古い項目はそのまま（やめた回復薬と「守れ」のキーは捨てる）"), Loaded.Keys.Num() == 1 && Loaded.MasterVolume == 60 && Loaded.TextSize == 1 && Loaded.CameraSpeed == 120 && Loaded.bInvertY && EvsSettings::KeyFor(Loaded, 1) == FName(TEXT("K")));
	TestTrue(TEXT("新しい項目は既定（字幕は切る・点滅はふつう）"), !Loaded.bSubtitles && Loaded.FlashReduce == 0);

	FEvsSettings Source;
	Source.bSubtitles = true;
	Source.FlashReduce = 1;
	FString Json;
	FEvsSettings Round;
	TestTrue(TEXT("新しい項目も書いて読み戻せる"), EvsSettings::ToJson(Source, Json) && EvsSettings::FromJson(Json, Round) && Round.bSubtitles && Round.FlashReduce == 1);
	return true;
}

// 設定を閉じる前に取り消せる：開いたときの値を控え、変えた後に取り消すと値もファイルも開いたときへ戻る。決めると控えは消える。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSettingsA11yCancelTest, "Evs.Game.Settings.Acceptance.Cancel", SettingsA11yFlags)
bool FEvsSettingsA11yCancelTest::RunTest(const FString& Parameters)
{
	FA11yRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UEvsSettingsSubsystem* Settings = Rig.Settings;
	FEvsSettings Start = Settings->Get();
	Start.MasterVolume = 70;
	Start.CameraSpeed = 120;
	FString Error;
	Settings->Set(Start);

	// 開いたとき：控える。何度呼んでも、最初の値を残す。
	Settings->BeginEditSession();
	const FEvsSettings Opened = Settings->Get();
	TestTrue(TEXT("開くと編集の区切りができる"), Settings->IsEditSessionOpen());
	TestFalse(TEXT("まだ変えていなければ、取り消す意味は無い"), Settings->HasUncommittedChanges());

	FEvsSettings Changed = Settings->Get();
	Changed.MasterVolume = 20;
	Changed.TextSize = 2;
	Changed.bSubtitles = true;
	Changed.FlashReduce = 1;
	TestTrue(TEXT("キーも変える"), EvsSettings::Bind(Changed, 1, TEXT("K"), Error));
	Settings->Set(Changed);
	Settings->BeginEditSession();	// 開き直しても控えは上書きしない
	TestTrue(TEXT("変えたので、取り消す意味がある"), Settings->HasUncommittedChanges());
	TestEqual(TEXT("変えた値はすぐ効く"), Settings->Get().MasterVolume, 20);

	TestTrue(TEXT("取り消すと「戻した」が返る"), Settings->CancelEditSession());
	TestTrue(TEXT("値が開いたときと同じになる"), EvsSettings::Same(Settings->Get(), Opened));
	TestEqual(TEXT("音量が開いたときへ戻る"), Settings->Get().MasterVolume, 70);
	TestEqual(TEXT("文字の大きさが開いたときへ戻る"), Settings->Get().TextSize, Opened.TextSize);
	TestFalse(TEXT("字幕が開いたときへ戻る"), Settings->Get().bSubtitles);
	TestEqual(TEXT("点滅の強さが開いたときへ戻る"), Settings->Get().FlashReduce, 0);
	TestEqual(TEXT("キーが開いたときへ戻る（一時停止は既定の P）"), EvsSettings::KeyFor(Settings->Get(), 1), FName(TEXT("P")));
	TestFalse(TEXT("取り消した後は編集の区切りが無い"), Settings->IsEditSessionOpen());
	TestFalse(TEXT("続けて取り消しても何も起きない"), Settings->CancelEditSession());

	FString Json;
	FEvsSettings Saved;
	TestTrue(TEXT("設定のファイルも開いたときの値へ書き直される"), FFileHelper::LoadFileToString(Json, *UEvsSettingsSubsystem::GetSettingsPath()) && EvsSettings::FromJson(Json, Saved) && EvsSettings::Same(Saved, Opened));

	// 決める（閉じる）と控えは消え、その後に取り消しても戻らない。
	Settings->BeginEditSession();
	Changed = Settings->Get();
	Changed.CameraSpeed = 60;
	Settings->Set(Changed);
	Settings->CommitEditSession();
	TestFalse(TEXT("決めた後は取り消す意味が無い"), Settings->HasUncommittedChanges());
	TestFalse(TEXT("決めた後の取り消しは何もしない"), Settings->CancelEditSession());
	TestEqual(TEXT("決めた値は残る"), Settings->Get().CameraSpeed, 60);

	// 変えずに取り消すと「戻した」ではなく、値も変わらない。
	Settings->BeginEditSession();
	TestFalse(TEXT("変えていなければ、取り消しは戻したことにならない"), Settings->CancelEditSession());
	TestEqual(TEXT("値は変わらない"), Settings->Get().CameraSpeed, 60);
	Rig.Close(*this);
	return true;
}

// 設定の画面の「取り消して閉じる」の行（クリックで選ぶ）：値を開いたときへ戻し、メニューを閉じる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSettingsA11yCancelRowTest, "Evs.Game.Settings.Acceptance.CancelRow", SettingsA11yFlags)
bool FEvsSettingsA11yCancelRowTest::RunTest(const FString& Parameters)
{
	FA11yRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UEvsScreenFlowSubsystem* Flow = Rig.World->GetSubsystem<UEvsScreenFlowSubsystem>();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerController* Controller = Rig.World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
	if (!TestNotNull(TEXT("画面の流れ"), Flow) || !TestNotNull(TEXT("操作役（歩かせない）"), Controller))
	{
		Rig.Close(*this);
		return false;
	}
	TestTrue(TEXT("設定の項目を開く"), Flow->OpenMenu(EEvsMenuTab::Settings));
	Rig.Settings->BeginEditSession();	// 画面を開いたときの控え（遊びの中では、操作役が毎コマ同じ判定で行う）
	const FEvsSettings Opened = Rig.Settings->Get();

	Controller->ClickChoice(0);	// 全体の音量が 1 段（最大の次は最小）変わる
	Controller->ClickChoice(EvsSettings::SubtitleRow);
	TestTrue(TEXT("クリックで値が変わった"), !EvsSettings::Same(Rig.Settings->Get(), Opened));
	TestTrue(TEXT("字幕が入った"), Rig.Settings->Get().bSubtitles);

	Controller->ClickChoice(EvsSettings::CancelRow());
	TestTrue(TEXT("開いたときの値へ戻った"), EvsSettings::Same(Rig.Settings->Get(), Opened));
	TestTrue(TEXT("メニューが閉じて遊びへ戻る"), Flow->GetState().Screen == EEvsScreen::Playing);

	// 変えずに「取り消して閉じる」でも、閉じる。
	TestTrue(TEXT("もう一度開く"), Flow->OpenMenu(EEvsMenuTab::Settings));
	Rig.Settings->BeginEditSession();
	Controller->ClickChoice(EvsSettings::CancelRow());
	TestTrue(TEXT("変えていなくても閉じる"), Flow->GetState().Screen == EEvsScreen::Playing);
	TestTrue(TEXT("値は変わらない"), EvsSettings::Same(Rig.Settings->Get(), Opened));
	Controller->Destroy();
	Rig.Close(*this);
	return true;
}

// 字幕：設定が切れていれば出さない。入れると、効果音のある出来事をお知らせの行へ文字で出す。数の多い音（剣・当たる音）は出さない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSettingsA11ySubtitlesTest, "Evs.Game.Settings.Acceptance.Subtitles", SettingsA11yFlags)
bool FEvsSettingsA11ySubtitlesTest::RunTest(const FString& Parameters)
{
	FEvsSettings Off;
	FEvsSettings On;
	On.bSubtitles = true;
	for (const FName Event : EvsAudio::RequiredEvents())
	{
		TestTrue(*FString::Printf(TEXT("字幕が切れていれば「%s」の字幕は空"), *Event.ToString()), EvsAudio::CaptionFor(Off, Event).IsEmpty());
	}
	TestEqual(TEXT("レベルアップの字幕"), EvsAudio::CaptionFor(On, TEXT("LevelUp")), FString(TEXT("【音】レベルが上がる音")));
	TestEqual(TEXT("味方が倒れる字幕"), EvsAudio::CaptionFor(On, TEXT("AllyDown")), FString(TEXT("【音】味方が倒れる音")));
	TestEqual(TEXT("戦闘の始まりの字幕"), EvsAudio::CaptionFor(On, TEXT("BattleStart")), FString(TEXT("【音】戦闘が始まる合図")));
	TestTrue(TEXT("剣の音には字幕を付けない"), EvsAudio::CaptionFor(On, TEXT("PlayerAttack")).IsEmpty());
	TestTrue(TEXT("当たる音には字幕を付けない"), EvsAudio::CaptionFor(On, TEXT("EnemyHit")).IsEmpty());
	TestTrue(TEXT("知らない出来事は空"), EvsAudio::CaptionFor(On, TEXT("NoSuchEvent")).IsEmpty());

	FA11yRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	// 切れている：音の出来事があっても、お知らせは増えない。
	int32 Count = Rig.NoticeCount();
	Rig.Audio->RequestCue(TEXT("LevelUp"));
	TestEqual(TEXT("字幕が切れていれば、お知らせは増えない"), Rig.NoticeCount(), Count);

	// 入れる：音を出す装置が無くても（画面なしの試験）、字幕は出る。
	FEvsSettings Changed = Rig.Settings->Get();
	Changed.bSubtitles = true;
	Rig.Settings->Set(Changed);
	Count = Rig.NoticeCount();
	Rig.Audio->RequestCue(TEXT("LevelUp"));
	TestEqual(TEXT("字幕が入れば、お知らせが 1 つ増える"), Rig.NoticeCount(), Count + 1);
	TestTrue(TEXT("お知らせは字幕の文"), Rig.LatestNoticeIs(TEXT("【音】レベルが上がる音")));
	Rig.Audio->RequestCue(TEXT("PlayerAttack"));
	TestEqual(TEXT("字幕を付けない出来事は、入れていても増えない"), Rig.NoticeCount(), Count + 1);

	// 効果音の音量が 0 でも字幕は出る（音が聞こえない人のための設定なので）。
	Changed.SfxVolume = 0;
	Rig.Settings->Set(Changed);
	Rig.Audio->RequestCue(TEXT("AllyDown"));
	TestTrue(TEXT("効果音の音量が 0 でも字幕は出る"), Rig.LatestNoticeIs(TEXT("【音】味方が倒れる音")));

	// 切ると止まる。
	Changed.bSubtitles = false;
	Rig.Settings->Set(Changed);
	Count = Rig.NoticeCount();
	Rig.Audio->RequestCue(TEXT("EnemyDown"));
	TestEqual(TEXT("字幕を切ると、また出さない"), Rig.NoticeCount(), Count);
	Rig.Close(*this);
	return true;
}

// 点滅の調整：明滅の振れ幅は設定の倍率に比例し、止めると動かない。天候の光の移り変わりは、弱める・止めるほどゆっくり。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSettingsA11yFlashTest, "Evs.Game.Settings.Acceptance.Flash", SettingsA11yFlags)
bool FEvsSettingsA11yFlashTest::RunTest(const FString& Parameters)
{
	FEvsSettings Normal;
	FEvsSettings Weak;
	Weak.FlashReduce = 1;
	FEvsSettings Stopped;
	Stopped.FlashReduce = 2;
	TestEqual(TEXT("ふつうの倍率は 1"), EvsSettings::FlashScale(Normal), 1.f);
	TestTrue(TEXT("弱めるの倍率は 0 より大きく 1 より小さい"), EvsSettings::FlashScale(Weak) > 0.f && EvsSettings::FlashScale(Weak) < 1.f);
	TestEqual(TEXT("止めるの倍率は 0"), EvsSettings::FlashScale(Stopped), 0.f);

	// 縁取りの明滅：振れ幅（最大と最小の差）が倍率に比例する。
	auto Swing = [](float Scale)
	{
		float Min = 10.f;
		float Max = -10.f;
		for (int32 Frame = 0; Frame < 600; ++Frame)	// 10 秒ぶんを 1 コマずつ
		{
			const float Alpha = EvsHud::PulseAlpha(Frame * EvsTestTiming::FrameSec, Scale);
			Min = FMath::Min(Min, Alpha);
			Max = FMath::Max(Max, Alpha);
		}
		return Max - Min;
	};
	const float NormalSwing = Swing(EvsSettings::FlashScale(Normal));
	const float WeakSwing = Swing(EvsSettings::FlashScale(Weak));
	const float StoppedSwing = Swing(EvsSettings::FlashScale(Stopped));
	TestTrue(FString::Printf(TEXT("ふつうは 0.5 の幅で明滅する（%.3f）"), NormalSwing), FMath::IsNearlyEqual(NormalSwing, 0.5f, 0.01f));
	TestTrue(FString::Printf(TEXT("弱めるは、ふつうより振れ幅が小さい（%.3f < %.3f）"), WeakSwing, NormalSwing), WeakSwing > 0.f && WeakSwing < NormalSwing);
	TestTrue(FString::Printf(TEXT("止めるは動かない（%.5f）"), StoppedSwing), StoppedSwing < 1e-5f);
	TestTrue(TEXT("止めても見えなくならない（中心の濃さのまま）"), FMath::IsNearlyEqual(EvsHud::PulseAlpha(1.0, 0.f), EvsHud::PulseBaseAlpha, 1e-5f));

	// 天候の移り変わりの時間の倍率。
	TestEqual(TEXT("ふつうは 1 倍"), EvsSettings::WeatherTransitionScale(Normal), 1.0);
	TestTrue(TEXT("弱めるはゆっくり"), EvsSettings::WeatherTransitionScale(Weak) > 1.0);
	TestTrue(TEXT("止めるは、弱めるよりさらにゆっくり"), EvsSettings::WeatherTransitionScale(Stopped) > EvsSettings::WeatherTransitionScale(Weak));

	// 世界の中：弱めると、ふつうなら終わっている時間（4 秒＋余裕）を過ぎても、天候の移り変わりが続く。
	FA11yRig Rig;
	if (!Rig.Open(*this))
	{
		return false;
	}
	UEvsWorldTimeSubsystem* Time = Rig.World->GetSubsystem<UEvsWorldTimeSubsystem>();
	if (TestNotNull(TEXT("時刻の仕組み"), Time))
	{
		const int32 NormalEnd = FMath::CeilToInt32((EvsSkyLook::TransitionSeconds + 0.5) / FrameSec);
		const int32 WeakEnd = FMath::CeilToInt32((EvsSkyLook::TransitionSeconds * EvsSettings::WeatherTransitionScale(Weak) + 0.5) / FrameSec);
		Time->SetHours(12.0);
		Time->FixWeather(EEvsWeather::Clear);
		Time->SnapLook();
		Rig.Wrapper.TickTestWorld(FrameSec);

		FEvsSettings Changed = Rig.Settings->Get();
		Changed.FlashReduce = 1;
		Rig.Settings->Set(Changed);
		Time->FixWeather(EEvsWeather::Rain);
		for (int32 Frame = 0; Frame < NormalEnd; ++Frame)
		{
			Rig.Wrapper.TickTestWorld(FrameSec);
		}
		TestTrue(TEXT("弱めるでは、ふつうなら終わる時間を過ぎても移り変わりの途中"), Time->IsWeatherTransitioning());
		for (int32 Frame = NormalEnd; Frame < WeakEnd; ++Frame)
		{
			Rig.Wrapper.TickTestWorld(FrameSec);
		}
		TestFalse(TEXT("弱めるでも、倍の時間をかければ移り変わりは終わる"), Time->IsWeatherTransitioning());

		// ふつうに戻すと、従来どおり 4 秒で終わる。
		Changed.FlashReduce = 0;
		Rig.Settings->Set(Changed);
		Time->FixWeather(EEvsWeather::Clear);
		for (int32 Frame = 0; Frame < NormalEnd; ++Frame)
		{
			Rig.Wrapper.TickTestWorld(FrameSec);
		}
		TestFalse(TEXT("ふつうでは 4 秒ほどで移り変わりが終わる"), Time->IsWeatherTransitioning());
		Time->ReleaseWeatherFix();
	}
	Rig.Close(*this);
	return true;
}

// 色だけに頼らない表示：状態の印は形でも分かれ、状態の名前には記号が付く。敵と味方は形でも分ける（見た目の形は手での確認）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSettingsA11yNotColorOnlyTest, "Evs.Game.Settings.Acceptance.NotColorOnly", SettingsA11yFlags)
bool FEvsSettingsA11yNotColorOnlyTest::RunTest(const FString& Parameters)
{
	using namespace EvsStatusMark;
	const EEvsStatusKind Kinds[] = { EEvsStatusKind::Poison, EEvsStatusKind::Stop, EEvsStatusKind::AttackUp };
	TSet<uint8> Shapes;
	TSet<FString> Symbols;
	for (const EEvsStatusKind Kind : Kinds)
	{
		Shapes.Add(static_cast<uint8>(ShapeOf(Kind)));
		Symbols.Add(SymbolOf(Kind));
		TestFalse(*FString::Printf(TEXT("%s の記号がある"), NameOf(Kind)), FString(SymbolOf(Kind)).IsEmpty());
		TestTrue(*FString::Printf(TEXT("%s の色と形は、球（前ぶれ）とは違う印"), NameOf(Kind)), ShapeOf(Kind) != EMarkShape::Sphere);
	}
	TestEqual(TEXT("毒・ストップ・攻撃が上がるの印は、形がすべて違う"), Shapes.Num(), 3);
	TestEqual(TEXT("記号もすべて違う"), Symbols.Num(), 3);
	TestTrue(TEXT("デスゲイズの前ぶれは球"), ShapeOf(EEvsStatusKind::DeathGaze) == EMarkShape::Sphere);

	TestEqual(TEXT("状態の名前の前に記号が付く"), WithSymbols(TEXT("ストップ・どく（レクト）・こうげきアップ")),
		FString(TEXT("■ストップ・▼どく（レクト）・▲こうげきアップ")));
	TestEqual(TEXT("1 つだけでも付く"), WithSymbols(TEXT("どく（ドヌイ）")), FString(TEXT("▼どく（ドヌイ）")));
	TestTrue(TEXT("状態が無ければ空のまま"), WithSymbols(FString()).IsEmpty());
	TestEqual(TEXT("知らない名前はそのまま"), WithSymbols(TEXT("ふめい")), FString(TEXT("ふめい")));
	TestTrue(TEXT("名前そのもの（元の文）は変えない"), FString(NameOf(EEvsStatusKind::Poison)) == TEXT("どく") && NamesWithPoisonName(FEvsStatusFragment()).IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
