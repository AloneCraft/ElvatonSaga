#pragma once

#include "CoreMinimal.h"
#include "EvsGameFramework.h"
#include "EvsTimeGate.h"
#include "EvsTimeGateActor.generated.h"

class UInstancedStaticMeshComponent;

// 時の門（手引き 24・41。DEC-460）。調べると、対になった町の門へ一行全員が移る（AEvsGameMode::UseTimeGate）。
// 高さ 5m・幅 4m の石の輪。閉じている間は石の板、開くと光の膜。
// 【暫定】形はエンジンの基本の箱。本物の美術ができたら置き換える。
UCLASS()
class ELVATONSAGA_API AEvsTimeGate : public AActor, public IEvsInteractable
{
	GENERATED_BODY()
public:
	AEvsTimeGate();

	void Setup(const FEvsTimeGateDef& InDef);
	virtual bool Interact(AEvsPlayerCharacter* By, FString& OutMessage) override;
	virtual FString GetLabel() const override;
	// 開いた形・閉じた形にする。
	void SetOpen(bool bInOpen);
	bool IsOpen() const { return bOpen; }
	FName GetGateId() const { return Def.Id; }

private:
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Ring;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Slab;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Film;
	FEvsTimeGateDef Def;
	bool bOpen = false;
};
