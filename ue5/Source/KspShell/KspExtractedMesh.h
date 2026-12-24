#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class UStaticMesh;
struct FKspSceneryMesh;

/** What the readers of ue5/GameAssets share. */
namespace KspExtracted
{
	/** Null when the file is not there or is not JSON. */
	TSharedPtr<FJsonObject> ReadJson(const FString& Path);
	/**
	 * A mesh of the extraction (`Path` is its .json description) in Unreal's axes and centimetres, one material slot per submesh, and
	 * its CPU copy. Null, with the reason in `Why`, when it cannot be read.
	 */
	UStaticMesh* LoadMesh(UObject* Outer, const FString& Path, FKspSceneryMesh& Copy, const TCHAR*& Why);
}
