#include "EvsWorldEditorSubsystem.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "EvsWorldCli.h"
#include "EvsWorldDirty.h"
#include "EvsWorldApplier.h"
#include "EvsMapImportEditor.h"
#include "EvsWorldEdit.h"
#include "HAL/FileManager.h"
#include "EvsWorldGen.h"
#include "EvsWorldActors.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY(LogEvsEditor);


FString UEvsWorldEditorSubsystem::GetWorldDirectory(const FString& WorldId)
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / WorldId);
}

TArray<FString> UEvsWorldEditorSubsystem::ListWorldIds()
{
	TArray<FString> Folders;
	IFileManager::Get().FindFiles(Folders, *(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData")) / TEXT("*")), false, true);
	TArray<FString> Ids;
	for (const FString& Folder : Folders)
	{
		if (FPaths::FileExists(GetWorldDirectory(Folder) / TEXT("world.json")))
		{
			Ids.Add(Folder);
		}
	}
	Ids.Sort();
	return Ids;
}

FString UEvsWorldEditorSubsystem::SuggestNewWorldId()
{
	for (int32 Number = 2; Number < 10000; ++Number)
	{
		const FString Id = FString::Printf(TEXT("W%d"), Number);
		if (!FPaths::DirectoryExists(GetWorldDirectory(Id)))
		{
			return Id;
		}
	}
	return FString();
}

bool UEvsWorldEditorSubsystem::IsValidNewWorldId(const FString& WorldId, FString& OutError)
{
	if (WorldId.IsEmpty())
	{
		OutError = TEXT("新しい世界ID が空です");
		return false;
	}
	for (const TCHAR Char : WorldId)
	{
		if (!FChar::IsAlnum(Char) || Char > 127)
		{
			OutError = FString::Printf(TEXT("世界ID（%s）は半角の英数字だけにしてください"), *WorldId);
			return false;
		}
	}
	if (WorldId.Equals(TEXT("T1"), ESearchCase::IgnoreCase))
	{
		OutError = TEXT("T1 は正本の世界なので、上書きできません");
		return false;
	}
	if (FPaths::DirectoryExists(GetWorldDirectory(WorldId)))
	{
		OutError = FString::Printf(TEXT("世界ID（%s）はすでにあります。上書きしません。別のIDにしてください"), *WorldId);
		return false;
	}
	return true;
}

bool UEvsWorldEditorSubsystem::ImportMapImageAsNewWorld(const FString& ImagePath, const FString& WorldId, FString& OutSummary, TArray<FString>& OutErrors, double ArrangeStrength, int64 ArrangeSeed)
{
	FString IdError;
	if (!IsValidNewWorldId(WorldId, IdError))
	{
		OutErrors.Add(IdError);
		return false;
	}
	FEvsMapImportRequest Request;
	Request.ImagePath = ImagePath;
	Request.OutputDir = GetWorldDirectory(WorldId);
	Request.WorldId = WorldId;
	Request.Name = WorldId;
	Request.ArrangeStrength = ArrangeStrength;
	Request.ArrangeSeed = ArrangeSeed;
	const FEvsMapImportResult Result = EvsMapImportEditor::ImportMapImage(Request);
	OutSummary = Result.MakeSummary();
	if (!Result.bOk)
	{
		OutErrors.Append(Result.Errors);
		// 上で「フォルダーが無い」ことを確かめてあるので、ここにあるのは今回の作りかけだけ。
		IFileManager::Get().DeleteDirectory(*Request.OutputDir, false, true);
		return false;
	}
	return OpenWorld(WorldId, OutErrors);
}

bool UEvsWorldEditorSubsystem::OpenWorld(const FString& WorldId, TArray<FString>& OutErrors)
{
	AppliedDoc.Reset();	// 開き直したら、最初の反映は全部を作り直す
	FEvsWorldDoc Loaded;
	if (!EvsWorldDocIO::Load(GetWorldDirectory(WorldId), Loaded, OutErrors))
	{
		return false;
	}
	if (Loaded.World.WorldId != WorldId)
	{
		OutErrors.Add(FString::Printf(TEXT("フォルダー名（%s）と worldId（%s）が一致しません"), *WorldId, *Loaded.World.WorldId));
		return false;
	}
	Doc = MoveTemp(Loaded);
	bOpen = true;
	bDirty = false;
	ClearUndo();
	LastCheck = FEvsCheckReport();
	OnDocChanged.Broadcast();
	return true;
}

bool UEvsWorldEditorSubsystem::SaveWorld(TArray<FString>& OutErrors)
{
	if (!bOpen)
	{
		OutErrors.Add(TEXT("世界を開いていません"));
		return false;
	}
	if (!EvsWorldDocIO::Save(GetWorldDirectory(Doc.World.WorldId), Doc, OutErrors))
	{
		return false;
	}
	bDirty = false;
	OnDocChanged.Broadcast();
	return true;
}

void UEvsWorldEditorSubsystem::CloseWorld()
{
	AppliedDoc.Reset();
	Doc = FEvsWorldDoc();
	bOpen = false;
	bDirty = false;
	ClearUndo();
	LastCheck = FEvsCheckReport();
	OnDocChanged.Broadcast();
}

void UEvsWorldEditorSubsystem::MarkChanged()
{
	bDirty = true;
	OnDocChanged.Broadcast();
}

void UEvsWorldEditorSubsystem::PushUndo(FEvsWorldDoc&& Before)
{
	UndoStack.Add(MoveTemp(Before));
	if (UndoStack.Num() > MaxUndoDepth)
	{
		UndoStack.RemoveAt(0);
	}
	RedoStack.Reset();	// 新しい編集をしたら、やり直せる先は無くなる
}

void UEvsWorldEditorSubsystem::ClearUndo()
{
	UndoStack.Reset();
	RedoStack.Reset();
}

bool UEvsWorldEditorSubsystem::Undo(FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	if (UndoStack.Num() == 0)
	{
		OutError = TEXT("取り消せる操作がありません");
		return false;
	}
	// nextSerial は戻さない。取り消した操作で発番した番号も欠番にする（実装仕様 04）。
	const int32 Serial = Doc.World.NextSerial;
	FEvsWorldDoc Previous = UndoStack.Pop();
	RedoStack.Add(MoveTemp(Doc));
	Doc = MoveTemp(Previous);
	Doc.World.NextSerial = FMath::Max(Doc.World.NextSerial, Serial);
	MarkChanged();
	return true;
}

bool UEvsWorldEditorSubsystem::Redo(FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	if (RedoStack.Num() == 0)
	{
		OutError = TEXT("やり直せる操作がありません");
		return false;
	}
	const int32 Serial = Doc.World.NextSerial;
	FEvsWorldDoc Next = RedoStack.Pop();
	UndoStack.Add(MoveTemp(Doc));
	Doc = MoveTemp(Next);
	Doc.World.NextSerial = FMath::Max(Doc.World.NextSerial, Serial);
	MarkChanged();
	return true;
}

int32 FEvsCheckReport::CountErrors() const
{
	int32 Count = 0;
	for (const FEvsCheckIssue& Issue : Issues)
	{
		Count += Issue.Severity == EEvsCheckSeverity::Error ? 1 : 0;
	}
	return Count;
}

int32 FEvsCheckReport::CountWarnings() const
{
	return Issues.Num() - CountErrors();
}

namespace EvsEditorSubsystemImpl
{
	// 文書の制約（CHK-01・02）→ 生成の計画に対する検査、の順。制約違反があれば計画の検査には進まず、誤りとして返す。未確認の一覧も添える。
	FEvsCheckReport MakeCheckReport(const FEvsWorldDoc& Doc)
	{
		FEvsCheckReport Report;
		Report.bRan = true;
		Report.NotRun = EvsWorldCheck::ListNotRun();
		TArray<FString> DocErrors;
		if (!EvsWorldDocOps::Validate(Doc, DocErrors))
		{
			for (const FString& Message : DocErrors)
			{
				FEvsCheckIssue Issue;
				Issue.CheckId = TEXT("CHK-01");
				Issue.Severity = EEvsCheckSeverity::Error;
				Issue.TargetId = Doc.World.WorldId;
				Issue.Message = Message;
				Report.Issues.Add(Issue);
			}
			return Report;
		}
		Report.Issues = EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
		return Report;
	}

	FString IssueKey(const FEvsCheckIssue& Issue)
	{
		return Issue.CheckId + TEXT("|") + Issue.TargetId + TEXT("|") + FString::Join(Issue.RelatedIds, TEXT(","));
	}
}

const FEvsCheckReport& UEvsWorldEditorSubsystem::RunCheck()
{
	LastCheck = bOpen ? EvsEditorSubsystemImpl::MakeCheckReport(Doc) : FEvsCheckReport();
	LastCheck.bRan = true;
	if (!bOpen)
	{
		LastCheck.NotRun = EvsWorldCheck::ListNotRun();
	}
	return LastCheck;
}

bool UEvsWorldEditorSubsystem::CommitEdit(FEvsWorldDoc&& Before, FString& OutError)
{
	FEvsCheckReport After = EvsEditorSubsystemImpl::MakeCheckReport(Doc);
	if (After.HasError())
	{
		TSet<FString> Existing;
		for (const FEvsCheckIssue& Issue : EvsEditorSubsystemImpl::MakeCheckReport(Before).Issues)
		{
			if (Issue.Severity == EEvsCheckSeverity::Error)
			{
				Existing.Add(EvsEditorSubsystemImpl::IssueKey(Issue));
			}
		}
		TArray<FString> Shown;
		int32 NewErrors = 0;
		for (const FEvsCheckIssue& Issue : After.Issues)
		{
			if (Issue.Severity == EEvsCheckSeverity::Error && !Existing.Contains(EvsEditorSubsystemImpl::IssueKey(Issue)))
			{
				++NewErrors;
				if (Shown.Num() < 3)
				{
					Shown.Add(Issue.ToString());
				}
			}
		}
		if (NewErrors > 0)
		{
			LastCheck = MoveTemp(After);	// 何が悪かったか分かるよう、断った編集の結果を検査の一覧に残す（文書は変わらない）
			const int32 Serial = Doc.World.NextSerial;
			Doc = MoveTemp(Before);
			Doc.World.NextSerial = FMath::Max(Doc.World.NextSerial, Serial);	// 発番した番号は欠番にする
			OutError = FString::Printf(TEXT("検査で誤りが出るため、この編集は断りました（文書は変えていません）：%s%s"), *FString::Join(Shown, TEXT(" / ")),
				NewErrors > Shown.Num() ? *FString::Printf(TEXT(" ほか %d 件"), NewErrors - Shown.Num()) : TEXT(""));
			return false;
		}
	}
	LastCheck = MoveTemp(After);
	PushUndo(MoveTemp(Before));
	MarkChanged();
	return true;
}

bool UEvsWorldEditorSubsystem::AddBuilding(const FString& TownId, EEvsBuildingType Type, const FVector2D& LocalPos, double LocalYawDeg, FString& OutBuildingId, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	FEvsWorldDoc Before = Doc;
	if (!EvsWorldEdit::AddBuilding(Doc, TownId, Type, LocalPos, LocalYawDeg, OutBuildingId, OutError))
	{
		return false;
	}
	return CommitEdit(MoveTemp(Before), OutError);
}

bool UEvsWorldEditorSubsystem::AddBuildingAtFreeSpot(const FString& TownId, EEvsBuildingType Type, FString& OutBuildingId, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	FVector2D Spot;
	if (!EvsWorldGen::FindFreeSpot(Doc, TownId, Type, Spot))
	{
		OutError = TEXT("町の中に空いている場所がありません");
		return false;
	}
	return AddBuilding(TownId, Type, Spot, 0.0, OutBuildingId, OutError);
}

bool UEvsWorldEditorSubsystem::MoveBuilding(const FString& BuildingId, const FVector2D& NewLocalPos, double NewLocalYawDeg, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	// 写しの上で動かし、街路・自動で並べた建物にかからないことを確かめてから書き戻す（探索で、重なっても動いていたのを見つけた）。
	FEvsWorldDoc Moved = Doc;
	if (!EvsWorldEdit::MoveBuilding(Moved, BuildingId, NewLocalPos, NewLocalYawDeg, OutError) ||
		!EvsWorldGen::CheckManualBuilding(Moved, BuildingId, OutError))
	{
		return false;
	}
	FEvsWorldDoc Before = MoveTemp(Doc);
	Doc = MoveTemp(Moved);
	return CommitEdit(MoveTemp(Before), OutError);
}

bool UEvsWorldEditorSubsystem::RemoveBuilding(const FString& BuildingId, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	FEvsWorldDoc Before = Doc;
	if (!EvsWorldEdit::RemoveBuilding(Doc, BuildingId, OutError))
	{
		return false;
	}
	return CommitEdit(MoveTemp(Before), OutError);
}

bool UEvsWorldEditorSubsystem::MoveTown(const FString& TownId, const FVector2D& NewCenter, FString& OutError)
{
	if (!bOpen)
	{
		OutError = TEXT("世界を開いていません");
		return false;
	}
	FEvsWorldDoc Before = Doc;
	if (!EvsWorldEdit::MoveTown(Doc, TownId, NewCenter, OutError))
	{
		return false;
	}
	return CommitEdit(MoveTemp(Before), OutError);
}

int32 UEvsWorldEditorSubsystem::ClearGenerated()
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	return EvsWorldApplier::ClearGeneratedActors(World);
}

FEvsApplyResult UEvsWorldEditorSubsystem::ApplyToLevel(bool bWriteLandscape)
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!bOpen)
	{
		LastApply = FEvsApplyResult();
		LastApply.Error = TEXT("世界を開いていません");
		return LastApply;
	}
	if (bWriteLandscape && AppliedDoc.IsSet() && EvsWorldApplier::FindLandscape(World))
	{
		// 増分：前に反映した文書との違いから汚れ範囲を求め、そこだけを作り直す。結果は全再生成と同じになる（04「影響範囲の計算」）。
		const FEvsGenPlan Before = EvsWorldGen::BuildPlan(AppliedDoc.GetValue());
		const FEvsGenPlan After = EvsWorldGen::BuildPlan(Doc);
		const FEvsDirtyArea Dirty = EvsWorldDirty::Compute(AppliedDoc.GetValue(), Before, Doc, After);
		LastApply = EvsWorldApplier::ApplyIncremental(World, Doc, Dirty);
		LastApply.bIncremental = !Dirty.bFull;
		LastApply.DirtyFraction = Dirty.bFull ? 1.0 : Dirty.AreaFraction;
		if (LastApply.bOk)
		{
			LastApply.PostIssues = EvsWorldApplier::CheckApplied(World, Doc, &Dirty);
		}
	}
	else
	{
		LastApply = EvsWorldApplier::Apply(World, Doc, bWriteLandscape);
		if (LastApply.bOk && bWriteLandscape)
		{
			LastApply.PostIssues = EvsWorldApplier::CheckApplied(World, Doc, nullptr);
		}
	}
	for (const FEvsCheckIssue& Issue : LastApply.PostIssues)
	{
		UE_LOG(LogEvsEditor, Warning, TEXT("反映の不具合（全再生成で直ります）：%s"), *Issue.ToString());
	}
	if (LastApply.bOk && bWriteLandscape)
	{
		AppliedDoc = Doc;
	}
	else
	{
		AppliedDoc.Reset();	// 高さを書かなかった：次は全部を作り直す
	}
	return LastApply;
}

FEvsApplyResult UEvsWorldEditorSubsystem::RegenerateAll()
{
	AppliedDoc.Reset();
	return ApplyToLevel(true);
}

// ---------------- UEvsWorldCommandlet ----------------

int32 UEvsWorldCommandlet::Main(const FString& Params)
{
	// 中身は生成コアの EvsWorldCli（試験からも呼べる）。ここは引数を読んで、報告をファイルと記録へ出すだけ。
	TMap<FString, FString> Args;
	for (const TCHAR* Key : { TEXT("world"), TEXT("op"), TEXT("script"), TEXT("mode"), TEXT("size"), TEXT("out") })
	{
		FString Value;
		if (FParse::Value(*Params, *(FString(Key) + TEXT("=")), Value))
		{
			Args.Add(Key, Value);
		}
	}
	if (FParse::Param(*Params, TEXT("save")))
	{
		Args.Add(TEXT("save"), TEXT("1"));
	}
	const FString WorldsRoot = FPaths::ProjectDir() / TEXT("WorldData");
	const FEvsCliResult Result = EvsWorldCli::Run(WorldsRoot, Args);
	for (const FString& Message : Result.Messages)
	{
		UE_LOG(LogEvsEditor, Display, TEXT("%s"), *Message);
	}
	FString ReportPath;
	if (FParse::Value(*Params, TEXT("report="), ReportPath) && Result.Report.IsValid())
	{
		FString Json;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Json);
		FJsonSerializer::Serialize(Result.Report.ToSharedRef(), Writer);
		if (!FFileHelper::SaveStringToFile(Json, *ReportPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			UE_LOG(LogEvsEditor, Error, TEXT("報告を書けません: %s"), *ReportPath);
			return 2;
		}
	}
	UE_LOG(LogEvsEditor, Display, TEXT("終了コード %d"), Result.ExitCode);
	return Result.ExitCode;
}
