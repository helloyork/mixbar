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
// The view is another one after that, so whatever has to go on without a jump belongs in the Widget.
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
#include "ui/geometry.h"
#include "ui/view.h"

namespace mixbar::widgets {

struct WidgetInfo {
    std::wstring id;         // names the type in state.json; never changes once released
    std::wstring name;       // 「波形」
    wchar_t glyph = 0;       // a code point of Segoe Fluent Icons that Segoe MDL2 Assets (Windows 10) has as well
    ui::Size size{360, 96};  // of a new one, in DIPs
    ui::Size least{80, 32};  // the user cannot make it smaller
};

class Widget {
public:
    virtual ~Widget() = default;

    // What is seen. It fills whatever size the user has given the widget, and draws no background. The caller owns
    // it; the widget keeps pointers to what it changes in it, until DestroyView.
    virtual std::unique_ptr<ui::View> CreateView() = 0;
    virtual void DestroyView() = 0;

    // Other settings, complete ones (WidgetType::Complete). Often: with every step of a slider being dragged.
    virtual void Apply(const json::Value& settings) = 0;

    // Whether there is nothing to see at the moment and the user wants it to fade away then. It is not drawn while
    // this is so. On the overlay it stays all the same: what cannot be seen cannot be moved.
    virtual bool WantsToFade() const { return false; }
    std::function<void()> onFadeChanged;  // for the widget to call when the answer is another one
};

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

    virtual std::unique_ptr<Widget> Start(const json::Value& settings) = 0;

    // The type's part of the settings card, which shows these settings. `changed` takes all of them with each
    // change; `done` is false while a slider is still being dragged, and only what is done is written down.
    using Changed = std::function<void(const json::Value& settings, bool done)>;
    virtual std::unique_ptr<ui::View> CreateControls(const json::Value& settings, Changed changed) = 0;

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
