#include "EvsPcgVegetation.h"
#include "Components/BoxComponent.h"
#include "Containers/Ticker.h"
#include "Async/TaskGraphInterfaces.h"
#include "Data/PCGBasePointData.h"
#include "Data/PCGSpatialData.h"
#include "Elements/PCGCreatePointsGrid.h"
#include "Elements/PCGTransformPoints.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EvsRng.h"
#include "GameFramework/Actor.h"
#include "Helpers/PCGHelpers.h"
#include "PCGComponent.h"
#include "PCGWorldActor.h"
#include "EngineUtils.h"
#include "PCGContext.h"
#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "Subsystems/PCGSubsystem.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EvsPcgVegetation)

namespace
{
	const TCHAR* const EvsPcgKindTagPrefix = TEXT("EvsKind_");
}

FPCGElementPtr UEvsPcgVegFilterSettings::CreateElement() const
{
	return MakeShared<FEvsPcgVegFilterElement>();
}

bool FEvsPcgVegFilterElement::ExecuteInternal(FPCGContext* Context) const
{
	const UEvsPcgVegFilterSettings* Settings = Context->GetInputSettings<UEvsPcgVegFilterSettings>();
	check(Settings);
	TArray<FPCGTaggedData>& Outputs = Context->OutputData.TaggedData;
	if (!Settings->Rules.IsValid())
	{
		PCGE_LOG(Error, GraphAndLog, INVTEXT("世界の決まりが渡されていません"));
		return true;
	}
	const EvsVegetation::FRules& Rules = *Settings->Rules;
	const int ContextSeed = Context->GetSeed();
	for (const FPCGTaggedData& Input : Context->InputData.GetInputsByPin(PCGPinConstants::DefaultInputLabel))
	{
		const UPCGSpatialData* Spatial = Cast<UPCGSpatialData>(Input.Data);
		const UPCGBasePointData* InData = Spatial ? Spatial->ToBasePointData(Context) : nullptr;
		if (!InData)
		{
			continue;
		}
		UPCGBasePointData* OutData = FPCGContext::NewPointData_AnyThread(Context);
		FPCGInitializeFromDataParams Params(InData);
		Params.bInheritSpatialData = false;
		OutData->InitializeFromDataWithParams(Params);
		OutData->SetNumPoints(InData->GetNumPoints(), /*bInitializeValues=*/false);
		OutData->AllocateProperties(InData->GetAllocatedProperties() | EPCGPointNativeProperties::Transform);
		OutData->CopyUnallocatedPropertiesFrom(InData);
		int32 Written = 0;
		{
			const FConstPCGPointValueRanges Read(InData);
			FPCGPointValueRanges Write(OutData, /*bAllocate=*/false);
			for (int32 Index = 0; Index < InData->GetNumPoints(); ++Index)
			{
				const FTransform& T = Read.TransformRange[Index];
				const FVector2D PosM(T.GetLocation().X * 0.01, T.GetLocation().Y * 0.01);
				if (PosM.X < Settings->TileMinM.X || PosM.X >= Settings->TileMaxM.X || PosM.Y < Settings->TileMinM.Y || PosM.Y >= Settings->TileMaxM.Y
					|| FMath::Abs(PosM.X) > Rules.WorldHalfM() || FMath::Abs(PosM.Y) > Rules.WorldHalfM())
				{
					continue;	// 隣のタイルと世界の外の点は、ここでは残さない
				}
				// 割合の抽選（点の種と部品の種から。PCG の乱数の決まり）を、重い判定より先にする。
				FRandomStream Stream(PCGHelpers::ComputeSeed(ContextSeed, Read.SeedRange[Index]));
				if (Stream.FRand() >= Rules.KeepProbability(PosM, Settings->Kind) || !Rules.BlockReason(PosM).IsEmpty())
				{
					continue;
				}
				Write.SetFromValueRanges(Written, Read, Index);
				FTransform Placed = T;
				Placed.SetLocation(FVector(T.GetLocation().X, T.GetLocation().Y, Rules.HeightM(PosM) * 100.0));
				Write.TransformRange[Written] = Placed;
				++Written;
			}
		}
		OutData->SetNumPoints(Written);
		FPCGTaggedData& Output = Outputs.Add_GetRef(Input);
		Output.Data = OutData;
		Output.Tags.Add(FString::Printf(TEXT("%s%d"), EvsPcgKindTagPrefix, Settings->Kind));
	}
	return true;
}

int32 EvsPcgVegetation::TileSeed(int64 WorldSeed, FIntPoint Tile)
{
	const uint64 H = EvsRng::Hash(static_cast<uint64>(WorldSeed), EvsRng::HashString(TEXT("pcg_vegetation")),
		static_cast<uint64>(static_cast<uint32>(Tile.X)), static_cast<uint64>(static_cast<uint32>(Tile.Y)));
	return static_cast<int32>(H & 0x7fffffff);
}

namespace
{
	// 1 タイル分の組み立て（グラフ）。種類ごとに 格子 → ずらす → 外す、の 3 つをつなぎ、出口へ出す。
	UPCGGraph* BuildTileGraph(const TSharedRef<const EvsVegetation::FRules>& Rules, FIntPoint Tile)
	{
		UPCGGraph* Graph = NewObject<UPCGGraph>(GetTransientPackage());
		UPCGNode* OutputNode = Graph->GetOutputNode();
		const FName OutputPin = OutputNode->GetInputPins().Num() > 0 ? OutputNode->GetInputPins()[0]->Properties.Label : PCGPinConstants::DefaultOutputLabel;
		const double TileM = EvsVegetation::TileM;
		const FVector2D TileMin(Tile.X * TileM, Tile.Y * TileM);
		for (uint8 Kind = 0; Kind < EvsVegetation::KindCount; ++Kind)
		{
			const EvsVegetation::FKindRule& Rule = EvsVegetation::KindRule(Kind);
			if (Rule.InsideProbability <= 0.0 && Rule.OutsideProbability <= 0.0 && Kind != EvsVegetation::KindTree)
			{
				continue;
			}
			const double CellCm = Rule.CellM * 100.0;
			UPCGCreatePointsGridSettings* Grid = nullptr;
			UPCGNode* GridNode = Graph->AddNodeOfType(Grid);
			// タイルより 1 間隔広く並べ、タイルの外の点は後で外す（タイルの縁まで同じ濃さにする）。
			const double ExtentCm = (TileM * 0.5 + Rule.CellM) * 100.0;
			Grid->GridExtents = FVector(ExtentCm, ExtentCm, 0.0);
			Grid->CellSize = FVector(CellCm, CellCm, 100.0);
			Grid->CoordinateSpace = EPCGCoordinateSpace::LocalComponent;
			Grid->Seed = 1000 + Kind;

			UPCGTransformPointsSettings* Jitter = nullptr;
			UPCGNode* JitterNode = Graph->AddNodeOfType(Jitter);
			Jitter->OffsetMin = FVector(-CellCm * 0.5, -CellCm * 0.5, 0.0);
			Jitter->OffsetMax = FVector(CellCm * 0.5, CellCm * 0.5, 0.0);
			Jitter->RotationMin = FRotator(0.0, 0.0, 0.0);
			Jitter->RotationMax = FRotator(0.0, 360.0, 0.0);
			Jitter->ScaleMin = FVector(Rule.ScaleMin);
			Jitter->ScaleMax = FVector(Rule.ScaleMax);
			Jitter->bUniformScale = true;
			Jitter->bRecomputeSeed = true;	// ずらした後の位置から点の種を決め直す（外す部品の抽選が、ずらし方と独立になる）
			Jitter->Seed = 2000 + Kind;

			UEvsPcgVegFilterSettings* Filter = nullptr;
			UPCGNode* FilterNode = Graph->AddNodeOfType(Filter);
			Filter->Kind = Kind;
			Filter->TileMinM = TileMin;
			Filter->TileMaxM = TileMin + FVector2D(TileM, TileM);
			Filter->Rules = Rules;
			Filter->Seed = 3000 + Kind;

			Graph->AddEdge(GridNode, PCGPinConstants::DefaultOutputLabel, JitterNode, PCGPinConstants::DefaultInputLabel);
			Graph->AddEdge(JitterNode, PCGPinConstants::DefaultOutputLabel, FilterNode, PCGPinConstants::DefaultInputLabel);
			Graph->AddEdge(FilterNode, PCGPinConstants::DefaultOutputLabel, OutputNode, OutputPin);
		}
		return Graph;
	}
}

bool EvsPcgVegetation::GenerateTile(UWorld* World, const TSharedRef<const EvsVegetation::FRules>& Rules, int64 WorldSeed, FIntPoint Tile,
	TArray<FEvsVegInstance>& Out, FString& OutError)
{
	UPCGSubsystem* Subsystem = World ? UPCGSubsystem::GetInstance(World) : nullptr;
	if (!Subsystem)
	{
		OutError = TEXT("PCG の仕組み（PCG プラグイン）がこのワールドにありません");
		return false;
	}
	TStrongObjectPtr<UPCGGraph> Graph(BuildTileGraph(Rules, Tile));
	const double TileM = EvsVegetation::TileM;
	const FVector CenterCm((Tile.X + 0.5) * TileM * 100.0, (Tile.Y + 0.5) * TileM * 100.0, 0.0);
	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags = RF_Transient;
	Spawn.bHideFromSceneOutliner = true;
	AActor* Host = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(CenterCm), Spawn);
	if (!Host)
	{
		OutError = TEXT("PCG を動かす置き場を作れません");
		return false;
	}
	// PCG は置き場の部品の大きさを範囲として使う（範囲が無いと動かない）。タイルより少し大きい箱（当たりなし）を置く。
	UBoxComponent* Root = NewObject<UBoxComponent>(Host, TEXT("Bounds"), RF_Transient);
	Root->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Root->SetBoxExtent(FVector((TileM * 0.5 + 16.0) * 100.0, (TileM * 0.5 + 16.0) * 100.0, 100000.0));
	Host->SetRootComponent(Root);
	Root->RegisterComponent();
	Host->SetActorLocation(CenterCm);
	UPCGComponent* Component = NewObject<UPCGComponent>(Host, TEXT("EvsVegetationPCG"), RF_Transient);
	Component->RegisterComponent();
	Host->AddInstanceComponent(Component);
	Component->Seed = TileSeed(WorldSeed, Tile);
	Component->SetGraph(Graph.Get());

	bool bOk = Component->GenerateLocalGetTaskId(/*bForce=*/true) != InvalidPCGTaskId;
	if (!bOk)
	{
		OutError = TEXT("PCG の生成を始められません");
	}
	// 生成は PCG の仕組みが時間を区切って進め、一部は別のスレッドで動くので、終わるまで回す（上限 120 秒）。
	const double StartSeconds = FPlatformTime::Seconds();
	int32 Steps = 0;
	while (bOk && Component->IsGenerating())
	{
		if (FPlatformTime::Seconds() - StartSeconds > 120.0)
		{
			bOk = false;
			OutError = FString::Printf(TEXT("タイル (%d, %d) の PCG の生成が 120 秒で終わりません（%d 回まわした）"), Tile.X, Tile.Y, Steps);
			break;
		}
		Subsystem->Tick(1.f / 30.f);
		FTSTicker::GetCoreTicker().Tick(1.f / 30.f);
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		FPlatformProcess::Sleep(0.0f);	// 別のスレッドの作業へ譲る
		++Steps;
	}
	UE_LOG(LogTemp, Display, TEXT("PCG の植生：タイル (%d, %d) を %d 回・%.2f 秒で作った"), Tile.X, Tile.Y, Steps, FPlatformTime::Seconds() - StartSeconds);
	TArray<FEvsVegInstance> Local;
	if (bOk)
	{
		for (const FPCGTaggedData& Data : Component->GetGeneratedGraphOutput().TaggedData)
		{
			int32 Kind = INDEX_NONE;
			for (const FString& Tag : Data.Tags)
			{
				if (Tag.StartsWith(EvsPcgKindTagPrefix))
				{
					Kind = FCString::Atoi(*Tag.RightChop(FCString::Strlen(EvsPcgKindTagPrefix)));
				}
			}
			const UPCGBasePointData* Points = Cast<UPCGBasePointData>(Data.Data);
			if (Kind == INDEX_NONE || !Points)
			{
				continue;
			}
			const FConstPCGPointValueRanges Read(Points);
			for (int32 Index = 0; Index < Points->GetNumPoints(); ++Index)
			{
				const FTransform& T = Read.TransformRange[Index];
				FEvsVegInstance Instance;
				Instance.PosM = FVector2D(T.GetLocation().X * 0.01, T.GetLocation().Y * 0.01);
				Instance.YawDeg = FMath::Fmod(T.Rotator().Yaw + 360.0, 360.0);
				Instance.Scale = T.GetScale3D().X;
				Instance.Kind = static_cast<uint8>(Kind);
				Local.Add(Instance);
			}
		}
	}
	Component->CleanupLocalImmediate(/*bRemoveComponents=*/true);
	Host->Destroy();
	// PCG は動かすとレベルへ自分用の部品（APCGWorldActor）を足す。PCG はエディターでだけ使う（DEC-288）ので、
	// 残すと遊ぶ版の焼き（クック）が「その部品の仕組みが無い」で止まる。植生は結果を自前の部品に写すので、ここで消す。
	RemovePcgWorldActors(World);
	if (!bOk)
	{
		return false;
	}
	Local.Sort([](const FEvsVegInstance& A, const FEvsVegInstance& B)
	{
		if (A.Kind != B.Kind) { return A.Kind < B.Kind; }
		if (A.PosM.X != B.PosM.X) { return A.PosM.X < B.PosM.X; }
		return A.PosM.Y < B.PosM.Y;
	});
	Out.Append(Local);
	return true;
}

bool EvsPcgVegetation::GenerateWorld(UWorld* World, const TSharedRef<const EvsVegetation::FRules>& Rules, int64 WorldSeed, FEvsVegetation& Out, FString& OutError)
{
	Out = FEvsVegetation();
	const int32 TileMin = FMath::FloorToInt32(-Rules->WorldHalfM() / EvsVegetation::TileM);
	const int32 TileMax = FMath::FloorToInt32(Rules->WorldHalfM() / EvsVegetation::TileM);
	for (int32 TX = TileMin; TX <= TileMax; ++TX)
	{
		for (int32 TY = TileMin; TY <= TileMax; ++TY)
		{
			TArray<FEvsVegInstance> List;
			if (!GenerateTile(World, Rules, WorldSeed, FIntPoint(TX, TY), List, OutError))
			{
				return false;
			}
			for (const FEvsVegInstance& V : List)
			{
				Out.TreeCount += V.Kind == EvsVegetation::KindTree ? 1 : 0;
				Out.ShrubCount += V.Kind == EvsVegetation::KindShrub ? 1 : 0;
				Out.PropCount += V.Kind > EvsVegetation::KindShrub ? 1 : 0;
			}
			if (List.Num() > 0)
			{
				Out.Tiles.Add(FIntPoint(TX, TY), MoveTemp(List));
			}
		}
	}
	return true;
}

namespace
{
	// 種類ごとの素材（MAE Beech Forest の中の名前）。
	struct FEvsVegMeshSet
	{
		const TCHAR* Folder;
		TArray<const TCHAR*> Names;
	};
	const FEvsVegMeshSet& EvsVegMeshes(uint8 Kind)
	{
		static const FEvsVegMeshSet Sets[EvsVegetation::KindCount] = {
			{ TEXT("Trees"), { TEXT("SM_Beech_Tree_a"), TEXT("SM_Beech_Tree_b"), TEXT("SM_Beech_Tree_c"), TEXT("SM_Beech_Tree_d"),
				TEXT("SM_Beech_Tree_e"), TEXT("SM_Beech_Tree_f"), TEXT("SM_Beech_Tree_g"), TEXT("SM_Beech_Tree_h") } },
			{ TEXT("Trees"), { TEXT("SM_Beech_Tree_sapling_a"), TEXT("SM_Beech_Tree_sapling_b"), TEXT("SM_BeechTree_Seedling_group") } },
			{ TEXT("Rocks"), { TEXT("SM_Mossy_Rock_a"), TEXT("SM_Mossy_Rock_b"), TEXT("SM_Mossy_Rock_c"), TEXT("SM_Mossy_Rock_d"),
				TEXT("SM_Mossy_Rock_e"), TEXT("SM_Mossy_Rock_f"), TEXT("SM_Mossy_Rock_g") } },
			{ TEXT("Logs"), { TEXT("SM_Dead_BeechTree_a") } },
			{ TEXT("Groundplants"), { TEXT("SM_Butterbur_a"), TEXT("SM_Butterbur_b"), TEXT("SM_Coltsfoot_a"), TEXT("SM_Coltsfoot_b"),
				TEXT("SM_Green_Hellebore_a"), TEXT("SM_Green_Hellebore_b"), TEXT("SM_Male_Fern_a"), TEXT("SM_Male_Fern_b") } },
		};
		return Sets[FMath::Clamp<int32>(Kind, 0, EvsVegetation::KindCount - 1)];
	}

	UStaticMesh* EvsVegLoadMesh(const FEvsVegMeshSet& Set, int32 Index)
	{
		// -EvsVegNoAssetPack：手元に素材があっても使わず、基本の形で作る（素材を git に記録しないうちは、
		// コミットするレベルが手元にしか無い素材を指さないようにするため。DEC-288 の答え待ちのあいだの切り替え）。
		static const bool bNoAssetPack = FParse::Param(FCommandLine::Get(), TEXT("EvsVegNoAssetPack"));
		if (bNoAssetPack)
		{
			return nullptr;
		}
		const TCHAR* Name = Set.Names[Index];
		return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/MAEBeechForest/Meshes/%s/%s.%s"), Set.Folder, Name, Name), nullptr, LOAD_Quiet | LOAD_NoWarn);
	}
}

bool EvsPcgVegetation::HasAssetPack()
{
	return EvsVegLoadMesh(EvsVegMeshes(EvsVegetation::KindTree), 0) != nullptr;
}

TArray<AEvsGeneratedActor::FVegLayer> EvsPcgVegetation::MakeLayers(const TArray<FEvsVegInstance>& Instances, TFunctionRef<double(const FVector2D&)> HeightM)
{
	TArray<AEvsGeneratedActor::FVegLayer> Layers;
	TMap<FString, int32> LayerOf;	// 層の名前 → 番号
	UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	for (const FEvsVegInstance& V : Instances)
	{
		const FEvsVegMeshSet& Set = EvsVegMeshes(V.Kind);
		// 素材は位置から決まる数で選ぶ（同じ位置なら毎回同じ素材）。
		const uint64 H = EvsRng::Hash(EvsRng::HashString(TEXT("veg_mesh")), static_cast<uint64>(FMath::RoundToInt64(V.PosM.X * 100.0)),
			static_cast<uint64>(FMath::RoundToInt64(V.PosM.Y * 100.0)), static_cast<uint64>(V.Kind));
		const int32 Variant = static_cast<int32>(H % static_cast<uint64>(Set.Names.Num()));
		UStaticMesh* Mesh = EvsVegLoadMesh(Set, Variant);
		const bool bFallback = Mesh == nullptr;
		const double Z = HeightM(V.PosM) * 100.0;
		const FRotator Rot(0.0, V.YawDeg, 0.0);
		FTransform Transform;
		if (!bFallback)
		{
			Transform = FTransform(Rot, FVector(V.PosM.X * 100.0, V.PosM.Y * 100.0, Z), FVector(V.Scale));
		}
		else if (V.Kind == EvsVegetation::KindTree)
		{
			Mesh = Cone;	// 高さ 8m・幅 4m の円錐（基本形は 1m の大きさで、中心が原点）
			Transform = FTransform(Rot, FVector(V.PosM.X * 100.0, V.PosM.Y * 100.0, Z + 400.0 * V.Scale), FVector(4.0 * V.Scale, 4.0 * V.Scale, 8.0 * V.Scale));
		}
		else
		{
			Mesh = Sphere;	// 直径 1.2m（岩・倒木は 1.5m）の球の下半分を地面に埋める
			const double D = (V.Kind == EvsVegetation::KindRock || V.Kind == EvsVegetation::KindLog) ? 1.5 : 1.2;
			Transform = FTransform(Rot, FVector(V.PosM.X * 100.0, V.PosM.Y * 100.0, Z), FVector(D * V.Scale));
		}
		if (!Mesh)
		{
			continue;
		}
		const FString Name = FString::Printf(TEXT("Veg_%d_%s"), V.Kind, *Mesh->GetName());
		int32* Found = LayerOf.Find(Name);
		if (!Found)
		{
			AEvsGeneratedActor::FVegLayer Layer;
			Layer.Name = FName(*Name);
			Layer.Mesh = Mesh;
			Layer.bCollision = V.Kind == EvsVegetation::KindTree || V.Kind == EvsVegetation::KindRock || V.Kind == EvsVegetation::KindLog;
			Layer.bTint = bFallback;
			Layer.Color = V.Kind == EvsVegetation::KindTree ? FLinearColor(0.10f, 0.30f, 0.10f)
				: (V.Kind == EvsVegetation::KindRock ? FLinearColor(0.40f, 0.40f, 0.38f)
				: (V.Kind == EvsVegetation::KindLog ? FLinearColor(0.35f, 0.25f, 0.15f) : FLinearColor(0.20f, 0.40f, 0.12f)));
			Found = &LayerOf.Add(Name, Layers.Add(Layer));
		}
		Layers[*Found].Instances.Add(Transform);
	}
	return Layers;
}

int32 EvsPcgVegetation::RemovePcgWorldActors(UWorld* World)
{
	int32 Removed = 0;
	if (!World)
	{
		return 0;
	}
	TArray<APCGWorldActor*> Found;
	for (TActorIterator<APCGWorldActor> It(World); It; ++It)
	{
		Found.Add(*It);
	}
	for (APCGWorldActor* Actor : Found)
	{
		World->DestroyActor(Actor);
		++Removed;
	}
	return Removed;
}
