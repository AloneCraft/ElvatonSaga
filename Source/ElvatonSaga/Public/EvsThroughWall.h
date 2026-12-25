#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EvsGameFramework.h"
#include "EvsThroughWall.generated.h"

class UStaticMeshComponent;

// スルー（魔法。利用者の決定 2026-12-22）で通り抜けられる、決まった壁。
// ふだんは見えて、当たりもある（通れない）。スルーを唱えてから 15 秒のあいだは、当たりが無くなり、見た目も隠れて通り抜けられる。
// 扉は開かない（15 秒たつと元の壁に戻る）。通れる 15 秒は AEvsGameMode::IsThroughActive が数える。
// 置き方（古い墓所の宝の部屋の前など）は、ダンジョンを作るときに決める。いまは試験と仮の置き方だけ。
UCLASS()
class ELVATONSAGA_API AEvsThroughWall : public AActor
{
	GENERATED_BODY()
public:
	AEvsThroughWall();

	// 壁の大きさ（cm。半分の長さ）。ふだんの形は箱。
	void SetHalfExtentCm(const FVector& HalfExtentCm);
	// 見た目の色（隠し扉は、まわりの壁と同じ色にする）。
	void SetColor(const FLinearColor& Color);

	// いま通り抜けられる状態か（当たりが無い）。
	bool IsPassing() const { return bPassing; }
	// スルーが効いている間か、ゲームモードに問い合わせて、状態を合わせる（毎フレーム呼ばれる。試験からも呼べる）。
	void RefreshPassing();

	virtual void Tick(float DeltaSeconds) override;

private:
	void ApplyPassing(bool bPass);
	// 効き目が切れたとき壁の中にいた主人公を、いちばん近い、ぶつからない側へ出す（DEC-378）。
	void PushOutPlayer();

	UPROPERTY() TObjectPtr<UStaticMeshComponent> Mesh;
	bool bPassing = false;
};

// 隠し扉を調べる点。壁の手前に置く。見た目も名前も出さない（隠し扉だと分からないように）。
UCLASS()
class ELVATONSAGA_API AEvsSecretDoorPoint : public AActor, public IEvsInteractable
{
	GENERATED_BODY()
public:
	AEvsSecretDoorPoint();
	void Setup(const FString& InDungeonId, const FString& InGimmickId) { DungeonId = InDungeonId; GimmickId = InGimmickId; }
	virtual bool Interact(AEvsPlayerCharacter* By, FString& OutMessage) override;

private:
	FString DungeonId;
	FString GimmickId;
};
