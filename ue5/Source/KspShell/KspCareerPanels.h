#pragma once

#include "CoreMinimal.h"
#include "KspCareer.h"
#include "KspPanel.h"

/**
 * What the career screens decide and write, as plain functions of core's values: no world, no core call (WP-UE-46). FKspCareerShell
 * (KspCareerShell.h) reads the values, shows these panels and answers their button ids.
 *
 * Button ids are "verb" or "verb:rest". "cmd:<kind>:<i0>:<i1>:<text>" submits core's command <kind> (KspCareerCommand) as it stands.
 */
namespace KspCareerPanels
{
	enum class EBuilding : uint8
	{
		Administration,
		AstronautComplex,
		LaunchPad,
		MissionControl,
		ResearchAndDevelopment,
		Runway,
		TrackingStation,
		SpaceplaneHangar,
		VehicleAssemblyBuilding,
		Count
	};
	/** SpaceCenterBuilding.facilityName, as core's facility views and commands take it. */
	KSPSHELL_API const TCHAR* FacilityName(EBuilding Building);
	KSPSHELL_API FString BuildingLabel(EBuilding Building);
	/** Empty: the building can be entered; else why not. Facility may be null (no view). */
	KSPSHELL_API FString BuildingRefusal(EBuilding Building, int32 Mode, const FKspFacility* Facility);

	/** A command id and its parts; false when Id is not "cmd:...". */
	KSPSHELL_API FString CommandId(int32 Kind, const FString& Text, int32 I0 = 0, int32 I1 = 0);
	KSPSHELL_API bool ParseCommandId(const FString& Id, int32& OutKind, int32& OutI0, int32& OutI1, FString& OutText);

	KSPSHELL_API FString ModeLabel(int32 Mode);
	/** Empty: the mode can be played. Career and science need the extracted career values (PrefabProblem says why they are missing). */
	KSPSHELL_API FString ModeRefusal(int32 Mode, const FString& PrefabProblem);
	/** Empty: a new save may be named so. Existing = the folders of the save list. */
	KSPSHELL_API FString SaveNameRefusal(const FString& Name, const TArray<FString>& Existing);
	KSPSHELL_API FString StripRichText(const FString& Text);
	/** Vessel.IsRecoverable (Vessel.cs:679): landed or splashed on the home world. */
	KSPSHELL_API bool CanRecover(uint32 VesselFlags, int32 DominantBodyId);
	/** Highest save time first, then by name. */
	KSPSHELL_API void SortSaves(TArray<FKspSaveInfo>& Saves);

	KSPSHELL_API FKspPanel NewGame(const FString& Name, int32 Mode, const FString& PrefabProblem, const TArray<FString>& Existing);
	KSPSHELL_API FKspPanel LoadList(const TArray<FKspSaveInfo>& Saves, const FString& PrefabProblem);
	KSPSHELL_API FKspPanel Bar(const FKspScStatus& Status, const FString& Date, const TArray<FKspFacility>& Facilities, const FString& Message);
	/** The craft list of the launch pad (VAB craft) or the runway (SPH craft). */
	KSPSHELL_API FKspPanel Crafts(const FString& Site, const TArray<FKspCraftRow>& Crafts);
	KSPSHELL_API FKspPanel LaunchCheck(const FKspLaunchCheck& Check);
	KSPSHELL_API FKspPanel Facilities(const TArray<FKspFacility>& List);
	/** The tree as a list; Selected may be null (no node chosen). */
	KSPSHELL_API FKspPanel Research(const TArray<FKspRdNode>& Nodes, const FKspRdPanel* Selected, float Science);
	/** Display: 0 offered, 1 active, 2 archive. DetailsGuid names the contract whose Details text is shown. */
	KSPSHELL_API FKspPanel Contracts(const FKspContractView& View, int32 Display, const FString& DetailsGuid, const FString& Details);
	KSPSHELL_API FKspPanel Crew(const FKspCrewView& View);
	KSPSHELL_API FKspPanel Administration(const FKspAdminView& View, const TMap<FString, float>& Commitments);
	KSPSHELL_API FKspPanel Tracking(const FKspTracking& Tracking);
	KSPSHELL_API FKspPanel Science(const FKspScienceDialog& Dialog, bool bOption);
	KSPSHELL_API FKspPanel Recovery(const FKspRecoverySummary& Summary);
}
