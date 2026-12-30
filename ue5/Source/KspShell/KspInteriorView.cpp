#include "KspInteriorView.h"

#include "Components/PointLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "KspEvaAssets.h"
#include "KspEvaView.h"
#include "KspGameLight.h"
#include "KspPartAssets.h"
#include "KspShell.h"
#include "KspSim.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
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
	const TCHAR* CollectionPath = TEXT("/Game/Ksp/Materials/MPC_Ksp.MPC_Ksp");
	/** The overlay's material (UKspCreateMaterialsCommandlet): colour, and opacity = 1 - the capture's inverse opacity. */
	const TCHAR* CompositePath = TEXT("/Game/Ksp/Materials/M_KspInterior.M_KspInterior");
	/** IVASun.cs: intensityScalar. */
	constexpr float IvaSunScale = 0.9f;
	constexpr double Crossfade = 0.25;
}

UKspInteriorView::UKspInteriorView() = default;
UKspInteriorView::~UKspInteriorView() = default;

void UKspInteriorView::Miss(const FString& What)
{
	if (!Missing.Contains(What))
	{
		Missing.Add(What);
		UE_LOG(LogKspShell, Display, TEXT("interior: %s"), *What);
	}
}

void UKspInteriorView::Release()
{
	Groups.Reset();
	Kerbals.Reset();
	Roots.Reset();
	Scene.Reset();
	Capture = nullptr;
	PortraitCapture = nullptr;
	Built.Reset();
	Seated.Reset();
	Portraits.Reset();
	PortraitBrushes.Reset();
	Drawn.Reset();
	Buttons.Reset();
	Seats.Reset();
	Models.Reset();
	NumMeshComponents = 0;
	bInside = false;
}

USceneComponent* UKspInteriorView::AddComponent(USceneComponent* Component, USceneComponent* Parent, const FTransform& Local)
{
	Component->SetMobility(EComponentMobility::Movable);
	if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component))
	{
		Primitive->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Primitive->SetCastShadow(false);
	}
	if (Parent)
	{
		// (the preview scene places only what is not attached)
		Component->SetupAttachment(Parent);
		Component->SetRelativeTransform(Local);
	}
	Scene->AddComponent(Component, Local);
	return Component;
}

int32 UKspInteriorView::AddObject(FGroup& Group, const FString& Name, USceneComponent* Component)
{
	const int32 Index = Group.Objects.AddDefaulted();
	FObject& Object = Group.Objects[Index];
	Object.Name = Name;
	Object.Component = Component;
	Object.Mesh = Cast<UStaticMeshComponent>(Component);
	Object.Rest = Component->GetRelativeTransform().GetRotation();
	if (!Group.ByName.Contains(Name))
	{
		Group.ByName.Add(Name, Index);
	}
	return Index;
}

UKspInteriorView::FGroup* UKspInteriorView::FindGroup(int32 Model, int32 Prop)
{
	return Groups.FindByPredicate([Model, Prop](const FGroup& G) { return G.Model == Model && G.Prop == Prop; });
}

const UKspInteriorView::FGroup* UKspInteriorView::FindGroup(int32 Model, int32 Prop) const
{
	return Groups.FindByPredicate([Model, Prop](const FGroup& G) { return G.Model == Model && G.Prop == Prop; });
}

const UKspInteriorView::FObject* UKspInteriorView::Find(int32 Model, int32 Prop, const FString& Name) const
{
	// a MODULE of the space itself has no model of its own: its transforms are the space's
	for (const int32 At : { Prop, -1 })
	{
		const FGroup* Group = FindGroup(Model, At);
		if (const int32* Index = Group ? Group->ByName.Find(Name) : nullptr)
		{
			return &Group->Objects[*Index];
		}
	}
	return nullptr;
}

USceneComponent* UKspInteriorView::FindObject(int32 Model, int32 Prop, const FString& Name) const
{
	const FObject* Object = Find(Model, Prop, Name);
	return Object ? Object->Component : nullptr;
}

UKspInteriorView::FModelFile& UKspInteriorView::LoadFile(const FString& Url, UKspPartAssets& Assets)
{
	TUniquePtr<FModelFile>& Entry = Files.FindOrAdd(Url);
	if (Entry)
	{
		return *Entry;
	}
	Entry = MakeUnique<FModelFile>();
	const FString Path = FKspInterior::ModelFile(Url);
	int32 Slash = INDEX_NONE;
	Url.FindLastChar(TEXT('/'), Slash);
	FString Error;
	if (Path.IsEmpty() || !FKspModels::LoadModel(Path, Url.Left(Slash), Entry->Data, Error))
	{
		Miss(FString::Printf(TEXT("no model %s %s"), *Url, *Error));
		return *Entry;
	}
	Entry->bLoaded = true;
	for (int32 I = 0; I < Entry->Data.Meshes.Num(); ++I)
	{
		UStaticMesh* Mesh = Assets.BuildStaticMesh(Entry->Data.Meshes[I]);
		Entry->Meshes.Add(Mesh);
		Entry->MeshOfNode.Add(Entry->Data.Meshes[I].Node, I);
	}
	if (Entry->Data.SkinnedRendererCount > 0)
	{
		Miss(FString::Printf(TEXT("%s has a skinned mesh: it is not drawn"), *Url));
	}
	return *Entry;
}

UMaterialInterface* UKspInteriorView::Material(const FGroup& Group, const FModelFile& File, int32 Id, const FString& ParentUrl, UKspPartAssets& Assets, bool bOwn)
{
	if (!File.Data.Materials.IsValidIndex(Id))
	{
		return nullptr;
	}
	const FKspMaterialData& Data = File.Data.Materials[Id];
	FString Key = FString::Printf(TEXT("%s|%d"), *ParentUrl, Id);
	for (const TPair<FString, FString>& Swap : Group.Textures)
	{
		Key += TEXT("|") + Swap.Key + TEXT(">") + Swap.Value;
	}
	Key += TEXT("|") + Data.Name;
	if (!bOwn)
	{
		if (UMaterialInterface** Found = Materials.Find(Key))
		{
			return *Found;
		}
	}
	UMaterialInterface* Made = Assets.MakeMaterial(Data, [this, &Data, &Group, &Assets](const TCHAR* Property, bool bNormalMap) -> UTexture2D*
	{
		const FKspMaterialTexture* Texture = Data.Textures.Find(FName(Property));
		if (!Texture || Texture->Url.IsEmpty())
		{
			return nullptr;
		}
		FString Url = Texture->Url;
		// MODEL texture = <name>, <url> (PartLoader.cs:1932 ReplaceTextures)
		for (const TPair<FString, FString>& Swap : Group.Textures)
		{
			if (Texture->Name.Equals(Swap.Key, ESearchCase::CaseSensitive))
			{
				Url = Swap.Value;
			}
		}
		UTexture2D* Found = Assets.GetTexture(Url, bNormalMap || Texture->bNormalMap);
		if (!Found)
		{
			Miss(TEXT("no texture ") + Url);
		}
		return Found;
	});
	if (!bOwn)
	{
		Materials.Add(Key, Made);
	}
	if (Made)
	{
		Kept.AddUnique(Made);
	}
	return Made;
}

void UKspInteriorView::AddMesh(FGroup& Group, const FKspInteriorMesh& Mesh, USceneComponent* Parent, UKspPartAssets& Assets)
{
	FModelFile& File = LoadFile(Mesh.Url, Assets);
	if (!File.bLoaded)
	{
		return;
	}
	Group.Textures = Mesh.Textures;
	TArray<USceneComponent*> Made;
	for (int32 N = 0; N < File.Data.Nodes.Num(); ++N)
	{
		const FKspModelNode& Node = File.Data.Nodes[N];
		const int32* At = File.MeshOfNode.Find(N);
		UStaticMesh* Static = At ? File.Meshes[*At] : nullptr;
		USceneComponent* Component;
		if (Static)
		{
			UStaticMeshComponent* Drawn3d = NewObject<UStaticMeshComponent>(this);
			Drawn3d->SetStaticMesh(Static);
			const FKspMeshData& Data = File.Data.Meshes[*At];
			for (int32 S = 0; S < Data.Sections.Num() && S < Static->GetStaticMaterials().Num(); ++S)
			{
				const int32 Id = Data.Sections[S].Material;
				UMaterialInterface* Surface = Material(Group, File, Id, Mesh.Url, Assets, false);
				if (Surface)
				{
					Drawn3d->SetMaterial(S, Surface);
				}
				else if (File.Data.Materials.IsValidIndex(Id) && File.Data.Materials[Id].Shader == TEXT("DepthMask"))
				{
					// the hole of a window: nothing of its own, and what lies behind it in this picture is not drawn
					Drawn3d->SetMaterial(S, UMaterial::GetDefaultMaterial(MD_Surface));
					Drawn3d->bRenderInMainPass = false;
					Drawn3d->bRenderInDepthPass = true;
					Drawn3d->bUseAsOccluder = true;
				}
				else
				{
					Drawn3d->SetVisibility(false);
				}
			}
			Component = Drawn3d;
			++NumMeshComponents;
		}
		else
		{
			Component = NewObject<USceneComponent>(this);
		}
		USceneComponent* Above = Made.IsValidIndex(Node.Parent) ? Made[Node.Parent] : Parent;
		// the .mu root takes the MODEL entry's position, rotation and scale (PartLoader.cs:1762)
		AddComponent(Component, Above, N == 0 ? Mesh.Local : Node.Local);
		Made.Add(Component);
		const int32 Index = AddObject(Group, Node.Name, Component);
		Group.Objects[Index].File = Mesh.Url;
		Group.Objects[Index].FileMesh = Static ? *At : INDEX_NONE;
		for (const FKspModelCamera& Camera : File.Data.Cameras)
		{
			if (Camera.Node == N)
			{
				Group.Cameras.Add(Index, Camera.Fov);
				Group.CameraNear.Add(Index, Camera.Near);
			}
		}
		for (const FKspModelLight& Lamp : File.Data.Lights)
		{
			if (Lamp.Node != N || Lamp.Type == 1)
			{
				continue;
			}
			UPointLightComponent* Light = Lamp.Type == 0 ? static_cast<UPointLightComponent*>(NewObject<USpotLightComponent>(this)) : NewObject<UPointLightComponent>(this);
			Light->bUseInverseSquaredFalloff = false;
			AddComponent(Light, Component, FTransform::Identity);
			Light->SetAttenuationRadius(Lamp.Range);
			Light->LightColor = Lamp.Color.ToFColor(false);
			if (USpotLightComponent* Spot = Cast<USpotLightComponent>(Light))
			{
				Spot->SetOuterConeAngle(FMath::Clamp(Lamp.SpotAngle * 0.5f, 1.0f, 80.0f));
			}
			KspGameLight::SetIntensity(*Light, Lamp.Intensity, 1.0f);
		}
	}
}

void UKspInteriorView::Build(UKspPartAssets& Assets)
{
	Release();
	FPreviewScene::ConstructionValues Values;
	Values.SetCreatePhysicsScene(false).ShouldSimulatePhysics(false).AllowAudioPlayback(false).SetTransactional(false).SetEditor(false)
		.SetLightBrightness(0.0f).SetSkyBrightness(0.0f);
	Scene = MakeShared<FPreviewScene>(Values);
}

void UKspInteriorView::BuildKerbals(UKspPartAssets& Assets)
{
	for (const TUniquePtr<FKerbal>& Old : Kerbals)
	{
		TArray<USceneComponent*> Below;
		Old->Root->GetChildrenComponents(true, Below);
		for (USceneComponent* Component : Below)
		{
			Scene->RemoveComponent(Component);
		}
		Scene->RemoveComponent(Old->Root);
	}
	Kerbals.Reset();
	if (!Kerbal3d)
	{
		Kerbal3d = NewObject<UKspEvaAssets>(this);
		Kerbal3d->Directory = KerbalFolder;
	}
	if (!Kerbal3d->IsAvailable())
	{
		Miss(TEXT("no IVA kerbals: the seats stay empty (ue5/Tools/extract_iva_kerbals.py)"));
		return;
	}
	TSharedPtr<FJsonObject> Doc;
	FString Text;
	if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(Kerbal3d->GetFolder(), TEXT("iva.json"))))
	{
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Doc);
	}
	const TArray<FString> Parts = Kerbal3d->PartNames();
	for (const FKspInteriorSeat& Seat : Seats)
	{
		if (!Seat.bSpawned || Seat.Crew.IsEmpty())
		{
			continue;
		}
		// ProtoCrewMember.GetKerbalIconSuitSuffix and Kerbal.cs:191: the suit and the veterans' texture choose the prefab
		FString Part = Seat.Suit == 3 ? (Seat.bFemale ? TEXT("slimSuitIVAFemale") : TEXT("slimSuitIVAMale")) : (Seat.bFemale ? TEXT("kerbalFemale") : TEXT("kerbalMale"));
		const FString Plain = Part;
		if (Seat.bVeteran && Parts.Contains(Part + TEXT("_veteran")))
		{
			Part += TEXT("_veteran");
		}
		const FKspEvaModel* Model = Kerbal3d->GetModel(Part, Assets);
		const FObject* At = Find(Seat.Model, Seat.Prop, Seat.Transform);
		USceneComponent* Under = At ? At->Component : (Roots.IsValidIndex(Seat.Model) ? Roots[Seat.Model] : nullptr);
		if (!Model || !Under)
		{
			Miss(FString::Printf(TEXT("%s has no model or no seat"), *Seat.Crew));
			continue;
		}
		TUniquePtr<FKerbal> Made = MakeUnique<FKerbal>();
		FKerbal& K = *Made;
		K.Name = Seat.Crew;
		K.Part = Part;
		K.Model = Model;
		K.bHelmet = Seat.bAllowHelmet;
		K.SeatModel = Seat.Model;
		K.SeatProp = Seat.Prop;
		K.PortraitCamera = Seat.PortraitCamera;
		K.PortraitOffset = Seat.PortraitOffset;
		K.Pose = Model->Rig.Rest();
		K.Random.Initialize(int32(GetTypeHash(Seat.Crew)));
		K.Time = K.Random.FRandRange(0.0f, 10.0f);
		// InternalSeat.cs:54: under the seat's transform at kerbalOffset, scaled, not rotated
		K.Root = AddComponent(NewObject<USceneComponent>(this), Under, FTransform(FQuat::Identity, Seat.Offset, Seat.Scale));
		const TSharedPtr<FJsonObject>* Info = nullptr;
		if (Doc && Doc->GetObjectField(TEXT("kerbals"))->TryGetObjectField(Plain, Info))
		{
			const TArray<TSharedPtr<FJsonValue>>& Idle = (*Info)->GetArrayField(K.bHelmet ? TEXT("idleHelmet") : TEXT("idle"));
			for (const TSharedPtr<FJsonValue>& Clip : Idle)
			{
				if (const int32* State3d = Model->StateOfClip.Find(Clip->AsString()))
				{
					(K.Idle == INDEX_NONE ? K.Idle : K.Extras.AddDefaulted_GetRef()) = *State3d;
				}
			}
			const int32* Head = Model->StateOfClip.Find((*Info)->GetStringField(TEXT("head")));
			K.Head = Head ? *Head : INDEX_NONE;
		}
		const FKspEvaDress Dress;
		for (const FKspEvaPiece& Piece : Model->Pieces)
		{
			UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this);
			Component->SetStaticMesh(Piece.Mesh);
			AddComponent(Component, K.Root, UKspEvaView::NodeTransform(K.Pose, Piece.Node));
			for (int32 S = 0; S < Piece.Surfaces.Num(); ++S)
			{
				Component->SetMaterial(S, Kerbal3d->GetMaterial(Model->Surfaces[Piece.Surfaces[S]], Dress, Assets));
			}
			K.Pieces.Add(Component);
		}
		for (const FKspEvaSkin& Skin : Model->Skins)
		{
			UProceduralMeshComponent* Component = NewObject<UProceduralMeshComponent>(this);
			AddComponent(Component, K.Root, FTransform::Identity);
			TArray<FVector> Positions, Normals;
			TArray<FProcMeshTangent> Tangents;
			for (int32 V = 0; V < Skin.Positions.Num(); ++V)
			{
				Positions.Add(FVector(Skin.Positions[V]));
				Normals.Add(FVector(Skin.Normals[V]));
				Tangents.Add(FProcMeshTangent(FVector(Skin.Tangents[V]), Skin.TangentFlips[V]));
			}
			Component->CreateMeshSection(0, Positions, Skin.Indices, Normals, Skin.Uv, TArray<FColor>(), Tangents, false);
			Component->SetMaterial(0, Kerbal3d->GetMaterial(Model->Surfaces[Skin.Surface], Dress, Assets));
			K.Skins.Add(Component);
		}
		Animate(K, 0.0);
		Show(K, true);
		Kerbals.Add(MoveTemp(Made));
	}
}

void UKspInteriorView::Show(FKerbal& K, bool bHead)
{
	K.bHead = bHead;
	const uint32 Shown = (K.bHelmet ? KspEvaShow::Helmet : 0u) | (bHead ? KspEvaShow::Head : 0u);
	for (int32 P = 0; P < K.Pieces.Num(); ++P)
	{
		K.Pieces[P]->SetVisibility((K.Model->Pieces[P].Needs & ~Shown) == 0);
	}
	for (int32 S = 0; S < K.Skins.Num(); ++S)
	{
		K.Skins[S]->SetVisibility((K.Model->Skins[S].Needs & ~Shown) == 0);
	}
}

void UKspInteriorView::Animate(FKerbal& K, double Dt)
{
	const KspEva::FClips& Clips = Kerbal3d->GetClips();
	const FKspEvaModel& M = *K.Model;
	K.Time += Dt;
	// kerbalExpressionSystem.cs: every 10 s, one time in ten, one of the idle clips
	K.Wait -= Dt;
	if (K.Extra == INDEX_NONE && K.Wait <= 0.0)
	{
		K.Wait = 10.0;
		if (K.Extras.Num() > 0 && K.Random.FRandRange(0.0f, 100.0f) <= 10.0f)
		{
			K.Extra = K.Extras[K.Random.RandRange(0, K.Extras.Num() - 1)];
			K.ExtraTime = 0.0;
			K.ExtraWeight = 0.0f;
		}
	}
	std::vector<KspEva::FPlay> Plays;
	const auto Add = [&Plays, &M](int32 State3d, double Time, float Weight)
	{
		if (State3d != INDEX_NONE && Weight > 0.0f)
		{
			KspEva::FPlay Play;
			Play.State = &M.Rig.States[State3d];
			Play.Time = Time;
			Play.Weight = Weight;
			Plays.push_back(Play);
		}
	};
	if (K.Extra != INDEX_NONE)
	{
		const double Length = Clips.Clips[M.Rig.States[K.Extra].Clip].Length;
		K.ExtraTime += Dt;
		K.ExtraWeight = float(FMath::Clamp(FMath::Min(K.ExtraTime, Length - K.ExtraTime) / Crossfade, 0.0, 1.0));
		if (K.ExtraTime >= Length)
		{
			K.Extra = INDEX_NONE;
			K.ExtraWeight = 0.0f;
		}
		else
		{
			Add(K.Extra, K.ExtraTime, K.ExtraWeight);
		}
	}
	Add(K.Idle, K.Time, 1.0f - K.ExtraWeight);
	Add(K.Head, K.Time, 1.0f);
	M.Rig.Evaluate(Clips, Plays.data(), int(Plays.size()), K.Pose);
	for (int32 P = 0; P < K.Pieces.Num(); ++P)
	{
		K.Pieces[P]->SetRelativeTransform(UKspEvaView::NodeTransform(K.Pose, M.Pieces[P].Node));
	}
	std::vector<KspEva::FAffine> Palette;
	for (int32 S = 0; S < K.Skins.Num(); ++S)
	{
		const FKspEvaSkin& Skin = M.Skins[S];
		const int32 Count = Skin.Positions.Num();
		TArray<FVector3f> Positions, Normals, Tangents;
		Positions.SetNumUninitialized(Count);
		Normals.SetNumUninitialized(Count);
		Tangents.SetNumUninitialized(Count);
		KspEva::Palette(Skin.Skin, K.Pose, Palette);
		KspEva::Deform(Skin.Skin, Palette, 0, Count, &Skin.Positions[0].X, &Skin.Normals[0].X, &Skin.Tangents[0].X, &Positions[0].X, &Normals[0].X, &Tangents[0].X);
		TArray<FVector> P, N;
		TArray<FProcMeshTangent> T;
		P.Reserve(Count);
		N.Reserve(Count);
		T.Reserve(Count);
		for (int32 V = 0; V < Count; ++V)
		{
			P.Add(FVector(Positions[V]));
			N.Add(FVector(Normals[V]));
			T.Add(FProcMeshTangent(FVector(Tangents[V]), Skin.TangentFlips[V]));
		}
		K.Skins[S]->UpdateMeshSection(0, P, N, TArray<FVector2D>(), TArray<FColor>(), T);
	}
}

void UKspInteriorView::Apply(const TArray<FKspInteriorOutput>& Outputs, UKspPartAssets& Assets)
{
	for (const FKspInteriorOutput& Output : Outputs)
	{
		const FObject* Found = Find(Output.Model, Output.Prop, Output.Target);
		if (!Found)
		{
			continue;
		}
		FObject& Object = const_cast<FObject&>(*Found);
		USceneComponent* Component = Object.Component;
		switch (Output.Kind)
		{
		case KspIvaOutput::RotateFromInitial:
		{
			const FObject* Base = Find(Output.Model, Output.Prop, Output.Base);
			Component->SetRelativeRotation((Base ? Base->Rest : Object.Rest) * Output.Rotation);
			break;
		}
		case KspIvaOutput::LocalRotation: Component->SetRelativeRotation(Output.Rotation); break;
		case KspIvaOutput::LocalPosition: Component->SetRelativeLocation(Output.Position); break;
		case KspIvaOutput::Active:
			if (Component->IsVisible() != Output.bActive)
			{
				Component->SetVisibility(Output.bActive, true);
			}
			break;
		case KspIvaOutput::Emissive:
		case KspIvaOutput::Texture:
		{
			const TUniquePtr<FModelFile>* File = Object.Mesh ? Files.Find(Object.File) : nullptr;
			const FGroup* Group = FindGroup(Output.Model, Output.Prop);
			if (!File || !Group)
			{
				break;
			}
			if (!Object.bOwnMaterials)
			{
				const FKspMeshData& Data = (*File)->Data.Meshes[Object.FileMesh];
				for (int32 S = 0; S < Data.Sections.Num() && S < Object.Mesh->GetNumMaterials(); ++S)
				{
					if (UMaterialInterface* Own = Material(*Group, **File, Data.Sections[S].Material, Object.File, Assets, true))
					{
						Object.Mesh->SetMaterial(S, Own);
					}
				}
				Object.bOwnMaterials = true;
			}
			for (int32 S = 0; S < Object.Mesh->GetNumMaterials(); ++S)
			{
				UMaterialInstanceDynamic* Surface = Cast<UMaterialInstanceDynamic>(Object.Mesh->GetMaterial(S));
				if (!Surface)
				{
					continue;
				}
				if (Output.Kind == KspIvaOutput::Emissive)
				{
					Surface->SetVectorParameterValue(TEXT("EmissiveColor"), Output.Color);
				}
				else if (UTexture2D* Picture2d = Assets.GetTexture(Output.Text, false))
				{
					Surface->SetTextureParameterValue(TEXT("MainTex"), Picture2d);
				}
			}
			break;
		}
		case KspIvaOutput::Light:
		{
			TArray<USceneComponent*> Below;
			Component->GetChildrenComponents(false, Below);
			for (USceneComponent* Child : Below)
			{
				if (UPointLightComponent* Lamp = Cast<UPointLightComponent>(Child))
				{
					Lamp->SetVisibility(Output.bActive);
					Lamp->LightColor = Output.Color.ToFColor(false);
					Lamp->MarkRenderStateDirty();
					KspGameLight::SetIntensity(*Lamp, Output.Value, 1.0f);
				}
			}
			break;
		}
		case KspIvaOutput::Text:
		{
			TArray<USceneComponent*> Below;
			Component->GetChildrenComponents(false, Below);
			UTextRenderComponent* Label = nullptr;
			for (USceneComponent* Child : Below)
			{
				Label = Label ? Label : Cast<UTextRenderComponent>(Child);
			}
			if (!Label)
			{
				Label = NewObject<UTextRenderComponent>(this);
				// TextMeshPro reads along the object's x with its face to -z, which the axis map makes Unreal's -x
				AddComponent(Label, Component, FTransform(FRotator(0.0f, 180.0f, 0.0f)));
				Label->SetVerticalAlignment(EVRTA_TextCenter);
			}
			Label->SetHorizontalAlignment(Output.Align.Contains(TEXT("left"), ESearchCase::IgnoreCase) ? EHTA_Left
				: Output.Align.Contains(TEXT("right"), ESearchCase::IgnoreCase) ? EHTA_Right : EHTA_Center);
			// a TextMeshPro point is a tenth of a metre
			Label->SetWorldSize(FMath::Max(Output.Value, 0.01f) * 10.0f);
			Label->SetTextRenderColor(Output.Color.ToFColor(false));
			Label->SetText(FText::FromString(Output.Text));
			break;
		}
		default: Miss(FString::Printf(TEXT("animation %s is not played"), *Output.Text)); break;
		}
	}
}

void UKspInteriorView::Light(UWorld* World, const FKspSim& Sim)
{
	UMaterialParameterCollection* Collection = LoadObject<UMaterialParameterCollection>(nullptr, CollectionPath);
	UMaterialParameterCollectionInstance* From = Collection && World ? World->GetParameterCollectionInstance(Collection) : nullptr;
	UMaterialParameterCollectionInstance* To = Collection ? Scene->GetWorld()->GetParameterCollectionInstance(Collection) : nullptr;
	if (!From || !To)
	{
		return;
	}
	FLinearColor Value;
	for (const TCHAR* Name : { TEXT("Ambient"), TEXT("AmbientGamma"), TEXT("Air") })
	{
		if (From->GetVectorParameterValue(Name, Value))
		{
			To->SetVectorParameterValue(Name, Value);
		}
	}
	// IVASun.cs: the flight's sun, seen from inside the vessel. The whole of it goes into the shaders' own output (w = 1)
	const FQuat VesselToWorld = Sim.Camera().Rotation * State.Camera.GetRotation().Inverse();
	if (From->GetVectorParameterValue(TEXT("Sun"), Value))
	{
		const FVector In = State.bCameraValid ? VesselToWorld.UnrotateVector(FVector(Value.R, Value.G, Value.B)) : FVector(Value.R, Value.G, Value.B);
		To->SetVectorParameterValue(TEXT("Sun"), FLinearColor(float(In.X), float(In.Y), float(In.Z), Value.A));
	}
	if (From->GetVectorParameterValue(TEXT("SunGamma"), Value))
	{
		To->SetVectorParameterValue(TEXT("SunGamma"), FLinearColor(Value.R * IvaSunScale, Value.G * IvaSunScale, Value.B * IvaSunScale, 1.0f));
	}
}

void UKspInteriorView::CapturePortraits(double Dt)
{
	Cost.Portraits = 0;
	PortraitClock += Dt;
	for (int32 Tried = 0; Tried < Kerbals.Num(); ++Tried)
	{
		NextPortrait = (NextPortrait + 1) % Kerbals.Num();
		FKerbal& K = *Kerbals[NextPortrait];
		if (PortraitClock < K.PortraitDue)
		{
			continue;
		}
		// InternalSeat.cs:98: the camera is looked for by name under the seat's prop; a MODULE seat's prop is the space
		const FGroup* Group = FindGroup(K.SeatModel, K.SeatProp);
		if (!Group || !Group->ByName.Contains(K.PortraitCamera))
		{
			Group = FindGroup(K.SeatModel, -1);
		}
		const int32* Index = Group ? Group->ByName.Find(K.PortraitCamera) : nullptr;
		if (!Index)
		{
			Miss(K.Name + TEXT(": the seat has no portrait camera ") + K.PortraitCamera);
			continue;
		}
		TObjectPtr<UTextureRenderTarget2D>& Out = Portraits.FindOrAdd(K.Name);
		if (!Out)
		{
			Out = NewObject<UTextureRenderTarget2D>(this);
			Out->RenderTargetFormat = RTF_RGBA16f;
			Out->ClearColor = FLinearColor(0.0f, 0.0f, 0.0f, 1.0f);
			Out->InitAutoFormat(PortraitSize, PortraitSize);
			Out->UpdateResourceImmediate(true);
			// the capture's alpha is the inverse opacity: the picture goes to the screen through the overlay's material
			UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, CompositePath);
			UMaterialInstanceDynamic* Through = Master ? UMaterialInstanceDynamic::Create(Master, this) : nullptr;
			if (Through)
			{
				Through->SetTextureParameterValue(TEXT("Picture"), Out);
				Kept.AddUnique(Through);
			}
			TSharedPtr<FSlateBrush> Brush = MakeShared<FSlateBrush>();
			Brush->SetResourceObject(Through);
			Brush->ImageSize = FVector2f(PortraitSize / 2.0f, PortraitSize / 2.0f);
			Brush->DrawAs = ESlateBrushDrawType::Image;
			PortraitBrushes.Add(K.Name, Brush);
		}
		if (!PortraitCapture)
		{
			PortraitCapture = NewObject<USceneCaptureComponent2D>(this);
			PortraitCapture->CaptureSource = SCS_SceneColorHDR;
			PortraitCapture->bCaptureEveryFrame = false;
			PortraitCapture->bCaptureOnMovement = false;
			PortraitCapture->bOverride_CustomNearClippingPlane = true;
			Scene->AddComponent(PortraitCapture, FTransform::Identity);
		}
		const USceneComponent* Camera = Group->Objects[*Index].Component;
		const USceneComponent* Above = Camera->GetAttachParent();
		const FTransform Parent = Above ? Above->GetComponentTransform() : FTransform::Identity;
		// InternalSeat.cs:120: portraitOffset moves the camera in its parent's frame
		PortraitCapture->SetWorldLocationAndRotation(Parent.TransformPosition(Camera->GetRelativeLocation() + K.PortraitOffset),
			Camera->GetComponentQuat());
		const float* Fov = Group->Cameras.Find(*Index);
		PortraitCapture->FOVAngle = Fov ? *Fov : 60.0f;
		const float* Near = Group->CameraNear.Find(*Index);
		PortraitCapture->CustomNearClippingPlane = Near && *Near > 0.0f ? *Near : 5.0f;
		PortraitCapture->TextureTarget = Out;
		const bool bHead = K.bHead;
		if (!bHead)
		{
			Show(K, true);   // Kerbal.cs:279: the eye's own kerbal is whole in his portrait
		}
		const double Start = FPlatformTime::Seconds();
		PortraitCapture->CaptureScene();
		Cost.PortraitMs = 1000.0 * (FPlatformTime::Seconds() - Start);
		Cost.Portraits = 1;
		Drawn.Add(K.Name);
		if (!bHead)
		{
			Show(K, false);
		}
		K.PortraitDue = PortraitClock + PortraitInterval;
		break;
	}
}

void UKspInteriorView::Tick(FKspSim& Sim, UKspPartAssets& Assets, UWorld* World, double Dt, bool bPaused, const FIntPoint& Viewport, bool bPictures)
{
	const double T0 = FPlatformTime::Seconds();
	if (!FKspInterior::State(Sim, State) || !State.bRequested)
	{
		if (Scene)
		{
			Release();
		}
		bSettingsSent = false;
		bInside = false;
		return;
	}
	if (!bSettingsSent)
	{
		bSettingsSent = true;
		// the eyes and the camera's limits are serialized values of the game's prefabs: core takes them from the extraction
		TSharedPtr<FJsonObject> Doc;
		FString Text;
		if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(KerbalFolder, TEXT("iva.json"))))
		{
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Doc);
		}
		if (Doc)
		{
			const TSharedPtr<FJsonObject> Camera = Doc->GetObjectField(TEXT("camera"));
			TArray<float> Limits;
			for (const TCHAR* Name : { TEXT("minZoom"), TEXT("baseZoom"), TEXT("maxZoom"), TEXT("modZoom"), TEXT("minPitch"), TEXT("maxPitch"), TEXT("maxRot") })
			{
				Limits.Add(float(Camera->GetNumberField(Name)));
			}
			double InitialFov = 60.0;
			Camera->TryGetNumberField(TEXT("initialZoom"), InitialFov);
			Limits.Add(float(InitialFov));
			FKspInterior::CameraLimits(Sim, Limits);
			for (const TCHAR* Name : { TEXT("kerbalMale"), TEXT("kerbalFemale") })
			{
				const TSharedPtr<FJsonObject>* Info = nullptr;
				const TArray<TSharedPtr<FJsonValue>>* Eye = nullptr;
				if (Doc->GetObjectField(TEXT("kerbals"))->TryGetObjectField(Name, Info) && (*Info)->TryGetArrayField(TEXT("eye"), Eye) && Eye->Num() == 3)
				{
					FKspInterior::Eye(Sim, FVector3f(float((*Eye)[0]->AsNumber()), float((*Eye)[1]->AsNumber()), float((*Eye)[2]->AsNumber())),
						FCString::Strcmp(Name, TEXT("kerbalFemale")) == 0);
				}
			}
			FKspInterior::State(Sim, State);
		}
	}
	FKspInterior::Models(Sim, Models);
	FKspInterior::Seats(Sim, Seats);
	FString Now;
	for (const FKspInteriorModel& Model : Models)
	{
		Now += FString::Printf(TEXT("%u %s;"), Model.PartId, *Model.Name);
	}
	if (Now != Built || !Scene)
	{
		Build(Assets);
		// the release above emptied the lists
		FKspInterior::Models(Sim, Models);
		FKspInterior::Seats(Sim, Seats);
		Built = Now;
		TArray<FKspInteriorProp> Props;
		TArray<FKspInteriorMesh> Meshes;
		FKspInterior::Props(Sim, Props);
		FKspInterior::Meshes(Sim, Meshes);
		for (int32 M = 0; M < Models.Num(); ++M)
		{
			USceneComponent* Root = AddComponent(NewObject<USceneComponent>(this), nullptr, Models[M].Root);
			Roots.Add(Root);
			FGroup& Space = Groups.AddDefaulted_GetRef();
			Space.Model = M;
			AddObject(Space, Models[M].Name, Root);
			USceneComponent* Holder = AddComponent(NewObject<USceneComponent>(this), Root, Models[M].Holder);
			AddObject(Space, TEXT("model"), Holder);
			for (const FKspInteriorMesh& Mesh : Meshes)
			{
				if (Mesh.Model == M && Mesh.Prop < 0)
				{
					const int32* Under = Mesh.Parent.IsEmpty() ? nullptr : Space.ByName.Find(Mesh.Parent);
					AddMesh(Space, Mesh, Under ? Space.Objects[*Under].Component : Holder, Assets);
				}
			}
		}
		for (const FKspInteriorProp& Prop : Props)
		{
			if (!Prop.bHasModel || !Roots.IsValidIndex(Prop.Model))
			{
				continue;
			}
			FGroup& Group = Groups.AddDefaulted_GetRef();
			Group.Model = Prop.Model;
			Group.Prop = Prop.Prop;
			USceneComponent* Root = AddComponent(NewObject<USceneComponent>(this), Roots[Prop.Model], Prop.Local);
			AddObject(Group, Prop.Name, Root);
			USceneComponent* Holder = AddComponent(NewObject<USceneComponent>(this), Root, FTransform::Identity);
			AddObject(Group, TEXT("model"), Holder);
			for (const FKspInteriorMesh& Mesh : Meshes)
			{
				if (Mesh.Model == Prop.Model && Mesh.Prop == Prop.Prop)
				{
					const int32* Under = Mesh.Parent.IsEmpty() ? nullptr : Group.ByName.Find(Mesh.Parent);
					AddMesh(Group, Mesh, Under ? Group.Objects[*Under].Component : Holder, Assets);
				}
			}
		}
	}
	FString Sitting;
	for (const FKspInteriorSeat& Seat : Seats)
	{
		Sitting += FString::Printf(TEXT("%d %d %s %d;"), Seat.Model, Seat.Seat, *Seat.Crew, Seat.bSpawned ? 1 : 0);
	}
	Cost.ReadMs = 1000.0 * (FPlatformTime::Seconds() - T0);
	if (Sitting != Seated)
	{
		Seated = Sitting;
		BuildKerbals(Assets);
		Drawn.Reset();
	}
	const double T1 = FPlatformTime::Seconds();
	TArray<FKspInteriorOutput> Outputs;
	FKspInterior::Outputs(Sim, Outputs);
	Apply(Outputs, Assets);
	bInside = (State.CameraMode == 3 || State.CameraMode == 4) && State.bCameraValid;
	if (bInside)
	{
		FKspInterior::Buttons(Sim, Buttons);
	}
	else
	{
		Buttons.Reset();
	}
	const double T2 = FPlatformTime::Seconds();
	for (const TUniquePtr<FKerbal>& K : Kerbals)
	{
		if (!bPaused)
		{
			Animate(*K, Dt);
		}
		// CameraManager.cs:303 IVAEnable: the kerbal looked through has no head in the way
		const bool bHead = !(State.CameraMode == 3 && K->Name == State.Kerbal);
		if (bHead != K->bHead)
		{
			Show(*K, bHead);
		}
	}
	const double T3 = FPlatformTime::Seconds();
	Cost.ApplyMs = 1000.0 * (T2 - T1);
	Cost.KerbalMs = 1000.0 * (T3 - T2);
	Cost.CaptureMs = 0.0;
	if (!bPictures)
	{
		return;
	}
	Light(World, Sim);
	if (bInside && Viewport.X > 0 && Viewport.Y > 0)
	{
		if (!Target || Target->SizeX != Viewport.X || Target->SizeY != Viewport.Y)
		{
			Target = NewObject<UTextureRenderTarget2D>(this);
			Target->RenderTargetFormat = RTF_RGBA16f;
			Target->ClearColor = FLinearColor(0.0f, 0.0f, 0.0f, 1.0f);
			Target->InitAutoFormat(Viewport.X, Viewport.Y);
			Target->UpdateResourceImmediate(true);
			Composite = nullptr;
		}
		if (!Composite)
		{
			if (UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, CompositePath))
			{
				Composite = UMaterialInstanceDynamic::Create(Master, this);
				Composite->SetTextureParameterValue(TEXT("Picture"), Target);
				Picture = FSlateBrush();
				Picture.SetResourceObject(Composite);
				Picture.ImageSize = FVector2f(float(Viewport.X), float(Viewport.Y));
				Picture.DrawAs = ESlateBrushDrawType::Image;
			}
			else
			{
				Miss(TEXT("M_KspInterior is not there (ue5/Scripts/create_materials.ps1): the inside is not drawn"));
			}
		}
		if (!Capture)
		{
			Capture = NewObject<USceneCaptureComponent2D>(this);
			Capture->CaptureSource = SCS_SceneColorHDR;
			Capture->bCaptureEveryFrame = false;
			Capture->bCaptureOnMovement = false;
			Capture->bAlwaysPersistRenderingState = true;
			Capture->bOverride_CustomNearClippingPlane = true;
			Capture->ShowFlags.SetFog(false);
			Capture->ShowFlags.SetAtmosphere(false);
			Scene->AddComponent(Capture, FTransform::Identity);
		}
		Capture->TextureTarget = Target;
		Capture->CustomNearClippingPlane = State.NearClip;
		// Unity's field of view is the vertical one, Unreal's capture takes the horizontal
		const double Half = FMath::Tan(FMath::DegreesToRadians(State.Fov) * 0.5) * Viewport.X / Viewport.Y;
		Capture->FOVAngle = float(FMath::RadiansToDegrees(FMath::Atan(Half)) * 2.0);
		Capture->SetWorldTransform(State.Camera);
		if (LookFrom)
		{
			Capture->SetWorldTransform(*LookFrom);
		}
		const double Start = FPlatformTime::Seconds();
		Capture->CaptureScene();
		Cost.CaptureMs = 1000.0 * (FPlatformTime::Seconds() - Start);
	}
	CapturePortraits(Dt);
}

void UKspInteriorView::Describe(TArray<FString>& Out) const
{
	Out.Add(FString::Printf(TEXT("camera %s forward %s up %s"), *State.Camera.GetLocation().ToCompactString(),
		*State.Camera.GetRotation().GetForwardVector().ToCompactString(), *State.Camera.GetRotation().GetUpVector().ToCompactString()));
	for (const FGroup& Group : Groups)
	{
		for (const FObject& Object : Group.Objects)
		{
			if (Object.Mesh)
			{
				FBoxSphereBounds Bounds = Object.Mesh->Bounds;
				Bounds.Origin = State.Camera.InverseTransformPosition(Bounds.Origin);
				FString Shaders;
				for (int32 S = 0; S < Object.Mesh->GetNumMaterials(); ++S)
				{
					Shaders += (Object.Mesh->GetMaterial(S) ? Object.Mesh->GetMaterial(S)->GetName() : TEXT("none")) + TEXT(" ");
				}
				Out.Add(FString::Printf(TEXT("prop %d %s at %s +- %s %s%s%s"), Group.Prop, *Object.Name, *Bounds.Origin.ToCompactString(), *Bounds.BoxExtent.ToCompactString(),
					*Shaders, Object.Mesh->IsVisible() ? TEXT("") : TEXT("hidden "), Object.Mesh->bRenderInMainPass ? TEXT("") : TEXT("depth only")));
			}
		}
	}
}

const FSlateBrush* UKspInteriorView::Overlay() const
{
	return bInside && Composite && Target ? &Picture : nullptr;
}

const FSlateBrush* UKspInteriorView::Portrait(const FString& Kerbal) const
{
	const TSharedPtr<FSlateBrush>* Brush = Drawn.Contains(Kerbal) ? PortraitBrushes.Find(Kerbal) : nullptr;
	return Brush ? Brush->Get() : nullptr;
}

UTextureRenderTarget2D* UKspInteriorView::GetPortraitTarget(const FString& Kerbal) const
{
	const TObjectPtr<UTextureRenderTarget2D>* Found = Portraits.Find(Kerbal);
	return Found ? Found->Get() : nullptr;
}

bool UKspInteriorView::IsKerbalHeadShown(const FString& Kerbal) const
{
	const TUniquePtr<FKerbal>* Found = Kerbals.FindByPredicate([&Kerbal](const TUniquePtr<FKerbal>& K) { return K->Name == Kerbal; });
	return Found && (*Found)->bHead;
}

bool UKspInteriorView::KerbalHead(const FString& Kerbal, FVector& Out) const
{
	const TUniquePtr<FKerbal>* Found = Kerbals.FindByPredicate([&Kerbal](const TUniquePtr<FKerbal>& K) { return K->Name == Kerbal; });
	if (!Found)
	{
		return false;
	}
	// the head's joint (the prefab's headTransform only carries what is switched with the head, it does not move)
	const std::vector<KspEva::FNode>& Nodes = (*Found)->Model->Rig.Nodes;
	for (int32 N = 0; N < int32(Nodes.size()); ++N)
	{
		if (Nodes[N].Name == "bn_headPivot_a01")
		{
			Out = (*Found)->Root->GetComponentTransform().TransformPosition(UKspEvaView::NodeTransform((*Found)->Pose, N).GetLocation());
			return true;
		}
	}
	return false;
}

void UKspInteriorView::Ray(const FVector2D& Pixel, const FIntPoint& Viewport, FVector& Origin, FVector& Direction) const
{
	const double Vertical = FMath::Tan(FMath::DegreesToRadians(State.Fov) * 0.5);
	const double Horizontal = Vertical * Viewport.X / FMath::Max(Viewport.Y, 1);
	const FVector Local(1.0, (2.0 * Pixel.X / Viewport.X - 1.0) * Horizontal, (1.0 - 2.0 * Pixel.Y / Viewport.Y) * Vertical);
	Origin = State.Camera.GetLocation();
	Direction = State.Camera.GetRotation().RotateVector(Local);
}

int32 UKspInteriorView::ButtonAt(const FVector2D& Pixel, const FIntPoint& Viewport) const
{
	if (!bInside || Viewport.X <= 0 || Viewport.Y <= 0)
	{
		return INDEX_NONE;
	}
	FVector Origin, Direction;
	Ray(Pixel, Viewport, Origin, Direction);
	int32 Best = INDEX_NONE;
	double Nearest = 1e12;
	for (const FKspInteriorButton& Button : Buttons)
	{
		const FObject* Object = Button.bHasBox ? Find(Button.Model, Button.Prop, Button.Target) : nullptr;
		if (!Object)
		{
			continue;
		}
		const FTransform At = Object->Component->GetComponentTransform();
		// the parameter along the ray survives the change of frame
		const FVector O = At.InverseTransformPosition(Origin), D = At.InverseTransformPosition(Origin + Direction) - O;
		double In = 0.0, Out = 1e12;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (FMath::Abs(D[Axis]) < 1e-12)
			{
				if (O[Axis] < Button.Box.Min[Axis] || O[Axis] > Button.Box.Max[Axis])
				{
					Out = -1.0;
				}
				continue;
			}
			const double A = (Button.Box.Min[Axis] - O[Axis]) / D[Axis], B = (Button.Box.Max[Axis] - O[Axis]) / D[Axis];
			In = FMath::Max(In, FMath::Min(A, B));
			Out = FMath::Min(Out, FMath::Max(A, B));
		}
		if (In <= Out && In < Nearest)
		{
			Nearest = In;
			Best = Button.Id;
		}
	}
	return Best;
}

bool UKspInteriorView::ButtonPixel(int32 Id, const FIntPoint& Viewport, FVector2D& Out) const
{
	const FKspInteriorButton* Button = Buttons.FindByPredicate([Id](const FKspInteriorButton& B) { return B.Id == Id; });
	const FObject* Object = Button && Button->bHasBox ? Find(Button->Model, Button->Prop, Button->Target) : nullptr;
	if (!Object)
	{
		return false;
	}
	const FVector Point = Object->Component->GetComponentTransform().TransformPosition(Button->Box.GetCenter());
	const FVector Local = State.Camera.InverseTransformPosition(Point);
	if (Local.X <= 0.0)
	{
		return false;
	}
	const double Vertical = FMath::Tan(FMath::DegreesToRadians(State.Fov) * 0.5);
	const double Horizontal = Vertical * Viewport.X / FMath::Max(Viewport.Y, 1);
	Out = FVector2D((Local.Y / Local.X / Horizontal + 1.0) * 0.5 * Viewport.X, (1.0 - Local.Z / Local.X / Vertical) * 0.5 * Viewport.Y);
	return true;
}
