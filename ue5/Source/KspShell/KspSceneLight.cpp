#include "KspSceneLight.h"

#include "Components/DirectionalLightComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "KspShell.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

static TAutoConsoleVariable<int32> CVarKspLight(TEXT("ksp.Light"), 0,
	TEXT("1: the scene's light as in the game (ambient, sunlight, gamma space); not finished (WP-UE-11e). 0: a white sun of 10 lux, ambient 0.1, the engine's tone curve."));

static TAutoConsoleVariable<float> CVarKspSkyGround(TEXT("ksp.Light.SkyGround"), 0.0f,
	TEXT("A deviation from the game, off at 0: the ambient light times 1 + this x (normal . up), more from the sky than from the ground."));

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
	UMaterialInterface* Gamma = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ksp/Materials/M_KspGammaLight.M_KspGammaLight"));
	if (!bHasValues || !Shared || !Gamma)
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
	// the game has no tone curve, no vignette and no screen-space occlusion: the screen shows the scene colour
	// nor an exposure: with the engine's default bias of 1 EV the scene colour, and what M_KspGammaLight reads of it, is twice the light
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
	S.WeightedBlendables.Array.Add(FWeightedBlendable(1.0f, Gamma));
}

TOptional<FKspSceneLight> UKspSceneLight::Update(FKspSim& Sim, const FVector& Up)
{
	LastLight.Reset();
	const bool bOn = CVarKspLight.GetValueOnGameThread() != 0;
	if (bHasValues)
	{
		Screen->bEnabled = bOn;
	}
	if (!bOn || !bHasValues)
	{
		SwitchOff();
	}
	FKspSceneLight Light;
	if (!bOn || !bHasValues || !FKspLightBridge::SceneLight(Sim, Values, Light))
	{
		return LastLight;
	}
	LastLight = Light;
	Apply(Light, Up);
	return LastLight;
}

void UKspSceneLight::SwitchOff()
{
	// MPC_Ksp's own defaults: the materials leave the game's values alone
	if (UMaterialParameterCollectionInstance* Instance = Shared && IsValid(OwnWorld) ? OwnWorld->GetParameterCollectionInstance(Shared) : nullptr)
	{
		Instance->SetVectorParameterValue(TEXT("Ambient"), FLinearColor(0.1f, 0.1f, 0.1f, 1.0f));
		Instance->SetVectorParameterValue(TEXT("AmbientGamma"), FLinearColor(0.35f, 0.35f, 0.35f, 0.0f));
	}
}

void UKspSceneLight::Apply(const FKspSceneLight& Light, const FVector& Up)
{
	if (UMaterialParameterCollectionInstance* Instance = bHasValues ? OwnWorld->GetParameterCollectionInstance(Shared) : nullptr)
	{
		const FVector3f Sun = Light.SunColour * Light.SunIntensity;
		const FVector3f Scaled = Light.SunColour * Light.SunScaledIntensity;
		Instance->SetVectorParameterValue(TEXT("Ambient"), ToLinear(Light.Ambient));
		Instance->SetVectorParameterValue(TEXT("AmbientGamma"), FLinearColor(Light.Ambient.X, Light.Ambient.Y, Light.Ambient.Z, 1.0f));
		Instance->SetVectorParameterValue(TEXT("SunGamma"), FLinearColor(Sun.X, Sun.Y, Sun.Z, 1.0f));
		Instance->SetVectorParameterValue(TEXT("ScaledSunGamma"), FLinearColor(Scaled.X, Scaled.Y, Scaled.Z, 1.0f));
		Instance->SetVectorParameterValue(TEXT("Up"), FLinearColor(float(Up.X), float(Up.Y), float(Up.Z), CVarKspSkyGround.GetValueOnGameThread()));
	}
}

float UKspSceneLight::SetSun(UDirectionalLightComponent& Sun, const FKspSceneLight& Light)
{
	// The game adds the light to the ambient on the screen, so the linear light is what takes the ambient's screen value to the sum's;
	// M_KspGammaLight puts the values in between on the game's line.
	const FVector3f Sum = Light.Ambient + Light.SunColour * Light.SunIntensity;
	const FLinearColor Over = ToLinear(Sum) - ToLinear(Light.Ambient);
	const float White = FMath::Max3(Over.R, Over.G, Over.B);
	Sun.SetLightColor(White > 0.0f ? Over / White : FLinearColor::White, false);
	Sun.SetIntensity(UE_PI * White);
	Sun.SetShadowAmount(Light.ShadowStrength);   // Light.shadowStrength: a shadow keeps the rest of the sun
	return White;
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
