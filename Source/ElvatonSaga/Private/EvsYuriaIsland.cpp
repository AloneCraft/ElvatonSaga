#include "EvsYuriaIsland.h"

FName EvsYuriaIsland::TemplePlace()
{
	return FName(TEXT("yuria_temple"));
}

bool EvsYuriaIsland::Validate(const FEvsYuriaIslandFile& File, const TSet<FName>& ItemIds, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FString> Worlds;
	for (const FEvsYuriaIslandDef& Def : File.Islands)
	{
		const FString Owner = FString::Printf(TEXT("ユリア島（%s）"), Def.World.IsEmpty() ? TEXT("世界の ID なし") : *Def.World);
		bool bTwice = false;
		Worlds.Add(Def.World, &bTwice);
		if (Def.World.IsEmpty() || bTwice)
		{
			OutErrors.Add(Owner + TEXT(" の world が空か重複しています"));
		}
		if (!Def.RisenFlag.ToString().StartsWith(TEXT("story.")) || !Def.BridgeFlag.ToString().StartsWith(TEXT("story.")) || Def.RisenFlag == Def.BridgeFlag)
		{
			OutErrors.Add(Owner + TEXT(" の risenFlag と bridgeFlag は、story. で始まる別々の印にしてください"));
		}
		if (!(Def.Fog.MaxX - Def.Fog.MinX > FogSegmentM * 2.0 && Def.Fog.MaxY - Def.Fog.MinY > FogSegmentM * 2.0))
		{
			OutErrors.Add(Owner + TEXT(" の fog は、max を min より 64m を超えて大きくしてください（霧を二重に立てるため）"));
		}
		if (!ItemIds.Contains(Def.Item))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の item「%s」が items.json にありません"), *Owner, *Def.Item.ToString()));
		}
		if (!(Def.UseRadiusM > 0.0 && Def.BridgeWidthM > 0.0 && Def.BridgeArchM >= 0.0))
		{
			OutErrors.Add(Owner + TEXT(" の useRadiusM・bridgeWidthM は 0 より大きく、bridgeArchM は 0 以上にしてください"));
		}
		// 橋は、種を使う所から始まる（離れていると、使った人が橋を見つけられない）。
		if (!(FVector2D::Distance(Def.BridgeFrom, Def.BridgeTo) > DeckStepM) || FVector2D::Distance(Def.BridgeFrom, Def.UseAt) > 20.0)
		{
			OutErrors.Add(Owner + TEXT(" の bridgeFrom は useAt から 20m 以内に、bridgeTo は 5m より離れた所にしてください"));
		}
		for (const FEvsChapterLineDef& Line : Def.BridgeScene)
		{
			if (Line.Text.TrimStartAndEnd().IsEmpty() || !Line.Camera.IsEmpty() || !Line.Mark.IsEmpty())
			{
				OutErrors.Add(Owner + TEXT(" の bridgeScene は、本文（text）を書き、camera と mark を書かないでください"));
			}
		}
	}
	return OutErrors.Num() == Before;
}

const FEvsYuriaIslandDef* EvsYuriaIsland::Find(const FEvsYuriaIslandFile& File, const FString& WorldId)
{
	return File.Islands.FindByPredicate([&WorldId](const FEvsYuriaIslandDef& Def) { return Def.World == WorldId; });
}

bool EvsYuriaIsland::UsesItem(const FEvsYuriaIslandFile& File, FName ItemId)
{
	return !ItemId.IsNone() && File.Islands.ContainsByPredicate([ItemId](const FEvsYuriaIslandDef& Def) { return Def.Item == ItemId; });
}

bool EvsYuriaIsland::CanPlant(const FEvsYuriaIslandDef& Def, const FVector2D& HeroM, TFunctionRef<bool(FName)> HasFlag)
{
	return !HasFlag(Def.BridgeFlag) && FVector2D::Distance(HeroM, Def.UseAt) <= Def.UseRadiusM;
}

TArray<double> EvsYuriaIsland::DeckHeights(const FEvsYuriaIslandDef& Def, TFunctionRef<double(double XM, double YM)> GroundM)
{
	const double Length = FVector2D::Distance(Def.BridgeFrom, Def.BridgeTo);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Length / DeckStepM));
	const double From = GroundM(Def.BridgeFrom.X, Def.BridgeFrom.Y);
	const double To = GroundM(Def.BridgeTo.X, Def.BridgeTo.Y);
	TArray<double> Out;
	for (int32 I = 0; I <= Steps; ++I)
	{
		const double T = static_cast<double>(I) / Steps;
		Out.Add(FMath::Lerp(From, To, T) + Def.BridgeArchM * 4.0 * T * (1.0 - T));
	}
	return Out;
}

TArray<EvsSpecialTerrain::FFogWall> EvsYuriaIsland::FogRing(const FEvsYuriaIslandDef& Def)
{
	TArray<EvsSpecialTerrain::FFogWall> Out;
	for (const double In : { 0.0, FogSegmentM })
	{
		FEvsFogSeaDef Ring;
		Ring.InsideHalfM = 1.0e9;	// 四角だけを使う
		FEvsFogBox Box;
		Box.MinX = Def.Fog.MinX + In;
		Box.MinY = Def.Fog.MinY + In;
		Box.MaxX = Def.Fog.MaxX - In;
		Box.MaxY = Def.Fog.MaxY - In;
		Ring.Boxes.Add(Box);
		Out.Append(EvsSpecialTerrain::FogWalls(Ring, FogSegmentM, 0));
	}
	return Out;
}

TArray<FBox2D> EvsYuriaIsland::TempleWalls()
{
	constexpr double North = TempleHalfNorthM, East = TempleHalfEastM, T = TempleWallM;
	constexpr double Front = -10.0;		// 前室と祭壇の間の境
	constexpr double Side = 8.0;		// 小部屋の南の壁
	constexpr double Hall = 7.0;		// 祭壇の奥と小部屋の境（中心からの東西）
	TArray<FBox2D> Out;
	const auto Add = [&Out](double X0, double Y0, double X1, double Y1) { Out.Add(FBox2D(FVector2D(X0, Y0), FVector2D(X1, Y1))); };
	// 外の壁。南の真ん中に、幅 6m の入口。
	Add(North - T, -East, North, East);
	Add(-North, -East, -North + T, -3.0);
	Add(-North, 3.0, -North + T, East);
	Add(-North + T, -East, North - T, -East + T);
	Add(-North + T, East - T, North - T, East);
	// 前室と祭壇の間の壁。真ん中に、幅 6m の口。
	Add(Front, -East + T, Front + T, -3.0);
	Add(Front, 3.0, Front + T, East - T);
	for (const double Sign : { -1.0, 1.0 })
	{
		// 小部屋：祭壇の奥との境と、南の壁（幅 3m の口）。
		const auto AddSide = [&Add, Sign](double X0, double Near, double X1, double Far) { Add(X0, FMath::Min(Sign * Near, Sign * Far), X1, FMath::Max(Sign * Near, Sign * Far)); };
		AddSide(Side, Hall, North - T, Hall + T);
		AddSide(Side, Hall + T, Side + T, 11.0);
		AddSide(Side, 14.0, Side + T, East - T);
	}
	return Out;
}
