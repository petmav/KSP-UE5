#include "KspSceneLight.h"

#include "Components/DirectionalLightComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "KspShell.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

static TAutoConsoleVariable<int32> CVarKspLight(TEXT("ksp.Light"), 1,
	TEXT("1: the scene's light as in the game (ambient, sunlight, gamma space). 0: a white sun of 10 lux, ambient 0.1, the engine's tone curve."));

namespace
{
	bool Colour(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, FVector3f& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (!Object || !Object->TryGetArrayField(Field, Array) || Array->Num() != 3)
		{
			return false;
		}
		for (int32 I = 0; I < 3; ++I)
		{
			Out[I] = float((*Array)[I]->AsNumber());
		}
		return true;
	}

	bool Number(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, float& Out)
	{
		double Value = 0.0;
		if (!Object || !Object->TryGetNumberField(Field, Value))
		{
			return false;
		}
		Out = float(Value);
		return true;
	}
}

float UKspSceneLight::ToLinear(float Screen)
{
	return Screen <= 0.04045f ? Screen / 12.92f : FMath::Pow((Screen + 0.055f) / 1.055f, 2.4f);
}

FLinearColor UKspSceneLight::ToLinear(const FVector3f& Screen)
{
	return FLinearColor(ToLinear(Screen.X), ToLinear(Screen.Y), ToLinear(Screen.Z), 1.0f);
}

bool UKspSceneLight::Load(const FString& File)
{
	FString Text;
	TSharedPtr<FJsonObject> Root;
	if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root)
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* Scenes = nullptr;
	const TSharedPtr<FJsonObject>* Ambient = nullptr;
	const TSharedPtr<FJsonObject>* Sun = nullptr;
	if (!Root->TryGetObjectField(TEXT("scenes"), Scenes) || !Root->TryGetObjectField(TEXT("dynamicAmbientLight"), Ambient) ||
		!Root->TryGetObjectField(TEXT("sun"), Sun))
	{
		return false;
	}
	Values = FKspLightConfig();
	for (int32 I = 0; I < FKspLightConfig::Scenes; ++I)
	{
		const TSharedPtr<FJsonObject>* Scene = nullptr;
		if ((*Scenes)->TryGetObjectField(FString::FromInt(I), Scene) && Colour(*Scene, TEXT("ambient"), Values.SceneAmbient[I]))
		{
			Values.SceneMask |= 1u << I;
		}
	}
	// level<n> of the game's build is GameScenes n; DynamicAmbientLight and Sun are objects of level9 (PSystemSpawn)
	return Values.SceneMask != 0 && Colour(*Ambient, TEXT("vacuumAmbientColor"), Values.VacuumAmbient) &&
		(*Ambient)->TryGetBoolField(TEXT("disableDynamicAmbient"), Values.bDisableDynamicAmbient) &&
		Colour(*Sun, TEXT("colour"), Values.SunColour) && Number(*Sun, TEXT("intensity"), Values.SunIntensity) &&
		Number(*Sun, TEXT("fadeStart"), Values.SunFadeStart) && Number(*Sun, TEXT("fadeEnd"), Values.SunFadeEnd) &&
		Number(*Sun, TEXT("shadowStrength"), Values.ShadowStrength);
}

void UKspSceneLight::Init(UWorld* World, const FString& AssetRoot)
{
	Clear();
	OwnWorld = World;
	const FString File = FPaths::Combine(AssetRoot, TEXT("scene_light.json"));
	bHasValues = !AssetRoot.IsEmpty() && Load(File);
	Shared = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Ksp/Materials/MPC_Ksp.MPC_Ksp"));
	if (!bHasValues || !Shared)
	{
		UE_LOG(LogKspShell, Warning, TEXT("scene light: not set (%s)"), !bHasValues
			? TEXT("no scene_light.json: ue5/Tools/extract_scene_light.py") : TEXT("materials missing: Scripts\\create_materials.ps1"));
		bHasValues = false;
		return;
	}
	FActorSpawnParameters Params;
	Params.ObjectFlags = RF_Transient;
	Screen = World->SpawnActor<APostProcessVolume>(Params);
	Screen->bUnbound = true;
	FPostProcessSettings& S = Screen->Settings;
	// the game has no tone curve, no vignette, no screen-space occlusion and no exposure (the engine's default is a bias of 1 EV, twice the
	// light): the screen shows the scene colour
	S.bOverride_AutoExposureMethod = true;
	S.AutoExposureMethod = AEM_Manual;
	S.bOverride_AutoExposureBias = true;
	S.AutoExposureBias = 0.0f;
	S.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	S.AutoExposureApplyPhysicalCameraExposure = 0;
	S.bOverride_ToneCurveAmount = true;
	S.ToneCurveAmount = 0.0f;
	S.bOverride_ExpandGamut = true;
	S.ExpandGamut = 0.0f;
	S.bOverride_BlueCorrection = true;
	S.BlueCorrection = 0.0f;
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = 0.0f;
	S.bOverride_AmbientOcclusionIntensity = true;
	S.AmbientOcclusionIntensity = 0.0f;
}

bool UKspSceneLight::IsOn() const
{
	return bHasValues && CVarKspLight.GetValueOnGameThread() != 0;
}

TOptional<FKspSceneLight> UKspSceneLight::Update(FKspSim& Sim)
{
	FKspSceneLight Light;
	if (!IsOn() || !FKspLightBridge::SceneLight(Sim, Values, Light))
	{
		SwitchOff();
		return LastLight;
	}
	Apply(Light);
	return LastLight;
}

TOptional<FKspSceneLight> UKspSceneLight::UpdateScene(int32 Scene)
{
	if (!IsOn() || Scene < 0 || Scene >= FKspLightConfig::Scenes || !(Values.SceneMask & (1u << Scene)))
	{
		SwitchOff();
		return LastLight;
	}
	// DynamicAmbientLight.cs:123: without a flight the ambient stays the scene's own
	FKspSceneLight Light;
	Light.Ambient = Values.SceneAmbient[Scene];
	Light.SunColour = Values.SunColour;
	Light.SunIntensity = Light.SunScaledIntensity = Values.SunIntensity;
	Light.SunFade = 1.0f;
	Light.ShadowStrength = Values.ShadowStrength;
	Apply(Light);
	return LastLight;
}

void UKspSceneLight::SwitchOff()
{
	LastLight.Reset();
	if (IsValid(Screen))
	{
		Screen->bEnabled = false;
	}
	// MPC_Ksp's own defaults: the materials leave the game's values alone
	if (UMaterialParameterCollectionInstance* Instance = Shared && IsValid(OwnWorld) ? OwnWorld->GetParameterCollectionInstance(Shared) : nullptr)
	{
		Instance->SetVectorParameterValue(TEXT("Ambient"), FLinearColor(0.1f, 0.1f, 0.1f, 1.0f));
		Instance->SetVectorParameterValue(TEXT("AmbientGamma"), FLinearColor(0.35f, 0.35f, 0.35f, 0.0f));
	}
}

void UKspSceneLight::Apply(const FKspSceneLight& Light)
{
	if (!bHasValues)
	{
		return;
	}
	LastLight = Light;
	Screen->bEnabled = true;
	if (UMaterialParameterCollectionInstance* Instance = OwnWorld->GetParameterCollectionInstance(Shared))
	{
		const FVector3f Sun = Light.SunColour * Light.SunIntensity;
		const FVector3f Scaled = Light.SunColour * Light.SunScaledIntensity;
		Instance->SetVectorParameterValue(TEXT("Ambient"), ToLinear(Light.Ambient));
		Instance->SetVectorParameterValue(TEXT("AmbientGamma"), FLinearColor(Light.Ambient.X, Light.Ambient.Y, Light.Ambient.Z, 1.0f));
		Instance->SetVectorParameterValue(TEXT("SunGamma"), FLinearColor(Sun.X, Sun.Y, Sun.Z, 1.0f - Light.ShadowStrength));
		Instance->SetVectorParameterValue(TEXT("ScaledSunGamma"), FLinearColor(Scaled.X, Scaled.Y, Scaled.Z, 1.0f));
	}
}

float UKspSceneLight::SetSun(UDirectionalLightComponent& Sun, const FKspSceneLight& Light)
{
	// The game adds the light to the ambient on the screen, and its shadows leave a part of it (Light.shadowStrength). The materials give the
	// shadowed value off themselves, so the engine's sun has what lies between that and the full light, and its shadows take all of it away.
	const FVector3f Full = Light.SunColour * Light.SunIntensity;
	const FLinearColor Over = ToLinear(Light.Ambient + Full) - ToLinear(Light.Ambient + Full * (1.0f - Light.ShadowStrength));
	const float White = FMath::Max3(Over.R, Over.G, Over.B);
	// as sRGB bytes, which is how the engine reads them back: linear ones took 2.6 % off the red
	Sun.SetLightColor(White > 0.0f ? Over / White : FLinearColor::White, true);
	Sun.SetIntensity(UE_PI * White);
	Sun.SetShadowAmount(1.0f);
	return White;
}

float UKspSceneLight::UnitLux(UWorld* World)
{
	// the switch every material reads is the one place that says which light a scene has
	static TWeakObjectPtr<UMaterialParameterCollection> Collection;
	if (!Collection.IsValid())
	{
		Collection = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Ksp/Materials/MPC_Ksp.MPC_Ksp"));
	}
	const UMaterialParameterCollectionInstance* Instance = World && Collection.IsValid() ? World->GetParameterCollectionInstance(Collection.Get()) : nullptr;
	FLinearColor Ambient(0.0f, 0.0f, 0.0f, 0.0f);
	return Instance && Instance->GetVectorParameterValue(TEXT("AmbientGamma"), Ambient) && Ambient.A > 0.5f ? UE_PI : 10.0f;
}

void UKspSceneLight::Clear()
{
	SwitchOff();   // the scene that follows (space center, editor) has its own light
	if (IsValid(Screen))
	{
		Screen->Destroy();
	}
	Screen = nullptr;
	bHasValues = false;
	LastLight.Reset();
}
