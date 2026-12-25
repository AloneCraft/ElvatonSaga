// ゲームモード：ダンジョンの奥のボス（手引き 12。DEC-462）。
#include "EvsGameFrameworkInternal.h"

using namespace EvsGameInternal;

void AEvsGameMode::ResolveDungeonBosses()
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	TArray<FString> Skipped;
	if (Master)
	{
		EvsDungeonBoss::Resolve(Master->Get().DungeonBosses, LevelDungeons, DungeonBossSpots, Skipped);
	}
	for (const FString& Reason : Skipped)
	{
		UE_LOG(LogEvsGame, Display, TEXT("%s"), *Reason);	// ダンジョンの無い世界では、いつも出る（誤りではない）
	}
}

int32 AEvsGameMode::GetDungeonBossUnit(FName BossId) const
{
	const FDungeonBossRun* Run = DungeonBossRuns.Find(BossId);
	return Run ? Run->Unit : 0;
}

bool AEvsGameMode::IsDungeonBossType(FName UnitType) const
{
	return DungeonBossSpots.ContainsByPredicate([UnitType](const EvsDungeonBoss::FBossSpot& Spot)
		{ return Spot.Def.Unit == UnitType || Spot.Def.NextUnits.Contains(UnitType); });
}

void AEvsGameMode::ResetDungeonBossRuns()
{
	DungeonBossRuns.Reset();
	DungeonBossLost.Reset();
}

void AEvsGameMode::UpdateDungeonBosses()
{
	UWorld* World = GetWorld();
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Progress || !Master || !Units)
	{
		return;
	}
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	const double Now = World->GetTimeSeconds();
	auto HasFlag = [Progress](FName Flag) { return Progress->HasFlag(Flag); };
	// 倒れた知らせ（HandleUnitDied）は、単位が消えたのと同じフレームの後で届く。1 秒たっても来なければ、倒されたのではない。
	for (TMap<int32, FDungeonBossGone>::TIterator It(DungeonBossLost); It; ++It)
	{
		if (Now - It.Value().Time > 1.0)
		{
			It.RemoveCurrent();
		}
	}
	for (const EvsDungeonBoss::FBossSpot& Spot : DungeonBossSpots)
	{
		const FName Id = Spot.Def.Id;
		FDungeonBossRun& Run = DungeonBossRuns.FindOrAdd(Id);
		const int32 Form = EvsDungeonBoss::CurrentForm(Spot.Def.Flag, Spot.Def.FormCount(), HasFlag);
		const bool bWanted = Form >= 0 && EvsChapter::IsPresent(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, Spot.Def.From, FString(), HasFlag);
		float Hp = 0.f, MaxHp = 0.f;
		const bool bAlive = Run.Unit != 0 && Units->GetUnitHealth(Run.Unit, Hp, MaxHp);
		if (bAlive && bWanted && Run.Form == Form)
		{
			continue;
		}
		if (bAlive)
		{
			Units->DespawnUnit(Run.Unit);	// 出る間でなくなったか、進み具合が変わって別の姿になった
		}
		else if (Run.Unit != 0)
		{
			DungeonBossLost.Add(Run.Unit, FDungeonBossGone{ Id, Run.Form, Now });
		}
		Run.Unit = 0;
		bool bJustLost = false;
		for (const TPair<int32, FDungeonBossGone>& Gone : DungeonBossLost)
		{
			bJustLost |= Gone.Value.Boss == Id;
		}
		if (!bWanted || bJustLost || Now < Run.NextAt)
		{
			continue;
		}
		int32 TypeIndex = INDEX_NONE;
		const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(Spot.Def.UnitOf(Form), &TypeIndex);
		if (!Type)
		{
			continue;	// 読み込みの検査で断るので、ふつうは起きない
		}
		FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(*Type, TypeIndex, 1, FindBehaviorIndex(Type->Behavior));
		Params.Team = EEvsTeam::Enemy;
		EvsGameplay::AddSpells(Params, *Type, Master->Get().Spells);
		Params.Location = FVector(Spot.CenterM.X * 100.0, Spot.CenterM.Y * 100.0, 0.0);
		if (Ground && Ground->HasTerrain())
		{
			Params.Location.Z = Ground->GetGroundZ(Params.Location.X, Params.Location.Y);
		}
		Run.Unit = Units->SpawnUnit(Params);
		if (Run.Unit == 0)
		{
			continue;
		}
		Run.Form = Form;
		if (Type->DamageTakenScale != 1.f)
		{
			Units->SetUnitDamageTakenScale(Run.Unit, Type->DamageTakenScale);
		}
		Units->SetUnitSealTraits(Run.Unit, Type->Unkillable, Type->StatusImmune, Type->ChargeSec, Type->HitMaxHpRatio);
		UE_LOG(LogEvsGame, Display, TEXT("ダンジョンのボス %s（%s・姿 %d）を出しました（%.1f, %.1f）"), *Id.ToString(), *Type->Name, Form + 1, Spot.CenterM.X, Spot.CenterM.Y);
	}
}

void AEvsGameMode::HandleDungeonBossDied(int32 UnitId)
{
	FName Boss;
	int32 Form = 0;
	if (const FDungeonBossGone* Gone = DungeonBossLost.Find(UnitId))
	{
		// 消えたのを先に見つけていた
		Boss = Gone->Boss;
		Form = Gone->Form;
		DungeonBossLost.Remove(UnitId);
	}
	for (TPair<FName, FDungeonBossRun>& Pair : DungeonBossRuns)
	{
		if (UnitId != 0 && Pair.Value.Unit == UnitId)
		{
			Boss = Pair.Key;
			Form = Pair.Value.Form;
			Pair.Value.Unit = 0;
		}
	}
	const EvsDungeonBoss::FBossSpot* Spot = DungeonBossSpots.FindByPredicate([Boss](const EvsDungeonBoss::FBossSpot& S) { return S.Def.Id == Boss; });
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	if (Boss.IsNone() || !Spot || !Progress)
	{
		return;
	}
	const bool bLast = Form + 1 >= Spot->Def.FormCount();
	const FName Flag = bLast ? Spot->Def.Flag : EvsDungeonBoss::FormFlag(Spot->Def.Flag, Form + 1);
	Progress->SetFlag(Flag);
	DungeonBossRuns.FindOrAdd(Boss).NextAt = GetWorld()->GetTimeSeconds() + EvsDungeonBoss::NextFormDelaySec;
	UE_LOG(LogEvsGame, Display, TEXT("ダンジョンのボス %s の姿 %d を倒しました（印 %s）"), *Boss.ToString(), Form + 1, *Flag.ToString());

	// 決まった姿を倒すと、品が必ず 1 つ手に入る。二度と出ない相手なので、確率の落とし物（dropItem）にはしない。
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const FEvsItemDef* Item = Master && Spot->Def.RewardsAt(Form) ? Master->Get().FindItem(Spot->Def.RewardItem) : nullptr;
	if (Item && Inventory && Inventory->GetCount(Item->Id) == 0 && Inventory->AddItem(Item->Id, 1))
	{
		if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this))
		{
			Notice->Post(FString::Printf(TEXT("%s を手に入れた"), *Item->Name));
		}
	}
}
