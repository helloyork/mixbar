#include "ui/panel_frame.h"

#include <utility>

#include "ui/scene.h"

namespace mixbar::ui {

namespace {

constexpr wchar_t kChevronUp = 0xE70E, kChevronDown = 0xE70D, kClose = 0xE8BB;

// Where an edge can be grabbed: so far outside the panel, and so far inside. Little inside, because there are
// lists and buttons; as much outside as leaves two panels side by side half of the gap each.
constexpr float kOutside = 6, kInside = 3;
// And this near to the end of an edge it is the corner.
constexpr float kCorner = 18;

// The content ends above the panel's hairline. A list that goes on below would be painted over it.
constexpr float kBelowContent = 1;

Rect Between(const Rect& a, const Rect& b, float t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.w + (b.w - a.w) * t, a.h + (b.h - a.h) * t};
}

}  // namespace

// Holds the content, and cuts it off where the panel ends.
class PanelFrame::Body : public View {
public:
    Body() { SetClips(true); }

    // As high as this, whatever room there is; 0 to fill it.
    void Hold(float height) {
        if (height == height_) return;
        height_ = height;
        InvalidateLayout();
    }
    void SetRetired(bool retired) {
        retired_ = retired;
        if (retired) Reset();
    }
    bool Retired() const { return retired_; }

protected:
    void OnLayout() override {
        const Rect all = LocalBounds();
        for (auto& c : Children()) c->Arrange({0, 0, all.w, height_ > 0 ? height_ : all.h});
    }
    View* HitTest(Point p) override { return retired_ ? nullptr : View::HitTest(p); }

private:
    float height_ = 0;
    bool retired_ = false;
};

// Nothing shines through: panels lie on each other, and what is written on the one below would show as dirt.
PanelFrame::PanelFrame(std::wstring title, wchar_t glyph) : Card(theme::kBody.Alpha(1), theme::kRadiusPanel, theme::kPanelShadow) {
    auto& bar = Add<Row>(10.0f);
    bar.SetPadding({16, 0, 8, 0});
    bar.SetHeight(kTitleHeight);
    bar.Add<Icon>(glyph, theme::kIcon, theme::Accent().bright);
    bar.Add<Label>(std::move(title), TextStyle::Title).SetGrow(1);
    chevron_ = &bar.Add<IconButton>(kChevronUp, 12.0f);
    chevron_->onClick = [this] { Call(onCollapse); };
    bar.Add<IconButton>(kClose, 10.0f).onClick = [this] { Call(onClose); };
    divider_ = &Add<Divider>();
    body_ = &Add<Body>();
    body_->SetGrow(1);
    body_->SetMargin({0, 0, 0, kBelowContent});
}

void PanelFrame::SetContent(std::unique_ptr<View> content) {
    body_->RemoveAll();
    body_->SetRetired(false);
    body_->Insert(0, std::move(content));
}

void PanelFrame::RetireContent() {
    body_->SetRetired(true);
    if (Scene* scene = GetScene()) scene->HoverMayHaveChanged();
}

void PanelFrame::SetCollapsed(bool collapsed) {
    collapsed_ = collapsed;
    chevron_->SetGlyph(collapsed ? kChevronDown : kChevronUp);
}

// ---- moving by itself

void PanelFrame::GlideTo(const Rect& bounds, float seconds) {
    Layer* layer = GetLayer();
    if (!layer) return;
    const double now = Now();
    // From where it can be seen, which is not its bounds while DWM is moving it.
    const Rect seen{layer->X().At(now), layer->Y().At(now), layer->Bounds().w, layer->Bounds().h};
    const Rect to = SnapToPixel(bounds, Scale());
    const bool resized = std::lround(to.w * Scale()) != std::lround(seen.w * Scale()) ||
                         std::lround(to.h * Scale()) != std::lround(seen.h * Scale());
    to_ = to;
    if (!resized || seconds <= 0) {
        if (resized) layer->SetBounds(to);
        else layer->MoveTo(to.Origin(), seconds);
        Arrived();
        return;
    }
    from_ = seen;
    way_.Set(0);
    way_.To(1, now, seconds);
    gliding_ = true;
    body_->Hold(std::max(from_.h, to_.h) - kTitleHeight - divider_->Measure({to.w, to.h}).h - kBelowContent);
    RequestFrame();
}

void PanelFrame::EndGlide() {
    if (!gliding_) return;
    GetLayer()->SetBounds(to_);
    Arrived();
}

void PanelFrame::Arrived() {
    gliding_ = false;
    body_->Hold(0);
    if (collapsed_ && body_->Retired()) body_->RemoveAll();
}

void PanelFrame::OnFrame(double now) {
    if (!gliding_) return;
    if (!way_.Moving(now)) return EndGlide();
    GetLayer()->SetBounds(Between(from_, to_, way_.At(now)));
    RequestFrame();
}

// ---- moving by hand

unsigned PanelFrame::SidesAt(Point p) const {
    const Rect all = LocalBounds();
    if (!all.Outset(kOutside).Contains(p) || all.Inset(kInside).Contains(p)) return 0;
    const bool left = p.x < kInside, right = p.x >= all.w - kInside, top = p.y < kInside, bottom = p.y >= all.h - kInside;
    unsigned sides = (left ? kLeft : 0u) | (right ? kRight : 0u) | (top ? kTop : 0u) | (bottom ? kBottom : 0u);
    if (collapsed_) return sides & (kLeft | kRight);
    if (!top && !bottom) sides |= p.y < kCorner ? kTop : p.y >= all.h - kCorner ? kBottom : 0u;
    if (!left && !right) sides |= p.x < kCorner ? kLeft : p.x >= all.w - kCorner ? kRight : 0u;
    return sides;
}

View* PanelFrame::HitTest(Point p) {
    return Visible() && SidesAt(p) ? this : Card::HitTest(p);
}

Cursor PanelFrame::CursorAt(Point p) const {
    switch (held_ ? sides_ : SidesAt(p)) {
    case kLeft:
    case kRight: return Cursor::SizeWE;
    case kTop:
    case kBottom: return Cursor::SizeNS;
    case kLeft | kTop:
    case kRight | kBottom: return Cursor::SizeNWSE;
    case kRight | kTop:
    case kLeft | kBottom: return Cursor::SizeNESW;
    default: return Cursor::Arrow;
    }
}

void PanelFrame::OnAttached() {
    GetLayer()->SetOutset(GetShadow().Extent());
    GetLayer()->SetReach(kOutside);
}

void PanelFrame::OnPress(const PointerEvent& e) {
    const unsigned sides = SidesAt(e.at);
    if (!sides && e.at.y >= kTitleHeight) return;  // between two controls
    if (!sides && e.clicks == 2) return Call(onCollapse);
    held_ = true;
    sides_ = sides;
    Call(onGrab, sides, e.window);
}

void PanelFrame::OnDrag(const PointerEvent& e) {
    if (held_) Call(onDrag, e.window);
}

void PanelFrame::OnRelease(const PointerEvent&) {
    OnCancel();
}

void PanelFrame::OnCancel() {
    if (std::exchange(held_, false)) Call(onDrop);
}

void PanelFrame::OnReset() {
    held_ = false;
    gliding_ = false;
}

}  // namespace mixbar::ui
