#pragma once

#include "CoreMinimal.h"

// マウスの層（DEC-292）：マウスのボタンの押し方とクリックした先を、遊びの操作に読み替える。
// 機器ごとの層（コントローラーは EvsPadInput、キーボードは設定のキーの割り当て）が、同じ遊びの操作へつながる。
// ここはエンジンに触れない決まりだけを持ち、自動試験で確かめる（Evs.Game.Rules.MouseInput）。
namespace EvsMouseInput
{
	// これより矢印が動いたら、クリックではなくドラッグ（画面の点）。【仮】
	constexpr double DragPx = 6.0;
	// 地面を押したままにすると、この時間のあとは矢印の方へ歩き続ける（秒）。【仮】
	constexpr double HoldWalkSec = 0.25;
	// 歩く先に着いたとみなす距離（cm）。【仮】
	constexpr double ArriveCm = 50.0;
	// 人物を拾うとき：矢印と、人物の体の真ん中（足から PickBodyCm 上）を画面に写した点が、この画面の距離までなら拾う。【仮】
	constexpr double PickScreenPx = 40.0;
	constexpr double PickBodyCm = 90.0;
	// 拾う人物を探す、地面に当たった点からの範囲（cm）と、矢印から地面を探す長さ（cm）。
	constexpr double PickSearchCm = 500.0;
	constexpr double PickRangeCm = 100000.0;
	// 右ドラッグで動かした画面の 1 点あたりのカメラの回り（設定の「カメラの速さ」がさらに掛かる）。前のマウスの視点と同じくらいの速さ。【仮】
	constexpr double LookPerPx = 0.07;
	// 話す相手まで歩いて、話し始める距離（cm。調べられる距離 300cm より近く）。【仮】
	constexpr double TalkReachCm = 200.0;

	// 1 つのボタンの押し方を見分ける。
	enum class EGesture : uint8
	{
		None,
		Click,		// 押して、ほとんど動かさずに離した
		DragStart,	// 押したまま DragPx より動いた（1 回だけ返す）
		DragEnd,	// ドラッグのあとで離した
	};

	class ELVATONSAGA_API FButtonTracker
	{
	public:
		void Press(const FVector2D& At, double NowSec);
		// 押している間の矢印の位置。ドラッグになった最初の 1 回だけ DragStart を返す。
		EGesture Move(const FVector2D& At);
		EGesture Release(const FVector2D& At);
		// 離したことにする（窓を開いた・機器が外れたなど）。ドラッグの途中なら DragEnd。
		EGesture Cancel();
		bool IsDown() const { return bDown; }
		bool IsDragging() const { return bDown && bDragging; }
		// ドラッグせずに HoldWalkSec より長く押しているか。
		bool IsHeldLong(double NowSec) const { return bDown && !bDragging && NowSec - DownSec >= HoldWalkSec; }
		FVector2D GetDownAt() const { return DownAt; }

	private:
		bool bDown = false;
		bool bDragging = false;
		FVector2D DownAt = FVector2D::ZeroVector;
		double DownSec = 0.0;
	};

	// クリックした先にあるもの。
	enum class EPick : uint8
	{
		Nothing,	// 空など、地面に当たらない
		Ground,
		Enemy,
		Ally,		// 仲間（主人公は除く）
		Talkable,	// 話す・調べる相手
	};

	// マウスから出る遊びの操作。
	enum class EMouseAct : uint8
	{
		None,
		WalkTo,			// その地面へ歩く
		ApproachEnemy,	// その敵へ歩いて体当たり（DEC-201）
		ThrowAtEnemy,	// その敵へたまを投げる（たまを持っているとき。DEC-223）
		SelectAlly,		// その仲間を選ぶ
		ApproachTalk,	// その相手へ歩いて、着いたら話す・調べる
		OpenMenu,		// メニューを開く（遊んでいる間の右クリック）
		Back,			// 戻る・閉じる（画面の中の右クリック。DEC-191）
	};

	// 遊んでいる間の左クリック。bFree は「遊んでいて、窓や画面が開いていない」。画面の中のクリックは画面の側が扱うので None。
	ELVATONSAGA_API EMouseAct ResolveLeftClick(EPick Pick, bool bHasBall, bool bFree);
	// 右ボタンを離したとき。ドラッグ（カメラを回した）なら何もしない。動かさずに離したら、遊んでいる間はメニュー、画面では戻る。
	ELVATONSAGA_API EMouseAct ResolveRightRelease(EGesture Gesture, bool bFree);
	// 遊んでいる間に右ボタンでカメラを回すか（右ドラッグの間だけ。DEC-292）。
	inline bool ShouldRotateCamera(const FButtonTracker& Right, bool bFree) { return bFree && Right.IsDragging(); }

	// 2 点を角にした四角（画面の点）。
	ELVATONSAGA_API FBox2D MakeBox(const FVector2D& A, const FVector2D& B);
	// 囲みの四角に、画面の点が入るか（縁も入る）。
	inline bool InBox(const FBox2D& Box, const FVector2D& P) { return P.X >= Box.Min.X && P.X <= Box.Max.X && P.Y >= Box.Min.Y && P.Y <= Box.Max.Y; }

	// 歩く先への地面の向き（長さ 1）。着いた（ArriveCm 以内）なら false。
	ELVATONSAGA_API bool WalkDirection(const FVector2D& FromCm, const FVector2D& ToCm, FVector2D& OutDirection);

	// 選んでいる仲間（人物の番号）。クリックは選び直し、Shift を押したクリックは足す・外す。
	ELVATONSAGA_API void ApplyClickSelect(TArray<int32>& InOutSelected, int32 PersonId, bool bShift);
	// 囲みで選ぶ。Shift なら今の選びに足す（重ならない）。
	ELVATONSAGA_API void ApplyBoxSelect(TArray<int32>& InOutSelected, const TArray<int32>& InBox, bool bShift);

	// ---------------- 号令の輪（DEC-293） ----------------
	// 選んだ仲間を左ダブルクリックすると、矢印の所に号令の輪が開く。

	constexpr double DoubleClickSec = 0.35;	// 【仮】2 回目のクリックまでの長さ
	constexpr double DoubleClickPx = 8.0;	// 【仮】2 回目のクリックがずれてよい幅
	constexpr double RingRadiusPx = 95.0;	// 【仮】輪の真ん中から項目の真ん中まで
	constexpr double RingItemPx = 46.0;		// 【仮】項目を指したと見なす幅（項目の真ん中から）
	constexpr double GoalSpacingCm = 180.0;	// 【仮】何人もに行き先を指したとき、人と人の間

	// 前のクリック（仲間の上）。
	struct FAllyClickMemo
	{
		int32 PersonId = 0;
		double Sec = -1.0;
		FVector2D At = FVector2D::ZeroVector;
	};
	enum class EAllyClick : uint8
	{
		Select,			// 今までどおり選ぶ（ApplyClickSelect）
		NarrowLater,	// 何人も選んでいる中の 1 人：ダブルクリックでなかったと分かってから、その人だけに選び直す
		OpenRing,		// 選んでいる仲間のダブルクリック：号令の輪を開く
	};
	// 仲間の上の左クリックを見分け、Memo を更新する。
	ELVATONSAGA_API EAllyClick ResolveAllyClick(FAllyClickMemo& Memo, const TArray<int32>& Selected, int32 PersonId, const FVector2D& At, double NowSec, bool bShift);
	// NarrowLater で待っている選び直しを、いま行うか（2 回目のクリックが来ないまま時間が過ぎた）。
	inline bool ShouldNarrowNow(const FAllyClickMemo& Memo, double NowSec) { return Memo.PersonId != 0 && NowSec - Memo.Sec > DoubleClickSec; }

	enum class ERingItem : uint8
	{
		Follow,		// 追従
		Attack,		// 攻撃
		Hold,		// 待機
		GoHere,		// ここへ行く（地面を指す。着いたらそこで待機）
		AttackThis,	// この敵を攻める（敵を指す）
		Count
	};
	constexpr int32 RingItemCount = static_cast<int32>(ERingItem::Count);
	ELVATONSAGA_API const TCHAR* RingLabel(ERingItem Item);
	// 項目の真ん中（画面の点）。いちばん上から時計回りに並べる。
	ELVATONSAGA_API FVector2D RingItemCenter(const FVector2D& RingCenter, int32 Index);
	// 指した項目。どれも指していなければ INDEX_NONE。
	ELVATONSAGA_API int32 RingItemAt(const FVector2D& RingCenter, const FVector2D& Point);
	// 輪が画面からはみ出さないよう、真ん中を内へ寄せる。
	ELVATONSAGA_API FVector2D ClampRingCenter(const FVector2D& Wanted, const FVector2D& ViewSize);

	// 輪で「ここへ行く」「この敵を攻める」を選んだあと、次の左クリックで指すもの。
	enum class EPointMode : uint8 { None, GoHere, AttackThis };
	inline EPointMode PointModeFor(ERingItem Item) { return Item == ERingItem::GoHere ? EPointMode::GoHere : Item == ERingItem::AttackThis ? EPointMode::AttackThis : EPointMode::None; }
	// 指したものが、いまの指し方に合うか（行き先は地面、攻める相手は敵）。
	inline bool PointAccepts(EPointMode Mode, EPick Pick) { return (Mode == EPointMode::GoHere && Pick == EPick::Ground) || (Mode == EPointMode::AttackThis && Pick == EPick::Enemy); }
	// 何人もに行き先を指したときの、Index 番目の人の行き先。0 番は指した点、あとは周りの輪へ順に（重ならない）。
	ELVATONSAGA_API FVector2D GoalSpread(const FVector2D& PointCm, int32 Index);
}
