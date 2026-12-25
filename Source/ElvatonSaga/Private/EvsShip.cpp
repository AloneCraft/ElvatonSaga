#include "EvsShip.h"
#include "EvsGameRules.h"

bool EvsShip::CanBoard(const FEvsInventoryState& Inventory, FString& OutError)
{
	if (EvsInventory::GetCount(Inventory, ShipItem) <= 0)
	{
		OutError = TEXT("せいなるふねを　もっていない");
		return false;
	}
	return true;
}

TArray<const FEvsServiceDef*> EvsShip::Destinations(const TArray<FEvsServiceDef>& Services, FName FromPier, TFunctionRef<bool(FName Flag)> HasFlag)
{
	TArray<const FEvsServiceDef*> Out;
	for (const FEvsServiceDef& Service : Services)
	{
		if (Service.Kind == EEvsServiceKind::Pier && Service.Id != FromPier && (Service.Pier.Flag.IsNone() || HasFlag(Service.Pier.Flag)))
		{
			Out.Add(&Service);
		}
	}
	return Out;
}

FString EvsShip::ChoiceHeader(bool bSeaFogged)
{
	const FString Header = TEXT("せいなるふね\nどの町へ いきますか？");
	return bSeaFogged ? Header + TEXT("\n沖は　きりで　でられない") : Header;
}

EvsShip::FPierShape EvsShip::MakePierShape(double WaterM, TFunctionRef<double(double AlongM)> GroundM)
{
	FPierShape Shape;
	double Level = GroundM(0.0);
	for (double Along = 1.5; Along <= SearchM; Along += StepM)
	{
		const double Ground = GroundM(Along);
		if (Ground < WaterM + 0.3)
		{
			Shape.bReachesWater = true;
			Shape.ShoreM = Along;
			break;
		}
		Level = FMath::Min(Level, Ground);	// 下りるだけ（小さなでこぼこで上り直さない）
		Shape.Steps.Add(FVector(Along, 0.0, Level + 0.08));
	}
	if (!Shape.bReachesWater)
	{
		return FPierShape();
	}
	const double DeckZ = WaterM + 0.7;
	for (double Along = 0.0; Along < DeckM; Along += 0.5)
	{
		Shape.Planks.Add(FVector(Shape.ShoreM + Along, 0.0, DeckZ));
	}
	for (const double Along : { 1.0, 4.0, 7.0 })
	{
		for (const double Side : { -0.5, 0.5 })
		{
			Shape.Posts.Add(FVector(Shape.ShoreM + Along, Side * WidthM, DeckZ + 0.6));
		}
	}
	Shape.Boat = FVector(Shape.ShoreM + 5.0, WidthM * 0.5 + 1.2, WaterM - 0.15);
	return Shape;
}
