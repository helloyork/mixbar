#include "widgets/frame.h"

#include <utility>

#include "ui/canvas.h"
#include "ui/scene.h"
#include "ui/theme.h"

namespace mixbar::widgets {

namespace {

using namespace ui;

constexpr float kRadius = 10;   // of the background
constexpr float kPadding = 10;  // from its edge to the view
// The outline runs round the widget, so that it covers nothing of it.
constexpr float kOutline = 3;
constexpr float kHandle = 4;  // the radius of the dots at the corners of the one that is selected

}  // namespace

void WidgetBody::SetContent(std::unique_ptr<View> content) {
    RemoveAll();
    Insert(0, std::move(content));
}

void WidgetBody::SetBackground(bool background) {
    if (background == background_) return;
    background_ = background;
    InvalidateLayout();
    Invalidate();
}

void WidgetBody::SetOpacity(float opacity) {
    if (opacity == opacity_) return;
    opacity_ = opacity;
    Invalidate();
}

void WidgetBody::OnLayout() {
    const Rect room = background_ ? LocalBounds().Inset(std::min(kPadding, LocalBounds().h / 5)) : LocalBounds();
    for (auto& c : Children()) c->Arrange(room);
}

void WidgetBody::Paint(Canvas& canvas) {
    canvas.PushOpacity(opacity_);
    if (!background_) return;
    const float radius = std::min(kRadius, LocalBounds().h / 3);
    canvas.Fill(LocalBounds(), radius, theme::kBody);
    canvas.Border(LocalBounds(), radius, theme::kEdgeTop, theme::kEdgeBottom);
}

void WidgetBody::PaintOver(Canvas& canvas) {
    canvas.PopOpacity();
}

WidgetFrame::WidgetFrame() : body_(&Add<WidgetBody>()) {}

void WidgetFrame::SetSelected(bool selected) {
    if (selected == selected_) return;
    selected_ = selected;
    Invalidate();
}

void WidgetFrame::Retire() {
    onGrab = nullptr;
    onDrag = nullptr;
    onDrop = nullptr;
    retired_ = true;
    Reset();
}

void WidgetFrame::OnAttached() {
    GetLayer()->SetOutset(PaintOutset());
    GetLayer()->SetReach(kGripOutside);
}

View* WidgetFrame::HitTest(Point p) {
    // Nothing in a widget takes the pointer, whatever it is made of.
    return !retired_ && (SidesAt(GetSize(), p) || LocalBounds().Contains(p)) ? this : nullptr;
}

Cursor WidgetFrame::CursorAt(Point p) const {
    return CursorFor(held_ ? sides_ : SidesAt(GetSize(), p), Cursor::Move);
}

void WidgetFrame::OnPress(const PointerEvent& e) {
    held_ = true;
    sides_ = SidesAt(GetSize(), e.at);
    Call(onGrab, sides_, e.window);
}

void WidgetFrame::OnDrag(const PointerEvent& e) {
    if (held_) Call(onDrag, e.window);
}

void WidgetFrame::OnCancel() {
    if (std::exchange(held_, false)) Call(onDrop);
}

float WidgetFrame::PaintOutset() const {
    return kOutline + kHandle + 1;
}

void WidgetFrame::PaintOver(Canvas& canvas) {
    const Rect r = canvas.Snap(LocalBounds().Outset(kOutline));
    const float radius = kRadius + kOutline;
    if (!selected_) return canvas.Border(r, radius, White(Hovered() ? 0.6f : 0.22f));
    const Color accent = theme::Accent().bright;
    canvas.Border(r, radius, accent);
    canvas.Border(r.Inset(canvas.Hairline()), radius - canvas.Hairline(), accent.Alpha(0.45f));
    for (const Point at : {r.Origin(), Point{r.Right(), r.y}, Point{r.x, r.Bottom()}, Point{r.Right(), r.Bottom()}}) {
        // On the curve of the corner, not on the point that it cuts off.
        const float in = radius * 0.29f;
        const Point on{at.x + (at.x == r.x ? in : -in), at.y + (at.y == r.y ? in : -in)};
        canvas.Circle(on, kHandle, accent);
        canvas.Circle(on, kHandle - 1.5f, White(1));
    }
}

}  // namespace mixbar::widgets
