#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include <limits>
#include "EvsTerrain.h"
#include "EvsWorldDoc.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const EAutomationTestFlags EvsCoreTestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	FEvsWorldDoc MakeSampleDoc()
	{
		FEvsWorldDoc Doc;
		Doc.World.WorldId = TEXT("TEST");
		Doc.World.Name = TEXT("試験");
		Doc.World.Seed = 12345;
		Doc.World.SizeM = 4032;
		Doc.World.NextSerial = 1;

		FEvsMountainDef Mountain;
		Mountain.Id = EvsWorldDocOps::IssueId(Doc, TEXT("MTN"));
		Mountain.Center = FVector2D(1000.0, -1000.0);
		Mountain.RadiusM = FVector2D(400.0, 300.0);
		Doc.Sketch.Mountains.Add(Mountain);

		FEvsTownDef Town;
		Town.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
		Town.Name = TEXT("試験町");
		Town.Center = FVector2D(100.0, 200.0);
		Town.RadiusM = 80.0;
		Town.BuildingQuota.Add(TEXT("House"), 2);
		Town.BuildingQuota.Add(TEXT("Inn"), 1);	// 手で置いた宿の分（制約 7。DEC-164）
		FEvsBuildingDef Building;
		Building.Id = EvsWorldDocOps::IssueId(Doc, TEXT("BLD"));
		Building.Type = EEvsBuildingType::Inn;
		Building.Placement = EEvsPlacement::Manual;
		Building.LocalPos = EvsWorldDocOps::QuantizePoint(FVector2D(10.12345, -5.98765));
		Town.Buildings.Add(Building);
		Doc.Towns.Add(Town);
		return Doc;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCoreTerrainDeterminismTest, "Evs.Core.Terrain.Determinism", EvsCoreTestFlags)
bool FEvsCoreTerrainDeterminismTest::RunTest(const FString& Parameters)
{
	FEvsTerrainSettings Settings;
	Settings.Seed = 20261127;
	TArray<FEvsMountainDef> Mountains;
	FEvsMountainDef Mountain;
	Mountain.Center = FVector2D(1400.0, -1400.0);
	Mountain.RadiusM = FVector2D(500.0, 400.0);
	Mountain.YawDeg = 20.0;
	Mountain.PeakHeightM = 420.0;
	Mountains.Add(Mountain);

	const FEvsTerrainSampler A(Settings, Mountains);
	const FEvsTerrainSampler B(Settings, Mountains);
	bool bSame = true;
	double MinHeight = TNumericLimits<double>::Max();
	double MaxHeight = TNumericLimits<double>::Lowest();
	for (int32 Index = 0; Index < 2000; ++Index)
	{
		const double X = -2000.0 + (Index * 37) % 4000;
		const double Y = -2000.0 + (Index * 91) % 4000;
		const double HA = A.BaseHeight(X, Y);
		bSame &= (HA == B.BaseHeight(X, Y));
		MinHeight = FMath::Min(MinHeight, HA);
		MaxHeight = FMath::Max(MaxHeight, HA);
	}
	TestTrue(TEXT("同じ設定なら同じ高さになる"), bSame);
	TestTrue(TEXT("高さが Landscape の表せる範囲（-112m〜+912m）に入る"), MinHeight > -112.0 && MaxHeight < 912.0);
	TestTrue(TEXT("山地の中心は平地より高い"), A.BaseHeight(1400.0, -1400.0) > A.BaseHeight(-1500.0, 1500.0) + 100.0);

	Settings.Seed = 20261128;
	const FEvsTerrainSampler C(Settings, Mountains);
	TestTrue(TEXT("種を変えると高さが変わる"), A.BaseHeight(123.0, 456.0) != C.BaseHeight(123.0, 456.0));

	// 連続性：1m 離れた地点の高さの差が極端でない。
	double MaxStep = 0.0;
	for (int32 Index = 0; Index < 2000; ++Index)
	{
		const double X = -1900.0 + Index * 1.9;
		MaxStep = FMath::Max(MaxStep, FMath::Abs(A.BaseHeight(X + 1.0, 50.0) - A.BaseHeight(X, 50.0)));
	}
	TestTrue(TEXT("1m あたりの高低差が 3m 未満（不連続がない）"), MaxStep < 3.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCoreDocRoundTripTest, "Evs.Core.Doc.RoundTrip", EvsCoreTestFlags)
bool FEvsCoreDocRoundTripTest::RunTest(const FString& Parameters)
{
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("EvsTests") / TEXT("DocRoundTrip");
	IFileManager::Get().DeleteDirectory(*Dir, false, true);

	const FEvsWorldDoc Doc = MakeSampleDoc();
	TArray<FString> Errors;
	TestTrue(TEXT("保存できる"), EvsWorldDocIO::Save(Dir, Doc, Errors));
	FEvsWorldDoc Loaded;
	TestTrue(TEXT("読み込める"), EvsWorldDocIO::Load(Dir, Loaded, Errors));
	for (const FString& Error : Errors)
	{
		AddError(Error);
	}
	TestEqual(TEXT("世界ID"), Loaded.World.WorldId, Doc.World.WorldId);
	TestEqual(TEXT("次の番号"), Loaded.World.NextSerial, Doc.World.NextSerial);
	TestEqual(TEXT("町の数"), Loaded.Towns.Num(), 1);
	if (Loaded.Towns.Num() == 1 && Loaded.Towns[0].Buildings.Num() == 1)
	{
		const FEvsBuildingDef& Building = Loaded.Towns[0].Buildings[0];
		TestEqual(TEXT("建物の種類"), Building.Type, EEvsBuildingType::Inn);
		TestEqual(TEXT("建物の配置の種類"), Building.Placement, EEvsPlacement::Manual);
		TestTrue(TEXT("丸めた位置が往復で変わらない"), Building.LocalPos == Doc.Towns[0].Buildings[0].LocalPos);
		TestEqual(TEXT("建物の数の指定"), Loaded.Towns[0].BuildingQuota.FindRef(TEXT("House")), 2);
	}
	else
	{
		AddError(TEXT("建物が読み戻せていない"));
	}

	// もう一度保存しても中身が変わらない（往復で差が出ない）。
	FString First;
	FString Second;
	FFileHelper::LoadFileToString(First, *(Dir / TEXT("towns") / (Doc.Towns[0].Id + TEXT(".json"))));
	TestTrue(TEXT("読んだ文書を保存し直せる"), EvsWorldDocIO::Save(Dir, Loaded, Errors));
	FFileHelper::LoadFileToString(Second, *(Dir / TEXT("towns") / (Doc.Towns[0].Id + TEXT(".json"))));
	TestTrue(TEXT("保存し直したファイルが一致する"), !First.IsEmpty() && First == Second);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCoreDocValidateTest, "Evs.Core.Doc.Validate", EvsCoreTestFlags)
bool FEvsCoreDocValidateTest::RunTest(const FString& Parameters)
{
	{
		TArray<FString> Errors;
		TestTrue(TEXT("正しい文書は合格する"), EvsWorldDocOps::Validate(MakeSampleDoc(), Errors));
	}
	{
		FEvsWorldDoc Doc = MakeSampleDoc();
		Doc.Towns[0].Buildings[0].Id = Doc.Towns[0].Id;
		TArray<FString> Errors;
		TestFalse(TEXT("ID の重複を拒否する"), EvsWorldDocOps::Validate(Doc, Errors));
	}
	{
		FEvsWorldDoc Doc = MakeSampleDoc();
		Doc.Towns[0].Center.X = std::numeric_limits<double>::quiet_NaN();
		TArray<FString> Errors;
		TestFalse(TEXT("NaN を拒否する"), EvsWorldDocOps::Validate(Doc, Errors));
	}
	{
		FEvsWorldDoc Doc = MakeSampleDoc();
		Doc.Towns[0].Center = FVector2D(1990.0, 0.0);
		TArray<FString> Errors;
		TestFalse(TEXT("世界の範囲外の町を拒否する"), EvsWorldDocOps::Validate(Doc, Errors));
	}
	{
		FEvsWorldDoc Doc = MakeSampleDoc();
		Doc.World.FormatVersion = 99;
		TArray<FString> Errors;
		TestFalse(TEXT("新しすぎる formatVersion を拒否する"), EvsWorldDocOps::Validate(Doc, Errors));
	}
	{
		FEvsWorldDoc Doc = MakeSampleDoc();
		FEvsConnectionDef Connection;
		Connection.Id = EvsWorldDocOps::IssueId(Doc, TEXT("CON"));
		Connection.FromTown = Doc.Towns[0].Id;
		Connection.ToTown = TEXT("TWN-999999");
		Doc.Roads.Connections.Add(Connection);
		TArray<FString> Errors;
		TestFalse(TEXT("参照切れを拒否する"), EvsWorldDocOps::Validate(Doc, Errors));
	}
	{
		FEvsWorldDoc Doc = MakeSampleDoc();
		Doc.World.NextSerial = 1;
		TArray<FString> Errors;
		TestFalse(TEXT("使われた番号より小さい nextSerial を拒否する"), EvsWorldDocOps::Validate(Doc, Errors));
	}
	{
		FEvsWorldDoc Doc = MakeSampleDoc();
		Doc.Towns[0].BuildingQuota.Remove(TEXT("Inn"));
		TArray<FString> Errors;
		TestFalse(TEXT("制約 7：建物の数が割り当てより多いと拒否する"), EvsWorldDocOps::Validate(Doc, Errors));
	}
	{
		FEvsWorldDoc Doc = MakeSampleDoc();
		FEvsTownDef Other;
		Other.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
		Other.Name = TEXT("相手の町");
		Other.Center = FVector2D(-600.0, 200.0);
		Doc.Towns.Add(Other);
		FEvsTownDef Third = Other;
		Third.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
		Third.Center = FVector2D(-600.0, -600.0);
		Doc.Towns.Add(Third);
		FEvsConnectionDef Connection;
		Connection.Id = EvsWorldDocOps::IssueId(Doc, TEXT("CON"));
		Connection.FromTown = Doc.Towns[0].Id;
		Connection.ToTown = Other.Id;
		Doc.Roads.Connections.Add(Connection);
		{
			TArray<FString> Errors;
			TestTrue(FString::Printf(TEXT("制約 3：補完の前（門が無い）はよい：%s"), *FString::Join(Errors, TEXT(" / "))), EvsWorldDocOps::Validate(Doc, Errors));
		}
		FEvsGateDef Gate;
		Gate.Id = EvsWorldDocOps::IssueId(Doc, TEXT("GAT"));
		Gate.ConnectionId = Connection.Id;
		FEvsWorldDoc Dup = Doc;
		Dup.Towns[0].Gates.Add(Gate);
		FEvsGateDef Gate2 = Gate;
		Gate2.Id = EvsWorldDocOps::IssueId(Dup, TEXT("GAT"));
		Dup.Towns[0].Gates.Add(Gate2);
		TArray<FString> Errors;
		TestFalse(TEXT("制約 3：同じ接続の門が 2 つあると拒否する"), EvsWorldDocOps::Validate(Dup, Errors));
		FEvsWorldDoc Wrong = Doc;
		Wrong.Towns[2].Gates.Add(Gate);
		Errors.Reset();
		TestFalse(TEXT("制約 3：接続の端でない町の門を拒否する"), EvsWorldDocOps::Validate(Wrong, Errors));
	}
	{
		FEvsWorldDoc Doc = MakeSampleDoc();
		FEvsProtectArea Area;
		Area.Id = EvsWorldDocOps::IssueId(Doc, TEXT("PRT"));
		Area.Polygon = { FVector2D(0, 0), FVector2D(50, 50), FVector2D(50, 0), FVector2D(0, 50) };	// 8 の字
		Doc.Protect.Areas.Add(Area);
		TArray<FString> Errors;
		TestFalse(TEXT("CHK-02：自分と交わる保護範囲を拒否する"), EvsWorldDocOps::Validate(Doc, Errors));
		Doc.Protect.Areas[0].Polygon = { FVector2D(1900, 0), FVector2D(2100, 0), FVector2D(2100, 50) };
		Errors.Reset();
		TestFalse(TEXT("制約 6：世界の外の保護範囲を拒否する"), EvsWorldDocOps::Validate(Doc, Errors));
	}
	{
		FEvsWorldDoc Doc = MakeSampleDoc();
		const FString A = EvsWorldDocOps::IssueId(Doc, TEXT("BLD"));
		const FString B = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
		TestTrue(TEXT("発番した ID の番号が重複しない"), A.Right(6) != B.Right(6));
	}
	{
		FEvsTownDef Town;
		Town.Center = FVector2D(100.0, -50.0);
		Town.YawDeg = 37.0;
		const FVector2D Local(12.5, -7.25);
		const FVector2D Back = EvsWorldDocOps::WorldToTown(Town, EvsWorldDocOps::TownToWorld(Town, Local));
		TestTrue(TEXT("町座標と世界座標の往復が一致する"), Back.Equals(Local, 1e-9));
	}
	return true;
}

// 生成コア（EvsWorldCore）は Engine に頼らない（受入 P1。生成コアを画面なしでも、エンジンの版が変わっても同じに動かすため。DEC-159）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsCoreNoEngineTest, "Evs.Core.Module.NoEngineDependency", EvsCoreTestFlags)
bool FEvsCoreNoEngineTest::RunTest(const FString& Parameters)
{
	FString Text;
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Source") / TEXT("EvsWorldCore") / TEXT("EvsWorldCore.Build.cs"));
	if (!TestTrue(TEXT("EvsWorldCore.Build.cs を読める"), FFileHelper::LoadFileToString(Text, *Path)))
	{
		return false;
	}
	TestFalse(TEXT("EvsWorldCore の依存に Engine が無い"), Text.Contains(TEXT("\"Engine\"")));
	return true;
}

#endif
