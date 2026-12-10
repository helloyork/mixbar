#include "paint.h"

#include <windows.h>

#include <cmath>

namespace wheel {

namespace {

constexpr float kPi = 3.14159265358979f;

D2D1_POINT_2F Polar(D2D1_POINT_2F c, float r, float degrees) {
    const float a = degrees * kPi / 180.0f;
    return D2D1::Point2F(c.x + r * std::sin(a), c.y - r * std::cos(a));
}

D2D1_COLOR_F White(float alpha) { return D2D1::ColorF(1, 1, 1, alpha); }

// The glyphs of the sectors, in DIPs: on the ring, and dark on the bright disc of a switch that is on.
constexpr float kGlyph = 22.0f, kGlyphOn = 18.0f;

// How high the capitals of a letter that stands in for a glyph are, in parts of the glyph's size. The glyphs are
// outlines that fill most of their square; a solid letter as tall as they are looks larger than they do.
constexpr float kIconTextCap = 0.75f;

// How high the capitals of Segoe UI Semibold are, in parts of the type size (0.7).
float CapShare(IDWriteFactory* dwrite) {
    ComPtr<IDWriteFontCollection> fonts;
    ComPtr<IDWriteFontFamily> family;
    ComPtr<IDWriteFont> font;
    UINT32 index = 0;
    BOOL exists = FALSE;
    if (SUCCEEDED(dwrite->GetSystemFontCollection(&fonts)) &&
        SUCCEEDED(fonts->FindFamilyName(L"Segoe UI", &index, &exists)) && exists &&
        SUCCEEDED(fonts->GetFontFamily(index, &family)) &&
        SUCCEEDED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STRETCH_NORMAL,
                                               DWRITE_FONT_STYLE_NORMAL, &font))) {
        DWRITE_FONT_METRICS m{};
        font->GetMetrics(&m);
        if (m.designUnitsPerEm && m.capHeight > 0) return static_cast<float>(m.capHeight) / m.designUnitsPerEm;
    }
    return 0.7f;
}

// Segoe Fluent Icons ships with Windows 11; Windows 10 has the older Segoe MDL2 Assets, which uses
// the same code points for the glyphs the wheel uses.
const wchar_t* IconFamily(IDWriteFactory* dwrite) {
    ComPtr<IDWriteFontCollection> fonts;
    UINT32 index = 0;
    BOOL exists = FALSE;
    if (SUCCEEDED(dwrite->GetSystemFontCollection(&fonts)) &&
        SUCCEEDED(fonts->FindFamilyName(L"Segoe Fluent Icons", &index, &exists)) && exists)
        return L"Segoe Fluent Icons";
    return L"Segoe MDL2 Assets";
}

ComPtr<IDWriteTextFormat> MakeFormat(IDWriteFactory* dwrite, const wchar_t* family, float size,
                                     DWRITE_FONT_WEIGHT weight) {
    ComPtr<IDWriteTextFormat> f;
    if (FAILED(dwrite->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                        size, L"zh-CN", &f)))
        return nullptr;
    f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return f;
}

void Ellipsis(IDWriteFactory* dwrite, IDWriteTextFormat* f) {
    ComPtr<IDWriteInlineObject> dots;
    if (SUCCEEDED(dwrite->CreateEllipsisTrimmingSign(f, &dots))) {
        DWRITE_TRIMMING t{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        f->SetTrimming(&t, dots.Get());
    }
}

}  // namespace

D2D1_COLOR_F SystemAccent() {
    // AccentPalette holds the accent's eight shades as RGBA, lightest first; the fourth is the
    // accent itself, the colour UISettings reports as Accent. DWM's AccentColor is not a substitute:
    // it follows the title-bar colour, which can be set apart from the accent.
    BYTE palette[32];
    DWORD size = sizeof(palette);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                     L"AccentPalette", RRF_RT_REG_BINARY, nullptr, palette, &size) == ERROR_SUCCESS &&
        size >= 16)
        return D2D1::ColorF(palette[12] / 255.0f, palette[13] / 255.0f, palette[14] / 255.0f, 1.0f);
    return D2D1::ColorF(0x0078D4);  // the Windows default blue
}

bool Painter::Init(ID2D1Factory1* factory, IDWriteFactory* dwrite) {
    factory_ = factory;
    glyph_ = MakeFormat(dwrite, IconFamily(dwrite), kGlyph, DWRITE_FONT_WEIGHT_NORMAL);
    glyphOn_ = MakeFormat(dwrite, IconFamily(dwrite), kGlyphOn, DWRITE_FONT_WEIGHT_NORMAL);
    label_ = MakeFormat(dwrite, L"Segoe UI", 12.5f, DWRITE_FONT_WEIGHT_NORMAL);
    detail_ = MakeFormat(dwrite, L"Segoe UI", 10.5f, DWRITE_FONT_WEIGHT_NORMAL);
    value_ = MakeFormat(dwrite, L"Segoe UI", 26.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    caption_ = MakeFormat(dwrite, L"Segoe UI", 11.5f, DWRITE_FONT_WEIGHT_NORMAL);
    text_ = MakeIconText(dwrite, kGlyph);
    textOn_ = MakeIconText(dwrite, kGlyphOn);
    if (!glyph_ || !glyphOn_ || !label_ || !detail_ || !value_ || !caption_ || !text_.format || !textOn_.format)
        return false;
    Ellipsis(dwrite, label_.Get());
    Ellipsis(dwrite, detail_.Get());
    Ellipsis(dwrite, caption_.Get());
    return true;
}

Painter::IconText Painter::MakeIconText(IDWriteFactory* dwrite, float glyphSize) {
    IconText t;
    t.cap = kIconTextCap * glyphSize;
    t.type = t.cap / CapShare(dwrite);
    t.format = MakeFormat(dwrite, L"Segoe UI", t.type, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    if (t.format) {
        t.format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        t.format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, t.type, t.type);
    }
    return t;
}

void Painter::PaintIconText(ID2D1RenderTarget* rt, const std::wstring& text, const IconText& how, D2D1_POINT_2F middle,
                            ID2D1Brush* brush) const {
    // Direct2D puts the baseline on a whole unit of the target, as it does for the glyphs.
    const float baseline = middle.y + how.cap / 2;
    rt->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), how.format.Get(),
                  D2D1::RectF(middle.x - 20, baseline - how.type, middle.x + 20, baseline), brush);
}

ComPtr<ID2D1PathGeometry> Painter::Sector(D2D1_POINT_2F c, float r0, float r1, float a0, float a1) const {
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory_->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return nullptr;
    const D2D1_ARC_SIZE size = (a1 - a0) > 180.0f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL;
    sink->BeginFigure(Polar(c, r1, a0), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddArc(D2D1::ArcSegment(Polar(c, r1, a1), D2D1::SizeF(r1, r1), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, size));
    sink->AddLine(Polar(c, r0, a1));
    sink->AddArc(
        D2D1::ArcSegment(Polar(c, r0, a0), D2D1::SizeF(r0, r0), 0, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, size));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();
    return path;
}

void Painter::PaintPointer(ID2D1RenderTarget* rt, D2D1_POINT_2F c, D2D1_COLOR_F accent) const {
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(accent, &brush))) return;
    // Lifted towards white so it reads against the dark disc and the accent-filled sector alike.
    const D2D1_COLOR_F bright = D2D1::ColorF(accent.r * 0.6f + 0.4f, accent.g * 0.6f + 0.4f, accent.b * 0.6f + 0.4f, 1);
    if (auto glow = Sector(c, kInner - 13.0f, kInner - 1.0f, -26.0f, 26.0f)) {
        D2D1_COLOR_F soft = bright;
        soft.a = 0.18f;
        brush->SetColor(soft);
        rt->FillGeometry(glow.Get(), brush.Get());
    }
    if (auto arc = Sector(c, kInner - 9.5f, kInner - 4.5f, -18.0f, 18.0f)) {
        brush->SetColor(bright);
        rt->FillGeometry(arc.Get(), brush.Get());
    }
}

void Painter::Paint(ID2D1RenderTarget* rt, D2D1_POINT_2F c, const PaintState& s) const {
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt->CreateSolidColorBrush(White(1), &brush))) return;

    // Soft shadow: a radial fade from under the ring's edge to nothing.
    {
        const D2D1_GRADIENT_STOP stops[] = {
            {0.0f, D2D1::ColorF(0, 0, 0, 0.45f)},
            {(kOuter - 10.0f) / kExtent, D2D1::ColorF(0, 0, 0, 0.45f)},
            {1.0f, D2D1::ColorF(0, 0, 0, 0.0f)},
        };
        ComPtr<ID2D1GradientStopCollection> collection;
        ComPtr<ID2D1RadialGradientBrush> shadow;
        if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 3, &collection)) &&
            SUCCEEDED(rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(c, {0, 3}, kExtent, kExtent),
                                                    collection.Get(), &shadow)))
            rt->FillEllipse(D2D1::Ellipse(c, kExtent, kExtent), shadow.Get());
    }

    // The ring's body.
    brush->SetColor(D2D1::ColorF(0.075f, 0.078f, 0.094f, 0.94f));
    rt->FillEllipse(D2D1::Ellipse(c, kOuter, kOuter), brush.Get());
    brush->SetColor(White(0.10f));
    rt->DrawEllipse(D2D1::Ellipse(c, kOuter - 0.5f, kOuter - 0.5f), brush.Get(), 1.0f);

    const int n = s.items ? static_cast<int>(s.items->size()) : 0;
    const float width = n > 0 ? 360.0f / n : 360.0f;

    // The selected sector, inset a little from the ring's edges.
    if (s.selected >= 0 && s.selected < n) {
        const float mid = s.selected * width;
        const float gap = 1.2f;
        const float r0 = kInner + 4.0f, r1 = kOuter - 4.0f;
        D2D1_COLOR_F fill = s.accent;
        fill.a = 0.92f;
        brush->SetColor(fill);
        if (n == 1) {
            // All the way round: an arc that ends where it begins says nothing about where its circle is.
            rt->DrawEllipse(D2D1::Ellipse(c, (r0 + r1) / 2, (r0 + r1) / 2), brush.Get(), r1 - r0);
        } else if (auto path = Sector(c, r0, r1, mid - width / 2 + gap, mid + width / 2 - gap)) {
            rt->FillGeometry(path.Get(), brush.Get());
        }
    }

    // Hairlines between sectors.
    if (n > 1) {
        brush->SetColor(White(0.07f));
        for (int i = 0; i < n; ++i) {
            const float a = (i + 0.5f) * width;
            rt->DrawLine(Polar(c, kInner + 6.0f, a), Polar(c, kOuter - 6.0f, a), brush.Get(), 1.0f);
        }
    }

    // Each sector's glyph with its label under it, and the detail under that. With a detail the
    // other two move up, so that the whole stays centred in the sector.
    const float r = (kInner + kOuter) / 2 + 2.0f;
    for (int i = 0; i < n; ++i) {
        const Item& item = (*s.items)[i];
        D2D1_POINT_2F p = Polar(c, r, i * width);
        if (!item.detail.empty()) p.y -= 6.0f;
        const bool selected = i == s.selected;
        const float middle = p.y - (item.on ? 12.5f : 11.0f);
        if (item.on) {
            // A switch that is on: the glyph is dark on a bright disc. The disc is a shape of its own, so it
            // tells on from off without colour, and it stands out from the ring and from the fill of the
            // selected sector alike.
            brush->SetColor(White(selected ? 1.0f : 0.90f));
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(p.x, middle), 15.0f, 15.0f), brush.Get());
        }
        brush->SetColor(item.on ? D2D1::ColorF(0.075f, 0.078f, 0.094f) : White(selected ? 1.0f : 0.86f));
        if (!item.iconText.empty()) {
            PaintIconText(rt, item.iconText, item.on ? textOn_ : text_, D2D1::Point2F(p.x, middle), brush.Get());
        } else if (item.glyph) {
            const wchar_t g = item.glyph;
            rt->DrawTextW(&g, 1, (item.on ? glyphOn_ : glyph_).Get(),
                          D2D1::RectF(p.x - 20, middle - 13, p.x + 20, middle + 13), brush.Get());
        }
        brush->SetColor(White(selected ? 1.0f : item.on ? 0.90f : 0.62f));
        rt->DrawTextW(item.label.c_str(), static_cast<UINT32>(item.label.size()), label_.Get(),
                      D2D1::RectF(p.x - 42, p.y + 4, p.x + 42, p.y + 22), brush.Get());
        if (!item.detail.empty()) {
            // Narrower than the label: at the top of the wheel this line is the one nearest the centre,
            // where the sector is at its narrowest.
            brush->SetColor(White(selected ? 0.86f : 0.50f));
            rt->DrawTextW(item.detail.c_str(), static_cast<UINT32>(item.detail.size()), detail_.Get(),
                          D2D1::RectF(p.x - 34, p.y + 20, p.x + 34, p.y + 35), brush.Get());
        }
    }

    // The centre disc: a value and a caption.
    brush->SetColor(White(0.05f));
    rt->FillEllipse(D2D1::Ellipse(c, kInner - 6.0f, kInner - 6.0f), brush.Get());
    brush->SetColor(White(0.09f));
    rt->DrawEllipse(D2D1::Ellipse(c, kInner - 6.0f, kInner - 6.0f), brush.Get(), 1.0f);
    if (s.center) {
        brush->SetColor(White(0.96f));
        const std::wstring& v = s.center->value;
        rt->DrawTextW(v.c_str(), static_cast<UINT32>(v.size()), value_.Get(),
                      D2D1::RectF(c.x - 44, c.y - 24, c.x + 44, c.y + 8), brush.Get());
        brush->SetColor(White(0.58f));
        const std::wstring& t = s.center->caption;
        rt->DrawTextW(t.c_str(), static_cast<UINT32>(t.size()), caption_.Get(),
                      D2D1::RectF(c.x - 44, c.y + 9, c.x + 44, c.y + 26), brush.Get());
    }
}

}  // namespace wheel
