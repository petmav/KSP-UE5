// WP-UE-69: the three construction lessons in the shell, from the training list to their last page. Included by KspEditorTests.cpp (it uses
// that file's FFlow). Parts are placed with the pointer and the game's keys, buttons are pressed on the widgets; what could only be set with a
// command is counted and named in the log. Needs the game's parts (-KspGameRoot) for the attach nodes.

namespace KspLessonTest
{
	using KspEditorTest::FFlow;
	using KspEditorTest::ViewSize;

	struct FLesson
	{
		FFlow F;
		FAutomationTestBase& T;
		/** Pages done with pointer, keys and buttons only, and those where something was set by a command. */
		TArray<FString> ByHand, Set;
		bool bSetNow = false;
		bool bFailed = false;

		explicit FLesson(FAutomationTestBase& InT)
			: F(InT), T(InT)
		{
		}

		FKspTutorialHost& Host() { return *F.Sim->GetTutorial(); }
		SKspTutorialWindow* Window() { return F.Sim->GetTutorial() ? F.Sim->GetTutorial()->GetWindow().Get() : nullptr; }
		FString Page() { return Window() ? Window()->GetWindow().Page : FString(); }
		FKspSim& Core() { return *F.Sim->MutableSim(); }

		bool Start(const TCHAR* Training)
		{
			if (!F.Start())
			{
				return false;
			}
			if (!F.Pump(TEXT("the main menu"), [this] { return F.Director->GetState() == EKspShellState::MainMenu; }))
			{
				return false;
			}
			T.TestTrue(TEXT("the training button"), F.Director->Press(UKspSceneDirector::Training));
			F.Tick(3);
			FKspTrainingMenu* Menu = F.Director->GetTraining();
			if (!T.TestNotNull(TEXT("the training list"), Menu))
			{
				return false;
			}
			const TSharedPtr<SKspTrainingList> List = Menu->GetWidget();
			T.TestTrue(TEXT("its entry"), List->Press(FName(*(FString(TEXT("entry_")) + Training))));
			F.Tick(2);
			T.TestTrue(TEXT("start"), List->Press(TEXT("load")) || List->Press(TEXT("restart")));
			return F.Pump(TEXT("the space center"), [this]
			{
				// the loading screen waits for shaders, which a test's ticks give no time
				if (GShaderCompilingManager && F.Director->GetState() == EKspShellState::Loading)
				{
					GShaderCompilingManager->FinishAllCompilation();
				}
				return F.Director->GetState() == EKspShellState::SpaceCenter && Window() != nullptr;
			}, 3000);
		}

		bool OpenVab()
		{
			T.TestTrue(TEXT("the VAB building"),
				F.Director->GetCareer()->Press(FString::Printf(TEXT("open:%d"), int32(KspCareerPanels::EBuilding::VehicleAssemblyBuilding))));
			return F.Pump(TEXT("the editor with the lesson's window"), [this]
			{
				if (GShaderCompilingManager && F.Director->GetState() == EKspShellState::Loading)
				{
					GShaderCompilingManager->FinishAllCompilation();
				}
				return F.Director->GetState() == EKspShellState::Editor && F.Director->GetEditor() && F.View().bValid && Window() != nullptr;
			}, 3000);
		}

		/** Presses the window's button: the last enabled one, which is Next. */
		bool Next()
		{
			SKspTutorialWindow* Shown = Window();
			return Shown && Shown->Press(Shown->FindButton());
		}

		/** Waits for the page, does the player's part, and leaves it by the page's button where the page does not leave by itself. */
		void Step(const TCHAR* Name, TFunction<void()> Do = nullptr)
		{
			if (bFailed)
			{
				return;
			}
			if (!F.Pump(*FString::Printf(TEXT("page %s (now %s)"), Name, *Page()), [this, Name] { return Page() == Name; }, 150))
			{
				bFailed = true;
				return;
			}
			bSetNow = false;
			F.Tick(3);
			if (Do)
			{
				Do();
			}
			F.Tick(5);
			if (Page() == Name)
			{
				const bool bPressed = Next();
				F.Tick(5);
				if (Page() == Name && !(Window() == nullptr))
				{
					T.AddError(FString::Printf(TEXT("page %s is not left (its button pressed: %d)"), Name, int32(bPressed)));
					FString Ship;
					for (const FKspEditorPart& P : F.View().Parts)
					{
						Ship += FString::Printf(TEXT(" %u:%s<%u>%s"), P.Id, *P.Name, P.ParentId, (P.Flags & KspEditorPartFlag::InShip) ? TEXT("") : TEXT("(loose)"));
					}
					T.AddInfo(TEXT("set by command: none; the ship was:") + Ship);
					bFailed = true;
					return;
				}
			}
			(bSetNow ? Set : ByHand).Add(Name);
		}

		void Report(const TCHAR* Lesson)
		{
			T.AddInfo(FString::Printf(TEXT("%s: %d pages by hand: %s"), Lesson, ByHand.Num(), *FString::Join(ByHand, TEXT(" "))));
			T.AddInfo(FString::Printf(TEXT("%s: %d pages with a value set: %s"), Lesson, Set.Num(), *FString::Join(Set, TEXT(" "))));
		}

		void Picture(const TCHAR* Name)
		{
			F.Over.Reset();
			if (Host().GetWindow())
			{
				F.Over.Add(Host().GetWindow().ToSharedRef());
			}
			F.Picture(Name);
			F.Over.Reset();
		}

		/** A command in place of the pointer: counted, and named in the log. */
		void Command(const TCHAR* Why, int32 Kind, int32 I0 = 0, int32 I1 = 0, double D0 = 0.0, const FString& Text = FString())
		{
			bSetNow = true;
			T.AddInfo(FString::Printf(TEXT("page %s: set by command: %s"), *Page(), Why));
			FKspEditor::Command(Core(), Kind, I0, I1, Text, D0);
			F.Tick(3);
		}

		uint32 Root() const { return F.View().RootId; }

		uint32 Named(const TCHAR* Name, uint32 Not = 0) const
		{
			for (const FKspEditorPart& P : F.View().Parts)
			{
				if (P.Name == Name && P.Id != Not && (P.Flags & KspEditorPartFlag::InShip) != 0)
				{
					return P.Id;
				}
			}
			return 0;
		}

		FVector At(uint32 Id) const
		{
			const FKspPartState* State = F.State(Id);
			return State ? State->Position : FVector::ZeroVector;
		}

		/**
		 * `Name` from the list onto the stack: under `Parent` (Up false) or on it. The pointer goes where the two nodes meet; a long part that
		 * the floor holds back is looked for up and down from there, as a player moves the pointer until it snaps.
		 */
		uint32 Stack(uint32 Parent, const TCHAR* Name, bool bUp = false, const TCHAR* OwnNode = nullptr)
		{
			if (bFailed)
			{
				return 0;
			}
			if (!F.PickIcon(Name) || !F.View().bHeld)
			{
				T.AddError(FString::Printf(TEXT("%s: not held"), Name));
				bFailed = true;
				return 0;
			}
			const uint32 Id = F.View().SelectedId;
			const TCHAR* On = bUp ? TEXT("top") : TEXT("bottom");
			const TCHAR* Own = OwnNode ? OwnNode : bUp ? TEXT("bottom") : TEXT("top");
			const auto Node = [this](uint32 PartId, const TCHAR* NodeId)
			{
				return F.View().Nodes.FindByPredicate([&](const FKspEditorNode& N) { return N.PartId == PartId && N.NodeId == NodeId; });
			};
			// the markers follow the held part: the pointer goes near the parent before they are read
			const FVector Near = At(Parent) + FVector(0.0, 0.0, bUp ? 150.0 : -150.0);
			F.LookFrom(Near, 180.0, 12.0);
			F.Aim(Near);
			F.Tick(3);
			const FKspEditorNode* Theirs = Node(Parent, On);
			const FKspEditorNode* Mine = Node(Id, Own);
			const FKspPartState* Held = F.State(Id);
			if (!Theirs || !Mine || !Held)
			{
				T.AddError(FString::Printf(TEXT("%s: no node markers (%s of %u, own %s)"), Name, On, Parent, Own));
				bFailed = true;
				return 0;
			}
			const FVector Target = Theirs->Position - (Mine->Position - Held->Position);
			F.LookFrom(Target, 180.0, 12.0);
			F.Aim(Target);
			const auto Snapped = [this, Parent, Id, Node, On, Own]
			{
				const FKspEditorNode* A = Node(Parent, On);
				const FKspEditorNode* B = Node(Id, Own);
				// onto the node, not onto the parent's skin: the two nodes lie together
				return F.View().bAttachPossible && F.View().AttachParentId == Parent && (!A || !B || FVector::Dist(A->Position, B->Position) < 15.0);
			};
			for (int32 I = 1; I <= 60 && !Snapped(); ++I)
			{
				F.Aim(Target + FVector(0.0, 0.0, 10.0 * ((I + 1) / 2) * (I % 2 == 1 ? 1.0 : -1.0)));
			}
			if (!F.View().bAttachPossible || F.View().AttachParentId != Parent)
			{
				T.AddError(FString::Printf(TEXT("%s: does not snap to part %u (possible %d, parent %u)"), Name, Parent, int32(F.View().bAttachPossible),
					F.View().AttachParentId));
				bFailed = true;
				return 0;
			}
			F.Click();
			T.TestFalse(FString::Printf(TEXT("%s: placed"), Name), F.View().bHeld);
			return Id;
		}

		void Symmetry(int32 Count)
		{
			for (int32 I = 0; I < 8 && F.View().SymmetryCount != Count; ++I)
			{
				F.Press(TEXT("symmetry"));
			}
		}

		/** `Name` on the side of `Parent`, `Up` metres above its origin, `Count` in symmetry: the pointer from the sides until it snaps there. */
		uint32 Side(uint32 Parent, const TCHAR* Name, double Up, int32 Count, double Yaw = 180.0)
		{
			if (bFailed)
			{
				return 0;
			}
			Symmetry(Count);
			if (!F.PickIcon(Name) || !F.View().bHeld)
			{
				T.AddError(FString::Printf(TEXT("%s: not held"), Name));
				bFailed = true;
				return 0;
			}
			const uint32 Id = F.View().SelectedId;
			// while the pointer is over a part with counterparts KSP gives the held part their number (EditorLogic): the count is set over the parent
			F.LookFrom(At(Parent) + FVector(0.0, 0.0, Up * 100.0), Yaw, 7.0);
			F.Aim(At(Parent) + FVector(0.0, 0.0, Up * 100.0));
			Symmetry(Count);
			for (int32 Try = 0; Try < 12; ++Try)
			{
				const FVector Target = At(Parent) + FVector(0.0, 0.0, Up * 100.0 + 15.0 * (Try / 4));
				F.LookFrom(Target, Yaw + 45.0 * (Try % 4) + 90.0 * (Try / 4), 7.0);
				F.Aim(Target);
				if (F.View().bAttachPossible && F.View().AttachParentId == Parent && F.View().SymmetryCount == Count)
				{
					F.Click();
					if (!F.View().bHeld)
					{
						Symmetry(1);
						return Id;
					}
				}
			}
			T.AddError(FString::Printf(TEXT("%s: not placed on the side of part %u (symmetry %d of %d, possible %d, parent %u)"), Name, Parent, F.View().SymmetryCount, Count,
				int32(F.View().bAttachPossible), F.View().AttachParentId));
			bFailed = true;
			return 0;
		}

		/** A click on a part of the ship takes it in the hand. */
		bool Grab(uint32 Id)
		{
			for (int32 Try = 0; Try < 6 && !F.View().bHeld; ++Try)
			{
				const FVector Target = At(Id) + FVector(0.0, 0.0, 10.0 * Try);
				F.LookFrom(Target, 180.0 + 60.0 * Try, 7.0);
				F.Aim(Target);
				F.Click();
			}
			return T.TestTrue(TEXT("a part is in the hand"), F.View().bHeld);
		}

		/** A short right click on the part opens its window. */
		bool OpenWindow(uint32 Id)
		{
			for (int32 Try = 0; Try < 8; ++Try)
			{
				const FVector Target = At(Id) + FVector(0.0, 0.0, 8.0 * (Try % 3));
				F.LookFrom(Target, 180.0 + 45.0 * Try, 7.0);
				F.Aim(Target);
				if (F.View().HoveredId != Id)
				{
					continue;
				}
				F.Sim->GetInputDevice()->KeyDown(EKeys::RightMouseButton);
				F.Tick(2);
				F.Sim->GetInputDevice()->KeyUp(EKeys::RightMouseButton);
				F.Tick(4);
				if (F.Editor().PartWindowId() == Id)
				{
					// the pointer away from the part again, or a click in the window would be the part's
					return true;
				}
			}
			return false;
		}

		void CloseWindow()
		{
			const TSharedPtr<SKspPartWindow> Shown = F.Editor().PartWindow();
			if (F.Editor().PartWindowId() != 0 && Shown)
			{
				const TSharedPtr<SWidget> Close = Shown->Control(TEXT("close"));
				StaticCastSharedPtr<SButton>(Close)->SimulateClick();
				F.Tick(3);
			}
		}

		/** A field of the part's window moved by a click on its slider; three tries, then set. */
		void Field(uint32 Id, const TCHAR* Name, double Value)
		{
			TArray<FKspPartWindowItem> Items;
			Core().ReadPartWindow(Id, Items);
			const FKspPartWindowItem* Item = Items.FindByPredicate([Name](const FKspPartWindowItem& I) { return I.Name == Name; });
			if (!T.TestNotNull(FString::Printf(TEXT("the field %s"), Name), Item))
			{
				return;
			}
			const int32 Module = Item->ModuleIndex;
			const double Min = Item->ControlMin, Max = Item->ControlMax, Step = FMath::Max(Item->ControlStep, 1.0e-4);
			const auto Now = [this, Id, Name]
			{
				TArray<FKspPartWindowItem> Read;
				Core().ReadPartWindow(Id, Read);
				const FKspPartWindowItem* Found = Read.FindByPredicate([Name](const FKspPartWindowItem& I) { return I.Name == Name; });
				return Found ? Found->ControlValue : -1.0e9;
			};
			if (OpenWindow(Id))
			{
				const TSharedPtr<SKspPartWindow> Shown = F.Editor().PartWindow();
				// three tries, each correcting the last one's miss
				double Fraction = (Value - Min) / FMath::Max(Max - Min, 1.0e-9);
				for (int32 Try = 0; Try < 3 && !FMath::IsNearlyEqual(Now(), Value, 0.51 * Step); ++Try)
				{
					KspTestSlider::ClickSlider(*Shown, Shown->Control(FName(*FString::Printf(TEXT("slider_%d_%s"), Module, Name))), Fraction, ViewSize);
					F.Tick(4);
					Fraction += (Value - Now()) / FMath::Max(Max - Min, 1.0e-9);
				}
			}
			if (!FMath::IsNearlyEqual(Now(), Value, 0.51 * Step))
			{
				bSetNow = true;
				T.AddInfo(FString::Printf(TEXT("page %s: set by command: the field %s (the slider gave %g)"), *Page(), Name, Now()));
				Core().SetPartField(Id, Module, Name, Value);
				F.Tick(3);
			}
			CloseWindow();
		}

		/** A resource's amount slider of the part's window; three tries, then set. */
		void Amount(uint32 Id, const TCHAR* Resource, double Fraction)
		{
			const auto Row = [this, Id, Resource]
			{
				TArray<FKspPartResourceRow> Rows;
				Core().ReadPartResources(Id, Rows);
				const FKspPartResourceRow* Found = Rows.FindByPredicate([Resource](const FKspPartResourceRow& R) { return R.Name == Resource; });
				return Found ? *Found : FKspPartResourceRow();
			};
			const double Wanted = Fraction * Row().MaxAmount;
			const auto Done = [&] { return FMath::Abs(Row().Amount - Wanted) <= FMath::Max(0.5, 0.001 * Row().MaxAmount); };
			if (OpenWindow(Id))
			{
				const TSharedPtr<SKspPartWindow> Shown = F.Editor().PartWindow();
				for (int32 Try = 0; Try < 3 && !Done(); ++Try)
				{
					KspTestSlider::ClickSlider(*Shown, Shown->Control(FName(*(FString(TEXT("amount_")) + Resource))), Fraction, ViewSize);
					F.Tick(4);
				}
			}
			if (!Done())
			{
				Command(*FString::Printf(TEXT("the amount of %s (the slider left %g of %g)"), Resource, Row().Amount, Row().MaxAmount),
					KspEditorCmd::ResourceAmount, int32(Id), 1, Wanted, Resource);
			}
			CloseWindow();
		}

		int32 StageOf(uint32 Id) const
		{
			const FKspEditorPart* P = F.Part(Id);
			return P ? P->Stage : -99;
		}

		void Category(const TCHAR* Name)
		{
			const FKspEditorCategory* C = F.Editor().UiData().Categories.FindByPredicate([Name](const FKspEditorCategory& E) { return E.Name == Name; });
			if (T.TestNotNull(FString::Printf(TEXT("the category %s"), Name), C))
			{
				F.Press(FString::Printf(TEXT("cat_%d_%d"), C->Group, C->Index));
			}
		}

		/** Out of the lesson: a training cannot be resumed from the editor, so its exit leads to the main menu (EditorLogic.exitEditor). */
		void Leave()
		{
			// a part left in the hand by a failed page
			if (F.View().bHeld)
			{
				F.Tap(EKeys::Delete);
			}
			F.Press(TEXT("exit"));
			if (F.Director->GetState() == EKspShellState::Editor && F.Editor().Dialog().bOpen)
			{
				F.Press(TEXT("dialog_discard"));
			}
			F.Pump(TEXT("the main menu"), [this] { return F.Director->GetState() == EKspShellState::MainMenu; }, 3000);
			F.Tick(10);
			T.TestTrue(TEXT("no lesson window over the main menu"), !Window());
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspLessonBasicTest, "KspUe5.Lesson.BasicConstruction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspLessonBasicTest::RunTest(const FString&)
{
	KspLessonTest::FLesson L(*this);
	if (!L.Start(TEXT("A_VesselConstruction")))
	{
		return false;
	}
	L.Step(TEXT("welcome"));
	L.Step(TEXT("overview"));
	L.Step(TEXT("spaceCenter"), [&L] { L.OpenVab(); });
	L.Step(TEXT("insideVAB"), [&L, this]
	{
		TestEqual(TEXT("no part in the list yet"), L.F.Editor().Widget()->ShownParts().Num(), 0);
		L.Picture(TEXT("lesson_basic_first"));
	});
	uint32 Pod = 0, Chute = 0, Booster = 0;
	L.Step(TEXT("selectPod"), [&L, &Pod, this]
	{
		TestEqual(TEXT("only the pod in the list"), L.F.Editor().Widget()->ShownParts(), TArray<FString>({ TEXT("mk1pod.v2") }));
		L.F.PickIcon(TEXT("mk1pod.v2"));
		Pod = L.Root();
	});
	L.Step(TEXT("camControls"));
	L.Step(TEXT("addParachute"), [&L, &Pod, &Chute]
	{
		L.Category(TEXT("Utility"));
		Chute = L.Stack(Pod, TEXT("parachuteSingle"), true);
	});
	// the lesson's way out and back: left through the editor's exit, resumed from the list it comes back to its saved start
	L.Step(TEXT("parachuteParams"), [&L, &Chute]
	{
		L.Field(Chute, TEXT("minAirPressureToOpen"), 0.2);
		L.Field(Chute, TEXT("deployAltitude"), 1000.0);
		L.Picture(TEXT("lesson_basic_params"));
	});
	L.Step(TEXT("addBacc"), [&L, &Pod, &Booster]
	{
		L.Category(TEXT("Engines"));
		Booster = L.Stack(Pod, TEXT("solidBooster1-1"));
	});
	L.Step(TEXT("removeBACC"), [&L, &Booster]
	{
		if (L.Grab(Booster))
		{
			L.F.Tap(EKeys::Delete);
			L.F.Tick(3);
		}
	});
	L.Step(TEXT("addFlea"), [&L, &Pod, &Booster]
	{
		L.Category(TEXT("Engines"));
		Booster = L.Stack(Pod, TEXT("solidBooster.sm.v2"));
		L.Picture(TEXT("lesson_basic_middle"));
	});
	L.Step(TEXT("staging"), [&L, &Booster]
	{
		// the stack's own buttons add the stage; its icons are moved by the command the widget sends
		L.F.Press(TEXT("stage_add_0"));
		L.Command(TEXT("the booster moved to stage 1"), KspEditorCmd::StageMovePart, int32(Booster), 1);
	});
	L.Step(TEXT("staging2"), [&L] { L.Picture(TEXT("lesson_basic_picture")); });
	L.Step(TEXT("nameSave1"), [&L]
	{
		// what the name box sends when it is left (typing into it needs a viewport)
		L.F.Editor().Act("ShipName", 0, 0, TEXT("My Rocket"));
		L.F.Tick(3);
	});
	L.Step(TEXT("conclusion"));
	L.Report(TEXT("Basic construction"));
	if (!L.bFailed)
	{
		L.F.Tick(10);
		TestTrue(TEXT("the lesson is completed and its window closed"), L.Host().GetState().bCompleted && !L.Window());
		TestTrue(TEXT("all categories are back"), L.F.Editor().Widget()->ShownParts().Num() > 0);
	}
	L.Leave();
	// a training cannot be resumed: its entry in the list starts it again, from its first page. It starts at the space center,
	// where this lesson keeps the VAB shut until its pages there are read.
	if (!L.bFailed && L.Start(TEXT("A_VesselConstruction")))
	{
		L.F.Tick(10);
		TestEqual(TEXT("the restarted lesson is at its first page"), L.Page(), FString(TEXT("welcome")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspLessonMidTest, "KspUe5.Lesson.IntermediateConstruction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspLessonMidTest::RunTest(const FString&)
{
	KspLessonTest::FLesson L(*this);
	if (!L.Start(TEXT("B_fmidEditor")))
	{
		return false;
	}
	L.Step(TEXT("welcome"), [&L] { L.OpenVab(); });
	L.Step(TEXT("overview"), [&L] { L.Picture(TEXT("lesson_mid_first")); });
	uint32 Pod = 0, Last = 0;
	L.Step(TEXT("newLoad"), [&L, &Pod, this]
	{
		L.F.Press(TEXT("open"));
		int32 Row = INDEX_NONE;
		const TArray<FKspEditorCraft>& Crafts = L.F.Editor().Dialog().Crafts;
		for (int32 I = 0; I < Crafts.Num(); ++I)
		{
			if (!Crafts[I].bStock && Crafts[I].Path.Contains(TEXT("Hopper")))
			{
				Row = I;
			}
		}
		if (!TestTrue(TEXT("the lesson's craft in the list"), Row != INDEX_NONE))
		{
			L.bFailed = true;
			return;
		}
		L.F.Press(FString::Printf(TEXT("craft_row_%d"), Row));
		L.F.Press(FString::Printf(TEXT("craft_load_%d"), Row));
		if (L.F.Editor().Dialog().bOpen)
		{
			L.F.Press(TEXT("dialog_discard"));
		}
		L.F.Tick(15);
		Pod = L.Root();
		uint32 Booster = L.Named(TEXT("solidBooster.sm"));
		if (!Booster)
		{
			Booster = L.Named(TEXT("solidBooster.sm.v2"));
		}
		if (TestTrue(TEXT("the craft's booster"), Booster != 0) && L.Grab(Booster))
		{
			L.F.Tap(EKeys::Delete);
			L.F.Tick(3);
		}
	});
	L.Step(TEXT("fixChute"), [&L] { L.Field(L.Named(TEXT("parachuteSingle")), TEXT("minAirPressureToOpen"), 0.75); });
	L.Step(TEXT("rename"), [&L]
	{
		L.F.Editor().Act("ShipName", 0, 0, TEXT("Hopper II"));
		L.F.Tick(3);
	});
	L.Step(TEXT("addGoo"), [&L] { L.Category(TEXT("Science")); });
	L.Step(TEXT("gooTest"), [&L, &Pod] { L.Side(Pod, TEXT("GooExperiment"), 0.05, 2); });
	L.Step(TEXT("addDecoupler"), [&L, &Pod, &Last]
	{
		L.Category(TEXT("Coupling"));
		Last = L.Stack(Pod, TEXT("Decoupler.1"));
	});
	L.Step(TEXT("autostageExplain"));
	L.Step(TEXT("placeTanks"), [&L, &Last]
	{
		L.Category(TEXT("Fuel Tanks"));
		for (int32 I = 0; I < 5; ++I)
		{
			Last = L.Stack(Last, TEXT("fuelTankSmallFlat"));
		}
		L.Picture(TEXT("lesson_mid_middle"));
	});
	L.Step(TEXT("placeEngine"), [&L, &Last]
	{
		L.Category(TEXT("Engines"));
		L.Stack(Last, TEXT("liquidEngine2.v2"));
	});
	L.Step(TEXT("placeFins"), [&L, &Last]
	{
		L.Category(TEXT("Aerodynamics"));
		L.Side(Last, TEXT("basicFin"), 0.0, 4);
	});
	L.Step(TEXT("conclusion"), [&L] { L.Picture(TEXT("lesson_mid_end")); });
	L.Report(TEXT("Intermediate construction"));
	if (!L.bFailed)
	{
		L.F.Tick(10);
		TestTrue(TEXT("the lesson is completed"), L.Host().GetState().bCompleted);
	}
	L.Leave();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKspLessonAdvancedTest, "KspUe5.Lesson.AdvancedConstruction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FKspLessonAdvancedTest::RunTest(const FString&)
{
	KspLessonTest::FLesson L(*this);
	if (!L.Start(TEXT("B_gadvancedConstr")))
	{
		return false;
	}
	L.Step(TEXT("welcome"), [&L] { L.OpenVab(); });
	L.Step(TEXT("overview"), [&L] { L.Picture(TEXT("lesson_adv_first")); });
	L.Step(TEXT("undoRedo"));
	uint32 Pod = 0, Dec = 0, Mono = 0, Flat = 0, Tank = 0, Upper = 0, LowDec = 0, Low = 0, T45 = 0, Radial = 0, Solid = 0;
	L.Step(TEXT("grabPod"), [&L, &Pod]
	{
		L.F.PickIcon(TEXT("mk1pod.v2"));
		Pod = L.Root();
	});
	L.Step(TEXT("addChute"), [&L, &Pod]
	{
		L.Category(TEXT("Utility"));
		L.Stack(Pod, TEXT("parachuteSingle"), true);
	});
	L.Step(TEXT("chuteParams"), [&L] { L.Field(L.Named(TEXT("parachuteSingle")), TEXT("minAirPressureToOpen"), 0.75); });
	L.Step(TEXT("overviewUpper"));
	L.Step(TEXT("addDecoupler"), [&L, &Pod, &Dec]
	{
		L.Category(TEXT("Coupling"));
		Dec = L.Stack(Pod, TEXT("Decoupler.1"));
	});
	L.Step(TEXT("addRCSTank"), [&L, &Dec, &Mono]
	{
		L.Category(TEXT("Fuel Tanks"));
		Mono = L.Stack(Dec, TEXT("RCSFuelTank"));
	});
	L.Step(TEXT("tweakRCSTank"), [&L, &Mono]
	{
		TArray<FKspPartResourceRow> Rows;
		L.Core().ReadPartResources(Mono, Rows);
		const double Max = Rows.IsEmpty() ? 750.0 : Rows[0].MaxAmount;
		L.Amount(Mono, TEXT("MonoPropellant"), 100.0 / Max);
	});
	L.Step(TEXT("addT100"), [&L, &Mono, &Flat, &Tank]
	{
		L.Category(TEXT("Fuel Tanks"));
		Flat = L.Stack(Mono, TEXT("fuelTankSmallFlat"));
		Tank = L.Stack(Flat, TEXT("fuelTank"));
	});
	L.Step(TEXT("add909"), [&L, &Tank, &Upper]
	{
		L.Category(TEXT("Engines"));
		Upper = L.Stack(Tank, TEXT("liquidEngine3.v2"));
	});
	L.Step(TEXT("turnOnCoM"), [&L, this]
	{
		L.F.Press(TEXT("overlay_0"));
		TestTrue(TEXT("core has the centre of mass marker on"), L.F.View().bComShown);
	});
	L.Step(TEXT("moveCoM"), [&L, &Flat, &Tank]
	{
		L.Picture(TEXT("lesson_adv_com"));
		for (const uint32 Id : { Flat, Tank })
		{
			L.Amount(Id, TEXT("LiquidFuel"), 0.0);
			L.Amount(Id, TEXT("Oxidizer"), 0.0);
		}
	});
	L.Step(TEXT("refillTank"), [&L, &Flat, &Tank]
	{
		for (const uint32 Id : { Flat, Tank })
		{
			L.Amount(Id, TEXT("LiquidFuel"), 1.0);
			L.Amount(Id, TEXT("Oxidizer"), 1.0);
		}
	});
	L.Step(TEXT("placeRCS"));
	L.Step(TEXT("placeRCS2"), [&L, &Mono, this]
	{
		L.Category(TEXT("Command and Control"));
		L.Side(Mono, TEXT("RCSBlock.v2"), 0.0, 4);
		L.F.Press(TEXT("overlay_0"));
		TestFalse(TEXT("the marker is off again"), L.F.View().bComShown);
	});
	L.Step(TEXT("placeElec"));
	L.Step(TEXT("placeElec2"), [&L, &Tank]
	{
		L.Category(TEXT("Electrical"));
		L.Side(Tank, TEXT("batteryPack"), 0.5, 4, 225.0);
		L.Category(TEXT("Electrical"));
		L.Side(Tank, TEXT("solarPanels5"), -0.3, 4, 225.0);
	});
	L.Step(TEXT("summaryUpper"), [&L] { L.Picture(TEXT("lesson_adv_middle")); });
	L.Step(TEXT("addDecouplerLower"), [&L, &Upper, &LowDec]
	{
		L.Category(TEXT("Coupling"));
		LowDec = L.Stack(Upper, TEXT("Decoupler.1"));
	});
	L.Step(TEXT("addLowerTanks"), [&L, &LowDec, &Low]
	{
		L.Category(TEXT("Fuel Tanks"));
		Low = L.Stack(L.Stack(LowDec, TEXT("fuelTank")), TEXT("fuelTank"));
	});
	L.Step(TEXT("addT45"), [&L, &Low, &T45]
	{
		L.Category(TEXT("Engines"));
		T45 = L.Stack(Low, TEXT("liquidEngine2.v2"));
	});
	L.Step(TEXT("tweakT45"), [&L, &T45] { L.Field(T45, TEXT("thrustPercentage"), 65.0); });
	L.Step(TEXT("addRadials"), [&L, &Pod, &Dec, &Mono, &Flat, &Tank, &Upper, &LowDec, &Low, &T45, &Radial]
	{
		L.Category(TEXT("Coupling"));
		Radial = L.Side(Low, TEXT("radialDecoupler"), 0.0, 2, 90.0);
		// the counterpart has no staging icon when placed like this (an open core finding): undo and redo rebuild the list.
		// The rebuilt parts have new ids, found again by name and place.
		uint32* const Saved[] = { &Pod, &Dec, &Mono, &Flat, &Tank, &Upper, &LowDec, &Low, &T45, &Radial };
		TArray<TPair<FString, FVector>> Was;
		for (const uint32* Id : Saved)
		{
			const FKspEditorPart* P = L.F.Part(*Id);
			Was.Emplace(P ? P->Name : FString(), P ? L.At(*Id) : FVector::ZeroVector);
		}
		L.F.Press(TEXT("undo"));
		L.F.Press(TEXT("redo"));
		for (int32 K = 0; K < Was.Num(); ++K)
		{
			double Best = 5.0; // cm
			for (const FKspEditorPart& P : L.F.View().Parts)
			{
				if (P.Name == Was[K].Key && FVector::Dist(L.At(P.Id), Was[K].Value) < Best)
				{
					Best = FVector::Dist(L.At(P.Id), Was[K].Value);
					*Saved[K] = P.Id;
				}
			}
		}
	});
	L.Step(TEXT("addRT10s"), [&L, &Radial, &Solid]
	{
		L.Category(TEXT("Engines"));
		Solid = L.Side(Radial, TEXT("solidBooster.v2"), 0.0, 2, 90.0);
	});
	L.Step(TEXT("tweakRT10s"), [&L, &Solid] { L.Field(Solid, TEXT("thrustPercentage"), 50.0); });
	L.Step(TEXT("addNosecones"), [&L, &Solid]
	{
		L.Category(TEXT("Aerodynamics"));
		L.Symmetry(2);
		L.Stack(Solid, TEXT("noseCone"), true, TEXT("bottom01"));
		L.Symmetry(1);
	});
	L.Step(TEXT("addFins"), [&L, &Low]
	{
		L.Category(TEXT("Aerodynamics"));
		L.Side(Low, TEXT("R8winglet"), -0.4, 4, 225.0);
	});
	L.Step(TEXT("changeStaging"), [&L, &T45]
	{
		// the boosters light with the lower engine, their decouplers fire after them
		const auto All = [&L](const TCHAR* Name)
		{
			TArray<uint32> Ids;
			for (const FKspEditorPart& P : L.F.View().Parts)
			{
				if (P.Name == Name)
				{
					Ids.Add(P.Id);
				}
			}
			return Ids;
		};
		// a move takes one icon out of a symmetry group and the stages renumber: again until nothing is out of place
		for (int32 Round = 0; Round < 4; ++Round)
		{
			for (const uint32 Id : All(TEXT("solidBooster.v2")))
			{
				if (L.StageOf(Id) != L.StageOf(T45))
				{
					L.Command(TEXT("a booster moved to the engine's stage"), KspEditorCmd::StageMovePart, int32(Id), L.StageOf(T45));
				}
			}
			// the last one first: its icon takes the group with it
			TArray<uint32> Decouplers = All(TEXT("radialDecoupler"));
			Decouplers.Sort([](uint32 A, uint32 B) { return A > B; });
			for (const uint32 Id : Decouplers)
			{
				if (L.StageOf(Id) >= L.StageOf(T45))
				{
					L.Command(TEXT("a radial decoupler moved after the boosters"), KspEditorCmd::StageMovePart, int32(Id), L.StageOf(T45) - 1);
				}
			}
		}
	});
	L.Step(TEXT("rotateVessel"), [&L, &Pod]
	{
		// the ship is picked up by its root, turned in the hand and put down again
		if (L.Grab(Pod))
		{
			L.F.Tap(EKeys::Q);
			L.F.Click();
			L.T.TestFalse(TEXT("the ship is put down"), L.F.View().bHeld);
		}
	});
	L.Step(TEXT("actionEditor"), [&L] { L.F.Press(TEXT("actions")); });
	const int32 Abort = 0x40;
	L.Step(TEXT("actionGroups"), [&L, Abort] { L.F.Press(FString::Printf(TEXT("ag_%d_%d"), 0, Abort)); });
	L.Step(TEXT("actionAbort"), [&L, &Dec, &Radial, &Upper, &T45, this]
	{
		const TPair<uint32, const TCHAR*> Wanted[5] = { { Dec, TEXT("DecoupleAction") }, { Radial, TEXT("DecoupleAction") },
			{ L.Named(TEXT("radialDecoupler"), Radial), TEXT("DecoupleAction") }, { Upper, TEXT("ShutdownAction") }, { T45, TEXT("ShutdownAction") } };
		for (const TPair<uint32, const TCHAR*>& Want : Wanted)
		{
			// the pointer on the part; a part the pointer cannot reach from the sides is chosen by the command a click sends
			for (int32 Try = 0; Try < 6 && !L.F.Editor().UiData().Actions.Selected.Contains(Want.Key); ++Try)
			{
				const FVector Target = L.At(Want.Key);
				L.F.LookFrom(Target, 180.0 + 60.0 * Try, 9.0);
				L.F.Aim(Target);
				if (L.F.View().HoveredId == Want.Key)
				{
					L.F.Click();
				}
			}
			if (!L.F.Editor().UiData().Actions.Selected.Contains(Want.Key))
			{
				L.Command(TEXT("a part of the action group chosen"), KspEditorCmd::ActionPart, int32(Want.Key));
			}
			const FKspEditorActionItem* Item = L.F.Editor().UiData().Actions.OfParts.FindByPredicate(
				[&Want](const FKspEditorActionItem& I) { return I.PartId == Want.Key && I.Name == Want.Value; });
			if (Item)
			{
				L.F.Press(FString::Printf(TEXT("aga_%u_%d_%s"), Item->PartId, Item->ModuleIndex, *Item->Name));
			}
		}
		L.Picture(TEXT("lesson_adv_actions"));
	});
	L.Step(TEXT("summary"), [&L]
	{
		L.Picture(TEXT("lesson_adv_end"));
		// all three markers on the finished ship, with the action groups panel closed
		L.F.Press(TEXT("actions"));
		if (!L.F.View().bComShown)
		{
			L.F.Press(TEXT("overlay_0"));
		}
		L.F.Press(TEXT("overlay_1"));
		L.F.Press(TEXT("overlay_2"));
		L.F.Tick(5);
		L.Picture(TEXT("lesson_adv_markers"));
	});
	L.Report(TEXT("Advanced construction"));
	if (!L.bFailed)
	{
		L.F.Tick(10);
		TestTrue(TEXT("the lesson is completed"), L.Host().GetState().bCompleted);
	}
	L.Leave();
	return true;
}
