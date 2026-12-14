// 海・湖の深い所へは歩いて入らない（DEC-316。利用者の答え「岸で止める」）の試験。
// 地面の問い合わせ（UEvsGroundSubsystem）に、湖のある小さな塗り分けの地形を渡し、外から見える答えだけを確かめる：
// 深い水か・岸に沿った動きの直し方・瞬間の移動と水の中からの動きは止めない・塗り分けの無い世界では何もしない。
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "EvsGroundSubsystem.h"
#include "EvsMapImport.h"
#include "EvsTerrain.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWaterBlockTest, "Evs.Game.Water.Block", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FEvsWaterBlockTest::RunTest(const FString& Parameters)
{
	using C = EEvsTerrainClass;
	constexpr int32 Size = 64;
	constexpr double WorldSizeM = 4032.0;	// 1 画素 63m。世界は -2016m〜2016m
	FEvsTerrainMask Mask;
	Mask.Init(Size, Size, C::Plain);
	for (int32 Y = 24; Y < 40; ++Y)
	{
		for (int32 X = 24; X < 40; ++X)
		{
			Mask.Set(X, Y, C::Lake);	// 中央の約 1km 四方が湖（X・Y とも約 -504m〜504m）
		}
	}
	for (int32 Y = 0; Y < Size; ++Y)
	{
		Mask.Set(0, Y, C::Sea);	// 西の端の列は海
		Mask.Set(1, Y, C::Sea);
	}
	FEvsMaskTerrainSettings Settings;
	Settings.Seed = 5;
	Settings.NoiseAmplitudeM = 0.0;
	Settings.WarpAmplitudeM = 0.0;
	const FEvsMaskTerrainPtr MaskTerrain = EvsMapImport::MakeMaskTerrain(Mask, WorldSizeM, Settings);

	UEvsGroundSubsystem* Ground = NewObject<UEvsGroundSubsystem>(GetTransientPackage());
	FEvsTerrainSettings TerrainSettings;
	Ground->SetSampler(MakeShared<const FEvsTerrainSampler, ESPMode::ThreadSafe>(TerrainSettings, TArray<FEvsMountainDef>(), MaskTerrain));
	TestTrue(TEXT("塗り分けのある世界では水の決まりが効く"), Ground->HasWaterRule());

	const FVector2D LakeCenter(0.0, 0.0);
	const FVector2D Field(150000.0, 150000.0);	// 湖から 1km ほど離れた平地
	const FVector2D Sea(0.0, -200000.0);	// 西の端の海
	TestTrue(TEXT("湖の中心は入れない水"), Ground->IsDeepWaterAt(LakeCenter.X, LakeCenter.Y));
	TestTrue(TEXT("海は入れない水"), Ground->IsDeepWaterAt(Sea.X, Sea.Y));
	TestFalse(TEXT("平地は水でない"), Ground->IsDeepWaterAt(Field.X, Field.Y));

	// 湖の東の岸を探す（中心から東へ 1m ずつ。入れない水が終わる所）。
	double ShoreY = 0.0;
	while (ShoreY < 100000.0 && Ground->IsDeepWaterAt(0.0, ShoreY))
	{
		ShoreY += 100.0;
	}
	TestTrue(FString::Printf(TEXT("湖の東の岸が、湖の画素の端の近くにある（%.0fm）"), ShoreY * 0.01), ShoreY > 40000.0 && ShoreY < 60000.0);
	const FVector2D Dry(0.0, ShoreY + 200.0);
	const FVector2D Wet(0.0, ShoreY - 200.0);
	TestFalse(TEXT("岸の外は水でない"), Ground->IsDeepWaterAt(Dry.X, Dry.Y));
	TestTrue(TEXT("岸の内は入れない水"), Ground->IsDeepWaterAt(Wet.X, Wet.Y));

	// まっすぐ水へ入る動きは、その場で止まる。
	TestTrue(TEXT("岸から水へまっすぐ入る動きは止まる"), Ground->ClampMoveOutOfWater(Dry, Wet).Equals(Dry));
	// 斜めに入る動きは、水に入らない向き（岸に沿う X）だけ進む。
	const FVector2D Slant(Dry.X + 300.0, Wet.Y);
	const FVector2D Slid = Ground->ClampMoveOutOfWater(Dry, Slant);
	TestTrue(FString::Printf(TEXT("斜めに入る動きは岸に沿う向きだけ進む（%.0f, %.0f）"), Slid.X, Slid.Y), Slid.Equals(FVector2D(Slant.X, Dry.Y)));
	TestFalse(TEXT("直した先は水でない"), Ground->IsDeepWaterAt(Slid.X, Slid.Y));
	// 陸の上の動きはそのまま。
	const FVector2D Along(Dry.X + 300.0, Dry.Y + 300.0);
	TestTrue(TEXT("陸の上の動きはそのまま"), Ground->ClampMoveOutOfWater(Dry, Along).Equals(Along));
	// 瞬間の移動（5m を超える）と、水の中から出る動きは止めない。
	TestTrue(TEXT("瞬間の移動は止めない"), Ground->ClampMoveOutOfWater(Field, LakeCenter).Equals(LakeCenter));
	TestTrue(TEXT("水の中からの動きは止めない（閉じ込めない）"), Ground->ClampMoveOutOfWater(Wet, Wet + FVector2D(0.0, -100.0)).Equals(Wet + FVector2D(0.0, -100.0)));

	// 塗り分けの無い世界（楕円の山地の式）では、何も止めない。
	UEvsGroundSubsystem* Plain = NewObject<UEvsGroundSubsystem>(GetTransientPackage());
	Plain->SetSampler(MakeShared<const FEvsTerrainSampler, ESPMode::ThreadSafe>(TerrainSettings, TArray<FEvsMountainDef>()));
	TestFalse(TEXT("塗り分けの無い世界では水の決まりが無い"), Plain->HasWaterRule());
	TestTrue(TEXT("塗り分けの無い世界では動きを直さない"), Plain->ClampMoveOutOfWater(Dry, Wet).Equals(Wet));

	// 倒木・大岩の列（DEC-317）：塗り分けの無い世界でも、線から 1.2m 以内へは入れない。線に沿う動きは進む。
	{
		Plain->SetBarrierSegments({ FVector2D(0.0, -50.0), FVector2D(0.0, 50.0) });	// X = 0 の南北の線（Y −50〜50m）
		TestTrue(TEXT("列があれば止める決まりが効く"), Plain->HasWaterRule());
		TestTrue(TEXT("線の上は通れない"), Plain->IsNearBarrier(0.0, 0.0));
		TestTrue(TEXT("線から 1m は通れない"), Plain->IsNearBarrier(100.0, 0.0));
		TestFalse(TEXT("線から 1.5m は通れる"), Plain->IsNearBarrier(150.0, 0.0));
		TestFalse(TEXT("線の端より先は通れる"), Plain->IsNearBarrier(0.0, 5200.0));
		const FVector2D Near(150.0, 0.0);
		TestTrue(TEXT("線へまっすぐ向かう動きは止まる"), Plain->ClampMoveOutOfWater(Near, FVector2D(100.0, 0.0)).Equals(Near));
		const FVector2D Slid2 = Plain->ClampMoveOutOfWater(Near, FVector2D(100.0, 30.0));
		TestTrue(FString::Printf(TEXT("斜めの動きは線に沿う（%.0f, %.0f）"), Slid2.X, Slid2.Y), Slid2.Equals(FVector2D(150.0, 30.0)));
		TestTrue(TEXT("線の向こうへ一度に越える動き（5m 以内）も止まる"), Plain->ClampMoveOutOfWater(Near, FVector2D(-150.0, 0.0)).Equals(Near));
		Plain->SetBarrierSegments({});
		TestFalse(TEXT("列を消せば決まりも無くなる"), Plain->HasWaterRule());
	}
	return true;
}

#endif
