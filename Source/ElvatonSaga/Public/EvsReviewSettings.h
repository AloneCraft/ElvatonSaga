#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "EvsReviewSettings.generated.h"

// 窓での確認の切り替え（UE5 の「プロジェクトの設定」→ プラグイン → Elvaton の窓での確認）。
// 引数を付けなくても、エディターの再生と起動のどちらでも同じ設定で働く。配る版では切っておく（既定は切）。
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Elvaton 窓での確認"))
class ELVATONSAGA_API UEvsReviewSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UEvsReviewSettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	// 入れると、確認画面（F9）と確認の矢印が出る。
	UPROPERTY(Config, EditAnywhere, Category = "窓での確認", meta = (DisplayName = "確認画面を出す（開発用）"))
	bool bEnableReviewChecks = false;
};
