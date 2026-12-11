// What a widget is, for those who write one.
//
// A widget only shows something: it floats on top of everything, takes no mouse and no focus, and has no switches.
// The user adds as many as they like of each type on the overlay, puts them somewhere and sets them up there.
//
// A type (WidgetType) is there from Mixbar's start to its end and does nothing by itself. A Widget is one of them
// while it can be seen: Start makes it, and from then on it runs. Out of sight means stopped: when the user hides
// the widgets, it is destroyed, and everything it has opened (a recording, a subscription) goes with it. It gets
// its settings anew the next time.
//
//   Start  ( CreateView  Apply ...  DestroyView )*  ~Widget
//
// A running widget can change places between a window of its own and the overlay, where it is dragged and set up.
// The view is another one after that, so whatever has to go on without a jump belongs in the Widget. The view it
// had stays on the screen for a moment longer, without it.
//
// Everything round the view is the same for all types and not their business: the window, where it is and how
// large, how opaque, the background, fading, hiding (WidgetLook in kept.h).
//
// UI thread only, and nothing here may wait.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/json.h"
#include "core/tr.h"
#include "ui/geometry.h"
#include "ui/layout.h"
#include "ui/view.h"

namespace mixbar::widgets {

struct WidgetInfo {
    std::wstring id;         // names the type in state.json; never changes once released
    Str name = Str::Waveform;     // "Waveform", on its card
    Str adding = Str::AddWaveform;  // "Add waveform", the tip of the tile that adds one
    wchar_t glyph = 0;       // a code point of Segoe Fluent Icons that Segoe MDL2 Assets (Windows 10) has as well
    ui::Size size{360, 96};  // of a new one, in DIPs
    ui::Size least{80, 32};  // the user cannot make it smaller
};

class Widget {
public:
    virtual ~Widget() = default;

    // What is seen. It fills whatever size the user has given the widget, and draws no background. The caller owns
    // it; the widget keeps pointers to what it changes in it, until DestroyView. `fades`: it is taken from the screen
    // while WantsToFade says so. Not on the overlay: what cannot be seen cannot be moved.
    virtual std::unique_ptr<ui::View> CreateView(bool fades) = 0;
    virtual void DestroyView() = 0;

    // Other settings, complete ones (WidgetType::Complete). Often: with every step of a slider being dragged.
    // `onBackground`: there is the dark body of a card behind it, and otherwise whatever is on the screen.
    virtual void Apply(const json::Value& settings, bool onBackground) = 0;

    // Whether there is nothing to see at the moment and the user wants it to fade away then.
    virtual bool WantsToFade() const { return false; }
    // For the title bar of its settings card: in a few words, why it cannot show anything. Empty while all is well.
    struct Status {
        std::wstring text;
        std::wstring detail;  // the tip: an error code, for whoever is asked about it
        bool operator==(const Status&) const = default;
    };
    virtual Status GetStatus() const { return {}; }
    std::function<void()> onChanged;  // for the widget to call when one of these two answers is another
};

// What a widget looks like, small and still: on the tile that stands for it on the panel. It runs nothing and shows no
// sound of anybody's, so it is there also while the widgets are hidden. It fills whatever room it gets.
class Miniature : public ui::View {
public:
    virtual void Show(const json::Value& settings) = 0;  // complete ones
};

// How long it takes to fade away, in seconds.
inline constexpr float kFadeAway = 0.4f;

class WidgetType {
public:
    explicit WidgetType(WidgetInfo info) : info_(std::move(info)) {}
    virtual ~WidgetType() = default;
    WidgetType(const WidgetType&) = delete;
    WidgetType& operator=(const WidgetType&) = delete;

    const WidgetInfo& Info() const { return info_; }

    // The settings with everything in them: the default for what is missing or makes no sense. Of an empty object,
    // the settings of a new widget. Members that this Mixbar does not know stay.
    virtual json::Value Complete(const json::Value& settings) const = 0;

    // In a few words, what tells a widget with these settings from others of its type; or nothing.
    virtual std::wstring Summary(const json::Value& settings) const = 0;
    virtual std::unique_ptr<Miniature> CreateMiniature() const = 0;

    virtual std::unique_ptr<Widget> Start(const json::Value& settings, bool onBackground) = 0;

    // The type's own controls on the settings card, which show these settings (setting_lines.h has the lines to use).
    // They come before those that every widget has in the same part. `changed` takes all settings with each change;
    // `done` is false while a slider is still being dragged, and only what is done is written down.
    struct CardParts {
        ui::Column& look;      // choices and sliders
        ui::Column& features;  // switches for what it has
        ui::Column& hiding;    // switches for when it is out of sight
    };
    using Changed = std::function<void(const json::Value& settings, bool done)>;
    virtual void AddControls(const CardParts& to, const json::Value& settings, Changed changed) = 0;

private:
    const WidgetInfo info_;
};

// Every type there is, in the order they are offered in.
class WidgetTypes {
public:
    void Add(std::unique_ptr<WidgetType> type) { all_.push_back(std::move(type)); }
    const std::vector<std::unique_ptr<WidgetType>>& All() const { return all_; }
    WidgetType* Find(const std::wstring& id) const {
        for (const auto& t : all_)
            if (t->Info().id == id) return t.get();
        return nullptr;
    }

private:
    std::vector<std::unique_ptr<WidgetType>> all_;
};

}  // namespace mixbar::widgets
