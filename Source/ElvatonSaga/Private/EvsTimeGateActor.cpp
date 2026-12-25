#include "EvsTimeGateActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EvsWorldActors.h"

AEvsTimeGate::AEvsTimeGate()
{
	PrimaryActorTick.bCanEverTick = false;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);
	Ring = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Ring"));
	Slab = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Slab"));
	Film = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Film"));
	for (UStaticMeshComponent* Part : { static_cast<UStaticMeshComponent*>(Ring.Get()), Slab.Get(), Film.Get() })
	{
		Part->SetupAttachment(Root);
		Part->SetMobility(EComponentMobility::Movable);
		Part->SetCanEverAffectNavigation(false);
	}
	Ring->SetCollisionProfileName(TEXT("BlockAll"));
	Slab->SetCollisionProfileName(TEXT("BlockAll"));
	Film->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Film->CastShadow = false;
}

void AEvsTimeGate::Setup(const FEvsTimeGateDef& InDef)
{
	Def = InDef;
	if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		Ring->SetStaticMesh(Cube);
		Slab->SetStaticMesh(Cube);
		Film->SetStaticMesh(Cube);
	}
	if (UMaterialInstanceDynamic* Stone = EvsVisual::MakeColorMaterial(this, FLinearColor(0.34f, 0.33f, 0.31f)))
	{
		Ring->SetMaterial(0, Stone);
	}
	if (UMaterialInstanceDynamic* Dark = EvsVisual::MakeColorMaterial(this, FLinearColor(0.20f, 0.20f, 0.21f)))
	{
		Slab->SetMaterial(0, Dark);
	}
	if (UMaterialInstanceDynamic* Light = EvsVisual::MakeWaterMaterial(this, FLinearColor(0.75f, 0.92f, 1.0f), 0.6f))
	{
		Film->SetMaterial(0, Light);
	}
	// 石の輪：中心の高さ 2.5m、外の幅 4m・高さ 5m。12 の石を輪に並べる。面は前（X）を向く。値は【仮】。
	Ring->ClearInstances();
	constexpr int32 Stones = 12;
	constexpr double HalfWideCm = 175.0, HalfHighCm = 225.0, CenterCm = 250.0;
	for (int32 I = 0; I < Stones; ++I)
	{
		const double A = 2.0 * UE_DOUBLE_PI * (I + 0.5) / Stones;
		const FVector At(0.0, HalfWideCm * FMath::Cos(A), CenterCm + HalfHighCm * FMath::Sin(A));
		// 石の長い辺を、輪に沿わせる（X を軸に回す）。
		const FQuat Along(FVector(1.0, 0.0, 0.0), A + UE_DOUBLE_PI * 0.5);
		Ring->AddInstance(FTransform(Along, At, FVector(0.7, 1.15, 0.5)));
	}
	Slab->SetRelativeLocation(FVector(0.0, 0.0, CenterCm));
	Slab->SetRelativeScale3D(FVector(0.25, 3.0, 4.0));
	Film->SetRelativeLocation(FVector(0.0, 0.0, CenterCm));
	Film->SetRelativeScale3D(FVector(0.04, 3.0, 4.0));
	SetOpen(false);
}

void AEvsTimeGate::SetOpen(bool bInOpen)
{
	bOpen = bInOpen;
	Slab->SetVisibility(!bOpen);
	Slab->SetCollisionEnabled(bOpen ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
	Film->SetVisibility(bOpen);
}

FString AEvsTimeGate::GetLabel() const
{
	return bOpen ? TEXT("時の門") : TEXT("時の門（閉ざされている）");
}

bool AEvsTimeGate::Interact(AEvsPlayerCharacter* By, FString& OutMessage)
{
	AEvsGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	if (!GameMode)
	{
		OutMessage = TEXT("いまは　つかえない");
		return false;
	}
	return GameMode->UseTimeGate(Def.Id, OutMessage);
}
