#include "EvsBenchPlan.h"

#if !UE_BUILD_SHIPPING

#include "Misc/Parse.h"

EvsBenchPlan::FOptions EvsBenchPlan::ParseOptions(const TCHAR* CommandLine)
{
	FOptions Options;
	FString SceneText;
	const bool bScene = FParse::Value(CommandLine, TEXT("EvsBenchScene="), SceneText);
	FString PeopleText;
	const bool bPeople = FParse::Value(CommandLine, TEXT("EvsBenchPeople="), PeopleText);
	if (!bScene && !bPeople)
	{
		return Options;
	}
	// 人数だけなら戦闘。
	Options.Scene = EScene::Battle;
	if (bScene)
	{
		if (SceneText == TEXT("walk")) { Options.Scene = EScene::Walk; }
		else if (SceneText == TEXT("town")) { Options.Scene = EScene::Town; }
		else if (SceneText == TEXT("round")) { Options.Scene = EScene::Round; }
		else if (SceneText != TEXT("battle"))
		{
			Options.Error = FString::Printf(TEXT("場面「%s」は無い（walk・town・battle・round）"), *SceneText);
			return Options;
		}
	}
	if (Options.Scene == EScene::Battle)
	{
		Options.People = bPeople ? FCString::Atoi(*PeopleText) : BigBattlePeople;
		if (!IsPeopleStep(Options.People))
		{
			Options.Error = FString::Printf(TEXT("人数「%s」は無い（30・100・300・600）"), *PeopleText);
		}
	}
	else if (bPeople)
	{
		Options.Error = TEXT("人数は、戦闘の場面だけで選べる");
	}
	else if (Options.Scene == EScene::Round && IsGpuCaptureRequested(CommandLine))
	{
		Options.Error = TEXT("GPU の内訳は、30 分の周では取らない（記録が大きくなりすぎる）");
	}
	float Minutes = 0.f;
	if (Options.Scene == EScene::Round && FParse::Value(CommandLine, TEXT("EvsMemMinutes="), Minutes) && Minutes > 0.f)
	{
		Options.RoundMinutes = Minutes;
	}
	return Options;
}

bool EvsBenchPlan::IsWaitRequested(const TCHAR* CommandLine)
{
	return FParse::Param(CommandLine, TEXT("EvsBenchWait"));
}

bool EvsBenchPlan::IsGpuCaptureRequested(const TCHAR* CommandLine)
{
	return FParse::Param(CommandLine, TEXT("EvsBench")) && FParse::Param(CommandLine, TEXT("EvsBenchGpu"));
}

bool EvsBenchPlan::UsesOwnSlots(const TCHAR* CommandLine)
{
	return IsWaitRequested(CommandLine) || ParseOptions(CommandLine).Scene != EScene::None;
}

FString EvsBenchPlan::SceneName(const FOptions& Options)
{
	switch (Options.Scene)
	{
	case EScene::Walk: return TEXT("walk");
	case EScene::Town: return TEXT("town");
	case EScene::Battle: return FString::Printf(TEXT("battle_%d"), Options.People);
	case EScene::Round: return TEXT("round");
	default: return TEXT("none");
	}
}

FString EvsBenchPlan::ResultFile(const FString& Name, bool bGpuCapture)
{
	return bGpuCapture ? FString(TEXT("bench_gpu_scene.json")) : FString::Printf(TEXT("bench_%s_latest.json"), *Name);
}

FString EvsBenchPlan::ScreenSizeProblem(const FVector2D& Size)
{
	const int32 Width = FMath::RoundToInt32(Size.X);
	const int32 Height = FMath::RoundToInt32(Size.Y);
	return Width == ScreenWidth && Height == ScreenHeight ? FString()
		: FString::Printf(TEXT("条件を満たさない：画面が %d×%d（%d×%d で測る。起動の引数に -ForceRes があるか）"), Width, Height, ScreenWidth, ScreenHeight);
}

bool EvsBenchPlan::TargetFor(EScene Scene, int32 People, FEvsPerfCriteria& OutCriteria)
{
	if (Scene == EScene::Walk || Scene == EScene::Town)
	{
		OutCriteria = EvsPerf::UserTargetNormal();
		return true;
	}
	if (Scene == EScene::Battle && People == BigBattlePeople)
	{
		OutCriteria = EvsPerf::UserTargetBigBattle();
		return true;
	}
	return false;
}

double EvsBenchPlan::LongFrameMsFor(EScene Scene)
{
	// 目標の「遅い方のコマ」の少し上：ふだんは 1 秒 45 コマ（22.2ms）、戦闘は 1 秒 30 コマ（33.3ms）。
	return Scene == EScene::Battle ? 33.4 : 22.3;
}

bool EvsBenchPlan::IsPeopleStep(int32 People)
{
	return People == 30 || People == 100 || People == 300 || People == 600;
}

void EvsBenchPlan::SplitPeople(int32 People, int32& OutAllies, int32& OutEnemies)
{
	OutAllies = FMath::Max(0, People) / 3;
	OutEnemies = FMath::Max(0, People) - OutAllies;
}

FName EvsBenchPlan::AllyTypeAt(int32 Index)
{
	// 途中で切れても割合が偏らないよう、混ぜて並べる。
	static const TCHAR* Types[] = {
		TEXT("ally_fighter"), TEXT("ally_guard"), TEXT("ally_fighter"), TEXT("ally_scout"), TEXT("ally_healer"),
		TEXT("ally_fighter"), TEXT("ally_guard"), TEXT("ally_fighter"), TEXT("ally_scout"), TEXT("ally_healer"),
	};
	return FName(Types[FMath::Max(0, Index) % static_cast<int32>(UE_ARRAY_COUNT(Types))]);
}

FName EvsBenchPlan::EnemyTypeAt(int32 Index)
{
	constexpr int32 Kinds = 10;
	return FName(*FString::Printf(TEXT("mon_%03d"), FMath::Max(0, Index) % Kinds + 1));
}

bool EvsBenchPlan::ShouldStopBattle(double MeasuredSeconds, double MeanMs, FString& OutReason)
{
	constexpr double MinSeconds = 10.0;	// 始めの一時の重さで止めない【仮】
	constexpr double SlowestMeanMs = 1000.0 / 15.0;
	constexpr double MaxSeconds = 600.0;
	if (MeasuredSeconds >= MinSeconds && MeanMs > SlowestMeanMs)
	{
		OutReason = TEXT("平均が 1 秒 15 コマを下回ったので止めた");
		return true;
	}
	if (MeasuredSeconds >= MaxSeconds)
	{
		OutReason = TEXT("10 分たったので止めた");
		return true;
	}
	return false;
}

const TArray<FVector2D>& EvsBenchPlan::WalkRouteCm()
{
	// Tools/Chapter01Art/play_preview.py の forest・bank・riverbed と同じ点。
	static const TArray<FVector2D> Route = { FVector2D(-91440.0, -299040.0), FVector2D(-91700.0, -299370.0), FVector2D(-92030.0, -299690.0) };
	return Route;
}

void EvsBenchPlan::AdvanceRoute(int32 Count, int32& InOutIndex, int32& InOutDirection)
{
	if (Count < 2)
	{
		return;
	}
	if (InOutIndex <= 0)
	{
		InOutDirection = 1;
	}
	else if (InOutIndex >= Count - 1)
	{
		InOutDirection = -1;
	}
	InOutIndex = FMath::Clamp(InOutIndex + (InOutDirection >= 0 ? 1 : -1), 0, Count - 1);
}

const TCHAR* EvsBenchPlan::PhaseName(EPhase Phase)
{
	switch (Phase)
	{
	case EPhase::Field: return TEXT("野外");
	case EPhase::Town: return TEXT("町");
	case EPhase::Battle: return TEXT("戦闘");
	case EPhase::Menu: return TEXT("メニュー");
	case EPhase::Save: return TEXT("記録");
	case EPhase::Load: return TEXT("読み込み");
	default: return TEXT("-");
	}
}

EvsBenchPlan::EPhase EvsBenchPlan::NextPhase(EPhase Phase, bool& bOutLapDone)
{
	const int32 Next = static_cast<int32>(Phase) + 1;
	bOutLapDone = Next >= static_cast<int32>(EPhase::Count);
	return bOutLapDone ? EPhase::Field : static_cast<EPhase>(Next);
}

double EvsBenchPlan::PhaseTimeLimit(EPhase Phase)
{
	switch (Phase)
	{
	case EPhase::Field: return 120.0;	// 片道およそ 11m。ぬかるみでは秒速 0.64m
	case EPhase::Battle: return 60.0;
	default: return 30.0;
	}
}

bool EvsBenchPlan::ShouldStartLap(double ElapsedSeconds, double TotalSeconds)
{
	return ElapsedSeconds < TotalSeconds;
}

const TCHAR* EvsBenchPlan::ResultName(EResult Result)
{
	return Result == EResult::Pass ? TEXT("pass") : Result == EResult::Fail ? TEXT("fail") : TEXT("not_judged");
}

EvsBenchPlan::EResult EvsBenchPlan::JudgeRound(bool bStopped, const FEvsMemoryVerdict& Memory)
{
	if (bStopped || !Memory.bPeakOk || (Memory.bGpuJudged && !Memory.bGpuOk) || (Memory.bGrowthJudged && !Memory.bGrowthOk))
	{
		return EResult::Fail;
	}
	return Memory.bGrowthJudged && Memory.bGpuJudged ? EResult::Pass : EResult::NotJudged;
}

bool EvsBenchPlan::ReadSoakMinutes(const TCHAR* CommandLine, double& OutMinutes)
{
	float Minutes = 0.f;
	if (!FParse::Value(CommandLine, TEXT("EvsPlayTestMinutes="), Minutes) || Minutes <= 0.f)
	{
		return false;
	}
	OutMinutes = Minutes;
	return true;
}

bool EvsBenchPlan::ShouldStartSoakLap(int32 LapsDone, double ElapsedSeconds, double TotalSeconds)
{
	constexpr int32 MinLaps = 2;
	return LapsDone < MinLaps || ElapsedSeconds < TotalSeconds;
}

const TCHAR* EvsBenchPlan::FaultName(EFault Fault)
{
	switch (Fault)
	{
	case EFault::SaveFailure: return TEXT("記録の失敗");
	case EFault::BrokenSave: return TEXT("壊れた記録");
	case EFault::PadLost: return TEXT("コントローラーが抜ける");
	default: return TEXT("-");
	}
}

TArray<EvsBenchPlan::EFault> EvsBenchPlan::FaultsDue(int32 FaultsDone, double ElapsedSeconds, double TotalSeconds, bool bLast)
{
	constexpr int32 FaultCount = static_cast<int32>(EFault::Count);
	TArray<EFault> Due;
	for (int32 Index = FMath::Max(0, FaultsDone); Index < FaultCount; ++Index)
	{
		if (!bLast && ElapsedSeconds < TotalSeconds * (Index + 1) / (FaultCount + 1))
		{
			break;
		}
		Due.Add(static_cast<EFault>(Index));
	}
	return Due;
}

EvsBenchPlan::ERestore EvsBenchPlan::NextRestore(EEvsScreen Screen)
{
	switch (Screen)
	{
	case EEvsScreen::Title: return ERestore::Done;
	case EEvsScreen::Playing: return ERestore::OpenMenu;
	case EEvsScreen::Menu: return ERestore::ReturnToTitle;
	case EEvsScreen::SaveSlots: return ERestore::CloseSaveSlots;
	case EEvsScreen::Shop: return ERestore::CloseShop;
	case EEvsScreen::GuildMenu: return ERestore::CloseGuildMenu;
	case EEvsScreen::QuestOffer: return ERestore::CloseQuestOffer;
	default: return ERestore::Wait;
	}
}

#endif	// !UE_BUILD_SHIPPING
