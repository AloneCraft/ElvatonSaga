#include "EvsPier.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EvsWorldActors.h"

EvsPierShape::FShape EvsPierShape::Make(double WaterM, TFunctionRef<double(double AlongM)> GroundM)
{
	FShape Shape;
	double Level = GroundM(0.0);
	for (double Along = 1.5; Along <= SearchM; Along += StepM)
	{
		const double Ground = GroundM(Along);
		if (Ground < WaterM + 0.3)
		{
			Shape.bReachesWater = true;
			Shape.ShoreM = Along;
			break;
		}
		Level = FMath::Min(Level, Ground);	// 下りるだけ（小さなでこぼこで上り直さない）
		Shape.Steps.Add(FVector(Along, 0.0, Level + 0.08));
	}
	if (!Shape.bReachesWater)
	{
		return FShape();
	}
	const double DeckZ = WaterM + 0.7;
	for (double Along = 0.0; Along < DeckM; Along += 0.5)
	{
		Shape.Planks.Add(FVector(Shape.ShoreM + Along, 0.0, DeckZ));
	}
	for (const double Along : { 1.0, 4.0, 7.0 })
	{
		for (const double Side : { -0.5, 0.5 })
		{
			Shape.Posts.Add(FVector(Shape.ShoreM + Along, Side * WidthM, DeckZ + 0.6));
		}
	}
	Shape.Boat = FVector(Shape.ShoreM + 5.0, WidthM * 0.5 + 1.2, WaterM - 0.15);
	return Shape;
}

AEvsPier::AEvsPier()
{
	PrimaryActorTick.bCanEverTick = false;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);
	Stone = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Stone"));
	Wood = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Wood"));
	for (UInstancedStaticMeshComponent* Part : { Stone.Get(), Wood.Get() })
	{
		Part->SetupAttachment(Root);
		Part->SetMobility(EComponentMobility::Movable);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void AEvsPier::Setup(const FEvsServiceDef& Def, const FVector2D& PlaceM, TFunctionRef<double(double XCm, double YCm)> GroundZ)
{
	Stone->ClearInstances();
	Wood->ClearInstances();
	const double Yaw = FMath::DegreesToRadians(Def.Pier.YawDeg);
	const FVector2D Toward(FMath::Cos(Yaw), FMath::Sin(Yaw));
	const EvsPierShape::FShape Shape = EvsPierShape::Make(Def.Pier.WaterM, [&](double AlongM)
	{
		const FVector2D P = (PlaceM + Toward * AlongM) * 100.0;
		return GroundZ(P.X, P.Y) / 100.0;
	});
	bHasShape = Shape.bReachesWater;
	if (!bHasShape)
	{
		UE_LOG(LogEvsGame, Warning, TEXT("桟橋 %s：水ぎわが %.0fm 以内に無いので、仮の石段と板を出しません（乗ることはできます）"), *Def.Name, EvsPierShape::SearchM);
		return;
	}
	// 高さは世界の値で並べるので、アクターは高さ 0 に置く。
	SetActorLocationAndRotation(FVector(PlaceM.X * 100.0, PlaceM.Y * 100.0, 0.0), FRotator(0.0, Def.Pier.YawDeg, 0.0));
	if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		Stone->SetStaticMesh(Cube);
		Wood->SetStaticMesh(Cube);
	}
	if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, FLinearColor(0.30f, 0.29f, 0.27f)))
	{
		Stone->SetMaterial(0, Material);
	}
	if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, FLinearColor(0.22f, 0.13f, 0.06f)))
	{
		Wood->SetMaterial(0, Material);
	}
	// 上の面の中心と大きさ（m）から箱を 1 つ足す。元の箱は一辺 1m で、中心が原点。
	const auto AddBox = [](UInstancedStaticMeshComponent* Part, const FVector& TopM, const FVector& SizeM)
	{
		Part->AddInstance(FTransform(FRotator::ZeroRotator, (TopM - FVector(0.0, 0.0, SizeM.Z * 0.5)) * 100.0, SizeM));
	};
	for (const FVector& Step : Shape.Steps)
	{
		AddBox(Stone, Step, FVector(EvsPierShape::StepM + 0.02, EvsPierShape::WidthM, 0.8));	// 厚くして、急な岸でも段の間を空けない
	}
	for (const FVector& Plank : Shape.Planks)
	{
		AddBox(Wood, Plank, FVector(0.46, EvsPierShape::WidthM, 0.08));
	}
	for (const FVector& Post : Shape.Posts)
	{
		AddBox(Wood, Post, FVector(0.22, 0.22, 4.0));
	}
	// 舟：底・両脇・前と後ろの板。
	const FVector Boat = Shape.Boat;
	AddBox(Wood, Boat + FVector(0.0, 0.0, 0.12), FVector(4.0, 1.4, 0.12));
	for (const double Side : { -1.0, 1.0 })
	{
		AddBox(Wood, Boat + FVector(0.0, Side * 0.7, 0.70), FVector(4.0, 0.1, 0.64));
		AddBox(Wood, Boat + FVector(Side * 2.0, 0.0, 0.80), FVector(0.1, 1.5, 0.74));
	}
	UE_LOG(LogEvsGame, Display, TEXT("桟橋 %s：仮の石段 %d 段と板を出しました（本物の美術はまだ）"), *Def.Name, Shape.Steps.Num());
}
