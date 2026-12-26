#include "EvsSpecialTerrain.h"
#include "EvsFooting.h"

FName EvsSpecialTerrain::LavaWardItem()
{
	return FName(TEXT("key_salamander_no_kawa"));
}

FName EvsSpecialTerrain::QuicksandWardItem()
{
	return FName(TEXT("key_mahou_no_kutsu"));
}

const FEvsQuicksandDef* EvsSpecialTerrain::QuicksandSwallowing(const FEvsSpecialTerrainFile& File, const FString& WorldId, const FVector2D& PosM, bool bWarded)
{
	return bWarded ? nullptr : QuicksandAt(File, WorldId, PosM);
}

bool EvsSpecialTerrain::Validate(const FEvsSpecialTerrainFile& File, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> Ids;
	for (const FEvsQuicksandDef& Sand : File.Quicksands)
	{
		const FString Owner = Sand.Id.IsNone() ? FString(TEXT("（ID なし）")) : Sand.Id.ToString();
		bool bAlready = false;
		Ids.Add(Sand.Id, &bAlready);
		if (Sand.Id.IsNone() || bAlready)
		{
			OutErrors.Add(FString::Printf(TEXT("流砂の ID が空か重複しています: %s"), *Owner));
		}
		if (Sand.World.IsEmpty() || Sand.Town.IsEmpty())
		{
			OutErrors.Add(FString::Printf(TEXT("流砂 %s の world（世界の ID）と town（運ばれる先の町）を書いてください"), *Owner));
		}
		if (Sand.Polygon.Num() < 3)
		{
			OutErrors.Add(FString::Printf(TEXT("流砂 %s の polygon は点を 3 つ以上にしてください（いまは %d 個）"), *Owner, Sand.Polygon.Num()));
		}
	}
	TSet<FString> FogWorlds;
	for (const FEvsFogSeaDef& Fog : File.FogSeas)
	{
		bool bAlready = false;
		FogWorlds.Add(Fog.World, &bAlready);
		if (Fog.World.IsEmpty() || bAlready || !(Fog.InsideHalfM > 0.0))
		{
			OutErrors.Add(FString::Printf(TEXT("霧の海（世界「%s」）は、世界ごとに 1 つ、insideHalfM を 0 より大きくしてください"), *Fog.World));
		}
		for (const FEvsFogBox& Box : Fog.Boxes)
		{
			if (!(Box.MinX < Box.MaxX) || !(Box.MinY < Box.MaxY) || FMath::Max(FMath::Max(-Box.MinX, Box.MaxX), FMath::Max(-Box.MinY, Box.MaxY)) > Fog.InsideHalfM)
			{
				OutErrors.Add(FString::Printf(TEXT("霧の海（世界「%s」）の boxes は、min を max より小さくし、insideHalfM の内側に収めてください"), *Fog.World));
			}
		}
		if (!Fog.Until.IsNone() && !Fog.Until.ToString().StartsWith(TEXT("story.")))
		{
			OutErrors.Add(FString::Printf(TEXT("霧の海（世界「%s」）の until は story. で始まる印にしてください: %s"), *Fog.World, *Fog.Until.ToString()));
		}
	}
	return OutErrors.Num() == Before;
}

int32 EvsSpecialTerrain::LavaDamage(double Seconds, bool bWarded, double& Carry)
{
	if (bWarded || Seconds <= 0.0)
	{
		Carry = 0.0;
		return 0;
	}
	Carry += Seconds * LavaDamagePerSec;
	const int32 Whole = FMath::FloorToInt32(Carry);
	Carry -= Whole;
	return Whole;
}

FName EvsSpecialTerrain::QuicksandCarriedFlag()
{
	return FName(TEXT("terrain.quicksand"));
}

int32 EvsSpecialTerrain::HeatDamage(double Seconds, bool bWarded, double& Carry)
{
	if (bWarded || Seconds <= 0.0)
	{
		Carry = 0.0;
		return 0;
	}
	Carry += Seconds * HeatDamagePerSec;
	const int32 Whole = FMath::FloorToInt32(Carry);
	Carry -= Whole;
	return Whole;
}

FBox2D EvsSpecialTerrain::HeatBoxFor(const FBox2D& LavaBox, double CellM)
{
	return LavaBox.ExpandBy(FMath::Max(0.0, CellM));
}

EvsSpecialTerrain::ELavaZone EvsSpecialTerrain::LavaZoneAt(const TArray<FBox2D>& LavaBoxes, const TArray<FBox2D>& HeatBoxes, const FVector2D& PosM)
{
	if (LavaBoxes.ContainsByPredicate([&PosM](const FBox2D& Box) { return Box.IsInside(PosM); }))
	{
		return ELavaZone::Lava;
	}
	if (HeatBoxes.ContainsByPredicate([&PosM](const FBox2D& Box) { return Box.IsInside(PosM); }))
	{
		return ELavaZone::Heat;
	}
	return ELavaZone::None;
}

const FEvsQuicksandDef* EvsSpecialTerrain::QuicksandAt(const FEvsSpecialTerrainFile& File, const FString& WorldId, const FVector2D& PosM)
{
	for (const FEvsQuicksandDef& Sand : File.Quicksands)
	{
		if (Sand.World != WorldId || Sand.Polygon.Num() < 3)
		{
			continue;
		}
		TArray<FVector2D> Polygon;
		for (const FEvsFootingPoint& P : Sand.Polygon)
		{
			Polygon.Add(FVector2D(P.X, P.Y));
		}
		if (EvsFooting::PointInPolygon(Polygon, PosM))
		{
			return &Sand;
		}
	}
	return nullptr;
}

FVector2D EvsSpecialTerrain::OutskirtsM(const FVector2D& TownCenterM, double TownRadiusM, const FVector2D& FromM)
{
	FVector2D Dir = FromM - TownCenterM;
	Dir = Dir.SizeSquared() > KINDA_SMALL_NUMBER ? Dir.GetSafeNormal() : FVector2D(-1.0, 0.0);
	return TownCenterM + Dir * (TownRadiusM + OutskirtsOutsideM);
}

const FEvsFogSeaDef* EvsSpecialTerrain::FogSeaFor(const FEvsSpecialTerrainFile& File, const FString& WorldId)
{
	return File.FogSeas.FindByPredicate([&WorldId](const FEvsFogSeaDef& Fog) { return Fog.World == WorldId; });
}

bool EvsSpecialTerrain::IsFogLifted(const FEvsFogSeaDef& Fog, TFunctionRef<bool(FName)> HasFlag)
{
	return !Fog.Until.IsNone() && HasFlag(Fog.Until);
}

namespace
{
	// いま進める海の四角。
	TArray<FBox2D> EvsFogInside(const FEvsFogSeaDef& Fog, bool bLifted)
	{
		TArray<FBox2D> Out;
		if (!bLifted)
		{
			for (const FEvsFogBox& Box : Fog.Boxes)
			{
				Out.Add(FBox2D(FVector2D(Box.MinX, Box.MinY), FVector2D(Box.MaxX, Box.MaxY)));
			}
		}
		if (Out.Num() == 0)
		{
			Out.Add(FBox2D(FVector2D(-Fog.InsideHalfM, -Fog.InsideHalfM), FVector2D(Fog.InsideHalfM, Fog.InsideHalfM)));
		}
		return Out;
	}

	bool EvsFogContains(const FBox2D& Box, const FVector2D& PosM)
	{
		return PosM.X >= Box.Min.X && PosM.X <= Box.Max.X && PosM.Y >= Box.Min.Y && PosM.Y <= Box.Max.Y;
	}
}

bool EvsSpecialTerrain::OutsideFogLine(const FEvsFogSeaDef& Fog, const FVector2D& PosM, bool bLifted)
{
	return Fog.InsideHalfM > 0.0 && !EvsFogInside(Fog, bLifted).ContainsByPredicate([&PosM](const FBox2D& Box) { return EvsFogContains(Box, PosM); });
}

FVector2D EvsSpecialTerrain::PushBackFromFog(const FEvsFogSeaDef& Fog, const FVector2D& PosM, bool bLifted, double PushInM)
{
	FVector2D Best = PosM;
	double BestDistance = TNumericLimits<double>::Max();
	for (const FBox2D& Box : EvsFogInside(Fog, bLifted))
	{
		// 四角が押し込む長さより小さければ、真ん中へ。
		const FVector2D Half = (Box.Max - Box.Min) * 0.5;
		const FVector2D Center = (Box.Max + Box.Min) * 0.5;
		const FVector2D Reach(FMath::Max(0.0, Half.X - PushInM), FMath::Max(0.0, Half.Y - PushInM));
		const FVector2D At(FMath::Clamp(PosM.X, Center.X - Reach.X, Center.X + Reach.X), FMath::Clamp(PosM.Y, Center.Y - Reach.Y, Center.Y + Reach.Y));
		const double Distance = FVector2D::Distance(At, PosM);
		if (Distance < BestDistance)
		{
			BestDistance = Distance;
			Best = At;
		}
	}
	return Best;
}

TArray<EvsSpecialTerrain::FFogWall> EvsSpecialTerrain::FogWalls(const FEvsFogSeaDef& Fog, double SegmentM, int32 LightEverySegments)
{
	TArray<FFogWall> Out;
	if (!(Fog.InsideHalfM > 0.0) || !(SegmentM > 0.0))
	{
		return Out;
	}
	const TArray<FBox2D> Inside = EvsFogInside(Fog, false);
	for (const FBox2D& Box : Inside)
	{
		for (int32 Side = 0; Side < 4; ++Side)
		{
			// 0 北・1 南（東西に伸びる）・2 東・3 西（南北に伸びる）
			const bool bEastWest = Side < 2;
			const double From = bEastWest ? Box.Min.Y : Box.Min.X;
			const double To = bEastWest ? Box.Max.Y : Box.Max.X;
			const FVector2D OutDir = Side == 0 ? FVector2D(1.0, 0.0) : Side == 1 ? FVector2D(-1.0, 0.0) : Side == 2 ? FVector2D(0.0, 1.0) : FVector2D(0.0, -1.0);
			const int32 Count = FMath::CeilToInt32((To - From) / SegmentM);
			for (int32 I = 0; I < Count; ++I)
			{
				const double T = From + (I + 0.5) * SegmentM;
				FFogWall Wall;
				Wall.AtM = Side == 0 ? FVector2D(Box.Max.X, T) : Side == 1 ? FVector2D(Box.Min.X, T) : Side == 2 ? FVector2D(T, Box.Max.Y) : FVector2D(T, Box.Min.Y);
				Wall.OutDir = OutDir;
				Wall.bLight = LightEverySegments > 0 && I % LightEverySegments == LightEverySegments / 2;
				const FVector2D Beyond = Wall.AtM + OutDir;	// 1m 外
				if (!Inside.ContainsByPredicate([&Beyond](const FBox2D& Other) { return EvsFogContains(Other, Beyond); }))
				{
					Out.Add(Wall);
				}
			}
		}
	}
	return Out;
}
