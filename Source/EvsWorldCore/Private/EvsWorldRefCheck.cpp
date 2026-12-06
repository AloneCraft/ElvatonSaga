// 文書の参照の整合（参照の切れ・参照の循環）。実装仕様 04 の CHK-01「参照の整合」の詳しい版。
// 文書だけで判定する。EvsWorldDocOps::Validate は読み込み・保存の門番として最初の違反を文で返すが、
// ここは「どの物のどの項目がどの ID を指しているか」を検査の結果の形（FEvsCheckIssue）で返す。
#include "EvsWorldCheck.h"

namespace
{
	struct FEvsRefOwnerInfo
	{
		const TCHAR* Kind = TEXT("");	// 人に見せる種類の名前
		FString TownId;					// 町の中の物ならその町の ID（町・接続・川・橋は空）
	};

	FEvsCheckIssue MakeRefIssue(const FString& TargetId, const TArray<FString>& Related, const FString& Message)
	{
		FEvsCheckIssue Issue;
		Issue.CheckId = TEXT("CHK-01");
		Issue.Severity = EEvsCheckSeverity::Error;
		Issue.TargetId = TargetId;
		Issue.RelatedIds = Related;
		Issue.Message = Message;
		return Issue;
	}
}

TArray<FEvsRefEdge> EvsWorldCheck::CollectReferences(const FEvsWorldDoc& Doc)
{
	TArray<FEvsRefEdge> Edges;
	auto Add = [&Edges](const FString& Owner, const TCHAR* Field, const FString& Target)
	{
		if (!Target.IsEmpty())
		{
			Edges.Add({ Owner, Field, Target });
		}
	};
	for (const FEvsConnectionDef& Connection : Doc.Roads.Connections)
	{
		Add(Connection.Id, TEXT("fromTown"), Connection.FromTown);
		Add(Connection.Id, TEXT("toTown"), Connection.ToTown);
	}
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		for (const FEvsGateDef& Gate : Town.Gates)
		{
			Add(Gate.Id, TEXT("connectionId"), Gate.ConnectionId);
		}
		for (const FEvsStreetDef& Street : Town.Streets)
		{
			Add(Street.Id, TEXT("gateId"), Street.GateId);
		}
		for (const FEvsBuildingDef& Building : Town.Buildings)
		{
			Add(Building.Id, TEXT("streetId"), Building.StreetId);
		}
	}
	for (const FEvsBridgeDef& Bridge : Doc.Roads.Bridges)
	{
		Add(Bridge.Id, TEXT("connectionId"), Bridge.ConnectionId);
		Add(Bridge.Id, TEXT("riverId"), Bridge.RiverId);
	}
	return Edges;
}

TArray<FEvsCheckIssue> EvsWorldCheck::FindReferenceCycles(const TArray<FEvsRefEdge>& Edges)
{
	TArray<FEvsCheckIssue> Out;

	// 指す先の一覧（物ごと）。物の順番は、最初に出てきた順で固定する。
	TMap<FString, TArray<int32>> Outgoing;
	TArray<FString> Order;
	for (int32 I = 0; I < Edges.Num(); ++I)
	{
		TArray<int32>* List = Outgoing.Find(Edges[I].OwnerId);
		if (!List)
		{
			Order.Add(Edges[I].OwnerId);
			List = &Outgoing.Add(Edges[I].OwnerId);
		}
		List->Add(I);
	}

	enum class EState : uint8 { Unvisited, OnPath, Done };
	TMap<FString, EState> State;
	TArray<FString> PathNodes;		// いまたどっている道の物
	TArray<int32> PathEdges;		// PathNodes[i] から PathNodes[i+1] へ行く参照（添字）
	TSet<FString> Reported;

	struct FWalker
	{
		const TArray<FEvsRefEdge>& Edges;
		const TMap<FString, TArray<int32>>& Outgoing;
		TMap<FString, EState>& State;
		TArray<FString>& PathNodes;
		TArray<int32>& PathEdges;
		TSet<FString>& Reported;
		TArray<FEvsCheckIssue>& Out;

		void Report(int32 StartIndex, int32 ClosingEdge)
		{
			// 輪：PathNodes[StartIndex..] と、そこを結ぶ参照（途中の PathEdges と、最後に戻る ClosingEdge）。
			TArray<FString> Nodes;
			TArray<int32> LoopEdges;
			for (int32 I = StartIndex; I < PathNodes.Num(); ++I)
			{
				Nodes.Add(PathNodes[I]);
				LoopEdges.Add(I + 1 < PathNodes.Num() ? PathEdges[I] : ClosingEdge);
			}
			// 輪の中でいちばん小さい ID から始まるように回す（同じ輪をどこから見つけても同じ結果にする）。
			int32 MinIndex = 0;
			for (int32 I = 1; I < Nodes.Num(); ++I)
			{
				if (Nodes[I] < Nodes[MinIndex])
				{
					MinIndex = I;
				}
			}
			TArray<FString> RotNodes;
			TArray<int32> RotEdges;
			for (int32 I = 0; I < Nodes.Num(); ++I)
			{
				RotNodes.Add(Nodes[(MinIndex + I) % Nodes.Num()]);
				RotEdges.Add(LoopEdges[(MinIndex + I) % Nodes.Num()]);
			}
			const FString Key = FString::Join(RotNodes, TEXT(">"));
			bool bAlready = false;
			Reported.Add(Key, &bAlready);
			if (bAlready)
			{
				return;
			}
			TArray<FString> Steps;
			for (int32 I = 0; I < RotNodes.Num(); ++I)
			{
				Steps.Add(FString::Printf(TEXT("%s の %s"), *RotNodes[I], *Edges[RotEdges[I]].Field));
			}
			TArray<FString> Related;
			for (int32 I = 1; I < RotNodes.Num(); ++I)
			{
				Related.Add(RotNodes[I]);
			}
			Out.Add(MakeRefIssue(RotNodes[0], Related,
				FString::Printf(TEXT("参照が循環しています：%s → %s（たどると自分へ戻ります）"), *FString::Join(Steps, TEXT(" → ")), *RotNodes[0])));
		}

		void Visit(const FString& Node)
		{
			State.Add(Node, EState::OnPath);
			PathNodes.Add(Node);
			if (const TArray<int32>* List = Outgoing.Find(Node))
			{
				for (const int32 EdgeIndex : *List)
				{
					const FString& Next = Edges[EdgeIndex].TargetId;
					const EState* NextState = State.Find(Next);
					if (!NextState)
					{
						PathEdges.Add(EdgeIndex);
						Visit(Next);
						PathEdges.Pop();
					}
					else if (*NextState == EState::OnPath)
					{
						Report(PathNodes.IndexOfByKey(Next), EdgeIndex);
					}
				}
			}
			PathNodes.Pop();
			State.Add(Node, EState::Done);
		}
	};

	FWalker Walker{ Edges, Outgoing, State, PathNodes, PathEdges, Reported, Out };
	for (const FString& Node : Order)
	{
		if (!State.Contains(Node))
		{
			Walker.Visit(Node);
		}
	}
	return Out;
}

TArray<FEvsCheckIssue> EvsWorldCheck::CheckReferences(const FEvsWorldDoc& Doc)
{
	TArray<FEvsCheckIssue> Out;

	// ID から、種類と所属する町を引く。同じ ID が 2 つあれば先のものを使う（重複そのものは Validate が誤りにする）。
	TMap<FString, FEvsRefOwnerInfo> Known;
	auto Register = [&Known](const FString& Id, const TCHAR* Kind, const FString& TownId)
	{
		if (!Id.IsEmpty() && !Known.Contains(Id))
		{
			FEvsRefOwnerInfo Info;
			Info.Kind = Kind;
			Info.TownId = TownId;
			Known.Add(Id, Info);
		}
	};
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		Register(Town.Id, TEXT("町"), FString());
		for (const FEvsGateDef& Gate : Town.Gates) { Register(Gate.Id, TEXT("門"), Town.Id); }
		for (const FEvsStreetDef& Street : Town.Streets) { Register(Street.Id, TEXT("街路"), Town.Id); }
		for (const FEvsBuildingDef& Building : Town.Buildings) { Register(Building.Id, TEXT("建物"), Town.Id); }
	}
	for (const FEvsConnectionDef& Connection : Doc.Roads.Connections) { Register(Connection.Id, TEXT("街道の接続"), FString()); }
	for (const FEvsRiverDef& River : Doc.Sketch.Rivers) { Register(River.Id, TEXT("川"), FString()); }
	for (const FEvsBridgeDef& Bridge : Doc.Roads.Bridges) { Register(Bridge.Id, TEXT("橋"), FString()); }

	// 参照ごとの決まり：指す先の種類と、町の中に限るか。項目の名前で引く（持ち主の種類で変わるものは持ち主の種類も見る）。
	auto ExpectedKind = [](const TCHAR* OwnerKind, const FString& Field) -> const TCHAR*
	{
		if (Field == TEXT("fromTown") || Field == TEXT("toTown")) { return TEXT("町"); }
		if (Field == TEXT("riverId")) { return TEXT("川"); }
		if (Field == TEXT("gateId")) { return TEXT("門"); }
		if (Field == TEXT("streetId")) { return TEXT("街路"); }
		if (Field == TEXT("connectionId")) { return TEXT("街道の接続"); }
		return OwnerKind;	// 来ない（CollectReferences が出す項目だけ）
	};

	const TArray<FEvsRefEdge> Edges = CollectReferences(Doc);
	for (const FEvsRefEdge& Edge : Edges)
	{
		const FEvsRefOwnerInfo* Owner = Known.Find(Edge.OwnerId);
		const TCHAR* OwnerKind = Owner ? Owner->Kind : TEXT("物");
		const TCHAR* Want = ExpectedKind(OwnerKind, Edge.Field);
		const FEvsRefOwnerInfo* Target = Known.Find(Edge.TargetId);
		if (!Target)
		{
			Out.Add(MakeRefIssue(Edge.OwnerId, { Edge.TargetId },
				FString::Printf(TEXT("%s %s の %s が、存在しない ID %s（%s のはず）を指しています"), OwnerKind, *Edge.OwnerId, *Edge.Field, *Edge.TargetId, Want)));
			continue;
		}
		if (FCString::Strcmp(Target->Kind, Want) != 0)
		{
			Out.Add(MakeRefIssue(Edge.OwnerId, { Edge.TargetId },
				FString::Printf(TEXT("%s %s の %s が、%s ではなく %s の ID %s を指しています"), OwnerKind, *Edge.OwnerId, *Edge.Field, Want, Target->Kind, *Edge.TargetId)));
			continue;
		}
		// 門・街路・建物が指す門・街路は、同じ町の中のものに限る。
		const bool bSameTownOnly = Edge.Field == TEXT("gateId") || Edge.Field == TEXT("streetId");
		if (bSameTownOnly && Owner && Owner->TownId != Target->TownId)
		{
			Out.Add(MakeRefIssue(Edge.OwnerId, { Edge.TargetId, Target->TownId },
				FString::Printf(TEXT("%s %s の %s が、別の町（%s）の %s %s を指しています（同じ町 %s の物でなければなりません）"),
					OwnerKind, *Edge.OwnerId, *Edge.Field, *Target->TownId, Want, *Edge.TargetId, *Owner->TownId)));
		}
	}

	Out.Append(FindReferenceCycles(Edges));
	return Out;
}
