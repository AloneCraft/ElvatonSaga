#include "EvsWorldFix.h"
#include "EvsWorldEdit.h"
#include "EvsWorldGen.h"
#include "EvsMapImport.h"

// 修正候補の探し方は EvsWorldFix.h の冒頭と、04_自動整合と検査.md「不合格のときの動き」の表に従う。

namespace EvsWorldFixImpl
{
	// ---------------- 定数 ----------------
	constexpr double TownStepM = 16.0;				// 町の探索の刻み（仕様）
	constexpr double TownMaxM = 400.0;				// 町の探索の最大（仕様）
	constexpr int32 TownFullCheckCap = 6;			// 町：全検査を回す候補の数の上限（04。DEC-170）
	constexpr double BuildingStepM = 1.0;			// 建物の探索の刻み（仕様）
	constexpr double BuildingMaxM = 20.0;			// 建物の探索の最大（仕様）
	constexpr int32 BuildingFullCheckCap = 24;		// 建物：全検査を回す候補の数の上限（04。DEC-170）
	constexpr double SiteMeanSlopeMax = 0.15;		// EvsWorldCheck.cpp の CHK-03 と同じ値
	constexpr double SiteRiverMarginM = 20.0;
	constexpr double SiteTownGapM = 100.0;
	constexpr double SiteBlendM = 40.0;
	constexpr double SiteWorldMarginM = 100.0;
	constexpr double BridgeSearchM = 300.0;			// 橋：現在の渡河点から両側へ探す道のり（04。DEC-170）
	constexpr double BridgeSampleStepM = 4.0;		// 橋：川の中心線の標本の間隔
	constexpr double BridgeLengthMaxM = 60.0;
	constexpr double BridgeAbutmentM = 8.0;			// 橋台（両岸へ 4m ずつ）
	constexpr double BridgeAngleMinDeg = 60.0;
	constexpr double BridgeMinMoveM = 8.0;			// 現在の渡河点とほぼ同じ点は候補にしない
	constexpr double BridgeWorldEdgeM = 16.0;
	constexpr int32 BridgeFullCheckCap = 4;			// 橋：全検査を回す候補の数の上限（04。DEC-170）
	constexpr double RadiusGrowth = 1.1;			// 区画不足：概算で足りなかったときに広げる割合
	constexpr int32 RadiusRetry = 6;

	// ---------------- 幾何 ----------------
	double DistPointToSegment(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double LengthSq = AB.SizeSquared();
		const double T = LengthSq > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LengthSq, 0.0, 1.0) : 0.0;
		return FVector2D::Distance(P, A + AB * T);
	}

	double DistPointToPolyline(const FVector2D& P, const TArray<FVector2D>& Pts)
	{
		if (Pts.Num() == 0)
		{
			return TNumericLimits<double>::Max();
		}
		if (Pts.Num() == 1)
		{
			return FVector2D::Distance(P, Pts[0]);
		}
		double Best = TNumericLimits<double>::Max();
		for (int32 I = 1; I < Pts.Num(); ++I)
		{
			Best = FMath::Min(Best, DistPointToSegment(P, Pts[I - 1], Pts[I]));
		}
		return Best;
	}

	bool PointInPolygon(const FVector2D& P, const TArray<FVector2D>& Polygon)
	{
		bool bInside = false;
		for (int32 I = 0, J = Polygon.Num() - 1; I < Polygon.Num(); J = I++)
		{
			const FVector2D& A = Polygon[I];
			const FVector2D& B = Polygon[J];
			if (((A.Y > P.Y) != (B.Y > P.Y)) && (P.X < (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y) + A.X))
			{
				bInside = !bInside;
			}
		}
		return bInside;
	}

	bool CircleIntersectsPolygon(const FVector2D& C, double R, const TArray<FVector2D>& Polygon)
	{
		if (Polygon.Num() < 3)
		{
			return false;
		}
		if (PointInPolygon(C, Polygon))
		{
			return true;
		}
		for (int32 I = 0; I < Polygon.Num(); ++I)
		{
			if (DistPointToSegment(C, Polygon[I], Polygon[(I + 1) % Polygon.Num()]) < R)
			{
				return true;
			}
		}
		return false;
	}

	// 中心 Origin の周りの、半径 Radius の輪の上の点。点の数は弧の長さを刻みで割った数（8 点以上）。0 度（+X）から反時計回り。
	void MakeRing(const FVector2D& Origin, double Radius, double StepM, TArray<FVector2D>& Out)
	{
		Out.Reset();
		const int32 Count = FMath::Max(8, FMath::CeilToInt(2.0 * UE_DOUBLE_PI * Radius / StepM));
		for (int32 K = 0; K < Count; ++K)
		{
			const double Angle = 2.0 * UE_DOUBLE_PI * K / Count;
			Out.Add(Origin + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
		}
	}

	// ---------------- 検査の結果の読み取り ----------------
	// 誤り（Error）のうち、CheckIds のどれかで、対象か関係する ID が Id のもの。
	bool HasErrorFor(const TArray<FEvsCheckIssue>& Issues, const TArray<FString>& CheckIds, const FString& Id)
	{
		for (const FEvsCheckIssue& Issue : Issues)
		{
			if (Issue.Severity == EEvsCheckSeverity::Error && CheckIds.Contains(Issue.CheckId)
				&& (Issue.TargetId == Id || Issue.RelatedIds.Contains(Id)))
			{
				return true;
			}
		}
		return false;
	}

	// ---------------- 文脈（重い計算は、必要になってから 1 回だけ） ----------------
	struct FContext
	{
		const FEvsWorldDoc& Doc;
		TSharedPtr<FEvsGenPlan> PlanPtr;
		TSharedPtr<FEvsTerrainSampler> BasePtr;
		TMap<FString, EEvsTownSitePref> Prefs;

		explicit FContext(const FEvsWorldDoc& InDoc) : Doc(InDoc) {}

		const FEvsGenPlan& Plan()
		{
			if (!PlanPtr.IsValid())
			{
				PlanPtr = MakeShared<FEvsGenPlan>(EvsWorldGen::BuildPlan(Doc));
			}
			return *PlanPtr;
		}

		const FEvsTerrainSampler& Base()
		{
			if (!BasePtr.IsValid())
			{
				BasePtr = MakeShared<FEvsTerrainSampler>(Doc.MakeTerrainSampler());
			}
			return *BasePtr;
		}
	};

	// 川の中心線（世界座標）。計画にあればそれ、無ければ文書の点列。
	TArray<FVector2D> RiverLine(FContext& Ctx, const FString& RiverId)
	{
		const FEvsGenRiver* Planned = Ctx.Plan().Rivers.FindByPredicate([&RiverId](const FEvsGenRiver& R) { return R.RiverId == RiverId; });
		if (Planned && Planned->PointsM.Num() >= 2)
		{
			return Planned->PointsM;
		}
		const FEvsRiverDef* Def = Ctx.Doc.Sketch.Rivers.FindByPredicate([&RiverId](const FEvsRiverDef& R) { return R.Id == RiverId; });
		return Def ? Def->Points : TArray<FVector2D>();
	}

	// ---------------- CHK-03：町を動かす ----------------
	bool TownPassesFullCheck(const FEvsWorldDoc& Doc, const FString& TownId, const FVector2D& NewCenter)
	{
		FEvsWorldDoc Work = Doc;
		FString Error;
		if (!EvsWorldEdit::MoveTown(Work, TownId, NewCenter, Error))
		{
			return false;
		}
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Work, EvsWorldGen::BuildPlan(Work));
		return !HasErrorFor(Issues, { TEXT("CHK-03") }, TownId);
	}

	// 安い判定の 1 つ：町の円とまわり 20m に、入れない水があるか（CHK-03 と同じ点・同じならし方。川と街道だけは入れず、全検査に任せる）。
	// これが無いと、湖にかかる候補だけで全検査の回数を使い切ってしまう。
	bool IsPadInWater(FContext& Ctx, const FEvsGenTownPad& Pad)
	{
		constexpr double StepM = 10.0;
		constexpr double MarginM = 20.0;	// EvsWorldCheck.cpp の SiteWaterMarginM と同じ値
		const FEvsMaskTerrain* MaskTerrain = Ctx.Base().GetMaskTerrain();
		const double RangeM = Pad.RadiusM + MarginM;
		const int32 Reach = MaskTerrain ? FMath::FloorToInt32(RangeM / StepM) : -1;
		for (int32 I = -Reach; I <= Reach; ++I)
		{
			for (int32 J = -Reach; J <= Reach; ++J)
			{
				const FVector2D Offset(I * StepM, J * StepM);
				const double Distance = Offset.Size();
				if (Distance > RangeM)
				{
					continue;
				}
				const FVector2D P = Pad.CenterM + Offset;
				double GroundM = Pad.GroundHeightAt(P);
				if (Distance > Pad.RadiusM)
				{
					GroundM = FMath::Lerp(GroundM, Ctx.Base().BaseHeight(P.X, P.Y), FMath::SmoothStep(0.0, 1.0, (Distance - Pad.RadiusM) / EvsWorldGen::PadBlendM));
				}
				if (MaskTerrain->IsBlockedWaterAt(P.X, P.Y, GroundM))
				{
					return true;
				}
			}
		}
		return false;
	}

	// 近く（400m 以内）から探す。見つかって候補を足したら true。
	bool SuggestTownNear(FContext& Ctx, const FEvsCheckIssue& Issue, TArray<FEvsFixSuggestion>& Out)
	{
		const FEvsWorldDoc& Doc = Ctx.Doc;
		const FEvsTownDef* Town = Doc.FindTown(Issue.TargetId);
		if (!Town)
		{
			return false;
		}
		const double Half = Doc.World.SizeM * 0.5;
		const double R = Town->RadiusM;

		// 基準面の当てはめに使う町（位置だけ変える）。建物などは持たせない。
		FEvsTownDef Probe;
		Probe.Id = Town->Id;
		Probe.YawDeg = Town->YawDeg;
		Probe.RadiusM = Town->RadiusM;
		Probe.Layout = Town->Layout;
		Probe.Seed = Town->Seed;

		int32 FullChecks = 0;
		TArray<FVector2D> Ring;
		for (int32 K = 1; K * TownStepM <= TownMaxM + 1.0e-9; ++K)
		{
			MakeRing(Town->Center, K * TownStepM, TownStepM, Ring);
			for (const FVector2D& Raw : Ring)
			{
				const FVector2D C = EvsWorldDocOps::QuantizePoint(Raw);

				// 安い判定（CHK-03 の規則のうち、基準面・川・町どうし・保護範囲・世界の端）。通らなければ全検査をしない。
				const double Margin = R + SiteWorldMarginM;
				if (FMath::Abs(C.X) + Margin > Half || FMath::Abs(C.Y) + Margin > Half)
				{
					continue;
				}
				bool bOk = true;
				for (const FEvsTownDef& Other : Doc.Towns)
				{
					if (Other.Id != Town->Id && FVector2D::Distance(C, Other.Center) < R + Other.RadiusM + SiteTownGapM)
					{
						bOk = false;
						break;
					}
				}
				if (!bOk)
				{
					continue;
				}
				for (const FEvsRiverDef& River : Doc.Sketch.Rivers)
				{
					if (DistPointToPolyline(C, RiverLine(Ctx, River.Id)) < R + River.WidthM * 0.5 + SiteRiverMarginM)
					{
						bOk = false;
						break;
					}
				}
				if (!bOk)
				{
					continue;
				}
				for (const FEvsProtectArea& Area : Doc.Protect.Areas)
				{
					if (Area.KeepTerrain && CircleIntersectsPolygon(C, R + SiteBlendM, Area.Polygon))
					{
						bOk = false;
						break;
					}
				}
				if (!bOk)
				{
					continue;
				}
				Probe.Center = C;
				const FEvsGenTownPad Pad = EvsWorldGen::FitTownPad(Ctx.Base(), Probe);
				if ((Pad.TerraceCount < 2 && Pad.MeanSlope > SiteMeanSlopeMax) || Pad.MaxCutFillM > EvsWorldGen::SiteCutFillLimitM(Pad.TerraceCount) || Pad.MaxTerraceWallM > EvsWorldGen::TerraceWallMaxM)
				{
					continue;
				}
				if (IsPadInWater(Ctx, Pad))
				{
					continue;
				}

				// 安い判定を通った候補だけ、全検査（上限つき）。
				if (FullChecks >= TownFullCheckCap)
				{
					return false;
				}
				++FullChecks;
				if (TownPassesFullCheck(Doc, Town->Id, C))
				{
					FEvsFixSuggestion Fix;
					Fix.CheckId = Issue.CheckId;
					Fix.TargetId = Town->Id;
					Fix.Kind = TEXT("MoveTown");
					Fix.Position = C;
					Fix.Label = TEXT("候補の位置へ動かす");
					Fix.Description = FString::Printf(TEXT("町「%s」を、いまの位置から %.0fm 離れた (%.1f, %.1f) へ動かすと、町の立地の検査（CHK-03）に合格します"),
						*Town->Name, FVector2D::Distance(C, Town->Center), C.X, C.Y);
					Out.Add(Fix);
					return true;
				}
			}
		}
		return false;
	}

	// 広い範囲から探す（近くに合格する位置が無かったとき）。32m 刻みで最大 2000m。
	// 分類つきの世界では、中心の分類が平地・森・砂地で、水から 64m・山から 120m 以上（地図画像の取り込みが札を寄せる条件と同じ）。
	constexpr double WideStepM = 32.0;
	constexpr double WideMaxM = 2000.0;
	constexpr double WideTownGapM = 330.0;		// ほかの町の中心から（半径の和 + 100m と、この値の大きいほう）
	constexpr double WideWaterMinM = 64.0;
	constexpr double WideMountMinM = 120.0;
	constexpr double CoastNearM = 150.0;		// 海ぞいの好み：海までこの距離を最もよいとする
	constexpr double CoastScanM = 600.0;

	// 中心 (X, Y) から Pred を満たす画素までの距離［m］（MaxM までを、Stride 画素おきに探す。無ければ MaxM）。
	double MaskDistanceM(const FEvsTerrainMask& Mask, double CellM, double HalfM, double X, double Y, double MaxM, int32 Stride, TFunctionRef<bool(EEvsTerrainClass)> Pred)
	{
		const int32 Col = FMath::FloorToInt((Y + HalfM) / CellM);
		const int32 Row = FMath::FloorToInt((HalfM - X) / CellM);
		const int32 Reach = FMath::CeilToInt(MaxM / CellM);
		double Best = MaxM;
		for (int32 DY = -Reach; DY <= Reach; DY += Stride)
		{
			for (int32 DX = -Reach; DX <= Reach; DX += Stride)
			{
				const double D = FMath::Sqrt(static_cast<double>(DX * DX + DY * DY)) * CellM;
				if (D < Best && Pred(Mask.Get(Col + DX, Row + DY)))
				{
					Best = D;
				}
			}
		}
		return Best;
	}

	bool SuggestTownWide(FContext& Ctx, const FEvsCheckIssue& Issue, TArray<FEvsFixSuggestion>& Out)
	{
		const FEvsWorldDoc& Doc = Ctx.Doc;
		const FEvsTownDef* Town = Doc.FindTown(Issue.TargetId);
		if (!Town)
		{
			return false;
		}
		const double Half = Doc.World.SizeM * 0.5;
		const double R = Town->RadiusM;
		const EEvsTownSitePref Pref = Ctx.Prefs.Contains(Town->Id) ? Ctx.Prefs[Town->Id] : EEvsTownSitePref::None;
		const FEvsTerrainMask* Mask = (Doc.TerrainMaskData.IsValid() && Doc.TerrainMaskData->Width > 0) ? Doc.TerrainMaskData.Get() : nullptr;
		const double CellM = Mask ? Doc.World.SizeM / static_cast<double>(Mask->Width) : 1.0;

		FEvsTownDef Probe;
		Probe.Id = Town->Id;
		Probe.YawDeg = Town->YawDeg;
		Probe.RadiusM = Town->RadiusM;
		Probe.Layout = Town->Layout;
		Probe.Seed = Town->Seed;

		struct FCandidate { FVector2D Pos; double Cost; };
		TArray<FCandidate> Candidates;
		TArray<FVector2D> Ring;
		for (int32 K = 1; K * WideStepM <= WideMaxM + 1.0e-9; ++K)
		{
			MakeRing(Town->Center, K * WideStepM, WideStepM, Ring);
			for (const FVector2D& Raw : Ring)
			{
				const FVector2D C = EvsWorldDocOps::QuantizePoint(Raw);
				const double Margin = R + SiteWorldMarginM;
				if (FMath::Abs(C.X) + Margin > Half || FMath::Abs(C.Y) + Margin > Half)
				{
					continue;
				}
				bool bOk = true;
				for (const FEvsTownDef& Other : Doc.Towns)
				{
					if (Other.Id != Town->Id && FVector2D::Distance(C, Other.Center) < FMath::Max(WideTownGapM, R + Other.RadiusM + SiteTownGapM))
					{
						bOk = false;
						break;
					}
				}
				for (const FEvsRiverDef& River : Doc.Sketch.Rivers)
				{
					bOk = bOk && DistPointToPolyline(C, RiverLine(Ctx, River.Id)) >= R + River.WidthM * 0.5 + SiteRiverMarginM;
				}
				for (const FEvsProtectArea& Area : Doc.Protect.Areas)
				{
					bOk = bOk && !(Area.KeepTerrain && CircleIntersectsPolygon(C, R + SiteBlendM, Area.Polygon));
				}
				if (!bOk)
				{
					continue;
				}
				double SeaM = CoastScanM;
				if (Mask)
				{
					const int32 Col = FMath::FloorToInt((C.Y + Half) / CellM);
					const int32 Row = FMath::FloorToInt((Half - C.X) / CellM);
					const EEvsTerrainClass Under = Mask->Get(Col, Row);
					if (Under != EEvsTerrainClass::Plain && Under != EEvsTerrainClass::Forest && Under != EEvsTerrainClass::Sand)
					{
						continue;
					}
					const auto IsWater = [](EEvsTerrainClass Class) { return Class == EEvsTerrainClass::Sea || Class == EEvsTerrainClass::Lake; };
					const auto IsMount = [](EEvsTerrainClass Class) { return Class == EEvsTerrainClass::Mountain || Class == EEvsTerrainClass::HighMountain; };
					if (MaskDistanceM(*Mask, CellM, Half, C.X, C.Y, WideWaterMinM, 1, IsWater) < WideWaterMinM
						|| MaskDistanceM(*Mask, CellM, Half, C.X, C.Y, WideMountMinM, 1, IsMount) < WideMountMinM)
					{
						continue;
					}
					if (Pref == EEvsTownSitePref::Coast)
					{
						SeaM = MaskDistanceM(*Mask, CellM, Half, C.X, C.Y, CoastScanM, 2, [](EEvsTerrainClass Class) { return Class == EEvsTerrainClass::Sea; });
					}
				}
				Probe.Center = C;
				const FEvsGenTownPad Pad = EvsWorldGen::FitTownPad(Ctx.Base(), Probe);
				if ((Pad.TerraceCount < 2 && Pad.MeanSlope > SiteMeanSlopeMax) || Pad.MaxCutFillM > EvsWorldGen::SiteCutFillLimitM(Pad.TerraceCount) || Pad.MaxTerraceWallM > EvsWorldGen::TerraceWallMaxM)
				{
					continue;
				}
				if (IsPadInWater(Ctx, Pad))
				{
					continue;
				}
				double Cost = FVector2D::Distance(C, Town->Center);
				if (Pref == EEvsTownSitePref::Coast)
				{
					Cost += 3.0 * FMath::Max(0.0, SeaM - CoastNearM);
				}
				else if (Pref == EEvsTownSitePref::High)
				{
					Cost -= 2.0 * Ctx.Base().BaseHeight(C.X, C.Y);
				}
				Candidates.Add({ C, Cost });
			}
		}
		// 費用の小さい順（同じ費用は位置の順）。上位から全検査（上限つき）。
		Candidates.Sort([](const FCandidate& A, const FCandidate& B)
		{
			return A.Cost != B.Cost ? A.Cost < B.Cost : (A.Pos.X != B.Pos.X ? A.Pos.X < B.Pos.X : A.Pos.Y < B.Pos.Y);
		});
		for (int32 I = 0; I < Candidates.Num() && I < TownFullCheckCap; ++I)
		{
			if (!TownPassesFullCheck(Doc, Town->Id, Candidates[I].Pos))
			{
				continue;
			}
			FEvsFixSuggestion Fix;
			Fix.CheckId = Issue.CheckId;
			Fix.TargetId = Town->Id;
			Fix.Kind = TEXT("MoveTown");
			Fix.Position = Candidates[I].Pos;
			Fix.Label = TEXT("候補の位置へ動かす（広い範囲から）");
			const TCHAR* PrefText = Pref == EEvsTownSitePref::Coast ? TEXT("（海ぞいを優先）") : Pref == EEvsTownSitePref::High ? TEXT("（標高の高い所を優先）") : TEXT("");
			Fix.Description = FString::Printf(TEXT("町「%s」の近くに合格する位置が無いので、広い範囲（最大 %.0fm）から探し、いまの位置から %.0fm 離れた (%.1f, %.1f) へ動かすと、町の立地の検査（CHK-03）に合格します%s"),
				*Town->Name, WideMaxM, FVector2D::Distance(Fix.Position, Town->Center), Fix.Position.X, Fix.Position.Y, PrefText);
			Out.Add(Fix);
			return true;
		}
		return false;
	}

	void SuggestTown(FContext& Ctx, const FEvsCheckIssue& Issue, TArray<FEvsFixSuggestion>& Out)
	{
		// 好みのある町は、近くに合格する位置があっても、広い範囲から好みに合う位置を探す。
		const bool bPreferred = Ctx.Prefs.Contains(Issue.TargetId) && Ctx.Prefs[Issue.TargetId] != EEvsTownSitePref::None;
		if (bPreferred)
		{
			if (SuggestTownWide(Ctx, Issue, Out))
			{
				return;
			}
		}
		if (!SuggestTownNear(Ctx, Issue, Out) && !bPreferred)
		{
			SuggestTownWide(Ctx, Issue, Out);
		}
	}

	// ---------------- CHK-04：区画不足 → 半径 ----------------
	void SuggestRadius(FContext& Ctx, const FEvsCheckIssue& Issue, TArray<FEvsFixSuggestion>& Out)
	{
		const FEvsTownDef* Town = Ctx.Doc.FindTown(Issue.TargetId);
		if (!Town || Ctx.Plan().Unplaced.FindRef(Town->Id) <= 0)
		{
			return;
		}
		// 計画の概算から始め、足りなければ少しずつ広げて、置けることを確かめる。
		double Suggested = Ctx.Plan().SuggestedRadiusM.FindRef(Town->Id);
		double Radius = FMath::CeilToDouble(FMath::Max(Suggested, Town->RadiusM * RadiusGrowth));
		for (int32 Try = 0; Try < RadiusRetry; ++Try)
		{
			FEvsWorldDoc Work = Ctx.Doc;
			Work.FindTown(Town->Id)->RadiusM = EvsWorldDocOps::QuantizeLength(Radius);
			if (EvsWorldGen::BuildPlan(Work).Unplaced.FindRef(Town->Id) <= 0)
			{
				FEvsFixSuggestion Fix;
				Fix.CheckId = Issue.CheckId;
				Fix.TargetId = Town->Id;
				Fix.Kind = TEXT("SetRadius");
				Fix.RadiusM = EvsWorldDocOps::QuantizeLength(Radius);
				Fix.Label = TEXT("半径を広げる");
				Fix.Description = FString::Printf(TEXT("町「%s」の半径を %.0fm から %.0fm に広げると、指定の数の建物を置けます"), *Town->Name, Town->RadiusM, Fix.RadiusM);
				Out.Add(Fix);
				return;
			}
			Radius = FMath::CeilToDouble(Radius * RadiusGrowth);
		}
	}

	// ---------------- CHK-04：固定建物が範囲外 → manual へ ----------------
	void SuggestMakeManual(FContext& Ctx, const FEvsCheckIssue& Issue, TArray<FEvsFixSuggestion>& Out, TMap<FString, int32>& OutIndexByTown)
	{
		// 「半径からのはみ出し」の誤りだけを対象にする（重なりなど、ほかの CHK-04 は対象外）。
		if (!Issue.Message.Contains(TEXT("はみ出")))
		{
			return;
		}
		const FEvsBuildingDef* Def = Ctx.Doc.FindBuilding(Issue.TargetId);
		if (!Def || Def->Placement != EEvsPlacement::WorldFixed)
		{
			return;
		}
		const FEvsTownDef* Town = nullptr;
		for (const FEvsTownDef& Candidate : Ctx.Doc.Towns)
		{
			if (Candidate.Buildings.ContainsByPredicate([Def](const FEvsBuildingDef& B) { return B.Id == Def->Id; }))
			{
				Town = &Candidate;
				break;
			}
		}
		if (!Town)
		{
			return;
		}
		if (const int32* Existing = OutIndexByTown.Find(Town->Id))
		{
			Out[*Existing].BuildingIds.AddUnique(Def->Id);
		}
		else
		{
			FEvsFixSuggestion Fix;
			Fix.CheckId = Issue.CheckId;
			Fix.TargetId = Town->Id;
			Fix.Kind = TEXT("MakeManual");
			Fix.BuildingIds.Add(Def->Id);
			Fix.Label = TEXT("町に追従させる（manual に変える）");
			OutIndexByTown.Add(Town->Id, Out.Num());
			Out.Add(Fix);
		}
	}

	void FinishMakeManualText(const FEvsWorldDoc& Doc, FEvsFixSuggestion& Fix)
	{
		const FEvsTownDef* Town = Doc.FindTown(Fix.TargetId);
		Fix.Description = FString::Printf(TEXT("町「%s」の半径の外にある世界固定の建物（%s）を、町に追従する手置き（manual）に変えます。位置は今のままで、町を動かすと一緒に動きます。半径の外のままなので、そのあと建物を町の中へ動かしてください"),
			Town ? *Town->Name : *Fix.TargetId, *FString::Join(Fix.BuildingIds, TEXT("、")));
	}

	// ---------------- CHK-05・CHK-06：建物を動かす ----------------
	bool BuildingPassesFullCheck(const FEvsWorldDoc& Doc, const FString& BuildingId, const FVector2D& LocalPos, double LocalYawDeg)
	{
		FEvsWorldDoc Work = Doc;
		FString Error;
		if (!EvsWorldEdit::MoveBuilding(Work, BuildingId, LocalPos, LocalYawDeg, Error))
		{
			return false;
		}
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Work, EvsWorldGen::BuildPlan(Work));
		return !HasErrorFor(Issues, { TEXT("CHK-04"), TEXT("CHK-05"), TEXT("CHK-06") }, BuildingId);
	}

	void SuggestBuilding(FContext& Ctx, const FEvsCheckIssue& Issue, TArray<FEvsFixSuggestion>& Out)
	{
		const FEvsWorldDoc& Doc = Ctx.Doc;
		const FEvsBuildingDef* Def = Doc.FindBuilding(Issue.TargetId);	// 自動の建物（文書に無い）は動かせないので候補なし
		if (!Def)
		{
			return;
		}
		const FEvsTownDef* Town = nullptr;
		for (const FEvsTownDef& Candidate : Doc.Towns)
		{
			if (Candidate.Buildings.ContainsByPredicate([Def](const FEvsBuildingDef& B) { return B.Id == Def->Id; }))
			{
				Town = &Candidate;
				break;
			}
		}
		if (!Town)
		{
			return;
		}
		const bool bFixed = Def->Placement == EEvsPlacement::WorldFixed;
		const FVector2D StartLocal = bFixed ? EvsWorldDocOps::WorldToTown(*Town, Def->WorldPos) : Def->LocalPos;
		const double YawLocal = EvsWorldDocOps::QuantizeAngle(bFixed ? Def->WorldYawDeg - Town->YawDeg : Def->LocalYawDeg);

		const FVector Size = EvsWorldDocOps::BuildingSizeM(Def->Type);
		const double HalfDiag = 0.5 * FMath::Sqrt(Size.X * Size.X + Size.Y * Size.Y);

		// 手置き・世界固定のほかの建物（自動の建物は、並べ直されるので避けなくてよい）の町座標と外接円の半径。
		struct FOther { FVector2D Local; double HalfDiag; };
		TArray<FOther> Others;
		for (const FEvsBuildingDef& B : Town->Buildings)
		{
			if (B.Id == Def->Id || B.Placement == EEvsPlacement::Auto)
			{
				continue;
			}
			const FVector S = EvsWorldDocOps::BuildingSizeM(B.Type);
			Others.Add({ B.Placement == EEvsPlacement::WorldFixed ? EvsWorldDocOps::WorldToTown(*Town, B.WorldPos) : B.LocalPos,
				0.5 * FMath::Sqrt(S.X * S.X + S.Y * S.Y) });
		}

		int32 FullChecks = 0;
		TArray<FVector2D> Ring;
		for (int32 K = 1; K * BuildingStepM <= BuildingMaxM + 1.0e-9; ++K)
		{
			MakeRing(StartLocal, K * BuildingStepM, BuildingStepM, Ring);
			for (const FVector2D& Raw : Ring)
			{
				const FVector2D P = EvsWorldDocOps::QuantizePoint(Raw);

				// 安い判定：外接円が町の半径の内側にあり、手置きのほかの建物の外接円と離れている（少し控えめな判定）。
				if (P.Size() + HalfDiag > Town->RadiusM)
				{
					continue;
				}
				bool bOk = true;
				for (const FOther& Other : Others)
				{
					if (FVector2D::Distance(P, Other.Local) < HalfDiag + Other.HalfDiag)
					{
						bOk = false;
						break;
					}
				}
				if (!bOk)
				{
					continue;
				}

				if (FullChecks >= BuildingFullCheckCap)
				{
					return;
				}
				++FullChecks;
				if (BuildingPassesFullCheck(Doc, Def->Id, P, YawLocal))
				{
					FEvsFixSuggestion Fix;
					Fix.CheckId = Issue.CheckId;
					Fix.TargetId = Def->Id;
					Fix.Kind = TEXT("MoveBuilding");
					Fix.Position = P;
					Fix.YawDeg = YawLocal;
					Fix.Label = TEXT("候補の位置へ動かす");
					Fix.Description = FString::Printf(TEXT("建物 %s を、いまの位置から %.0fm 離れた町座標 (%.1f, %.1f) へ動かすと、検査（CHK-04・05・06）に合格します（向きは変えません。手置き［manual］になります）"),
						*Def->Id, FVector2D::Distance(P, StartLocal), P.X, P.Y);
					Out.Add(Fix);
					return;
				}
			}
		}
	}

	// ---------------- CHK-08：橋の渡河点 ----------------
	// 経路の向き：町の中心（と経由点）をつないだ折れ線のうち、点 P に最も近い線分の向き。
	FVector2D RouteDirectionAt(const FEvsWorldDoc& Doc, const FEvsConnectionDef& Connection, const FVector2D& P)
	{
		const FEvsTownDef* From = Doc.FindTown(Connection.FromTown);
		FVector2D EndM;
		TArray<FVector2D> Route;
		if (From) { Route.Add(From->Center); }
		Route.Append(Connection.Waypoints);
		if (EvsWorldDocOps::ConnectionEndM(Doc, Connection, EndM)) { Route.Add(EndM); }
		double Best = TNumericLimits<double>::Max();
		FVector2D Dir = FVector2D::ZeroVector;
		for (int32 I = 1; I < Route.Num(); ++I)
		{
			const double D = DistPointToSegment(P, Route[I - 1], Route[I]);
			if (D < Best)
			{
				Best = D;
				Dir = (Route[I] - Route[I - 1]).GetSafeNormal();
			}
		}
		return Dir;
	}

	void SuggestBridge(FContext& Ctx, const FEvsCheckIssue& Issue, TArray<FEvsFixSuggestion>& Out)
	{
		const FEvsWorldDoc& Doc = Ctx.Doc;
		const FEvsConnectionDef* Connection = Doc.Roads.Connections.FindByPredicate([&Issue](const FEvsConnectionDef& C) { return C.Id == Issue.TargetId; });
		if (!Connection || !Issue.bHasLocation)
		{
			return;
		}
		// 同じ川（検査の「関係する ID」にある川）。
		const FEvsRiverDef* RiverDef = nullptr;
		for (const FString& Related : Issue.RelatedIds)
		{
			RiverDef = Doc.Sketch.Rivers.FindByPredicate([&Related](const FEvsRiverDef& R) { return R.Id == Related; });
			if (RiverDef)
			{
				break;
			}
		}
		if (!RiverDef)
		{
			return;
		}
		const TArray<FVector2D> Line = RiverLine(Ctx, RiverDef->Id);
		if (Line.Num() < 2)
		{
			return;
		}

		// 中心線の道のり。いまの渡河点に最も近い位置の道のりを S0 とする。
		TArray<double> Cum;
		Cum.Add(0.0);
		for (int32 I = 1; I < Line.Num(); ++I)
		{
			Cum.Add(Cum.Last() + FVector2D::Distance(Line[I - 1], Line[I]));
		}
		const FVector2D Current = Issue.LocationM;
		double BestDist = TNumericLimits<double>::Max();
		double S0 = 0.0;
		for (int32 I = 1; I < Line.Num(); ++I)
		{
			const FVector2D AB = Line[I] - Line[I - 1];
			const double LengthSq = AB.SizeSquared();
			const double T = LengthSq > 0.0 ? FMath::Clamp(FVector2D::DotProduct(Current - Line[I - 1], AB) / LengthSq, 0.0, 1.0) : 0.0;
			const double D = FVector2D::Distance(Current, Line[I - 1] + AB * T);
			if (D < BestDist)
			{
				BestDist = D;
				S0 = Cum[I - 1] + T * FMath::Sqrt(LengthSq);
			}
		}

		auto PointAt = [&](double S, FVector2D& OutP, FVector2D& OutTangent)
		{
			S = FMath::Clamp(S, 0.0, Cum.Last());
			int32 Seg = 1;
			while (Seg < Line.Num() - 1 && Cum[Seg] < S)
			{
				++Seg;
			}
			const FVector2D AB = Line[Seg] - Line[Seg - 1];
			const double Len = Cum[Seg] - Cum[Seg - 1];
			const double T = Len > 0.0 ? FMath::Clamp((S - Cum[Seg - 1]) / Len, 0.0, 1.0) : 0.0;
			OutP = Line[Seg - 1] + AB * T;
			OutTangent = AB.GetSafeNormal();
		};

		const double Half = Doc.World.SizeM * 0.5 - BridgeWorldEdgeM;
		const double CosMax = FMath::Cos(FMath::DegreesToRadians(BridgeAngleMinDeg));	// 川との角度 60〜120 度 ⇔ |cos| ≤ cos 60 度
		struct FBridgeCandidate { FVector2D Point; double Dist; };
		TArray<FBridgeCandidate> Candidates;
		for (double Offset = -BridgeSearchM; Offset <= BridgeSearchM + 1.0e-9; Offset += BridgeSampleStepM)
		{
			const double S = S0 + Offset;
			if (S < 0.0 || S > Cum.Last())
			{
				continue;
			}
			FVector2D P, Tangent;
			PointAt(S, P, Tangent);
			if (FMath::Abs(P.X) > Half || FMath::Abs(P.Y) > Half)
			{
				continue;
			}
			const FVector2D Dir = RouteDirectionAt(Doc, *Connection, P);
			if (Dir.IsNearlyZero() || Tangent.IsNearlyZero())
			{
				continue;
			}
			const double CosA = FMath::Abs(FVector2D::DotProduct(Tangent, Dir));
			if (CosA > CosMax)
			{
				continue;
			}
			const double SinA = FMath::Sqrt(FMath::Max(0.0, 1.0 - CosA * CosA));
			if (SinA < 1.0e-6 || RiverDef->WidthM / SinA + BridgeAbutmentM > BridgeLengthMaxM)
			{
				continue;
			}
			const double D = FVector2D::Distance(P, Current);
			if (D < BridgeMinMoveM)
			{
				continue;
			}
			Candidates.Add({ P, D });
		}
		// 近い順に、その位置へ橋を固定して全検査を回し、この川の CHK-08 が消える最初の点を候補にする（04「条件を満たす最も近い渡河点」。DEC-169）。
		Candidates.StableSort([](const FBridgeCandidate& L, const FBridgeCandidate& R) { return L.Dist < R.Dist; });
		TArray<FVector2D> Tried;
		for (const FBridgeCandidate& Candidate : Candidates)
		{
			const FVector2D Q = EvsWorldDocOps::QuantizePoint(Candidate.Point);
			if (Tried.ContainsByPredicate([&Q](const FVector2D& T) { return FVector2D::Distance(T, Q) < BridgeMinMoveM; }))
			{
				continue;	// 試した点のすぐ近くは、ほぼ同じ結果になるので試さない
			}
			if (Tried.Num() >= BridgeFullCheckCap)
			{
				return;
			}
			Tried.Add(Q);
			FEvsWorldDoc Work = Doc;
			FString Error;
			if (!EvsWorldEdit::SetBridgeAt(Work, Connection->Id, Q, Error))
			{
				continue;
			}
			const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Work, EvsWorldGen::BuildPlan(Work));
			const bool bStillFails = Issues.ContainsByPredicate([&](const FEvsCheckIssue& I)
			{
				return I.Severity == EEvsCheckSeverity::Error && I.CheckId == TEXT("CHK-08") && I.TargetId == Connection->Id && I.RelatedIds.Contains(RiverDef->Id);
			});
			if (bStillFails)
			{
				continue;
			}
			FEvsFixSuggestion Fix;
			Fix.CheckId = Issue.CheckId;
			Fix.TargetId = Connection->Id;
			Fix.Kind = TEXT("FixBridgeAt");
			Fix.Position = Q;
			Fix.Label = TEXT("橋の位置をここに固定する");
			Fix.Description = FString::Printf(TEXT("街道 %s が川「%s」を渡る所を、いまの位置から %.0fm 離れた (%.1f, %.1f) に固定すると、橋の検査（CHK-08）に合格します"),
				*Connection->Id, *RiverDef->Name, FVector2D::Distance(Q, Current), Q.X, Q.Y);
			Out.Add(Fix);
			return;
		}
	}
}

TArray<FEvsFixSuggestion> EvsWorldFix::Suggest(const FEvsWorldDoc& Doc, const TArray<FEvsCheckIssue>& Issues)
{
	return Suggest(Doc, Issues, TMap<FString, EEvsTownSitePref>());
}

TArray<FEvsFixSuggestion> EvsWorldFix::Suggest(const FEvsWorldDoc& Doc, const TArray<FEvsCheckIssue>& Issues, const TMap<FString, EEvsTownSitePref>& Prefs)
{
	TArray<FEvsFixSuggestion> Out;
	EvsWorldFixImpl::FContext Ctx(Doc);
	Ctx.Prefs = Prefs;
	TSet<FString> Done;	// 「種類|対象」を一度出したら、同じものは出さない
	TMap<FString, int32> ManualIndexByTown;

	auto First = [&Done](const TCHAR* Kind, const FString& Target)
	{
		bool bAlready = false;
		Done.Add(FString(Kind) + TEXT("|") + Target, &bAlready);
		return !bAlready;
	};

	// 町の立地（CHK-03）が誤りの町の建物には、建物の候補を探さない（町を候補の位置へ動かせば建物も一緒に動く）。
	// 町を川の上へ動かしたとき、建物ごとに最大 24 回の全体の検査が走り、候補を出すのに 9 分かかった（受入 S4。DEC-142）。
	TSet<FString> MisplacedTowns;
	for (const FEvsCheckIssue& Issue : Issues)
	{
		if (Issue.Severity == EEvsCheckSeverity::Error && Issue.CheckId == TEXT("CHK-03"))
		{
			MisplacedTowns.Add(Issue.TargetId);
		}
	}
	auto TownOfBuilding = [&Doc](const FString& BuildingId)
	{
		FString TownId;
		if (BuildingId.Split(TEXT("/"), &TownId, nullptr))
		{
			return TownId;	// 計画の自動の建物「町ID/AUTO-番号」
		}
		for (const FEvsTownDef& Town : Doc.Towns)
		{
			if (Town.Buildings.ContainsByPredicate([&BuildingId](const FEvsBuildingDef& B) { return B.Id == BuildingId; }))
			{
				return Town.Id;
			}
		}
		return FString();
	};

	for (const FEvsCheckIssue& Issue : Issues)
	{
		if (Issue.Severity != EEvsCheckSeverity::Error)
		{
			continue;
		}
		if (Issue.CheckId == TEXT("CHK-03"))
		{
			if (First(TEXT("MoveTown"), Issue.TargetId))
			{
				EvsWorldFixImpl::SuggestTown(Ctx, Issue, Out);
			}
		}
		else if (Issue.CheckId == TEXT("CHK-04"))
		{
			if (Doc.FindTown(Issue.TargetId))
			{
				if (First(TEXT("SetRadius"), Issue.TargetId))
				{
					EvsWorldFixImpl::SuggestRadius(Ctx, Issue, Out);
				}
			}
			else
			{
				EvsWorldFixImpl::SuggestMakeManual(Ctx, Issue, Out, ManualIndexByTown);
			}
		}
		else if (Issue.CheckId == TEXT("CHK-05") || Issue.CheckId == TEXT("CHK-06"))
		{
			if (!MisplacedTowns.Contains(TownOfBuilding(Issue.TargetId)) && First(TEXT("MoveBuilding"), Issue.TargetId))
			{
				EvsWorldFixImpl::SuggestBuilding(Ctx, Issue, Out);
			}
		}
		else if (Issue.CheckId == TEXT("CHK-08"))
		{
			if (First(TEXT("FixBridgeAt"), Issue.TargetId))
			{
				EvsWorldFixImpl::SuggestBridge(Ctx, Issue, Out);
			}
		}
		// CHK-07 ほか：候補を出さない。
	}

	// 保護範囲との競合（04「不合格のときの動き」の表）：関係する ID の保護範囲ごとに、競合した決まりだけを外す候補（DEC-154）。
	for (const FEvsCheckIssue& Issue : Issues)
	{
		if (Issue.Severity != EEvsCheckSeverity::Error || !Issue.Message.Contains(TEXT("保護範囲")))
		{
			continue;
		}
		const TCHAR* Flag = Issue.Message.Contains(TEXT("地形を残す")) ? TEXT("KeepTerrain")
			: Issue.Message.Contains(TEXT("建物を置けない")) ? TEXT("NoBuilding")
			: Issue.Message.Contains(TEXT("道を通せない")) ? TEXT("NoRoad") : nullptr;
		if (!Flag)
		{
			continue;
		}
		for (const FString& Related : Issue.RelatedIds)
		{
			const FEvsProtectArea* Area = Doc.Protect.Areas.FindByPredicate([&Related](const FEvsProtectArea& A) { return A.Id == Related; });
			if (!Area || !First(TEXT("ClearProtect"), Related + TEXT("|") + Flag))
			{
				continue;
			}
			FEvsFixSuggestion Fix;
			Fix.CheckId = Issue.CheckId;
			Fix.TargetId = Area->Id;
			Fix.Kind = TEXT("ClearProtect");
			Fix.ProtectFlag = Flag;
			const TCHAR* FlagName = FCString::Strcmp(Flag, TEXT("KeepTerrain")) == 0 ? TEXT("地形を残す") : FCString::Strcmp(Flag, TEXT("NoBuilding")) == 0 ? TEXT("建物を置かない") : TEXT("道を通さない");
			Fix.Label = FString::Printf(TEXT("この保護を外す（「%s」の「%s」）"), *Area->Name, FlagName);
			Fix.Description = FString::Printf(TEXT("保護範囲 %s の「%s」の決まりだけを外します（範囲は残します）。%s と競合しています"), *Area->Id, FlagName, *Issue.TargetId);
			Out.Add(Fix);
		}
	}

	// 一覧がそろってから、説明の文を作る。
	for (FEvsFixSuggestion& Fix : Out)
	{
		if (Fix.Kind == TEXT("MakeManual"))
		{
			EvsWorldFixImpl::FinishMakeManualText(Doc, Fix);
		}
	}
	return Out;
}

bool EvsWorldFix::Apply(FEvsWorldDoc& Doc, const FEvsFixSuggestion& Fix, FString& OutError)
{
	if (Fix.Kind == TEXT("ClearProtect"))
	{
		EvsWorldEdit::FProtectSettings Settings;
		if (Fix.ProtectFlag == TEXT("KeepTerrain")) { Settings.KeepTerrain = false; }
		else if (Fix.ProtectFlag == TEXT("NoBuilding")) { Settings.NoBuilding = false; }
		else if (Fix.ProtectFlag == TEXT("NoRoad")) { Settings.NoRoad = false; }
		else
		{
			OutError = FString::Printf(TEXT("外す決まりが分かりません: %s"), *Fix.ProtectFlag);
			return false;
		}
		return EvsWorldEdit::SetProtectArea(Doc, Fix.TargetId, Settings, OutError);
	}
	if (Fix.Kind == TEXT("MoveTown"))
	{
		return EvsWorldEdit::MoveTown(Doc, Fix.TargetId, Fix.Position, OutError);
	}
	if (Fix.Kind == TEXT("MoveBuilding"))
	{
		return EvsWorldEdit::MoveBuilding(Doc, Fix.TargetId, Fix.Position, Fix.YawDeg, OutError);
	}
	if (Fix.Kind == TEXT("SetRadius"))
	{
		FEvsTownDef* Town = Doc.FindTown(Fix.TargetId);
		if (!Town)
		{
			OutError = FString::Printf(TEXT("町 %s がありません"), *Fix.TargetId);
			return false;
		}
		if (Fix.RadiusM <= 0.0)
		{
			OutError = TEXT("半径は 0 より大きくしてください");
			return false;
		}
		Town->RadiusM = EvsWorldDocOps::QuantizeLength(Fix.RadiusM);
		return true;
	}
	if (Fix.Kind == TEXT("MakeManual"))
	{
		// 先にすべて確かめ、1つでも成り立たなければ文書を変えない。
		TArray<FEvsBuildingDef*> Targets;
		TArray<FEvsTownDef*> Owners;
		for (const FString& BuildingId : Fix.BuildingIds)
		{
			FEvsTownDef* Town = nullptr;
			FEvsBuildingDef* Building = Doc.FindBuilding(BuildingId, &Town);
			if (!Building || !Town)
			{
				OutError = FString::Printf(TEXT("建物 %s がありません"), *BuildingId);
				return false;
			}
			if (Building->Placement != EEvsPlacement::WorldFixed)
			{
				OutError = FString::Printf(TEXT("建物 %s は世界固定ではありません"), *BuildingId);
				return false;
			}
			Targets.Add(Building);
			Owners.Add(Town);
		}
		if (Targets.Num() == 0)
		{
			OutError = TEXT("manual に変える建物がありません");
			return false;
		}
		for (int32 I = 0; I < Targets.Num(); ++I)
		{
			FEvsBuildingDef& B = *Targets[I];
			const FEvsTownDef& Town = *Owners[I];
			B.LocalPos = EvsWorldDocOps::QuantizePoint(EvsWorldDocOps::WorldToTown(Town, B.WorldPos));
			B.LocalYawDeg = EvsWorldDocOps::QuantizeAngle(B.WorldYawDeg - Town.YawDeg);
			B.Placement = EEvsPlacement::Manual;
			B.WorldPos = FVector2D::ZeroVector;
			B.WorldYawDeg = 0.0;
		}
		return true;
	}
	if (Fix.Kind == TEXT("FixBridgeAt"))
	{
		FEvsConnectionDef* Connection = Doc.Roads.Connections.FindByPredicate([&Fix](const FEvsConnectionDef& C) { return C.Id == Fix.TargetId; });
		if (!Connection)
		{
			OutError = FString::Printf(TEXT("接続 %s がありません"), *Fix.TargetId);
			return false;
		}
		Connection->HasBridgeAt = true;
		Connection->BridgeAt = EvsWorldDocOps::QuantizePoint(Fix.Position);
		return true;
	}
	OutError = FString::Printf(TEXT("知らない種類の修正候補です：%s"), *Fix.Kind);
	return false;
}
