#include "KspEvaAssets.h"

#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "KspEva.h"
#include "KspPartAssets.h"
#include "KspShell.h"
#include "KspShuriken.h"
#include "KspTexture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace KspEvaAssetsLocal
{
	/** Metres the flag's plane is moved out: its shader draws with "Offset -6, -2" (ue5/Tools/extract_eva_models.py's shader record). */
	constexpr float FlagLift = 0.002f;

	std::string Std(const FString& Text)
	{
		return std::string(TCHAR_TO_UTF8(*Text));
	}

	TSharedPtr<FJsonObject> ReadJson(const FString& File)
	{
		FString Text;
		TSharedPtr<FJsonObject> Out;
		if (!FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Out))
		{
			return nullptr;
		}
		return Out;
	}

	int32 Int(const FJsonObject& Object, const TCHAR* Field)
	{
		return int32(Object.GetNumberField(Field));
	}

	KspEva::FVec Vec(const TArray<TSharedPtr<FJsonValue>>& A)
	{
		return { float(A[0]->AsNumber()), float(A[1]->AsNumber()), float(A[2]->AsNumber()) };
	}

	/** The 4-byte numbers of a file at an offset; empty when the file ends before. */
	template <class T>
	TArray<T> Slice(const TArray<uint8>& Bytes, int64 Offset, int64 Num)
	{
		static_assert(sizeof(T) == 4);
		TArray<T> Out;
		if (Offset >= 0 && Num >= 0 && Offset + Num * 4 <= Bytes.Num())
		{
			Out.SetNumUninitialized(Num);
			FMemory::Memcpy(Out.GetData(), Bytes.GetData() + Offset, Num * 4);
		}
		return Out;
	}

	/** (r, g, b, a) of a JSON array. */
	FLinearColor Colour(const TArray<TSharedPtr<FJsonValue>>& A)
	{
		return FLinearColor(float(A[0]->AsNumber()), float(A[1]->AsNumber()), float(A[2]->AsNumber()), A.Num() > 3 ? float(A[3]->AsNumber()) : 1.0f);
	}

	/** The vertices of In moved by M (Unreal's frame), appended to Out as a section of its own. */
	void Append(const FKspMeshData& In, const KspEva::FAffine& M, int32 Surface, float Lift, FKspMeshData& Out)
	{
		const KspEva::FAffine Back = KspEva::Inverse(M);
		// normals turn with the inverse transposed
		auto Turn = [&Back](const FVector3f& N)
		{
			return FVector3f(Back.M[0][0] * N.X + Back.M[1][0] * N.Y + Back.M[2][0] * N.Z, Back.M[0][1] * N.X + Back.M[1][1] * N.Y + Back.M[2][1] * N.Z,
				Back.M[0][2] * N.X + Back.M[1][2] * N.Y + Back.M[2][2] * N.Z).GetSafeNormal();
		};
		auto Along = [&M](const FVector4f& T)
		{
			return FVector3f(M.M[0][0] * T.X + M.M[0][1] * T.Y + M.M[0][2] * T.Z, M.M[1][0] * T.X + M.M[1][1] * T.Y + M.M[1][2] * T.Z,
				M.M[2][0] * T.X + M.M[2][1] * T.Y + M.M[2][2] * T.Z).GetSafeNormal();
		};
		const float Det = M.M[0][0] * (M.M[1][1] * M.M[2][2] - M.M[1][2] * M.M[2][1]) - M.M[0][1] * (M.M[1][0] * M.M[2][2] - M.M[1][2] * M.M[2][0])
			+ M.M[0][2] * (M.M[1][0] * M.M[2][1] - M.M[1][1] * M.M[2][0]);
		const bool bMirrored = Det < 0.0f;   // Unity turns the culling round for such an object
		const uint32 Base = uint32(Out.Positions.Num());
		for (int32 V = 0; V < In.Positions.Num(); ++V)
		{
			const KspEva::FVec P = KspEva::Mul(M, KspEva::FVec{ In.Positions[V].X, In.Positions[V].Y, In.Positions[V].Z });
			const FVector3f N = Turn(In.Normals[V]);
			Out.Positions.Add(FVector3f(P.X, P.Y, P.Z) + N * (Lift * 100.0f));
			Out.Normals.Add(N);
			Out.Tangents.Add(FVector4f(Along(In.Tangents[V]), bMirrored ? -In.Tangents[V].W : In.Tangents[V].W));
			Out.UV0.Add(In.UV0[V]);
		}
		// one section per surface: the pieces on one object have few materials
		FKspMeshSection* Section = Out.Sections.FindByPredicate([Surface](const FKspMeshSection& S) { return S.Material == Surface; });
		if (!Section)
		{
			Section = &Out.Sections.AddDefaulted_GetRef();
			Section->Material = Surface;
		}
		for (const FKspMeshSection& From : In.Sections)
		{
			for (int32 I = 0; I + 2 < From.Indices.Num(); I += 3)
			{
				Section->Indices.Append({ Base + From.Indices[I], Base + From.Indices[I + (bMirrored ? 2 : 1)], Base + From.Indices[I + (bMirrored ? 1 : 2)] });
			}
		}
	}
}
using namespace KspEvaAssetsLocal;

UKspEvaAssets::UKspEvaAssets() = default;
UKspEvaAssets::~UKspEvaAssets() = default;

void UKspEvaAssets::Miss(const FString& What, const TCHAR* Why)
{
	bool bSeen = false;
	Missing.Add(What, &bSeen);
	if (!bSeen)
	{
		UE_LOG(LogKspShell, Warning, TEXT("kerbals outside: %s %s"), *What, Why);
	}
}

const FString& UKspEvaAssets::GetFolder()
{
	IsAvailable();
	return Folder;
}

bool UKspEvaAssets::IsAvailable()
{
	if (!bTried)
	{
		bTried = true;
		Folder = Directory.IsEmpty() ? FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("GameAssets"), TEXT("eva"))) : Directory;
		bLoaded = Load();
		if (!bLoaded)
		{
			UE_LOG(LogKspShell, Warning, TEXT("kerbals outside: no models below %s: kerbals are not drawn (ue5/Tools/extract_eva_models.py)"), *Folder);
		}
	}
	return bLoaded;
}

TArray<FString> UKspEvaAssets::PartNames()
{
	TArray<FString> Out;
	IsAvailable();
	PartFiles.GetKeys(Out);
	Out.Sort();
	return Out;
}

bool UKspEvaAssets::Load()
{
	const TSharedPtr<FJsonObject> Index = ReadJson(FPaths::Combine(Folder, TEXT("models.json")));
	const TSharedPtr<FJsonObject> Table = Index ? ReadJson(FPaths::Combine(Folder, TEXT("clips.json"))) : nullptr;
	if (!Table || Index->GetStringField(TEXT("schema")) != TEXT("ksp-ue5-eva-models/1"))
	{
		return false;
	}
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(Folder, Table->GetStringField(TEXT("binary")))))
	{
		return false;
	}
	Clips = KspEva::FClips();
	const TArray<float> Keys = Slice<float>(Bytes, 0, Bytes.Num() / 4);
	Clips.Keys.assign(Keys.GetData(), Keys.GetData() + Keys.Num());
	for (const TSharedPtr<FJsonValue>& Path : Table->GetArrayField(TEXT("paths")))
	{
		Clips.Paths.push_back(Std(Path->AsString()));
	}
	for (const TSharedPtr<FJsonValue>& Value : Table->GetArrayField(TEXT("clips")))
	{
		const FJsonObject& C = *Value->AsObject();
		KspEva::FClip Clip;
		Clip.Name = Std(C.GetStringField(TEXT("name")));
		Clip.Length = float(C.GetNumberField(TEXT("length")));
		Clip.WrapMode = Int(C, TEXT("wrapMode"));
		const int32 Num = Int(C, TEXT("curveCount")), First = Int(C, TEXT("keysOffset")) / 4;
		const TArray<uint32> Rows = Slice<uint32>(Bytes, int64(C.GetNumberField(TEXT("tableOffset"))), int64(Num) * 4);
		for (int32 R = 0; R + 3 < Rows.Num(); R += 4)
		{
			KspEva::FCurve Curve;
			Curve.Path = int(Rows[R]);
			Curve.Kind = int(Rows[R + 1]);
			Curve.First = First + int(Rows[R + 2]);
			Curve.NumKeys = int(Rows[R + 3]);
			if (Curve.Path >= int(Clips.Paths.size()) || int64(Curve.First) + int64(Curve.NumKeys) * (Curve.Kind == 0 ? 13 : 10) > Keys.Num())
			{
				Miss(TEXT("clips.bin"), TEXT("does not fit clips.json"));
				return false;
			}
			Clip.Curves.push_back(Curve);
		}
		Clips.Clips.push_back(MoveTemp(Clip));
	}
	for (const auto& Part : Index->GetObjectField(TEXT("parts"))->Values)
	{
		PartFiles.Add(FString(Part.Key), Part.Value->AsString());
	}
	for (const TSharedPtr<FJsonValue>& Value : Index->GetArrayField(TEXT("combos")))
	{
		const FJsonObject& C = *Value->AsObject();
		FCombo Combo;
		C.TryGetStringField(TEXT("suit"), Combo.Suit);
		C.TryGetStringField(TEXT("normal"), Combo.Normal);
		Combos.Add(C.GetStringField(TEXT("name")), Combo);
	}
	Particles = MakeUnique<FKspParticleLibrary>();
	FString Error;
	if (!Particles->Load(FPaths::Combine(Folder, TEXT("particles.json")), Error))
	{
		Miss(TEXT("particles.json"), *Error);
		Particles.Reset();
	}
	return PartFiles.Num() > 0;
}

// ---- models ---------------------------------------------------------------------------------------------------------------

const FKspEvaModel* UKspEvaAssets::GetModel(const FString& Part, UKspPartAssets& Assets)
{
	if (!IsAvailable())
	{
		return nullptr;
	}
	if (const TUniquePtr<FKspEvaModel>* Found = Models.Find(Part))
	{
		return Found->Get();
	}
	TUniquePtr<FKspEvaModel>& Slot = Models.Add(Part);
	const FString* File = PartFiles.Find(Part);
	if (!File)
	{
		Miss(Part, TEXT("is not among the extracted kerbals: it is not drawn"));
		return nullptr;
	}
	const double Before = FPlatformTime::Seconds();
	Slot = LoadModel(Part, *File, Assets);
	if (Slot)
	{
		UE_LOG(LogKspShell, Log, TEXT("kerbals outside: %s: %d objects, %d clips, %d pieces, %d skinned meshes, %d nozzles, read in %.0f ms"), *Part,
			int32(Slot->Rig.Nodes.size()), int32(Slot->Rig.States.size()), Slot->Pieces.Num(), Slot->Skins.Num(), Slot->Nozzles.Num(),
			(FPlatformTime::Seconds() - Before) * 1000.0);
	}
	return Slot.Get();
}

bool UKspEvaAssets::LoadMesh(const FString& File, FKspMeshData& Out)
{
	const FString Path = FPaths::Combine(Folder, File);
	const TSharedPtr<FJsonObject> Info = ReadJson(Path);
	TArray<uint8> Bytes;
	if (!Info || !FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(FPaths::GetPath(Path), Info->GetStringField(TEXT("binary")))))
	{
		Miss(File, TEXT("cannot be read"));
		return false;
	}
	const int32 Count = Int(*Info, TEXT("vertexCount"));
	const TSharedPtr<FJsonObject> Arrays = Info->GetObjectField(TEXT("arrays"));
	auto Floats = [&](const TCHAR* Name, int32 Components)
	{
		const TSharedPtr<FJsonObject>* A = nullptr;
		return Arrays->TryGetObjectField(Name, A) && Int(**A, TEXT("components")) == Components
			? Slice<float>(Bytes, int64((*A)->GetNumberField(TEXT("offset"))), int64(Count) * Components)
			: TArray<float>();
	};
	const TArray<float> P = Floats(TEXT("position"), 3), N = Floats(TEXT("normal"), 3), T = Floats(TEXT("tangent"), 4), U = Floats(TEXT("uv0"), 2);
	const TArray<uint32> I = Slice<uint32>(Bytes, int64(Info->GetNumberField(TEXT("indexOffset"))), int64(Info->GetNumberField(TEXT("indexCount"))));
	if (P.IsEmpty() || N.IsEmpty() || T.IsEmpty() || U.IsEmpty() || I.IsEmpty())
	{
		Miss(File, TEXT("lacks one of its arrays"));
		return false;
	}
	for (int32 V = 0; V < Count; ++V)
	{
		Out.Positions.Add(FVector3f(P[V * 3 + 2], P[V * 3], P[V * 3 + 1]) * 100.0f);
		Out.Normals.Add(FVector3f(N[V * 3 + 2], N[V * 3], N[V * 3 + 1]));
		Out.Tangents.Add(FVector4f(T[V * 4 + 2], T[V * 4], T[V * 4 + 1], T[V * 4 + 3]));
		Out.UV0.Add(FVector2f(U[V * 2], U[V * 2 + 1]));
	}
	for (const TSharedPtr<FJsonValue>& Value : Info->GetArrayField(TEXT("submeshes")))
	{
		const FJsonObject& Sub = *Value->AsObject();
		const int64 First = int64(Sub.GetNumberField(TEXT("firstIndex"))), Num = int64(Sub.GetNumberField(TEXT("indexCount")));
		const uint32 Base = uint32(Sub.GetNumberField(TEXT("baseVertex")));
		FKspMeshSection& Section = Out.Sections.AddDefaulted_GetRef();
		for (int64 K = First; K + 2 < First + Num && K + 2 < I.Num(); K += 3)
		{
			const uint32 A = I[K] + Base, B = I[K + 1] + Base, C = I[K + 2] + Base;
			if (A < uint32(Count) && B < uint32(Count) && C < uint32(Count))
			{
				Section.Indices.Append({ A, C, B });   // Unity's front faces are clockwise
			}
		}
	}
	return true;
}

TUniquePtr<FKspEvaModel> UKspEvaAssets::LoadModel(const FString& Part, const FString& File, UKspPartAssets& Assets)
{
	const TSharedPtr<FJsonObject> Doc = ReadJson(FPaths::Combine(Folder, File));
	if (!Doc || Doc->GetStringField(TEXT("schema")) != TEXT("ksp-ue5-eva-part/1"))
	{
		Miss(File, TEXT("cannot be read"));
		return nullptr;
	}
	TUniquePtr<FKspEvaModel> Out = MakeUnique<FKspEvaModel>();
	Out->Part = Part;
	KspEva::FRig& Rig = Out->Rig;

	// ---- the objects and who follows whom
	for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("nodes")))
	{
		const FJsonObject& N = *Value->AsObject();
		KspEva::FNode Node;
		Node.Name = Std(N.GetStringField(TEXT("name")));
		Node.Parent = Int(N, TEXT("parent"));
		Node.bActive = N.GetBoolField(TEXT("active"));
		Node.Tag = Std(N.GetStringField(TEXT("tag")));
		Node.Rest.Position = Vec(N.GetArrayField(TEXT("position")));
		const TArray<TSharedPtr<FJsonValue>>& Q = N.GetArrayField(TEXT("rotation"));
		Node.Rest.Rotation = { float(Q[0]->AsNumber()), float(Q[1]->AsNumber()), float(Q[2]->AsNumber()), float(Q[3]->AsNumber()) };
		Node.Rest.Scale = Vec(N.GetArrayField(TEXT("scale")));
		Rig.Nodes.push_back(Node);
	}
	const int32 NumNodes = int32(Rig.Nodes.size());
	for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("tracks")))
	{
		const FJsonObject& T = *Value->AsObject();
		KspEva::FTrack Track;
		Track.Node = Int(T, TEXT("node"));
		Track.Target = Int(T, TEXT("target"));
		Track.bKeepInitialOffset = T.GetBoolField(TEXT("keepInitialOffset"));
		Rig.Tracks.push_back(Track);
	}
	Rig.Build();
	for (const auto& Role : Doc->GetObjectField(TEXT("roles"))->Values)
	{
		Out->Roles.Add(FString(Role.Key), int32(Role.Value->AsNumber()));
	}

	// ---- the clips: KerbalAnimationManager.setupAnimation; a later field of the same clip adds to the earlier
	const TArray<TSharedPtr<FJsonValue>>& Setups = Doc->GetArrayField(TEXT("states"));
	for (const auto& Entry : Doc->GetObjectField(TEXT("clips"))->Values)
	{
		const FString Name(Entry.Key);
		KspEva::FState State;
		State.Name = Std(Name);
		State.Clip = int(Entry.Value->AsNumber());
		for (const TSharedPtr<FJsonValue>& Value : Setups)
		{
			const FJsonObject& A = *Value->AsObject();
			const FString Base = A.GetStringField(TEXT("animationName"));
			if (!Name.Equals(Base, ESearchCase::CaseSensitive) && !(A.GetBoolField(TEXT("hasJpVariant")) && Name.Equals(TEXT("jp_") + Base, ESearchCase::CaseSensitive)))
			{
				continue;
			}
			State.Layer = Int(A, TEXT("layer"));
			State.WrapMode = Int(A, TEXT("wrapMode"));
			State.bAdditive = Int(A, TEXT("blendMode")) == 1;
			for (const TSharedPtr<FJsonValue>& M : A.GetArrayField(TEXT("mixing")))
			{
				State.AddMixing(Rig.Nodes, Int(*M->AsObject(), TEXT("node")), M->AsObject()->GetBoolField(TEXT("recursive")));
			}
		}
		// the instructors (WP-UE-57) carry their Animation component on a model below the root: the clips' paths count from there
		Doc->TryGetNumberField(TEXT("animationRoot"), State.Root);
		Out->LostCurves += Rig.Bind(State, Clips);
		Out->StateOfClip.Add(Name, int32(Rig.States.size()));
		Rig.States.push_back(MoveTemp(State));
	}

	// ---- what is shown and hidden as a whole (the objects of KerbalEVA's fields)
	TArray<uint32> Switch;
	Switch.SetNumZeroed(NumNodes);
	const TPair<const TCHAR*, uint32> Switches[] = {
		{ TEXT("JetpackTransform"), KspEvaPack::Jetpack }, { TEXT("BackpackTransform"), KspEvaPack::Backpack },
		{ TEXT("BackpackStTransform"), KspEvaPack::BackpackAlone }, { TEXT("StorageTransform"), KspEvaPack::Storage },
		{ TEXT("StorageSlimTransform"), KspEvaPack::StorageSlim }, { TEXT("ChuteJetpackTransform"), KspEvaPack::ChuteJetpack },
		{ TEXT("ChuteStTransform"), KspEvaPack::ChuteAlone }, { TEXT("ChuteContainerTransform"), KspEvaPack::ChuteContainer },
		{ TEXT("helmetTransform"), KspEvaShow::Helmet }, { TEXT("neckRingTransform"), KspEvaShow::NeckRing }, { TEXT("headLamp"), KspEvaShow::Lamp },
		{ TEXT("headTransform"), KspEvaShow::Head },
	};
	for (const TPair<const TCHAR*, uint32>& S : Switches)
	{
		const int32 Node = Out->Roles.FindRef(S.Key, INDEX_NONE);
		if (Switch.IsValidIndex(Node))
		{
			Switch[Node] |= S.Value;
		}
	}
	auto NeedsOf = [&](int32 Node, bool& bHidden)
	{
		uint32 Needs = 0;
		for (int32 At = Node; At > 0; At = Rig.Nodes[At].Parent)   // the root itself is switched on when the kerbal is made
		{
			Needs |= Switch[At];
			bHidden |= !Rig.Nodes[At].bActive && !Switch[At];
		}
		return Needs;
	};
	for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("chutes")))
	{
		const FJsonObject& C = *Value->AsObject();
		FKspEvaChuteModel Chute;
		Chute.Node = Int(C, TEXT("node"));
		bool bHidden = false;
		Chute.Needs = NeedsOf(Chute.Node, bHidden);
		auto Clip = [&](const TCHAR* Name, KspEva::FState& State, float& Length)
		{
			int32 Number = INDEX_NONE;
			if (C.GetObjectField(TEXT("clips"))->TryGetNumberField(Name, Number) && Number >= 0 && Number < int32(Clips.Clips.size()))
			{
				State.Name = Std(Name);
				State.Clip = Number;
				State.Root = Chute.Node;
				State.WrapMode = KspEva::WrapClampForever;   // ModuleParachute plays it once, and nothing moves the canopy afterwards
				Out->LostCurves += Rig.Bind(State, Clips);
				Length = Clips.Clips[Number].Length;
			}
			else
			{
				Miss(Part + TEXT(" ") + Name, TEXT("is not a clip of the parachute"));
			}
		};
		// kerbalEVA.cfg, ModuleEvaChute: semiDeployedAnimation, fullyDeployedAnimation, canopyName
		Clip(TEXT("semiDeploySmall"), Chute.Semi, Chute.SemiLength);
		Clip(TEXT("fullyDeploySmall"), Chute.Full, Chute.FullLength);
		for (int32 Node = Chute.Node + 1; Node < NumNodes && Chute.Canopy == INDEX_NONE; ++Node)
		{
			int32 At = Node;
			while (At > Chute.Node)
			{
				At = Rig.Nodes[At].Parent;
			}
			if (At == Chute.Node && Rig.Nodes[Node].Name == "canopy")
			{
				Chute.Canopy = Node;
			}
		}
		if (Chute.Canopy != INDEX_NONE)
		{
			Switch[Chute.Canopy] |= KspEvaShow::Canopy << Out->Chutes.Num();
		}
		Out->Chutes.Add(MoveTemp(Chute));
	}

	// ---- which objects move: those of a clip's curves, those that follow another, and the canopies
	TArray<bool> Moves;
	Moves.SetNumZeroed(NumNodes);
	auto Mark = [&Moves](const KspEva::FState& State)
	{
		for (int Target : State.Targets)
		{
			if (Target >= 0)
			{
				Moves[Target] = true;
			}
		}
	};
	for (const KspEva::FState& State : Rig.States)
	{
		Mark(State);
	}
	for (const FKspEvaChuteModel& Chute : Out->Chutes)
	{
		Mark(Chute.Semi);
		Mark(Chute.Full);
		if (Chute.Canopy != INDEX_NONE)
		{
			Moves[Chute.Canopy] = true;
		}
	}
	for (const KspEva::FTrack& Track : Rig.Tracks)
	{
		Moves[Track.Node] = true;
	}

	// ---- the drawn objects
	auto SurfaceOf = [&Out](const FKspEvaSurface& Surface)
	{
		const int32 Found = Out->Surfaces.Find(Surface);
		return Found != INDEX_NONE ? Found : Out->Surfaces.Add(Surface);
	};
	struct FJoined
	{
		FKspEvaPiece Piece;
		FKspMeshData Mesh;
	};
	TArray<FJoined> Joined;
	for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("renderers")))
	{
		const FJsonObject& R = *Value->AsObject();
		const int32 Node = Int(R, TEXT("node"));
		bool bHidden = false;
		const uint32 Needs = NeedsOf(Node, bHidden);
		if (bHidden)
		{
			++Out->HiddenRenderers;
			continue;
		}
		FKspEvaSurface Surface;
		const TArray<TSharedPtr<FJsonValue>>& Slots = R.GetArrayField(TEXT("materials"));
		if (Slots.IsEmpty() || !Slots[0]->TryGetString(Surface.Material))
		{
			continue;   // Unity draws a missing material in its error colour; none of the kerbals has one
		}
		FString Builtin;
		if (R.TryGetStringField(TEXT("builtin"), Builtin))
		{
			const FKspMaterialData* Material = LoadMaterial(Surface.Material);
			const FKspMaterialTexture* Main = Material ? Material->Textures.Find(TEXT("_MainTex")) : nullptr;
			if (Builtin == TEXT("Plane") && Main && !Main->Url.IsEmpty())
			{
				FKspEvaFlare& Flare = Out->Flares.AddDefaulted_GetRef();
				Flare.Node = Node;
				Flare.Texture = FPaths::Combine(Folder, Main->Url);
				Flare.Shader = Material->Shader;
			}
			else
			{
				Miss(Part + TEXT(" ") + Builtin, TEXT("is a built-in mesh that is not drawn"));
			}
			continue;
		}
		FKspMeshData Mesh;
		if (!LoadMesh(R.GetStringField(TEXT("mesh")), Mesh))
		{
			continue;
		}
		const bool bCast = Int(R, TEXT("castShadows")) != 0;
		uint32 Show = Needs;
		// KerbalEVA.SetNewTextures, SetDefaultTextures: the suit's texture on helmet, body and neck ring; the visor's own slides
		if (Node == Out->Roles.FindRef(TEXT("bodyMesh"), INDEX_NONE) || Node == Out->Roles.FindRef(TEXT("helmetMesh"), INDEX_NONE)
			|| Node == Out->Roles.FindRef(TEXT("neckringMesh"), INDEX_NONE))
		{
			Surface.Kind = FKspEvaSurface::EKind::Suit;
		}
		else if (Node == Out->Roles.FindRef(TEXT("VisorRenderer"), INDEX_NONE))
		{
			Surface.Kind = FKspEvaSurface::EKind::Visor;
		}
		else if (Rig.Nodes[Node].Tag == "FlagDecal")
		{
			// ModuleInventoryPart.cs:974, ModuleEvaChute.cs:94: the shader; FlagDecal.UpdateFlagTexture: the picture (FlagDecal.cs:97)
			Surface.Kind = FKspEvaSurface::EKind::Flag;
			Surface.Shader = TEXT("KSP/Scenery/Decal/Multiply");
			Show |= KspEvaShow::Flag;
		}
		else if (Needs & (KspEvaPack::Backpack | KspEvaPack::BackpackAlone | KspEvaPack::Storage | KspEvaPack::StorageSlim))
		{
			Surface.Shader = TEXT("KSP/Bumped Specular");   // ModuleInventoryPart.cs:957
		}
		const TArray<TSharedPtr<FJsonValue>>* BoneList = nullptr;
		TArray<int32> Bones;
		if (R.TryGetArrayField(TEXT("bones"), BoneList))
		{
			for (const TSharedPtr<FJsonValue>& Bone : *BoneList)
			{
				Bones.Add(int32(Bone->AsNumber()));
			}
		}
		int32 Carrier = Node;
		KspEva::FAffine ToCarrier;
		if (Bones.Num() > 0)
		{
			KspEva::FSkin Skin;
			const FString SkinFile = R.GetStringField(TEXT("skin"));
			TArray<uint8> Bytes;
			const int64 Num = Mesh.Positions.Num() * 4;
			const bool bRead = FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(Folder, SkinFile));
			const TArray<float> Weights = Slice<float>(Bytes, 0, Num), Binds = Slice<float>(Bytes, Num * 8, int64(Bones.Num()) * 16);
			const TArray<uint32> Numbers = Slice<uint32>(Bytes, Num * 4, Num);
			if (!bRead || Weights.IsEmpty() || Numbers.IsEmpty() || Binds.IsEmpty() || Numbers.ContainsByPredicate([&Bones](uint32 B) { return B >= uint32(Bones.Num()); }))
			{
				Miss(SkinFile, TEXT("does not fit its mesh"));
				continue;
			}
			Skin.NumVertices = Mesh.Positions.Num();
			Skin.Weights.assign(Weights.GetData(), Weights.GetData() + Weights.Num());
			Skin.Numbers.assign(Numbers.GetData(), Numbers.GetData() + Numbers.Num());
			Skin.Bones.assign(Bones.GetData(), Bones.GetData() + Bones.Num());
			Skin.Bind.resize(Bones.Num());
			for (int32 B = 0; B < Bones.Num(); ++B)
			{
				FMemory::Memcpy(Skin.Bind[B].M, &Binds[B * 16], sizeof(Skin.Bind[B].M));
			}
			if (Bones.Num() > 1)
			{
				FKspEvaSkin& Made = Out->Skins.AddDefaulted_GetRef();
				Made.Node = Node;
				Made.Needs = Show;
				Made.bCastShadows = bCast;
				Made.Surface = SurfaceOf(Surface);
				Made.Positions = Mesh.Positions;
				Made.Normals = Mesh.Normals;
				for (const FVector4f& T : Mesh.Tangents)
				{
					Made.Tangents.Add(FVector3f(T.X, T.Y, T.Z));
					Made.TangentFlips.Add(T.W < 0.0f);
				}
				for (const FVector2f& Uv : Mesh.UV0)
				{
					Made.Uv.Add(FVector2D(Uv));
				}
				for (const FKspMeshSection& Section : Mesh.Sections)
				{
					Made.Indices.Append(reinterpret_cast<const int32*>(Section.Indices.GetData()), Section.Indices.Num());
				}
				Made.Skin = MoveTemp(Skin);
				continue;
			}
			Carrier = Bones[0];
			ToCarrier = Skin.Bind[0];
		}
		// a mesh on one object: moved to the nearest object that moves, and joined with the others there
		while (Carrier > 0 && !Moves[Carrier])
		{
			ToCarrier = KspEva::Mul(KspEva::ToAffine(Rig.Nodes[Carrier].Rest), ToCarrier);
			Carrier = Rig.Nodes[Carrier].Parent;
		}
		FJoined* Into = Joined.FindByPredicate([&](const FJoined& J) { return J.Piece.Node == Carrier && J.Piece.Needs == Show && J.Piece.bCastShadows == bCast; });
		if (!Into)
		{
			Into = &Joined.AddDefaulted_GetRef();
			Into->Piece.Node = Carrier;
			Into->Piece.Needs = Show;
			Into->Piece.bCastShadows = bCast;
		}
		Append(Mesh, KspEva::ToUnreal(ToCarrier), SurfaceOf(Surface), Surface.Kind == FKspEvaSurface::EKind::Flag ? FlagLift : 0.0f, Into->Mesh);
	}
	for (FJoined& J : Joined)
	{
		J.Piece.Mesh = Assets.BuildStaticMesh(J.Mesh);
		for (const FKspMeshSection& Section : J.Mesh.Sections)
		{
			J.Piece.Surfaces.Add(Section.Material);
		}
		if (!J.Piece.Mesh)
		{
			Miss(Part + TEXT(" ") + UTF8_TO_TCHAR(Rig.Nodes[J.Piece.Node].Name.c_str()), TEXT("has a mesh that cannot be built"));
			continue;
		}
		Out->Pieces.Add(MoveTemp(J.Piece));
	}

	// ---- the lamp
	for (const TSharedPtr<FJsonValue>& Value : Doc->GetArrayField(TEXT("lights")))
	{
		const FJsonObject& L = *Value->AsObject();
		if (Int(L, TEXT("node")) != Out->Roles.FindRef(TEXT("headLamp"), INDEX_NONE) || Int(L, TEXT("type")) != 0 || !L.GetBoolField(TEXT("enabled")))
		{
			Miss(Part, TEXT("has a light that is not its lamp: it is not drawn"));
			continue;
		}
		Out->Lamp.Node = Int(L, TEXT("node"));
		Out->Lamp.Color = Colour(L.GetArrayField(TEXT("color")));
		Out->Lamp.Intensity = float(L.GetNumberField(TEXT("intensity")));
		Out->Lamp.Range = float(L.GetNumberField(TEXT("range")));
		Out->Lamp.Angle = float(L.GetNumberField(TEXT("spotAngle")));
		Out->Lamp.InnerAngle = float(L.GetNumberField(TEXT("innerSpotAngle")));
		Out->Lamp.bShadows = Int(L, TEXT("shadows")) != 0;
	}

	// ---- the jets
	const FJsonObject& Fx = *Doc->GetObjectField(TEXT("fx"));
	const FJsonObject& Values = *Fx.GetObjectField(TEXT("values"));
	Out->LinMinPower = float(Values.GetNumberField(TEXT("linFXMinPower")));
	Out->LinMaxPower = float(Values.GetNumberField(TEXT("linFXMaxPower")));
	Out->RotMinPower = float(Values.GetNumberField(TEXT("rotFXMinPower")));
	Out->RotMaxPower = float(Values.GetNumberField(TEXT("rotFXMaxPower")));
	const FJsonObject& Objects = *Fx.GetObjectField(TEXT("objects"));
	for (const auto& Group : Fx.GetObjectField(TEXT("groups"))->Values)
	{
		for (const TSharedPtr<FJsonValue>& Value : Group.Value->AsArray())
		{
			const int32 Node = int32(Value->AsNumber());
			FKspEvaNozzle* Nozzle = Out->Nozzles.FindByPredicate([Node](const FKspEvaNozzle& N) { return N.Node == Node; });
			if (!Nozzle)
			{
				FString Path;
				Objects.TryGetStringField(FString::FromInt(Node), Path);
				const FKspParticleDef* Def = Particles ? Particles->Find(Fx.GetStringField(TEXT("prefab")), Path) : nullptr;
				if (!Def || !Def->bSystem)
				{
					Miss(Part + TEXT(" ") + Path, TEXT("is a jet without a particle system"));
					continue;
				}
				Nozzle = &Out->Nozzles.AddDefaulted_GetRef();
				Nozzle->Node = Node;
				Nozzle->Def = Def;
			}
			Nozzle->Groups.AddUnique(FString(Group.Key));
		}
	}
	return Out;
}

// ---- materials ------------------------------------------------------------------------------------------------------------

const FKspMaterialData* UKspEvaAssets::LoadMaterial(const FString& File)
{
	if (const TUniquePtr<FKspMaterialData>* Found = MaterialData.Find(File))
	{
		return Found->Get();
	}
	TUniquePtr<FKspMaterialData>& Slot = MaterialData.Add(File);
	const TSharedPtr<FJsonObject> Info = ReadJson(FPaths::Combine(Folder, File));
	if (!Info)
	{
		Miss(File, TEXT("cannot be read"));
		return nullptr;
	}
	Slot = MakeUnique<FKspMaterialData>();
	Slot->Name = Info->GetStringField(TEXT("name"));
	Slot->Shader = Info->GetStringField(TEXT("shader"));
	for (const auto& Entry : Info->GetObjectField(TEXT("colors"))->Values)
	{
		Slot->Colors.Add(FName(FString(Entry.Key)), Colour(Entry.Value->AsArray()));
	}
	for (const auto& Entry : Info->GetObjectField(TEXT("floats"))->Values)
	{
		Slot->Scalars.Add(FName(FString(Entry.Key)), float(Entry.Value->AsNumber()));
	}
	for (const auto& Entry : Info->GetObjectField(TEXT("textures"))->Values)
	{
		const FJsonObject& T = *Entry.Value->AsObject();
		FKspMaterialTexture& Texture = Slot->Textures.Add(FName(FString(Entry.Key)));
		T.TryGetStringField(TEXT("texture"), Texture.Url);   // null: the game has none either
		const TArray<TSharedPtr<FJsonValue>>&Scale = T.GetArrayField(TEXT("scale")), &Offset = T.GetArrayField(TEXT("offset"));
		Texture.Scale = FVector2f(float(Scale[0]->AsNumber()), float(Scale[1]->AsNumber()));
		Texture.Offset = FVector2f(float(Offset[0]->AsNumber()), float(Offset[1]->AsNumber()));
	}
	return Slot.Get();
}

UTexture2D* UKspEvaAssets::LoadTexture(const FString& File, bool bNormalMap)
{
	if (File.IsEmpty())
	{
		return nullptr;
	}
	TObjectPtr<UTexture2D>& Slot = Textures.FindOrAdd(File + (bNormalMap ? TEXT("|normal") : TEXT("|colour")));
	if (!Slot)
	{
		Slot = KspTexture::LoadFile(FPaths::Combine(Folder, File), !bNormalMap, TA_Wrap, TA_Wrap);
		if (!Slot)
		{
			Miss(File, TEXT("cannot be read"));
		}
	}
	return Slot;
}

UMaterialInterface* UKspEvaAssets::GetMaterial(const FKspEvaSurface& Surface, const FKspEvaDress& Dress, UKspPartAssets& Assets)
{
	const FKspMaterialData* Plain = LoadMaterial(Surface.Material);
	if (!Plain)
	{
		return nullptr;
	}
	using EKind = FKspEvaSurface::EKind;
	FString Key = Surface.Material + TEXT("|") + Surface.Shader;
	if (Surface.Kind == EKind::Suit)
	{
		Key += TEXT("|") + Dress.Combo + TEXT("|") + Dress.SuitTexture + TEXT("|") + Dress.NormalTexture;
	}
	else if (Surface.Kind == EKind::Flag)
	{
		Key += TEXT("|") + Dress.FlagUrl;
	}
	if (const TObjectPtr<UMaterialInterface>* Found = Materials.Find(Key))
	{
		return *Found;
	}
	FKspMaterialData Data = *Plain;
	if (!Surface.Shader.IsEmpty())
	{
		Data.Shader = Surface.Shader;
	}
	UTexture2D* Main = nullptr;
	UTexture2D* Bump = nullptr;
	if (Surface.Kind == EKind::Suit)
	{
		// KerbalEVA.SetNewTextures (KerbalEVA.cs:1672) for a suit of the player's own, whose picture is stored the other way up, else
		// SetDefaultTextures (:1702), which leaves the prefab's textures when no combination has that name
		const bool bOwn = !Dress.SuitTexture.IsEmpty() || !Dress.NormalTexture.IsEmpty();
		const FCombo* Combo = Combos.Find(Dress.Combo);
		Main = Dress.SuitTexture.IsEmpty() ? nullptr : Assets.GetTexture(Dress.SuitTexture, false);
		Bump = Dress.NormalTexture.IsEmpty() ? nullptr : Assets.GetTexture(Dress.NormalTexture, true);
		Main = Main || !Combo ? Main : LoadTexture(Combo->Suit, false);
		Bump = Bump || !Combo ? Bump : LoadTexture(Combo->Normal, true);
		for (const TCHAR* Property : { TEXT("_MainTex"), TEXT("_BumpMap") })
		{
			Data.Textures.FindOrAdd(FName(Property)).Scale = FVector2f(1.0f, bOwn ? -1.0f : 1.0f);
		}
	}
	else if (Surface.Kind == EKind::Flag)
	{
		Main = Dress.FlagUrl.IsEmpty() ? nullptr : Assets.GetTexture(Dress.FlagUrl, false);
		if (!Main)
		{
			Materials.Add(Key, nullptr);   // the shader multiplies by a white picture then: nothing to see
			return nullptr;
		}
		Data.Colors.Remove(FName(TEXT("_Color")));   // KSP/Scenery/Decal/Multiply has no such property
	}
	UMaterialInstanceDynamic* Made = Assets.MakeMaterial(Data, [&](const TCHAR* Property, bool bNormalMap) -> UTexture2D*
	{
		if (UTexture2D* Own = bNormalMap ? (FCString::Strcmp(Property, TEXT("_BumpMap")) == 0 ? Bump : nullptr) : (FCString::Strcmp(Property, TEXT("_MainTex")) == 0 ? Main : nullptr))
		{
			return Own;
		}
		const FKspMaterialTexture* Slot = Data.Textures.Find(FName(Property));
		return Slot ? LoadTexture(Slot->Url, bNormalMap) : nullptr;
	});
	Materials.Add(Key, Made);
	return Made;
}
