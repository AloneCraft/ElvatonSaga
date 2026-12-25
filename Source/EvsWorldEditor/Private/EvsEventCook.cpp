#include "EvsEventCook.h"
#include "EvsChapters.h"
#include "EvsEvents.h"
#include "EvsGameSubsystems.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Misc/PackageName.h"
#include "UObject/ICookInfo.h"
#include "UObject/SoftObjectPath.h"

DEFINE_LOG_CATEGORY_STATIC(LogEvsEventCook, Log, All);

namespace EvsEventCookImpl
{
	FDelegateHandle GCookHandle;

	// 塊の中の映像の場所を、入れ子の中まで集める。
	void EvsCookCollect(const TArray<FEvsEventCommand>& Block, TSet<FString>& OutObjectPaths)
	{
		for (const FEvsEventCommand& Command : Block)
		{
			if (Command.Kind == EEvsEventCommand::PlayCinematic)
			{
				OutObjectPaths.Add(EvsEvent::CinematicObjectPath(Command.Name.ToString()));
			}
			EvsCookCollect(Command.Cases, OutObjectPaths);
			EvsCookCollect(Command.Then, OutObjectPaths);
			EvsCookCollect(Command.Else, OutObjectPaths);
		}
	}

	void EvsCookOnModify(UE::Cook::ICookInfo&, TArray<UE::Cook::FPackageCookRule>& InOutRules)
	{
		const EvsEventCook::FCinematicList List = EvsEventCook::MakeList(UEvsMasterDataSubsystem::GetGameDataDirectory(),
			[](const FString& ObjectPath) { return EvsEventCook::IsSequenceAsset(ObjectPath); });
		for (const FString& Package : List.Packages)
		{
			UE::Cook::FPackageCookRule& Rule = InOutRules.AddDefaulted_GetRef();
			Rule.PackageName = FName(*Package);
			Rule.InstigatorName = FName(TEXT("EvsEventCook"));
			Rule.CookRule = UE::Cook::EPackageCookRule::AddToCook;
			UE_LOG(LogEvsEventCook, Display, TEXT("台本か章が指す映像を配布物へ入れます：%s"), *Package);
		}
		// まだ無い映像は、遊びでは飛ばして進む。書き出しも止めない。
		for (const FString& ObjectPath : List.Missing)
		{
			UE_LOG(LogEvsEventCook, Display, TEXT("台本か章が指す映像がまだありません（配布物には入りません）：%s"), *ObjectPath);
		}
		for (const FString& Message : List.Errors)
		{
			UE_LOG(LogEvsEventCook, Warning, TEXT("GameData の誤り（この台本の映像は配布物に入りません）：%s"), *Message);
		}
		UE_LOG(LogEvsEventCook, Display, TEXT("配布物へ入れる映像：%d 本（まだ無い物 %d）"), List.Packages.Num(), List.Missing.Num());
	}
}

EvsEventCook::FCinematicList EvsEventCook::MakeList(const FString& GameDataDir, TFunctionRef<bool(const FString& ObjectPath)> IsSequence)
{
	FCinematicList Out;
	FEvsMasterData Data;
	Data.LoadFrom(GameDataDir, Out.Errors);	// ゲームの読み込みと同じ。読めなければ誤りだけが残り、イベントは空
	for (const FEvsEventError& Error : Data.EventErrors)
	{
		Out.Errors.Add(FString::Printf(TEXT("%s の %d 行目：%s"), *Error.File, Error.Line, *Error.Message));
	}
	TSet<FString> ObjectPaths;
	for (const FEvsEventDef& Event : Data.Events)
	{
		EvsEventCookImpl::EvsCookCollect(Event.Do, ObjectPaths);
	}
	for (const FString& Name : EvsChapter::CollectCinematics(Data.Chapters))
	{
		ObjectPaths.Add(EvsEvent::CinematicObjectPath(Name));
	}
	for (const FString& ObjectPath : ObjectPaths)
	{
		if (IsSequence(ObjectPath))
		{
			Out.Packages.AddUnique(FPackageName::ObjectPathToPackageName(ObjectPath));
		}
		else
		{
			Out.Missing.Add(ObjectPath);
		}
	}
	Out.Packages.Sort();
	Out.Missing.Sort();
	return Out;
}

bool EvsEventCook::IsSequenceAsset(const FString& ObjectPath)
{
	const IAssetRegistry* Registry = IAssetRegistry::Get();
	if (!Registry || !FPackageName::IsValidObjectPath(ObjectPath))
	{
		return false;
	}
	const FAssetData Asset = Registry->GetAssetByObjectPath(FSoftObjectPath(ObjectPath), true);	// ディスクにある物だけ
	return Asset.IsValid() && (Asset.IsRedirector() || Asset.AssetClassPath == FTopLevelAssetPath(TEXT("/Script/LevelSequence"), TEXT("LevelSequence")));
}

void EvsEventCook::Start()
{
	if (!EvsEventCookImpl::GCookHandle.IsValid())
	{
		EvsEventCookImpl::GCookHandle = UE::Cook::FDelegates::ModifyCook.AddStatic(&EvsEventCookImpl::EvsCookOnModify);
	}
}

void EvsEventCook::Stop()
{
	UE::Cook::FDelegates::ModifyCook.Remove(EvsEventCookImpl::GCookHandle);
	EvsEventCookImpl::GCookHandle.Reset();
}
