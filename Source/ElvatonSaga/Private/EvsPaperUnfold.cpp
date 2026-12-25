#include "EvsPaperUnfold.h"

float EvsPaperUnfold::Ease(float T)
{
	T = FMath::Clamp(T, 0.f, 1.f);
	const float Inv = 1.f - T;
	return 1.f - Inv * Inv * Inv;	// 出だしが速い 3 次
}

void EvsPaperUnfold::Step(FEvsPaperUnfoldState& State, bool bWantOpen, float DeltaSec, const FEvsPaperUnfoldSettings& Settings)
{
	if (DeltaSec > 0.f)
	{
		const float Rate = DeltaSec / FMath::Max(0.01f, Settings.DurationSec);
		State.Progress = FMath::Clamp(State.Progress + (bWantOpen ? Rate : -Rate), 0.f, bWantOpen ? FMath::Clamp(Settings.OpenLimit, 0.f, 1.f) : 1.f);
		if (State.Progress > 0.f)
		{
			State.Clock += DeltaSec;
		}
	}
	if (State.Progress <= 0.f && !bWantOpen)
	{
		State.Phase = EEvsPaperUnfoldPhase::Closed;
		State.Clock = 0.f;
	}
	else if (State.Progress >= 1.f && bWantOpen)
	{
		State.Phase = EEvsPaperUnfoldPhase::Open;
	}
	else
	{
		State.Phase = bWantOpen ? EEvsPaperUnfoldPhase::Opening : EEvsPaperUnfoldPhase::Closing;
	}
}

FEvsPaperPose EvsPaperUnfold::MakePose(const FEvsPaperUnfoldState& State, const FEvsPaperUnfoldSettings& Settings)
{
	const float E = Ease(State.Progress);
	const float Phase = Settings.BreathPeriodSec > KINDA_SMALL_NUMBER ? State.Clock / Settings.BreathPeriodSec * 2.f * PI : 0.f;
	FEvsPaperPose Pose;
	Pose.Scale = Settings.RestHeight;
	Pose.OpenH = FMath::SmoothStep(0.05f, 0.6f, State.Progress);	// 先に縦へ広がり、
	Pose.OpenV = FMath::SmoothStep(0.35f, 1.f, State.Progress);		// あとから横へ広がる
	Pose.OffsetY = Settings.LiftFraction * Settings.RestHeight * (1.f - E);	// 下から持ち上がる
	Pose.YawDeg = Settings.TiltYawDeg * E + Settings.BreathDeg * 0.6f * FMath::Sin(Phase * 0.7f) * E;
	Pose.PitchDeg = Settings.TiltPitchDeg * (1.f + 2.f * (1.f - E)) + Settings.BreathDeg * FMath::Sin(Phase) * E;
	Pose.RollDeg = Settings.BreathDeg * 0.8f * FMath::Sin(Phase * 0.5f + 1.3f) * E;
	Pose.Dim = Settings.DimMax * E;
	return Pose;
}

namespace EvsPaperUnfoldDetail
{
	// 1 つの向き（縦の折り目なら横方向）の折れ線。Edges は、端・折り目・端の割合。At は、それぞれの所の（向きに沿った位置, 奥行き）。
	struct FFoldLine
	{
		TArray<double> Edges;
		TArray<FVector2D> At;
		double HalfDepth = 0.0;	// まん中から、いちばん手前の所までの奥行き

		FVector2D Find(double Ratio) const
		{
			int32 Index = 0;
			while (Index + 2 < Edges.Num() && Ratio > Edges[Index + 1])
			{
				++Index;
			}
			return FMath::Lerp(At[Index], At[Index + 1], (Ratio - Edges[Index]) / (Edges[Index + 1] - Edges[Index]));
		}
	};

	FFoldLine MakeFoldLine(const TArray<double>& Folds, double Length, double Open, double RestDeg)
	{
		FFoldLine Line;
		Line.Edges.Add(0.0);
		Line.Edges.Append(Folds);
		Line.Edges.Add(1.0);
		// 偶数の面は手前に残り、奇数の面は後ろへ重なった所（180 度）から回って出てくる。開ききっても、互い違いの傾きが残る。
		const double Rest = Folds.Num() > 0 ? FMath::DegreesToRadians(RestDeg) : 0.0;
		const double Even = Rest * Open;
		const double Odd = FMath::Lerp(UE_DOUBLE_PI, -Rest, Open);
		FVector2D Point = FVector2D::ZeroVector;
		FVector2D Low = Point;
		FVector2D High = Point;
		Line.At.Add(Point);
		for (int32 Index = 0; Index + 1 < Line.Edges.Num(); ++Index)
		{
			const double Angle = Index % 2 == 0 ? Even : Odd;
			Point += FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * ((Line.Edges[Index + 1] - Line.Edges[Index]) * Length);
			Line.At.Add(Point);
			Low = FVector2D::Min(Low, Point);
			High = FVector2D::Max(High, Point);
		}
		// いま見えている形のまん中を原点にする（たたんだ姿も画面のまん中に来る）。
		const FVector2D Middle = (Low + High) * 0.5;
		for (FVector2D& Each : Line.At)
		{
			Each -= Middle;
		}
		Line.HalfDepth = (High.Y - Low.Y) * 0.5;
		return Line;
	}

	// 紙全体の傾き。順に、面の中で回す（ロール）・上の縁を奥へ（ピッチ）・右の縁を奥へ（ヨー）。
	FVector Rotate(const FVector& P, const FEvsPaperPose& Pose)
	{
		const double Roll = FMath::DegreesToRadians(static_cast<double>(Pose.RollDeg));
		const double Pitch = FMath::DegreesToRadians(static_cast<double>(Pose.PitchDeg));
		const double Yaw = FMath::DegreesToRadians(static_cast<double>(Pose.YawDeg));
		const double Rx = P.X * FMath::Cos(Roll) - P.Y * FMath::Sin(Roll);
		const double Ry = P.X * FMath::Sin(Roll) + P.Y * FMath::Cos(Roll);
		const double Py = Ry * FMath::Cos(Pitch) + P.Z * FMath::Sin(Pitch);
		const double Pz = -Ry * FMath::Sin(Pitch) + P.Z * FMath::Cos(Pitch);
		return FVector(Rx * FMath::Cos(Yaw) - Pz * FMath::Sin(Yaw), Py, Rx * FMath::Sin(Yaw) + Pz * FMath::Cos(Yaw));
	}
}

FEvsPaperSurface EvsPaperUnfold::MakeSurface(const FEvsPaperShape& Shape, const FEvsPaperPose& Pose, const FEvsPaperUnfoldSettings& Settings, const FEvsPaperView& View)
{
	using namespace EvsPaperUnfoldDetail;
	FEvsPaperSurface Surface;
	Surface.Distance = FMath::Max(0.5, static_cast<double>(Settings.CameraDistance));
	Surface.OffsetY = Pose.OffsetY;
	if (Pose.Scale < 0.01f)
	{
		return Surface;
	}
	const FFoldLine Across = MakeFoldLine(Shape.FoldsV, Shape.Aspect, Pose.OpenV, Settings.FoldRestDegV);
	const FFoldLine Down = MakeFoldLine(Shape.FoldsH, 1.0, Pose.OpenH, Settings.FoldRestDegH);
	const double Size = Pose.Scale * View.Zoom;
	// 見ている所を画面のまん中へ。ずらしていなければ 0（たたんでいる途中も、まん中のまま）。
	const FVector Pivot(Across.Find(View.Center.X).X - Across.Find(0.5).X, Down.Find(View.Center.Y).X - Down.Find(0.5).X, 0.0);
	// いちばん手前の所が目に近づかないだけ、奥へ下げる（折り目が開くときに、画面からはみ出さない）。拡大しても下げる量は変えない。
	const FVector Back = Rotate(FVector(0.0, 0.0, Across.HalfDepth + Down.HalfDepth), Pose) * Pose.Scale;
	const FVector Light = FVector(-0.5, -0.6, -0.62).GetSafeNormal();	// 左上の手前から（紙のでこぼこの絵と同じ向き）
	const double FlatLight = Light | Rotate(FVector(0.0, 0.0, -1.0), Pose);	// 折れていない紙の明るさ
	const FVector Eye(0.0, 0.0, -Surface.Distance);
	for (int32 Row = 0; Row + 1 < Down.At.Num(); ++Row)
	{
		for (int32 Col = 0; Col + 1 < Across.At.Num(); ++Col)
		{
			const FVector2D X0 = Across.At[Col];
			const FVector2D X1 = Across.At[Col + 1];
			const FVector2D Y0 = Down.At[Row];
			const FVector2D Y1 = Down.At[Row + 1];
			FEvsPaperPanel& Panel = Surface.Panels.AddDefaulted_GetRef();
			Panel.Col = Col;
			Panel.Row = Row;
			Panel.UvMin = FVector2D(Across.Edges[Col], Down.Edges[Row]);
			Panel.UvMax = FVector2D(Across.Edges[Col + 1], Down.Edges[Row + 1]);
			Panel.Corner = Rotate(FVector(X0.X, Y0.X, X0.Y + Y0.Y) - Pivot, Pose) * Size + Back;
			Panel.AxisU = Rotate(FVector(X1.X - X0.X, 0.0, X1.Y - X0.Y), Pose) * Size;
			Panel.AxisV = Rotate(FVector(0.0, Y1.X - Y0.X, Y1.Y - Y0.Y), Pose) * Size;
			const FVector Middle = Panel.Corner + (Panel.AxisU + Panel.AxisV) * 0.5;
			const FVector Normal = -FVector::CrossProduct(Panel.AxisU, Panel.AxisV).GetSafeNormal();	// 平らな紙では手前（-Z）を向く
			Panel.bFront = (Normal | (Eye - Middle)) > 0.0;
			Panel.Shade = FMath::Clamp(0.92 + Settings.ShadeGain * ((Normal | Light) - FlatLight), 0.3, 1.0);
			Panel.Depth = Middle.Z + 0.0001 * (Col + Row);	// ぴったり重なっているときは、あとの面ほど奥
		}
	}
	Surface.Panels.Sort([](const FEvsPaperPanel& A, const FEvsPaperPanel& B) { return A.Depth > B.Depth; });
	return Surface;
}

FVector2D FEvsPaperSurface::ProjectOn(const FEvsPaperPanel& Panel, const FVector2D& Uv) const
{
	const FVector2D In = (Uv - Panel.UvMin) / (Panel.UvMax - Panel.UvMin);
	const FVector Point = Panel.Corner + Panel.AxisU * In.X + Panel.AxisV * In.Y;
	const double Near = Distance / FMath::Max(0.1, Distance + Point.Z);
	return FVector2D(Point.X * Near, Point.Y * Near + OffsetY);
}

FVector2D FEvsPaperSurface::Project(const FVector2D& Uv) const
{
	for (const FEvsPaperPanel& Panel : Panels)
	{
		if ((Uv.X <= Panel.UvMax.X || Panel.UvMax.X >= 1.0) && (Uv.X > Panel.UvMin.X || Panel.UvMin.X <= 0.0)
			&& (Uv.Y <= Panel.UvMax.Y || Panel.UvMax.Y >= 1.0) && (Uv.Y > Panel.UvMin.Y || Panel.UvMin.Y <= 0.0))
		{
			return ProjectOn(Panel, Uv);
		}
	}
	return FVector2D(0.0, OffsetY);
}

bool FEvsPaperSurface::Unproject(const FVector2D& Screen, FVector2D& OutUv) const
{
	const double Sx = Screen.X;
	const double Sy = Screen.Y - OffsetY;
	constexpr double Slack = 1.0e-6;	// 折り目の上の点を、どちらの面でも受ける
	// はじめは面の中だけを、手前の面から見る。どの面にも無ければ、紙の外として、端の面を延ばして見る。
	for (const bool bBeyondEdge : { false, true })
	{
		for (int32 Index = Panels.Num() - 1; Index >= 0; --Index)
		{
			const FEvsPaperPanel& Panel = Panels[Index];
			if (!Panel.bFront)
			{
				continue;
			}
			// 「画面 = 面の点 × 目までの距離 ÷（目までの距離 + 奥行き）」は、面の中の割合 S・T の一次式に直せる。
			const double A11 = Panel.AxisU.X * Distance - Sx * Panel.AxisU.Z;
			const double A12 = Panel.AxisV.X * Distance - Sx * Panel.AxisV.Z;
			const double A21 = Panel.AxisU.Y * Distance - Sy * Panel.AxisU.Z;
			const double A22 = Panel.AxisV.Y * Distance - Sy * Panel.AxisV.Z;
			const double B1 = Sx * (Distance + Panel.Corner.Z) - Panel.Corner.X * Distance;
			const double B2 = Sy * (Distance + Panel.Corner.Z) - Panel.Corner.Y * Distance;
			const double Det = A11 * A22 - A12 * A21;
			if (FMath::Abs(Det) < 1.0e-9)
			{
				continue;	// 真横を向いた面
			}
			const double S = (B1 * A22 - A12 * B2) / Det;
			const double T = (A11 * B2 - B1 * A21) / Det;
			if (Distance + Panel.Corner.Z + Panel.AxisU.Z * S + Panel.AxisV.Z * T < 0.1)
			{
				continue;	// 目より手前
			}
			const bool bInS = (S >= -Slack || (bBeyondEdge && Panel.UvMin.X <= 0.0)) && (S <= 1.0 + Slack || (bBeyondEdge && Panel.UvMax.X >= 1.0));
			const bool bInT = (T >= -Slack || (bBeyondEdge && Panel.UvMin.Y <= 0.0)) && (T <= 1.0 + Slack || (bBeyondEdge && Panel.UvMax.Y >= 1.0));
			if (bInS && bInT)
			{
				OutUv = Panel.UvMin + (Panel.UvMax - Panel.UvMin) * FVector2D(S, T);
				return true;
			}
		}
	}
	return false;
}

FEvsPaperView EvsPaperUnfold::ClampView(const FEvsPaperView& View)
{
	FEvsPaperView Out;
	Out.Zoom = FMath::Clamp(View.Zoom, 1.0, MaxZoom);
	const double Range = 0.5 * (1.0 - 1.0 / Out.Zoom);
	Out.Center.X = FMath::Clamp(View.Center.X, 0.5 - Range, 0.5 + Range);
	Out.Center.Y = FMath::Clamp(View.Center.Y, 0.5 - Range, 0.5 + Range);
	return Out;
}

FEvsPaperView EvsPaperUnfold::ZoomAt(const FEvsPaperView& View, const FVector2D& Anchor, double Notches)
{
	FEvsPaperView Out;
	Out.Zoom = FMath::Clamp(View.Zoom * FMath::Pow(ZoomPerNotch, Notches), 1.0, MaxZoom);
	Out.Center = Anchor - (Anchor - View.Center) * (View.Zoom / Out.Zoom);
	return ClampView(Out);
}

bool EvsPaperUnfold::IsVisible(const FEvsPaperUnfoldState& State)
{
	return State.Phase != EEvsPaperUnfoldPhase::Closed && State.Progress > 0.01f;
}
