#include "widgets/setting_lines.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/language.h"
#include "ui/canvas.h"

namespace mixbar::widgets {

namespace {

using namespace ui;

// As wide as the longest of the names beside a slider, so that the controls are in line: Smoothing in English, 不透明度
// in Chinese.
float NameWidth() {
    return CurrentLanguage() == Language::Chinese ? 60.0f : 68.0f;
}

// Takes the pointer, so that its tip comes up on the name as well.
class Line : public Row {
public:
    Line() : Row(12) { SetHeight(theme::kControlHeight); }

protected:
    bool TakesPointer() const override { return true; }
};

Label& AddName(Row& line, std::wstring name) {
    auto& label = line.Add<Label>(std::move(name));
    label.SetColor(theme::kTextDim);
    return label;
}

}  // namespace

Row& AddLine(Column& to, std::wstring name) {
    auto& line = to.Add<Line>();
    AddName(line, std::move(name)).SetWidth(NameWidth());
    return line;
}

Toggle& AddSwitch(Column& to, std::wstring name, bool on, std::function<void(bool)> changed, std::wstring tip) {
    auto& line = to.Add<Line>();
    line.SetTip(std::move(tip));
    AddName(line, std::move(name)).SetGrow(1);
    auto& toggle = line.Add<Toggle>(on);
    toggle.onChange = std::move(changed);
    return toggle;
}

Slider& AddSlider(Column& to, std::wstring name, Scale scale, float value, std::function<void(float, bool)> changed) {
    auto& slider = AddLine(to, std::move(name)).Add<Slider>((value - scale.least) / (scale.most - scale.least));
    slider.SetGrow(1);
    slider.SetTip(scale.words(value));
    const auto report = [&slider, scale = std::move(scale), changed = std::move(changed)](float at, bool done) {
        const float raw = scale.least + at * (scale.most - scale.least);
        const float stepped = std::clamp(std::round(raw / scale.step) * scale.step, scale.least, scale.most);
        slider.SetTip(scale.words(stepped));
        changed(stepped, done);
    };
    slider.onChange = [report](float at) { report(at, false); };
    slider.onCommit = [report](float at) { report(at, true); };
    return slider;
}

void InkSpot::SetChosen(bool chosen) {
    if (chosen == chosen_) return;
    chosen_ = chosen;
    Invalidate();
}

void InkSpot::Paint(Canvas& canvas) {
    constexpr float kSpot = 10.5f, kRing = 15, kRingLine = 2;
    const Point middle = LocalBounds().Center();
    const float ring = chosen_ ? 1.0f : 0.35f * Light();
    if (ring > 0) {
        canvas.Circle(middle, kRing, White(ring));
        canvas.Circle(middle, kRing - kRingLine, theme::kBody);
    }
    canvas.Circle(middle, Down() ? kSpot - 1 : kSpot, color_.value_or(theme::Accent().bright));
}

void AddInks(Column& to, std::wstring name, const std::vector<Ink>& inks, size_t chosen, std::function<void(size_t)> changed) {
    auto& spots = AddLine(to, std::move(name)).Add<Row>(4.0f);
    for (size_t i = 0; i < inks.size(); ++i) {
        auto& spot = spots.Add<InkSpot>(inks[i]);
        spot.SetChosen(i == chosen);
        spot.onClick = [&spots, i, changed] {
            for (size_t k = 0; k < spots.Children().size(); ++k) static_cast<InkSpot&>(*spots.Children()[k]).SetChosen(k == i);
            changed(i);
        };
    }
}

}  // namespace mixbar::widgets
