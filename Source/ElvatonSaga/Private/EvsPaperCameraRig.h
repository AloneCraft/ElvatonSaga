#pragma once

#include "CoreMinimal.h"
#include "EvsPaperScene.h"

class APlayerController;
class AEvsPlayerCharacter;
class UCameraComponent;
class USpringArmComponent;

// 紙の地図を開いている間だけ、主人公のカメラを一人称へ動かして預かる（利用者の指示 2026-12-06）。
// カメラの部品（SpringArm・Camera）の設定は書き換えない。預かっている間だけ、
//   ・SpringArm の更新を止め、Camera の世界の位置・向きをこちらで決める
//   ・主人公に SetCameraHeld(true) を伝え、主人公側のカメラ更新を止める
//   ・主人公の体を隠す
// 返すときは、すべて元へ戻す（Camera の相対の姿勢・SpringArm の更新・体の表示・預かり）。
// 操作の向き（コントローラーの向き）と腕の長さ（ホイールで決めた距離）には触らない。
// 画面の刻みで進める（ゲームが止まっていても進む）。主人公・カメラが無い（画面なしの試験など）ときも、段階だけは進む。
class FEvsPaperCameraRig
{
public:
	~FEvsPaperCameraRig();

	// 1 刻み進める。bWantOpen は「地図を見せたいか」。OpenLimit は、途中の画を撮る検証のときだけ 1 より小さくする。
	void Update(APlayerController* Controller, bool bWantOpen, float DeltaSec, float OpenLimit = 1.f);

	// 預かっているものを、すべて元へ戻す（HUD が消えるときにも呼ぶ）。
	void Release();

	const FEvsPaperSceneState& GetScene() const { return Scene; }
	const FEvsPaperSceneSettings& GetSettings() const { return Settings; }
	bool IsEngaged() const { return bEngaged; }

private:
	void Engage(AEvsPlayerCharacter* Hero);
	void Apply(APlayerController* Controller, AEvsPlayerCharacter* Hero);

	FEvsPaperSceneState Scene;
	FEvsPaperSceneSettings Settings;

	bool bEngaged = false;
	TWeakObjectPtr<AEvsPlayerCharacter> HeldHero;
	TWeakObjectPtr<USpringArmComponent> HeldArm;
	TWeakObjectPtr<UCameraComponent> HeldCamera;
	FTransform SavedCameraRelative = FTransform::Identity;
	bool bSavedArmTick = true;
	bool bSavedHidden = false;
};
