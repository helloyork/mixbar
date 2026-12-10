#include "ui/controls.h"

#include "ui/canvas.h"
#include "ui/scene.h"
#include "ui/scroll.h"

namespace mixbar::ui {

namespace {

// Glyphs: Segoe Fluent Icons code points, all of them in Segoe MDL2 Assets too.
constexpr wchar_t kChevronDown = 0xE70D;
constexpr wchar_t kCheckMark = 0xE73E;

constexpr float kTextPadding = 14;  // from a button's edge to its text
constexpr float kMainIcon = 20;
constexpr float kCompactHeight = 26, kCompactLeft = 9, kCompactRight = 24;

// Sliders.
constexpr float kSliderHeight = 28, kSliderWidth = 120;
constexpr float kTrackHeight = 6;
constexpr float kCapWidth = 6, kCapHeight = 18;
constexpr float kCapGap = 3;  // clear space between the cap and the track on either side

// Faders.
constexpr float kFaderWidth = 40, kFaderLeast = 48;
constexpr float kFaderTrack = 8;
constexpr float kFaderCapWidth = 30, kFaderCapHeight = 12;
constexpr float kFaderLine = 2, kFaderLineInset = 6;  // across the cap, where the value is read
// The cap covers the track, so its colours are solid.
constexpr Color kFaderCap = Rgb(0xE3E4E7), kFaderCapMuted = Rgb(0x8B8C91), kFaderLineColor = Rgb(0x6E7077);

// Meters, in seconds: how long it takes to cover two thirds of the way.
constexpr double kRise = 0.015, kFall = 0.16;
constexpr float kStill = 0.003f;

constexpr float kMenuItemHeight = 34;
constexpr float kMenuPadding = 5;
constexpr float kMenuMaxHeight = 8 * kMenuItemHeight + 2 * kMenuPadding;

}  // namespace

// ---- Label and Icon

Label::Label(std::wstring text, TextStyle style) : text_(std::move(text), style) {}

void Label::SetText(std::wstring text) {
    if (!text_.SetText(std::move(text))) return;
    if (tips_) SetTip(L"");
    Invalidate();
    InvalidateLayout();
}

void Label::SetStyle(TextStyle style) {
    if (!text_.SetStyle(style)) return;
    Invalidate();
    InvalidateLayout();
}

void Label::SetColor(Color color) {
    if (color_ == color) return;
    color_ = color;
    Invalidate();
}

bool Label::Trimmed() const {
    TextBlock all(Text(), text_.Style());
    all.SetWrap(wrap_);
    if (maxLines_) all.SetMaxLines(1000);  // with a limit, breaks in the text are not breaks
    const Size size = all.Measure(wrap_ ? Bounds().w : kUnbounded);
    return wrap_ ? size.h > Bounds().h + 0.5f : size.w > Bounds().w + 0.5f;
}

void Label::OnHoverChanged() {
    if (tips_ && Hovered()) SetTip(Trimmed() ? Text() : L"");
}

void Label::SetWrap(bool wrap, int maxLines) {
    wrap_ = wrap;
    maxLines_ = maxLines;
    const bool lines = text_.SetMaxLines(maxLines);
    if (text_.SetWrap(wrap) || lines) InvalidateLayout();
}

void Label::SetTextAlign(TextAlign align) {
    if (text_.SetAlign(align)) Invalidate();
}

Size Label::OnMeasure(Size available) {
    text_.SetMaxLines(maxLines_);
    return text_.Measure(available.w);
}

void Label::Paint(Canvas& canvas) {
    if (maxLines_) text_.SetMaxLines(std::clamp(static_cast<int>((Bounds().h + 0.5f) / LineHeight(text_.Style())), 1, maxLines_));
    canvas.Text(text_, {0, 0}, Bounds().w,
                color_.value_or(text_.Style() == TextStyle::Caption ? theme::kTextDim : theme::kText));
}

Icon::Icon(wchar_t glyph, float size, Color color) : glyph_(glyph), size_(size), color_(color) {}

void Icon::SetGlyph(wchar_t glyph) {
    if (glyph == glyph_) return;
    glyph_ = glyph;
    Invalidate();
}

void Icon::SetIconText(std::wstring text) {
    if (text == text_) return;
    text_ = std::move(text);
    Invalidate();
}

void Icon::SetColor(Color color) {
    if (color == color_) return;
    color_ = color;
    Invalidate();
}

void Icon::Paint(Canvas& canvas) {
    if (!text_.empty()) canvas.IconText(text_, LocalBounds(), size_, color_);
    else canvas.Glyph(glyph_, LocalBounds(), size_, color_);
}

// ---- Pressable

void Pressable::OnHoverChanged() {
    Animate(light_, Hovered() ? 1.0f : 0.0f, Hovered() ? 0 : theme::kFade);
}

void Pressable::OnPress(const PointerEvent&) {
    down_ = true;
    Invalidate();
}

void Pressable::OnDrag(const PointerEvent& e) {
    const bool down = LocalBounds().Contains(e.at);
    if (down == down_) return;
    down_ = down;
    Invalidate();
}

void Pressable::OnRelease(const PointerEvent& e) {
    down_ = false;
    Invalidate();
    if (!LocalBounds().Contains(e.at)) return;
    OnClick();
    Call(onClick);
}

void Pressable::OnCancel() {
    down_ = false;
    Invalidate();
}

void Pressable::OnReset() {
    down_ = false;
    light_.Set(0);
}

void Pressable::OnFrame(double now) {
    Invalidate();
    if (light_.Moving(now)) RequestFrame();
}

Color Pressable::Surface(Color rest, Color hover, Color press) const {
    return down_ ? press : Mix(rest, hover, Light());
}

// ---- IconButton

IconButton::IconButton(wchar_t glyph, float glyphSize) : glyph_(glyph), glyphSize_(glyphSize) {}

void IconButton::SetGlyph(wchar_t glyph) {
    if (glyph == glyph_) return;
    glyph_ = glyph;
    Invalidate();
}

void IconButton::SetIconText(std::wstring text) {
    if (text == text_) return;
    text_ = std::move(text);
    Invalidate();
}

void IconButton::SetTint(std::optional<Color> tint) {
    if (tint == tint_) return;
    tint_ = tint;
    Invalidate();
}

void IconButton::SetQuiet(bool quiet) {
    if (quiet == quiet_) return;
    quiet_ = quiet;
    Invalidate();
}

void IconButton::SetInk(std::optional<Color> ink) {
    if (ink == ink_) return;
    ink_ = ink;
    Invalidate();
}

void IconButton::SetFilled(bool filled) {
    if (filled == filled_) return;
    filled_ = filled;
    Invalidate();
}

void IconButton::SetRound(bool round) {
    if (round == round_) return;
    round_ = round;
    Invalidate();
}

void IconButton::Paint(Canvas& canvas) {
    const Rect r = LocalBounds();
    const float radius = round_ ? std::min(r.w, r.h) / 2 : theme::kRadiusControl;
    if (filled_) {
        const theme::AccentColors& accent = theme::Accent();
        canvas.Fill(r, radius, Enabled() ? Surface(accent.fill, Lighten(accent.fill, 0.05f), Mix(accent.fill, Black(1), 0.18f))
                                         : White(0.16f));
        Color ink = Enabled() ? accent.onFill : theme::kText;
        if (Down()) ink.a *= 0.72f;
        // Alone in a circle, a glyph that is off the middle of its square looks like a mistake.
        PaintIcon(canvas, r, ink, round_);
        return;
    }
    const Color fill = tint_  ? Surface(tint_->Alpha(0.15f), tint_->Alpha(0.24f), tint_->Alpha(0.11f))
                       : ink_ ? Surface(ink_->Alpha(0), ink_->Alpha(0.16f), ink_->Alpha(0.10f))
                              : Surface(White(0), theme::kHover, theme::kPress);
    canvas.Fill(r, radius, fill);
    const Color icon = tint_  ? *tint_
                       : ink_ ? Mix(ink_->Alpha(0.8f * ink_->a), *ink_, Light())
                              : Mix(quiet_ ? theme::kTextFaint : White(0.78f), White(1), Light());
    PaintIcon(canvas, r, Down() ? icon.Alpha(icon.a * 0.7f) : icon, false);
}

void IconButton::PaintIcon(Canvas& canvas, const Rect& r, Color c, bool inTheMiddle) {
    if (!text_.empty()) canvas.IconText(text_, r, glyphSize_, c);
    else if (inTheMiddle) canvas.GlyphInTheMiddle(glyph_, r, glyphSize_, c);
    else canvas.Glyph(glyph_, r, glyphSize_, c);
}

// ---- Button

Button::Button(std::wstring text, Kind kind, wchar_t glyph)
    : text_(std::move(text), kind == Kind::Main ? TextStyle::Title : TextStyle::Body), kind_(kind), glyph_(glyph) {}

void Button::SetText(std::wstring text) {
    if (!text_.SetText(std::move(text))) return;
    Invalidate();
    InvalidateLayout();
}

Size Button::OnMeasure(Size available) {
    const bool main = kind_ == Kind::Main;
    const float extra = 2 * kTextPadding + (glyph_ ? (main ? kMainIcon : theme::kIcon) + theme::kGap : 0);
    return {text_.Measure(available.w - extra).w + extra, main ? theme::kMainHeight : theme::kControlHeight};
}

void Button::Paint(Canvas& canvas) {
    const Rect r = LocalBounds();
    // One that cannot be used is grey: a faded accent would still say that this is the thing to press.
    const bool main = kind_ == Kind::Main, lit = main && Enabled();
    const theme::AccentColors& accent = theme::Accent();
    canvas.Fill(r, theme::kRadiusControl,
                lit ? Surface(accent.fill, Lighten(accent.fill, 0.05f), Mix(accent.fill, Black(1), 0.18f))
                    : Surface(theme::kControl, theme::kControlHover, theme::kControlPress));
    Color ink = lit ? accent.onFill : theme::kText;
    if (Down()) ink.a *= 0.72f;
    const float icon = main ? kMainIcon : theme::kIcon, iconRoom = glyph_ ? icon + theme::kGap : 0;
    const float width = std::min(text_.Measure(kUnbounded).w, std::max(0.0f, r.w - 2 * kTextPadding - iconRoom));
    const float x = canvas.Snap((r.w - width - iconRoom) / 2);
    canvas.Glyph(glyph_, {x, 0, icon, r.h}, icon, ink);
    canvas.Text(text_, {x + iconRoom, (r.h - LineHeight(text_.Style())) / 2}, width, ink);
}

// ---- Tile

void Tile::SetMark(Mark mark) {
    if (mark == mark_) return;
    mark_ = mark;
    Invalidate();
    OnLook();
}

void Tile::SetFaint(bool faint) {
    if (faint == faint_) return;
    faint_ = faint;
    Invalidate();
    OnLook();
}

Color Tile::Ink() const {
    if (mark_ == Mark::Chosen) return theme::Accent().onFill;
    return faint_ ? theme::kTextFaint : theme::kText;
}

Color Tile::InkDim() const {
    if (mark_ == Mark::Chosen) return theme::Accent().onFill.Alpha(0.8f);
    return faint_ ? theme::kTextFaint : theme::kTextDim;
}

void Tile::Paint(Canvas& canvas) {
    const Rect r = LocalBounds();
    const theme::AccentColors& accent = theme::Accent();
    if (mark_ == Mark::Chosen) {
        canvas.Fill(r, theme::kRadiusControl, Surface(accent.fill, Lighten(accent.fill, 0.04f), Mix(accent.fill, Black(1), 0.18f)));
        return;
    }
    canvas.Fill(r, theme::kRadiusControl, Surface(faint_ ? White(0.03f) : theme::kControl, theme::kControlHover, theme::kControlPress));
    if (mark_ != Mark::Selected) return;
    constexpr float kLine = 2;
    if (ID2D1SolidColorBrush* brush = canvas.Brush(accent.bright)) {
        const Rect path = r.Inset(kLine / 2);
        const float radius = theme::kRadiusControl - kLine / 2;
        canvas.D2D()->DrawRoundedRectangle({{path.x, path.y, path.Right(), path.Bottom()}, radius, radius}, brush, kLine);
    }
}

// ---- Toggle

Size Toggle::OnMeasure(Size) {
    return {40, 22};
}

void Toggle::Move(bool on) {
    on_ = on;
    Animate(knob_, on ? 1.0f : 0.0f, theme::kMove);
}

void Toggle::SetOn(bool on) {
    if (on != on_) Move(on);
}

void Toggle::OnClick() {
    Move(!on_);
    Call(onChange, on_);
}

void Toggle::OnFrame(double now) {
    Pressable::OnFrame(now);
    if (knob_.Moving(now)) RequestFrame();
}

void Toggle::Paint(Canvas& canvas) {
    const Rect r = LocalBounds();
    const float at = knob_.At(Now());
    const theme::AccentColors& accent = theme::Accent();
    canvas.Fill(r, r.h / 2, Mix(Mix(White(0.12f), White(0.18f), Light()), Lighten(accent.fill, 0.05f * Light()), at));
    if (at < 1) canvas.Border(r, r.h / 2, White(0.20f * (1 - at)));
    // The knob stretches towards the middle while it is pressed, and while it travels.
    const float size = r.h - 8 + 1.5f * Light(), stretch = Down() ? 4.0f : 0.0f;
    const float inset = (r.h - size) / 2, travel = r.w - 2 * inset - size - stretch;
    canvas.Fill({inset + at * travel, inset, size + stretch, size}, size / 2, Mix(White(0.85f), accent.onFill, at));
}

// ---- Slider

float StepByPercent(float value, float notches, float* remainder) {
    if (*remainder * notches < 0) *remainder = 0;  // turned round: nothing of the other way is left over
    *remainder += notches;
    const float whole = std::trunc(*remainder + (*remainder > 0 ? 1e-4f : -1e-4f));
    if (whole == 0) return value;
    *remainder -= whole;
    return std::clamp((std::round(value * 100) + whole) / 100, 0.0f, 1.0f);
}

Slider::Slider(float value) : value_(std::clamp(value, 0.0f, 1.0f)) {}

void Slider::SetValue(float value) {
    value = std::clamp(value, 0.0f, 1.0f);
    if (dragging_ || value == value_ || std::isnan(value)) return;
    value_ = value;
    Invalidate();
}

void Slider::SetMuted(bool muted) {
    if (muted == muted_) return;
    muted_ = muted;
    Invalidate();
}

Size Slider::OnMeasure(Size) {
    return {kSliderWidth, kSliderHeight};
}

Rect Slider::TrackRect() const {
    return {0, SnapToPixel((Bounds().h - kTrackHeight) / 2, Scale()), Bounds().w, kTrackHeight};
}

SliderTrack Slider::Track() const {
    return {0, Bounds().w, kCapWidth};
}

Point Slider::CapAt(float value) const {
    return {Track().CapCenter(value), Bounds().h / 2};
}

void Slider::Follow(float value) {
    if (value == value_) return;
    value_ = value;
    Invalidate();
    Call(onChange, value_);
}

void Slider::OnHoverChanged() {
    MoveCap(light_, Hovered() ? 1.0f : 0.0f, Hovered() ? 0 : theme::kFade);
    if (!Hovered()) wheelRemainder_ = 0;
}

void Slider::MoveCap(Transition& value, float to, float seconds) {
    Animate(value, to, seconds);
    capMoving_ = true;
}

void Slider::OnPress(const PointerEvent& e) {
    const float off = Along(e.at) - Track().CapCenter(value_);
    // The cap is thin: a few DIPs beside it still mean the cap.
    grab_ = std::fabs(off) <= Track().cap / 2 + kCapGap ? off : 0;
    dragging_ = true;
    MoveCap(hold_, 1, 0.06f);
    Follow(Track().ValueAt(Along(e.at) - grab_));
}

void Slider::OnDrag(const PointerEvent& e) {
    Follow(Track().ValueAt(Along(e.at) - grab_));
}

void Slider::OnRelease(const PointerEvent&) {
    OnCancel();
}

void Slider::OnCancel() {
    if (!dragging_) return;
    dragging_ = false;
    MoveCap(hold_, 0, theme::kFade);
    Call(onCommit, value_);
}

void Slider::OnReset() {
    dragging_ = false;
    wheelRemainder_ = 0;
    light_.Set(0);
    hold_.Set(0);
}

void Slider::Turn(float notches) {
    const float value = StepByPercent(value_, notches, &wheelRemainder_);
    if (value == value_) return;
    Follow(value);
    Call(onCommit, value);
}

bool Slider::OnWheel(const PointerEvent& e, float notches) {
    if (e.sideways) return false;
    Turn(notches);
    return true;  // at the end of its range too: the list behind must not start to move instead
}

void Slider::OnFrame(double now) {
    if (!capMoving_) return;
    Invalidate();  // also once after it has arrived
    capMoving_ = light_.Moving(now) || hold_.Moving(now);
    if (capMoving_) RequestFrame();
}

void Slider::PaintFill(Canvas& canvas, const Rect& r) {
    canvas.Fill(r, r.h / 2, theme::Accent().bright);
}

void Slider::Paint(Canvas& canvas) {
    const float light = Light(), hold = Hold();
    const Rect track = TrackRect();
    const float center = canvas.Snap(Track().CapCenter(value_) - kCapWidth / 2) + kCapWidth / 2;

    const float fillEnd = center - kCapWidth / 2 - kCapGap, restStart = center + kCapWidth / 2 + kCapGap;
    canvas.Fill({restStart, track.y, track.Right() - restStart, track.h}, track.h / 2,
                Mix(theme::kTrack, White(0.17f), light));
    if (const Rect fill{0, track.y, fillEnd, track.h}; !fill.Empty()) {
        if (muted_) canvas.Fill(fill, fill.h / 2, White(0.26f));
        else PaintFill(canvas, fill);
    }

    // Held, the cap gets slimmer and taller: the finger has it.
    const float w = kCapWidth - 2 * hold, h = kCapHeight + 2 * light + 2 * hold;
    canvas.Fill({center - w / 2, (Bounds().h - h) / 2, w, h}, w / 2, Mix(White(0.88f), White(1), light));
}

// ---- LevelSlider

float MeterLength(float peak) {
    return std::sqrt(std::clamp(peak, 0.0f, 1.0f));
}

void LevelSlider::SetLevel(float peak) {
    const float target = Muted() || std::isnan(peak) ? 0 : MeterLength(peak);
    if (target == target_) return;
    target_ = target;
    if (std::fabs(target_ - level_) <= kStill && target_ > 0) return;
    if (!levelMoving_) last_ = Now();
    levelMoving_ = true;
    RequestFrame();
}

void LevelSlider::SetMuted(bool muted) {
    if (muted) target_ = level_ = 0;
    Slider::SetMuted(muted);
}

void LevelSlider::OnFrame(double now) {
    if (levelMoving_) {
        const double tau = target_ > level_ ? kRise : kFall;
        level_ = target_ + (level_ - target_) * static_cast<float>(std::exp((last_ - now) / tau));
        last_ = now;
        if (std::fabs(target_ - level_) <= kStill) {
            level_ = target_;
            levelMoving_ = false;
        } else {
            RequestFrame();
        }
        Invalidate(TrackRect());  // a strip: the rest of the row stays as it is
    }
    Slider::OnFrame(now);
}

void LevelSlider::OnReset() {
    Slider::OnReset();
    target_ = level_ = 0;
    levelMoving_ = false;
}

void LevelSlider::PaintFill(Canvas& canvas, const Rect& r) {
    const theme::AccentColors& accent = theme::Accent();
    canvas.Fill(r, r.h / 2, accent.fill.Alpha(0.42f));
    const float lit = r.w * level_;
    if (lit > 0.5f)
        canvas.Fill({r.x, r.y, std::max(lit, std::min(r.w, r.h)), r.h}, r.h / 2, accent.bright);
}

// ---- Fader

void Fader::SetMetered(bool metered) {
    if (metered == metered_) return;
    metered_ = metered;
    Invalidate();
}

Size Fader::OnMeasure(Size) {
    return {kFaderWidth, kFaderLeast};
}

SliderTrack Fader::Track() const {
    return {0, Bounds().h, kFaderCapHeight};
}

Point Fader::CapAt(float value) const {
    return {Bounds().w / 2, Bounds().h - Track().CapCenter(value)};
}

Rect Fader::TrackRect() const {
    return {SnapToPixel((Bounds().w - kFaderTrack) / 2, Scale()), 0, kFaderTrack, Bounds().h};
}

void Fader::Paint(Canvas& canvas) {
    const float light = Light();
    const Rect track = TrackRect();
    const float top = canvas.Snap(CapAt(Value()).y - kFaderCapHeight / 2), middle = top + kFaderCapHeight / 2;

    // Both parts end under the cap.
    const float radius = track.w / 2;
    canvas.Fill({track.x, 0, track.w, middle}, radius, Mix(theme::kTrack, White(0.17f), light));
    const Rect below{track.x, middle, track.w, track.h - middle};
    const theme::AccentColors& accent = theme::Accent();
    canvas.Fill(below, radius, Muted() ? White(0.26f) : metered_ ? accent.fill.Alpha(0.45f) : accent.bright);
    if (const float lit = below.h * Level(); lit > 0.5f) {
        const float h = std::max(lit, std::min(below.h, below.w));
        canvas.Fill({below.x, below.Bottom() - h, below.w, h}, radius, accent.bright);
    }

    // Held, it is a little wider: the finger has it.
    const float w = kFaderCapWidth + 2 * Hold(), x = (Bounds().w - w) / 2;
    canvas.Fill({x, top, w, kFaderCapHeight}, 4, Mix(Muted() ? kFaderCapMuted : kFaderCap, White(1), light));
    const float line = canvas.Snap(kFaderLine);
    canvas.Fill({x + kFaderLineInset, canvas.Snap(middle - line / 2), w - 2 * kFaderLineInset, line}, 0, kFaderLineColor);
}

// ---- Segmented

Segmented::Segmented(std::vector<Choice> choices, int selected) : selected_(selected), pill_(static_cast<float>(selected)) {
    SetChoices(std::move(choices));
}

void Segmented::SetChoices(std::vector<Choice> choices) {
    if (choices == choices_) return;
    choices_ = std::move(choices);
    texts_.clear();
    for (const Choice& c : choices_) texts_.emplace_back(c.text, TextStyle::Body);
    hot_ = -1;
    Invalidate();
    InvalidateLayout();
}

void Segmented::SetSelected(int selected) {
    if (selected == selected_) return;
    selected_ = selected;
    Animate(pill_, static_cast<float>(selected), theme::kMove);
}

Size Segmented::OnMeasure(Size) {
    float widest = 0;
    for (size_t i = 0; i < choices_.size(); ++i) {
        const float icon = choices_[i].glyph ? theme::kIcon + (choices_[i].text.empty() ? 0 : 6) : 0;
        widest = std::max(widest, texts_[i].Measure(kUnbounded).w + icon);
    }
    return {(widest + 2 * kTextPadding) * choices_.size() + 4, theme::kControlHeight};
}

Rect Segmented::Segment(float index) const {
    const Rect inner = LocalBounds().Inset(2);
    const float w = inner.w / std::max<size_t>(1, choices_.size());
    return {inner.x + index * w, inner.y, w, inner.h};
}

int Segmented::At(Point p) const {
    for (int i = 0; i < static_cast<int>(choices_.size()); ++i)
        if (p.x < Segment(static_cast<float>(i)).Right() || i + 1 == static_cast<int>(choices_.size())) return i;
    return -1;
}

void Segmented::OnHoverChanged() {
    if (!Hovered()) hot_ = -1;
    Invalidate();
}

void Segmented::OnMove(const PointerEvent& e) {
    const int hot = At(e.at);
    if (hot == hot_) return;
    hot_ = hot;
    Invalidate();
}

void Segmented::OnPress(const PointerEvent& e) {
    const int at = At(e.at);
    if (at < 0 || at == selected_) return;
    SetSelected(at);
    Call(onSelect, at);
}

void Segmented::OnFrame(double now) {
    Invalidate();
    if (pill_.Moving(now)) RequestFrame();
}

void Segmented::Paint(Canvas& canvas) {
    const Rect r = LocalBounds();
    canvas.Fill(r, theme::kRadiusControl, White(0.06f));
    if (selected_ >= 0 && selected_ < static_cast<int>(choices_.size())) {
        const Rect pill = canvas.Snap(Segment(pill_.At(Now())));
        canvas.Fill(pill, theme::kRadiusControl - 2, White(0.15f));
    }
    for (int i = 0; i < static_cast<int>(choices_.size()); ++i) {
        const Rect s = Segment(static_cast<float>(i));
        const Color ink = i == selected_ ? theme::kText : i == hot_ ? White(0.85f) : theme::kTextDim;
        const wchar_t glyph = choices_[i].glyph;
        const float iconRoom = glyph ? theme::kIcon + (choices_[i].text.empty() ? 0 : 6) : 0;
        const float w = std::min(texts_[i].Measure(kUnbounded).w, std::max(0.0f, s.w - 12 - iconRoom));
        const float x = canvas.Snap(s.x + (s.w - w - iconRoom) / 2);
        canvas.Glyph(glyph, {x, 0, theme::kIcon, r.h}, theme::kIcon, ink);
        canvas.Text(texts_[i], {x + iconRoom, (r.h - LineHeight(TextStyle::Body)) / 2}, w, ink);
    }
}

// ---- DropDown

namespace {

class MenuItem : public View {
public:
    MenuItem(const Choice& choice, bool selected, std::function<void()> choose)
        : text_(choice.text, TextStyle::Body), glyph_(choice.glyph), selected_(selected), choose_(std::move(choose)) {}

protected:
    Size OnMeasure(Size available) override {
        const float extra = kLeft + (glyph_ ? theme::kIcon + 10 : 0) + kRight;
        return {text_.Measure(available.w - extra).w + extra, kMenuItemHeight};
    }
    bool TakesPointer() const override { return true; }
    void OnHoverChanged() override { Invalidate(); }
    void OnPress(const PointerEvent&) override { Invalidate(); }
    void OnRelease(const PointerEvent& e) override {
        if (LocalBounds().Contains(e.at)) Call(choose_);
    }
    void OnDrop(const PointerEvent&) override { Call(choose_); }
    void Paint(Canvas& canvas) override {
        const Rect r = LocalBounds();
        if (Hovered()) canvas.Fill(r, theme::kRadiusControl - 2, Pressed() ? theme::kPress : theme::kHover);
        const Color ink = selected_ ? theme::Accent().bright : theme::kText;
        float x = kLeft;
        if (glyph_) {
            canvas.Glyph(glyph_, {x, 0, theme::kIcon, r.h}, theme::kIcon, selected_ ? ink : White(0.8f));
            x += theme::kIcon + 10;
        }
        canvas.Text(text_, {x, (r.h - LineHeight(TextStyle::Body)) / 2}, r.w - x - kRight, ink);
        if (selected_) canvas.Glyph(kCheckMark, {r.w - kRight, 0, kRight, r.h}, 12, ink);
    }

private:
    static constexpr float kLeft = 10, kRight = 34;
    TextBlock text_;
    wchar_t glyph_;
    bool selected_;
    std::function<void()> choose_;
};

}  // namespace

DropDown::DropDown(std::vector<Choice> choices, int selected) : choices_(std::move(choices)), selected_(selected) {
    ShowSelected();
}

DropDown::~DropDown() = default;

void DropDown::ShowSelected() {
    const bool any = selected_ >= 0 && selected_ < static_cast<int>(choices_.size());
    if (!text_.SetText(any ? choices_[selected_].text : placeholder_)) return;
    Invalidate();
    InvalidateLayout();
}

void DropDown::SetChoices(std::vector<Choice> choices) {
    if (choices == choices_) return;
    choices_ = std::move(choices);
    CloseList();
    ShowSelected();
    Invalidate();
    InvalidateLayout();
}

void DropDown::SetSelected(int selected) {
    if (selected == selected_) return;
    selected_ = selected;
    Invalidate();  // the glyph can differ where the text is the same
    ShowSelected();
}

void DropDown::SetPlaceholder(std::wstring text) {
    placeholder_ = std::move(text);
    ShowSelected();
}

void DropDown::SetCompact(bool compact) {
    if (compact == compact_) return;
    compact_ = compact;
    Invalidate();
    InvalidateLayout();
}

Size DropDown::OnMeasure(Size available) {
    if (compact_) {
        const bool glyph = selected_ >= 0 && selected_ < static_cast<int>(choices_.size()) && choices_[selected_].glyph;
        const float extra = kCompactLeft + (glyph ? theme::kIcon + 6 : 0) + kCompactRight;
        return {std::min(available.w, text_.Measure(kUnbounded).w + extra), kCompactHeight};
    }
    // As wide as its widest entry, so that choosing another does not move what is next to it.
    float widest = 0;
    for (const Choice& c : choices_) {
        TextBlock t(c.text, TextStyle::Body);
        widest = std::max(widest, t.Measure(kUnbounded).w + (c.glyph ? theme::kIcon + theme::kGap : 0));
    }
    return {std::min(available.w, std::max(widest, text_.Measure(kUnbounded).w) + 12 + 34), theme::kControlHeight};
}

void DropDown::OnPress(const PointerEvent&) {
    Open();
}

void DropDown::Open() {
    Scene* scene = GetScene();
    if (!scene || choices_.empty()) return;
    auto card = std::make_unique<Card>(theme::kBodyRaised, theme::kRadiusControl + 3, theme::kPopupShadow);
    card->SetPadding(kMenuPadding);
    card->SetMinWidth(Bounds().w);
    auto& list = card->Add<ScrollView>();
    list.SetGrow(1);
    View* current = nullptr;
    for (int i = 0; i < static_cast<int>(choices_.size()); ++i) {
        auto& item = list.Content().Add<MenuItem>(choices_[i], i == selected_, [this, i] { Choose(i); });
        if (i == selected_) current = &item;
    }
    card->SetMaxHeight(kMenuMaxHeight);
    open_ = true;
    Invalidate();
    // Give the pointer up, so that a button still held can be dragged into the list.
    scene->ReleasePointer(*this);
    scene->OpenPopup(std::move(card), WindowBounds(), theme::kPopupShadow, [this] {
        open_ = false;
        Invalidate();
    });
    scene->Layout();
    if (current) list.ScrollIntoView(*current);
}

void DropDown::Choose(int index) {
    if (Scene* scene = GetScene()) scene->ClosePopup();
    if (index == selected_) return;
    SetSelected(index);
    Call(onSelect, index);
}

void DropDown::OnReset() {
    Pressable::OnReset();
    CloseList();
}

void DropDown::CloseList() {
    if (!open_) return;
    if (Scene* scene = GetScene()) scene->ClosePopup();
    open_ = false;
}

void DropDown::Paint(Canvas& canvas) {
    const Rect r = LocalBounds();
    canvas.Fill(r, compact_ ? theme::kRadiusControl - 2 : theme::kRadiusControl,
                open_ ? theme::kControlPress : Surface(theme::kControl, theme::kControlHover, theme::kControlPress));
    const bool any = selected_ >= 0 && selected_ < static_cast<int>(choices_.size());
    const float right = compact_ ? kCompactRight : 34;
    float x = compact_ ? kCompactLeft : 12;
    if (any && choices_[selected_].glyph) {
        canvas.Glyph(choices_[selected_].glyph, {x, 0, theme::kIcon, r.h}, theme::kIcon, White(0.8f));
        x += theme::kIcon + (compact_ ? 6 : theme::kGap);
    }
    const Color ink = !any ? theme::kTextDim : compact_ ? Mix(White(0.78f), White(1), Light()) : theme::kText;
    canvas.Text(text_, {x, (r.h - LineHeight(TextStyle::Body)) / 2}, r.w - x - right, ink);
    const float chevron = compact_ ? 8.0f : 10.0f;
    canvas.Glyph(kChevronDown, {r.w - right + (compact_ ? 2 : 4), 0, right - 4, r.h}, chevron, White(open_ ? 0.9f : 0.6f));
}

}  // namespace mixbar::ui
