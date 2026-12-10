#include "ui/canvas.h"

namespace mixbar::ui {

namespace {

D2D1_RECT_F ToD2D(const Rect& r) { return {r.x, r.y, r.Right(), r.Bottom()}; }

}  // namespace

Canvas::Canvas(ID2D1DeviceContext* dc, Device& device, float scale, Point originPx)
    : dc_(dc), device_(device), scale_(scale), base_(originPx) {
    // The scale is in the transform, not in the context's DPI. Direct2D puts the baseline of text on whole
    // units of the context; those have to be pixels. Otherwise icons and titles are blurred by half a pixel
    // or not at all, depending on where in a shared texture DirectComposition has put the surface.
    dc_->SetDpi(96, 96);
    // ClearType needs to know what is behind the text, and behind these surfaces is the desktop.
    dc_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    dc_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    SetOrigin();
}

Canvas::~Canvas() {
    dc_->SetTransform(D2D1::Matrix3x2F::Identity());
}

void Canvas::SetOrigin() {
    // Views are on whole pixels. Rounding takes away what the arithmetic has added to that.
    const float x = std::round(base_.x + origins_.back().x * scale_), y = std::round(base_.y + origins_.back().y * scale_);
    dc_->SetTransform(D2D1::Matrix3x2F(scale_, 0, 0, scale_, x, y));
}

void Canvas::PushOrigin(Point at) {
    origins_.push_back(origins_.back() + at);
    SetOrigin();
}

void Canvas::PopOrigin() {
    origins_.pop_back();
    SetOrigin();
}

void Canvas::PushClip(const Rect& r) {
    dc_->PushAxisAlignedClip(ToD2D(Snap(r)), D2D1_ANTIALIAS_MODE_ALIASED);
}

void Canvas::PopClip() {
    dc_->PopAxisAlignedClip();
}

void Canvas::PushOpacity(float opacity) {
    opacity_.push_back(opacity_.back() * opacity);
}

void Canvas::PopOpacity() {
    opacity_.pop_back();
}

ID2D1SolidColorBrush* Canvas::Brush(Color c) {
    ID2D1SolidColorBrush* brush = device_.Brush(dc_);
    if (brush) {
        brush->SetColor({c.r, c.g, c.b, c.a});
        brush->SetOpacity(opacity_.back());
    }
    return brush;
}

ID2D1LinearGradientBrush* Canvas::Gradient(Color from, Color to, Point start, Point end) {
    ID2D1LinearGradientBrush* brush = device_.Gradient(dc_, from, to);
    if (brush) {
        brush->SetStartPoint({start.x, start.y});
        brush->SetEndPoint({end.x, end.y});
        brush->SetOpacity(opacity_.back());
    }
    return brush;
}

void Canvas::FillWith(const Rect& r, float radius, ID2D1Brush* brush) {
    if (!brush || r.Empty()) return;
    radius = std::min(radius, std::min(r.w, r.h) / 2);
    if (radius <= 0) dc_->FillRectangle(ToD2D(r), brush);
    else dc_->FillRoundedRectangle({ToD2D(r), radius, radius}, brush);
}

void Canvas::Fill(const Rect& r, float radius, Color c) {
    if (c.a > 0) FillWith(r, radius, Brush(c));
}

void Canvas::FillVertical(const Rect& r, float radius, Color top, Color bottom) {
    FillWith(r, radius, Gradient(top, bottom, {0, r.y}, {0, r.Bottom()}));
}

void Canvas::FillHorizontal(const Rect& r, float radius, Color left, Color right) {
    FillHorizontal(r, radius, left, right, r.x, r.Right());
}

void Canvas::FillHorizontal(const Rect& r, float radius, Color left, Color right, float from, float to) {
    FillWith(r, radius, Gradient(left, right, {from, 0}, {to, 0}));
}

void Canvas::Border(const Rect& r, float radius, Color c) {
    Border(r, radius, c, c);
}

void Canvas::Border(const Rect& r, float radius, Color top, Color bottom) {
    ID2D1Brush* brush = top == bottom ? static_cast<ID2D1Brush*>(Brush(top)) : Gradient(top, bottom, {0, r.y}, {0, r.Bottom()});
    const float line = Hairline();
    if (!brush || r.w <= line || r.h <= line) return;
    // Strokes are centred on their path: half a line in, all of it is inside and on whole pixels.
    const Rect path = r.Inset(line / 2);
    radius = std::clamp(radius - line / 2, 0.0f, std::min(path.w, path.h) / 2);
    dc_->DrawRoundedRectangle({ToD2D(path), radius, radius}, brush, line);
}

void Canvas::Circle(Point center, float radius, Color c) {
    if (c.a > 0) dc_->FillEllipse({{center.x, center.y}, radius, radius}, Brush(c));
}

void Canvas::Shadow(const Rect& r, float radius, const ui::Shadow& shadow) {
    if (r.Empty() || shadow.alpha <= 0) return;
    // In whole pixels from here on: corners one to one, sides stretched from a single row or column.
    const int w = static_cast<int>(std::lround(r.w * scale_)), h = static_cast<int>(std::lround(r.h * scale_));
    const int margin = static_cast<int>(std::ceil(2.6f * shadow.blur * scale_));
    const int corner = static_cast<int>(std::lround(radius * scale_));
    const int insideX = std::min(margin + corner, (w - 1) / 2), insideY = std::min(margin + corner, (h - 1) / 2);
    ID2D1Bitmap1* tile = device_.ShadowTile(dc_, corner, shadow.blur * scale_, margin, insideX, insideY);
    if (!tile) return;
    const float px = Pixel(), x = Snap(r.x) - margin * px, y = Snap(r.y + shadow.drop) - margin * px;
    const int nx = margin + insideX, ny = margin + insideY;
    const int midW = w - 2 * insideX, midH = h - 2 * insideY;
    const int srcX[] = {0, nx, nx + 1, 2 * nx + 1}, srcY[] = {0, ny, ny + 1, 2 * ny + 1};
    const int dstX[] = {0, nx, nx + midW, 2 * nx + midW}, dstY[] = {0, ny, ny + midH, 2 * ny + midH};
    // The middle too: the body lets a little through, and without it the tile's inner edges would show.
    for (int j = 0; j < 3; ++j) {
        for (int i = 0; i < 3; ++i) {
            const D2D1_RECT_F dst{x + dstX[i] * px, y + dstY[j] * px, x + dstX[i + 1] * px, y + dstY[j + 1] * px};
            const D2D1_RECT_F src{static_cast<float>(srcX[i]), static_cast<float>(srcY[j]),
                                  static_cast<float>(srcX[i + 1]), static_cast<float>(srcY[j + 1])};
            dc_->DrawBitmap(tile, dst, shadow.alpha * opacity_.back(), D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, src);
        }
    }
}

void Canvas::Body(const Rect& r, float radius, Color fill, const ui::Shadow& shadow) {
    Shadow(r, radius, shadow);
    Fill(r, radius, fill);
    Border(r, radius, theme::kEdge);
}

void Canvas::Text(TextBlock& text, Point at, float width, Color c) {
    if (IDWriteTextLayout* layout = text.Layout(width))
        dc_->DrawTextLayout({at.x, at.y}, layout, Brush(c), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}

void Canvas::GlyphInTheMiddle(wchar_t glyph, const Rect& box, float size, Color c) {
    Glyph(glyph, box.Offset(GlyphOffset(glyph, size)), size, c);
}

void Canvas::Glyph(wchar_t glyph, const Rect& box, float size, Color c) {
    IDWriteTextFormat* format = glyph ? GlyphFormat(size) : nullptr;
    if (!format) return;
    // On a whole pixel, or the strokes the font puts on pixel edges are smeared over two.
    const float x = Snap(box.x + (box.w - size) / 2), y = Snap(box.y + (box.h - size) / 2);
    dc_->DrawTextW(&glyph, 1, format, {x, y, x + size, y + size}, Brush(c));
}

void Canvas::IconText(const std::wstring& text, const Rect& box, float size, Color c) {
    const IconTextLook look = IconTextFor(text, size);
    if (!look.format) return;
    const Point pen = IconTextPen(box, look.advance, look.cap, scale_);
    // The format's line is as high as the type and has the baseline at its bottom.
    dc_->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), look.format,
                   {pen.x, pen.y - look.type, pen.x + look.advance + look.type, pen.y}, Brush(c));
}

void Canvas::Image(const std::shared_ptr<const Pixels>& pixels, const Rect& r, float opacity, float radius) {
    Image(device_.Bitmap(dc_, pixels), r, opacity, radius);
}

void Canvas::Image(ID2D1Bitmap1* bitmap, const Rect& r, float opacity, float radius) {
    if (!bitmap || opacity <= 0) return;
    const Rect to = Snap(r);
    const D2D1_SIZE_U size = bitmap->GetPixelSize();
    const float width = static_cast<float>(size.width), height = static_cast<float>(size.height);
    const bool exact = std::round(to.w * scale_) == width && std::round(to.h * scale_) == height;
    const auto mode = exact ? D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR : D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC;
    if (radius <= 0) {
        dc_->DrawBitmap(bitmap, ToD2D(to), opacity * opacity_.back(), mode);
        return;
    }
    ComPtr<ID2D1BitmapBrush1> brush;
    const auto place = D2D1::Matrix3x2F::Scale(to.w / width, to.h / height) *
                       D2D1::Matrix3x2F::Translation(to.x, to.y);
    if (SUCCEEDED(dc_->CreateBitmapBrush(
            bitmap, D2D1::BitmapBrushProperties1(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, mode),
            D2D1::BrushProperties(opacity * opacity_.back(), place), &brush)))
        FillWith(to, radius, brush.Get());
}

}  // namespace mixbar::ui
