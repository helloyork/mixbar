// What a feature is given and what it gives back.
//
// A feature (Solo, the replay buffer, ...) lives in files of its own under features/ and is wired up
// by one line in features.cpp. It talks to the rest of Mixbar only through Services, and everything
// in it runs on the UI thread unless it says otherwise.
#pragma once

#include <windows.h>

#include <functional>
#include <map>
#include <memory>
#include <string>

#include "core/store.h"
#include "ui/notice.h"
#include "wheel/wheel.h"

namespace mixbar {

// The overlay and the widgets, as features see them.
class Shell {
public:
    virtual ~Shell() = default;
    virtual void ToggleOverlay() = 0;
    // Opens the overlay with this panel open and in front; `panel` is the panel's id.
    virtual void ShowPanel(const std::wstring& panel) = 0;
    // Hides all widgets or shows them again, at once. Where there is none yet, the panel to add one opens.
    virtual void ToggleWidgets() = 0;
    virtual bool WidgetsShown() const = 0;
    virtual bool HasWidgets() const { return true; }
    // The window that Mute app and Solo mean at this moment: the one in front, or, while the overlay has
    // the focus, the one that had it before. Ask when it is needed: the user can go to another at any time.
    virtual HWND Foreground() const { return GetForegroundWindow(); }
};

struct Services {
    Store& settings;  // settings.json: what the user chose
    Store& state;     // state.json: what has to survive a restart or a crash
    ui::Notices& notices;
    Shell& shell;
    // For a sector whose state takes longer to find out than Describe may take: Describe answers with
    // what is known and has the rest looked up on a thread, and when the answer is there the feature
    // calls this on the UI thread. The wheel then asks every sector again, with the window that is the
    // foreground now; while it is closed nothing happens. The wheel may have closed and opened over
    // another window since the question was put, so keep an answer together with the window it is
    // about, and have Describe use it for that window only.
    std::function<void()> sectorsChanged = [] {};
    // The language was changed in the settings (core/language.h has the new one already). Whatever can be seen is made
    // again, panels included: called from a panel, the panel's view is gone when this returns. Empty where nothing is
    // seen but the panel, as in tests.
    std::function<void()> languageChanged;
};

// What a wheel sector does. `foreground` is always the window that was in front when the wheel was
// summoned; it may have gone since.
class SectorAction {
public:
    virtual ~SectorAction() = default;

    // How the sector looks now: its label and glyph, and whether what it switches is on. Asked as the
    // wheel opens, before it is on screen, so the answer is what is known already; sectorsChanged asks
    // again once there is more. Never asked while the wheel stays closed, and after each opening
    // either Run or Dismiss is called: what Describe starts, they can end.
    virtual wheel::Item Describe(HWND foreground) = 0;

    // The sector was chosen. The wheel is already fading.
    virtual void Run(HWND foreground) = 0;

    // The mouse wheel turned by `steps` notches (positive is away from the user) while this sector
    // was selected. A sector with several things to choose from moves through them, puts the
    // candidate in `center`, and returns true; Run then takes the candidate. The others return false
    // and the notches go to the master volume. An empty `center` says that the candidate is not known
    // yet; after a sectorsChanged the wheel calls again with 0 steps, for the candidate as it is then.
    virtual bool Scroll(int steps, wheel::Center* center) {
        (void)steps, (void)center;
        return false;
    }

    // The wheel closed without running this, or, after a Scroll, another sector was selected: forget
    // what Scroll picked.
    virtual void Dismiss() {}
};

// Every action a sector can point at, by the id that settings.json uses for it.
class Actions {
public:
    void Add(std::wstring id, std::unique_ptr<SectorAction> action) { actions_[std::move(id)] = std::move(action); }
    SectorAction* Find(const std::wstring& id) const {
        const auto it = actions_.find(id);
        return it == actions_.end() ? nullptr : it->second.get();
    }

private:
    std::map<std::wstring, std::unique_ptr<SectorAction>> actions_;
};

}  // namespace mixbar
