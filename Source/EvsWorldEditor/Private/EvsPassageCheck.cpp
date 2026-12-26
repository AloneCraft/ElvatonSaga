#include "EvsPassageCheck.h"
#include "EvsPassage.h"
#include "EvsWorldGen.h"
#include "EvsWorldEditorSubsystem.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "NavMesh/RecastNavMesh.h"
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

	// ナビメッシュで From → To を解き、Out へ足す（Out が空でなければ始点を重ねない）。部分経路は失敗。
	bool Solve(UWorld* World, const FVector& From, const FVector& To, TArray<FVector>& Out)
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
	return FString::Printf(TEXT("通行検査（%s・%d 人、%s → %s%s）：%s。着いた人 %d / %d（PAS-1 %s）・最長の停止 %.1f 秒（PAS-2 %s）・最後の到着 %.0f 秒／上限 %.0f 秒（PAS-3 %s）・Mass の誤り %d 件（PAS-5 %s）・経路の引き直し %d 回。%s"),
		bShort ? TEXT("短い版") : TEXT("全行程"), Count, *TownB, bShort ? TEXT("橋の 100m 先") : *TownC, bShort ? TEXT("") : *FString::Printf(TEXT("（%s から出発）"), *TownA),
		Passed() ? TEXT("合格") : TEXT("不合格"), Arrived, People.Num(), Pas1 ? TEXT("合格") : TEXT("不合格"), LongestStill, Pas2 ? TEXT("合格") : TEXT("不合格"),
		EndSec, TimeLimitSec, Pas3 ? TEXT("合格") : TEXT("不合格"), MassErrors, Pas5 ? TEXT("合格") : TEXT("不合格"), Replans,
		bFrameMeasured ? *FString::Printf(TEXT("PIE のフレーム時間：平均 %.1fms・最悪 1%% %.1fms（PAS-4 の目安 %s。合否は基準機・1920×1080 で測ったときだけ）"), FrameMsAvg, FrameMsWorst1, Pas4 ? TEXT("内") : TEXT("外"))
		               : TEXT("PAS-4（60fps）は PIE での測定が要るので未確認"));
}

// 通行検査の途中の状態（Begin から Finish まで）。
struct FEvsPassageRunState
{
	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UEvsPathSubsystem> Paths;
	FEvsPassageSettings Settings;
	TArray<FVector> Starts;
	TArray<FVector> Goals;
	FVector BWaypoint = FVector::ZeroVector;
	bool bHasB = false;
	double Limit = 0.0;
	TArray<TSet<int32>> Seen;
	TMap<int32, TPair<float, FVector>> Progress;	// 人物 → (調べた時刻, そのときの位置)
	TSet<int32> PassedB;	// 全行程で、町 B の広場（3m 以内）を通った人。引き直しでも、町 B を飛ばさない
	int32 Replans = 0;
	float LastCheckSec = 0.f;
	TMap<int32, FIntPoint> ReplanTries;	// 人物 → (引き直しを試した回数, 経路が求められず失敗した回数)。U17 の材料
	TSet<int32> StopSnapped;	// 15 秒を超えた停止の記録を取った人物（U17）
	TArray<FString> StopNotes;
	TArray<double> StepMs;
	TArray<double> FrameMs;
	EvsPassageImplEd::FErrorCounter Errors;
	bool bRunning = false;
	FString AbortReason;
};

FEvsPassageRun::FEvsPassageRun() = default;

FEvsPassageRun::~FEvsPassageRun()
{
	if (State.IsValid())
	{
		GLog->RemoveOutputDevice(&State->Errors);
		if (UEvsPathSubsystem* Paths = State->Paths.Get())
		{
			Paths->Clear();
		}
	}
}

bool FEvsPassageRun::Begin(UWorld* World, const FEvsWorldDoc& Doc, const FEvsPassageSettings& Settings)
{
	using namespace EvsPassageImplEd;
	Report = FEvsPassageReport();
	State = MakeUnique<FEvsPassageRunState>();
	State->World = World;
	State->Settings = Settings;
	Report.WorldId = Doc.World.WorldId;
	Report.bShort = Settings.bShort;
	Report.Count = FMath::Clamp(Settings.Count, 10, 300);
	UNavigationSystemV1* Nav = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	UEvsPathSubsystem* Paths = World ? World->GetSubsystem<UEvsPathSubsystem>() : nullptr;
	if (!Nav || !Nav->GetDefaultNavDataInstance() || !Paths)
	{
		Report.Error = TEXT("ナビメッシュか、経路の預かり（UEvsPathSubsystem）がありません。反映してナビメッシュを組み立ててから実行してください");
		return false;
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
		if (const FEvsConnectionDef* C = Doc.Roads.Connections.FindByPredicate([&Road](const FEvsConnectionDef& X) { return X.Id == Road.OwnerId && !X.HasToPoint; }))	// 点で終わる道（DEC-465）には相手の町が無い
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
		return false;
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
			return false;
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
		return false;
	}
	// 3. 経路を解いて預ける。部分経路しか無い人は、その時点で到達不能にする（07「経路」の 5）。
	Paths->Clear();
	FVector BWaypoint = FVector::ZeroVector;
	const bool bHasB = !Settings.bShort && OnNav(Plaza(Report.TownB).GetValue(), BWaypoint);
	auto Solve = [World](const FVector& From, const FVector& To, TArray<FVector>& Out) { return EvsPassageImplEd::Solve(World, From, To, Out); };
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

	State->Paths = Paths;
	State->Goals = Goals;
	State->Starts = Starts;
	State->BWaypoint = BWaypoint;
	State->bHasB = bHasB;
	State->Limit = Report.TimeLimitSec + 60.0;
	State->Seen.SetNum(Report.Points.Num());
	GLog->AddOutputDevice(&State->Errors);
	State->bRunning = true;
	return true;
}

bool FEvsPassageRun::IsRunning() const
{
	return State.IsValid() && State->bRunning;
}

TArray<FEvsWalkerState> FEvsPassageRun::GetWalkers() const
{
	return (State.IsValid() && State->Paths.IsValid()) ? State->Paths->GetWalkers() : TArray<FEvsWalkerState>();
}

FVector FEvsPassageRun::GetStartCenterCm() const
{
	FVector Sum = FVector::ZeroVector;
	if (State.IsValid() && State->Starts.Num() > 0)
	{
		for (const FVector& P : State->Starts)
		{
			Sum += P;
		}
		Sum /= State->Starts.Num();
	}
	return Sum;
}

void FEvsPassageRun::AddFrameMs(double Ms)
{
	if (IsRunning())
	{
		State->FrameMs.Add(Ms);
	}
}

bool FEvsPassageRun::Tick(float DtSec)
{
	if (!IsRunning())
	{
		return false;
	}
	UEvsPathSubsystem* Paths = State->Paths.Get();
	if (!Paths)
	{
		Abort(TEXT("経路の預かりが無くなりました（世界が閉じられた）"));
		return false;
	}
	// 1 歩は Settings.DtSec まで。長いフレームは分けて進める。
	float Left = DtSec;
	while (Left > 1e-4f && State->bRunning)
	{
		const float Dt = FMath::Min(Left, State->Settings.DtSec);
		Left -= Dt;
		const double T0 = FPlatformTime::Seconds();
		Paths->Step(Dt);
		State->StepMs.Add((FPlatformTime::Seconds() - T0) * 1000.0);
		// 0.5 秒ごとに、進めない人の引き直しと、門・橋・扉の通過を見る（0.1 秒刻みなら 5 歩ごと）。
		if (Paths->GetTime() - State->LastCheckSec >= 0.5f - 1e-3f)
		{
			State->LastCheckSec = Paths->GetTime();
			Check();
		}
		if (Paths->NumWalkers() == 0 || Paths->GetTime() >= State->Limit)
		{
			State->bRunning = false;
		}
	}
	return State->bRunning;
}

void FEvsPassageRun::Check()
{
	UEvsPathSubsystem* Paths = State->Paths.Get();
	UWorld* World = State->World.Get();
	const bool bHasB = State->bHasB;
	const FVector BWaypoint = State->BWaypoint;
	const TArray<FVector>& Goals = State->Goals;
	auto Solve = [World](const FVector& From, const FVector& To, TArray<FVector>& Out) { return EvsPassageImplEd::Solve(World, From, To, Out); };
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
			State->PassedB.Add(W.PersonId);
		}
		TPair<float, FVector>& Last = State->Progress.FindOrAdd(W.PersonId, TPair<float, FVector>(Paths->GetTime(), W.Location));
		if (Paths->GetTime() - Last.Key < 4.f)
		{
			continue;
		}
		if (FVector::Dist2D(W.Location, Last.Value) < 100.0)
		{
			TArray<FVector> Again;
			Again.Add(W.Location);
			const bool bViaB = bHasB && !State->PassedB.Contains(W.PersonId);
			const bool bSolved = bViaB ? (Solve(W.Location, BWaypoint, Again) && Solve(BWaypoint, Goals[W.PersonId], Again)) : Solve(W.Location, Goals[W.PersonId], Again);
			FIntPoint& Tries = State->ReplanTries.FindOrAdd(W.PersonId, FIntPoint::ZeroValue);
			++Tries.X;
			if (bSolved && Paths->ReplacePath(W.PersonId, EvsPassageImplEd::Resample(Again)))
			{
				++State->Replans;
			}
			else
			{
				++Tries.Y;
			}
		}
		Last = TPair<float, FVector>(Paths->GetTime(), W.Location);
	}
	// 15 秒を超えて止まった人が出たら、その瞬間の周りの様子を残す（PAS-2 が落ちた原因を絞る材料。U17 の調べで足した。判定の基準は変えない）。
	for (const FEvsWalkerState& W : Now)
	{
		if (W.bArrived || W.LongestStillSec <= 15.f || State->StopSnapped.Contains(W.PersonId))
		{
			continue;
		}
		State->StopSnapped.Add(W.PersonId);
		int32 Near = 0, NearArrived = 0, NearStill = 0, StillAll = 0;
		TArray<FString> NearList;
		for (const FEvsWalkerState& O : Now)
		{
			const bool bStill = !O.bArrived && O.Velocity.Size2D() < 20.0;
			StillAll += bStill ? 1 : 0;
			if (O.PersonId == W.PersonId)
			{
				continue;
			}
			const double D = FVector::Dist2D(O.Location, W.Location) * 0.01;
			if (D <= 3.0)
			{
				++Near;
				NearArrived += O.bArrived ? 1 : 0;
				NearStill += bStill ? 1 : 0;
				if (NearList.Num() < 8)
				{
					NearList.Add(FString::Printf(TEXT("%d(%.1fm%s)"), O.PersonId, D, O.bArrived ? TEXT("・着") : (bStill ? TEXT("・止") : TEXT(""))));
				}
			}
		}
		FString WallText = TEXT("不明");
		FString PointText = TEXT("経路なし");
		const UNavigationSystemV1* NavSystem = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
		const ARecastNavMesh* NavMesh = Cast<ARecastNavMesh>(NavSystem ? NavSystem->GetDefaultNavDataInstance() : nullptr);
		if (NavMesh)
		{
			FVector WallPoint = FVector::ZeroVector;
			const double WallCm = NavMesh->FindDistanceToWall(W.Location, nullptr, 1000.0, &WallPoint);
			WallText = FString::Printf(TEXT("%.2fm（壁の点 %.1f, %.1f）"), WallCm * 0.01, WallPoint.X * 0.01, WallPoint.Y * 0.01);
		}
		if (Paths->NumPaths() > W.PathIndex && W.PathIndex >= 0 && Paths->GetPath(W.PathIndex).IsValidIndex(W.NextPoint))
		{
			const TArray<FVector>& Path = Paths->GetPath(W.PathIndex);
			const FVector& Next = Path[W.NextPoint];
			PointText = FString::Printf(TEXT("次の点 %d/%d = (%.1f, %.1f)・そこまで %.2fm"), W.NextPoint, Path.Num(), Next.X * 0.01, Next.Y * 0.01, FVector::Dist2D(Next, W.Location) * 0.01);
			// U17 の材料：次の点までまっすぐ歩けるか（ナビメッシュの上の直線）。一つ前の点（着いたとみなして飛ばした点）までの距離と、そこで曲がる角度。
			if (NavMesh)
			{
				FVector Hit = FVector::ZeroVector;
				const bool bBlocked = NavMesh->Raycast(W.Location, Next, Hit, FSharedConstNavQueryFilter());
				PointText += bBlocked ? FString::Printf(TEXT("・次の点までの直線は縁に当たる（当たる点 %.1f, %.1f）"), Hit.X * 0.01, Hit.Y * 0.01) : FString(TEXT("・次の点までの直線は通れる"));
			}
			if (W.NextPoint >= 1)
			{
				const FVector& Prev = Path[W.NextPoint - 1];
				PointText += FString::Printf(TEXT("・一つ前の点 (%.2f, %.2f) まで %.2fm"), Prev.X * 0.01, Prev.Y * 0.01, FVector::Dist2D(Prev, W.Location) * 0.01);
				if (W.NextPoint >= 2)
				{
					const FVector In = ((Prev - Path[W.NextPoint - 2]) * FVector(1.0, 1.0, 0.0)).GetSafeNormal();
					const FVector Out = ((Next - Prev) * FVector(1.0, 1.0, 0.0)).GetSafeNormal();
					PointText += FString::Printf(TEXT("・そこで曲がる角度 %.0f 度"), FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(In, Out), -1.0, 1.0))));
				}
			}
		}
		const FEvsPassagePerson* Person = Report.People.IsValidIndex(W.PersonId) ? &Report.People[W.PersonId] : nullptr;
		State->StopNotes.Add(FString::Printf(TEXT("PAS-2 の記録：人物 %d・世界の時刻 %.1f 秒・15 秒に達した位置 (%.1f, %.1f)m・止まっていた時間 %.1f 秒・行き先 %s（%s）・行き先まで %.1fm・経路の長さ %.0fm・%s・速さ %.2fm/s・"
			"3m 以内の人 %d 人（着いた人 %d・止まっている人 %d。%s）・全体で止まっている人 %d 人・いちばん近い壁（ナビメッシュの縁。建物の外壁を含む）まで %s・引き直し %d 回（この人 %d 回・うち経路が求められず失敗 %d 回）・ナビの面が見つからなかった回数 %d"),
			W.PersonId, Paths->GetTime(), W.Location.X * 0.01, W.Location.Y * 0.01, W.LongestStillSec, Person ? *Person->Destination : TEXT("?"),
			Goals.IsValidIndex(W.PersonId) ? *FString::Printf(TEXT("%.1f, %.1f"), Goals[W.PersonId].X * 0.01, Goals[W.PersonId].Y * 0.01) : TEXT("?"),
			Goals.IsValidIndex(W.PersonId) ? FVector::Dist2D(Goals[W.PersonId], W.Location) * 0.01 : -1.0, Person ? Person->PathLengthM : -1.0, *PointText, W.Velocity.Size2D() * 0.01,
			Near, NearArrived, NearStill, *FString::Join(NearList, TEXT(" ")), StillAll, *WallText, State->Replans, State->ReplanTries.FindRef(W.PersonId).X, State->ReplanTries.FindRef(W.PersonId).Y, W.SnapMisses));
	}
	for (const FEvsWalkerState& W : Now)
	{
		bAll &= W.bArrived;
		for (int32 K = 0; K < Report.Points.Num(); ++K)
		{
			FEvsPassagePoint& Point = Report.Points[K];
			if (!State->Seen[K].Contains(W.PersonId) && FVector2D::Distance(FVector2D(W.Location.X, W.Location.Y) * 0.01, Point.PosM) <= Point.RadiusM)
			{
				State->Seen[K].Add(W.PersonId);
				Point.FirstSec = Point.FirstSec < 0.f ? Paths->GetTime() : Point.FirstSec;
				Point.LastSec = Paths->GetTime();
			}
		}
	}
	if (bAll)
	{
		State->bRunning = false;
	}
}

const FEvsPassageReport& FEvsPassageRun::Abort(const FString& Why)
{
	if (State.IsValid())
	{
		State->bRunning = false;
		State->AbortReason = Why;
	}
	return Finish();
}

namespace EvsPassageImplEd
{
	void Percentiles(const TArray<double>& Ms, double& OutAvg, double& OutWorst1, double& OutMax)
	{
		if (Ms.Num() == 0)
		{
			return;
		}
		double Sum = 0.0;
		for (const double V : Ms) { Sum += V; }
		OutAvg = Sum / Ms.Num();
		TArray<double> Sorted = Ms;
		Sorted.Sort([](double A, double B) { return A > B; });
		const int32 Worst = FMath::Max(1, Sorted.Num() / 100);
		double WorstSum = 0.0;
		for (int32 I = 0; I < Worst; ++I) { WorstSum += Sorted[I]; }
		OutWorst1 = WorstSum / Worst;
		OutMax = Sorted[0];
	}
}

const FEvsPassageReport& FEvsPassageRun::Finish()
{
	using namespace EvsPassageImplEd;
	if (!State.IsValid() || !State->Paths.IsValid())
	{
		if (State.IsValid())
		{
			GLog->RemoveOutputDevice(&State->Errors);
		}
		State.Reset();
		if (Report.Error.IsEmpty())
		{
			Report.Error = TEXT("通行検査が始まっていません");
		}
		return Report;
	}
	State->bRunning = false;
	UEvsPathSubsystem* Paths = State->Paths.Get();
	const FEvsPassageSettings& Settings = State->Settings;
	FErrorCounter& Errors = State->Errors;
	GLog->RemoveOutputDevice(&Errors);
	Report.EndSec = Paths->GetTime();
	Report.Replans = State->Replans;
	for (int32 K = 0; K < Report.Points.Num(); ++K)
	{
		Report.Points[K].Passed = State->Seen[K].Num();
	}
	Percentiles(State->StepMs, Report.StepMsAvg, Report.StepMsWorst1, Report.StepMsMax);
	if (State->FrameMs.Num() > 0)
	{
		Report.bFrameMeasured = true;
		Report.Frames = State->FrameMs.Num();
		Percentiles(State->FrameMs, Report.FrameMsAvg, Report.FrameMsWorst1, Report.FrameMsMax);
		Report.Pas4 = Report.FrameMsAvg <= 16.7 && Report.FrameMsWorst1 <= 33.3;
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
	Report.StopDetails = State->StopNotes;
	Report.Pas1 = !Report.People.ContainsByPredicate([](const FEvsPassagePerson& P) { return !P.bArrived; });
	Report.Pas2 = !Report.People.ContainsByPredicate([](const FEvsPassagePerson& P) { return P.LongestStillSec > 15.f; });
	float LastArrival = 0.f;
	for (const FEvsPassagePerson& P : Report.People)
	{
		LastArrival = FMath::Max(LastArrival, P.ArrivalSec);
	}
	Report.Pas3 = Report.Pas1 && LastArrival <= Report.TimeLimitSec;
	Report.Pas5 = Errors.Count == 0;
	Report.bRan = State->AbortReason.IsEmpty();
	Report.Error = State->AbortReason;
	auto Issue = [this](const TCHAR* Check, EEvsCheckSeverity Severity, const FString& Target, const FString& Message, const FVector2D& At)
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
			if (Report.bFrameMeasured)
		{
			Frame->SetStringField(TEXT("source"), TEXT("PIE"));
			Frame->SetStringField(TEXT("note"), TEXT("PIE のフレーム時間。基準機（RTX 4060 Ti）・1920×1080 で測ったときだけ PAS-4 の合否に使う"));
			Frame->SetNumberField(TEXT("frames"), Report.Frames);
			Frame->SetNumberField(TEXT("avgMs"), Report.FrameMsAvg);
			Frame->SetNumberField(TEXT("worst1PercentMs"), Report.FrameMsWorst1);
			Frame->SetNumberField(TEXT("maxMs"), Report.FrameMsMax);
		}
		else
		{
			Frame->SetStringField(TEXT("source"), TEXT("headless"));
			Frame->SetStringField(TEXT("note"), TEXT("画面なしの 1 歩の処理時間（参考）。PAS-4 は PIE での測定が要るので未確認"));
			Frame->SetNumberField(TEXT("avgMs"), Report.StepMsAvg);
			Frame->SetNumberField(TEXT("worst1PercentMs"), Report.StepMsWorst1);
			Frame->SetNumberField(TEXT("maxMs"), Report.StepMsMax);
		}
		Root->SetObjectField(TEXT("frameTime"), Frame);
		const TSharedRef<FJsonObject> Pas = MakeShared<FJsonObject>();
		Pas->SetBoolField(TEXT("PAS-1"), Report.Pas1);
		Pas->SetBoolField(TEXT("PAS-2"), Report.Pas2);
		Pas->SetBoolField(TEXT("PAS-3"), Report.Pas3);
			if (Report.bFrameMeasured)
		{
			Pas->SetBoolField(TEXT("PAS-4"), Report.Pas4);
		}
		else
		{
			Pas->SetStringField(TEXT("PAS-4"), TEXT("未確認"));
		}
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
	State.Reset();
	return Report;
}

FEvsPassageReport EvsPassageCheck::Run(UWorld* World, const FEvsWorldDoc& Doc, const FEvsPassageSettings& Settings)
{
	FEvsPassageRun RunState;
	if (!RunState.Begin(World, Doc, Settings))
	{
		return RunState.Finish();
	}
	while (RunState.Tick(Settings.DtSec))
	{
	}
	return RunState.Finish();
}
