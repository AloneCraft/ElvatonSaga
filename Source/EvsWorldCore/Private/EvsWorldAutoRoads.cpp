#include "EvsWorldAutoRoads.h"
#include "EvsWorldEdit.h"

namespace
{
	// 海面からこれより上を陸とみなす余裕［m］。
	constexpr double EvsAutoRdLandMarginM = 0.5;
	// 1 つの町から回り道でつなぐ相手の数（近い順）。
	constexpr int32 EvsAutoRdExtraPerTown = 2;

	// 町の番号（Doc.Towns の添字）で持つ候補の辺。A の町 ID は B の町 ID より小さい。
	struct FEvsAutoRdEdge
	{
		int32 A = 0;
		int32 B = 0;
		double LengthM = 0.0;
	};

	// すでにある接続・足した接続の線分。端の町 ID が空なら、途中の折れ点（町ではない）。
	struct FEvsAutoRdSeg
	{
		FVector2D A;
		FVector2D B;
		FString TownA;
		FString TownB;
	};

	// 組の鍵（向きを問わない）。
	FString EvsAutoRdPairKey(const FString& X, const FString& Y)
	{
		return X.Compare(Y, ESearchCase::CaseSensitive) <= 0 ? X + TEXT("|") + Y : Y + TEXT("|") + X;
	}

	// 素集合（つながりの管理）。
	struct FEvsAutoRdUnion
	{
		TArray<int32> Parent;

		explicit FEvsAutoRdUnion(int32 Count)
		{
			Parent.SetNumUninitialized(Count);
			for (int32 I = 0; I < Count; ++I)
			{
				Parent[I] = I;
			}
		}

		int32 Find(int32 X)
		{
			while (Parent[X] != X)
			{
				Parent[X] = Parent[Parent[X]];
				X = Parent[X];
			}
			return X;
		}

		bool Unite(int32 X, int32 Y)
		{
			const int32 RX = Find(X);
			const int32 RY = Find(Y);
			if (RX == RY)
			{
				return false;
			}
			Parent[RY] = RX;
			return true;
		}
	};

	double EvsAutoRdCross(const FVector2D& U, const FVector2D& V)
	{
		return U.X * V.Y - U.Y * V.X;
	}

	double EvsAutoRdOrient(const FVector2D& A, const FVector2D& B, const FVector2D& C)
	{
		return EvsAutoRdCross(B - A, C - A);
	}

	bool EvsAutoRdOnBox(const FVector2D& A, const FVector2D& B, const FVector2D& P)
	{
		return FMath::Min(A.X, B.X) <= P.X && P.X <= FMath::Max(A.X, B.X) && FMath::Min(A.Y, B.Y) <= P.Y && P.Y <= FMath::Max(A.Y, B.Y);
	}

	// 線分 P1-P2（町 Id1・Id2 の中心）が、既存の線分 S と交わる（触れる・重なるを含む）か。
	// 端の町を共有するときは、その点で接するのは当たり前なので、同じ向きに重なるときだけ交わるとする。
	bool EvsAutoRdConflicts(const FEvsAutoRdSeg& S, const FVector2D& P1, const FVector2D& P2, const FString& Id1, const FString& Id2)
	{
		// 共有する町を探す。
		const bool bA1 = !S.TownA.IsEmpty() && S.TownA == Id1;
		const bool bA2 = !S.TownA.IsEmpty() && S.TownA == Id2;
		const bool bB1 = !S.TownB.IsEmpty() && S.TownB == Id1;
		const bool bB2 = !S.TownB.IsEmpty() && S.TownB == Id2;
		if (bA1 || bA2 || bB1 || bB2)
		{
			const FVector2D Shared = (bA1 || bB1) ? P1 : P2;
			const FVector2D Q = (bA1 || bB1) ? P2 : P1;	// 候補の、共有しない側の端
			const FVector2D R = (bA1 || bA2) ? S.B : S.A;	// 既存の、共有しない側の端
			const FVector2D U = Q - Shared;
			const FVector2D V = R - Shared;
			const double Scale = U.Size() * V.Size();
			return Scale > 0.0 && FMath::Abs(EvsAutoRdCross(U, V)) <= 1e-9 * Scale && FVector2D::DotProduct(U, V) > 0.0;
		}

		const double D1 = EvsAutoRdOrient(S.A, S.B, P1);
		const double D2 = EvsAutoRdOrient(S.A, S.B, P2);
		const double D3 = EvsAutoRdOrient(P1, P2, S.A);
		const double D4 = EvsAutoRdOrient(P1, P2, S.B);
		if (((D1 > 0.0 && D2 < 0.0) || (D1 < 0.0 && D2 > 0.0)) && ((D3 > 0.0 && D4 < 0.0) || (D3 < 0.0 && D4 > 0.0)))
		{
			return true;
		}
		return (D1 == 0.0 && EvsAutoRdOnBox(S.A, S.B, P1))
			|| (D2 == 0.0 && EvsAutoRdOnBox(S.A, S.B, P2))
			|| (D3 == 0.0 && EvsAutoRdOnBox(P1, P2, S.A))
			|| (D4 == 0.0 && EvsAutoRdOnBox(P1, P2, S.B));
	}

	bool EvsAutoRdAnyConflict(const TArray<FEvsAutoRdSeg>& Segs, const FVector2D& P1, const FVector2D& P2, const FString& Id1, const FString& Id2)
	{
		for (const FEvsAutoRdSeg& S : Segs)
		{
			if (EvsAutoRdConflicts(S, P1, P2, Id1, Id2))
			{
				return true;
			}
		}
		return false;
	}
}

bool EvsWorldAutoRoads::IsLandSegment(const FEvsTerrainSampler& Terrain, double SeaLevelM, const FVector2D& A, const FVector2D& B, double StepM)
{
	const double Step = StepM > 0.0 ? StepM : 20.0;
	const double Limit = SeaLevelM + EvsAutoRdLandMarginM;
	const int32 Count = FMath::Max(1, FMath::CeilToInt(FVector2D::Distance(A, B) / Step));
	for (int32 I = 0; I <= Count; ++I)
	{
		const FVector2D P = A + (B - A) * (static_cast<double>(I) / static_cast<double>(Count));
		if (!(Terrain.BaseHeight(P.X, P.Y) > Limit))
		{
			return false;
		}
	}
	return true;
}

int32 EvsWorldAutoRoads::Connect(FEvsWorldDoc& Doc, const FSettings& Settings, TArray<FString>& OutAdded, FString& OutReport)
{
	OutAdded.Reset();
	OutReport.Reset();

	const int32 TownCount = Doc.Towns.Num();
	if (TownCount < 2)
	{
		OutReport = TEXT("町が 2 つ未満なので、つなぐ組がありません。");
		return 0;
	}

	// 町の情報を先に控える。接続を足すたびに文書が補完で置き換わるので、以降は文書の町を直接読まない。
	TArray<FString> Ids;
	TArray<FVector2D> Centers;
	TMap<FString, int32> IndexOfId;
	for (int32 I = 0; I < TownCount; ++I)
	{
		Ids.Add(Doc.Towns[I].Id);
		Centers.Add(Doc.Towns[I].Center);
		IndexOfId.Add(Doc.Towns[I].Id, I);
	}

	// 陸の判定。分類（地形の画像）の無い世界は全部陸。
	const bool bUseMask = Doc.TerrainMaskData.IsValid() && Doc.TerrainMaskData->Width > 0;
	FEvsTerrainSampler Terrain;
	if (bUseMask)
	{
		Terrain = Doc.MakeTerrainSampler();
	}
	const double SeaLevelM = Doc.Terrain.SeaLevelM;

	// 候補の辺：長さが MaxLengthM 以内で、中心どうしを結ぶ線分が陸の上のもの。
	// 並び：長さ、小さい町 ID、大きい町 ID（同じ入力から同じ結果にする）。
	TArray<FEvsAutoRdEdge> Edges;
	for (int32 I = 0; I < TownCount; ++I)
	{
		for (int32 J = I + 1; J < TownCount; ++J)
		{
			const double Length = FVector2D::Distance(Centers[I], Centers[J]);
			if (Length > Settings.MaxLengthM)
			{
				continue;
			}
			if (bUseMask && !IsLandSegment(Terrain, SeaLevelM, Centers[I], Centers[J], Settings.SampleStepM))
			{
				continue;
			}
			FEvsAutoRdEdge Edge;
			const bool bIFirst = Ids[I].Compare(Ids[J], ESearchCase::CaseSensitive) <= 0;
			Edge.A = bIFirst ? I : J;
			Edge.B = bIFirst ? J : I;
			Edge.LengthM = Length;
			Edges.Add(Edge);
		}
	}
	Edges.Sort([&Ids](const FEvsAutoRdEdge& X, const FEvsAutoRdEdge& Y)
	{
		if (X.LengthM != Y.LengthM)
		{
			return X.LengthM < Y.LengthM;
		}
		const int32 CmpA = Ids[X.A].Compare(Ids[Y.A], ESearchCase::CaseSensitive);
		if (CmpA != 0)
		{
			return CmpA < 0;
		}
		return Ids[X.B].Compare(Ids[Y.B], ESearchCase::CaseSensitive) < 0;
	});

	// 各町の「木の辺の最長」。すでにある接続や交わりの有無に左右されないよう、候補の辺だけで作る木で決める。
	// （これにより、2 回目の呼び出しでも回り道の範囲が変わらず、何も足さない。）
	TArray<double> LongestTreeEdge;
	LongestTreeEdge.Init(0.0, TownCount);
	{
		FEvsAutoRdUnion Tree(TownCount);
		for (const FEvsAutoRdEdge& Edge : Edges)
		{
			if (Tree.Unite(Edge.A, Edge.B))
			{
				LongestTreeEdge[Edge.A] = FMath::Max(LongestTreeEdge[Edge.A], Edge.LengthM);
				LongestTreeEdge[Edge.B] = FMath::Max(LongestTreeEdge[Edge.B], Edge.LengthM);
			}
		}
	}

	// すでにある接続：つながり・組・線分・各町の本数。
	FEvsAutoRdUnion Groups(TownCount);
	TSet<FString> Pairs;
	TArray<FEvsAutoRdSeg> Segs;
	TArray<int32> Degree;
	Degree.Init(0, TownCount);
	for (const FEvsConnectionDef& Existing : Doc.Roads.Connections)
	{
		Pairs.Add(EvsAutoRdPairKey(Existing.FromTown, Existing.ToTown));
		const int32* From = IndexOfId.Find(Existing.FromTown);
		const int32* To = IndexOfId.Find(Existing.ToTown);
		FVector2D EndM = FVector2D::ZeroVector;
		if (!From || (!To && !EvsWorldDocOps::ConnectionEndM(Doc, Existing, EndM)))
		{
			continue;
		}
		if (!To)
		{
			// 点で終わる道（DEC-465）は町をつながないので、つながりと本数には数えない。新しい道と交わらないよう、線だけ入れる。
			FVector2D From2 = Centers[*From];
			FString FromId = Existing.FromTown;
			for (const FVector2D& Waypoint : Existing.Waypoints)
			{
				Segs.Add({ From2, Waypoint, FromId, FString() });
				From2 = Waypoint;
				FromId.Reset();
			}
			Segs.Add({ From2, EndM, FromId, FString() });
			continue;
		}
		Groups.Unite(*From, *To);
		++Degree[*From];
		++Degree[*To];
		// 折れ点があれば、折れ線として扱う。
		FVector2D Prev = Centers[*From];
		FString PrevId = Existing.FromTown;
		for (const FVector2D& Waypoint : Existing.Waypoints)
		{
			Segs.Add({ Prev, Waypoint, PrevId, FString() });
			Prev = Waypoint;
			PrevId.Reset();
		}
		Segs.Add({ Prev, Centers[*To], PrevId, Existing.ToTown });
	}

	TArray<FString> Notes;	// 足せなかったことの控え
	int32 AddedTree = 0;
	int32 AddedExtra = 0;
	int32 BlockedByCrossing = 0;

	// 1 本足す。成功したら true。
	auto TryAdd = [&](int32 A, int32 B) -> bool
	{
		FString ConnectionId;
		FString Error;
		if (!EvsWorldEdit::AddConnection(Doc, Ids[A], Ids[B], ConnectionId, Error))
		{
			Notes.Add(FString::Printf(TEXT("町 %s と %s は、接続を足せませんでした（%s）。"), *Ids[A], *Ids[B], *Error));
			return false;
		}
		OutAdded.Add(ConnectionId);
		Pairs.Add(EvsAutoRdPairKey(Ids[A], Ids[B]));
		Segs.Add({ Centers[A], Centers[B], Ids[A], Ids[B] });
		Groups.Unite(A, B);
		++Degree[A];
		++Degree[B];
		return true;
	};

	// 1. 最小全域木：短い辺から、まだつながっていない町どうしを、交わらないものだけつなぐ。
	for (const FEvsAutoRdEdge& Edge : Edges)
	{
		if (Groups.Find(Edge.A) == Groups.Find(Edge.B) || Pairs.Contains(EvsAutoRdPairKey(Ids[Edge.A], Ids[Edge.B])))
		{
			continue;
		}
		if (EvsAutoRdAnyConflict(Segs, Centers[Edge.A], Centers[Edge.B], Ids[Edge.A], Ids[Edge.B]))
		{
			++BlockedByCrossing;
			continue;
		}
		if (TryAdd(Edge.A, Edge.B))
		{
			++AddedTree;
		}
	}

	// 2. 回り道：町ごと（ID の順）に、近い相手 2 つまでのうち、木の辺の最長 × ExtraRatio 以内のものをつなぐ。
	// 「近い 2 つ」は、つながっているかどうかに関わらず数える（2 回目の呼び出しで別の相手を足さないため）。
	TArray<TArray<int32>> Incident;	// 町ごとの、Edges の添字（並び順のまま）
	Incident.SetNum(TownCount);
	for (int32 E = 0; E < Edges.Num(); ++E)
	{
		Incident[Edges[E].A].Add(E);
		Incident[Edges[E].B].Add(E);
	}
	TArray<int32> Order;
	for (int32 I = 0; I < TownCount; ++I)
	{
		Order.Add(I);
	}
	Order.Sort([&Ids](int32 X, int32 Y) { return Ids[X].Compare(Ids[Y], ESearchCase::CaseSensitive) < 0; });
	for (const int32 Town : Order)
	{
		if (LongestTreeEdge[Town] <= 0.0)
		{
			continue;
		}
		const double Reach = LongestTreeEdge[Town] * Settings.ExtraRatio;
		int32 Looked = 0;
		for (const int32 E : Incident[Town])
		{
			const FEvsAutoRdEdge& Edge = Edges[E];
			if (Edge.LengthM > Reach || Looked >= EvsAutoRdExtraPerTown)
			{
				break;
			}
			++Looked;
			if (Pairs.Contains(EvsAutoRdPairKey(Ids[Edge.A], Ids[Edge.B])))
			{
				continue;
			}
			if (EvsAutoRdAnyConflict(Segs, Centers[Edge.A], Centers[Edge.B], Ids[Edge.A], Ids[Edge.B]))
			{
				++BlockedByCrossing;
				continue;
			}
			if (TryAdd(Edge.A, Edge.B))
			{
				++AddedExtra;
			}
		}
	}

	// 要約。
	int32 GroupCount = 0;
	TArray<FString> Isolated;
	for (int32 I = 0; I < TownCount; ++I)
	{
		GroupCount += (Groups.Find(I) == I) ? 1 : 0;
	}
	for (const int32 Town : Order)
	{
		if (Degree[Town] == 0)
		{
			Isolated.Add(Ids[Town]);
		}
	}
	OutReport = FString::Printf(TEXT("接続を %d 本足しました（最小の道の網 %d 本、回り道 %d 本）。町 %d 個が、行き来できる %d 組に分かれています。"),
		OutAdded.Num(), AddedTree, AddedExtra, TownCount, GroupCount);
	if (BlockedByCrossing > 0)
	{
		OutReport += FString::Printf(TEXT("\n他の道と交わるため見送った組：%d。"), BlockedByCrossing);
	}
	if (Isolated.Num() > 0)
	{
		OutReport += FString::Printf(TEXT("\nどの町ともつながらない町（遠すぎるか、海に隔てられている）：%s"), *FString::Join(Isolated, TEXT(", ")));
	}
	for (const FString& Note : Notes)
	{
		OutReport += TEXT("\n") + Note;
	}
	return OutAdded.Num();
}
