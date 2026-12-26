#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Misc/FrameTime.h"
#include "EvsReviewChecks.h"
#include "EvsDevMap.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "UObject/Interface.h"
#include "InputActionValue.h"
#include "EvsGameTypes.h"
#include "EvsMouseInput.h"
#include "EvsGameRules.h"
#include "EvsEvents.h"
#include "EvsChapters.h"
#include "EvsDungeonGimmick.h"
#include "EvsDungeonBossData.h"
#include "EvsDungeonFoeData.h"
#include "EvsGameFramework.generated.h"

enum class EEvsCombatEvent : uint8;

class APlayerStart;
class ACameraActor;
class UCameraComponent;
class USpringArmComponent;
class UStaticMeshComponent;
class UInputAction;
class UInputMappingContext;
class AEvsPlayerCharacter;
class AEvsPier;
class AEvsRainbowBridge;
class AEvsYuriaTemple;
class SEvsHudWidget;
struct FEvsTypeVisual;
enum class EEvsMenuTab : uint8;	// EvsGameRules.h
enum class EEvsBattleCommand : uint8;	// EvsGameRules.h

// ---------------- 調べられるもの（仕様書 11.05）----------------

UINTERFACE()
class ELVATONSAGA_API UEvsInteractable : public UInterface
{
	GENERATED_BODY()
};

class ELVATONSAGA_API IEvsInteractable
{
	GENERATED_BODY()
public:
	// 調べた結果を OutMessage へ入れる。何かが起きたら true。
	virtual bool Interact(AEvsPlayerCharacter* By, FString& OutMessage) = 0;
	// 頭上に出す名前（何であるかを利用者に知らせる）。空なら出さない。
	virtual FString GetLabel() const { return FString(); }
};

// 宝箱（仕様書 11.06）。開けたことは進行の印として残り、保存される。
UCLASS()
class ELVATONSAGA_API AEvsChest : public AActor, public IEvsInteractable
{
	GENERATED_BODY()
public:
	AEvsChest();
	void Setup(const FEvsChestDef& InDef);
	// ボスを倒すまで開かない箱（DEC-398）が、まだ閉じているか。毎回ボスの印から決め、箱の側に印を持たない（食い違わないように）。
	bool IsLocked() const;
	FName GetChestId() const { return Def.Id; }
	FName GetOpenFlag() const { return Def.OpenFlag; }
	FLinearColor GetShownColor() const { return ShownColor; }	// いまの見た目の色（試験で使う）
	virtual bool Interact(AEvsPlayerCharacter* By, FString& OutMessage) override;
	virtual FString GetLabel() const override;
	// 全部受け取った印（「chest.<Id>」）。
	FName GetFlagName() const;
	// 中身の行ごとの、受け取り済みの数（進行の印から読む）。
	TArray<int32> GetTaken() const;
	// 全部受け取ったか。
	bool IsEmpty() const;
	// 進行の印に合わせて見た目を直す（読み込みの後に呼ぶ）。
	void RefreshVisual();
	// 受け取った ItemId の行を、まだ受け取っていない形に戻す（氷の橋の人形が箱へ戻る。DEC-484）。ほかの行はそのまま。戻したら true。
	bool PutBack(FName ItemId);

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Mesh;
	FEvsChestDef Def;
	FLinearColor ShownColor = FLinearColor::Black;
};

// 町の施設（仕様書 12.02・12.04・12.05）。近づいて調べると、進行役の UseService を呼ぶ。
// 【暫定】見た目は種類ごとの色の箱（店＝黄、宿＝橙、雇い場＝紫）。
UCLASS()
class ELVATONSAGA_API AEvsServicePoint : public AActor, public IEvsInteractable
{
	GENERATED_BODY()
public:
	AEvsServicePoint();
	void Setup(const FEvsServiceDef& InDef);
	virtual bool Interact(AEvsPlayerCharacter* By, FString& OutMessage) override;
	virtual FString GetLabel() const override;
	FName GetServiceId() const { return Def.Id; }

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Mesh;
	FEvsServiceDef Def;
};

// 時の門（DEC-349(13)・358）。調べると、対になった町の門へ一行で移る。【暫定】見た目は水色の板（光る門は美術の作業）。
UCLASS()
class ELVATONSAGA_API AEvsTimeGatePoint : public AActor, public IEvsInteractable
{
	GENERATED_BODY()
public:
	AEvsTimeGatePoint();
	void Setup(FName InGateId) { GateId = InGateId; }
	FName GetGateId() const { return GateId; }
	virtual bool Interact(AEvsPlayerCharacter* By, FString& OutMessage) override;
	virtual FString GetLabel() const override;

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Mesh;
	FName GateId;
};

// 話せる人。調べると、進行役の Talk を呼ぶ。【暫定】見た目は水色の柱。
UCLASS()
class ELVATONSAGA_API AEvsTalker : public AActor, public IEvsInteractable
{
	GENERATED_BODY()
public:
	AEvsTalker();
	void Setup(const FEvsTalkerDef& InDef);
	virtual bool Interact(AEvsPlayerCharacter* By, FString& OutMessage) override;
	virtual FString GetLabel() const override;
	virtual void Tick(float DeltaSeconds) override;
	FName GetTalkerId() const { return Def.Id; }
	const FEvsTalkerDef& GetDef() const { return Def; }
	// 章の間だけいる人（DEC-320）：いないときは見えず、当たらず、話せない。
	void SetPresent(bool bInPresent)
	{
		if (bPresent != bInPresent)
		{
			bPresent = bInPresent;
			SetActorHiddenInGame(!bPresent);
			SetActorEnableCollision(bPresent);
		}
	}
	bool IsPresent() const { return bPresent; }
	// 護衛のクエストで連れている間は、主人公の後ろについて歩く（DEC-183）。
	void SetFollowing(bool bInFollowing);
	bool IsFollowing() const { return bFollowing; }
	// 置かれた場所へ戻す（はじめからのとき）。
	void ResetToHome();

protected:
	virtual void BeginPlay() override;

private:
	bool bFollowing = false;
	bool bPresent = true;
	FVector HomeLocation = FVector::ZeroVector;

	UPROPERTY() TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY() TObjectPtr<USkeletalMeshComponent> Avatar;	// マネキン（読めれば円柱の代わりに出す）
	FEvsTalkerDef Def;
};

// ---------------- 主人公（仕様書 05.01・15.04・15.05）----------------

UCLASS()
class ELVATONSAGA_API AEvsPlayerCharacter : public ACharacter
{
	GENERATED_BODY()
public:
	AEvsPlayerCharacter();

	void MoveInput(const FVector2D& Value);
	// 地面の向き（長さ 1 まで）へ歩く。マウスで決めた歩き（DEC-292）。敵の体に当たって止まるのは MoveInput と同じ。
	void MoveWorld(const FVector2D& Direction);
	void LookInput(const FVector2D& Value);
	void ZoomInput(float Value);
	// 視点を主人公の後ろ・標準の高さへ戻し始める（仕様書 15.05.03）。0.3 秒で戻り、途中でカメラを動かすとやめる。
	void BeginCameraReset();
	bool IsCameraResetting() const { return bCameraResetting; }
	// カメラをほかの処理が預かる間（例：紙の地図を開いている間の一人称）は true にする。その間は、腕の長さ・上下の範囲・視点を戻す処理を止める。
	// 預かりを返したとき（false）は、希望の距離と範囲の決まりへ戻る（腕の長さは壁が無ければ、なめらかに戻る）。
	void SetCameraHeld(bool bHeld);
	bool IsCameraHeld() const { return bCameraHeld; }
	// 風の笛・フライで飛ぶ間のカメラ。飛ぶ間はゲームが止まるので、カメラの腕だけは止まっていても動くようにし、遠く・飛ぶ向きへ向ける。
	// bOn=false のときは、希望の距離へなめらかに戻る。
	void SetFlightView(bool bOn, float YawDeg);
	// 自分で決めた希望の距離と、壁で縮めた実際の距離（cm）。
	float GetDesiredArmLength() const { return DesiredArmCm; }
	float GetArmLength() const;
	// 体当たり（DEC-201）：敵へ向かって歩いて触れていれば、その敵へ攻撃し、攻撃の動きを流す。出せたら true
	// （触れていない・間隔が空いていない・倒れている・止まっている間は false）。毎フレーム呼ぶ。
	bool TryBumpAttack();
	// いま歩いている向き（地面の向き。直近 0.1 秒に移動の入力が無ければ 0）。体当たりと、ぶつかって話す（DEC-291）に使う。
	FVector2D GetRecentMoveDirection() const;
	// 体当たりで攻撃した回数（試験で確かめる）。
	int32 GetBumpAttackCount() const { return BumpAttackCount; }
	int32 GetWaterStops() const { return WaterStops; }	// 海・湖の岸で止めた回数（DEC-316）
	// 近くの調べられるものを調べる。
	bool Interact(FString& OutMessage);
	// E で調べる相手（調べる半径の中で、向いている方を優先し、同じくらいなら近い方。仕様書 11.05）。無ければ nullptr。画面の印も同じ相手に付ける。
	// 壁や建物に遮られた物は選ばない（DEC-346(12)）。
	AActor* FindInteractTarget() const;
	// 胸から相手の中心までが、壁・建物・地形に遮られていれば true。調べられる物どうしは遮らない。
	bool IsInteractSightBlockedTo(const AActor* Target) const;

	// 自分を人物（Entity）として登録し直す。開始時と、読み込みの後に呼ぶ。
	void RegisterUnit();

	int32 GetUnitId() const { return UnitId; }
	// 装備を付け替えたときに、手で出す攻撃の強さを合わせる。
	void SetAttackPower(float InAttackPower) { AttackPower = InAttackPower; }
	bool IsDown() const;
	FVector GetFeetLocation() const;

	// 体当たりの間隔（仮の値）。
	static constexpr float AttackIntervalSec = 0.45f;
	static constexpr float InteractRadiusCm = 300.f;
	static constexpr float BaseWalkSpeedCm = 160.f;
	static constexpr float BaseRunSpeedCm = 500.f;

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY() TObjectPtr<USpringArmComponent> CameraArm;
	// カメラ（仕様書 15.05）：希望の距離・視点を戻す途中の状態。毎フレーム UpdateCamera で腕の長さと向きを決める。
	float DesiredArmCm = EvsCamera::ArmDefaultCm;
	bool bCameraResetting = false;
	bool bCameraHeld = false;
	bool bFlightView = false;	// 風の笛・フライで飛んでいる間。希望の距離の代わりに、飛ぶ間の遠い距離を使う
	float CameraResetElapsed = 0.f;
	FRotator CameraResetStart = FRotator::ZeroRotator;
	FRotator CameraResetGoal = FRotator::ZeroRotator;
	void UpdateCamera(float DeltaSeconds);
	UPROPERTY() TObjectPtr<UCameraComponent> Camera;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Body;
	// 主人公の体のアニメーション（DEC-192）：待機・歩き・走りの 3 本を、速さで切り替える。読めなければ空（円柱のまま）。
	UPROPERTY() TMap<FName, TObjectPtr<UAnimSequence>> LocomotionAnims;
	FName PlayingLocomotion;
	void UpdateLocomotionAnim();
	// 体当たりの攻撃の動き（DEC-201）。毎回、前と違う 1 本を流す。流している間は、歩きの動きに戻さない。
	UPROPERTY() TArray<TObjectPtr<UAnimSequence>> AttackAnims;
	int32 LastAttackAnim = INDEX_NONE;
	double AttackAnimUntil = -1.0;
	// 敵の攻撃をよけたときの動き（DEC-213）。
	UPROPERTY() TObjectPtr<UAnimSequence> DodgeAnim;
	double DodgeAnimUntil = -1.0;
	void UpdateDodgeAnim();
	int32 BumpAttackCount = 0;
	// 海・湖の深い所へ入らない（DEC-316）。前のコマの位置と、岸で止めた回数（試験が見る）。
	void KeepOutOfWater();
	FVector2D LastDryCm = FVector2D::ZeroVector;
	bool bHasLastDryCm = false;
	int32 WaterStops = 0;

	int32 UnitId = 0;
	float AttackPower = 10.f;
	double NextAttackTime = 0.0;

	// 直近の移動入力（体当たりの向きに使う）。時刻はワールドの時間。
	FVector2D LastMoveInput = FVector2D::ZeroVector;
	double LastMoveInputTime = -100.0;
};

// ---------------- 入力（仕様書 15.01・15.02）----------------
// 入力の定義はコードで作る（アセットを使わない）。割り当ての変更（仕様書 15.07）はまだない。

struct FEvsPlayerControllerTestAccess;

UCLASS()
class ELVATONSAGA_API AEvsPlayerController : public APlayerController
{
	GENERATED_BODY()
	friend FEvsPlayerControllerTestAccess;	// 自動試験が、キーやボタンの行いを直に呼ぶため（Private/Tests）
public:
	// 窓での確認の画面の状態（HUD が読む）。
	const FEvsReviewState& GetReview() const { return Review; }
	// テスト用のミニマップの状態（HUD が読む）。
	const FEvsDevMapState& GetDevMap() const { return DevMap; }
	// 飛んでいる間は、ゲームが止まっていても、カメラの映像を毎フレーム更新する（止まったままだと、映像が飛び始めの 1 枚で固まる）。
	void SetFullTickWhenPaused(bool bOn) { bShouldPerformFullTickWhenPaused = bOn ? 1 : 0; }
	// 選んでいる町へ飛ぶ道のりの下見。選びが変わったときに作り直す。
	const FEvsDevMapPreview& GetDevMapPreview() const;
	AEvsPlayerController();
	// コントローラーが外れたとき（仕様書 15.03.03、利用者の決定 2026-12-06）：押していた入力を離した扱いにし、
	// 遊んでいる間ならメニューを開いてゲームを止め、知らせる。機器の抜き差しの知らせから呼ぶ（試験からも呼べる）。
	void HandleGamepadLost();
	// 紙の地図のカメラが動いている間（画面の側が毎コマ知らせる）。遊びへ戻る途中にメニューを開かせない（DEC-345）。
	void SetPaperCameraBusy(bool bBusy) { bPaperCameraBusy = bBusy; }
	// 台本のカメラ・紙の地図・空を飛んでいる間は、メニューを開けない。
	bool IsMenuOpeningBlocked() const;
	bool TrySkipScript();	// 遊ぶ画面で演出の途中なら、飛ばして true
	// 試験で割り当て（スティックの遊びなど）を確かめるため。
	const UInputMappingContext* GetInputMappingContext() const { return MappingContext; }
	// マウスの層（DEC-292）。試験は矢印の位置を差し替えられる（窓の無い起動では本物の矢印が無い）。空にすると本物の矢印に戻る。
	void SetPointerOverride(TOptional<FVector2D> At) { PointerOverride = At; }
	// 左クリックで選んでいる仲間（人物の番号。主人公は入らない）。
	const TArray<int32>& GetSelectedPersons() const { return SelectedPersons; }
	// 左ドラッグで囲んでいる途中なら、その四角（画面の点）。
	bool GetSelectBox(FBox2D& OutBox) const;
	// 右ドラッグでカメラを回している途中か。
	bool IsRotatingCamera() const { return SecondaryButton.IsDragging(); }
	// マウスで決めた歩き（地面・敵・話す相手へ）の途中か。
	bool HasMouseWalk() const { return MouseWalk != EMouseWalk::None; }
	bool IsRunHeld() const;
	// 号令の輪（DEC-293）。開いているなら、その真ん中（画面の点）。
	bool GetRingCenter(FVector2D& OutCenter) const { OutCenter = RingCenter; return bRingOpen; }
	// 輪で選んだあと、次の左クリックで指すもの（行き先・攻める敵）。
	EvsMouseInput::EPointMode GetPointMode() const { return PointMode; }
	// 画面の表示用：いまの矢印の位置（試験の差し替えを含む）。
	bool GetPointerForHud(FVector2D& Out) const { return GetPointer(Out); }
	// コントローラーで選んでいる途中（LT を押している間。DEC-295）か、そのときの候補（十字キーの左右で選んでいる人）。
	// キーボードで選んでいる途中（Ctrl を押したまま矢印キー。DEC-296）も同じ印で出す。
	bool IsPadSelecting() const { return bPadSelecting || bKeySelecting; }
	int32 GetPadCandidate() const { return PadCandidate; }
	// コントローラーの輪（RT を押している間）なら、右スティックが指している項目。それ以外は INDEX_NONE。
	bool IsPadRing() const { return bPadRing; }
	int32 GetPadRingItem() const;
	// キーボードの輪（R で開く。DEC-296）なら、矢印キーで指している項目。それ以外は INDEX_NONE。
	bool IsKeyRing() const { return bKeyRing; }
	int32 GetKeyRingItem() const { return bKeyRing ? KeyRingItem : INDEX_NONE; }
	// 輪の項目を選ぶ数字キーの見せる名前（1〜3 は設定のいまのキー、4・5 は決まったキー）。
	FString GetRingItemKeyName(int32 Item) const;
	// コントローラーで行き先・攻める敵を指している途中なら、地面の印の位置と、合わせている敵（無ければ 0）。
	bool GetPadMarker(FVector& OutAt, int32& OutEnemyUnitId) const { OutAt = PadMarker; OutEnemyUnitId = PadMarkerEnemy; return bPointByPad && PointMode != EvsMouseInput::EPointMode::None; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;

private:
	void EnsureInputObjects();
	void OnInputDeviceConnectionChange(EInputDeviceConnectionState NewState, FPlatformUserId UserId, FInputDeviceId DeviceId);
	FDelegateHandle DeviceConnectionHandle;
	AEvsPlayerCharacter* GetEvsCharacter() const;
	void Notify(const FString& Message) const;

	void OnMove(const FInputActionValue& Value);
	void OnLook(const FInputActionValue& Value);
	void OnZoom(const FInputActionValue& Value);
	void OnCameraReset(const FInputActionValue& Value);
	void OnInteract();
	void OnPause();
	void OnOrderFollow();
	void OnOrderAttack();
	void OnOrderHold();
	void OnOrderClear();	// 全員の号令を取り消す（追従へ戻す）
	bool HasActiveOrder() const;	// 追従のほかの号令か、だれかだけへの号令が出ているか
	void OnOrderGoHere();
	void OnOrderAttackThis();
	void OnToggleInventory();
	// コントローラーと右クリックの入力（DEC-222）。同じボタンが画面で働きを変えるので、
	// 画面の状態から EvsPadInput（EvsGameRules.h）で働きを決め、キーボードと同じ On〜 の処理へ振り分ける。
	void OnPadA();
	void OnPadB();
	void OnPadDir(uint8 Dir, bool bFromStick);
	void RunPadAct(uint8 Act);
	// A（遊んでいる間）：選んでいる種類のたまを 1 個投げる（DEC-223）。マウスは敵をクリックして投げる（DEC-292）。
	void OnThrowBall();
	// 画面が遊びで、戦闘のコマンドの窓も開いていないか。
	bool IsFreePlay() const;
	bool IsCommandWindowOpen() const;
public:
	// マウスでの操作（DEC-191）。行の番号の決まり：題名 0 はじめから・1 つづきから／依頼 0 うける・1 ことわる／
	// ギルド 0 いきかえらせる・1 きろくする／記録の枠 枠の番号／店 0 かう・うるの切り替え・1 から品／
	// 戦闘のコマンド コマンドの番号／設定 設定の行の番号。乗せると選び、左クリックで決め、右クリックで戻る。
	void HoverChoice(int32 Row);
	void ClickChoice(int32 Row);
	void BackFromScreen();
	void SelectMenuTab(int32 Index);
	// メニューの仲間・持ち物・装備の一覧（DEC-191）。Id は人物の ID（仲間・装備）か、持っている品物の並びの番号（持ち物。巻物で覚えさせる人を選んでいる間は人物の ID。DEC-224）。
	// 地図を選ぶ一覧（DEC-451）では、行の番号。
	// 乗せると選び、クリックでも選ぶ（持ち物はクリックで使い、地図はクリックで開く）。
	void HoverMenuRow(int32 Id);
	void ClickMenuRow(int32 Id);
	// 一覧の下のボタン：order_follow・order_attack・order_hold・squad・role・sort・filter・target・use・potion・slot_prev・slot_next・equip_next・equip_best。
	void RunMenuAction(FName Action);
	// いまマウスの矢印を出しているか（遊び以外の画面と、戦闘のコマンドの間）。
	bool IsMouseUiActive() const { return bMouseUi; }
	virtual void PlayerTick(float DeltaTime) override;
	// キーの割り当て（DEC-188）：設定で Enter を押した後、次に押されたキーを割り当てる。
	virtual bool InputKey(const FInputKeyEventArgs& Params) override;
	bool IsCapturingKey() const { return bCapturingKey; }
	// 設定のキーを、入力の割り当て（MappingContext）へ反映する。
	void ApplyKeySettings();
	// 題名の「はじめから」：名前の画面を通らず、すぐ遊び始める（DEC-216）。
	void StartNewFromTitle();
	// 遊ぶときの入力の型（矢印を出したまま、押している間だけマウスを窓に閉じ込める）。DEC-292。
	void ApplyPlayInputMode();
private:
	// 決定。同じコマに取消が来ていたら取消を優先するため、コマの終わりまで待ってから行う（DEC-345(12)）。
	void OnConfirm();
	void ResolveQueuedConfirm();	// 待っている決定を、取消が来ていなければ行う
	void RunConfirm();
	uint64 LastCancelFrame = MAX_uint64;	// 取消が最後に届いたコマ
	uint64 ConfirmFrame = 0;			// 待っている決定が届いたコマ
	bool bConfirmQueued = false;
	void OnContinue();
	void OnMenu();
	// 押し続けたときの連続入力（EvsInputRepeat）。画面の中だけ。ゲームが止まっていても進むよう、エンジンの刻みで回す。
	void TickInputRepeat(float DeltaSec);
	// 紙の地図が広がっている間のコントローラー（DEC-374(5)）：左スティックで矢印、LB・RB で縮小・拡大。
	class UEvsPaperMapSubsystem* GetOpenPaperMap() const;
	// メニューの「地図」で、どの地図を開くかを選んでいる間だけ返す（DEC-451）。
	class UEvsPaperMapSubsystem* GetPaperMapList() const;
	void TickPaperMapPad(float DeltaSec);
	EvsInputRepeat::FState InputRepeats[4];	// 上・下・左・右
	FTSTicker::FDelegateHandle InputRepeatTicker;
	bool bPaperCameraBusy = false;
	void OnTabNext();
	void OnTabPrev();
	// 遊んでいる間の ←→：雇い場で雇うときの値段の段（階級 1〜5）を次・前へ回し、選んだ段をお知らせへ出す。
	void CycleRecruitTierByKey(int32 Direction);
	void OnCursorUp();
	void OnCursorDown();
	void OnProgramPrev();
	void OnReviewToggle();
	void OnReviewMove(int32 Delta);
	void OnReviewAnswer(EEvsReviewAnswer Answer);
	void OnProgramNext();
	bool IsBehaviorTabOpen() const;
	bool IsPartyTabOpen() const;
	bool IsMenuTabOpen(EEvsMenuTab Tab) const;
	// 題名かメニューを出しているか（遊んでいる画面でない）。
	bool IsMenuOpen() const;
	void OnEquipBest();
	int32 OwnedItemCount() const;
	// 巻物で覚えさせる人を選んでいる状態を終える（DEC-224。画面を移るとき・閉じるとき・やめるとき）。
	void EndScrollTarget();
	// いま、覚えさせる人を選んでいるか（持ち物の画面で、巻物を選んだあと）。
	bool IsScrollTargeting() const;
	// 号令のキー：管理画面を開いていれば選んだ人（か組）へ、そうでなければ全体へ。
	void IssueOrderKey(EEvsPartyOrder Order);
	// 数字キー 1〜5（DEC-296）：輪が開いていればその項目を選ぶ。選んだ仲間がいればその人たちへ。
	// 誰も選んでいなければ、1〜3 は今までどおり全体の号令（IssueOrderKey）、4・5 は全員を相手に指し始める。
	void IssueRingKey(int32 Number);
	// 管理画面の操作（DEC-171）。メニューの「仲間」を開いている間だけ効く。
	void OnPartySort();
	void OnPartyFilter();
	void OnPartySquad();
	void OnPartyRole();
	void OnPartyOrderTarget();
	void OnPartyClearOrder();
	// 行動の編集（決定記録 DEC-110）。メニューの「行動」の項目を開いている間だけ効く。
	void OnBehaviorAddAction();
	void OnBehaviorAddIf();
	void OnBehaviorRemove();
	void OnBehaviorUndo();	// Ctrl+Z
	void OnBehaviorMoveUp();
	void OnBehaviorMoveDown();
	void OnBehaviorCycleCondition();
	// 入れ子の移動（Home：すぐ上の「もし」の中へ入れる、End：入っている「もし」の外へ出す）と、この人だけのプログラム（Insert：作る、Backspace：やめる）。キーは【仮】。
	void OnBehaviorIndent();
	void OnBehaviorOutdent();
	void OnBehaviorMakePersonal();
	void OnBehaviorClearPersonal();
	// メニューの「行動」を開いている間、「仲間」の欄で選んだ人（とその人が使うプログラム）を引き継ぐ。毎フレーム呼ぶ。
	void SyncBehaviorTarget();
	// 編集の結果を、変えられていれば動いている人物へすぐ反映し、結果の文（変えられなければ理由の文）をお知らせへ出す。
	void ReportBehaviorEdit(bool bChanged, const FEvsBehaviorProgram& Changed, const FString& Message);
	// 題名とメニューの間は、移動・攻撃などの遊びの入力を受けない。
	bool CanUseGameplayInput() const;

	// マウスの層（DEC-292）。
	void OnPrimaryDown();
	void OnPrimaryUp();
	void OnSecondaryDown();
	void OnSecondaryUp();
	void TickMouse();
	// 倒れた・去った仲間を、選び・選んでいる途中の候補・輪の相手から外す（DEC-345）。TickMouse の初めに呼ぶ。
	void DropUnavailablePersons();
	bool GetPointer(FVector2D& Out) const;
	bool IsShiftDown() const;
	// 画面の点の下にあるもの。人物なら OutUnitId、話す相手なら OutActor、地面に当たれば OutGround。
	// Mode が「この敵を攻める」なら、敵を囲む仲間や話す相手は拾わず、その点に近い敵を探す。
	EvsMouseInput::EPick PickAt(const FVector2D& Screen, int32& OutUnitId, AActor*& OutActor, FVector& OutGround, EvsMouseInput::EPointMode Mode = EvsMouseInput::EPointMode::None) const;
	void RunPrimaryClick(const FVector2D& Screen);
	void FinishBoxSelect(const FVector2D& From, const FVector2D& To);
	// 号令の輪（DEC-293）。
	void OpenRing(const FVector2D& At);
	void ChooseRingItem(EvsMouseInput::ERingItem Item);
	void RunPointClick(const FVector2D& Screen);
	void CloseRingAndPoint();
	// コントローラー・キーボードの輪を開いている間だけゲームを止める（マウスの輪は止めない。DEC-369(7)）。輪の開け閉めのたびに呼ぶ。
	void UpdateRingPause();
	// 号令の相手：選んでいる仲間。誰も選んでいなければ、いる仲間の全員（DEC-295）。
	TArray<int32> OrderTargets() const;
	// 画面の真ん中にいちばん近い仲間（選び始めの候補）。いなければ 0。
	int32 CenterCandidate() const;
	// キーボードの号令（DEC-296）：R の輪・矢印キー・Ctrl を押したまま矢印キーで仲間を選ぶ。
	void OpenKeyRing();
	bool HandleKeyArrow(uint8 Dir);	// 矢印キーを号令の輪・仲間の選びで使ったら true
	void TickKeys();
	bool IsCtrlDown() const;
	bool bKeySelecting = false;
	bool bKeyRing = false;
	int32 KeyRingItem = 0;
	// コントローラーで選ぶ・輪・指す（DEC-295）。
	void OnPadSelectBegin();
	void OnPadSelectEnd();
	void OnPadRingBegin();
	void OnPadRingEnd();
	void OnPadRingStick(const FInputActionValue& Value);
	void PadSelectDir(uint8 Dir);
	void ApplyPadSelection();
	TArray<int32> PadCandidates() const;	// 画面に写る仲間（主人公から 100m 以内）を、画面の左から右へ
	void TickPad(float DeltaTime);
	void RunPadPoint();
	bool bPadSelecting = false;
	TArray<int32> PadKept;
	int32 PadCandidate = 0;
	bool bPadRing = false;
	FVector2D PadRingStick = FVector2D::ZeroVector;
	bool bPointByPad = false;
	FVector PadMarker = FVector::ZeroVector;
	FVector2D PadMarkerStick = FVector2D::ZeroVector;
	int32 PadMarkerEnemy = 0;
	bool bRingOpen = false;
	FVector2D RingCenter = FVector2D::ZeroVector;
	EvsMouseInput::EPointMode PointMode = EvsMouseInput::EPointMode::None;
	TArray<int32> RingPersons;	// 輪を開いたときに選んでいた仲間（号令の相手）
	EvsMouseInput::FAllyClickMemo AllyClickMemo;
	int32 PendingNarrowPerson = 0;	// ダブルクリックでないと分かったら、この人だけに選び直す
	void StopMouseWalk() { MouseWalk = EMouseWalk::None; MouseWalkUnitId = 0; MouseWalkActor.Reset(); }
	enum class EMouseWalk : uint8 { None, Ground, Enemy, EnemyThrow, Talk };
	EMouseWalk MouseWalk = EMouseWalk::None;
	FVector MouseWalkGround = FVector::ZeroVector;
	int32 MouseWalkUnitId = 0;
	TWeakObjectPtr<AActor> MouseWalkActor;
	bool bPrimaryOnGround = false;	// 左ボタンを押した所が地面か（押したままで歩き続けるのは地面のときだけ）
	EvsMouseInput::FButtonTracker PrimaryButton;
	EvsMouseInput::FButtonTracker SecondaryButton;
	TOptional<FVector2D> PointerOverride;
	TArray<int32> SelectedPersons;
	bool bCursorShown = false;

	UPROPERTY() TObjectPtr<UInputMappingContext> MappingContext;
	// 設定で変えられる操作（ID → 入力の操作）と、いま割り当てているキー（DEC-188）。
	UPROPERTY() TMap<FName, TObjectPtr<UInputAction>> RebindableActions;
	TMap<FName, FKey> AppliedKeys;
	bool bCapturingKey = false;
	bool bMouseUi = false;
	int32 SeenBeamCount = 0;	// お知らせを出した、荷電粒子砲の溜めの回数（DEC-421）
	int32 SeenGazeCount = 0;	// お知らせを出した、デスアイの前ぶれの回数（増えたら「目が光った」と出す）
	FVector2D LastHoverMouse = FVector2D::ZeroVector;	// 最後に「乗った」を見たときのマウスの位置
	// マウスが前に「乗った」を見たときから動いたか（動いていなければ、選びを変えない）。
	bool MouseMovedSinceLastHover();
	int32 CaptureKeyIndex = INDEX_NONE;
	void ConfirmSettingsRow();
	UPROPERTY() TObjectPtr<UInputAction> MoveAction;
	UPROPERTY() TObjectPtr<UInputAction> LookAction;
	UPROPERTY() TObjectPtr<UInputAction> ZoomAction;
	// 視点を戻す（ホイールのクリック・右スティックの押し込み。仕様書 15.05.03）。
	UPROPERTY() TObjectPtr<UInputAction> CameraResetAction;
	UPROPERTY() TObjectPtr<UInputAction> InteractAction;
	UPROPERTY() TObjectPtr<UInputAction> PauseAction;
	UPROPERTY() TObjectPtr<UInputAction> OrderFollowAction;
	UPROPERTY() TObjectPtr<UInputAction> OrderAttackAction;
	UPROPERTY() TObjectPtr<UInputAction> OrderHoldAction;
	UPROPERTY() TObjectPtr<UInputAction> OrderGoHereAction;
	UPROPERTY() TObjectPtr<UInputAction> OrderAttackThisAction;
	UPROPERTY() TObjectPtr<UInputAction> InventoryAction;
	UPROPERTY() TObjectPtr<UInputAction> ConfirmAction;
	UPROPERTY() TObjectPtr<UInputAction> ContinueAction;
	UPROPERTY() TObjectPtr<UInputAction> MenuAction;
	UPROPERTY() TObjectPtr<UInputAction> TabNextAction;
	UPROPERTY() TObjectPtr<UInputAction> TabPrevAction;
	UPROPERTY() TObjectPtr<UInputAction> CursorUpAction;
	UPROPERTY() TObjectPtr<UInputAction> CursorDownAction;
	UPROPERTY() TObjectPtr<UInputAction> ProgramPrevAction;
	// 窓での確認の画面（-EvsReview のときだけ働く）。F9 で開閉、F5・F6 で項目、F7 ○、F8 ×、F10 わからない。
	UPROPERTY() TObjectPtr<UInputAction> ReviewToggleAction;
	UPROPERTY() TObjectPtr<UInputAction> ReviewPrevAction;
	UPROPERTY() TObjectPtr<UInputAction> ReviewNextAction;
	UPROPERTY() TObjectPtr<UInputAction> ReviewOkAction;
	UPROPERTY() TObjectPtr<UInputAction> ReviewNgAction;
	UPROPERTY() TObjectPtr<UInputAction> ReviewUnsureAction;
	FEvsReviewState Review;

	// テスト用のミニマップ（M で開閉。UE5 の設定が入っているときだけ）。
	FEvsDevMapState DevMap;
	mutable FEvsDevMapPreview DevPreview;
	UPROPERTY() TObjectPtr<UInputAction> DevMapToggleAction;
	void OnDevMapToggle();
	void FlyToDevMapTown();
	void HandleDevMapClick(const FVector2D& At, float ViewW);
	// テスト用メニューの命令（ボタンのクリック・ゲームパッド・キーで共通）。
	void RunDevUiCommand(EEvsDevUiCommand Command);
	// 左クリックがテスト用メニューのボタン（や、開いている地図の点）に当たったら true。
	bool HandleDevUiClick();
	// ゲームパッドで、テスト用メニューを開閉・操作する。使ったキーは true（ほかの操作へは渡さない）。
	bool HandleDevUiPadKey(const FInputKeyEventArgs& Params);
	bool HandleBehaviorPadKey(const FInputKeyEventArgs& Params);	// 「行動」の画面のボタン。受けたら true（ほかの働きへ渡さない）
	UPROPERTY() TObjectPtr<UInputAction> ProgramNextAction;
	UPROPERTY() TObjectPtr<UInputAction> BehaviorAddActionAction;
	UPROPERTY() TObjectPtr<UInputAction> BehaviorAddIfAction;
	UPROPERTY() TObjectPtr<UInputAction> BehaviorRemoveAction;
	UPROPERTY() TObjectPtr<UInputAction> BehaviorUndoAction;
	UPROPERTY() TObjectPtr<UInputAction> BehaviorMoveUpAction;
	UPROPERTY() TObjectPtr<UInputAction> BehaviorMoveDownAction;
	UPROPERTY() TObjectPtr<UInputAction> BehaviorCycleConditionAction;
	UPROPERTY() TObjectPtr<UInputAction> BehaviorIndentAction;
	UPROPERTY() TObjectPtr<UInputAction> BehaviorOutdentAction;
	UPROPERTY() TObjectPtr<UInputAction> BehaviorMakePersonalAction;
	UPROPERTY() TObjectPtr<UInputAction> BehaviorClearPersonalAction;
	UPROPERTY() TObjectPtr<UInputAction> PartySortAction;
	UPROPERTY() TObjectPtr<UInputAction> PartyFilterAction;
	UPROPERTY() TObjectPtr<UInputAction> PartySquadAction;
	UPROPERTY() TObjectPtr<UInputAction> PartyRoleAction;
	UPROPERTY() TObjectPtr<UInputAction> PartyOrderTargetAction;
	UPROPERTY() TObjectPtr<UInputAction> PartyClearOrderAction;
	UPROPERTY() TObjectPtr<UInputAction> EquipBestAction;
	// コントローラー（DEC-222）。A・B・十字キー・左スティックの上下左右。キーボードの動作とは別にして、振り分けで二重に働かないようにする。
	// マウスの左右のボタン（DEC-292）。押した・離したを受け、押し方の見分けは EvsMouseInput がする。
	UPROPERTY() TObjectPtr<UInputAction> PointerPrimaryAction;
	UPROPERTY() TObjectPtr<UInputAction> PointerSecondaryAction;
	UPROPERTY() TObjectPtr<UInputAction> PadAAction;
	UPROPERTY() TObjectPtr<UInputAction> PadLTAction;
	UPROPERTY() TObjectPtr<UInputAction> PadRTAction;
	UPROPERTY() TObjectPtr<UInputAction> PadRightStickAction;
	UPROPERTY() TObjectPtr<UInputAction> PadBAction;
	UPROPERTY() TObjectPtr<UInputAction> PadUpAction;
	UPROPERTY() TObjectPtr<UInputAction> PadDownAction;
	UPROPERTY() TObjectPtr<UInputAction> PadLeftAction;
	UPROPERTY() TObjectPtr<UInputAction> PadRightAction;
	UPROPERTY() TObjectPtr<UInputAction> PadStickUpAction;
	UPROPERTY() TObjectPtr<UInputAction> PadStickDownAction;
	UPROPERTY() TObjectPtr<UInputAction> PadStickLeftAction;
	UPROPERTY() TObjectPtr<UInputAction> PadStickRightAction;
};

// ---------------- 画面表示（仕様書 14.02）----------------

UCLASS()
class ELVATONSAGA_API AEvsHUD : public AHUD
{
	GENERATED_BODY()
public:
	// マウスで選んだ仲間の頭の上の印と、左ドラッグの囲みの四角を描く（DEC-292）。
	virtual void DrawHUD() override;
	// 号令で指されている敵（重なりなし）。頭の上に赤い ▼ を出す（DEC-370）。
	static TArray<int32> OrderedEnemies(const UEvsUnitSubsystem& Units);
	// 敵の頭の上に出す印（▼ と、コントローラーで合わせた敵の ◎）の高さ（足元から cm）。大きな敵では体の高さより上（DEC-446）。見た目が決まっていない敵は nullptr。
	static float TargetMarkHeightCm(const FEvsTypeVisual* Visual);
	// その敵の印を置く位置。敵がいなければ false。
	static bool GetTargetMarkLocation(const UEvsUnitSubsystem& Units, int32 UnitId, FVector& OutLocation);
	// 開発用（DEC-348）：選んでいるのが 1 人だけのとき、その人の体力・行動・選んだブロックの文。ほかは空。読むだけで、何も変えない。
	// コンソールの変数 Evs.Debug.ShowSelected が 1 の間だけ出す（既定は 0）。出荷用の構成では、いつも空。
	static FString DebugSelectedText(const UWorld* World, const TArray<int32>& SelectedPersons);
	// いつも出す窓の大きさ（ピクセル）。画面なしの実行では、測るためだけに部品を作る。
	TArray<FVector2D> MeasureAlwaysOnWindows(FIntPoint ScreenPx);
protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	TSharedPtr<SEvsHudWidget> Widget;
};

// ---------------- ゲームの進行役 ----------------

// 最小のゲームの場面を、起動時にコードで組み立てる（仕様書/実装仕様/全体骨格.md「起動の順序」）。
// 【暫定】本物のマップは、レベルエディターを作り込む段階で用意する。
UCLASS()
class ELVATONSAGA_API AEvsGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	AEvsGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void StartPlay() override;
	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;

	// 同行中の名簿どおりに、まだワールドにいない仲間を出す。出した人数を返す。
	int32 SpawnMissingCompanions();
	// 人を名簿へ加え、世界に出す（章の手順・台本の join）。もういる人は何もしない。加えた人数を返す。
	int32 AddPeopleToRoster(const TArray<int32>& PersonIds);
	// 章の手順で渡す品を、持ち物へ 1 つずつ入れる。渡した印がある品と、もう持っている品は増やさない。
	// bNotify なら、入った品を From（空なら名を出さない）と一緒に知らせる。入れた数を返す。
	int32 GiveChapterItems(const TArray<FName>& ItemIds, const FString& From, bool bNotify);
	// 物語の一時離脱（DEC-344(15)）と、戻すこと。
	bool SetMemberAway(int32 PersonId);
	bool ReturnMember(int32 PersonId);
	// 読み込みの後など、ワールドの人物と宝箱を、いまの状態に合わせて出し直す。
	void RebuildUnitsFromState();
	// 仲間（主人公を含む）の、いまの毒の重さを名簿へ写す（記録の前）／名簿の毒の重さを人物へ戻す（人物を出し直した後）。DEC-209
	void SyncPoisonToRoster();
	void ApplyPoisonFromRoster();
	// 新しく始める（ゲームオーバーの後の「はじめから」）：名簿・持ち物・クエスト・進行・時刻・行動プログラム・号令を最初に戻し、
	// ワールドの人物を出し直して、主人公を出発点で全回復する（DEC-179）。
	void ResetForNewGame();

	// 持ち物の中から、その人の欄ごとにいちばん強い装備を付け、能力をすぐ反映する（仕様書 10.08）。
	// 【暫定】形だけの操作：付ける物を選ぶ画面はない。付け替えた物があれば true。
	bool EquipBest(int32 PersonId, FString& OutMessage);
	// 町の施設を使う（店の一覧を開く・宿に泊まる・雇う）。使えたら true。結果の文を OutMessage へ入れる。
	bool UseService(FName ServiceId, FString& OutMessage);
	// 雇い場のそばに立つ傭兵に話す（DEC-447）：その人を雇う窓（酒場と同じ窓）を開く。もう名簿にいる人なら開かない。
	bool TalkToHire(FName ServiceId, int32 PersonId, FString& OutMessage);
	// 店で売っている品（店の定義の並びのまま。品物の定義が無いものは除く。DEC-181）。
	TArray<const FEvsItemDef*> GetShopItems(FName ServiceId) const;
	// 店で、並びの Index 番目の品を 1 つ買う。お金が足りない・持ち切れないときは買わずに理由を返す。
	bool BuyFromShop(FName ServiceId, int32 Index, FString& OutMessage);
	// 開いている店の一覧で、選んでいる品を 1 つ買う（Enter）。
	bool BuyAtShopCursor(FString& OutMessage);
	// 売れる品（持ち物のうち売値が 1 以上の物。品物の定義の並び順。DEC-184）。
	TArray<const FEvsItemDef*> GetSellableItems() const;
	// 店で、売れる品の並びの Index 番目を 1 つ売る。
	bool SellAtShop(FName ServiceId, int32 Index, FString& OutMessage);
	// 開いている店の一覧で Enter：「かう」なら買い、「うる」なら売る。
	bool ConfirmAtShopCursor(FString& OutMessage);
	// 開いている店の一覧の行の数（「かう」なら品ぞろえ、「うる」なら売れる品）。
	int32 GetShopListCount() const;
	int32 GetServiceCount() const { return Services.Num(); }

	// 話す（仕様書 14.10、DEC-291）。会話の窓を開き（前の会話は閉じる）、最初の台詞を返す。初めてなら物語の進み具合の印を立てる。
	// 依頼人なら、報告待ちのクエストの報酬を渡すか、依頼を受けるかを聞く画面を開き、その一言だけの会話にする（DEC-183）。
	// ふつうは、いまの状況の台詞（DEC-185）を最後まで順に送る会話にする。話せない相手なら何も変えずに false。
	bool Talk(FName TalkerId, FString& OutSpeaker, FString& OutLine);
	// 会話の窓を送る（E・Enter）。出している途中なら全部出し、出し終えていれば次へ。最後で閉じる。
	// Now は秒（省くといまの時刻 FPlatformTime::Seconds。試験は時刻を渡す）。
	EvsTalkWindow::EStep AdvanceDialogue(double Now = -1.0);
	bool IsDialogueOpen() const { return Dialogue.IsOpen(); }
	FName GetDialogueTalker() const { return Dialogue.IsOpen() ? DialogueTalker : NAME_None; }
	void CloseDialogue();
	// 演出を飛ばす（DEC-349(12)・370(4)）：カメラを使う台本と、カメラか光る線のある章の場面だけ。
	// 残りの台詞とカメラを省き、状態を変える命令は全部行う。依頼があれば返事を待つ。飛ばしたら true。
	bool CanSkipScript() const;
	bool SkipScript();
	// 試しの場（イベントの編集画面の「流す」。DEC-291(5)。EvsEventPie から呼ぶ）：題名を抜け、主人公を相手のそばへ置き、渡されたイベントを流す。
	// 相手がこの世界にいなければ、理由を入れて false。呼んだあとは、このワールドが終わるまで記録を書かず、物語の章も進めない【仮】。
	// 試しの印は、台本がその状態を変えるまで、このワールドのどのイベントにも効く（続けて話しかけても同じ分かれ道を通る）。
	bool StartEventTrial(const FEvsEventTrial& Trial, FString& OutError);
	bool IsTrialSession() const { return bTrialSession; }
	bool IsEventTrialRunning() const { return bTrialSession && (EventRunner.IsRunning() || Dialogue.IsOpen() || CinematicPlayer != nullptr); }
	// 台本の映像（シーケンサー。DEC-374(8)）の途中か。流れている間は、画面の表示を隠し、飛ばす操作だけを受ける。
	// 台詞の目印で止まって窓を出している間（IsDialogueOpen も真）も、映像の途中に数える。その間は会話の窓だけを見せ、送る操作も受ける。
	bool IsCinematicPlaying() const { return CinematicPlayer != nullptr; }
	// 映像のために、画面の表示を全部隠すか。暗転の黒い板も表示の中にあるので、暗転の間は隠さない（隠すと、暗い画面が急に消える）。
	bool HidesHudForCinematic() const;
	// 映像が終わったかを見て、終わっていれば台本の続きへ進める（毎コマ）。
	void UpdateCinematic();
	// 映像とカメラの台本の間は、世界の時間を止める（DEC-349(12)）。毎フレーム、操作の係から。
	// 止まっている間は主人公が動かないので、映像の終わりとカメラの切り替えもここで見る。
	void UpdateStageHold();
	// 窓に出すもの：話す人、いまの枚の見えている文、出し終えたか（▼）。閉じていれば false。
	bool GetDialogueView(FString& OutSpeaker, FString& OutVisibleText, bool& bOutPageDone, double Now = -1.0) const;
	// 読み返し（古い順、EvsTalkWindow::HistoryMax 件まで）。保存には入れない。
	const TArray<EvsTalkWindow::FLine>& GetDialogueHistory() const { return DialogueHistory; }
	// 主人公から毎フレーム呼ぶ：相手から離れたとき・戦闘が始まったときに窓を閉じる。ぶつかって話す（MoveDir は歩く向き。0 なら歩いていない）。
	// ぶつかって話し始めたら true。
	bool UpdateDialogue(const FVector& HeroFeet, const FVector2D& MoveDir);
	// ---- 物語の章（DEC-318）----
	// 主人公から毎フレーム呼ぶ：いまの手順が済んだら次へ進め、場面があれば会話の窓に出し、新しい目的を知らせる。
	// 会話の窓が開いている間・戦闘中は進めない（話し終えてから進む）。進めたら true。
	bool UpdateChapter(const FVector& HeroFeet);
	// 画面の隅の 1 行（章が無ければ空）。
	FString GetChapterHudLine() const;
	// 章の間だけいる人を、いまの章に合わせて出し入れする（主人公から毎フレーム。DEC-320）。
	void UpdateTalkerPresence();
	// いま、その人が自分の場所に立っているはずか：章と印の条件（from・until）を満たし、仲間になる人（person。DEC-489）なら、まだ名簿にいない。
	bool IsTalkerPresent(const FEvsTalkerDef& Def) const;
	// 場面の台詞を会話の窓に出す（話す相手のいない窓。離れても閉じない）。Chapter は行のカメラの地点の基準（章の町。DEC-321）。
	// Cinematic（章の映像。DEC-445）があれば先に流し、終わるか飛ばすと台詞を出す。流せなければ、すぐ台詞を出す。
	void ShowScene(const TArray<FEvsChapterLineDef>& Lines, const FEvsChapterDef* Chapter = nullptr, const FString& Cinematic = FString());
	// 題名の「はじめから」の直後（まっ暗な間）に呼ぶ：最初の章の始まりの映像を、最初の絵で止めておき、明けてから流す（DEC-445）。
	void PlayChapterOpening();
	// 章の映像を流してよいか。画面の無い実行（自動試験）と検証用の起動では流さない。試験は SetChapterCinematicsForTest で流す。
	bool AllowsChapterCinematics() const;
	void SetChapterCinematicsForTest(bool bOn) { bChapterCinematicsForTest = bOn; }
	// 場面の行のカメラ（DEC-321）：窓の行が変わったら、その行のカメラへなめらかに移す。窓が閉じたら主人公へ戻す。主人公から毎フレーム。
	void UpdateSceneCamera();
	// 場面のカメラの目の位置（cm）。ふだんは南東の斜め上。地点が建物や壁などの動かない物で隠れるときは、見える所まで真上寄りに上げる（DEC-345）。
	FVector PickSceneEyeCm(const FVector& Target) const;
	void UpdateSceneMark();
	// 章の敵（DEC-325）：出ているべき敵を出し、そうでない敵を消す。ストップで止まった敵は止め続ける。
	void UpdateChapterFoes();
	// ダンジョンの奥のボス（DEC-355(3)）：出ているべき姿を出し、そうでない姿を消す。
	void UpdateDungeonBosses();
	int32 GetDungeonBossUnit(FName BossId) const { const int32* Unit = DungeonBossUnits.Find(BossId); return Unit ? *Unit : 0; }
	void SetDungeonBossSpots(const TArray<EvsDungeonBoss::FBossSpot>& InSpots) { DungeonBossSpots = InSpots; }	// 試験で場所を差し替える
	// ダンジョンに 1 体だけ置く強敵（DEC-397(6)）：倒した印が無ければ出し、あれば消す。
	void UpdateDungeonFoes();
	int32 GetDungeonFoeUnit(FName FoeId) const { const int32* Unit = DungeonFoeUnits.Find(FoeId); return Unit ? *Unit : 0; }
	const TArray<EvsDungeonFoe::FFoeSpot>& GetDungeonFoeSpots() const { return DungeonFoeSpots; }
	void SetDungeonFoeSpots(const TArray<EvsDungeonFoe::FFoeSpot>& InSpots) { DungeonFoeSpots = InSpots; }	// 試験で場所を差し替える
	// ---- ユリア島（手引き 54。DEC-488）----
	// いまの世界のユリア島（虹の橋・神殿・島を囲む霧）を出す（前に出した物は消す）。
	void SpawnYuriaIsland();
	// 印に合わせて、島を囲む霧と虹の橋を当て直す。毎フレームと、読み込みの直後（人を置く前）に呼ぶ。
	void UpdateYuriaIsland();
	// 岬の道の切れ目で、持ち物の画面から「にじのたね」を使う。使えれば、品が 1 つ減り、印が立ち、橋が架かって、台詞が出る。
	bool TryPlantRainbow(FName ItemId, FString& OutMessage);
	const AEvsRainbowBridge* GetRainbowBridge() const;
	// 塞ぐ山の場所（mountain_breaks.json）を地面の仕組みへ登録し、割れる山の部品がレベルに無ければ、仮の岩山を出す（DEC-472）。
	void RegisterMountains();
	// 封印の間（手引き 01 の手順 4。DEC-365）：神殿の中で第 8 章を終え、まだ封じていなければ影を 2 体出す。出る条件が偽になったら消す（死なせない）。
	void UpdateSealRoom();
	// いま出している封印の影の数（試験で使う）。
	int32 GetSealShadowCount() const { return SealShadowUnits.Num(); }
	// 封印の祈り（手引き 01 の手順 5。DEC-365）：ひかりのしるしを使うと始まる。条件がそろわなければ、理由の文を OutMessage に入れて false。
	bool TryStartSealPrayer(FString& OutMessage);
	// 塞ぐ山の石碑を調べたとき（DEC-408・439）。崩す仲間がいれば、「はい・いいえ」で聞くか、まだ崩せないわけの台詞を出して true。
	// 石碑でない・時期の前・仲間になる前・もう崩した、なら何もせず false（ふつうの台本で話す）。
	bool ExamineMountainStone(FName TalkerId, FString& OutSpeaker, FString& OutLine);
	// 「はい・いいえ」の窓の、上の文（画面が、窓を開いている間だけ呼ぶ）。
	FString GetMountainAskText() const;
	// 祈りの毎フレームの処理（主人公の Tick から。UpdateTalkerPresence のあと）。時間は祈りの時計（DeltaSeconds の合計）で数える。
	void UpdateSealPrayer(float DeltaSeconds);
	bool IsSealPraying() const { return bSealPraying; }
	// 祈りの進み（0〜1）。
	float GetSealProgress01() const;
	// 攻撃を受けて進みが止まっている間か。
	bool IsSealPaused() const { return bSealPraying && SealClockSec < SealPauseUntil; }
	// 章の敵の単位の番号（出ていなければ 0）。試験と遊びの試験で使う。
	int32 GetChapterFoeUnit(FName FoeId) const;
	// 章の敵の逃げ場の動き（DEC-326）：0 戦う・1 逃げ場へ走る・2 逃げ場で体力を取り戻す。
	int32 GetChapterFoeRefugeMode(FName FoeId) const;
	bool IsSceneCameraAway() const { return bSceneCameraAway; }
	void SetSceneCameraAwayForTest(bool bAway) { bSceneCameraAway = bAway; }
	// 台本の場面と映像の間は、カメラを手で動かせない（回す・寄り引き・後ろへ戻す）。町の人との会話の間は動かせる（DEC-345）。
	bool IsCameraLockedByScript() const { return bSceneCameraAway || IsCinematicPlaying() || (IsDialogueOpen() && GetDialogueTalker().IsNone()); }
	// 話せる人の町の中心（m）。町を持たない人なら false。
	bool GetTalkerTownCenterM(FName TalkerId, FVector2D& OutM) const;
	// 章の進みに合わせて、世界の変化（橋の真ん中・川の水・塞ぐ山。DEC-321・406）を当て直す。読み込み・はじめから・手順が済んだときに呼ぶ。
	void ApplyChapterWorldChanges();
	// 主人公の名（仲間の一覧の主人公の名。名を明かす前は「主人公」）。
	FString GetHeroDisplayName() const;
	// 章の町の中心（m）。町が無い世界なら false。
	bool GetChapterTownCenterM(const FEvsChapterDef& Chapter, FVector2D& OutM) const;
	// 章の敵の位置の基準（m）。その町・ダンジョンがいまの世界に無ければ false。
	bool GetChapterFoeBaseM(const FEvsChapterDef& Chapter, const FEvsChapterFoeDef& Foe, FVector2D& OutM) const;
	// 依頼の画面で、受ける（Enter）・断る（Esc）。断っても、また話せば受けられる。
	bool AcceptQuestOffer(FString& OutMessage);
	bool DeclineQuestOffer(FString& OutMessage);
	// 場所・持ち物・護衛のクエストの目標を確かめる（0.25 秒ごと）。護衛の人を、主人公について歩かせる。
	void UpdateQuestGoals();
	// 話せる人の位置（m。場面の中心から）。
	bool GetTalkerLocationM(FName TalkerId, FVector2D& OutLocationM) const;
	AEvsTalker* FindTalker(FName TalkerId) const;
	int32 GetTalkerCount() const { return Talkers.Num(); }

	// ---- パーティーの管理（仕様書 06.07・06.08・14.04、DEC-161・171）。結果の文を OutMessage へ入れる ----
	// 全体へ号令（1・2・3 キー）。全員の個別の号令を消す。
	bool IssueOrderAll(EEvsPartyOrder Order, FString& OutMessage);
	// 管理画面で選んだ 1 人、または選んだ人の組へ号令。
	bool IssueOrderFromPartyScreen(EEvsPartyOrder Order, FString& OutMessage);
	// マウスで選んだ仲間（人物の番号）への号令（号令の輪。DEC-293）。主人公と名簿にいない人は飛ばす。号令を出せた人数を返す。
	// OrderPersons は追従・攻撃・待機（行き先と狙う敵は消す）。SendPersonsTo は待機にして指した点へ（人ごとに少しずらす）。
	// その人の行き先が入れない所（水・壁・物の中など）なら、その人には出さず、人数を知らせる（DEC-345）。
	// SendPersonsAgainst は攻撃にしてその敵を狙わせる。
	int32 OrderPersons(const TArray<int32>& Persons, EEvsPartyOrder Order, FString& OutMessage);
	int32 SendPersonsTo(const TArray<int32>& Persons, const FVector& Point, FString& OutMessage);
	int32 SendPersonsAgainst(const TArray<int32>& Persons, int32 EnemyUnitId, FString& OutMessage);
	// 管理画面で選んだ 1 人の個別の号令を消し、全体の号令に戻す。主人公・個別の号令が無い人は、理由を入れて false（何も変えない）。
	bool ClearOrderFromPartyScreen(FString& OutMessage);
	// 選んだ人の組を次へ（1→2→3→4→1）。
	bool CycleSelectedSquad(FString& OutMessage);
	// 表から、何人かをまとめて変える（DEC-428）。主人公と名簿にいない人は飛ばす。1 人も変えられなければ偽。
	bool SetPersonsSquad(const TArray<int32>& Persons, int32 Squad, FString& OutMessage);
	bool SetPersonsRole(const TArray<int32>& Persons, FName RoleType, FString& OutMessage);
	bool ClearPersonsOrder(const TArray<int32>& Persons, FString& OutMessage);
	// Item が None なら、その欄を外す。品が足りなくなったら、残りの人は変えない。
	bool EquipPersons(const TArray<int32>& Persons, EEvsEquipSlot Slot, FName Item, FString& OutMessage);
	// 選んだ人の役割（行動の型）を次へ。動いていれば行動プログラムをすぐ付け替える。
	bool CycleSelectedRole(FString& OutMessage);
	// 名簿の人ごとの号令を、ワールドの人物へ渡す。
	void SyncPartyOrders();
	// 傭兵の 1 日分の維持費を払う（DEC-177）。払えずに去った傭兵は、ワールドからも消す。去った人数を返す。
	int32 PayMercenaryUpkeep();
	// 傭兵に暇を出す（DEC-376(2)）。装備は持ち物へ戻る。戦闘中と、戻す品が持てないときは断る。
	bool DismissMercenary(int32 PersonId, FString& OutMessage);
	// 占い師が言う行き先の町の名前。分からなければ空。
	FString GetFortunePlaceTownName(const struct FEvsChapterDef& Chapter, int32 Step) const;
	// 装備の画面（DEC-173）：選んだ人の、選んだ欄を次の候補へ付け替える（最後の次は外す）。能力はすぐ反映する。
	bool CycleEquipForSelected(FString& OutMessage);
	// 戦闘のコマンドを実行する（DEC-175・176）。結果の文を OutMessage へ入れる。できなければ理由を入れて false。
	bool ExecuteBattleCommand(EEvsBattleCommand Command, FString& OutMessage);
	// 戦闘のコマンドの窓で「決める」（クリック・Enter・A）：たまの一覧が開いていれば、選んだ種類を投げる種類にして窓を閉じる。
	// そうでなければ選んでいるコマンドを実行し、「たま」で持っていれば一覧へ切り替える（窓は開いたまま）。それ以外は窓を閉じる。
	void ConfirmBattleCommand(FString& OutMessage);
	// 持っているたま（マスターデータの順）。
	TArray<const FEvsItemDef*> GetOwnedBalls() const;
	// たまを 1 個投げる（A・左クリック。DEC-223）：選んでいる種類を、主人公の前（左右 60 度以内）の 20m 以内にいる、いちばん近い敵へ。
	// 必ず当たる。敵がいない・たまを持っていないときは投げず（たまも減らず）、理由を OutMessage へ入れて false。
	bool ThrowBall(FString& OutMessage);
	// その敵へ投げる（マウスで敵をクリック。DEC-292）。届かない（20m より遠い）ときは false で、OutTooFar が true。
	bool ThrowBallAt(int32 TargetUnitId, FString& OutMessage, bool& OutTooFar);
	// まもりふだの大技（戦闘のコマンド「たから」。DEC-229 の (14)）：主人公の周りの敵すべてに、守りを引かない固定の被害を与え、札を 1 枚減らす。
	// 札が無い・主人公が倒れている・周りに敵がいないときは使わず（札も減らず）、理由を OutMessage へ入れて false。
	// 星のまもりふだは減らず、使った日を進行の印に残す（DEC-412(4)）。
	bool UseMamorifuda(FString& OutMessage);
	// しおかぜのふえ（DEC-417(1)）：海のそばの野で吹く。使えない所では断り、品は減らさない。
	bool UseSeaFlute(FName ItemId, FString& OutMessage);
	// 笛の効き目を、いまの場所と残りの時間に合わせる（UpdateQuestGoals から呼ぶ）。
	void UpdateSeaQuiet();
	// 効き目を消す（お知らせは出さない）。
	void ClearSeaQuiet();
	// 効き目の終わりの世界の時刻（秒）。吹いていなければ 0。試験用に値を直接決めることもできる。
	double GetSeaQuietUntilSec() const { return SeaQuietUntil; }
	void SetSeaQuietUntilSec(double WorldSec) { SeaQuietUntil = WorldSec; }
	// 回復の品を 1 つ使い、主人公とワールドにいる仲間の全員を回復する（DEC-174）。
	bool UseHealItemOnParty(FName ItemId, FString& OutMessage);
	// 持ち物の画面：選んだ品物を使う（回復の品は全員に効く。DEC-173・174）。
	bool UseSelectedItem(FString& OutMessage);
	// 読む品（books.json）を開く。持ち物の画面を閉じて、会話の窓に本文を出す。品は減らない。
	bool ReadBook(FName ItemId, FString& OutMessage);
	// 巻物を、選んだ 1 人に使って魔法を覚えさせる（DEC-224）。覚えられなければ理由を入れて false（巻物は減らない）。
	// 覚えた魔法は名簿に残り、次に出撃・再出現したときから魔法の枠に入る。
	bool LearnScroll(FName ItemId, int32 PersonId, FString& OutMessage);

	// ---- 場所と帰還の品・魔法（DEC-229 の (4)・DEC-206・211・214。利用者の決定 2026-12-06：地上と町の分だけつなぐ。輪とステップはダンジョンができてから）----
	// 町の円（世界のレベルの町の目印。場面を組み立てるときに集める。試験は SetTravelTowns で渡す）。
	void SetTravelTowns(const TArray<EvsTravel::FTownSite>& InTowns) { TravelTowns = InTowns; }
	const TArray<EvsTravel::FTownSite>& GetTravelTowns() const { return TravelTowns; }
	// 笛・フライで町へ降りる所（m。DEC-341）：広場の中心。空いていなければ、近くの空いている所。bOutMoved は中心からずらしたか、bOutFound は空いている所が見つかったか。
	FVector2D GetLandingM(const EvsTravel::FTownSite& Town, bool* bOutMoved = nullptr, bool* bOutFound = nullptr) const;
	// 降りてよい所か：入れない水・倒木と大岩の列・ダンジョンの壁・建物や小物（主人公の体が重なる）・人と施設の目印のそばでない。
	bool IsLandingFree(const FVector2D& PosM, FString* OutReason = nullptr) const;
	// 立てる所か。bClearOfMarkers なら人・施設の目印のそばも避ける。FeetZCm があれば、地形の高さの代わりにその高さで体の重なりを調べる（橋・ダンジョンの床）。
	bool IsPositionOpen(const FVector2D& PosM, bool bClearOfMarkers, const double* FeetZCm, FString* OutReason) const;
	// 「ここへ行く」の、1 人の行き先（Goal。cm）に立てるか。Point は指した点（坂での高さの差を直すのに使う）。立てないときは、OutReason に理由を入れる。
	bool CanStandAtGoal(const FVector& Goal, const FVector& Point, FString* OutReason = nullptr) const;
	// 町ごとの降りる所をログに出す（場面を組み立てた後に 1 回）。
	void LogLandingSpots() const;
	// テスト用のミニマップから、任意の町の位置へ風の笛で飛ぶ（m）。
	bool FlyToPlace(const FVector2D& CenterM) { return BeginFlightAt(CenterM); }
	// 飛ぶ前の下見：いまの位置から CenterM（m）へ飛ぶ道のりと、道のりに沿った地面の高さを作る（飛ばない）。
	void PlanFlightAt(const FVector2D& CenterM, EvsTravel::FFlightPlan& OutPlan, TArray<double>& OutGroundZ) const;
	// ダンジョンの範囲。場面を組み立てるとき仮の場面のダンジョン（SpawnDungeons）から集める。試験の場は SetTravelDungeons で差し替える。
	void SetTravelDungeons(const TArray<EvsTravel::FDungeonSite>& InDungeons) { TravelDungeons = InDungeons; }
	const TArray<EvsTravel::FDungeonSite>& GetTravelDungeons() const { return TravelDungeons; }
	// 封印の間を試験の場で決める（ダンジョンの Id と部屋の中心の m）。ふつうは UpdateSealRoom が世界のダンジョンの「ragon_temple」から求める。
	void SetSealRoom(FName DungeonId, const FVector2D& CenterM) { SealDungeonId = DungeonId; SealCenterM = CenterM; bSealRoomKnown = true; }
	const TArray<TObjectPtr<class AEvsDungeonActor>>& GetDungeonActors() const { return DungeonActors; }
	// ダンジョンへ入った瞬間に入口（中へ入る直前に外で最後に立っていた位置）を進行の印へ覚え、外にいる間は忘れる。
	// 0.25 秒ごとの確認（UpdateQuestGoals）から呼ばれる。ダンジョンの円が無ければ何もしない。試験からも呼べる。
	void UpdateDungeonEntrance();
	// 先頭の人が、出口の先を持つダンジョン（坑道）の出口のマスに立っていたら、その先へ出る（DEC-333）。出たら true。
	bool UpdateDungeonExitTo();
	// 先頭の人が、出口の先の口（FDungeonSite::bEnterFromExit）へ外から歩いて入ったら、暗転して出口の隣のマスへ移す（DEC-413(2)）。入ったら true。
	// 入口の記憶は、口の外で最後に立っていた位置になる（いのりのわ・ステップは、入った側の口へ戻る）。0.25 秒ごとの確認から呼ばれる。
	bool UpdateDungeonBackEntrance();
	// ダンジョンの仕掛け（DEC-309・310）：主人公が踏んだスイッチの扉を開け、鍵穴のすぐ隣で鍵を持っていれば開ける（鍵は 1 つ減る。品の印 KeepWhenOpening があれば減らない）。
	// 開いたら並びと壁の見た目を作り直す。0.25 秒ごとの確認（UpdateQuestGoals）から呼ばれる。仕掛けのあるダンジョンが無ければ何もしない。試験からも呼べる。
	void UpdateDungeonGimmicks();
	// 隠し扉を調べた：決まった品（ふういんのしょ）を持っていれば開く。品は減らない。開いた印は保存される（DEC-346(14)・347(11)）。
	bool TryOpenSecret(const FString& DungeonId, const FString& GimmickId, FString& OutMessage);
	// 開いている扉・鍵穴の Id（世界のダンジョンの Id ごと）。試験が見る。
	const TSet<FString>& GetOpenGimmicks(const FString& DungeonId) const;
	// 氷の橋の見た目と当たり（無ければ nullptr）。試験が見る。
	class AEvsIceBridge* GetIceBridge(const FString& DungeonId, const FString& GimmickId) const;
	// 押す岩の、いまのマス（岩の Id → マス）。始めは仕掛けの一覧のとおり。ダンジョンを出ると始めへ戻る（DEC-312）。
	TMap<FString, FIntPoint> GetRockPositions(const FString& DungeonId) const;
	// 主人公のいる町の ID。町の外なら NAME_None。
	FName GetCurrentTownId() const;
	// いまの場所の種類。ダンジョンの円の中ならダンジョン、町の円の中なら町、それ以外は地上（海はまだ世界に無い）。
	EEvsPlaceKind GetCurrentPlaceKind() const;
	// 町の名前（円の一覧から。無ければ ID のまま）。
	FString GetTownName(FName TownId) const;
	// 施設の位置（m。世界の座標）：始めの町に置く施設（AtStartTown）は始めの町の広場から、それ以外は場面の基準から。
	FVector2D GetServicePositionM(const FEvsServiceDef& Def) const;
	// 施設のある町（笛の記録・フライの登録に使う）。町の外なら NAME_None。
	FName GetServiceTownId(const FEvsServiceDef& Def) const;
	// 魂の保管所・マジックギルドの選びで決めたとき：きろくする（枠の画面へ）・ふえにきろくする・フライをとうろくする。
	// 保管所のある町が決まらない（町の外）ときは、記録も登録もせず、理由を入れて false。
	bool RecordFluteAtVault(FName VaultId, FString& OutMessage);
	// フライの登録。3 か所が埋まっていて新しい町なら、「どの町を消すか」の選びへ移って true（消す町を選ぶと登録する）。
	bool RegisterFlyAtVault(FName VaultId, FString& OutMessage);
	// 笛を吹く・輪を使う（笛・輪の品）。笛は記録の町へ飛び（DEC-211）、輪はダンジョンの中で入った入口の外へ出る（飛ばずに着く。仲間も一緒）。使うと品が 1 減る。
	// 使えない場所・記録が無い（輪は入口を覚えていない）・笛でもう記録の町にいるときは、理由を入れて false（品は減らない）。
	bool UseTravelItem(FName ItemId, FString& OutMessage);
	// フライ（魔法）を唱える（持ち物の画面で「フライのまきもの」を選ぶと呼ばれる）。
	// 原作の ROM どおり、拾うと全体の印が立ち、誰でも唱えられる。唱え手は PickFlyCaster の【仮】の決め方（MP がいちばん多い人）。MP は原作の表どおり 20。
	// まだ手に入れていない・戦闘中・使えない場所・MP が足りない・登録した町が無いときは、理由を入れて false（MP は減らない）。
	// 成功すると、行き先を登録した町から選ぶ画面が開く（メニューから呼んだときは、メニューを閉じる）。選んで決めると MP を使って飛ぶ。
	bool CastFly(FString& OutMessage);
	// ステップ（魔法）を唱える（持ち物の画面で「ステップのまきもの」を選ぶと呼ばれる）。フライと同じく、拾うと全体の印が立ち、誰でも唱えられる（MP 20【仮】）。
	// ダンジョンの中で入口を覚えていれば、すぐ入口の外へ出る（輪と同じ。仲間も一緒）。唱え手は MP がいちばん多い人【仮】。
	// まだ覚えていない・戦闘中・ダンジョンの外・入口が分からない・MP が足りないときは、理由を入れて false（MP は減らない）。
	bool CastStep(FString& OutMessage);
	// スルー（魔法）を唱える（持ち物の画面で「スルーのまきもの」を選ぶと呼ばれる）。拾うと全体の印が立ち、誰でも唱えられる（MP 30【仮】）。
	// 唱えると 15 秒のあいだ、AEvsThroughWall（決まった壁）の当たりが無くなり、通り抜けられる。扉は開かない（15 秒たつと元の壁に戻る）。
	// 唱え手は MP がいちばん多い人【仮】。まだ覚えていない・戦闘中・MP が足りないときは、理由を入れて false（MP は減らない）。
	// 貫通中にもう一度唱えると、終わりの時刻を唱えた時点から 15 秒後へ数え直す（MP は使う）。
	bool CastThrough(FString& OutMessage);
	// いま壁を貫通できるか（スルーを唱えてから 15 秒のあいだ）。世界の時計で数える。
	bool IsThroughActive() const;
	// 貫通の終わりの世界の時刻（秒）。唱えていなければ 0。試験用に値を直接決めることもできる。
	double GetThroughUntilSec() const { return ThroughUntilSec; }
	void SetThroughUntilSec(double WorldSec) { ThroughUntilSec = WorldSec; }
	// 空を飛んでいる間か。飛んでいる間は、操作と戦闘が止まっている（画面が Flying）。
	bool IsFlying() const { return bFlying; }
	// 記録の儀式（DEC-343(1)）：笛・フライに町を記録したとき、その町の広場を 3 秒見せ、曲を始めから流す。決めるボタンで終わる。
	bool BeginRitual(FName TownId);
	void AdvanceRitual(double DeltaSec);
	void EndRitual();
	bool IsRitualActive() const { return bRitual; }
	// 飛びを ElapsedSec 秒進める（自動では、止まらない時計が毎フレーム呼ぶ。試験からも呼べる）。着いたら飛びを終える。
	void AdvanceFlight(double DeltaSec);
	// いまの飛びの道のり（飛んでいる間だけ意味がある）。
	const EvsTravel::FFlightPlan& GetFlightPlan() const { return FlightPlan; }
	// 登録した町の名前の並び・笛の記録の町の名前（画面に出す）。
	TArray<FString> DescribeFlyTowns() const;
	// せいなるふねの行き先の町の名前の並び（行き先を選んでいる間だけ中身がある）。
	TArray<FString> DescribeShipDestinations() const;
	// 沖の霧がまだ晴れていないか（船の行き先の一覧に添える）。
	bool IsSeaFogged() const;
	// 酒場と、雇い場の傭兵の、雇う窓の文：雇う人の名前・台詞・所持金と、値段の段ごとの行。雇う人がいなければ空。
	void DescribeTavernHire(FString& OutHeader, TArray<FString>& OutRows) const;
	// 時の門をくぐる。門を開く印が立っていなければ、理由を返して何もしない。
	bool UseTimeGate(FName GateId, FString& OutMessage);
	// 位置の決まっている時の門を、世界に出し直す（SpawnServices から呼ぶ）。
	void SpawnTimeGates();
	FString DescribeFluteTown() const;
	// 選びの画面（フライの行き先・消す町）で、選んでいる行を決める。ConfirmGuildMenu から呼ぶ。
	bool ConfirmTownChoice(FString& OutMessage);

	// 行動プログラムを、動いている人物へ反映する（名前が同じものを置き換える）。成り立たなければ何も変えず（動いている人物は元のプログラムのまま）、理由（ブロックの番号つき）を返す。
	bool ApplyBehaviorProgram(const FEvsBehaviorProgram& Program, FString& OutError);
	// 「行動」の欄が引き継いでいる人（「仲間」の欄で選んだ人）に、その人だけのプログラムを作る・やめる（DEC-106・111）。
	// 名簿・編集中のプログラム・動いている人物の 3 つを一緒に変える。反映できなければ全部元のまま。
	bool MakePersonalBehaviorForSelected(FString& OutMessage);
	// 直前の 1 回の編集を取り消し、動いている人物へ反映し直す（DEC-345）。取り消す物が無ければ false。
	bool UndoBehaviorEdit();
	// 選んでいる役割のプログラム 1 つを初めの中身へ戻し、動いている人物へ反映する（DEC-370）。変わらなければ false。
	bool ResetSelectedBehavior();
	bool ClearPersonalBehaviorForSelected(FString& OutMessage);
	// いま会話の窓に出している台詞（全文）と話す人。窓が閉じていれば false。
	bool GetCurrentDialogue(FString& OutSpeaker, FString& OutLine) const;

	// 名簿と装備から能力を計算し直し、ワールドの人物へ反映する。人物がいなければ false。
	bool RefreshMemberStats(int32 PersonId);
	int32 GetProtagonistPersonId() const;
	// 確認用バッチからだけ使える一行の移動。
	UFUNCTION(BlueprintCallable, Category="確認")
	bool MovePartyForChapterPreview(const FVector& GroundLocation);
	// 仲間の行動プログラムの番号。その人だけのものが読めずに捨てられていたら、役割のもの（DEC-369(6)）。
	int32 FindMemberBehaviorIndex(const FEvsPartyMember& Member, const FEvsUnitTypeDef& Type) const;
	// ワールドに出ている仲間の単位ID。いなければ 0。
	int32 FindCompanionUnitId(int32 PersonId) const { const int32* Found = CompanionUnitByPerson.Find(PersonId); return Found ? *Found : 0; }

	// 保存の枠（いまは1つだけ）から読み込み、主人公と人物を出し直す。読めなければ何も変えずに理由を返す。
	// 枠の番号（0〜2 は手で記録する枠、3 は自動の枠。DEC-186）へ記録する・から読み込む。
	bool SaveToSlotIndex(int32 Index, FString& OutMessage);
	bool LoadFromSlotIndex(int32 Index, FString& OutMessage);
	// 読み込んだ位置（足元。cm）を、立てる所に直す（DEC-348(2)）。近く → 笛に記録した町（無ければ始めの町）の順。
	// OutHow は、どう決めたか：kept（そのまま）・snapped（高さだけ）・nearby・town・failed（直せない）。
	FVector ResolveLoadedLocation(const FVector& SavedCm, FString& OutHow) const;
	// 自動の枠へ記録する（宿に泊まった後・クエストを報告した後）。
	bool AutoSave(const TCHAR* Reason);
	// 枠の画面で Enter：記録なら選んだ枠へ記録し、読み込みなら選んだ枠から始める。
	bool ConfirmSaveSlot(FString& OutMessage);
	// マジックギルドの選択で Enter（DEC-190）：いきかえらせる・きろくする（記録の枠の画面へ移る）。
	bool ConfirmGuildMenu(FString& OutMessage);
	// ギルドで、戦闘不能の仲間を名簿の順に、払える人数だけ生き返らせる（DEC-174）。
	bool ReviveAtGuild(FName GuildId, FString& OutMessage);

	FVector GetStartLocation() const { return StartLocation; }
	FVector2D GetScenarioOrigin() const { return ScenarioOrigin; }
	bool IsSceneBuilt() const { return bSceneBuilt; }
	// 最後に敵を出したときの、群れの出どころと群れの数（世界の文書の群れか、仮の場面の群れか）。まだ出していなければ、場面の群れ・0。
	EvsEnemySource::ESource GetEnemySource() const { return EnemySource; }
	int32 GetEnemyGroupCount() const { return EnemyGroupCount; }

private:
	void BuildScene();
	void RegisterBehaviors();
public:
	int32 FindBehaviorIndex(const FString& Name) const;
private:
	void SpawnEnemies();
	void SpawnChests();
	// 仮の場面のダンジョン（scenario_minimal.json の dungeons）を仮の箱で組み立て、輪・ステップの範囲（TravelDungeons）に載せる。
	void SpawnDungeons();
	void SpawnServices();
	// 世界のレベルの町と towns.json を照合し、合う町があれば、場面の施設を町のデータのものに差し替える（どちらを使ったかをログに出す）。
	void ApplyTownFacilities(const class AEvsWorldInfo* LevelInfo);
	void SpawnTalkers();
	// 主人公と、ワールドにいる仲間全員の体力を最大にする。
	void HealAllAllies();
	// いずみ（DEC-229 の (11)）：同行中の全員の体力だけを全快する。MP と毒は変えない。全快した人数を返す。
	int32 HealAlliesAtSpring();
	void HandleBattleStateChanged(bool bInBattle);
	void SetupAutoShot();
	// 【検証用】-EvsMeet か -EvsShotUnits での起動か（敵の見た目を手で確かめる。題名・仲間・記録を省く）。
	static bool IsMeetingForCheck();
	// 【検証用】その種類の敵を、主人公の前へ並べて出す。出した人物の番号を返す。
	TArray<int32> SpawnAheadForCheck(const TArray<FString>& Ids, double AheadCm);
	// 窓のある実行なら題名画面を出す（自動試験・検証用の起動では出さない）。
	void SetupTitleScreen();
	void SpawnBenchArmies(int32 AllyCount, int32 EnemyCount);
	void HandleUnitDied(const struct FEvsUnitDeath& Death);
	// 戦闘の出来事（当たった・被弾・魔法）を音の仕組みへ渡す。
	void HandleCombatEvent(EEvsCombatEvent Event);

	UPROPERTY() TObjectPtr<APlayerStart> PlayerStart;
	UPROPERTY() TArray<TObjectPtr<AEvsChest>> Chests;
	UPROPERTY() TArray<TObjectPtr<class AEvsDungeonActor>> DungeonActors;
	UPROPERTY() TMap<FString, TObjectPtr<class AEvsIceBridge>> IceBridges;	// 「ダンジョンの Id:仕掛けの Id」→ 氷の橋（DEC-484）
	TMap<FString, EvsIceBridge::FState> IceBridgeStates;	// 同じ名前 → いまの様子（保存しない。ダンジョンを出ると谷に戻る）
	UPROPERTY() TArray<TObjectPtr<AEvsServicePoint>> Services;
	UPROPERTY() TArray<TObjectPtr<AEvsPier>> Piers;	// 桟橋の仮の見た目（DEC-487）
	UPROPERTY() TArray<TObjectPtr<AEvsTimeGatePoint>> TimeGates;
	UPROPERTY() TArray<TObjectPtr<AEvsTalker>> Talkers;
	UPROPERTY() TObjectPtr<AEvsRainbowBridge> RainbowBridge;
	UPROPERTY() TObjectPtr<AEvsYuriaTemple> YuriaTemple;
	bool bRainbowPlanted = false;	// 種を使った直後：橋が伸びるところを見せ、台詞を出す（保存しない）
	// 話せる人の基準の位置（m）：町の中心・ダンジョンの部屋・決まった場所（どれも空なら場面の基準）。いまの世界に無ければ false。
	bool FindPlaceBaseM(const FString& Town, const FString& Dungeon, const FString& Spot, FName Place, FVector2D& OutBaseM) const;
	FTimerHandle QuestGoalTimer;
	// 会話の窓（DEC-291）。
	EvsTalkWindow::FState Dialogue;
	FName DialogueTalker;
	TArray<EvsTalkWindow::FLine> DialogueHistory;
	// ぶつかって話した（または話しかけた）相手。一度 BumpRearmCm より離れるまで、ぶつかっても話し始めない。
	FName BumpBlockedTalker;
	void ResetDialogue();
	// イベント（DEC-291）：話せる人のイベントを始め（By は talk・bump・use）、命令を進める。台詞は 1 つずつ会話の窓に出す。
	EvsEvent::FRunner EventRunner;
	bool StartTalkEvent(FName TalkerId, FName By, FString& OutSpeaker, FString& OutLine);
	// bHold なら最初の絵で止めておき、暗転が明けてから流す（章の映像）。
	bool StartCinematic(const FEvsEventCommand& Command, bool bHold = false);
	void EndCinematic();	// 映像を最後の絵まで進めて止め、曲を戻す
	UPROPERTY() TObjectPtr<class ULevelSequencePlayer> CinematicPlayer;
	UPROPERTY() TObjectPtr<class ALevelSequenceActor> CinematicActor;
	// 映像の途中で出す台詞（目印の早い順。DEC-291(7)）。
	struct FCinematicLine
	{
		FFrameTime At;	// 映像の時刻（映像の表示の速さで数える）
		FName Who;
		FString Text;
	};
	TArray<FCinematicLine> CinematicLines;
	int32 NextCinematicLine = 0;
	bool bCinematicHeld = false;	// 最初の絵で止め、暗転が明けるのを待っている
	TArray<EvsTalkWindow::FLine> SceneWindow;	// 章の映像のあとに出す場面の台詞（保存しない）
	void OpenSceneWindow();		// SceneWindow を会話の窓に出す（空なら何もしない）
	bool bChapterCinematicsForTest = false;
	void CastCinematicRoles(const FEvsEventCommand& Command);	// 役に、その場の人を当てはめる
	bool RunCinematic();		// 次の台詞の目印まで（無ければ最後まで）流す。もうその時刻に来ていれば、台詞を出して true
	void ShowCinematicLine();	// 次の台詞を会話の窓に出す
	void ContinueAfterOffer(bool bAccepted);	// 依頼の返事のあと、台本の続きを進める
	void ShowEventLine(FName Who, const FString& Text);
	EvsEvent::FContext MakeEventContext();
	// 試しの場（StartEventTrial）。どれも保存しない。
	bool bTrialSession = false;
	FName TrialTalker;	// 章の間だけの人でも、試しの間はいるものとして出す
	TMap<FString, bool> TrialConditions;	// 試しの印（条件 → 当てはまるか）
	void PrepareTrialState();	// 報告・依頼・品の命令が動くように、試しの印に合わせてクエストと持ち物を用意する
	void ApplyTrialConditions(EvsEvent::FContext& Context);
	// 台本の warp（渡し舟。DEC-321）：イベントが終わって窓が閉じたら、主人公と仲間をこの人のそばへ移す。
	FName PendingWarpTalker;
	void ApplyPendingWarp();
	// 主人公や仲間を置ける所か：入れない水でなく、倒木・大岩の列のそばでも、ダンジョンの壁のマスでもない。
	bool IsFreeForParty(const FVector2D& Cm) const;
	// 一行を BaseCm（cm）のそばの空いた所へ移す（渡し舟・流砂。主人公・先頭の位置・仲間）。Where は記録に出す行き先。
	void WarpPartyNear(const FVector2D& BaseCm, double FallbackGroundCm, const FString& Where);
	void SpawnSpecialTerrain();		// 流砂の円と霧の壁の見た目を出す
	UPROPERTY() TObjectPtr<class AEvsSpecialTerrainActor> SpecialTerrainActor;
	TArray<FBox2D> LavaBoxesM;		// 溶岩のマスの範囲（m）
	TArray<FVector2D> HeatFloorPointsM;	// 試験用：熱だけを受ける床のマスの中心（m）
	TArray<FBox2D> HeatBoxesM;		// 溶岩のそばの熱の範囲（m。溶岩のマスを 1 マス広げた範囲）
	double LavaCarry = 0.0;			// 溶岩の被害の端数
	double HeatCarry = 0.0;			// 熱の被害の端数
	double LavaNoticeCooldown = 0.0;	// 溶岩のお知らせを次に出せるまで（秒）
	double HeatNoticeCooldown = 0.0;	// 熱のお知らせを次に出せるまで（秒）
	bool bHeroOnLava = false;
	bool bHeroInHeat = false;
	FString TerrainWorldId;			// いまの世界の ID（流砂と霧の海の表を引く）
public:
	// 説明書の地形（DEC-327）：溶岩の被害・流砂で運ばれる・霧の海で押し戻す。毎フレーム（主人公の Tick から）。
	void UpdateSpecialTerrain(float DeltaSeconds);
	// 試験用：溶岩の範囲（m）があるか・いま主人公が溶岩の上か。
	int32 GetLavaBoxCount() const { return LavaBoxesM.Num(); }
	bool IsHeroOnLava() const { return bHeroOnLava; }
	bool IsHeroInHeat() const { return bHeroInHeat; }
	const TArray<FBox2D>& GetLavaBoxesM() const { return LavaBoxesM; }
	const TArray<FBox2D>& GetHeatBoxesM() const { return HeatBoxesM; }
	const TArray<FVector2D>& GetHeatFloorPointsM() const { return HeatFloorPointsM; }
	const class AEvsSpecialTerrainActor* GetSpecialTerrainActor() const { return SpecialTerrainActor; }
private:
	// 場面の行のカメラ（DEC-321）。
	TArray<FEvsChapterLineDef> SceneCameraLines;
	FVector2D SceneCameraTownM = FVector2D::ZeroVector;
	int32 SceneCameraLine = INDEX_NONE;
	bool bSceneCameraAway = false;
	TArray<FEvsChapterLineDef> SceneMarkLines;	// 地面の光る線を出す場面の行（DEC-324）
	TArray<FVector2D> SceneMarkPointsM;		// その線の角（世界の m）
	UPROPERTY() TObjectPtr<AActor> SceneMark;	// 描いている線（無ければ null）
	TMap<FName, int32> ChapterFoeUnits;		// 章の敵の ID → 出している単位の番号（DEC-325）
	// いなくなった章の敵の単位の番号 → (敵の ID, いなくなった時刻)。倒れた知らせは同じフレームの後で届くので、
	// その間に出し直さず、古い番号の知らせでも印を立てる。
	TMap<int32, TPair<FName, double>> ChapterFoeLost;
	struct FChapterFoeRun
	{
		int32 Mode = 0;			// GetChapterFoeRefugeMode と同じ
		double CoolUntil = 0.0;	// この時刻までは逃げ場へ走らない（塞がれた・取り戻した後）
		double LastTime = -1.0;
	};
	TMap<FName, FChapterFoeRun> ChapterFoeRuns;
	void HandleDungeonBossDied(int32 UnitId);
	void HandleDungeonFoeDied(int32 UnitId);
	TArray<EvsDungeonFoe::FFoeSpot> DungeonFoeSpots;	// この世界にいる強敵と場所
	TMap<FName, int32> DungeonFoeUnits;			// 強敵の ID → 出している単位の番号
	TMap<int32, TPair<FName, double>> DungeonFoeLost;	// ChapterFoeLost と同じ役目
	TArray<EvsDungeonBoss::FBossSpot> DungeonBossSpots;	// この世界にいるボスと場所
	TMap<FName, int32> DungeonBossUnits;		// ボスの ID → 出している単位の番号
	TMap<FName, int32> DungeonBossForm;			// ボスの ID → 出している姿の番号（0 から）
	TMap<int32, TPair<FName, double>> DungeonBossLost;	// ChapterFoeLost と同じ役目
	TMap<FName, double> DungeonBossNextAt;		// ボスの ID → 次の姿を出してよい時刻
	// この世界にボスとして出す敵の種類か（どの姿でも）。
	bool IsDungeonBossType(FName UnitType) const;
	void UpdateFoeRefuge(const struct FEvsChapterFoeDef& Foe, int32 Unit, const FVector2D& BaseM);
	TSet<FName> ChapterFoePlaceWarned;	// 書いた町・ダンジョンがこの世界に無いと、ログに 1 度書いた敵
	FString EventCameraSpec;			// 会話の台本の camera 命令で決めた地点（DEC-323）
	FString AppliedEventCameraSpec;		// いまカメラを向けている台本の地点
	UPROPERTY() TObjectPtr<ACameraActor> SceneCamera;
	// いま世界に当ててある変化（DEC-321）：変化 → 当てた形（真なら変えた形）。世界に無い変化は入れず、WorldChangeRetryAt を過ぎたら当て直す。
	TMap<FString, bool> AppliedWorldChanges;
	double WorldChangeRetryAt = 0.0;
	FVector StartLocation = FVector::ZeroVector;	// 足元の位置（cm）
	FVector2D ScenarioOrigin = FVector2D::ZeroVector;	// 場面の位置の基準（m）。W1 などのレベルでは基準の町の広場（DEC-143）
	TArray<FEvsWorldEnemyGroup> LevelEnemyGroups;	// 世界のレベルの世界情報にある、世界の文書の敵の群れ（場面を組み立てるときに写す。無ければ空）
	TArray<FEvsWorldChest> LevelChests;	// 世界のレベルの世界情報にある、世界の文書の宝箱（場面を組み立てるときに写す。無ければ空。DEC-289）
	TArray<FEvsWorldDungeon> LevelDungeons;	// 世界の文書のダンジョン（DEC-290）
	TMap<FString, TMap<FString, FIntPoint>> RockAt;	// 世界のダンジョンの Id → 岩の Id → いまのマス（保存しない。出ると始めへ戻る）
	FString PushHoldKey;	// いま押そうとしている岩（ダンジョン:岩）と、続けて向いている確認の回数
	int32 PushHoldCount = 0;
	void RebuildGimmickDungeon(const FEvsWorldDungeon& Dungeon);
	// 氷の橋（DEC-484）。UpdateDungeonGimmicks が使う。
	EvsIceBridge::EEvent UpdateIceBridge(const FEvsWorldDungeon& Dungeon, const FEvsWorldGimmick& Bridge, const FIntPoint& HeroCell);	// 主人公が中にいる間
	bool CloseIceBridges(const FEvsWorldDungeon& Dungeon);	// 主人公が外にいる間：谷に戻し、要るなら人形を箱へ戻す。通れる所が変わったら true
	void PullUnitsOffIceBridge(const FEvsWorldDungeon& Dungeon, const FEvsWorldGimmick& Bridge, const FIntPoint& HeroCell, const FIntPoint& Dir);	// 崩れたとき、取り残された仲間と、橋の上の敵
	void ResetGimmicksForLoadedState();	// 読み込み・はじめから：前の進みで開いた扉と、氷の橋を閉じる
	void ShowIceBridgeScene();
	// 閉じた隠し扉の壁と、調べる点を、いまの開き具合に合わせて置く・消す。壁を置いたマスを返す。
	TArray<FIntPoint> SyncSecretDoors(const FEvsWorldDungeon& Dungeon);
	// スルーが切れたとき、閉じた隠し扉のマスにいた仲間を、隣の歩けるマスへ出す（主人公は AEvsThroughWall が出す）。
	void PushCompanionsOutOfSecrets(const FEvsWorldDungeon& Dungeon);
	TMap<FString, TArray<TWeakObjectPtr<AActor>>> SecretActors;	// 「ダンジョン:隠し扉」→ 壁と、調べる点
	bool bThroughInLayouts = false;	// 仲間・敵へ渡した並びが、スルーの間のもの（隠し扉を通れる）か
	TMap<FString, TSet<FString>> OpenGimmicks;	// 世界のダンジョンの Id → 開いた扉・鍵穴の Id（仕掛け。DEC-310。保存には入れない【仮】）
	TMap<FString, int32> GimmickPlacedIndex;	// 世界のダンジョンの Id → 仲間・敵へ渡した並び（Placed）の番号
	TMap<FString, int32> GimmickActorIndex;	// 世界のダンジョンの Id → DungeonActors の番号
	// 並びと 1 階の床の高さを、人物の表（歩く道）と地面の仕組み（階の高さ）へ渡す。
	void PublishDungeonLayouts();
	// 1 階の床の高さ［cm］（入口のマスの中心の地面）。
	double DungeonBaseZCm(const FEvsDungeonLayout& Layout) const;
	TArray<FEvsDungeonLayout> PlacedLayouts;	// 仲間・敵へ渡している並び（仕掛けが開くたびに作り直す）
	EvsEnemySource::ESource EnemySource = EvsEnemySource::ESource::Scenario;
	int32 EnemyGroupCount = 0;
	TMap<int32, int32> CompanionUnitByPerson;	// 人物ID → 単位ID
	bool bHasStartTown = false;			// 世界のレベルに始めの町がある
	FName StartTownId;
	FVector2D StartTownPlazaM = FVector2D::ZeroVector;	// 始めの町の広場の中心（m。世界の座標）
	TArray<EvsTravel::FTownSite> TravelTowns;	//笛・フライの行き先と、保管所の町を決めるのに使う町の円（m）
	TArray<EvsTravel::FDungeonSite> TravelDungeons;	// ダンジョンの円（m）。輪・ステップが使える場所の種類を決める
	FName SealDungeonId;	// 封印の間のダンジョン（ラゴン神殿。FDungeonSite::Id と同じ名前）
	FVector2D SealCenterM = FVector2D::ZeroVector;	// 封印の中心（m。封印の間の中心）
	bool bSealRoomKnown = false;	// 封印の間が分かっている（ラゴン神殿の無い世界では偽のまま。影は出ない）
	TArray<int32> SealShadowUnits;	// いま出している封印の影の単位（空なら出していない。保存しない）
	// 封印の祈り（保存しない。読み込むと祈りをやめた状態になる）。時間は祈りの時計 SealClockSec（始めると 0 から、DeltaSeconds の合計）で数える。
	bool bSealPraying = false;
	double SealClockSec = 0.0;
	double SealProgressSec = 0.0;	// 祈りの進み（秒）。攻撃を受けた間は進まない
	double SealPauseUntil = 0.0;	// この時刻（祈りの時計）まで進みが止まる
	float SealLastHeroHp = 0.f;	// 前のフレームの主人公の体力（減ったかを見る）
	bool bSealBanterShown = false;	// 掛け合いを 2 行とも出した
	double SealBanterSecondAt = -1.0;	// 2 行目を出す時刻（祈りの時計。負なら 1 行目がまだ）
	int32 SealStrikeCountAtStart = 0;	// 祈りを始めたときの UEvsUnitSubsystem::ChargeFireCount
	FName MountainScenePending;	// 割れたあとの台詞を出す順番待ちの山（mountain_breaks.json の ID。保存しない）
	void UpdateMountainScene();
	FName MountainAskId;	// 崩すかを聞いている山（同じ ID。窓を開いている間だけ意味がある）
	bool ConfirmMountainAsk(FString& OutMessage);
	bool bSealScenePending = false;	// 封じたあとの場面を出す順番待ち（戦闘が終わるまで待つ。保存しない）
	// 封じたあとの場面（3 行）を会話の窓に出す。
	void ShowSealScene();
	// 祈りを終えて、影を消し、印 story.ragon_sealed を立てる（祈りの状態は消す）。封じたあとの場面は戦闘が終わってから出す（DEC-365 (7)）。
	void FinishSealPrayer();
	EvsTravel::FEntranceWatch EntranceWatch;
	// 口から入る動きをしてよい時か（飛んでいる・儀式・戦闘・会話・台本の間は入れない）。
	bool CanUseDungeonMouth() const;
	// 主人公と同行中の仲間を、口から入ったダンジョンの中へ移す。
	void EnterDungeonFromExit(const EvsTravel::FDungeonSite& Site);
	bool bMouthLastKnown = false;	// 直前の確かめの位置を知っているか（読み込んだ直後は知らない。保存しない）
	FVector2D MouthLastM = FVector2D::ZeroVector;	// 直前の確かめの、先頭の人の位置（m）
	// 入口の外（足元の位置 cm の水平座標）へ、主人公と同行中の仲間を移す（地面の高さへ。入口の記憶は消す）。
	bool ReturnToEntrance(const FVector2D& EntranceCm);
	// 仲間の単位ID → 主人公の足元との高さの差、を FlightCompanionZOffsetCm へ控える（Start は主人公の足元）。
	void CaptureCompanionZOffsets(const FVector& Start);
	// 空を飛ぶ（DEC-211）：道のりを作り、画面を「飛んでいる」にして（操作と戦闘を止める）、止まらない時計で進める。町が TravelTowns に無ければ false。
	bool BeginFlight(FName TownId);
	// 風の笛・フライの飛び先を、町の位置（m）で指定する（テスト用のミニマップも使う）。
	bool BeginFlightAt(const FVector2D& CenterM);
	// フライを唱える前の確かめ（同行中・覚えている・場所・MP）。唱えられれば、フライの定義・唱える人の単位 ID・いまの MP を返す。
	bool PrepareFly(int32 CasterPersonId, FString& OutMessage, const FEvsSpellDef*& OutSpell, int32& OutUnitId, float& OutMp) const;
	// 【仮】唱える人：同行中でフライを唱えられる人のうち、MP がいちばん多い人（同じなら名簿の先）。いなければ 0 と理由。
	int32 PickFlyCaster(FString& OutError) const;
	void EndFlight();
	// 飛んでいる間の位置を、主人公と同行中の仲間へ写す。
	void ApplyFlightPosition(const FVector& FeetCm);
	bool bFlying = false;
	bool bRitual = false;
	double RitualElapsedSec = 0.0;
	class ACameraActor* EnsureSceneCamera();
	EvsTravel::FFlightPlan FlightPlan;
	double FlightElapsedSec = 0.0;
	FTSTicker::FDelegateHandle FlightTicker;
	// 曲の場面（町・題名・ゲームオーバー）を、いまの画面と主人公の場所から音の仕組みへ知らせる（読むだけ。画面の処理は変えない）。
	// 題名の間はゲームの時間が止まるので、止まらない時計（FTSTicker）で見る。
	void UpdateAudioScene() const;
	FTSTicker::FDelegateHandle AudioSceneTicker;
	TMap<int32, double> FlightCompanionZOffsetCm;	// 仲間の単位ID → 主人公の足元との高さの差（飛ぶ前）
	FName ShipFromPier;					// せいなるふねの行き先を選んでいる間の、乗る桟橋の施設
	TArray<FEvsServiceDef> FindShipDestinations(FName FromPier) const;	// その桟橋から行ける桟橋（印の立っていない所は除く）
	bool ConfirmShipChoice(FString& OutMessage);
	FName TavernService;				// 雇う窓（酒場・雇い場の傭兵）を開いている間の、施設と雇う人
	int32 TavernPerson = 0;
	bool OpenHireWindow(const FEvsServiceDef& Def, int32 PersonId, FString& OutMessage);
	bool ConfirmTavernHire(FString& OutMessage);
	// 雇い場と酒場の、雇う処理。雇えなければ何も変えず、理由を入れて false。
	bool HireMercenary(const FEvsServiceDef& Def, int32 PersonId, int32 Tier, FString& OutMessage);
	// 時の門の位置（世界の m）。門の at か町が無ければ false。
	bool GetTimeGatePositionM(const struct FEvsTimeGateDef& Gate, FVector2D& OutM) const;
	int32 PendingFlyCasterPerson = 0;	// フライの行き先を選んでいる間の、唱える人
	double LeaderSeaDistanceM() const;
	FName SeaQuietItem;					// 効いている笛の品（無ければ None）
	double SeaQuietUntil = 0.0;			// 笛の効き目の終わりの世界の時刻（秒）。保存しない【仮】
	double ThroughUntilSec = 0.0;		// スルーで壁を貫通できる終わりの世界の時刻（秒）。保存しない（15 秒だけの効き目）
	FName PendingFlyRegisterTown;		// 「どの町を消すか」を選んでいる間の、新しく登録する町
	bool bSceneBuilt = false;
};
