#include "EvsWorldDoc.h"
#include "EvsWorldGen.h"
#include "EvsDungeonGimmick.h"
#include "EvsCoreLog.h"
#include "JsonObjectConverter.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"

DEFINE_LOG_CATEGORY(LogEvsCore);

namespace
{
	const int32 SupportedFormatVersion = 1;

	template <typename StructType>
	bool ReadStructFile(const FString& Path, StructType& Out, TArray<FString>& OutErrors, bool bOptional = false)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			if (bOptional && !FPaths::FileExists(Path))
			{
				return true;
			}
			OutErrors.Add(FString::Printf(TEXT("読めません: %s"), *Path));
			return false;
		}
		if (!FJsonObjectConverter::JsonObjectStringToUStruct(Text, &Out, 0, 0))
		{
			OutErrors.Add(FString::Printf(TEXT("JSON として解釈できません: %s"), *Path));
			return false;
		}
		return true;
	}

	// 初期値のままなら書かない項目（川の "dry"、町の "riverCrossings"）を JSON の木から取り除く。
	// 後から足した項目で、既存の世界のファイルが 1 文字も変わらないようにするため（決定記録 DEC-114 と同じ考え方）。
	void StripOptionalKeys(const TSharedPtr<FJsonObject>& Object)
	{
		if (!Object.IsValid())
		{
			return;
		}
		bool bDryValue = false;
		if (Object->TryGetBoolField(TEXT("dry"), bDryValue) && !bDryValue)
		{
			Object->RemoveField(TEXT("dry"));
		}
		bool bRefillableValue = false;
		if (Object->TryGetBoolField(TEXT("refillable"), bRefillableValue) && !bRefillableValue)
		{
			Object->RemoveField(TEXT("refillable"));
		}
		double RemovableSpanValue = 0.0;
		if (Object->TryGetNumberField(TEXT("removableSpanM"), RemovableSpanValue) && RemovableSpanValue == 0.0)
		{
			Object->RemoveField(TEXT("removableSpanM"));
		}
		const TArray<TSharedPtr<FJsonValue>>* Crossings = nullptr;
		if (Object->TryGetArrayField(TEXT("riverCrossings"), Crossings) && Crossings->Num() == 0)
		{
			Object->RemoveField(TEXT("riverCrossings"));
		}
		bool bTrailValue = false;
		if (Object->TryGetBoolField(TEXT("trail"), bTrailValue) && !bTrailValue)
		{
			Object->RemoveField(TEXT("trail"));
		}
		bool bToPointValue = false;
		if (Object->TryGetBoolField(TEXT("hasToPoint"), bToPointValue) && !bToPointValue)
		{
			Object->RemoveField(TEXT("hasToPoint"));
			Object->RemoveField(TEXT("toPoint"));
		}
		const TSharedPtr<FJsonObject>* NoiseOrigin = nullptr;
		if (Object->TryGetObjectField(TEXT("noiseOriginM"), NoiseOrigin) && (*NoiseOrigin)->GetNumberField(TEXT("x")) == 0.0 && (*NoiseOrigin)->GetNumberField(TEXT("y")) == 0.0)
		{
			Object->RemoveField(TEXT("noiseOriginM"));
		}
		bool bTwoWayValue = false;
		if (Object->TryGetBoolField(TEXT("bExitTwoWay"), bTwoWayValue) && !bTwoWayValue)
		{
			Object->RemoveField(TEXT("bExitTwoWay"));
		}
		FString OpenFlagValue;
		if (Object->TryGetStringField(TEXT("openFlag"), OpenFlagValue) && OpenFlagValue.IsEmpty())
		{
			Object->RemoveField(TEXT("openFlag"));	// 宝箱の開く印（DEC-457）
		}
		double TerracesValue = 0.0;
		if (Object->TryGetNumberField(TEXT("terraces"), TerracesValue) && TerracesValue == 0.0)
		{
			Object->RemoveField(TEXT("terraces"));
		}
		bool bClosedValue = false;
		if (Object->TryGetBoolField(TEXT("closed"), bClosedValue) && !bClosedValue)
		{
			Object->RemoveField(TEXT("closed"));
		}
		const TArray<TSharedPtr<FJsonValue>>* Barriers = nullptr;
		if (Object->TryGetArrayField(TEXT("barriers"), Barriers) && Barriers->Num() == 0)
		{
			Object->RemoveField(TEXT("barriers"));
		}
		const TArray<TSharedPtr<FJsonValue>>* Landslides = nullptr;
		if (Object->TryGetArrayField(TEXT("landslides"), Landslides) && Landslides->Num() == 0)
		{
			Object->RemoveField(TEXT("landslides"));
		}
		for (const TCHAR* Key : { TEXT("passes"), TEXT("fords") })	// 峠と、川の浅瀬（DEC-440）
		{
			const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
			if (Object->TryGetArrayField(Key, Items) && Items->Num() == 0)
			{
				Object->RemoveField(Key);
			}
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Object->Values)
		{
			if (!Field.Value.IsValid())
			{
				continue;
			}
			if (Field.Value->Type == EJson::Object)
			{
				StripOptionalKeys(Field.Value->AsObject());
			}
			else if (Field.Value->Type == EJson::Array)
			{
				for (const TSharedPtr<FJsonValue>& Item : Field.Value->AsArray())
				{
					if (Item.IsValid() && Item->Type == EJson::Object)
					{
						StripOptionalKeys(Item->AsObject());
					}
				}
			}
		}
	}

	template <typename StructType>
	bool WriteStructFile(const FString& Path, const StructType& In, TArray<FString>& OutErrors)
	{
		FString Text;
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		bool bConverted = FJsonObjectConverter::UStructToJsonObject(StructType::StaticStruct(), &In, Json, 0, 0);
		if (bConverted)
		{
			StripOptionalKeys(Json);
			const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Text, 0);
			bConverted = FJsonSerializer::Serialize(Json, Writer);
		}
		if (!bConverted)
		{
			OutErrors.Add(FString::Printf(TEXT("JSON へ変換できません: %s"), *Path));
			return false;
		}
		// 改行は LF、字下げは空白2つに統一する（git の差分を安定させる）。
		Text.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		Text.ReplaceInline(TEXT("\t"), TEXT("  "));
		if (!Text.EndsWith(TEXT("\n")))
		{
			Text += TEXT("\n");
		}

		const FString TempPath = Path + TEXT(".tmp");
		if (!FFileHelper::SaveStringToFile(Text, *TempPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			OutErrors.Add(FString::Printf(TEXT("書けません: %s"), *TempPath));
			return false;
		}
		// 読み直して、書いた内容がそのまま解釈できることを確かめてから置き換える。
		StructType Check;
		FString CheckText;
		if (!FFileHelper::LoadFileToString(CheckText, *TempPath) || !FJsonObjectConverter::JsonObjectStringToUStruct(CheckText, &Check, 0, 0))
		{
			OutErrors.Add(FString::Printf(TEXT("書いた内容を読み直せません: %s"), *TempPath));
			IFileManager::Get().Delete(*TempPath);
			return false;
		}
		if (!IFileManager::Get().Move(*Path, *TempPath, true, true))
		{
			OutErrors.Add(FString::Printf(TEXT("置き換えられません: %s"), *Path));
			return false;
		}
		return true;
	}

	bool IsFiniteNumber(double Value)
	{
		return FMath::IsFinite(Value);
	}

	int32 SerialOf(const FString& Id)
	{
		int32 DashIndex = INDEX_NONE;
		if (!Id.FindLastChar(TEXT('-'), DashIndex))
		{
			return 0;
		}
		return FCString::Atoi(*Id.Mid(DashIndex + 1));
	}
}

FEvsTownDef* FEvsWorldDoc::FindTown(const FString& TownId)
{
	return Towns.FindByPredicate([&TownId](const FEvsTownDef& Town) { return Town.Id == TownId; });
}

const FEvsTownDef* FEvsWorldDoc::FindTown(const FString& TownId) const
{
	return Towns.FindByPredicate([&TownId](const FEvsTownDef& Town) { return Town.Id == TownId; });
}

FEvsBuildingDef* FEvsWorldDoc::FindBuilding(const FString& BuildingId, FEvsTownDef** OutTown)
{
	for (FEvsTownDef& Town : Towns)
	{
		for (FEvsBuildingDef& Building : Town.Buildings)
		{
			if (Building.Id == BuildingId)
			{
				if (OutTown)
				{
					*OutTown = &Town;
				}
				return &Building;
			}
		}
	}
	return nullptr;
}

FEvsTerrainSettings FEvsWorldDoc::MakeTerrainSettings() const
{
	FEvsTerrainSettings Settings;
	Settings.Seed = World.Seed;
	Settings.PlainBaseHeightM = World.PlainBaseHeightM;
	return Settings;
}

FEvsMaskTerrainSettings FEvsWorldDoc::MakeMaskTerrainSettings() const
{
	FEvsMaskTerrainSettings Settings;
	Settings.Seed = World.Seed;
	Settings.SeaLevelM = Terrain.SeaLevelM;
	Settings.PlainHeightM = World.PlainBaseHeightM;
	Settings.NoiseOriginM = Terrain.NoiseOriginM;
	return Settings;
}

FEvsTerrainSampler FEvsWorldDoc::MakeTerrainSampler() const
{
	if (TerrainMaskData.IsValid() && TerrainMaskData->Width > 0)
	{
		const FEvsMaskTerrainPtr MaskTerrain = EvsMapImport::MakeMaskTerrain(*TerrainMaskData, static_cast<double>(World.SizeM), MakeMaskTerrainSettings());
		FEvsTerrainSampler Sampler(MakeTerrainSettings(), Sketch.Mountains, MaskTerrain);
		Sampler.SetLandslides(Sketch.Landslides);
		Sampler.SetPasses(Sketch.Passes);
		return Sampler;
	}
	FEvsTerrainSampler Sampler(MakeTerrainSettings(), Sketch.Mountains);
	Sampler.SetLandslides(Sketch.Landslides);
	Sampler.SetPasses(Sketch.Passes);
	return Sampler;
}

void EvsBarrier::AppendSegments(const FEvsBarrierDef& Barrier, TArray<FVector2D>& OutPairs)
{
	const int32 Count = Barrier.Points.Num();
	for (int32 Index = 0; Index + 1 < Count; ++Index)
	{
		OutPairs.Add(Barrier.Points[Index]);
		OutPairs.Add(Barrier.Points[Index + 1]);
	}
	if (Barrier.Closed && Count >= 3)
	{
		OutPairs.Add(Barrier.Points[Count - 1]);
		OutPairs.Add(Barrier.Points[0]);
	}
}

double EvsWorldDocOps::QuantizeLength(double ValueM)
{
	return FMath::RoundToDouble(ValueM * 1000.0) / 1000.0;
}

double EvsWorldDocOps::QuantizeAngle(double ValueDeg)
{
	return FMath::RoundToDouble(ValueDeg * 100.0) / 100.0;
}

FVector2D EvsWorldDocOps::QuantizePoint(const FVector2D& PointM)
{
	return FVector2D(QuantizeLength(PointM.X), QuantizeLength(PointM.Y));
}

FString EvsWorldDocOps::IssueId(FEvsWorldDoc& Doc, const TCHAR* Prefix)
{
	const int32 Serial = Doc.World.NextSerial;
	Doc.World.NextSerial = Serial + 1;
	return FString::Printf(TEXT("%s-%06d"), Prefix, Serial);
}

FVector2D EvsWorldDocOps::TownToWorld(const FEvsTownDef& Town, const FVector2D& LocalPos)
{
	const double Rad = FMath::DegreesToRadians(Town.YawDeg);
	const double C = FMath::Cos(Rad);
	const double S = FMath::Sin(Rad);
	return FVector2D(Town.Center.X + LocalPos.X * C - LocalPos.Y * S, Town.Center.Y + LocalPos.X * S + LocalPos.Y * C);
}

FVector2D EvsWorldDocOps::WorldToTown(const FEvsTownDef& Town, const FVector2D& WorldPos)
{
	const double Rad = FMath::DegreesToRadians(Town.YawDeg);
	const double C = FMath::Cos(Rad);
	const double S = FMath::Sin(Rad);
	const double DX = WorldPos.X - Town.Center.X;
	const double DY = WorldPos.Y - Town.Center.Y;
	return FVector2D(DX * C + DY * S, -DX * S + DY * C);
}

bool EvsWorldDocOps::ConnectionEndM(const FEvsWorldDoc& Doc, const FEvsConnectionDef& Connection, FVector2D& OutEndM)
{
	if (Connection.HasToPoint)
	{
		OutEndM = Connection.ToPoint;
		return true;
	}
	if (const FEvsTownDef* To = Doc.FindTown(Connection.ToTown))
	{
		OutEndM = To->Center;
		return true;
	}
	return false;
}

FVector EvsWorldDocOps::BuildingSizeM(EEvsBuildingType Type)
{
	switch (Type)
	{
	case EEvsBuildingType::Shop: return FVector(10.0, 8.0, 4.5);
	case EEvsBuildingType::Inn: return FVector(14.0, 10.0, 7.0);
	case EEvsBuildingType::Temple: return FVector(16.0, 22.0, 10.0);
	case EEvsBuildingType::Hall: return FVector(18.0, 14.0, 8.0);
	case EEvsBuildingType::Castle: return FVector(EvsCastle::FootprintHalfWidthM * 2.0, 24.0, 14.0);	// 【仮】幅 38m（本体 30m + 右の脇の坂 4m + 左の余白 4m）。正面の手前 8m が石の階段（段の高さ 0.3m × 8 段）、その奥が城の本体
	case EEvsBuildingType::GrandStair: return FVector(EvsGrandStair::DepthM, EvsGrandStair::FootprintHalfWidthM * 2.0, EvsGrandStair::PodiumM);	// 【仮】奥行 16m（手前 8m が石段、奥 8m が踊り場）・幅 18m（踊り場 10m + 右の荷車坂 4m + 左の余白 4m）・高さ 2m
	case EEvsBuildingType::House:
	default: return FVector(8.0, 7.0, 4.0);
	}
}

bool EvsWorldDocOps::IsLandmarkBuilding(EEvsBuildingType Type)
{
	return Type == EEvsBuildingType::Castle || Type == EEvsBuildingType::GrandStair;
}

bool EvsWorldDocOps::IsWalkableStructure(EEvsBuildingType Type)
{
	return Type == EEvsBuildingType::GrandStair;
}

bool EvsWorldDocOps::Validate(const FEvsWorldDoc& Doc, TArray<FString>& OutErrors)
{
	const int32 ErrorsBefore = OutErrors.Num();
	TSet<FString> SeenIds;
	int32 MaxSerial = 0;

	auto CheckId = [&](const FString& Id, const TCHAR* What)
	{
		if (Id.IsEmpty())
		{
			OutErrors.Add(FString::Printf(TEXT("%s の ID が空です"), What));
			return;
		}
		bool bAlready = false;
		SeenIds.Add(Id, &bAlready);
		if (bAlready)
		{
			OutErrors.Add(FString::Printf(TEXT("ID が重複しています: %s"), *Id));
		}
		MaxSerial = FMath::Max(MaxSerial, SerialOf(Id));
	};
	auto CheckNumber = [&](double Value, const FString& Id, const TCHAR* Field)
	{
		if (!IsFiniteNumber(Value))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の %s が数値ではありません（NaN か無限大）"), *Id, Field));
		}
	};
	auto CheckRange = [&](double Value, double Min, double Max, const FString& Id, const TCHAR* Field)
	{
		CheckNumber(Value, Id, Field);
		if (IsFiniteNumber(Value) && (Value < Min || Value > Max))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の %s が範囲外です: %g（%g〜%g）"), *Id, Field, Value, Min, Max));
		}
	};

	if (Doc.World.FormatVersion > SupportedFormatVersion)
	{
		OutErrors.Add(FString::Printf(TEXT("formatVersion %d は、この版が対応する %d より新しいため読めません"), Doc.World.FormatVersion, SupportedFormatVersion));
	}
	if (Doc.World.WorldId.IsEmpty())
	{
		OutErrors.Add(TEXT("worldId が空です"));
	}
	if (Doc.World.SizeM != 4032 && Doc.World.SizeM != 8064 && Doc.World.SizeM != 16128)
	{
		OutErrors.Add(FString::Printf(TEXT("sizeM は 4032・8064・16128 のいずれかです: %d"), Doc.World.SizeM));
	}
	// 高さの標本間隔：形だけの世界（T1）は 1.0、地図画像から作る世界は 2.0（決定記録 DEC-115）。
	if (!(Doc.World.GridSpacingM == 1.0 || Doc.World.GridSpacingM == 2.0))
	{
		OutErrors.Add(FString::Printf(TEXT("gridSpacingM は 1.0 か 2.0 です: %g"), Doc.World.GridSpacingM));
	}
	const double Half = Doc.World.SizeM * 0.5;
	CheckNumber(Doc.Terrain.SeaLevelM, TEXT("terrain"), TEXT("seaLevelM"));
	CheckNumber(Doc.Terrain.NoiseOriginM.X, TEXT("terrain"), TEXT("noiseOriginM.x"));
	CheckNumber(Doc.Terrain.NoiseOriginM.Y, TEXT("terrain"), TEXT("noiseOriginM.y"));
	if (!Doc.Terrain.TerrainMask.IsEmpty())
	{
		// 世界のフォルダの中のファイル名だけを許す（フォルダの外を指さない）。
		const FString& MaskName = Doc.Terrain.TerrainMask;
		if (MaskName.Contains(TEXT("/")) || MaskName.Contains(TEXT("\\")) || MaskName.Contains(TEXT("..")) || MaskName.Contains(TEXT(":")))
		{
			OutErrors.Add(FString::Printf(TEXT("terrainMask は世界のフォルダの中のファイル名だけです: %s"), *MaskName));
		}
	}

	for (const FEvsMountainDef& M : Doc.Sketch.Mountains)
	{
		CheckId(M.Id, TEXT("山地"));
		CheckRange(M.RadiusM.X, 50.0, 4000.0, M.Id, TEXT("radiusM[0]"));
		CheckRange(M.RadiusM.Y, 50.0, 4000.0, M.Id, TEXT("radiusM[1]"));
		CheckRange(M.PeakHeightM, 50.0, 800.0, M.Id, TEXT("peakHeightM"));
		CheckRange(M.Center.X, -Half, Half, M.Id, TEXT("center.x"));
		CheckRange(M.Center.Y, -Half, Half, M.Id, TEXT("center.y"));
	}
	for (const FEvsLandslideDef& L : Doc.Sketch.Landslides)
	{
		CheckId(L.Id, TEXT("山崩れ"));
		CheckRange(L.RadiusM, 10.0, 200.0, L.Id, TEXT("radiusM"));
		CheckRange(L.HeightM, 1.0, 60.0, L.Id, TEXT("heightM"));
		CheckRange(static_cast<double>(L.Boulders), 0.0, 30.0, L.Id, TEXT("boulders"));
		CheckRange(L.Center.X, -Half, Half, L.Id, TEXT("center.x"));
		CheckRange(L.Center.Y, -Half, Half, L.Id, TEXT("center.y"));
	}
	for (const FEvsBarrierDef& B : Doc.Sketch.Barriers)
	{
		CheckId(B.Id, TEXT("倒木・大岩の列"));
		if (B.Kind != TEXT("boulder") && B.Kind != TEXT("log"))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の kind は boulder か log です: %s"), *B.Id, *B.Kind));
		}
		if (B.Points.Num() < 2 || B.Points.Num() > 128)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の points は 2〜128 点です（%d 点）"), *B.Id, B.Points.Num()));
		}
		for (const FVector2D& P : B.Points)
		{
			CheckRange(P.X, -Half, Half, B.Id, TEXT("points.x"));
			CheckRange(P.Y, -Half, Half, B.Id, TEXT("points.y"));
		}
	}
	for (const FEvsPassDef& P : Doc.Sketch.Passes)
	{
		CheckId(P.Id, TEXT("峠"));
		CheckRange(P.WidthM, 4.0, 30.0, P.Id, TEXT("widthM"));
		if (P.Points.Num() < 2 || P.Points.Num() > 32)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の points は 2〜32 点です: %d"), *P.Id, P.Points.Num()));
		}
		for (const FVector2D& Point : P.Points)
		{
			CheckRange(Point.X, -Half, Half, P.Id, TEXT("points.x"));
			CheckRange(Point.Y, -Half, Half, P.Id, TEXT("points.y"));
		}
	}
	for (const FEvsForestDef& F : Doc.Sketch.Forests)
	{
		CheckId(F.Id, TEXT("森"));
		CheckRange(F.RadiusM.X, 50.0, 4000.0, F.Id, TEXT("radiusM[0]"));
		CheckRange(F.RadiusM.Y, 50.0, 4000.0, F.Id, TEXT("radiusM[1]"));
		CheckRange(F.Density, 0.0, 1.0, F.Id, TEXT("density"));
		CheckRange(F.Center.X, -Half, Half, F.Id, TEXT("center.x"));
		CheckRange(F.Center.Y, -Half, Half, F.Id, TEXT("center.y"));
	}
	for (const FEvsRiverDef& R : Doc.Sketch.Rivers)
	{
		CheckId(R.Id, TEXT("川"));
		CheckRange(R.WidthM, 6.0, 60.0, R.Id, TEXT("widthM"));
		CheckRange(R.DepthM, 1.0, 6.0, R.Id, TEXT("depthM"));
		if (R.Points.Num() < 2 || R.Points.Num() > 32)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の points は 2〜32 点です: %d"), *R.Id, R.Points.Num()));
		}
		for (const FVector2D& P : R.Points)
		{
			CheckNumber(P.X, R.Id, TEXT("points.x"));
			CheckNumber(P.Y, R.Id, TEXT("points.y"));
		}
		if (R.Dry && R.Fords.Num() > 0)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の fords は、水のある川にだけ書けます（干上がった川は、どこでも歩けます）"), *R.Id));
		}
		for (const FEvsFordDef& Ford : R.Fords)
		{
			CheckRange(Ford.At.X, -Half, Half, R.Id, TEXT("fords.at.x"));
			CheckRange(Ford.At.Y, -Half, Half, R.Id, TEXT("fords.at.y"));
			CheckRange(Ford.LengthM, 6.0, 60.0, R.Id, TEXT("fords.lengthM"));
			CheckRange(Ford.WaterDepthM, 0.05, 0.4, R.Id, TEXT("fords.waterDepthM"));
		}
	}

	TSet<FString> TownIds;
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		CheckId(Town.Id, TEXT("町"));
		TownIds.Add(Town.Id);
		CheckRange(Town.RadiusM, 60.0, 400.0, Town.Id, TEXT("radiusM"));
		CheckNumber(Town.Center.X, Town.Id, TEXT("center.x"));
		CheckNumber(Town.Center.Y, Town.Id, TEXT("center.y"));
		CheckNumber(Town.YawDeg, Town.Id, TEXT("yawDeg"));
		const double Reach = Town.RadiusM + 100.0;
		if (FMath::Abs(Town.Center.X) + Reach > Half || FMath::Abs(Town.Center.Y) + Reach > Half)
		{
			OutErrors.Add(FString::Printf(TEXT("%s が世界の範囲に入っていません（中心から 半径+100m が世界の内側であること）"), *Town.Id));
		}
		for (const FString& CrossingId : Town.RiverCrossings)
		{
			if (!Doc.Sketch.Rivers.ContainsByPredicate([&CrossingId](const FEvsRiverDef& R) { return R.Id == CrossingId; }))
			{
				OutErrors.Add(FString::Printf(TEXT("%s の riverCrossings に、存在しない川があります: %s"), *Town.Id, *CrossingId));
			}
		}
		if (Town.Terraces != 0 && (Town.Terraces < 2 || Town.Terraces > 6))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の terraces は 0 か 2〜6 です: %d"), *Town.Id, Town.Terraces));
		}
		int32 QuotaTotal = 0;
		for (const TPair<FString, int32>& Quota : Town.BuildingQuota)
		{
			if (Quota.Value < 0)
			{
				OutErrors.Add(FString::Printf(TEXT("%s の buildingQuota が負です: %s"), *Town.Id, *Quota.Key));
			}
			QuotaTotal += Quota.Value;
		}
		if (QuotaTotal > 120)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の建物の合計は 120 までです: %d"), *Town.Id, QuotaTotal));
		}
		// 制約 7：種類ごとの建物の数が buildingQuota より多いのは違反（少ないのは、生成が足すのでよい）。DEC-164。
		{
			TMap<EEvsBuildingType, int32> Counts;
			for (const FEvsBuildingDef& Building : Town.Buildings)
			{
				if (!IsLandmarkBuilding(Building.Type))	// 城は割り当てに数えない（手置きだけ）
				{
					Counts.FindOrAdd(Building.Type)++;
				}
			}
			for (const TPair<EEvsBuildingType, int32>& Pair : Counts)
			{
				int32 Quota = 0;
				for (const TPair<FString, int32>& Q : Town.BuildingQuota)
				{
					EEvsBuildingType Type;
					Quota += (EvsWorldGen::ParseBuildingType(Q.Key, Type) && Type == Pair.Key) ? Q.Value : 0;
				}
				if (Pair.Value > Quota)
				{
					OutErrors.Add(FString::Printf(TEXT("%s の %s が %d 棟あり、buildingQuota（%d）より多いです"), *Town.Id, EvsWorldGen::BuildingTypeKey(Pair.Key), Pair.Value, Quota));
				}
			}
		}

		TSet<FString> StreetIds;
		for (const FEvsGateDef& Gate : Town.Gates)
		{
			CheckId(Gate.Id, TEXT("門"));
			CheckNumber(Gate.AngleDeg, Gate.Id, TEXT("angleDeg"));
		}
		for (const FEvsStreetDef& Street : Town.Streets)
		{
			CheckId(Street.Id, TEXT("街路"));
			StreetIds.Add(Street.Id);
		}
		for (const FEvsBuildingDef& Building : Town.Buildings)
		{
			CheckId(Building.Id, TEXT("建物"));
			CheckNumber(Building.LocalPos.X, Building.Id, TEXT("localPos.x"));
			CheckNumber(Building.LocalPos.Y, Building.Id, TEXT("localPos.y"));
			CheckNumber(Building.LocalYawDeg, Building.Id, TEXT("localYawDeg"));
			if (!Building.StreetId.IsEmpty() && !StreetIds.Contains(Building.StreetId))
			{
				OutErrors.Add(FString::Printf(TEXT("%s の streetId が同じ町の街路を指していません: %s"), *Building.Id, *Building.StreetId));
			}
		}
	}

	TSet<FString> ConnectionIds;
	TSet<FString> ConnectionPairs;
	for (const FEvsConnectionDef& Connection : Doc.Roads.Connections)
	{
		CheckId(Connection.Id, TEXT("街道の接続"));
		ConnectionIds.Add(Connection.Id);
		if (Connection.HasToPoint)
		{
			// 片方の端が点の道（DEC-437）。町の円の中で終わる道は、門から外へ出られない。
			if (!Connection.ToTown.IsEmpty())
			{
				OutErrors.Add(FString::Printf(TEXT("%s は点で終わる道（hasToPoint）なので、toTown は空にします: %s"), *Connection.Id, *Connection.ToTown));
			}
			const FEvsTownDef* From = Doc.FindTown(Connection.FromTown);
			if (!From)
			{
				OutErrors.Add(FString::Printf(TEXT("%s の端の町が存在しません: %s"), *Connection.Id, *Connection.FromTown));
			}
			CheckRange(Connection.ToPoint.X, -Half, Half, Connection.Id, TEXT("toPoint.x"));
			CheckRange(Connection.ToPoint.Y, -Half, Half, Connection.Id, TEXT("toPoint.y"));
			if (From && FVector2D::Distance(From->Center, Connection.ToPoint) <= From->RadiusM)
			{
				OutErrors.Add(FString::Printf(TEXT("%s の toPoint が、出発の町 %s の円の中にあります"), *Connection.Id, *Connection.FromTown));
			}
		}
		else if (!TownIds.Contains(Connection.FromTown) || !TownIds.Contains(Connection.ToTown))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の端の町が存在しません: %s → %s"), *Connection.Id, *Connection.FromTown, *Connection.ToTown));
		}
		if (Connection.FromTown == Connection.ToTown)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の両端が同じ町です"), *Connection.Id));
		}
		const FString Pair = Connection.HasToPoint
			? FString::Printf(TEXT("%s|%.3f,%.3f"), *Connection.FromTown, Connection.ToPoint.X, Connection.ToPoint.Y)
			: Connection.FromTown < Connection.ToTown
			? Connection.FromTown + TEXT("|") + Connection.ToTown
			: Connection.ToTown + TEXT("|") + Connection.FromTown;
		bool bAlready = false;
		ConnectionPairs.Add(Pair, &bAlready);
		if (bAlready)
		{
			OutErrors.Add(FString::Printf(TEXT("同じ町の組の接続が重複しています: %s"), *Connection.Id));
		}
		const int32 MaxWaypoints = Connection.Trail ? 256 : 8;	// 山道は折り返しの折れ点が多い（DEC-331）
		if (Connection.Waypoints.Num() > MaxWaypoints)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の waypoints は %d 点までです"), *Connection.Id, MaxWaypoints));
		}
	}
	TSet<FString> RiverIds;
	for (const FEvsRiverDef& R : Doc.Sketch.Rivers)
	{
		RiverIds.Add(R.Id);
	}
	for (const FEvsRiverDef& R : Doc.Sketch.Rivers)
	{
		if (R.Refillable && !R.Dry)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の refillable は、干上がった川（dry）にだけ書けます"), *R.Id));
		}
	}
	for (const FEvsBridgeDef& Bridge : Doc.Roads.Bridges)
	{
		CheckId(Bridge.Id, TEXT("橋"));
		// 町を横切る川の橋は、接続でなく町を指す（外せる真ん中の長さを持つため。DEC-321）。
		if ((!ConnectionIds.Contains(Bridge.ConnectionId) && !TownIds.Contains(Bridge.ConnectionId)) || !RiverIds.Contains(Bridge.RiverId))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の参照先（接続か川）が存在しません"), *Bridge.Id));
		}
		if (!FMath::IsFinite(Bridge.RemovableSpanM) || Bridge.RemovableSpanM < 0.0 || Bridge.RemovableSpanM > 60.0)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の removableSpanM は 0〜60 です: %.3f"), *Bridge.Id, Bridge.RemovableSpanM));
		}
	}
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		TSet<FString> GateConnections;
		for (const FEvsGateDef& Gate : Town.Gates)
		{
			if (!Gate.ConnectionId.IsEmpty() && !ConnectionIds.Contains(Gate.ConnectionId))
			{
				OutErrors.Add(FString::Printf(TEXT("%s の connectionId が存在しません: %s"), *Gate.Id, *Gate.ConnectionId));
				continue;
			}
			// 制約 3：門と接続は 1 対 1。同じ接続の門が 2 つ、または接続の端でない町の門は違反。
			// 足りない門は補完が足すので、補完の前の文書では無くてもよい（DEC-164）。
			bool bDup = false;
			GateConnections.Add(Gate.ConnectionId, &bDup);
			if (bDup)
			{
				OutErrors.Add(FString::Printf(TEXT("%s に、接続 %s の門が 2 つ以上あります"), *Town.Id, *Gate.ConnectionId));
			}
			const FEvsConnectionDef* Connection = Doc.Roads.Connections.FindByPredicate([&Gate](const FEvsConnectionDef& C) { return C.Id == Gate.ConnectionId; });
			if (Connection && Connection->FromTown != Town.Id && Connection->ToTown != Town.Id)
			{
				OutErrors.Add(FString::Printf(TEXT("%s は接続 %s の端の町ではないのに、門 %s があります"), *Town.Id, *Gate.ConnectionId, *Gate.Id));
			}
		}
	}
	for (const FEvsProtectArea& Area : Doc.Protect.Areas)
	{
		CheckId(Area.Id, TEXT("保護範囲"));
		if (Area.Polygon.Num() < 3 || Area.Polygon.Num() > 32)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の polygon は 3〜32 点です: %d"), *Area.Id, Area.Polygon.Num()));
			continue;
		}
		// 制約 6 と CHK-02：世界の範囲に入っていて、自分と交わらない単純な多角形（DEC-164）。
		for (const FVector2D& P : Area.Polygon)
		{
			CheckNumber(P.X, Area.Id, TEXT("polygon.x"));
			CheckNumber(P.Y, Area.Id, TEXT("polygon.y"));
			if (FMath::Abs(P.X) > Half || FMath::Abs(P.Y) > Half)
			{
				OutErrors.Add(FString::Printf(TEXT("%s の頂点 (%.1f, %.1f) が世界の範囲の外です"), *Area.Id, P.X, P.Y));
				break;
			}
		}
		const int32 N = Area.Polygon.Num();
		bool bCross = false;
		for (int32 I = 0; I < N && !bCross; ++I)
		{
			const FVector2D A = Area.Polygon[I], B = Area.Polygon[(I + 1) % N];
			for (int32 J = I + 2; J < N && !bCross; ++J)
			{
				if (I == 0 && J == N - 1)
				{
					continue;	// となり合う辺（最後と最初）
				}
				const FVector2D C = Area.Polygon[J], D = Area.Polygon[(J + 1) % N];
				auto Cross = [](const FVector2D& U, const FVector2D& V) { return U.X * V.Y - U.Y * V.X; };
				const double D1 = Cross(B - A, C - A), D2 = Cross(B - A, D - A), D3 = Cross(D - C, A - C), D4 = Cross(D - C, B - C);
				bCross = ((D1 > 0) != (D2 > 0)) && ((D3 > 0) != (D4 > 0)) && D1 != 0 && D2 != 0 && D3 != 0 && D4 != 0;
			}
		}
		if (bCross)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の polygon が自分と交わっています"), *Area.Id));
		}
	}

	// 始めの町の指定：あるなら、町として存在すること。
	if (!Doc.Start.TownId.IsEmpty() && !TownIds.Contains(Doc.Start.TownId))
	{
		OutErrors.Add(FString::Printf(TEXT("始めの町 %s が存在しません"), *Doc.Start.TownId));
	}

	// 敵の群れ：形だけ確かめる。種類が unit_types.json にあるかは、データを読む検査（EvsWorldEnemies::Check）が見る。
	for (const FEvsWorldEnemyGroup& Group : Doc.Enemies.Groups)
	{
		CheckId(Group.Id, TEXT("敵の群れ"));
		CheckNumber(Group.Center.X, Group.Id, TEXT("center.x"));
		CheckNumber(Group.Center.Y, Group.Id, TEXT("center.y"));
		CheckNumber(Group.SpreadM, Group.Id, TEXT("spreadM"));
		if (Group.UnitType.IsEmpty())
		{
			OutErrors.Add(FString::Printf(TEXT("%s の unitType が空です"), *Group.Id));
		}
		if (Group.Count <= 0)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の count は 1 以上です: %d"), *Group.Id, Group.Count));
		}
		if (IsFiniteNumber(Group.SpreadM) && Group.SpreadM < 0.0)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の spreadM は 0 以上です: %g"), *Group.Id, Group.SpreadM));
		}
		if (IsFiniteNumber(Group.Center.X) && IsFiniteNumber(Group.Center.Y) && (FMath::Abs(Group.Center.X) > Half || FMath::Abs(Group.Center.Y) > Half))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の center (%.1f, %.1f) が世界の範囲の外です"), *Group.Id, Group.Center.X, Group.Center.Y));
		}
	}

	// 宝箱：形だけ確かめる。品が items.json にあるかは、データを読む検査（EvsWorldChestCheck::Check）が見る。
	// ダンジョンの中の宝箱も同じ決まり（名前は野の宝箱とも重ならない。開けた記録を名前で持つため）。
	TArray<const FEvsWorldChest*> AllChests;
	for (const FEvsWorldChest& Chest : Doc.Chests.Chests) { AllChests.Add(&Chest); }
	for (const FEvsWorldDungeon& Dungeon : Doc.Dungeons.Dungeons)
	{
		CheckId(Dungeon.Id, TEXT("ダンジョン"));
		if (Dungeon.Tier < 1)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の tier は 1 以上です: %d"), *Dungeon.Id, Dungeon.Tier));
		}
		// 並びが成り立つか（形・入口・出口へ届くか）と、全体が世界の中にあるか。
		for (const FString& LayoutError : EvsDungeon::Check(Dungeon.Layout).Errors)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の並び：%s"), *Dungeon.Id, *LayoutError));
		}
		// 仕掛け（DEC-310）：形が正しく、解ける（入口からすべての出口へ届く。鍵穴の鍵は持っているものとする）。
		{
			TArray<FString> GimmickErrors;
			EvsDungeonGimmick::Validate(Dungeon.Layout, Dungeon.Gimmicks, GimmickErrors);
			for (const FString& GimmickError : GimmickErrors)
			{
				OutErrors.Add(FString::Printf(TEXT("%s の%s"), *Dungeon.Id, *GimmickError));
			}
			if (GimmickErrors.Num() == 0 && Dungeon.Gimmicks.Num() > 0)
			{
				TSet<FString> Keys;
				for (const FEvsWorldGimmick& G : Dungeon.Gimmicks) { if (!G.Item.IsEmpty()) { Keys.Add(G.Item); } }
				if (!EvsDungeonGimmick::Solvable(Dungeon.Layout, Dungeon.Gimmicks, Keys))
				{
					OutErrors.Add(FString::Printf(TEXT("%s の仕掛けは、入口から出口まで解けません（スイッチが自分の扉の向こうにある、など）"), *Dungeon.Id));
				}
			}
		}
		const FVector2D DungeonCenter = EvsDungeon::BoundsCenterM(Dungeon.Layout);
		const FVector2D DungeonHalf = EvsDungeon::BoundsHalfSizeM(Dungeon.Layout);
		if (!IsFiniteNumber(DungeonCenter.X) || !IsFiniteNumber(DungeonCenter.Y)
			|| FMath::Abs(DungeonCenter.X) + DungeonHalf.X > Half || FMath::Abs(DungeonCenter.Y) + DungeonHalf.Y > Half)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の並びが世界の範囲の外へ出ています"), *Dungeon.Id));
		}
		if (Dungeon.bHasExitTo
			&& (!IsFiniteNumber(Dungeon.ExitToX) || !IsFiniteNumber(Dungeon.ExitToY) || FMath::Abs(Dungeon.ExitToX) > Half || FMath::Abs(Dungeon.ExitToY) > Half))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の出口の先が世界の範囲の外です"), *Dungeon.Id));
		}
		if (Dungeon.bExitTwoWay)
		{
			// 両口（DEC-437）：外の口は並びの外にあり、中へ入ったときに立つマスが出口の隣にある（仕掛けのマスには出さない）。
			FIntPoint MouthCell;
			if (!Dungeon.bHasExitTo)
			{
				OutErrors.Add(FString::Printf(TEXT("%s の両口（bExitTwoWay）には、出口の先（bHasExitTo）が要ります"), *Dungeon.Id));
			}
			else if (FMath::Abs(Dungeon.ExitToX - DungeonCenter.X) <= DungeonHalf.X && FMath::Abs(Dungeon.ExitToY - DungeonCenter.Y) <= DungeonHalf.Y)
			{
				OutErrors.Add(FString::Printf(TEXT("%s の両口の外の口が、自分の並びの中にあります"), *Dungeon.Id));
			}
			if (!EvsDungeon::FindMouthCell(Dungeon.Layout, MouthCell)
				|| Dungeon.Gimmicks.ContainsByPredicate([&MouthCell](const FEvsWorldGimmick& G) { return G.Col == MouthCell.X && G.Row == MouthCell.Y; }))
			{
				OutErrors.Add(FString::Printf(TEXT("%s の両口で入ったときに立つマスが、出口の隣にありません（壁か仕掛けでふさがっています）"), *Dungeon.Id));
			}
		}
		for (const FEvsWorldChest& Chest : Dungeon.Chests) { AllChests.Add(&Chest); }
		for (const FEvsWorldEnemyGroup& Group : Dungeon.EnemyGroups)
		{
			CheckId(Group.Id, TEXT("ダンジョンの敵の群れ"));
			if (Group.UnitType.IsEmpty() || Group.Count <= 0)
			{
				OutErrors.Add(FString::Printf(TEXT("%s の群れ %s は、種類が空でなく数が 1 以上です"), *Dungeon.Id, *Group.Id));
			}
		}
	}
	for (const FEvsWorldChest* ChestPtr : AllChests)
	{
		const FEvsWorldChest& Chest = *ChestPtr;
		CheckId(Chest.Id, TEXT("宝箱"));
		CheckNumber(Chest.Center.X, Chest.Id, TEXT("center.x"));
		CheckNumber(Chest.Center.Y, Chest.Id, TEXT("center.y"));
		if (IsFiniteNumber(Chest.Center.X) && IsFiniteNumber(Chest.Center.Y) && (FMath::Abs(Chest.Center.X) > Half || FMath::Abs(Chest.Center.Y) > Half))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の center (%.1f, %.1f) が世界の範囲の外です"), *Chest.Id, Chest.Center.X, Chest.Center.Y));
		}
		if (Chest.Items.Num() == 0)
		{
			OutErrors.Add(FString::Printf(TEXT("%s の items が空です（1 行以上）"), *Chest.Id));
		}
		if (!Chest.OpenFlag.IsEmpty() && !Chest.OpenFlag.StartsWith(TEXT("story.")))
		{
			OutErrors.Add(FString::Printf(TEXT("%s の openFlag は story. で始めます: %s"), *Chest.Id, *Chest.OpenFlag));
		}
		for (const FEvsWorldChestItem& Line : Chest.Items)
		{
			if (Line.Item.IsEmpty())
			{
				OutErrors.Add(FString::Printf(TEXT("%s の品の id が空です"), *Chest.Id));
			}
			if (Line.Count < 1 || Line.Count > 99)
			{
				OutErrors.Add(FString::Printf(TEXT("%s の %s の count は 1〜99 です: %d"), *Chest.Id, *Line.Item, Line.Count));
			}
		}
	}

	if (Doc.World.NextSerial <= MaxSerial)
	{
		OutErrors.Add(FString::Printf(TEXT("nextSerial（%d）は、使われている番号の最大値（%d）より大きくなければなりません"), Doc.World.NextSerial, MaxSerial));
	}

	return OutErrors.Num() == ErrorsBefore;
}

bool EvsWorldDocIO::Load(const FString& Directory, FEvsWorldDoc& OutDoc, TArray<FString>& OutErrors)
{
	FEvsWorldDoc Doc;
	bool bOk = ReadStructFile(Directory / TEXT("world.json"), Doc.World, OutErrors);
	bOk &= ReadStructFile(Directory / TEXT("sketch.json"), Doc.Sketch, OutErrors, true);
	bOk &= ReadStructFile(Directory / TEXT("roads.json"), Doc.Roads, OutErrors, true);
	bOk &= ReadStructFile(Directory / TEXT("protect.json"), Doc.Protect, OutErrors, true);
	bOk &= ReadStructFile(Directory / TEXT("enemies.json"), Doc.Enemies, OutErrors, true);	// 無ければ敵の群れなし（古い世界）
	bOk &= ReadStructFile(Directory / TEXT("chests.json"), Doc.Chests, OutErrors, true);	// 無ければ宝箱なし（古い世界）
	bOk &= ReadStructFile(Directory / TEXT("dungeons.json"), Doc.Dungeons, OutErrors, true);	// 無ければダンジョンなし（古い世界）
	bOk &= ReadStructFile(Directory / TEXT("start.json"), Doc.Start, OutErrors, true);		// 無ければ始めの町の指定なし（古い世界）

	TArray<FString> TownFiles;
	IFileManager::Get().FindFiles(TownFiles, *(Directory / TEXT("towns") / TEXT("*.json")), true, false);
	TownFiles.Sort();	// 読む順を固定する
	for (const FString& FileName : TownFiles)
	{
		FEvsTownDef Town;
		if (ReadStructFile(Directory / TEXT("towns") / FileName, Town, OutErrors))
		{
			Doc.Towns.Add(MoveTemp(Town));
		}
		else
		{
			bOk = false;
		}
	}
	if (!bOk)
	{
		return false;
	}
	if (FPaths::FileExists(Directory / TEXT("terrain.json")) && !ReadStructFile(Directory / TEXT("terrain.json"), Doc.Terrain, OutErrors))
	{
		return false;
	}
	if (!EvsWorldDocOps::Validate(Doc, OutErrors))
	{
		return false;
	}
	if (!Doc.Terrain.TerrainMask.IsEmpty())
	{
		FEvsTerrainMask Mask;
		FString Error;
		if (!EvsMapImport::ReadMaskFile(Directory / Doc.Terrain.TerrainMask, Mask, Error))
		{
			OutErrors.Add(FString::Printf(TEXT("terrainMask を読めません: %s"), *Error));
			return false;
		}
		Doc.TerrainMaskData = MakeShared<const FEvsTerrainMask>(MoveTemp(Mask));
	}
	OutDoc = MoveTemp(Doc);
	return true;
}

bool EvsWorldDocIO::Save(const FString& Directory, const FEvsWorldDoc& Doc, TArray<FString>& OutErrors)
{
	if (!EvsWorldDocOps::Validate(Doc, OutErrors))
	{
		return false;
	}
	IFileManager& FileManager = IFileManager::Get();
	FileManager.MakeDirectory(*(Directory / TEXT("towns")), true);

	bool bOk = true;
	if (!Doc.Terrain.TerrainMask.IsEmpty())
	{
		const FString MaskPath = Directory / Doc.Terrain.TerrainMask;
		if (Doc.TerrainMaskData.IsValid())
		{
			FString Error;
			if (!EvsMapImport::WriteMaskFile(MaskPath, *Doc.TerrainMaskData, Error))
			{
				OutErrors.Add(Error);
				bOk = false;
			}
		}
		else if (!FPaths::FileExists(MaskPath))
		{
			// 分類の画素を持っていない文書は、フォルダーに既にあるファイルをそのまま使う。無ければ書けない。
			OutErrors.Add(FString::Printf(TEXT("terrainMask の画素がなく、ファイルもありません: %s"), *MaskPath));
			bOk = false;
		}
	}
	bOk &= WriteStructFile(Directory / TEXT("world.json"), Doc.World, OutErrors);
	bOk &= WriteStructFile(Directory / TEXT("sketch.json"), Doc.Sketch, OutErrors);
	// 地図画像から作った世界だけ terrain.json を書く。分類を使わない世界では、古い terrain.json を消す。
	if (!Doc.Terrain.TerrainMask.IsEmpty())
	{
		bOk &= WriteStructFile(Directory / TEXT("terrain.json"), Doc.Terrain, OutErrors);
	}
	else if (FPaths::FileExists(Directory / TEXT("terrain.json")))
	{
		FileManager.Delete(*(Directory / TEXT("terrain.json")));
	}
	bOk &= WriteStructFile(Directory / TEXT("roads.json"), Doc.Roads, OutErrors);
	bOk &= WriteStructFile(Directory / TEXT("protect.json"), Doc.Protect, OutErrors);
	// 敵の群れがあるときだけ enemies.json を書く。無い世界では、古い enemies.json を消す。
	// 群れを持たない世界（T1・W1）のファイルを 1 文字も変えないため、world.json の版は上げず別のファイルにした。
	if (Doc.Enemies.Groups.Num() > 0)
	{
		bOk &= WriteStructFile(Directory / TEXT("enemies.json"), Doc.Enemies, OutErrors);
	}
	else if (FPaths::FileExists(Directory / TEXT("enemies.json")))
	{
		FileManager.Delete(*(Directory / TEXT("enemies.json")));
	}
	// 宝箱も同じ：あるときだけ chests.json を書き、無い世界では古い chests.json を消す。
	if (Doc.Chests.Chests.Num() > 0)
	{
		bOk &= WriteStructFile(Directory / TEXT("chests.json"), Doc.Chests, OutErrors);
	}
	else if (FPaths::FileExists(Directory / TEXT("chests.json")))
	{
		FileManager.Delete(*(Directory / TEXT("chests.json")));
	}
	// ダンジョンも同じ：あるときだけ dungeons.json を書き、無い世界では古い dungeons.json を消す。
	if (Doc.Dungeons.Dungeons.Num() > 0)
	{
		bOk &= WriteStructFile(Directory / TEXT("dungeons.json"), Doc.Dungeons, OutErrors);
	}
	else if (FPaths::FileExists(Directory / TEXT("dungeons.json")))
	{
		FileManager.Delete(*(Directory / TEXT("dungeons.json")));
	}
	// 始めの町を指定したときだけ start.json を書く。指定のない世界では、古い start.json を消す。
	if (!Doc.Start.TownId.IsEmpty())
	{
		bOk &= WriteStructFile(Directory / TEXT("start.json"), Doc.Start, OutErrors);
	}
	else if (FPaths::FileExists(Directory / TEXT("start.json")))
	{
		FileManager.Delete(*(Directory / TEXT("start.json")));
	}

	TSet<FString> Written;
	for (const FEvsTownDef& Town : Doc.Towns)
	{
		const FString FileName = Town.Id + TEXT(".json");
		Written.Add(FileName);
		bOk &= WriteStructFile(Directory / TEXT("towns") / FileName, Town, OutErrors);
	}
	// 文書から消えた町のファイルを消す。
	TArray<FString> Existing;
	FileManager.FindFiles(Existing, *(Directory / TEXT("towns") / TEXT("*.json")), true, false);
	for (const FString& FileName : Existing)
	{
		if (!Written.Contains(FileName))
		{
			FileManager.Delete(*(Directory / TEXT("towns") / FileName));
		}
	}
	return bOk;
}
