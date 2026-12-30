// WP-57a: the frame of the tutorials (TutorialScenario.cs) without a game: page order, buttons, conditions, the window as data, the saved node.
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

#include "ksp/input/input_lock_manager.hpp"
#include "ksp/tutorial/tutorial_scenario.hpp"
#include "test_scratch.hpp"

namespace {

using namespace ksp::tutorial;

struct FrameLesson : TutorialScenario {
    bool met = false;
    int left = 0;
    FrameLesson() : TutorialScenario("FrameLesson") {}
    float DialogX() const { return rectX; }

    void OnTutorialSetup() override {
        TutorialPage* first = NewPage("first", "#first");
        SetDialog(first, {Label("one"), Button("Next", [this] { Tutorial->GoToNextPage(); })});
        OnLeave(first, [this] { ++left; });
        Tutorial->AddPage(first);
        TutorialPage* wait = NewPage("wait", "#wait");
        SetDialog(wait, {Label("two"), Button("Skip", [this] { Tutorial->GoToLastPage(); }, [this] { return met; })});
        wait->SetAdvanceCondition([this] { return met; });
        Tutorial->AddPage(wait);
        TutorialPage* last = NewPage("last", "#last");
        SetDialog(last, {Label("three"), Button("Done", [this] { CompleteTutorial(); })});
        Tutorial->AddPage(last);
        Tutorial->StartTutorial(first);
    }
};

std::string NoInstructors() {
    const std::filesystem::path p = kspcore_tests::ProcessScratch() / "kspcore_wp57_instructors.cfg";
    std::ofstream(p) << "INSTRUCTOR\n{\n\tname = Instructor_Wernher\n\tcharacterName = #autoLOC_900000\n}\n";
    return p.generic_string();
}

}  // namespace

TEST_CASE("wp57 tutorial frame: pages, buttons, conditions") {
    ksp::InputLockManager::Reset();
    FrameLesson lesson;
    lesson.Start(NoInstructors());
    lesson.Update();
    CHECK(lesson.PageNames() == std::vector<std::string>{"first", "wait", "last"});
    CHECK(lesson.GetCurrentStateName() == "first");
    REQUIRE(lesson.Display() != nullptr);
    const uint32_t first = lesson.Display()->serial;
    // TutorialScenario.CalcDialogXRatio at the fallback width of 1920 and UI_SCALE 1: the window at the right
    CHECK(lesson.DialogX() == doctest::Approx(1400.0 / 1920.0));
    CHECK_FALSE(lesson.Press(first, 0));  // a label
    CHECK_FALSE(lesson.Press(first + 1, 1));
    CHECK(lesson.Press(first, 1));
    lesson.Update();
    lesson.Update();
    CHECK(lesson.GetCurrentStateName() == "wait");
    CHECK(lesson.left == 1);
    REQUIRE(lesson.Display() != nullptr);
    CHECK(lesson.Display()->serial != first);
    CHECK_FALSE(lesson.Press(first, 1));                    // the window before
    CHECK_FALSE(lesson.Press(lesson.Display()->serial, 1));  // greyed out
    for (int i = 0; i < 5; ++i) lesson.Update();
    CHECK(lesson.GetCurrentStateName() == "wait");
    lesson.met = true;
    lesson.Update();
    lesson.Update();
    CHECK(lesson.GetCurrentStateName() == "last");
    CHECK_FALSE(lesson.Completed());
    REQUIRE(lesson.Display() != nullptr);
    CHECK(lesson.Press(lesson.Display()->serial, 1));
    CHECK(lesson.Completed());
    CHECK(lesson.DestroyRequested());
    lesson.OnDestroy();
    CHECK(lesson.Display() == nullptr);
    CHECK_FALSE(ksp::InputLockManager::GetControlLock("TutorialScenarioWindow") != ksp::ControlTypes::None);
}

TEST_CASE("wp57 tutorial frame: a lesson without OnSave starts over after a load") {
    ksp::InputLockManager::Reset();
    FrameLesson lesson;
    lesson.Start(NoInstructors());
    lesson.Update();
    CHECK(lesson.Press(lesson.Display()->serial, 1));
    lesson.Update();
    lesson.Update();
    CHECK(lesson.GetCurrentStateName() == "wait");
    ksp::ConfigNode node("SCENARIO");
    lesson.Save(node);
    CHECK_FALSE(node.HasValue("statename"));
    FrameLesson loaded;
    loaded.Load(node);
    loaded.Start(NoInstructors());
    loaded.Update();
    CHECK(loaded.GetCurrentStateName() == "first");
    lesson.OnDestroy();
    loaded.OnDestroy();
}
