// 物語の章（DEC-318〜320）の試験：章のデータ・決まり・第 1〜3 章を最初から最後まで進める流れ・古い保存。

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EvsChapters.h"
#include "EvsEvents.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsWorldDoc.h"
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
	const FName ChpCh03(TEXT("ch03"));
	const FName ChpCh04(TEXT("ch04"));
	const FName ChpCh05(TEXT("ch05"));
	const FName ChpCh06(TEXT("ch06"));
	const FName ChpCh07(TEXT("ch07"));

	double ChpCastleHalfDepthM() { return EvsWorldDocOps::BuildingSizeM(EEvsBuildingType::Castle).Y * 0.5; }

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
				// 城の奥行（正面の向きの長さ）は EvsWorldDocOps::BuildingSizeM の 2 番目の値。正面の縁から外へ 1.5m が階段の下。
				OutCastleFootM = FVector2D(Local->GetNumberField(TEXT("x")), Local->GetNumberField(TEXT("y"))) + FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw)) * (ChpCastleHalfDepthM() + 1.5);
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
		FName LastWarp;		// 台本の warp で移す先（渡し舟）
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
			C.Warp = [this](FName To) { LastWarp = To; };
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
		// 主人公が HeroM にいるとき、済んだ手順（筋の手順も）を進める（ゲームと同じ EvsChapter::Advance を 1 フレームに 1 つずつ）。
		// 章は次の章へ移らない（試験は 1 つの章を見る）。済んだ手順の数を返す。
		int32 Update(const FVector2D& HeroM)
		{
			const FEvsChapterDef* Def = EvsChapter::Find(Data->Chapters, Chapter);
			int32 Advanced = 0;
			while (Def && EvsChapter::Advance(*Def, Step, [this](FName F) { return Flags.Contains(F); }, [this](FName F) { Flags.Add(F); }, HeroM, TownM, true).Step)
			{
				++Advanced;
			}
			return Advanced;
		}
		bool Present(FName Who) const
		{
			const FEvsTalkerDef* T = Data->Scenario.Talkers.FindByPredicate([Who](const FEvsTalkerDef& D) { return D.Id == Who; });
			return T && EvsChapter::IsPresent(Data->Chapters, Chapter, Step, T->From, T->Until, [this](FName F) { return Flags.Contains(F); });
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
	// 章の敵（DEC-325）：ID はすべての章で重ならない、倒すと立つ印は story.、出る間の条件は章か印。
	{
		FEvsChapterFile Foes = File;
		FEvsChapterFoeDef Foe;
		Foe.Id = TEXT("f1");
		Foe.Unit = TEXT("u");
		Foe.Flag = TEXT("story.f1");
		Foe.From = TEXT("chapter:ca.2");
		Foes.Chapters[0].Foes.Add(Foe);
		TArray<FString> FoeErrors;
		TestTrue(TEXT("正しい章の敵は通る"), EvsChapter::Validate(Foes, {}, FoeErrors) && FoeErrors.Num() == 0);
		TSet<FName> FoeFlags;
		EvsChapter::CollectAutoFlags(Foes, FoeFlags);
		TestTrue(TEXT("章の敵を倒すと立つ印は、手順に書ける印に入る"), FoeFlags.Contains(FName(TEXT("story.f1"))));
		TestFalse(TEXT("逃げ場の無い敵には、塞がれた印が無い"), FoeFlags.Contains(FName(TEXT("story.f1_blocked"))) || !EvsChapter::FoeBlockedFlag(Foe).IsNone());
		// 逃げ場（DEC-326）：refugeBelow は 0〜1、塞がれた印は 倒す印 + _blocked。
		{
			FEvsChapterFile Refuge = Foes;
			Refuge.Chapters[0].Foes[0].RefugeBelow = 0.5;
			TArray<FString> RefugeErrors;
			TestTrue(TEXT("逃げ場のある章の敵は通る"), EvsChapter::Validate(Refuge, {}, RefugeErrors) && RefugeErrors.Num() == 0);
			TSet<FName> RefugeFlags;
			EvsChapter::CollectAutoFlags(Refuge, RefugeFlags);
			TestTrue(TEXT("塞がれた印 story.f1_blocked も手順に書ける"), RefugeFlags.Contains(FName(TEXT("story.f1_blocked")))
				&& EvsChapter::FoeBlockedFlag(Refuge.Chapters[0].Foes[0]) == FName(TEXT("story.f1_blocked")));
			for (const double Bad : { 1.0, -0.2 })
			{
				Refuge.Chapters[0].Foes[0].RefugeBelow = Bad;
				RefugeErrors.Reset();
				TestFalse(*FString::Printf(TEXT("refugeBelow %.1f は断る"), Bad), EvsChapter::Validate(Refuge, {}, RefugeErrors));
			}
			Refuge.Chapters[0].Foes[0].RefugeBelow = 0.5;
			Refuge.Chapters[0].Foes[0].RefugeBlockM = 0.0;
			RefugeErrors.Reset();
			TestFalse(TEXT("塞ぐ距離 0 は断る"), EvsChapter::Validate(Refuge, {}, RefugeErrors));
		}
		Foe.Flag = TEXT("quest.f");
		Foe.Until = TEXT("later");
		Foes.Chapters[1].Foes.Add(Foe);	// 別の章で同じ ID
		FoeErrors.Reset();
		TestFalse(TEXT("壊した章の敵は断る"), EvsChapter::Validate(Foes, {}, FoeErrors));
		for (const TCHAR* Part : { TEXT("ほかの敵と重なって"), TEXT("story. で始めて"), TEXT("from・until「later」") })
		{
			TestTrue(FString::Printf(TEXT("章の敵の理由「%s」が出る"), Part), FoeErrors.ContainsByPredicate([Part](const FString& E) { return E.Contains(Part); }));
		}
		// 出る間：手順 2 から、倒すまで。倒すと二度と出ない。
		FEvsChapterFoeDef Live;
		Live.Flag = TEXT("story.f1");
		Live.From = TEXT("chapter:ca.2");
		auto NoFlag = [](FName) { return false; };
		auto Beaten = [](FName F) { return F == FName(TEXT("story.f1")); };
		TestFalse(TEXT("出る前の手順では出ない"), EvsChapter::IsFoePresent(File, TEXT("ca"), 0, Live, NoFlag));
		TestTrue(TEXT("手順 2 から出る"), EvsChapter::IsFoePresent(File, TEXT("ca"), 1, Live, NoFlag));
		TestFalse(TEXT("倒すと出ない"), EvsChapter::IsFoePresent(File, TEXT("ca"), 1, Live, Beaten));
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

	// 筋（DEC-320）：好きな順に進み、全部済むと allStrands の手順が済む。
	{
		FEvsChapterFile S;
		FEvsChapterDef& C = S.Chapters.AddDefaulted_GetRef();
		C.Id = TEXT("cs");
		C.Title = TEXT("筋の章");
		C.Town = TEXT("T");
		FEvsChapterStepDef& All = C.Steps.AddDefaulted_GetRef();
		All.Goal = TEXT("二つの仕事");
		All.AllStrands = true;
		FEvsChapterStepDef& Last = C.Steps.AddDefaulted_GetRef();
		Last.Goal = TEXT("戻る");
		Last.Place = FVector2D(0.0, 0.0);
		Last.RadiusM = 2.0;
		FEvsChapterStrandDef& X = C.Strands.AddDefaulted_GetRef();
		X.Id = TEXT("x");
		X.Name = TEXT("東");
		FEvsChapterStepDef& X1 = X.Steps.AddDefaulted_GetRef();
		X1.Goal = TEXT("東で話す");
		X1.Flags = { TEXT("story.x1") };
		FEvsChapterStepDef& X2 = X.Steps.AddDefaulted_GetRef();
		X2.Goal = TEXT("東の端へ");
		X2.Place = FVector2D(0.0, 50.0);
		X2.RadiusM = 3.0;
		FEvsChapterStrandDef& Y = C.Strands.AddDefaulted_GetRef();
		Y.Id = TEXT("y");
		Y.Name = TEXT("西");
		FEvsChapterStepDef& Y1 = Y.Steps.AddDefaulted_GetRef();
		Y1.Goal = TEXT("西で話す");
		Y1.Flags = { TEXT("story.y1") };
		TArray<FString> SErrors;
		TestTrue(TEXT("筋のある章は通る"), EvsChapter::Validate(S, {}, SErrors) && SErrors.Num() == 0);
		for (const FString& E : SErrors) { AddInfo(E); }
		{
			FEvsChapterFile Bad = S;
			Bad.Chapters[0].Steps[0].AllStrands = false;
			Bad.Chapters[0].Steps[0].Flags = { TEXT("story.z") };
			TArray<FString> BadErrors;
			TestFalse(TEXT("筋があるのに allStrands の手順が無い章は断る"), EvsChapter::Validate(Bad, {}, BadErrors));
			Bad = S;
			Bad.Chapters[0].Steps[0].Flags = { TEXT("story.z") };
			BadErrors.Reset();
			TestFalse(TEXT("allStrands の手順に印は書けない"), EvsChapter::Validate(Bad, {}, BadErrors));
			Bad = S;
			Bad.Chapters[0].Strands[1].Id = TEXT("x");
			BadErrors.Reset();
			TestFalse(TEXT("筋の ID の重なりは断る"), EvsChapter::Validate(Bad, {}, BadErrors));
		}
		TSet<FName> Auto;
		EvsChapter::CollectAutoFlags(S, Auto);
		TestTrue(TEXT("筋の手順の印は story.<章>_<筋>_<番号>"), Auto.Num() == 3 && Auto.Contains(TEXT("story.cs_x_2")) && Auto.Contains(TEXT("story.cs_y_1")));

		TSet<FName> Flags;
		auto HasF = [&Flags](FName F) { return Flags.Contains(F); };
		auto SetF = [&Flags](FName F) { Flags.Add(F); };
		int32 Step = 0;
		const FVector2D TownS(0.0, 0.0);
		TestTrue(TEXT("右上に、終えていない筋を並べる"), EvsChapter::HudLine(C, 0, HasF).Contains(TEXT("（東：東で話す／西：西で話す）")));
		TestNull(TEXT("何もしなければ進まない"), EvsChapter::Advance(C, Step, HasF, SetF, FVector2D(9.0, 9.0), TownS, true).Step);
		Flags.Add(TEXT("story.y1"));	// 西を先に
		const EvsChapter::FAdvance West = EvsChapter::Advance(C, Step, HasF, SetF, FVector2D(9.0, 9.0), TownS, true);
		TestTrue(TEXT("西の筋が先に済む（好きな順）"), West.Strand == &C.Strands[1] && West.bStrandFinished && Flags.Contains(TEXT("story.cs_y_1")));
		TestEqual(TEXT("筋が済んでも章の手順は進まない"), Step, 0);
		Flags.Add(TEXT("story.x1"));
		TestTrue(TEXT("東の 1 つ目"), EvsChapter::Advance(C, Step, HasF, SetF, FVector2D(9.0, 9.0), TownS, true).Strand == &C.Strands[0]);
		TestTrue(TEXT("右上は東の 2 つ目だけ"), EvsChapter::HudLine(C, 0, HasF).EndsWith(TEXT("（東：東の端へ）")));
		TestNull(TEXT("東の端に着くまでは進まない"), EvsChapter::Advance(C, Step, HasF, SetF, FVector2D(9.0, 9.0), TownS, true).Step);
		TestTrue(TEXT("東の端に着くと東の筋を終える"), EvsChapter::Advance(C, Step, HasF, SetF, FVector2D(0.0, 50.0), TownS, true).bStrandFinished);
		TestTrue(TEXT("筋を全部終えると allStrands の手順が済む"), EvsChapter::Advance(C, Step, HasF, SetF, FVector2D(9.0, 9.0), TownS, true).Step == &C.Steps[0] && Step == 1);
		TestFalse(TEXT("全部終えたら、右上に筋は出ない"), EvsChapter::HudLine(C, 1, HasF).Contains(TEXT("（")));
	}

	// 章の間だけいる人（DEC-320）。
	TestTrue(TEXT("from も until も無い人は、いつもいる"), EvsChapter::IsPresent(File, TEXT("ca"), 0, FString(), FString()));
	TestFalse(TEXT("from の前はいない"), EvsChapter::IsPresent(File, TEXT("ca"), 1, TEXT("chapter:cb.1"), FString()));
	TestTrue(TEXT("from からいる"), EvsChapter::IsPresent(File, TEXT("cb"), 0, TEXT("chapter:cb.1"), FString()));
	TestTrue(TEXT("until の前はいる"), EvsChapter::IsPresent(File, TEXT("ca"), 1, FString(), TEXT("chapter:cb.1")));
	TestFalse(TEXT("until からいない"), EvsChapter::IsPresent(File, TEXT("cb"), 0, FString(), TEXT("chapter:cb.1")));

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

	FVector2D TownM, FootM, CastleM;
	bool bHasCastle = false;
	double CastleYaw = 0.0;
	if (!TestTrue(TEXT("町のファイルを読める"), ChpReadTown(TownM, FootM, bHasCastle, &CastleM, &CastleYaw)) || !TestTrue(TEXT("城がある"), bHasCastle))
	{
		return false;
	}
	// 王と書記は城の中（城門より奥・壁の内側）に立つ。正面の 8m が石段、本体の幅は 2 × EvsCastle::KeepHalfWidthM。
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
			const double HX = ChpCastleHalfDepthM();
			TestTrue(FString::Printf(TEXT("%s は城の中（正面から %.1f・脇へ %.1f）"), Id, T, S), T < HX - EvsCastle::StairLengthM - 1.0 && T > -HX + 1.0 && S < EvsCastle::KeepHalfWidthM - 1.0);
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
	TestTrue(TEXT("終えたら画面の隅は「おわり」"), EvsChapter::HudLine(*Two, Game.Step).Contains(TEXT("おわり")));
	TestTrue(TEXT("第 2 章の次は第 3 章"), EvsChapter::Next(Data.Chapters, ChpCh02) && EvsChapter::Next(Data.Chapters, ChpCh02)->Id == ChpCh03);
	// 済んだあとは、王は別の台詞（最初の台詞を言い続けない）。
	const TArray<FString> KingAgain = Game.Talk(TEXT("ch02_king"));
	TestTrue(TEXT("済んだあとの王の台詞"), KingAgain.Num() > 0 && KingAgain[0].Contains(TEXT("パンは焼かせている")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterThreeFlowTest, "Evs.Game.Chapter.Three", ChpFlags)
bool FEvsChapterThreeFlowTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	for (const FEvsEventError& E : Data.EventErrors)
	{
		AddError(E.ToString());
	}
	const FEvsChapterDef* Three = EvsChapter::Find(Data.Chapters, ChpCh03);
	if (!TestNotNull(TEXT("第 3 章がある"), Three))
	{
		return false;
	}
	TestEqual(TEXT("第 3 章の名前"), Three->Title, FString(TEXT("二つの岸と三つの仕事")));
	TestTrue(TEXT("第 3 章の間は時刻を止める（準備中は夜にならない）"), Three->FreezeTime);
	TestEqual(TEXT("筋は 3 つ（南岸・北岸・合図の道）"), Three->Strands.Num(), 3);
	TestTrue(TEXT("最初の手順は、三筋を全部終えると済む"), Three->Steps.Num() == 3 && Three->Steps[0].AllStrands);
	FVector2D TownM, FootM;
	bool bHasCastle = false;
	if (!TestTrue(TEXT("町のファイルを読める"), ChpReadTown(TownM, FootM, bHasCastle)))
	{
		return false;
	}

	FChpGame Game;
	Game.Data = &Data;
	Game.TownM = TownM;
	Game.Chapter = ChpCh02;
	Game.Step = 3;
	TestTrue(TEXT("第 2 章の間は、エナは舟着き場にいる"), Game.Present(TEXT("ch02_ena")) && !Game.Present(TEXT("ch03_ena")));
	TestTrue(TEXT("第 2 章の間は、魚屋は市場口にいる"), Game.Present(TEXT("ch01_fishmonger")) && !Game.Present(TEXT("ch03_fishmonger")));
	Game.Chapter = ChpCh03;
	Game.Step = 0;
	for (const TCHAR* Id : { TEXT("ch03_fishmonger"), TEXT("ch03_ena"), TEXT("ch03_boy"), TEXT("ch03_toma"), TEXT("ch03_noban"), TEXT("ch03_bellringer") })
	{
		TestTrue(FString::Printf(TEXT("第 3 章では %s がいる"), Id), Game.Present(FName(Id)));
	}
	TestFalse(TEXT("第 3 章では、舟着き場のエナはいない（北岸へ移った）"), Game.Present(TEXT("ch02_ena")));
	TestFalse(TEXT("第 3 章では、市場口の魚屋はいない（石段の下へ移った）"), Game.Present(TEXT("ch01_fishmonger")));
	TestTrue(TEXT("王はいる"), Game.Present(TEXT("ch02_king")));

	auto HasF = [&Game](FName F) { return Game.Flags.Contains(F); };
	const FVector2D Away = TownM + FVector2D(-40.0, 60.0);
	TestTrue(TEXT("右上に三筋の目的"), EvsChapter::HudLine(*Three, 0, HasF).Contains(TEXT("南岸：")) && EvsChapter::HudLine(*Three, 0, HasF).Contains(TEXT("北岸：")) && EvsChapter::HudLine(*Three, 0, HasF).Contains(TEXT("合図の道：")));

	// 橋番に先に話しても、三筋が済むまでは避難を始めない。
	Game.Talk(TEXT("ch02_bridgekeeper"));
	TestFalse(TEXT("三筋の前は、橋番で避難を始めない"), Game.Flags.Contains(TEXT("story.ch03_start")));
	TestEqual(TEXT("何もしなければ進まない"), Game.Update(Away), 0);
	// トマには、窯場でエナに会う前に話しても数え直しにならない。
	Game.Talk(TEXT("ch03_toma"));
	TestEqual(TEXT("エナの前にトマに話しても進まない"), Game.Update(Away), 0);

	// 合図の道を先に（好きな順）。
	Game.Talk(TEXT("ch03_noban"));
	TestEqual(TEXT("ノバンに会う"), Game.Update(Away), 1);
	const FEvsChapterStrandDef* Signal = Three->Strands.FindByPredicate([](const FEvsChapterStrandDef& S) { return S.Id == FName(TEXT("signal")); });
	const FEvsChapterStrandDef* North = Three->Strands.FindByPredicate([](const FEvsChapterStrandDef& S) { return S.Id == FName(TEXT("north")); });
	const FEvsChapterStrandDef* South = Three->Strands.FindByPredicate([](const FEvsChapterStrandDef& S) { return S.Id == FName(TEXT("south")); });
	if (!TestTrue(TEXT("筋の ID"), Signal && North && South))
	{
		return false;
	}
	TestEqual(TEXT("窯場で鉄板を試し打ち"), Game.Update(TownM + Signal->Steps[1].Place), 1);
	Game.Talk(TEXT("ch03_bellringer"));
	TestEqual(TEXT("鐘番に伝えて、合図の道を終える"), Game.Update(Away), 1);

	// 北岸。
	Game.Talk(TEXT("ch03_ena"));
	TestEqual(TEXT("窯場でエナと会う"), Game.Update(Away), 1);
	TestTrue(TEXT("少年の問い（脚本）"), North->Steps[0].Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("少年") && L.Text.Contains(TEXT("どこへ逃げればいい")); }));
	Game.Talk(TEXT("ch03_toma"));
	TestEqual(TEXT("トマと家ごとに数え直す"), Game.Update(Away), 1);
	TestEqual(TEXT("高台の外では進まない"), Game.Update(Away), 0);
	TestEqual(TEXT("高台に上る"), Game.Update(TownM + North->Steps[2].Place), 1);

	// 南岸。
	TestEqual(TEXT("三筋の途中では章の手順は 1 のまま"), Game.Step, 0);
	Game.Talk(TEXT("ch03_fishmonger"));
	TestEqual(TEXT("魚屋の車へ"), Game.Update(Away), 1);
	TestEqual(TEXT("荷入れ口に着くと南岸を終え、三筋を全部終える"), Game.Update(TownM + South->Steps[1].Place), 2);
	TestEqual(TEXT("三筋を終えると手順 2 へ"), Game.Step, 1);

	TestEqual(TEXT("古い橋に戻る"), Game.Update(TownM + Three->Steps[1].Place), 1);
	TestEqual(TEXT("橋に戻ると夕方へ"), Three->Steps[1].SetHours, 17.5);
	Game.Talk(TEXT("ch02_bridgekeeper"));
	TestEqual(TEXT("橋番に告げると章を終える"), Game.Update(Away), 1);
	TestTrue(TEXT("章の終わりは「避難を始めよう」"), Three->Steps[2].Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("hero") && L.Text.Contains(TEXT("避難を始めよう")); }));
	TestTrue(TEXT("終えたら「第 4 章へ続く」"), EvsChapter::HudLine(*Three, Game.Step).Contains(TEXT("第 4 章へ続く")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterStageTest, "Evs.Game.Chapter.Stage", ChpFlags)
bool FEvsChapterStageTest::RunTest(const FString& Parameters)
{
	// 場面の行のカメラ・世界の変化・名を明かす・渡し舟・台本で主人公が話す（DEC-321）の決まり。
	bool bHero = false;
	FVector2D At;
	TestTrue(TEXT("カメラ \"hero\""), EvsChapter::ParseCamera(TEXT("hero"), bHero, At) && bHero);
	TestTrue(TEXT("カメラ \"x,y\"（負の数・小数・空白）"), EvsChapter::ParseCamera(TEXT("-12.5, 30"), bHero, At) && !bHero && At.Equals(FVector2D(-12.5, 30.0)));
	for (const TCHAR* Bad : { TEXT(""), TEXT("12"), TEXT("a,b"), TEXT("1,2,3"), TEXT("Hero") })
	{
		TestFalse(FString::Printf(TEXT("カメラ「%s」は読めない"), Bad), EvsChapter::ParseCamera(Bad, bHero, At));
	}
	auto MakeLine = [](const TCHAR* Text, const TCHAR* Camera)
	{
		FEvsChapterLineDef Line;
		Line.Text = Text;
		Line.Camera = Camera;
		return Line;
	};
	TArray<FEvsChapterLineDef> Lines = { MakeLine(TEXT("一"), TEXT("")), MakeLine(TEXT("二"), TEXT("10,20")), MakeLine(TEXT("三"), TEXT("")), MakeLine(TEXT("四"), TEXT("hero")) };
	TestFalse(TEXT("カメラの書かれる前の行は、主人公のまま"), EvsChapter::SceneCameraAt(Lines, 0, bHero, At));
	TestTrue(TEXT("書かれた行で地点へ"), EvsChapter::SceneCameraAt(Lines, 1, bHero, At) && !bHero && At.Equals(FVector2D(10.0, 20.0)));
	TestTrue(TEXT("書かれていない行は、前の行のカメラのまま"), EvsChapter::SceneCameraAt(Lines, 2, bHero, At) && !bHero && At.Equals(FVector2D(10.0, 20.0)));
	TestTrue(TEXT("\"hero\" で主人公へ戻す"), EvsChapter::SceneCameraAt(Lines, 3, bHero, At) && bHero);

	EvsChapter::EWorldChange Kind;
	FString Id;
	TestTrue(TEXT("橋の真ん中"), EvsChapter::ParseWorldChange(TEXT("bridgeSpan:BRG-1"), Kind, Id) && Kind == EvsChapter::EWorldChange::BridgeSpan && Id == TEXT("BRG-1"));
	TestTrue(TEXT("川の水"), EvsChapter::ParseWorldChange(TEXT("riverRefill:RIV-2"), Kind, Id) && Kind == EvsChapter::EWorldChange::RiverRefill && Id == TEXT("RIV-2"));
	for (const TCHAR* Bad : { TEXT("bridgeSpan:"), TEXT("flood:RIV-2"), TEXT("riverRefill"), TEXT("riverRefill: RIV-2") })
	{
		TestFalse(FString::Printf(TEXT("世界の変化「%s」は読めない"), Bad), EvsChapter::ParseWorldChange(Bad, Kind, Id));
	}

	// 世界の変化は、済んだ手順の分だけ（前の章の分は全部、いまの章はいまの手順より前の分）。
	FEvsChapterFile File;
	for (int32 C = 0; C < 2; ++C)
	{
		FEvsChapterDef& Ch = File.Chapters.AddDefaulted_GetRef();
		Ch.Id = C == 0 ? FName(TEXT("ca")) : FName(TEXT("cb"));
		Ch.Number = C + 1;
		Ch.Title = TEXT("章");
		Ch.Town = TEXT("T");
		for (int32 S = 0; S < 2; ++S)
		{
			FEvsChapterStepDef& Step = Ch.Steps.AddDefaulted_GetRef();
			Step.Goal = TEXT("行く");
			Step.Place = FVector2D(1.0, 1.0);
			Step.RadiusM = 1.0;
		}
	}
	File.Chapters[0].Steps[1].WorldChanges = { TEXT("bridgeSpan:B") };
	File.Chapters[1].Steps[0].WorldChanges = { TEXT("riverRefill:R") };
	TArray<FString> All;
	TSet<FString> Done;
	EvsChapter::CollectWorldChanges(File, TEXT("ca"), 1, All, Done);
	TestTrue(TEXT("全部の変化を集める"), All.Num() == 2 && Done.Num() == 0);
	EvsChapter::CollectWorldChanges(File, TEXT("ca"), 2, All, Done);
	TestTrue(TEXT("手順が済むと当てる"), Done.Num() == 1 && Done.Contains(TEXT("bridgeSpan:B")));
	EvsChapter::CollectWorldChanges(File, TEXT("cb"), 0, All, Done);
	TestTrue(TEXT("次の章でも前の章の変化は残る"), Done.Num() == 1 && Done.Contains(TEXT("bridgeSpan:B")));
	EvsChapter::CollectWorldChanges(File, TEXT("cb"), 1, All, Done);
	TestEqual(TEXT("次の章の手順が済むと両方"), Done.Num(), 2);
	EvsChapter::CollectWorldChanges(File, TEXT("ca"), 0, All, Done);
	TestEqual(TEXT("はじめからは何も当てない（元へ戻す）"), Done.Num(), 0);
	EvsChapter::CollectWorldChanges(File, TEXT("zz"), 0, All, Done);
	TestEqual(TEXT("知らない章なら何も当てない"), Done.Num(), 0);

	TArray<FString> Errors;
	TestTrue(TEXT("正しい章は通る"), EvsChapter::Validate(File, {}, Errors));
	FEvsChapterFile Bad = File;
	Bad.Chapters[0].Steps[0].WorldChanges = { TEXT("flood:X") };
	Bad.Chapters[0].Steps[0].Scene.Add(MakeLine(TEXT("文"), TEXT("北")));
	Bad.Chapters[0].Steps[1].HeroName = TEXT(" レオン");
	Errors.Reset();
	TestFalse(TEXT("壊した変化・カメラ・名は断る"), EvsChapter::Validate(Bad, {}, Errors));
	for (const TCHAR* Part : { TEXT("世界の変化「flood:X」"), TEXT("カメラ「北」"), TEXT("heroName") })
	{
		TestTrue(FString::Printf(TEXT("理由「%s」が出る"), Part), Errors.ContainsByPredicate([Part](const FString& E) { return E.Contains(Part); }));
	}

	// 名を明かす：仲間の一覧の主人公の名を変える。空の名は断る。
	FEvsPartyRoster Roster;
	FEvsPartyMember& Hero = Roster.Members.AddDefaulted_GetRef();
	Hero.Protagonist = true;
	Hero.Name = TEXT("主人公");
	TestFalse(TEXT("空の名は付けない"), EvsParty::SetProtagonistName(Roster, TEXT("")));
	TestTrue(TEXT("名を付ける"), EvsParty::SetProtagonistName(Roster, TEXT("レオン")) && EvsParty::FindProtagonist(Roster)->Name == TEXT("レオン"));

	// 台本の warp と、主人公が話す台詞。
	FEvsEventDef Event;
	TArray<FEvsEventError> EventErrors;
	const FString Json = TEXT("{ \"id\": \"ev_w\", \"start\": { \"by\": [\"talk\"], \"who\": \"a\" }, \"do\": [ { \"say\": \"l1\", \"who\": \"hero\", \"text\": \"渡して\" }, { \"warp\": \"b\" } ] }");
	TestTrue(TEXT("warp を読める"), EvsEvent::Parse(Json, TEXT("ev_w.event.json"), Event, EventErrors) && Event.Do.Num() == 2 && Event.Do[1].Kind == EEvsEventCommand::Warp && Event.Do[1].Name == FName(TEXT("b")));
	EvsEvent::FKnown Known;
	Known.Talkers = { TEXT("a"), TEXT("b") };
	TestTrue(TEXT("移す先と主人公の台詞は通る"), EvsEvent::Validate({ Event }, Known, EventErrors));
	FEvsEventDef Reparsed;
	TestTrue(TEXT("書き出して読み直しても同じ"), EvsEvent::Parse(EvsEvent::ToJson(Event), TEXT("ev_w.event.json"), Reparsed, EventErrors) && EvsEvent::ToJson(Reparsed) == EvsEvent::ToJson(Event));
	Known.Talkers = { TEXT("a") };
	EventErrors.Reset();
	TestFalse(TEXT("いない人へは移さない"), EvsEvent::Validate({ Event }, Known, EventErrors));
	FName Warped;
	EvsEvent::FContext Context;
	Context.Warp = [&Warped](FName To) { Warped = To; };
	EvsEvent::FRunner Runner;
	FName Who;
	FString Text;
	TestTrue(TEXT("主人公の台詞で止まる"), Runner.Start(Event, Context, Who, Text) == EvsEvent::FRunner::EStop::Line && Who == EvsEvent::HeroSpeaker);
	TestTrue(TEXT("送ると warp を伝えて終わる"), Runner.Continue(Context, Who, Text) == EvsEvent::FRunner::EStop::Finished && Warped == FName(TEXT("b")));

	// 台本の camera（DEC-323）：次の台詞の前に地点を伝える。地点は相手の町の中心からのずれなので、町の無い相手には書けない。
	{
		FEvsEventDef Cam;
		TArray<FEvsEventError> CamErrors;
		const FString CamJson = TEXT("{ \"id\": \"ev_c\", \"start\": { \"by\": [\"talk\"], \"who\": \"a\" }, \"do\": [ { \"camera\": \"-40,-35\" }, { \"say\": \"l1\", \"text\": \"回廊\" }, { \"camera\": \"hero\" }, { \"say\": \"l2\", \"text\": \"戻る\" } ] }");
		TestTrue(TEXT("camera を読める"), EvsEvent::Parse(CamJson, TEXT("ev_c.event.json"), Cam, CamErrors) && Cam.Do.Num() == 4 && Cam.Do[0].Kind == EEvsEventCommand::Camera && Cam.Do[0].Text == TEXT("-40,-35"));
		EvsEvent::FKnown CamKnown;
		CamKnown.Talkers = { TEXT("a") };
		TestFalse(TEXT("町の無い相手には地点のカメラを書けない"), EvsEvent::Validate({ Cam }, CamKnown, CamErrors));
		CamKnown.TownTalkers = { TEXT("a") };
		CamErrors.Reset();
		TestTrue(TEXT("町のある相手なら通る"), EvsEvent::Validate({ Cam }, CamKnown, CamErrors));
		FEvsEventDef CamBack;
		TestTrue(TEXT("camera を書き出して読み直しても同じ"), EvsEvent::Parse(EvsEvent::ToJson(Cam), TEXT("ev_c.event.json"), CamBack, CamErrors) && EvsEvent::ToJson(CamBack) == EvsEvent::ToJson(Cam));
		FEvsEventDef BadCam = Cam;
		BadCam.Do[0].Text = TEXT("north");
		CamErrors.Reset();
		TestFalse(TEXT("形の違う地点は断る"), EvsEvent::Validate({ BadCam }, CamKnown, CamErrors));
		TArray<FString> Shots;
		EvsEvent::FContext CamContext;
		CamContext.Camera = [&Shots](const FString& Spec) { Shots.Add(Spec); };
		EvsEvent::FRunner CamRunner;
		TestTrue(TEXT("最初の台詞の前に地点を伝える"), CamRunner.Start(Cam, CamContext, Who, Text) == EvsEvent::FRunner::EStop::Line && Text == TEXT("回廊") && Shots == TArray<FString>{ TEXT("-40,-35") });
		TestTrue(TEXT("次の台詞の前に主人公へ戻す"), CamRunner.Continue(CamContext, Who, Text) == EvsEvent::FRunner::EStop::Line && Text == TEXT("戻る") && Shots.Num() == 2 && Shots[1] == TEXT("hero"));
	}

	// 話せる人の見た目：空か pin だけ。
	TArray<FEvsTalkerDef> Talkers;
	FEvsTalkerDef& Pin = Talkers.AddDefaulted_GetRef();
	Pin.Id = TEXT("pin");
	Pin.Name = TEXT("留め具");
	Pin.Look = TEXT("pin");
	TArray<FString> TalkerErrors;
	TestTrue(TEXT("見た目 pin は通る"), EvsDialogue::ValidateTalkers(Talkers, TalkerErrors));
	Pin.Look = TEXT("well");
	TestTrue(TEXT("見た目 well（共同井戸）は通る"), EvsDialogue::ValidateTalkers(Talkers, TalkerErrors));
	for (const TCHAR* Look : { TEXT("gate"), TEXT("light"), TEXT("stairs"), TEXT("spot"), TEXT("slab"), TEXT("ship"), TEXT("bell"), TEXT("starstone") })
	{
		Pin.Look = Look;
		TestTrue(FString::Printf(TEXT("見た目 %s は通る"), Look), EvsDialogue::ValidateTalkers(Talkers, TalkerErrors));
	}
	Pin.Look = NAME_None;
	Pin.Dungeon = TEXT("galeria_waterway");
	Pin.Spot = TEXT("far");
	TestTrue(TEXT("ダンジョンの奥に立つ人は通る"), EvsDialogue::ValidateTalkers(Talkers, TalkerErrors));
	Pin.Spot = TEXT("corner");
	TestFalse(TEXT("ダンジョンの知らない点は断る"), EvsDialogue::ValidateTalkers(Talkers, TalkerErrors));
	Pin.Spot = TEXT("far");
	Pin.Town = TEXT("TWN-000008");
	TestFalse(TEXT("ダンジョンと町の両方には立てない"), EvsDialogue::ValidateTalkers(Talkers, TalkerErrors));
	Pin.Town.Reset();
	Pin.Dungeon.Reset();
	Pin.Spot.Reset();

	// 地面の光る線（DEC-324）：最後に書いた mark が on の間だけ出す。
	TArray<FEvsChapterLineDef> MarkLines;
	MarkLines.AddDefaulted(4);
	MarkLines[1].Mark = TEXT("on");
	MarkLines[3].Mark = TEXT("off");
	TestTrue(TEXT("線は on の行から出る"), !EvsChapter::SceneMarkAt(MarkLines, 0) && EvsChapter::SceneMarkAt(MarkLines, 1) && EvsChapter::SceneMarkAt(MarkLines, 2) && !EvsChapter::SceneMarkAt(MarkLines, 3));

	// 印で現れる人（DEC-324）。
	FEvsChapterFile NoChapters;
	TestTrue(TEXT("印の from は、印が立つと真"), EvsChapter::IsPresent(NoChapters, NAME_None, 0, TEXT("story.x"), TEXT(""), [](FName F) { return F == FName(TEXT("story.x")); }));
	TestFalse(TEXT("印の from は、印が無ければ偽"), EvsChapter::IsPresent(NoChapters, NAME_None, 0, TEXT("story.x"), TEXT(""), [](FName) { return false; }));
	TestFalse(TEXT("印の until は、印が立つと消える"), EvsChapter::IsPresent(NoChapters, NAME_None, 0, TEXT(""), TEXT("story.x"), [](FName) { return true; }));
	Pin.Look = TEXT("boat");
	TestFalse(TEXT("知らない見た目は断る"), EvsDialogue::ValidateTalkers(Talkers, TalkerErrors));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterFourFlowTest, "Evs.Game.Chapter.Four", ChpFlags)
bool FEvsChapterFourFlowTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	for (const FEvsEventError& E : Data.EventErrors)
	{
		AddError(E.ToString());
	}
	const FEvsChapterDef* Four = EvsChapter::Find(Data.Chapters, ChpCh04);
	if (!TestNotNull(TEXT("第 4 章がある"), Four) || !TestEqual(TEXT("手順は 7 つ"), Four->Steps.Num(), 7))
	{
		return false;
	}
	TestEqual(TEXT("第 4 章の名前"), Four->Title, FString(TEXT("二度目の鐘")));
	TestTrue(TEXT("第 3 章の次は第 4 章"), EvsChapter::Next(Data.Chapters, ChpCh03) == Four);
	FVector2D TownM, FootM;
	bool bHasCastle = false;
	if (!TestTrue(TEXT("町のファイルを読める"), ChpReadTown(TownM, FootM, bHasCastle)))
	{
		return false;
	}
	FChpGame Game;
	Game.Data = &Data;
	Game.TownM = TownM;
	Game.Chapter = ChpCh04;
	Game.Step = 0;
	const FVector2D Away = TownM + FVector2D(-40.0, 60.0);
	TestFalse(TEXT("第 4 章では、窯場のエナ・トマ・少年・橋の上のノバン・橋の下の子どもはいない"),
		Game.Present(TEXT("ch03_ena")) || Game.Present(TEXT("ch03_toma")) || Game.Present(TEXT("ch03_boy")) || Game.Present(TEXT("ch03_noban")) || Game.Present(TEXT("ch01_child")));
	TestTrue(TEXT("エナは高台にいる"), Game.Present(TEXT("ch04_ena_hill")));

	// 4-1：第 3 章の終わりと同じ橋の上で、城の返事（一度目の鐘）。
	TestEqual(TEXT("橋の外では進まない"), Game.Update(Away), 0);
	TestEqual(TEXT("橋の上で一度目の鐘"), Game.Update(TownM + Four->Steps[0].Place), 1);
	auto HasCamera = [](const FEvsChapterStepDef& Step) { return Step.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return !L.Camera.IsEmpty() && L.Camera != TEXT("hero"); }); };
	auto EndsOnHero = [](const FEvsChapterStepDef& Step) { return Step.Scene.Num() > 0 && Step.Scene.Last().Camera == TEXT("hero"); };
	TestTrue(TEXT("持ち場をカメラで見せ、主人公へ戻す（4-1）"), HasCamera(Four->Steps[0]) && EndsOnHero(Four->Steps[0]));

	// 4-2・4-3：荷車の引き手にトマのことを聞くと、舟とトマ、二度目の鐘。
	TestTrue(TEXT("荷車の引き手がいる"), Game.Present(TEXT("ch04_carter")));
	TestFalse(TEXT("留め具はまだ出ない"), Game.Present(TEXT("ch04_pin")));
	const TArray<FString> Carter = Game.Talk(TEXT("ch04_carter"));
	TestTrue(TEXT("「トマは？」と聞く"), Carter.Contains(TEXT("トマは？")));
	TestEqual(TEXT("聞くと進む"), Game.Update(Away), 1);
	TestTrue(TEXT("各地を切り返して二度目の鐘（4-3）"), HasCamera(Four->Steps[1]) && EndsOnHero(Four->Steps[1])
		&& Four->Steps[1].Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("舟の人は上がった")); }));
	TestFalse(TEXT("トマの最期を語らない"), Four->Steps[1].Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("死")) || L.Text.Contains(TEXT("溺れ")); }));

	// 4-4：留め具を抜く（プレイヤーが話しかけて始める）。
	TestTrue(TEXT("留め具が出る"), Game.Present(TEXT("ch04_pin")) && !Game.Present(TEXT("ch04_carter")));
	TestEqual(TEXT("留め具の前は進まない"), Game.Update(Away), 0);
	Game.Talk(TEXT("ch04_pin"));
	TestEqual(TEXT("留め具を抜く"), Game.Update(Away), 1);
	const FEvsChapterStepDef& Pin = Four->Steps[2];
	TestTrue(TEXT("抜くと夜が明ける"), Pin.NextDay && Pin.SetHours == 6.0);
	TestTrue(TEXT("橋の真ん中が抜け、町の川に水が戻る"), Pin.WorldChanges.Num() == 2
		&& Pin.WorldChanges.ContainsByPredicate([](const FString& C) { return C.StartsWith(TEXT("bridgeSpan:")); })
		&& Pin.WorldChanges.Contains(TEXT("riverRefill:RIV-001642")));
	TArray<FString> All;
	TSet<FString> Done;
	EvsChapter::CollectWorldChanges(Data.Chapters, ChpCh04, Game.Step, All, Done);
	TestEqual(TEXT("抜いたあとは、世界の変化が 2 つ当たる"), Done.Num(), 2);
	EvsChapter::CollectWorldChanges(Data.Chapters, ChpCh04, 2, All, Done);
	TestEqual(TEXT("抜く前は、橋も川も元のまま"), Done.Num(), 0);
	TestFalse(TEXT("留め具・橋番・城の王はいなくなる"), Game.Present(TEXT("ch04_pin")) || Game.Present(TEXT("ch02_bridgekeeper")) || Game.Present(TEXT("ch02_king")));

	// 4-5：南岸で王、渡し舟で北岸へ、エナに話す。
	TestTrue(TEXT("南岸の王と、両岸の渡し守がいる"), Game.Present(TEXT("ch04_king")) && Game.Present(TEXT("ch04_ferry_s")) && Game.Present(TEXT("ch04_ferry_n")));
	Game.Talk(TEXT("ch04_ena"));
	TestEqual(TEXT("王の前にエナに話しても進まない"), Game.Update(Away), 0);
	TestFalse(TEXT("王の前は、エナへの報告にならない"), Game.Flags.Contains(TEXT("story.ch04_ena")));
	const TArray<FString> King = Game.Talk(TEXT("ch04_king"));
	TestTrue(TEXT("王「使える材はどれだけ残った？」"), King.Num() > 0 && King[0].Contains(TEXT("使える材")));
	TestEqual(TEXT("王と話す"), Game.Update(Away), 1);
	Game.Talk(TEXT("ch04_ferry_s"));
	TestEqual(TEXT("南の渡し守は北の渡し守のそばへ移す"), Game.LastWarp, FName(TEXT("ch04_ferry_n")));
	Game.Talk(TEXT("ch04_ferry_n"));
	TestEqual(TEXT("北の渡し守は南の渡し守のそばへ移す"), Game.LastWarp, FName(TEXT("ch04_ferry_s")));
	const TArray<FString> Ena = Game.Talk(TEXT("ch04_ena"));
	TestTrue(TEXT("「その先は、見ていない」と伝える"), Ena.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("見ていない")); }));
	TestFalse(TEXT("「みんな助かった」とまとめない"), Ena.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("みんな助かった")); }));
	TestEqual(TEXT("エナに話す"), Game.Update(Away), 1);

	// 4-6：鎧の預かり札で、名を明かす。
	TestTrue(TEXT("城にノバンがいる"), Game.Present(TEXT("ch04_noban")) && Game.Present(TEXT("ch04_king_castle")));
	const TArray<FString> Scribe = Game.Talk(TEXT("ch02_scribe"));
	TestTrue(TEXT("記録係「持ち主のお名前を」"), Scribe.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("持ち主のお名前を")); }));
	TestEqual(TEXT("修繕を頼む"), Game.Update(Away), 1);
	const FEvsChapterStepDef& Armor = Four->Steps[5];
	TestEqual(TEXT("名は「レオン」"), Armor.HeroName, FString(TEXT("レオン")));
	TestTrue(TEXT("ノバンが名を告げる"), Armor.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("大神官ノバン") && L.Text.Contains(TEXT("レオン")); }));
	TestTrue(TEXT("名を明かすのは、この手順ただ一つ"), Data.Chapters.Chapters.FilterByPredicate([](const FEvsChapterDef& C) { return C.Steps.ContainsByPredicate([](const FEvsChapterStepDef& S) { return !S.HeroName.IsEmpty(); }); }).Num() == 1);
	TestFalse(TEXT("名を明かす前の場面と台本に「レオン」は出ない"), [&Data]()
	{
		for (const FEvsChapterDef& C : Data.Chapters.Chapters)
		{
			for (const FEvsChapterStepDef& S : C.Steps)
			{
				if (!S.HeroName.IsEmpty())
				{
					return false;
				}
				if (S.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("レオン")) || L.Who.Contains(TEXT("レオン")); }))
				{
					return true;
				}
			}
		}
		return false;
	}());

	// 次の行き先。
	TestTrue(TEXT("中央神殿の使いがいる"), Game.Present(TEXT("ch04_envoy")));
	Game.Talk(TEXT("ch04_envoy"));
	TestEqual(TEXT("使いの話を聞くと章を終える"), Game.Update(Away), 1);
	TestTrue(TEXT("ガレリアへ誘う"), Four->Steps[6].Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("ガレリア")); }));
	TestTrue(TEXT("終えたら「第 5 章へ続く」"), EvsChapter::HudLine(*Four, Game.Step).Contains(TEXT("第 5 章へ続く")));
	return true;
}

// 第 5 章「昼の井戸に星がある」（DEC-323）：街道を旅してガレリアの市門へ → 使い → 共同井戸（昼）→ 神殿の係か坂の水運び。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterFiveFlowTest, "Evs.Game.Chapter.Five", ChpFlags)
bool FEvsChapterFiveFlowTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	for (const FEvsEventError& E : Data.EventErrors)
	{
		AddError(E.ToString());
	}
	const FEvsChapterDef* Five = EvsChapter::Find(Data.Chapters, ChpCh05);
	if (!TestNotNull(TEXT("第 5 章がある"), Five) || !TestEqual(TEXT("手順は 4 つ"), Five->Steps.Num(), 4))
	{
		return false;
	}
	TestEqual(TEXT("第 5 章の名前"), Five->Title, FString(TEXT("昼の井戸に星がある")));
	TestTrue(TEXT("第 4 章の次は第 5 章"), EvsChapter::Next(Data.Chapters, ChpCh04) == Five);
	TestEqual(TEXT("章の町はガレリア"), Five->Town, FString(TEXT("TWN-000008")));
	TestFalse(TEXT("旅の間は時刻を止めない"), Five->FreezeTime);
	// ガレリアの中心（世界の町のファイルから）。
	FString TownText;
	TSharedPtr<FJsonObject> TownJson;
	const FString TownPath = FPaths::ProjectDir() / TEXT("WorldData/W1/towns/TWN-000008.json");
	if (!TestTrue(TEXT("ガレリアの町のファイルを読める"), FFileHelper::LoadFileToString(TownText, *TownPath)
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TownText), TownJson) && TownJson.IsValid()))
	{
		return false;
	}
	const TSharedPtr<FJsonObject> Center = TownJson->GetObjectField(TEXT("center"));
	const FVector2D TownM(Center->GetNumberField(TEXT("x")), Center->GetNumberField(TEXT("y")));
	FChpGame Game;
	Game.Data = &Data;
	Game.TownM = TownM;
	Game.Chapter = ChpCh04;
	Game.Step = 7;	// 第 4 章を終えたところ
	TestTrue(TEXT("第 4 章の終わりには、サイナスに使いとノバンがいる"), Game.Present(TEXT("ch04_envoy")) && Game.Present(TEXT("ch04_noban")));
	Game.Chapter = ChpCh05;
	Game.Step = 0;
	TestFalse(TEXT("第 5 章では、サイナスの使いとノバンはいない（ガレリアへ向かった）"), Game.Present(TEXT("ch04_envoy")) || Game.Present(TEXT("ch04_noban")));
	TestTrue(TEXT("ガレリアの市門に使い、市場に井戸と井戸守とノバンがいる"), Game.Present(TEXT("ch05_envoy")) && Game.Present(TEXT("ch05_well")) && Game.Present(TEXT("ch05_wellkeeper")) && Game.Present(TEXT("ch05_noban")));
	TestFalse(TEXT("神殿の係と坂の水運びは、まだいない"), Game.Present(TEXT("ch05_clerk")) || Game.Present(TEXT("ch05_carrier_slope")));
	const FEvsTalkerDef* Well = Data.Scenario.Talkers.FindByPredicate([](const FEvsTalkerDef& T) { return T.Id == FName(TEXT("ch05_well")); });
	TestTrue(TEXT("井戸は星の点のある井戸の見た目"), Well && Well->Look == FName(TEXT("well")));

	// 5-1：街道を旅して、市門に着く。着くまでは進まない。
	const FVector2D Away = TownM + FVector2D(-300.0, -300.0);
	TestEqual(TEXT("市門の外では進まない"), Game.Update(Away), 0);
	TestEqual(TEXT("市門に着く"), Game.Update(TownM + Five->Steps[0].Place), 1);
	TestTrue(TEXT("着くと翌朝 7 時"), Five->Steps[0].NextDay && Five->Steps[0].SetHours == 7.0);
	auto HasCamera = [](const FEvsChapterStepDef& Step) { return Step.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return !L.Camera.IsEmpty() && L.Camera != TEXT("hero"); }); };
	auto EndsOnHero = [](const FEvsChapterStepDef& Step) { return Step.Scene.Num() > 0 && Step.Scene.Last().Camera == TEXT("hero"); };
	TestTrue(TEXT("神殿の回廊と荷車をカメラで見せ、主人公へ戻す（5-1）"), HasCamera(Five->Steps[0]) && EndsOnHero(Five->Steps[0]));
	TestTrue(TEXT("水運び「桶が通ります」"), Five->Steps[0].Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("桶が通ります")); }));

	// 5-2：使いに井戸の場所を聞く。先に井戸を調べても、手順は飛ばない。
	const TArray<FString> EarlyWell = Game.Talk(TEXT("ch05_well"));
	TestFalse(TEXT("使いの前は、井戸を調べたことにならない"), Game.Flags.Contains(TEXT("story.ch05_well")));
	const TArray<FString> Envoy = Game.Talk(TEXT("ch05_envoy"));
	TestTrue(TEXT("使い「星が出たのは、市場の下の共同井戸」"), Envoy.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("共同井戸")); }));
	TestEqual(TEXT("使いに聞く"), Game.Update(Away), 1);

	// 5-3：共同井戸を調べると昼の場面。汲み取りを止める。
	Game.Talk(TEXT("ch05_well"));
	TestEqual(TEXT("井戸を調べる"), Game.Update(Away), 1);
	const FEvsChapterStepDef& WellStep = Five->Steps[2];
	TestEqual(TEXT("昼になる"), WellStep.SetHours, 12.0);
	TestTrue(TEXT("板をかざしても、縄で揺らしても、星が残る"), WellStep.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("板")); })
		&& WellStep.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("縄")); }));
	TestTrue(TEXT("ノバン「ここはひとまず止めましょう」"), WellStep.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("ノバン") && L.Text.Contains(TEXT("止めましょう")); }));
	TestFalse(TEXT("この章では、星のわけ（ゾーン・境目）を口にしない"), WellStep.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("ゾーン")) || L.Text.Contains(TEXT("境目")); }));
	TestTrue(TEXT("井戸の場面はカメラで井戸を見せ、主人公へ戻す"), HasCamera(WellStep) && EndsOnHero(WellStep));
	TestTrue(TEXT("汲み取りを止めたあと、井戸はそう言う"), Game.Talk(TEXT("ch05_well")).ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("止めてある")); }));

	// 5-3A・5-3B：神殿の係か、坂の水運び。どちらか一方で章を終え、もう一方もあとで聞ける。
	TestTrue(TEXT("神殿の係と坂の水運びが現れる"), Game.Present(TEXT("ch05_clerk")) && Game.Present(TEXT("ch05_carrier_slope")) && Game.Present(TEXT("ch05_helper")));
	TestFalse(TEXT("井戸のそばのノバンと住民はいなくなる"), Game.Present(TEXT("ch05_noban")) || Game.Present(TEXT("ch05_resident")));
	{
		FChpGame Temple = Game;
		const FEvsEventDef* Clerk = Data.FindEvent(TEXT("ch05_clerk"), TEXT("talk"));
		TArray<FString> Shots;
		EvsEvent::FContext C = Temple.Context();
		C.Camera = [&Shots](const FString& Spec) { Shots.Add(Spec); };
		EvsEvent::FRunner Runner;
		FName Who;
		FString Text;
		TArray<FString> Lines;
		for (EvsEvent::FRunner::EStop Stop = Clerk ? Runner.Start(*Clerk, C, Who, Text) : EvsEvent::FRunner::EStop::Finished; Stop == EvsEvent::FRunner::EStop::Line; Stop = Runner.Continue(C, Who, Text))
		{
			Lines.Add(Text);
		}
		TestTrue(TEXT("回廊から坂・井戸・神殿を見せ、主人公へ戻す"), Shots.Num() >= 3 && Shots.Last() == TEXT("hero"));
		TestTrue(TEXT("係「地下への入口は、この階段です」"), Lines.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("地下への入口")); }));
		TestEqual(TEXT("神殿を選ぶと章を終える"), Temple.Update(Away), 1);
		TestTrue(TEXT("終えたら「第 6 章へ続く」"), EvsChapter::HudLine(*Five, Temple.Step).Contains(TEXT("第 6 章へ続く")));
		TestTrue(TEXT("神殿のあとも坂の水運びに話せる"), Temple.Present(TEXT("ch05_carrier_slope")));
		const TArray<FString> Slope = Temple.Talk(TEXT("ch05_carrier_slope"));
		TestTrue(TEXT("あとからでも、坂を上れない人の話を聞ける"), Slope.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("坂を上れない人")); }));
	}
	{
		FChpGame Town = Game;
		const TArray<FString> Slope = Town.Talk(TEXT("ch05_carrier_slope"));
		TestTrue(TEXT("主人公「その家を教えてくれ」"), Slope.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("その家を教えてくれ")); }));
		TestEqual(TEXT("街を選んでも章を終える"), Town.Update(Away), 1);
		TestTrue(TEXT("街のあとも神殿の係に話せる"), Town.Present(TEXT("ch05_clerk")));
	}
	return true;
}

// 第 6 章「封印の内側」（DEC-324）：神殿の地下（階段 → 水路図 → 水門でハーン）と下層街（住民 → 石段 → 踊り場）を好きな順に、回廊のノバン、大階段へ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterSixFlowTest, "Evs.Game.Chapter.Six", ChpFlags)
bool FEvsChapterSixFlowTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	for (const FEvsEventError& E : Data.EventErrors)
	{
		AddError(E.ToString());
	}
	const FEvsChapterDef* Six = EvsChapter::Find(Data.Chapters, ChpCh06);
	if (!TestNotNull(TEXT("第 6 章がある"), Six) || !TestEqual(TEXT("手順は 3 つ"), Six->Steps.Num(), 3) || !TestEqual(TEXT("筋は 2 つ"), Six->Strands.Num(), 2))
	{
		return false;
	}
	TestEqual(TEXT("第 6 章の名前"), Six->Title, FString(TEXT("封印の内側")));
	TestTrue(TEXT("第 5 章の次は第 6 章"), EvsChapter::Next(Data.Chapters, ChpCh05) == Six);
	TestTrue(TEXT("調べている間は時刻を止める（「探索中は封印が始まらない」）"), Six->FreezeTime);
	TestTrue(TEXT("封印の範囲の線がある"), Six->MarkLine.Num() >= 3);
	FChpGame Game;
	Game.Data = &Data;
	Game.TownM = FVector2D(-82.937, 555.007);	// ガレリアの中心（町の場所は Evs.Game.Chapter.Five が町のファイルで確かめる）
	Game.Chapter = ChpCh06;
	Game.Step = 0;
	const FVector2D Away = Game.TownM + FVector2D(-300.0, -300.0);
	TestFalse(TEXT("第 6 章では、第 5 章の神殿のノバン・坂の水運び・療養所の手伝い（第 5 章の持ち場）はいない"),
		Game.Present(TEXT("ch05_noban_temple")) || Game.Present(TEXT("ch05_carrier_slope")) || Game.Present(TEXT("ch05_helper")));
	TestTrue(TEXT("地下への階段・水路の人・下層街の人がいる"), Game.Present(TEXT("ch06_stairs")) && Game.Present(TEXT("ch06_exit")) && Game.Present(TEXT("ch06_noban_map"))
		&& Game.Present(TEXT("ch06_gate")) && Game.Present(TEXT("ch06_resident")) && Game.Present(TEXT("ch06_carrier_lower")));
	TestFalse(TEXT("ハーンは、水門を調べるまで現れない"), Game.Present(TEXT("ch06_harn")));
	TestFalse(TEXT("回廊のノバンは、二つの調べのあと"), Game.Present(TEXT("ch06_noban_corridor")));
	auto Lines = [](const TArray<FString>& All, const TCHAR* Part) { return All.ContainsByPredicate([Part](const FString& L) { return L.Contains(Part); }); };

	// 神殿の地下：階段から移り、水路図の前に水門を調べても進まない。
	Game.Talk(TEXT("ch06_stairs"));
	TestEqual(TEXT("階段は古い水路の入口へ移す"), Game.LastWarp, FName(TEXT("ch06_exit")));
	TestEqual(TEXT("階段を下りる（筋の手順が 1 つ済む）"), Game.Update(Away), 1);
	TestTrue(TEXT("神殿の地下の 1 つ目が済む"), Game.Flags.Contains(TEXT("story.ch06_temple_1")));
	const TArray<FString> EarlyGate = Game.Talk(TEXT("ch06_gate"));
	TestFalse(TEXT("水路図の前は、水門を調べたことにならない"), Game.Flags.Contains(TEXT("story.ch06_gate")));
	Game.Talk(TEXT("ch06_noban_map"));
	Game.Update(Away);
	Game.Talk(TEXT("ch06_gate"));
	Game.Update(Away);
	TestTrue(TEXT("神殿の地下を終える"), Game.Flags.Contains(TEXT("story.ch06_temple_3")));
	TestTrue(TEXT("水門を調べたあと、ハーンが現れる"), Game.Present(TEXT("ch06_harn")) && Game.Present(TEXT("ch06_noban_gate")));
	const FEvsChapterStepDef& Gate = Six->Strands[0].Steps[2];
	TestTrue(TEXT("ハーン「ここで閉じる」"), Gate.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("ハーン") && L.Text.Contains(TEXT("ここで閉じる")); }));
	TestTrue(TEXT("ハーンの場面で地面の線を出し、消してから終わる"), Gate.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Mark == TEXT("on"); })
		&& !EvsChapter::SceneMarkAt(Gate.Scene, Gate.Scene.Num() - 1));
	TestTrue(TEXT("ハーンの場面はカメラで町を見せ、主人公へ戻す"), Gate.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return !L.Camera.IsEmpty() && L.Camera != TEXT("hero"); })
		&& Gate.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Camera == TEXT("hero"); }));
	Game.Talk(TEXT("ch06_exit"));
	TestEqual(TEXT("出口は神殿の階段へ戻す"), Game.LastWarp, FName(TEXT("ch06_stairs")));
	TestEqual(TEXT("片方の筋だけでは、回廊へ進まない"), Game.Update(Away), 0);

	// 下層街：住民 → 近道の石段 → 荷車坂の踊り場。
	const FVector2D StairFoot = Game.TownM + FVector2D(-39.0, -3.5);
	const FVector2D Landing = Game.TownM + FVector2D(-39.0, 10.0);
	TestEqual(TEXT("住民の前に石段へ行っても進まない"), Game.Update(StairFoot), 0);
	const TArray<FString> Resident = Game.Talk(TEXT("ch06_resident"));
	TestTrue(TEXT("住民「上まで来いって言われると困る」"), Lines(Resident, TEXT("困るがね")));
	TestTrue(TEXT("主人公「この戸口まで来られるか確かめさせてくれ」"), Lines(Resident, TEXT("確かめさせてくれ")));
	Game.Update(Away);
	TestTrue(TEXT("水運びは石段のそばへ移る"), !Game.Present(TEXT("ch06_carrier_lower")) && Game.Present(TEXT("ch06_carrier_stair")));
	Game.Update(StairFoot);
	TestTrue(TEXT("石段で車輪が止まる"), Six->Strands[1].Steps[1].Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("止まった")); }));
	TestEqual(TEXT("踊り場に着くと、筋の手順と「二つの調べ」の手順が済む"), Game.Update(Landing), 2);
	TestTrue(TEXT("水運びは踊り場に立つ"), Game.Present(TEXT("ch06_carrier_landing")) && !Game.Present(TEXT("ch06_carrier_stair")));
	TestFalse(TEXT("地下の人とハーンは、回廊へ進むといなくなる"), Game.Present(TEXT("ch06_harn")) || Game.Present(TEXT("ch06_noban_map")));

	// 回廊のノバン：図の線と荷車の道を重ねる。
	TestTrue(TEXT("回廊のノバンが現れる"), Game.Present(TEXT("ch06_noban_corridor")));
	Game.Talk(TEXT("ch06_noban_corridor"));
	TestEqual(TEXT("ノバンに伝える"), Game.Update(Away), 1);
	const FEvsChapterStepDef& Corridor = Six->Steps[1];
	TestTrue(TEXT("「この踊り場も内側だ」"), Corridor.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("踊り場も内側")); }));
	TestTrue(TEXT("主人公「俺は大階段へ行く」"), Corridor.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("hero") && L.Text.Contains(TEXT("大階段へ行く")); }));
	TestTrue(TEXT("回廊で線を出し、消してから終わる"), Corridor.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Mark == TEXT("on"); })
		&& !EvsChapter::SceneMarkAt(Corridor.Scene, Corridor.Scene.Num() - 1));

	// 大階段へ向かうと章を終える。
	TestEqual(TEXT("大階段の外では進まない"), Game.Update(Away), 0);
	TestEqual(TEXT("大階段の下に着く"), Game.Update(StairFoot), 1);
	TestTrue(TEXT("終えたら「第 7 章へ続く」"), EvsChapter::HudLine(*Six, Game.Step).Contains(TEXT("第 7 章へ続く")));
	return true;
}

// 第 7 章「光が階段を閉じる」（DEC-325）：踊り場へ → 光の番人を退ける → ノバンが止めた番人の脇で、最後の荷車を通す（空の桶）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterSevenFlowTest, "Evs.Game.Chapter.Seven", ChpFlags)
bool FEvsChapterSevenFlowTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	for (const FEvsEventError& E : Data.EventErrors)
	{
		AddError(E.ToString());
	}
	const FEvsChapterDef* Seven = EvsChapter::Find(Data.Chapters, ChpCh07);
	if (!TestNotNull(TEXT("第 7 章がある"), Seven) || !TestEqual(TEXT("手順は 3 つ"), Seven->Steps.Num(), 3) || !TestEqual(TEXT("章の敵は 2 体"), Seven->Foes.Num(), 2))
	{
		return false;
	}
	TestEqual(TEXT("第 7 章の名前"), Seven->Title, FString(TEXT("光が階段を閉じる")));
	TestTrue(TEXT("第 6 章の次は第 7 章"), EvsChapter::Next(Data.Chapters, ChpCh06) == Seven);
	TestEqual(TEXT("章の町はガレリア"), Seven->Town, FString(TEXT("TWN-000008")));
	TestTrue(TEXT("同じ日の夕方のまま、時刻を止める"), Seven->FreezeTime && Seven->Steps[0].SetHours >= 17.0 && Seven->Steps[0].SetHours < 19.0);
	const FEvsChapterFoeDef& Guard1 = Seven->Foes[0];
	const FEvsChapterFoeDef& Guard2 = Seven->Foes[1];
	const FEvsUnitTypeDef* Guardian = Data.FindUnitType(Guard1.Unit);
	if (!TestTrue(TEXT("番人は unit_types.json の敵「光の番人」"), Guardian && Guardian->Team == EEvsTeam::Enemy && Guardian->Name == TEXT("光の番人")))
	{
		return false;
	}
	TestTrue(TEXT("番人は経験値もお金も出さず、図鑑に入らない（ハーンの術）"), Guardian->ExpReward == 0 && Guardian->GoldReward == 0 && Guardian->BookNo == 0 && !Guardian->Evil);
	TestTrue(TEXT("番人は踊り場から離れない（持ち場 10m 未満）"), Guardian->LeashM > 0.f && Guardian->LeashM < 10.f);
	TestTrue(TEXT("2 体目は同じ番人で、ノバンのストップで止まっている"), Guard2.Unit == Guard1.Unit && Guard2.Stopped && !Guard1.Stopped);
	const FVector2D LandingLocal(-39.0, 10.0);
	TestTrue(TEXT("番人は大階段の踊り場（中心から 5m 以内）に立つ"), FVector2D::Distance(Guard1.Place, LandingLocal) < 5.0 && FVector2D::Distance(Guard2.Place, LandingLocal) < 5.0);

	FChpGame Game;
	Game.Data = &Data;
	Game.TownM = FVector2D(-82.937, 555.007);	// ガレリアの中心
	Game.Chapter = ChpCh07;
	Game.Step = 0;
	auto HasFlag = [&Game](FName F) { return Game.Flags.Contains(F); };
	auto FoeHere = [&](const FEvsChapterFoeDef& Foe) { return EvsChapter::IsFoePresent(Data.Chapters, Game.Chapter, Game.Step, Foe, HasFlag); };
	const FVector2D Away = Game.TownM + FVector2D(-300.0, -300.0);
	const FVector2D Landing = Game.TownM + LandingLocal;
	TestTrue(TEXT("上の段にハーンとノバン、坂の下に水運びがいる"), Game.Present(TEXT("ch07_harn")) && Game.Present(TEXT("ch07_noban")) && Game.Present(TEXT("ch07_carrier_foot")));
	TestTrue(TEXT("第 6 章の住民と療養所の手伝いは、まだ下層街にいる"), Game.Present(TEXT("ch06_resident")) && Game.Present(TEXT("ch06_helper")));
	TestFalse(TEXT("踊り場に着くまで番人は出ない"), FoeHere(Guard1) || FoeHere(Guard2));

	// 1. 踊り場へ：鐘と、ハーンの視点（町を見せる）。
	TestEqual(TEXT("踊り場の外では進まない"), Game.Update(Away), 0);
	TestEqual(TEXT("踊り場に着く"), Game.Update(Landing), 1);
	const FEvsChapterStepDef& Bell = Seven->Steps[0];
	TestTrue(TEXT("ハーン「ここで止める」"), Bell.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("ハーン") && L.Text.Contains(TEXT("ここで止める")); }));
	TestTrue(TEXT("主人公「車の道だけ開けてくれ」"), Bell.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("hero") && L.Text.Contains(TEXT("車の道だけ開けてくれ")); }));
	TestTrue(TEXT("場面はカメラで町を見せ、主人公へ戻す"), Bell.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return !L.Camera.IsEmpty() && L.Camera != TEXT("hero"); })
		&& Bell.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Camera == TEXT("hero"); }));
	TestTrue(TEXT("1 体目の番人が踊り場に出る（2 体目はまだ）"), FoeHere(Guard1) && !FoeHere(Guard2));

	// 2. 番人を退ける：倒さないと進まない。倒すと印が立ち、手順が済む。
	TestEqual(TEXT("番人を退けるまで、どこにいても進まない"), Game.Update(Landing), 0);
	Game.Talk(TEXT("ch07_carrier_foot"));
	TestEqual(TEXT("坂の下の水運びと話しても進まない（仲間を残すことは条件にしない）"), Game.Update(Landing), 0);
	Game.Flags.Add(Guard1.Flag);	// ゲームでは、番人を倒すと AEvsGameMode::HandleUnitDied が立てる
	TestFalse(TEXT("倒した番人は二度と出ない"), FoeHere(Guard1));
	TestEqual(TEXT("番人を退ける"), Game.Update(Away), 1);
	const FEvsChapterStepDef& Guard = Seven->Steps[1];
	TestTrue(TEXT("水運び「最後の車だ」"), Guard.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("最後の車だ")); }));
	TestTrue(TEXT("ノバン「番人は私が止める」"), Guard.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("ノバン") && L.Text.Contains(TEXT("私が止める")); }));
	TestTrue(TEXT("2 体目の番人が、止まった姿で出る"), FoeHere(Guard2));
	TestFalse(TEXT("住民は上へ抜け、下層街の住民と療養所の手伝いはいなくなる"), Game.Present(TEXT("ch06_resident")) || Game.Present(TEXT("ch06_helper")));
	TestTrue(TEXT("水運びは坂の下から踊り場の上へ移る"), !Game.Present(TEXT("ch07_carrier_foot")) && Game.Present(TEXT("ch07_carrier_top")));

	// 3. 最後の荷車：踊り場の上の水運びに声をかけると、空の桶。2 体目は倒さなくてよい。
	const TArray<FString> Top = Game.Talk(TEXT("ch07_carrier_top"));
	TestTrue(TEXT("水運び「押すぞ」"), Top.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("押すぞ")); }));
	TestEqual(TEXT("最後の荷車を通すと章を終える"), Game.Update(Away), 1);
	TestFalse(TEXT("桶が上がると、止まった番人とハーンは去る"), FoeHere(Guard2) || Game.Present(TEXT("ch07_harn")));
	TestTrue(TEXT("神殿の前の敷石に星が映る"), Game.Present(TEXT("ch07_stars")));
	const FEvsChapterStepDef& Bucket = Seven->Steps[2];
	TestTrue(TEXT("ハーン「地下は私が押さえる」"), Bucket.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("ハーン") && L.Text.Contains(TEXT("地下は私が押さえる")); }));
	TestTrue(TEXT("終えたら「第 8 章へ続く」"), EvsChapter::HudLine(*Seven, Game.Step).Contains(TEXT("第 8 章へ続く")));
	return true;
}

// 第 8 章「石に残る名」（DEC-326）：広場でゾーンが姿を取る → 逃げ場（地下への階段の口）を塞いで広場で倒す → 翌朝の井戸 → 終幕。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterEightFlowTest, "Evs.Game.Chapter.Eight", ChpFlags)
bool FEvsChapterEightFlowTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	for (const FEvsEventError& E : Data.EventErrors)
	{
		AddError(E.ToString());
	}
	const FName Ch08(TEXT("ch08"));
	const FEvsChapterDef* Eight = EvsChapter::Find(Data.Chapters, Ch08);
	if (!TestNotNull(TEXT("第 8 章がある"), Eight) || !TestEqual(TEXT("手順は 3 つ"), Eight->Steps.Num(), 3) || !TestEqual(TEXT("章の敵はゾーン 1 体"), Eight->Foes.Num(), 1))
	{
		return false;
	}
	TestEqual(TEXT("第 8 章の名前"), Eight->Title, FString(TEXT("石に残る名")));
	TestTrue(TEXT("第 7 章の次は第 8 章"), EvsChapter::Next(Data.Chapters, ChpCh07) == Eight);
	TestNull(TEXT("第 8 章が最後の章"), EvsChapter::Next(Data.Chapters, Ch08));
	TestEqual(TEXT("章の町はガレリア"), Eight->Town, FString(TEXT("TWN-000008")));
	const FEvsChapterFoeDef& Zone = Eight->Foes[0];
	const FEvsUnitTypeDef* ZoneType = Data.FindUnitType(Zone.Unit);
	if (!TestTrue(TEXT("ゾーンは unit_types.json の敵「ゾーン」"), ZoneType && ZoneType->Team == EEvsTeam::Enemy && ZoneType->Name == TEXT("ゾーン")))
	{
		return false;
	}
	const FEvsUnitTypeDef* Guardian = Data.FindUnitType(TEXT("ch07_light_guardian"));
	TestTrue(TEXT("ゾーンは光の番人より強い"), Guardian && ZoneType->MaxHp > Guardian->MaxHp && ZoneType->Attack > Guardian->Attack);
	TestTrue(TEXT("ゾーンは異界の敵（邪悪の印）"), ZoneType->Evil);
	const FVector2D PlazaLocal(-34.0, -27.0);
	TestTrue(TEXT("ゾーンは神殿の前の広場に出る"), FVector2D::Distance(Zone.Place, PlazaLocal) < 3.0);
	TestTrue(TEXT("逃げ場は広場から 5〜15m（地下への階段の口）"), FVector2D::Distance(Zone.Refuge, Zone.Place) > 5.0 && FVector2D::Distance(Zone.Refuge, Zone.Place) < 15.0);
	TestTrue(TEXT("体力が半分を切ると逃げ場へ走り、3m 以内の味方で塞がれる"), FMath::IsNearlyEqual(Zone.RefugeBelow, 0.5) && FMath::IsNearlyEqual(Zone.RefugeBlockM, 3.0));
	TestTrue(TEXT("ゾーンの持ち場は、逃げ場まで届く"), ZoneType->LeashM > FVector2D::Distance(Zone.Refuge, Zone.Place));

	FChpGame Game;
	Game.Data = &Data;
	Game.TownM = FVector2D(-82.937, 555.007);	// ガレリアの中心
	Game.Chapter = Ch08;
	Game.Step = 0;
	Game.Flags.Add(TEXT("story.ch07_bucket"));	// 第 7 章を終えた印（空の桶。敷石の星はこれで現れる）
	auto HasFlag = [&Game](FName F) { return Game.Flags.Contains(F); };
	auto ZoneHere = [&]() { return EvsChapter::IsFoePresent(Data.Chapters, Game.Chapter, Game.Step, Zone, HasFlag); };
	const FVector2D Away = Game.TownM + FVector2D(-300.0, -300.0);
	const FVector2D Plaza = Game.TownM + PlazaLocal;
	const FVector2D Well = Game.TownM + FVector2D(-24.0, -16.0);
	TestTrue(TEXT("広場の側にノバンがいる"), Game.Present(TEXT("ch08_noban")));
	TestFalse(TEXT("第 7 章のノバンと踊り場の上の水運びは去る"), Game.Present(TEXT("ch07_noban")) || Game.Present(TEXT("ch07_carrier_top")));
	TestTrue(TEXT("敷石の星はまだ映っている"), Game.Present(TEXT("ch07_stars")));
	TestFalse(TEXT("広場に着くまでゾーンは出ない"), ZoneHere());

	// 1. 広場へ：ゾーンが姿を取り、ノバンが「入口を空けるな」。
	TestEqual(TEXT("広場の外では進まない"), Game.Update(Away), 0);
	TestEqual(TEXT("広場に着く"), Game.Update(Plaza), 1);
	const FEvsChapterStepDef& Appear = Eight->Steps[0];
	TestTrue(TEXT("ノバン「井戸で見えた夜が、ここまで出た」"), Appear.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("ノバン") && L.Text.Contains(TEXT("ここまで出た")); }));
	TestTrue(TEXT("ノバン「あの入口を空けるな」"), Appear.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("ノバン") && L.Text.Contains(TEXT("入口を空けるな")); }));
	TestTrue(TEXT("主人公「広場はこっちで押さえる」"), Appear.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("hero") && L.Text.Contains(TEXT("広場はこっちで押さえる")); }));
	TestTrue(TEXT("ゾーンが広場に出る"), ZoneHere());
	TestFalse(TEXT("星はゾーンになって消える"), Game.Present(TEXT("ch07_stars")));
	const TArray<FString> Busy = Game.Talk(TEXT("ch06_stairs"));
	TestTrue(TEXT("戦いの間は地下へ下りない（ハーンが境目を閉じている）"), Busy.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("広場を離れられない")); }));

	// 2. 決着：ゾーンを倒すと、地下と広場の決着の場面、翌朝へ。
	TestEqual(TEXT("ゾーンを倒すまで進まない"), Game.Update(Plaza), 0);
	Game.Flags.Add(Zone.Flag);	// ゲームでは、ゾーンを倒すと AEvsGameMode::HandleUnitDied が立てる
	TestFalse(TEXT("倒したゾーンは二度と出ない"), ZoneHere());
	TestEqual(TEXT("決着"), Game.Update(Away), 1);
	const FEvsChapterStepDef& End = Eight->Steps[1];
	TestTrue(TEXT("翌朝へ送る"), End.NextDay && End.SetHours >= 6.0 && End.SetHours < 9.0);
	TestTrue(TEXT("地下でハーンが境目を閉じる場面"), End.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("ハーン")) && L.Text.Contains(TEXT("星が閉じる")); }));
	TestTrue(TEXT("場面は地下と広場をカメラで見せ、主人公へ戻す"), End.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return !L.Camera.IsEmpty() && L.Camera != TEXT("hero"); })
		&& End.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Camera == TEXT("hero"); }));

	// 3. 翌朝の井戸：歩いて井戸に着くと、水運びと井戸守。終幕でサイナスの石碑を見せる。
	TestTrue(TEXT("水運びの先頭が井戸のそばにいる"), Game.Present(TEXT("ch08_carrier")));
	TestEqual(TEXT("井戸から離れていると進まない"), Game.Update(Away), 0);
	TestEqual(TEXT("井戸に着く"), Game.Update(Well), 1);
	const FEvsChapterStepDef& Morning = Eight->Steps[2];
	TestTrue(TEXT("水運び「今日は、水を運べる」"), Morning.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("今日は、水を運べる")); }));
	TestTrue(TEXT("井戸守「もういいよ。順にどうぞ」"), Morning.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Who == TEXT("井戸守") && L.Text.Contains(TEXT("順にどうぞ")); }));
	TestTrue(TEXT("石碑「この渡し場より旅立った　レオン」"), Morning.Scene.ContainsByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("この渡し場より旅立った　レオン")); }));
	// 終幕のカメラはサイナスの渡し場（第 1 章の舟着き場）を映す。
	const FEvsChapterLineDef* Stone = Morning.Scene.FindByPredicate([](const FEvsChapterLineDef& L) { return L.Text.Contains(TEXT("サイナス")) && !L.Camera.IsEmpty(); });
	const FEvsChapterDef* One = EvsChapter::Find(Data.Chapters, ChpCh01);
	if (TestNotNull(TEXT("終幕のカメラがある"), Stone) && TestNotNull(TEXT("第 1 章がある"), One))
	{
		TArray<FString> Parts;
		Stone->Camera.ParseIntoArray(Parts, TEXT(","));
		const FVector2D CamWorld = Game.TownM + FVector2D(Parts.Num() == 2 ? FCString::Atod(*Parts[0]) : 0.0, Parts.Num() == 2 ? FCString::Atod(*Parts[1]) : 0.0);
		const FVector2D SinasTown(-1035.562, -2807.438);
		const FVector2D Landing = SinasTown + FVector2D(One->Steps[1].Place.X, One->Steps[1].Place.Y);
		TestTrue(TEXT("終幕のカメラはサイナスの舟着き場（10m 以内）"), FVector2D::Distance(CamWorld, Landing) < 10.0);
	}
	TestTrue(TEXT("終幕の最後はカメラを主人公へ戻す（そのまま歩ける）"), Morning.Scene.Num() > 0 && Morning.Scene.Last().Camera == TEXT("hero"));
	TestTrue(TEXT("終えたら「物語おわり」"), EvsChapter::HudLine(*Eight, Game.Step).Contains(TEXT("物語おわり")));
	TestFalse(TEXT("井戸の水面から星が消える"), Game.Present(TEXT("ch05_well")));
	TestTrue(TEXT("星の無い井戸がある"), Game.Present(TEXT("ch08_well")));
	const TArray<FString> Keeper = Game.Talk(TEXT("ch05_wellkeeper"));
	TestTrue(TEXT("井戸守は汲み取りを始めている"), Keeper.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("汲み取りを始めました")); }));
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

// 章の途中で加わる仲間（joinPeople。DEC-461）：いつ誰がいるはずか、書き間違いの検査、本物のデータ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterJoinersTest, "Evs.Game.Chapter.Joiners", ChpFlags)
bool FEvsChapterJoinersTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		for (const FString& E : Errors) { AddInfo(E); }
		return false;
	}
	int32 FromStart = 0;
	for (const FEvsPersonDef& Person : Data.People) { FromStart += Person.Protagonist || Person.InitiallyJoined ? 1 : 0; }
	TestEqual(TEXT("はじめからいるのは主人公だけ"), FromStart, 1);

	TSet<FName> Flags;
	auto Joined = [&](const TCHAR* Chapter, int32 Step)
	{
		TArray<int32> People;
		EvsChapter::CollectJoiners(Data.Chapters, FName(Chapter), Step, [&Flags](FName Flag) { return Flags.Contains(Flag); }, People);
		return People;
	};
	TestTrue(TEXT("始まりは誰も加わっていない"), Joined(TEXT("ch01"), 0) == TArray<int32>());
	TestTrue(TEXT("第 1 章の最初の手順が済むとジノー"), Joined(TEXT("ch01"), 1) == TArray<int32>({ 3 }));
	TestTrue(TEXT("第 2 章の始まりはまだジノーだけ"), Joined(TEXT("ch02"), 0) == TArray<int32>({ 3 }));
	TestTrue(TEXT("王の話の後にワンユイ"), Joined(TEXT("ch02"), 1) == TArray<int32>({ 3, 2 }));
	TestTrue(TEXT("第 3 章の筋がどちらも進んでいなければ、増えない"), Joined(TEXT("ch03"), 0) == TArray<int32>({ 3, 2 }));
	Flags = { EvsChapter::StrandFlag(ChpCh03, TEXT("signal"), 1) };
	TestTrue(TEXT("合図の筋を先に進めると、先にカロンが加わる"), Joined(TEXT("ch03"), 0) == TArray<int32>({ 3, 2, 4 }));
	Flags.Add(EvsChapter::StrandFlag(ChpCh03, TEXT("south"), 1));
	TestTrue(TEXT("南の筋も進めると、ルーもいる"), Joined(TEXT("ch03"), 0).Contains(5) && Joined(TEXT("ch03"), 0).Num() == 4);
	Flags.Reset();
	TestTrue(TEXT("後の章では、前の章の筋の人は印によらずいる"), Joined(TEXT("ch04"), 0).Num() == 4 && Joined(TEXT("ch04"), 5).Num() == 4 && Joined(TEXT("ch04"), 6).Contains(6));
	TestTrue(TEXT("第 8 章では 8 人（ルーナとゼナは章では加わらない）"), Joined(TEXT("ch08"), 0).Num() == 8 && !Joined(TEXT("ch08"), 4).Contains(10) && !Joined(TEXT("ch08"), 4).Contains(11));
	TestTrue(TEXT("知らない章なら空"), Joined(TEXT("ch99"), 3).Num() == 0);
	TestTrue(TEXT("物語で仲間になるのは、章の 8 人と、ルーナ・ゼナ"), Data.GetStoryPeople() == TArray<int32>({ 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }));

	// 加わる手順の場面で、その人が最後に話す（誰が加わったかが台詞で分かる。お知らせは出さない）。
	int32 Lines = 0;
	auto CheckScene = [&](const FEvsChapterStepDef& Step)
	{
		for (const int32 PersonId : Step.JoinPeople)
		{
			const FEvsPersonDef* Person = Data.People.FindByPredicate([PersonId](const FEvsPersonDef& P) { return P.PersonId == PersonId; });
			const int32 Last = Step.Scene.FindLastByPredicate([](const FEvsChapterLineDef& L) { return !L.Who.IsEmpty(); });
			TestTrue(FString::Printf(TEXT("人物 %d は、加わる手順の場面の最後に話す"), PersonId), Person && Last != INDEX_NONE && Step.Scene[Last].Who == Person->Name);
			++Lines;
		}
	};
	for (const FEvsChapterDef& Chapter : Data.Chapters.Chapters)
	{
		for (const FEvsChapterStepDef& Step : Chapter.Steps) { CheckScene(Step); }
		for (const FEvsChapterStrandDef& Strand : Chapter.Strands)
		{
			for (const FEvsChapterStepDef& Step : Strand.Steps) { CheckScene(Step); }
		}
	}
	TestEqual(TEXT("加わる手順は 8 か所"), Lines, 8);

	// 検査：無い人・主人公・始めから仲間・二度加わる人は誤り。
	auto Check = [&](TFunctionRef<void(FEvsChapterFile&, TArray<FEvsPersonDef>&)> Break, const TCHAR* Part)
	{
		FEvsChapterFile File = Data.Chapters;
		TArray<FEvsPersonDef> People = Data.People;
		Break(File, People);
		TArray<FString> Found;
		const bool bOk = EvsChapter::ValidateJoiners(File, People, Found);
		return *Part ? !bOk && Found.Num() == 1 && Found[0].Contains(Part) : bOk && Found.Num() == 0;
	};
	TestTrue(TEXT("本物のデータは通る"), Check([](FEvsChapterFile&, TArray<FEvsPersonDef>&) {}, TEXT("")));
	TestTrue(TEXT("無い人は誤り"), Check([](FEvsChapterFile& F, TArray<FEvsPersonDef>&) { F.Chapters[0].Steps[1].JoinPeople = { 999 }; }, TEXT("無い人 999")));
	TestTrue(TEXT("主人公は誤り"), Check([](FEvsChapterFile& F, TArray<FEvsPersonDef>&) { F.Chapters[0].Steps[1].JoinPeople = { 1 }; }, TEXT("主人公か始めから仲間の人 1")));
	TestTrue(TEXT("始めから仲間の人は誤り"), Check([](FEvsChapterFile&, TArray<FEvsPersonDef>& P) { for (FEvsPersonDef& Person : P) { Person.InitiallyJoined |= Person.PersonId == 3; } }, TEXT("主人公か始めから仲間の人 3")));
	TestTrue(TEXT("筋の手順との二重も誤り"), Check([](FEvsChapterFile& F, TArray<FEvsPersonDef>&) { F.Chapters[2].Strands[0].Steps[1].JoinPeople = { 3 }; }, TEXT("ほかの手順でも加わる人 3")));

	// 話せる人の person も同じ決まり。
	TArray<FEvsTalkerDef> Talkers = Data.Scenario.Talkers.FilterByPredicate([](const FEvsTalkerDef& T) { return T.Person != 0; });
	TArray<FString> TalkerErrors;
	TestTrue(TEXT("仲間になる話せる人は 2 人で、検査を通る"), Talkers.Num() == 2 && EvsDialogue::ValidateTalkerPeople(Talkers, Data.People, TalkerErrors));
	for (const int32 Bad : { 1, 999 })
	{
		TalkerErrors.Reset();
		Talkers[0].Person = Bad;
		TestTrue(FString::Printf(TEXT("person が %d なら誤り"), Bad), !EvsDialogue::ValidateTalkerPeople(Talkers, Data.People, TalkerErrors) && TalkerErrors.Num() == 1);
	}
	return true;
}

// 名前の出る 2 つの台詞（DEC-355(2)・461）：第 5 章でザルマ、第 6 章でエルダ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsChapterNamedLinesTest, "Evs.Game.Chapter.NamedLines", ChpFlags)
bool FEvsChapterNamedLinesTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	auto Says = [](const FEvsChapterStepDef& Step, const TCHAR* Who, const TCHAR* Part)
	{
		return Step.Scene.ContainsByPredicate([&](const FEvsChapterLineDef& L) { return L.Who == Who && L.Text.Contains(Part); });
	};
	const FEvsChapterDef* Five = EvsChapter::Find(Data.Chapters, ChpCh05);
	const FEvsChapterDef* Six = EvsChapter::Find(Data.Chapters, ChpCh06);
	const FEvsChapterStrandDef* Temple = Six ? Six->Strands.FindByPredicate([](const FEvsChapterStrandDef& S) { return S.Id == FName(TEXT("temple")); }) : nullptr;
	if (!TestTrue(TEXT("第 5 章と、第 6 章の神殿の筋がある"), Five && Five->Steps.Num() > 0 && Temple && Temple->Steps.Num() > 2))
	{
		return false;
	}
	TestTrue(TEXT("第 5 章の始めの場面で、水運びの先頭がザルマの名を言う"), Says(Five->Steps[0], TEXT("水運びの先頭"), TEXT("ザルマ")));
	TestTrue(TEXT("第 6 章の神殿の場面で、ハーンがエルダの名を言う"), Says(Temple->Steps[2], TEXT("ハーン"), TEXT("エルダ")));
	auto Clean = [this](const FEvsChapterStepDef& Step)
	{
		for (const FEvsChapterLineDef& Line : Step.Scene)
		{
			TestFalse(FString::Printf(TEXT("台詞の本文に、覚え書きの印を入れない：%s"), *Line.Text), Line.Text.Contains(TEXT("【仮】")));
		}
	};
	for (const FEvsChapterDef& Chapter : Data.Chapters.Chapters)
	{
		for (const FEvsChapterStepDef& Step : Chapter.Steps) { Clean(Step); }
		for (const FEvsChapterStrandDef& Strand : Chapter.Strands)
		{
			for (const FEvsChapterStepDef& Step : Strand.Steps) { Clean(Step); }
		}
	}
	return true;
}

#endif
