#include "EvsDungeonActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EvsWorldActors.h"

const FLinearColor AEvsDungeonActor::WallColor(0.32f, 0.28f, 0.25f);

AEvsDungeonActor::AEvsDungeonActor()
{
	PrimaryActorTick.bCanEverTick = false;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Walls = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Walls"));
	Walls->SetupAttachment(Root);
	Walls->SetMobility(EComponentMobility::Movable);	// 動かない壁だが、遊んでいる最中に作るので光の焼き込みは使わない
	Walls->SetCollisionProfileName(TEXT("BlockAll"));
	Slabs = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Slabs"));
	Slabs->SetupAttachment(Root);
	Slabs->SetMobility(EComponentMobility::Movable);
	Slabs->SetCollisionProfileName(TEXT("BlockAll"));
	Ramps = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Ramps"));
	Ramps->SetupAttachment(Root);
	Ramps->SetMobility(EComponentMobility::Movable);
	Ramps->SetCollisionProfileName(TEXT("BlockAll"));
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

int32 AEvsDungeonActor::GetSlabCount() const
{
	return Slabs ? Slabs->GetInstanceCount() : 0;
}

int32 AEvsDungeonActor::GetRampCount() const
{
	return Ramps ? Ramps->GetInstanceCount() : 0;
}

void AEvsDungeonActor::BuildUpperFloors(double BaseZCm)
{
	const double CellCm = Layout.CellM * 100.0;
	const double StoryCm = EvsDungeon::FloorHeightM * 100.0;
	const double ThickCm = EvsDungeon::SlabThicknessM * 100.0;
	for (int32 F = 1; F < EvsDungeon::FloorCount(Layout); ++F)
	{
		const double FloorZ = BaseZCm + F * StoryCm;
		for (int32 Y = 0; Y < Layout.Height; ++Y)
		{
			for (int32 X = 0; X < Layout.Width; ++X)
			{
				const TCHAR Cell = EvsDungeon::CellAt(Layout, X, Y, F);
				if (Cell == EvsDungeon::StairVoid)
				{
					continue;	// 階段が通り抜ける穴
				}
				const FVector2D CenterCm = EvsDungeon::CellCenterM(Layout, FIntPoint(X, Y)) * 100.0;
				Slabs->AddInstance(FTransform(FRotator::ZeroRotator, FVector(CenterCm.X, CenterCm.Y, FloorZ - ThickCm * 0.5),
					FVector(CellCm / 100.0, CellCm / 100.0, ThickCm / 100.0)), true);
				if (Cell != EvsDungeon::Wall)
				{
					continue;
				}
				// 歩けるマスに接する壁。吹き抜けに接する壁も立てる（階段の上端から、壁のマスの板の上へ出られないように）。
				bool bNeeded = false;
				for (int32 Dy = -1; Dy <= 1 && !bNeeded; ++Dy)
				{
					for (int32 Dx = -1; Dx <= 1 && !bNeeded; ++Dx)
					{
						const TCHAR Near = EvsDungeon::CellAt(Layout, X + Dx, Y + Dy, F);
						bNeeded = EvsDungeon::IsWalkable(Near) || Near == EvsDungeon::StairVoid;
					}
				}
				if (bNeeded)
				{
					Walls->AddInstance(FTransform(FRotator::ZeroRotator, FVector(CenterCm.X, CenterCm.Y, FloorZ + (StoryCm - ThickCm) * 0.5),
						FVector(CellCm / 100.0, CellCm / 100.0, (StoryCm + ThickCm) / 100.0)), true);
				}
			}
		}
	}
	// 階段：傾けた薄い箱。上の面が、下の階の床から上の階の床までまっすぐ上る。
	const double RunCm = EvsDungeon::StairCells * CellCm;
	const double Angle = FMath::Atan2(StoryCm, RunCm);
	for (const FEvsDungeonStair& Stair : Layout.Stairs)
	{
		const FIntPoint Step = EvsDungeon::StairStep(Stair.Dir);
		const FVector2D LowCm = EvsDungeon::CellCenterM(Layout, FIntPoint(Stair.Col, Stair.Row)) * 100.0;
		const FVector2D TopCm = EvsDungeon::CellCenterM(Layout, FIntPoint(Stair.Col + Step.X, Stair.Row + Step.Y)) * 100.0;
		const FVector2D Up = (TopCm - LowCm).GetSafeNormal();
		const FRotator Rotation(FMath::RadiansToDegrees(Angle), FMath::RadiansToDegrees(FMath::Atan2(Up.Y, Up.X)), 0.0);
		const FVector Surface((LowCm.X + TopCm.X) * 0.5, (LowCm.Y + TopCm.Y) * 0.5, BaseZCm + (Stair.Floor + 0.5) * StoryCm);
		const FVector Center = Surface - Rotation.Quaternion().GetUpVector() * (ThickCm * 0.5);
		Ramps->AddInstance(FTransform(Rotation, Center, FVector(FMath::Sqrt(RunCm * RunCm + StoryCm * StoryCm) / 100.0, CellCm / 100.0, ThickCm / 100.0)), true);
	}
}

void AEvsDungeonActor::Build(const FEvsDungeonLayout& InLayout, TFunctionRef<double(double XCm, double YCm)> GroundZ)
{
	Layout = InLayout;
	const bool bFloors = EvsDungeon::FloorCount(Layout) > 1;
	double BaseZCm = 0.0;	// 1 階の床の高さ（入口のマスの中心の地面）
	if (const TArray<FIntPoint> In = EvsDungeon::FindCells(Layout, EvsDungeon::Entrance); bFloors && In.Num() > 0)
	{
		const FVector2D InCm = EvsDungeon::CellCenterM(Layout, In[0]) * 100.0;
		BaseZCm = GroundZ(InCm.X, InCm.Y);
	}
	Walls->ClearInstances();
	Slabs->ClearInstances();
	Ramps->ClearInstances();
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
		Slabs->SetStaticMesh(Cube);
		Ramps->SetStaticMesh(Cube);
		if (UMaterialInstanceDynamic* Stone = EvsVisual::MakeColorMaterial(this, WallColor))
		{
			Walls->SetMaterial(0, Stone);
			Slabs->SetMaterial(0, Stone);
			Ramps->SetMaterial(0, Stone);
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
			if (SecretCells.Contains(FIntPoint(X, Y)))
			{
				continue;	// 隠し扉：壁の箱は AEvsThroughWall が受け持つ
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
			// 多階建ての 1 階の壁は、2 階の床の板の中で終わる（上の面を板とそろえると、ちらつく）。
			const double Top = bFloors ? BaseZCm + (EvsDungeon::FloorHeightM - EvsDungeon::SlabThicknessM * 0.5) * 100.0 : High + WallAboveCm;
			// 元の箱は一辺 100cm で、中心が原点。
			Walls->AddInstance(FTransform(FRotator::ZeroRotator, FVector(CenterCm.X, CenterCm.Y, (Bottom + Top) * 0.5),
				FVector(CellCm / 100.0, CellCm / 100.0, (Top - Bottom) / 100.0)), true);
		}
	}
	if (bFloors)
	{
		BuildUpperFloors(BaseZCm);
	}
	for (const FIntPoint& Cell : LavaCells)
	{
		// 溶岩：床の上の薄い流れ（マスの 9 割の幅）。当たりは無く、歩ける（被害はゲームの側で）。
		const FVector2D LavaCm = EvsDungeon::CellCenterM(Layout, Cell) * 100.0;
		Lava->AddInstance(FTransform(FRotator::ZeroRotator, FVector(LavaCm.X, LavaCm.Y, GroundZ(LavaCm.X, LavaCm.Y) + 3.0),
			FVector(CellCm * 0.9 / 100.0, CellCm * 0.9 / 100.0, 0.04)), true);
	}
	FIntVector ExitNode;
	if (Cylinder && EvsDungeon::FindExit(Layout, ExitNode))
	{
		const FVector2D ExitCm = EvsDungeon::CellCenterM(Layout, FIntPoint(ExitNode.X, ExitNode.Y)) * 100.0;
		const double ExitFloorZ = ExitNode.Z > 0 ? BaseZCm + ExitNode.Z * EvsDungeon::FloorHeightM * 100.0 : GroundZ(ExitCm.X, ExitCm.Y);
		ExitMark->SetStaticMesh(Cylinder);
		ExitMark->SetWorldLocation(FVector(ExitCm.X, ExitCm.Y, ExitFloorZ + 5.0));
		ExitMark->SetWorldScale3D(FVector(CellCm * 0.6 / 100.0, CellCm * 0.6 / 100.0, 0.05));
		if (UMaterialInstanceDynamic* Glow = EvsVisual::MakeColorMaterial(this, FLinearColor(0.35f, 0.75f, 1.0f)))
		{
			ExitMark->SetMaterial(0, Glow);
		}
		ExitMark->SetVisibility(true);
	}
}
