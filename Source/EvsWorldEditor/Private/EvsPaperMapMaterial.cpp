#include "EvsPaperMapMaterial.h"
#include "EvsPaperMapBake.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	// 重ねる式。色は見た目の値（sRGB）に戻して計算し、終わりに元へ戻す（見本を作った台本と同じ計算にするため）。
	// 順番：色抜け → 明るさ（しみ・縁の暗さ・紙の目） → 黄ばみ → しみとはげの色 → でこぼこの明暗 → 頂点の色。
	const TCHAR* EvsPaperMapCode = TEXT(
		"float3 c = lerp(1.055 * pow(max(Clean, 0.0031308), 1.0 / 2.4) - 0.055, Clean * 12.92, step(Clean, 0.0031308));\n"
		"float3 s = lerp(1.055 * pow(max(Stain.rgb, 0.0031308), 1.0 / 2.4) - 0.055, Stain.rgb * 12.92, step(Stain.rgb, 0.0031308));\n"
		"float3 v = lerp(1.055 * pow(max(Shade, 0.0031308), 1.0 / 2.4) - 0.055, Shade * 12.92, step(Shade, 0.0031308));\n"
		"float t = saturate((Age - 0.34) / 0.66);\n"
		"float gray = dot(c, float3(0.35, 0.5, 0.15));\n"
		"c = lerp(c, gray * float3(1.03, 0.95, 0.78), 0.2 * t);\n"
		"c *= lerp(float3(1, 1, 1), Relief.bbb * 1.1, float3(0.7 + 0.05 * t, 1.0, 1.35 - 0.35 * t));\n"
		"c *= 1.0 - float3(0.015, 0.035, 0.13) * Age;\n"
		"c = lerp(c, s, Stain.a);\n"
		"float2 n = Relief.rg * 2.0 - 1.0;\n"
		"float2 slope = n / sqrt(max(0.05, 1.0 - dot(n, n)));\n"
		"c *= max(0.0, 1.0 + ReliefStrength * dot(slope, LightDir.xy) / max(0.05, LightDir.z));\n"
		"c = saturate(c * v);\n"
		"return lerp(pow((c + 0.055) / 1.055, 2.4), c / 12.92, step(c, 0.04045));");

	UTexture2D* EvsPaperMapPlain(const TCHAR* AssetName, const FColor& Color, EvsPaperMapMaterial::ELayer Layer, FString& OutError)
	{
		const FString PackageName = EvsPaperMapBake::PackageFolder() / AssetName;
		if (FPackageName::DoesPackageExist(PackageName))
		{
			if (UTexture2D* Found = LoadObject<UTexture2D>(nullptr, *(PackageName + TEXT(".") + AssetName)))
			{
				return Found;
			}
			OutError = FString::Printf(TEXT("無地の素材を読めません: %s"), *PackageName);
			return nullptr;
		}
		UPackage* Package = CreatePackage(*PackageName);
		UTexture2D* Texture = Package ? NewObject<UTexture2D>(Package, AssetName, RF_Public | RF_Standalone) : nullptr;
		if (!Texture)
		{
			OutError = FString::Printf(TEXT("無地の素材を作れません: %s"), *PackageName);
			return nullptr;
		}
		TArray<FColor> Pixels;
		Pixels.Init(Color, 4 * 4);
		EvsPaperMapMaterial::SetUpTexture(*Texture, 4, 4, reinterpret_cast<const uint8*>(Pixels.GetData()), Layer, false);
		return EvsPaperMapMaterial::SaveAsset(*Texture, OutError) ? Texture : nullptr;
	}
}

FString EvsPaperMapMaterial::PackageName()
{
	return EvsPaperMapBake::PackageFolder() / TEXT("M_PaperMap");
}

void EvsPaperMapMaterial::SetUpTexture(UTexture2D& Texture, int32 Width, int32 Height, const uint8* Bgra, ELayer Layer, bool bCompress)
{
	const bool bRelief = Layer == ELayer::Relief;
	Texture.Source.Init(Width, Height, 1, 1, TSF_BGRA8, Bgra);
	Texture.SRGB = !bRelief;
	// BC7 は 1 画素 1 バイト。横縦が 4 の倍数なら、2 の累乗でなくても圧縮と縮小画像が使える。
	Texture.CompressionSettings = bCompress ? TC_BC7 : (bRelief ? TC_VectorDisplacementmap : TC_EditorIcon);
	Texture.LossyCompressionAmount = TLCA_None;		// 字と線を汚さない
	Texture.CompressionNoAlpha = Layer == ELayer::Clean;
	// 画面の部品用のまとまりは縮小画像を作らない決まりなので、ここで指定する。絵は、縮めても町名の濁点がつぶれないように、輪郭を立てる。
	Texture.MipGenSettings = Layer == ELayer::Clean ? TMGS_Sharpen4 : TMGS_SimpleAverage;
	Texture.LODGroup = TEXTUREGROUP_UI;
	Texture.Filter = TF_Trilinear;					// 同じ理由で、縮小画像の間もなめらかにする
	Texture.AddressX = TA_Clamp;
	Texture.AddressY = TA_Clamp;
	Texture.NeverStream = true;						// 画面の部品は、読み込みの細かさを自動で上げてもらえない
	Texture.PostEditChange();
}

UMaterial* EvsPaperMapMaterial::Build(UObject* Outer, FName Name, EObjectFlags Flags, UTexture2D* Plain, UTexture2D* PlainRelief)
{
	UMaterial* Material = Outer && Plain && PlainRelief ? NewObject<UMaterial>(Outer, Name, Flags) : nullptr;
	UMaterialEditorOnlyData* EditorData = Material ? Material->GetEditorOnlyData() : nullptr;
	if (!EditorData)
	{
		return nullptr;
	}
	Material->MaterialDomain = MD_UI;
	Material->BlendMode = BLEND_Translucent;
	// 部品は材質へ直接足す（材質の編集の道具は、画面なしの試験の中で使うと落ちた。DEC-117）。
	int32 Row = 0;
	auto Make = [Material, &Row](UMaterialExpression* Expression)
	{
		Expression->Material = Material;
		Expression->MaterialExpressionEditorX = -700;
		Expression->MaterialExpressionEditorY = 260 * Row++;
		Material->GetExpressionCollection().AddExpression(Expression);
		Expression->UpdateMaterialExpressionGuid(true, false);
		Expression->UpdateParameterGuid(true, false);
	};
	auto MakeTexture = [Material, &Make](const TCHAR* ParameterName, UTexture2D* Texture, EMaterialSamplerType SamplerType)
	{
		UMaterialExpressionTextureSampleParameter2D* Sample = NewObject<UMaterialExpressionTextureSampleParameter2D>(Material);
		Sample->ParameterName = ParameterName;
		Sample->Texture = Texture;
		Sample->SamplerType = SamplerType;
		Make(Sample);
		return Sample;
	};
	auto MakeScalar = [Material, &Make](const TCHAR* ParameterName, float Value)
	{
		UMaterialExpressionScalarParameter* Scalar = NewObject<UMaterialExpressionScalarParameter>(Material);
		Scalar->ParameterName = ParameterName;
		Scalar->DefaultValue = Value;
		Make(Scalar);
		return Scalar;
	};
	UMaterialExpressionTextureSampleParameter2D* Clean = MakeTexture(TEXT("Clean"), Plain, SAMPLERTYPE_Color);
	// 1 倍で見るとき、少し大きい縮小画像を使う（町名の字のため）。
	Clean->MipValueMode = TMVM_MipBias;
	Clean->MipValue.Connect(0, MakeScalar(TEXT("MipBias"), -0.7f));
	UMaterialExpressionTextureSampleParameter2D* Stain = MakeTexture(TEXT("Stain"), Plain, SAMPLERTYPE_Color);
	UMaterialExpressionTextureSampleParameter2D* Relief = MakeTexture(TEXT("Relief"), PlainRelief, SAMPLERTYPE_LinearColor);
	UMaterialExpressionScalarParameter* Strength = MakeScalar(TEXT("ReliefStrength"), 1.f);
	UMaterialExpressionScalarParameter* Age = MakeScalar(TEXT("Age"), 1.f);
	UMaterialExpressionVectorParameter* Light = NewObject<UMaterialExpressionVectorParameter>(Material);
	Light->ParameterName = TEXT("LightDir");
	Light->DefaultValue = EvsPaperMapBake::DefaultLightDir();
	Make(Light);
	UMaterialExpressionVertexColor* Vertex = NewObject<UMaterialExpressionVertexColor>(Material);
	Make(Vertex);

	UMaterialExpressionCustom* Paper = NewObject<UMaterialExpressionCustom>(Material);
	Paper->Description = TEXT("PaperMap");
	Paper->Code = EvsPaperMapCode;
	Paper->OutputType = CMOT_Float3;
	Paper->Inputs.Reset();
	auto Connect = [Paper](const TCHAR* InputName, UMaterialExpression* From, int32 Output)
	{
		FCustomInput& In = Paper->Inputs.AddDefaulted_GetRef();
		In.InputName = InputName;
		In.Input.Connect(Output, From);
	};
	Connect(TEXT("Clean"), Clean, 0);	// 0 は RGB、5 は RGBA
	Connect(TEXT("Stain"), Stain, 5);
	Connect(TEXT("Relief"), Relief, 5);
	Connect(TEXT("ReliefStrength"), Strength, 0);
	Connect(TEXT("LightDir"), Light, 0);
	Connect(TEXT("Age"), Age, 0);
	Connect(TEXT("Shade"), Vertex, 0);
	Make(Paper);
	Paper->MaterialExpressionEditorX = -300;

	UMaterialExpressionMultiply* Opacity = NewObject<UMaterialExpressionMultiply>(Material);
	Opacity->A.Connect(4, Relief);	// 4 は A
	Opacity->B.Connect(4, Vertex);
	Make(Opacity);
	Opacity->MaterialExpressionEditorX = -300;

	EditorData->EmissiveColor.Connect(0, Paper);
	EditorData->Opacity.Connect(0, Opacity);
	Material->PreEditChange(nullptr);
	Material->PostEditChange();
	return Material;
}

bool EvsPaperMapMaterial::SaveAsset(UObject& Asset, FString& OutError)
{
	UPackage* Package = Asset.GetOutermost();
	Package->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(&Asset);
	const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	SaveArgs.SaveFlags = SAVE_NoError;
	if (!UPackage::SavePackage(Package, &Asset, *Filename, SaveArgs))
	{
		OutError = FString::Printf(TEXT("アセットを保存できません: %s"), *Filename);
		return false;
	}
	return true;
}

bool EvsPaperMapMaterial::EnsureSaved(FString& OutError)
{
	if (FPackageName::DoesPackageExist(PackageName()))
	{
		return true;
	}
	// 無地：Clean は白、Stain は濃さ 0。Relief は平らで明るさ 1（1/1.1）、紙は全部ある。
	UTexture2D* Plain = EvsPaperMapPlain(TEXT("T_PaperMap_Plain"), FColor(255, 255, 255, 0), ELayer::Stain, OutError);
	UTexture2D* PlainRelief = Plain ? EvsPaperMapPlain(TEXT("T_PaperMap_Plain_Relief"), FColor(128, 128, 232, 255), ELayer::Relief, OutError) : nullptr;
	if (!PlainRelief)
	{
		return false;
	}
	UMaterial* Material = Build(CreatePackage(*PackageName()), TEXT("M_PaperMap"), RF_Public | RF_Standalone, Plain, PlainRelief);
	if (!Material)
	{
		OutError = FString::Printf(TEXT("材質を作れません: %s"), *PackageName());
		return false;
	}
	return SaveAsset(*Material, OutError);
}
