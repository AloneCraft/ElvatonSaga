#include "EvsDungeonActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EvsWorldActors.h"

AEvsDungeonActor::AEvsDungeonActor()
{
	PrimaryActorTick.bCanEverTick = false;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Walls = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Walls"));
	Walls->SetupAttachment(Root);
	Walls->SetMobility(EComponentMobility::Movable);	// 動かない壁だが、遊んでいる最中に作るので光の焼き込みは使わない
	Walls->SetCollisionProfileName(TEXT("BlockAll"));
	Rocks = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Rocks"));
	Rocks->SetupAttachment(Root);
	Rocks->SetMobility(EComponentMobility::Movable);
	Rocks->SetCollisionProfileName(TEXT("BlockAll"));
	ExitMark = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ExitMark"));
	ExitMark->SetupAttachment(Root);
	ExitMark->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ExitMark->SetVisibility(false);
}

int32 AEvsDungeonActor::GetRockCount() const
{
	return Rocks ? Rocks->GetInstanceCount() : 0;
}

int32 AEvsDungeonActor::GetWallCount() const
{
	return Walls ? Walls->GetInstanceCount() : 0;
}

void AEvsDungeonActor::Build(const FEvsDungeonLayout& InLayout, TFunctionRef<double(double XCm, double YCm)> GroundZ)
{
	Layout = InLayout;
	Walls->ClearInstances();
	Rocks->ClearInstances();
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (Cube)
	{
		Rocks->SetStaticMesh(Cube);
		if (UMaterialInstanceDynamic* RockStone = EvsVisual::MakeColorMaterial(this, FLinearColor(0.55f, 0.42f, 0.22f)))
		{
			Rocks->SetMaterial(0, RockStone);
		}
		Walls->SetStaticMesh(Cube);
		if (UMaterialInstanceDynamic* Stone = EvsVisual::MakeColorMaterial(this, FLinearColor(0.32f, 0.28f, 0.25f)))
		{
			Walls->SetMaterial(0, Stone);
		}
	}
	const double CellCm = Layout.CellM * 100.0;
	const double Half = CellCm * 0.5;
	for (int32 Y = 0; Y < Layout.Height; ++Y)
	{
		for (int32 X = 0; X < Layout.Width; ++X)
		{
			if (EvsDungeon::CellAt(Layout, X, Y) != EvsDungeon::Wall)
			{
				continue;
			}
			if (RockCells.Contains(FIntPoint(X, Y)))
			{
				// 岩：壁より少し小さく低い箱。当たりは壁と同じ（BlockAll）。
				const FVector2D RockCm = EvsDungeon::CellCenterM(Layout, FIntPoint(X, Y)) * 100.0;
				const double RockGround = GroundZ(RockCm.X, RockCm.Y);
				Rocks->AddInstance(FTransform(FRotator::ZeroRotator, FVector(RockCm.X, RockCm.Y, RockGround + 90.0),
					FVector(CellCm * 0.85 / 100.0, CellCm * 0.85 / 100.0, 1.8)), true);
				continue;
			}
			bool bNextToFloor = false;
			for (int32 Dy = -1; Dy <= 1 && !bNextToFloor; ++Dy)
			{
				for (int32 Dx = -1; Dx <= 1 && !bNextToFloor; ++Dx)
				{
					bNextToFloor = EvsDungeon::IsWalkable(EvsDungeon::CellAt(Layout, X + Dx, Y + Dy));
				}
			}
			if (!bNextToFloor)
			{
				continue;	// 岩の中の壁は見えないので置かない
			}
			const FVector2D CenterCm = EvsDungeon::CellCenterM(Layout, FIntPoint(X, Y)) * 100.0;
			double Low = TNumericLimits<double>::Max();
			double High = TNumericLimits<double>::Lowest();
			for (const FVector2D Corner : { FVector2D(-Half, -Half), FVector2D(-Half, Half), FVector2D(Half, -Half), FVector2D(Half, Half), FVector2D::ZeroVector })
			{
				const double Z = GroundZ(CenterCm.X + Corner.X, CenterCm.Y + Corner.Y);
				Low = FMath::Min(Low, Z);
				High = FMath::Max(High, Z);
			}
			const double Bottom = Low - WallBelowCm;
			const double Top = High + WallAboveCm;
			// 元の箱は一辺 100cm で、中心が原点。
			Walls->AddInstance(FTransform(FRotator::ZeroRotator, FVector(CenterCm.X, CenterCm.Y, (Bottom + Top) * 0.5),
				FVector(CellCm / 100.0, CellCm / 100.0, (Top - Bottom) / 100.0)), true);
		}
	}
	const TArray<FIntPoint> Exits = EvsDungeon::FindCells(Layout, EvsDungeon::Exit);
	if (Cylinder && Exits.Num() > 0)
	{
		const FVector2D ExitCm = EvsDungeon::CellCenterM(Layout, Exits[0]) * 100.0;
		ExitMark->SetStaticMesh(Cylinder);
		ExitMark->SetWorldLocation(FVector(ExitCm.X, ExitCm.Y, GroundZ(ExitCm.X, ExitCm.Y) + 5.0));
		ExitMark->SetWorldScale3D(FVector(CellCm * 0.6 / 100.0, CellCm * 0.6 / 100.0, 0.05));
		if (UMaterialInstanceDynamic* Glow = EvsVisual::MakeColorMaterial(this, FLinearColor(0.35f, 0.75f, 1.0f)))
		{
			ExitMark->SetMaterial(0, Glow);
		}
		ExitMark->SetVisibility(true);
	}
}
