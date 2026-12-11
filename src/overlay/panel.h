// What a panel of the overlay is, for those who write one.
//
// A panel is a feature with a face. It is open or closed, and open means that the feature runs: Start is
// called when the user opens the panel, and again each time Mixbar starts for as long as it stays open, which
// may be hours before anybody looks at it. Putting the overlay away closes no panel. Stop is called when the
// user closes the panel, and when Mixbar exits.
//
// The view is there only while it can be seen: CreateView is called when the overlay comes up and when the
// panel is opened or unfolded, DestroyView when it is out of sight again. So the calls come in this order,
// always:
//
//   Start  ( CreateView  Refresh  Refresh ...  DestroyView )*  Stop
//
// Everything around the content is the overlay's: the title bar, moving, resizing, folding, closing, and
// remembering all of it.
//
//   class NoisePanel : public Panel {
//   public:
//       NoisePanel(Services& services, std::shared_ptr<Meter> meter)
//           : Panel(services, {.id = L"noise", .title = Str::LiveSources, .glyph = 0xE995, .intent = Intent::Diagnose,
//                              .size = {360, 320}, .least = {260, 160}, .refresh = 0.1f}),
//             meter_(std::move(meter)) {}
//       void Start() override { running_ = meter_->Run(); }
//       void Stop() override { running_.reset(); }
//       std::unique_ptr<ui::View> CreateView() override {
//           auto list = std::make_unique<ui::List>();
//           list_ = list.get();
//           return list;
//       }
//       void DestroyView() override { list_ = nullptr; }
//       void Refresh() override { list_->Sync<NoiseRow>(...); }
//       ...
//   };
//
//   panels.Add(std::make_unique<NoisePanel>(services, meter));  // from features.cpp, next to the actions
//
// UI thread only, and nothing here may wait: Start hands slow work to a thread, CreateView shows what is known.
// src/overlay/samples.cpp has three small panels to start from.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/json.h"
#include "core/tr.h"
#include "features/feature.h"
#include "overlay/background.h"
#include "ui/geometry.h"
#include "ui/view.h"

namespace mixbar {

// What the user is after. The rail at the edge of the overlay groups the panels by it, in this order.
enum class Intent {
    Control,   // to change something about the sound
    Diagnose,  // to find out who it is, or why
    Capture,   // to keep a piece of sound
    Watch,     // to have something in sight all the time
    Settings,  // to set up Mixbar itself: the gear at the bottom of the rail
};

struct PanelInfo {
    std::wstring id;     // names it in state.json and for Shell::ShowPanel; never changes once released
    Str title;           // on the title bar, and on the rail unless railName is given
    // A word for the rail where the title does not fit there (it is 76 wide); the title is then its tip.
    std::optional<Str> railName;
    wchar_t glyph = 0;   // on the rail: a code point of Segoe Fluent Icons that Segoe MDL2 Assets (Windows 10) has as well
    Intent intent = Intent::Control;
    // In DIPs, of the whole panel. The title bar takes 40 of the height.
    ui::Size size{360, 400};   // when it is opened for the first time
    ui::Size least{240, 140};  // the user cannot make it smaller; a screen that has less room can
    float refresh = 0;         // seconds between calls of Refresh while there is a view; 0 for none
    bool openAtFirst = false;  // open until the user has arranged anything. Never for a panel that records.
};

class Panel {
public:
    Panel(Services& services, PanelInfo info) : services_(services), info_(std::move(info)) {}
    virtual ~Panel() = default;
    Panel(const Panel&) = delete;
    Panel& operator=(const Panel&) = delete;

    const PanelInfo& Info() const { return info_; }

    // The feature runs from Start to Stop, seen or not. One that cannot run at the moment (no device) says so
    // in its view; the panel is open all the same.
    virtual void Start() {}
    virtual void Stop() {}

    // What is under the title bar. It gets all the room there, up to the panel's edges, so it brings its own
    // padding at the sides and below (ui::theme::kPadding; 8 round a list; nothing above, where the title bar is),
    // and it must look right at any size from `least` up. No line of explanation in it: what it is for has to be plain
    // from what it shows, and what is worth saying besides is a tip (View::SetTip).
    // The overlay owns the view; the panel keeps pointers to what it changes in it.
    virtual std::unique_ptr<ui::View> CreateView() = 0;
    // What the panel has on its title bar, if anything: a DropDown::SetCompact or two for what the whole panel is about
    // (which player, which source), or a switch. Called right after CreateView; what was said there holds for it too.
    virtual std::unique_ptr<ui::View> CreateBar() { return nullptr; }
    // Both are about to go: forget those pointers. Nothing in it calls back any more.
    virtual void DestroyView() = 0;

    // Brings the view up to date. Called right after CreateView, before anything is drawn, and then every
    // PanelInfo::refresh seconds until DestroyView. When something changes in between, call it yourself, if
    // there is a view.
    virtual void Refresh() {}

protected:
    // The panel's own object in state.json, for what the user sets in it: Settings()[L"seconds"].AsInt(30),
    // Settings().Set(L"seconds", 60). It can be used from the constructor on. Ask for it each time: the
    // reference does not last.
    json::Value& Settings() {
        json::Value& mine = services_.state.Section(L"panels").At(info_.id);
        if (!mine.IsObject()) mine = json::Value::Object();
        return mine;
    }
    // Has it written to the disk in a moment, on another thread. Call it when a change is complete: a switch was
    // flipped, a slider was let go of (onCommit, not onChange).
    void SaveSettings() { services_.state.SaveSoon(); }

    // For the rest: notices, other panels (shell.ShowPanel), and shell.Foreground(), the window that
    // Mute app means.
    Services& services_;

private:
    const PanelInfo info_;
};

// Every panel there is, in the order they have on the rail within their intent; and what the settings panel decides
// for the overlay as a whole.
class Panels {
public:
    void Add(std::unique_ptr<Panel> panel) { all_.push_back(std::move(panel)); }
    const std::vector<std::unique_ptr<Panel>>& All() const { return all_; }
    Panel* Find(const std::wstring& id) const {
        for (const auto& p : all_)
            if (p->Info().id == id) return p.get();
        return nullptr;
    }

    // The overlay's background as the user has chosen it: Dim until the settings panel says otherwise.
    overlay::BackgroundChoice& ChosenBackground() { return background_; }

private:
    std::vector<std::unique_ptr<Panel>> all_;
    overlay::BackgroundChoice background_;
};

}  // namespace mixbar
