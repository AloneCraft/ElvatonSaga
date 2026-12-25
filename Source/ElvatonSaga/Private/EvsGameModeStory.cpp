// ゲームモード：封印の戦い・章の敵・場面のカメラ。
#include "EvsGameFrameworkInternal.h"

using namespace EvsGameInternal;

void AEvsGameMode::UpdateSealRoom()
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Units || !Progress || !Master)
	{
		return;
	}
	// 封印の間は、世界のダンジョンの「ragon_temple」の中で入口から遠い部屋（TalkerSpot の far）。見つかったら覚える。無い世界では見つからないまま。
	if (!bSealRoomKnown)
	{
		const FEvsWorldDungeon* Temple = LevelDungeons.FindByPredicate([](const FEvsWorldDungeon& D) { return D.Key == TEXT("ragon_temple"); });
		FVector2D CenterM;
		if (Temple && EvsDungeonPlacement::TalkerSpot(Temple->Layout, TEXT("far"), CenterM))
		{
			SetSealRoom(FName(*Temple->Id), CenterM);
		}
	}
	// 倒れて消えた影の番号は持ち続けない（読み込みなどで単位が入れ替わったとき、出ていないのに出ている扱いにしない）。
	SealShadowUnits.RemoveAll([Units](int32 UnitId)
	{
		float Hp = 0.f;
		float MaxHp = 0.f;
		return !Units->GetUnitHealth(UnitId, Hp, MaxHp);
	});
	const FVector Leader = Units->GetLeaderLocation();
	const int32 DungeonIndex = EvsTravel::FindDungeonAt(FVector2D(Leader.X * 0.01, Leader.Y * 0.01), TravelDungeons);
	const bool bHeroInTemple = bSealRoomKnown && TravelDungeons.IsValidIndex(DungeonIndex) && TravelDungeons[DungeonIndex].Id == SealDungeonId;
	const bool bShow = EvsSeal::ShouldShowShadows(Progress->ChapterId, Progress->ChapterStep, Progress->HasFlag(TEXT("story.ragon_sealed")), bHeroInTemple);

	if (!bShow)
	{
		// 神殿を出た・封じた：影を消す（DespawnUnit は消すだけ。OnUnitDied は呼ばれず、経験値・倒した数も動かない）。
		for (int32 UnitId : SealShadowUnits)
		{
			Units->DespawnUnit(UnitId);
		}
		SealShadowUnits.Reset();
		return;
	}
	if (!SealShadowUnits.IsEmpty())
	{
		return;
	}
	// 影は封印の中心の左右 3m に、mon_r015 と mon_r016 を 1 体ずつ。出し方は SpawnEnemies と同じ。
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	const FName ShadowTypes[2] = { TEXT("mon_r015"), TEXT("mon_r016") };
	for (int32 Index = 0; Index < 2; ++Index)
	{
		int32 TypeIndex = INDEX_NONE;
		const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(ShadowTypes[Index], &TypeIndex);
		if (!Type)
		{
			UE_LOG(LogEvsGame, Warning, TEXT("ラゴンの影 %s の種類が無いので、封印の間に出しません"), *ShadowTypes[Index].ToString());
			continue;
		}
		FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(*Type, TypeIndex, 1, FindBehaviorIndex(Type->Behavior));
		Params.Team = EEvsTeam::Enemy;
		EvsGameplay::AddSpells(Params, *Type, Master->Get().Spells);
		const FVector2D PosM(SealCenterM.X + (Index == 0 ? -3.0 : 3.0), SealCenterM.Y);
		Params.Location = FVector(PosM.X * 100.0, PosM.Y * 100.0, 0.0);
		if (Ground && Ground->HasTerrain())
		{
			Params.Location.Z = Ground->GetGroundZ(Params.Location.X, Params.Location.Y);
		}
		const int32 SpawnedId = Units->SpawnUnit(Params);
		if (Type->DamageTakenScale != 1.f)
		{
			Units->SetUnitDamageTakenScale(SpawnedId, Type->DamageTakenScale);	// 影の受ける被害（0.05）
		}
		Units->SetUnitSealTraits(SpawnedId, Type->Unkillable, Type->StatusImmune, Type->ChargeSec, Type->HitMaxHpRatio);
		SealShadowUnits.Add(SpawnedId);
	}
}

bool AEvsGameMode::TryStartSealPrayer(FString& OutMessage)
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	if (!Units || !Party || !Inventory)
	{
		OutMessage = TEXT("使えません：仕組みがそろっていません");
		return false;
	}
	// 封印の間の中（封印の中心から 15m 以内）で、影が出ているときだけ祈れる。
	const FVector Leader = Units->GetLeaderLocation();
	const bool bInRoom = bSealRoomKnown && FVector2D::Distance(FVector2D(Leader.X, Leader.Y), SealCenterM * 100.0) <= EvsSeal::PrayRangeCm;
	if (!bInRoom || SealShadowUnits.Num() != 2)
	{
		OutMessage = TEXT("ここで　つかっても　なにも　おこらない");
		return false;
	}
	auto IsActive = [Party](int32 PersonId)
	{
		const FEvsPartyMember* Member = EvsParty::Find(Party->GetRoster(), PersonId);
		return Member && Member->State == EEvsMemberState::Active;
	};
	if (!IsActive(10))
	{
		OutMessage = TEXT("ルーナが　いなければ　いのりは　とどかない");
		return false;
	}
	if (!IsActive(11))
	{
		OutMessage = TEXT("ゼナが　いなければ　いのりは　とどかない");
		return false;
	}
	if (Inventory->GetCount(TEXT("key_ankoku_no_sho")) <= 0)
	{
		OutMessage = TEXT("あんこくのしょが　なければ　ふういんは　ひらかない");
		return false;
	}
	if (bSealPraying)
	{
		OutMessage = TEXT("いま　いのっている");
		return false;
	}
	// ひかりのしるしは減らない（大事な品。DEC-347 (11)）。
	float Hp = 0.f;
	float MaxHp = 0.f;
	Units->GetUnitHealth(Units->GetLeaderUnitId(), Hp, MaxHp);
	bSealPraying = true;
	SealClockSec = 0.0;
	SealProgressSec = 0.0;
	SealPauseUntil = 0.0;
	SealLastHeroHp = Hp;
	bSealBanterShown = false;
	SealBanterSecondAt = -1.0;
	SealStrikeCountAtStart = Units->ChargeFireCount;
	OutMessage = TEXT("ひかりのしるしを　かかげた。ふういんの　いのりを　はじめる");
	return true;
}

float AEvsGameMode::GetSealProgress01() const
{
	return bSealPraying ? static_cast<float>(FMath::Clamp(SealProgressSec / EvsSeal::PrayerSec, 0.0, 1.0)) : 0.f;
}

void AEvsGameMode::UpdateSealPrayer(float DeltaSeconds)
{
	// 封じたあとの場面：戦闘中は会話の窓が閉じるので、戦闘が終わってから出す（影を消したので数秒で終わる）。
	if (bSealScenePending)
	{
		const UEvsBattleSubsystem* Battle = GetWorld() ? GetWorld()->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
		if (!Battle || !Battle->IsInBattle())
		{
			bSealScenePending = false;
			ShowSealScene();
		}
	}
	if (!bSealPraying)
	{
		return;
	}
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Units)
	{
		bSealPraying = false;
		return;
	}
	float Hp = 0.f;
	float MaxHp = 0.f;
	Units->GetUnitHealth(Units->GetLeaderUnitId(), Hp, MaxHp);
	// 主人公が倒れた：祈りをやめる（状態を消すだけ。あとは、いまのゲームオーバーのまま。DEC-365）。影が消えた（神殿を出た・封じた）ときも同じ。
	if (Hp <= 0.f || SealShadowUnits.IsEmpty())
	{
		bSealPraying = false;
		return;
	}
	SealClockSec += DeltaSeconds;
	// 主人公が攻撃を受けたら、2 秒だけ進みが止まる（進んだ分は残る）。
	if (Hp < SealLastHeroHp)
	{
		SealPauseUntil = SealClockSec + EvsSeal::PrayerHitPauseSec;
	}
	SealLastHeroHp = Hp;
	if (SealClockSec >= SealPauseUntil)
	{
		SealProgressSec += DeltaSeconds;
	}
	// 掛け合い：影の重い 1 撃が撃たれたら 1 行目。BanterGapSec 後に 2 行目。祈り 1 回につき 1 度だけ。
	if (!bSealBanterShown)
	{
		UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this);
		if (SealBanterSecondAt < 0.0 && Units->ChargeFireCount > SealStrikeCountAtStart)
		{
			FString Name;
			if (const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this))
			{
				for (const FEvsPartyMember& Member : Party->GetRoster().Members)
				{
					if (!Member.Protagonist && Member.State == EEvsMemberState::Active)
					{
						Name = Member.Name;
						break;
					}
				}
			}
			if (Notice)
			{
				Notice->Post(FString::Printf(TEXT("%s「ゾーンは……これより強いのか……？」"), *Name));
			}
			SealBanterSecondAt = SealClockSec + EvsSeal::BanterGapSec;
		}
		else if (SealBanterSecondAt >= 0.0 && SealClockSec >= SealBanterSecondAt)
		{
			if (Notice)
			{
				Notice->Post(TEXT("ラゴンの影「私は父上よりも強い……！」"));
			}
			bSealBanterShown = true;
		}
	}
	if (SealProgressSec >= EvsSeal::PrayerSec)
	{
		FinishSealPrayer();
	}
}

void AEvsGameMode::FinishSealPrayer()
{
	UEvsUnitSubsystem* Units = GetWorld() ? GetWorld()->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	// 影は死なせずに消す（経験値・お金・倒した数は動かない）。
	if (Units)
	{
		for (int32 UnitId : SealShadowUnits)
		{
			Units->DespawnUnit(UnitId);
		}
	}
	SealShadowUnits.Reset();
	if (Progress)
	{
		Progress->SetFlag(TEXT("story.ragon_sealed"));
	}
	bSealPraying = false;
	bSealScenePending = true;
}

void AEvsGameMode::ShowSealScene()
{
	// 話し手が空の行は地の文（話す人の名前を出さない）。カメラは空のまま：章の町を持たない場面では使えない。
	TArray<FEvsChapterLineDef> Lines;
	auto AddLine = [&Lines](const TCHAR* Who, const TCHAR* Text)
	{
		FEvsChapterLineDef Line;
		Line.Who = Who;
		Line.Text = Text;
		Lines.Add(Line);
	};
	AddLine(TEXT(""), TEXT("封印の間の光が、澄んでいく。"));
	AddLine(TEXT(""), TEXT("封印の奥に、黒い外套の青年が眠っている。"));
	AddLine(TEXT("ラゴン"), TEXT("……ありがとう。父の闇は、ぼくが連れていく。いつか、この名がのろいの名になっても……きみたちだけは、ほんとうを覚えていてくれ。"));
	ShowScene(Lines, nullptr);
}

int32 AEvsGameMode::GetChapterFoeRefugeMode(FName FoeId) const
{
	const FChapterFoeRun* Run = ChapterFoeRuns.Find(FoeId);
	return Run ? Run->Mode : 0;
}

void AEvsGameMode::UpdateFoeRefuge(const FEvsChapterFoeDef& Foe, int32 Unit, const FVector2D& TownM)
{
	UWorld* World = GetWorld();
	UEvsUnitSubsystem* Units = World->GetSubsystem<UEvsUnitSubsystem>();
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	FVector At;
	float Hp = 0.f, MaxHp = 0.f;
	if (!Units || !Progress || !Master || !Units->GetUnitLocation(Unit, At) || !Units->GetUnitHealth(Unit, Hp, MaxHp))
	{
		return;
	}
	FChapterFoeRun& Run = ChapterFoeRuns.FindOrAdd(Foe.Id);
	const double Now = World->GetTimeSeconds();
	const double Dt = Run.LastTime < 0.0 ? 0.0 : FMath::Clamp(Now - Run.LastTime, 0.0, 0.2);
	Run.LastTime = Now;
	const FVector2D RefugeCm = (TownM + Foe.Refuge) * 100.0;
	// 逃げ場のそばに味方（主人公か仲間）がいるか。
	bool bGuarded = false;
	TArray<int32> Allies;
	CompanionUnitByPerson.GenerateValueArray(Allies);
	for (TActorIterator<AEvsPlayerCharacter> It(World); It; ++It)
	{
		Allies.Add(It->GetUnitId());
	}
	for (const int32 Ally : Allies)
	{
		FVector AllyAt;
		float AllyHp = 0.f, AllyMax = 0.f;
		if (Ally != 0 && Units->GetUnitLocation(Ally, AllyAt) && Units->GetUnitHealth(Ally, AllyHp, AllyMax) && AllyHp > 0.f
			&& FVector2D::Distance(FVector2D(AllyAt), RefugeCm) <= Foe.RefugeBlockM * 100.0)
		{
			bGuarded = true;
			break;
		}
	}
	constexpr double CoolSec = 8.0;			// 塞がれた・取り戻した後、次に逃げ場へ走るまで【仮】
	constexpr double HealPerSec = 0.15;		// 逃げ場で 1 秒に取り戻す体力（最大の割合）【仮】
	if (Run.Mode == 0)
	{
		if (Hp < MaxHp * Foe.RefugeBelow && Now >= Run.CoolUntil)
		{
			Run.Mode = 1;
			UE_LOG(LogEvsGame, Display, TEXT("章の敵 %s が逃げ場へ走ります（体力 %.0f / %.0f）"), *Foe.Id.ToString(), Hp, MaxHp);
		}
		return;
	}
	if (bGuarded)
	{
		// 塞がれた：逃げ場をあきらめ、広場で戦う（脚本 8-3「広場に足を据えてこちらを向く」）。
		Run.Mode = 0;
		Run.CoolUntil = Now + CoolSec;
		Progress->SetFlag(EvsChapter::FoeBlockedFlag(Foe));
		UE_LOG(LogEvsGame, Display, TEXT("章の敵 %s は逃げ場を塞がれました"), *Foe.Id.ToString());
		return;
	}
	// 走る間と取り戻す間は、敵のふだんの動き（追う・攻める）を止める。
	Units->AddUnitStatus(Unit, EEvsStatusKind::Stop, 0.3f, 0.f);
	if (Run.Mode == 1)
	{
		const FVector2D Here(At);
		const double Dist = FVector2D::Distance(Here, RefugeCm);
		const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(Foe.Unit);
		const double Step = (Type ? Type->SpeedM : 4.0) * 150.0 * Dt;	// ふだんの 1.5 倍の速さで
		if (Dist <= 100.0)
		{
			Run.Mode = 2;
			UE_LOG(LogEvsGame, Display, TEXT("章の敵 %s が逃げ場に着き、力を取り戻し始めます"), *Foe.Id.ToString());
			return;
		}
		const FVector2D Next = Here + (RefugeCm - Here) / Dist * FMath::Min(Step, Dist);
		const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
		const double Z = Ground && Ground->HasTerrain() ? Ground->GetGroundZ(Next.X, Next.Y) : At.Z;
		Units->SetUnitLocation(Unit, FVector(Next.X, Next.Y, Z));
		return;
	}
	Hp = FMath::Min(MaxHp, Hp + static_cast<float>(MaxHp * HealPerSec * Dt));
	Units->SetUnitHealth(Unit, Hp);
	if (Hp >= MaxHp)
	{
		Run.Mode = 0;
		Run.CoolUntil = Now + CoolSec;
		UE_LOG(LogEvsGame, Display, TEXT("章の敵 %s が力を取り戻しました"), *Foe.Id.ToString());
	}
}

int32 AEvsGameMode::GetChapterFoeUnit(FName FoeId) const
{
	const int32* Unit = ChapterFoeUnits.Find(FoeId);
	return Unit ? *Unit : 0;
}

void AEvsGameMode::UpdateChapterFoes()
{
	UWorld* World = GetWorld();
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Progress || !Master || !Units)
	{
		return;
	}
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	auto HasFlag = [Progress](FName Flag) { return Progress->HasFlag(Flag); };
	for (const FEvsChapterDef& Chapter : Master->Get().Chapters.Chapters)
	{
		for (const FEvsChapterFoeDef& Foe : Chapter.Foes)
		{
			int32& Unit = ChapterFoeUnits.FindOrAdd(Foe.Id);
			float Hp = 0.f, MaxHp = 0.f;
			const bool bAlive = Unit != 0 && Units->GetUnitHealth(Unit, Hp, MaxHp);
			const bool bWanted = EvsChapter::IsFoePresent(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, Foe, HasFlag);
			if (!bWanted)
			{
				if (bAlive)
				{
					Units->DespawnUnit(Unit);	// 出る間が終わった（倒さずに先へ進んだ・はじめから）
				}
				Unit = 0;
				ChapterFoeRuns.Remove(Foe.Id);
				continue;
			}
			if (!bAlive)
			{
				// 出ていない（初め・読み直し・単位を全部消したあと）：町の決まった場所に出す。町の無い世界では出さない。
				// 出していた敵が消えたばかりなら、倒れた知らせ（HandleUnitDied）を 1 秒待つ。知らせより先に出し直すと、印が立たない。
				const double Now = World->GetTimeSeconds();
				if (Unit != 0)
				{
					ChapterFoeLost.Add(Unit, TPair<FName, double>(Foe.Id, Now));
					Unit = 0;
				}
				bool bJustLost = false;
				for (TMap<int32, TPair<FName, double>>::TIterator It(ChapterFoeLost); It; ++It)
				{
					if (Now - It.Value().Value > 1.0)
					{
						It.RemoveCurrent();
					}
					else
					{
						bJustLost |= It.Value().Key == Foe.Id;
					}
				}
				if (bJustLost)
				{
					continue;
				}
				int32 TypeIndex = INDEX_NONE;
				const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(Foe.Unit, &TypeIndex);
				FVector2D TownM;
				if (!Type || !GetChapterTownCenterM(Chapter, TownM))
				{
					continue;
				}
				FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(*Type, TypeIndex, 1, FindBehaviorIndex(Type->Behavior));
				Params.Team = EEvsTeam::Enemy;
				EvsGameplay::AddSpells(Params, *Type, Master->Get().Spells);
				const FVector2D AtM = TownM + Foe.Place;
				Params.Location = FVector(AtM.X * 100.0, AtM.Y * 100.0, 0.0);
				if (Ground && Ground->HasTerrain())
				{
					Params.Location.Z = Ground->GetGroundZ(Params.Location.X, Params.Location.Y);
				}
				Unit = Units->SpawnUnit(Params);
				if (Unit == 0)
				{
					continue;
				}
				UE_LOG(LogEvsGame, Display, TEXT("章の敵 %s（%s）を出しました（%.1f, %.1f）"), *Foe.Id.ToString(), *Type->Name, AtM.X, AtM.Y);
				ChapterFoeRuns.Remove(Foe.Id);	// 出し直した敵は、逃げ場の動きを初めから
			}
			float Remaining = 0.f;
			if (Foe.Stopped && (!Units->GetUnitStatus(Unit, EEvsStatusKind::Stop, Remaining) || Remaining < 30.f))
			{
				Units->AddUnitStatus(Unit, EEvsStatusKind::Stop, 600.f, 0.f);	// ノバンのストップ（出ている間ずっと）
			}
			FVector2D FoeTownM;
			if (Foe.RefugeBelow > 0.0 && GetChapterTownCenterM(Chapter, FoeTownM))
			{
				UpdateFoeRefuge(Foe, Unit, FoeTownM);
			}
		}
	}
}

void AEvsGameMode::ApplyChapterWorldChanges()
{
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Progress || !Master)
	{
		return;
	}
	TArray<FString> All;
	TSet<FString> Done;
	EvsChapter::CollectWorldChanges(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, All, Done);
	// 当てた形と違う分だけ当て直す（初めは全部。はじめからで元へ戻す分も）。世界情報がまだ地面の仕組みに登録されていない・その世界に無い
	// 変化は、当てたことにせず、1 秒おきに当て直す。
	const double Now = GetWorld()->GetRealTimeSeconds();
	auto Apply = [this, Now](const FString& Change, bool bOn, TFunctionRef<bool()> SetWorld)
	{
		const bool* Applied = AppliedWorldChanges.Find(Change);
		if ((Applied && *Applied == bOn) || (!Applied && Now < WorldChangeRetryAt))
		{
			return;
		}
		if (SetWorld())
		{
			AppliedWorldChanges.Add(Change, bOn);
			UE_LOG(LogEvsGame, Display, TEXT("世界の変化 %s を%s"), *Change, bOn ? TEXT("当てました") : TEXT("元に戻しました"));
		}
		else
		{
			AppliedWorldChanges.Remove(Change);
			WorldChangeRetryAt = Now + 1.0;
		}
	};
	// 塞ぐ山は、章の手順でなく、崩した印で決まる（DEC-442）。
	for (const FEvsMountainBreakDef* Def : EvsMountainBreak::Select(Master->Get().MountainBreaks, TerrainWorldId))
	{
		const bool bBroken = Progress->HasFlag(Def->Flag);
		Apply(TEXT("mountainBreak:") + Def->Id.ToString(), bBroken, [this, Def, bBroken]() { return EvsStoryWorld::SetMountainBroken(GetWorld(), Def->Id.ToString(), bBroken); });
	}
	for (const FString& Change : All)
	{
		EvsChapter::EWorldChange Kind;
		FString Id;
		if (!EvsChapter::ParseWorldChange(Change, Kind, Id))
		{
			continue;
		}
		const bool bOn = Done.Contains(Change);
		Apply(Change, bOn, [this, Kind, &Id, bOn]()
		{
			return Kind == EvsChapter::EWorldChange::BridgeSpan ? EvsStoryWorld::SetBridgeSpanRemoved(GetWorld(), Id, bOn) : EvsStoryWorld::SetRiverRefilled(GetWorld(), Id, bOn);
		});
	}
}

void AEvsGameMode::RegisterMountains()
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsGroundSubsystem* Ground = GetWorld() ? GetWorld()->GetSubsystem<UEvsGroundSubsystem>() : nullptr;
	if (!Master || !Ground)
	{
		return;
	}
	TArray<FEvsMountainRegion> Regions;
	for (const FEvsMountainBreakDef* Def : EvsMountainBreak::Select(Master->Get().MountainBreaks, TerrainWorldId))
	{
		FEvsMountainRegion& Region = Regions.AddDefaulted_GetRef();
		Region.Id = Def->Id.ToString();
		for (const FEvsFootingPoint& Point : Def->Polygon)
		{
			Region.PolygonM.Add(FVector2D(Point.X, Point.Y));
		}
	}
	Ground->SetMountainRegions(Regions);

	// 割れる山の部品がレベルに無ければ、見えない壁にならないよう、仮の岩山を出す（DEC-444。部品を置けば出なくなる）。
	EvsStoryWorld::ClearMountainStandIns(GetWorld());
	for (const FEvsMountainBreakDef* Def : EvsMountainBreak::Select(Master->Get().MountainBreaks, TerrainWorldId))
	{
		const FString MountainId = Def->Id.ToString();
		if (EvsStoryWorld::HasMountainPart(GetWorld(), MountainId))
		{
			continue;
		}
		TArray<FVector> CornersCm = EvsMountainBreak::StandInRock(Def->Polygon, [Ground](double XM, double YM) { return Ground->GetGroundZ(XM * 100.0, YM * 100.0) * 0.01; });
		for (FVector& Corner : CornersCm)
		{
			Corner *= 100.0;
		}
		if (EvsStoryWorld::AddMountainStandIn(GetWorld(), MountainId, CornersCm))
		{
			EvsStoryWorld::SetMountainBroken(GetWorld(), MountainId, Ground->IsMountainBroken(MountainId));	// 崩したあとに登録し直しても、出したままにしない
			UE_LOG(LogEvsGame, Display, TEXT("塞ぐ山 %s の部品（%s/mountain_before）がレベルに無いので、仮の岩山を出しました"), *MountainId, *MountainId);
		}
	}
}

bool AEvsGameMode::TryBreakMountain(FName ItemId, FString& OutMessage)
{
	UWorld* World = GetWorld();
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	const UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	const UEvsBattleSubsystem* Battle = World ? World->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	if (!Master || !Progress || !Inventory || !Units)
	{
		OutMessage = TEXT("使えません：仕組みがそろっていません");
		return false;
	}
	if (bFlying || (Battle && Battle->IsInBattle()) || Dialogue.IsOpen() || EventRunner.IsRunning())
	{
		OutMessage = TEXT("いまは　つかえない");
		return false;
	}
	auto HasFlag = [Progress](FName Flag) { return Progress->HasFlag(Flag); };
	OutMessage = TEXT("ここで　つかっても　なにも　おこらない");
	for (const FEvsMountainBreakDef* Def : EvsMountainBreak::Select(Master->Get().MountainBreaks, TerrainWorldId))
	{
		const AEvsTalker* Stone = FindTalker(Def->Talker);
		if (Def->Item != ItemId || !Stone || !Stone->IsPresent())
		{
			continue;
		}
		const double DistanceM = FVector2D::Distance(FVector2D(Units->GetLeaderLocation()), FVector2D(Stone->GetActorLocation())) * 0.01;
		const bool bInTime = EvsChapter::IsPresent(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, Def->From, FString(), HasFlag);
		const EvsMountainBreak::EUse Use = EvsMountainBreak::CheckUse(*Def, DistanceM, bInTime, HasFlag);
		if (Use == EvsMountainBreak::EUse::Nothing)
		{
			continue;
		}
		if (Use == EvsMountainBreak::EUse::NeedPeople)
		{
			OutMessage = Def->NeedText;
			return false;
		}
		if (!Inventory->RemoveItem(ItemId, 1))
		{
			OutMessage = TEXT("使えません：品物を持っていません");
			return false;
		}
		Progress->SetFlag(Def->Flag);
		MountainScenePending = Def->Id;	// 次の更新で山が開き、続けて台詞が出る
		if (UEvsScreenFlowSubsystem* Flow = World->GetSubsystem<UEvsScreenFlowSubsystem>(); Flow && Flow->GetState().Screen == EEvsScreen::Menu)
		{
			Flow->CloseMenu();
		}
		const FEvsItemDef* Item = Master->Get().FindItem(ItemId);
		OutMessage = FString::Printf(TEXT("%sを　かざした"), Item ? *Item->Name : *ItemId.ToString());
		UE_LOG(LogEvsGame, Display, TEXT("塞ぐ山 %s を崩しました"), *Def->Id.ToString());
		return true;
	}
	return false;
}

void AEvsGameMode::ShowPendingMountainScene()
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const UEvsBattleSubsystem* Battle = GetWorld()->GetSubsystem<UEvsBattleSubsystem>();
	if (MountainScenePending.IsNone() || !Master || Dialogue.IsOpen() || EventRunner.IsRunning() || (Battle && Battle->IsInBattle()))
	{
		return;	// 戦闘中は会話の窓が閉じるので、終わってから出す
	}
	const FName Id = MountainScenePending;
	if (const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>(); Ground && !Ground->IsMountainBroken(Id.ToString()))
	{
		return;	// 台詞の後ろに、崩れる前の山を残さない
	}
	MountainScenePending = NAME_None;
	if (const FEvsMountainBreakDef* Def = Master->Get().MountainBreaks.Breaks.FindByPredicate([Id](const FEvsMountainBreakDef& D) { return D.Id == Id; }))
	{
		ShowScene(Def->Scene, nullptr);
	}
}

void AEvsGameMode::UpdateSceneCamera()
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* HeroPawn = PC ? PC->GetPawn() : nullptr;
	if (!PC || !HeroPawn)
	{
		return;
	}
	auto ReturnToHero = [this, PC, HeroPawn]()
	{
		if (bSceneCameraAway)
		{
			PC->SetViewTargetWithBlend(HeroPawn, EvsSceneCamera::BlendSec, VTBlend_Cubic);
			bSceneCameraAway = false;
		}
	};
	// 場面の窓（相手のいない窓）：行ごとのカメラ（DEC-321）。
	const bool bSceneOpen = Dialogue.IsOpen() && DialogueTalker.IsNone() && SceneCameraLines.Num() > 0;
	// 会話の台本の窓：camera 命令で決めた地点（DEC-323）。台本が終わって窓が閉じたら消す。
	const bool bEventCamera = Dialogue.IsOpen() && !DialogueTalker.IsNone() && !EventCameraSpec.IsEmpty();
	if (!Dialogue.IsOpen() && !EventRunner.IsRunning())
	{
		EventCameraSpec.Reset();
		AppliedEventCameraSpec.Reset();
	}
	if (!bSceneOpen && !bEventCamera)
	{
		ReturnToHero();
		if (!Dialogue.IsOpen())
		{
			SceneCameraLines.Reset();
			SceneCameraLine = INDEX_NONE;
		}
		return;
	}
	bool bHero = false;
	FVector2D TargetM;
	if (bSceneOpen)
	{
		if (Dialogue.Line == SceneCameraLine)
		{
			return;
		}
		SceneCameraLine = Dialogue.Line;
		FVector2D LocalM;
		if (!EvsChapter::SceneCameraAt(SceneCameraLines, Dialogue.Line, bHero, LocalM))
		{
			return;	// この行まで、カメラの指定が無い（主人公のまま）
		}
		TargetM = SceneCameraTownM + LocalM;
	}
	else
	{
		if (EventCameraSpec == AppliedEventCameraSpec)
		{
			return;
		}
		AppliedEventCameraSpec = EventCameraSpec;
		FVector2D LocalM;
		FVector2D TownM;
		if (!EvsChapter::ParseCamera(EventCameraSpec, bHero, LocalM))
		{
			return;	// 読み込みの確かめで落としている
		}
		if (!bHero && !GetTalkerTownCenterM(DialogueTalker, TownM))
		{
			UE_LOG(LogEvsGame, Warning, TEXT("カメラの地点の基準になる町が、話している相手 %s にありません"), *DialogueTalker.ToString());
			return;
		}
		TargetM = TownM + LocalM;
	}
	if (bHero)
	{
		ReturnToHero();
		return;
	}
	if (!SceneCamera)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SceneCamera = GetWorld()->SpawnActor<ACameraActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
		if (SceneCamera)
		{
			SceneCamera->GetCameraComponent()->bConstrainAspectRatio = false;
			SceneCamera->GetCameraComponent()->SetFieldOfView(70.f);
		}
	}
	if (!SceneCamera)
	{
		return;
	}
	// 地点を、南東の斜め上から見下ろす【仮】。地面の高さは歩く面の表から。
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	const double GroundCm = Ground && Ground->HasTerrain() ? Ground->GetGroundZ(TargetM.X * 100.0, TargetM.Y * 100.0) : HeroPawn->GetActorLocation().Z;
	const FVector Target(TargetM.X * 100.0, TargetM.Y * 100.0, GroundCm + 150.0);
	const FVector Eye = Target + EvsSceneCamera::OffsetCm;
	SceneCamera->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation());
	PC->SetViewTargetWithBlend(SceneCamera, EvsSceneCamera::BlendSec, VTBlend_Cubic);
	bSceneCameraAway = true;
}

void AEvsGameMode::UpdateSceneMark()
{
	// 場面の窓（相手のいない窓）が開いていて、いまの行までの mark が "on" の間だけ、地面に閉じた光る線を描く（DEC-324）。
	const bool bOpen = Dialogue.IsOpen() && DialogueTalker.IsNone() && SceneMarkLines.Num() > 0;
	const bool bWant = bOpen && EvsChapter::SceneMarkAt(SceneMarkLines, Dialogue.Line);
	if (!Dialogue.IsOpen())
	{
		SceneMarkLines.Reset();
	}
	if (bWant && !SceneMark)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SceneMark = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
		if (SceneMark)
		{
			USceneComponent* Root = NewObject<USceneComponent>(SceneMark);
			SceneMark->SetRootComponent(Root);
			Root->RegisterComponent();
			const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			UMaterialInstanceDynamic* Glow = EvsVisual::MakeColorMaterial(SceneMark, FLinearColor(1.0f, 0.95f, 0.55f));
			// 角と角のあいだを 2m ごとの細い板でつなぐ（地面の起伏に沿わせる）。幅 0.5m・厚さ 0.1m【仮】。
			for (int32 I = 0; I < SceneMarkPointsM.Num(); ++I)
			{
				const FVector2D A = SceneMarkPointsM[I];
				const FVector2D B = SceneMarkPointsM[(I + 1) % SceneMarkPointsM.Num()];
				const double Len = FVector2D::Distance(A, B);
				const int32 Pieces = FMath::Max(1, FMath::CeilToInt32(Len / 2.0));
				const FRotator Rot(0.0, FMath::RadiansToDegrees(FMath::Atan2(B.Y - A.Y, B.X - A.X)), 0.0);
				for (int32 K = 0; K < Pieces; ++K)
				{
					const FVector2D M = FMath::Lerp(A, B, (K + 0.5) / Pieces) * 100.0;
					const double Z = Ground && Ground->HasTerrain() ? Ground->GetGroundZ(M.X, M.Y) : 0.0;
					UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>(SceneMark);
					Piece->SetupAttachment(Root);
					Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Piece->SetCastShadow(false);
					Piece->SetStaticMesh(Cube);
					Piece->RegisterComponent();
					Piece->SetWorldLocationAndRotation(FVector(M.X, M.Y, Z + 15.0), Rot);
					Piece->SetWorldScale3D(FVector(Len / Pieces + 0.05, 0.5, 0.1));
					if (Glow)
					{
						Piece->SetMaterial(0, Glow);
					}
				}
			}
		}
	}
	else if (!bWant && SceneMark)
	{
		SceneMark->Destroy();
		SceneMark = nullptr;
	}
}
