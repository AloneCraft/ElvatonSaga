#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Containers/Ticker.h"
#include "EvsGameRules.h"
#include "EvsScreenFlowSubsystem.generated.h"

// 画面の移り方（題名・遊ぶ・メニュー）を持つ役（仕様書 14.01・14.03）。
// 決まりは EvsScreenFlow の関数にあり、ここはゲームを止める・再開する・読み込むをつなぐだけ。
// 【暫定】形だけ。「題名へ戻る」、メニューの中での操作（並べ替え・使う・装備する）はまだない。
//
// 題名とメニューの間は、ゲームを止める（戦闘の一時停止と同じ仕組み）。
// 一時停止はエンジンのゲーム全体の一時停止で、手元の操作役（ローカルのプレイヤー）がいないと効かない。
// そのため、操作役のいない自動試験では「止める要求を出しているか」（IsHoldingGame）を確かめ、
// 実際に止まるかは、窓のない起動（Tools/shotscreens.bat）のログで確かめる。
// 利用者が P キーで止めていた場合は、メニューを閉じても止めたままにする。
UCLASS()
class ELVATONSAGA_API UEvsScreenFlowSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	// 題名画面を出す。ゲームの開始時に、窓のある実行でだけ呼ぶ（自動試験・検証用の起動では呼ばない）。
	void EnterTitle();

	// ゲームのデータ（GameData）が読めないときの、題名に出す文（先頭は見出し、続きは理由）。読めていれば空。
	// 空でない間は、「はじめから」も「つづきから」も始めない（DEC-348）。
	TArray<FString> GetDataErrorLines() const;

	bool StartNewGame();
	// ゲームオーバー（DEC-176）：題名画面へ戻り、ゲームを止める。題名に「ゲームオーバー」と出す。
	void EnterGameOver();
	bool IsGameOver() const { return bGameOver; }
	// 保存があれば読み込んで遊ぶ画面へ移る。読めなければ題名のまま、理由を返す。
	bool ContinueGame(FString& OutMessage);
	bool CanContinue() const;

	bool OpenMenu(EEvsMenuTab Tab);
	bool CloseMenu();
	// メニューが開いていて同じ項目なら閉じる。違う項目なら切り替える。閉じていれば開く。
	void ToggleMenu(EEvsMenuTab Tab);
	bool CycleTab(int32 Direction);
	// 店の一覧（DEC-181）。開いている間はゲームを止める（メニューと同じ）。
	bool OpenShop(FName ShopId);
	bool CloseShop();
	// 依頼を受けるかを聞く画面（DEC-183）。開いている間はゲームを止める。
	// 記録の枠の画面（DEC-186）。記録は遊んでいるとき、読み込みは題名のとき。開いている間はゲームを止める。
	bool OpenSaveSlots(bool bLoad);
	bool CloseSaveSlots();
	bool MoveTitleCursor(int32 Direction) { return EvsScreenFlow::MoveTitleCursor(State, Direction); }
	bool MoveSlotCursor(int32 Direction) { return EvsScreenFlow::MoveSlotCursor(State, Direction); }
	// マウスで行を直接選ぶ（DEC-191）。範囲の外は何もしない。
	void SetShopCursor(int32 Index, int32 Count) { if (State.Screen == EEvsScreen::Shop && Index >= 0 && Index < Count) { State.ShopCursor = Index; } }
	void SetSlotCursor(int32 Index) { if (State.Screen == EEvsScreen::SaveSlots && Index >= 0 && Index < (State.bSlotsLoad ? EvsSave::SlotCount : EvsSave::ManualSlotCount)) { State.SlotCursor = Index; } }
	void SetGuildCursor(int32 Index) { if (State.Screen == EEvsScreen::GuildMenu && Index >= 0 && Index < EvsScreenFlow::GuildRowCount(State)) { State.GuildCursor = Index; } }
	void SetSettingsCursor(int32 Index) { if (State.Screen == EEvsScreen::Menu && State.Tab == EEvsMenuTab::Settings && Index >= -1 && Index < EvsSettings::RowCount()) { State.SettingsCursor = Index; } }
	// メニューの項目を直接選ぶ（項目の並びのクリック）。
	void SelectTab(EEvsMenuTab Tab) { if (State.Screen == EEvsScreen::Menu && Tab < EEvsMenuTab::Count && State.Tab != Tab) { State.Tab = Tab; State.SettingsCursor = -1; } }
	// メニューの「設定」の行を ↑↓ で選ぶ（DEC-188）。
	bool MoveSettingsCursor(int32 Direction) { return EvsScreenFlow::MoveSettingsCursor(State, Direction); }
	// 枠の画面（読み込み）で選んだ枠から始める。読めなければ何も変えずに false。
	bool ContinueFromSlot(int32 Index, FString& OutMessage);
	// メニューから題名へ戻る。この後の「はじめから」は状態を最初に戻す。
	bool ReturnToTitle();
	// マジックギルドの選択（DEC-190）。開いている間はゲームを止める。
	// bVault が真なら魂の保管所の選択（きろくする・ふえにきろくする・フライをとうろくする）。
	bool OpenGuildMenu(FName GuildId, bool bVault = false);
	bool CloseGuildMenu();
	bool MoveGuildCursor(int32 Direction) { return EvsScreenFlow::MoveGuildCursor(State, Direction); }
	// フライの行き先の選び（唱えたあと）。保管所の選びを「どの町を消すか」へ切り替える・最初へ戻す。いずれもゲームは止まったまま。
	bool OpenFlyTownChoice(int32 Count);
	bool OpenShipChoice(int32 Count);
	bool OpenTavernHire(int32 Count);
	bool OpenMountainAsk();
	bool SwitchToFlyReplace(int32 Count) { return EvsScreenFlow::SwitchToFlyReplace(State, Count); }
	bool BackToGuildRoot() { return EvsScreenFlow::BackToGuildRoot(State); }
	// 空を飛んでいる間（DEC-211）：操作と戦闘を止める（ゲームを止める要求を出す）。
	bool OpenFlight();
	bool CloseFlight();
	bool OpenQuestOffer(FName QuestId);
	bool CloseQuestOffer();
	bool MoveShopCursor(int32 Direction, int32 ItemCount) { return EvsScreenFlow::MoveShopCursor(State, Direction, ItemCount); }
	bool ToggleShopSelling() { return EvsScreenFlow::ToggleShopSelling(State); }
	void ClampShopCursor(int32 ItemCount) { EvsScreenFlow::ClampShopCursor(State, ItemCount); }

	const FEvsScreenFlowState& GetState() const { return State; }
	bool AllowsGameplayInput() const { return EvsScreenFlow::AllowsGameplayInput(State) && !IsFading(); }

	// 暗転（EvsFade）：暗くし、まっ暗になったら Switch を 1 回だけ呼び、明ける。始まっている間に呼ぶと、何もせず false。
	// 画面の無い実行（自動試験）では、暗転を出さず、その場で Switch を呼ぶ。bShowLoading なら、まっ暗な間だけ「読み込み中…」を出す。
	// 暗転の間は操作を受けない（AEvsPlayerController::InputKey と、画面の板が止める）。
	bool FadeThen(TFunction<void()> Switch, bool bShowLoading = false);
	bool UsesFade() const;
	void AdvanceFade(float DeltaSec);
	// 切り替えを待っていれば、いますぐ行う（記録の前に、送るはずの時刻を先に送るため）。
	void RunPendingSwitch();
	bool IsFading() const { return Fade.Phase != EvsFade::EPhase::Idle; }
	float GetFadeAlpha() const { return EvsFade::Alpha(Fade); }
	bool IsLoadingTextShown() const { return bFadeShowsLoading && Fade.Phase == EvsFade::EPhase::Hold; }
	void SetFadeForcedOnForTest(bool bOn) { bFadeForcedOn = bOn; }
	virtual void Deinitialize() override;
	// 題名・メニュー・店の一覧のためにゲームを止める要求を出しているか。
	bool IsHoldingGame() const { return bHolding; }
	// 号令の輪（コントローラー・キーボード）を開いている間だけ、ゲームを止める（DEC-369(7)）。何度呼んでもよい。
	// 画面のために止めている間（IsHoldingGame）は、輪の側からは止めも動かしもしない。
	void HoldGameForRing();
	void ReleaseGameForRing();
	bool IsHoldingForRing() const { return (PlayHolds & RingHold) != 0; }
	// 映像とカメラの台本の間、世界の時間を止める（DEC-349(12)）。何度呼んでもよい。
	void SetSceneHold(bool bOn) { SetPlayHold(SceneHold, bOn); }
	bool IsHoldingForScene() const { return (PlayHolds & SceneHold) != 0; }

private:
	void HoldGame();
	void ReleaseGame();
	// 遊ぶ画面のまま止める理由。1 つでもある間は止め、全部なくなったら、止める前の止め方へ戻す。
	static constexpr uint8 RingHold = 1;
	static constexpr uint8 SceneHold = 2;
	void SetPlayHold(uint8 Reason, bool bOn);
	// 題名の最初の選び：読める記録があれば「つづきから」、無ければ「はじめから」。
	void ResetTitleCursor();
	// 先頭から Count 枠のうち、いちばん新しい記録の枠。読める記録が無ければ INDEX_NONE。
	int32 FindNewestSlot(int32 Count) const;

	EvsFade::FState Fade;
	TFunction<void()> PendingSwitch;
	FTSTicker::FDelegateHandle FadeTicker;	// 題名・メニューでゲームが止まっている間も進む時計
	bool bFadeShowsLoading = false;
	bool bFadeForcedOn = false;

	// 何も呼ばれていないワールド（自動試験など）では、遊ぶ画面から始める。
	FEvsScreenFlowState State = { EEvsScreen::Playing, EEvsMenuTab::Party };
	bool bHolding = false;
	bool bGameOver = false;
	bool bReturnedToTitle = false;	// メニューから題名へ戻った（次の「はじめから」で状態を最初に戻す）
	bool bWasPausedBeforeHold = false;
	uint8 PlayHolds = 0;
	bool bWasPausedBeforePlayHold = false;
};
