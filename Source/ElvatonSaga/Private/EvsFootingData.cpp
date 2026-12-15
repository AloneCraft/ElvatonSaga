#include "EvsFootingData.h"

bool EvsFootingData::Validate(const FEvsFootingFile& File, TArray<FString>& OutErrors)
{
	const int32 ErrorsBefore = OutErrors.Num();
	TSet<FName> Ids;
	for (const FEvsFootingAreaDef& Area : File.Areas)
	{
		const FString Owner = Area.Id.IsNone() ? FString(TEXT("（ID なし）")) : Area.Id.ToString();
		bool bAlready = false;
		Ids.Add(Area.Id, &bAlready);
		if (Area.Id.IsNone() || bAlready)
		{
			OutErrors.Add(FString::Printf(TEXT("ID が空か重複しています: %s"), *Owner));
		}
		if (Area.World.IsEmpty())
		{
			OutErrors.Add(FString::Printf(TEXT("%s の world（世界の ID）が空です"), *Owner));
		}
		if (Area.Kind != TEXT("mud") && Area.Kind != TEXT("rock") && Area.Kind != TEXT("marsh"))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の kind「%s」は mud・rock・marsh にしてください"), *Owner, *Area.Kind));
		}
		if (!(Area.SpeedScale > 0.f && Area.SpeedScale <= 1.f))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の speedScale は 0 より大きく 1 以下にしてください（いまは %g）"), *Owner, Area.SpeedScale));
		}
		if (Area.Polygon.Num() < 3)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の polygon は点を 3 つ以上にしてください（いまは %d 個）"), *Owner, Area.Polygon.Num()));
		}
	}
	return OutErrors.Num() == ErrorsBefore;
}

TArray<FEvsFootingArea> EvsFootingData::Select(const FEvsFootingFile& File, const FString& WorldId)
{
	TArray<FEvsFootingArea> Out;
	for (const FEvsFootingAreaDef& Def : File.Areas)
	{
		if (Def.World != WorldId || Def.Polygon.Num() < 3 || !(Def.SpeedScale > 0.f && Def.SpeedScale <= 1.f))
		{
			continue;
		}
		FEvsFootingArea Area;
		Area.Id = Def.Id;
		Area.Kind = FName(*Def.Kind);
		Area.SpeedScale = Def.SpeedScale;
		TArray<FVector2D> Polygon;
		for (const FEvsFootingPoint& Point : Def.Polygon)
		{
			Polygon.Add(FVector2D(Point.X, Point.Y));
		}
		Area.SetPolygon(Polygon);
		Out.Add(MoveTemp(Area));
	}
	return Out;
}
