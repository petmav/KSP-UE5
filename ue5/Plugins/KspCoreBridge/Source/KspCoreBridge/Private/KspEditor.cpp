#include "KspEditor.h"

#include "KspCoreBridge.h"

#include "kspcore/kspcore_editor.h"
#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_view.h"

static_assert(KspEditorCmd::PartIcon == KSPCORE_CMD_EDITOR_PART_ICON && KspEditorCmd::ListClick == KSPCORE_CMD_EDITOR_LIST_CLICK &&
	KspEditorCmd::Mode == KSPCORE_CMD_EDITOR_MODE && KspEditorCmd::Symmetry == KSPCORE_CMD_EDITOR_SYMMETRY &&
	KspEditorCmd::SymmetrySpace == KSPCORE_CMD_EDITOR_SYMMETRY_SPACE && KspEditorCmd::AngleSnap == KSPCORE_CMD_EDITOR_ANGLE_SNAP &&
	KspEditorCmd::Undo == KSPCORE_CMD_EDITOR_UNDO && KspEditorCmd::Redo == KSPCORE_CMD_EDITOR_REDO && KspEditorCmd::ShipName == KSPCORE_CMD_EDITOR_SHIP_NAME &&
	KspEditorCmd::Description == KSPCORE_CMD_EDITOR_DESCRIPTION && KspEditorCmd::Screen == KSPCORE_CMD_EDITOR_SCREEN &&
	KspEditorCmd::LaunchSite == KSPCORE_CMD_EDITOR_LAUNCH_SITE && KspEditorCmd::TextFocus == KSPCORE_CMD_EDITOR_TEXT_FOCUS &&
	KspEditorCmd::StageAdd == KSPCORE_CMD_EDITOR_STAGE_ADD && KspEditorCmd::StageRemove == KSPCORE_CMD_EDITOR_STAGE_REMOVE &&
	KspEditorCmd::StageMovePart == KSPCORE_CMD_EDITOR_STAGE_MOVE_PART && KspEditorCmd::ComMarker == KSPCORE_CMD_EDITOR_COM_MARKER, "KspEditorCmd mirrors KSPCORE_CMD_EDITOR_*");
static_assert(KspEditorPartFlag::InShip == KSPCORE_EDITOR_PART_IN_SHIP && KspEditorPartFlag::Root == KSPCORE_EDITOR_PART_ROOT &&
	KspEditorPartFlag::Held == KSPCORE_EDITOR_PART_HELD && KspEditorPartFlag::Selected == KSPCORE_EDITOR_PART_SELECTED &&
	KspEditorPartFlag::Detached == KSPCORE_EDITOR_PART_DETACHED && KspEditorPartFlag::SymmetryCopy == KSPCORE_EDITOR_PART_SYMMETRY_COPY &&
	KspEditorPartFlag::RootCandidate == KSPCORE_EDITOR_PART_ROOT_CANDIDATE && KspEditorPartFlag::Hovered == KSPCORE_EDITOR_PART_HOVERED &&
	KspEditorPartFlag::FixtureCollider == KSPCORE_EDITOR_PART_FIXTURE_COLLIDER, "KspEditorPartFlag mirrors KSPCORE_EDITOR_PART_*");

namespace
{
	FString EdUtf8(const char* Text) { return Text ? FString(UTF8_TO_TCHAR(Text)) : FString(); }
	FVector EdPositionUe(const float* P) { return FKspAxis::PositionToUe(FVector(P[0], P[1], P[2])); }
	FVector EdDirectionUe(const float* P) { return FKspAxis::DirectionToUe(FVector(P[0], P[1], P[2])); }
	FLinearColor EdColour(const float* C) { return FLinearColor(C[0], C[1], C[2], C[3]); }

	// struct_size rule: the elements of an array are as large as the producer's version of them
	template <typename T>
	const T& EdElement(const T* Array, size_t Index)
	{
		return *reinterpret_cast<const T*>(reinterpret_cast<const uint8*>(Array) + Index * Array->struct_size);
	}
}

#define KSP_EDITOR_GUARD(Fallback)                 \
	if (!Sim.Handle)                                \
	{                                               \
		return Fallback;                            \
	}                                               \
	FKspFpGuard Guard

bool FKspEditor::Open(FKspSim& Sim, int32 Facility, int32 Startup, const FString& CraftPath)
{
	KSP_EDITOR_GUARD(false);
	const FTCHARToUTF8 Path(*CraftPath);
	return kspcore_editor_open(Sim.Handle, Facility, Startup, CraftPath.IsEmpty() ? nullptr : Path.Get()) == 1;
}

bool FKspEditor::Revert(FKspSim& Sim)
{
	KSP_EDITOR_GUARD(false);
	return kspcore_editor_revert(Sim.Handle) == 1;
}

bool FKspEditor::CanRevert(FKspSim& Sim, int32& OutFacility)
{
	KSP_EDITOR_GUARD(false);
	int Facility = 0;
	const bool bCan = kspcore_editor_can_revert(Sim.Handle, &Facility) == 1;
	OutFacility = Facility;
	return bCan;
}

int32 FKspEditor::Exit(FKspSim& Sim, bool bDiscard)
{
	KSP_EDITOR_GUARD(0);
	return kspcore_editor_exit(Sim.Handle, bDiscard ? 1 : 0);
}

int32 FKspEditor::NewShip(FKspSim& Sim, bool bDiscard)
{
	KSP_EDITOR_GUARD(0);
	return kspcore_editor_new_ship(Sim.Handle, bDiscard ? 1 : 0);
}

bool FKspEditor::LoadCraft(FKspSim& Sim, const FString& Path, bool bMerge)
{
	KSP_EDITOR_GUARD(false);
	return kspcore_editor_load_craft(Sim.Handle, TCHAR_TO_UTF8(*Path), bMerge ? 1 : 0) == 1;
}

int32 FKspEditor::Save(FKspSim& Sim, bool bOverwrite)
{
	KSP_EDITOR_GUARD(0);
	return kspcore_editor_save(Sim.Handle, bOverwrite ? 1 : 0);
}

FString FKspEditor::SavedPath(FKspSim& Sim)
{
	KSP_EDITOR_GUARD(FString());
	return EdUtf8(kspcore_editor_saved_path(Sim.Handle));
}

namespace
{
	void CopyCraft(const kspcore_craft_file& F, FKspEditorCraft& D)
	{
		D.Path = EdUtf8(F.path);
		D.Name = EdUtf8(F.name);
		D.Description = EdUtf8(F.description);
		D.Error = EdUtf8(F.error);
		D.PartCount = F.part_count;
		D.StageCount = F.stage_count;
		D.bStock = F.stock != 0;
		D.bCompatible = F.compatible != 0;
		D.TotalCost = F.total_cost;
		D.TotalMass = F.total_mass;
		D.bCanLoad = F.can_load != 0;
		D.bCanLaunch = F.can_launch != 0;
		D.Warning = EdUtf8(F.warning);
		D.Details = EdUtf8(F.details);
	}
}

void FKspEditor::Crafts(FKspSim& Sim, int32 Facility, TArray<FKspEditorCraft>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const kspcore_craft_file* Files = nullptr;
	const size_t Count = kspcore_editor_crafts(Sim.Handle, Facility, &Files);
	for (size_t I = 0; I < Count; ++I)
	{
		CopyCraft(EdElement(Files, I), Out.AddDefaulted_GetRef());
	}
}

void FKspEditor::Subassemblies(FKspSim& Sim, TArray<FKspEditorCraft>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const kspcore_craft_file* Files = nullptr;
	const size_t Count = kspcore_editor_subassemblies(Sim.Handle, &Files);
	for (size_t I = 0; I < Count; ++I)
	{
		CopyCraft(EdElement(Files, I), Out.AddDefaulted_GetRef());
	}
}

int32 FKspEditor::SaveSubassembly(FKspSim& Sim, const FString& Name, const FString& Description, bool bOverwrite)
{
	KSP_EDITOR_GUARD(0);
	return kspcore_editor_subassembly_save(Sim.Handle, TCHAR_TO_UTF8(*Name), TCHAR_TO_UTF8(*Description), bOverwrite ? 1 : 0);
}

int32 FKspEditor::LoadSubassembly(FKspSim& Sim, const FString& Path)
{
	KSP_EDITOR_GUARD(0);
	return kspcore_editor_subassembly_load(Sim.Handle, TCHAR_TO_UTF8(*Path));
}

bool FKspEditor::DeleteSubassembly(FKspSim& Sim, const FString& Path)
{
	KSP_EDITOR_GUARD(false);
	return kspcore_editor_subassembly_delete(Sim.Handle, TCHAR_TO_UTF8(*Path)) == 1;
}

void FKspEditor::Actions(FKspSim& Sim, bool bOpen, FKspEditorActions& Out)
{
	Out = FKspEditorActions();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	kspcore_editor_action_panel Panel;
	FMemory::Memzero(Panel);
	Panel.struct_size = sizeof(Panel);
	if (kspcore_editor_action_panel_get(Sim.Handle, &Panel) != 1)
	{
		return;
	}
	Out.bUnlocked = Panel.unlocked != 0;
	if (!bOpen)
	{
		return;
	}
	for (uint32 I = 0; I < Panel.selected_count; ++I)
	{
		Out.Selected.Add(Panel.selected_ids[I]);
	}
	const kspcore_editor_action_group* Groups = nullptr;
	const size_t GroupCount = kspcore_editor_action_groups(Sim.Handle, &Groups);
	for (size_t I = 0; I < GroupCount; ++I)
	{
		const kspcore_editor_action_group& G = EdElement(Groups, I);
		FKspEditorActionGroup& D = Out.Groups.AddDefaulted_GetRef();
		D.Type = G.type;
		D.Group = G.group;
		D.Name = EdUtf8(G.name);
		D.Title = EdUtf8(G.title);
		D.bUsed = G.used != 0;
		D.bSelected = G.selected != 0;
	}
	const auto Copy = [](const kspcore_editor_action_item* Items, size_t Count, TArray<FKspEditorActionItem>& To)
	{
		for (size_t I = 0; I < Count; ++I)
		{
			const kspcore_editor_action_item& F = EdElement(Items, I);
			FKspEditorActionItem& D = To.AddDefaulted_GetRef();
			D.Kind = F.kind;
			D.PartId = F.part_id;
			D.ModuleIndex = F.module_index;
			D.Name = EdUtf8(F.name);
			D.Label = EdUtf8(F.label);
		}
	};
	const kspcore_editor_action_item* Items = nullptr;
	size_t Count = kspcore_editor_group_actions(Sim.Handle, 0, &Items);
	Copy(Items, Count, Out.InGroup);
	Count = kspcore_editor_part_actions(Sim.Handle, &Items);
	Copy(Items, Count, Out.OfParts);
}

void FKspEditor::Variants(FKspSim& Sim, uint32 PartId, TArray<FKspEditorVariant>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const kspcore_editor_variant* Variants = nullptr;
	const size_t Count = kspcore_editor_part_variants(Sim.Handle, PartId, &Variants);
	for (size_t I = 0; I < Count; ++I)
	{
		const kspcore_editor_variant& F = EdElement(Variants, I);
		FKspEditorVariant& D = Out.AddDefaulted_GetRef();
		D.Index = F.index;
		D.Name = EdUtf8(F.name);
		D.Title = EdUtf8(F.title);
		D.Color = FLinearColor(FColor::FromHex(EdUtf8(F.primary_color)));
		D.bSelected = F.selected != 0;
	}
}

bool FKspEditor::SetCamera(FKspSim& Sim, const FVector& Location, const FQuat& Rotation, double VerticalFov, double NearClipCm)
{
	KSP_EDITOR_GUARD(false);
	const FVector P = FKspAxis::PositionToUnity(Location);
	const FQuat Q = FKspAxis::RotationToUnity(Rotation);
	const double Position[3] = { P.X, P.Y, P.Z };
	const float Turn[4] = { float(Q.X), float(Q.Y), float(Q.Z), float(Q.W) };
	return kspcore_editor_set_camera(Sim.Handle, Position, Turn, float(VerticalFov), float(NearClipCm / FKspAxis::CmPerMetre)) == 1;
}

bool FKspEditor::Command(FKspSim& Sim, int32 Kind, int32 I0, int32 I1, const FString& Text, double D0)
{
	KSP_EDITOR_GUARD(false);
	const FTCHARToUTF8 Utf(*Text);
	kspcore_command C;
	FMemory::Memzero(C);
	C.struct_size = sizeof(C);
	C.kind = Kind;
	C.i0 = I0;
	C.i1 = I1;
	C.d0 = D0;
	C.text = Text.IsEmpty() ? "" : Utf.Get();
	return kspcore_commands_submit(Sim.Handle, &C, 1) == 1;
}

bool FKspEditor::Get(FKspSim& Sim, FKspEditorView& Out)
{
	Out = FKspEditorView();
	KSP_EDITOR_GUARD(false);
	kspcore_editor_view V;
	FMemory::Memzero(V);
	V.struct_size = sizeof(V);
	if (kspcore_editor_get(Sim.Handle, &V) != 1)
	{
		return false;
	}
	Out.bValid = V.valid != 0;
	Out.Facility = V.facility;
	Out.Screen = V.screen;
	Out.Mode = V.mode;
	Out.State = EdUtf8(V.state);
	Out.ShipName = EdUtf8(V.ship_name);
	Out.Description = EdUtf8(V.ship_description);
	Out.PartCount = int32(V.part_count);
	Out.RootId = V.root_id;
	Out.SelectedId = V.selected_id;
	Out.HoveredId = V.hovered_id;
	Out.bHeld = V.held != 0;
	Out.bAttachPossible = V.attach_possible != 0;
	Out.AttachParentId = V.attach_parent_id;
	Out.AttachMode = V.attach_mode;
	Out.SymmetryCount = V.symmetry_count;
	Out.SymmetryMethod = V.symmetry_method;
	Out.SymmetrySpace = V.symmetry_space;
	Out.bAngleSnap = V.angle_snap != 0;
	Out.SnapAngle = V.snap_angle;
	Out.bCanUndo = V.can_undo != 0;
	Out.bCanRedo = V.can_redo != 0;
	Out.bUnsaved = V.unsaved_changes != 0;
	Out.bCanSave = V.can_save != 0;
	Out.bCanLaunch = V.can_launch != 0;
	Out.bCanNew = V.can_new != 0;
	Out.bCanLoad = V.can_load != 0;
	Out.bCanExit = V.can_exit != 0;
	Out.Mass = V.mass;
	Out.MassDry = V.mass_dry;
	Out.MassFuel = V.mass_fuel;
	Out.MassLimit = V.mass_limit;
	Out.Cost = V.cost;
	Out.CostDry = V.cost_dry;
	Out.CostFuel = V.cost_fuel;
	Out.Funds = V.funds;
	Out.PartLimit = V.part_limit;
	Out.Size = FVector(V.size[0], V.size[1], V.size[2]);
	Out.SizeLimit = FVector(V.size_limit[0], V.size_limit[1], V.size_limit[2]);
	Out.bLimitsOk = V.limits_ok != 0;
	Out.Parts.Reserve(V.editor_part_count);
	for (uint32 I = 0; I < V.editor_part_count; ++I)
	{
		const kspcore_editor_part& P = EdElement(V.parts, I);
		FKspEditorPart& D = Out.Parts.AddDefaulted_GetRef();
		D.Id = P.id;
		D.ParentId = P.parent_id;
		D.Flags = P.flags;
		D.Name = EdUtf8(P.name);
		D.Highlight = EdColour(P.highlight);
		D.Opacity = P.opacity;
		D.Stage = P.stage;
		D.Mass = P.mass;
		D.Cost = P.cost;
		D.SymmetryCount = int32(P.symmetry_count);
	}
	Out.Nodes.Reserve(V.node_count);
	for (uint32 I = 0; I < V.node_count; ++I)
	{
		const kspcore_editor_node& N = EdElement(V.nodes, I);
		FKspEditorNode& D = Out.Nodes.AddDefaulted_GetRef();
		D.PartId = N.part_id;
		D.NodeId = EdUtf8(N.node_id);
		D.Kind = N.kind;
		D.Position = EdPositionUe(N.position);
		D.Direction = EdDirectionUe(N.direction);
		D.Scale = N.scale;
		D.Color = EdColour(N.color);
	}
	Out.Gizmo = V.gizmo;
	Out.GizmoSpace = V.gizmo_space;
	Out.GizmoPosition = EdPositionUe(V.gizmo_position);
	Out.GizmoRotation = FKspAxis::RotationToUe(FQuat(V.gizmo_rotation[0], V.gizmo_rotation[1], V.gizmo_rotation[2], V.gizmo_rotation[3]));
	for (uint32 I = 0; I < V.gizmo_handle_count; ++I)
	{
		const kspcore_editor_gizmo_handle& H = EdElement(V.gizmo_handles, I);
		FKspEditorHandle& D = Out.Handles.AddDefaulted_GetRef();
		D.Axis = H.axis;
		D.Direction = EdDirectionUe(H.direction);
		D.Position = EdPositionUe(H.position);
		D.Radius = double(H.radius) * FKspAxis::CmPerMetre;
		D.bVisible = H.visible != 0;
		D.bHovered = H.hovered != 0;
		D.bDragged = H.dragged != 0;
	}
	Out.LaunchSite = EdUtf8(V.launch_site);
	for (uint32 I = 0; I < V.launch_site_count; ++I)
	{
		const kspcore_editor_launch_site& S = EdElement(V.launch_sites, I);
		Out.LaunchSites.Add({ EdUtf8(S.name), EdUtf8(S.title) });
	}
	Out.bComShown = V.com_shown != 0;
	Out.bCom = V.com_valid != 0;
	Out.bCot = V.cot_valid != 0;
	Out.bCol = V.col_valid != 0;
	Out.Com = EdPositionUe(V.com);
	Out.Cot = EdPositionUe(V.cot);
	Out.CotDirection = EdDirectionUe(V.cot_direction);
	Out.Col = EdPositionUe(V.col);
	Out.ColDirection = EdDirectionUe(V.col_direction);
	Out.SpawnPoint = EdPositionUe(V.spawn_point);
	return true;
}

void FKspEditor::Staging(FKspSim& Sim, FKspStagingView& Out)
{
	Out = FKspStagingView();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const kspcore_staging_view* S = kspcore_view_staging(Sim.Handle);
	if (!S || !S->valid)
	{
		return;
	}
	Out.bValid = true;
	Out.CurrentStage = S->current_stage;
	Out.bDeltaVReady = S->delta_v_ready != 0;
	Out.TotalDvVac = S->total_dv_vac;
	Out.TotalDvAsl = S->total_dv_asl;
	Out.TotalDvActual = S->total_dv_actual;
	Out.TotalBurnTime = S->total_burn_time;
	for (uint32 I = 0; I < S->stage_count; ++I)
	{
		const kspcore_staging_stage& Stage = EdElement(S->stages, I);
		FKspStagingStage& Dst = Out.Stages.AddDefaulted_GetRef();
		Dst.InverseStage = Stage.inverse_stage;
		Dst.bHasDeltaV = Stage.has_delta_v != 0;
		Dst.DvVac = Stage.dv_vac;
		Dst.DvAsl = Stage.dv_asl;
		Dst.DvActual = Stage.dv_actual;
		Dst.TwrVac = Stage.twr_vac;
		Dst.TwrAsl = Stage.twr_asl;
		Dst.TwrActual = Stage.twr_actual;
		Dst.StartMass = Stage.start_mass;
		Dst.EndMass = Stage.end_mass;
		Dst.BurnTime = Stage.burn_time;
		for (uint32 K = 0; K < Stage.icon_count; ++K)
		{
			const kspcore_staging_icon& Icon = EdElement(S->icons, Stage.first_icon + K);
			FKspStagingIcon& D = Dst.Icons.AddDefaulted_GetRef();
			D.PartId = Icon.part_id;
			D.Icon = EdUtf8(Icon.icon);
			D.InverseStage = Icon.inverse_stage;
			D.GroupedCount = Icon.grouped_count;
			D.bGrouped = Icon.grouped != 0;
		}
	}
}

void FKspEditor::Messages(FKspSim& Sim, TArray<FString>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const kspcore_screen_message* Messages = nullptr;
	const uint32 Count = kspcore_view_screen_messages(Sim.Handle, &Messages);
	for (uint32 I = 0; I < Count; ++I)
	{
		Out.Add(EdUtf8(EdElement(Messages, I).text));
	}
}

void FKspEditor::Categories(FKspSim& Sim, int32 Group, TArray<FKspEditorCategory>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const kspcore_editor_category* List = nullptr;
	const size_t Count = kspcore_editor_categories(Sim.Handle, Group, &List);
	for (size_t I = 0; I < Count; ++I)
	{
		const kspcore_editor_category& C = EdElement(List, I);
		Out.Add({ C.group, C.index, EdUtf8(C.name), EdUtf8(C.title), EdUtf8(C.icon), C.part_count });
	}
}

void FKspEditor::Parts(FKspSim& Sim, const FKspEditorPartQuery& Query, TArray<FKspEditorPartInfo>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const FTCHARToUTF8 Search(*Query.Search);
	kspcore_editor_part_query Q;
	FMemory::Memzero(Q);
	Q.struct_size = sizeof(Q);
	Q.group = Query.Group;
	Q.category = Query.Category;
	Q.search = Query.Search.IsEmpty() ? "" : Search.Get();
	Q.sort = Query.Sort;
	Q.descending = Query.bDescending ? 1 : 0;
	const kspcore_editor_part_info* List = nullptr;
	const kspcore_editor_part_resource_info* Resources = nullptr;
	const size_t Count = kspcore_editor_parts(Sim.Handle, &Q, &List, &Resources);
	Out.Reserve(int32(Count));
	for (size_t I = 0; I < Count; ++I)
	{
		const kspcore_editor_part_info& P = EdElement(List, I);
		FKspEditorPartInfo& D = Out.AddDefaulted_GetRef();
		D.ModelId = P.model_id;
		D.Name = EdUtf8(P.name);
		D.Title = EdUtf8(P.title);
		D.Manufacturer = EdUtf8(P.manufacturer);
		D.Description = EdUtf8(P.description);
		D.ModuleInfo = EdUtf8(P.module_info);
		D.Tags = EdUtf8(P.tags);
		D.TechRequired = EdUtf8(P.tech_required);
		D.BulkheadProfiles = EdUtf8(P.bulkhead_profiles);
		D.Category = P.category;
		D.Cost = P.cost;
		D.Mass = P.mass;
		D.MassDry = P.mass_dry;
		D.CrewCapacity = P.crew_capacity;
		D.MaxTemperature = P.max_temperature;
		D.CrashTolerance = P.crash_tolerance;
		D.bGreyed = P.greyed != 0;
		D.GreyedReason = EdUtf8(P.greyed_reason);
		for (uint32 R = 0; R < P.resource_count && Resources; ++R)
		{
			const kspcore_editor_part_resource_info& Res = EdElement(Resources, P.first_resource + R);
			D.Resources.Add({ EdUtf8(Res.name), EdUtf8(Res.title), Res.amount, Res.max_amount });
		}
	}
}

void FKspEditor::Crew(FKspSim& Sim, TArray<FKspEditorSeat>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const kspcore_editor_seat* List = nullptr;
	const size_t Count = kspcore_editor_crew(Sim.Handle, &List);
	for (size_t I = 0; I < Count; ++I)
	{
		const kspcore_editor_seat& S = EdElement(List, I);
		Out.Add({ S.part_id, EdUtf8(S.part_title), S.seat, EdUtf8(S.kerbal), EdUtf8(S.trait), S.attached != 0 });
	}
}

void FKspEditor::CrewAvailable(FKspSim& Sim, TArray<FKspEditorKerbal>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const kspcore_editor_kerbal* List = nullptr;
	const size_t Count = kspcore_editor_crew_available(Sim.Handle, &List);
	for (size_t I = 0; I < Count; ++I)
	{
		const kspcore_editor_kerbal& K = EdElement(List, I);
		Out.Add({ EdUtf8(K.name), EdUtf8(K.trait), K.experience_level, K.veteran != 0 });
	}
}

bool FKspEditor::CrewAssign(FKspSim& Sim, uint32 PartId, int32 Seat, const FString& Kerbal)
{
	KSP_EDITOR_GUARD(false);
	return kspcore_editor_crew_assign(Sim.Handle, PartId, Seat, TCHAR_TO_UTF8(*Kerbal)) == 1;
}

bool FKspEditor::CrewAction(FKspSim& Sim, int32 Action)
{
	KSP_EDITOR_GUARD(false);
	return kspcore_editor_crew_action(Sim.Handle, Action) == 1;
}

void FKspEditor::Report(FKspSim& Sim, TArray<FKspEditorConcern>& Out)
{
	Out.Reset();
	if (!Sim.Handle)
	{
		return;
	}
	FKspFpGuard Guard;
	const kspcore_editor_concern* List = nullptr;
	const size_t Count = kspcore_editor_report(Sim.Handle, &List);
	for (size_t I = 0; I < Count; ++I)
	{
		const kspcore_editor_concern& C = EdElement(List, I);
		FKspEditorConcern& D = Out.AddDefaulted_GetRef();
		D.Type = EdUtf8(C.type);
		D.Severity = C.severity;
		D.Title = EdUtf8(C.title);
		D.Description = EdUtf8(C.description);
		D.PartIds.Append(C.part_ids, int32(C.part_count));
	}
}

int32 FKspEditor::Launch(FKspSim& Sim, const FString& Site)
{
	KSP_EDITOR_GUARD(0);
	const FTCHARToUTF8 Utf(*Site);
	return kspcore_editor_launch(Sim.Handle, Site.IsEmpty() ? nullptr : Utf.Get());
}

bool FKspEditor::Check(FKspSim& Sim, FKspEditorCheck& Out)
{
	Out = FKspEditorCheck();
	KSP_EDITOR_GUARD(false);
	kspcore_editor_check C;
	FMemory::Memzero(C);
	C.struct_size = sizeof(C);
	if (kspcore_editor_check_get(Sim.Handle, &C) != 1)
	{
		return false;
	}
	Out.Type = EdUtf8(C.type);
	Out.Title = EdUtf8(C.title);
	Out.Description = EdUtf8(C.description);
	Out.Proceed = EdUtf8(C.proceed);
	Out.Abort = EdUtf8(C.abort);
	return true;
}

int32 FKspEditor::CheckAnswer(FKspSim& Sim, bool bProceed)
{
	KSP_EDITOR_GUARD(0);
	return kspcore_editor_check_answer(Sim.Handle, bProceed ? 1 : 0);
}
