#pragma once

#include "Commandlets/Commandlet.h"
#include "CoreMinimal.h"

#include "KspCreateEditorMaterialsCommandlet.generated.h"

/** Generates the four materials of the editor screen (WP-UE-41): run by Scripts\create_materials.ps1 after the masters. */
UCLASS()
class UKspCreateEditorMaterialsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};
