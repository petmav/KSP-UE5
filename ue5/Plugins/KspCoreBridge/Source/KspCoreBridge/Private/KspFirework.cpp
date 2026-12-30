// WP-UE-72: FKspSim::ReadFireworks (KspSim.h) over kspcore_firework.h.
#include "KspFirework.h"

#include "KspCoreBridge.h"
#include "KspSim.h"

#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_firework.h"

void FKspSim::ReadFireworks(TArray<FKspFirework>& Out) const
{
	Out.Reset();
	FKspFpGuard Guard;
	const kspcore_firework* List = nullptr;
	const size_t Count = kspcore_fireworks(Handle, &List);
	auto Name = [](const char* Text)
	{
		const FString Full = UTF8_TO_TCHAR(Text ? Text : "");
		int32 Slash = INDEX_NONE;
		return Full.FindLastChar(TEXT('/'), Slash) ? Full.Mid(Slash + 1) : Full;
	};
	auto Color = [](const float (&C)[4]) { return FLinearColor(C[0], C[1], C[2], C[3]); };
	for (size_t I = 0; I < Count; ++I)
	{
		const kspcore_firework& F = *reinterpret_cast<const kspcore_firework*>(reinterpret_cast<const uint8*>(List) + I * List->struct_size);
		FKspFirework& Item = Out.AddDefaulted_GetRef();
		Item.Id = F.id;
		Item.PartId = F.part_id;
		Item.bFlying = (F.flags & KSPCORE_FIREWORK_FLYING) != 0;
		Item.bAtmosphere = (F.flags & KSPCORE_FIREWORK_ATMOSPHERE) != 0;
		Item.bRandomOrientation = (F.flags & KSPCORE_FIREWORK_RANDOM_ORIENTATION) != 0;
		Item.Position = FKspAxis::PositionToUe(FVector(F.position[0], F.position[1], F.position[2]));
		Item.Velocity = FKspAxis::PositionToUe(FVector(F.velocity[0], F.velocity[1], F.velocity[2]));
		Item.Age = F.age;
		Item.BurstTime = F.burst_time;
		Item.BurstAge = F.burst_age;
		Item.BurstDuration = F.burst_duration;
		Item.BurstSpread = F.burst_spread;
		Item.FlareSize = F.burst_flare_size;
		Item.MinTrailLife = F.min_trail_life;
		Item.MaxTrailLife = F.max_trail_life;
		for (int32 C = 0; C < 3; ++C)
		{
			Item.BurstColor[C] = Color(F.burst_color[C]);
		}
		for (int32 C = 0; C < 2; ++C)
		{
			Item.TrailColor[C] = Color(F.trail_color[C]);
		}
		Item.GravityUnity = FVector(F.gravity[0], F.gravity[1], F.gravity[2]);
		Item.TrailPrefab = Name(F.trail_effect);
		Item.BurstPrefab = Name(F.burst_effect);
		Item.CrackleClip = UTF8_TO_TCHAR(F.crackle_clip);
		Item.WhistleClip = UTF8_TO_TCHAR(F.whistle_clip);
		Item.ExplosionClip = UTF8_TO_TCHAR(F.explosion_clip);
	}
}
