#include "KspTutorialHost.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "KspAudioSubsystem.h"
#include "KspEditorUi.h"
#include "KspSceneDirector.h"
#include "KspHudAssets.h"
#include "KspInstructorView.h"
#include "KspPartAssets.h"
#include "KspSceneFlow.h"
#include "KspScreenLayers.h"
#include "KspShell.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "KspTutorialWindow.h"
#include "Misc/Paths.h"

const FSlateBrush* FKspLessonPictures::Get(const FString& Relative)
{
	if (Relative.IsEmpty())
	{
		return nullptr;
	}
	if (const TUniquePtr<FSlateBrush>* Found = Brushes.Find(Relative))
	{
		return Found->Get();
	}
	const FString Game = FKspGame::GetConfig().GameRoot;
	const bool bPath = Relative.EndsWith(TEXT(".png"));
	TArray<FString> Files;
	if (bPath)
	{
		Files.Add(FPaths::Combine(Game, Relative));
		Files.Add(FPaths::Combine(ExtractionRoot, TEXT("training"), Relative));
	}
	else
	{
		Files.Add(FPaths::Combine(Game, TEXT("GameData"), Relative + TEXT(".png")));
		Files.Add(FPaths::Combine(ExtractionRoot, TEXT("training"), TEXT("GameData"), Relative + TEXT(".png")));
		Files.Add(FPaths::Combine(ExtractionRoot, TEXT("training"), TEXT("images"), Relative + TEXT(".png")));
	}
	TUniquePtr<FSlateBrush>& Slot = Brushes.Add(Relative);
	for (const FString& File : Files)
	{
		// the mirror's pictures are empty stand-ins
		if (IFileManager::Get().FileSize(*File) <= 0)
		{
			continue;
		}
		if (UTexture2D* Texture = FImageUtils::ImportFileAsTexture2D(File))
		{
			Textures.Emplace(Texture);
			Slot = MakeUnique<FSlateBrush>();
			Slot->SetResourceObject(Texture);
			Slot->ImageSize = FVector2f(float(Texture->GetSizeX()), float(Texture->GetSizeY()));
			break;
		}
	}
	return Slot.Get();
}

// ---- the flight -----------------------------------------------------------------------------------------------------------

FKspTutorialHost::FKspTutorialHost() = default;

FKspTutorialHost::~FKspTutorialHost()
{
	Close();
}

void FKspTutorialHost::Close()
{
	if (InViewport && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(InViewport.ToSharedRef());
	}
	InViewport.Reset();
	Window.Reset();
	Instructor.Reset();
	State = FKspTutorialState();
	Model = FKspTutorialWindow();
	bLesson = false;
	AnimationSerial = SoundSerial = 0;
}

bool FKspTutorialHost::IsPointerOver() const
{
	return Window && Window->IsPointerOver();
}

void FKspTutorialHost::Press(int32 Item)
{
	if (Sim)
	{
		FKspTutorial::Press(*Sim, Item, Model.Serial);
	}
}

void FKspTutorialHost::SetLayer(int32 InLayer)
{
	if (InLayer == Layer)
	{
		return;
	}
	Layer = InLayer;
	if (InViewport && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(InViewport.ToSharedRef());
		InViewport.Reset();   // back in Update, at its new place
	}
}

void FKspTutorialHost::Attach(UWorld* World)
{
	if (!InViewport && GEngine && GEngine->GameViewport && World->GetGameViewport() == GEngine->GameViewport && World->GetFirstPlayerController())
	{
		InViewport = Window;
		GEngine->GameViewport->AddViewportWidgetContent(InViewport.ToSharedRef(), Layer > 0 ? Layer : KspScreenLayer::Dialogs);
	}
}

void FKspTutorialHost::Update(UWorld* World, FKspSim& InSim, const TSharedPtr<FKspHudAssets>& Assets, UKspPartAssets& Parts, double Dt)
{
	Sim = &InSim;
	FKspTutorialState Now;
	if (!FKspTutorial::State(InSim, Now))
	{
		if (bLesson)
		{
			Close();
		}
		return;
	}
	State = MoveTemp(Now);
	bLesson = true;
	Model = FKspTutorialWindow();   // a lesson that has finished answers nothing
	FKspTutorial::Window(InSim, Model);
	if (!Model.bShown || !Assets)
	{
		// the lesson has closed its window (its end, or between pages)
		if (InViewport && GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(InViewport.ToSharedRef());
		}
		InViewport.Reset();
		Window.Reset();
		if (!State.bActive)
		{
			Instructor.Reset();
			State.Locked = 0;
		}
		return;
	}
	Pictures.ExtractionRoot = FKspGame::GetConfig().ExtractionRoot;
	const bool bPortrait = State.bInstructorShown && !State.Instructor.IsEmpty();
	if (bPortrait)
	{
		if (!Instructor.IsValid())
		{
			Instructor.Reset(NewObject<UKspInstructorView>(World));
			Instructor->Folder = Pictures.ExtractionRoot.IsEmpty() ? FString() : FPaths::Combine(Pictures.ExtractionRoot, TEXT("instructors"));
			AnimationSerial = 0;
		}
		Instructor->Show(State.Instructor, Parts);
		if (State.AnimationSerial != AnimationSerial)
		{
			AnimationSerial = State.AnimationSerial;
			Instructor->Play(State.AnimationClip);
		}
		Instructor->Tick(Dt);
	}
	if (State.SoundSerial != SoundSerial)
	{
		SoundSerial = State.SoundSerial;
		if (!State.Sound.IsEmpty())
		{
			// KerbalInstructor.PlayEmote: AudioSource.PlayOneShot at GameSettings.VOICE_VOLUME
			Voice = State.Sound;
			++Voices;
			if (UKspAudioSubsystem* Audio = World->GetSubsystem<UKspAudioSubsystem>())
			{
				Audio->Voice(State.Sound);
			}
		}
	}
	if (!Window)
	{
		Window = SNew(SKspTutorialWindow, Assets.ToSharedRef())
			.OnPress_Lambda([this](int32 Item) { Press(Item); })
			.Picture_Lambda([this](const FString& Name) { return Pictures.Get(Name); })
			.Portrait_Lambda([this]() -> const FSlateBrush* { return Instructor.IsValid() ? Instructor->Brush() : nullptr; });
		// in the VAB / SPH the place TutorialScenario gives is partly over the staging list, which lessons ask the player to drag in
		Window->SetRightKeep([Where = TWeakObjectPtr<UWorld>(World)](float Height)
		{
			const UKspSceneDirector* Director = Where.IsValid() ? Where->GetSubsystem<UKspSceneDirector>() : nullptr;
			return Director && Director->GetEditor() ? SKspEditorUi::RightKeep(Height) : 0.0f;
		});
	}
	Window->Update(Model, State.CharacterName);
	Attach(World);
}

// ---- the main menu's lists -----------------------------------------------------------------------------------------------

FKspTrainingMenu::FKspTrainingMenu(UKspSimSubsystem& InSim, TSharedRef<FKspHudAssets> InAssets)
	: Sim(InSim), Assets(InAssets)
{
}

FKspTrainingMenu::~FKspTrainingMenu()
{
	Close();
}

bool FKspTrainingMenu::Open(int32 InSet)
{
	Close();
	FKspSim* Core = Sim.MutableSim();
	FKspTrainingView View;
	Set = InSet;
	View.bScenarios = InSet == FKspTutorial::Scenarios;
	if (!Core || !FKspTutorial::List(*Core, InSet, View.Entries))
	{
		return false;
	}
	const auto Label = [&View](const TCHAR* Name, const TCHAR* Tag) { View.Labels.Add(FName(Name), FKspSceneFlow::Localize(Tag)); };
	// ScenarioSet's descriptions, and ScenarioLoadDialog's texts (ScenarioLoadDialog.cs:185, :465, :520)
	View.Header = FKspSceneFlow::Localize(View.bScenarios ? TEXT("#autoLOC_7001034") : TEXT("#autoLOC_7001035"));
	Label(TEXT("select_title"), TEXT("#autoLOC_464934"));
	Label(TEXT("select_text"), TEXT("#autoLOC_464935"));
	Label(TEXT("start"), TEXT("#autoLOC_5050040"));
	Label(TEXT("resume"), TEXT("#autoLOC_465260"));
	Label(TEXT("restart"), TEXT("#autoLOC_465208"));
	Label(TEXT("cancel"), TEXT("#autoLOC_190768"));
	Label(TEXT("restart_title"), TEXT("#autoLOC_465206"));
	Label(TEXT("restart_text"), TEXT("#autoLOC_465205"));
	Label(TEXT("yes"), TEXT("#autoLOC_465208"));
	Label(TEXT("no"), TEXT("#autoLOC_465209"));
	// the shell's own: entries whose lesson is not ported (core's supported 0)
	View.Labels.Add(TEXT("unsupported_short"), TEXT("(lesson not there yet)"));
	View.Labels.Add(TEXT("unsupported"), TEXT("The lesson itself is not there yet: the craft and the game load without it."));
	Pictures.ExtractionRoot = FKspGame::GetConfig().ExtractionRoot;
	Widget = SNew(SKspTrainingList, View, Assets)
		.Banner_Lambda([this](const FString& File) { return Pictures.Get(File); })
		.OnStart_Lambda([this](const FString& Name, bool bRestart)
		{
			if (Start)
			{
				Start(Set, Name, bRestart);
			}
		})
		.OnCancel_Lambda([this]
		{
			if (Cancelled)
			{
				Cancelled();
			}
		});
	UWorld* World = Sim.GetWorld();
	if (GEngine && GEngine->GameViewport && World->GetGameViewport() == GEngine->GameViewport)
	{
		InViewport = Widget;
		GEngine->GameViewport->AddViewportWidgetContent(InViewport.ToSharedRef(), 30);
		if (APlayerController* Controller = World->GetFirstPlayerController())
		{
			Controller->SetShowMouseCursor(true);
		}
	}
	return true;
}

void FKspTrainingMenu::Close()
{
	if (InViewport && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(InViewport.ToSharedRef());
	}
	InViewport.Reset();
	Widget.Reset();
}
