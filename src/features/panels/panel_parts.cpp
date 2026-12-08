#include "features/panels/panel_parts.h"

#include <algorithm>
#include <cmath>

namespace mixbar {

using namespace ui;

namespace {

// Segoe Fluent Icons, all in Segoe MDL2 Assets too.
constexpr wchar_t kVolume = 0xE767, kMute = 0xE74F, kBell = 0xEA8F;  // Volume, Mute, Ringer

constexpr double kInUse = 2.5;  // seconds

// 「系统声音」: the tile a program without an icon gets, with a bell in it.
class BellTile : public View {
protected:
    Size OnMeasure(Size) override { return {28, 28}; }
    void Paint(Canvas& canvas) override {
        const Rect r = LocalBounds();
        canvas.Fill(r, r.w * 0.24f, White(0.10f));
        canvas.Glyph(kBell, r, 16, White(0.7f));
    }
};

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

CalmList::CalmList() {
    Content().SetPadding(8);
    Content().SetGap(2);
}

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

// ---- HeardRow

HeardRow::HeardRow() : ListRow(12) {
    SetPadding({10, 6, 6, 6});
    auto& picture = Add<View>();
    picture.SetSize(28, 28);
    icon_ = &picture.Add<Picture>();
    bell_ = &picture.Add<BellTile>();
    middle_ = &Add<Column>();
    middle_->SetGrow(1);
    line_ = &middle_->Add<Row>(8.0f);
    name_ = &line_->Add<Label>();
    name_->SetGrow(1);
    mute_ = &Add<IconButton>(kVolume);
    mute_->onClick = [this] { Call(onMute); };
}

void HeardRow::Bind(const audio::Source& who, ProgramMutes::State mute) {
    const bool muted = mute == ProgramMutes::State::Muted, gone = mute == ProgramMutes::State::Gone;
    icon_->SetVisible(!who.system);
    icon_->SetProgram(who.path);
    icon_->SetOpacity(muted ? 0.45f : 1.0f);
    bell_->SetVisible(who.system);
    name_->SetText(who.name);
    name_->SetColor(muted ? theme::kTextDim : theme::kText);
    mute_->SetGlyph(muted ? kMute : kVolume);
    mute_->SetTint(muted ? std::optional<Color>(theme::kOff) : std::nullopt);
    mute_->SetEnabled(!gone);
}

// ---- EmptyNote

EmptyNote::EmptyNote() : Column(6.0f) {
    SetPadding({24, 8, 24, 8});
    Add<Spacer>();
    glyph_ = &Add<Icon>(wchar_t(0), 24.0f, theme::kTextFaint);
    glyph_->SetAlign(Align::Center);
    glyph_->SetMargin({0, 0, 0, 4});
    title_ = &Add<Label>(L"", TextStyle::Strong);
    title_->SetTextAlign(TextAlign::Center);
    title_->SetWrap(true);
    text_ = &Add<Label>(L"", TextStyle::Caption);
    text_->SetTextAlign(TextAlign::Center);
    text_->SetWrap(true);
    Add<Spacer>();
}

void EmptyNote::Set(wchar_t glyph, const std::wstring& title, const std::wstring& text) {
    glyph_->SetGlyph(glyph);
    title_->SetText(title);
    text_->SetText(text);
}

// ---- RecordingNote

RecordingNote::RecordingNote() : Column(3.0f) {
    SetPadding({theme::kPadding, 9, theme::kPadding, 11});
    auto& line = Add<Row>(8.0f);
    sign_ = &line.Add<RecordingSign>();
    status_ = &line.Add<Label>();
    status_->SetGrow(1);
    text_ = &Add<Label>(L"", TextStyle::Caption);
    text_->SetWrap(true);
}

void RecordingNote::Set(const std::wstring& status, const std::wstring& text, bool on) {
    sign_->SetOn(on);
    status_->SetText(status);
    text_->SetText(text);
}

// ---- RecordingSign

void RecordingSign::SetOn(bool on) {
    if (on == on_) return;
    on_ = on;
    Invalidate();
}

void RecordingSign::Paint(Canvas& canvas) {
    const Rect r = LocalBounds();
    if (on_) canvas.Circle(r.Center(), 4, theme::kOff);
    else canvas.Border(r.Inset(1), 4, theme::kTextDim);
}

// ---- the unknown

void PaintUnknown(Canvas& canvas, const Rect& area) {
    const Rect r = canvas.Snap(area);
    if (r.Empty()) return;
    // Slanting lines, as maps have for what has not been surveyed. From the right edge, which is where the known
    // begins, so that they move with it.
    constexpr float kStep = 6;
    canvas.PushClip(r);
    ID2D1SolidColorBrush* brush = canvas.Brush(White(0.09f));
    for (float x = r.Right() + r.h; x > r.x && brush; x -= kStep)
        canvas.D2D()->DrawLine({x - r.h, r.Bottom()}, {x, r.y}, brush, canvas.Hairline());
    canvas.PopClip();
}

}  // namespace mixbar
