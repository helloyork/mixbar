#include "ui/view.h"

#include "ui/canvas.h"
#include "ui/scene.h"
#include "ui/theme.h"

namespace mixbar::ui {

// ---- keeping what was removed

namespace {

int g_keeping = 0;
std::vector<std::shared_ptr<void>> g_removed;

}  // namespace

KeepRemoved::KeepRemoved() {
    ++g_keeping;
}

KeepRemoved::~KeepRemoved() {
    if (g_keeping == 1) {
        // Still counted as keeping: a destructor that removes more adds to the list being emptied.
        while (!g_removed.empty()) {
            std::vector<std::shared_ptr<void>> now;
            now.swap(g_removed);
        }
    }
    --g_keeping;
}

void KeepRemoved::Dispose(std::shared_ptr<void> object) {
    if (g_keeping) g_removed.push_back(std::move(object));
}

// ---- the tree

View::~View() = default;

void View::Insert(size_t index, std::unique_ptr<View> child) {
    if (!child) return;
    View& c = *child;
    c.parent_ = this;
    children_.insert(children_.begin() + std::min(index, children_.size()), std::move(child));
    if (layer_) c.Attach(layer_);
    InvalidateLayout();
}

void View::Remove(View& child) {
    for (size_t i = 0; i < children_.size(); ++i) {
        if (children_[i].get() != &child) continue;
        child.Invalidate();
        std::shared_ptr<View> gone = std::move(children_[i]);
        children_.erase(children_.begin() + i);
        if (layer_) gone->Detach();
        gone->parent_ = nullptr;
        KeepRemoved::Dispose(std::move(gone));
        InvalidateLayout();
        return;
    }
}

void View::RemoveAll() {
    while (!children_.empty()) Remove(*children_.back());
}

void View::MoveChild(size_t from, size_t to) {
    if (from == to || from >= children_.size() || to >= children_.size()) return;
    const auto first = children_.begin();
    if (from < to) std::rotate(first + from, first + from + 1, first + to + 1);
    else std::rotate(first + to, first + from, first + from + 1);
    children_[to]->Invalidate();
    InvalidateLayout();
}

bool View::IsWithin(const View* ancestor) const {
    for (const View* v = this; v; v = v->parent_)
        if (v == ancestor) return true;
    return false;
}

void View::Attach(Layer* layer) {
    layer_ = layer;
    measured_ = false;
    layoutDirty_ = true;
    OnAttached();
    for (auto& c : children_) c->Attach(layer);
}

void View::Detach() {
    for (auto& c : children_) c->Detach();
    if (!layer_) return;
    OnReset();
    layer_->GetScene().Forget(*this);
    layer_ = nullptr;
    hovered_ = pressed_ = framePending_ = false;
}

void View::Reset() {
    for (auto& c : children_) c->Reset();
    if (!layer_) return;
    OnReset();
    layer_->GetScene().LetGo(*this);
}

void View::SetTip(std::wstring tip) {
    if (tip == tip_) return;
    tip_ = std::move(tip);
    if (Scene* scene = GetScene()) scene->TipChanged(*this);
}

Scene* View::GetScene() const {
    return layer_ ? &layer_->GetScene() : nullptr;
}

float View::Scale() const {
    return layer_ ? layer_->GetScene().Scale() : 1.0f;
}

double View::Now() const {
    return layer_ ? layer_->GetScene().Now() : 0;
}

void View::RequestFrame() {
    if (layer_) layer_->GetScene().RequestFrame(*this);
}

void View::Animate(Transition& value, float to, float seconds, Curve curve) {
    const double now = Now();
    value.To(to, now, theme::Seconds(seconds), curve);
    Invalidate();
    if (value.Moving(now)) RequestFrame();
}

// ---- layout

void View::SetWidth(float w) {
    if (w == width_) return;
    width_ = w;
    InvalidateLayout();
}

void View::SetHeight(float h) {
    if (h == height_) return;
    height_ = h;
    InvalidateLayout();
}

void View::SetSize(float w, float h) {
    SetWidth(w);
    SetHeight(h);
}

void View::SetMinWidth(float w) {
    if (w == minWidth_) return;
    minWidth_ = w;
    InvalidateLayout();
}

void View::SetMaxWidth(float w) {
    if (w == maxWidth_) return;
    maxWidth_ = w;
    InvalidateLayout();
}

void View::SetMaxHeight(float h) {
    if (h == maxHeight_) return;
    maxHeight_ = h;
    InvalidateLayout();
}

void View::SetGrow(float share) {
    if (share == grow_) return;
    grow_ = share;
    InvalidateLayout();
}

void View::SetAlign(Align align) {
    if (align == align_) return;
    align_ = align;
    InvalidateLayout();
}

void View::SetMargin(const Insets& margin) {
    if (margin == margin_) return;
    margin_ = margin;
    InvalidateLayout();
}

void View::SetVisible(bool visible) {
    if (visible == visible_) return;
    if (!visible) Invalidate();
    visible_ = visible;
    if (!visible) Reset();
    else Invalidate();
    InvalidateLayout();
}

void View::InvalidateLayout() {
    for (View* v = this; v; v = v->parent_) {
        v->measured_ = false;
        v->layoutDirty_ = true;
    }
    if (layer_) layer_->GetScene().Changed();
}

void View::InvalidateLayoutBelow() {
    measured_ = false;
    layoutDirty_ = true;
    for (auto& c : children_) c->InvalidateLayoutBelow();
}

Size View::Measure(Size available) {
    if (!visible_) return {};
    if (measured_ && available == measuredFor_) return desired_;
    measuredFor_ = available;
    const float max = std::max(minWidth_, maxWidth_);
    Size room = available;
    room.w = width_ >= 0 ? width_ : std::clamp(room.w, 0.0f, max);
    room.h = height_ >= 0 ? height_ : std::clamp(room.h, 0.0f, maxHeight_);
    Size s = OnMeasure(room);
    if (width_ >= 0) s.w = width_;
    if (height_ >= 0) s.h = height_;
    s.w = std::clamp(s.w, minWidth_, max);
    s.h = std::min(s.h, maxHeight_);
    desired_ = s;
    measured_ = true;
    return s;
}

float View::StretchedWidth(float room) const {
    return width_ >= 0 ? width_ : std::clamp(room, minWidth_, std::max(minWidth_, maxWidth_));
}

void View::Arrange(const Rect& bounds) {
    const Rect b = SnapToPixel(bounds, Scale());
    if (b == bounds_ && !layoutDirty_) return;
    if (b != bounds_) {
        const bool resized = b.w != bounds_.w || b.h != bounds_.h;
        Invalidate();
        bounds_ = b;
        Invalidate();
        // What is inside goes with it; only another size can change how it is arranged.
        if (!resized && !layoutDirty_) return;
    }
    OnLayout();
    layoutDirty_ = false;
}

Size View::OnMeasure(Size available) {
    Size s;
    for (auto& c : children_) {
        if (!c->visible_) continue;
        const Insets& m = c->margin_;
        const Size d = c->Measure({available.w - m.Horizontal(), available.h - m.Vertical()});
        s.w = std::max(s.w, d.w + m.Horizontal());
        s.h = std::max(s.h, d.h + m.Vertical());
    }
    return s;
}

void View::OnLayout() {
    for (auto& c : children_)
        if (c->visible_) c->Arrange(LocalBounds().Inset(c->margin_));
}

// ---- where it is

Point View::ToWindow(Point p) const {
    for (const View* v = this; v; v = v->parent_) {
        p = p + v->bounds_.Origin();
        if (v->parent_) p = p + v->parent_->ContentOffset();
    }
    return layer_ ? p + layer_->Bounds().Origin() : p;
}

Rect View::WindowBounds() const {
    const Point o = ToWindow({0, 0});
    return {o.x, o.y, bounds_.w, bounds_.h};
}

Rect View::ToLayer(Rect r) const {
    for (const View* v = this; v; v = v->parent_) {
        if (!v->visible_) return {};
        if (v->clips_) r = Intersect(r, v->LocalBounds());
        r = r.Offset(v->bounds_.Origin());
        if (v->parent_) r = r.Offset(v->parent_->ContentOffset());
    }
    return r;
}

// ---- drawing

void View::Invalidate() {
    if (!layer_) return;
    // A clipping view's own outset is clipped with the rest, so it cannot have one.
    Invalidate(LocalBounds().Outset(clips_ ? 0 : PaintOutset()));
}

void View::Invalidate(const Rect& area) {
    if (layer_) layer_->Invalidate(ToLayer(area));
}

void View::PaintTree(Canvas& canvas, Rect clip) {
    if (!visible_) return;
    const bool shows = !Intersect(LocalBounds().Outset(PaintOutset()), clip).Empty();
    const bool dim = !enabled_ && (!parent_ || parent_->Enabled());  // once, not once for each level
    if (dim) canvas.PushOpacity(theme::kDisabled);
    if (clips_) {
        clip = Intersect(clip, LocalBounds());
        if (!clip.Empty()) canvas.PushClip(clip);
    }
    if (!clips_ || !clip.Empty()) {
        if (shows) Paint(canvas);
        for (auto& c : children_) {
            const Point at = ContentOffset() + c->bounds_.Origin();
            canvas.PushOrigin(at);
            c->PaintTree(canvas, clip.Offset({-at.x, -at.y}));
            canvas.PopOrigin();
        }
        if (shows) PaintOver(canvas);
        if (clips_) canvas.PopClip();
    }
    if (dim) canvas.PopOpacity();
}

// ---- state

void View::SetEnabled(bool enabled) {
    if (enabled == enabled_) return;
    enabled_ = enabled;
    if (!enabled) Reset();
    if (layer_) layer_->GetScene().HoverMayHaveChanged();
    Invalidate();
}

bool View::Enabled() const {
    for (const View* v = this; v; v = v->parent_)
        if (!v->enabled_) return false;
    return true;
}

View* View::HitTest(Point p) {
    if (!visible_) return nullptr;
    const bool inside = LocalBounds().Contains(p);
    if (clips_ && !inside) return nullptr;
    const Point q = p - ContentOffset();
    for (size_t i = children_.size(); i-- > 0;)
        if (View* hit = children_[i]->HitTest(q - children_[i]->bounds_.Origin())) return hit;
    return inside && TakesPointer() ? this : nullptr;
}

}  // namespace mixbar::ui
