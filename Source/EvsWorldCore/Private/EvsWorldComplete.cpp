#include "EvsWorldComplete.h"
#include "EvsCoreLog.h"
#include "EvsTownLayout.h"
#include "EvsWorldGenInternal.h"

namespace
{
	bool EvsCmpSameStreets(const TArray<FEvsStreetDef>& A, const TArray<FEvsStreetDef>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 I = 0; I < A.Num(); ++I)
		{
			if (A[I].Id != B[I].Id || A[I].Kind != B[I].Kind || A[I].WidthM != B[I].WidthM || A[I].GateId != B[I].GateId || A[I].Points != B[I].Points)
			{
				return false;
			}
		}
		return true;
	}

	bool EvsCmpSameBuildings(const TArray<FEvsBuildingDef>& A, const TArray<FEvsBuildingDef>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 I = 0; I < A.Num(); ++I)
		{
			if (A[I].Id != B[I].Id || A[I].Type != B[I].Type || A[I].Placement != B[I].Placement || A[I].LocalPos != B[I].LocalPos
				|| A[I].LocalYawDeg != B[I].LocalYawDeg || A[I].StreetId != B[I].StreetId || A[I].WorldPos != B[I].WorldPos || A[I].WorldYawDeg != B[I].WorldYawDeg)
			{
				return false;
			}
		}
		return true;
	}
}

bool EvsWorldComplete::Complete(FEvsWorldDoc& Doc)
{
	FEvsGenPlan Unused;
	return CompleteAndPlan(Doc, Unused);
}

bool EvsWorldComplete::CompleteAndPlan(FEvsWorldDoc& Doc, FEvsGenPlan& OutPlan)
{
	// 1. 門（町ごとに、接続ごとに 1 つ）。
	bool bChanged = EvsTownLayout::CompleteGates(Doc);

	// 2. 町の街路と自動の建物。町は ID の順に扱い、発番の順を文書の並びに左右させない。
	TArray<int32> Order;
	for (int32 I = 0; I < Doc.Towns.Num(); ++I)
	{
		Order.Add(I);
	}
	Order.Sort([&Doc](int32 A, int32 B) { return Doc.Towns[A].Id < Doc.Towns[B].Id; });
	TMap<FString, FEvsTownLayout> Layouts;
	for (const int32 TownIndex : Order)
	{
		// 町の配置は、変えた町だけ、その結果でもう一度確かめ、変わらなくなるまで回す（最大 3 回。DEC-156）。
		// 支道は、そのときの自動の建物をよけて引く（DEC-142）。1 回目は、あとで捨てる古い自動の建物もよけて支道を引き、その支道をよけて新しい建物を置く。
		// 2 回目は、よける物の組が変わるので支道の道筋が変わり、新しい建物にかかって置き直されることがあった（補完が冪等でない。受入 P5、無作為な編集の試験で見つけた）。
		// 変えなかった町は 1 回目で抜けるので、手間は増えない。
		constexpr int32 MaxPasses = 3;
		FEvsTownLayout LastLayout;
		for (int32 Pass = 0; Pass < MaxPasses; ++Pass)
		{
			const TArray<FEvsLayoutGate> Gates = EvsTownLayout::ResolveGates(Doc, Doc.Towns[TownIndex]);
			bool bRebuilt = false;
			FEvsTownLayout Layout = EvsTownLayout::LayoutKeep(Doc, Doc.Towns[TownIndex], Gates, bRebuilt);

			// 街路（支道は手置きの建物の位置から毎回決まるので保存しない）。
			TArray<FEvsStreetDef> Streets;
			TMap<FString, FString> KeyToId;
			for (const FEvsLayoutStreet& Street : Layout.Streets)
			{
				if (Street.Kind == TEXT("access"))
				{
					continue;
				}
				FEvsStreetDef Def;
				Def.Id = Street.DocId.IsEmpty() ? EvsWorldDocOps::IssueId(Doc, TEXT("STR")) : Street.DocId;
				Def.Kind = Street.Kind;
				Def.WidthM = Street.WidthM;
				for (const FVector2D& P : Street.PointsLocal)
				{
					Def.Points.Add(EvsWorldDocOps::QuantizePoint(P));
				}
				if (const FEvsGateDef* Gate = Doc.Towns[TownIndex].Gates.FindByPredicate([&Street](const FEvsGateDef& G) { return !Street.ConnectionId.IsEmpty() && G.ConnectionId == Street.ConnectionId; }))
				{
					Def.GateId = Gate->Id;
				}
				KeyToId.Add(Street.Key, Def.Id);
				Streets.Add(MoveTemp(Def));
			}

			// 建物：手置き・世界固定はそのまま。自動は配置の結果で置き換える（残したものは ID と位置を保つ）。
			TArray<FEvsBuildingDef> Buildings;
			for (const FEvsBuildingDef& B : Doc.Towns[TownIndex].Buildings)
			{
				if (B.Placement != EEvsPlacement::Auto)
				{
					Buildings.Add(B);
				}
			}
			for (const FEvsLayoutBuilding& Placed : Layout.Buildings)
			{
				if (Placed.bManual)
				{
					continue;
				}
				FEvsBuildingDef Def;
				const FEvsBuildingDef* Old = Placed.DocId.IsEmpty() ? nullptr
					: Doc.Towns[TownIndex].Buildings.FindByPredicate([&Placed](const FEvsBuildingDef& B) { return B.Id == Placed.DocId; });
				if (Old)
				{
					Def = *Old;
				}
				else
				{
					Def.Id = EvsWorldDocOps::IssueId(Doc, TEXT("BLD"));
					Def.Type = Placed.Type;
					Def.Placement = EEvsPlacement::Auto;
					Def.LocalPos = EvsWorldDocOps::QuantizePoint(Placed.LocalPos);
					Def.LocalYawDeg = EvsWorldDocOps::QuantizeAngle(Placed.LocalYawDeg);
				}
				// 面する街路の ID。広場に面する建物（配置の「PLAZA」）など、保存した街路に当たらなければ空にする。
				const FString* StreetId = KeyToId.Find(Placed.StreetKey);
				const bool bStoredStreet = Streets.ContainsByPredicate([&Placed](const FEvsStreetDef& S) { return S.Id == Placed.StreetKey; });
				Def.StreetId = StreetId ? *StreetId : (bStoredStreet ? Placed.StreetKey : FString());
				Buildings.Add(MoveTemp(Def));
			}

			FEvsTownDef& Town = Doc.Towns[TownIndex];
			bool bTownChanged = false;
			if (!EvsCmpSameStreets(Town.Streets, Streets))
			{
				Town.Streets = MoveTemp(Streets);
				bTownChanged = true;
			}
			if (!EvsCmpSameBuildings(Town.Buildings, Buildings))
			{
				Town.Buildings = MoveTemp(Buildings);
				bTownChanged = true;
			}
			LastLayout = MoveTemp(Layout);
			bChanged |= bTownChanged;
			if (!bTownChanged)
			{
				break;	// 落ち着いた
			}
			if (Pass == MaxPasses - 1)
			{
				UE_LOG(LogEvsCore, Display, TEXT("補完：町 %s の配置が %d 回で落ち着きませんでした（最後の結果を使います）"), *Town.Id, MaxPasses);
			}
		}
		Layouts.Add(Doc.Towns[TownIndex].Id, MoveTemp(LastLayout));
	}

	// 3. 計画（補完した文書から）。
	OutPlan = EvsWorldGenInternal::BuildPlanCompleted(Doc, Layouts);

	// 4. 橋の ID：「接続×川」の組に 1 つ。新しい組は発番し、渡らなくなった組は一覧から消す（番号は再利用しない）。
	TArray<FEvsBridgeDef> Bridges;
	for (FEvsGenBridge& Bridge : OutPlan.Bridges)
	{
		if (Bridge.bTownStreet)
		{
			// 町の街路用の橋は「町ID/川ID」で決まる名前のままにし、街道の橋の一覧には書かない。
			// ただし、物語の途中で外せる真ん中の長さ（RemovableSpanM）を持つ橋だけは、その定義を一覧へ残す（DEC-321）。
			if (Bridge.RemovableSpanM > 0.0 && !Bridges.ContainsByPredicate([&Bridge](const FEvsBridgeDef& B) { return B.Id == Bridge.Id; }))
			{
				FEvsBridgeDef Def;
				Def.Id = Bridge.Id;
				Def.ConnectionId = Bridge.ConnectionId;
				Def.RiverId = Bridge.RiverId;
				Def.RemovableSpanM = Bridge.RemovableSpanM;
				Bridges.Add(Def);
			}
			continue;
		}
		FEvsBridgeDef* Stored = Doc.Roads.Bridges.FindByPredicate([&Bridge](const FEvsBridgeDef& B) { return B.ConnectionId == Bridge.ConnectionId && B.RiverId == Bridge.RiverId; });
		FString Id;
		if (Stored && !Stored->Id.IsEmpty())
		{
			Id = Stored->Id;
		}
		else if (const FEvsBridgeDef* Added = Bridges.FindByPredicate([&Bridge](const FEvsBridgeDef& B) { return B.ConnectionId == Bridge.ConnectionId && B.RiverId == Bridge.RiverId; }))
		{
			Id = Added->Id;
		}
		else
		{
			Id = EvsWorldDocOps::IssueId(Doc, TEXT("BRG"));
		}
		if (!Bridges.ContainsByPredicate([&Id](const FEvsBridgeDef& B) { return B.Id == Id; }))
		{
			FEvsBridgeDef Def;
			Def.Id = Id;
			Def.ConnectionId = Bridge.ConnectionId;
			Def.RiverId = Bridge.RiverId;
			Def.RemovableSpanM = Stored ? Stored->RemovableSpanM : 0.0;
			Bridges.Add(Def);
		}
		// 同じ組で 2 か所以上渡るときは、2 か所目から「ID#番号」にする（計画の生成と同じ付け方）。
		const int32 Suffix = Bridge.Id.Find(TEXT("#"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		Bridge.Id = Suffix != INDEX_NONE ? Id + Bridge.Id.Mid(Suffix) : Id;
	}
	bool bSameBridges = Bridges.Num() == Doc.Roads.Bridges.Num();
	for (int32 I = 0; bSameBridges && I < Bridges.Num(); ++I)
	{
		bSameBridges = Bridges[I].Id == Doc.Roads.Bridges[I].Id && Bridges[I].ConnectionId == Doc.Roads.Bridges[I].ConnectionId && Bridges[I].RiverId == Doc.Roads.Bridges[I].RiverId
			&& FMath::IsNearlyEqual(Bridges[I].RemovableSpanM, Doc.Roads.Bridges[I].RemovableSpanM);
	}
	if (!bSameBridges)
	{
		Doc.Roads.Bridges = MoveTemp(Bridges);
		bChanged = true;
	}
	return bChanged;
}
