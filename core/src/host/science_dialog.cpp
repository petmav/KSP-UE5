#include "science_dialog.hpp"

#include <algorithm>

#include "ksp/celestial/flight_globals.hpp"
#include "ksp/dotnet/mono_float.hpp"
#include "ksp/dotnet/number.hpp"
#include "ksp/events/game_events.hpp"
#include "ksp/input/game_settings.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/modules/science_modules.hpp"
#include "ksp/parts/available_part.hpp"
#include "ksp/parts/part.hpp"
#include "ksp/science/science.hpp"
#include "ksp/vessel/vessel.hpp"

namespace ksp::host {
namespace {

using Page = std::shared_ptr<ExperimentResultDialogPage>;
using Loc = KSP::Localization::Localizer;
using GE = GameEvents;

std::string F(float v, int decimals) { return dotnet::FormatSingleF(v, decimals); }
float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }  // Slider.normalizedValue

}  // namespace

struct ScienceDialog::Impl {
    bool installed = false;
    std::vector<Page> pages;
    Page current;
    // the popup over the dialog (or alone, for the overwrite and transfer questions)
    Question question = Question::None;
    std::string questionTitle, questionText, proceedText, cancelText, optionText;
    std::function<void(bool)> proceed;
    std::function<void()> cancel;

    int IndexOf(const Page& p) const {
        const auto it = std::find(pages.begin(), pages.end(), p);
        return it == pages.end() ? -1 : static_cast<int>(it - pages.begin());
    }

    void ClearQuestion() {
        question = Question::None;
        proceed = nullptr;
        cancel = nullptr;
    }

    // ExperimentsResultDialog.cs:97 DisplayResult, :386 addPage
    void Display(const Page& page) {
        for (size_t i = pages.size(); i-- > 0;) {
            if (pages[i]->pageData == page->pageData) {
                current = pages[i];
                return;
            }
        }
        pages.push_back(page);
        SetPage(page);
    }

    // ExperimentsResultDialog.cs:297 SetPage (the lab value and the current page; the widgets are the front end's)
    void SetPage(const Page& page) {
        if (page->labSearch && page->labSearch->HasAnyLabs()) page->UpdatePageLabValue();
        current = page;
    }

    // ExperimentsResultDialog.cs:420 NextPage / :425 PrevPage (UtilMath.cs:117 WrapAround: a removed page's index -1 gives the first)
    void Turn(int step) {
        const int count = static_cast<int>(pages.size());
        if (count == 0) return;
        int v = IndexOf(current) + step;
        if (v < 0) v += count;
        SetPage(pages[static_cast<size_t>(v % count)]);
    }

    // ExperimentsResultDialog.cs:397 dismissCurrentPage, :402 removePage
    void RemovePage(const Page& page) {
        const int i = IndexOf(page);
        if (i >= 0) pages.erase(pages.begin() + i);
        if (!pages.empty())
            Turn(1);
        else
            Dismiss();
    }

    // ExperimentsResultDialog.cs:210 Dismiss, :164 OnDestroy: every page left is kept
    void Dismiss() {
        if (question == Question::TransmitWarning) ClearQuestion();
        while (!pages.empty()) {
            const Page page = pages.front();
            pages.erase(pages.begin());
            if (page->OnKeepData) page->OnKeepData(page->pageData);
        }
        current.reset();
        ScienceEnvironment::shownPages.clear();
    }

    // One of the page's callbacks, then dismissCurrentPage (addPage combines it after them)
    void Choose(ExperimentResultDialogPage::ScienceCallback ExperimentResultDialogPage::* callback) {
        if (!current || question != Question::None) return;
        const Page page = current;
        if ((*page).*callback) ((*page).*callback)(page->pageData);
        // the callback may have changed the vessel, which dismisses the whole dialog
        if (IndexOf(page) >= 0) RemovePage(current);
    }

    void OnVesselChange(Vessel*) { Dismiss(); }  // ExperimentsResultDialog.cs:228
    void OnVesselModified(Vessel* v) {           // :233
        if (v == FlightGlobals::ActiveVessel) Dismiss();
    }
    void OnPartDie(Part* p) {  // :220; another page's dead host is dropped without its callbacks (its module is gone with the part)
        if (current && current->host == p) {
            current->OnKeepData = nullptr;
            pages.erase(std::remove(pages.begin(), pages.end(), current), pages.end());
            Dismiss();
            return;
        }
        pages.erase(std::remove_if(pages.begin(), pages.end(), [p](const Page& g) { return g->host == p; }), pages.end());
    }
    void OnSceneLoad(GameScenes) {  // :189
        Dismiss();
        ClearQuestion();
    }

    View Make() {
        View v;
        v.question = question;
        if (question != Question::None) {
            v.questionTitle = questionTitle;
            v.questionText = questionText;
            v.proceedText = proceedText;
            v.cancelText = cancelText;
            v.optionText = optionText;
        }
        if (!current) return v;
        const ExperimentResultDialogPage& p = *current;
        v.open = true;
        v.pageCount = static_cast<int>(pages.size());
        v.pageIndex = IndexOf(current);
        v.host = p.host;
        v.title = "[" + std::to_string(v.pageIndex + 1) + "/" + std::to_string(v.pageCount) + "] " + p.title;
        v.resultText = p.resultText;
        v.dataText = Loc::Format("#autoLOC_419739", {F(p.dataSize, 0)});
        if (p.showTransmitWarning)
            v.warning = Loc::Format(!p.transmitWarningMessage.empty() ? "#autoLOC_419744" : "#autoLOC_6001491");
        v.recoveryText = Loc::Format("#autoLOC_7003000", {F(p.scienceValue, 1)});
        v.dataSize = p.dataSize;
        v.recoveryValue = p.scienceValue;
        v.transmitValue = f32store(fx(p.baseTransmitValue) * fx(p.TransmitBonus));
        v.refValue = p.refValue;
        v.remainingScience = p.remainingScience;
        v.valueAfterRecovery = p.valueAfterRecovery;
        v.valueAfterTransmit = p.valueAfterTransmit;
        v.commBonus = p.CommBonus;
        v.transmitText = Loc::Format("#autoLOC_7003001", {F(v.transmitValue, 1)});
        if (p.refValue != 0.0f) {
            if (p.scienceValueRatio < 1.0f) {
                v.recoveryPrimary = Clamp01(f32store(fx(p.scienceValue) / fx(p.refValue)));
                v.recoverySecondary = Clamp01(f32store(fx(p.remainingScience) / fx(p.refValue)));
                v.transmitPrimary = Clamp01(f32store(fx(p.baseTransmitValue) * fx(p.TransmitBonus) / fx(p.refValue)));
                v.transmitSecondary = Clamp01(f32store(fx(p.remainingScience) * fx(p.TransmitBonus) / fx(p.refValue)));
            } else {
                v.recoverySecondary = Clamp01(f32store(fx(p.scienceValue) / fx(p.refValue)));
                v.recoveryPrimary = Clamp01(f32store(fx(p.scienceValue) / fx(p.refValue) - fx(p.valueAfterRecovery) / fx(p.refValue)));
                v.transmitSecondary = Clamp01(f32store(fx(p.baseTransmitValue) * fx(p.TransmitBonus) / fx(p.refValue)));
                v.transmitPrimary = Clamp01(f32store(fx(p.baseTransmitValue) * fx(p.TransmitBonus) / fx(p.refValue) -
                                                     fx(p.valueAfterTransmit) / fx(p.refValue)));
            }
            const std::string percent =
                F(f32store(fx(p.baseTransmitValue) * fx(p.TransmitBonus) / fx(p.refValue) * fx(100.0f)), 0) + "%";
            v.transmitPercent = percent;
            v.transmitTotalPercent = percent;
        } else {
            v.transmitPercent = "0%";
        }
        v.signalText = "+" + F(f32store(fx(p.CommBonus) * fx(100.0f)), 0) + "%";
        v.transmitTooltip = Loc::Format("#autoLOC_419765", {v.transmitPercent});
        v.showReset = p.showReset;
        v.hasLab = p.labSearch && p.labSearch->HasAnyLabs();
        if (v.hasLab) {
            v.labAvailable = p.labSearch->NextLabForDataFound();
            if (v.labAvailable) {
                v.labText = "+" + dotnet::FormatDoubleG(p.labSearch->ScienceExpectation());
                v.labTooltip = Loc::Format("#autoLOC_6001492", {std::string(p.labSearch->HasMultipleLabs() ? "1" : "0"),
                                                                 p.labSearch->DataExpectationSummary()});
            } else {
                v.labText = "---";
                v.labTooltip = p.labSearch->ErrorString();
            }
        }
        return v;
    }
};

ScienceDialog::ScienceDialog() : impl_(std::make_unique<Impl>()) {}
ScienceDialog::~ScienceDialog() { Uninstall(); }

void ScienceDialog::Install() {
    Uninstall();
    Impl* m = impl_.get();
    m->installed = true;
    ScienceEnvironment::displayResult = [m](const Page& page) { m->Display(page); };
    ScienceEnvironment::resultDialogOpen = [m] { return !m->pages.empty(); };
    // ModuleScienceExperiment.cs:614
    ScienceEnvironment::overwriteDialog = [m](const std::string& title, std::function<void()> confirm, std::function<void()> cancel) {
        m->question = Question::OverwriteExperiment;
        m->questionTitle = Loc::Format("#autoLOC_238371", {title});
        m->questionText = Loc::Format("#autoLOC_238370", {title});
        m->proceedText = m->questionTitle;
        m->cancelText = Loc::Format("#autoLOC_253501");
        m->optionText.clear();
        m->proceed = [confirm](bool) { confirm(); };
        m->cancel = std::move(cancel);
    };
    // ModuleScienceExperiment.cs:849, :873 OnTransferWarning
    ScienceEnvironment::showTransferWarning = GameSettings::SCIENCE_EXPERIMENT_SHOW_TRANSFER_WARNING;
    ScienceEnvironment::confirmDialog = [m](const std::string& text, std::function<void(bool)> confirmed) {
        m->question = Question::TransferWarning;
        m->questionTitle = Loc::Format("#autoLOC_236416");
        m->questionText = text;
        m->proceedText = Loc::Format("#autoLOC_226976");
        m->cancelText = Loc::Format("#autoLOC_7003412");
        m->optionText = Loc::Format("#autoLOC_360842");
        m->proceed = [confirmed](bool dontShowAgain) {
            if (dontShowAgain == GameSettings::SCIENCE_EXPERIMENT_SHOW_TRANSFER_WARNING) {
                GameSettings::SCIENCE_EXPERIMENT_SHOW_TRANSFER_WARNING = !dontShowAgain;
                ScienceEnvironment::showTransferWarning = !dontShowAgain;
            }
            confirmed(dontShowAgain);
        };
        m->cancel = nullptr;
    };
    GE::onVesselChange.Add(m, &Impl::OnVesselChange);
    GE::onVesselWasModified.Add(m, &Impl::OnVesselModified);
    GE::onPartDie.Add(m, &Impl::OnPartDie);
    GE::onGameSceneLoadRequested.Add(m, &Impl::OnSceneLoad);
}

void ScienceDialog::Uninstall() {
    Impl* m = impl_.get();
    if (!m->installed) return;
    m->Dismiss();
    m->ClearQuestion();
    m->installed = false;
    GE::onVesselChange.Remove(m, &Impl::OnVesselChange);
    GE::onVesselWasModified.Remove(m, &Impl::OnVesselModified);
    GE::onPartDie.Remove(m, &Impl::OnPartDie);
    GE::onGameSceneLoadRequested.Remove(m, &Impl::OnSceneLoad);
    ScienceEnvironment::displayResult = nullptr;
    ScienceEnvironment::resultDialogOpen = nullptr;
    ScienceEnvironment::overwriteDialog = nullptr;
    ScienceEnvironment::confirmDialog = nullptr;
}

void ScienceDialog::Update(const std::function<void(const std::string&, float)>& screenMessage) {
    if (!impl_->installed || ScienceEnvironment::screenMessages.empty()) return;
    std::vector<std::string> messages;
    messages.swap(ScienceEnvironment::screenMessages);
    for (const std::string& text : messages) screenMessage(text, 5.0f);
}

bool ScienceDialog::Visible() const { return impl_->current != nullptr || impl_->question != Question::None; }
ScienceDialog::View ScienceDialog::Current() { return impl_->Make(); }

// onBtnKeep (ExperimentsResultDialog.cs:252)
void ScienceDialog::Keep() {
    Impl& m = *impl_;
    if (!m.current || m.question != Question::None) return;
    GE::OnExperimentStored.Fire(m.current->pageData.get());
    GE::OnROCExperimentStored.Fire(m.current->pageData.get());
    m.Choose(&ExperimentResultDialogPage::OnKeepData);
}

// onBtnDiscard, onBtnReset (ExperimentsResultDialog.cs:241)
void ScienceDialog::Discard() {
    Impl& m = *impl_;
    if (!m.current || m.question != Question::None) return;
    if (m.current->showReset) GE::OnROCExperimentReset.Fire(m.current->pageData.get());
    m.Choose(&ExperimentResultDialogPage::OnDiscardData);
}

// onBtnTransmit (ExperimentsResultDialog.cs:259)
void ScienceDialog::Transmit() {
    Impl& m = *impl_;
    if (!m.current || m.question != Question::None) return;
    if (!m.current->showTransmitWarning) {
        m.Choose(&ExperimentResultDialogPage::OnTransmitData);
        return;
    }
    m.question = Question::TransmitWarning;
    m.questionTitle = Loc::Format("#autoLOC_6001490", {m.current->host->partInfo->title});
    m.questionText = Loc::Format("#autoLOC_6001489", {m.current->transmitWarningMessage});
    m.proceedText = Loc::Format("#autoLOC_6001430");
    m.cancelText = Loc::Format("#autoLOC_190768");
    m.optionText.clear();
    const Page page = m.current;
    Impl* p = &m;
    m.proceed = [p, page](bool) {
        if (p->current != page) return;
        p->Choose(&ExperimentResultDialogPage::OnTransmitData);
    };
    m.cancel = nullptr;
}

// onBtnLab (ExperimentsResultDialog.cs:276; the button is disabled without a lab for the data)
void ScienceDialog::SendToLab() {
    Impl& m = *impl_;
    if (!m.current || !m.current->labSearch || !m.current->labSearch->NextLabForDataFound()) return;
    m.Choose(&ExperimentResultDialogPage::OnSendToLab);
}

void ScienceDialog::Turn(int step) {
    if (impl_->question == Question::None) impl_->Turn(step < 0 ? -1 : 1);
}

void ScienceDialog::Answer(bool proceed, bool dontShowAgain) {
    Impl& m = *impl_;
    if (m.question == Question::None) return;
    std::function<void(bool)> yes = std::move(m.proceed);
    std::function<void()> no = std::move(m.cancel);
    m.ClearQuestion();
    if (proceed) {
        if (yes) yes(dontShowAgain);
    } else if (no) {
        no();
    }
}

// Update: Return closes the dialog (ExperimentsResultDialog.cs:149)
void ScienceDialog::Dismiss() {
    if (impl_->question == Question::None) impl_->Dismiss();
}

}  // namespace ksp::host
