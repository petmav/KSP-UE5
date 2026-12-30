#include "KspMenuScene.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "KspEvaAssets.h"
#include "KspEvaView.h"
#include "KspPartAssets.h"
#include "KspSceneLight.h"
#include "KspShell.h"
#include "KspSim.h"
#include "KspSkyAssets.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PreviewScene.h"
#include "ProceduralMeshComponent.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderTransform.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	/** MainMenuEnvLogic.CameraStage is static: the menu comes back to the stage it was left at. */
	int32 MenuCameraStage = 0;
	/** MainMenu.MainMenuVisited. */
	bool bMenuVisited = false;

	/** Animation.Blend's default fade. */
	constexpr double BlendFade = 0.3;
	/** FixedUpdate's rate, at which Rotato turns. */
	constexpr double FixedRate = 50.0;
	/** A tap of TextProButton3D: released within this long of the press. */
	constexpr double TapSeconds = 0.5;
	/** The camera's picture is drawn this much larger than the view and scaled down (a capture has no anti-aliasing of its own). */
	constexpr float Supersample = 1.5f;
	constexpr int32 MaxTargetWidth = 3200;

	double Number(const FJsonObject& Object, const TCHAR* Name, double Default = 0.0)
	{
		Object.TryGetNumberField(Name, Default);
		return Default;
	}

	FVector Vector3Of(const FJsonObject& Object, const TCHAR* Name)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		return Object.TryGetArrayField(Name, A) && A->Num() >= 3 ? FVector((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber()) : FVector::ZeroVector;
	}

	FQuat QuatOf(const FJsonObject& Object, const TCHAR* Name)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		return Object.TryGetArrayField(Name, A) && A->Num() == 4
			? FQuat((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber(), (*A)[3]->AsNumber()).GetNormalized()
			: FQuat::Identity;
	}

	/** Unity's colours are what the screen shows. */
	FLinearColor ScreenColour(const FJsonObject& Object, const TCHAR* Name)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (!Object.TryGetArrayField(Name, A) || A->Num() != 4)
		{
			return FLinearColor::White;
		}
		const auto Byte = [A](int32 I) { return uint8(FMath::Clamp(FMath::RoundToInt((*A)[I]->AsNumber() * 255.0), 0, 255)); };
		return FLinearColor::FromSRGBColor(FColor(Byte(0), Byte(1), Byte(2), Byte(3)));
	}

	/** A glyph of the old TextMeshPro font asset, in atlas pixels. */
	struct FGlyph
	{
		double X = 0.0, Y = 0.0, W = 0.0, H = 0.0, XOffset = 0.0, YOffset = 0.0, Advance = 0.0;
	};

	/** The label font: its distance field atlas and metrics. */
	struct FMenuFont
	{
		double PointSize = 1.0, Scale = 1.0, Ascender = 0.0, Descender = 0.0, Padding = 0.0;
		TMap<int32, FGlyph> Glyphs;
		TArray<uint8> Atlas;
		int32 Width = 0, Height = 0;

		double Sample(double X, double Y) const
		{
			const int32 X0 = FMath::Clamp(int32(FMath::FloorToDouble(X - 0.5)), 0, Width - 1), Y0 = FMath::Clamp(int32(FMath::FloorToDouble(Y - 0.5)), 0, Height - 1);
			const int32 X1 = FMath::Min(X0 + 1, Width - 1), Y1 = FMath::Min(Y0 + 1, Height - 1);
			const double U = FMath::Clamp(X - 0.5 - X0, 0.0, 1.0), V = FMath::Clamp(Y - 0.5 - Y0, 0.0, 1.0);
			const double Top = FMath::Lerp(double(Atlas[Y0 * Width + X0]), double(Atlas[Y0 * Width + X1]), U);
			const double Bottom = FMath::Lerp(double(Atlas[Y1 * Width + X0]), double(Atlas[Y1 * Width + X1]), U);
			return FMath::Lerp(Top, Bottom, V) / 255.0;
		}
	};
}

UKspMenuScene::UKspMenuScene() = default;
UKspMenuScene::~UKspMenuScene() = default;

bool UKspMenuScene::Load(const FString& InArtRoot, const FString& RepoRoot, TFunctionRef<FString(const FString&)> Localise)
{
	ArtRoot = InArtRoot;
	const FString Folder = FPaths::Combine(ArtRoot, TEXT("menu"));
	FString Text;
	TSharedPtr<FJsonObject> Root;
	if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(Folder, TEXT("scene.json")))
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root || !Root->HasTypedField<EJson::Object>(TEXT("areas")))
	{
		UE_LOG(LogKspShell, Display, TEXT("main menu: no menu scene in %s; the plain menu is used (ue5/Tools/extract_menu_assets.py)"), *Folder);
		return false;
	}
	Doc = Root;
	OwnAssets = NewObject<UKspEvaAssets>(this);
	OwnAssets->Directory = Folder;
	PlanetTextures = NewObject<UKspSkyAssets>(this);
	PlanetTextures->SetRoot(Folder);
	// the stars are the flight's galaxy cube
	Sky = NewObject<UKspSkyAssets>(this);
	if (!Sky->Load(ArtRoot, RepoRoot))
	{
		Sky = nullptr;
	}
	BuildLabels(*Doc, Localise);
	return true;
}

void UKspMenuScene::BuildLabels(const FJsonObject& Root, TFunctionRef<FString(const FString&)> Localise)
{
	Labels.Reset();
	LabelPictures.Reset();
	const TSharedPtr<FJsonObject>* Font = nullptr;
	if (!Root.TryGetObjectField(TEXT("font"), Font))
	{
		return;
	}
	FMenuFont F;
	F.PointSize = Number(**Font, TEXT("pointSize"), 1.0);
	F.Scale = Number(**Font, TEXT("scale"), 1.0);
	F.Ascender = Number(**Font, TEXT("ascender"));
	F.Descender = Number(**Font, TEXT("descender"));
	F.Padding = Number(**Font, TEXT("padding"));
	for (const auto& Entry : (*Font)->GetObjectField(TEXT("glyphs"))->Values)
	{
		const TArray<TSharedPtr<FJsonValue>>& A = Entry.Value->AsArray();
		if (A.Num() < 7)
		{
			continue;
		}
		F.Glyphs.Add(FCString::Atoi(*FString(Entry.Key)), { A[0]->AsNumber(), A[1]->AsNumber(), A[2]->AsNumber(), A[3]->AsNumber(),
			A[4]->AsNumber(), A[5]->AsNumber(), A[6]->AsNumber() });
	}
	FImage Atlas;
	if (!FImageUtils::LoadImage(*FPaths::Combine(ArtRoot, TEXT("menu"), (*Font)->GetStringField(TEXT("atlas"))), Atlas))
	{
		Missing.Add(TEXT("the font's atlas"));
		return;
	}
	// the distances as stored: no conversion of the values
	Atlas.ChangeFormat(ERawImageFormat::G8, Atlas.GammaSpace);
	F.Width = Atlas.SizeX;
	F.Height = Atlas.SizeY;
	F.Atlas.Append(Atlas.RawData.GetData(), int32(Atlas.RawData.Num()));

	for (const TSharedPtr<FJsonValue>& Value : Root.GetArrayField(TEXT("labels")))
	{
		const FJsonObject& In = *Value->AsObject();
		FKspMenuLabel Label;
		Label.Name = FName(*In.GetStringField(TEXT("name")));
		Label.Text = Localise(In.GetStringField(TEXT("text")));
		Label.Stage = int32(Number(In, TEXT("stage")));
		Label.Color = ScreenColour(In, TEXT("color"));
		Label.Position = Vector3Of(In, TEXT("position"));
		Label.Rotation = QuatOf(In, TEXT("rotation"));
		Label.Scale = Vector3Of(In, TEXT("scale"));

		// atlas pixels -> the object's units (TextMeshPro on a transform: a tenth of a unit per point)
		const double Unit = Number(In, TEXT("fontSize")) / F.PointSize * F.Scale * 0.1;
		double Width = 0.0;
		for (const TCHAR C : Label.Text)
		{
			const FGlyph* Glyph = F.Glyphs.Find(int32(C));
			Width += Glyph ? Glyph->Advance : 0.0;
		}
		// the picture: the line with the distance field's padding around it, its middle halfway between ascender and descender
		const int32 Margin = FMath::CeilToInt(F.Padding) + 2;
		const int32 W = FMath::CeilToInt(Width) + 2 * Margin, H = FMath::CeilToInt(F.Ascender - F.Descender) + 2 * Margin;
		TArray<uint8> Alpha;
		Alpha.SetNumZeroed(W * H);
		const double Baseline = Margin + F.Ascender;
		double Pen = Margin;
		for (const TCHAR C : Label.Text)
		{
			const FGlyph* Glyph = F.Glyphs.Find(int32(C));
			if (!Glyph)
			{
				continue;
			}
			const double Left = Pen + Glyph->XOffset - F.Padding, Top = Baseline - Glyph->YOffset - F.Padding;
			const double GW = Glyph->W + 2.0 * F.Padding, GH = Glyph->H + 2.0 * F.Padding;
			for (int32 Y = FMath::Max(0, FMath::FloorToInt(Top)); Y < FMath::Min(H, FMath::CeilToInt(Top + GH)); ++Y)
			{
				for (int32 X = FMath::Max(0, FMath::FloorToInt(Left)); X < FMath::Min(W, FMath::CeilToInt(Left + GW)); ++X)
				{
					const double U = X + 0.5 - Left, V = Y + 0.5 - Top;
					if (Glyph->W <= 0.0 || U < 0.0 || V < 0.0 || U > GW || V > GH)
					{
						continue;
					}
					const double Distance = F.Sample(Glyph->X - F.Padding + U, Glyph->Y - F.Padding + V);
					// the field's half is the outline; an edge about a pixel and a half wide
					const uint8 A = uint8(FMath::RoundToInt(255.0 * FMath::Clamp((Distance - 0.5) * 2.0 * F.Padding / 1.5 + 0.5, 0.0, 1.0)));
					Alpha[Y * W + X] = FMath::Max(Alpha[Y * W + X], A);
				}
			}
			Pen += Glyph->Advance;
		}
		UTexture2D* Art = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
		if (!Art)
		{
			continue;
		}
		FColor* Pixels = static_cast<FColor*>(Art->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE));
		for (int32 I = 0; I < W * H; ++I)
		{
			Pixels[I] = FColor(255, 255, 255, Alpha[I]);
		}
		Art->GetPlatformData()->Mips[0].BulkData.Unlock();
		Art->SRGB = true;
		Art->UpdateResource();
		LabelPictures.Add(Art);
		Label.Picture = Art;
		Label.Brush.SetResourceObject(Art);
		Label.Brush.ImageSize = FVector2f(W, H);
		Label.Brush.DrawAs = ESlateBrushDrawType::Image;
		Label.TextBox = FBox2D(FVector2D(-W * 0.5, -H * 0.5) * Unit, FVector2D(W * 0.5, H * 0.5) * Unit);
		Label.HitBox = Label.TextBox;

		const TSharedPtr<FJsonObject>* Button = nullptr;
		if (In.TryGetObjectField(TEXT("button"), Button))
		{
			Label.bButton = true;
			Label.Color = ScreenColour(**Button, TEXT("normal"));
			Label.Hover = ScreenColour(**Button, TEXT("hover"));
			Label.Down = ScreenColour(**Button, TEXT("down"));
			const FVector Center = Vector3Of(**Button, TEXT("center")), Size = Vector3Of(**Button, TEXT("size"));
			const FVector2D Half(Size.X * 0.5, Size.Y * 0.5);
			Label.HitBox = FBox2D(FVector2D(Center.X, Center.Y) - Half, FVector2D(Center.X, Center.Y) + Half);
		}
		Labels.Add(MoveTemp(Label));
	}
}

FKspMenuLabel* UKspMenuScene::FindLabel(FName Name)
{
	return Labels.FindByPredicate([Name](const FKspMenuLabel& L) { return L.Name == Name; });
}

void UKspMenuScene::Show(UKspPartAssets& Assets, const FString& Area)
{
	Hide();
	if (!Doc || !OwnAssets->IsAvailable())
	{
		return;
	}
	const FJsonObject& Areas = *Doc->GetObjectField(TEXT("areas"));
	AreaName = Area;
	if (AreaName.IsEmpty())
	{
		// MainMenuEnvLogic.Awake
		AreaName = Doc->GetStringField(TEXT("startingArea"));
		if (bMenuVisited && Doc->GetBoolField(TEXT("randomAreaAtStartup")) && Areas.Values.Num() > 0)
		{
			TArray<FString> Names;
			for (const auto& Entry : Areas.Values)
			{
				Names.Add(FString(Entry.Key));
			}
			AreaName = Names[FMath::RandHelper(Names.Num())];
		}
	}
	bMenuVisited = true;
	const TSharedPtr<FJsonObject>* In = nullptr;
	if (!Areas.TryGetObjectField(AreaName, In))
	{
		return;
	}

	FPreviewScene::ConstructionValues Values;
	Values.SetCreatePhysicsScene(false).ShouldSimulatePhysics(false).AllowAudioPlayback(false).SetTransactional(false).SetEditor(false)
		.SetLightBrightness(0.0f).SetSkyBrightness(0.0f);
	Scene = MakeShared<FPreviewScene>(Values);
	Clock = 0.0;

	// the lights first: the planets' materials take the planet light's direction
	AddLights((*In)->GetArrayField(TEXT("lights")));
	for (const TSharedPtr<FJsonValue>& Value : (*In)->GetArrayField(TEXT("models")))
	{
		const FJsonObject& Entry = *Value->AsObject();
		AddModel(Entry, Assets);
	}
	{
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("model"), TEXT("logo"));
		Entry->SetArrayField(TEXT("behaviours"), {});
		AddModel(*Entry, Assets);
	}
	for (const TSharedPtr<FJsonValue>& Value : (*In)->GetArrayField(TEXT("terrain")))
	{
		AddTerrain(*Value->AsObject(), Assets);
	}
	AddSky();

	// the camera starts at the stage's initial point and goes to its target
	const TArray<TSharedPtr<FJsonValue>>& Stages = Doc->GetArrayField(TEXT("stages"));
	MenuCameraStage = FMath::Clamp(MenuCameraStage, 0, Stages.Num() - 1);
	const FJsonObject& Initial = *Stages[MenuCameraStage]->AsObject()->GetObjectField(TEXT("initial"));
	CameraPosition = Vector3Of(Initial, TEXT("position"));
	CameraRotation = QuatOf(Initial, TEXT("rotation"));
	CameraVelocity = FVector::ZeroVector;

	Capture = NewObject<USceneCaptureComponent2D>(this);
	Capture->CaptureSource = SCS_SceneColorHDRNoAlpha;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->bAlwaysPersistRenderingState = true;
	Scene->AddComponent(Capture, FTransform::Identity);
	UE_LOG(LogKspShell, Log, TEXT("main menu: %s, %d models, %d labels"), *AreaName, Actors.Num(), Labels.Num());
}

void UKspMenuScene::Hide()
{
	Actors.Reset();
	Stars.Reset();
	Capture = nullptr;
	Keep.Reset();
	Scene.Reset();
	AreaName.Reset();
}

void UKspMenuScene::Attach(UPrimitiveComponent* Component)
{
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetCastShadow(false);
	Scene->AddComponent(Component, FTransform::Identity);
}

void UKspMenuScene::AddModel(const FJsonObject& Entry, UKspPartAssets& Assets)
{
	const FString Name = Entry.GetStringField(TEXT("model"));
	FActorModel Actor;
	Actor.Name = Name;
	for (const TSharedPtr<FJsonValue>& Value : Entry.GetArrayField(TEXT("behaviours")))
	{
		const FJsonObject& In = *Value->AsObject();
		const FString Type = In.GetStringField(TEXT("type"));
		FBehaviour B;
		if (Type == TEXT("chance"))
		{
			// SandCastleLogic: the castle is there once in so many visits
			if (FMath::RandHelper(FMath::Max(1, int32(Number(In, TEXT("one_in"), 1.0)))) != 0)
			{
				return;
			}
			continue;
		}
		if (Type == TEXT("rotato"))
		{
			B.Type = FBehaviour::EType::Rotato;
			B.Node = int32(Number(In, TEXT("node")));
			B.Speed = Number(In, TEXT("speed"));
		}
		else if (Type == TEXT("bobber"))
		{
			B.Type = FBehaviour::EType::Bobber;
			B.Node = int32(Number(In, TEXT("node")));
			B.Seed = Number(In, TEXT("seed"));
			B.Offsets = Vector3Of(In, TEXT("ofs"));
		}
		else if (Type == TEXT("randomAnims"))
		{
			B.Type = FBehaviour::EType::Random;
			B.Idle = In.GetStringField(TEXT("idle"));
			for (const TSharedPtr<FJsonValue>& Anim : In.GetArrayField(TEXT("anims")))
			{
				B.Anims.Add(Anim->AsString());
			}
		}
		else
		{
			B.Type = FBehaviour::EType::Clip;
			B.Idle = In.GetStringField(TEXT("name"));
		}
		Actor.Behaviours.Add(MoveTemp(B));
	}

	const FKspEvaModel* Model = OwnAssets->GetModel(Name, Assets);
	if (!Model)
	{
		Missing.Add(Name);
		return;
	}
	Actor.Model = Model;
	Actor.Pose = Model->Rig.Rest();

	const FKspEvaDress Dress;
	UMaterialInterface* Planet = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ksp/Materials/M_KspScaled.M_KspScaled"));
	// a surface of the scaled-space shader is drawn by the sky's planet master, everything else as the parts and kerbals are
	const auto MaterialOf = [&](const FKspEvaSurface& Surface) -> UMaterialInterface*
	{
		const FKspMaterialData* Data = OwnAssets->LoadMaterial(Surface.Material);
		if (!Data || !Planet || !Data->Shader.StartsWith(TEXT("Terrain/Scaled Planet")))
		{
			return OwnAssets->GetMaterial(Surface, Dress, Assets);
		}
		UMaterialInstanceDynamic* Out = UMaterialInstanceDynamic::Create(Planet, this);
		Keep.Add(Out);
		for (const auto& Texture : Data->Textures)
		{
			if (UTexture2D* T = Texture.Value.Url.IsEmpty() ? nullptr : PlanetTextures->Texture(Texture.Value.Url, Texture.Key != TEXT("_BumpMap")))
			{
				Out->SetTextureParameterValue(Texture.Key, T);
			}
		}
		for (const auto& Colour : Data->Colors)
		{
			const FLinearColor& C = Colour.Value;
			Out->SetVectorParameterValue(Colour.Key, FLinearColor(FMath::Pow(C.R, 2.2f), FMath::Pow(C.G, 2.2f), FMath::Pow(C.B, 2.2f), C.A));
		}
		for (const auto& Scalar : Data->Scalars)
		{
			Out->SetScalarParameterValue(Scalar.Key, Scalar.Value);
		}
		Out->SetScalarParameterValue(TEXT("RimStrength"), Data->Textures.Contains(TEXT("_rimColorRamp")) ? 1.0f : 0.0f);
		// toward the planet light
		FVector ToLight = FVector::UpVector;
		for (const TSharedPtr<FJsonValue>& Value : Doc->GetObjectField(TEXT("areas"))->GetObjectField(AreaName)->GetArrayField(TEXT("lights")))
		{
			if (int64(Number(*Value->AsObject(), TEXT("mask"))) == 0x8000)
			{
				ToLight = -FKspAxis::RotationToUe(QuatOf(*Value->AsObject(), TEXT("rotation"))).GetForwardVector();
			}
		}
		Out->SetVectorParameterValue(TEXT("SunDirection"), FLinearColor(ToLight.X, ToLight.Y, ToLight.Z, 0.0f));
		Out->SetScalarParameterValue(TEXT("SunLux"), UE_PI);
		return Out;
	};

	for (const FKspEvaPiece& Piece : Model->Pieces)
	{
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this);
		Keep.Add(Component);
		Component->SetStaticMesh(Piece.Mesh);
		Attach(Component);
		for (int32 S = 0; S < Piece.Surfaces.Num(); ++S)
		{
			Component->SetMaterial(S, MaterialOf(Model->Surfaces[Piece.Surfaces[S]]));
		}
		Actor.Pieces.Add(Component);
	}
	for (const FKspEvaSkin& Skin : Model->Skins)
	{
		UProceduralMeshComponent* Component = NewObject<UProceduralMeshComponent>(this);
		Keep.Add(Component);
		Attach(Component);
		TArray<FVector> Positions, Normals;
		TArray<FProcMeshTangent> Tangents;
		for (int32 V = 0; V < Skin.Positions.Num(); ++V)
		{
			Positions.Add(FVector(Skin.Positions[V]));
			Normals.Add(FVector(Skin.Normals[V]));
			Tangents.Add(FProcMeshTangent(FVector(Skin.Tangents[V]), Skin.TangentFlips[V]));
		}
		Component->CreateMeshSection(0, Positions, Skin.Indices, Normals, Skin.Uv, TArray<FColor>(), Tangents, false);
		Component->SetMaterial(0, MaterialOf(Model->Surfaces[Skin.Surface]));
		Actor.Skins.Add(Component);
	}
	for (const FBehaviour& B : Actor.Behaviours)
	{
		if (B.Type == FBehaviour::EType::Clip || B.Type == FBehaviour::EType::Random)
		{
			const int32* State = Model->StateOfClip.Find(B.Idle);
			if (State)
			{
				Actor.Base = { *State, 0.0, 1.0f };
				Actor.bAnimated = true;
			}
			else
			{
				Missing.Add(Name + TEXT(" clip ") + B.Idle);
			}
		}
		if (B.Type == FBehaviour::EType::Random)
		{
			// MenuRandomKerbalAnims.Start
			Actor.NextRandom = 3 + FMath::RandHelper(7);
		}
	}
	Actors.Add(MoveTemp(Actor));
}

void UKspMenuScene::AddTerrain(const FJsonObject& Entry, UKspPartAssets& Assets)
{
	FKspMeshData Mesh;
	const FString MaterialFile = Entry.GetStringField(TEXT("material"));
	if (!OwnAssets->LoadMesh(Entry.GetStringField(TEXT("mesh")), Mesh))
	{
		Missing.Add(Entry.GetStringField(TEXT("mesh")));
		return;
	}
	UStaticMesh* Built = Assets.BuildStaticMesh(Mesh);
	if (!Built)
	{
		return;
	}
	Keep.Add(Built);
	UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this);
	Keep.Add(Component);
	Component->SetStaticMesh(Built);
	Attach(Component);
	FKspEvaSurface Surface;
	Surface.Material = MaterialFile;
	for (int32 S = 0; S < Mesh.Sections.Num(); ++S)
	{
		Component->SetMaterial(S, OwnAssets->GetMaterial(Surface, FKspEvaDress{}, Assets));
	}
	Component->SetWorldLocation(FKspAxis::PositionToUe(Vector3Of(Entry, TEXT("position"))));
}

void UKspMenuScene::AddSky()
{
	UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Ksp/Materials/M_KspSky.M_KspSky"));
	if (!Sky || !Master)
	{
		return;
	}
	const FLinearColor Gamma = KspSky::GalaxyColor(Sky->GalaxyParams(), 0.0f);
	const FLinearColor Linear(FMath::Pow(Gamma.R, 2.2f), FMath::Pow(Gamma.G, 2.2f), FMath::Pow(Gamma.B, 2.2f), 1.0f);
	for (const FKspSkyNode& Node : Sky->GalaxyNodes())
	{
		const FKspSkyMaterial* In = Sky->Material(Node.Material);
		if (!In)
		{
			continue;
		}
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Master, this);
		Keep.Add(Material);
		for (const TPair<FString, FString>& Slot : In->Textures)
		{
			if (UTexture2D* Texture = Sky->Texture(Slot.Value, true))
			{
				Material->SetTextureParameterValue(FName(*Slot.Key), Texture);
			}
		}
		Material->SetVectorParameterValue(TEXT("GalaxyColor"), Linear);
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this);
		Keep.Add(Component);
		Component->SetStaticMesh(Sky->Mesh(Node.Mesh));
		Component->SetMaterial(0, Material);
		Attach(Component);
		// UKspSkyView::UpdateSky's size: a quad is 100 mesh units across
		const double HalfQuad = 50.0 * Sky->GalaxyNodes()[0].Scale * Sky->GalaxyScale();
		const double Size = KspSky::SkyHalfSizeM * FKspAxis::CmPerMetre / HalfQuad * Sky->GalaxyScale();
		Stars.Emplace(Component, FTransform(FKspAxis::RotationToUe(Node.Rotation), FKspAxis::DirectionToUe(Node.Position) * Size,
			FVector(Node.Scale * Size)));
	}
}

void UKspMenuScene::AddLights(const TArray<TSharedPtr<FJsonValue>>& Lights)
{
	UMaterialParameterCollection* Collection = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Ksp/Materials/MPC_Ksp.MPC_Ksp"));
	UMaterialParameterCollectionInstance* Instance = Collection ? Scene->GetWorld()->GetParameterCollectionInstance(Collection) : nullptr;
	// the objects' strongest directional light is the material's own sun; the others are the engine's
	const FJsonObject* Main = nullptr;
	double Strongest = 0.0;
	for (const TSharedPtr<FJsonValue>& Value : Lights)
	{
		const FJsonObject& L = *Value->AsObject();
		if (int32(Number(L, TEXT("type"))) == 1 && (int64(Number(L, TEXT("mask"))) & 1) != 0 && Number(L, TEXT("intensity")) > Strongest)
		{
			Strongest = Number(L, TEXT("intensity"));
			Main = &L;
		}
	}
	FVector3f Planet = FVector3f::ZeroVector;
	for (const TSharedPtr<FJsonValue>& Value : Lights)
	{
		const FJsonObject& L = *Value->AsObject();
		const TArray<TSharedPtr<FJsonValue>>& C = L.GetArrayField(TEXT("color"));
		const float Intensity = float(Number(L, TEXT("intensity")));
		const FVector3f Colour = FVector3f(float(C[0]->AsNumber()), float(C[1]->AsNumber()), float(C[2]->AsNumber())) * Intensity;
		const FQuat Rotation = FKspAxis::RotationToUe(QuatOf(L, TEXT("rotation")));
		const FVector Position = FKspAxis::PositionToUe(Vector3Of(L, TEXT("position")));
		const int64 Mask = int64(Number(L, TEXT("mask")));
		const int32 Type = int32(Number(L, TEXT("type")));
		if (Mask == 0x8000)
		{
			Planet = Colour;
			continue;
		}
		if (&L == Main && Instance)
		{
			const FVector To = -Rotation.GetForwardVector();
			Instance->SetVectorParameterValue(TEXT("Sun"), FLinearColor(float(To.X), float(To.Y), float(To.Z), 1.0f));
			Instance->SetVectorParameterValue(TEXT("SunGamma"), FLinearColor(Colour.X, Colour.Y, Colour.Z, 1.0f));
			continue;
		}
		const FLinearColor Lin = UKspSceneLight::ToLinear(Colour);
		const float Peak = FMath::Max3(Lin.R, Lin.G, Lin.B);
		if (Type == 2)
		{
			UPointLightComponent* Point = NewObject<UPointLightComponent>(this);
			Keep.Add(Point);
			Point->SetMobility(EComponentMobility::Movable);
			Point->SetCastShadows(false);
			Point->bUseInverseSquaredFalloff = false;
			Point->LightFalloffExponent = 2.0f;
			Point->SetIntensityUnits(ELightUnits::Unitless);
			Point->SetLightColor(Peak > 0.0f ? Lin / Peak : FLinearColor::White, true);
			Point->SetIntensity(Peak * UE_PI);
			Point->SetAttenuationRadius(float(Number(L, TEXT("range")) * FKspAxis::CmPerMetre));
			Scene->AddComponent(Point, FTransform(Position));
		}
		else
		{
			UDirectionalLightComponent* Light = NewObject<UDirectionalLightComponent>(this);
			Keep.Add(Light);
			Light->SetMobility(EComponentMobility::Movable);
			Light->SetCastShadows(false);
			Light->SetLightColor(Peak > 0.0f ? Lin / Peak : FLinearColor::White, true);
			Light->SetIntensity(UE_PI * Peak);
			Scene->AddComponent(Light, FTransform(Rotation));
		}
	}
	if (Instance)
	{
		const TArray<TSharedPtr<FJsonValue>>& A = Doc->GetArrayField(TEXT("ambient"));
		const FVector3f Ambient(float(A[0]->AsNumber()), float(A[1]->AsNumber()), float(A[2]->AsNumber()));
		Instance->SetVectorParameterValue(TEXT("Ambient"), UKspSceneLight::ToLinear(Ambient));
		Instance->SetVectorParameterValue(TEXT("AmbientGamma"), FLinearColor(Ambient.X, Ambient.Y, Ambient.Z, 1.0f));
		Instance->SetVectorParameterValue(TEXT("ScaledSunGamma"), FLinearColor(Planet.X, Planet.Y, Planet.Z, 1.0f));
	}
}

int32 UKspMenuScene::GetStage() const
{
	return MenuCameraStage;
}

void UKspMenuScene::GoToStage(int32 Stage)
{
	const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
	if (Doc && Doc->TryGetArrayField(TEXT("stages"), Stages))
	{
		MenuCameraStage = FMath::Clamp(Stage, 0, Stages->Num() - 1);
		CameraVelocity = FVector::ZeroVector;
	}
}

void UKspMenuScene::Animate(FActorModel& Actor, double Dt)
{
	const FKspEvaModel& M = *Actor.Model;
	const KspEva::FClips& Clips = OwnAssets->GetClips();
	Actor.Time += Dt;
	for (const FBehaviour& B : Actor.Behaviours)
	{
		if (B.Type != FBehaviour::EType::Random || B.Anims.IsEmpty())
		{
			continue;
		}
		// MenuRandomKerbalAnims.Update
		if (Actor.Time > Actor.NextRandom)
		{
			Actor.NextRandom = Actor.Time + 15 + FMath::RandHelper(15);
			const int32* State = M.StateOfClip.Find(B.Anims[FMath::RandHelper(B.Anims.Num())]);
			if (State && *State != Actor.Base.State)
			{
				Actor.Over = { *State, 0.0, 0.0f };
			}
		}
	}
	Actor.Base.Time += Dt;
	std::vector<KspEva::FPlay> Plays;
	if (Actor.Over.State != INDEX_NONE)
	{
		const KspEva::FState& State = M.Rig.States[Actor.Over.State];
		const double Length = Clips.Clips[State.Clip].Length;
		Actor.Over.Time += Dt;
		const bool bEnding = Actor.Over.Time >= Length - BlendFade;
		Actor.Over.Weight = float(FMath::Clamp(Actor.Over.Weight + (bEnding ? -Dt : Dt) / BlendFade, 0.0, 1.0));
		if (bEnding && (Actor.Over.Weight <= 0.0f || Actor.Over.Time >= Length))
		{
			Actor.Over = FVoice();
		}
		else
		{
			KspEva::FPlay Play;
			Play.State = &State;
			Play.Time = FMath::Min(Actor.Over.Time, Length - 1e-4);
			Play.Weight = Actor.Over.Weight;
			Plays.push_back(Play);
		}
	}
	if (Actor.Base.State != INDEX_NONE)
	{
		KspEva::FPlay Play;
		Play.State = &M.Rig.States[Actor.Base.State];
		Play.Time = Actor.Base.Time;
		Play.Weight = Actor.Over.State == INDEX_NONE ? 1.0f : 1.0f - Actor.Over.Weight;
		if (Play.Weight > 0.0f)
		{
			Plays.push_back(Play);
		}
	}
	M.Rig.Evaluate(Clips, Plays.data(), int(Plays.size()), Actor.Pose);
}

void UKspMenuScene::Draw(FActorModel& Actor)
{
	const FKspEvaModel& M = *Actor.Model;
	// Bobber and Rotato move the object after its clip: here one transform over all of the model
	FTransform Move = FTransform::Identity;
	for (const FBehaviour& B : Actor.Behaviours)
	{
		if (B.Type == FBehaviour::EType::Bobber && !B.Offsets.IsNearlyZero())
		{
			// Bobber.Update
			const double T = Clock + B.Seed;
			Move *= FTransform(FKspAxis::PositionToUe(FVector(FMath::Sin(T) / B.Offsets.X, FMath::Sin(T + 0.5) / B.Offsets.Y, FMath::Sin(T + 0.2) / B.Offsets.Z)));
		}
		else if (B.Type == FBehaviour::EType::Rotato && B.Node >= 0 && B.Node < int32(Actor.Pose.World.size()))
		{
			// Rotato.FixedUpdate: transform.Rotate(0, speed, 0) every fixed step, about the object's own axis
			FTransform At = UKspEvaView::NodeTransform(Actor.Pose, B.Node);
			At.SetScale3D(FVector::OneVector);
			const FQuat Turn(FVector::UpVector, FMath::DegreesToRadians(B.Speed * FixedRate * Clock));
			Move *= At.Inverse() * FTransform(Turn) * At;
		}
	}
	for (int32 P = 0; P < Actor.Pieces.Num(); ++P)
	{
		if (UStaticMeshComponent* Component = Actor.Pieces[P].Get())
		{
			Component->SetWorldTransform(UKspEvaView::NodeTransform(Actor.Pose, M.Pieces[P].Node) * Move);
		}
	}
	std::vector<KspEva::FAffine> Palette;
	for (int32 S = 0; S < Actor.Skins.Num(); ++S)
	{
		UProceduralMeshComponent* Component = Actor.Skins[S].Get();
		const FKspEvaSkin& Skin = M.Skins[S];
		const int32 Count = Skin.Positions.Num();
		if (!Component || Count == 0)
		{
			continue;
		}
		Component->SetWorldTransform(Move);
		TArray<FVector3f> Positions, Normals, Tangents;
		Positions.SetNumUninitialized(Count);
		Normals.SetNumUninitialized(Count);
		Tangents.SetNumUninitialized(Count);
		KspEva::Palette(Skin.Skin, Actor.Pose, Palette);
		KspEva::Deform(Skin.Skin, Palette, 0, Count, &Skin.Positions[0].X, &Skin.Normals[0].X, &Skin.Tangents[0].X, &Positions[0].X, &Normals[0].X, &Tangents[0].X);
		TArray<FVector> P, N;
		TArray<FProcMeshTangent> T;
		for (int32 V = 0; V < Count; ++V)
		{
			P.Add(FVector(Positions[V]));
			N.Add(FVector(Normals[V]));
			T.Add(FProcMeshTangent(FVector(Tangents[V]), Skin.TangentFlips[V]));
		}
		Component->UpdateMeshSection(0, P, N, TArray<FVector2D>(), TArray<FColor>(), T);
	}
}

FTransform UKspMenuScene::CameraTransform() const
{
	return FTransform(FKspAxis::RotationToUe(CameraRotation), FKspAxis::PositionToUe(CameraPosition));
}

void UKspMenuScene::Tick(double Dt, FIntPoint Size)
{
	if (!Scene || Size.X <= 0 || Size.Y <= 0)
	{
		return;
	}
	ViewSize = Size;
	Clock += Dt;

	// MainMenuEnvLogic.Update: Vector3.SmoothDamp to the stage's target, Quaternion.Lerp to its rotation
	const TArray<TSharedPtr<FJsonValue>>& Stages = Doc->GetArrayField(TEXT("stages"));
	const FJsonObject& To = *Stages[MenuCameraStage]->AsObject()->GetObjectField(TEXT("target"));
	const FVector Goal = Vector3Of(To, TEXT("position"));
	const double ChaseSpeed = Number(*Doc, TEXT("cameraChaseSpeed"), 0.6);
	if (Dt > 0.0)
	{
		const double Omega = 2.0 / FMath::Max(1e-4, ChaseSpeed), X = Omega * Dt;
		const double Decay = 1.0 / (1.0 + X + 0.48 * X * X + 0.235 * X * X * X);
		const FVector Change = CameraPosition - Goal;
		const FVector Temp = (CameraVelocity + Omega * Change) * Dt;
		CameraVelocity = (CameraVelocity - Omega * Temp) * Decay;
		CameraPosition = Goal + (Change + Temp) * Decay;
		CameraRotation = FQuat::Slerp(CameraRotation, QuatOf(To, TEXT("rotation")), float(FMath::Clamp(ChaseSpeed * Dt, 0.0, 1.0)));
	}

	for (FActorModel& Actor : Actors)
	{
		if (Actor.bAnimated)
		{
			Animate(Actor, Dt);
		}
		if (Actor.bAnimated || !Actor.Behaviours.IsEmpty() || Actor.bDirty)
		{
			Draw(Actor);
			Actor.bDirty = false;
		}
		if (Actor.Name == TEXT("logo"))
		{
			// DistanceFadeUI fades the logo with the texts; an opaque capture can only take it away, at half
			const TArray<TSharedPtr<FJsonValue>>& P = Doc->GetArrayField(TEXT("logoPosition"));
			const FVector At(P[0]->AsNumber(), P[1]->AsNumber(), P[2]->AsNumber());
			const double Near = Number(*Doc, TEXT("fadeStartDistance"), 1.1), Far = Number(*Doc, TEXT("fadeEndDistance"), 1.3);
			const bool bShown = FVector::DistSquared(CameraPosition, At) < (Near * Near + Far * Far) * 0.5;
			for (const TWeakObjectPtr<UStaticMeshComponent>& Piece : Actor.Pieces)
			{
				if (Piece.IsValid())
				{
					Piece->SetVisibility(bShown);
				}
			}
		}
	}

	// the stars stand around the camera
	const FVector Eye = FKspAxis::PositionToUe(CameraPosition);
	for (const TPair<TWeakObjectPtr<UStaticMeshComponent>, FTransform>& Face : Stars)
	{
		if (Face.Key.IsValid())
		{
			FTransform At = Face.Value;
			At.AddToTranslation(Eye);
			Face.Key->SetWorldTransform(At);
		}
	}

	const float Scale = FMath::Min(Supersample, float(MaxTargetWidth) / Size.X);
	const FIntPoint Pixels(FMath::Max(1, FMath::RoundToInt(Size.X * Scale)), FMath::Max(1, FMath::RoundToInt(Size.Y * Scale)));
	if (!Target || Target->SizeX != Pixels.X || Target->SizeY != Pixels.Y)
	{
		Target = NewObject<UTextureRenderTarget2D>(this);
		Target->RenderTargetFormat = RTF_RGBA8_SRGB;
		Target->InitAutoFormat(Pixels.X, Pixels.Y);
		Target->UpdateResourceImmediate(true);
		Picture.SetResourceObject(Target);
		Picture.ImageSize = FVector2f(Size.X, Size.Y);
		Picture.DrawAs = ESlateBrushDrawType::Image;
	}
	if (Capture)
	{
		Capture->TextureTarget = Target;
		// Unity's camera keeps its vertical angle; Unreal's takes the horizontal one
		const double Vertical = Number(*Doc->GetObjectField(TEXT("camera")), TEXT("verticalFov"), 60.0);
		Capture->FOVAngle = float(2.0 * FMath::RadiansToDegrees(FMath::Atan(FMath::Tan(FMath::DegreesToRadians(Vertical * 0.5)) * Size.X / Size.Y)));
		Capture->SetWorldTransform(CameraTransform());
		if (FApp::CanEverRender())
		{
			Capture->CaptureScene();
		}
	}
}

float UKspMenuScene::Alpha(const FKspMenuLabel& Label) const
{
	// DistanceFadeUI
	const double Near = Number(*Doc, TEXT("fadeStartDistance"), 1.1), Far = Number(*Doc, TEXT("fadeEndDistance"), 1.3);
	return float(FMath::Clamp((FVector::DistSquared(CameraPosition, Label.Position) - Far * Far) / (Near * Near - Far * Far), 0.0, 1.0));
}

bool UKspMenuScene::Project(const FKspMenuLabel& Label, const FVector2D& Local, FVector2D& OutPixel) const
{
	const FVector World = Label.Position + Label.Rotation.RotateVector(FVector(Local.X * Label.Scale.X, Local.Y * Label.Scale.Y, 0.0));
	// Unity's camera looks along z, x right, y up
	const FVector Seen = CameraRotation.UnrotateVector(World - CameraPosition);
	if (Seen.Z <= 0.01 || !Doc)
	{
		return false;
	}
	const double Vertical = Number(*Doc->GetObjectField(TEXT("camera")), TEXT("verticalFov"), 60.0);
	const double Focal = ViewSize.Y * 0.5 / FMath::Tan(FMath::DegreesToRadians(Vertical * 0.5));
	OutPixel = FVector2D(ViewSize.X * 0.5 + Seen.X / Seen.Z * Focal, ViewSize.Y * 0.5 - Seen.Y / Seen.Z * Focal);
	return true;
}

// ---- the widget ------------------------------------------------------------------------------------------------------------

void SKspMenuScene::Construct(const FArguments& InArgs, UKspMenuScene* InScene)
{
	Scene = InScene;
	OnClicked = InArgs._OnClicked;
	SetCanTick(true);
}

namespace
{
	/** Inside a convex quad given in order. */
	bool Inside(const FVector2D (&Corners)[4], const FVector2D& P)
	{
		int32 Positive = 0, Negative = 0;
		for (int32 I = 0; I < 4; ++I)
		{
			const double Side = FVector2D::CrossProduct(Corners[(I + 1) % 4] - Corners[I], P - Corners[I]);
			Positive += Side > 0.0;
			Negative += Side < 0.0;
		}
		return Positive == 0 || Negative == 0;
	}

	/** The corners of a rectangle of a label's plane in the view's pixels: top left, top right, bottom right, bottom left. */
	bool Corners(const UKspMenuScene& Scene, const FKspMenuLabel& Label, const FBox2D& Box, FVector2D (&Out)[4])
	{
		return Scene.Project(Label, FVector2D(Box.Min.X, Box.Max.Y), Out[0]) && Scene.Project(Label, Box.Max, Out[1])
			&& Scene.Project(Label, FVector2D(Box.Max.X, Box.Min.Y), Out[2]) && Scene.Project(Label, Box.Min, Out[3]);
	}
}

FName SKspMenuScene::HitTest(const FGeometry& Geometry, const FVector2D& LocalPoint) const
{
	UKspMenuScene* S = Scene.Get();
	if (!S || !S->IsShown() || S->GetViewSize().X <= 0)
	{
		return NAME_None;
	}
	const FVector2D Pixel = LocalPoint * FVector2D(S->GetViewSize()) / FVector2D(Geometry.GetLocalSize());
	for (const FKspMenuLabel& Label : S->GetLabels())
	{
		FVector2D C[4];
		if (Label.bButton && Label.bEnabled && S->Alpha(Label) > 0.5f && Corners(*S, Label, Label.HitBox, C) && Inside(C, Pixel))
		{
			return Label.Name;
		}
	}
	return NAME_None;
}

bool SKspMenuScene::ScreenCentre(FName Name, FVector2D& Out) const
{
	UKspMenuScene* S = Scene.Get();
	const FKspMenuLabel* Label = S ? S->FindLabel(Name) : nullptr;
	FVector2D Pixel;
	if (!Label || S->GetViewSize().X <= 0 || !S->Project(*Label, Label->HitBox.GetCenter(), Pixel))
	{
		return false;
	}
	Out = FVector2D(LastGeometry.LocalToAbsolute(Pixel * FVector2D(LastGeometry.GetLocalSize()) / FVector2D(S->GetViewSize())));
	return true;
}

void SKspMenuScene::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	LastGeometry = AllottedGeometry;
}

int32 SKspMenuScene::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	UKspMenuScene* S = Scene.Get();
	if (!S || !S->IsShown() || !S->Brush())
	{
		return LayerId;
	}
	// the capture leaves no alpha
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), S->Brush(),
		ESlateDrawEffect::NoBlending | ESlateDrawEffect::IgnoreTextureAlpha);
	if (S->GetViewSize().X <= 0)
	{
		return LayerId;
	}
	const FVector2D ToLocal = FVector2D(AllottedGeometry.GetLocalSize()) / FVector2D(S->GetViewSize());
	const FSlateRenderTransform& Render = AllottedGeometry.GetAccumulatedRenderTransform();
	for (const FKspMenuLabel& Label : S->GetLabels())
	{
		const float Alpha = S->Alpha(Label);
		FVector2D First;
		if (Alpha <= 0.0f || !Label.Picture || !S->Project(Label, FVector2D::ZeroVector, First))
		{
			continue;
		}
		FLinearColor Colour = !Label.bButton ? Label.Color : !Label.bEnabled ? FLinearColor(0.16f, 0.16f, 0.16f)
			: Label.Name == Pressed ? Label.Down : Label.Name == Hovered ? Label.Hover : Label.Color;
		Colour.A = Alpha;
		const FColor Tint = (Colour * InWidgetStyle.GetColorAndOpacityTint()).ToFColor(true);
		const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(Label.Brush);
		// in columns, so that the plane's perspective holds
		constexpr int32 Columns = 12;
		TArray<FSlateVertex> Vertices;
		TArray<SlateIndex> Indices;
		for (int32 C = 0; C <= Columns; ++C)
		{
			const float U = float(C) / Columns;
			const double X = FMath::Lerp(Label.TextBox.Min.X, Label.TextBox.Max.X, double(U));
			for (int32 Row = 0; Row < 2; ++Row)
			{
				FVector2D Pixel = First;
				S->Project(Label, FVector2D(X, Row == 0 ? Label.TextBox.Max.Y : Label.TextBox.Min.Y), Pixel);
				Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Render, FVector2f(Pixel * ToLocal), FVector2f(U, float(Row)), Tint));
			}
			if (C < Columns)
			{
				const SlateIndex B = SlateIndex(C * 2);
				Indices.Append({ B, SlateIndex(B + 2), SlateIndex(B + 3), B, SlateIndex(B + 3), SlateIndex(B + 1) });
			}
		}
		FSlateDrawElement::MakeCustomVerts(OutDrawElements, LayerId + 1, Handle, Vertices, Indices, nullptr, 0, 0);
	}
	return LayerId + 1;
}

FReply SKspMenuScene::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	// Slate repeats the pointer's place after every change of the layout; that must not take the entry chosen with the keys away
	if (MouseEvent.GetCursorDelta().IsNearlyZero() && !Hovered.IsNone())
	{
		return FReply::Unhandled();
	}
	Hovered = HitTest(MyGeometry, FVector2D(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition())));
	return FReply::Unhandled();
}

void SKspMenuScene::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	Hovered = NAME_None;
}

FReply SKspMenuScene::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	Pressed = HitTest(MyGeometry, FVector2D(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition())));
	PressedAt = FPlatformTime::Seconds();
	// the keys stay with the menu after a click beside the buttons
	return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::SetDirectly);
}

FReply SKspMenuScene::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || Pressed.IsNone())
	{
		return FReply::Unhandled();
	}
	const FName Was = Pressed;
	Pressed = NAME_None;
	// TextProButton3D.OnMouseUp: a tap when released on it soon enough
	if (HitTest(MyGeometry, FVector2D(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()))) == Was && FPlatformTime::Seconds() - PressedAt < TapSeconds)
	{
		// keeps this widget alive: the click may take the menu away
		const TSharedRef<SWidget> Self = AsShared();
		OnClicked.ExecuteIfBound(Was);
	}
	return FReply::Handled();
}

FReply SKspMenuScene::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	// MainMenu.MenuNavHandler
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Up || Key == EKeys::Down)
	{
		Navigate(Key == EKeys::Up ? -1 : 1);
		return FReply::Handled();
	}
	if ((Key == EKeys::Enter || Key == EKeys::SpaceBar) && !InKeyEvent.IsRepeat())
	{
		Accept();
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

void SKspMenuScene::Navigate(int32 Step)
{
	UKspMenuScene* S = Scene.Get();
	if (!S)
	{
		return;
	}
	TArray<const FKspMenuLabel*> Entries;
	for (const FKspMenuLabel& Label : S->GetLabels())
	{
		if (Label.bButton && Label.bEnabled && Label.Stage == S->GetStage())
		{
			Entries.Add(&Label);
		}
	}
	if (Entries.IsEmpty())
	{
		return;
	}
	Entries.Sort([](const FKspMenuLabel& A, const FKspMenuLabel& B) { return A.Position.Y > B.Position.Y; });
	const int32 At = Entries.IndexOfByPredicate([this](const FKspMenuLabel* L) { return L->Name == Hovered; });
	Hovered = Entries[At == INDEX_NONE ? 0 : (At + Step + Entries.Num()) % Entries.Num()]->Name;
}

void SKspMenuScene::Accept()
{
	UKspMenuScene* S = Scene.Get();
	const FKspMenuLabel* Label = S ? S->FindLabel(Hovered) : nullptr;
	if (Label && Label->bEnabled && Label->Stage == S->GetStage())
	{
		const TSharedRef<SWidget> Self = AsShared();
		OnClicked.ExecuteIfBound(Hovered);
	}
}
