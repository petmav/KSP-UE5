// WP-UE-65: FKspSim::ReadAirFx (KspSim.h) over kspcore_fx_air.h.
#include "KspFxAir.h"

#include "KspCoreBridge.h"
#include "KspSim.h"

#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_fx_air.h"

static_assert(KspAirFxFlag::Flames == KSPCORE_FX_AERO_FLAMES && KspAirFxFlag::Light == KSPCORE_FX_AERO_LIGHT &&
	KspAirFxFlag::Noise == KSPCORE_FX_AERO_NOISE && KspAirFxFlag::Terrain == KSPCORE_FX_SURFACE_TERRAIN &&
	KspAirFxFlag::Water == KSPCORE_FX_SURFACE_WATER && KspAirFxFlag::Emitting == KSPCORE_FX_SURFACE_EMITTING &&
	KspAirFxFlag::Atmosphere == KSPCORE_FX_SURFACE_ATMOSPHERE && KspAirFxFlag::Playing == KSPCORE_FX_SURFACE_PLAYING);

void FKspSim::ReadAirFx(FKspAirFx& Out) const
{
	Out.Reset();
	FKspFpGuard Guard;
	if (const kspcore_fx_aero* A = kspcore_fx_air(Handle))
	{
		Out.Flags = A->flags;
		Out.FxScalar = A->fx_scalar;
		Out.State = A->state;
		Out.ShaderLod = A->shader_lod;
		Out.Flow = FKspAxis::DirectionToUe(FVector(A->direction[0], A->direction[1], A->direction[2]));
		Out.Color = FLinearColor(A->color[0], A->color[1], A->color[2], A->color[3]);
		Out.Length = A->length;
		Out.EdgeFade = A->edge_fade;
		Out.Falloff1 = A->falloff1;
		Out.Falloff2 = A->falloff2;
		Out.Falloff3 = A->falloff3;
		Out.Intensity = A->intensity;
		Out.Wobble = A->wobble;
		Out.Obliqueness = A->obliqueness;
		Out.TextureSpeed = A->texture_speed;
		Out.TextureScale = A->texture_scale;
		Out.LightColor = FLinearColor(A->light_color[0], A->light_color[1], A->light_color[2], A->light_color[3]);
		Out.LightIntensity = A->light_intensity;
		Out.Volume = A->volume;
		Out.Pitch = A->pitch;
	}
	const kspcore_fx_ground* G = kspcore_fx_surface_view(Handle);
	if (!G)
	{
		return;
	}
	auto Position = [](const double (&P)[3]) { return FKspAxis::PositionToUe(FVector(P[0], P[1], P[2])); };
	for (uint32 I = 0; I < G->surface_count; ++I)
	{
		const kspcore_fx_surface& S = G->surfaces[I];
		FKspAirSurface& O = Out.Surfaces.AddDefaulted_GetRef();
		O.Id = S.id;
		O.Kind = S.kind;
		O.Flags = S.flags;
		O.FxScale = S.fx_scale;
		O.StartAlpha = S.start_alpha;
		O.Position = Position(S.position);
		const FVector Forward = FKspAxis::DirectionToUe(FVector(S.forward[0], S.forward[1], S.forward[2]));
		const FVector Up = FKspAxis::DirectionToUe(FVector(S.up[0], S.up[1], S.up[2]));
		O.Rotation = FRotationMatrix::MakeFromXZ(Forward, Up).ToQuat();
		O.Push = FVector(S.push[0], S.push[1], S.push[2]);
	}
	for (uint32 I = 0; I < G->pad_count; ++I)
	{
		const kspcore_fx_pad& P = G->pads[I];
		FKspAirPad& O = Out.Pads.AddDefaulted_GetRef();
		O.Receiver = P.receiver;
		O.Flags = P.flags;
		O.FxScale = P.fx_scale;
		O.StartAlpha = P.start_alpha;
		O.Position = Position(P.position);
		O.Rotation = FKspAxis::RotationToUe(FQuat(P.rotation[0], P.rotation[1], P.rotation[2], P.rotation[3])).GetNormalized();
	}
}
