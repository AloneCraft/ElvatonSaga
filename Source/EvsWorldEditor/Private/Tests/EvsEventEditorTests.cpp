// イベントの編集画面（DEC-291 の 4・6〜8 節）の試験。
// 中身（FEvsEventEditModel）は GameData の写し（Work/Scratch/EventEditorTest）で、直す・保存する・読み直すまで確かめる（正本は書き換えない）。
// 塊の出し入れ・試しの印・外での書き換え・映像の名前の変更・映像の役と目印・書き方の決まり（event.schema.json）も、ここで見る。
// 試しの場を実際に始める所（EvsEventPie）、フォルダーの見張り（EvsEventWatch）、シーケンサーの窓を開く所は画面の要る動きなので、手で確かめる。
// 画面（SEvsEventPanel）は本物のボタンの処理を呼び、窓のプレビューと JSON の区画を確かめる（保存はしない）。
// 画面の画像（Work/Screens/event_editor_*.png）は GPU が要るので EvsGpu.Editor.EventPanelShot（Tools/test_gpu.bat）。
#include "Misc/AutomationTest.h"
#include "EvsCinematic.h"
#include "EvsEventEditor.h"
#include "EvsEventCheck.h"
#include "EvsEventPanel.h"
#include "EvsEventSchema.h"
#include "EvsEventSequencer.h"
#include "EvsGameSubsystems.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "MovieSceneMarkedFrame.h"
#include "MovieSceneObjectBindingID.h"
#include "RenderingThread.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Slate/WidgetRenderer.h"
#include "TextureResource.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsEdtFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// GameData を写す（毎回まっさらにする）。写しの場所を返す。
	FString EvsEdtCopyGameData()
	{
		const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work/Scratch/EventEditorTest/GameData"));
		IPlatformFile& File = FPlatformFileManager::Get().GetPlatformFile();
		File.DeleteDirectoryRecursively(*Root);
		File.CreateDirectoryTree(*Root);
		File.CopyDirectoryTree(*Root, *UEvsMasterDataSubsystem::GetGameDataDirectory(), true);
		return Root;
	}

	int32 EvsEdtFindRow(const TArray<FEvsEvRow>& Rows, TFunctionRef<bool(const FEvsEvRow&)> Pred)
	{
		return Rows.IndexOfByPredicate(Pred);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventEditorModelTest, "Evs.Editor.Event.Model", EvsEdtFlags)
bool FEvsEventEditorModelTest::RunTest(const FString& Parameters)
{
	const FString Dir = EvsEdtCopyGameData();
	FEvsEventEditModel Model;
	FString Message;
	if (!TestTrue(TEXT("写しの GameData を読める"), Model.Load(Dir, Message)))
	{
		AddError(Message);
		return false;
	}
	// 件数はフォルダーのファイルの数と比べる（イベントを足しても、試験を直さずに済む）。
	TArray<FString> EventFiles;
	IFileManager::Get().FindFiles(EventFiles, *(Dir / TEXT("events") / TEXT("*.event.json")), true, false);
	TestTrue(TEXT("イベントのファイルがある"), EventFiles.Num() > 0);
	TestEqual(TEXT("イベントを全部読む"), Model.GetDocs().Num(), EventFiles.Num());
	TestTrue(TEXT("誤りなし、直していない"), Model.GetAllErrors().Num() == 0 && !Model.HasDirty());
	TestTrue(TEXT("村人のイベントを選べる"), Model.SelectDoc(Model.FindDoc(TEXT("ev_talker_a"))));

	// 命令の並び：始まり・命令・場合・見出し・終わりの印。行の番号は JSON の行。
	TArray<FEvsEvRow> Rows = Model.BuildRows();
	TestTrue(TEXT("1 行目は始まり"), Rows.Num() > 0 && Rows[0].Kind == EEvsEvRow::Start && Rows[0].Label.Contains(TEXT("話しかける・ぶつかる")));
	const int32 FlagRow = EvsEdtFindRow(Rows, [](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::Command && R.Label.Contains(TEXT("story.met_villager")); });
	const int32 ChooseRow = EvsEdtFindRow(Rows, [](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::Command && R.Label.StartsWith(TEXT("場合を選ぶ")); });
	const int32 HuntCase = EvsEdtFindRow(Rows, [](const FEvsEvRow& R) { return R.Label == TEXT("場合：quest.q_first_hunt"); });
	const int32 ElseHeader = EvsEdtFindRow(Rows, [](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::Header && R.Label == TEXT("どれでもなければ"); });
	if (!TestTrue(TEXT("印・場合を選ぶ・場合・どれでもなければの行がある"), FlagRow > 0 && ChooseRow > FlagRow && HuntCase > ChooseRow && ElseHeader > HuntCase))
	{
		return false;
	}
	TestEqual(TEXT("印の行は JSON の 8 行目"), Rows[FlagRow].Line, 8);
	TestTrue(TEXT("場合の中の台詞は 1 段深い"), Rows[HuntCase + 1].Kind == EEvsEvRow::Command && Rows[HuntCase + 1].Depth == Rows[HuntCase].Depth + 1 && Rows[HuntCase + 1].Label.Contains(TEXT("仮の村人")));
	TestTrue(TEXT("最後の行は do の終わりの印"), Rows.Last().Kind == EEvsEvRow::End && Rows.Last().Path.Num() == 0);

	// 同じ値で直すと、文は変わらない（保存していない印も付かない）。
	const FEvsEvPath HuntPath = Rows[HuntCase].Path;
	TestTrue(TEXT("同じ条件で直せる"), Model.SetField(HuntPath, EEvsEvField::Cond, TEXT("quest.q_first_hunt"), Message));
	TestFalse(TEXT("同じ値なら直していないまま（読んだ文と 1 字も違わない）"), Model.HasDirty());

	// 知らない条件：その場合の行が赤くなり、一覧にも ×。直し戻すと消える。
	Model.SetField(HuntPath, EEvsEvField::Cond, TEXT("weather.rain"), Message);
	Rows = Model.BuildRows();
	const int32 BadCase = EvsEdtFindRow(Rows, [](const FEvsEvRow& R) { return R.Label == TEXT("場合：weather.rain"); });
	TestTrue(TEXT("知らない条件の場合の行に誤り"), BadCase != INDEX_NONE && Rows[BadCase].Error.Contains(TEXT("分かりません")));
	TestTrue(TEXT("誤りの行と JSON の行が同じ"), BadCase != INDEX_NONE && Model.GetDoc()->Errors.Num() == 1 && Model.GetDoc()->Errors[0].Line == Rows[BadCase].Line);
	TestTrue(TEXT("保存していない印が付く"), Model.HasDirty() && Model.GetDoc()->IsDirty());
	Model.SetField(HuntPath, EEvsEvField::Cond, TEXT("quest.q_first_hunt"), Message);
	TestTrue(TEXT("直し戻すと誤りも保存していない印も消える"), Model.GetAllErrors().Num() == 0 && !Model.HasDirty());

	// 足す：印の後ろに台詞。ID は使っていない一番小さい番号（l1〜l5 は使用中）。
	FEvsEvPath Select;
	TestTrue(TEXT("印の後ろに台詞を足せる"), Model.Insert(Rows[FlagRow], EEvsEventCommand::Say, Select, Message));
	const FEvsEventCommand* Added = Model.FindCommand(Select);
	TestTrue(TEXT("足した台詞は l6 で、印のすぐ後ろ"), Added && Added->Id == TEXT("l6") && Select.Num() == 1 && Select[0].Index == 1);
	TestEqual(TEXT("足した台詞に誤りはない"), Model.GetAllErrors().Num(), 0);
	// 本文に " と改行：保存する文で逃がし、読み直すと同じ。
	Model.SetField(Select, EEvsEvField::Text, TEXT("「\"門\"の外は\n危ない」"), Message);
	TestTrue(TEXT("本文の \" と改行は JSON で逃がす"), Model.GetDoc()->Text.Contains(TEXT("\"text\": \"「\\\"門\\\"の外は\\n危ない」\"")));
	TestEqual(TEXT("読み直した本文は同じ"), Model.FindCommand(Select) ? Model.FindCommand(Select)->Text : FString(), FString(TEXT("「\"門\"の外は\n危ない」")));
	FString Speaker, Preview;
	TestTrue(TEXT("台詞のプレビューは話す人の名前と本文"), Model.GetPreview(Select, Speaker, Preview) && Speaker == TEXT("仮の村人") && Preview.Contains(TEXT("危ない")));

	// 動かす：同じ塊の中だけ。
	Rows = Model.BuildRows();
	int32 Row = EvsEdtFindRow(Rows, [&Select](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::Command && R.Path == Select; });
	TestTrue(TEXT("台詞を 1 つ上へ（印の前へ）"), Row != INDEX_NONE && Model.Move(Rows[Row], -1, Select, Message) && Select[0].Index == 0);
	Rows = Model.BuildRows();
	Row = EvsEdtFindRow(Rows, [&Select](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::Command && R.Path == Select; });
	TestFalse(TEXT("塊の頭より上へは動かせない"), Model.Move(Rows[Row], -1, Select, Message));

	// 写して貼る：台詞の ID が重なり、貼った行が赤くなる。消すと戻る。
	TestTrue(TEXT("写せる"), Model.Copy(Rows[Row], Message));
	TestTrue(TEXT("貼れる"), Model.Paste(Rows[Row], Select, Message));
	Rows = Model.BuildRows();
	Row = EvsEdtFindRow(Rows, [&Select](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::Command && R.Path == Select; });
	TestTrue(TEXT("貼った台詞は ID が重なり、誤り"), Row != INDEX_NONE && Rows[Row].Error.Contains(TEXT("重なって")));
	TestTrue(TEXT("貼った台詞を消せる"), Model.Remove(Rows[Row], Select, Message));
	TestEqual(TEXT("消すと誤りは無い"), Model.GetAllErrors().Num(), 0);

	// 場合を足す：場合を選ぶの終わりに、条件の空の場合（誤り）。場合の並びに台詞は足せない。
	Rows = Model.BuildRows();
	const int32 Choose = EvsEdtFindRow(Rows, [](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::Command && R.Label.StartsWith(TEXT("場合を選ぶ")); });
	const int32 CasesBefore = Model.FindCommand(Rows[Choose].Path)->Cases.Num();
	TestTrue(TEXT("場合を足せる"), Model.AddCase(Rows[Choose], Select, Message) && Model.FindCommand(Rows[Choose].Path)->Cases.Num() == CasesBefore + 1);
	TestTrue(TEXT("条件の空の場合は誤り"), Model.GetDoc()->Errors.Num() == 1 && Model.GetDoc()->Errors[0].Message.Contains(TEXT("分かりません")));
	// 誤りのあるイベントはゲームで動かないので、村人に「話しかけのイベントが無い」誤りも出る（ゲームの読み込みと同じ）。
	TestTrue(TEXT("誤りのある間は、村人の話しかけのイベントが無い誤りも出る"), Model.GetAllErrors().ContainsByPredicate([](const FEvsEventError& E) { return E.Message.Contains(TEXT("talker_a")); }));
	Model.SetField(Select, EEvsEvField::Cond, TEXT("story.met_villager"), Message);
	TestEqual(TEXT("条件を選べば誤りは消える"), Model.GetAllErrors().Num(), 0);
	Rows = Model.BuildRows();
	Row = EvsEdtFindRow(Rows, [&Select](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::Command && R.Path == Select; });
	FEvsEvPath InCase;
	TestTrue(TEXT("場合を選んで台詞を足すと、その場合の中の頭に入る"), Model.Insert(Rows[Row], EEvsEventCommand::Say, InCase, Message)
		&& InCase.Num() == Select.Num() + 1 && InCase.Last().Slot == EEvsEvSlot::Then && InCase.Last().Index == 0);
	TestEqual(TEXT("場合の中の台詞に誤りはない"), Model.GetAllErrors().Num(), 0);

	// 保存：写しのファイルへ書く。読み直すと同じ中身で、直していない状態。
	const FString Edited = Model.GetDoc()->Text;
	TestEqual(TEXT("直した 1 つを保存する"), Model.SaveAll(Message), 1);
	TestFalse(TEXT("保存すると直していない状態"), Model.HasDirty());
	FEvsEventEditModel Again;
	Again.Load(Dir, Message);
	Again.SelectDoc(Again.FindDoc(TEXT("ev_talker_a")));
	TestTrue(TEXT("読み直すと保存した文と同じ"), Again.GetDoc() && Again.GetDoc()->Text == Edited && Again.GetAllErrors().Num() == 0);

	// 新しいイベント：ID の書き方と重なりを断る。相手が同じきっかけのイベントを持てば誤り。
	TestFalse(TEXT("大文字や - の入った ID は断る"), Again.NewEvent(TEXT("Ev-1"), TEXT("talker_a"), Message));
	TestFalse(TEXT("ある ID は断る"), Again.NewEvent(TEXT("ev_talker_a"), TEXT("talker_a"), Message));
	TestTrue(TEXT("新しいイベントを作れる"), Again.NewEvent(TEXT("ev_new"), TEXT("talker_a"), Message) && Again.GetDoc()->Def.Id == TEXT("ev_new"));
	TestTrue(TEXT("同じ人に話しかけのイベントが二つは誤り"), Again.GetDoc()->Errors.ContainsByPredicate([](const FEvsEventError& E) { return E.Message.Contains(TEXT("二つあります")); }));
	TestTrue(TEXT("きっかけを外すと、きっかけが無い誤り"), Again.SetStart(TEXT("talker_a"), false, false, true, Message)
		&& Again.GetDoc()->Errors.ContainsByPredicate([](const FEvsEventError& E) { return E.Message.Contains(TEXT("きっかけ")); }));
	TestTrue(TEXT("一度だけにすると JSON に once"), Again.GetDoc()->Text.Contains(TEXT("\"once\": true")));
	TestTrue(TEXT("きっかけ「品を使う」を選ぶと JSON に use、始まりの行に出る"), Again.SetStart(TEXT("talker_a"), false, false, true, Message, true)
		&& Again.GetDoc()->Text.Contains(TEXT("\"by\": [\"use\"]")) && Again.BuildRows()[0].Label.Contains(TEXT("品を使う")));
	Again.SetStart(TEXT("talker_a"), false, false, true, Message);
	TestEqual(TEXT("新しいイベントを保存するとファイルができる"), Again.SaveAll(Message), 1);
	TestTrue(TEXT("ファイルがある"), IFileManager::Get().FileExists(*(Dir / TEXT("events/ev_new.event.json"))));

	// JSON として読めないファイル：木では直せない（中身を消さない）。誤りは行を指す。
	FFileHelper::SaveStringToFile(TEXT("{\n  \"id\": \"ev_new\",\n  \"do\": [\n"), *(Dir / TEXT("events/ev_new.event.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FEvsEventEditModel Broken;
	Broken.Load(Dir, Message);
	TestTrue(TEXT("壊れたファイルを選べる"), Broken.SelectDoc(Broken.FindDoc(TEXT("ev_new"))) || Broken.SelectDoc(Broken.GetDocs().IndexOfByPredicate([](const FEvsEventDoc& D) { return D.File.Contains(TEXT("ev_new")); })));
	TestTrue(TEXT("壊れたファイルは形の誤りで、誤りは JSON の行を指す"), Broken.GetDoc() && !Broken.GetDoc()->bSyntaxOk && Broken.GetDoc()->Errors.Num() > 0 && Broken.GetDoc()->Errors[0].Line >= 3);
	const TArray<FEvsEvRow> BrokenRows = Broken.BuildRows();
	TestFalse(TEXT("壊れたファイルには足せない"), BrokenRows.Num() > 0 && Broken.Insert(BrokenRows.Last(), EEvsEventCommand::Say, Select, Message));
	TestTrue(TEXT("足せない理由はテキストエディタで直すこと"), Message.Contains(TEXT("テキストエディタ")));
	TestFalse(TEXT("壊れたファイルは直していない（保存で上書きしない）"), Broken.HasDirty());

	IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Dir), false, true);
	return true;
}

// 画面：本物のボタンの処理を呼ぶ。プレビューは会話の窓の枚の分け方（EvsTalkWindow::SplitPages）と同じ。保存はしない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventEditorPanelTest, "Evs.Editor.Event.Panel", EvsEdtFlags)
bool FEvsEventEditorPanelTest::RunTest(const FString& Parameters)
{
	TSharedRef<SEvsEventPanel> Panel = SNew(SEvsEventPanel);
	TestTrue(TEXT("村人のイベントを開ける"), Panel->SelectEvent(TEXT("ev_talker_a")));
	const TArray<TSharedPtr<FEvsEvRow>>& Rows = Panel->GetRows();
	const int32 Say = Rows.IndexOfByPredicate([](const TSharedPtr<FEvsEvRow>& R) { return R->Kind == EEvsEvRow::Command && R->Label.Contains(TEXT("魔物を退治")); });
	if (!TestTrue(TEXT("台詞の行を選べる"), Panel->SelectRow(Say)))
	{
		return false;
	}
	TestEqual(TEXT("窓のプレビューは台詞の 1 枚目"), Panel->GetPreviewText(), FString(TEXT("【仮】魔物を退治してくれて、助かりました。")));
	const int32 Line = Rows[Say]->Line;
	TestTrue(TEXT("JSON の区画は、選んだ命令の行に ▶"), Panel->GetJsonView().Contains(FString::Printf(TEXT("▶%4d  "), Line)));
	const int32 Offer = Rows.IndexOfByPredicate([](const TSharedPtr<FEvsEvRow>& R) { return R->Label.StartsWith(TEXT("依頼：q_first_hunt")); });
	Panel->SelectRow(Offer);
	TestTrue(TEXT("依頼のプレビューは、ゲームと同じ決まった文"), Panel->GetPreviewText().StartsWith(TEXT("【依頼】魔物退治")));
	Panel->NextPreviewPage();
	TestTrue(TEXT("長い文は次の枚へ送れる（3 行を超える依頼の文）"), Panel->GetPreviewText().Len() > 0);
	Panel->SelectRow(0);
	TestEqual(TEXT("始まりの行は窓に出さない"), Panel->GetPreviewText(), FString());

	// 試しの印と ▼：最後の枚で押すと、印の分かれ道で次に出る台詞へ進む。もう無ければ最初の枚へ戻る。
	const TArray<FString> Conds = Panel->GetModel().GetTrialConditions();
	TestTrue(TEXT("選べる印は、このイベントの条件に出るものだけ"), Conds.Num() == 5 && Conds.Contains(TEXT("quest.q_first_hunt")) && Conds.Contains(TEXT("can_offer:q_message")));
	Panel->SetTrial(TEXT("quest.q_first_hunt"), true);
	Panel->NextPreviewPage();
	TestEqual(TEXT("始まりから ▼ で、印で選んだ道の最初の台詞へ"), Panel->GetPreviewText(), FString(TEXT("【仮】魔物を退治してくれて、助かりました。")));
	Panel->NextPreviewPage();
	TestEqual(TEXT("もう一度 ▼ で、次の台詞へ"), Panel->GetPreviewText(), FString(TEXT("【仮】これで畑へ出られます。")));
	const int32 LastSay = Panel->GetSelectedRow();
	Panel->NextPreviewPage();
	TestTrue(TEXT("最後の台詞では、行は変わらず最初の枚へ"), Panel->GetSelectedRow() == LastSay && Panel->GetPreviewText() == TEXT("【仮】これで畑へ出られます。"));
	Panel->SetTrial(TEXT("quest.q_first_hunt"), false);
	Panel->SelectRow(0);
	Panel->NextPreviewPage();
	TestEqual(TEXT("印を外すと、どれでもなければの台詞へ"), Panel->GetPreviewText(), FString(TEXT("【仮】ここは試験の場面です。")));

	// 流す・ここから流す：試しの場へ渡すもの（試しの場は始めない）。
	FEvsEventTrial Trial;
	TestTrue(TEXT("ここから流す：選んだ命令の行と、条件の答えを全部渡す"), Panel->MakeTrial(true, Trial) && Trial.FromLine == Panel->GetSelectedRowData()->Line && Trial.Conditions.Num() == 5
		&& Trial.Conditions.Contains(TEXT("quest.q_first_hunt")) && !Trial.Conditions[TEXT("quest.q_first_hunt")]);
	TestTrue(TEXT("流す：始めから"), Panel->MakeTrial(false, Trial) && Trial.FromLine == 0 && Trial.Event.Id == TEXT("ev_talker_a"));
	Panel->SelectRow(Panel->GetRows().Num() - 1);
	TestFalse(TEXT("塊の終わりの印からは流せない"), Panel->MakeTrial(true, Trial));

	// 足すボタン：選んだ行の後ろに台詞。題名の * の元（直した印）が付く。保存はしない。
	Panel->SelectRow(Say);
	Panel->SetInsertKind(EEvsEventCommand::Say);
	Panel->ClickInsert();
	TestTrue(TEXT("足すと、足した台詞の行が選ばれる"), Panel->GetSelectedRow() == Say + 1 && Panel->GetRows()[Say + 1]->Label.Contains(TEXT("【仮】")));
	TestTrue(TEXT("直した印が付く"), Panel->GetModel().HasDirty());
	Panel->ClickRemove();
	TestFalse(TEXT("消すと元の文に戻る"), Panel->GetModel().HasDirty());
	return true;
}

// 塊に入れる・出す（DEC-291(5)）：入れて出すと元の文に戻る。入れられない・出せない所は断る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventEditorNestTest, "Evs.Editor.Event.Nest", EvsEdtFlags)
bool FEvsEventEditorNestTest::RunTest(const FString& Parameters)
{
	FEvsEventEditModel Model;
	FString Message;
	FEvsEvPath At;
	if (!TestTrue(TEXT("GameData を読んで、試しのイベントを作れる（保存はしない）"), Model.Load(UEvsMasterDataSubsystem::GetGameDataDirectory(), Message) && Model.NewEvent(TEXT("ev_nest_test"), TEXT("talker_a"), Message)))
	{
		AddError(Message);
		return false;
	}
	auto RowOf = [&Model](const FEvsEvPath& Path)
	{
		const TArray<FEvsEvRow> Rows = Model.BuildRows();
		const int32 Index = EvsEdtFindRow(Rows, [&Path](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::Command && R.Path == Path; });
		return Index != INDEX_NONE ? Rows[Index] : FEvsEvRow();
	};
	// 台詞 l1 の後ろに、塊を持つ命令と台詞を 1 つずつ足して、台詞を入れて出す。どこへ入ったかも見る。
	struct FCase
	{
		EEvsEventCommand Kind;
		const TCHAR* Name;
		TArray<FEvsEvStep> Into;
	};
	const FCase Cases[] = {
		{ EEvsEventCommand::If, TEXT("もし"), { { EEvsEvSlot::Do, 1 }, { EEvsEvSlot::Then, 0 } } },
		{ EEvsEventCommand::Offer, TEXT("依頼"), { { EEvsEvSlot::Do, 1 }, { EEvsEvSlot::Then, 0 } } },
		{ EEvsEventCommand::Choose, TEXT("場合を選ぶ"), { { EEvsEvSlot::Do, 1 }, { EEvsEvSlot::Cases, 0 }, { EEvsEvSlot::Then, 0 } } },
	};
	const FEvsEvPath First = { { EEvsEvSlot::Do, 0 } };
	const FEvsEvPath Holder = { { EEvsEvSlot::Do, 1 } };
	for (const FCase& C : Cases)
	{
		FEvsEvPath Say;
		TestTrue(*FString::Printf(TEXT("%s と台詞を足せる"), C.Name), Model.Insert(RowOf(First), C.Kind, At, Message) && Model.Insert(RowOf(Holder), EEvsEventCommand::Say, Say, Message));
		const FString Before = Model.GetDoc()->Text;
		TestTrue(*FString::Printf(TEXT("%s：すぐ上の塊に入る"), C.Name), Model.PushIn(RowOf(Say), At, Message) && At == C.Into);
		TestNotEqual(*FString::Printf(TEXT("%s：文が変わる"), C.Name), Model.GetDoc()->Text, Before);
		TestTrue(*FString::Printf(TEXT("%s：塊のすぐ後ろへ出る"), C.Name), Model.PullOut(RowOf(At), At, Message) && At == Say);
		TestTrue(*FString::Printf(TEXT("%s：入れて出すと、元の文に戻る"), C.Name), Model.GetDoc()->Text.Equals(Before, ESearchCase::CaseSensitive));
		Model.Remove(RowOf(Say), At, Message);
		Model.Remove(RowOf(Holder), At, Message);
	}
	// 「そうでなければ」に中身があれば、そちらの終わりへ。
	FEvsEvPath Say;
	Model.Insert(RowOf(First), EEvsEventCommand::If, At, Message);
	FEvsEvRow Header;
	Header.Kind = EEvsEvRow::Header;
	Header.Path = Holder;
	Header.Slot = EEvsEvSlot::Else;
	Model.Insert(Header, EEvsEventCommand::Say, At, Message);
	Model.Insert(RowOf(Holder), EEvsEventCommand::Say, Say, Message);
	TestTrue(TEXT("「そうでなければ」に中身があれば、その終わりに入る"), Model.PushIn(RowOf(Say), At, Message) && At.Num() == 2 && At[1] == FEvsEvStep{ EEvsEvSlot::Else, 1 });

	TestFalse(TEXT("いちばん上の命令は、上に塊が無いので入れられない"), Model.PushIn(RowOf(First), At, Message));
	TestFalse(TEXT("いちばん外の命令は出せない"), Model.PullOut(RowOf(First), At, Message));
	TestFalse(TEXT("始まりの行は入れられない"), Model.PushIn(Model.BuildRows()[0], At, Message));
	TestFalse(TEXT("見出しは出せない"), Model.PullOut(Header, At, Message));
	Model.Remove(RowOf(Holder), At, Message);
	Model.Insert(RowOf(First), EEvsEventCommand::Choose, At, Message);
	Model.AddCase(RowOf(Holder), At, Message);
	const FString WithCases = Model.GetDoc()->Text;
	TestTrue(TEXT("場合そのものは、入れることも出すこともできない"), !Model.PushIn(RowOf(At), At, Message) && !Model.PullOut(RowOf(At), At, Message));
	TestTrue(TEXT("断ったときは、文を変えない"), Model.GetDoc()->Text.Equals(WithCases, ESearchCase::CaseSensitive));
	return true;
}

// ほかで書き換えられたとき（DEC-291(5)）：直しの無いものは読み直し、直しのあるものは選んだ方を残す。自分の保存では動かない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventEditorDiskTest, "Evs.Editor.Event.DiskChange", EvsEdtFlags)
bool FEvsEventEditorDiskTest::RunTest(const FString& Parameters)
{
	const FString Dir = EvsEdtCopyGameData();
	const FString FileA = Dir / TEXT("events/ev_talker_a.event.json");
	const FString FileB = Dir / TEXT("events/ev_talker_b.event.json");
	const FString Added = Dir / TEXT("events/ev_added.event.json");
	auto Rewrite = [](const FString& Path, const TCHAR* From, const TCHAR* To)
	{
		FString Text;
		return FFileHelper::LoadFileToString(Text, *Path) && Text.Contains(From) && FFileHelper::SaveStringToFile(Text.Replace(From, To), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	FEvsEventEditModel Model;
	FString Message;
	FEvsEvPath At;
	if (!TestTrue(TEXT("写しの GameData を読める"), Model.Load(Dir, Message) && Model.SelectDoc(Model.FindDoc(TEXT("ev_talker_a")))))
	{
		return false;
	}
	const int32 Count = Model.GetDocs().Num();
	TestTrue(TEXT("何も変わっていなければ、変化なし"), Model.FindDiskChanges().IsEmpty() && Model.ApplyDiskChanges(false, Message) == 0);

	// 自分の保存は、変化に数えない。
	Model.Insert(Model.BuildRows().Last(), EEvsEventCommand::Say, At, Message);
	Model.SaveAll(Message);
	TestTrue(TEXT("自分で保存したあとは、変化なし"), Model.FindDiskChanges().IsEmpty());

	// 直しの無いファイル：聞かずに読み直す。増えたもの・消えたものも。
	TestTrue(TEXT("ほかで村人の文を直す"), Rewrite(FileA, TEXT("ここは試験の場面です"), TEXT("外で直した文です")));
	FFileHelper::SaveStringToFile(TEXT("{ \"id\": \"ev_added\", \"start\": { \"by\": [\"use\"], \"who\": \"talker_a\" }, \"do\": [ { \"say\": \"l1\", \"text\": \"a\" } ] }\n"), *Added, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FEvsEventDiskChanges Changes = Model.FindDiskChanges();
	TestTrue(TEXT("変わったものと増えたものを見つけ、ぶつからない"), Changes.Changed.Num() == 2 && Changes.Conflicts.Num() == 0);
	TestEqual(TEXT("2 つ取り込む"), Model.ApplyDiskChanges(true, Message), 2);
	TestTrue(TEXT("開いているイベントはそのままで、外の文になる"), Model.GetDoc()->Def.Id == TEXT("ev_talker_a") && Model.GetDoc()->Text.Contains(TEXT("外で直した文です")) && !Model.HasDirty());
	TestTrue(TEXT("増えたイベントが並ぶ"), Model.GetDocs().Num() == Count + 1 && Model.FindDoc(TEXT("ev_added")) != INDEX_NONE);
	IFileManager::Get().Delete(*Added);
	TestTrue(TEXT("消えたイベントは一覧から外れる"), Model.ApplyDiskChanges(true, Message) == 1 && Model.GetDocs().Num() == Count && Model.FindDoc(TEXT("ev_added")) == INDEX_NONE);

	// ぶつかる：この画面の直しを残す。
	Model.Insert(Model.BuildRows().Last(), EEvsEventCommand::Say, At, Message);
	Model.SetField(At, EEvsEvField::Text, TEXT("画面で直した文"), Message);
	const FString Mine = Model.GetDoc()->Text;
	Rewrite(FileA, TEXT("外で直した文です"), TEXT("また外で直した文です"));
	Changes = Model.FindDiskChanges();
	TestTrue(TEXT("保存していない直しとぶつかる"), Changes.Conflicts.Num() == 1 && Changes.Conflicts[0].Contains(TEXT("ev_talker_a")));
	TestEqual(TEXT("ぶつかったまま保存しても、書かない"), Model.SaveAll(Message), 0);
	TestTrue(TEXT("書かなかったことを知らせる"), Message.Contains(TEXT("書かなかった")));
	Model.ApplyDiskChanges(true, Message);
	TestTrue(TEXT("残すと、画面の直しは保存していないまま残る"), Model.GetDoc()->Text.Equals(Mine, ESearchCase::CaseSensitive) && Model.GetDoc()->IsDirty() && Model.FindDiskChanges().IsEmpty());
	FString OnDisk;
	TestTrue(TEXT("残したあとに保存すると、画面の文になる"), Model.SaveAll(Message) == 1 && FFileHelper::LoadFileToString(OnDisk, *FileA) && OnDisk.Equals(Mine, ESearchCase::CaseSensitive));

	// ぶつかる：ファイルの中身にする。ほかのイベントの直しには触らない。
	Model.SetField(At, EEvsEvField::Text, TEXT("捨てる文"), Message);
	Model.SelectDoc(Model.FindDoc(TEXT("ev_talker_b")));
	Model.Insert(Model.BuildRows().Last(), EEvsEventCommand::Say, At, Message);
	Rewrite(FileA, TEXT("画面で直した文"), TEXT("外の文"));
	Model.ApplyDiskChanges(false, Message);
	const FEvsEventDoc& DocA = Model.GetDocs()[Model.FindDoc(TEXT("ev_talker_a"))];
	TestTrue(TEXT("捨てると、外の文になる"), DocA.Text.Contains(TEXT("外の文")) && !DocA.Text.Contains(TEXT("捨てる文")) && !DocA.IsDirty());
	TestTrue(TEXT("ほかのイベントの直しは残る"), Model.GetDoc()->Def.Id == TEXT("ev_talker_b") && Model.GetDoc()->IsDirty());
	// 直しているファイルが消えた：残せば、保存で作り直す。
	IFileManager::Get().Delete(*FileB);
	TestEqual(TEXT("消えたファイルも、直しがあればぶつかる"), Model.FindDiskChanges().Conflicts.Num(), 1);
	Model.ApplyDiskChanges(true, Message);
	TestTrue(TEXT("残して保存すると、ファイルができる"), Model.SaveAll(Message) == 1 && IFileManager::Get().FileExists(*FileB));

	// 大文字と小文字だけの違いも、変化として見る。
	const FString Lower = Model.GetDocs()[Model.FindDoc(TEXT("ev_talker_a"))].Text;
	FFileHelper::SaveStringToFile(Lower.Replace(TEXT("外の文"), TEXT("abc")), *FileA, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Model.ApplyDiskChanges(true, Message);
	Rewrite(FileA, TEXT("abc"), TEXT("ABC"));
	TestEqual(TEXT("大文字に直しただけでも、変化に数える"), Model.FindDiskChanges().Changed.Num(), 1);
	IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Dir), false, true);
	return true;
}

// 映像の資産の名前が変わったとき（DEC-291(6)）：playCinematic の古い名前だけを書き直す。台詞の文は変えない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventEditorRenameTest, "Evs.Editor.Event.RenameCinematic", EvsEdtFlags)
bool FEvsEventEditorRenameTest::RunTest(const FString& Parameters)
{
	const FString Dir = EvsEdtCopyGameData();
	const FString File = Dir / TEXT("events/ev_rename.event.json");
	const FString Root = EvsEvent::CinematicRoot();
	// 書き方を 4 つ：置き場からの短い名前・「.名前」付き・「/」で始まる場所・別の資産。台詞にも同じ名前を書いておく。
	const FString Original = TEXT(
		"{\n"
		"  \"id\": \"ev_rename\",\n"
		"  \"start\": { \"by\": [\"use\"], \"who\": \"talker_a\" },\n"
		"  \"do\": [\n"
		"    { \"say\": \"l1\", \"text\": \"SEQ_Old と \\\"playCinematic\\\": \\\"SEQ_Old\\\"\" },\n"
		"    { \"playCinematic\":   \"SEQ_Old\" }, { \"playCinematic\": \"SEQ_Old.SEQ_Old\" },\n"
		"    { \"playCinematic\": \"/Game/Evs/Art/Ground/Sequences/SEQ_Old\" },\n"
		"    { \"playCinematic\": \"SEQ_Old2\" }\n"
		"  ]\n"
		"}\n");
	FFileHelper::SaveStringToFile(Original, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FEvsEventEditModel Model;
	FString Message, OnDisk;
	if (!TestTrue(TEXT("写しの GameData を読める"), Model.Load(Dir, Message) && Model.SelectDoc(Model.FindDoc(TEXT("ev_rename")))))
	{
		return false;
	}
	TestEqual(TEXT("関わりの無い資産なら、何も書き直さない"), Model.RenameCinematic(Root + TEXT("SEQ_None.SEQ_None"), Root + TEXT("SEQ_X.SEQ_X"), Message), 0);
	TestEqual(TEXT("1 つのファイルを書き直す"), Model.RenameCinematic(Root + TEXT("SEQ_Old.SEQ_Old"), Root + TEXT("Tower/SEQ_New.SEQ_New"), Message), 1);
	FFileHelper::LoadFileToString(OnDisk, *File);
	const FString Expected = Original.Replace(TEXT(":   \"SEQ_Old\""), TEXT(":   \"Tower/SEQ_New\"")).Replace(TEXT("\"SEQ_Old.SEQ_Old\""), TEXT("\"Tower/SEQ_New.SEQ_New\""))
		.Replace(TEXT("Sequences/SEQ_Old\""), TEXT("Sequences/Tower/SEQ_New\""));
	TestTrue(TEXT("書き方を保ち、台詞の文・字下げ・別の資産の名前は 1 字も変えない"), OnDisk.Equals(Expected, ESearchCase::CaseSensitive));
	TestTrue(TEXT("画面の側も同じ文で、直していない・外での変化も無い"), Model.GetDoc()->Text.Equals(Expected, ESearchCase::CaseSensitive) && !Model.HasDirty() && Model.FindDiskChanges().IsEmpty());

	// 保存していない直しがあるとき：ファイルは名前だけを直し、画面の直しは保存していないまま残す。置き場の外へ動いたら、場所を全部書く。
	FEvsEvPath At;
	Model.Insert(Model.BuildRows()[0], EEvsEventCommand::Flag, At, Message);
	TestEqual(TEXT("直している途中でも書き直す"), Model.RenameCinematic(Root + TEXT("Tower/SEQ_New.SEQ_New"), TEXT("/Game/Other/SEQ_Far.SEQ_Far"), Message), 1);
	FFileHelper::LoadFileToString(OnDisk, *File);
	TestTrue(TEXT("ファイルには名前の変更だけが入る"), OnDisk.Contains(TEXT("\"/Game/Other/SEQ_Far\"")) && !OnDisk.Contains(TEXT("SEQ_New")) && !OnDisk.Contains(TEXT("\"flag\"")));
	TestTrue(TEXT("画面には直しも名前の変更もある"), Model.HasDirty() && Model.GetDoc()->Text.Contains(TEXT("\"flag\"")) && Model.GetDoc()->Text.Contains(TEXT("/Game/Other/SEQ_Far")) && !Model.GetDoc()->Text.Contains(TEXT("SEQ_New")));

	// 読めないファイルは書き直さず、名前を知らせる。
	const FString Broken = TEXT("{ \"id\": \"ev_rename\", \"do\": [ { \"playCinematic\": \"SEQ_Far\"");
	FFileHelper::SaveStringToFile(Broken, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FEvsEventEditModel Again;
	Again.Load(Dir, Message);
	TestTrue(TEXT("壊れたファイルは書き直さず、知らせる"), Again.RenameCinematic(TEXT("/Game/Other/SEQ_Far.SEQ_Far"), Root + TEXT("SEQ_Back.SEQ_Back"), Message) == 0 && Message.Contains(TEXT("ev_rename")));
	FFileHelper::LoadFileToString(OnDisk, *File);
	TestTrue(TEXT("壊れたファイルの中身はそのまま"), OnDisk.Equals(Broken, ESearchCase::CaseSensitive));
	IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Dir), false, true);
	return true;
}

// 映像の名前が変わったとき、章のデータ（chapters.json。DEC-445）も同じ決まりで書き直す。ほかは 1 字も変えない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventEditorRenameChapterTest, "Evs.Editor.Event.RenameChapterCinematic", EvsEdtFlags)
bool FEvsEventEditorRenameChapterTest::RunTest(const FString& Parameters)
{
	const FString Dir = EvsEdtCopyGameData();
	const FString File = Dir / TEXT("chapters.json");
	const FString Root = EvsEvent::CinematicRoot();
	FString Original, OnDisk, Message;
	if (!TestTrue(TEXT("写しの章のデータを読める"), FFileHelper::LoadFileToString(Original, *File) && Original.Contains(TEXT("\"LS_Evs01_LakeReveal\""))))
	{
		return false;
	}
	// 本物のデータ：当たる 1 か所だけが変わる。
	TestEqual(TEXT("関わりの無い資産なら、何も書き直さない"), EvsRenameChapterCinematics(Dir, Root + TEXT("LS_None.LS_None"), Root + TEXT("LS_X.LS_X"), Message), 0);
	TestTrue(TEXT("知らせも無く、ファイルもそのまま"), Message.IsEmpty() && FFileHelper::LoadFileToString(OnDisk, *File) && OnDisk.Equals(Original, ESearchCase::CaseSensitive));
	TestEqual(TEXT("湖の映像は 1 か所"), EvsRenameChapterCinematics(Dir, Root + TEXT("LS_Evs01_LakeReveal.LS_Evs01_LakeReveal"), Root + TEXT("Tower/LS_New.LS_New"), Message), 1);
	FFileHelper::LoadFileToString(OnDisk, *File);
	TestTrue(TEXT("その名前だけが変わり、ほかは 1 字も変わらない"), OnDisk.Equals(Original.Replace(TEXT("\"LS_Evs01_LakeReveal\""), TEXT("\"Tower/LS_New\"")), ESearchCase::CaseSensitive));

	// 書き方：始まりの映像・「.名前」付き・「/」で始まる場所は直す。似た名前・台詞・ほかの欄は直さない。
	const FString Mixed = TEXT(
		"{ \"openingCinematic\": \"LS_Old\",\n"
		"  \"cinematic\" : \"LS_Old.LS_Old\", \"cinematic\":\"/Game/Evs/Art/Ground/Sequences/LS_Old\",\n"
		"  \"cinematic\": \"LS_Old2\", \"title\": \"LS_Old\",\n"
		"  \"text\": \"\\\"cinematic\\\": \\\"LS_Old\\\"\", \"who\": \"cinematic\", \"goal\": \"LS_Old\" }\n");
	FFileHelper::SaveStringToFile(Mixed, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	TestEqual(TEXT("3 か所を書き直す"), EvsRenameChapterCinematics(Dir, Root + TEXT("LS_Old.LS_Old"), TEXT("/Game/Other/LS_Far.LS_Far"), Message), 3);
	FFileHelper::LoadFileToString(OnDisk, *File);
	const FString Expected = Mixed.Replace(TEXT("\"openingCinematic\": \"LS_Old\""), TEXT("\"openingCinematic\": \"/Game/Other/LS_Far\""))
		.Replace(TEXT("\"LS_Old.LS_Old\""), TEXT("\"/Game/Other/LS_Far.LS_Far\"")).Replace(TEXT("/Game/Evs/Art/Ground/Sequences/LS_Old"), TEXT("/Game/Other/LS_Far"));
	TestTrue(TEXT("置き場の外へ動いたら場所を全部書き、書き方は保つ"), OnDisk.Equals(Expected, ESearchCase::CaseSensitive));

	IFileManager::Get().Delete(*File);
	TestTrue(TEXT("読めなければ、ファイルの名前を入れて知らせる"), EvsRenameChapterCinematics(Dir, Root + TEXT("LS_Old.LS_Old"), Root + TEXT("LS_X.LS_X"), Message) == 0 && Message.Contains(TEXT("chapters.json")));
	IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Dir), false, true);
	return true;
}

// シーケンサーとのつなぎ（DEC-291(5)(7)。手引き 43）：映像の中の台詞・役の当てはめ・開けない理由・目印を置く。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventEditorCinematicTest, "Evs.Editor.Event.Cinematic", EvsEdtFlags)
bool FEvsEventEditorCinematicTest::RunTest(const FString& Parameters)
{
	// 試しのシーケンス（保存しない）：1 秒。役は「門衛」。
	ULevelSequence* Sequence = NewObject<ULevelSequence>(GetTransientPackage(), TEXT("LS_EvsEdtCinematic"), RF_Transient);
	Sequence->Initialize();
	TStrongObjectPtr<ULevelSequence> Keep(Sequence);
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	auto TickAt = [MovieScene](double Seconds) { return (Seconds * MovieScene->GetTickResolution()).FloorToFrame(); };
	MovieScene->SetPlaybackRange(FFrameNumber(0), TickAt(1.0).Value);
	const FName Guard(TEXT("門衛"));
	MovieScene->TagBinding(Guard, UE::MovieScene::FFixedObjectBindingID(MovieScene->AddPossessable(TEXT("Guard"), AActor::StaticClass()), MovieSceneSequenceID::Root));

	const FString Dir = EvsEdtCopyGameData();
	const FString Movie = Sequence->GetPathName();
	FFileHelper::SaveStringToFile(FString::Printf(TEXT("{ \"id\": \"ev_movie\", \"start\": { \"by\": [\"use\"], \"who\": \"talker_a\" }, \"do\": [ { \"playCinematic\": \"%s\" } ] }"), *Movie),
		*(Dir / TEXT("events/ev_movie.event.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FEvsEventEditModel Model;
	FString Message;
	if (!TestTrue(TEXT("写しの GameData を読める"), Model.Load(Dir, Message) && Model.SelectDoc(Model.FindDoc(TEXT("ev_movie")))))
	{
		return false;
	}
	auto MovieRow = [](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::Command && R.Label.StartsWith(TEXT("映像を流す")); };
	auto InsideEnd = [](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::End && R.Path.Num() == 1; };
	TArray<FEvsEvRow> Rows = Model.BuildRows();
	const int32 At = EvsEdtFindRow(Rows, MovieRow);
	const int32 End = EvsEdtFindRow(Rows, InsideEnd);
	if (!TestTrue(TEXT("映像の行と、その中の終わりの印がある"), At != INDEX_NONE && End == At + 1 && Model.GetDoc()->Errors.Num() == 0))
	{
		return false;
	}
	const FEvsEvPath MoviePath = Rows[At].Path;

	// 開く相手。
	FString Name;
	TestTrue(TEXT("映像の行と、その中の印からは、開く映像が分かる"), Model.GetCinematicToOpen(Rows[At], Name, Message) && Name == Movie && Model.GetCinematicToOpen(Rows[End], Name, Message) && Name == Movie);
	TestTrue(TEXT("始まりの行では、理由を出して断る"), !Model.GetCinematicToOpen(Rows[0], Name, Message) && Message.Contains(TEXT("映像を流す命令")));
	TestTrue(TEXT("無いシーケンスは、探した場所を出して断る"), !EvsEventSequencer::Open(TEXT("LS_NotThere"), Message) && Message.Contains(TEXT("シーケンスがありません")) && Message.Contains(TEXT("LS_NotThere")));
	TestTrue(TEXT("名前が空なら、理由を出して断る"), !EvsEventSequencer::Open(FString(), Message) && Message.Contains(TEXT("空")));
	TestTrue(TEXT("シーケンサーで開いていなければ、今の時間には置けない"), !EvsEventSequencer::PlaceMarkNow(Movie, TEXT("l1"), Message) && Message.Contains(TEXT("開いていません")));

	// 映像の中には台詞だけを足せる。目印が無い間は、その台詞が誤りになる。
	FEvsEvPath Say;
	TestTrue(TEXT("映像の中に印の命令は足せない"), !Model.Insert(Rows[End], EEvsEventCommand::Flag, Say, Message) && Message.Contains(TEXT("台詞だけ")));
	if (!TestTrue(TEXT("映像の中に台詞を足せる"), Model.Insert(Rows[End], EEvsEventCommand::Say, Say, Message) && Say.Num() == 2 && Model.FindCinematicOf(Say) == Model.FindCommand(MoviePath)))
	{
		return false;
	}
	Model.SetField(Say, EEvsEvField::Text, TEXT("とまれ"), Message);
	TestTrue(TEXT("目印の無い台詞は誤り"), Model.GetDoc()->Errors.Num() == 1 && Model.GetDoc()->Errors[0].Message.Contains(TEXT("目印")));

	// 目印を置く・動かす・断る。
	const FName LineId = Model.FindCommand(Say)->Id;
	TestTrue(TEXT("目印を置ける"), EvsEventSequencer::PlaceMark(*Sequence, LineId, TickAt(0.5), Message));
	Model.RecheckAll();
	TestEqual(TEXT("置いて確かめ直すと、誤りが消える"), Model.GetDoc()->Errors.Num(), 0);
	TestTrue(TEXT("もう一度置くと、同じ目印が動く"), EvsEventSequencer::PlaceMark(*Sequence, LineId, TickAt(0.25), Message) && MovieScene->GetMarkedFrames().Num() == 1
		&& MovieScene->GetMarkedFrames()[0].FrameNumber == TickAt(0.25) && MovieScene->GetMarkedFrames()[0].Label == TEXT("line:") + LineId.ToString());
	TestTrue(TEXT("再生の範囲の外には置けない"), !EvsEventSequencer::PlaceMark(*Sequence, LineId, TickAt(2.0), Message) && Message.Contains(TEXT("範囲の外")) && MovieScene->GetMarkedFrames()[0].FrameNumber == TickAt(0.25));
	TestTrue(TEXT("ID が空なら置けない"), !EvsEventSequencer::PlaceMark(*Sequence, NAME_None, TickAt(0.5), Message));
	MovieScene->SetMarkedFramesLocked(true);
	TestTrue(TEXT("目印に鍵がかかっていれば置けない"), !EvsEventSequencer::PlaceMark(*Sequence, LineId, TickAt(0.5), Message) && Message.Contains(TEXT("鍵")));
	MovieScene->SetMarkedFramesLocked(false);

	// 読む側：範囲の外と、台詞の目印でないものは数えない。同じ台詞なら早いほう。
	auto AddMark = [&](const TCHAR* Label, double Seconds)
	{
		FMovieSceneMarkedFrame Mark(TickAt(Seconds));
		Mark.Label = Label;
		MovieScene->AddMarkedFrame(Mark);
	};
	AddMark(TEXT("覚え書き"), 0.1);
	AddMark(TEXT("line:far"), 3.0);
	AddMark(*(TEXT("line:") + LineId.ToString()), 0.75);
	const TArray<EvsCinematic::FLineMark> Marks = EvsCinematic::LineMarks(*Sequence);
	TestTrue(TEXT("数える目印は 1 つで、早いほうの時刻"), Marks.Num() == 1 && Marks[0].Line == LineId && Marks[0].Tick == TickAt(0.25));
	// 同じ時刻に別の目印が並んでいても、動くのはこの台詞の目印だけ。
	AddMark(TEXT("覚え書き2"), 0.25);
	AddMark(TEXT("覚え書き3"), 0.25);
	auto TimesOf = [&](const FString& Label)
	{
		TArray<FFrameNumber> Times;
		for (const FMovieSceneMarkedFrame& Mark : MovieScene->GetMarkedFrames())
		{
			if (Mark.Label == Label)
			{
				Times.Add(Mark.FrameNumber);
			}
		}
		return Times;
	};
	TestTrue(TEXT("置き直すと、重なった目印も 1 つになる"), EvsEventSequencer::PlaceMark(*Sequence, LineId, TickAt(0.5), Message) && MovieScene->GetMarkedFrames().Num() == 5
		&& TimesOf(TEXT("line:") + LineId.ToString()) == TArray<FFrameNumber>({ TickAt(0.5) }));
	TestTrue(TEXT("同じ時刻にあった別の目印は動かない"), TimesOf(TEXT("覚え書き2")) == TArray<FFrameNumber>({ TickAt(0.25) }) && TimesOf(TEXT("覚え書き3")) == TArray<FFrameNumber>({ TickAt(0.25) }));

	// 役の当てはめ。
	TArray<FEvsEvCastRow> CastRows = Model.GetCast(MoviePath);
	TestTrue(TEXT("シーケンスの役が並ぶ"), CastRows.Num() == 1 && CastRows[0].Role == Guard && CastRows[0].Who.IsNone() && CastRows[0].bInSequence);
	TestTrue(TEXT("役に人を当てはめると、台本に書かれる"), Model.SetCast(MoviePath, Guard, TEXT("talker_a"), Message) && Model.GetDoc()->Text.Contains(TEXT("\"cast\"")) && Model.GetDoc()->Text.Contains(TEXT("talker_a")) && Model.GetDoc()->Errors.Num() == 0);
	TestTrue(TEXT("シーケンスに無い役は誤りになり、欄にも残る"), Model.SetCast(MoviePath, TEXT("いない役"), EvsEvent::HeroSpeaker, Message) && Model.GetDoc()->Errors.Num() == 1);
	CastRows = Model.GetCast(MoviePath);
	TestTrue(TEXT("台本にだけある役と分かる"), CastRows.Num() == 2 && CastRows[0].Who == TEXT("talker_a") && !CastRows[1].bInSequence);
	Model.SetCast(MoviePath, TEXT("いない役"), NAME_None, Message);
	Model.SetCast(MoviePath, Guard, NAME_None, Message);
	TestTrue(TEXT("当てはめをやめると、書かれなくなる"), !Model.GetDoc()->Text.Contains(TEXT("\"cast\"")) && Model.GetDoc()->Errors.Num() == 0);

	// 確かめ直しても、画面で直してできた誤りは消えない。
	Model.SetField(MoviePath, EEvsEvField::Name, TEXT(""), Message);
	const int32 EmptyNameErrors = Model.GetDoc()->Errors.Num();
	Model.RecheckAll();
	FEvsEventTrial Trial;
	TestTrue(TEXT("名前が空の誤りは、確かめ直しても残り、流せない"), EmptyNameErrors > 0 && Model.GetDoc()->Errors.Num() == EmptyNameErrors && !Model.MakeTrial(FEvsEvPath(), Trial, Message));
	Model.SetField(MoviePath, EEvsEvField::Name, Movie, Message);
	TestEqual(TEXT("名前を戻すと、誤りも消える"), Model.GetDoc()->Errors.Num(), 0);

	// 塊から出す・入れる。プレビューの続きは、映像の中の台詞にも進む。
	FEvsEvPath Next;
	TestTrue(TEXT("映像の行から進むと、中の台詞が出る"), Model.FindNextShown(MoviePath, Next) && Next == Say);
	Rows = Model.BuildRows();
	const int32 Inside = EvsEdtFindRow(Rows, [&Say](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::Command && R.Path == Say; });
	const FString Before = Model.GetDoc()->Text;
	FEvsEvPath Moved;
	if (TestTrue(TEXT("中の台詞を外へ出せる"), Inside != INDEX_NONE && Model.PullOut(Rows[Inside], Moved, Message) && Moved.Num() == 1))
	{
		Rows = Model.BuildRows();
		const int32 Outside = EvsEdtFindRow(Rows, [&Moved](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::Command && R.Path == Moved; });
		TestTrue(TEXT("すぐ上の映像へ入れると、元の文に戻る"), Outside != INDEX_NONE && Model.PushIn(Rows[Outside], Moved, Message) && Moved == Say && Model.GetDoc()->Text == Before);
	}
	IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Dir), false, true);
	return true;
}

// 誤りのあるイベントは流さない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventEditorTrialTest, "Evs.Editor.Event.TrialRefuse", EvsEdtFlags)
bool FEvsEventEditorTrialTest::RunTest(const FString& Parameters)
{
	FEvsEventEditModel Model;
	FString Message;
	FEvsEventTrial Trial;
	TestFalse(TEXT("イベントが無ければ流せない"), Model.MakeTrial(FEvsEvPath(), Trial, Message));
	if (!TestTrue(TEXT("GameData を読める"), Model.Load(UEvsMasterDataSubsystem::GetGameDataDirectory(), Message) && Model.SelectDoc(Model.FindDoc(TEXT("ev_talker_a")))))
	{
		return false;
	}
	const TArray<FEvsEvRow> Rows = Model.BuildRows();
	const int32 Say = EvsEdtFindRow(Rows, [](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::Command && R.Label.StartsWith(TEXT("台詞 l1")); });
	if (!TestTrue(TEXT("台詞の行がある"), Say != INDEX_NONE))
	{
		return false;
	}
	Model.SetField(Rows[Say].Path, EEvsEvField::Text, TEXT("保存していない文"), Message);
	TestTrue(TEXT("いまの画面の文で流す"), Model.MakeTrial(Rows[Say].Path, Trial, Message) && EvsEvent::ToJson(Trial.Event).Contains(TEXT("保存していない文")) && Trial.FromLine == Model.FindCommand(Rows[Say].Path)->Line);
	Model.SetField(Rows[Say].Path, EEvsEvField::Text, TEXT(""), Message);
	TestTrue(TEXT("本文の空の誤りがあれば流さず、誤りの行を出す"), !Model.MakeTrial(FEvsEvPath(), Trial, Message) && Message.Contains(TEXT("error:")) && Message.Contains(TEXT("本文")));
	return true;
}

// 書き方の決まり（DEC-291(6)）：命令の種類と項目が、読み込みの検査と同じ。置いてあるファイルも同じ（違えば Tools/event_check.bat で作り直す）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventEditorSchemaTest, "Evs.Editor.Event.Schema", EvsEdtFlags)
bool FEvsEventEditorSchemaTest::RunTest(const FString& Parameters)
{
	const FString Dir = EvsEdtCopyGameData();
	FEvsMasterData Data;
	const TArray<FString> Lines = EvsEventCheck::Run(Dir, Data);
	TestTrue(TEXT("確かめの結果は、まとめの 1 行だけ（誤りなし）"), Lines.Num() == 1 && Lines[0].Contains(TEXT("誤り 0")));
	const TMap<FString, TArray<FString>> Fields = EvsEvent::CommandFields();
	TestTrue(TEXT("命令の表は空でなく、種類の名前も項目に入る"), Fields.Num() > 0 && Fields.Contains(TEXT("say")) && Fields[TEXT("say")].Contains(TEXT("say")) && Fields[TEXT("say")].Contains(TEXT("text")));
	auto CheckKinds = [&](const FString& Text, const TCHAR* What)
	{
		TSharedPtr<FJsonObject> Root;
		if (!TestTrue(*FString::Printf(TEXT("%s：JSON として読める"), What), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid()))
		{
			return;
		}
		const TArray<TSharedPtr<FJsonValue>>& Kinds = Root->GetObjectField(TEXT("definitions"))->GetObjectField(TEXT("command"))->GetArrayField(TEXT("anyOf"));
		TestEqual(*FString::Printf(TEXT("%s：命令の種類の数"), What), Kinds.Num(), Fields.Num());
		for (const TSharedPtr<FJsonValue>& Kind : Kinds)
		{
			const FString Name = Kind->AsObject()->GetArrayField(TEXT("required"))[0]->AsString();
			const TSharedPtr<FJsonObject> Properties = Kind->AsObject()->GetObjectField(TEXT("properties"));
			const TArray<FString>* Known = Fields.Find(Name);
			bool bSame = Known && Known->Num() == Properties->Values.Num();
			for (const FString& Field : Known ? *Known : TArray<FString>())
			{
				bSame &= Properties->HasField(Field);
			}
			TestTrue(*FString::Printf(TEXT("%s：命令「%s」の項目が、読み込みの検査と同じ"), What, *Name), bSame);
		}
	};
	const FString Made = EvsEventSchema::Make(Data);
	CheckKinds(Made, TEXT("作った決まり"));
	TestTrue(TEXT("人・クエスト・品・印の名前が入る"), Made.Contains(TEXT("\"talker_a\"")) && Made.Contains(TEXT("\"q_first_hunt\"")) && Made.Contains(TEXT("\"potion\"")) && Made.Contains(TEXT("\"story.met_villager\"")));
	FString OnDisk;
	TestTrue(TEXT("event.schema.json がある"), FFileHelper::LoadFileToString(OnDisk, *EvsEventSchema::FilePath(Dir)));
	CheckKinds(OnDisk, TEXT("置いてある決まり"));

	// 書くのは、中身が変わったときだけ。誤りがある間は書かない。
	EvsEventSchema::Write(Data, Dir);
	TestFalse(TEXT("同じ中身なら書かない"), EvsEventSchema::Write(Data, Dir));
	IFileManager::Get().Delete(*EvsEventSchema::FilePath(Dir));
	Data.EventErrors.AddDefaulted();
	TestFalse(TEXT("誤りがある間は書かない"), EvsEventSchema::Write(Data, Dir) || IFileManager::Get().FileExists(*EvsEventSchema::FilePath(Dir)));
	Data.EventErrors.Reset();
	FEvsMasterData Again;
	TestTrue(TEXT("無ければ作る。ゲームの読み込みには混ざらない"), EvsEventSchema::Write(Data, Dir) && EvsEventCheck::Run(Dir, Again).Num() == 1 && Again.Events.Num() == Data.Events.Num());
	IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Dir), false, true);
	return true;
}

// 画面の画像（Work/Screens）：窓のプレビューと JSON の区画。GPU が要る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsEventEditorShotTest, "EvsGpu.Editor.EventPanelShot", EvsEdtFlags)
bool FEvsEventEditorShotTest::RunTest(const FString& Parameters)
{
	TSharedRef<SEvsEventPanel> Panel = SNew(SEvsEventPanel);
	Panel->SelectEvent(TEXT("ev_talker_a"));
	const TArray<TSharedPtr<FEvsEvRow>>& Rows = Panel->GetRows();
	const int32 Offer = Rows.IndexOfByPredicate([](const TSharedPtr<FEvsEvRow>& R) { return R->Label.StartsWith(TEXT("依頼：q_first_hunt")); });
	Panel->SelectRow(Offer);
	const FVector2D Size(1600.f, 900.f);
	auto Shot = [&](const TCHAR* Name)
	{
		TSharedRef<FWidgetRenderer> Renderer = MakeShared<FWidgetRenderer>(true);
		UTextureRenderTarget2D* Target = FWidgetRenderer::CreateTargetFor(Size, TF_Bilinear, true);
		Target->AddToRoot();
		// 1 回目は並べ方を決めるだけなので、2 回描く。
		Renderer->DrawWidget(Target, Panel, Size, 0.016f);
		Renderer->DrawWidget(Target, Panel, Size, 0.016f);
		FlushRenderingCommands();
		TArray<FColor> Pixels;
		const bool bRead = Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
		Target->RemoveFromRoot();
		if (!TestTrue(*FString::Printf(TEXT("%s を読める"), Name), bRead && Pixels.Num() == int32(Size.X * Size.Y)))
		{
			return;
		}
		for (FColor& P : Pixels)
		{
			P.A = 255;
		}
		TArray64<uint8> Png;
		FImageUtils::PNGCompressImageArray(int32(Size.X), int32(Size.Y), TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
		const FString Path = FPaths::ProjectDir() / TEXT("Work/Screens") / Name;
		TestTrue(*FString::Printf(TEXT("%s を書ける"), Name), FFileHelper::SaveArrayToFile(Png, *Path));
		AddInfo(FPaths::ConvertRelativePathToFull(Path));
	};
	Panel->ShowBottom(0);
	Shot(TEXT("event_editor_preview.png"));
	Panel->ShowBottom(1);
	Shot(TEXT("event_editor_json.png"));
	return true;
}

#endif
