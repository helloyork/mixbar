#include "ui/scroll.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "ui/canvas.h"
#include "ui/scene.h"

namespace mixbar::ui {

namespace {

constexpr float kNotch = 56;        // DIPs for one notch of the mouse wheel: about one row
constexpr float kBarZone = 12;      // how wide the bar is for the pointer
constexpr float kBarThin = 3, kBarWide = 6, kBarInset = 3;
constexpr float kMinThumb = 28;

}  // namespace

// ---- ScrollView

ScrollView::ScrollView() : content_(&Add<Column>()) {
    SetClips(true);
}

float ScrollView::MaxOffset() const {
    return std::max(0.0f, contentHeight_ - Bounds().h);
}

float ScrollView::Offset() const {
    return std::clamp(offset_.At(Now()), 0.0f, MaxOffset());
}

Point ScrollView::ContentOffset() const {
    return {0, -SnapToPixel(shownOffset_, Scale())};
}

Size ScrollView::OnMeasure(Size available) {
    const Size s = content_->Measure({available.w, kUnbounded});
    return {s.w, std::min(s.h, available.h)};
}

void ScrollView::OnLayout() {
    const float height = content_->Measure({Bounds().w, kUnbounded}).h;
    const bool resized = height != contentHeight_;
    contentHeight_ = height;
    content_->Arrange({0, 0, Bounds().w, std::max(contentHeight_, Bounds().h)});
    // The content may have become shorter than where we were.
    if (offset_.Target() > MaxOffset()) offset_.Set(MaxOffset());
    const float offset = Offset();
    // Rows that moved have said so themselves; the rest is drawn again only if all of it did.
    if (offset != shownOffset_) Invalidate();
    else if (resized) Invalidate({Bounds().w - kBarZone, 0, kBarZone, Bounds().h});
    shownOffset_ = offset;
}

void ScrollView::ScrollTo(float offset, bool smooth) {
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

void ScrollView::ScrollIntoView(const View& view, bool smooth) {
    if (!view.IsWithin(content_)) return;
    float top = 0;
    for (const View* v = &view; v != content_; v = v->Parent()) top += v->Bounds().y;
    const float bottom = top + view.Bounds().h, now = offset_.Target();
    if (top < now) ScrollTo(top, smooth);
    else if (bottom > now + Bounds().h) ScrollTo(bottom - Bounds().h, smooth);
}

Rect ScrollView::Thumb() const {
    const float room = Bounds().h - 2 * kBarInset, wide = barWide_.At(Now());
    const float h = std::max(std::min(kMinThumb, room), room * Bounds().h / std::max(1.0f, contentHeight_));
    const float y = kBarInset + (room - h) * (MaxOffset() > 0 ? shownOffset_ / MaxOffset() : 0);
    const float w = kBarThin + (kBarWide - kBarThin) * wide;
    return {Bounds().w - kBarInset - w, y, w, h};
}

bool ScrollView::OnBar(Point p) const {
    return Scrolls() && LocalBounds().Contains(p) && p.x >= Bounds().w - kBarZone;
}

View* ScrollView::HitTest(Point p) {
    return Visible() && OnBar(p) ? this : View::HitTest(p);
}

void ScrollView::PaintOver(Canvas& canvas) {
    const float shown = barShown_.At(Now());
    if (!Scrolls() || shown <= 0) return;
    const Rect thumb = Thumb();
    canvas.Fill(thumb, thumb.w / 2, White((dragging_ ? 0.5f : 0.22f + 0.14f * barWide_.At(Now())) * shown));
}

void ScrollView::MoveBar(Transition& value, float to, float seconds) {
    if (value.Target() == to) return;
    value.To(to, Now(), theme::Seconds(seconds));
    Invalidate({Bounds().w - kBarZone, 0, kBarZone, Bounds().h});
    RequestFrame();
}

void ScrollView::OnHoverChanged() {
    MoveBar(barShown_, Hovered() ? 1.0f : 0.0f, Hovered() ? 0 : theme::kFade);
    if (!Hovered()) MoveBar(barWide_, 0, theme::kFade);
}

void ScrollView::OnMove(const PointerEvent& e) {
    MoveBar(barWide_, OnBar(e.at) ? 1.0f : 0.0f, theme::kFade);
}

void ScrollView::OnPress(const PointerEvent& e) {
    if (!OnBar(e.at)) return;
    dragging_ = true;
    const Rect thumb = Thumb();
    // On the thumb it stays under the finger; beside it, the thumb's middle comes to the finger.
    grab_ = e.at.y >= thumb.y && e.at.y < thumb.Bottom() ? e.at.y - thumb.y : thumb.h / 2;
    OnDrag(e);
    Invalidate();
}

void ScrollView::OnDrag(const PointerEvent& e) {
    if (!dragging_) return;
    const float room = Bounds().h - 2 * kBarInset - Thumb().h;
    if (room > 0) ScrollTo((e.at.y - grab_ - kBarInset) / room * MaxOffset());
}

void ScrollView::OnRelease(const PointerEvent&) {
    OnCancel();
}

void ScrollView::OnCancel() {
    if (!dragging_) return;
    dragging_ = false;
    Invalidate();
}

void ScrollView::OnReset() {
    dragging_ = false;
    barShown_.Set(0);
    barWide_.Set(0);
    offset_.Set(offset_.Target());
}

bool ScrollView::OnWheel(const PointerEvent&, float notches) {
    if (!Scrolls()) return false;
    // A notch is a jump, so it is smoothed. A touchpad already sends the hand's own movement in small
    // steps: those are followed as they come.
    const bool notch = std::fabs(notches) >= 1;
    ScrollTo((notch ? offset_.Target() : shownOffset_) - notches * kNotch, notch);
    return true;
}

void ScrollView::OnFrame(double now) {
    const float offset = Offset();
    const bool moved = offset != shownOffset_;
    shownOffset_ = offset;
    if (moved) {
        Invalidate();
        if (Scene* scene = GetScene()) scene->HoverMayHaveChanged();
    } else {
        Invalidate({Bounds().w - kBarZone, 0, kBarZone, Bounds().h});
    }
    if (offset_.Moving(now) || barShown_.Moving(now) || barWide_.Moving(now)) RequestFrame();
}

// ---- List

void List::Sync(const std::vector<std::wstring>& keys, const std::function<std::unique_ptr<View>()>& make,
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
        Content().Remove(*rows_[i].row);
        rows_.erase(rows_.begin() + i);
    }
    for (size_t i = 0; i < keys.size(); ++i) {
        size_t at = i;
        while (at < rows_.size() && rows_[at].key != keys[i]) ++at;
        if (at == rows_.size()) {
            std::unique_ptr<View> row = make();
            rows_.insert(rows_.begin() + i, {keys[i], row.get()});
            Content().Insert(i, std::move(row));
        } else if (at != i) {
            std::rotate(rows_.begin() + i, rows_.begin() + at, rows_.begin() + at + 1);
            Content().MoveChild(at, i);
        }
        bind(*rows_[i].row, i);
    }
}

View* List::RowFor(const std::wstring& key) const {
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
    if (current_) {
        const Color accent = theme::Accent().bright;
        canvas.FillHorizontal(r, theme::kRadiusControl, accent.Alpha(0.16f), accent.Alpha(0.03f));
        const float h = std::min(20.0f, r.h - 12);
        canvas.Fill(canvas.Snap(Rect{0, (r.h - h) / 2, 3, h}), 1.5f, accent);
    }
    const Color light = down_ ? White(0.02f) : onClick ? White(0.065f) : theme::kRowHover;
    canvas.Fill(r, theme::kRadiusControl, light.Alpha(light.a * light_.At(Now())));
}

}  // namespace mixbar::ui
