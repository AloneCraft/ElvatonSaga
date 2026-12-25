#include "EvsYuriaIslandActors.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EvsWorldActors.h"

namespace
{
	constexpr int32 RainbowLaneCount = 7;
	constexpr double RainbowThickM = 0.3;	// 床の厚さ【仮】
	constexpr double RainbowRailM = 3.0;	// 両脇の見えない壁の高さ【仮】

	UStaticMesh* EvsYuriaCube()
	{
		return LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));	// 一辺 1m、中心が原点
	}
}

// ---------------- 虹の橋 ----------------

AEvsRainbowBridge::AEvsRainbowBridge()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;	// 伸びていく間だけ動く
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);
	Posts = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Posts"));
	Floor = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Floor"));
	Rails = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Rails"));
	for (UInstancedStaticMeshComponent* Part : { Posts.Get(), Floor.Get(), Rails.Get() })
	{
		Part->SetupAttachment(Root);
		Part->SetMobility(EComponentMobility::Movable);
		Part->SetCanEverAffectNavigation(false);
		Part->SetCollisionProfileName(TEXT("BlockAll"));
	}
	Floor->SetHiddenInGame(true);
	Rails->SetHiddenInGame(true);
	Rails->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);		// 見えない壁で、カメラを寄せない
	Rails->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);	// 見えない壁で、マウスの指す先を止めない
	for (int32 I = 0; I < RainbowLaneCount; ++I)
	{
		UInstancedStaticMeshComponent* Lane = CreateDefaultSubobject<UInstancedStaticMeshComponent>(*FString::Printf(TEXT("Lane%d"), I));
		Lane->SetupAttachment(Root);
		Lane->SetMobility(EComponentMobility::Movable);
		Lane->SetCanEverAffectNavigation(false);
		Lane->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Lane->CastShadow = false;
		Lanes.Add(Lane);
	}
}

void AEvsRainbowBridge::Setup(const FEvsYuriaIslandDef& Def, TFunctionRef<double(double XCm, double YCm)> GroundZ)
{
	// 調べる相手の距離は、アクターの位置で測る。
	const FVector2D UseCm = Def.UseAt * 100.0;
	SetActorLocation(FVector(UseCm.X, UseCm.Y, GroundZ(UseCm.X, UseCm.Y)));
	UStaticMesh* Cube = EvsYuriaCube();
	for (UInstancedStaticMeshComponent* Part : { Posts.Get(), Floor.Get(), Rails.Get() })
	{
		if (Cube) { Part->SetStaticMesh(Cube); }
	}
	if (UMaterialInstanceDynamic* Stone = EvsVisual::MakeColorMaterial(this, FLinearColor(0.32f, 0.31f, 0.29f)))
	{
		Posts->SetMaterial(0, Stone);
	}
	const FLinearColor Colors[RainbowLaneCount] = {
		FLinearColor(0.90f, 0.10f, 0.10f), FLinearColor(0.95f, 0.45f, 0.05f), FLinearColor(0.95f, 0.85f, 0.10f), FLinearColor(0.15f, 0.75f, 0.20f),
		FLinearColor(0.15f, 0.65f, 0.90f), FLinearColor(0.10f, 0.20f, 0.75f), FLinearColor(0.50f, 0.15f, 0.75f) };
	for (int32 I = 0; I < Lanes.Num(); ++I)
	{
		if (Cube) { Lanes[I]->SetStaticMesh(Cube); }
		if (UMaterialInstanceDynamic* Light = EvsVisual::MakeWaterMaterial(this, Colors[I], 0.75f))
		{
			Lanes[I]->SetMaterial(0, Light);
		}
	}
	// 折れた石の柱：橋の始まりの両脇に、高さの違う 2 本。道をふさがないよう、床の幅の外に置く。
	Posts->ClearInstances();
	const FVector2D Dir = (Def.BridgeTo - Def.BridgeFrom).GetSafeNormal();
	const FVector2D Right(-Dir.Y, Dir.X);
	for (const double Side : { -1.0, 1.0 })
	{
		const double HighM = Side < 0.0 ? 2.4 : 1.3;
		const FVector2D At = (Def.BridgeFrom + Right * Side * (Def.BridgeWidthM * 0.5 + 0.8)) * 100.0;
		const FVector Center(At.X, At.Y, GroundZ(At.X, At.Y) + (HighM - 0.5) * 50.0);	// 0.5m だけ地面に埋める
		Posts->AddInstance(FTransform(FRotator(0.0, FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)), 0.0), Center, FVector(0.8, 0.8, HighM + 0.5)), true);
	}
	Clear();
}

void AEvsRainbowBridge::Build(const FEvsRaisedDeck& Deck, bool bGrow)
{
	Clear();
	const int32 Count = Deck.HeightsM.Num() - 1;
	const double WidthM = Deck.HalfWidthM * 2.0;
	for (int32 I = 0; I < Count; ++I)
	{
		const FVector2D A = FMath::Lerp(Deck.StartM, Deck.EndM, static_cast<double>(I) / Count);
		const FVector2D B = FMath::Lerp(Deck.StartM, Deck.EndM, static_cast<double>(I + 1) / Count);
		const FVector From(A.X * 100.0, A.Y * 100.0, Deck.HeightsM[I] * 100.0);
		const FVector To(B.X * 100.0, B.Y * 100.0, Deck.HeightsM[I + 1] * 100.0);
		const FTransform Plank((To - From).Rotation(), (From + To) * 0.5, FVector(FVector::Distance(From, To) / 100.0, WidthM, RainbowThickM));
		Planks.Add(Plank);
		// 上の面が床の高さに合うよう、厚さの半分だけ下げる。
		Floor->AddInstance(FTransform(Plank.GetRotation(), Plank.TransformPositionNoScale(FVector(0.0, 0.0, -RainbowThickM * 50.0)), Plank.GetScale3D()), true);
		for (const double Side : { -1.0, 1.0 })
		{
			Rails->AddInstance(FTransform(Plank.GetRotation(), Plank.TransformPositionNoScale(FVector(0.0, Side * (WidthM * 50.0 + 10.0), RainbowRailM * 50.0)),
				FVector(Plank.GetScale3D().X, 0.2, RainbowRailM)), true);
		}
	}
	bBuilt = Count > 0;
	GrowElapsed = 0.0;
	SetActorTickEnabled(bBuilt && bGrow);
	ShowPlanks(bGrow ? 0 : Count);
}

void AEvsRainbowBridge::Clear()
{
	Floor->ClearInstances();
	Rails->ClearInstances();
	for (UInstancedStaticMeshComponent* Lane : Lanes)
	{
		Lane->ClearInstances();
	}
	Planks.Reset();
	bBuilt = false;
	ShownPlanks = 0;
	SetActorTickEnabled(false);
}

void AEvsRainbowBridge::ShowPlanks(int32 Count)
{
	const double LaneCm = Planks.Num() > 0 ? Planks[0].GetScale3D().Y * 100.0 / RainbowLaneCount : 0.0;
	for (; ShownPlanks < FMath::Min(Count, Planks.Num()); ++ShownPlanks)
	{
		const FTransform& Plank = Planks[ShownPlanks];
		for (int32 I = 0; I < Lanes.Num(); ++I)
		{
			const FVector At = Plank.TransformPositionNoScale(FVector(0.0, (I - (RainbowLaneCount - 1) * 0.5) * LaneCm, -RainbowThickM * 50.0));
			Lanes[I]->AddInstance(FTransform(Plank.GetRotation(), At, FVector(Plank.GetScale3D().X, LaneCm / 100.0, RainbowThickM)), true);
		}
	}
}

void AEvsRainbowBridge::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	GrowElapsed += DeltaSeconds;
	ShowPlanks(FMath::CeilToInt32(Planks.Num() * FMath::Clamp(GrowElapsed / GrowSec, 0.0, 1.0)));
	if (ShownPlanks >= Planks.Num())
	{
		SetActorTickEnabled(false);
	}
}

FString AEvsRainbowBridge::GetLabel() const
{
	return bBuilt ? FString() : FString(TEXT("道の　切れ目"));	// 【仮】
}

bool AEvsRainbowBridge::Interact(AEvsPlayerCharacter* By, FString& OutMessage)
{
	OutMessage = bBuilt ? TEXT("虹の橋が　かかっている") : TEXT("道は　ここで　切れている。むかしは　向こうの島まで　続いていたらしい");	// 【仮】
	return false;
}

// ---------------- ユリア神殿 ----------------

AEvsYuriaTemple::AEvsYuriaTemple()
{
	PrimaryActorTick.bCanEverTick = false;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Movable);
	Stone = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Stone"));
	Tiles = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Tiles"));
	for (UInstancedStaticMeshComponent* Part : { Stone.Get(), Tiles.Get() })
	{
		Part->SetupAttachment(Root);
		Part->SetMobility(EComponentMobility::Movable);
		Part->SetCanEverAffectNavigation(false);
	}
	Stone->SetCollisionProfileName(TEXT("BlockAll"));
	Tiles->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AEvsYuriaTemple::Setup(const FVector2D& CenterM, TFunctionRef<double(double XCm, double YCm)> GroundZ)
{
	const FVector2D CenterCm = CenterM * 100.0;
	const double FloorCm = GroundZ(CenterCm.X, CenterCm.Y);
	SetActorLocation(FVector(CenterCm.X, CenterCm.Y, FloorCm));
	if (UStaticMesh* Cube = EvsYuriaCube())
	{
		Stone->SetStaticMesh(Cube);
		Tiles->SetStaticMesh(Cube);
	}
	if (UMaterialInstanceDynamic* Pale = EvsVisual::MakeColorMaterial(this, FLinearColor(0.62f, 0.60f, 0.55f)))
	{
		Stone->SetMaterial(0, Pale);
	}
	if (UMaterialInstanceDynamic* Dark = EvsVisual::MakeColorMaterial(this, FLinearColor(0.40f, 0.39f, 0.37f)))
	{
		Tiles->SetMaterial(0, Dark);
	}
	Stone->ClearInstances();
	Tiles->ClearInstances();
	// 四角（中心からのずれ m）を、床から TopM の高さまでの石にする。地面のでこぼこに合わせ、1m だけ下へ埋める。
	const auto AddStone = [this](const FBox2D& Box, double TopM)
	{
		const FVector2D At = (Box.Min + Box.Max) * 50.0;
		const FVector2D Size = Box.Max - Box.Min;
		Stone->AddInstance(FTransform(FRotator::ZeroRotator, FVector(At.X, At.Y, (TopM - 1.0) * 50.0), FVector(Size.X, Size.Y, TopM + 1.0)));
	};
	for (const FBox2D& Wall : EvsYuriaIsland::TempleWalls())
	{
		AddStone(Wall, EvsYuriaIsland::TempleHeightM);
	}
	for (const double X : { -5.0, 4.0 })
	{
		for (const double Y : { -5.0, 5.0 })
		{
			AddStone(FBox2D(FVector2D(X - 0.5, Y - 0.5), FVector2D(X + 0.5, Y + 0.5)), EvsYuriaIsland::TempleHeightM);	// 祭壇の間の柱
		}
	}
	AddStone(FBox2D(FVector2D(12.0, -2.0), FVector2D(14.0, 2.0)), 1.1);	// 祭壇
	// 床：4m の石の板を、その場の地面のすぐ上に並べる（歩く高さは地面のまま）。
	constexpr double TileM = 4.0;
	for (double X = -EvsYuriaIsland::TempleHalfNorthM + TileM * 0.5; X < EvsYuriaIsland::TempleHalfNorthM; X += TileM)
	{
		for (double Y = -EvsYuriaIsland::TempleHalfEastM + TileM * 0.5; Y < EvsYuriaIsland::TempleHalfEastM; Y += TileM)
		{
			const double Z = GroundZ(CenterCm.X + X * 100.0, CenterCm.Y + Y * 100.0) - FloorCm;
			Tiles->AddInstance(FTransform(FRotator::ZeroRotator, FVector(X * 100.0, Y * 100.0, Z - 6.0), FVector(TileM * 0.98, TileM * 0.98, 0.16)));
		}
	}
}
