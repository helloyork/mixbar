// What the setup window shows: one card with a title bar, a switch, the main button and a line for what happened.
//
// It is drawn by Mixbar's own src/ui, so it looks like the panels. It knows nothing about installing: the program sets
// a SetupState and is called back for what the user does. MixbarSetup.exe --render <folder> draws every state.
#pragma once

#include <functional>
#include <optional>
#include <string>

#include "core/tr.h"

#include "setup/install.h"
#include "ui/controls.h"
#include "ui/layout.h"

namespace mixbar::setup {

enum class Phase {
    Ready,     // nothing done yet
    Working,   // the elevated part is at it
    Done,
    Declined,  // the UAC prompt was answered with no
    Failed,
};

struct SetupState {
    bool uninstall = false;
    std::wstring version;                   // of this setup, or for uninstalling of what is installed
    std::optional<std::wstring> installed;  // what is installed already, when installing
    bool choice = true;  // Start at sign-in when installing, Also remove settings and layouts when uninstalling
    Phase phase = Phase::Ready;
    bool restarted = false;  // Done: Mixbar was running, and has been started again
    Outcome outcome;         // Failed: what went wrong
    std::wstring folder;     // the install folder, for the tip on the main button
};

// What went wrong, in a few words, in the language of the moment.
std::wstring Problem(const SetupState& state);

class SetupCard : public ui::Card {
public:
    static constexpr float kWidth = 360;
    static constexpr float kTitleHeight = 40;

    SetupCard();
    void Set(const SetupState& state);

    std::function<void()> onMain;
    std::function<void(bool on)> onChoice;
    std::function<void()> onClose;

    // Whether the window is dragged from here: the title bar, not its button. In the card's coordinates.
    bool CaptionAt(ui::Point p) const;

private:
    ui::Label* title_;
    ui::Label* version_;
    ui::IconButton* close_;
    ui::Label* detail_;
    ui::View* choiceRow_;
    ui::Label* choiceLabel_;
    ui::Toggle* toggle_;
    ui::Button* main_;
    ui::Label* status_;
};

}  // namespace mixbar::setup
