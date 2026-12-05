// 笛とフライで、行ったことのある町へ飛ぶ受入の試験（DEC-229 の (4)。利用者の決定 2026-12-06：地上と町の分だけつなぐ）。
// 確かめるのは外から見える結果だけ：町の記録（進行の印）、持ち物の数、主人公と仲間の位置、MP、断るときの理由、保存と読み込みの往復。
// 輪とステップは、ダンジョンができてから（いまの判定のまま）。ここでは確かめない（Evs.Game.Rules.TravelPlace が判定を確かめる）。
// 行き先の選び方は【仮】：いま町の外なら「最後に入った町」、最後に入った町の中なら「その前に入った町」。
// 注意：まとめ読み込みで名前がぶつからないよう、補助の名前には Tvl の頭を付ける。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "HAL/FileManager.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsUnitSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags TvlFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 町 A・B と、どちらの町でもない所（m。世界の座標）。
	const FName TvlTownA(TEXT("town_a"));
	const FName TvlTownB(TEXT("town_b"));
	const FVector2D TvlCenterA(3000.0, 0.0);
	const FVector2D TvlCenterB(-3000.0, 0.0);
	const FVector2D TvlOpenField(0.0, 3000.0);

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

// 町の記録と行き先の選び方、フライを唱えられる条件（ワールドなし）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTvlRulesTest, "Evs.Game.Travel.Acceptance.Rules", TvlFlags)
bool FEvsTvlRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsTravel;
	const FName A(TEXT("town_a"));
	const FName B(TEXT("town_b"));
	const FName C(TEXT("town_c"));

	// 町を探す：円の中なら、その町の番号。重なるときは中心が近い町。半径 0 は町にならない。
	TArray<FTownSite> Sites;
	Sites.Add({ A, TEXT("あ"), FVector2D(0.0, 0.0), 100.0 });
	Sites.Add({ B, TEXT("い"), FVector2D(150.0, 0.0), 100.0 });
	Sites.Add({ C, TEXT("う"), FVector2D(1000.0, 0.0), 0.0 });
	TestEqual(TEXT("A の円の中は A"), FindTownAt(FVector2D(-50.0, 0.0), Sites), 0);
	TestEqual(TEXT("円が重なるときは、中心が近い町（B 寄り）"), FindTownAt(FVector2D(100.0, 0.0), Sites), 1);
	TestEqual(TEXT("どの円の外なら町ではない"), FindTownAt(FVector2D(0.0, 500.0), Sites), INDEX_NONE);
	TestEqual(TEXT("半径 0 の町は数えない"), FindTownAt(FVector2D(1000.0, 0.0), Sites), INDEX_NONE);
	TestEqual(TEXT("町が無ければ町ではない"), FindTownAt(FVector2D::ZeroVector, TArray<FTownSite>()), INDEX_NONE);

	// 記録：初めての町だけ true。「最後」と「その前」が入れ替わる。
	TArray<FName> Flags;
	TestTrue(TEXT("何も記録が無ければ、行き先は無い"), PickDestination(Flags, NAME_None).IsNone());
	TestFalse(TEXT("町の ID が空なら記録しない"), RecordVisit(Flags, NAME_None));
	TestEqual(TEXT("空の ID は印を増やさない"), Flags.Num(), 0);
	TestTrue(TEXT("A に初めて入ると true"), RecordVisit(Flags, A));
	TestTrue(TEXT("A に行ったことがある"), HasVisited(Flags, A));
	TestFalse(TEXT("B にはまだ行っていない"), HasVisited(Flags, B));
	const int32 AfterFirst = Flags.Num();
	TestFalse(TEXT("A に入り直しても false（初めてではない）"), RecordVisit(Flags, A));
	TestEqual(TEXT("入り直しても印は増えない"), Flags.Num(), AfterFirst);
	TestTrue(TEXT("町の外から: 最後に入った町（A）へ"), PickDestination(Flags, NAME_None) == A);
	TestTrue(TEXT("A の中にいて A しか知らなければ、行き先は無い"), PickDestination(Flags, A).IsNone());
	TestTrue(TEXT("B に初めて入ると true"), RecordVisit(Flags, B));
	TestTrue(TEXT("町の外から: 最後に入った町（B）へ"), PickDestination(Flags, NAME_None) == B);
	TestTrue(TEXT("B の中から: その前の町（A）へ"), PickDestination(Flags, B) == A);
	TestTrue(TEXT("A の中から: 最後の町（B）へ"), PickDestination(Flags, A) == B);
	TestFalse(TEXT("A へ戻っても false（もう行ったことがある）"), RecordVisit(Flags, A));
	TestTrue(TEXT("A へ戻ると、最後は A"), PickDestination(Flags, NAME_None) == A);
	TestTrue(TEXT("A の中から: その前の町（B）へ"), PickDestination(Flags, A) == B);
	TestTrue(TEXT("C に初めて入ると true"), RecordVisit(Flags, C));
	TestTrue(TEXT("C の中から: その前の町（A）へ（記録は最後と、その前の 2 つだけ）"), PickDestination(Flags, C) == A);
	TestTrue(TEXT("町の印は、町ごとの行ったことのある印と、最後・その前の印だけ（3 + 1 + 1 = 5 個）"), Flags.Num() == 5);

	// フライを唱えられる条件：同行中・覚えている・使える場所・MP の順に断る。
	FEvsUnitTypeDef Type;
	Type.Id = TEXT("mage");
	FEvsPartyMember Caster;
	Caster.Name = TEXT("ゼナ");
	Caster.UnitType = Type.Id;
	FEvsSpellDef Spell;
	Spell.Id = TEXT("fly");
	Spell.Travel = TEXT("Fly");
	Spell.MpCost = 20.f;
	FString Error;
	TestFalse(TEXT("覚えていなければ唱えられない"), CanCastFly(Caster, &Type, Spell, 100.f, EEvsPlaceKind::Overworld, Error));
	TestFalse(TEXT("断りの理由が出る"), Error.IsEmpty());
	Caster.LearnedSpells.Add(Spell.Id);
	TestTrue(TEXT("覚えていて MP があり地上なら唱えられる"), CanCastFly(Caster, &Type, Spell, 20.f, EEvsPlaceKind::Overworld, Error));
	TestTrue(TEXT("町でも唱えられる"), CanCastFly(Caster, &Type, Spell, 20.f, EEvsPlaceKind::Town, Error));
	Error.Reset();
	TestFalse(TEXT("MP が足りなければ唱えられない"), CanCastFly(Caster, &Type, Spell, 19.f, EEvsPlaceKind::Overworld, Error));
	TestFalse(TEXT("MP 不足の理由が出る"), Error.IsEmpty());
	Error.Reset();
	TestFalse(TEXT("ダンジョンの中では唱えられない"), CanCastFly(Caster, &Type, Spell, 100.f, EEvsPlaceKind::Dungeon, Error));
	TestFalse(TEXT("場所の理由が出る"), Error.IsEmpty());
	TestFalse(TEXT("海の上では唱えられない"), CanCastFly(Caster, &Type, Spell, 100.f, EEvsPlaceKind::Sea, Error));
	Caster.State = EEvsMemberState::Down;
	TestFalse(TEXT("戦闘不能の人は唱えられない"), CanCastFly(Caster, &Type, Spell, 100.f, EEvsPlaceKind::Overworld, Error));
	Caster.State = EEvsMemberState::Active;
	Spell.Travel = NAME_None;
	TestFalse(TEXT("移動の魔法でなければ、フライとして唱えられない"), CanCastFly(Caster, &Type, Spell, 100.f, EEvsPlaceKind::Overworld, Error));
	return true;
}

// 町に入ると記録され、笛とフライで行ったことのある町へ、仲間も一緒に飛ぶ（ワールドあり）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsTvlWorldFlowTest, "Evs.Game.Travel.Acceptance.WorldFlow", TvlFlags)
bool FEvsTvlWorldFlowTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), Wrapper.BeginPlayInTestWorld()))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UGameInstance* GameInstance = World->GetGameInstance();
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsMasterDataSubsystem* Master = GameInstance ? GameInstance->GetSubsystem<UEvsMasterDataSubsystem>() : nullptr;
	UEvsInventorySubsystem* Inventory = GameInstance ? GameInstance->GetSubsystem<UEvsInventorySubsystem>() : nullptr;
	UEvsPartySubsystem* Party = GameInstance ? GameInstance->GetSubsystem<UEvsPartySubsystem>() : nullptr;
	UEvsProgressSubsystem* Progress = GameInstance ? GameInstance->GetSubsystem<UEvsProgressSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("進行役"), GameMode) || !TestNotNull(TEXT("人物の表"), Units) || !TestNotNull(TEXT("マスターデータ"), Master)
		|| !TestNotNull(TEXT("持ち物"), Inventory) || !TestNotNull(TEXT("名簿"), Party) || !TestNotNull(TEXT("進行"), Progress))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	TvlDeleteTestSlots();

	auto GetFlags = [Progress]() { TArray<FName> Flags; Progress->GetFlags(Flags); return Flags; };
	auto PutLeader = [Units](const FVector2D& PosM) { Units->SetLeaderLocation(FVector(PosM.X * 100.0, PosM.Y * 100.0, Units->GetLeaderLocation().Z)); };
	auto SetOnlyFlute = [Inventory](int32 Num)
	{
		FEvsInventoryState Next;
		Next.Items.Add(TEXT("tool_kaze_no_fue"), Num);
		Inventory->SetState(Next);
	};
	auto Flutes = [Inventory]() { return Inventory->GetCount(TEXT("tool_kaze_no_fue")); };

	// 魔導師（MP を持つ仲間）と、魔導師でない同行中の仲間。
	const FEvsPartyMember* MageMember = Party->GetRoster().Members.FindByPredicate([Master](const FEvsPartyMember& M)
	{
		const FEvsUnitTypeDef* T = Master->Get().FindUnitType(M.UnitType);
		return T && T->Job == EEvsJob::Mage && !M.Protagonist;
	});
	const int32 MagePerson = MageMember ? MageMember->PersonId : 0;
	const int32 MageUnit = MagePerson != 0 ? GameMode->FindCompanionUnitId(MagePerson) : 0;
	const FEvsPartyMember* OtherMember = Party->GetRoster().Members.FindByPredicate([Master, MagePerson, GameMode](const FEvsPartyMember& M)
	{
		const FEvsUnitTypeDef* T = Master->Get().FindUnitType(M.UnitType);
		return !M.Protagonist && M.PersonId != MagePerson && T && T->Job != EEvsJob::Mage && GameMode->FindCompanionUnitId(M.PersonId) != 0;
	});
	const int32 OtherPerson = OtherMember ? OtherMember->PersonId : 0;
	float Mp = 0.f;
	float MaxMp = 0.f;
	if (!TestTrue(TEXT("魔導師が同行して MP を持つ"), MageUnit != 0 && Units->GetUnitMp(MageUnit, Mp, MaxMp) && MaxMp > 0.f) || !TestTrue(TEXT("魔導師でない仲間もいる"), OtherPerson != 0))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}

	// フライは魔法の定義にあるが、戦闘の魔法の枠にも行動の選び肢にも入らない。
	const FEvsSpellDef* FlySpell = Master->Get().FindSpell(TEXT("fly"));
	TestTrue(TEXT("フライの定義がある（移動の魔法・MP が要る）"), FlySpell && FlySpell->Travel == FName(TEXT("Fly")) && FlySpell->MpCost > 0.f);
	if (FlySpell)
	{
		FEvsPartyMember Learner = *MageMember;
		Learner.LearnedSpells.AddUnique(FlySpell->Id);
		const FEvsUnitTypeDef* MageType = Master->Get().FindUnitType(Learner.UnitType);
		int32 MageTypeIndex = INDEX_NONE;
		Master->Get().FindUnitType(Learner.UnitType, &MageTypeIndex);
		const FEvsUnitSpawnParams Params = EvsGameplay::MakeMemberSpawnParams(*MageType, MageTypeIndex, Learner, INDEX_NONE, Master->Get().Items, Master->Get().Spells, Master->Get().Growth);
		TestFalse(TEXT("フライを覚えても、戦闘の魔法の枠には入らない"), Params.Spells.ContainsByPredicate([](const FEvsSpellSlot& S) { return S.Id == FName(TEXT("fly")); }));
		const FEvsBehaviorEditTypes EditTypes = EvsBehaviorEdit::MakeTypes(Master->Get().UnitTypes, &Master->Get().Spells);
		TestFalse(TEXT("行動プログラムの魔法の選び肢にも入らない"), EditTypes.Spells.Contains(FlySpell->Id));
	}

	GameMode->SetTravelTowns({
		{ TvlTownA, TEXT("あの町"), TvlCenterA, 50.0 },
		{ TvlTownB, TEXT("いの町"), TvlCenterB, 50.0 },
	});
	Progress->SetFlags({});
	FString Message;

	// (a) 町の外にいるうちは記録されない。町の円に入ると記録される。
	PutLeader(TvlOpenField);
	GameMode->UpdateTownVisit();
	TestTrue(TEXT("町の外では、地上"), GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Overworld && GameMode->GetCurrentTownId().IsNone());
	TestEqual(TEXT("町の外では何も記録されない"), GetFlags().Num(), 0);

	// (c) 行ったことのある町が無いときは、笛は減らず理由が出て、動かない。
	SetOnlyFlute(1);
	TestFalse(TEXT("行ったことのある町が無ければ、笛を吹けない"), GameMode->UseTravelItem(TEXT("tool_kaze_no_fue"), Message));
	TestFalse(TEXT("理由が出る"), Message.IsEmpty());
	TestEqual(TEXT("断られた笛は減らない"), Flutes(), 1);
	TestTrue(TEXT("動いていない"), FMath::IsNearlyEqual(TvlDistCm(Units->GetLeaderLocation(), TvlOpenField), 0.0, 1.0));
	Message.Reset();
	TestFalse(TEXT("持ち物の画面から使っても同じ"), (Party->SetItemCursor(0, 1), GameMode->UseSelectedItem(Message)));
	TestEqual(TEXT("持ち物の画面から断られても笛は減らない"), Flutes(), 1);
	FString FlyMessage;
	if (FlySpell)
	{
		FEvsPartyRoster Roster = Party->GetRoster();
		for (FEvsPartyMember& Member : Roster.Members)
		{
			if (Member.PersonId == MagePerson)
			{
				Member.LearnedSpells.AddUnique(FlySpell->Id);
			}
		}
		Party->SetRoster(Roster);
		Units->SetUnitMp(MageUnit, MaxMp);
		TestFalse(TEXT("(d) 行ったことのある町が無ければ、フライも唱えられない"), GameMode->CastFly(MagePerson, FlyMessage));
		TestFalse(TEXT("(d) 理由が出る"), FlyMessage.IsEmpty());
		TestTrue(TEXT("(d) 断られたフライは MP を減らさない"), Units->GetUnitMp(MageUnit, Mp, MaxMp) && FMath::IsNearlyEqual(Mp, MaxMp));
	}

	PutLeader(TvlCenterA + FVector2D(10.0, 0.0));
	GameMode->UpdateTownVisit();
	TestTrue(TEXT("(a) 町 A に入ると、町の中になる"), GameMode->GetCurrentPlaceKind() == EEvsPlaceKind::Town && GameMode->GetCurrentTownId() == TvlTownA);
	TestTrue(TEXT("(a) 町 A に行ったことが記録される"), EvsTravel::HasVisited(GetFlags(), TvlTownA) && !EvsTravel::HasVisited(GetFlags(), TvlTownB));
	const TArray<FName> AfterA = GetFlags();
	GameMode->UpdateTownVisit();
	TestTrue(TEXT("(a) 同じ町の中に居続けても、記録は変わらない"), GetFlags() == AfterA);
	Message.Reset();
	TestFalse(TEXT("(c) 町 A の中で、A しか知らなければ笛で行く町が無い"), GameMode->UseTravelItem(TEXT("tool_kaze_no_fue"), Message));
	TestFalse(TEXT("(c) 理由が出る"), Message.IsEmpty());
	TestEqual(TEXT("(c) 笛は減らない"), Flutes(), 1);

	PutLeader(TvlCenterB);
	GameMode->UpdateTownVisit();
	TestTrue(TEXT("(a) 町 B に入ると記録される"), GameMode->GetCurrentTownId() == TvlTownB && EvsTravel::HasVisited(GetFlags(), TvlTownB) && EvsTravel::HasVisited(GetFlags(), TvlTownA));

	// (b)(e) 地上で笛を吹くと、最後に入った町 B へ、仲間も一緒に飛ぶ。笛は 1 つ減る。
	PutLeader(TvlOpenField);
	FVector MageBefore = FVector::ZeroVector;
	FVector OtherBefore = FVector::ZeroVector;
	const int32 OtherUnit = GameMode->FindCompanionUnitId(OtherPerson);
	Units->GetUnitLocation(MageUnit, MageBefore);
	Units->GetUnitLocation(OtherUnit, OtherBefore);
	TestTrue(TEXT("仲間は町 B から遠い所にいる"), TvlDistCm(MageBefore, TvlCenterB) > 100000.0 && TvlDistCm(OtherBefore, TvlCenterB) > 100000.0);
	Message.Reset();
	TestTrue(FString::Printf(TEXT("(b) 地上で笛を吹ける（%s）"), *Message), GameMode->UseTravelItem(TEXT("tool_kaze_no_fue"), Message));
	TestFalse(TEXT("(b) 結果の文が出る"), Message.IsEmpty());
	TestEqual(TEXT("(b) 笛が 1 つ減る"), Flutes(), 0);
	TestTrue(TEXT("(b) 主人公が最後に入った町 B の中へ移る"), GameMode->GetCurrentTownId() == TvlTownB && TvlDistCm(Units->GetLeaderLocation(), TvlCenterB) < 5000.0);
	FVector MageAfter = FVector::ZeroVector;
	FVector OtherAfter = FVector::ZeroVector;
	TestTrue(TEXT("(e) 仲間の位置を読める"), Units->GetUnitLocation(MageUnit, MageAfter) && Units->GetUnitLocation(OtherUnit, OtherAfter));
	TestTrue(TEXT("(e) 仲間も一緒に、町 B の近くへ移る"), TvlDistCm(MageAfter, TvlCenterB) < 1000.0 && TvlDistCm(OtherAfter, TvlCenterB) < 1000.0);
	TestFalse(TEXT("(e) 仲間は 1 か所に重ならない"), FVector::DistSquared2D(MageAfter, OtherAfter) < 1.0);
	Message.Reset();
	TestFalse(TEXT("(c) 笛が無ければ吹けない"), GameMode->UseTravelItem(TEXT("tool_kaze_no_fue"), Message));
	TestFalse(TEXT("(c) 理由が出る"), Message.IsEmpty());

	// 町の中から、持ち物の画面で笛を使うと、その前の町 A へ。
	SetOnlyFlute(2);
	Message.Reset();
	TestTrue(FString::Printf(TEXT("町の中でも、持ち物の画面から笛を吹ける（%s）"), *Message), (Party->SetItemCursor(0, 1), GameMode->UseSelectedItem(Message)));
	TestEqual(TEXT("笛が 1 つ減る"), Flutes(), 1);
	TestTrue(TEXT("B の中からは、その前の町 A へ飛ぶ"), GameMode->GetCurrentTownId() == TvlTownA);

	// 輪は、地上と町では使えず、品も減らない（いまの判定のまま。ダンジョンができてから）。
	{
		FEvsInventoryState Ring;
		Ring.Items.Add(TEXT("tool_inori_no_wa"), 1);
		Inventory->SetState(Ring);
		Message.Reset();
		TestFalse(TEXT("輪は町の中で使えない"), GameMode->UseTravelItem(TEXT("tool_inori_no_wa"), Message));
		TestFalse(TEXT("輪を断る理由が出る"), Message.IsEmpty());
		TestEqual(TEXT("断られた輪は減らない"), Inventory->GetCount(TEXT("tool_inori_no_wa")), 1);
	}

	// (d) フライ：覚えている魔導師が唱えると、同じように飛び、MP が減る。断るときは MP が減らない。
	if (FlySpell)
	{
		PutLeader(TvlOpenField);
		Units->SetUnitMp(MageUnit, MaxMp);
		const FVector2D LeaderBeforeM(Units->GetLeaderLocation().X * 0.01, Units->GetLeaderLocation().Y * 0.01);

		FlyMessage.Reset();
		TestFalse(TEXT("(d) フライを覚えていない仲間は唱えられない"), GameMode->CastFly(OtherPerson, FlyMessage));
		TestFalse(TEXT("(d) 理由が出る"), FlyMessage.IsEmpty());
		TestTrue(TEXT("(d) 動いていない"), GameMode->GetCurrentTownId().IsNone() && FMath::IsNearlyEqual(TvlDistCm(Units->GetLeaderLocation(), LeaderBeforeM), 0.0, 1.0));

		Units->SetUnitMp(MageUnit, FlySpell->MpCost - 1.f);
		FlyMessage.Reset();
		TestFalse(TEXT("(d) MP が足りなければ唱えられない"), GameMode->CastFly(MagePerson, FlyMessage));
		TestFalse(TEXT("(d) 理由が出る"), FlyMessage.IsEmpty());
		TestTrue(TEXT("(d) MP は減らず、動かない"), Units->GetUnitMp(MageUnit, Mp, MaxMp) && FMath::IsNearlyEqual(Mp, FlySpell->MpCost - 1.f) && GameMode->GetCurrentTownId().IsNone());

		Units->SetUnitMp(MageUnit, MaxMp);
		FlyMessage.Reset();
		TestFalse(TEXT("(d) 存在しない人は唱えられない"), GameMode->CastFly(999999, FlyMessage));

		FlyMessage.Reset();
		TestTrue(FString::Printf(TEXT("(d) 覚えていて MP があれば唱えられる（%s）"), *FlyMessage), GameMode->CastFly(MagePerson, FlyMessage));
		TestFalse(TEXT("(d) 結果の文が出る"), FlyMessage.IsEmpty());
		TestTrue(TEXT("(d) MP が、フライの分だけ減る"), Units->GetUnitMp(MageUnit, Mp, MaxMp) && FMath::IsNearlyEqual(Mp, MaxMp - FlySpell->MpCost));
		TestTrue(TEXT("(d) 最後に入った町 A の中へ移る"), GameMode->GetCurrentTownId() == TvlTownA);
		FVector OtherFlown = FVector::ZeroVector;
		TestTrue(TEXT("(d)(e) 仲間も一緒に町 A の近くへ移る"), Units->GetUnitLocation(OtherUnit, OtherFlown) && TvlDistCm(OtherFlown, TvlCenterA) < 1000.0);

		// 行ったことのある町が無くなれば（記録を空に）、もう飛べず、MP も減らない。
		PutLeader(TvlOpenField);
		Progress->SetFlags({});
		Units->SetUnitMp(MageUnit, MaxMp);
		FlyMessage.Reset();
		TestFalse(TEXT("(d) 行ったことのある町が無ければ、フライは唱えられない"), GameMode->CastFly(MagePerson, FlyMessage));
		TestTrue(TEXT("(d) MP は減らない"), Units->GetUnitMp(MageUnit, Mp, MaxMp) && FMath::IsNearlyEqual(Mp, MaxMp));
	}

	// 保存：町の記録は保存と読み込みの往復で残る（保存の形は変えていない。進行の印として保存される）。
	PutLeader(TvlCenterA);
	GameMode->UpdateTownVisit();
	PutLeader(TvlCenterB);
	GameMode->UpdateTownVisit();
	FString SaveMessage;
	if (TestTrue(TEXT("記録の枠へ保存できる"), GameMode->SaveToSlotIndex(0, SaveMessage)))
	{
		Progress->SetFlags({});
		TestTrue(TEXT("印を空にすると、行き先は無い"), EvsTravel::PickDestination(GetFlags(), NAME_None).IsNone());
		TestTrue(TEXT("読み込める"), GameMode->LoadFromSlotIndex(0, SaveMessage));
		TestTrue(TEXT("読み込むと、行ったことのある町が戻る"), EvsTravel::HasVisited(GetFlags(), TvlTownA) && EvsTravel::HasVisited(GetFlags(), TvlTownB));
		TestTrue(TEXT("最後に入った町も戻る（町の外からは B へ）"), EvsTravel::PickDestination(GetFlags(), NAME_None) == TvlTownB);
		TestTrue(TEXT("その前の町も戻る（B の中からは A へ）"), EvsTravel::PickDestination(GetFlags(), TvlTownB) == TvlTownA);
	}

	TvlDeleteTestSlots();
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
