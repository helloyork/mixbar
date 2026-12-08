#include "ui/notice_card.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>

#include "core/log.h"
#include "ui/canvas.h"

namespace mixbar::ui {

namespace {

// Seconds.
constexpr float kIn = 0.14f, kOut = 0.28f;
constexpr float kMinHold = 1.4f, kMaxHold = 2.6f;

// DIPs.
constexpr float kAboveTaskbar = 48;
constexpr float kRise = 12;  // how far below its place it starts
constexpr float kHeight = 64;
constexpr float kMinWidth = 232;
constexpr float kMaxWidth = 480;  // "Steam Streaming Speakers (Steam Streaming Speakers)" fits: device names say things twice
constexpr float kPicture = 36;
constexpr float kRadius = 16;

// Writes a line to the log from another thread. On a busy machine it can take more than 100 ms to open the file,
// and the UI thread has the next wheel or notice to show.
void LogInBackground(std::wstring line) {
    auto owned = std::make_unique<std::wstring>(std::move(line));
    const auto write = [](PTP_CALLBACK_INSTANCE, void* context) {
        const std::unique_ptr<std::wstring> text(static_cast<std::wstring*>(context));
        Log(L"%ls", text->c_str());
    };
    if (TrySubmitThreadpoolCallback(write, owned.get(), nullptr)) owned.release();
    else Log(L"%ls", owned->c_str());
}

}  // namespace

NoticeView::NoticeView() : Card(theme::kBody, kRadius, theme::kNoticeShadow) {
    SetHeight(kHeight);
    SetMinWidth(kMinWidth);
    SetMaxWidth(kMaxWidth);
    auto& row = Add<Row>(12.0f);
    row.SetPadding({14, 0, 14, 0});
    row.SetGrow(1);
    icon_ = &row.Add<Picture>();
    icon_->SetSize(kPicture, kPicture);
    lead_ = &row.Add<Badge>();
    lead_->SetSize(kPicture, kPicture);
    auto& words = row.Add<Column>(1.0f);
    words.SetGrow(1);
    title_ = &words.Add<Label>(L"", TextStyle::Title);
    text_ = &words.Add<Label>(L"", TextStyle::Body);
    text_->SetColor(White(0.66f));
    badge_ = &row.Add<Badge>();
    badge_->SetSize(kPicture, kPicture);
    badge_->SetMargin({6, 0, 0, 0});
}

void NoticeView::Set(const Notice& n) {
    const bool icon = !n.iconPath.empty();
    icon_->SetVisible(icon);
    icon_->SetProgram(n.iconPath);
    lead_->SetVisible(!icon && n.glyph);
    badge_->SetVisible(icon && n.glyph);
    lead_->Set(n.glyph, n.tone);
    badge_->Set(n.glyph, n.tone);
    title_->SetText(n.title);
    text_->SetText(n.text);
    text_->SetVisible(!n.text.empty());
}

void NoticeView::Badge::Set(wchar_t glyph, Notice::Tone tone) {
    if (glyph == glyph_ && tone == tone_) return;
    glyph_ = glyph;
    tone_ = tone;
    Invalidate();
}

void NoticeView::Badge::Paint(Canvas& canvas) {
    const Rect r = LocalBounds();
    const bool quiet = tone_ == Notice::Tone::Quiet;
    const Color ink = quiet ? White(0.62f) : tone_ == Notice::Tone::Off ? theme::kOff : theme::Accent().bright;
    canvas.Circle(r.Center(), r.w / 2, quiet ? White(0.08f) : ink.Alpha(0.17f));
    canvas.GlyphInTheMiddle(glyph_, r, 18, ink);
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
    LogInBackground(L"notice: " + n.title + L": " + n.text);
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
