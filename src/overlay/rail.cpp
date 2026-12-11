#include "overlay/rail.h"

#include <utility>

#include "overlay/geometry.h"
#include "ui/canvas.h"
#include "ui/controls.h"

namespace mixbar::overlay {

namespace {

using namespace ui;

constexpr float kAround = 6, kBetween = 2;
constexpr float kHeight = 58, kLowHeight = 42;
constexpr float kGlyph = 20, kGlyphAt = 10, kNameAt = 36;

}  // namespace

class Rail::Button : public Pressable {
public:
    explicit Button(Panel& panel) : panel(panel), name_(Tr(panel.Info().railName.value_or(panel.Info().title)), TextStyle::Caption) {
        name_.SetAlign(TextAlign::Center);
    }

    void SetOpen(bool open) {
        if (open == open_) return;
        open_ = open;
        Invalidate();
    }
    void SetNamed(bool named) {
        // The whole title where the rail does not show it.
        const std::wstring& title = Tr(panel.Info().title);
        SetTip(named && name_.Text() == title ? L"" : title);
        if (named == named_) return;
        named_ = named;
        Invalidate();
        InvalidateLayout();
    }

    Panel& panel;

protected:
    Size OnMeasure(Size) override { return {kRailWidth - 2 * kAround, named_ ? kHeight : kLowHeight}; }

    void Paint(Canvas& canvas) override {
        const Rect r = LocalBounds();
        canvas.Fill(r, theme::kRadiusControl - 1,
                    open_ ? Surface(White(0.11f), White(0.16f), White(0.08f)) : Surface(White(0), theme::kHover, theme::kPress));
        Color ink = open_ ? theme::kText : Mix(theme::kTextDim, theme::kText, Light());
        if (Down()) ink.a *= 0.7f;
        canvas.Glyph(panel.Info().glyph, named_ ? Rect{0, kGlyphAt, r.w, kGlyph} : r, kGlyph, ink);
        if (named_) canvas.Text(name_, {0, kNameAt}, r.w, ink);
    }

private:
    TextBlock name_;
    bool open_ = false;
    bool named_ = true;
};

Rail::Rail(const Panels& panels) {
    SetPadding(kAround);
    SetGap(kBetween);
    for (const Intent intent : {Intent::Control, Intent::Diagnose, Intent::Capture, Intent::Watch, Intent::Settings}) {
        bool first = !buttons_.empty();
        for (const auto& panel : panels.All()) {
            if (panel->Info().intent != intent) continue;
            if (std::exchange(first, false)) Add<Divider>().SetMargin({4, 4, 4, 4});
            auto& button = Add<Button>(*panel);
            button.onClick = [this, &panel = *panel] { Call(onClick, panel); };
            buttons_.push_back(&button);
        }
    }
}

void Rail::SetOpen(const Panel& panel, bool open) {
    for (Button* b : buttons_)
        if (&b->panel == &panel) b->SetOpen(open);
}

void Rail::SetNames(bool names) {
    for (Button* b : buttons_) b->SetNamed(names);
}

}  // namespace mixbar::overlay
