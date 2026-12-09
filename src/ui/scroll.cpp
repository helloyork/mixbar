#include "ui/scroll.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "ui/canvas.h"
#include "ui/scene.h"

namespace mixbar::ui {

namespace {

constexpr float kNotch = 56, kNotchAcross = 78;  // DIPs for one notch of the mouse wheel: about one row, or one column
constexpr float kBarZone = 12;      // how wide the bar is for the pointer
constexpr float kBarThin = 3, kBarWide = 6, kBarInset = 3;
constexpr float kMinThumb = 28;

}  // namespace

// ---- Scroller

Scroller::Scroller(Stack::Direction direction, std::unique_ptr<Stack> content)
    : across_(direction == Stack::Direction::Across), content_(content.get()) {
    Insert(0, std::move(content));
    SetClips(true);
    barShown_.Set(Rest());
}

float Scroller::MaxOffset() const {
    return std::max(0.0f, length_ - Room());
}

float Scroller::Offset() const {
    return std::clamp(offset_.At(Now()), 0.0f, MaxOffset());
}

Point Scroller::ContentOffset() const {
    const float offset = -SnapToPixel(shownOffset_, Scale());
    return across_ ? Point{offset, 0} : Point{0, offset};
}

Size Scroller::OnMeasure(Size available) {
    const Size s = content_->Measure(Unlimited(available));
    return {std::min(s.w, available.w), std::min(s.h, available.h)};
}

void Scroller::OnLayout() {
    const Size size = GetSize(), wanted = content_->Measure(Unlimited(size));
    const float length = across_ ? wanted.w : wanted.h;
    const bool resized = length != length_;
    length_ = length;
    content_->Arrange(across_ ? Rect{0, 0, std::max(length, size.w), size.h} : Rect{0, 0, size.w, std::max(length, size.h)});
    // The content may have become shorter than where we were.
    if (offset_.Target() > MaxOffset()) offset_.Set(MaxOffset());
    const float offset = Offset();
    // Rows that moved have said so themselves; the rest is drawn again only if all of it did.
    if (offset != shownOffset_) Invalidate();
    else if (resized) Invalidate(Bar());
    shownOffset_ = offset;
}

void Scroller::ScrollTo(float offset, bool smooth) {
    const float to = std::clamp(offset, 0.0f, MaxOffset());
    const float seconds = smooth ? theme::Seconds(theme::kMove) : 0;
    if (seconds > 0) {
        offset_.To(to, Now(), seconds);
        RequestFrame();
        return;
    }
    offset_.Set(to);
    if (to == shownOffset_) return;
    shownOffset_ = to;
    Invalidate();
    if (Scene* scene = GetScene()) scene->HoverMayHaveChanged();
}

void Scroller::ScrollIntoView(const View& view, bool smooth) {
    if (!view.IsWithin(content_)) return;
    float from = 0;
    for (const View* v = &view; v != content_; v = v->Parent()) from += Along(v->Bounds().Origin());
    const float to = from + (across_ ? view.Bounds().w : view.Bounds().h), now = offset_.Target();
    if (from < now) ScrollTo(from, smooth);
    else if (to > now + Room()) ScrollTo(to - Room(), smooth);
}

Rect Scroller::Bar() const {
    return across_ ? Rect{0, Bounds().h - kBarZone, Bounds().w, kBarZone} : Rect{Bounds().w - kBarZone, 0, kBarZone, Bounds().h};
}

Rect Scroller::Thumb() const {
    const float room = Room() - 2 * kBarInset;
    const float length = std::max(std::min(kMinThumb, room), room * Room() / std::max(1.0f, length_));
    const float at = kBarInset + (room - length) * (MaxOffset() > 0 ? shownOffset_ / MaxOffset() : 0);
    const float wide = kBarThin + (kBarWide - kBarThin) * barWide_.At(Now());
    return across_ ? Rect{at, Bounds().h - kBarInset - wide, length, wide} : Rect{Bounds().w - kBarInset - wide, at, wide, length};
}

View* Scroller::HitTest(Point p) {
    return Visible() && OnBar(p) ? this : View::HitTest(p);
}

void Scroller::PaintOver(Canvas& canvas) {
    const float shown = barShown_.At(Now());
    if (!Scrolls() || shown <= 0) return;
    const Rect thumb = Thumb();
    canvas.Fill(thumb, std::min(thumb.w, thumb.h) / 2,
                White((dragging_ ? 0.5f : 0.22f + 0.14f * barWide_.At(Now())) * shown));
}

void Scroller::MoveBar(Transition& value, float to, float seconds) {
    if (value.Target() == to) return;
    value.To(to, Now(), theme::Seconds(seconds));
    Invalidate(Bar());
    RequestFrame();
}

void Scroller::OnHoverChanged() {
    MoveBar(barShown_, Hovered() ? 1.0f : Rest(), Hovered() ? 0 : theme::kFade);
    if (!Hovered()) MoveBar(barWide_, 0, theme::kFade);
}

void Scroller::OnMove(const PointerEvent& e) {
    MoveBar(barWide_, OnBar(e.at) ? 1.0f : 0.0f, theme::kFade);
}

void Scroller::OnPress(const PointerEvent& e) {
    if (!OnBar(e.at)) return;
    dragging_ = true;
    const Rect thumb = Thumb();
    const float at = Along(e.at) - Along(thumb.Origin()), length = across_ ? thumb.w : thumb.h;
    // On the thumb it stays under the finger; beside it, the thumb's middle comes to the finger.
    grab_ = at >= 0 && at < length ? at : length / 2;
    OnDrag(e);
    Invalidate();
}

void Scroller::OnDrag(const PointerEvent& e) {
    if (!dragging_) return;
    const Rect thumb = Thumb();
    const float room = Room() - 2 * kBarInset - (across_ ? thumb.w : thumb.h);
    if (room > 0) ScrollTo((Along(e.at) - grab_ - kBarInset) / room * MaxOffset());
}

void Scroller::OnRelease(const PointerEvent&) {
    OnCancel();
}

void Scroller::OnCancel() {
    if (!dragging_) return;
    dragging_ = false;
    Invalidate();
}

void Scroller::OnReset() {
    dragging_ = false;
    barShown_.Set(Rest());
    barWide_.Set(0);
    offset_.Set(offset_.Target());
}

bool Scroller::Turn(float notches) {
    if (!Scrolls()) return false;
    // A notch is a jump, so it is smoothed. A touchpad already sends the hand's own movement in small
    // steps: those are followed as they come.
    const bool notch = std::fabs(notches) >= 1;
    ScrollTo((notch ? offset_.Target() : shownOffset_) - notches * (across_ ? kNotchAcross : kNotch), notch);
    return true;
}

bool Scroller::OnWheel(const PointerEvent& e, float notches) {
    return (across_ || !e.sideways) && Turn(notches);
}

void Scroller::OnFrame(double now) {
    const float offset = Offset();
    const bool moved = offset != shownOffset_;
    shownOffset_ = offset;
    if (moved) {
        Invalidate();
        if (Scene* scene = GetScene()) scene->HoverMayHaveChanged();
    } else {
        Invalidate(Bar());
    }
    if (offset_.Moving(now) || barShown_.Moving(now) || barWide_.Moving(now)) RequestFrame();
}

// ---- Keyed

void Keyed::Sync(const std::vector<std::wstring>& keys, const std::function<std::unique_ptr<View>()>& make,
                const std::function<void(View& row, size_t index)>& bind) {
    KeepRemoved keep;
    // Away first, so that what stays keeps its place when only the end of the list changes.
    std::multiset<std::wstring> wanted(keys.begin(), keys.end());
    for (size_t i = 0; i < rows_.size();) {
        if (const auto it = wanted.find(rows_[i].key); it != wanted.end()) {
            wanted.erase(it);
            ++i;
            continue;
        }
        in_.Remove(*rows_[i].row);
        rows_.erase(rows_.begin() + i);
    }
    for (size_t i = 0; i < keys.size(); ++i) {
        size_t at = i;
        while (at < rows_.size() && rows_[at].key != keys[i]) ++at;
        if (at == rows_.size()) {
            std::unique_ptr<View> row = make();
            rows_.insert(rows_.begin() + i, {keys[i], row.get()});
            in_.Insert(i, std::move(row));
        } else if (at != i) {
            std::rotate(rows_.begin() + i, rows_.begin() + at, rows_.begin() + at + 1);
            in_.MoveChild(at, i);
        }
        bind(*rows_[i].row, i);
    }
}

View* Keyed::RowFor(const std::wstring& key) const {
    for (const Entry& e : rows_)
        if (e.key == key) return e.row;
    return nullptr;
}

// ---- ListRow

void ListRow::SetCurrent(bool current) {
    if (current == current_) return;
    current_ = current;
    Invalidate();
}

void ListRow::OnHoverChanged() {
    Animate(light_, Hovered() ? 1.0f : 0.0f, Hovered() ? 0 : theme::kFade);
}

// As with every button: leaving it with the button down takes the press back.
void ListRow::OnPress(const PointerEvent&) {
    if (onClick) SetDown(true);
}

void ListRow::OnDrag(const PointerEvent& e) {
    if (onClick) SetDown(LocalBounds().Contains(e.at));
}

void ListRow::OnRelease(const PointerEvent&) {
    const bool clicked = down_;
    SetDown(false);
    if (clicked) Call(onClick);
}

void ListRow::SetDown(bool down) {
    if (down == down_) return;
    down_ = down;
    Invalidate();
}

void ListRow::OnFrame(double now) {
    Invalidate();
    if (light_.Moving(now)) RequestFrame();
}

void ListRow::Paint(Canvas& canvas) {
    const Rect r = LocalBounds();
    if (current_) canvas.Fill(r, theme::kRadiusControl, theme::kCurrent);
    const Color light = down_ ? White(0.02f) : onClick ? White(0.065f) : theme::kRowHover;
    canvas.Fill(r, theme::kRadiusControl, light.Alpha(light.a * light_.At(Now())));
}

}  // namespace mixbar::ui
