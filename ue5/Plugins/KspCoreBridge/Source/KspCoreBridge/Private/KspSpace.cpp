#include "KspSpace.h"
#include "KspCoreBridge.h"
#include "KspSim.h"
#include "kspcore/kspcore_space.h"

bool FKspSpace::ReadBody(const FKspSim& Sim, uint32 PartId, FKspSpaceBody& Out)
{
	if (!Sim.Handle)
	{
		return false;
	}
	kspcore_space_object_mesh Mesh;
	FMemory::Memzero(Mesh);
	Mesh.struct_size = sizeof(Mesh);
	FKspFpGuard Guard;
	if (kspcore_space_object_mesh_get(Sim.Handle, PartId, &Mesh) != 1)
	{
		return false;
	}
	Out = FKspSpaceBody();
	Out.bComet = Mesh.comet != 0;
	Out.bSecondary = Mesh.secondary != 0;
	Out.Emissive = FLinearColor(Mesh.emissive[0], Mesh.emissive[1], Mesh.emissive[2], Mesh.emissive[3]);
	Out.Radius = Mesh.radius;
	Out.Material = UTF8_TO_TCHAR(Mesh.material);
	Out.Shader = UTF8_TO_TCHAR(Mesh.shader);
	const int32 Count = int32(Mesh.vertex_count);
	Out.Positions.Reserve(Count);
	Out.Normals.Reserve(Count);
	Out.UVs.Reserve(Count);
	for (int32 I = 0; I < Count; ++I)
	{
		const float* P = Mesh.positions + 3 * I;
		const float* N = Mesh.normals + 3 * I;
		Out.Positions.Add(FKspAxis::PositionToUe(FVector(P[0], P[1], P[2])));
		Out.Normals.Add(FKspAxis::DirectionToUe(FVector(N[0], N[1], N[2])));
		Out.UVs.Add(FVector2D(Mesh.uv[2 * I], Mesh.uv[2 * I + 1]));
	}
	// the axis map keeps the handedness, so Unity's winding stands
	Out.Indices.Append(Mesh.indices, int32(3 * Mesh.triangle_count));
	for (uint32 I = 0; I < Mesh.texture_count; ++I)
	{
		kspcore_space_object_texture T;
		FMemory::Memzero(T);
		T.struct_size = sizeof(T);
		if (kspcore_space_object_texture_get(Sim.Handle, PartId, I, &T) == 1)
		{
			Out.Textures.Add(UTF8_TO_TCHAR(T.property), UTF8_TO_TCHAR(T.texture));
		}
	}
	for (uint32 I = 0; I < Mesh.value_count; ++I)
	{
		kspcore_space_object_value V;
		FMemory::Memzero(V);
		V.struct_size = sizeof(V);
		if (kspcore_space_object_value_get(Sim.Handle, PartId, I, &V) == 1)
		{
			Out.Values.Add(UTF8_TO_TCHAR(V.name), V.is_color ? FLinearColor(V.value[0], V.value[1], V.value[2], V.value[3])
				: FLinearColor(V.value[0], 0.0f, 0.0f, 0.0f));
		}
	}
	return true;
}
