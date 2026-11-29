#include "EvsPassageCheck.h"
#include "EvsPassage.h"
#include "EvsWorldGen.h"
#include "EvsWorldEditorSubsystem.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/OutputDevice.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Dom/JsonObject.h"

namespace EvsPassageImplEd
{
	// 検査の間に出た Mass と通行検査の誤り・警告の記録を数える（PAS-5）。
	class FErrorCounter final : public FOutputDevice
	{
	public:
		int32 Count = 0;
		TArray<FString> First;
		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			const FString Name = Category.ToString();
			if (Verbosity <= ELogVerbosity::Warning && (Name.Contains(TEXT("Mass")) || Name == TEXT("LogEvsPassage")))
			{
				++Count;
				if (First.Num() < 5)
				{
					First.Add(Name + TEXT(": ") + V);
				}
			}
		}
	};

	// 経路点を、6m を超える区間だけ 4m おきに割って足す（07「経路」の 4）。ナビメッシュの経路の角の点は落とさない。
	// （最初は仕様どおり 2m より近い点も落としていたが、扉や街路の角の点が落ち、次の点が壁の向こうへ出て、人が壁際を行き来するだけになった。DEC-139）
	TArray<FVector> Resample(const TArray<FVector>& In)
	{
		TArray<FVector> Out;
		for (int32 I = 0; I < In.Num(); ++I)
		{
			if (Out.Num() > 0)
			{
				const FVector A = Out.Last();
				const double D = FVector::Dist2D(A, In[I]);
				if (D < 1.0)
				{
					continue;	// 同じ点（1cm 未満）は重ねない
				}
				const int32 Parts = D > 600.0 ? FMath::CeilToInt32(D / 400.0) : 1;
				for (int32 K = 1; K < Parts; ++K)
				{
					Out.Add(FMath::Lerp(A, In[I], static_cast<double>(K) / Parts));
				}
			}
			Out.Add(In[I]);
		}
		return Out;
	}

	double Length2D(const TArray<FVector>& Points)
	{
		double L = 0.0;
		for (int32 I = 1; I < Points.Num(); ++I)
		{
			L += FVector::Dist2D(Points[I - 1], Points[I]);
		}
		return L * 0.01;
	}
}

FString FEvsPassageReport::Summary() const
{
	if (!bRan)
	{
		return TEXT("通行検査を実行できません：") + Error;
	}
	int32 Arrived = 0;
	float LongestStill = 0.f;
	for (const FEvsPassagePerson& P : People)
	{
		Arrived += P.bArrived ? 1 : 0;
		LongestStill = FMath::Max(LongestStill, P.LongestStillSec);
	}
	return FString::Printf(TEXT("通行検査（%s・%d 人、%s → %s%s）：%s。着いた人 %d / %d（PAS-1 %s）・最長の停止 %.1f 秒（PAS-2 %s）・最後の到着 %.0f 秒／上限 %.0f 秒（PAS-3 %s）・Mass の誤り %d 件（PAS-5 %s）・経路の引き直し %d 回。PAS-4（60fps）は窓での測定が要るので未確認"),
		bShort ? TEXT("短い版") : TEXT("全行程"), Count, *TownB, bShort ? TEXT("橋の 100m 先") : *TownC, bShort ? TEXT("") : *FString::Printf(TEXT("（%s から出発）"), *TownA),
		Passed() ? TEXT("合格") : TEXT("不合格"), Arrived, People.Num(), Pas1 ? TEXT("合格") : TEXT("不合格"), LongestStill, Pas2 ? TEXT("合格") : TEXT("不合格"),
		EndSec, TimeLimitSec, Pas3 ? TEXT("合格") : TEXT("不合格"), MassErrors, Pas5 ? TEXT("合格") : TEXT("不合格"), Replans);
}

FEvsPassageReport EvsPassageCheck::Run(UWorld* World, const FEvsWorldDoc& Doc, const FEvsPassageSettings& Settings)
{
	using namespace EvsPassageImplEd;
	FEvsPassageReport Report;
	Report.WorldId = Doc.World.WorldId;
	Report.bShort = Settings.bShort;
	Report.Count = FMath::Clamp(Settings.Count, 10, 300);
	UNavigationSystemV1* Nav = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	UEvsPathSubsystem* Paths = World ? World->GetSubsystem<UEvsPathSubsystem>() : nullptr;
	if (!Nav || !Nav->GetDefaultNavDataInstance() || !Paths)
	{
		Report.Error = TEXT("ナビメッシュか、経路の預かり（UEvsPathSubsystem）がありません。反映してナビメッシュを組み立ててから実行してください");
		return Report;
	}
	const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
	Report.PlanHash = EvsWorldGen::PlanHash(Plan);
	const FEvsTerrainSampler Base = Doc.MakeTerrainSampler();
	const FEvsGenTerrain Terrain(Base, Plan);
	auto Plaza = [&Plan](const FString& TownId) -> TOptional<FVector2D>
	{
		const FEvsGenPlaza* P = Plan.Plazas.FindByPredicate([&TownId](const FEvsGenPlaza& X) { return X.TownId == TownId; });
		return P ? TOptional<FVector2D>(P->CenterM) : TOptional<FVector2D>();
	};
	// 地面の上の点（ナビメッシュの面へ寄せる）。
	auto OnNav = [&](const FVector2D& P, FVector& Out) -> bool
	{
		FNavLocation Loc;
		const FVector Guess(P.X * 100.0, P.Y * 100.0, (Terrain.HeightM(P.X, P.Y) + 1.0) * 100.0);
		if (Nav->ProjectPointToNavigation(Guess, Loc, FVector(60.0, 60.0, 600.0)))
		{
			Out = Loc.Location;
			return true;
		}
		return false;
	};

	// 番号順の待機位置：Center の周りの格子の候補を、中心から近い順に見て、ナビメッシュの上（ずれ 0.3m 以内）の点だけを使う。
	// （最初は格子をそのまま使っていたが、10×10・1.2m の格子が幅 6m の街道からはみ出し、はみ出した所を割り当てられた人が着けなかった。）
	auto NavSlots = [&](const FVector2D& Center, int32 Count, double SpacingM, const FVector2D& AxisX, const FVector2D& AxisY)
	{
		TArray<FVector2D> Candidates;
		const int32 Reach = FMath::CeilToInt32(FMath::Sqrt(static_cast<double>(Count)) * 3.0);
		for (int32 Y = -Reach; Y <= Reach; ++Y)
		{
			for (int32 X = -Reach; X <= Reach; ++X)
			{
				Candidates.Add(Center + AxisX * (X * SpacingM) + AxisY * (Y * SpacingM));
			}
		}
		Candidates.Sort([&Center](const FVector2D& A, const FVector2D& B) { return FVector2D::DistSquared(A, Center) < FVector2D::DistSquared(B, Center); });
		TArray<FVector> Out;
		for (const FVector2D& C : Candidates)
		{
			FVector L;
			if (Out.Num() < Count && OnNav(C, L) && FVector2D::Distance(FVector2D(L.X, L.Y) * 0.01, C) < 0.3)
			{
				Out.Add(L);
			}
		}
		return Out;
	};

	// 1. 町 A・B・C を選ぶ：街道が 2 本以上ある町を B に、その相手（接続の ID の順で最初の 2 つ）を A と C にする。
	TMap<FString, TArray<TPair<FString, FString>>> Neighbors;	// 町 → (相手, 接続)
	for (const FEvsGenStrip& Road : Plan.Highways)
	{
		if (const FEvsConnectionDef* C = Doc.Roads.Connections.FindByPredicate([&Road](const FEvsConnectionDef& X) { return X.Id == Road.OwnerId; }))
		{
			Neighbors.FindOrAdd(C->FromTown).Add({ C->ToTown, C->Id });
			Neighbors.FindOrAdd(C->ToTown).Add({ C->FromTown, C->Id });
		}
	}
	TArray<FString> TownIds;
	Neighbors.GetKeys(TownIds);
	TownIds.Sort();
	for (const FString& Id : TownIds)
	{
		TArray<TPair<FString, FString>>& List = Neighbors[Id];
		List.Sort([](const TPair<FString, FString>& A, const TPair<FString, FString>& B) { return A.Value < B.Value; });
		if (List.Num() >= 2 && Plaza(Id) && Plaza(List[0].Key) && Plaza(List[1].Key))
		{
			Report.TownB = Id;
			Report.TownA = List[0].Key;
			Report.TownC = List[1].Key;
			break;
		}
	}
	if (Report.TownB.IsEmpty())
	{
		Report.Error = TEXT("街道が 2 本以上つながった町がありません（町 A → B → C の行程を作れません）");
		return Report;
	}

	// 2. 出発の位置と、行き先（待機位置）。
	TArray<FVector> Starts;
	TArray<FVector> Goals;
	TArray<FString> GoalKinds;
	const int32 N = Report.Count;
	FVector2D Destination;	// 短い版の行き先
	if (Settings.bShort)
	{
		// 町B から出る街道のうち、橋のあるものを選び、町B から遠い方の橋の端から 100m 先を行き先にする。
		const FEvsGenStrip* Road = nullptr;
		const FEvsGenBridge* Bridge = nullptr;
		for (const TPair<FString, FString>& Pair : Neighbors[Report.TownB])
		{
			const FEvsGenBridge* B = Plan.Bridges.FindByPredicate([&Pair](const FEvsGenBridge& X) { return X.ConnectionId == Pair.Value; });
			const FEvsGenStrip* R = Plan.Highways.FindByPredicate([&Pair](const FEvsGenStrip& X) { return X.OwnerId == Pair.Value; });
			if (B && R && R->PointsM.Num() >= 2)
			{
				Road = R;
				Bridge = B;
				break;
			}
		}
		if (!Road)
		{
			Report.Error = FString::Printf(TEXT("町 %s から出る街道に橋がありません（短い版の行程を作れません）"), *Report.TownB);
			return Report;
		}
		const FVector2D BCenter = Plaza(Report.TownB).GetValue();
		const bool bFromStart = FVector2D::Distance(Road->PointsM[0], BCenter) < FVector2D::Distance(Road->PointsM.Last(), BCenter);
		TArray<FVector2D> Along = Road->PointsM;
		if (!bFromStart)
		{
			Algo::Reverse(Along);
		}
		const FVector2D FarEnd = FVector2D::Distance(Bridge->StartM, BCenter) > FVector2D::Distance(Bridge->EndM, BCenter) ? Bridge->StartM : Bridge->EndM;
		int32 Index = 0;
		double Best = TNumericLimits<double>::Max();
		for (int32 I = 0; I < Along.Num(); ++I)
		{
			const double D = FVector2D::Distance(Along[I], FarEnd);
			if (D < Best)
			{
				Best = D;
				Index = I;
			}
		}
		double Walked = 0.0;
		Destination = Along.Last();
		for (int32 I = Index + 1; I < Along.Num(); ++I)
		{
			Walked += FVector2D::Distance(Along[I - 1], Along[I]);
			if (Walked >= 100.0)
			{
				Destination = Along[I];
				break;
			}
		}
		Report.TownC = TEXT("");
		Report.TownA = TEXT("");
		const FVector2D Dir = (Destination - Along[FMath::Max(0, Index)]).GetSafeNormal();
		Starts = NavSlots(BCenter, N, 1.2, FVector2D(1, 0), FVector2D(0, 1));
		Goals = NavSlots(Destination, N, 1.2, Dir, FVector2D(-Dir.Y, Dir.X));
		GoalKinds.Init(TEXT("Short"), N);
		Report.Points.Add({ TEXT("Bridge"), Bridge->Id, (Bridge->StartM + Bridge->EndM) * 0.5, Bridge->LengthM * 0.5 + 3.0 });
		Report.Points.Add({ TEXT("Gate"), Report.TownB + TEXT("/") + Road->OwnerId, Along[0], 10.0 });
	}
	else
	{
		const FVector2D ACenter = Plaza(Report.TownA).GetValue();
		const FVector2D CCenter = Plaza(Report.TownC).GetValue();
		// 町C の宿（建物 ID の最も小さい宿）。屋内の点：扉の中心から中へ 1.5m の基準点から、さらに奥へ 2m。
		const FEvsGenBuilding* Inn = nullptr;
		for (const FEvsGenBuilding& B : Plan.Buildings)
		{
			if (B.TownId == Report.TownC && B.Type == EEvsBuildingType::Inn && (!Inn || B.Id < Inn->Id))
			{
				Inn = &B;
			}
		}
		const int32 Indoor = Inn ? FMath::Min(10, N) : 0;
		Starts = NavSlots(ACenter, N, 1.2, FVector2D(1, 0), FVector2D(0, 1));
		const TArray<FVector> PlazaSlots = NavSlots(CCenter, N - Indoor, 1.2, FVector2D(1, 0), FVector2D(0, 1));
		TArray<FVector> RoomSlots;
		if (Inn)
		{
			Report.InnId = Inn->Id;
			const double Yaw = FMath::DegreesToRadians(Inn->WorldYawDeg);
			const FVector2D F(FMath::Cos(Yaw), FMath::Sin(Yaw));
			const FVector2D Side(-F.Y, F.X);
			const FVector2D Deep = Inn->WorldPosM + F * (Inn->SizeM.X * 0.5 - 1.5 - 2.0);
			RoomSlots = NavSlots(Deep - F * 0.5, Indoor, 1.0, Side, -F);
			Report.Points.Add({ TEXT("Door"), Inn->Id, Inn->WorldPosM + F * (Inn->SizeM.X * 0.5), 1.5 });
		}
		for (int32 I = 0; I < N; ++I)
		{
			const bool bIn = I < Indoor;
			const TArray<FVector>& From = bIn ? RoomSlots : PlazaSlots;
			const int32 K = bIn ? I : I - Indoor;
			Goals.Add(From.IsValidIndex(K) ? From[K] : FVector::ZeroVector);
			GoalKinds.Add(bIn ? TEXT("Indoor") : TEXT("Plaza"));
		}
		for (const FEvsGenBridge& B : Plan.Bridges)
		{
			for (const TPair<FString, FString>& Pair : Neighbors[Report.TownB])
			{
				if (B.ConnectionId == Pair.Value && (Pair.Key == Report.TownA || Pair.Key == Report.TownC))
				{
					Report.Points.Add({ TEXT("Bridge"), B.Id, (B.StartM + B.EndM) * 0.5, B.LengthM * 0.5 + 3.0 });
				}
			}
		}
		for (const TPair<FString, FString>& Pair : Neighbors[Report.TownB])
		{
			if (Pair.Key != Report.TownA && Pair.Key != Report.TownC)
			{
				continue;
			}
			if (const FEvsGenStrip* R = Plan.Highways.FindByPredicate([&Pair](const FEvsGenStrip& X) { return X.OwnerId == Pair.Value; }))
			{
				// 門は街道の端の点。人の通る線は道の中心から数 m ずれるので、半径は 10m（街道の幅の半分 3m + 余裕 7m）。
				Report.Points.Add({ TEXT("Gate"), R->OwnerId + TEXT("/start"), R->PointsM[0], 10.0 });
				Report.Points.Add({ TEXT("Gate"), R->OwnerId + TEXT("/end"), R->PointsM.Last(), 10.0 });
			}
		}
	}

	if (Starts.Num() < N || Goals.Num() < N || Goals.Contains(FVector::ZeroVector))
	{
		Report.Error = FString::Printf(TEXT("出発（%d）か行き先（%d）の位置が、ナビメッシュの上に %d 人分とれません"), Starts.Num(), Goals.Num(), N);
		return Report;
	}
	// 3. 経路を解いて預ける。部分経路しか無い人は、その時点で到達不能にする（07「経路」の 5）。
	Paths->Clear();
	FVector BWaypoint;
	const bool bHasB = !Settings.bShort && OnNav(Plaza(Report.TownB).GetValue(), BWaypoint);
	auto Solve = [&](const FVector& From, const FVector& To, TArray<FVector>& Out) -> bool
	{
		UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(World, From, To);
		if (!Path || !Path->IsValid() || Path->IsPartial() || Path->PathPoints.Num() < 2)
		{
			return false;
		}
		for (int32 I = Out.Num() > 0 ? 1 : 0; I < Path->PathPoints.Num(); ++I)
		{
			Out.Add(Path->PathPoints[I]);
		}
		return true;
	};
	for (int32 I = 0; I < N; ++I)
	{
		FEvsPassagePerson Person;
		Person.PersonId = I;
		Person.Destination = GoalKinds[I];
		TArray<FVector> Points;
		bool bOk = Settings.bShort ? Solve(Starts[I], Goals[I], Points) : (bHasB && Solve(Starts[I], BWaypoint, Points) && Solve(BWaypoint, Goals[I], Points));
		Person.bReachable = bOk;
		if (bOk)
		{
			Points = Resample(Points);
			Person.PathLengthM = Length2D(Points);
			Report.LongestPathM = FMath::Max(Report.LongestPathM, Person.PathLengthM);
			const int32 PathIndex = Paths->AddPath(MoveTemp(Points));
			Paths->SpawnWalker(I, PathIndex);
		}
		Report.People.Add(Person);
	}
	Report.TimeLimitSec = 2.0 * (Report.LongestPathM / 4.5) + 30.0;

	// 4. 歩かせる。制限時間は PAS-3 の上限 + 60 秒。
	FErrorCounter Errors;
	GLog->AddOutputDevice(&Errors);
	TArray<double> StepMs;
	const double Limit = Report.TimeLimitSec + 60.0;
	TArray<TSet<int32>> Seen;
	Seen.SetNum(Report.Points.Num());
	int32 StepNo = 0;
	int32 Replans = 0;
	TMap<int32, TPair<float, FVector>> Progress;	// 人物 → (調べた時刻, そのときの位置)
	TSet<int32> PassedB;	// 全行程で、町 B の広場（3m 以内）を通った人。引き直しでも、町 B を飛ばさない
	while (Paths->NumWalkers() > 0 && Paths->GetTime() < Limit)
	{
		const double T0 = FPlatformTime::Seconds();
		Paths->Step(Settings.DtSec);
		StepMs.Add((FPlatformTime::Seconds() - T0) * 1000.0);
		if (++StepNo % 5 != 0)
		{
			continue;
		}
		bool bAll = true;
		const TArray<FEvsWalkerState> Now = Paths->GetWalkers();
		// 進めなくなった人（4 秒で 1m 未満）の経路を、今の位置から行き先まで引き直す。押し合って扉から家へ押し込まれた人などが、
		// 壁の向こうの経路点へまっすぐ向かい続けて出られなくなるのを防ぐ（DEC-139）。
		for (const FEvsWalkerState& W : Now)
		{
			if (W.bArrived)
			{
				continue;
			}
			if (bHasB && FVector::Dist2D(W.Location, BWaypoint) < 300.0)
			{
				PassedB.Add(W.PersonId);
			}
			TPair<float, FVector>& Last = Progress.FindOrAdd(W.PersonId, TPair<float, FVector>(Paths->GetTime(), W.Location));
			if (Paths->GetTime() - Last.Key < 4.f)
			{
				continue;
			}
			if (FVector::Dist2D(W.Location, Last.Value) < 100.0)
			{
				TArray<FVector> Again;
				Again.Add(W.Location);
				const bool bViaB = bHasB && !PassedB.Contains(W.PersonId);
				const bool bSolved = bViaB ? (Solve(W.Location, BWaypoint, Again) && Solve(BWaypoint, Goals[W.PersonId], Again)) : Solve(W.Location, Goals[W.PersonId], Again);
				if (bSolved && Paths->ReplacePath(W.PersonId, Resample(Again)))
				{
					++Replans;
				}
			}
			Last = TPair<float, FVector>(Paths->GetTime(), W.Location);
		}
		for (const FEvsWalkerState& W : Now)
		{
			bAll &= W.bArrived;
			for (int32 K = 0; K < Report.Points.Num(); ++K)
			{
				FEvsPassagePoint& Point = Report.Points[K];
				if (!Seen[K].Contains(W.PersonId) && FVector2D::Distance(FVector2D(W.Location.X, W.Location.Y) * 0.01, Point.PosM) <= Point.RadiusM)
				{
					Seen[K].Add(W.PersonId);
					Point.FirstSec = Point.FirstSec < 0.f ? Paths->GetTime() : Point.FirstSec;
					Point.LastSec = Paths->GetTime();
				}
			}
		}
		if (bAll)
		{
			break;
		}
	}
	GLog->RemoveOutputDevice(&Errors);
	Report.EndSec = Paths->GetTime();
	Report.Replans = Replans;
	for (int32 K = 0; K < Report.Points.Num(); ++K)
	{
		Report.Points[K].Passed = Seen[K].Num();
	}
	if (StepMs.Num() > 0)
	{
		double Sum = 0.0;
		for (const double Ms : StepMs) { Sum += Ms; }
		Report.StepMsAvg = Sum / StepMs.Num();
		TArray<double> Sorted = StepMs;
		Sorted.Sort([](double A, double B) { return A > B; });
		const int32 Worst = FMath::Max(1, Sorted.Num() / 100);
		double WorstSum = 0.0;
		for (int32 I = 0; I < Worst; ++I) { WorstSum += Sorted[I]; }
		Report.StepMsWorst1 = WorstSum / Worst;
		Report.StepMsMax = Sorted[0];
	}

	// 5. 判定（07「合格の条件」）。
	TMap<FIntPoint, FEvsPassageStop> StopCells;
	for (const FEvsWalkerState& W : Paths->GetWalkers())
	{
		FEvsPassagePerson& P = Report.People[W.PersonId];
		P.bArrived = W.bArrived;
		P.ArrivalSec = W.ArrivalSec;
		P.LongestStillSec = W.LongestStillSec;
		P.LongestStillAtM = W.LongestStillAt * 0.01;
		P.SnapMisses = W.SnapMisses;
		if (W.LongestStillSec > 5.f)
		{
			const FIntPoint Cell(FMath::FloorToInt32(P.LongestStillAtM.X / 2.0), FMath::FloorToInt32(P.LongestStillAtM.Y / 2.0));
			FEvsPassageStop& Stop = StopCells.FindOrAdd(Cell);
			Stop.PosM = FVector2D(Cell.X * 2.0 + 1.0, Cell.Y * 2.0 + 1.0);
			++Stop.People;
			Stop.LongestSec = FMath::Max(Stop.LongestSec, W.LongestStillSec);
		}
	}
	StopCells.GenerateValueArray(Report.Stops);
	Report.Stops.Sort([](const FEvsPassageStop& A, const FEvsPassageStop& B) { return A.LongestSec > B.LongestSec; });
	Report.MassErrors = Errors.Count;
	Report.Pas1 = !Report.People.ContainsByPredicate([](const FEvsPassagePerson& P) { return !P.bArrived; });
	Report.Pas2 = !Report.People.ContainsByPredicate([](const FEvsPassagePerson& P) { return P.LongestStillSec > 15.f; });
	float LastArrival = 0.f;
	for (const FEvsPassagePerson& P : Report.People)
	{
		LastArrival = FMath::Max(LastArrival, P.ArrivalSec);
	}
	Report.Pas3 = Report.Pas1 && LastArrival <= Report.TimeLimitSec;
	Report.Pas5 = Errors.Count == 0;
	Report.bRan = true;
	auto Issue = [&Report](const TCHAR* Check, EEvsCheckSeverity Severity, const FString& Target, const FString& Message, const FVector2D& At)
	{
		FEvsCheckIssue I;
		I.CheckId = Check;
		I.Severity = Severity;
		I.TargetId = Target;
		I.Message = Message;
		I.bHasLocation = true;
		I.LocationM = At;
		Report.Issues.Add(I);
	};
	for (const FEvsPassagePerson& P : Report.People)
	{
		if (!P.bArrived && Report.Issues.Num() < 20)
		{
			Issue(TEXT("PAS-1"), EEvsCheckSeverity::Error, FString::Printf(TEXT("人物 %d"), P.PersonId),
				P.bReachable ? FString::Printf(TEXT("人物 %d（行き先 %s）が %.0f 秒で着きませんでした"), P.PersonId, *P.Destination, Report.EndSec)
				             : FString::Printf(TEXT("人物 %d（行き先 %s）は到達不能です（ナビメッシュの経路が部分経路）"), P.PersonId, *P.Destination),
				FVector2D(P.LongestStillAtM.X, P.LongestStillAtM.Y));
		}
		if (P.LongestStillSec > 15.f && Report.Issues.Num() < 40)
		{
			Issue(TEXT("PAS-2"), EEvsCheckSeverity::Error, FString::Printf(TEXT("人物 %d"), P.PersonId),
				FString::Printf(TEXT("人物 %d が %.1f 秒止まりました（上限 15 秒）"), P.PersonId, P.LongestStillSec), FVector2D(P.LongestStillAtM.X, P.LongestStillAtM.Y));
		}
	}
	if (Report.Pas1 && !Report.Pas3)
	{
		Issue(TEXT("PAS-3"), EEvsCheckSeverity::Error, Report.WorldId, FString::Printf(TEXT("最後の到着が %.0f 秒で、上限 %.0f 秒を超えました"), LastArrival, Report.TimeLimitSec), FVector2D::ZeroVector);
	}
	if (!Report.Pas5)
	{
		Issue(TEXT("PAS-5"), EEvsCheckSeverity::Error, Report.WorldId, FString::Printf(TEXT("検査中に Mass の誤り・警告が %d 件出ました：%s"), Errors.Count, Errors.First.Num() > 0 ? *Errors.First[0] : TEXT("")), FVector2D::ZeroVector);
	}
	for (const FEvsPassageStop& Stop : Report.Stops)
	{
		Issue(TEXT("PAS-停止"), EEvsCheckSeverity::Warning, Report.WorldId, FString::Printf(TEXT("%d 人が最長 %.1f 秒止まった場所（狭すぎる場所の候補）"), Stop.People, Stop.LongestSec), Stop.PosM);
	}

	// 6. 報告の JSON（07「出力」）。
	if (Settings.bWriteJson)
	{
		const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetStringField(TEXT("worldId"), Report.WorldId);
		Root->SetStringField(TEXT("planHash"), Report.PlanHash);
		Root->SetStringField(TEXT("mode"), Report.bShort ? TEXT("short") : TEXT("full"));
		Root->SetNumberField(TEXT("count"), Report.Count);
		Root->SetNumberField(TEXT("maxSpeedMps"), 4.5);
		Root->SetStringField(TEXT("townA"), Report.TownA);
		Root->SetStringField(TEXT("townB"), Report.TownB);
		Root->SetStringField(TEXT("townC"), Report.TownC);
		Root->SetStringField(TEXT("innId"), Report.InnId);
		Root->SetNumberField(TEXT("longestPathM"), Report.LongestPathM);
		Root->SetNumberField(TEXT("timeLimitSec"), Report.TimeLimitSec);
		Root->SetNumberField(TEXT("endSec"), Report.EndSec);
		Root->SetNumberField(TEXT("replans"), Report.Replans);
		TArray<TSharedPtr<FJsonValue>> PeopleJson;
		for (const FEvsPassagePerson& P : Report.People)
		{
			const TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetNumberField(TEXT("personId"), P.PersonId);
			O->SetStringField(TEXT("destination"), P.Destination);
			O->SetBoolField(TEXT("reachable"), P.bReachable);
			O->SetNumberField(TEXT("pathLengthM"), P.PathLengthM);
			O->SetNumberField(TEXT("arrivalSec"), P.ArrivalSec);
			O->SetNumberField(TEXT("longestStillSec"), P.LongestStillSec);
			O->SetArrayField(TEXT("longestStillAtM"), { MakeShared<FJsonValueNumber>(P.LongestStillAtM.X), MakeShared<FJsonValueNumber>(P.LongestStillAtM.Y) });
			PeopleJson.Add(MakeShared<FJsonValueObject>(O));
		}
		Root->SetArrayField(TEXT("people"), PeopleJson);
		TArray<TSharedPtr<FJsonValue>> StopsJson;
		for (const FEvsPassageStop& S : Report.Stops)
		{
			const TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetArrayField(TEXT("posM"), { MakeShared<FJsonValueNumber>(S.PosM.X), MakeShared<FJsonValueNumber>(S.PosM.Y) });
			O->SetNumberField(TEXT("people"), S.People);
			O->SetNumberField(TEXT("longestSec"), S.LongestSec);
			StopsJson.Add(MakeShared<FJsonValueObject>(O));
		}
		Root->SetArrayField(TEXT("stopsOver5Sec"), StopsJson);
		TArray<TSharedPtr<FJsonValue>> PointsJson;
		for (const FEvsPassagePoint& P : Report.Points)
		{
			const TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetStringField(TEXT("kind"), P.Kind);
			O->SetStringField(TEXT("id"), P.Id);
			O->SetNumberField(TEXT("passed"), P.Passed);
			O->SetNumberField(TEXT("firstSec"), P.FirstSec);
			O->SetNumberField(TEXT("lastSec"), P.LastSec);
			O->SetNumberField(TEXT("spanSec"), P.FirstSec >= 0.f ? P.LastSec - P.FirstSec : -1.0);
			PointsJson.Add(MakeShared<FJsonValueObject>(O));
		}
		Root->SetArrayField(TEXT("passages"), PointsJson);
		const TSharedRef<FJsonObject> Frame = MakeShared<FJsonObject>();
		Frame->SetStringField(TEXT("note"), TEXT("画面なしの 1 歩の処理時間（参考）。PAS-4 は窓での測定が要るので未確認"));
		Frame->SetNumberField(TEXT("avgMs"), Report.StepMsAvg);
		Frame->SetNumberField(TEXT("worst1PercentMs"), Report.StepMsWorst1);
		Frame->SetNumberField(TEXT("maxMs"), Report.StepMsMax);
		Root->SetObjectField(TEXT("frameTime"), Frame);
		const TSharedRef<FJsonObject> Pas = MakeShared<FJsonObject>();
		Pas->SetBoolField(TEXT("PAS-1"), Report.Pas1);
		Pas->SetBoolField(TEXT("PAS-2"), Report.Pas2);
		Pas->SetBoolField(TEXT("PAS-3"), Report.Pas3);
		Pas->SetStringField(TEXT("PAS-4"), TEXT("未確認"));
		Pas->SetBoolField(TEXT("PAS-5"), Report.Pas5);
		Root->SetObjectField(TEXT("pas"), Pas);
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Work") / TEXT("Passage"));
		IFileManager::Get().MakeDirectory(*Dir, true);
		Report.JsonPath = Dir / FString::Printf(TEXT("%s_%s.json"), *Report.WorldId, *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")));
		FString Text;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
		FJsonSerializer::Serialize(Root, Writer);
		FFileHelper::SaveStringToFile(Text, *Report.JsonPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
	Paths->Clear();
	return Report;
}
