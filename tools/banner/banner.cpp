// banner: draws the picture at the top of the README (docs/banner.png): a wall of Mixbar's panels, its wheel, notices
// and widgets, drawn by Mixbar's own code, with the mark, the name and what Mixbar is on the left.
//
//   banner <png> [--cover <image file>]
//
// 2560 by 1280 pixels, shown at 1280 by 640, with round corners that are transparent, so that it sits on light and dark
// pages alike. In English, with made-up apps, devices and sounds, and in the mark's accent colour whatever this
// computer's is. --cover: the photo the media panels show (never checked in); without it, a drawn one. The same command
// draws the same file. Nothing is shown, heard or changed.

#include <windows.h>

#include <d2d1_1.h>
#include <dwrite_1.h>
#include <objbase.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "core/language.h"
#include "core/tr.h"
#include "core/ui_thread.h"
#include "mark.h"
#include "pieces.h"
#include "sheet.h"
#include "ui/theme.h"

using mixbar::ui::ComPtr;
using mixbar::ui::Point;

namespace {

// The banner's own units are the pixels it is shown in on GitHub, two of its pixels each.
constexpr float kWide = 1280, kHigh = 640, kScale = 2;
constexpr float kCorner = 16;

constexpr D2D1_COLOR_F Rgba(uint32_t rgb, float a = 1) {
    return {((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, a};
}
constexpr uint32_t kGround = 0x0D0E11;  // behind the wall
constexpr uint32_t kAccent = mark::kLitColour;

// ---------------------------------------------------------------- the wall

// Six columns, each a little higher or lower than the next, with pieces from the top edge to beyond the bottom one.
// A panel is laid out kPanelWidth DIPs wide, which is room for three apps in App volume and the least Sound history
// takes, and shown kColumn wide: all panels have one scale, and their text one size.
constexpr int kColumns = 6;
constexpr float kColumn = 196, kGap = 14;
constexpr float kPanelWidth = 341;
constexpr float kPieceScale = kColumn * kScale / kPanelWidth;
constexpr float kLeft = (kWide - (kColumns * kColumn + (kColumns - 1) * kGap)) / 2;
constexpr float kStart[kColumns] = {-60, -170, -40, -118, -88, -24};

struct Tile {
    Piece piece = Piece::Volume;
    float height = 0;  // in the panel's DIPs
    bool wheel = false;
    int notice = -1;  // which of Notices(), in a gap of the column of its own
};
constexpr Tile Panel(Piece piece, float height) { return {piece, height, false}; }
constexpr Tile kWheel{Piece::Volume, 0, true};
constexpr Tile NoticeAt(int which) { return {Piece::Volume, 0, false, which}; }

const std::vector<Tile> kWall[kColumns] = {
    {Panel(Piece::VolumeMuted, 360), Panel(Piece::MediaLive, 199), Panel(Piece::LiveHours, 240), Panel(Piece::HistoryMany, 400),
     Panel(Piece::OutputsMany, 300)},
    {Panel(Piece::ReplayBegun, 240), Panel(Piece::MediaLong, 470), Panel(Piece::Settings, 230), Panel(Piece::VolumeSolo, 360)},
    {Panel(Piece::MediaArt, 470), Panel(Piece::Outputs, 246), Panel(Piece::History, 317), Panel(Piece::Settings, 230)},
    {Panel(Piece::Replay, 340), NoticeAt(0), Panel(Piece::Widgets, 324), Panel(Piece::Media, 199), Panel(Piece::Live, 320)},
    {Panel(Piece::VolumeSolo, 360), kWheel, Panel(Piece::WidgetCard, 0), Panel(Piece::OutputsMany, 300)},
    {Panel(Piece::Volume, 360), Panel(Piece::OutputsMany, 300), NoticeAt(1), Panel(Piece::HistoryMany, 400), Panel(Piece::MediaLive, 199)},
};

// Notices come up as they do over the desktop: in a gap between panels, where they hide nothing.
std::vector<mixbar::ui::Notice> Notices() {
    using Tone = mixbar::ui::Notice::Tone;
    return {{L"Windows Media Player", mixbar::Tr(mixbar::Str::Muted), MediaPlayerPath(), 0xE74F, Tone::Off},
            {L"Microsoft Edge", mixbar::Tr(mixbar::Str::Unmuted), EdgePath(), 0xE767, Tone::Plain}};
}
constexpr float kNoticeScale = kPieceScale * 1.1f;  // a little larger than the panels, as it is in front of them

void Wall(Sheet& sheet) {
    const std::vector<mixbar::ui::Notice> notices = Notices();
    std::vector<std::pair<int, Point>> floating;  // drawn last, over the shadows of what is round them
    for (int c = 0; c < kColumns; ++c) {
        const float x = std::round((kLeft + c * (kColumn + kGap)) * kScale), width = kColumn * kScale;
        float y = std::round(kStart[c] * kScale);
        for (size_t i = 0; y < kHigh * kScale; ++i) {
            const Tile& tile = kWall[c][i % kWall[c].size()];
            float height = width;
            if (tile.wheel) {
                DrawWheel(sheet, {x + width / 2, y + width / 2}, width, kAccent);
            } else if (tile.notice >= 0) {
                const mixbar::ui::Size size = MeasureNotice(notices[tile.notice], kNoticeScale);
                floating.push_back({tile.notice, {std::round(x + (width - size.w) / 2), y}});
                height = size.h;
            } else {
                height = DrawPiece(sheet, tile.piece, {x, y}, {kPanelWidth, tile.height}, kPieceScale);
            }
            y += height + kGap * kScale;
        }
    }
    for (const auto& [which, at] : floating) DrawNotice(sheet, notices[which], at, kNoticeScale);
}
// ---------------------------------------------------------------- around it

ComPtr<ID2D1GradientStopCollection> Stops(ID2D1DeviceContext* dc, const std::vector<D2D1_GRADIENT_STOP>& stops) {
    ComPtr<ID2D1GradientStopCollection> collection;
    dc->CreateGradientStopCollection(stops.data(), static_cast<UINT32>(stops.size()), D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &collection);
    return collection;
}

// Near black, warmer to the right, where the wall is to be seen.
void Ground(Sheet& sheet) {
    ID2D1DeviceContext* dc = sheet.DC();
    const D2D1_RECT_F all{0, 0, kWide * kScale, kHigh * kScale};
    ComPtr<ID2D1SolidColorBrush> plain;
    ComPtr<ID2D1RadialGradientBrush> glow;
    dc->CreateSolidColorBrush(Rgba(kGround), &plain);
    dc->FillRectangle(all, plain.Get());
    const auto stops = Stops(dc, {{0, Rgba(kAccent, 0.20f)}, {0.7f, Rgba(kAccent, 0)}});
    if (stops && SUCCEEDED(dc->CreateRadialGradientBrush(
                     D2D1::RadialGradientBrushProperties({0.78f * kWide * kScale, 0.42f * kHigh * kScale}, {0, 0}, 900 * kScale, 520 * kScale),
                     stops.Get(), &glow)))
        dc->FillRectangle(all, glow.Get());
}

// Darkens the wall towards the left, where the words are, and a little at the top and the bottom.
void Veil(Sheet& sheet) {
    ID2D1DeviceContext* dc = sheet.DC();
    const float w = kWide * kScale, h = kHigh * kScale;
    const auto ground = [](float a) { return Rgba(kGround, a); };
    ComPtr<ID2D1LinearGradientBrush> across, down;
    const auto acrossStops = Stops(dc, {{0, ground(0.98f)}, {0.27f, ground(0.95f)}, {0.40f, ground(0.72f)}, {0.56f, ground(0.18f)}, {0.66f, ground(0)}});
    const auto downStops = Stops(dc, {{0, ground(0.85f)}, {0.16f, ground(0)}, {0.82f, ground(0)}, {1, ground(0.9f)}});
    if (acrossStops && SUCCEEDED(dc->CreateLinearGradientBrush({{0, 0}, {w, 0}}, acrossStops.Get(), &across)))
        dc->FillRectangle({0, 0, w, h}, across.Get());
    if (downStops && SUCCEEDED(dc->CreateLinearGradientBrush({{0, 0}, {0, h}}, downStops.Get(), &down)))
        dc->FillRectangle({0, 0, w, h}, down.Get());
}

// ---------------------------------------------------------------- the words and the mark

class Type {
public:
    Type() {
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(factory_.GetAddressOf()))))
            return;
        factory_->GetSystemFontCollection(&fonts_);
    }

    // The family if Windows has it (Segoe UI Variable came with Windows 11), else Segoe UI.
    std::wstring Family(const wchar_t* wanted) const {
        UINT32 index = 0;
        BOOL exists = FALSE;
        if (fonts_ && SUCCEEDED(fonts_->FindFamilyName(wanted, &index, &exists)) && exists) return wanted;
        std::printf("%ls is not installed; Segoe UI instead\n", wanted);
        return L"Segoe UI";
    }

    // One line, with `spacing` DIPs after every letter.
    ComPtr<IDWriteTextLayout1> Line(const std::wstring& text, const std::wstring& family, float size, DWRITE_FONT_WEIGHT weight,
                                    float spacing = 0) const {
        ComPtr<IDWriteTextFormat> format;
        ComPtr<IDWriteTextLayout> layout;
        ComPtr<IDWriteTextLayout1> one;
        if (!factory_ ||
            FAILED(factory_->CreateTextFormat(family.c_str(), fonts_.Get(), weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size,
                                              L"en-us", &format)) ||
            FAILED(factory_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.Get(), 4000, 1000, &layout)) ||
            FAILED(layout.As(&one)))
            return nullptr;
        one->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        if (spacing) one->SetCharacterSpacing(0, spacing, 0, {0, static_cast<UINT32>(text.size())});
        return one;
    }

    // How high the capitals of this face are, in parts of its size.
    float CapHeight(const std::wstring& family, DWRITE_FONT_WEIGHT weight) const {
        UINT32 index = 0;
        BOOL exists = FALSE;
        ComPtr<IDWriteFontFamily> f;
        ComPtr<IDWriteFont> font;
        if (!fonts_ || FAILED(fonts_->FindFamilyName(family.c_str(), &index, &exists)) || !exists || FAILED(fonts_->GetFontFamily(index, &f)) ||
            FAILED(f->GetFirstMatchingFont(weight, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font)))
            return 0.7f;
        DWRITE_FONT_METRICS m{};
        font->GetMetrics(&m);
        return static_cast<float>(m.capHeight) / m.designUnitsPerEm;
    }

private:
    ComPtr<IDWriteFactory> factory_;
    ComPtr<IDWriteFontCollection> fonts_;
};

// Draws the line with its baseline at `baseline` and its left end at `left`, in the banner's units.
void Put(ID2D1DeviceContext* dc, IDWriteTextLayout* line, float left, float baseline, ID2D1Brush* brush) {
    if (!line) return;
    DWRITE_LINE_METRICS metrics{};
    UINT32 count = 0;
    line->GetLineMetrics(&metrics, 1, &count);
    // On a whole pixel, so that the type is drawn as the font means it.
    const float top = std::round((baseline - metrics.baseline) * kScale) / kScale;
    dc->DrawTextLayout({std::round(left * kScale) / kScale, top}, line, brush, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}

// The mark, laid out for a square of `pixels` as the icons are, so that its straight sides land on whole pixels: the left
// edge of its first bar at `left`, its middle row on `middle` (both in the banner's units). Returns where the right edge
// of its last bar is.
float Mark(ID2D1DeviceContext* dc, float left, float middle, int pixels) {
    const mark::Bars bars = mark::FromDrawing(pixels);
    const float x = std::round(left * kScale - bars[0].x0), y = std::round(middle * kScale - pixels / 2.0f);
    ComPtr<ID2D1SolidColorBrush> lit, rest;
    dc->CreateSolidColorBrush(Rgba(mark::kLitColour), &lit);
    dc->CreateSolidColorBrush(Rgba(mark::kRestColour), &rest);
    dc->SetTransform(D2D1::Matrix3x2F::Translation(x, y));
    for (int i = 0; i < mark::kBars; ++i) {
        const mark::Bar& b = bars[i];
        const float r = (b.x1 - b.x0) / 2;  // fully round ends
        dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(b.x0, b.y0, b.x1, b.y1), r, r), i == mark::kLit ? lit.Get() : rest.Get());
    }
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    return (x + bars[mark::kBars - 1].x1) / kScale;
}

void Words(Sheet& sheet) {
    ID2D1DeviceContext* dc = sheet.DC();
    dc->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    const Type type;
    const std::wstring display = type.Family(L"Segoe UI Variable Display"), text = type.Family(L"Segoe UI Variable Text");
    constexpr float kLeftEdge = 76, kNameSize = 84, kNameBaseline = 285;

    // The mark beside the name, as high as a little more than its capitals, with its middle row on theirs.
    const float cap = type.CapHeight(display, DWRITE_FONT_WEIGHT_SEMI_BOLD) * kNameSize;
    const float right = Mark(dc, kLeftEdge, kNameBaseline - cap / 2, static_cast<int>(std::lround(76 * kScale)));

    dc->SetTransform(D2D1::Matrix3x2F::Scale(kScale, kScale));
    ComPtr<ID2D1SolidColorBrush> white, grey, faint, accent;
    dc->CreateSolidColorBrush(Rgba(0xF4F4F6), &white);
    dc->CreateSolidColorBrush(Rgba(0xD7D7DC), &grey);
    dc->CreateSolidColorBrush(Rgba(0x8D8E96), &faint);
    dc->CreateSolidColorBrush(Rgba(kAccent), &accent);
    Put(dc, type.Line(L"Mixbar", display, kNameSize, DWRITE_FONT_WEIGHT_SEMI_BOLD, -1.5f).Get(), right + 22, kNameBaseline, white.Get());
    Put(dc, type.Line(L"Every sound on Windows,", display, 30, DWRITE_FONT_WEIGHT_NORMAL).Get(), kLeftEdge, 345, grey.Get());
    Put(dc, type.Line(L"one hotkey away", display, 30, DWRITE_FONT_WEIGHT_NORMAL).Get(), kLeftEdge, 382.5f, grey.Get());

    // The features, with a dot in the accent colour between each two.
    const std::wstring features = L"Wheel · Overlay · Widgets · Replay buffer";
    ComPtr<IDWriteTextLayout1> line = type.Line(features, text, 17, DWRITE_FONT_WEIGHT_NORMAL, 0.3f);
    if (line)
        for (size_t at = features.find(L'·'); at != std::wstring::npos; at = features.find(L'·', at + 1)) {
            line->SetDrawingEffect(accent.Get(), {static_cast<UINT32>(at), 1});
            line->SetCharacterSpacing(6, 6.3f, 0, {static_cast<UINT32>(at), 1});
        }
    Put(dc, line.Get(), kLeftEdge, 427.5f, faint.Get());
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    std::vector<std::wstring> args(argv + 1, argv + argc), plain;
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == L"--cover" && i + 1 < args.size()) SetCover(args[++i]);
        else plain.push_back(args[i]);
    }
    if (plain.size() != 1) {
        std::printf("banner <png> [--cover <image file>]\n");
        return 2;
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    mixbar::ui_thread::Init();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // Whatever this computer is set to.
    mixbar::SetLanguage(mixbar::Language::English);
    mixbar::ui::theme::SetAccent(mixbar::ui::Rgb(kAccent));
    mixbar::ui::theme::SetAnimations(true);
    int result = 1;
    {
        Sheet sheet(static_cast<int>(kWide * kScale), static_cast<int>(kHigh * kScale));
        if (sheet.Ok()) {
            Ground(sheet);
            Wall(sheet);
            Veil(sheet);
            Words(sheet);
            if (sheet.Save(plain[0], kCorner * kScale)) result = 0;
        }
    }
    std::printf(result ? "could not draw %ls\n" : "drew %ls\n", plain[0].c_str());
    mixbar::ui_thread::Shutdown();
    CoUninitialize();
    return result;
}
