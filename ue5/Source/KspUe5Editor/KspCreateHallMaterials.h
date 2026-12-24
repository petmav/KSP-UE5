#pragma once

#include "CoreMinimal.h"

class UTexture2D;

/** The master materials of the editor halls (KspCreateHallMaterials.cpp). */
namespace KspHallMaterials
{
	bool Create(UTexture2D* White, UTexture2D* Black, UTexture2D* BlackLinear);
}
