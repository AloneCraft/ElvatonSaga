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
		// 壁：1 辺 2000m を 64m で区切ると 32 枚。4 辺で 128 枚、光は 6 枚ごとに 1 つ（1 辺 5 つ）。
		TArray<EvsSpecialTerrain::FFogWall> Walls = EvsSpecialTerrain::FogWalls(Fog, 64.0, 6);
		TestEqual(TEXT("四角の 4 辺に壁が立つ"), Walls.Num(), 128);
		TestEqual(TEXT("光は 1 辺に 5 つ"), Walls.FilterByPredicate([](const EvsSpecialTerrain::FFogWall& W) { return W.bLight; }).Num(), 20);
		TestTrue(TEXT("最初の壁は北の辺の西の端"), Walls[0].AtM.Equals(FVector2D(1000.0, -968.0), 0.01) && Walls[0].OutDir.Equals(FVector2D(1.0, 0.0), 0.01));
		TestFalse(TEXT("until が無い霧は晴れない"), EvsSpecialTerrain::IsFogLifted(Fog, [](FName) { return true; }));

		// 陸のまわりの霧（DEC-441）：四角 2 つが隣り合い、間は通れて、外だけ霧。印が立つと世界の端だけが残る。
		Fog.Until = TEXT("story.test_fog");
		FEvsFogBox South;
		South.MinX = -640.0; South.MinY = 0.0; South.MaxX = 0.0; South.MaxY = 640.0;
		FEvsFogBox North = South;
		North.MinX = 0.0; North.MaxX = 640.0;
		Fog.Boxes = { South, North };
		TestTrue(TEXT("until のある霧は、印で晴れる"), EvsSpecialTerrain::IsFogLifted(Fog, [](FName Flag) { return Flag == FName(TEXT("story.test_fog")); }));
		TestFalse(TEXT("印が無ければ晴れない"), EvsSpecialTerrain::IsFogLifted(Fog, [](FName) { return false; }));
		TestFalse(TEXT("四角どうしの境は霧でない"), EvsSpecialTerrain::OutsideFogLine(Fog, FVector2D(0.0, 300.0)));
		TestTrue(TEXT("西の海は霧"), EvsSpecialTerrain::OutsideFogLine(Fog, FVector2D(300.0, -50.0)));
		TestFalse(TEXT("晴れると西の海へ出られる"), EvsSpecialTerrain::OutsideFogLine(Fog, FVector2D(300.0, -50.0), true));
		TestTrue(TEXT("晴れても世界の端は越えられない"), EvsSpecialTerrain::OutsideFogLine(Fog, FVector2D(300.0, -1001.0), true));
		TestTrue(TEXT("いちばん近い四角へ押し戻す"), EvsSpecialTerrain::PushBackFromFog(Fog, FVector2D(300.0, -50.0)).Equals(FVector2D(300.0, 4.0), 0.01));
		TestTrue(TEXT("晴れたあとは世界の端から押し戻す"), EvsSpecialTerrain::PushBackFromFog(Fog, FVector2D(300.0, -1100.0), true).Equals(FVector2D(300.0, -996.0), 0.01));
		Walls = EvsSpecialTerrain::FogWalls(Fog, 64.0, 6);
		TestEqual(TEXT("外まわり 6 辺だけに壁が立つ（境には立てない）"), Walls.Num(), 60);
		TestFalse(TEXT("境の上に壁が無い"), Walls.ContainsByPredicate([](const EvsSpecialTerrain::FFogWall& W) { return W.AtM.X == 0.0; }));

		FEvsSpecialTerrainFile File;
		TArray<FString> Errors;
		File.FogSeas = { Fog };
		TestTrue(TEXT("正しい四角と印は通る"), EvsSpecialTerrain::Validate(File, Errors));
		File.FogSeas[0].Until = TEXT("terrain.fog");
		TestFalse(TEXT("story. でない印は断る"), EvsSpecialTerrain::Validate(File, Errors));
		File.FogSeas[0] = Fog;
		File.FogSeas[0].Boxes[0].MaxX = -700.0;
		TestFalse(TEXT("逆さの四角は断る"), EvsSpecialTerrain::Validate(File, Errors));
		File.FogSeas[0] = Fog;
		File.FogSeas[0].Boxes[0].MinX = -1001.0;
		TestFalse(TEXT("世界の端からはみ出す四角は断る"), EvsSpecialTerrain::Validate(File, Errors));
	}
	return true;
}

// まほうのくつ（DEC-355(5)・376(1)・462）：持っていれば、流砂に飲まれない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsSpecialTerrainQuicksandWardTest, "Evs.Game.SpecialTerrain.QuicksandWard", EvsSpecialTerrainTest::Flags)
bool FEvsSpecialTerrainQuicksandWardTest::RunTest(const FString& Parameters)
{
	FEvsSpecialTerrainFile File;
	File.Quicksands.Add(EvsSpecialTerrainTest::Sand(TEXT("S1"), TEXT("W1"), TEXT("TWN-1"), 8));
	const FVector2D In(100.0, 200.0), Out(115.0, 200.0);
	TestNotNull(TEXT("くつが無ければ、流砂に飲まれる"), EvsSpecialTerrain::QuicksandSwallowing(File, TEXT("W1"), In, false));
	TestNull(TEXT("くつがあれば、飲まれない"), EvsSpecialTerrain::QuicksandSwallowing(File, TEXT("W1"), In, true));
	TestNull(TEXT("流砂の外では、くつが無くても飲まれない"), EvsSpecialTerrain::QuicksandSwallowing(File, TEXT("W1"), Out, false));
	FEvsMasterData Data;
	TArray<FString> Errors;
	TestTrue(TEXT("実際のマスターデータが読める"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors));
	for (const FEvsQuicksandDef& Real : Data.SpecialTerrain.Quicksands)
	{
		FVector2D Center = FVector2D::ZeroVector;
		for (const FEvsFootingPoint& P : Real.Polygon)
		{
			Center += FVector2D(P.X, P.Y) / Real.Polygon.Num();
		}
		TestTrue(Real.Id.ToString() + TEXT("：くつが無ければ飲まれ、あれば飲まれない"), EvsSpecialTerrain::QuicksandSwallowing(Data.SpecialTerrain, Real.World, Center, false) == &Real
			&& !EvsSpecialTerrain::QuicksandSwallowing(Data.SpecialTerrain, Real.World, Center, true));
	}
	const FEvsItemDef* Boots = Data.FindItem(EvsSpecialTerrain::QuicksandWardItem());
	TestTrue(TEXT("流砂に飲まれなくなる品は「まほうのくつ」"), Boots && Boots->Name == TEXT("まほうのくつ"));
	return true;
}

// 実際の表：流砂はハダルの近くに 3 つ（どれも町と街道から離れ、運ばれる先はハダル）。霧の海は W1 の端から 300m。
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
		TestTrue(TEXT("W1 の霧は晴れない"), Fog->Until.IsNone());
	}
	// W2（南と北のある世界）：陸と、北の口から行ける洞窟は霧の内側。輪の島々と西の外海は、沖の霧が晴れるまで外側（DEC-441）。
	const FEvsFogSeaDef* Wide = EvsSpecialTerrain::FogSeaFor(Terrain, TEXT("W2"));
	if (TestNotNull(TEXT("W2 に霧の海がある"), Wide))
	{
		TestEqual(TEXT("晴れる印"), Wide->Until, FName(TEXT("story.ch09_sea_fog")));
		for (const FVector2D& Inside : { FVector2D(-750.0, 3913.0), FVector2D(-6128.0, 1831.0), FVector2D(772.0, 3520.0), FVector2D(775.0, 4860.0), FVector2D(2072.0, 6194.0),
			FVector2D(-4.0, -3146.0), FVector2D(-2500.0, -3036.0), FVector2D(6595.0, -2603.0) })
		{
			TestFalse(FString::Printf(TEXT("(%.0f, %.0f) は霧の内側"), Inside.X, Inside.Y), EvsSpecialTerrain::OutsideFogLine(*Wide, Inside));
		}
		for (const FVector2D& Outside : { FVector2D(4500.0, -5100.0), FVector2D(-3000.0, -6000.0), FVector2D(-6000.0, -1200.0) })
		{
			TestTrue(FString::Printf(TEXT("(%.0f, %.0f) は、晴れるまで霧の外"), Outside.X, Outside.Y), EvsSpecialTerrain::OutsideFogLine(*Wide, Outside));
			TestFalse(FString::Printf(TEXT("(%.0f, %.0f) へは、晴れると出られる"), Outside.X, Outside.Y), EvsSpecialTerrain::OutsideFogLine(*Wide, Outside, true));
		}
	}
	TestTrue(TEXT("ラゴンの神殿の溶岩が 2 マス"), Data.DungeonLava.FindRef(TEXT("ragon_temple")).Num() == 2);
	TestTrue(TEXT("セレンの洞窟の地底湖が 3 マス"), Data.DungeonLake.FindRef(TEXT("selen_cave")).Num() == 3);
	return true;
}

#endif
