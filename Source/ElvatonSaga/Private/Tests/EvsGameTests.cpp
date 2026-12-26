#include "Misc/AutomationTest.h"
#include "HAL/PlatformFileManager.h"
#include "Tests/AutomationCommon.h"
#include "EvsTestParty.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "JsonObjectConverter.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "EvsGameRules.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsBattleSubsystem.h"
#include "EvsUnitSubsystem.h"
#include "EvsMonsterTraits.h"
#include "EvsGroundSubsystem.h"
#include "EvsScreenFlowSubsystem.h"
#include "EvsWorldTimeSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsGameTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsPersonDef MakePerson(int32 Id, const TCHAR* Name, bool bProtagonist)
	{
		FEvsPersonDef Person;
		Person.PersonId = Id;
		Person.Name = Name;
		Person.UnitType = TEXT("hero");
		Person.Protagonist = bProtagonist;
		return Person;
	}
}

// ---------------- 決まりごと（ワールドなし）----------------

// コントローラーとマウスの振り分け（DEC-222）：同じボタンが、遊んでいる間と画面とで働きを変える。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePadInputTest, "Evs.Game.Rules.PadInput", EvsGameTestFlags)
bool FEvsGamePadInputTest::RunTest(const FString& Parameters)
{
	using namespace EvsPadInput;
	auto Eq = [this](const TCHAR* What, EPadAct Actual, EPadAct Expected) { TestTrue(What, Actual == Expected); };
	// A：遊んでいる間はたまを投げる（まだ何も起きない）。画面では決める。
	Eq(TEXT("遊んでいる間の A はたまを投げる"), ResolveA(true), EPadAct::ThrowBall);
	Eq(TEXT("画面の A は決める"), ResolveA(false), EPadAct::Confirm);
	// B と右クリック：遊んでいる間はメニューを開く。画面と戦闘のコマンドの窓では戻る。
	Eq(TEXT("遊んでいる間の B はメニューを開く"), ResolveB(true), EPadAct::OpenMenu);
	Eq(TEXT("画面の B は戻る"), ResolveB(false), EPadAct::Back);
	Eq(TEXT("号令が出ている間の B は、号令の取り消し"), ResolveB(true, true), EPadAct::OrderClear);
	Eq(TEXT("画面の B は、号令が出ていても戻る"), ResolveB(false, true), EPadAct::Back);
	// 「行動」の画面のボタン（DEC-379(7)）。
	using EEdit = EBehaviorPadAct;
	TestTrue(TEXT("行動の画面：Y 足す・LT もしを足す・X 消す・RB 入れる・LB 出す・R3 魔法の切り替え"),
		ResolveBehaviorKey(EKeys::Gamepad_FaceButton_Top) == EEdit::Add && ResolveBehaviorKey(EKeys::Gamepad_LeftTrigger) == EEdit::AddIf
		&& ResolveBehaviorKey(EKeys::Gamepad_FaceButton_Left) == EEdit::Remove && ResolveBehaviorKey(EKeys::Gamepad_RightShoulder) == EEdit::Indent
		&& ResolveBehaviorKey(EKeys::Gamepad_LeftShoulder) == EEdit::Outdent && ResolveBehaviorKey(EKeys::Gamepad_RightThumbstick) == EEdit::CycleCondition);
	TestTrue(TEXT("RT・A・B は、行動の画面でも変えない"), ResolveBehaviorKey(EKeys::Gamepad_RightTrigger) == EEdit::None
		&& ResolveBehaviorKey(EKeys::Gamepad_FaceButton_Bottom) == EEdit::None && ResolveBehaviorKey(EKeys::Gamepad_FaceButton_Right) == EEdit::None);
	// 十字キー：遊んでいる間は左・上・右が号令。下は何もしない。
	Eq(TEXT("十字キーの左は追従"), ResolveDir(EPadDir::Left, false, true, false), EPadAct::OrderFollow);
	Eq(TEXT("十字キーの上は攻撃"), ResolveDir(EPadDir::Up, false, true, false), EPadAct::OrderAttack);
	Eq(TEXT("十字キーの右は待機"), ResolveDir(EPadDir::Right, false, true, false), EPadAct::OrderHold);
	Eq(TEXT("十字キーの下は何もしない"), ResolveDir(EPadDir::Down, false, true, false), EPadAct::None);
	// 左スティックの上下左右：遊んでいる間は何もしない（歩くのに使う）。
	for (const EPadDir Dir : { EPadDir::Up, EPadDir::Down, EPadDir::Left, EPadDir::Right })
	{
		Eq(TEXT("遊んでいる間のスティックの上下左右は何もしない"), ResolveDir(Dir, true, true, false), EPadAct::None);
	}
	// 画面：十字キーとスティックで選ぶ。上下は選ぶ、左右は項目を移す。
	for (const bool bStick : { false, true })
	{
		Eq(TEXT("画面の上は上へ選ぶ"), ResolveDir(EPadDir::Up, bStick, false, false), EPadAct::CursorUp);
		Eq(TEXT("画面の下は下へ選ぶ"), ResolveDir(EPadDir::Down, bStick, false, false), EPadAct::CursorDown);
		Eq(TEXT("画面の左は前の項目"), ResolveDir(EPadDir::Left, bStick, false, false), EPadAct::TabPrev);
		Eq(TEXT("画面の右は次の項目"), ResolveDir(EPadDir::Right, bStick, false, false), EPadAct::TabNext);
		// 戦闘のコマンドの窓：上下で選ぶ。左右は何もしない。号令にはならない。
		Eq(TEXT("窓の上は上へ選ぶ"), ResolveDir(EPadDir::Up, bStick, false, true), EPadAct::CursorUp);
		Eq(TEXT("窓の下は下へ選ぶ"), ResolveDir(EPadDir::Down, bStick, false, true), EPadAct::CursorDown);
		Eq(TEXT("窓の左右は何もしない"), ResolveDir(EPadDir::Left, bStick, false, true), EPadAct::None);
		Eq(TEXT("窓の右は何もしない"), ResolveDir(EPadDir::Right, bStick, false, true), EPadAct::None);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameInventoryTest, "Evs.Game.Rules.Inventory", EvsGameTestFlags)
bool FEvsGameInventoryTest::RunTest(const FString& Parameters)
{
	FEvsInventoryState State;
	TestTrue(TEXT("品物を足せる"), EvsInventory::Add(State, TEXT("potion"), 3));
	TestEqual(TEXT("個数"), EvsInventory::GetCount(State, TEXT("potion")), 3);
	TestFalse(TEXT("0 個は足せない"), EvsInventory::Add(State, TEXT("potion"), 0));
	TestFalse(TEXT("負の個数は足せない"), EvsInventory::Add(State, TEXT("potion"), -1));
	TestFalse(TEXT("持っている数より多くは減らせない"), EvsInventory::Remove(State, TEXT("potion"), 4));
	TestEqual(TEXT("減らせなかったときは個数が変わらない"), EvsInventory::GetCount(State, TEXT("potion")), 3);
	TestTrue(TEXT("減らせる"), EvsInventory::Remove(State, TEXT("potion"), 3));
	TestEqual(TEXT("0 個になった品物は一覧から消える"), State.Items.Num(), 0);
	TestFalse(TEXT("持っていない品物は減らせない"), EvsInventory::Remove(State, TEXT("potion"), 1));
	TestTrue(TEXT("99 個までは足せる"), EvsInventory::Add(State, TEXT("potion"), 99));
	TestFalse(TEXT("99 個を超えては足せない（DEC-174）"), EvsInventory::Add(State, TEXT("potion"), 1));
	TestEqual(TEXT("超えるときは一部も足さない"), EvsInventory::GetCount(State, TEXT("potion")), 99);
	TestFalse(TEXT("一度に 100 個は足せない"), EvsInventory::Add(State, TEXT("other"), 100));
	EvsInventory::Remove(State, TEXT("potion"), 99);

	TestTrue(TEXT("お金を足せる"), EvsInventory::AddGold(State, 100));
	TestFalse(TEXT("足りないお金は払えない"), EvsInventory::SpendGold(State, 101));
	TestEqual(TEXT("払えなかったときは所持金が変わらない"), State.Gold, 100);
	TestTrue(TEXT("払える"), EvsInventory::SpendGold(State, 100));
	TestEqual(TEXT("所持金"), State.Gold, 0);

	EvsInventory::AddGold(State, MAX_int32);
	EvsInventory::AddGold(State, 10);
	TestEqual(TEXT("所持金は上限で止まり、負へ回り込まない"), State.Gold, MAX_int32);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameGrowthTest, "Evs.Game.Rules.Growth", EvsGameTestFlags)
bool FEvsGameGrowthTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Master;
	TArray<FString> LoadErrors;
	const bool bLoaded = Master.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), LoadErrors);
	for (const FString& LoadError : LoadErrors)
	{
		AddError(LoadError);
	}
	if (!TestTrue(TEXT("GameData を読める（成長の表を含む）"), bLoaded))
	{
		return false;
	}
	const FEvsGrowthTable& Table = Master.Growth;
	FEvsPartyMember Member;
	TestEqual(TEXT("最大レベルは 200（原作どおり。DEC-213）"), EvsGrowth::MaxLevel, 200);
	TestEqual(TEXT("レベルは 0 から始まる"), Member.Level, 0);
	// 必要な経験値は原作の表（GameData/hero_level.json）：レベル 1 は累計 8、レベル 2 は 16、レベル 3 は 24。経験値は累計で持つ。
	TestEqual(TEXT("レベル 1 になる最小の累計経験値は 8（原作の表）"), EvsGrowth::LevelMinExp(Table, 1), 8);
	TestEqual(TEXT("足りなければレベルは上がらない"), EvsGrowth::AddExp(Member, 7, Table), 0);
	TestTrue(TEXT("レベル 0・累計 7"), Member.Level == 0 && Member.Exp == 7);
	TestEqual(TEXT("ちょうど届くと 1 つ上がる"), EvsGrowth::AddExp(Member, 1, Table), 1);
	TestTrue(TEXT("レベル 1・累計 8"), Member.Level == 1 && Member.Exp == 8);
	TestEqual(TEXT("まとめて入ると複数上がる（累計 24 でレベル 3）"), EvsGrowth::AddExp(Member, 16, Table), 2);
	TestTrue(TEXT("レベル 3・累計 24"), Member.Level == 3 && Member.Exp == 24);
	TestEqual(TEXT("0 以下の経験値は無視する"), EvsGrowth::AddExp(Member, -5, Table), 0);

	Member.Level = EvsGrowth::MaxLevel;
	Member.Exp = EvsGrowth::MaxExp;
	TestEqual(TEXT("最大レベルでは上がらない"), EvsGrowth::AddExp(Member, 1000000, Table), 0);
	TestTrue(TEXT("最大レベルのまま、経験値は上限 999999 で止まる"), Member.Level == EvsGrowth::MaxLevel && Member.Exp == EvsGrowth::MaxExp);

	FEvsPartyMember Fresh;
	EvsGrowth::AddExp(Fresh, MAX_int32, Table);
	TestTrue(TEXT("とても大きな経験値でも最大レベル・累計 999999 で止まる"), Fresh.Level == EvsGrowth::MaxLevel && Fresh.Exp == EvsGrowth::MaxExp);
	TestEqual(TEXT("累計 999999 のレベルは 200（原作）"), EvsGrowth::LevelForExp(Table, EvsGrowth::MaxExp), 200);
	// 主人公の能力（原作の成長式。DEC-217）：体力 800 + 16L、強さ 47 + L/2（切り上げ）、守り 47 + L/2（切り捨て）、速さ 55 + L。
	FEvsUnitTypeDef HeroType;
	HeroType.MaxHp = 800.f;
	HeroType.Attack = 47.f;
	HeroType.Defense = 47.f;
	HeroType.Agility = 55.f;
	auto HeroAt = [&HeroType, &Table](int32 Level)
	{
		FEvsPartyMember Hero;
		Hero.Protagonist = true;
		Hero.Level = Level;
		return EvsGameplay::MakeMemberSpawnParams(HeroType, 0, Hero, INDEX_NONE, TArray<FEvsItemDef>(), TArray<FEvsSpellDef>(), Table);
	};
	const FEvsUnitSpawnParams Lv0 = HeroAt(0);
	const FEvsUnitSpawnParams Lv1 = HeroAt(1);
	const FEvsUnitSpawnParams Lv2 = HeroAt(2);
	const FEvsUnitSpawnParams Lv200 = HeroAt(200);
	TestTrue(TEXT("レベル 0 の主人公は体力 800・強さ 47・守り 47・速さ 55"), Lv0.MaxHp == 800.f && Lv0.Attack == 47.f && Lv0.Defense == 47.f && Lv0.Agility == 55.f);
	TestTrue(TEXT("レベル 1 は体力 816・強さ 48・守り 47・速さ 56（奇数のレベルで強さが上がる）"), Lv1.MaxHp == 816.f && Lv1.Attack == 48.f && Lv1.Defense == 47.f && Lv1.Agility == 56.f);
	TestTrue(TEXT("レベル 2 は体力 832・強さ 48・守り 48・速さ 57（偶数のレベルで守りが上がる）"), Lv2.MaxHp == 832.f && Lv2.Attack == 48.f && Lv2.Defense == 48.f && Lv2.Agility == 57.f);
	TestTrue(FString::Printf(TEXT("レベル 200 は体力 4000・強さ 147・守り 147・速さ 255（%.0f・%.0f・%.0f・%.0f）"), Lv200.MaxHp, Lv200.Attack, Lv200.Defense, Lv200.Agility),
		Lv200.MaxHp == 4000.f && Lv200.Attack == 147.f && Lv200.Defense == 147.f && Lv200.Agility == 255.f);
	// 傭兵の階級（原作の表）。
	TestTrue(TEXT("階級の体力は兵士 700、ゴッドハンド 1800"), EvsGrowth::RankDef(Table, 1)->Hp == 700.f && EvsGrowth::RankDef(Table, 10)->Hp == 1800.f && EvsGrowth::RankDef(Table, 5)->Hp == 950.f);
	TestTrue(TEXT("階級の名前は原作の 10 段"), EvsGrowth::RankName(Table, 2) == TEXT("剣士") && EvsGrowth::RankName(Table, 5) == TEXT("闘士") && EvsGrowth::RankName(Table, 9) == TEXT("聖騎士"));
	FEvsPartyMember Merc;
	Merc.bMercenary = true;
	Merc.Rank = 3;
	FEvsUnitTypeDef MercType;
	MercType.MaxHp = 500.f;
	MercType.Attack = 20.f;
	const FEvsUnitSpawnParams MercParams = EvsGameplay::MakeMemberSpawnParams(MercType, 0, Merc, INDEX_NONE, TArray<FEvsItemDef>(), TArray<FEvsSpellDef>(), Table);
	TestTrue(FString::Printf(TEXT("傭兵の体力・強さ・守り・速さは階級の表の値（戦士 850・60・60・60。%.0f・%.0f・%.0f・%.0f）"), MercParams.MaxHp, MercParams.Attack, MercParams.Defense, MercParams.Agility),
		MercParams.MaxHp == 850.f && MercParams.Attack == 60.f && MercParams.Defense == 60.f && MercParams.Agility == 60.f);
	return true;
}

// ラゴンの影を出す条件（手引き 01 の手順 4。ワールドなし）：神殿の中で、第 8 章を終えていて、まだ封じていないとき。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameSealShadowRuleTest, "Evs.Game.Rules.SealShadowRule", EvsGameTestFlags)
bool FEvsGameSealShadowRuleTest::RunTest(const FString& Parameters)
{
	const FName Ch08(TEXT("ch08"));
	TestFalse(TEXT("第 8 章の手順 2 では出ない"), EvsSeal::ShouldShowShadows(Ch08, 1, false, true));
	TestFalse(TEXT("第 8 章の手順 3 の途中（3 つ目を始めたところ）では出ない"), EvsSeal::ShouldShowShadows(Ch08, 2, false, true));
	TestTrue(TEXT("第 8 章を終えると、神殿の中で出る"), EvsSeal::ShouldShowShadows(Ch08, 3, false, true));
	TestFalse(TEXT("第 7 章では出ない"), EvsSeal::ShouldShowShadows(FName(TEXT("ch07")), 3, false, true));
	TestFalse(TEXT("封じたあとは出ない"), EvsSeal::ShouldShowShadows(Ch08, 3, true, true));
	TestFalse(TEXT("神殿の外では出ない"), EvsSeal::ShouldShowShadows(Ch08, 3, false, false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePartyTest, "Evs.Game.Rules.Party", EvsGameTestFlags)
bool FEvsGamePartyTest::RunTest(const FString& Parameters)
{
	FEvsPartyRoster Roster;
	FString Error;
	TestTrue(TEXT("主人公を加えられる"), EvsParty::AddMember(Roster, MakePerson(1, TEXT("主人公"), true), Error));
	TestTrue(TEXT("仲間を加えられる"), EvsParty::AddMember(Roster, MakePerson(2, TEXT("仲間A"), false), Error));
	TestFalse(TEXT("同じ人物を二重に加えられない"), EvsParty::AddMember(Roster, MakePerson(2, TEXT("仲間A"), false), Error));
	TestFalse(TEXT("主人公を2人にできない"), EvsParty::AddMember(Roster, MakePerson(3, TEXT("別の主人公"), true), Error));
	TestFalse(TEXT("人物ID が 0 の人物は加えられない"), EvsParty::AddMember(Roster, MakePerson(0, TEXT("不正"), false), Error));
	{
		// 初期装備（DEC-220）：人物の定義に書いた品を、名簿に加えたとき付けている。
		FEvsPersonDef Armed = MakePerson(9, TEXT("装備つき"), false);
		Armed.Weapon = TEXT("eq_tanken");
		Armed.Armor = TEXT("eq_nuno_fuku");
		Armed.Shield = TEXT("eq_setomono_tate");
		FEvsPartyRoster ArmedRoster;
		TestTrue(TEXT("初期装備のある人を加えられる"), EvsParty::AddMember(ArmedRoster, Armed, Error));
		const FEvsPartyMember& ArmedMember = ArmedRoster.Members[0];
		TestTrue(TEXT("初期装備を付けて名簿に入る"), ArmedMember.Weapon == FName(TEXT("eq_tanken")) && ArmedMember.Armor == FName(TEXT("eq_nuno_fuku")) && ArmedMember.Shield == FName(TEXT("eq_setomono_tate")));
		TestTrue(TEXT("書かなかった欄（弓・兜）は空のまま"), ArmedMember.Bow.IsNone() && ArmedMember.Helmet.IsNone());
	}
	TestEqual(TEXT("人数"), Roster.Members.Num(), 2);

	// 100 人を加えても、欠けたり重複したりしない（決定記録 DEC-001）。
	for (int32 Id = 10; Id < 110; ++Id)
	{
		EvsParty::AddMember(Roster, MakePerson(Id, *FString::Printf(TEXT("傭兵%d"), Id), false), Error);
	}
	TestEqual(TEXT("100 人を加えた後の人数"), Roster.Members.Num(), 102);
	TSet<int32> Ids;
	for (const FEvsPartyMember& Member : Roster.Members)
	{
		Ids.Add(Member.PersonId);
	}
	TestEqual(TEXT("人物ID が重複していない"), Ids.Num(), 102);

	TestFalse(TEXT("主人公は外せない"), EvsParty::RemoveMember(Roster, 1, Error));
	TestTrue(TEXT("仲間は外せる"), EvsParty::RemoveMember(Roster, 2, Error));
	TestFalse(TEXT("いない人物は外せない"), EvsParty::RemoveMember(Roster, 2, Error));
	TestEqual(TEXT("同行中の人数"), EvsParty::CountByState(Roster, EEvsMemberState::Active), 101);
	return true;
}

// 傭兵の治療（決定記録 DEC-229 の (10)）：戦闘の後に体力が戻り毒が消えるのは、同行中の傭兵だけ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameMercenaryRecoverTest, "Evs.Game.Rules.MercenaryRecover", EvsGameTestFlags)
bool FEvsGameMercenaryRecoverTest::RunTest(const FString& Parameters)
{
	FEvsPartyMember Merc;
	Merc.bMercenary = true;
	Merc.State = EEvsMemberState::Active;
	TestTrue(TEXT("同行中の傭兵は戦闘の後に戻る"), EvsParty::RecoversAfterBattle(Merc));
	FEvsPartyMember Story;
	Story.State = EEvsMemberState::Active;
	TestFalse(TEXT("物語の仲間は戻らない"), EvsParty::RecoversAfterBattle(Story));
	FEvsPartyMember Hero;
	Hero.Protagonist = true;
	Hero.State = EEvsMemberState::Active;
	TestFalse(TEXT("主人公は戻らない"), EvsParty::RecoversAfterBattle(Hero));
	Merc.State = EEvsMemberState::Down;
	TestFalse(TEXT("倒れた傭兵は自分では戻らない（生き返らせる必要がある）"), EvsParty::RecoversAfterBattle(Merc));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameQuestTest, "Evs.Game.Rules.Quest", EvsGameTestFlags)
bool FEvsGameQuestTest::RunTest(const FString& Parameters)
{
	FEvsQuestDef Def;
	Def.Id = TEXT("q");
	Def.TargetUnitType = TEXT("enemy_grunt");
	Def.TargetCount = 3;

	FEvsQuestLog Log;
	TestFalse(TEXT("受けていないクエストは進まない"), EvsQuest::NotifyKill(Log, Def, TEXT("enemy_grunt")));
	TestTrue(TEXT("受けられる"), EvsQuest::Accept(Log, Def));
	TestFalse(TEXT("二重には受けられない"), EvsQuest::Accept(Log, Def));
	TestFalse(TEXT("対象でない敵は数えない"), EvsQuest::NotifyKill(Log, Def, TEXT("enemy_brute")));
	TestFalse(TEXT("達成前は報酬を受け取れない"), EvsQuest::ClaimReward(Log, Def));
	EvsQuest::NotifyKill(Log, Def, TEXT("enemy_grunt"));
	EvsQuest::NotifyKill(Log, Def, TEXT("enemy_grunt"));
	TestEqual(TEXT("数が進む"), EvsQuest::Find(Log, Def.Id)->Count, 2);
	TestEqual(TEXT("まだ進行中"), EvsQuest::Find(Log, Def.Id)->State, EEvsQuestState::Active);
	EvsQuest::NotifyKill(Log, Def, TEXT("enemy_grunt"));
	TestEqual(TEXT("目標に届くと達成になる"), EvsQuest::Find(Log, Def.Id)->State, EEvsQuestState::Completed);
	TestFalse(TEXT("達成の後は数が進まない"), EvsQuest::NotifyKill(Log, Def, TEXT("enemy_grunt")));
	TestEqual(TEXT("数は目標で止まる"), EvsQuest::Find(Log, Def.Id)->Count, 3);
	TestTrue(TEXT("報酬を受け取れる"), EvsQuest::ClaimReward(Log, Def));
	TestFalse(TEXT("報酬は一度しか受け取れない"), EvsQuest::ClaimReward(Log, Def));

	// 前提（13.07・DEC-183）：前提の報酬を受け取るまで、依頼は出ない。
	FEvsQuestDef Next;
	Next.Id = TEXT("next");
	Next.Kind = EEvsQuestKind::Talk;
	Next.TargetTalker = TEXT("t1");
	Next.RequiresQuest = TEXT("first");
	FEvsQuestDef First;
	First.Id = TEXT("first");
	First.Kind = EEvsQuestKind::Reach;
	First.TargetLocation = FVector2D(10.0, 0.0);
	First.TargetRadiusM = 2.f;
	FEvsQuestLog Chain;
	TestTrue(TEXT("前提の無い依頼は出る"), EvsQuest::IsOffered(Chain, First));
	TestFalse(TEXT("前提を済ませるまで、次の依頼は出ない"), EvsQuest::IsOffered(Chain, Next));
	EvsQuest::Accept(Chain, First);
	TestFalse(TEXT("受けた依頼は、もう出ない"), EvsQuest::IsOffered(Chain, First));
	TestFalse(TEXT("たどり着く：円の外では進まない"), EvsQuest::NotifyLocation(Chain, First, FVector2D(5.0, 0.0)));
	TestTrue(TEXT("たどり着く：円の中で報告待ちになる"), EvsQuest::NotifyLocation(Chain, First, FVector2D(9.0, 1.0)));
	TestEqual(TEXT("報告待ち"), EvsQuest::Find(Chain, First.Id)->State, EEvsQuestState::Completed);
	TestFalse(TEXT("報告の前は、まだ次の依頼は出ない"), EvsQuest::IsOffered(Chain, Next));
	EvsQuest::ClaimReward(Chain, First);
	TestTrue(TEXT("前提の報酬を受け取ると、次の依頼が出る"), EvsQuest::IsOffered(Chain, Next));
	EvsQuest::Accept(Chain, Next);
	TestFalse(TEXT("話す：相手でない人では進まない"), EvsQuest::NotifyTalk(Chain, Next, TEXT("t2")));
	TestTrue(TEXT("話す：相手に話すと報告待ちになる"), EvsQuest::NotifyTalk(Chain, Next, TEXT("t1")));

	// 集める：持っている数で進み、減れば進行中へ戻る。
	FEvsQuestDef Gather;
	Gather.Id = TEXT("gather");
	Gather.Kind = EEvsQuestKind::Collect;
	Gather.TargetItem = TEXT("potion");
	Gather.TargetCount = 2;
	FEvsQuestLog GatherLog;
	TestFalse(TEXT("集める：受ける前は進まない"), EvsQuest::UpdateCollect(GatherLog, Gather, 5));
	EvsQuest::Accept(GatherLog, Gather);
	TestTrue(TEXT("集める：1 個で数が進む"), EvsQuest::UpdateCollect(GatherLog, Gather, 1));
	TestEqual(TEXT("集める：まだ進行中"), EvsQuest::Find(GatherLog, Gather.Id)->State, EEvsQuestState::Active);
	TestTrue(TEXT("集める：目標の数で報告待ち"), EvsQuest::UpdateCollect(GatherLog, Gather, 3));
	TestEqual(TEXT("集める：数は目標で止まる"), EvsQuest::Find(GatherLog, Gather.Id)->Count, 2);
	TestFalse(TEXT("集める：変わらなければ何もしない"), EvsQuest::UpdateCollect(GatherLog, Gather, 4));
	TestTrue(TEXT("集める：減ると進行中へ戻る"), EvsQuest::UpdateCollect(GatherLog, Gather, 1));
	TestEqual(TEXT("集める：進行中"), EvsQuest::Find(GatherLog, Gather.Id)->State, EEvsQuestState::Active);

	// 定義の検査：知らない前提、前提の輪、目標の抜け。
	TArray<FString> Errors;
	TestTrue(TEXT("正しい定義は通る"), EvsQuest::Validate({ First, Next, Gather }, Errors) && Errors.Num() == 0);
	FEvsQuestDef LoopA = First;
	LoopA.Id = TEXT("loop_a");
	LoopA.RequiresQuest = TEXT("loop_b");
	FEvsQuestDef LoopB = First;
	LoopB.Id = TEXT("loop_b");
	LoopB.RequiresQuest = TEXT("loop_a");
	FEvsQuestDef Missing = First;
	Missing.Id = TEXT("missing");
	Missing.RequiresQuest = TEXT("no_such");
	FEvsQuestDef NoItem = Gather;
	NoItem.Id = TEXT("no_item");
	NoItem.TargetItem = NAME_None;
	Errors.Reset();
	TestFalse(TEXT("おかしな定義は通らない"), EvsQuest::Validate({ LoopA, LoopB, Missing, NoItem }, Errors));
	TestEqual(TEXT("輪 2 つ・知らない前提・品物の抜けを見つける"), Errors.Num(), 4);

	// 依頼の画面：遊んでいるときだけ開け、閉じると遊びへ戻る。
	FEvsScreenFlowState Flow;
	Flow.Screen = EEvsScreen::Menu;
	TestFalse(TEXT("メニューの間は依頼の画面を開けない"), EvsScreenFlow::OpenQuestOffer(Flow, TEXT("q")));
	Flow.Screen = EEvsScreen::Playing;
	TestFalse(TEXT("クエストが無ければ開けない"), EvsScreenFlow::OpenQuestOffer(Flow, NAME_None));
	TestTrue(TEXT("依頼の画面を開ける"), EvsScreenFlow::OpenQuestOffer(Flow, TEXT("q")) && Flow.Screen == EEvsScreen::QuestOffer && Flow.OfferQuestId == TEXT("q"));
	TestFalse(TEXT("依頼の画面では遊びの操作は効かない"), EvsScreenFlow::AllowsGameplayInput(Flow));
	TestTrue(TEXT("閉じると遊びへ戻る"), EvsScreenFlow::CloseQuestOffer(Flow) && Flow.Screen == EEvsScreen::Playing && Flow.OfferQuestId.IsNone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameSaveTest, "Evs.Game.Rules.Save", EvsGameTestFlags)
bool FEvsGameSaveTest::RunTest(const FString& Parameters)
{
	FEvsSaveData Data;
	Data.FormatVersion = EvsSave::CurrentFormatVersion;
	Data.PlayerLocation = FVector(123.0, -456.0, 78.0);
	Data.PlayTimeSec = 321.5;
	FString Error;
	EvsParty::AddMember(Data.Roster, MakePerson(1, TEXT("主人公"), true), Error);
	EvsParty::AddMember(Data.Roster, MakePerson(2, TEXT("カルド"), false), Error);
	Data.Roster.Members[1].Level = 7;
	Data.Roster.Members[1].Exp = 55;
	Data.Roster.Members[1].State = EEvsMemberState::Down;
	EvsInventory::Add(Data.Inventory, TEXT("potion"), 4);
	Data.Inventory.Gold = 250;
	FEvsQuestProgress Progress;
	Progress.Id = TEXT("q_first_hunt");
	Progress.State = EEvsQuestState::Active;
	Progress.Count = 6;
	Data.QuestLog.Quests.Add(Progress);
	Data.Flags = { TEXT("chest.chest_a") };
	Data.PartyOrder = EEvsPartyOrder::Hold;

	FString Json;
	TestTrue(TEXT("保存データを JSON にできる"), EvsSave::ToJson(Data, Json));
	FEvsSaveData Loaded;
	TestTrue(TEXT("JSON から読み戻せる"), EvsSave::FromJson(Json, Loaded, Error));
	TestEqual(TEXT("号令が保存される（DEC-160）"), Loaded.PartyOrder, EEvsPartyOrder::Hold);
	{
		// 号令の欄が無い古い保存は、追従として読む（互換を壊さない）。
		FString Old = Json;
		const int32 At = Old.Find(TEXT("\"partyOrder\""));
		if (TestTrue(TEXT("保存の文に号令の欄がある"), At != INDEX_NONE))
		{
			Old.ReplaceInline(TEXT("\"partyOrder\""), TEXT("\"unusedOldField\""));
			FEvsSaveData OldLoaded;
			TestTrue(TEXT("号令の欄が無い古い保存も読める"), EvsSave::FromJson(Old, OldLoaded, Error));
			TestEqual(TEXT("号令の欄が無ければ追従"), OldLoaded.PartyOrder, EEvsPartyOrder::Follow);
		}
	}
	{
		// 組と個別の号令が保存される（DEC-171）。欄が無い古い保存は 1 組・全体に従う。
		FEvsSaveData Squads = Data;
		Squads.Roster.Members[1].Squad = 3;
		Squads.Roster.Members[1].bHasOrder = true;
		Squads.Roster.Members[1].Order = EEvsPartyOrder::Attack;
		FString SquadJson;
		FEvsSaveData SquadLoaded;
		TestTrue(TEXT("組つきの保存を JSON にできる"), EvsSave::ToJson(Squads, SquadJson));
		TestTrue(TEXT("組つきの保存を読み戻せる"), EvsSave::FromJson(SquadJson, SquadLoaded, Error));
		TestTrue(TEXT("組と個別の号令が保存される（DEC-171）"), SquadLoaded.Roster.Members.Num() == 2 && SquadLoaded.Roster.Members[1].Squad == 3
			&& SquadLoaded.Roster.Members[1].bHasOrder && SquadLoaded.Roster.Members[1].Order == EEvsPartyOrder::Attack);
		FString Old = SquadJson;
		const bool bHasKeys = Old.Contains(TEXT("\"squad\"")) && Old.Contains(TEXT("\"bHasOrder\""));
		if (TestTrue(TEXT("保存の文に組と個別の号令の欄がある"), bHasKeys))
		{
			Old.ReplaceInline(TEXT("\"squad\""), TEXT("\"unusedOldSquad\""));
			Old.ReplaceInline(TEXT("\"bHasOrder\""), TEXT("\"unusedOldHasOrder\""));
			FEvsSaveData OldLoaded;
			TestTrue(TEXT("組の欄が無い古い保存も読める"), EvsSave::FromJson(Old, OldLoaded, Error));
			TestTrue(TEXT("欄が無ければ 1 組・全体の号令に従う"), OldLoaded.Roster.Members.Num() == 2 && OldLoaded.Roster.Members[1].Squad == 1 && !OldLoaded.Roster.Members[1].bHasOrder);
		}
	}
	TestTrue(TEXT("主人公の位置"), Loaded.PlayerLocation.Equals(Data.PlayerLocation, 0.001));
	TestEqual(TEXT("人数"), Loaded.Roster.Members.Num(), 2);
	if (Loaded.Roster.Members.Num() == 2)
	{
		TestEqual(TEXT("名前"), Loaded.Roster.Members[1].Name, FString(TEXT("カルド")));
		TestEqual(TEXT("レベル"), Loaded.Roster.Members[1].Level, 7);
		TestEqual(TEXT("経験値"), Loaded.Roster.Members[1].Exp, 55);
		TestEqual(TEXT("状態"), Loaded.Roster.Members[1].State, EEvsMemberState::Down);
	}
	TestEqual(TEXT("品物の数"), EvsInventory::GetCount(Loaded.Inventory, TEXT("potion")), 4);
	TestEqual(TEXT("所持金"), Loaded.Inventory.Gold, 250);
	TestEqual(TEXT("クエストの数"), Loaded.QuestLog.Quests.Num(), 1);
	if (Loaded.QuestLog.Quests.Num() == 1)
	{
		TestEqual(TEXT("クエストの進み"), Loaded.QuestLog.Quests[0].Count, 6);
		TestEqual(TEXT("クエストの状態"), Loaded.QuestLog.Quests[0].State, EEvsQuestState::Active);
	}
	TestTrue(TEXT("進行の印"), Loaded.Flags.Contains(FName(TEXT("chest.chest_a"))));

	FEvsSaveData Ignored;
	// 壊れた JSON を読ませると、エンジンの変換処理が警告を出す。想定どおりなので、失敗や警告に数えない。
	AddExpectedMessage(TEXT("Unable to parse"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestFalse(TEXT("壊れた内容を拒否する"), EvsSave::FromJson(TEXT("{ これは JSON ではない"), Ignored, Error));
	TestFalse(TEXT("版の番号がない内容を拒否する"), EvsSave::FromJson(TEXT("{}"), Ignored, Error));
	FEvsSaveData Future = Data;
	Future.FormatVersion = EvsSave::CurrentFormatVersion + 1;
	FString FutureJson;
	EvsSave::ToJson(Future, FutureJson);
	TestFalse(TEXT("新しすぎる版を拒否する"), EvsSave::FromJson(FutureJson, Ignored, Error));
	FEvsSaveData NoHero = Data;
	NoHero.Roster.Members.RemoveAt(0);
	FString NoHeroJson;
	EvsSave::ToJson(NoHero, NoHeroJson);
	TestFalse(TEXT("主人公のいない保存データを拒否する"), EvsSave::FromJson(NoHeroJson, Ignored, Error));
	return true;
}

// ---------------- マスターデータ ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameMasterDataTest, "Evs.Game.Data.MasterData", EvsGameTestFlags)
bool FEvsGameMasterDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	const bool bLoaded = Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}
	TestTrue(TEXT("GameData を読める"), bLoaded);
	TestTrue(TEXT("品物がある"), Data.Items.Num() > 0);
	TestTrue(TEXT("単位の種類がある"), Data.UnitTypes.Num() > 0);
	{
		// 邪悪の印（DEC-229・230）：ゾーンの手下のボスと魔のものに付け、ラゴンの影・ふつうの獣や味方には付けない。
		for (const TCHAR* Id : { TEXT("mon_r044"), TEXT("mon_r102"), TEXT("mon_r100"), TEXT("mon_r092"), TEXT("mon_r094"), TEXT("mon_r096"), TEXT("mon_r099"), TEXT("mon_r095"), TEXT("mon_r101") })
		{
			const FEvsUnitTypeDef* Boss = Data.FindUnitType(Id);
			TestTrue(*FString::Printf(TEXT("ゾーンの手下のボス %s に邪悪の印がある"), Id), Boss && Boss->Evil);
		}
		for (const TCHAR* Id : { TEXT("mon_031"), TEXT("mon_076"), TEXT("mon_077"), TEXT("mon_083"), TEXT("mon_r093") })
		{
			const FEvsUnitTypeDef* Fiend = Data.FindUnitType(Id);
			TestTrue(*FString::Printf(TEXT("魔のもの %s に邪悪の印がある"), Id), Fiend && Fiend->Evil);
		}
		for (const TCHAR* Id : { TEXT("mon_r015"), TEXT("mon_r016") })
		{
			const FEvsUnitTypeDef* Shadow = Data.FindUnitType(Id);
			TestTrue(*FString::Printf(TEXT("ラゴンの影 %s に邪悪の印は無い（ラゴン本人ではない）"), Id), Shadow && !Shadow->Evil);
		}
		for (const TCHAR* Id : { TEXT("mon_001"), TEXT("mon_002"), TEXT("hero"), TEXT("ally_fighter"), TEXT("enemy_grunt") })
		{
			const FEvsUnitTypeDef* Plain = Data.FindUnitType(Id);
			TestTrue(*FString::Printf(TEXT("%s に邪悪の印は無い"), Id), Plain && !Plain->Evil);
		}
	}
	TestEqual(TEXT("人物は 44 人（主人公・原作の仲間 10 人・原作の名前の傭兵 32 人と、本作で足した傭兵バルバロス（DEC-415）。DEC-213。バコタとタッカは原作の ROM の名前の一覧から足した）"), Data.People.Num(), 44);
	{
		const FEvsUnitTypeDef* Zena = Data.FindUnitType(TEXT("comp_zena"));
		TestTrue(TEXT("原作の仲間の能力は表の値（ゼナ：体力 2400・MP 4000・強さ 110・守り 145・速さ 110）"), Zena && Zena->MaxHp == 2400.f && Zena->MaxMp == 4000.f
			&& Zena->Attack == 110.f && Zena->Defense == 145.f && Zena->Agility == 110.f && Zena->Character);
		// 魔法（DEC-213）：ゼナはフレア・ザン・メタフレア・メタザン、神官はフレアとストップ。
		TestEqual(TEXT("魔法の定義は 11 つ（戦闘の 8 つ：フレア・ザン・サンダー・メタフレア・メタザン・メタサンダー・ストップ・タイフーン。DEC-218・229。と、移動のフライ・ステップ・スルー。DEC-380）"), Data.Spells.Num(), 11);
		TestEqual(TEXT("戦闘の魔法は 8 つ（移動のフライは数えない）"), Data.Spells.FilterByPredicate([](const FEvsSpellDef& S) { return S.Travel.IsNone(); }).Num(), 8);
		{
			// タイフーン（DEC-229 の (12)）：敵 1 人にいちばん強い魔法（威力【仮】5）。メタサンダーは大勢向けのまま。
			const FEvsSpellDef* Typhoon = Data.FindSpell(TEXT("typhoon"));
			const FEvsSpellDef* Thunder1 = Data.FindSpell(TEXT("thunder"));
			const FEvsSpellDef* MetaThunder1 = Data.FindSpell(TEXT("meta_thunder"));
			TestTrue(TEXT("タイフーンは威力 5・敵 1 人向け（サンダーと同じ小さな範囲）・MP はサンダーより多い・状態異常なし"), Typhoon && Thunder1
				&& Typhoon->Power == 5.f && Typhoon->RadiusM == Thunder1->RadiusM && Typhoon->MpCost > Thunder1->MpCost && Typhoon->Status == EEvsStatusKind::None);
			TestTrue(TEXT("威力は魔法の中でいちばん強い"), Typhoon && !Data.Spells.ContainsByPredicate([Typhoon](const FEvsSpellDef& S) { return S.Power > Typhoon->Power; }));
			TestTrue(TEXT("メタサンダーは大勢向けのまま（威力 3・広い範囲）"), MetaThunder1 && MetaThunder1->Power == 3.f && MetaThunder1->RadiusM > Typhoon->RadiusM);
			const FEvsItemDef* TyphoonScroll = Data.FindItem(TEXT("scroll_typhoon"));
			const FEvsItemDef* ThunderScroll1 = Data.FindItem(TEXT("scroll_thunder"));
			TestTrue(TEXT("タイフーンの巻物はタイフーンを覚えさせる巻物で、覚えられる職はサンダーの巻物と同じ"), TyphoonScroll && ThunderScroll1 && EvsScroll::IsScroll(*TyphoonScroll)
				&& TyphoonScroll->LearnSpell == FName(TEXT("typhoon")) && TyphoonScroll->Jobs == ThunderScroll1->Jobs);
		}
		const FEvsSpellDef* Flare = Data.FindSpell(TEXT("flare"));
		const FEvsSpellDef* Zan = Data.FindSpell(TEXT("zan"));
		const FEvsSpellDef* Thunder = Data.FindSpell(TEXT("thunder"));
		TestTrue(TEXT("威力はフレア 1・ザン 2・サンダー 3、MP は 0・5・80（原作の資料。DEC-218）"), Flare && Zan && Thunder
			&& Flare->Power == 1.f && Zan->Power == 2.f && Thunder->Power == 3.f && Flare->MpCost == 0.f && Zan->MpCost == 5.f && Thunder->MpCost == 80.f);
			// 属性（DEC-229 の (8)）：フレアとメタフレアは水（海）。ザンは炎のまま。サンダーとメタサンダーは雷（DEC-344(4)）。
			const FEvsSpellDef* MetaFlare = Data.FindSpell(TEXT("meta_flare"));
			const FEvsSpellDef* MetaZan = Data.FindSpell(TEXT("meta_zan"));
			const FEvsSpellDef* MetaThunder = Data.FindSpell(TEXT("meta_thunder"));
			TestTrue(TEXT("フレアとメタフレアは水の属性"), Flare->Element == EEvsElement::Water && MetaFlare && MetaFlare->Element == EEvsElement::Water);
			TestTrue(TEXT("ザンとメタザンは炎のまま"), Zan->Element == EEvsElement::Fire && MetaZan && MetaZan->Element == EEvsElement::Fire);
			TestTrue(TEXT("サンダーとメタサンダーは雷の属性"), Thunder->Element == EEvsElement::Lightning && MetaThunder && MetaThunder->Element == EEvsElement::Lightning);
			int32 LightningSpells = 0;
			for (const FEvsSpellDef& Spell : Data.Spells)
			{
				LightningSpells += Spell.Element == EEvsElement::Lightning ? 1 : 0;
			}
			TestEqual(TEXT("雷の魔法はこの 2 つだけ"), LightningSpells, 2);
		const FEvsSpellDef* StopDef = Data.FindSpell(TEXT("stop"));
		TestTrue(TEXT("ストップは 400 MP（原作の資料）"), StopDef && StopDef->MpCost == 400.f && StopDef->Status == EEvsStatusKind::Stop);
		TestTrue(TEXT("ゼナは 4 つの魔法を持つ（ストップは巻物で覚える。DEC-218・224）"), Zena && Zena->Spells.Num() == 4 && !Zena->Spells.Contains(FName(TEXT("stop"))));
		// 巻物の品物（DEC-224）：覚える魔法が spells.json にある。値段はどれも 0（売らない。神殿で受け取るか宝箱で見つける。DEC-387）。
		for (const TCHAR* ScrollId : { TEXT("scroll_stop"), TEXT("scroll_thunder"), TEXT("scroll_meta_thunder"), TEXT("scroll_typhoon") })
		{
			const FEvsItemDef* Scroll = Data.FindItem(ScrollId);
			TestTrue(FString::Printf(TEXT("%s は覚える魔法を持つ巻物で、値段は 0（売らない）"), ScrollId), Scroll && EvsScroll::IsScroll(*Scroll) && Data.FindSpell(Scroll->LearnSpell) && Scroll->Price == 0 && Scroll->Jobs.Num() > 0);
		}
		const FEvsItemDef* StopScroll = Data.FindItem(TEXT("scroll_stop"));
		TestTrue(TEXT("ストップの巻物は神官だけ（魔導師・主人公は不可）"), StopScroll && StopScroll->LearnSpell == FName(TEXT("stop")) && StopScroll->Jobs.Num() == 1 && StopScroll->Jobs[0] == EEvsJob::Priest);
		const FEvsItemDef* ThunderScroll = Data.FindItem(TEXT("scroll_thunder"));
		TestTrue(TEXT("サンダーの巻物は魔導師と神官"), ThunderScroll && ThunderScroll->Jobs.Num() == 2 && ThunderScroll->Jobs.Contains(EEvsJob::Mage) && ThunderScroll->Jobs.Contains(EEvsJob::Priest));
		const FEvsUnitTypeDef* Karon = Data.FindUnitType(TEXT("comp_karon"));
		TestTrue(TEXT("神官カロンはフレアだけを持つ（ストップは巻物で覚える。DEC-218）"), Karon && Karon->Spells.Num() == 1 && Karon->Spells.Contains(FName(TEXT("flare"))));
		if (Zena)
		{
			FEvsPartyMember ZenaMember;
			ZenaMember.UnitType = Zena->Id;
			const FEvsUnitSpawnParams ZenaParams = EvsGameplay::MakeMemberSpawnParams(*Zena, 0, ZenaMember, INDEX_NONE, Data.Items, Data.Spells, Data.Growth);
			TestTrue(TEXT("人物を出すとき、4 つの魔法の枠になる（メタザンは範囲が広い）"), ZenaParams.Spells.Num() == 4 && ZenaParams.Spells[3].Id == TEXT("meta_zan") && ZenaParams.Spells[3].RadiusCm > ZenaParams.Spells[0].RadiusCm);
		}
		const FEvsPersonDef* FirstMerc = Data.People.FindByPredicate([](const FEvsPersonDef& P) { return P.PersonId == 12; });
		TestTrue(TEXT("傭兵は原作の名前で、始めは仲間でない（雇うときに値段の段を選ぶ）"), FirstMerc && FirstMerc->Name == TEXT("ユラト") && !FirstMerc->InitiallyJoined);
	}
	{
		// 原作の武器・防具（DEC-220）。強さ・守り・持てる職業・値段は原作の ROM の値（DEC-227。ExternalData/original/rom_items.json）。
		// 本作で足した武器・防具（原作の ROM に無い。値は【仮】。レオンの時代の町 DEC-283 のオケアノス）は数えない。
		const TSet<FName> AddedInThisGame = { FName(TEXT("eq_trident")), FName(TEXT("eq_uroko_yoroi")) };
		int32 OriginalCount = 0;
		for (const FEvsItemDef& Item : Data.Items)
		{
			OriginalCount += (Item.Id.ToString().StartsWith(TEXT("eq_")) && !AddedInThisGame.Contains(Item.Id)) ? 1 : 0;
		}
		for (const FName& Added : AddedInThisGame)
		{
			TestNotNull(*FString::Printf(TEXT("本作で足した武器・防具 %s がある"), *Added.ToString()), Data.FindItem(Added));
		}
		TestEqual(TEXT("原作の武器・防具は 49 品（剣 10・杖 4・弓 4・鎧とマント 13・兜と帽子 8・盾 10。原作の ROM の全部。DEC-227）"), OriginalCount, 49);
		const FEvsItemDef* LeonSword = Data.FindItem(TEXT("eq_leon_tsurugi"));
		FString JobError;
		TestTrue(TEXT("レオンのつるぎは強さ +76 で、主人公だけが持てる（一般の仲間は持てない）"), LeonSword && LeonSword->Kind == EEvsItemKind::Weapon && LeonSword->AttackBonus == 76.f
			&& EvsEquipment::CanEquip(EEvsJob::Hero, *LeonSword, JobError) && !EvsEquipment::CanEquip(EEvsJob::Commoner, *LeonSword, JobError));
		const FEvsItemDef* IronSword = Data.FindItem(TEXT("eq_tetsu_tsurugi"));
		TestTrue(TEXT("てつのつるぎは強さ +28・1350（原作の ROM の値。DEC-227）"), IronSword && IronSword->Kind == EEvsItemKind::Weapon && IronSword->AttackBonus == 28.f && IronSword->Price == 1350);
		const FEvsItemDef* MagicShield = Data.FindItem(TEXT("eq_mahou_tate"));
		TestTrue(TEXT("まほうのたては守り +30 で、神官・魔導師だけ"), MagicShield && MagicShield->Kind == EEvsItemKind::Shield && MagicShield->DefenseBonus == 30.f
			&& MagicShield->Jobs.Num() == 2 && MagicShield->Jobs.Contains(EEvsJob::Priest) && MagicShield->Jobs.Contains(EEvsJob::Mage));
		const FEvsPersonDef* HeroDef = Data.People.FindByPredicate([](const FEvsPersonDef& P) { return P.Protagonist; });
		TestTrue(TEXT("主人公の初期装備は、たんけん・ぬののふく・せともののたて（弓と兜は無し）"), HeroDef && HeroDef->Weapon == FName(TEXT("eq_tanken")) && HeroDef->Armor == FName(TEXT("eq_nuno_fuku"))
			&& HeroDef->Shield == FName(TEXT("eq_setomono_tate")) && HeroDef->Bow.IsNone() && HeroDef->Helmet.IsNone());
		const bool bOthersEmpty = !Data.People.ContainsByPredicate([](const FEvsPersonDef& P) { return !P.Protagonist && (!P.Weapon.IsNone() || !P.Armor.IsNone() || !P.Shield.IsNone() || !P.Bow.IsNone() || !P.Helmet.IsNone()); });
		TestTrue(TEXT("主人公以外は何も付けていない（原作どおり）"), bOthersEmpty);
	}
	TestTrue(TEXT("クエストがある"), Data.Quests.Num() > 0);
	TestTrue(TEXT("行動プログラムがある"), Data.Behaviors.Num() >= 2);
	TestNotNull(TEXT("回復薬がある"), Data.FindItem(TEXT("potion")));
	TestNotNull(TEXT("主人公の単位の種類がある"), Data.FindUnitType(TEXT("hero")));
	TestTrue(TEXT("場面に敵の群れがある"), Data.Scenario.EnemyGroups.Num() > 0);

	FEvsMasterData Missing;
	TArray<FString> MissingErrors;
	TestFalse(TEXT("存在しないフォルダーは読み込みに失敗する"), Missing.LoadFrom(FPaths::ProjectSavedDir() / TEXT("EvsTests") / TEXT("NoSuchDir"), MissingErrors));
	TestTrue(TEXT("失敗の理由が返る"), MissingErrors.Num() > 0);
	return true;
}

// 町ができるまでの仮置き（利用者の決定 2026-12-05）：たま 3 種は仮の道具屋、けむりだまと巻物 3 種とまもりふだは仮の宝箱。
// 町ができたら、決まりどおりの売り場（説明書の伝承 0 章の (5)）へ移す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameProvisionalStockTest, "Evs.Game.Data.ProvisionalStock", EvsGameTestFlags)
bool FEvsGameProvisionalStockTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	TestTrue(TEXT("GameData を読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors));
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}
	const FEvsServiceDef* Shop = Data.Scenario.Services.FindByPredicate([](const FEvsServiceDef& S) { return S.Kind == EEvsServiceKind::Shop; });
	if (TestNotNull(TEXT("仮の道具屋がある"), Shop))
	{
		for (const TCHAR* Ball : { TEXT("ball_adan"), TEXT("ball_sureto"), TEXT("ball_boa") })
		{
			TestTrue(*FString::Printf(TEXT("仮の道具屋に %s がある"), Ball), Shop->Items.Contains(FName(Ball)));
		}
	}
	for (const FEvsServiceDef& Service : Data.Scenario.Services)
	{
		TestFalse(*FString::Printf(TEXT("けむりだまは仮の場面の店（%s）で売らない（DEC-231。売るのはアルデラだけ）"), *Service.Id.ToString()), Service.Items.Contains(FName(TEXT("ball_kemuri"))));
	}
	for (const TCHAR* ChestItem : { TEXT("ball_kemuri"), TEXT("scroll_stop"), TEXT("scroll_thunder"), TEXT("scroll_meta_thunder"), TEXT("scroll_typhoon"), TEXT("key_mamorifuda"), TEXT("eq_seinaru_manto") })
	{
		TestTrue(*FString::Printf(TEXT("仮の宝箱に %s がある"), ChestItem), Data.Scenario.Chests.ContainsByPredicate([ChestItem](const FEvsChestDef& C) { return C.Item == FName(ChestItem) && C.Count >= 1; }));
	}
	TSet<FName> ChestIds;
	for (const FEvsChestDef& Chest : Data.Scenario.Chests)
	{
		bool bAlready = false;
		ChestIds.Add(Chest.Id, &bAlready);
		TestFalse(*FString::Printf(TEXT("宝箱の ID %s が重ならない"), *Chest.Id.ToString()), bAlready);
	}
	return true;
}

// 行動プログラムの名前が重なったデータは読み込みで断る。人物の側は名前で置き換え、編集画面の側は並びのまま持つので、
// 重なると両者の数がずれる（2026-12-05、enemy_caster を 2 回書いて Evs.Game.Loop.BehaviorEdit が落ちた）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameBehaviorNameUniqueTest, "Evs.Game.Data.BehaviorNameUnique", EvsGameTestFlags)
bool FEvsGameBehaviorNameUniqueTest::RunTest(const FString& Parameters)
{
	const FString Source = UEvsMasterDataSubsystem::GetGameDataDirectory();
	const FString Copy = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("BehaviorNameUnique");
	IFileManager& Files = IFileManager::Get();
	Files.DeleteDirectory(*Copy, false, true);
	TArray<FString> Names;
	Files.FindFiles(Names, *(Source / TEXT("*.json")), true, false);
	for (const FString& Name : Names)
	{
		Files.Copy(*(Copy / Name), *(Source / Name));
	}
	// ダンジョンの並び（GameData/dungeons/。仮の場面の dungeons が指す）も写す。
	FPlatformFileManager::Get().GetPlatformFile().CopyDirectoryTree(*(Copy / TEXT("dungeons")), *(Source / TEXT("dungeons")), true);
	FEvsMasterData Good;
	TArray<FString> Errors;
	TestTrue(TEXT("写した GameData はそのまま読める（名前の重なりが無い）"), Good.LoadFrom(Copy, Errors) && Errors.Num() == 0);
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}

	FString Text;
	FEvsBehaviorFile File;
	if (TestTrue(TEXT("behaviors.json を読める"), FFileHelper::LoadFileToString(Text, *(Copy / TEXT("behaviors.json"))) &&
		FJsonObjectConverter::JsonObjectStringToUStruct(Text, &File, 0, 0) && File.Programs.Num() > 0))
	{
		const FEvsBehaviorProgram Duplicate = File.Programs[0];	// 同じ配列の要素を直接 Add すると、広げたときに元が動く
		File.Programs.Add(Duplicate);
		FString Out;
		FJsonObjectConverter::UStructToJsonObjectString(File, Out);
		FFileHelper::SaveStringToFile(Out, *(Copy / TEXT("behaviors.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FEvsMasterData Bad;
		TArray<FString> BadErrors;
		const bool bLoaded = Bad.LoadFrom(Copy, BadErrors);
		TestFalse(TEXT("名前が重なった行動プログラムは断る"), bLoaded);
		TestTrue(TEXT("理由に名前の重なりが出る"), BadErrors.ContainsByPredicate([&](const FString& E)
			{ return E.Contains(TEXT("重複")) && E.Contains(File.Programs[0].Name); }));
	}
	Files.DeleteDirectory(*Copy, false, true);
	return true;
}

// ---------------- 最小のゲームの通し（先行検証ではなく、つながりの確認）----------------
// 場面を組み立て、仲間を敵の群れへ向かわせ、倒す → 経験値・お金・クエストが進む → 保存 → 読み込み、までを通す。
// 主人公のアクターはいない（画面と入力が無いため）。主人公の位置は直接指定する。

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameMinimalLoopTest, "Evs.Game.Loop.Minimal", EvsGameTestFlags)
bool FEvsGameMinimalLoopTest::RunTest(const FString& Parameters)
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
	UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>();
	UEvsMasterDataSubsystem* Master = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
	UEvsPartySubsystem* Party = GameInstance->GetSubsystem<UEvsPartySubsystem>();
	UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
	UEvsQuestSubsystem* Quest = GameInstance->GetSubsystem<UEvsQuestSubsystem>();
	UEvsSaveSubsystem* Save = GameInstance->GetSubsystem<UEvsSaveSubsystem>();
	UEvsProgressSubsystem* Progress = GameInstance->GetSubsystem<UEvsProgressSubsystem>();
	UEvsAudioSubsystem* Audio = GameInstance->GetSubsystem<UEvsAudioSubsystem>();

	bool bReady = TestNotNull(TEXT("進行役（GameMode）が AEvsGameMode である"), GameMode);
	bReady &= TestNotNull(TEXT("人物のサブシステム"), Units);
	bReady &= TestNotNull(TEXT("戦闘の進行のサブシステム"), Battle);
	bReady &= TestTrue(TEXT("マスターデータを読めている"), Master && Master->IsLoaded());
	if (bReady)
	{
		const FEvsScenarioDef& Scenario = Master->Get().Scenario;
		int32 ExpectedEnemies = 0;
		for (const FEvsEnemyGroupDef& Group : Scenario.EnemyGroups)
		{
			ExpectedEnemies += Group.Count;
		}
		// 主人公は初期装備（原作：たんけん・ぬののふく・せともののたて。DEC-220）を付けて始まる。
		{
			const FEvsPartyMember* StartHero = EvsParty::FindProtagonist(Party->GetRoster());
			TestTrue(FString::Printf(TEXT("主人公は初期装備を付けて始まる（武器 %s・鎧 %s・盾 %s）"), StartHero ? *StartHero->Weapon.ToString() : TEXT("?"), StartHero ? *StartHero->Armor.ToString() : TEXT("?"), StartHero ? *StartHero->Shield.ToString() : TEXT("?")),
				StartHero && StartHero->Weapon == FName(TEXT("eq_tanken")) && StartHero->Armor == FName(TEXT("eq_nuno_fuku")) && StartHero->Shield == FName(TEXT("eq_setomono_tate")));
		}
		GameMode->AddPeopleToRoster({ 2, 3, 4, 5, 6, 7, 8, 9 });	// 群れとの戦いは、物語の仲間がそろった人数で確かめる（DEC-355(1)）
		const int32 ExpectedCompanions = Party->GetRoster().Members.Num() - 1;

		TestTrue(TEXT("場面が組み立てられている"), GameMode->IsSceneBuilt());
		TestTrue(TEXT("地面の高さを問い合わせられる"), World->GetSubsystem<UEvsGroundSubsystem>()->HasTerrain());
		TestEqual(TEXT("仲間が名簿の人数だけワールドにいる"), Units->GetAliveCount(EEvsTeam::Ally), ExpectedCompanions);
		TestEqual(TEXT("敵が場面の定義どおりの数いる"), Units->GetAliveCount(EEvsTeam::Enemy), ExpectedEnemies);
		TestEqual(TEXT("同じ仲間を二重には出さない"), GameMode->SpawnMissingCompanions(), 0);

		const FEvsQuestProgress* QuestProgress = EvsQuest::Find(Quest->GetLog(), TEXT("q_first_hunt"));
		TestTrue(TEXT("最初のクエストは、受ける前で始まる（DEC-183）"), !QuestProgress || QuestProgress->State == EEvsQuestState::Inactive);
		TestEqual(TEXT("所持金は 0 から始まる"), Inventory->GetState().Gold, 0);
		// 依頼人（仮の村人）に話すと、依頼を受けるかを聞かれる。受けると進行中になる。
		{
			UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
			FString Speaker, Line, Message;
			TestTrue(TEXT("依頼人と話せる"), GameMode->Talk(TEXT("talker_a"), Speaker, Line));
			TestTrue(FString::Printf(TEXT("依頼の言葉が出る（%s）"), *Line), Line.StartsWith(TEXT("【依頼】")));
			TestTrue(TEXT("依頼の画面が開き、ゲームが止まる"), Flow && Flow->GetState().Screen == EEvsScreen::QuestOffer && Flow->GetState().OfferQuestId == TEXT("q_first_hunt"));
			TestTrue(TEXT("受けられる"), GameMode->AcceptQuestOffer(Message));
			TestTrue(TEXT("受けると遊びへ戻る"), Flow && Flow->GetState().Screen == EEvsScreen::Playing);
			QuestProgress = EvsQuest::Find(Quest->GetLog(), TEXT("q_first_hunt"));
			TestTrue(TEXT("受けたクエストは進行中"), QuestProgress && QuestProgress->State == EEvsQuestState::Active);
		}

		// 号令が「追従」のとき：主人公（の位置）へ集まる。敵は遠いので戦闘にならない。
		for (int32 Frame = 0; Frame < 120; ++Frame)
		{
			Wrapper.TickTestWorld(1.f / 60.f);
		}
		TestFalse(TEXT("敵が遠いあいだは探索中"), Battle->IsInBattle());
		TestEqual(TEXT("戦っていないので、誰も倒れていない"), Battle->GetTotalKills(), 0);

		// 主人公の位置を最初の敵の群れの近くへ移し、号令を「攻撃」にする。
		const FEvsEnemyGroupDef& Group = Scenario.EnemyGroups[0];
		Units->SetLeaderLocation(FVector((Group.Center.X - 20.0) * 100.0, Group.Center.Y * 100.0, 0.0));
		Units->SetPartyOrder(EEvsPartyOrder::Attack);
		bool bSawBattle = false;
		int32 Frames = 0;
		while (Frames < 90 * 60 && Battle->GetTotalKills() < 12)
		{
			Wrapper.TickTestWorld(1.f / 60.f);
			bSawBattle |= Battle->IsInBattle();
			++Frames;
		}
		AddInfo(FString::Printf(TEXT("%.1f 秒ぶんで %d 体を倒した。残り 味方 %d・敵 %d。所持金 %d"),
			Frames / 60.0, Battle->GetTotalKills(), Units->GetAliveCount(EEvsTeam::Ally), Units->GetAliveCount(EEvsTeam::Enemy), Inventory->GetState().Gold));

		TestTrue(TEXT("敵の近くでは戦闘中になる"), bSawBattle);
		TestTrue(TEXT("90 秒以内に最初の群れ（12 体）を倒す"), Battle->GetTotalKills() >= 12);
		TestEqual(TEXT("敵の数が、倒した数だけ減っている"), Units->GetAliveCount(EEvsTeam::Enemy), ExpectedEnemies - Battle->GetTotalKills());

		// 倒した結果が、ほかの仕組みへ届いている。
		// 最初の群れの種類（いまは図鑑の敵。DEC-182）のお金で数える。
		const FEvsUnitTypeDef* FirstType = Master->Get().FindUnitType(Group.UnitType);
		const FEvsQuestDef* QuestDef = Master->Get().FindQuest(TEXT("q_first_hunt"));
		QuestProgress = EvsQuest::Find(Quest->GetLog(), TEXT("q_first_hunt"));
		TestTrue(TEXT("目標を果たすと報告待ちになる（報酬はまだ。DEC-183）"), QuestProgress && QuestProgress->State == EEvsQuestState::Completed);
		if (FirstType && QuestDef)
		{
			const int32 KillGold = Battle->GetTotalKills() * FirstType->GoldReward;
			TestEqual(TEXT("報告の前の所持金 ＝ 倒した数 × 敵のお金"), Inventory->GetState().Gold, KillGold);
			const int32 ItemsBefore = Inventory->GetCount(QuestDef->RewardItem);
			FString Speaker, Line;
			TestTrue(TEXT("依頼人に話すと報告できる"), GameMode->Talk(TEXT("talker_a"), Speaker, Line));
			QuestProgress = EvsQuest::Find(Quest->GetLog(), TEXT("q_first_hunt"));
			TestTrue(TEXT("報告すると報酬を受け取った状態になる"), QuestProgress && QuestProgress->State == EEvsQuestState::Rewarded);
			TestEqual(TEXT("所持金 ＝ 倒した数 × 敵のお金 ＋ クエストの報酬"), Inventory->GetState().Gold, KillGold + QuestDef->RewardGold);
			TestEqual(TEXT("クエストの報酬の品物が入っている"), Inventory->GetCount(QuestDef->RewardItem), ItemsBefore + QuestDef->RewardItemCount);
			FString Again;
			GameMode->Talk(TEXT("talker_a"), Speaker, Again);
			TestEqual(TEXT("報酬は二度もらえない"), Inventory->GetState().Gold, KillGold + QuestDef->RewardGold);
			if (UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>(); Flow && Flow->GetState().Screen == EEvsScreen::QuestOffer)
			{
				FString Declined;
				GameMode->DeclineQuestOffer(Declined);	// 次の依頼（ことづて）は、ここでは断っておく
			}
		}
		const FEvsPartyMember* Protagonist = EvsParty::FindProtagonist(Party->GetRoster());
		TestTrue(TEXT("主人公に経験値が入り、レベルが上がっている（0 から始まる。DEC-213）"), Protagonist && Protagonist->Level > 0);
		TestTrue(TEXT("音の要求が出ている"), Audio->GetRequestCount() > 0);
		AddExpectedMessage(TEXT("に当てた音がありません"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
		TestFalse(TEXT("audio.json に無い出来事は「鳴った」と返さない"), Audio->RequestCue(TEXT("Test")));

		// 回復薬：主人公のアクターがいないので使えない。持ち物は減らない。
		FString PotionMessage;
		const int32 PotionsBefore = Inventory->GetCount(TEXT("potion"));
		TestFalse(TEXT("主人公がいなければ回復薬は使えない"), Battle->UsePotionOnLeader(TEXT("potion"), PotionMessage));
		TestEqual(TEXT("使えなかったときは品物が減らない"), Inventory->GetCount(TEXT("potion")), PotionsBefore);

		// 保存 → 状態を変える → 読み込み → 保存した時点へ戻る。
		const FString Slot = TEXT("evs_test_slot");
		Progress->SetFlag(TEXT("chest.test"));
		FString Error;
		TestTrue(TEXT("保存できる"), Save->SaveToSlot(Slot, FVector(100.0, 200.0, 300.0), Error));
		const int32 SavedGold = Inventory->GetState().Gold;
		const int32 SavedLevel = Protagonist ? Protagonist->Level : 0;
		Inventory->AddGold(999);
		Party->AwardExp(100000);
		Progress->SetFlag(TEXT("chest.after_save"));
		FVector LoadedLocation;
		TestTrue(TEXT("読み込める"), Save->LoadFromSlot(Slot, LoadedLocation, Error));
		TestTrue(TEXT("主人公の位置が戻る"), LoadedLocation.Equals(FVector(100.0, 200.0, 300.0), 0.01));
		TestEqual(TEXT("所持金が保存した値へ戻る"), Inventory->GetState().Gold, SavedGold);
		Protagonist = EvsParty::FindProtagonist(Party->GetRoster());
		TestEqual(TEXT("レベルが保存した値へ戻る"), Protagonist ? Protagonist->Level : -1, SavedLevel);
		TestTrue(TEXT("保存した進行の印が残る"), Progress->HasFlag(TEXT("chest.test")));
		TestFalse(TEXT("保存の後に付けた印は消える"), Progress->HasFlag(TEXT("chest.after_save")));
		TestFalse(TEXT("存在しない枠は読み込めない"), Save->LoadFromSlot(TEXT("evs_no_such_slot"), LoadedLocation, Error));
		IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(Slot));

		// 読み込みの後に、ワールドの人物を出し直せる。
		GameMode->RebuildUnitsFromState();
		TestEqual(TEXT("出し直した後、同行中の仲間の数だけワールドにいる"),
			Units->GetAliveCount(EEvsTeam::Ally), EvsParty::CountByState(Party->GetRoster(), EEvsMemberState::Active) - 1);
		TestEqual(TEXT("出し直した後、敵は最初の数に戻る【暫定】"), Units->GetAliveCount(EEvsTeam::Enemy), ExpectedEnemies);
	}

	Wrapper.ForwardErrorMessages(this);
	Wrapper.EndPlayInTestWorld();
	Wrapper.DestroyTestWorld(true);
	return true;
}

// ---------------- 画面の移り方（題名・遊ぶ・メニュー）----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameScreenFlowTest, "Evs.Game.Rules.ScreenFlow", EvsGameTestFlags)
bool FEvsGameScreenFlowTest::RunTest(const FString& Parameters)
{
	FEvsScreenFlowState State;
	TestTrue(TEXT("初めは題名画面"), State.Screen == EEvsScreen::Title);
	TestFalse(TEXT("題名では遊びの入力を受けない"), EvsScreenFlow::AllowsGameplayInput(State));
	TestFalse(TEXT("題名からメニューは開けない"), EvsScreenFlow::OpenMenu(State, EEvsMenuTab::Items));
	TestFalse(TEXT("保存がなければ「つづきから」はできない"), EvsScreenFlow::Continue(State, false));
	TestTrue(TEXT("できなかったときは題名のまま"), State.Screen == EEvsScreen::Title);

	{
		FEvsScreenFlowState Copy = State;
		TestTrue(TEXT("保存があれば「つづきから」で遊ぶ画面へ"), EvsScreenFlow::Continue(Copy, true) && Copy.Screen == EEvsScreen::Playing);
	}
	TestTrue(TEXT("「はじめから」で遊ぶ画面へ"), EvsScreenFlow::StartNew(State) && State.Screen == EEvsScreen::Playing);
	TestTrue(TEXT("遊ぶ画面では遊びの入力を受ける"), EvsScreenFlow::AllowsGameplayInput(State));
	TestFalse(TEXT("遊んでいる間に「はじめから」はできない"), EvsScreenFlow::StartNew(State));
	TestFalse(TEXT("遊んでいる間に「つづきから」はできない"), EvsScreenFlow::Continue(State, true));
	TestFalse(TEXT("開いていないメニューは閉じられない"), EvsScreenFlow::CloseMenu(State));
	TestFalse(TEXT("遊んでいる間は項目を動かせない"), EvsScreenFlow::CycleTab(State, 1));

	{
		// 記録の枠の画面（DEC-186）：記録は遊んでいるとき 3 枠、読み込みは題名のとき自動を入れて 4 枠。閉じると元の画面へ。
		FEvsScreenFlowState Slots = State;
		TestFalse(TEXT("遊んでいる間に読み込みの枠の画面は開けない"), EvsScreenFlow::OpenSaveSlots(Slots, true));
		TestTrue(TEXT("遊んでいる間は記録の枠の画面を開ける"), EvsScreenFlow::OpenSaveSlots(Slots, false) && Slots.Screen == EEvsScreen::SaveSlots && !Slots.bSlotsLoad);
		TestFalse(TEXT("枠の画面では遊びの入力を受けない"), EvsScreenFlow::AllowsGameplayInput(Slots));
		EvsScreenFlow::MoveSlotCursor(Slots, -1);
		TestEqual(TEXT("記録は 3 枠：↑ で 3 へ回る"), Slots.SlotCursor, 2);
		TestTrue(TEXT("閉じると遊ぶ画面へ戻る"), EvsScreenFlow::CloseSaveSlots(Slots) && Slots.Screen == EEvsScreen::Playing);
		Slots.Screen = EEvsScreen::Title;
		TestFalse(TEXT("題名で記録の枠の画面は開けない"), EvsScreenFlow::OpenSaveSlots(Slots, false));
		TestTrue(TEXT("題名では読み込みの枠の画面を開ける"), EvsScreenFlow::OpenSaveSlots(Slots, true) && Slots.bSlotsLoad);
		EvsScreenFlow::MoveSlotCursor(Slots, -1);
		TestEqual(TEXT("読み込みは 4 枠：↑ で自動へ回る"), Slots.SlotCursor, EvsSave::AutoSlotIndex);
		TestTrue(TEXT("閉じると題名へ戻る"), EvsScreenFlow::CloseSaveSlots(Slots) && Slots.Screen == EEvsScreen::Title);
		TestEqual(TEXT("枠の名前"), EvsSave::SlotBaseName(0) + EvsSave::SlotBaseName(2) + EvsSave::SlotBaseName(3), FString(TEXT("slot1slot3auto")));
		TestTrue(TEXT("範囲の外の枠には名前が無い"), EvsSave::SlotBaseName(4).IsEmpty() && EvsSave::SlotBaseName(-1).IsEmpty());
		Slots.Screen = EEvsScreen::Playing;
		// マジックギルドの選択（DEC-190）：遊んでいるときだけ開け、↑↓ で 2 つを入れ替え、閉じると遊びへ戻る。
		TestTrue(TEXT("ギルドの選択を開ける"), EvsScreenFlow::OpenGuildMenu(Slots, TEXT("guild_a")) && Slots.Screen == EEvsScreen::GuildMenu && Slots.GuildCursor == EvsScreenFlow::GuildReviveRow);
		TestFalse(TEXT("ギルドの選択では遊びの入力を受けない"), EvsScreenFlow::AllowsGameplayInput(Slots));
		TestTrue(TEXT("↓ で「きろくする」"), EvsScreenFlow::MoveGuildCursor(Slots, 1) && Slots.GuildCursor == EvsScreenFlow::GuildSaveRow);
		TestTrue(TEXT("↓ で「ふえにきろくする」、さらに「フライをとうろくする」（4 行）"), EvsScreenFlow::MoveGuildCursor(Slots, 1) && Slots.GuildCursor == EvsScreenFlow::GuildFluteRow && EvsScreenFlow::MoveGuildCursor(Slots, 1) && Slots.GuildCursor == EvsScreenFlow::GuildFlyRow);
		TestTrue(TEXT("↓ でまた「いきかえらせる」"), EvsScreenFlow::MoveGuildCursor(Slots, 1) && Slots.GuildCursor == EvsScreenFlow::GuildReviveRow);
		TestTrue(TEXT("閉じると遊びへ戻る"), EvsScreenFlow::CloseGuildMenu(Slots) && Slots.Screen == EEvsScreen::Playing && Slots.GuildId.IsNone());
		TestFalse(TEXT("遊んでいる間は題名へ戻れない（メニューの設定から戻る）"), EvsScreenFlow::ReturnToTitle(Slots));
		Slots.Screen = EEvsScreen::Menu;
		TestTrue(TEXT("メニューから題名へ戻れる"), EvsScreenFlow::ReturnToTitle(Slots) && Slots.Screen == EEvsScreen::Title);
		// 名前の画面は無い（DEC-216）：題名から、そのまま遊び始められる。
		TestTrue(TEXT("題名から遊び始められる"), EvsScreenFlow::StartNew(Slots) && Slots.Screen == EEvsScreen::Playing);
		TestFalse(TEXT("遊んでいる間は、はじめからで始め直せない"), EvsScreenFlow::StartNew(Slots));
		FEvsPartyRoster NameRoster;
		FString AddError;
		TestFalse(TEXT("主人公がいなければ名前を付けられない"), EvsParty::SetProtagonistName(NameRoster, TEXT("たろう")));
		EvsParty::AddMember(NameRoster, MakePerson(1, TEXT("主人公"), true), AddError);
		TestTrue(TEXT("主人公に名前を付けられる"), EvsParty::SetProtagonistName(NameRoster, TEXT("たろう")) && EvsParty::FindProtagonist(NameRoster)->Name == TEXT("たろう"));
	}
	TestTrue(TEXT("メニューを開ける"), EvsScreenFlow::OpenMenu(State, EEvsMenuTab::Quests) && State.Screen == EEvsScreen::Menu && State.Tab == EEvsMenuTab::Quests);
	TestFalse(TEXT("メニューでは遊びの入力を受けない"), EvsScreenFlow::AllowsGameplayInput(State));
	TestFalse(TEXT("メニューを二重には開けない"), EvsScreenFlow::OpenMenu(State, EEvsMenuTab::Party));
	{
		// 店の一覧（DEC-181）：遊んでいるときだけ開け、選ぶ品は端で反対の端へ回る。
		FEvsScreenFlowState Shop;
		Shop.Screen = EEvsScreen::Playing;
		TestFalse(TEXT("メニューの間は店の一覧を開けない"), EvsScreenFlow::OpenShop(State, TEXT("shop_a")));
		TestTrue(TEXT("遊んでいる間は店の一覧を開ける"), EvsScreenFlow::OpenShop(Shop, TEXT("shop_a")) && Shop.Screen == EEvsScreen::Shop && Shop.ShopCursor == 0);
		TestFalse(TEXT("店の一覧では遊びの入力を受けない"), EvsScreenFlow::AllowsGameplayInput(Shop));
		TestTrue(TEXT("先頭から ↑ で末尾へ回る"), EvsScreenFlow::MoveShopCursor(Shop, -1, 3) && Shop.ShopCursor == 2);
		TestTrue(TEXT("末尾から ↓ で先頭へ回る"), EvsScreenFlow::MoveShopCursor(Shop, 1, 3) && Shop.ShopCursor == 0);
		TestFalse(TEXT("品が無ければ動かない"), EvsScreenFlow::MoveShopCursor(Shop, 1, 0));
		TestTrue(TEXT("←→ で「うる」へ切り替わり、行は先頭へ戻る（DEC-184）"), EvsScreenFlow::ToggleShopSelling(Shop) && Shop.bShopSelling && Shop.ShopCursor == 0);
		Shop.ShopCursor = 5;
		EvsScreenFlow::ClampShopCursor(Shop, 2);
		TestEqual(TEXT("並びが短くなると、選んでいる行を並びの中へ収める"), Shop.ShopCursor, 1);
		TestTrue(TEXT("出ると遊ぶ画面へ戻る"), EvsScreenFlow::CloseShop(Shop) && Shop.Screen == EEvsScreen::Playing && Shop.ShopId.IsNone());
		TestFalse(TEXT("出ると「かう」に戻る"), Shop.bShopSelling);
		TestFalse(TEXT("店の外では「うる」に切り替わらない"), EvsScreenFlow::ToggleShopSelling(Shop));
		TestFalse(TEXT("開いていない店の一覧は閉じられない"), EvsScreenFlow::CloseShop(Shop));
	}

	// 項目を一周させると元へ戻る。逆向きも同じ。端では反対の端へ回る。
	const int32 Count = static_cast<int32>(EEvsMenuTab::Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		EvsScreenFlow::CycleTab(State, 1);
	}
	TestTrue(TEXT("右へ一周すると元の項目"), State.Tab == EEvsMenuTab::Quests);
	State.Tab = EEvsMenuTab::Party;
	EvsScreenFlow::CycleTab(State, -1);
	TestTrue(TEXT("先頭から左へ動かすと最後の項目"), State.Tab == EEvsMenuTab::Settings);
	EvsScreenFlow::CycleTab(State, 1);
	TestTrue(TEXT("最後から右へ動かすと先頭の項目"), State.Tab == EEvsMenuTab::Party);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		TestTrue(TEXT("どの項目にも名前がある"), FCString::Strlen(EvsScreenFlow::TabName(static_cast<EEvsMenuTab>(Index))) > 0);
	}

	TestTrue(TEXT("メニューを閉じると遊ぶ画面へ"), EvsScreenFlow::CloseMenu(State) && State.Screen == EEvsScreen::Playing);
	return true;
}

// 題名とメニューの間はゲームを止める要求を出し、閉じると取り下げる。
// エンジンの一時停止は手元の操作役がいないと効かないので、ここでは要求の出し入れだけを確かめる。
// 実際に止まること、利用者が止めていた場合に止めたままになることは、Tools/shotscreens.bat のログで確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameSettingsRulesTest, "Evs.Game.Rules.Settings", EvsGameTestFlags)
bool FEvsGameSettingsRulesTest::RunTest(const FString& Parameters)
{
	// 設定（DEC-188）：値の範囲、文字の大きさ、キーの割り当ての決まり、JSON の読み書き、行の選び方。
	FEvsSettings Settings;
	TestEqual(TEXT("既定の全体の音量は 100"), Settings.MasterVolume, 100);
	TestFalse(TEXT("100 より上へは上がらない"), EvsSettings::Step(Settings, 0, 1));
	TestTrue(TEXT("10 下がる"), EvsSettings::Step(Settings, 0, -1) && Settings.MasterVolume == 90);
	for (int32 Index = 0; Index < 20; ++Index)
	{
		EvsSettings::Step(Settings, 4, -1);
	}
	TestEqual(TEXT("カメラの速さは 50% より下がらない"), Settings.CameraSpeed, 50);
	TestTrue(TEXT("文字を大きくする"), EvsSettings::Step(Settings, 3, 1) && EvsSettings::Step(Settings, 3, 1));
	TestEqual(TEXT("とても大きいは 1.5 倍"), EvsSettings::TextScale(Settings), 1.5f);
	TestFalse(TEXT("とても大きいより上は無い"), EvsSettings::Step(Settings, 3, 1));
	TestTrue(TEXT("上下を反対にできる"), EvsSettings::Step(Settings, 5, 1) && Settings.bInvertY);
	TestFalse(TEXT("値の行でない行は ←→ で変わらない"), EvsSettings::Step(Settings, EvsSettings::ResetRow(), 1));
	// クリックで回す（DEC-191）：1 段上がり、いちばん上の次は最小へ戻る。
	FEvsSettings Clicked;
	TestTrue(TEXT("クリックで 1 段上がる"), EvsSettings::Cycle(Clicked, 1) && Clicked.MusicVolume == 90);
	EvsSettings::Cycle(Clicked, 1);
	TestTrue(TEXT("いちばん上の次は最小へ戻る"), EvsSettings::Cycle(Clicked, 1) && Clicked.MusicVolume == 0);
	TestTrue(TEXT("文字の大きさも回る"), EvsSettings::Cycle(Clicked, 3) && EvsSettings::Cycle(Clicked, 3) && EvsSettings::Cycle(Clicked, 3) && Clicked.TextSize == 0);
	TestFalse(TEXT("値の行でなければ回らない"), EvsSettings::Cycle(Clicked, EvsSettings::TitleRow()));

	FString Error;
	const int32 Pause = 1;
	TestEqual(TEXT("一時停止の既定は P"), EvsSettings::KeyFor(Settings, Pause), FName(TEXT("P")));
	TestEqual(TEXT("見せる名前：スペース"), EvsSettings::KeyDisplayName(TEXT("SpaceBar")), FString(TEXT("スペース")));
	TestEqual(TEXT("見せる名前：数字の 1"), EvsSettings::KeyDisplayName(TEXT("One")), FString(TEXT("1")));
	TestEqual(TEXT("見せる名前：文字のキーはそのまま"), EvsSettings::KeyDisplayName(TEXT("K")), FString(TEXT("K")));
	TestFalse(TEXT("移動のキー（W）は割り当てられない"), EvsSettings::Bind(Settings, Pause, TEXT("W"), Error));
	TestFalse(TEXT("号令のキー（4・5）は割り当てられない（DEC-345）"), EvsSettings::Bind(Settings, Pause, TEXT("Four"), Error) || EvsSettings::Bind(Settings, Pause, TEXT("Five"), Error));
	TestFalse(TEXT("ほかの操作が使っているキー（E）は割り当てられない"), EvsSettings::Bind(Settings, Pause, TEXT("E"), Error));
	TestTrue(TEXT("空いているキー（K）は割り当てられる"), EvsSettings::Bind(Settings, Pause, TEXT("K"), Error) && EvsSettings::KeyFor(Settings, Pause) == FName(TEXT("K")));
	const int32 Follow = 2;
	TestEqual(TEXT("号令：追従の既定は 1"), EvsSettings::KeyFor(Settings, Follow), FName(TEXT("One")));
	TestTrue(TEXT("元の P は空いたので、ほかの操作に使える"), EvsSettings::Bind(Settings, Follow, TEXT("P"), Error));
	TestFalse(TEXT("K はいま一時停止が使っている"), EvsSettings::Bind(Settings, Follow, TEXT("K"), Error));
	TestTrue(TEXT("既定のキーへ戻すと、変えた記録から消える"), EvsSettings::Bind(Settings, Follow, TEXT("One"), Error) && !Settings.Keys.Contains(EvsSettings::KeyId(Follow)));
	// 攻撃・回避のキーは無くなった（DEC-201）。前の版の設定に残っていても捨てる。
	FEvsSettings OldSave;
	OldSave.Keys.Add(TEXT("attack"), TEXT("K"));
	OldSave.Keys.Add(TEXT("dodge"), TEXT("L"));
	EvsSettings::Clamp(OldSave);
	TestTrue(TEXT("前の版の攻撃・回避のキーは捨てる"), OldSave.Keys.Num() == 0);

	FString Json;
	FEvsSettings Loaded;
	TestTrue(TEXT("JSON にできる"), EvsSettings::ToJson(Settings, Json));
	TestTrue(TEXT("JSON から戻せる"), EvsSettings::FromJson(Json, Loaded) && Loaded.CameraSpeed == 50 && Loaded.bInvertY && EvsSettings::KeyFor(Loaded, Pause) == FName(TEXT("K")));
	// 壊れた JSON を読ませると、エンジンが「読めない」と記録する（予定どおり）。
	AddExpectedMessage(TEXT("Unable to parse"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	TestFalse(TEXT("壊れた JSON は読まない"), EvsSettings::FromJson(TEXT("{ broken"), Loaded));
	FEvsSettings Odd;
	Odd.CameraSpeed = 999;
	Odd.Keys.Add(EvsSettings::KeyId(0), TEXT("W"));
	Odd.Keys.Add(TEXT("no_such"), TEXT("K"));
	EvsSettings::Clamp(Odd);
	TestTrue(TEXT("範囲の外の値は収め、使えないキーと知らない操作は捨てる"), Odd.CameraSpeed == 200 && Odd.Keys.Num() == 0);

	// 行の選び方：-1（項目の並び）から最後の行まで回る。
	FEvsScreenFlowState Flow;
	Flow.Screen = EEvsScreen::Menu;
	Flow.Tab = EEvsMenuTab::Party;
	TestFalse(TEXT("設定の項目でなければ行を選べない"), EvsScreenFlow::MoveSettingsCursor(Flow, 1));
	Flow.Tab = EEvsMenuTab::Settings;
	TestTrue(TEXT("↓ で最初の行へ"), EvsScreenFlow::MoveSettingsCursor(Flow, 1) && Flow.SettingsCursor == 0);
	EvsScreenFlow::MoveSettingsCursor(Flow, -1);
	EvsScreenFlow::MoveSettingsCursor(Flow, -1);
	TestEqual(TEXT("項目の並びの行から ↑ で一番下（題名へ戻る）へ"), Flow.SettingsCursor, EvsSettings::TitleRow());
	EvsScreenFlow::CycleTab(Flow, 1);
	TestEqual(TEXT("項目を移ると、行は項目の並びに戻る"), Flow.SettingsCursor, -1);
	return true;
}

// 暗転の時計（DEC-345・378）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameFadeRulesTest, "Evs.Game.Rules.Fade", EvsGameTestFlags)
bool FEvsGameFadeRulesTest::RunTest(const FString& Parameters)
{
	EvsFade::FState State;
	TestEqual(TEXT("始めは暗くない"), EvsFade::Alpha(State), 0.f);
	TestTrue(TEXT("始められる"), EvsFade::Begin(State));
	TestFalse(TEXT("二重には始まらない"), EvsFade::Begin(State));
	const double Dt = 1.0 / 60.0;
	double Sec = 0.0, SwitchAt = -1.0, EndAt = -1.0;
	int32 Switches = 0;
	bool bOrder = true;
	float Last = 0.f, BeforeSwitch = 0.f;
	for (int32 Frame = 0; Frame < 120 && EndAt < 0.0; ++Frame)
	{
		const float Before = EvsFade::Alpha(State);
		Sec += Dt;
		if (EvsFade::Advance(State, Dt) == EvsFade::EStep::RunSwitch)
		{
			++Switches;
			SwitchAt = Sec;
			BeforeSwitch = Before;
		}
		const float Now = EvsFade::Alpha(State);
		bOrder &= Switches == 0 ? Now >= Last : Now <= Last;
		Last = Now;
		EndAt = State.Phase == EvsFade::EPhase::Idle ? Sec : -1.0;
	}
	TestEqual(TEXT("切り替えは 1 回だけ"), Switches, 1);
	TestTrue(FString::Printf(TEXT("切り替えは 0.5 秒の後（%.3f 秒）"), SwitchAt), SwitchAt >= 0.5 && SwitchAt <= 0.5 + 2.01 * Dt);
	TestTrue(FString::Printf(TEXT("終わるのは 1 秒の後（%.3f 秒）"), EndAt), EndAt >= 1.0 && EndAt <= 1.0 + 3.01 * Dt);
	TestTrue(TEXT("暗くなり続け、切り替えの後は明け続ける"), bOrder && Last == 0.f);
	TestEqual(TEXT("切り替えの前のコマは、まっ暗"), BeforeSwitch, 1.f);

	// 重い読み込みの直後の長い 1 コマ。
	TestTrue(TEXT("終われば、また始められる"), EvsFade::Begin(State));
	int32 Guard = 0;
	while (EvsFade::Advance(State, 0.1) != EvsFade::EStep::RunSwitch && ++Guard < 100) {}
	EvsFade::Advance(State, 3.0);
	TestTrue(TEXT("3 秒の 1 コマが来ても、明ける動きは飛ばない"), State.Phase == EvsFade::EPhase::In && EvsFade::Alpha(State) > 0.7f);
	return true;
}

// 暗転を使う所（DEC-345・375）。画面なしの実行で、暗転だけを働かせて確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameFlowFadeTest, "Evs.Game.Flow.Fade", EvsGameTestFlags)
bool FEvsGameFlowFadeTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲームを開始できる"), Wrapper.CreateTestWorld(EWorldType::Game) && EvsTestParty::BeginPlayWithPair(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	UEvsProgressSubsystem* Progress = World->GetGameInstance()->GetSubsystem<UEvsProgressSubsystem>();
	UEvsInventorySubsystem* Inventory = World->GetGameInstance()->GetSubsystem<UEvsInventorySubsystem>();
	UEvsNoticeSubsystem* Notice = World->GetGameInstance()->GetSubsystem<UEvsNoticeSubsystem>();
	auto Run = [Flow](double Sec) { for (double T = 0.0; T < Sec; T += 1.0 / 60.0) { Flow->AdvanceFade(1.f / 60.f); } };
	int32 Calls = 0;
	TestTrue(TEXT("暗転を出さない実行では、その場で切り替える"), Flow->FadeThen([&Calls]() { ++Calls; }) && Calls == 1 && !Flow->IsFading());

	Flow->SetFadeForcedOnForTest(true);
	Calls = 0;
	float AlphaAtSwitch = 0.f;
	bool bTextInHold = false, bTextOutside = false;
	TestTrue(TEXT("暗転を始められる"), Flow->FadeThen([&]() { ++Calls; }, true));
	TestTrue(TEXT("すぐには切り替えない・操作を受けない"), Calls == 0 && Flow->IsFading() && !Flow->AllowsGameplayInput());
	TestFalse(TEXT("始まっている間の 2 つ目は受けない"), Flow->FadeThen([&Calls]() { Calls += 100; }));
	for (int32 Frame = 0; Frame < 90 && Flow->IsFading(); ++Frame)
	{
		const float Before = Flow->GetFadeAlpha();
		const bool bText = Flow->IsLoadingTextShown();
		(Before >= 1.f ? bTextInHold : bTextOutside) |= bText;
		const int32 CallsBefore = Calls;
		Flow->AdvanceFade(1.f / 60.f);
		AlphaAtSwitch = Calls != CallsBefore ? Before : AlphaAtSwitch;
	}
	TestTrue(TEXT("切り替えは 1 回だけ、まっ暗なとき"), Calls == 1 && AlphaAtSwitch == 1.f);
	TestTrue(TEXT("「読み込み中…」は、まっ暗な間だけ"), bTextInHold && !bTextOutside);
	TestTrue(TEXT("終わると、操作を受ける"), !Flow->IsFading() && Flow->AllowsGameplayInput());
	Flow->FadeThen([]() {});
	bool bAnyText = false;
	for (int32 Frame = 0; Frame < 90; ++Frame) { bAnyText |= Flow->IsLoadingTextShown(); Flow->AdvanceFade(1.f / 60.f); }
	TestFalse(TEXT("次の暗転に、前の文字が残らない"), bAnyText);

	// 宿：暗くなるまで朝にならない。暗転の間に 2 度目は払わない。
	FEvsInventoryState Items = Inventory->GetState();
	Items.Gold = 5000;
	Inventory->SetState(Items);
	Progress->TimeOfDayHours = 20.0;
	const int32 Day = Progress->DayIndex;
	FString Message;
	TestTrue(FString::Printf(TEXT("宿に泊まれる（%s）"), *Message), GameMode->UseService(TEXT("inn_a"), Message));
	const int32 GoldAfter = Inventory->GetState().Gold;
	TestTrue(TEXT("まだ夜のまま"), Progress->DayIndex == Day && Progress->TimeOfDayHours == 20.0);
	TestFalse(TEXT("暗転の間に、もう一度は泊まれない"), GameMode->UseService(TEXT("inn_a"), Message));
	TestEqual(TEXT("お金は 1 回分だけ"), Inventory->GetState().Gold, GoldAfter);
	Run(1.2);
	TestTrue(TEXT("明けると、次の日の朝"), Progress->DayIndex == Day + 1 && Progress->TimeOfDayHours < 12.0);

	// ダンジョンの入口：外から入ったときだけ。
	EvsTravel::FDungeonSite Site;
	Site.Id = TEXT("fade_dungeon");
	Site.Center = FVector2D(3000.0, 0.0);
	Site.HalfSizeM = FVector2D(20.0, 20.0);
	GameMode->SetTravelDungeons({ Site });
	auto Walk = [&](double X)
	{
		Units->SetLeaderLocation(FVector(X * 100.0, 0.0, 0.0));
		GameMode->UpdateDungeonEntrance();
		const bool bFade = Flow->IsFading();
		Run(1.2);
		return bFade;
	};
	TestFalse(TEXT("外では暗転しない"), Walk(2900.0));
	TestTrue(TEXT("入ると暗転する"), Walk(3000.0));
	TestFalse(TEXT("中にいる間は暗転しない"), Walk(3005.0));
	TestFalse(TEXT("出るときは暗転しない"), Walk(2900.0));

	// 主人公が倒れた後：まっ暗になるまで題名にならない。
	Flow->FadeThen([Flow]() { Flow->EnterGameOver(); });
	TestTrue(TEXT("暗くなる途中は、遊ぶ画面のまま"), Flow->GetState().Screen == EEvsScreen::Playing);
	Run(1.2);
	TestTrue(TEXT("ゲームオーバーの題名へ移る"), Flow->GetState().Screen == EEvsScreen::Title && Flow->IsGameOver());

	// つづきから：読めない枠では、題名の枠の画面のまま、理由を知らせる。
	TestTrue(TEXT("枠の画面を開ける"), Flow->OpenSaveSlots(true));
	Flow->SetSlotCursor(2);
	IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(2)), false, true, true);
	TestTrue(TEXT("選ぶと暗転が始まる"), GameMode->ConfirmSaveSlot(Message) && Flow->IsFading() && Message.IsEmpty());
	Run(1.2);
	TArray<FString> Lines;
	Notice->GetRecent(1, Lines);
	TestTrue(TEXT("読めなければ枠の画面のまま、理由が出る"), Flow->GetState().Screen == EEvsScreen::SaveSlots && Lines.Num() == 1 && Lines[0].Contains(TEXT("読み込めませんでした")));
	IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(EvsSave::AutoSlotIndex)), false, true, true);

	// 途中でワールドが無くなっても落ちない。
	Flow->FadeThen([]() {});
	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameScreenFlowHoldTest, "Evs.Game.Flow.HoldAndRelease", EvsGameTestFlags)
bool FEvsGameScreenFlowHoldTest::RunTest(const FString& Parameters)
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
	UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
	UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>();
	if (TestNotNull(TEXT("画面の移り方のサブシステム"), Flow) && TestNotNull(TEXT("戦闘の進行のサブシステム"), Battle))
	{
		TestTrue(TEXT("画面のない実行では、題名を出さずに遊ぶ画面から始まる"), Flow->GetState().Screen == EEvsScreen::Playing);
		TestFalse(TEXT("始めは止める要求を出していない"), Flow->IsHoldingGame());

		Flow->EnterTitle();
		TestTrue(TEXT("題名の間は止める要求を出す"), Flow->IsHoldingGame());
		TestFalse(TEXT("題名の間は遊びの入力を受けない"), Flow->AllowsGameplayInput());
		// 「はじめから」：名前の画面を通らず、すぐ遊び始める。主人公の名前はマスターデータのまま（DEC-216）。
		UEvsPartySubsystem* NameParty = World->GetGameInstance()->GetSubsystem<UEvsPartySubsystem>();
		TestTrue(TEXT("題名から、名前の画面を通らず遊び始められる"), Flow->StartNewGame() && Flow->GetState().Screen == EEvsScreen::Playing);
		const FEvsPartyMember* NamedHero = NameParty ? EvsParty::FindProtagonist(NameParty->GetRoster()) : nullptr;
		TestTrue(TEXT("主人公の名前は伏せたまま、マスターデータの名前"), NamedHero && NamedHero->Name == TEXT("主人公"));
		TestFalse(TEXT("遊び始めると要求を取り下げる"), Flow->IsHoldingGame());

		TestTrue(TEXT("メニューを開ける"), Flow->OpenMenu(EEvsMenuTab::Party));
		TestTrue(TEXT("メニューの間は止める要求を出す"), Flow->IsHoldingGame());
		Flow->ToggleMenu(EEvsMenuTab::Items);
		TestTrue(TEXT("開いたまま別の項目を選ぶと、項目が切り替わる"), Flow->GetState().Screen == EEvsScreen::Menu && Flow->GetState().Tab == EEvsMenuTab::Items);
		Flow->ToggleMenu(EEvsMenuTab::Items);
		TestTrue(TEXT("同じ項目をもう一度選ぶと閉じる"), Flow->GetState().Screen == EEvsScreen::Playing);
		TestFalse(TEXT("メニューを閉じると要求を取り下げる"), Flow->IsHoldingGame());
		Flow->CloseMenu();
		TestFalse(TEXT("閉じたメニューをもう一度閉じても、要求の状態は変わらない"), Flow->IsHoldingGame());

		// 設定はファイルへ書かれる（自動試験は「autotest_」の付いたファイル。利用者の設定を上書きしない。DEC-188）。
		UEvsSettingsSubsystem* Settings = World->GetGameInstance()->GetSubsystem<UEvsSettingsSubsystem>();
		if (TestNotNull(TEXT("設定のサブシステム"), Settings))
		{
			TestTrue(TEXT("設定のファイルの名前に「autotest_」が付く"), FPaths::GetCleanFilename(UEvsSettingsSubsystem::GetSettingsPath()).StartsWith(TEXT("autotest_")));
			FEvsSettings Changed = Settings->Get();
			Changed.CameraSpeed = 130;
			Settings->Set(Changed);
			FString Json;
			FEvsSettings Read;
			TestTrue(TEXT("変えた設定がファイルに残る"), FFileHelper::LoadFileToString(Json, *UEvsSettingsSubsystem::GetSettingsPath()) && EvsSettings::FromJson(Json, Read) && Read.CameraSpeed == 130);
			Settings->ResetToDefaults();
			TestEqual(TEXT("既定に戻せる"), Settings->Get().CameraSpeed, 100);
			IFileManager::Get().Delete(*UEvsSettingsSubsystem::GetSettingsPath(), false, true, true);
		}
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

// ---------------- 装備（形だけ）----------------

// 装備の付け替えの順と、持っている品物の一覧（DEC-173）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameEquipChoiceTest, "Evs.Game.Rules.EquipChoice", EvsGameTestFlags)
bool FEvsGameEquipChoiceTest::RunTest(const FString& Parameters)
{
	TArray<FEvsItemDef> Items;
	auto Add = [&Items](const TCHAR* Id, EEvsItemKind Kind)
	{
		FEvsItemDef Item;
		Item.Id = Id;
		Item.Name = Id;
		Item.Kind = Kind;
		Items.Add(Item);
	};
	Add(TEXT("potion"), EEvsItemKind::Consumable);
	Add(TEXT("sword_a"), EEvsItemKind::Weapon);
	Add(TEXT("armor_a"), EEvsItemKind::Armor);
	Add(TEXT("sword_b"), EEvsItemKind::Weapon);
	Add(TEXT("sword_c"), EEvsItemKind::Weapon);
	FEvsInventoryState Inv;
	EvsInventory::Add(Inv, TEXT("sword_a"), 1);
	EvsInventory::Add(Inv, TEXT("sword_c"), 2);
	EvsInventory::Add(Inv, TEXT("potion"), 3);
	FEvsPartyMember Member;
	TestEqual(TEXT("何も付いていなければ、最初の候補"), EvsEquipment::NextChoice(Member, Inv, Items, EEvsEquipSlot::Weapon), FName(TEXT("sword_a")));
	FString Error;
	EvsEquipment::Equip(Member, Inv, Items[1], Error);
	TestEqual(TEXT("付いている物の次（持っていない物は飛ばす）"), EvsEquipment::NextChoice(Member, Inv, Items, EEvsEquipSlot::Weapon), FName(TEXT("sword_c")));
	EvsEquipment::Equip(Member, Inv, Items[4], Error);
	TestEqual(TEXT("最後の次は「外す」"), EvsEquipment::NextChoice(Member, Inv, Items, EEvsEquipSlot::Weapon), FName(NAME_None));
	TestEqual(TEXT("候補が無い欄は「外す」"), EvsEquipment::NextChoice(Member, Inv, Items, EEvsEquipSlot::Armor), FName(NAME_None));
	TestTrue(TEXT("付け替えると、外した物は持ち物へ戻る"), EvsInventory::GetCount(Inv, TEXT("sword_a")) == 1 && EvsInventory::GetCount(Inv, TEXT("sword_c")) == 1);
	const TArray<const FEvsItemDef*> Owned = EvsInventoryView::Owned(Inv, Items);
	TestTrue(TEXT("持っている品物はマスターデータの順"), Owned.Num() == 3 && Owned[0]->Id == TEXT("potion") && Owned[1]->Id == TEXT("sword_a") && Owned[2]->Id == TEXT("sword_c"));
	TestEqual(TEXT("何も持っていなければ空"), EvsInventoryView::Owned(FEvsInventoryState(), Items).Num(), 0);
	return true;
}

// 装備の欄と職業（DEC-174）：武器（剣・杖）・弓・盾・鎧・兜。剣は主人公と一般、杖は神官と魔導師、弓は一般。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameEquipJobsTest, "Evs.Game.Rules.EquipJobs", EvsGameTestFlags)
bool FEvsGameEquipJobsTest::RunTest(const FString& Parameters)
{
	TArray<FEvsItemDef> Items;
	auto Add = [&Items](const TCHAR* Id, EEvsItemKind Kind, float Attack)
	{
		FEvsItemDef Item;
		Item.Id = Id;
		Item.Name = Id;
		Item.Kind = Kind;
		Item.AttackBonus = Attack;
		Items.Add(Item);
		return Items.Num() - 1;
	};
	const int32 Sword = Add(TEXT("sword"), EEvsItemKind::Weapon, 5.f);
	const int32 Staff = Add(TEXT("staff"), EEvsItemKind::Staff, 9.f);
	const int32 Bow = Add(TEXT("bow"), EEvsItemKind::Bow, 3.f);
	const int32 Shield = Add(TEXT("shield"), EEvsItemKind::Shield, 0.f);
	const int32 Robe = Add(TEXT("robe"), EEvsItemKind::Armor, 0.f);
	Items[Robe].Jobs = { EEvsJob::Priest, EEvsJob::Mage };
	// 盾にも持てる職業がある（DEC-220）：てつのたては主人公と一般の人、まほうのたては神官と魔導師。
	const int32 IronShield = Add(TEXT("iron_shield"), EEvsItemKind::Shield, 0.f);
	Items[IronShield].Jobs = { EEvsJob::Hero, EEvsJob::Commoner };
	const int32 MagicShield = Add(TEXT("magic_shield"), EEvsItemKind::Shield, 0.f);
	Items[MagicShield].Jobs = { EEvsJob::Priest, EEvsJob::Mage };
	const int32 Charm = Add(TEXT("charm"), EEvsItemKind::Accessory, 0.f);
	FString Error;
	struct FCase { EEvsJob Job; int32 Item; bool bOk; };
	const FCase Cases[] = {
		{ EEvsJob::Hero, Sword, true }, { EEvsJob::Commoner, Sword, true }, { EEvsJob::Priest, Sword, false }, { EEvsJob::Mage, Sword, false },
		{ EEvsJob::Priest, Staff, true }, { EEvsJob::Mage, Staff, true }, { EEvsJob::Hero, Staff, false }, { EEvsJob::Commoner, Staff, false },
		{ EEvsJob::Commoner, Bow, true }, { EEvsJob::Hero, Bow, false }, { EEvsJob::Priest, Bow, false },
		{ EEvsJob::Hero, Shield, true }, { EEvsJob::Mage, Shield, true },
		{ EEvsJob::Hero, IronShield, true }, { EEvsJob::Commoner, IronShield, true }, { EEvsJob::Mage, IronShield, false }, { EEvsJob::Priest, IronShield, false },
		{ EEvsJob::Priest, MagicShield, true }, { EEvsJob::Mage, MagicShield, true }, { EEvsJob::Hero, MagicShield, false }, { EEvsJob::Commoner, MagicShield, false },
		{ EEvsJob::Priest, Robe, true }, { EEvsJob::Hero, Robe, false },
		{ EEvsJob::Commoner, Charm, false },
	};
	for (const FCase& C : Cases)
	{
		TestEqual(FString::Printf(TEXT("%s は %s を%s"), EvsEquipment::JobName(C.Job), *Items[C.Item].Name, C.bOk ? TEXT("持てる") : TEXT("持てない")), EvsEquipment::CanEquip(C.Job, Items[C.Item], Error), C.bOk);
	}
	TestTrue(TEXT("弓の欄は一般の仲間だけ"), EvsEquipment::SlotUsable(EEvsJob::Commoner, EEvsEquipSlot::Bow) && !EvsEquipment::SlotUsable(EEvsJob::Hero, EEvsEquipSlot::Bow) && !EvsEquipment::SlotUsable(EEvsJob::Priest, EEvsEquipSlot::Bow));
	FEvsInventoryState Inv;
	EvsInventory::Add(Inv, TEXT("sword"), 1);
	EvsInventory::Add(Inv, TEXT("staff"), 1);
	EvsInventory::Add(Inv, TEXT("bow"), 1);
	TestEqual(TEXT("一般の仲間の武器の欄では、杖（強い）ではなく剣を選ぶ"), EvsEquipment::FindBest(Inv, Items, EEvsEquipSlot::Weapon, EEvsJob::Commoner), (const FEvsItemDef*)&Items[Sword]);
	TestEqual(TEXT("神官の武器の欄では杖を選ぶ"), EvsEquipment::FindBest(Inv, Items, EEvsEquipSlot::Weapon, EEvsJob::Priest), (const FEvsItemDef*)&Items[Staff]);
	TestEqual(TEXT("付け替えの候補も職業で分ける"), EvsEquipment::NextChoice(FEvsPartyMember(), Inv, Items, EEvsEquipSlot::Weapon, EEvsJob::Priest), FName(TEXT("staff")));
	// 一般の仲間は、剣と弓を同時に付けられる。
	FEvsPartyMember Commoner;
	TestTrue(TEXT("剣を付ける"), EvsEquipment::Equip(Commoner, Inv, Items[Sword], Error));
	TestTrue(TEXT("弓も付ける"), EvsEquipment::Equip(Commoner, Inv, Items[Bow], Error));
	TestTrue(TEXT("剣と弓が同時に付いている"), Commoner.Weapon == TEXT("sword") && Commoner.Bow == TEXT("bow"));
	const FEvsEquipBonus Both = EvsEquipment::Sum(Commoner, Items);
	TestTrue(TEXT("剣の攻撃と弓の攻撃は分けて足す"), FMath::IsNearlyEqual(Both.Attack, 5.f) && FMath::IsNearlyEqual(Both.BowAttack, 3.f) && Both.bHasWeapon);
	// 強さの計算（DEC-174）：弓を持つと、遠くは弓の距離と強さ、近くは剣。
	Items[Bow].RangeM = 12.f;
	FEvsUnitTypeDef Fighter;
	Fighter.Attack = 10.f;
	Fighter.RangeM = 1.5f;
	const FEvsUnitSpawnParams BowSword = EvsGameplay::MakeSpawnParams(Fighter, 0, 1, INDEX_NONE, EvsEquipment::Sum(Commoner, Items));
	TestTrue(FString::Printf(TEXT("弓と剣：遠く 12m は弓（%.0f）、近くは剣（%.0f）"), BowSword.Attack, BowSword.MeleeAttack),
		FMath::IsNearlyEqual(BowSword.RangeCm, 1200.f) && FMath::IsNearlyEqual(BowSword.Attack, 13.f) && FMath::IsNearlyEqual(BowSword.MeleeAttack, 15.f));
	EvsEquipment::Unequip(Commoner, Inv, EEvsEquipSlot::Weapon);
	const FEvsUnitSpawnParams BowOnly = EvsGameplay::MakeSpawnParams(Fighter, 0, 1, INDEX_NONE, EvsEquipment::Sum(Commoner, Items));
	TestTrue(TEXT("弓だけなら近くの攻撃は無い（近づかれると下がる）"), FMath::IsNearlyEqual(BowOnly.RangeCm, 1200.f) && BowOnly.MeleeAttack == 0.f);
	EvsEquipment::Unequip(Commoner, Inv, EEvsEquipSlot::Bow);
	EvsEquipment::Equip(Commoner, Inv, Items[Sword], Error);
	const FEvsUnitSpawnParams SwordOnly = EvsGameplay::MakeSpawnParams(Fighter, 0, 1, INDEX_NONE, EvsEquipment::Sum(Commoner, Items));
	TestTrue(TEXT("剣だけなら、いままでどおり近くで戦う"), FMath::IsNearlyEqual(SwordOnly.RangeCm, 150.f) && FMath::IsNearlyEqual(SwordOnly.Attack, 15.f) && SwordOnly.MeleeAttack == 0.f);
	// 古い保存の装飾品は、持ち物へ戻す。
	FEvsPartyRoster Roster;
	FEvsPartyMember Old;
	Old.PersonId = 5;
	Old.Accessory = TEXT("charm");
	Roster.Members.Add(Old);
	FEvsInventoryState OldInv;
	TestEqual(TEXT("装飾品を 1 つ持ち物へ戻す"), EvsEquipment::MigrateLegacyAccessory(Roster, OldInv), 1);
	TestTrue(TEXT("欄は空になり、持ち物に入る"), Roster.Members[0].Accessory.IsNone() && EvsInventory::GetCount(OldInv, TEXT("charm")) == 1);
	FEvsInventoryState Full;
	EvsInventory::Add(Full, TEXT("charm"), EvsInventory::MaxStack);
	Roster.Members[0].Accessory = TEXT("charm");
	TestEqual(TEXT("持ち物が 99 個なら戻さない"), EvsEquipment::MigrateLegacyAccessory(Roster, Full), 0);
	TestEqual(TEXT("戻せない品は消さずに欄に残す"), Roster.Members[0].Accessory, FName(TEXT("charm")));
	return true;
}

// 装備を替える前に見せる「いま → 付けた後（差）」（DEC-345・374・375）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameEquipPreviewTest, "Evs.Game.Rules.EquipPreview", EvsGameTestFlags)
bool FEvsGameEquipPreviewTest::RunTest(const FString& Parameters)
{
	TArray<FEvsItemDef> Items;
	auto Add = [&Items](const TCHAR* Id, EEvsItemKind Kind, float Attack, float Agility)
	{
		FEvsItemDef& Item = Items.AddDefaulted_GetRef();
		Item.Id = Id;
		Item.Kind = Kind;
		Item.AttackBonus = Attack;
		Item.AgilityBonus = Agility;
	};
	Add(TEXT("sword_10"), EEvsItemKind::Weapon, 10.f, 0.f);
	Add(TEXT("sword_25"), EEvsItemKind::Weapon, 25.f, 3.f);
	Add(TEXT("bow_8"), EEvsItemKind::Bow, 8.f, 0.f);
	FEvsPartyMember Member;
	Member.Weapon = TEXT("sword_10");
	EvsPartyView::FMemberStats Stats;
	Stats.Attack.Base = 47.f;
	const EvsEquipment::FPreview Up = EvsEquipment::PreviewChange(Member, EEvsEquipSlot::Weapon, TEXT("sword_25"), Items);
	TestTrue(TEXT("強い剣との差"), Up.After.Attack - Up.Now.Attack == 15.f && Up.After.Agility - Up.Now.Agility == 3.f);
	TestEqual(TEXT("文は、基礎を足した合計と差"), EvsEquipment::PreviewText(Stats, EEvsEquipSlot::Weapon, Up),
		FString(TEXT("攻撃 57 → 72（+15）　守り 0 → 0（±0）　最大体力 0 → 0（±0）　速さ 0 → 3（+3）")));
	const EvsEquipment::FPreview Off = EvsEquipment::PreviewChange(Member, EEvsEquipSlot::Weapon, NAME_None, Items);
	TestTrue(TEXT("外すと、剣の分だけ減る"), Off.After.Attack == 0.f && EvsEquipment::PreviewText(Stats, EEvsEquipSlot::Weapon, Off).Contains(TEXT("攻撃 57 → 47（-10）")));
	const EvsEquipment::FPreview Bow = EvsEquipment::PreviewChange(Member, EEvsEquipSlot::Bow, TEXT("bow_8"), Items);
	TestTrue(TEXT("弓の欄では、弓の攻撃を比べる"), EvsEquipment::PreviewText(Stats, EEvsEquipSlot::Bow, Bow).StartsWith(TEXT("攻撃 0 → 8（+8）")));
	TestTrue(TEXT("元の人は変わらない"), Member.Weapon == TEXT("sword_10") && Member.Bow.IsNone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameEquipmentRulesTest, "Evs.Game.Rules.Equipment", EvsGameTestFlags)
bool FEvsGameEquipmentRulesTest::RunTest(const FString& Parameters)
{
	TArray<FEvsItemDef> Items;
	auto MakeItem = [&Items](const TCHAR* Id, EEvsItemKind Kind, float Attack, float Defense, float MaxHp)
	{
		FEvsItemDef Item;
		Item.Id = Id;
		Item.Name = Id;
		Item.Kind = Kind;
		Item.AttackBonus = Attack;
		Item.DefenseBonus = Defense;
		Item.MaxHpBonus = MaxHp;
		Items.Add(Item);
	};
	MakeItem(TEXT("sword_a"), EEvsItemKind::Weapon, 5.f, 0.f, 0.f);
	MakeItem(TEXT("sword_b"), EEvsItemKind::Weapon, 8.f, 0.f, 0.f);
	MakeItem(TEXT("armor_a"), EEvsItemKind::Armor, 0.f, 2.f, 10.f);
	MakeItem(TEXT("potion"), EEvsItemKind::Consumable, 0.f, 0.f, 0.f);

	FEvsPartyMember Member;
	FEvsInventoryState Inventory;
	FString Error;
	TestFalse(TEXT("持っていない物は付けられない"), EvsEquipment::Equip(Member, Inventory, Items[0], Error));
	EvsInventory::Add(Inventory, TEXT("sword_a"), 1);
	EvsInventory::Add(Inventory, TEXT("sword_b"), 1);
	EvsInventory::Add(Inventory, TEXT("armor_a"), 1);
	EvsInventory::Add(Inventory, TEXT("potion"), 2);
	TestFalse(TEXT("装備品でない物は付けられない"), EvsEquipment::Equip(Member, Inventory, Items[3], Error));
	TestEqual(TEXT("付けられなかった物は持ち物に残る"), EvsInventory::GetCount(Inventory, TEXT("potion")), 2);

	TestTrue(TEXT("剣を付けられる"), EvsEquipment::Equip(Member, Inventory, Items[0], Error));
	TestEqual(TEXT("付けた剣は武器の欄に入る"), Member.Weapon, FName(TEXT("sword_a")));
	TestEqual(TEXT("付けた剣は持ち物から減る"), EvsInventory::GetCount(Inventory, TEXT("sword_a")), 0);
	TestTrue(TEXT("別の剣に付け替えられる"), EvsEquipment::Equip(Member, Inventory, Items[1], Error));
	TestEqual(TEXT("前の剣は持ち物へ戻る"), EvsInventory::GetCount(Inventory, TEXT("sword_a")), 1);
	TestTrue(TEXT("防具を付けられる"), EvsEquipment::Equip(Member, Inventory, Items[2], Error));

	const FEvsEquipBonus Bonus = EvsEquipment::Sum(Member, Items);
	TestEqual(TEXT("攻撃の合計"), Bonus.Attack, 8.f);
	TestEqual(TEXT("防御の合計"), Bonus.Defense, 2.f);
	TestEqual(TEXT("最大体力の合計"), Bonus.MaxHp, 10.f);

	TestTrue(TEXT("外せる"), EvsEquipment::Unequip(Member, Inventory, EEvsEquipSlot::Weapon));
	TestTrue(TEXT("外した物は持ち物へ戻る"), EvsInventory::GetCount(Inventory, TEXT("sword_b")) == 1 && Member.Weapon.IsNone());
	TestFalse(TEXT("空の欄は外せない"), EvsEquipment::Unequip(Member, Inventory, EEvsEquipSlot::Weapon));

	const FEvsItemDef* Best = EvsEquipment::FindBest(Inventory, Items, EEvsEquipSlot::Weapon);
	TestTrue(TEXT("持ち物のいちばん強い武器を選ぶ"), Best && Best->Id == FName(TEXT("sword_b")));
	TestNull(TEXT("持っていない種類の欄では選ばない"), EvsEquipment::FindBest(Inventory, Items, EEvsEquipSlot::Helmet));

	// 装備の分は、倍率を掛けた後に足す。倍率を渡さなければ掛けない（敵・物語の仲間）。
	FEvsUnitTypeDef Type;
	Type.MaxHp = 100.f;
	Type.Attack = 10.f;
	Type.Defense = 1.f;
	FEvsEquipBonus Extra;
	Extra.Attack = 5.f;
	Extra.Defense = 2.f;
	Extra.MaxHp = 20.f;
	const FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(Type, 0, 3, INDEX_NONE, Extra, 2.f);
	TestTrue(TEXT("人物の能力に、倍率の後で装備の分が足される"), FMath::IsNearlyEqual(Params.Attack, 25.f)
		&& FMath::IsNearlyEqual(Params.Defense, 4.f) && FMath::IsNearlyEqual(Params.MaxHp, 220.f));
	const FEvsUnitSpawnParams Plain = EvsGameplay::MakeSpawnParams(Type, 0, 3, INDEX_NONE, Extra);
	TestTrue(TEXT("倍率を渡さなければ掛けない"), FMath::IsNearlyEqual(Plain.Attack, 15.f) && FMath::IsNearlyEqual(Plain.Defense, 3.f) && FMath::IsNearlyEqual(Plain.MaxHp, 120.f));
	return true;
}

// 試験用のワールドで、仲間に装備を付けると、ワールドの人物の能力がすぐ変わる。保存と読み込みで装備が残る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameEquipmentLoopTest, "Evs.Game.Loop.Equipment", EvsGameTestFlags)
bool FEvsGameEquipmentLoopTest::RunTest(const FString& Parameters)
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
	UEvsPartySubsystem* Party = GameInstance->GetSubsystem<UEvsPartySubsystem>();
	UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
	UEvsSaveSubsystem* Save = GameInstance->GetSubsystem<UEvsSaveSubsystem>();
	if (TestNotNull(TEXT("進行役"), GameMode) && TestNotNull(TEXT("人物のサブシステム"), Units))
	{
		// 主人公でない、剣を持てる（一般の職業の）最初の仲間（DEC-213 で、先頭の仲間は魔導師のワンユイになった）。
		const UEvsMasterDataSubsystem* EquipMaster = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
		const FEvsPartyMember* Companion = Party->GetRoster().Members.FindByPredicate([EquipMaster](const FEvsPartyMember& Member)
		{
			const FEvsUnitTypeDef* T = EquipMaster ? EquipMaster->Get().FindUnitType(Member.UnitType) : nullptr;
			return !Member.Protagonist && T && T->Job == EEvsJob::Commoner;
		});
		if (TestNotNull(TEXT("仲間がいる"), Companion))
		{
			const int32 PersonId = Companion->PersonId;
			const int32 UnitId = GameMode->FindCompanionUnitId(PersonId);
			float MaxHpBefore = 0.f, AttackBefore = 0.f, DefenseBefore = 0.f;
			if (TestTrue(TEXT("仲間がワールドにいる"), UnitId != 0 && Units->GetUnitCombatStats(UnitId, MaxHpBefore, AttackBefore, DefenseBefore)))
			{
				FString Message;
				TestFalse(TEXT("持ち物に装備がなければ、付け替えない"), GameMode->EquipBest(PersonId, Message));
				Inventory->AddItem(TEXT("old_sword"), 1);
				TestTrue(FString::Printf(TEXT("剣を付けられる（%s）"), *Message), GameMode->EquipBest(PersonId, Message));
				float MaxHp = 0.f, Attack = 0.f, Defense = 0.f;
				Units->GetUnitCombatStats(UnitId, MaxHp, Attack, Defense);
				TestTrue(FString::Printf(TEXT("ワールドの人物の攻撃が 5 増える（%.1f → %.1f）"), AttackBefore, Attack), FMath::IsNearlyEqual(Attack, AttackBefore + 5.f));
				TestEqual(TEXT("剣は持ち物から減る"), Inventory->GetCount(TEXT("old_sword")), 0);

				// 保存して、装備を外した状態にしてから読み込む。
				const FString Slot = TEXT("test_equipment");
				FString Error;
				if (TestTrue(TEXT("保存できる"), Save->SaveToSlot(Slot, FVector::ZeroVector, Error)))
				{
					FEvsPartyRoster Changed = Party->GetRoster();
					EvsParty::Find(Changed, PersonId)->Weapon = NAME_None;
					Party->SetRoster(Changed);
					FVector Location;
					TestTrue(TEXT("読み込める"), Save->LoadFromSlot(Slot, Location, Error));
					TestEqual(TEXT("読み込むと装備が戻る"), EvsParty::Find(Party->GetRoster(), PersonId)->Weapon, FName(TEXT("old_sword")));
					IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(Slot));
				}

				// 画面の操作（DEC-173）：仲間を選び、武器の欄で Enter → 外す → もう一度で付く。
				GameMode->RefreshMemberStats(PersonId);
				Party->SelectPerson(PersonId);
				while (Party->GetEquipSlot() != static_cast<int32>(EEvsEquipSlot::Weapon))
				{
					Party->CycleEquipSlot(1);
				}
				TestTrue(FString::Printf(TEXT("付けている剣の次は「外す」（%s）"), *Message), GameMode->CycleEquipForSelected(Message) && EvsParty::Find(Party->GetRoster(), PersonId)->Weapon.IsNone());
				Units->GetUnitCombatStats(UnitId, MaxHp, Attack, Defense);
				TestTrue(FString::Printf(TEXT("外すと攻撃が元に戻る（%.1f）"), Attack), FMath::IsNearlyEqual(Attack, AttackBefore));
				TestTrue(TEXT("もう一度で剣が付く"), GameMode->CycleEquipForSelected(Message) && EvsParty::Find(Party->GetRoster(), PersonId)->Weapon == TEXT("old_sword"));
				// 回復薬を仲間に使う（DEC-172・173）。
				float Hp = 0.f;
				Units->GetUnitHealth(UnitId, Hp, MaxHp);
				Inventory->AddItem(TEXT("potion"), 2);
				const TArray<const FEvsItemDef*> Owned = EvsInventoryView::Owned(Inventory->GetState(), World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>()->Get().Items);
				const int32 PotionAt = Owned.IndexOfByPredicate([](const FEvsItemDef* I) { return I->Id == TEXT("potion"); });
				Party->MoveItemCursor(-100, Owned.Num());
				Party->MoveItemCursor(PotionAt, Owned.Num());
				// 全員を満タンにしてから（ほかの仲間が戦いで傷ついていることがある）。
				for (const FEvsPartyMember& M : Party->GetRoster().Members)
				{
					const int32 Other = M.Protagonist ? Units->GetLeaderUnitId() : GameMode->FindCompanionUnitId(M.PersonId);
					float H = 0.f, MH = 0.f;
					if (Other != 0 && Units->GetUnitHealth(Other, H, MH))
					{
						Units->SetUnitHealth(Other, MH);
					}
				}
				TestFalse(FString::Printf(TEXT("全員が満タンなら使わない（%s）"), *Message), GameMode->UseSelectedItem(Message));
				TestEqual(TEXT("使えなければ減らない"), Inventory->GetCount(TEXT("potion")), 2);
				Units->SetUnitHealth(UnitId, MaxHp * 0.2f);
				TestTrue(FString::Printf(TEXT("傷ついた仲間がいれば使える（%s）"), *Message), GameMode->UseSelectedItem(Message));
				float HpAfter = 0.f;
				Units->GetUnitHealth(UnitId, HpAfter, MaxHp);
				TestTrue(FString::Printf(TEXT("仲間の体力が増え、回復薬が 1 つ減る（%.0f → %.0f）"), MaxHp * 0.2f, HpAfter), HpAfter > MaxHp * 0.2f + 1.f && Inventory->GetCount(TEXT("potion")) == 1);
				// 全員に効く（DEC-174）：2 人が傷ついていれば、1 つで 2 人とも回復する。
				const FEvsPartyMember* Second = Party->GetRoster().Members.FindByPredicate([PersonId](const FEvsPartyMember& M) { return !M.Protagonist && M.PersonId != PersonId; });
				const int32 SecondUnit = Second ? GameMode->FindCompanionUnitId(Second->PersonId) : 0;
				if (TestTrue(TEXT("ほかの仲間もワールドにいる"), SecondUnit != 0))
				{
					float SecondMax = 0.f, SecondHp = 0.f;
					Units->GetUnitHealth(SecondUnit, SecondHp, SecondMax);
					Units->SetUnitHealth(UnitId, MaxHp * 0.2f);
					Units->SetUnitHealth(SecondUnit, SecondMax * 0.2f);
					TestTrue(FString::Printf(TEXT("1 つで傷ついた 2 人とも回復する（%s）"), *Message), GameMode->UseHealItemOnParty(TEXT("potion"), Message));
					float A = 0.f, B = 0.f;
					Units->GetUnitHealth(UnitId, A, MaxHp);
					Units->GetUnitHealth(SecondUnit, B, SecondMax);
					TestTrue(TEXT("2 人とも体力が増え、品物は 1 つだけ減る"), A > MaxHp * 0.2f + 1.f && B > SecondMax * 0.2f + 1.f && Inventory->GetCount(TEXT("potion")) == 0);
				}
			}
		}
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

// ---------------- 店・宿・雇用（形だけ）----------------

// いずみ（DEC-229 の (11)）：同行中の全員の体力が全快し、毒と MP は戻らない。戦闘不能の人は戻らない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameSpringRulesTest, "Evs.Game.Rules.Spring", EvsGameTestFlags)
bool FEvsGameSpringRulesTest::RunTest(const FString& Parameters)
{
	auto Make = [](float Hp, float MaxHp, float Mp, float MaxMp, int32 Poison)
	{
		EvsSpring::FVitals V;
		V.Hp = Hp;
		V.MaxHp = MaxHp;
		V.Mp = Mp;
		V.MaxMp = MaxMp;
		V.PoisonLevel = Poison;
		return V;
	};
	TArray<EvsSpring::FVitals> Party;
	Party.Add(Make(10.f, 100.f, 5.f, 50.f, 2));	// 傷つき・MP 減り・毒
	Party.Add(Make(100.f, 100.f, 0.f, 30.f, 0));	// すでに全快
	Party.Add(Make(1.f, 80.f, 30.f, 30.f, 1));		// 瀕死・毒
	Party.Add(Make(0.f, 60.f, 7.f, 40.f, 0));		// 戦闘不能
	const TArray<EvsSpring::FVitals> Before = Party;

	TestEqual(TEXT("体力が戻った人数は、傷ついていた生きている人の数"), EvsSpring::Apply(Party), 2);
	TestEqual(TEXT("傷ついた人の体力が全快する"), Party[0].Hp, 100.f);
	TestEqual(TEXT("瀕死の人も全快する"), Party[2].Hp, 80.f);
	TestEqual(TEXT("すでに全快の人は変わらない"), Party[1].Hp, 100.f);
	TestEqual(TEXT("戦闘不能の人は生き返らない"), Party[3].Hp, 0.f);
	for (int32 Index = 0; Index < Party.Num(); ++Index)
	{
		TestTrue(*FString::Printf(TEXT("%d 人目：MP・毒・最大値は変わらない"), Index),
			Party[Index].Mp == Before[Index].Mp && Party[Index].MaxMp == Before[Index].MaxMp && Party[Index].PoisonLevel == Before[Index].PoisonLevel && Party[Index].MaxHp == Before[Index].MaxHp);
	}
	TestEqual(TEXT("もう一度触れても、戻る人はいない（再実行しても同じ）"), EvsSpring::Apply(Party), 0);
	TArray<EvsSpring::FVitals> Empty;
	TestEqual(TEXT("同行者がいなくても壊れない"), EvsSpring::Apply(Empty), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameServicesRulesTest, "Evs.Game.Rules.Services", EvsGameTestFlags)
bool FEvsGameServicesRulesTest::RunTest(const FString& Parameters)
{
	FEvsItemDef Potion;
	Potion.Id = TEXT("potion");
	Potion.Name = TEXT("回復薬");
	Potion.Price = 30;
	FEvsItemDef Armor;
	Armor.Id = TEXT("armor");
	Armor.Name = TEXT("鎧");
	Armor.Price = 80;

	FEvsInventoryState Inventory;
	FString Error;
	TestFalse(TEXT("お金が足りなければ買えない"), EvsServices::Buy(Inventory, Potion, Error));
	TestEqual(TEXT("買えなかったときは何も増えない"), EvsInventory::GetCount(Inventory, TEXT("potion")), 0);
	EvsInventory::AddGold(Inventory, 50);
	TestFalse(TEXT("お金が足りなければ、高い鎧は買えない"), EvsServices::Buy(Inventory, Armor, Error));
	TestTrue(TEXT("買える"), EvsServices::Buy(Inventory, Potion, Error));
	TestTrue(TEXT("買うとお金が減り、品物が増える"), Inventory.Gold == 20 && EvsInventory::GetCount(Inventory, TEXT("potion")) == 1);

	// 売る（DEC-184）：売値は買値の半分（切り捨て）。持っていない物と、売値 0 の物は売れない。
	FEvsItemDef Cheap;
	Cheap.Id = TEXT("cheap");
	Cheap.Name = TEXT("安い品");
	Cheap.Price = 1;
	TestEqual(TEXT("売値は買値の半分"), EvsServices::SellPrice(Potion), 15);
	TestEqual(TEXT("端数は切り捨て"), EvsServices::SellPrice(Cheap), 0);
	TestFalse(TEXT("持っていない物は売れない"), EvsServices::Sell(Inventory, Armor, Error));
	EvsInventory::Add(Inventory, TEXT("cheap"), 1);
	TestFalse(TEXT("売値 0 の物は売れない"), EvsServices::Sell(Inventory, Cheap, Error));
	TestTrue(TEXT("売れる"), EvsServices::Sell(Inventory, Potion, Error));
	TestTrue(TEXT("売ると品物が減り、お金が増える"), Inventory.Gold == 35 && EvsInventory::GetCount(Inventory, TEXT("potion")) == 0);
	TestFalse(TEXT("無くなった物はもう売れない"), EvsServices::Sell(Inventory, Potion, Error));
	EvsInventory::Add(Inventory, TEXT("potion"), 1);
	EvsInventory::SpendGold(Inventory, 15);

	TestFalse(TEXT("お金が足りなければ泊まれない"), EvsServices::PayInn(Inventory, 30, Error));
	TestTrue(TEXT("泊まれる"), EvsServices::PayInn(Inventory, 20, Error) && Inventory.Gold == 0);

	FEvsPartyRoster Roster;
	FEvsPersonDef Hero = MakePerson(1, TEXT("主人公"), true);
	EvsParty::AddMember(Roster, Hero, Error);
	FEvsPersonDef Merc = MakePerson(22, TEXT("傭兵"), false);
	// 雇うときは値段の段を選ぶ（原作どおり。兵士 100・剣士 200・戦士 400・重戦士 800・闘士 1600）。選んだ段の階級と始めの経験値から始まる。
	FEvsMasterData TierData;
	TArray<FString> TierErrors;
	TestTrue(TEXT("GameData を読める"), TierData.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), TierErrors));
	const FEvsGrowthTable& Table = TierData.Growth;
	TestFalse(TEXT("お金が足りなければ雇えない"), EvsServices::Hire(Roster, Inventory, Merc, Table, 1, Error));
	TestEqual(TEXT("雇えなかったときは名簿が変わらない"), Roster.Members.Num(), 1);
	EvsInventory::AddGold(Inventory, 160);
	TestTrue(TEXT("兵士の段（100）で雇える"), EvsServices::Hire(Roster, Inventory, Merc, Table, 1, Error));
	TestTrue(TEXT("雇うと名簿に入り、お金が 100 減り、階級 1・始めの経験値 5 から始まる"),
		Roster.Members.Num() == 2 && Inventory.Gold == 60 && Roster.Members[1].bMercenary && Roster.Members[1].Rank == 1 && Roster.Members[1].RankExp == 5);
	EvsInventory::AddGold(Inventory, 1000);
	TestFalse(TEXT("同じ人は二度雇えない"), EvsServices::Hire(Roster, Inventory, Merc, Table, 1, Error));
	TestEqual(TEXT("二度目はお金が減らない"), Inventory.Gold, 1060);
	TestFalse(TEXT("主人公は雇えない"), EvsServices::Hire(Roster, Inventory, Hero, Table, 1, Error));
	FEvsPersonDef Elite = MakePerson(23, TEXT("傭兵 2"), false);
	TestFalse(TEXT("闘士の段（1600）はお金が足りなければ雇えない"), EvsServices::Hire(Roster, Inventory, Elite, Table, 5, Error) || Roster.Members.Num() != 2 || Inventory.Gold != 1060);
	TestFalse(TEXT("雇えない階級（重闘士）の段は選べない"), EvsServices::Hire(Roster, Inventory, Elite, Table, 6, Error));
	EvsInventory::AddGold(Inventory, 600);
	TestTrue(TEXT("闘士の段（1600）で雇える"), EvsServices::Hire(Roster, Inventory, Elite, Table, 5, Error));
	TestTrue(TEXT("階級 5・始めの経験値 300 から始まり、お金が 1600 減る"), Roster.Members.Num() == 3 && Roster.Members[2].Rank == 5 && Roster.Members[2].RankExp == 300 && Inventory.Gold == 60);
	return true;
}

// 試験用のワールドで、場面に置いた店・宿・雇い場を使う。
// 戦闘のコマンド・逃げる・ゲームオーバー（DEC-175・176）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameBattleCommandLoopTest, "Evs.Game.Loop.BattleCommand", EvsGameTestFlags)
bool FEvsGameBattleCommandLoopTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("コマンドは 6 つ（にげるは無い）"), static_cast<int32>(EEvsBattleCommand::Count), 6);
	{
		// 魔導師の強さの計算に MP が渡る（DEC-177）。
		FEvsUnitTypeDef MageType;
		MageType.MaxMp = 40.f;
		MageType.SpellMpCost = 8.f;
		const FEvsUnitSpawnParams P = EvsGameplay::MakeSpawnParams(MageType, 0, 1, INDEX_NONE);
		TestTrue(TEXT("MP と 1 回の MP が人物に渡る"), P.MaxMp == 40.f && P.SpellMpCost == 8.f);
	}
	FEvsBattleTalkFile Talk;
	Talk.Common = { TEXT("ぬるぬる"), TEXT("ズルズル") };
	TestTrue(TEXT("台詞は意味のない言葉の表から選ぶ"), EvsBattleCommand::PickTalkLine(Talk, 0.f) == TEXT("ぬるぬる") && EvsBattleCommand::PickTalkLine(Talk, 0.99f) == TEXT("ズルズル"));
	TestTrue(TEXT("表が空なら台詞は無い"), EvsBattleCommand::PickTalkLine(FEvsBattleTalkFile(), 0.5f).IsEmpty());
	// 名前が合う敵には決まった台詞、合わなければふつうの台詞（DEC-230）。
	Talk.Special = { FEvsTalkSpecial{ TEXT("アイラ"), TEXT("わたしはアイラ　わたしに　かてるものか！") }, FEvsTalkSpecial{ TEXT("ザルマ"), TEXT("いかにも") } };
	TestEqual(TEXT("名前が合えば、決まった台詞"), EvsBattleCommand::PickTalkLine(Talk, 0.f, TEXT("アイラ")), FString(TEXT("わたしはアイラ　わたしに　かてるものか！")));
	TestEqual(TEXT("ほかの敵の台詞は混ざらない"), EvsBattleCommand::PickTalkLine(Talk, 0.f, TEXT("ザルマ")), FString(TEXT("いかにも")));
	TestEqual(TEXT("名前が合わなければ、ふつうの台詞"), EvsBattleCommand::PickTalkLine(Talk, 0.f, TEXT("デルラン（1）")), FString(TEXT("ぬるぬる")));
	TestEqual(TEXT("名前を渡さなければ、ふつうの台詞"), EvsBattleCommand::PickTalkLine(Talk, 0.99f), FString(TEXT("ズルズル")));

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
	UEvsBattleSubsystem* Battle = World->GetSubsystem<UEvsBattleSubsystem>();
	UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
	UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
	const UEvsMasterDataSubsystem* Master = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
	if (TestNotNull(TEXT("進行役"), GameMode) && TestNotNull(TEXT("戦闘"), Battle) && TestNotNull(TEXT("画面の流れ"), Flow))
	{
		TestTrue(TEXT("台詞のデータを読める（意味のない言葉が 17 個以上）"), Master->Get().BattleTalk.Common.Num() >= 17);
		// 決まった台詞の話す人は、みな実際にいる敵（名前が違うと、一度も出ない）。「親の仇」の台詞はザルマが言う（DEC-347）。
		for (const FEvsTalkSpecial& Special : Master->Get().BattleTalk.Special)
		{
			TestTrue(FString::Printf(TEXT("決まった台詞を話す「%s」という敵がいる"), *Special.Speaker),
				Master->Get().UnitTypes.ContainsByPredicate([&Special](const FEvsUnitTypeDef& T) { return T.Team == EEvsTeam::Enemy && T.Name == Special.Speaker; }));
		}
		TestTrue(TEXT("ザルマに話すと、親の仇の台詞"), EvsBattleCommand::PickTalkLine(Master->Get().BattleTalk, 0.f, TEXT("ザルマ")).Contains(TEXT("お前の親は")));
		// 原作の図鑑の敵（DEC-178）：84 種が読め、原作の値と仮の見た目を持ち、見た目が Mass に渡っている。
		int32 Book = 0, WithVisual = 0;
		const FEvsUnitTypeDef* Lady = nullptr;
		for (int32 Index = 0; Index < Master->Get().UnitTypes.Num(); ++Index)
		{
			const FEvsUnitTypeDef& T = Master->Get().UnitTypes[Index];
			if (T.BookNo > 0)
			{
				++Book;
				WithVisual += Units->HasTypeVisual(Index) ? 1 : 0;
				Lady = T.Name == TEXT("デスガール") ? &T : Lady;
			}
		}
		TestEqual(TEXT("図鑑の敵は 84 種"), Book, 84);
		TestEqual(TEXT("図鑑の敵はすべて見た目が決まっている"), WithVisual, 84);
		TestTrue(TEXT("デスガールは原作の HP 2100・EXP 129 で、戦闘の HP も原作のまま"), Lady && Lady->OriginalHp == 2100 && Lady->OriginalExp == 129 && Lady->ExpReward == 129 && Lady->MaxHp == 2100.f);
		// コマンドの開閉と選択。
		TestFalse(TEXT("最初は閉じている"), Battle->IsCommandOpen());
		Battle->ToggleCommand();
		TestTrue(TEXT("開ける"), Battle->IsCommandOpen());
		Battle->MoveCommandCursor(-1);
		TestEqual(TEXT("↑ で一番下（ようへい）へ回る"), Battle->GetCommandCursor(), static_cast<int32>(EEvsBattleCommand::Mercenary));
		Battle->ToggleCommand();
		TestFalse(TEXT("閉じられる"), Battle->IsCommandOpen());

		FString Message;
		// はなす：近くに敵がいなければ話せない。敵を主人公の 3m 先に出すと、台詞が出る。
		// 主人公を、場面の敵から遠い所へ移してから試す（試験の世界には主人公のアクターがいない）。
		const FVector Leader = Units->GetLeaderLocation() + FVector(0.0, -8000.0, 0.0);
		Units->SetLeaderLocation(Leader);
		TestFalse(FString::Printf(TEXT("近くに敵がいなければ話せない（%s）"), *Message), GameMode->ExecuteBattleCommand(EEvsBattleCommand::Talk, Message));
		int32 EnemyType = INDEX_NONE;
		Master->Get().FindUnitType(TEXT("enemy_grunt"), &EnemyType);
		FEvsUnitSpawnParams Enemy;
		Enemy.Team = EEvsTeam::Enemy;
		Enemy.TypeIndex = EnemyType;
		Enemy.Location = Leader + FVector(300.0, 0.0, 0.0);
		Enemy.MaxHp = 100000.f;
		Units->SpawnUnit(Enemy);
		Wrapper.TickTestWorld(1.f / 60.f);	// 升目の表へ入れる
		TestTrue(FString::Printf(TEXT("近くの敵に話しかけると、意味のない言葉が出る（%s）"), *Message), GameMode->ExecuteBattleCommand(EEvsBattleCommand::Talk, Message)
			&& Master->Get().BattleTalk.Common.ContainsByPredicate([&Message](const FString& L) { return Message.Contains(L); }));
		// くすり：持っていなければ使えない。傷ついた仲間がいれば全員に効く。
		Inventory->RemoveItem(TEXT("potion"), Inventory->GetCount(TEXT("potion")));
		TestFalse(FString::Printf(TEXT("回復の品が無ければ、くすりは使えない（%s）"), *Message), GameMode->ExecuteBattleCommand(EEvsBattleCommand::Medicine, Message));
		Inventory->AddItem(TEXT("potion"), 1);
		const FEvsPartyMember* Companion = GameInstance->GetSubsystem<UEvsPartySubsystem>()->GetRoster().Members.FindByPredicate([](const FEvsPartyMember& M) { return !M.Protagonist; });
		const int32 CompanionUnit = Companion ? GameMode->FindCompanionUnitId(Companion->PersonId) : 0;
		float Hp = 0.f, MaxHp = 0.f;
		if (TestTrue(TEXT("仲間がワールドにいる"), CompanionUnit != 0 && Units->GetUnitHealth(CompanionUnit, Hp, MaxHp)))
		{
			Units->SetUnitHealth(CompanionUnit, MaxHp * 0.3f);
			TestTrue(FString::Printf(TEXT("くすりで傷ついた仲間が回復する（%s）"), *Message), GameMode->ExecuteBattleCommand(EEvsBattleCommand::Medicine, Message)
				&& Units->GetUnitHealth(CompanionUnit, Hp, MaxHp) && Hp > MaxHp * 0.3f + 1.f && Inventory->GetCount(TEXT("potion")) == 0);
		}
		// まほう（DEC-177）：魔導師が MP を持ち、クコの水で戻り、「まほう」で唱える・唱えないを切り替える。
		{
			const FEvsPartyMember* MageMember = GameInstance->GetSubsystem<UEvsPartySubsystem>()->GetRoster().Members.FindByPredicate([Master](const FEvsPartyMember& M)
			{
				const FEvsUnitTypeDef* T = Master->Get().FindUnitType(M.UnitType);
				return T && T->Job == EEvsJob::Mage;
			});
			const int32 MageUnit = MageMember ? GameMode->FindCompanionUnitId(MageMember->PersonId) : 0;
			float Mp = 0.f, MaxMp = 0.f;
			if (TestTrue(TEXT("魔導師がワールドにいて MP を持つ"), MageUnit != 0 && Units->GetUnitMp(MageUnit, Mp, MaxMp) && MaxMp > 0.f))
			{
				Units->SetUnitMp(MageUnit, 0.f);
				Inventory->AddItem(TEXT("kuko_water"), 1);
				TestTrue(FString::Printf(TEXT("クコの水で MP が満たんまで戻る（DEC-221。%s）"), *Message), GameMode->UseHealItemOnParty(TEXT("kuko_water"), Message) && Units->GetUnitMp(MageUnit, Mp, MaxMp) && Mp == MaxMp);
				TestEqual(TEXT("クコの水は 1 つ減る"), Inventory->GetCount(TEXT("kuko_water")), 0);
			}
			// どくけし（DEC-209）：毒の人だけに効き、1 回で重さを 1 段下げる。毒の人がいなければ使えない。
			if (MageUnit != 0)
			{
				Inventory->AddItem(TEXT("antidote"), 2);
				TestFalse(FString::Printf(TEXT("毒の人がいなければ、どくけしは使えない（%s）"), *Message), GameMode->UseHealItemOnParty(TEXT("antidote"), Message));
				TestTrue(TEXT("魔導師を重さ 2 の毒にできる"), Units->AddUnitStatus(MageUnit, EEvsStatusKind::Poison, 1.f, 2.f));
				TestTrue(FString::Printf(TEXT("どくけしで毒が 1 段軽くなる（%s）"), *Message), GameMode->UseHealItemOnParty(TEXT("antidote"), Message) && Units->GetUnitPoisonLevel(MageUnit) == 1);
				TestTrue(TEXT("もう一度使うと毒が消える"), GameMode->UseHealItemOnParty(TEXT("antidote"), Message) && Units->GetUnitPoisonLevel(MageUnit) == 0);
				TestEqual(TEXT("どくけしは使った数だけ減る"), Inventory->GetCount(TEXT("antidote")), 0);
			}
			TestTrue(TEXT("始めは魔法を使え"), Units->AreAllySpellsAllowed());
			TestTrue(FString::Printf(TEXT("まほうで「なにもつかわない」へ（%s）"), *Message), GameMode->ExecuteBattleCommand(EEvsBattleCommand::Magic, Message) && !Units->AreAllySpellsAllowed());
			TestTrue(TEXT("もう一度で「魔法を使え」へ戻る"), GameMode->ExecuteBattleCommand(EEvsBattleCommand::Magic, Message) && Units->AreAllySpellsAllowed());
		}
		// まだ無いもの（と、持っていないたま・まもりふだ）は、理由を出して失敗する（成功を装わない）。
		for (const EEvsBattleCommand Stub : { EEvsBattleCommand::Ball, EEvsBattleCommand::Treasure, EEvsBattleCommand::Mercenary })
		{
			Message.Reset();
			TestTrue(FString::Printf(TEXT("%s は理由を出して失敗する（%s）"), EvsBattleCommand::Name(Stub), *Message), !GameMode->ExecuteBattleCommand(Stub, Message) && !Message.IsEmpty());
		}
		// 逃げる（DEC-176）：近くに敵がいれば戦闘中。主人公が 60m 離れて 3 秒たつと、戦闘が終わる。
		for (int32 Frame = 0; Frame < 10; ++Frame)
		{
			Wrapper.TickTestWorld(1.f / 60.f);
		}
		TestTrue(TEXT("近くに敵がいると戦闘中"), Battle->IsInBattle());
		Units->SetLeaderLocation(Leader + FVector(-6000.0, 0.0, 0.0));
		for (int32 Frame = 0; Frame < 60 * 4; ++Frame)
		{
			Units->SetLeaderLocation(Leader + FVector(-6000.0, 0.0, 0.0));
			Wrapper.TickTestWorld(1.f / 60.f);
		}
		TestFalse(TEXT("敵の気づく距離の外へ出て 3 秒たつと、戦闘が終わる（逃げた）"), Battle->IsInBattle());
		// ゲームオーバー（DEC-176）：題名へ戻り、ゲームを止める。はじめからで解ける。
		// その「はじめから」は、状態をすべて最初に戻す（DEC-179）。
		UEvsPartySubsystem* Party = GameInstance->GetSubsystem<UEvsPartySubsystem>();
		UEvsProgressSubsystem* Progress = GameInstance->GetSubsystem<UEvsProgressSubsystem>();
		Inventory->AddGold(777);
		Inventory->AddItem(TEXT("potion"), 3);
		Progress->SetFlag(TEXT("test.flag"));
		Progress->DayIndex = 5;
		GameMode->UseService(TEXT("recruit_a"), Message);
		Units->SetPartyOrder(EEvsPartyOrder::Hold);
		Flow->EnterGameOver();
		TestTrue(TEXT("ゲームオーバーで題名画面へ戻る"), Flow->IsGameOver() && Flow->GetState().Screen == EEvsScreen::Title);
		TestTrue(TEXT("はじめからで遊ぶ画面へ戻り、ゲームオーバーが解ける"), Flow->StartNewGame() && !Flow->IsGameOver() && Flow->GetState().Screen == EEvsScreen::Playing);
		TestTrue(TEXT("はじめからで所持金と持ち物が最初に戻る"), Inventory->GetState().Gold == 0 && Inventory->GetCount(TEXT("potion")) == 0);
		TestTrue(TEXT("進行の印と日付が最初に戻る"), !Progress->HasFlag(TEXT("test.flag")) && Progress->DayIndex == 0);
		TestEqual(TEXT("名簿が最初の主人公 1 人に戻る（雇った傭兵はいない）"), Party->GetRoster().Members.Num(), 1);
		TestEqual(TEXT("号令が追従に戻る"), Units->GetPartyOrder(), EEvsPartyOrder::Follow);
		EvsTestParty::JoinPair(GameMode->GetWorld());
		TestTrue(TEXT("あとから加わる仲間が、ワールドへ出る"), Party->GetRoster().Members.ContainsByPredicate([GameMode](const FEvsPartyMember& M) { return !M.Protagonist && GameMode->FindCompanionUnitId(M.PersonId) != 0; }));
		// 主人公がレベルアップしたら、戦いの能力（最大体力・攻撃）がすぐ上がる。
		// 以前は、傭兵の階級が上がったときしか能力を更新せず、主人公は装備を替えるまで強くならなかった（2026-12-03 に見つけた不具合）。
		{
			UEvsPartySubsystem* HeroParty = GameInstance->GetSubsystem<UEvsPartySubsystem>();
			// 試験のワールドには主人公のアクターがいないので、ここで出す（始まるときに人物として登録される）。試験の終わりまで残す。
			AEvsPlayerCharacter* HeroActor = World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Leader + FVector(0.0, 0.0, 200.0), FRotator::ZeroRotator);
			const int32 HeroUnit = HeroActor ? HeroActor->GetUnitId() : 0;
			int32 ExpEnemyType = INDEX_NONE;
			for (int32 Index = 0; Index < Master->Get().UnitTypes.Num() && ExpEnemyType == INDEX_NONE; ++Index)
			{
				const FEvsUnitTypeDef& T = Master->Get().UnitTypes[Index];
				ExpEnemyType = (T.Team == EEvsTeam::Enemy && T.ExpReward > 0) ? Index : INDEX_NONE;
			}
			auto FindHero = [HeroParty]() { return HeroParty->GetRoster().Members.FindByPredicate([](const FEvsPartyMember& M) { return M.Protagonist; }); };
			float MaxHpBefore = 0.f, AttackBefore = 0.f, DefenseBefore = 0.f;
			const bool bHasParty = TestNotNull(TEXT("仲間の名簿がある"), HeroParty) && TestNotNull(TEXT("名簿に主人公がいる"), FindHero());
			const bool bHasHeroUnit = TestTrue(TEXT("主人公の人物がワールドにいる"), HeroUnit != 0 && Units->GetUnitCombatStats(HeroUnit, MaxHpBefore, AttackBefore, DefenseBefore));
			if (TestTrue(TEXT("経験値をくれる敵の種類がある"), ExpEnemyType != INDEX_NONE) && bHasParty && bHasHeroUnit)
			{
				const int32 LevelBefore = FindHero()->Level;
				// レベルアップの直前まで経験値を足す（ここでは上がらない）。
				HeroParty->AwardExp(FMath::Max(0, EvsGrowth::LevelMinExp(Master->Get().Growth, LevelBefore + 1) - FindHero()->Exp - 1), 0);
				// 倒したあとのレベルは、原作の表（累計の経験値）で決まる。低いレベルでは 1 体で 2 つ以上上がることもある（DEC-239）。
				const int32 LevelExpected = EvsGrowth::LevelForExp(Master->Get().Growth, FindHero()->Exp + Master->Get().UnitTypes[ExpEnemyType].ExpReward);
				// 主人公が敵を倒した知らせを送る。
				FEvsUnitDeath Death;
				Death.UnitId = 987654;
				Death.TypeIndex = ExpEnemyType;
				Death.KillerUnitId = HeroUnit;
				Death.Team = EEvsTeam::Enemy;
				Units->OnUnitDied.Broadcast(Death);
				float MaxHpAfter = 0.f, AttackAfter = 0.f, DefenseAfter = 0.f;
				Units->GetUnitCombatStats(HeroUnit, MaxHpAfter, AttackAfter, DefenseAfter);
				TestTrue(TEXT("敵を倒して主人公のレベルが上がる"), LevelExpected > LevelBefore);
				TestEqual(TEXT("上がったレベルは、経験値の表どおり"), FindHero()->Level, LevelExpected);
				TestTrue(FString::Printf(TEXT("レベルアップで主人公の攻撃がすぐ上がる（%.1f → %.1f）"), AttackBefore, AttackAfter), AttackAfter > AttackBefore);
				TestTrue(FString::Printf(TEXT("レベルアップで主人公の最大体力がすぐ上がる（%.0f → %.0f）"), MaxHpBefore, MaxHpAfter), MaxHpAfter > MaxHpBefore);
			}
		}
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameServicesLoopTest, "Evs.Game.Loop.Services", EvsGameTestFlags)
bool FEvsGameServicesLoopTest::RunTest(const FString& Parameters)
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
	UEvsPartySubsystem* Party = GameInstance->GetSubsystem<UEvsPartySubsystem>();
	UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
	if (TestNotNull(TEXT("進行役"), GameMode))
	{
		TestEqual(TEXT("場面の定義どおり、施設が5つある（店・宿・雇い場・マジックギルド・たましいのほかんじょ）"), GameMode->GetServiceCount(), 5);
		const int32 PotionsBefore = Inventory->GetCount(TEXT("potion"));
		FString Message;
		// 店（DEC-181）：使うと一覧が開き、ゲームを止める。選んだ品を 1 つずつ買う。Tab・Esc で出る。
		UEvsScreenFlowSubsystem* ShopFlow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
		const TArray<const FEvsItemDef*> ShopItems = GameMode->GetShopItems(TEXT("shop_a"));
		TestTrue(TEXT("店の品は定義の並びのまま（がんやく・どくけし、そのあと武器・防具 8 品、最後にたま 3 種。DEC-221・仮置き）"), ShopItems.Num() == 13 && ShopItems[0]->Id == TEXT("potion") && ShopItems[1]->Id == TEXT("antidote") && ShopItems[2]->Id == TEXT("eq_tanken") && ShopItems[9]->Id == TEXT("eq_ki_tate"));
		TestTrue(TEXT("原作の値段：がんやく 73・どくけし 165（DEC-221）"), ShopItems[0]->Price == 73 && ShopItems[1]->Price == 165);
		TestTrue(FString::Printf(TEXT("店を使うと一覧が開く（%s）"), *Message), GameMode->UseService(TEXT("shop_a"), Message) && ShopFlow->GetState().Screen == EEvsScreen::Shop && ShopFlow->IsHoldingGame());
		TestFalse(TEXT("店の一覧の間は遊びの入力を受けない"), ShopFlow->AllowsGameplayInput());
		TestFalse(TEXT("お金がなければ買えない"), GameMode->BuyAtShopCursor(Message));
		Inventory->AddGold(300);
		TestTrue(FString::Printf(TEXT("先頭のがんやくを買える（%s）"), *Message), GameMode->BuyAtShopCursor(Message));
		TestTrue(TEXT("回復薬が1つ増え、お金が 73 減る"), Inventory->GetCount(TEXT("potion")) == PotionsBefore + 1 && Inventory->GetState().Gold == 227);
		ShopFlow->MoveShopCursor(1, ShopItems.Num());
		TestTrue(FString::Printf(TEXT("↓ で選んだどくけしを買える（%s）"), *Message), GameMode->BuyAtShopCursor(Message) && Inventory->GetCount(TEXT("antidote")) == 1 && Inventory->GetState().Gold == 62);
		// 売る（DEC-184）：「うる」に切り替えると、持ち物のうち売れる物が並ぶ。がんやくを選んで 1 つ売る。
		TestTrue(TEXT("「うる」に切り替えられる"), ShopFlow->ToggleShopSelling() && ShopFlow->GetState().bShopSelling);
		const TArray<const FEvsItemDef*> Sellable = GameMode->GetSellableItems();
		const int32 PotionRow = Sellable.IndexOfByPredicate([](const FEvsItemDef* Item) { return Item->Id == TEXT("potion"); });
		TestTrue(TEXT("売れる物の並びに、持っているがんやくがある"), PotionRow != INDEX_NONE && GameMode->GetShopListCount() == Sellable.Num());
		for (int32 Step = 0; Step < PotionRow; ++Step)
		{
			ShopFlow->MoveShopCursor(1, GameMode->GetShopListCount());
		}
		const int32 PotionsBeforeSell = Inventory->GetCount(TEXT("potion"));
		TestTrue(FString::Printf(TEXT("Enter でがんやくを売れる（%s）"), *Message), GameMode->ConfirmAtShopCursor(Message));
		TestTrue(TEXT("がんやくが 1 つ減り、お金が半値の 36 増える"), Inventory->GetCount(TEXT("potion")) == PotionsBeforeSell - 1 && Inventory->GetState().Gold == 98);
		TestTrue(TEXT("店の一覧を出ると遊ぶ画面へ戻り、止める要求も解ける"), ShopFlow->CloseShop() && ShopFlow->GetState().Screen == EEvsScreen::Playing && !ShopFlow->IsHoldingGame());
		TestFalse(TEXT("一覧が閉じていれば買えない"), GameMode->BuyAtShopCursor(Message));
		TestFalse(TEXT("一覧が閉じていれば売れない"), GameMode->ConfirmAtShopCursor(Message));
		Inventory->AddGold(72);	// 後ろの宿の確かめは、所持金 170 を前提にしている

		// 宿：仲間を1人戦闘不能にし、別の仲間の体力を減らしてから泊まる。
		const FEvsPartyMember* Downed = Party->GetRoster().Members.FindByPredicate([](const FEvsPartyMember& Member) { return !Member.Protagonist; });
		const int32 DownedId = Downed ? Downed->PersonId : 0;
		const FEvsPartyMember* Hurt = Party->GetRoster().Members.FindByPredicate([DownedId](const FEvsPartyMember& Member) { return !Member.Protagonist && Member.PersonId != DownedId; });
		const int32 HurtUnit = Hurt ? GameMode->FindCompanionUnitId(Hurt->PersonId) : 0;
		Party->SetMemberState(DownedId, EEvsMemberState::Down);
		Units->SetUnitHealth(HurtUnit, 1.f);
		Units->AddUnitStatus(HurtUnit, EEvsStatusKind::Poison, 1.f, 3.f);
		const int32 AlliesBefore = Units->GetAliveCount(EEvsTeam::Ally);
		// 前の試験が残した自動の記録を消してから泊まる（泊まった後に記録が作られることを確かめるため）。
		IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(EvsSave::AutoSlotIndex)), false, true, true);
		// 宿代は同行している人数 × 50（DEC-386）。戦闘不能の 1 人は数えない。
		const int32 InnGuests = Party->GetRoster().Members.FilterByPredicate([](const FEvsPartyMember& M) { return M.State == EEvsMemberState::Active; }).Num();
		TestEqual(TEXT("戦闘不能の 1 人のほかは、みな同行している（試験の前提）"), InnGuests, Party->GetRoster().Members.Num() - 1);
		Inventory->AddGold(InnGuests * 50 - 50);	// 泊まった後の所持金が 120 になるようにする
		TestTrue(FString::Printf(TEXT("宿に泊まれる（%s）"), *Message), GameMode->UseService(TEXT("inn_a"), Message));
		float Hp = 0.f;
		float MaxHp = 0.f;
		TestTrue(TEXT("泊まると体力が最大に戻る"), Units->GetUnitHealth(HurtUnit, Hp, MaxHp) && Hp == MaxHp);
		TestEqual(TEXT("泊まると重い毒（重さ 3）もすべて治る（DEC-209）"), Units->GetUnitPoisonLevel(HurtUnit), 0);
		const FEvsPartyMember* NotRevived = EvsParty::Find(Party->GetRoster(), DownedId);
		TestTrue(TEXT("泊まっても戦闘不能の仲間は戻らない（DEC-174）"), NotRevived && NotRevived->State == EEvsMemberState::Down);
		TestEqual(TEXT("お金が、同行している人数 × 50 減る（DEC-386）"), Inventory->GetState().Gold, 120);
		UEvsSaveSubsystem* Save = World->GetGameInstance()->GetSubsystem<UEvsSaveSubsystem>();
		TestTrue(TEXT("自動試験の枠の名前には「autotest_」が付く（利用者の記録を上書きしない）"), UEvsSaveSubsystem::SlotName(0).StartsWith(TEXT("autotest_")));
		TestTrue(TEXT("泊まると、自動の枠に記録される（DEC-186）"), Save && Save->DoesSlotExist(UEvsSaveSubsystem::SlotName(EvsSave::AutoSlotIndex)));

		// マジックギルド（DEC-174・DEC-190）：まず「なにを しますか？」が出る。いきかえらせる（1 人 50）と、きろくする。
		Inventory->AddGold(80);	// 後ろの確かめは、所持金 200 を前提にしている
		UEvsScreenFlowSubsystem* SlotsFlow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
		TestTrue(FString::Printf(TEXT("ギルドを使うと選択が出て、ゲームを止める（%s）"), *Message), GameMode->UseService(TEXT("guild_a"), Message)
			&& SlotsFlow->GetState().Screen == EEvsScreen::GuildMenu && SlotsFlow->IsHoldingGame());
		TestTrue(TEXT("選択を出しただけでは、生き返らせない"), EvsParty::Find(Party->GetRoster(), DownedId)->State == EEvsMemberState::Down && Inventory->GetState().Gold == 200);
		TestTrue(FString::Printf(TEXT("「いきかえらせる」で生き返らせる（%s）"), *Message), GameMode->ConfirmGuildMenu(Message));
		const FEvsPartyMember* Revived = EvsParty::Find(Party->GetRoster(), DownedId);
		TestTrue(TEXT("ギルドで戦闘不能の仲間が戻り、ワールドへ出る"), Revived && Revived->State == EEvsMemberState::Active && GameMode->FindCompanionUnitId(DownedId) != 0);
		TestEqual(TEXT("お金が 50 減る"), Inventory->GetState().Gold, 150);
		TestTrue(TEXT("生き返らせた後も、選択は開いたまま"), SlotsFlow->GetState().Screen == EEvsScreen::GuildMenu);
		TestFalse(FString::Printf(TEXT("戦闘不能の仲間がいなければ、生き返らせない（%s）"), *Message), GameMode->ConfirmGuildMenu(Message));
		TestEqual(TEXT("生き返らせなければお金は減らない"), Inventory->GetState().Gold, 150);
		SlotsFlow->MoveGuildCursor(1);
		TestTrue(FString::Printf(TEXT("「きろくする」で記録の枠の画面へ移る（%s）"), *Message), GameMode->ConfirmGuildMenu(Message)
			&& SlotsFlow->GetState().Screen == EEvsScreen::SaveSlots && !SlotsFlow->GetState().bSlotsLoad);
		SlotsFlow->CloseSaveSlots();
		TestTrue(TEXT("記録の枠の画面を閉じると、遊びへ戻る"), SlotsFlow->GetState().Screen == EEvsScreen::Playing && !SlotsFlow->IsHoldingGame());
		GameMode->UseService(TEXT("guild_a"), Message);
		TestTrue(TEXT("Esc（閉じる）でギルドを出ると遊びへ戻る"), SlotsFlow->CloseGuildMenu() && SlotsFlow->GetState().Screen == EEvsScreen::Playing && !SlotsFlow->IsHoldingGame());

		// たましいのほかんじょ（DEC-186）：枠を選んで記録する。題名へ戻り、つづきからその枠を選ぶと、記録したときに戻る。
		TestTrue(FString::Printf(TEXT("保管所を使うと「なにを しますか？」（きろくする・ふえにきろくする・フライをとうろくする）が開き、ゲームを止める（%s）"), *Message), GameMode->UseService(TEXT("vault_a"), Message)
			&& SlotsFlow->GetState().Screen == EEvsScreen::GuildMenu && SlotsFlow->GetState().bGuildVault && SlotsFlow->GetState().GuildCursor == EvsScreenFlow::VaultSaveRow && SlotsFlow->IsHoldingGame());
		TestTrue(FString::Printf(TEXT("保管所の「きろくする」で記録の枠の画面へ移る（%s）"), *Message), GameMode->ConfirmGuildMenu(Message)
			&& SlotsFlow->GetState().Screen == EEvsScreen::SaveSlots && !SlotsFlow->GetState().bSlotsLoad && SlotsFlow->IsHoldingGame());
		SlotsFlow->MoveSlotCursor(1);
		TestTrue(FString::Printf(TEXT("↓ で 2 を選び、記録できる（%s）"), *Message), GameMode->ConfirmSaveSlot(Message) && Save->DoesSlotExist(UEvsSaveSubsystem::SlotName(1)));
		TestTrue(TEXT("記録すると遊ぶ画面へ戻り、止める要求も解ける"), SlotsFlow->GetState().Screen == EEvsScreen::Playing && !SlotsFlow->IsHoldingGame());
		const FEvsSaveSummary Summary = Save->ReadSummary(UEvsSaveSubsystem::SlotName(1));
		const FEvsPartyMember* SummaryHero = EvsParty::FindProtagonist(Party->GetRoster());
		TestTrue(TEXT("記録の要約に、主人公の名前とレベル（名簿と同じ）と日時がある"), Summary.bReadable && SummaryHero && Summary.HeroLevel == SummaryHero->Level && !Summary.HeroName.IsEmpty() && !Summary.SavedAt.IsEmpty());
		TestFalse(TEXT("無い枠の要約は「無い」"), Save->ReadSummary(UEvsSaveSubsystem::SlotName(2)).bExists);
		Inventory->AddGold(7);	// 記録の後に変える（読み込むと戻る）
		SlotsFlow->OpenMenu(EEvsMenuTab::Settings);
		TestTrue(TEXT("メニューから題名へ戻れる"), SlotsFlow->ReturnToTitle() && SlotsFlow->GetState().Screen == EEvsScreen::Title && SlotsFlow->IsHoldingGame());
		TestTrue(FString::Printf(TEXT("題名の「つづきから」で枠の一覧が開く（%s）"), *Message), SlotsFlow->ContinueGame(Message) && SlotsFlow->GetState().Screen == EEvsScreen::SaveSlots && SlotsFlow->GetState().bSlotsLoad);
		TestEqual(TEXT("枠の一覧は、いちばん新しい記録の 2 を選んで始まる（DEC-345）"), SlotsFlow->GetState().SlotCursor, 1);
		SlotsFlow->MoveSlotCursor(1);
		TestFalse(FString::Printf(TEXT("記録の無い 3 は選べず、枠の画面のまま（%s）"), *Message), GameMode->ConfirmSaveSlot(Message) || SlotsFlow->GetState().Screen != EEvsScreen::SaveSlots);
		SlotsFlow->MoveSlotCursor(-1);
		TestTrue(FString::Printf(TEXT("2 を選ぶと、その記録から始まる（%s）"), *Message), GameMode->ConfirmSaveSlot(Message) && SlotsFlow->GetState().Screen == EEvsScreen::Playing && !SlotsFlow->IsHoldingGame());
		TestEqual(TEXT("所持金が記録したときに戻る"), Inventory->GetState().Gold, 150);

		// 雇い場（DEC-213）：原作の名前の傭兵を、並びの順に 1 人ずつ雇う。1 人 100（兵士）。お金が足りなければ雇えない。
		const int32 RosterBefore = Party->GetRoster().Members.Num();
		const int32 AlliesBeforeHire = Units->GetAliveCount(EEvsTeam::Ally);
		Inventory->AddGold(50);	// 150 → 200（2 人分）
		TestTrue(FString::Printf(TEXT("1人目を雇える（%s）"), *Message), GameMode->UseService(TEXT("recruit_a"), Message));
		TestTrue(FString::Printf(TEXT("2人目を雇える（%s）"), *Message), GameMode->UseService(TEXT("recruit_a"), Message));
		TestFalse(TEXT("お金が足りなければ 3人目は雇えない"), GameMode->UseService(TEXT("recruit_a"), Message));
		TestEqual(TEXT("名簿が2人増える"), Party->GetRoster().Members.Num(), RosterBefore + 2);
		TestEqual(TEXT("ワールドの仲間も2人増える"), Units->GetAliveCount(EEvsTeam::Ally), AlliesBeforeHire + 2);
		TestEqual(TEXT("お金が 100 × 2 減る"), Inventory->GetState().Gold, 0);
		const FEvsPartyMember* FirstHired = Party->GetRoster().Members.FindByPredicate([](const FEvsPartyMember& M) { return M.bMercenary; });
		TestTrue(TEXT("最初に雇えるのは原作の傭兵ユラト"), FirstHired && FirstHired->Name == TEXT("ユラト"));
		Inventory->AddGold(1000);	// 下の雇い直しのため
		TestTrue(TEXT("始めから仲間でない人は、雇うまで名簿にいない（試験の前提の確認）"), AlliesBefore <= AlliesBeforeHire);
		TestFalse(TEXT("ない施設は使えない"), GameMode->UseService(TEXT("no_such"), Message));

		// 維持費（DEC-177）：お金が 0 なら、雇った傭兵は去り、ワールドからも消える。
		{
			const int32 AlliesBeforeUpkeep = Units->GetAliveCount(EEvsTeam::Ally);
			const int32 MercCount = Party->GetRoster().Members.FilterByPredicate([](const FEvsPartyMember& M) { return M.bMercenary; }).Num();
			const int32 GoldBefore = Inventory->GetState().Gold;
			FEvsInventoryState Empty = Inventory->GetState();
			Empty.Gold = 0;
			Inventory->SetState(Empty);
			TestEqual(TEXT("お金が無ければ傭兵は全員去る"), GameMode->PayMercenaryUpkeep(), MercCount);
			TestEqual(TEXT("去った傭兵はワールドからも消える"), Units->GetAliveCount(EEvsTeam::Ally), AlliesBeforeUpkeep - MercCount);
			Empty.Gold = GoldBefore;
			Inventory->SetState(Empty);
			for (int32 I = 0; I < MercCount; ++I)
			{
				GameMode->UseService(TEXT("recruit_a"), Message);	// 雇い直して、下の試験を続ける
			}
			Empty = Inventory->GetState();
			Empty.Gold = GoldBefore;	// 雇い直した分のお金を戻し、下の試験の前提をそろえる
			Inventory->SetState(Empty);
		}

		// 傭兵（DEC-174）：雇った人は傭兵。倒れると名簿から外れ、雇い直せる。
		const FEvsPartyMember* Merc = Party->GetRoster().Members.FindByPredicate([](const FEvsPartyMember& M) { return M.bMercenary; });
		if (TestNotNull(TEXT("雇った人は傭兵"), Merc))
		{
			const int32 MercId = Merc->PersonId;
			bool bRemoved = false;
			TestTrue(TEXT("傭兵が倒れると名簿から外れる"), Party->MarkFallen(MercId, bRemoved) && bRemoved && !EvsParty::Find(Party->GetRoster(), MercId));
			TestTrue(FString::Printf(TEXT("同じ人を雇い直せる（%s）"), *Message), GameMode->UseService(TEXT("recruit_a"), Message) && EvsParty::Find(Party->GetRoster(), MercId));
			const FEvsPartyMember* Story = Party->GetRoster().Members.FindByPredicate([](const FEvsPartyMember& M) { return !M.Protagonist && !M.bMercenary; });
			if (TestNotNull(TEXT("物語の仲間がいる"), Story))
			{
				const int32 StoryId = Story->PersonId;
				TestTrue(TEXT("物語の仲間は倒れても名簿に残り、戦闘不能になる"), Party->MarkFallen(StoryId, bRemoved) && !bRemoved && EvsParty::Find(Party->GetRoster(), StoryId)->State == EEvsMemberState::Down);
			}
		}
	}
	// 試験で作った記録（「autotest_」の付いた枠）を消す。
	for (int32 Index = 0; Index < EvsSave::SlotCount; ++Index)
	{
		IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(Index)), false, true, true);
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

// ---------------- 会話と物語の進み具合（形だけ）----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameDialogueRulesTest, "Evs.Game.Rules.Dialogue", EvsGameTestFlags)
bool FEvsGameDialogueRulesTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("物語の印だけを数える"), EvsDialogue::CountStoryFlags({ TEXT("story.a"), TEXT("chest.x"), TEXT("story.b") }), 2);
	// 状況で変わる台詞（DEC-185）は、イベントの if で組む。試験は Evs.Game.Event.*。
	TestEqual(TEXT("クエストを終えた印の名前"), EvsQuest::DoneFlagName(TEXT("q1")), FName(TEXT("quest.q1")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameDialogueLoopTest, "Evs.Game.Loop.Dialogue", EvsGameTestFlags)
bool FEvsGameDialogueLoopTest::RunTest(const FString& Parameters)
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
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsProgressSubsystem* Progress = World->GetGameInstance()->GetSubsystem<UEvsProgressSubsystem>();
	if (TestNotNull(TEXT("進行役"), GameMode))
	{
		TestEqual(TEXT("場面の定義どおり、話せる人が3人いる"), GameMode->GetTalkerCount(), 3);
		auto StoryCount = [Progress]()
		{
			TArray<FName> Flags;
			Progress->GetFlags(Flags);
			return EvsDialogue::CountStoryFlags(Flags);
		};
		TestEqual(TEXT("始めは物語が進んでいない"), StoryCount(), 0);
		FString Speaker;
		FString First;
		FString Second;
		FString Third;
		FString Fourth;
		FString Offer;
		FString Message;
		UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>();
		TestTrue(TEXT("話せる"), GameMode->Talk(TEXT("talker_a"), Speaker, Offer));
		TestTrue(TEXT("依頼人の最初の言葉は依頼（DEC-183）"), Offer.StartsWith(TEXT("【依頼】")));
		TestEqual(TEXT("初めて話すと、物語が1つ進む"), StoryCount(), 1);
		FString CurrentSpeaker;
		FString CurrentLine;
		TestTrue(TEXT("話した直後は、画面に会話が出る"), GameMode->GetCurrentDialogue(CurrentSpeaker, CurrentLine) && CurrentLine == Offer && CurrentSpeaker == Speaker);
		TestTrue(TEXT("断れる"), GameMode->DeclineQuestOffer(Message) && Flow->GetState().Screen == EEvsScreen::Playing);
		TestTrue(TEXT("断っても、また話せば依頼が出る"), GameMode->Talk(TEXT("talker_a"), Speaker, Offer) && Flow->GetState().Screen == EEvsScreen::QuestOffer);
		TestTrue(TEXT("受けられる"), GameMode->AcceptQuestOffer(Message));
		// 受けた後は、一回の会話でふだんの台詞を順に送る（DEC-291）。話し直すと先頭から。
		double T = FPlatformTime::Seconds() + 10.0;
		auto Next = [&]() { T += 10.0; GameMode->AdvanceDialogue(T); return GameMode->GetCurrentDialogue(CurrentSpeaker, CurrentLine) ? CurrentLine : FString(); };
		GameMode->Talk(TEXT("talker_a"), Speaker, First);
		TestTrue(TEXT("台詞は仮であることを示す"), First.StartsWith(TEXT("【仮】")));
		Second = Next();
		Third = Next();
		TestNotEqual(TEXT("送ると次の台詞"), Second, First);
		TestTrue(TEXT("3つの台詞を送り終えると閉じる"), Next().IsEmpty() && !GameMode->IsDialogueOpen());
		GameMode->Talk(TEXT("talker_a"), Speaker, Fourth);
		TestEqual(TEXT("話し直すと先頭から"), Fourth, First);
		TestEqual(TEXT("同じ人と何度話しても、物語は1つしか進まない"), StoryCount(), 1);
		TestTrue(TEXT("別の人と話せる"), GameMode->Talk(TEXT("talker_b"), Speaker, First));
		TestEqual(TEXT("別の人と初めて話すと、物語がもう1つ進む"), StoryCount(), 2);
		GameMode->DeclineQuestOffer(Message);	// 仮の旅人も依頼人なので、依頼の画面を閉じておく
		// 状況で変わる台詞（DEC-185）：「魔物退治」を終えた印が立つと、仮の村人の台詞が変わり、その先頭から出る。
		const FEvsEventDef* VillagerEvent = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>()->Get().FindEvent(TEXT("talker_a"), TEXT("talk"));
		const FEvsEventCommand* AfterHunt = VillagerEvent ? EvsEvent::FindIf(*VillagerEvent, TEXT("quest.q_first_hunt")) : nullptr;
		const TArray<FString> AfterLines = AfterHunt ? EvsEvent::SayTexts(AfterHunt->Then) : TArray<FString>();
		if (TestTrue(TEXT("仮の村人のイベントに、クエストの後の台詞がある"), AfterLines.Num() > 1))
		{
			Progress->SetFlag(EvsQuest::DoneFlagName(TEXT("q_first_hunt")));
			FString After1;
			GameMode->Talk(TEXT("talker_a"), Speaker, After1);
			const FString After2 = Next();
			TestEqual(TEXT("印が立つと、状況の台詞の先頭から出る"), After1, AfterLines[0]);
			TestEqual(TEXT("送ると、状況の台詞の次へ進む"), After2, AfterLines[1]);
		}
		TestFalse(TEXT("いない人とは話せない"), GameMode->Talk(TEXT("no_such"), Speaker, First));
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameQuestLoopTest, "Evs.Game.Loop.Quest", EvsGameTestFlags)
bool FEvsGameQuestLoopTest::RunTest(const FString& Parameters)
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
	UEvsMasterDataSubsystem* Master = GameInstance->GetSubsystem<UEvsMasterDataSubsystem>();
	UEvsInventorySubsystem* Inventory = GameInstance->GetSubsystem<UEvsInventorySubsystem>();
	UEvsQuestSubsystem* Quest = GameInstance->GetSubsystem<UEvsQuestSubsystem>();
	if (!TestNotNull(TEXT("進行役"), GameMode) || !Units || !Flow || !Master || !Inventory || !Quest)
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	TestEqual(TEXT("クエストの定義に誤りが無い（前提の抜け・輪・目標の抜け）"), Master->GetLoadErrors().Num(), 0);
	auto State = [Quest](const TCHAR* Id)
	{
		const FEvsQuestProgress* P = EvsQuest::Find(Quest->GetLog(), FName(Id));
		return P ? P->State : EEvsQuestState::Inactive;
	};
	FString Speaker, Line, Message;
	auto TalkAndAccept = [&](const TCHAR* TalkerId, const TCHAR* QuestId)
	{
		const bool bOffered = GameMode->Talk(FName(TalkerId), Speaker, Line) && Flow->GetState().Screen == EEvsScreen::QuestOffer && Flow->GetState().OfferQuestId == FName(QuestId);
		return bOffered && GameMode->AcceptQuestOffer(Message) && State(QuestId) == EEvsQuestState::Active;
	};
	const FVector2D Origin = GameMode->GetScenarioOrigin();
	auto MoveLeaderToM = [&](const FVector2D& M)
	{
		Units->SetLeaderLocation(FVector((Origin.X + M.X) * 100.0, (Origin.Y + M.Y) * 100.0, 0.0));
	};

	// 集める：断ってもまた出る。持てば報告待ち、減れば戻る。報告で品物を渡し、報酬を受け取る。
	TestTrue(TEXT("仮の旅人が「薬あつめ」を頼む"), GameMode->Talk(TEXT("talker_b"), Speaker, Line) && Flow->GetState().OfferQuestId == TEXT("q_gather"));
	TestTrue(TEXT("断れる"), GameMode->DeclineQuestOffer(Message));
	TestEqual(TEXT("断ると受けていない"), State(TEXT("q_gather")), EEvsQuestState::Inactive);
	TestTrue(TEXT("また話せば受けられる"), TalkAndAccept(TEXT("talker_b"), TEXT("q_gather")));
	Inventory->RemoveItem(TEXT("potion"), Inventory->GetCount(TEXT("potion")));
	Inventory->AddItem(TEXT("potion"), 2);
	GameMode->UpdateQuestGoals();
	TestEqual(TEXT("2 つ持つと報告待ち"), State(TEXT("q_gather")), EEvsQuestState::Completed);
	Inventory->RemoveItem(TEXT("potion"), 1);
	GameMode->UpdateQuestGoals();
	TestEqual(TEXT("減ると進行中へ戻る"), State(TEXT("q_gather")), EEvsQuestState::Active);
	Inventory->AddItem(TEXT("potion"), 1);
	GameMode->UpdateQuestGoals();
	const int32 GoldBefore = Inventory->GetState().Gold;
	TestTrue(TEXT("依頼人に話して報告する"), GameMode->Talk(TEXT("talker_b"), Speaker, Line) && State(TEXT("q_gather")) == EEvsQuestState::Rewarded);
	TestEqual(TEXT("報告で品物を渡す"), Inventory->GetCount(TEXT("potion")), 0);
	TestEqual(TEXT("報酬のお金が入る"), Inventory->GetState().Gold, GoldBefore + Master->Get().FindQuest(TEXT("q_gather"))->RewardGold);

	// たどり着く：前提（薬あつめ）を済ませたので、次の依頼が出る。
	TestTrue(TEXT("前提を済ませると「見まわり」が出る"), TalkAndAccept(TEXT("talker_b"), TEXT("q_scout")));
	GameMode->UpdateQuestGoals();
	TestEqual(TEXT("離れている間は進行中"), State(TEXT("q_scout")), EEvsQuestState::Active);
	MoveLeaderToM(Master->Get().FindQuest(TEXT("q_scout"))->TargetLocation + FVector2D(2.0, 0.0));
	GameMode->UpdateQuestGoals();
	TestEqual(TEXT("印の円に入ると報告待ち"), State(TEXT("q_scout")), EEvsQuestState::Completed);
	TestTrue(TEXT("報告できる"), GameMode->Talk(TEXT("talker_b"), Speaker, Line) && State(TEXT("q_scout")) == EEvsQuestState::Rewarded);

	// 話す：前提（魔物退治）が済むまで、仮の村人は「ことづて」を頼まない。
	TestTrue(TEXT("始めは「魔物退治」を頼む"), GameMode->Talk(TEXT("talker_a"), Speaker, Line) && Flow->GetState().OfferQuestId == TEXT("q_first_hunt"));
	GameMode->AcceptQuestOffer(Message);
	for (int32 Index = 0; Index < 10; ++Index)
	{
		Quest->NotifyKill(TEXT("mon_001"));
	}
	TestTrue(TEXT("魔物退治を報告する"), GameMode->Talk(TEXT("talker_a"), Speaker, Line) && State(TEXT("q_first_hunt")) == EEvsQuestState::Rewarded);
	TestTrue(TEXT("報酬を受け取ると、終えた印が立つ（DEC-185）"), GameInstance->GetSubsystem<UEvsProgressSubsystem>()->HasFlag(EvsQuest::DoneFlagName(TEXT("q_first_hunt"))));
	TestTrue(TEXT("次に「ことづて」を頼む"), TalkAndAccept(TEXT("talker_a"), TEXT("q_message")));
	GameMode->Talk(TEXT("talker_b"), Speaker, Line);
	TestEqual(TEXT("相手（仮の旅人）に話すと報告待ち"), State(TEXT("q_message")), EEvsQuestState::Completed);
	TestTrue(TEXT("報告できる"), GameMode->Talk(TEXT("talker_a"), Speaker, Line) && State(TEXT("q_message")) == EEvsQuestState::Rewarded);

	// 護衛：連れている間は主人公について歩き、行き先の円に入ると報告待ち。失敗は無い。
	AEvsTalker* Lost = GameMode->FindTalker(TEXT("talker_c"));
	TestNotNull(TEXT("仮の迷子がいる"), Lost);
	MoveLeaderToM(FVector2D(40.0, -36.0));
	TestTrue(TEXT("仮の迷子が「迷子の道案内」を頼む"), TalkAndAccept(TEXT("talker_c"), TEXT("q_escort")));
	GameMode->UpdateQuestGoals();
	TestTrue(TEXT("受けると、ついて歩く"), Lost && Lost->IsFollowing());
	const FVector2D Goal = Master->Get().FindQuest(TEXT("q_escort"))->TargetLocation;
	MoveLeaderToM(Goal);
	for (int32 Frame = 0; Frame < 60 * 12 && State(TEXT("q_escort")) == EEvsQuestState::Active; ++Frame)
	{
		Wrapper.TickTestWorld(1.f / 60.f);
		if (Frame % 15 == 0)
		{
			GameMode->UpdateQuestGoals();
		}
	}
	FVector2D LostM;
	GameMode->GetTalkerLocationM(TEXT("talker_c"), LostM);
	AddInfo(FString::Printf(TEXT("仮の迷子の位置 (%.1f, %.1f)m・行き先 (%.1f, %.1f)m"), LostM.X, LostM.Y, Goal.X, Goal.Y));
	TestEqual(TEXT("連れて行き先に着くと報告待ち"), State(TEXT("q_escort")), EEvsQuestState::Completed);
	TestTrue(TEXT("着いたら、ついて歩くのをやめる"), Lost && !Lost->IsFollowing());
	TestTrue(TEXT("報告できる"), GameMode->Talk(TEXT("talker_c"), Speaker, Line) && State(TEXT("q_escort")) == EEvsQuestState::Rewarded);

	// はじめから：連れていた人は元の場所へ戻り、クエストは受ける前に戻る。
	GameMode->ResetForNewGame();
	GameMode->GetTalkerLocationM(TEXT("talker_c"), LostM);
	TestTrue(TEXT("はじめからで、仮の迷子は元の場所へ戻る"), LostM.Equals(FVector2D(40.0, -40.0), 0.5));
	TestEqual(TEXT("はじめからで、クエストは受ける前に戻る"), State(TEXT("q_escort")), EEvsQuestState::Inactive);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// ---------------- 行動ブロックの編集（形だけ）----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameBehaviorEditRulesTest, "Evs.Game.Rules.BehaviorEdit", EvsGameTestFlags)
bool FEvsGameBehaviorEditRulesTest::RunTest(const FString& Parameters)
{
	// もし 敵が 40m 以内 なら 攻撃、そうでなければ 付いていく。
	FEvsBehaviorProgram Program;
	Program.Name = TEXT("test");
	FEvsBehaviorBlock If;
	If.Id = 1;
	If.Kind = EEvsBlockKind::If;
	If.Condition = EEvsCondition::EnemyWithin;
	If.Param = 40.f;
	If.Then = { 2 };
	If.Else = { 3 };
	FEvsBehaviorBlock Attack;
	Attack.Id = 2;
	Attack.Action = EEvsAction::AttackNearest;
	FEvsBehaviorBlock Follow;
	Follow.Id = 3;
	Follow.Action = EEvsAction::FollowLeader;
	Program.Blocks = { If, Attack, Follow };
	Program.Root = { 1 };

	const TArray<FEvsBlockLine> Lines = EvsBehaviorEdit::Flatten(Program);
	TestEqual(TEXT("条件・攻撃・そうでなければ・付いていく、の4行に並ぶ"), Lines.Num(), 4);
	TestTrue(TEXT("入れ子の深さが付く"), Lines.Num() == 4 && Lines[0].Depth == 0 && Lines[1].Depth == 1 && Lines[2].BlockId == -1 && Lines[3].Depth == 1);
	TestTrue(TEXT("条件は言葉で出る"), Lines.Num() > 0 && Lines[0].Text.Contains(TEXT("40m")));

	FString Message;
	TestTrue(TEXT("条件の数値を変えられる"), EvsBehaviorEdit::ChangeBlock(Program, 1, Message));
	TestEqual(TEXT("数値は 10 増える"), Program.Blocks[0].Param, 50.f);
	Program.Blocks[0].Param = 100.f;
	EvsBehaviorEdit::ChangeBlock(Program, 1, Message);
	TestEqual(TEXT("100 の次は 10"), Program.Blocks[0].Param, 10.f);

	TestTrue(TEXT("行動を変えられる"), EvsBehaviorEdit::ChangeBlock(Program, 2, Message));
	TestEqual(TEXT("攻撃の次は、いちばん弱った敵を攻撃（DEC-196）"), Program.Blocks[1].Action, EEvsAction::AttackWeakest);
	EvsBehaviorEdit::ChangeBlock(Program, 2, Message);
	TestEqual(TEXT("弱った敵の次は付いていく"), Program.Blocks[1].Action, EEvsAction::FollowLeader);
	EvsBehaviorEdit::ChangeBlock(Program, 2, Message);
	TestEqual(TEXT("付いていくの次は待つ"), Program.Blocks[1].Action, EEvsAction::HoldPosition);
	EvsBehaviorEdit::ChangeBlock(Program, 2, Message);
	TestEqual(TEXT("待つの次は回復（実装済み）"), Program.Blocks[1].Action, EEvsAction::HealWeakestAlly);
	EvsBehaviorEdit::ChangeBlock(Program, 2, Message);
	TestEqual(TEXT("回復の次は治療（DEC-202）"), Program.Blocks[1].Action, EEvsAction::CureAlly);
	TestTrue(TEXT("治療は言葉で出る"), Message.Contains(TEXT("状態異常の味方を治す")));
	EvsBehaviorEdit::ChangeBlock(Program, 2, Message);
	TestEqual(TEXT("治療の次は強化（DEC-202）"), Program.Blocks[1].Action, EEvsAction::BuffAllies);
	TestTrue(TEXT("強化は言葉で出る"), Message.Contains(TEXT("近くの味方を強める")));
	EvsBehaviorEdit::ChangeBlock(Program, 2, Message);
	TestEqual(TEXT("強化の次は魔法"), Program.Blocks[1].Action, EEvsAction::CastSpell);
	EvsBehaviorEdit::ChangeBlock(Program, 2, Message);
	TestEqual(TEXT("魔法の次は下がる（DEC-196）"), Program.Blocks[1].Action, EEvsAction::Retreat);
	EvsBehaviorEdit::ChangeBlock(Program, 2, Message);
	TestEqual(TEXT("下がるの次は攻撃へ戻る"), Program.Blocks[1].Action, EEvsAction::AttackNearest);

	FEvsBehaviorBlock Order;
	Order.Id = 4;
	Order.Kind = EEvsBlockKind::If;
	Order.Condition = EEvsCondition::OrderIs;
	Order.Then = { 2 };
	FEvsBehaviorProgram Fixed = Program;
	Fixed.Blocks.Add(Order);
	const FEvsBehaviorProgram Before = Fixed;
	TestTrue(TEXT("号令の条件は、追従 → 攻撃 と回せる"), EvsBehaviorEdit::ChangeBlock(Fixed, 4, Message));
	TestEqual(TEXT("号令は攻撃になる"), Fixed.Blocks.Last().Param, static_cast<float>(EEvsPartyOrder::Attack));
	TestFalse(TEXT("ないブロックは変えられない"), EvsBehaviorEdit::ChangeBlock(Fixed, 99, Message));
	TestEqual(TEXT("変えられなかったときは何も変わらない"), Fixed.Blocks.Num(), Before.Blocks.Num());
	return true;
}

// 役割ごとのプログラムと、一人だけの上書き（DEC-106・111）。保存を重ねても役割のプログラムは残る。
// パーティーの管理（仕様書 06.06〜06.08・14.04、DEC-161・171）：組・号令（全体・組・1 人）・役割（行動の型）・一覧の並べ替えと絞り込み。
// 経験値は主人公だけ、仲間は定義のレベルのまま（DEC-172）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameGrowthHeroOnlyTest, "Evs.Game.Rules.GrowthHeroOnly", EvsGameTestFlags)
bool FEvsGameGrowthHeroOnlyTest::RunTest(const FString& Parameters)
{
	FEvsMasterData TableData;
	TArray<FString> TableErrors;
	if (!TestTrue(TEXT("GameData を読める（成長の表を含む）"), TableData.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), TableErrors)))
	{
		return false;
	}
	const FEvsGrowthTable& Table = TableData.Growth;
	FEvsPartyRoster Roster;
	FString Error;
	EvsParty::AddMember(Roster, MakePerson(1, TEXT("主人公"), true), Error);
	FEvsPersonDef Early = MakePerson(2, TEXT("序盤の仲間"), false);
	FEvsPersonDef Late = MakePerson(3, TEXT("後の仲間"), false);
	Late.Level = 30;
	FEvsPersonDef Wrong = MakePerson(4, TEXT("範囲外"), false);
	Wrong.Level = 500;
	EvsParty::AddMember(Roster, Early, Error);
	EvsParty::AddMember(Roster, Late, Error);
	EvsParty::AddMember(Roster, Wrong, Error);
	TestEqual(TEXT("レベルの無い人物は 0"), EvsParty::Find(Roster, 2)->Level, 0);
	TestEqual(TEXT("定義のレベルで加わる"), EvsParty::Find(Roster, 3)->Level, 30);
	TestEqual(TEXT("上限を超えるレベルは上限に収める"), EvsParty::Find(Roster, 4)->Level, EvsGrowth::MaxLevel);
	const int32 Ups = EvsGrowth::AwardExp(Roster, EvsGrowth::LevelMinExp(Table, 2), 0, Table).HeroLevelUps;
	TestEqual(TEXT("主人公は 2 つ上がる"), Ups, 2);
	TestEqual(TEXT("主人公のレベル"), EvsParty::FindProtagonist(Roster)->Level, 2);
	TestTrue(TEXT("仲間はレベルも経験値も変わらない"), EvsParty::Find(Roster, 2)->Level == 0 && EvsParty::Find(Roster, 2)->Exp == 0 && EvsParty::Find(Roster, 3)->Level == 30 && EvsParty::Find(Roster, 3)->Exp == 0);
	EvsParty::Find(Roster, 1)->State = EEvsMemberState::Down;
	TestEqual(TEXT("主人公が倒れている間はもらわない"), EvsGrowth::AwardExp(Roster, 100000, 0, Table).HeroLevelUps, 0);
	FEvsPartyRoster Empty;
	TestEqual(TEXT("主人公がいなければ誰ももらわない"), EvsGrowth::AwardExp(Empty, 100000, 0, Table).HeroLevelUps, 0);

	// 傭兵（DEC-174）：倒したのが傭兵なら、その傭兵の階級の経験値になり、主人公はもらわない。
	EvsParty::Find(Roster, 1)->State = EEvsMemberState::Active;
	FEvsPersonDef MercDef = MakePerson(9, TEXT("傭兵"), false);
	EvsParty::AddMember(Roster, MercDef, Error);
	EvsParty::Find(Roster, 9)->bMercenary = true;
	const int32 HeroExpBefore = EvsParty::Find(Roster, 1)->Exp;
	const EvsGrowth::FExpResult ByMerc = EvsGrowth::AwardExp(Roster, EvsGrowth::RankDef(Table, 2)->MinExp, 9, Table);
	TestTrue(TEXT("傭兵が倒すと、傭兵の階級が 1 つ上がる"), ByMerc.MercenaryPersonId == 9 && ByMerc.RankUps == 1 && EvsParty::Find(Roster, 9)->Rank == 2);
	TestTrue(TEXT("そのとき主人公はもらわない"), ByMerc.HeroLevelUps == 0 && EvsParty::Find(Roster, 1)->Exp == HeroExpBefore);
	const EvsGrowth::FExpResult ByStory = EvsGrowth::AwardExp(Roster, 10, 2, Table);
	TestTrue(TEXT("物語の仲間が倒すと、主人公がもらう"), ByStory.MercenaryPersonId == 0 && EvsParty::Find(Roster, 1)->Exp == HeroExpBefore + 10);
	TestEqual(TEXT("物語の仲間は育たない"), EvsParty::Find(Roster, 2)->Level, 0);
	EvsGrowth::AwardExp(Roster, 100000000, 9, Table);
	TestTrue(TEXT("階級は 10 で止まり、経験値は上限（4000）で止まる"), EvsParty::Find(Roster, 9)->Rank == EvsGrowth::MaxRank && EvsParty::Find(Roster, 9)->RankExp == Table.MercExpCap);
	TestTrue(TEXT("階級の名前（1 は兵士、10 はゴッドハンド）"), EvsGrowth::RankName(Table, 1) == TEXT("兵士") && EvsGrowth::RankName(Table, 10) == TEXT("ゴッドハンド"));
	EvsParty::Find(Roster, 9)->State = EEvsMemberState::Down;
	TestEqual(TEXT("倒れている傭兵が倒した扱いなら、主人公がもらう"), EvsGrowth::AwardExp(Roster, 5, 9, Table).MercenaryPersonId, 0);

	// 傭兵の維持費（DEC-177）。
	FEvsPartyRoster Pay;
	EvsParty::AddMember(Pay, MakePerson(1, TEXT("主人公"), true), Error);
	for (int32 Id = 2; Id <= 4; ++Id)
	{
		EvsParty::AddMember(Pay, MakePerson(Id, *FString::Printf(TEXT("傭兵%d"), Id), false), Error);
		Pay.Members.Last().bMercenary = true;
		Pay.Members.Last().Rank = Id - 1;	// 階級 1・2・3
	}
	EvsParty::AddMember(Pay, MakePerson(5, TEXT("物語の仲間"), false), Error);
	const int32 All = EvsServices::UpkeepFor(1) + EvsServices::UpkeepFor(2) + EvsServices::UpkeepFor(3);
	FEvsInventoryState Purse;
	EvsInventory::AddGold(Purse, All);
	int32 Paid = 0;
	TestEqual(TEXT("払えれば誰も去らない"), EvsServices::PayUpkeep(Pay, Purse, Paid).Num(), 0);
	TestTrue(TEXT("傭兵 3 人分を払い、物語の仲間の分は払わない"), Paid == All && Purse.Gold == 0 && Pay.Members.Num() == 5);
	EvsInventory::AddGold(Purse, EvsServices::UpkeepFor(1) + EvsServices::UpkeepFor(2));
	const TArray<TPair<int32, FString>> Gone = EvsServices::PayUpkeep(Pay, Purse, Paid);
	TestTrue(TEXT("足りなければ、階級の高い傭兵から去る"), Gone.Num() == 1 && Gone[0].Key == 4 && !EvsParty::Find(Pay, 4));
	TestTrue(TEXT("残りの全員分を払う"), Paid == EvsServices::UpkeepFor(1) + EvsServices::UpkeepFor(2) && Purse.Gold == 0);
	TestEqual(TEXT("お金が 0 なら傭兵は全員去り、物語の仲間は残る"), EvsServices::PayUpkeep(Pay, Purse, Paid).Num(), 2);
	TestTrue(TEXT("物語の仲間と主人公は残る"), Pay.Members.Num() == 2 && EvsParty::Find(Pay, 5) && Paid == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePartyManageTest, "Evs.Game.Rules.PartyManage", EvsGameTestFlags)
bool FEvsGamePartyManageTest::RunTest(const FString& Parameters)
{
	FEvsPartyRoster Roster;
	FString Error;
	EvsParty::AddMember(Roster, MakePerson(1, TEXT("主人公"), true), Error);
	for (int32 Id = 2; Id <= 101; ++Id)	// 仲間 100 人
	{
		FEvsPersonDef Person = MakePerson(Id, *FString::Printf(TEXT("仲間%03d"), Id), false);
		Person.UnitType = TEXT("ally_fighter");
		EvsParty::AddMember(Roster, Person, Error);
		Roster.Members.Last().Level = 1 + Id % 7;
	}
	TestTrue(TEXT("最初は全員 1 組・全体の号令に従う"), !Roster.Members.ContainsByPredicate([](const FEvsPartyMember& M) { return M.Squad != 1 || M.bHasOrder; }));

	// 組
	TestTrue(TEXT("組を変えられる"), EvsParty::SetSquad(Roster, 2, 3, Error) && EvsParty::Find(Roster, 2)->Squad == 3);
	TestFalse(TEXT("組は 1〜4 だけ（0）"), EvsParty::SetSquad(Roster, 2, 0, Error));
	TestFalse(TEXT("組は 1〜4 だけ（5）"), EvsParty::SetSquad(Roster, 2, 5, Error));
	TestFalse(TEXT("主人公の組は変えない"), EvsParty::SetSquad(Roster, 1, 2, Error));
	TestFalse(TEXT("名簿にいない人の組は変えない"), EvsParty::SetSquad(Roster, 999, 2, Error));
	for (int32 Id = 3; Id <= 11; ++Id)
	{
		EvsParty::SetSquad(Roster, Id, 2, Error);	// 3〜11 は 2 組
	}

	// 号令：新しく出したものが勝つ
	EEvsPartyOrder Global = EEvsPartyOrder::Follow;
	TestEqual(TEXT("2 組へ号令を出すと、2 組の 9 人だけが対象"), EvsParty::OrderSquad(Roster, 2, EEvsPartyOrder::Hold), 9);
	TestEqual(TEXT("2 組の人は待機"), EvsParty::EffectiveOrder(*EvsParty::Find(Roster, 5), Global), EEvsPartyOrder::Hold);
	TestEqual(TEXT("ほかの組の人は全体の号令（追従）のまま"), EvsParty::EffectiveOrder(*EvsParty::Find(Roster, 20), Global), EEvsPartyOrder::Follow);
	TestEqual(TEXT("3 組の人（2 組へ出した号令は届かない）"), EvsParty::EffectiveOrder(*EvsParty::Find(Roster, 2), Global), EEvsPartyOrder::Follow);
	TestTrue(TEXT("1 人へ号令を出せる"), EvsParty::OrderPerson(Roster, 5, EEvsPartyOrder::Attack, Error));
	TestEqual(TEXT("1 人への号令は、組への号令を上書きする"), EvsParty::EffectiveOrder(*EvsParty::Find(Roster, 5), Global), EEvsPartyOrder::Attack);
	TestEqual(TEXT("同じ組のほかの人は待機のまま"), EvsParty::EffectiveOrder(*EvsParty::Find(Roster, 6), Global), EEvsPartyOrder::Hold);
	TestFalse(TEXT("主人公には号令を出さない"), EvsParty::OrderPerson(Roster, 1, EEvsPartyOrder::Hold, Error));
	TestEqual(TEXT("個別の号令の表は 9 人分"), EvsParty::PersonOrders(Roster).Num(), 9);
	EvsParty::OrderAll(Roster, Global, EEvsPartyOrder::Attack);
	TestEqual(TEXT("全体への号令で全体の号令が変わる"), Global, EEvsPartyOrder::Attack);
	TestEqual(TEXT("全体への号令は、個別の号令をすべて消す"), EvsParty::PersonOrders(Roster).Num(), 0);
	TestEqual(TEXT("全体への号令の後は、全員がその号令"), EvsParty::EffectiveOrder(*EvsParty::Find(Roster, 5), Global), EEvsPartyOrder::Attack);
	TestEqual(TEXT("組への号令の後に組を移っても、その人の号令は残る（上書きするまで続く）"),
		(EvsParty::OrderSquad(Roster, 2, EEvsPartyOrder::Hold), EvsParty::SetSquad(Roster, 3, 4, Error), EvsParty::EffectiveOrder(*EvsParty::Find(Roster, 3), Global)), EEvsPartyOrder::Hold);

	// 役割（行動の型）
	TArray<FEvsUnitTypeDef> Types;
	auto AddType = [&Types](const TCHAR* Id, const TCHAR* Name, EEvsTeam Team, const TCHAR* Behavior)
	{
		FEvsUnitTypeDef Type;
		Type.Id = Id;
		Type.Name = Name;
		Type.Team = Team;
		Type.Behavior = Behavior;
		Types.Add(Type);
	};
	AddType(TEXT("hero"), TEXT("主人公"), EEvsTeam::Ally, TEXT(""));
	AddType(TEXT("ally_fighter"), TEXT("前衛"), EEvsTeam::Ally, TEXT("companion_fighter"));
	AddType(TEXT("ally_guard"), TEXT("盾役"), EEvsTeam::Ally, TEXT("companion_guard"));
	AddType(TEXT("enemy_grunt"), TEXT("魔物"), EEvsTeam::Enemy, TEXT("enemy_default"));
	TestEqual(TEXT("選べる役割は、行動プログラムを持つ味方の種類だけ"), EvsParty::RoleTypes(Types).Num(), 2);
	TestEqual(TEXT("最初の役割は自分の種類"), EvsParty::RoleOf(*EvsParty::Find(Roster, 7), Types), FName(TEXT("ally_fighter")));
	TestTrue(TEXT("役割を盾役に変えられる"), EvsParty::SetRole(Roster, 7, TEXT("ally_guard"), Types, Error));
	const FEvsPartyMember* Guard = EvsParty::Find(Roster, 7);
	TestTrue(TEXT("盾役の行動プログラムを使い、表示の役割も盾役"), Guard->BehaviorOverride == TEXT("companion_guard") && Guard->Role == TEXT("盾役")
		&& EvsParty::BehaviorNameFor(*Guard, Types[1]) == TEXT("companion_guard") && EvsParty::RoleOf(*Guard, Types) == FName(TEXT("ally_guard")));
	TestTrue(TEXT("自分の種類へ戻すと上書きが消える"), EvsParty::SetRole(Roster, 7, TEXT("ally_fighter"), Types, Error) && EvsParty::Find(Roster, 7)->BehaviorOverride.IsEmpty());
	TestFalse(TEXT("敵の種類は役割に選べない"), EvsParty::SetRole(Roster, 7, TEXT("enemy_grunt"), Types, Error));
	TestFalse(TEXT("主人公の種類は役割に選べない"), EvsParty::SetRole(Roster, 7, TEXT("hero"), Types, Error));
	TestFalse(TEXT("主人公の役割は変えない"), EvsParty::SetRole(Roster, 1, TEXT("ally_guard"), Types, Error));
	// 決まった人物の種類（原作の仲間。DEC-213）は役割の候補に出ず、同じ行動プログラムの役割の型を役割とみなす。
	{
		TArray<FEvsUnitTypeDef> WithChar = Types;
		FEvsUnitTypeDef Jino;
		Jino.Id = TEXT("comp_jino");
		Jino.Name = TEXT("ジノー");
		Jino.Team = EEvsTeam::Ally;
		Jino.Behavior = TEXT("companion_fighter");
		Jino.Character = true;
		WithChar.Add(Jino);
		TestEqual(TEXT("決まった人物の種類は、役割の候補に出ない"), EvsParty::RoleTypes(WithChar).Num(), 2);
		FEvsPartyRoster CharRoster;
		FEvsPersonDef JinoPerson = MakePerson(2, TEXT("ジノー"), false);
		JinoPerson.UnitType = TEXT("comp_jino");
		EvsParty::AddMember(CharRoster, JinoPerson, Error);
		TestEqual(TEXT("決まった人物の最初の役割は、同じ行動プログラムの型（前衛）"), EvsParty::RoleOf(*EvsParty::Find(CharRoster, 2), WithChar), FName(TEXT("ally_fighter")));
		TestTrue(TEXT("盾役に変えられる"), EvsParty::SetRole(CharRoster, 2, TEXT("ally_guard"), WithChar, Error) && EvsParty::Find(CharRoster, 2)->BehaviorOverride == TEXT("companion_guard"));
		TestTrue(TEXT("前衛へ戻すと上書きが消える（元に戻る）"), EvsParty::SetRole(CharRoster, 2, TEXT("ally_fighter"), WithChar, Error) && EvsParty::Find(CharRoster, 2)->BehaviorOverride.IsEmpty());
	}
	EvsParty::Find(Roster, 8)->BehaviorOverride = EvsParty::PersonalProgramName(8);
	TestEqual(TEXT("個別のプログラムを使う人の役割は「無し」"), EvsParty::RoleOf(*EvsParty::Find(Roster, 8), Types), FName(NAME_None));

	// 一覧（管理画面）
	TestEqual(TEXT("全員を出すと 101 人"), EvsPartyView::Rows(Roster, EEvsPartySort::Roster, 0).Num(), 101);
	int32 Total = 0;
	for (int32 Filter = 1; Filter <= EvsParty::SquadCount; ++Filter)
	{
		Total += EvsPartyView::Rows(Roster, EEvsPartySort::Roster, Filter).Num();
	}
	TestEqual(TEXT("組ごとに絞り込んだ人数の合計は、主人公を除く 100 人"), Total, 100);
	TestEqual(TEXT("2 組の人数"), EvsPartyView::Rows(Roster, EEvsPartySort::Roster, 2).Num(), 8);
	EvsParty::Find(Roster, 50)->State = EEvsMemberState::Down;
	TestEqual(TEXT("戦闘不能で絞り込む"), EvsPartyView::Rows(Roster, EEvsPartySort::Roster, EvsParty::SquadCount + 1), TArray<int32>({ 50 }));
	const TArray<int32> ByLevel = EvsPartyView::Rows(Roster, EEvsPartySort::Level, 0);
	bool bDescending = true;
	for (int32 I = 1; I < ByLevel.Num(); ++I)
	{
		bDescending &= EvsParty::Find(Roster, ByLevel[I - 1])->Level >= EvsParty::Find(Roster, ByLevel[I])->Level;
	}
	TestTrue(TEXT("レベルで並べると高い順"), bDescending && ByLevel.Num() == 101);
	const TArray<int32> BySquad = EvsPartyView::Rows(Roster, EEvsPartySort::Squad, 0);
	TestTrue(TEXT("組で並べると主人公が先頭、そのあと 1 組から"), BySquad.Num() == 101 && BySquad[0] == 1 && EvsParty::Find(Roster, BySquad[1])->Squad == 1 && EvsParty::Find(Roster, BySquad.Last())->Squad == 4);
	TestEqual(TEXT("選んだ人が一覧にいれば、その人のまま"), EvsPartyView::KeepSelection(ByLevel, 50), 50);
	TestEqual(TEXT("選んだ人が一覧にいなければ先頭"), EvsPartyView::KeepSelection(EvsPartyView::Rows(Roster, EEvsPartySort::Roster, 2), 50), EvsPartyView::Rows(Roster, EEvsPartySort::Roster, 2)[0]);
	TestEqual(TEXT("一覧が空なら 0"), EvsPartyView::KeepSelection(TArray<int32>(), 50), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameBehaviorRolesTest, "Evs.Game.Rules.BehaviorRoles", EvsGameTestFlags)
bool FEvsGameBehaviorRolesTest::RunTest(const FString& Parameters)
{
	auto MakeProgram = [](const TCHAR* Name, EEvsAction Action)
	{
		FEvsBehaviorProgram Program;
		Program.Name = Name;
		FEvsBehaviorBlock Block;
		Block.Id = 1;
		Block.Kind = EEvsBlockKind::Action;
		Block.Action = Action;
		Program.Blocks = { Block };
		Program.Root = { 1 };
		return Program;
	};
	TArray<FEvsBehaviorProgram> Programs = { MakeProgram(TEXT("companion_fighter"), EEvsAction::AttackNearest), MakeProgram(TEXT("companion_guard"), EEvsAction::FollowLeader) };
	FEvsUnitTypeDef Fighter;
	Fighter.Id = TEXT("ally_fighter");
	Fighter.Behavior = TEXT("companion_fighter");
	FEvsPartyMember Member;
	Member.PersonId = 7;
	Member.Name = TEXT("試しの仲間");
	TestEqual(TEXT("上書きが無ければ役割のプログラム"), EvsParty::BehaviorNameFor(Member, Fighter), FString(TEXT("companion_fighter")));

	FString Name;
	FString Error;
	TestTrue(TEXT("この人だけのプログラムを作れる"), EvsBehaviorEdit::MakePersonalProgram(Programs, Member, Fighter, Name, Error));
	TestEqual(TEXT("名前は person_<人物ID>"), Name, FString(TEXT("person_7")));
	TestEqual(TEXT("上書きの欄に入る"), Member.BehaviorOverride, Name);
	TestEqual(TEXT("この人は個別のプログラムを使う"), EvsParty::BehaviorNameFor(Member, Fighter), Name);
	const FEvsBehaviorProgram* Personal = Programs.FindByPredicate([&Name](const FEvsBehaviorProgram& P) { return P.Name == Name; });
	TestTrue(TEXT("中身は役割のプログラムの写し"), Personal && Personal->Blocks.Num() == 1 && Personal->Blocks[0].Action == EEvsAction::AttackNearest);
	TestTrue(TEXT("もう一度作っても、二重にならない"), EvsBehaviorEdit::MakePersonalProgram(Programs, Member, Fighter, Name, Error) && Programs.Num() == 3);

	// 個別のものを変えても、役割のものは変わらない。
	Programs.Last().Blocks[0].Action = EEvsAction::HoldPosition;
	TestEqual(TEXT("役割のプログラムは元のまま"), Programs[0].Blocks[0].Action, EEvsAction::AttackNearest);

	// 保存を重ねる：保存には個別のものと、変えた役割のもの（guard）だけがあり、fighter は無い。
	FEvsBehaviorProgram SavedGuard = MakeProgram(TEXT("companion_guard"), EEvsAction::HoldPosition);
	const TArray<FEvsBehaviorProgram> Merged = EvsBehaviorEdit::MergePrograms({ MakeProgram(TEXT("companion_fighter"), EEvsAction::AttackNearest), MakeProgram(TEXT("companion_guard"), EEvsAction::FollowLeader), MakeProgram(TEXT("companion_scout"), EEvsAction::AttackNearest) },
		{ SavedGuard, Programs.Last() });
	TestEqual(TEXT("重ねた後の数は、マスターの 3 ＋ 個別の 1"), Merged.Num(), 4);
	const FEvsBehaviorProgram* Guard = Merged.FindByPredicate([](const FEvsBehaviorProgram& P) { return P.Name == TEXT("companion_guard"); });
	TestTrue(TEXT("保存で変えた役割のプログラムは、保存の中身になる"), Guard && Guard->Blocks[0].Action == EEvsAction::HoldPosition);
	TestTrue(TEXT("保存に無い新しい役割のプログラムも残る"), Merged.ContainsByPredicate([](const FEvsBehaviorProgram& P) { return P.Name == TEXT("companion_scout"); }));
	TestTrue(TEXT("個別のプログラムも残る"), Merged.ContainsByPredicate([](const FEvsBehaviorProgram& P) { return P.Name == TEXT("person_7"); }));

	TestTrue(TEXT("個別をやめて役割へ戻せる"), EvsBehaviorEdit::ClearPersonalProgram(Programs, Member, Error));
	TestTrue(TEXT("上書きの欄は空になる"), Member.BehaviorOverride.IsEmpty());
	TestEqual(TEXT("個別のプログラムは一覧から消える"), Programs.Num(), 2);
	TestFalse(TEXT("上書きが無い人には、やめる操作はできない"), EvsBehaviorEdit::ClearPersonalProgram(Programs, Member, Error));
	return true;
}

// 行動ブロックを足す・消す・並べ替える・条件の種類を変える（仕様書 08.09・14.07）。
// 行動ブロックの条件を足した（DEC-196）：MP・敵の数・敵の種類。敵の種類は、マスターデータの名前で出し、敵の種類だけを回す。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameBehaviorEditTypesTest, "Evs.Game.Rules.BehaviorEditTypes", EvsGameTestFlags)
bool FEvsGameBehaviorEditTypesTest::RunTest(const FString& Parameters)
{
	TArray<FEvsUnitTypeDef> UnitTypes;
	auto AddType = [&UnitTypes](const TCHAR* Id, const TCHAR* Name, EEvsTeam Team)
	{
		FEvsUnitTypeDef Type;
		Type.Id = Id;
		Type.Name = Name;
		Type.Team = Team;
		UnitTypes.Add(Type);
	};
	AddType(TEXT("hero"), TEXT("主人公"), EEvsTeam::Ally);
	AddType(TEXT("worm"), TEXT("アイレスウォーム"), EEvsTeam::Enemy);
	AddType(TEXT("bat"), TEXT("こうもり"), EEvsTeam::Enemy);
	const FEvsBehaviorEditTypes Types = EvsBehaviorEdit::MakeTypes(UnitTypes);
	TestTrue(TEXT("敵の種類だけを、並び順に集める"), Types.EnemyTypes.Num() == 2 && Types.EnemyTypes[0] == FName(TEXT("worm")) && Types.EnemyTypes[1] == FName(TEXT("bat")));

	FEvsBehaviorProgram Program;
	Program.Name = TEXT("types");
	Program.Root = { 1 };
	FEvsBehaviorBlock If;
	If.Id = 1;
	If.Kind = EEvsBlockKind::If;
	If.Condition = EEvsCondition::OrderIs;
	If.Then = { 2 };
	FEvsBehaviorBlock Act;
	Act.Id = 2;
	Act.Action = EEvsAction::HoldPosition;
	Program.Blocks = { If, Act };
	FString Message;
	auto Cond = [&Program]() { return Program.Blocks[0].Condition; };

	TestTrue(TEXT("号令 → 自分の MP（初期値 30%）"), EvsBehaviorEdit::CycleCondition(Program, 1, Message, &Types) && Cond() == EEvsCondition::SelfMpBelow && Program.Blocks[0].Param == 30.f);
	TestTrue(TEXT("MP の条件は言葉で出る"), EvsBehaviorEdit::ConditionText(Program.Blocks[0]).Contains(TEXT("MP が 30%")));
	TestTrue(TEXT("MP の数値も 10 ずつ変わる"), EvsBehaviorEdit::ChangeBlock(Program, 1, Message, &Types) && Program.Blocks[0].Param == 40.f);
	TestTrue(TEXT("自分の MP → 敵の数（初期値 3 人）"), EvsBehaviorEdit::CycleCondition(Program, 1, Message, &Types) && Cond() == EEvsCondition::EnemiesAtLeast && Program.Blocks[0].Param == 3.f);
	Program.Blocks[0].Param = 10.f;
	TestTrue(TEXT("敵の数は 10 の次が 1"), EvsBehaviorEdit::ChangeBlock(Program, 1, Message, &Types) && Program.Blocks[0].Param == 1.f);
	TestTrue(TEXT("敵の数 → 敵の種類（最初の敵）"), EvsBehaviorEdit::CycleCondition(Program, 1, Message, &Types) && Cond() == EEvsCondition::NearestEnemyTypeIs && Program.Blocks[0].EnemyType == FName(TEXT("worm")));
	TestTrue(TEXT("敵の種類は名前で出る"), EvsBehaviorEdit::ConditionText(Program.Blocks[0], &Types).Contains(TEXT("アイレスウォーム")));
	TestTrue(TEXT("敵の種類を次の敵へ回せる"), EvsBehaviorEdit::ChangeBlock(Program, 1, Message, &Types) && Program.Blocks[0].EnemyType == FName(TEXT("bat")));
	TestTrue(TEXT("最後の敵の次は最初の敵（味方の種類は選ばない）"), EvsBehaviorEdit::ChangeBlock(Program, 1, Message, &Types) && Program.Blocks[0].EnemyType == FName(TEXT("worm")));
	TestFalse(TEXT("種類の一覧が無いと、敵の種類は変えられない"), EvsBehaviorEdit::ChangeBlock(Program, 1, Message));
	TestTrue(TEXT("敵の種類 → 味方の状態異常（種類の ID は消える。DEC-202）"), EvsBehaviorEdit::CycleCondition(Program, 1, Message, &Types) && Cond() == EEvsCondition::AllyHasStatus && Program.Blocks[0].EnemyType.IsNone());
	TestTrue(TEXT("味方の状態異常の条件は言葉で出る"), EvsBehaviorEdit::ConditionText(Program.Blocks[0]).Contains(TEXT("状態異常")));
	TestFalse(TEXT("味方の状態異常の条件には、変える数値が無い"), EvsBehaviorEdit::ChangeBlock(Program, 1, Message, &Types));
	TestTrue(TEXT("味方の状態異常 → 敵が近い"), EvsBehaviorEdit::CycleCondition(Program, 1, Message, &Types) && Cond() == EEvsCondition::EnemyWithin);

	// 種類の一覧が無いときは、敵の種類の条件を飛ばす（未設定のまま成り立たない条件を作らない）。
	Program.Blocks[0].Condition = EEvsCondition::EnemiesAtLeast;
	TestTrue(TEXT("一覧が無ければ、敵の数 → 味方の状態異常"), EvsBehaviorEdit::CycleCondition(Program, 1, Message) && Cond() == EEvsCondition::AllyHasStatus);

	FEvsBehaviorBlock Untyped;
	Untyped.Kind = EEvsBlockKind::If;
	Untyped.Condition = EEvsCondition::NearestEnemyTypeIs;
	TestTrue(TEXT("種類が未設定なら、そう出る"), EvsBehaviorEdit::ConditionText(Untyped).Contains(TEXT("未設定")));
	TestEqual(TEXT("下がるの名前"), FString(EvsBehaviorEdit::ActionName(EEvsAction::Retreat)), FString(TEXT("下がる（敵から離れる）")));
	return true;
}

// 行動の編集で、「魔法を使う」のブロックの唱える魔法を選ぶ（DEC-213）：V で 自動 → 魔法の並び → 自動 と回り、一覧に名前が出る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameBehaviorEditSpellTest, "Evs.Game.Rules.BehaviorEditSpell", EvsGameTestFlags)
bool FEvsGameBehaviorEditSpellTest::RunTest(const FString& Parameters)
{
	TArray<FEvsSpellDef> SpellDefs;
	FEvsSpellDef Flare;
	Flare.Id = TEXT("flare");
	Flare.Name = TEXT("フレア");
	Flare.Power = 1.f;
	FEvsSpellDef Stop;
	Stop.Id = TEXT("stop");
	Stop.Name = TEXT("ストップ");
	Stop.Status = EEvsStatusKind::Stop;
	SpellDefs = { Flare, Stop };
	const FEvsBehaviorEditTypes Types = EvsBehaviorEdit::MakeTypes(TArray<FEvsUnitTypeDef>(), &SpellDefs);
	TestTrue(TEXT("魔法を並び順に集める"), Types.Spells.Num() == 2 && Types.Spells[1] == FName(TEXT("stop")) && Types.SpellNames[FName(TEXT("flare"))] == TEXT("フレア"));

	FEvsBehaviorProgram Program;
	Program.Name = TEXT("spell_edit");
	Program.Root = { 1 };
	FEvsBehaviorBlock Cast;
	Cast.Id = 1;
	Cast.Kind = EEvsBlockKind::Action;
	Cast.Action = EEvsAction::CastSpell;
	Program.Blocks = { Cast };
	FString Description;
	TestTrue(TEXT("一覧では「魔法を使う（自動）」"), EvsBehaviorEdit::Flatten(Program, &Types)[0].Text == TEXT("魔法を使う（自動）"));
	TestTrue(FString::Printf(TEXT("V でフレアを選ぶ（%s）"), *Description), EvsBehaviorEdit::CycleCondition(Program, 1, Description, &Types) && Program.Blocks[0].Spell == FName(TEXT("flare")));
	TestTrue(TEXT("もう一度でストップ。一覧に名前が出る"), EvsBehaviorEdit::CycleCondition(Program, 1, Description, &Types) && Program.Blocks[0].Spell == FName(TEXT("stop"))
		&& EvsBehaviorEdit::Flatten(Program, &Types)[0].Text == TEXT("魔法を使う（ストップ）"));
	TestTrue(TEXT("最後の次は自動へ戻る"), EvsBehaviorEdit::CycleCondition(Program, 1, Description, &Types) && Program.Blocks[0].Spell.IsNone());
	TestFalse(TEXT("魔法の一覧が無ければ変えられない"), EvsBehaviorEdit::CycleCondition(Program, 1, Description, nullptr));
	FEvsBehaviorBlock Attack;
	Attack.Id = 2;
	Attack.Kind = EEvsBlockKind::Action;
	Attack.Action = EEvsAction::AttackNearest;
	Program.Root = { 1, 2 };
	Program.Blocks.Add(Attack);
	TestFalse(TEXT("ほかの行動のブロックでは変えない"), EvsBehaviorEdit::CycleCondition(Program, 2, Description, &Types));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameBehaviorEditOpsTest, "Evs.Game.Rules.BehaviorEditOps", EvsGameTestFlags)
bool FEvsGameBehaviorEditOpsTest::RunTest(const FString& Parameters)
{
	auto Compiles = [](const FEvsBehaviorProgram& P)
	{
		FEvsCompiledProgram Compiled;
		TArray<FString> Errors;
		return EvsBehavior::Compile(P, Compiled, Errors);
	};
	// 最上位：[1: もし敵が 40m 以内なら → 2: 攻撃] [3: 付いていく]
	FEvsBehaviorProgram Program;
	Program.Name = TEXT("ops");
	FEvsBehaviorBlock If;
	If.Id = 1;
	If.Kind = EEvsBlockKind::If;
	If.Condition = EEvsCondition::EnemyWithin;
	If.Param = 40.f;
	If.Then = { 2 };
	FEvsBehaviorBlock Attack;
	Attack.Id = 2;
	Attack.Kind = EEvsBlockKind::Action;
	Attack.Action = EEvsAction::AttackNearest;
	FEvsBehaviorBlock Follow;
	Follow.Id = 3;
	Follow.Kind = EEvsBlockKind::Action;
	Follow.Action = EEvsAction::FollowLeader;
	Program.Blocks = { If, Attack, Follow };
	Program.Root = { 1, 3 };
	TestTrue(TEXT("元のプログラムは成り立つ"), Compiles(Program));

	FString Message;
	int32 NewId = -1;
	TestTrue(TEXT("行動のブロックを、選んだブロックの後ろへ足せる"), EvsBehaviorEdit::AddBlockAfter(Program, 2, EEvsBlockKind::Action, NewId, Message));
	TestTrue(TEXT("足したブロックは「なら」の中の 2 の後ろに入る"), Program.Blocks.FindByPredicate([](const FEvsBehaviorBlock& B) { return B.Id == 1; })->Then == TArray<int32>({ 2, NewId }));
	TestTrue(TEXT("足した後も成り立つ"), Compiles(Program));

	int32 IfId = -1;
	TestTrue(TEXT("「もし〜なら」を最上位へ足せる"), EvsBehaviorEdit::AddBlockAfter(Program, 3, EEvsBlockKind::If, IfId, Message));
	TestEqual(TEXT("最上位の最後に入る"), Program.Root.Last(), IfId);
	const FEvsBehaviorBlock* NewIf = Program.Blocks.FindByPredicate([IfId](const FEvsBehaviorBlock& B) { return B.Id == IfId; });
	TestTrue(TEXT("足した「もし」は中身を1つ持つ（空の IF は成り立たないため）"), NewIf && NewIf->Then.Num() == 1);
	TestTrue(TEXT("足した後も成り立つ"), Compiles(Program));

	TestTrue(TEXT("条件の種類を変えられる"), EvsBehaviorEdit::CycleCondition(Program, IfId, Message));
	NewIf = Program.Blocks.FindByPredicate([IfId](const FEvsBehaviorBlock& B) { return B.Id == IfId; });
	TestTrue(TEXT("敵が近い → 自分の体力（初期値 50%）"), NewIf && NewIf->Condition == EEvsCondition::SelfHpBelow && NewIf->Param == 50.f);
	TestFalse(TEXT("行動のブロックの条件の種類は変えられない"), EvsBehaviorEdit::CycleCondition(Program, 3, Message));

	TestTrue(TEXT("1つ上へ動かせる"), EvsBehaviorEdit::MoveBlock(Program, 3, -1, Message));
	TestTrue(TEXT("付いていくが一番上になる"), Program.Root[0] == 3 && Program.Root[1] == 1);
	TestFalse(TEXT("一番上からはさらに上へ動かせない"), EvsBehaviorEdit::MoveBlock(Program, 3, -1, Message));

	const int32 BlocksBefore = Program.Blocks.Num();
	TestTrue(TEXT("「もし」を中身ごと消せる"), EvsBehaviorEdit::RemoveBlock(Program, IfId, Message));
	TestEqual(TEXT("「もし」と中身の 2 個が減る"), Program.Blocks.Num(), BlocksBefore - 2);
	TestFalse(TEXT("消したブロックは最上位に残らない"), Program.Root.Contains(IfId));
	TestTrue(TEXT("消した後も成り立つ"), Compiles(Program));

	// 「なら」の中身を全部消すと空の IF になり成り立たないので、消さずに元のまま。
	TestTrue(TEXT("「なら」の中の 1 つは消せる"), EvsBehaviorEdit::RemoveBlock(Program, NewId, Message));
	const FEvsBehaviorProgram Kept = Program;
	TestFalse(TEXT("「なら」の最後の 1 つは消せない（成り立たなくなる）"), EvsBehaviorEdit::RemoveBlock(Program, 2, Message));
	TestEqual(TEXT("消せなかったときは何も変わらない"), Program.Blocks.Num(), Kept.Blocks.Num());
	TestTrue(TEXT("断った理由を説明する"), Message.Contains(TEXT("成り立たない")));
	return true;
}

// 試験用のワールドで、行動ブロックを変えるとすぐ反映され、保存と読み込みで残る。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameBehaviorEditLoopTest, "Evs.Game.Loop.BehaviorEdit", EvsGameTestFlags)
bool FEvsGameBehaviorEditLoopTest::RunTest(const FString& Parameters)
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
	UEvsBehaviorEditSubsystem* Edit = GameInstance->GetSubsystem<UEvsBehaviorEditSubsystem>();
	UEvsSaveSubsystem* Save = GameInstance->GetSubsystem<UEvsSaveSubsystem>();
	if (TestNotNull(TEXT("進行役"), GameMode) && TestNotNull(TEXT("行動の編集の仕組み"), Edit))
	{
		TestTrue(TEXT("始めは GameData の行動プログラムが入っている"), Edit->GetPrograms().Num() > 0);
		// 行動のブロックの行を探して選ぶ。
		const TArray<FEvsBlockLine> Lines = EvsBehaviorEdit::Flatten(Edit->GetPrograms()[Edit->GetSelectedProgram()]);
		int32 ActionLine = INDEX_NONE;
		for (int32 Index = 0; Index < Lines.Num() && ActionLine == INDEX_NONE; ++Index)
		{
			const FEvsBehaviorBlock* Block = Edit->GetPrograms()[Edit->GetSelectedProgram()].Blocks.FindByPredicate([&](const FEvsBehaviorBlock& B) { return B.Id == Lines[Index].BlockId; });
			ActionLine = (Block && Block->Kind == EEvsBlockKind::Action) ? Index : INDEX_NONE;
		}
		if (TestTrue(TEXT("行動のブロックがある"), ActionLine != INDEX_NONE))
		{
			Edit->MoveCursor(ActionLine);
			TestEqual(TEXT("選んだ行へ動く"), Edit->GetSelectedLine(), ActionLine);
			FEvsBehaviorProgram Changed;
			FString Message;
			FString Error;
			TestTrue(FString::Printf(TEXT("ブロックを変えられる（%s）"), *Message), Edit->ChangeSelected(Changed, Message));
			TestTrue(FString::Printf(TEXT("動いている人物へ反映できる（%s）"), *Error), GameMode->ApplyBehaviorProgram(Changed, Error));
			const int32 Index = Units->FindBehaviorProgram(Changed.Name);
			TestTrue(TEXT("同じ名前のプログラムが置き換わる（増えない）"), Index != INDEX_NONE && Units->GetPrograms().Num() == Edit->GetPrograms().Num());

			const FString Slot = TEXT("test_behavior_edit");
			if (TestTrue(TEXT("保存できる"), Save->SaveToSlot(Slot, FVector::ZeroVector, Error)))
			{
				Edit->ResetToMaster();
				FVector Location;
				TestTrue(TEXT("読み込める"), Save->LoadFromSlot(Slot, Location, Error));
				const FEvsBehaviorProgram* Loaded = Edit->GetPrograms().FindByPredicate([&Changed](const FEvsBehaviorProgram& P) { return P.Name == Changed.Name; });
				bool bSame = Loaded && Loaded->Blocks.Num() == Changed.Blocks.Num();
				for (int32 B = 0; bSame && B < Changed.Blocks.Num(); ++B)
				{
					bSame &= Loaded->Blocks[B].Action == Changed.Blocks[B].Action && Loaded->Blocks[B].Param == Changed.Blocks[B].Param;
				}
				TestTrue(TEXT("読み込むと、変えた行動プログラムが戻る"), bSame);
				IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(Slot));
			}
		}
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 試験用のワールドで、仲間（主人公を含む）の毒が、記録して読み込むと戻る（DEC-209）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePoisonSaveLoopTest, "Evs.Game.Loop.PoisonSave", EvsGameTestFlags)
bool FEvsGamePoisonSaveLoopTest::RunTest(const FString& Parameters)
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
	AEvsGameMode* GameMode = World->GetAuthGameMode<AEvsGameMode>();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	UEvsPartySubsystem* Party = World->GetGameInstance()->GetSubsystem<UEvsPartySubsystem>();
	if (TestNotNull(TEXT("進行役"), GameMode) && TestNotNull(TEXT("人物の仕組み"), Units) && TestNotNull(TEXT("名簿"), Party))
	{
		const FEvsPartyMember* Companion = Party->GetRoster().Members.FindByPredicate([](const FEvsPartyMember& Member) { return !Member.Protagonist && Member.State == EEvsMemberState::Active; });
		const FEvsPartyMember* Other = Companion ? Party->GetRoster().Members.FindByPredicate([Companion](const FEvsPartyMember& Member) { return !Member.Protagonist && Member.PersonId != Companion->PersonId && Member.State == EEvsMemberState::Active; }) : nullptr;
		if (TestTrue(TEXT("仲間が 2 人以上いる"), Companion && Other))
		{
			const int32 CompanionId = Companion->PersonId;
			const int32 OtherId = Other->PersonId;
			const int32 CompanionUnit = GameMode->FindCompanionUnitId(CompanionId);
			const int32 OtherUnit = GameMode->FindCompanionUnitId(OtherId);
			TestTrue(TEXT("仲間がワールドにいる"), CompanionUnit != 0 && OtherUnit != 0);
			TestTrue(TEXT("仲間を重さ 2 の毒にできる"), Units->AddUnitStatus(CompanionUnit, EEvsStatusKind::Poison, 1.f, 2.f));
			FString Message;
			TestTrue(FString::Printf(TEXT("記録できる（%s）"), *Message), GameMode->SaveToSlotIndex(0, Message));
			TestEqual(TEXT("記録の前に、毒の重さが名簿へ写る"), EvsParty::Find(Party->GetRoster(), CompanionId)->PoisonLevel, 2);
			TestEqual(TEXT("毒の無い人は 0 のまま"), EvsParty::Find(Party->GetRoster(), OtherId)->PoisonLevel, 0);

			// 宿で治した後に読み込むと、記録のときの毒へ戻る。
			Units->CureUnitPoison(CompanionUnit, TNumericLimits<int32>::Max());
			TestEqual(TEXT("治すと毒が消える"), Units->GetUnitPoisonLevel(CompanionUnit), 0);
			TestTrue(FString::Printf(TEXT("読み込める（%s）"), *Message), GameMode->LoadFromSlotIndex(0, Message));
			const int32 LoadedCompanionUnit = GameMode->FindCompanionUnitId(CompanionId);
			const int32 LoadedOtherUnit = GameMode->FindCompanionUnitId(OtherId);
			TestEqual(TEXT("読み込むと、毒の仲間は重さ 2 の毒で出る"), Units->GetUnitPoisonLevel(LoadedCompanionUnit), 2);
			TestEqual(TEXT("毒の無い仲間は毒なしのまま"), Units->GetUnitPoisonLevel(LoadedOtherUnit), 0);
			IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(UEvsSaveSubsystem::SlotName(0)), false, true, true);
		}
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

// ---------------- 昼夜と天候（形だけ）----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameWorldTimeRulesTest, "Evs.Game.Rules.WorldTime", EvsGameTestFlags)
bool FEvsGameWorldTimeRulesTest::RunTest(const FString& Parameters)
{
	double Hours = 23.5;
	int32 Day = 0;
	EvsWorldTime::Advance(Hours, Day, EvsWorldTime::SecondsPerGameHour);
	TestTrue(TEXT("24 時を超えると次の日の 0 時台"), Day == 1 && FMath::IsNearlyEqual(Hours, 0.5));
	EvsWorldTime::Advance(Hours, Day, -10.0);
	TestTrue(TEXT("時間は戻らない"), FMath::IsNearlyEqual(Hours, 0.5));
	TestTrue(TEXT("昼の 12 時がいちばん高い"), FMath::IsNearlyEqual(EvsWorldTime::SunElevationDeg(12.0), 60.0, 1e-6));
	TestTrue(TEXT("朝 6 時と夕方 18 時は地平線"), FMath::IsNearlyZero(EvsWorldTime::SunElevationDeg(6.0), 1e-6) && FMath::IsNearlyZero(EvsWorldTime::SunElevationDeg(18.0), 1e-6));
	TestTrue(TEXT("夜は地平線の下"), EvsWorldTime::SunElevationDeg(0.0) < 0.0);
	TestTrue(TEXT("同じ日・同じ 6 時間の中では天候が同じ"), EvsWorldTime::WeatherAt(7, 3, 6.5) == EvsWorldTime::WeatherAt(7, 3, 11.9));
	TSet<EEvsWeather> Seen;
	for (int32 D = 0; D < 30; ++D)
	{
		for (double H = 0.0; H < 24.0; H += 6.0)
		{
			Seen.Add(EvsWorldTime::WeatherAt(20261127, D, H));
		}
	}
	TestEqual(TEXT("30 日のうちに、晴れ・くもり・雨のすべてが出る"), Seen.Num(), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameWorldTimeLoopTest, "Evs.Game.Loop.WorldTime", EvsGameTestFlags)
bool FEvsGameWorldTimeLoopTest::RunTest(const FString& Parameters)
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
	UEvsWorldTimeSubsystem* Time = World->GetSubsystem<UEvsWorldTimeSubsystem>();
	UEvsSaveSubsystem* Save = World->GetGameInstance()->GetSubsystem<UEvsSaveSubsystem>();
	if (TestNotNull(TEXT("時刻の仕組み"), Time))
	{
		Time->SetHours(8.0);
		const double PitchBefore = Time->GetSunPitchDeg();
		// 1 コマで進む時間には上限（0.1 秒。DEC-348）があるので、0.1 秒ずつ 600 コマ進める（合わせて 60 秒 = ゲームの 1 時間）。
		for (int32 Frame = 0; Frame < 600; ++Frame)
		{
			Wrapper.TickTestWorld(0.1f);
		}
		TestTrue(FString::Printf(TEXT("ワールドを進めると時刻が進む（%.2f 時）"), Time->GetHours()), FMath::IsNearlyEqual(Time->GetHours(), 9.0, 0.05));
		TestTrue(TEXT("時刻が進むと太陽が高くなる（朝）"), Time->GetSunPitchDeg() < PitchBefore);
		const double SavedHours = Time->GetHours();
		FString Error;
		const FString Slot = TEXT("test_world_time");
		if (TestTrue(TEXT("保存できる"), Save->SaveToSlot(Slot, FVector::ZeroVector, Error)))
		{
			Time->SetHours(20.0);
			FVector Location;
			TestTrue(TEXT("読み込める"), Save->LoadFromSlot(Slot, Location, Error));
			TestTrue(TEXT("読み込むと、保存した時点の時刻へ戻る"), FMath::IsNearlyEqual(Time->GetHours(), SavedHours, 1e-6));
			IFileManager::Get().Delete(*UEvsSaveSubsystem::GetSlotPath(Slot));
		}
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

// ---------------- 頭上の名前 ----------------

// 調べられる物には、何であるかが分かる名前がある。宝箱は開けると「空」に変わる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameLabelsTest, "Evs.Game.Loop.Labels", EvsGameTestFlags)
bool FEvsGameLabelsTest::RunTest(const FString& Parameters)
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
	int32 Labeled = 0;
	int32 Unlabeled = 0;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (const IEvsInteractable* Interactable = Cast<IEvsInteractable>(*It))
		{
			(Interactable->GetLabel().IsEmpty() ? Unlabeled : Labeled)++;
			TestFalse(FString::Printf(TEXT("札に、押すキーを書かない（DEC-458）：%s"), *Interactable->GetLabel()), Interactable->GetLabel().Contains(TEXT("E で")));
		}
	}
	TestTrue(FString::Printf(TEXT("調べられる物がある（%d 個）"), Labeled), Labeled > 0);
	TestEqual(TEXT("調べられる物には、すべて名前がある"), Unlabeled, 0);

	AEvsChest* Chest = nullptr;
	for (TActorIterator<AEvsChest> It(World); It && !Chest; ++It)
	{
		Chest = *It;
	}
	if (TestNotNull(TEXT("宝箱がある"), Chest))
	{
		TestEqual(TEXT("開ける前は、名前だけ"), Chest->GetLabel(), FString(TEXT("宝箱")));
		FString Message;
		TestTrue(TEXT("宝箱を開けられる"), Chest->Interact(nullptr, Message));
		TestTrue(TEXT("開けた後は「空」"), Chest->GetLabel().Contains(TEXT("空")));
	}
	for (TActorIterator<AEvsServicePoint> It(World); It; ++It)
	{
		TestTrue(*FString::Printf(TEXT("施設の札に、名前と種類が出る：%s"), *It->GetLabel()), It->GetLabel().Contains(TEXT("（")) && !It->GetLabel().StartsWith(TEXT("（")));
		if (It->GetLabel().Contains(TEXT("雇い場")))
		{
			TestTrue(TEXT("雇い場の案内に、1 日の維持費が出る（DEC-177）"), It->GetLabel().Contains(FString::Printf(TEXT("いじひ 1 日 %d"), EvsServices::UpkeepFor(1))));
		}
	}
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 巻物で魔法を覚える（DEC-224）：覚えられる条件と断る理由、巻物の増減、保存、魔法の枠。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameScrollRulesTest, "Evs.Game.Rules.Scroll", EvsGameTestFlags)
bool FEvsGameScrollRulesTest::RunTest(const FString& Parameters)
{
	auto MakeType = [](const TCHAR* Id, EEvsJob Job, TArray<FName> Spells)
	{
		FEvsUnitTypeDef Type;
		Type.Id = Id;
		Type.Name = Id;
		Type.Team = EEvsTeam::Ally;
		Type.Job = Job;
		Type.Spells = Spells;
		return Type;
	};
	TArray<FEvsUnitTypeDef> Types;
	Types.Add(MakeType(TEXT("priest"), EEvsJob::Priest, { TEXT("flare") }));
	Types.Add(MakeType(TEXT("mage"), EEvsJob::Mage, { TEXT("flare"), TEXT("zan") }));
	Types.Add(MakeType(TEXT("hero"), EEvsJob::Hero, {}));
	Types.Add(MakeType(TEXT("full_mage"), EEvsJob::Mage, { TEXT("s1"), TEXT("s2"), TEXT("s3"), TEXT("s4"), TEXT("s5"), TEXT("s6"), TEXT("s7"), TEXT("s8") }));
	Types.Add(MakeType(TEXT("mage7"), EEvsJob::Mage, { TEXT("s1"), TEXT("s2"), TEXT("s3"), TEXT("s4"), TEXT("s5"), TEXT("s6"), TEXT("s7") }));

	TArray<FEvsSpellDef> Spells;
	auto AddSpell = [&Spells](const TCHAR* Id, const TCHAR* Name, EEvsStatusKind Status)
	{
		FEvsSpellDef Def;
		Def.Id = Id;
		Def.Name = Name;
		Def.Power = Status == EEvsStatusKind::None ? 1.f : 0.f;
		Def.Status = Status;
		Def.StatusSec = Status == EEvsStatusKind::None ? 0.f : 5.f;
		Spells.Add(Def);
	};
	AddSpell(TEXT("flare"), TEXT("フレア"), EEvsStatusKind::None);
	AddSpell(TEXT("stop"), TEXT("ストップ"), EEvsStatusKind::Stop);
	AddSpell(TEXT("thunder"), TEXT("サンダー"), EEvsStatusKind::None);

	FEvsItemDef StopScroll;
	StopScroll.Id = TEXT("scroll_stop");
	StopScroll.Name = TEXT("ストップのまきもの");
	StopScroll.LearnSpell = TEXT("stop");
	StopScroll.Jobs = { EEvsJob::Priest };
	FEvsItemDef ThunderScroll;
	ThunderScroll.Id = TEXT("scroll_thunder");
	ThunderScroll.Name = TEXT("サンダーのまきもの");
	ThunderScroll.LearnSpell = TEXT("thunder");
	ThunderScroll.Jobs = { EEvsJob::Mage, EEvsJob::Priest };
	FEvsItemDef Potion;
	Potion.Id = TEXT("potion");
	Potion.Name = TEXT("がんやく");
	TestFalse(TEXT("がんやくは巻物ではない"), EvsScroll::IsScroll(Potion));
	TestTrue(TEXT("覚える魔法を持つ品は巻物"), EvsScroll::IsScroll(StopScroll));

	auto MakeMember = [](int32 Id, const TCHAR* Name, const TCHAR* Type)
	{
		FEvsPartyMember Member;
		Member.PersonId = Id;
		Member.Name = Name;
		Member.UnitType = Type;
		return Member;
	};
	FEvsPartyMember Priest = MakeMember(2, TEXT("神官"), TEXT("priest"));
	FEvsPartyMember Mage = MakeMember(3, TEXT("魔導師"), TEXT("mage"));
	FEvsPartyMember Hero = MakeMember(1, TEXT("主人公"), TEXT("hero"));
	FString Error;

	// 職業：ストップは神官だけ。サンダーは魔導師と神官。
	TestTrue(TEXT("神官はストップを覚えられる"), EvsScroll::CanLearn(Priest, Types, StopScroll, Error));
	Error.Reset();
	TestFalse(TEXT("魔導師はストップを覚えられない"), EvsScroll::CanLearn(Mage, Types, StopScroll, Error));
	TestTrue(TEXT("断る理由に、人の名前と職業が出る"), Error.Contains(TEXT("魔導師")));
	Error.Reset();
	TestFalse(TEXT("主人公はストップを覚えられない"), EvsScroll::CanLearn(Hero, Types, StopScroll, Error));
	TestTrue(TEXT("魔導師はサンダーを覚えられる"), EvsScroll::CanLearn(Mage, Types, ThunderScroll, Error));
	TestTrue(TEXT("神官もサンダーを覚えられる"), EvsScroll::CanLearn(Priest, Types, ThunderScroll, Error));
	Error.Reset();
	TestFalse(TEXT("種類が分からない人には覚えさせない"), EvsScroll::CanLearn(MakeMember(9, TEXT("だれか"), TEXT("nothing")), Types, StopScroll, Error) || Error.IsEmpty());
	Error.Reset();
	TestFalse(TEXT("巻物でない品は覚える品ではない"), EvsScroll::CanLearn(Priest, Types, Potion, Error));

	// 覚えると、魔法が増え、巻物が 1 つ減る。
	FEvsInventoryState Inventory;
	EvsInventory::Add(Inventory, StopScroll.Id, 2);
	FString Message;
	TestTrue(TEXT("神官が覚える"), EvsScroll::Learn(Priest, Inventory, Types, Spells, StopScroll, Message));
	TestTrue(TEXT("覚えた魔法の名前がお知らせに出る"), Message.Contains(TEXT("ストップ")));
	TestTrue(TEXT("覚えた魔法が記録に残る"), Priest.LearnedSpells.Num() == 1 && Priest.LearnedSpells[0] == FName(TEXT("stop")));
	TestEqual(TEXT("巻物が 1 つ減る"), EvsInventory::GetCount(Inventory, StopScroll.Id), 1);
	TestTrue(TEXT("魔法の並びは、種類の魔法のあとに覚えた魔法"), EvsScroll::SpellsOf(Priest, &Types[0]) == TArray<FName>({ TEXT("flare"), TEXT("stop") }));

	// 断ったら、巻物も記録も変わらない。
	Message.Reset();
	TestFalse(TEXT("もう覚えていると断る"), EvsScroll::Learn(Priest, Inventory, Types, Spells, StopScroll, Message));
	TestTrue(TEXT("理由が出る"), !Message.IsEmpty());
	TestEqual(TEXT("断ると巻物は減らない"), EvsInventory::GetCount(Inventory, StopScroll.Id), 1);
	TestEqual(TEXT("断ると覚えた魔法は増えない"), Priest.LearnedSpells.Num(), 1);
	Message.Reset();
	TestFalse(TEXT("職業が違うと断る"), EvsScroll::Learn(Mage, Inventory, Types, Spells, StopScroll, Message));
	TestEqual(TEXT("職業違いで断っても巻物は減らない"), EvsInventory::GetCount(Inventory, StopScroll.Id), 1);
	TestEqual(TEXT("職業違いで断ると覚えない"), Mage.LearnedSpells.Num(), 0);
	FEvsInventoryState Empty;
	FEvsPartyMember Priest2 = MakeMember(4, TEXT("神官2"), TEXT("priest"));
	Message.Reset();
	TestFalse(TEXT("巻物を持っていなければ覚えられない"), EvsScroll::Learn(Priest2, Empty, Types, Spells, StopScroll, Message));
	TestEqual(TEXT("持っていなければ覚えない"), Priest2.LearnedSpells.Num(), 0);

	// 魔法は 8 つまで。
	FEvsPartyMember Full = MakeMember(5, TEXT("満杯"), TEXT("full_mage"));
	EvsInventory::Add(Inventory, ThunderScroll.Id, 3);
	Message.Reset();
	TestFalse(TEXT("魔法が 8 つで満杯なら断る"), EvsScroll::Learn(Full, Inventory, Types, Spells, ThunderScroll, Message));
	TestTrue(TEXT("満杯の理由に 8 が出る"), Message.Contains(TEXT("8")));
	TestEqual(TEXT("満杯で断っても巻物は減らない"), EvsInventory::GetCount(Inventory, ThunderScroll.Id), 3);
	FEvsPartyMember Seven = MakeMember(6, TEXT("7つ"), TEXT("mage7"));
	TestTrue(TEXT("7 つなら 8 つ目を覚えられる"), EvsScroll::Learn(Seven, Inventory, Types, Spells, ThunderScroll, Message));
	TestEqual(TEXT("8 つになる"), EvsScroll::SpellsOf(Seven, &Types[4]).Num(), EvsScroll::MaxSpells);
	TestFalse(TEXT("8 つになったら、次は断る"), EvsScroll::Learn(Seven, Inventory, Types, Spells, ThunderScroll, Message));
	TestEqual(TEXT("巻物は覚えた分だけ減る"), EvsInventory::GetCount(Inventory, ThunderScroll.Id), 2);

	// 保存：覚えた魔法が残る。欄が無い古い保存は空で読める。
	FEvsSaveData Data;
	Data.FormatVersion = EvsSave::CurrentFormatVersion;
	Hero.Protagonist = true;
	Data.Roster.Members.Add(Hero);
	Data.Roster.Members.Add(Priest);
	FString Json;
	TestTrue(TEXT("保存の文を作れる"), EvsSave::ToJson(Data, Json));
	FEvsSaveData Loaded;
	TestTrue(TEXT("読み戻せる"), EvsSave::FromJson(Json, Loaded, Error));
	TestTrue(TEXT("覚えた魔法が保存される"), Loaded.Roster.Members.Num() == 2 && Loaded.Roster.Members[1].LearnedSpells.Num() == 1 && Loaded.Roster.Members[1].LearnedSpells[0] == FName(TEXT("stop")));
	FString Old = Json;
	if (TestTrue(TEXT("保存の文に覚えた魔法の欄がある"), Old.Contains(TEXT("\"learnedSpells\""))))
	{
		Old.ReplaceInline(TEXT("\"learnedSpells\""), TEXT("\"unusedOldField\""));
		FEvsSaveData OldLoaded;
		TestTrue(TEXT("覚えた魔法の欄が無い古い保存も読める"), EvsSave::FromJson(Old, OldLoaded, Error));
		TestTrue(TEXT("欄が無ければ空"), OldLoaded.Roster.Members.Num() == 2 && OldLoaded.Roster.Members[1].LearnedSpells.Num() == 0);
	}

	// 出撃：種類の魔法に覚えた魔法が足され、魔法の枠になる。
	const FEvsUnitSpawnParams Learned = EvsGameplay::MakeMemberSpawnParams(Types[0], 0, Priest, INDEX_NONE, TArray<FEvsItemDef>(), Spells, FEvsGrowthTable());
	TestTrue(TEXT("出撃の魔法の枠は、フレアとストップ"), Learned.Spells.Num() == 2 && Learned.Spells[0].Id == FName(TEXT("flare")) && Learned.Spells[1].Id == FName(TEXT("stop")));
	TestTrue(TEXT("ストップの枠はストップの効き目を持つ"), Learned.Spells.Num() == 2 && Learned.Spells[1].Status == EEvsStatusKind::Stop);
	const FEvsUnitSpawnParams NotLearned = EvsGameplay::MakeMemberSpawnParams(Types[0], 0, Priest2, INDEX_NONE, TArray<FEvsItemDef>(), Spells, FEvsGrowthTable());
	TestEqual(TEXT("覚えていない人は、種類の魔法だけ"), NotLearned.Spells.Num(), 1);
	return true;
}

// 毒の重さの保存（DEC-209）：書いて読み直すと同じ。欄が無い古い保存は毒なし。毒の無い人は 0 のまま。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGamePoisonSaveTest, "Evs.Game.Rules.PoisonSave", EvsGameTestFlags)
bool FEvsGamePoisonSaveTest::RunTest(const FString& Parameters)
{
	FEvsSaveData Data;
	Data.FormatVersion = EvsSave::CurrentFormatVersion;
	FEvsPartyMember Hero;
	Hero.PersonId = 1;
	Hero.Protagonist = true;
	Hero.PoisonLevel = 3;
	FEvsPartyMember Clean;
	Clean.PersonId = 2;
	FEvsPartyMember Light;
	Light.PersonId = 3;
	Light.PoisonLevel = 1;
	Data.Roster.Members = { Hero, Clean, Light };
	FString Json;
	FString Error;
	TestTrue(TEXT("保存の文を作れる"), EvsSave::ToJson(Data, Json));
	FEvsSaveData Loaded;
	TestTrue(TEXT("読み戻せる"), EvsSave::FromJson(Json, Loaded, Error));
	TestTrue(TEXT("毒の重さが同じに戻る（3・0・1）"), Loaded.Roster.Members.Num() == 3 && Loaded.Roster.Members[0].PoisonLevel == 3
		&& Loaded.Roster.Members[1].PoisonLevel == 0 && Loaded.Roster.Members[2].PoisonLevel == 1);
	FString Old = Json;
	if (TestTrue(TEXT("保存の文に毒の欄がある"), Old.Contains(TEXT("\"poisonLevel\""))))
	{
		Old.ReplaceInline(TEXT("\"poisonLevel\""), TEXT("\"unusedOldField\""));
		FEvsSaveData OldLoaded;
		TestTrue(TEXT("毒の欄が無い古い保存も読める"), EvsSave::FromJson(Old, OldLoaded, Error));
		TestTrue(TEXT("欄が無ければ毒なし"), OldLoaded.Roster.Members.Num() == 3 && OldLoaded.Roster.Members[0].PoisonLevel == 0 && OldLoaded.Roster.Members[2].PoisonLevel == 0);
	}
	return true;
}


// 説明書にある敵の性質（仕様書 05.07.04、説明書の伝承 0 章の (13)）：データの値と、生成の指定への写し。
// 動きとして効いているかは Evs.Mass.Sim.MonsterTraits で確かめる。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameMonsterTraitsDataTest, "Evs.Game.Data.MonsterTraits", EvsGameTestFlags)
bool FEvsGameMonsterTraitsDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	const bool bLoaded = Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}
	if (!TestTrue(TEXT("GameData を読める"), bLoaded))
	{
		return false;
	}
	auto Find = [&](const TCHAR* Id, const TCHAR* Name) -> const FEvsUnitTypeDef*
	{
		const FEvsUnitTypeDef* Type = Data.FindUnitType(Id);
		TestTrue(*FString::Printf(TEXT("%s は「%s」"), Id, Name), Type && Type->Name == Name);
		return Type;
	};
	auto Params = [&](const FEvsUnitTypeDef& Type) { return EvsGameplay::MakeSpawnParams(Type, 0, 1, INDEX_NONE); };
	// 同じ種類の、倍率を外した指定との比。倍率が生成の指定へ写っていることを見る。
	auto SpeedRatio = [&](const FEvsUnitTypeDef& Type)
	{
		FEvsUnitTypeDef Plain = Type;
		Plain.WalkSpeedScale = 1.f;
		return Params(Type).SpeedCm / Params(Plain).SpeedCm;
	};
	auto IntervalRatio = [&](const FEvsUnitTypeDef& Type)
	{
		FEvsUnitTypeDef Plain = Type;
		Plain.IntervalScale = 1.f;
		return Params(Type).IntervalSec / Params(Plain).IntervalSec;
	};
	auto AttackRatio = [&](const FEvsUnitTypeDef& Type)
	{
		FEvsUnitTypeDef Plain = Type;
		Plain.DealtDamageScale = 1.f;
		return Params(Type).Attack / Params(Plain).Attack;
	};

	// 1. 歩く速さ・攻撃の間隔・与える被害の倍率。
	const FEvsUnitTypeDef* Raddock = Find(TEXT("mon_002"), TEXT("ラドッグ"));
	const FEvsUnitTypeDef* Mortaro = Find(TEXT("mon_033"), TEXT("ミツクビリュウ"));
	const FEvsUnitTypeDef* Cyclops = Find(TEXT("mon_051"), TEXT("サイクロプス"));
	if (Raddock && Mortaro && Cyclops)
	{
		TestTrue(TEXT("ラドッグは足が速い（歩く速さ 1.4 倍）"), FMath::IsNearlyEqual(SpeedRatio(*Raddock), 1.4f, 0.001f) && Params(*Raddock).SpeedCm > Raddock->SpeedM * 100.f);
		TestTrue(TEXT("ミツクビリュウは歩くのが遅く（0.7 倍）、攻撃の間隔は短い（0.8 倍）"),
			FMath::IsNearlyEqual(SpeedRatio(*Mortaro), 0.7f, 0.001f) && FMath::IsNearlyEqual(IntervalRatio(*Mortaro), 0.8f, 0.001f));
		TestTrue(TEXT("サイクロプスは間隔が長く（2 倍）、重い一撃（被害 1.8 倍）"),
			FMath::IsNearlyEqual(IntervalRatio(*Cyclops), 2.f, 0.001f) && FMath::IsNearlyEqual(AttackRatio(*Cyclops), 1.8f, 0.001f));
	}

	// 2. 気づく距離・追う距離の上限。
	if (const FEvsUnitTypeDef* Knight = Find(TEXT("mon_026"), TEXT("アイスナイト")))
	{
		TestTrue(TEXT("アイスナイトは 60m で気づき、気づいたあとは気づく距離より長く追う"), Knight->AggroM == 60.f && Knight->AggroKeepScale > 1.f
			&& Params(*Knight).AggroCm == 6000.f && Params(*Knight).AggroKeepScale == Knight->AggroKeepScale);
		TestTrue(TEXT("気づく距離 60m の敵は、100m 以内で動く行動プログラム（enemy_chaser）を使う（enemy_default は 40m）"),
			Knight->Behavior == TEXT("enemy_chaser") && Data.Behaviors.ContainsByPredicate([](const FEvsBehaviorProgram& P) { return P.Name == TEXT("enemy_chaser"); }));
	}
	if (const FEvsUnitTypeDef* Guard = Find(TEXT("mon_083"), TEXT("ガーディアン")))
	{
		TestTrue(TEXT("ガーディアンは持ち場から 20m までしか追わない"), Guard->LeashM == 20.f && Params(*Guard).LeashCm == 2000.f);
	}

	// 3. 隠れて待つ・動かない。
	const FEvsUnitTypeDef* Sandman = Find(TEXT("mon_046"), TEXT("サンドマン"));
	const FEvsUnitTypeDef* Sandworm = Find(TEXT("mon_r013"), TEXT("サンドワーム"));
	if (Sandman && Sandworm)
	{
		TestTrue(TEXT("サンドマンは 5m、サンドワームは 2m まで近づくまで隠れている"),
			Params(*Sandman).HiddenRevealCm == 500.f && Params(*Sandworm).HiddenRevealCm == 200.f);
	}
	if (const FEvsUnitTypeDef* Trifid = Find(TEXT("mon_010"), TEXT("トリフィード")))
	{
		TestTrue(TEXT("トリフィードは動かない"), Trifid->Stationary && Params(*Trifid).bStationary);
	}

	// 4. 動いている者だけを狙う。
	if (const FEvsUnitTypeDef* Mouse = Find(TEXT("mon_030"), TEXT("ヒュージマウス")))
	{
		TestTrue(TEXT("ヒュージマウスは、止まっている相手に気づく距離が半分"), Params(*Mouse).StillAggroScale == 0.5f);
	}

	// 5. 守りを半分だけ効かせる・後ろからの攻撃。
	if (const FEvsUnitTypeDef* Fist = Find(TEXT("mon_081"), TEXT("アイアンナックル")))
	{
		TestTrue(TEXT("アイアンナックルの攻撃は、守りを半分だけ効かせる"), Params(*Fist).DefenseEffectScale == 0.5f);
	}
	if (const FEvsUnitTypeDef* Rockman = Find(TEXT("mon_049"), TEXT("ロックヒューマノイド")))
	{
		TestTrue(TEXT("ロックヒューマノイドは、後ろから攻撃されると被害が 1.5 倍"), Params(*Rockman).BackDamageScale == 1.5f);
	}

	// 6. 離れた所へ届く音の攻撃。
	if (const FEvsUnitTypeDef* Skull = Find(TEXT("mon_077"), TEXT("スカルヘッド")))
	{
		const FEvsUnitSpawnParams P = Params(*Skull);
		TestTrue(TEXT("スカルヘッドは、8m まで届く音の攻撃（弾を飛ばさない）"), P.bSonic && P.RangeCm == 800.f);
	}

	// 7. 群れ。
	if (const FEvsUnitTypeDef* Pack = Find(TEXT("mon_036"), TEXT("イルガルン")))
	{
		TestTrue(TEXT("イルガルンは 8〜12 体の群れで出す"), Pack->PackMin == 8 && Pack->PackMax == 12);
		bool bAllInRange = true;
		for (int32 Seed = 0; Seed < 40; ++Seed)
		{
			const int32 Count = EvsTrait::PackCount(Pack->PackMin, Pack->PackMax, 3, Seed);
			bAllInRange &= Count >= 8 && Count <= 12;
		}
		TestTrue(TEXT("場面に 3 体と書いてあっても、群れの数（8〜12）で出す"), bAllInRange);
	}

	// 8. 敵の魔法（説明書の伝承 4 の N：DEC-182 の「図鑑の敵は魔法を唱えない」を、ロックとフレイヤについて変える）。ボスの魔法は Evs.Game.BossSpell.Table。
	const FEvsUnitTypeDef* Rock = Find(TEXT("mon_012"), TEXT("ロック"));
	const FEvsUnitTypeDef* Freya = Find(TEXT("mon_028"), TEXT("フレイヤ"));
	if (Rock && Freya)
	{
		FEvsUnitSpawnParams RockParams = Params(*Rock);
		EvsGameplay::AddSpells(RockParams, *Rock, Data.Spells);
		TestTrue(TEXT("ロックはフレアを唱える（魔法の枠にフレアがある）"), RockParams.Spells.Num() == 1 && RockParams.Spells[0].Id == FName(TEXT("flare")) && RockParams.Spells[0].Power > 0.f);
		TestTrue(TEXT("魔法を唱える敵は、魔法を唱える行動プログラム（enemy_caster）を使う"), Rock->Behavior == TEXT("enemy_caster") && Freya->Behavior == TEXT("enemy_caster"));
		TestTrue(TEXT("フレイヤはザンを、6m まで近づくと唱え始める（DEC-442）"), Freya->Spells.Num() == 1 && Freya->Spells[0] == FName(TEXT("zan")) && Freya->SpellStartM == 6.f && Params(*Freya).SpellStartCm == 600.f);
	}

	// 不変条件：性質を持つのは説明書に書かれた 15 種（と、持ち場だけを持つ章の敵）だけで、ボスのほかに魔法を持つ敵はロックとフレイヤだけ。ほかの敵・味方は既定の値のまま。
	const TSet<FName> Listed = { TEXT("mon_002"), TEXT("mon_033"), TEXT("mon_051"), TEXT("mon_026"), TEXT("mon_083"), TEXT("mon_046"), TEXT("mon_r013"), TEXT("mon_010"),
		TEXT("mon_030"), TEXT("mon_081"), TEXT("mon_049"), TEXT("mon_077"), TEXT("mon_036"), TEXT("mon_012"), TEXT("mon_028") };
	int32 Strays = 0;
	int32 SpellCasters = 0;
	for (const FEvsUnitTypeDef& Type : Data.UnitTypes)
	{
		const bool bPlain = Type.WalkSpeedScale == 1.f && Type.IntervalScale == 1.f && Type.DealtDamageScale == 1.f && Type.AggroKeepScale == 1.f && Type.LeashM == 0.f
			&& Type.HiddenRevealM == 0.f && !Type.Stationary && Type.StillAggroScale == 1.f && Type.DefenseEffectScale == 1.f && Type.BackDamageScale == 1.f
			&& Type.SoundRangeM == 0.f && Type.PackMax == 0 && Type.SpellStartM == 0.f;
		// 章の敵（本作で足した物語の敵。DEC-325 の光の番人・DEC-326 のゾーン）は、持ち場（leashM）だけを持てる。ほかの性質は既定のまま。
		const bool bChapterFoe = Data.Chapters.Chapters.ContainsByPredicate([&Type](const FEvsChapterDef& C)
			{ return C.Foes.ContainsByPredicate([&Type](const FEvsChapterFoeDef& F) { return F.Unit == Type.Id; }); });
		if (bChapterFoe)
		{
			FEvsUnitTypeDef Plain = Type;
			Plain.LeashM = 0.f;
			TestTrue(*FString::Printf(TEXT("章の敵 %s は持ち場を持ち、ほかの性質は既定のまま"), *Type.Id.ToString()), Type.LeashM > 0.f && Plain.WalkSpeedScale == 1.f && Plain.IntervalScale == 1.f && Plain.DealtDamageScale == 1.f
				&& Plain.AggroKeepScale == 1.f && Plain.HiddenRevealM == 0.f && !Plain.Stationary && Plain.StillAggroScale == 1.f && Plain.DefenseEffectScale == 1.f
				&& Plain.BackDamageScale == 1.f && Plain.SoundRangeM == 0.f && Plain.PackMax == 0 && Plain.SpellStartM == 0.f);
		}
		if (!bPlain && !Listed.Contains(Type.Id) && !bChapterFoe)
		{
			++Strays;
			AddError(FString::Printf(TEXT("%s に、説明書に無い敵の性質が付いている"), *Type.Id.ToString()));
		}
		if (Type.Team == EEvsTeam::Enemy && Type.Id.ToString().StartsWith(TEXT("mon_")) && !Type.Boss && Type.Spells.Num() > 0)
		{
			++SpellCasters;
			TestTrue(*FString::Printf(TEXT("%s：ボスのほかに魔法を持つのは、ロックとフレイヤだけ"), *Type.Id.ToString()), Type.Id == FName(TEXT("mon_012")) || Type.Id == FName(TEXT("mon_028")));
		}
	}
	TestEqual(TEXT("説明書に無い敵に性質は付いていない"), Strays, 0);
	TestEqual(TEXT("ボスのほかに魔法を唱える敵は 2 種（ロック・フレイヤ）"), SpellCasters, 2);
	return true;
}

// 主人公の体当たり（DEC-201）：敵へ向かって歩いて触れたときだけ攻撃する。攻撃の動きは前と同じものを続けない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameBumpTest, "Evs.Game.Rules.Bump", EvsGameTestFlags)
bool FEvsGameBumpTest::RunTest(const FString& Parameters)
{
	const FVector2D Hero(0.0, 0.0);
	const FVector2D Enemy(100.0, 0.0);
	TestTrue(TEXT("敵へ向かって歩いて、触れる距離にいれば体当たり"), EvsBump::IsBumping(Hero, FVector2D(1.0, 0.0), Enemy));
	TestTrue(TEXT("斜め 45 度でも向かっている"), EvsBump::IsBumping(Hero, FVector2D(1.0, 1.0), Enemy));
	TestFalse(TEXT("横（90 度）へ歩いているときは体当たりにならない"), EvsBump::IsBumping(Hero, FVector2D(0.0, 1.0), Enemy));
	TestFalse(TEXT("離れる向きでは体当たりにならない"), EvsBump::IsBumping(Hero, FVector2D(-1.0, 0.0), Enemy));
	TestFalse(TEXT("止まっていると体当たりにならない"), EvsBump::IsBumping(Hero, FVector2D::ZeroVector, Enemy));
	TestFalse(TEXT("触れる距離より遠いと体当たりにならない"), EvsBump::IsBumping(Hero, FVector2D(1.0, 0.0), FVector2D(EvsBump::ReachCm + 1.0, 0.0)));
	TestTrue(TEXT("重なっていれば、どちらへ歩いていても体当たり"), EvsBump::IsBumping(Hero, FVector2D(-1.0, 0.0), FVector2D(0.5, 0.0)));

	TestEqual(TEXT("動きが 1 本なら、いつも 0"), EvsBump::PickVariant(0, 7, 1), 0);
	TArray<int32> Seen;
	Seen.SetNumZeroed(4);
	int32 Previous = INDEX_NONE;
	bool bRepeated = false;
	for (uint32 Roll = 0; Roll < 40; ++Roll)
	{
		const int32 Pick = EvsBump::PickVariant(Previous, Roll * 2654435761u, 4);
		if (!TestTrue(TEXT("番号は 0〜3"), Pick >= 0 && Pick < 4))
		{
			return false;
		}
		bRepeated |= Pick == Previous;
		++Seen[Pick];
		Previous = Pick;
	}
	TestFalse(TEXT("前と同じ動きを続けない"), bRepeated);
	TestTrue(TEXT("4 本とも出る"), Seen[0] > 0 && Seen[1] > 0 && Seen[2] > 0 && Seen[3] > 0);
	return true;
}

// たま（DEC-223）：品物の値、ねらいの選び方、被害の決まり、投げる種類の選び方。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameBallRulesTest, "Evs.Game.Rules.Ball", EvsGameTestFlags)
bool FEvsGameBallRulesTest::RunTest(const FString& Parameters)
{
	// 品物データ：たま 4 品の値。
	FEvsMasterData Data;
	TArray<FString> Errors;
	const bool bLoaded = Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}
	if (!TestTrue(TEXT("GameData を読める"), bLoaded))
	{
		return false;
	}
	const FEvsItemDef* Adan = Data.FindItem(TEXT("ball_adan"));
	const FEvsItemDef* Sureto = Data.FindItem(TEXT("ball_sureto"));
	const FEvsItemDef* Boa = Data.FindItem(TEXT("ball_boa"));
	const FEvsItemDef* Smoke = Data.FindItem(TEXT("ball_kemuri"));
	if (!TestTrue(TEXT("たまが 4 品ある"), Adan && Sureto && Boa && Smoke))
	{
		return false;
	}
	TestTrue(TEXT("アダンのみ：値段 3・被害 20"), Adan->Kind == EEvsItemKind::Ball && Adan->Name == TEXT("アダンのみ") && Adan->Price == 3 && Adan->BallDamage == 20.f && !Adan->BallIgnoresDefense);
	TestTrue(TEXT("スレトのつめ：値段 27・被害 40（アダンの 2 倍）"), Sureto->Kind == EEvsItemKind::Ball && Sureto->Name == TEXT("スレトのつめ") && Sureto->Price == 27 && Sureto->BallDamage == 40.f && !Sureto->BallIgnoresDefense);
	TestTrue(TEXT("ボアのたね：値段 200・被害 30"), Boa->Kind == EEvsItemKind::Ball && Boa->Name == TEXT("ボアのたね") && Boa->Price == 200 && Boa->BallDamage == 30.f && !Boa->BallIgnoresDefense);
	TestTrue(TEXT("けむりだま：値段 3000・被害 200・守りを引かない"), Smoke->Kind == EEvsItemKind::Ball && Smoke->Name == TEXT("けむりだま") && Smoke->Price == 3000 && Smoke->BallDamage == 200.f && Smoke->BallIgnoresDefense);

	// 被害：たまの被害 − 守り ÷ 2（最低 1）。けむりだまは守りを引かない。
	TestEqual(TEXT("守り 0 ならたまの被害そのまま"), EvsBall::Damage(*Adan, 0.f), 20.f);
	TestEqual(TEXT("守り 10 なら 5 引く"), EvsBall::Damage(*Adan, 10.f), 15.f);
	TestEqual(TEXT("守りが高くても最低 1"), EvsBall::Damage(*Adan, 1000.f), 1.f);
	TestEqual(TEXT("けむりだまは守りを引かない"), EvsBall::Damage(*Smoke, 1000.f), 200.f);

	// 邪悪の印（DEC-229）：ボアのたねは邪悪な敵に 3 倍。守りの引き方は同じ式のあとに掛ける。ふつうの敵・アダンのみは倍にならない。
	TestEqual(TEXT("ボアのたねの倍率は 3"), Boa->EvilMultiplier, 3.f);
	TestEqual(TEXT("アダンのみの倍率は 1（邪悪でも倍にならない）"), Adan->EvilMultiplier, 1.f);
	TestEqual(TEXT("邪悪な敵（守り 0）にボアのたね 30 → 90"), EvsBall::Damage(*Boa, 0.f, true), 90.f);
	TestEqual(TEXT("ふつうの敵（守り 0）にボアのたねは 30"), EvsBall::Damage(*Boa, 0.f, false), 30.f);
	TestEqual(TEXT("印の引数を省くとふつうの敵と同じ"), EvsBall::Damage(*Boa, 0.f), 30.f);
	TestEqual(TEXT("邪悪な敵（守り 10）：30 × 3 − 5 = 85（3 倍してから守りを引く。DEC-236）"), EvsBall::Damage(*Boa, 10.f, true), 85.f);
	TestEqual(TEXT("邪悪な敵の守りがとても高ければ最低 1"), EvsBall::Damage(*Boa, 1000.f, true), 1.f);
	TestEqual(TEXT("アダンのみは邪悪な敵にも 20 のまま"), EvsBall::Damage(*Adan, 0.f, true), 20.f);
	TestEqual(TEXT("けむりだまも邪悪な敵に 200 のまま"), EvsBall::Damage(*Smoke, 1000.f, true), 200.f);

	// ねらい：前（左右 60 度以内）で 20m 以内のいちばん近い敵。
	const FVector Origin(1000.0, 1000.0, 0.0);
	const FVector2D East(1.0, 0.0);
	auto At = [&Origin](double ForwardCm, double SideCm) { return Origin + FVector(ForwardCm, SideCm, 50.0); };	// 東向きの前・横（高さは見ない）
	TArray<EvsBall::FCandidate> Enemies;
	TestEqual(TEXT("敵がいなければ選ばない"), EvsBall::PickTarget(Origin, East, Enemies), 0);
	Enemies.Add({ 1, At(-500.0, 0.0) });
	TestEqual(TEXT("後ろの敵は選ばない"), EvsBall::PickTarget(Origin, East, Enemies), 0);
	Enemies.Add({ 2, At(EvsBall::RangeCm + 100.0, 0.0) });
	TestEqual(TEXT("20m より遠い敵は選ばない"), EvsBall::PickTarget(Origin, East, Enemies), 0);
	Enemies.Add({ 3, At(0.0, 800.0) });
	TestEqual(TEXT("真横（90 度）の敵は選ばない"), EvsBall::PickTarget(Origin, East, Enemies), 0);
	Enemies.Add({ 4, At(1500.0, 0.0) });
	TestEqual(TEXT("前の敵を選ぶ"), EvsBall::PickTarget(Origin, East, Enemies), 4);
	Enemies.Add({ 5, At(800.0, 100.0) });
	TestEqual(TEXT("前の敵が何人かいれば、いちばん近い敵"), EvsBall::PickTarget(Origin, East, Enemies), 5);
	Enemies.Add({ 6, At(300.0, 300.0 * FMath::Tan(FMath::DegreesToRadians(59.0))) });
	TestEqual(TEXT("59 度の敵は前（もっと近ければ選ぶ）"), EvsBall::PickTarget(Origin, East, Enemies), 6);
	Enemies.Add({ 7, At(300.0, 300.0 * FMath::Tan(FMath::DegreesToRadians(61.0))) });
	TestEqual(TEXT("61 度の敵は前に入らない（59 度の敵のほうが近い）"), EvsBall::PickTarget(Origin, East, Enemies), 6);
	TArray<EvsBall::FCandidate> Side;
	Side.Add({ 8, At(300.0, 300.0 * FMath::Tan(FMath::DegreesToRadians(61.0))) });
	TestEqual(TEXT("61 度の敵だけなら選ばない"), EvsBall::PickTarget(Origin, East, Side), 0);
	TArray<EvsBall::FCandidate> Beside;
	Beside.Add({ 3, At(0.0, 800.0) });
	TestEqual(TEXT("向いている向きが北なら、真横だった敵が前になる"), EvsBall::PickTarget(Origin, FVector2D(0.0, 1.0), Beside), 3);
	TestEqual(TEXT("向きが無ければ選ばない"), EvsBall::PickTarget(Origin, FVector2D::ZeroVector, Enemies), 0);

	// 持っているたまと、投げる種類。
	FEvsInventoryState Inventory;
	TestTrue(TEXT("たまを持っていなければ一覧は空"), EvsBall::Owned(Inventory, Data.Items).Num() == 0);
	TestTrue(TEXT("持っていなければ、選びも空"), EvsBall::ResolveSelected(FName(), EvsBall::Owned(Inventory, Data.Items)).IsNone());
	EvsInventory::Add(Inventory, TEXT("potion"), 2);
	EvsInventory::Add(Inventory, TEXT("ball_kemuri"), 1);
	EvsInventory::Add(Inventory, TEXT("ball_adan"), 10);
	const TArray<const FEvsItemDef*> Owned = EvsBall::Owned(Inventory, Data.Items);
	TestTrue(TEXT("たまだけが、マスターデータの順に並ぶ（アダンのみ → けむりだま）"), Owned.Num() == 2 && Owned[0]->Id == TEXT("ball_adan") && Owned[1]->Id == TEXT("ball_kemuri"));
	TestTrue(TEXT("始めは持っているうちの最初の種類"), EvsBall::ResolveSelected(FName(), Owned) == FName(TEXT("ball_adan")));
	TestTrue(TEXT("選んだ種類を持っていればそれ"), EvsBall::ResolveSelected(TEXT("ball_kemuri"), Owned) == FName(TEXT("ball_kemuri")));
	TestTrue(TEXT("選んだ種類を持っていなければ最初の種類"), EvsBall::ResolveSelected(TEXT("ball_boa"), Owned) == FName(TEXT("ball_adan")));

	return true;
}

// まもりふだの大技（DEC-229 の (14)）：品物の値、使えるかの判定、被害、範囲の選び方、持っている札の集め方。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameCharmRulesTest, "Evs.Game.Rules.Charm", EvsGameTestFlags)
bool FEvsGameCharmRulesTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	const bool bLoaded = Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors);
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}
	if (!TestTrue(TEXT("GameData を読める"), bLoaded))
	{
		return false;
	}
	const FEvsItemDef* Charm = Data.FindItem(TEXT("key_mamorifuda"));
	if (!TestNotNull(TEXT("まもりふだの品がある"), Charm))
	{
		return false;
	}
	TestTrue(TEXT("まもりふだ：たからの品で、売れない（値段 0）"), Charm->Kind == EEvsItemKind::KeyItem && Charm->Name == TEXT("まもりふだ") && Charm->Price == 0);
	TestTrue(TEXT("【仮】大技は周り 8m に被害 500"), Charm->CharmDamage == 500.f && Charm->CharmRadiusM == 8.f && EvsCharm::IsCharm(*Charm));
	int32 Others = 0;
	int32 Daily = 0;
	for (const FEvsItemDef& Item : Data.Items)
	{
		Others += (Item.Id != Charm->Id && EvsCharm::IsCharm(Item) && !Item.CharmDaily) ? 1 : 0;
		Daily += Item.CharmDaily ? 1 : 0;
	}
	// DEC-412(4) で星のまもりふだ（1 日 1 回、減らない）が増えた。
	TestEqual(TEXT("使うと減る大技の品は、まもりふだだけ"), Others, 0);
	const FEvsItemDef* Star = Data.FindItem(TEXT("key_hoshi_no_mamorifuda"));
	TestTrue(TEXT("1 日 1 回の札は、星のまもりふだ 1 つだけ。大技はまもりふだと同じ"), Daily == 1 && Star && Star->CharmDaily && EvsCharm::IsCharm(*Star)
		&& Star->CharmDamage == Charm->CharmDamage && Star->CharmRadiusM == Charm->CharmRadiusM && !Charm->CharmDaily);

	// 被害：守りを引かない固定の値。最低 1。
	TestEqual(TEXT("被害は品物の欄の値そのまま"), EvsCharm::Damage(*Charm), 500.f);
	FEvsItemDef Weak;
	Weak.CharmDamage = 0.2f;
	Weak.CharmRadiusM = 1.f;
	TestEqual(TEXT("被害が小さくても最低 1"), EvsCharm::Damage(Weak), 1.f);
	TestFalse(TEXT("被害が 0 の品は大技ではない"), EvsCharm::IsCharm(FEvsItemDef()));

	// 使えるか：札が無い・主人公が倒れている・大技を持たない品は使えず、理由が出る。
	FString Error;
	TestTrue(TEXT("札が 1 枚あり主人公が無事なら使える"), EvsCharm::CanUse(*Charm, 1, true, Error));
	Error.Reset();
	TestTrue(TEXT("札が 0 枚なら使えず、理由が出る"), !EvsCharm::CanUse(*Charm, 0, true, Error) && !Error.IsEmpty());
	Error.Reset();
	TestTrue(TEXT("主人公が倒れていれば使えず、理由が出る"), !EvsCharm::CanUse(*Charm, 3, false, Error) && !Error.IsEmpty());
	Error.Reset();
	const FEvsItemDef* Potion = Data.FindItem(TEXT("potion"));
	TestTrue(TEXT("大技を持たない品は使えず、理由が出る"), Potion && !EvsCharm::CanUse(*Potion, 5, true, Error) && !Error.IsEmpty());

	// 範囲：周り（水平の距離）が半径以内の敵すべて。境目はふくむ。高さは見ない。近い順。
	const FVector Origin(1000.0, 1000.0, 0.0);
	TArray<EvsBall::FCandidate> Enemies;
	TestEqual(TEXT("敵がいなければ誰も選ばない"), EvsCharm::PickTargets(Origin, 8.f, Enemies).Num(), 0);
	Enemies.Add({ 1, Origin + FVector(800.0, 0.0, 0.0) });		// ちょうど 8m（ふくむ）
	Enemies.Add({ 2, Origin + FVector(801.0, 0.0, 0.0) });		// 8m を少し超える
	Enemies.Add({ 3, Origin + FVector(-300.0, 0.0, 5000.0) });	// 真後ろ 3m で、高さは大きく違う（水平で見るので入る）
	Enemies.Add({ 4, Origin + FVector(0.0, 500.0, 0.0) });		// 5m（向きは関係ない）
	Enemies.Add({ 5, Origin + FVector(0.0, -2000.0, 0.0) });	// 20m
	Enemies.Add({ 0, Origin });									// ID 0 は選ばない
	const TArray<int32> Hit = EvsCharm::PickTargets(Origin, 8.f, Enemies);
	TestTrue(TEXT("8m 以内の敵すべてを、近い順に選ぶ（3m → 5m → 8m ちょうど）"), Hit == TArray<int32>({ 3, 4, 1 }));
	TestEqual(TEXT("半径 0 なら誰も選ばない"), EvsCharm::PickTargets(Origin, 0.f, Enemies).Num(), 0);
	TestEqual(TEXT("半径を広げれば、遠い敵も入る（25m で 5 人。ID 0 は入らない）"), EvsCharm::PickTargets(Origin, 25.f, Enemies).Num(), 5);

	// 持っている札：数が 1 以上のときだけ一覧に出る。
	FEvsInventoryState Inventory;
	TestEqual(TEXT("札を持っていなければ一覧は空"), EvsCharm::Owned(Inventory, Data.Items).Num(), 0);
	EvsInventory::Add(Inventory, TEXT("potion"), 2);
	TestEqual(TEXT("ほかの品だけなら一覧は空"), EvsCharm::Owned(Inventory, Data.Items).Num(), 0);
	EvsInventory::Add(Inventory, Charm->Id, 1);
	const TArray<const FEvsItemDef*> Owned = EvsCharm::Owned(Inventory, Data.Items);
	TestTrue(TEXT("札を 1 枚持てば一覧に出る"), Owned.Num() == 1 && Owned[0]->Id == Charm->Id);
	TestTrue(TEXT("使うと札が 1 枚減って 0 になる（持ち物の決まりの減らし方）"), EvsInventory::Remove(Inventory, Charm->Id, 1) && EvsCharm::Owned(Inventory, Data.Items).Num() == 0);
	return true;
}

// 場所の種類と、帰還の品・魔法（DEC-229 の (4)。仕様書 11.02.04）：種類の決め方、使える所、断るとき品が減らないこと。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsGameTravelPlaceTest, "Evs.Game.Rules.TravelPlace", EvsGameTestFlags)
bool FEvsGameTravelPlaceTest::RunTest(const FString& Parameters)
{
	using namespace EvsTravel;
	// 町の円：境目をふくむ。半径 0 は町にならない。
	TArray<FTownCircle> Towns;
	Towns.Add({ FVector2D(100.0, 100.0), 50.0 });
	Towns.Add({ FVector2D(1000.0, 0.0), 0.0 });
	TestTrue(TEXT("円の中は町"), IsInsideTown(FVector2D(120.0, 100.0), Towns));
	TestTrue(TEXT("円の縁はふくむ"), IsInsideTown(FVector2D(150.0, 100.0), Towns));
	TestFalse(TEXT("円の外は町ではない"), IsInsideTown(FVector2D(150.1, 100.0), Towns));
	TestFalse(TEXT("半径 0 の円は町にならない"), IsInsideTown(FVector2D(1000.0, 0.0), Towns));
	TestFalse(TEXT("町が無ければ町ではない"), IsInsideTown(FVector2D::ZeroVector, TArray<FTownCircle>()));

	// 種類の決め方：重なったときは 海 → ダンジョン → 町 → 地上。
	FPlaceFacts Facts;
	TestTrue(TEXT("何も無ければ地上"), KindAt(Facts) == EEvsPlaceKind::Overworld);
	Facts.bInsideTown = true;
	TestTrue(TEXT("町の中は町"), KindAt(Facts) == EEvsPlaceKind::Town);
	Facts.bInDungeon = true;
	TestTrue(TEXT("町の中のダンジョンはダンジョン"), KindAt(Facts) == EEvsPlaceKind::Dungeon);
	Facts.bOnSea = true;
	TestTrue(TEXT("海の上は海"), KindAt(Facts) == EEvsPlaceKind::Sea);

	// 使える所：笛・フライは地上と町だけ。輪・ステップはダンジョンの中だけ。
	const EEvsPlaceKind Kinds[] = { EEvsPlaceKind::Overworld, EEvsPlaceKind::Dungeon, EEvsPlaceKind::Sea, EEvsPlaceKind::Town };
	for (const EEvsPlaceKind Kind : Kinds)
	{
		FString KindError;
		const bool bGroundOrTown = Kind == EEvsPlaceKind::Overworld || Kind == EEvsPlaceKind::Town;
		TestEqual(FString::Printf(TEXT("笛は地上と町だけ（%s）"), KindName(Kind)), CanUse(EEvsTravelTool::WindFlute, Kind, KindError), bGroundOrTown);
		TestEqual(FString::Printf(TEXT("フライは地上と町だけ（%s）"), KindName(Kind)), CanUse(EEvsTravelTool::Fly, Kind, KindError), bGroundOrTown);
		TestEqual(FString::Printf(TEXT("輪はダンジョンの中だけ（%s）"), KindName(Kind)), CanUse(EEvsTravelTool::PrayerRing, Kind, KindError), Kind == EEvsPlaceKind::Dungeon);
		TestEqual(FString::Printf(TEXT("ステップはダンジョンの中だけ（%s）"), KindName(Kind)), CanUse(EEvsTravelTool::Step, Kind, KindError), Kind == EEvsPlaceKind::Dungeon);
	}
	FString Error;
	TestFalse(TEXT("帰還の品でないものは使えない"), CanUse(EEvsTravelTool::None, EEvsPlaceKind::Overworld, Error));

	// 品を使う：断るときは品が減らず、理由が出る。成功すると 1 つ減る（使い捨て）。
	TestTrue(TEXT("笛の品 ID を見分ける"), ToolOfItem(TEXT("tool_kaze_no_fue")) == EEvsTravelTool::WindFlute);
	TestTrue(TEXT("輪の品 ID を見分ける"), ToolOfItem(TEXT("tool_inori_no_wa")) == EEvsTravelTool::PrayerRing);
	TestTrue(TEXT("ほかの品は None"), ToolOfItem(TEXT("potion")) == EEvsTravelTool::None);

	FEvsInventoryState Inventory;
	EvsInventory::Add(Inventory, TEXT("tool_kaze_no_fue"), 1);
	EvsInventory::Add(Inventory, TEXT("tool_inori_no_wa"), 1);
	FString Message;
	bool bUsed = TryUseItem(Inventory, TEXT("tool_kaze_no_fue"), EEvsPlaceKind::Dungeon, true, Message);
	TestFalse(TEXT("洞窟の中では笛を吹けない"), bUsed);
	TestEqual(TEXT("断りの理由は「笛が湿っている」"), Message, FString(TEXT("笛が湿っている")));
	TestEqual(TEXT("断られた笛は減らない"), EvsInventory::GetCount(Inventory, TEXT("tool_kaze_no_fue")), 1);
	TestFalse(TEXT("海の上でも笛は断られる"), TryUseItem(Inventory, TEXT("tool_kaze_no_fue"), EEvsPlaceKind::Sea, false, Message));

	Message.Reset();
	bUsed = TryUseItem(Inventory, TEXT("tool_inori_no_wa"), EEvsPlaceKind::Overworld, true, Message);
	TestFalse(TEXT("地上では輪を使えない"), bUsed);
	TestFalse(TEXT("断りの理由が出る"), Message.IsEmpty());
	TestEqual(TEXT("断られた輪は減らない"), EvsInventory::GetCount(Inventory, TEXT("tool_inori_no_wa")), 1);
	Message.Reset();
	bUsed = TryUseItem(Inventory, TEXT("tool_inori_no_wa"), EEvsPlaceKind::Dungeon, false, Message);
	TestFalse(TEXT("入口を覚えていないと輪は使えない"), bUsed);
	TestFalse(TEXT("入口が無いときも理由が出る"), Message.IsEmpty());
	TestEqual(TEXT("入口が無くて断られた輪は減らない"), EvsInventory::GetCount(Inventory, TEXT("tool_inori_no_wa")), 1);
	TestFalse(TEXT("ほかの品は使えない"), TryUseItem(Inventory, TEXT("potion"), EEvsPlaceKind::Town, true, Message));

	TestTrue(TEXT("ダンジョンの中で輪を使える"), TryUseItem(Inventory, TEXT("tool_inori_no_wa"), EEvsPlaceKind::Dungeon, true, Message));
	TestEqual(TEXT("輪は 1 つ減る"), EvsInventory::GetCount(Inventory, TEXT("tool_inori_no_wa")), 0);
	TestFalse(TEXT("輪が無ければ使えない"), TryUseItem(Inventory, TEXT("tool_inori_no_wa"), EEvsPlaceKind::Dungeon, true, Message));
	TestTrue(TEXT("町で笛を吹ける"), TryUseItem(Inventory, TEXT("tool_kaze_no_fue"), EEvsPlaceKind::Town, false, Message));
	TestEqual(TEXT("笛は使い捨て（1 回で砕ける）"), EvsInventory::GetCount(Inventory, TEXT("tool_kaze_no_fue")), 0);
	TestFalse(TEXT("砕けた笛はもう吹けない"), TryUseItem(Inventory, TEXT("tool_kaze_no_fue"), EEvsPlaceKind::Overworld, false, Message));
	return true;
}

#endif
