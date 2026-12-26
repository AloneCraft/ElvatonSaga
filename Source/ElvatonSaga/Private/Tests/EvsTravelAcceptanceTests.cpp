// 笛とフライで町へ飛ぶ受入の試験（DEC-229 の (4)・DEC-206・211・214。利用者の決定 2026-12-06：地上と町の分だけつなぐ）。
// 笛：魂の保管所でだけ町を記録する（1 か所・上書き）。地上と町で使うと、記録した町へ飛び、笛が 1 減る。
// フライ：魂の保管所で町を 3 か所まで登録し、唱えると登録した町から行き先を選ぶ。
// 飛ぶときは、上へ上がる → 行き先の方へ進む → 降りる（瞬間移動ではない）。飛んでいる間は操作と戦闘が止まる。仲間も一緒に着く。
// 確かめるのは外から見える結果だけ：進行の印、持ち物の数、MP、画面、主人公と仲間の位置、断る理由、保存と読み込みの往復。
// 輪とステップは、ダンジョンができてから（いまの判定のまま。Evs.Game.Rules.TravelPlace が判定を確かめる）。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Tvl の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "HAL/FileManager.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "EvsBattleSubsystem.h"
#include "EngineUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags TvlFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	void TvlDeleteTestSlots()
	{
		for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
		{
			IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index)), false, true, true);
		}
	}

	// 水平の距離（cm）。
	double TvlDistCm(const FVector& Location, const FVector2D& CenterM)
	{
		return FVector2D::Distance(FVector2D(Location.X, Location.Y), CenterM * 100.0);
	}
}

// 町の記録・登録、空を飛ぶ道のり、画面の行（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTvlRulesTest, "Evs.Game.Travel.Acceptance.Rules", TvlFlags)
bool FEvsTvlRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsTravel;
	const FName A(TEXT("town_a"));
	const FName B(TEXT("town_b"));
	const FName C(TEXT("town_c"));
	const FName D(TEXT("town_d"));

	// 町を探す・保管所のある町：円の中なら町。重なるときは中心が近い町。半径 0 は町にならない。
	TArray<FTownSite> Sites;
	Sites.Add({ A, TEXT("あ"), FVector2D(0.0, 0.0), 100.0 });
	Sites.Add({ B, TEXT("い"), FVector2D(150.0, 0.0), 100.0 });
	Sites.Add({ C, TEXT("う"), FVector2D(1000.0, 0.0), 0.0 });
	TestEqual(TEXT("A の円の中は A"), FindTownAt(FVector2D(-50.0, 0.0), Sites), 0);
	TestEqual(TEXT("円が重なるときは、中心が近い町（B 寄り）"), FindTownAt(FVector2D(100.0, 0.0), Sites), 1);
	TestEqual(TEXT("どの円の外なら町ではない"), FindTownAt(FVector2D(0.0, 500.0), Sites), INDEX_NONE);
	TestEqual(TEXT("半径 0 の町は数えない"), FindTownAt(FVector2D(1000.0, 0.0), Sites), INDEX_NONE);
	TestTrue(TEXT("保管所が町の円の中なら、その町"), TownOfVault(NAME_None, FVector2D(-50.0, 0.0), Sites) == A);
	TestTrue(TEXT("保管所が町の外（ダンジョンなど）なら、町は無い"), TownOfVault(NAME_None, FVector2D(0.0, 500.0), Sites).IsNone());
	TestTrue(TEXT("定義で町を指定していて、その町があれば、位置より指定が優先"), TownOfVault(B, FVector2D(-50.0, 0.0), Sites) == B);
	TestTrue(TEXT("指定した町が無ければ、位置から決める"), TownOfVault(D, FVector2D(-50.0, 0.0), Sites) == A);
	TestTrue(TEXT("指定した町が無く、位置も町の外なら、町は無い"), TownOfVault(D, FVector2D(0.0, 500.0), Sites).IsNone());

	// 笛の記録：1 か所。新しく記録すると上書き。
	TArray<FName> TvlMarks;
	TestTrue(TEXT("何も記録が無ければ、笛の町は無い"), FluteTown(TvlMarks).IsNone());
	RecordFlute(TvlMarks, NAME_None);
	TestEqual(TEXT("町の ID が空なら記録しない"), TvlMarks.Num(), 0);
	RecordFlute(TvlMarks, A);
	TestTrue(TEXT("笛に A を記録できる"), FluteTown(TvlMarks) == A);
	RecordFlute(TvlMarks, B);
	TestTrue(TEXT("新しく記録すると上書きされる"), FluteTown(TvlMarks) == B);
	TestEqual(TEXT("記録は 1 か所だけ（印が 1 つ）"), TvlMarks.Num(), 1);
	RecordFlute(TvlMarks, B);
	TestEqual(TEXT("同じ町を記録し直しても印は増えない"), TvlMarks.Num(), 1);
	TestTrue(TEXT("笛の記録は、フライの登録とは別"), FlyTowns(TvlMarks).Num() == 0);

	// フライの登録：3 か所まで。4 か所目は断り、どれかを消すと登録できる。
	TvlMarks.Reset();
	TestTrue(TEXT("町の ID が空なら登録できない"), RegisterFly(TvlMarks, NAME_None) == ERegisterFly::NoTown);
	TestTrue(TEXT("A を登録できる"), RegisterFly(TvlMarks, A) == ERegisterFly::Added);
	TestTrue(TEXT("同じ町は、もう登録してある"), RegisterFly(TvlMarks, A) == ERegisterFly::AlreadyRegistered);
	TestTrue(TEXT("C を登録できる"), RegisterFly(TvlMarks, C) == ERegisterFly::Added);
	TestTrue(TEXT("B を登録できる（3 か所目）"), RegisterFly(TvlMarks, B) == ERegisterFly::Added);
	TestEqual(TEXT("3 か所が登録された"), FlyTowns(TvlMarks).Num(), MaxFlyTowns);
	TestTrue(TEXT("登録は町の ID の順に並ぶ"), FlyTowns(TvlMarks) == TArray<FName>({ A, B, C }));
	const TArray<FName> FullFlags = TvlMarks;
	TestTrue(TEXT("4 か所目は、3 か所が埋まっていて登録できない"), RegisterFly(TvlMarks, D) == ERegisterFly::Full);
	TestTrue(TEXT("断ったときは何も変わらない"), TvlMarks == FullFlags);
	TestFalse(TEXT("登録していない町は消せない"), ReplaceFly(TvlMarks, D, A));
	TestFalse(TEXT("入れ替え先がもう登録してあれば、入れ替えない"), ReplaceFly(TvlMarks, A, B));
	TestFalse(TEXT("町の ID が空なら入れ替えない"), ReplaceFly(TvlMarks, A, NAME_None));
	TestTrue(TEXT("B を消して D を登録できる"), ReplaceFly(TvlMarks, B, D));
	TestTrue(TEXT("入れ替えたあとは A・C・D"), FlyTowns(TvlMarks) == TArray<FName>({ A, C, D }));
	RecordFlute(TvlMarks, A);
	TestTrue(TEXT("笛の記録は、フライの登録に影響しない"), FlyTowns(TvlMarks) == TArray<FName>({ A, C, D }) && FluteTown(TvlMarks) == A);

	// 降りる所（DEC-341）：広場の中心が空いていればそこ。ふさがっていれば、いちばん近い空いている所。町の円の外へは出ない。
	{
		const FVector2D Plaza(100.0, 200.0);
		bool bFound = false;
		TestTrue(TEXT("中心が空いていれば、中心に降りる"), FindLandingSpotM(Plaza, 30.0, [](const FVector2D&) { return true; }, bFound).Equals(Plaza) && bFound);
		// 中心から半径 3.5m の円（噴水や屋台のつもり）がふさがっている。
		const FVector2D Spot = FindLandingSpotM(Plaza, 30.0, [&Plaza](const FVector2D& P) { return FVector2D::Distance(P, Plaza) > 3.5; }, bFound);
		TestTrue(FString::Printf(TEXT("ふさがっていれば、ふさがりのすぐ外（4m）に降りる（%.2f m）"), FVector2D::Distance(Spot, Plaza)), bFound && FMath::IsNearlyEqual(FVector2D::Distance(Spot, Plaza), 4.0, 0.01));
		// 北東だけ空いている：同じ半径のうち、空いている方向を選ぶ。
		const FVector2D NorthEast = FindLandingSpotM(Plaza, 30.0, [&Plaza](const FVector2D& P) { return P.X - Plaza.X > 1.0 && P.Y - Plaza.Y > 1.0; }, bFound);
		TestTrue(TEXT("空いている方向を選ぶ"), bFound && NorthEast.X - Plaza.X > 1.0 && NorthEast.Y - Plaza.Y > 1.0 && FVector2D::Distance(NorthEast, Plaza) <= 2.0 + 0.01);
		const FVector2D None = FindLandingSpotM(Plaza, 5.0, [](const FVector2D&) { return false; }, bFound);
		TestTrue(TEXT("どこも空いていなければ、中心のまま（見つからなかったと分かる）"), None.Equals(Plaza) && !bFound);
		int32 Calls = 0;
		FindLandingSpotM(Plaza, 5.0, [&Calls, &Plaza](const FVector2D& P) { ++Calls; return FVector2D::Distance(P, Plaza) > 100.0; }, bFound);
		TestTrue(TEXT("探すのは決めた半径まで（その外は調べない）"), !bFound && Calls > 1 && Calls < 200);
	}

	// 空を飛ぶ道のり（DEC-211）：丘の向こうの町へ。上がる → 進む → 降りる。途中の高さは、道のりの地形より上。
	auto Hill = [](double XCm, double YCm) { return (XCm > 40000.0 && XCm < 60000.0) ? 8000.0 : 0.0; };
	const FVector Start(0.0, 0.0, 0.0);
	const FVector End(100000.0, 0.0, 0.0);
	const FFlightPlan Plan = MakeFlightPlan(Start, End, Hill);
	TestTrue(TEXT("進む高さは、道のりでいちばん高い地面（丘 8000）より、決めた余裕の分だけ上"), FMath::IsNearlyEqual(Plan.CruiseZCm, FMath::Max(8000.0 + FlightClearanceCm, FlightMinApexCm), 1.0));
	TestTrue(TEXT("飛ぶ時間は、距離によらず 6 秒（弾道は 1 本の放物線）"), FMath::IsNearlyEqual(Plan.CruiseSec, 6.0, 0.0001) && FMath::IsNearlyEqual(Plan.TotalSec(), FlightSec, 0.0001));
	TestTrue(TEXT("始めは始めの位置、全体の時間より後は終わりの位置、0 より前も始め"), FlightPosition(Plan, 0.0).Equals(Start, 0.5) && FlightPosition(Plan, Plan.TotalSec()).Equals(End, 0.5)
		&& FlightPosition(Plan, Plan.TotalSec() + 100.0).Equals(End, 0.5) && FlightPosition(Plan, -5.0).Equals(Start, 0.5));
	TestTrue(TEXT("頂点（途中）の高さは、計画の頂点の高さ（丘 8000 の 10m 上と、始めの 100m 上の高い方）"), FMath::IsNearlyEqual(FlightPosition(Plan, Plan.TotalSec() * 0.5).Z, Plan.CruiseZCm, 1.0));
	{
		bool bAbove = true;				// 丘の上でも地形より上（丘を突き抜けない）
		bool bXMonotonic = true;
		double PreviousX = -1.0;
		const int32 Samples = 400;
		for (int32 Index = 0; Index <= Samples; ++Index)
		{
			const double T = Plan.TotalSec() * static_cast<double>(Index) / static_cast<double>(Samples);
			const FVector P = FlightPosition(Plan, T);
			bAbove = bAbove && P.Z >= Hill(P.X, P.Y) - 0.01;
			bXMonotonic = bXMonotonic && P.X >= PreviousX - 0.01;
			PreviousX = P.X;
		}
		TestTrue(TEXT("飛んでいる間の高さは、その位置の地形より上（丘を突き抜けない）"), bAbove);
		TestTrue(TEXT("水平には、行き先の方へ戻らず進む"), bXMonotonic);
		// 水平の速さは、頂点（中央）でいちばん速く、始めと終わりで遅い。
		const double Step = Plan.TotalSec() * 0.01;
		const double SpeedAtStart = FVector2D::Distance(FVector2D(FlightPosition(Plan, 0.0)), FVector2D(FlightPosition(Plan, Step)));
		const double SpeedAtApex = FVector2D::Distance(FVector2D(FlightPosition(Plan, Plan.TotalSec() * 0.5)), FVector2D(FlightPosition(Plan, Plan.TotalSec() * 0.5 + Step)));
		TestTrue(TEXT("水平の速さは頂点でいちばん速く、始めは遅い"), SpeedAtApex > SpeedAtStart * 2.0);
	}
	TestTrue(TEXT("近い町でも、遠い町でも、飛ぶ時間は 6 秒"), FMath::IsNearlyEqual(MakeFlightPlan(Start, FVector(100.0, 0.0, 0.0), Hill).CruiseSec, 6.0, 0.0001) && FMath::IsNearlyEqual(MakeFlightPlan(Start, FVector(100000000.0, 0.0, 0.0), Hill).CruiseSec, 6.0, 0.0001));
	// 速さの形：始めは止まっていて、ゆっくり加速し、頂点（中ほど）で最高速、ゆっくり減って着くとき止まる。
	{
		const int32 Samples = 200;
		const double Dt = Plan.TotalSec() / Samples;
		double MaxSpeed = 0.0;
		int32 MaxIndex = 0;
		double FirstSpeed = 0.0;
		double LastSpeed = 0.0;
		bool bRisingSpeed = true;		// 頂点まで、速さは減らない
		bool bFallingSpeed = true;		// 頂点から、速さは増えない
		double Previous = -1.0;
		for (int32 Index = 0; Index < Samples; ++Index)
		{
			const double Speed = FVector::Distance(FlightPosition(Plan, Index * Dt), FlightPosition(Plan, (Index + 1) * Dt)) / Dt;
			if (Index == 0)
			{
				FirstSpeed = Speed;
			}
			LastSpeed = Speed;
			if (Speed > MaxSpeed)
			{
				MaxSpeed = Speed;
				MaxIndex = Index;
			}
			if (Previous >= 0.0)
			{
				if (Index < Samples / 2)
				{
					bRisingSpeed = bRisingSpeed && Speed >= Previous - 1.0;
				}
				else
				{
					bFallingSpeed = bFallingSpeed && Speed <= Previous + 1.0;
				}
			}
			Previous = Speed;
		}
		TestTrue(TEXT("速さは頂点（中ほど）で最高"), FMath::Abs(MaxIndex - Samples / 2) <= Samples / 20);
		TestTrue(TEXT("始めはほぼ止まっている（最高速の 1% 未満）"), FirstSpeed < MaxSpeed * 0.01);
		TestTrue(TEXT("着くときも、ほぼ止まっている（最高速の 1% 未満）"), LastSpeed < MaxSpeed * 0.01);
		TestTrue(TEXT("頂点まで、速さは減らず（ゆっくり加速）、頂点からは増えない（ゆっくり降りる）"), bRisingSpeed && bFallingSpeed);
	}
	// 始めも終わりも高い所にいるとき（高台の町）も、地形より上を飛ぶ。
	{
		auto Plateau = [](double XCm, double YCm) { return 20000.0; };
		const FFlightPlan High = MakeFlightPlan(FVector(0.0, 0.0, 20000.0), FVector(5000.0, 0.0, 20000.0), Plateau);
		TestTrue(TEXT("高台でも、頂点は地面より余裕の分だけ上"), FMath::IsNearlyEqual(High.CruiseZCm, 20000.0 + FMath::Max(FlightClearanceCm, FlightMinApexCm), 1.0) && FlightPosition(High, High.TotalSec() * 0.5).Z > 20000.0);
	}

	// 行き先が今いる所と同じ（距離 0）でも、高く上がり、飛ぶ時間は下限以上（空を飛ぶ感じ）。
	{
		auto Flat = [](double XCm, double YCm) { return 0.0; };
		const FFlightPlan Same = MakeFlightPlan(Start, Start, Flat);
		TestTrue(TEXT("同じ所でも、頂点は始めの 100m 以上上"), Same.CruiseZCm >= Start.Z + FlightMinApexCm - 1.0);
		TestTrue(TEXT("同じ所でも、飛ぶ時間は 6 秒"), FMath::IsNearlyEqual(Same.CruiseSec, 6.0, 0.0001));
		const FVector Top = FlightPosition(Same, Same.TotalSec() * 0.5);
		TestTrue(TEXT("同じ所では、真上へ上がって頂点に届き、水平には動かず、同じ所へ降りる"), FMath::IsNearlyEqual(Top.Z, Same.CruiseZCm, 1.0) && FVector2D(Top).IsNearlyZero(0.5) && FlightPosition(Same, Same.TotalSec()).Equals(Start, 0.5));
	}

	// 画面の行：保管所は 3 行、ギルドは 4 行。選びの画面は登録した町の数だけ。
	FEvsScreenFlowState Screen;
	Screen.Screen = EEvsScreen::Playing;
	TestFalse(TEXT("町が 0 か所の行き先の選びは開けない"), EvsScreenFlow::OpenFlyTownChoice(Screen, 0));
	TestTrue(TEXT("保管所の選びを開ける（3 行）"), EvsScreenFlow::OpenGuildMenu(Screen, TEXT("vault"), true) && EvsScreenFlow::GuildRowCount(Screen) == 3 && Screen.GuildCursor == EvsScreenFlow::VaultSaveRow);
	TestTrue(TEXT("↓ で 3 行を回る"), EvsScreenFlow::MoveGuildCursor(Screen, 1) && Screen.GuildCursor == EvsScreenFlow::VaultFluteRow
		&& EvsScreenFlow::MoveGuildCursor(Screen, 1) && Screen.GuildCursor == EvsScreenFlow::VaultFlyRow && EvsScreenFlow::MoveGuildCursor(Screen, 1) && Screen.GuildCursor == EvsScreenFlow::VaultSaveRow);
	TestTrue(TEXT("↑ で端から反対の端へ回る"), EvsScreenFlow::MoveGuildCursor(Screen, -1) && Screen.GuildCursor == EvsScreenFlow::VaultFlyRow);
	TestTrue(TEXT("消す町の選びへ切り替えられる（3 行）"), EvsScreenFlow::SwitchToFlyReplace(Screen, 3) && Screen.GuildPane == EEvsGuildPane::FlyTownReplace && EvsScreenFlow::GuildRowCount(Screen) == 3 && Screen.GuildCursor == 0);
	TestTrue(TEXT("選びの間も ↑↓ で回る"), EvsScreenFlow::MoveGuildCursor(Screen, -1) && Screen.GuildCursor == 2);
	TestFalse(TEXT("選びの中から、さらに切り替えることはできない"), EvsScreenFlow::SwitchToFlyReplace(Screen, 3));
	TestTrue(TEXT("選びをやめると、保管所の行へ戻る"), EvsScreenFlow::BackToGuildRoot(Screen) && Screen.GuildPane == EEvsGuildPane::Root && Screen.GuildCursor == EvsScreenFlow::VaultFlyRow);
	TestTrue(TEXT("閉じると遊びへ戻り、保管所の状態も消える"), EvsScreenFlow::CloseGuildMenu(Screen) && Screen.Screen == EEvsScreen::Playing && !Screen.bGuildVault);
	TestTrue(TEXT("ギルドの選びは 4 行（いきかえらせる・きろくする・ふえにきろくする・フライをとうろくする）"), EvsScreenFlow::OpenGuildMenu(Screen, TEXT("guild")) && EvsScreenFlow::GuildRowCount(Screen) == 4);
	TestTrue(TEXT("ギルドの選びも、消す町の選びへ切り替えられ、やめるとフライの行へ戻る"), EvsScreenFlow::SwitchToFlyReplace(Screen, 3) && EvsScreenFlow::BackToGuildRoot(Screen) && Screen.GuildCursor == EvsScreenFlow::GuildFlyRow);
	EvsScreenFlow::CloseGuildMenu(Screen);
	TestTrue(TEXT("遊んでいるとき、フライの行き先の選びを開ける"), EvsScreenFlow::OpenFlyTownChoice(Screen, 2) && Screen.Screen == EEvsScreen::GuildMenu
		&& Screen.GuildPane == EEvsGuildPane::FlyTownCast && EvsScreenFlow::GuildRowCount(Screen) == 2);
	TestFalse(TEXT("選びの中では、もう一度は開けない"), EvsScreenFlow::OpenFlyTownChoice(Screen, 2));
	EvsScreenFlow::CloseGuildMenu(Screen);
	TestTrue(TEXT("遊んでいるとき、飛ぶ画面に入れる。飛んでいる間は遊びの操作を受けない"), EvsScreenFlow::OpenFlight(Screen) && Screen.Screen == EEvsScreen::Flying && !EvsScreenFlow::AllowsGameplayInput(Screen));
	TestFalse(TEXT("飛んでいる間は、メニューも開けない"), EvsScreenFlow::OpenMenu(Screen, EEvsMenuTab::Party));
	TestFalse(TEXT("飛んでいる間は、さらに飛べない"), EvsScreenFlow::OpenFlight(Screen));
	TestTrue(TEXT("飛び終わると遊びへ戻る"), EvsScreenFlow::CloseFlight(Screen) && Screen.Screen == EEvsScreen::Playing && EvsScreenFlow::AllowsGameplayInput(Screen));

	// フライの習得（原作の ROM どおり、全体の印。人ごとの魔法には載せない）。
	TArray<FName> LearnFlags;
	TestFalse(TEXT("印が無ければ、フライは手に入れていない"), FlyLearned(LearnFlags));
	LearnFly(LearnFlags);
	TestTrue(TEXT("印を立てると、手に入れたことになる"), FlyLearned(LearnFlags));
	LearnFly(LearnFlags);
	TestEqual(TEXT("もう一度立てても印は増えない"), LearnFlags.Num(), 1);
	RecordFlute(LearnFlags, A);
	TestTrue(TEXT("笛の記録・フライの登録とは別の印"), FlyLearned(LearnFlags) && FlyTowns(LearnFlags).Num() == 0 && FluteTown(LearnFlags) == A);

	// フライを唱えられる条件：同行中・手に入れた印・使える場所・MP の順に断る（職の制限は無い。MP は 20）。
	FEvsPartyMember Caster;
	Caster.Name = TEXT("ゼナ");
	FEvsSpellDef Spell;
	Spell.Id = TEXT("fly");
	Spell.Travel = TEXT("Fly");
	Spell.MpCost = 20.f;
	FString Error;
	TestFalse(TEXT("手に入れていなければ唱えられない"), CanCastFly(Caster, false, Spell, 100.f, EEvsPlaceKind::Overworld, Error));
	TestFalse(TEXT("断りの理由が出る"), Error.IsEmpty());
	TestTrue(TEXT("手に入れていて MP があり地上なら、どの職でも唱えられる（人ごとの覚えは要らない）"), CanCastFly(Caster, true, Spell, 20.f, EEvsPlaceKind::Overworld, Error));
	TestTrue(TEXT("町でも唱えられる"), CanCastFly(Caster, true, Spell, 20.f, EEvsPlaceKind::Town, Error));
	Error.Reset();
	TestFalse(TEXT("MP が足りなければ唱えられない"), CanCastFly(Caster, true, Spell, 19.f, EEvsPlaceKind::Overworld, Error));
	TestFalse(TEXT("MP 不足の理由が出る"), Error.IsEmpty());
	Error.Reset();
	TestFalse(TEXT("ダンジョンの中では唱えられない"), CanCastFly(Caster, true, Spell, 100.f, EEvsPlaceKind::Dungeon, Error));
	TestFalse(TEXT("場所の理由が出る"), Error.IsEmpty());
	TestFalse(TEXT("海の上では唱えられない"), CanCastFly(Caster, true, Spell, 100.f, EEvsPlaceKind::Sea, Error));
	Caster.State = EEvsMemberState::Down;
	TestFalse(TEXT("戦闘不能の人は唱えられない"), CanCastFly(Caster, true, Spell, 100.f, EEvsPlaceKind::Overworld, Error));
	Caster.State = EEvsMemberState::Active;
	Spell.Travel = NAME_None;
	TestFalse(TEXT("移動の魔法でなければ、フライとして唱えられない"), CanCastFly(Caster, true, Spell, 100.f, EEvsPlaceKind::Overworld, Error));
	return true;
}

// 保管所での記録・登録、笛とフライで飛ぶ、仲間も着く、保存の往復（ワールドあり）。
// 記録の儀式の文と、カメラの位置（DEC-343(1)・369(1)・375(5)）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTvlRitualRulesTest, "Evs.Game.Rules.Ritual", TvlFlags)
bool FEvsTvlRitualRulesTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("笛の文"), EvsTravel::RitualNotice(false, TEXT("甲")), FString(TEXT("「甲」を 笛に 刻んだ")));
	TestEqual(TEXT("笛の上書きの文"), EvsTravel::RitualNotice(false, TEXT("甲"), TEXT("乙")), FString(TEXT("「甲」を 笛に 刻んだ（前の記録「乙」は消えた）")));
	TestEqual(TEXT("フライの文"), EvsTravel::RitualNotice(true, TEXT("甲")), FString(TEXT("「甲」を フライの 行き先に 刻んだ")));
	TestEqual(TEXT("フライの入れ替えの文"), EvsTravel::RitualNotice(true, TEXT("甲"), TEXT("乙")), FString(TEXT("「乙」を 消して、「甲」を フライの 行き先に 刻んだ")));
	const FVector Eye = EvsTravel::RitualEyeCm(FVector::ZeroVector, 0.0);
	TestTrue(TEXT("30m 離れて、上から見下ろす"), FMath::IsNearlyEqual(Eye.Size(), 3000.0, 1.0) && Eye.Z > 0.0 && Eye.X < 0.0);
	TestTrue(TEXT("東を向いていれば、西へ下がる"), EvsTravel::RitualEyeCm(FVector::ZeroVector, 90.0).Y < -1000.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTvlWorldFlowTest, "Evs.Game.Travel.Acceptance.WorldFlow", TvlFlags)
bool FEvsTvlWorldFlowTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UGameInstance* GameInstance = World->GetGameInstance();
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
	const UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>();
	const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	UEvsPartySubsystem* Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
	UEvsProgressSubsystem* Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("人物の表"), Units) || !TestNotNull(TEXT("画面の流れ"), Flow) || !TestNotNull(TEXT("マスターデータ"), Master)
		|| !TestNotNull(TEXT("持ち物"), Inventory) || !TestNotNull(TEXT("名簿"), Party) || !TestNotNull(TEXT("進行"), Progress))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	TvlDeleteTestSlots();

	const FName Vault(TEXT("vault_a"));
	const FEvsServiceDef* VaultDef = Master->Get().Scenario.Services.FindByPredicate([Vault](const FEvsServiceDef& S) { return S.Id == Vault && S.Kind == EEvsServiceKind::SoulVault; });
	if (!TestNotNull(TEXT("魂の保管所の定義"), VaultDef))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	const FVector2D VaultPosM = GameMode->GetServicePositionM(*VaultDef);
	const FEvsServiceDef* GuildDef = Master->Get().Scenario.Services.FindByPredicate([](const FEvsServiceDef& S) { return S.Id == TEXT("guild_a") && S.Kind == EEvsServiceKind::Guild; });
	if (!TestNotNull(TEXT("マジックギルドの定義"), GuildDef))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	const FVector2D GuildPosM = GameMode->GetServicePositionM(*GuildDef);

	// 町は 4 つ。ふだんは保管所から遠い所（円は半径 50m）。Where が 1〜4 なら、その町だけを保管所の位置へ置く（保管所のある町にする）。0 ならどれも保管所の外。
	const FName Towns[5] = { NAME_None, TEXT("town_1"), TEXT("town_2"), TEXT("town_3"), TEXT("town_4") };
	const FVector2D FarCenters[5] = { FVector2D::ZeroVector, FVector2D(3000.0, 0.0), FVector2D(-3000.0, 0.0), FVector2D(0.0, -3000.0), FVector2D(6000.0, 0.0) };
	auto SetTowns = [GameMode, &Towns, &FarCenters, VaultPosM, GuildPosM](int32 Where)
	{
		TArray<EvsTravel::FTownSite> Sites;
		for (int32 Index = 1; Index <= 4; ++Index)
		{
			EvsTravel::FTownSite Site;
			Site.Id = Towns[Index];
			Site.Name = FString::Printf(TEXT("町%d"), Index);
			Site.Center = Index == Where ? VaultPosM : (Index == -Where ? GuildPosM : FarCenters[Index]);
			Site.RadiusM = 50.0;
			Sites.Add(Site);
		}
		GameMode->SetTravelTowns(Sites);
	};
	const FVector2D OpenField(0.0, 3000.0);	// どの町でもない所

	auto GetFlags = [Progress]() { TArray<FName> TvlMarks; Progress->GetFlags(TvlMarks); return TvlMarks; };
	auto PutLeader = [Units](const FVector2D& PosM) { Units->SetLeaderLocation(FVector(PosM.X * 100.0, PosM.Y * 100.0, Units->GetLeaderLocation().Z)); };
	auto SetItems = [Inventory](const TCHAR* ItemId, int32 Num)
	{
		FEvsInventoryState Next;
		if (Num > 0)
		{
			Next.Items.Add(ItemId, Num);
		}
		Inventory->SetState(Next);
	};
	auto Flutes = [Inventory]() { return Inventory->GetCount(TEXT("tool_kaze_no_fue")); };
	// 飛びきるまで時計を進める。飛んでいる間の位置を集める（上がる・進む・降りる）。
	struct FTvlFlightLog
	{
		int32 Steps = 0;
		bool bRiseWithoutMoving = false;	// 始めは、水平の道のりの 2% も進まず上がった（弾道の出だし）
		bool bReachedCruise = false;		// 頂点（弾道の一番高い所）まで上がった
		bool bCompanionsTogether = true;
		double StartZ = 0.0;
		double MinZ = 1.0e18;
	};
	auto Fly = [GameMode, Units](int32 CompanionUnit) -> FTvlFlightLog
	{
		FTvlFlightLog Log;
		const FVector Origin = Units->GetLeaderLocation();
		Log.StartZ = Origin.Z;
		const EvsTravel::FFlightPlan Plan = GameMode->GetFlightPlan();
		for (int32 Index = 0; Index < 400 && GameMode->IsFlying(); ++Index)
		{
			GameMode->AdvanceFlight(0.25);
			++Log.Steps;
			const FVector Leader = Units->GetLeaderLocation();
			Log.MinZ = FMath::Min(Log.MinZ, Leader.Z);
			if (Log.Steps == 1)
			{
				const double HorizontalCm = FVector2D::Distance(FVector2D(Plan.StartCm.X, Plan.StartCm.Y), FVector2D(Plan.EndCm.X, Plan.EndCm.Y));
					Log.bRiseWithoutMoving = FVector2D::Distance(FVector2D(Leader.X, Leader.Y), FVector2D(Origin.X, Origin.Y)) < 0.02 * HorizontalCm && Leader.Z > Origin.Z;
			}
			Log.bReachedCruise = Log.bReachedCruise || Leader.Z > Plan.CruiseZCm - 100.0;
			FVector Companion;
			if (CompanionUnit != 0 && GameMode->IsFlying() && Units->GetUnitLocation(CompanionUnit, Companion))
			{
				Log.bCompanionsTogether = Log.bCompanionsTogether && FVector2D::Distance(FVector2D(Companion.X, Companion.Y), FVector2D(Leader.X, Leader.Y)) < 500.0;
			}
		}
		return Log;
	};

	// 魔導師と神官（どちらも MP を持つ同行中の仲間。フライの MP 20 以上を持つ人）。
	auto FindCaster = [Master, Units, GameMode, Party](EEvsJob Job, int32 ExceptPerson) -> const FEvsPartyMember*
	{
		return Party->GetRoster().Members.FindByPredicate([Master, Units, GameMode, Job, ExceptPerson](const FEvsPartyMember& M)
		{
			const FEvsUnitTypeDef* T = Master->Get().FindUnitType(M.UnitType);
			const int32 U = GameMode->FindCompanionUnitId(M.PersonId);
			float CheckMp = 0.f;
			float CheckMax = 0.f;
			return !M.Protagonist && M.PersonId != ExceptPerson && T && T->Job == Job && U != 0 && Units->GetUnitMp(U, CheckMp, CheckMax) && CheckMax >= 20.f;
		});
	};
	GameMode->AddPeopleToRoster({ 2, 3, 4, 5, 6, 7, 8, 9 });	// 神官は始めの名簿にいない（DEC-355(1)）
	const FEvsPartyMember* MageMember = FindCaster(EEvsJob::Mage, 0);
	const int32 MagePerson = MageMember ? MageMember->PersonId : 0;
	const int32 MageUnit = MagePerson != 0 ? GameMode->FindCompanionUnitId(MagePerson) : 0;
	const FEvsPartyMember* OtherMember = FindCaster(EEvsJob::Priest, MagePerson);
	const int32 OtherPerson = OtherMember ? OtherMember->PersonId : 0;
	float Mp = 0.f;
	float MaxMp = 0.f;
	if (!TestTrue(TEXT("魔導師が同行して MP を 20 以上持つ"), MageUnit != 0 && Units->GetUnitMp(MageUnit, Mp, MaxMp)) || !TestTrue(TEXT("神官も同行して MP を 20 以上持つ"), OtherPerson != 0))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	const float MageMaxMp = MaxMp;
	const int32 OtherUnit = GameMode->FindCompanionUnitId(OtherPerson);
	float OtherMaxMp = 0.f;
	Units->GetUnitMp(OtherUnit, Mp, OtherMaxMp);

	// フライは魔法の定義にあるが、戦闘の魔法の枠にも行動の選び肢にも入らない。
	const FEvsSpellDef* FlySpell = Master->Get().FindSpell(TEXT("fly"));
	if (!TestTrue(TEXT("フライの定義がある（移動の魔法・MP が要る）"), FlySpell && FlySpell->Travel == FName(TEXT("Fly")) && FlySpell->MpCost > 0.f))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	{
		const FEvsPartyMember& Learner = *MageMember;
		const FEvsUnitTypeDef* MageType = Master->Get().FindUnitType(Learner.UnitType);
		int32 MageTypeIndex = INDEX_NONE;
		Master->Get().FindUnitType(Learner.UnitType, &MageTypeIndex);
		const FEvsUnitSpawnParams Params = EvsGameplay::MakeMemberSpawnParams(*MageType, MageTypeIndex, Learner, INDEX_NONE, Master->Get().Items, Master->Get().Spells, Master->Get().Growth);
		TestFalse(TEXT("フライを覚えても、戦闘の魔法の枠には入らない"), Params.Spells.ContainsByPredicate([](const FEvsSpellSlot& S) { return S.Id == FName(TEXT("fly")); }));
		const FEvsBehaviorEditTypes EditTypes = EvsBehaviorEdit::MakeTypes(Master->Get().UnitTypes, &Master->Get().Spells);
		TestFalse(TEXT("行動プログラムの魔法の選び肢にも入らない"), EditTypes.Spells.Contains(FlySpell->Id));
	}

	FString Message;
	Progress->SetFlags({});
	SetTowns(0);
	PutLeader(OpenField);

	// 町に入っただけでは何も記録されない（笛もフライも、記録・登録は保管所でだけ）。
	PutLeader(FarCenters[1]);
	GameMode->UpdateQuestGoals();
	TestTrue(TEXT("町に入ると、町の中になる"), GameMode->GetCurrentTownId() == Towns[1] && GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Town);
	TestEqual(TEXT("町に入っても、笛にもフライにも記録されない"), GetFlags().Num(), 0);
	PutLeader(OpenField);

	// (c) 記録が無いときは、笛は減らず理由が出て、動かない。持ち物の画面からも同じ。
	SetItems(TEXT("tool_kaze_no_fue"), 1);
	TestFalse(TEXT("笛に記録した町が無ければ、笛を吹けない"), GameMode->UseTravelItem(TEXT("tool_kaze_no_fue"), Message));
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	TestEqual(TEXT("断られた笛は減らない"), Flutes(), 1);
	TestFalse(TEXT("動いていない（飛んでもいない）"), GameMode->IsFlying() || Flow->GetState().Screen != EEvsScreen::Playing);
	Message.Reset();
	Party->SetItemCursor(0, 1);
	TestFalse(TEXT("持ち物の画面から使っても同じ"), GameMode->UseSelectedItem(Message));
	TestEqual(TEXT("持ち物の画面から断られても笛は減らない"), Flutes(), 1);
	// フライも、登録した町が無ければ唱えられず、MP が減らない。
	Units->SetUnitMp(MageUnit, MaxMp);
	Message.Reset();
	TestFalse(TEXT("まだ拾っていないので、フライは唱えられない"), GameMode->CastFly(Message));
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	TestTrue(TEXT("MP は減らず、選びの画面も開かない"), Units->GetUnitMp(MageUnit, Mp, MaxMp) && Mp == MaxMp && Flow->GetState().Screen == EEvsScreen::Playing);

	// 保管所が町の外にあるとき：笛にも、フライにも、記録・登録できない。
	TestTrue(FString::Printf(TEXT("保管所を使うと「なにを しますか？」が開く（%s）"), *Message), GameMode->UseService(Vault, Message)
		&& Flow->GetState().Screen == EEvsScreen::GuildMenu && Flow->GetState().bGuildVault && Flow->IsHoldingGame());
	Flow->SetGuildCursor(EvsScreenFlow::VaultFluteRow);
	Message.Reset();
	TestFalse(TEXT("町の外の保管所では、笛に記録できない"), GameMode->ConfirmGuildMenu(Message));
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	Flow->SetGuildCursor(EvsScreenFlow::VaultFlyRow);
	Message.Reset();
	TestFalse(TEXT("町の外の保管所では、フライに登録できない"), GameMode->ConfirmGuildMenu(Message));
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	TestEqual(TEXT("何も記録・登録されていない"), GetFlags().Num(), 0);

	// 記録の儀式（DEC-343(1)）：記録が済むと、操作を受けない画面で町の広場を 3 秒見せ、曲を始めから流す。終えたら、続きのために選びを開き直す。
	const UEvsAudioSubsystem* RitualAudio = World->GetGameInstance()->GetSubsystem<UEvsAudioSubsystem>();
	int32 RitualMusic = RitualAudio->GetMusicRestartCount();
	auto TvlRitual = [&](FName Service, int32 Row, const FString& Expected)
	{
		TestEqual(TEXT("記録の文"), Message, Expected);
		TestTrue(TEXT("儀式が始まり、操作を受けない画面になり、曲を流し直す"), GameMode->IsRitualActive() && Flow->GetState().Screen == EEvsScreen::Flying && RitualAudio->GetMusicRestartCount() == ++RitualMusic);
		TestFalse(TEXT("儀式の間は飛び始めない"), GameMode->FlyToPlace(FVector2D::ZeroVector));
		GameMode->AdvanceRitual(2.9);
		TestTrue(TEXT("2.9 秒ではまだ続く"), GameMode->IsRitualActive());
		GameMode->AdvanceRitual(0.2);
		TestTrue(TEXT("3 秒で終わり、遊びへ戻る"), !GameMode->IsRitualActive() && Flow->GetState().Screen == EEvsScreen::Playing && !Flow->IsHoldingGame());
		GameMode->UseService(Service, Message);
		Flow->SetGuildCursor(Row);
	};
	const auto TvlName = [&](int32 Index) { return GameMode->GetTownName(Towns[Index]); };

	// 笛の記録：保管所で、1 か所。新しく記録すると上書き。
	SetTowns(1);
	Flow->SetGuildCursor(EvsScreenFlow::VaultFluteRow);
	TestTrue(FString::Printf(TEXT("町 1 にある保管所で、笛に記録できる（%s）"), *Message), GameMode->ConfirmGuildMenu(Message));
	TestTrue(TEXT("笛の記録が町 1 になる"), EvsTravel::FluteTown(GetFlags()) == Towns[1]);
	TvlRitual(Vault, EvsScreenFlow::VaultFluteRow, EvsTravel::RitualNotice(false, TvlName(1)));
	SetTowns(2);
	TestTrue(FString::Printf(TEXT("町 2 にある保管所で記録し直すと、上書きされる（%s）"), *Message), GameMode->ConfirmGuildMenu(Message));
	TestTrue(TEXT("笛の記録は町 2 だけ（1 か所）"), EvsTravel::FluteTown(GetFlags()) == Towns[2] && GetFlags().Num() == 1);
	TvlRitual(Vault, EvsScreenFlow::VaultFluteRow, EvsTravel::RitualNotice(false, TvlName(2), TvlName(1)));
	Flow->CloseGuildMenu();
	SetTowns(0);

	// (b)(e) 地上で笛を吹くと、記録した町 2 へ、上がる → 進む → 降りるで飛ぶ。仲間も着く。笛は 1 減る。
	FVector MageBefore = FVector::ZeroVector;
	FVector OtherBefore = FVector::ZeroVector;
	Units->GetUnitLocation(MageUnit, MageBefore);
	Units->GetUnitLocation(OtherUnit, OtherBefore);
	TestTrue(TEXT("仲間は町 2 から遠い所にいる"), TvlDistCm(MageBefore, FarCenters[2]) > 100000.0 && TvlDistCm(OtherBefore, FarCenters[2]) > 100000.0);
	Message.Reset();
	TestTrue(FString::Printf(TEXT("地上で笛を吹ける（%s）"), *Message), GameMode->UseTravelItem(TEXT("tool_kaze_no_fue"), Message));
	TestFalse(TEXT("結果の文が出る"), Message.IsEmpty());
	TestEqual(TEXT("笛が 1 つ減る"), Flutes(), 0);
	TestTrue(TEXT("飛び始めた：画面は「飛んでいる」で、ゲームが止まり、遊びの操作を受けない"), GameMode->IsFlying() && Flow->GetState().Screen == EEvsScreen::Flying && Flow->IsHoldingGame() && !Flow->AllowsGameplayInput());
	TestTrue(TEXT("飛び始めの位置は、まだ町の外（瞬間移動ではない）"), GameMode->GetCurrentTownId().IsNone());
	SetItems(TEXT("tool_kaze_no_fue"), 1);
	Message.Reset();
	TestFalse(TEXT("飛んでいる間は、笛をもう一度吹けない"), GameMode->UseTravelItem(TEXT("tool_kaze_no_fue"), Message));
	TestEqual(TEXT("断られた笛は減らない"), Flutes(), 1);
	Message.Reset();
	TestFalse(TEXT("飛んでいる間は記録できない（空中の位置を残さない。DEC-340）"), GameMode->SaveToSlotIndex(EvsSave::AutoSlotIndex, Message));
	TestTrue(FString::Printf(TEXT("記録できない理由が出る（%s）"), *Message), Message.Contains(TEXT("飛んでいる間")));
	Message.Reset();
	TestFalse(TEXT("飛んでいる間は読み込めない"), GameMode->LoadFromSlotIndex(EvsSave::AutoSlotIndex, Message));
	TestTrue(TEXT("断っても、飛ぶのは続く"), GameMode->IsFlying());
	const FTvlFlightLog Log1 = Fly(MageUnit);
	TestTrue(TEXT("飛びきるまで複数の刻みがかかる（瞬間移動ではない）"), Log1.Steps >= 3);
	TestTrue(TEXT("(b) 始めは、ほとんど進まず上へ上がる（弾道の出だし）"), Log1.bRiseWithoutMoving);
	TestTrue(TEXT("(b) 頂点（いちばん高い所）まで上がる"), Log1.bReachedCruise);
	TestTrue(TEXT("(e) 飛んでいる間も、仲間は主人公のそばを一緒に飛ぶ"), Log1.bCompanionsTogether);
	TestTrue(TEXT("飛びきると、画面は遊びへ戻り、ゲームが動き出す"), !GameMode->IsFlying() && Flow->GetState().Screen == EEvsScreen::Playing && !Flow->IsHoldingGame() && Flow->AllowsGameplayInput());
	TestTrue(TEXT("(b) 主人公が記録した町 2 の中へ着く"), GameMode->GetCurrentTownId() == Towns[2] && TvlDistCm(Units->GetLeaderLocation(), FarCenters[2]) < 5000.0);
	FVector MageAfter = FVector::ZeroVector;
	FVector OtherAfter = FVector::ZeroVector;
	TestTrue(TEXT("(e) 仲間の位置を読める"), Units->GetUnitLocation(MageUnit, MageAfter) && Units->GetUnitLocation(OtherUnit, OtherAfter));
	TestTrue(TEXT("(e) 仲間も、町 2 の近くへ着く"), TvlDistCm(MageAfter, FarCenters[2]) < 1000.0 && TvlDistCm(OtherAfter, FarCenters[2]) < 1000.0);
	TestFalse(TEXT("(e) 仲間は 1 か所に重ならない"), FVector::DistSquared2D(MageAfter, OtherAfter) < 1.0);
	// 記録した町の中で吹いても、飛ばない。
	Message.Reset();
	TestFalse(TEXT("もう記録した町の中なら、笛を吹いても飛ばない"), GameMode->UseTravelItem(TEXT("tool_kaze_no_fue"), Message));
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	TestEqual(TEXT("断られた笛は減らない"), Flutes(), 1);

	// 町の中（町 2）で、持ち物の画面（メニュー）から吹くと、メニューを閉じて、別の町（笛を記録し直した町 1）へ飛ぶ。
	SetTowns(1);
	GameMode->UseService(Vault, Message);
	Flow->SetGuildCursor(EvsScreenFlow::VaultFluteRow);
	TestTrue(FString::Printf(TEXT("町 1 の保管所で、笛に記録し直せる（%s）"), *Message), GameMode->ConfirmGuildMenu(Message) && EvsTravel::FluteTown(GetFlags()) == Towns[1]);
	TvlRitual(Vault, EvsScreenFlow::VaultFluteRow, EvsTravel::RitualNotice(false, TvlName(1), TvlName(2)));
	Flow->CloseGuildMenu();
	SetTowns(0);
	TestTrue(TEXT("主人公はまだ町 2 の中にいる"), GameMode->GetCurrentTownId() == Towns[2]);
	Flow->OpenMenu(EEvsMenuTab::Items);
	Party->SetItemCursor(0, 1);
	Message.Reset();
	TestTrue(FString::Printf(TEXT("町の中から、持ち物の画面で笛を吹ける（%s）"), *Message), GameMode->UseSelectedItem(Message));
	TestTrue(TEXT("メニューは閉じて、飛ぶ画面になる"), Flow->GetState().Screen == EEvsScreen::Flying && GameMode->IsFlying());
	Fly(MageUnit);
	TestTrue(TEXT("着くと遊びへ戻り、記録した町 1 の中にいる"), Flow->GetState().Screen == EEvsScreen::Playing && !Flow->IsHoldingGame() && GameMode->GetCurrentTownId() == Towns[1]);

	// 輪は、地上と町では使えず、品も減らない（いまの判定のまま。ダンジョンができてから）。
	SetItems(TEXT("tool_inori_no_wa"), 1);
	Message.Reset();
	TestFalse(TEXT("輪は使えない"), GameMode->UseTravelItem(TEXT("tool_inori_no_wa"), Message));
	TestFalse(TEXT("輪を断る理由が出る"), Message.IsEmpty());
	TestEqual(TEXT("断られた輪は減らない"), Inventory->GetCount(TEXT("tool_inori_no_wa")), 1);

	// フライの登録：保管所で、3 か所まで。同じ町は断る。4 か所目は、どれを消すかを選んで入れ替える。
	// 印を空にしてから、笛の記録（町 1）だけを残す。フライの登録が笛の記録に触れないことを、あとで確かめる。
	{
		TArray<FName> TvlFluteOnly;
		EvsTravel::RecordFlute(TvlFluteOnly, Towns[1]);
		Progress->SetFlags(TvlFluteOnly);
	}
	Flow->CloseGuildMenu();	// 前の保管所の選びが開いたままなら閉じる
	PutLeader(OpenField);
	SetTowns(1);
	TestTrue(FString::Printf(TEXT("保管所を使う（%s）"), *Message), GameMode->UseService(Vault, Message) && Flow->GetState().Screen == EEvsScreen::GuildMenu);
	Flow->SetGuildCursor(EvsScreenFlow::VaultFlyRow);
	TestTrue(FString::Printf(TEXT("町 1 を登録できる（%s）"), *Message), GameMode->ConfirmGuildMenu(Message));
	TestTrue(TEXT("町 1 が登録された"), EvsTravel::FlyTowns(GetFlags()) == TArray<FName>({ Towns[1] }));
	TvlRitual(Vault, EvsScreenFlow::VaultFlyRow, EvsTravel::RitualNotice(true, TvlName(1)));
	Message.Reset();
	TestFalse(TEXT("同じ町は、もう登録してある"), GameMode->ConfirmGuildMenu(Message));
	TestFalse(TEXT("記録が起きなければ、儀式も無い"), GameMode->IsRitualActive());
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	SetTowns(2);
	TestTrue(FString::Printf(TEXT("町 2 を登録できる（%s）"), *Message), GameMode->ConfirmGuildMenu(Message));
	TvlRitual(Vault, EvsScreenFlow::VaultFlyRow, EvsTravel::RitualNotice(true, TvlName(2)));
	SetTowns(3);
	TestTrue(FString::Printf(TEXT("町 3 を登録できる（3 か所目。%s）"), *Message), GameMode->ConfirmGuildMenu(Message));
	TvlRitual(Vault, EvsScreenFlow::VaultFlyRow, EvsTravel::RitualNotice(true, TvlName(3)));
	TestTrue(TEXT("3 か所が登録された"), EvsTravel::FlyTowns(GetFlags()) == TArray<FName>({ Towns[1], Towns[2], Towns[3] }));
	SetTowns(4);
	Message.Reset();
	TestTrue(FString::Printf(TEXT("4 か所目は、どれを消すかの選びが開く（%s）"), *Message), GameMode->ConfirmGuildMenu(Message)
		&& Flow->GetState().Screen == EEvsScreen::GuildMenu && Flow->GetState().GuildPane == EEvsGuildPane::FlyTownReplace && EvsScreenFlow::GuildRowCount(Flow->GetState()) == 3);
	TestTrue(TEXT("選びの間は、まだ入れ替わっていない"), EvsTravel::FlyTowns(GetFlags()) == TArray<FName>({ Towns[1], Towns[2], Towns[3] }));
	TestEqual(TEXT("選びに、登録した 3 つの町が出る"), GameMode->DescribeFlyTowns().Num(), 3);
	Flow->SetGuildCursor(1);	// 町 2 を消す
	Message.Reset();
	TestTrue(FString::Printf(TEXT("町 2 を消して町 4 を登録できる（%s）"), *Message), GameMode->ConfirmGuildMenu(Message));
	TestTrue(TEXT("登録は町 1・3・4 になる"), EvsTravel::FlyTowns(GetFlags()) == TArray<FName>({ Towns[1], Towns[3], Towns[4] }));
	TvlRitual(Vault, EvsScreenFlow::VaultFlyRow, EvsTravel::RitualNotice(true, TvlName(4), TvlName(2)));
	TestTrue(TEXT("次に開いた選びは、保管所の行から"), Flow->GetState().GuildPane == EEvsGuildPane::Root && Flow->GetState().Screen == EEvsScreen::GuildMenu);
	TestTrue(TEXT("笛の記録は、フライの登録の影響を受けない（町 1）"), EvsTravel::FluteTown(GetFlags()) == Towns[1]);
	// 選びをやめても（Esc）、登録は変わらない。
	SetTowns(2);
	GameMode->ConfirmGuildMenu(Message);
	TestTrue(TEXT("町 2 の登録は、また 3 か所が埋まっているので選びが開く"), Flow->GetState().GuildPane == EEvsGuildPane::FlyTownReplace);
	Flow->CloseGuildMenu();
	TestTrue(TEXT("選びをやめると、登録は変わらず、ゲームが動き出す"), EvsTravel::FlyTowns(GetFlags()) == TArray<FName>({ Towns[1], Towns[3], Towns[4] }) && Flow->GetState().Screen == EEvsScreen::Playing && !Flow->IsHoldingGame());
	SetTowns(0);

	// マジックギルドでも、同じように笛の記録とフライの登録ができる（SetTowns の負の値は、その町をギルドの位置へ置く）。
	{
		const TArray<FName> SavedFlags = GetFlags();
		Progress->SetFlags({});
		SetTowns(0);
		TestTrue(FString::Printf(TEXT("ギルドを使うと 4 行の選びが開く（%s）"), *Message), GameMode->UseService(TEXT("guild_a"), Message)
			&& Flow->GetState().Screen == EEvsScreen::GuildMenu && !Flow->GetState().bGuildVault && EvsScreenFlow::GuildRowCount(Flow->GetState()) == 4);
		Flow->SetGuildCursor(EvsScreenFlow::GuildFluteRow);
		Message.Reset();
		TestFalse(TEXT("町の外のギルドでは、笛に記録できない"), GameMode->ConfirmGuildMenu(Message));
		TestFalse(TEXT("理由が出る"), Message.IsEmpty());
		Flow->SetGuildCursor(EvsScreenFlow::GuildFlyRow);
		Message.Reset();
		TestFalse(TEXT("町の外のギルドでは、フライに登録できない"), GameMode->ConfirmGuildMenu(Message));
		TestEqual(TEXT("何も記録・登録されていない"), GetFlags().Num(), 0);
		SetTowns(-3);
		Flow->SetGuildCursor(EvsScreenFlow::GuildFluteRow);
		TestTrue(FString::Printf(TEXT("町 3 にあるギルドで、笛に記録できる（%s）"), *Message), GameMode->ConfirmGuildMenu(Message) && EvsTravel::FluteTown(GetFlags()) == Towns[3]);
		TvlRitual(TEXT("guild_a"), EvsScreenFlow::GuildFluteRow, EvsTravel::RitualNotice(false, TvlName(3)));
		SetTowns(-2);
		TestTrue(TEXT("町 2 にあるギルドで記録し直すと、上書きされる（笛の記録は 1 か所）"), GameMode->ConfirmGuildMenu(Message) && EvsTravel::FluteTown(GetFlags()) == Towns[2]);
		TvlRitual(TEXT("guild_a"), EvsScreenFlow::GuildFlyRow, EvsTravel::RitualNotice(false, TvlName(2), TvlName(3)));
		TestTrue(FString::Printf(TEXT("町 2 をフライに登録できる（%s）"), *Message), GameMode->ConfirmGuildMenu(Message));
		TvlRitual(TEXT("guild_a"), EvsScreenFlow::GuildFlyRow, EvsTravel::RitualNotice(true, TvlName(2)));
		SetTowns(-3);
		TestTrue(TEXT("町 3 を登録できる"), GameMode->ConfirmGuildMenu(Message));
		TvlRitual(TEXT("guild_a"), EvsScreenFlow::GuildFlyRow, EvsTravel::RitualNotice(true, TvlName(3)));
		SetTowns(-1);
		TestTrue(TEXT("町 1 を登録できる（3 か所目）"), GameMode->ConfirmGuildMenu(Message));
		TvlRitual(TEXT("guild_a"), EvsScreenFlow::GuildFlyRow, EvsTravel::RitualNotice(true, TvlName(1)));
		SetTowns(-4);
		TestTrue(TEXT("4 か所目は、どれを消すかの選びが開く"), GameMode->ConfirmGuildMenu(Message) && Flow->GetState().GuildPane == EEvsGuildPane::FlyTownReplace && EvsScreenFlow::GuildRowCount(Flow->GetState()) == 3);
		Flow->SetGuildCursor(0);	// 町 1 を消す
		TestTrue(TEXT("町 1 を消して町 4 を登録できる"), GameMode->ConfirmGuildMenu(Message)
			&& EvsTravel::FlyTowns(GetFlags()) == TArray<FName>({ Towns[2], Towns[3], Towns[4] }));
		TvlRitual(TEXT("guild_a"), EvsScreenFlow::GuildFlyRow, EvsTravel::RitualNotice(true, TvlName(4), TvlName(1)));
		// ギルドの「いきかえらせる」「きろくする」は、これまでどおり働く。
		Flow->SetGuildCursor(EvsScreenFlow::GuildSaveRow);
		TestTrue(TEXT("ギルドの「きろくする」で記録の枠の画面へ移る"), GameMode->ConfirmGuildMenu(Message) && Flow->GetState().Screen == EEvsScreen::SaveSlots);
		Flow->CloseSaveSlots();
		TestTrue(TEXT("閉じると遊びへ戻る"), Flow->GetState().Screen == EEvsScreen::Playing && !Flow->IsHoldingGame());
		Progress->SetFlags(SavedFlags);
		SetTowns(0);
	}

	// フライ（原作の ROM どおり：宝箱の品を拾うと、パーティー全体の印が立ち、誰でも唱えられる。MP は表の 20）。
	// いまの登録は 町 1・3・4（保管所の節で作った）。唱え手は【仮】で、MP がいちばん多い人。試験では、MP を持たせる人を 1 人に絞って確かめる。
	PutLeader(OpenField);
	auto OnlyMp = [Party, Units, GameMode](int32 UnitId, float Value)
	{
		for (const FEvsPartyMember& Member : Party->GetRoster().Members)
		{
			const int32 Other = Member.Protagonist ? Units->GetLeaderUnitId() : GameMode->FindCompanionUnitId(Member.PersonId);
			if (Other != 0)
			{
				Units->SetUnitMp(Other, 0.f);
			}
		}
		Units->SetUnitMp(UnitId, Value);
	};
	TestEqual(TEXT("フライの MP は 20（原作の ROM の MP の表どおり）"), FlySpell->MpCost, 20.f);
	TestFalse(TEXT("拾う前は、全体の印が無い"), EvsTravel::FlyLearned(GetFlags()));
	OnlyMp(MageUnit, MageMaxMp);
	Message.Reset();
	TestFalse(TEXT("拾う前は、フライを唱えられない"), GameMode->CastFly(Message));
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	TestTrue(TEXT("選びの画面は開かず、MP も減らない"), Flow->GetState().Screen == EEvsScreen::Playing && Units->GetUnitMp(MageUnit, Mp, MaxMp) && Mp == MageMaxMp);

	// フライの仮の宝箱 chest_l から拾える。
	AEvsChest* FlyChest = nullptr;
	for (TActorIterator<AEvsChest> It(World); It && !FlyChest; ++It)
	{
		if (It->GetFlagName() == FName(TEXT("chest.chest_l")))
		{
			FlyChest = *It;
		}
	}
	if (TestNotNull(TEXT("フライの仮の宝箱 chest_l がある"), FlyChest))
	{
		TestTrue(TEXT("chest_l には、フライのまきものが 1 つ入っている"), Master->Get().Scenario.Chests.ContainsByPredicate([](const FEvsChestDef& C)
			{ return C.Id == FName(TEXT("chest_l")) && C.Item == FName(TEXT("scroll_fly")) && C.Count == 1; }));
		Message.Reset();
		TestTrue(TEXT("宝箱から拾える"), FlyChest->Interact(nullptr, Message));
		TestFalse(TEXT("結果の文が出る"), Message.IsEmpty());
		TestTrue(TEXT("拾うと、全体の印が立つ"), EvsTravel::FlyLearned(GetFlags()));
		TestEqual(TEXT("フライのまきものが持ち物に入る（持ち物の画面で選ぶと唱える）"), Inventory->GetCount(TEXT("scroll_fly")), 1);
		Message.Reset();
		TestFalse(TEXT("空になった宝箱からは、もう拾えない"), FlyChest->Interact(nullptr, Message));
	}

	// MP が足りなければ断る（MP は減らない）。
	OnlyMp(MageUnit, FlySpell->MpCost - 1.f);
	Message.Reset();
	TestFalse(TEXT("MP が足りなければ唱えられない"), GameMode->CastFly(Message));
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	TestTrue(TEXT("MP は減らず、選びの画面も開かない"), Units->GetUnitMp(MageUnit, Mp, MaxMp) && FMath::IsNearlyEqual(Mp, FlySpell->MpCost - 1.f) && Flow->GetState().Screen == EEvsScreen::Playing);

	// 唱える：行き先の選びが開き、決めると MP が 20 減って飛ぶ。
	OnlyMp(MageUnit, MageMaxMp);
	Message.Reset();
	TestTrue(FString::Printf(TEXT("拾ったあとは、行き先の選びが開く（%s）"), *Message), GameMode->CastFly(Message)
		&& Flow->GetState().Screen == EEvsScreen::GuildMenu && Flow->GetState().GuildPane == EEvsGuildPane::FlyTownCast && EvsScreenFlow::GuildRowCount(Flow->GetState()) == 3 && Flow->IsHoldingGame());
	TestTrue(TEXT("選びの間は、MP は減らず、まだ飛ばない"), Units->GetUnitMp(MageUnit, Mp, MaxMp) && Mp == MageMaxMp && !GameMode->IsFlying());
	Flow->SetGuildCursor(1);	// 登録した町は 町 1・3・4。1 番目は町 3
	Message.Reset();
	TestTrue(FString::Printf(TEXT("行き先を選んで決めると飛び始める（%s）"), *Message), GameMode->ConfirmGuildMenu(Message) && GameMode->IsFlying() && Flow->GetState().Screen == EEvsScreen::Flying);
	TestTrue(TEXT("MP が 20 減る"), Units->GetUnitMp(MageUnit, Mp, MaxMp) && FMath::IsNearlyEqual(Mp, MageMaxMp - 20.f));
	const FTvlFlightLog Log2 = Fly(OtherUnit);
	TestTrue(TEXT("弾道で、上がって頂点を越え、降りる。仲間も一緒"), Log2.Steps >= 3 && Log2.bRiseWithoutMoving && Log2.bReachedCruise && Log2.bCompanionsTogether);
	TestTrue(TEXT("選んだ町 3 の中へ着き、遊びへ戻る"), GameMode->GetCurrentTownId() == Towns[3] && Flow->GetState().Screen == EEvsScreen::Playing && !Flow->IsHoldingGame());
	FVector MageFlown = FVector::ZeroVector;
	FVector OtherFlown = FVector::ZeroVector;
	TestTrue(TEXT("魔導師と仲間も、町 3 の近くへ着く"), Units->GetUnitLocation(MageUnit, MageFlown) && Units->GetUnitLocation(OtherUnit, OtherFlown)
		&& TvlDistCm(MageFlown, FarCenters[3]) < 1000.0 && TvlDistCm(OtherFlown, FarCenters[3]) < 1000.0);

	// 魔導師でなくても（職の制限は無い）、MP がある人なら唱えられる。持ち物の画面（メニュー）で「フライのまきもの」を選ぶと、メニューを閉じて行き先の選びが開く。
	OnlyMp(OtherUnit, OtherMaxMp);
	SetItems(TEXT("scroll_fly"), 1);
	Flow->OpenMenu(EEvsMenuTab::Items);
	Party->SetItemCursor(0, 1);
	Message.Reset();
	TestTrue(FString::Printf(TEXT("持ち物の画面でフライのまきものを選ぶと、行き先の選びが開く（%s）"), *Message), GameMode->UseSelectedItem(Message)
		&& Flow->GetState().Screen == EEvsScreen::GuildMenu && Flow->GetState().GuildPane == EEvsGuildPane::FlyTownCast);
	TestEqual(TEXT("フライのまきものは使っても減らない"), Inventory->GetCount(TEXT("scroll_fly")), 1);
	// いまいる町（町 3）を選ぶと断る。選びは開いたまま、MP は減らない。
	Flow->SetGuildCursor(1);
	Message.Reset();
	TestFalse(TEXT("いまいる町は選べない"), GameMode->ConfirmGuildMenu(Message));
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	TestTrue(TEXT("選びは開いたまま、MP は減らず、飛ばない"), Flow->GetState().Screen == EEvsScreen::GuildMenu && Units->GetUnitMp(OtherUnit, Mp, MaxMp) && Mp == OtherMaxMp && !GameMode->IsFlying());
	Flow->SetGuildCursor(0);	// 町 1
	Message.Reset();
	TestTrue(FString::Printf(TEXT("町 1 を選ぶと飛ぶ（%s）"), *Message), GameMode->ConfirmGuildMenu(Message) && GameMode->IsFlying());
	TestTrue(TEXT("唱えたのは MP を持つ人（神官）で、MP が 20 減る。魔導師の MP は変わらない"), Units->GetUnitMp(OtherUnit, Mp, MaxMp) && FMath::IsNearlyEqual(Mp, OtherMaxMp - 20.f)
		&& Units->GetUnitMp(MageUnit, Mp, MaxMp) && Mp == 0.f);
	Fly(OtherUnit);
	TestTrue(TEXT("町 1 の中へ着く"), GameMode->GetCurrentTownId() == Towns[1] && Flow->GetState().Screen == EEvsScreen::Playing);

	// やめる（Esc）と、MP は減らずゲームが動き出す。
	GameMode->CastFly(Message);
	Units->GetUnitMp(OtherUnit, Mp, MaxMp);
	const float MpBeforeCancel = Mp;
	Flow->CloseGuildMenu();
	TestTrue(TEXT("選びをやめると、MP は減らず、ゲームが動き出す"), Units->GetUnitMp(OtherUnit, Mp, MaxMp) && Mp == MpBeforeCancel && Flow->GetState().Screen == EEvsScreen::Playing && !Flow->IsHoldingGame());

	// 戦闘中は唱えられない（原作の ROM では、戦闘で唱える魔法の効き目の表にフライが無い。推定）。MP は減らない。
	{
		int32 GruntIndex = INDEX_NONE;
		Master->Get().FindUnitType(TEXT("enemy_grunt"), &GruntIndex);
		FEvsUnitSpawnParams Enemy;
		Enemy.Team = EEvsTeam::Enemy;
		Enemy.TypeIndex = GruntIndex;
		Enemy.Location = Units->GetLeaderLocation() + FVector(300.0, 0.0, 0.0);
		Enemy.MaxHp = 100000.f;
		const int32 EnemyId = Units->SpawnUnit(Enemy);
		Wrapper.TickTestWorld(1.f);
		if (TestTrue(TEXT("敵が近くにいて、戦闘になっている"), Battle && Battle->IsInBattle()))
		{
			Message.Reset();
			TestFalse(TEXT("戦闘中は、フライを唱えられない"), GameMode->CastFly(Message));
			TestFalse(TEXT("理由が出る"), Message.IsEmpty());
			TestTrue(TEXT("選びの画面は開かず、MP も減らない"), Flow->GetState().Screen == EEvsScreen::Playing && Units->GetUnitMp(OtherUnit, Mp, MaxMp) && Mp == MpBeforeCancel);
		}
		Units->DespawnUnit(EnemyId);
		Wrapper.TickTestWorld(20.f);
	}

	// 保存：笛の記録とフライの登録は、保存と読み込みの往復で残る（進行の印に載る。保存の形は変わらない）。
	// 古い保存（この印が無い）は、空として読める。
	{
		TArray<FName> WithFlute = GetFlags();
		EvsTravel::RecordFlute(WithFlute, Towns[1]);
		Progress->SetFlags(WithFlute);
	}
	const TArray<FName> FluteBefore = { EvsTravel::FluteTown(GetFlags()) };
	const TArray<FName> FlyBefore = EvsTravel::FlyTowns(GetFlags());
	FString SaveMessage;
	if (TestTrue(TEXT("記録の枠 1 へ保存できる"), GameMode->SaveToSlotIndex(0, SaveMessage)))
	{
		Progress->SetFlags({});
		TestTrue(TEXT("印を空にすると、笛にもフライにも町が無い"), EvsTravel::FluteTown(GetFlags()).IsNone() && EvsTravel::FlyTowns(GetFlags()).Num() == 0);
		TestFalse(TEXT("印を空にすると、フライも手に入れていない"), EvsTravel::FlyLearned(GetFlags()));
		TestTrue(TEXT("読み込める"), GameMode->LoadFromSlotIndex(0, SaveMessage));
		TestTrue(TEXT("読み込むと、笛の記録が戻る"), FluteBefore[0] == Towns[1] && EvsTravel::FluteTown(GetFlags()) == FluteBefore[0]);
		TestTrue(TEXT("読み込むと、フライの登録が戻る（町 1・3・4）"), FlyBefore.Num() == 3 && EvsTravel::FlyTowns(GetFlags()) == FlyBefore);
		TestTrue(TEXT("読み込むと、フライを手に入れた全体の印も戻る"), EvsTravel::FlyLearned(GetFlags()));
	}
	Progress->SetFlags({});
	if (TestTrue(TEXT("記録の枠 2 へ、町の印の無い状態を保存できる（古い保存の代わり）"), GameMode->SaveToSlotIndex(1, SaveMessage)))
	{
		TArray<FName> WithTowns;
		EvsTravel::RecordFlute(WithTowns, Towns[2]);
		EvsTravel::RegisterFly(WithTowns, Towns[2]);
		Progress->SetFlags(WithTowns);
		TestTrue(TEXT("読み込める"), GameMode->LoadFromSlotIndex(1, SaveMessage));
		TestTrue(TEXT("町の印が無い保存を読むと、笛にもフライにも町は無く、フライも手に入れていない（空として読める）"), EvsTravel::FluteTown(GetFlags()).IsNone() && EvsTravel::FlyTowns(GetFlags()).Num() == 0 && !EvsTravel::FlyLearned(GetFlags()));
	}

	TvlDeleteTestSlots();
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
