#include "ui/layout.h"

#include "ui/canvas.h"
#include "ui/controls.h"

namespace mixbar::ui {

void Stack::SetGap(float gap) {
    if (gap == gap_) return;
    gap_ = gap;
    InvalidateLayout();
}

void Stack::SetPadding(const Insets& padding) {
    if (padding == padding_) return;
    padding_ = padding;
    InvalidateLayout();
}

Size Stack::OnMeasure(Size available) {
    const bool across = direction_ == Direction::Across;
    const Size inner{std::max(0.0f, available.w - padding_.Horizontal()), std::max(0.0f, available.h - padding_.Vertical())};
    float left = across ? inner.w : inner.h, along = 0, side = 0;
    int shown = 0;
    for (auto& c : Children()) shown += c->Visible();
    if (shown) left -= gap_ * (shown - 1), along = gap_ * (shown - 1);
    // Those that grow come last: they get by with what the others leave.
    for (const bool growing : {false, true}) {
        for (auto& c : Children()) {
            if (!c->Visible() || (c->Grow() > 0) != growing) continue;
            const Insets& m = c->Margin();
            const Size room = across ? Size{std::max(0.0f, left - m.Horizontal()), std::max(0.0f, inner.h - m.Vertical())}
                                     : Size{std::max(0.0f, inner.w - m.Horizontal()), std::max(0.0f, left - m.Vertical())};
            const Size s = c->Measure(room);
            const float taken = across ? s.w + m.Horizontal() : s.h + m.Vertical();
            left -= taken;
            along += taken;
            side = std::max(side, across ? s.h + m.Vertical() : s.w + m.Horizontal());
        }
    }
    return across ? Size{along + padding_.Horizontal(), side + padding_.Vertical()}
                  : Size{side + padding_.Horizontal(), along + padding_.Vertical()};
}

void Stack::OnLayout() {
    const bool across = direction_ == Direction::Across;
    const Rect inner = LocalBounds().Inset(padding_);
    float left = across ? inner.w : inner.h, shares = 0;
    int shown = 0;
    for (auto& c : Children()) {
        if (!c->Visible()) continue;
        ++shown;
        shares += c->Grow();
        left -= across ? c->Margin().Horizontal() : c->Margin().Vertical();
    }
    if (shown) left -= gap_ * (shown - 1);

    // First what each needs, in order, as long as there is room; what is left goes to those that grow.
    const auto sideRoomFor = [&](const View& c) {
        return std::max(0.0f, across ? inner.h - c.Margin().Vertical() : inner.w - c.Margin().Horizontal());
    };
    std::vector<Size> wanted(Children().size());
    for (size_t i = 0; i < Children().size(); ++i) {
        View& c = *Children()[i];
        if (!c.Visible() || c.Grow() > 0) continue;
        const float room = std::max(0.0f, left);
        wanted[i] = c.Measure(across ? Size{room, sideRoomFor(c)} : Size{sideRoomFor(c), room});
        float& length = across ? wanted[i].w : wanted[i].h;
        length = std::min(length, room);
        left -= length;
    }
    left = std::max(0.0f, left);

    float at = across ? inner.x : inner.y;
    for (size_t i = 0; i < Children().size(); ++i) {
        View& c = *Children()[i];
        if (!c.Visible()) continue;
        const Insets& m = c.Margin();
        const float sideRoom = sideRoomFor(c);
        float length = across ? wanted[i].w : wanted[i].h;
        if (c.Grow() > 0) {
            length = left * c.Grow() / shares;
            wanted[i] = c.Measure(across ? Size{length, sideRoom} : Size{sideRoom, length});
        }
        Align align = c.GetAlign();
        if (align == Align::Auto) align = across ? Align::Center : Align::Stretch;
        float side = std::min(across ? wanted[i].h : wanted[i].w, sideRoom);
        if (align == Align::Stretch) side = across ? c.StretchedHeight(sideRoom) : c.StretchedWidth(sideRoom);
        float sideAt = across ? inner.y + m.top : inner.x + m.left;
        if (align == Align::Center) sideAt += (sideRoom - side) / 2;
        if (align == Align::End) sideAt += sideRoom - side;
        at += across ? m.left : m.top;
        c.Arrange(across ? Rect{at, sideAt, length, side} : Rect{sideAt, at, side, length});
        at += length + (across ? m.right : m.bottom) + gap_;
    }
}

Size Divider::OnMeasure(Size) {
    return {0, std::max(1.0f, std::floor(Scale())) / Scale()};
}

void Divider::Paint(Canvas& canvas) {
    canvas.Fill(LocalBounds(), 0, theme::kDivider);
}

Placeholder::Placeholder(std::wstring text) {
    text_ = &Add<Label>(std::move(text), TextStyle::Body);
    text_->SetColor(theme::kTextDim);
    text_->SetWrap(true);
    text_->SetTextAlign(TextAlign::Center);
}

void Placeholder::Set(std::wstring text) {
    text_->SetText(std::move(text));
}

const std::wstring& Placeholder::Text() const {
    return text_->Text();
}

Size Placeholder::OnMeasure(Size available) {
    return {available.w, text_->Measure({std::max(0.0f, available.w - 2 * theme::kPadding), kUnbounded}).h};
}

void Placeholder::OnLayout() {
    const Size size = GetSize();
    const float w = std::max(0.0f, size.w - 2 * theme::kPadding), h = text_->Measure({w, kUnbounded}).h;
    text_->Arrange({theme::kPadding, std::max(0.0f, std::floor((size.h - h) / 2)), w, h});
}

int Grid::Columns(float width) const {
    return std::max(1, static_cast<int>((width + gap_) / (least_ + gap_)));
}

Size Grid::OnMeasure(Size available) {
    int shown = 0;
    for (auto& c : Children()) shown += c->Visible();
    const int columns = Columns(available.w), lines = (shown + columns - 1) / columns;
    return {available.w, lines ? lines * (height_ + gap_) - gap_ : 0};
}

void Grid::OnLayout() {
    const int columns = Columns(Bounds().w);
    const float pitch = (Bounds().w + gap_) / columns;
    int i = 0;
    for (auto& c : Children()) {
        if (!c->Visible()) continue;
        // From edge to edge, each on a whole pixel: they share what rounding leaves.
        const float left = SnapToPixel(i % columns * pitch, Scale());
        const float right = SnapToPixel((i % columns + 1) * pitch - gap_, Scale());
        c->Arrange({left, i / columns * (height_ + gap_), right - left, height_});
        ++i;
    }
}

void Card::Paint(Canvas& canvas) {
    canvas.Body(LocalBounds(), radius_, fill_, shadow_);
}

}  // namespace mixbar::ui
