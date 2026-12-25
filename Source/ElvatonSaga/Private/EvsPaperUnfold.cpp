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
		State.Progress = FMath::Clamp(State.Progress + (bWantOpen ? Rate : -Rate), 0.f, 1.f);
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
	Pose.HeightScale = Settings.RestHeight * E;							// たたんだ紙が縦に伸びて開く
	Pose.WidthScale = Settings.RestHeight * (0.55f + 0.45f * E);		// 横も少し広がる
	Pose.OffsetY = Settings.LiftFraction * Settings.RestHeight * (1.f - E);	// 下から持ち上がる
	Pose.YawDeg = Settings.TiltYawDeg * E + Settings.BreathDeg * 0.6f * FMath::Sin(Phase * 0.7f) * E;
	Pose.PitchDeg = Settings.TiltPitchDeg * (1.f + 2.f * (1.f - E)) + Settings.BreathDeg * FMath::Sin(Phase) * E;
	Pose.RollDeg = Settings.BreathDeg * 0.8f * FMath::Sin(Phase * 0.5f + 1.3f) * E;
	Pose.Dim = Settings.DimMax * E;
	return Pose;
}

FVector2D EvsPaperUnfold::ProjectPoint(const FEvsPaperPose& Pose, const FEvsPaperUnfoldSettings& Settings, float U, float V)
{
	// 紙の平面（Z = 0）の点。画面の向きは +X が右・+Y が下。+Z は奥。
	const double X = (U - 0.5) * Pose.WidthScale;
	const double Y = (V - 0.5) * Pose.HeightScale;
	// 紙の面の中で回す（ロール）。
	const double Roll = FMath::DegreesToRadians(Pose.RollDeg);
	const double Rx = X * FMath::Cos(Roll) - Y * FMath::Sin(Roll);
	const double Ry = X * FMath::Sin(Roll) + Y * FMath::Cos(Roll);
	// 前後（ピッチ）：正で上の縁（Y が負）が奥へ。
	const double Pitch = FMath::DegreesToRadians(Pose.PitchDeg);
	const double Py = Ry * FMath::Cos(Pitch);
	double Pz = -Ry * FMath::Sin(Pitch);
	// 左右（ヨー）：正で右の縁（X が正）が奥へ。
	const double Yaw = FMath::DegreesToRadians(Pose.YawDeg);
	const double Px = Rx * FMath::Cos(Yaw);
	Pz += Rx * FMath::Sin(Yaw);
	const double Dist = FMath::Max(0.5, static_cast<double>(Settings.CameraDistance));
	const double Scale = Dist / FMath::Max(0.1, Dist + Pz);
	return FVector2D(Px * Scale, Py * Scale + Pose.OffsetY);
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

FVector2D EvsPaperUnfold::ProjectView(const FEvsPaperPose& Pose, const FEvsPaperUnfoldSettings& Settings, const FEvsPaperView& View, const FVector2D& Uv)
{
	FEvsPaperPose Near = Pose;
	Near.WidthScale *= static_cast<float>(View.Zoom);
	Near.HeightScale *= static_cast<float>(View.Zoom);
	return ProjectPoint(Near, Settings, static_cast<float>(Uv.X - View.Center.X + 0.5), static_cast<float>(Uv.Y - View.Center.Y + 0.5));
}

bool EvsPaperUnfold::UnprojectView(const FEvsPaperPose& Pose, const FEvsPaperUnfoldSettings& Settings, const FEvsPaperView& View, const FVector2D& Screen, FVector2D& OutUv)
{
	const double W = Pose.WidthScale * View.Zoom;
	const double H = Pose.HeightScale * View.Zoom;
	const double CosP = FMath::Cos(FMath::DegreesToRadians(Pose.PitchDeg));
	const double CosY = FMath::Cos(FMath::DegreesToRadians(Pose.YawDeg));
	if (W < 0.01 || H < 0.01 || CosP < 0.01 || CosY < 0.01)
	{
		return false;
	}
	// 投影は「画面 = 紙の面の点 × 目までの距離 ÷（目までの距離 + 奥行き）」。奥行きも紙の面の点の一次式なので、倍率 K を先に解ける。
	const double Dist = FMath::Max(0.5, static_cast<double>(Settings.CameraDistance));
	const double Rx1 = Screen.X / CosY;
	const double Ry1 = (Screen.Y - Pose.OffsetY) / CosP;
	const double Depth1 = Rx1 * FMath::Sin(FMath::DegreesToRadians(Pose.YawDeg)) - Ry1 * FMath::Sin(FMath::DegreesToRadians(Pose.PitchDeg));
	const double Denominator = 1.0 - Depth1 / Dist;
	if (Denominator < 0.01)
	{
		return false;
	}
	const double K = 1.0 / Denominator;
	const double Rx = Rx1 * K;
	const double Ry = Ry1 * K;
	const double Roll = FMath::DegreesToRadians(Pose.RollDeg);
	const double X = Rx * FMath::Cos(Roll) + Ry * FMath::Sin(Roll);
	const double Y = -Rx * FMath::Sin(Roll) + Ry * FMath::Cos(Roll);
	OutUv = FVector2D(X / W, Y / H) + View.Center;
	return true;
}

bool EvsPaperUnfold::IsVisible(const FEvsPaperUnfoldState& State)
{
	return State.Phase != EEvsPaperUnfoldPhase::Closed && State.Progress > 0.01f;
}
