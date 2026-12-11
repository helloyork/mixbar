// The panels on the overlay: which are open, where each one is, and everything the user does with them.
//
// The desk works on a Scene and knows nothing of the window that shows it, so tests drive it with a pointer and
// a clock of their own. It writes what it has to remember into state.json when a gesture ends.
//
// UI thread only.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/store.h"
#include "overlay/dragger.h"
#include "overlay/geometry.h"
#include "overlay/guests.h"
#include "overlay/layouts.h"
#include "overlay/panel.h"
#include "ui/panel_frame.h"
#include "ui/scene.h"

namespace mixbar::overlay {

class Rail;

class Desk {
public:
    // All three outlive it, and no panel is added later.
    Desk(ui::Scene& scene, Store& state, const Panels& panels);
    ~Desk();
    Desk(const Desk&) = delete;
    Desk& operator=(const Desk&) = delete;

    // Before it is shown for the first time. They outlive it.
    void SetGuests(Guests* guests) { guests_ = guests; }

    // ---- The features, shown or not.

    void StartPanels();  // those that were open the last time
    void StopPanels();   // they are still open the next time

    // ---- Coming and going. The scene has the screen's size already. Where the screen is among the monitors
    // (`origin`) matters to guests only.

    void Show(const Screen& screen, POINT origin = {});
    // The panels are somewhere else on this screen, or the screen has become another one.
    void MoveTo(const Screen& screen, POINT origin = {});
    // Everything fades, and from now on answers nobody. The panels have no views any more.
    void Leave(float seconds);
    // Takes what Leave has left off the scene.
    void Clear();
    bool Shown() const { return shown_; }

    // How dark the screen is under the rail and the panels, from 0 to 1. At once, also while it is shown.
    void SetVeil(float opacity);
    // The language has changed: the rail, the panels' title bars and their views are made again where they are, at once.
    // Guests are told to dismiss what they show of their own (Guests::Dismiss).
    void Retell();

    // ---- What can be done to a panel from outside: by the rail, the wheel, another feature.

    // Opens it if it is closed, unfolds it if it is folded up, and brings it to the front.
    void Open(Panel& panel);
    void Close(Panel& panel);
    // What a click on the rail does: closes a panel that can be seen, and opens it otherwise.
    void Toggle(Panel& panel);
    bool IsOpen(const Panel& panel) const;

    // The screen it is on, or was on the last time.
    const Screen& On() const { return screen_; }
    // Where an open panel is there, or is on its way to.
    Rect BoundsOf(const Panel& panel) { return BoundsOf(ItemFor(panel)); }

    // Esc: closes a list that is open, puts a panel that is being dragged back, or dismisses something of a guest's.
    // False when there was nothing of the kind.
    bool Escape();

    // A click beside everything.
    std::function<void()> onClickAway;

private:
    struct Item {
        Panel* panel = nullptr;
        bool open = false;       // its feature runs
        bool placed = false;     // it has a place on this screen:
        Rect place;              // where the user put it, unfolded
        bool collapsed = false;
        ui::Layer* layer = nullptr;  // while the desk is shown
        ui::PanelFrame* frame = nullptr;
        bool viewed = false;         // between CreateView and DestroyView
        ui::Scene::Timer refresh = 0;
    };

    Item& ItemFor(const Panel& panel);
    Rect BoundsOf(const Item& item) const;
    std::vector<Rect> Others(const Item& item) const;

    void Load(const Screen& screen);
    void Save();
    void SaveOpen();
    void FindPlaceFor(Item& item);

    void Build(Item& item);
    void Arrange();
    void FadeIn(ui::Layer& layer, float from = 0);
    void CreateView(Item& item);
    void DestroyView(Item& item);
    void RefreshLater(Item& item);
    void Raise(Item& item);
    void SetCollapsed(Item& item, bool collapsed, float seconds);

    void Grab(Item& item, unsigned sides, Point pointer);
    void Drop(Item& item);
    void BreakOff();

    ui::Scene& scene_;
    Store& state_;
    const Panels& panels_;
    std::vector<std::unique_ptr<Item>> items_;  // every panel there is
    std::vector<Item*> order_;                  // the open ones, from back to front
    std::vector<std::wstring> strangers_;       // open the last time, but not in this Mixbar

    bool shown_ = false;
    Screen screen_;
    Rect room_;
    float veil_ = LookOf(Background::Dim).veil;
    ui::Layer* dim_ = nullptr;
    ui::Layer* railLayer_ = nullptr;
    Rail* rail_ = nullptr;

    Dragger dragger_;
    Guests* guests_ = nullptr;
};

}  // namespace mixbar::overlay
