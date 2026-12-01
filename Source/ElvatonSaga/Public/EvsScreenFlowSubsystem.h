#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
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
	bool OpenQuestOffer(FName QuestId);
	bool CloseQuestOffer();
	bool MoveShopCursor(int32 Direction, int32 ItemCount) { return EvsScreenFlow::MoveShopCursor(State, Direction, ItemCount); }
	bool ToggleShopSelling() { return EvsScreenFlow::ToggleShopSelling(State); }
	void ClampShopCursor(int32 ItemCount) { EvsScreenFlow::ClampShopCursor(State, ItemCount); }

	const FEvsScreenFlowState& GetState() const { return State; }
	bool AllowsGameplayInput() const { return EvsScreenFlow::AllowsGameplayInput(State); }
	// 題名・メニュー・店の一覧のためにゲームを止める要求を出しているか。
	bool IsHoldingGame() const { return bHolding; }

private:
	void HoldGame();
	void ReleaseGame();

	// 何も呼ばれていないワールド（自動試験など）では、遊ぶ画面から始める。
	FEvsScreenFlowState State = { EEvsScreen::Playing, EEvsMenuTab::Party };
	bool bHolding = false;
	bool bGameOver = false;
	bool bWasPausedBeforeHold = false;
};
