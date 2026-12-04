// 補完（DEC-128）の試験。外から見える性質（冪等・計画の一致・安定性）だけを確かめる。
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "EvsWorldComplete.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
#include "EvsWorldGen.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	bool EvsCmpLoadT1(FAutomationTestBase& Test, FEvsWorldDoc& OutDoc)
	{
		TArray<FString> Errors;
		const bool bOk = EvsWorldDocIO::Load(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("T1")), OutDoc, Errors);
		for (const FString& E : Errors)
		{
			Test.AddError(E);
		}
		return bOk;
	}

	// 両方の底面に 1.5m の余白を付けた長方形が重なるか（編集の検査と同じ）。
	bool EvsCmpOverlap(const FEvsBuildingDef& A, const FEvsBuildingDef& B)
	{
		auto Axes = [](const FEvsBuildingDef& D, FVector2D& U, FVector2D& V, FVector2D& H)
		{
			const double Yaw = FMath::DegreesToRadians(D.LocalYawDeg);
			U = FVector2D(FMath::Cos(Yaw), FMath::Sin(Yaw));
			V = FVector2D(-U.Y, U.X);
			const FVector Size = EvsWorldDocOps::BuildingSizeM(D.Type);	// （幅, 奥行, 高さ）
			H = FVector2D(Size.Y * 0.5 + 1.5, Size.X * 0.5 + 1.5);
		};
		FVector2D AU, AV, AH, BU, BV, BH;
		Axes(A, AU, AV, AH);
		Axes(B, BU, BV, BH);
		for (const FVector2D& Axis : { AU, AV, BU, BV })
		{
			const double RA = FMath::Abs(FVector2D::DotProduct(AU, Axis)) * AH.X + FMath::Abs(FVector2D::DotProduct(AV, Axis)) * AH.Y;
			const double RB = FMath::Abs(FVector2D::DotProduct(BU, Axis)) * BH.X + FMath::Abs(FVector2D::DotProduct(BV, Axis)) * BH.Y;
			if (FMath::Abs(FVector2D::DotProduct(B.LocalPos - A.LocalPos, Axis)) > RA + RB)
			{
				return false;
			}
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldCompleteBasicTest, "Evs.Core.WorldComplete.Basic", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FEvsWorldCompleteBasicTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	if (!EvsCmpLoadT1(*this, Doc))
	{
		return false;
	}
	const FString HashOriginal = EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Doc));

	// 補完は文書へ門・街路・自動の建物・橋の ID を書く。もう一度かけても変わらない（冪等）。
	FEvsWorldDoc Once = Doc;
	TestTrue(TEXT("T1（街路も自動の建物も無い）を補完すると文書が変わる"), EvsWorldComplete::Complete(Once));
	int32 Streets = 0, Autos = 0, Gates = 0;
	for (const FEvsTownDef& Town : Once.Towns)
	{
		Streets += Town.Streets.Num();
		Gates += Town.Gates.Num();
		for (const FEvsBuildingDef& B : Town.Buildings)
		{
			Autos += B.Placement == EEvsPlacement::Auto ? 1 : 0;
		}
	}
	TestTrue(FString::Printf(TEXT("街路・門・自動の建物が書かれる（街路 %d・門 %d・自動 %d）"), Streets, Gates, Autos), Streets > 0 && Gates == 2 * Once.Roads.Connections.Num() && Autos > 0);
	TestTrue(TEXT("橋の ID が書かれる"), Once.Roads.Bridges.Num() == 2 && Once.Roads.Bridges.ContainsByPredicate([](const FEvsBridgeDef& B) { return B.Id.StartsWith(TEXT("BRG-")); }));
	FEvsWorldDoc Twice = Once;
	TestFalse(TEXT("補完した文書をもう一度補完しても変わらない（冪等）"), EvsWorldComplete::Complete(Twice));
	TestEqual(TEXT("冪等：発番の番号も進まない"), Twice.World.NextSerial, Once.World.NextSerial);
	// 計画は補完した文書だけで決まる：補完の前の文書から作っても、補完した文書から作っても同じ。
	TestEqual(TEXT("補完の前と後で計画ハッシュが同じ"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Once)), HashOriginal);

	// 保存して読み直しても、計画ハッシュは変わらない。
	{
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("EvsTests") / TEXT("CompleteRoundTrip"));
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
		TArray<FString> Errors;
		FEvsWorldDoc Loaded;
		const bool bSaved = EvsWorldDocIO::Save(Dir, Once, Errors);
		TestTrue(FString::Printf(TEXT("補完した文書を保存できる（%s）"), *FString::Join(Errors, TEXT(" / "))), bSaved);
		if (bSaved && TestTrue(TEXT("読み直せる"), EvsWorldDocIO::Load(Dir, Loaded, Errors)))
		{
			TestEqual(TEXT("保存して読み直しても計画ハッシュが同じ"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Loaded)), HashOriginal);
			FEvsWorldDoc Again = Loaded;
			TestFalse(TEXT("読み直した文書も補完済み"), EvsWorldComplete::Complete(Again));
		}
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
	}

	// 安定性（受入 P3）：手置きの建物を 15m 動かしても、それと重ならない自動の建物は位置が変わらない。
	{
		FEvsWorldDoc Edited = Once;
		const FString TownId = Edited.Towns[0].Id;
		FVector2D Spot;
		FString NewId, Error;
		if (TestTrue(TEXT("空き地が見つかる"), EvsWorldEdit::FindFreeSpot(Edited, TownId, EEvsBuildingType::House, Spot))
			&& TestTrue(TEXT("手置きの民家を足せる"), EvsWorldEdit::AddBuilding(Edited, TownId, EEvsBuildingType::House, Spot, 0.0, NewId, Error)))
		{
			const FEvsWorldDoc Before = Edited;
			EvsWorldComplete::Complete(Edited);
			const FEvsWorldDoc Settled = Edited;	// 足した後の補完で落ち着いた状態
			bool bMoved = false;
			for (const FVector2D& Delta : { FVector2D(15.0, 0.0), FVector2D(-15.0, 0.0), FVector2D(0.0, 15.0), FVector2D(0.0, -15.0) })
			{
				FEvsWorldDoc Try = Settled;
				if (EvsWorldEdit::MoveBuilding(Try, NewId, Spot + Delta, 0.0, Error))
				{
					EvsWorldComplete::Complete(Try);
					const FEvsBuildingDef* Moved = Try.FindBuilding(NewId);
					int32 Same = 0, Changed = 0, Unexplained = 0;
					for (const FEvsBuildingDef& Old : Settled.FindTown(TownId)->Buildings)
					{
						if (Old.Placement != EEvsPlacement::Auto)
						{
							continue;
						}
						const FEvsBuildingDef* Now = Try.FindBuilding(Old.Id);
						if (Now && Now->LocalPos == Old.LocalPos && Now->LocalYawDeg == Old.LocalYawDeg)
						{
							++Same;
							continue;
						}
						++Changed;
						// 位置が変わった（または消えた）自動の建物は、動かした先の建物と重なっていたものか、
						// 動かした建物の支道（扉から街路へ引く道）にかかったもの。
						bool bExplained = Moved && EvsCmpOverlap(*Moved, Old);
						if (!bExplained)
						{
							const FEvsGenPlan TryPlan = EvsWorldGen::BuildPlan(Try);
							const FEvsTownDef& TownDef = *Try.FindTown(TownId);
							const FVector2D OldWorld = EvsWorldDocOps::TownToWorld(TownDef, Old.LocalPos);
							const FVector Size = EvsWorldDocOps::BuildingSizeM(Old.Type);
							const double Reach = 0.5 * FMath::Sqrt(Size.X * Size.X + Size.Y * Size.Y) + 1.5;
							for (const FEvsGenStrip& Strip : TryPlan.Streets)
							{
								if (!Strip.OwnerId.EndsWith(TEXT("/ACCESS/") + NewId))
								{
									continue;
								}
								for (int32 K = 1; K < Strip.PointsM.Num(); ++K)
								{
									const FVector2D A = Strip.PointsM[K - 1], B = Strip.PointsM[K];
									const double T = FMath::Clamp(FVector2D::DotProduct(OldWorld - A, B - A) / FMath::Max(1e-9, (B - A).SizeSquared()), 0.0, 1.0);
									bExplained |= FVector2D::Distance(OldWorld, A + (B - A) * T) < Reach + Strip.WidthM * 0.5;
								}
							}
							AddInfo(FString::Printf(TEXT("変わった建物 %s（%.1f, %.1f）：支道にかかる %s"), *Old.Id, Old.LocalPos.X, Old.LocalPos.Y, bExplained ? TEXT("はい") : TEXT("いいえ")));
						}
						Unexplained += bExplained ? 0 : 1;
					}
					AddInfo(FString::Printf(TEXT("15m 動かした：同じ %d・変わった %d"), Same, Changed));
					TestEqual(TEXT("重なっていない自動の建物は位置が変わらない"), Unexplained, 0);
					bMoved = true;
					break;
				}
			}
			TestTrue(TEXT("4 方向のどれかへ 15m 動かせる"), bMoved);
		}
	}
	return true;
}

// 町の半径を小さくしたとき：街路は作り直さず、円の外へ出たぶんだけ切る。保存の街路の ID は残り、補完はもう一度かけても変わらない。
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEvsWorldCompleteShrinkTest, "Evs.Core.WorldComplete.Shrink", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FEvsWorldCompleteShrinkTest::RunTest(const FString& Parameters)
{
	FEvsWorldDoc Doc;
	if (!EvsCmpLoadT1(*this, Doc))
	{
		return false;
	}
	EvsWorldComplete::Complete(Doc);
	const FString TownId = Doc.Towns[0].Id;
	const FEvsTownDef Before = *Doc.FindTown(TownId);
	TestTrue(TEXT("縮める前の町に街路がある"), Before.Streets.Num() > 0);

	// 縮め幅を小さい方から試し、編集が受け入れた最初の幅で確かめる（受け入れない幅は、ほかの検査に触れたもの）。
	FEvsWorldDoc Shrunk = Doc;
	double NewRadius = 0.0;
	for (const double Delta : { 10.0, 20.0, 30.0 })
	{
		FEvsWorldDoc Try = Doc;
		EvsWorldEdit::FTownSettings Settings;
		Settings.RadiusM = Before.RadiusM - Delta;
		FString Error;
		if (EvsWorldEdit::SetTown(Try, TownId, Settings, Error))
		{
			Shrunk = Try;
			NewRadius = Settings.RadiusM.GetValue();
			break;
		}
		AddInfo(FString::Printf(TEXT("半径を %.0fm 縮める編集は断られた：%s"), Delta, *Error));
	}
	if (!TestTrue(TEXT("半径を縮める編集が受け入れられる"), NewRadius > 0.0))
	{
		return true;
	}
	// 編集（SetTown）は半径などを書き換えるだけで、街路の切り詰めは次の補完が行う（DEC-128：編集は補完した写しへ当てるだけ）。
	EvsWorldComplete::Complete(Shrunk);
	const FEvsTownDef& After = *Shrunk.FindTown(TownId);
	AddInfo(FString::Printf(TEXT("町 %s の半径 %.1f → %.1f（街路 %d → %d）"), *TownId, Before.RadiusM, After.RadiusM, Before.Streets.Num(), After.Streets.Num()));

	// 円の外へ出た街路は無い。主街路の最後の点は新しい円周の上（門の位置）。
	for (const FEvsStreetDef& S : After.Streets)
	{
		for (const FVector2D& P : S.Points)
		{
			TestTrue(FString::Printf(TEXT("街路 %s の点が新しい円の内側にある"), *S.Id), P.Size() <= After.RadiusM + 0.02);
		}
		if (After.Layout == EEvsTownLayout::Organic && S.Kind == TEXT("main") && S.Points.Num() >= 2)
		{
			TestEqual(FString::Printf(TEXT("主街路 %s の最後の点が新しい円周の上"), *S.Id), S.Points.Last().Size(), After.RadiusM, 0.02);
		}
	}
	// 主街路は同じ ID のまま残る（作り直さない）。広場中心型だけ確かめる（碁盤の目型は、縮めても円の外へ出た点が無ければ作り直しになりうる）。
	for (const FEvsStreetDef& S : Before.Streets)
	{
		if (Before.Layout == EEvsTownLayout::Organic && S.Kind == TEXT("main"))
		{
			TestTrue(FString::Printf(TEXT("主街路 %s が同じ ID で残る"), *S.Id), After.Streets.ContainsByPredicate([&S](const FEvsStreetDef& N) { return N.Id == S.Id; }));
		}
	}
	// 補完はもう一度かけても変わらない。計画ハッシュは、補完した文書から決まる。
	FEvsWorldDoc Again = Shrunk;
	TestFalse(TEXT("縮めて補完した文書をもう一度補完しても変わらない（冪等）"), EvsWorldComplete::Complete(Again));
	TestEqual(TEXT("冪等：計画ハッシュが同じ"), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Again)), EvsWorldGen::PlanHash(EvsWorldGen::BuildPlan(Shrunk)));
	return true;
}

#endif
