#include "EvsDungeonActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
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
	Lava = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Lava"));
	Lava->SetupAttachment(Root);
	Lava->SetMobility(EComponentMobility::Movable);
	Lava->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Lake = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Lake"));
	Lake->SetupAttachment(Root);
	Lake->SetMobility(EComponentMobility::Movable);
	Lake->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Lake->CastShadow = false;
	LakeBlock = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("LakeBlock"));
	LakeBlock->SetupAttachment(Root);
	LakeBlock->SetMobility(EComponentMobility::Movable);
	LakeBlock->SetCollisionProfileName(TEXT("BlockAll"));
	LakeBlock->SetHiddenInGame(true);	// 見えない当たり（水面は Lake が見せる）
	ExitMark = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ExitMark"));
	ExitMark->SetupAttachment(Root);
	ExitMark->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ExitMark->SetVisibility(false);
}

int32 AEvsDungeonActor::GetRockCount() const
{
	return Rocks ? Rocks->GetInstanceCount() : 0;
}

int32 AEvsDungeonActor::GetLavaCount() const
{
	return Lava ? Lava->GetInstanceCount() : 0;
}

int32 AEvsDungeonActor::GetLakeCount() const
{
	return Lake ? Lake->GetInstanceCount() : 0;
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
	Lava->ClearInstances();
	Lake->ClearInstances();
	LakeBlock->ClearInstances();
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (Cube)
	{
		Rocks->SetStaticMesh(Cube);
		if (UMaterialInstanceDynamic* RockStone = EvsVisual::MakeColorMaterial(this, FLinearColor(0.55f, 0.42f, 0.22f)))
		{
			Rocks->SetMaterial(0, RockStone);
		}
		Lava->SetStaticMesh(Cube);
		Lake->SetStaticMesh(Cube);
		LakeBlock->SetStaticMesh(Cube);
		if (UMaterialInstanceDynamic* Blood = EvsVisual::MakeColorMaterial(this, FLinearColor(0.55f, 0.05f, 0.01f)))
		{
			Lava->SetMaterial(0, Blood);	// ラゴンの血（赤い溶岩）【仮】
		}
		if (UMaterialInstanceDynamic* Deep = EvsVisual::MakeWaterMaterial(this, FLinearColor(0.05f, 0.16f, 0.32f), 0.8f))
		{
			Lake->SetMaterial(0, Deep);	// 地底湖の暗い水【仮】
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
			if (ChasmCells.Contains(FIntPoint(X, Y)))
			{
				continue;	// 氷の橋の谷：見た目と当たりは AEvsIceBridge が持つ
			}
			if (LakeCells.Contains(FIntPoint(X, Y)))
			{
				// 地底湖：床より 40cm 低い水面と、見えない当たりの箱（人の背より高い）。
				const FVector2D LakeCm = EvsDungeon::CellCenterM(Layout, FIntPoint(X, Y)) * 100.0;
				const double LakeGround = GroundZ(LakeCm.X, LakeCm.Y);
				Lake->AddInstance(FTransform(FRotator::ZeroRotator, FVector(LakeCm.X, LakeCm.Y, LakeGround - 40.0),
					FVector(CellCm / 100.0, CellCm / 100.0, 0.05)), true);
				LakeBlock->AddInstance(FTransform(FRotator::ZeroRotator, FVector(LakeCm.X, LakeCm.Y, LakeGround + 150.0),
					FVector(CellCm / 100.0, CellCm / 100.0, 3.0)), true);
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
	for (const FIntPoint& Cell : LavaCells)
	{
		// 溶岩：床の上の薄い流れ（マスの 9 割の幅）。当たりは無く、歩ける（被害はゲームの側で）。
		const FVector2D LavaCm = EvsDungeon::CellCenterM(Layout, Cell) * 100.0;
		Lava->AddInstance(FTransform(FRotator::ZeroRotator, FVector(LavaCm.X, LavaCm.Y, GroundZ(LavaCm.X, LavaCm.Y) + 3.0),
			FVector(CellCm * 0.9 / 100.0, CellCm * 0.9 / 100.0, 0.04)), true);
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
