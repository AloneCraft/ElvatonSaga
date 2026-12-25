#include "EvsSpecialTerrainActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EvsWorldActors.h"

AEvsSpecialTerrainActor::AEvsSpecialTerrainActor()
{
	PrimaryActorTick.bCanEverTick = false;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Sands = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Sands"));
	Sands->SetupAttachment(Root);
	Sands->SetMobility(EComponentMobility::Movable);
	Sands->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Sands->SetCanEverAffectNavigation(false);
	Fogs = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Fogs"));
	Fogs->SetupAttachment(Root);
	Fogs->SetMobility(EComponentMobility::Movable);
	Fogs->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Fogs->SetCanEverAffectNavigation(false);
	Fogs->CastShadow = false;
	Lights = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Lights"));
	Lights->SetupAttachment(Root);
	Lights->SetMobility(EComponentMobility::Movable);
	Lights->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Lights->SetCanEverAffectNavigation(false);
	Lights->CastShadow = false;
	IslandFogs = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("IslandFogs"));
	IslandFogs->SetupAttachment(Root);
	IslandFogs->SetMobility(EComponentMobility::Movable);
	IslandFogs->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	IslandFogs->SetCanEverAffectNavigation(false);
	IslandFogs->CastShadow = false;
}

void AEvsSpecialTerrainActor::AddQuicksand(const FVector2D& CenterM, double RadiusM, double GroundCm)
{
	if (!Sands->GetStaticMesh())
	{
		Sands->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
		if (UMaterialInstanceDynamic* Color = EvsVisual::MakeColorMaterial(this, FLinearColor(0.42f, 0.30f, 0.16f)))
		{
			Sands->SetMaterial(0, Color);	// 周りの砂より濃い、渦を巻く砂の色【仮】
		}
	}
	// 円柱の基本の形は直径 100cm・高さ 100cm。
	const double Scale = RadiusM * 2.0;
	Sands->AddInstance(FTransform(FRotator::ZeroRotator, FVector(CenterM.X * 100.0, CenterM.Y * 100.0, GroundCm + 4.0), FVector(Scale, Scale, 0.06)), true);
}

void AEvsSpecialTerrainActor::AddFogSegment(const FVector2D& CenterM, bool bAlongX, double LengthM, double BottomCm)
{
	AddFogTo(Fogs, CenterM, bAlongX, LengthM, BottomCm);
}

void AEvsSpecialTerrainActor::AddIslandFogSegment(const FVector2D& CenterM, bool bAlongX, double LengthM, double BottomCm)
{
	AddFogTo(IslandFogs, CenterM, bAlongX, LengthM, BottomCm);
}

void AEvsSpecialTerrainActor::ClearIslandFog()
{
	IslandFogs->ClearInstances();
}

int32 AEvsSpecialTerrainActor::GetIslandFogCount() const
{
	return IslandFogs->GetInstanceCount();
}

void AEvsSpecialTerrainActor::SetIslandFogVisible(bool bVisible)
{
	if (IsIslandFogVisible() != bVisible)
	{
		IslandFogs->SetVisibility(bVisible);
	}
}

bool AEvsSpecialTerrainActor::IsIslandFogVisible() const
{
	return IslandFogs->GetVisibleFlag();
}

void AEvsSpecialTerrainActor::AddFogTo(UInstancedStaticMeshComponent* Part, const FVector2D& CenterM, bool bAlongX, double LengthM, double BottomCm)
{
	if (!Part->GetStaticMesh())
	{
		Part->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		if (UMaterialInstanceDynamic* Mist = EvsVisual::MakeWaterMaterial(this, FLinearColor(0.85f, 0.88f, 0.92f), 0.6f))
		{
			Part->SetMaterial(0, Mist);	// 白い霧【仮】
		}
	}
	// 立方体の基本の形は 1 辺 100cm。壁の厚さは 2m。
	const FVector Scale = bAlongX ? FVector(LengthM, 2.0, FogHeightCm / 100.0) : FVector(2.0, LengthM, FogHeightCm / 100.0);
	Part->AddInstance(FTransform(FRotator::ZeroRotator, FVector(CenterM.X * 100.0, CenterM.Y * 100.0, BottomCm + FogHeightCm * 0.5), Scale), true);
}

void AEvsSpecialTerrainActor::AddFogLight(const FVector2D& CenterM, double SeaCm)
{
	if (!Lights->GetStaticMesh())
	{
		Lights->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
		if (UMaterialInstanceDynamic* Glow = EvsVisual::MakeColorMaterial(this, FLinearColor(1.0f, 0.86f, 0.55f)))
		{
			Lights->SetMaterial(0, Glow);	// 霧ごしに見える、淡い金色の光【仮】
		}
	}
	// 球の基本の形は直径 100cm。
	const double Scale = FogLightSizeM;
	Lights->AddInstance(FTransform(FRotator::ZeroRotator, FVector(CenterM.X * 100.0, CenterM.Y * 100.0, SeaCm + FogLightHeightCm), FVector(Scale)), true);
}

int32 AEvsSpecialTerrainActor::GetFogLightCount() const
{
	return Lights->GetInstanceCount();
}

int32 AEvsSpecialTerrainActor::GetQuicksandCount() const
{
	return Sands->GetInstanceCount();
}

int32 AEvsSpecialTerrainActor::GetFogSegmentCount() const
{
	return Fogs->GetInstanceCount();
}

void AEvsSpecialTerrainActor::SetFogVisible(bool bVisible)
{
	if (IsFogVisible() != bVisible)
	{
		Fogs->SetVisibility(bVisible);
		Lights->SetVisibility(bVisible);
	}
}

bool AEvsSpecialTerrainActor::IsFogVisible() const
{
	return Fogs->GetVisibleFlag();
}
