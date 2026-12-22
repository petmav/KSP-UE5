#include "KspMapValues.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

bool LoadKspBodyOrbitRatios(const FString& Root, TMap<FString, FVector2f>& Out)
{
	Out.Reset();
	FString Text;
	TSharedPtr<FJsonObject> Json;
	const TArray<TSharedPtr<FJsonValue>>* Components = nullptr;
	if (Root.IsEmpty() || !FFileHelper::LoadFileToString(Text, *FPaths::Combine(Root, TEXT("ui"), TEXT("map_values.json")), FFileHelper::EHashOptions::None, FILEREAD_Silent) ||
		!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json || !Json->TryGetArrayField(TEXT("components"), Components))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Components)
	{
		const TSharedPtr<FJsonObject>* Component = nullptr;
		const TSharedPtr<FJsonObject>* Fields = nullptr;
		FString Class, Name;
		double Lower = 0.0, Upper = 0.0;
		if (Value->TryGetObject(Component) && (*Component)->TryGetStringField(TEXT("class"), Class) && Class == TEXT("OrbitRenderer") &&
			(*Component)->TryGetStringField(TEXT("gameObject"), Name) && (*Component)->TryGetObjectField(TEXT("fields"), Fields) &&
			(*Fields)->TryGetNumberField(TEXT("lowerCamVsSmaRatio"), Lower) && (*Fields)->TryGetNumberField(TEXT("upperCamVsSmaRatio"), Upper))
		{
			// KSP's own object of the body "Eeloo" is called "Eloo" (harness/golden/serialized/celestial_bodies.serialized.json: _gameObject, bodyName)
			Out.Add(Name == TEXT("Eloo") ? FString(TEXT("Eeloo")) : Name, FVector2f(float(Lower), float(Upper)));
		}
	}
	return !Out.IsEmpty();
}
