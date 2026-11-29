#include "EvsPassagePie.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "NavigationSystem.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"

DEFINE_LOG_CATEGORY_STATIC(LogEvsPassagePie, Log, All);

namespace EvsPassagePieImpl
{
	struct FSession
	{
		FEvsWorldDoc Doc;
		FEvsPassageSettings Settings;
		EvsPassagePie::FOnDone OnDone;
		FEvsPassageRun Run;
		FTSTicker::FDelegateHandle Ticker;
		FDelegateHandle EndPie;
		TWeakObjectPtr<UInstancedStaticMeshComponent> People;
		double WaitBegin = 0.0;
		bool bBegun = false;
		bool bDone = false;
	};

	TUniquePtr<FSession> GSession;
	int32 GMaxShown = 0;
	bool GViewPlaced = false;

	void Close(const FEvsPassageReport& Report, bool bEndPie)
	{
		if (!GSession.IsValid() || GSession->bDone)
		{
			return;
		}
		GSession->bDone = true;
		FEditorDelegates::EndPIE.Remove(GSession->EndPie);
		FTSTicker::GetCoreTicker().RemoveTicker(GSession->Ticker);
		const EvsPassagePie::FOnDone OnDone = MoveTemp(GSession->OnDone);
		const FEvsPassageReport Copy = Report;
		// 片付けは次のフレームに回す（ここは GSession の Ticker の中から呼ばれることがある）。
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { GSession.Reset(); return false; }));
		if (bEndPie && GEditor && GEditor->PlayWorld)
		{
			GEditor->RequestEndPlayMap();
		}
		UE_LOG(LogEvsPassagePie, Display, TEXT("%s"), *Copy.Summary());
		if (OnDone)
		{
			OnDone(Copy);
		}
	}

	void Fail(const FString& Why)
	{
		FEvsPassageReport Report;
		Report.Error = Why;
		Close(Report, true);
	}

	// 人を描く部品を、PIE の世界に置く（当たり・ナビへの影響なし）。
	UInstancedStaticMeshComponent* SpawnPeople(UWorld* World)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		AActor* Holder = World->SpawnActor<AActor>();
		if (!Mesh || !Holder)
		{
			return nullptr;
		}
		UInstancedStaticMeshComponent* Ism = NewObject<UInstancedStaticMeshComponent>(Holder, TEXT("EvsPassagePeople"));
		Ism->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Ism->SetCanEverAffectNavigation(false);
		Ism->SetStaticMesh(Mesh);
		Ism->SetMobility(EComponentMobility::Movable);
		Ism->CastShadow = false;
		Holder->SetRootComponent(Ism);
		Ism->RegisterComponent();
		return Ism;
	}

	void UpdatePeople(UInstancedStaticMeshComponent* Ism, const TArray<FEvsWalkerState>& Walkers)
	{
		TArray<FTransform> Transforms;
		Transforms.Reserve(Walkers.Num());
		for (const FEvsWalkerState& W : Walkers)
		{
			// 円柱の元の形は直径 1m・高さ 1m で、真ん中が原点。足もとを人の位置へ合わせる。
			Transforms.Add(FTransform(FRotator::ZeroRotator, W.Location + FVector(0.0, 0.0, 90.0), FVector(0.8, 0.8, 1.8)));
		}
		if (Ism->GetInstanceCount() != Transforms.Num())
		{
			Ism->ClearInstances();
			Ism->AddInstances(Transforms, false, true);
		}
		else
		{
			Ism->BatchUpdateInstancesTransforms(0, Transforms, true, true);
		}
		GMaxShown = FMath::Max(GMaxShown, Ism->GetInstanceCount());
	}

	bool Tick(float DeltaSec)
	{
		if (!GSession.IsValid() || GSession->bDone)
		{
			return false;
		}
		FSession& S = *GSession;
		UWorld* World = GEditor ? GEditor->PlayWorld.Get() : nullptr;
		const double Waited = FPlatformTime::Seconds() - S.WaitBegin;
		if (!S.bBegun)
		{
			if (!World)
			{
				if (Waited > 120.0)
				{
					Fail(TEXT("PIE が 120 秒たっても始まりません"));
					return false;
				}
				return true;
			}
			UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
			if (!Nav || Nav->IsNavigationBuildInProgress())
			{
				if (Waited > 300.0)
				{
					Fail(TEXT("PIE の世界のナビメッシュの組み立てが 300 秒で終わりません"));
					return false;
				}
				return true;	// 組み立ての終わりを待つ
			}
			if (!S.Run.Begin(World, S.Doc, S.Settings))
			{
				Close(S.Run.Finish(), true);
				return false;
			}
			S.People = SpawnPeople(World);
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				if (APawn* Pawn = PC->GetPawn())
				{
					Pawn->SetActorLocation(S.Run.GetStartCenterCm() + FVector(0.0, 0.0, 6000.0), false, nullptr, ETeleportType::TeleportPhysics);
					PC->SetControlRotation(FRotator(-70.0, 0.0, 0.0));
					GViewPlaced = true;
				}
			}
			S.bBegun = true;
			UE_LOG(LogEvsPassagePie, Display, TEXT("通行検査を PIE で始めました（%d 人。ナビの組み立てを %.1f 秒待った）"), S.Run.GetWalkers().Num(), Waited);
			return true;
		}
		if (!World)
		{
			Close(S.Run.Abort(TEXT("PIE の世界が無くなりました")), false);
			return false;
		}
		S.Run.AddFrameMs(DeltaSec * 1000.0);
		const bool bRunning = S.Run.Tick(DeltaSec);
		if (UInstancedStaticMeshComponent* Ism = S.People.Get())
		{
			UpdatePeople(Ism, S.Run.GetWalkers());
		}
		if (!bRunning)
		{
			Close(S.Run.Finish(), true);
			return false;
		}
		return true;
	}
}

bool EvsPassagePie::Start(const FEvsWorldDoc& Doc, const FEvsPassageSettings& Settings, FOnDone OnDone, FString& OutError)
{
	using namespace EvsPassagePieImpl;
	if (!GEditor)
	{
		OutError = TEXT("エディターがありません");
		return false;
	}
	if (GSession.IsValid() || GEditor->PlayWorld || GEditor->IsPlaySessionInProgress())
	{
		OutError = TEXT("PIE か通行検査が、もう動いています。止めてから押してください");
		return false;
	}
	GMaxShown = 0;
	GViewPlaced = false;
	GSession = MakeUnique<FSession>();
	GSession->Doc = Doc;
	GSession->Settings = Settings;
	GSession->OnDone = MoveTemp(OnDone);
	GSession->WaitBegin = FPlatformTime::Seconds();
	GSession->Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&EvsPassagePieImpl::Tick));
	GSession->EndPie = FEditorDelegates::EndPIE.AddLambda([](bool)
	{
		if (GSession.IsValid() && !GSession->bDone)
		{
			Close(GSession->bBegun ? GSession->Run.Abort(TEXT("PIE を途中で止めました")) : GSession->Run.Finish(), false);
		}
	});

	FRequestPlaySessionParams Params;
	Params.WorldType = EPlaySessionWorldType::PlayInEditor;
	Params.GameModeOverride = AGameModeBase::StaticClass();	// 視点は ADefaultPawn（AGameModeBase の初期値）
	ULevelEditorPlaySettings* PlaySettings = DuplicateObject(GetDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
	PlaySettings->NewWindowWidth = 1920;
	PlaySettings->NewWindowHeight = 1080;
	Params.EditorPlaySettings = PlaySettings;
	// DestinationSlateViewport を指定しないので、新しい窓で始まる（07「新しいウィンドウで実行」）。
	GEditor->RequestPlaySession(Params);
	return true;
}

bool EvsPassagePie::IsRunning()
{
	return EvsPassagePieImpl::GSession.IsValid() && !EvsPassagePieImpl::GSession->bDone;
}

void EvsPassagePie::Stop()
{
	using namespace EvsPassagePieImpl;
	if (IsRunning())
	{
		Close(GSession->bBegun ? GSession->Run.Abort(TEXT("止めました")) : GSession->Run.Finish(), true);
	}
}

int32 EvsPassagePie::GetMaxShownWalkers()
{
	return EvsPassagePieImpl::GMaxShown;
}

bool EvsPassagePie::WasViewPlaced()
{
	return EvsPassagePieImpl::GViewPlaced;
}
