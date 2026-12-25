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

bool EvsSpecialTerrain::OutsideFogLine(const FEvsFogSeaDef& Fog, const FVector2D& PosM)
{
	return Fog.InsideHalfM > 0.0 && (FMath::Abs(PosM.X) > Fog.InsideHalfM || FMath::Abs(PosM.Y) > Fog.InsideHalfM);
}

FVector2D EvsSpecialTerrain::PushBackFromFog(const FEvsFogSeaDef& Fog, const FVector2D& PosM, double PushInM)
{
	const double Edge = FMath::Max(0.0, Fog.InsideHalfM - PushInM);
	return FVector2D(FMath::Clamp(PosM.X, -Edge, Edge), FMath::Clamp(PosM.Y, -Edge, Edge));
}
