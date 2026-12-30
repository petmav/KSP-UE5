// WP-57a: the frame of the tutorials ("Training" in the main menu): TutorialScenario (TutorialScenario.cs), the page state
// machine over KerbalFSM, the window as data (title, rows of labels / pictures / buttons, rectangle) and the instructor as data
// (which character, which animation and voice clip are asked for; drawing and sound are the shell's).
//
// KSP builds each page's window from DialogGUI widgets; here a page holds the same widgets as TutorialItem records and the
// spawned PopupDialog is a TutorialDisplay the shell draws. The MonoBehaviour messages (Start, Update, FixedUpdate,
// LateUpdate, OnDestroy) are called by the game host (src/host/tutorial_host.cpp).
#pragma once

#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ksp/config/config_node.hpp"
#include "ksp/fsm/kerbal_fsm.hpp"
#include "ksp/save/game.hpp"

namespace ksp {
class Vessel;
class Part;
}

namespace ksp::tutorial {

// ---- what a lesson asks of the game beyond core's own state -----------------------------------------------------------------------
// MapView and NavBallToggle are scene objects of the flight UI; the host fills these (unset: no map, navball open).
struct TutorialEnvironment {
    std::function<void()> enterMapView;                   // MapView.EnterMapView
    std::function<bool()> navBallExpanded;                // NavBallToggle.Instance.panel.expanded
    std::function<bool()> navBallManeuverMode;            // NavBallToggle.ManeuverModeActive
    std::function<float()> screenWidth;                   // Screen.width
    std::function<bool()> rndArchivesShown;               // RDController's archives panel
    std::function<int()> editorParts;     // WP-57b: the parts of the editor scene (Part.allParts without the prefabs)
    std::function<int()> editorActionGroup;               // WP-57c: EditorActionGroups.Instance.SelectedGroup
    std::string gameRoot, savesDir;                       // WP-57c: KSPUtil.ApplicationRootPath's GameData and saves of this host
    static TutorialEnvironment& Current();
};

// ---- the window -------------------------------------------------------------------------------------------------------------------
enum class TutorialItemKind : int { Label = 0, Box = 1, Image = 2, Button = 3, RowBegin = 4, RowEnd = 5 };

// one DialogGUIBase of a page's MultiOptionDialog
struct TutorialItem {
    TutorialItemKind kind = TutorialItemKind::Label;
    std::string text;                                     // label / button caption
    std::function<std::string()> textSource;              // DialogGUILabel(Func<string>): read every frame
    std::function<bool()> enabled;                        // DialogGUIButton's EnabledCondition; empty: always
    std::function<void()> pressed;                        // the button's callback
    bool dismissOnSelect = true;
    std::string image;                                    // texture url (GameDatabase) or asset name
    float width = 0.0f, height = 0.0f;                    // picture size
    float u = 0.0f, v = 0.0f, uw = 1.0f, vh = 1.0f;       // picture uv rectangle
    float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;         // picture tint
    std::string Text() const { return textSource ? textSource() : text; }
    bool Enabled() const { return !enabled || enabled(); }
};

struct TutorialDialog {
    std::string name;
    std::vector<TutorialItem> items;
};

TutorialItem Label(std::string text);
TutorialItem LiveLabel(std::function<std::string()> text, bool box = false);
TutorialItem Button(std::string text, std::function<void()> pressed, std::function<bool()> enabled = {});
TutorialItem Image(std::string image, float width, float height);
TutorialItem RowBegin();
TutorialItem RowEnd();

// TutorialScenario.TutorialPage
class TutorialPage : public KFSMState {
public:
    std::string windowTitle;
    KFSMEvent onAdvanceConditionMet;
    KFSMEvent onStepBack;
    std::function<void()> OnDrawContent = [] {};
    std::optional<TutorialDialog> dialog;

    explicit TutorialPage(const std::string& name);
    void SetAdvanceCondition(std::function<bool()> condition);
};

// TutorialScenario.TutorialFSM
class TutorialFSM : public KerbalFSM {
public:
    std::vector<TutorialPage*> pages;
    TutorialPage* lastPage = nullptr;
    std::function<void(TutorialPage&)> pageLeft;          // the OnLeave delegate StartTutorial combines into every page

    void AddPage(TutorialPage* st);
    void AddState(TutorialPage* st);
    void StartTutorial(TutorialPage* initialPage);
    void StartTutorial(const std::string& initialPageName);
    void GoToNextPage();
    void GoToLastPage();
};

// ---- the instructor ---------------------------------------------------------------------------------------------------------------
struct InstructorAnimation {
    std::string field;                                    // anim_true_thumbUp ...
    std::string clip, audio;                              // the clip's and the voice clip's asset names
    float length = 0.0f;
    int wrapMode = 0;                                     // UnityEngine.WrapMode of the state
};

// KerbalInstructor as data: what was last asked for
class Instructor {
public:
    std::string prefabName;
    std::string CharacterName;                            // the prefab's localisation key
    std::map<std::string, InstructorAnimation> animations;

    bool present = false;                                 // the instructor's GameObject exists (false after the window closed)
    std::string animation = "anim_idle";                  // the state asked for last
    uint32_t serial = 0;                                  // goes up with every play (the same state can be asked twice)
    std::string sound;                                    // voice clip of the last play, empty: none
    uint32_t soundSerial = 0;

    bool Load(const ConfigNode& instructors, const std::string& prefab);

    // KerbalInstructor.cs, the methods the lessons call
    void PlayEmote(const std::string& st);
    void PlayEmoteRepeating(const std::string& st, float repeatInterval);
    void StopRepeatingEmote();
    void Update(float deltaTime);                         // Unity's Invoke("RepeatEmote")

private:
    std::string currentEmote_;
    float rptInterval_ = 0.0f;
    float repeatIn_ = -1.0f;                              // < 0: nothing invoked
};

// the spawned PopupDialog
struct TutorialDisplay {
    TutorialPage* page = nullptr;
    std::string title;
    uint32_t serial = 0;
};

// ---- the ScenarioModule ------------------------------------------------------------------------------------------------------------
class TutorialScenario : public ScenarioModule {
public:
    explicit TutorialScenario(const std::string& className);
    ~TutorialScenario() override;

    // KSPFields' defaults of TutorialScenario
    std::string instructorPrefabName = "Instructor_Wernher";
    std::string guiSkinName = "KSP window 1";
    int instructorPortraitSize = 128;
    std::string tutorialControlColorString = "#BADA55";
    std::string tutorialHighlightColorString = "orange";

    float rectX = 100.0f, rectY = 80.0f, rectWidth = 400.0f, rectHeight = 180.0f;  // dRect
    bool TutorialDialogEnabled = true;
    bool ExclusiveTutorial = true;
    float dialogWidth = 450.0f;
    float dialogPadSides = 70.0f;

    // MonoBehaviour messages (the host)
    void Start(const std::string& instructorsFile);
    void Update();
    void FixedUpdate();
    void LateUpdate();
    void OnDestroy();
    bool Started() const { return started_; }
    void AdvanceInstructor(float deltaTime) { instructor.Update(deltaTime); }
    bool Closed() const { return closed_; }               // the window has been closed for good
    bool DestroyRequested() const { return destroy_; }    // Destroy(this): the host removes it from the runner
    bool Completed() const { return completed_; }         // CompleteTutorial was called (AnalyticsUtil.LogTutorialCompleted)

    // a press of button `index` of the window `serial` (DialogGUIButton.OptionSelected); false: no such enabled button
    bool Press(uint32_t serial, int index);

    const TutorialDisplay* Display() const { return display_ ? &*display_ : nullptr; }
    const Instructor& GetInstructor() const { return instructor; }
    TutorialFSM* Fsm() { return Tutorial.get(); }
    std::string GetCurrentStateName() const;
    std::vector<std::string> PageNames() const;

    // TutorialScenario.cs, GetTutorialNode: the TUTORIAL node of the GameDatabase with that name
    static const ConfigNode* GetTutorialNode(const std::string& name);

protected:
    std::unique_ptr<TutorialFSM> Tutorial;
    Instructor instructor;
    TutorialPage* currentPage = nullptr;

    virtual void OnAssetSetup() {}
    virtual void OnTutorialSetup() = 0;
    virtual void OnOnDestroy() {}

    void CompleteTutorial(bool destroySelf = true);
    void CloseTutorialWindow(bool destroySelf = true);
    void SetDialogRect(float x, float y, float width, float height);
    float CalcDialogXRatio() const;
    void DismissDisplay() { display_.reset(); }           // Object.DestroyImmediate(dialogDisplay.gameObject)

    // pages and events live as long as the module
    TutorialPage* NewPage(const std::string& name, const std::string& titleKey);
    KFSMEvent* NewEvent(const std::string& name);
    // OnEnter / OnLeave / OnFixedUpdate / OnUpdate from plain lambdas
    void OnEnter(TutorialPage* page, std::function<void()> fn);
    void OnLeave(TutorialPage* page, std::function<void()> fn);
    void OnUpdate(TutorialPage* page, std::function<void()> fn);
    void OnFixedUpdate(TutorialPage* page, std::function<void()> fn);
    void OnEventFired(KFSMEvent& ev, std::function<void()> fn);
    void SetDialog(TutorialPage* page, std::initializer_list<TutorialItem> items);

    // Localizer.Format
    static std::string Loc(const std::string& key, const std::vector<std::string>& args = {});

private:
    std::vector<std::unique_ptr<TutorialPage>> ownedPages_;
    std::vector<std::unique_ptr<KFSMEvent>> ownedEvents_;
    std::vector<std::unique_ptr<TutorialFSM>> retired_;   // a FSM replaced while one of its events runs
    std::optional<TutorialDisplay> display_;
    uint32_t displaySerial_ = 0;
    bool started_ = false;
    bool closed_ = false;
    bool destroy_ = false;
    bool completed_ = false;
    void PageLeft(TutorialPage& page);
};

// registers the ported lessons with the ScenarioModuleFactory (class names of the training saves)
void RegisterTutorialScenarios();

}  // namespace ksp::tutorial
