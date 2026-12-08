// The settings card beside the widget that is selected: what its type has to set, what every widget has, and a way to
// remove it. Changes apply as they are made; there is nothing to confirm.
#pragma once

#include <functional>
#include <string>

#include "ui/controls.h"
#include "ui/layout.h"
#include "widgets/kept.h"
#include "widgets/widget.h"

namespace mixbar::widgets {

class SettingsCard : public ui::Card {
public:
    static constexpr float kWidth = 324;

    // `settings` are complete.
    SettingsCard(WidgetType& type, const WidgetLook& look, json::Value settings);

    void SetStatus(const std::wstring& status);

    // `done` is false for as long as a slider is being dragged.
    std::function<void(const WidgetLook& look, const json::Value& settings, bool done)> onChange;
    std::function<void()> onRemove;
    std::function<void()> onClose;

private:
    void Changed(bool done) { ui::Call(onChange, look_, settings_, done); }

    WidgetLook look_;
    json::Value settings_;
    ui::Label* status_;
};

}  // namespace mixbar::widgets
