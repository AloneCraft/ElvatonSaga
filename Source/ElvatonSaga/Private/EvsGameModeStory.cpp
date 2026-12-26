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
	const bool bShow = EvsSeal::ShouldShowShadows(Progress->ChapterId, Progress->ChapterStep, Progress->HasFlag(EvsSeal::SealedFlag), bHeroInTemple);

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

bool AEvsGameMode::ExamineMountainStone(FName TalkerId, FString& OutSpeaker, FString& OutLine)
{
	UWorld* World = GetWorld();
	const UEvsBattleSubsystem* Battle = World ? World->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	UEvsScreenFlowSubsystem* Flow = World ? World->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsPartySubsystem* Party = GetGameSubsystem<UEvsPartySubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	if (!Flow || !Progress || !Party || !Master || (Battle && Battle->IsInBattle()) || Dialogue.IsOpen() || EventRunner.IsRunning() || IsCinematicPlaying() || bFlying || bRitual)
	{
		return false;
	}
	auto HasFlag = [Progress](FName Flag) { return Progress->HasFlag(Flag); };
	const FEvsMountainBreakDef* Break = Master->Get().MountainBreaks.Breaks.FindByPredicate([&](const FEvsMountainBreakDef& B)
	{
		return B.HasPlace() && B.Talker == TalkerId && B.World == TerrainWorldId && !HasFlag(B.Flag);
	});
	const AEvsTalker* Stone = Break ? FindTalker(TalkerId) : nullptr;
	const FEvsPartyMember* Breaker = Break ? EvsParty::Find(Party->GetRoster(), Break->Person) : nullptr;
	if (!Stone || !Stone->IsPresent() || !Breaker
		|| !EvsChapter::IsPresent(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, Break->From, FString(), HasFlag))
	{
		return false;
	}
	// 仲間は名簿から消えないので、生き返るか戻れば崩せる（行き止まりにならない）。
	const bool bAbsent = Breaker->State != EEvsMemberState::Active;
	if (bAbsent || Break->NeedFlags.ContainsByPredicate([&HasFlag](FName Flag) { return !HasFlag(Flag); }))
	{
		ShowScene(bAbsent ? Break->AbsentScene : Break->NeedScene);
		return GetCurrentDialogue(OutSpeaker, OutLine);
	}
	if (!Flow->OpenMountainAsk())
	{
		return false;
	}
	MountainAskId = Break->Id;
	return true;
}

FString AEvsGameMode::GetMountainAskText() const
{
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsMountainBreakDef* Break = Master ? EvsMountainBreak::Find(Master->Get().MountainBreaks, MountainAskId) : nullptr;
	return Break ? Break->AskText : FString();
}

bool AEvsGameMode::ConfirmMountainAsk(FString& OutMessage)
{
	OutMessage.Reset();
	UEvsScreenFlowSubsystem* Flow = GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>();
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsMountainBreakDef* Break = Master ? EvsMountainBreak::Find(Master->Get().MountainBreaks, MountainAskId) : nullptr;
	if (!Flow || !Progress)
	{
		return false;
	}
	const bool bYes = Flow->GetState().GuildCursor == EvsScreenFlow::MountainYesRow;
	Flow->CloseGuildMenu();	// 画面が開いたままだと、映像がすぐに閉じる
	MountainAskId = NAME_None;
	if (!bYes || !Break)
	{
		return !bYes;
	}
	MountainScenePending = Break->Id;
	FString Speaker;
	FString Line;
	StartTalkEvent(Break->Talker, EvsMountainBreak::UseTrigger, Speaker, Line);
	// 映像の資産が無いと台本はその場で終わり、戻り値は偽になる。成否は、印が立ったか、台本が動いているかで見る。
	if (!Progress->HasFlag(Break->Flag) && !EventRunner.IsRunning())
	{
		MountainScenePending = NAME_None;
		OutMessage = TEXT("なにも　おこらない");
		return false;
	}
	return true;
}

void AEvsGameMode::UpdateMountainScene()
{
	const UEvsBattleSubsystem* Battle = GetWorld() ? GetWorld()->GetSubsystem<UEvsBattleSubsystem>() : nullptr;
	if (MountainScenePending.IsNone() || Dialogue.IsOpen() || EventRunner.IsRunning() || IsCinematicPlaying() || (Battle && Battle->IsInBattle()))
	{
		return;
	}
	const FName Id = MountainScenePending;
	MountainScenePending = NAME_None;
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsMountainBreakDef* Break = Master ? EvsMountainBreak::Find(Master->Get().MountainBreaks, Id) : nullptr;
	if (Break && Progress && Progress->HasFlag(Break->Flag))	// 途中で閉じた台本は印を立てていないので、何も出さない
	{
		ShowScene(Break->Scene, nullptr);
	}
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
		Progress->SetFlag(EvsSeal::SealedFlag);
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

void AEvsGameMode::UpdateFoeRefuge(const FEvsChapterFoeDef& Foe, int32 Unit, const FVector2D& BaseM)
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
	const FVector2D RefugeCm = (BaseM + Foe.Refuge) * 100.0;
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
				// 出ていない（初め・読み直し・単位を全部消したあと）：決まった場所に出す。その町・ダンジョンの無い世界では出さない。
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
				FVector2D BaseM;
				const bool bPlaced = GetChapterFoeBaseM(Chapter, Foe, BaseM);
				if (!bPlaced && !(Foe.Town.IsEmpty() && Foe.Dungeon.IsEmpty()) && !ChapterFoePlaceWarned.Contains(Foe.Id))
				{
					ChapterFoePlaceWarned.Add(Foe.Id);
					UE_LOG(LogEvsGame, Display, TEXT("章の敵 %s を出しません：%s がこの世界にありません"), *Foe.Id.ToString(), Foe.Dungeon.IsEmpty() ? *Foe.Town : *Foe.Dungeon);
				}
				if (!Type || !bPlaced)
				{
					continue;
				}
				FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(*Type, TypeIndex, 1, FindBehaviorIndex(Type->Behavior));
				Params.Team = EEvsTeam::Enemy;
				EvsGameplay::AddSpells(Params, *Type, Master->Get().Spells);
				const FVector2D AtM = BaseM + Foe.Place;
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
				// 受け方の設定は、ダンジョンのボスと同じに当てる（値を書いていない種類では何も変わらない）。
				if (Type->DamageTakenScale != 1.f)
				{
					Units->SetUnitDamageTakenScale(Unit, Type->DamageTakenScale);
				}
				Units->SetUnitSealTraits(Unit, Type->Unkillable, Type->StatusImmune, Type->ChargeSec, Type->HitMaxHpRatio);
				UE_LOG(LogEvsGame, Display, TEXT("章の敵 %s（%s）を出しました（%.1f, %.1f）"), *Foe.Id.ToString(), *Type->Name, AtM.X, AtM.Y);
				ChapterFoeRuns.Remove(Foe.Id);	// 出し直した敵は、逃げ場の動きを初めから
			}
			float Remaining = 0.f;
			if (Foe.Stopped && (!Units->GetUnitStatus(Unit, EEvsStatusKind::Stop, Remaining) || Remaining < 30.f))
			{
				Units->AddUnitStatus(Unit, EEvsStatusKind::Stop, 600.f, 0.f);	// ノバンのストップ（出ている間ずっと）
			}
			FVector2D RefugeBaseM;
			if (Foe.RefugeBelow > 0.0 && GetChapterFoeBaseM(Chapter, Foe, RefugeBaseM))
			{
				UpdateFoeRefuge(Foe, Unit, RefugeBaseM);
			}
		}
	}
}

void AEvsGameMode::UpdateDungeonBosses()
{
	UWorld* World = GetWorld();
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Progress || !Master || !Units || DungeonBossSpots.Num() == 0)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	auto HasFlag = [Progress](FName Flag) { return Progress->HasFlag(Flag); };
	for (const EvsDungeonBoss::FBossSpot& Spot : DungeonBossSpots)
	{
		const FEvsDungeonBossDef& Boss = Spot.Def;
		int32& Unit = DungeonBossUnits.FindOrAdd(Boss.Id);
		float Hp = 0.f, MaxHp = 0.f;
		bool bAlive = Unit != 0 && Units->GetUnitHealth(Unit, Hp, MaxHp);
		const int32 Form = EvsDungeonBoss::CurrentForm(Boss.Flag, 1 + Boss.NextUnits.Num(), HasFlag);
		const bool bWanted = Form >= 0 && EvsChapter::IsPresent(Master->Get().Chapters, Progress->ChapterId, Progress->ChapterStep, Boss.From, FString(), HasFlag);
		if (bAlive && (!bWanted || DungeonBossForm.FindRef(Boss.Id) != Form))
		{
			Units->DespawnUnit(Unit);	// 進みが戻った（はじめから・読み込み）
			bAlive = false;
			Unit = 0;
		}
		if (!bWanted)
		{
			Unit = 0;
			continue;
		}
		if (bAlive)
		{
			continue;
		}
		// 出していたボスが消えたばかりなら、倒れた知らせ（HandleUnitDied）を 1 秒待つ（章の敵と同じ）。
		if (Unit != 0)
		{
			DungeonBossLost.Add(Unit, TPair<FName, double>(Boss.Id, Now));
			Unit = 0;
		}
		bool bJustLost = false;
		for (TMap<int32, TPair<FName, double>>::TIterator It(DungeonBossLost); It; ++It)
		{
			if (Now - It.Value().Value > 1.0)
			{
				It.RemoveCurrent();
			}
			else
			{
				bJustLost |= It.Value().Key == Boss.Id;
			}
		}
		const double* NextAt = DungeonBossNextAt.Find(Boss.Id);
		if (bJustLost || (NextAt && Now < *NextAt))
		{
			continue;
		}
		int32 TypeIndex = INDEX_NONE;
		const FEvsUnitTypeDef* Type = Master->Get().FindUnitType(Form == 0 ? Boss.Unit : Boss.NextUnits[Form - 1], &TypeIndex);
		if (!Type)
		{
			continue;	// 読み込みの検査で断っているので、ふつうは来ない
		}
		FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(*Type, TypeIndex, 1, FindBehaviorIndex(Type->Behavior));
		Params.Team = EEvsTeam::Enemy;
		EvsGameplay::AddSpells(Params, *Type, Master->Get().Spells);
		Params.Location = FVector(Spot.CenterM.X * 100.0, Spot.CenterM.Y * 100.0, 0.0);
		if (Ground && Ground->HasTerrain())
		{
			Params.Location.Z = Ground->GetGroundZ(Params.Location.X, Params.Location.Y);
		}
		Unit = Units->SpawnUnit(Params);
		if (Unit == 0)
		{
			continue;
		}
		if (Type->DamageTakenScale != 1.f)
		{
			Units->SetUnitDamageTakenScale(Unit, Type->DamageTakenScale);
		}
		Units->SetUnitSealTraits(Unit, Type->Unkillable, Type->StatusImmune, Type->ChargeSec, Type->HitMaxHpRatio);
		DungeonBossForm.Add(Boss.Id, Form);
		DungeonBossNextAt.Remove(Boss.Id);
		UE_LOG(LogEvsGame, Display, TEXT("ダンジョンのボス %s（%s・姿 %d）を出しました（%.1f, %.1f）"), *Boss.Id.ToString(), *Type->Name, Form + 1, Spot.CenterM.X, Spot.CenterM.Y);
	}
}

void AEvsGameMode::UpdateDungeonFoes()
{
	UWorld* World = GetWorld();
	const UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	UEvsUnitSubsystem* Units = World ? World->GetSubsystem<UEvsUnitSubsystem>() : nullptr;
	if (!Progress || !Master || !Units || DungeonFoeSpots.Num() == 0)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
	for (const EvsDungeonFoe::FFoeSpot& Spot : DungeonFoeSpots)
	{
		const FEvsDungeonFoeDef& Foe = Spot.Def;
		int32& Unit = DungeonFoeUnits.FindOrAdd(Foe.Id);
		float Hp = 0.f, MaxHp = 0.f;
		const bool bAlive = Unit != 0 && Units->GetUnitHealth(Unit, Hp, MaxHp);
		if (Progress->HasFlag(EvsDungeonFoe::DownFlag(Foe.Id)))
		{
			if (bAlive)
			{
				Units->DespawnUnit(Unit);
			}
			Unit = 0;
			continue;
		}
		if (bAlive)
		{
			continue;
		}
		// 消えたばかりなら、倒れた知らせ（HandleUnitDied）を 1 秒待つ（ボスと同じ）。
		if (Unit != 0)
		{
			DungeonFoeLost.Add(Unit, TPair<FName, double>(Foe.Id, Now));
			Unit = 0;
		}
		bool bJustLost = false;
		for (TMap<int32, TPair<FName, double>>::TIterator It(DungeonFoeLost); It; ++It)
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
		int32 TypeIndex = INDEX_NONE;
		const FEvsUnitTypeDef* Type = bJustLost ? nullptr : Master->Get().FindUnitType(Foe.Unit, &TypeIndex);
		if (!Type)
		{
			continue;
		}
		FEvsUnitSpawnParams Params = EvsGameplay::MakeSpawnParams(*Type, TypeIndex, 1, FindBehaviorIndex(Type->Behavior));
		Params.Team = EEvsTeam::Enemy;
		Params.UnawareAggroCm = Foe.NoticeM * 100.f;	// 種類の気づく距離（Params.AggroCm）は、目を覚ましたあとに使う
		EvsGameplay::AddSpells(Params, *Type, Master->Get().Spells);
		Params.Location = FVector(Spot.PosM.X * 100.0, Spot.PosM.Y * 100.0, 0.0);
		if (Ground && Ground->HasTerrain())
		{
			Params.Location.Z = Ground->GetGroundZ(Params.Location.X, Params.Location.Y);
		}
		Unit = Units->SpawnUnit(Params);
		if (Unit == 0)
		{
			continue;
		}
		if (Type->DamageTakenScale != 1.f)
		{
			Units->SetUnitDamageTakenScale(Unit, Type->DamageTakenScale);
		}
		Units->SetUnitSealTraits(Unit, Type->Unkillable, Type->StatusImmune, Type->ChargeSec, Type->HitMaxHpRatio);
		UE_LOG(LogEvsGame, Display, TEXT("ダンジョンの強敵 %s（%s）を出しました（%.1f, %.1f）"), *Foe.Id.ToString(), *Type->Name, Spot.PosM.X, Spot.PosM.Y);
	}
}

void AEvsGameMode::HandleDungeonFoeDied(int32 UnitId)
{
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	TPair<FName, double> Lost;
	FName FoeId;
	if (DungeonFoeLost.RemoveAndCopyValue(UnitId, Lost))
	{
		FoeId = Lost.Key;	// 消えたのを先に見つけていた
	}
	else if (const FName* Found = UnitId != 0 ? DungeonFoeUnits.FindKey(UnitId) : nullptr)
	{
		FoeId = *Found;
		DungeonFoeUnits.Add(FoeId, 0);
	}
	if (Progress && !FoeId.IsNone())
	{
		Progress->SetFlag(EvsDungeonFoe::DownFlag(FoeId));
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
	const TArray<FEvsMountainBreakDef> Breaks = Master->Get().MountainBreaks.Breaks.FilterByPredicate([this](const FEvsMountainBreakDef& Def) { return Def.World == TerrainWorldId && Def.HasPlace(); });
	TArray<FEvsMountainRegion> Regions;
	for (const FEvsMountainBreakDef& Def : Breaks)
	{
		FEvsMountainRegion& Region = Regions.AddDefaulted_GetRef();
		Region.Id = Def.Id.ToString();
		for (const FEvsFootingPoint& Point : Def.Polygon)
		{
			Region.PolygonM.Add(FVector2D(Point.X, Point.Y));
		}
	}
	Ground->SetMountainRegions(Regions);

	// 割れる山の部品がレベルに無ければ、見えない壁にならないよう、仮の岩山を出す（DEC-472。部品を置けば出なくなる）。
	EvsStoryWorld::ClearMountainStandIns(GetWorld());
	for (const FEvsMountainBreakDef& Def : Breaks)
	{
		const FString MountainId = Def.Id.ToString();
		if (EvsStoryWorld::HasMountainPart(GetWorld(), MountainId))
		{
			continue;
		}
		TArray<FVector> CornersCm = EvsMountainBreak::StandInRock(Def.Polygon, [Ground](double XM, double YM) { return Ground->GetGroundZ(XM * 100.0, YM * 100.0) * 0.01; });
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

bool AEvsGameMode::IsDungeonBossType(FName UnitType) const
{
	return DungeonBossSpots.ContainsByPredicate([UnitType](const EvsDungeonBoss::FBossSpot& Spot)
	{
		return Spot.Def.Unit == UnitType || Spot.Def.NextUnits.Contains(UnitType);
	});
}

void AEvsGameMode::HandleDungeonBossDied(int32 UnitId)
{
	UEvsProgressSubsystem* Progress = GetGameSubsystem<UEvsProgressSubsystem>(this);
	TPair<FName, double> Lost;
	const bool bLost = DungeonBossLost.RemoveAndCopyValue(UnitId, Lost);	// 消えたのを先に見つけていたボス
	const EvsDungeonBoss::FBossSpot* Spot = DungeonBossSpots.FindByPredicate([&](const EvsDungeonBoss::FBossSpot& S)
	{
		return bLost ? S.Def.Id == Lost.Key : UnitId != 0 && DungeonBossUnits.FindRef(S.Def.Id) == UnitId;
	});
	if (!Spot || !Progress)
	{
		return;
	}
	const FEvsDungeonBossDef& Boss = Spot->Def;
	DungeonBossUnits.Add(Boss.Id, 0);
	const int32 Form = DungeonBossForm.FindRef(Boss.Id) + 1;	// 1 から
	const int32 FormCount = 1 + Boss.NextUnits.Num();
	if (Form < FormCount)
	{
		Progress->SetFlag(EvsDungeonBoss::FormFlag(Boss.Flag, Form));
		DungeonBossNextAt.Add(Boss.Id, GetWorld()->GetTimeSeconds() + EvsDungeonBoss::NextFormDelaySec);
	}
	else
	{
		Progress->SetFlag(Boss.Flag);
		// 倒すまで開かない宝箱（DEC-398）が、その場で開けられるようになる。
		bool bLidMoved = false;
		for (AEvsChest* Chest : Chests)
		{
			if (Chest && Chest->GetOpenFlag() == Boss.Flag)
			{
				Chest->RefreshVisual();
				bLidMoved = true;
			}
		}
		if (UEvsNoticeSubsystem* LidNotice = bLidMoved ? GetGameSubsystem<UEvsNoticeSubsystem>(this) : nullptr)
		{
			LidNotice->Post(TEXT("【仮】奥で、宝箱のふたが動いた"));
		}
	}
	UE_LOG(LogEvsGame, Display, TEXT("ダンジョンのボス %s の姿 %d / %d を倒しました"), *Boss.Id.ToString(), Form, FormCount);
	// 倒すと必ず手に入る品。貴重品は 1 個まで。
	UEvsInventorySubsystem* Inventory = GetGameSubsystem<UEvsInventorySubsystem>(this);
	if (Boss.RewardItem.IsNone() || Form != (Boss.RewardForm == 0 ? FormCount : Boss.RewardForm) || !Inventory || Inventory->GetCount(Boss.RewardItem) > 0 || !Inventory->AddItem(Boss.RewardItem, 1))
	{
		return;
	}
	const UEvsMasterDataSubsystem* Master = GetGameSubsystem<UEvsMasterDataSubsystem>(this);
	const FEvsItemDef* Item = Master ? Master->Get().FindItem(Boss.RewardItem) : nullptr;
	if (UEvsNoticeSubsystem* Notice = GetGameSubsystem<UEvsNoticeSubsystem>(this); Notice && Item)
	{
		Notice->Post(FString::Printf(TEXT("%s を手に入れた"), *Item->Name));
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
	// 塞ぐ山は、章の手順でなく表の印で決まる。その世界に無い橋や川の当て直しに待たされないよう、先に当てる。
	for (const FEvsMountainBreakDef& Break : Master->Get().MountainBreaks.Breaks)
	{
		if (Break.World == TerrainWorldId && Break.HasPlace())
		{
			const FString Change = TEXT("mountainBreak:") + Break.Id.ToString();
			All.Insert(Change, 0);
			if (Progress->HasFlag(Break.Flag))
			{
				Done.Add(Change);
			}
		}
	}
	// 当てた形と違う分だけ当て直す（初めは全部。はじめからで元へ戻す分も）。世界情報がまだ地面の仕組みに登録されていない・その世界に無い
	// 変化は、当てたことにせず、1 秒おきに当て直す。
	const double Now = GetWorld()->GetRealTimeSeconds();
	for (const FString& Change : All)
	{
		const bool bOn = Done.Contains(Change);
		const bool* Applied = AppliedWorldChanges.Find(Change);
		if ((Applied && *Applied == bOn) || (!Applied && Now < WorldChangeRetryAt))
		{
			continue;
		}
		EvsChapter::EWorldChange Kind;
		FString Id;
		if (!EvsChapter::ParseWorldChange(Change, Kind, Id))
		{
			continue;
		}
		bool bFound = false;
		switch (Kind)
		{
		case EvsChapter::EWorldChange::BridgeSpan: bFound = EvsStoryWorld::SetBridgeSpanRemoved(GetWorld(), Id, bOn); break;
		case EvsChapter::EWorldChange::RiverRefill: bFound = EvsStoryWorld::SetRiverRefilled(GetWorld(), Id, bOn); break;
		case EvsChapter::EWorldChange::MountainBreak: bFound = EvsStoryWorld::SetMountainBroken(GetWorld(), Id, bOn); break;
		}
		if (bFound)
		{
			AppliedWorldChanges.Add(Change, bOn);
			UE_LOG(LogEvsGame, Display, TEXT("世界の変化 %s を%s"), *Change, bOn ? TEXT("当てました") : TEXT("元に戻しました"));
		}
		else
		{
			AppliedWorldChanges.Remove(Change);
			WorldChangeRetryAt = Now + 1.0;
		}
	}
}

ACameraActor* AEvsGameMode::EnsureSceneCamera()
{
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
	return SceneCamera;
}

bool AEvsGameMode::BeginRitual(FName TownId)
{
	UWorld* World = GetWorld();
	UEvsScreenFlowSubsystem* Flow = World ? World->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr;
	const EvsTravel::FTownSite* Town = TravelTowns.FindByPredicate([TownId](const EvsTravel::FTownSite& T) { return T.Id == TownId; });
	if (!Flow || !Town || bFlying || bRitual)
	{
		return false;
	}
	if (Flow->GetState().Screen == EEvsScreen::GuildMenu)
	{
		Flow->CloseGuildMenu();
	}
	if (!Flow->OpenFlight())	// 飛ぶ間と同じ画面：操作を受けず、ゲームは止まる
	{
		return false;
	}
	bRitual = true;
	RitualElapsedSec = 0.0;
	if (AEvsPlayerController* PC = Cast<AEvsPlayerController>(World->GetFirstPlayerController()); PC && EnsureSceneCamera())
	{
		const FVector2D PlaceCm = GetLandingM(*Town) * 100.0;
		const UEvsGroundSubsystem* Ground = World->GetSubsystem<UEvsGroundSubsystem>();
		const double GroundCm = Ground && Ground->HasTerrain() ? Ground->GetGroundZ(PlaceCm.X, PlaceCm.Y) : (PC->GetPawn() ? PC->GetPawn()->GetActorLocation().Z : 0.0);
		const FVector Target(PlaceCm, GroundCm + 150.0);
		const FVector Eye = EvsTravel::RitualEyeCm(Target, PC->GetControlRotation().Yaw);
		SceneCamera->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation());
		PC->SetViewTargetWithBlend(SceneCamera, 0.f);
		PC->SetFullTickWhenPaused(true);
	}
	if (UEvsAudioSubsystem* Audio = GetGameSubsystem<UEvsAudioSubsystem>(this))
	{
		Audio->RestartMusic();
	}
	// 儀式の間はゲームを止めるので、止まらない時計で進める。
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float DeltaSec)
	{
		AdvanceRitual(DeltaSec);
		return bRitual;
	}));
	return true;
}

void AEvsGameMode::AdvanceRitual(double DeltaSec)
{
	if (bRitual)
	{
		RitualElapsedSec += FMath::Max(DeltaSec, 0.0);
		if (RitualElapsedSec >= EvsTravel::RitualSec)
		{
			EndRitual();
		}
	}
}

void AEvsGameMode::EndRitual()
{
	if (!bRitual)
	{
		return;
	}
	bRitual = false;
	if (UEvsScreenFlowSubsystem* Flow = GetWorld() ? GetWorld()->GetSubsystem<UEvsScreenFlowSubsystem>() : nullptr)
	{
		Flow->CloseFlight();
	}
	if (AEvsPlayerController* PC = GetWorld() ? Cast<AEvsPlayerController>(GetWorld()->GetFirstPlayerController()) : nullptr)
	{
		PC->SetFullTickWhenPaused(false);
		if (PC->GetPawn())
		{
			PC->SetViewTargetWithBlend(PC->GetPawn(), EvsSceneCamera::BlendSec, VTBlend_Cubic);
		}
	}
}

FVector AEvsGameMode::PickSceneEyeCm(const FVector& Target) const
{
	const UWorld* World = GetWorld();
	return EvsSceneCamera::PickEyeCm(Target, [World, &Target](const FVector& Eye)
	{
		// 動かない物だけを見る（主人公・話せる人・仲間は数えない）。見る地点を含む物は、見せたい物そのものなので数えない。
		TArray<FHitResult> Hits;
		World->LineTraceMultiByObjectType(Hits, Target, Eye, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(EvsSceneEye), false));
		return Hits.ContainsByPredicate([](const FHitResult& Hit) { return !Hit.bStartPenetrating; });
	});
}

void AEvsGameMode::UpdateSceneCamera()
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* HeroPawn = PC ? PC->GetPawn() : nullptr;
	if (!PC || !HeroPawn)
	{
		return;
	}
	if (bRitual)
	{
		return;	// 記録の儀式が、町の広場を見せている
	}
	if (CinematicPlayer && Dialogue.IsOpen())
	{
		return;	// 台詞の目印で止まった映像の絵を見せている
	}
	if (SceneWindow.Num() > 0)
	{
		return;	// 章の映像のあとに出す台詞が待っている。その行のカメラを、先に捨てない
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
	if (!EnsureSceneCamera())
	{
		return;
	}
	// 地点を、南東の斜め上から見下ろす【仮】。物で隠れるときは真上寄りに上げる。地面の高さは歩く面の表から。
	const UEvsGroundSubsystem* Ground = GetWorld()->GetSubsystem<UEvsGroundSubsystem>();
	const double GroundCm = Ground && Ground->HasTerrain() ? Ground->GetGroundZ(TargetM.X * 100.0, TargetM.Y * 100.0) : HeroPawn->GetActorLocation().Z;
	const FVector Target(TargetM.X * 100.0, TargetM.Y * 100.0, GroundCm + 150.0);
	const FVector Eye = PickSceneEyeCm(Target);
	SceneCamera->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation());
	PC->SetViewTargetWithBlend(SceneCamera, EvsSceneCamera::BlendSec, VTBlend_Cubic);
	bSceneCameraAway = true;
}

void AEvsGameMode::UpdateSceneMark()
{
	// 場面の窓（相手のいない窓）が開いていて、いまの行までの mark が "on" の間だけ、地面に閉じた光る線を描く（DEC-324）。
	const bool bOpen = Dialogue.IsOpen() && DialogueTalker.IsNone() && SceneMarkLines.Num() > 0;
	const bool bWant = bOpen && EvsChapter::SceneMarkAt(SceneMarkLines, Dialogue.Line);
	if (!Dialogue.IsOpen() && SceneWindow.Num() == 0)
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
