// What views draw with: rounded shapes, hairlines, text, icons and pictures, in the view's own
// coordinates and in DIPs. The window and the PNG previews give views the same Canvas, so what a
// preview shows is what the screen shows.
//
// Layout has put every view on whole pixels, so a rectangle that uses the view's own edges is sharp.
// For positions computed inside a view (the end of a slider's fill), use Snap.
#pragma once

#include <d2d1_1.h>

#include <memory>
#include <vector>

#include "ui/device.h"
#include "ui/geometry.h"
#include "ui/text.h"
#include "ui/theme.h"

namespace mixbar::ui {

class Canvas {
public:
    // `originPx` is where (0, 0) goes on the target, in whole pixels.
    Canvas(ID2D1DeviceContext* dc, Device& device, float scale, Point originPx);
    ~Canvas();
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    float Scale() const { return scale_; }
    float Pixel() const { return 1 / scale_; }  // one pixel, in DIPs
    float Snap(float v) const { return SnapToPixel(v, scale_); }
    Rect Snap(const Rect& r) const { return SnapToPixel(r, scale_); }
    // The thinnest line that still has the same weight at every scale: one pixel up to 199%, then two.
    float Hairline() const { return std::max(1.0f, std::floor(scale_)) / scale_; }

    void Fill(const Rect& r, float radius, Color c);
    void FillVertical(const Rect& r, float radius, Color top, Color bottom);
    void FillHorizontal(const Rect& r, float radius, Color left, Color right);
    // The part of a gradient running from x = `from` to `to` that lies in r: a slider's fill keeps its
    // colours where they are while its end moves.
    void FillHorizontal(const Rect& r, float radius, Color left, Color right, float from, float to);
    // A hairline just inside the rectangle.
    void Border(const Rect& r, float radius, Color c);
    void Border(const Rect& r, float radius, Color top, Color bottom);
    void Circle(Point center, float radius, Color c);
    void Shadow(const Rect& r, float radius, const ui::Shadow& shadow);
    // The body of a panel, a popup or a card: shadow, fill, a hairline.
    void Body(const Rect& r, float radius, Color fill, const ui::Shadow& shadow);

    // Text in a box of this width, from its top left.
    void Text(TextBlock& text, Point at, float width, Color c);
    // An icon centred in the box. `size` is a whole number of DIPs: the fonts are drawn for 16, 20, 24 ...
    void Glyph(wchar_t glyph, const Rect& box, float size, Color c);
    // The same, with what is drawn in the middle instead of its square. The speakers keep to the left of
    // theirs so that they stay put while the waves come and go; alone in a circle that looks like a mistake.
    void GlyphInTheMiddle(wchar_t glyph, const Rect& box, float size, Color c);
    // A letter or two in place of a glyph of `size` (see IconTextFor), centred in the box as that glyph would be.
    void IconText(const std::wstring& text, const Rect& box, float size, Color c);
    void Image(const std::shared_ptr<const Pixels>& pixels, const Rect& r, float opacity = 1, float radius = 0);
    // One that the view keeps itself, because it is another each time (a waveform). Made with D2D(), for its device.
    void Image(ID2D1Bitmap1* bitmap, const Rect& r, float opacity = 1, float radius = 0);

    // For anything else (a waveform is one path): Direct2D itself, with the transform and the clip set so that
    // the view's coordinates work. Leave those as you found them, and no BeginDraw or EndDraw.
    ID2D1DeviceContext* D2D() const { return dc_; }
    // The canvas's one solid brush, with this colour until the next call to anything here.
    ID2D1SolidColorBrush* Brush(Color c);

    // ---- For whoever walks the tree.

    void PushOrigin(Point at);  // relative to the current one
    void PopOrigin();
    void PushClip(const Rect& r);
    void PopClip();
    void PushOpacity(float opacity);  // multiplies the alpha of every colour; overlaps show through
    void PopOpacity();

private:
    void SetOrigin();
    void FillWith(const Rect& r, float radius, ID2D1Brush* brush);
    ID2D1LinearGradientBrush* Gradient(Color from, Color to, Point start, Point end);

    ID2D1DeviceContext* dc_;
    Device& device_;
    const float scale_;
    const Point base_;
    std::vector<Point> origins_{{0, 0}};
    std::vector<float> opacity_{1};
};

}  // namespace mixbar::ui
