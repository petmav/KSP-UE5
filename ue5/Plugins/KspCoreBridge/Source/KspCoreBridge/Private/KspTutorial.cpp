#include "KspTutorial.h"

#include "KspCoreBridge.h"
#include "kspcore/kspcore_tutorial.h"

bool FKspTutorial::List(FKspSim& Sim, int32 Set, TArray<FKspTraining>& Out)
{
	Out.Reset();
	FKspFpGuard Guard;
	const int Count = Sim.Handle ? kspcore_training_count(Sim.Handle, Set) : -1;
	for (int32 I = 0; I < Count; ++I)
	{
		kspcore_training T;
		FMemory::Memzero(T);
		T.struct_size = sizeof(T);
		if (kspcore_training_get(Sim.Handle, Set, I, &T) != 1)
		{
			return false;
		}
		FKspTraining& E = Out.AddDefaulted_GetRef();
		E.bSupported = T.supported != 0;
		E.bCompatible = T.compatible != 0;
		E.bResumable = T.resumable != 0;
		E.Name = UTF8_TO_TCHAR(T.name);
		E.Title = UTF8_TO_TCHAR(T.title);
		E.Description = UTF8_TO_TCHAR(T.description);
		E.Lesson = UTF8_TO_TCHAR(T.lesson);
		E.LinkCaption = UTF8_TO_TCHAR(T.link_caption);
		E.LinkUrl = UTF8_TO_TCHAR(T.link_url);
		E.Banner = UTF8_TO_TCHAR(T.banner);
	}
	return Count >= 0;
}

bool FKspTutorial::Start(FKspSim& Sim, int32 Set, const FString& Name, bool bRestart)
{
	FKspFpGuard Guard;
	return Sim.Handle && kspcore_training_start(Sim.Handle, Set, TCHAR_TO_UTF8(*Name), bRestart ? 1 : 0) == 1;
}

bool FKspTutorial::State(FKspSim& Sim, FKspTutorialState& Out)
{
	FKspFpGuard Guard;
	kspcore_tutorial_state S;
	FMemory::Memzero(S);
	S.struct_size = sizeof(S);
	if (!Sim.Handle || kspcore_tutorial_get_state(Sim.Handle, &S) != 1)
	{
		return false;
	}
	Out.bActive = S.active != 0;
	Out.bCompleted = S.completed != 0;
	Out.bInstructorShown = S.instructor_shown != 0;
	Out.Lesson = UTF8_TO_TCHAR(S.lesson);
	Out.Page = UTF8_TO_TCHAR(S.page);
	Out.Instructor = UTF8_TO_TCHAR(S.instructor);
	Out.CharacterName = UTF8_TO_TCHAR(S.character_name);
	Out.Animation = UTF8_TO_TCHAR(S.animation);
	Out.AnimationClip = UTF8_TO_TCHAR(S.animation_clip);
	Out.Sound = UTF8_TO_TCHAR(S.sound);
	Out.AnimationSerial = S.animation_serial;
	Out.SoundSerial = S.sound_serial;
	Out.Locked = S.locked;
	Out.bNavballShown = S.navball_shown != 0;
	Out.bNavballManeuver = S.navball_maneuver != 0;
	return true;
}

bool FKspTutorial::Window(FKspSim& Sim, FKspTutorialWindow& Out)
{
	FKspFpGuard Guard;
	kspcore_tutorial_window W;
	FMemory::Memzero(W);
	W.struct_size = sizeof(W);
	if (!Sim.Handle || kspcore_tutorial_get_window(Sim.Handle, &W) != 1)
	{
		return false;
	}
	Out.bShown = W.shown != 0;
	Out.Serial = W.serial;
	Out.Title = UTF8_TO_TCHAR(W.title);
	Out.Page = UTF8_TO_TCHAR(W.page);
	Out.X = W.x;
	Out.Y = W.y;
	Out.Width = W.width;
	Out.Height = W.height;
	Out.Items.Reset(int32(W.item_count));
	for (uint32 I = 0; I < W.item_count; ++I)
	{
		const kspcore_tutorial_item& S = W.items[I];
		FKspTutorialItem& Item = Out.Items.AddDefaulted_GetRef();
		Item.Kind = EKspTutorialItem(S.kind);
		Item.Text = UTF8_TO_TCHAR(S.text);
		Item.Image = UTF8_TO_TCHAR(S.image);
		Item.Size = FVector2f(S.width, S.height);
		Item.Uv = FBox2f(FVector2f(S.u, S.v), FVector2f(S.u + S.uw, S.v + S.vh));
		Item.Tint = FLinearColor(S.r, S.g, S.b, S.a);
		Item.bEnabled = S.enabled != 0;
	}
	return true;
}

void FKspTutorial::Press(FKspSim& Sim, int32 Item, uint32 Serial)
{
	Sim.SubmitCommand(KSPCORE_CMD_TUTORIAL_PRESS, Item, int32(Serial));
}

void FKspTutorial::ToggleNavball(FKspSim& Sim)
{
	Sim.SubmitCommand(KSPCORE_CMD_TUTORIAL_NAVBALL, 0);
}
