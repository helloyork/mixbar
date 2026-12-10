#include "ui/text.h"

#include <map>
#include <utility>

namespace mixbar::ui {

using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kLocale[] = L"zh-CN";

struct StyleSpec {
    float size, line;
    DWRITE_FONT_WEIGHT weight;
};

const StyleSpec& Spec(TextStyle style) {
    static constexpr StyleSpec kSpecs[] = {
        {12, 16, DWRITE_FONT_WEIGHT_NORMAL},    {13, 18, DWRITE_FONT_WEIGHT_NORMAL},
        {13, 18, DWRITE_FONT_WEIGHT_SEMI_BOLD}, {15, 20, DWRITE_FONT_WEIGHT_SEMI_BOLD},
        {26, 32, DWRITE_FONT_WEIGHT_SEMI_BOLD},
    };
    return kSpecs[static_cast<int>(style)];
}

// Everything here is made on first use and lasts as long as the process. It is never released: a
// destructor at exit would run after the libraries it needs have begun to go.
struct Fonts {
    ComPtr<IDWriteFactory2> factory;
    ComPtr<IDWriteFontFallback> fallback;
    const wchar_t* icons = L"Segoe MDL2 Assets";
    float capShare = 0.7f;  // how high the capitals of Segoe UI Semibold are, in parts of the type size
    std::map<int, ComPtr<IDWriteTextFormat>> text;    // by TextStyle
    std::map<float, ComPtr<IDWriteTextFormat>> glyph;  // by size
    std::map<float, ComPtr<IDWriteTextFormat>> iconText;  // by the size of the glyph it stands in for
    std::map<std::pair<std::wstring, float>, float> iconTextAdvance;

    Fonts() {
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory2),
                                       reinterpret_cast<IUnknown**>(factory.GetAddressOf()))))
            return;
        ComPtr<IDWriteFontCollection> fonts;
        UINT32 index = 0;
        BOOL exists = FALSE;
        if (SUCCEEDED(factory->GetSystemFontCollection(&fonts)) &&
            SUCCEEDED(fonts->FindFamilyName(L"Segoe Fluent Icons", &index, &exists)) && exists)
            icons = L"Segoe Fluent Icons";
        ComPtr<IDWriteFontFamily> segoe;
        ComPtr<IDWriteFont> semibold;
        if (fonts && SUCCEEDED(fonts->FindFamilyName(L"Segoe UI", &index, &exists)) && exists &&
            SUCCEEDED(fonts->GetFontFamily(index, &segoe)) &&
            SUCCEEDED(segoe->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STRETCH_NORMAL,
                                                  DWRITE_FONT_STYLE_NORMAL, &semibold))) {
            DWRITE_FONT_METRICS m{};
            semibold->GetMetrics(&m);
            if (m.designUnitsPerEm && m.capHeight > 0) capShare = static_cast<float>(m.capHeight) / m.designUnitsPerEm;
        }

        // Han, with the punctuation and full-width forms that go with it, always from YaHei UI. Left to
        // itself the system chooses by the user's language list, and an English Windows may take a
        // Japanese font for half of the characters. Everything else falls back as it does elsewhere.
        ComPtr<IDWriteFontFallbackBuilder> builder;
        ComPtr<IDWriteFontFallback> system;
        if (FAILED(factory->CreateFontFallbackBuilder(&builder)) || FAILED(factory->GetSystemFontFallback(&system))) return;
        const DWRITE_UNICODE_RANGE han[] = {{0x2E80, 0x2FDF}, {0x3000, 0x303F}, {0x3100, 0x312F}, {0x3400, 0x4DBF},
                                            {0x4E00, 0x9FFF}, {0xF900, 0xFAFF}, {0xFE30, 0xFE4F}, {0xFF00, 0xFFEF}};
        const wchar_t* yahei[] = {L"Microsoft YaHei UI"};
        if (SUCCEEDED(builder->AddMapping(han, ARRAYSIZE(han), yahei, 1)) && SUCCEEDED(builder->AddMappings(system.Get())))
            builder->CreateFontFallback(&fallback);
    }

    ComPtr<IDWriteTextFormat> Make(const wchar_t* family, float size, float line, float baseline, DWRITE_FONT_WEIGHT weight) {
        ComPtr<IDWriteTextFormat> f;
        if (!factory || FAILED(factory->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                                         DWRITE_FONT_STRETCH_NORMAL, size, kLocale, &f)))
            return nullptr;
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        f->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, line, baseline);
        return f;
    }
};

Fonts& GetFonts() {
    static Fonts* fonts = new Fonts;
    return *fonts;
}

IDWriteTextFormat* StyleFormat(TextStyle style) {
    Fonts& fonts = GetFonts();
    auto& f = fonts.text[static_cast<int>(style)];
    if (!f) {
        const StyleSpec& s = Spec(style);
        // Puts the middle of the line half way up the capitals (0.7 of the size in Segoe UI), which is
        // also close to the middle of a Chinese character.
        f = fonts.Make(L"Segoe UI", s.size, s.line, s.line / 2 + 0.355f * s.size, s.weight);
        ComPtr<IDWriteTextFormat1> f1;
        if (f && fonts.fallback && SUCCEEDED(f.As(&f1))) f1->SetFontFallback(fonts.fallback.Get());
        ComPtr<IDWriteInlineObject> dots;
        if (f && SUCCEEDED(fonts.factory->CreateEllipsisTrimmingSign(f.Get(), &dots))) {
            const DWRITE_TRIMMING t{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            f->SetTrimming(&t, dots.Get());
        }
    }
    return f.Get();
}

}  // namespace

float LineHeight(TextStyle style) {
    return Spec(style).line;
}

IDWriteTextFormat* GlyphFormat(float size) {
    Fonts& fonts = GetFonts();
    auto& f = fonts.glyph[size];
    // The icon fonts draw in a square as high as the type size that stands on the baseline.
    if (!f) {
        f = fonts.Make(fonts.icons, size, size, size, DWRITE_FONT_WEIGHT_NORMAL);
        if (f) f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    return f.Get();
}

Point GlyphOffset(wchar_t glyph, float size) {
    IDWriteTextFormat* format = glyph ? GlyphFormat(size) : nullptr;
    ComPtr<IDWriteTextLayout> layout;
    DWRITE_OVERHANG_METRICS over{};  // how far the ink goes beyond each side; negative when it stays inside
    if (!format || FAILED(GetFonts().factory->CreateTextLayout(&glyph, 1, format, size, size, &layout)) ||
        FAILED(layout->GetOverhangMetrics(&over)))
        return {};
    return {(over.left - over.right) / 2, (over.top - over.bottom) / 2};
}

IconTextLook IconTextFor(const std::wstring& text, float size) {
    Fonts& fonts = GetFonts();
    IconTextLook look;
    look.cap = kIconTextCap * size;
    look.type = look.cap / fonts.capShare;
    if (text.empty()) return look;
    auto& f = fonts.iconText[size];
    if (!f) f = fonts.Make(L"Segoe UI", look.type, look.type, look.type, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    look.format = f.Get();
    if (!f) return look;
    // Measured once for each text and size: it is drawn whenever its button is.
    const std::pair<std::wstring, float> key{text, size};
    if (const auto known = fonts.iconTextAdvance.find(key); known != fonts.iconTextAdvance.end()) {
        look.advance = known->second;
        return look;
    }
    ComPtr<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS m{};
    if (SUCCEEDED(fonts.factory->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), f.Get(), kUnbounded,
                                                  kUnbounded, &layout)) &&
        SUCCEEDED(layout->GetMetrics(&m)))
        look.advance = fonts.iconTextAdvance[key] = m.widthIncludingTrailingWhitespace;
    return look;
}

Point IconTextPen(const Rect& box, float advance, float cap, float scale) {
    const Point middle = box.Center();
    return {SnapToPixel(middle.x - advance / 2, scale), SnapToPixel(middle.y + cap / 2, scale)};
}

bool TextBlock::SetText(std::wstring text) {
    if (text == text_) return false;
    text_ = std::move(text);
    layout_.Reset();
    return true;
}

bool TextBlock::SetStyle(TextStyle style) {
    if (style == style_) return false;
    style_ = style;
    layout_.Reset();
    return true;
}

bool TextBlock::SetWrap(bool wrap) {
    if (wrap == wrap_) return false;
    wrap_ = wrap;
    layout_.Reset();
    return true;
}

bool TextBlock::SetMaxLines(int lines) {
    if (lines == maxLines_) return false;
    maxLines_ = lines;
    layout_.Reset();
    return true;
}

bool TextBlock::SetAlign(TextAlign align) {
    if (align == align_) return false;
    align_ = align;
    layout_.Reset();
    return true;
}

bool TextBlock::Ensure() {
    if (layout_) return true;
    if (text_.empty()) return false;
    IDWriteTextFormat* format = StyleFormat(style_);
    std::wstring shown = text_;
    if (!wrap_ || maxLines_) {
        // Titles come from other programs, line breaks and all. One line is one line.
        for (wchar_t& c : shown)
            if (c < 0x20 || c == 0x85 || c == 0x2028 || c == 0x2029) c = L' ';
    }
    if (!format || FAILED(GetFonts().factory->CreateTextLayout(shown.c_str(), static_cast<UINT32>(shown.size()), format,
                                                               kUnbounded, kUnbounded, &layout_)))
        return false;
    DWRITE_TEXT_METRICS m{};
    layout_->GetMetrics(&m);
    natural_ = std::ceil(m.widthIncludingTrailingWhitespace);
    naturalHeight_ = m.height;
    layout_->SetTextAlignment(align_ == TextAlign::Near     ? DWRITE_TEXT_ALIGNMENT_LEADING
                              : align_ == TextAlign::Center ? DWRITE_TEXT_ALIGNMENT_CENTER
                                                            : DWRITE_TEXT_ALIGNMENT_TRAILING);
    if (wrap_) layout_->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    if (wrap_ && maxLines_) layout_->SetMaxHeight(maxLines_ * Spec(style_).line);
    return true;
}

Size TextBlock::Measure(float maxWidth) {
    const float line = Spec(style_).line;
    if (!Ensure()) return {0, line};  // an empty label keeps its line, so that nothing jumps when it fills
    if (!wrap_ || natural_ <= maxWidth) return {std::min(natural_, std::max(0.0f, maxWidth)), naturalHeight_};
    layout_->SetMaxWidth(std::max(1.0f, maxWidth));
    DWRITE_TEXT_METRICS m{};
    layout_->GetMetrics(&m);
    const float most = maxLines_ ? maxLines_ * line : kUnbounded;
    return {std::min(std::ceil(m.width), maxWidth), std::min(m.height, most)};
}

IDWriteTextLayout* TextBlock::Layout(float width) {
    if (!Ensure()) return nullptr;
    // Rounding to pixels can take up to one from the box a text asked for. That must not cut it short.
    if (width < natural_ && width > natural_ - 1) width = natural_;
    layout_->SetMaxWidth(std::max(1.0f, width));
    return layout_.Get();
}

bool TextBlock::Trimmed() const {
    return layout_ && !wrap_ && layout_->GetMaxWidth() < natural_;
}

}  // namespace mixbar::ui
