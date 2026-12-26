#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "EvsDungeon.h"
#include "EvsTerrain.h"
#include "EvsWorldActors.h"
#include "EvsGroundSubsystem.generated.h"

// 歩く面の高さの表（世界座標 m の格子。値は m）。反映のときに最終の地面の高さと橋の上面を書き込んだもの（DEC-143）。
struct FEvsHeightGrid
{
	double OriginXM = 0.0;	// 升目 (0, 0) の位置
	double OriginYM = 0.0;
	double CellM = 4.0;
	int32 Width = 0;
	int32 Height = 0;
	TArray<float> HeightsM;	// 行の順（Y が小さい行から）

	bool IsValid() const { return Width > 1 && Height > 1 && HeightsM.Num() == Width * Height && CellM > 0.0; }
	// 双一次の補間。表の外は端の値。
	double Sample(double XM, double YM) const
	{
		const double FX = FMath::Clamp((XM - OriginXM) / CellM, 0.0, static_cast<double>(Width - 1));
		const double FY = FMath::Clamp((YM - OriginYM) / CellM, 0.0, static_cast<double>(Height - 1));
		const int32 X0 = FMath::Min(static_cast<int32>(FX), Width - 2);
		const int32 Y0 = FMath::Min(static_cast<int32>(FY), Height - 2);
		const double TX = FX - X0;
		const double TY = FY - Y0;
		const double A = HeightsM[Y0 * Width + X0];
		const double B = HeightsM[Y0 * Width + X0 + 1];
		const double C = HeightsM[(Y0 + 1) * Width + X0];
		const double D = HeightsM[(Y0 + 1) * Width + X0 + 1];
		return FMath::Lerp(FMath::Lerp(A, B, TX), FMath::Lerp(C, D, TX), TY);
	}
};

// 塞ぐ山の範囲（世界の m の多角形。DEC-406〜408）。
struct FEvsMountainRegion
{
	FString Id;
	TArray<FVector2D> PolygonM;
};

// 物語の途中で、海や谷の上に架かる橋の床（虹の橋。DEC-488）。まっすぐな線で、床の高さは線に沿って等しい間隔で持つ。
struct FEvsRaisedDeck
{
	FVector2D StartM = FVector2D::ZeroVector;	// 世界座標 m
	FVector2D EndM = FVector2D::ZeroVector;
	double HalfWidthM = 0.0;
	TArray<double> HeightsM;	// 2 個以上。初めが StartM、終わりが EndM の床の高さ［m］

	// 位置［m］が床の上なら、床の高さを OutHeightM へ入れて true。
	bool HeightAt(const FVector2D& PosM, double& OutHeightM) const
	{
		const FVector2D AB = EndM - StartM;
		const double Length = AB.Size();
		if (HeightsM.Num() < 2 || Length <= UE_KINDA_SMALL_NUMBER)
		{
			return false;
		}
		const FVector2D Dir = AB / Length;
		const double Along = FVector2D::DotProduct(PosM - StartM, Dir);
		const double Across = FMath::Abs(FVector2D::DotProduct(PosM - StartM, FVector2D(-Dir.Y, Dir.X)));
		if (Along < 0.0 || Along > Length || Across > HalfWidthM)
		{
			return false;
		}
		const double At = Along / Length * (HeightsM.Num() - 1);
		const int32 Index = FMath::Clamp(static_cast<int32>(At), 0, HeightsM.Num() - 2);
		OutHeightM = FMath::Lerp(HeightsM[Index], HeightsM[Index + 1], At - Index);
		return true;
	}
};

// 地面の高さを答える。人物（MassEntity）の移動が、どのスレッドからでも問い合わせる。
// 地形の計算式（FEvsTerrainSampler）をそのまま使うので、ナビメッシュが無い野外でも高さが分かる。
//
// レベルの世界情報に高さの表（FEvsHeightGrid）があれば、それを使う（最終の地面と橋の上面。DEC-143）。
// 無ければ基本地形（G1）の高さを返す【暫定】（コードで組み立てる小さな場面など。町のならし・川・街道・橋を含まない）。
UCLASS()
class EVSWORLDRUNTIME_API UEvsGroundSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	// ゲームスレッドから、人物の処理が動いていないときに呼ぶ。
	void SetSampler(TSharedPtr<const FEvsTerrainSampler, ESPMode::ThreadSafe> InSampler);
	void ClearSampler();

	void SetHeightGrid(TSharedPtr<const FEvsHeightGrid, ESPMode::ThreadSafe> InGrid);
	bool HasHeightGrid() const { return Grid.IsValid(); }

	bool HasTerrain() const { return Sampler.IsValid() || Grid.IsValid(); }

	// 位置［cm］から地面の高さ［cm］を返す。地形が無ければ 0。地形の高さで、ダンジョンの階は考えない（地形に置く物に使う）。
	// 架かっている橋の床の上では、床の高さ（地面のほうが高ければ地面）。
	double GetGroundZ(double XCm, double YCm) const;

	// ---- 多階建てのダンジョン（DEC-377）----
	// 階が 2 つ以上のものだけを覚える。BaseZCmList は、同じ順の 1 階の床の高さ［cm］。ゲームスレッドから、人物の処理が動いていないときに呼ぶ。
	void SetFloorDungeons(const TArray<FEvsDungeonLayout>& Layouts, const TArray<double>& BaseZCmList);
	// 人物の足の高さ。ReferenceZCm（いまの高さ）に近い階の床か階段。多階建ての外と 1 階の床は、2 引数版と同じ。
	double GetGroundZ(double XCm, double YCm, double ReferenceZCm) const;
	// 2 階以上の床か階段の上なら、その高さ。それ以外（地形の高さに従う所）は false。
	bool GetUpperFloorZ(double XCm, double YCm, double ReferenceZCm, double& OutZCm) const;
	// 多階建てのどれ（覚えた順）の、何階（0 が 1 階）にいるか。外・壁の中は false。
	bool GetFloorAt(double XCm, double YCm, double ReferenceZCm, int32& OutDungeonIndex, int32& OutFloor) const;

	TSharedPtr<const FEvsTerrainSampler, ESPMode::ThreadSafe> GetSampler() const { return Sampler; }

	// ---- 水へ入らない（DEC-316。利用者の答え「岸で止める」）----
	// 地形の塗り分けのある世界だけ。海（海面より低い所）と湖（IsLakeAt で、湖の水面より低い所）で、
	// 地面が水面より FEvsMaskTerrain::WaterBlockDepthM 以上低い所へは、主人公も仲間も敵も歩いて入れない。川は前からどおり（橋で渡る）。
	// 1 回の動きがこれより長いのは、瞬間の移動（フライ・旅の行き先など）とみなし、止めない。
	static constexpr double WaterTeleportCm = 500.0;
	// 水か、倒木・大岩の列か、閉じた山の決まりがあるか。
	bool HasWaterRule() const;
	// 位置［cm］が、入れない水か。
	bool IsDeepWaterAt(double XCm, double YCm) const;
	// 位置［cm］から海までの、およその距離［m］。湖は海に数えない。塗り分けの無い世界は「海なし」で 1.0e6。
	double SeaDistanceM(double XCm, double YCm) const;
	// ---- 倒木・大岩の列（DEC-317）----
	// 線分（端点を 2 つずつ。m）から BarrierBlockM 以内へは、主人公も仲間も敵も入れない。
	static constexpr double BarrierBlockM = 1.2;	// EvsBarrier::BlockDistanceM と同じ（列の太さの半分 0.8m + 体の半径 0.4m）
	void SetBarrierSegments(const TArray<FVector2D>& InPairsM);
	bool IsNearBarrier(double XCm, double YCm) const;
	// From から To［cm］の線が、倒木・大岩の列の線分を横切るか。
	bool CrossesBarrier(const FVector2D& FromCm, const FVector2D& ToCm) const;
	// 仲間の経路選び用。列の線と、その歩けない幅の両方と、崩れていない山へ入るかを調べる。
	bool IsBarrierObstructing(const FVector2D& FromCm, const FVector2D& ToCm) const;
	// 入れない水か、倒木・大岩の列のそばか、崩れていない山の中か。
	bool IsBlockedAt(double XCm, double YCm) const;
	// From から To［cm］への動きを、入れない水と倒木・大岩の列へ入らないように直す。To が入れない水なら、X だけ・Y だけ動かして岸に沿わせ、
	// どちらもだめなら From のまま。From がすでに水の中（置かれた所が水）なら直さない（閉じ込めない）。
	FVector2D ClampMoveOutOfWater(const FVector2D& FromCm, const FVector2D& ToCm) const;

	// ---- 物語の途中で変わる世界（DEC-321）：戻る水と、外した橋の真ん中 ----
	// 世界情報（反映のとき計画から書いたもの）の川と橋を登録する。すでに戻した川・外した橋の印は、同じ ID があれば保つ（登録し直しで元に戻さない）。
	void SetStoryGeometry(const TArray<FEvsStoryRiver>& InRivers, const TArray<FEvsStoryBridge>& InBridges);
	// 川の水を戻す／戻さない。戻すと、川の中心線から半幅以内が入れない水になる（外していない橋の上は通れる）。登録に無い川は何もせず false。何度呼んでも同じ状態になる。
	bool SetRiverRefilled(const FString& RiverId, bool bRefilled);
	// 橋の真ん中を外す／戻す。外すと、真ん中の範囲が入れない所になる。登録に無い橋・真ん中の無い橋は何もせず false。何度呼んでも同じ状態になる。
	bool SetBridgeSpanRemoved(const FString& BridgeId, bool bRemoved);
	bool IsRiverRefilled(const FString& RiverId) const { return RefilledRivers.Contains(RiverId); }
	bool IsBridgeSpanRemoved(const FString& BridgeId) const { return RemovedSpans.Contains(BridgeId); }
	bool HasStoryRiver(const FString& RiverId) const { return StoryRivers.ContainsByPredicate([&RiverId](const FEvsStoryRiver& R) { return R.RiverId == RiverId; }); }
	bool HasStoryBridgeSpan(const FString& BridgeId) const { return StoryBridges.ContainsByPredicate([&BridgeId](const FEvsStoryBridge& B) { return B.BridgeId == BridgeId && B.SpanM > 0.0; }); }
	static constexpr double BridgeEdgeM = 0.5;	// 【仮】橋の上とみなす幅は、橋の幅の半分にこの余裕を足した所まで（歩く面の高さの表の橋面と同じ）
	// ---- 塞ぐ山（DEC-406〜408）：崩れるまで、多角形の中へは主人公も仲間も敵も入れない ----
	// 登録しただけの山は閉じている。登録し直しても、同じ ID の崩れた印は保つ。登録から消えた ID の印は消す。ゲームスレッドだけ。
	void SetMountainRegions(const TArray<FEvsMountainRegion>& InRegions);
	// 崩す／戻す。登録に無ければ何もせず false。何度呼んでも同じ状態になる。
	bool SetMountainBroken(const FString& Id, bool bBroken);
	bool IsMountainBroken(const FString& Id) const { return BrokenMountains.Contains(Id); }
	// 位置［cm］が、崩れていない山の中か。
	bool IsMountainBlockedAt(double XCm, double YCm) const;
	// From から To［cm］への動きで、崩れていない山へ入るか（角を飛び越える動きも）。From がすでに中なら偽（閉じ込めない）。
	bool EntersMountain(const FVector2D& FromCm, const FVector2D& ToCm) const;

	// ---- 物語の途中で架かる橋の床（DEC-488）----
	// 架かっている床を入れ替える（空なら、どこにも架かっていない）。床の上では、下が海でも入れない水にならない。
	void SetRaisedDecks(const TArray<FEvsRaisedDeck>& InDecks);
	// 位置［cm］が、架かっている橋の床の上か。
	bool IsOnRaisedDeck(double XCm, double YCm) const;

	// 戻った水か、外した橋の真ん中の範囲か（位置は cm）。外していない橋の上は、水が戻っても false。
	bool IsStoryWaterAt(double XCm, double YCm) const;

private:
	struct FEvsFloorDungeon
	{
		FEvsDungeonLayout Layout;
		double BaseZCm = 0.0;
	};
	bool FindFloorSurface(double XCm, double YCm, double ReferenceZCm, int32& OutDungeonIndex, int32& OutFloor, double& OutHeightM) const;
	TSharedPtr<const TArray<FEvsFloorDungeon>, ESPMode::ThreadSafe> FloorDungeons;
	TSharedPtr<const FEvsTerrainSampler, ESPMode::ThreadSafe> Sampler;
	TSharedPtr<const FEvsHeightGrid, ESPMode::ThreadSafe> Grid;
	TArray<FVector2D> BarrierSegmentsM;
	TArray<FEvsStoryRiver> StoryRivers;
	TArray<FEvsStoryBridge> StoryBridges;
	TSet<FString> RefilledRivers;
	TSet<FString> RemovedSpans;
	TArray<FEvsMountainRegion> MountainRegions;
	TSet<FString> BrokenMountains;
	TArray<FEvsRaisedDeck> RaisedDecks;
};
