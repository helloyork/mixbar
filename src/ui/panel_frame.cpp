#include "ui/panel_frame.h"

#include <utility>

#include "core/tr.h"
#include "ui/grip.h"
#include "ui/scene.h"

namespace mixbar::ui {

namespace {

constexpr wchar_t kChevronUp = 0xE70E, kChevronDown = 0xE70D, kClose = 0xE8BB;

// The content ends above the panel's hairline. A list that goes on below would be painted over it.
constexpr float kBelowContent = 1;
constexpr float kButton = 28;

Rect Between(const Rect& a, const Rect& b, float t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.w + (b.w - a.w) * t, a.h + (b.h - a.h) * t};
}

}  // namespace

// Holds something that can be seen for a moment longer than it can be used.
class PanelFrame::Holder : public View {
public:
    void Hold(std::unique_ptr<View> content) {
        RemoveAll();
        retired_ = false;
        Insert(0, std::move(content));
    }
    void Retire() {
        retired_ = true;
        Reset();
    }
    void ForgetRetired() {
        if (retired_) RemoveAll();
    }

protected:
    View* HitTest(Point p) override { return retired_ ? nullptr : View::HitTest(p); }

private:
    bool retired_ = false;
};

// The content, cut off where the panel ends.
class PanelFrame::Body : public Holder {
public:
    Body() { SetClips(true); }

    // As high as this, whatever room there is; 0 to fill it.
    void SetHeld(float height) {
        if (height == height_) return;
        height_ = height;
        InvalidateLayout();
    }

protected:
    void OnLayout() override {
        const Rect all = LocalBounds();
        for (auto& c : Children()) c->Arrange({0, 0, all.w, height_ > 0 ? height_ : all.h});
    }

private:
    float height_ = 0;
};

// What is on the title bar: at the right, and in the middle of its height.
class PanelFrame::Bar : public Holder {
protected:
    void OnLayout() override {
        const Rect all = LocalBounds();
        for (auto& c : Children()) {
            const Size s = c->Measure({all.w, all.h});
            const float w = std::min(s.w, all.w), h = std::min(s.h, all.h);
            c->Arrange({all.w - w, (all.h - h) / 2, w, h});
        }
    }
};

// Nothing shines through: panels lie on each other, and what is written on the one below would show as dirt.
PanelFrame::PanelFrame(std::wstring title) : Card(theme::kBody, theme::kRadiusPanel, theme::kPanelShadow) {
    auto& line = Add<Row>(2.0f);
    line.SetPadding({16, 0, 6, 0});
    line.SetHeight(kTitleHeight);
    title_ = &line.Add<Label>(std::move(title), TextStyle::Strong);
    bar_ = &line.Add<Bar>();
    bar_->SetGrow(1);
    bar_->SetAlign(Align::Stretch);
    bar_->SetMargin({12, 0, 4, 0});
    // Every panel has these two, so they keep quiet.
    chevron_ = &line.Add<IconButton>(kChevronUp, 10.0f);
    chevron_->onClick = [this] { Call(onCollapse); };
    close_ = &line.Add<IconButton>(kClose, 10.0f);
    close_->onClick = [this] { Call(onClose); };
    close_->SetTip(Tr(Str::Close));
    for (IconButton* b : {chevron_, close_}) {
        b->SetSize(kButton, kButton);
        b->SetQuiet(true);
    }
    body_ = &Add<Body>();
    body_->SetGrow(1);
    body_->SetMargin({0, 0, 0, kBelowContent});
    SetCollapsed(false);
}

void PanelFrame::Retell(std::wstring title) {
    title_->SetText(std::move(title));
    close_->SetTip(Tr(Str::Close));
    SetCollapsed(collapsed_);
}

void PanelFrame::SetContent(std::unique_ptr<View> content) {
    body_->Hold(std::move(content));
}

void PanelFrame::SetBar(std::unique_ptr<View> bar) {
    bar_->Hold(std::move(bar));
}

void PanelFrame::RetireContent() {
    body_->Retire();
    bar_->Retire();
    if (Scene* scene = GetScene()) scene->HoverMayHaveChanged();
}

void PanelFrame::SetCollapsed(bool collapsed) {
    collapsed_ = collapsed;
    chevron_->SetGlyph(collapsed ? kChevronDown : kChevronUp);
    chevron_->SetTip(Tr(collapsed ? Str::Expand : Str::Collapse));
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
    body_->SetHeld(std::max(from_.h, to_.h) - kTitleHeight - kBelowContent);
    RequestFrame();
}

void PanelFrame::EndGlide() {
    if (!gliding_) return;
    GetLayer()->SetBounds(to_);
    Arrived();
}

void PanelFrame::Arrived() {
    gliding_ = false;
    body_->SetHeld(0);
    if (!collapsed_) return;
    body_->ForgetRetired();
    bar_->ForgetRetired();
}

void PanelFrame::OnFrame(double now) {
    if (!gliding_) return;
    if (!way_.Moving(now)) return EndGlide();
    GetLayer()->SetBounds(Between(from_, to_, way_.At(now)));
    RequestFrame();
}

// ---- moving by hand

unsigned PanelFrame::SidesAt(Point p) const {
    return collapsed_ ? ui::SidesAt(GetSize(), p, false) & (kLeft | kRight) : ui::SidesAt(GetSize(), p);
}

View* PanelFrame::HitTest(Point p) {
    return Visible() && SidesAt(p) ? this : Card::HitTest(p);
}

Cursor PanelFrame::CursorAt(Point p) const {
    return CursorFor(held_ ? sides_ : SidesAt(p), Cursor::Arrow);
}

void PanelFrame::OnAttached() {
    GetLayer()->SetOutset(GetShadow().Extent());
    GetLayer()->SetReach(kGripOutside);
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
