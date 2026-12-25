// 説明書の地形（仕様書 04.02.04、決定記録 DEC-327）の試験：流砂と霧の海の表の読み込みと断り方、溶岩の被害の決まり、
// 流砂の判定と運ばれる先、霧の海の判定と押し戻し、実際の表（W1）の置き場所。
#include "Misc/AutomationTest.h"
#include "JsonObjectConverter.h"
#include "EvsSpecialTerrain.h"
#include "EvsGameSubsystems.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsSpecialTerrainTest
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsQuicksandDef Sand(const TCHAR* Id, const TCHAR* World, const TCHAR* Town, int32 Points)
	{
		FEvsQuicksandDef Def;
		Def.Id = FName(Id);
		Def.World = World;
		Def.Town = Town;
		for (int32 I = 0; I < Points; ++I)
		{
			const double A = UE_DOUBLE_TWO_PI * I / FMath::Max(1, Points);
			FEvsFootingPoint P;
			P.X = 100.0 + 10.0 * FMath::Cos(A);
			P.Y = 200.0 + 10.0 * FMath::Sin(A);
			Def.Polygon.Add(P);
		}
		return Def;
	}

	bool HasError(const TArray<FString>& Errors, const TCHAR* Part)
	{
		return Errors.ContainsByPredicate([Part](const FString& E) { return E.Contains(Part); });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSpecialTerrainRulesTest, "Evs.Game.SpecialTerrain.Rules", EvsSpecialTerrainTest::Flags)
bool FEvsSpecialTerrainRulesTest::RunTest(const FString& Parameters)
{
	using namespace EvsSpecialTerrainTest;
	// 検査。
	{
		FEvsSpecialTerrainFile Good;
		Good.Quicksands.Add(Sand(TEXT("S1"), TEXT("W1"), TEXT("TWN-1"), 8));
		FEvsFogSeaDef Fog;
		Fog.World = TEXT("W1");
		Fog.InsideHalfM = 3000.0;
		Good.FogSeas.Add(Fog);
		TArray<FString> Errors;
		TestTrue(TEXT("正しい表は通る"), EvsSpecialTerrain::Validate(Good, Errors));
		TestEqual(TEXT("誤りは無い"), Errors.Num(), 0);
	}
	struct FCase { const TCHAR* Label; FEvsQuicksandDef Def; const TCHAR* Expect; };
	TArray<FCase> Cases;
	Cases.Add({ TEXT("点が 2 つ"), Sand(TEXT("S1"), TEXT("W1"), TEXT("TWN-1"), 2), TEXT("polygon") });
	Cases.Add({ TEXT("ID が空"), Sand(TEXT(""), TEXT("W1"), TEXT("TWN-1"), 8), TEXT("ID") });
	Cases.Add({ TEXT("世界が空"), Sand(TEXT("S1"), TEXT(""), TEXT("TWN-1"), 8), TEXT("world") });
	Cases.Add({ TEXT("町が空"), Sand(TEXT("S1"), TEXT("W1"), TEXT(""), 8), TEXT("town") });
	for (const FCase& Case : Cases)
	{
		FEvsSpecialTerrainFile File;
		File.Quicksands.Add(Case.Def);
		TArray<FString> Errors;
		TestFalse(*FString::Printf(TEXT("%s は断る"), Case.Label), EvsSpecialTerrain::Validate(File, Errors));
		TestTrue(*FString::Printf(TEXT("%s：どの項目かを示す（%s）"), Case.Label, Case.Expect), HasError(Errors, Case.Expect));
	}
	{
		FEvsSpecialTerrainFile Dup;
		Dup.Quicksands.Add(Sand(TEXT("S1"), TEXT("W1"), TEXT("TWN-1"), 8));
		Dup.Quicksands.Add(Sand(TEXT("S1"), TEXT("W1"), TEXT("TWN-1"), 8));
		TArray<FString> Errors;
		TestFalse(TEXT("流砂の ID の重複は断る"), EvsSpecialTerrain::Validate(Dup, Errors));
	}
	{
		FEvsSpecialTerrainFile BadFog;
		FEvsFogSeaDef Fog;
		Fog.World = TEXT("W1");
		BadFog.FogSeas.Add(Fog);
		TArray<FString> Errors;
		TestFalse(TEXT("霧の海の大きさが 0 なら断る（書き忘れ）"), EvsSpecialTerrain::Validate(BadFog, Errors));
		Fog.InsideHalfM = 100.0;
		BadFog.FogSeas = { Fog, Fog };
		Errors.Reset();
		TestFalse(TEXT("同じ世界の霧の海が 2 つなら断る"), EvsSpecialTerrain::Validate(BadFog, Errors));
	}
	// JSON の項目名。
	{
		const FString Text = TEXT("{\"quicksands\":[{\"id\":\"Q\",\"world\":\"W9\",\"town\":\"TWN-9\",\"polygon\":[{\"x\":0,\"y\":0},{\"x\":4,\"y\":0},{\"x\":0,\"y\":4}]}],\"fogSeas\":[{\"world\":\"W9\",\"insideHalfM\":1234}]}");
		FEvsSpecialTerrainFile Parsed;
		if (TestTrue(TEXT("JSON の文字列から読める"), FJsonObjectConverter::JsonObjectStringToUStruct(Text, &Parsed, 0, 0))
			&& TestEqual(TEXT("流砂が 1 つ"), Parsed.Quicksands.Num(), 1) && TestEqual(TEXT("霧の海が 1 つ"), Parsed.FogSeas.Num(), 1))
		{
			TestTrue(TEXT("id・world・town"), Parsed.Quicksands[0].Id == FName(TEXT("Q")) && Parsed.Quicksands[0].World == TEXT("W9") && Parsed.Quicksands[0].Town == TEXT("TWN-9"));
			TestEqual(TEXT("点が 3 つ"), Parsed.Quicksands[0].Polygon.Num(), 3);
			TestEqual(TEXT("insideHalfM"), Parsed.FogSeas[0].InsideHalfM, 1234.0);
		}
	}

	// 溶岩の被害：1 秒に 50（端数はためて次へ）。品があれば 0 で、ためた端数も捨てる。
	{
		double Carry = 0.0;
		int32 Total = 0;
		for (int32 Frame = 0; Frame < 60; ++Frame)
		{
			Total += EvsSpecialTerrain::LavaDamage(1.0 / 60.0, false, Carry);
		}
		TestTrue(TEXT("1 秒（60 コマ）で 49〜50 の被害"), Total >= 49 && Total <= 50);
		TestEqual(TEXT("2 秒をまとめて渡すと 100"), EvsSpecialTerrain::LavaDamage(2.0, false, Carry = 0.0), 100);
		Carry = 0.7;
		TestEqual(TEXT("サラマンダのかわがあれば 0"), EvsSpecialTerrain::LavaDamage(1.0, true, Carry), 0);
		TestEqual(TEXT("品があるとき、たまった端数は捨てる"), Carry, 0.0);
		TestTrue(TEXT("守る品はサラマンダのかわ"), EvsSpecialTerrain::LavaWardItem() == FName(TEXT("key_salamander_no_kawa")));
	}

	// 溶岩のそばの熱：1 秒に 10。範囲は溶岩のマスを 1 マス広げた 3×3 マスで、溶岩の上は溶岩の扱い。
	{
		double Carry = 0.0;
		TestEqual(TEXT("熱は 2 秒で 20"), EvsSpecialTerrain::HeatDamage(2.0, false, Carry), 20);
		Carry = 0.5;
		TestEqual(TEXT("サラマンダのかわがあれば熱も 0"), EvsSpecialTerrain::HeatDamage(1.0, true, Carry), 0);
		TestEqual(TEXT("品があるとき、熱の端数も捨てる"), Carry, 0.0);
		const FBox2D Lava(FVector2D(0.0, 0.0), FVector2D(4.0, 4.0));	// 4m のマス
		const FBox2D Heat = EvsSpecialTerrain::HeatBoxFor(Lava, 4.0);
		TestTrue(TEXT("熱の範囲は四方へ 1 マス広い"), Heat.Min.Equals(FVector2D(-4.0, -4.0)) && Heat.Max.Equals(FVector2D(8.0, 8.0)));
		using EvsSpecialTerrain::ELavaZone;
		const TArray<FBox2D> Lavas = { Lava };
		const TArray<FBox2D> Heats = { Heat };
		TestTrue(TEXT("溶岩のマスの中は溶岩"), EvsSpecialTerrain::LavaZoneAt(Lavas, Heats, FVector2D(2.0, 2.0)) == ELavaZone::Lava);
		TestTrue(TEXT("隣のマス（横）は熱"), EvsSpecialTerrain::LavaZoneAt(Lavas, Heats, FVector2D(6.0, 2.0)) == ELavaZone::Heat);
		TestTrue(TEXT("斜めの隣のマスも熱"), EvsSpecialTerrain::LavaZoneAt(Lavas, Heats, FVector2D(-2.0, -2.0)) == ELavaZone::Heat);
		TestTrue(TEXT("2 マス離れると何もない"), EvsSpecialTerrain::LavaZoneAt(Lavas, Heats, FVector2D(10.0, 2.0)) == ELavaZone::None);
	}
	// 流砂の判定と町の外れ。
	{
		FEvsSpecialTerrainFile File;
		File.Quicksands.Add(Sand(TEXT("S1"), TEXT("W1"), TEXT("TWN-1"), 8));
		TestNotNull(TEXT("中心（100, 200）は流砂"), EvsSpecialTerrain::QuicksandAt(File, TEXT("W1"), FVector2D(100.0, 200.0)));
		TestNull(TEXT("15m 外は流砂でない"), EvsSpecialTerrain::QuicksandAt(File, TEXT("W1"), FVector2D(115.0, 200.0)));
		TestNull(TEXT("別の世界では流砂でない"), EvsSpecialTerrain::QuicksandAt(File, TEXT("W2"), FVector2D(100.0, 200.0)));
		const FVector2D Out = EvsSpecialTerrain::OutskirtsM(FVector2D(0.0, 0.0), 80.0, FVector2D(0.0, 300.0));
		TestTrue(TEXT("町の外れは、来た向き（東）の、半径 + 12m の所"), Out.Equals(FVector2D(0.0, 92.0), 0.01));
		TestTrue(TEXT("中心と同じ位置からなら南"), EvsSpecialTerrain::OutskirtsM(FVector2D(5.0, 5.0), 80.0, FVector2D(5.0, 5.0)).Equals(FVector2D(-87.0, 5.0), 0.01));
	}
	// 霧の海。
	{
		FEvsFogSeaDef Fog;
		Fog.World = TEXT("W1");
		Fog.InsideHalfM = 1000.0;
		TestFalse(TEXT("内側の四角の中は霧でない"), EvsSpecialTerrain::OutsideFogLine(Fog, FVector2D(999.0, -999.0)));
		TestTrue(TEXT("北の外は霧"), EvsSpecialTerrain::OutsideFogLine(Fog, FVector2D(1001.0, 0.0)));
		TestTrue(TEXT("西の外は霧"), EvsSpecialTerrain::OutsideFogLine(Fog, FVector2D(0.0, -1200.0)));
		TestTrue(TEXT("押し戻すと、縁から 4m 内へ"), EvsSpecialTerrain::PushBackFromFog(Fog, FVector2D(1100.0, -1200.0)).Equals(FVector2D(996.0, -996.0), 0.01));
		TestTrue(TEXT("中の点は動かさない"), EvsSpecialTerrain::PushBackFromFog(Fog, FVector2D(10.0, 20.0)).Equals(FVector2D(10.0, 20.0), 0.01));
	}
	return true;
}

// 実際の表：流砂はハダルの近くに 3 つ（どれも町と街道から離れ、運ばれる先はハダル）。霧の海は W1 の端から 300m。
// まほうのくつを持っていれば、流砂に飲まれない（DEC-355(5)）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsQuicksandWardTest, "Evs.Game.SpecialTerrain.QuicksandWard", EvsSpecialTerrainTest::Flags)
bool FEvsQuicksandWardTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	if (!TestTrue(TEXT("実データを読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors)))
	{
		return false;
	}
	TestNotNull(TEXT("まほうのくつが品の表にある"), Data.FindItem(EvsSpecialTerrain::QuicksandWardItem()));
	TestTrue(TEXT("流砂がある"), Data.SpecialTerrain.Quicksands.Num() > 0);
	for (const FEvsQuicksandDef& Sand : Data.SpecialTerrain.Quicksands)
	{
		FVector2D Center = FVector2D::ZeroVector;
		for (const auto& Point : Sand.Polygon)
		{
			Center += FVector2D(Point.X, Point.Y) / Sand.Polygon.Num();
		}
		TestTrue(TEXT("持っていなければ飲まれ、持っていれば飲まれない"), EvsSpecialTerrain::QuicksandSwallowing(Data.SpecialTerrain, Sand.World, Center, false) != nullptr
			&& EvsSpecialTerrain::QuicksandSwallowing(Data.SpecialTerrain, Sand.World, Center, true) == nullptr);
		TestNull(TEXT("別の世界では飲まれない"), EvsSpecialTerrain::QuicksandSwallowing(Data.SpecialTerrain, TEXT("W0"), Center, false));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSpecialTerrainDataTest, "Evs.Game.SpecialTerrain.Data", EvsSpecialTerrainTest::Flags)
bool FEvsSpecialTerrainDataTest::RunTest(const FString& Parameters)
{
	FEvsMasterData Data;
	TArray<FString> Errors;
	TestTrue(TEXT("実際のマスターデータが読める（special_terrain.json の検査も通る）"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors));
	TestEqual(TEXT("読み込みの誤りは無い"), Errors.Num(), 0);
	const FEvsSpecialTerrainFile& Terrain = Data.SpecialTerrain;
	TestEqual(TEXT("流砂は 3 つ"), Terrain.Quicksands.Num(), 3);
	const FVector2D Hadar(1038.96, -934.904);
	for (const FEvsQuicksandDef& Sand : Terrain.Quicksands)
	{
		TestEqual(Sand.Id.ToString() + TEXT(" の運ばれる先はハダル（TWN-000013）"), Sand.Town, FString(TEXT("TWN-000013")));
		FVector2D Center = FVector2D::ZeroVector;
		for (const FEvsFootingPoint& P : Sand.Polygon)
		{
			Center += FVector2D(P.X, P.Y) / Sand.Polygon.Num();
		}
		const double FromTown = FVector2D::Distance(Center, Hadar);
		TestTrue(Sand.Id.ToString() + TEXT(" はハダルの町の外（中心から 80m より遠く）、400m 以内"), FromTown > 80.0 + 12.0 && FromTown < 400.0);
		TestNotNull(Sand.Id.ToString() + TEXT(" の中心で流砂になる"), EvsSpecialTerrain::QuicksandAt(Terrain, TEXT("W1"), Center));
	}
	const FEvsFogSeaDef* Fog = EvsSpecialTerrain::FogSeaFor(Terrain, TEXT("W1"));
	if (TestNotNull(TEXT("W1 に霧の海がある"), Fog))
	{
		TestEqual(TEXT("霧の海は世界の端（4032m）から 300m"), Fog->InsideHalfM, 3732.0);
	}
	TestTrue(TEXT("ラゴンの神殿の溶岩が 2 マス"), Data.DungeonLava.FindRef(TEXT("ragon_temple")).Num() == 2);
	TestTrue(TEXT("セレンの洞窟の地底湖が 3 マス"), Data.DungeonLake.FindRef(TEXT("selen_cave")).Num() == 3);
	return true;
}

#endif
