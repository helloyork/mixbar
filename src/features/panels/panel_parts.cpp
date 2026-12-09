#include "features/panels/panel_parts.h"

#include <algorithm>
#include <cmath>

namespace mixbar {

using namespace ui;

namespace {

// Segoe Fluent Icons, all in Segoe MDL2 Assets too.
constexpr wchar_t kVolume = 0xE767, kMute = 0xE74F, kBell = 0xEA8F;  // Volume, Mute, Ringer

constexpr double kInUse = 2.5;  // seconds

constexpr float kBarMove = 0.25f;  // seconds until a bar is as long as it should be
constexpr float kBarStill = 1.5f;  // DIPs it may be wrong by: a steady hum is a bar that stands still

}  // namespace

// ---- Ticker

void Ticker::Arm(double seconds) {
    Scene* scene = GetScene();
    if (!scene) return;
    scene->Cancel(timer_);
    timer_ = scene->After(seconds, [this] {
        timer_ = 0;
        Soon();
    });
}

void Ticker::Soon() {
    if (GetScene()) Arm(tick_());
}

void Ticker::OnAttached() {
    Arm(0);
}

void Ticker::OnReset() {
    if (Scene* scene = GetScene()) scene->Cancel(timer_);
    timer_ = 0;
}

// ---- CalmList

bool CalmList::InUse() const {
    return Hovered() && Now() - used_ < kInUse;
}

void CalmList::OnMove(const PointerEvent& e) {
    used_ = Now();
    List::OnMove(e);
}

bool CalmList::OnWheel(const PointerEvent& e, float notches) {
    used_ = Now();
    return List::OnWheel(e, notches);
}

// ---- a program in a row

SourceIcon::SourceIcon() {
    program_ = &Add<Picture>();
    bell_ = &Add<Icon>(kBell, 20.0f);
}

void SourceIcon::Set(const audio::Source& who, bool faint) {
    program_->SetVisible(!who.system);
    program_->SetProgram(who.path);
    program_->SetOpacity(faint ? 0.45f : 1.0f);
    bell_->SetVisible(who.system);
    bell_->SetColor(faint ? theme::kTextFaint : White(0.78f));
}

void NameLabel::Set(const std::wstring& name) {
    SetText(name);
    SetTip(Trimmed() ? name : std::wstring());
}

MuteButton::MuteButton() : IconButton(kVolume) {
    SetQuiet(true);
}

void MuteButton::Set(ProgramMutes::State state) {
    const bool muted = state == ProgramMutes::State::Muted;
    SetGlyph(muted ? kMute : kVolume);
    SetTint(muted ? std::optional<Color>(theme::kOff) : std::nullopt);
    SetTip(muted ? L"取消静音" : L"静音");
    SetEnabled(state != ProgramMutes::State::Gone);
}

// ---- BarRow

Color SteadyBar(Color accentFill) {
    Color c = accentFill;
    // Several such bars together are a large area, so none of them is as strong as a button. Light accents go further down.
    for (float dark = 0.5f; dark < 1; dark += 0.02f) {
        c = Mix(accentFill, theme::kBody, dark);
        if (Contrast(White(1), c) >= 4.5f) break;
    }
    return c;
}

float BarRow::Longest() const {
    return std::max(0.0f, Bounds().w - beside_);
}

float BarRow::End() const {
    return SnapToPixel(length_.At(Now()) * Longest(), Scale());
}

void BarRow::SetBar(float share, bool steady) {
    if (steady != steady_) {
        steady_ = steady;
        Invalidate();
    }
    // One that falls silent has no bar, however short it was.
    if (std::fabs(share - share_) * Longest() < kBarStill && (share > 0) == (share_ > 0)) return;
    share_ = share;
    length_.To(share, Now(), theme::Seconds(kBarMove));
    RequestFrame();
}

void BarRow::OnFrame(double now) {
    // Only what has been covered or uncovered.
    const float end = End(), from = std::min(end, drawn_), to = std::max(end, drawn_);
    if (to > from) Invalidate({from - 1, 0, to - from + 2, Bounds().h});
    drawn_ = end;
    if (length_.Moving(now)) RequestFrame();
}

void BarRow::OnReset() {
    ListRow::OnReset();
    length_.Set(length_.Target());
}

void BarRow::Paint(Canvas& canvas) {
    const Rect r = LocalBounds();
    constexpr float kRadius = theme::kRadiusControl - 2;
    canvas.Fill(r, kRadius, White(0.045f));
    const float end = End();
    if (end <= 0) return;
    // Round where the row is round, and cut off straight where the sound ends.
    canvas.PushClip({0, 0, end, r.h});
    canvas.Fill(r, kRadius, steady_ ? SteadyBar(theme::Accent().fill) : White(0.11f));
    canvas.PopClip();
}

// ---- a stretch of time

void PaintUnknown(Canvas& canvas, const Rect& area) {
    const Rect r = canvas.Snap(area);
    if (r.Empty()) return;
    // Slanting lines, as maps have for what has not been surveyed. From the right edge, which is where the known
    // begins, so that they move with it.
    constexpr float kStep = 8;
    canvas.PushClip(r);
    ID2D1SolidColorBrush* brush = canvas.Brush(White(0.075f));
    for (float x = r.Right() + r.h; x > r.x && brush; x -= kStep)
        canvas.D2D()->DrawLine({x - r.h, r.Bottom()}, {x, r.y}, brush, canvas.Hairline());
    canvas.PopClip();
}

StateWords::StateWords() {
    text_ = &Add<Label>();
    text_->SetColor(theme::kTextDim);
    text_->SetWrap(true, 2);
    text_->SetTextAlign(TextAlign::Center);
    SetVisible(false);
}

void StateWords::Set(std::wstring text) {
    SetVisible(!text.empty());
    text_->SetText(std::move(text));
}

void StateWords::OnLayout() {
    const Size size = GetSize(), words = text_->Measure({std::max(0.0f, size.w - 4 * theme::kPadding), kUnbounded});
    text_->Arrange({(size.w - words.w) / 2, (size.h - words.h) / 2, words.w, words.h});
}

void StateWords::Paint(Canvas& canvas) {
    const Rect& t = text_->Bounds();
    canvas.Fill(canvas.Snap(Rect{t.x - 10, t.y - 4, t.w + 20, t.h + 8}), theme::kRadiusSmall, theme::kBody);
}

void RecordingDot::Paint(Canvas& canvas) {
    const Rect r = LocalBounds();
    // Clear of the sound behind it, which can have the same colour.
    canvas.Circle(r.Center(), r.w / 2, theme::kBody);
    canvas.Circle(r.Center(), 4.5f, Rgb(0xFF5C68));
}

void SayingButton::Say(const std::wstring& words) {
    says_ = words;
    SetText(words);
}

}  // namespace mixbar
