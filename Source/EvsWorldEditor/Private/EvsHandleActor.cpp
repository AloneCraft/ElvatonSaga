#include "EvsHandleActor.h"
#include "EvsWorldEditorSubsystem.h"
#include "Editor.h"
#include "Components/SphereComponent.h"
#include "PrimitiveSceneProxy.h"
#include "SceneManagement.h"

namespace EvsHandleDraw
{
	// 取っ手の輪郭の線。部品のローカル座標（+X が正面）で描く。
	class FShapeProxy final : public FPrimitiveSceneProxy
	{
	public:
		explicit FShapeProxy(const UEvsHandleShapeComponent* Component)
			: FPrimitiveSceneProxy(Component), Kind(Component->Kind), Extent(Component->ExtentCm), Color(Component->Color), GateAnglesDeg(Component->GateAnglesDeg)
		{
		}

		virtual SIZE_T GetTypeHash() const override
		{
			static size_t UniquePointer;
			return reinterpret_cast<size_t>(&UniquePointer);
		}

		virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily, uint32 VisibilityMap, FMeshElementCollector& Collector) const override
		{
			const FMatrix& M = GetLocalToWorld();
			const FVector O = M.GetOrigin();
			const FVector X = M.GetUnitAxis(EAxis::X);
			const FVector Y = M.GetUnitAxis(EAxis::Y);
			const FLinearColor Line = IsSelected() ? FLinearColor(1.f, 0.85f, 0.2f) : FLinearColor(Color);
			for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
			{
				if (!(VisibilityMap & (1 << ViewIndex)))
				{
					continue;
				}
				FPrimitiveDrawInterface* PDI = Collector.GetPDI(ViewIndex);
				switch (Kind)
				{
				case EEvsHandleKind::Town:
					DrawCircle(PDI, O, X, Y, Line, Extent.X, 96, SDPG_Foreground, 40.f);
					PDI->DrawLine(O - X * 300.0, O + X * 300.0, Line, SDPG_Foreground, 40.f);
					PDI->DrawLine(O - Y * 300.0, O + Y * 300.0, Line, SDPG_Foreground, 40.f);
					// 門の印：円の縁から外へ 8m の方向線と、縁に門の幅（6m）の横棒。
					for (const double AngleDeg : GateAnglesDeg)
					{
						const double Rad = FMath::DegreesToRadians(AngleDeg);
						const FVector Dir = X * FMath::Cos(Rad) + Y * FMath::Sin(Rad);
						const FVector Side = X * -FMath::Sin(Rad) + Y * FMath::Cos(Rad);
						const FVector Edge = O + Dir * Extent.X;
						PDI->DrawLine(Edge, Edge + Dir * 800.0, Line, SDPG_Foreground, 40.f);
						PDI->DrawLine(Edge - Side * 300.0, Edge + Side * 300.0, Line, SDPG_Foreground, 60.f);
					}
					break;
				case EEvsHandleKind::Building:
				{
					const FVector A = O + X * Extent.X + Y * Extent.Y;
					const FVector B = O + X * Extent.X - Y * Extent.Y;
					const FVector C = O - X * Extent.X - Y * Extent.Y;
					const FVector D = O - X * Extent.X + Y * Extent.Y;
					PDI->DrawLine(A, B, Line, SDPG_Foreground, 15.f);
					PDI->DrawLine(B, C, Line, SDPG_Foreground, 15.f);
					PDI->DrawLine(C, D, Line, SDPG_Foreground, 15.f);
					PDI->DrawLine(D, A, Line, SDPG_Foreground, 15.f);
					PDI->DrawLine(O, O + X * (Extent.X + 300.0), Line, SDPG_Foreground, 15.f);	// 正面の線
					break;
				}
				case EEvsHandleKind::Mountain:
				case EEvsHandleKind::Forest:
				{
					FVector Prev = O + X * Extent.X;
					for (int32 I = 1; I <= 64; ++I)
					{
						const double T = 2.0 * UE_DOUBLE_PI * I / 64.0;
						const FVector P = O + X * (Extent.X * FMath::Cos(T)) + Y * (Extent.Y * FMath::Sin(T));
						PDI->DrawLine(Prev, P, Line, SDPG_Foreground, 40.f);
						Prev = P;
					}
					break;
				}
				case EEvsHandleKind::RiverPoint:	// 川の制御点：球
					DrawWireSphere(PDI, O, Line, 250.0, 12, SDPG_Foreground, 20.f);
					break;
				case EEvsHandleKind::ProtectVertex:	// 保護範囲の頂点：小さな立方体
					DrawWireBox(PDI, FBox(O - FVector(150.0), O + FVector(150.0)), Line, SDPG_Foreground, 20.f);
					break;
				default:	// 街道の中継点・橋の固定点：ひし形
					PDI->DrawLine(O + X * 250.0, O + Y * 250.0, Line, SDPG_Foreground, 20.f);
					PDI->DrawLine(O + Y * 250.0, O - X * 250.0, Line, SDPG_Foreground, 20.f);
					PDI->DrawLine(O - X * 250.0, O - Y * 250.0, Line, SDPG_Foreground, 20.f);
					PDI->DrawLine(O - Y * 250.0, O + X * 250.0, Line, SDPG_Foreground, 20.f);
					break;
				}
			}
		}

		virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
		{
			FPrimitiveViewRelevance Result;
			Result.bDrawRelevance = IsShown(View);
			Result.bDynamicRelevance = true;
			Result.bEditorPrimitiveRelevance = true;
			return Result;
		}

		virtual uint32 GetMemoryFootprint() const override { return sizeof(*this) + GetAllocatedSize(); }

	private:
		EEvsHandleKind Kind;
		FVector2D Extent;
		FColor Color;
		TArray<double> GateAnglesDeg;
	};

	FColor KindColor(EEvsHandleKind Kind)
	{
		switch (Kind)
		{
		case EEvsHandleKind::Town: return FColor(80, 200, 255);
		case EEvsHandleKind::Building: return FColor(255, 255, 255);
		case EEvsHandleKind::RiverPoint: return FColor(60, 120, 255);
		case EEvsHandleKind::Mountain: return FColor(180, 140, 100);
		case EEvsHandleKind::Forest: return FColor(60, 200, 80);
		case EEvsHandleKind::Waypoint: return FColor(255, 200, 60);
		default: return FColor(255, 80, 200);
		}
	}
}

UEvsHandleShapeComponent::UEvsHandleShapeComponent()
{
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCanEverAffectNavigation(false);
	bHiddenInGame = true;
	bIsEditorOnly = true;
	CastShadow = false;
}

FPrimitiveSceneProxy* UEvsHandleShapeComponent::CreateSceneProxy()
{
	return new EvsHandleDraw::FShapeProxy(this);
}

FBoxSphereBounds UEvsHandleShapeComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	const double R = FMath::Max3(ExtentCm.X, ExtentCm.Y, 300.0) * 1.5;
	const double RR = R + (GateAnglesDeg.Num() > 0 ? 800.0 : 0.0);
	return FBoxSphereBounds(FBox(FVector(-RR, -RR, -100.0), FVector(RR, RR, 100.0))).TransformBy(LocalToWorld);
}

AEvsHandleActor::AEvsHandleActor()
{
	Grip = CreateDefaultSubobject<USphereComponent>(TEXT("Grip"));
	Grip->SetSphereRadius(300.f);
	Grip->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Grip->SetCanEverAffectNavigation(false);
	Grip->bHiddenInGame = true;
	Grip->ShapeColor = FColor(255, 200, 60);
	SetRootComponent(Grip);
	Shape = CreateDefaultSubobject<UEvsHandleShapeComponent>(TEXT("Shape"));
	Shape->SetupAttachment(Grip);
	SetActorEnableCollision(false);
	SetCanBeDamaged(false);
	bIsEditorOnlyActor = true;
}

void AEvsHandleActor::Setup(EEvsHandleKind InKind, const FString& InId, int32 InIndex, const FVector2D& PosM, double YawDeg, double GroundZCm, const FVector2D& ExtentM)
{
	Kind = InKind;
	SemanticId = InId;
	PointIndex = InIndex;
	DocPosM = PosM;
	DocYawDeg = YawDeg;
	SetActorLocationAndRotation(FVector(PosM.X * 100.0, PosM.Y * 100.0, GroundZCm + 100.0), FRotator(0.0, YawDeg, 0.0));
	SetActorScale3D(FVector::OneVector);
	Grip->SetSphereRadius(Kind == EEvsHandleKind::Town ? 600.f : 300.f);
	Shape->Kind = Kind;
	Shape->ExtentCm = ExtentM * 100.0;
	Shape->Color = EvsHandleDraw::KindColor(Kind);
	Shape->MarkRenderStateDirty();
	Shape->UpdateBounds();
}

void AEvsHandleActor::SetGateAngles(const TArray<double>& AnglesDeg)
{
	Shape->GateAnglesDeg = AnglesDeg;
	Shape->MarkRenderStateDirty();
	Shape->UpdateBounds();
}

const TArray<double>& AEvsHandleActor::GetGateAngles() const
{
	return Shape->GateAnglesDeg;
}

#if WITH_EDITOR
void AEvsHandleActor::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	if (Event.ChangeType == EPropertyChangeType::Interactive)
	{
		return;	// スライダーを動かしている途中は出さない（05「取っ手」）
	}
	const FName Name = Event.GetMemberPropertyName();
	static const TSet<FName> Values = { GET_MEMBER_NAME_CHECKED(AEvsHandleActor, TownRadiusM), GET_MEMBER_NAME_CHECKED(AEvsHandleActor, TownLayout), GET_MEMBER_NAME_CHECKED(AEvsHandleActor, TownSeed), GET_MEMBER_NAME_CHECKED(AEvsHandleActor, TownBuildingQuota),
		GET_MEMBER_NAME_CHECKED(AEvsHandleActor, MountainRadiusM), GET_MEMBER_NAME_CHECKED(AEvsHandleActor, MountainPeakM), GET_MEMBER_NAME_CHECKED(AEvsHandleActor, ForestRadiusM), GET_MEMBER_NAME_CHECKED(AEvsHandleActor, ForestDensity),
		GET_MEMBER_NAME_CHECKED(AEvsHandleActor, RiverWidthM), GET_MEMBER_NAME_CHECKED(AEvsHandleActor, RiverDepthM), GET_MEMBER_NAME_CHECKED(AEvsHandleActor, ProtectKeepTerrain),
		GET_MEMBER_NAME_CHECKED(AEvsHandleActor, ProtectNoRoad), GET_MEMBER_NAME_CHECKED(AEvsHandleActor, ProtectNoVegetation), GET_MEMBER_NAME_CHECKED(AEvsHandleActor, ProtectNoBuilding) };
	if (!Values.Contains(Name))
	{
		return;
	}
	if (UEvsWorldEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UEvsWorldEditorSubsystem>() : nullptr)
	{
		Subsystem->ApplyHandleProperties(*this);
	}
}
#endif
