#include "widgets/card.h"

#include <cmath>
#include <utility>

#include "core/log.h"
#include "core/tr.h"
#include "ui/canvas.h"
#include "ui/panel_frame.h"
#include "ui/scroll.h"
#include "widgets/setting_lines.h"

namespace mixbar::widgets {

namespace {

using namespace ui;

constexpr wchar_t kClose = 0xE8BB, kRemove = 0xE74D;
constexpr float kSide = 16;  // where the title begins, and everything below it

// Beside the title. It takes the pointer, because it can have a tip.
class StatusLabel : public Label {
public:
    StatusLabel() : Label(L"", TextStyle::Caption) { SetTextAlign(TextAlign::Far); }

protected:
    bool TakesPointer() const override { return true; }
};

// Red in its ink only: all red, it would be the first thing to be seen on the card.
class RemoveButton : public Pressable {
public:
    RemoveButton() : text_(Tr(Str::Remove), TextStyle::Body) {}

protected:
    Size OnMeasure(Size available) override { return {available.w, 36}; }
    void Paint(Canvas& canvas) override {
        const Rect r = LocalBounds();
        canvas.Fill(r, theme::kRadiusControl, Surface(theme::kControl, theme::kControlHover, theme::kControlPress));
        const Color ink = theme::kOff.Alpha(Down() ? 0.72f : 1);
        const float icon = theme::kIcon + theme::kGap, width = text_.Measure(kUnbounded).w, x = canvas.Snap((r.w - icon - width) / 2);
        canvas.Glyph(kRemove, {x, 0, theme::kIcon, r.h}, theme::kIcon, ink);
        canvas.Text(text_, {x + icon, (r.h - LineHeight(TextStyle::Body)) / 2}, width, ink);
    }

private:
    TextBlock text_;
};

}  // namespace

SettingsCard::SettingsCard(WidgetType& type, const WidgetLook& look, json::Value settings) : look_(look), settings_(std::move(settings)) {
    // As on a panel.
    auto& bar = Add<Row>(12.0f);
    bar.SetPadding({kSide, 0, 6, 0});
    bar.SetHeight(PanelFrame::kTitleHeight);
    bar.Add<Label>(Tr(type.Info().name), TextStyle::Strong);
    status_ = &bar.Add<StatusLabel>();
    status_->SetGrow(1);
    auto& close = bar.Add<IconButton>(kClose, 10.0f);
    close.SetSize(28, 28);
    close.SetQuiet(true);
    close.SetTip(Tr(Str::Close));
    close.onClick = [this] { Call(onClose); };

    auto& scroll = Add<ScrollView>();
    scroll.SetGrow(1);
    Column& all = scroll.Content();
    all.SetPadding({kSide, 2, kSide, kSide});
    auto& looks = all.Add<Column>(6.0f);
    auto& features = all.Add<Column>();
    features.SetMargin({0, 8, 0, 0});
    auto& hiding = all.Add<Column>();
    type.AddControls({looks, features, hiding}, settings_, [this](const json::Value& now, bool done) {
        settings_ = now;
        Changed(done);
    });

    AddSlider(looks, Tr(Str::Opacity), {0.1f, 1, 0.01f, [](float v) { return Fmt(L"%d%%", static_cast<int>(std::lround(v * 100))); }},
              look_.opacity, [this](float v, bool done) {
                  look_.opacity = v;
                  Changed(done);
              });
    const auto flip = [this](bool WidgetLook::* what) {
        return [this, what](bool on) {
            look_.*what = on;
            Changed(true);
        };
    };
    AddSwitch(features, Tr(Str::Background), look_.background, flip(&WidgetLook::background));
    AddSwitch(hiding, Tr(Str::HideInFullScreen), look_.hideOverFullScreen, flip(&WidgetLook::hideOverFullScreen));
    AddSwitch(hiding, Tr(Str::HideFromScreenCapture), look_.hideFromCapture, flip(&WidgetLook::hideFromCapture),
              Tr(Str::NoEffectWhileOverlayIsOpen));

    auto& remove = all.Add<RemoveButton>();
    remove.SetMargin({0, 10, 0, 0});
    remove.onClick = [this] { Call(onRemove); };
}

void SettingsCard::SetStatus(const Widget::Status& status) {
    status_->SetText(status.text);
    status_->SetTip(status.detail);
}

}  // namespace mixbar::widgets
