#pragma once

#include "CoreMinimal.h"

namespace KspTestSave
{
	/**
	 * A save with values of its first vessel replaced, in the VESSEL node itself and in its ORBIT node; the rest of the file unchanged.
	 * A key that is not in the node is not added.
	 */
	inline FString EditFirstVessel(const FString& Save, const TMap<FString, FString>& InVessel, const TMap<FString, FString>& InOrbit)
	{
		TArray<FString> Lines;
		Save.ParseIntoArrayLines(Lines, false);
		int32 Depth = 0, VesselDepth = -1, OrbitDepth = -1;
		bool bDone = false;
		FString Last;
		for (FString& Line : Lines)
		{
			const FString Word = Line.TrimStartAndEnd();
			FString Key, Value;
			if (Word == TEXT("{"))
			{
				++Depth;
				if (Last == TEXT("VESSEL") && !bDone)
				{
					VesselDepth = Depth;
					bDone = true;
				}
				else if (Last == TEXT("ORBIT") && VesselDepth >= 0 && Depth == VesselDepth + 1)
				{
					OrbitDepth = Depth;
				}
			}
			else if (Word == TEXT("}"))
			{
				OrbitDepth = Depth == OrbitDepth ? -1 : OrbitDepth;
				VesselDepth = Depth == VesselDepth ? -1 : VesselDepth;
				--Depth;
			}
			else if ((Depth == OrbitDepth || Depth == VesselDepth) && Word.Split(TEXT("="), &Key, &Value))
			{
				Key.TrimEndInline();
				if (const FString* New = (Depth == OrbitDepth ? InOrbit : InVessel).Find(Key))
				{
					Line = Key + TEXT(" = ") + *New;
				}
			}
			Last = Word;
		}
		return FString::Join(Lines, TEXT("\n"));
	}
}
