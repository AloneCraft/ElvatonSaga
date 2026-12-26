// 山の上へ抜ける坑道 4 本と、湖の外へ動かした町（DEC-473・481・482。手引き 53）の、世界のデータの試験。
// 確かめるのは、遊べるかどうか：ふもとの口まで歩いて来られ、中を通り抜けられ、外の口から目的地まで歩ける。町に水がかからない。
#include "Misc/AutomationTest.h"
#include "Async/ParallelFor.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsMapImport.h"
#include "EvsDungeon.h"
#include "EvsDungeonGimmick.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsMountainTunnelTest
{
	const EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	bool LoadW1(FEvsWorldDoc& OutDoc)
	{
		TArray<FString> Errors;
		return EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("W1")), OutDoc, Errors);
	}

	const FEvsWorldDungeon* FindDungeon(const FEvsWorldDoc& Doc, const FString& Key)
	{
		return Doc.Dungeons.Dungeons.FindByPredicate([&Key](const FEvsWorldDungeon& D) { return D.Key == Key; });
	}

	const FEvsTownDef* FindTownByName(const FEvsWorldDoc& Doc, const FString& Name)
	{
		return Doc.Towns.FindByPredicate([&Name](const FEvsTownDef& T) { return T.Name == Name; });
	}

	FVector2D EntranceM(const FEvsWorldDungeon& Dungeon)
	{
		return EvsDungeon::CellCenterM(Dungeon.Layout, EvsDungeon::FindCells(Dungeon.Layout, EvsDungeon::Entrance)[0]);
	}

	// 歩いて入れない水か（海か湖で、水面から 0.3m より深い）。
	bool IsDeepWater(const FEvsWorldDoc& Doc, const FEvsMaskTerrain& Mask, const FVector2D& P, double HeightM)
	{
		return HeightM <= Doc.Terrain.SeaLevelM - 0.3 || (Mask.IsLakeAt(P.X, P.Y) && HeightM <= Mask.LakeWaterLevelM() - 0.3);
	}
}

// 中：手前の扉・鍵穴が閉じたままでも、入口と出口の間を行き来できる。氷の坑道だけは、橋を渡すまで進めず、渡った先のスイッチで帰り道が開く。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMountainTunnelInsideTest, "Evs.Core.WorldDungeons.MountainInside", EvsMountainTunnelTest::Flags)
bool FEvsMountainTunnelInsideTest::RunTest(const FString& Parameters)
{
	using namespace EvsMountainTunnelTest;
	FEvsWorldDoc Doc;
	if (!TestTrue(TEXT("W1 を読める"), LoadW1(Doc)))
	{
		return false;
	}
	// Open の仕掛けだけが開いているとき、入口から Cell へ歩いて着けるか。
	auto Reaches = [](const FEvsWorldDungeon& D, const TSet<FString>& Open, const FIntPoint& Cell)
	{
		const FEvsDungeonLayout Now = EvsDungeonGimmick::RuntimeLayout(D.Layout, D.Gimmicks, Open);
		return EvsDungeon::Reachable(Now, EvsDungeon::FindCells(D.Layout, EvsDungeon::Entrance)[0]).Contains(Cell);
	};
	for (const TCHAR* Key : { TEXT("ice_tunnel"), TEXT("elda_tunnel"), TEXT("agura_tunnel"), TEXT("aranas_tunnel") })
	{
		const FEvsWorldDungeon* Tunnel = FindDungeon(Doc, Key);
		if (!TestNotNull(FString(Key) + TEXT(" が W1 にある"), Tunnel))
		{
			continue;
		}
		TestTrue(FString(Key) + TEXT(" は、どちらの口からも入れる"), Tunnel->bHasExitTo && Tunnel->bEnterFromExit);
		const FIntPoint Exit = EvsDungeon::FindCells(Tunnel->Layout, EvsDungeon::Exit)[0];
		if (FString(Key) != TEXT("ice_tunnel"))
		{
			TestTrue(FString(Key) + TEXT(" は、何も開けなくても通り抜けられる"), Reaches(*Tunnel, {}, Exit));
			continue;
		}
		const FEvsWorldGimmick* Bridge = Tunnel->Gimmicks.FindByPredicate([](const FEvsWorldGimmick& G) { return G.Kind == EvsDungeonGimmick::Lock; });
		const FEvsWorldGimmick* Switch = Tunnel->Gimmicks.FindByPredicate([](const FEvsWorldGimmick& G) { return G.Kind == EvsDungeonGimmick::Switch; });
		if (!TestTrue(TEXT("氷の坑道に、橋とスイッチがある"), Bridge && Switch))
		{
			continue;
		}
		const FEvsWorldChest* Doll = Tunnel->Chests.FindByPredicate([Bridge](const FEvsWorldChest& C) { return C.Items.Num() == 1 && C.Items[0].Item == Bridge->Item; });
		TestTrue(TEXT("橋に使う品の箱は、橋の手前にある"), Doll && Reaches(*Tunnel, {}, EvsDungeon::CellAtM(Tunnel->Layout, Doll->Center)));
		TestFalse(TEXT("橋を渡すまで、出口へは行けない"), Reaches(*Tunnel, {}, Exit));
		TestTrue(TEXT("橋を渡すと、スイッチと出口へ行ける"), Reaches(*Tunnel, { Bridge->Id }, FIntPoint(Switch->Col, Switch->Row)) && Reaches(*Tunnel, { Bridge->Id }, Exit));
		TestTrue(TEXT("スイッチの扉が開けば、橋が無くても通り抜けられる"), Reaches(*Tunnel, { Switch->Target }, Exit));
	}
	return true;
}

// 外：30 度以下の坂だけで、サイナス城下からふもとの口と、動かした町・ラバン城の 2 階まで歩け、外の口から目的地まで歩ける。動かした町に水がかからない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsMountainTunnelReachTest, "Evs.Core.WorldDungeons.MountainReach", EvsMountainTunnelTest::Flags)
bool FEvsMountainTunnelReachTest::RunTest(const FString& Parameters)
{
	using namespace EvsMountainTunnelTest;
	FEvsWorldDoc Doc;
	if (!TestTrue(TEXT("W1 を読める"), LoadW1(Doc)))
	{
		return false;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(Base, Plan);
	const FEvsMaskTerrain* Mask = Base.GetMaskTerrain();
	if (!TestNotNull(TEXT("W1 は分類つきの地形"), Mask))
	{
		return false;
	}

	// 世界を 4m の升に分け、出来上がりの地面で、立てる升を決める。
	const double CellM = 4.0, Half = Doc.World.SizeM * 0.5;
	const int32 Count = static_cast<int32>(Doc.World.SizeM / CellM);
	auto At = [Count](int32 X, int32 Y) { return X * Count + Y; };
	auto CellOf = [=](const FVector2D& P) { return FIntPoint(FMath::Clamp(static_cast<int32>((P.X + Half) / CellM), 1, Count - 2), FMath::Clamp(static_cast<int32>((P.Y + Half) / CellM), 1, Count - 2)); };
	TArray<float> Height;
	Height.SetNumUninitialized(Count * Count);
	ParallelFor(Count, [&](int32 X)
	{
		for (int32 Y = 0; Y < Count; ++Y)
		{
			Height[At(X, Y)] = static_cast<float>(Terrain.HeightM(-Half + (X + 0.5) * CellM, -Half + (Y + 0.5) * CellM));
		}
	});
	const double MaxGrade = FMath::Tan(FMath::DegreesToRadians(30.0));
	TArray<uint8> Stand;
	Stand.SetNumZeroed(Count * Count);
	ParallelFor(Count - 2, [&](int32 Index)
	{
		const int32 X = Index + 1;
		for (int32 Y = 1; Y < Count - 1; ++Y)
		{
			const double GradeX = (Height[At(X + 1, Y)] - Height[At(X - 1, Y)]) / (2.0 * CellM);
			const double GradeY = (Height[At(X, Y + 1)] - Height[At(X, Y - 1)]) / (2.0 * CellM);
			const FVector2D P(-Half + (X + 0.5) * CellM, -Half + (Y + 0.5) * CellM);
			Stand[At(X, Y)] = GradeX * GradeX + GradeY * GradeY <= MaxGrade * MaxGrade && !IsDeepWater(Doc, *Mask, P, Height[At(X, Y)]);
		}
	});
	auto Reach = [&](const FVector2D& Start)
	{
		TArray<uint8> Seen;
		Seen.SetNumZeroed(Count * Count);
		TArray<FIntPoint> Queue;
		Queue.Add(CellOf(Start));
		Seen[At(Queue[0].X, Queue[0].Y)] = 1;
		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			const FIntPoint Cell = Queue[Head];
			for (const FIntPoint& Step : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
			{
				const int32 X = Cell.X + Step.X, Y = Cell.Y + Step.Y;
				if (Stand[At(X, Y)] && !Seen[At(X, Y)])
				{
					Seen[At(X, Y)] = 1;
					Queue.Add(FIntPoint(X, Y));
				}
			}
		}
		return Seen;
	};
	auto Has = [&](const TArray<uint8>& Seen, const FVector2D& P) { const FIntPoint Cell = CellOf(P); return Seen[At(Cell.X, Cell.Y)] != 0; };

	const FEvsTownDef* Sinas = FindTownByName(Doc, TEXT("サイナス城下"));
	const FEvsTownDef* IcePalace = FindTownByName(Doc, TEXT("アイスパレス"));
	if (!TestTrue(TEXT("サイナス城下とアイスパレスがある"), Sinas && IcePalace))
	{
		return false;
	}
	const TArray<uint8> FromSinas = Reach(Sinas->Center);
	struct FTunnel { const TCHAR* Key; const TCHAR* Goal; };	// Goal が空なら、アイスパレスの町
	for (const FTunnel& Row : { FTunnel{ TEXT("ice_tunnel"), TEXT("") }, FTunnel{ TEXT("elda_tunnel"), TEXT("elda_tower") }, FTunnel{ TEXT("agura_tunnel"), TEXT("agura_tower") }, FTunnel{ TEXT("aranas_tunnel"), TEXT("aranas_tower") } })
	{
		const FEvsWorldDungeon* Tunnel = FindDungeon(Doc, Row.Key);
		const FEvsWorldDungeon* Tower = FindDungeon(Doc, Row.Goal);
		if (!TestTrue(FString(Row.Key) + TEXT(" と目的地がある"), Tunnel && (Tower || FString(Row.Goal).IsEmpty())))
		{
			continue;
		}
		const FVector2D Goal = Tower ? EntranceM(*Tower) : IcePalace->Center;
		TestTrue(FString(Row.Key) + TEXT(" のふもとの口へ、歩いて来られる"), Has(FromSinas, EntranceM(*Tunnel)));
		TestTrue(FString(Row.Key) + TEXT(" の外の口から、目的地へ歩いて行ける"), Has(Reach(FVector2D(Tunnel->ExitToX, Tunnel->ExitToY)), Goal));
	}

	for (const TCHAR* Name : { TEXT("ラバン城"), TEXT("イシュ") })
	{
		const FEvsTownDef* Town = FindTownByName(Doc, Name);
		if (!TestNotNull(FString(Name) + TEXT(" がある"), Town))
		{
			continue;
		}
		TestTrue(FString(Name) + TEXT(" へ、歩いて行ける"), Has(FromSinas, Town->Center));
		int32 Wet = 0;
		const double Radius = Town->RadiusM + 20.0;
		for (double DX = -Radius; DX <= Radius; DX += 5.0)
		{
			for (double DY = -Radius; DY <= Radius; DY += 5.0)
			{
				const FVector2D P = Town->Center + FVector2D(DX, DY);
				Wet += DX * DX + DY * DY <= Radius * Radius && IsDeepWater(Doc, *Mask, P, Terrain.HeightM(P.X, P.Y)) ? 1 : 0;
			}
		}
		TestEqual(FString(Name) + TEXT(" の円とその外 20m に、入れない水が無い"), Wet, 0);
	}
	const FEvsWorldDungeon* Upper = FindDungeon(Doc, TEXT("raban_2f"));
	TestTrue(TEXT("ラバン城の 2 階の入口へ、歩いて行ける"), Upper && Has(FromSinas, EntranceM(*Upper)));
	return true;
}

#endif
