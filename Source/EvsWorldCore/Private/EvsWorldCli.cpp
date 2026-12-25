#include "EvsWorldCli.h"
#include "EvsWorldCheck.h"
#include "EvsWorldComplete.h"
#include "EvsWorldDirty.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
#include "EvsEnemyPlacement.h"
#include "EvsChestPlacement.h"
#include "EvsDungeonPlacement.h"
#include "EvsDungeonGimmick.h"
#include "EvsWorldEnemies.h"
#include "EvsWorldChestCheck.h"
#include "EvsWorldFix.h"
#include "EvsWorldGen.h"
#include "EvsWorldScale.h"
#include "EvsWalkGrid.h"
#include "EvsVegetation.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformTime.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	FString EvsCliJoin(const FString& Root, const FString& WorldId)
	{
		return FPaths::ConvertRelativePathToFull(Root / WorldId);
	}

	bool EvsCliIsProtected(const FString& WorldId)
	{
		return WorldId.Equals(TEXT("T1"), ESearchCase::IgnoreCase);	// 正本の試験世界は書き換えない
	}

	TSharedPtr<FJsonObject> EvsCliIssueJson(const FEvsCheckIssue& Issue)
	{
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("check"), Issue.CheckId);
		O->SetStringField(TEXT("severity"), Issue.Severity == EEvsCheckSeverity::Error ? TEXT("error") : TEXT("warning"));
		O->SetStringField(TEXT("target"), Issue.TargetId);
		O->SetStringField(TEXT("message"), Issue.ToString());
		return O;
	}

	// 検査を走らせ、報告へ書く。誤りの数を返す。
	int32 EvsCliCheck(const FEvsWorldDoc& Doc, const FEvsGenPlan& Plan, TSharedPtr<FJsonObject> Out, TArray<FEvsCheckIssue>* OutIssues = nullptr)
	{
		TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);
		Issues.Append(EvsWorldEnemies::CheckWithDefaultTypes(Doc));	// 敵の群れ（群れが無ければ何も足さない）
		Issues.Append(EvsWorldChestCheck::CheckWithDefaultItems(Doc));	// 宝箱（宝箱が無ければ何も足さない）
		TArray<TSharedPtr<FJsonValue>> List;
		int32 Errors = 0;
		for (const FEvsCheckIssue& Issue : Issues)
		{
			List.Add(MakeShared<FJsonValueObject>(EvsCliIssueJson(Issue)));
			Errors += Issue.Severity == EEvsCheckSeverity::Error ? 1 : 0;
		}
		Out->SetArrayField(TEXT("issues"), List);
		Out->SetNumberField(TEXT("errors"), Errors);
		TArray<TSharedPtr<FJsonValue>> NotRun;
		for (const FEvsCheckNotRun& Item : EvsWorldCheck::ListNotRun())
		{
			NotRun.Add(MakeShared<FJsonValueString>(Item.CheckId + TEXT("：") + Item.Reason));
		}
		Out->SetArrayField(TEXT("notRun"), NotRun);
		if (OutIssues)
		{
			*OutIssues = Issues;
		}
		return Errors;
	}

	void EvsCliHashes(const FEvsGenPlan& Plan, TSharedPtr<FJsonObject> Out)
	{
		Out->SetStringField(TEXT("planHash"), EvsWorldGen::PlanHash(Plan));
		TSharedPtr<FJsonObject> Parts = MakeShared<FJsonObject>();
		TMap<FString, FString> Map = EvsWorldGen::PlanHashParts(Plan);
		Map.KeySort([](const FString& A, const FString& B) { return A < B; });
		for (const TPair<FString, FString>& Pair : Map)
		{
			Parts->SetStringField(Pair.Key, Pair.Value);
		}
		Out->SetObjectField(TEXT("parts"), Parts);
	}

	bool EvsCliVec(const TSharedPtr<FJsonObject>& O, const TCHAR* Name, FVector2D& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (!O->TryGetArrayField(Name, A) || A->Num() != 2)
		{
			return false;
		}
		Out = FVector2D((*A)[0]->AsNumber(), (*A)[1]->AsNumber());
		return true;
	}

	// 編集操作の 1 段を当てる。成り立たなければ理由を返す。
	bool EvsCliApplyOp(FEvsWorldDoc& Doc, const TSharedPtr<FJsonObject>& Op, FString& OutError)
	{
		const FString Kind = Op->GetStringField(TEXT("op"));
		const FString Id = Op->GetStringField(TEXT("id"));
		if (Kind == TEXT("moveTown"))
		{
			FVector2D Center;
			if (!EvsCliVec(Op, TEXT("center"), Center)) { OutError = TEXT("center がありません"); return false; }
			return EvsWorldEdit::MoveTown(Doc, Id, Center, OutError);
		}
		if (Kind == TEXT("moveBuilding"))
		{
			FVector2D Pos;
			if (!EvsCliVec(Op, TEXT("localPos"), Pos)) { OutError = TEXT("localPos がありません"); return false; }
			double Yaw = 0.0;
			Op->TryGetNumberField(TEXT("localYawDeg"), Yaw);
			return EvsWorldEdit::MoveBuilding(Doc, Id, Pos, Yaw, OutError);
		}
		if (Kind == TEXT("setTown"))
		{
			EvsWorldEdit::FTownSettings Settings;
			double Radius = 0.0;
			if (Op->TryGetNumberField(TEXT("radiusM"), Radius)) { Settings.RadiusM = Radius; }
			const TSharedPtr<FJsonObject>* Quota = nullptr;
			if (Op->TryGetObjectField(TEXT("buildingQuota"), Quota))
			{
				for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Quota)->Values)
				{
					Settings.BuildingQuota.Add(Pair.Key, static_cast<int32>(Pair.Value->AsNumber()));
				}
			}
			FString Layout;
			if (Op->TryGetStringField(TEXT("layout"), Layout))
			{
				if (Layout.Equals(TEXT("grid"), ESearchCase::IgnoreCase)) { Settings.Layout = EEvsTownLayout::Grid; }
				else if (Layout.Equals(TEXT("organic"), ESearchCase::IgnoreCase)) { Settings.Layout = EEvsTownLayout::Organic; }
				else { OutError = FString::Printf(TEXT("layout は organic か grid です: %s"), *Layout); return false; }
			}
			double Seed = 0.0;
			if (Op->TryGetNumberField(TEXT("seed"), Seed)) { Settings.Seed = static_cast<int64>(Seed); }
			FString TownName;
			if (Op->TryGetStringField(TEXT("name"), TownName)) { Settings.Name = TownName; }
			return EvsWorldEdit::SetTown(Doc, Id, Settings, OutError);
		}
		if (Kind == TEXT("moveRiverPoint"))
		{
			FVector2D Pos;
			double Index = 0.0;
			if (!EvsCliVec(Op, TEXT("pos"), Pos) || !Op->TryGetNumberField(TEXT("index"), Index)) { OutError = TEXT("index か pos がありません"); return false; }
			return EvsWorldEdit::MoveRiverPoint(Doc, Id, static_cast<int32>(Index), Pos, OutError);
		}
		// 04 の操作一覧の残り（DEC-165）。
		auto Num = [&Op](const TCHAR* Name, double Default) { double V = Default; Op->TryGetNumberField(Name, V); return V; };
		auto Str = [&Op](const TCHAR* Name) { FString V; Op->TryGetStringField(Name, V); return V; };
		auto Bool = [&Op](const TCHAR* Name, bool Default) { bool V = Default; Op->TryGetBoolField(Name, V); return V; };
		FString Ignored;
		if (Kind == TEXT("rotateTown")) { return EvsWorldEdit::RotateTown(Doc, Id, Num(TEXT("yawDeg"), 0.0), OutError); }
		if (Kind == TEXT("addTown"))
		{
			FVector2D Center;
			if (!EvsCliVec(Op, TEXT("center"), Center)) { OutError = TEXT("center がありません"); return false; }
			FString NewTownId;
			if (!EvsWorldEdit::AddTown(Doc, Center, Num(TEXT("radiusM"), 120.0), NewTownId, OutError)) { return false; }
			// name があれば、足した町の名前にする（足した町は ID が名前）。
			if (!Str(TEXT("name")).IsEmpty())
			{
				EvsWorldEdit::FTownSettings Named;
				Named.Name = Str(TEXT("name"));
				return EvsWorldEdit::SetTown(Doc, NewTownId, Named, OutError);
			}
			return true;
		}
		if (Kind == TEXT("setStartTown")) { return EvsWorldEdit::SetStartTown(Doc, Id, OutError); }
		if (Kind == TEXT("removeTown")) { TArray<FString> Removed; return EvsWorldEdit::RemoveTown(Doc, Id, Removed, OutError); }
		if (Kind == TEXT("relayoutTown")) { return EvsWorldEdit::RelayoutTown(Doc, Id, OutError); }
		if (Kind == TEXT("resetGates")) { return EvsWorldEdit::ResetGates(Doc, Id, OutError); }
		if (Kind == TEXT("setTerraces"))
		{
			double Count = 0.0;
			if (!Op->TryGetNumberField(TEXT("count"), Count)) { OutError = TEXT("count（0 か 2〜6）がありません"); return false; }
			return EvsWorldEdit::SetTerraces(Doc, Id, static_cast<int32>(Count), OutError);
		}
		if (Kind == TEXT("addTrail"))
		{
			TArray<FVector2D> Points;
			const TArray<TSharedPtr<FJsonValue>>* Raw = nullptr;
			if (Op->TryGetArrayField(TEXT("waypoints"), Raw))
			{
				for (const TSharedPtr<FJsonValue>& Item : *Raw)
				{
					const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
					if (Item.IsValid() && Item->TryGetArray(Pair) && Pair->Num() == 2)
					{
						Points.Add(FVector2D((*Pair)[0]->AsNumber(), (*Pair)[1]->AsNumber()));
					}
				}
			}
			return EvsWorldEdit::AddTrail(Doc, Str(TEXT("from")), Str(TEXT("to")), Points, Ignored, OutError);
		}
		if (Kind == TEXT("addBuilding"))
		{
			EEvsBuildingType Type;
			FVector2D Pos;
			if (!EvsWorldGen::ParseBuildingType(Str(TEXT("type")), Type)) { OutError = TEXT("type（House・Shop・Inn・Temple・Hall・Castle・GrandStair）がありません"); return false; }
			if (!EvsCliVec(Op, TEXT("localPos"), Pos)) { OutError = TEXT("localPos がありません"); return false; }
			return EvsWorldEdit::AddBuilding(Doc, Id, Type, Pos, Num(TEXT("localYawDeg"), 0.0), Ignored, OutError);
		}
		if (Kind == TEXT("removeBuilding")) { return EvsWorldEdit::RemoveBuilding(Doc, Id, OutError); }
		if (Kind == TEXT("duplicateBuilding"))
		{
			FVector2D Offset;
			if (!EvsCliVec(Op, TEXT("offset"), Offset)) { OutError = TEXT("offset がありません"); return false; }
			return EvsWorldEdit::DuplicateBuilding(Doc, Id, Offset, Ignored, OutError);
		}
		if (Kind == TEXT("setBuildingWorldFixed")) { return EvsWorldEdit::SetBuildingWorldFixed(Doc, Id, Bool(TEXT("worldFixed"), true), OutError); }
		if (Kind == TEXT("addConnection")) { return EvsWorldEdit::AddConnection(Doc, Str(TEXT("from")), Str(TEXT("to")), Ignored, OutError); }
		if (Kind == TEXT("removeConnection")) { return EvsWorldEdit::RemoveConnection(Doc, Id, OutError); }
		if (Kind == TEXT("moveWaypoint") || Kind == TEXT("addWaypoint"))
		{
			FVector2D Pos;
			if (!EvsCliVec(Op, TEXT("pos"), Pos)) { OutError = TEXT("pos がありません"); return false; }
			const int32 Index = static_cast<int32>(Num(TEXT("index"), 0.0));
			return Kind == TEXT("moveWaypoint") ? EvsWorldEdit::MoveWaypoint(Doc, Id, Index, Pos, OutError) : EvsWorldEdit::AddWaypoint(Doc, Id, Index, Pos, OutError);
		}
		if (Kind == TEXT("removeWaypoint")) { return EvsWorldEdit::RemoveWaypoint(Doc, Id, static_cast<int32>(Num(TEXT("index"), 0.0)), OutError); }
		if (Kind == TEXT("setBridgeAt"))
		{
			FVector2D Pos;
			return EvsWorldEdit::SetBridgeAt(Doc, Id, EvsCliVec(Op, TEXT("pos"), Pos) ? TOptional<FVector2D>(Pos) : TOptional<FVector2D>(), OutError);
		}
		if (Kind == TEXT("setRiver"))
		{
			double W = 0.0, D = 0.0;
			return EvsWorldEdit::SetRiver(Doc, Id, Op->TryGetNumberField(TEXT("widthM"), W) ? TOptional<double>(W) : TOptional<double>(),
				Op->TryGetNumberField(TEXT("depthM"), D) ? TOptional<double>(D) : TOptional<double>(), OutError);
		}
		if (Kind == TEXT("moveMountain") || Kind == TEXT("moveForest"))
		{
			FVector2D Center;
			if (!EvsCliVec(Op, TEXT("center"), Center)) { OutError = TEXT("center がありません"); return false; }
			return Kind == TEXT("moveMountain") ? EvsWorldEdit::MoveMountain(Doc, Id, Center, Num(TEXT("yawDeg"), 0.0), OutError) : EvsWorldEdit::MoveForest(Doc, Id, Center, Num(TEXT("yawDeg"), 0.0), OutError);
		}
		if (Kind == TEXT("removeMountain")) { return EvsWorldEdit::RemoveMountain(Doc, Id, OutError); }
		if (Kind == TEXT("removeForest")) { return EvsWorldEdit::RemoveForest(Doc, Id, OutError); }
		if (Kind == TEXT("addProtectArea"))
		{
			const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
			TArray<FVector2D> Poly;
			if (Op->TryGetArrayField(TEXT("polygon"), Points))
			{
				for (const TSharedPtr<FJsonValue>& V : *Points)
				{
					const TArray<TSharedPtr<FJsonValue>>& XY = V->AsArray();
					if (XY.Num() == 2) { Poly.Add(FVector2D(XY[0]->AsNumber(), XY[1]->AsNumber())); }
				}
			}
			return EvsWorldEdit::AddProtectArea(Doc, Poly, Ignored, OutError);
		}
		if (Kind == TEXT("setProtectArea"))
		{
			EvsWorldEdit::FProtectSettings Settings;
			bool B = false;
			if (Op->TryGetBoolField(TEXT("keepTerrain"), B)) { Settings.KeepTerrain = B; }
			if (Op->TryGetBoolField(TEXT("noRoad"), B)) { Settings.NoRoad = B; }
			if (Op->TryGetBoolField(TEXT("noVegetation"), B)) { Settings.NoVegetation = B; }
			if (Op->TryGetBoolField(TEXT("noBuilding"), B)) { Settings.NoBuilding = B; }
			return EvsWorldEdit::SetProtectArea(Doc, Id, Settings, OutError);
		}
		if (Kind == TEXT("moveProtectVertex"))
		{
			FVector2D Pos;
			if (!EvsCliVec(Op, TEXT("pos"), Pos)) { OutError = TEXT("pos がありません"); return false; }
			return EvsWorldEdit::MoveProtectVertex(Doc, Id, static_cast<int32>(Num(TEXT("index"), 0.0)), Pos, OutError);
		}
		if (Kind == TEXT("removeProtectArea")) { return EvsWorldEdit::RemoveProtectArea(Doc, Id, OutError); }
		if (Kind == TEXT("setWorldSeed")) { return EvsWorldEdit::SetWorldSeed(Doc, static_cast<int64>(Num(TEXT("seed"), 0.0)), OutError); }
		OutError = FString::Printf(TEXT("知らない操作です: %s"), *Kind);
		return false;
	}

	FString EvsCliIssueKey(const FEvsCheckIssue& Issue)
	{
		return Issue.CheckId + TEXT("|") + Issue.TargetId + TEXT("|") + Issue.Message;
	}
}

FEvsCliResult EvsWorldCli::Run(const FString& WorldsRoot, const TMap<FString, FString>& Args)
{
	return Run(WorldsRoot, Args, FDungeonLayoutMaker());
}

FEvsCliResult EvsWorldCli::Run(const FString& WorldsRoot, const TMap<FString, FString>& Args, const FDungeonLayoutMaker& MakeLayout)
{
	FEvsCliResult R;
	R.Report = MakeShared<FJsonObject>();
	auto Fail = [&R](int32 Code, const FString& Message)
	{
		R.ExitCode = Code;
		R.Messages.Add(Message);
		R.Report->SetStringField(TEXT("error"), Message);
		return R;
	};
	const FString WorldId = Args.FindRef(TEXT("world"));
	const FString Op = Args.Contains(TEXT("op")) ? Args.FindRef(TEXT("op")) : FString(TEXT("check"));
	R.Report->SetStringField(TEXT("world"), WorldId);
	R.Report->SetStringField(TEXT("op"), Op);
	if (WorldId.IsEmpty())
	{
		return Fail(2, TEXT("world=<世界ID> を指定してください"));
	}
	const FString Dir = EvsCliJoin(WorldsRoot, WorldId);
	if (!FPaths::DirectoryExists(Dir))
	{
		return Fail(2, FString::Printf(TEXT("世界のフォルダーがありません: %s"), *Dir));
	}
	const double LoadStart = FPlatformTime::Seconds();
	FEvsWorldDoc Doc;
	TArray<FString> LoadErrors;
	if (!EvsWorldDocIO::Load(Dir, Doc, LoadErrors))
	{
		R.Messages.Append(LoadErrors);
		return Fail(1, FString::Printf(TEXT("読み込めません（制約の検査 CHK-01・02 に不合格）：%s"), *FString::Join(LoadErrors, TEXT(" / "))));
	}
	const double LoadSeconds = FPlatformTime::Seconds() - LoadStart;

	if (Op == TEXT("check") || Op == TEXT("hash"))
	{
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		EvsCliHashes(Plan, R.Report);
		if (Op == TEXT("hash"))
		{
			// rect=x0,y0,x1,y1 で、四角い範囲の部分ハッシュも出す（DEC-159）。
			TArray<FString> Parts;
			if (Args.FindRef(TEXT("rect")).ParseIntoArray(Parts, TEXT(",")) == 4)
			{
				const FBox2D Rect(FVector2D(FCString::Atod(*Parts[0]), FCString::Atod(*Parts[1])), FVector2D(FCString::Atod(*Parts[2]), FCString::Atod(*Parts[3])));
				const FString RectHash = EvsWorldGen::PlanHashInRect(Doc, Plan, Rect);
				R.Report->SetStringField(TEXT("rectHash"), RectHash);
				R.Messages.Add(FString::Printf(TEXT("範囲 (%s) の部分ハッシュ：%s"), *Args.FindRef(TEXT("rect")), *RectHash));
			}
			R.ExitCode = 0;
			R.Messages.Add(FString::Printf(TEXT("世界 %s の計画ハッシュ：%s"), *WorldId, *EvsWorldGen::PlanHash(Plan)));
			return R;
		}
		const int32 Errors = EvsCliCheck(Doc, Plan, R.Report);
		R.ExitCode = Errors == 0 ? 0 : 1;
		R.Messages.Add(FString::Printf(TEXT("世界 %s：町 %d・建物 %d・街路 %d・街道 %d・橋 %d。検査の誤り %d（未確認の項目は合格ではありません）"),
			*WorldId, Doc.Towns.Num(), Plan.Buildings.Num(), Plan.Streets.Num(), Plan.Highways.Num(), Plan.Bridges.Num(), Errors));
		return R;
	}

	if (Op == TEXT("edit"))
	{
		const FString ScriptPath = Args.FindRef(TEXT("script"));
		FString ScriptText;
		if (ScriptPath.IsEmpty() || !FPaths::FileExists(ScriptPath) || !FFileHelper::LoadFileToString(ScriptText, *ScriptPath))
		{
			return Fail(2, FString::Printf(TEXT("script=<編集の JSON> を読めません: %s"), *ScriptPath));
		}
		TSharedPtr<FJsonObject> Script;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ScriptText);
		const TArray<TSharedPtr<FJsonValue>>* Ops = nullptr;
		if (!FJsonSerializer::Deserialize(Reader, Script) || !Script.IsValid() || !Script->TryGetArrayField(TEXT("ops"), Ops))
		{
			return Fail(2, TEXT("編集の JSON に ops の配列がありません"));
		}
		FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		TArray<FEvsCheckIssue> Current = EvsWorldCheck::Run(Doc, Plan);
		// 増分の生成：各段の編集で、前の状態から変わった範囲（汚れ範囲。専用タブの増分の反映と同じ計算）を報告に出す。
		// 計画はいつも文書の全体から作る（増分は反映が作り直す範囲を絞る最適化で、計画の結果は変えない。DEC-130）。
		// 比べる元は補完した文書と、その計画（補完の前の文書から作った計画は、自動の建物の ID が仮の名前になる）。
		FEvsWorldDoc AppliedDoc = Doc;
		EvsWorldComplete::Complete(AppliedDoc);
		FEvsGenPlan AppliedPlan = EvsWorldGen::BuildPlan(AppliedDoc);
		TArray<TSharedPtr<FJsonValue>> Steps;
		int32 Refused = 0;
		for (int32 Index = 0; Index < Ops->Num(); ++Index)
		{
			const TSharedPtr<FJsonObject> OpObject = (*Ops)[Index]->AsObject();
			TSharedPtr<FJsonObject> Step = MakeShared<FJsonObject>();
			Step->SetNumberField(TEXT("index"), Index);
			Step->SetStringField(TEXT("op"), OpObject.IsValid() ? OpObject->GetStringField(TEXT("op")) : FString());
			FEvsWorldDoc Work = Doc;
			FString Error;
			bool bApplied = OpObject.IsValid() && EvsCliApplyOp(Work, OpObject, Error);
			if (bApplied)
			{
				// 専用タブと同じく、新しく出る誤りがあれば断る（文書は前のまま）。
				const FEvsGenPlan WorkPlan = EvsWorldGen::BuildPlan(Work);
				const TArray<FEvsCheckIssue> After = EvsWorldCheck::Run(Work, WorkPlan);
				TSet<FString> Before;
				for (const FEvsCheckIssue& Issue : Current)
				{
					if (Issue.Severity == EEvsCheckSeverity::Error) { Before.Add(EvsCliIssueKey(Issue)); }
				}
				TArray<FString> New;
				for (const FEvsCheckIssue& Issue : After)
				{
					if (Issue.Severity == EEvsCheckSeverity::Error && !Before.Contains(EvsCliIssueKey(Issue))) { New.Add(Issue.ToString()); }
				}
				// -allowErrors：誤りが出ても当てる（例：町を目当ての位置へ置き、続けて -op=fix で近くの置ける所へ寄せる）。
				// 当てたときは、出た誤りを段の記録に残す。既定では、新しい誤りが出る編集は断る。
				if (New.Num() > 0 && Args.Contains(TEXT("allowErrors")))
				{
					Step->SetStringField(TEXT("newErrors"), FString::Join(New, TEXT(" / ")));
					New.Reset();
				}
				if (New.Num() > 0)
				{
					bApplied = false;
					Error = TEXT("検査で誤りが出るため断りました：") + FString::Join(New, TEXT(" / "));
				}
				else
				{
					const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(AppliedDoc, AppliedPlan, Work, WorkPlan);
					TSharedPtr<FJsonObject> DirtyJson = MakeShared<FJsonObject>();
					DirtyJson->SetBoolField(TEXT("full"), Dirty.bFull);
					DirtyJson->SetNumberField(TEXT("areaFraction"), Dirty.bFull ? 1.0 : Dirty.AreaFraction);
					DirtyJson->SetNumberField(TEXT("actors"), Dirty.ActorIds.Num());
					DirtyJson->SetNumberField(TEXT("tiles"), Dirty.Tiles.Num());
					Step->SetObjectField(TEXT("dirty"), DirtyJson);
					AppliedDoc = Work;
					AppliedPlan = WorkPlan;
					Doc = MoveTemp(Work);
					Plan = WorkPlan;
					Current = After;
				}
			}
			if (!bApplied)
			{
				++Refused;
				Step->SetStringField(TEXT("refused"), Error);
			}
			Step->SetBoolField(TEXT("applied"), bApplied);
			EvsCliHashes(Plan, Step);
			int32 Errors = 0;
			for (const FEvsCheckIssue& Issue : Current) { Errors += Issue.Severity == EEvsCheckSeverity::Error ? 1 : 0; }
			Step->SetNumberField(TEXT("errors"), Errors);
			Steps.Add(MakeShared<FJsonValueObject>(Step));
			R.Messages.Add(FString::Printf(TEXT("%d 段目 %s：%s"), Index + 1, *Step->GetStringField(TEXT("op")), bApplied ? TEXT("反映") : *(TEXT("断った（") + Error + TEXT("）"))));
		}
		R.Report->SetArrayField(TEXT("steps"), Steps);
		const int32 FinalErrors = EvsCliCheck(Doc, Plan, R.Report);
		if (Args.Contains(TEXT("save")))
		{
			if (EvsCliIsProtected(WorldId))
			{
				return Fail(2, TEXT("正本の T1 へは保存しません（save を外してください）"));
			}
			TArray<FString> SaveErrors;
			if (!EvsWorldDocIO::Save(Dir, Doc, SaveErrors))
			{
				return Fail(2, TEXT("保存できません：") + FString::Join(SaveErrors, TEXT(" / ")));
			}
			R.Messages.Add(FString::Printf(TEXT("保存しました: %s"), *Dir));
		}
		R.ExitCode = (Refused == 0 && FinalErrors == 0) ? 0 : 1;
		return R;
	}

	if (Op == TEXT("fix"))
	{
		// 検査の誤りを、修正候補（EvsWorldFix）の最初の合格する候補で直す。1 回ごとに、候補を当てて検査し直し、誤りが減ったときだけ採る。
		// 誤りが減ったときだけ保存する（dry があれば保存しない）。どの候補を当てたか・断ったかを報告の fixes に残す。
		// prefer=<町ID>:coast|high,… で、広い範囲から探すときの好み（海ぞい・標高の高い所）を町ごとに渡せる。
		TMap<FString, EEvsTownSitePref> Prefs;
		TArray<FString> PreferParts;
		Args.FindRef(TEXT("prefer")).ParseIntoArray(PreferParts, TEXT(","));
		for (const FString& Part : PreferParts)
		{
			FString TownId, Kind;
			if (!Part.Split(TEXT(":"), &TownId, &Kind))
			{
				return Fail(2, FString::Printf(TEXT("prefer は 町ID:coast か 町ID:high をコンマで並べます: %s"), *Part));
			}
			if (Kind.Equals(TEXT("coast"), ESearchCase::IgnoreCase)) { Prefs.Add(TownId.TrimStartAndEnd(), EEvsTownSitePref::Coast); }
			else if (Kind.Equals(TEXT("high"), ESearchCase::IgnoreCase)) { Prefs.Add(TownId.TrimStartAndEnd(), EEvsTownSitePref::High); }
			else { return Fail(2, FString::Printf(TEXT("prefer の種類は coast か high です: %s"), *Kind)); }
		}
		const bool bDry = Args.Contains(TEXT("dry"));
		auto CountErrors = [](const TArray<FEvsCheckIssue>& Issues)
		{
			int32 N = 0;
			for (const FEvsCheckIssue& Issue : Issues) { N += Issue.Severity == EEvsCheckSeverity::Error ? 1 : 0; }
			return N;
		};
		const int32 InitialErrors = CountErrors(EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc)));
		int32 CurrentErrors = InitialErrors;
		TArray<TSharedPtr<FJsonValue>> FixLog;
		int32 Applied = 0;
		constexpr int32 MaxRounds = 12;
		for (int32 Round = 0; Round < MaxRounds && CurrentErrors > 0; ++Round)
		{
			const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
			const TArray<FEvsFixSuggestion> Fixes = EvsWorldFix::Suggest(Doc, Issues, Prefs);
			bool bProgress = false;
			for (const FEvsFixSuggestion& Fix : Fixes)
			{
				TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetNumberField(TEXT("round"), Round + 1);
				Entry->SetStringField(TEXT("check"), Fix.CheckId);
				Entry->SetStringField(TEXT("target"), Fix.TargetId);
				Entry->SetStringField(TEXT("kind"), Fix.Kind);
				Entry->SetStringField(TEXT("description"), Fix.Description);
				if (Fix.Kind == TEXT("MoveTown") || Fix.Kind == TEXT("MoveBuilding"))
				{
					Entry->SetNumberField(TEXT("x"), Fix.Position.X);
					Entry->SetNumberField(TEXT("y"), Fix.Position.Y);
				}
				FEvsWorldDoc Work = Doc;
				FString Error;
				if (!EvsWorldFix::Apply(Work, Fix, Error))
				{
					Entry->SetStringField(TEXT("result"), TEXT("当てられない：") + Error);
					FixLog.Add(MakeShared<FJsonValueObject>(Entry));
					continue;
				}
				const int32 After = CountErrors(EvsWorldCheck::Run(Work, EvsWorldGen::BuildPlan(Work)));
				Entry->SetNumberField(TEXT("errorsBefore"), CurrentErrors);
				Entry->SetNumberField(TEXT("errorsAfter"), After);
				if (After < CurrentErrors)
				{
					Entry->SetStringField(TEXT("result"), TEXT("採った"));
					FixLog.Add(MakeShared<FJsonValueObject>(Entry));
					R.Messages.Add(FString::Printf(TEXT("修正 %d：%s（誤り %d → %d）"), Applied + 1, *Fix.Description, CurrentErrors, After));
					Doc = MoveTemp(Work);
					CurrentErrors = After;
					++Applied;
					bProgress = true;
					break;
				}
				Entry->SetStringField(TEXT("result"), TEXT("誤りが減らないので採らない"));
				FixLog.Add(MakeShared<FJsonValueObject>(Entry));
			}
			if (!bProgress)
			{
				break;
			}
		}
		R.Report->SetArrayField(TEXT("fixes"), FixLog);
		R.Report->SetNumberField(TEXT("errorsInitial"), InitialErrors);
		R.Report->SetNumberField(TEXT("applied"), Applied);
		const FEvsGenPlan FinalPlan = EvsWorldGen::BuildPlan(Doc);
		EvsCliHashes(FinalPlan, R.Report);
		const int32 FinalErrors = EvsCliCheck(Doc, FinalPlan, R.Report);
		bool bSaved = false;
		if (!bDry && Applied > 0 && FinalErrors < InitialErrors)
		{
			if (EvsCliIsProtected(WorldId))
			{
				return Fail(2, TEXT("正本の T1 へは保存しません（dry を付けてください）"));
			}
			TArray<FString> SaveErrors;
			if (!EvsWorldDocIO::Save(Dir, Doc, SaveErrors))
			{
				return Fail(2, TEXT("保存できません：") + FString::Join(SaveErrors, TEXT(" / ")));
			}
			bSaved = true;
			R.Messages.Add(FString::Printf(TEXT("保存しました: %s"), *Dir));
		}
		R.Report->SetBoolField(TEXT("saved"), bSaved);
		R.Messages.Add(FString::Printf(TEXT("世界 %s：誤り %d → %d、当てた修正 %d 件。%s"), *WorldId, InitialErrors, FinalErrors, Applied,
			bSaved ? TEXT("保存した") : (bDry ? TEXT("dry のため保存しない") : TEXT("保存しない（誤りが減らなかったか、修正が無い）"))));
		R.ExitCode = FinalErrors == 0 ? 0 : 1;
		return R;
	}

	if (Op == TEXT("expand"))
	{
		const FString Mode = Args.FindRef(TEXT("mode"));
		const int32 Size = FCString::Atoi(*Args.FindRef(TEXT("size")));
		const FString OutId = Args.FindRef(TEXT("out"));
		if (OutId.IsEmpty() || EvsCliIsProtected(OutId))
		{
			return Fail(2, TEXT("out=<新しい世界ID> を指定してください（T1 は使えません）"));
		}
		const FString OutDir = EvsCliJoin(WorldsRoot, OutId);
		if (FPaths::DirectoryExists(OutDir))
		{
			return Fail(2, FString::Printf(TEXT("世界 %s はもうあります（上書きしません）"), *OutId));
		}
		FString Error;
		bool bOk = false;
		if (Mode == TEXT("border"))
		{
			bOk = EvsWorldScale::ExpandBorder(Doc, Size, Error);
		}
		else if (Mode == TEXT("spacing"))
		{
			const int32 Factor = Doc.World.SizeM > 0 ? Size / Doc.World.SizeM : 0;
			bOk = (Factor * Doc.World.SizeM == Size) && EvsWorldScale::ExpandSpacing(Doc, Factor, Error);
			if (!bOk && Error.IsEmpty()) { Error = FString::Printf(TEXT("size は今の大きさ %d の 2 倍か 4 倍です: %d"), Doc.World.SizeM, Size); }
		}
		else
		{
			Error = TEXT("mode は border か spacing です");
		}
		if (!bOk)
		{
			return Fail(2, Error);
		}
		Doc.World.WorldId = OutId;
		EvsWorldComplete::Complete(Doc);
		const FEvsGenPlan Plan = EvsWorldGen::BuildPlan(Doc);
		const int32 Errors = EvsCliCheck(Doc, Plan, R.Report);
		EvsCliHashes(Plan, R.Report);
		TArray<FString> SaveErrors;
		if (!EvsWorldDocIO::Save(OutDir, Doc, SaveErrors))
		{
			return Fail(2, TEXT("保存できません：") + FString::Join(SaveErrors, TEXT(" / ")));
		}
		R.Messages.Add(FString::Printf(TEXT("世界 %s を %s で %d へ広げ、%s として保存しました。検査の誤り %d"), *WorldId, *Mode, Doc.World.SizeM, *OutId, Errors));
		R.ExitCode = Errors == 0 ? 0 : 1;
		return R;
	}

	if (Op == TEXT("placeEnemies"))
	{
		// 図鑑の敵の群れを街道ぞいへ自動で置き、enemies.json に書く（DEC-286）。表は rules=<パス>（既定は GameData/world_enemy_plan.json）。
		// 手で置いた群れを消さないよう、群れがある世界は replace を付けたときだけ置き直す。dry なら保存しない。
		const FString RulesPath = Args.Contains(TEXT("rules")) ? Args.FindRef(TEXT("rules")) : EvsEnemyPlacement::DefaultRulesPath();
		FEvsEnemyPlacementRules Rules;
		FString RulesError;
		if (!EvsEnemyPlacement::ReadRules(RulesPath, Rules, RulesError))
		{
			return Fail(2, RulesError);
		}
		if (Doc.Enemies.Groups.Num() > 0 && !Args.Contains(TEXT("replace")))
		{
			return Fail(2, FString::Printf(TEXT("世界 %s には群れが %d あります。置き直すときは replace を付けてください"), *WorldId, Doc.Enemies.Groups.Num()));
		}
		FEvsGenPlan Plan;
		FEvsWorldDoc Completed = Doc;
		EvsWorldComplete::CompleteAndPlan(Completed, Plan);
		const FEvsGenTerrain Final(Completed.MakeTerrainSampler(), Plan);
		const FEvsWalkGrid Grid = EvsWalkGrid::BuildWalkGrid(Completed, Plan, Final);
		const FEvsEnemyPlacementResult Placed = EvsEnemyPlacement::Place(Completed, Plan, Grid, Rules);
		Doc.Enemies.Groups.Reset();
		TArray<TSharedPtr<FJsonValue>> SkipLog;
		for (const FEvsEnemyPlacementSkip& S : Placed.Skipped)
		{
			TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("where"), S.Where);
			Entry->SetStringField(TEXT("reason"), S.Reason);
			SkipLog.Add(MakeShared<FJsonValueObject>(Entry));
			R.Messages.Add(FString::Printf(TEXT("置かなかった：%s（%s）"), *S.Where, *S.Reason));
		}
		for (const FEvsWorldEnemyGroup& G : Placed.Groups)
		{
			FString NewId, AddError;
			if (!EvsWorldEdit::AddEnemyGroup(Doc, G.UnitType, G.Count, G.Center, G.SpreadM, NewId, AddError))
			{
				return Fail(2, FString::Printf(TEXT("群れを足せません（%s・%d 体）：%s"), *G.UnitType, G.Count, *AddError));
			}
		}
		R.Report->SetArrayField(TEXT("skipped"), SkipLog);
		R.Report->SetNumberField(TEXT("groups"), Doc.Enemies.Groups.Num());
		const FEvsGenPlan FinalPlan = EvsWorldGen::BuildPlan(Doc);
		const int32 Errors = EvsCliCheck(Doc, FinalPlan, R.Report);
		const bool bDry = Args.Contains(TEXT("dry"));
		bool bSaved = false;
		if (!bDry && Errors == 0)
		{
			if (EvsCliIsProtected(WorldId))
			{
				return Fail(2, TEXT("正本の T1 へは保存しません（dry を付けてください）"));
			}
			TArray<FString> SaveErrors;
			if (!EvsWorldDocIO::Save(Dir, Doc, SaveErrors))
			{
				return Fail(2, TEXT("保存できません：") + FString::Join(SaveErrors, TEXT(" / ")));
			}
			bSaved = true;
		}
		R.Report->SetBoolField(TEXT("saved"), bSaved);
		R.Messages.Add(FString::Printf(TEXT("世界 %s：敵の群れ %d を置き、%d か所は置かなかった。検査の誤り %d。%s"), *WorldId, Doc.Enemies.Groups.Num(), Placed.Skipped.Num(), Errors,
			bSaved ? TEXT("保存した") : (bDry ? TEXT("dry のため保存しない") : TEXT("誤りがあるので保存しない"))));
		R.ExitCode = Errors == 0 ? 0 : 1;
		return R;
	}

	if (Op == TEXT("placeChests"))
	{
		// 野の宝箱を街道ぞいと町の外へ自動で置き、chests.json に書く（DEC-289）。表は rules=<パス>（既定は GameData/world_chest_plan.json）。
		// 町の段は敵の表（enemyRules=<パス>。既定は GameData/world_enemy_plan.json）の townTiers を使う。
		// 手で置いた宝箱を消さないよう、宝箱がある世界は replace を付けたときだけ置き直す。dry なら保存しない。
		// 置き直すと ID が新しくなるので、前の ID で開けた記録は新しい宝箱に効かない（まだ遊ぶ前の世界で使う）。
		const FString RulesPath = Args.Contains(TEXT("rules")) ? Args.FindRef(TEXT("rules")) : EvsChestPlacement::DefaultRulesPath();
		const FString EnemyRulesPath = Args.Contains(TEXT("enemyRules")) ? Args.FindRef(TEXT("enemyRules")) : EvsEnemyPlacement::DefaultRulesPath();
		FEvsChestPlacementRules Rules;
		FEvsEnemyPlacementRules EnemyRules;
		FString RulesError;
		if (!EvsChestPlacement::ReadRules(RulesPath, Rules, RulesError) || !EvsEnemyPlacement::ReadRules(EnemyRulesPath, EnemyRules, RulesError))
		{
			return Fail(2, RulesError);
		}
		if (Doc.Chests.Chests.Num() > 0 && !Args.Contains(TEXT("replace")))
		{
			return Fail(2, FString::Printf(TEXT("世界 %s には宝箱が %d あります。置き直すときは replace を付けてください"), *WorldId, Doc.Chests.Chests.Num()));
		}
		FEvsGenPlan Plan;
		FEvsWorldDoc Completed = Doc;
		EvsWorldComplete::CompleteAndPlan(Completed, Plan);
		const FEvsGenTerrain Final(Completed.MakeTerrainSampler(), Plan);
		const FEvsWalkGrid Grid = EvsWalkGrid::BuildWalkGrid(Completed, Plan, Final);
		const FEvsChestPlacementResult Placed = EvsChestPlacement::Place(Completed, Plan, Grid, Rules, EnemyRules.TownTiers);
		Doc.Chests.Chests.Reset();
		TArray<TSharedPtr<FJsonValue>> SkipLog;
		for (const FEvsEnemyPlacementSkip& S : Placed.Skipped)
		{
			TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("where"), S.Where);
			Entry->SetStringField(TEXT("reason"), S.Reason);
			SkipLog.Add(MakeShared<FJsonValueObject>(Entry));
			R.Messages.Add(FString::Printf(TEXT("置かなかった：%s（%s）"), *S.Where, *S.Reason));
		}
		for (const FEvsWorldChest& C : Placed.Chests)
		{
			FString NewId, AddError;
			if (!EvsWorldEdit::AddChest(Doc, C.Items, C.Center, NewId, AddError))
			{
				return Fail(2, FString::Printf(TEXT("宝箱を足せません：%s"), *AddError));
			}
		}
		R.Report->SetArrayField(TEXT("skipped"), SkipLog);
		R.Report->SetNumberField(TEXT("chests"), Doc.Chests.Chests.Num());
		const FEvsGenPlan FinalPlan = EvsWorldGen::BuildPlan(Doc);
		const int32 Errors = EvsCliCheck(Doc, FinalPlan, R.Report);
		const bool bDry = Args.Contains(TEXT("dry"));
		bool bSaved = false;
		if (!bDry && Errors == 0)
		{
			if (EvsCliIsProtected(WorldId))
			{
				return Fail(2, TEXT("正本の T1 へは保存しません（dry を付けてください）"));
			}
			TArray<FString> SaveErrors;
			if (!EvsWorldDocIO::Save(Dir, Doc, SaveErrors))
			{
				return Fail(2, TEXT("保存できません：") + FString::Join(SaveErrors, TEXT(" / ")));
			}
			bSaved = true;
		}
		R.Report->SetBoolField(TEXT("saved"), bSaved);
		R.Messages.Add(FString::Printf(TEXT("世界 %s：宝箱 %d を置き、%d か所は置かなかった。検査の誤り %d。%s"), *WorldId, Doc.Chests.Chests.Num(), Placed.Skipped.Num(), Errors,
			bSaved ? TEXT("保存した") : (bDry ? TEXT("dry のため保存しない") : TEXT("誤りがあるので保存しない"))));
		R.ExitCode = Errors == 0 ? 0 : 1;
		return R;
	}
	if (Op == TEXT("placeDungeons"))
	{
		// 世界のダンジョンを表（rules=<パス>。既定は GameData/world_dungeon_plan.json）のとおりに作って置き、dungeons.json に書く（DEC-290）。
		// 並びは MakeLayout（エディターの WFC）で作る。中の敵は敵の表（enemyRules=）、消耗品の宝箱は宝箱の表（chestRules=）の段から選ぶ。
		// ダンジョンがある世界は replace を付けたときだけ置き直す（置き直すと中の宝箱の ID が新しくなる）。dry なら保存しない。
		if (!MakeLayout)
		{
			return Fail(2, TEXT("placeDungeons はエディターの道具（-run=EvsWorld）から呼んでください（並びを作る WFC がエディターにあるため）"));
		}
		FEvsDungeonPlacementRules Rules;
		FEvsEnemyPlacementRules EnemyRules;
		FEvsChestPlacementRules ChestRules;
		FString RulesError;
		if (!EvsDungeonPlacement::ReadRules(Args.Contains(TEXT("rules")) ? Args.FindRef(TEXT("rules")) : EvsDungeonPlacement::DefaultRulesPath(), Rules, RulesError)
			|| !EvsEnemyPlacement::ReadRules(Args.Contains(TEXT("enemyRules")) ? Args.FindRef(TEXT("enemyRules")) : EvsEnemyPlacement::DefaultRulesPath(), EnemyRules, RulesError)
			|| !EvsChestPlacement::ReadRules(Args.Contains(TEXT("chestRules")) ? Args.FindRef(TEXT("chestRules")) : EvsChestPlacement::DefaultRulesPath(), ChestRules, RulesError))
		{
			return Fail(2, RulesError);
		}
		// only=<キー,…>：表のうちそのキーのダンジョンだけを、いまあるダンジョンを置き直さずに足す（宝箱の ID が変わらない。DEC-306）。
		const bool bOnly = Args.Contains(TEXT("only"));
		TArray<FBox2D> ExistingBoxes;
		if (bOnly)
		{
			TArray<FString> OnlyKeys;
			Args.FindRef(TEXT("only")).ParseIntoArray(OnlyKeys, TEXT(","), true);
			Rules.Dungeons.RemoveAll([&OnlyKeys](const FEvsDungeonPlanEntry& E) { return !OnlyKeys.Contains(E.Key); });
			if (Rules.Dungeons.Num() != OnlyKeys.Num())
			{
				return Fail(2, TEXT("only に指定したキーが、置き方の表に無いか、重なっています"));
			}
			for (const FEvsWorldDungeon& Existing : Doc.Dungeons.Dungeons)
			{
				if (OnlyKeys.Contains(Existing.Key))
				{
					return Fail(2, FString::Printf(TEXT("ダンジョン %s はすでにあります。足すだけのときは、まだ無いキーを指定してください"), *Existing.Key));
				}
				const FVector2D Center = EvsDungeon::BoundsCenterM(Existing.Layout);
				const FVector2D Half = EvsDungeon::BoundsHalfSizeM(Existing.Layout);
				ExistingBoxes.Add(FBox2D(Center - Half, Center + Half));
			}
		}
		if (!bOnly && Doc.Dungeons.Dungeons.Num() > 0 && !Args.Contains(TEXT("replace")))
		{
			return Fail(2, FString::Printf(TEXT("世界 %s にはダンジョンが %d あります。置き直すときは replace を付けてください"), *WorldId, Doc.Dungeons.Dungeons.Num()));
		}
		TMap<FString, FEvsDungeonLayout> Layouts;
		TArray<TSharedPtr<FJsonValue>> SkipLog;
		auto AddSkip = [&](const FString& Where, const FString& Reason)
		{
			TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("where"), Where);
			Entry->SetStringField(TEXT("reason"), Reason);
			SkipLog.Add(MakeShared<FJsonValueObject>(Entry));
			R.Messages.Add(FString::Printf(TEXT("置かなかった：%s（%s）"), *Where, *Reason));
		};
		for (const FEvsDungeonPlanEntry& Entry : Rules.Dungeons)
		{
			FEvsDungeonLayout Layout;
			FString MakeError;
			if (MakeLayout(Entry, Layout, MakeError))
			{
				Layouts.Add(Entry.Key, MoveTemp(Layout));
			}
			else
			{
				AddSkip(Entry.Key, TEXT("並びを作れない：") + MakeError);
			}
		}
		if (!bOnly)
		{
			EvsWorldEdit::ClearDungeons(Doc);
		}
		FEvsGenPlan Plan;
		FEvsWorldDoc Completed = Doc;
		EvsWorldComplete::CompleteAndPlan(Completed, Plan);
		const FEvsGenTerrain Final(Completed.MakeTerrainSampler(), Plan);
		const FEvsDungeonPlacementResult Placed = EvsDungeonPlacement::Place(Completed, Plan, [&Final](double X, double Y) { return Final.HeightM(X, Y); }, Rules, EnemyRules, ChestRules, Layouts, ExistingBoxes);
		for (const FEvsEnemyPlacementSkip& S : Placed.Skipped)
		{
			if (!Layouts.Contains(S.Where))
			{
				continue;	// 並びを作れなかったものは、上で記録した
			}
			AddSkip(S.Where, S.Reason);
		}
		for (const FEvsWorldDungeon& D : Placed.Dungeons)
		{
			FString NewId, AddError;
			if (!EvsWorldEdit::AddDungeon(Doc, D, NewId, AddError))
			{
				return Fail(2, FString::Printf(TEXT("ダンジョン %s を足せません：%s"), *D.Key, *AddError));
			}
			const FVector2D Entrance = EvsDungeon::CellCenterM(D.Layout, EvsDungeon::FindCells(D.Layout, EvsDungeon::Entrance)[0]);
			R.Messages.Add(FString::Printf(TEXT("%s %s（%s・段 %d）：入口 (%.0f, %.0f)・%d×%d マス・%d 階・部屋 %d・宝箱 %d・群れ %d"), *NewId, *D.Name, *D.Key, D.Tier,
				Entrance.X, Entrance.Y, D.Layout.Width, D.Layout.Height, EvsDungeon::FloorCount(D.Layout), EvsDungeon::Spots(D.Layout).Num(), D.Chests.Num(), D.EnemyGroups.Num()));
		}
		R.Report->SetArrayField(TEXT("skipped"), SkipLog);
		R.Report->SetNumberField(TEXT("dungeons"), Doc.Dungeons.Dungeons.Num());
		const FEvsGenPlan FinalPlan = EvsWorldGen::BuildPlan(Doc);
		const int32 Errors = EvsCliCheck(Doc, FinalPlan, R.Report);
		const bool bDry = Args.Contains(TEXT("dry"));
		bool bSaved = false;
		if (!bDry && Errors == 0)
		{
			if (EvsCliIsProtected(WorldId))
			{
				return Fail(2, TEXT("正本の T1 へは保存しません（dry を付けてください）"));
			}
			TArray<FString> SaveErrors;
			if (!EvsWorldDocIO::Save(Dir, Doc, SaveErrors))
			{
				return Fail(2, TEXT("保存できません：") + FString::Join(SaveErrors, TEXT(" / ")));
			}
			bSaved = true;
		}
		R.Report->SetBoolField(TEXT("saved"), bSaved);
		R.Messages.Add(FString::Printf(TEXT("世界 %s：ダンジョン %d を置き、%d 件は置かなかった・足りなかった。検査の誤り %d。%s"), *WorldId, Doc.Dungeons.Dungeons.Num(), SkipLog.Num(), Errors,
			bSaved ? TEXT("保存した") : (bDry ? TEXT("dry のため保存しない") : TEXT("誤りがあるので保存しない"))));
		R.ExitCode = Errors == 0 ? 0 : 1;
		return R;
	}
	if (Op == TEXT("placeGimmicks"))
	{
		// いまあるダンジョンに、置き方の表（rules=<パス>。既定は GameData/world_dungeon_plan.json）の gimmick のとおり仕掛けを付ける（DEC-310・312）。
		// 関門（gate・extraGates）は、すでにある仕掛けを残して、まだ無い分だけ足す。
		// 並びも宝箱の ID も変えない（lock のときだけ、鍵の宝箱を 1 つ足す）。すでに仕掛けのあるダンジョンは、gimmick を飛ばす。dry なら保存しない。
		FEvsDungeonPlacementRules Rules;
		FString RulesError;
		if (!EvsDungeonPlacement::ReadRules(Args.Contains(TEXT("rules")) ? Args.FindRef(TEXT("rules")) : EvsDungeonPlacement::DefaultRulesPath(), Rules, RulesError))
		{
			return Fail(2, RulesError);
		}
		// redo=<キー,…>：すでに仕掛けのあるそのキーのダンジョンも、表のとおり付け直す（鍵穴のあるダンジョンは、鍵の宝箱が残るので付け直さない）。
		TArray<FString> ReplaceKeys;
		if (Args.Contains(TEXT("redo"))) { Args.FindRef(TEXT("redo")).ParseIntoArray(ReplaceKeys, TEXT(","), true); }
		int32 Placed = 0;
		TArray<FString> DungeonIds;
		for (const FEvsWorldDungeon& D : Doc.Dungeons.Dungeons) { DungeonIds.Add(D.Id); }
		for (const FString& DungeonId : DungeonIds)
		{
			const FEvsWorldDungeon* Existing = Doc.Dungeons.Dungeons.FindByPredicate([&DungeonId](const FEvsWorldDungeon& D) { return D.Id == DungeonId; });
			const FEvsDungeonPlanEntry* Entry = Existing ? Rules.Find(Existing->Key) : nullptr;
			// 関門：すでにある仕掛けは残して、入口の近くに鍵穴だけ足す（DEC-313）。
			if (Entry && !Entry->Gate.IsEmpty() && Existing && !Existing->Gimmicks.ContainsByPredicate([](const FEvsWorldGimmick& G) { return G.Id == TEXT("gate1"); }))
			{
				FEvsWorldDungeon GateWork = *Existing;
				TArray<FEvsEnemyPlacementSkip> GateSkipped;
				if (EvsDungeonPlacement::PlaceGate(GateWork, *Entry, GateSkipped))
				{
					FString GateError;
					if (!EvsWorldEdit::SetDungeonGimmicks(Doc, DungeonId, GateWork.Gimmicks, nullptr, GateError))
					{
						return Fail(2, FString::Printf(TEXT("ダンジョン %s に関門を付けられません：%s"), *GateWork.Key, *GateError));
					}
					++Placed;
					R.Messages.Add(FString::Printf(TEXT("%s %s：関門（%s）を置いた"), *DungeonId, *GateWork.Name, *Entry->Gate));
					Existing = Doc.Dungeons.Dungeons.FindByPredicate([&DungeonId](const FEvsWorldDungeon& D) { return D.Id == DungeonId; });
				}
				else
				{
					for (const FEvsEnemyPlacementSkip& S : GateSkipped) { R.Messages.Add(FString::Printf(TEXT("置かなかった：%s（%s）"), *S.Where, *S.Reason)); }
				}
			}
			const bool bRedo = Existing && Existing->Gimmicks.Num() > 0 && ReplaceKeys.Contains(Existing->Key)
				&& !Existing->Gimmicks.ContainsByPredicate([](const FEvsWorldGimmick& G) { return G.Kind == EvsDungeonGimmick::Lock; });
			if (!Entry || Entry->Gimmick.IsEmpty() || (Existing->Gimmicks.Num() > 0 && !bRedo))
			{
				continue;
			}
			FEvsWorldDungeon Work = *Existing;
			TArray<FEvsEnemyPlacementSkip> Skipped;
			EvsDungeonPlacement::PlaceGimmick(Work, *Entry, Skipped);
			if (Work.Gimmicks.Num() == 0)
			{
				for (const FEvsEnemyPlacementSkip& S : Skipped) { R.Messages.Add(FString::Printf(TEXT("置かなかった：%s（%s）"), *S.Where, *S.Reason)); }
				continue;
			}
			const bool bKey = Work.Chests.Num() > Existing->Chests.Num();
			FString EditError;
			if (!EvsWorldEdit::SetDungeonGimmicks(Doc, DungeonId, Work.Gimmicks, bKey ? &Work.Chests.Last() : nullptr, EditError))
			{
				return Fail(2, FString::Printf(TEXT("ダンジョン %s に仕掛けを付けられません：%s"), *Work.Key, *EditError));
			}
			++Placed;
			R.Messages.Add(FString::Printf(TEXT("%s %s：仕掛け %s を置いた%s"), *DungeonId, *Work.Name, *Entry->Gimmick, bKey ? TEXT("（鍵の宝箱を足した）") : TEXT("")));
		}
		// 2 つ目からの関門（extraGates）：上で仕掛けを置き終えてから足す（上の置き方が、これに左右されない）。
		for (const FString& DungeonId : DungeonIds)
		{
			const FEvsWorldDungeon* Existing = Doc.Dungeons.Dungeons.FindByPredicate([&DungeonId](const FEvsWorldDungeon& D) { return D.Id == DungeonId; });
			const FEvsDungeonPlanEntry* Entry = Existing ? Rules.Find(Existing->Key) : nullptr;
			if (!Entry || Entry->ExtraGates.Num() == 0)
			{
				continue;
			}
			FEvsWorldDungeon Work = *Existing;
			TArray<FEvsEnemyPlacementSkip> Skipped;
			const int32 Added = EvsDungeonPlacement::PlaceExtraGates(Work, *Entry, Skipped);
			for (const FEvsEnemyPlacementSkip& S : Skipped) { R.Messages.Add(FString::Printf(TEXT("置かなかった：%s（%s）"), *S.Where, *S.Reason)); }
			if (Added == 0)
			{
				continue;
			}
			FString EditError;
			if (!EvsWorldEdit::SetDungeonGimmicks(Doc, DungeonId, Work.Gimmicks, nullptr, EditError))
			{
				return Fail(2, FString::Printf(TEXT("ダンジョン %s に関門を付けられません：%s"), *Work.Key, *EditError));
			}
			Placed += Added;
			R.Messages.Add(FString::Printf(TEXT("%s %s：決まったマスの関門を %d 置いた"), *DungeonId, *Work.Name, Added));
		}
		R.Report->SetNumberField(TEXT("placed"), Placed);
		const FEvsGenPlan FinalPlan = EvsWorldGen::BuildPlan(Doc);
		const int32 Errors = EvsCliCheck(Doc, FinalPlan, R.Report);
		const bool bDry = Args.Contains(TEXT("dry"));
		bool bSaved = false;
		if (!bDry && Errors == 0 && Placed > 0)
		{
			if (EvsCliIsProtected(WorldId))
			{
				return Fail(2, TEXT("正本の T1 へは保存しません（dry を付けてください）"));
			}
			TArray<FString> SaveErrors;
			if (!EvsWorldDocIO::Save(Dir, Doc, SaveErrors))
			{
				return Fail(2, TEXT("保存できません：") + FString::Join(SaveErrors, TEXT(" / ")));
			}
			bSaved = true;
		}
		R.Report->SetBoolField(TEXT("saved"), bSaved);
		R.Messages.Add(FString::Printf(TEXT("世界 %s：仕掛けを %d 付けた。検査の誤り %d。%s"), *WorldId, Placed, Errors,
			bSaved ? TEXT("保存した") : (bDry ? TEXT("dry のため保存しない") : TEXT("保存しない"))));
		R.ExitCode = Errors == 0 ? 0 : 1;
		return R;
	}
	if (Op == TEXT("bench"))
	{
		TSharedPtr<FJsonObject> Times = MakeShared<FJsonObject>();
		Times->SetNumberField(TEXT("loadSeconds"), LoadSeconds);
		double T0 = FPlatformTime::Seconds();
		FEvsGenPlan Plan;
		FEvsWorldDoc Completed = Doc;
		EvsWorldComplete::CompleteAndPlan(Completed, Plan);
		Times->SetNumberField(TEXT("completeAndPlanSeconds"), FPlatformTime::Seconds() - T0);
		T0 = FPlatformTime::Seconds();
		const FEvsGenTerrain Final(Completed.MakeTerrainSampler(), Plan);
		const FEvsWalkGrid Grid = EvsWalkGrid::BuildWalkGrid(Completed, Plan, Final);
		Times->SetNumberField(TEXT("walkGridSeconds"), FPlatformTime::Seconds() - T0);
		T0 = FPlatformTime::Seconds();
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Completed, Plan);
		Times->SetNumberField(TEXT("checkSeconds"), FPlatformTime::Seconds() - T0);
		R.Report->SetObjectField(TEXT("times"), Times);
		// 植生は PCG がエディターで置く（反映の所要時間に入る）ので、ここでは測らない。
		R.Messages.Add(FString::Printf(TEXT("世界 %s の所要時間：読み込み %.2f 秒・補完と計画 %.2f 秒・歩行格子 %.2f 秒・検査 %.2f 秒"),
			*WorldId, LoadSeconds, Times->GetNumberField(TEXT("completeAndPlanSeconds")), Times->GetNumberField(TEXT("walkGridSeconds")),
			Times->GetNumberField(TEXT("checkSeconds"))));
		R.ExitCode = 0;
		return R;
	}

	if (Op == TEXT("heights"))
	{
		// 仕上がりの地面の高さ（m）を、四角い範囲 rect=x0,y0,x1,y1 の中で step=<m> おきに書き出す（町や城を置く所を探すため。読むだけ）。
		TArray<FString> Parts;
		const double Step = FMath::Max(1.0, Args.Contains(TEXT("step")) ? FCString::Atod(*Args.FindRef(TEXT("step"))) : 16.0);
		if (Args.FindRef(TEXT("rect")).ParseIntoArray(Parts, TEXT(",")) != 4)
		{
			return Fail(2, TEXT("heights には rect=x0,y0,x1,y1 が要ります"));
		}
		const double X0 = FCString::Atod(*Parts[0]), Y0 = FCString::Atod(*Parts[1]), X1 = FCString::Atod(*Parts[2]), Y1 = FCString::Atod(*Parts[3]);
		const int32 NX = FMath::Clamp(FMath::FloorToInt32((X1 - X0) / Step) + 1, 1, 2000);
		const int32 NY = FMath::Clamp(FMath::FloorToInt32((Y1 - Y0) / Step) + 1, 1, 2000);
		FEvsGenPlan Plan;
		FEvsWorldDoc Completed = Doc;
		EvsWorldComplete::CompleteAndPlan(Completed, Plan);
		const FEvsGenTerrain Final(Completed.MakeTerrainSampler(), Plan);
		TArray<TSharedPtr<FJsonValue>> Rows;
		for (int32 I = 0; I < NX; ++I)
		{
			TArray<TSharedPtr<FJsonValue>> Row;
			for (int32 J = 0; J < NY; ++J)
			{
				Row.Add(MakeShared<FJsonValueNumber>(FMath::RoundToDouble(Final.HeightM(X0 + I * Step, Y0 + J * Step) * 10.0) / 10.0));
			}
			Rows.Add(MakeShared<FJsonValueArray>(Row));
		}
		R.Report->SetNumberField(TEXT("x0"), X0);
		R.Report->SetNumberField(TEXT("y0"), Y0);
		R.Report->SetNumberField(TEXT("step"), Step);
		R.Report->SetArrayField(TEXT("heights"), Rows);	// heights[i][j] は (x0 + i*step, y0 + j*step) の高さ
		R.Messages.Add(FString::Printf(TEXT("世界 %s：高さを %d × %d 点書き出した（間隔 %.0fm）"), *WorldId, NX, NY, Step));
		R.ExitCode = 0;
		return R;
	}

	return Fail(2, FString::Printf(TEXT("知らない操作です: %s（check・hash・heights・edit・fix・expand・placeGimmicks・placeEnemies・placeChests・placeDungeons・bench）"), *Op));
}
