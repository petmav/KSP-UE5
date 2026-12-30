// WP-UE-62: part variants on the game's own models. Local only: it reads a game copy (-KspGameRoot). Run: Scripts\test.ps1 -Filter KspUe5.Variants
#include "CoreMinimal.h"
#include "KspModel.h"
#include "KspPartAssets.h"
#include "KspSim.h"
#include "KspSimSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

// Every variant of every stock part: its textures are in the game database, its objects are in the model, its commands find a material.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspVariantSweepTest, "KspUe5.Variants.Sweep",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FKspVariantSweepTest::RunTest(const FString&)
{
	const FKspGameConfig Config = UKspSimSubsystem::DefaultGameConfig();
	if (!FPaths::DirectoryExists(FPaths::Combine(Config.GameRoot, TEXT("GameData"))))
	{
		AddError(FString::Printf(TEXT("no game copy at %s: this test is local only"), *Config.GameRoot));
		return false;
	}
	if (FKspGame::IsInitialised() && !(FKspGame::GetConfig() == Config) && !FKspGame::Shutdown())
	{
		AddError(TEXT("core is initialised with another configuration and a sim is running"));
		return false;
	}
	FString Error;
	if (!FKspGame::Init(Config, Error))
	{
		AddError(FString::Printf(TEXT("FKspGame::Init failed: %s"), *Error));
		return false;
	}
	const TArray<uint32> Ids = FKspModels::VariantParts();
	TestTrue(FString::Printf(TEXT("part types with variants: %d"), Ids.Num()), Ids.Num() > 60);

	UKspPartAssets* Assets = NewObject<UKspPartAssets>(GetTransientPackage());
	Assets->AddToRoot();
	int32 Variants = 0, Commands = 0, Objects = 0, Changed = 0, Hidden = 0, NoModel = 0;
	TArray<FString> Faults, Unchanged;
	for (const uint32 Id : Ids)
	{
		const FString Part = FKspGame::ModelName(Id);
		const FKspPartTemplate& Template = Assets->GetTemplate(Id);
		NoModel += Template.Nodes.IsEmpty() ? 1 : 0;
		const int32 Count = FKspModels::VariantCount(Id);
		int32 Defaults = 0;
		for (int32 V = 0; V < Count; ++V)
		{
			FKspVariantLook Look;
			if (!FKspModels::VariantLook(Id, V, Look))
			{
				Faults.Add(FString::Printf(TEXT("%s %d: no look"), *Part, V));
				continue;
			}
			++Variants;
			Defaults += Look.bDefault ? 1 : 0;
			Commands += Look.Commands.Num();
			Objects += Look.Objects.Num();
			const FKspPartLook& Made = Assets->GetLook(Id, V);
			int32 Nodes = 0;
			for (const TArray<UMaterialInterface*>& Materials : Made.Materials)
			{
				Nodes += Materials.IsEmpty() ? 0 : 1;
			}
			Changed += Nodes;
			Hidden += Made.Hidden.Num();
			const FString Where = FString::Printf(TEXT("%s '%s'"), *Part, *Look.Name);
			for (const FString& Url : Made.MissingTextures)
			{
				Faults.Add(Where + TEXT(": no texture ") + Url);
			}
			for (const FString& Object : Made.MissingObjects)
			{
				Faults.Add(Where + TEXT(": no object ") + Object);
			}
			for (const FString& Command : Made.UnusedCommands)
			{
				Unchanged.Add(Where + TEXT(": no material takes ") + Command);
			}
			if (!Look.Commands.IsEmpty() && Nodes == 0)
			{
				Unchanged.Add(Where + TEXT(": has commands and no mesh changes"));
			}
		}
		if (Defaults != 1)
		{
			Faults.Add(FString::Printf(TEXT("%s: %d default variants"), *Part, Defaults));
		}
	}
	AddInfo(FString::Printf(TEXT("%d part types (%d without a model), %d variants, %d material commands, %d object switches: %d mesh nodes with other materials, %d nodes hidden"),
		Ids.Num(), NoModel, Variants, Commands, Objects, Changed, Hidden));
	AddInfo(FString::Printf(TEXT("part assets: %s"), *Assets->DescribeStats()));
	for (const FString& Fault : Faults)
	{
		AddInfo(Fault);
	}
	for (const FString& Line : Unchanged)
	{
		AddInfo(Line);
	}
	TestEqual(TEXT("textures and objects that are not found"), Faults.Num(), 0);
	TestEqual(TEXT("materials with an unknown shader"), Assets->GetStats().UnknownShaders.Num(), 0);
	TestEqual(TEXT("textures that could not be used"), Assets->GetStats().UnusableTextures, 0);
	TestTrue(TEXT("variants change meshes and hide objects"), Changed > 100 && Hidden > 100);

	Assets->RemoveFromRoot();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestTrue(TEXT("core shuts down"), FKspGame::Shutdown());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
