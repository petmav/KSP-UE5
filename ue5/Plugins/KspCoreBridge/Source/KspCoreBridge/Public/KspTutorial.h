#pragma once

#include "CoreMinimal.h"
#include "KspSim.h"

/** One entry of the main menu's training or scenario list (kspcore_training; ScenarioLoadDialog). */
struct FKspTraining
{
	/** A training: its lesson is ported. */
	bool bSupported = false;
	/** False: the dialog greys it out. */
	bool bCompatible = false;
	/** A resume folder of an earlier start exists. */
	bool bResumable = false;
	FString Name, Title, Description, Lesson, LinkCaption, LinkUrl;
	/** <game_root>-relative .png; empty when there is none. */
	FString Banner;
};

enum class EKspTutorialItem : uint8 { Label = 0, Box, Image, Button, RowBegin, RowEnd };

struct FKspTutorialItem
{
	EKspTutorialItem Kind = EKspTutorialItem::Label;
	/** Label or button caption, TextMeshPro tags included. */
	FString Text;
	/** Texture url or asset name. */
	FString Image;
	/** Picture size in UI units, uv rectangle and tint. */
	FVector2f Size = FVector2f::ZeroVector;
	FBox2f Uv = FBox2f(FVector2f::ZeroVector, FVector2f(1.0f, 1.0f));
	FLinearColor Tint = FLinearColor::White;
	bool bEnabled = false;

	bool operator==(const FKspTutorialItem&) const = default;
};

struct FKspTutorialWindow
{
	bool bShown = false;
	/** A new window (even of the same page) has a new serial. */
	uint32 Serial = 0;
	FString Title, Page;
	/** MultiOptionDialog.dialogRect: x, y fractions of the screen from its bottom left; width and height UI units. */
	float X = 0.0f, Y = 0.0f, Width = 0.0f, Height = 0.0f;
	TArray<FKspTutorialItem> Items;
};

struct FKspTutorialState
{
	/** A lesson is running and its window has not been closed. */
	bool bActive = false;
	bool bCompleted = false;
	bool bInstructorShown = false;
	FString Lesson, Page, Instructor, CharacterName, Animation, AnimationClip, Sound;
	uint32 AnimationSerial = 0, SoundSerial = 0;
	/** ControlTypes the lesson's input locks hold. */
	uint64 Locked = 0;
	bool bNavballShown = false, bNavballManeuver = false;
};

/** The tutorials' part of core's C ABI (kspcore_tutorial.h, WP-57a). */
struct KSPCOREBRIDGE_API FKspTutorial
{
	/** ScenarioLoadDialog.ScenarioSet. */
	static constexpr int32 Scenarios = 0;
	static constexpr int32 Trainings = 1;

	/** False with core's reason (FKspSim::LastError). */
	static bool List(FKspSim& Sim, int32 Set, TArray<FKspTraining>& Out);
	/** The dialog's Load; bRestart deletes the resume folder first. The flight scene load is pending after it. */
	static bool Start(FKspSim& Sim, int32 Set, const FString& Name, bool bRestart);
	/** False when the scene has no lesson. */
	static bool State(FKspSim& Sim, FKspTutorialState& Out);
	static bool Window(FKspSim& Sim, FKspTutorialWindow& Out);
	/** KSPCORE_CMD_TUTORIAL_PRESS. */
	static void Press(FKspSim& Sim, int32 Item, uint32 Serial);
	/** KSPCORE_CMD_TUTORIAL_NAVBALL (NavBallToggle). */
	static void ToggleNavball(FKspSim& Sim);
};
