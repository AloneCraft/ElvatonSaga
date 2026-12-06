#include "EvsMapImportEditor.h"
#include "EvsWorldAutoRoads.h"
#include "EvsWorldEdit.h"
#include "EvsCoreLog.h"
#include "EvsMapImport.h"
#include "EvsWorldCheck.h"
#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	// 札の対応表から引いた 1 件。
	struct FEvsMieLabelEntry
	{
		FString Kind;
		FString Name;
	};

	FString MieFullPath(const FString& Path)
	{
		const FString Absolute = FPaths::IsRelative(Path) ? (FPaths::ProjectDir() / Path) : Path;
		FString Full = FPaths::ConvertRelativePathToFull(Absolute);
		FPaths::NormalizeDirectoryName(Full);
		FPaths::RemoveDuplicateSlashes(Full);
		return Full;
	}

	const TCHAR* MieClassName(int32 Index)
	{
		static const TCHAR* Names[] = {
			TEXT("Unknown"), TEXT("Sea"), TEXT("Lake"), TEXT("Plain"), TEXT("Forest"),
			TEXT("Mountain"), TEXT("HighMountain"), TEXT("Sand"), TEXT("Road"), TEXT("Label"),
		};
		static_assert(UE_ARRAY_COUNT(Names) == static_cast<int32>(EEvsTerrainClass::Count), "分類の名前の数が分類の数と合いません");
		return (Index >= 0 && Index < UE_ARRAY_COUNT(Names)) ? Names[Index] : TEXT("?");
	}

	// 札の対応表を読む。ファイルが無ければ何もしないで true。あるのに読めなければ false。
	bool MieLoadLabelTable(const FString& Path, TMap<int32, FEvsMieLabelEntry>& OutTable, FString& OutError)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			OutError = FString::Printf(TEXT("札の対応表を読めません: %s"), *Path);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("札の対応表が JSON として解釈できません: %s"), *Path);
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* Labels = nullptr;
		if (!Root->TryGetArrayField(TEXT("labels"), Labels))
		{
			OutError = FString::Printf(TEXT("札の対応表に labels の配列がありません: %s"), *Path);
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Labels)
		{
			const TSharedPtr<FJsonObject>* Item = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Item) || !Item)
			{
				continue;
			}
			int32 Number = 0;
			if (!(*Item)->TryGetNumberField(TEXT("number"), Number) || Number <= 0)
			{
				continue;
			}
			FEvsMieLabelEntry Entry;
			(*Item)->TryGetStringField(TEXT("kind"), Entry.Kind);
			(*Item)->TryGetStringField(TEXT("name"), Entry.Name);
			OutTable.Add(Number, Entry);
		}
		return true;
	}

	// PNG を読んで、BGRA の画素の並びにする。
	bool MieLoadPng(const FString& Path, TArray<FColor>& OutPixels, int32& OutWidth, int32& OutHeight, FString& OutError)
	{
		TArray<uint8> Bytes;
		// 無いファイルを読もうとするとエンジンが警告を出すので、先に確かめる。
		if (!FPaths::FileExists(Path) || !FFileHelper::LoadFileToArray(Bytes, *Path))
		{
			OutError = FString::Printf(TEXT("画像を読めません: %s"), *Path);
			return false;
		}
		IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
		if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num()))
		{
			OutError = FString::Printf(TEXT("PNG として解釈できません: %s"), *Path);
			return false;
		}
		TArray64<uint8> Raw;
		if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, Raw))
		{
			OutError = FString::Printf(TEXT("PNG の画素を取り出せません: %s"), *Path);
			return false;
		}
		OutWidth = Wrapper->GetWidth();
		OutHeight = Wrapper->GetHeight();
		if (OutWidth <= 0 || OutHeight <= 0 || Raw.Num() != static_cast<int64>(OutWidth) * OutHeight * 4)
		{
			OutError = FString::Printf(TEXT("PNG の大きさと画素の長さが合いません: %s"), *Path);
			return false;
		}
		OutPixels.SetNumUninitialized(OutWidth * OutHeight);
		FMemory::Memcpy(OutPixels.GetData(), Raw.GetData(), Raw.Num());
		return true;
	}
}

FString FEvsMapImportResult::MakeSummary() const
{
	FString Text;
	if (!bOk)
	{
		Text += TEXT("取り込みに失敗しました。\n");
		for (const FString& Error : Errors)
		{
			Text += FString::Printf(TEXT("  誤り: %s\n"), *Error);
		}
		return Text;
	}
	Text += FString::Printf(TEXT("画像 %d x %d。分類ごとの画素の数:\n"), ImageWidth, ImageHeight);
	if (ArrangeStrength > 0.0)
	{
		Text += FString::Printf(TEXT("アレンジ：混ぜ具合 %.2f、種 %lld。元の陸との重なり %.2f、大まかな並びの似かた %.2f\n"), ArrangeStrength, ArrangeSeed, LandOverlap, CoarseCorrelation);
	}
	for (int32 Index = 0; Index < ClassCounts.Num(); ++Index)
	{
		Text += FString::Printf(TEXT("  %s: %d\n"), MieClassName(Index), ClassCounts[Index]);
	}
	Text += FString::Printf(TEXT("札 %d 個を見つけ、町にしたのは %d 個（札の対応表: %s）。\n"), LabelsFound, TownsCreated, bUsedLabelTable ? TEXT("使った") : TEXT("なし。仮の名前"));
	for (const FEvsMapImportSkippedLabel& Label : Skipped)
	{
		Text += FString::Printf(TEXT("  町にしなかった札 %d（画素 %d, %d / 世界 %.1f, %.1f）: %s\n"), Label.Number, Label.CenterPixel.X, Label.CenterPixel.Y, Label.CenterWorldM.X, Label.CenterWorldM.Y, *Label.Reason);
	}
	return Text;
}

bool EvsMapImportEditor::IsProtectedOutputDir(const FString& OutputDir)
{
	const FString Out = MieFullPath(OutputDir);
	const FString Protected = MieFullPath(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("T1"));
	return Out.Equals(Protected, ESearchCase::IgnoreCase) || Out.StartsWith(Protected + TEXT("/"), ESearchCase::IgnoreCase);
}

namespace EvsMapImportEditorImpl
{
	// 町どうしを自動でつなぎ（EvsWorldAutoRoads）、検査（仕様書 04）で誤りの出る接続を外す。誤りがなくなるまで繰り返す（最大 8 回）。
	void ConnectRoads(FEvsWorldDoc& Doc, int32& OutCreated, TArray<FString>& OutDropped, FString& OutReport)
	{
		TArray<FString> Added;
		EvsWorldAutoRoads::Connect(Doc, EvsWorldAutoRoads::FSettings(), Added, OutReport);
		for (int32 Round = 0; Round < 8; ++Round)
		{
			TSet<FString> Bad;
			for (const FEvsCheckIssue& Issue : EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc)))
			{
				if (Issue.Severity != EEvsCheckSeverity::Error)
				{
					continue;
				}
				for (const FString& Id : TArray<FString>{ Issue.TargetId })
				{
					if (Added.Contains(Id))
					{
						Bad.Add(Id);
						OutDropped.Add(Id + TEXT("：") + Issue.ToString());
					}
				}
			}
			if (Bad.Num() == 0)
			{
				break;
			}
			for (const FString& Id : Bad)
			{
				FString Error;
				EvsWorldEdit::RemoveConnection(Doc, Id, Error);
				Added.Remove(Id);
			}
		}
		OutCreated = Added.Num();
	}
}

FEvsMapImportResult EvsMapImportEditor::ImportMapImage(const FEvsMapImportRequest& Request)
{
	FEvsMapImportResult Result;
	auto Fail = [&Result](const FString& Message)
	{
		Result.bOk = false;
		Result.Errors.Add(Message);
		return Result;
	};

	if (Request.OutputDir.IsEmpty() || Request.ImagePath.IsEmpty() || Request.WorldId.IsEmpty())
	{
		return Fail(TEXT("画像のパス・出力のフォルダー・worldId を指定してください"));
	}
	if (IsProtectedOutputDir(Request.OutputDir))
	{
		return Fail(FString::Printf(TEXT("出力先が正本の WorldData/T1 です。別のフォルダーを指定してください: %s"), *Request.OutputDir));
	}
	if (Request.SizeM != 4032 && Request.SizeM != 8064 && Request.SizeM != 16128)
	{
		return Fail(FString::Printf(TEXT("sizeM は 4032・8064・16128 のいずれかです: %d"), Request.SizeM));
	}

	// 1. 画像を読む。
	TArray<FColor> Pixels;
	FString Error;
	if (!MieLoadPng(MieFullPath(Request.ImagePath), Pixels, Result.ImageWidth, Result.ImageHeight, Error))
	{
		return Fail(Error);
	}
	if (Result.ImageWidth != Result.ImageHeight)
	{
		return Fail(FString::Printf(TEXT("画像は正方形でなければなりません: %d x %d"), Result.ImageWidth, Result.ImageHeight));
	}

	// 2. 分類 → 多数決 → 札の検出 → 札の穴埋め。
	FEvsTerrainMask Mask = EvsMapImport::Classify(Pixels, Result.ImageWidth, Result.ImageHeight, EvsMapImport::DefaultPalette());
	EvsMapImport::MajorityFilter(Mask, 2);
	TArray<FEvsMapLabel> Labels = EvsMapImport::FindLabels(Mask);
	EvsMapImport::FillLabels(Mask);

	// 2b. アレンジ（DEC-124）：陸と島の並びと札の位置関係だけを残し、海岸・山・湖・砂地・森を作り直す。
	if (Request.ArrangeStrength > 0.0)
	{
		TArray<FIntPoint> Centers;
		for (const FEvsMapLabel& Label : Labels)
		{
			Centers.Add(Label.Center);
		}
		FEvsArrangeSettings Arrange;
		Arrange.Strength = FMath::Clamp(Request.ArrangeStrength, 0.0, 1.0);
		Arrange.Seed = Request.ArrangeSeed;
		FEvsArrangeResult Arranged = EvsMapImport::Arrange(Mask, Request.SizeM, Centers, Arrange);
		for (int32 Index = 0; Index < Labels.Num(); ++Index)
		{
			const FIntPoint Shift = Arranged.LabelCenters[Index] - Labels[Index].Center;
			Labels[Index].Center += Shift;
			Labels[Index].Rect.Min += Shift;
			Labels[Index].Rect.Max += Shift;
		}
		Result.ArrangeStrength = Arrange.Strength;
		Result.ArrangeSeed = Arrange.Seed;
		Result.LandOverlap = Arranged.LandOverlap;
		Result.CoarseCorrelation = EvsMapImport::CoarseLandCorrelation(Mask, Arranged.Mask);
		Mask = MoveTemp(Arranged.Mask);
	}
	Result.ClassCounts = EvsMapImport::CountClasses(Mask);
	Result.LabelsFound = Labels.Num();

	// 3. 札の対応表（あれば）。
	TMap<int32, FEvsMieLabelEntry> Table;
	{
		FString TablePath = Request.LabelTablePath;
		if (TablePath.IsEmpty())
		{
			const FString Default = MieFullPath(FPaths::ProjectDir() / TEXT("WorldData") / TEXT("Sources") / TEXT("world_map_labels.json"));
			if (FPaths::FileExists(Default))
			{
				TablePath = Default;
			}
		}
		if (!TablePath.IsEmpty())
		{
			if (!MieLoadLabelTable(MieFullPath(TablePath), Table, Error))
			{
				return Fail(Error);
			}
			Result.bUsedLabelTable = true;
		}
	}

	// 4. 意味データを作る。座標は +X が北、+Y が東（仕様書 M1-01）。画像の上が北、右が東。画素の中心を世界座標へ直す。
	FEvsWorldDoc Doc;
	Doc.World.WorldId = Request.WorldId;
	Doc.World.Name = Request.Name.IsEmpty() ? Request.WorldId : Request.Name;
	Doc.World.Seed = Request.Seed;
	Doc.World.SizeM = Request.SizeM;
	Doc.World.GridSpacingM = 2.0;	// 地図画像から作る世界は 2m 間隔（決定記録 DEC-115）。8064m で 4033 x 4033 頂点
	Doc.Terrain.SeaLevelM = 0.0;
	Doc.World.NextSerial = 1;
	Doc.Terrain.TerrainMask = MaskFileName;
	Doc.TerrainMaskData = MakeShared<const FEvsTerrainMask>(Mask);

	const double CellM = static_cast<double>(Request.SizeM) / Result.ImageWidth;
	const double Half = Request.SizeM * 0.5;
	TArray<FVector2D> TownCenters;
	TMap<FString, FEvsMapImportSkippedLabel> TownLabels;	// 町ID → 元の札（検査で外すときに使う）
	for (int32 Index = 0; Index < Labels.Num(); ++Index)
	{
		const FEvsMapLabel& Label = Labels[Index];
		const int32 Number = Index + 1;
		const FVector2D CenterWorld = EvsWorldDocOps::QuantizePoint(FVector2D(Half - (Label.Center.Y + 0.5) * CellM, (Label.Center.X + 0.5) * CellM - Half));

		FString Skip;
		FString TownName = FString::Printf(TEXT("札 %d"), Number);
		if (const FEvsMieLabelEntry* Entry = Table.Find(Number))
		{
			if (!Entry->Name.IsEmpty())
			{
				TownName = Entry->Name;
			}
			if (!Entry->Kind.IsEmpty() && !Entry->Kind.Equals(TEXT("Town"), ESearchCase::IgnoreCase))
			{
				Skip = FString::Printf(TEXT("種類が %s（町にするのは Town だけ。いまは町以外の意味データを作らない）"), *Entry->Kind);
			}
		}
		const double Reach = ProvisionalTownRadiusM + 100.0; // 02_意味データ.md：中心から 半径+100m が世界の内側
		if (Skip.IsEmpty() && (FMath::Abs(CenterWorld.X) + Reach > Half || FMath::Abs(CenterWorld.Y) + Reach > Half))
		{
			Skip = TEXT("世界の端に近すぎる（中心から半径 + 100m が世界の内側に入らない）");
		}
		if (Skip.IsEmpty())
		{
			const EEvsTerrainClass Under = Mask.Get(Label.Center.X, Label.Center.Y);
			if (Under == EEvsTerrainClass::Sea || Under == EEvsTerrainClass::Lake)
			{
				Skip = FString::Printf(TEXT("札の下の地形が水（%s）"), MieClassName(static_cast<int32>(Under)));
			}
		}
		if (Skip.IsEmpty())
		{
			for (const FVector2D& Other : TownCenters)
			{
				if (FVector2D::Distance(Other, CenterWorld) < MinTownSpacingM)
				{
					Skip = FString::Printf(TEXT("ほかの町に近すぎる（中心の間隔が %.0fm 未満）"), MinTownSpacingM);
					break;
				}
			}
		}
		if (!Skip.IsEmpty())
		{
			FEvsMapImportSkippedLabel Skipped;
			Skipped.Number = Number;
			Skipped.CenterPixel = Label.Center;
			Skipped.CenterWorldM = CenterWorld;
			Skipped.Reason = Skip;
			Result.Skipped.Add(Skipped);
			continue;
		}

		FEvsTownDef Town;
		Town.Id = EvsWorldDocOps::IssueId(Doc, TEXT("TWN"));
		Town.Name = TownName;
		Town.Center = CenterWorld;
		Town.RadiusM = ProvisionalTownRadiusM;
		Town.Layout = EEvsTownLayout::Organic;
		Town.Seed = Request.Seed + Number;
		// 小の雛形（02_意味データ.md）。合計 10 棟。
		Town.BuildingQuota.Add(TEXT("House"), 7);
		Town.BuildingQuota.Add(TEXT("Shop"), 2);
		Town.BuildingQuota.Add(TEXT("Inn"), 1);
		Doc.Towns.Add(Town);
		TownCenters.Add(CenterWorld);
		FEvsMapImportSkippedLabel& Info = TownLabels.Add(Town.Id);
		Info.Number = Number;
		Info.CenterPixel = Label.Center;
		Info.CenterWorldM = CenterWorld;
	}

	// 4b. 検査（仕様書 04）で誤りの出る町は、町にしない（山の上の札など。札の対応表が無いと、洞窟や塔の印も町の候補になる）。
	// 町を外すと、ほかの町の結果も変わることがあるので、誤りがなくなるまで繰り返す（DEC-123）。
	for (int32 Round = 0; Round < 8 && Doc.Towns.Num() > 0; ++Round)
	{
		const TArray<FEvsCheckIssue> Issues = EvsWorldCheck::Run(Doc, EvsWorldGen::BuildPlan(Doc));
		TMap<FString, FString> BadTowns;	// 町ID → 最初の誤りの文
		for (const FEvsCheckIssue& Issue : Issues)
		{
			if (Issue.Severity != EEvsCheckSeverity::Error)
			{
				continue;
			}
			// 1 つの誤りで外す町は 1 つだけ（「近すぎる」の組なら先の町）。組の片方をもう外すなら、相手は残して次の回で確かめ直す。
			TArray<FString> Ids = Issue.RelatedIds;
			Ids.Insert(Issue.TargetId, 0);
			Ids.RemoveAll([&TownLabels](const FString& Id) { return !TownLabels.Contains(Id); });
			const bool bAlreadyHandled = Ids.ContainsByPredicate([&BadTowns](const FString& Id) { return BadTowns.Contains(Id); });
			if (!bAlreadyHandled && Ids.Num() > 0)
			{
				BadTowns.Add(Ids[0], Issue.ToString());
			}
		}
		if (BadTowns.Num() == 0)
		{
			break;
		}
		Doc.Towns.RemoveAll([&BadTowns](const FEvsTownDef& Town) { return BadTowns.Contains(Town.Id); });
		for (const TPair<FString, FString>& Bad : BadTowns)
		{
			FEvsMapImportSkippedLabel Skipped = TownLabels.FindChecked(Bad.Key);
			Skipped.Reason = TEXT("町にすると検査で誤りが出る：") + Bad.Value;
			Result.Skipped.Add(Skipped);
		}
	}
	Result.TownsCreated = Doc.Towns.Num();

	// 4c. 町どうしを街道でつなぐ（DEC-141。利用者が「自動でつなぐ」を選んだ）。検査で誤りの出る接続は、町ではなく接続を外す。
	EvsMapImportEditorImpl::ConnectRoads(Doc, Result.RoadsCreated, Result.RoadsDropped, Result.RoadReport);

	// 5. 検査してから書く（Save が検査する）。
	if (!EvsWorldDocIO::Save(MieFullPath(Request.OutputDir), Doc, Result.Errors))
	{
		Result.bOk = false;
		return Result;
	}
	Result.bOk = true;
	return Result;
}

bool EvsMapImportEditor::ValidateNewWorldId(const FString& WorldsRoot, const FString& WorldId, FString& OutError)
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
	if (FPaths::DirectoryExists(MieFullPath(WorldsRoot) / WorldId))
	{
		OutError = FString::Printf(TEXT("世界ID（%s）はすでにあります。上書きしません。別のIDにしてください"), *WorldId);
		return false;
	}
	return true;
}

FEvsMapImportResult EvsMapImportEditor::ImportMapImageAsNewWorld(const FString& WorldsRoot, const FEvsMapImportRequest& Template, FString& OutWorldDir)
{
	FString IdError;
	if (!ValidateNewWorldId(WorldsRoot, Template.WorldId, IdError))
	{
		FEvsMapImportResult Refused;
		Refused.Errors.Add(IdError);
		return Refused;
	}
	FEvsMapImportRequest Request = Template;
	Request.OutputDir = MieFullPath(WorldsRoot) / Template.WorldId;
	if (Request.Name.IsEmpty())
	{
		Request.Name = Template.WorldId;
	}
	OutWorldDir = Request.OutputDir;
	FEvsMapImportResult Result = ImportMapImage(Request);
	if (!Result.bOk)
	{
		// 上で「フォルダーが無い」ことを確かめてあるので、ここにあるのは今回の作りかけだけ。
		IFileManager::Get().DeleteDirectory(*Request.OutputDir, false, true);
	}
	return Result;
}

FEvsCliResult EvsMapImportEditor::RunImportCli(const FString& WorldsRoot, const TMap<FString, FString>& Args)
{
	FEvsCliResult R;
	R.Report = MakeShared<FJsonObject>();
	const FString WorldId = Args.FindRef(TEXT("out"));
	R.Report->SetStringField(TEXT("op"), TEXT("importmap"));
	R.Report->SetStringField(TEXT("worldId"), WorldId);
	auto Fail = [&R](const FString& Message)
	{
		R.ExitCode = 2;
		R.Messages.Add(Message);
		R.Report->SetBoolField(TEXT("ok"), false);
		TArray<TSharedPtr<FJsonValue>> Errors;
		Errors.Add(MakeShared<FJsonValueString>(Message));
		R.Report->SetArrayField(TEXT("errors"), Errors);
		R.Report->SetStringField(TEXT("error"), Message);
		return R;
	};

	if (Args.FindRef(TEXT("image")).IsEmpty())
	{
		return Fail(TEXT("image=<地図の画像（PNG）> を指定してください"));
	}
	if (WorldId.IsEmpty())
	{
		return Fail(TEXT("out=<新しい世界ID> を指定してください"));
	}

	FEvsMapImportRequest Request;
	Request.ImagePath = Args.FindRef(TEXT("image"));
	Request.WorldId = WorldId;
	Request.Name = Args.Contains(TEXT("name")) ? Args.FindRef(TEXT("name")) : WorldId;
	Request.LabelTablePath = Args.FindRef(TEXT("labels"));
	if (!Request.LabelTablePath.IsEmpty() && !FPaths::FileExists(MieFullPath(Request.LabelTablePath)))
	{
		return Fail(FString::Printf(TEXT("札の対応表がありません: %s"), *Request.LabelTablePath));
	}
	if (!Request.LabelTablePath.IsEmpty())
	{
		Request.LabelTablePath = MieFullPath(Request.LabelTablePath);
	}
	if (Args.Contains(TEXT("arrange")))
	{
		Request.ArrangeStrength = FCString::Atod(*Args.FindRef(TEXT("arrange")));
	}
	if (Args.Contains(TEXT("arrangeseed")))
	{
		Request.ArrangeSeed = FCString::Atoi64(*Args.FindRef(TEXT("arrangeseed")));
	}

	FString WorldDir;
	const FEvsMapImportResult Result = ImportMapImageAsNewWorld(WorldsRoot, Request, WorldDir);
	R.Report->SetStringField(TEXT("worldDir"), WorldDir);
	if (!Result.bOk)
	{
		return Fail(FString::Join(Result.Errors, TEXT(" / ")));
	}

	// 警告：町にしなかった札と、外した街道の接続。
	TArray<TSharedPtr<FJsonValue>> Warnings;
	TArray<TSharedPtr<FJsonValue>> SkippedJson;
	for (const FEvsMapImportSkippedLabel& Label : Result.Skipped)
	{
		const FString Text = FString::Printf(TEXT("札 %d を町にしなかった: %s"), Label.Number, *Label.Reason);
		Warnings.Add(MakeShared<FJsonValueString>(Text));
		R.Messages.Add(Text);
		SkippedJson.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%d：%s"), Label.Number, *Label.Reason)));
	}
	for (const FString& Dropped : Result.RoadsDropped)
	{
		const FString Text = TEXT("街道の接続を外した: ") + Dropped;
		Warnings.Add(MakeShared<FJsonValueString>(Text));
		R.Messages.Add(Text);
	}
	R.Report->SetBoolField(TEXT("ok"), true);
	R.Report->SetNumberField(TEXT("towns"), Result.TownsCreated);
	R.Report->SetNumberField(TEXT("labelsFound"), Result.LabelsFound);
	R.Report->SetNumberField(TEXT("roads"), Result.RoadsCreated);
	R.Report->SetBoolField(TEXT("usedLabelTable"), Result.bUsedLabelTable);
	R.Report->SetArrayField(TEXT("skipped"), SkippedJson);
	R.Report->SetArrayField(TEXT("warnings"), Warnings);
	R.Report->SetArrayField(TEXT("errors"), TArray<TSharedPtr<FJsonValue>>());
	R.Report->SetStringField(TEXT("summary"), Result.MakeSummary());
	R.Messages.Add(FString::Printf(TEXT("世界 %s を作りました: %s（町 %d・札 %d・街道 %d・警告 %d）"), *WorldId, *WorldDir, Result.TownsCreated, Result.LabelsFound, Result.RoadsCreated, Warnings.Num()));
	R.ExitCode = 0;
	return R;
}

// 使い方：Evs.ImportMapImage <画像> <出力フォルダー> <worldId> [混ぜ具合 0〜1] [種]
// 画像と出力フォルダーは、相対ならプロジェクトのフォルダーからの相対。名前は worldId と同じにする。
static FAutoConsoleCommand GEvsImportMapImageCommand(
	TEXT("Evs.ImportMapImage"),
	TEXT("地図画像から世界の意味データを作る。使い方: Evs.ImportMapImage <画像> <出力フォルダー> <worldId> [アレンジの混ぜ具合 0〜1] [種]。WorldData/T1 へは書かない"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() < 3)
		{
			UE_LOG(LogEvsCore, Error, TEXT("使い方: Evs.ImportMapImage <画像> <出力フォルダー> <worldId>"));
			return;
		}
		FEvsMapImportRequest Request;
		Request.ImagePath = Args[0];
		Request.OutputDir = Args[1];
		Request.WorldId = Args[2];
		Request.Name = Args[2];
		if (Args.Num() >= 4)
		{
			Request.ArrangeStrength = FCString::Atod(*Args[3]);
		}
		if (Args.Num() >= 5)
		{
			Request.ArrangeSeed = FCString::Atoi64(*Args[4]);
		}
		const FEvsMapImportResult Result = EvsMapImportEditor::ImportMapImage(Request);
		const FString Summary = Result.MakeSummary();
		if (Result.bOk)
		{
			UE_LOG(LogEvsCore, Log, TEXT("地図画像を取り込みました: %s\n%s"), *Request.OutputDir, *Summary);
		}
		else
		{
			UE_LOG(LogEvsCore, Error, TEXT("%s"), *Summary);
		}
	}));

// アレンジの下見（DEC-124）：取り込まずに、アレンジした分類を平らな画像（PNG）に書き、元との重なりを記録に出す。
// 使い方：Evs.ArrangePreview <画像> <出力 PNG> <混ぜ具合> <種> [曲げる量 m] [海岸のノイズ] [ぼかす幅 m] [海岸の波長 m]
// 札の位置は白い四角で描く。値の調整と、種どうしの見比べに使う。
namespace
{
	FColor MiePreviewColor(EEvsTerrainClass K)
	{
		switch (K)
		{
		case EEvsTerrainClass::Sea: return FColor(60, 110, 200);
		case EEvsTerrainClass::Lake: return FColor(40, 60, 150);
		case EEvsTerrainClass::Plain: return FColor(130, 190, 90);
		case EEvsTerrainClass::Forest: return FColor(50, 120, 50);
		case EEvsTerrainClass::Mountain: return FColor(150, 140, 130);
		case EEvsTerrainClass::HighMountain: return FColor(90, 70, 50);
		case EEvsTerrainClass::Sand: return FColor(220, 200, 120);
		case EEvsTerrainClass::Road: return FColor(140, 120, 60);
		default: return FColor(0, 0, 0);
		}
	}
}

static FAutoConsoleCommand GEvsArrangePreviewCommand(
	TEXT("Evs.ArrangePreview"),
	TEXT("アレンジの下見の画像を書く。使い方: Evs.ArrangePreview <画像> <出力 PNG> <混ぜ具合> <種> [曲げる量 m] [海岸のノイズ] [ぼかす幅 m] [海岸の波長 m]"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() < 4)
		{
			UE_LOG(LogEvsCore, Error, TEXT("使い方: Evs.ArrangePreview <画像> <出力 PNG> <混ぜ具合> <種> [曲げる量 m] [海岸のノイズ] [ぼかす幅 m] [海岸の波長 m]"));
			return;
		}
		TArray<FColor> Pixels;
		int32 W = 0, H = 0;
		FString Error;
		if (!MieLoadPng(MieFullPath(Args[0]), Pixels, W, H, Error))
		{
			UE_LOG(LogEvsCore, Error, TEXT("%s"), *Error);
			return;
		}
		FEvsTerrainMask Mask = EvsMapImport::Classify(Pixels, W, H, EvsMapImport::DefaultPalette());
		EvsMapImport::MajorityFilter(Mask, 2);
		const TArray<FEvsMapLabel> Labels = EvsMapImport::FindLabels(Mask);
		EvsMapImport::FillLabels(Mask);
		TArray<FIntPoint> Centers;
		for (const FEvsMapLabel& Label : Labels)
		{
			Centers.Add(Label.Center);
		}
		FEvsArrangeSettings Settings;
		Settings.Strength = FCString::Atod(*Args[2]);
		Settings.Seed = FCString::Atoi64(*Args[3]);
		if (Args.Num() >= 5) { Settings.WarpAmplitudeM = FCString::Atod(*Args[4]); }
		if (Args.Num() >= 6) { Settings.CoastNoise = FCString::Atod(*Args[5]); }
		if (Args.Num() >= 7) { Settings.BlurM = FCString::Atod(*Args[6]); }
		if (Args.Num() >= 8) { Settings.CoastWavelengthM = FCString::Atod(*Args[7]); }
		const FEvsArrangeResult Arranged = EvsMapImport::Arrange(Mask, 8064.0, Centers, Settings);

		TArray<FColor> Out;
		Out.SetNumUninitialized(W * H);
		for (int32 I = 0; I < W * H; ++I)
		{
			Out[I] = MiePreviewColor(static_cast<EEvsTerrainClass>(Arranged.Mask.Classes[I]));
		}
		for (const FIntPoint& C : Arranged.LabelCenters)
		{
			for (int32 Y = C.Y - 4; Y <= C.Y + 4; ++Y)
			{
				for (int32 X = C.X - 4; X <= C.X + 4; ++X)
				{
					if (X >= 0 && Y >= 0 && X < W && Y < H)
					{
						Out[Y * W + X] = FColor::White;
					}
				}
			}
		}
		IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		const TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
		const FString OutPath = MieFullPath(Args[1]);
		if (!Wrapper.IsValid() || !Wrapper->SetRaw(Out.GetData(), Out.Num() * sizeof(FColor), W, H, ERGBFormat::BGRA, 8)
			|| !FFileHelper::SaveArrayToFile(Wrapper->GetCompressed(), *OutPath))
		{
			UE_LOG(LogEvsCore, Error, TEXT("下見の画像を書けません: %s"), *OutPath);
			return;
		}
		UE_LOG(LogEvsCore, Log, TEXT("アレンジの下見を書きました: %s（混ぜ具合 %.2f、種 %lld、曲げる量 %.0fm、海岸のノイズ %.2f、ぼかす幅 %.0fm、海岸の波長 %.0fm）。元の陸との重なり %.3f、大まかな並びの似かた %.3f"),
			*OutPath, Settings.Strength, Settings.Seed, Settings.WarpAmplitudeM, Settings.CoastNoise, Settings.BlurM, Settings.CoastWavelengthM,
			Arranged.LandOverlap, EvsMapImport::CoarseLandCorrelation(Mask, Arranged.Mask));
	}));

// 使い方：Evs.AutoConnectRoads <worldId>
// 既存の世界の町どうしを自動で街道でつなぎ（DEC-141）、検査で誤りの出る接続は外して保存する。T1 へは書かない。
static FAutoConsoleCommand GEvsAutoConnectRoadsCommand(
	TEXT("Evs.AutoConnectRoads"),
	TEXT("既存の世界の町どうしを自動で街道でつなぐ。使い方: Evs.AutoConnectRoads <worldId>。WorldData/T1 へは書かない"),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() < 1 || Args[0] == TEXT("T1"))
		{
			UE_LOG(LogEvsCore, Error, TEXT("使い方: Evs.AutoConnectRoads <worldId>（T1 は正本なので書かない）"));
			return;
		}
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("WorldData") / Args[0]);
		FEvsWorldDoc Doc;
		TArray<FString> Errors;
		if (!EvsWorldDocIO::Load(Dir, Doc, Errors))
		{
			UE_LOG(LogEvsCore, Error, TEXT("世界 %s を読めません：%s"), *Args[0], *FString::Join(Errors, TEXT(" / ")));
			return;
		}
		int32 Created = 0;
		TArray<FString> Dropped;
		FString Report;
		EvsMapImportEditorImpl::ConnectRoads(Doc, Created, Dropped, Report);
		if (!EvsWorldDocIO::Save(Dir, Doc, Errors))
		{
			UE_LOG(LogEvsCore, Error, TEXT("世界 %s を保存できません：%s"), *Args[0], *FString::Join(Errors, TEXT(" / ")));
			return;
		}
		UE_LOG(LogEvsCore, Display, TEXT("街道をつなぎました：世界 %s・接続 %d 本（外した %d 本）。%s"), *Args[0], Created, Dropped.Num(), *Report);
		for (const FString& D : Dropped)
		{
			UE_LOG(LogEvsCore, Display, TEXT("外した接続：%s"), *D);
		}
	}));
