#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "EvsClothTool.generated.h"

class USkeletalMesh;

/** マントの布の決め方。長さは cm（モデルのもとの大きさ）。 */
USTRUCT(BlueprintType)
struct FEvsCapeSettings
{
	GENERATED_BODY()

	/** 上の端から、体に固定しておく長さ。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Evs|Cloth")
	float FixedLength = 14.f;

	/** 固定した所から 1cm 下がるごとに、動ける距離を何 cm 増やすか。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Evs|Cloth")
	float Slope = 0.6f;

	/** 動ける距離の上限。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Evs|Cloth")
	float MaxDistance = 70.f;

	/** もとの形より体の側へ入れる深さ。これより内へは入らない。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Evs|Cloth")
	float BackstopDistance = 2.f;

	/** 内へ入れないための球の半径。0 なら使わない。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Evs|Cloth")
	float BackstopRadius = 60.f;

	/** 体の表面へ敷く当たりの球の半径と間隔。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Evs|Cloth")
	float BodyRadius = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Evs|Cloth")
	float BodySpacing = 10.f;

	/** 布の計算の設定（ChaosClothConfig・ChaosClothSharedSimConfig の数値）を名前で書き換える。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Evs|Cloth")
	TMap<FName, float> Config;
};

/** 骨付きモデルの 1 つの材質の部分を、Chaos Cloth の布にする。取り込みの台本（Tools/MonsterForge）から呼ぶ。 */
UCLASS()
class EVSWORLDEDITOR_API UEvsClothTool : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Slot の名前の部分を布にする。上の端は体に固定し、下へ行くほど自由に動く。戻り値は空なら成功、それ以外は理由。 */
	UFUNCTION(BlueprintCallable, Category = "Evs|Cloth")
	static FString SetupCape(USkeletalMesh* Mesh, FName Slot, const FEvsCapeSettings& Settings);
};
