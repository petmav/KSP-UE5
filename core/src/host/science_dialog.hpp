// WP-46c: the data side of KSP's experiment result dialog (ExperimentsResultDialog) and of the three popups around an experiment (transmit
// warning, overwrite experiment, transfer warning). The widgets are a front end's: it reads View() and answers with the commands of
// kspcore/kspcore_career.h.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ksp {
class ExperimentResultDialogPage;
class Part;
class Vessel;
enum class GameScenes : int;
}

namespace ksp::host {

class ScienceDialog {
public:
    enum class Question : int { None = 0, TransmitWarning = 1, OverwriteExperiment = 2, TransferWarning = 3 };

    struct View {
        bool open = false;
        int pageIndex = 0, pageCount = 0;
        const Part* host = nullptr;
        std::string title, resultText, dataText, recoveryText, transmitText, warning;
        float dataSize = 0.0f, recoveryValue = 0.0f, transmitValue = 0.0f, refValue = 0.0f, remainingScience = 0.0f;
        float valueAfterRecovery = 0.0f, valueAfterTransmit = 0.0f, commBonus = 0.0f;
        float recoveryPrimary = 0.0f, recoverySecondary = 0.0f, transmitPrimary = 0.0f, transmitSecondary = 0.0f;
        std::string transmitPercent, transmitTotalPercent, signalText, transmitTooltip;
        bool showReset = false, hasLab = false, labAvailable = false;
        std::string labText, labTooltip;
        Question question = Question::None;
        std::string questionTitle, questionText, proceedText, cancelText, optionText;
    };

    ScienceDialog();
    ~ScienceDialog();
    // sets the ScienceEnvironment seams and listens to the events that dismiss the dialog
    void Install();
    void Uninstall();
    // forwards the science screen messages
    void Update(const std::function<void(const std::string&, float)>& screenMessage);

    bool Visible() const;  // a dialog or a question
    View Current();

    void Keep();
    void Discard();  // the Discard button, or Reset when the page shows it
    void Transmit();
    void SendToLab();
    void Turn(int step);
    void Answer(bool proceed, bool dontShowAgain);
    void Dismiss();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ksp::host
