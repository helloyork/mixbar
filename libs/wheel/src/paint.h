// Draws the wheel. The same code paints the live window (a DirectComposition surface) and the PNG
// preview (a WIC bitmap), so what the preview shows is what the screen shows.
#pragma once

#include <d2d1_1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <vector>

#include "wheel/wheel.h"

namespace wheel {

using Microsoft::WRL::ComPtr;

struct PaintState {
    const std::vector<Item>* items = nullptr;
    const Center* center = nullptr;
    int selected = -1;
    D2D1_COLOR_F accent{};
};

class Painter {
public:
    // Sizes in DIPs.
    static constexpr float kOuter = 150.0f;   // the ring's outer radius
    static constexpr float kInner = 58.0f;    // the ring's inner radius; the centre disc sits inside
    static constexpr float kShadow = 22.0f;   // soft shadow beyond the ring
    static constexpr float kExtent = kOuter + kShadow;  // half the size of what gets drawn

    bool Init(ID2D1Factory1* factory, IDWriteFactory* dwrite);

    // Paints centred on `c` (in DIPs) onto a target that has been cleared.
    void Paint(ID2D1RenderTarget* rt, D2D1_POINT_2F c, const PaintState& s) const;

    // The direction indicator: a short bright arc on the rim of the centre disc, pointing straight
    // up from `c`. The live window turns it with a composition transform, so following the mouse
    // never redraws anything. Everything it draws lies within kPointerExtent of `c`.
    static constexpr float kPointerExtent = kInner;
    void PaintPointer(ID2D1RenderTarget* rt, D2D1_POINT_2F c, D2D1_COLOR_F accent) const;

private:
    // Text that stands in for a glyph (Item::iconText). Its line is as high as its type, with the baseline at the
    // bottom, so that where its capitals are is known; `cap` is how high they are, in DIPs.
    struct IconText {
        ComPtr<IDWriteTextFormat> format;
        float type = 0, cap = 0;
    };
    static IconText MakeIconText(IDWriteFactory* dwrite, float glyphSize);
    // Draws it with the middle of its capitals on `middle`.
    void PaintIconText(ID2D1RenderTarget* rt, const std::wstring& text, const IconText& how, D2D1_POINT_2F middle,
                       ID2D1Brush* brush) const;

    ComPtr<ID2D1PathGeometry> Sector(D2D1_POINT_2F c, float r0, float r1, float a0, float a1) const;

    ComPtr<ID2D1Factory1> factory_;
    ComPtr<IDWriteTextFormat> glyph_, glyphOn_, label_, detail_, value_, caption_;
    IconText text_, textOn_;  // as large as glyph_ and glyphOn_ look
};

// The system accent colour, as the taskbar and Start show it.
D2D1_COLOR_F SystemAccent();

}  // namespace wheel
