#include "KspFx.h"

#include "KspCoreBridge.h"
#include "KspSim.h"

#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_fx.h"
#include "kspcore/kspcore_model.h"

static_assert(KspFxEmitterFlag::Emit == KSPCORE_FX_EMIT && KspFxEmitterFlag::Resolved == KSPCORE_FX_RESOLVED &&
	KspFxEmitterFlag::NodeHidden == KSPCORE_FX_NODE_HIDDEN && KspFxAudioFlag::Loop == KSPCORE_FX_AUDIO_LOOP &&
	KspFxAudioFlag::Legacy == KSPCORE_FX_AUDIO_LEGACY && KspFxEventKind::Burst == KSPCORE_FX_EVENT_BURST);
static_assert(KspFxEventKind::LegacyPlay == KSPCORE_FX_EVENT_LEGACY_PLAY && KspFxLegacyKind::Particle == KSPCORE_FX_LEGACY_PARTICLE &&
	KspFxLegacyKind::Light == KSPCORE_FX_LEGACY_LIGHT && KspFxLegacyFlag::Playing == KSPCORE_FX_LEGACY_PLAYING &&
	KspFxLegacyFlag::Detached == KSPCORE_FX_LEGACY_DETACHED && KspFxLegacyFlag::SizesWritten == KSPCORE_FX_LEGACY_SIZES_WRITTEN &&
	KspFxLegacyFlag::NodeHidden == KSPCORE_FX_LEGACY_NODE_HIDDEN);

// named: the module is compiled as one unit with the other bridge sources and their helpers
namespace KspFxBridge
{
	template <class T>
	T Sized()
	{
		T Value;
		FMemory::Memzero(Value);
		Value.struct_size = sizeof(T);
		return Value;
	}

	FVector Vec(const float* V) { return FVector(V[0], V[1], V[2]); }
	FLinearColor Col(const float* V) { return FLinearColor(V[0], V[1], V[2], V[3]); }

	FTransform Pose(const float* Position, const float* Rotation, const float* Scale)
	{
		return FTransform(FKspAxis::RotationToUe(FQuat(Rotation[0], Rotation[1], Rotation[2], Rotation[3])).GetNormalized(),
			FKspAxis::PositionToUe(Vec(Position)), FKspAxis::DirectionToUe(Vec(Scale)));
	}
}

using KspFxBridge::Col;
using KspFxBridge::Pose;

void FKspSim::ReadFx(FKspFxFrame& Out) const
{
	Out.Emitters.Reset();
	Out.Audio.Reset();
	Out.Events.Reset();
	Out.Legacy.Reset();
	Out.WorldShift = FVector::ZeroVector;
	Out.ShiftSeconds = 0.0;
	Out.ShipDensity = 0.0;
	FKspFpGuard Guard;
	const kspcore_fx_view* View = kspcore_fx(Handle);
	if (!View)
	{
		return;
	}
	Out.Emitters.Reserve(View->emitter_count);
	for (uint32 I = 0; I < View->emitter_count; ++I)
	{
		const kspcore_fx_emitter& E = View->emitters[I];
		FKspFxEmitter& O = Out.Emitters.AddDefaulted_GetRef();
		O.PartId = E.part_id;
		O.Id = E.emitter_id;
		O.Node = E.node;
		O.Flags = E.flags;
		O.Effect = UTF8_TO_TCHAR(E.effect_name);
		O.Index = E.emitter_index;
		O.Model = UTF8_TO_TCHAR(E.model);
		O.ModelFile = UTF8_TO_TCHAR(E.model_file);
		O.MinEmission = E.min_emission;
		O.MaxEmission = E.max_emission;
		O.MinEnergy = E.min_energy;
		O.MaxEnergy = E.max_energy;
		O.LocalVelocity = KspFxBridge::Vec(E.velocity);
		O.EmissionPower = E.emission_power;
		O.EnergyPower = E.energy_power;
		O.SpeedPower = E.speed_power;
		O.Local = Pose(E.local_position, E.local_rotation, E.local_scale);
	}
	Out.Audio.Reserve(View->audio_count);
	for (uint32 I = 0; I < View->audio_count; ++I)
	{
		const kspcore_fx_audio& A = View->audio[I];
		FKspFxAudio& O = Out.Audio.AddDefaulted_GetRef();
		O.PartId = A.part_id;
		O.SourceId = A.source_id;
		O.Node = A.node;
		O.Flags = A.flags;
		O.Clip = UTF8_TO_TCHAR(A.clip);
		O.ClipFile = UTF8_TO_TCHAR(A.clip_file);
		O.Volume = A.volume;
		O.Pitch = A.pitch;
		O.SpatialBlend = A.spatial_blend;
		O.MinDistance = A.min_distance;
		O.MaxDistance = A.max_distance;
		O.Plays = A.plays;
	}
	Out.Events.Reserve(View->event_count);
	for (uint32 I = 0; I < View->event_count; ++I)
	{
		const kspcore_fx_event& X = View->events[I];
		FKspFxEvent& O = Out.Events.AddDefaulted_GetRef();
		O.PartId = X.part_id;
		O.Kind = X.kind;
		O.EmitterIndex = X.emitter_index;
		O.SourceId = X.source_id;
		O.Effect = UTF8_TO_TCHAR(X.effect_name);
		O.Clip = UTF8_TO_TCHAR(X.clip);
		O.ClipFile = UTF8_TO_TCHAR(X.clip_file);
		O.Volume = X.volume;
		O.Pitch = X.pitch;
		O.MinDistance = X.min_distance;
		O.MaxDistance = X.max_distance;
	}
	Out.Legacy.Reserve(View->legacy_count);
	for (uint32 I = 0; I < View->legacy_count; ++I)
	{
		const kspcore_fx_legacy& L = View->legacy[I];
		FKspFxLegacy& O = Out.Legacy.AddDefaulted_GetRef();
		O.PartId = L.part_id;
		O.ObjectId = L.object_id;
		O.Kind = L.kind;
		O.Flags = L.flags;
		O.Node = L.node;
		O.Prefab = UTF8_TO_TCHAR(L.prefab);
		O.ObjectPath = UTF8_TO_TCHAR(L.object_path);
		O.Groups = UTF8_TO_TCHAR(L.groups);
		O.Local = Pose(L.local_position, L.local_rotation, L.local_scale);
		O.Power = L.power;
		O.StartSizeMin = L.start_size_min;
		O.StartSizeMax = L.start_size_max;
		O.StartLifetimeMin = L.start_lifetime_min;
		O.StartLifetimeMax = L.start_lifetime_max;
		O.Intensity = L.intensity;
		O.Plays = L.plays;
	}
	const double Shift[3] = { View->world_shift[0], View->world_shift[1], View->world_shift[2] };
	Out.WorldShift = FKspAxis::PositionToUe(FVector(Shift[0], Shift[1], Shift[2]));
	Out.ShiftSeconds = View->shift_seconds;
	Out.ShipDensity = View->ship_density;
}

bool FKspFxModels::Load(const FString& Path, const FString& ParentUrl, FKspEffectModel& Out, FString& OutError)
{
	Out = FKspEffectModel();
	FKspFpGuard Guard;
	struct FHandle
	{
		kspcore_model* Model = nullptr;
		~FHandle() { kspcore_model_release(Model); }
	} Handle;
	Handle.Model = kspcore_model_load_file(TCHAR_TO_UTF8(*Path), TCHAR_TO_UTF8(*ParentUrl));
	if (!Handle.Model)
	{
		OutError = UTF8_TO_TCHAR(kspcore_model_last_error());
		return false;
	}
	const kspcore_model* Model = Handle.Model;
	kspcore_model_particle_emitter E = KspFxBridge::Sized<kspcore_model_particle_emitter>();
	if (kspcore_model_get_particle_emitter(Model, 0, &E) != 1)
	{
		OutError = TEXT("no particle emitter");
		return false;
	}
	// the chain from the emitter node up to the model root; the root's position and rotation are replaced by the effect's
	for (int32 N = E.node; N >= 0;)
	{
		kspcore_model_node Node = KspFxBridge::Sized<kspcore_model_node>();
		if (kspcore_model_get_node(Model, N, &Node) != 1)
		{
			OutError = TEXT("bad node");
			return false;
		}
		FTransform Local = Pose(Node.position, Node.rotation, Node.scale);
		if (Node.parent < 0)
		{
			Local = FTransform(FQuat::Identity, FVector::ZeroVector, Local.GetScale3D());
		}
		Out.Chain = Out.Chain * Local;
		N = Node.parent;
	}
	Out.bEmit = E.emit != 0;
	Out.Shape = E.shape;
	Out.Shape3D = KspFxBridge::Vec(E.shape3d);
	Out.Shape2D = FVector2D(E.shape2d[0], E.shape2d[1]);
	Out.Shape1D = E.shape1d;
	Out.Color = Col(E.color);
	Out.bUseWorldSpace = E.use_world_space != 0;
	Out.MinSize = E.min_size;
	Out.MaxSize = E.max_size;
	Out.MinEnergy = E.min_energy;
	Out.MaxEnergy = E.max_energy;
	Out.MinEmission = E.min_emission;
	Out.MaxEmission = E.max_emission;
	Out.WorldVelocity = KspFxBridge::Vec(E.world_velocity);
	Out.LocalVelocity = KspFxBridge::Vec(E.local_velocity);
	Out.RndVelocity = KspFxBridge::Vec(E.rnd_velocity);
	Out.AngularVelocity = E.angular_velocity;
	Out.RndAngularVelocity = E.rnd_angular_velocity;
	Out.bRndRotation = E.rnd_rotation != 0;
	Out.bDoesAnimateColor = E.does_animate_color != 0;
	for (int32 K = 0; K < 5; ++K)
	{
		Out.ColorAnimation[K] = Col(E.color_animation[K]);
	}
	Out.SizeGrow = E.size_grow;
	Out.RndForce = KspFxBridge::Vec(E.rnd_force);
	Out.Force = KspFxBridge::Vec(E.force);
	Out.LengthScale = E.length_scale;
	Out.VelocityScale = E.velocity_scale;
	Out.MaxParticleSize = E.max_particle_size;
	Out.RenderMode = E.render_mode;
	Out.TileX = FMath::Max(1, E.uv_animation_x_tile);
	Out.TileY = FMath::Max(1, E.uv_animation_y_tile);

	// the material the Materials chunk gives this emitter: the model's material with the emitter's slot (PartReader.cs:1060)
	const int32 Slot = kspcore_model_particle_emitter_material(Model, 0);
	kspcore_model_material Material = KspFxBridge::Sized<kspcore_model_material>();
	if (Slot >= 0 && kspcore_model_get_material(Model, Slot, &Material) == 1)
	{
		Out.Shader = UTF8_TO_TCHAR(Material.shader_name);
		for (int32 P = 0; P < Material.property_count; ++P)
		{
			kspcore_model_property Property = KspFxBridge::Sized<kspcore_model_property>();
			if (kspcore_model_get_property(Model, Slot, P, &Property) != 1)
			{
				continue;
			}
			const FString Name = UTF8_TO_TCHAR(Property.name);
			if (Property.kind == KSPCORE_PROP_COLOR && Name == TEXT("_TintColor"))
			{
				Out.Tint = Col(Property.value);
			}
			else if (Property.kind == KSPCORE_PROP_TEXTURE && Name == TEXT("_MainTex"))
			{
				kspcore_model_texture Texture = KspFxBridge::Sized<kspcore_model_texture>();
				if (kspcore_model_get_texture(Model, Property.texture_id, &Texture) == 1)
				{
					Out.Texture = UTF8_TO_TCHAR(Texture.url);
					Out.TextureScale = FVector2D(Property.tex_scale[0], Property.tex_scale[1]);
					Out.TextureOffset = FVector2D(Property.tex_offset[0], Property.tex_offset[1]);
				}
			}
		}
	}
	return true;
}
