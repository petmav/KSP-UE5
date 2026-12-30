#include "KspInstructorView.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "KspEvaAssets.h"
#include "KspEvaView.h"
#include "KspPartAssets.h"
#include "KspSceneLight.h"
#include "KspShell.h"
#include "KspSim.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PreviewScene.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	/** KerbalInstructor.PlayEmote's crossfade. */
	constexpr double Fade = 0.5;

	FVector ToUeVector(const TArray<FVector3f>& From, int32 I)
	{
		return FVector(From[I]);
	}
}

UKspInstructorView::UKspInstructorView() = default;
UKspInstructorView::~UKspInstructorView() = default;

void UKspInstructorView::Release()
{
	Pieces.Reset();
	Skins.Reset();
	Capture = nullptr;
	Scene.Reset();
	Model = nullptr;
	Shown.Reset();
	IdleState = INDEX_NONE;
	Emote = FVoice();
}

bool UKspInstructorView::Show(const FString& Prefab, UKspPartAssets& Assets)
{
	if (Prefab != Shown || (!Model && !Scene))
	{
		Release();
		Shown = Prefab;
		Build(Prefab, Assets);
	}
	return Model != nullptr;
}

void UKspInstructorView::Build(const FString& Prefab, UKspPartAssets& Assets)
{
	if (!OwnAssets)
	{
		OwnAssets = NewObject<UKspEvaAssets>(this);
		OwnAssets->Directory = Folder;
	}
	const FKspEvaModel* Found = Prefab.IsEmpty() || !OwnAssets->IsAvailable() ? nullptr : OwnAssets->GetModel(Prefab, Assets);
	// the studio: camera and lights, from the same file as the model
	FString Text;
	TSharedPtr<FJsonObject> Doc;
	if (Found && FFileHelper::LoadFileToString(Text, *FPaths::Combine(OwnAssets->GetFolder(), TEXT("parts"), Prefab + TEXT(".json"))))
	{
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Doc);
	}
	const TSharedPtr<FJsonObject>* Studio = nullptr;
	if (!Doc || !Doc->TryGetObjectField(TEXT("studio"), Studio))
	{
		UE_LOG(LogKspShell, Display, TEXT("tutorial: no instructor %s in %s; the portrait stays empty (ue5/Tools/extract_instructor_models.py)"),
			*Prefab, *Folder);
		return;
	}
	Model = Found;
	Pose = Model->Rig.Rest();
	const int32* Idle = Model->StateOfClip.Find(TEXT("idle"));
	IdleState = Idle ? *Idle : INDEX_NONE;
	IdleTime = 0.0;

	FPreviewScene::ConstructionValues Values;
	Values.SetCreatePhysicsScene(false).ShouldSimulatePhysics(false).AllowAudioPlayback(false).SetTransactional(false).SetEditor(false)
		.SetLightBrightness(0.0f).SetSkyBrightness(0.0f);
	Scene = MakeShared<FPreviewScene>(Values);
	const auto Add = [this](UPrimitiveComponent* Component)
	{
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCastShadow(false);
		Scene->AddComponent(Component, FTransform::Identity);
	};
	const FKspEvaDress Dress;
	for (const FKspEvaPiece& Piece : Model->Pieces)
	{
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this);
		Component->SetStaticMesh(Piece.Mesh);
		Add(Component);
		for (int32 S = 0; S < Piece.Surfaces.Num(); ++S)
		{
			Component->SetMaterial(S, OwnAssets->GetMaterial(Model->Surfaces[Piece.Surfaces[S]], Dress, Assets));
		}
		Pieces.Add(Component);
	}
	for (const FKspEvaSkin& Skin : Model->Skins)
	{
		UProceduralMeshComponent* Component = NewObject<UProceduralMeshComponent>(this);
		Add(Component);
		TArray<FVector> Positions, Normals;
		TArray<FProcMeshTangent> Tangents;
		for (int32 V = 0; V < Skin.Positions.Num(); ++V)
		{
			Positions.Add(ToUeVector(Skin.Positions, V));
			Normals.Add(ToUeVector(Skin.Normals, V));
			Tangents.Add(FProcMeshTangent(ToUeVector(Skin.Tangents, V), Skin.TangentFlips[V]));
		}
		Component->CreateMeshSection(0, Positions, Skin.Indices, Normals, Skin.Uv, TArray<FColor>(), Tangents, false);
		Component->SetMaterial(0, OwnAssets->GetMaterial(Model->Surfaces[Skin.Surface], Dress, Assets));
		Skins.Add(Component);
	}

	const auto Node = [this](const TSharedPtr<FJsonValue>& Value)
	{
		FTransform At = UKspEvaView::NodeTransform(Pose, int32(Value->AsNumber()));
		At.SetScale3D(FVector::OneVector);
		return At;
	};
	const TSharedPtr<FJsonObject> Camera = (*Studio)->GetObjectField(TEXT("camera"));
	Target = NewObject<UTextureRenderTarget2D>(this);
	Target->RenderTargetFormat = RTF_RGBA8_SRGB;
	Target->InitAutoFormat(Size, Size);
	Target->UpdateResourceImmediate(true);
	Capture = NewObject<USceneCaptureComponent2D>(this);
	Capture->TextureTarget = Target;
	Capture->CaptureSource = SCS_SceneColorHDRNoAlpha;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->FOVAngle = float(Camera->GetNumberField(TEXT("verticalFov")));
	Scene->AddComponent(Capture, Node(Camera->TryGetField(TEXT("node"))));

	// the game's light: ambient as the flight has it, the prefab's lights (mainlight in the shader's sum, the backlight from the engine)
	FLinearColor Ambient(0.3f, 0.3f, 0.3f, 1.0f);
	UMaterialParameterCollection* Collection = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Ksp/Materials/MPC_Ksp.MPC_Ksp"));
	UMaterialParameterCollectionInstance* Instance = Collection ? Scene->GetWorld()->GetParameterCollectionInstance(Collection) : nullptr;
	for (const TSharedPtr<FJsonValue>& Value : (*Studio)->GetArrayField(TEXT("lights")))
	{
		const FJsonObject& L = *Value->AsObject();
		const TArray<TSharedPtr<FJsonValue>>& C = L.GetArrayField(TEXT("color"));
		const FVector3f Colour(float(C[0]->AsNumber()), float(C[1]->AsNumber()), float(C[2]->AsNumber()));
		const float Intensity = float(L.GetNumberField(TEXT("intensity")));
		const FTransform At = Node(L.TryGetField(TEXT("node")));
		if (Instance && L.GetStringField(TEXT("name")) == TEXT("mainlight"))
		{
			const FVector3f Sun = Colour * Intensity;
			const FVector To = -At.GetRotation().GetForwardVector();
			Instance->SetVectorParameterValue(TEXT("Sun"), FLinearColor(float(To.X), float(To.Y), float(To.Z), 1.0f));
			// w = 1: the whole of it in the shader's own output, nothing left for an engine sun
			Instance->SetVectorParameterValue(TEXT("SunGamma"), FLinearColor(Sun.X, Sun.Y, Sun.Z, 1.0f));
		}
		else
		{
			const FLinearColor Lin = UKspSceneLight::ToLinear(Colour * Intensity);
			const float Peak = FMath::Max3(Lin.R, Lin.G, Lin.B);
			UDirectionalLightComponent* Back = NewObject<UDirectionalLightComponent>(this);
			Back->SetMobility(EComponentMobility::Movable);
			Back->SetCastShadows(false);
			Back->SetLightColor(Peak > 0.0f ? Lin / Peak : FLinearColor::White, true);
			Back->SetIntensity(UE_PI * Peak);
			Scene->AddComponent(Back, At);
		}
	}
	if (Instance)
	{
		Instance->SetVectorParameterValue(TEXT("AmbientGamma"), Ambient);
		Instance->SetVectorParameterValue(TEXT("Ambient"), Ambient);
	}
	Picture.SetResourceObject(Target);
	Picture.ImageSize = FVector2f(Size / 2.0f, Size / 2.0f);
	Picture.DrawAs = ESlateBrushDrawType::Image;
}

void UKspInstructorView::Play(const FString& Clip)
{
	const int32* Number = Model ? Model->StateOfClip.Find(Clip) : nullptr;
	if (!Number || *Number == IdleState)
	{
		return;
	}
	Emote = { *Number, 0.0, Emote.State == *Number ? Emote.Weight : 0.0f };
	bEmoteEnding = false;
}

void UKspInstructorView::Tick(double Dt)
{
	if (!Model || !Scene)
	{
		return;
	}
	const FKspEvaModel& M = *Model;
	const KspEva::FClips& Clips = OwnAssets->GetClips();
	std::vector<KspEva::FPlay> Plays;
	IdleTime += Dt;
	if (Emote.State != INDEX_NONE)
	{
		const KspEva::FState& State = M.Rig.States[Emote.State];
		const double Length = Clips.Clips[State.Clip].Length;
		const bool bLoops = State.WrapMode == KspEva::WrapLoop || State.WrapMode == KspEva::WrapPingPong;
		Emote.Time += Dt;
		bEmoteEnding = bEmoteEnding || (!bLoops && Emote.Time >= Length - Fade);
		Emote.Weight = float(FMath::Clamp(Emote.Weight + (bEmoteEnding ? -Dt : Dt) / Fade, 0.0, 1.0));
		if (bEmoteEnding && Emote.Weight <= 0.0f)
		{
			Emote = FVoice();
		}
		else
		{
			KspEva::FPlay Play;
			Play.State = &State;
			Play.Time = bLoops ? Emote.Time : FMath::Min(Emote.Time, Length - 1e-4);
			Play.Weight = Emote.Weight;
			Plays.push_back(Play);
		}
	}
	if (IdleState != INDEX_NONE)
	{
		KspEva::FPlay Play;
		Play.State = &M.Rig.States[IdleState];
		Play.Time = IdleTime;
		Play.Weight = Emote.State == INDEX_NONE ? 1.0f : 1.0f - Emote.Weight;
		if (Play.Weight > 0.0f)
		{
			Plays.push_back(Play);
		}
	}
	M.Rig.Evaluate(Clips, Plays.data(), int(Plays.size()), Pose);
	Draw();
}

void UKspInstructorView::Draw()
{
	const FKspEvaModel& M = *Model;
	for (int32 P = 0; P < Pieces.Num(); ++P)
	{
		Pieces[P]->SetWorldTransform(UKspEvaView::NodeTransform(Pose, M.Pieces[P].Node));
	}
	std::vector<KspEva::FAffine> Palette;
	for (int32 S = 0; S < Skins.Num(); ++S)
	{
		const FKspEvaSkin& Skin = M.Skins[S];
		const int32 Count = Skin.Positions.Num();
		TArray<FVector3f> Positions, Normals, Tangents;
		Positions.SetNumUninitialized(Count);
		Normals.SetNumUninitialized(Count);
		Tangents.SetNumUninitialized(Count);
		KspEva::Palette(Skin.Skin, Pose, Palette);
		KspEva::Deform(Skin.Skin, Palette, 0, Count, &Skin.Positions[0].X, &Skin.Normals[0].X, &Skin.Tangents[0].X, &Positions[0].X, &Normals[0].X, &Tangents[0].X);
		TArray<FVector> P, N;
		TArray<FProcMeshTangent> T;
		for (int32 V = 0; V < Count; ++V)
		{
			P.Add(FVector(Positions[V]));
			N.Add(FVector(Normals[V]));
			T.Add(FProcMeshTangent(FVector(Tangents[V]), Skin.TangentFlips[V]));
		}
		Skins[S]->UpdateMeshSection(0, P, N, TArray<FVector2D>(), TArray<FColor>(), T);
	}
	if (FApp::CanEverRender() && Capture)
	{
		Capture->CaptureScene();
	}
}

FString UKspInstructorView::Playing() const
{
	FString Out;
	if (Model)
	{
		if (Emote.State != INDEX_NONE)
		{
			Out += FString::Printf(TEXT("%hs:%.2f "), Model->Rig.States[Emote.State].Name.c_str(), Emote.Weight);
		}
		if (IdleState != INDEX_NONE)
		{
			Out += FString::Printf(TEXT("idle:%.2f"), Emote.State == INDEX_NONE ? 1.0f : 1.0f - Emote.Weight);
		}
	}
	return Out;
}
