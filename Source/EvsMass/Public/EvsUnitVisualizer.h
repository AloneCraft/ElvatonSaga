#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EvsMassTypes.h"
#include "EvsUnitVisualizer.generated.h"

class UInstancedStaticMeshComponent;

// 【暫定】人物を、陣営ごとの色の円柱でまとめて描く（仲間＝青、敵＝赤）。
// 正式には、人物のモデルとアニメーション、距離に応じた表示の切り替えを使う（仕様書 16.02、16.08）。
// 置き換える条件：人物のモデルが決まり、戦闘を作り込む段階に入るとき。
UCLASS(NotPlaceable, Transient)
class EVSMASS_API AEvsUnitVisualizer : public AActor
{
	GENERATED_BODY()

public:
	AEvsUnitVisualizer();

	// 足元の位置と向きの一覧を渡す。数が変われば作り直し、同じなら位置だけ更新する。
	void SetInstances(EEvsTeam Team, const TArray<FTransform>& FeetTransforms);

	int32 GetInstanceCount(EEvsTeam Team) const;

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> AllyMesh;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> EnemyMesh;

	TArray<FTransform> Scratch;
};
