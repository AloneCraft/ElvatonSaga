#include "EvsUnitVisualizer.h"
#include "EvsWorldActors.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	// 円柱（直径 100cm・高さ 100cm、中心が原点）を、人の大きさ（直径 80cm・高さ 180cm）にする。
	const FVector BodyScale(0.8, 0.8, 1.8);
	const double BodyHalfHeightCm = 90.0;
}

AEvsUnitVisualizer::AEvsUnitVisualizer()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	auto MakeMesh = [this](const TCHAR* Name)
	{
		UInstancedStaticMeshComponent* Mesh = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		Mesh->SetupAttachment(GetRootComponent());
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCanEverAffectNavigation(false);
		Mesh->SetMobility(EComponentMobility::Movable);
		return Mesh;
	};
	AllyMesh = MakeMesh(TEXT("AllyMesh"));
	EnemyMesh = MakeMesh(TEXT("EnemyMesh"));
}

void AEvsUnitVisualizer::BeginPlay()
{
	Super::BeginPlay();
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (!Cylinder)
	{
		UE_LOG(LogEvsMass, Warning, TEXT("人物の仮の形（円柱）を読めません。人物は表示されません"));
		return;
	}
	AllyMesh->SetStaticMesh(Cylinder);
	EnemyMesh->SetStaticMesh(Cylinder);
	if (UMaterialInstanceDynamic* Blue = EvsVisual::MakeColorMaterial(this, FLinearColor(0.10f, 0.35f, 0.95f)))
	{
		AllyMesh->SetMaterial(0, Blue);
	}
	if (UMaterialInstanceDynamic* Red = EvsVisual::MakeColorMaterial(this, FLinearColor(0.90f, 0.12f, 0.10f)))
	{
		EnemyMesh->SetMaterial(0, Red);
	}
}

void AEvsUnitVisualizer::SetInstances(EEvsTeam Team, const TArray<FTransform>& FeetTransforms)
{
	UInstancedStaticMeshComponent* Mesh = (Team == EEvsTeam::Ally) ? AllyMesh : EnemyMesh;
	if (!Mesh)
	{
		return;
	}
	Scratch.Reset(FeetTransforms.Num());
	for (const FTransform& Feet : FeetTransforms)
	{
		FTransform Body(Feet.GetRotation(), Feet.GetLocation() + FVector(0.0, 0.0, BodyHalfHeightCm), BodyScale);
		Scratch.Add(Body);
	}
	if (Mesh->GetInstanceCount() != Scratch.Num())
	{
		Mesh->ClearInstances();
		if (Scratch.Num() > 0)
		{
			Mesh->AddInstances(Scratch, false, true);
		}
	}
	else if (Scratch.Num() > 0)
	{
		Mesh->BatchUpdateInstancesTransforms(0, Scratch, true, true, false);
	}
}

int32 AEvsUnitVisualizer::GetInstanceCount(EEvsTeam Team) const
{
	const UInstancedStaticMeshComponent* Mesh = (Team == EEvsTeam::Ally) ? AllyMesh : EnemyMesh;
	return Mesh ? Mesh->GetInstanceCount() : 0;
}
