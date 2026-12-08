// Text, laid out once and drawn many times. Segoe UI, with Chinese in Microsoft YaHei UI.
#pragma once

#include <dwrite_2.h>
#include <wrl/client.h>

#include <string>

#include "ui/geometry.h"

namespace mixbar::ui {

enum class TextStyle {
    Caption,  // 12: what explains something next to it
    Body,     // 13: names, values, what a button says
    Strong,   // 13 semibold: the one thing that matters in a row
    Title,    // 15 semibold: a panel's title
    Value,    // 26 semibold: one number to read across the room
};

// The height of a line. It is the same whatever the text is, so that a row with a Chinese name and a
// row with a Latin one line up; the fonts' own line heights differ.
float LineHeight(TextStyle style);

enum class TextAlign { Near, Center, Far };

class TextBlock {
public:
    TextBlock() = default;
    TextBlock(std::wstring text, TextStyle style) : text_(std::move(text)), style_(style) {}

    // Each returns whether it changed anything.
    bool SetText(std::wstring text);
    bool SetStyle(TextStyle style);
    bool SetWrap(bool wrap);  // else one line, which ends in an ellipsis when it does not fit
    // With wrap, at most so many lines, the last of which then ends in an ellipsis. 0: as many as it takes.
    bool SetMaxLines(int lines);
    bool SetAlign(TextAlign align);
    const std::wstring& Text() const { return text_; }
    TextStyle Style() const { return style_; }

    // The size it takes when it may be this wide.
    Size Measure(float maxWidth);
    // The layout to draw in a box of this width. Null for empty text.
    IDWriteTextLayout* Layout(float width);
    // Whether one line was cut short at the width last given to Layout.
    bool Trimmed() const;

private:
    bool Ensure();

    std::wstring text_;
    TextStyle style_ = TextStyle::Body;
    TextAlign align_ = TextAlign::Near;
    bool wrap_ = false;
    int maxLines_ = 0;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout_;
    float natural_ = 0, naturalHeight_ = 0;  // without a limit to the width
};

// One glyph of the icon font (Segoe Fluent Icons, or Segoe MDL2 Assets on Windows 10, which has the
// same code points for what Mixbar uses), at this size. The format fills a square of that size.
IDWriteTextFormat* GlyphFormat(float size);
// How far to move it, so that what it draws is in the middle of where its square was.
Point GlyphOffset(wchar_t glyph, float size);

}  // namespace mixbar::ui
