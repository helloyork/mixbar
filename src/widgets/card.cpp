#include "widgets/card.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/log.h"
#include "ui/scroll.h"
#include "ui/text.h"
#include "widgets/setting_lines.h"

namespace mixbar::widgets {

namespace {

using namespace ui;

constexpr wchar_t kClose = 0xE8BB, kRemove = 0xE74D;

// As high as two lines of small print even when there is one: the controls below are not to move when a sentence
// changes.
class TwoLines : public Column {
protected:
    Size OnMeasure(Size available) override {
        const Size size = Column::OnMeasure(available);
        return {size.w, std::max(size.h, 2 * LineHeight(TextStyle::Caption))};
    }
};

}  // namespace

// Nothing shines through, as with the panels.
SettingsCard::SettingsCard(WidgetType& type, const WidgetLook& look, json::Value settings)
    : Card(theme::kBody.Alpha(1), theme::kRadiusPanel, theme::kPanelShadow), look_(look), settings_(std::move(settings)) {
    auto& bar = Add<Row>(10.0f);
    bar.SetPadding({16, 0, 8, 0});
    bar.SetHeight(44);
    bar.Add<Icon>(type.Info().glyph, theme::kIcon, theme::Accent().bright);
    bar.Add<Label>(type.Info().name, TextStyle::Title).SetGrow(1);
    bar.Add<IconButton>(kClose, 10.0f).onClick = [this] { Call(onClose); };
    Add<Divider>();

    auto& scroll = Add<ScrollView>();
    scroll.SetGrow(1);
    Column& all = scroll.Content();
    all.SetPadding({theme::kPadding + 2, 10, theme::kPadding + 2, 10});
    all.SetGap(4);

    auto& says = all.Add<TwoLines>();
    says.SetMargin({0, 0, 0, 6});
    status_ = &says.Add<Label>(L"", TextStyle::Caption);
    status_->SetWrap(true);

    auto& own = all.Add<Column>();
    own.Insert(0, type.CreateControls(settings_, [this](const json::Value& now, bool done) {
        settings_ = now;
        Changed(done);
    }));
    all.Add<Divider>().SetMargin({0, 6, 0, 6});

    AddSlider(all, L"不透明度", {0.1f, 1, 0.01f, [](float v) { return Fmt(L"%d%%", static_cast<int>(std::lround(v * 100))); }},
              look_.opacity, [this](float v, bool done) {
                  look_.opacity = v;
                  Changed(done);
              });
    AddSwitch(all, L"深色背景", look_.background, [this](bool on) {
        look_.background = on;
        Changed(true);
    });
    AddSwitch(all, L"有全屏程序在前面时隐藏", look_.hideOverFullScreen, [this](bool on) {
        look_.hideOverFullScreen = on;
        Changed(true);
    });
    AddSwitch(all, L"不出现在截图和录屏里", look_.hideFromCapture, [this](bool on) {
        look_.hideFromCapture = on;
        Changed(true);
    });
    AddNote(all, L"叠层打开时除外。");

    auto& remove = all.Add<Button>(L"移除这个挂件", Button::Kind::Normal, kRemove);
    remove.SetMargin({0, 4, 0, 0});
    remove.onClick = [this] { Call(onRemove); };
}

void SettingsCard::SetStatus(const std::wstring& status) {
    status_->SetText(status);
}

}  // namespace mixbar::widgets
