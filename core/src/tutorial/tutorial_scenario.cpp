// WP-57a: TutorialScenario.cs, KerbalInstructor.cs (see include/ksp/tutorial/tutorial_scenario.hpp).
#include "ksp/tutorial/tutorial_scenario.hpp"

#include <stdexcept>

#include "ksp/core/log.hpp"
#include "ksp/database/game_database.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/input/input_lock_manager.hpp"
#include "ksp/localization/localizer.hpp"

namespace ksp::tutorial {

namespace {
constexpr const char* kWindowLock = "TutorialScenarioWindow";
}

TutorialEnvironment& TutorialEnvironment::Current() {
    static TutorialEnvironment env;
    return env;
}

TutorialItem Label(std::string text) {
    TutorialItem i;
    i.text = std::move(text);
    return i;
}

TutorialItem LiveLabel(std::function<std::string()> text, bool box) {
    TutorialItem i;
    i.kind = box ? TutorialItemKind::Box : TutorialItemKind::Label;
    i.textSource = std::move(text);
    return i;
}

TutorialItem Button(std::string text, std::function<void()> pressed, std::function<bool()> enabled) {
    TutorialItem i;
    i.kind = TutorialItemKind::Button;
    i.text = std::move(text);
    i.pressed = std::move(pressed);
    i.enabled = std::move(enabled);
    return i;
}

TutorialItem Image(std::string image, float width, float height) {
    TutorialItem i;
    i.kind = TutorialItemKind::Image;
    i.image = std::move(image);
    i.width = width;
    i.height = height;
    return i;
}

TutorialItem RowBegin() {
    TutorialItem i;
    i.kind = TutorialItemKind::RowBegin;
    return i;
}

TutorialItem RowEnd() {
    TutorialItem i;
    i.kind = TutorialItemKind::RowEnd;
    return i;
}

// ---- pages ------------------------------------------------------------------------------------------------------------------------

TutorialPage::TutorialPage(const std::string& name_)
    : KFSMState(name_), onAdvanceConditionMet(name_ + " complete"), onStepBack("Stepped Back from " + name_) {
    onStepBack.updateMode = KFSMUpdateMode::MANUAL_TRIGGER;
}

void TutorialPage::SetAdvanceCondition(std::function<bool()> condition) {
    onAdvanceConditionMet.OnCheckCondition =
        KFSMEventCondition::Lambda(this, [condition = std::move(condition)](KFSMState*) { return condition(); });
}

void TutorialFSM::AddPage(TutorialPage* st) {
    AddState(st);
    pages.push_back(st);
}

void TutorialFSM::AddState(TutorialPage* st) {
    KerbalFSM::AddState(st);
    KerbalFSM::AddEvent(&st->onAdvanceConditionMet, {st});
    KerbalFSM::AddEvent(&st->onStepBack, {st});
}

// TutorialScenario.cs:81
void TutorialFSM::StartTutorial(TutorialPage* initialPage) {
    StartFSM(initialPage);
    lastPage = initialPage;
    const int count = static_cast<int>(pages.size());
    for (int i = 0; i < count; i++) {
        TutorialPage* page = pages[static_cast<size_t>(i)];
        if (i < count - 1) page->onAdvanceConditionMet.GoToStateOnEvent = pages[static_cast<size_t>(i + 1)];
        if (i > 0) page->onStepBack.GoToStateOnEvent = pages[static_cast<size_t>(i - 1)];
        page->OnLeave = page->OnLeave + KFSMStateChange::Lambda(this, [this, page](KFSMState*) {
            lastPage = page;
            if (pageLeft) pageLeft(*page);
        });
    }
}

// TutorialScenario.cs:114
void TutorialFSM::StartTutorial(const std::string& initialPageName) {
    for (int count = static_cast<int>(States.size()); count-- > 0;) {
        auto* page = dynamic_cast<TutorialPage*>(States[static_cast<size_t>(count)]);
        if (page != nullptr && page->name == initialPageName) {
            StartTutorial(page);
            return;
        }
    }
    throw std::runtime_error("[TutorialFSM ERROR]: Cannot Start. Could not find a TutorialPage-derived state called " + initialPageName +
                             " in states list");
}

// TutorialScenario.cs:131
void TutorialFSM::GoToNextPage() {
    if (!fsmStarted) {
        log::Error("[TutorialFSM Error]: FSM not started!");
    } else if (auto* page = dynamic_cast<TutorialPage*>(currentState)) {
        if (page->onAdvanceConditionMet.GoToStateOnEvent == nullptr)
            log::Error("[TutorialFSM Error]: There is no next state defined for " + page->name + ". Make sure it's not the last page.");
        else
            RunEvent(&page->onAdvanceConditionMet);
    } else {
        log::Error("[TutorialFSM Error]: State " + currentState->name + " is not a Tutorial Page. You can't call GoToNextPage from normal KFSMStates.");
    }
}

// TutorialScenario.cs:155
void TutorialFSM::GoToLastPage() {
    if (!fsmStarted) {
        log::Error("[TutorialFSM Error]: FSM not started!");
    } else if (auto* page = dynamic_cast<TutorialPage*>(currentState)) {
        if (page->onStepBack.GoToStateOnEvent == nullptr)
            log::Error("[TutorialFSM Error]: There is no previous state defined for " + page->name + ". Make sure it's not the first page.");
        else
            RunEvent(&page->onStepBack);
    } else {
        log::Error("[TutorialFSM Error]: State " + currentState->name + " is not a Tutorial Page. You can't call GoToNextPage from normal KFSMStates.");
    }
}

// ---- instructor -------------------------------------------------------------------------------------------------------------------

bool Instructor::Load(const ConfigNode& instructors, const std::string& prefab) {
    for (const ConfigNode* n : instructors.GetNodes("INSTRUCTOR")) {
        if (n->GetValue("name").value_or("") != prefab) continue;
        prefabName = prefab;
        CharacterName = n->GetValue("CharacterName").value_or("");
        animations.clear();
        for (const ConfigNode* a : n->GetNodes("ANIM")) {
            InstructorAnimation anim;
            anim.field = a->GetValue("name").value_or("");
            anim.clip = a->GetValue("clip").value_or("");
            anim.audio = a->GetValue("audio").value_or("");
            anim.length = dotnet::ParseSingle(a->GetValue("length").value_or("0"));
            anim.wrapMode = dotnet::ParseInt32(a->GetValue("wrapMode").value_or("0"));
            animations[anim.field] = anim;
        }
        present = true;
        animation = "anim_idle";  // KerbalInstructor.Start
        return true;
    }
    return false;
}

// KerbalInstructor.cs, PlayEmote(st): the voice clip only when the state is not the repeating one
void Instructor::PlayEmote(const std::string& st) {
    if (!present) return;
    animation = st;
    ++serial;
    const auto it = animations.find(st);
    if (st != currentEmote_ && it != animations.end() && !it->second.audio.empty()) {
        sound = it->second.audio;
        ++soundSerial;
    }
}

void Instructor::PlayEmoteRepeating(const std::string& st, float repeatInterval) {
    rptInterval_ = repeatInterval;
    repeatIn_ = -1.0f;
    PlayEmote(st);
    currentEmote_ = st;
    if (rptInterval_ != 0.0f && currentEmote_ != "anim_idle") {
        const auto it = animations.find(st);
        repeatIn_ = (it != animations.end() ? it->second.length : 0.0f) + rptInterval_;
    }
}

void Instructor::StopRepeatingEmote() { repeatIn_ = -1.0f; }

void Instructor::Update(float deltaTime) {
    if (repeatIn_ < 0.0f) return;
    repeatIn_ -= deltaTime;
    if (repeatIn_ <= 0.0f) PlayEmoteRepeating(currentEmote_, rptInterval_);
}

// ---- the module -------------------------------------------------------------------------------------------------------------------

TutorialScenario::TutorialScenario(const std::string& className) : ScenarioModule(className), Tutorial(std::make_unique<TutorialFSM>()) {}

TutorialScenario::~TutorialScenario() = default;

// TutorialScenario.cs:250
float TutorialScenario::CalcDialogXRatio() const {
    const TutorialEnvironment& env = TutorialEnvironment::Current();
    const float screen = env.screenWidth && env.screenWidth() > 0.0f ? env.screenWidth() : 1920.0f;
    const float scale = GameSettings::UI_SCALE;
    return f32store((fx(screen) - fx(dialogWidth) * fx(scale) - fx(dialogPadSides)) / fx(screen) / fx(scale));
}

// TutorialScenario.cs, Start: the dialog's rectangle, the assets, the instructor, the pages
void TutorialScenario::Start(const std::string& instructorsFile) {
    started_ = true;
    SetDialogRect(CalcDialogXRatio(), 0.85f, dialogWidth, 190.0f);
    OnAssetSetup();
    const ConfigNode::NodePtr file = ConfigNode::Load(instructorsFile);
    if (!file || !instructor.Load(*file, instructorPrefabName))
        log::Error("[Tutorial]: no instructor " + instructorPrefabName + " in " + instructorsFile);
    Tutorial = std::make_unique<TutorialFSM>();
    Tutorial->pageLeft = [this](TutorialPage& p) { PageLeft(p); };
    OnTutorialSetup();
}

void TutorialScenario::PageLeft(TutorialPage& page) {
    if (!page.dialog) return;
    if (display_ && display_->page->dialog->name == page.dialog->name) display_.reset();  // PopupDialog.DismissPopup(name)
    InputLockManager::RemoveControlLock(kWindowLock);
}

void TutorialScenario::Update() {
    if (Tutorial->Started()) Tutorial->UpdateFSM();
    currentPage = static_cast<TutorialPage*>(Tutorial->CurrentState());
    if (!Tutorial->Started()) {
        if (!closed_) {
            closed_ = true;
            InputLockManager::RemoveControlLock(kWindowLock);
        }
        return;
    }
    closed_ = false;
    if (TutorialDialogEnabled && !display_) {
        currentPage->OnDrawContent();
        if (currentPage->dialog) display_ = TutorialDisplay{currentPage, currentPage->windowTitle, ++displaySerial_};
    }
    if (!TutorialDialogEnabled && display_) {
        display_.reset();
        InputLockManager::RemoveControlLock(kWindowLock);
    }
}

void TutorialScenario::FixedUpdate() {
    if (Tutorial->Started()) Tutorial->FixedUpdateFSM();
}

void TutorialScenario::LateUpdate() {
    if (Tutorial->Started()) Tutorial->LateUpdateFSM();
}

void TutorialScenario::OnDestroy() {
    display_.reset();
    if (!started_) return;
    OnOnDestroy();
    CloseTutorialWindow(false);
    started_ = false;
    destroy_ = true;  // never started again
}

void TutorialScenario::CompleteTutorial(bool destroySelf) {
    completed_ = true;
    CloseTutorialWindow(destroySelf);
}

void TutorialScenario::CloseTutorialWindow(bool destroySelf) {
    instructor.present = false;
    instructor.StopRepeatingEmote();
    InputLockManager::RemoveControlLock(kWindowLock);
    retired_.push_back(std::move(Tutorial));
    Tutorial = std::make_unique<TutorialFSM>();
    display_.reset();
    if (destroySelf) destroy_ = true;
}

void TutorialScenario::SetDialogRect(float x, float y, float width, float height) {
    rectX = x;
    rectY = y;
    rectWidth = width;
    rectHeight = height;
}

std::string TutorialScenario::GetCurrentStateName() const { return Tutorial ? Tutorial->currentStateName : std::string(); }

std::vector<std::string> TutorialScenario::PageNames() const {
    std::vector<std::string> out;
    if (Tutorial)
        for (const TutorialPage* p : Tutorial->pages) out.push_back(p->name);
    return out;
}

bool TutorialScenario::Press(uint32_t serial, int index) {
    if (!display_ || display_->serial != serial || !display_->page->dialog) return false;
    const std::vector<TutorialItem>& items = display_->page->dialog->items;
    if (index < 0 || index >= static_cast<int>(items.size())) return false;
    const TutorialItem& item = items[static_cast<size_t>(index)];
    if (item.kind != TutorialItemKind::Button || !item.Enabled()) return false;
    const bool dismiss = item.dismissOnSelect;
    const std::function<void()> pressed = item.pressed;
    if (pressed) pressed();
    if (dismiss && display_ && display_->serial == serial) display_.reset();
    return true;
}

const ConfigNode* TutorialScenario::GetTutorialNode(const std::string& name) {
    GameDatabase* db = GameDatabase::Instance();
    if (db == nullptr) return nullptr;
    const std::vector<ConfigNode*> nodes = db->GetConfigNodes("TUTORIAL");
    for (size_t num = nodes.size(); num-- > 0;)
        if (nodes[num]->GetValue("name").value_or("") == name && nodes[num]->HasValue("name")) return nodes[num];
    return nullptr;
}

TutorialPage* TutorialScenario::NewPage(const std::string& name, const std::string& titleKey) {
    ownedPages_.push_back(std::make_unique<TutorialPage>(name));
    TutorialPage* p = ownedPages_.back().get();
    p->windowTitle = Loc(titleKey);
    return p;
}

KFSMEvent* TutorialScenario::NewEvent(const std::string& name) {
    ownedEvents_.push_back(std::make_unique<KFSMEvent>(name));
    return ownedEvents_.back().get();
}

void TutorialScenario::OnEnter(TutorialPage* page, std::function<void()> fn) {
    page->OnEnter = KFSMStateChange::Lambda(page, [fn = std::move(fn)](KFSMState*) { fn(); });
}

void TutorialScenario::OnLeave(TutorialPage* page, std::function<void()> fn) {
    page->OnLeave = KFSMStateChange::Lambda(page, [fn = std::move(fn)](KFSMState*) { fn(); });
}

void TutorialScenario::OnUpdate(TutorialPage* page, std::function<void()> fn) {
    page->OnUpdate = KFSMCallback::Lambda(page, std::move(fn));
}

void TutorialScenario::OnFixedUpdate(TutorialPage* page, std::function<void()> fn) {
    page->OnFixedUpdate = KFSMCallback::Lambda(page, std::move(fn));
}

void TutorialScenario::OnEventFired(KFSMEvent& ev, std::function<void()> fn) { ev.OnEvent = KFSMCallback::Lambda(&ev, std::move(fn)); }

void TutorialScenario::SetDialog(TutorialPage* page, std::initializer_list<TutorialItem> items) {
    page->dialog = TutorialDialog{page->name, std::vector<TutorialItem>(items)};
}

std::string TutorialScenario::Loc(const std::string& key, const std::vector<std::string>& args) {
    return args.empty() ? KSP::Localization::Localizer::Format(key) : KSP::Localization::Localizer::Format(key, args);
}

}  // namespace ksp::tutorial
