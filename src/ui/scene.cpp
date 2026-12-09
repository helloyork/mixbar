#include "ui/scene.h"

#include <windows.h>

#include "ui/controls.h"
#include "ui/layout.h"

namespace mixbar::ui {

namespace {

constexpr float kPopupGap = 5;      // between a popup and what it belongs to
constexpr float kPopupMargin = 8;   // between a popup and the window's edge
constexpr float kSlack = 4;         // a hand that clicks moves this much without meaning it
constexpr double kDoubleClick = 0.5;
constexpr double kWheelHold = 0.4;
constexpr double kTipWait = 0.5, kTipNext = 0.06;  // until a tip comes up, and when another one was there already
constexpr float kTipWidth = 320;

double SystemClock() {
    static const double frequency = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return static_cast<double>(f.QuadPart);
    }();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart / frequency;
}

bool Near(Point a, Point b) { return std::fabs(a.x - b.x) <= kSlack && std::fabs(a.y - b.y) <= kSlack; }

}  // namespace

// ---- Layer

Layer::Layer(Scene& scene, uint64_t id) : scene_(scene), id_(id), root_(std::make_shared<View>()) {
    root_->Attach(this);
}

void Layer::ReplaceRoot(std::unique_ptr<View> root) {
    root_->Detach();
    KeepRemoved::Dispose(std::move(root_));
    root_ = std::move(root);
    root_->Attach(this);
    InvalidateAll();
    root_->InvalidateLayout();
}

void Layer::SetBounds(const Rect& bounds) {
    const float scale = scene_.Scale();
    Rect b = SnapToPixel(bounds, scale);
    // The same size at another place comes out a hair different, at 125 % for example, or a whole pixel when that
    // hair is the one that counts. A panel that is dragged would be drawn again for it.
    const auto same = [scale](float a, float b, float pixels) { return std::fabs(a - b) * scale < pixels; };
    const bool resized = !(same(bounds.w, bounds_.w, 0.05f) && same(bounds.h, bounds_.h, 0.05f)) &&
                         !(same(b.w, bounds_.w, 0.5f) && same(b.h, bounds_.h, 0.5f));
    if (!resized) b.w = bounds_.w, b.h = bounds_.h;
    const double now = scene_.Now();
    if (b == bounds_ && x_.Target() == b.x && y_.Target() == b.y && !x_.Moving(now) && !y_.Moving(now)) return;
    bounds_ = b;
    x_.Set(b.x);
    y_.Set(b.y);
    if (resized) {
        InvalidateAll();
        root_->InvalidateLayout();
    }
    scene_.HoverMayHaveChanged();
}

void Layer::SetOutset(float outset) {
    if (outset == outset_) return;
    outset_ = outset;
    InvalidateAll();
}

void Layer::MoveTo(Point at, float seconds, Curve curve) {
    const double now = scene_.Now();
    bounds_ = SnapToPixel(Rect{at.x, at.y, bounds_.w, bounds_.h}, scene_.Scale());
    x_.To(bounds_.x, now, seconds, curve);
    y_.To(bounds_.y, now, seconds, curve);
    scene_.HoverMayHaveChanged();
}

void Layer::FadeTo(float opacity, float seconds, Curve curve) {
    opacity_.To(opacity, scene_.Now(), seconds, curve);
    scene_.HoverMayHaveChanged();
}

void Layer::ScaleTo(float scale, float seconds, Curve curve) {
    scale_.To(scale, scene_.Now(), seconds, curve);
    scene_.Changed();
}

void Layer::SetScaleOrigin(Point at) {
    if (at == scaleOrigin_) return;
    scaleOrigin_ = at;
    ++scaleOriginRevision_;
    scene_.Changed();
}

void Layer::SetFill(Color color) {
    if (fill_ == color) return;
    fill_ = color;
    InvalidateAll();
}

void Layer::InvalidateAll() {
    dirty_.Clear();
    Invalidate(Rect{0, 0, bounds_.w, bounds_.h}.Outset(outset_));
}

void Layer::Invalidate(const Rect& area) {
    const Rect all = Rect{0, 0, bounds_.w, bounds_.h}.Outset(outset_);
    const Rect r = Intersect(area, all);
    if (r.Empty()) return;
    dirty_.Add(r);
    scene_.Changed();
}

// ---- Scene: what is in it

Scene::Scene() : clock(SystemClock) {}

Scene::~Scene() {
    onChanged = nullptr;
    // One last round of OnReset, for views that hold on to something outside.
    for (auto& layer : layers_) layer->root_->Detach();
}

Layer& Scene::AddLayer() {
    layers_.push_back(std::make_shared<Layer>(*this, nextLayer_++));
    Layer& layer = *layers_.back();
    if (popup_) BringToFront(*popup_);
    Changed();
    return layer;
}

void Scene::RemoveLayer(Layer& layer) {
    for (size_t i = 0; i < layers_.size(); ++i) {
        if (layers_[i].get() != &layer) continue;
        std::shared_ptr<Layer> gone = std::move(layers_[i]);
        layers_.erase(layers_.begin() + i);
        gone->root_->Detach();
        KeepRemoved::Dispose(gone);
        if (popup_ == &layer) {
            popup_ = nullptr;
            std::function<void()> closed;
            closed.swap(popupClosed_);
            Call(closed);
        }
        HoverMayHaveChanged();
        return;
    }
}

void Scene::BringToFront(Layer& layer) {
    for (size_t i = 0; i + 1 < layers_.size(); ++i) {
        if (layers_[i].get() != &layer) continue;
        std::rotate(layers_.begin() + i, layers_.begin() + i + 1, layers_.end());
        if (popup_ && popup_ != &layer) BringToFront(*popup_);  // a popup is in front of everything
        HoverMayHaveChanged();
        return;
    }
}

Scene::Timer Scene::After(double seconds, std::function<void()> fn) {
    const Timer id = nextTimer_++;
    timers_.push_back({id, Now() + seconds, std::move(fn)});
    Changed();
    return id;
}

void Scene::Cancel(Timer timer) {
    const size_t before = timers_.size();
    std::erase_if(timers_, [&](const Waiting& w) { return w.id == timer; });
    if (timers_.size() != before) Changed();
}

// ---- popups

Rect PlacePopup(Size popup, const Rect& anchor, Size window) {
    const float below = window.h - kPopupMargin - (anchor.Bottom() + kPopupGap);
    const float above = anchor.y - kPopupGap - kPopupMargin;
    Rect r{anchor.x, 0, std::min(popup.w, std::max(0.0f, window.w - 2 * kPopupMargin)), popup.h};
    if (popup.h <= below || below >= above) {
        r.h = std::min(popup.h, std::max(0.0f, below));
        r.y = anchor.Bottom() + kPopupGap;
    } else {
        r.h = std::min(popup.h, std::max(0.0f, above));
        r.y = anchor.y - kPopupGap - r.h;
    }
    r.x = std::max(kPopupMargin, std::min(r.x, window.w - kPopupMargin - r.w));
    return r;
}

Layer& Scene::OpenPopup(std::unique_ptr<View> content, const Rect& anchor, const Shadow& shadow,
                        std::function<void()> onClosed) {
    ClosePopup();
    Layer& layer = AddLayer();
    layer.ReplaceRoot(std::move(content));
    layer.SetOutset(shadow.Extent());
    const Rect r = PlacePopup(layer.Measure({kUnbounded, kUnbounded}), anchor, size_);
    layer.SetBounds(r);
    // Grows out of what it belongs to.
    layer.SetScaleOrigin({std::clamp(anchor.Center().x - r.x, 0.0f, r.w), r.y >= anchor.y ? 0 : r.h});
    layer.FadeTo(0, 0);
    layer.ScaleTo(0.96f, 0);
    layer.FadeTo(1, theme::Seconds(theme::kOpen));
    layer.ScaleTo(1, theme::Seconds(theme::kOpen));
    popup_ = &layer;
    popupClosed_ = std::move(onClosed);
    HoverMayHaveChanged();
    return layer;
}

void Scene::ClosePopup() {
    if (!popup_) return;
    Layer& layer = *popup_;
    popup_ = nullptr;
    const float seconds = theme::Seconds(theme::kClose);
    layer.FadeTo(0, seconds);
    After(seconds, [this, id = layer.Id()] {
        for (auto& l : layers_)
            if (l->Id() == id) return RemoveLayer(*l);
    });
    std::function<void()> closed;
    closed.swap(popupClosed_);
    Call(closed);
}

// ---- input

void Scene::Resize(Size size, float scale) {
    if (size == size_ && scale == scale_) return;
    KeepRemoved keep;
    ClosePopup();
    HideTip();
    size_ = size;
    if (scale != scale_) {
        scale_ = scale;
        for (auto& layer : layers_) {
            // Everything is rounded to other pixels now.
            layer->bounds_ = SnapToPixel(layer->bounds_, scale);
            layer->x_.Set(layer->bounds_.x);
            layer->y_.Set(layer->bounds_.y);
            layer->root_->InvalidateLayoutBelow();
            layer->InvalidateAll();
        }
    }
    Changed();
}

Layer* Scene::LayerAt(Point at) const {
    if (popup_) return popup_->bounds_.Contains(at) ? popup_ : nullptr;
    for (size_t i = layers_.size(); i-- > 0;) {
        Layer& l = *layers_[i];
        if (!l.fill_ && l.takesPointer_ && l.opacity_.Target() > 0 && l.Covers(at)) return &l;
    }
    return nullptr;
}

View* Scene::ViewAt(Point at) const {
    Layer* layer = LayerAt(at);
    return layer ? layer->root_->HitTest(at - layer->bounds_.Origin()) : nullptr;
}

PointerEvent Scene::EventFor(const View& view, Point at) const {
    return {at - view.ToWindow({0, 0}), at, std::max(1, clicks_)};
}

void Scene::Hover(View* view) {
    // A disabled view does not light up, but what it is in does.
    while (view && !view->Enabled()) view = view->parent_;
    std::vector<View*> now;
    for (View* v = view; v; v = v->parent_) now.push_back(v);
    if (now == hover_) return;
    const std::vector<View*> before = std::exchange(hover_, now);
    std::vector<View*> changed;
    for (View* v : before) {
        if (std::find(now.begin(), now.end(), v) != now.end()) continue;
        v->hovered_ = false;
        changed.push_back(v);
    }
    for (View* v : now) {
        if (v->hovered_) continue;
        v->hovered_ = true;
        changed.push_back(v);
    }
    for (View* v : changed)
        if (v->layer_) v->OnHoverChanged();  // an earlier one may have removed it
    AimTip();
}

// ---- tips

void Scene::AimTip() {
    View* over = nullptr;
    for (View* v : hover_) {
        if (v->tip_.empty()) continue;
        over = v;
        break;
    }
    if (over == tipped_ && (over || !tip_)) return;
    // From one thing to the next with a tip on show, the next one is wanted too.
    const double wait = tip_ ? kTipNext : kTipWait;
    HideTip();
    tipped_ = over;
    if (over) tipTimer_ = After(wait, [this] { ShowTip(); });
}

void Scene::ShowTip() {
    tipTimer_ = 0;
    if (!tipped_ || captured_ || popup_) return;
    const Rect at = tipped_->WindowBounds();
    Layer& layer = AddLayer();
    tip_ = layer.Id();
    layer.SetTakesPointer(false);
    layer.SetOutset(theme::kPopupShadow.Extent());
    auto& card = layer.SetRoot<Card>(theme::kBodyRaised, theme::kRadiusSmall, theme::kPopupShadow);
    card.SetPadding({9, 5, 9, 6});
    card.Add<Label>(tipped_->tip_, TextStyle::Caption).SetColor(theme::kText);
    const Size size = layer.Measure({std::min(kTipWidth, size_.w - 2 * kPopupMargin), kUnbounded});
    const float below = at.Bottom() + kPopupGap;
    const float y = below + size.h <= size_.h - kPopupMargin ? below : at.y - kPopupGap - size.h;
    const float x = std::clamp(at.Center().x - size.w / 2, kPopupMargin, std::max(kPopupMargin, size_.w - kPopupMargin - size.w));
    layer.SetBounds({x, y, std::ceil(size.w), size.h});
    layer.FadeTo(0, 0);
    layer.FadeTo(1, theme::Seconds(theme::kClose));
}

void Scene::HideTip() {
    Cancel(std::exchange(tipTimer_, 0));
    const uint64_t id = std::exchange(tip_, 0);
    if (!id) return;
    for (const auto& layer : layers_)
        if (layer->Id() == id) return RemoveLayer(*layer);
}

void Scene::TipChanged(View& view) {
    if (&view == tipped_ && tip_ && !view.tip_.empty()) {
        KeepRemoved keep;
        HideTip();
        ShowTip();
    }
    AimTip();
}

// ---- input, again

void Scene::RefreshHover() {
    hoverStale_ = false;
    if (captured_) return;  // what is being dragged stays lit, and nothing it passes over does
    Hover(pointerIn_ ? ViewAt(pointer_) : nullptr);
    AimTip();
}

void Scene::PointerMove(Point at) {
    KeepRemoved keep;
    const bool moved = !pointerIn_ || !(at == pointer_);
    pointer_ = at;
    pointerIn_ = true;
    Layout();
    if (captured_) {
        // A view that moves with the pointer gets a move although the pointer rests on it: not a drag.
        if (moved) captured_->OnDrag(EventFor(*captured_, at));
    } else {
        Hover(ViewAt(at));
        if (!moved) return;
        const std::vector<View*> path = hover_;
        for (View* v : path)
            if (v->layer_) v->OnMove(EventFor(*v, at));
    }
}

void Scene::PointerDown(Point at) {
    KeepRemoved keep;
    PointerMove(at);
    HideTip();
    const double now = Now();
    clicks_ = pressedTime_ >= 0 && now - pressedTime_ <= kDoubleClick && Near(at, pressedAt_) ? clicks_ + 1 : 1;
    pressedTime_ = now;
    pressedAt_ = at;
    dropping_ = away_ = false;
    wheel_ = nullptr;
    if (captured_) return;  // a second press without a release in between: the first one goes on
    if (popup_ && !popup_->bounds_.Contains(at)) {
        ClosePopup();
        return;
    }
    if (!popup_) {
        Layer* layer = LayerAt(at);
        away_ = !layer;
        Call(onPress, layer);
        Layout();
    }
    View* view = ViewAt(at);
    if (!view || !view->Enabled()) return;
    captured_ = view;
    view->pressed_ = true;
    view->OnPress(EventFor(*view, at));
}

void Scene::PointerUp(Point at) {
    KeepRemoved keep;
    PointerMove(at);
    if (View* view = std::exchange(captured_, nullptr)) {
        view->pressed_ = false;
        view->OnRelease(EventFor(*view, at));
    } else if (std::exchange(dropping_, false) && !Near(at, pressedAt_)) {
        if (View* under = ViewAt(at); under && under->Enabled()) under->OnDrop(EventFor(*under, at));
    }
    if (std::exchange(away_, false) && !LayerAt(at)) Call(onClickAway);
    hoverStale_ = true;
    Layout();
}

void Scene::PointerWheel(Point at, float notches, bool sideways) {
    KeepRemoved keep;
    PointerMove(at);
    HideTip();
    if (captured_ || notches == 0) return;
    const double now = Now();
    View* first = ViewAt(at);
    if (wheel_ && now - wheelTime_ <= kWheelHold && Near(at, wheelAt_)) first = wheel_;
    wheel_ = nullptr;
    for (View* v = first; v; v = v->parent_) {
        PointerEvent e = EventFor(*v, at);
        e.sideways = sideways;
        if (!v->Enabled() || !v->OnWheel(e, notches)) continue;
        if (v->layer_) wheel_ = v;
        wheelTime_ = now;
        wheelAt_ = at;
        break;
    }
}

void Scene::PointerLeave() {
    KeepRemoved keep;
    pointerIn_ = false;
    wheel_ = nullptr;
    if (!captured_) Hover(nullptr);
}

void Scene::PointerLost() {
    KeepRemoved keep;
    dropping_ = away_ = false;
    if (View* view = std::exchange(captured_, nullptr)) {
        view->pressed_ = false;
        view->OnCancel();
        hoverStale_ = true;
        Layout();
    }
}

void Scene::ReleasePointer(View& view) {
    if (captured_ != &view) return;
    captured_ = nullptr;
    view.pressed_ = false;
    dropping_ = true;
    HoverMayHaveChanged();
}

Cursor Scene::CurrentCursor() const {
    const View* v = captured_ ? captured_ : HoveredView();
    return v ? v->CursorAt(pointer_ - v->ToWindow({0, 0})) : Cursor::Arrow;
}

void Scene::LetGo(View& view) {
    view.pressed_ = false;
    if (captured_ == &view) captured_ = nullptr;
    if (wheel_ == &view) wheel_ = nullptr;
    hoverStale_ = true;
}

void Scene::Forget(View& view) {
    LetGo(view);
    if (tipped_ == &view) {
        // The tip itself goes with the next layout: somebody may be going through the layers.
        tipped_ = nullptr;
        Cancel(std::exchange(tipTimer_, 0));
        hoverStale_ = true;
    }
    std::erase(hover_, &view);
    std::erase(frames_, &view);
    std::replace(framesRunning_.begin(), framesRunning_.end(), &view, static_cast<View*>(nullptr));
}

// ---- layout, frames and timers

void Scene::Layout() {
    KeepRemoved keep;
    bool any = hoverStale_;
    for (size_t i = 0; i < layers_.size(); ++i) {
        Layer& l = *layers_[i];
        if (!l.root_->layoutDirty_) continue;
        l.root_->Arrange({0, 0, l.bounds_.w, l.bounds_.h});
        any = true;
    }
    if (any) RefreshHover();
}

void Scene::RequestFrame(View& view) {
    if (view.framePending_) return;
    view.framePending_ = true;
    frames_.push_back(&view);
    Changed();
}

void Scene::Frame() {
    KeepRemoved keep;
    const double now = Now();
    framesRunning_.swap(frames_);
    for (View* v : framesRunning_)
        if (v) v->framePending_ = false;
    for (size_t i = 0; i < framesRunning_.size(); ++i)
        if (View* v = framesRunning_[i]) v->OnFrame(now);  // null once removed by one before it
    framesRunning_.clear();
}

double Scene::NextTimer() const {
    if (timers_.empty()) return -1;
    double first = timers_.front().at;
    for (const Waiting& w : timers_) first = std::min(first, w.at);
    return std::max(0.0, first - Now());
}

void Scene::RunTimers() {
    KeepRemoved keep;
    const double now = Now();
    // Only those waiting now: one that sets itself again takes its turn next time.
    const Timer end = nextTimer_;
    for (;;) {
        auto due = timers_.end();
        for (auto it = timers_.begin(); it != timers_.end(); ++it)
            if (it->id < end && it->at <= now && (due == timers_.end() || it->at < due->at)) due = it;
        if (due == timers_.end()) return;
        const std::function<void()> fn = std::move(due->fn);
        timers_.erase(due);
        fn();
    }
}

}  // namespace mixbar::ui
