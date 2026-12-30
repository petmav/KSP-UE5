#include "KspCreateInteriorMaterialsCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

int32 UKspCreateInteriorMaterialsCommandlet::Main(const FString&)
{
	const TCHAR* Name = TEXT("M_KspInterior");
	UPackage* Package = CreatePackage(*(FString(TEXT("/Game/Ksp/Materials/")) + Name));
	Package->FullyLoad();
	UMaterial* Material = NewObject<UMaterial>(Package, FName(Name), RF_Public | RF_Standalone);
	Material->MaterialDomain = MD_UI;
	Material->BlendMode = BLEND_Translucent;

	// a scene capture's picture: colour, and the inverse of its opacity in the alpha channel
	UMaterialExpressionTextureSampleParameter2D* Picture = NewObject<UMaterialExpressionTextureSampleParameter2D>(Material);
	Picture->ParameterName = TEXT("Picture");
	Picture->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Game/Ksp/Materials/T_KspBlackLinear.T_KspBlackLinear"));
	Picture->SamplerType = SAMPLERTYPE_LinearColor;
	UMaterialExpressionOneMinus* Opacity = NewObject<UMaterialExpressionOneMinus>(Material);
	Opacity->Input.Connect(4, Picture);
	Material->GetExpressionCollection().AddExpression(Picture);
	Material->GetExpressionCollection().AddExpression(Opacity);
	Material->GetEditorOnlyData()->EmissiveColor.Connect(0, Picture);
	Material->GetEditorOnlyData()->Opacity.Connect(0, Opacity);
	Material->PostEditChange();

	Package->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(Material);
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	const bool bOk = UPackage::SavePackage(Package, Material, *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), Args);
	UE_LOG(LogTemp, Display, TEXT("KspCreateInteriorMaterials: %s %s"), Name, bOk ? TEXT("saved") : TEXT("failed"));
	return bOk ? 0 : 1;
}
