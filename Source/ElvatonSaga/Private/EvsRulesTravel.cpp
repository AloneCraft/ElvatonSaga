// ゲームの決まり（世界に触れない計算。宣言は EvsGameRules.h）：場所の種類・帰還の品・移動の魔法。
#include "EvsGameRules.h"
#include "Misc/ConfigCacheIni.h"
#include "Algo/StableSort.h"
#include "JsonObjectConverter.h"
#include "InputCoreTypes.h"

// ---------------- EvsTravel（場所の種類と、帰還の品・魔法。DEC-229 の (4)） ----------------

bool EvsTravel::IsInsideTown(const FVector2D& PosM, const TArray<FTownCircle>& Towns)
{
	for (const FTownCircle& Town : Towns)
	{
		if (Town.RadiusM > 0.0 && FVector2D::DistSquared(PosM, Town.Center) <= FMath::Square(Town.RadiusM))
		{
			return true;
		}
	}
	return false;
}

EEvsPlaceKind EvsTravel::KindAt(const FPlaceFacts& Facts)
{
	if (Facts.bOnSea)
	{
		return EEvsPlaceKind::Sea;
	}
	if (Facts.bInDungeon)
	{
		return EEvsPlaceKind::Dungeon;
	}
	return Facts.bInsideTown ? EEvsPlaceKind::Town : EEvsPlaceKind::Overworld;
}

const TCHAR* EvsTravel::KindName(EEvsPlaceKind Kind)
{
	switch (Kind)
	{
	case EEvsPlaceKind::Overworld: return TEXT("地上");
	case EEvsPlaceKind::Dungeon: return TEXT("ダンジョン");
	case EEvsPlaceKind::Sea: return TEXT("海の上");
	case EEvsPlaceKind::Town: return TEXT("町");
	}
	return TEXT("");
}

EEvsTravelTool EvsTravel::ToolOfItem(FName ItemId)
{
	if (ItemId == FName(TEXT("tool_kaze_no_fue")))
	{
		return EEvsTravelTool::WindFlute;
	}
	if (ItemId == FName(TEXT("tool_inori_no_wa")))
	{
		return EEvsTravelTool::PrayerRing;
	}
	return EEvsTravelTool::None;
}

bool EvsTravel::CanUse(EEvsTravelTool Tool, EEvsPlaceKind Kind, FString& OutError)
{
	const bool bGroundOrTown = Kind == EEvsPlaceKind::Overworld || Kind == EEvsPlaceKind::Town;
	switch (Tool)
	{
	case EEvsTravelTool::WindFlute:
		if (!bGroundOrTown)
		{
			OutError = TEXT("笛が湿っている");	// 説明書の「水に弱い」。地上と町以外では吹けない
			return false;
		}
		return true;
	case EEvsTravelTool::Fly:
		if (!bGroundOrTown)
		{
			OutError = FString::Printf(TEXT("%sでは フライを 使えない"), KindName(Kind));
			return false;
		}
		return true;
	case EEvsTravelTool::PrayerRing:
	case EEvsTravelTool::Step:
		if (Kind != EEvsPlaceKind::Dungeon)
		{
			OutError = FString::Printf(TEXT("%sでは %sを 使えない（ダンジョンの中だけ）"), KindName(Kind), Tool == EEvsTravelTool::PrayerRing ? TEXT("いのりのわ") : TEXT("ステップ"));
			return false;
		}
		return true;
	case EEvsTravelTool::None:
		break;
	}
	OutError = TEXT("帰還の品でも魔法でもありません");
	return false;
}

bool EvsTravel::TryUseItem(FEvsInventoryState& Inventory, FName ItemId, EEvsPlaceKind Kind, bool bHasDungeonEntrance, FString& OutMessage)
{
	const EEvsTravelTool Tool = ToolOfItem(ItemId);
	if (!CanUse(Tool, Kind, OutMessage))
	{
		return false;
	}
	if (Tool == EEvsTravelTool::PrayerRing && !bHasDungeonEntrance)
	{
		OutMessage = TEXT("入ってきた入口が分からないので、いのりのわを 使えない");
		return false;
	}
	if (EvsInventory::GetCount(Inventory, ItemId) <= 0 || !EvsInventory::Remove(Inventory, ItemId, 1))
	{
		OutMessage = TEXT("その品物を 持っていない");
		return false;
	}
	OutMessage = Tool == EEvsTravelTool::WindFlute ? TEXT("かぜのふえを 吹いた（笛は砕けた）") : TEXT("いのりのわを 使った（入った入口の外へ出る）");
	return true;
}

int32 EvsTravel::FindTownAt(const FVector2D& PosM, const TArray<FTownSite>& Towns)
{
	int32 Best = INDEX_NONE;
	double BestDistSq = 0.0;
	for (int32 Index = 0; Index < Towns.Num(); ++Index)
	{
		const FTownSite& Town = Towns[Index];
		const double DistSq = FVector2D::DistSquared(PosM, Town.Center);
		if (Town.RadiusM > 0.0 && DistSq <= FMath::Square(Town.RadiusM) && (Best == INDEX_NONE || DistSq < BestDistSq))
		{
			Best = Index;
			BestDistSq = DistSq;
		}
	}
	return Best;
}

namespace
{
	const TCHAR* const EvsTravelFlutePrefix = TEXT("town.flute.");
	const TCHAR* const EvsTravelFlyPrefix = TEXT("town.fly.");

	FName EvsTravelFlagName(const TCHAR* Prefix, FName TownId)
	{
		return FName(*(FString(Prefix) + TownId.ToString()));
	}

	// 接頭辞のついた印すべてから、町の ID を取り出す（印の並びのまま）。
	TArray<FName> EvsTravelTownsFromFlags(const TArray<FName>& Flags, const TCHAR* Prefix)
	{
		const FString Head(Prefix);
		TArray<FName> Out;
		for (const FName Flag : Flags)
		{
			const FString Text = Flag.ToString();
			if (Text.StartsWith(Head))
			{
				Out.Add(FName(*Text.RightChop(Head.Len())));
			}
		}
		return Out;
	}

	void EvsTravelRemoveFlags(TArray<FName>& Flags, const TCHAR* Prefix)
	{
		const FString Head(Prefix);
		Flags.RemoveAll([&Head](const FName& Flag) { return Flag.ToString().StartsWith(Head); });
	}
}

FName EvsTravel::TownOfVault(FName Explicit, const FVector2D& PosM, const TArray<FTownSite>& Towns)
{
	if (!Explicit.IsNone() && Towns.ContainsByPredicate([Explicit](const FTownSite& T) { return T.Id == Explicit; }))
	{
		return Explicit;
	}
	const int32 Index = FindTownAt(PosM, Towns);
	return Towns.IsValidIndex(Index) ? Towns[Index].Id : NAME_None;
}

FName EvsTravel::FluteTown(const TArray<FName>& Flags)
{
	const TArray<FName> Found = EvsTravelTownsFromFlags(Flags, EvsTravelFlutePrefix);
	return Found.Num() > 0 ? Found[0] : NAME_None;
}

void EvsTravel::RecordFlute(TArray<FName>& Flags, FName TownId)
{
	if (TownId.IsNone())
	{
		return;
	}
	EvsTravelRemoveFlags(Flags, EvsTravelFlutePrefix);	// 記録は 1 か所：上書き
	Flags.AddUnique(EvsTravelFlagName(EvsTravelFlutePrefix, TownId));
}

TArray<FName> EvsTravel::FlyTowns(const TArray<FName>& Flags)
{
	TArray<FName> Out = EvsTravelTownsFromFlags(Flags, EvsTravelFlyPrefix);
	Out.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	return Out;
}

EvsTravel::ERegisterFly EvsTravel::RegisterFly(TArray<FName>& Flags, FName TownId)
{
	if (TownId.IsNone())
	{
		return ERegisterFly::NoTown;
	}
	const TArray<FName> Have = FlyTowns(Flags);
	if (Have.Contains(TownId))
	{
		return ERegisterFly::AlreadyRegistered;
	}
	if (Have.Num() >= MaxFlyTowns)
	{
		return ERegisterFly::Full;
	}
	Flags.AddUnique(EvsTravelFlagName(EvsTravelFlyPrefix, TownId));
	return ERegisterFly::Added;
}

bool EvsTravel::ReplaceFly(TArray<FName>& Flags, FName OldTown, FName NewTown)
{
	const TArray<FName> Have = FlyTowns(Flags);
	if (OldTown.IsNone() || NewTown.IsNone() || !Have.Contains(OldTown) || Have.Contains(NewTown))
	{
		return false;
	}
	Flags.Remove(EvsTravelFlagName(EvsTravelFlyPrefix, OldTown));
	Flags.AddUnique(EvsTravelFlagName(EvsTravelFlyPrefix, NewTown));
	return true;
}

EvsTravel::FFlightPlan EvsTravel::MakeFlightPlan(const FVector& StartCm, const FVector& EndCm, TFunctionRef<double(double, double)> GroundZ)
{
	FFlightPlan Plan;
	Plan.StartCm = StartCm;
	Plan.EndCm = EndCm;
	const double HorizontalCm = FVector2D::Distance(FVector2D(StartCm.X, StartCm.Y), FVector2D(EndCm.X, EndCm.Y));
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(HorizontalCm / FlightSampleStepCm), 1, 4000);
	double HighestGround = FMath::Max(GroundZ(StartCm.X, StartCm.Y), GroundZ(EndCm.X, EndCm.Y));
	for (int32 Step = 0; Step <= Steps; ++Step)
	{
		const double Alpha = static_cast<double>(Step) / static_cast<double>(Steps);
		HighestGround = FMath::Max(HighestGround, GroundZ(FMath::Lerp(StartCm.X, EndCm.X, Alpha), FMath::Lerp(StartCm.Y, EndCm.Y, Alpha)));
	}
	Plan.CruiseZCm = FMath::Max(FMath::Max3(HighestGround, StartCm.Z, EndCm.Z) + FlightClearanceCm, FMath::Max(StartCm.Z, EndCm.Z) + FlightMinApexCm);
	Plan.CruiseSec = FlightSec;
	return Plan;
}

FVector2D EvsTravel::FindLandingSpotM(const FVector2D& CenterM, double MaxRadiusM, TFunctionRef<bool(const FVector2D&)> IsFree, bool& bOutFound)
{
	bOutFound = true;
	if (IsFree(CenterM))
	{
		return CenterM;
	}
	for (double RadiusM = LandingStepM; RadiusM <= MaxRadiusM + KINDA_SMALL_NUMBER; RadiusM += LandingStepM)
	{
		// 円の上を、弧の長さがおよそ LandingStepM になる数に分ける（少なくとも 8 方向）。北（+X）から順に回る。
		const int32 Count = FMath::Max(8, FMath::CeilToInt32(2.0 * UE_DOUBLE_PI * RadiusM / LandingStepM));
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * static_cast<double>(Index) / static_cast<double>(Count);
			const FVector2D P = CenterM + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * RadiusM;
			if (IsFree(P))
			{
				return P;
			}
		}
	}
	bOutFound = false;
	return CenterM;
}

FVector EvsTravel::FlightPosition(const FFlightPlan& Plan, double ElapsedSec)
{
	if (Plan.TotalSec() <= 0.0)
	{
		return Plan.EndCm;
	}
	const double Alpha = FMath::Clamp(ElapsedSec / Plan.TotalSec(), 0.0, 1.0);
	// 進んだ割合：始めは止まっていて、ゆっくり加速し、中ほど（頂点）で最高速になり、ゆっくり減って、着くとき止まる。
	// 速さの形は 1 - cos(2πAlpha)。割合 = Alpha - sin(2πAlpha) / 2π。
	const double Progress = Alpha - FMath::Sin(2.0 * UE_DOUBLE_PI * Alpha) / (2.0 * UE_DOUBLE_PI);
	// 高さは、始めと終わりを結ぶ直線から、頂点（Progress = 0.5）まで放物線で持ち上げる。割合で決めるので、上がり始めと降り終わりは速さ 0。
	const double BaseZ = FMath::Lerp(Plan.StartCm.Z, Plan.EndCm.Z, Progress);
	const double MidZ = (Plan.StartCm.Z + Plan.EndCm.Z) * 0.5;
	const double ArcZ = 4.0 * (Plan.CruiseZCm - MidZ) * Progress * (1.0 - Progress);
	return FVector(FMath::Lerp(Plan.StartCm.X, Plan.EndCm.X, Progress), FMath::Lerp(Plan.StartCm.Y, Plan.EndCm.Y, Progress), BaseZ + ArcZ);
}

FName EvsTravel::LearnFlagFor(FName GrantsTravel)
{
	return GrantsTravel == FName(TEXT("Fly")) ? FName(TEXT("magic.fly"))
		: GrantsTravel == FName(TEXT("Step")) ? FName(TEXT("magic.step"))
		: GrantsTravel == FName(TEXT("Through")) ? FName(TEXT("magic.through")) : NAME_None;
}

bool EvsTravel::FlyLearned(const TArray<FName>& Flags)
{
	return Flags.Contains(FName(TEXT("magic.fly")));
}

void EvsTravel::LearnFly(TArray<FName>& Flags)
{
	Flags.AddUnique(FName(TEXT("magic.fly")));
}

bool EvsTravel::CanCastFly(const FEvsPartyMember& Caster, bool bLearned, const FEvsSpellDef& Spell, float CurrentMp, EEvsPlaceKind Kind, FString& OutError)
{
	if (Spell.Travel != FName(TEXT("Fly")))
	{
		OutError = TEXT("フライではありません");
		return false;
	}
	if (Caster.State != EEvsMemberState::Active)
	{
		OutError = FString::Printf(TEXT("%s は いま 魔法を 唱えられない"), *Caster.Name);
		return false;
	}
	if (!bLearned)
	{
		OutError = TEXT("フライを まだ 手に入れていない（フライのまきものを拾うと、全員が唱えられる）");
		return false;
	}
	if (!CanUse(EEvsTravelTool::Fly, Kind, OutError))
	{
		return false;
	}
	if (CurrentMp < Spell.MpCost)
	{
		OutError = FString::Printf(TEXT("MP が足りない（フライは %d 要る）"), FMath::CeilToInt(Spell.MpCost));
		return false;
	}
	return true;
}

int32 EvsTravel::FindDungeonAt(const FVector2D& PosM, const TArray<FDungeonSite>& Dungeons)
{
	int32 Best = INDEX_NONE;
	double BestDistSq = 0.0;
	for (int32 Index = 0; Index < Dungeons.Num(); ++Index)
	{
		const FDungeonSite& Site = Dungeons[Index];
		const double DistSq = FVector2D::DistSquared(PosM, Site.Center);
		const bool bRect = Site.HalfSizeM.X > 0.0 && Site.HalfSizeM.Y > 0.0;
		const bool bInside = bRect
			? FMath::Abs(PosM.X - Site.Center.X) <= Site.HalfSizeM.X && FMath::Abs(PosM.Y - Site.Center.Y) <= Site.HalfSizeM.Y
			: Site.RadiusM > 0.0 && DistSq <= FMath::Square(Site.RadiusM);
		if (bInside && (Best == INDEX_NONE || DistSq < BestDistSq))
		{
			Best = Index;
			BestDistSq = DistSq;
		}
	}
	return Best;
}

int32 EvsTravel::FindMouthEntered(const FVector2D& PrevM, const FVector2D& NowM, const TArray<FDungeonSite>& Dungeons)
{
	if (FVector2D::Distance(PrevM, NowM) > MouthMaxStepM)
	{
		return INDEX_NONE;
	}
	return Dungeons.IndexOfByPredicate([&PrevM, &NowM](const FDungeonSite& Site)
	{
		return Site.bHasExitTo && Site.bEnterFromExit
			&& FVector2D::Distance(PrevM, Site.ExitToM) > MouthRadiusM && FVector2D::Distance(NowM, Site.ExitToM) <= MouthRadiusM;
	});
}

namespace
{
	const TCHAR* const EvsTravelEntrancePrefix = TEXT("dungeon.entrance.");
}

bool EvsTravel::EntranceOf(const TArray<FName>& Flags, FVector2D& OutPosCm)
{
	const FString Head(EvsTravelEntrancePrefix);
	for (const FName Flag : Flags)
	{
		const FString Text = Flag.ToString();
		FString XText;
		FString YText;
		if (Text.StartsWith(Head) && Text.RightChop(Head.Len()).Split(TEXT("."), &XText, &YText) && XText.IsNumeric() && YText.IsNumeric())
		{
			OutPosCm = FVector2D(FCString::Atod(*XText), FCString::Atod(*YText));
			return true;
		}
	}
	return false;
}

void EvsTravel::RememberEntrance(TArray<FName>& Flags, const FVector2D& PosCm)
{
	ForgetEntrance(Flags);	// 入口は 1 つ：置き換え
	Flags.AddUnique(FName(*FString::Printf(TEXT("%s%d.%d"), EvsTravelEntrancePrefix, FMath::RoundToInt(PosCm.X), FMath::RoundToInt(PosCm.Y))));
}

bool EvsTravel::ForgetEntrance(TArray<FName>& Flags)
{
	const FString Head(EvsTravelEntrancePrefix);
	return Flags.RemoveAll([&Head](const FName& Flag) { return Flag.ToString().StartsWith(Head); }) > 0;
}

bool EvsTravel::FEntranceWatch::Observe(bool bInDungeon, const FVector2D& PosCm, TArray<FName>& Flags)
{
	if (!bInDungeon)
	{
		bHasOutside = true;
		LastOutsideCm = PosCm;
		bWasInside = false;
		return ForgetEntrance(Flags);
	}
	if (bWasInside)
	{
		return false;
	}
	bWasInside = true;
	if (!bHasOutside)
	{
		return false;	// 外の位置を知らない（最初から中）。保存から戻した印があれば、そのまま使う
	}
	RememberEntrance(Flags, LastOutsideCm);
	return true;
}

bool EvsTravel::StepLearned(const TArray<FName>& Flags)
{
	return Flags.Contains(FName(TEXT("magic.step")));
}

void EvsTravel::LearnStep(TArray<FName>& Flags)
{
	Flags.AddUnique(FName(TEXT("magic.step")));
}

bool EvsTravel::CanCastStep(const FEvsPartyMember& Caster, bool bLearned, const FEvsSpellDef& Spell, float CurrentMp, EEvsPlaceKind Kind, bool bHasDungeonEntrance, FString& OutError)
{
	if (Spell.Travel != FName(TEXT("Step")))
	{
		OutError = TEXT("ステップではありません");
		return false;
	}
	if (Caster.State != EEvsMemberState::Active)
	{
		OutError = FString::Printf(TEXT("%s は いま 魔法を 唱えられない"), *Caster.Name);
		return false;
	}
	if (!bLearned)
	{
		OutError = TEXT("ステップを まだ 覚えていない");
		return false;
	}
	if (!CanUse(EEvsTravelTool::Step, Kind, OutError))
	{
		return false;
	}
	if (!bHasDungeonEntrance)
	{
		OutError = TEXT("入ってきた入口が分からないので、ステップを 使えない");
		return false;
	}
	if (CurrentMp < Spell.MpCost)
	{
		OutError = FString::Printf(TEXT("MP が足りない（ステップは %d 要る）"), FMath::CeilToInt(Spell.MpCost));
		return false;
	}
	return true;
}

bool EvsTravel::ThroughLearned(const TArray<FName>& Flags)
{
	return Flags.Contains(FName(TEXT("magic.through")));
}

void EvsTravel::LearnThrough(TArray<FName>& Flags)
{
	Flags.AddUnique(FName(TEXT("magic.through")));
}

FString EvsTravel::RitualNotice(bool bFly, const FString& TownName, const FString& Replaced)
{
	if (bFly)
	{
		return (Replaced.IsEmpty() ? FString() : FString::Printf(TEXT("「%s」を 消して、"), *Replaced)) + FString::Printf(TEXT("「%s」を フライの 行き先に 刻んだ"), *TownName);
	}
	return FString::Printf(TEXT("「%s」を 笛に 刻んだ"), *TownName) + (Replaced.IsEmpty() ? FString() : FString::Printf(TEXT("（前の記録「%s」は消えた）"), *Replaced));
}

FVector EvsTravel::RitualEyeCm(const FVector& TargetCm, double YawDeg)
{
	return TargetCm - FRotator(EvsCamera::FlightPitch, YawDeg, 0.0).Vector() * EvsCamera::FlightArmCm;
}

bool EvsTravel::CanCastThrough(const FEvsPartyMember& Caster, bool bLearned, const FEvsSpellDef& Spell, float CurrentMp, FString& OutError)
{
	if (Spell.Travel != FName(TEXT("Through")))
	{
		OutError = TEXT("スルーではありません");
		return false;
	}
	if (Caster.State != EEvsMemberState::Active)
	{
		OutError = FString::Printf(TEXT("%s は いま 魔法を 唱えられない"), *Caster.Name);
		return false;
	}
	if (!bLearned)
	{
		OutError = TEXT("スルーを まだ 覚えていない（スルーのまきものを拾うと、全員が唱えられる）");
		return false;
	}
	if (CurrentMp < Spell.MpCost)
	{
		OutError = FString::Printf(TEXT("MP が足りない（スルーは %d 要る）"), FMath::CeilToInt(Spell.MpCost));
		return false;
	}
	return true;
}
