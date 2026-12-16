#include "EvsWorldEdit.h"
#include "EvsDungeonGimmick.h"
#include "EvsWorldGen.h"
#include "EvsTownLayout.h"
#include "EvsWorldComplete.h"

namespace
{
	// 建物の余白（03_生成規則.md の定数表）。
	const double BuildingMarginM = 1.5;

	struct FEvsFootprintBox
	{
		FVector2D Center;
		FVector2D AxisX;	// 正面に沿う向き
		FVector2D AxisY;
		FVector2D HalfSize;	// 余白を含む
	};

	FEvsFootprintBox MakeBox(const FEvsBuildingDef& Building)
	{
		const FVector Size = EvsWorldDocOps::BuildingSizeM(Building.Type);
		const double Rad = FMath::DegreesToRadians(Building.LocalYawDeg);
		FEvsFootprintBox Box;
		Box.Center = Building.LocalPos;
		Box.AxisX = FVector2D(FMath::Cos(Rad), FMath::Sin(Rad));
		Box.AxisY = FVector2D(-Box.AxisX.Y, Box.AxisX.X);
		// 建物の正面（幅）は AxisY の向き、奥行は AxisX の向きに取る。
		Box.HalfSize = FVector2D(Size.Y * 0.5 + BuildingMarginM, Size.X * 0.5 + BuildingMarginM);
		return Box;
	}

	// 分離軸の方法で、2つの向きのある長方形が重なるかを調べる。
	bool Overlaps(const FEvsFootprintBox& A, const FEvsFootprintBox& B)
	{
		const FVector2D Axes[4] = { A.AxisX, A.AxisY, B.AxisX, B.AxisY };
		const FVector2D Delta = B.Center - A.Center;
		for (const FVector2D& Axis : Axes)
		{
			const double RadiusA = FMath::Abs(FVector2D::DotProduct(A.AxisX, Axis)) * A.HalfSize.X + FMath::Abs(FVector2D::DotProduct(A.AxisY, Axis)) * A.HalfSize.Y;
			const double RadiusB = FMath::Abs(FVector2D::DotProduct(B.AxisX, Axis)) * B.HalfSize.X + FMath::Abs(FVector2D::DotProduct(B.AxisY, Axis)) * B.HalfSize.Y;
			if (FMath::Abs(FVector2D::DotProduct(Delta, Axis)) > RadiusA + RadiusB)
			{
				return false;
			}
		}
		return true;
	}

	// 長方形の4隅がすべて、町の半径の内側にあるか。
	bool InsideTown(const FEvsFootprintBox& Box, double RadiusM)
	{
		// 余白は半径の判定に含めない（底面そのものが内側にあればよい）。
		const FVector2D Half(Box.HalfSize.X - BuildingMarginM, Box.HalfSize.Y - BuildingMarginM);
		for (int32 Corner = 0; Corner < 4; ++Corner)
		{
			const double SX = (Corner & 1) ? 1.0 : -1.0;
			const double SY = (Corner & 2) ? 1.0 : -1.0;
			const FVector2D Point = Box.Center + Box.AxisX * (Half.X * SX) + Box.AxisY * (Half.Y * SY);
			if (Point.SizeSquared() > RadiusM * RadiusM)
			{
				return false;
			}
		}
		return true;
	}

	bool CheckPlacement(const FEvsTownDef& Town, const FEvsBuildingDef& Candidate, FString& OutError)
	{
		if (!FMath::IsFinite(Candidate.LocalPos.X) || !FMath::IsFinite(Candidate.LocalPos.Y) || !FMath::IsFinite(Candidate.LocalYawDeg))
		{
			OutError = TEXT("位置か向きが数値ではありません");
			return false;
		}
		const FEvsFootprintBox Box = MakeBox(Candidate);
		if (!EvsWorldDocOps::IsLandmarkBuilding(Candidate.Type) && !InsideTown(Box, Town.RadiusM))	// 城は町の外にまたがってよい
		{
			OutError = FString::Printf(TEXT("建物が町「%s」の範囲（半径 %.0fm）からはみ出します"), *Town.Name, Town.RadiusM);
			return false;
		}
		for (const FEvsBuildingDef& Other : Town.Buildings)
		{
			// 自動の建物とは比べない。手置きの建物は利用者の位置に固定で、自動の建物の方が補完でよけて置き直される（03 の G4「区画の置き方」6）。
			if (Other.Id == Candidate.Id || Other.Placement == EEvsPlacement::WorldFixed || Other.Placement == EEvsPlacement::Auto)
			{
				continue;
			}
			if (Overlaps(Box, MakeBox(Other)))
			{
				OutError = FString::Printf(TEXT("建物 %s と重なります"), *Other.Id);
				return false;
			}
		}
		return true;
	}

	// 町の置き場所（中心と半径）が成り立つか。世界の範囲の内側で、ほかの町から離れていること。
	// ExcludeTownId の町は比べない（動かす町自身）。AddTown と MoveTown が共有する。
	bool CheckTownSpot(const FEvsWorldDoc& Doc, const FString& ExcludeTownId, const FVector2D& Center, double RadiusM, FString& OutError)
	{
		if (!FMath::IsFinite(Center.X) || !FMath::IsFinite(Center.Y))
		{
			OutError = TEXT("位置が数値ではありません");
			return false;
		}
		const double Half = Doc.World.SizeM * 0.5;
		const double Reach = RadiusM + 100.0;
		if (FMath::Abs(Center.X) + Reach > Half || FMath::Abs(Center.Y) + Reach > Half)
		{
			OutError = TEXT("町が世界の範囲からはみ出します");
			return false;
		}
		for (const FEvsTownDef& Other : Doc.Towns)
		{
			if (Other.Id != ExcludeTownId && FVector2D::Distance(Other.Center, Center) < Other.RadiusM + RadiusM + 100.0)
			{
				OutError = FString::Printf(TEXT("町「%s」に近すぎます（半径の和 + 100m 以上離すこと）"), *Other.Name);
				return false;
			}
		}
		return true;
	}
}

namespace EvsWorldEditImpl
{
	bool AddBuilding(FEvsWorldDoc& Doc, const FString& TownId, EEvsBuildingType Type, const FVector2D& LocalPos, double LocalYawDeg, FString& OutBuildingId, FString& OutError);
	bool MoveBuilding(FEvsWorldDoc& Doc, const FString& BuildingId, const FVector2D& NewLocalPos, double NewLocalYawDeg, FString& OutError);
	bool RemoveBuilding(FEvsWorldDoc& Doc, const FString& BuildingId, FString& OutError);
	bool MoveTown(FEvsWorldDoc& Doc, const FString& TownId, const FVector2D& NewCenter, FString& OutError);
	bool AddTown(FEvsWorldDoc& Doc, const FVector2D& Center, double RadiusM, FString& OutTownId, FString& OutError);
	bool RemoveTown(FEvsWorldDoc& Doc, const FString& TownId, TArray<FString>& OutRemovedIds, FString& OutError);
	bool AddConnection(FEvsWorldDoc& Doc, const FString& FromTown, const FString& ToTown, FString& OutConnectionId, FString& OutError);
	bool RemoveConnection(FEvsWorldDoc& Doc, const FString& ConnectionId, FString& OutError);
}

bool EvsWorldEditImpl::AddBuilding(FEvsWorldDoc& Doc, const FString& TownId, EEvsBuildingType Type,
	const FVector2D& LocalPos, double LocalYawDeg, FString& OutBuildingId, FString& OutError)
{
	FEvsTownDef* Town = Doc.FindTown(TownId);
	if (!Town)
	{
		OutError = FString::Printf(TEXT("町 %s がありません"), *TownId);
		return false;
	}
	if (Town->Buildings.Num() >= 120)
	{
		OutError = TEXT("1つの町の建物は 120 棟までです");
		return false;
	}
	FEvsBuildingDef Building;
	Building.Type = Type;
	Building.Placement = EEvsPlacement::Manual;
	Building.LocalPos = EvsWorldDocOps::QuantizePoint(LocalPos);
	Building.LocalYawDeg = EvsWorldDocOps::QuantizeAngle(LocalYawDeg);
	if (!CheckPlacement(*Town, Building, OutError))
	{
		return false;
	}
	// 検査に通ってから発番する（通らなかった案で番号を使わない）。
	Building.Id = EvsWorldDocOps::IssueId(Doc, TEXT("BLD"));
	OutBuildingId = Building.Id;
	Town->Buildings.Add(Building);
	// 足した分だけ、その種類の数を増やす（増やさないと、自動で並べた建物が1つ減るだけで、数が変わらない）。
	EvsWorldGen::AdjustQuota(*Town, Type, 1);
	return true;
}

bool EvsWorldEditImpl::MoveBuilding(FEvsWorldDoc& Doc, const FString& BuildingId,
	const FVector2D& NewLocalPos, double NewLocalYawDeg, FString& OutError)
{
	FEvsTownDef* Town = nullptr;
	FEvsBuildingDef* Building = Doc.FindBuilding(BuildingId, &Town);
	if (!Building || !Town)
	{
		OutError = FString::Printf(TEXT("建物 %s がありません"), *BuildingId);
		return false;
	}
	FEvsBuildingDef Candidate = *Building;
	Candidate.LocalPos = EvsWorldDocOps::QuantizePoint(NewLocalPos);
	Candidate.LocalYawDeg = EvsWorldDocOps::QuantizeAngle(NewLocalYawDeg);
	Candidate.Placement = EEvsPlacement::Manual;
	if (!CheckPlacement(*Town, Candidate, OutError))
	{
		return false;
	}
	*Building = Candidate;
	return true;
}

bool EvsWorldEditImpl::RemoveBuilding(FEvsWorldDoc& Doc, const FString& BuildingId, FString& OutError)
{
	for (FEvsTownDef& Town : Doc.Towns)
	{
		const int32 Index = Town.Buildings.IndexOfByPredicate([&BuildingId](const FEvsBuildingDef& Building) { return Building.Id == BuildingId; });
		if (Index != INDEX_NONE)
		{
			EvsWorldGen::AdjustQuota(Town, Town.Buildings[Index].Type, -1);
			Town.Buildings.RemoveAt(Index);
			return true;
		}
	}
	OutError = FString::Printf(TEXT("建物 %s がありません"), *BuildingId);
	return false;
}

bool EvsWorldEditImpl::MoveTown(FEvsWorldDoc& Doc, const FString& TownId, const FVector2D& NewCenter, FString& OutError)
{
	FEvsTownDef* Town = Doc.FindTown(TownId);
	if (!Town)
	{
		OutError = FString::Printf(TEXT("町 %s がありません"), *TownId);
		return false;
	}
	const FVector2D Center = EvsWorldDocOps::QuantizePoint(NewCenter);
	if (!CheckTownSpot(Doc, TownId, Center, Town->RadiusM, OutError))
	{
		return false;
	}
	Town->Center = Center;
	return true;
}

bool EvsWorldEditImpl::AddTown(FEvsWorldDoc& Doc, const FVector2D& CenterIn, double RadiusIn, FString& OutTownId, FString& OutError)
{
	if (!FMath::IsFinite(RadiusIn) || RadiusIn < 60.0 || RadiusIn > 400.0)
	{
		OutError = FString::Printf(TEXT("町の半径は 60〜400m です: %.1f"), RadiusIn);
		return false;
	}
	const double Radius = EvsWorldDocOps::QuantizeLength(RadiusIn);
	const FVector2D Center = EvsWorldDocOps::QuantizePoint(CenterIn);
	if (!CheckTownSpot(Doc, FString(), Center, Radius, OutError))
	{
		return false;
	}
	// 検査に通ってから発番する。
	FEvsTownDef Town;
	Town.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
	Town.Name = Town.Id;
	Town.Center = Center;
	Town.RadiusM = Radius;
	Town.Layout = EEvsTownLayout::Organic;
	// 町ごとに街並みが変わるよう、世界の種と発番の番号から決める（同じ操作なら同じ結果になる）。
	Town.Seed = Doc.World.Seed + (Doc.World.NextSerial - 1);
	// 建物の数の既定は 02_意味データ.md の例にそろえる（合計 30）。
	Town.BuildingQuota.Add(TEXT("House"), 20);
	Town.BuildingQuota.Add(TEXT("Shop"), 6);
	Town.BuildingQuota.Add(TEXT("Inn"), 2);
	Town.BuildingQuota.Add(TEXT("Temple"), 1);
	Town.BuildingQuota.Add(TEXT("Hall"), 1);
	OutTownId = Town.Id;
	Doc.Towns.Add(MoveTemp(Town));
	return true;
}

bool EvsWorldEditImpl::RemoveTown(FEvsWorldDoc& Doc, const FString& TownId, TArray<FString>& OutRemovedIds, FString& OutError)
{
	const int32 Index = Doc.Towns.IndexOfByPredicate([&TownId](const FEvsTownDef& T) { return T.Id == TownId; });
	if (Index == INDEX_NONE)
	{
		OutError = FString::Printf(TEXT("町 %s がありません"), *TownId);
		return false;
	}
	TArray<FString> Removed;
	Removed.Add(TownId);
	for (const FEvsBuildingDef& Building : Doc.Towns[Index].Buildings)
	{
		Removed.Add(Building.Id);
	}
	for (const FEvsGateDef& Gate : Doc.Towns[Index].Gates)
	{
		Removed.Add(Gate.Id);	// 消える町自身の門
	}
	// その町につながる接続、その接続に属する橋と門（両端の町のもの）。
	TSet<FString> RemovedConnections;
	for (const FEvsConnectionDef& Connection : Doc.Roads.Connections)
	{
		if (Connection.FromTown == TownId || Connection.ToTown == TownId)
		{
			RemovedConnections.Add(Connection.Id);
			Removed.Add(Connection.Id);
		}
	}
	for (const FEvsBridgeDef& Bridge : Doc.Roads.Bridges)
	{
		if (RemovedConnections.Contains(Bridge.ConnectionId))
		{
			Removed.Add(Bridge.Id);
		}
	}
	Doc.Towns.RemoveAt(Index);
	Doc.Roads.Connections.RemoveAll([&RemovedConnections](const FEvsConnectionDef& C) { return RemovedConnections.Contains(C.Id); });
	Doc.Roads.Bridges.RemoveAll([&RemovedConnections](const FEvsBridgeDef& B) { return RemovedConnections.Contains(B.ConnectionId); });
	for (FEvsTownDef& Other : Doc.Towns)
	{
		for (const FEvsGateDef& Gate : Other.Gates)
		{
			if (RemovedConnections.Contains(Gate.ConnectionId))
			{
				Removed.Add(Gate.Id);
			}
		}
		Other.Gates.RemoveAll([&RemovedConnections](const FEvsGateDef& G) { return RemovedConnections.Contains(G.ConnectionId); });
	}
	if (Doc.Start.TownId == TownId)
	{
		Doc.Start.TownId.Reset();	// 消えた町は始めの町ではなくなる
	}
	OutRemovedIds = MoveTemp(Removed);
	return true;
}

bool EvsWorldEditImpl::AddConnection(FEvsWorldDoc& Doc, const FString& FromTown, const FString& ToTown, FString& OutConnectionId, FString& OutError)
{
	if (FromTown == ToTown)
	{
		OutError = TEXT("同じ町どうしは街道でつなげません");
		return false;
	}
	if (!Doc.FindTown(FromTown) || !Doc.FindTown(ToTown))
	{
		OutError = FString::Printf(TEXT("町 %s がありません"), Doc.FindTown(FromTown) ? *ToTown : *FromTown);
		return false;
	}
	for (const FEvsConnectionDef& Existing : Doc.Roads.Connections)
	{
		if ((Existing.FromTown == FromTown && Existing.ToTown == ToTown) || (Existing.FromTown == ToTown && Existing.ToTown == FromTown))
		{
			OutError = FString::Printf(TEXT("町 %s と %s は、接続 %s ですでにつながっています"), *FromTown, *ToTown, *Existing.Id);
			return false;
		}
	}
	FEvsConnectionDef Connection;
	Connection.Id = EvsWorldDocOps::IssueId(Doc, TEXT("CON"));
	Connection.FromTown = FromTown;
	Connection.ToTown = ToTown;
	OutConnectionId = Connection.Id;
	Doc.Roads.Connections.Add(MoveTemp(Connection));
	// 両端の門は書かない。次の補完（EvsTownLayout::CompleteGates）が接続から作る。
	return true;
}

bool EvsWorldEditImpl::RemoveConnection(FEvsWorldDoc& Doc, const FString& ConnectionId, FString& OutError)
{
	const int32 Index = Doc.Roads.Connections.IndexOfByPredicate([&ConnectionId](const FEvsConnectionDef& C) { return C.Id == ConnectionId; });
	if (Index == INDEX_NONE)
	{
		OutError = FString::Printf(TEXT("街道の接続 %s がありません"), *ConnectionId);
		return false;
	}
	Doc.Roads.Connections.RemoveAt(Index);
	Doc.Roads.Bridges.RemoveAll([&ConnectionId](const FEvsBridgeDef& B) { return B.ConnectionId == ConnectionId; });
	for (FEvsTownDef& Town : Doc.Towns)
	{
		Town.Gates.RemoveAll([&ConnectionId](const FEvsGateDef& G) { return G.ConnectionId == ConnectionId; });
	}
	return true;
}

// ---- 公開の編集操作：補完した写しへ当て、成り立てば文書を置き換える（DEC-128） ----
// 編集の前に補完しておくと、ほかの町の門・街路・自動の建物は、成り立つ限りそのまま残る（安定性）。
// 成り立たなければ、文書は（補完も含めて）変えない。
namespace
{
	template <typename TOp>
	bool EvsEditOnCompleted(FEvsWorldDoc& Doc, TOp&& Op)
	{
		FEvsWorldDoc Work = Doc;
		EvsWorldComplete::Complete(Work);
		if (!Op(Work))
		{
			return false;
		}
		Doc = MoveTemp(Work);
		return true;
	}
}

bool EvsWorldEdit::AddBuilding(FEvsWorldDoc& Doc, const FString& TownId, EEvsBuildingType Type,
	const FVector2D& LocalPos, double LocalYawDeg, FString& OutBuildingId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work) { return EvsWorldEditImpl::AddBuilding(Work, TownId, Type, LocalPos, LocalYawDeg, OutBuildingId, OutError); });
}

bool EvsWorldEdit::MoveBuilding(FEvsWorldDoc& Doc, const FString& BuildingId, const FVector2D& NewLocalPos, double NewLocalYawDeg, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work) { return EvsWorldEditImpl::MoveBuilding(Work, BuildingId, NewLocalPos, NewLocalYawDeg, OutError); });
}

bool EvsWorldEdit::RemoveBuilding(FEvsWorldDoc& Doc, const FString& BuildingId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work) { return EvsWorldEditImpl::RemoveBuilding(Work, BuildingId, OutError); });
}

bool EvsWorldEdit::MoveTown(FEvsWorldDoc& Doc, const FString& TownId, const FVector2D& NewCenter, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work) { return EvsWorldEditImpl::MoveTown(Work, TownId, NewCenter, OutError); });
}

bool EvsWorldEdit::AddTown(FEvsWorldDoc& Doc, const FVector2D& Center, double RadiusM, FString& OutTownId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work) { return EvsWorldEditImpl::AddTown(Work, Center, RadiusM, OutTownId, OutError); });
}

bool EvsWorldEdit::RemoveTown(FEvsWorldDoc& Doc, const FString& TownId, TArray<FString>& OutRemovedIds, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work) { return EvsWorldEditImpl::RemoveTown(Work, TownId, OutRemovedIds, OutError); });
}

bool EvsWorldEdit::AddConnection(FEvsWorldDoc& Doc, const FString& FromTown, const FString& ToTown, FString& OutConnectionId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work) { return EvsWorldEditImpl::AddConnection(Work, FromTown, ToTown, OutConnectionId, OutError); });
}

bool EvsWorldEdit::AddTrail(FEvsWorldDoc& Doc, const FString& FromTown, const FString& ToTown, const TArray<FVector2D>& Waypoints, FString& OutConnectionId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		if (!EvsWorldEditImpl::AddConnection(Work, FromTown, ToTown, OutConnectionId, OutError))
		{
			return false;
		}
		FEvsConnectionDef* Added = Work.Roads.Connections.FindByPredicate([&OutConnectionId](const FEvsConnectionDef& C) { return C.Id == OutConnectionId; });
		if (!Added)
		{
			OutError = TEXT("足した接続が見つかりません");
			return false;
		}
		Added->Trail = true;
		Added->WidthM = 10.0;	// 山道は、急な面を削った棚の幅を広くとる（歩行格子が 1 升目縮めるので、狭いと切り立った土手の脇で途切れる）。【仮】
		Added->Waypoints.Reset();
		for (const FVector2D& Point : Waypoints)
		{
			Added->Waypoints.Add(EvsWorldDocOps::QuantizePoint(Point));
		}
		return true;
	});
}

bool EvsWorldEdit::RemoveConnection(FEvsWorldDoc& Doc, const FString& ConnectionId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work) { return EvsWorldEditImpl::RemoveConnection(Work, ConnectionId, OutError); });
}

bool EvsWorldEdit::SetStartTown(FEvsWorldDoc& Doc, const FString& TownId, FString& OutError)
{
	if (!TownId.IsEmpty() && !Doc.FindTown(TownId))
	{
		OutError = FString::Printf(TEXT("町 %s がありません"), *TownId);
		return false;
	}
	Doc.Start.TownId = TownId;
	return true;
}

bool EvsWorldEdit::FindFreeSpot(const FEvsWorldDoc& Doc, const FString& TownId, EEvsBuildingType Type, FVector2D& OutLocalPos)
{
	const FEvsTownDef* Town = Doc.FindTown(TownId);
	if (!Town)
	{
		return false;
	}
	FEvsBuildingDef Candidate;
	Candidate.Type = Type;
	// 中心から外へ、らせん状に 4m 刻みで探す。結果は毎回同じになる。
	const int32 MaxSteps = FMath::Square(FMath::CeilToInt32(Town->RadiusM / 4.0) * 2 + 1);
	for (int32 Step = 0; Step < MaxSteps; ++Step)
	{
		const double Radius = 4.0 * FMath::Sqrt(static_cast<double>(Step));
		const double Angle = Step * 2.39996322972865332;
		Candidate.LocalPos = EvsWorldDocOps::QuantizePoint(FVector2D(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle)));
		FString Ignored;
		if (CheckPlacement(*Town, Candidate, Ignored))
		{
			OutLocalPos = Candidate.LocalPos;
			return true;
		}
	}
	return false;
}

bool EvsWorldEdit::CheckTownBuildings(const FEvsTownDef& Town, TArray<FString>& OutErrors)
{
	const int32 ErrorsBefore = OutErrors.Num();
	for (int32 I = 0; I < Town.Buildings.Num(); ++I)
	{
		const FEvsBuildingDef& A = Town.Buildings[I];
		if (A.Placement == EEvsPlacement::WorldFixed)
		{
			continue;
		}
		const FEvsFootprintBox BoxA = MakeBox(A);
		if (!EvsWorldDocOps::IsLandmarkBuilding(A.Type) && !InsideTown(BoxA, Town.RadiusM))
		{
			OutErrors.Add(FString::Printf(TEXT("%s が町「%s」の範囲からはみ出しています"), *A.Id, *Town.Name));
		}
		for (int32 J = I + 1; J < Town.Buildings.Num(); ++J)
		{
			const FEvsBuildingDef& B = Town.Buildings[J];
			if (B.Placement != EEvsPlacement::WorldFixed && Overlaps(BoxA, MakeBox(B)))
			{
				OutErrors.Add(FString::Printf(TEXT("%s と %s が重なっています"), *A.Id, *B.Id));
			}
		}
	}
	return OutErrors.Num() == ErrorsBefore;
}

bool EvsWorldEdit::SetTown(FEvsWorldDoc& Doc, const FString& TownId, const FTownSettings& Settings, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsTownDef* Town = Work.FindTown(TownId);
		if (!Town)
		{
			OutError = FString::Printf(TEXT("町 %s がありません"), *TownId);
			return false;
		}
		if (Settings.Name.IsSet())
		{
			const FString Name = Settings.Name.GetValue().TrimStartAndEnd();
			if (Name.IsEmpty() || Name.Len() > 64)
			{
				OutError = TEXT("町の名前は 1〜64 文字です");
				return false;
			}
			Town->Name = Name;
		}
		if (Settings.RadiusM.IsSet())
		{
			const double R = Settings.RadiusM.GetValue();
			if (!FMath::IsFinite(R) || R < 60.0 || R > 400.0)
			{
				OutError = FString::Printf(TEXT("町の半径は 60〜400m です: %.1f"), R);
				return false;
			}
			Town->RadiusM = EvsWorldDocOps::QuantizePoint(FVector2D(R, 0.0)).X;
		}
		for (const TPair<FString, int32>& Pair : Settings.BuildingQuota)
		{
			EEvsBuildingType Type;
			if (!EvsWorldGen::ParseBuildingType(Pair.Key, Type) || Pair.Value < 0)
			{
				OutError = FString::Printf(TEXT("建物の種類か数が正しくありません: %s = %d"), *Pair.Key, Pair.Value);
				return false;
			}
			// 種類の名前は文書の書き方（House など）にそろえる。
			FString Key = EvsWorldGen::BuildingTypeKey(Type);
			TArray<FString> Same;
			for (const TPair<FString, int32>& Old : Town->BuildingQuota)
			{
				EEvsBuildingType OldType;
				if (EvsWorldGen::ParseBuildingType(Old.Key, OldType) && OldType == Type)
				{
					Same.Add(Old.Key);
				}
			}
			for (const FString& K : Same)
			{
				Town->BuildingQuota.Remove(K);
			}
			if (Pair.Value > 0)
			{
				Town->BuildingQuota.Add(Key, Pair.Value);
			}
		}
		int32 Total = 0;
		for (const TPair<FString, int32>& Pair : Town->BuildingQuota)
		{
			Total += Pair.Value;
		}
		if (Total < 1 || Total > 120)
		{
			OutError = FString::Printf(TEXT("建物の数の合計は 1〜120 です: %d"), Total);
			return false;
		}
		// 手置きの建物の数より少なくはできない（手置きは利用者が消す）。
		for (const FEvsBuildingDef& B : Town->Buildings)
		{
			if (B.Placement == EEvsPlacement::Auto || EvsWorldDocOps::IsLandmarkBuilding(B.Type))	// 城は割り当てに数えない
			{
				continue;
			}
			int32 Manual = 0, Quota = 0;
			for (const FEvsBuildingDef& C : Town->Buildings)
			{
				Manual += (C.Placement != EEvsPlacement::Auto && C.Type == B.Type) ? 1 : 0;
			}
			for (const TPair<FString, int32>& Pair : Town->BuildingQuota)
			{
				EEvsBuildingType T;
				Quota += (EvsWorldGen::ParseBuildingType(Pair.Key, T) && T == B.Type) ? Pair.Value : 0;
			}
			if (Quota < Manual)
			{
				OutError = FString::Printf(TEXT("%s の数を、利用者が置いた %d 棟より少なくはできません（先に建物を消してください）"), EvsWorldGen::BuildingTypeKey(B.Type), Manual);
				return false;
			}
		}
		const bool bRelayout = (Settings.Layout.IsSet() && Settings.Layout.GetValue() != Town->Layout) || (Settings.Seed.IsSet() && Settings.Seed.GetValue() != Town->Seed);
		if (Settings.Layout.IsSet())
		{
			Town->Layout = Settings.Layout.GetValue();
		}
		if (Settings.Seed.IsSet())
		{
			Town->Seed = Settings.Seed.GetValue();
		}
		if (bRelayout)
		{
			// 形式か種を変えたら、町を作り直す（街路と自動の建物を消し、補完に作らせる）。
			Town->Streets.Reset();
			Town->Buildings.RemoveAll([](const FEvsBuildingDef& B) { return B.Placement == EEvsPlacement::Auto; });
		}
		return true;
	});
}

bool EvsWorldEdit::MoveRiverPoint(FEvsWorldDoc& Doc, const FString& RiverId, int32 Index, const FVector2D& NewPos, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsRiverDef* River = Work.Sketch.Rivers.FindByPredicate([&RiverId](const FEvsRiverDef& R) { return R.Id == RiverId; });
		if (!River)
		{
			OutError = FString::Printf(TEXT("川 %s がありません"), *RiverId);
			return false;
		}
		if (!River->Points.IsValidIndex(Index))
		{
			OutError = FString::Printf(TEXT("川 %s に %d 番目の制御点はありません"), *RiverId, Index);
			return false;
		}
		const FVector2D P = EvsWorldDocOps::QuantizePoint(NewPos);
		if (!FMath::IsFinite(P.X) || !FMath::IsFinite(P.Y))
		{
			OutError = TEXT("位置が数値ではありません");
			return false;
		}
		River->Points[Index] = P;
		return true;
	});
}

// ---- 残りの編集操作（回す・山地・森・中継点・保護範囲・複製） ----
namespace
{
	// 点が数値で、世界の範囲の内側か。
	bool EvsEditCheckInWorld(const FEvsWorldDoc& Doc, const FVector2D& P, FString& OutError)
	{
		if (!FMath::IsFinite(P.X) || !FMath::IsFinite(P.Y))
		{
			OutError = TEXT("位置が数値ではありません");
			return false;
		}
		const double Half = Doc.World.SizeM * 0.5;
		if (FMath::Abs(P.X) > Half || FMath::Abs(P.Y) > Half)
		{
			OutError = TEXT("位置が世界の範囲の外です");
			return false;
		}
		return true;
	}

	double EvsEditCross(const FVector2D& O, const FVector2D& A, const FVector2D& B)
	{
		return (A.X - O.X) * (B.Y - O.Y) - (A.Y - O.Y) * (B.X - O.X);
	}

	bool EvsEditInBox(const FVector2D& A, const FVector2D& B, const FVector2D& P)
	{
		return P.X >= FMath::Min(A.X, B.X) && P.X <= FMath::Max(A.X, B.X) && P.Y >= FMath::Min(A.Y, B.Y) && P.Y <= FMath::Max(A.Y, B.Y);
	}

	// 線分 AB と CD が（端で触れる場合も含めて）交わるか。
	bool EvsEditSegmentsTouch(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D)
	{
		const double D1 = EvsEditCross(A, B, C);
		const double D2 = EvsEditCross(A, B, D);
		const double D3 = EvsEditCross(C, D, A);
		const double D4 = EvsEditCross(C, D, B);
		if (((D1 > 0.0 && D2 < 0.0) || (D1 < 0.0 && D2 > 0.0)) && ((D3 > 0.0 && D4 < 0.0) || (D3 < 0.0 && D4 > 0.0)))
		{
			return true;
		}
		return (D1 == 0.0 && EvsEditInBox(A, B, C)) || (D2 == 0.0 && EvsEditInBox(A, B, D))
			|| (D3 == 0.0 && EvsEditInBox(C, D, A)) || (D4 == 0.0 && EvsEditInBox(C, D, B));
	}

	// 多角形が単純か。隣り合わない辺どうしが交わらず、隣り合う辺は共有する頂点でしか触れない。
	bool EvsEditIsSimplePolygon(const TArray<FVector2D>& Poly)
	{
		const int32 N = Poly.Num();
		for (int32 I = 0; I < N; ++I)
		{
			const FVector2D& A = Poly[I];
			const FVector2D& B = Poly[(I + 1) % N];
			for (int32 J = I + 1; J < N; ++J)
			{
				const FVector2D& C = Poly[J];
				const FVector2D& D = Poly[(J + 1) % N];
				const bool bAdjacent = (J == I + 1) || (I == 0 && J == N - 1);
				if (bAdjacent)
				{
					// 共有する頂点から同じ向きへ伸びる（重なって折り返す）なら不可。
					const FVector2D& Shared = (J == I + 1) ? B : A;
					const FVector2D& OtherI = (J == I + 1) ? A : B;
					const FVector2D& OtherJ = (J == I + 1) ? D : C;
					if (EvsEditCross(Shared, OtherI, OtherJ) == 0.0 && FVector2D::DotProduct(OtherI - Shared, OtherJ - Shared) > 0.0)
					{
						return false;
					}
				}
				else if (EvsEditSegmentsTouch(A, B, C, D))
				{
					return false;
				}
			}
		}
		return true;
	}

	template <typename TArr>
	bool EvsEditRemoveById(TArr& Arr, const FString& Id)
	{
		return Arr.RemoveAll([&Id](const typename TArr::ElementType& E) { return E.Id == Id; }) > 0;
	}
}

bool EvsWorldEdit::RotateTown(FEvsWorldDoc& Doc, const FString& TownId, double NewYawDeg, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsTownDef* Town = Work.FindTown(TownId);
		if (!Town)
		{
			OutError = FString::Printf(TEXT("町 %s がありません"), *TownId);
			return false;
		}
		if (!FMath::IsFinite(NewYawDeg))
		{
			OutError = TEXT("向きが数値ではありません");
			return false;
		}
		Town->YawDeg = EvsWorldDocOps::QuantizeAngle(FMath::UnwindDegrees(NewYawDeg));
		return true;
	});
}

bool EvsWorldEdit::MoveMountain(FEvsWorldDoc& Doc, const FString& MountainId, const FVector2D& NewCenter, double NewYawDeg, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsMountainDef* Mountain = Work.Sketch.Mountains.FindByPredicate([&MountainId](const FEvsMountainDef& M) { return M.Id == MountainId; });
		if (!Mountain)
		{
			OutError = FString::Printf(TEXT("山地 %s がありません"), *MountainId);
			return false;
		}
		const FVector2D Center = EvsWorldDocOps::QuantizePoint(NewCenter);
		if (!EvsEditCheckInWorld(Work, Center, OutError))
		{
			return false;
		}
		if (!FMath::IsFinite(NewYawDeg))
		{
			OutError = TEXT("向きが数値ではありません");
			return false;
		}
		Mountain->Center = Center;
		Mountain->YawDeg = EvsWorldDocOps::QuantizeAngle(FMath::UnwindDegrees(NewYawDeg));
		return true;
	});
}

bool EvsWorldEdit::MoveForest(FEvsWorldDoc& Doc, const FString& ForestId, const FVector2D& NewCenter, double NewYawDeg, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsForestDef* Forest = Work.Sketch.Forests.FindByPredicate([&ForestId](const FEvsForestDef& F) { return F.Id == ForestId; });
		if (!Forest)
		{
			OutError = FString::Printf(TEXT("森 %s がありません"), *ForestId);
			return false;
		}
		const FVector2D Center = EvsWorldDocOps::QuantizePoint(NewCenter);
		if (!EvsEditCheckInWorld(Work, Center, OutError))
		{
			return false;
		}
		if (!FMath::IsFinite(NewYawDeg))
		{
			OutError = TEXT("向きが数値ではありません");
			return false;
		}
		Forest->Center = Center;
		Forest->YawDeg = EvsWorldDocOps::QuantizeAngle(FMath::UnwindDegrees(NewYawDeg));
		return true;
	});
}

bool EvsWorldEdit::MoveWaypoint(FEvsWorldDoc& Doc, const FString& ConnectionId, int32 Index, const FVector2D& NewPos, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsConnectionDef* Connection = Work.Roads.Connections.FindByPredicate([&ConnectionId](const FEvsConnectionDef& C) { return C.Id == ConnectionId; });
		if (!Connection)
		{
			OutError = FString::Printf(TEXT("街道の接続 %s がありません"), *ConnectionId);
			return false;
		}
		const bool bBridge = (Index == -2);
		if (bBridge)
		{
			if (!Connection->HasBridgeAt)
			{
				OutError = FString::Printf(TEXT("接続 %s に橋の固定点はありません"), *ConnectionId);
				return false;
			}
		}
		else if (!Connection->Waypoints.IsValidIndex(Index))
		{
			OutError = FString::Printf(TEXT("接続 %s に %d 番目の中継点はありません"), *ConnectionId, Index);
			return false;
		}
		const FVector2D P = EvsWorldDocOps::QuantizePoint(NewPos);
		if (!EvsEditCheckInWorld(Work, P, OutError))
		{
			return false;
		}
		if (bBridge)
		{
			Connection->BridgeAt = P;
		}
		else
		{
			Connection->Waypoints[Index] = P;
		}
		return true;
	});
}

bool EvsWorldEdit::MoveProtectVertex(FEvsWorldDoc& Doc, const FString& AreaId, int32 Index, const FVector2D& NewPos, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsProtectArea* Area = Work.Protect.Areas.FindByPredicate([&AreaId](const FEvsProtectArea& A) { return A.Id == AreaId; });
		if (!Area)
		{
			OutError = FString::Printf(TEXT("保護範囲 %s がありません"), *AreaId);
			return false;
		}
		if (!Area->Polygon.IsValidIndex(Index))
		{
			OutError = FString::Printf(TEXT("保護範囲 %s に %d 番目の頂点はありません"), *AreaId, Index);
			return false;
		}
		const FVector2D P = EvsWorldDocOps::QuantizePoint(NewPos);
		if (!EvsEditCheckInWorld(Work, P, OutError))
		{
			return false;
		}
		TArray<FVector2D> Poly = Area->Polygon;
		Poly[Index] = P;
		if (!EvsEditIsSimplePolygon(Poly))
		{
			OutError = FString::Printf(TEXT("保護範囲 %s の多角形が自分と交わります"), *AreaId);
			return false;
		}
		Area->Polygon = MoveTemp(Poly);
		return true;
	});
}

bool EvsWorldEdit::RemoveMountain(FEvsWorldDoc& Doc, const FString& MountainId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		if (!EvsEditRemoveById(Work.Sketch.Mountains, MountainId))
		{
			OutError = FString::Printf(TEXT("山地 %s がありません"), *MountainId);
			return false;
		}
		return true;
	});
}

bool EvsWorldEdit::RemoveForest(FEvsWorldDoc& Doc, const FString& ForestId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		if (!EvsEditRemoveById(Work.Sketch.Forests, ForestId))
		{
			OutError = FString::Printf(TEXT("森 %s がありません"), *ForestId);
			return false;
		}
		return true;
	});
}

bool EvsWorldEdit::RemoveProtectArea(FEvsWorldDoc& Doc, const FString& AreaId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		if (!EvsEditRemoveById(Work.Protect.Areas, AreaId))
		{
			OutError = FString::Printf(TEXT("保護範囲 %s がありません"), *AreaId);
			return false;
		}
		return true;
	});
}

bool EvsWorldEdit::DuplicateBuilding(FEvsWorldDoc& Doc, const FString& BuildingId, const FVector2D& OffsetLocal, FString& OutNewId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsTownDef* Town = nullptr;
		const FEvsBuildingDef* Source = Work.FindBuilding(BuildingId, &Town);
		if (!Source || !Town)
		{
			OutError = FString::Printf(TEXT("建物 %s がありません"), *BuildingId);
			return false;
		}
		if (!FMath::IsFinite(OffsetLocal.X) || !FMath::IsFinite(OffsetLocal.Y))
		{
			OutError = TEXT("ずらす量が数値ではありません");
			return false;
		}
		return EvsWorldEditImpl::AddBuilding(Work, Town->Id, Source->Type, Source->LocalPos + OffsetLocal, Source->LocalYawDeg, OutNewId, OutError);
	});
}

bool EvsWorldEdit::SetBuildingWorldFixed(FEvsWorldDoc& Doc, const FString& BuildingId, bool bWorldFixed, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsTownDef* Town = nullptr;
		FEvsBuildingDef* Building = Work.FindBuilding(BuildingId, &Town);
		if (!Building || !Town)
		{
			OutError = FString::Printf(TEXT("建物 %s がありません"), *BuildingId);
			return false;
		}
		const bool bIsFixed = Building->Placement == EEvsPlacement::WorldFixed;
		if (bIsFixed == bWorldFixed)
		{
			OutError = FString::Printf(TEXT("建物 %s は、もう%s"), *BuildingId, bWorldFixed ? TEXT("世界固定です") : TEXT("世界固定ではありません"));
			return false;
		}
		if (bWorldFixed)
		{
			Building->WorldPos = EvsWorldDocOps::QuantizePoint(EvsWorldDocOps::TownToWorld(*Town, Building->LocalPos));
			Building->WorldYawDeg = EvsWorldDocOps::QuantizeAngle(FMath::UnwindDegrees(Building->LocalYawDeg + Town->YawDeg));
			Building->Placement = EEvsPlacement::WorldFixed;
		}
		else
		{
			Building->LocalPos = EvsWorldDocOps::QuantizePoint(EvsWorldDocOps::WorldToTown(*Town, Building->WorldPos));
			Building->LocalYawDeg = EvsWorldDocOps::QuantizeAngle(FMath::UnwindDegrees(Building->WorldYawDeg - Town->YawDeg));
			Building->WorldPos = FVector2D::ZeroVector;
			Building->WorldYawDeg = 0.0;
			Building->Placement = EEvsPlacement::Manual;
		}
		return true;
	});
}

bool EvsWorldEdit::RelayoutTown(FEvsWorldDoc& Doc, const FString& TownId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsTownDef* Town = Work.FindTown(TownId);
		if (!Town)
		{
			OutError = FString::Printf(TEXT("町 %s がありません"), *TownId);
			return false;
		}
		Town->Streets.Reset();
		Town->Buildings.RemoveAll([](const FEvsBuildingDef& B) { return B.Placement == EEvsPlacement::Auto; });
		return true;
	});
}

bool EvsWorldEdit::AddProtectArea(FEvsWorldDoc& Doc, const TArray<FVector2D>& Polygon, FString& OutAreaId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		if (Polygon.Num() < 3 || Polygon.Num() > 32)
		{
			OutError = FString::Printf(TEXT("保護範囲の頂点は 3〜32 点です: %d"), Polygon.Num());
			return false;
		}
		TArray<FVector2D> Poly;
		for (const FVector2D& P : Polygon)
		{
			const FVector2D Q = EvsWorldDocOps::QuantizePoint(P);
			if (!EvsEditCheckInWorld(Work, Q, OutError))
			{
				return false;
			}
			Poly.Add(Q);
		}
		if (!EvsEditIsSimplePolygon(Poly))
		{
			OutError = TEXT("保護範囲の多角形が自分と交わります");
			return false;
		}
		FEvsProtectArea Area;
		Area.Id = EvsWorldDocOps::IssueId(Work, TEXT("PRT"));
		Area.Name = TEXT("保護範囲");
		Area.Polygon = MoveTemp(Poly);
		OutAreaId = Area.Id;
		Work.Protect.Areas.Add(MoveTemp(Area));
		return true;
	});
}

bool EvsWorldEdit::SetProtectArea(FEvsWorldDoc& Doc, const FString& AreaId, const FProtectSettings& Settings, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsProtectArea* Area = Work.Protect.Areas.FindByPredicate([&AreaId](const FEvsProtectArea& A) { return A.Id == AreaId; });
		if (!Area)
		{
			OutError = FString::Printf(TEXT("保護範囲 %s がありません"), *AreaId);
			return false;
		}
		Area->KeepTerrain = Settings.KeepTerrain.Get(Area->KeepTerrain);
		Area->NoRoad = Settings.NoRoad.Get(Area->NoRoad);
		Area->NoVegetation = Settings.NoVegetation.Get(Area->NoVegetation);
		Area->NoBuilding = Settings.NoBuilding.Get(Area->NoBuilding);
		return true;
	});
}

bool EvsWorldEdit::SetRiver(FEvsWorldDoc& Doc, const FString& RiverId, TOptional<double> WidthM, TOptional<double> DepthM, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsRiverDef* River = Work.Sketch.Rivers.FindByPredicate([&RiverId](const FEvsRiverDef& R) { return R.Id == RiverId; });
		if (!River)
		{
			OutError = FString::Printf(TEXT("川 %s がありません"), *RiverId);
			return false;
		}
		if (WidthM.IsSet() && (!FMath::IsFinite(WidthM.GetValue()) || WidthM.GetValue() < 6.0 || WidthM.GetValue() > 60.0))
		{
			OutError = FString::Printf(TEXT("川の幅は 6〜60m です: %.1f"), WidthM.GetValue());
			return false;
		}
		if (DepthM.IsSet() && (!FMath::IsFinite(DepthM.GetValue()) || DepthM.GetValue() < 1.0 || DepthM.GetValue() > 6.0))
		{
			OutError = FString::Printf(TEXT("川の深さは 1〜6m です: %.1f"), DepthM.GetValue());
			return false;
		}
		if (WidthM.IsSet())
		{
			River->WidthM = EvsWorldDocOps::QuantizeLength(WidthM.GetValue());
		}
		if (DepthM.IsSet())
		{
			River->DepthM = EvsWorldDocOps::QuantizeLength(DepthM.GetValue());
		}
		return true;
	});
}

bool EvsWorldEdit::ResetGates(FEvsWorldDoc& Doc, const FString& TownId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsTownDef* Town = Work.FindTown(TownId);
		if (!Town)
		{
			OutError = FString::Printf(TEXT("町 %s がありません"), *TownId);
			return false;
		}
		if (Town->Gates.Num() == 0)
		{
			OutError = FString::Printf(TEXT("町 %s には門がありません（街道がつながっていません）"), *TownId);
			return false;
		}
		Town->Gates.Reset();
		Town->Streets.Reset();
		Town->Buildings.RemoveAll([](const FEvsBuildingDef& B) { return B.Placement == EEvsPlacement::Auto; });
		return true;
	});
}

bool EvsWorldEdit::SetTerraces(FEvsWorldDoc& Doc, const FString& TownId, int32 Count, FString& OutError)
{
	if (Count != 0 && (Count < 2 || Count > 6))
	{
		OutError = FString::Printf(TEXT("段の数は 0（普通の町）か 2〜6 です: %d"), Count);
		return false;
	}
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsTownDef* Town = Work.FindTown(TownId);
		if (!Town)
		{
			OutError = FString::Printf(TEXT("町 %s がありません"), *TownId);
			return false;
		}
		if (Town->Terraces == Count)
		{
			OutError = FString::Printf(TEXT("町 %s の段の数は、もう %d です"), *TownId, Count);
			return false;
		}
		// 地面の形と街路の並びが変わるので、門・街路・自動の建物を捨て、補完に作り直させる（ResetGates と同じ）。
		Town->Terraces = Count;
		Town->Gates.Reset();
		Town->Streets.Reset();
		Town->Buildings.RemoveAll([](const FEvsBuildingDef& B) { return B.Placement == EEvsPlacement::Auto; });
		return true;
	});
}

bool EvsWorldEdit::SetWorldSeed(FEvsWorldDoc& Doc, int64 NewSeed, FString& OutError)
{
	if (NewSeed <= 0)
	{
		OutError = FString::Printf(TEXT("世界の種は 1 以上です: %lld"), NewSeed);
		return false;
	}
	if (NewSeed == Doc.World.Seed)
	{
		OutError = FString::Printf(TEXT("世界の種は、もう %lld です"), NewSeed);
		return false;
	}
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		Work.World.Seed = NewSeed;
		return true;
	});
}

namespace
{
	FEvsConnectionDef* EvsEditFindConnection(FEvsWorldDoc& Doc, const FString& ConnectionId, FString& OutError)
	{
		FEvsConnectionDef* Connection = Doc.Roads.Connections.FindByPredicate([&ConnectionId](const FEvsConnectionDef& C) { return C.Id == ConnectionId; });
		if (!Connection)
		{
			OutError = FString::Printf(TEXT("街道の接続 %s がありません"), *ConnectionId);
		}
		return Connection;
	}
}

bool EvsWorldEdit::AddWaypoint(FEvsWorldDoc& Doc, const FString& ConnectionId, int32 Index, const FVector2D& Pos, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsConnectionDef* Connection = EvsEditFindConnection(Work, ConnectionId, OutError);
		if (!Connection)
		{
			return false;
		}
		if (Connection->Waypoints.Num() >= 8)
		{
			OutError = FString::Printf(TEXT("接続 %s の中継点は 8 点までです"), *ConnectionId);
			return false;
		}
		if (Index < 0 || Index > Connection->Waypoints.Num())
		{
			OutError = FString::Printf(TEXT("接続 %s の中継点を足す位置 %d が範囲の外です（0〜%d）"), *ConnectionId, Index, Connection->Waypoints.Num());
			return false;
		}
		const FVector2D P = EvsWorldDocOps::QuantizePoint(Pos);
		if (!EvsEditCheckInWorld(Work, P, OutError))
		{
			return false;
		}
		Connection->Waypoints.Insert(P, Index);
		return true;
	});
}

bool EvsWorldEdit::RemoveWaypoint(FEvsWorldDoc& Doc, const FString& ConnectionId, int32 Index, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsConnectionDef* Connection = EvsEditFindConnection(Work, ConnectionId, OutError);
		if (!Connection)
		{
			return false;
		}
		if (!Connection->Waypoints.IsValidIndex(Index))
		{
			OutError = FString::Printf(TEXT("接続 %s に %d 番目の中継点はありません"), *ConnectionId, Index);
			return false;
		}
		Connection->Waypoints.RemoveAt(Index);
		return true;
	});
}

bool EvsWorldEdit::SetBridgeAt(FEvsWorldDoc& Doc, const FString& ConnectionId, TOptional<FVector2D> Pos, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsConnectionDef* Connection = EvsEditFindConnection(Work, ConnectionId, OutError);
		if (!Connection)
		{
			return false;
		}
		if (!Pos.IsSet())
		{
			if (!Connection->HasBridgeAt)
			{
				OutError = FString::Printf(TEXT("接続 %s の橋の位置は固定されていません"), *ConnectionId);
				return false;
			}
			Connection->HasBridgeAt = false;
			Connection->BridgeAt = FVector2D::ZeroVector;
			return true;
		}
		const FVector2D P = EvsWorldDocOps::QuantizePoint(Pos.GetValue());
		if (!EvsEditCheckInWorld(Work, P, OutError))
		{
			return false;
		}
		Connection->HasBridgeAt = true;
		Connection->BridgeAt = P;
		return true;
	});
}

// ---- 敵の群れ ----
namespace
{
	bool EvsEditCheckEnemyFields(const FString& UnitType, int32 Count, double SpreadM, FString& OutError)
	{
		if (UnitType.IsEmpty())
		{
			OutError = TEXT("敵の種類が空です");
			return false;
		}
		if (Count <= 0)
		{
			OutError = FString::Printf(TEXT("敵の数は 1 以上です: %d"), Count);
			return false;
		}
		if (!FMath::IsFinite(SpreadM) || SpreadM < 0.0)
		{
			OutError = FString::Printf(TEXT("散らばりの半径は 0 以上の数です: %g"), SpreadM);
			return false;
		}
		return true;
	}

	FEvsWorldEnemyGroup* EvsEditFindEnemyGroup(FEvsWorldDoc& Doc, const FString& GroupId, FString& OutError)
	{
		FEvsWorldEnemyGroup* Group = Doc.Enemies.Groups.FindByPredicate([&GroupId](const FEvsWorldEnemyGroup& G) { return G.Id == GroupId; });
		if (!Group)
		{
			OutError = FString::Printf(TEXT("敵の群れ %s がありません"), *GroupId);
		}
		return Group;
	}
}

bool EvsWorldEdit::AddEnemyGroup(FEvsWorldDoc& Doc, const FString& UnitType, int32 Count, const FVector2D& Center, double SpreadM, FString& OutGroupId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		if (!EvsEditCheckEnemyFields(UnitType, Count, SpreadM, OutError))
		{
			return false;
		}
		const FVector2D Q = EvsWorldDocOps::QuantizePoint(Center);
		if (!EvsEditCheckInWorld(Work, Q, OutError))
		{
			return false;
		}
		FEvsWorldEnemyGroup Group;
		Group.Id = EvsWorldDocOps::IssueId(Work, TEXT("ENM"));
		Group.UnitType = UnitType;
		Group.Count = Count;
		Group.Center = Q;
		Group.SpreadM = EvsWorldDocOps::QuantizeLength(SpreadM);
		OutGroupId = Group.Id;
		Work.Enemies.Groups.Add(MoveTemp(Group));
		return true;
	});
}

bool EvsWorldEdit::MoveEnemyGroup(FEvsWorldDoc& Doc, const FString& GroupId, const FVector2D& NewCenter, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsWorldEnemyGroup* Group = EvsEditFindEnemyGroup(Work, GroupId, OutError);
		const FVector2D Q = EvsWorldDocOps::QuantizePoint(NewCenter);
		if (!Group || !EvsEditCheckInWorld(Work, Q, OutError))
		{
			return false;
		}
		Group->Center = Q;
		return true;
	});
}

bool EvsWorldEdit::SetEnemyGroup(FEvsWorldDoc& Doc, const FString& GroupId, const FEnemyGroupSettings& Settings, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsWorldEnemyGroup* Group = EvsEditFindEnemyGroup(Work, GroupId, OutError);
		if (!Group)
		{
			return false;
		}
		const FString UnitType = Settings.UnitType.Get(Group->UnitType);
		const int32 Count = Settings.Count.Get(Group->Count);
		const double SpreadM = Settings.SpreadM.Get(Group->SpreadM);
		if (!EvsEditCheckEnemyFields(UnitType, Count, SpreadM, OutError))
		{
			return false;
		}
		Group->UnitType = UnitType;
		Group->Count = Count;
		Group->SpreadM = EvsWorldDocOps::QuantizeLength(SpreadM);
		return true;
	});
}

bool EvsWorldEdit::RemoveEnemyGroup(FEvsWorldDoc& Doc, const FString& GroupId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		if (!EvsEditRemoveById(Work.Enemies.Groups, GroupId))
		{
			OutError = FString::Printf(TEXT("敵の群れ %s がありません"), *GroupId);
			return false;
		}
		return true;
	});
}

// ---- 宝箱 ----
bool EvsWorldEdit::AddChest(FEvsWorldDoc& Doc, const TArray<FEvsWorldChestItem>& Items, const FVector2D& Center, FString& OutChestId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		if (Items.Num() == 0)
		{
			OutError = TEXT("宝箱の中身が空です");
			return false;
		}
		for (const FEvsWorldChestItem& Line : Items)
		{
			if (Line.Item.IsEmpty() || Line.Count < 1 || Line.Count > 99)
			{
				OutError = FString::Printf(TEXT("宝箱の中身の品は空でなく、個数は 1〜99 です: 「%s」 %d"), *Line.Item, Line.Count);
				return false;
			}
		}
		const FVector2D Q = EvsWorldDocOps::QuantizePoint(Center);
		if (!EvsEditCheckInWorld(Work, Q, OutError))
		{
			return false;
		}
		FEvsWorldChest Chest;
		Chest.Id = EvsWorldDocOps::IssueId(Work, TEXT("CHS"));
		Chest.Center = Q;
		Chest.Items = Items;
		OutChestId = Chest.Id;
		Work.Chests.Chests.Add(MoveTemp(Chest));
		return true;
	});
}

bool EvsWorldEdit::AddDungeon(FEvsWorldDoc& Doc, const FEvsWorldDungeon& Dungeon, FString& OutDungeonId, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		const EvsDungeon::FCheck Check = EvsDungeon::Check(Dungeon.Layout);
		if (!Check.bOk)
		{
			OutError = TEXT("ダンジョンの並びが成り立ちません：") + FString::Join(Check.Errors, TEXT("／"));
			return false;
		}
		const FVector2D Center = EvsDungeon::BoundsCenterM(Dungeon.Layout);
		const FVector2D HalfSize = EvsDungeon::BoundsHalfSizeM(Dungeon.Layout);
		if (!EvsEditCheckInWorld(Work, Center - HalfSize, OutError) || !EvsEditCheckInWorld(Work, Center + HalfSize, OutError))
		{
			return false;
		}
		FEvsWorldDungeon Added = Dungeon;
		Added.Id = EvsWorldDocOps::IssueId(Work, TEXT("DGN"));
		for (FEvsWorldChest& Chest : Added.Chests)
		{
			Chest.Id = EvsWorldDocOps::IssueId(Work, TEXT("CHS"));
			Chest.Center = EvsWorldDocOps::QuantizePoint(Chest.Center);
		}
		for (FEvsWorldEnemyGroup& Group : Added.EnemyGroups)
		{
			Group.Id = EvsWorldDocOps::IssueId(Work, TEXT("ENM"));
			Group.Center = EvsWorldDocOps::QuantizePoint(Group.Center);
		}
		OutDungeonId = Added.Id;
		Work.Dungeons.Dungeons.Add(MoveTemp(Added));
		return true;
	});
}

bool EvsWorldEdit::SetDungeonGimmicks(FEvsWorldDoc& Doc, const FString& DungeonId, const TArray<FEvsWorldGimmick>& Gimmicks, const FEvsWorldChest* KeyChest, FString& OutError)
{
	return EvsEditOnCompleted(Doc, [&](FEvsWorldDoc& Work)
	{
		FEvsWorldDungeon* Dungeon = Work.Dungeons.Dungeons.FindByPredicate([&DungeonId](const FEvsWorldDungeon& D) { return D.Id == DungeonId; });
		if (!Dungeon)
		{
			OutError = FString::Printf(TEXT("ダンジョン %s がありません"), *DungeonId);
			return false;
		}
		TArray<FString> Errors;
		if (!EvsDungeonGimmick::Validate(Dungeon->Layout, Gimmicks, Errors))
		{
			OutError = TEXT("仕掛けが成り立ちません：") + FString::Join(Errors, TEXT("／"));
			return false;
		}
		TSet<FString> Keys;
		for (const FEvsWorldGimmick& G : Gimmicks) { if (!G.Item.IsEmpty()) { Keys.Add(G.Item); } }
		if (!EvsDungeonGimmick::Solvable(Dungeon->Layout, Gimmicks, Keys))
		{
			OutError = TEXT("仕掛けを置くと、入口から出口まで解けなくなります");
			return false;
		}
		Dungeon->Gimmicks = Gimmicks;
		if (KeyChest)
		{
			FEvsWorldChest Added = *KeyChest;
			Added.Id = EvsWorldDocOps::IssueId(Work, TEXT("CHS"));
			Added.Center = EvsWorldDocOps::QuantizePoint(Added.Center);
			Dungeon->Chests.Add(MoveTemp(Added));
		}
		return true;
	});
}

void EvsWorldEdit::ClearDungeons(FEvsWorldDoc& Doc)
{
	Doc.Dungeons.Dungeons.Reset();
}
