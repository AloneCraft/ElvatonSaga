#include "EvsWorldCli.h"
#include "EvsWorldCheck.h"
#include "EvsWorldComplete.h"
#include "EvsWorldDoc.h"
#include "EvsWorldEdit.h"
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
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, Plan);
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
			return EvsWorldEdit::SetTown(Doc, Id, Settings, OutError);
		}
		if (Kind == TEXT("moveRiverPoint"))
		{
			FVector2D Pos;
			double Index = 0.0;
			if (!EvsCliVec(Op, TEXT("pos"), Pos) || !Op->TryGetNumberField(TEXT("index"), Index)) { OutError = TEXT("index か pos がありません"); return false; }
			return EvsWorldEdit::MoveRiverPoint(Doc, Id, static_cast<int32>(Index), Pos, OutError);
		}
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
				if (New.Num() > 0)
				{
					bApplied = false;
					Error = TEXT("検査で誤りが出るため断りました：") + FString::Join(New, TEXT(" / "));
				}
				else
				{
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
		const FEvsVegetation Veg = EvsVegetation::Build(Completed, Plan, Final);
		Times->SetNumberField(TEXT("vegetationSeconds"), FPlatformTime::Seconds() - T0);
		T0 = FPlatformTime::Seconds();
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Completed, Plan);
		Times->SetNumberField(TEXT("checkSeconds"), FPlatformTime::Seconds() - T0);
		R.Report->SetObjectField(TEXT("times"), Times);
		R.Report->SetNumberField(TEXT("vegetation"), Veg.TotalCount());
		R.Messages.Add(FString::Printf(TEXT("世界 %s の所要時間：読み込み %.2f 秒・補完と計画 %.2f 秒・歩行格子 %.2f 秒・植生 %.2f 秒（%d 本）・検査 %.2f 秒"),
			*WorldId, LoadSeconds, Times->GetNumberField(TEXT("completeAndPlanSeconds")), Times->GetNumberField(TEXT("walkGridSeconds")),
			Times->GetNumberField(TEXT("vegetationSeconds")), Veg.TotalCount(), Times->GetNumberField(TEXT("checkSeconds"))));
		R.ExitCode = 0;
		return R;
	}

	return Fail(2, FString::Printf(TEXT("知らない操作です: %s（check・hash・edit・expand・bench）"), *Op));
}
