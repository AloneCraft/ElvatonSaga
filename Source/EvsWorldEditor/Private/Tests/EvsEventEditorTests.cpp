// イベントの編集画面（DEC-291 の 4 節。作る順の 3 段目）の試験。
// 中身（FEvsEventEditModel）は GameData の写し（Work/Scratch/EventEditorTest）で、直す・保存する・読み直すまで確かめる（正本は書き換えない）。
// 画面（SEvsEventPanel）は本物のボタンの処理を呼び、窓のプレビューと JSON の区画を確かめる（保存はしない）。
// 画面の画像（Work/Screens/event_editor_*.png）は GPU が要るので EvsGpu.Editor.EventPanelShot（Tools/test_gpu.bat）。
#include "Misc/AutomationTest.h"
#include "EvsEventEditor.h"
#include "EvsEventPanel.h"
#include "EvsGameSubsystems.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "TextureResource.h"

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
	// 仮の場面の 3 人と、いずみの詩人 6 人（DEC-298・DEC-300・DEC-302）、ラバン城の王と人々 27 人（DEC-305）、アルデラの老王と人々 40 人（DEC-313・455）、ハダルの老人 1 人（DEC-328）、ドルフの山の人々 9（DEC-442）と、章と神殿の人々。
	TestTrue(TEXT("イベントが 168 件、誤りなし、直していない"), Model.GetDocs().Num() == 168 && Model.GetAllErrors().Num() == 0 && !Model.HasDirty());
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

	// 品を取り上げる命令（DEC-459）と、仲間の命令（DEC-461）：選んで直せて、一覧に名前が出る。
	{
		FEvsEventEditModel Luna;
		Luna.Load(Dir, Message);
		TestTrue(TEXT("ルーナの台本を選べる"), Luna.SelectDoc(Luna.FindDoc(TEXT("ev_luna"))));
		TArray<FEvsEvRow> LunaRows = Luna.BuildRows();
		const int32 JoinRow = EvsEdtFindRow(LunaRows, [](const FEvsEvRow& R) { return R.Kind == EEvsEvRow::Command && R.Label == TEXT("仲間に加わる：10（ルーナ）"); });
		if (TestTrue(TEXT("加わる命令の行に、人の名前が出る"), JoinRow != INDEX_NONE))
		{
			const FEvsEvPath JoinPath = LunaRows[JoinRow].Path;
			TestTrue(TEXT("人物 ID を直せる"), Luna.SetField(JoinPath, EEvsEvField::Name, TEXT("99"), Message) && Luna.GetAllErrors().Num() > 0);
			Luna.SetField(JoinPath, EEvsEvField::Name, TEXT("10"), Message);
			TestTrue(TEXT("直し戻すと誤りが消える"), Luna.GetAllErrors().Num() == 0 && !Luna.HasDirty());
			FEvsEvPath Take;
			TestTrue(TEXT("品を取り上げる命令を足し、品を選べる"), Luna.Insert(LunaRows[JoinRow], EEvsEventCommand::RemoveItem, Take, Message)
				&& Luna.SetField(Take, EEvsEvField::Name, TEXT("key_suishou_dama"), Message) && Luna.GetAllErrors().Num() == 0);
		}
	}

	// 新しいイベント：ID の書き方と重なりを断る。相手が同じきっかけのイベントを持てば誤り。
	TestFalse(TEXT("大文字や - の入った ID は断る"), Again.NewEvent(TEXT("Ev-1"), TEXT("talker_a"), Message));
	TestFalse(TEXT("ある ID は断る"), Again.NewEvent(TEXT("ev_talker_a"), TEXT("talker_a"), Message));
	TestTrue(TEXT("新しいイベントを作れる"), Again.NewEvent(TEXT("ev_new"), TEXT("talker_a"), Message) && Again.GetDoc()->Def.Id == TEXT("ev_new"));
	TestTrue(TEXT("同じ人に話しかけのイベントが二つは誤り"), Again.GetDoc()->Errors.ContainsByPredicate([](const FEvsEventError& E) { return E.Message.Contains(TEXT("二つあります")); }));
	TestTrue(TEXT("きっかけを外すと、きっかけが無い誤り"), Again.SetStart(TEXT("talker_a"), false, false, true, Message)
		&& Again.GetDoc()->Errors.ContainsByPredicate([](const FEvsEventError& E) { return E.Message.Contains(TEXT("きっかけ")); }));
	TestTrue(TEXT("一度だけにすると JSON に once"), Again.GetDoc()->Text.Contains(TEXT("\"once\": true")));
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
