#pragma once

#include "CoreMinimal.h"
#include "KspInstructorView.h"
#include "KspTrainingList.h"
#include "KspTutorial.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"

class FKspHudAssets;
class FKspSim;
class SKspTutorialWindow;
class SWidget;
class UKspPartAssets;
class UKspSimSubsystem;
class UTexture2D;
class UWorld;

/**
 * The pictures of the training lists and the lessons: files of the game folder, else the copies of ue5/GameAssets/training (and of
 * images/ for the textures that are not files) that ue5/Tools/extract_instructor_models.py writes. Without either there is no picture.
 */
class KSPSHELL_API FKspLessonPictures
{
public:
	FKspLessonPictures() = default;
	UE_NONCOPYABLE(FKspLessonPictures);
	/** Relative: a file below the game folder ("saves/training/banners/x.png"), a texture url ("Squad/Tutorials/x") or an asset's name. */
	const FSlateBrush* Get(const FString& Relative);
	/** The extraction's root; empty: none. */
	FString ExtractionRoot;

private:
	TMap<FString, TUniquePtr<FSlateBrush>> Brushes;
	TArray<TStrongObjectPtr<UTexture2D>> Textures;
};

/**
 * A running lesson (WP-UE-57, -69): the window and the instructor in it, from core's kspcore_tutorial.h. Once per presented frame, in the
 * flight, the space center and the editor.
 */
class KSPSHELL_API FKspTutorialHost
{
public:
	FKspTutorialHost();
	~FKspTutorialHost();
	UE_NONCOPYABLE(FKspTutorialHost);

	void Update(UWorld* World, FKspSim& Sim, const TSharedPtr<FKspHudAssets>& Assets, UKspPartAssets& Parts, double Dt);
	void Close();
	bool IsPointerOver() const;
	/** The window's ZOrder in the viewport: above the screen the scene has (the career panels lie higher than the flight's). */
	void SetLayer(int32 InLayer);
	/** The lesson's input locks (ControlTypes); 0 without one. */
	uint64 GetLocks() const { return State.Locked; }
	/** A lesson is loaded in this flight (its window may be closed). */
	bool HasLesson() const { return bLesson; }
	const FKspTutorialState& GetState() const { return State; }
	TSharedPtr<SKspTutorialWindow> GetWindow() const { return Window; }
	UKspInstructorView* GetInstructor() const { return Instructor.Get(); }
	/** The last voice clip played, and how many were. */
	const FString& GetVoice() const { return Voice; }
	int32 GetVoiceCount() const { return Voices; }

private:
	void Press(int32 Item);
	void Attach(UWorld* World);

	FKspSim* Sim = nullptr;
	FKspLessonPictures Pictures;
	TSharedPtr<SKspTutorialWindow> Window;
	TSharedPtr<SWidget> InViewport;
	TStrongObjectPtr<UKspInstructorView> Instructor;
	FKspTutorialState State;
	FKspTutorialWindow Model;
	bool bLesson = false;
	uint32 AnimationSerial = 0, SoundSerial = 0;
	int32 Layer = 0;
	FString Voice;
	int32 Voices = 0;
};

/** The main menu's "Training" and "Scenarios" lists while one is open. */
class KSPSHELL_API FKspTrainingMenu
{
public:
	FKspTrainingMenu(UKspSimSubsystem& InSim, TSharedRef<FKspHudAssets> InAssets);
	~FKspTrainingMenu();
	UE_NONCOPYABLE(FKspTrainingMenu);

	/** ScenarioSet (FKspTutorial::Trainings or Scenarios). False with core's reason. */
	bool Open(int32 Set);
	void Close();
	bool IsOpen() const { return Widget.IsValid(); }
	int32 GetSet() const { return Set; }
	TSharedPtr<SKspTrainingList> GetWidget() const { return Widget; }

	/** An entry is to be started. */
	TFunction<void(int32 Set, const FString& Name, bool bRestart)> Start;
	/** The list was left. */
	TFunction<void()> Cancelled;

private:
	UKspSimSubsystem& Sim;
	TSharedRef<FKspHudAssets> Assets;
	FKspLessonPictures Pictures;
	TSharedPtr<SKspTrainingList> Widget;
	TSharedPtr<SWidget> InViewport;
	int32 Set = 0;
};
