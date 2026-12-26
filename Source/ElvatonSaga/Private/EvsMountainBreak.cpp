#include "EvsMountainBreak.h"
#include "EvsEvents.h"
#include "EvsGameTypes.h"

const FEvsMountainBreakDef* EvsMountainBreak::Find(const FEvsMountainBreakFile& File, FName Id)
{
	return File.Breaks.FindByPredicate([Id](const FEvsMountainBreakDef& Break) { return Break.Id == Id; });
}

bool EvsMountainBreak::IsStoryFlag(const FEvsMountainBreakFile& File, FName Flag)
{
	return File.Breaks.ContainsByPredicate([Flag](const FEvsMountainBreakDef& Break) { return Break.Flag == Flag || Break.NeedFlags.Contains(Flag); });
}

bool EvsMountainBreak::Validate(const FEvsMountainBreakFile& File, const TArray<FEvsPersonDef>& People, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	const auto IsStory = [](FName Flag) { return Flag.ToString().StartsWith(TEXT("story.")) && Flag.ToString().Len() > 6; };
	TSet<FName> Ids;
	for (const FEvsMountainBreakDef& Break : File.Breaks)
	{
		auto Error = [&](const TCHAR* Text) { OutErrors.Add(FString::Printf(TEXT("塞ぐ山「%s」：%s"), *Break.Id.ToString(), Text)); };
		bool bAlready = false;
		Ids.Add(Break.Id, &bAlready);
		if (Break.Id.IsNone() || bAlready)
		{
			Error(TEXT("id が空か重複しています"));
		}
		if (Break.World.IsEmpty())
		{
			Error(TEXT("world（世界の ID）が空です"));
		}
		if (Break.AskText.TrimStartAndEnd().IsEmpty())
		{
			Error(TEXT("askText（はい・いいえで聞く文）が空です"));
		}
		if (!IsStory(Break.Flag))
		{
			Error(TEXT("flag（崩した印）は story. で始めてください"));
		}
		if (Break.NeedFlags.ContainsByPredicate([&IsStory](FName Flag) { return !IsStory(Flag); }))
		{
			Error(TEXT("needFlags（先に要る印）は story. で始めてください"));
		}
		if (!Break.Flag.IsNone() && Break.NeedFlags.Contains(Break.Flag))
		{
			Error(TEXT("flag が needFlags にもあります"));
		}
		if (!People.ContainsByPredicate([&Break](const FEvsPersonDef& Who) { return Who.PersonId == Break.Person && !Who.Protagonist; }))
		{
			Error(TEXT("person（崩す仲間）が people.json にいないか、主人公です"));
		}
		FName Chapter;
		int32 Number = 0;
		if (!Break.From.IsEmpty() && !IsStory(FName(*Break.From)) && !EvsChapter::ParseCondition(Break.From, Chapter, Number))
		{
			Error(TEXT("from は chapter:<章>.<手順> か story.<印> にしてください"));
		}
		if (Break.Polygon.Num() == 1 || Break.Polygon.Num() == 2)
		{
			Error(TEXT("polygon の点は 3 つ以上にしてください"));
		}
		else if (Break.Talker.IsNone() != (Break.Polygon.Num() == 0))
		{
			Error(TEXT("talker と polygon は、両方書くか、両方書かないかにしてください"));
		}
		// 断る台詞が無いと、石碑を調べても何も起きず、わけが分からない。
		if (Break.AbsentScene.Num() == 0 || Break.NeedScene.Num() == 0)
		{
			Error(TEXT("absentScene（仲間が動けない時）と needScene（人が残っている時）の台詞が要ります"));
		}
		for (const TArray<FEvsChapterLineDef>* Lines : { &Break.AbsentScene, &Break.NeedScene, &Break.Scene })
		{
			for (const FEvsChapterLineDef& Line : *Lines)
			{
				if (Line.Text.TrimStartAndEnd().IsEmpty())
				{
					Error(TEXT("本文（text）の空の台詞があります"));
				}
				// 章の町を持たない場面なので、町からのずれで書く物は使えない。
				if (!Line.Camera.IsEmpty() || !Line.Mark.IsEmpty())
				{
					Error(TEXT("台詞に camera と mark は書けません"));
				}
			}
		}
	}
	return OutErrors.Num() == Before;
}

bool EvsMountainBreak::ValidateLinks(const FEvsMountainBreakFile& File, const TArray<FEvsTalkerDef>& Talkers, const TArray<FEvsEventDef>& Events, const FEvsChapterFile& Chapters, TArray<FString>& OutErrors)
{
	const int32 Before = OutErrors.Num();
	TArray<FName> Raised;
	for (const FEvsEventDef& Event : Events)
	{
		TArray<FName> Flags;
		EvsEvent::CollectFlags(Event, Flags);
		Raised.Append(Flags);
	}
	for (const FEvsMountainBreakDef& Break : File.Breaks)
	{
		if (!Break.HasPlace())
		{
			continue;
		}
		auto Error = [&](const FString& Text) { OutErrors.Add(FString::Printf(TEXT("塞ぐ山「%s」：%s"), *Break.Id.ToString(), *Text)); };
		if (!Talkers.ContainsByPredicate([&Break](const FEvsTalkerDef& Talker) { return Talker.Id == Break.Talker; }))
		{
			Error(FString::Printf(TEXT("石碑「%s」が話せる人にいません"), *Break.Talker.ToString()));
		}
		if (!EvsEvent::FindFor(Events, Break.Talker, UseTrigger))
		{
			Error(FString::Printf(TEXT("石碑「%s」に、品を使って始まるイベント（start.by に use）がありません"), *Break.Talker.ToString()));
		}
		FName ChapterId;
		int32 Number = 0;
		if (EvsChapter::ParseCondition(Break.From, ChapterId, Number))
		{
			const FEvsChapterDef* Chapter = EvsChapter::Find(Chapters, ChapterId);
			if (!Chapter || Number > Chapter->Steps.Num() + 1)
			{
				Error(FString::Printf(TEXT("from「%s」の章か手順の番号がありません"), *Break.From));
			}
		}
		TArray<FName> Wanted = Break.NeedFlags;
		Wanted.Add(Break.Flag);
		for (const FName Flag : Wanted)
		{
			if (!Raised.Contains(Flag))
			{
				Error(FString::Printf(TEXT("印「%s」を立てるイベントがありません"), *Flag.ToString()));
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
