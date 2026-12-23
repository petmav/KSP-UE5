// WP-46c: the questions of ScienceDialog that a scripted flight does not reach (overwrite, transfer warning): the seams
// ModuleScienceExperiment asks through, and the answers. SYNTHETIC: the experiment title and the warning text.
#include <string>

#include "../src/host/science_dialog.hpp"
#include "doctest/doctest.h"
#include "ksp/input/game_settings.hpp"
#include "ksp/localization/localizer.hpp"
#include "ksp/science/science.hpp"
#include "test_hygiene.hpp"

using ksp::ScienceEnvironment;
using ksp::host::ScienceDialog;

TEST_CASE("WP-46c science dialog: the overwrite and transfer questions") {
    // the popup texts are formatted with arguments, which needs an instance; other test files assume none is left
    const bool ownLocalizer = ksp::KSP::Localization::Localizer::Instance() == nullptr;
    if (ownLocalizer) ksp::KSP::Localization::Localizer::Init();
    const bool warned = ksp::GameSettings::SCIENCE_EXPERIMENT_SHOW_TRANSFER_WARNING;
    ksp::GameSettings::SCIENCE_EXPERIMENT_SHOW_TRANSFER_WARNING = true;
    {
        ScienceDialog d;
        d.Install();
        CHECK(!d.Visible());
        CHECK(ScienceEnvironment::showTransferWarning);
        int confirmed = 0, cancelled = 0;
        ScienceEnvironment::overwriteDialog("Synthetic Experiment", [&] { ++confirmed; }, [&] { ++cancelled; });
        ScienceDialog::View v = d.Current();
        CHECK(d.Visible());
        CHECK(!v.open);
        CHECK(v.question == ScienceDialog::Question::OverwriteExperiment);
        CHECK(!v.questionText.empty());
        CHECK(!v.proceedText.empty());
        d.Keep();  // no page: nothing
        d.Answer(false, false);
        CHECK(cancelled == 1);
        CHECK(confirmed == 0);
        CHECK(!d.Visible());
        d.Answer(true, false);  // no question: nothing
        CHECK(confirmed == 0);
        ScienceEnvironment::overwriteDialog("Synthetic Experiment", [&] { ++confirmed; }, [&] { ++cancelled; });
        d.Answer(true, false);
        CHECK(confirmed == 1);

        // ModuleScienceExperiment.cs:873 OnTransferWarning: "do not show again" turns the setting off
        int collected = 0;
        ScienceEnvironment::confirmDialog("Synthetic warning", [&](bool) { ++collected; });
        v = d.Current();
        CHECK(v.question == ScienceDialog::Question::TransferWarning);
        CHECK(v.questionText == "Synthetic warning");
        CHECK(!v.optionText.empty());
        d.Answer(false, true);
        CHECK(collected == 0);
        CHECK(ksp::GameSettings::SCIENCE_EXPERIMENT_SHOW_TRANSFER_WARNING);
        ScienceEnvironment::confirmDialog("Synthetic warning", [&](bool) { ++collected; });
        d.Answer(true, true);
        CHECK(collected == 1);
        CHECK(!ksp::GameSettings::SCIENCE_EXPERIMENT_SHOW_TRANSFER_WARNING);
        CHECK(!ScienceEnvironment::showTransferWarning);
        d.Uninstall();
        CHECK(!ScienceEnvironment::overwriteDialog);
        CHECK(!ScienceEnvironment::displayResult);
    }
    ksp::GameSettings::SCIENCE_EXPERIMENT_SHOW_TRANSFER_WARNING = warned;
    ScienceEnvironment::showTransferWarning = false;
    if (ownLocalizer) ksp::KSP::Localization::Localizer::Shutdown();
}
