#include "EvsWorldComplete.h"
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
		if (!EvsCmpSameStreets(Town.Streets, Streets))
		{
			Town.Streets = MoveTemp(Streets);
			bChanged = true;
		}
		if (!EvsCmpSameBuildings(Town.Buildings, Buildings))
		{
			Town.Buildings = MoveTemp(Buildings);
			bChanged = true;
		}
		Layouts.Add(Town.Id, MoveTemp(Layout));
	}

	// 3. 計画（補完した文書から）。
	OutPlan = EvsWorldGenInternal::BuildPlanCompleted(Doc, Layouts);

	// 4. 橋の ID：「接続×川」の組に 1 つ。新しい組は発番し、渡らなくなった組は一覧から消す（番号は再利用しない）。
	TArray<FEvsBridgeDef> Bridges;
	for (FEvsGenBridge& Bridge : OutPlan.Bridges)
	{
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
			Bridges.Add(Def);
		}
		// 同じ組で 2 か所以上渡るときは、2 か所目から「ID#番号」にする（計画の生成と同じ付け方）。
		const int32 Suffix = Bridge.Id.Find(TEXT("#"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		Bridge.Id = Suffix != INDEX_NONE ? Id + Bridge.Id.Mid(Suffix) : Id;
	}
	bool bSameBridges = Bridges.Num() == Doc.Roads.Bridges.Num();
	for (int32 I = 0; bSameBridges && I < Bridges.Num(); ++I)
	{
		bSameBridges = Bridges[I].Id == Doc.Roads.Bridges[I].Id && Bridges[I].ConnectionId == Doc.Roads.Bridges[I].ConnectionId && Bridges[I].RiverId == Doc.Roads.Bridges[I].RiverId;
	}
	if (!bSameBridges)
	{
		Doc.Roads.Bridges = MoveTemp(Bridges);
		bChanged = true;
	}
	return bChanged;
}
