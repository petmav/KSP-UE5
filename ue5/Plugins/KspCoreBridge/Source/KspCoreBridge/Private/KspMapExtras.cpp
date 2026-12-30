#include "KspMapExtras.h"

#include "KspCoreBridge.h"
#include "KspSim.h"
#include "kspcore/kspcore_c.h"
#include "kspcore/kspcore_map.h"

static_assert(KspMapCmd::WarpTo == KSPCORE_CMD_MAP_WARP_TO && KspMapCmd::WaypointNavigate == KSPCORE_CMD_WAYPOINT_NAVIGATE &&
	KspMapCmd::WaypointDelete == KSPCORE_CMD_WAYPOINT_DELETE && KspMapCmd::TrackingStation == KSPCORE_CMD_MAP_TRACKING_STATION &&
	KspMapCmd::OverlaySelect == KSPCORE_CMD_OVERLAY_SELECT && KspMapCmd::OverlayStyle == KSPCORE_CMD_OVERLAY_STYLE &&
	KspMapCmd::OverlayColor == KSPCORE_CMD_OVERLAY_COLOR && KspMapCmd::OverlayCutoff == KSPCORE_CMD_OVERLAY_CUTOFF,
	"KspMapCmd mirrors KSPCORE_CMD_* of kspcore_map.h");
static_assert(KspMapSite::Ksc == KSPCORE_MAP_SITE_KSC && KspMapSite::Launch == KSPCORE_MAP_SITE_LAUNCH &&
	KspMapSite::Waypoint == KSPCORE_MAP_SITE_WAYPOINT && KspMapMenu::Patch == KSPCORE_MAP_MENU_PATCH &&
	KspMapMenu::Vessel == KSPCORE_MAP_MENU_VESSEL && KspMapMenu::Body == KSPCORE_MAP_MENU_BODY && KspMapMenu::Node == KSPCORE_MAP_MENU_NODE,
	"KspMapSite / KspMapMenu");

namespace
{
	FString MapText(const char* In) { return In ? FString(UTF8_TO_TCHAR(In)) : FString(); }
	FVector MapVector(const double* V) { return FVector(V[0], V[1], V[2]); }
	FLinearColor MapColor(const float* C, float Alpha) { return FLinearColor(C[0], C[1], C[2], Alpha); }

	/** Core's rows say their own size (struct_size): the step from one to the next. */
	template <typename T>
	const T& MapRow(const T* Items, size_t Index)
	{
		return *reinterpret_cast<const T*>(reinterpret_cast<const uint8*>(Items) + Index * Items->struct_size);
	}
}

bool FKspMapExtras::View(const FKspSim& Sim, FKspMapExtrasData& Out)
{
	Out = FKspMapExtrasData();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_map_view V = {};
	V.struct_size = sizeof V;
	if (kspcore_map_get_view(Sim.Handle, &V) != 1)
	{
		return false;
	}
	for (uint32 I = 0; I < V.node_count; ++I)
	{
		const kspcore_map_node& N = MapRow(V.nodes, I);
		FKspMapSite& Site = Out.Sites.AddDefaulted_GetRef();
		Site.Kind = N.kind;
		Site.Id = N.id;
		Site.BodyId = N.body_id;
		Site.Position = MapVector(N.position);
		Site.Color = MapColor(N.color, N.color[3]);
		Site.TextColor = MapColor(N.text_color, 1.0f);
		Site.bNavigatable = N.navigatable != 0;
		Site.bCustom = N.custom != 0;
		Site.bNavigating = N.navigating != 0;
		Site.bOccluded = N.occluded != 0;
		Site.Icon = MapText(N.icon);
		Site.Caption = MapText(N.caption);
	}
	for (uint32 I = 0; I < V.orbit_count; ++I)
	{
		const kspcore_map_orbit& O = MapRow(V.orbits, I);
		FKspContractOrbit& Orbit = Out.Orbits.AddDefaulted_GetRef();
		Orbit.ReferenceBodyId = O.reference_body_id;
		Orbit.bActive = O.active != 0;
		Orbit.Color = MapColor(O.color, 1.0f);
		for (uint32 P = 0; P < O.point_count; ++P)
		{
			Orbit.Points.Add(MapVector(O.points + 3 * P));
		}
		Orbit.Ap = MapVector(O.ap);
		Orbit.Pe = MapVector(O.pe);
		Orbit.An = MapVector(O.an);
		Orbit.Dn = MapVector(O.dn);
		Orbit.bAnVisible = O.an_visible != 0;
		Orbit.ApCaption = MapText(O.ap_caption);
		Orbit.PeCaption = MapText(O.pe_caption);
		Orbit.AnCaption = MapText(O.an_caption);
		Orbit.DnCaption = MapText(O.dn_caption);
	}
	return true;
}

bool FKspMapExtras::Nav(const FKspSim& Sim, FKspNavWaypoint& Out)
{
	Out = FKspNavWaypoint();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_nav_waypoint N = {};
	N.struct_size = sizeof N;
	if (kspcore_map_nav_waypoint(Sim.Handle, &N) != 1)
	{
		return false;
	}
	Out.bActive = N.active != 0;
	Out.bVisible = N.visible != 0;
	Out.Position = FVector3f(N.position[0], N.position[1], N.position[2]);
	Out.Opacity = N.opacity;
	Out.Color = MapColor(N.color, 1.0f);
	Out.Icon = MapText(N.icon);
	Out.Name = MapText(N.name);
	Out.Distance = N.distance;
	return true;
}

bool FKspMapExtras::Menu(const FKspSim& Sim, int32 Kind, int32 Id, double Ut, FKspMapActions& Out)
{
	Out = FKspMapActions();
	if (!Sim.Handle)
	{
		return false;
	}
	FKspFpGuard Guard;
	kspcore_map_menu M = {};
	M.struct_size = sizeof M;
	if (kspcore_map_get_menu(Sim.Handle, Kind, Id, Ut, &M) != 1)
	{
		return false;
	}
	Out.Header = MapText(M.header);
	for (uint32 I = 0; I < M.entry_count; ++I)
	{
		const kspcore_map_menu_entry& E = MapRow(M.entries, I);
		Out.Entries.Add({ MapText(E.label), E.command, E.i0, E.d0, E.enabled != 0 });
	}
	return true;
}

bool FKspMapExtras::Overlay(const FKspSim& Sim, FKspMapOverlay& Out)
{
	if (!Sim.Handle)
	{
		Out = FKspMapOverlay();
		return false;
	}
	FKspFpGuard Guard;
	kspcore_overlay_view V = {};
	V.struct_size = sizeof V;
	if (kspcore_map_get_overlay(Sim.Handle, &V) != 1)
	{
		Out = FKspMapOverlay();
		return false;
	}
	Out.bActive = V.active != 0;
	Out.BodyId = V.body_id;
	Out.bScanned = V.scanned != 0;
	Out.Resource = MapText(V.resource);
	Out.Style = V.style;
	Out.ColorMode = V.color_mode;
	Out.Cutoff = V.cutoff;
	if (V.revision != Out.Revision)
	{
		Out.Revision = V.revision;
		Out.Width = V.rgba ? V.width : 0;
		Out.Height = V.rgba ? V.height : 0;
		Out.Pixels.Reset();
		if (V.rgba)
		{
			Out.Pixels.Append(V.rgba, V.width * V.height * 4);
		}
	}
	return true;
}

void FKspMapExtras::Submit(FKspSim& Sim, int32 Kind, int32 I0, const FString& Text)
{
	if (!Sim.Handle)
	{
		return;
	}
	const FTCHARToUTF8 Utf(*Text);
	kspcore_command Command = {};
	Command.struct_size = sizeof Command;
	Command.kind = Kind;
	Command.i0 = I0;
	Command.text = Utf.Get();
	FKspFpGuard Guard;
	kspcore_commands_submit(Sim.Handle, &Command, 1);
}
