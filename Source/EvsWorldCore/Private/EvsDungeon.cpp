#include "EvsDungeon.h"
#include "JsonObjectConverter.h"
#include "Misc/SecureHash.h"

TCHAR EvsDungeon::CellAt(const FEvsDungeonLayout& Layout, int32 X, int32 Y)
{
	if (Y < 0 || Y >= Layout.Rows.Num() || X < 0 || X >= Layout.Rows[Y].Len())
	{
		return Wall;
	}
	return Layout.Rows[Y][X];
}

bool EvsDungeon::IsWalkable(TCHAR Cell)
{
	return Cell == Room || Cell == Corridor || Cell == Entrance || Cell == Exit;
}

TArray<FIntPoint> EvsDungeon::FindCells(const FEvsDungeonLayout& Layout, TCHAR Cell)
{
	TArray<FIntPoint> Found;
	for (int32 Y = 0; Y < Layout.Rows.Num(); ++Y)
	{
		for (int32 X = 0; X < Layout.Rows[Y].Len(); ++X)
		{
			if (Layout.Rows[Y][X] == Cell)
			{
				Found.Add(FIntPoint(X, Y));
			}
		}
	}
	return Found;
}

TSet<FIntPoint> EvsDungeon::Reachable(const FEvsDungeonLayout& Layout, const FIntPoint& From)
{
	TSet<FIntPoint> Seen;
	if (!IsWalkable(CellAt(Layout, From.X, From.Y)))
	{
		return Seen;
	}
	TArray<FIntPoint> Open = { From };
	Seen.Add(From);
	const FIntPoint Steps[] = { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) };
	while (Open.Num() > 0)
	{
		const FIntPoint Now = Open.Pop(EAllowShrinking::No);
		for (const FIntPoint& Step : Steps)
		{
			const FIntPoint Next = Now + Step;
			if (!Seen.Contains(Next) && IsWalkable(CellAt(Layout, Next.X, Next.Y)))
			{
				Seen.Add(Next);
				Open.Add(Next);
			}
		}
	}
	return Seen;
}

EvsDungeon::FCheck EvsDungeon::Check(const FEvsDungeonLayout& Layout)
{
	FCheck Result;
	if (Layout.Width <= 0 || Layout.Height <= 0 || Layout.Rows.Num() != Layout.Height)
	{
		Result.Errors.Add(FString::Printf(TEXT("%s：行の数 %d が高さ %d と合いません"), *Layout.Id, Layout.Rows.Num(), Layout.Height));
		return Result;
	}
	for (int32 Y = 0; Y < Layout.Rows.Num(); ++Y)
	{
		if (Layout.Rows[Y].Len() != Layout.Width)
		{
			Result.Errors.Add(FString::Printf(TEXT("%s：%d 行目の長さ %d が幅 %d と合いません"), *Layout.Id, Y + 1, Layout.Rows[Y].Len(), Layout.Width));
		}
		for (const TCHAR Cell : Layout.Rows[Y])
		{
			if (Cell != Wall && !IsWalkable(Cell))
			{
				Result.Errors.Add(FString::Printf(TEXT("%s：%d 行目に使えない文字「%c」があります"), *Layout.Id, Y + 1, Cell));
				break;
			}
		}
	}
	if (Result.Errors.Num() > 0)
	{
		return Result;
	}
	const TArray<FIntPoint> Entrances = FindCells(Layout, Entrance);
	const TArray<FIntPoint> Exits = FindCells(Layout, Exit);
	if (Entrances.Num() != 1)
	{
		Result.Errors.Add(FString::Printf(TEXT("%s：入口が %d つあります（ちょうど 1 つ）"), *Layout.Id, Entrances.Num()));
	}
	else
	{
		const FIntPoint In = Entrances[0];
		if (In.X != 0 && In.Y != 0 && In.X != Layout.Width - 1 && In.Y != Layout.Height - 1)
		{
			Result.Errors.Add(FString::Printf(TEXT("%s：入口 (%d, %d) が外の縁にありません"), *Layout.Id, In.X, In.Y));
		}
	}
	if (Exits.Num() == 0)
	{
		Result.Errors.Add(FString::Printf(TEXT("%s：出口がありません"), *Layout.Id));
	}
	if (Entrances.Num() == 1)
	{
		const TSet<FIntPoint> Seen = Reachable(Layout, Entrances[0]);
		for (const FIntPoint& Out : Exits)
		{
			if (!Seen.Contains(Out))
			{
				Result.Errors.Add(FString::Printf(TEXT("%s：入口から出口 (%d, %d) へ届きません"), *Layout.Id, Out.X, Out.Y));
			}
		}
		for (int32 Y = 0; Y < Layout.Height; ++Y)
		{
			for (int32 X = 0; X < Layout.Width; ++X)
			{
				Result.UnreachableWalkable += (IsWalkable(Layout.Rows[Y][X]) && !Seen.Contains(FIntPoint(X, Y))) ? 1 : 0;
			}
		}
	}
	Result.bOk = Result.Errors.Num() == 0;
	return Result;
}

FString EvsDungeon::Hash(const FEvsDungeonLayout& Layout)
{
	FString Text = FString::Printf(TEXT("D|%s|%d|%d|%lld|%lld|%lld|%d|%d\n"), *Layout.Id, Layout.Width, Layout.Height,
		FMath::RoundToInt64(Layout.CellM * 1000.0), FMath::RoundToInt64(Layout.OriginM.X * 1000.0), FMath::RoundToInt64(Layout.OriginM.Y * 1000.0),
		Layout.Seed, Layout.GeneratorVersion);
	for (const FString& Row : Layout.Rows)
	{
		Text += Row + TEXT("\n");
	}
	FTCHARToUTF8 Utf8(*Text);
	return FMD5::HashBytes(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
}

bool EvsDungeon::ToJson(const FEvsDungeonLayout& Layout, FString& OutJson)
{
	return FJsonObjectConverter::UStructToJsonObjectString(Layout, OutJson);
}

bool EvsDungeon::FromJson(const FString& Json, FEvsDungeonLayout& OutLayout, FString& OutError)
{
	OutLayout = FEvsDungeonLayout();
	if (!FJsonObjectConverter::JsonObjectStringToUStruct(Json, &OutLayout, 0, 0))
	{
		OutError = TEXT("ダンジョンのデータを JSON として読めません");
		return false;
	}
	return true;
}

bool EvsDungeon::GenerateChecked(TFunctionRef<bool(int32 Seed, FEvsDungeonLayout& Out)> Generate, int32 StartSeed, int32 MaxTries,
	FEvsDungeonLayout& OutLayout, int32& OutTries, TArray<FString>& OutErrors)
{
	OutTries = 0;
	OutErrors.Reset();
	for (int32 Try = 0; Try < MaxTries; ++Try)
	{
		const int32 Seed = StartSeed + Try;
		FEvsDungeonLayout Candidate;
		++OutTries;
		if (!Generate(Seed, Candidate))
		{
			OutErrors = { FString::Printf(TEXT("種 %d：作れませんでした（矛盾で止まった）"), Seed) };
			continue;
		}
		Candidate.Seed = Seed;
		const FCheck Result = Check(Candidate);
		if (Result.bOk)
		{
			OutLayout = MoveTemp(Candidate);
			OutErrors.Reset();
			return true;
		}
		OutErrors = Result.Errors;
	}
	return false;
}
