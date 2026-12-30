#pragma once

#include "CoreMinimal.h"
#include "Framework/Application/IInputProcessor.h"
#include "InputCoreTypes.h"
#include "KspSim.h"

/**
 * The input device (WP-UE-08, ue5/DESIGN.md 5.1, decision D12): the shell reports raw device state, KSP's own bindings in core decide
 * what a key does. It collects Unreal's key and mouse events (as a Slate input pre-processor: before any widget, consuming only
 * the debug window's own two presses) and
 * hands core one frame of UnityEngine.Input-shaped state: keys that went down, keys that went up, keys held, mouse position, delta,
 * buttons and wheel.
 *
 * Keys are UnityEngine.KeyCode numbers (decompiled/KSP-Decompiled/Unity/UnityEngine.CoreModule/UnityEngine/KeyCode.cs). Unity names a
 * key by its place on a US keyboard, as Unreal's FKey does. The KeyCodes no Unreal key produces are listed with the reason
 * (UnmappedKeyCodes); the automation test KspUe5.Input.KeyCodeTable checks that table and list together cover the enum.
 *
 * Unity's input-manager mouse axes ("Mouse X", "Mouse Y", "Mouse ScrollWheel") are reported for the camera controllers, with the
 * sensitivities of a new Unity project (MouseAxisSensitivity, ScrollWheelSensitivity). ASSUMPTION: KSP's own values are in the game's
 * InputManager asset, which is not extracted.
 *
 * Not reported yet: Input.inputString (typed characters reach Slate text widgets, not a pre-processor) and joystick axes.
 */
class KSPSHELL_API FKspInputDevice : public IInputProcessor
{
public:
	/** "Mouse X" / "Mouse Y" per pixel of cursor movement, "Mouse ScrollWheel" per wheel notch: Unity's new-project defaults. */
	static constexpr float MouseAxisSensitivity = 0.1f;
	static constexpr float ScrollWheelSensitivity = 0.1f;

	/** The KeyCodes of an Unreal key: none, one, or two (a gamepad button is JoystickButtonN and Joystick1ButtonN). */
	static void KeyCodesOf(const FKey& Key, TArray<int32, TInlineAllocator<2>>& Out);

	struct FUnmapped
	{
		int32 KeyCode;
		const TCHAR* Reason;
	};
	/** KeyCode values no Unreal key maps to, each with the reason. */
	static TConstArrayView<FUnmapped> UnmappedKeyCodes();
	/** Every KeyCode value some Unreal key maps to. */
	static TSet<int32> MappedKeyCodes();

	// ---- the debug window (WP-UE-58) ----
	/**
	 * Whether a text field of the shell has the keyboard. While it answers true no key of the keyboard reaches core: presses are not taken and
	 * what was held is released. Mouse and gamepad are not affected. Asked at every key press, so there is no frame of delay.
	 */
	TFunction<bool()> KeyboardCaptured;
	/** True while the pointer is over a widget this object does not know of (added to the frame's UI hover lock). */
	TFunction<bool()> ExtraUiHover;
	/**
	 * Alt+F12 presses since the previous call (DebugScreenSpawner.cs:47: F12 with the modifier key held). The F12 itself does not reach core,
	 * and the toggle also works while a text field has the keyboard.
	 */
	int32 TakeDebugToggles() { const int32 Out = DebugToggles; DebugToggles = 0; return Out; }
	/** Escape presses while a text field had the keyboard since the previous call. */
	int32 TakeDebugEscapes() { const int32 Out = DebugEscapes; DebugEscapes = 0; return Out; }

	/** GameSettings.MODIFIER_KEY's KeyCodes, which with F12 toggle the debug window. */
	void SetModifierKeys(TConstArrayView<int32> Codes);

	// ---- raw events (the Slate handlers below call these; tests inject through them) ----
	void KeyDown(const FKey& Key) { Press(Key); }
	/** KeyDown, answering true when the press was the debug window's (Alt+F12, or Escape in a text field) and Slate should not pass it on. */
	bool Press(const FKey& Key);
	void KeyUp(const FKey& Key);
	/** Cursor movement in pixels, Unreal's sense (y down). */
	void MouseMoved(const FVector2D& Delta);
	/** Wheel notches, positive away from the user. */
	void MouseWheel(float Delta);
	/** Forgets every held key and button (focus lost: no key-up will come). */
	void ReleaseAll();
	/**
	 * Forgets everything that has not been reported yet, and what is held: it belongs to a screen that is gone. While core's frames are held
	 * (main menu, loading screen) nobody takes frames, and without this the first frame of the new scene would get all of it at once: a name
	 * typed for a new game as key commands, the mouse's way over the menu as one jump of the camera.
	 */
	void Forget();

	/**
	 * The frame since the previous call. MousePosition is in viewport pixels with Unreal's origin (top left); it is reported to core
	 * with Unity's origin (bottom left). Clears the per-frame lists; held keys stay.
	 */
	void TakeFrame(FKspInputFrame& Out, const FIntPoint& ScreenSize, const FVector2D& MousePosition, bool bHasFocus, bool bUiHoverLock, float RealTimeSinceStartup);

	// ---- IInputProcessor ----
	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override {}
	virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override;
	virtual bool HandleKeyUpEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override;
	virtual bool HandleMouseMoveEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual bool HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual bool HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication& SlateApp, const FPointerEvent& InWheelEvent, const FPointerEvent* InGestureEvent) override;
	virtual const TCHAR* GetDebugName() const override { return TEXT("KspInputDevice"); }

private:
	bool IsCaptured() const { return KeyboardCaptured && KeyboardCaptured(); }
	/** Set while a key press of Slate is handled: another text field than the debug window's has the keyboard. Its keys are not core's. */
	bool bTyping = false;
	/** Releases the held keyboard keys (not mouse buttons or gamepad). */
	void ReleaseKeyboard();

	int32 DebugToggles = 0;
	int32 DebugEscapes = 0;
	/** The modifier key, LeftAlt or RightAlt unless rebound, and which of its codes are down, tracked whether or not the press reaches core. */
	TArray<int32, TInlineAllocator<2>> ModifierCodes = { 308, 307 };
	TSet<int32> ModifierHeld;
	/** In event order; a key is in Held from its down event to its up event. */
	TArray<int32> Down;
	TArray<int32> Up;
	TArray<int32> Held;
	FVector2D MouseDelta = FVector2D::ZeroVector;
	float Wheel = 0.0f;
};
