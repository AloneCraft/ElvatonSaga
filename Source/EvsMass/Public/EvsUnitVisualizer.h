#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EvsMassTypes.h"
#include "EvsUnitVisualizer.generated.h"

class UInstancedStaticMeshComponent;
class USkeletalMeshComponent;
class USkeletalMesh;
class UAnimSequence;

// 【暫定】主人公に近い人物（陣営ごとに MaxBodiesPerTeam 人）を、マネキン（仲間＝Manny、敵＝Quinn）で描き、足元に陣営の色の円盤（仲間＝青、敵＝赤）を置く。
// それより遠い人物は陣営の色の柱で描く（距離での表示の切り替え。仕様書 16.08。DEC-132・133）。
// 色だけに頼らないよう、陣営は形でも分ける（味方＝円柱・敵＝立方体）。頭上の状態の印も、状態ごとに形を変える（EvsStatusMark::ShapeOf）。
// 動いていれば歩く、止まっていれば立つアニメーション。マネキンを読めなければ、全員を陣営の色の円柱で描く。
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
	// よけている人の足元（DEC-213）。SetInstances の前に渡す。同じ位置の部品が、よける動きを少しの間流す。
	void SetDodgeLocations(const TArray<FVector>& Locations) { DodgeLocations = Locations; }
	// 見た目が決めてある種類の人物を、種類ごとの形・色・大きさで描く（DEC-178）。この呼び出しに無い種類は消す。
	void SetTypedInstances(const TMap<int32, TArray<FTransform>>& FeetByType, const TMap<int32, struct FEvsTypeVisual>& Visuals);
	// 飛んでいる弾を描く（DEC-197）：矢は細い棒、魔法の玉は橙の玉。【仮】形は正式な見た目が決まるまで。
	void SetProjectiles(const TArray<struct FEvsProjectile>& Projectiles);
	int32 GetProjectileInstanceCount() const;
	int32 GetTypedInstanceCount(int32 TypeIndex) const;
	// 頭上の状態の印を描く（DEC-226）：色ごとの小さな球を 1 つの ISM にまとめる。この呼び出しに無い色は消す。
	void SetStatusMarks(const TArray<FEvsStatusMark>& Marks);
	int32 GetStatusMarkInstanceCount() const;

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> AllyMesh;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> EnemyMesh;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> ArrowMesh;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> OrbMesh;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> WaterOrbMesh;	// 水の属性の魔法の玉（青。DEC-229 の (8)）
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> EyeShotMesh;	// デスアイの分裂した目の弾（白い小さな玉【仮】）
	UPROPERTY() TMap<int32, TObjectPtr<UInstancedStaticMeshComponent>> TypeMeshes;
	UPROPERTY() TMap<EEvsStatusKind, TObjectPtr<UInstancedStaticMeshComponent>> StatusMeshes;	// 状態ごとの印（DEC-226）
	static constexpr double StatusMarkScale = 0.2;	// 印の大きさ（直径 20cm の球）
	UPROPERTY() TArray<TObjectPtr<USkeletalMeshComponent>> AllyBodies;
	UPROPERTY() TArray<TObjectPtr<USkeletalMeshComponent>> EnemyBodies;
	UPROPERTY() TObjectPtr<USkeletalMesh> AllyModel;
	UPROPERTY() TObjectPtr<USkeletalMesh> EnemyModel;
	UPROPERTY() TObjectPtr<UAnimSequence> IdleAnim;
	UPROPERTY() TObjectPtr<UAnimSequence> WalkAnim;
	UPROPERTY() TObjectPtr<UAnimSequence> DodgeAnim;	// よける動き（DEC-213）
	TArray<FVector> DodgeLocations;

	// 前回の足元の位置と、いま流しているアニメーション（歩くなら true）。並びは SetInstances に渡した順。
	TArray<FVector> AllyLast, EnemyLast;
	TArray<bool> AllyWalking, EnemyWalking;
	TArray<double> AllyDodgeUntil, EnemyDodgeUntil;	// 部品ごとの、よける動きを流し終える時刻（負なら流していない）
	// 診断（進捗管理 U16）：PlayAnimation の直後に、再生位置が 0 に戻っているかを次の更新で確かめるための印。
	struct FPlayNote
	{
		bool bPending = false;
		FName AssetName;
		FName PreviousAssetName;
		bool bParallelAtCall = false;
		uint64 Frame = 0;
	};
	TArray<FPlayNote> AllyNotes, EnemyNotes;
	TArray<FTransform> Scratch;

	// 近い人物の番号（FeetTransforms の添字）にマネキンを当てる。
	void UpdateBodies(EEvsTeam Team, const TArray<FTransform>& FeetTransforms, const TArray<int32>& Nearest);

public:
	static constexpr int32 MaxBodiesPerTeam = 48;
};
