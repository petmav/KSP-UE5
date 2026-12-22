#pragma once

#include "CoreMinimal.h"
#include "MaterialDomain.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "RHIShaderPlatform.h"
#include "ShaderCompiler.h"

/** The compile errors of a material's base material on this platform ("" = it compiles; a failed one is drawn as the default material). */
inline FString CompileErrors(const UMaterialInterface* Material)
{
	const UMaterial* Base = Material ? Material->GetMaterial() : nullptr;
	if (!Base)
	{
		return TEXT("no material");
	}
	if (Base == UMaterial::GetDefaultMaterial(MD_Surface))
	{
		return TEXT("the engine's default material");
	}
	if (GShaderCompilingManager)
	{
		GShaderCompilingManager->FinishAllCompilation();
	}
	const FMaterialResource* Resource = Base->GetMaterialResource(GMaxRHIShaderPlatform);
	if (!Resource)
	{
		return TEXT("no material resource");
	}
#if WITH_EDITOR
	return FString::Join(Resource->GetCompileErrors(), TEXT("; "));
#else
	// a cooked build keeps no error texts: a material that failed has no shader map
	return Resource->GetGameThreadShaderMap() ? FString() : FString(TEXT("no shader map"));
#endif
}
