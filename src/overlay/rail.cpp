#include "overlay/rail.h"

#include <algorithm>
#include <utility>

#include "overlay/geometry.h"
#include "ui/canvas.h"
#include "ui/controls.h"
#include "ui/scene.h"

namespace mixbar::overlay {

namespace {

using namespace ui;

constexpr float kButton = 40, kPitch = 44;  // the part that lights up, and from one button to the next
constexpr float kGlyph = 20;
constexpr float kMarkWidth = 3, kMarkHeight = 16, kMarkAt = 2;
constexpr float kNameGap = 8;  // from the rail to a name

const wchar_t* NameOf(Intent intent) {
    switch (intent) {
    case Intent::Control: return L"控制";
    case Intent::Diagnose: return L"诊断";
    case Intent::Capture: return L"捕获";
    case Intent::Watch: return L"挂件";
    }
    return L"";
}

}  // namespace

class Rail::Button : public Pressable {
public:
    Button(Rail& rail, Panel& panel) : panel(panel), rail_(rail) {}

    void SetOpen(bool open) {
        if (open == open_) return;
        open_ = open;
        Invalidate();
    }

    Panel& panel;

protected:
    Size OnMeasure(Size) override { return {kRailWidth, kPitch}; }

    void Paint(Canvas& canvas) override {
        const Rect all = LocalBounds();
        const Rect box{(all.w - kButton) / 2, (all.h - kButton) / 2, kButton, kButton};
        const Color accent = theme::Accent().bright;
        canvas.Fill(box, theme::kRadiusControl, Surface(White(0), theme::kHover, theme::kPress));
        Color ink = open_ ? accent : Mix(White(0.78f), White(1), Light());
        if (Down()) ink.a *= 0.7f;
        canvas.Glyph(panel.Info().glyph, box, kGlyph, ink);
        if (open_) canvas.Fill(canvas.Snap(Rect{kMarkAt, (all.h - kMarkHeight) / 2, kMarkWidth, kMarkHeight}), kMarkWidth / 2, accent);
    }

    void OnClick() override { rail_.HideName(); }  // a panel opens where it is
    void OnHoverChanged() override {
        Pressable::OnHoverChanged();
        if (Hovered()) rail_.ShowName(*this);
        else rail_.HideName();
    }

private:
    Rail& rail_;
    bool open_ = false;
};

Rail::Rail(const Panels& panels) {
    SetPadding({0, 8, 0, 6});
    for (const Intent intent : {Intent::Control, Intent::Diagnose, Intent::Capture, Intent::Watch}) {
        bool first = true;
        for (const auto& panel : panels.All()) {
            if (panel->Info().intent != intent) continue;
            if (std::exchange(first, false)) {
                auto& name = Add<Label>(NameOf(intent), TextStyle::Caption);
                name.SetColor(theme::kTextFaint);
                name.SetTextAlign(TextAlign::Center);
                name.SetMargin({0, buttons_.empty() ? 2.0f : 10.0f, 0, 2});
            }
            auto& button = Add<Button>(*this, *panel);
            button.onClick = [this, &panel = *panel] { Call(onClick, panel); };
            buttons_.push_back(&button);
        }
    }
}

void Rail::SetOpen(const Panel& panel, bool open) {
    for (Button* b : buttons_)
        if (&b->panel == &panel) b->SetOpen(open);
}

void Rail::ShowName(const Button& button) {
    HideName();
    Scene& scene = *GetScene();
    Layer& layer = scene.AddLayer();
    name_ = layer.Id();
    layer.SetTakesPointer(false);
    layer.SetOutset(theme::kPopupShadow.Extent());
    auto& card = layer.SetRoot<Card>(theme::kBodyRaised, theme::kRadiusControl, theme::kPopupShadow);
    card.SetPadding({12, 7});
    card.Add<Label>(button.panel.Info().title);
    const Size size = layer.Measure({kUnbounded, kUnbounded});
    const Rect at = button.WindowBounds();
    layer.SetBounds({at.Right() + kNameGap, at.Center().y - size.h / 2, size.w, size.h});
    layer.FadeTo(0, 0);
    layer.FadeTo(1, theme::Seconds(theme::kClose));
}

void Rail::HideName() {
    const uint64_t id = std::exchange(name_, 0);
    if (!id || !GetScene()) return;
    for (const auto& layer : GetScene()->Layers())
        if (layer->Id() == id) return GetScene()->RemoveLayer(*layer);
}

void Rail::OnReset() {
    HideName();
}

}  // namespace mixbar::overlay
