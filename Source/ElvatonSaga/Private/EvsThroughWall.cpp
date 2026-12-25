#include "EvsThroughWall.h"
#include "EvsGameFramework.h"
#include "EvsWorldActors.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"

AEvsThroughWall::AEvsThroughWall()
{
	PrimaryActorTick.bCanEverTick = true;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	// 箱の素材。読めなければ見えない箱のままで、当たりだけが働く。
	if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		Mesh->SetStaticMesh(Cube);
	}
	SetHalfExtentCm(FVector(400.0, 50.0, 300.0));
}

void AEvsThroughWall::SetHalfExtentCm(const FVector& HalfExtentCm)
{
	// 基本の箱は 1 辺 100cm なので、半分の長さを 50 で割った倍率にする。
	Mesh->SetWorldScale3D(HalfExtentCm / 50.0);
}

void AEvsThroughWall::SetColor(const FLinearColor& Color)
{
	if (UMaterialInstanceDynamic* Material = EvsVisual::MakeColorMaterial(this, Color))
	{
		Mesh->SetMaterial(0, Material);
	}
}

AEvsSecretDoorPoint::AEvsSecretDoorPoint()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	SetActorHiddenInGame(true);
}

bool AEvsSecretDoorPoint::Interact(AEvsPlayerCharacter* By, FString& OutMessage)
{
	AEvsGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<AEvsGameMode>() : nullptr;
	return Mode && Mode->TryOpenSecret(DungeonId, GimmickId, OutMessage);
}

void AEvsThroughWall::RefreshPassing()
{
	const UWorld* World = GetWorld();
	const AEvsGameMode* Mode = World ? World->GetAuthGameMode<AEvsGameMode>() : nullptr;
	ApplyPassing(Mode && Mode->IsThroughActive());
}

void AEvsThroughWall::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	RefreshPassing();
}

void AEvsThroughWall::ApplyPassing(bool bPass)
{
	if (bPass == bPassing)
	{
		return;
	}
	bPassing = bPass;
	// 通れる間は当たりも見た目も無くす。終わったら元に戻す。
	Mesh->SetCollisionEnabled(bPass ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
	Mesh->SetVisibility(!bPass);
	if (!bPass)
	{
		PushOutPlayer();
	}
}

void AEvsThroughWall::PushOutPlayer()
{
	UWorld* World = GetWorld();
	const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	ACharacter* Hero = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
	if (!Hero)
	{
		return;
	}
	const float Radius = Hero->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float HalfHeight = Hero->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FTransform Frame(GetActorQuat(), GetActorLocation());
	const FVector Half = Mesh->GetComponentScale() * 50.0;
	const FVector Local = Frame.InverseTransformPosition(Hero->GetActorLocation());
	const double Clear = Radius + 2.0;	// 壁の面に触れない余裕
	if (FMath::Abs(Local.X) >= Half.X + Radius || FMath::Abs(Local.Y) >= Half.Y + Radius || FMath::Abs(Local.Z) >= Half.Z + HalfHeight)
	{
		return;
	}
	// 壁の 4 つの側のうち、近い順に見て、何にもぶつからない所へ出す。
	TArray<FVector> Exits = {
		FVector(Half.X + Clear, Local.Y, Local.Z), FVector(-Half.X - Clear, Local.Y, Local.Z),
		FVector(Local.X, Half.Y + Clear, Local.Z), FVector(Local.X, -Half.Y - Clear, Local.Z) };
	Exits.Sort([&Local](const FVector& A, const FVector& B) { return FVector::DistSquared(A, Local) < FVector::DistSquared(B, Local); });
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EvsThroughWallExit), false, Hero);
	for (const FVector& Exit : Exits)
	{
		const FVector At = Frame.TransformPosition(Exit);
		if (!World->OverlapBlockingTestByChannel(At, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius, FMath::Max(Radius, HalfHeight - 5.f)), Params))
		{
			Hero->SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
			return;
		}
	}
}
