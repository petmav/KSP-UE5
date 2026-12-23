#pragma once

#include "CoreMinimal.h"
#include "KspDebugWindow.h"
#include "Subsystems/WorldSubsystem.h"

#include "KspDebugSubsystem.generated.h"

class FKspInputDevice;
class UKspSimSubsystem;

/**
 * The debug window in the game (WP-UE-58): Alt+F12 opens and closes SKspDebugWindow in any scene a sim runs, its console and pages go to
 * core's kspcore_debug.h. While a text field of the window has the keyboard the input device takes no keyboard key, so nothing typed
 * reaches the ship; Escape then closes the window. It stands beside the sim subsystem and the scene director and changes neither.
 */
UCLASS()
class KSPSHELL_API UKspDebugSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UKspDebugSubsystem, STATGROUP_Tickables); }

	bool IsOpen() const { return bOpen; }
	/** Without a sim nothing opens. */
	void Open();
	void Close();
	void Toggle() { bOpen ? Close() : Open(); }

	/** The window; null before it was first opened. */
	TSharedPtr<SKspDebugWindow> GetWindow() const { return Window; }
	const FKspConsoleLog& GetLog() const { return Log; }

private:
	UKspSimSubsystem* Sim() const;
	/** A scene is being built behind the loading screen: core is not asked anything. */
	bool IsLoading() const;
	void Hook(FKspInputDevice& Device);
	/** A line of the console, echoed with its answer. */
	void RunLine(const FString& Line, bool bFromButton);
	void SetValue(const FString& Group, const FString& Name, double Value);
	/** Reads the shown page from core. */
	void Refresh();

	TSharedPtr<SKspDebugWindow> Window;
	FKspConsoleLog Log;
	bool bOpen = false;
	bool bInViewport = false;
	bool bCursorWasShown = false;
	double SinceRefresh = 0.0;
};
