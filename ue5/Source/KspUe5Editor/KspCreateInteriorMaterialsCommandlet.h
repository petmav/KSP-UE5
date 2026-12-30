#pragma once

#include "Commandlets/Commandlet.h"
#include "CoreMinimal.h"

#include "KspCreateInteriorMaterialsCommandlet.generated.h"

/** Generates M_KspInterior, which lays the captured cockpit over the flight's picture (WP-UE-66): run by Scripts\create_materials.ps1. */
UCLASS()
class UKspCreateInteriorMaterialsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};
