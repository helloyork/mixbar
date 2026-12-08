// The widgets on the screen: which run, where each is seen, and everything the user does with them.
//
// Each has a window of its own, which the mouse goes through. While the overlay is up, those on its monitor are on the
// overlay instead, as layers among the panels, and there they can be dragged, resized, set up and removed. So the
// windows never take the mouse, and the overlay never has anything of the widgets over or under it that it does not
// know of. The price is that 「不出现在截图和录屏里」, a property of windows, has no effect on the overlay.
//
// A widget runs while it is meant to be seen: not while the user has hidden them all, and not while a full-screen
// program hides it. Then it has neither window nor view, and whatever it listened to is let go. One that fades away in
// silence runs on, because it has to notice the end of the silence.
//
// UI thread only.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/store.h"
#include "overlay/dragger.h"
#include "overlay/guests.h"
#include "widgets/card.h"
#include "widgets/frame.h"
#include "widgets/kept.h"
#include "widgets/outside.h"
#include "widgets/widget.h"

namespace mixbar::widgets {

class Host : public overlay::Guests {
public:
    // Both outlive it, and `state` has been loaded. No type is added later.
    Host(Store& state, const WidgetTypes& types, Outside outside = Outside::Real());
    ~Host() override;

    // From Mixbar's start to its end. Those that were shown the last time are there at once, and again the next time.
    void Start();
    void Stop();

    // All of them, without any delay.
    bool Shown() const { return !kept_.Hidden(); }
    void SetShown(bool shown);
    bool Empty() const { return items_.empty(); }

    // ---- For the panel, where they are listed.

    bool OnOverlay() const { return scene_ != nullptr; }
    struct Entry {
        int id = 0;
        const WidgetType* type = nullptr;
        std::wstring summary;
        bool here = false;  // on the monitor that the overlay is on
        bool selected = false;
        bool operator==(const Entry&) const = default;
    };
    std::vector<Entry> Entries() const;
    const WidgetTypes& Types() const { return types_; }
    // A new one on the overlay's monitor, selected. They are all shown from then on: it is there to be seen.
    void Add(const WidgetType& type);
    void Remove(int id);
    // On the overlay: outlines it and puts its settings beside it. 0 for none.
    void Select(int id);
    // To the overlay's monitor, from another one.
    void BringHere(int id);
    // Something in all this is different now, whoever did it.
    std::function<void()> onChanged;

    // ---- The overlay's side.

    void Come(ui::Scene& scene, const overlay::Screen& screen, POINT origin) override;
    void Move(const overlay::Screen& screen, POINT origin) override;
    void Go() override;
    bool Dismiss() override;

private:
    struct Item {
        int id = 0;
        WidgetType* type = nullptr;
        Place place;
        // While it runs:
        std::unique_ptr<Widget> widget;
        std::unique_ptr<Float> window;
        // Where its view is: in the window...
        ui::Layer* floating = nullptr;
        WidgetBody* body = nullptr;
        bool visible = false;          // and not faded, or on the way there
        ui::Scene::Timer hiding = 0;   // in the window's scene: it goes when this is over
        // ... or on the overlay.
        ui::Layer* layer = nullptr;
        WidgetFrame* frame = nullptr;
    };

    Item* Find(int id) const;
    const WidgetLook& LookOf(const Item& item) const { return kept_.Find(item.id)->look; }
    void Tell() { ui::Call(onChanged); }

    // Brings everything to where it belongs, whatever has changed.
    void Update();
    void StartItem(Item& item);
    void StopItem(Item& item);
    void PutInWindow(Item& item);
    void PutOnOverlay(Item& item);
    void TakeOffOverlay(Item& item);
    void ShowLook(Item& item);
    void Fade(Item& item, float seconds);
    void ClearWindow(Item& item);

    void Grab(Item& item, unsigned sides, ui::Point pointer);
    void Drop(Item& item);
    void BreakOff();
    std::vector<ui::Rect> Others(const Item& item) const;

    void OpenCard();
    void CloseCard();
    void PlaceCard();

    const WidgetTypes& types_;
    const Outside outside_;
    KeptWidgets kept_;
    std::vector<std::unique_ptr<Item>> items_;  // every widget that this Mixbar has the type of
    bool running_ = false;
    Monitors monitors_;
    std::unique_ptr<FullScreen> fullScreen_;  // while one of those that run minds

    // While the overlay is up:
    ui::Scene* scene_ = nullptr;
    overlay::Screen screen_;
    POINT origin_{};
    std::optional<size_t> here_;  // its monitor
    std::optional<overlay::Dragger> dragger_;
    int selected_ = 0;
    ui::Layer* cardLayer_ = nullptr;
    SettingsCard* card_ = nullptr;
};

}  // namespace mixbar::widgets
