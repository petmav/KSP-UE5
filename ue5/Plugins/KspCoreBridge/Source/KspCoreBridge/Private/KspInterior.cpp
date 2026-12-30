#include "KspInterior.h"

#include "KspCoreBridge.h"
#include "KspSim.h"

#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_interior.h"

namespace
{
	FString Text(const char* Utf8)
	{
		return Utf8 ? FString(UTF8_TO_TCHAR(Utf8)) : FString();
	}

	FVector Position(const float* V) { return FKspAxis::PositionToUe(FVector(V[0], V[1], V[2])); }
	FQuat Rotation(const float* V) { return FKspAxis::RotationToUe(FQuat(V[0], V[1], V[2], V[3])).GetNormalized(); }
	FVector Scale(const float* V) { return FKspAxis::DirectionToUe(FVector(V[0], V[1], V[2])); }
	FTransform Place(const float* P, const float* R, const float* S) { return FTransform(Rotation(R), Position(P), Scale(S)); }

	void Submit(kspcore_sim* Handle, int32 Kind, int32 I0 = 0, int32 I1 = 0, double D0 = 0.0, double D1 = 0.0, const char* TextValue = nullptr)
	{
		if (!Handle)
		{
			return;
		}
		FKspFpGuard Guard;
		kspcore_command Command;
		FMemory::Memzero(Command);
		Command.struct_size = sizeof(Command);
		Command.kind = Kind;
		Command.i0 = I0;
		Command.i1 = I1;
		Command.d0 = D0;
		Command.d1 = D1;
		Command.text = TextValue;
		kspcore_commands_submit(Handle, &Command, 1);
	}

	/** The getter's rows, by their struct_size. */
	template <class T, class F>
	void Rows(kspcore_sim* Handle, size_t (*Get)(kspcore_sim*, const T**), F&& Each)
	{
		if (!Handle)
		{
			return;
		}
		FKspFpGuard Guard;
		const T* First = nullptr;
		const size_t Num = Get(Handle, &First);
		const uint8* At = reinterpret_cast<const uint8*>(First);
		for (size_t I = 0; I < Num; ++I, At += First->struct_size)
		{
			Each(*reinterpret_cast<const T*>(At));
		}
	}
}

bool FKspInterior::State(const FKspSim& Sim, FKspInteriorState& Out)
{
	Out = FKspInteriorState();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_interior_state S;
	FMemory::Memzero(S);
	S.struct_size = sizeof(S);
	if (kspcore_interior_get_state(Sim.Handle, &S) != 1)
	{
		return false;
	}
	Out.bRequested = S.requested != 0;
	Out.CameraMode = S.camera_mode;
	Out.ActivePartId = S.active_part_id;
	Out.Kerbal = Text(S.kerbal);
	Out.bCameraValid = S.camera_valid != 0;
	if (Out.bCameraValid)
	{
		Out.Camera = FTransform(Rotation(S.camera_rotation), Position(S.camera_position));
		Out.Fov = S.camera_fov;
		Out.NearClip = S.near_clip * float(FKspAxis::CmPerMetre);
	}
	return true;
}

void FKspInterior::Models(const FKspSim& Sim, TArray<FKspInteriorModel>& Out)
{
	Out.Reset();
	Rows<kspcore_interior_model>(Sim.Handle, &kspcore_interior_models_get, [&Out](const kspcore_interior_model& M)
	{
		FKspInteriorModel& O = Out.AddDefaulted_GetRef();
		O.PartId = M.part_id;
		O.Name = Text(M.name);
		O.Root = Place(M.position, M.rotation, M.scale);
		O.Holder = FTransform(FQuat::Identity, Position(M.model_position), Scale(M.model_scale));
		O.bVisible = M.visible != 0;
	});
}

void FKspInterior::Meshes(const FKspSim& Sim, TArray<FKspInteriorMesh>& Out)
{
	Out.Reset();
	Rows<kspcore_interior_mesh>(Sim.Handle, &kspcore_interior_meshes_get, [&Out](const kspcore_interior_mesh& M)
	{
		FKspInteriorMesh& O = Out.AddDefaulted_GetRef();
		O.Model = M.model;
		O.Prop = M.prop;
		O.Url = Text(M.url);
		O.Parent = Text(M.parent);
		O.Local = Place(M.position, M.rotation, M.scale);
		TArray<FString> Swaps;
		Text(M.textures).ParseIntoArray(Swaps, TEXT(";"));
		for (const FString& Swap : Swaps)
		{
			const int32 At = Swap.FindLastCharByPredicate([](TCHAR C) { return C == TEXT(',') || C == TEXT(':'); });
			if (At != INDEX_NONE)
			{
				O.Textures.Emplace(Swap.Left(At).TrimStartAndEnd(), Swap.Mid(At + 1).TrimStartAndEnd());
			}
		}
	});
}

void FKspInterior::Props(const FKspSim& Sim, TArray<FKspInteriorProp>& Out)
{
	Out.Reset();
	Rows<kspcore_interior_prop>(Sim.Handle, &kspcore_interior_props_get, [&Out](const kspcore_interior_prop& P)
	{
		FKspInteriorProp& O = Out.AddDefaulted_GetRef();
		O.Model = P.model;
		O.Prop = P.prop;
		O.Name = Text(P.name);
		O.bHasModel = P.has_model != 0;
		O.Local = Place(P.position, P.rotation, P.scale);
	});
}

void FKspInterior::Seats(const FKspSim& Sim, TArray<FKspInteriorSeat>& Out)
{
	Out.Reset();
	Rows<kspcore_interior_seat>(Sim.Handle, &kspcore_interior_seats_get, [&Out](const kspcore_interior_seat& S)
	{
		FKspInteriorSeat& O = Out.AddDefaulted_GetRef();
		O.Model = S.model;
		O.Seat = S.seat;
		O.Prop = S.prop;
		O.Transform = Text(S.transform);
		O.PortraitCamera = Text(S.portrait_camera);
		O.Crew = Text(S.crew);
		O.bSpawned = S.spawned != 0;
		O.bAllowHelmet = S.allow_helmet != 0;
		O.bFemale = S.female != 0;
		O.bVeteran = S.veteran != 0;
		O.Suit = S.suit;
		O.Offset = Position(S.kerbal_offset);
		O.Scale = Scale(S.kerbal_scale);
		O.PortraitOffset = Position(S.portrait_offset);
	});
}

void FKspInterior::Outputs(const FKspSim& Sim, TArray<FKspInteriorOutput>& Out)
{
	Out.Reset();
	Rows<kspcore_interior_output>(Sim.Handle, &kspcore_interior_outputs_get, [&Out](const kspcore_interior_output& S)
	{
		FKspInteriorOutput& O = Out.AddDefaulted_GetRef();
		O.Model = S.model;
		O.Prop = S.prop;
		O.Kind = S.kind;
		O.Target = Text(S.target);
		O.Base = Text(S.base);
		O.Text = Text(S.text);
		O.Font = Text(S.font);
		O.Align = Text(S.align);
		if (S.kind == KspIvaOutput::RotateFromInitial || S.kind == KspIvaOutput::LocalRotation)
		{
			O.Rotation = Rotation(S.v);
		}
		else if (S.kind == KspIvaOutput::LocalPosition)
		{
			O.Position = Position(S.v);
		}
		else
		{
			O.Color = FLinearColor(S.v[0], S.v[1], S.v[2], S.v[3]);
		}
		O.Value = S.value;
		O.bActive = S.active != 0;
		O.bWrapping = S.wrapping != 0;
	});
}

void FKspInterior::Buttons(const FKspSim& Sim, TArray<FKspInteriorButton>& Out)
{
	Out.Reset();
	Rows<kspcore_interior_button>(Sim.Handle, &kspcore_interior_buttons_get, [&Out](const kspcore_interior_button& B)
	{
		FKspInteriorButton& O = Out.AddDefaulted_GetRef();
		O.Id = B.id;
		O.Model = B.model;
		O.Prop = B.prop;
		O.Target = Text(B.target);
		O.bTaps = B.taps != 0;
		O.bDoubleTaps = B.double_taps != 0;
		O.bDrags = B.drags != 0;
		O.bHasBox = B.has_box != 0;
		if (O.bHasBox)
		{
			const FVector Centre = Position(B.box_center), Half = Position(B.box_size).GetAbs() * 0.5;
			O.Box = FBox(Centre - Half, Centre + Half);
		}
	});
}

FString FKspInterior::ModelFile(const FString& Url)
{
	FKspFpGuard Guard;
	return Text(kspcore_game_model_file(TCHAR_TO_UTF8(*Url)));
}

void FKspInterior::Open(FKspSim& Sim) { Submit(Sim.Handle, KSPCORE_CMD_IVA_OPEN); }
void FKspInterior::Exit(FKspSim& Sim) { Submit(Sim.Handle, KSPCORE_CMD_IVA_EXIT); }
void FKspInterior::Next(FKspSim& Sim) { Submit(Sim.Handle, KSPCORE_CMD_IVA_NEXT); }

void FKspInterior::Button(FKspSim& Sim, int32 Id, int32 Phase, double DragX, double DragY)
{
	Submit(Sim.Handle, KSPCORE_CMD_IVA_BUTTON, Id, Phase, DragX, DragY);
}

void FKspInterior::Eye(FKspSim& Sim, const FVector3f& Unity, bool bFemaleOnly)
{
	const FString Value = FString::Printf(TEXT("%.9g,%.9g,%.9g"), Unity.X, Unity.Y, Unity.Z);
	Submit(Sim.Handle, KSPCORE_CMD_IVA_EYE, bFemaleOnly ? 1 : 0, 0, 0.0, 0.0, TCHAR_TO_UTF8(*Value));
}

void FKspInterior::CameraLimits(FKspSim& Sim, TConstArrayView<float> Values)
{
	if (Values.Num() != 8)
	{
		return;
	}
	const FString Value = FString::Printf(TEXT("%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g"), Values[0], Values[1], Values[2], Values[3],
		Values[4], Values[5], Values[6], Values[7]);
	Submit(Sim.Handle, KSPCORE_CMD_IVA_CAMERA_LIMITS, 0, 0, 0.0, 0.0, TCHAR_TO_UTF8(*Value));
}
