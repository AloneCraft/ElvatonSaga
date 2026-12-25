// 足場の悪い所（ぬかるみ・岩場。GameData/footing_areas.json。仕様書 11.03、決定記録 DEC-314 の (4)）の受入の試験。
// 確かめるのは外から見える結果だけ：位置ごとの倍率・読み込みの断り方・主人公の歩く最大の速さ・仲間と敵の歩く速さ。
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "JsonObjectConverter.h"
#include "EvsFooting.h"
#include "EvsFootingData.h"
#include "EvsGameSubsystems.h"
#include "EvsGameFramework.h"
#include "EvsUnitSubsystem.h"
#include "EvsReviewChecks.h"
#include "EvsTestTiming.h"
#include "EvsTestParty.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EvsFootingAcceptance
{
	const EAutomationTestFlags FootingFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter;

	// 軸に沿った四角（m）の領域。
	FEvsFootingArea FootBox(const TCHAR* Id, const TCHAR* Kind, float Scale, double MinX, double MinY, double MaxX, double MaxY)
	{
		FEvsFootingArea Area;
		Area.Id = FName(Id);
		Area.Kind = FName(Kind);
		Area.SpeedScale = Scale;
		Area.SetPolygon({ FVector2D(MinX, MinY), FVector2D(MaxX, MinY), FVector2D(MaxX, MaxY), FVector2D(MinX, MaxY) });
		return Area;
	}

	FEvsFootingAreaDef FootDef(const TCHAR* Id, const TCHAR* World, const TCHAR* Kind, float Scale, int32 Points)
	{
		FEvsFootingAreaDef Def;
		Def.Id = FName(Id);
		Def.World = World;
		Def.Kind = Kind;
		Def.SpeedScale = Scale;
		for (int32 I = 0; I < Points; ++I)
		{
			FEvsFootingPoint Point;
			Point.X = I == 1 || I == 2 ? 10.0 : 0.0;
			Point.Y = I >= 2 ? 10.0 : 0.0;
			Def.Polygon.Add(Point);
		}
		return Def;
	}

	bool FootHasError(const TArray<FString>& Errors, const TCHAR* Part)
	{
		return Errors.ContainsByPredicate([Part](const FString& E) { return E.Contains(Part); });
	}

	bool FootNear(float A, float B)
	{
		return FMath::IsNearlyEqual(A, B, 0.001f);
	}
}

// 位置ごとの倍率：内は倍率・外は 1・重なりは小さい方・世界の ID が合わないものは使わない・点が 3 つ未満は無いのと同じ。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFootingScaleTest, "Evs.Game.Footing.Scale", EvsFootingAcceptance::FootingFlags)
bool FEvsFootingScaleTest::RunTest(const FString& Parameters)
{
	using namespace EvsFootingAcceptance;
	TArray<FEvsFootingArea> Areas;
	TestTrue(TEXT("領域が無ければ倍率 1"), FootNear(EvsFooting::ScaleAt(Areas, 5.0, 5.0), 1.f));
	Areas.Add(FootBox(TEXT("mud"), TEXT("mud"), 0.4f, 0.0, 0.0, 100.0, 100.0));
	TestTrue(TEXT("四角の内側は 0.4"), FootNear(EvsFooting::ScaleAt(Areas, 50.0, 50.0), 0.4f));
	TestTrue(TEXT("四角の外側（X が大きい）は 1"), FootNear(EvsFooting::ScaleAt(Areas, 101.0, 50.0), 1.f));
	TestTrue(TEXT("四角の外側（Y が負）は 1"), FootNear(EvsFooting::ScaleAt(Areas, 50.0, -1.0), 1.f));
	// 重なり：小さい方。重なりの外では、それぞれの倍率。
	Areas.Add(FootBox(TEXT("rock"), TEXT("rock"), 0.3f, 40.0, 40.0, 140.0, 60.0));
	TestTrue(TEXT("重なりの中は小さい方の 0.3"), FootNear(EvsFooting::ScaleAt(Areas, 50.0, 50.0), 0.3f));
	TestTrue(TEXT("ぬかるみだけの所は 0.4"), FootNear(EvsFooting::ScaleAt(Areas, 10.0, 10.0), 0.4f));
	TestTrue(TEXT("岩場だけの所は 0.3"), FootNear(EvsFooting::ScaleAt(Areas, 120.0, 50.0), 0.3f));
	// 凹んだ形（L の字）：へこみの中は外。
	FEvsFootingArea LShape;
	LShape.SpeedScale = 0.5f;
	LShape.SetPolygon({ FVector2D(0, 0), FVector2D(30, 0), FVector2D(30, 10), FVector2D(10, 10), FVector2D(10, 30), FVector2D(0, 30) });
	const TArray<FEvsFootingArea> OnlyL = { LShape };
	TestTrue(TEXT("L の字の腕の中は 0.5"), FootNear(EvsFooting::ScaleAt(OnlyL, 5.0, 25.0), 0.5f));
	TestTrue(TEXT("L の字のへこみの中は 1"), FootNear(EvsFooting::ScaleAt(OnlyL, 20.0, 20.0), 1.f));

	// 世界の ID が合うものだけを選ぶ。
	FEvsFootingFile File;
	File.Areas.Add(FootDef(TEXT("A"), TEXT("W1"), TEXT("mud"), 0.4f, 4));
	File.Areas.Add(FootDef(TEXT("B"), TEXT("W2"), TEXT("rock"), 0.3f, 4));
	TestEqual(TEXT("W1 に使うのは 1 つ"), EvsFootingData::Select(File, TEXT("W1")).Num(), 1);
	TestEqual(TEXT("W2 に使うのは 1 つ"), EvsFootingData::Select(File, TEXT("W2")).Num(), 1);
	TestEqual(TEXT("どの領域にも合わない世界では 0"), EvsFootingData::Select(File, TEXT("minimal")).Num(), 0);
	const TArray<FEvsFootingArea> ForW1 = EvsFootingData::Select(File, TEXT("W1"));
	TestTrue(TEXT("W1 の領域の中は 0.4（0〜10m の四角）"), FootNear(EvsFooting::ScaleAt(ForW1, 5.0, 5.0), 0.4f));
	TestTrue(TEXT("W1 の領域の外は 1"), FootNear(EvsFooting::ScaleAt(ForW1, 50.0, 5.0), 1.f));
	return true;
}

// 実際の footing_areas.json：読めて検査を通り、ぬかるみ（0.4）と岩場（0.3）があり、川底の中ほどは 0.4・岩場の中心は 0.3（重なりは小さい方）・町の中心は 1。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFootingLoadTest, "Evs.Game.Footing.Load", EvsFootingAcceptance::FootingFlags)
bool FEvsFootingLoadTest::RunTest(const FString& Parameters)
{
	using namespace EvsFootingAcceptance;
	FEvsMasterData Data;
	TArray<FString> Errors;
	TestTrue(TEXT("実際のマスターデータが読める（footing_areas.json の検査も通る）"), Data.LoadFrom(UEvsMasterDataSubsystem::GetGameDataDirectory(), Errors));
	TestEqual(TEXT("読み込みの誤りは無い"), Errors.Num(), 0);
	const FEvsFootingAreaDef* Mud = Data.Footing.Areas.FindByPredicate([](const FEvsFootingAreaDef& A) { return A.Id == FName(TEXT("FOOT-sinas-mud")); });
	const FEvsFootingAreaDef* Rock = Data.Footing.Areas.FindByPredicate([](const FEvsFootingAreaDef& A) { return A.Id == FName(TEXT("FOOT-sinas-rock")); });
	if (!TestNotNull(TEXT("FOOT-sinas-mud がある"), Mud) || !TestNotNull(TEXT("FOOT-sinas-rock がある"), Rock))
	{
		return false;
	}
	TestEqual(TEXT("ぬかるみの種類"), Mud->Kind, FString(TEXT("mud")));
	TestEqual(TEXT("岩場の種類"), Rock->Kind, FString(TEXT("rock")));
	TestTrue(TEXT("ぬかるみは 0.4 倍"), FootNear(Mud->SpeedScale, 0.4f));
	TestTrue(TEXT("岩場は 0.3 倍"), FootNear(Rock->SpeedScale, 0.3f));
	TestEqual(TEXT("ぬかるみは世界 W1"), Mud->World, FString(TEXT("W1")));
	const TArray<FEvsFootingArea> Areas = EvsFootingData::Select(Data.Footing, TEXT("W1"));
	TestEqual(TEXT("W1 の領域は 3 つ（ぬかるみ・岩場・シバイの湖の湿原）"), Areas.Num(), 3);
	const FEvsFootingAreaDef* Marsh = Data.Footing.Areas.FindByPredicate([](const FEvsFootingAreaDef& A) { return A.Id == FName(TEXT("FOOT-shibai-marsh")); });
	if (TestNotNull(TEXT("FOOT-shibai-marsh がある（説明書の湿原。DEC-327）"), Marsh))
	{
		TestEqual(TEXT("湿原の種類"), Marsh->Kind, FString(TEXT("marsh")));
		TestTrue(TEXT("湿原は 0.4 倍"), FootNear(Marsh->SpeedScale, 0.4f));
		TestTrue(TEXT("湖の中心のあたり（985, 1850）は 0.4"), FootNear(EvsFooting::ScaleAt(Areas, 985.0, 1850.0), 0.4f));
	}
	TestTrue(TEXT("川の中心線の中ほど（−867.5, −3045）はぬかるみ 0.4"), FootNear(EvsFooting::ScaleAt(Areas, -867.5, -3045.0), 0.4f));
	TestTrue(TEXT("岩場の中心（−786, −3117）は 0.3（ぬかるみと重なっても小さい方）"), FootNear(EvsFooting::ScaleAt(Areas, -786.0, -3117.0), 0.3f));
	TestTrue(TEXT("町の中心（−1035, −2807）は 1（町の半径 80m の内側は除く）"), FootNear(EvsFooting::ScaleAt(Areas, -1035.0, -2807.0), 1.f));
	TestTrue(TEXT("川から遠い所（−700, −3000）は 1"), FootNear(EvsFooting::ScaleAt(Areas, -700.0, -3000.0), 1.f));
	TestEqual(TEXT("別の世界では領域なし"), EvsFootingData::Select(Data.Footing, TEXT("W2")).Num(), 0);
	return true;
}

// 読み込みの誤りの検出：点が 3 つ未満・speedScale が 0 以下か 1 超え（書き忘れの 0 を含む）・kind が不明・ID が空か重複・world が空。
// あわせて、JSON の項目名（id・world・kind・speedScale・polygon の x と y）が型へ読めること。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFootingValidateTest, "Evs.Game.Footing.Validate", EvsFootingAcceptance::FootingFlags)
bool FEvsFootingValidateTest::RunTest(const FString& Parameters)
{
	using namespace EvsFootingAcceptance;
	{
		FEvsFootingFile Good;
		Good.Areas.Add(FootDef(TEXT("A"), TEXT("W1"), TEXT("mud"), 0.4f, 4));
		Good.Areas.Add(FootDef(TEXT("B"), TEXT("W1"), TEXT("rock"), 1.f, 3));
		TArray<FString> Errors;
		TestTrue(TEXT("正しい形は通る（倍率 1 ちょうども可・点 3 つも可）"), EvsFootingData::Validate(Good, Errors));
		TestEqual(TEXT("誤りは無い"), Errors.Num(), 0);
	}
	struct FCase { const TCHAR* Label; FEvsFootingAreaDef Def; const TCHAR* Expect; };
	TArray<FCase> Cases;
	Cases.Add({ TEXT("点が 2 つ"), FootDef(TEXT("A"), TEXT("W1"), TEXT("mud"), 0.4f, 2), TEXT("polygon") });
	Cases.Add({ TEXT("点が無い"), FootDef(TEXT("A"), TEXT("W1"), TEXT("mud"), 0.4f, 0), TEXT("polygon") });
	Cases.Add({ TEXT("倍率が 0（書き忘れと同じ）"), FootDef(TEXT("A"), TEXT("W1"), TEXT("mud"), 0.f, 4), TEXT("speedScale") });
	Cases.Add({ TEXT("倍率が負"), FootDef(TEXT("A"), TEXT("W1"), TEXT("mud"), -0.5f, 4), TEXT("speedScale") });
	Cases.Add({ TEXT("倍率が 1 より大きい"), FootDef(TEXT("A"), TEXT("W1"), TEXT("mud"), 1.5f, 4), TEXT("speedScale") });
	Cases.Add({ TEXT("kind が不明"), FootDef(TEXT("A"), TEXT("W1"), TEXT("swamp"), 0.4f, 4), TEXT("kind") });
	{
		FEvsFootingFile MarshFile;
		MarshFile.Areas.Add(FootDef(TEXT("M"), TEXT("W1"), TEXT("marsh"), 0.4f, 4));
		TArray<FString> MarshErrors;
		TestTrue(TEXT("kind の marsh（湿原）は通る"), EvsFootingData::Validate(MarshFile, MarshErrors));
	}
	Cases.Add({ TEXT("kind が空"), FootDef(TEXT("A"), TEXT("W1"), TEXT(""), 0.4f, 4), TEXT("kind") });
	Cases.Add({ TEXT("ID が空"), FootDef(TEXT(""), TEXT("W1"), TEXT("mud"), 0.4f, 4), TEXT("ID") });
	Cases.Add({ TEXT("world が空"), FootDef(TEXT("A"), TEXT(""), TEXT("mud"), 0.4f, 4), TEXT("world") });
	for (const FCase& Case : Cases)
	{
		FEvsFootingFile File;
		File.Areas.Add(Case.Def);
		TArray<FString> Errors;
		TestFalse(*FString::Printf(TEXT("%s は断る"), Case.Label), EvsFootingData::Validate(File, Errors));
		TestTrue(*FString::Printf(TEXT("%s：どの項目かを示す（%s）"), Case.Label, Case.Expect), FootHasError(Errors, Case.Expect));
	}
	{
		FEvsFootingFile Dup;
		Dup.Areas.Add(FootDef(TEXT("A"), TEXT("W1"), TEXT("mud"), 0.4f, 4));
		Dup.Areas.Add(FootDef(TEXT("A"), TEXT("W1"), TEXT("rock"), 0.3f, 4));
		TArray<FString> Errors;
		TestFalse(TEXT("ID の重複は断る"), EvsFootingData::Validate(Dup, Errors));
		TestTrue(TEXT("重複を示す"), FootHasError(Errors, TEXT("重複")));
	}
	// 項目名の読み込み（x・y・speedScale など）。
	const FString Text = TEXT("{\"areas\":[{\"id\":\"T\",\"world\":\"W9\",\"kind\":\"rock\",\"speedScale\":0.25,\"polygon\":[{\"x\":1.5,\"y\":-2},{\"x\":3,\"y\":-2},{\"x\":3,\"y\":4}]}]}");
	FEvsFootingFile Parsed;
	if (TestTrue(TEXT("JSON の文字列から読める"), FJsonObjectConverter::JsonObjectStringToUStruct(Text, &Parsed, 0, 0)) && TestEqual(TEXT("領域が 1 つ"), Parsed.Areas.Num(), 1))
	{
		const FEvsFootingAreaDef& Area = Parsed.Areas[0];
		TestTrue(TEXT("id"), Area.Id == FName(TEXT("T")));
		TestEqual(TEXT("world"), Area.World, FString(TEXT("W9")));
		TestEqual(TEXT("kind"), Area.Kind, FString(TEXT("rock")));
		TestTrue(TEXT("speedScale"), FootNear(Area.SpeedScale, 0.25f));
		TestEqual(TEXT("polygon の点の数"), Area.Polygon.Num(), 3);
		if (Area.Polygon.Num() == 3)
		{
			TestTrue(TEXT("polygon の x・y"), FMath::IsNearlyEqual(Area.Polygon[0].X, 1.5) && FMath::IsNearlyEqual(Area.Polygon[0].Y, -2.0) && FMath::IsNearlyEqual(Area.Polygon[2].Y, 4.0));
		}
	}
	return true;
}

// ゲームの中で主人公が足場の悪い所へ入ると、歩く最大の速さが倍率どおりに下がり、出ると戻る。重なれば小さい方。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFootingPlayerTest, "Evs.Game.Footing.Player", EvsFootingAcceptance::FootingFlags)
bool FEvsFootingPlayerTest::RunTest(const FString& Parameters)
{
	using namespace EvsFootingAcceptance;
	using EvsTestTiming::FrameSec;
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	// 場面のデータの敵や物から遠い所（2km 先。世界の座標では X −2000m・Y 2000m）で確かめる。
	const FVector Here(-200000.0, 200000.0, 5000.0);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEvsPlayerCharacter* Hero = World->SpawnActor<AEvsPlayerCharacter>(AEvsPlayerCharacter::StaticClass(), Here, FRotator::ZeroRotator, Params);
	AEvsPlayerController* Controller = World->SpawnActor<AEvsPlayerController>(AEvsPlayerController::StaticClass(), Here, FRotator::ZeroRotator, Params);
	if (!TestNotNull(TEXT("人物の仕組み"), Units) || !TestNotNull(TEXT("主人公"), Hero) || !TestNotNull(TEXT("操作役"), Controller))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	Controller->Possess(Hero);
	Hero->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	Hero->GetCharacterMovement()->GravityScale = 0.f;
	// 確認用の設定（EvsReviewChecks）が入っていると移動が速くなる。ここで見るのは足場の倍率なので、その分を基本の速さに含める。
	const float Base = AEvsPlayerCharacter::BaseWalkSpeedCm * EvsReviewChecks::MoveSpeedScale();
	auto Walk = [Hero, &Wrapper]()
	{
		Wrapper.TickTestWorld(FrameSec);
		return Hero->GetCharacterMovement()->MaxWalkSpeed;
	};

	Units->SetFootingAreas({});
	TestTrue(TEXT("足場の領域が無ければ、基本の速さ"), FootNear(Walk(), Base));
	// いる所（X −2000m・Y 2000m）を含む、ぬかるみの四角。
	Units->SetFootingAreas({ FootBox(TEXT("test_mud"), TEXT("mud"), 0.4f, -2050.0, 1950.0, -1950.0, 2050.0) });
	TestTrue(TEXT("ぬかるみの中は基本の 0.4 倍"), FootNear(Walk(), Base * 0.4f));
	// 外へ出る（東へ 200m）：戻る。
	Hero->SetActorLocation(Here + FVector(0.0, 20000.0, 0.0), false, nullptr, ETeleportType::TeleportPhysics);
	TestTrue(TEXT("ぬかるみを出ると基本の速さへ戻る"), FootNear(Walk(), Base));
	// また入る：下がる。
	Hero->SetActorLocation(Here, false, nullptr, ETeleportType::TeleportPhysics);
	TestTrue(TEXT("入り直すとまた 0.4 倍"), FootNear(Walk(), Base * 0.4f));
	// 岩場（0.3）が重なる所：小さい方。
	Units->SetFootingAreas({ FootBox(TEXT("test_mud"), TEXT("mud"), 0.4f, -2050.0, 1950.0, -1950.0, 2050.0), FootBox(TEXT("test_rock"), TEXT("rock"), 0.3f, -2010.0, 1990.0, -1990.0, 2010.0) });
	TestTrue(TEXT("岩場とぬかるみの重なりは小さい方の 0.3 倍"), FootNear(Walk(), Base * 0.3f));
	// 領域を空に戻す（場面の作り直しなど）：戻る。
	Units->SetFootingAreas({});
	TestTrue(TEXT("領域が無くなれば基本の速さへ戻る"), FootNear(Walk(), Base));

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

// 仲間・敵（Mass の人物）も同じく遅くなり、出ると戻る。確かめるのは「いまの歩く速さ」（人物の処理が使う速さと同じ式）。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsFootingUnitTest, "Evs.Game.Footing.Unit", EvsFootingAcceptance::FootingFlags)
bool FEvsFootingUnitTest::RunTest(const FString& Parameters)
{
	using namespace EvsFootingAcceptance;
	using EvsTestTiming::FrameSec;
	FTestWorldWrapper Wrapper;
	if (!TestTrue(TEXT("ゲーム用のワールドを作れる"), Wrapper.CreateTestWorld(EWorldType::Game)) ||
		!TestTrue(TEXT("ゲームを開始できる"), EvsTestParty::BeginPlayWithEveryone(Wrapper)))
	{
		Wrapper.ForwardErrorMessages(this);
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	UWorld* World = Wrapper.GetTestWorld();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	const UEvsMasterDataSubsystem* Master = World->GetGameInstance()->GetSubsystem<UEvsMasterDataSubsystem>();
	int32 GruntIndex = INDEX_NONE;
	const FEvsUnitTypeDef* Grunt = Master ? Master->Get().FindUnitType(TEXT("enemy_grunt"), &GruntIndex) : nullptr;
	if (!TestNotNull(TEXT("人物の仕組み"), Units) || !TestNotNull(TEXT("敵の種類 enemy_grunt"), Grunt))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	// 世界の座標で X −2000m・Y 2000m のあたり（場面から遠い）。四角のぬかるみの中に 1 体、外（東へ 300m）に 1 体。
	const FVector Inside(-200000.0, 200000.0, 5000.0);
	const FVector Outside = Inside + FVector(0.0, 30000.0, 0.0);
	auto Spawn = [Units, GruntIndex](EEvsTeam Team, const FVector& At)
	{
		FEvsUnitSpawnParams Request;
		Request.Team = Team;
		Request.TypeIndex = GruntIndex;
		Request.Location = At;
		Request.MaxHp = 1000000.f;
		Request.Attack = 0.f;
		Request.SpeedCm = 500.f;
		return Units->SpawnUnit(Request);
	};
	const int32 EnemyIn = Spawn(EEvsTeam::Enemy, Inside);
	const int32 EnemyOut = Spawn(EEvsTeam::Enemy, Outside);
	const int32 AllyIn = Spawn(EEvsTeam::Ally, Inside + FVector(1000.0, 0.0, 0.0));
	if (!TestTrue(TEXT("人物を出せる"), EnemyIn != 0 && EnemyOut != 0 && AllyIn != 0))
	{
		Wrapper.DestroyTestWorld(true);
		return false;
	}
	auto Run = [&Wrapper](float Seconds)
	{
		for (float T = 0.f; T < Seconds; T += FrameSec)
		{
			Wrapper.TickTestWorld(FrameSec);
		}
	};
	Units->SetFootingAreas({});
	Run(0.5f);
	TestTrue(TEXT("領域が無ければ、敵の速さはもとの 500"), FootNear(Units->GetUnitWalkSpeedCm(EnemyIn), 500.f));
	Units->SetFootingAreas({ FootBox(TEXT("test_mud"), TEXT("mud"), 0.4f, -2050.0, 1950.0, -1950.0, 2050.0) });
	Run(0.5f);
	TestTrue(TEXT("ぬかるみの中の敵は 0.4 倍（200）"), FootNear(Units->GetUnitWalkSpeedCm(EnemyIn), 200.f));
	TestTrue(TEXT("ぬかるみの中の敵の足場の倍率は 0.4"), FootNear(Units->GetUnitFootingScale(EnemyIn), 0.4f));
	TestTrue(TEXT("ぬかるみの中の仲間も 0.4 倍（200）"), FootNear(Units->GetUnitWalkSpeedCm(AllyIn), 200.f));
	TestTrue(TEXT("外の敵はもとの 500"), FootNear(Units->GetUnitWalkSpeedCm(EnemyOut), 500.f));
	// 出る：戻る（確かめ直す間隔 0.25 秒より長く待つ）。
	Units->SetUnitLocation(EnemyIn, Outside + FVector(0.0, 30000.0, 0.0));
	Run(0.5f);
	TestTrue(TEXT("ぬかるみを出た敵はもとの 500 へ戻る"), FootNear(Units->GetUnitWalkSpeedCm(EnemyIn), 500.f));
	// 入る：下がる。
	Units->SetUnitLocation(EnemyOut, Inside);
	Run(0.5f);
	TestTrue(TEXT("ぬかるみへ入った敵は 0.4 倍（200）"), FootNear(Units->GetUnitWalkSpeedCm(EnemyOut), 200.f));
	// ストップなどほかの倍率とは掛け合わせる：ストップの間は 0（足場の倍率が掛かっても 0 のまま）。
	TestTrue(TEXT("ストップをかける"), Units->AddUnitStatus(EnemyOut, EEvsStatusKind::Stop, 5.f, 0.f));
	Run(0.1f);
	TestTrue(TEXT("ストップの間は足場の中でも 0"), FootNear(Units->GetUnitWalkSpeedCm(EnemyOut), 0.f));

	Wrapper.ForwardErrorMessages(this);
	Wrapper.DestroyTestWorld(true);
	return true;
}

#endif
