#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EvsMassTypes.h"
#include "EvsUnitVisualizer.generated.h"

class UInstancedStaticMeshComponent;
class USkeletalMeshComponent;
class USkeletalMesh;
class UAnimSequence;
class UNiagaraComponent;
class UNiagaraSystem;

// 専用のモデル 1 種類分の素材（DEC-391）。Asset は USkeletalMesh か UNiagaraSystem。読めなければ空。
USTRUCT()
struct FEvsCreatureModel
{
	GENERATED_BODY()

	UPROPERTY() TObjectPtr<UObject> Asset;
	UPROPERTY() TObjectPtr<UAnimSequence> Idle;
	UPROPERTY() TObjectPtr<UAnimSequence> Walk;
	UPROPERTY() TObjectPtr<UAnimSequence> Attack;
	UPROPERTY() TObjectPtr<UAnimSequence> Hurt;	// 食らい。無いモデルもある
	UPROPERTY() TObjectPtr<UAnimSequence> Death;
	UPROPERTY() TObjectPtr<UAnimSequence> Beam;	// 荷電粒子砲（溜め・照射・戻り。エレメンタルだけ。DEC-421）
	UPROPERTY() TObjectPtr<UNiagaraSystem> Effect;	// 骨付きモデルの体に付ける炎や煙（フレイアの髪など）。無いモデルが多い
};

// 専用のモデルで描いている 1 体（DEC-391）。
USTRUCT()
struct FEvsCreatureBody
{
	GENERATED_BODY()

	UPROPERTY() TObjectPtr<USceneComponent> Component;	// USkeletalMeshComponent か UNiagaraComponent
	UPROPERTY() TObjectPtr<UNiagaraComponent> Effect;	// 炎や煙。イドでは Component と同じ物、フレイアでは体に付けた物
	UPROPERTY() TObjectPtr<UAnimSequence> Playing;
	int32 TypeIndex = INDEX_NONE;
	double SeenAttackTime = -1.0;	// 最後に見た、攻撃を出した時刻
	double AttackStart = -1000.0;	// 攻撃の動きを始めた時刻
	double SeenHurtTime = -1.0;		// 最後に見た、攻撃を受けた時刻
	double HurtStart = -1000.0;		// 食らいの動きを始めた時刻
	double PlayedStart = -1000.0;	// いま流している 1 回きりの動き（攻撃・食らい）の始まり
	double DiedAt = 0.0;
	double GoneAt = 0.0;			// 片付ける時刻。0 より大きければ、もう倒れている
};

namespace EvsVisual
{
	// 骨付きモデルの場所から、動きの場所を決める（…/Meshes/SK_名前 → …/Animations/AS_名前_動き）。形が違えば空。
	EVSMASS_API FString CreatureClipPath(const FString& ModelPath, const TCHAR* Clip);
	// 体に付ける Niagara の場所（…/Meshes/SK_名前 → …/NS_名前）。形が違えば空。
	EVSMASS_API FString CreatureEffectPath(const FString& ModelPath);
}

// 【暫定】主人公に近い人物（陣営ごとに MaxBodiesPerTeam 人）を、マネキン（仲間＝Manny、敵＝Quinn）で描き、足元に陣営の色の円盤（仲間＝青、敵＝赤）を置く。
// それより遠い人物は陣営の色の柱で描く（距離での表示の切り替え。仕様書 16.08。DEC-132・133）。
// 色だけに頼らないよう、陣営は形でも分ける（味方＝円柱・敵＝立方体）。頭上の状態の印も、状態ごとに形を変える（EvsStatusMark::ShapeOf）。
// 移動速度に応じて待機・歩行・走行を流す。マネキンを読めなければ、全員を陣営の色の円柱で描く。
// 正式には、人物のモデルとアニメーション、距離に応じた表示の切り替えを使う（仕様書 16.02、16.08）。
// 置き換える条件：人物のモデルが決まり、戦闘を作り込む段階に入るとき。
UCLASS(NotPlaceable, Transient)
class EVSMASS_API AEvsUnitVisualizer : public AActor
{
	GENERATED_BODY()

public:
	AEvsUnitVisualizer();

	// 足元の位置・向きと、移動処理が確定した水平速度の一覧を渡す。
	void SetInstances(EEvsTeam Team, const TArray<FEvsUnitVisualSample>& Samples);

	int32 GetInstanceCount(EEvsTeam Team) const;
	// よけている人の足元（DEC-213）。SetInstances の前に渡す。同じ位置の部品が、よける動きを少しの間流す。
	void SetDodgeLocations(const TArray<FVector>& Locations) { DodgeLocations = Locations; }
	// 見た目が決めてある種類の人物を、種類ごとの形・色・大きさで描く（DEC-178）。この呼び出しに無い種類は消す。
	// 専用のモデルを持つ種類は、1 体ずつモデルで描く（DEC-391）。DiedUnitIds は、このフレームに倒れた人物。
	void SetTypedInstances(const TMap<int32, TArray<FEvsTypedVisualSample>>& SamplesByType, const TMap<int32, struct FEvsTypeVisual>& Visuals, const TSet<int32>& DiedUnitIds);
	int32 GetCreatureCount(int32 TypeIndex, bool bFallen = false) const;	// bFallen：倒れて消えるまでの間の数
	const FEvsCreatureBody* FindCreature(int32 UnitId) const;
	virtual void Tick(float DeltaSeconds) override;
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
	UPROPERTY() TMap<int32, FEvsCreatureModel> CreatureModels;	// 種類の番号 → 素材
	UPROPERTY() TMap<int32, FEvsCreatureBody> Creatures;		// 人物の番号 → 描いている部品
	UPROPERTY() TMap<EEvsStatusKind, TObjectPtr<UInstancedStaticMeshComponent>> StatusMeshes;	// 状態ごとの印（DEC-226）
	static constexpr double StatusMarkScale = 0.2;	// 印の大きさ（直径 20cm の球）
	UPROPERTY() TArray<TObjectPtr<USkeletalMeshComponent>> AllyBodies;
	UPROPERTY() TArray<TObjectPtr<USkeletalMeshComponent>> EnemyBodies;
	UPROPERTY() TObjectPtr<USkeletalMesh> AllyModel;
	UPROPERTY() TObjectPtr<USkeletalMesh> EnemyModel;
	UPROPERTY() TObjectPtr<UAnimSequence> IdleAnim;
	UPROPERTY() TObjectPtr<UAnimSequence> WalkAnim;
	UPROPERTY() TObjectPtr<UAnimSequence> JogAnim;
	UPROPERTY() TObjectPtr<UAnimSequence> DodgeAnim;	// よける動き（DEC-213）
	TArray<FVector> DodgeLocations;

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

	const FEvsCreatureModel& FindCreatureModel(int32 TypeIndex, const struct FEvsTypeVisual& Visual);
	void SetCreatures(const TMap<int32, TArray<FEvsTypedVisualSample>>& SamplesByType, const TMap<int32, struct FEvsTypeVisual>& Visuals, const TSet<int32>& DiedUnitIds);
	// 近い人物の番号（Samples の添字）にマネキンを当てる。
	void UpdateBodies(EEvsTeam Team, const TArray<FEvsUnitVisualSample>& Samples, const TArray<int32>& Nearest);

public:
	static constexpr int32 MaxBodiesPerTeam = 48;
};
