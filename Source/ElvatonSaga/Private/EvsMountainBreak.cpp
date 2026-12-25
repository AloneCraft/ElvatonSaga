#include "EvsMountainBreak.h"

bool EvsMountainBreak::Validate(const FEvsMountainBreakFile& File, const TSet<FName>& ItemIds, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TSet<FName> Ids;
	TSet<FName> UsedFlags;
	for (const FEvsMountainBreakDef& Def : File.Breaks)
	{
		const FString Owner = FString::Printf(TEXT("塞ぐ山 %s"), Def.Id.IsNone() ? TEXT("（ID なし）") : *Def.Id.ToString());
		bool bIdTwice = false;
		Ids.Add(Def.Id, &bIdTwice);
		if (Def.Id.IsNone() || bIdTwice)
		{
			OutErrors.Add(Owner + TEXT(" の id が空か重複しています"));
		}
		if (Def.World.IsEmpty())
		{
			OutErrors.Add(Owner + TEXT(" の world（世界の ID）を書いてください"));
		}
		bool bFlagTwice = false;
		UsedFlags.Add(Def.Flag, &bFlagTwice);
		if (!Def.Flag.ToString().StartsWith(TEXT("story.")) || bFlagTwice)
		{
			OutErrors.Add(Owner + TEXT(" の flag（崩した印）は story. で始め、ほかの山と重ならないようにしてください"));
		}
		for (const FName Need : Def.NeedFlags)
		{
			if (!Need.ToString().StartsWith(TEXT("story.")) || Need == Def.Flag)
			{
				OutErrors.Add(FString::Printf(TEXT("%s の needFlags「%s」は story. で始め、flag と違う印にしてください"), *Owner, *Need.ToString()));
			}
		}
		if (Def.NeedFlags.Num() > 0 && Def.NeedText.TrimStartAndEnd().IsEmpty())
		{
			OutErrors.Add(Owner + TEXT(" は needFlags があるので、needText（断りの文）を書いてください"));
		}
		if (!(Def.UseRadiusM > 0.0))
		{
			OutErrors.Add(Owner + TEXT(" の useRadiusM は 0 より大きくしてください"));
		}
		if (!ItemIds.Contains(Def.Item))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の item「%s」が items.json にありません"), *Owner, *Def.Item.ToString()));
		}
		FName Chapter;
		int32 Number = 0;
		if (!Def.From.IsEmpty() && !Def.From.StartsWith(TEXT("story.")) && !EvsChapter::ParseCondition(Def.From, Chapter, Number))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の from「%s」は chapter:<章>.<手順> か story.<印> にしてください"), *Owner, *Def.From));
		}
		// 場所は、目印と範囲の両方があるか、両方とも無いか。
		if (Def.HasPlace() != (!Def.Talker.IsNone() || Def.Polygon.Num() > 0))
		{
			OutErrors.Add(Owner + TEXT(" の場所は、talker と、3 点以上の polygon を両方書いてください（決まっていなければ両方とも書かない）"));
		}
		for (const FEvsChapterLineDef& Line : Def.Scene)
		{
			if (Line.Text.TrimStartAndEnd().IsEmpty())
			{
				OutErrors.Add(Owner + TEXT(" の scene に、本文（text）の無い行があります"));
			}
			if (!Line.Camera.IsEmpty() || !Line.Mark.IsEmpty())
			{
				OutErrors.Add(Owner + TEXT(" の scene では、camera と mark を使えません（章の町を基準にするため）"));
			}
		}
	}
	return OutErrors.Num() == Before;
}

TArray<FVector> EvsMountainBreak::StandInRock(const TArray<FEvsFootingPoint>& Polygon, TFunctionRef<double(double, double)> GroundM)
{
	TArray<FVector> Out;
	if (Polygon.Num() < 3)
	{
		return Out;
	}
	// 値はどれも見た目の【仮】。
	const double EdgeM = 8.0;			// ふもとの点の間隔
	const double SkirtM = 10.0;			// 地面の下へ埋める深さ（地面との間にすき間を見せない）
	const double MaxHeightM = 110.0;	// 中心の地面からの高さの上限
	const int32 RingCount = 4;
	const double RingScale[RingCount] = { 1.0, 0.80, 0.56, 0.30 };	// 中心までの割合
	const double RingRise[RingCount] = { 0.0, 0.38, 0.66, 0.87 };	// ふもとから頂までの割合

	// ふもとの輪：範囲の線の上に点を並べる。
	TArray<FVector2D> Foot;
	double Area = 0.0;
	FVector2D Center(0.0, 0.0);
	for (int32 I = 0; I < Polygon.Num(); ++I)
	{
		const FVector2D A(Polygon[I].X, Polygon[I].Y);
		const FVector2D B(Polygon[(I + 1) % Polygon.Num()].X, Polygon[(I + 1) % Polygon.Num()].Y);
		Area += (A.X * B.Y - B.X * A.Y) * 0.5;
		Center.X += A.X / Polygon.Num();
		Center.Y += A.Y / Polygon.Num();
		const int32 Steps = FMath::Max(1, FMath::CeilToInt32(FVector2D::Distance(A, B) / EdgeM));
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			Foot.Add(A + (B - A) * (static_cast<double>(Step) / Steps));
		}
	}
	const double RockM = FMath::Min(MaxHeightM, FMath::Sqrt(FMath::Abs(Area)));	// 小さい範囲なら低い山
	double PeakZ = GroundM(Center.X, Center.Y) + RockM;
	for (const FVector2D& P : Foot)
	{
		PeakZ = FMath::Max(PeakZ, GroundM(P.X, P.Y) + RockM * 0.35);	// 脇の山より低くならないようにする
	}

	// 中心へ向かう輪を重ねる。ふもと以外は、点ごとに少しずらして岩らしくする。
	FRandomStream Random(20261225);
	const int32 Count = Foot.Num();
	TArray<FVector> Points;
	for (int32 Ring = 0; Ring < RingCount; ++Ring)
	{
		for (const FVector2D& P : Foot)
		{
			const double Shift = Ring == 0 ? 0.0 : Random.FRandRange(-0.05f, 0.05f);
			const double Lift = Ring == 0 ? 0.0 : Random.FRandRange(-0.05f, 0.05f) * RockM;
			const FVector2D At = Center + (P - Center) * (RingScale[Ring] + Shift);
			const double FootZ = GroundM(P.X, P.Y);
			const double Z = FootZ + (PeakZ - FootZ) * RingRise[Ring] + Lift;
			Points.Add(FVector(At.X, At.Y, Ring == 0 ? FootZ : FMath::Max(Z, GroundM(At.X, At.Y) + 1.0)));	// 地面が岩を突き抜けない
		}
	}

	// 三角形を足す。角は共有しない（面ごとに平らに照らし、岩の角を見せる）。UE は左手系なので、表は (C - A) × (B - A) の向き。
	auto AddFace = [&Out](const FVector& A, const FVector& B, const FVector& C, const FVector& Outward)
	{
		const FVector U = C - A;
		const FVector V = B - A;
		const FVector Normal(U.Y * V.Z - U.Z * V.Y, U.Z * V.X - U.X * V.Z, U.X * V.Y - U.Y * V.X);
		const bool bOutward = Normal.X * Outward.X + Normal.Y * Outward.Y + Normal.Z * Outward.Z >= 0.0;
		Out.Add(A);
		Out.Add(bOutward ? B : C);
		Out.Add(bOutward ? C : B);
	};
	const FVector Up(0.0, 0.0, 1.0);
	const FVector Peak(Center.X, Center.Y, PeakZ);
	for (int32 I = 0; I < Count; ++I)
	{
		const int32 J = (I + 1) % Count;
		const FVector Down(0.0, 0.0, -SkirtM);
		const FVector Side((Foot[I].X + Foot[J].X) * 0.5 - Center.X, (Foot[I].Y + Foot[J].Y) * 0.5 - Center.Y, 0.0);
		AddFace(Points[I] + Down, Points[J] + Down, Points[J], Side);
		AddFace(Points[I] + Down, Points[J], Points[I], Side);
		for (int32 Ring = 0; Ring + 1 < RingCount; ++Ring)
		{
			const int32 Low = Ring * Count;
			const int32 High = Low + Count;
			AddFace(Points[Low + I], Points[Low + J], Points[High + J], Up);
			AddFace(Points[Low + I], Points[High + J], Points[High + I], Up);
		}
		const int32 Top = (RingCount - 1) * Count;
		AddFace(Points[Top + I], Points[Top + J], Peak, Up);
	}
	return Out;
}

TArray<const FEvsMountainBreakDef*> EvsMountainBreak::Select(const FEvsMountainBreakFile& File, const FString& WorldId)
{
	TArray<const FEvsMountainBreakDef*> Out;
	for (const FEvsMountainBreakDef& Def : File.Breaks)
	{
		if (Def.World == WorldId && Def.HasPlace())
		{
			Out.Add(&Def);
		}
	}
	return Out;
}

bool EvsMountainBreak::UsesItem(const FEvsMountainBreakFile& File, FName ItemId)
{
	return !ItemId.IsNone() && File.Breaks.ContainsByPredicate([ItemId](const FEvsMountainBreakDef& Def) { return Def.Item == ItemId; });
}

EvsMountainBreak::EUse EvsMountainBreak::CheckUse(const FEvsMountainBreakDef& Def, double DistanceM, bool bInTime, TFunctionRef<bool(FName)> HasFlag)
{
	if (!Def.HasPlace() || DistanceM > Def.UseRadiusM || !bInTime || HasFlag(Def.Flag))
	{
		return EUse::Nothing;
	}
	for (const FName Need : Def.NeedFlags)
	{
		if (!HasFlag(Need))
		{
			return EUse::NeedPeople;
		}
	}
	return EUse::Ready;
}
