// ゲームの決まり（世界に触れない計算。宣言は EvsGameRules.h）：時刻と天気・画面の流れ。
#include "EvsGameRules.h"
#include "Misc/ConfigCacheIni.h"
#include "Algo/StableSort.h"
#include "JsonObjectConverter.h"
#include "InputCoreTypes.h"

// ---------------- EvsWorldTime ----------------

void EvsWorldTime::Advance(double& InOutHours, int32& InOutDay, double DeltaSeconds)
{
	if (DeltaSeconds <= 0.0)
	{
		return;
	}
	InOutHours += DeltaSeconds / SecondsPerGameHour;
	while (InOutHours >= 24.0)
	{
		InOutHours -= 24.0;
		++InOutDay;
	}
}

int32 EvsWorldTime::SleepUntilMorning(double& InOutHours, int32& InOutDay)
{
	const int32 Days = InOutHours < MorningHour ? 0 : 1;
	InOutDay += Days;
	InOutHours = MorningHour;
	return Days;
}

double EvsWorldTime::SunElevationDeg(double Hours)
{
	return 60.0 * FMath::Sin((Hours - 6.0) / 12.0 * UE_DOUBLE_PI);	// PI は float なので、6 時・18 時で 0 にならない
}

EEvsWeather EvsWorldTime::WeatherAt(int64 Seed, int32 Day, double Hours)
{
	const int64 Period = static_cast<int64>(Day) * 4 + static_cast<int64>(FMath::FloorToInt32(Hours / WeatherPeriodHours));
	// SplitMix64 相当の混ぜ方（EvsRng と同じ考え方）。
	uint64 X = static_cast<uint64>(Seed) ^ (static_cast<uint64>(Period) * 0x9E3779B97F4A7C15ull);
	X = (X ^ (X >> 30)) * 0xBF58476D1CE4E5B9ull;
	X = (X ^ (X >> 27)) * 0x94D049BB133111EBull;
	X = X ^ (X >> 31);
	const uint64 Roll = X % 10;	// 晴れ 6・くもり 3・雨 1 の割合（仮）
	return Roll < 6 ? EEvsWeather::Clear : (Roll < 9 ? EEvsWeather::Cloudy : EEvsWeather::Rain);
}

const TCHAR* EvsWorldTime::WeatherName(EEvsWeather Weather)
{
	switch (Weather)
	{
	case EEvsWeather::Cloudy: return TEXT("くもり");
	case EEvsWeather::Rain: return TEXT("雨");
	case EEvsWeather::Clear:
	default: return TEXT("晴れ");
	}
}

// ---------------- EvsScreenFlow ----------------

bool EvsScreenFlow::StartNew(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::Title)
	{
		return false;
	}
	State.Screen = EEvsScreen::Playing;
	return true;
}

bool EvsScreenFlow::CanContinue(const FEvsScreenFlowState& State, bool bSaveExists)
{
	return State.Screen == EEvsScreen::Title && bSaveExists;
}

bool EvsScreenFlow::Continue(FEvsScreenFlowState& State, bool bSaveExists)
{
	if (!CanContinue(State, bSaveExists))
	{
		return false;
	}
	State.Screen = EEvsScreen::Playing;
	return true;
}

bool EvsScreenFlow::OpenMenu(FEvsScreenFlowState& State, EEvsMenuTab Tab)
{
	if (State.Screen != EEvsScreen::Playing || Tab >= EEvsMenuTab::Count)
	{
		return false;
	}
	State.Screen = EEvsScreen::Menu;
	State.Tab = Tab;
	return true;
}

bool EvsScreenFlow::CloseMenu(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::Menu)
	{
		return false;
	}
	State.Screen = EEvsScreen::Playing;
	return true;
}

bool EvsScreenFlow::CycleTab(FEvsScreenFlowState& State, int32 Direction)
{
	if (State.Screen != EEvsScreen::Menu || Direction == 0)
	{
		return false;
	}
	const int32 Count = static_cast<int32>(EEvsMenuTab::Count);
	const int32 Next = ((static_cast<int32>(State.Tab) + (Direction > 0 ? 1 : -1)) % Count + Count) % Count;
	State.Tab = static_cast<EEvsMenuTab>(Next);
	State.SettingsCursor = -1;	// 設定の行は、項目の並びの行から始める
	return true;
}

bool EvsScreenFlow::OpenShop(FEvsScreenFlowState& State, FName ShopId)
{
	if (State.Screen != EEvsScreen::Playing || ShopId.IsNone())
	{
		return false;
	}
	State.Screen = EEvsScreen::Shop;
	State.ShopId = ShopId;
	State.ShopCursor = 0;
	State.bShopSelling = false;
	return true;
}

bool EvsScreenFlow::CloseShop(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::Shop)
	{
		return false;
	}
	State.Screen = EEvsScreen::Playing;
	State.ShopId = NAME_None;
	State.ShopCursor = 0;
	State.bShopSelling = false;
	return true;
}

bool EvsScreenFlow::ToggleShopSelling(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::Shop)
	{
		return false;
	}
	State.bShopSelling = !State.bShopSelling;
	State.ShopCursor = 0;
	return true;
}

void EvsScreenFlow::ClampShopCursor(FEvsScreenFlowState& State, int32 ItemCount)
{
	State.ShopCursor = FMath::Clamp(State.ShopCursor, 0, FMath::Max(0, ItemCount - 1));
}

bool EvsScreenFlow::OpenSaveSlots(FEvsScreenFlowState& State, bool bLoad)
{
	const EEvsScreen Need = bLoad ? EEvsScreen::Title : EEvsScreen::Playing;
	if (State.Screen != Need)
	{
		return false;
	}
	State.SlotsReturnScreen = State.Screen;
	State.Screen = EEvsScreen::SaveSlots;
	State.bSlotsLoad = bLoad;
	State.SlotCursor = 0;
	if (bLoad)
	{
		State.TitleCursor = 1;	// 記録の一覧を閉じると「つづきから」へ戻る（DEC-345(1)）
	}
	return true;
}

bool EvsScreenFlow::CloseSaveSlots(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::SaveSlots)
	{
		return false;
	}
	State.Screen = State.SlotsReturnScreen;
	State.SlotCursor = 0;
	return true;
}

bool EvsScreenFlow::MoveSlotCursor(FEvsScreenFlowState& State, int32 Direction)
{
	if (State.Screen != EEvsScreen::SaveSlots || Direction == 0)
	{
		return false;
	}
	const int32 Count = State.bSlotsLoad ? EvsSave::SlotCount : EvsSave::ManualSlotCount;
	State.SlotCursor = ((State.SlotCursor + (Direction > 0 ? 1 : -1)) % Count + Count) % Count;
	return true;
}

bool EvsScreenFlow::MoveTitleCursor(FEvsScreenFlowState& State, int32 Direction)
{
	if (State.Screen != EEvsScreen::Title || Direction == 0)
	{
		return false;
	}
	State.TitleCursor = State.TitleCursor == 0 ? 1 : 0;	// 2 行なので、どちらへ動かしても隣
	return true;
}

int32 EvsInputRepeat::Step(FState& State, bool bDown, double DeltaSec)
{
	if (!bDown)
	{
		State = FState();
		return 0;
	}
	// 重いコマの時間をそのまま足すと、1 回たたいただけで「押し続けた」ことになり、選びが飛ぶ。
	State.HeldSec += FMath::Clamp(DeltaSec, 0.0, MaxStepSec);
	constexpr double Slack = 1e-6;	// 刻みの足し算の誤差で、ちょうどの時刻を逃さない
	const int32 Due = State.HeldSec + Slack < DelaySec ? 0 : 1 + FMath::FloorToInt32((State.HeldSec - DelaySec + Slack) / IntervalSec);
	const int32 Count = FMath::Max(0, Due - State.Fired);
	State.Fired += Count;
	return Count;
}

bool EvsScreenFlow::OpenGuildMenu(FEvsScreenFlowState& State, FName GuildId, bool bVault)
{
	if (State.Screen != EEvsScreen::Playing || GuildId.IsNone())
	{
		return false;
	}
	State.Screen = EEvsScreen::GuildMenu;
	State.GuildId = GuildId;
	State.GuildCursor = 0;
	State.bGuildVault = bVault;
	State.GuildPane = EEvsGuildPane::Root;
	State.GuildChoiceCount = 0;
	return true;
}

bool EvsScreenFlow::CloseGuildMenu(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::GuildMenu)
	{
		return false;
	}
	State.Screen = EEvsScreen::Playing;
	State.GuildId = NAME_None;
	State.GuildCursor = 0;
	State.bGuildVault = false;
	State.GuildPane = EEvsGuildPane::Root;
	State.GuildChoiceCount = 0;
	return true;
}

int32 EvsScreenFlow::GuildRowCount(const FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::GuildMenu)
	{
		return 0;
	}
	if (State.GuildPane != EEvsGuildPane::Root)
	{
		return State.GuildChoiceCount;
	}
	return State.bGuildVault ? 3 : 4;
}

bool EvsScreenFlow::MoveGuildCursor(FEvsScreenFlowState& State, int32 Direction)
{
	const int32 Count = GuildRowCount(State);
	if (Count <= 0 || Direction == 0)
	{
		return false;
	}
	State.GuildCursor = ((State.GuildCursor + (Direction > 0 ? 1 : -1)) % Count + Count) % Count;	// 2 つのときは、どちらへ押しても入れ替わる
	return true;
}

bool EvsScreenFlow::OpenFlyTownChoice(FEvsScreenFlowState& State, int32 Count)
{
	if (State.Screen != EEvsScreen::Playing || Count <= 0)
	{
		return false;
	}
	State.Screen = EEvsScreen::GuildMenu;
	State.GuildId = NAME_None;
	State.GuildCursor = 0;
	State.bGuildVault = false;
	State.GuildPane = EEvsGuildPane::FlyTownCast;
	State.GuildChoiceCount = Count;
	return true;
}

bool EvsScreenFlow::OpenShipChoice(FEvsScreenFlowState& State, int32 Count)
{
	if (!OpenFlyTownChoice(State, Count))
	{
		return false;
	}
	State.GuildPane = EEvsGuildPane::ShipPort;
	return true;
}

bool EvsScreenFlow::OpenTavernHire(FEvsScreenFlowState& State, int32 Count)
{
	if (!OpenFlyTownChoice(State, Count))
	{
		return false;
	}
	State.GuildPane = EEvsGuildPane::TavernHire;
	return true;
}

bool EvsScreenFlow::OpenMountainAsk(FEvsScreenFlowState& State)
{
	if (!OpenFlyTownChoice(State, 2))
	{
		return false;
	}
	State.GuildPane = EEvsGuildPane::MountainAsk;
	return true;
}

bool EvsScreenFlow::SwitchToFlyReplace(FEvsScreenFlowState& State, int32 Count)
{
	if (State.Screen != EEvsScreen::GuildMenu || State.GuildId.IsNone() || State.GuildPane != EEvsGuildPane::Root || Count <= 0)
	{
		return false;
	}
	State.GuildPane = EEvsGuildPane::FlyTownReplace;
	State.GuildChoiceCount = Count;
	State.GuildCursor = 0;
	return true;
}

bool EvsScreenFlow::BackToGuildRoot(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::GuildMenu || State.GuildPane == EEvsGuildPane::Root)
	{
		return false;
	}
	State.GuildPane = EEvsGuildPane::Root;
	State.GuildChoiceCount = 0;
	State.GuildCursor = State.bGuildVault ? EvsScreenFlow::VaultFlyRow : EvsScreenFlow::GuildFlyRow;
	return true;
}

bool EvsScreenFlow::OpenFlight(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::Playing)
	{
		return false;
	}
	State.Screen = EEvsScreen::Flying;
	return true;
}

bool EvsScreenFlow::CloseFlight(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::Flying)
	{
		return false;
	}
	State.Screen = EEvsScreen::Playing;
	return true;
}

bool EvsScreenFlow::MoveSettingsCursor(FEvsScreenFlowState& State, int32 Direction)
{
	if (State.Screen != EEvsScreen::Menu || State.Tab != EEvsMenuTab::Settings || Direction == 0)
	{
		return false;
	}
	// -1（項目の並び）から最後の行までを回る。
	const int32 Count = EvsSettings::RowCount() + 1;
	const int32 Shifted = State.SettingsCursor + 1;
	State.SettingsCursor = ((Shifted + (Direction > 0 ? 1 : -1)) % Count + Count) % Count - 1;
	return true;
}

bool EvsScreenFlow::ReturnToTitle(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::Menu)
	{
		return false;
	}
	State.Screen = EEvsScreen::Title;
	State.Tab = EEvsMenuTab::Party;
	return true;
}

bool EvsScreenFlow::OpenQuestOffer(FEvsScreenFlowState& State, FName QuestId)
{
	if (State.Screen != EEvsScreen::Playing || QuestId.IsNone())
	{
		return false;
	}
	State.Screen = EEvsScreen::QuestOffer;
	State.OfferQuestId = QuestId;
	return true;
}

bool EvsScreenFlow::CloseQuestOffer(FEvsScreenFlowState& State)
{
	if (State.Screen != EEvsScreen::QuestOffer)
	{
		return false;
	}
	State.Screen = EEvsScreen::Playing;
	State.OfferQuestId = NAME_None;
	return true;
}

bool EvsScreenFlow::MoveShopCursor(FEvsScreenFlowState& State, int32 Direction, int32 ItemCount)
{
	if (State.Screen != EEvsScreen::Shop || Direction == 0 || ItemCount <= 0)
	{
		return false;
	}
	State.ShopCursor = ((State.ShopCursor + (Direction > 0 ? 1 : -1)) % ItemCount + ItemCount) % ItemCount;
	return true;
}

bool EvsScreenFlow::AllowsGameplayInput(const FEvsScreenFlowState& State)
{
	return State.Screen == EEvsScreen::Playing;
}

FString EvsScreenFlow::ProjectVersion()
{
	FString Version;
	GConfig->GetString(TEXT("/Script/EngineSettings.GeneralProjectSettings"), TEXT("ProjectVersion"), Version, GGameIni);
	return Version;
}

TArray<FString> EvsScreenFlow::DataErrorLines(bool bLoaded, const TArray<FString>& Errors)
{
	TArray<FString> Lines;
	if (bLoaded)
	{
		return Lines;
	}
	Lines.Add(TEXT("ゲームのデータを読めないため、始められません"));
	const int32 Shown = FMath::Min(Errors.Num(), DataErrorMaxReasons);
	for (int32 Index = 0; Index < Shown; ++Index)
	{
		// 理由の中の改行は、1 行に収める。
		const FString Reason = Errors[Index].Replace(TEXT("\r"), TEXT("")).Replace(TEXT("\n"), TEXT(" "));
		Lines.Add(Reason.Len() > DataErrorMaxChars ? Reason.Left(DataErrorMaxChars) + TEXT("…") : Reason);
	}
	if (Errors.Num() > Shown)
	{
		Lines.Add(FString::Printf(TEXT("ほか %d 件"), Errors.Num() - Shown));
	}
	return Lines;
}

FString EvsScreenFlow::VersionText(const FString& ProjectVersion)
{
	return ProjectVersion.IsEmpty() ? FString() : FString::Printf(TEXT("版 %s"), *ProjectVersion);
}

const TCHAR* EvsScreenFlow::TabName(EEvsMenuTab Tab)
{
	switch (Tab)
	{
	case EEvsMenuTab::Party: return TEXT("仲間");
	case EEvsMenuTab::Items: return TEXT("持ち物");
	case EEvsMenuTab::Equipment: return TEXT("装備");
	case EEvsMenuTab::Quests: return TEXT("クエスト");
	case EEvsMenuTab::TalkLog: return TEXT("会話");
	case EEvsMenuTab::Behavior: return TEXT("行動");
	case EEvsMenuTab::Map: return TEXT("地図");
	case EEvsMenuTab::Settings: return TEXT("設定");
	default: return TEXT("");
	}
}
