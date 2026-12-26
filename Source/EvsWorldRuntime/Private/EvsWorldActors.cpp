#include "EvsWorldActors.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "EvsGroundSubsystem.h"
#include "EvsMapImport.h"
#include "Components/DynamicMeshComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/MeshNormals.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Engine/World.h"
#include "Engine/CollisionProfile.h"

using UE::Geometry::FDynamicMesh3;
using UE::Geometry::FIndex3i;

// ---------------- UEvsGroundSubsystem ----------------

void UEvsGroundSubsystem::SetSampler(TSharedPtr<const FEvsTerrainSampler, ESPMode::ThreadSafe> InSampler)
{
	check(IsInGameThread());
	Sampler = MoveTemp(InSampler);
}

void UEvsGroundSubsystem::ClearSampler()
{
	check(IsInGameThread());
	Sampler.Reset();
	Grid.Reset();
	FloorDungeons.Reset();
}

void UEvsGroundSubsystem::SetFloorDungeons(const TArray<FEvsDungeonLayout>& Layouts, const TArray<double>& BaseZCmList)
{
	check(IsInGameThread());
	TSharedRef<TArray<FEvsFloorDungeon>, ESPMode::ThreadSafe> Found = MakeShared<TArray<FEvsFloorDungeon>, ESPMode::ThreadSafe>();
	for (int32 Index = 0; Index < Layouts.Num(); ++Index)
	{
		if (EvsDungeon::FloorCount(Layouts[Index]) > 1)
		{
			FEvsFloorDungeon Entry;
			Entry.Layout = Layouts[Index];
			Entry.BaseZCm = BaseZCmList.IsValidIndex(Index) ? BaseZCmList[Index] : 0.0;
			Found->Add(MoveTemp(Entry));
		}
	}
	FloorDungeons.Reset();
	if (Found->Num() > 0)
	{
		FloorDungeons = Found;
	}
}

bool UEvsGroundSubsystem::FindFloorSurface(double XCm, double YCm, double ReferenceZCm, int32& OutDungeonIndex, int32& OutFloor, double& OutHeightM) const
{
	if (!FloorDungeons.IsValid())
	{
		return false;
	}
	const FVector2D PosM(XCm * 0.01, YCm * 0.01);
	for (int32 Index = 0; Index < FloorDungeons->Num(); ++Index)
	{
		const FEvsFloorDungeon& Dungeon = (*FloorDungeons)[Index];
		if (EvsDungeon::ContainsM(Dungeon.Layout, PosM))
		{
			OutDungeonIndex = Index;
			return EvsDungeon::WalkSurfaceM(Dungeon.Layout, PosM, (ReferenceZCm - Dungeon.BaseZCm) * 0.01, OutHeightM, OutFloor);
		}
	}
	return false;
}

bool UEvsGroundSubsystem::GetFloorAt(double XCm, double YCm, double ReferenceZCm, int32& OutDungeonIndex, int32& OutFloor) const
{
	double HeightM = 0.0;
	return FindFloorSurface(XCm, YCm, ReferenceZCm, OutDungeonIndex, OutFloor, HeightM);
}

bool UEvsGroundSubsystem::GetUpperFloorZ(double XCm, double YCm, double ReferenceZCm, double& OutZCm) const
{
	int32 Index = 0;
	int32 Floor = 0;
	double HeightM = 0.0;
	if (!FindFloorSurface(XCm, YCm, ReferenceZCm, Index, Floor, HeightM) || HeightM <= 0.0)
	{
		return false;
	}
	OutZCm = (*FloorDungeons)[Index].BaseZCm + HeightM * 100.0;
	return true;
}

double UEvsGroundSubsystem::GetGroundZ(double XCm, double YCm, double ReferenceZCm) const
{
	double Z = 0.0;
	return GetUpperFloorZ(XCm, YCm, ReferenceZCm, Z) ? Z : GetGroundZ(XCm, YCm);
}

void UEvsGroundSubsystem::SetHeightGrid(TSharedPtr<const FEvsHeightGrid, ESPMode::ThreadSafe> InGrid)
{
	check(IsInGameThread());
	Grid = (InGrid.IsValid() && InGrid->IsValid()) ? MoveTemp(InGrid) : nullptr;
}

double UEvsGroundSubsystem::GetGroundZ(double XCm, double YCm) const
{
	double GroundCm = 0.0;
	if (const FEvsHeightGrid* Heights = Grid.Get())
	{
		GroundCm = Heights->Sample(XCm * 0.01, YCm * 0.01) * 100.0;
	}
	else if (const FEvsTerrainSampler* Terrain = Sampler.Get())
	{
		GroundCm = Terrain->BaseHeight(XCm * 0.01, YCm * 0.01) * 100.0;
	}
	for (const FEvsRaisedDeck& Deck : RaisedDecks)
	{
		double DeckM = 0.0;
		if (Deck.HeightAt(FVector2D(XCm * 0.01, YCm * 0.01), DeckM))
		{
			GroundCm = FMath::Max(GroundCm, DeckM * 100.0);
		}
	}
	return GroundCm;
}

void UEvsGroundSubsystem::SetRaisedDecks(const TArray<FEvsRaisedDeck>& InDecks)
{
	check(IsInGameThread());
	RaisedDecks = InDecks;
}

bool UEvsGroundSubsystem::IsOnRaisedDeck(double XCm, double YCm) const
{
	const FVector2D PosM(XCm * 0.01, YCm * 0.01);
	return RaisedDecks.ContainsByPredicate([&PosM](const FEvsRaisedDeck& Deck) { double Unused = 0.0; return Deck.HeightAt(PosM, Unused); });
}

bool UEvsGroundSubsystem::HasWaterRule() const
{
	return (Sampler.IsValid() && Sampler->GetMaskTerrain() != nullptr) || BarrierSegmentsM.Num() >= 2 || RefilledRivers.Num() > 0 || RemovedSpans.Num() > 0
		|| MountainRegions.ContainsByPredicate([this](const FEvsMountainRegion& R) { return !BrokenMountains.Contains(R.Id); });
}

void UEvsGroundSubsystem::SetMountainRegions(const TArray<FEvsMountainRegion>& InRegions)
{
	check(IsInGameThread());
	MountainRegions = InRegions;
	for (auto It = BrokenMountains.CreateIterator(); It; ++It)
	{
		const FString& Id = *It;
		if (!MountainRegions.ContainsByPredicate([&Id](const FEvsMountainRegion& R) { return R.Id == Id; })) { It.RemoveCurrent(); }
	}
}

bool UEvsGroundSubsystem::SetMountainBroken(const FString& Id, bool bBroken)
{
	check(IsInGameThread());
	if (!MountainRegions.ContainsByPredicate([&Id](const FEvsMountainRegion& R) { return R.Id == Id; }))
	{
		return false;
	}
	if (bBroken) { BrokenMountains.Add(Id); } else { BrokenMountains.Remove(Id); }
	return true;
}

bool UEvsGroundSubsystem::IsMountainBlockedAt(double XCm, double YCm) const
{
	const FVector2D P(XCm * 0.01, YCm * 0.01);
	for (const FEvsMountainRegion& Region : MountainRegions)
	{
		if (BrokenMountains.Contains(Region.Id))
		{
			continue;
		}
		bool bInside = false;
		const TArray<FVector2D>& Points = Region.PolygonM;
		for (int32 Index = 0, Last = Points.Num() - 1; Index < Points.Num(); Last = Index++)
		{
			const FVector2D& A = Points[Index];
			const FVector2D& B = Points[Last];
			if ((A.Y > P.Y) != (B.Y > P.Y) && P.X < (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y) + A.X)
			{
				bInside = !bInside;
			}
		}
		if (bInside)
		{
			return true;
		}
	}
	return false;
}

bool UEvsGroundSubsystem::EntersMountain(const FVector2D& FromCm, const FVector2D& ToCm) const
{
	if (MountainRegions.Num() == 0 || IsMountainBlockedAt(FromCm.X, FromCm.Y))
	{
		return false;
	}
	if (IsMountainBlockedAt(ToCm.X, ToCm.Y))
	{
		return true;
	}
	const FVector2D P = FromCm * 0.01;
	const FVector2D Q = ToCm * 0.01;
	const auto Cross = [](const FVector2D& U, const FVector2D& V) { return U.X * V.Y - U.Y * V.X; };
	for (const FEvsMountainRegion& Region : MountainRegions)
	{
		if (BrokenMountains.Contains(Region.Id))
		{
			continue;
		}
		const TArray<FVector2D>& Points = Region.PolygonM;
		for (int32 Index = 0, Last = Points.Num() - 1; Index < Points.Num(); Last = Index++)
		{
			const FVector2D& A = Points[Last];
			const FVector2D& B = Points[Index];
			if (((Cross(B - A, P - A) > 0.0) != (Cross(B - A, Q - A) > 0.0)) && ((Cross(Q - P, A - P) > 0.0) != (Cross(Q - P, B - P) > 0.0)))
			{
				return true;
			}
		}
	}
	return false;
}

void UEvsGroundSubsystem::SetStoryGeometry(const TArray<FEvsStoryRiver>& InRivers, const TArray<FEvsStoryBridge>& InBridges)
{
	check(IsInGameThread());
	StoryRivers = InRivers;
	StoryBridges = InBridges;
	// 世界に無くなった川・橋の印は消す。
	for (auto It = RefilledRivers.CreateIterator(); It; ++It)
	{
		if (!HasStoryRiver(*It)) { It.RemoveCurrent(); }
	}
	for (auto It = RemovedSpans.CreateIterator(); It; ++It)
	{
		if (!HasStoryBridgeSpan(*It)) { It.RemoveCurrent(); }
	}
}

bool UEvsGroundSubsystem::SetRiverRefilled(const FString& RiverId, bool bRefilled)
{
	check(IsInGameThread());
	if (!HasStoryRiver(RiverId))
	{
		return false;
	}
	if (bRefilled) { RefilledRivers.Add(RiverId); } else { RefilledRivers.Remove(RiverId); }
	return true;
}

bool UEvsGroundSubsystem::SetBridgeSpanRemoved(const FString& BridgeId, bool bRemoved)
{
	check(IsInGameThread());
	if (!HasStoryBridgeSpan(BridgeId))
	{
		return false;
	}
	if (bRemoved) { RemovedSpans.Add(BridgeId); } else { RemovedSpans.Remove(BridgeId); }
	return true;
}

bool UEvsGroundSubsystem::IsStoryWaterAt(double XCm, double YCm) const
{
	if (RefilledRivers.Num() == 0 && RemovedSpans.Num() == 0)
	{
		return false;
	}
	const FVector2D P(XCm * 0.01, YCm * 0.01);
	// 橋の線に対する位置：線に沿った距離 T［m］と、線からの横の距離。橋が短すぎるときは false。
	const auto Locate = [&P](const FEvsStoryBridge& Bridge, double& OutAlong, double& OutAcross, double& OutLength)
	{
		const FVector2D AB = Bridge.EndM - Bridge.StartM;
		OutLength = AB.Size();
		if (OutLength <= UE_KINDA_SMALL_NUMBER)
		{
			return false;
		}
		const FVector2D Dir = AB / OutLength;
		OutAlong = FVector2D::DotProduct(P - Bridge.StartM, Dir);
		OutAcross = FMath::Abs(FVector2D::DotProduct(P - Bridge.StartM, FVector2D(-Dir.Y, Dir.X)));
		return true;
	};
	// 外した橋の真ん中は、川の水が戻っていなくても入れない。
	for (const FEvsStoryBridge& Bridge : StoryBridges)
	{
		double Along = 0.0, Across = 0.0, Length = 0.0;
		if (Bridge.SpanM > 0.0 && RemovedSpans.Contains(Bridge.BridgeId) && Locate(Bridge, Along, Across, Length))
		{
			const FVector2D Dir = (Bridge.EndM - Bridge.StartM) / Length;
			const double A = FVector2D::DotProduct(Bridge.SpanStartM - Bridge.StartM, Dir);
			const double B = FVector2D::DotProduct(Bridge.SpanEndM - Bridge.StartM, Dir);
			if (Along >= FMath::Min(A, B) && Along <= FMath::Max(A, B) && Across <= Bridge.WidthM * 0.5 + BridgeEdgeM)
			{
				return true;
			}
		}
	}
	for (const FEvsStoryRiver& River : StoryRivers)
	{
		if (!RefilledRivers.Contains(River.RiverId) || River.PointsM.Num() < 2)
		{
			continue;
		}
		double Nearest = TNumericLimits<double>::Max();
		for (int32 Index = 0; Index + 1 < River.PointsM.Num() && Nearest > River.HalfWidthM; ++Index)
		{
			const FVector A(River.PointsM[Index], 0.0);
			const FVector B(River.PointsM[Index + 1], 0.0);
			Nearest = FMath::Min(Nearest, static_cast<double>(FMath::PointDistToSegment(FVector(P, 0.0), A, B)));
		}
		if (Nearest > River.HalfWidthM)
		{
			continue;
		}
		// 外していない橋の上（外した真ん中は上で済んでいる）は、水が戻っても通れる。
		bool bOnDeck = false;
		for (const FEvsStoryBridge& Bridge : StoryBridges)
		{
			double Along = 0.0, Across = 0.0, Length = 0.0;
			if (Bridge.RiverId == River.RiverId && Locate(Bridge, Along, Across, Length) && Along >= 0.0 && Along <= Length && Across <= Bridge.WidthM * 0.5 + BridgeEdgeM)
			{
				bOnDeck = true;
				break;
			}
		}
		if (!bOnDeck)
		{
			return true;
		}
	}
	return false;
}

void UEvsGroundSubsystem::SetBarrierSegments(const TArray<FVector2D>& InPairsM)
{
	check(IsInGameThread());
	BarrierSegmentsM = InPairsM;
	BarrierSegmentsM.SetNum(BarrierSegmentsM.Num() & ~1);
}

bool UEvsGroundSubsystem::IsNearBarrier(double XCm, double YCm) const
{
	const FVector P(XCm * 0.01, YCm * 0.01, 0.0);
	for (int32 Index = 0; Index + 1 < BarrierSegmentsM.Num(); Index += 2)
	{
		const FVector2D& A = BarrierSegmentsM[Index];
		const FVector2D& B = BarrierSegmentsM[Index + 1];
		// 外接矩形で先にふるう。
		if (P.X < FMath::Min(A.X, B.X) - BarrierBlockM || P.X > FMath::Max(A.X, B.X) + BarrierBlockM
			|| P.Y < FMath::Min(A.Y, B.Y) - BarrierBlockM || P.Y > FMath::Max(A.Y, B.Y) + BarrierBlockM)
		{
			continue;
		}
		if (FMath::PointDistToSegment(P, FVector(A, 0.0), FVector(B, 0.0)) < BarrierBlockM)
		{
			return true;
		}
	}
	return false;
}

bool UEvsGroundSubsystem::CrossesBarrier(const FVector2D& FromCm, const FVector2D& ToCm) const
{
	const FVector2D P = FromCm * 0.01;
	const FVector2D Q = ToCm * 0.01;
	const auto Cross = [](const FVector2D& U, const FVector2D& V) { return U.X * V.Y - U.Y * V.X; };
	for (int32 Index = 0; Index + 1 < BarrierSegmentsM.Num(); Index += 2)
	{
		const FVector2D& A = BarrierSegmentsM[Index];
		const FVector2D& B = BarrierSegmentsM[Index + 1];
		const double D1 = Cross(B - A, P - A);
		const double D2 = Cross(B - A, Q - A);
		const double D3 = Cross(Q - P, A - P);
		const double D4 = Cross(Q - P, B - P);
		if (((D1 > 0.0) != (D2 > 0.0)) && ((D3 > 0.0) != (D4 > 0.0)))
		{
			return true;
		}
	}
	return false;
}

bool UEvsGroundSubsystem::IsBarrierObstructing(const FVector2D& FromCm, const FVector2D& ToCm) const
{
	if (EntersMountain(FromCm, ToCm))
	{
		return true;	// 仲間が山ごしの道を選ばない
	}
	const FVector2D FromM = FromCm * 0.01;
	const FVector2D ToM = ToCm * 0.01;
	const double BlockSq = FMath::Square(BarrierBlockM);
	for (int32 Index = 0; Index + 1 < BarrierSegmentsM.Num(); Index += 2)
	{
		const FVector A(BarrierSegmentsM[Index], 0.0);
		const FVector B(BarrierSegmentsM[Index + 1], 0.0);
		if (FMath::Max(FromM.X, ToM.X) < FMath::Min(A.X, B.X) - BarrierBlockM
			|| FMath::Min(FromM.X, ToM.X) > FMath::Max(A.X, B.X) + BarrierBlockM
			|| FMath::Max(FromM.Y, ToM.Y) < FMath::Min(A.Y, B.Y) - BarrierBlockM
			|| FMath::Min(FromM.Y, ToM.Y) > FMath::Max(A.Y, B.Y) + BarrierBlockM)
		{
			continue;
		}
		FVector OnRoute, OnBarrier;
		FMath::SegmentDistToSegmentSafe(FVector(FromM, 0.0), FVector(ToM, 0.0), A, B, OnRoute, OnBarrier);
		if (FVector::DistSquared(OnRoute, OnBarrier) < BlockSq)
		{
			// 置かれた位置が列のすぐそばなら、線を渡らずに外へ出られる。
			if (FMath::PointDistToSegmentSquared(FVector(FromM, 0.0), A, B) >= BlockSq
				|| FMath::PointDistToSegmentSquared(FVector(ToM, 0.0), A, B) < BlockSq
				|| CrossesBarrier(FromCm, ToCm))
			{
				return true;
			}
		}
	}
	return false;
}

bool UEvsGroundSubsystem::IsBlockedAt(double XCm, double YCm) const
{
	return IsDeepWaterAt(XCm, YCm) || IsNearBarrier(XCm, YCm) || IsMountainBlockedAt(XCm, YCm);
}

bool UEvsGroundSubsystem::IsDeepWaterAt(double XCm, double YCm) const
{
	if (IsStoryWaterAt(XCm, YCm))
	{
		return true;	// 物語で戻った水と、外した橋の真ん中（DEC-321）。地形の塗り分けが無い世界でも効く
	}
	const FEvsMaskTerrain* MaskTerrain = Sampler.IsValid() ? Sampler->GetMaskTerrain() : nullptr;
	if (!MaskTerrain)
	{
		return false;
	}
	return MaskTerrain->IsBlockedWaterAt(XCm * 0.01, YCm * 0.01, GetGroundZ(XCm, YCm) * 0.01);
}

double UEvsGroundSubsystem::SeaDistanceM(double XCm, double YCm) const
{
	const FEvsMaskTerrain* MaskTerrain = Sampler.IsValid() ? Sampler->GetMaskTerrain() : nullptr;
	return MaskTerrain ? MaskTerrain->SeaDistanceM(XCm * 0.01, YCm * 0.01) : 1.0e6;
}

FVector2D UEvsGroundSubsystem::ClampMoveOutOfWater(const FVector2D& FromCm, const FVector2D& ToCm) const
{
	if (!HasWaterRule() || FVector2D::Distance(FromCm, ToCm) > WaterTeleportCm)
	{
		return ToCm;
	}
	if (IsBlockedAt(FromCm.X, FromCm.Y))
	{
		// すでに通れない所にいる（置かれた所が水や列のそば）なら閉じ込めない。ただし列の線そのものと、塞ぐ山へは越えさせない。
		return CrossesBarrier(FromCm, ToCm) || EntersMountain(FromCm, ToCm) ? FromCm : ToCm;
	}
	// 行き先が通れない所か、動きの線が倒木・大岩の列を横切るなら止める（一度の動きで列を飛び越えさせない）。
	const auto Blocked = [this, &FromCm](const FVector2D& To) { return IsBlockedAt(To.X, To.Y) || CrossesBarrier(FromCm, To) || EntersMountain(FromCm, To); };
	if (!Blocked(ToCm))
	{
		return ToCm;
	}
	const FVector2D OnlyX(ToCm.X, FromCm.Y);
	const FVector2D OnlyY(FromCm.X, ToCm.Y);
	const bool bXOk = !Blocked(OnlyX);
	const bool bYOk = !Blocked(OnlyY);
	if (bXOk && bYOk)
	{
		return FMath::Abs(ToCm.X - FromCm.X) >= FMath::Abs(ToCm.Y - FromCm.Y) ? OnlyX : OnlyY;
	}
	return bXOk ? OnlyX : (bYOk ? OnlyY : FromCm);
}

// ---------------- EvsVisual ----------------

UMaterialInstanceDynamic* EvsVisual::MakeColorMaterial(UObject* Outer, const FLinearColor& Color)
{
	// 仮の単色のマテリアル（06 の M_EvsFlat。Tools/make_materials.py で作る）。無ければエンジンの基本形のマテリアルに戻す。
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Evs/Materials/M_EvsFlat.M_EvsFlat"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Base)
	{
		Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	}
	if (!Base)
	{
		return nullptr;
	}
	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, Outer);
	if (Material)
	{
		Material->SetVectorParameterValue(TEXT("Color"), Color);
	}
	return Material;
}

namespace
{
	// 4 点の面を、指定した向きが表になるように足す。
	void AppendQuad(FDynamicMesh3& Mesh, const FVector3d& A, const FVector3d& B, const FVector3d& C, const FVector3d& D, const FVector3d& Outward)
	{
		const int32 IA = Mesh.AppendVertex(A);
		const int32 IB = Mesh.AppendVertex(B);
		const int32 IC = Mesh.AppendVertex(C);
		const int32 ID = Mesh.AppendVertex(D);
		// UE は左手系なので、面の表は (V2 - V0) × (V1 - V0) の向きになる。
		const FVector3d Normal = (C - A).Cross(B - A);
		if (Normal.Dot(Outward) >= 0.0)
		{
			Mesh.AppendTriangle(IA, IB, IC);
			Mesh.AppendTriangle(IA, IC, ID);
		}
		else
		{
			Mesh.AppendTriangle(IA, IC, IB);
			Mesh.AppendTriangle(IA, ID, IC);
		}
	}
}

void EvsVisual::AppendBox(FDynamicMesh3& Mesh, const FVector3d& Min, const FVector3d& Max)
{
	const FVector3d P000(Min.X, Min.Y, Min.Z), P100(Max.X, Min.Y, Min.Z), P110(Max.X, Max.Y, Min.Z), P010(Min.X, Max.Y, Min.Z);
	const FVector3d P001(Min.X, Min.Y, Max.Z), P101(Max.X, Min.Y, Max.Z), P111(Max.X, Max.Y, Max.Z), P011(Min.X, Max.Y, Max.Z);
	AppendQuad(Mesh, P000, P100, P110, P010, FVector3d(0, 0, -1));
	AppendQuad(Mesh, P001, P101, P111, P011, FVector3d(0, 0, 1));
	AppendQuad(Mesh, P000, P100, P101, P001, FVector3d(0, -1, 0));
	AppendQuad(Mesh, P010, P110, P111, P011, FVector3d(0, 1, 0));
	AppendQuad(Mesh, P000, P010, P011, P001, FVector3d(-1, 0, 0));
	AppendQuad(Mesh, P100, P110, P111, P101, FVector3d(1, 0, 0));
}

void EvsVisual::CommitWater(UDynamicMeshComponent* Component, FDynamicMesh3&& Mesh, const FLinearColor& Color, float Opacity)
{
	if (!Component)
	{
		return;
	}
	Mesh.EnableVertexNormals(FVector3f::UnitZ());
	UE::Geometry::FMeshNormals::QuickComputeVertexNormals(Mesh);
	Component->SetMesh(MoveTemp(Mesh));
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetCanEverAffectNavigation(false);
	Component->CastShadow = false;
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Evs/Materials/M_EvsWater.M_EvsWater"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (Base)
	{
		if (UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, Component))
		{
			Material->SetVectorParameterValue(TEXT("Color"), Color);
			Material->SetScalarParameterValue(TEXT("Opacity"), Opacity);
			Component->SetMaterial(0, Material);
		}
	}
	else if (UMaterialInstanceDynamic* Material = MakeColorMaterial(Component, Color))
	{
		Component->SetMaterial(0, Material);	// 【暫定】半透明のマテリアルが無いときは不透明の単色（成功を装わず記録に出す）
		UE_LOG(LogTemp, Warning, TEXT("M_EvsWater がありません。水面を不透明の単色で描きます（Tools/make_materials.py で作ってください）"));
	}
	Component->NotifyMeshUpdated();
}

void EvsVisual::CommitMesh(UDynamicMeshComponent* Component, FDynamicMesh3&& Mesh, const FLinearColor& Color, const FLinearColor* SecondColor)
{
	if (!Component)
	{
		return;
	}
	Mesh.EnableVertexNormals(FVector3f::UnitZ());
	UE::Geometry::FMeshNormals::QuickComputeVertexNormals(Mesh);
	Component->SetMesh(MoveTemp(Mesh));
	Component->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Component->SetComplexAsSimpleCollisionEnabled(true, true);
	if (UMaterialInstanceDynamic* Material = MakeColorMaterial(Component, Color))
	{
		Component->SetMaterial(0, Material);
	}
	if (SecondColor)
	{
		if (UMaterialInstanceDynamic* Material = MakeColorMaterial(Component, *SecondColor))
		{
			Component->SetMaterial(1, Material);
		}
	}
	Component->NotifyMeshUpdated();
}

// ---------------- AEvsWorldInfo ----------------

AEvsWorldInfo::AEvsWorldInfo()
{
	PrimaryActorTick.bCanEverTick = false;
}

void AEvsWorldInfo::SetTerrain(const FEvsTerrainSettings& InSettings, const TArray<FEvsMountainDef>& InMountains)
{
	TerrainSettings = InSettings;
	Mountains = InMountains;
	RegisterWithGroundSubsystem();
}

void AEvsWorldInfo::SetTerrainMask(const FEvsTerrainMask& InMask, double InWorldSizeM, const FEvsMaskTerrainSettings& InSettings)
{
	if (InMask.Width > 0 && InMask.Height > 0 && InMask.Classes.Num() == InMask.Width * InMask.Height && InWorldSizeM > 0.0)
	{
		MaskClasses = InMask.Classes;
		MaskWidth = InMask.Width;
		MaskHeight = InMask.Height;
		MaskWorldSizeM = InWorldSizeM;
		MaskSettings = InSettings;
	}
	else
	{
		MaskClasses.Reset();
		MaskWidth = 0;
		MaskHeight = 0;
		MaskWorldSizeM = 0.0;
		MaskSettings = FEvsMaskTerrainSettings();
	}
	RegisterWithGroundSubsystem();
}

bool AEvsWorldInfo::HasTerrainMask() const
{
	return MaskWidth > 0 && MaskHeight > 0 && MaskClasses.Num() == MaskWidth * MaskHeight && MaskWorldSizeM > 0.0;
}

void AEvsWorldInfo::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
	RegisterWithGroundSubsystem();
}

void AEvsWorldInfo::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>())
		{
			Ground->ClearSampler();
		}
	}
	Super::EndPlay(EndPlayReason);
}

void AEvsWorldInfo::RegisterWithGroundSubsystem()
{
	UWorld* World = GetWorld();
	if (!World || WorldId.IsEmpty())
	{
		return;
	}
	if (UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>())
	{
		FEvsMaskTerrainPtr MaskTerrain;
		if (HasTerrainMask())
		{
			// 画素の配列は UPROPERTY で持つので、計算に使う形（FEvsTerrainMask）へ移す。
			FEvsTerrainMask Mask;
			Mask.Width = MaskWidth;
			Mask.Height = MaskHeight;
			Mask.Classes = MaskClasses;
			MaskTerrain = EvsMapImport::MakeMaskTerrain(Mask, MaskWorldSizeM, MaskSettings);
		}
		// MaskTerrain が空なら、今までどおり楕円の山地で作る。
		Ground->SetSampler(MakeShared<const FEvsTerrainSampler, ESPMode::ThreadSafe>(TerrainSettings, Mountains, MaskTerrain));
		Ground->SetBarrierSegments(BarrierSegmentsM);
		Ground->SetStoryGeometry(StoryRivers, StoryBridges);	// 戻る水と外せる橋の真ん中（DEC-321）
		// 高さの表があれば、そちらを優先する（最終の地面と橋の上面。DEC-143）。
		if (GroundWidth > 1 && GroundHeight > 1 && GroundHeightsM.Num() == GroundWidth * GroundHeight)
		{
			TSharedRef<FEvsHeightGrid, ESPMode::ThreadSafe> Heights = MakeShared<FEvsHeightGrid, ESPMode::ThreadSafe>();
			Heights->OriginXM = GroundOriginM.X;
			Heights->OriginYM = GroundOriginM.Y;
			Heights->CellM = GroundCellM;
			Heights->Width = GroundWidth;
			Heights->Height = GroundHeight;
			Heights->HeightsM = GroundHeightsM;
			Ground->SetHeightGrid(Heights);
		}
	}
}

// ---------------- AEvsTerrainActor ----------------

AEvsTerrainActor::AEvsTerrainActor()
{
	PrimaryActorTick.bCanEverTick = false;
	MeshComponent = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("Mesh"));
	SetRootComponent(MeshComponent);
}

void AEvsTerrainActor::Build(const FEvsTerrainSampler& Sampler, double CenterXM, double CenterYM, double SizeM, double CellM)
{
	const int32 Cells = FMath::Max(1, FMath::RoundToInt32(SizeM / FMath::Max(0.5, CellM)));
	const double Step = SizeM / Cells;
	const double MinX = CenterXM - SizeM * 0.5;
	const double MinY = CenterYM - SizeM * 0.5;
	const int32 Row = Cells + 1;

	FDynamicMesh3 Mesh;
	for (int32 IY = 0; IY <= Cells; ++IY)
	{
		for (int32 IX = 0; IX <= Cells; ++IX)
		{
			const double X = MinX + IX * Step;
			const double Y = MinY + IY * Step;
			Mesh.AppendVertex(FVector3d(X * 100.0, Y * 100.0, Sampler.BaseHeight(X, Y) * 100.0));
		}
	}
	for (int32 IY = 0; IY < Cells; ++IY)
	{
		for (int32 IX = 0; IX < Cells; ++IX)
		{
			const int32 V00 = IY * Row + IX;
			const int32 V10 = V00 + 1;
			const int32 V01 = V00 + Row;
			const int32 V11 = V01 + 1;
			// 上向きが表になる順（左手系）。
			Mesh.AppendTriangle(V00, V01, V10);
			Mesh.AppendTriangle(V10, V01, V11);
		}
	}
	EvsVisual::CommitMesh(MeshComponent, MoveTemp(Mesh), FLinearColor(0.20f, 0.42f, 0.16f));
}

// ---------------- AEvsGeneratedActor ----------------

AEvsGeneratedActor::AEvsGeneratedActor()
{
	PrimaryActorTick.bCanEverTick = false;
	MeshComponent = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("Mesh"));
	SetRootComponent(MeshComponent);
}

void AEvsGeneratedActor::BuildSolidBox(const FVector& SizeM, const FLinearColor& Color)
{
	FDynamicMesh3 Mesh;
	const FVector3d Half(SizeM.X * 50.0, SizeM.Y * 50.0, 0.0);
	EvsVisual::AppendBox(Mesh, FVector3d(-Half.X, -Half.Y, 0.0), FVector3d(Half.X, Half.Y, SizeM.Z * 100.0));
	EvsVisual::CommitMesh(MeshComponent, MoveTemp(Mesh), Color);
}

void AEvsGeneratedActor::BuildFacets(const TArray<FVector>& CornersCm, const FLinearColor& Color)
{
	FDynamicMesh3 Mesh;
	for (int32 I = 0; I + 2 < CornersCm.Num(); I += 3)
	{
		const int32 A = Mesh.AppendVertex(FVector3d(CornersCm[I]));
		const int32 B = Mesh.AppendVertex(FVector3d(CornersCm[I + 1]));
		const int32 C = Mesh.AppendVertex(FVector3d(CornersCm[I + 2]));
		Mesh.AppendTriangle(A, B, C);
	}
	EvsVisual::CommitMesh(MeshComponent, MoveTemp(Mesh), Color);
}

void AEvsGeneratedActor::BuildBridge(double LengthM, double WidthM, double StartGroundCm, double EndGroundCm, const TArray<FVector2D>& PiersCm, const FLinearColor& Color)
{
	BuildBridgePart(LengthM, WidthM, StartGroundCm, EndGroundCm, PiersCm, Color, 0.0, EEvsBridgePart::Whole);
}

void AEvsGeneratedActor::BuildBridgePart(double LengthM, double WidthM, double StartGroundCm, double EndGroundCm, const TArray<FVector2D>& PiersCm, const FLinearColor& Color, double SpanM, EEvsBridgePart Part)
{
	const double HX = LengthM * 50.0;
	const double HY = WidthM * 50.0;
	const double Deck = 50.0;		// 橋面の板の厚さ
	const double Rail = 30.0;		// 欄干の厚さ
	const double RailH = 100.0;		// 欄干の高さ
	const double Abut = FMath::Min(400.0, HX);	// 橋台の長さ
	const double SpanHalf = FMath::Clamp(SpanM * 50.0, 0.0, FMath::Max(0.0, HX - Abut));	// 外せる真ん中の半分（橋台には食い込ませない）
	// 橋面・欄干を作る長さの範囲（橋の中央が 0。cm）。
	TArray<TPair<double, double>> Ranges;
	switch (Part)
	{
	case EEvsBridgePart::Ends:
		Ranges.Add(TPair<double, double>(-HX, -SpanHalf));
		Ranges.Add(TPair<double, double>(SpanHalf, HX));
		break;
	case EEvsBridgePart::Span:
		Ranges.Add(TPair<double, double>(-SpanHalf, SpanHalf));
		break;
	default:
		Ranges.Add(TPair<double, double>(-HX, HX));
		break;
	}
	FDynamicMesh3 Mesh;
	for (const TPair<double, double>& Range : Ranges)
	{
		if (Range.Value - Range.Key < 1.0)
		{
			continue;
		}
		EvsVisual::AppendBox(Mesh, FVector3d(Range.Key, -HY, -Deck), FVector3d(Range.Value, HY, 0.0));
		EvsVisual::AppendBox(Mesh, FVector3d(Range.Key, -HY, 0.0), FVector3d(Range.Value, -HY + Rail, RailH));
		EvsVisual::AppendBox(Mesh, FVector3d(Range.Key, HY - Rail, 0.0), FVector3d(Range.Value, HY, RailH));
	}
	if (Part != EEvsBridgePart::Span)	// 橋台は両端の側
	{
		if (StartGroundCm < -Deck - 1.0)
		{
			EvsVisual::AppendBox(Mesh, FVector3d(-HX, -HY, StartGroundCm), FVector3d(-HX + Abut, HY, -Deck));
		}
		if (EndGroundCm < -Deck - 1.0)
		{
			EvsVisual::AppendBox(Mesh, FVector3d(HX - Abut, -HY, EndGroundCm), FVector3d(HX, HY, -Deck));
		}
	}
	for (const FVector2D& Pier : PiersCm)
	{
		const bool bInSpan = FMath::Abs(Pier.X) <= SpanHalf + 1.0;	// 真ん中の木組みの橋脚は、真ん中の側
		if (Part == EEvsBridgePart::Whole || (Part == EEvsBridgePart::Span) == bInSpan)
		{
			if (Pier.Y < -Deck - 1.0)
			{
				EvsVisual::AppendBox(Mesh, FVector3d(Pier.X - 50.0, -HY + 50.0, Pier.Y), FVector3d(Pier.X + 50.0, HY - 50.0, -Deck));
			}
		}
	}
	EvsVisual::CommitMesh(MeshComponent, MoveTemp(Mesh), Color);
}

void AEvsGeneratedActor::BuildBuilding(const FVector& SizeM, const FEvsBuildingShape& Shape, const FLinearColor& Color)
{
	// cm に直す。X は奥行、Y は幅、正面は +X。
	const double HX = SizeM.X * 50.0;
	const double HY = SizeM.Y * 50.0;
	const double Top = SizeM.Z * 100.0;
	const double Wall = Shape.WallThicknessM * 100.0;
	const double Floor = Shape.FloorHeightM * 100.0;
	const double RoofBottom = Top - Wall;
	const double DoorHalf = FMath::Min(Shape.DoorWidthM * 50.0, HY - Wall);
	const double DoorTop = FMath::Min(Floor + Shape.DoorHeightM * 100.0, RoofBottom);

	FDynamicMesh3 Mesh;
	// 床（地面から床の高さまで）。扉の敷居はこの段差になる。
	EvsVisual::AppendBox(Mesh, FVector3d(-HX, -HY, 0.0), FVector3d(HX, HY, Floor));
	// 背面（-X）と両側面（±Y）。
	EvsVisual::AppendBox(Mesh, FVector3d(-HX, -HY, Floor), FVector3d(-HX + Wall, HY, RoofBottom));
	EvsVisual::AppendBox(Mesh, FVector3d(-HX + Wall, -HY, Floor), FVector3d(HX - Wall, -HY + Wall, RoofBottom));
	EvsVisual::AppendBox(Mesh, FVector3d(-HX + Wall, HY - Wall, Floor), FVector3d(HX - Wall, HY, RoofBottom));
	// 正面（+X）：扉の左右と、扉の上。
	EvsVisual::AppendBox(Mesh, FVector3d(HX - Wall, -HY, Floor), FVector3d(HX, -DoorHalf, RoofBottom));
	EvsVisual::AppendBox(Mesh, FVector3d(HX - Wall, DoorHalf, Floor), FVector3d(HX, HY, RoofBottom));
	if (DoorTop < RoofBottom)
	{
		EvsVisual::AppendBox(Mesh, FVector3d(HX - Wall, -DoorHalf, DoorTop), FVector3d(HX, DoorHalf, RoofBottom));
	}
	// 平らな屋根（濃い灰。マテリアルの番号 1。06「形の作り方」）。
	const int32 RoofFirst = Mesh.MaxTriangleID();
	EvsVisual::AppendBox(Mesh, FVector3d(-HX, -HY, RoofBottom), FVector3d(HX, HY, Top));
	Mesh.EnableAttributes();
	Mesh.Attributes()->EnableMaterialID();
	UE::Geometry::FDynamicMeshMaterialAttribute* MaterialIds = Mesh.Attributes()->GetMaterialID();
	for (const int32 Tri : Mesh.TriangleIndicesItr())
	{
		MaterialIds->SetValue(Tri, Tri >= RoofFirst ? 1 : 0);
	}
	const FLinearColor RoofColor(0.18f, 0.18f, 0.20f);
	EvsVisual::CommitMesh(MeshComponent, MoveTemp(Mesh), Color, &RoofColor);
}

void AEvsGeneratedActor::BuildCastle(const FVector& SizeM, const FLinearColor& Color)
{
	// 単位は m で組み、AppendBox へ渡すときに cm へ直す。X は奥行、Y は幅、正面は +X。
	// 底面の幅 SizeM.Y は、本体（幅 30m）と右の脇の坂（幅 4m）と左の余白を含む。本体の壁は幅の中心から EvsCastle::KeepHalfWidthM の所。
	const double HX = SizeM.X * 0.5;
	const double HY = EvsCastle::KeepHalfWidthM;
	const double Top = SizeM.Z;
	const double KeepFront = HX - EvsCastle::StairLengthM;	// 本体の正面の壁の位置
	const double Podium = EvsCastle::PodiumM;	// 本体の床の高さ（階段の上と同じ）
	const double Wall = 1.0;	// 城の壁は厚い
	const double RoofBottom = Top - 4.0;
	const double StairHalf = EvsCastle::StairHalfWidthM;
	const double TowerSize = 6.0;

	FDynamicMesh3 Mesh;
	auto Box = [&Mesh](double X0, double Y0, double Z0, double X1, double Y1, double Z1)
	{
		EvsVisual::AppendBox(Mesh, FVector3d(X0 * 100.0, Y0 * 100.0, Z0 * 100.0), FVector3d(X1 * 100.0, Y1 * 100.0, Z1 * 100.0));
	};

	// 土台（本体の下。床の高さまで詰める）。
	Box(-HX, -HY, 0.0, KeepFront, HY, Podium);
	// 階段：正面の縁から本体へ向かって 1 段ずつ高くなる。両脇に低い袖壁。
	for (int32 Step = 1; Step <= EvsCastle::StairSteps; ++Step)
	{
		const double X0 = HX - Step;
		const double X1 = X0 + 1.0;
		const double H = Step * EvsCastle::StepRiseM;
		Box(X0, -StairHalf, 0.0, X1, StairHalf, H);
		Box(X0, -StairHalf - 1.0, 0.0, X1, -StairHalf, H + 0.8);
		Box(X0, StairHalf, 0.0, X1, StairHalf + 1.0, H + 0.8);
	}
	// 脇の坂：本体の右の側面に沿い、正面の縁（地面）から奥へ上る。1m ごとの小さな段で近似し（歩く面の高さの表は滑らかな斜面）、
	// 上りきった先は荷入れ口の前の平らな踊り場。
	const double RampY1 = HY + EvsCastle::RampWidthM;
	const int32 RampSlices = FMath::CeilToInt32(EvsCastle::RampSlopeLengthM);
	for (int32 Slice = 0; Slice < RampSlices; ++Slice)
	{
		const double X1 = HX - Slice;
		const double X0 = FMath::Max(X1 - 1.0, HX - EvsCastle::RampSlopeLengthM);
		Box(X0, HY, 0.0, X1, RampY1, EvsCastle::RampHeightM((HX - X0 + HX - X1) * 0.5));
	}
	Box(HX - EvsCastle::CargoGateFromFrontM - EvsCastle::RampLandingBackM, HY, 0.0, HX - EvsCastle::RampSlopeLengthM, RampY1, Podium);
	// 本体の壁：背面・両側面・正面（城門の開口あり）。
	Box(-HX, -HY, Podium, -HX + Wall, HY, RoofBottom);
	Box(-HX + Wall, -HY, Podium, KeepFront - Wall, -HY + Wall, RoofBottom);
	// 右の側面（+Y）は、荷入れ口（脇の坂の踊り場の先）の開口を空ける。
	const double CargoX0 = HX - EvsCastle::CargoGateFromFrontM - EvsCastle::CargoGateHalfWidthM;
	const double CargoX1 = HX - EvsCastle::CargoGateFromFrontM + EvsCastle::CargoGateHalfWidthM;
	Box(-HX + Wall, HY - Wall, Podium, CargoX0, HY, RoofBottom);
	Box(CargoX1, HY - Wall, Podium, KeepFront - Wall, HY, RoofBottom);
	Box(CargoX0, HY - Wall, Podium + EvsCastle::CargoGateHeightM, CargoX1, HY, RoofBottom);
	Box(KeepFront - Wall, -HY, Podium, KeepFront, -EvsCastle::GateHalfWidthM, RoofBottom);
	Box(KeepFront - Wall, EvsCastle::GateHalfWidthM, Podium, KeepFront, HY, RoofBottom);
	Box(KeepFront - Wall, -EvsCastle::GateHalfWidthM, Podium + EvsCastle::GateHeightM, KeepFront, EvsCastle::GateHalfWidthM, RoofBottom);
	// 正面の両隅の塔（城門より外側）。
	Box(KeepFront - TowerSize, -HY, Podium, KeepFront, -HY + TowerSize, Top - 1.0);
	Box(KeepFront - TowerSize, HY - TowerSize, Podium, KeepFront, HY, Top - 1.0);
	// 塔の胸壁（四隅の小さな突起）。
	for (const double CenterY : { -HY + TowerSize * 0.5, HY - TowerSize * 0.5 })
	{
		for (const double DX : { -TowerSize * 0.5, TowerSize * 0.5 - 1.0 })
		{
			for (const double DY : { -TowerSize * 0.5, TowerSize * 0.5 - 1.0 })
			{
				Box(KeepFront - TowerSize * 0.5 + DX, CenterY + DY, Top - 1.0, KeepFront - TowerSize * 0.5 + DX + 1.0, CenterY + DY + 1.0, Top);
			}
		}
	}
	// 屋根（濃い灰。マテリアルの番号 1）と、屋根の縁の胸壁（2m おき）。
	const int32 RoofFirst = Mesh.MaxTriangleID();
	Box(-HX, -HY, RoofBottom, KeepFront, HY, RoofBottom + 1.0);
	for (double Y = -HY; Y + 1.0 <= HY + 1e-6; Y += 2.0)
	{
		Box(-HX, Y, RoofBottom + 1.0, -HX + 1.0, Y + 1.0, RoofBottom + 2.0);
	}
	for (double X = -HX + 2.0; X + 1.0 <= KeepFront - TowerSize; X += 2.0)
	{
		Box(X, -HY, RoofBottom + 1.0, X + 1.0, -HY + 1.0, RoofBottom + 2.0);
		Box(X, HY - 1.0, RoofBottom + 1.0, X + 1.0, HY, RoofBottom + 2.0);
	}
	Mesh.EnableAttributes();
	Mesh.Attributes()->EnableMaterialID();
	UE::Geometry::FDynamicMeshMaterialAttribute* MaterialIds = Mesh.Attributes()->GetMaterialID();
	for (const int32 Tri : Mesh.TriangleIndicesItr())
	{
		MaterialIds->SetValue(Tri, Tri >= RoofFirst ? 1 : 0);
	}
	const FLinearColor RoofColor(0.18f, 0.18f, 0.20f);
	EvsVisual::CommitMesh(MeshComponent, MoveTemp(Mesh), Color, &RoofColor);
}

void AEvsGeneratedActor::BuildGrandStair(const FVector& SizeM, const FLinearColor& Color)
{
	// 単位は m で組み、AppendBox へ渡すときに cm へ直す。X は奥行、Y は幅、正面は +X。底面の中心が原点。
	const double HX = SizeM.X * 0.5;
	const double LandingFront = HX - EvsGrandStair::StairLengthM;	// 踊り場の正面の縁（石段の上の端）
	const double LandingHalf = EvsGrandStair::LandingHalfWidthM;
	const double StairHalf = EvsGrandStair::StairHalfWidthM;
	const double Podium = EvsGrandStair::PodiumM;

	FDynamicMesh3 Mesh;
	auto Box = [&Mesh](double X0, double Y0, double Z0, double X1, double Y1, double Z1)
	{
		EvsVisual::AppendBox(Mesh, FVector3d(X0 * 100.0, Y0 * 100.0, Z0 * 100.0), FVector3d(X1 * 100.0, Y1 * 100.0, Z1 * 100.0));
	};

	// 踊り場の台（地面から踊り場の高さまで詰める）。奥の縁は上の街道へ続くので、壁は立てない。
	Box(-HX, -LandingHalf, 0.0, LandingFront, LandingHalf, Podium);
	// 石段：正面の縁から踊り場へ向かって 1 段ずつ高くなる。両脇に低い袖壁。
	for (int32 Step = 1; Step <= EvsGrandStair::StairSteps; ++Step)
	{
		const double X0 = HX - Step;
		const double X1 = X0 + 1.0;
		const double H = Step * EvsGrandStair::StepRiseM;
		Box(X0, -StairHalf, 0.0, X1, StairHalf, H);
		Box(X0, -LandingHalf, 0.0, X1, -StairHalf, H + 0.6);
	}
	// 荷車坂：踊り場の右の脇に沿い、正面の縁（地面）から奥へ上る。1m ごとの小さな段で近似し（歩く面の高さの表は滑らかな斜面）、上りきった先は踊り場と同じ高さ。
	const double RampY1 = LandingHalf + EvsGrandStair::RampWidthM;
	const int32 RampSlices = FMath::CeilToInt32(EvsGrandStair::RampSlopeLengthM);
	for (int32 Slice = 0; Slice < RampSlices; ++Slice)
	{
		const double X1 = HX - Slice;
		const double X0 = FMath::Max(X1 - 1.0, HX - EvsGrandStair::RampSlopeLengthM);
		Box(X0, LandingHalf, 0.0, X1, RampY1, EvsGrandStair::RampHeightM((HX - X0 + HX - X1) * 0.5));
	}
	Box(-HX, LandingHalf, 0.0, HX - EvsGrandStair::RampSlopeLengthM, RampY1, Podium);
	EvsVisual::CommitMesh(MeshComponent, MoveTemp(Mesh), Color);
}

void AEvsGeneratedActor::BuildVegetation(const TArray<FVegLayer>& InLayers)
{
	UMaterialInterface* BaseMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	for (const FVegLayer& Layer : InLayers)
	{
		if (Layer.Instances.Num() == 0 || !Layer.Mesh)
		{
			continue;
		}
		UHierarchicalInstancedStaticMeshComponent* Component = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, Layer.Name);
		Component->SetStaticMesh(Layer.Mesh);
		Component->SetupAttachment(GetRootComponent());
		Component->SetMobility(EComponentMobility::Movable);	// 根の部品（動的メッシュ）に合わせる
		Component->SetCollisionEnabled(Layer.bCollision ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
		if (Layer.bTint && BaseMaterial)
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, Component);
			Material->SetVectorParameterValue(TEXT("Color"), Layer.Color);
			Component->SetMaterial(0, Material);
		}
		Component->RegisterComponent();
		AddInstanceComponent(Component);
		Component->AddInstances(Layer.Instances, false, true);
	}
}

USkeletalMesh* EvsVisual::LoadMannequin(bool bQuinn)
{
	return LoadObject<USkeletalMesh>(nullptr, bQuinn
		? TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple")
		: TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
}

UAnimSequence* EvsVisual::LoadMannequinAnim(const TCHAR* Name)
{
	const FString N(Name);
	const TCHAR* Path = N == TEXT("Walk") ? TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Walk/MF_Unarmed_Walk_Fwd.MF_Unarmed_Walk_Fwd")
		: N == TEXT("Attack1") ? TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_01.MM_Attack_01")
		: N == TEXT("Attack2") ? TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_02.MM_Attack_02")
		: N == TEXT("Attack3") ? TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_03.MM_Attack_03")
		: N == TEXT("AttackCharged") ? TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Attack/MM_ChargedAttack.MM_ChargedAttack")
		: N == TEXT("Jog") ? TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Jog/MF_Unarmed_Jog_Fwd.MF_Unarmed_Jog_Fwd")
		// よける動き（DEC-213）。【仮】後ろへ下がる走りの動きで代える（よけ専用の素材が無いため）。
		: N == TEXT("Dodge") ? TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Jog/MF_Unarmed_Jog_Bwd.MF_Unarmed_Jog_Bwd")
		// 倒れる動き（DEC-345）。【仮】前へ倒れる 1 本だけを使う。
		: N == TEXT("Death") ? TEXT("/Game/Characters/Mannequins/Anims/Death/MM_Death_Front_01.MM_Death_Front_01")
		: TEXT("/Game/Characters/Mannequins/Anims/Unarmed/MM_Idle.MM_Idle");
	return LoadObject<UAnimSequence>(nullptr, Path);
}

const TCHAR* EvsVisual::PickLocomotionAnim(float SpeedCmPerSec)
{
	return SpeedCmPerSec < IdleBelowCm ? TEXT("Idle") : SpeedCmPerSec < JogFromCm ? TEXT("Walk") : TEXT("Jog");
}

UMaterialInstanceDynamic* EvsVisual::MakeWaterMaterial(UObject* Outer, const FLinearColor& Color, float Opacity)
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Evs/Materials/M_EvsWater.M_EvsWater"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (Base)
	{
		if (UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, Outer))
		{
			Material->SetVectorParameterValue(TEXT("Color"), Color);
			Material->SetScalarParameterValue(TEXT("Opacity"), Opacity);
			return Material;
		}
	}
	UE_LOG(LogTemp, Warning, TEXT("M_EvsWater がありません。半透明の面を不透明の単色で描きます（Tools/make_materials.py で作ってください）"));
	return MakeColorMaterial(Outer, Color);
}
