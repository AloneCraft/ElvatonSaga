#include "EvsClothTool.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "ClothingAsset.h"
#include "ClothingAssetFactoryInterface.h"
#include "ClothingSystemEditorInterfaceModule.h"
#include "ClothConfigBase.h"
#include "ClothLODData.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/PackageName.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "Rendering/SkeletalMeshModel.h"
#include "SkeletalMeshClothingSystemUtilities.h"
#include "UObject/SavePackage.h"

namespace
{
	/**
	 * 体に布が入り込まないように、背中と脚の表面のすぐ内側へ球を敷き詰めた物理アセットを作る。
	 * 太い腹や背中は骨に沿った筒では覆えないので、モデルの面から位置を取る。モデルの前は +Y、後ろは -Y。
	 */
	UPhysicsAsset* MakeBodyShapes(USkeletalMesh* Mesh, const FSkeletalMeshLODModel& Lod, int32 ClothSection, float Radius, float Spacing)
	{
		const FString Name = TEXT("PA_") + Mesh->GetName() + TEXT("_Cloth");
		const FString PackageName = FPackageName::GetLongPackagePath(Mesh->GetOutermost()->GetName()) / Name;
		UPackage* Package = CreatePackage(*PackageName);
		UPhysicsAsset* Asset = FindObject<UPhysicsAsset>(Package, *Name);
		if (!Asset)
		{
			Asset = NewObject<UPhysicsAsset>(Package, *Name, RF_Public | RF_Standalone);
			FAssetRegistryModule::AssetCreated(Asset);
		}
		Asset->SkeletalBodySetups.Reset();

		const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
		auto World = [&Skeleton](int32 Bone)
		{
			FTransform Result = Skeleton.GetRefBonePose()[Bone];
			for (int32 Parent = Skeleton.GetParentIndex(Bone); Parent != INDEX_NONE; Parent = Skeleton.GetParentIndex(Parent))
			{
				Result *= Skeleton.GetRefBonePose()[Parent];
			}
			return Result;
		};

		struct FCell
		{
			FVector Position = FVector::ZeroVector;
			FVector Normal = FVector::ZeroVector;
		};
		TMap<TTuple<int32, int32, int32>, FCell> Cells;	// 骨・横・高さのます目ごとに、いちばん後ろの面
		const TSet<FName> Bones = { TEXT("pelvis"), TEXT("spine"), TEXT("chest"), TEXT("thigh_l"), TEXT("thigh_r"), TEXT("shin_l"), TEXT("shin_r") };
		for (int32 Index = 0; Index < Lod.Sections.Num(); ++Index)
		{
			if (Index == ClothSection)
			{
				continue;
			}
			const FSkelMeshSection& Section = Lod.Sections[Index];
			for (const FSoftSkinVertex& Vertex : Section.SoftVertices)
			{
				int32 Heaviest = 0;
				for (int32 i = 1; i < MAX_TOTAL_INFLUENCES; ++i)
				{
					Heaviest = Vertex.InfluenceWeights[i] > Vertex.InfluenceWeights[Heaviest] ? i : Heaviest;
				}
				const int32 Bone = Section.BoneMap[Vertex.InfluenceBones[Heaviest]];
				const FVector Normal = FVector(FVector3f(Vertex.TangentZ)).GetSafeNormal();
				if (Normal.Y > 0.1 || !Bones.Contains(Skeleton.GetBoneName(Bone)))
				{
					continue;
				}
				const FVector Position(Vertex.Position);
				FCell& Cell = Cells.FindOrAdd(MakeTuple(Bone, FMath::FloorToInt32(Position.X / Spacing), FMath::FloorToInt32(Position.Z / Spacing)));
				if (Cell.Normal.IsZero() || Position.Y < Cell.Position.Y)
				{
					Cell.Position = Position;
				}
				Cell.Normal += Normal;
			}
		}
		TMap<int32, USkeletalBodySetup*> Setups;
		for (const TPair<TTuple<int32, int32, int32>, FCell>& Pair : Cells)
		{
			const int32 Bone = Pair.Key.Get<0>();
			USkeletalBodySetup*& Setup = Setups.FindOrAdd(Bone);
			if (!Setup)
			{
				Setup = NewObject<USkeletalBodySetup>(Asset, NAME_None, RF_Transactional);
				Setup->BoneName = Skeleton.GetBoneName(Bone);
				Asset->SkeletalBodySetups.Add(Setup);
			}
			FKSphereElem Sphere;
			Sphere.Center = World(Bone).InverseTransformPosition(Pair.Value.Position - Pair.Value.Normal.GetSafeNormal() * Radius);
			Sphere.Radius = Radius;
			Setup->AggGeom.SphereElems.Add(Sphere);
		}
		Asset->UpdateBodySetupIndexMap();
		Asset->UpdateBoundsBodiesArray();
		Asset->SetPreviewMesh(Mesh);
		Package->MarkPackageDirty();
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		UPackage::SavePackage(Package, Asset, *FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension()), Args);
		UE_LOG(LogTemp, Display, TEXT("布の当たり：骨 %d 本に球 %d 個"), Setups.Num(), Cells.Num());
		return Asset;
	}

	/** 布の設定（ChaosClothConfig など）の数値を、名前で書き換える。見つからない名前を返す。 */
	FString ApplySettings(UClothingAssetCommon& Cloth, const TMap<FName, float>& Settings)
	{
		FString Missing;
		for (const TPair<FName, float>& Setting : Settings)
		{
			bool bFound = false;
			for (const TPair<FName, TObjectPtr<UClothConfigBase>>& Config : Cloth.ClothConfigs)
			{
				FNumericProperty* Property = Config.Value ? FindFProperty<FNumericProperty>(Config.Value->GetClass(), Setting.Key) : nullptr;
				if (!Property)
				{
					continue;
				}
				void* Value = Property->ContainerPtrToValuePtr<void>(Config.Value);
				if (Property->IsFloatingPoint())
				{
					Property->SetFloatingPointPropertyValue(Value, Setting.Value);
				}
				else
				{
					Property->SetIntPropertyValue(Value, static_cast<int64>(Setting.Value));
				}
				bFound = true;
			}
			if (!bFound)
			{
				Missing += Setting.Key.ToString() + TEXT(" ");
			}
		}
		return Missing;
	}
}

FString UEvsClothTool::SetupCape(USkeletalMesh* Mesh, FName Slot, const FEvsCapeSettings& Settings)
{
	if (!Mesh || !Mesh->GetImportedModel() || Mesh->GetImportedModel()->LODModels.IsEmpty())
	{
		return TEXT("骨付きモデルがありません");
	}
	const FSkeletalMeshLODModel& Lod0 = Mesh->GetImportedModel()->LODModels[0];
	int32 Section = INDEX_NONE;
	for (int32 i = 0; i < Lod0.Sections.Num(); ++i)
	{
		const int32 Material = Lod0.Sections[i].MaterialIndex;
		if (Mesh->GetMaterials().IsValidIndex(Material) && Mesh->GetMaterials()[Material].MaterialSlotName == Slot)
		{
			Section = i;
		}
	}
	if (Section == INDEX_NONE)
	{
		return FString::Printf(TEXT("材質の名前 %s の部分がありません"), *Slot.ToString());
	}

	FScopedSkeletalMeshPostEditChange ScopedChange(Mesh);
	// 作り直しのときは、前の布を外してから付ける
	const TArray<TObjectPtr<UClothingAssetBase>> Old = Mesh->GetMeshClothingAssets();
	for (UClothingAssetBase* Cloth : Old)
	{
		if (Cloth)
		{
			Cloth->UnbindFromSkeletalMesh(Mesh, 0, Section);
		}
	}
	Mesh->GetMeshClothingAssets().Reset();

	FSkeletalMeshClothBuildParams Params;
	Params.AssetName = Slot.ToString();
	Params.LodIndex = 0;
	Params.SourceSection = Section;
	Params.bRemoveFromMesh = false;
	Params.PhysicsAsset = MakeBodyShapes(Mesh, Lod0, Section, Settings.BodyRadius, Settings.BodySpacing);

	FClothingSystemEditorInterfaceModule& Module = FModuleManager::LoadModuleChecked<FClothingSystemEditorInterfaceModule>("ClothingSystemEditorInterface");
	UClothingAssetCommon* Cloth = Cast<UClothingAssetCommon>(Module.GetClothingAssetFactory()->CreateFromSkeletalMesh(Mesh, Params));
	if (!Cloth || Cloth->LodData.IsEmpty())
	{
		return TEXT("布のデータを作れません");
	}
	Mesh->AddClothingAsset(Cloth);

	// 動ける距離を高さで決める。上の端（肩）は固定し、下へ行くほど大きくする
	FClothLODDataCommon& Lod = Cloth->LodData[0];
	const TArray<FVector3f>& Points = Lod.PhysicalMeshData.Vertices;
	float Top = -MAX_flt;
	for (const FVector3f& Point : Points)
	{
		Top = FMath::Max(Top, Point.Z);
	}
	TArray<float> Distances, Radii, Offsets;
	for (const FVector3f& Point : Points)
	{
		const float Free = FMath::Clamp((Top - Point.Z - Settings.FixedLength) * Settings.Slope, 0.f, Settings.MaxDistance);
		Distances.Add(Free);
		Radii.Add(Settings.BackstopRadius);
		Offsets.Add(FMath::Min(Settings.BackstopDistance, Free));
	}
	Lod.PointWeightMaps.Reset();
	auto AddMap = [&Lod](const TArray<float>& Values, EWeightMapTargetCommon Target)
	{
		FPointWeightMap& Map = Lod.PointWeightMaps.AddDefaulted_GetRef();
		Map.Initialize(FPointWeightMap(MakeArrayView(Values)), Target);
	};
	AddMap(Distances, EWeightMapTargetCommon::MaxDistance);
	if (Settings.BackstopRadius > 0.f)
	{
		AddMap(Radii, EWeightMapTargetCommon::BackstopRadius);
		AddMap(Offsets, EWeightMapTargetCommon::BackstopDistance);
	}
	const FString Missing = ApplySettings(*Cloth, Settings.Config);
	if (!Missing.IsEmpty())
	{
		return TEXT("布の設定に無い名前です: ") + Missing;
	}
	Cloth->ApplyParameterMasks(true);

	FString Message;
	if (!FSkeletalMeshClothingSystemUtilities::AssignClothingToSection(Mesh, Cloth, 0, Section, 0, &Message))
	{
		return TEXT("布を部分に割り当てられません: ") + Message;
	}
	Mesh->MarkPackageDirty();
	return FString();
}
