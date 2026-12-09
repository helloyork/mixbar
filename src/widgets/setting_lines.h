// The lines a settings card is made of, the same for every type of widget: a name at the left, and at the right what
// changes it. What they report is what the user did, as with all controls.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "ui/controls.h"
#include "ui/layout.h"

namespace mixbar::widgets {

// The name, and room for something else that fills the rest of the line.
ui::Row& AddLine(ui::Column& to, std::wstring name);

// With a tip, which comes up anywhere on the line.
ui::Toggle& AddSwitch(ui::Column& to, std::wstring name, bool on, std::function<void(bool on)> changed, std::wstring tip = {});

// A slider from `least` to `most` in steps of `step`. What its value is in words is its tip. `done` is false for as long
// as it is being dragged.
struct Scale {
    float least = 0, most = 1, step = 0.01f;
    std::function<std::wstring(float value)> words;
};
ui::Slider& AddSlider(ui::Column& to, std::wstring name, Scale scale, float value, std::function<void(float value, bool done)> changed);

// Colours to choose from, as round spots. The name of each is its tip.
struct Ink {
    std::optional<ui::Color> color;  // none: the system's accent, whatever that is at the time
    std::wstring name;
};
class InkSpot : public ui::Pressable {
public:
    explicit InkSpot(const Ink& ink) : color_(ink.color) { SetTip(ink.name); }
    void SetChosen(bool chosen);
    bool Chosen() const { return chosen_; }

protected:
    ui::Size OnMeasure(ui::Size) override { return {ui::theme::kControlHeight, ui::theme::kControlHeight}; }
    void Paint(ui::Canvas& canvas) override;

private:
    const std::optional<ui::Color> color_;
    bool chosen_ = false;
};
void AddInks(ui::Column& to, std::wstring name, const std::vector<Ink>& inks, size_t chosen, std::function<void(size_t chosen)> changed);

}  // namespace mixbar::widgets
