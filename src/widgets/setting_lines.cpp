#include "widgets/setting_lines.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace mixbar::widgets {

namespace {

constexpr float kName = 64;   // as wide as the longest of them, so that the controls are in line
constexpr float kValue = 40;  // behind a slider

}  // namespace

ui::Row& AddLine(ui::Column& to, std::wstring name) {
    auto& line = to.Add<ui::Row>(12.0f);
    line.SetHeight(ui::theme::kControlHeight);
    line.Add<ui::Label>(std::move(name)).SetWidth(kName);
    return line;
}

ui::Toggle& AddSwitch(ui::Column& to, std::wstring name, bool on, std::function<void(bool)> changed) {
    auto& line = to.Add<ui::Row>(12.0f);
    line.SetHeight(ui::theme::kControlHeight);
    line.Add<ui::Label>(std::move(name)).SetGrow(1);
    auto& toggle = line.Add<ui::Toggle>(on);
    toggle.onChange = std::move(changed);
    return toggle;
}

ui::Segmented& AddChoice(ui::Column& to, std::wstring name, std::vector<ui::Choice> choices, int selected,
                         std::function<void(int)> changed) {
    auto& choice = AddLine(to, std::move(name)).Add<ui::Segmented>(std::move(choices), selected);
    choice.SetGrow(1);
    choice.onSelect = std::move(changed);
    return choice;
}

ui::Slider& AddSlider(ui::Column& to, std::wstring name, Scale scale, float value, std::function<void(float, bool)> changed) {
    auto& line = AddLine(to, std::move(name));
    auto& slider = line.Add<ui::Slider>((value - scale.least) / (scale.most - scale.least));
    slider.SetGrow(1);
    auto& words = line.Add<ui::Label>(scale.words(value), ui::TextStyle::Caption);
    words.SetWidth(kValue);
    words.SetTextAlign(ui::TextAlign::Far);
    const auto report = [&words, scale = std::move(scale), changed = std::move(changed)](float at, bool done) {
        const float raw = scale.least + at * (scale.most - scale.least);
        const float stepped = std::clamp(std::round(raw / scale.step) * scale.step, scale.least, scale.most);
        words.SetText(scale.words(stepped));
        changed(stepped, done);
    };
    slider.onChange = [report](float at) { report(at, false); };
    slider.onCommit = [report](float at) { report(at, true); };
    return slider;
}

ui::Label& AddNote(ui::Column& to, std::wstring text) {
    auto& note = to.Add<ui::Label>(std::move(text), ui::TextStyle::Caption);
    note.SetWrap(true);
    note.SetMargin({0, 0, 0, 6});
    return note;
}

}  // namespace mixbar::widgets
