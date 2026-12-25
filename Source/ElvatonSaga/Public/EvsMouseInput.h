#pragma once

#include "CoreMinimal.h"
#include "EvsMassTypes.h"

struct FEvsPartyRoster;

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
	// 幅は横 PickReferenceWidthPx の画面での値。人物の写る大きさは画面の横幅に比例する（横の見える範囲が決まっている）ので、
	// 広い画面では幅も比例して広げる（PickScreenPxFor）。決め打ちの画素のままだと、4096 四方の画面では歩いている仲間が
	// クリックの間（押してから離すまで）に幅の外へ出て、当たらなかった（U21）。
	constexpr double PickScreenPx = 40.0;
	constexpr double PickReferenceWidthPx = 1280.0;
	// 画面の横幅 ViewWidthPx での、人物を拾う幅。基準より狭い画面では PickScreenPx のまま（小さくしない）。
	ELVATONSAGA_API double PickScreenPxFor(double ViewWidthPx);
	constexpr double PickBodyCm = 90.0;
	// 拾う人物を探す、地面に当たった点からの範囲（cm）と、矢印から地面を探す長さ（cm）。
	// 矢印の線が体を通り過ぎて遠くの地面に当たることがあるので、この範囲の外でも、線の手前にいる人は拾う（IsBeforeHit）。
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
	// 倒れた・離れている・名簿にいない人を、選びから外す（DEC-345）。残る人の並びは変えない。
	ELVATONSAGA_API void DropUnavailable(TArray<int32>& InOutPersons, const FEvsPartyRoster& Roster);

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
	// 選んでいる仲間を押したすぐあとに、同じ所をもう一度押したか。2 回目の下に何があるかは見ない
	// （戦いの中では仲間も敵も動き、矢印を動かさなくても、下に来る相手が替わる）。
	ELVATONSAGA_API bool IsSecondAllyClick(const FAllyClickMemo& Memo, const TArray<int32>& Selected, const FVector2D& At, double NowSec);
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
		Guard,		// 守れ（主人公のまわりで守る。DEC-369(7)）
		Count
	};
	constexpr int32 RingItemCount = static_cast<int32>(ERingItem::Count);
	ELVATONSAGA_API const TCHAR* RingLabel(ERingItem Item);
	// 項目がすぐ出す号令。指す項目（ここへ行く・この敵を攻める）なら空。
	ELVATONSAGA_API TOptional<EEvsPartyOrder> OrderForItem(ERingItem Item);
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
	// 体の点が、矢印の線の始まり（カメラ）と、線が当たった所の間にあるか。壁の向こうの人を拾わないために見る。
	inline bool IsBeforeHit(const FVector& Origin, const FVector& Direction, const FVector& HitPoint, const FVector& Body)
	{
		const double Along = FVector::DotProduct(Body - Origin, Direction);
		return Along > 0.0 && Along <= FVector::DotProduct(HitPoint - Origin, Direction);
	}
	// その指し方で拾ってよい人物の側か。敵を指すときは、敵を囲む仲間を拾わない。
	inline bool PointCanPick(EPointMode Mode, EEvsTeam Team) { return Mode != EPointMode::AttackThis || Team == EEvsTeam::Enemy; }
	// 何人もに行き先を指したときの、Index 番目の人の行き先。0 番は指した点、あとは周りの輪へ順に（重ならない）。
	ELVATONSAGA_API FVector2D GoalSpread(const FVector2D& PointCm, int32 Index);
}

// コントローラーで仲間を選び、号令の輪と行き先・攻める敵を指す決まり（DEC-295）。マウスの層（上）と同じ輪・同じ号令を使う。
// LT を押している間：十字キーの左右で画面の仲間を左から右へ順に選び、上でその人を残し（足す）、下で写っている全員、B で選びを消す。
// RT を押している間：画面の真ん中に輪を出し、右スティックを倒した向きの項目を、RT を離したときに選ぶ（倒していなければやめる）。
// 「ここへ行く」「この敵を攻める」は、地面の印を左スティックで動かし、A で決め、B でやめる。数値はすべて【仮】。
namespace EvsPadCommand
{
	constexpr double StickDeadZone = 0.5;			// 輪の項目を選ぶのに要る、右スティックの倒し方
	constexpr double MarkerStartCm = 600.0;			// 印を出す所（主人公の前）
	constexpr double MarkerSpeedCmPerSec = 1200.0;	// 印の動く速さ
	constexpr double MarkerMaxCm = 4000.0;			// 印は主人公からこの距離より遠くへ行かない
	constexpr double EnemySnapCm = 250.0;			// 「この敵を攻める」：印からこの距離の内の敵に合わせる

	// 右スティック（X が右・Y が上）が指す輪の項目。倒し方が足りなければ INDEX_NONE。
	ELVATONSAGA_API int32 RingItemFromStick(const FVector2D& Stick);
	// 画面の左から右へ並べた候補で、Current から Step（+1 右・-1 左）へ進めた人。Current が候補に無ければ、右は先頭・左は最後。候補が無ければ 0。
	ELVATONSAGA_API int32 StepCandidate(const TArray<int32>& Ordered, int32 Current, int32 Step);
	// 選び：残した人に、いまの候補を足したもの（重ねない。人の番号は 0 より大きい）。
	ELVATONSAGA_API TArray<int32> ComposeSelection(const TArray<int32>& Kept, int32 Candidate);
	// 十字キーの上：候補を残す（候補はそのまま。次の左右でその隣の人へ）。もう残していれば外し、候補も空にする（選びから抜ける）。
	ELVATONSAGA_API void ToggleKeep(TArray<int32>& Kept, int32& Candidate);
	// 印を動かす。Stick は X が右・Y が前（カメラの向き YawDeg を基準）。主人公から MarkerMaxCm の内に収める（高さはそのまま）。
	ELVATONSAGA_API FVector MoveMarker(const FVector& Marker, const FVector& Hero, const FVector2D& Stick, double YawDeg, double DeltaSec);
}

// キーボードで号令の輪を回し、数字キーで項目を選ぶ決まり（DEC-296）。仲間を選ぶのは EvsPadCommand と同じ（Ctrl を押したまま矢印キー）。
namespace EvsKeyCommand
{
	// 輪の項目を Step（+1 時計回り・-1 反時計回り）へ進める。端で回り込む。いま何も指していなければ、+1 は先頭・-1 は最後。
	ELVATONSAGA_API int32 StepRingItem(int32 Current, int32 Step);
	// 数字の近道は 5 つだけ。「守れ」は輪の中で選ぶ（DEC-369(7)）。
	inline constexpr int32 ShortcutCount = 5;
	// 数字キー（1〜5）が選ぶ輪の項目（1 追従・2 攻撃・3 待機・4 ここへ行く・5 この敵を攻める）。合わなければ INDEX_NONE。
	ELVATONSAGA_API int32 RingItemForNumber(int32 Number);
}
