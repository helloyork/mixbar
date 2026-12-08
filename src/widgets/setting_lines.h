// The lines a settings card is made of, the same for every type of widget: a name at the left, and at the right what
// changes it. What they report is what the user did, as with all controls.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ui/controls.h"
#include "ui/layout.h"

namespace mixbar::widgets {

// The name, and room for something else that fills the rest of the line.
ui::Row& AddLine(ui::Column& to, std::wstring name);

ui::Toggle& AddSwitch(ui::Column& to, std::wstring name, bool on, std::function<void(bool on)> changed);
ui::Segmented& AddChoice(ui::Column& to, std::wstring name, std::vector<ui::Choice> choices, int selected,
                         std::function<void(int selected)> changed);

// A slider from `least` to `most` in steps of `step`, with its value in words behind it. `done` is false for as long
// as it is being dragged.
struct Scale {
    float least = 0, most = 1, step = 0.01f;
    std::function<std::wstring(float value)> words;
};
ui::Slider& AddSlider(ui::Column& to, std::wstring name, Scale scale, float value, std::function<void(float value, bool done)> changed);

// Small print under a line.
ui::Label& AddNote(ui::Column& to, std::wstring text);

}  // namespace mixbar::widgets
