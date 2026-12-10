#include "ui/notice_card.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>

#include "core/log.h"

namespace mixbar::ui {

namespace {

// Seconds.
constexpr float kIn = 0.14f, kOut = 0.28f;
constexpr float kMinHold = 1.4f, kMaxHold = 2.6f;

// DIPs.
constexpr float kAboveTaskbar = 48;
constexpr float kRise = 12;  // how far below its place it starts
constexpr float kHeight = 48;
constexpr float kMaxWidth = 480;
constexpr float kGlyphSize = 20;
constexpr float kBetween = 10;  // the title and the text

}  // namespace

NoticeView::NoticeView() : Card(theme::kBody, theme::kRadiusPanel, theme::kNoticeShadow) {
    SetHeight(kHeight);
    SetMaxWidth(kMaxWidth);
    auto& row = Add<Row>(12.0f);
    row.SetPadding({12, 0, 18, 0});
    row.SetGrow(1);
    icon_ = &row.Add<Picture>();
    icon_->SetSize(kPicture, kPicture);
    glyph_ = &row.Add<Icon>(L'\0', kGlyphSize);
    glyph_->SetMargin({2, 0, 0, 0});  // it is as far from the side as from the top
    words_ = &row.Add<Words>();
    words_->SetGrow(1);
}

void NoticeView::Set(const Notice& n) {
    const bool icon = !n.iconPath.empty(), off = n.tone == Notice::Tone::Off;
    icon_->SetVisible(icon);
    icon_->SetProgram(n.iconPath);
    glyph_->SetVisible(!icon && (n.glyph || !n.iconText.empty()));
    glyph_->SetGlyph(n.glyph);
    glyph_->SetIconText(n.iconText);
    glyph_->SetColor(off ? theme::kOff : n.tone == Notice::Tone::Quiet ? theme::kTextDim : theme::kText);
    words_->title->SetText(n.title);
    words_->text->SetText(n.text);
    words_->text->SetVisible(!n.text.empty());
    words_->text->SetColor(off ? theme::kOff : theme::kTextDim);
}

NoticeView::Words::Words() : title(&Add<Label>(L"", TextStyle::Strong)), text(&Add<Label>(L"", TextStyle::Body)) {}

Size NoticeView::Words::OnMeasure(Size available) {
    const Size a = title->Measure({kUnbounded, available.h}), b = text->Measure({kUnbounded, available.h});
    return {std::min(available.w, a.w + (text->Visible() ? kBetween + b.w : 0)), std::max(a.h, b.h)};
}

void NoticeView::Words::OnLayout() {
    const Size size = GetSize(), a = title->Measure({kUnbounded, size.h}), b = text->Measure({kUnbounded, size.h});
    const float rest = text->Visible() ? kBetween + b.w : 0;
    const float width = std::min(a.w, std::max(size.w - rest, text->Visible() ? size.w / 2 : size.w));
    title->Arrange({0, (size.h - a.h) / 2, width, a.h});
    if (text->Visible()) text->Arrange({width + kBetween, (size.h - b.h) / 2, std::max(0.0f, size.w - width - kBetween), b.h});
}

float NoticeCard::Hold(const Notice& n) {
    // A Chinese character takes about as long to read as two or three Latin letters. Fifteen of them are read
    // in the usual moment.
    float length = 0;
    for (const std::wstring* s : {&n.title, &n.text})
        for (const wchar_t c : *s) length += c >= 0x2E80 ? 1.0f : 0.4f;
    return std::clamp(kMinHold + 0.06f * (length - 15), kMinHold, kMaxHold);
}

void NoticeCard::Show(const Notice& n) {
    Display(n);
    Log(L"notice: %ls: %ls", n.title.c_str(), n.text.c_str());
}

void NoticeCard::Display(const Notice& n) {
    if (!window_) {
        window_ = std::make_unique<Window>();
        if (!window_->Create({.mouseThrough = true, .title = L"Mixbar notice"})) {
            window_.reset();
            return;
        }
        layer_ = &window_->GetScene().AddLayer();
        layer_->SetOutset(theme::kNoticeShadow.Extent());
        view_ = &layer_->SetRoot<NoticeView>();
    }

    HMONITOR monitor = nullptr;
    if (n.window && IsWindow(n.window)) {
        monitor = MonitorFromWindow(n.window, MONITOR_DEFAULTTONEAREST);
    } else {
        POINT cursor{};
        GetCursorPos(&cursor);
        monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);
    }
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(monitor, &info)) return;
    const float scale = MonitorScale(monitor);

    // The window has room for the widest card and stays put: a wider or narrower one only moves the layer
    // in it, together with its new picture, where a window that changed size would flicker.
    const auto px = [&](float dips) { return static_cast<int>(std::lround(dips * scale)); };
    const float room = std::ceil(theme::kNoticeShadow.Extent());
    const RECT& work = info.rcWork;
    const int width = px(kMaxWidth + 2 * room), height = px(kHeight + 2 * room + kRise);
    const int left = (work.left + work.right - width) / 2, top = work.bottom - px(kAboveTaskbar) + px(room) - height;
    Scene& scene = window_->GetScene();
    window_->SetBounds({left, top, left + width, top + height});

    view_->Set(n);
    const Size size = layer_->Measure({std::min(kMaxWidth, (work.right - work.left) / scale - 2 * theme::kGap), kHeight});
    const Rect place{(scene.GetSize().w - size.w) / 2, scene.GetSize().h - room - size.h, size.w, size.h};

    const bool fresh = !window_->Shown() || monitor != monitor_;
    monitor_ = monitor;
    if (fresh) {
        layer_->SetBounds(place.Offset({0, kRise}));
        layer_->SetScaleOrigin({size.w / 2, size.h});
        layer_->FadeTo(0, 0);
        layer_->ScaleTo(0.96f, 0);
        const float seconds = theme::Seconds(kIn);
        layer_->MoveTo(place.Origin(), seconds);
        layer_->FadeTo(1, seconds);
        layer_->ScaleTo(1, seconds);
    } else if (const Cubic rising = layer_->Y().Rest(scene.Now()); rising.seconds > 0) {
        // Another one before this one has arrived: what is left of the way, with the new card.
        layer_->SetBounds({place.x, rising.c0, place.w, place.h});
        layer_->MoveTo(place.Origin(), rising.seconds);
    } else {
        layer_->SetBounds(place);
        if (layer_->Opacity().Target() < 1) layer_->FadeTo(1, 0);  // it was leaving: back at once
    }
    scene.Cancel(timer_);
    timer_ = scene.After(kIn + Hold(n), [this] { Leave(); });
    window_->Show();
}

void NoticeCard::Leave() {
    const float seconds = theme::Seconds(kOut);
    layer_->FadeTo(0, seconds, kEaseIn);
    timer_ = window_->GetScene().After(seconds + 0.02, [this] { window_->Hide(); });
}

}  // namespace mixbar::ui
