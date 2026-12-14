// 物語の章（DEC-318）の試験：章のデータ・決まり・第 1 章と第 2 章を最初から最後まで進める流れ・古い保存。

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EvsChapters.h"
#include "EvsEvents.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	const EAutomationTestFlags ChpFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;
	const FName ChpCh01(TEXT("ch01"));
	const FName ChpCh02(TEXT("ch02"));

	// 世界 W1 のサイナス城下（章の町）の中心と、城の階段の下の点（m）を、正本の町のファイルから読む。
	bool ChpReadTown(FVector2D& OutCenterM, FVector2D& OutCastleFootM, bool& bOutHasCastle, FVector2D* OutCastleCenterM = nullptr, double* OutCastleYawDeg = nullptr)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *(FPaths::ProjectDir() / TEXT("WorldData/W1/towns/TWN-000801.json"))))
		{
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			return false;
		}
		const TSharedPtr<FJsonObject> Center = Root->GetObjectField(TEXT("center"));
		OutCenterM = FVector2D(Center->GetNumberField(TEXT("x")), Center->GetNumberField(TEXT("y")));
		bOutHasCastle = false;
		for (const TSharedPtr<FJsonValue>& Value : Root->GetArrayField(TEXT("buildings")))
		{
			const TSharedPtr<FJsonObject> Building = Value->AsObject();
			if (Building->GetStringField(TEXT("type")) == TEXT("Castle"))
			{
				const TSharedPtr<FJsonObject> Local = Building->GetObjectField(TEXT("localPos"));
				const double Yaw = FMath::DegreesToRadians(Building->GetNumberField(TEXT("localYawDeg")));
				// 城の奥行は 30m（EvsWorldDocOps::BuildingSizeM）。正面の縁から外へ 1.5m が階段の下。
				OutCastleFootM = FVector2D(Local->GetNumberField(TEXT("x")), Local->GetNumberField(TEXT("y"))) + FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw)) * (15.0 + 1.5);
				if (OutCastleCenterM) { *OutCastleCenterM = FVector2D(Local->GetNumberField(TEXT("x")), Local->GetNumberField(TEXT("y"))); }
				if (OutCastleYawDeg) { *OutCastleYawDeg = Building->GetNumberField(TEXT("localYawDeg")); }
				bOutHasCastle = true;
			}
		}
		return true;
	}

	// 印と章の進みだけを持つ、ゲームの代わり。イベントは本物の GameData/events を使う。
	struct FChpGame
	{
		const FEvsMasterData* Data = nullptr;
		TSet<FName> Flags;
		FName Chapter = ChpCh01;
		int32 Step = 0;
		FVector2D TownM = FVector2D::ZeroVector;

		EvsEvent::FContext Context()
		{
			EvsEvent::FContext C;
			C.HasFlag = [this](FName F) { return Flags.Contains(F); };
			C.SetFlag = [this](FName F) { Flags.Add(F); };
			C.ClearFlag = [this](FName F) { Flags.Remove(F); };
			C.AtChapter = [this](FName Ch, int32 Number) { return EvsChapter::AtLeast(Data->Chapters, Chapter, Step, Ch, Number); };
			return C;
		}
		// 話しかけて、最後の台詞まで送る。出た台詞を返す。
		TArray<FString> Talk(FName Who)
		{
			TArray<FString> Lines;
			const FEvsEventDef* Event = Data->FindEvent(Who, TEXT("talk"));
			if (!Event)
			{
				return Lines;
			}
			EvsEvent::FRunner Runner;
			FName Speaker;
			FString Text;
			EvsEvent::FContext C = Context();
			EvsEvent::FRunner::EStop Stop = Runner.Start(*Event, C, Speaker, Text);
			while (Stop == EvsEvent::FRunner::EStop::Line)
			{
				Lines.Add(Text);
				Stop = Runner.Continue(C, Speaker, Text);
			}
			return Lines;
		}
		// 主人公が HeroM にいるとき、済んだ手順を進める（ゲームは 1 フレームに 1 つずつ進める）。
		int32 Update(const FVector2D& HeroM)
		{
			const FEvsChapterDef* Def = EvsChapter::Find(Data->Chapters, Chapter);
			int32 Advanced = 0;
			while (Def && Def->Steps.IsValidIndex(Step)
				&& EvsChapter::IsStepDone(Def->Steps[Step], [this](FName F) { return Flags.Contains(F); }, HeroM, TownM, true))
			{
				++Step;
				++Advanced;
			}
			return Advanced;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterRulesTest, "Evs.Game.Chapter.Rules", ChpFlags)
bool FEvsChapterRulesTest::RunTest(const FString& Parameters)
{
	FEvsChapterFile File;
	FEvsChapterDef& A = File.Chapters.AddDefaulted_GetRef();
	A.Id = TEXT("ca");
	A.Title = TEXT("一つ目");
	A.Town = TEXT("T");
	FEvsChapterStepDef& Talk = A.Steps.AddDefaulted_GetRef();
	Talk.Goal = TEXT("話す");
	Talk.Flags = { TEXT("story.a1"), TEXT("story.a2") };
	FEvsChapterStepDef& Go = A.Steps.AddDefaulted_GetRef();
	Go.Goal = TEXT("行く");
	Go.Place = FVector2D(10.0, 0.0);
	Go.RadiusM = 5.0;
	FEvsChapterDef& B = File.Chapters.AddDefaulted_GetRef();
	B.Id = TEXT("cb");
	B.Number = 2;
	B.Title = TEXT("二つ目");
	FEvsChapterStepDef& BStep = B.Steps.AddDefaulted_GetRef();
	BStep.Goal = TEXT("終える");
	BStep.Place = FVector2D(0.0, 0.0);
	BStep.World = true;
	BStep.RadiusM = 1.0;

	TArray<FString> Errors;
	TestTrue(TEXT("正しい章は通る"), EvsChapter::Validate(File, {}, Errors) && Errors.Num() == 0);
	Errors.Reset();
	TestFalse(TEXT("イベントが立てない印は断る"), EvsChapter::Validate(File, { FName(TEXT("story.a1")) }, Errors));
	TestTrue(TEXT("立たない印を名指しする"), Errors.ContainsByPredicate([](const FString& E) { return E.Contains(TEXT("story.a2")); }));
	{
		FEvsChapterFile Bad = File;
		Bad.Chapters[0].Steps[0].RadiusM = 3.0;	// 印と場所の両方
		Bad.Chapters[0].Steps[1].Goal = TEXT(" ");
		Bad.Chapters[1].Id = TEXT("ca");
		Bad.Chapters[1].Steps[0].Flags = { TEXT("quest.x") };
		TArray<FString> BadErrors;
		TestFalse(TEXT("壊した章は断る"), EvsChapter::Validate(Bad, {}, BadErrors));
		for (const TCHAR* Part : { TEXT("どちらか一方"), TEXT("目的（goal）が空"), TEXT("重なって"), TEXT("story. で始めて") })
		{
			TestTrue(FString::Printf(TEXT("理由「%s」が出る"), Part), BadErrors.ContainsByPredicate([Part](const FString& E) { return E.Contains(Part); }));
		}
	}

	const FVector2D Town(100.0, 200.0);
	auto Has = [](FName F) { return F == FName(TEXT("story.a2")); };
	auto None = [](FName) { return false; };
	TestTrue(TEXT("印のどれか 1 つで済む"), EvsChapter::IsStepDone(Talk, Has, FVector2D::ZeroVector, Town, true));
	TestFalse(TEXT("印が無ければ済まない"), EvsChapter::IsStepDone(Talk, None, FVector2D::ZeroVector, Town, true));
	TestTrue(TEXT("町の中心からのずれの場所に着くと済む"), EvsChapter::IsStepDone(Go, None, FVector2D(112.0, 201.0), Town, true));
	TestFalse(TEXT("半径の外では済まない"), EvsChapter::IsStepDone(Go, None, FVector2D(116.0, 200.0), Town, true));
	TestFalse(TEXT("町が無い世界では、町を基準にする場所は済まない"), EvsChapter::IsStepDone(Go, None, FVector2D(10.0, 0.0), Town, false));
	TestTrue(TEXT("世界の座標の場所は町が無くても済む"), EvsChapter::IsStepDone(BStep, None, FVector2D(0.5, 0.0), Town, false));

	FName Ch;
	int32 Number = 0;
	TestTrue(TEXT("条件 chapter:ca.2 を分ける"), EvsChapter::ParseCondition(TEXT("chapter:ca.2"), Ch, Number) && Ch == FName(TEXT("ca")) && Number == 2);
	TestFalse(TEXT("番号の無い条件は形が違う"), EvsChapter::ParseCondition(TEXT("chapter:ca"), Ch, Number));
	TestFalse(TEXT("番号 0 は形が違う"), EvsChapter::ParseCondition(TEXT("chapter:ca.0"), Ch, Number));
	TestFalse(TEXT("手順 1 にいるとき、手順 2 の条件は偽"), EvsChapter::AtLeast(File, TEXT("ca"), 0, TEXT("ca"), 2));
	TestTrue(TEXT("手順 2 にいるとき、手順 2 の条件は真"), EvsChapter::AtLeast(File, TEXT("ca"), 1, TEXT("ca"), 2));
	TestTrue(TEXT("章を終えたら、その章のどの番号も真"), EvsChapter::AtLeast(File, TEXT("ca"), 2, TEXT("ca"), 3));
	TestTrue(TEXT("後の章にいれば、前の章の条件は真"), EvsChapter::AtLeast(File, TEXT("cb"), 0, TEXT("ca"), 2));
	TestFalse(TEXT("前の章にいれば、後の章の条件は偽"), EvsChapter::AtLeast(File, TEXT("ca"), 2, TEXT("cb"), 1));
	TestFalse(TEXT("知らない章の条件は偽"), EvsChapter::AtLeast(File, TEXT("ca"), 0, TEXT("cz"), 1));

	TestTrue(TEXT("次の章は並びの次"), EvsChapter::Next(File, TEXT("ca")) == &File.Chapters[1]);
	TestNull(TEXT("最後の章の次は無い"), EvsChapter::Next(File, TEXT("cb")));
	TestNull(TEXT("知らない章の次は無い"), EvsChapter::Next(File, TEXT("cz")));
	{
		FEvsChapterFile Bad = File;
		Bad.Chapters[0].Steps[1].SetHours = 24.0;
		TArray<FString> BadErrors;
		TestFalse(TEXT("24 時は断る"), EvsChapter::Validate(Bad, {}, BadErrors));
		TestTrue(TEXT("時刻の誤りを名指しする"), BadErrors.ContainsByPredicate([](const FString& E) { return E.Contains(TEXT("setHours")); }));
		Bad.Chapters[0].Steps[1].SetHours = 20.0;
		BadErrors.Reset();
		TestTrue(TEXT("20 時は通る"), EvsChapter::Validate(Bad, {}, BadErrors) && BadErrors.Num() == 0);
	}

	TestEqual(TEXT("画面の隅の 1 行"), EvsChapter::HudLine(A, 0), FString(TEXT("第 1 章　一つ目｜話す")));
	TestEqual(TEXT("終えた章は「おわり」"), EvsChapter::HudLine(A, 2), FString(TEXT("第 1 章　一つ目｜おわり")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterOneFlowTest, "Evs.Game.Chapter.One", ChpFlags)
bool FEvsChapterOneFlowTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		for (const FString& E : Errors) { AddInfo(E); }
		return false;
	}
	for (const FEvsEventError& E : Data.EventErrors)
	{
		AddError(E.ToString());
	}
	const FEvsChapterDef* One = EvsChapter::Find(Data.Chapters, ChpCh01);
	if (!TestNotNull(TEXT("第 1 章がある"), One))
	{
		return false;
	}
	TestEqual(TEXT("第 1 章の名前"), One->Title, FString(TEXT("舟の出ない朝")));
	TestEqual(TEXT("第 1 章の手順は 6 つ"), One->Steps.Num(), 6);
	TestEqual(TEXT("第 1 章の町はサイナス城下"), One->Town, FString(TEXT("TWN-000801")));

	FVector2D TownM;
	FVector2D CastleFootM;
	bool bHasCastle = false;
	if (!TestTrue(TEXT("サイナス城下の町のファイルを読める"), ChpReadTown(TownM, CastleFootM, bHasCastle)))
	{
		return false;
	}
	// 章の人は、サイナス城下の中心からのずれに立つ。門衛は城の階段の下のそば（階段の上り口はふさがない）。
	for (const TCHAR* Id : { TEXT("ch01_fishmonger"), TEXT("ch01_child"), TEXT("ch01_merchant"), TEXT("ch01_guard") })
	{
		const FEvsTalkerDef* Talker = Data.Scenario.Talkers.FindByPredicate([Id](const FEvsTalkerDef& T) { return T.Id == FName(Id); });
		if (TestNotNull(FString::Printf(TEXT("%s がいる"), Id), Talker))
		{
			TestEqual(FString::Printf(TEXT("%s はサイナス城下の人"), Id), Talker->Town, FString(TEXT("TWN-000801")));
			TestTrue(FString::Printf(TEXT("%s は町の中（中心から 80m 以内）"), Id), Talker->Location.Size() <= 80.0);
			TestNotNull(FString::Printf(TEXT("%s に話しかけるイベントがある"), Id), Data.FindEvent(FName(Id), TEXT("talk")));
		}
		if (bHasCastle && FCString::Strcmp(Id, TEXT("ch01_guard")) == 0 && Talker)
		{
			const double Distance = FVector2D::Distance(Talker->Location, CastleFootM);
			TestTrue(FString::Printf(TEXT("門衛は城の階段の下のそば（%.1fm）"), Distance), Distance <= 8.0 && FMath::Abs(Talker->Location.X - (CastleFootM.X)) > 5.0 + 1.0);
		}
	}
	TestTrue(TEXT("サイナス城がある"), bHasCastle);

	FChpGame Game;
	Game.Data = &Data;
	Game.TownM = TownM;
	const FVector2D StartM = TownM + One->Start;
	TestEqual(TEXT("はじめは手順 1"), Game.Step, 0);
	TestTrue(TEXT("画面の隅に章と目的"), EvsChapter::HudLine(*One, 0).Contains(TEXT("第 1 章　舟の出ない朝｜魚屋と話す")));

	// 順番より先の人に話しても、章は進まない。
	Game.Talk(TEXT("ch01_child"));
	Game.Talk(TEXT("ch01_merchant"));
	Game.Talk(TEXT("ch01_guard"));
	TestEqual(TEXT("子ども・商人・門衛に先に話しても進まない"), Game.Update(StartM), 0);
	TestFalse(TEXT("門衛の印はまだ立たない"), Game.Flags.Contains(TEXT("story.ch01_gate")));

	const TArray<FString> Fish = Game.Talk(TEXT("ch01_fishmonger"));
	TestTrue(TEXT("魚屋の最初の台詞（脚本 1-1）"), Fish.Num() > 0 && Fish[0].Contains(TEXT("あと一台いけるかい")));
	TestEqual(TEXT("魚屋と話すと手順 2 へ"), Game.Update(StartM), 1);
	TestTrue(TEXT("魚屋にもう一度話すと、別の台詞"), Game.Talk(TEXT("ch01_fishmonger")).Num() > 0);
	TestEqual(TEXT("出発点では舟を見たことにならない"), Game.Update(StartM), 0);
	TestEqual(TEXT("舟着き場に着くと手順 3 へ"), Game.Update(TownM + One->Steps[1].Place), 1);

	const TArray<FString> Child = Game.Talk(TEXT("ch01_child"));
	TestTrue(TEXT("子どもの台詞（脚本 1-2）"), Child.Num() > 0 && Child[0].Contains(TEXT("背が届かなかった")));
	TestEqual(TEXT("子どもか商人に聞くと手順 4 へ（両方は要らない）"), Game.Update(StartM), 1);

	TestEqual(TEXT("町の中では山崩れに着かない"), Game.Update(StartM), 0);
	TestEqual(TEXT("山崩れのふもとに着くと手順 5 へ"), Game.Update(One->Steps[3].Place), 1);
	TestEqual(TEXT("小山の上に着くと手順 6 へ"), Game.Update(One->Steps[4].Place), 1);
	TestTrue(TEXT("小山の上の場面に、赤い車輪の台詞（脚本 1-3）"), One->Steps[4].Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("hero") && L.Text.Contains(TEXT("赤い車輪")); }));

	Game.Talk(TEXT("ch01_guard"));
	TestEqual(TEXT("門衛に知らせると章を終える"), Game.Update(StartM), 1);
	TestEqual(TEXT("終えた手順の番号は手順の数"), Game.Step, One->Steps.Num());
	TestTrue(TEXT("終えたら画面の隅は「おわり」"), EvsChapter::HudLine(*One, Game.Step).Contains(TEXT("おわり")));
	TestEqual(TEXT("終えたあとは何をしても進まない"), Game.Update(One->Steps[4].Place), 0);

	// 場所の手順は、干上がった川底と山崩れの小山の上（世界の座標）。舟着き場は町から 100m 以内。
	TestTrue(TEXT("舟着き場は町の中"), One->Steps[1].Place.Size() < 100.0 && !One->Steps[1].World);
	TestTrue(TEXT("山崩れのふもとは町から 300m 以上離れている（回り道の先）"), FVector2D::Distance(One->Steps[3].Place, TownM) > 300.0);
	TestTrue(TEXT("第 1 章の次は第 2 章"), EvsChapter::Next(Data.Chapters, ChpCh01) && EvsChapter::Next(Data.Chapters, ChpCh01)->Id == ChpCh02);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterTwoFlowTest, "Evs.Game.Chapter.Two", ChpFlags)
bool FEvsChapterTwoFlowTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	const FEvsChapterDef* Two = EvsChapter::Find(Data.Chapters, ChpCh02);
	if (!TestNotNull(TEXT("第 2 章がある"), Two))
	{
		return false;
	}
	TestEqual(TEXT("第 2 章の名前"), Two->Title, FString(TEXT("城門を開く")));
	TestEqual(TEXT("第 2 章の手順は 4 つ"), Two->Steps.Num(), 4);
	TestEqual(TEXT("第 2 章の町もサイナス城下"), Two->Town, FString(TEXT("TWN-000801")));
	TestNull(TEXT("第 2 章のあとの章はまだ無い"), EvsChapter::Next(Data.Chapters, ChpCh02));

	FVector2D TownM, FootM, CastleM;
	bool bHasCastle = false;
	double CastleYaw = 0.0;
	if (!TestTrue(TEXT("町のファイルを読める"), ChpReadTown(TownM, FootM, bHasCastle, &CastleM, &CastleYaw)) || !TestTrue(TEXT("城がある"), bHasCastle))
	{
		return false;
	}
	// 王と書記は城の中（城門より奥・壁の内側）に立つ。城は奥行 30m・幅 24m、正面の 8m が石段。
	const FVector2D Front(FMath::Cos(FMath::DegreesToRadians(CastleYaw)), FMath::Sin(FMath::DegreesToRadians(CastleYaw)));
	const FVector2D Side(-Front.Y, Front.X);
	for (const TCHAR* Id : { TEXT("ch02_king"), TEXT("ch02_scribe"), TEXT("ch02_ena"), TEXT("ch02_bridgekeeper"), TEXT("ch02_noban") })
	{
		const FEvsTalkerDef* Talker = Data.Scenario.Talkers.FindByPredicate([Id](const FEvsTalkerDef& T) { return T.Id == FName(Id); });
		if (!TestNotNull(FString::Printf(TEXT("%s がいる"), Id), Talker))
		{
			continue;
		}
		TestEqual(FString::Printf(TEXT("%s はサイナス城下の人"), Id), Talker->Town, FString(TEXT("TWN-000801")));
		TestNotNull(FString::Printf(TEXT("%s に話しかけるイベントがある"), Id), Data.FindEvent(FName(Id), TEXT("talk")));
		if (FCString::Strcmp(Id, TEXT("ch02_king")) == 0 || FCString::Strcmp(Id, TEXT("ch02_scribe")) == 0)
		{
			const FVector2D D = Talker->Location - CastleM;
			const double T = FVector2D::DotProduct(D, Front);
			const double S = FMath::Abs(FVector2D::DotProduct(D, Side));
			TestTrue(FString::Printf(TEXT("%s は城の中（正面から %.1f・脇へ %.1f）"), Id, T, S), T < 15.0 - 8.0 - 1.0 && T > -15.0 + 1.0 && S < 12.0 - 1.0);
		}
	}

	FChpGame Game;
	Game.Data = &Data;
	Game.TownM = TownM;
	Game.Chapter = ChpCh02;
	const FVector2D Far = TownM + FVector2D(-60.0, 60.0);
	TestTrue(TEXT("画面の隅に第 2 章の目的"), EvsChapter::HudLine(*Two, 0).Contains(TEXT("第 2 章　城門を開く｜城の石段を上り、王に会う")));

	Game.Talk(TEXT("ch02_ena"));
	TestEqual(TEXT("先にエナに話しても進まない"), Game.Update(Far), 0);
	Game.Talk(TEXT("ch01_guard"));
	TestEqual(TEXT("門衛にもう一度話しても進まない"), Game.Update(Far), 0);
	const TArray<FString> King = Game.Talk(TEXT("ch02_king"));
	TestTrue(TEXT("王が話す"), King.Num() > 0);
	TestEqual(TEXT("王に会うと手順 2 へ"), Game.Update(Far), 1);
	TestTrue(TEXT("王の場面に「門を開けておけ」（脚本 2-1）"), Two->Steps[0].Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("門を開けておけ")); }));
	TestEqual(TEXT("王の場面のあとは夜 8 時"), Two->Steps[0].SetHours, 20.0);
	TestFalse(TEXT("王の場面では日は進まない"), Two->Steps[0].NextDay);

	Game.Talk(TEXT("ch02_ena"));
	TestEqual(TEXT("エナと話すと手順 3 へ"), Game.Update(Far), 1);
	TestTrue(TEXT("エナの場面に「北の窯の連中は数えた？」（脚本 2-2）"), Two->Steps[1].Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("エナ") && L.Text.Contains(TEXT("北の窯")); }));

	TestEqual(TEXT("舟着き場では橋に着かない"), Game.Update(TownM + FVector2D(44.0, -29.0)), 0);
	TestEqual(TEXT("古い橋に着くと手順 4 へ"), Game.Update(TownM + Two->Steps[2].Place), 1);
	TestTrue(TEXT("橋の場面のあとは翌朝 7 時"), Two->Steps[2].NextDay && Two->Steps[2].SetHours == 7.0);

	TestEqual(TEXT("配給の広場に着くと章を終える"), Game.Update(TownM + Two->Steps[3].Place), 1);
	TestTrue(TEXT("広場の場面でノバンが初めて出る（脚本 2-4）"), Two->Steps[3].Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("ノバン"); }));
	TestTrue(TEXT("終えたら画面の隅は「第 3 章へ続く」"), EvsChapter::HudLine(*Two, Game.Step).Contains(TEXT("第 3 章へ続く")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterSaveTest, "Evs.Game.Chapter.Save", ChpFlags)
bool FEvsChapterSaveTest::RunTest(const FString& Parameters)
{
	// 章の項目は保存に入り、読み直しても同じ。
	FEvsSaveData Data;
	FEvsPartyMember& Hero = Data.Roster.Members.AddDefaulted_GetRef();	// 主人公のいない保存は読まない
	Hero.PersonId = 1;
	Hero.Protagonist = true;
	Data.ChapterId = TEXT("ch01");
	Data.ChapterStep = 4;
	FString Json;
	TestTrue(TEXT("保存の文にできる"), EvsSave::ToJson(Data, Json));
	TestTrue(TEXT("章の項目が保存の文に入る"), Json.Contains(TEXT("chapterId")) && Json.Contains(TEXT("chapterStep")));
	FEvsSaveData Back;
	FString Error;
	TestTrue(TEXT("読み直せる"), EvsSave::FromJson(Json, Back, Error));
	TestTrue(TEXT("章と手順が同じ"), Back.ChapterId == Data.ChapterId && Back.ChapterStep == 4);

	// 章の項目が無い古い保存は、第 1 章の最初の手順として読む（保存の形の版は上げない。DEC-318）。
	FString Old = Json.Replace(TEXT("\"chapterId\""), TEXT("\"oldA\"")).Replace(TEXT("\"chapterStep\""), TEXT("\"oldB\""));
	FEvsSaveData FromOld;
	TestTrue(TEXT("古い保存も読める"), EvsSave::FromJson(Old, FromOld, Error));
	TestTrue(TEXT("古い保存は第 1 章の最初の手順"), FromOld.ChapterId == FName(TEXT("ch01")) && FromOld.ChapterStep == 0);

	// 負の手順は 0 に丸める。
	FEvsSaveData Negative;
	Negative.ChapterStep = -3;
	EvsSave::ClampValues(Negative);
	TestEqual(TEXT("負の手順は 0 に丸める"), Negative.ChapterStep, 0);
	return true;
}

#endif
