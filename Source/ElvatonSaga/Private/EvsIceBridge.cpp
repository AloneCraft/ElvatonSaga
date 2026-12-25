#include "EvsIceBridge.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EvsWorldActors.h"

namespace
{
	constexpr int32 IceBridgeDollCount = 4;
	constexpr double IceBridgeBlockHeightCm = 600.0;	// ダンジョンの壁と同じ高さ
	const FTransform IceBridgeHidden(FRotator::ZeroRotator, FVector::ZeroVector, FVector::ZeroVector);
}

AEvsIceBridge::AEvsIceBridge()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;	// 組む間と崩れる間だけ動く
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);
	Chasm = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Chasm"));
	Block = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Block"));
	Stumps = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Stumps"));
	Ice = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Ice"));
	Dolls = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Dolls"));
	for (UStaticMeshComponent* Part : { Chasm.Get(), Block.Get(), static_cast<UStaticMeshComponent*>(Stumps.Get()), static_cast<UStaticMeshComponent*>(Ice.Get()), static_cast<UStaticMeshComponent*>(Dolls.Get()) })
	{
		Part->SetupAttachment(Root);
		Part->SetMobility(EComponentMobility::Movable);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	Chasm->CastShadow = false;
	Block->SetCollisionProfileName(TEXT("BlockAll"));
	Block->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);	// 見えない箱で、カメラを寄せない
	Block->SetHiddenInGame(true);
}

void AEvsIceBridge::Setup(const FVector2D& CenterCm, const FVector2D& InAlong, double InCellCm, TFunctionRef<double(double XCm, double YCm)> GroundZ)
{
	Along = InAlong;
	CellCm = InCellCm;
	const EvsIceBridge::FPose Pose = EvsIceBridge::MakePose(CenterCm, Along, CellCm, GroundZ);
	SetActorLocationAndRotation(Pose.CenterCm, FRotator(Pose.PitchDeg, Pose.YawDeg, 0.0));

	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	const auto Dress = [](UStaticMeshComponent* Part, UStaticMesh* Mesh, UMaterialInstanceDynamic* Material)
	{
		if (Mesh) { Part->SetStaticMesh(Mesh); }
		if (Material) { Part->SetMaterial(0, Material); }
	};
	Dress(Chasm, Cube, EvsVisual::MakeColorMaterial(this, FLinearColor(0.004f, 0.006f, 0.012f)));
	Dress(Block, Cube, nullptr);
	Dress(Stumps, Cube, EvsVisual::MakeColorMaterial(this, FLinearColor(0.32f, 0.28f, 0.25f)));
	Dress(Ice, Cube, EvsVisual::MakeWaterMaterial(this, FLinearColor(0.62f, 0.86f, 1.0f), 0.8f));
	Dress(Dolls, Sphere, EvsVisual::MakeColorMaterial(this, FLinearColor(0.72f, 0.90f, 1.0f)));

	// 元の箱は一辺 100cm で、中心が原点。前（X）が渡る道の向き。
	const double Cell = CellCm / 100.0;
	Chasm->SetRelativeLocation(FVector(0.0, 0.0, 3.0));
	Chasm->SetRelativeScale3D(FVector(Cell, Cell, 0.02));
	Block->SetRelativeLocation(FVector::ZeroVector);
	Block->SetRelativeScale3D(FVector(Cell, Cell, IceBridgeBlockHeightCm * 2.0 / 100.0));	// 地面の上と下に、同じだけ
	Stumps->ClearInstances();
	for (const double End : { -1.0, 1.0 })
	{
		// 折れた石の橋：両端に、長さの違う 2 本。
		Stumps->AddInstance(FTransform(FRotator::ZeroRotator, FVector(End * CellCm * 0.42, -CellCm * 0.12, 8.0), FVector(Cell * 0.16, Cell * 0.22, 0.12)));
		Stumps->AddInstance(FTransform(FRotator::ZeroRotator, FVector(End * CellCm * 0.45, CellCm * 0.12, 8.0), FVector(Cell * 0.10, Cell * 0.22, 0.12)));
	}
	Ice->ClearInstances();
	for (int32 Index = 0; Index < EvsIceBridge::Rows * 3; ++Index)
	{
		Ice->AddInstance(IceBridgeHidden);	// 1 列につき、床の板と両脇の手すり
	}
	Dolls->ClearInstances();
	for (int32 Index = 0; Index < IceBridgeDollCount * 2; ++Index)
	{
		Dolls->AddInstance(IceBridgeHidden);	// 小人 1 人につき、体と頭
	}
	Break(false);
}

void AEvsIceBridge::BeginBuild(const FVector2D& From)
{
	Sign = FVector2D::DotProduct(From, Along) >= 0.0 ? 1.0 : -1.0;
	SetPassable(false);
	StartMotion(EMotion::Building);
}

void AEvsIceBridge::FinishBuild()
{
	SetPassable(true);
	StartMotion(EMotion::None);
}

void AEvsIceBridge::Break(bool bFalling)
{
	SetPassable(false);
	StartMotion(bFalling ? EMotion::Falling : EMotion::None);
}

void AEvsIceBridge::SetPassable(bool bPass)
{
	bPassable = bPass;
	Block->SetCollisionEnabled(bPass ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
}

void AEvsIceBridge::StartMotion(EMotion InMotion)
{
	Motion = InMotion;
	MotionSec = 0.0;
	SetActorTickEnabled(Motion != EMotion::None);
	Refresh();
}

void AEvsIceBridge::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	MotionSec += DeltaSeconds;
	if (Motion == EMotion::Falling && MotionSec >= EvsIceBridge::FallSec)
	{
		StartMotion(EMotion::None);
		return;
	}
	Refresh();
}

void AEvsIceBridge::Refresh()
{
	const double Cell = CellCm / 100.0;
	const double RowCm = CellCm / EvsIceBridge::Rows;
	const double Progress = FMath::Clamp(MotionSec / EvsIceBridge::BuildSec, 0.0, 1.0);
	ShownRows = 0;
	for (int32 Row = 0; Row < EvsIceBridge::Rows; ++Row)
	{
		double Size = bPassable ? 1.0 : 0.0;
		double Z = 7.0;
		if (Motion == EMotion::Building)
		{
			Size = EvsIceBridge::RowPlaced(Progress, Row);
			Z += 90.0 * (1.0 - Size);	// 上から降りてきて、はまる
		}
		else if (Motion == EMotion::Falling)
		{
			Size = FMath::Clamp(1.0 - MotionSec / EvsIceBridge::FallSec, 0.0, 1.0);	// 溶けて小さくなりながら
			Z -= EvsIceBridge::RowDropCm(MotionSec, Row);	// 谷へ落ちる
		}
		ShownRows += Size > 0.0 ? 1 : 0;
		const double X = Sign * (-CellCm * 0.5 + RowCm * (Row + 0.5));
		Ice->UpdateInstanceTransform(Row * 3, Size > 0.0 ? FTransform(FRotator::ZeroRotator, FVector(X, 0.0, Z), FVector(RowCm * 0.96 / 100.0 * Size, Cell * Size, 0.05)) : IceBridgeHidden, false, false, true);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const double Y = (Side == 0 ? -1.0 : 1.0) * CellCm * 0.47;
			Ice->UpdateInstanceTransform(Row * 3 + 1 + Side, Size > 0.0 ? FTransform(FRotator::ZeroRotator, FVector(X, Y, Z + 30.0), FVector(RowCm * 0.5 / 100.0 * Size, 0.2 * Size, 0.6 * Size)) : IceBridgeHidden, false, false, true);
		}
	}
	Ice->MarkRenderStateDirty();
	for (int32 Index = 0; Index < IceBridgeDollCount; ++Index)
	{
		// 小人：組んでいる先の少し手前に横へ並び、はねながら進む。組み終わると消える。
		const bool bShow = Motion == EMotion::Building;
		const double X = Sign * (-CellCm * 0.5 + CellCm * FMath::Max(0.0, Progress - 0.06 * (Index % 2)));
		const double Y = CellCm * (-0.3 + 0.2 * Index);
		const double Z = 10.0 + 18.0 * FMath::Abs(FMath::Sin(MotionSec * 9.0 + Index));
		Dolls->UpdateInstanceTransform(Index * 2, bShow ? FTransform(FRotator::ZeroRotator, FVector(X, Y, Z + 20.0), FVector(0.28, 0.28, 0.40)) : IceBridgeHidden, false, false, true);
		Dolls->UpdateInstanceTransform(Index * 2 + 1, bShow ? FTransform(FRotator::ZeroRotator, FVector(X, Y, Z + 50.0), FVector(0.26, 0.26, 0.26)) : IceBridgeHidden, false, false, true);
	}
	Dolls->MarkRenderStateDirty();
}
