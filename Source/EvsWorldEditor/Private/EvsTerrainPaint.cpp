#include "EvsTerrainPaint.h"
#include "Engine/Texture2D.h"
#include "Landscape.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant2Vector.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "UObject/UObjectGlobals.h"

// 仮の色付け。正式な地表の材質ではない（EvsTerrainPaint.h）。
namespace
{
	const TCHAR* PaintMaterialName = TEXT("EVS_TerrainPaint_Temp");
}

FColor EvsTerrainPaint::ClassColor(EEvsTerrainClass Class)
{
	switch (Class)
	{
	case EEvsTerrainClass::Sea: return FColor(15, 60, 150);
	case EEvsTerrainClass::Lake: return FColor(25, 30, 95);
	case EEvsTerrainClass::Plain: return FColor(120, 200, 90);
	case EEvsTerrainClass::Forest: return FColor(30, 100, 40);
	case EEvsTerrainClass::Mountain: return FColor(130, 130, 130);
	case EEvsTerrainClass::HighMountain: return FColor(125, 85, 55);
	case EEvsTerrainClass::Sand: return FColor(200, 170, 90);
	case EEvsTerrainClass::Road: return FColor(190, 160, 120);
	case EEvsTerrainClass::Unknown:
	case EEvsTerrainClass::Label:
	default: return FColor(0, 0, 0);
	}
}

UTexture2D* EvsTerrainPaint::CreateClassTexture(const FEvsTerrainMask& Mask)
{
	if (Mask.Width <= 0 || Mask.Height <= 0 || Mask.Classes.Num() != Mask.Width * Mask.Height)
	{
		return nullptr;
	}
	UTexture2D* Texture = UTexture2D::CreateTransient(Mask.Width, Mask.Height, PF_B8G8R8A8, TEXT("EVS_TerrainClassColors"));
	if (!Texture || !Texture->GetPlatformData() || Texture->GetPlatformData()->Mips.Num() == 0)
	{
		return nullptr;
	}
	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Dest = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	for (int32 Index = 0; Index < Mask.Classes.Num(); ++Index)
	{
		const FColor Color = ClassColor(static_cast<EEvsTerrainClass>(FMath::Min<uint8>(Mask.Classes[Index], static_cast<uint8>(EEvsTerrainClass::Count) - 1)));
		Dest[Index * 4 + 0] = Color.B;
		Dest[Index * 4 + 1] = Color.G;
		Dest[Index * 4 + 2] = Color.R;
		Dest[Index * 4 + 3] = 255;
	}
	Mip.BulkData.Unlock();
	Texture->SRGB = true;
	Texture->Filter = TF_Nearest;	// 分類の境目をはっきり見せる
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;
	Texture->NeverStream = true;
	Texture->UpdateResource();
	return Texture;
}

UMaterial* EvsTerrainPaint::CreateMaterial(UTexture2D* ClassTexture, double WorldSizeM)
{
	if (!ClassTexture || WorldSizeM <= 0.0)
	{
		return nullptr;
	}
	UMaterial* Material = NewObject<UMaterial>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), FName(PaintMaterialName)), RF_Transient);
	if (!Material)
	{
		return nullptr;
	}
	// 材質の編集の道具（UMaterialEditingLibrary）は、画面なしの試験の中で使うと落ちた（DEC-117）。
	// 部品は材質へ直接足し、色と粗さは材質のデータへ直接つなぐ。
	auto Make = [Material](UClass* Class) -> UMaterialExpression*
	{
		UMaterialExpression* Expression = NewObject<UMaterialExpression>(Material, Class, NAME_None, RF_Transient);
		Expression->Material = Material;
		Material->GetExpressionCollection().AddExpression(Expression);
		return Expression;
	};

	// 世界の位置［cm］ → UV：U = Y / 世界の幅 + 0.5（東が右）、V = 0.5 - X / 世界の幅（北が上）。
	UMaterialExpressionWorldPosition* Position = Cast<UMaterialExpressionWorldPosition>(Make(UMaterialExpressionWorldPosition::StaticClass()));
	UMaterialExpressionComponentMask* MaskX = Cast<UMaterialExpressionComponentMask>(Make(UMaterialExpressionComponentMask::StaticClass()));
	UMaterialExpressionComponentMask* MaskY = Cast<UMaterialExpressionComponentMask>(Make(UMaterialExpressionComponentMask::StaticClass()));
	UMaterialExpressionAppendVector* Append = Cast<UMaterialExpressionAppendVector>(Make(UMaterialExpressionAppendVector::StaticClass()));
	UMaterialExpressionConstant2Vector* Scale = Cast<UMaterialExpressionConstant2Vector>(Make(UMaterialExpressionConstant2Vector::StaticClass()));
	UMaterialExpressionMultiply* Multiply = Cast<UMaterialExpressionMultiply>(Make(UMaterialExpressionMultiply::StaticClass()));
	UMaterialExpressionConstant2Vector* Offset = Cast<UMaterialExpressionConstant2Vector>(Make(UMaterialExpressionConstant2Vector::StaticClass()));
	UMaterialExpressionAdd* Add = Cast<UMaterialExpressionAdd>(Make(UMaterialExpressionAdd::StaticClass()));
	UMaterialExpressionTextureSample* Sample = Cast<UMaterialExpressionTextureSample>(Make(UMaterialExpressionTextureSample::StaticClass()));
	UMaterialExpressionConstant* Roughness = Cast<UMaterialExpressionConstant>(Make(UMaterialExpressionConstant::StaticClass()));
	if (!Position || !MaskX || !MaskY || !Append || !Scale || !Multiply || !Offset || !Add || !Sample || !Roughness)
	{
		return nullptr;
	}
	// 位置の X（北）だけ・Y（東）だけを取り出す。
	MaskX->Input.Connect(0, Position);
	MaskX->R = true;
	MaskX->G = false;
	MaskX->B = false;
	MaskX->A = false;
	MaskY->Input.Connect(0, Position);
	MaskY->R = false;
	MaskY->G = true;
	MaskY->B = false;
	MaskY->A = false;
	// (Y, X) の順に並べ、(1/幅, -1/幅) を掛けて (0.5, 0.5) を足す。
	Append->A.Connect(0, MaskY);
	Append->B.Connect(0, MaskX);
	const float InvWidthCm = static_cast<float>(1.0 / (WorldSizeM * 100.0));
	Scale->R = InvWidthCm;
	Scale->G = -InvWidthCm;
	Multiply->A.Connect(0, Append);
	Multiply->B.Connect(0, Scale);
	Offset->R = 0.5f;
	Offset->G = 0.5f;
	Add->A.Connect(0, Multiply);
	Add->B.Connect(0, Offset);
	Sample->Texture = ClassTexture;
	Sample->SamplerType = SAMPLERTYPE_Color;
	Sample->Coordinates.Connect(0, Add);
	Roughness->R = 0.9f;
	UMaterialEditorOnlyData* EditorData = Material->GetEditorOnlyData();
	if (!EditorData)
	{
		return nullptr;
	}
	EditorData->BaseColor.Connect(0, Sample);	// 出力 0 は RGB
	EditorData->Roughness.Connect(0, Roughness);
	Material->PreEditChange(nullptr);
	Material->PostEditChange();
	return Material;
}

void EvsTerrainPaint::ApplyToLandscape(ALandscape* Landscape, const FEvsTerrainMask* Mask, double WorldSizeM)
{
	if (!Landscape)
	{
		return;
	}
	if (!Mask || Mask->Width <= 0)
	{
		// 前に付けた仮の材質だけを外す。利用者が付けた材質は触らない。
		if (Landscape->LandscapeMaterial && Landscape->LandscapeMaterial->GetFName().ToString().StartsWith(PaintMaterialName))
		{
			Landscape->LandscapeMaterial = nullptr;
			Landscape->UpdateAllComponentMaterialInstances();
		}
		return;
	}
	UMaterial* Material = CreateMaterial(CreateClassTexture(*Mask), WorldSizeM);
	if (!Material)
	{
		return;
	}
	Landscape->LandscapeMaterial = Material;
	Landscape->UpdateAllComponentMaterialInstances();
}
