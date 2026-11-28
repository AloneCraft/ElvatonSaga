#include "EvsMapImportEditor.h"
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
	const TArray<FEvsMapLabel> Labels = EvsMapImport::FindLabels(Mask);
	EvsMapImport::FillLabels(Mask);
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

	// 5. 検査してから書く（Save が検査する）。
	if (!EvsWorldDocIO::Save(MieFullPath(Request.OutputDir), Doc, Result.Errors))
	{
		Result.bOk = false;
		return Result;
	}
	Result.bOk = true;
	return Result;
}

// 使い方：Evs.ImportMapImage <画像> <出力フォルダー> <worldId>
// 画像と出力フォルダーは、相対ならプロジェクトのフォルダーからの相対。名前は worldId と同じにする。
static FAutoConsoleCommand GEvsImportMapImageCommand(
	TEXT("Evs.ImportMapImage"),
	TEXT("地図画像から世界の意味データを作る。使い方: Evs.ImportMapImage <画像> <出力フォルダー> <worldId>。WorldData/T1 へは書かない"),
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
