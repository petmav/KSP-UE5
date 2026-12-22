#pragma once

#include "CoreMinimal.h"

/**
 * lowerCamVsSmaRatio (X) and upperCamVsSmaRatio (Y) of the bodies' OrbitRenderer components by body name, from ui/map_values.json of the
 * extraction Root (ue5/Tools/extract_game_assets.py --only map). False: no such file, or it holds none.
 */
KSPUI_API bool LoadKspBodyOrbitRatios(const FString& Root, TMap<FString, FVector2f>& Out);
