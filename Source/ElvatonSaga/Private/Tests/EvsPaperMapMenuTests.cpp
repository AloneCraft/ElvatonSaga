#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "UObject/Package.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "EvsGameRules.h"
#include "EvsGameFramework.h"
#include "EvsGameSubsystems.h"
#include "EvsPaperMapSubsystem.h"
#include "EvsPlayerControllerTestAccess.h"
#include "EvsScreenFlowSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

// 紙の地図を、ゲームのメニューから開く側の試験（仕様書 14.08.04・DEC-195・205）。画面なしで確かめられる範囲：
// メニューの項目の並び・開く操作・設定の読み書き・「焼かれていない」と正直に答えること・2 枚の選び方（DEC-451）。
// 絵が画面に出ることは、焼いた素材を使った画面の確認（Tools/shotscreens.bat に -EvsShotMaps を付ける）で確かめる。
// 出力は Work/ の下。GameData は書き換えない。

namespace
{
	const EAutomationTestFlags EvsPaperMapMenuTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FString PaperMapMenuTestDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("PaperMapMenuTest"));
	}

	// 絵の無い（焼いていない）版を指す、南の地図と世界地図。
	FEvsPaperMapEntry PaperMapTestSouth()
	{
		FEvsPaperMapEntry Entry;
		Entry.Id = TEXT("south");
		Entry.WorldId = TEXT("W1");
		Entry.Title = TEXT("南オフェーリア全図");
		Entry.Asset = TEXT("/Game/Evs/Maps/PaperMap/T_PaperMap_NO_SUCH_W1_v999");
		Entry.MapRect = FVector4(0.08, 0.1, 0.92, 0.88);
		Entry.WorldSizeM = 8064.0;
		Entry.FoldsV = { 0.25, 0.5, 0.75 };
		Entry.FoldsH = { 0.5 };
		return Entry;
	}

	FEvsPaperMapEntry PaperMapTestWorld()
	{
		FEvsPaperMapEntry Entry = PaperMapTestSouth();
		Entry.Id = TEXT("world");
		Entry.WorldId = TEXT("W2");
		Entry.Title = TEXT("世界地図");
		Entry.Asset = TEXT("/Game/Evs/Maps/PaperMap/T_PaperMap_NO_SUCH_W2_v999");
		Entry.WorldSizeM = 16128.0;
		Entry.WorldOffsetM = FVector2D(-4032.0, 4032.0);
		Entry.FoldsV = { 0.3333, 0.6667 };
		Entry.FoldsH = { 0.3333, 0.6667 };
		Entry.Age = 0.4;
		Entry.NeedItem = TEXT("key_world_map");
		return Entry;
	}

	bool PaperMapTestSame(const FEvsPaperMapEntry& A, const FEvsPaperMapEntry& B)
	{
		return A.Id == B.Id && A.WorldId == B.WorldId && A.Title == B.Title && A.Asset == B.Asset && A.NeedItem == B.NeedItem && A.Aspect == B.Aspect && A.MapRect == B.MapRect
			&& A.WorldSizeM == B.WorldSizeM && A.WorldOffsetM == B.WorldOffsetM && A.FoldsV == B.FoldsV && A.FoldsH == B.FoldsH && A.Age == B.Age;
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

// 設定（paper_map.json）：読み書きの往復と、断る形。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperMapConfigTest, "Evs.Game.PaperMap.Config", EvsPaperMapMenuTestFlags)
bool FEvsGamePaperMapConfigTest::RunTest(const FString& Parameters)
{
	const FEvsPaperMapEntry South = PaperMapTestSouth();
	const FEvsPaperMapEntry World = PaperMapTestWorld();
	TArray<FEvsPaperMapEntry> Read;
	FString Error;
	TestTrue(TEXT("書いた設定を、同じ値で読める"), EvsPaperMapView::ParseConfig(EvsPaperMapView::MakeConfigText({ South, World }), Read, Error)
		&& Read.Num() == 2 && PaperMapTestSame(Read[0], South) && PaperMapTestSame(Read[1], World));

	// 約束した形の文（焼く側が書く物と同じ）を読める。
	const FString Sample = TEXT("{\"maps\":[{\"id\":\"south\",\"worldId\":\"W1\",\"title\":\"南オフェーリア全図\",\"asset\":\"/Game/Evs/Maps/PaperMap/T_PaperMap_W1_v001\",\"aspect\":1.4142,")
		TEXT("\"mapRect\":[0.08,0.1,0.92,0.88],\"worldSizeM\":8064,\"worldOffsetM\":[0,0],\"foldsV\":[0.25,0.5,0.75],\"foldsH\":[0.5],\"age\":1.0,\"needItem\":\"\"}]}");
	TestTrue(TEXT("約束の形の文を読める"), EvsPaperMapView::ParseConfig(Sample, Read, Error) && Read.Num() == 1 && Read[0].FoldsV.Num() == 3 && Read[0].WorldSizeM == 8064.0 && Read[0].NeedItem.IsEmpty());

	// 断る形。どれも理由が入り、地図は 1 枚も返さない。
	struct FCase
	{
		FString Label;
		FString Text;
	};
	TArray<FCase> Broken = {
		{ TEXT("JSON でない文"), TEXT("これは設定ではない") },
		{ TEXT("maps が無い"), TEXT("{}") },
		{ TEXT("前の形（asset だけ）"), TEXT("{\"asset\":\"/Game/Evs/Maps/PaperMap/T_PaperMap_W1_v001\"}") },
		{ TEXT("地図が 0 枚"), TEXT("{\"maps\":[]}") },
		{ TEXT("地図の形でない"), TEXT("{\"maps\":[1]}") },
		{ TEXT("折り目が無い"), Sample.Replace(TEXT("foldsV"), TEXT("unknown")) },
		{ TEXT("四角の数が足りない"), Sample.Replace(TEXT("[0.08,0.1,0.92,0.88]"), TEXT("[0.08,0.1,0.92]")) },
	};
	const auto Add = [&Broken, &South](const TCHAR* Label, TFunctionRef<void(FEvsPaperMapEntry&)> Change)
	{
		FEvsPaperMapEntry Entry = South;
		Change(Entry);
		Broken.Add({ Label, EvsPaperMapView::MakeConfigText({ Entry }) });
	};
	Add(TEXT("id が空"), [](FEvsPaperMapEntry& E) { E.Id.Reset(); });
	Add(TEXT("asset が空"), [](FEvsPaperMapEntry& E) { E.Asset.Reset(); });
	Add(TEXT("ゲームの置き場の外"), [](FEvsPaperMapEntry& E) { E.Asset = TEXT("/Engine/BasicShapes/Plane"); });
	Add(TEXT("上の階層へ出る形"), [](FEvsPaperMapEntry& E) { E.Asset = TEXT("/Game/../Other"); });
	Add(TEXT("オブジェクト名つきの形"), [](FEvsPaperMapEntry& E) { E.Asset = TEXT("/Game/Evs/Maps/PaperMap/T.T"); });
	Add(TEXT("紙の比が 0"), [](FEvsPaperMapEntry& E) { E.Aspect = 0.0; });
	Add(TEXT("四角の左右が逆"), [](FEvsPaperMapEntry& E) { E.MapRect = FVector4(0.9, 0.1, 0.1, 0.9); });
	Add(TEXT("四角が紙からはみ出す"), [](FEvsPaperMapEntry& E) { E.MapRect = FVector4(0.0, 0.0, 1.2, 1.0); });
	Add(TEXT("世界の大きさが 0"), [](FEvsPaperMapEntry& E) { E.WorldSizeM = 0.0; });
	Add(TEXT("折り目の順が逆"), [](FEvsPaperMapEntry& E) { E.FoldsV = { 0.5, 0.25 }; });
	Add(TEXT("折り目が紙の端"), [](FEvsPaperMapEntry& E) { E.FoldsH = { 1.0 }; });
	Broken.Add({ TEXT("同じ id が 2 枚"), EvsPaperMapView::MakeConfigText({ South, South }) });
	for (const FCase& Each : Broken)
	{
		TestTrue(FString::Printf(TEXT("断る：%s"), *Each.Label), !EvsPaperMapView::ParseConfig(Each.Text, Read, Error) && Read.Num() == 0 && !Error.IsEmpty());
	}
	TestEqual(TEXT("読み込みに使う長い名前"), EvsPaperMapView::ObjectPathFor(TEXT("/Game/Evs/Maps/PaperMap/T_PaperMap_W1_v001")), FString(TEXT("/Game/Evs/Maps/PaperMap/T_PaperMap_W1_v001.T_PaperMap_W1_v001")));

	// ファイルへの往復（Work/ の下。GameData へは書かない）。
	const FString Dir = PaperMapMenuTestDir();
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	const FString Path = Dir / TEXT("paper_map.json");
	const auto ReadFile = [&Path, &Read, &Error]() { FString Text; return FFileHelper::LoadFileToString(Text, *Path) && EvsPaperMapView::ParseConfig(Text, Read, Error); };
	TestTrue(TEXT("ファイルが無ければ、新しく作る"), EvsPaperMapView::WriteEntry(Path, South, Error) && ReadFile() && Read.Num() == 1);
	TestTrue(TEXT("別の id は足す"), EvsPaperMapView::WriteEntry(Path, World, Error) && ReadFile() && Read.Num() == 2 && PaperMapTestSame(Read[1], World));
	FEvsPaperMapEntry Next = South;
	Next.Asset = TEXT("/Game/Evs/Maps/PaperMap/T_PaperMap_W1_v002");
	TestTrue(TEXT("同じ id は置きかえ、ほかの地図は残す"), EvsPaperMapView::WriteEntry(Path, Next, Error) && ReadFile() && Read.Num() == 2 && PaperMapTestSame(Read[0], Next) && PaperMapTestSame(Read[1], World));
	Next.Asset = TEXT("C:/x");
	TestFalse(TEXT("形の違う地図は書かない"), EvsPaperMapView::WriteEntry(Path, Next, Error));
	TestTrue(TEXT("書かなかったとき、前の設定は壊れない"), ReadFile() && Read.Num() == 2);
	FFileHelper::SaveStringToFile(TEXT("壊れた設定"), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FString Kept;
	TestTrue(TEXT("壊れたファイルには書かず、中身も変えない"), !EvsPaperMapView::WriteEntry(Path, South, Error) && !Error.IsEmpty() && FFileHelper::LoadFileToString(Kept, *Path) && Kept == TEXT("壊れた設定"));

	// 本物の設定が出来ていれば（焼いたあと）、読める。要る品が実在するかは、下の TwoMaps で見る。
	if (IFileManager::Get().FileExists(*EvsPaperMapView::ConfigPath()))
	{
		FString Text;
		const bool bRead = FFileHelper::LoadFileToString(Text, *EvsPaperMapView::ConfigPath()) && EvsPaperMapView::ParseConfig(Text, Read, Error);
		TestTrue(TEXT("GameData の paper_map.json を読める：") + Error, bRead);
		TestTrue(TEXT("はじめから開ける地図がある"), Read.ContainsByPredicate([](const FEvsPaperMapEntry& Entry) { return Entry.NeedItem.IsEmpty(); }));
	}
	return true;
}

// 焼かれていない・設定が壊れている・素材が無いとき、絵を出したふりをしない（状態と理由を答える）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperMapStateTest, "Evs.Game.PaperMap.NotBaked", EvsPaperMapMenuTestFlags)
bool FEvsGamePaperMapStateTest::RunTest(const FString& Parameters)
{
	const FString Dir = PaperMapMenuTestDir() / TEXT("State");
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	IFileManager::Get().MakeDirectory(*Dir, true);
	// ゲーム全体の仕組みは GameInstance の中でしか作れない。
	UGameInstance* GameInstance = NewObject<UGameInstance>(GetTransientPackage());
	UEvsPaperMapSubsystem* Sub = NewObject<UEvsPaperMapSubsystem>(GameInstance);
	// わざと壊した設定と、無い素材を読ませるので、その知らせは出てよい。
	AddExpectedMessage(TEXT("紙の地図の設定（paper_map.json）を読めません"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	AddExpectedMessage(TEXT("南オフェーリア全図は、まだ焼かれていません"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestFalse(TEXT("開く前は読み込みを試みていない"), Sub->IsLoadAttempted());

	Sub->ReloadFrom(Dir / TEXT("missing.json"));
	TestTrue(TEXT("設定ファイルが無ければ「まだ焼かれていない」"), Sub->GetState() == EEvsPaperMapState::NotConfigured && !Sub->ShowInMenu(true, true));
	TestFalse(TEXT("理由の文がある"), Sub->GetMessage().IsEmpty());
	TestTrue(TEXT("絵は入っていない"), Sub->GetBrush().GetResourceObject() == nullptr);

	FFileHelper::SaveStringToFile(TEXT("壊れた設定"), *(Dir / TEXT("broken.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Sub->ReloadFrom(Dir / TEXT("broken.json"));
	TestTrue(TEXT("設定が壊れていれば、そう答える"), Sub->GetState() == EEvsPaperMapState::ConfigBroken && !Sub->ShowInMenu(true, true) && !Sub->GetMessage().IsEmpty());

	FString Error;
	EvsPaperMapView::WriteEntry(Dir / TEXT("nofile.json"), PaperMapTestSouth(), Error);
	Sub->ReloadFrom(Dir / TEXT("nofile.json"));
	TestTrue(TEXT("設定を読んだだけでは、地図を開かない"), Sub->GetState() == EEvsPaperMapState::NotOpened && Sub->GetOpenedEntry() == INDEX_NONE);
	TestFalse(TEXT("絵が無ければ、紙を出さない"), Sub->ShowInMenu(true, true));
	TestTrue(TEXT("絵が無ければ、まだ焼かれていないと答える"), Sub->GetState() == EEvsPaperMapState::AssetMissing && Sub->GetMessage().Contains(TEXT("まだ焼かれていません")));
	TestTrue(TEXT("開けなかったとき、絵は入っていない"), Sub->GetBrush().GetResourceObject() == nullptr);
	Sub->ShowInMenu(true, true);	// 開いている間、毎コマ読み直さない（知らせは 1 回だけ）
	TestTrue(TEXT("読み込みを試みた"), Sub->IsLoadAttempted());
	return true;
}

// 2 枚の地図：1 枚だけならすぐ開く。世界地図の品を持つと、一覧で選ぶ。丸は両方の地図の同じ世界の位置に出る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePaperMapTwoTest, "Evs.Game.PaperMap.TwoMaps", EvsPaperMapMenuTestFlags)
bool FEvsGamePaperMapTwoTest::RunTest(const FString& Parameters)
{
	const FString Path = PaperMapMenuTestDir() / TEXT("Two") / TEXT("paper_map.json");
	IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Path), false, true);
	FString Error;
	if (!TestTrue(TEXT("試験の設定を書ける"), EvsPaperMapView::WriteEntry(Path, PaperMapTestSouth(), Error) && EvsPaperMapView::WriteEntry(Path, PaperMapTestWorld(), Error)))
	{
		return false;
	}
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) || !TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UGameInstance* Instance = World->GetGameInstance();
	UEvsPaperMapSubsystem* Map = Instance->GetSubsystem<UEvsPaperMapSubsystem>();
	UEvsInventorySubsystem* Inventory = Instance->GetSubsystem<UEvsInventorySubsystem>();
	UEvsMasterDataSubsystem* Master = Instance->GetSubsystem<UEvsMasterDataSubsystem>();
	UEvsProgressSubsystem* Progress = Instance->GetSubsystem<UEvsProgressSubsystem>();
	UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
	AEvsPlayerController* Player = World->SpawnActor<AEvsPlayerController>();
	if (TestTrue(TEXT("地図・持ち物・データ・進行・画面の流れ・操作役"), Map && Inventory && Master && Progress && Flow && Player))
	{
		AddExpectedMessage(TEXT("は、まだ焼かれていません"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0, false);	// 絵の無い版を指している
		const FEvsItemDef* Item = Master->Get().FindItem(TEXT("key_world_map"));
		TestTrue(TEXT("世界地図は、売れない貴重品"), Item && Item->Name == TEXT("世界地図") && Item->Kind == EEvsItemKind::KeyItem && Item->Price == 0);

		Map->ReloadFrom(Path);
		Progress->PaperMarks.Reset();
		TestTrue(TEXT("はじめは、南の 1 枚だけ"), Inventory->GetCount(TEXT("key_world_map")) == 0 && Map->GetOwnedEntries() == TArray<int32>{ 0 } && !Map->IsChoosing());
		TestTrue(TEXT("メニューを開ける"), Flow->OpenMenu(EEvsMenuTab::Map));
		Map->ShowInMenu(true, true);
		TestEqual(TEXT("1 枚だけなら、選ばずにその地図を開く"), Map->GetOpenedEntry(), 0);
		TestTrue(TEXT("折り目と世界の大きさは、その地図のもの"), Map->GetProjector().Shape.FoldsV.Num() == 3 && Map->GetProjector().WorldSizeM == 8064.0);

		// 南の地図に丸を書く。
		const FEvsPaperUnfoldSettings Settings;
		FEvsPaperUnfoldState Open;
		Open.Phase = EEvsPaperUnfoldPhase::Open;
		Open.Progress = 1.f;
		Map->SetSheetPose(EvsPaperUnfold::MakePose(Open, Settings), Settings, FVector2D(1600.0, 900.0));
		Map->SetSheetOpen(true);
		const FVector2D AtM(-1200.0, -2200.0);
		TestTrue(TEXT("南の地図に丸が付く"), Map->Click(Map->GetProjector().WorldToScreen(AtM)) && Map->GetMarks().Num() == 1 && Map->GetMarks()[0].At.Equals(AtM, 0.1));
		Map->EndNote(true);
		TestFalse(TEXT("飾りの枠には付かない"), Map->Click(Map->GetProjector().UvToScreen(FVector2D(0.04, 0.5))));
		TestEqual(TEXT("丸は 1 つのまま"), Map->GetMarks().Num(), 1);
		Map->SetSheetOpen(false);

		// 紙をたたみ終えるまでは、開いた地図を覚えている（たたむ途中で絵が変わらない）。
		Map->ShowInMenu(false, false);
		TestEqual(TEXT("たたんでいる間は、開いた地図のまま"), Map->GetOpenedEntry(), 0);
		Map->ShowInMenu(false, true);
		TestEqual(TEXT("たたみ終えたら忘れる"), Map->GetOpenedEntry(), static_cast<int32>(INDEX_NONE));

		// 世界地図を持つと、選ぶ一覧になる。キーボードとコントローラーで選んで決められる。
		TestTrue(TEXT("世界地図を持つ"), Inventory->AddItem(TEXT("key_world_map"), 1));
		TestFalse(TEXT("2 枚あれば、選ぶまで紙を出さない"), Map->ShowInMenu(true, true));
		TestTrue(TEXT("選ぶ一覧になる"), Map->IsChoosing() && Map->GetOwnedEntries().Num() == 2 && Map->GetOpenedEntry() == INDEX_NONE && Map->GetListCursor() == 0);
		FEvsPlayerControllerTestAccess::CursorDown(*Player);
		TestEqual(TEXT("下で、次の地図"), Map->GetListCursor(), 1);
		FEvsPlayerControllerTestAccess::CursorDown(*Player);
		TestEqual(TEXT("いちばん下の次は、先頭"), Map->GetListCursor(), 0);
		FEvsPlayerControllerTestAccess::CursorUp(*Player);
		TestEqual(TEXT("上で、前の地図"), Map->GetListCursor(), 1);
		FEvsPlayerControllerTestAccess::Pad(*Player, EvsPadInput::EPadAct::Confirm);
		FEvsPlayerControllerTestAccess::EndOfFrame(*Player);
		TestEqual(TEXT("A で、選んだ地図を開く"), Map->GetOpenedEntry(), 1);
		TestTrue(TEXT("世界地図の折り目と世界の大きさになる"), Map->GetProjector().Shape.FoldsV.Num() == 2 && Map->GetProjector().Shape.FoldsH.Num() == 2 && Map->GetProjector().WorldSizeM == 16128.0);
		TestFalse(TEXT("開いたあとは、一覧を出さない"), Map->IsChoosing());

		// 南の地図で書いた丸が、世界地図の同じ世界の位置に出る。
		Map->SetSheetOpen(true);
		const FVector2D OnWorld = Map->GetProjector().WorldToScreen(AtM);
		FVector2D BackM;
		TestTrue(TEXT("世界地図の同じ場所に、同じ丸が出る"), Map->GetProjector().IsOnMap(Map->GetMarks()[0].At) && Map->GetProjector().MarkAt(Map->GetMarks(), OnWorld) == 0
			&& Map->GetProjector().ScreenToWorld(OnWorld, BackM) && BackM.Equals(AtM, 0.1));
		TestTrue(TEXT("世界地図の丸は、右下の 4 分の 1 にある"), Map->GetProjector().WorldToUv(AtM).X > 0.5 && Map->GetProjector().WorldToUv(AtM).Y > 0.49);
		Map->SetSheetOpen(false);
		Map->ShowInMenu(false, true);

		// マウス：行のクリックで開く。
		Map->ShowInMenu(true, true);
		Player->ClickMenuRow(0);
		TestEqual(TEXT("行のクリックで、その地図を開く"), Map->GetOpenedEntry(), 0);
		Map->ShowInMenu(false, true);
		Map->Reload();	// 試験の設定を残さない
		for (const FEvsPaperMapEntry& Entry : Map->GetEntries())	// 本物の設定（焼いたあと）：要る品が実在する
		{
			TestTrue(FString::Printf(TEXT("%s に要る品が実在する：%s"), *Entry.Title, *Entry.NeedItem), Entry.NeedItem.IsEmpty() || Master->Get().FindItem(FName(*Entry.NeedItem)) != nullptr);
		}
		Progress->PaperMarks.Reset();
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
