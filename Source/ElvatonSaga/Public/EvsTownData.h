#pragma once

#include "CoreMinimal.h"
#include "EvsGameTypes.h"
#include "EvsTownData.generated.h"

// 物語の印が立つと、店の並びの後ろに足す品（DEC-397(4)）。
USTRUCT()
struct ELVATONSAGA_API FEvsStockAfterDef
{
	GENERATED_BODY()

	UPROPERTY() FName Flag;				// story. で始まる印。どれかのイベントが立てる
	UPROPERTY() TArray<FName> Items;	// 品（items.json の ID）
};

// 町ごとの施設と品ぞろえ（GameData/towns.json。仕様書 実装仕様/世界の中身_レオンの時代の町.md の 2・4・5 章）。
// 町は「名前」と「札の番号」の両方で持つ。世界の町の ID は世界の作り直しで変わるので、IDは持たない。
// 世界のレベルの町と、名前で照合する（EvsTownData::Build）。「札 N」は名前を付ける前の世界のしるしなので照合しない（仮の場面の施設のまま）。

// 町 1 つ分。facilities に書いた施設だけを出す。品ぞろえは、その施設があるときだけ書ける。
USTRUCT()
struct ELVATONSAGA_API FEvsTownFacilityDef
{
	GENERATED_BODY()

	UPROPERTY() int32 Tag = 0;			// 原作の地図の札の番号（施設の ID と、文書との対応に使う。照合には使わない）
	UPROPERTY() FString Name;			// 町の名前（世界の町との照合に使う）
	UPROPERTY() FString DisplayName;	// 画面に出す名前。空なら Name と同じ（世界の「ラゴン城」を「アルデラ」と出す。DEC-361・364）
	UPROPERTY() int32 InnPrice = 0;		// 宿の 1 泊
	// 施設：Inn・ItemShop・WeaponShop・SoulVault・Guild・Recruiter は出す。Tavern は占い師と、tavernRecruits があれば雇える人を出す（DEC-415）。Clinic・SmallTemple は一覧に載せるだけで、まだ出さない（その仕組みが無い）。
	UPROPERTY() TArray<FString> Facilities;
	UPROPERTY() TArray<FName> ItemShop;		// 道具屋の品（items.json の ID）
	UPROPERTY() TArray<FName> WeaponShop;	// 武器屋の品
	UPROPERTY() FEvsStockAfterDef WeaponShopAfter;	// 武器屋に、あとから並ぶ品（DEC-397(4)）。無ければ空
	UPROPERTY() TArray<FName> GuildShop;	// マジックギルドの売店の品（スレトのつめ・巻物）
	UPROPERTY() TArray<int32> Recruits;		// 雇い場で雇える人（人物ID）
	UPROPERTY() TArray<FVector2D> RecruitSpots;	// 雇い場のそばに傭兵が立つ所（雇い場からのずれ。m）。Recruits の先頭から順に立つ（DEC-447）
	UPROPERTY() FString TavernName;			// 酒場の名前
	UPROPERTY() TArray<int32> TavernRecruits;	// 酒場で雇える人（人物ID。雇い場の人とは重ねない）
	// 真なら、道具屋と武器屋は店の扉の外、保管所は館の扉の外へ置く（アルデラ。DEC-483）。店の扉は、facilities に書いた順に使う。
	// 偽なら、広場のまわりに置く。扉が足りないとき（作り直す前のレベル）も、広場のまわりに置く。
	UPROPERTY() bool AtDoors = false;
	UPROPERTY() FEvsPierDef Pier;	// 桟橋の置き場所（facilities に Pier がある町だけ。DEC-487）
};

USTRUCT()
struct ELVATONSAGA_API FEvsTownFile
{
	GENERATED_BODY()

	UPROPERTY() int32 GuildRevivePrice = 50;	// マジックギルドの生き返らせ 1 人
	UPROPERTY() int32 FortunePrice = 100;		// 酒場の占い 1 回
	UPROPERTY() TArray<FEvsTownFacilityDef> Towns;
	UPROPERTY() TArray<FEvsPierDef> FarPiers;	// 町でない桟橋（ユリア島・輪の島々。DEC-487）
};

namespace EvsTownData
{
	// 世界のレベルの町の目印（照合に必要な分だけ。世界の型に依存しないので、画面なしで試験できる）。
	struct FTownRef
	{
		FName Id;
		FString Name;
		FVector2D PlazaM = FVector2D::ZeroVector;
		TArray<FVector2D> InnDoorsM;	// 宿の扉の外（あれば、宿はそこへ置く）
		TArray<FVector2D> ShopDoorsM;	// 店の扉の外（町の建物の並び順。AtDoors の町だけ使う）
		TArray<FVector2D> HallDoorsM;	// 館の扉の外（同じ）
	};

	struct FBuildResult
	{
		bool bUseTownData = false;				// 町のデータを使う（真）か、仮の場面の施設のまま（偽）か
		TArray<FEvsServiceDef> Services;		// 使う施設の一覧（偽のときは仮の場面のものそのまま）
		TArray<FString> Warnings;				// 照合が合わない町など（ログに警告で出す）
		int32 MatchedTowns = 0;
		int32 SkippedTowns = 0;
		int32 NotBuiltFacilities = 0;			// まだ出せない施設（療養所・小さな神殿）の数
		bool bKeptStartPlaceholders = false;	// 始めの町に町のデータが無いので、仮の場面の始めの町の施設を残した
		FString Summary;						// どちらを使ったかの 1 行（ログ用）
	};

	// 町のデータの検査。品の ID が無い・値段が 0 以下・宿代が負・同じ町が二度・人物が無い、などを断る（ファイル名は付けない）。
	ELVATONSAGA_API bool Validate(const FEvsTownFile& File, const TArray<FEvsItemDef>& Items, const TArray<FEvsPersonDef>& People, TArray<FString>& OutErrors);

	// 世界の町の名前が、この町に当たるか（Name か、DisplayName と同じか。空白は無視する。「札 N」では当たらない）。
	ELVATONSAGA_API bool NameMatches(const FEvsTownFacilityDef& Town, const FString& WorldTownName);

	// 画面に出す町の名前。
	ELVATONSAGA_API FString ShownName(const FEvsTownFacilityDef& Town);
	// 世界の町の名前から、画面に出す名前を引く。町のデータに無い町は、世界の名前のまま。
	ELVATONSAGA_API FString ShownTownName(const FEvsTownFile& File, const FString& WorldTownName);

	// 世界の町と照合して、施設の一覧を作る。
	// 町のデータを使うのは、照合できた町が 1 つ以上あるとき。使うときは仮の場面の施設は出さない（ただし始めの町に町のデータが無ければ、
	// 仮の場面の「始めの町に置く施設」だけ残す）。照合が合わない町は警告を出して飛ばす。
	ELVATONSAGA_API FBuildResult Build(const FEvsTownFile& File, const TArray<FTownRef>& WorldTowns, FName StartTownId, const TArray<FEvsServiceDef>& ScenarioServices);

	// この世界にある、町でない桟橋の施設（DEC-487）。
	ELVATONSAGA_API TArray<FEvsServiceDef> FarPierServices(const FEvsTownFile& File, const FString& WorldId);
}
