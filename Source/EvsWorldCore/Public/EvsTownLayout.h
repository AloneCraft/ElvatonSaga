#pragma once

#include "CoreMinimal.h"
#include "EvsWorldDoc.h"

// 町の街路と区画（G4）。文書を書き換えない純粋な関数。
// 仕様は 仕様書/実装仕様/M1_レベルエディター/03_生成規則.md「G4 町の街路と区画」。
// 座標は町座標（中心が原点。+X が町の北、+Y が町の東）。角度 0 度は町座標の +X、増える向きは +X から +Y へ。

// 門（町座標の方向）。
struct FEvsLayoutGate
{
	FString GateId;			// 既にある門の ID。新しい門は空
	FString ConnectionId;
	double AngleDeg = 0.0;	// 町座標の角度。0 度 = +X
	bool bAngleFixed = false;	// 利用者が固定した門（angleFixed）。ResolveGates が保存値から写す
};

// 街路。Kind は main / sub / access。
// Key は作り直しても変わらない名前：MAIN/<門ID>、RADIAL-<n>、RING、GRID-X-<P|N><i>、GRID-Y-<P|N><i>、GRID-X-0P など、ACCESS/<建物ID>。
// 門 ID がまだ無い門の主街路は MAIN/@<接続ID> になる。
// 段々の町（Terraces が 2 以上）は、MAIN/<門ID>（登る向きの主街路）、MAIN-HIGH、TERRACE-<段の番号>（段ごとの横道。一番上は -P / -N の 2 本）。
struct FEvsLayoutStreet
{
	FString Key;
	FString Kind;
	double WidthM = 5.0;
	TArray<FVector2D> PointsLocal;
	FString GateId;
	FString ConnectionId;	// 門へ向かう街路のとき、その接続（GateId が空でも分かるように持つ）
	FString DocId;			// LayoutKeep で、保存された街路を引き継いだときのその ID。新しく作った街路は空
};

// 広場。円（organic）または軸に平行な長方形（grid）。中心は町の原点。
struct FEvsLayoutPlaza
{
	bool bCircle = true;
	FVector2D CenterLocal = FVector2D::ZeroVector;
	double RadiusM = 0.0;							// bCircle のとき
	FVector2D HalfSizeM = FVector2D::ZeroVector;	// !bCircle のとき（X の半分, Y の半分）
};

// 建物。LocalYawDeg は正面（扉のある面）の向き。
struct FEvsLayoutBuilding
{
	FString Key;		// 自動：AUTO-<n>（置いた順）。手置きは文書の建物 ID
	FString DocId;		// 文書にある建物（手置き・世界固定）の ID。新しく置いた自動の建物は空
	EEvsBuildingType Type = EEvsBuildingType::House;
	FVector2D LocalPos = FVector2D::ZeroVector;
	double LocalYawDeg = 0.0;
	FString StreetKey;	// 面している街路の Key。広場に面するときは PLAZA
	bool bManual = false;	// Manual または WorldFixed（動かさない建物）
};

struct FEvsTownLayout
{
	FEvsLayoutPlaza Plaza;
	TArray<FEvsLayoutStreet> Streets;
	TArray<FEvsLayoutBuilding> Buildings;		// 手置きの建物（文書の順）→ 自動の建物（置いた順）
	TMap<EEvsBuildingType, int32> Unplaced;		// 置けなかった建物の種類ごとの数
	double SuggestedRadiusM = 0.0;				// 置けない建物があるとき、収まりそうな半径の概算。無ければ 0
	TArray<FString> AccessFailures;				// 支道が作れなかった手置きの建物の ID（CHK-06）
	// 街路へ寄せた後の門。organic は入力と同じ。grid は門を最も近い街路の端へ寄せるので、角度が入力と少し違う。
	// 街道の起点には、この角度を保存して使う（GateWorldPos）。
	TArray<FEvsLayoutGate> Gates;
};

namespace EvsTownLayout
{
	// 門の補完（03 の「補完と生成」の一部。DEC-127）：すべての町の門を ResolveGates で決め、文書へ書く。
	// 新しい門は ID を発番し、角度は 0.01 度に丸める。接続の無くなった門は消す。何度かけても同じ結果になる。
	// 編集の前に掛けると、ほかの町の門は「方位との差が 45 度を超えたときだけ」付け直されるので、街路が変わらない。文書を変えたら true。
	EVSWORLDCORE_API bool CompleteGates(FEvsWorldDoc& Doc);

	// 町の門の角度を決める。接続ごとに1つ、接続IDの昇順で返す。
	// 保存された門（接続IDで探す）があり、angleFixed か、相手の町への方位との差が 45 度以内なら保存値を使う。
	// それ以外は相手の町の中心への方位（町座標）。最後に、門どうしを 30 度以上離す（接続IDの小さい方は動かさない）。
	// angleFixed の門は 30 度の調整でも動かさない【暫定】。
	EVSWORLDCORE_API TArray<FEvsLayoutGate> ResolveGates(const FEvsWorldDoc& Doc, const FEvsTownDef& Town);

	// 町の街路と区画を最初から作る。Town.Streets と自動の建物は無視する。
	// 手置き・世界固定の建物は動かさない障害物として扱う。
	EVSWORLDCORE_API FEvsTownLayout Layout(const FEvsWorldDoc& Doc, const FEvsTownDef& Town, const TArray<FEvsLayoutGate>& Gates);

	// 補完用：保存された街路と自動の建物を、成り立つ限りそのまま使い、足りない自動の建物だけを置く。
	// 街路：いま作った街路の組と、Town.Streets（支道を除く）が、本数・種類・幅・点（0.01m 以内）まで一致すれば保存の ID を引き継ぐ。
	//   一致しなければ、町だけ広げる・縮めるの切り詰めを試す：広げたら街路を延ばし、縮めたら円の外へ出たぶんを切って、保存の ID を引き継ぐ
	//   （organic は主街路を新しい円周まで・放射路を R×0.85 まで、grid は街区が円に入らなくなった線を捨てる）。
	//   それでも合わなければ町の街路をすべて作り直し（bOutStreetsRebuilt = true、DocId は空）【暫定】。
	// 自動の建物：種類ごとに「割り当て − 手置き」を超える分を ID の大きい方から捨て、残りのうち成り立つものを残す
	//   （DocId に保存の ID。Key も同じ）。成り立たない建物と足りない分は、通常の区画の規則で置く（DocId は空）。
	// 支道は手置きの位置から毎回作り直す（保存しない）。
	EVSWORLDCORE_API FEvsTownLayout LayoutKeep(const FEvsWorldDoc& Doc, const FEvsTownDef& Town, const TArray<FEvsLayoutGate>& Gates, bool& bOutStreetsRebuilt);

	// 門の世界座標（円周上）。中心 + R × (cos, sin)（Town.YawDeg + AngleDeg）。街道の起点に使う。
	EVSWORLDCORE_API FVector2D GateWorldPos(const FEvsTownDef& Town, double GateAngleDeg);
}
