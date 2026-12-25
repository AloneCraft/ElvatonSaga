#pragma once

#include "CoreMinimal.h"

// 配布物へ入れるシーケンス（映像）の一覧（DEC-291。イベントと会話の作り 8・11 節、手引き 42）。
// ゲームは台本の playCinematic と章のデータ（chapters.json。DEC-445）に書いた名前で映像を読むので、書き出しは映像を自分では見つけられない。
// 書き出すたびに GameData から一覧を作り、台本と章が指す映像だけを足す。
// 紙の地図の素材も同じ所で足す：paper_map.json が指す版だけ（一覧は EvsPaperMapBake::CookPackages。DEC-450）。
namespace EvsEventCook
{
	struct FCinematicList
	{
		TArray<FString> Packages;	// 配布物へ入れる物（/Game/… の形。重なりなし、名前の順）
		TArray<FString> Missing;	// 台本か章が指しているが、まだ無い物（資産の場所。重なりなし、名前の順）
		TArray<FString> Errors;		// GameData と台本の誤り。誤りのある台本はゲームが動かさないので、一覧にも入らない
	};
	// 一覧を作る。IsSequence は、資産の場所（/Game/….名前）にシーケンスがあるか。どんな中身でも止まらない。
	FCinematicList MakeList(const FString& GameDataDir, TFunctionRef<bool(const FString& ObjectPath)> IsSequence);
	// その場所の資産がシーケンスか（名前を変えた跡の転送の印も、あるとみなす）。
	bool IsSequenceAsset(const FString& ObjectPath);

	// 書き出しのときの呼び出しにつなぐ・外す。
	void Start();
	void Stop();
}
