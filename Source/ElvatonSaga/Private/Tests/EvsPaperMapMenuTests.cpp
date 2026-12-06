#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "UObject/Package.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsPaperMapSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

// 紙の地図を、ゲームのメニューから開く側の試験（仕様書 14.08.04・DEC-195・205）。画面なしで確かめられる範囲：
// メニューの項目の並び・開く操作・使う版の設定の読み書き・「焼かれていない」と正直に答えること。
// 絵が画面に出ることは、焼いたアセットを使った画面の確認（Tools/shotscreens.bat 相当）で確かめる。未検証。
// 出力は Work/ の下。GameData は書き換えない。

namespace
{
	const EAutomationTestFlags EvsPaperMapMenuTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FString PaperMapMenuTestDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("PaperMapMenuTest"));
	}
}

// (e) メニューから紙の地図を開ける。項目の並びは「…行動・地図・設定」で、設定が最後のまま。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperMapMenuOpenTest, "Evs.Game.PaperMap.MenuOpen", EvsPaperMapMenuTestFlags)
bool FEvsGamePaperMapMenuOpenTest::RunTest(const FString& Parameters)
{
	FEvsScreenFlowState State;
	TestFalse(TEXT("題名からは地図を開けない"), EvsScreenFlow::OpenMenu(State, EEvsMenuTab::Map));
	EvsScreenFlow::StartNew(State);
	TestTrue(TEXT("遊んでいる間に、メニューの「地図」を開ける"), EvsScreenFlow::OpenMenu(State, EEvsMenuTab::Map));
	TestTrue(TEXT("メニューの画面で、項目は地図"), State.Screen == EEvsScreen::Menu && State.Tab == EEvsMenuTab::Map);
	TestFalse(TEXT("地図を見ている間は遊びの入力を受けない（ゲームは止まる）"), EvsScreenFlow::AllowsGameplayInput(State));
	TestEqual(TEXT("項目の名前は「地図」"), FString(EvsScreenFlow::TabName(EEvsMenuTab::Map)), FString(TEXT("地図")));

	// 項目の並び：行動の次が地図、地図の次が設定、設定が最後。
	State.Tab = EEvsMenuTab::Behavior;
	EvsScreenFlow::CycleTab(State, 1);
	TestTrue(TEXT("行動の次は地図"), State.Tab == EEvsMenuTab::Map);
	EvsScreenFlow::CycleTab(State, 1);
	TestTrue(TEXT("地図の次は設定"), State.Tab == EEvsMenuTab::Settings);
	TestEqual(TEXT("設定が最後の項目"), static_cast<int32>(EEvsMenuTab::Settings) + 1, static_cast<int32>(EEvsMenuTab::Count));
	EvsScreenFlow::CycleTab(State, -1);
	TestTrue(TEXT("設定から左へ戻ると地図"), State.Tab == EEvsMenuTab::Map);

	TestTrue(TEXT("閉じると遊ぶ画面へ戻る"), EvsScreenFlow::CloseMenu(State) && State.Screen == EEvsScreen::Playing);
	return true;
}

// 使う版の設定（paper_map.json）：読み書きの往復と、断る形。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperMapConfigTest, "Evs.Game.PaperMap.Config", EvsPaperMapMenuTestFlags)
bool FEvsGamePaperMapConfigTest::RunTest(const FString& Parameters)
{
	FString Asset;
	FString Error;
	const FString Good = TEXT("/Game/Evs/Maps/PaperMap/T_PaperMap_W1_v001");
	TestTrue(TEXT("書いた設定を読める"), EvsPaperMapView::ParseConfig(EvsPaperMapView::MakeConfigText(Good), Asset, Error) && Asset == Good);
	TestFalse(TEXT("JSON でない文は断る"), EvsPaperMapView::ParseConfig(TEXT("これは設定ではない"), Asset, Error));
	TestFalse(TEXT("asset が無ければ断る"), EvsPaperMapView::ParseConfig(TEXT("{}"), Asset, Error));
	TestFalse(TEXT("asset が空なら断る"), EvsPaperMapView::ParseConfig(TEXT("{\"asset\":\"\"}"), Asset, Error));
	TestFalse(TEXT("ゲームの置き場の外は断る"), EvsPaperMapView::ParseConfig(TEXT("{\"asset\":\"/Engine/BasicShapes/Plane\"}"), Asset, Error));
	TestFalse(TEXT("上の階層へ出る形は断る"), EvsPaperMapView::ParseConfig(TEXT("{\"asset\":\"/Game/../Other\"}"), Asset, Error));
	TestFalse(TEXT("オブジェクト名つきの形は断る"), EvsPaperMapView::ParseConfig(TEXT("{\"asset\":\"/Game/Evs/Maps/PaperMap/T.T\"}"), Asset, Error));
	TestTrue(TEXT("断ったときは理由が入る"), !Error.IsEmpty());
	TestEqual(TEXT("読み込みに使う長い名前"), EvsPaperMapView::ObjectPathFor(Good), Good + TEXT(".T_PaperMap_W1_v001"));

	// ファイルへの往復（Work/ の下。GameData へは書かない）。
	const FString Dir = PaperMapMenuTestDir();
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	const FString Path = Dir / TEXT("paper_map.json");
	TestTrue(TEXT("設定ファイルを書ける"), EvsPaperMapView::WriteConfig(Path, Good, Error));
	FString Text;
	TestTrue(TEXT("書いたファイルを読める"), FFileHelper::LoadFileToString(Text, *Path) && EvsPaperMapView::ParseConfig(Text, Asset, Error) && Asset == Good);
	TestFalse(TEXT("形の違う版は書かない"), EvsPaperMapView::WriteConfig(Path, TEXT("C:/x"), Error));
	TestTrue(TEXT("書かなかったとき、前の設定は壊れない"), FFileHelper::LoadFileToString(Text, *Path) && EvsPaperMapView::ParseConfig(Text, Asset, Error) && Asset == Good);
	return true;
}

// 焼かれていない・設定が壊れている・アセットが無いとき、絵を出したふりをしない（状態と理由を答える）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperMapStateTest, "Evs.Game.PaperMap.NotBaked", EvsPaperMapMenuTestFlags)
bool FEvsGamePaperMapStateTest::RunTest(const FString& Parameters)
{
	const FString Dir = PaperMapMenuTestDir() / TEXT("State");
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	IFileManager::Get().MakeDirectory(*Dir, true);
	// ゲーム全体の仕組みは GameInstance の中でしか作れない。
	UGameInstance* GameInstance = NewObject<UGameInstance>(GetTransientPackage());
	UEvsPaperMapSubsystem* Sub = NewObject<UEvsPaperMapSubsystem>(GameInstance);
	// わざと壊した設定と、無いアセットを読ませるので、その知らせは出てよい。
	AddExpectedMessage(TEXT("紙の地図の設定（paper_map.json）を読めません"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	AddExpectedMessage(TEXT("設定された紙の地図のアセットがありません"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestFalse(TEXT("開く前は読み込みを試みていない"), Sub->IsLoadAttempted());

	Sub->ReloadFrom(Dir / TEXT("missing.json"));
	TestTrue(TEXT("設定ファイルが無ければ「まだ焼かれていない」"), Sub->GetState() == EEvsPaperMapState::NotConfigured && !Sub->IsReady());
	TestFalse(TEXT("理由の文がある"), Sub->GetMessage().IsEmpty());
	TestTrue(TEXT("絵は入っていない"), Sub->GetBrush().GetResourceObject() == nullptr);

	FFileHelper::SaveStringToFile(TEXT("壊れた設定"), *(Dir / TEXT("broken.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Sub->ReloadFrom(Dir / TEXT("broken.json"));
	TestTrue(TEXT("設定が壊れていれば、そう答える"), Sub->GetState() == EEvsPaperMapState::ConfigBroken && !Sub->IsReady());

	FString Error;
	EvsPaperMapView::WriteConfig(Dir / TEXT("nofile.json"), TEXT("/Game/Evs/Maps/PaperMap/T_PaperMap_NO_SUCH_v999"), Error);
	Sub->ReloadFrom(Dir / TEXT("nofile.json"));
	TestTrue(TEXT("設定が指すアセットが無ければ、そう答える"), Sub->GetState() == EEvsPaperMapState::AssetMissing && !Sub->IsReady());
	TestTrue(TEXT("開けなかったとき、絵は入っていない・開いた版の名前も無い"), Sub->GetBrush().GetResourceObject() == nullptr && Sub->GetAssetPath().IsEmpty());
	TestTrue(TEXT("読み込みを試みた"), Sub->IsLoadAttempted());
	return true;
}

#endif
